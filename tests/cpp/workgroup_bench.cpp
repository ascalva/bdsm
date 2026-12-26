// -- Tests / bdsm_workgroup_bench: what the workers' workgroup calls cost, report-only (macOS) --------------
// OBJECT:    bdsm_workgroup_bench, a tool that times on this machine, and prints the minimum, the median and
//            the 99th percentile of: a private interval's start and finish, and a join and a leave, on a
//            real-time thread, just awake and again at once; and, in blocks paced as a host's, with the
//            workers in no workgroup, in the pool's private interval, and in the host's: begin_block on the
//            caller, the last worker's join from the block's start, and the driver's start and finish in
//            place. "--smoke" runs one tiny round (ctest's workgroup_bench_smoke).
// INVARIANT: it reports and judges nothing: it exits 0 after its rounds (1 for a bad argument, 2 if the
//            system gives no interval or the pool refuses to start); each round runs every configuration
//            once, in the same order, and prints its 1-minute load; it has four real-time threads at most,
//            and blocks that are far behind end it (run_guard.hpp).
// ENFORCED:  test: ctest's workgroup_bench_smoke runs "--smoke" in every macOS test run, so the tool keeps
//            building and running; review: the numbers are report-only.
// SEE:       pools/workgroups/include/bdsm/pools/{work_interval.hpp, workgroup_ring.hpp, membership.hpp} (the
//            code measured); pool_bench.cpp (the pools' own numbers, the same protocol); the P6 plan's P6.3
//            "Benchmarks" and P6.7 (the session of record); PROGRESS.md's P6.3 entry (the numbers measured).
//
// What is measured, and why. ADR-0003 5.8 lets a worker make a few system calls besides its park: the driver
// of the private interval one start and one finish per block, and every worker a join and a leave when its
// workgroup changes. The first two are paid in every block of a VST3 plug-in, on worker 1, before it can take
// its first unit; so what matters is their cost where they are made, by a worker that has just woken, with
// cold caches, and what they do to the time until the last worker is in the block. The calls alone are timed
// too, twice in a row: the second time shows the call without the wake-up's cold start.
//
// The caller is a host's audio thread as far as the system can tell: real time, asleep between blocks of 128
// samples at 48 kHz, and in an interval of its own ("the host's") that it starts and finishes around each
// block, in every arm. The arms differ in what the workers are in:
//
//   none      no workgroup (the system may still place them with the caller that woke them)
//   private   the pool's private interval, driven by worker 1: a VST3 plug-in, and any at its start
//   host      the caller's interval, delivered through the ring: an AU in a host that has one
//
// Not here: the pools' wake and the time constraint (pool_bench.cpp); numbers of record, placement under
// load, and what it does for the sound (P6.7, and A9 in Live).
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mach/mach_time.h>
#include <map>
#include <stdlib.h>  // getloadavg
#include <string>
#include <thread>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/pools/block_pool.hpp"
#include "bdsm/pools/membership.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/work_interval.hpp"
#include "bdsm/pools/workgroup_ring.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "run_guard.hpp"

namespace {

using bdsm::Status;
using bdsm::pools::BlockTiming;
using bdsm::pools::OsGroupTraits;
using bdsm::pools::OsIntervalTraits;
using RtPool = bdsm::pools::RealtimePool<bdsm::pools::TimedSpin>;

constexpr double kPeriodS = 128.0 / 48000.0;  ///< the blocks' period: 128 samples at 48 kHz

/// mach_absolute_time ticks in `seconds`, and microseconds in ticks.
std::uint64_t ticks(double seconds) { return bdsm::pools::mach_ticks(seconds, bdsm::pools::mach_timebase()); }
double us(std::uint64_t t) {
  const bdsm::pools::MachTimebase tb = bdsm::pools::mach_timebase();
  return 1e-3 * static_cast<double>(t) * static_cast<double>(tb.numer) / static_cast<double>(tb.denom);
}

/// Samples of the driver's calls in place, in ticks: written by the driver, read once the pool has stopped.
struct CallTimes {
  std::vector<std::uint64_t> start;   ///< each start
  std::vector<std::uint64_t> finish;  ///< each finish
};
/// The system's interval calls, the start and the finish timed (into room reserved beforehand).
struct TimedIntervalTraits : OsIntervalTraits {
  CallTimes* times = nullptr;  ///< where to; null: nowhere

  BDSM_POOLS_ESCAPE_BEGIN
  [[nodiscard]] int start(Handle h, std::uint64_t at, std::uint64_t due) noexcept BDSM_NONBLOCKING {
    const std::uint64_t t0 = mach_absolute_time();
    const int error = OsIntervalTraits::start(h, at, due);
    note(times != nullptr ? &times->start : nullptr, t0);
    return error;
  }
  [[nodiscard]] int finish(Handle h) noexcept BDSM_NONBLOCKING {
    const std::uint64_t t0 = mach_absolute_time();
    const int error = OsIntervalTraits::finish(h);
    note(times != nullptr ? &times->finish : nullptr, t0);
    return error;
  }

