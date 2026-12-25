#pragma once
// -- Bench / bdsm_threads: the participants of one run, as a plug-in and its host make them -----------------
// OBJECT:    Crew, one run's participants: a new real-time pool of P - 1 workers in their class, on macOS in
//            a workgroup or in none (Arm), and the caller, a thread with a host audio thread's class that
//            sleeps between blocks; run() paces blocks of audio over them and fills a BlockLog: each block's
//            time, begin_block's, the last worker's join, participant 0's waits, the clock of its core, the
//            process's CPU time, and the group of cores each participant ran each block on.
// INVARIANT: one crew per run: a pool keeps its placement from block to block, so a second run on it would
//            repeat the first's; every block is timed from begin_block's first instruction to end_block's
//            return, the caller's sleep and the clock's reading never inside; the caller sleeps before every
//            block, a late one too, as a real-time thread must; a crew the system refuses says so (ready()),
//            and a run that did not end as it is labelled, a worker outside its workgroup, fails (run()).
// ENFORCED:  test: ctest's bdsm_threads_smoke; review: the numbers are report only.
// SEE:       machine.hpp (the clocks, the classes, the cores); main.cpp (which runs are made);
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

/// One run's blocks (run()'s record). Times in microseconds.
struct BlockLog {
  std::vector<double> block_us;      ///< begin_block's start to end_block's return
  std::vector<double> begin_us;      ///< begin_block alone, the wake inside
  std::vector<double> last_join_us;  ///< the last worker's join from the block's start, where all joined
  std::vector<double> wait_us;       ///< participant 0's timed waits (TimedSpin's, WaitTimes::total_s)
  std::vector<double> chain_us;      ///< core_clock_us() on the caller, right after the block
  int blocks = 0;                    ///< run
  int late = 0;         ///< begun after they were due: the block before left under 200 us of rest
  int missing = 0;      ///< with a worker absent or at rest
  double cpu_s = 0.0;   ///< the process's CPU time over the run, spinning included
  double wall_s = 0.0;  ///< the run's length, the sleeps included
  Placement where;      ///< the cores the threads ran on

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

/// One run's participants (the overview). Make it off the audio thread; its pool() is the executor to bind.
/// Not copyable. Destroy it once nothing is bound to its pool: it stops the workers.
class Crew {
 public:
  using Pool = bdsm::pools::RealtimePool<bdsm::pools::TimedSpin>;  ///< the plug-in's pool

