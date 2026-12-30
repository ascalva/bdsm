#pragma once
// -- Assemblies / FullPlayer: a full piano for a host that asks for any number of samples ------------------
// OBJECT:    FullPlayer, what stands between a music program and a piano that goes in blocks of 32
//            samples (full_piano.hpp): it keeps the messages and the changes of parameters until their
//            block comes, lets the blocks begin whose samples have all been asked for, shares their lists
//            of units among the threads of an executor (rt/list_job.hpp), and says when which sound can
//            be read.
// INVARIANT: every message and every change acts at its own sample, whatever buffer it came with. The
//            sound of a sample depends on what came before it and on nothing else: not on how the host
//            cuts the time, not on how many threads there are or when they come. play() returns only when
//            the sound of its samples is there, delay() samples late, and delay() is the least that is
//            always enough. No function of the audio thread allocates, locks or calls the system by
//            itself (BDSM_NONBLOCKING).
// ENFORCED:  test: test_full_player.cpp (any buffers, on one thread and on several that come and go, with
//            the microphones' filters and with ears that hear block by block; changes between two notes;
//            all sound off; asleep, and kept awake; a full ring; a reset); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       full_piano.hpp (the piano, and what a block is); loop_microphones.hpp (its ears, and why
//            there is no delay with them); list_job.hpp (the threads' part); case_ahead.hpp (the sound of
//            the case).
//
// Any buffer
// ----------
// The piano goes in blocks of 32 samples that begin at multiples of 32 of its own time. A host asks for
// 64, 100 or 2048 samples, and for another number at every call. A block can begin when all events of its
// samples are known. So a call that ends at sample t lets those blocks begin that end at t or before:
//
//   blocks           |     0     |     1     |     2     |     3     |     4     |
//   samples          0          32          64          96         128         160
//   the call         . . . . . . . . . [ 70 samples from 60 on . . . . ] t = 130
//   may begin now                |     1     |     2     |     3     |
//
// The events of samples 128 and 129 wait in a ring for block 4, which a later call completes.
//
// How late the sound is depends on the ears. When b blocks are done, they can say what is heard before
// sample heard_after(b). Ears that hear every force at once know nothing of the samples behind the last
// whole block. With them the sound has to come 31 samples late, so that it is there for any t. The
// microphones' filters are up to 64 samples ahead of their forces, and need no delay
// (loop_microphones.hpp). init() finds the least one by itself.
//
// So with the filters a call of 128 samples waits for two of its four blocks only: the sound of the other
// two is heard in the next call. The threads do them while the host does something else, and the audio
// thread has left long ago. All the work of the piano is there to be done as before; but a buffer that
// takes too long has 64 samples more until somebody hears it. `spare_blocks` gives more of that for a
// longer delay, to ears that have none. A call for one thread alone does all its blocks, because nobody
// else would.
//
// With buffers of 64 or 32 samples a call finds its sound ready, made since the last one. It does not leave
// at once, though: the pool's workers have only just been called, and would find the host's block closed.
// Then nobody would do the new blocks before the next call, which had the work of two (measured with 32
// samples: every other call took 550 to 690 us, where there are 667). So the audio thread works along until
// all have come, or until the first of the new blocks is done, or until there has been nothing for it to do
// for a tenth of a millisecond (list_job.hpp, "Seeing the workers in").
//
// Who does what
// -------------
//   the audio thread    send(), change()     into the ring, with their samples
//                       play()               lets the blocks begin, works along until the sound is there
//                       reads the sound      of the ears (their sound()) and of the case (knocks()), and
//                                            does with it whatever the desk says
//   whoever begins      takes the block's events out of the ring, one after the other: the messages to
//   a block             the piano, the changes to the owner's function, at their samples
//   all threads         the units
//
// The host's block of the pool must be open while play() runs (Executor), and may be closed when it
// returns: the workers stay until the blocks are done that were allowed. The audio thread writes to the
// ring while they begin blocks. An event counts when it is whole (`last_`), and its place is free when it
// has been taken (`first_`). What the audio thread adds always belongs to a later block than any that has
// been allowed.
//
// Changes. Whatever a player turns while the piano plays must not depend on the buffers either. So a
// change of the touch, or of a pedal's curve, takes the same way as the messages. It is a number `what`
// and a value that mean something to the owner alone, who gets them back between two messages, on
// whatever thread begins that block: nobody else is at work then, and control() of the piano may be used.
// Levels and panoramas need none of that, because they act behind the sound, on the audio thread.
//
// Asleep. A piano at rest needs nobody but the audio thread: quiet() says so before a call. linger_for()
// keeps piano and threads awake for a while, or as long as a song runs, so that the next chord finds them
// ready (full_piano.hpp, "Asleep"). It takes the way of the changes.
//
// Not here: the pool, and who may have how many threads; the desk, the case's level and place, the
// limiter; the parameters' numbers and names (engine/grand_piano.hpp).