 private:
  /// One more sample, if there is room: no allocation on a worker.
  static void note(std::vector<std::uint64_t>* to, std::uint64_t t0) noexcept BDSM_NONBLOCKING {
    if (to != nullptr && to->size() < to->capacity()) to->push_back(mach_absolute_time() - t0);
  }
  BDSM_POOLS_ESCAPE_END
};
using Groups = bdsm::pools::Membership<OsGroupTraits, TimedIntervalTraits>;

/// Every number, by what it is and in which configuration, in the order first added.
class Report {
 public:
  /// One more sample, in microseconds.
  void add(const std::string& what, double value) {
    if (samples_.find(what) == samples_.end()) order_.push_back(what);
    samples_[what].push_back(value);
  }
  /// The table.
  void print() const {
    std::printf("\n%-64s %7s %8s %8s %8s\n", "us", "n", "min", "median", "p99");
    for (const std::string& what : order_) {
      std::vector<double> v = samples_.at(what);
      std::sort(v.begin(), v.end());
      const auto at = [&v](double q) {
        return v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))];
      };
      std::printf("%-64s %7zu %8.2f %8.2f %8.2f\n", what.c_str(), v.size(), v.front(), at(0.5), at(0.99));
    }
  }

 private:
  std::vector<std::string> order_;                      ///< the rows, as first added
  std::map<std::string, std::vector<double>> samples_;  ///< their samples
};

/// `fn` on a thread of its own with a host audio thread's time constraint; false if the system refused it.
template <class Fn>
bool on_audio_thread(Fn&& fn) {
  bool ok = false;
  std::thread([&] {
    const auto t = static_cast<std::uint32_t>(ticks(kPeriodS));
    ok = bdsm::pools::declare_own_time_constraint(bdsm::pools::clamp_time_constraint({t, t / 2, t})) ==
         Status::ok;
    if (ok) fn();
  }).join();
  return ok;
}

/// The calls alone: `n` times each, the first right after 1 ms asleep, the second at once.
bool calls_alone(int n, Report& report) {
  const os_workgroup_interval_t g = OsIntervalTraits::create("bdsm bench: the calls");
  if (g == nullptr) return false;
  bool worked = true;
  const bool ran = on_audio_thread([&] {
    os_workgroup_join_token_s token{};
    for (int i = 0; i < n; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      for (const char* when : {", just awake", ", again at once"}) {
        const std::uint64_t t0 = mach_absolute_time();
        worked = OsIntervalTraits::join(g, token) == 0 && worked;
        const std::uint64_t t1 = mach_absolute_time();
        if (!worked) return;
        worked = OsIntervalTraits::start(g, t0, t0 + ticks(kPeriodS)) == 0 && worked;
        const std::uint64_t t2 = mach_absolute_time();
        worked = OsIntervalTraits::finish(g) == 0 && worked;
        const std::uint64_t t3 = mach_absolute_time();
        OsIntervalTraits::leave(g, token);
        const std::uint64_t t4 = mach_absolute_time();
        report.add(std::string("a join") + when, us(t1 - t0));
        report.add(std::string("a start") + when, us(t2 - t1));
        report.add(std::string("a finish") + when, us(t3 - t2));
        report.add(std::string("a leave") + when, us(t4 - t3));
      }
    }
  });
  OsIntervalTraits::release(g);
  return ran && worked;
}

/// What the workers are in (the file comment's table).
enum class Arm { none, own, host };
constexpr std::array<const char*, 3> kArms{"none", "private", "host"};

