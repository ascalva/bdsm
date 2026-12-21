#pragma once
// -- Pools / Block pool: workers that park between blocks of audio and take the jobs within them ------------
// OBJECT:    BlockPool<Wait, Holds>, the rt::Executor the engine's pools are built on: workers it creates
//            at start(), parked between blocks on a 32-bit block word that begin_block() opens, and
//            taking, within a block, every job run() publishes whose cap includes them; OfflinePool, its
//            non-real-time instance (ParkWait<UnitCount> inside jobs), whose workers also park early
//            between a block's jobs and which run() wakes once more per block; the plain values a block
//            leaves behind (BlockInfo, BlockStats, WorkerCounts); UnitCount, the hooks that count each
//            participant's units; and the tests' two seams, the observer (PoolObserver) and the hold
//            points (the Holds parameter, NoHolds by default).
// INVARIANT: a pool never changes a result: run() publishes exactly the cap it is given, and the job
//            code absorbs absent, late and resting workers, so a job's bits are its serial twin's
//            whoever joins; begin_block() wakes at most once per block id, only when participants > 1
//            and a worker has counted itself as a sleeper (it may be asleep), and a worker that parks
//            just as a block opens either sees the open block or is woken (the fence pairing); a worker
//            joins only a block it is admitted to and takes only jobs published while that block is
//            open, none quiesce() has retired; after quiesce() no worker is inside a job function;
//            begin_block, end_block, run, set_block_timing and last_block are nonblocking, with
//            begin_block's wake the one escape a real-time pool (Wait::kRealtime) instantiates and
//            run()'s rejoin wake a second only in the others; once install_fork_guard() has run
//            (pmcore and the tests; never the plugin), a pool from before a fork is dead in the child:
//            it runs jobs on the caller alone, wakes nobody, waits for nothing and never joins its
//            threads.
// ENFORCED:  static: begin_block, end_block, run, set_block_timing and last_block are PM_NONBLOCKING, checked
//            where pools/header_check.cpp and test_block_pool.cpp call them from a nonblocking function under
//            -Werror=function-effects (clang 20+), with the wakes' bodies the only ones exempt
//            (PM_POOLS_ESCAPE_BEGIN/END); the static_asserts below (no serial policy; the records' and words'
//            granules; UnitCount a WaitHooks; the block word's encoding, its facts' slots alternating across
//            the seq's wrap); the rejoin wake is instantiated only when Wait::kRealtime is false (if
//            constexpr, and a static_assert in its body); test: test_block_pool.cpp's cases, on both pools:
//            the serial twin's bits at every P (blocks of one, random caps, early parks, second wakes, rests,
//            a stopped pool, and in forked children a dead one); every JobCall carrying the cap given; the
//            protocol's misuse fuzz, R12 and the counts' wrap through the pools; the fence pairing stopped
//            between its steps by the hold points ("D6b's order", "the worker's half", "D6a's case"); the
//            rest rule (back to back, each worker blocks within 2 x rest_after + 50 ms of its processor time,
//            a margin: about rest_after measured; in blocks shorter than 100 us, one rest per worker per
//            rest_after, each blocking, and few blocks waking a sleeping worker; with idle time, it never
//            rests; on Linux by the pool's measure, the kernel's switches reported: the overview's "One
//            park per block"); the parks and wakes per block id, and "the parking pool's second wake", whose
//            rounds hold the workers in the block before's early park and so pin early_in_block; quiesce()
//            with a straggler; the lifecycle fuzz and 1,000 start-stop cycles; the caller handed over between
//            threads; the forks; the statistics' sequence; the block's facts and kind, and their two slots
//            across the seq's wrap; no allocation after start (T5's hook); and the pool's mutants, checked
//            patches of this file (scripts/mutants, W1-W6: a wake without the sleeper check, the sleepers
//            read before the word's store, quiesce() without its floor, no rest, a smaller cap published, a
//            dead pool that waits or joins), each of which its case must fail; review: the fences
//            (ThreadSanitizer models none): the fence pairing of begin_block and the workers' park, and of
//            run()'s rejoin, and quiesce()'s seq_cst pair.
// SEE:       ADR-0003 5.2 (the executor interface; its protocol note of 2026-12-19: begin_block's wake
//            and its fence pairing, quiesce; its P6 note of 2026-12-20: items (i) the rest rule and (j)
//            the offline pool's parks and wakes), 5.3 (spinning and parking), 5.4 (absent workers),
//            5.7 (the offline pools), 5.8 (the audio-path rules); rt/executor.hpp (Executor, BlockGate,
//            JobSlots: what every pool shares); park_wait.hpp (the same fence pairing inside jobs);
//            escape.hpp (the escapes' marks); thread_class.hpp (the workers' class and stack);
//            fork_guard.hpp (the fork epoch); tests/cpp/test_pool.hpp (the test pool, which keeps its
//            own copy of these mechanics until P3 is done).
//
// What a block pool is. The core describes a block of audio as jobs (rt/executor.hpp, rt/job.hpp) and
// leaves the threads to the front ends (ADR-0003 5.1). A block pool is those threads: up to
// max_participants() - 1 workers, made once by start() off the audio thread, which sleep between the
// host's blocks and run each block's jobs beside the caller (participant 0: the audio thread, or the
// thread of an offline render). Its life, per block:
//
//   thread     call or event          what happens
//   caller     begin_block(id, P)     the block's facts go into a slot, the block word opens, and the
//                                     workers are woken if one sleeps (only for P > 1)
//   worker     woken                  reads the facts, and joins if admitted (workers 1 .. P - 1)
//   caller     run(job, cap)          publishes the job (rt::JobSlots) and runs it as participant 0
//   worker     in the block           runs fn for every job it finds whose cap includes it
//   caller     end_block()            the block word closes; the block's statistics are taken
//   worker     the block over         parks until the next block opens, or rests (below)
//
// The pool decides nothing about the arithmetic: the job code (rt/job.hpp) shares a job's units out
// through claims and counts, so a worker that is absent, late, resting or left out changes who runs a
// unit, never what it computes. Every decision the pool makes is a decision to leave a worker out.
//
// The block word. One 32-bit atomic word, (seq << 2) | (rejoin << 1) | open: seq numbers the blocks
// run at P > 1 (1, 2, ..., 2^30 - 2, then 1 again: never 0, which no block uses), open says a block
// is under way, and rejoin is the second wake's mark (the offline pool, below). Every worker sleeps on
// this word (std::atomic<uint32_t>::wait: one __ulock call on macOS, a futex on Linux, whose word is
// 32 bits), and each new block changes it. A block at P = 1 changes no word and wakes nobody: its jobs
// run on the caller alone, whatever their caps, with every worker absent.
//
// The block's facts, in two slots. begin_block writes the block's facts (its id, the last generation
// published before it, its participants, the workers admitted, its kind and the front end's interval
// stamps) into slot seq & 1 (block_word::slot), the slot of the block before last, and only then stores
// the word. A worker that loaded the word reads the slot, fences, and accepts what it read only if the
// word's seq has not moved meanwhile: a sequence lock, as rt::JobSlots reads a job's descriptor. A
// reader of block seq finds its slot intact while the next block begins; only the block after next
// rewrites it, and the block between has moved the seq first. That holds across the seq's wrap too:
// the largest seq is even, so block 1, odd, follows a block of the other slot. (With an odd largest
// seq, as before P6.1's check, the two would share a slot, and a reader still on the older one's
// facts as block 1 began would see that block's closed word, the same seq, and keep a mix of both.)
//
// The sleeper count and the fence pairing. Waking costs a system call, so begin_block wakes only when
// a worker may be asleep: each worker counts itself in a sleeper count before it parks. The two sides,
// in order:
//
//   begin_block (the caller)                        a worker about to park
//   1  the facts, then the word (release)           1  sleepers += 1
//   2  a seq_cst fence                              2  a seq_cst fence
//   3  sleepers, relaxed; wake if not 0             3  the word, reloaded (acquire)
//                                                   4  park only if it holds nothing new, and only
//                                                      on the value it loaded
//
// All seq_cst fences fall in one total order. If the caller's fence comes first, everything before it
// (the word's store) is visible after the worker's fence, so the worker's reload sees the new block
// and it does not park; otherwise the caller's read after its fence sees the worker's count, and it
// wakes it. Either the worker sees the block or the caller sees the worker. The two halves each guard
// against a defect that a review of the test pool planted and no test caught: a wake without the
// sleeper check (named D6a there: a system call in every block, though nobody sleeps), and the
// sleeper count read before the word's store (D6b: a worker that counts itself in between loads the
// old word and parks, the caller has read no sleeper and wakes nobody, and the worker sleeps through
// the block). ThreadSanitizer models no fence, so review keeps them; the hold points (Holds, below)
// let a test stop each side between its steps.
//
// In a block. A worker that finds a block it has not handled reads its facts and joins only if it is
// among the workers admitted, the lowest-numbered ones (P - 1 of them, fewer if fewer were started).
// It then spins on the job slots and runs fn for every job published while the block is open whose cap
// includes it, with its own wait_ctx (its record, below): never one published before the block (it
// starts from the facts' last generation) nor after its end (it checks the word again after reading a
// job). It leaves when the word's seq changes or the block closes, when the spin cap passes without a
// job, or at stop(). A job's cap may exceed its block's (rt::Executor::run): the workers the block left
// out are absent, which the job code absorbs.
//
// One park per block, and the rest rule (ADR-0003 5.2's P6 note, item (i)). A worker parks once at
// the end of a block it took part in, until the next one opens: the usual case, since a host leaves
// idle time between its callbacks. If the next block is already open when it looks (blocks back to
// back: tests, validators, prefetching hosts, an overload), it joins at once, unless it has not
// blocked for rest_after (100 ms by default: a tenth of the second of computing without blocking
// after which macOS's fail-safe demotes a real-time thread, ADR-0003 3.7). Then it rests: it parks on
// the open block's word, sits that block out, and the next begin_block wakes it. A park counts as
// blocking only if it lasted rest_min (10 us by default). The standard library polls the word for a
// few microseconds before its wait sleeps in the kernel (4 us in libc++), so a park that ended within
// the poll, on a word that moved while it polled or had moved already, never slept, and one that lasted
// rest_min got into the kernel's wait (kRestMinS); a rest that did not block is tried again at the
// next block's end. Time inside a job function counts as not blocking too: a worker that spent
// rest_after in long jobs (or held in one, as tests hold workers) rests at its next block. So no worker
// runs for a second without blocking, and back-to-back blocks lose one block per worker per rest_after,
// as long as the part of a block a rest sits out outlasts the library's poll: in back-to-back blocks of
// 8 us and longer nearly every rest blocks (in 5 us blocks most do). In blocks of a few microseconds a
// rest's wait sees the word move while it still polls, so it cannot block, and its retries sit out a
// few percent of the workers' blocks (3-4% in 3 us blocks at P = 4, 2026-12-21); what a real-time
// worker should do there is an open question for the P6 plan's real-time pool (step P6.2).
//
// On Linux the rule holds by the pool's measure, not always by the kernel's. libstdc++'s wait polls
// with pauses and then sched_yield calls before it sleeps, and a yield can let other threads run for
// rest_min while this one never sleeps: such a park counts as blocking without a voluntary context
// switch. PR #20's first CI run (4-vCPU Linux runners, 2026-12-21) saw up to 385 ms of a worker's
// processor time without one in back-to-back blocks, where the pool's measure stayed at 100.4 ms, and
// in 20 us blocks some workers never rested at all, their parks counting as blocking. No fail-safe
// waits for that on Linux, but a real-time pool there must know when its workers sleep: deciding how
// (a park on the futex itself, or the kernel's switch count) is the P6 plan's step P6.2, with its
// Linux path.
//
// The offline pool: an early park, and the rejoin bit (5.2's P6 note, item (j)). A pool whose policy
// is not real time (Wait::kRealtime false: OfflinePool) has no deadline and may sleep inside a block.
// Its workers spin only 2 ms between a block's jobs, then park early; run() may then wake them once
// per block id, for its job. The wake needs the word to change: a worker parked on the open block's
// word would sleep on through a notify that left it unchanged (atomic wait returns only once the value
// differs). So run() sets the word's rejoin bit (release), fences, reads the sleeper count and wakes
// only if someone sleeps: the same pairing as begin_block's. A worker that joined the block and parked
// early reads the bit as news and joins again; one that rested or was not admitted reads it as nothing
// new and sleeps on. Such a pool may so park twice per block per worker (early, and at the block's end)
// and its caller wake twice (begin_block and run), which ADR-0003 5.8 allows only to pools that are not
// real time. A real-time pool's run() has no wake: its workers that pass the spin cap sit the rest of
// the block out.
//
// Why run() counts only the early parks begun in the open block. A worker that parked early near a
// block's end sleeps on into the next block: the next begin_block wakes it, but it may not have run yet
// when that block's first run() looks. Were it counted, that run() would spend the block's one rejoin
// wake on it, and the workers that park early later in the block would sleep through the rest of it. So
// each worker tags its early park with its block's seq (early_seq), and run() wakes only for a worker
// whose tag is the open block's. (test_block_pool.cpp's "the parking pool's second wake" found the
// defect on 2026-12-20, when its rounds ran block after block on a loaded machine, and now pins it.)
//
// quiesce()'s handshake. Before it enters a job a worker announces it (inside = g, seq_cst) and then
// reads the retired floor (seq_cst); quiesce() raises the floor to the last generation published
// (seq_cst) and then waits until no worker is inside. In the total order of those seq_cst operations,
// either the worker's read comes after the floor's raise (it sees the floor and passes the job over),
// or its announcement comes before quiesce's reads (quiesce waits for it). So no worker is inside fn
// once quiesce() returns, and none enters a job published before it. A job plan calls it before it
// re-zeroes its words or is destroyed (rt/job.hpp: bind, init, the destructor).
//
// Exactly the cap given (G1, the gap the P6 plan's reading of P3 found). JobPlan::run sums the
// participants' sub-block counts over the cap it passes, and participant 0 waits for the sum over the
// cap its JobCall carries; a smaller published cap would leave it waiting forever. So run() publishes
// the cap it is given, in every participant's JobCall, and a pool runs fewer workers only by leaving
// them out (not admitted, not woken, resting, stopped, dead), never by rewriting the cap.
//
// The block's statistics. Each participant keeps a record (ParticipantRecord) that it alone writes,
// relaxed, tagged with the seq of the block it describes: the units it ran (UnitCount, or P6.2's
// timed spin) and whether it joined or rested. end_block() reads every worker's record and keeps only
// those tagged with the block's seq, so a worker that writes late (descheduled after it read the facts)
// is never counted in the next block's statistics. last_block() returns them.
//
// A worker's start, and the pool's lifecycle. start(setup, workers) runs off the audio thread, outside
// any DenormalGuard (Linux threads inherit their creator's floating-point state). It makes the workers
// with thread_class.hpp's create_thread, in setup's class (here the interactive one; the real-time class
// is the plan's step P6.2's), and returns once each has, on itself: read back its class, touched its
// stack (setup.touch_bytes), made RealtimeSanitizer's thread state, written its own blocks, attached to
// the observer if there is one, and reported. stop() quiesces, sets the stop flag, moves the word,
// fences, wakes every sleeper and joins. A stopped pool keeps max_participants(): its jobs run at the
// cap given, with the workers absent. Once install_fork_guard() has run (pmcore and the tests install it;
// the plugin never does), a pool made before a fork is dead in the child (fork_guard.hpp): begin_block
// opens no word and wakes nobody, run() runs fn on the caller alone, quiesce() returns at once, stop()
// and the destructor forget the threads (they do not exist there), and start() refuses. Without the
// guard the epoch never moves, so a pool in a forked child acts as a live one (fork_guard.hpp: a host
// that forks with a plug-in's pool running is not supported).
//
// The tests' seams. The observer (PoolObserver) is a runtime pointer, null in production, through
// which a test's probe sees each worker's start, regions and parks and the caller's wakes; each thread
// reads it once per block. The hold points are a template parameter (Holds, NoHolds by default, whose
// calls inline to nothing), so production code has none: before a worker counts itself as a sleeper,
// after it, and in begin_block between the word's store and the sleeper read.
//
// Reserved: a second protocol class between blocks (ADR-0003 15, requirement 6: "designed and
// reserved, not built"). The block's facts carry a kind, always BlockKind::step here, and the worker
// loop has one documented point, after a block's end and before the park, where a later step would
// serve that class's unclaimed sub-units. Nothing else is built.
//
// Not here: the job code and its protocol (rt/job.hpp); the descriptor's publication (rt::JobSlots);
// ParkWait (park_wait.hpp); the workers' classes, stacks and topology (thread_class.hpp,
// topology.hpp); the real-time pool, its timed spin, the counter's stamps, the stall detector and the
// budget (the P6 plan's step P6.2); workgroups (P6.3); which pool a front end runs and when (P6.4-P6.6).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>

