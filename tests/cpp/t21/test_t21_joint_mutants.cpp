// The job protocol's mutants on real clusters (the P3 plan, P3.5: "M7, M8 and M9 on these scenes, and M22
// on the claim-order scene"; scripts/mutants): each case runs a joint scene (joint.hpp: several clusters in
// one job, each against its serial twin) in the configuration its mutant must fail, and passes on the real
// headers (this binary, test_t21_joint_mutants, in the tsan label). scripts/mutants/run.sh builds
// mutant_NAME_joint from this file against NAME.patch's rt/job.hpp and runs the case named for it. The same
// five patches also have their checks on the synthetic job (test_mutants.cpp); here the units are the
// clusters' and the assemblies' own.
//
//   tag      what the mutant breaks                            where it must fail
//   [M7]     the counts of units done shared by the clusters   SpinWait, P = 2 to min(4, the cores), in a
//   [M8]     a sub-block claim without the job's scope         plain build and under ThreadSanitizer: a
//   [M9]     run() returning before the sub-block units end    cluster's bits, a clock short when run()
//                                                              returned, a race, or the watchdog
//   [M22a]   a trailing unit claimable before its driver, and  the real headers refuse that order; built
//            the plan's refusal of that order removed          anyway: outputs from another job's captures
//                                                              at P = 1 ([serial]), the watchdog under
//                                                              SpinWait, every worker dropped ([spin])
//   [M22b]   a driver that claims another cluster's trailing   the watchdog: the two drivers steered onto
//            unit while it waits                               two workers, each then waiting inside the
//                                                              trailing unit of the other
//
// Every run prints its members' reports on lines starting "[t21-mut]", as test_t21_mutants.cpp's; a failing
// one first says what the candidate saw, or the first difference, which the runner's table keeps. The
// threaded cases skip under AddressSanitizer, as test_t21_mutants.cpp's; the serial half of M22a runs
// everywhere.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/joint.hpp"
#include "test_pool.hpp"

namespace {

using bdsm::t21::Audits;
using bdsm::t21::CandidateSpec;
using bdsm::t21::Echo;
using bdsm::t21::JointCoverage;
using bdsm::t21::JointReport;
using bdsm::t21::JointScene;
using bdsm::t21::Length;
using bdsm::t21::Policy;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::Segmentation;

/// One run of joint scene `name` in double with candidate c, its jobs cut to `block` samples at most (0: the
/// driver's own draws): the reports printed, the coverage added to cov.
JointReport run(const char* name, Length length, const CandidateSpec& c, int block, JointCoverage& cov) {
  const JointScene* const s = bdsm::t21::joint_scene(name);
  if (s == nullptr) FAIL("no joint scene " << name);
  RunConfig cfg;
  cfg.length = length;
  cfg.precision = "double";
  cfg.seed = 3 + c.seed;
  cfg.ftz = false;
  cfg.segmentation = Segmentation{block, true};
  cfg.audits = Audits::drawn;
  const JointReport r = bdsm::t21::run_joint<double>(*s, length, 1, c, cfg, &cov);
  if (!r.ok)
    std::printf("[t21-mut] scene=%s P=%d policy=%s: FAILED; %s\n", name, c.participants,
                bdsm::t21::policy_name(c.policy), r.failure.c_str());
  for (const RunReport& l : r.lanes) std::printf("[t21-mut] %s\n", l.summary().c_str());
  std::fflush(stdout);
  return r;
}

/// AddressSanitizer's Debug build: the threaded cases skip there (test_t21_mutants.cpp says why).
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

/// Skips the calling case under AddressSanitizer, and with fewer than `cores` cores.
void skip_without(int cores) {
  if (kAddressSanitizer)
    SKIP("AddressSanitizer: test_t21_joint's cases run this code; the mutants run in dev and tsan");
  if (bdsmtest::pool::max_spin_p() < cores)
    SKIP("fewer than " << cores << " cores for spinning participants");
}

/// The participant counts of the threaded checks: 2 and min(4, the cores).
std::vector<int> threaded_ps() {
  std::vector<int> ps = {2};
  if (const int top = std::min(4, bdsmtest::pool::max_spin_p()); top > 2) ps.push_back(top);
  return ps;
}

}  // namespace

