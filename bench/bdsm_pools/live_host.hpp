#pragma once
// -- Bench / Live host: an audio host's thread, the pool it calls, and what its blocks compute -------------
// OBJECT:    LiveHost<Work, Wait>, one configuration under measurement: a real-time thread that plays a live
//            host's part, a RealtimePool<Wait> with real-time workers in a workgroup or in none (Where), and
//            the work of each block. Two works: Load, shaped like the piano's, and StubKeys, StubPiano's
//            keys. Block, what one block gave; and the small tools the measurements share: the clock, a
//            thread's processor time, percentiles (Samples), and threads that keep cores busy (Hogs).
// INVARIANT: on the host's thread, between two blocks, nothing allocates, prints or waits but for the next
//            period (or, where it never has to wait for one, for five milliseconds every half second); what
//            it records goes into memory made and touched beforehand; every thread made here is joined by
//            the object that made it; a system that refuses a class or a workgroup is reported (ok(),
//            in_place()), never measured unseen; no host has more threads than a program of ours may have in
//            real time, and one whose blocks are far behind ends the program.
// ENFORCED:  test: ctest's bdsm_pools_live_smoke runs each measurement for a moment; static: the units and
//            the observer are BDSM_NONBLOCKING, under -Werror=function-effects; review: the numbers are
//            report-only.
// SEE:       bdsm_pools_live.cpp and bdsm_pools_claims.cpp (the measurements; the second brings a work of its
//            own, the piano's strings); block_pool.hpp, membership.hpp (what is measured);
//            stub_piano.hpp (the keys); tests/cpp/run_guard.hpp (the rules of a program with real-time
//            threads, and what ends it); tests/cpp/workgroup_bench.cpp and pool_bench.cpp (the short
//            report-only benches this grew from); ADR-0003 5.2 to 5.6 (the pool) and 7.5 (what a number of
//            record carries).
//
// The host's thread. A live host's callback comes on a thread that the system runs as real time, asleep until
// its period begins, and, since macOS 11, inside a workgroup whose interval it starts and finishes around
// each period. All three matter to a pool: blocks that follow one another without a pause hide the wake-up of
// the workers, an ordinary thread loses its core to the real-time workers it wakes, and the interval tells
// the system how fast the cores should run. So LiveHost does the same: it declares a time constraint of its
// period, waits for each start with mach_wait_until, and drives an interval of its own. "Back to back" leaves
// both out, for the measurement that wants workers which never sleep: the calls that drive an interval leave
// gaps long enough to sleep in. Such a host waits for five milliseconds every half second instead, or macOS
// would take the real-time class from it after a second of computing; and so does a paced host whose blocks
// take longer than their periods. Five, because the workers sleep then too, and whatever else the Mac has to
// do needs a pause of that kind on every core (late_watch.hpp asks a plug-in's host for as much).
//
//   Where the workers are       as in
//   ------------------------------------------------------------------------------------------------
//   Where::host                 an Audio Unit, whose host hands its workgroup over (the ring)
//   Where::own                  a VST3 plug-in: the pool's private interval, which worker 1 drives
//   Where::none                 no workgroup at all: what the first two are worth
//
// The work of a block is a class of its own, which the host asks two things (LiveHost's template parameter):
//
//   prepare(pool, setup, ...)      ready for blocks of this length on this pool, its jobs bound there
//   block(pool, id, n, ask, at)    one block of n samples, opened and closed on the pool, for as many
//                                  participants as `ask` says, loud or light
//
// A run() begins, if asked to, with blocks that are in no number, on the same audio thread as the rest: a new
// thread's core is not fast yet, and the system may still move the threads about. Where they are matters. The
// performance cores come in clusters that share an L2 cache (two of four on an M2 Pro), and a worker in
// another cluster than the caller's takes longer over whatever the two hand to each other. Which cluster a
// thread runs in is the system's choice, and changes now and then: a run may hold a few such blocks or many,
// and they make its highest percentiles. So the reports say how many of the workers' blocks began in another
// cluster than the caller's (Placement).
//
// After a block the host may open an empty one for worker 1 and hold it until the worker is in (Ask::warm):
// so the private interval does not cool down while light blocks leave the workers asleep. A light block of
// the work itself would not do, since it is over before the worker that it woke has arrived. The plug-ins'
// pool can do the same, and does not (plugin/common/worker_pool.hpp, "A warm interval").
//
// Load. Two numbers of the typical piano scene shape it (ADR-0003 section 8): 1.06 cores of work, a tenth of
// it serial. (A measurement may ask for more work of the same shape.) Every 32 samples (a control period) the
// caller works alone, then the participants share a job of 32 equal units. A unit is a fixed number of
// multiply-adds, not a fixed time: on a slower core it takes longer, which is what the measurements must see.
// How many make a microsecond is measured once, on a real-time thread at full speed (Load::calibrate).
//
// The cores' clock. A core has no one speed: the system slows a quiet machine's cores down, to half and less
// than half, and speeds them up as work comes, so the same block may take half as long again at one moment as
// at another. The caller's first part of its own in each block, a known number of multiply-adds, tells how
// fast its core ran (Block::speed); without that, a block's time on a quiet machine says little.
//
// The participants of a Load wait for one another at the end of each job only, never sample by sample as the
// piano's clusters will: what is measured of waits here says nothing of those.
//
// StubKeys. A real instrument behind the engine's facade, StubPiano with all its 88 keys down: the only one
// there is until the piano, and a light one, 1.6% of a period on one core.

