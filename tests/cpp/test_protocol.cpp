// The job plan (core/include/bdsm/rt/job.hpp; ADR-0003 5.2 with its protocol note of 2026-12-19; the
// P3 plan, P3.2), the API tier: validation written with the code, a misuse fuzz, one check.
// - The plan builder's refusals: every rule the plan checks when it is built, R8c's claim order
//   among them (a trailing unit before its driver), each refused and leaving a built plan as it was.
// - required_bytes is exact, and a plan sized by a shape that bounds its spec fits (a shape's bytes
//   never shrink as a count grows); unbind and reset forget the executor after its quiesce, and reset
//   the plan too, reading nothing of its arena; the ticket and tick limits (the generations spent, a
//   driver step beyond its phase bound, R10's job crossing a tick); the preference maps' refusals (a
//   map missing or repeating a unit) and their order at P = 1.
// - The synthetic job (job_fixture.hpp: three per-sample clusters, two of them driven by claimed
//   drivers, trailing units, a voice, a data-dependent pass count, all three scopes) gives its serial
//   twin's bits at every participant count, under SerialSync, SpinWait at P = 1 and SpinHarness's
//   threads; no continuing part runs off its unit's holder (the sample scope).
// - R9: workers run the caller's floating-point control and restore their own.
// - Rebinding while a worker is still inside fn (an executor whose quiesce did not wait) is refused
//   in debug builds. A used plan bound to a fresh executor, whose generations start again, runs its
//   twin's bits, its claim, release and captured words zeroed by the bind (read there: a stale captured
//   word shows in the bits only when a worker claims a trailing unit before participant 0's first
//   store): the serial executor, and from one SpinHarness to a fresh one.
// - Participant 0 comes back for every sub-block unit it passed over, while workers drive and leave
//   (a policy that passes over claims and leaves at random).
// - The counts across their 2^32 wrap (seeded near it through JobPlanTestAccess): the twin's bits at
//   P = 1 (the serial executor, SpinWait) and with SpinHarness's threads at P = 2 and 4.
// - R12 through the plan: run() called from inside one of its jobs is refused before it writes
//   anything (the serial executor with SerialSync and SpinWait; threads at P = 2 once the worker's
//   sub-block count is not zero): the twin's bits, and a fault recorded before the call reported.
// - The misuse fuzz: random begin_block, end_block and run with caps and lengths in and out of range,
//   calls to run() from inside jobs, preference maps valid and broken, strikes between jobs,
//   rebinding and a re-init with a null hook; each refusal as documented and leaving the state as it
//   was, every job that runs its serial twin's bits; no crash and no hang.
// Every case whose jobs can spin (SpinWait, or a policy that spins) runs under the watchdog
// (watchdog.hpp), which reports a hang with the executor's state instead of waiting for ctest's
// TIMEOUT. Cases tagged [tsan] run threads: in the tsan label, RUN_SERIAL.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "coverage_loop.hpp"
#include "job_check.hpp"
#include "job_fixture.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::rt::ClaimScope;
using bdsm::rt::ClusterSpec;
using bdsm::rt::JobPlan;
using bdsm::rt::JobSpec;
using bdsm::rt::PhaseRole;
using bdsm::rt::PhaseSpec;
using bdsm::rt::SerialExecutor;
using bdsm::rt::SerialSync;
using bdsm::rt::SpinWait;
using bdsm::rt::SubBlockKind;
using bdsm::rt::SubBlockSpec;
using bdsm::rt::TableSpec;
using bdsm::rt::UnitSpec;
using bdsmtest::Watchdog;
using bdsmtest::job::Shape;
using bdsmtest::job::SpinHarness;
using bdsmtest::job::SynthJob;

int env_int(const char* name, int fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' ? std::atoi(v) : fallback;
}

// ---- A minimal plan for the builder's refusals and the map order --------------------------------

// The units in the order they ran (a fixed buffer: unit functions are nonblocking).
struct Order {
  std::uint32_t ran[4096] = {};
  int participant[4096] = {};
  std::size_t count = 0;
};
void order_unit(void* ctx, std::uint32_t u, int participant) noexcept BDSM_NONBLOCKING {
  auto& o = *static_cast<Order*>(ctx);
  if (o.count < std::size(o.ran)) {
    o.ran[o.count] = u;
    o.participant[o.count] = participant;
    ++o.count;
  }
}
int one_phase(void* /*ctx*/, int /*sample*/, int stage, int /*participant*/) noexcept BDSM_NONBLOCKING {
  return stage == 0 ? 0 : bdsm::rt::kSampleEnd;
}
void plain_fn(void* /*ctx*/, int /*samples*/, int /*participant*/) noexcept BDSM_NONBLOCKING {}
void trail_fn(void* /*ctx*/, int /*sample*/, int /*participant*/) noexcept BDSM_NONBLOCKING {}

// A valid spec to break one rule at a time: three clusters (rows 6, 4 and 4), each a row table, a
// sample-scope table opened and continued; claimable drivers for 1 and 2 with trailing units after
// them; a plain unit and a trailing unit of cluster 0.
// (std::array where a test writes an element of a copy: GCC's -Wnull-dereference cannot rule out
// an empty vector's null data there.)
struct Base {
  Order order;
  std::array<UnitSpec, 6> rows6{{{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}}};
  std::array<UnitSpec, 2> rows4{{{0, 2}, {2, 4}}};
  std::array<UnitSpec, 3> sample3{{{0, 1}, {1, 2}, {2, 3}}};
  std::array<TableSpec, 2> tables0{}, tables1{};
  std::array<PhaseSpec, 3> phases0{}, phases1{};
  std::array<ClusterSpec, 3> clusters{};
  std::array<SubBlockSpec, 6> subblocks{};
  JobSpec spec;
  Base() {
    tables0 = {{{ClaimScope::phase, rows6}, {ClaimScope::sample, sample3}}};
    tables1 = {{{ClaimScope::phase, rows4}, {ClaimScope::sample, sample3}}};
    phases0 = {{{0, &order_unit, &order, PhaseRole::claims},
                {1, &order_unit, &order, PhaseRole::claims},
                {1, &order_unit, &order, PhaseRole::continues}}};
    phases1 = phases0;
    clusters = {{{&one_phase, nullptr, 6, 3, tables0, phases0},
                 {&one_phase, nullptr, 4, 3, tables1, phases1},
                 {&one_phase, nullptr, 4, 3, tables1, phases1}}};
    subblocks = {{{SubBlockKind::driver, 1, nullptr, nullptr, nullptr},
                  {SubBlockKind::trailing, 1, nullptr, &trail_fn, nullptr},
                  {SubBlockKind::driver, 2, nullptr, nullptr, nullptr},
                  {SubBlockKind::trailing, 2, nullptr, &trail_fn, nullptr},
                  {SubBlockKind::plain, 0, &plain_fn, nullptr, nullptr},
                  {SubBlockKind::trailing, 0, nullptr, &trail_fn, nullptr}}};
    spec = {4, clusters, subblocks};
  }
  // The sub-block units as a vector (for the cases that add or remove one).
  std::vector<SubBlockSpec> subblock_vector() const { return {subblocks.begin(), subblocks.end()}; }
  // The spec with its arrays re-pointed (after a test edits a copy of them).
  JobSpec with(std::span<const ClusterSpec> c, std::span<const SubBlockSpec> s,
               int max_participants = 4) const {
    return {max_participants, c, s};
  }
};

