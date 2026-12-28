#pragma once
// -- Plugin / TuningMaker: the thread that makes a piano in another tuning ----------------------------------
// OBJECT:    TuningMaker, one ordinary thread of an instance. Told of a tuning, it makes a piano that has it,
//            beside the one that plays, and has the two change places (engine/grand_piano.hpp, "Another piano
//            while it plays").
// INVARIANT: neither the audio thread nor a prepare ever waits for a piano that is being made; whatever it
//            does with the engine it does in a visit, during which nobody prepares; of several wishes the
//            last one counts; once the audio thread has been asked to leave its piano another one follows,
//            whatever comes in between, since until then it is silent; no wish is left half done: it ends
//            with the piano, with a newer wish, with a prepare that has done the work, or in failed().
// ENFORCED:  test: test_plugin_tuning.cpp ("... another tuning while it plays", "... where no blocks come",
//            "... many wishes, and prepares between them"), under ThreadSanitizer in CI's plug-in job where
//            there is one.
// SEE:       change_over.hpp (the agreement with the audio thread); piano_plugin.hpp (whose thread it is, and
//            when a prepare does its work); mic_helpers.hpp (the other threads of an instance).
//
// Why a thread. A tuning is in every mode of every string, so another one takes another piano, and that takes
// 0.8 s to make, on the live board two seconds. On the message thread the window would stand still for so
// long, and a prepare, which could do it as well, would end the music.
//
// One wish, step by step:
//
//   1. order    in a visit: what the present piano was made from, but in the new tuning
//   2. make     outside of any visit: the piano. A prepare may come meanwhile, and builds one in the
//               project's tuning itself; a newer wish may come; then this one is dropped unheard
//   3. ask      in a visit: the audio thread is to leave its piano. If a prepare has put another piano there,
//               for another sample rate or board, the new one doesn't fit any more: once more from 1
//   4. change   in a visit, as soon as the audio thread has left: some milliseconds
//   5. drop     the old piano, 70 to 100 MB, outside again
//
// A visit is the processor's business (Visit): it keeps prepares away while it lasts, and doesn't take place
// while one is under way. Then the maker looks again a little later.
//
// Where no blocks come. A host that has stopped, or that keeps a plug-in without notes from playing, never
// lets the audio thread answer. After kPatience the maker makes the change itself, in a visit that keeps
// blocks away, too. It goes on to ask in the usual way beside that: a render's blocks may take longer than
// kPatience, and follow each other without a gap in which such a visit could begin.
//
// Its thread is made with the first wish: most instances never have one. macOS runs it at "user initiated",
// since somebody waits for what it does; the audio threads go before it at any time.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <pthread/qos.h>
#endif

#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/config.hpp"
#include "bdsm/engine/grand_piano.hpp"

namespace bdsm::plugin::piano {

/// The bytes of a live board's table, for as long as somebody reads them; null: there is none.
using BoardBytes = std::shared_ptr<const std::vector<std::byte>>;

/// The maker of one instance (the overview). make(), forget() and stop() for one thread at a time.
class TuningMaker {
 public:
  /// What is done with the engine in a visit. The bytes are those that a piano made there and then is made
  /// from.
  using Act = std::function<void(engine::GrandPiano&, const BoardBytes&)>;
  /// Does it while no prepare runs, and says whether it has. It never waits for a prepare.
  using Visit = std::function<bool(const Act&)>;

  /// How long the audio thread has to answer.
  static constexpr std::chrono::milliseconds kPatience{1000};

  /// It goes to the engine by `visit`; by `visit_in_silence` while no block runs either, and none begins.
  TuningMaker(Visit visit, Visit visit_in_silence)
      : visit_(std::move(visit)), visit_in_silence_(std::move(visit_in_silence)) {}
  /// stop().
  ~TuningMaker() { stop(); }
  TuningMaker(const TuningMaker&) = delete;
  TuningMaker& operator=(const TuningMaker&) = delete;