#include <AudioToolbox/AudioWorkInterval.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <memory>
#include <pthread.h>
#include <sys/sysctl.h>
#include <thread>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/engine/stub_piano.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/membership.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/job.hpp"

#include "run_guard.hpp"

namespace bdsmbench {

using bdsm::Status;

inline constexpr double kRateHz = 48000.0;          ///< the host's sample rate
inline constexpr int kTick = bdsm::kControlPeriod;  ///< samples: no job crosses a control tick

// ===========================================================================================================
// The clock, processor time, and where a thread runs
// ===========================================================================================================

/// mach_absolute_time ticks in `seconds`.
inline std::uint64_t ticks(double seconds) {
  return bdsm::pools::mach_ticks(seconds, bdsm::pools::mach_timebase());
}
/// Microseconds in `t` ticks.
inline double us(std::uint64_t t) {
  const bdsm::pools::MachTimebase tb = bdsm::pools::mach_timebase();
  return 1e-3 * static_cast<double>(t) * static_cast<double>(tb.numer) / static_cast<double>(tb.denom);
}

/// The processor time thread `t` has used, user and system [s]; 0 if the system does not say.
inline double cpu_seconds(pthread_t t) {
  thread_basic_info_data_t i{};
  mach_msg_type_number_t n = THREAD_BASIC_INFO_COUNT;
  if (thread_info(pthread_mach_thread_np(t), THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&i), &n) !=
      KERN_SUCCESS) {
    return 0.0;
  }
  return static_cast<double>(i.user_time.seconds + i.system_time.seconds) +
         1e-6 * static_cast<double>(i.user_time.microseconds + i.system_time.microseconds);
}

/// The efficiency cores, which Apple silicon numbers from 0; the performance cores follow.
inline int efficiency_cores() {
  static const int cores = [] {
    int n = 0;
    std::size_t size = sizeof n;
    return sysctlbyname("hw.perflevel1.logicalcpu", &n, &size, nullptr, 0) == 0 ? n : 0;
  }();
  return cores;
}

BDSM_POOLS_ESCAPE_BEGIN
/// mach_absolute_time on the audio path: a register and a page the kernel shares, no system call, but not
/// annotated so.
inline std::uint64_t clock_now() noexcept BDSM_NONBLOCKING { return mach_absolute_time(); }
/// The number of the core the calling thread is on; -1 if the system does not say. A register read, not
/// annotated so.
inline int core_now() noexcept BDSM_NONBLOCKING {
  std::size_t c = 0;
  return pthread_cpu_number_np(&c) == 0 ? static_cast<int>(c) : -1;
}
BDSM_POOLS_ESCAPE_END

// ===========================================================================================================
// Samples, and busy cores
// ===========================================================================================================