Status build(const JobSpec& spec) {
  bdsm::HeapArena arena(JobPlan::required_bytes(spec) + 4096);
  JobPlan plan;
  return plan.init(arena, spec);
}

using bdsmtest::job::Twin;  // the serial twin (job_check.hpp)

/// A watchdog for a case whose jobs can spin: its report has the harness's state, or says the
/// serial executor ran them (participant 0 alone), and the job's protocol words when given.
Watchdog watch(const char* what, const SpinHarness* harness = nullptr, const SynthJob* job = nullptr) {
  return Watchdog(what, [harness, job](std::FILE* f) {
    if (harness != nullptr) {
      harness->dump(f);
    } else {
      std::fprintf(f, "the serial executor: participant 0 alone\n");
    }
    if (job != nullptr) job->dump(f);
  });
}

}  // namespace

TEST_CASE("the plan builder refuses a spec that breaks the plan's rules, leaving a built plan as it was",
          "[protocol][plan]") {
  Base b;
  REQUIRE(build(b.spec) == Status::ok);

  SECTION("the participant bound") {
    CHECK(build(b.with(b.clusters, b.subblocks, 0)) == Status::invalid_argument);
    CHECK(build(b.with(b.clusters, b.subblocks, -1)) == Status::invalid_argument);
    CHECK(build(b.with(b.clusters, b.subblocks, JobPlan::kMaxParticipants + 1)) == Status::invalid_argument);
    CHECK(build(b.with(b.clusters, b.subblocks, JobPlan::kMaxParticipants)) == Status::ok);
    CHECK(build(b.with(b.clusters, b.subblocks, 1)) == Status::ok);
  }
  SECTION("a null hook: a driver's step, a phase's function, a plain or trailing unit's") {
    auto c = b.clusters;
    c[1].step = nullptr;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    auto p = b.phases0;
    p[2].fn = nullptr;
    auto c2 = b.clusters;
    c2[0].phases = p;
    CHECK(build(b.with(c2, b.subblocks)) == Status::invalid_argument);
    auto s = b.subblocks;
    s[4].fn = nullptr;
    CHECK(build(b.with(b.clusters, s)) == Status::invalid_argument);
    s = b.subblocks;
    s[5].trail = nullptr;
    CHECK(build(b.with(b.clusters, s)) == Status::invalid_argument);
  }
  SECTION("the ticket's instance limit: max_phases_per_sample in 1 .. kMaxPhasesPerSample") {
    STATIC_REQUIRE(JobPlan::kMaxPhasesPerSample * bdsm::kControlPeriod < bdsm::rt::kMaxInstance);
    auto c = b.clusters;
    c[0].max_phases_per_sample = 0;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    c[0].max_phases_per_sample = JobPlan::kMaxPhasesPerSample + 1;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    c[0].max_phases_per_sample = JobPlan::kMaxPhasesPerSample;
    CHECK(build(b.with(c, b.subblocks)) == Status::ok);
  }
  SECTION("the kinds: at most kMaxPhaseKinds phases a cluster") {
    std::vector<PhaseSpec> many(bdsm::rt::kMaxPhaseKinds + 1,
                                PhaseSpec{0, &order_unit, &b.order, PhaseRole::claims});
    many.at(1) = {1, &order_unit, &b.order, PhaseRole::claims};  // the sample table's one opener
    auto c = b.clusters;
    c[0].phases = many;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    many.pop_back();
    c[0].phases = many;
    CHECK(build(b.with(c, b.subblocks)) == Status::ok);
  }
  SECTION("rows: within the cluster, never two units of one table on a row (R2's disjoint writes)") {
    const std::vector<UnitSpec> out{{0, 1}, {1, 7}};  // the cluster has 6 rows
    const std::vector<UnitSpec> backwards{{3, 2}};
    const std::vector<UnitSpec> overlap{{0, 3}, {2, 4}};
    // Adjacent ranges and an empty one (an idle unit owning no row) are fine, and the other table
    // names rows 0-2 again (another phase).
    const std::vector<UnitSpec> adjacent_and_empty{{0, 3}, {3, 6}, {2, 2}};
    for (const auto* units : {&out, &backwards, &overlap}) {
      auto t = b.tables0;
      t[0].units = *units;
      auto c = b.clusters;
      c[0].tables = t;
      CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    }
    auto t = b.tables0;
    t[0].units = adjacent_and_empty;
    auto c = b.clusters;
    c[0].tables = t;
    CHECK(build(b.with(c, b.subblocks)) == Status::ok);
  }
  SECTION("phases: a table in range; continues only on a sample-scope table, which one phase opens") {
    auto p = b.phases0;
    p[0].table = 2;
    auto c = b.clusters;
    c[0].phases = p;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    p = b.phases0;
    p[0].role = PhaseRole::continues;  // a phase-scope table
    c[0].phases = p;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    p = b.phases0;
    p[1].role = PhaseRole::continues;  // the sample table opened by none
    c[0].phases = p;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
    p = b.phases0;
    p[2].role = PhaseRole::claims;  // opened by two
    c[0].phases = p;
    CHECK(build(b.with(c, b.subblocks)) == Status::invalid_argument);
  }
  SECTION("the claim order (R8c): each claimable cluster's one driver, before its trailing units") {
    auto s = b.subblocks;
    std::swap(s[0], s[1]);  // cluster 1's trailing unit before its driver
    CHECK(build(b.with(b.clusters, s)) == Status::invalid_argument);
    s = b.subblocks;
    std::swap(s[3], s[5]);  // cluster 0's trailing unit may come anywhere; cluster 2's still after its driver
    CHECK(build(b.with(b.clusters, s)) == Status::ok);
    s = b.subblocks;
    s[0].cluster = 3;  // a driver for no cluster
    CHECK(build(b.with(b.clusters, s)) == Status::invalid_argument);
    auto v = b.subblock_vector();
    v.erase(v.begin() + 2);  // cluster 2 without a driver
    CHECK(build(b.with(b.clusters, v)) == Status::invalid_argument);
    v = b.subblock_vector();
    v.push_back({SubBlockKind::driver, 1, nullptr, nullptr, nullptr});  // two drivers for cluster 1
    CHECK(build(b.with(b.clusters, v)) == Status::invalid_argument);
    v = b.subblock_vector();
    v.push_back(
        {SubBlockKind::driver, 0, nullptr, nullptr, nullptr});  // the main cluster's is participant 0's
    CHECK(build(b.with(b.clusters, v)) == Status::invalid_argument);
    v = b.subblock_vector();
    v.push_back({SubBlockKind::trailing, 3, nullptr, &trail_fn, nullptr});  // no cluster 3
    CHECK(build(b.with(b.clusters, v)) == Status::invalid_argument);
  }
  SECTION("a refused spec leaves a built plan as it was") {
    SerialExecutor ex;  // outlives the plan, whose destructor quiesces it
    bdsm::HeapArena arena(2 * JobPlan::required_bytes(b.spec));
    JobPlan plan;
    REQUIRE(plan.init(arena, b.spec) == Status::ok);
    REQUIRE(plan.bind<SerialSync>(ex) == Status::ok);
    auto c = b.clusters;
    c[0].step = nullptr;
    CHECK(plan.init(arena, b.with(c, b.subblocks)) == Status::invalid_argument);
    CHECK(plan.ready());
    CHECK(plan.bound());
    REQUIRE(ex.begin_block(1, 1) == Status::ok);
    b.order.count = 0;
    CHECK(plan.run(1, 1, 0) == Status::ok);
    ex.end_block();
    // Each driver's step opens its row table's phase alone: cluster 0's six units, then clusters 1
    // and 2's two each (their drivers, run by participant 0 before the other sub-block units).
    CHECK(b.order.count == 6 + 2 + 2);
  }
  SECTION("required_bytes is exact: one byte less is out_of_memory, and the plan is not ready") {
    const std::size_t need = JobPlan::required_bytes(b.spec);
    {
      bdsm::HeapArena arena(need);
      JobPlan plan;
      CHECK(plan.init(arena, b.spec) == Status::ok);
      CHECK(arena.used() == need);
    }
    SerialExecutor ex;
    bdsm::HeapArena small(need - 1);
    JobPlan plan;
    CHECK(plan.init(small, b.spec) == Status::out_of_memory);
    CHECK_FALSE(plan.ready());
    CHECK(plan.bind<SerialSync>(ex) == Status::not_ready);
    CHECK(plan.run(1, 1, 0) == Status::not_ready);
  }
}