#include "pm/config.hpp"
#include "pm/pools/escape.hpp"
#include "pm/pools/fork_guard.hpp"
#include "pm/pools/park_wait.hpp"
#include "pm/pools/thread_class.hpp"
#include "pm/rt/executor.hpp"
#include "pm/rt/job.hpp"
#include "pm/rt/sync.hpp"

namespace pm::pools {

// ===========================================================================================================
// The block word's encoding
// ===========================================================================================================

/// The block word, (seq << 2) | (rejoin << 1) | open (the overview). Plain functions, shared by the pool
/// and its tests.
namespace block_word {

inline constexpr std::uint32_t kOpen = 1U;    ///< a block is under way
inline constexpr std::uint32_t kRejoin = 2U;  ///< run()'s second wake was made in this block (offline pools)
inline constexpr unsigned kSeqShift = 2U;     ///< the seq's place in the word
/// The largest seq: 2^30 - 2. After it comes 1: seq 0 is never a block's, so a record still tagged 0
/// (never written) matches no block. It is even, so that a block's facts slot (slot()) differs from the
/// next block's across the wrap too (the overview's two slots; 2^30 - 1 before P6.1's check).
inline constexpr std::uint32_t kMaxSeq = (1U << 30U) - 2U;

/// The word of block `seq`, open (begin_block).
[[nodiscard]] constexpr std::uint32_t open(std::uint32_t seq) noexcept { return (seq << kSeqShift) | kOpen; }
/// The word of block `seq`, closed (end_block, stop).
[[nodiscard]] constexpr std::uint32_t closed(std::uint32_t seq) noexcept { return seq << kSeqShift; }
/// A block is under way.
[[nodiscard]] constexpr bool is_open(std::uint32_t word) noexcept { return (word & kOpen) != 0; }
/// run()'s second wake was made in this block.
[[nodiscard]] constexpr bool rejoin(std::uint32_t word) noexcept { return (word & kRejoin) != 0; }
/// The block's seq.
[[nodiscard]] constexpr std::uint32_t seq(std::uint32_t word) noexcept { return word >> kSeqShift; }
/// The seq after `seq`: 1 .. kMaxSeq, then 1 again (never 0).
[[nodiscard]] constexpr std::uint32_t next_seq(std::uint32_t seq) noexcept {
  return seq >= kMaxSeq ? 1U : seq + 1U;
}
/// The slot of block `seq`'s facts (the overview's two slots): seq & 1. Two blocks in a row never share
/// one, across the wrap too, since kMaxSeq is even (the static_assert below).
[[nodiscard]] constexpr std::uint32_t slot(std::uint32_t seq) noexcept { return seq & 1U; }

static_assert(seq(open(kMaxSeq)) == kMaxSeq && seq(closed(kMaxSeq) | kRejoin) == kMaxSeq);
static_assert(next_seq(kMaxSeq) == 1U && next_seq(0U) == 1U && next_seq(1U) == 2U);
static_assert(slot(next_seq(kMaxSeq)) != slot(kMaxSeq) && slot(next_seq(1U)) != slot(1U),
              "two blocks in a row, across the wrap too, use different slots of the facts");
static_assert(is_open(open(1)) && !is_open(closed(1)) && !rejoin(open(1)) && rejoin(open(1) | kRejoin));

}  // namespace block_word

// ===========================================================================================================
// What a block is, and what it leaves: plain values
// ===========================================================================================================

/// A block's kind (ADR-0003 15, requirement 6). Only the per-sample step exists; another protocol class
/// between blocks is reserved, not built (the overview).
enum class BlockKind : std::uint8_t {
  step = 0,  ///< the job protocol's per-sample jobs: every block in P6
};

/// The stamps of the VST3 host's interval for a block (the P6 plan's steps P6.3 and P6.5), which the
/// front end reads from mach_absolute_time at processBlock's entry and hands over with set_block_timing.
/// mach_absolute_time ticks, never the duration counter's (the plan's rule on two clocks); 0: none.
struct BlockTiming {
  std::uint64_t start_abs = 0;     ///< the interval's start, mach_absolute_time ticks; 0: none
  std::uint64_t deadline_abs = 0;  ///< the interval's deadline, mach_absolute_time ticks; 0: none
};

/// A block's facts as a worker read them (a plain copy, checked against the block word): what the
/// observer's region calls receive. The caller's begin_block wrote them.
struct BlockInfo {
  std::uint64_t id = 0;              ///< begin_block's block_id
  std::uint64_t base = 0;            ///< the last generation published before the block: its jobs are newer
  std::uint32_t seq = 0;             ///< the block's seq on the block word (1 .. block_word::kMaxSeq)
  int participants = 1;              ///< begin_block's participants
  int admitted = 0;                  ///< the workers admitted: 1 .. admitted may join
  BlockKind kind = BlockKind::step;  ///< always step (the overview: reserved)
  BlockTiming timing{};              ///< the front end's interval stamps for the block (0: none)
};

/// A block's statistics (the overview), taken by end_block() on the caller and read there with
/// last_block() until the next end_block(). Plain values.
struct BlockStats {
  std::uint64_t id = 0;   ///< begin_block's block_id
  std::uint32_t seq = 0;  ///< its seq on the block word; 0 for a block at P = 1 or a dead pool's
  int participants = 1;   ///< begin_block's participants
  int admitted = 0;       ///< the workers admitted (P - 1, or the workers started if fewer)
  int joined = 0;         ///< of them, those that joined the block (their records say so)
  int rested = 0;         ///< of them, those that sat it out to rest (the rest rule)
  int absent = 0;         ///< admitted - joined - rested: late past the block's end, or gone
  /// The notify_all calls the caller made in the block (begin_block's, and run()'s rejoin): one whenever
  /// a worker had counted itself as a sleeper, which is a system call only if a worker is in its wait.
  int wakes = 0;
  BlockKind kind = BlockKind::step;  ///< the block's kind: always step
  /// The units each participant began in the block (UnitCount; 0 under a policy without it), by
  /// participant: 0 the caller, w worker w. A worker's count is kept only if its record carries the
  /// block's seq.
  std::array<std::uint32_t, rt::JobPlan::kMaxParticipants> units{};
};

/// What a worker is doing, for tests and reports (its owner's relaxed stores; a read is a snapshot).
enum class WorkerPhase : std::uint8_t {
  stopped = 0,   ///< no thread: before start(), after stop()
  starting = 1,  ///< created, not yet reported
  between = 2,   ///< between blocks: counting itself, reloading the word, reading facts
  parked = 3,    ///< about to wait, or waiting, on the block word (entry into the wait is not observable)
  in_block = 4,  ///< in a block, spinning for jobs
  in_fn = 5,     ///< inside a job function
};

/// One worker's counts since its pool's last start(), as read by worker_counts() (each its owner's
/// relaxed stores: a read between blocks is exact, one during a block a snapshot).
struct WorkerCounts {
  std::uint64_t joins = 0;         ///< blocks joined (a rejoin is not counted here)
  std::uint64_t rejoins = 0;       ///< joins again of a block after an early park (offline pools)
  std::uint64_t declines = 0;      ///< blocks it was not admitted to
  std::uint64_t parks = 0;         ///< parks: times it waited on the block word after finding nothing new
  std::uint64_t early_parks = 0;   ///< leaves of a block on the spin cap (each then parks)
  std::uint64_t rests = 0;         ///< rests that blocked (their wait lasted rest_min)
  std::uint64_t rest_retries = 0;  ///< rests that did not block, tried again at the next block's end
  std::uint64_t jobs = 0;          ///< job functions entered
  std::uint64_t retired = 0;       ///< jobs passed over because quiesce() had retired them
};

// -- The pool's timing --------------------------------------------------------------------------------------

/// A spin pool's spin cap by default: 50 ms, the value the P6 plan proposes for the real-time pool (its
/// step P6.2 settles it): well below the second of computing without blocking after which macOS demotes
/// a real-time thread (ADR-0003 5.3).
inline constexpr double kSpinPoolSpinCapS = 0.05;
/// An offline pool's spin between a block's jobs before an early park: 2 ms (5.2's P6 note, item (j)).
inline constexpr double kParkingSpinCapS = 0.002;
/// The rest rule's N: 100 ms (5.2's P6 note, item (i); provisional, re-tuned from measurements).
inline constexpr double kRestAfterS = 0.1;
/// The shortest park that counts as blocking: 10 us (the same item; provisional too). The standard
/// library polls the word before its wait sleeps in the kernel (libc++ for 4 us; libstdc++ through
/// pauses and then sched_yield calls), so a park that ended within the poll never slept, and with libc++
/// one that lasted 10 us got past the poll into the kernel's wait (or was preempted while it polled);
/// one in between may have slept briefly, and counts as not blocking, the safe side. With libstdc++ a
/// yield can outlast 10 us without sleeping, so on Linux a park of 10 us may not have blocked (the
/// overview's "On Linux"). It was 100 us until P6.1's
/// check: in back-to-back blocks shorter than that, a rest slept through the rest of its block yet
/// counted as not blocking, and the retries sat out every other block (test_block_pool.cpp's "the rest
/// rule, back to back in blocks shorter than 100 us").
inline constexpr double kRestMinS = 10e-6;
/// The bounds a pool's timing is clamped into (resolved_timing).
inline constexpr double kMinSpinCapS = 1e-6;    ///< the shortest spin cap: 1 us
inline constexpr double kMinRestAfterS = 1e-3;  ///< the shortest rest_after: 1 ms
inline constexpr double kMaxTimingS = 60.0;     ///< the longest spin cap or rest_after: 60 s

/// A pool's timing (the overview), given to its constructor. Every value is in seconds. spin_cap_s and
/// rest_after_s take their defaults when not positive (or NaN), rest_min_s when negative (or NaN); the
/// others are clamped (resolved_timing).
struct PoolTiming {
  /// In a block, the time without a job after which a worker leaves it and parks: 0 takes the pool's
  /// default, kSpinPoolSpinCapS for a real-time policy's pool, kParkingSpinCapS for the others.
  double spin_cap_s = 0.0;
  double rest_after_s = kRestAfterS;  ///< the rest rule's N: a worker that has not blocked this long rests
  /// A park counts as blocking if it lasted this long (0 .. rest_after; kRestMinS says why 10 us). Below
  /// the library's poll it counts parks that never slept: at 0 every park that waited counts, and
  /// back-to-back workers then never rest.
  double rest_min_s = kRestMinS;
};

/// `t` with its defaults filled in and its values clamped: spin_cap_s into kMinSpinCapS .. kMaxTimingS
/// (0 or less, or NaN: the default for a pool that parks, `parking`, or for a spin pool); rest_after_s
/// into kMinRestAfterS .. kMaxTimingS (0 or less, or NaN: kRestAfterS); rest_min_s into 0 ..
/// rest_after_s (below 0, or NaN: kRestMinS, then clamped). Pure.
[[nodiscard]] constexpr PoolTiming resolved_timing(PoolTiming t, bool parking) noexcept {
  // Each test is written so that NaN fails it ("> 0.0" is false for NaN) and takes the default.
  t.spin_cap_s = t.spin_cap_s > 0.0 ? std::clamp(t.spin_cap_s, kMinSpinCapS, kMaxTimingS)
                                    : (parking ? kParkingSpinCapS : kSpinPoolSpinCapS);
  t.rest_after_s =
      t.rest_after_s > 0.0 ? std::clamp(t.rest_after_s, kMinRestAfterS, kMaxTimingS) : kRestAfterS;
  t.rest_min_s = std::min(t.rest_min_s >= 0.0 ? t.rest_min_s : kRestMinS, t.rest_after_s);
  return t;
}

// ===========================================================================================================
// A participant's record, what wait_ctx points to, and UnitCount
// ===========================================================================================================

/// What a participant did in the block its record describes.
enum class RecordRole : std::uint8_t {
  none = 0,    ///< nothing yet
  joined = 1,  ///< it joined the block
  rested = 2,  ///< it sat the block out to rest (the rest rule)
};

/// One participant's record of its latest block (the overview's statistics), on a granule of its own:
/// written by that participant alone, relaxed, and read by the caller in end_block(). Each JobCall's
/// wait_ctx points to its participant's record, so a wait policy's per-participant state lives here
/// (UnitCount's units; the plan's step P6.2 adds the timed spin's waits). The pool owns it; it lives as
/// long as the pool.
struct alignas(rt::kSharingGranule) ParticipantRecord {
  /// The seq of the block described (block_word::seq); 0 before the first. Stored last, with release,
  /// so a reader that acquires it sees the fields written before it.
  std::atomic<std::uint32_t> seq{0};
  std::atomic<RecordRole> role{RecordRole::none};  ///< what it did in that block
  /// The units it began in that block (UnitCount counts them; reset as it joins a block, and by
  /// begin_block for participant 0). 32 bits: a block holds far fewer.
  std::atomic<std::uint32_t> units{0};
};
static_assert(sizeof(ParticipantRecord) == rt::kSharingGranule);

/// ParkWait's hooks for the offline pool: they count the units each participant begins, in its record
/// (owner-written, relaxed), for the reports; nothing else. Constructed per participant and job from
/// JobCall::wait_ctx, which a block pool points at the participant's ParticipantRecord. A null wait_ctx
/// (another executor's, such as SerialExecutor's) counts nothing. Bind ParkWait<UnitCount> only to a
/// block pool, or to an executor that passes a null wait_ctx: any other pointer would be written to.
class UnitCount {
 public:
  /// The participant's record (null: count nothing).
  explicit UnitCount(void* wait_ctx) noexcept : record_(static_cast<ParticipantRecord*>(wait_ctx)) {}
  /// Always claim: no perturbation.
  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& /*at*/) noexcept PM_NONBLOCKING {
    return rt::ClaimAdvice::claim;
  }
  /// At a unit's start, one more unit in the record. Its owner alone writes it, so a relaxed load and
  /// store suffice (no read-modify-write); the caller reads it after the job's counts, which order it.
  void unit_boundary(const rt::SwitchPoint& at) noexcept PM_NONBLOCKING {
    if (record_ == nullptr || at.what != rt::Switch::unit_begin) return;
    record_->units.store(record_->units.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }
  void wait_begin(const rt::SwitchPoint& /*at*/) noexcept PM_NONBLOCKING {}  ///< nothing
  void wait_park(const rt::SwitchPoint& /*at*/) noexcept PM_NONBLOCKING {}   ///< nothing
  void wait_end(const rt::SwitchPoint& /*at*/) noexcept PM_NONBLOCKING {}    ///< nothing

 private:
  ParticipantRecord* record_;  ///< the participant's record; null: count nothing
};
static_assert(WaitHooks<UnitCount>);

// ===========================================================================================================
// The tests' seams: the observer and the hold points
// ===========================================================================================================

/// What a test's probe sees of a pool (the overview's seams): a runtime pointer, null in production, set
/// with BlockPool::set_observer before start(). attach runs at a worker's start and may make system
/// calls; the other calls are nonblocking, since a pool makes them from its blocks' paths: the region
/// calls from the in-block loop (on the worker), note_park before a worker waits (outside any region),
/// note_wake inside a wake's escape (on the caller). Each thread reads the pointer once per block.
/// The observer outlives the pool's threads; it is owned by the test.
class PoolObserver {
 public:
  /// On worker `participant` (1 ..), at its start, before it reports: the probe's attach.
  virtual void attach(int participant) noexcept = 0;
  /// On worker `participant`, as it enters block `block`'s loop: the probe's per-sample region opens.
  virtual void region_open(int participant, const BlockInfo& block) noexcept PM_NONBLOCKING = 0;
  /// On worker `participant`, as it leaves that loop: the region closes.
  virtual void region_close(int participant, const BlockInfo& block) noexcept PM_NONBLOCKING = 0;
  /// On worker `participant`, just before its first wait after it handled block `block_id` (joined,
  /// declined, rested or rejoined it), outside any region: the shim's park. Once per block it handled.
  virtual void note_park(int participant, std::uint64_t block_id) noexcept PM_NONBLOCKING = 0;
  /// On the caller, inside a wake's escape, just before the notify: the shim's wake.
  virtual void note_wake(std::uint64_t block_id) noexcept PM_NONBLOCKING = 0;