/// Values of one quantity, room for all of them made at once; read once sorted.
class Samples {
 public:
  /// Room for `n`, its pages touched.
  explicit Samples(std::size_t n = 0) : v_(n, 0.0F) {}
  /// One more, if there is room; on the host's thread.
  void add(double x) noexcept {
    if (count_ < v_.size()) v_[count_++] = static_cast<float>(x);
  }
  /// How many there are.
  [[nodiscard]] std::size_t count() const noexcept { return count_; }
  /// After the last add(), once: sorts them for at().
  void sort() { std::sort(v_.begin(), v_.begin() + static_cast<std::ptrdiff_t>(count_)); }
  /// The value a share `q` of them does not exceed (0 the least, 1 the largest); NaN without any.
  [[nodiscard]] double at(double q) const {
    if (count_ == 0) return std::nan("");
    return static_cast<double>(v_[static_cast<std::size_t>(q * static_cast<double>(count_ - 1))]);
  }

 private:
  std::vector<float> v_;   ///< the values
  std::size_t count_ = 0;  ///< how many are in
};

/// `n` ordinary threads that never rest, while this lives: other programs' work beside the host's.
class Hogs {
 public:
  /// They start at once.
  explicit Hogs(int n) {
    for (int i = 0; i < n; ++i) {
      threads_.emplace_back([this] {
        double x = 0.5;
        while (!stop_.load(std::memory_order_relaxed)) {
          for (int k = 0; k < 10000; ++k) x = bdsm::fmadd(x, 0.999999, 1e-9);
        }
        sink_.store(x, std::memory_order_relaxed);
      });
    }
  }
  /// They stop, and are waited for.
  ~Hogs() {
    stop_ = true;
    for (std::thread& t : threads_) t.join();
  }
  Hogs(const Hogs&) = delete;
  Hogs& operator=(const Hogs&) = delete;

 private:
  std::atomic<bool> stop_{false};     ///< the object goes
  std::atomic<double> sink_{0.0};     ///< where their work ends, so that it is done
  std::vector<std::thread> threads_;  ///< the threads
};

// ===========================================================================================================
// One configuration, and one block
// ===========================================================================================================

/// What the workers are in (the overview's table).
enum class Where { host, own, none };
/// Its name in the reports.
inline const char* name_of(Where w) {
  return w == Where::host ? "host's" : w == Where::own ? "private" : "none";
}

/// One configuration.
struct Setup {
  int samples = 128;         ///< the block's length
  int workers = 3;           ///< the pool's workers; the participants are one more
  Where where = Where::own;  ///< their workgroup
  bool paced = true;         ///< a block per period; false: back to back
};

/// What a measurement asks of a block.
struct Ask {
  int participants = 1;  ///< how many may have it
  bool loud = true;      ///< the full work; false: a hundredth of Load's, or no key down
  bool warm = false;     ///< an empty block after it, which worker 1 joins (the overview)
};

/// Moments of a block on mach_absolute_time's clock, for a work that opens the pool's block itself.
struct Moments {
  std::uint64_t begun = 0;                ///< begin_block returned; 0: not known
  std::uint64_t own = 0;                  ///< ticks that the caller's first part of its own took; 0: none
  double own_us = 0.0;                    ///< what it takes at full speed [us]
  std::atomic<std::uint64_t> job_end{0};  ///< the block's last job ended; the workers read it
};

// ===========================================================================================================
// The two works
// ===========================================================================================================

/// `n` multiply-adds in a chain, from `x`.
inline double work(double x, int n) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < n; ++i) x = bdsm::fmadd(x, 0.999999, 1e-9 * static_cast<double>(i));
  return x;
}

/// A block's work (the overview), as an instrument's jobs give it to a pool.
class Load {
 public:
  static constexpr int kUnits = 32;           ///< the units of a job
  static constexpr double kCores = 1.06;      ///< the work: this many performance cores' (section 8)
  static constexpr double kSerialPart = 0.1;  ///< of it, what the caller does alone

  /// Multiply-adds per microsecond on a performance core at its full speed: the fastest of the runs of
  /// 0.2 ms or so that a real-time thread of its own makes in 0.3 s. It makes them without a pause, because
  /// the cores of a quiet machine run slowly and speed up only while there is work: with a millisecond
  /// between two runs they stayed at half of it (426 per us instead of 816, M2 Pro).
  static double calibrate() {
    double best = 0.0;
    std::thread([&best] {
      const auto t = static_cast<std::uint32_t>(ticks(1e-3));
      (void)bdsm::pools::declare_own_time_constraint(bdsm::pools::clamp_time_constraint({t, t / 2, t}));
      double x = 0.5;
      const std::uint64_t over = mach_absolute_time() + ticks(0.3);
      for (std::uint64_t t0 = mach_absolute_time(); t0 < over;) {
        x = work(x, 200000);
        asm volatile("" : : "r,m"(x) : "memory");  // the work is done before the clock is read again
        const std::uint64_t t1 = mach_absolute_time();
        best = std::max(best, 200000.0 / us(t1 - t0));
        t0 = t1;
      }
    }).join();
    return best;
  }