// Claim: a plan's bytes are its shape's (shape(spec) holds the spec's counts), every count's growth
// keeps or grows them, and a spec fits an arena sized by any shape that bounds its counts: what a
// cluster relies on when its init() carves the block its every prepare() builds the plan in. Method:
// the Base spec's shape read back count by count; each count grown by 1, 7 and 100 (the bound 1 ..
// kMaxParticipants), the bytes compared; the spec built in arenas of a bounding shape's bytes, and of
// the spec's own bytes less one granule-padded word (refused). Exact counts and bytes, no tolerance.
TEST_CASE(
    "a plan sized by a shape that bounds its spec fits, and a shape's bytes never shrink as a count grows",
    "[protocol][plan][shape]") {
  Base b;
  const JobPlan::Shape s = JobPlan::shape(b.spec);
  CHECK(s.clusters == 3);
  CHECK(s.tables == 6);
  CHECK(s.units == 6 + 3 + 2 + 3 + 2 + 3);
  CHECK(s.phases == 9);
  CHECK(s.subblocks == 6);
  CHECK(s.max_table_units == 6);
  CHECK(s.sample_units == 3);
  CHECK(s.max_participants == 4);
  const std::size_t need = JobPlan::required_bytes(s);
  CHECK(need == JobPlan::required_bytes(b.spec));
  // Each count grown alone: the bytes never shrink.
  for (const std::size_t d : {std::size_t{1}, std::size_t{7}, std::size_t{100}}) {
    INFO("grown by " << d);
    std::size_t JobPlan::Shape::* const counts[] = {
        &JobPlan::Shape::clusters,    &JobPlan::Shape::tables,    &JobPlan::Shape::units,
        &JobPlan::Shape::phases,      &JobPlan::Shape::subblocks, &JobPlan::Shape::max_table_units,
        &JobPlan::Shape::sample_units};
    for (std::size_t JobPlan::Shape::* const c : counts) {
      JobPlan::Shape g = s;
      g.*c += d;
      CHECK(JobPlan::required_bytes(g) >= need);
    }
  }
  std::size_t last = 0;
  for (int bdsm = 1; bdsm <= JobPlan::kMaxParticipants; ++bdsm) {
    JobPlan::Shape g = s;
    g.max_participants = bdsm;
    const std::size_t bytes = JobPlan::required_bytes(g);
    CHECK(bytes >= last);
    last = bytes;
  }
  // A bound outside 1 .. kMaxParticipants counts as 1, as for a spec init refuses.
  JobPlan::Shape one = s;
  one.max_participants = 1;
  for (const int bad : {0, -3, JobPlan::kMaxParticipants + 1}) {
    JobPlan::Shape g = s;
    g.max_participants = bad;
    CHECK(JobPlan::required_bytes(g) == JobPlan::required_bytes(one));
  }
  // A bounding shape: every count larger. The spec fits, and uses exactly its own bytes.
  JobPlan::Shape big = s;
  big.clusters += 1;
  big.tables += 2;
  big.units += 40;
  big.phases += 3;
  big.subblocks += 1;
  big.max_table_units += 10;
  big.sample_units += 33;
  big.max_participants = 8;
  REQUIRE(JobPlan::required_bytes(big) > need);
  {
    bdsm::HeapArena arena(JobPlan::required_bytes(big));
    JobPlan plan;
    CHECK(plan.init(arena, b.spec) == Status::ok);
    CHECK(arena.used() == need);
  }
  bdsm::HeapArena small(need - 64);
  JobPlan plan;
  CHECK(plan.init(small, b.spec) == Status::out_of_memory);
}

