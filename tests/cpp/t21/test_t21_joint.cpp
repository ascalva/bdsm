// T21, Leg A, for a job of several clusters (ADR-0003 5.2's amendment of 2026-12-14 and its protocol note's
// follow-up A, the claim order; 7.3 and 7.4; the P3 plan, P3.5, "Level 0"): clusters that share nothing,
// stepped in one job of one executor, each give their own serial step's bits, every sample and at the end,
// whatever runs them.
//
// The scenes are joint.hpp's: the scene 5.2 asks for (a wired key per sample beside a string key on its own
// board stepped whole), the same with both per sample, four clusters of which two are stepped whole, the
// claim order's (a main cluster beside two claimable ones, wired keys whose FDN and mics trail them), a
// main cluster of many units beside one with sub-stepped groups and one retuned at its ticks, and two chords
// beside a wired key stepped whole. Each member is held against a serial reference of its own (driver.hpp's
// lanes), its records filled and compared on whatever thread steps it (a wired key's trailing outputs by the
// caller, after the job), and its clock is read by the caller right after run() returns.
//
// The runs. As Leg A's of one cluster (test_t21.cpp): the serial executor with SerialSync and SpinWait and an
// executor of P whose workers never come, which need no thread; then the test pool at every P of 1 ..
// PM_T21_MAX_P under the policies in turn; the floating-point mode, the segmentation, the audits, the caps
// and the preferred owners drawn from the run's seed. In a third of the runs every member stepped per sample
// has a further trailing unit (joint.hpp's EchoTrail). Coverage is asserted per case: claimed drivers and
// whole clusters ran on the caller in some jobs and on workers in others, outputs trailed, efforts were
// staged.
//
// Sizes: driver.hpp's (PM_T21_SIZE, PM_T21_SEEDS, PM_T21_MAX_P); PM_T21_SCENE names one joint scene here.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/joint.hpp"
#include "test_pool.hpp"