 protected:
  PoolObserver() noexcept = default;
  ~PoolObserver() = default;  // owned by the test, never deleted through this type
  PoolObserver(const PoolObserver&) = default;
  PoolObserver& operator=(const PoolObserver&) = default;
};

/// The hold points a pool calls (the overview's seams): a test's Holds holds a thread there, by spinning
/// on its own flags. Each call is nonblocking: before_sleeper_read runs inside begin_block.
template <class H>
concept PoolHolds = requires(H& h, int worker, std::uint64_t block_id) {
  { h.before_count(worker) } noexcept;           // a worker, before it counts itself as a sleeper
  { h.after_count(worker) } noexcept;            // a worker, after it counted itself, before its fence
  { h.before_sleeper_read(block_id) } noexcept;  // the caller in begin_block, after the word's store
};

/// The default hold points: none. Each call does nothing and inlines away.
struct NoHolds {
  void before_count(int /*worker*/) noexcept PM_NONBLOCKING {}                     ///< nothing
  void after_count(int /*worker*/) noexcept PM_NONBLOCKING {}                      ///< nothing
  void before_sleeper_read(std::uint64_t /*block_id*/) noexcept PM_NONBLOCKING {}  ///< nothing
};
static_assert(PoolHolds<NoHolds>);

/// A nonblocking call with nothing in it, which each worker makes as it starts. RealtimeSanitizer makes
/// a thread's state at the thread's first nonblocking call; made here, the sanitizer's own allocation
/// does not fall in the worker's first block (as the test pool's workers do: tests/cpp/test_pool.hpp).
PM_NOINLINE inline void touch_realtime_state() noexcept PM_NONBLOCKING {}

// ===========================================================================================================
// BlockPool
// ===========================================================================================================

/// The block pool (the overview). Wait is the policy its jobs run, which a job plan binds with
/// (`using Wait`); a pool whose Wait is not real time is a parking pool (kParking: an early park between
/// jobs and run()'s rejoin wake). Holds: the hold points (NoHolds in production). Up to
/// rt::JobPlan::kMaxParticipants participants. Owned by its concrete user (a front end, a test), never
/// deleted through rt::Executor; declared before the job plans bound to it, so that each plan, which
/// quiesces it when it goes, goes first. One caller (R11): begin_block, run, end_block,
/// set_block_timing and last_block on one thread at a time, handed over in order; start, stop,
/// set_observer and quiesce off the audio thread, by the same owner, never during run().
template <rt::WaitPolicy W, PoolHolds Holds = NoHolds>
class BlockPool final : public rt::Executor {
 public:
  using Wait = W;  ///< the policy a job plan binds with
  /// A parking pool: its policy is not real time, so it may park and wake within a block (the overview).
  static constexpr bool kParking = !Wait::kRealtime;
  /// The most participants a pool takes: the job plan's sanity bound (64).
  static constexpr int kMaxParticipants = rt::JobPlan::kMaxParticipants;
  static_assert(!Wait::kSerial, "a block pool runs workers: a serial policy (SerialSync) has none");