// Claim: unbind() forgets the executor after its quiesce() (the plan stays built, run refuses
// until the next bind, which works); reset() also forgets the plan, reading nothing of its arena, so
// the arena may be freed before the next init (a cluster's init(), whose caller may have freed the
// arena its last init carved). Method: a LoneExecutor counting quiesce() calls; a job before, between
// and after; the arena freed before the next init (the asan build reports a read of it).
TEST_CASE("unbind and reset forget the executor after its quiesce; reset reads nothing of the plan's arena",
          "[protocol][bind]") {
  Base b;
  bdsmtest::job::LoneExecutor ex(4);  // outlives the plan, whose destructor quiesces it
  JobPlan plan;
  int jobs = 0;
  const auto one_job = [&](int cap) {
    REQUIRE(ex.begin_block(static_cast<std::uint64_t>(jobs), cap) == Status::ok);
    const Status st = plan.run(1, cap, static_cast<std::uint64_t>(jobs));
    ex.end_block();
    ++jobs;
    return st;
  };
  {
    auto arena = std::make_unique<bdsm::HeapArena>(JobPlan::required_bytes(b.spec));
    REQUIRE(plan.init(*arena, b.spec) == Status::ok);
    REQUIRE(plan.bind<SpinWait>(ex) == Status::ok);
    CHECK(one_job(4) == Status::ok);
    int q = ex.quiesces();
    plan.unbind();
    CHECK(ex.quiesces() == q + 1);
    CHECK_FALSE(plan.bound());
    CHECK(plan.ready());
    CHECK(one_job(1) == Status::not_ready);
    plan.unbind();  // unbound: nothing to quiesce
    CHECK(ex.quiesces() == q + 1);
    REQUIRE(plan.bind<SpinWait>(ex) == Status::ok);
    CHECK(one_job(2) == Status::ok);
    q = ex.quiesces();
    plan.reset();
    CHECK(ex.quiesces() == q + 1);
    CHECK_FALSE(plan.bound());
    CHECK_FALSE(plan.ready());
    CHECK(plan.max_participants() == 0);
    CHECK(one_job(1) == Status::not_ready);
    CHECK(plan.bind<SpinWait>(ex) == Status::not_ready);  // no plan to bind
  }  // the arena is freed here: nothing of the plan may read it any more
  bdsm::HeapArena arena(JobPlan::required_bytes(b.spec));
  REQUIRE(plan.init(arena, b.spec) == Status::ok);
  REQUIRE(plan.bind<SpinWait>(ex) == Status::ok);
  CHECK(one_job(3) == Status::ok);
  CHECK(plan.last_fault() == Status::ok);
}

TEST_CASE(
    "run refuses a job crossing a tick (R10), a cap out of range, or no executor; refusals change nothing",
    "[protocol][refusals]") {
  const Shape shape{3, true, true, 4};
  SerialExecutor ex;  // outlives the plan, whose destructor quiesces it
  SpinHarness pair({1, 0, nullptr});
  SynthJob job(shape);
  CHECK(job.plan().run(1, 1, 0) == Status::not_ready);  // unbuilt
  CHECK(job.bind<SerialSync>(ex) == Status::not_ready);
  REQUIRE(job.init() == Status::ok);
  CHECK(job.run(1, 1) == Status::not_ready);  // unbound
  REQUIRE(job.bind<SerialSync>(ex) == Status::ok);
  CHECK(job.bind<SerialSync>(pair) == Status::invalid_argument);  // SerialSync needs one participant
  const auto before = job.digest();
  CHECK(job.run(1, 1) == Status::not_ready);  // outside a block (the executor's refusal)
  REQUIRE(ex.begin_block(1, 1) == Status::ok);
  CHECK(job.run(0, 1) == Status::invalid_argument);
  CHECK(job.run(-2, 1) == Status::invalid_argument);
  CHECK(job.run(bdsm::kControlPeriod + 1, 1) == Status::invalid_argument);  // crosses the tick
  CHECK(job.run(1, 0) == Status::invalid_argument);
  CHECK(job.run(1, 2) == Status::invalid_argument);  // above the executor's maximum
  CHECK(job.run(1, 5) == Status::invalid_argument);  // above the plan's bound
  CHECK(job.digest() == before);
  // R10 at the tick's edge: from sample 30, two samples fit and three cross.
  REQUIRE(job.run(30, 1) == Status::ok);
  CHECK(job.left_in_tick() == 2);
  const auto mid = job.digest();
  CHECK(job.run(3, 1) == Status::invalid_argument);
  CHECK(job.digest() == mid);
  CHECK(job.run(2, 1) == Status::ok);
  CHECK(job.left_in_tick() == bdsm::kControlPeriod);
  CHECK(job.plan().run(1, 1, 31) == Status::ok);  // the plan checks the time it is given
  CHECK(job.plan().run(2, 1, 31) == Status::invalid_argument);
  ex.end_block();
}

