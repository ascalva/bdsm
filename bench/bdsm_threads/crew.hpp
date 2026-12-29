#pragma once
// -- Bench / bdsm_threads: the participants of one run, as a plug-in and its host make them -----------------
// OBJECT:    Crew, one run's participants: a new real-time pool of P - 1 workers in their class, on macOS in
//            a workgroup or in none (Arm), a second pool beside it where the run asks for one, and the
//            caller, a thread with a host audio thread's class that sleeps between blocks; run() paces blocks
//            of audio over them and fills a BlockLog: each block's time, begin_block's, the last worker's
//            join, participant 0's waits, how often a worker went home because it waited in vain, the clock
//            of the caller's core, the process's CPU time, and the group of cores each participant ran each
//            block on.
// INVARIANT: one crew per run: a pool keeps its placement from block to block, so a second run on it would
//            repeat the first's; every block is timed from begin_block's first instruction to end_block's
//            return, the caller's sleep and the clock's reading never inside; the caller sleeps before every
//            block, a late one too, as a real-time thread must; a crew the system refuses says so (ready()),
//            and a run that did not end as it is labelled, a worker outside its workgroup, fails (run()); no
//            crew has more threads than a program of ours may have in real time (fits()), and a run whose
//            blocks are far behind ends the program.
// ENFORCED:  test: ctest's bdsm_threads_smoke; review: the numbers are report only.
// SEE:       machine.hpp (the clocks, the classes, the cores); main.cpp (which runs are made);
//            tests/cpp/run_guard.hpp (the rules of a program with real-time threads, and what ends it);
//            tests/cpp/workgroup_bench.cpp and pool_bench.cpp (the pools' own numbers, whose protocol this
//            follows); pools/include/bdsm/pools/block_pool.hpp (the pool); pools/workgroups (the workgroups);
//            ADR-0003 3.7, 5.6 and 5.8.
//
// What a run stands for. The numbers are to say what the engine's jobs cost inside a host, so the threads are
// a host's and a plug-in's:
//
//   the caller     real time, asleep between blocks, in an interval of its own (macOS) that it starts and
//                  finishes around each block, as Core Audio's thread is. A caller that spins instead, or an
//                  ordinary thread, moves the workers' wakes and their placement (pool_bench.cpp measured it)
//   the workers    the plug-in's pool, RealtimePool<TimedSpin>: real time like their caller
//                  (apply_caller_class), parked between blocks
//   Arm::own       the workers in the pool's private interval, which worker 1 starts and finishes in every
//                  block that brings its stamps: a VST3 plug-in, and any at its start
//   Arm::host      the workers in the caller's interval, given to the pool as a host gives it: an audio unit
//   Arm::none      the workers in no workgroup: what the workgroup is worth
//
// Several calls in one buffer. A host may cut a buffer of its own and call a plug-in once for each part of
// it, and a piano that sleeps wants nobody to be woken. A run whose work opens the pool's blocks itself
// (run()'s `opens`; open(), close()) can do both. What is timed then is the whole buffer, for that is what
// the sound card waits for.
//
// A second pool stands for the live board's threads (ADR-0012 6.2). It is woken later in the block, by the
// run's own work (begin_beside()), because macOS gives the cores away in the order of waking: the first
// pool's workers then share the caller's cores and cache, and the second's get the others. It has a
// workgroup of its own.
//
// Elsewhere than on macOS there are no workgroups (Arm::none alone), and where the system refuses the
// real-time class (Linux without the privilege) both the workers and the caller are ordinary threads;
// realtime() says which. macOS refuses it to nobody, so there a refusal fails the run instead.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/job.hpp"

#if defined(__APPLE__)
#include "bdsm/pools/membership.hpp"
#include "bdsm/pools/work_interval.hpp"
#endif

#include "bdsm_threads/machine.hpp"
#include "run_guard.hpp"