  // -- Construction and lifecycle (off the audio thread) ----------------------------------------------------

  /// A pool of up to `max_participants` participants (clamped into 1 .. kMaxParticipants; fixed for its
  /// lifetime), with no threads yet: start() makes them. `timing` as resolved_timing resolves it.
  /// Reads the fork epoch, so that a pool made before a fork is dead in the child once
  /// install_fork_guard() has run. Allocates nothing: every word and block is a member.
  explicit BlockPool(int max_participants, const PoolTiming& timing = PoolTiming{}) noexcept
      : max_(std::clamp(max_participants, 1, kMaxParticipants)),
        born_(fork_epoch()),
        timing_(resolved_timing(timing, kParking)),
        spin_cap_(to_clock(timing_.spin_cap_s)),
        rest_after_(to_clock(timing_.rest_after_s)),
        rest_min_(to_clock(timing_.rest_min_s)) {}
  /// stop(): quiesced, stopped and joined (or, in a dead pool, its threads forgotten).
  ~BlockPool() { stop(); }
  BlockPool(const BlockPool&) = delete;
  BlockPool& operator=(const BlockPool&) = delete;

  /// Makes `workers` workers (participants 1 .. workers) in setup's class, and returns once each has
  /// started (the overview: class read back, stack touched, reported). Off the audio thread, outside any
  /// DenormalGuard, between blocks. Refused, making nothing: a dead pool, a pool whose workers run, or a
  /// block open (not_ready); workers outside 0 .. max_participants() - 1, ThreadClass::realtime in a
  /// parking pool, or a setup check_setup refuses (invalid_argument). If the system refuses a thread, the
  /// workers already made are stopped and joined and the refusal is returned (status_from_pthread's
  /// mapping): the pool is then stopped. Its class read back is reported (class_matched), not acted on
  /// in this step (the P6 plan's step P6.2 keeps a worker whose class failed out of every block).
  [[nodiscard]] Status start(const WorkerSetup& setup, int workers) noexcept {
    if (forked_since(born_) || workers_.load(std::memory_order_relaxed) > 0 || gate_.open()) {
      return Status::not_ready;
    }
    if (workers < 0 || workers > max_ - 1) return Status::invalid_argument;
    // A parking pool refuses the real-time class itself, beside check_setup's refusal (which lasts
    // only until the real-time half is built): its workers park, so they are never real time.
    if (kParking && setup.cls == ThreadClass::realtime) return Status::invalid_argument;
    const Status checked = check_setup(setup);
    if (checked != Status::ok) return checked;
    // 1. No thread runs yet: the workers' constants and counts are set here, and create_thread's
    //    pthread_create orders these writes before each worker's first read.
    setup_ = setup;
    stop_.store(false, std::memory_order_relaxed);
    reported_.store(0, std::memory_order_relaxed);
    int made = 0;
    Status failed = Status::ok;
    for (int w = 1; w <= workers; ++w) {
      WorkerState& s = state_[static_cast<std::size_t>(w)];
      reset(s, w);
      const Status c = create_thread(setup, &entry, &s, handles_[static_cast<std::size_t>(w)]);
      if (c != Status::ok) {
        s.phase.store(WorkerPhase::stopped, std::memory_order_relaxed);
        failed = c;
        break;
      }
      ++made;
    }
    // 2. Every worker made reports once it has started (worker_main's start); wait for all of them,
    //    so that no first touch or class call of a worker falls after start() returns.
    for (int r = reported_.load(std::memory_order_acquire); r < made;
         r = reported_.load(std::memory_order_acquire)) {
      reported_.wait(r, std::memory_order_acquire);
    }
    workers_.store(made, std::memory_order_relaxed);
    if (failed != Status::ok) {
      stop();  // the workers made are stopped and joined: all or none
      return failed;
    }
    return Status::ok;
  }