TEST_CASE("preference maps: a map missing or repeating a unit is refused; a valid one sets the order",
          "[protocol][maps]") {
  Base b;
  SerialExecutor ex;  // outlives the plan, whose destructor quiesces it
  bdsm::HeapArena arena(JobPlan::required_bytes(b.spec));
  JobPlan plan;
  REQUIRE(plan.init(arena, b.spec) == Status::ok);
  // The default: identity order, contiguous shares.
  for (std::uint32_t i = 0; i < 6; ++i) CHECK(plan.preference(0, 0, 3, i) == i);
  CHECK(plan.preference(0, 0, 3, 6) == ~std::uint32_t{0});
  CHECK(plan.preference(9, 0, 3, 0) == ~std::uint32_t{0});

  using V = std::vector<std::uint32_t>;
  const V good{5, 4, 3, 2, 1, 0};
  const V starts2{0, 3, 6};
  CHECK(plan.set_preference(0, 0, 2, V{5, 4, 3, 2, 1}, starts2) ==
        Status::invalid_argument);  // a unit missing
  CHECK(plan.set_preference(0, 0, 2, V{5, 4, 3, 2, 1, 1}, starts2) == Status::invalid_argument);  // repeated
  CHECK(plan.set_preference(0, 0, 2, V{5, 4, 3, 2, 1, 6}, starts2) ==
        Status::invalid_argument);  // out of range
  CHECK(plan.set_preference(0, 0, 2, V{5, 4, 3, 2, 1, 0, 0}, starts2) == Status::invalid_argument);
  CHECK(plan.set_preference(0, 0, 2, good, V{1, 3, 6}) == Status::invalid_argument);  // starts[0] != 0
  CHECK(plan.set_preference(0, 0, 2, good, V{0, 3, 5}) == Status::invalid_argument);  // starts[cap] != units
  CHECK(plan.set_preference(0, 0, 2, good, V{0, 4, 3, 6}) == Status::invalid_argument);  // cap + 1 entries
  CHECK(plan.set_preference(0, 0, 3, good, V{0, 4, 3, 6}) == Status::invalid_argument);  // decreasing
  CHECK(plan.set_preference(0, 0, 0, good, V{0}) == Status::invalid_argument);           // cap 0
  CHECK(plan.set_preference(0, 0, 5, good, V{0, 1, 2, 3, 4, 6}) ==
        Status::invalid_argument);                                                 // above the bound
  CHECK(plan.set_preference(0, 2, 2, good, starts2) == Status::invalid_argument);  // no table 2
  CHECK(plan.set_preference(3, 0, 2, good, starts2) == Status::invalid_argument);  // no cluster 3
  for (std::uint32_t i = 0; i < 6; ++i) CHECK(plan.preference(0, 0, 2, i) == i);   // unchanged

  REQUIRE(plan.set_preference(0, 0, 1, good, V{0, 6}) == Status::ok);
  for (std::uint32_t i = 0; i < 6; ++i) CHECK(plan.preference(0, 0, 1, i) == 5 - i);
  // At P = 1 the rows run in the map's order (which must change no bit, 2.2).
  REQUIRE(plan.bind<SerialSync>(ex) == Status::ok);
  REQUIRE(ex.begin_block(1, 1) == Status::ok);
  b.order.count = 0;
  REQUIRE(plan.run(1, 1, 0) == Status::ok);
  REQUIRE(b.order.count >= 6);
  for (std::uint32_t i = 0; i < 6; ++i) CHECK(b.order.ran[i] == 5 - i);
  // SpinWait at P = 1 takes the same order through its claims.
  const Watchdog wd = watch("the preference map's order, SpinWait");
  REQUIRE(plan.bind<SpinWait>(ex) == Status::ok);
  b.order.count = 0;
  REQUIRE(plan.run(1, 1, 1) == Status::ok);
  REQUIRE(b.order.count >= 6);
  for (std::uint32_t i = 0; i < 6; ++i) CHECK(b.order.ran[i] == 5 - i);
  ex.end_block();
}

TEST_CASE("the generations spent: run refused, nothing changed", "[protocol][limits]") {
  const Shape shape{3, true, true, 2};
  SerialExecutor late(bdsm::rt::kMaxGeneration - 1);
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<SpinWait>(late) == Status::ok);  // tickets of the last generation, at P = 1
  const Watchdog wd = watch("the generations spent", nullptr, &job);
  REQUIRE(late.begin_block(1, 1) == Status::ok);
  CHECK(job.run(4, 1) == Status::ok);  // generation kMaxGeneration: end_ticket is all ones
  const auto after = job.digest();
  CHECK(job.run(4, 1) == Status::not_ready);
  CHECK(job.digest() == after);
  late.end_block();
  Twin twin(shape);
  twin.run(4);
  CHECK(twin.job.digest() == after);
}

TEST_CASE("a driver step beyond its phase bound runs alone, the same at P = 1 and in serial, and is reported",
          "[protocol][limits]") {
  const Shape shape{3, true, true, 2};
  Twin twin(shape);
  SerialExecutor ex;
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<SpinWait>(ex) == Status::ok);
  job.cluster(1).set_overrun(true);
  twin.job.cluster(1).set_overrun(true);
  const Watchdog wd = watch("a driver step beyond its phase bound", nullptr, &job);
  REQUIRE(ex.begin_block(1, 1) == Status::ok);
  for (int k = 0; k < 4; ++k) {
    REQUIRE(job.run(8, 1) == Status::ok);  // the job ran
    CHECK(job.plan().last_fault() == Status::invalid_argument);
    twin.run(8);
    CHECK(twin.job.plan().last_fault() == Status::invalid_argument);
    CHECK(job.digest() == twin.job.digest());
  }
  job.cluster(1).set_overrun(false);
  twin.job.cluster(1).set_overrun(false);
  REQUIRE(job.run(8, 1) == Status::ok);
  CHECK(job.plan().last_fault() == Status::ok);
  twin.run(8);
  CHECK(job.digest() == twin.job.digest());
  ex.end_block();
}

TEST_CASE("the synthetic job gives its serial twin's bits under every policy at P = 1",
          "[protocol][identity]") {
  // SerialSync and SpinWait through the serial executor: the same machine code for the arithmetic,
  // the protocol's words used or not.
  const Shape shape{3, true, true, 4};
  Twin twin(shape);
  SerialExecutor ex;
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<SpinWait>(ex) == Status::ok);
  Watchdog wd = watch("the identity at P = 1, SpinWait", nullptr, &job);
  std::mt19937 rng(7);
  REQUIRE(ex.begin_block(1, 1) == Status::ok);
  for (int k = 0; k < 60; ++k) {
    const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
    REQUIRE(job.run(n, 1) == Status::ok);
    wd.tick();
    twin.run(n);
    REQUIRE(job.digest() == twin.job.digest());
    if (k % 7 == 3) {
      job.cluster(k % 3).strike(0.5);
      twin.job.cluster(k % 3).strike(0.5);
    }
  }
  ex.end_block();
  CHECK(job.scope_violations() == 0);
}

