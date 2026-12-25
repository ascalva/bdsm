// P3.3's to P3.5's mutants' checks (the P3 plan, "Mutants"; scripts/mutants): each case runs Leg A's
// lockstep (driver.hpp, candidates.hpp) where the plan expects its mutant to be caught, at its first
// divergent sample and quantity, and passes on the real headers (this binary, test_t21_mutants, in the
// tsan label). scripts/mutants/run.sh builds mutant_NAME from this file against NAME.patch's headers
// and runs the case named for it: it must fail (or, for the mutants of code both paths call, pass:
// Leg B catches those, scripts/level0/run.sh). The protocol's mutants on several clusters in one job
// (M7 to M9, M22) are checked by test_t21_joint_mutants.cpp.
//
//   tag      what the mutant breaks                                  where it must fail
//   [M1]     R0H summed in per-participant partials, the free        Leg A at P >= 2; P = 1 passes ([M1p1])
//            phase's units the plan's pieces
//   [M2]     the audited boundary terms folded in arrival order      Leg A on audited samples at P >= 2
//   [M3]     workers without the caller's floating-point control     Leg A at P >= 2, the subnormal scene in
//                                                                    double under flush-to-zero; IEEE passes
//   [M4]     a missing join after the free phase                     ThreadSanitizer under SpinWait; Leg A
//                                                                    with delays (the hooked spin policy)
//   [M11]    a cluster scratch array shared by two participants'     ThreadSanitizer under SpinWait; Leg A
//            units                                                   at P >= 2
//   [M12a]   the catch between X6 and A6's commit                    Leg A at every P: the sub-stepped keys
//   [M12b]   at_sample_begin after X0's host updates                 Leg A at every P: the retune's ticks
//   [M13]    an input added a sample late                            Leg A at every P: the efforts' scene
//   [M15]    a plan-fixed split of a row's R0H chain                 Leg A at every P, P = 1 included
//   [M16]    the audited boundary fold in reverse string order       Leg A at every P, audited samples
//   [M18]    boundary_audit's gross fmadd split (both paths)         passes Leg A; Leg B fails
//   [M19]    string_reaction_step's fmadd split (both paths)         passes Leg A; Leg B fails
//   [M10]    a pass's runs folded into R0H in the order their        Leg A at P >= 2: chords whose keys
//            units finished, not in key order                        share a row; P = 1 passes ([M10p1])
//   [M17]    a port's chain summed over two halves of the modes      Leg A at every P, P = 1 included
//            (a split board's port ranges)
//   [M20]    a split board's port ranges started before its mode     ThreadSanitizer under SpinWait; Leg A
//            ranges are counted (the apply's)                        with delays (the hooked spin policy)
//   [M21]    the trailing output unit reads the live board, not      Leg A at every P: the wired key's
//            its sample's capture                                    outputs; ThreadSanitizer at P >= 2
//   [M23]    a split string's port-range units skip its segment's    Leg A at every P: strings with lanes of
//            padding                                                 -0, under flush-to-zero
//   [M24]    a split string's fused apply takes the free increment   Leg A at every P: plain jobs' second
//            from dv, which a precomputed free pass did not store    sample
//
// Every run prints its report on a line starting "[t21-mut]"; a failing one names its first difference
// (records.hpp's describe: sample, quantity, index, both values in hex), which the runner's table keeps.
// The threaded checks (the tsan label) skip under AddressSanitizer (skip_under_asan); the cases at
// P = 1 run in every build.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/scenes.hpp"
#include "test_pool.hpp"