namespace {

using pm::t21::Audits;
using pm::t21::CandidateSpec;
using pm::t21::Echo;
using pm::t21::JointCoverage;
using pm::t21::JointReport;
using pm::t21::JointScene;
using pm::t21::Length;
using pm::t21::Policy;
using pm::t21::RunConfig;
using pm::t21::RunReport;
using pm::t21::Segmentation;

/// The build's sanitizer: the cut lengths under any, P <= 4 by default under ThreadSanitizer.
constexpr bool kTsan = pmtest::pool::kTsan;
constexpr bool kSanitized =
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif

/// The check's sizes (driver.hpp's Sizes) from the environment, read once.
const pm::t21::Sizes& sizes() {
  static const pm::t21::Sizes z = pm::t21::sizes_from_env(kSanitized, kTsan);
  return z;
}

/// The joint scenes a case runs: PM_T21_SCENE's, or every one.
std::vector<const JointScene*> scenes() {
  std::vector<const JointScene*> out;
  for (const JointScene& s : pm::t21::joint_scenes())
    if (sizes().scene.empty() || sizes().scene == s.name) out.push_back(&s);
  return out;
}

/// A run's FP mode, segmentation and audits, drawn from a number of its own (test_t21.cpp's config_of).
RunConfig config_of(std::uint64_t r, std::uint64_t seed, const char* precision) {
  RunConfig cfg;
  cfg.length = sizes().length;
  cfg.precision = precision;
  cfg.seed = seed + 100 * r;
  cfg.ftz = r % 2 == 0;
  constexpr int kBlocks[] = {0, 1, 7, 32, 128, 1024};  // 0: drawn per block (1-1024)
  cfg.segmentation = Segmentation{kBlocks[r % 6], r % 3 != 0};
  cfg.audits = r % 4 == 1 ? Audits::alternate : Audits::drawn;
  return cfg;
}

/// One joint run, printed a line per member and checked: every member's records are its reference's.
template <class T>
JointReport run(const JointScene& scene, std::uint64_t seed, const CandidateSpec& c, const RunConfig& cfg,
                JointCoverage& cov) {
  const JointReport r = pm::t21::run_joint<T>(scene, cfg.length, seed, c, cfg, &cov);
  for (const RunReport& l : r.lanes) std::printf("[t21-joint] %s\n", l.summary().c_str());
  INFO(scene.name << ": " << r.summary());
  CHECK(r.ok);
  for (const RunReport& l : r.lanes) {
    CHECK(l.samples.samples == l.samples_run);
    CHECK(l.samples.differing_words == 0);
    CHECK(l.final_differences == 0);
    CHECK(l.final_quantities > 0);
    CHECK(l.taken.total() + l.refused.total() == l.scheduled.total());
    CHECK(l.jobs > 0);
  }
  return r;
}

/// A case's line: what its runs covered.
void print(const char* what, const char* precision, int runs, const JointCoverage& c) {
  std::printf(
      "[t21-joint] %s, %s: %d runs, %lld jobs (%lld audited, %lld with echoes), %lld efforts staged, maps "
      "redrawn %lld times, caps 0x%x; claimed drivers' jobs %lld on the caller and %lld on workers, whole "
      "clusters' %lld and %lld, outputs trailing %lld; threaded runs %d (%d with a worker in a job), worker "
      "units %lld, straggler holds %lld (units after one %lld)\n",
      what, precision, runs, static_cast<long long>(c.jobs.jobs), static_cast<long long>(c.jobs.audited_jobs),
      static_cast<long long>(c.echoes), static_cast<long long>(c.jobs.staged),
      static_cast<long long>(c.jobs.maps_redrawn), c.jobs.caps, static_cast<long long>(c.drivers_on_caller),
      static_cast<long long>(c.drivers_on_workers), static_cast<long long>(c.wholes_on_caller),
      static_cast<long long>(c.wholes_on_workers), static_cast<long long>(c.deferred_lanes),
      c.jobs.threaded_runs, c.jobs.threaded_runs_with_workers, static_cast<long long>(c.jobs.worker_units),
      static_cast<long long>(c.jobs.straggles), static_cast<long long>(c.jobs.straggler_units));
}

/// "float" or "double": a report's precision.
template <class T>
const char* precision_name() {
  return std::is_same_v<T, float> ? "float" : "double";
}

/// Every joint scene through the serial executors, each policy in turn, an echo in every third run.
template <class T>
void serial_executors() {
  const pm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  JointCoverage cov;
  int runs = 0;
  std::uint64_t r = std::is_same_v<T, float> ? 1 : 0;
  for (const JointScene* s : scenes())
    for (std::uint64_t seed = 1; seed <= static_cast<std::uint64_t>(z.seeds); ++seed, ++r) {
      CandidateSpec c;
      constexpr Policy kSerial[] = {Policy::serial_sync, Policy::serial_spin, Policy::lone};
      c.policy = kSerial[r % 3];
      if (c.policy == Policy::lone && z.max_p >= 2)
        c.participants = 2 + static_cast<int>((r / 3) % static_cast<std::uint64_t>(z.max_p - 1));
      c.seed = seed * 131 + r;
      c.echo = (r / 2) % 3 == 0 ? Echo::behind : Echo::none;
      run<T>(*s, seed, c, config_of(r, seed, precision_name<T>()), cov);
      ++runs;
    }
  print("serial executors", precision_name<T>(), runs, cov);
  CHECK(runs > 0);
  CHECK(cov.drivers_on_workers + cov.wholes_on_workers == 0);
  if (z.scene.empty()) {
    CHECK(cov.drivers_on_caller > 0);
    CHECK(cov.wholes_on_caller > 0);
    CHECK(cov.deferred_lanes > 0);
    CHECK(cov.echoes > 0);
    CHECK(cov.jobs.staged > 0);
    CHECK(cov.jobs.maps_redrawn > 0);
    CHECK(cov.jobs.audited_jobs > 0);
    CHECK(cov.jobs.audited_jobs < cov.jobs.jobs);
  }
}

/// The largest P of the pool's runs (test_t21.cpp's pool_max_p).
int pool_max_p() {
  const int p = std::getenv("PM_T21_MAX_P") != nullptr ? sizes().max_p : pmtest::pool::max_p();
  return kTsan ? std::min(p, pmtest::pool::cores()) : p;
}

/// Every joint scene at every P of 1 .. pool_max_p() on the test pool, the policies in turn (under
/// ThreadSanitizer SpinWait and the hooked spin policy, by the scene and P, so that each precision meets both
/// at P = 2 already; a spinning one above the cores runs ParkWait), the
/// precision by turns too, so that each meets every P: one run per scene, P and seed at the quick length and
/// under a sanitizer, both precisions at the full one.
template <class T>
void pool_runs() {
  const pm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const int max_p = pool_max_p();
  const bool both = z.length == Length::full;
  JointCoverage cov;
  int runs = 0;
  std::uint64_t r = 0;
  int index = 0;             // the scene's
  std::int64_t elastic = 0;  // jobs the elastic runs' workers met: entered or sat out
  for (const JointScene* s : scenes()) {
    ++index;
    for (int p = 1; p <= max_p; ++p, ++r) {
      if (!both && z.scene.empty() && ((index + p) % 2 == 0) != std::is_same_v<T, double>) continue;
      const std::uint64_t seeds = both ? static_cast<std::uint64_t>(z.seeds) : 1;
      for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
        CandidateSpec c;
        c.participants = p;
        constexpr Policy kPool[] = {Policy::spin, Policy::elastic, Policy::hooked_spin, Policy::hooked_park,
                                    Policy::park};
        c.policy = kTsan ? ((index / 2 + p) % 2 == 0 ? Policy::spin : Policy::hooked_spin)
                         : kPool[(r / 2 + seed) % 5];
        if (pm::t21::spins(c.policy) && p > pmtest::pool::cores()) c.policy = Policy::park;
        if (kSanitized && c.policy == Policy::elastic) c.straggle = 0.5;  // test_t21.cpp's pool_candidate
        c.seed = seed * 977 + r;
        c.echo = (r / 2) % 3 == 1 ? Echo::behind : Echo::none;
        RunConfig cfg = config_of(r, seed, precision_name<T>());
        cfg.ftz = (r / 2) % 3 != 1;  // mostly under flush-to-zero, where the workers' copy of it matters
        const std::int64_t met = cov.jobs.worker_jobs + cov.jobs.skips;
        run<T>(*s, seed, c, cfg, cov);
        if (c.policy == Policy::elastic) elastic += cov.jobs.worker_jobs + cov.jobs.skips - met;
        ++runs;
      }
    }
  }
  print("the test pool", precision_name<T>(), runs, cov);
  CHECK(runs > 0);
  CHECK(cov.jobs.straggler_units == 0);
  if (!z.scene.empty() || max_p < 2) return;
  // Claimed drivers and whole clusters on both sides, workers at work (every P above 1).
  CHECK(cov.drivers_on_caller > 0);
  CHECK(cov.drivers_on_workers > 0);
  CHECK(cov.wholes_on_caller > 0);
  CHECK(cov.wholes_on_workers > 0);
  CHECK(cov.deferred_lanes > 0);
  CHECK(cov.echoes > 0);
  CHECK(cov.jobs.staged > 0);
  CHECK(2 * cov.jobs.threaded_runs_with_workers >= cov.jobs.threaded_runs);
  CHECK(cov.jobs.worker_units > 0);
  // An elastic worker comes late to a job or sits it out with probability 0.23 (all_controls). It may meet
  // few: a stop leaves it out of the rest of a block, and a run may have 8 blocks. So this asks only where
  // they met 100, none of them late or sat out by chance once in 10^11 cases.
  if (elastic >= 100) CHECK(cov.jobs.lates + cov.jobs.skips > 0);
}

}  // namespace