TEST_CASE("the synthetic job gives its serial twin's bits with threads, every cap, every job",
          "[protocol][identity][tsan]") {
  const Shape shape{3, true, true, 4};
  Twin twin(shape);
  SpinHarness pool({3, 0, nullptr});
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<SpinWait>(pool) == Status::ok);
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
  const int jobs = env_int("BDSM_PROTOCOL_JOBS", 150);
#else
  const int jobs = env_int("BDSM_PROTOCOL_JOBS", 1500);
#endif
#else
  const int jobs = env_int("BDSM_PROTOCOL_JOBS", 1500);
#endif
  std::mt19937 rng(11);
  int worker_units = 0;
  // Not vacuous: workers ran phase units, claimed drivers, trailing units (which wait on captures),
  // sample-scope units (held through their continuing phase) and the voice. Read between jobs: each
  // unit's writes reach participant 0 through its count.
  auto driven = [&] { return job.cluster(1).driven_by_workers() + job.cluster(2).driven_by_workers(); };
  auto opened = [&] {
    std::int64_t n = 0;
    for (int c = 0; c < 3; ++c) n += job.cluster(c).opened_by_workers();
    return n;
  };
  auto trailed = [&] {
    std::int64_t n = 0;
    for (int c = 0; c < 3; ++c) n += job.trailer(c).by_workers;
    return n;
  };
  auto covered = [&] { return worker_units > 0 && driven() > 0 && opened() > 0 && trailed() > 0; };
  Watchdog wd = watch("the identity with threads", &pool, &job);
  // The planned jobs, then, on a machine so loaded that its workers got little time (Leg B runs the
  // tests in parallel, RUN_SERIAL or not), more of them, checked alike, until the workers have done
  // each kind of unit.
  const bdsmtest::CoverageLoop loop(jobs);
  int k = 0;
  for (; loop.more(k, covered); ++k) {
    const int cap = 1 + static_cast<int>(rng() % 4);
    const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
    REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k), cap) == Status::ok);
    REQUIRE(job.run(n, cap) == Status::ok);
    pool.end_block();
    wd.tick();
    twin.run(n);
    REQUIRE(job.digest() == twin.job.digest());  // read right after run: an early return is a race
    for (int c = 0; c < 3; ++c) {
      for (const int p : job.cluster(c).who()) worker_units += p > 0 ? 1 : 0;
    }
    if (k % 11 == 5) {
      job.cluster(k % 3).strike(-0.25);
      twin.job.cluster(k % 3).strike(-0.25);
    }
    if (k % 13 == 7) {  // a new map for cap 2 (a tick's re-plan): the order of attempts only
      const std::vector<std::uint32_t> order{3, 1, 0, 2};
      REQUIRE(job.plan().set_preference(0, 0, 2, order, std::vector<std::uint32_t>{0, 1, 4}) == Status::ok);
    }
  }
  CHECK(job.scope_violations() == 0);
  WARN("coverage over " << k << " jobs: phase units last run by workers " << worker_units
                        << "; samples driven by workers " << driven()
                        << "; sample-scope units opened by workers " << opened()
                        << "; trailing samples on workers " << trailed() << "; voice jobs on workers "
                        << job.voice().by_workers << "; jobs entered by workers 1-3: " << pool.entered(1)
                        << ", " << pool.entered(2) << ", " << pool.entered(3));
  CHECK(worker_units > 0);
  CHECK(driven() > 0);
  CHECK(opened() > 0);
  CHECK(trailed() > 0);
  for (int w = 1; w <= 3; ++w) CHECK(pool.fp_restored(w));
}

TEST_CASE("R9: workers run the caller's floating-point control and restore their own",
          "[protocol][fp][tsan]") {
  // The caller flushes denormals; the workers do not. Every unit, on any participant, must run under
  // the caller's control, and each worker's own is back after the job.
  const Shape shape{3, true, true, 4};
  SpinHarness pool({3, 0, nullptr});
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<SpinWait>(pool) == Status::ok);
  Twin twin(shape);
  bdsm::DenormalGuard guard;
  if (!bdsm::DenormalGuard::active()) SKIP("no flush-to-zero control on this target");
  const std::uint64_t caller = bdsm::rt::fp_control_copy();
  int worker_units = 0;
  Watchdog wd = watch("R9 with threads", &pool, &job);
  // 200 jobs, then more until workers have run units (a loaded machine: Leg B runs tests in parallel).
  for (int k = 0; k < 200 || (worker_units == 0 && k < 20000); ++k) {
    REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k), 4) == Status::ok);
    REQUIRE(job.run(8, 4) == Status::ok);
    pool.end_block();
    wd.tick();
    twin.run(8);
    REQUIRE(job.digest() == twin.job.digest());
    for (int c = 0; c < 3; ++c) {
      const auto& who = job.cluster(c).who();
      const auto& flushed = job.cluster(c).flushed();
      for (std::size_t u = 0; u < who.size(); ++u) {
        REQUIRE(flushed[u] == 1);  // every unit ran under the caller's control
        worker_units += who[u] > 0 ? 1 : 0;
      }
    }
  }
  CHECK(worker_units > 0);                       // workers ran units under it
  CHECK(bdsm::rt::fp_control_copy() == caller);  // participant 0 touches nothing
  for (int w = 1; w <= 3; ++w) CHECK(pool.fp_restored(w));
}

TEST_CASE("rebinding while a worker is still inside fn is refused in debug builds",
          "[protocol][bind][tsan]") {
#if defined(NDEBUG)
  SKIP("the inside count is a debug build's (NDEBUG is defined)");
#else
  // A worker held at its first claim attempt (holding nothing) while participant 0 completes the job
  // alone: after run() it is still inside fn. A pool whose quiesce does not wait leaves it there.
  bdsmtest::job::HoldControl hold;
  SpinHarness pool({1, 0, &hold});
  const Shape shape{1, false, false, 2};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<bdsmtest::job::HoldWait>(pool) == Status::ok);
  job.cluster(0).set_gate(&hold.held);  // participant 0's first row unit waits until the worker is held
  hold.armed.store(true);
  const Watchdog wd = watch("the rebinding refusal", &pool, &job);
  REQUIRE(pool.begin_block(1, 2) == Status::ok);
  REQUIRE(job.run(1, 2) == Status::ok);
  pool.end_block();
  CHECK(hold.held.load());
  job.cluster(0).set_gate(nullptr);
  const auto after = job.digest();
  pool.set_quiesce_waits(false);
  CHECK(job.bind<bdsmtest::job::HoldWait>(pool) == Status::not_ready);  // a worker inside fn: refused
  CHECK(job.digest() == after);
  hold.release.store(true);
  pool.set_quiesce_waits(true);
  CHECK(job.bind<bdsmtest::job::HoldWait>(pool) == Status::ok);  // quiesce waited for it
  // The released straggler claimed nothing: the state is the serial twin's.
  Twin twin(shape);
  twin.run(1);
  CHECK(job.digest() == twin.job.digest());