namespace {

using bdsm::t21::Audits;
using bdsm::t21::CandidateSpec;
using bdsm::t21::Length;
using bdsm::t21::Policy;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::SceneEntry;
using bdsm::t21::Segmentation;

/// The library's scene called `name`, in double (the test fails if there is none).
const SceneEntry<double>& entry(std::string_view name) {
  for (const SceneEntry<double>& e : bdsm::t21::library<double>())
    if (name == e.name) return e;
  FAIL("no scene " << name);
  return bdsm::t21::library<double>().front();
}

/// One run: scene at its TSan cut (the mutants' checks stay short), double, a candidate of `policy` at
/// P participants, FP mode ftz, audits, the preferred owners redrawn or not; its report printed.
RunReport run(const char* scene, Policy policy, int p, bool ftz, Audits audits, bool redraw,
              double delay_inside = -1.0) {
  const SceneEntry<double>& e = entry(scene);
  CandidateSpec c;
  c.policy = policy;
  c.participants = p;
  c.redraw_maps = redraw;
  c.seed = 11 + static_cast<std::uint64_t>(p);
  RunConfig cfg;
  cfg.scene = scene;
  cfg.length = Length::tsan;
  cfg.precision = "double";
  cfg.seed = 3;
  cfg.ftz = ftz;
  cfg.segmentation = Segmentation{0, true};
  cfg.audits = audits;
  bdsm::t21::StepperFactory<double> cand = bdsm::t21::candidate_of(e, Length::tsan, 1, c, nullptr);
  if (delay_inside >= 0.0) {
    // The hooked spin policy with long delays inside units and nothing else: a late unit, a stale read.
    cand = [&e, c, delay_inside]() -> std::unique_ptr<bdsm::t21::Stepper<double>> {
      using W = bdsmtest::pool::HookedSpinWait;
      using Pool = bdsmtest::pool::TestPool<W>;
      typename Pool::Options o;
      o.workers = c.participants - 1;
      o.controls.seed = c.seed;
      o.controls.delay_inside = delay_inside;
      o.controls.delay_spins = 20000;
      return std::make_unique<bdsm::t21::JobStepper<double, Pool, W>>(e.build(Length::tsan, 1),
                                                                      std::make_unique<Pool>(o), c, nullptr);
    };
  }
  const RunReport r = bdsm::t21::run_lockstep<double>(bdsm::t21::reference_of(e, Length::tsan, 1), cand, cfg);
  std::printf("[t21-mut] %s\n", r.summary().c_str());
  return r;
}

/// AddressSanitizer's Debug build (the asan preset). The threaded checks below skip there: each is Leg
/// A's lockstep on the real headers in the configuration its mutant needs, which test_t21's cases
/// already run under ASan, and ctest runs them alone (RUN_SERIAL): 207 s of the asan job here
/// (2026-12-20). The mutants themselves are built and run in the dev and tsan builds
/// (scripts/mutants/run.sh), where these checks run in full.
constexpr bool kAddressSanitizer =
#if defined(__SANITIZE_ADDRESS__)
    true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif

/// Skips the calling threaded check under AddressSanitizer (kAddressSanitizer).
void skip_under_asan() {
  if (kAddressSanitizer)
    SKIP("AddressSanitizer: test_t21's cases run this code; the mutants run in dev and tsan");
}

/// The participant counts of the threaded checks: 2 and min(4, the cores) under a spinning policy.
std::vector<int> threaded_ps() {
  const int top = std::min(4, bdsmtest::pool::max_spin_p());
  std::vector<int> ps;
  if (top >= 2) ps.push_back(2);
  if (top > 2) ps.push_back(top);
  return ps;
}

}  // namespace

// Claims (each: Leg A's 0 differences on the real headers; its mutant fails it). Method: run_lockstep
// at the TSan cut, in double; each case's configurations are those the plan names for its mutant.