  /// Stops the workers: quiesce(), the stop flag, the word moved to a new closed block (so that every
  /// sleeper's wait sees a change), a fence, one notify_all, then each worker joined. Nothing if no
  /// worker runs. In a dead pool it only forgets its threads (they do not exist in a child of fork()):
  /// no quiesce, no wake, no join. Off the audio thread; also inside an open block, whose later jobs then
  /// run with every worker absent. The pool keeps max_participants() and may start() again.
  void stop() noexcept {
    const int running = workers_.load(std::memory_order_relaxed);
    if (forked_since(born_)) {
      workers_.store(0, std::memory_order_relaxed);  // never joined, never touched
      word_open_ = false;
      return;
    }
    if (running == 0) return;
    quiesce();
    stop_.store(true, std::memory_order_release);
    // A new closed block's word: a change every waiter sees (a notify on an unchanged word would leave
    // them asleep), and a seq that no block has used. The open block, if any, keeps its own seq
    // (open_.seq) for its statistics, and end_block no longer stores its word.
    seq_ = block_word::next_seq(seq_);
    word_open_ = false;
    block_word_.store(block_word::closed(seq_), std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    block_word_.notify_all();  // off the audio thread: a plain call, not an escape
    for (int w = 1; w <= running; ++w) join_thread(handles_[static_cast<std::size_t>(w)]);
    workers_.store(0, std::memory_order_relaxed);
  }

  /// Sets the observer (tests; null: none), which each thread reads once per block. Set it before
  /// start(): a worker attaches only at its start.
  void set_observer(PoolObserver* observer) noexcept { observer_.store(observer, std::memory_order_release); }

  // -- The executor: the caller's calls (nonblocking; the audio thread's in a plugin) -----------------------

  /// At least 1; fixed for the pool's lifetime, whether workers run or not.
  [[nodiscard]] int max_participants() const noexcept PM_NONBLOCKING override { return max_; }

  /// Opens a block for up to `participants` participants (the overview's table). Refused as
  /// rt::Executor::begin_block documents (BlockGate): participants outside 1 .. max_participants()
  /// (invalid_argument), a block already open (not_ready). At P = 1, and in a dead pool, it changes no
  /// word and wakes nobody. Otherwise it writes the block's facts into the slot of the block before last,
  /// stores the open word (release), passes the hold point, fences (seq_cst), reads the sleeper count
  /// and wakes, inside the escape, only if it is not 0: at most one wake per block id.
  [[nodiscard]] Status begin_block(std::uint64_t block_id,
                                   int participants) noexcept PM_NONBLOCKING override {
    const Status s = gate_.begin(participants, max_);
    if (s != Status::ok) return s;
    // 1. The block's own state, on the caller: its statistics, participant 0's units, the observer (read
    //    once per block) and the front end's stamps, consumed by this block whether or not a worker
    //    reads them, so a block the front end did not stamp carries none.
    const BlockTiming stamps = timing_next_;
    timing_next_ = BlockTiming{};
    observer_now_ = observer_.load(std::memory_order_acquire);
    records_[0].units.store(0, std::memory_order_relaxed);
    open_ = OpenBlock{block_id, 0, participants, 0, 0};
    word_open_ = false;
    rejoin_sent_ = false;
    // 2. A block of one changes no word and wakes nobody: its jobs run on the caller, every worker
    //    absent. A dead pool's workers do not exist: the same.
    if (participants == 1 || forked_since(born_)) return Status::ok;
    // 3. The facts, into the slot of the block before last (the overview: two slots). The release fence
    //    comes first: a worker whose field load sees one of these stores also sees, after its acquire
    //    fence, every store before this fence (block seq - 1's word among them), so its re-check
    //    discards the read.
    const std::uint32_t seq = block_word::next_seq(seq_);
    const int admitted = std::min(participants - 1, workers_.load(std::memory_order_relaxed));
    BlockFacts& f = facts_[block_word::slot(seq)];
    std::atomic_thread_fence(std::memory_order_release);
    f.id.store(block_id, std::memory_order_relaxed);
    f.base.store(last_published_, std::memory_order_relaxed);
    f.participants.store(participants, std::memory_order_relaxed);
    f.admitted.store(admitted, std::memory_order_relaxed);
    f.kind.store(BlockKind::step, std::memory_order_relaxed);
    f.start_abs.store(stamps.start_abs, std::memory_order_relaxed);
    f.deadline_abs.store(stamps.deadline_abs, std::memory_order_relaxed);
    seq_ = seq;
    open_.seq = seq;
    open_.admitted = admitted;
    word_open_ = true;
    // 4. The fence pairing (the overview): the word (release; a worker that acquires it sees the facts),
    //    a seq_cst fence, then the sleepers. Reading them before the store would let a worker that counts
    //    itself in between park on the old word, unwoken (D6b).
    block_word_.store(block_word::open(seq), std::memory_order_release);
    holds_.before_sleeper_read(block_id);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (sleepers_.load(std::memory_order_relaxed) != 0) {  // only if one may sleep (D6a)
      wake_block(block_id);
      ++open_.wakes;
    }
    return Status::ok;
  }

  /// Closes the open block and takes its statistics (last_block()). Outside a block, or from inside a
  /// job, it does nothing. Workers may park after it.
  void end_block() noexcept PM_NONBLOCKING override {
    if (running_ || !gate_.open()) return;
    gate_.end();
    // 1. The word closed, if this block opened it (not at P = 1, in a dead pool, or after stop()). No
    //    wake: workers in the block see it as they spin, and a parked worker has nothing to join.
    if (word_open_) {
      block_word_.store(block_word::closed(open_.seq), std::memory_order_release);
      word_open_ = false;
    }
    // 2. The statistics: each worker's record counts only if it carries this block's seq (acquire: then
    //    its role and units, written before the seq, are its own for this block). A record a worker
    //    writes after this read is the next reader's, under its own seq.
    BlockStats& s = last_;
    s.id = open_.id;
    s.seq = open_.seq;
    s.participants = open_.participants;
    s.admitted = open_.admitted;
    s.wakes = open_.wakes;
    s.kind = BlockKind::step;
    s.joined = 0;
    s.rested = 0;
    s.units.fill(0);
    s.units[0] = records_[0].units.load(std::memory_order_relaxed);
    if (open_.seq != 0) {
      const int running = workers_.load(std::memory_order_relaxed);
      for (int w = 1; w <= running; ++w) {
        const ParticipantRecord& r = records_[static_cast<std::size_t>(w)];
        if (r.seq.load(std::memory_order_acquire) != open_.seq) continue;
        const RecordRole role = r.role.load(std::memory_order_relaxed);
        if (role == RecordRole::joined) {
          ++s.joined;
          s.units[static_cast<std::size_t>(w)] = r.units.load(std::memory_order_relaxed);
        } else if (role == RecordRole::rested) {
          ++s.rested;
        }
      }
    }
    s.absent = s.admitted - s.joined - s.rested;
  }

  /// Publishes the job as the next generation with exactly the cap given (the overview: G1) and runs fn
  /// on the caller as participant 0, its wait_ctx participant 0's record. Refused, in this order, as
  /// rt::Executor::run documents: no block open (not_ready); a cap outside 1 .. max_participants(), or
  /// no fn (invalid_argument); a call from inside a job, R12 (not_ready); the generations spent
  /// (not_ready). A parking pool's run() may first wake its workers that parked early in this block,
  /// once per block (the overview: the rejoin bit); a real-time pool's never wakes.
  [[nodiscard]] Status run(const rt::Job& job, int participants) noexcept PM_NONBLOCKING override {
    const Status s = gate_.admit(job, participants, max_);
    if (s != Status::ok) return s;
    if (running_) return Status::not_ready;  // R12: fn called run
    // The records' array: each worker replaces it with its own record (take), participant 0's below.
    const std::uint64_t g = slots_.publish(job, participants, records_.data());
    if (g == 0) return Status::not_ready;  // the generations are spent: nothing published
    last_published_ = g;
    if constexpr (kParking) {
      // The second wake, once per block, only for a job others may join, and only if a worker parked
      // early in this block (relaxed reads: one that parks just after it waits for the next run(), absent
      // from this job, which the job code absorbs; one still asleep in an early park from the block
      // before does not count: the overview). Then the pairing of begin_block: the word (here its rejoin
      // bit), a seq_cst fence, the sleepers, and a wake only if one sleeps.
      if (word_open_ && !rejoin_sent_ && participants > 1 && !forked_since(born_) && early_in_block()) {
        rejoin_sent_ = true;
        block_word_.store(block_word::open(open_.seq) | block_word::kRejoin, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (sleepers_.load(std::memory_order_relaxed) != 0) {
          wake_rejoin(open_.id);
          ++open_.wakes;
        }
      }
    }
    running_ = true;
    job.fn(rt::JobCall{job.ctx, records_.data(), g, job.fp_control, 0, participants, job.kind});
    running_ = false;
    return Status::ok;
  }

  /// The VST3 interval's stamps for the next block (the P6 plan's steps P6.3 and P6.5), which the next
  /// begin_block puts in the block's facts and then forgets. The caller's, before the block.
  void set_block_timing(const BlockTiming& next) noexcept PM_NONBLOCKING { timing_next_ = next; }

  /// The statistics of the last block end_block() closed (default values before the first). The
  /// caller's, between end_block() and the next end_block().
  [[nodiscard]] const BlockStats& last_block() const noexcept PM_NONBLOCKING { return last_; }

  /// Blocking, off the audio thread, never during run() (rt::Executor::quiesce): raises the retired
  /// floor to the last generation published, then waits until no worker is inside a job function (the
  /// overview's handshake). A dead pool returns at once: the thread that left a job announced does not
  /// exist in the child.
  void quiesce() noexcept override {
    if (forked_since(born_)) return;
    floor_.store(slots_.generation(), std::memory_order_seq_cst);
    const int running = workers_.load(std::memory_order_relaxed);
    for (int w = 1; w <= running; ++w) {
      while (state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_seq_cst) != 0) {
        std::this_thread::yield();
      }
    }
  }

  // -- Reports and tests (any thread: relaxed reads, snapshots while workers run) ---------------------------

  /// The workers started and not stopped (0 .. max_participants() - 1).
  [[nodiscard]] int workers() const noexcept { return workers_.load(std::memory_order_relaxed); }
  /// Of them, those whose class read back as the setup asked (thread_class.hpp's own_class_is).
  [[nodiscard]] int class_matched() const noexcept {
    int n = 0;
    const int running = workers();
    for (int w = 1; w <= running; ++w) {
      if (state_[static_cast<std::size_t>(w)].class_ok.load(std::memory_order_relaxed)) ++n;
    }
    return n;
  }
  /// Worker w's counts since the last start() (1 <= w < max_participants()).
  [[nodiscard]] WorkerCounts worker_counts(int w) const noexcept {
    const WorkerState& s = state_[static_cast<std::size_t>(w)];
    WorkerCounts c;
    c.joins = s.joins.load(std::memory_order_relaxed);
    c.rejoins = s.rejoins.load(std::memory_order_relaxed);
    c.declines = s.declines.load(std::memory_order_relaxed);
    c.parks = s.parks.load(std::memory_order_relaxed);
    c.early_parks = s.early_parks.load(std::memory_order_relaxed);
    c.rests = s.rests.load(std::memory_order_relaxed);
    c.rest_retries = s.rest_retries.load(std::memory_order_relaxed);
    c.jobs = s.jobs.load(std::memory_order_relaxed);
    c.retired = s.retired.load(std::memory_order_relaxed);
    return c;
  }
  /// What worker w is doing (1 <= w < max_participants()).
  [[nodiscard]] WorkerPhase phase(int w) const noexcept {
    return state_[static_cast<std::size_t>(w)].phase.load(std::memory_order_relaxed);
  }
  /// The job worker w has announced (quiesce's handshake); 0: none.
  [[nodiscard]] std::uint64_t inside(int w) const noexcept {
    return state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_relaxed);
  }
  /// Participant p's record (0: the caller's): what its JobCall's wait_ctx points to.
  [[nodiscard]] const ParticipantRecord& record(int p) const noexcept {
    return records_[static_cast<std::size_t>(p)];
  }
  /// The block word now (block_word:: decodes it).
  [[nodiscard]] std::uint32_t block_word() const noexcept {
    return block_word_.load(std::memory_order_relaxed);
  }
  /// The workers counted as sleepers now (each counts itself before it may park).
  [[nodiscard]] std::uint32_t sleepers() const noexcept { return sleepers_.load(std::memory_order_relaxed); }
  /// The workers in an early park now (parking pools).
  [[nodiscard]] std::uint32_t early_parked() const noexcept {
    return early_parked_.load(std::memory_order_relaxed);
  }
  /// The last generation published.
  [[nodiscard]] std::uint64_t published() const noexcept { return slots_.generation(); }
  /// The retired floor: quiesce() retired every generation up to it.
  [[nodiscard]] std::uint64_t retired() const noexcept { return floor_.load(std::memory_order_relaxed); }
  /// A fork has happened since the pool was made, counted by the fork guard (fork_guard.hpp: only once
  /// install_fork_guard() has run): the pool is dead here.
  [[nodiscard]] bool dead() const noexcept { return forked_since(born_); }
  /// The pool's timing, resolved (resolved_timing).
  [[nodiscard]] const PoolTiming& timing() const noexcept { return timing_; }
  /// The hold points (tests arm and release them through it).
  [[nodiscard]] Holds& holds() noexcept { return holds_; }