  /// The job for the pool's participants, bound to it; `per_us`: calibrate()'s; `cores`: the work.
  template <class Pool>
  Status prepare(Pool& pool, const Setup& /*setup*/, double per_us, double cores = kCores) {
    const double period_us = 1e6 * kTick / kRateHz;
    per_us_ = per_us;
    serial_ = static_cast<int>(cores * kSerialPart * period_us * per_us);
    unit_ = static_cast<int>(cores * (1.0 - kSerialPart) * period_us * per_us / kUnits);
    std::array<bdsm::rt::SubBlockSpec, kUnits> specs{};
    for (std::size_t u = 0; u < specs.size(); ++u) {
      units_[u].load = this;
      specs[u].kind = bdsm::rt::SubBlockKind::plain;
      specs[u].fn = &run_unit;
      specs[u].ctx = &units_[u];
    }
    bdsm::rt::JobSpec spec;
    spec.max_participants = pool.max_participants();
    spec.subblocks = specs;
    const Status built = plan_.init(arena_, spec);
    return built == Status::ok ? plan_.template bind<typename Pool::Wait>(pool) : built;
  }

  /// One block: per control period in it, a serial part and a job, each in proportion to its samples; a light
  /// block has a hundredth of the work, in the same jobs. False if the pool or a job was refused.
  template <class Pool>
  bool block(Pool& pool, std::uint64_t id, int n, const Ask& ask, Moments& at) noexcept BDSM_NONBLOCKING {
    bool ok = pool.begin_block(id, ask.participants) == Status::ok;
    at.begun = clock_now();
    at.own = 0;
    parts_ = ask.loud ? kLoud : kLoud / 100;
    while (n > 0) {
      const int len = std::min(n, kTick - phase_);
      now_ = len;
      const std::uint64_t t0 = clock_now();
      x_ = work(x_, scaled(serial_));
      if (at.own == 0) {
        at.own = std::max<std::uint64_t>(1, clock_now() - t0);
        at.own_us = scaled(serial_) / per_us_;
      }
      ok = plan_.run(len, ask.participants, sample_) == Status::ok && ok;
      sample_ += static_cast<std::uint64_t>(len);
      phase_ = (phase_ + len) % kTick;
      n -= len;
    }
    at.job_end.store(clock_now(), std::memory_order_relaxed);
    pool.end_block();
    return ok;
  }

 private:
  /// One unit's place, on granules of its own.
  struct alignas(bdsm::rt::kSharingGranule) Unit {
    Load* load = nullptr;  ///< whose
    double x = 0.5;        ///< its chain's value
  };
  /// The job's function: one unit's chain, on whichever participant claimed it.
  static void run_unit(void* ctx, int /*n*/, int /*participant*/) noexcept BDSM_NONBLOCKING {
    Unit& u = *static_cast<Unit*>(ctx);
    u.x = work(u.x, u.load->scaled(u.load->unit_));
  }
  /// `full`, the multiply-adds of a full loud control period's part, for the running job.
  [[nodiscard]] int scaled(int full) const noexcept BDSM_NONBLOCKING {
    return static_cast<int>(static_cast<std::int64_t>(full) * now_ * parts_ / (kTick * kLoud));
  }
  static constexpr int kLoud = 1000;  ///< parts_ of a loud block