// Claim: clusters that share nothing give their own serial step's bits in one job of several clusters, every
// sample of every one (states, audits, outputs in double) and at the end, through the serial executor
// (SerialSync and SpinWait at P = 1) and an executor of P whose workers never come (P = 2 .. PM_T21_MAX_P:
// participant 0 runs every driver, whole cluster and trailing unit, in the claim order). Method: run_joint on
// every joint scene, each policy in turn over the seeds (2 quick). Exact bits, no tolerance.
TEST_CASE("t21 joint: several clusters in one job, the serial executors, double", "[t21][joint]") {
  serial_executors<double>();
}
TEST_CASE("t21 joint: several clusters in one job, the serial executors, float", "[t21][joint]") {
  serial_executors<float>();
}

// Claim: the same with the test pool's threads at every P of 1 .. PM_T21_MAX_P (8; 4 under ThreadSanitizer),
// each of them on every joint scene: no difference in any member, no race (ThreadSanitizer, in the tsan
// label), no hang (the candidate's watchdog); the claimed drivers and the whole clusters ran on the caller in
// some jobs and on workers in others, and no member's clock was short when run() returned. Method: run_joint,
// the policies and precisions in turn. Exact bits, no tolerance.
TEST_CASE("t21 joint: several clusters in one job, the test pool's threads, double", "[t21][joint][tsan]") {
  pool_runs<double>();
}
TEST_CASE("t21 joint: several clusters in one job, the test pool's threads, float", "[t21][joint][tsan]") {
  pool_runs<float>();
}

