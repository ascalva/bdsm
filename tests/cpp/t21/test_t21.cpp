// T21, Leg A (ADR-0003 7.3 and 7.4; the P3 plan, P3.3, "Level 0, shown (Leg A)"): the cluster's job
// path, stepping every scene of T21's library, gives the serial step's bits, every sample and at the
// end, whatever runs it.
//
// The property. Level 0 (ADR-0003 2.1): every output, state, audit and double intermediate of a job is the
// serial step's, bit for bit, signed zeros included, whatever the participant count P, the cap of each job,
// the preferred owners (the row maps), the segmentation into blocks and jobs and the order participants
// arrive in. The reference is the serial step with the live set off (ADR-0003 4.4; driver.hpp's
// ReferenceStepper): every bank, port and contact in every sample and every sub-stepped key on its whole
// path, the step of the time before P3 and P2. The candidates leave the live set on, as it is by default, so
// a run compares the hammers at rest and the quiet keys as well as the jobs, and a change to job-only code on
// the paths the library's scenes take shows here at every P, P = 1 through the serial executor included. An
// assembly scene's process() calls each write into buffers, and report to an observer, that the call before
// them did not have (the scene's begin_call(), the candidate's adapters), so bound hooks that kept a former
// call's show too.
//
// Paths of the job no scene of the library takes (the sources' coverage, 2026-12-21, and P3.5's scenes
// since), and the smaller tests that do. Those marked r, T4's random scenes take too, on the pool's threads
// at P = 2-8 (test_t21_random.cpp; their coverage beside the library's, 2026-12-22):
//
//   path                                                              test
//   inputs staged on a sub-stepped key's rows or its fast cluster  r  test_cluster_job.cpp's chord
//   a junction; a solver port on a host bank, or on a row that     r  PlanScene (test_cluster_job.cpp and
//   carries strings, whose reactions chain onto the effort the        test_cluster_plan.cpp), three of
//   solve scatters there; several solver ports on one bank port,      its junctions on the plate's one
//   whose efforts the scatter adds in port order                      port
//   strings on no row, but for split ones                          r  PlanScene
//   a dashpot on a per-bank string, but for a split one's             PlanScene
//   a string of one bank port; one of four stepped per bank           KernelsTwin (test_cluster_job.cpp)
//   a row whose strings are whole, units of their own and split    r  PlanScene in the strings form
//   side by side
//   a cluster with no unit: no phase opens                         r  test_cluster_plan.cpp's plan with
//                                                                     fewer units than participants
//   a host solve that fails in a sample whose groups solve the host   the chord with solves that miss
//   again; a group that fails
//   the cap on a sample's host solves deciding                        the eight keys (CapTwin)
//   a group that starts at the last host solve or after it: the       the late starts (LateTwin)
//   fourth phase of runs, and a pass past it on the driver
//   a hammer that falls asleep at a tick beside running groups        the chord
//   two boards split at once                                       r  BoardPair
//   a split board beside groups that run in two passes or more of     the chord and the eight keys, their
//   a sample; known efforts on the ports of its elements              board split
//   a sub-stepped wired key; one without volume weights and FDN;      test_assembly_process.cpp
//   one at a participant bound of 1, its outputs after each sample;
//   the volume-velocity proxy as the output
//   an unprepared sample                                              test_cluster_job.cpp's unprepared
//                                                                     case, test_assembly_process.cpp's
//                                                                     and test_t21_rt.cpp's misuse case
//
// How it is shown. run_lockstep (driver.hpp) steps a reference and a candidate built from one scene
// and seed in lockstep, job by job, and compares every sample's records (records.hpp: every bank's
// modes, every string, every per-sample vector of every cluster, the contacts, the groups, the
// audits on audited samples, T3's energies, the assemblies' outputs in double) on bit patterns, then
// the final states by hash. The reference is the serial step one sample at a time
// (step<false>() and step<true>(), the assemblies' process(..., 1), the events through the per-step
// calls); the candidates (candidates.hpp) are the job path on:
//   - the serial executor with SerialSync (the Cortex-M7's policy) and with SpinWait, and an executor
//     of P participants whose workers never come (participant 0 claims every unit in each cap's
//     map): no threads, so these cases run in parallel with the suite;
//   - the test pool's threads at P = 1 .. BDSM_T21_MAX_P under each policy: SpinWait, the hooked spin
//     policy and the real-time pool's TimedSpin up to the cores, the last two with every seeded control
//     on too (late, absent and stopped workers, delays inside units, a perturbed claim order, the
//     straggler), ParkWait and the hooked ParkWait at any P: these run alone (RUN_SERIAL, in the tsan
//     label).
// The wired key's outputs trail its cluster (BridgeKey's trailing output unit, at the scenes' participant
// bound): its state is compared as each sample steps, its outputs per sample after the job, and the
// unit's own state at each job's last sample (records.hpp's "Parts"). It has a threaded case of its own,
// at every P, since the quick run of the library gives each scene one P; so have the scenes whose strings are
// units of the jobs or split into ranges (scenes.hpp's 13).
// Every run takes its configuration from its scene's index and its seed (config_of; the pool's cases set the
// FP mode in turns of their own): the caller under flush-to-zero (DenormalGuard, which the workers copy) or
// IEEE, blocks of 1, 7, 32, 128 or 1024 samples or drawn ones, jobs of the longest length or drawn ones,
// audited and plain jobs drawn or alternating; and inside the run a cap drawn per job and new preferred
// owners at random ticks.
// Coverage is asserted per run (every scheduled event taken or refused as the reference did,
// run_lockstep) and per case (every P and every cap ran where the case has the runs for them, as it does
// up to 8, and every policy; from P = 2 on, workers entered jobs and ran units; the input log was used,
// the maps were redrawn). P3's exit is a case of its own, hidden from the presets but its own: the whole
// library at every P, policy, precision and FP mode, no draw deciding which of them meet.
//
// Sizes (driver.hpp's Sizes): BDSM_T21_SIZE (quick by default; the TSan cut under a sanitizer; full in
// fuzz-full), BDSM_T21_SEEDS (2 quick, 8 full, 1 under a sanitizer), BDSM_T21_MAX_P (without
// it the pool's runs take test_pool.hpp's max_p(), which is 4 unless BDSM_P3_MAX_P says otherwise, and the
// serial executors', which start no threads, 8, or 4 under ThreadSanitizer),
// BDSM_T21_SCENE (one scene, for localizing: its runs keep the numbers they have in the whole case, so a run
// that failed comes again as it was, and the pool's case adds the scene's other seeds), BDSM_T21_PART ("2/4":
// the second of four shares of the pool's runs or of the exit's matrix). Each run prints its report, one line
// (the test log is the record): scene, length, precision, FP mode, P, policy, seed, segmentation, audits,
// then the counts.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/run_check.hpp"
#include "t21/scenes.hpp"
#include "test_pool.hpp"

