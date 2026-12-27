// -- Bench / bdsm_pools_live: the real-time pool under a live host, over minutes and hours ------------------
// OBJECT:    bdsm_pools_live, the program behind the pools' numbers of record on macOS (the P6 plan's P6.7;
//            ADR-0003 7.5), report-only. Its four measurements, each on a live host's thread (live_host.hpp):
//              wake       what a block pays for its workers: begin_block's wake, the time until the first and
//                         the last worker are in, the block's length, every participant's processor time,
//                         and the cores they ran on; by block length, workers and workgroup
//              stall      the stall detector's firings and the adaptive cap's steps while nothing is wrong,
//                         with other programs' work beside, and the waits and arrivals they judge by
//              priority   the workers' current priority under long spinning, block after paced block and back
//                         to back: does the system ever take the real-time class from them?
//              cooldown   the first loud block after a silence of light ones, with and without one empty
//                         block in every 80 ms, which keeps the private interval warm; and what the light
//                         ones cost; for Load, for twice as much of it and for StubPiano's keys
// INVARIANT: it judges nothing: it exits 0 after its rounds, 1 for a bad argument, 2 if the system or a pool
//            refuses; every configuration of a round runs once, in the same order; every line of the report
//            carries its rounds' range and the 1-minute load as each began; what is measured is in the CSV
//            file as soon as its configuration is done.
// ENFORCED:  test: ctest's bdsm_pools_live_smoke ("--smoke": a moment of each measurement); review: the
//            numbers.
// SEE:       live_host.hpp (the host, the load, the workgroups); scripts/measure_pools.sh (the night's runs,
//            their lengths and order); tests/cpp/pool_bench.cpp (the cost of TimedSpin's waits and of the
//            rest rule, which the same night takes); docs/PROGRESS.md (the numbers).
//
// How to read a number. Load on a shared machine drifts, so a configuration is measured in several rounds
// that take turns, each on a pool of its own, since a pool keeps the cores it got. The report gives, per
// quantity, the median over the rounds of each round's own value, with their least and largest: a range under
// 5% of the median meets ADR-0003 7.5's gate. Each round's value is a median or a high percentile of all its
// blocks, but for the cool-down, whose silences end in one block each. "Workers on E cores" is the share of
// the workers' blocks that began on an efficiency core; "workers in their place" is how many were in the
// workgroup that the configuration names, by their own word: any number but all of them spoils the line.
// "Workers in another cluster" is the share of their blocks that began in another cluster of cores than the
// caller's (live_host.hpp): chance, and what the highest percentiles depend on.
// "The caller's core" is its speed as the block began, against the fastest that one core alone reached before
// the measurement: about 86% is as fast as four busy cores go (M2 Pro), and about 50% a quiet machine's slow
// clock (live_host.hpp), so blocks at different speeds cannot be compared by their time.
//
// The stall detector lets a block run on one thread for a while after the audio thread waited too long for a
// worker (participation.hpp). A firing without a fault costs a pianist's chord its threads, so how often it
// happens on a healthy machine is a rate worth hours: an hour without one puts it below about 3 an hour
// (95%). Here every block is judged: the count is not lowered, and the detector starts afresh after a firing,
// where in a plug-in it would look at nothing for 64 blocks and more. It judges the waits for a job's other
// participants only, all that this load has: the piano's sample by sample waits need a night of their own.
//
// The priority. macOS takes the real-time class from a thread that computes for about a second without ever
// blocking, silently: the thread keeps its time constraint and loses its priority, 97. The pool's workers
// spin between jobs, which looks like computing; its rest rule makes each block now and then. So a thread of
// ours asks the system for each worker's current priority a hundred times a second, for minutes. (No worker
// here spins for as long as the 50 ms after which one sleeps by itself: blocks end sooner.)
//
// Not here: the job code's own cost (bench_job.cpp); claiming strategies (P6.7's other program); Linux, which
// has neither workgroups nor time constraints (pool_bench.cpp runs there).

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdlib.h>  // getloadavg
#include <string>
#include <thread>
#include <vector>