// Claim: the claim order (rules R8 to R8c) holds on a main cluster beside two claimable ones, each a wired
// key with its own trailing output unit and an echo besides, wherever the sub-block units' claims fall: at P
// = 1 (the serial executor's two policies, the test pool alone); with every worker dropped, where participant
// 0 takes both drivers before any trailing unit; with the caller first, the workers let in once its run() has
// returned, to find the job closed; and with workers at every P of 2 .. PM_T21_MAX_P. No hang (the
// watchdog), every member's and every trailing output's bits its serial twin's; in the first three no worker
// ran a driver. Method: run_joint on the claim_order scene's TSan cut, the precisions in turn. Exact bits.
TEST_CASE("t21 joint: the claim order, drivers before trailing units, whoever comes", "[t21][joint][tsan]") {
  const JointScene* const s = pm::t21::joint_scene("claim_order");
  REQUIRE(s != nullptr);
  if (!sizes().scene.empty() && sizes().scene != s->name) SKIP("PM_T21_SCENE names another scene");
  const int max_p = pool_max_p();
  const int spin_p = std::min(max_p, pmtest::pool::cores());
  struct Row {
    const char* what;
    Policy policy;
    int participants;
    bool drop = false;  ///< every worker sits every job out
    pmtest::pool::Serialize serialize = pmtest::pool::Serialize::none;
  };
  std::vector<Row> rows = {{"P = 1, SerialSync", Policy::serial_sync, 1},
                           {"P = 1, SpinWait", Policy::serial_spin, 1},
                           {"P = 1, the pool alone", Policy::spin, 1},
                           {"P = 1, the parking pool alone", Policy::park, 1}};
  const std::size_t alone = rows.size() + (spin_p >= 2 ? 2 : 0);  // rows where no worker runs a unit
  if (spin_p >= 2) {
    rows.push_back({"every worker dropped", Policy::elastic, spin_p, true});
    rows.push_back(
        {"the caller first", Policy::elastic, spin_p, false, pmtest::pool::Serialize::caller_first});
  }
  for (int p = 2; p <= max_p; ++p) rows.push_back({"workers", p <= spin_p ? Policy::spin : Policy::park, p});
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const Row& row = rows[i];
    INFO(row.what << ", P = " << row.participants);
    CandidateSpec c;
    c.policy = row.policy;
    c.participants = row.participants;
    c.drop_workers = row.drop;
    c.serialize = row.serialize;
    c.seed = 5100 + i;
    c.echo = Echo::behind;
    JointCoverage cov;
    RunConfig cfg = config_of(i, 1, i % 2 == 0 ? "double" : "float");
    cfg.length = Length::tsan;  // the pool's case above runs the scene at the length asked for
    if (i % 2 == 0)
      run<double>(*s, 1, c, cfg, cov);
    else
      run<float>(*s, 1, c, cfg, cov);
    print(row.what, i % 2 == 0 ? "double" : "float", 1, cov);
    CHECK(cov.deferred_lanes == 2 * cov.jobs.jobs);
    CHECK(cov.echoes == cov.jobs.jobs);
    if (i < alone) {
      CHECK(cov.drivers_on_workers == 0);
      CHECK(cov.drivers_on_caller == 2 * cov.jobs.jobs);
    }
    if (row.drop) CHECK(cov.jobs.skips > 0);
  }
}
