#pragma once
// -- Bench / bdsm_threads: a plan's cost estimates against its units' measured times ------------------------
// OBJECT:    UnitClock, a wait policy that times every phase unit one participant runs; and unit_costs(),
//            which steps a cluster scene under it and sets each unit's mean time against the plan's estimate:
//            how well a table's estimates order its units, and how much longer its phase takes at P
//            participants for being shared out by them than by the measured times.
// INVARIANT: one participant only (UnitTimes has no owner but it); the units run in the job path's own order
//            with its own claims, so a unit is timed as a job of one runs it: warm, on one core; the
//            counter's two reads are inside the time of no unit but their own.
// ENFORCED:  static: UnitClock is an rt::WaitPolicy; test: ctest's bdsm_threads_smoke; review: report only.
// SEE:       bdsm/junctions/job_plan.hpp (ClusterPlan: the tables, cost() and lpt(), the rule repeated here);
//            bdsm/rt/sync.hpp (the switch points); ADR-0003 4.2 and 5.4 (rows, LPT, preferred owners);
//            main.cpp ("costs").
//
// What the estimates are for. The plan gives each participant preferred units, longest first to the least
// loaded (LPT), on estimates that count modes: a string's modes plus 16, a range's modes times its ports, a
// boundary's advance 1. Claiming repairs a poor share-out (a participant done with its own units takes
// others'), at the price of cache lines that move; so what an estimate must get right is the order of the
// units and the ratios within one table, not microseconds.
//
// What is reported, per phase of the plan:
//
//   fit      the correlation of the estimates with the mean times over the phase's units (1: a line)
//   worst    the unit farthest from the least-squares line, as a share of the phase's mean unit
//   at P     the phase's length if each participant ran exactly its preferred units: with the shares made of
//            the estimates, and of the measured times; the second is the best LPT could do
//
// The lengths are sums of times measured on one core: no waiting, no coherence, no claim is in them. They
// say what the estimates cost, not how long a phase takes on P cores (the scaling runs do).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "bdsm_threads/loads.hpp"
#include "bdsm_threads/machine.hpp"

namespace bdsmbench {

/// A phase kind's name in the plan's overview (job_plan.hpp's JobPhase).
[[nodiscard]] constexpr const char* phase_name(bdsm::JobPhase k) noexcept {
  constexpr const char* names[bdsm::kJobPhases] = {
      "free",        "apply",     "advance",      "free_ports", "apply_modes",  "apply_ports",
      "group_begin", "group_run", "group_commit", "free_folds", "apply_strings"};
  return names[static_cast<int>(k)];
}

/// Every phase unit's time so far, by phase kind and unit. Written by one participant.
struct UnitTimes {
  /// One unit of one phase kind.
  struct Entry {
    std::uint64_t ticks = 0;  ///< its time, over every run of it
    std::uint32_t runs = 0;   ///< how often it ran
  };
  std::array<std::vector<Entry>, bdsm::kJobPhases> of;  ///< per JobPhase, per unit of its table

  /// Room for plan p's units, every count at 0.
  explicit UnitTimes(const bdsm::ClusterPlan& p) {
    for (int k = 0; k < bdsm::kJobPhases; ++k)
      of[static_cast<std::size_t>(k)].resize(
          static_cast<std::size_t>(p.table_units(bdsm::job_table(static_cast<bdsm::JobPhase>(k)))));
  }
  /// The mean time of unit u of phase k, in microseconds (0 where it never ran).
  [[nodiscard]] double mean_us(int k, int u) const noexcept {
    const Entry& e = of[static_cast<std::size_t>(k)][static_cast<std::size_t>(u)];
    return e.runs > 0 ? stopwatch().us(0, e.ticks) / e.runs : 0.0;
  }
};

/// SpinWait with every phase unit timed into *into: for one participant (the file comment). Constructed per
/// participant and job, as every wait policy; the destination is therefore the process's.
class UnitClock {
 public:
  static constexpr bool kSerial = false;    ///< the threaded protocol, at one participant
  static constexpr bool kRealtime = true;   ///< SpinWait's
  static inline UnitTimes* into = nullptr;  ///< set before the binding's first job, null after its last
  static inline Stopwatch watch;  ///< made as the tool starts: a job's participant may not wait for it