namespace {

using bdsm::t21::Audits;
using bdsm::t21::CandidateSpec;
using bdsm::t21::JobCoverage;
using bdsm::t21::kSanitized;
using bdsm::t21::Length;
using bdsm::t21::Policy;
using bdsm::t21::precision_name;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::SceneEntry;
using bdsm::t21::Segmentation;

/// ThreadSanitizer: P <= 4 by default (kSanitized: the cut lengths under any sanitizer).
constexpr bool kTsan = bdsmtest::pool::kTsan;

/// The check's sizes (driver.hpp's Sizes) from the environment, read once: lengths, seeds, P, scene.
const bdsm::t21::Sizes& sizes() {
  static const bdsm::t21::Sizes z = bdsm::t21::sizes_from_env(kSanitized, kTsan);
  return z;
}

/// check_run with this file's tag.
void check_run(const RunReport& r) { bdsm::t21::check_run("t21-job", r); }

/// A run's FP mode, segmentation and audits, drawn from its scene's index i and its seed so that a
/// scene meets both FP modes and several segmentations over its seeds, and the library all of them.
RunConfig config_of(const char* scene, std::size_t i, std::uint64_t seed, Length length,
                    const char* precision) {
  RunConfig cfg;
  cfg.scene = scene;
  cfg.length = length;
  cfg.precision = precision;
  cfg.seed = seed;
  const std::uint64_t r = seed + i;
  cfg.ftz = r % 2 == 0;
  constexpr int kBlocks[] = {0, 1, 7, 32, 128, 1024};  // 0: drawn per block (1-1024)
  cfg.segmentation = Segmentation{kBlocks[(r / 2) % 6], r % 3 != 0};
  cfg.audits = r % 4 == 1 ? Audits::alternate : Audits::drawn;
  return cfg;
}

/// The scenes a case runs: BDSM_T21_SCENE's, or those of the library with index i % parts == part.
template <class T>
std::vector<std::size_t> scenes_of(std::size_t part, std::size_t parts) {
  std::vector<std::size_t> out;
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  for (std::size_t i = 0; i < lib.size(); ++i) {
    if (sizes().scene.empty() ? i % parts == part : (sizes().scene == lib[i].name && part == 0))
      out.push_back(i);
  }
  return out;
}

// ---------------------------------------------------------------------------------------------------
// The serial executors: no threads
// ---------------------------------------------------------------------------------------------------

/// The serial executors' candidate of run r (a scene's index plus its seed): SerialSync on the
/// serial executor, SpinWait on it, then the executor of P whose workers never come at P = 2 ..
/// max_p, in turn.
CandidateSpec serial_candidate(std::uint64_t r, std::uint64_t seed) {
  CandidateSpec c;
  c.seed = seed * 131 + r;
  switch (r % 3) {
    case 0:
      c.policy = Policy::serial_sync;
      break;
    case 1:
      c.policy = Policy::serial_spin;
      break;
    default:
      c.policy = Policy::lone;
      c.participants = sizes().max_p >= 2
                           ? 2 + static_cast<int>((r / 3) % static_cast<std::uint64_t>(sizes().max_p - 1))
                           : 1;
      break;
  }
  return c;
}

/// Leg A through the serial executors on the library's part `part` of 4, every seed.
template <class T>
void serial_executors(std::size_t part) {
  const bdsm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  JobCoverage cov;
  int runs = 0;
  bool policies[bdsm::t21::kPolicies] = {};
  for (const std::size_t i : scenes_of<T>(part, 4)) {
    const SceneEntry<T>& e = lib[i];
    for (std::uint64_t seed = 1; seed <= static_cast<std::uint64_t>(z.seeds); ++seed) {
      const CandidateSpec c = serial_candidate(i + seed, seed);
      const RunConfig cfg = config_of(e.name, i, seed, z.length, precision_name<T>());
      const RunReport r =
          bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(e, z.length, seed),
                                     bdsm::t21::candidate_of(e, z.length, seed, c, &cov), cfg);
      check_run(r);
      policies[static_cast<int>(c.policy)] = true;
      ++runs;
    }
  }
  INFO("BDSM_T21_SCENE=" << z.scene << " names no scene of the library");
  CHECK((runs > 0 || (!z.scene.empty() && part != 0)));
  if (runs >= 3) {  // every serial policy, jobs of one sample and audited ones (coverage)
    CHECK(policies[static_cast<int>(Policy::serial_sync)]);
    CHECK(policies[static_cast<int>(Policy::serial_spin)]);
    CHECK(policies[static_cast<int>(Policy::lone)]);
    CHECK(cov.audited_jobs > 0);
    CHECK(cov.audited_jobs < cov.jobs);
    // The wired key's (the library's first, so in part 0) with its outputs trailing, unless BDSM_T21_SCENE
    // names one scene, which part 0 then holds alone.
    if (part == 0 && z.scene.empty()) CHECK(cov.deferred_jobs > 0);
  }
  std::printf(
      "[t21-job] serial executors, part %zu, %s: %d runs, %lld jobs (%lld audited, %lld with their "
      "outputs trailing), %lld samples, %lld efforts staged, maps redrawn %lld times, caps 0x%x\n",
      part, precision_name<T>(), runs, static_cast<long long>(cov.jobs),
      static_cast<long long>(cov.audited_jobs), static_cast<long long>(cov.deferred_jobs),
      static_cast<long long>(cov.samples), static_cast<long long>(cov.staged),
      static_cast<long long>(cov.maps_redrawn), cov.caps);
}

}  // namespace

