// T4 under threads (ADR-0003 7.3, "T3 and T4 under the parallel executor, in multi-sample jobs"; the P3 plan,
// P3.6): T4's random clusters (t4_scenes.hpp) stepped through the job path on the test pool's threads, each
// at a P of its own, give the serial step's bits.
//
// The property. Level 0 (ADR-0003 2.1), as T21's library shows it for the piano's shapes, on whatever T4
// draws: 1-4 banks of 1-32 ports, half with one-port elements, strings on them or on none, junctions and
// contacts between any two ports, and, in the second kind, one to three sub-stepped keys with their dampers.
// T4 itself (test_fuzz.cpp) holds the serial step's physics to account on these scenes (energy, balance,
// passivity); a job that gives the step's bits has them too, so nothing of T4 is measured again here.
//
// How it is shown. Per scene, from its seed: a reference built as T4 builds it, stepped serially; a candidate
// built the same with the job path's asks (a participant bound, and with it split banks, strings as units and
// split strings, drawn: JobAsks), stepped in jobs of 1-32 samples on the pool at a P of 2 .. BDSM_T21_MAX_P,
// each job at a cap of its own; run_lockstep compares every sample's records and the final states. The
// policies come in turn (those of test_t21.cpp's pool cases), the FP mode, the segmentation and the audits
// from the scene's number. The keys' known efforts on their fast clusters are staged through the host's input
// log, each for its sample; their strikes and dampers fall between jobs.
//
// What the scenes met is asserted over a case that has a few of them (RandomCoverage): closed contacts,
// junctions, strings on no bank, split banks and, from 15 scenes up, two of them in one plan, strings in both
// forms; running and damped keys, two keys' runs in one sample as units of its job, efforts on fast clusters.
// Two split banks in one plan are rare, a scene in twenty, and each standard library draws other scenes (its
// distributions are its own): a case that has met none runs one scene more, the next that has them.
// A seed whose topology prepare() refuses (T4's random rigid rows can be redundant) gives way to the next.
//
// Sizes. BDSM_T21_RANDOM_SCENES: scenes over the four cases (100; 30 under a sanitizer; 1,000 in fuzz-full);
// half of them plain in double, a quarter plain in float, the rest with keys, in double and float at 3 to 2.
// A scene runs 2,400 host steps (12,000 from 1,000 scenes up), a plain one 1,200 under a sanitizer.
// BDSM_T21_MAX_P as in test_t21.cpp (8; 4 under ThreadSanitizer). A failure's report gives the settings that
// run its scene alone, at its case's P and policy: BDSM_T21_RANDOM_SEED with BDSM_T21_RANDOM_SCENES, which
// sets a scene's length, and BDSM_T21_MAX_P, which the P in turn come from.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/random_scene.hpp"
#include "t21/run_check.hpp"
#include "test_pool.hpp"