  double per_us_ = 1.0;               ///< calibrate()'s
  int serial_ = 0;                    ///< the serial part of a full control period, multiply-adds
  int unit_ = 0;                      ///< a unit of one
  int now_ = kTick;                   ///< the running job's samples
  int parts_ = kLoud;                 ///< the running block's share of the full work, in kLoud-ths
  int phase_ = 0;                     ///< the next sample's place in its control period
  std::uint64_t sample_ = 0;          ///< the next sample
  double x_ = 0.5;                    ///< the serial chain's value
  std::array<Unit, kUnits> units_{};  ///< the units
  bdsm::StaticArena<bdsm::rt::JobPlan::required_bytes(
      bdsm::rt::JobPlan::Shape{.subblocks = kUnits, .max_participants = bdsm::rt::JobPlan::kMaxParticipants})>
      arena_;               ///< the plan's words
  bdsm::rt::JobPlan plan_;  ///< the job; last, so that it goes first
};

/// StubPiano's 88 keys, all down in a loud block and none in a light one.
class StubKeys {
 public:
  /// The engine for these blocks, its job bound to the pool.
  template <class Pool>
  Status prepare(Pool& pool, const Setup& setup) {
    left_.resize(static_cast<std::size_t>(setup.samples));
    right_.resize(static_cast<std::size_t>(setup.samples));
    const Status ready = piano_.prepare(kRateHz, setup.samples, &pool);
    return ready == Status::ok ? piano_.template bind_executor<typename Pool::Wait>(pool) : ready;
  }
  /// One block, which the engine opens on the pool under ids of its own. The keys go down with the first loud
  /// block, whose time their 88 messages are part of, and fall silent at once with the first light one.
  template <class Pool>
  bool block(Pool& /*pool*/, std::uint64_t /*id*/, int n, const Ask& ask,
             Moments& /*at*/) noexcept BDSM_NONBLOCKING {
    using bdsm::engine::StubPiano;
    if (ask.loud != down_) {
      down_ = ask.loud;
      for (int key = StubPiano::kLowestKey; down_ && key <= StubPiano::kHighestKey; ++key) {
        const std::array<std::uint8_t, 3> on{0x90, static_cast<std::uint8_t>(key), 100};
        (void)piano_.push_midi(on.data(), 3, 0);
      }
      const std::array<std::uint8_t, 3> all_sound_off{0xB0, 120, 0};
      if (!down_) (void)piano_.push_midi(all_sound_off.data(), 3, 0);
    }
    piano_.set_participants(ask.participants, bdsm::engine::Engine::Count::exactly);
    piano_.process(left_.data(), right_.data(), n);
    return piano_.refused_blocks() == 0;
  }

 private:
  bool down_ = false;              ///< the keys are
  std::vector<float> left_;        ///< where the sound goes
  std::vector<float> right_;       ///< and the other channel
  bdsm::engine::StubPiano piano_;  ///< the instrument
};

// ===========================================================================================================
// The host
// ===========================================================================================================

/// What one block gave, as the host's thread hands it to a measurement.
struct Block {
  const bdsm::pools::BlockStats& stats;  ///< the pool's own record
  double begin_us = 0.0;                 ///< begin_block's time on the host's thread; 0 if the work kept it
  double whole_us = 0.0;                 ///< from the callback's start to its end
  bool on_time = true;                   ///< it started when its period did (within a tenth of it)
  double speed = 0.0;         ///< the caller's core, 1 at Load's full speed; 0 if the work says nothing
  int wakes = 0;              ///< of the workers, by this block and the empty one after it
  bool joined_empty = false;  ///< worker 1 joined the empty one
};

/// Where the workers ran, and how long they took to leave: written by the workers, a row each.
class Placement final : public bdsm::pools::PoolObserver {
 public:
  /// All the workers' counts together.
  struct Counts {
    std::uint64_t blocks = 0;      ///< blocks they joined
    std::uint64_t efficiency = 0;  ///< of them, begun on an efficiency core
    std::uint64_t apart = 0;       ///< of them, begun in another cluster of cores than the caller's
    std::uint64_t out_ticks = 0;   ///< from the last job's end to their way out, added up
  };
  Moments block;                     ///< the running block's moments, the work's to write
  std::atomic<int> caller_core{-1};  ///< the caller's core as the running block began, the host's to write

