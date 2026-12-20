#pragma once
// The job protocol's words and wait policies (ADR-0003 5.2 and 5.3, with 5.2's protocol note of
// 2026-12-19; the P3 plan, P3.2): claim tickets, the words that hold them, completion counts, the
// progress word of the policies that park, the switch points a policy is called at, and the core's
// two policies, SpinWait and SerialSync.
//
// - A claim ticket is generation(44) | phase instance(14) | kind(6), compared as an unsigned
//   integer. A claim succeeds only over an older ticket, so a straggler, whose tickets are older
//   than every unit's once its job has closed, never claims (2.4 item 10).
// - Every word another participant writes sits alone in a sharing granule (kSharingGranule, Apple
//   silicon's 128-byte line), as a struct aligned to it that the arena carves (arena.hpp).
// - A completion count is written by its owner alone, with a release store of its value plus one:
//   no read-modify-write on a shared line (3.7: 268 ns per sample against 372 for a shared counter).
// - A wait policy is a template parameter of the job code (5.3). The core provides two: SpinWait,
//   the pure spin of the plugin's real-time pool, the probe and RealtimeSanitizer, and SerialSync,
//   the serial executor's, which claims without an atomic and never waits. The policies that park
//   (ParkWait, pools/) and the tests' hooked spin policy live outside the core; the concept
//   WaitPolicy states what each provides. A policy carries no arithmetic: the job code never
//   templates the units' work on it (job.hpp), so every instantiation runs the same machine code.
//
// The Cortex-M7 (PM_EMBEDDED) runs SerialSync only: none of the 64-bit words here is carved or
// touched there (an instantiated 64-bit atomic needs a library call newlib lacks, ADR-0003 5.7).

#include <atomic>
#include <concepts>
#include <cstdint>
#include <type_traits>

#include "pm/config.hpp"

namespace pm::rt {

// ---- Claim tickets ------------------------------------------------------------------------------

/// generation(44) | phase instance(14) | kind(6) (5.2's protocol note, 1(a)): 44 bits of generation
/// last 11.6 years of one-sample jobs at 48 kHz; a job opens at most kMaxInstance phase instances
/// per cluster; the kind names the phase kind, which fixes the phase's unit set (R2).
using Ticket = std::uint64_t;

inline constexpr unsigned kTicketKindBits = 6;
inline constexpr unsigned kTicketInstanceBits = 14;
inline constexpr unsigned kTicketGenerationBits = 64 - kTicketInstanceBits - kTicketKindBits;  // 44
inline constexpr std::uint64_t kMaxGeneration = (std::uint64_t{1} << kTicketGenerationBits) - 1;
inline constexpr std::uint32_t kMaxInstance = (1U << kTicketInstanceBits) - 1;
inline constexpr std::uint32_t kMaxTicketKind = (1U << kTicketKindBits) - 1;
/// The two kinds no phase has: the sub-block scope's tickets, and the release word's end.
inline constexpr std::uint32_t kKindSubBlock = kMaxTicketKind - 1;
inline constexpr std::uint32_t kKindEnd = kMaxTicketKind;
/// A cluster's phase kinds are 0 .. kMaxPhaseKinds - 1.
inline constexpr std::uint32_t kMaxPhaseKinds = kKindSubBlock;

/// The ticket of (generation, instance, kind). The arguments must be within kMaxGeneration,
/// kMaxInstance and kMaxTicketKind: the job code checks each limit where it is set (the executor
/// spends no generation beyond kMaxGeneration, the plan bounds the instances a job opens).
[[nodiscard]] constexpr Ticket make_ticket(std::uint64_t generation, std::uint32_t instance,
                                           std::uint32_t kind) noexcept {
  return generation << (kTicketInstanceBits + kTicketKindBits) | std::uint64_t{instance} << kTicketKindBits |
         kind;
}
[[nodiscard]] constexpr std::uint64_t ticket_generation(Ticket t) noexcept {
  return t >> (kTicketInstanceBits + kTicketKindBits);
}
[[nodiscard]] constexpr std::uint32_t ticket_instance(Ticket t) noexcept {
  return static_cast<std::uint32_t>(t >> kTicketKindBits) & kMaxInstance;
}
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
[[nodiscard]] constexpr Ticket subblock_ticket(std::uint64_t g) noexcept {
  return make_ticket(g, 0, kKindSubBlock);
}

static_assert(kMaxGeneration == (std::uint64_t{1} << 44U) - 1 && kMaxInstance == 16383 &&
              kMaxTicketKind == 63);
static_assert(make_ticket(1, 0, 0) > make_ticket(0, kMaxInstance, kMaxTicketKind),
              "the generation dominates the order");
static_assert(make_ticket(kMaxGeneration, kMaxInstance, kMaxTicketKind) == ~std::uint64_t{0});

// ---- Words --------------------------------------------------------------------------------------

/// A ticket alone in its sharing granule: a unit's claim word (5.2 item 3), a cluster's release
/// word (the driver's open phase, or kind end), or its captured word (the samples whose captures
/// the driver has published, as make_ticket(g, samples, 0)). Zero is older than every ticket.
struct alignas(kSharingGranule) TicketWord {
  std::atomic<Ticket> ticket{0};
};
static_assert(sizeof(TicketWord) == kSharingGranule);

/// A monotone completion count alone in its granule, written only by the participant that owns
/// it and compared modulo 2^32 (5.2 item 5, keyed by cluster and participant).
struct alignas(kSharingGranule) CountWord {
  std::atomic<std::uint32_t> count{0};
};
static_assert(sizeof(CountWord) == kSharingGranule);

/// Claims a unit for ticket t: true if the word held an older ticket and now holds t. An acquire
/// load first (a unit already taken costs no write to its line), then one compare-and-swap with
/// acq_rel. A failed exchange means another claimant got there first: tickets only grow, and a
/// phase closes only once every unit of its set holds its ticket or a later one, so nobody can
/// write a ticket older than t over the value it read (R2, R4).
[[nodiscard]] inline bool try_claim(TicketWord& w, Ticket t) noexcept {
  Ticket v = w.ticket.load(std::memory_order_acquire);
  if (v >= t) return false;
  return w.ticket.compare_exchange_strong(v, t, std::memory_order_acq_rel, std::memory_order_acquire);
}

/// The owner's advance of its count: its value plus one, stored with release, so the unit's writes
/// happen before the driver's acquire load that sees the count (R7).
inline void advance(CountWord& w) noexcept {
  w.count.store(w.count.load(std::memory_order_relaxed) + 1, std::memory_order_release);
}

/// The word that policies which park sleep on, and their sleeper count, each in its own granule
/// (5.3; ParkWait in pools/). One per job plan. SpinWait and SerialSync never touch it, and it
/// carries no ordering the protocol relies on: the counts' release stores and acquire loads do.
struct alignas(kSharingGranule) Progress {
  std::atomic<std::uint32_t> word{0};
  alignas(kSharingGranule) std::atomic<std::uint32_t> sleepers{0};
};

// ---- Switch points ------------------------------------------------------------------------------

/// Where a policy is called: the switch points of P1.4's interleaving and of the test pool's seeded
/// controls (7.4). The job code calls before_claim before each claim attempt, unit_boundary as a
/// claimed unit (or a held unit's part) starts and once it is counted, and wait_for at each wait.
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
  Switch what = Switch::claim_unit;
  /// The participant holds a unit that waits (a driver or a trailing unit) or sample-scope units:
  /// a stop must not fire here (it would hang the block by design, 5.2), and job code ignores one.
  bool holding = false;
  std::int32_t participant = 0;
  std::int32_t cluster = -1;  ///< the cluster concerned; -1 for none (a plain sub-block unit)
  std::int32_t unit = -1;     ///< the unit's index in its table or among the sub-block units; -1
  std::int32_t sample = -1;   ///< the cluster's sample where the participant knows it; else -1
  Ticket ticket = 0;          ///< the claim's ticket, or the one the wait is for
  std::uint64_t generation = 0;
};