#include <algorithm>
#include <atomic>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>

#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/list_job.hpp"
#include "bdsm/rt/memory_keeper.hpp"
#include "bdsm/rt/sync.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

// ===========================================================================================================
// What it is made from
// ===========================================================================================================

/// Ears whose sound a host can read: heard_after(b) is the first sample of which nothing can be heard yet
/// when b blocks are done, 0 or more, never less for a larger b. What it says holds for good: nothing
/// changes a sample that could be heard once.
template <class E>
concept SoundInLoop = EarsInLoop<E> && requires(const E& ears, std::int64_t blocks) {
  { ears.heard_after(blocks) } noexcept -> std::same_as<std::int64_t>;
};

/// What FullPlayer::init() needs beside the board and the ears.
struct FullPlayerPlan {
  /// The piano. Its case_delay and case_kept are set by the player, to what its ears and its calls need;
  /// a longer delay stays.
  FullPianoPlan piano;
  int max_participants = 1;  ///< the most threads that may work at the same time, the audio thread among them
  /// So many blocks more delay, 0 or more: then a call waits only for blocks that so many others have
  /// been allowed behind (the overview, "Any buffer").
  int spare_blocks = 0;
  void* owner = nullptr;  ///< handed to the function below
  /// What a change() does: `what` and `value` are the caller's. On whatever thread begins the block,
  /// between two messages, while nobody else is at work. nullptr: nothing.
  void (*changed)(void* owner, int what, double value) noexcept BDSM_NONBLOCKING = nullptr;
};

// ===========================================================================================================
// The player
// ===========================================================================================================

/// A full piano and its host (the overview). `Board` and `Ears` are the caller's and must outlive it. It
/// must not move once it is made.
template <BoardInLoop Board, SoundInLoop Ears>
class FullPlayer {
 public:
  using Piano = FullPiano<Board, Ears>;             ///< who plays
  static constexpr int kBlock = Piano::kBlock;      ///< samples in one of its blocks
  static constexpr int kMostSamples = 16 * kBlock;  ///< the most that one play() asks for: 512
  static constexpr int kMostWaiting = 4096;         ///< events that can wait for their blocks
  static constexpr int kMostSpare = 8;              ///< the largest FullPlayerPlan::spare_blocks
  /// How far back sound has to stay so that it can be read after a play(): the ears' and the case's
  /// `kept`.
  static constexpr int kKept = 64 * kBlock;

  /// Not ready until init().
  FullPlayer() noexcept = default;
  FullPlayer(const FullPlayer&) = delete;
  FullPlayer& operator=(const FullPlayer&) = delete;

  // =========================================================================================================
  // Plan time: nobody plays
  // =========================================================================================================