/// `blocks` paced blocks with `workers` workers in `arm`: false if the pool or the system refused.
bool paced(Arm arm, int workers, int blocks, Report& report) {
  const std::string c = ", W = " + std::to_string(workers) + ", " + kArms[static_cast<std::size_t>(arm)];
  CallTimes times;
  times.start.reserve(static_cast<std::size_t>(blocks));
  times.finish.reserve(static_cast<std::size_t>(blocks));
  TimedIntervalTraits timed;
  timed.times = &times;
  Groups groups(OsGroupTraits{}, timed);  // before the pool: it outlives the workers
  RtPool pool(workers + 1);
  if (arm != Arm::none &&
      (groups.prepare("bdsm bench: the workers") != Status::ok || pool.set_groups(&groups) != Status::ok)) {
    return false;
  }
  const os_workgroup_interval_t host = OsIntervalTraits::create("bdsm bench: the host");
  if (host == nullptr) return false;
  if (arm == Arm::host) groups.push(host);
  bdsm::pools::WorkerSetup setup;
  setup.cls = bdsm::pools::ThreadClass::realtime;
  setup.period_s = kPeriodS;
  const auto t = static_cast<std::uint32_t>(ticks(kPeriodS));
  bdsm::pools::CallerClass caller;
  caller.cls = bdsm::pools::ThreadClass::realtime;
  caller.constraint = {t, t / 2, t};
  bool ok = pool.start(setup, workers) == Status::ok && pool.apply_caller_class(caller) == Status::ok;
  bdsmtest::RunGuard guard("bdsm_workgroup_bench", blocks * kPeriodS);
  ok = ok && on_audio_thread([&] {
         os_workgroup_join_token_s token{};
         if (OsIntervalTraits::join(host, token) != 0) return;
         const bdsm::rt::Job nop{[](const bdsm::rt::JobCall&) noexcept BDSM_NONBLOCKING {}, nullptr};
         std::uint64_t due = mach_absolute_time() + ticks(kPeriodS);
         for (int b = 0; b < blocks; ++b, due += ticks(kPeriodS)) {
           // Asleep until the block is due, and for a moment before a late one too (run_guard.hpp).
           due = std::max(due, mach_absolute_time() + ticks(200e-6));
           mach_wait_until(due);
           const std::uint64_t entry = mach_absolute_time();
           const bool cycle = OsIntervalTraits::start(host, entry, entry + ticks(kPeriodS)) == 0;
           if (groups.wants_stamps()) pool.set_block_timing(BlockTiming{entry, entry + ticks(kPeriodS)});
           const std::uint64_t t0 = mach_absolute_time();
           (void)pool.begin_block(static_cast<std::uint64_t>(b), workers + 1);
           const std::uint64_t t1 = mach_absolute_time();
           (void)pool.run(nop, workers + 1);
           while (mach_absolute_time() - entry < ticks(300e-6))
             bdsm::rt::cpu_relax();  // the block's own work
           pool.end_block();
           if (cycle) (void)OsIntervalTraits::finish(host);
           guard.block(1e-6 * us(mach_absolute_time() - due) - kPeriodS);
           const bdsm::pools::BlockStats& s = pool.last_block();
           report.add("begin_block" + c, us(t1 - t0));
           if (s.joined == workers)
             report.add("the last worker's join, from the block's start" + c, 1e6 * s.last_join_s);
         }
         OsIntervalTraits::leave(host, token);
       });
  pool.stop();
  for (const std::uint64_t d : times.start) report.add("the driver's start, in place" + c, us(d));
  for (const std::uint64_t d : times.finish) report.add("the driver's finish, in place" + c, us(d));
  if (groups.release() != Status::ok) ok = false;
  OsIntervalTraits::release(host);
  return ok;
}

/// A positive integer from `text`, or 0.
int positive(const char* text) {
  const int v = text != nullptr ? std::atoi(text) : 0;
  return v > 0 && v <= 1'000'000 ? v : 0;
}

}  // namespace

int main(int argc, char** argv) {
  int rounds = 7, calls = 200, blocks = 200;
  std::vector<int> workers{1, 3};
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--smoke") == 0) {
      rounds = 1;
      calls = 3;
      blocks = 5;
      workers = {1};
      continue;
    }
    int* const n = std::strcmp(argv[i], "--rounds") == 0   ? &rounds
                   : std::strcmp(argv[i], "--calls") == 0  ? &calls
                   : std::strcmp(argv[i], "--blocks") == 0 ? &blocks
                                                           : nullptr;
    if (n == nullptr || i + 1 == argc || (*n = positive(argv[++i])) == 0) {
      std::fprintf(stderr, "usage: bdsm_workgroup_bench [--smoke] [--rounds N] [--calls N] [--blocks N]\n");
      return 1;
    }
  }
  bdsmtest::one_program_at_a_time("bdsm_workgroup_bench");
  std::printf(
      "bdsm_workgroup_bench: the workers' workgroup calls, report-only (the P6 plan, P6.3); %d rounds "
      "of %d calls and %d blocks per configuration\n",
      rounds, calls, blocks);
  Report report;
  for (int r = 0; r < rounds; ++r) {
    double load[1] = {-1.0};
    if (getloadavg(load, 1) != 1) load[0] = -1.0;
    if (!calls_alone(calls, report)) {
      std::fprintf(stderr, "bdsm_workgroup_bench: no interval, or a call refused\n");
      return 2;
    }
    for (const int w : workers) {
      if (!bdsmtest::realtime_threads_fit(w + 1)) continue;
      for (const Arm arm : {Arm::none, Arm::own, Arm::host}) {
        if (paced(arm, w, blocks, report)) continue;
        std::fprintf(stderr, "bdsm_workgroup_bench: the pool or the system refused\n");
        return 2;
      }
    }
    std::printf("round %d of %d done (1-minute load at its start %.2f)\n", r + 1, rounds, load[0]);
    std::fflush(stdout);
  }
  report.print();
  return 0;
}