#endif
}

TEST_CASE("the counts across their 2^32 wrap: the twin's bits at P = 1 (the serial executor, SpinWait)",
          "[protocol][wrap]") {
  // The check's finding: no test took a count across 2^32, so a driver's wait without the modulo
  // (sum(c) == base + expected in 64 bits) passed the suite. A participant's count advances once per
  // unit it runs, tens of times a sample: at 48 kHz it wraps within an hour or two of use. Seeded 16
  // and 8 below 2^32 (job_check.hpp's wrap_check), every participant's count crosses it.
  SerialExecutor ex;
  Watchdog wd = watch("the counts across their wrap, P = 1");
  bdsmtest::job::wrap_check<SpinWait>(ex, 1, 701, 40, [&wd] { wd.tick(); });
}

TEST_CASE("the counts across their 2^32 wrap with threads: the twin's bits at P = 2 and 4 (SpinHarness)",
          "[protocol][wrap][tsan]") {
  for (const int p : {2, 4}) {
    INFO("P = " << p);
    SpinHarness pool({p - 1, 0, nullptr});
    Watchdog wd = watch("the counts across their wrap, with threads", &pool);
    bdsmtest::job::wrap_check<SpinWait>(pool, p, 702U + static_cast<unsigned>(p), 60, [&wd] { wd.tick(); });
  }
}

TEST_CASE("R12 through the plan: run called from inside one of its jobs is refused before it writes anything",
          "[protocol][r12]") {
  // The check's finding: a main-cluster step's call to run() came back not_ready from the executor,
  // but only after the plan had rewritten the running job: the voice then ran 1 sample of 8, the
  // trailing units read 1, and a fault recorded before the call was erased. Now the plan refuses the
  // call first: the twin's bits and its last_fault(), the fault kept (job_check.hpp).
  Watchdog wd = watch("R12 through the plan, the serial executor");
  const auto tick = [&wd] { wd.tick(); };
  SECTION("SerialSync") {
    SerialExecutor ex;
    bdsmtest::job::nested_run_check<SerialSync>(ex, 1, 501, 24, tick);
  }
  SECTION("SpinWait at P = 1") {
    SerialExecutor ex;
    bdsmtest::job::nested_run_check<SpinWait>(ex, 1, 502, 24, tick);
  }
}

TEST_CASE(
    "R12 through the plan with threads: a call from inside a job at P = 2, the worker's sub-block count "
    "not zero",
    "[protocol][r12][tsan]") {
  // Before the fix the call also re-summed the sub-block baseline over its own cap of 1, leaving out
  // the worker's count, so participant 0's end-of-job wait never ended (now the watchdog's report).
  SpinHarness pool({1, 0, nullptr});
  Watchdog wd = watch("R12 through the plan, with threads", &pool);
  bdsmtest::job::nested_run_check<SpinWait>(pool, 2, 503, 24, [&wd] { wd.tick(); });
}

namespace {

/// A used plan bound to a fresh executor: `used` jobs on `first`, then the plan bound to `fresh`, whose
/// generations start again at 1, and `again` jobs there; caps 1 .. `participants`, one block per job,
/// every job against the twin. Without bind's zeroing the words would still hold tickets of later
/// generations than the fresh executor's: no claim could succeed (the first job would hang), a trailing
/// unit claimed before participant 0's first store would take the old captured word for this job's
/// samples. Words of each kind are in use before the second bind, and none after it.
template <class Ex>
void fresh_executor_check(Ex& first, Ex& fresh, int participants, unsigned seed, int used, int again,
                          Watchdog& wd) {
  const Shape shape{3, true, true, 4};
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  Twin twin(shape);
  std::mt19937 rng(seed);
  auto jobs = [&](bdsm::rt::Executor& ex, int count) {
    for (int k = 0; k < count; ++k) {
      const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
      const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(participants));
      REQUIRE(ex.begin_block(static_cast<std::uint64_t>(k), participants) == Status::ok);
      REQUIRE(job.run(n, cap) == Status::ok);
      ex.end_block();
      wd.tick();
      twin.run(n);
      REQUIRE(job.digest() == twin.job.digest());
    }
  };
  REQUIRE(job.bind<SpinWait>(first) == Status::ok);
  jobs(first, used);
  using Access = bdsm::rt::JobPlanTestAccess;
  const Access::Tickets before = Access::tickets(job.plan());
  CHECK(before.claims > 0);
  CHECK(before.release > 0);
  CHECK(before.captured == job.spec().clusters.size());  // each has a trailing unit
  REQUIRE(job.bind<SpinWait>(fresh) == Status::ok);      // quiesces `first`, zeroes the words
  const Access::Tickets after = Access::tickets(job.plan());
  CHECK(after.claims == 0);
  CHECK(after.release == 0);
  CHECK(after.captured == 0);
  jobs(fresh, again);
  CHECK(job.scope_violations() == 0);
}

}  // namespace

TEST_CASE(
    "a used plan bound to a fresh executor runs its twin's bits: bind zeroes the words (serial executor)",
    "[protocol][bind]") {
  // The check's finding: every rebinding in the suite went back to the same executor, whose
  // generations keep counting up, so bind's zeroing never mattered (a bind without it passed).
  SerialExecutor first;
  SerialExecutor fresh;  // generations start again at 1
  Watchdog wd = watch("a used plan on a fresh serial executor");
  fresh_executor_check(first, fresh, 1, 711, 20, 20, wd);
}

TEST_CASE("a used plan bound to a fresh executor runs its twin's bits: from one SpinHarness to a fresh one",
          "[protocol][bind][fresh][tsan]") {
  SpinHarness first({3, 0, nullptr});
  SpinHarness fresh({3, 0, nullptr});  // its JobSlots start again at generation 1
  Watchdog wd = watch("a used plan on a fresh SpinHarness", &fresh);
  fresh_executor_check(first, fresh, 4, 712, 40, 40, wd);
}