namespace bdsmbench {

/// The most participants a run has.
inline constexpr int kMaxParticipants = bdsm::rt::JobPlan::kMaxParticipants;

/// What the workers are in (the overview's table).
enum class Arm : std::uint8_t { own, none, host };
inline constexpr std::array<Arm, 3> kArms{Arm::own, Arm::none, Arm::host};
[[nodiscard]] constexpr const char* arm_name(Arm a) noexcept {
  return a == Arm::own ? "own" : a == Arm::none ? "none" : "host";
}
/// The arm named `s` into a; false (a unchanged) for no arm's name, or a workgroup where there is none.
[[nodiscard]] inline bool parse_arm(std::string_view s, Arm& a) noexcept {
  for (const Arm x : kArms) {
    if (s != arm_name(x)) continue;
#if !defined(__APPLE__)
    if (x != Arm::none) return false;
#endif
    a = x;
    return true;
  }
  return false;
}

// ===========================================================================================================
// What a run leaves
// ===========================================================================================================

/// The group of cores one participant ran each block of a run on, noted at the block's start on its own
/// thread, and read once the run is over.
class Track {
 public:
  static constexpr std::int8_t kAbsent = -1;  ///< it did not come to the block, or its CPU has no name

  /// Room for blocks 0 .. n - 1, none noted yet. Off the audio thread.
  void open(int n) {
    room_.assign(static_cast<std::size_t>(n), kAbsent);
    groups_ = room_.data();
    blocks_ = n;
  }
  /// The group of block b (0 <= b < n): machine.hpp's Cores::group, or kAbsent.
  [[nodiscard]] int group(int b) const noexcept { return groups_[b]; }

  BDSM_POOLS_ESCAPE_BEGIN
  /// Block b ran on CPU `cpu`; a block of the warm-up (b < 0) is not kept. The groups are a table made off
  /// the audio thread (cores()).
  void note(int b, int cpu) noexcept BDSM_NONBLOCKING {
    if (b >= 0 && b < blocks_) groups_[b] = static_cast<std::int8_t>(cores().group(cpu));
  }
  BDSM_POOLS_ESCAPE_END

 private:
  std::vector<std::int8_t> room_;  ///< the notes, one per block
  std::int8_t* groups_ = nullptr;  ///< room_'s, for the audio thread
  int blocks_ = 0;                 ///< the blocks there is room for
};
using Tracks = std::array<Track, kMaxParticipants>;

/// Where a run's threads ran.
struct Placement {
  /// Per participant, the group most of its blocks ran on (-1: none known).
  std::array<int, kMaxParticipants> home{};
  /// The share of the blocks in which every participant ran in one and the same group of performance cores.
  double together = 0.0;
  /// The share of the participants' blocks on efficiency cores.
  double efficiency = 0.0;
};

/// The placement of `participants` threads over a run of `blocks` blocks, from their tracks.
[[nodiscard]] inline Placement placement(const Tracks& tracks, int participants, int blocks) {
  Placement out;
  std::array<std::array<int, kGroups>, kMaxParticipants> count{};
  int together = 0, known = 0, slow = 0;
  for (int b = 0; b < blocks; ++b) {
    const int first = tracks[0].group(b);
    bool same = first > 0;  // group 0 is the efficiency cores
    for (int p = 0; p < participants; ++p) {
      const int g = tracks[static_cast<std::size_t>(p)].group(b);
      same = same && g == first;
      if (g < 0) continue;
      ++count[static_cast<std::size_t>(p)][static_cast<std::size_t>(g)];
      ++known;
      slow += g == 0 ? 1 : 0;
    }
    together += same ? 1 : 0;
  }
  for (int p = 0; p < participants; ++p) {
    const auto& c = count[static_cast<std::size_t>(p)];
    const auto best = std::max_element(c.begin(), c.end());
    out.home[static_cast<std::size_t>(p)] = *best > 0 ? static_cast<int>(best - c.begin()) : -1;
  }
  if (blocks > 0) out.together = static_cast<double>(together) / blocks;
  if (known > 0) out.efficiency = static_cast<double>(slow) / known;
  return out;
}

/// The share of a run's `blocks` blocks in which workers 1 .. `workers` of a second pool ran together in one
/// group of performance cores, and not in the caller's.
[[nodiscard]] inline double apart(const Tracks& tracks, int workers, int blocks) {
  int n = 0;
  for (int b = 0; b < blocks; ++b) {
    const int home = tracks[1].group(b);
    bool ok = home > 0 && home != tracks[0].group(b);
    for (int w = 2; w <= workers; ++w) ok = ok && tracks[static_cast<std::size_t>(w)].group(b) == home;
    n += ok ? 1 : 0;
  }
  return blocks > 0 ? static_cast<double>(n) / blocks : 0.0;
}

/// One run's blocks (run()'s record). Times in microseconds.
struct BlockLog {
  std::vector<double> block_us;      ///< begin_block's start to end_block's return
  std::vector<double> begin_us;      ///< begin_block alone, the wake inside
  std::vector<double> last_join_us;  ///< the last worker's join from the block's start, where all joined
  std::vector<double> wait_us;       ///< participant 0's timed waits (TimedSpin's, WaitTimes::total_s)
  std::vector<double> chain_us;      ///< core_clock_us() on the caller, right after the block
  int blocks = 0;                    ///< run
  int late = 0;     ///< begun after they were due: the block before left under 200 us of rest
  int missing = 0;  ///< with a worker absent or at rest
  /// How often a worker of the first pool left a block because it had waited in vain (block_pool.hpp).
  std::uint64_t went_home = 0;
  double cpu_s = 0.0;   ///< the process's CPU time over the run, spinning included
  double wall_s = 0.0;  ///< the run's length, the sleeps included
  Placement where;      ///< the cores the threads ran on
  double apart = 0.0;   ///< of a second pool: how often it had a group of cores to itself (apart())

