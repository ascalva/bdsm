#pragma once
// -- Runtime / sync: the job protocol's words, its claim tickets and its wait policies ----------------------
// OBJECT:    the shared words the job protocol synchronizes on (claim, release and captured words
//            holding 64-bit tickets; completion counts, one per owner; the parking policies'
//            progress word), the claim and count operations on them, the switch points at which job
//            code calls its wait policy, the WaitPolicy concept, and the core's two policies:
//            SpinWait (a pure spin) and SerialSync (one participant, no atomic).
// INVARIANT: tickets order by generation, then phase instance, then kind, compared as one unsigned
//            integer; try_claim succeeds only over an older ticket, so a word's ticket only grows
//            and a participant of an older job (a straggler) never claims; a count is advanced by its
//            owner alone, with a release store (no read-modify-write on a shared line), and compared
//            modulo 2^32; every word another participant writes sits alone in its 128-byte granule;
//            a policy carries no arithmetic.
// ENFORCED:  static: the static_asserts below (the bit layout; the generation dominating the order;
//            each word exactly one granule; WaitPolicy<SpinWait> and <SerialSync>); test:
//            test_executor.cpp's "claim tickets: layout, order and limits" and "try_claim succeeds
//            only over an older ticket; words fill their granule" (advance's wrap at 2^32 too); the
//            protocol mutants, checked patches built against test_mutants.cpp (scripts/mutants): M5,
//            advance's store made relaxed, caught by ThreadSanitizer, and M6a, try_claim over any
//            other ticket, caught by the watchdog, ThreadSanitizer and a straggler's units
//            (mutant_M6a_straggler runs in ctest's tsan label as an expected failure).
// SEE:       ADR-0003 5.2 (the protocol) with its protocol note of 2026-12-19 (the 64-bit tickets),
//            5.3 (wait policies), 3.7 (what a shared line and a shared counter cost), 5.7 (the
//            Cortex-M7); job.hpp (the job code that uses all of this); executor.hpp (who hands out the
//            generations); pools/include/bdsm/pools/park_wait.hpp (the policy that parks).
//
// The job protocol lets 1 to P threads (participants) run one job, a sub-block of the engine's
// work, and get the serial order's bits whoever runs which unit (job.hpp). They synchronize only
// through the words below: a participant claims a unit by writing a ticket into the unit's claim
// word, a driver opens a phase by writing a ticket into its cluster's release word, and a
// participant that completes a unit advances its own completion count.
//
// Tickets. A ticket names one claim of one job, as one 64-bit unsigned integer:
//
//   bit   63 ............. 20   19 .............. 6   5 ........ 0
//         generation (44)       phase instance (14)   kind (6)
//
//   generation  the job's: 1, 2, ... per executor (JobCall::generation), up to kMaxGeneration
//   instance    the phase instances a cluster's driver has opened in this job, counted from 1; 0 for
//               the sub-block scope; kMaxInstance only in end_ticket
//   kind        a cluster's phase kind, 0 .. kMaxPhaseKinds - 1 (61), which fixes the phase's unit
//               set (job.hpp's rule R2); kKindSubBlock (62), the sub-block scope; kKindEnd (63), the
//               release word's end
//
// Compared as unsigned integers, tickets order by generation first, then instance, then kind. Within
// job g, in order:
//
//   first_ticket(g) = (g, 0, 0) < subblock_ticket(g) = (g, 0, 62) < (g, 1, k) < (g, 2, k') < ...
//     < end_ticket(g) = (g, 16383, 63) < first_ticket(g + 1)
//
// Why 64 bits (ADR-0003 5.2's protocol note, its question 1(a)). With a 32-bit generation compared
// in modular order, a unit whose phase stays closed for about 12 hours of one-sample jobs at 48 kHz
// (16 days of 32-sample jobs) would refuse every claim once it opened, and the block would hang; the
// sub-stepped keys' run units while no key is struck are such units. 44 bits last 11.6 years of
// one-sample jobs at 48 kHz.
//
// Claims. A unit's claim word holds the ticket of its last claim; zero is older than every ticket a
// job makes (generations start at 1). try_claim(w, t) succeeds only if the word holds an older ticket,
// and writes t. Tickets only grow, generations per job and instances within a job, so a unit is
// claimed at most once per ticket. A claim succeeds only over an older ticket, so a straggler, whose
// tickets are older than every unit's once its job has closed, never claims (2.4 item 10). Precisely:
// a straggler (a participant still inside a job that has closed) makes no phase ticket, since it
// claims only in a phase whose release word carries its generation (job.hpp's R4) and every release
// word is at end or past it; and its sub-block ticket is no newer than any sub-block word, since
// every sub-block unit was claimed in its job. The scopes differ only in the ticket a claim carries
// (job.hpp has the details):
//
//   scope       ticket         a unit is claimed
//   phase       (g, i, kind)   once in each phase instance that opens its table
//   sample      (g, i, kind)   by its table's opening phase in a sample, then held through the
//                              table's continuing phases of that sample
//   sub-block   (g, 0, 62)     once per job: claimable drivers, trailing units, whole-sub-block steps
//
// The words. Each word another participant writes is a struct aligned to the sharing granule, which
// the arena carves on granules of its own (arena.hpp): one atomic update took 7.6-11.8 ns with another
// thread's word in its 128-byte line, 2.0 ns on lines of its own (ADR-0003 3.7).
//
//   word              one per                 holds                            written by   read by
//   claim             unit, sub-block unit    its last claim's ticket          claimants    claimants
//   release           cluster                 its open phase's ticket, or end  its driver   everyone
//   captured          cluster                 (g, s, 0): s samples captured    its driver   trailers,
//                                                                                           holders
//   count             cluster x participant   units completed, mod 2^32        its owner    the driver
//   sub-block count   participant             sub-block units completed        its owner    caller
//   progress          job plan                a counter that parkers sleep on  signal()     ParkWait
//
// (Trailers: the trailing units, which read their cluster's captures (job.hpp); holders: the participants
// holding sample-scope units, whose hold ends with the sample's capture; the caller: participant 0.)
//
// Completion counts. A driver waits for a phase's units by summing its cluster's counts, one per
// participant, each written only by its owner with a release store of its value plus one (advance):
// no read-modify-write on a shared line. ADR-0003 3.7 measured this form at 268 ns per sample against
// 372 for one shared counter (4 threads). Counts are never reset: they wrap at 2^32, and the reader
// compares differences in 32-bit unsigned arithmetic, which is exact as long as fewer than 2^32 units
// complete between its baseline and its check (a job completes far fewer).
//
// Switch points and wait policies. The job code calls its wait policy at fixed points: before each
// claim attempt (before_claim), as a claimed unit starts and once it is counted (unit_boundary), at
// each wait (wait_for), and after each store someone may wait on (signal). The policy is a template
// parameter of the job code (ADR-0003 5.3), so a pool chooses how to wait with no virtual call, and
// the tests delay, reorder, skip and stop participants at those points. A policy carries no
// arithmetic: the job code never templates the units' work on it (job.hpp), so every instantiation
// runs the same machine code for it.
//
//   policy           kSerial  kRealtime  waits by                       run by
//   SpinWait         false    true       spinning (cpu_relax)           the tests' harnesses and pools
//   TimedSpin        false    true       SpinWait's spin, timed         pools/'s RealtimePool, for the plugin
//   SerialSync       true     true       never: one participant, every  SerialExecutor; the Cortex-M7
//                                        wait already met
//   ParkWait         false    false      spinning, then parking on the  pools/'s OfflinePool; the
//                                        progress word                  tests' pools
//   HookedSpinWait   false    false      spinning, the tests' controls  the test pool (tests/cpp)
//   TurnWait         false    false      giving the turn to another     the tests' turns pool (tests/cpp)
//
// The Cortex-M7 (BDSM_EMBEDDED) runs SerialSync only: none of the 64-bit words here is carved or
// touched there (an instantiated 64-bit atomic needs a library call newlib lacks, ADR-0003 5.7).
// ARMv7E-M has no 64-bit exclusive load and store, so a 64-bit atomic compiles to calls such as
// __atomic_compare_exchange_8, and the link fails (PROGRESS.md, P3.2).
//
// Not here: who does what with the words (job.hpp); the descriptor's publication (executor.hpp,
// JobSlots); parking (pools/include/bdsm/pools/park_wait.hpp).