  /// The piano on `board`, heard by `ears`, which are both ready and at rest; no executor. Then reset().
  /// invalid_argument for participants out of 1 .. ListJob::kMaxParticipants, spare blocks out of 0 ..
  /// kMostSpare, and ears that are more than kMostAhead samples ahead of their forces, or behind them;
  /// what FullPiano::init() says otherwise; out_of_memory. After any of them it is not ready().
  Status init(const FullPlayerPlan& plan, Board& board, Ears& ears) noexcept;
  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return ready_; }
  /// The memory that it owns, and the piano's, goes into `keeper`'s hands (rt/memory_keeper.hpp), until the
  /// next init() makes it anew; null: into nobody's. The board's is its owner's to keep.
  void keep(rt::MemoryKeeper* keeper) noexcept {
    piano_.keep(keeper);
    if (memory_ != nullptr) (void)memory_->keep(keeper);
  }

  /// The blocks from now on go to ex's workers too; Wait is ex's wait policy. ListJob::bind().
  template <rt::WaitPolicy Wait>
  Status bind(rt::Executor& ex) noexcept {
    return job_.template bind<Wait>(ex);
  }
  /// What has been allowed is done, and the executor is let go: before it goes itself.
  void unbind() noexcept { job_.unbind(); }

  /// How many samples the sound comes later than the events: what a host has to know. Constant.
  [[nodiscard]] int delay() const noexcept BDSM_NONBLOCKING { return delay_; }

  // =========================================================================================================
  // The audio thread
  // =========================================================================================================

  /// A message for the coming play(), at its offset from the first sample of that, 0 or more; behind all
  /// that was sent before, and so never at an earlier sample than those. An offset beyond the call's
  /// samples counts on into the next ones. False, and it is lost, if kMostWaiting others are waiting.
  bool send(const TimedMidi& message) noexcept BDSM_NONBLOCKING {
    return wait_for_block({.sample = 0, .value = 0.0, .what = kMessage, .message = message}, message.offset);
  }
  /// The same for a change: FullPlayerPlan::changed(owner, what, value) at that sample. `what` is 0 or
  /// more.
  bool change(int what, double value, int offset) noexcept BDSM_NONBLOCKING {
    if (what < 0) return false;
    return wait_for_block({.sample = 0, .value = value, .what = what, .message = {}}, offset);
  }

  /// FullPiano::linger_for(seconds) from the coming play() on: so long the piano stays awake when it has
  /// fallen silent. To say what was said last costs nothing and wakes nobody, so a host's transport may be
  /// asked before every buffer. It holds over reset(). False, and nothing changes, if there is no room for
  /// it among the events that wait.
  bool linger_for(double seconds) noexcept BDSM_NONBLOCKING {
    const double most = std::fmax(seconds, 0.0);
    if (most == lingers_s_) return ready_;
    if (!wait_for_block({.sample = 0, .value = most, .what = kLinger, .message = {}}, 0)) return false;
    lingers_s_ = most;
    return true;
  }

  /// The next `samples` samples, 0 to kMostSamples, with at most `participants` threads of the executor,
  /// the calling one among them. When it returns, the ears' sound and the case's can be read up to, but
  /// not including, sample heard(), the last `samples` of which are what the host gets now. A host that
  /// wants more at once calls it several times, and reads in between. Blocks whose sound is heard later
  /// may still be under way then, unless there is only one participant.
  void play(int samples, int participants) noexcept BDSM_NONBLOCKING;
  /// The first sample of the coming play(), counted from the reset: the events' time.
  [[nodiscard]] std::int64_t time() const noexcept BDSM_NONBLOCKING { return now_; }
  /// The sound's time: time() less delay(). Samples before the first one are silence.
  [[nodiscard]] std::int64_t heard() const noexcept BDSM_NONBLOCKING { return now_ - delay_; }
  /// Nothing sounds in the strings and the board, and nothing waits: the coming play() has work for one
  /// thread only, if no event comes with it.
  [[nodiscard]] bool quiet() const noexcept BDSM_NONBLOCKING {
    return job_.done() && piano_.asleep() &&
           first_.load(std::memory_order_acquire) == last_.load(std::memory_order_relaxed);
  }

  /// Everything that has been allowed is done, here if nobody else does it. Then the piano is the
  /// caller's to look at and to change. A program that may fork calls it before it returns from a call
  /// (rt/list_job.hpp).
  void finish() noexcept BDSM_NONBLOCKING {
    const DenormalGuard small_numbers;
    job_.finish();
  }
  /// After finish(): whatever still waits for its block leaves the ring. A change acts now, and a message
  /// goes to f(message) instead of the piano; f may send() it again. For whoever leaves the piano in the
  /// middle of a block, and must not lose what a host has sent; and before a reset(), which would forget
  /// the changes too.
  template <class F>
  void take_back(F&& f) noexcept BDSM_NONBLOCKING {
    const std::uint64_t last = last_.load(std::memory_order_relaxed);
    for (std::uint64_t first = first_.load(std::memory_order_relaxed); first != last; ++first) {
      const Waiting event = waiting_[first % kMostWaiting];  // a copy, for f may need the place
      first_.store(first + 1, std::memory_order_release);
      act(event, f);
    }
  }
  /// As after init(): the piano's reset(), no event waits, and time begins at 0. The same events bring
  /// the same bits again.
  void reset() noexcept BDSM_NONBLOCKING;

  /// The piano. To look at only after finish(), but for knocks().sound(), and to change only then or in
  /// changed().
  [[nodiscard]] Piano& piano() noexcept BDSM_NONBLOCKING { return piano_; }
  /// The same, to look at only.
  [[nodiscard]] const Piano& piano() const noexcept BDSM_NONBLOCKING { return piano_; }
  /// The case, whose sound may be read as the ears' is.
  [[nodiscard]] const CaseAhead& knocks() const noexcept BDSM_NONBLOCKING { return piano_.knocks(); }
  /// Events that found no room since init().
  [[nodiscard]] std::int64_t lost() const noexcept BDSM_NONBLOCKING { return lost_; }

  /// The most that ears may be ahead of their forces [samples].
  static constexpr int kMostAhead = 16 * kBlock;

 private:
  static constexpr int kMessage = -1;  ///< Waiting::what of a message,
  static constexpr int kLinger = -2;   ///< and of a linger_for(), whose value is its time [s]

  /// An event that waits for its block.
  struct Waiting {
    std::int64_t sample = 0;  ///< when it acts, counted from the reset
    double value = 0.0;       ///< a change's
    int what = kMessage;      ///< which change it is, or one of the two above
    TimedMidi message{};      ///< the message
  };

  /// How the ears' time runs against the blocks', found by looking at a stretch in which it repeats: the
  /// least delay with which every call finds its sound, and how far ahead of the blocks the sound goes.
  /// False for ears that no delay up to kMostAhead helps, or that are further ahead.
  static bool find_delays(const Ears& ears, int& delay, int& ahead) noexcept;

  /// Puts an event into the ring, at `offset` samples from the coming play()'s first.
  bool wait_for_block(Waiting event, std::int64_t offset) noexcept BDSM_NONBLOCKING;

  /// An event of the ring takes effect: a message through `message`, all else by itself.
  template <class F>
  void act(const Waiting& event, F&& message) noexcept BDSM_NONBLOCKING {
    if (event.what == kMessage) {
      message(event.message);
    } else if (event.what == kLinger) {
      piano_.linger_for(event.value);
    } else if (changed_ != nullptr) {
      changed_(owner_, event.what, event.value);
    }
  }

  /// The next block begins (rt::ListSpec::begin), on whatever thread.
  rt::NextList begin_block() noexcept BDSM_NONBLOCKING;

  // -- For good, from init() ------------------------------------------------------------------------
  Ears* ears_ = nullptr;                                                     ///< who listens
  void* owner_ = nullptr;                                                    ///< whose changes these are,
  void (*changed_)(void*, int, double) noexcept BDSM_NONBLOCKING = nullptr;  ///< and what they do
  int delay_ = 0;                                                            ///< delay()
  bool ready_ = false;                                                       ///< ready()
  std::unique_ptr<HeapArena> memory_;                                        ///< the ring's
  std::span<Waiting> waiting_;  ///< event number n at n % kMostWaiting

  Piano piano_;  ///< the piano

  // -- The audio thread's ---------------------------------------------------------------------------
  std::int64_t now_ = 0;      ///< time()
  std::int64_t allowed_ = 0;  ///< blocks that may begin, since the reset
  std::int64_t needed_ = 0;   ///< blocks without which some sound up to heard() would be missing
  std::uint64_t rounds_ = 0;  ///< the job's rounds before the reset: block k is its round rounds_ + k + 1
  std::int64_t lost_ = 0;     ///< lost()
  double lingers_s_ = 0.0;    ///< what linger_for() has said last [s]

  // -- The ring's ends ------------------------------------------------------------------------------
  /// Events taken out so far: written by whoever begins a block, read by the audio thread.
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> first_{0};
  /// Events sent so far: the other way round.
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> last_{0};

  rt::ListJob job_;  ///< the threads' part. The last member: its end waits until nobody is at work here
};