// Claim: with workers driving the claimable clusters, running whole ones and trailing outputs, each member's
// bits are its serial twin's and its clock is up to date when run() returns. Method: the claim order's scene
// (two claimed drivers, two trailing units) and four clusters (one claimed driver, two whole clusters), short
// jobs under SpinWait at P = 2 and min(4, the cores), at the TSan cut.
TEST_CASE("t21 joint mutants: M7's, M8's and M9's checks, workers driving clusters under SpinWait at P >= 2",
          "[t21][joint][mutant][M7][M8][M9][tsan]") {
  skip_without(2);
  JointCoverage cov;
  for (const int p : threaded_ps())
    for (const char* scene : {"claim_order", "four_clusters"}) {
      CandidateSpec c;
      c.policy = Policy::spin;
      c.participants = p;
      c.seed = 71 + static_cast<std::uint64_t>(p);
      INFO(scene << ", P = " << p);
      CHECK(run(scene, Length::tsan, c, 7, cov).ok);
    }
  CHECK(cov.drivers_on_workers + cov.wholes_on_workers > 0);
}

// Claim: a trailing unit listed before its driver is refused (rule R8c); were it not, its output must still
// be its own job's (rule R8b, a trailing unit claimable only after its driver). Method: the claim order's
// scene with an echo per cluster listed first, by the serial executor.
TEST_CASE("t21 joint mutants: M22a's check, a trailing unit listed before its driver at P = 1",
          "[t21][joint][mutant][M22a][serial]") {
  JointCoverage cov;
  CandidateSpec c;
  c.policy = Policy::serial_sync;
  CHECK(run("claim_order", Length::tsan, c, 7, cov).ok);  // the control: no echo, the job's own order
  c.echo = Echo::first;
  const JointReport r = run("claim_order", Length::tsan, c, 7, cov);
  CHECK((r.ok || r.failure.find("the job of several clusters was refused") != std::string::npos));
}

// Claim: the same under SpinWait with every worker dropped: refused, or it must not hang. Participant 0 is
// then alone with every unit, and one that took a trailing unit first would wait in it for a driver nobody
// runs.
TEST_CASE("t21 joint mutants: M22a's check, a trailing unit listed before its driver, every worker dropped",
          "[t21][joint][mutant][M22a][spin][tsan]") {
  skip_without(2);
  JointCoverage cov;
  CandidateSpec c;
  c.policy = Policy::spin;
  c.participants = threaded_ps().back();
  c.drop_workers = true;
  c.seed = 72;
  CHECK(run("claim_order", Length::tsan, c, 7, cov).ok);  // the control
  CHECK(cov.jobs.skips > 0);
  c.echo = Echo::first;
  const JointReport r = run("claim_order", Length::tsan, c, 7, cov);
  CHECK((r.ok || r.failure.find("the job of several clusters was refused") != std::string::npos));
}

// Claim: two claimed drivers on two workers while nobody has taken their trailing units (a free worker passes
// over them) end their steps: a driver that waits never takes another cluster's trailing unit (rule R8a), in
// which each would wait for the other. Method: the claim order's scene under the hooked spin policy at P = 3,
// its trailing units passed over by the workers (units 1 and 3 of the plan's order: driver, its trailing
// unit, twice), many short jobs, both drivers on workers in some.
TEST_CASE("t21 joint mutants: M22b's check, the claimed drivers on two workers",
          "[t21][joint][mutant][M22b][tsan]") {
  skip_without(3);
  JointCoverage cov;
  CandidateSpec c;
  c.policy = Policy::hooked_spin;
  c.participants = 3;
  c.pass_over_subblocks = 0b1010;
  for (std::uint64_t seed = 73; seed < 76; ++seed) {
    c.seed = seed;
    CHECK(run("claim_order", Length::tsan, c, 7, cov).ok);
  }
  CHECK(cov.workers_drove_all > 0);
}