namespace {

using bdsm::t21::Audits;
using bdsm::t21::CandidateSpec;
using bdsm::t21::EventKind;
using bdsm::t21::JobCoverage;
using bdsm::t21::kSanitized;
using bdsm::t21::Length;
using bdsm::t21::Policy;
using bdsm::t21::RandomCoverage;
using bdsm::t21::RandomScene;
using bdsm::t21::RandomSpec;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::Scene;
using bdsm::t21::Segmentation;
using bdsmtest::pool::kTsan;

/// Scenes over the four cases.
int all_scenes() {
  return std::max(1, bdsmtest::pool::env_int("BDSM_T21_RANDOM_SCENES", kSanitized ? 30 : 100));
}

/// The largest P of the runs: BDSM_T21_MAX_P if set, else the threaded checks'; under ThreadSanitizer, whose
/// policies spin, never above the cores.
int random_max_p() {
  const int p = std::clamp(bdsmtest::pool::env_int("BDSM_T21_MAX_P", bdsmtest::pool::max_p()), 1, 16);
  return kTsan ? std::min(p, bdsmtest::pool::cores()) : p;
}

/// Scene i's rate: 48 kHz, or, with keys, 44.1, 48 (twice as likely) or 96 kHz (T4's key_scene_rate).
double rate_of(std::uint64_t seed, bool keys) {
  constexpr double kRates[4] = {44100.0, 48000.0, 48000.0, 96000.0};
  return keys ? kRates[seed % 4] : 48000.0;
}

/// Scene i's candidate: P in turn over 2 .. max_p, the policies in turn (under ThreadSanitizer the spinning
/// ones, which add no synchronization of their own, their controls neither; the elastic one among them, whose
/// straggler is what meets the calls between two jobs); a spinning one above the cores runs ParkWait.
CandidateSpec random_candidate(std::uint64_t i, std::uint64_t seed, int max_p) {
  CandidateSpec c;
  c.seed = seed;
  c.participants = max_p < 2 ? 1 : 2 + static_cast<int>(i % static_cast<std::uint64_t>(max_p - 1));
  constexpr Policy kPool[] = {Policy::spin,       Policy::elastic,     Policy::hooked_park,
                              Policy::timed_spin, Policy::hooked_spin, Policy::elastic_timed,
                              Policy::park};
  constexpr Policy kSpins[] = {Policy::spin, Policy::elastic, Policy::hooked_spin, Policy::timed_spin};
  // The policies' turn slips by one after each round of them, so that it does not lock to the participants'.
  c.policy = kTsan ? kSpins[(i + i / 4) % 4] : kPool[(i + i / 7) % 7];
  if (bdsm::t21::spins(c.policy) && c.participants > bdsmtest::pool::cores()) c.policy = Policy::park;
  if (kSanitized && bdsm::t21::elastic(c.policy)) c.straggle = 0.5;  // test_t21.cpp's pool_candidate
  return c;
}

/// Scene i's FP mode, segmentation and audits.
RunConfig random_config(std::uint64_t i, std::uint64_t seed, bool keys, const char* precision) {
  RunConfig cfg;
  cfg.scene = keys ? "t4_keys" : "t4";
  cfg.length = kSanitized ? Length::tsan : Length::quick;  // the report's word: its samples are the scene's
  cfg.precision = precision;
  cfg.seed = seed;
  cfg.ftz = i % 3 != 1;
  constexpr int kBlocks[] = {0, 32, 128, 7, 1024, 1};  // 0: drawn per block (1-1024)
  cfg.segmentation = Segmentation{kBlocks[(i / 2) % 6], i % 4 != 0};
  cfg.audits = i % 5 == 2 ? Audits::alternate : Audits::drawn;
  return cfg;
}

/// `count` random scenes from seed0 on, with keys or without, in lockstep, and one more if they split no two
/// banks of one plan and should (the file comment); then the case's coverage.
template <class T>
void random_runs(int count, std::uint64_t seed0, bool keys) {
  const int one = bdsmtest::pool::env_int("BDSM_T21_RANDOM_SEED", -1);
  const int max_p = random_max_p();
  const bool nightly = all_scenes() >= 1000;
  JobCoverage jobs;
  RandomCoverage scenes;
  std::int64_t fast_efforts = 0;
  std::int64_t strikes = 0;
  int runs = 0;
  const auto lacks_two_split = [&] {
    return one < 0 && !keys && count >= 15 && scenes.plans_with_two_split_banks == 0;
  };
  for (std::uint64_t i = 0; i < 5000 && (runs < count || lacks_two_split()); ++i) {
    if (one >= 0 && i != static_cast<std::uint64_t>(one)) {
      if (i > static_cast<std::uint64_t>(one)) break;
      continue;
    }
    if (runs < count) REQUIRE(scenes.refused <= std::max(4, count / 4));  // T4's own allowance is a fifth
    RandomSpec spec;
    spec.seed = seed0 + i;
    spec.fs = rate_of(spec.seed, keys);
    spec.samples = nightly ? 12000 : kSanitized && !keys ? 1200 : 2400;
    spec.keys = keys;
    // 1. The reference, T4's scene as T4 builds it; a topology prepare() refuses gives way.
    std::unique_ptr<Scene<T>> reference = RandomScene<T>::build(spec, nullptr);
    if (reference == nullptr) {
      ++scenes.refused;
      continue;
    }
    // 2. The candidate: the same scene with a job path and the plan's optional forms drawn.
    spec.asks.participants = bdsm::t21::kSceneParticipants;
    spec.asks.forms = i % 4 != 3;
    if (runs >= count) {  // the count is run: on to a scene that splits two banks
      RandomCoverage found;
      RandomScene<T>::build(spec, &found).reset();
      if (found.plans_with_two_split_banks == 0) continue;
    }
    const CandidateSpec c = random_candidate(i, spec.seed, max_p);
    const RunReport r = bdsm::t21::run_lockstep<T>(
        [&reference]() -> std::unique_ptr<bdsm::t21::Stepper<T>> {
          return std::make_unique<bdsm::t21::ReferenceStepper<T>>(std::move(reference));
        },
        bdsm::t21::candidate_of<T>([&spec, &scenes] { return RandomScene<T>::build(spec, &scenes); }, c,
                                   &jobs),
        random_config(i, i, keys, bdsm::t21::precision_name<T>()));
    INFO("alone: BDSM_T21_RANDOM_SEED=" << i << " BDSM_T21_RANDOM_SCENES=" << all_scenes()
                                        << " BDSM_T21_MAX_P=" << max_p << " (" << spec.samples
                                        << " samples)");
    bdsm::t21::check_run("t21-random", r);
    fast_efforts += r.taken.of(EventKind::fast_bank_effort) + r.taken.of(EventKind::fast_string_effort);
    strikes += r.taken.of(EventKind::strike);
    ++runs;
    if (one >= 0) return;
  }
  std::printf(
      "[t21-random] %s, %s: %d scenes (%d refused), %lld jobs (%lld audited), %lld samples, %lld efforts "
      "staged (%lld on fast clusters), %lld strikes, caps 0x%x; threaded runs %d (%d with a worker in a "
      "job), "
      "worker units %lld, straggler holds %lld (units after one %lld); %d junctions, %d contacts closed for "
      "%lld samples, %d pieces on no row, %d elements, %d split banks (%d plans with two), %d strings as "
      "units, %d split, %d keys (%d damped) running for %lld samples, in %lld of them two or more as units, "
      "%lld samples with a missed solve, at most %d host solves (%lld samples over P_max)\n",
      keys ? "T4 with keys" : "T4", bdsm::t21::precision_name<T>(), runs, scenes.refused,
      static_cast<long long>(jobs.jobs), static_cast<long long>(jobs.audited_jobs),
      static_cast<long long>(jobs.samples), static_cast<long long>(jobs.staged),
      static_cast<long long>(fast_efforts), static_cast<long long>(strikes), jobs.caps, jobs.threaded_runs,
      jobs.threaded_runs_with_workers, static_cast<long long>(jobs.worker_units),
      static_cast<long long>(jobs.straggles), static_cast<long long>(jobs.straggler_units), scenes.junctions,
      scenes.contacts, static_cast<long long>(scenes.contact_steps), scenes.off_row_pieces, scenes.elements,
      scenes.split_banks, scenes.plans_with_two_split_banks, scenes.unit_strings, scenes.split_strings,
      scenes.keys, scenes.damped_keys, static_cast<long long>(scenes.group_runs),
      static_cast<long long>(scenes.unit_run_steps), static_cast<long long>(scenes.failed_steps),
      scenes.max_solves, static_cast<long long>(scenes.many_solve_steps));
  CHECK(runs >= count);
  CHECK(jobs.straggler_units == 0);  // a straggler claims nothing of a job it was held in
  CHECK(jobs.staged > 0);
  if (max_p > 1 && runs >= 8) {
    CHECK(2 * jobs.threaded_runs_with_workers >= jobs.threaded_runs);
    CHECK(jobs.worker_units > 0);
  }
  if (keys && runs >= 3) {
    CHECK(strikes > 0);
    CHECK(scenes.group_runs > 0);
    CHECK(scenes.damped_keys > 0);
    CHECK(fast_efforts > 0);
    if (runs >= 10) CHECK(scenes.unit_run_steps > 0);
  }
  if (!keys && runs >= 7) {  // what T21's library has none or little of
    CHECK(scenes.junctions > 0);
    CHECK(scenes.contact_steps > 0);
    CHECK(scenes.off_row_pieces > 0);
    CHECK(scenes.elements > 0);
    CHECK(scenes.split_banks > 0);
    CHECK(scenes.unit_strings > 0);
    CHECK(scenes.split_strings > 0);
    if (count >= 15) CHECK(scenes.plans_with_two_split_banks > 0);
  }
}

}  // namespace