// ===========================================================================================================
// Plan time
// ===========================================================================================================

/// Declared in the class.
template <BoardInLoop Board, SoundInLoop Ears>
Status FullPlayer<Board, Ears>::init(const FullPlayerPlan& plan, Board& board, Ears& ears) noexcept {
  ready_ = false;
  job_.unbind();
  ears_ = &ears, owner_ = plan.owner, changed_ = plan.changed;
  int ahead = 0;
  if (plan.max_participants < 1 || plan.max_participants > rt::ListJob::kMaxParticipants ||
      plan.spare_blocks < 0 || plan.spare_blocks > kMostSpare || !find_delays(ears, delay_, ahead))
    return Status::invalid_argument;
  delay_ += plan.spare_blocks * kBlock;

  // The case has to be as far ahead as the ears, and its sound must stay as long.
  FullPianoPlan its = plan.piano;
  its.case_delay = std::max(its.case_delay, ahead);
  its.case_kept = kKept;
  if (const Status s = piano_.init(its, board, ears); s != Status::ok) return s;

  memory_.reset(new (std::nothrow) HeapArena(Arena::bytes_for<Waiting>(kMostWaiting)));
  if (memory_ == nullptr) return Status::out_of_memory;
  waiting_ = memory_->template alloc<Waiting>(kMostWaiting);
  if (memory_->failed()) return Status::out_of_memory;

  rt::ListSpec work;
  work.ctx = this;
  work.begin = [](void* me, int /*participant*/) noexcept BDSM_NONBLOCKING {
    return static_cast<FullPlayer*>(me)->begin_block();
  };
  work.next = [](void* me, int /*participant*/) noexcept BDSM_NONBLOCKING {
    return static_cast<FullPlayer*>(me)->piano_.next();
  };
  work.unit = [](void* me, int unit, int /*participant*/) noexcept BDSM_NONBLOCKING {
    static_cast<FullPlayer*>(me)->piano_.unit(unit);
  };
  work.next_beside = [](void* me, int /*participant*/) noexcept BDSM_NONBLOCKING {
    return static_cast<FullPlayer*>(me)->piano_.next_beside();
  };
  work.unit_beside = [](void* me, int unit, int /*participant*/) noexcept BDSM_NONBLOCKING {
    static_cast<FullPlayer*>(me)->piano_.unit_beside(unit);
  };
  work.max_participants = plan.max_participants;
  if (const Status s = job_.init(work); s != Status::ok) return s;
  lost_ = 0, lingers_s_ = 0.0;
  ready_ = true;
  reset();
  return Status::ok;
}