#include <atomic>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "bdsm/config.hpp"

namespace bdsm::rt {

// ===========================================================================================================
// Claim tickets
// ===========================================================================================================

/// generation(44) | phase instance(14) | kind(6) (5.2's protocol note, 1(a)): 44 bits of generation
/// last 11.6 years of one-sample jobs at 48 kHz; a job opens at most kMaxInstance phase instances
/// per cluster; the kind names the phase kind, which fixes the phase's unit set (R2).
using Ticket = std::uint64_t;

/// The fields' widths in bits: the kind's, the instance's, and the generation's, which takes the
/// rest (44).
inline constexpr unsigned kTicketKindBits = 6;
inline constexpr unsigned kTicketInstanceBits = 14;
inline constexpr unsigned kTicketGenerationBits = 64 - kTicketInstanceBits - kTicketKindBits;  // 44
/// The last generation an executor hands out, 2^44 - 1: past it JobSlots::publish returns 0, and the
/// run() of SerialExecutor and of the tests' executors on JobSlots returns not_ready.
inline constexpr std::uint64_t kMaxGeneration = (std::uint64_t{1} << kTicketGenerationBits) - 1;
/// The largest instance, 16383: end_ticket's. JobPlan keeps the phase instances a job opens below it
/// (JobPlan::kMaxPhasesPerSample).
inline constexpr std::uint32_t kMaxInstance = (1U << kTicketInstanceBits) - 1;
/// The largest kind, 63 (kKindEnd).
inline constexpr std::uint32_t kMaxTicketKind = (1U << kTicketKindBits) - 1;
/// The two kinds no phase has: the sub-block scope's tickets, and the release word's end.
inline constexpr std::uint32_t kKindSubBlock = kMaxTicketKind - 1;
inline constexpr std::uint32_t kKindEnd = kMaxTicketKind;
/// A cluster's phase kinds are 0 .. kMaxPhaseKinds - 1.
inline constexpr std::uint32_t kMaxPhaseKinds = kKindSubBlock;

/// The ticket of (generation, instance, kind). The arguments must be within kMaxGeneration,
/// kMaxInstance and kMaxTicketKind: the job code checks each limit where it is set (the executor
/// spends no generation beyond kMaxGeneration, the plan bounds the instances a job opens).
/// Nothing masks a field here: one past its width would spill into the next.
[[nodiscard]] constexpr Ticket make_ticket(std::uint64_t generation, std::uint32_t instance,
                                           std::uint32_t kind) noexcept {
  return generation << (kTicketInstanceBits + kTicketKindBits) | std::uint64_t{instance} << kTicketKindBits |
         kind;
}
/// The ticket's generation (its top 44 bits).
[[nodiscard]] constexpr std::uint64_t ticket_generation(Ticket t) noexcept {
  return t >> (kTicketInstanceBits + kTicketKindBits);
}
/// The ticket's phase instance (0 for the sub-block scope).
[[nodiscard]] constexpr std::uint32_t ticket_instance(Ticket t) noexcept {
  return static_cast<std::uint32_t>(t >> kTicketKindBits) & kMaxInstance;
}
/// The ticket's kind: a phase kind, kKindSubBlock or kKindEnd.
[[nodiscard]] constexpr std::uint32_t ticket_kind(Ticket t) noexcept {
  return static_cast<std::uint32_t>(t) & kMaxTicketKind;
}
/// The lowest ticket of generation g: a release word below it has not started g's job.
[[nodiscard]] constexpr Ticket first_ticket(std::uint64_t g) noexcept { return make_ticket(g, 0, 0); }
/// The highest ticket of generation g, kind end: a release word at or above it is closed for g
/// (ended in g, or in a later job), so every wait of g leaves on it (R5).
[[nodiscard]] constexpr Ticket end_ticket(std::uint64_t g) noexcept {
  return make_ticket(g, kMaxInstance, kKindEnd);
}
/// The sub-block scope's ticket: a sub-block unit is claimed once per job, (g, 0, sub-block).
/// Below every phase ticket of g (their instances start at 1), above first_ticket(g).
[[nodiscard]] constexpr Ticket subblock_ticket(std::uint64_t g) noexcept {
  return make_ticket(g, 0, kKindSubBlock);
}

// The layout the comments above state: the widths; a later job's tickets newer than all of an
// earlier one's; and the largest ticket all ones (nothing past it to overflow into).
static_assert(kMaxGeneration == (std::uint64_t{1} << 44U) - 1 && kMaxInstance == 16383 &&
              kMaxTicketKind == 63);
static_assert(make_ticket(1, 0, 0) > make_ticket(0, kMaxInstance, kMaxTicketKind),
              "the generation dominates the order");
static_assert(make_ticket(kMaxGeneration, kMaxInstance, kMaxTicketKind) == ~std::uint64_t{0});

// ===========================================================================================================
// Words
// ===========================================================================================================

/// A ticket alone in its sharing granule: a unit's claim word (5.2 item 3), a cluster's release
/// word (the driver's open phase, or kind end), or its captured word (the samples whose captures
/// the driver has published, as make_ticket(g, samples, 0)). Zero is older than every ticket.
/// Carved from the arena, zeroed (arena.hpp); JobPlan::bind zeroes them again for a new executor,
/// whose generations start again at 1.
struct alignas(kSharingGranule) TicketWord {
  std::atomic<Ticket> ticket{0};  ///< the word's ticket; it only grows (between binds)
};
static_assert(sizeof(TicketWord) == kSharingGranule);

/// A monotone completion count alone in its granule, written only by the participant that owns
/// it and compared modulo 2^32 (5.2 item 5, keyed by cluster and participant).
struct alignas(kSharingGranule) CountWord {
  std::atomic<std::uint32_t> count{0};  ///< units its owner has completed, modulo 2^32 (advance)
};
static_assert(sizeof(CountWord) == kSharingGranule);

/// Claims a unit for ticket t: true if the word held an older ticket and now holds t. An acquire
/// load first (a unit already taken costs no write to its line), then one compare-and-swap with
/// acq_rel. A failed exchange means another claimant got there first: tickets only grow, and a
/// phase closes only once every unit of its set holds its ticket or a later one, so nobody can
/// write a ticket older than t over the value it read (R2, R4).
///
/// Why one compare-and-swap is enough, with no retry: while t's phase (a sub-block unit's: t's job)
/// is open, every earlier phase of the cluster has closed and the next cannot open, so a rival can
/// only have written t itself: the unit is taken for t. A participant of an older job fails here too:
/// its ticket's phase closed with every unit at that ticket or later. Real-time safe: one load and at
/// most one compare-and-swap. Tests: "try_claim succeeds only over an older ticket; words fill their
/// granule"; the mutant M6a (a claim over any other ticket: the order unchecked) is caught by the
/// watchdog and ThreadSanitizer.
[[nodiscard]] inline bool try_claim(TicketWord& w, Ticket t) noexcept {
  Ticket v = w.ticket.load(std::memory_order_acquire);
  if (v >= t) return false;
  return w.ticket.compare_exchange_strong(v, t, std::memory_order_acq_rel, std::memory_order_acquire);
}

/// The owner's advance of its count: its value plus one, stored with release, so the unit's writes
/// happen before the driver's acquire load that sees the count (R7).
///
/// The load is relaxed: only the owner writes the count, so it reads its own last store. The value
/// wraps at 2^32, which the readers' modular comparison expects. The release is the edge that
/// carries a unit's results to its driver: the mutant M5, which stores the count relaxed, gives
/// identical bits in a plain build and is caught only by ThreadSanitizer (PROGRESS.md, P3.2).
inline void advance(CountWord& w) noexcept {
  w.count.store(w.count.load(std::memory_order_relaxed) + 1, std::memory_order_release);
}

/// The word that policies which park sleep on, and their sleeper count, each in its own granule
/// (5.3; ParkWait in pools/). One per job plan. SpinWait and SerialSync never touch it, and it
/// carries no ordering the protocol relies on: the counts' release stores and acquire loads do.
struct alignas(kSharingGranule) Progress {
  /// Advanced by every signal(); a parked waiter sleeps while it holds the value the waiter loaded.
  std::atomic<std::uint32_t> word{0};
  /// The waiters that may be parked (each counts itself in before it parks, out after), on a granule
  /// of its own: signal() wakes only when it is not zero.
  alignas(kSharingGranule) std::atomic<std::uint32_t> sleepers{0};
};

// ===========================================================================================================
// Switch points
// ===========================================================================================================

/// Where a policy is called: the switch points of the test pool's seeded controls (ADR-0003 7.4), and
/// of the tests' turns pool (7.4's deterministic interleaving; tests/cpp/turns.hpp), whose participants
/// hand the turn to one another there. The job code calls before_claim before each claim attempt,
/// unit_boundary as a claimed unit (or a held unit's part) starts and once it is counted, and wait_for
/// at each wait.
enum class Switch : std::uint8_t {
  claim_unit,      ///< before_claim: a phase unit of an open phase
  claim_subblock,  ///< before_claim: a sub-block unit (a driver, a trailing unit or a plain one)
  unit_begin,      ///< unit_boundary: the claimed unit starts (a driver: its loop)
  unit_end,        ///< unit_boundary: the unit is done and counted
  wait_count,      ///< wait_for: a driver waits for its open phase's count
  wait_capture,    ///< wait_for: a trailing unit waits for its cluster's next capture
  wait_subblock,   ///< wait_for: participant 0 waits for the job's sub-block units
  wait_work,       ///< wait_for: a participant with nothing to claim waits for work or the job's end
};

/// A switch point as the job code describes it. Only a policy that reads it pays for it: SpinWait
/// and SerialSync ignore it, and their calls inline to nothing.
struct SwitchPoint {
  Switch what = Switch::claim_unit;  ///< which point
  /// The participant holds a unit that waits (a driver or a trailing unit) or sample-scope units:
  /// a stop must not fire here (it would hang the block by design, 5.2), and job code ignores one.
  /// A claimed unit cannot be taken back (ADR-0003 5.2, "what the protocol cannot absorb"), so a
  /// test's stop fires only where this is false; and the job code claims anyway on a leave advice
  /// here.
  bool holding = false;
  std::int32_t participant = 0;  ///< the participant's index in this job (0 is the caller)
  std::int32_t cluster = -1;     ///< the cluster concerned; -1 for none (a plain sub-block unit)
  /// The unit's index in its table or among the sub-block units (a trailing unit's own at
  /// wait_capture); -1 for none.
  std::int32_t unit = -1;
  std::int32_t sample = -1;      ///< the cluster's sample where the participant knows it; else -1
  Ticket ticket = 0;             ///< the claim's ticket, or the one the wait is for
  std::uint64_t generation = 0;  ///< the job's generation
};

/// What before_claim advises.
enum class ClaimAdvice : std::uint8_t {
  claim,  ///< try the claim
  skip,   ///< pass over this unit for now (a perturbed claim order); it is offered again later
  leave,  ///< stop for the rest of the job; honoured only where the participant holds nothing
};

// ===========================================================================================================
// Wait policies
// ===========================================================================================================

/// A predicate that always holds: the WaitPolicy concept below checks wait_for with it (any
/// callable predicate works in its place).
struct AlwaysDone {
  /// Always true.
  [[nodiscard]] bool operator()() const noexcept { return true; }
};
/// What a wait policy provides (5.3; the P3 plan, P3.2). A participant constructs one per job from
/// JobCall::wait_ctx (the executor's state for its policy; null for SpinWait and SerialSync).
/// - kSerial: one participant at compile time; claims succeed with no atomic and waits are met in
///   serial order, so the job code touches no protocol word (SerialExecutor, the Cortex-M7).
/// - kRealtime: no blocking call anywhere. The plugin's real-time pool (pools/'s RealtimePool)
///   static-asserts it (the protocol note's question 2(a)): instantiated with ParkWait, which
///   declares it false (test_park_wait.cpp checks that), it does not compile (the mutant W7).
/// - before_claim, unit_boundary: the switch points (SwitchPoint).
/// - wait_for(at, done, progress): returns once done() holds; may park on progress.word. At wait_work, in
///   a job that goes ahead, it may also give up before that: there a participant holds nothing, and nobody
///   waits for it. Its before_claim says `leave` from then on, and the job lets the participant go
///   (list_job.hpp). Not in a job that goes sample by sample: a worker may hold units at wait_work there
///   that others need (job.hpp).
/// - signal(progress): after a store someone may wait on (a count, a release, a capture).
/// - relax(): the spin hint.
/// Every member is noexcept and called only from job code, which is BDSM_NONBLOCKING: a policy's
/// members must be nonblocking too, or the job's instantiation fails -Werror=function-effects,
/// except the parks of the non-real-time policies, each a named escape (5.2's protocol note).
template <class W>
concept WaitPolicy =
    std::is_nothrow_constructible_v<W, void*> && std::same_as<std::remove_cv_t<decltype(W::kSerial)>, bool> &&
    std::same_as<std::remove_cv_t<decltype(W::kRealtime)>, bool> &&
    requires(W& w, const SwitchPoint& at, Progress& progress) {
      { w.before_claim(at) } noexcept -> std::same_as<ClaimAdvice>;
      { w.unit_boundary(at) } noexcept;
      { w.wait_for(at, AlwaysDone{}, progress) } noexcept;
      { w.signal(progress) } noexcept;
      { w.relax() } noexcept;
    };

/// The spin hint: isb on arm64 (1-5% better than none, 5.3), pause on x86-64; nothing elsewhere
/// (the Cortex-M7 never spins).
/// A short delay between two checks of a spin loop. Not wfe: after a plain load, wfe waits for the
/// next event or interrupt, which Linux's arm64 event stream sends every 100 us, about five samples
/// (ADR-0003 5.3).
inline void cpu_relax() noexcept {
#if defined(__aarch64__)
  __asm__ __volatile__("isb" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#endif
}

/// The core's pure spin (5.3). The plug-in's real-time pool runs it with participant 0's waits timed
/// (TimedSpin: pools/include/bdsm/pools/timed_spin.hpp); the tests run it as it is: the probe's regions and
/// RealtimeSanitizer inside jobs (test_pool.cpp's real-time checks), the test pool (its identity check up to
/// the core count), SpinHarness, the serial executor at P = 1 and the mutants' runs. No state, no hooks, no
/// system call; it never parks, so above the core count it can stall (ParkWait is for that): under
/// oversubscription it waits as long as the system deschedules the participant it waits on (5.3).
struct SpinWait {
  static constexpr bool kSerial = false;   ///< any number of participants
  static constexpr bool kRealtime = true;  ///< no blocking call: fit for the real-time pool
  /// Nothing to construct: wait_ctx is null for it.
  explicit SpinWait(void* /*wait_ctx*/) noexcept {}
  /// Always claim: no perturbation.
  [[nodiscard]] ClaimAdvice before_claim(const SwitchPoint& /*at*/) noexcept { return ClaimAdvice::claim; }
  /// Nothing at a unit's start or end.
  void unit_boundary(const SwitchPoint& /*at*/) noexcept {}
  /// Spins until done() holds, a cpu_relax between checks. done() makes the acquire loads (R7).
  template <class Done>
  void wait_for(const SwitchPoint& /*at*/, Done&& done, Progress& /*progress*/) noexcept {
    while (!done()) cpu_relax();
  }
  /// Nothing: a spinning waiter sees the store itself.
  void signal(Progress& /*progress*/) noexcept {}
  /// The spin hint.
  void relax() noexcept { cpu_relax(); }
};

/// The serial executor's policy: P = 1 at compile time. Claims succeed with no atomic, and every
/// wait is already met in serial order (each driver runs before the units that read its captures,
/// R8c), so the job code under it touches no protocol word. The Cortex-M7 builds only this one.
/// Under it the job code runs its serial path (job.hpp, Participant::serial()), which calls only
/// unit_boundary; the other members are no-ops that complete the concept.
struct SerialSync {
  static constexpr bool kSerial = true;    ///< one participant: the job code's serial path
  static constexpr bool kRealtime = true;  ///< no blocking call
  /// Nothing to construct: wait_ctx is null for it.
  explicit SerialSync(void* /*wait_ctx*/) noexcept {}
  /// Always claim (the serial path never asks).
  [[nodiscard]] ClaimAdvice before_claim(const SwitchPoint& /*at*/) noexcept { return ClaimAdvice::claim; }
  /// Nothing at a unit's start or end.
  void unit_boundary(const SwitchPoint& /*at*/) noexcept {}
  /// Returns at once: in serial order every wait is already met (the serial path never waits).
  template <class Done>
  void wait_for(const SwitchPoint& /*at*/, Done&& /*done*/, Progress& /*progress*/) noexcept {}
  /// Nothing: nobody waits.
  void signal(Progress& /*progress*/) noexcept {}
  /// Nothing: nobody spins.
  void relax() noexcept {}
};

static_assert(WaitPolicy<SpinWait> && WaitPolicy<SerialSync>);

}  // namespace bdsm::rt
