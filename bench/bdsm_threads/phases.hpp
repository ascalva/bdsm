#pragma once
// -- Bench / bdsm_threads: where a sample's time goes on several cores --------------------------------------
// OBJECT:    PhaseProbe, the real-time pool's wait policy (TimedSpin) with every phase unit and every wait of
//            every participant timed; PhaseTimes, what a run's participants wrote; and PhaseSums, those times
//            by phase of the plan: the work all of them did, the driver's own units, its waits, and the rest
//            of its time.
// INVARIANT: the probe changes no bit: a wait policy carries no arithmetic (rt/sync.hpp), so a probed job
//            runs the plain one's units in its protocol, and probes_keep_the_bits() holds a probed scene to
//            a plain one; each participant writes its own granules only; a probe costs its two counter reads,
//            which are inside the times it gives, so the probed runs stand beside plain ones of the same
//            rounds.
// ENFORCED:  static: PhaseProbe is an rt::WaitPolicy; test: ctest's bdsm_threads_smoke, whose "phases" part
//            runs probes_keep_the_bits(); review: report only.
// SEE:       main.cpp ("phases"); unit_costs.hpp (one participant, unit by unit); bdsm/junctions/job_plan.hpp
//            (JobPhase); bdsm/junctions/cluster_job.hpp (the sample loop that opens the phases); ADR-0003 3.2
//            (the serial step by phase), 3.5 (the model these numbers feed), 3.7 (what a join costs).
//
// A sample on P cores is a loop on one of them, the cluster's driver. It does what must be done in order (the
// contacts' solve, the host rows, the hooks), and opens phases: sets of units that every participant claims
// from, the driver among them. A phase ends when the last unit is counted, so per sample
//
//   time = rest + sum over the phases of (the driver's units + the driver's wait)
//
//   rest             what the driver does alone, between the phases and in opening them
//   driver's units   its share of the phase's work
//   driver's wait    from its last unit until every other participant's is counted
//
// With the work shared out evenly the wait would be a join and nothing else. It is longer where another
// participant came late, had a longer share, or took longer over the same units because their data was in
// another core's cache. The third shows in the work itself: the units' times summed over all participants,
// against the same sum at one participant. Their ratio is ADR-0003 3.5's e(P), here per phase.
//
// The other participants' time without a unit (waiting for a phase to open) is `idle`: they spin through it,
// so it is CPU time the load costs beyond its work.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/sync.hpp"

#include "bdsm_threads/crew.hpp"
#include "bdsm_threads/machine.hpp"

namespace bdsmbench {

/// The stopwatch's counter read without the barrier that orders it after the work before it (an isb on Apple
/// silicon: about 30 ns with what it stops, against a string unit's 50). A read may then run some
/// instructions early, at a unit's start as at its end, which the sums over a run even out.
[[nodiscard]] inline std::uint64_t probe_now() noexcept BDSM_NONBLOCKING {
#if defined(__aarch64__)
  std::uint64_t v = 0;
  __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v) : : "memory");
  return v;
#else
  return bdsm::pools::counter_now();
#endif
}

/// What the participants of a run did, each in granules of its own, in the stopwatch's ticks. One per process
/// (PhaseProbe::into): a wait policy is made for each participant of each job and is told nothing but its
/// pool's own context.
struct PhaseTimes {
  /// One participant's.
  struct alignas(bdsm::rt::kSharingGranule) Own {
    std::array<std::uint64_t, bdsm::kJobPhases> units{};  ///< per JobPhase: in its units
    std::array<std::uint64_t, bdsm::kJobPhases>
        waits{};  ///< per JobPhase: the driver's, for the others' counts
    std::array<std::uint32_t, bdsm::kJobPhases> claimed{};  ///< per JobPhase: the units it ran
    std::uint64_t idle = 0;                                 ///< with nothing to claim
  };
  std::array<Own, kMaxParticipants> of{};  ///< by participant
};