/// Declared in the class. A call that ends at sample t has t / kBlock blocks whose events are all known.
/// Of their sound, heard_after() of that number less t is what is there beyond the call's end; the least
/// of it over all t is what the delay has to make up for.
template <BoardInLoop Board, SoundInLoop Ears>
bool FullPlayer<Board, Ears>::find_delays(const Ears& ears, int& delay, int& ahead) noexcept {
  std::int64_t late = 0, far = kBlock;
  for (std::int64_t t = 0; t < 4 * kMostAhead; ++t)  // ears that go in ticks repeat themselves by then
    late = std::max(late, t - ears.heard_after(t / kBlock));
  for (std::int64_t b = 0; b < 4 * kMostAhead / kBlock; ++b)
    far = std::max(far, ears.heard_after(b) - b * kBlock);
  delay = static_cast<int>(late), ahead = static_cast<int>(far);
  return late <= kMostAhead && far <= kMostAhead;
}

// ===========================================================================================================
// The audio thread
// ===========================================================================================================

/// Declared in the class.
template <BoardInLoop Board, SoundInLoop Ears>
bool FullPlayer<Board, Ears>::wait_for_block(Waiting event, std::int64_t offset) noexcept BDSM_NONBLOCKING {
  if (!ready_) return false;
  const std::uint64_t last = last_.load(std::memory_order_relaxed);
  // Acquire: a place that has been given back has been read to its end.
  if (last - first_.load(std::memory_order_acquire) == kMostWaiting) {
    ++lost_;
    return false;
  }
  event.sample = now_ + std::max<std::int64_t>(offset, 0);
  waiting_[last % kMostWaiting] = event;
  last_.store(last + 1, std::memory_order_release);
  return true;
}