  explicit UnitClock(void* wait_ctx) noexcept : spin_(wait_ctx) {}
  /// Always claim.
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& /*at*/) noexcept
      BDSM_NONBLOCKING {
    return bdsm::rt::ClaimAdvice::claim;
  }
  /// The counter at a phase unit's start and end (a ticket, and a sample: a driver has none).
  void unit_boundary(const bdsm::rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (at.ticket == 0 || at.sample < 0) return;
    if (at.what == bdsm::rt::Switch::unit_begin) {
      begin_ = watch.now();
      return;
    }
    const std::uint64_t end = watch.now();
    UnitTimes::Entry& e = into->of[bdsm::rt::ticket_kind(at.ticket)][static_cast<std::size_t>(at.unit)];
    e.ticks += end - begin_;
    ++e.runs;
  }
  /// SpinWait's three.
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& at, Done&& done, bdsm::rt::Progress& progress) noexcept {
    spin_.wait_for(at, done, progress);
  }
  void signal(bdsm::rt::Progress& progress) noexcept BDSM_NONBLOCKING { spin_.signal(progress); }
  void relax() noexcept BDSM_NONBLOCKING { spin_.relax(); }

 private:
  bdsm::rt::SpinWait spin_;
  std::uint64_t begin_ = 0;  ///< the running unit's start
};
static_assert(bdsm::rt::WaitPolicy<UnitClock>);

/// The longest participant's share of `times` when LPT shares the units out over P participants by `costs`
/// (ClusterPlan::lpt's rule: longest first, each to the least loaded so far, ties to the lower index).
[[nodiscard]] inline double shared_length(std::span<const double> costs, std::span<const double> times,
                                          int P) {
  std::vector<std::size_t> order(costs.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(),
                   [&costs](std::size_t a, std::size_t b) { return costs[a] > costs[b]; });
  std::vector<double> load(static_cast<std::size_t>(P), 0.0), length(static_cast<std::size_t>(P), 0.0);
  for (const std::size_t u : order) {
    const auto p = static_cast<std::size_t>(std::min_element(load.begin(), load.end()) - load.begin());
    load[p] += costs[u];
    length[p] += times[u];
  }
  return length.empty() ? 0.0 : *std::max_element(length.begin(), length.end());
}