// Claim: through the serial executor (SerialSync and SpinWait at P = 1) and an executor of P whose
// workers never come (P = 2 .. BDSM_T21_MAX_P: every cap's preferred owners, run by participant 0), the
// job path gives the serial step's bits on every scene of T21's library, every sample and at the end,
// in jobs of 1-32 samples, with the run's FP mode, segmentation and audits drawn from its seed. Method:
// run_lockstep against the reference, the library in four parts (ctest runs them in parallel), every
// seed (2 quick). Exact bits, no tolerance; NaN payloads are listed apart and do not fail (none
// expected: one build).
TEST_CASE("t21 leg A: the serial executors, part 1 of 4, double", "[t21][leg-a]") {
  serial_executors<double>(0);
}
TEST_CASE("t21 leg A: the serial executors, part 2 of 4, double", "[t21][leg-a]") {
  serial_executors<double>(1);
}
TEST_CASE("t21 leg A: the serial executors, part 3 of 4, double", "[t21][leg-a]") {
  serial_executors<double>(2);
}
TEST_CASE("t21 leg A: the serial executors, part 4 of 4, double", "[t21][leg-a]") {
  serial_executors<double>(3);
}
TEST_CASE("t21 leg A: the serial executors, part 1 of 4, float", "[t21][leg-a]") {
  serial_executors<float>(0);
}
TEST_CASE("t21 leg A: the serial executors, part 2 of 4, float", "[t21][leg-a]") {
  serial_executors<float>(1);
}
TEST_CASE("t21 leg A: the serial executors, part 3 of 4, float", "[t21][leg-a]") {
  serial_executors<float>(2);
}
TEST_CASE("t21 leg A: the serial executors, part 4 of 4, float", "[t21][leg-a]") {
  serial_executors<float>(3);
}