#include "bdsm/pools/participation.hpp"

#include "live_host.hpp"
#include "report.hpp"

namespace {

using bdsmbench::Ask;
using bdsmbench::Block;
using bdsmbench::blocks_in;
using bdsmbench::fits;
using bdsmbench::Hogs;
using bdsmbench::kRateHz;
using bdsmbench::LiveHost;
using bdsmbench::Load;
using bdsmbench::numbers;
using bdsmbench::Report;
using bdsmbench::Samples;
using bdsmbench::Setup;
using bdsmbench::StubKeys;
using bdsmbench::Where;

/// The command line.
struct Options {
  std::string what;                                      ///< the measurement
  int rounds = 3;                                        ///< interleaved rounds
  double seconds = 5.0;                                  ///< per configuration and round
  std::vector<int> blocks{32, 64, 128, 256, 512, 1024};  ///< block lengths, samples
  std::vector<int> workers{1, 3, 5};                     ///< worker counts (fits())
  std::vector<int> hogs{0};                              ///< busy threads beside (stall)
  std::string works = "load,heavy,keys";                 ///< what the blocks compute (cooldown)
  const char* csv = nullptr;                             ///< every round's values to this file; null: none
  bool moment = false;                                   ///< ctest's: the shortest silences only
};

/// A configuration's name in the tables.
std::string name_of(const Setup& s) {
  return std::to_string(s.samples) + " samples, " + std::to_string(s.workers) + " w, " +
         bdsmbench::name_of(s.where) + (s.paced ? "" : ", back to back");
}

// ===========================================================================================================
// wake
// ===========================================================================================================

/// How long a configuration plays before it counts [s].
constexpr double kSettleS = 0.25;

/// `part` in percent of `of`; 0 of nothing.
double percent(std::uint64_t part, double of) {
  return of == 0.0 ? 0.0 : 100.0 * static_cast<double>(part) / of;
}

/// Where the workers' blocks began: two lines of the report for configuration `c`.
void add_places(const std::string& c, const bdsmbench::Placement::Counts& at, Report& report) {
  report.add(c, "workers on E cores [%]", percent(at.efficiency, static_cast<double>(at.blocks)));
  report.add(c, "workers in another cluster [%]", percent(at.apart, static_cast<double>(at.blocks)));
}

/// One configuration for `seconds`: its values into the report. False if the system or the pool refused, or
/// the file did.
bool wake(const Setup& s, double seconds, double per_us, Report& report) {
  report.begin();
  LiveHost<Load> host(s, per_us);
  const int p = s.workers + 1;
  const auto all = [p](std::uint64_t) { return Ask{p}; };
  const std::uint64_t n = blocks_in(seconds, s.samples);
  Samples begin(n);
  Samples first(n);
  Samples last(n);
  Samples whole(n);
  Samples speed(n);
  std::uint64_t absent = 0;
  std::uint64_t late_start = 0;
  std::uint64_t wakes = 0;
  const auto on_block = [&](std::uint64_t, const Block& b) {
    begin.add(b.begin_us);
    whole.add(b.whole_us);
    speed.add(100.0 * b.speed);
    absent += static_cast<std::uint64_t>(b.stats.absent);
    wakes += static_cast<std::uint64_t>(b.wakes);
    late_start += b.on_time ? 0U : 1U;
    if (b.stats.joined == 0) return;
    double least = 1.0;
    for (int w = 1; w <= s.workers; ++w) {
      const double at = b.stats.join_s[static_cast<std::size_t>(w)];
      if (at >= 0.0) least = std::min(least, at);
    }
    first.add(1e6 * least);
    last.add(1e6 * b.stats.last_join_s);
  };
  if (!host.run(n, all, on_block, kSettleS)) return false;
  for (Samples* x : {&begin, &first, &last, &whole, &speed}) x->sort();
  const bdsmbench::Span& used = host.span();
  const bdsmbench::Placement::Counts at = host.placement().counts();
  const std::string c = name_of(s);
  const auto each = static_cast<double>(n) * static_cast<double>(s.workers);
  report.add(c, "begin_block, median [us]", begin.at(0.5));
  report.add(c, "begin_block, p99 [us]", begin.at(0.99));
  report.add(c, "begin_block, largest [us]", begin.at(1.0));
  report.add(c, "first worker in, median [us]", first.at(0.5));
  report.add(c, "last worker in, median [us]", last.at(0.5));
  report.add(c, "last worker in, p99 [us]", last.at(0.99));
  report.add(c, "last worker in, largest [us]", last.at(1.0));
  report.add(c, "the block, median [us]", whole.at(0.5));
  report.add(c, "the block, p99 [us]", whole.at(0.99));
  report.add(c, "the caller's core, median [% of full speed]", speed.at(0.5));
  report.add(c, "the caller's core, p1 [% of full speed]", speed.at(0.01));
  report.add(c, "processor time [cores]", (used.host_cpu_s + used.workers_cpu_s) / used.seconds);
  add_places(c, at, report);
  report.add(c, "workers absent [%]", percent(absent, each));
  report.add(c, "a worker's way out [us]",
             at.blocks == 0 ? 0.0 : bdsmbench::us(at.out_ticks) / static_cast<double>(at.blocks));
  report.add(c, "wakes per block", static_cast<double>(wakes) / static_cast<double>(n));
  report.add(c, "blocks begun late [%]", percent(late_start, static_cast<double>(n)));
  report.add(c, "workers in their place", host.in_place());
  return report.save();
}

/// Every configuration in turn, `rounds` times.
bool run_wake(const Options& o, double per_us, Report& report) {
  for (int r = 0; r < o.rounds; ++r) {
    report.begin_round();
    for (const int samples : o.blocks) {
      for (const int workers : o.workers) {
        if (!fits(workers)) continue;
        for (const Where where : {Where::host, Where::own, Where::none}) {
          if (!wake(Setup{samples, workers, where, true}, o.seconds, per_us, report)) return false;
        }
      }
    }
    std::printf("wake: round %d of %d done, load %.2f\n", r + 1, o.rounds, bdsmbench::load_now());
    std::fflush(stdout);
  }
  return true;
}

// ===========================================================================================================
// stall
// ===========================================================================================================

/// The rules' answers on a healthy pool for `seconds`, `hogs` busy threads beside, a line a minute: its
/// values into the report. False as wake() says.
bool stall(const Setup& s, int hogs, double seconds, double per_us, Report& report) {
  report.begin();
  const Hogs busy(hogs);
  LiveHost<Load> host(s, per_us);
  const int p = s.workers + 1;
  const auto all = [p](std::uint64_t) { return Ask{p}; };
  const std::uint64_t n = blocks_in(seconds, s.samples);
  const double period_s = host.period_s();
  bdsm::pools::StallDetector detector;
  bdsm::pools::AdaptiveCap adaptive;
  Samples beyond(n);
  Samples waits(n);
  Samples last(n);
  std::uint64_t firings = 0;
  std::uint64_t bad = 0;
  std::uint64_t absent = 0;
  std::vector<double> fired;  // when, in seconds, the first of them: room beforehand, for the host's thread
  fired.reserve(1000);
  std::atomic<std::uint64_t> done{0};
  const std::string c = name_of(s) + ", " + std::to_string(hogs) + " hogs";
  auto next_line = std::chrono::steady_clock::now() + std::chrono::minutes(1);
  const bool ok = host.run(
      n, all,
      [&](std::uint64_t b, const Block& x) {
        if (detector.after_block(x.stats, period_s)) {
          ++firings;
          detector = bdsm::pools::StallDetector{};  // no hold: the next block is judged too
          if (fired.size() < fired.capacity()) fired.push_back(static_cast<double>(b) * period_s);
        }
        if (adaptive.bad(x.stats, period_s)) ++bad;
        (void)adaptive.after_block(x.stats, period_s);
        beyond.add(1e6 * std::max(x.stats.p0.sample_longest_s, x.stats.p0.job_excess_s));
        waits.add(1e6 * x.stats.p0.total_s);
        if (x.stats.joined > 0) last.add(1e6 * x.stats.last_join_s);
        absent += static_cast<std::uint64_t>(x.stats.absent);
        done.store(b + 1, std::memory_order_relaxed);
      },
      kSettleS,
      [&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (std::chrono::steady_clock::now() < next_line) return;
        next_line += std::chrono::minutes(1);
        std::printf("  %s: %.0f s, load %.2f\n", c.c_str(),
                    static_cast<double>(done.load(std::memory_order_relaxed)) * period_s,
                    bdsmbench::load_now());
        std::fflush(stdout);
      });
  if (!ok) return false;
  for (Samples* x : {&beyond, &waits, &last}) x->sort();
  const double hours = static_cast<double>(n) * period_s / 3600.0;
  report.add(c, "stall firings", static_cast<double>(firings));
  report.add(c, "stall firings per hour", static_cast<double>(firings) / hours);
  report.add(c, "adaptive cap, steps down", static_cast<double>(adaptive.lowered()));
  report.add(c, "bad blocks (late or absent) [%]", percent(bad, static_cast<double>(n)));
  report.add(c, "workers absent [%]", percent(absent, static_cast<double>(n) * s.workers));
  add_places(c, host.placement().counts(), report);
  report.add(c, "stall threshold [us]", 1e6 * detector.threshold_s(period_s));
  report.add(c, "late threshold [us]", 1e6 * adaptive.late_s(period_s));
  for (const auto& [q, name] : {std::pair{0.5, "median"}, std::pair{0.99, "p99"}, std::pair{0.999, "p99.9"},
                                std::pair{0.9999, "p99.99"}, std::pair{1.0, "largest"}}) {
    const std::string of = std::string(", ") + name + " [us]";
    report.add(c, "a block's longest wait beyond the caller's own work" + of, beyond.at(q));
    report.add(c, "the caller's waits in a block" + of, waits.at(q));
    report.add(c, "last worker in" + of, last.at(q));
  }
  report.add(c, "workers in their place", host.in_place());
  std::printf("stall: %s: %.2f h, %llu firings", c.c_str(), hours, static_cast<unsigned long long>(firings));
  for (const double t : fired) std::printf(" %.0fs", t);
  std::printf("\n");
  std::fflush(stdout);
  return report.save();
}

/// Every number of busy threads, block length and worker count in turn, `rounds` times.
bool run_stall(const Options& o, double per_us, Report& report) {
  for (int r = 0; r < o.rounds; ++r) {
    report.begin_round();
    for (const int hogs : o.hogs) {
      for (const int samples : o.blocks) {
        for (const int workers : o.workers) {
          if (!fits(workers)) continue;
          if (!stall(Setup{samples, workers, Where::own, true}, hogs, o.seconds, per_us, report))
            return false;
        }
      }
    }
  }
  return true;
}

// ===========================================================================================================
// priority
// ===========================================================================================================

/// XNU's real-time band starts at this priority.
constexpr int kRealTime = 97;

/// The workers' current priority for `seconds`, block after paced block or back to back: its values into the
/// report. False as wake() says.
bool priority(const Setup& s, double seconds, double per_us, Report& report) {
  report.begin();
  LiveHost<Load> host(s, per_us);
  const int p = s.workers + 1;
  const auto all = [p](std::uint64_t) { return Ask{p}; };
  // Back to back, blocks end sooner than their period: as many as last the time asked for.
  std::uint64_t n = blocks_in(seconds, s.samples);
  if (!s.paced) {
    const std::uint64_t t0 = mach_absolute_time();
    const std::uint64_t probe = blocks_in(0.25, s.samples);
    if (!host.run(probe, all, [](std::uint64_t, const Block&) {})) return false;
    const double each = 1e-6 * bdsmbench::us(mach_absolute_time() - t0) / static_cast<double>(probe);
    n = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(seconds / each));
  }
  std::uint64_t asked = 0;
  std::uint64_t low = 0;
  int least = 127;
  std::uint64_t rested = 0;
  const bool ok = host.run(
      n, all, [&](std::uint64_t, const Block& b) { rested += static_cast<std::uint64_t>(b.stats.rested); },
      0.0,
      [&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        for (int w = 1; w <= s.workers; ++w) {
          const int now = bdsm::pools::current_priority(host.pool().handle(w));
          if (now < 0) continue;
          ++asked;
          low += now < kRealTime ? 1U : 0U;
          least = std::min(least, now);
        }
      });
  if (!ok) return false;
  const std::string c = name_of(s);
  std::uint64_t rests = 0;
  for (int w = 1; w <= s.workers; ++w) rests += host.pool().worker_counts(w).rests;
  report.add(c, "priority, least", least);
  report.add(c, "priority below real time [% of the samples]", percent(low, static_cast<double>(asked)));
  report.add(c, "samples of it", static_cast<double>(asked));
  report.add(c, "blocks sat out to rest [%]", percent(rested, static_cast<double>(n) * s.workers));
  report.add(c, "rests per second and worker", static_cast<double>(rests) / (seconds * s.workers));
  report.add(c, "workers in their place", host.in_place());
  std::printf("priority: %s: least %d, %llu of %llu samples below %d, load %.2f\n", c.c_str(), least,
              static_cast<unsigned long long>(low), static_cast<unsigned long long>(asked), kRealTime,
              bdsmbench::load_now());
  std::fflush(stdout);
  return report.save();
}