/// TimedSpin with the times of its participant's units and waits added to *into (the overview). A policy for
/// the real-time pool's jobs: it reads the pool's context as TimedSpin does.
class PhaseProbe {
 public:
  static constexpr bool kSerial = false;   ///< the threaded protocol
  static constexpr bool kRealtime = true;  ///< TimedSpin's: it never blocks
  static inline PhaseTimes* into =
      nullptr;  ///< set before the first job of a binding, unchanged until its end
  /// Whether the next job's times are kept, set by the caller between jobs (relaxed: a job's publication
  /// carries it to the participants of that job).
  static inline std::atomic<bool> keep{false};

  /// `wait_ctx`: the pool's, for TimedSpin.
  explicit PhaseProbe(void* wait_ctx) noexcept
      : spin_(wait_ctx), keep_(keep.load(std::memory_order_relaxed)) {}

  /// TimedSpin's advice.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept
      BDSM_NONBLOCKING {
    return spin_.before_claim(at);
  }
  /// The counter at a phase unit's start and end. A driver's or a trailing unit's own bounds carry the
  /// sub-block's ticket, whose kind is no phase's: passed over.
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    spin_.unit_boundary(at);
    const auto k = static_cast<std::size_t>(bdsm::rt::ticket_kind(at.ticket));
    if (!keep_ || at.ticket == 0 || k >= static_cast<std::size_t>(bdsm::kJobPhases)) return;
    const std::uint64_t now = probe_now();
    if (at.what == bdsm::rt::Switch::unit_begin) {
      begin_ = now;
      return;
    }
    PhaseTimes::Own& own = into->of[static_cast<std::size_t>(at.participant)];
    own.units[k] += now - begin_;
    ++own.claimed[k];
  }
  /// TimedSpin's wait, timed: a driver's for its phase's count, and a participant's for work.
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done, bdsm::rt::Progress& progress) noexcept {
    if (!keep_) return spin_.wait_for(at, done, progress);
    const std::uint64_t t0 = probe_now();
    spin_.wait_for(at, done, progress);
    const std::uint64_t t = probe_now() - t0;
    PhaseTimes::Own& own = into->of[static_cast<std::size_t>(at.participant)];
    if (at.what == bdsm::rt::Switch::wait_count) {
      const auto k = static_cast<std::size_t>(bdsm::rt::ticket_kind(at.ticket));
      if (k < own.waits.size()) own.waits[k] += t;
    } else if (at.what == bdsm::rt::Switch::wait_work) {
      own.idle += t;
    }
  }
  void signal(bdsm::rt::Progress& progress) noexcept BDSM_NONBLOCKING { spin_.signal(progress); }
  void relax() noexcept BDSM_NONBLOCKING { spin_.relax(); }

 private:
  bdsm::pools::TimedSpin spin_;
  std::uint64_t begin_ = 0;  ///< the running unit's start
  bool keep_;                ///< `keep` as the job began
};
static_assert(bdsm::rt::WaitPolicy<PhaseProbe>);

/// A run's times by phase, in microseconds per sample (the overview's equation).
struct PhaseSums {
  std::array<double, bdsm::kJobPhases> work{};    ///< the units' times, over every participant
  std::array<double, bdsm::kJobPhases> driver{};  ///< of it, participant 0's
  std::array<double, bdsm::kJobPhases> wait{};    ///< participant 0's waits for the phase's count
  double rest = 0.0;                              ///< participant 0's time in neither
  double idle = 0.0;                              ///< the other participants' without a unit, summed
  double sample = 0.0;                            ///< the jobs' time

  /// The sums of `times` over `samples` samples of jobs that took `job_us` microseconds in all, participant 0
  /// their driver (a job of one cluster: its caller drives it).
  PhaseSums(const PhaseTimes& times, int participants, double samples, double job_us) {
    const auto us = [samples](std::uint64_t ticks) { return stopwatch().us(0, ticks) / samples; };
    sample = job_us / samples;
    rest = sample;
    for (std::size_t k = 0; k < work.size(); ++k) {
      for (int p = 0; p < participants; ++p) work[k] += us(times.of[static_cast<std::size_t>(p)].units[k]);
      driver[k] = us(times.of[0].units[k]);
      wait[k] = us(times.of[0].waits[k]);
      rest -= driver[k] + wait[k];
    }
    for (int p = 1; p < participants; ++p) idle += us(times.of[static_cast<std::size_t>(p)].idle);
  }
};

}  // namespace bdsmbench