namespace {

// ---------------------------------------------------------------------------------------------------
// The test pool's threads
// ---------------------------------------------------------------------------------------------------

/// BDSM_T21_PART's part and parts, "2/4" for the second of four (0 and 1 when unset: all): the share of a
/// long case one process runs, so that the nightly and the exit can split it. A value that does not parse
/// fails the test.
std::pair<std::size_t, std::size_t> part_from_env() {
  const char* const v = std::getenv("BDSM_T21_PART");
  if (v == nullptr || *v == '\0') return {0, 1};
  unsigned part = 0;
  unsigned parts = 0;
  char rest = 0;
  const bool ok = std::sscanf(v, "%u/%u%c", &part, &parts, &rest) == 2 && part >= 1 && part <= parts;
  INFO("BDSM_T21_PART=" << v);
  REQUIRE(ok);
  return {part - 1, parts};
}

/// The pool's candidate of run r of a case. Under ThreadSanitizer (every P of a scene in turn: the
/// caller passes r = P - 1, and the scene's index) SpinWait, the hooked spin policy and TimedSpin in turn
/// (the plan's TSan cuts under SpinWait; the other two add no synchronization, so they count as SpinWait).
/// Else P = 1 .. max_p and the policies (SpinWait, the hooked spin policy, it with every control on,
/// ParkWait, the hooked ParkWait, TimedSpin, it with every control on) in turn, P stepping by 3 (by 1 where
/// max_p is a multiple of 3) so that any max_p consecutive runs meet every P and any 7 every policy; a
/// spinning policy above the cores runs ParkWait instead, but for its first draw of the case (r < 7), which
/// runs at the cores when its P is above them. So every policy runs, and every P up to 8, on two cores or
/// more.
CandidateSpec pool_candidate(std::uint64_t r, std::uint64_t seed, int max_p, std::size_t scene) {
  CandidateSpec c;
  c.seed = seed * 977 + r;
  const auto mp = static_cast<std::uint64_t>(max_p);
  if (kTsan) {
    c.participants = 1 + static_cast<int>(r % mp);
    constexpr Policy kSpins[] = {Policy::spin, Policy::hooked_spin, Policy::timed_spin};
    c.policy = kSpins[(r + seed + scene) % 3];
    return c;
  }
  c.participants = 1 + static_cast<int>(((mp % 3 == 0 ? 1 : 3) * r) % mp);
  constexpr Policy kPool[] = {Policy::spin,        Policy::hooked_spin, Policy::elastic,      Policy::park,
                              Policy::hooked_park, Policy::timed_spin,  Policy::elastic_timed};
  c.policy = kPool[r % 7];
  // The elastic draws come at r = 2, 9 and 16 of a quick case (21 runs or so), with P = 7, 4 and 1 at max_p =
  // 8, and TimedSpin's at r = 5, 12 and 19, with P = 8, 5 and 2: most of them above the cores of CI's runners
  // (4 vCPUs on Linux, 3 on macOS), where a draw runs ParkWait; and a case without an elastic run sees no
  // straggler and no late entry, which only the elastic controls make (PR #19's first CI run). So the first
  // draw of each spinning policy runs at the cores instead. The others keep their P under ParkWait: every P
  // comes at least twice in 16 runs.
  if (r < 7 && bdsm::t21::spins(c.policy)) c.participants = std::min(c.participants, bdsmtest::pool::cores());
  if (bdsm::t21::spins(c.policy) && c.participants > bdsmtest::pool::cores()) c.policy = Policy::park;
  // Under a sanitizer the runs are the TSan cut, so the one elastic run at the cores has a scene's
  // 20-odd jobs: in float about 26 first claims by its three workers at P = 4, where all_controls' 3%
  // per worker and job draws no straggle about one time in two (CI's 4 vCPUs drew none under ASan,
  // PR #21's first run; here, ASan with the cores capped at 4, 1, 1 and 0 holds in three runs, 6-7 at
  // 25%). The case requires one, so there each worker straggles at half its jobs instead (about 13
  // holds, none only if all 26 draws miss: 2^-26) and runs the other half under the other controls.
  if (kSanitized && bdsm::t21::elastic(c.policy)) c.straggle = 0.5;
  return c;
}

/// The largest P of the pool's runs: BDSM_T21_MAX_P if set, else the threaded checks' (test_pool.hpp's
/// max_p(): 4 unless BDSM_P3_MAX_P says otherwise); under ThreadSanitizer, whose policies spin, never above
/// the cores.
int pool_max_p() {
  const int p = std::getenv("BDSM_T21_MAX_P") != nullptr ? sizes().max_p : bdsmtest::pool::max_p();
  return kTsan ? std::min(p, bdsmtest::pool::cores()) : p;
}

/// Whether the pool's case of precision T runs scene i with `seed`. At the quick length with at most
/// two seeds (ctest's default, kept to about a minute: the P3 plan's question 6) one run per scene, its
/// seed and precision drawn from its index (i % 4: seed 1 or 2, double or float), so the library meets
/// both of each. Under a sanitizer each scene in one precision (alternating with its index): the races
/// and the memory errors are the same code's in both, and the time is halved (under ThreadSanitizer,
/// where every scene runs at every P, the double case ran 108 runs in 341 s here; under ASan's Debug
/// build the two cases took 174 and 144 s, both serial in ctest; 2026-12-20). Otherwise (the full
/// length, or more seeds) every seed in both precisions.
template <class T>
bool pool_runs_scene(std::size_t i, std::uint64_t seed) {
  const bool is_double = std::is_same_v<T, double>;
  if (kSanitized) return is_double == (i % 2 == 0);
  if (sizes().length != Length::quick || sizes().seeds > 2) return true;
  return seed == 1 + i % 2 && is_double == ((i / 2) % 2 == 0);
}

/// Leg A through the test pool: every scene (pool_runs_scene's share of seeds and precisions), or with
/// BDSM_T21_PART one scene in `parts`, all its seeds; under ThreadSanitizer every P of 1 .. pool_max_p() for
/// each (the TSan cuts), else one run per scene and seed with P and the policy in turn. BDSM_T21_SCENE's
/// scene runs every seed; the runs the whole case has too keep their numbers r there, and with them their P,
/// policy and draws (another seed's run takes the number of the run after it).
template <class T>
void pool_runs() {
  const bdsm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const auto [part, parts] = part_from_env();
  const int max_p = pool_max_p();
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  JobCoverage cov;
  int runs = 0;
  std::uint64_t r = 0;
  std::vector<int> per_p(static_cast<std::size_t>(max_p) + 1, 0);
  bool policies[bdsm::t21::kPolicies] = {};
  for (std::size_t i = 0; i < lib.size(); ++i) {
    if (i % parts != part) continue;
    const SceneEntry<T>& e = lib[i];
    for (std::uint64_t seed = 1; seed <= static_cast<std::uint64_t>(z.seeds); ++seed) {
      const bool in_whole = pool_runs_scene<T>(i, seed);  // the case has this run without BDSM_T21_SCENE too
      const int per_scene = kTsan ? max_p : 1;
      const bool runs_here = z.scene.empty() ? in_whole : z.scene == e.name;
      for (int j = 0; j < per_scene && runs_here; ++j) {
        const CandidateSpec c = pool_candidate(kTsan ? static_cast<std::uint64_t>(j) : r, seed, max_p, i);
        RunConfig cfg =
            config_of(e.name, i + static_cast<std::size_t>(j), seed, z.length, precision_name<T>());
        // The FP mode in its own turn (config_of's follows the seed, which the quick share ties to the
        // scene): two runs in three under flush-to-zero, where the workers' copy of the caller's FP
        // control matters; under ThreadSanitizer alternating with P.
        cfg.ftz = kTsan ? (i + static_cast<std::size_t>(j)) % 2 == 0 : r % 3 != 1;
        const RunReport rep =
            bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(e, z.length, seed),
                                       bdsm::t21::candidate_of(e, z.length, seed, c, &cov), cfg);
        INFO("run " << r << " of the case, the candidate's seed " << c.seed);
        check_run(rep);
        ++per_p[static_cast<std::size_t>(c.participants)];
        policies[static_cast<int>(c.policy)] = true;
        ++runs;
      }
      if (in_whole) ++r;
    }
  }
  std::printf(
      "[t21-job] the test pool, %s: %d runs, %lld jobs (%lld audited), %lld samples, %lld efforts "
      "staged, maps redrawn %lld times, caps 0x%x; threaded runs %d (%d with a worker in a job), "
      "worker jobs %lld, worker units %lld, straggler holds %lld (units after one %lld), late "
      "entries %lld, jobs sat out %lld, parks in jobs %lld\n",
      precision_name<T>(), runs, static_cast<long long>(cov.jobs), static_cast<long long>(cov.audited_jobs),
      static_cast<long long>(cov.samples), static_cast<long long>(cov.staged),
      static_cast<long long>(cov.maps_redrawn), cov.caps, cov.threaded_runs, cov.threaded_runs_with_workers,
      static_cast<long long>(cov.worker_jobs), static_cast<long long>(cov.worker_units),
      static_cast<long long>(cov.straggles), static_cast<long long>(cov.straggler_units),
      static_cast<long long>(cov.lates), static_cast<long long>(cov.skips),
      static_cast<long long>(cov.parks));
  CHECK(runs > 0);
  CHECK(cov.straggler_units == 0);  // a straggler claims nothing of a job it was held in
  if (z.scene.empty()) {            // the whole library: every P, every policy, workers at work (coverage)
    // Every P and every cap drawn, where the case has the runs for it: a quick case's 20-odd meet them all up
    // to 8, the default's most.
    if (max_p <= 8 || runs >= 2 * max_p) {
      for (int p = 1; p <= max_p; ++p) {
        INFO("P = " << p);
        CHECK(per_p[static_cast<std::size_t>(p)] > 0);
      }
      CHECK(cov.caps == (1U << static_cast<unsigned>(max_p)) - 1U);
    }
    // Workers in jobs (from P = 2 on): in at least half the threaded runs, not every one. A run is one
    // scene's cut (about 30 jobs) and a worker may wake after its last job: every run had one in dev and
    // under TSan here, 21 of 23 under ASan's Debug build on a loaded machine (2026-12-20). Its units are
    // counted over the case, which is what makes Leg A threaded (the hooked policies count them).
    if (max_p > 1) {
      CHECK(cov.threaded_runs_with_workers > 0);
      CHECK(2 * cov.threaded_runs_with_workers >= cov.threaded_runs);
      CHECK(cov.worker_units > 0);
    }
    CHECK(cov.staged > 0);
    CHECK(cov.maps_redrawn > 0);
    CHECK(cov.audited_jobs > 0);
    if (!kTsan) {
      CHECK(policies[static_cast<int>(Policy::elastic)]);
      CHECK(policies[static_cast<int>(Policy::elastic_timed)]);
      CHECK(policies[static_cast<int>(Policy::park)]);
      CHECK(policies[static_cast<int>(Policy::hooked_park)]);
      if (std::min(max_p, bdsmtest::pool::cores()) > 1) {  // the elastic policy spins: on one core, at P = 1
        CHECK(cov.straggles > 0);
        CHECK(cov.lates > 0);
      }
    }
    CHECK(policies[static_cast<int>(Policy::spin)]);
    CHECK(policies[static_cast<int>(Policy::hooked_spin)]);
    CHECK(policies[static_cast<int>(Policy::timed_spin)]);
  }
}

}  // namespace