/// Every block length and worker count in turn, half of the time paced and half back to back, `rounds` times.
bool run_priority(const Options& o, double per_us, Report& report) {
  for (int r = 0; r < o.rounds; ++r) {
    report.begin_round();
    for (const int samples : o.blocks) {
      for (const int workers : o.workers) {
        if (!fits(workers)) continue;
        for (const bool paced : {true, false}) {
          if (!priority(Setup{samples, workers, Where::own, paced}, 0.5 * o.seconds, per_us, report))
            return false;
        }
      }
    }
  }
  return true;
}

// ===========================================================================================================
// cooldown
// ===========================================================================================================

/// The silences tried [s].
constexpr std::array<double, 7> kSilences{0.03, 0.09, 0.15, 0.3, 1.0, 3.0, 8.0};
/// The period that keeps an interval warm: under the 100 ms after which macOS lets it cool.
constexpr double kWarmEveryS = 0.08;

/// Loud blocks, then a silence of light ones, then a loud one, for every silence, with the workers in the
/// private interval; with `warm`, an empty block for worker 1 in every 80 ms of the silence, the last of them
/// 80 ms before the loud one. Then light blocks alone, ten seconds of them: what they cost. `moment`: three
/// silences, and a tenth of the light ones. `what`: the work's name in the report; `more`: what its prepare()
/// takes besides. False as wake() says.
template <class Work, class... More>
bool cooldown(const char* what, const Setup& s, bool warm, bool moment, Report& report, const More&... more) {
  report.begin();
  LiveHost<Work> host(s, more...);
  const int p = s.workers + 1;
  const std::uint64_t every = warm ? blocks_in(kWarmEveryS, s.samples) : 0;
  constexpr std::uint64_t kLoud = 60;
  for (const double silence : kSilences) {
    if (moment && silence > 0.2) break;
    const std::uint64_t quiet = blocks_in(silence, s.samples);
    const std::uint64_t n = kLoud + quiet + 1;
    const auto ask = [&](std::uint64_t b) {
      if (b < kLoud || b == n - 1) return Ask{p, true, false};
      return Ask{1, false, every > 0 && (n - 1 - b) % every == 0};
    };
    Samples steady(kLoud);
    Samples speed(kLoud);
    double first_us = 0.0;
    double first_speed = 0.0;
    double arrived_us = -1.0;
    std::uint64_t slow =
        0;  // the workers' blocks that began on an efficiency core, before the last and in it
    int opened = 0;
    int joined = 0;
    if (!host.run(n, ask, [&](std::uint64_t b, const Block& x) {
          if (b >= kLoud / 2 && b < kLoud) {
            steady.add(x.whole_us);
            speed.add(100.0 * x.speed);
          }
          if (b >= kLoud && b < n - 1 && ask(b).warm) {
            ++opened;
            joined += x.joined_empty ? 1 : 0;
          }
          if (b + 2 == n) slow = host.placement().counts().efficiency;
          if (b == n - 1) {
            first_us = x.whole_us;
            first_speed = 100.0 * x.speed;
            arrived_us = 1e6 * x.stats.last_join_s;
            slow = host.placement().counts().efficiency - slow;
          }
        })) {
      return false;
    }
    steady.sort();
    speed.sort();
    char at[40];
    std::snprintf(at, sizeof at, "%s, %5.2f s, %s", what, silence, warm ? "kept warm" : "left to cool");
    report.add(at, "the first loud block [us]", first_us);
    report.add(at, "  over a steady one [us]", first_us - steady.at(0.5));
    report.add(at, "  its last worker in [us]", arrived_us);
    report.add(at, "  its workers that began on E cores", static_cast<double>(slow));
    if (first_speed > 0.0) {
      report.add(at, "  the caller's core in it [% of full speed]", first_speed);
      report.add(at, "  and in a steady one [% of full speed]", speed.at(0.5));
    }
    if (opened > 0) report.add(at, "  the empty blocks that worker 1 joined [%]", 100.0 * joined / opened);
  }
  const std::uint64_t idle = blocks_in(moment ? 1.0 : 10.0, s.samples);
  std::uint64_t wakes = 0;
  if (!host.run(
          idle, [&](std::uint64_t b) { return Ask{1, false, every > 0 && b % every == every - 1}; },
          [&](std::uint64_t, const Block& x) { wakes += static_cast<std::uint64_t>(x.wakes); })) {
    return false;
  }
  const bdsmbench::Span& used = host.span();
  const std::string c = std::string(what) + ", light blocks, " + (warm ? "kept warm" : "left to cool");
  report.add(c, "the host's thread [us per s]", 1e6 * used.host_cpu_s / used.seconds);
  report.add(c, "the workers [us per s]", 1e6 * used.workers_cpu_s / used.seconds);
  report.add(c, "wakes per second", static_cast<double>(wakes) / used.seconds);
  report.add(c, "workers in their place", host.in_place());
  return report.save();
}