TEST_CASE("t21 mutants: M1's check, typical at P >= 2", "[t21][mutant][M1][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps())
    for (const char* scene : {"typical", "typical_rows"}) {
      INFO(scene << ", P = " << p);
      CHECK(run(scene, Policy::spin, p, false, Audits::drawn, false).ok);
    }
}
TEST_CASE("t21 mutants: M1's control, typical at P = 1 (the serial executor, LPT's maps)",
          "[t21][mutant][M1p1]") {
  CHECK(run("typical", Policy::serial_sync, 1, false, Audits::drawn, false).ok);
}
TEST_CASE("t21 mutants: M2's check, typical_rows audited at P >= 2", "[t21][mutant][M2][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical_rows", Policy::spin, p, false, Audits::audited, false).ok);
  }
}
TEST_CASE("t21 mutants: M2's control, typical_rows audited at P = 1 (LPT's maps)", "[t21][mutant][M2p1]") {
  CHECK(run("typical_rows", Policy::serial_sync, 1, false, Audits::audited, false).ok);
}
TEST_CASE("t21 mutants: M3's check, the subnormal scene under flush-to-zero at P >= 2",
          "[t21][mutant][M3][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("subnormal", Policy::spin, p, true, Audits::drawn, true).ok);
  }
}
TEST_CASE("t21 mutants: M3's control, the subnormal scene with an IEEE caller at P >= 2",
          "[t21][mutant][M3ieee][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("subnormal", Policy::spin, p, false, Audits::drawn, true).ok);
  }
}
TEST_CASE("t21 mutants: M4's and M11's checks, typical under SpinWait at P >= 2",
          "[t21][mutant][M4][M11][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical", Policy::spin, p, false, Audits::drawn, true).ok);
  }
}
TEST_CASE("t21 mutants: M4's check with delays, typical under the hooked spin policy at P >= 2",
          "[t21][mutant][M4delays][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical", Policy::hooked_spin, p, false, Audits::drawn, true, 0.5).ok);
  }
}
TEST_CASE("t21 mutants: M12's checks, the sub-stepped keys and the retune at P = 1",
          "[t21][mutant][M12a][M12b]") {
  for (const char* scene : {"top_chord_ff_2", "damped_key_89_k2", "retune"}) {
    INFO(scene);
    CHECK(run(scene, Policy::serial_sync, 1, false, Audits::drawn, true).ok);
  }
}
TEST_CASE("t21 mutants: M13's check, typical_efforts at P = 1", "[t21][mutant][M13]") {
  CHECK(run("typical_efforts", Policy::serial_sync, 1, false, Audits::drawn, true).ok);
}
TEST_CASE("t21 mutants: M15's and M16's checks, typical at P = 1 and P >= 2",
          "[t21][mutant][M15][M16][tsan]") {
  skip_under_asan();
  CHECK(run("typical", Policy::serial_sync, 1, false, Audits::alternate, true).ok);
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical", Policy::spin, p, true, Audits::alternate, true).ok);
  }
}
// M18's line (boundary_audit's gross term) runs for every string on every audited sample; M19's
// (string_reaction_step's -w Rbar onto the string's host row) for every string on a row, but changes
// bits only where |w| != 1 (with |w| = 1 the product is exact, so the fused and the split forms
// agree): the damped keys and the retune scene, whose Leg B digests are the ones M19 changes, not the
// typical, wired and proxy scenes, whose strings have weight 1. So each runs where its mutant changes
// the serial step's bits.
TEST_CASE(
    "t21 mutants: M18's and M19's Leg A, where each changes the serial step, P = 1 and P >= 2 (they pass)",
    "[t21][mutant][M18][M19][tsan]") {
  skip_under_asan();
  for (const char* scene : {"typical", "wired", "proxy_8", "damped_key_89_k2", "retune"}) {
    INFO(scene);
    CHECK(run(scene, Policy::serial_sync, 1, false, Audits::alternate, true).ok);
    for (const int p : threaded_ps()) {
      INFO("P = " << p);
      CHECK(run(scene, Policy::spin, p, true, Audits::alternate, true).ok);
    }
  }
}
// M10's scenes: the top octave's chords, whose keys sit in one or two bridge segments, so that several
// sub-stepped groups' strings share a host row and their relations' order is that row's sum.
TEST_CASE("t21 mutants: M10's check, chords of sub-stepped keys at P >= 2", "[t21][mutant][M10][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps())
    for (const char* scene : {"top_chord_ff_2", "top_chord_ff_5"}) {
      INFO(scene << ", P = " << p);
      CHECK(run(scene, Policy::spin, p, false, Audits::drawn, false).ok);
    }
}
TEST_CASE("t21 mutants: M10's control, its check's chords at P = 1 (LPT's maps)", "[t21][mutant][M10p1]") {
  for (const char* scene : {"top_chord_ff_2", "top_chord_ff_5"}) {
    INFO(scene);
    CHECK(run(scene, Policy::serial_sync, 1, false, Audits::drawn, false).ok);
  }
}
TEST_CASE("t21 mutants: M17's check, split boards at P = 1", "[t21][mutant][M17]") {
  for (const char* scene : {"typical_ranges", "wired_ranges", "large_bank"}) {
    INFO(scene);
    CHECK(run(scene, Policy::serial_sync, 1, false, Audits::drawn, true).ok);
  }
}
TEST_CASE("t21 mutants: M20's check, a split board under SpinWait at P >= 2", "[t21][mutant][M20][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical_ranges", Policy::spin, p, false, Audits::plain, true).ok);
  }
}
TEST_CASE("t21 mutants: M20's check with delays, a split board under the hooked spin policy at P >= 2",
          "[t21][mutant][M20delays][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical_ranges", Policy::hooked_spin, p, false, Audits::plain, true, 0.5).ok);
  }
}
TEST_CASE("t21 mutants: M21's check, the wired key's trailing outputs at P = 1", "[t21][mutant][M21]") {
  CHECK(run("wired_key", Policy::serial_sync, 1, false, Audits::alternate, true).ok);
}
TEST_CASE("t21 mutants: M21's check, the wired key's trailing outputs at P >= 2",
          "[t21][mutant][M21threads][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("wired_key", Policy::spin, p, false, Audits::alternate, true).ok);
  }
}
// M23 and M24 are job-only code, wrong at every participant count: one serial run catches each. Plain jobs,
// whose applies run split: an audited one runs a split string's apply whole, in its first unit, so only the
// half of M23 in the free pass would act there.
TEST_CASE("t21 mutants: M23's check, split strings with lanes of -0 under flush-to-zero at P = 1",
          "[t21][mutant][M23]") {
  CHECK(run("subnormal_split", Policy::serial_sync, 1, true, Audits::plain, true).ok);
}
TEST_CASE("t21 mutants: M23's check, split strings with lanes of -0 under flush-to-zero at P >= 2",
          "[t21][mutant][M23threads][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("subnormal_split", Policy::spin, p, true, Audits::plain, true).ok);
  }
}
TEST_CASE("t21 mutants: M24's check, typical's strings split at P = 1", "[t21][mutant][M24]") {
  CHECK(run("typical_split", Policy::serial_sync, 1, false, Audits::plain, true).ok);
}
TEST_CASE("t21 mutants: M24's check, typical's strings split at P >= 2", "[t21][mutant][M24threads][tsan]") {
  skip_under_asan();
  for (const int p : threaded_ps()) {
    INFO("P = " << p);
    CHECK(run("typical_split", Policy::spin, p, false, Audits::plain, true).ok);
  }
}