// Claim: with the test pool's threads, P = 1 .. pool_max_p() (under ThreadSanitizer every scene's TSan cut
// runs at every one of them, under SpinWait, the hooked spin policy and TimedSpin), under every
// policy (SpinWait, the hooked spin policy and TimedSpin up to the cores, the last two with every seeded
// control on too, ParkWait and the hooked ParkWait), each job's cap drawn and the preferred owners redrawn
// at random ticks, the job path gives the serial step's bits on every scene of the library, every sample and
// at the end; no race (ThreadSanitizer, in the tsan label); the workers entered jobs in at least half the
// threaded runs and ran units over the case; a straggler started no unit of the job it was held in.
// Method: run_lockstep against the reference, a run per scene and seed with P and the policy in turn.
// Exact bits, no tolerance.
TEST_CASE("t21 leg A: the test pool's threads, every P and policy, double", "[t21][leg-a][tsan]") {
  pool_runs<double>();
}
TEST_CASE("t21 leg A: the test pool's threads, every P and policy, float", "[t21][leg-a][tsan]") {
  pool_runs<float>();
}

namespace {

/// Leg A of the wired key (BridgeKey: its outputs in the cluster's trailing output unit) through the test
/// pool at every P of 2 .. pool_max_p(), under a spinning policy (up to the cores) and a parking one or
/// the elastic controls, seeds in turn.
template <class T>
void trailing_runs() {
  const bdsm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  std::size_t i = 0;
  while (i < lib.size() && std::string_view(lib[i].name) != "wired_key") ++i;
  REQUIRE(i < lib.size());
  const SceneEntry<T>& e = lib[i];
  if (!z.scene.empty() && z.scene != e.name) SKIP("BDSM_T21_SCENE names another scene");
  const int max_p = pool_max_p();
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  JobCoverage cov;
  int runs = 0;
  for (int p = 2; p <= max_p; ++p)
    for (int j = 0; j < 2; ++j) {
      CandidateSpec c;
      c.participants = p;
      c.seed = 4000U + 10U * static_cast<std::uint64_t>(p) + static_cast<std::uint64_t>(j);
      if (kTsan)
        c.policy = j == 0 ? Policy::spin : p % 2 == 0 ? Policy::timed_spin : Policy::hooked_spin;
      else
        c.policy = j == 0 ? Policy::timed_spin : p % 2 == 0 ? Policy::elastic : Policy::hooked_park;
      if (bdsm::t21::spins(c.policy) && p > bdsmtest::pool::cores()) c.policy = Policy::park;
      const auto seed = static_cast<std::uint64_t>(1 + (p + j) % 2);
      RunConfig cfg =
          config_of(e.name, static_cast<std::size_t>(p + 7 * j), seed, z.length, precision_name<T>());
      const RunReport rep =
          bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(e, z.length, seed),
                                     bdsm::t21::candidate_of(e, z.length, seed, c, &cov), cfg);
      check_run(rep);
      ++runs;
    }
  std::printf(
      "[t21-job] the wired key's trailing outputs, %s: %d runs, %lld jobs, %lld with their outputs "
      "trailing\n",
      precision_name<T>(), runs, static_cast<long long>(cov.jobs), static_cast<long long>(cov.deferred_jobs));
  CHECK(runs > 0);
  CHECK(cov.deferred_jobs == cov.jobs);
  CHECK(cov.threaded_runs_with_workers > 0);
}