  /// Room for n blocks, so that nothing allocates on the audio thread.
  void reserve(int n) {
    const auto z = static_cast<std::size_t>(n);
    for (std::vector<double>* v : {&block_us, &begin_us, &last_join_us, &wait_us, &chain_us}) v->reserve(z);
  }
  /// The clock of the caller's core over the run, in MHz: from the mean of chain_us but its slowest tenth,
  /// where an interruption may stand (one time is good to a tick of the counter, 2%; their mean to far less).
  /// 0 where it is not known.
  [[nodiscard]] double mhz() const {
    std::vector<double> v = chain_us;
    std::sort(v.begin(), v.end());
    v.resize(v.size() - v.size() / 10);
    double sum = 0.0;
    for (const double x : v) sum += x;
    return sum > 0.0 ? kClockChain * static_cast<double>(v.size()) / sum : 0.0;
  }
};

// ===========================================================================================================
// Crew
// ===========================================================================================================

/// One pool of a crew: its workers, the workgroup they are in, and where they ran. The caller is its
/// participant 0.
class Team {
 public:
  using Pool = bdsm::pools::RealtimePool<bdsm::pools::TimedSpin>;  ///< the plug-in's pool

  /// A pool for `participants`, whose workers are to be in `arm`, and the first of whom waits in vain for
  /// `patience_s` seconds (PoolTiming::patience_s; 0: for as long as the pool says). No thread yet.
  Team(int participants, Arm arm, double patience_s)
      : participants_(participants), arm_(arm), patience_s_(patience_s), spotter_(tracks_) {
    renew();
  }
  ~Team() { stop(); }
  Team(const Team&) = delete;
  Team& operator=(const Team&) = delete;