/// The work of "heavy" [cores]: a block of 128 samples then takes about 2 ms at 4 participants, as long as
/// the piano's are expected to (1.4 to 2.1 ms). Whether a cold start costs a longer block more is the
/// question.
constexpr double kHeavyCores = 2.1;

/// Both ways in turn, a different one first each round, for each of the works asked for.
bool run_cooldown(const Options& o, double per_us, Report& report) {
  const Setup s{o.blocks.front(), o.workers.front(), Where::own, true};
  const auto wanted = [&o](const char* work) {
    return ("," + o.works + ",").find(work) != std::string::npos;
  };
  for (int r = 0; r < o.rounds; ++r) {
    report.begin_round();
    for (int k = 0; k < 2; ++k) {
      const bool warm = (r + k) % 2 == 1;
      if ((wanted(",load,") && !cooldown<Load>("load", s, warm, o.moment, report, per_us)) ||
          (wanted(",heavy,") && !cooldown<Load>("heavy", s, warm, o.moment, report, per_us, kHeavyCores)) ||
          (wanted(",keys,") && !cooldown<StubKeys>("keys", s, warm, o.moment, report))) {
        return false;
      }
    }
    std::printf("cooldown: round %d of %d done, load %.2f\n", r + 1, o.rounds, bdsmbench::load_now());
    std::fflush(stdout);
  }
  return true;
}