 private:
  using Clock = std::chrono::steady_clock;  // no system call: the commpage (macOS), the vDSO (Linux)

  /// Seconds as the clock's duration (the constructor's conversion).
  [[nodiscard]] static Clock::duration to_clock(double seconds) noexcept {
    return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
  }

  // -- The pool's state -------------------------------------------------------------------------------------

  /// A block's facts in their slot (the overview: two slots), every field an atomic, relaxed: the block
  /// word's release store orders them for its readers, and the read's re-check discards a torn one.
  struct alignas(rt::kSharingGranule) BlockFacts {
    std::atomic<std::uint64_t> id{0};              ///< begin_block's block_id
    std::atomic<std::uint64_t> base{0};            ///< the last generation published before the block
    std::atomic<std::uint64_t> start_abs{0};       ///< BlockTiming::start_abs
    std::atomic<std::uint64_t> deadline_abs{0};    ///< BlockTiming::deadline_abs
    std::atomic<int> participants{0};              ///< begin_block's participants
    std::atomic<int> admitted{0};                  ///< workers 1 .. admitted may join
    std::atomic<BlockKind> kind{BlockKind::step};  ///< always step
  };

  /// One worker's own state, on a granule of its own: written by the worker (relaxed, but for inside),
  /// read by the owner's reports, by quiesce() and (early_seq) by a parking pool's run().
  struct alignas(rt::kSharingGranule) WorkerState {
    /// The job it is entering or is in (0: none): quiesce()'s handshake, seq_cst on the way in.
    std::atomic<std::uint64_t> inside{0};
    std::atomic<WorkerPhase> phase{WorkerPhase::stopped};  ///< what it is doing
    std::atomic<bool> class_ok{false};                     ///< its class read back as the setup asked
    std::atomic<std::uint64_t> joins{0};                   ///< WorkerCounts::joins
    std::atomic<std::uint64_t> rejoins{0};                 ///< WorkerCounts::rejoins
    std::atomic<std::uint64_t> declines{0};                ///< WorkerCounts::declines
    std::atomic<std::uint64_t> parks{0};                   ///< WorkerCounts::parks
    std::atomic<std::uint64_t> early_parks{0};             ///< WorkerCounts::early_parks
    std::atomic<std::uint64_t> rests{0};                   ///< WorkerCounts::rests
    std::atomic<std::uint64_t> rest_retries{0};            ///< WorkerCounts::rest_retries
    std::atomic<std::uint64_t> jobs{0};                    ///< WorkerCounts::jobs
    std::atomic<std::uint64_t> retired{0};                 ///< WorkerCounts::retired
    BlockPool* pool = nullptr;                             ///< the thread's argument: its pool
    int index = 0;                                         ///< and its participant index (1 ..)
    /// The seq of the block whose early park it is in now (0: none): run()'s rejoin counts only the open
    /// block's (early_in_block).
    std::atomic<std::uint32_t> early_seq{0};
  };

  /// The open block, as the caller knows it (begin_block to end_block).
  struct OpenBlock {
    std::uint64_t id = 0;   ///< begin_block's block_id
    std::uint32_t seq = 0;  ///< its seq on the word; 0 at P = 1 or in a dead pool
    int participants = 1;   ///< begin_block's participants
    int admitted = 0;       ///< workers admitted
    int wakes = 0;          ///< the caller's notify_all calls in it (BlockStats::wakes)
  };

  /// Why a worker left a block's loop.
  enum class Leave : std::uint8_t {
    ended,     ///< the word's seq moved, or the block closed
    spin_cap,  ///< the spin cap passed without a job: it parks early
    stop,      ///< the pool stops
  };

  /// A worker's view between blocks (worker_main's locals).
  struct Cursor {
    /// The word of the block it last handled (joined, declined, rested or rejoined).
    std::uint32_t handled = 0;
    bool joined = false;  ///< it joined that block: that block's rejoin bit is news for it
    bool noted = true;    ///< its park for that block was noted (nothing to note before a first block)
    /// A rest that did not block: the next block is joined, and the rest tried again after it.
    bool retry = false;
    std::uint64_t park_id = 0;         ///< the block id its next park is noted under
    std::uint64_t done = 0;            ///< the last generation it entered or passed over
    Clock::time_point last_blocked{};  ///< when its last park that blocked (rest_min or longer) ended
    PoolObserver* observer = nullptr;  ///< the observer, read once per block
  };

  /// One park: from a worker's first count to the news that ends it.
  struct Episode {
    std::uint32_t word = 0;    ///< the word that ended it
    bool stopped = false;      ///< the pool stops
    bool parked = false;       ///< it waited at least once
    Clock::duration length{};  ///< from its first wait to its end (0 if it never waited)
  };

  /// A block the worker has not handled is open, or (parking pools) the rejoin bit of the block it
  /// joined: news, which ends a park. A closed word is never news: there is nothing to join.
  [[nodiscard]] static bool is_news(std::uint32_t word, const Cursor& c) noexcept {
    if (!block_word::is_open(word)) return false;
    if (block_word::seq(word) != block_word::seq(c.handled)) return true;
    return kParking && c.joined && word != c.handled;
  }