/// The library's scenes whose strings are units of the jobs or split into ranges (scenes.hpp's 13).
constexpr const char* kFormScenes[] = {"typical_units", "typical_split", "typical_split_banks",
                                       "split_arena",   "split_ports4",  "split_long",
                                       "proxy_8_split", "chord_units",   "subnormal_split"};

/// Leg A of those scenes' TSan cuts through the test pool, each at every P of 1 .. pool_max_p(), in this
/// precision at every other P and in the other one's case at the rest (both at every P: the exit's matrix),
/// the policies and the FP mode in turn.
template <class T>
void form_runs() {
  if (kSanitized) SKIP("the pool's cases run these scenes too, under ThreadSanitizer at every P");
  const bdsm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  const int max_p = pool_max_p();
  JobCoverage cov;
  int runs = 0;
  for (std::size_t i = 0; i < std::size(kFormScenes); ++i) {
    if (!z.scene.empty() && z.scene != kFormScenes[i]) continue;
    const auto e = std::find_if(lib.begin(), lib.end(), [i](const SceneEntry<T>& x) {
      return std::string_view(x.name) == kFormScenes[i];
    });
    INFO(kFormScenes[i]);
    REQUIRE(e != lib.end());
    for (int p = 1; p <= max_p; ++p) {
      const std::size_t r = i + static_cast<std::size_t>(p);
      if ((r % 2 == 0) != std::is_same_v<T, double>) continue;
      const auto seed = static_cast<std::uint64_t>(1 + r / 2 % 2);
      CandidateSpec c;
      c.participants = p;
      c.seed = 6000U + 100U * i + static_cast<std::uint64_t>(p);
      constexpr Policy kPool[] = {Policy::spin, Policy::hooked_spin, Policy::elastic_timed,
                                  Policy::hooked_park};
      c.policy = kPool[(r / 2 + i) % 4];
      if (bdsm::t21::spins(c.policy) && p > bdsmtest::pool::cores()) c.policy = Policy::park;
      RunConfig cfg = config_of(e->name, r, seed, Length::tsan, precision_name<T>());
      cfg.ftz = (r / 2 + i / 2) % 2 == 0;
      check_run(bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(*e, Length::tsan, seed),
                                           bdsm::t21::candidate_of(*e, Length::tsan, seed, c, &cov), cfg));
      ++runs;
    }
  }
  std::printf(
      "[t21-job] strings as units and split, %s: %d runs, %lld jobs (%lld audited), %lld efforts "
      "staged, caps 0x%x, worker units %lld\n",
      precision_name<T>(), runs, static_cast<long long>(cov.jobs), static_cast<long long>(cov.audited_jobs),
      static_cast<long long>(cov.staged), cov.caps, static_cast<long long>(cov.worker_units));
  if (!z.scene.empty()) return;
  CHECK(runs >= max_p * static_cast<int>(std::size(kFormScenes)) / 2);
  CHECK(cov.audited_jobs > 0);
  CHECK(cov.audited_jobs < cov.jobs);
  CHECK(cov.staged > 0);
  if (max_p > 1) CHECK(cov.worker_units > 0);
}

}  // namespace

namespace {

/// The exit's matrix (ADR-0003 9.1's exit of P3): the TSan cut of every scene of the library at every P of 1
/// .. pool_max_p(), under every policy of the pool, under IEEE and under flush-to-zero, a run each, its jobs
/// plain and audited by turns, the first of either kind at a cap of all P participants (whole_first_jobs).
/// A run's number n comes from its place in the matrix alone, and the rest from n: the schedule's seed (one
/// of four), the cut into blocks and jobs, the candidate's draws. So neither BDSM_T21_SCENE nor BDSM_T21_PART
/// (a share, one in `parts`, of the scene, P and policy triples, each under both FP modes) changes a run.
/// With the whole library the matrix checks that it is one: at least eight participants, each with a core
/// under the spinning policies (which would run ParkWait above the cores, a run the matrix has already),
/// every run of the share done, each with both kinds of job at P, and every cap drawn.
template <class T>
void exit_matrix() {
  const bdsm::t21::Sizes& z = sizes();
  INFO(z.error);
  REQUIRE(z.error.empty());
  const auto [part, parts] = part_from_env();
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  const int max_p = pool_max_p();
  constexpr Policy kPool[] = {Policy::spin,       Policy::hooked_spin,   Policy::elastic,
                              Policy::timed_spin, Policy::elastic_timed, Policy::park,
                              Policy::hooked_park};
  const std::size_t of_a_scene = static_cast<std::size_t>(max_p) * std::size(kPool);  // its P and policies
  JobCoverage cov;
  std::size_t runs = 0;
  int skipped = 0;
  for (std::size_t m = part; m < lib.size() * of_a_scene; m += parts) {  // m: a scene, a P and a policy
    const SceneEntry<T>& e = lib[m / of_a_scene];
    if (!z.scene.empty() && z.scene != e.name) continue;
    const int p = 1 + static_cast<int>(m % of_a_scene / std::size(kPool));
    const Policy policy = kPool[m % std::size(kPool)];
    for (const bool ftz : {false, true}) {
      if (bdsm::t21::spins(policy) && p > bdsmtest::pool::cores()) {
        ++skipped;
        continue;
      }
      const std::size_t n = 2 * m + (ftz ? 1 : 0);
      const auto seed = static_cast<std::uint64_t>(1 + m % 4);
      CandidateSpec c;
      c.policy = policy;
      c.participants = p;
      c.seed = 9000U + n;
      c.whole_first_jobs = true;
      if (kSanitized && bdsm::t21::elastic(policy)) c.straggle = 0.5;  // pool_candidate
      RunConfig cfg = config_of(e.name, n, seed, Length::tsan, precision_name<T>());
      cfg.ftz = ftz;
      cfg.audits = Audits::alternate;
      INFO("run " << n << " of the matrix; alone: BDSM_T21_SCENE=" << e.name);
      check_run(bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(e, Length::tsan, seed),
                                           bdsm::t21::candidate_of(e, Length::tsan, seed, c, &cov), cfg));
      ++runs;
    }
  }
  std::printf(
      "[t21-exit] part %zu of %zu, %s: %zu runs (%d with an audited and a plain job at a cap of all P; %d of "
      "a spinning policy above the cores left out), %lld jobs (%lld audited), %lld samples, %lld efforts "
      "staged, maps redrawn %lld times, caps 0x%x; threaded runs %d (%d with a worker in a job), worker jobs "
      "%lld, worker units %lld, straggler holds %lld (units after one %lld)\n",
      part + 1, parts, precision_name<T>(), runs, cov.whole_runs, skipped, static_cast<long long>(cov.jobs),
      static_cast<long long>(cov.audited_jobs), static_cast<long long>(cov.samples),
      static_cast<long long>(cov.staged), static_cast<long long>(cov.maps_redrawn), cov.caps,
      cov.threaded_runs, cov.threaded_runs_with_workers, static_cast<long long>(cov.worker_jobs),
      static_cast<long long>(cov.worker_units), static_cast<long long>(cov.straggles),
      static_cast<long long>(cov.straggler_units));
  CHECK(runs > 0);
  CHECK(static_cast<std::size_t>(cov.whole_runs) == runs);
  CHECK(cov.straggler_units == 0);
  if (max_p > 1) CHECK(2 * cov.threaded_runs_with_workers >= cov.threaded_runs);
  if (z.scene.empty()) {
    CHECK(max_p >= 8);
    CHECK(skipped == 0);
    CHECK(runs == 2 * ((lib.size() * of_a_scene + parts - 1 - part) / parts));
    CHECK(cov.caps == (1U << static_cast<unsigned>(max_p)) - 1U);
    CHECK(cov.staged > 0);
    CHECK(cov.maps_redrawn > 0);
    CHECK(cov.worker_units > 0);
    CHECK(cov.straggles > 0);
    CHECK(cov.lates > 0);
  }
}

}  // namespace