  void attach(int /*participant*/) noexcept override {}
  void region_open(int participant, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {
    Row& r = rows_[static_cast<std::size_t>(participant)];
    const int core = core_now();
    add(r.blocks, 1);
    if (core < efficiency_cores_) add(r.efficiency, 1);
    if (cluster(core) != cluster(caller_core.load(std::memory_order_relaxed))) add(r.apart, 1);
  }
  void region_close(int participant, const bdsm::pools::BlockInfo& /*b*/) noexcept BDSM_NONBLOCKING override {
    const std::uint64_t end = block.job_end.load(std::memory_order_relaxed);
    const std::uint64_t now = clock_now();
    if (now > end) add(rows_[static_cast<std::size_t>(participant)].out_ticks, now - end);
  }
  void note_park(int /*participant*/, std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}
  void note_wake(std::uint64_t /*id*/) noexcept BDSM_NONBLOCKING override {}

  /// From here on counts() counts. The rows stay the workers' alone: what they hold now is taken off.
  void mark() noexcept { mark_ = sum(); }
  /// The counts since mark().
  [[nodiscard]] Counts counts() const noexcept {
    const Counts now = sum();
    return {now.blocks - mark_.blocks, now.efficiency - mark_.efficiency, now.apart - mark_.apart,
            now.out_ticks - mark_.out_ticks};
  }

 private:
  /// One worker's counts, never taken back.
  struct alignas(bdsm::rt::kSharingGranule) Row {
    std::atomic<std::uint64_t> blocks{0}, efficiency{0}, apart{0}, out_ticks{0};  ///< as Counts has them
  };
  /// One writer per count.
  static void add(std::atomic<std::uint64_t>& n, std::uint64_t by) noexcept BDSM_NONBLOCKING {
    n.store(n.load(std::memory_order_relaxed) + by, std::memory_order_relaxed);
  }
  /// The rows, added up.
  [[nodiscard]] Counts sum() const noexcept {
    Counts c;
    for (const Row& r : rows_) {
      c.blocks += r.blocks.load(std::memory_order_relaxed);
      c.efficiency += r.efficiency.load(std::memory_order_relaxed);
      c.apart += r.apart.load(std::memory_order_relaxed);
      c.out_ticks += r.out_ticks.load(std::memory_order_relaxed);
    }
    return c;
  }
  /// The cluster of core `c`: 0 the efficiency cores', then the performance cores', cluster by cluster.
  [[nodiscard]] int cluster(int c) const noexcept BDSM_NONBLOCKING {
    return c < efficiency_cores_ ? 0 : 1 + (c - efficiency_cores_) / cluster_cores_;
  }

  std::array<Row, 16> rows_{};                                            ///< by participant
  Counts mark_;                                                           ///< the rows at mark()
  const int efficiency_cores_ = efficiency_cores();                       ///< read once, off the audio path
  const int cluster_cores_ = bdsm::pools::read_topology().cluster_cores;  ///< and the cores of a cluster
};

/// What a run() used, but for its first blocks that count for nothing.
struct Span {
  double seconds = 0.0;        ///< how long it lasted
  double host_cpu_s = 0.0;     ///< the audio thread's processor time
  double workers_cpu_s = 0.0;  ///< all the workers' processor time, between the blocks too
};

/// A live host with one configuration (the overview). Work: what its blocks compute; Wait: how the pool's
/// threads wait inside a block. Made and used by one thread, which is the host's message thread; run() makes
/// the audio thread for its length.
template <class Work, class Wait = bdsm::pools::TimedSpin>
class LiveHost {
 public:
  using Pool = bdsm::pools::RealtimePool<Wait>;  ///< the pool under measurement