  /// The workers in class `cls` with blocks every period_s seconds, given the caller's class and the arm's
  /// workgroup (host: the caller's, for Arm::host). False where the system refused any of it.
#if defined(__APPLE__)
  bool start(bdsm::pools::ThreadClass cls, double period_s, os_workgroup_interval_t host) {
#else
  bool start(bdsm::pools::ThreadClass cls, double period_s) {
#endif
    const int workers = participants_ - 1;
    pool_->set_observer(&spotter_);
#if defined(__APPLE__)
    if (arm_ != Arm::none && workers > 0) {
      if (groups_.prepare("bdsm_threads: the workers") != bdsm::Status::ok) return false;
      if (pool_->set_groups(&groups_) != bdsm::Status::ok) return false;
      if (arm_ == Arm::host) groups_.push(host);
    }
#endif
    bdsm::pools::WorkerSetup setup;
    setup.cls = cls;
    setup.period_s = period_s;
    if (pool_->start(setup, workers) != bdsm::Status::ok) return false;
    if (cls != bdsm::pools::ThreadClass::realtime || workers == 0) return true;
    return pool_->apply_caller_class(audio_class(period_s)) == bdsm::Status::ok &&
           pool_->ready_workers() == workers;
  }
  /// Ends the workers, and lets their workgroup go.
  void stop() {
    pool_->stop();
#if defined(__APPLE__)
    (void)groups_.release();
#endif
  }
  /// A fresh pool, at first and in the place of one whose workers the system refused.
  void renew() {
    bdsm::pools::PoolTiming timing;
    timing.patience_s = patience_s_;
    pool_ = std::make_unique<Pool>(participants_, timing);
  }

  [[nodiscard]] Pool& pool() noexcept { return *pool_; }
  [[nodiscard]] int participants() const noexcept { return participants_; }
  /// Per participant, where it ran.
  [[nodiscard]] Tracks& tracks() noexcept { return tracks_; }
  /// Room for a run's blocks.
  void open(int blocks) {
    for (int p = 0; p < participants_; ++p) tracks_[static_cast<std::size_t>(p)].open(blocks);
  }
  /// The block due from tick `entry` to `end` is about to begin: its times for the workers' interval.
  void stamp(std::uint64_t entry, std::uint64_t end) noexcept BDSM_NONBLOCKING {
#if defined(__APPLE__)
    if (groups_.wants_stamps()) pool_->set_block_timing(bdsm::pools::BlockTiming{entry, end});
#else
    (void)entry, (void)end;
#endif
  }
  /// How often a worker has left a block so far because it had waited in vain.
  [[nodiscard]] std::uint64_t went_home() const noexcept {
    std::uint64_t n = 0;
    for (int w = 1; w < participants_; ++w) n += pool_->worker_counts(w).in_vain;
    return n;
  }
  /// Every worker is where the arm says, as the workers themselves last noted it.
  [[nodiscard]] bool grouped() const noexcept {
#if defined(__APPLE__)
    if (arm_ == Arm::none) return true;
    const bdsm::pools::GroupsReport r = groups_.report();
    return (arm_ == Arm::own ? r.in_interval : r.in_host) == participants_ - 1;
#else
    return true;
#endif
  }
  /// The pool's id of the first of its blocks in a run's block b; those behind it, one for each further
  /// call of the host (kMostCalls at most), count on from there.
  [[nodiscard]] static std::uint64_t id_of(int b) noexcept BDSM_NONBLOCKING {
    return static_cast<std::uint64_t>(b + 1 + kWarmBlocks) * kMostCalls;
  }
  /// The run's block that the pool's block `id` belongs to: below 0 in the warm-up.
  [[nodiscard]] static int logged(std::uint64_t id) noexcept BDSM_NONBLOCKING {
    return static_cast<int>(id / kMostCalls) - 1 - kWarmBlocks;
  }
  /// So many calls a host may make in one buffer.
  static constexpr int kMostCalls = 16;
  /// The blocks before the first logged one: 53 ms at 128 samples.
  static constexpr int kWarmBlocks = 20;

 private:
  /// The pool's observer: on each worker, at each block's start, the core it runs on.
  class Spotter final : public bdsm::pools::PoolObserver {
   public:
    explicit Spotter(Tracks& tracks) noexcept : tracks_(tracks) {}
    void attach(int /*participant*/) noexcept override {}
    void region_open(int participant,
                     const bdsm::pools::BlockInfo& block) noexcept BDSM_NONBLOCKING override {
      tracks_[static_cast<std::size_t>(participant)].note(logged(block.id), cpu_now());
    }
    void region_close(int /*participant*/,
                      const bdsm::pools::BlockInfo& /*block*/) noexcept BDSM_NONBLOCKING override {}
    void note_park(int /*participant*/, std::uint64_t /*block_id*/) noexcept BDSM_NONBLOCKING override {}
    void note_wake(std::uint64_t /*block_id*/) noexcept BDSM_NONBLOCKING override {}

   private:
    Tracks& tracks_;  ///< each worker writes its own
  };

  int participants_;
  Arm arm_;
  double patience_s_;  ///< the pool's PoolTiming::patience_s
  Tracks tracks_;      ///< each participant's own, written on its thread
  Spotter spotter_;    ///< writes the workers' tracks
#if defined(__APPLE__)
  bdsm::pools::Membership<> groups_;  ///< the workers' workgroups; outlives the pool's threads
#endif
  std::unique_ptr<Pool> pool_;  ///< last, so it goes first
};

/// One run's participants (the overview). Make it off the audio thread; its pool() is the executor to bind.
/// Not copyable. Destroy it once nothing is bound to its pools: it stops the workers.
class Crew {
 public:
  using Pool = Team::Pool;