// Claim: P3's exit (ADR-0003 9.1; the P3 plan, P3.6): every scene of the library, at every P of 1-8, in this
// precision, under flush-to-zero and under IEEE, in audited and in plain jobs that all P may take part in,
// under every policy of the test pool, the real-time pool's among them, gives the serial step's bits. No
// combination of these is left to a draw; the caps of a run's later jobs, the maps, the events' seed and the
// cut into blocks and jobs are drawn. Method: run_lockstep on each scene's TSan cut, a run per scene, P,
// policy and FP mode (4,704 a precision), and the checks that every one of them ran (exit_matrix). It needs 8
// cores for the policies that spin, and fails with fewer, or where BDSM_T21_MAX_P is not 8, which its tests
// set. Exact bits, no tolerance. Hidden: ctest runs it in parts (BDSM_T21_PART) under the label exit-matrix,
// which no other preset runs.
TEST_CASE("t21 exit: every scene, P, policy and FP mode, double", "[.exit][t21][leg-a]") {
  exit_matrix<double>();
}
TEST_CASE("t21 exit: every scene, P, policy and FP mode, float", "[.exit][t21][leg-a]") {
  exit_matrix<float>();
}

namespace {

/// A candidate through the job path whose key is changed between two of its jobs: before the job that
/// starts at sample `at`, `change` on the scene's BridgeKey.
template <class T>
class ChangedJobs final : public bdsm::t21::Stepper<T> {
 public:
  using Change = std::function<void(bdsm::BridgeKey<T>&)>;
  ChangedJobs(std::unique_ptr<bdsm::t21::Stepper<T>> inner, std::int64_t at, Change change)
      : inner_(std::move(inner)), at_(at), change_(std::move(change)) {}
  [[nodiscard]] const char* policy() const noexcept override { return "serial+SerialSync, changed"; }
  [[nodiscard]] int participants() const noexcept override { return inner_->participants(); }
  [[nodiscard]] const bdsm::t21::Scene<T>& scene() const noexcept override { return inner_->scene(); }
  [[nodiscard]] const char* error() const noexcept override { return inner_->error(); }
  [[nodiscard]] bool defers_outputs() const noexcept override { return inner_->defers_outputs(); }
  [[nodiscard]] std::int64_t position() const noexcept override { return inner_->position(); }
  [[nodiscard]] int max_job() const noexcept override { return inner_->max_job(); }
  void begin_block(int samples) noexcept override { inner_->begin_block(samples); }
  void end_block() noexcept override { inner_->end_block(); }
  [[nodiscard]] bool step_block(int n, bool audit, bdsm::t21::Observer<T>& obs) noexcept override {
    if (inner_->position() == at_) change_(*inner_->scene().parts().bridge_keys[0]);
    return inner_->step_block(n, audit, obs);
  }
  [[nodiscard]] const bdsm::t21::EventCounts& taken() const noexcept override { return inner_->taken(); }
  [[nodiscard]] const bdsm::t21::EventCounts& refused() const noexcept override { return inner_->refused(); }

 private:
  std::unique_ptr<bdsm::t21::Stepper<T>> inner_;
  std::int64_t at_;
  Change change_;
};

}  // namespace