/// Declared in the class. The blocks whose events are all known may begin. The caller works along until
/// those are heard whose sound the host wants now: that may be fewer (the overview, "Any buffer").
template <BoardInLoop Board, SoundInLoop Ears>
void FullPlayer<Board, Ears>::play(int samples, int participants) noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  const DenormalGuard small_numbers;  // near zero is zero, here and on the workers (rt/denormal.hpp)
  now_ += std::clamp(samples, 0, kMostSamples);
  const std::int64_t known = now_ / kBlock, before = allowed_;
  // Whatever the executor answers, the blocks get done: by this thread if by nobody else.
  if (known > before) (void)job_.allow(static_cast<int>(known - before), participants);
  allowed_ = known;
  while (ears_->heard_after(needed_) < heard()) ++needed_;
  (void)job_.work_until(rounds_ + static_cast<std::uint64_t>(needed_));
  // Alone there is nobody to leave the rest to. The next call would have to do it, and quiet() could
  // never say that nothing is left.
  if (participants <= 1) return job_.finish();
  if (known > before) (void)job_.work_until_joined(rounds_ + static_cast<std::uint64_t>(before) + 1);
}

/// Declared in the class.
template <BoardInLoop Board, SoundInLoop Ears>
void FullPlayer<Board, Ears>::reset() noexcept BDSM_NONBLOCKING {
  if (!ready_) return;
  finish();
  piano_.linger_for(lingers_s_);  // the event that says so may be one of those that go now
  piano_.reset();
  now_ = allowed_ = needed_ = 0;
  rounds_ = job_.allowed();
  first_.store(0, std::memory_order_relaxed);
  last_.store(0, std::memory_order_relaxed);
}

// ===========================================================================================================
// Whoever begins a block
// ===========================================================================================================

/// Declared in the class. All events of the block are in the ring: it has been allowed after they had
/// been sent. Behind them may be some of later blocks, which stay. An event that was sent for an earlier
/// sample than the one before it has its turn behind that one, and then no sample is left to pass.
template <BoardInLoop Board, SoundInLoop Ears>
rt::NextList FullPlayer<Board, Ears>::begin_block() noexcept BDSM_NONBLOCKING {
  const std::int64_t start = piano_.time();
  const std::uint64_t last = last_.load(std::memory_order_acquire);
  std::uint64_t first = first_.load(std::memory_order_relaxed);
  piano_.open();
  for (; first != last; ++first) {
    const Waiting& event = waiting_[first % kMostWaiting];
    if (event.sample >= start + kBlock) break;
    piano_.pass(static_cast<int>(event.sample - piano_.time()));
    act(event, [this](const TimedMidi& message) noexcept BDSM_NONBLOCKING { piano_.message(message); });
  }
  first_.store(first, std::memory_order_release);
  return piano_.go();
}

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