/// Steps the cluster scene `name` for `jobs` jobs of 32 samples under UnitClock and prints the report above.
/// False where the scene is no cluster scene or did not build, or a job was refused.
template <class T>
[[nodiscard]] bool unit_costs(std::string_view name, int jobs, std::FILE* json) {
  // 1. The scene, stepped by one participant: some jobs to warm up, then the timed ones.
  bdsm::rt::SerialExecutor ex;  // before the scene, whose cluster quiesces it at its end
  auto scene = make_scene<T>(name);
  if (scene == nullptr || scene->stepped_cluster() == nullptr) return false;
  bdsm::Cluster<T>& c = *scene->stepped_cluster();
  load_detail::Played<T> played(std::move(scene), true);
  load_detail::AfterStep<T> hooks{&played.scene()};
  const bdsm::ClusterPlan& plan = c.job_plan();
  UnitTimes warmup(plan), times(plan);
  if (c.template bind_executor<UnitClock>(ex, &hooks) != bdsm::Status::ok) return false;
  bool ok = true;
  {
    const bdsm::DenormalGuard guard;
    for (int j = 0; j < jobs + jobs / 10 + 1 && ok; ++j) {
      UnitClock::into = j < jobs / 10 + 1 ? &warmup : &times;
      (void)played.events();
      (void)ex.begin_block(static_cast<std::uint64_t>(j) + 1, 1);
      ok = c.template run_job<false>(bdsm::kControlPeriod, 1) == bdsm::Status::ok;
      ex.end_block();
    }
  }
  c.unbind_executor();
  UnitClock::into = nullptr;
  if (!ok) return false;
  // 2. Each phase's units: the estimates against the times.
  constexpr std::array<int, 4> kCaps{2, 4, 6, 8};
  const double samples = static_cast<double>(jobs) * bdsm::kControlPeriod;
  std::printf("\n%.*s: the plan's cost estimates against the units' times, one participant\n",
              static_cast<int>(name.size()), name.data());
  std::printf("  %-14s %6s %9s %9s %6s %7s", "phase", "units", "us/sample", "us/unit", "fit", "worst");
  for (const int p : kCaps) std::printf("   P = %d: est/meas", p);
  std::printf("\n");
  std::array<double, kCaps.size()> total_est{}, total_meas{};
  double total = 0.0;
  for (int k = 0; k < bdsm::kJobPhases; ++k) {
    const bdsm::JobTable table = bdsm::job_table(static_cast<bdsm::JobPhase>(k));
    const int units = plan.table_units(table);
    std::vector<double> cost, us;
    std::uint64_t runs = 0;
    for (int u = 0; u < units; ++u) {
      cost.push_back(plan.cost(table, u));
      us.push_back(times.mean_us(k, u));
      runs += times.of[static_cast<std::size_t>(k)][static_cast<std::size_t>(u)].runs;
    }
    if (runs == 0) continue;  // a phase this scene never opens
    const double per_sample = static_cast<double>(runs) / static_cast<double>(units) / samples;  // openings
    double sum = 0.0;
    for (const double x : us) sum += x;
    // The least-squares line of the times on the estimates, their correlation, the unit farthest off it.
    const auto n = static_cast<double>(units);
    double mc = 0.0;
    for (const double x : cost) mc += x / n;
    const double mu = sum / n;
    double scc = 0.0, scu = 0.0, suu = 0.0;
    for (std::size_t i = 0; i < us.size(); ++i) {
      scc += (cost[i] - mc) * (cost[i] - mc);
      scu += (cost[i] - mc) * (us[i] - mu);
      suu += (us[i] - mu) * (us[i] - mu);
    }
    const double slope = scc > 0.0 ? scu / scc : 0.0;
    const double fit = scc > 0.0 && suu > 0.0 ? scu / std::sqrt(scc * suu) : 0.0;
    double worst = 0.0;
    for (std::size_t i = 0; i < us.size(); ++i)
      worst = std::max(worst, std::fabs(us[i] - mu - slope * (cost[i] - mc)) / mu);
    std::printf("  %-14s %6d %9.3f %9.4f %6.3f %6.0f%%", phase_name(static_cast<bdsm::JobPhase>(k)), units,
                sum * per_sample, mu, fit, 100.0 * worst);
    if (json != nullptr)
      std::fprintf(
          json,
          "{\"what\":\"costs\",\"load\":\"%.*s\",\"phase\":\"%s\",\"units\":%d,\"us_per_sample\":%.6g,"
          "\"fit\":%.6g,\"worst\":%.6g,\"shared\":{",
          static_cast<int>(name.size()), name.data(), phase_name(static_cast<bdsm::JobPhase>(k)), units,
          sum * per_sample, fit, worst);
    for (std::size_t i = 0; i < kCaps.size(); ++i) {
      const double est = shared_length(cost, us, kCaps[i]) * per_sample;
      const double meas = shared_length(us, us, kCaps[i]) * per_sample;
      total_est[i] += est;
      total_meas[i] += meas;
      std::printf("   %8.3f/%6.3f", est, meas);
      if (json != nullptr) std::fprintf(json, "%s\"%d\":[%.6g,%.6g]", i > 0 ? "," : "", kCaps[i], est, meas);
    }
    if (json != nullptr) std::fprintf(json, "}}\n");
    std::printf("\n");
    total += sum * per_sample;
  }
  std::printf("  %-14s %6s %9.3f %9s %6s %7s", "every phase", "", total, "", "", "");
  for (std::size_t i = 0; i < kCaps.size(); ++i) std::printf("   %8.3f/%6.3f", total_est[i], total_meas[i]);
  std::printf("\n");
  return true;
}

}  // namespace bdsmbench