/// What before_claim advises.
enum class ClaimAdvice : std::uint8_t {
  claim,  ///< try the claim
  skip,   ///< pass over this unit for now (a perturbed claim order); it is offered again later
  leave,  ///< stop for the rest of the job; honoured only where the participant holds nothing
};

// ---- Wait policies ------------------------------------------------------------------------------

/// What a wait policy provides (5.3; the P3 plan, P3.2). A participant constructs one per job from
/// JobCall::wait_ctx (the executor's state for its policy; null for SpinWait and SerialSync).
/// - kSerial: one participant at compile time; claims succeed with no atomic and waits are met in
///   serial order, so the job code touches no protocol word (SerialExecutor, the Cortex-M7).
/// - kRealtime: no blocking call anywhere: the real-time pool static-asserts it (2(a)).
/// - before_claim, unit_boundary: the switch points (SwitchPoint).
/// - wait_for(at, done, progress): returns once done() holds; may park on progress.word.
/// - signal(progress): after a store someone may wait on (a count, a release, a capture).
/// - relax(): the spin hint.
/// Every member is noexcept and called only from job code, which is PM_NONBLOCKING: a policy's
/// members must be nonblocking too, or the job's instantiation fails -Werror=function-effects,
/// except the parks of the non-real-time policies, each a named escape (5.2's protocol note).
struct AlwaysDone {
  [[nodiscard]] bool operator()() const noexcept { return true; }
};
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
inline void cpu_relax() noexcept {
#if defined(__aarch64__)
  __asm__ __volatile__("isb" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#endif
}

/// The core's pure spin (5.3): the plugin's real-time pool, the probe's regions and RealtimeSanitizer
/// run it inside jobs. No state, no hooks, no system call; it never parks, so above the core count
/// it can stall (ParkWait is for that).
struct SpinWait {
  static constexpr bool kSerial = false;
  static constexpr bool kRealtime = true;
  explicit SpinWait(void* /*wait_ctx*/) noexcept {}
  [[nodiscard]] ClaimAdvice before_claim(const SwitchPoint& /*at*/) noexcept { return ClaimAdvice::claim; }
  void unit_boundary(const SwitchPoint& /*at*/) noexcept {}
  template <class Done>
  void wait_for(const SwitchPoint& /*at*/, Done&& done, Progress& /*progress*/) noexcept {
    while (!done()) cpu_relax();
  }
  void signal(Progress& /*progress*/) noexcept {}
  void relax() noexcept { cpu_relax(); }
};

/// The serial executor's policy: P = 1 at compile time. Claims succeed with no atomic, and every
/// wait is already met in serial order (each driver runs before the units that read its captures,
/// R8c), so the job code under it touches no protocol word. The Cortex-M7 builds only this one.
struct SerialSync {
  static constexpr bool kSerial = true;
  static constexpr bool kRealtime = true;
  explicit SerialSync(void* /*wait_ctx*/) noexcept {}
  [[nodiscard]] ClaimAdvice before_claim(const SwitchPoint& /*at*/) noexcept { return ClaimAdvice::claim; }
  void unit_boundary(const SwitchPoint& /*at*/) noexcept {}
  template <class Done>
  void wait_for(const SwitchPoint& /*at*/, Done&& /*done*/, Progress& /*progress*/) noexcept {}
  void signal(Progress& /*progress*/) noexcept {}
  void relax() noexcept {}
};

static_assert(WaitPolicy<SpinWait> && WaitPolicy<SerialSync>);

}  // namespace pm::rt