  /// Whether a crew of `participants` and `beside` further workers may be made here (run_guard.hpp's third
  /// rule).
  [[nodiscard]] static bool fits(int participants, int beside = 0) {
    return bdsmtest::realtime_threads_fit(std::max(participants, 1) + beside, beside > 0 ? 2 : 1);
  }

  /// `participants` of them (1: the caller alone), blocks every period_s seconds, the workers in `arm`; and
  /// `beside` workers in a second pool, 0 for none. The first worker's patience as Team has it. A crew that
  /// does not fit is not made: ready() says so.
  Crew(int participants, double period_s, Arm arm, int beside = 0, double patience_s = 0.0)
      : period_s_(period_s), team_(participants, arm, patience_s) {
    if (!fits(participants, beside)) {
      fault_ = "more threads than this machine may have in real time";
      return;
    }
    if (beside > 0) beside_ = std::make_unique<Team>(beside + 1, arm, patience_s);
    ready_ = start(bdsm::pools::ThreadClass::realtime);
    if (ready_ || !kMayBeOrdinary) return;
    // Refused: Linux without the privilege. Ordinary threads, workers and caller alike, on fresh pools.
    team_.renew();
    if (beside_ != nullptr) beside_->renew();
    realtime_ = false;
    fault_ = "";
    ready_ = start(bdsm::pools::ThreadClass::interactive);
  }
  ~Crew() {
    if (beside_ != nullptr) beside_->stop();
    team_.stop();
#if defined(__APPLE__)
    if (host_ != nullptr) bdsm::pools::OsIntervalTraits::release(host_);  // after those who may be in it
#endif
  }
  Crew(const Crew&) = delete;
  Crew& operator=(const Crew&) = delete;

  /// Every worker runs in its class, and has been told of its workgroup if the arm has one (run() checks at
  /// its end that it was there: a worker joins the host's at its first block).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// The workers and the caller are real time.
  [[nodiscard]] bool realtime() const noexcept { return realtime_; }
  /// Why the crew is not ready() or its last run failed, for a message; empty where neither did.
  [[nodiscard]] const char* fault() const noexcept { return fault_; }
  [[nodiscard]] Pool& pool() noexcept { return team_.pool(); }
  /// The second pool, where there is one.
  [[nodiscard]] Pool& beside() noexcept { return beside_->pool(); }

  /// Wakes the second pool for the block under way: work() calls it, once a block, when it likes. True where
  /// there is none.
  bool begin_beside() noexcept BDSM_NONBLOCKING {
    return beside_ == nullptr ||
           beside_->pool().begin_block(block_, beside_->participants()) == bdsm::Status::ok;
  }