  /// The pool, its workers real time in the class of a host with this period, and the work; `more`: what the
  /// work's prepare() takes besides the pool and the setup. ok() says whether the system gave all of it.
  template <class... More>
  explicit LiveHost(const Setup& setup, const More&... more) : setup_(setup), pool_(setup.workers + 1) {
    if (!bdsmtest::realtime_threads_fit(setup_.workers + 1)) return;
    host_ = AudioWorkIntervalCreate("bdsm_pools_live: the host", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
    if (host_ == nullptr) return;
    if (setup_.where != Where::none && (groups_.prepare("bdsm_pools_live: the workers") != Status::ok ||
                                        pool_.set_groups(&groups_) != Status::ok)) {
      return;
    }
    if (setup_.where == Where::host) groups_.push(host_);
    pool_.set_observer(&placement_);
    bdsm::pools::WorkerSetup workers;
    workers.cls = bdsm::pools::ThreadClass::realtime;
    workers.period_s = period_s();
    bdsm::pools::CallerClass caller;
    caller.cls = bdsm::pools::ThreadClass::realtime;
    caller.constraint = constraint();
    ok_ = pool_.start(workers, setup_.workers) == Status::ok &&
          (setup_.workers == 0 || pool_.apply_caller_class(caller) == Status::ok) &&
          pool_.ready_workers() == setup_.workers && work_.prepare(pool_, setup_, more...) == Status::ok;
  }
  /// The workers stop before the interval they are in goes, and before the host's.
  ~LiveHost() {
    pool_.quiesce();
    pool_.stop();
    (void)groups_.release();
    if (host_ != nullptr) os_release(host_);
  }
  LiveHost(const LiveHost&) = delete;
  LiveHost& operator=(const LiveHost&) = delete;

  /// The system gave the pool and its workgroups, and every worker the caller's class.
  [[nodiscard]] bool ok() const noexcept { return ok_; }
  /// How many workers are in the workgroup the configuration names, by their own word: all of them, once they
  /// have woken for a block.
  [[nodiscard]] int in_place() const noexcept {
    const bdsm::pools::GroupsReport r = groups_.report();
    return setup_.where == Where::host  ? r.in_host
           : setup_.where == Where::own ? r.in_interval
                                        : setup_.workers - r.in_host - r.in_interval;
  }
  /// The period of a block [s].
  [[nodiscard]] double period_s() const noexcept { return setup_.samples / kRateHz; }
  /// The work; the pool, the workers' workgroups and their places.
  [[nodiscard]] Work& work() noexcept { return work_; }
  [[nodiscard]] Pool& pool() noexcept { return pool_; }
  [[nodiscard]] bdsm::pools::Membership<>& groups() noexcept { return groups_; }
  [[nodiscard]] Placement& placement() noexcept { return placement_; }

  /// Plays `blocks` blocks on an audio thread of their own: `ask(b)` says what each is, `on_block(b, Block)`
  /// gets what it gave; both run on that thread. `settle_s` seconds of blocks like the first come before them
  /// and are in no number (the overview). `aside()` runs on the calling thread meanwhile, again and again,
  /// until all is over. False if the system refused the thread its class or its workgroup, or if a block was
  /// refused, which ends the run. Blocks that are far behind end the program (run_guard.hpp).
  bool run(std::uint64_t blocks, const std::function<Ask(std::uint64_t)>& ask,
           const std::function<void(std::uint64_t, const Block&)>& on_block, double settle_s = 0.0,
           const std::function<void()>& aside = {}) {
    if (!ok_) return false;
    const auto settle = static_cast<std::uint64_t>(settle_s / period_s());
    std::atomic<bool> playing{true};
    bool worked = false;
    bdsmtest::RunGuard guard("bdsm_pools", period_s());
    std::thread audio([&] {
      worked = play(settle, blocks, ask, on_block, guard);
      playing = false;
    });
    while (aside && playing.load()) aside();
    audio.join();
    pool_.quiesce();  // every worker out of the last block's jobs, under guard still: this is a wait too
    return worked;
  }
  /// What the last run used.
  [[nodiscard]] const Span& span() const noexcept { return span_; }

 private:
  /// The processor time all the workers have used since they started [s].
  [[nodiscard]] double workers_cpu_s() {
    double s = 0.0;
    for (int w = 1; w <= setup_.workers; ++w) s += cpu_seconds(pool_.handle(w));
    return s;
  }
  /// The host's time constraint: its period, half of it computation.
  [[nodiscard]] bdsm::pools::TimeConstraint constraint() const {
    const auto t = static_cast<std::uint32_t>(ticks(period_s()));
    return bdsm::pools::clamp_time_constraint({t, t / 2, t});
  }

  /// An empty block for worker 1, held open until it is in, or for 50 us; due with the host's at `deadline`.
  /// Whether it joined.
  bool warm_up(std::uint64_t deadline) noexcept BDSM_NONBLOCKING {
    const std::uint64_t from = clock_now();
    if (groups_.wants_stamps()) pool_.set_block_timing({std::min(from, deadline), deadline});
    if (pool_.begin_block(kEmptyBlock, 2) != Status::ok) return false;
    while (pool_.phase(1) != bdsm::pools::WorkerPhase::in_block && clock_now() - from < hold_) {
      bdsm::rt::cpu_relax();
    }
    pool_.end_block();
    return pool_.last_block().joined > 0;
  }

  /// run(), on the audio thread; `settle`: the first blocks, which count for nothing; `guard` looks at every
  /// block.
  bool play(std::uint64_t settle, std::uint64_t blocks, const std::function<Ask(std::uint64_t)>& ask,
            const std::function<void(std::uint64_t, const Block&)>& on_block, bdsmtest::RunGuard& guard) {
    os_workgroup_join_token_s token{};
    if (bdsm::pools::declare_own_time_constraint(constraint()) != Status::ok ||
        os_workgroup_join(host_, &token) != 0) {
      return false;
    }
    const std::uint64_t period = ticks(period_s());
    const std::uint64_t half_second = ticks(0.5);
    std::uint64_t due = mach_absolute_time() + period;
    std::uint64_t slept = mach_absolute_time();
    std::uint64_t from = 0;  // where the span begins
    Span before;             // what was used until then
    bool ok = true;
    for (std::uint64_t k = 0; ok && k < settle + blocks; ++k) {
      if (k == settle) {
        placement_.mark();
        before = {0.0, cpu_seconds(pthread_self()), workers_cpu_s()};
        from = mach_absolute_time();
      }
      if (setup_.paced && mach_absolute_time() < due) {
        mach_wait_until(due);
        slept = mach_absolute_time();
      } else if (mach_absolute_time() - slept > half_second) {
        mach_wait_until(mach_absolute_time() + ticks(5e-3));
        slept = mach_absolute_time();
      }
      const std::uint64_t entry = mach_absolute_time();
      const bool on_time = !setup_.paced || entry - due < period / 10;
      const std::uint64_t over = (setup_.paced ? due : entry) + period;  // when this block should be over
      due = std::max(over, entry);  // a late block's successor does not try to catch up
      if (setup_.paced) (void)os_workgroup_interval_start(host_, entry, entry + period, nullptr);
      const std::uint64_t b = k < settle ? 0 : k - settle;
      const Ask a = ask(b);
      if (groups_.wants_stamps()) pool_.set_block_timing({entry, entry + period});
      placement_.caller_core.store(core_now(), std::memory_order_relaxed);
      const std::uint64_t t0 = mach_absolute_time();
      ok = work_.block(pool_, b_ + k, setup_.samples, a, placement_.block);
      const std::uint64_t end = mach_absolute_time();
      const bdsm::pools::BlockStats stats = pool_.last_block();
      const bool joined_empty = a.warm && warm_up(entry + period);
      if (setup_.paced) (void)os_workgroup_interval_finish(host_, nullptr);
      const std::uint64_t now = mach_absolute_time();
      guard.block(now > over ? 1e-6 * us(now - over) : 0.0);
      if (k < settle) continue;
      on_block(b, Block{stats, us(std::max(placement_.block.begun, t0) - t0), us(end - entry), on_time,
                        placement_.block.own == 0 ? 0.0 : placement_.block.own_us / us(placement_.block.own),
                        stats.wakes + (a.warm ? pool_.last_block().wakes : 0), joined_empty});
    }
    b_ += settle + blocks;
    span_ = {1e-6 * us(mach_absolute_time() - from), cpu_seconds(pthread_self()) - before.host_cpu_s,
             workers_cpu_s() - before.workers_cpu_s};
    os_workgroup_leave(host_, &token);
    return ok;
  }

  const Setup setup_;                        ///< the configuration
  bool ok_ = false;                          ///< ok()
  os_workgroup_interval_t host_ = nullptr;   ///< the host's own interval
  Placement placement_;                      ///< before the pool, whose workers write to it
  bdsm::pools::Membership<> groups_;         ///< before the pool, whose workers are in them
  Pool pool_;                                ///< the pool
  Work work_;                                ///< its jobs wait for the pool's workers as they go: after it
  std::uint64_t b_ = 0;                      ///< the next block's id
  const std::uint64_t hold_ = ticks(50e-6);  ///< the longest an empty block waits for its worker
  static constexpr std::uint64_t kEmptyBlock = ~std::uint64_t{0};  ///< its id, which no other block has
  Span span_;                                                      ///< span()
};

}  // namespace bdsmbench