  /// A worker is in an early park it began in the open block (parking pools: run()'s rejoin). An early
  /// park begun in an earlier block does not count: that worker sleeps on until the next begin_block's
  /// wake reaches it, and counting it would spend the block's one rejoin wake on it (the overview). On the
  /// caller; relaxed reads, at most one per worker, only while the block's rejoin is still to be made.
  [[nodiscard]] bool early_in_block() const noexcept PM_NONBLOCKING {
    if (early_parked_.load(std::memory_order_relaxed) == 0) return false;  // no early park at all
    const int running = workers_.load(std::memory_order_relaxed);
    for (int w = 1; w <= running; ++w) {
      if (state_[static_cast<std::size_t>(w)].early_seq.load(std::memory_order_relaxed) == open_.seq)
        return true;
    }
    return false;
  }

  /// Worker w's state before its thread starts: its argument, its counts zeroed (no thread runs yet).
  void reset(WorkerState& s, int w) noexcept {
    s.pool = this;
    s.index = w;
    s.inside.store(0, std::memory_order_relaxed);
    s.phase.store(WorkerPhase::starting, std::memory_order_relaxed);
    s.class_ok.store(false, std::memory_order_relaxed);
    s.early_seq.store(0, std::memory_order_relaxed);
    s.joins.store(0, std::memory_order_relaxed);
    s.rejoins.store(0, std::memory_order_relaxed);
    s.declines.store(0, std::memory_order_relaxed);
    s.parks.store(0, std::memory_order_relaxed);
    s.early_parks.store(0, std::memory_order_relaxed);
    s.rests.store(0, std::memory_order_relaxed);
    s.rest_retries.store(0, std::memory_order_relaxed);
    s.jobs.store(0, std::memory_order_relaxed);
    s.retired.store(0, std::memory_order_relaxed);
  }

  /// One more in a count its owner alone writes (a relaxed load and store: no read-modify-write).
  static void bump(std::atomic<std::uint64_t>& n) noexcept {
    n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }

  /// A participant's record for block `seq`: the role, then the seq with release (the overview's
  /// statistics), so a reader that acquires the seq reads the role and units written before it.
  static void write_record(ParticipantRecord& r, std::uint32_t seq, RecordRole role) noexcept {
    r.role.store(role, std::memory_order_relaxed);
    r.seq.store(seq, std::memory_order_release);
  }

  // -- The escapes: the caller's wakes ----------------------------------------------------------------------

  PM_POOLS_ESCAPE_BEGIN
  /// begin_block's wake: the one escape on the real-time path (ADR-0003 5.8; 5.2's protocol note). The
  /// observer's note_wake, then one notify_all on the block word, under RealtimeSanitizer's
  /// ScopedDisabler (RealtimeOff). It may make a system call (__ulock_wake, FUTEX_WAKE).
  void wake_block(std::uint64_t block_id) noexcept PM_NONBLOCKING {
    [[maybe_unused]] const RealtimeOff off{};
    if (observer_now_ != nullptr) observer_now_->note_wake(block_id);
    block_word_.notify_all();
  }
  /// run()'s rejoin wake: a named escape of the pools that are not real time only (5.2's P6 note, item
  /// (j)), never instantiated in a real-time pool. As wake_block.
  void wake_rejoin(std::uint64_t block_id) noexcept PM_NONBLOCKING {
    static_assert(kParking, "a real-time pool's run() never wakes");
    [[maybe_unused]] const RealtimeOff off{};
    if (observer_now_ != nullptr) observer_now_->note_wake(block_id);
    block_word_.notify_all();
  }
  PM_POOLS_ESCAPE_END

  // -- The workers ------------------------------------------------------------------------------------------
  //
  // Each worker runs worker_main on its own thread from start() to stop(). Nothing here is on the
  // caller's path. The in-block loop reads steady_clock for its spin cap (the commpage on macOS, the vDSO
  // on Linux: no system call), so it is not declared nonblocking; the P6 plan's step P6.2 replaces the
  // clock with the duration counter and declares the loop nonblocking.

  /// The thread's entry: worker_main for the worker whose state `arg` is.
  static void* entry(void* arg) noexcept {
    auto* s = static_cast<WorkerState*>(arg);
    s->pool->worker_main(s->index);
    return nullptr;
  }

  /// Worker w's life: its start, then park, read the facts, join or decline or rest, run the block's
  /// jobs, and again, until stop().
  void worker_main(int w) noexcept {
    const auto i = static_cast<std::size_t>(w);
    WorkerState& me = state_[i];
    ParticipantRecord& rec = records_[i];
    // 1. The start (the overview), all before the report, so none of it falls in a block: the class
    //    read back on itself (thread_class.hpp: another thread's cannot be read); the stack touched;
    //    RealtimeSanitizer's thread state made; its own blocks written; the observer's attach.
    me.class_ok.store(own_class_is(setup_.cls), std::memory_order_relaxed);
    touch_own_stack(setup_.touch_bytes);
    touch_realtime_state();
    me.inside.store(0, std::memory_order_relaxed);
    rec.units.store(0, std::memory_order_relaxed);
    Cursor c;
    c.observer = observer_.load(std::memory_order_acquire);
    if (c.observer != nullptr) c.observer->attach(w);
    c.last_blocked = Clock::now();  // the rest rule counts from the start
    me.phase.store(WorkerPhase::between, std::memory_order_relaxed);
    reported_.fetch_add(1, std::memory_order_release);
    reported_.notify_all();
    bool early = false;  // the next park follows a leave on the spin cap (an early park)
    bool rest = false;   // the next park is a rest
    for (;;) {
      // 2. Park until there is news (a block it has not handled, or a rejoin), or stop.
      const Episode e = park_until_news(w, c, early);
      early = false;
      // 3. The rest rule's clock: a park that lasted rest_min got past the library's poll into the
      //    kernel's wait, so it blocked (the overview). A rest that did not block is retried at the next
      //    block's end (its block is joined first).
      const bool blocked = e.parked && e.length >= rest_min_;
      if (blocked) c.last_blocked = Clock::now();
      if (rest) {
        rest = false;
        if (blocked) {
          bump(me.rests);
        } else {
          bump(me.rest_retries);
          c.retry = true;
        }
      }
      if (e.stopped) break;
      // 4. The block's facts, checked against its word (two slots); the observer, once per block. A read
      //    discarded means the block ended as it was read: the next park decides on what follows.
      c.observer = observer_.load(std::memory_order_acquire);
      BlockInfo info;
      if (!read_facts(e.word, info)) continue;
      if (block_word::seq(e.word) != block_word::seq(c.handled)) {
        // 5. A block it has not handled. It takes no job from before the block: quiesce may have
        //    retired those, and their words may have been re-zeroed since.
        c.handled = e.word;
        c.joined = false;
        c.noted = false;
        c.park_id = info.id;
        c.done = std::max(c.done, info.base);
        if (w > info.admitted) {  // not admitted: it parks, its one park of the block
          bump(me.declines);
          continue;
        }
        // 6. The rest rule (the overview): it has not blocked for rest_after, so it sits this block out,
        //    parked on its word until the next begin_block, unless its last rest did not block.
        if (!c.retry && Clock::now() - c.last_blocked >= rest_after_) {
          write_record(rec, info.seq, RecordRole::rested);
          rest = true;
          continue;
        }
        c.retry = false;
        c.joined = true;
        rec.units.store(0, std::memory_order_relaxed);
        write_record(rec, info.seq, RecordRole::joined);
        bump(me.joins);
      } else {
        // 7. A rejoin of the block it joined and left early (the rejoin bit, parking pools): the same
        //    block, its record and its last job seen kept. Its next park is this block's second.
        c.handled = e.word;
        c.noted = false;
        bump(me.rejoins);
      }
      // 8. In the block, until it ends, the spin cap passes without a job, or stop().
      const Leave why = in_block(w, e.word, info, c);
      if (why == Leave::stop) break;
      // 9. Reserved (ADR-0003 15, requirement 6; the overview): here, after a block's end and before the
      //    park (the rest rule's included), a later step would serve the second protocol class's
      //    unclaimed sub-units: bounded, and left as soon as a block opens. Every block's kind is step
      //    in P6, so nothing runs here.
      // 10. A leave on the spin cap parks early; in a parking pool that park is counted for run()'s
      //    rejoin wake.
      if (why == Leave::spin_cap) {
        bump(me.early_parks);
        early = kParking;
      }
    }
    me.phase.store(WorkerPhase::stopped, std::memory_order_relaxed);
  }

  /// Worker w parks until there is news (is_news) or stop(), with the fence pairing of the overview:
  /// count itself as a sleeper, fence (seq_cst), reload the word, and wait only on the value it loaded,
  /// only if that holds nothing new. A wait that returns on a word that holds nothing new (a block
  /// closed meanwhile, without a wake) waits again, as the same park. `early`: an early park, counted
  /// in early_parked_ while it lasts and tagged with its block's seq (early_seq), so that a parking
  /// pool's run() knows to wake it, in that block only.
  Episode park_until_news(int w, Cursor& c, bool early) noexcept {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    Episode e;
    Clock::time_point first{};
    if (early) {
      me.early_seq.store(block_word::seq(c.handled), std::memory_order_relaxed);
      early_parked_.fetch_add(1, std::memory_order_relaxed);
    }
    for (;;) {
      holds_.before_count(w);
      sleepers_.fetch_add(1, std::memory_order_relaxed);  // counts itself,
      holds_.after_count(w);
      std::atomic_thread_fence(std::memory_order_seq_cst);                     // fences,
      const std::uint32_t word = block_word_.load(std::memory_order_acquire);  // reloads the word,
      e.stopped = stop_.load(std::memory_order_acquire);
      if (e.stopped || is_news(word, c)) {
        sleepers_.fetch_sub(1, std::memory_order_relaxed);
        e.word = word;
        break;
      }
      if (!e.parked) {
        // The park's one note, outside any region, once per block handled (not for the park before a
        // first block): the shim's count per block id.
        e.parked = true;
        first = Clock::now();
        bump(me.parks);
        if (!c.noted) {
          c.noted = true;
          if (c.observer != nullptr) c.observer->note_park(w, c.park_id);
        }
      }
      me.phase.store(WorkerPhase::parked, std::memory_order_relaxed);
      block_word_.wait(word, std::memory_order_relaxed);  // and waits only on the value it loaded
      sleepers_.fetch_sub(1, std::memory_order_relaxed);
    }
    if (early) {
      early_parked_.fetch_sub(1, std::memory_order_relaxed);
      me.early_seq.store(0, std::memory_order_relaxed);
    }
    if (e.parked) e.length = Clock::now() - first;
    me.phase.store(WorkerPhase::between, std::memory_order_relaxed);
    return e;
  }