  /// `participants` of them (1: the caller alone), blocks every period_s seconds, the workers in `arm`.
  Crew(int participants, double period_s, Arm arm)
      : participants_(participants),
        period_s_(period_s),
        arm_(arm),
        spotter_(tracks_),
        pool_(std::make_unique<Pool>(participants)) {
    ready_ = start(bdsm::pools::ThreadClass::realtime);
    if (ready_ || !kMayBeOrdinary) return;
    // Refused: Linux without the privilege. Ordinary threads, workers and caller alike, on a fresh pool.
    pool_ = std::make_unique<Pool>(participants);
    realtime_ = false;
    fault_ = "";
    ready_ = start(bdsm::pools::ThreadClass::interactive);
  }
  ~Crew() {
    pool_->stop();
#if defined(__APPLE__)
    (void)groups_.release();
    if (host_ != nullptr) bdsm::pools::OsIntervalTraits::release(host_);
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
  [[nodiscard]] Pool& pool() noexcept { return *pool_; }

  /// `blocks` blocks on a thread of the caller's class, each calling work(block) between begin_block and
  /// end_block, into `log` (cleared first); before them kWarmBlocks that are paced alike and logged nowhere
  /// (work's block is negative there): the threads find their cores, and the load's data its caches. False
  /// where the system gave the caller no class or interval, a call of work returned false (the run stops
  /// there), or a worker was outside the arm's workgroup at the end.
  template <class Work>
  [[nodiscard]] bool run(int blocks, Work&& work, BlockLog& log) {
    log = BlockLog{};
    log.reserve(blocks);
    for (int p = 0; p < participants_; ++p) tracks_[static_cast<std::size_t>(p)].open(blocks);
    bool ok = false;
    std::thread caller([&] { ok = paced(blocks, work, log); });
    caller.join();
    pool_->quiesce();  // every worker out of the last block's jobs: its note is written
    log.where = placement(tracks_, participants_, log.blocks);
    if (ok && !grouped()) {
      fault_ = "a worker was outside its workgroup";
      ok = false;
    }
    return ok;
  }
  /// The blocks before the first logged one: 53 ms at 128 samples.
  static constexpr int kWarmBlocks = 20;

 private:
  /// Whether ordinary threads may stand in where the system refuses the real-time class.
#if defined(__APPLE__)
  static constexpr bool kMayBeOrdinary = false;
#else
  static constexpr bool kMayBeOrdinary = true;
#endif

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
  /// The logged block of the pool's block `id` (paced() gives them ids from 1): below 0 in the warm-up.
  [[nodiscard]] static int logged(std::uint64_t id) noexcept BDSM_NONBLOCKING {
    return static_cast<int>(id) - 1 - kWarmBlocks;
  }

  /// The pool started in class `cls`, its workers given the caller's class and the arm's workgroup.
  bool start(bdsm::pools::ThreadClass cls) {
    const bool ok = try_start(cls);
    if (!ok) fault_ = "the system refused the workers, their class or their workgroup";
    return ok;
  }
  bool try_start(bdsm::pools::ThreadClass cls) {
    const int workers = participants_ - 1;
    pool_->set_observer(&spotter_);
#if defined(__APPLE__)
    if (host_ == nullptr) host_ = bdsm::pools::OsIntervalTraits::create("bdsm_threads: the host");
    if (host_ == nullptr) return false;
    if (arm_ != Arm::none && workers > 0) {
      if (groups_.prepare("bdsm_threads: the workers") != bdsm::Status::ok) return false;
      if (pool_->set_groups(&groups_) != bdsm::Status::ok) return false;
      if (arm_ == Arm::host) groups_.push(host_);
    }
#endif
    bdsm::pools::WorkerSetup setup;
    setup.cls = cls;
    setup.period_s = period_s_;
    if (pool_->start(setup, workers) != bdsm::Status::ok) return false;
    if (cls != bdsm::pools::ThreadClass::realtime) return true;
    if (workers == 0) return true;
    return pool_->apply_caller_class(audio_class(period_s_)) == bdsm::Status::ok &&
           pool_->ready_workers() == workers;
  }

  /// run()'s thread: the caller (the overview's table).
  template <class Work>
  bool paced(int blocks, Work& work, BlockLog& log) {
    fault_ = "the system refused the caller its class or its interval";
    if (realtime_ && !take_class(audio_class(period_s_))) {
      if (participants_ > 1 || !kMayBeOrdinary) return false;
      realtime_ = false;  // no worker to be unlike: an ordinary caller, and the report says so
    }
#if defined(__APPLE__)
    os_workgroup_join_token_s token{};
    if (bdsm::pools::OsIntervalTraits::join(host_, token) != 0) return false;
#endif
    const bdsm::DenormalGuard guard;  // the audio thread's floating-point mode, which the jobs carry
    const Stopwatch& watch = stopwatch();
    const std::uint64_t period = due_ticks(period_s_);
    const std::uint64_t rest = due_ticks(kRestS);
    double cpu = 0.0;
    std::uint64_t t_start = 0;
    std::uint64_t due = due_now() + period;
    bool ok = true;
    for (int b = -kWarmBlocks; b < blocks && ok; ++b) {
      if (b == 0) {
        cpu = process_cpu_s();
        t_start = watch.now();
      }
      // 1. Asleep until the block is due; a late one still sleeps a little, or a run of them would be one
      //    long computation, for which macOS takes the real-time class away.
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
      if (groups_.wants_stamps()) pool_->set_block_timing(bdsm::pools::BlockTiming{entry, entry + period});
#else
      (void)entry;
#endif
      tracks_[0].note(b, cpu_now());
      // 2. The block.
      const std::uint64_t t0 = watch.now();
      ok = pool_->begin_block(++block_, participants_) == bdsm::Status::ok;
      const std::uint64_t t1 = watch.now();
      ok = ok && work(b);
      pool_->end_block();
      const std::uint64_t t2 = watch.now();
#if defined(__APPLE__)
      if (cycle) (void)bdsm::pools::OsIntervalTraits::finish(host_);
#endif
      // 3. Its record, and the clock its core still runs at.
      if (b < 0) continue;
      log.chain_us.push_back(core_clock_us(watch));
      const bdsm::pools::BlockStats& s = pool_->last_block();
      log.block_us.push_back(watch.us(t0, t2));
      log.begin_us.push_back(watch.us(t0, t1));
      log.wait_us.push_back(1e6 * s.p0.total_s);
      if (participants_ > 1) {
        if (s.joined == participants_ - 1)
          log.last_join_us.push_back(1e6 * s.last_join_s);
        else
          ++log.missing;
      }
      ++log.blocks;
    }
    log.wall_s = 1e-6 * watch.us(t_start, watch.now());
    log.cpu_s = process_cpu_s() - cpu;
#if defined(__APPLE__)
    bdsm::pools::OsIntervalTraits::leave(host_, token);
#endif
    fault_ = ok ? "" : "the pool refused a block, or the load a job";
    return ok;
  }

  /// The least a caller sleeps before a block that is already late: 200 us, long enough to block.
  static constexpr double kRestS = 200e-6;

  int participants_;
  double period_s_;
  Arm arm_;
  bool realtime_ = true;
  bool ready_ = false;
  const char* fault_ = "";   ///< fault()
  std::uint64_t block_ = 0;  ///< the pool's last block id
  Tracks tracks_;            ///< each participant's own, written on its thread
  Spotter spotter_;          ///< writes the workers' tracks
#if defined(__APPLE__)
  bdsm::pools::Membership<> groups_;        ///< the workers' workgroups; outlives the pool's threads
  os_workgroup_interval_t host_ = nullptr;  ///< the caller's own interval
#endif
  std::unique_ptr<Pool> pool_;  ///< last, so it goes first
};

}  // namespace bdsmbench