// Claim: Leg A compares every part of a job whose outputs trail its cluster (records.hpp's "Parts"): a
// change to the candidate's key before one job makes the run fail, at the sample and in the part it
// shows in, and the samples that differ are counted: a string's mode one ulp off, in the state at the
// job's first sample, and every sample from it on; one a thousandth off before an audited job, in the energy
// recorded before that sample's step; a small force on a string at the job's sixth sample, in the state
// there, and every sample from it on; the caught hammer's place, which nothing hears, in the
// state alone until the restrike sets it; the FDN cleared, or the mics' carry, in a shown output at the
// job's first sample (the carry in that one: the next is made of its own velocities); the balance's
// carried gross work, in the trailing state at the job's last sample. Method: the wired key's TSan cut
// through the serial executor, jobs of 32 samples, every other one audited, the change before the plain
// job at sample 64 (the energy's before the audited one at 96; the hammer's, caught at 329, before the
// audited one at 352; the restrike is at 400).
TEST_CASE("t21 leg A: a change before a job whose outputs trail is caught in its part", "[t21][leg-a]") {
  const std::span<const SceneEntry<double>> lib = bdsm::t21::library<double>();
  const SceneEntry<double>& e = lib.front();
  REQUIRE(std::string_view(e.name) == "wired_key");
  struct Case {
    const char* what;
    std::function<void(bdsm::BridgeKey<double>&)> change;
    std::int64_t sample;     ///< the first difference's
    const char* name;        ///< how its quantity's name starts
    std::int64_t differing;  ///< samples that differ (0: not checked; -1: every one from `sample` on)
    std::int64_t at = 64;    ///< the first sample of the job the change comes before
  };
  const Case cases[] = {
      {"nothing", [](bdsm::BridgeKey<double>&) {}, -1, "", 0},
      {"a string's mode, one ulp",
       [](bdsm::BridgeKey<double>& k) {
         bdsm::ModalBank<double>& b = k.string(0, 0).bank();
         b.set_state(0, std::nextafter(b.position(0), 1.0), b.velocity(0));
       },
       64, "bridge_key0.cluster", -1},
      {"a string's mode, before an audited job",
       [](bdsm::BridgeKey<double>& k) {
         bdsm::ModalBank<double>& b = k.string(0, 0).bank();
         b.set_state(0, 1.001 * b.position(0), b.velocity(0));
       },
       96, "bridge_key0.cluster.energy_before", -1, 96},
      {"a force on a string from the job's sixth sample",
       [](bdsm::BridgeKey<double>& k) {
         CHECK(k.cluster().stage_string_effort(5, 0, 0, 1e-3) == bdsm::Status::ok);
       },
       69, "bridge_key0.cluster", -1},
      {"the caught hammer's place",
       [](bdsm::BridgeKey<double>& k) { k.hammer().set_state(0, 1e-3, k.hammer().velocity(0)); }, 352,
       "bridge_key0.cluster", 400 - 352, 352},
      {"the FDN cleared", [](bdsm::BridgeKey<double>& k) { k.tail().clear(); }, 64, "outputs.", 0},
      {"the mics' carry", [](bdsm::BridgeKey<double>& k) { k.bridge().reset_radiation(); }, 64, "outputs.",
       1},
      {"the balance's carried gross work", [](bdsm::BridgeKey<double>& k) { k.reset_balance_error(); }, 95,
       "bridge_key0.prev_gross", 0},
  };
  for (const Case& c : cases) {
    INFO(c.what);
    RunConfig cfg;
    cfg.scene = e.name;
    cfg.length = Length::tsan;
    cfg.precision = "double";
    cfg.segmentation = Segmentation{1024, false};
    cfg.audits = Audits::alternate;
    CandidateSpec spec;  // the serial executor with SerialSync
    const RunReport r = bdsm::t21::run_lockstep<double>(
        bdsm::t21::reference_of(e, Length::tsan, 1),
        [&]() -> std::unique_ptr<bdsm::t21::Stepper<double>> {
          return std::make_unique<ChangedJobs<double>>(
              bdsm::t21::candidate_of(e, Length::tsan, 1, spec, nullptr)(), c.at, c.change);
        },
        cfg);
    INFO(r.summary());
    if (c.sample < 0) {
      CHECK(r.ok);
      continue;
    }
    CHECK_FALSE(r.ok);
    CHECK(r.samples.first.sample == c.sample);
    INFO(r.first_text);
    CHECK(r.first_name.starts_with(c.name));
    if (c.differing != 0)
      CHECK(r.samples.differing_samples == (c.differing > 0 ? c.differing : r.samples_run - c.sample));
  }
}

// Claim: the wired key's outputs, made by its jobs' trailing output unit behind the driver, are the
// serial process()'s bits at every P of 2 .. BDSM_T21_MAX_P: both channels, every telemetry value, the
// observed doubles, the FDN's and the radiation's state, the balance's running values, with the
// cluster's own bits; no race (ThreadSanitizer, in the tsan label), no hang (the candidate's watchdog).
// Method: run_lockstep on the library's wired_key, two policies per P. Exact bits, no tolerance.
TEST_CASE("t21 leg A: the wired key's outputs trail its cluster, every P, double", "[t21][leg-a][tsan]") {
  trailing_runs<double>();
}
TEST_CASE("t21 leg A: the wired key's outputs trail its cluster, every P, float", "[t21][leg-a][tsan]") {
  trailing_runs<float>();
}

// Claim: strings as units of the jobs, and strings split into mode and port ranges on the paths that step
// them (runs with their fused kernels, two and three bank ports, and with four; per bank on blocked columns
// and on an arena string's own; the generic path; the port counts these leave are test_cluster_job.cpp's),
// give the serial step's bits at every P of 1 .. BDSM_T21_MAX_P (this precision at every other one), each
// scene but the chord's with efforts on its strings and rows, in audited and plain jobs, under both FP modes;
// a NaN effort passes through. Method: run_lockstep on the TSan cut of each of kFormScenes, a policy per P.
// Exact bits, no tolerance (a NaN as a NaN).
TEST_CASE("t21 leg A: strings as units and split, every P, double", "[t21][leg-a][forms][tsan]") {
  form_runs<double>();
}
TEST_CASE("t21 leg A: strings as units and split, every P, float", "[t21][leg-a][forms][tsan]") {
  form_runs<float>();
}