  /// Reads the facts of the block whose word is `word` into `out`, as rt::JobSlots reads a descriptor:
  /// the slot's fields (relaxed), an acquire fence, the word's seq again. False, leaving `out` alone, if
  /// the seq moved meanwhile (the slot may have been rewritten for a later block).
  [[nodiscard]] bool read_facts(std::uint32_t word, BlockInfo& out) const noexcept {
    const BlockFacts& f = facts_[block_word::slot(block_word::seq(word))];
    BlockInfo b;
    b.id = f.id.load(std::memory_order_relaxed);
    b.base = f.base.load(std::memory_order_relaxed);
    b.participants = f.participants.load(std::memory_order_relaxed);
    b.admitted = f.admitted.load(std::memory_order_relaxed);
    b.kind = f.kind.load(std::memory_order_relaxed);
    b.timing.start_abs = f.start_abs.load(std::memory_order_relaxed);
    b.timing.deadline_abs = f.deadline_abs.load(std::memory_order_relaxed);
    b.seq = block_word::seq(word);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (block_word::seq(block_word_.load(std::memory_order_relaxed)) != b.seq) return false;
    out = b;
    return true;
  }

  /// Worker w in the block whose word is `word`: every job published since c.done, while the block is
  /// open, whose cap includes it, until the block ends (its seq moves, or it closes; the rejoin bit does
  /// not end it), the spin cap passes without a job, or stop(). The observer's region around it.
  Leave in_block(int w, std::uint32_t word, const BlockInfo& info, Cursor& c) noexcept {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    me.phase.store(WorkerPhase::in_block, std::memory_order_relaxed);
    if (c.observer != nullptr) c.observer->region_open(w, info);
    Leave why = Leave::ended;
    Clock::time_point last = Clock::now();
    std::uint32_t spins = 0;
    rt::PublishedJob d;
    for (;;) {
      if (stop_.load(std::memory_order_relaxed)) {
        why = Leave::stop;
        break;
      }
      const std::uint32_t current = block_word_.load(std::memory_order_relaxed);
      if (!block_word::is_open(current) || block_word::seq(current) != block_word::seq(word)) break;  // ended
      // A job newer than every one it has seen: JobSlots' sequence lock reads it whole, or not at all
      // (retry). If two were published while it was busy, it takes the latest: absent from the other.
      if (slots_.generation() > c.done && slots_.read(d) && d.generation > c.done) {
        // The job is this block's only if the block is still open after the read. The caller ends a
        // block before it publishes a later block's jobs, and the read acquired the job's generation,
        // so a job published after the block's end finds the word moved here: it is left for a block
        // the worker has not joined (a later one's base covers it), and a block at P = 1 runs its jobs
        // on the caller alone.
        const std::uint32_t after = block_word_.load(std::memory_order_relaxed);
        if (!block_word::is_open(after) || block_word::seq(after) != block_word::seq(word)) break;
        c.done = d.generation;
        take(w, d);
        last = Clock::now();
        spins = 0;
        continue;
      }
      rt::cpu_relax();
      // The clock every 1,024 spins (about 10-40 us of cpu_relax), not every spin.
      if ((++spins & 1023U) == 0 && Clock::now() - last > spin_cap_) {
        why = Leave::spin_cap;
        break;
      }
    }
    if (c.observer != nullptr) c.observer->region_close(w, info);
    me.phase.store(WorkerPhase::between, std::memory_order_relaxed);
    return why;
  }

  /// One published job on worker w: passed over if its cap leaves w out, or if quiesce() retired it
  /// (announce, then read the floor: the overview's handshake); otherwise fn, with w's own record as its
  /// wait_ctx.
  void take(int w, const rt::PublishedJob& d) noexcept {
    if (w >= d.participants || d.fn == nullptr) return;  // outside the job's cap
    const auto i = static_cast<std::size_t>(w);
    WorkerState& me = state_[i];
    me.inside.store(d.generation, std::memory_order_seq_cst);      // announces the job,
    if (floor_.load(std::memory_order_seq_cst) >= d.generation) {  // then reads quiesce's floor
      me.inside.store(0, std::memory_order_release);
      bump(me.retired);
      return;
    }
    rt::JobCall call = d.call(w);
    call.wait_ctx = &records_[i];  // its own record: a policy's state is per participant
    bump(me.jobs);
    me.phase.store(WorkerPhase::in_fn, std::memory_order_relaxed);
    d.fn(call);
    me.phase.store(WorkerPhase::in_block, std::memory_order_relaxed);
    // Release: quiesce()'s caller, which reads 0 here, then sees every access the worker made in fn.
    me.inside.store(0, std::memory_order_release);
  }

  // -- Data members -----------------------------------------------------------------------------------------

  // The caller's (R11), plain but for workers_: begin_block, run, end_block on one thread at a time; start
  // and stop by the owner between them. On granules of their own, apart from the words the workers poll.
  alignas(rt::kSharingGranule) rt::BlockGate gate_;  ///< the shared refusals
  const int max_;                                    ///< max_participants(), fixed
  const std::uint32_t born_;                         ///< the fork epoch at construction (fork_guard.hpp)
  /// Workers started and not stopped: written by start() and stop() only, read by begin_block,
  /// end_block, quiesce() and the reports (an atomic, relaxed, so that a report from another thread, a
  /// test's watchdog, reads it without a race).
  std::atomic<int> workers_{0};
  std::uint32_t seq_ = 0;                 ///< the last seq given to a block (or by stop())
  std::uint64_t last_published_ = 0;      ///< the last generation run() published
  bool running_ = false;                  ///< inside fn on the caller: R12's and end_block's check
  bool word_open_ = false;                ///< this block opened the word (end_block closes it)
  bool rejoin_sent_ = false;              ///< run()'s rejoin was made in this block
  OpenBlock open_{};                      ///< the open block (or the last one)
  BlockTiming timing_next_{};             ///< set_block_timing's stamps, for the next block
  PoolObserver* observer_now_ = nullptr;  ///< the observer, read once per block by the caller
  BlockStats last_{};                     ///< last_block()
  std::array<ThreadHandle, kMaxParticipants> handles_{};  ///< the workers' threads (1 .. workers_)

  // The workers' constants: written before their threads start (start(), the constructor), then only
  // read, on a granule the caller does not write per block.
  alignas(rt::kSharingGranule) PoolTiming timing_;  ///< the resolved timing (timing())
  const Clock::duration spin_cap_;                  ///< timing_.spin_cap_s
  const Clock::duration rest_after_;                ///< timing_.rest_after_s
  const Clock::duration rest_min_;                  ///< timing_.rest_min_s
  WorkerSetup setup_{};                             ///< the workers' class and stack (start())

  // The words, each alone on its granule (one writer each where it can be).
  alignas(rt::kSharingGranule) std::atomic<std::uint32_t> block_word_{0};    ///< the overview's block word
  alignas(rt::kSharingGranule) std::atomic<std::uint32_t> sleepers_{0};      ///< workers that may be parked
  alignas(rt::kSharingGranule) std::atomic<std::uint32_t> early_parked_{0};  ///< workers in an early park
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> floor_{0};         ///< quiesce()'s retired floor
  alignas(rt::kSharingGranule) std::atomic<bool> stop_{false};               ///< stop(): every worker leaves
  alignas(rt::kSharingGranule) std::atomic<int> reported_{0};                ///< workers started (start())
  alignas(rt::kSharingGranule) std::atomic<PoolObserver*> observer_{nullptr};  ///< set_observer's

  std::array<BlockFacts, 2> facts_{};                  ///< block seq's facts in facts_[block_word::slot(seq)]
  rt::JobSlots slots_;                                 ///< the jobs' descriptors (rt/executor.hpp)
  std::array<WorkerState, kMaxParticipants> state_{};  ///< worker w's in state_[w] (0 unused)
  std::array<ParticipantRecord, kMaxParticipants> records_{};  ///< participant p's record (0: the caller)
  [[no_unique_address]] Holds holds_{};                        ///< the hold points (NoHolds: none)
};

// ===========================================================================================================
// OfflinePool: the non-real-time pool
// ===========================================================================================================

/// The pool of the plugin's offline bounces, pmrender and pmcore (ADR-0003 5.7; the P6 plan's steps
/// P6.5 and P6.6): interactive workers (start() refuses the real-time class), ParkWait inside jobs with
/// UnitCount's per-participant units, a 2 ms spin between a block's jobs before an early park, and
/// run()'s rejoin wake once per block id. It runs at any participant count, above the cores too.
using OfflinePool = BlockPool<ParkWait<UnitCount>>;
static_assert(OfflinePool::kParking && !BlockPool<rt::SpinWait>::kParking);

}  // namespace pm::pools