// ===========================================================================================================
// The command line
// ===========================================================================================================

/// The usage line.
int usage() {
  std::fprintf(
      stderr,
      "usage: bdsm_pools_live wake|stall|priority|cooldown [--rounds N] [--seconds S] [--blocks N,N,...]\n"
      "                [--workers W,W,...] [--hogs N,N,...] [--works load,heavy,keys] [--csv FILE]\n"
      "       bdsm_pools_live --smoke\n");
  return 1;
}

/// The options from the command line; false for a bad argument.
bool parse(int argc, char** argv, Options& o) {
  if (argc < 2) return false;
  o.what = argv[1];
  const bool stall = o.what == "stall";
  if (stall || o.what == "cooldown") {
    o.blocks = {128};
    o.workers = {3};
  }
  if (o.what == "cooldown") o.rounds = 10;
  for (int i = 2; i + 1 < argc; i += 2) {
    const std::string key = argv[i];
    const char* const value = argv[i + 1];
    if (key == "--rounds") {
      o.rounds = std::atoi(value);
    } else if (key == "--seconds") {
      o.seconds = std::atof(value);
    } else if (key == "--blocks") {
      o.blocks = numbers(value);
    } else if (key == "--workers") {
      o.workers = numbers(value);
    } else if (key == "--hogs") {
      o.hogs = numbers(value);
    } else if (key == "--works") {
      o.works = value;
    } else if (key == "--csv") {
      o.csv = value;
    } else {
      return false;
    }
  }
  const auto within = [](const std::vector<int>& v, int lo, int hi) {
    return !v.empty() && std::all_of(v.begin(), v.end(), [lo, hi](int x) { return x >= lo && x <= hi; });
  };
  return argc % 2 == 0 && o.rounds >= 1 && o.rounds <= 1000 && o.seconds > 0.0 && o.seconds <= 86400.0 &&
         within(o.blocks, 1, 8192) && within(o.workers, 1, 15) && within(o.hogs, 0, 256);
}

