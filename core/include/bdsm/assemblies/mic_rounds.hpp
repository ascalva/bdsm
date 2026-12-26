#pragma once
// -- Assemblies / MicRounds: the microphones' filters on the threads that make the board's passes ----------
// OBJECT:    MicRounds, which hands the strings' forces to the microphones' filters sample by sample, lets
//            the board's group of threads work the filters' rounds out beside the passes over the board's
//            modes, and gives the sound when it is asked for.
// INVARIANT: the same bits as with each round worked out at once on the caller's thread, whoever does the
//            work, however late, and however the samples are cut; no round begins before the last one is
//            done, and no sound is taken before its round is; no function of a buffer allocates, locks or
//            calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_mic_rounds.cpp (the bits against one thread, beside a board's passes, with workers
//            late, absent or stopped at random); static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests wherever the compiler has it.
// SEE:       ADR-0007 13 (the microphones that one plays with); output/mic_filters.hpp (the filters, and what
//            a round of them is); rt/ahead_job.hpp ("Two jobs for one group"); live_pass.hpp (the job that
//            goes first).
//
// A sound that leaves the piano is heard some milliseconds later, and the filters can wait for it: they take
// the forces of 64 samples together, and what comes out is due only after the next sixteen. So their work
// fits into the gaps that the passes leave, and it need not be on any thread of the strings.
//
//   the caller         | put 64 samples ... begin | put 64 samples ... begin | ...      take, for each buffer
//   the board's group  |                          | the round's units, between the passes | ...
//
// A round comes in steps, each of which needs all of the one before it (mic_filters.hpp). The units of a step
// can be done side by side, and none takes much more than 5 us, so that a pass never waits longer than that
// for a thread. All steps are one round of the job, whose groups follow each other (AheadSpec::in_order): the
// caller opens it once and need not come by in between.
//
// If a round is not done when it is wanted, because the next one begins or its sound is asked for, the caller
// does what nobody has taken, and waits for the rest, as for a pass.
//
// Not here: the filters themselves, where their tables come from, and what becomes of the sound: level, place
// between the speakers, mix.

#include <concepts>
#include <cstddef>

#include "bdsm/config.hpp"
#include "bdsm/rt/ahead_job.hpp"
#include "bdsm/rt/arena.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

/// Filters that take samples one by one and work in rounds: output/mic_filters.hpp says what each function
/// does.
template <class F>
concept FiltersInRounds = requires(F& f, const F& c, const double* x, double* const* out, int i) {
  { c.ready() } -> std::same_as<bool>;
  { c.full() } -> std::same_as<bool>;
  { c.needs_round(i) } -> std::same_as<bool>;
  { c.groups() } -> std::same_as<int>;
  { c.units_of(i) } -> std::same_as<int>;
  { c.cost_of(i) } -> std::same_as<int>;
  f.put(x);
  f.begin();
  f.unit(i);
  f.take(out, i);
  f.clear();
};

/// The rounds of some filters, as a job of the board's group (the overview). It holds no numbers of its own:
/// the filters, the arena and the job that it stands behind must outlive it, or an unbind(). One thread, the
/// caller's, at a time. Neither copyable nor movable: the job holds its address.
template <FiltersInRounds F>
class MicRounds {
 public:
  MicRounds() noexcept = default;
  MicRounds(const MicRounds&) = delete;
  MicRounds& operator=(const MicRounds&) = delete;

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The arena bytes that init() takes; 0 if it would refuse.
  [[nodiscard]] static std::size_t required_bytes(F& f, int max_participants) noexcept {
    MicRounds x;
    x.filters_ = &f;
    return f.ready() ? rt::AheadJob::required_bytes(x.spec(max_participants)) : 0;
  }
  /// The rounds of f, which has none under way, for at most max_participants threads, the caller among them.
  /// invalid_argument for filters that are not ready() or a number outside 1 .. AheadJob::kMaxParticipants;
  /// out_of_memory for an arena too small. Either leaves it unusable (ready() is false).
  Status init(Arena& arena, F& f, int max_participants) noexcept {
    unbind();
    filters_ = nullptr, participants_ = 1;
    if (!f.ready()) return Status::invalid_argument;
    filters_ = &f, most_ = max_participants;
    const Status s = job_.init(arena, spec(max_participants));
    if (s != Status::ok) filters_ = nullptr;
    return s;
  }
  /// init() has succeeded, and no later one failed.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return filters_ != nullptr; }
  /// The group: the workers of `first`, which is bound, whenever that job has nothing for them
  /// (AheadJob::bind_behind, with its rules). Off the audio thread, outside a buffer.
  Status bind_behind(rt::AheadJob& first) noexcept {
    rest();
    return job_.bind_behind(first);
  }
  /// No threads but the caller's: it works each round out itself when it is wanted. Off the audio thread,
  /// outside a buffer.
  void unbind() noexcept {
    rest();
    job_.unbind();
  }
  /// The job, for what it tells of itself.
  [[nodiscard]] const rt::AheadJob& job() const noexcept { return job_; }

  // -- The caller's thread ----------------------------------------------------------------------------------

  /// A host's buffer begins, for which the group's pool has begun a block, with so many participants of the
  /// group, the caller among them; at least 1 count, and as many as init() has made room for. A round that
  /// the last buffer has left open is offered again.
  void begin_buffer(int participants) noexcept BDSM_NONBLOCKING {
    participants_ = participants < 1 ? 1 : participants > most_ ? most_ : participants;
    if (job_.is_open()) (void)job_.ask(participants_);
  }
  /// The next sample's forces [N], as many as the filters take. After the last one of a round that round
  /// begins, when the one before it is done.
  void put(const double* forces) noexcept BDSM_NONBLOCKING {
    filters_->put(forces);
    if (!filters_->full()) return;
    rest();
    filters_->begin();
    (void)job_.open(participants_);
  }
  /// The sound of the next n samples, out[m][i] at microphone m [Pa]: as many as have been put in.
  void take(double* const* out, int n) noexcept BDSM_NONBLOCKING {
    if (job_.is_open() && filters_->needs_round(n)) rest();
    filters_->take(out, n);
  }
  /// The round under way is done, and nobody but the caller touches the filters until the next one.
  void rest() noexcept BDSM_NONBLOCKING {
    while (job_.is_open()) job_.close();
  }
  /// F::clear(): all sound forgotten.
  void clear() noexcept BDSM_NONBLOCKING {
    rest();
    filters_->clear();
  }

 private:
  /// A round's units, with this object as their context. Its steps are the job's groups, one after the other,
  /// and have nothing to do before their units or after them.
  rt::AheadSpec spec(int max_participants) noexcept {
    rt::AheadSpec s;
    s.ctx = this;
    s.in_order = true;
    s.prepare = s.finish = s.join = [](void*, int, int) noexcept BDSM_NONBLOCKING {};
    s.unit = [](void* c, int p, int) noexcept BDSM_NONBLOCKING {
      static_cast<MicRounds*>(c)->filters_->unit(p);
    };
    s.groups = filters_->groups();
    s.units_of = [](const void* c, int g) noexcept {
      return static_cast<const MicRounds*>(c)->filters_->units_of(g);
    };
    s.cost_of = [](const void* c, int p) noexcept {
      return static_cast<const MicRounds*>(c)->filters_->cost_of(p);
    };
    s.max_participants = max_participants;
    return s;
  }
  F* filters_ = nullptr;  ///< whose rounds these are; none before init()
  int most_ = 1;          ///< max_participants
  int participants_ = 1;  ///< and in this buffer
  rt::AheadJob job_;      ///< last: its end waits for the workers, which read what stands above
};

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