  /// Opens a block of the pool for the next call of the host, with so many participants; one alone wakes
  /// nobody. False where the pool refused it. For a run that opens its blocks itself (run()), up to
  /// kMostCalls times in each; close() behind each of them.
  bool open(int participants) noexcept BDSM_NONBLOCKING {
    return team_.pool().begin_block(++block_, participants) == bdsm::Status::ok;
  }
  /// The host's call is over.
  void close() noexcept BDSM_NONBLOCKING {
    team_.pool().end_block();
    if (beside_ != nullptr) beside_->pool().end_block();
  }
  static constexpr int kMostCalls = Team::kMostCalls;  ///< open()s in one block of a run

  /// `blocks` blocks on a thread of the caller's class, each calling work(block) between begin_block and
  /// end_block, into `log` (cleared first); before them kWarmBlocks that are paced alike and logged nowhere
  /// (work's block is negative there): the threads find their cores, and the load's data its caches. False
  /// where the system gave the caller no class or interval, a call of work returned false (the run stops
  /// there), or a worker was outside the arm's workgroup at the end. Blocks that are far behind end the
  /// program (run_guard.hpp). `opens`: work opens the pool's blocks itself, open() and close(), one for each
  /// call of the host; the log then has no begin_us, and of the waits and the joins the last call's.
  template <class Work>
  [[nodiscard]] bool run(int blocks, Work&& work, BlockLog& log, bool opens = false) {
    log = BlockLog{};
    log.reserve(blocks);
    team_.open(blocks);
    if (beside_ != nullptr) beside_->open(blocks);
    bool ok = false;
    {
      bdsmtest::RunGuard end("bdsm_threads", period_s_);
      std::thread caller([&] { ok = paced(blocks, work, log, end, opens); });
      caller.join();
      // Every worker out of the last block's jobs: its note is written. Still under guard: a wait too.
      team_.pool().quiesce();
      if (beside_ != nullptr) beside_->pool().quiesce();
    }
    log.where = placement(team_.tracks(), team_.participants(), log.blocks);
    if (beside_ != nullptr) log.apart = apart(beside_->tracks(), beside_->participants() - 1, log.blocks);
    if (ok && !(team_.grouped() && (beside_ == nullptr || beside_->grouped()))) {
      fault_ = "a worker was outside its workgroup";
      ok = false;
    }
    return ok;
  }
  static constexpr int kWarmBlocks = Team::kWarmBlocks;

 private:
  /// Whether ordinary threads may stand in where the system refuses the real-time class.
#if defined(__APPLE__)
  static constexpr bool kMayBeOrdinary = false;
#else
  static constexpr bool kMayBeOrdinary = true;
#endif

  /// The pools started in class `cls`.
  bool start(bdsm::pools::ThreadClass cls) {
#if defined(__APPLE__)
    if (host_ == nullptr) host_ = bdsm::pools::OsIntervalTraits::create("bdsm_threads: the host");
    const bool ok = host_ != nullptr && team_.start(cls, period_s_, host_) &&
                    (beside_ == nullptr || beside_->start(cls, period_s_, host_));
#else
    const bool ok = team_.start(cls, period_s_) && (beside_ == nullptr || beside_->start(cls, period_s_));
#endif
    if (!ok) fault_ = "the system refused the workers, their class or their workgroup";
    return ok;
  }