/// The measurement `o` names. 0, or 2 if something was refused; what there is until then is reported.
int run(const Options& o, double per_us) {
  Report report(o.csv);
  const bool ok = o.what == "wake"       ? run_wake(o, per_us, report)
                  : o.what == "stall"    ? run_stall(o, per_us, report)
                  : o.what == "priority" ? run_priority(o, per_us, report)
                                         : run_cooldown(o, per_us, report);
  report.print();
  std::fflush(stdout);
  if (ok) return 0;
  std::fprintf(stderr, "bdsm_pools_live %s: ended early: the pool, the system or the file refused\n",
               o.what.c_str());
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  bdsmtest::one_program_at_a_time("bdsm_pools_live");
  const double per_us = Load::calibrate();
  if (!std::isfinite(per_us)) {
    std::fprintf(stderr, "bdsm_pools_live: the work could not be timed\n");
    return 2;
  }
  std::printf(
      "bdsm_pools_live: report-only; %.0f multiply-adds per us on a performance core; efficiency cores "
      "0-%d\n",
      per_us, bdsmbench::efficiency_cores() - 1);
  if (argc == 2 && std::strcmp(argv[1], "--smoke") == 0) {
    for (const char* what : {"wake", "stall", "priority", "cooldown"}) {
      Options o;
      o.what = what;
      o.rounds = 1;
      o.seconds = 0.2;
      o.blocks = {128};
      o.workers = {1};
      o.hogs = {1};
      o.moment = true;
      if (const int status = run(o, per_us); status != 0) return status;
    }
    return 0;
  }
  Options o;
  if (!parse(argc, argv, o)) return usage();
  if (o.what != "wake" && o.what != "stall" && o.what != "priority" && o.what != "cooldown") return usage();
  return run(o, per_us);
}