  /// The piano shall have this tuning, null for that of its tables, as soon as may be. It takes the place of
  /// a wish that is not done yet.
  void make(const PianoTuning* tuning) {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      wish_ = tuning != nullptr ? std::optional<PianoTuning>(*tuning) : std::nullopt;
      ++wishes_;
      state_ = State::works;
    }
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    changed_.notify_all();
  }
  /// Nobody wants that any more, or a prepare does it.
  void forget() {
    const std::lock_guard<std::mutex> lock(mutex_);
    ++wishes_;
    state_ = State::rests;
  }
  /// The thread is gone: after the piano that it is making, some two seconds at most. For the instance's end.
  void stop() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      over_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
  }

  /// The last wish is still to come true.
  [[nodiscard]] bool busy() const noexcept { return state_ == State::works; }
  /// Such a piano could not be made. The one before plays on.
  [[nodiscard]] bool failed() const noexcept {
    const State now = state_;
    return now == State::refused || now == State::no_memory;
  }
  /// Because there was no memory for it, and not because strings like these cannot be built.
  [[nodiscard]] bool no_memory() const noexcept { return state_ == State::no_memory; }

 private:
  using GrandPiano = engine::GrandPiano;
  using Clock = std::chrono::steady_clock;

  /// What has become of the last wish.
  enum class State : std::uint8_t {
    rests,     ///< it is done, or there was none
    works,     ///< it is to come
    refused,   ///< the piano cannot be built so
    no_memory  ///< there is no room for it
  };
  /// What came of an attempt to put a piano into its place.
  enum class Came : std::uint8_t {
    nothing,  ///< not yet
    done,     ///< it is there, or nobody wants it any more
    misfit    ///< the piano that is there now was made from something else
  };

  /// The thread's life: a wish, and the next one.
  void run() {
#if defined(__APPLE__)
    (void)pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
#endif
    GrandPiano::Made made;
    std::uint64_t seen = 0;
    std::unique_lock<std::mutex> lock(mutex_);
    while (true) {
      changed_.wait(lock, [&] { return over_ || (wishes_ != seen && state_ == State::works); });
      if (over_) return;
      seen = wishes_;
      const std::optional<PianoTuning> wish = wish_;
      lock.unlock();
      const Status came = serve(wish ? &*wish : nullptr, seen, made);
      made.drop();
      lock.lock();
      if (wishes_ == seen)
        state_ = came == Status::ok              ? State::rests
                 : came == Status::out_of_memory ? State::no_memory
                                                 : State::refused;
    }
  }

  /// Wish number `number`, to its end; or why such a piano cannot be made.
  Status serve(const PianoTuning* tuning, std::uint64_t number, GrandPiano::Made& made) {
    while (!overtaken(number)) {
      GrandPiano::Order order;
      BoardBytes board;  // they stay while the piano is made, even if a prepare takes another board
      bool wanted = true;
      const bool been = visit_([&](GrandPiano& engine, const BoardBytes& bytes) {
        // A piano that has been asked to go is silent until another one comes, whatever its tuning is.
        wanted = engine.prepared() && (engine.is_asked() || !engine.has_tuning(tuning));
        if (wanted) order = engine.order(tuning), board = bytes;
      });
      if (!wanted) return Status::ok;
      if (!been) {
        rest(kPause);
        continue;
      }
      if (const Status could = GrandPiano::make(order, made); could != Status::ok) return could;
      if (put(tuning, number, made) == Came::done) return Status::ok;
    }
    return Status::ok;
  }

  /// `made` into the place of the piano that plays: done, or a misfit.
  Came put(const PianoTuning* tuning, std::uint64_t number, GrandPiano::Made& made) {
    // Nobody has asked the audio thread yet, or a prepare has ended that, and it may have done the work.
    const auto needless = [&](const GrandPiano& engine) {
      return !engine.is_asked() && (overtaken(number) || !engine.prepared() || engine.has_tuning(tuning));
    };
    // Any other refusal than a misfit's is a binding's to the pool: the piano is there, and the next prepare
    // mends that.
    const auto came_of = [](Status s) { return s == Status::invalid_argument ? Came::misfit : Came::done; };
    const Clock::time_point begun = Clock::now();
    Came came = Came::nothing;
    while (came == Came::nothing) {
      (void)visit_([&](GrandPiano& engine, const BoardBytes&) {
        if (needless(engine)) {
          came = Came::done;
        } else if (engine.has_left()) {
          came = came_of(engine.change(made));
        } else if (!engine.is_asked() && engine.ask_for(made) == Status::invalid_argument) {
          came = Came::misfit;
        }
      });
      if (came == Came::nothing && Clock::now() - begun > kPatience)
        (void)visit_in_silence_([&](GrandPiano& engine, const BoardBytes&) {
          came = needless(engine) ? Came::done : came_of(engine.change_now(made));
        });
      if (came == Came::nothing && rest(kPoll)) return Came::done;
    }
    return came;
  }

  /// There is a newer wish or none any more, or it is over.
  [[nodiscard]] bool overtaken(std::uint64_t number) {
    const std::lock_guard<std::mutex> lock(mutex_);
    return over_ || wishes_ != number;
  }
  /// So long, unless it is over: whether it is.
  bool rest(std::chrono::milliseconds pause) {
    std::unique_lock<std::mutex> lock(mutex_);
    return changed_.wait_for(lock, pause, [&] { return over_; });
  }

  static constexpr std::chrono::milliseconds kPoll{2};  ///< between two looks whether the piano has been left
  static constexpr std::chrono::milliseconds kPause{10};  ///< between two attempts at a visit

  const Visit visit_, visit_in_silence_;    ///< the constructor's
  std::mutex mutex_;                        ///< for the next three, and to sleep under
  std::optional<PianoTuning> wish_;         ///< the last wish; none: the tables' tuning
  std::uint64_t wishes_ = 0;                ///< how often there has been another one, or none any more
  bool over_ = false;                       ///< the thread is to end
  std::atomic<State> state_{State::rests};  ///< written under the mutex, read by a window
  std::condition_variable changed_;         ///< a wish, or the end
  std::thread thread_;                      ///< made by the first make()
};

}  // namespace bdsm::plugin::piano