TEST_CASE("misuse fuzz through the serial executor: refusals as documented, otherwise the serial twin's bits",
          "[protocol][fuzz]") {
  const int seeds = env_int("BDSM_PROTOCOL_FUZZ_SEEDS", 2);
  const int steps = env_int("BDSM_PROTOCOL_FUZZ_STEPS", 600);
  Watchdog wd = watch("the misuse fuzz through the serial executor");
  const auto tick = [&wd] { wd.tick(); };
  for (int s = 0; s < seeds; ++s) {
    SerialExecutor serial;
    bdsmtest::job::misuse_fuzz<SerialSync>(serial, 100U + static_cast<unsigned>(s), steps, tick);
    SerialExecutor spin;
    bdsmtest::job::misuse_fuzz<SpinWait>(spin, 200U + static_cast<unsigned>(s), steps, tick);
  }
}

TEST_CASE("misuse fuzz with threads: refusals as documented, otherwise the serial twin's bits",
          "[protocol][fuzz][tsan]") {
  const int seeds = env_int("BDSM_PROTOCOL_FUZZ_SEEDS", 2);
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
  const int steps = env_int("BDSM_PROTOCOL_FUZZ_STEPS", 150);
#else
  const int steps = env_int("BDSM_PROTOCOL_FUZZ_STEPS", 600);
#endif
#else
  const int steps = env_int("BDSM_PROTOCOL_FUZZ_STEPS", 600);
#endif
  for (int s = 0; s < seeds; ++s) {
    {
      SpinHarness pair({1, 0, nullptr});  // the minimal two-thread harness
      Watchdog wd = watch("the misuse fuzz with two threads", &pair);
      bdsmtest::job::misuse_fuzz<SpinWait>(pair, 300U + static_cast<unsigned>(s), steps,
                                           [&wd] { wd.tick(); });
    }
    {
      SpinHarness four({3, 0, nullptr});
      Watchdog wd = watch("the misuse fuzz with four threads", &four);
      bdsmtest::job::misuse_fuzz<SpinWait>(four, 400U + static_cast<unsigned>(s), steps,
                                           [&wd] { wd.tick(); });
    }
  }
}

namespace {

// A policy that passes over claim attempts (skip) and, on a worker holding nothing, leaves the job,
// at random: wait_ctx is an array of states, one per participant, each used by its participant
// alone (no synchronization: SpinWait's edges only).
struct Fickle {
  struct alignas(bdsm::rt::kSharingGranule) State {
    std::uint64_t rng = 1;
    std::uint64_t skips = 0, leaves = 0;
  };
  static constexpr bool kSerial = false;
  static constexpr bool kRealtime = false;
  explicit Fickle(void* wait_ctx) noexcept : states_(static_cast<State*>(wait_ctx)) {}
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& at) noexcept {
    if (states_ == nullptr) return bdsm::rt::ClaimAdvice::claim;
    State& s = states_[at.participant];
    s.rng = s.rng * 6364136223846793005ULL + 1442695040888963407ULL;  // an LCG: its top bits
    const unsigned r = static_cast<unsigned>(s.rng >> 58U);           // 0 .. 63
    if (at.participant != 0 && !at.holding && r < 16) {
      ++s.leaves;
      return bdsm::rt::ClaimAdvice::leave;
    }
    if (r >= 32) {
      ++s.skips;
      return bdsm::rt::ClaimAdvice::skip;
    }
    return bdsm::rt::ClaimAdvice::claim;
  }
  void unit_boundary(const bdsm::rt::SwitchPoint& /*at*/) noexcept {}
  template <class Done>
  void wait_for(const bdsm::rt::SwitchPoint& /*at*/, Done&& done, bdsm::rt::Progress& /*progress*/) noexcept {
    while (!done()) bdsm::rt::cpu_relax();
  }
  void signal(bdsm::rt::Progress& /*progress*/) noexcept {}
  void relax() noexcept { bdsm::rt::cpu_relax(); }

 private:
  State* states_;
};
static_assert(bdsm::rt::WaitPolicy<Fickle>);

}  // namespace

TEST_CASE("participant 0 comes back for every sub-block unit it passed over, while workers drive and leave",
          "[protocol][claim][tsan]") {
  // Participant 0 passes over a trailing unit, then runs another trailing unit that waits on a worker's
  // driver; the drivers and trailing units it runs use the phase loops' own flag, which must not end its
  // round over the sub-block units early. Workers leave at random, so the unit passed over is often
  // left to it. Before the fix the job hung within about 50 jobs here (now the watchdog's report).
  std::array<Fickle::State, 4> states{};
  for (std::size_t p = 0; p < states.size(); ++p) states[p].rng = 0x9E3779B97F4A7C15ULL * (p + 1);
  const Shape shape{3, true, true, 4};
  SpinHarness pool({3, 0, states.data()});
  SynthJob job(shape);
  REQUIRE(job.init() == Status::ok);
  REQUIRE(job.bind<Fickle>(pool) == Status::ok);
  Twin twin(shape);
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
  const int jobs = env_int("BDSM_PROTOCOL_JOBS", 300);
#else
  const int jobs = env_int("BDSM_PROTOCOL_JOBS", 3000);
#endif
#else
  const int jobs = env_int("BDSM_PROTOCOL_JOBS", 3000);
#endif
  std::mt19937 rng(19);
  Watchdog wd = watch("participant 0's rounds over the units passed over", &pool, &job);
  for (int k = 0; k < jobs; ++k) {
    const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(job.left_in_tick()));
    REQUIRE(pool.begin_block(static_cast<std::uint64_t>(k), 4) == Status::ok);
    REQUIRE(job.run(n, 4) == Status::ok);
    pool.end_block();
    wd.tick();
    twin.run(n);
    REQUIRE(job.digest() == twin.job.digest());
  }
  pool.quiesce();
  std::uint64_t skips = 0, leaves = 0;
  for (const Fickle::State& s : states) {
    skips += s.skips;
    leaves += s.leaves;
  }
  WARN("over " << jobs << " jobs: claim attempts passed over " << skips << ", workers that left " << leaves);
  CHECK(skips > 0);
  CHECK(leaves > 0);
}