// Claim: T4's random clusters give the serial step's bits, every sample and at the end, through jobs of 1-32
// samples on the test pool at each P of 2 .. BDSM_T21_MAX_P (8; 4 under ThreadSanitizer) by turns, whatever
// is split in their plans, whatever policy the pool runs, each job at a cap of its own; no race
// (ThreadSanitizer, in the tsan label), no hang (the candidate's watchdog). Method: run_lockstep against the
// scene stepped as T4 steps it. Exact bits, no tolerance.
TEST_CASE("t21 random: T4's scenes through jobs on threads, double", "[t21][random][tsan]") {
  random_runs<double>(std::max(1, all_scenes() / 2), 0x6a0b0000ULL, false);
}
TEST_CASE("t21 random: T4's scenes through jobs on threads, float", "[t21][random][tsan]") {
  random_runs<float>(std::max(1, all_scenes() / 4), 0x6a0c0000ULL, false);
}

// Claim: the same with one to three sub-stepped piano keys on each scene, struck, restruck and damped, at
// 44.1, 48 or 96 kHz: their groups run as units of the jobs where two or more run, on the driver where one
// does; the known efforts on their hammers and fast strings go through the host's input log, each to its
// sample. Method and tolerance: the same.
TEST_CASE("t21 random: T4's scenes with sub-stepped keys through jobs on threads, double",
          "[t21][random][substep][tsan]") {
  random_runs<double>(std::max(1, 3 * all_scenes() / 20), 0x6a0d0000ULL, true);
}
TEST_CASE("t21 random: T4's scenes with sub-stepped keys through jobs on threads, float",
          "[t21][random][substep][tsan]") {
  random_runs<float>(std::max(1, all_scenes() / 10), 0x6a0e0000ULL, true);
}