  /// run()'s thread: the caller (the overview's table). `end` looks at each block, and ends the program where
  /// they are far behind.
  template <class Work>
  bool paced(int blocks, Work& work, BlockLog& log, bdsmtest::RunGuard& end, bool opens) {
    fault_ = "the system refused the caller its class or its interval";
    if (realtime_ && !take_class(audio_class(period_s_))) {
      if (team_.participants() > 1 || beside_ != nullptr || !kMayBeOrdinary) return false;
      realtime_ = false;  // no worker to be unlike: an ordinary caller, and the report says so
    }
#if defined(__APPLE__)
    os_workgroup_join_token_s token{};
    if (bdsm::pools::OsIntervalTraits::join(host_, token) != 0) return false;
#endif
    const bdsm::DenormalGuard guard;  // the audio thread's floating-point mode, which the jobs carry
    const Stopwatch& watch = stopwatch();
    const std::uint64_t period = due_ticks(period_s_);
    const double tick_s = period_s_ / static_cast<double>(period);
    const std::uint64_t rest = due_ticks(kRestS);
    double cpu = 0.0;
    std::uint64_t t_start = 0, went_home = 0;
    std::uint64_t due = due_now() + period;
    bool ok = true;
    for (int b = -kWarmBlocks; b < blocks && ok; ++b) {
      if (b == 0) {
        cpu = process_cpu_s();
        went_home = team_.went_home();
        t_start = watch.now();
      }
      // 1. Asleep until the block is due; a late one still sleeps a little, or a run of them would be one
      //    long computation, for which macOS takes the real-time class away. The workers sleep then too, so
      //    that every core has a gap in each block, whatever the load.
      const std::uint64_t earliest = due_now() + rest;
      if (due < earliest) {
        due = earliest;
        log.late += b >= 0 ? 1 : 0;
      }
      sleep_until(due);
      const std::uint64_t entry = due_now();
      due += period;
#if defined(__APPLE__)
      const bool cycle = bdsm::pools::OsIntervalTraits::start(host_, entry, entry + period) == 0;
#endif
      team_.stamp(entry, entry + period);
      const int cpu_index = cpu_now();
      team_.tracks()[0].note(b, cpu_index);
      if (beside_ != nullptr) {
        beside_->stamp(entry, entry + period);
        beside_->tracks()[0].note(b, cpu_index);
      }
      // 2. The block.
      block_ = Team::id_of(b) - 1;  // open() counts on from here
      const std::uint64_t t0 = watch.now();
      ok = opens || open(team_.participants());
      const std::uint64_t t1 = watch.now();
      ok = ok && work(b);
      if (!opens) close();
      const std::uint64_t t2 = watch.now();
#if defined(__APPLE__)
      if (cycle) (void)bdsm::pools::OsIntervalTraits::finish(host_);
#endif
      end.block(tick_s * static_cast<double>(static_cast<std::int64_t>(due_now() - due)));
      // 3. Its record, and the clock its core still runs at.
      if (b < 0) continue;
      log.chain_us.push_back(core_clock_us(watch));
      const bdsm::pools::BlockStats& s = team_.pool().last_block();
      log.block_us.push_back(watch.us(t0, t2));
      if (!opens) log.begin_us.push_back(watch.us(t0, t1));
      log.wait_us.push_back(1e6 * s.p0.total_s);
      if (s.participants > 1) {  // a call for the caller alone wants nobody
        if (s.joined == s.participants - 1)
          log.last_join_us.push_back(1e6 * s.last_join_s);
        else
          ++log.missing;
      }
      ++log.blocks;
    }
    log.wall_s = 1e-6 * watch.us(t_start, watch.now());
    log.cpu_s = process_cpu_s() - cpu;
    log.went_home = team_.went_home() - went_home;
#if defined(__APPLE__)
    bdsm::pools::OsIntervalTraits::leave(host_, token);
#endif
    fault_ = ok ? "" : "the pool refused a block, or the load a job";
    return ok;
  }

  /// The least a caller sleeps before a block that is already late: 200 us, long enough to block.
  static constexpr double kRestS = 200e-6;

  double period_s_;
  bool realtime_ = true;
  bool ready_ = false;
  const char* fault_ = "";   ///< fault()
  std::uint64_t block_ = 0;  ///< the pools' last block id (Team::id_of())
#if defined(__APPLE__)
  os_workgroup_interval_t host_ = nullptr;  ///< the caller's own interval
#endif
  Team team_;                     ///< the first pool
  std::unique_ptr<Team> beside_;  ///< the second; null: none
};

}  // namespace bdsmbench
