// Several solver clusters in one job (core/include/bdsm/junctions/multi_cluster_job.hpp; ADR-0003 5.2's
// amendment of 2026-12-14 and its protocol note's follow-up A; the P3 plan, P3.5), the API tier: validation
// written with the code. The assemblies' clusters side by side, every sample's records at every participant
// count, are T21's joint scenes (t21/test_t21_joint.cpp).
// - Its memory: MultiClusterJob::required_bytes counts init()'s carving exactly, and what is carved for a
//   capacity holds every job of members within it; a capacity out of range is refused.
// - The list: what add_cluster, add_whole and add_trailing refuse, each refusal changing nothing; a cluster
//   is in one job at a time, takes no executor of its own there, and one bound to an executor joins none
//   (rule R12: no job inside a job).
// - prepare(): two members that hold one object are refused, one case per kind of object; so are a member
//   of a smaller participant bound, one that steps a part twice, one that a host cluster has taken since it
//   was listed, and a trailing unit listed before the driver it trails (rule R8c).
// - A job: refused outside its bounds, on each member's own clock, keeping every staged input; its members'
//   bits are their serial twins', and participant 0 mixes the units' outputs in plan order.
// - Who quiesces, and what each plan-time call on a member leaves of the job (a counting executor).
// - The assemblies: join, join_whole, open_job, joined; no sample written before the first open_job.
// - The misuse fuzz: random lists, bindings, jobs, member rebuilds and destructions, inputs and clock jumps,
//   every refusal the documented one, every job the twins' bits; with the test pool's threads, stragglers
//   among them, in the tsan label (RUN_SERIAL, under the watchdog).
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "cluster_job_fixture.hpp"
#include "job_fixture.hpp"
#include "test_pool.hpp"
#include "test_util.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Cluster;
using bdsm::MultiClusterJob;
using bdsm::Status;
using bdsm::rt::SerialExecutor;
using bdsm::rt::SerialSync;
using bdsm::rt::SpinWait;
using bdsmtest::job::LoneExecutor;
using bdsmtest::plan::HookLog;
using bdsmtest::plan::PlanScene;
using bdsmtest::plan::TrailLog;

constexpr double kFs = 48000.0;

/// The bits of x: 0.0 and -0.0 differ.
std::uint64_t bits(double x) noexcept { return std::bit_cast<std::uint64_t>(x); }
std::uint32_t bits(float x) noexcept { return std::bit_cast<std::uint32_t>(x); }

// ---------------------------------------------------------------------------------------------------
// The members and units the cases list
// ---------------------------------------------------------------------------------------------------

/// A small cluster, prepared: a board (8 modes, 2 ports) and a string on its port 0, with room for whatever
/// part a case adds beside them. Its parts are its own; shared_status() puts one of them, or one more, into
/// two.
template <class T>
struct Side {
  bdsmtest::OwnedBank<T> board{8, 2, kFs};     ///< its host bank
  bdsmtest::OwnedString<T> string{6, 1, kFs};  ///< its string
  bdsmtest::OwnedCluster<T> oc;                ///< the cluster, with its arena

  /// Its capacity, for a participant bound and that many trailing units.
  static typename Cluster<T>::Capacity capacity(int bound, int trailing) {
    typename Cluster<T>::Capacity c{.banks = 3,
                                    .strings = 3,
                                    .ports = 4,
                                    .junctions = 0,
                                    .contacts = 0,
                                    .terms = 0,
                                    .host_ports = 6,
                                    .substep_groups = 1};
    c.max_participants = bound;
    c.trailing_units = trailing;
    return c;
  }
  /// The string at f0 [Hz], the board's modes from 0.31 f0.
  explicit Side(double f0, int bound = 4, int trailing = 0) : oc(capacity(bound, trailing), kFs) {
    bdsmtest::plan::fill_bank(board.bank, 0.31 * f0, 9.0, 0.3, kFs, 0.13);
    const double pos[1] = {0.17};
    REQUIRE(bdsm::configure_cb_string(string.str, bdsmtest::plan::string_at(f0, 6), pos) == Status::ok);
    REQUIRE(cl().add_bank(&board.bank) == 0);
    REQUIRE(cl().add_string(&string.str, 0, 0) == 0);
    REQUIRE(cl().prepare() == Status::ok);
  }
  /// The cluster.
  Cluster<T>& cl() { return oc.cluster; }
};

/// A capacity for per-sample clusters like those of `clusters`, with participant bound `bound` and room for
/// `whole` clusters stepped whole, `trailing` further trailing units and `objects` declared objects.
template <class T>
typename MultiClusterJob<T>::Capacity room_for(std::initializer_list<const Cluster<T>*> clusters, int bound,
                                               int whole = 0, int trailing = 0, int objects = 0) {
  typename MultiClusterJob<T>::Capacity c;
  c.max_participants = bound;
  c.whole = whole;
  c.trailing = trailing;
  c.objects = objects;
  for (const Cluster<T>* x : clusters) c.add(x->capacity());
  return c;
}

/// A job of several clusters with an arena of just its capacity's bytes.
template <class T>
struct OwnedJob {
  bdsm::HeapArena arena;   ///< its memory
  MultiClusterJob<T> job;  ///< initialized, empty
  /// The job initialized for `c`.
  explicit OwnedJob(const typename MultiClusterJob<T>::Capacity& c)
      : arena(MultiClusterJob<T>::required_bytes(c)) {
    REQUIRE(job.init(arena, c) == Status::ok);
  }
};

/// A cluster stepped whole that counts its calls (bdsm::WholeJobUnit): its steps, and after_job.
template <class T>
struct StepUnit {
  Cluster<T>* cluster = nullptr;  ///< the cluster it steps
  int steps = 0;                  ///< samples stepped (the participant that claimed the unit)
  int jobs = 0;                   ///< after_job calls (participant 0)
  /// The job's samples, by the cluster's serial step.
  template <bool Audit>
  void run(int samples) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < samples; ++s) cluster->template step<Audit>();
    steps += samples;
  }
  /// Counted; nothing to mix.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {
    ++jobs;
  }
};
static_assert(bdsm::WholeJobUnit<StepUnit<double>> && !bdsm::WholeJobUnit<TrailLog>);

/// One job of n samples of `job` in a block of its own on executor ex, Audit audit.
template <class T>
Status one_job(bdsm::rt::Executor& ex, MultiClusterJob<T>& job, int n, int cap, bool audit) {
  static std::uint64_t block = 0;
  REQUIRE(ex.begin_block(++block, std::clamp(cap, 1, ex.max_participants())) == Status::ok);
  const Status st = audit ? job.template run_job<true>(n, cap) : job.template run_job<false>(n, cap);
  ex.end_block();
  return st;
}

/// n serial steps, Audit audit.
template <class T>
void serial_steps(Cluster<T>& c, int n, bool audit) {
  for (int s = 0; s < n; ++s) {
    if (audit)
      c.template step<true>();
    else
      c.template step<false>();
  }
}

}  // namespace

// ---------------------------------------------------------------------------------------------------
// The job's memory
// ---------------------------------------------------------------------------------------------------

// Claim: MultiClusterJob::required_bytes is exact, for participant bounds 1 .. 64, 1 to 5 clusters of random
// capacities (rows, groups, range room, trailing units) and 0 to 4 whole clusters, trailing units and
// declared objects beside them: init() on an arena of that many bytes succeeds and uses all of it, and on one
// alignment unit less it fails and leaves the job uninitialized. A capacity out of range (each field below
// its least, no cluster, a participant bound of 0 or past the protocol's limit, more units than the protocol
// counts) is refused by capacity_fits, by required_bytes (SIZE_MAX) and by init(), which leaves the arena as
// it was. Method: 40 drawn capacities per type; each limit in turn.
TEMPLATE_TEST_CASE("MultiClusterJob::required_bytes is exact, and a capacity out of range is refused",
                   "[multi]", float, double) {
  using Job = MultiClusterJob<TestType>;
  using Cap = typename Job::Capacity;
  std::mt19937 rng(20261222U);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
  const auto cluster_capacity = [&](int bound) {
    typename Cluster<TestType>::Capacity c;
    c.banks = 1 + draw(4);
    c.strings = draw(30);
    c.ports = 4;
    c.junctions = c.contacts = 1;
    c.terms = 4;
    c.host_ports = 1 + draw(12);
    c.substep_groups = draw(3);
    c.max_participants = bound;
    c.mode_ranges = draw(20);
    c.port_ranges = draw(20);
    c.string_units = draw(10);
    c.trailing_units = draw(2);
    return c;
  };
  for (int i = 0; i < 40; ++i) {
    Cap c;
    c.max_participants = 1 + draw(64);
    c.whole = draw(5);
    c.trailing = draw(5);
    c.objects = draw(5);
    const int n = 1 + draw(5);
    std::vector<typename Cluster<TestType>::Capacity> parts;
    for (int k = 0; k < n; ++k) parts.push_back(cluster_capacity(c.max_participants + draw(3) % 2));
    Cap backwards = c;
    for (int k = 0; k < n; ++k) {
      c.add(parts[static_cast<std::size_t>(k)]);
      backwards.add(parts[static_cast<std::size_t>(n - 1 - k)]);
    }
    INFO("capacity " << i << ": " << n << " clusters, bound " << c.max_participants);
    REQUIRE(c.clusters == n);
    REQUIRE(Job::capacity_fits(c));
    const std::size_t need = Job::required_bytes(c);
    CHECK(Job::required_bytes(backwards) == need);                    // the clusters' order is nothing to it,
    CHECK(backwards.plan.max_table_units == c.plan.max_table_units);  // nor to its largest table's room
    bdsm::HeapArena arena(need);
    Job job;
    REQUIRE(job.init(arena, c) == Status::ok);
    CHECK(arena.used() == need);
    CHECK(job.initialized());
    CHECK(job.participant_bound() == c.max_participants);
    bdsm::HeapArena small(need - bdsm::Arena::kAlign);
    CHECK(job.init(small, c) == Status::out_of_memory);
    CHECK_FALSE(job.initialized());
  }
  Cap ok;
  ok.add(cluster_capacity(2));
  REQUIRE(Job::capacity_fits(ok));
  constexpr int kPast = bdsm::rt::JobPlan::kMaxParticipants + 1;
  for (int field = 0; field < 9; ++field) {
    INFO("field " << field);
    Cap c = ok;
    if (field == 0) c.max_participants = 0;
    if (field == 1) c.max_participants = kPast;
    if (field == 2) c = Cap{};  // no cluster
    if (field == 3) c.whole = -1;
    if (field == 4) c.trailing = -1;
    if (field == 5) c.objects = -1;
    if (field == 6) c.plan.units = bdsm::rt::JobPlan::kMaxEntries + 1;
    if (field == 7) c.plan.phases = bdsm::rt::JobPlan::kMaxEntries + 1;
    if (field == 8) c.objects = static_cast<int>(bdsm::rt::JobPlan::kMaxEntries) + 1;
    CHECK_FALSE(Job::capacity_fits(c));
    CHECK(Job::required_bytes(c) == std::numeric_limits<std::size_t>::max());
    bdsm::HeapArena arena(4096);
    Job job;
    CHECK(job.init(arena, c) == Status::invalid_argument);
    CHECK(arena.used() == 0);
    CHECK_FALSE(job.initialized());
  }
}

// ---------------------------------------------------------------------------------------------------
// The list, prepare() and the bindings: the refusals
// ---------------------------------------------------------------------------------------------------

namespace {

/// The driver's side of an output path made of two types: hooks without a trail, counting the samples' ends.
struct PathFront : bdsm::NoJobHooks {
  int captured = 0;  ///< at_sample_end calls (the driver's)
  /// Counted.
  template <bool Audit>
  void at_sample_end(int /*sample*/) noexcept BDSM_NONBLOCKING {
    ++captured;
  }
};
/// Its other side, in the same object: what trails the cluster whose hooks the front is (add_trailing).
struct OutputPath : PathFront {
  int trailed = 0;  ///< trail calls (the unit's)
  int mixed = 0;    ///< after_job calls (participant 0's)
  /// Counted.
  template <bool Audit>
  void trail(int /*sample*/) noexcept BDSM_NONBLOCKING {
    ++trailed;
  }
  /// Counted.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {
    ++mixed;
  }
};

}  // namespace

// Claim: add_cluster, add_whole and add_trailing refuse as documented, each refusal changing nothing (the
// counts, the job prepared and bound, a member's hooks, the cluster refused left out of the job and without
// hooks of it): on a job not initialized(); for a cluster not initialized(), bound to an executor of its own
// (a job inside this one: rule R12), in this job or another already, or a sub-stepped group's fast cluster;
// null hooks of a type, hooks with a trail where the cluster has no trailing unit, a null unit, a unit listed
// before (as a unit or as a member's trailing hooks, in either order, for its samples or another cluster's),
// a null declared object, an index outside the capacity; and past the capacity's room for clusters, whole
// clusters, trailing units and objects. Hooks without a trail that are part of the object that trails their
// cluster are taken, in either order. A member then takes no executor of its own and its own run_job refuses,
// a job of several clusters being the only one that steps it, until it is let go (dissolve()). Method: the
// calls in turn around a prepared, bound job of one cluster and one whole one, and around a second job.
TEMPLATE_TEST_CASE("listing refuses as documented, changing nothing, and a member runs in this job alone",
                   "[multi]", float, double) {
  using Job = MultiClusterJob<TestType>;
  SerialExecutor serial;
  Side<TestType> a(200.0), b(260.0), c(330.0), d(410.0, 4, 1);
  StepUnit<TestType> unit{&b.cl()}, other{&c.cl()};
  TrailLog trail, trail2, trail3, trail4;
  const int object = 0;
  const void* const held[2] = {&object, &object};
  const void* const none[1] = {nullptr};
  {
    Job job;  // never initialized
    CHECK(job.add_cluster(a.cl()) == -1);
    CHECK_FALSE(job.add_whole(a.cl()));
    CHECK_FALSE(job.add_trailing(0, &trail));
    CHECK(job.prepare() == Status::not_ready);
    CHECK(job.template bind_executor<SerialSync>(serial) == Status::not_ready);
    CHECK_FALSE(a.cl().in_multi_cluster_job());
  }
  OwnedJob<TestType> oj(room_for<TestType>({&a.cl()}, 4, 1, 1, 1));
  Job& job = oj.job;
  // Refused before anything is listed: whatever a cluster is.
  Cluster<TestType> blank;
  CHECK(job.add_cluster(blank) == -1);
  CHECK_FALSE(job.add_whole(blank));
  REQUIRE(c.cl().template bind_executor<SerialSync>(serial) == Status::ok);
  CHECK(job.add_cluster(c.cl()) == -1);
  CHECK_FALSE(job.add_whole(c.cl(), &other));  // a bound cluster is no sub-block unit
  CHECK(c.cl().executor_bound());
  c.cl().unbind_executor();
  bdsm::KeyChordSpec cs;
  cs.keys = 1;
  cs.key[0] = bdsm::default_piano_key(96, cs.fs);
  cs.key[0].unison = 1;
  cs.key[0].substeps = 3;
  bdsm::HeapArena chord_arena(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
  REQUIRE(chord->init(chord_arena, cs) == Status::ok);
  REQUIRE(chord->contact_cluster(0).owned_by_host());
  CHECK(job.add_cluster(chord->contact_cluster(0)) == -1);
  CHECK_FALSE(job.add_whole(chord->contact_cluster(0)));
  // Its host stepped whole: no driver adds an effort staged on a group's fast cluster either.
  Cluster<TestType>& host = chord->cluster();
  REQUIRE(host.stage_fast_bank_effort(0, 0, 0, 0, 0.25) == Status::ok);
  REQUIRE(host.stage_fast_string_effort(0, 0, 0, 0, 0.25) == Status::ok);
  REQUIRE(host.drop_staged_inputs() == Status::ok);
  REQUIRE(job.add_whole(host));
  CHECK(host.stage_fast_bank_effort(0, 0, 0, 0, 0.25) == Status::invalid_argument);
  CHECK(host.stage_fast_string_effort(0, 0, 0, 0, 0.25) == Status::invalid_argument);
  CHECK(host.staged_inputs() == 0);
  job.dissolve();
  HookLog* no_hooks = nullptr;
  StepUnit<TestType>* no_unit = nullptr;
  CHECK(job.add_cluster(a.cl(), no_hooks) == -1);
  CHECK(job.add_cluster(a.cl(), &trail) == -1);  // a has no trailing unit
  CHECK_FALSE(job.add_whole(a.cl(), no_unit));
  CHECK(job.add_cluster(a.cl(), static_cast<bdsm::NoJobHooks*>(nullptr), none) == -1);
  CHECK(job.add_cluster(a.cl(), static_cast<bdsm::NoJobHooks*>(nullptr), held) == -1);  // room for one object
  CHECK_FALSE(job.add_whole(b.cl(), &unit, held));
  CHECK(job.clusters() == 0);
  CHECK(job.wholes() == 0);
  for (Side<TestType>* s : {&a, &b, &c}) CHECK_FALSE(s->cl().in_multi_cluster_job());
  // The job: a per sample, b whole, prepared and bound.
  HookLog log;
  REQUIRE(job.add_cluster(a.cl(), &log) == 0);
  REQUIRE(job.add_whole(b.cl(), &unit, std::span<const void* const>(held, 1)));
  REQUIRE(job.prepare() == Status::ok);
  REQUIRE(job.template bind_executor<SerialSync>(serial) == Status::ok);
  CHECK(a.cl().in_multi_cluster_job());
  CHECK(b.cl().in_multi_cluster_job());
  const auto unchanged = [&] {
    CHECK(job.clusters() == 1);
    CHECK(job.wholes() == 1);
    CHECK(job.prepared());
    CHECK(job.executor_bound());
  };
  // Full, twice, in another job, a unit or an object twice, an index past the capacity.
  CHECK(job.add_cluster(c.cl()) == -1);
  CHECK_FALSE(job.add_whole(c.cl(), &other));
  CHECK_FALSE(c.cl().in_multi_cluster_job());
  CHECK(job.add_cluster(a.cl()) == -1);
  CHECK_FALSE(job.add_trailing(1, &trail));
  CHECK_FALSE(job.add_trailing(-1, &trail));
  CHECK_FALSE(job.add_trailing(0, static_cast<TrailLog*>(nullptr)));
  unchanged();
  {
    OwnedJob<TestType> second(room_for<TestType>({&d.cl(), &a.cl()}, 4, 2, 2, 1));
    const std::span<const void* const> one(held, 1);
    CHECK(second.job.add_cluster(a.cl()) == -1);  // in the other job
    CHECK_FALSE(second.job.add_whole(b.cl()));
    REQUIRE(second.job.add_whole(c.cl(), &other, one));
    CHECK_FALSE(second.job.add_whole(d.cl(), &other));         // one unit twice
    CHECK(second.job.add_cluster(d.cl(), &trail, one) == -1);  // the room for one object is c's
    REQUIRE(second.job.add_cluster(d.cl(), &trail) == 0);
    CHECK_FALSE(second.job.add_trailing(0, &trail));  // d's own hooks: their trail is a unit already
    REQUIRE(second.job.add_trailing(0, &trail2));
    CHECK_FALSE(second.job.add_trailing(0, &trail2));
    REQUIRE(second.job.prepare() == Status::ok);
    REQUIRE(second.job.add_trailing(0, &trail3));  // accepted: to be prepared again
    CHECK_FALSE(second.job.prepared());
    CHECK_FALSE(second.job.add_trailing(0, &trail4));  // room for two (a whole cluster's unit is left)
    CHECK(second.job.clusters() == 1);
    CHECK(second.job.wholes() == 1);
    second.job.dissolve();  // the other order: the unit first, then a cluster with it as its hooks
    REQUIRE(second.job.add_trailing(0, &trail));
    CHECK(second.job.add_cluster(d.cl(), &trail) == -1);
    CHECK_FALSE(d.cl().in_multi_cluster_job());
    CHECK(second.job.add_cluster(d.cl(), &trail2) == 0);
    second.job.dissolve();  // the unit for another cluster's samples; the refused cluster gets no hooks of it
    REQUIRE(second.job.add_trailing(1, &trail));
    CHECK(second.job.add_cluster(d.cl(), &trail) == -1);
    REQUIRE(second.job.add_whole(d.cl()));
    CHECK(d.cl().stage_bank_effort(0, 0, 1, 0.25) == Status::invalid_argument);  // stepped whole: no driver
    second.job.dissolve();  // a claimed cluster's own hooks, for its samples or for the main one's
    REQUIRE(second.job.add_cluster(c.cl()) == 0);
    REQUIRE(second.job.add_cluster(d.cl(), &trail) == 1);
    CHECK_FALSE(second.job.add_trailing(1, &trail));
    CHECK_FALSE(second.job.add_trailing(0, &trail));
    for (const bool hooks_first : {true, false}) {
      INFO("the hooks listed first: " << hooks_first);
      second.job.dissolve();
      OutputPath path;
      PathFront* const front = &path;
      if (!hooks_first) REQUIRE(second.job.add_trailing(0, &path));
      REQUIRE(second.job.add_cluster(c.cl(), front) == 0);
      if (hooks_first) REQUIRE(second.job.add_trailing(0, &path));
      REQUIRE(second.job.prepare() == Status::ok);
      REQUIRE(second.job.template bind_executor<SerialSync>(serial) == Status::ok);
      REQUIRE(one_job(serial, second.job, 5, 1, false) == Status::ok);
      CHECK(path.captured == 5);
      CHECK(path.trailed == 5);
      CHECK(path.mixed == 1);
    }
  }  // the second job goes: its members are free again
  CHECK_FALSE(c.cl().in_multi_cluster_job());
  CHECK_FALSE(d.cl().in_multi_cluster_job());
  unchanged();
  // A member is stepped by this job alone.
  for (Side<TestType>* s : {&a, &b}) {
    CHECK(s->cl().template bind_executor<SerialSync>(serial) == Status::invalid_argument);
    CHECK_FALSE(s->cl().executor_bound());
    REQUIRE(serial.begin_block(1, 1) == Status::ok);
    CHECK(s->cl().template run_job<false>(1, 1) == Status::not_ready);
    serial.end_block();
  }
  REQUIRE(one_job(serial, job, 3, 1, false) == Status::ok);
  CHECK(a.cl().sample_time() == 3);
  CHECK(b.cl().sample_time() == 3);
  CHECK(log.is_job(3, false));  // the refused listings of a left it its hooks
  CHECK(unit.steps == 3);
  CHECK(unit.jobs == 1);
  // Let go: free for an executor of its own, or another list.
  job.dissolve();
  CHECK(job.clusters() == 0);
  CHECK(job.executor_bound());
  CHECK(a.cl().template bind_executor<SerialSync>(serial) == Status::ok);
  a.cl().unbind_executor();
  REQUIRE(job.add_cluster(b.cl()) == 0);
  REQUIRE(job.prepare() == Status::ok);
  REQUIRE(one_job(serial, job, 2, 1, true) == Status::ok);  // still bound
  CHECK(b.cl().sample_time() == 5);
  CHECK(unit.steps == 3);
}

namespace {

/// The kinds of object two clusters could hold in common, each put into both by shared_status().
enum class Shared : int {
  none,             ///< the control: nothing in common
  bank,             ///< one more bank (a board) added to both
  string_bank,      ///< the first's string's own bank, added to the second as a plain bank
  string,           ///< one more string added to both
  layout,           ///< a string each, on consecutive segments of one StringLayout
  group,            ///< one sub-stepped group added to both
  fast_cluster,     ///< a group each, over one fast cluster
  fast_bank,        ///< a bank of the first's group's fast cluster, added to the second
  fast_as_member,   ///< the first's group's fast cluster, not held yet, listed as the second member
  hooks,            ///< one hooks object
  commit_hook,      ///< one context of both commit hooks
  unit_and_hooks,   ///< the first's hooks object as the second's whole unit
  further_unit,     ///< a further trailing unit of the first, declared for the second
  bridge_and_tail,  ///< an object declared for both (an output tail)
  declared_part,    ///< the first's bank, declared for the second
  count
};

/// Hooks without a trail that would be a whole unit too: they cannot, since a unit's after_job names half a
/// trailing unit to add_cluster, which refuses such hooks at compile time (the assertion below).
template <class T>
struct HooksAndUnit : bdsm::NoJobHooks {
  /// The unit's work: nothing.
  template <bool Audit>
  void run(int /*samples*/) noexcept BDSM_NONBLOCKING {}
  /// Its mix: nothing.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
};
/// One object that is the unit of one cluster and holds, at its own address, the hooks of another.
template <class T>
struct UnitAroundHooks {
  HookLog hooks;  ///< first: the object's own address
  /// The unit's work: nothing.
  template <bool Audit>
  void run(int /*samples*/) noexcept BDSM_NONBLOCKING {}
  /// Its mix: nothing.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
};
static_assert(!bdsm::TrailsAsDocumented<HooksAndUnit<double>> && bdsm::WholeJobUnit<UnitAroundHooks<double>>);

/// The status of prepare() for two clusters that hold a `kind` in common, the second per sample or, with
/// second_whole, stepped whole (where the kind allows: hooks and fast_as_member are per sample).
template <class T>
Status shared_status(Shared kind, bool second_whole) {
  Side<T> x(200.0), y(270.0);
  bdsmtest::OwnedBank<T> bank(5, 2, kFs);
  bdsmtest::plan::fill_bank(bank.bank, 90.0, 10.0, 0.2, kFs, 0.4);
  bdsmtest::OwnedString<T> string(5, 1, kFs);
  const double pos[1] = {0.21};
  REQUIRE(bdsm::configure_cb_string(string.str, bdsmtest::plan::string_at(350.0, 5), pos) == Status::ok);
  typename bdsm::StringLayout<T>::Capacity lc{2, 10, 2};
  bdsm::HeapArena layout_arena(bdsm::StringLayout<T>::required_bytes(lc));
  bdsm::StringLayout<T> layout;
  REQUIRE(layout.init(layout_arena, lc) == Status::ok);
  bdsm::CBString<T> on_layout[2];
  for (bdsm::CBString<T>& s : on_layout) {
    REQUIRE(s.init(layout, 5, 1, kFs) == Status::ok);
    REQUIRE(bdsm::configure_cb_string(s, bdsmtest::plan::string_at(500.0, 5), pos) == Status::ok);
  }
  // Two fast clusters of one rigid body each (their groups are not held until their host's prepare()).
  typename Cluster<T>::Capacity fc{
      .banks = 1, .strings = 0, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
  fc.max_participants = 4;
  bdsmtest::OwnedBank<T> body[2] = {{1, 1, 2.0 * kFs}, {1, 1, 2.0 * kFs}};
  bdsmtest::OwnedCluster<T> fast[2] = {bdsmtest::OwnedCluster<T>(fc, 2.0 * kFs),
                                       bdsmtest::OwnedCluster<T>(fc, 2.0 * kFs)};
  bdsm::HeapArena group_arena(2 * bdsm::SubstepGroup<T>::required_bytes(4, 2));
  bdsm::SubstepGroup<T> group[2];
  for (int i = 0; i < 2; ++i) {
    REQUIRE(fast[i].cluster.add_bank(&body[i].bank) == 0);
    Cluster<T>* const of = kind == Shared::fast_cluster ? &fast[0].cluster : &fast[i].cluster;
    REQUIRE(group[i].init(group_arena, of, 2, 4) == Status::ok);
  }
  HookLog log[2];
  TrailLog further;
  UnitAroundHooks<T> around;
  StepUnit<T> unit{&y.cl()};
  int context[2] = {};
  int tail = 0;
  const auto commit = [](void*, int) noexcept BDSM_NONBLOCKING {};
  // The object, into both.
  Cluster<T>* second = &y.cl();
  std::span<const void* const> x_holds;
  std::span<const void* const> y_holds;
  const void* const declared_unit[1] = {&further};
  const void* const declared_tail[1] = {&tail};
  const void* const declared_bank[1] = {&x.board.bank};
  switch (kind) {
    case Shared::bank:
      REQUIRE(x.cl().add_bank(&bank.bank) >= 0);
      REQUIRE(y.cl().add_bank(&bank.bank) >= 0);
      break;
    case Shared::string_bank:
      REQUIRE(y.cl().add_bank(&x.string.str.bank()) >= 0);
      break;
    case Shared::string:
      REQUIRE(x.cl().add_string(&string.str, 0, 1) >= 0);
      REQUIRE(y.cl().add_string(&string.str, 0, 1) >= 0);
      break;
    case Shared::layout:
      REQUIRE(x.cl().add_string(&on_layout[0], 0, 1) >= 0);
      REQUIRE(y.cl().add_string(&on_layout[1], 0, 1) >= 0);
      break;
    case Shared::group:
      REQUIRE(x.cl().add_substep_group(&group[0]) == 0);
      REQUIRE(y.cl().add_substep_group(&group[0]) == 0);
      break;
    case Shared::none:  // a group each, and a bank and a string: nothing in common
      REQUIRE(x.cl().add_bank(&bank.bank) >= 0);
      REQUIRE(y.cl().add_string(&string.str, 0, 1) >= 0);
      x_holds = declared_unit;  // x's own further unit, by both its names
      [[fallthrough]];
    case Shared::fast_cluster:
      REQUIRE(x.cl().add_substep_group(&group[0]) == 0);
      REQUIRE(y.cl().add_substep_group(&group[1]) == 0);
      break;
    case Shared::fast_bank:
      REQUIRE(x.cl().add_substep_group(&group[0]) == 0);
      REQUIRE(y.cl().add_bank(&body[0].bank) >= 0);
      break;
    case Shared::fast_as_member:
      REQUIRE(x.cl().add_substep_group(&group[0]) == 0);
      second = &fast[0].cluster;
      break;
    case Shared::commit_hook:
      x.cl().set_string_commit_hook(commit, &context[0]);
      y.cl().set_string_commit_hook(commit, &context[0]);
      break;
    case Shared::further_unit:
      y_holds = declared_unit;
      break;
    case Shared::bridge_and_tail:
      x_holds = declared_tail;
      y_holds = declared_tail;
      break;
    case Shared::declared_part:
      y_holds = declared_bank;
      break;
    case Shared::hooks:
    case Shared::unit_and_hooks:
    case Shared::count:
      break;
  }
  if (kind == Shared::none) {
    x.cl().set_string_commit_hook(commit, &context[0]);
    y.cl().set_string_commit_hook(commit, &context[1]);
  }
  OwnedJob<T> oj(room_for<T>({&x.cl(), second}, 4, 1, 1, 2));
  HookLog* const x_hooks = kind == Shared::unit_and_hooks ? &around.hooks : &log[0];
  REQUIRE(oj.job.add_cluster(x.cl(), x_hooks, x_holds) == 0);
  if (kind == Shared::unit_and_hooks)
    REQUIRE(oj.job.add_whole(*second, &around, y_holds));
  else if (second_whole)
    REQUIRE(oj.job.add_whole(*second, &unit, y_holds));
  else
    REQUIRE(oj.job.add_cluster(*second, kind == Shared::hooks ? &log[0] : &log[1], y_holds) == 1);
  if (kind == Shared::none || kind == Shared::further_unit) REQUIRE(oj.job.add_trailing(0, &further));
  const Status st = oj.job.prepare();
  CHECK(oj.job.prepared() == (st == Status::ok));
  CHECK(oj.job.clusters() + oj.job.wholes() == 2);  // refused or not, the list stays
  return st;
}

}  // namespace

// Claim: prepare() refuses (invalid_argument, the job unprepared, the list kept) two members that hold one
// object, whichever kind it is and whether the second is stepped per sample or whole: a bank (a board), a
// string's bank, a string, a StringLayout, a sub-stepped group, a fast cluster, a bank of one, a fast cluster
// that is a member itself, the job hooks, a commit hook's context, a unit that is another's hooks, a further
// trailing unit of the other, an object declared for both (an output tail) and one declared that is a part of
// the other. Two that hold two of each are taken. Method: a pair of small clusters per kind (shared_status),
// one thing in common at a time.
TEMPLATE_TEST_CASE("two clusters that hold one object are refused, one case per kind of object", "[multi]",
                   float, double) {
  for (int k = 0; k < static_cast<int>(Shared::count); ++k) {
    const auto kind = static_cast<Shared>(k);
    INFO("kind " << k);
    const Status want = kind == Shared::none ? Status::ok : Status::invalid_argument;
    CHECK(shared_status<TestType>(kind, false) == want);
    if (kind != Shared::hooks && kind != Shared::fast_as_member)
      CHECK(shared_status<TestType>(kind, true) == want);
  }
}

// Claim: prepare()'s other refusals: not_ready without a per-sample cluster; invalid_argument for a member
// whose participant bound is below the job's, for one that steps a part twice (which its serial step
// accepts), for one that another cluster has taken since as a sub-stepped group's fast cluster (its host
// would step it beside the job), and for a trailing unit listed before the driver it trails, or for a cluster
// never listed (the protocol's R8c: an order in which one participant can run every unit); out_of_memory for
// members whose plans pass the capacity's. After each the job is unprepared, runs nothing and keeps its
// binding and its list; the same list in an order that is allowed is taken. A member that joins and then adds
// a part twice is refused by its own prepare(), as a bound cluster is. Method: each list in turn.
TEMPLATE_TEST_CASE("prepare refuses as documented: bounds, a part twice, the claim order, the room",
                   "[multi]", float, double) {
  SerialExecutor serial;
  Side<TestType> a(200.0), b(260.0), low(330.0, 2), d(410.0, 4, 1);
  TrailLog trail;
  const auto refuses = [&](MultiClusterJob<TestType>& job, Status want) {
    const int clusters = job.clusters();
    CHECK(job.prepare() == want);
    CHECK_FALSE(job.prepared());
    CHECK(job.clusters() == clusters);
    CHECK(one_job(serial, job, 1, 1, false) == Status::not_ready);
    for (Side<TestType>* s : {&a, &b, &low, &d}) CHECK(s->cl().sample_time() == 0);
  };
  {
    OwnedJob<TestType> oj(room_for<TestType>({&a.cl(), &low.cl()}, 4, 1, 1));
    REQUIRE(oj.job.add_whole(b.cl()));
    refuses(oj.job, Status::not_ready);  // no cluster for participant 0 to drive
    REQUIRE(oj.job.add_cluster(a.cl()) == 0);
    REQUIRE(oj.job.prepare() == Status::ok);
    REQUIRE(oj.job.template bind_executor<SerialSync>(serial) == Status::ok);
    REQUIRE(oj.job.add_cluster(low.cl()) == 1);  // its bound: 2 participants
    refuses(oj.job, Status::invalid_argument);
    CHECK(oj.job.executor_bound());
  }
  {
    // A part twice: accepted by the serial step, refused in a job, before or after the cluster joins.
    bdsmtest::OwnedBank<TestType> bank(5, 2, kFs);
    bdsmtest::plan::fill_bank(bank.bank, 90.0, 10.0, 0.2, kFs, 0.4);
    OwnedJob<TestType> oj(room_for<TestType>({&a.cl()}, 4));
    REQUIRE(a.cl().add_bank(&bank.bank) == 1);
    REQUIRE(a.cl().add_bank(&bank.bank) == 2);
    REQUIRE(a.cl().prepare() == Status::ok);
    REQUIRE(oj.job.add_cluster(a.cl()) == 0);
    refuses(oj.job, Status::invalid_argument);
    CHECK(a.cl().prepare() == Status::invalid_argument);
    CHECK_FALSE(a.cl().prepared());
    // Let go, its serial step has it again.
    oj.job.dissolve();
    CHECK(a.cl().prepare() == Status::ok);
  }
  for (const bool whole : {false, true}) {
    // A member, per sample or whole, that a host cluster then takes as its group's fast cluster (a string).
    INFO("the fast cluster stepped whole: " << whole);
    typename Cluster<TestType>::Capacity fc{
        .banks = 0, .strings = 1, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 0};
    fc.max_participants = 4;
    bdsmtest::OwnedString<TestType> string(5, 1, 2.0 * kFs);
    const double pos[1] = {0.21};
    REQUIRE(bdsm::configure_cb_string(string.str, bdsmtest::plan::string_at(350.0, 5), pos) == Status::ok);
    bdsmtest::OwnedCluster<TestType> fast(fc, 2.0 * kFs);
    REQUIRE(fast.cluster.add_string(&string.str) == 0);
    REQUIRE(fast.cluster.prepare() == Status::ok);
    bdsm::HeapArena group_arena(bdsm::SubstepGroup<TestType>::required_bytes(5, 2));
    bdsm::SubstepGroup<TestType> group;
    REQUIRE(group.init(group_arena, &fast.cluster, 2, 5) == Status::ok);
    Side<TestType> host(270.0);
    OwnedJob<TestType> oj(room_for<TestType>({&b.cl(), &fast.cluster}, 4, 1));
    REQUIRE(oj.job.add_cluster(b.cl()) == 0);
    REQUIRE((whole ? oj.job.add_whole(fast.cluster) : oj.job.add_cluster(fast.cluster) == 1));
    REQUIRE(oj.job.prepare() == Status::ok);
    REQUIRE(oj.job.template bind_executor<SerialSync>(serial) == Status::ok);
    REQUIRE(host.cl().add_substep_group(&group) == 0);
    REQUIRE(host.cl().add_substep_string(0, 0, 0, 1) == 1);
    REQUIRE(host.cl().prepare() == Status::ok);
    REQUIRE(fast.cluster.owned_by_host());
    refuses(oj.job, Status::invalid_argument);
    CHECK(fast.cluster.sample_time() == 0);
    oj.job.dissolve();
    CHECK(oj.job.add_cluster(fast.cluster) == -1);
  }
  {
    // The claim order: a trailing unit before the driver it trails.
    OwnedJob<TestType> oj(room_for<TestType>({&b.cl(), &d.cl()}, 4, 0, 1));
    REQUIRE(oj.job.add_cluster(b.cl()) == 0);
    REQUIRE(oj.job.add_trailing(1, &trail));  // cluster 1 is not listed yet
    refuses(oj.job, Status::invalid_argument);
    REQUIRE(oj.job.add_cluster(d.cl()) == 1);  // its driver now stands behind the unit
    refuses(oj.job, Status::invalid_argument);
    oj.job.dissolve();
    REQUIRE(oj.job.add_cluster(b.cl()) == 0);
    REQUIRE(oj.job.add_cluster(d.cl()) == 1);
    REQUIRE(oj.job.add_trailing(1, &trail));
    REQUIRE(oj.job.prepare() == Status::ok);
    REQUIRE(oj.job.template bind_executor<SerialSync>(serial) == Status::ok);
    REQUIRE(one_job(serial, oj.job, 7, 1, false) == Status::ok);
    CHECK(trail.trails == 7);
    CHECK(trail.misplaced == 0);
    CHECK(trail.jobs == 1);
    oj.job.dissolve();
    b.cl().set_sample_time(0);
    d.cl().set_sample_time(0);
  }
  {
    // A trailing unit of a member's own where the capacity was made for clusters without one.
    OwnedJob<TestType> oj(room_for<TestType>({&a.cl()}, 4));
    REQUIRE(oj.job.add_cluster(d.cl(), &trail) == 0);
    CHECK(oj.job.prepare() == Status::out_of_memory);
    CHECK_FALSE(oj.job.prepared());
    CHECK(oj.job.clusters() == 1);
  }
  {
    // More units than the capacity was made for: a scene of 13 strings where one string's room was asked.
    PlanScene<TestType> big;
    big.build(4);
    typename Cluster<TestType>::Capacity one{
        .banks = 1, .strings = 1, .ports = 0, .junctions = 0, .contacts = 0, .terms = 0, .host_ports = 1};
    one.max_participants = 4;
    typename MultiClusterJob<TestType>::Capacity cap;
    cap.max_participants = 4;
    OwnedJob<TestType> oj(cap.add(one));
    REQUIRE(oj.job.add_cluster(big.cl()) == 0);
    CHECK(oj.job.prepare() == Status::out_of_memory);
    CHECK_FALSE(oj.job.prepared());
    CHECK(oj.job.clusters() == 1);
  }
}

namespace {

/// Hooks that call back into the running job: its own run_job, the cluster's, and a staging, each refused
/// (rule R12, and the input log the driver is reading).
template <class T>
struct NestedCalls : bdsm::NoJobHooks {
  MultiClusterJob<T>* job = nullptr;
  Cluster<T>* cluster = nullptr;
  int calls = 0;    ///< at_sample_end calls
  int refused = 0;  ///< of their calls, the refused ones (three each)
  // run_job is nonblocking; the staging too.
  template <bool Audit>
  void at_sample_end(int /*sample*/) noexcept BDSM_NONBLOCKING {
    ++calls;
    refused += job->template run_job<Audit>(1, 1) == Status::not_ready ? 1 : 0;
    refused += cluster->template run_job<Audit>(1, 1) == Status::not_ready ? 1 : 0;
    refused += cluster->stage_bank_effort(0, 0, 0, 0.1) == Status::not_ready ? 1 : 0;
  }
};

}  // namespace

// Claim: a job of several clusters is refused outside its bounds, running nothing and keeping every staged
// input: not_ready unprepared, unbound, outside a block and from inside itself (a hook); invalid_argument
// for no sample, for more than any one member has left before its control tick, each on its own clock (one
// member 5 samples past its tick, one 20: a negative clock), for an input staged at a sample the job does
// not reach, for no participant and for more than the executor has. bind_executor refuses an executor above
// the capacity's bound, and SerialSync on more than one participant, keeping the binding. A member stepped
// whole bounds nothing (its serial step crosses its own ticks) and takes no staged input: no driver would add
// it. set_preference refuses an index that names no per-sample member. Method: the calls in turn; the clocks
// and the staged inputs read after each; the whole member's clock 2 samples before its tick.
TEMPLATE_TEST_CASE("a job's refusals: each member's own clock, the inputs kept", "[multi]", float, double) {
  SerialExecutor serial;
  LoneExecutor four(4);
  LoneExecutor five(5);
  Side<TestType> a(200.0), b(260.0), whole(330.0);
  a.cl().set_sample_time(5);
  b.cl().set_sample_time(-12);  // 20 past a tick
  whole.cl().set_sample_time(30);
  NestedCalls<TestType> nested;
  nested.cluster = &a.cl();
  OwnedJob<TestType> oj(room_for<TestType>({&a.cl(), &b.cl()}, 4, 1));
  MultiClusterJob<TestType>& job = oj.job;
  nested.job = &job;
  REQUIRE(job.add_cluster(a.cl(), &nested) == 0);
  REQUIRE(job.add_cluster(b.cl()) == 1);
  REQUIRE(whole.cl().stage_bank_effort(0, 0, 1, 0.25) == Status::ok);
  REQUIRE(job.add_whole(whole.cl()));
  CHECK(whole.cl().stage_bank_effort(0, 0, 1, 0.25) == Status::invalid_argument);
  CHECK(whole.cl().stage_string_effort(0, 0, 0, 0.25) == Status::invalid_argument);
  CHECK(whole.cl().staged_inputs() == 1);  // the one staged before, for a later job of its own
  CHECK(one_job(four, job, 1, 1, false) == Status::not_ready);  // unprepared
  CHECK(job.template bind_executor<SpinWait>(four) == Status::not_ready);
  REQUIRE(job.prepare() == Status::ok);
  CHECK(one_job(four, job, 1, 1, false) == Status::not_ready);  // unbound
  CHECK(job.template bind_executor<SpinWait>(five) == Status::invalid_argument);
  CHECK(job.template bind_executor<SerialSync>(four) == Status::invalid_argument);
  CHECK_FALSE(job.executor_bound());
  REQUIRE(job.template bind_executor<SpinWait>(four) == Status::ok);
  CHECK(job.template bind_executor<SpinWait>(five) == Status::invalid_argument);
  CHECK(job.executor_bound());
  CHECK(job.template run_job<false>(1, 1) == Status::not_ready);  // outside a block
  REQUIRE(a.cl().samples_to_tick() == 27);
  REQUIRE(b.cl().samples_to_tick() == 12);
  REQUIRE(b.cl().stage_bank_effort(9, 0, 1, 0.25) == Status::ok);
  const auto kept = [&] {
    CHECK(a.cl().sample_time() == 5);
    CHECK(b.cl().sample_time() == -12);
    CHECK(b.cl().staged_inputs() == 1);
    CHECK(whole.cl().sample_time() == 30);
    CHECK(nested.calls == 0);
  };
  CHECK(one_job(four, job, 0, 1, false) == Status::invalid_argument);
  CHECK(one_job(four, job, -3, 1, false) == Status::invalid_argument);
  CHECK(one_job(four, job, 13, 1, false) == Status::invalid_argument);  // past b's tick, not a's
  CHECK(one_job(four, job, 28, 1, false) == Status::invalid_argument);
  CHECK(one_job(four, job, 9, 1, false) == Status::invalid_argument);  // b's input is for sample 9
  CHECK(one_job(four, job, 12, 0, false) == Status::invalid_argument);
  CHECK(one_job(four, job, 12, 5, false) == Status::invalid_argument);
  // Preferred owners: the per-sample clusters', by their index; the one stepped whole has none.
  const int units = b.cl().job_plan().table_units(bdsm::JobTable::apply);
  REQUIRE(units > 0);
  std::vector<std::uint32_t> order(static_cast<std::size_t>(units));
  for (std::size_t u = 0; u < order.size(); ++u) order[u] = static_cast<std::uint32_t>(order.size() - 1 - u);
  const std::uint32_t starts[2] = {0, static_cast<std::uint32_t>(units)};
  CHECK(job.set_preference(1, bdsm::JobTable::apply, 1, order, starts) == Status::ok);
  for (const int none : {-1, 2})
    CHECK(job.set_preference(none, bdsm::JobTable::apply, 1, order, starts) == Status::invalid_argument);
  kept();
  REQUIRE(one_job(four, job, 12, 3, true) == Status::ok);
  CHECK(a.cl().sample_time() == 17);
  CHECK(b.cl().sample_time() == 0);
  CHECK(b.cl().staged_inputs() == 0);
  CHECK(whole.cl().sample_time() == 42);
  CHECK(whole.cl().staged_inputs() == 1);
  CHECK(nested.calls == 12);
  CHECK(nested.refused == 36);
  CHECK(job.last_fault() == Status::ok);
  // Bound elsewhere: the same job, on the serial executor.
  REQUIRE(job.template bind_executor<SerialSync>(serial) == Status::ok);
  REQUIRE(one_job(serial, job, 15, 1, false) == Status::ok);
  CHECK(one_job(serial, job, 1, 2, false) == Status::invalid_argument);
  job.unbind_executor();
  CHECK(one_job(serial, job, 1, 1, false) == Status::not_ready);
}

// Claim: who quiesces, and what is left. A member's prepare() quiesces the job's executor and leaves the job
// unprepared, its list and binding kept (its plan held the member's units), and the job runs again once
// prepared again; the job's own prepare() quiesces too. A member's init(), unbind_executor() and destruction
// quiesce it and dissolve the job: every member let go, nothing listed, the binding kept for the next list.
// The job's init(), one it refuses too, and its destruction quiesce it, let every member go and forget the
// binding; an init() reads nothing of the arena before. Cluster::quiesce() of a member is the job's. Method:
// a LoneExecutor counting its quiesce() calls around each call; the arena of a job overwritten before its
// next init().
TEMPLATE_TEST_CASE("who quiesces a job of several clusters, and what each call leaves of it", "[multi]",
                   float, double) {
  LoneExecutor ex(4);
  auto a = std::make_unique<Side<TestType>>(200.0);
  auto b = std::make_unique<Side<TestType>>(260.0);
  auto c = std::make_unique<Side<TestType>>(330.0);
  const auto cap = room_for<TestType>({&a->cl(), &b->cl()}, 4, 1);
  auto arena = std::make_unique<bdsm::HeapArena>(MultiClusterJob<TestType>::required_bytes(cap));
  auto job = std::make_unique<MultiClusterJob<TestType>>();
  REQUIRE(job->init(*arena, cap) == Status::ok);
  int q = 0;
  const auto quiesced = [&ex, &q] {
    const bool more = ex.quiesces() > q;
    q = ex.quiesces();
    return more;
  };
  const auto list = [&] {
    REQUIRE(job->add_cluster(a->cl()) == 0);
    REQUIRE(job->add_cluster(b->cl()) == 1);
    REQUIRE(job->add_whole(c->cl()));
    REQUIRE(job->prepare() == Status::ok);
  };
  const auto runs = [&] {
    const std::int64_t t = a->cl().sample_time();
    REQUIRE(one_job(ex, *job, 1, 4, false) == Status::ok);
    CHECK(a->cl().sample_time() == t + 1);
    CHECK(b->cl().sample_time() == t + 1);
    CHECK(c->cl().sample_time() == t + 1);
  };
  const auto dissolved = [&] {
    CHECK(job->clusters() == 0);
    CHECK(job->wholes() == 0);
    CHECK_FALSE(job->prepared());
    CHECK(one_job(ex, *job, 1, 1, false) == Status::not_ready);
    for (Side<TestType>* s : {a.get(), b.get(), c.get()})
      if (s != nullptr) CHECK_FALSE(s->cl().in_multi_cluster_job());
  };
  list();
  REQUIRE(job->template bind_executor<SpinWait>(ex) == Status::ok);
  runs();
  (void)quiesced();
  // A member's prepare(), per sample or whole: the job stale, then whole again.
  for (Side<TestType>* s : {b.get(), c.get(), a.get()}) {
    REQUIRE(s->cl().prepare() == Status::ok);
    CHECK(quiesced());
    CHECK_FALSE(job->prepared());
    CHECK(job->clusters() == 2);
    CHECK(job->executor_bound());
    CHECK(one_job(ex, *job, 1, 1, false) == Status::not_ready);
    REQUIRE(job->prepare() == Status::ok);
    CHECK(quiesced());
    runs();
  }
  b->cl().quiesce();
  CHECK(quiesced());
  // Leaving calls: the job dissolved, its binding kept.
  b->cl().unbind_executor();
  CHECK(quiesced());
  dissolved();
  CHECK(job->executor_bound());
  list();
  runs();
  (void)quiesced();
  auto again =
      std::make_unique<bdsm::HeapArena>(Cluster<TestType>::required_bytes(Side<TestType>::capacity(4, 0)));
  REQUIRE(c->cl().init(*again, Side<TestType>::capacity(4, 0), kFs) == Status::ok);
  CHECK(quiesced());
  dissolved();
  c.reset();
  c = std::make_unique<Side<TestType>>(330.0);
  a->cl().set_sample_time(0);
  b->cl().set_sample_time(0);
  list();
  runs();
  (void)quiesced();
  b.reset();  // a member destroyed
  CHECK(quiesced());
  dissolved();
  b = std::make_unique<Side<TestType>>(260.0);
  a->cl().set_sample_time(0);
  c->cl().set_sample_time(0);
  list();
  runs();
  (void)quiesced();
  // The job initialized again, on another arena, the first one's bytes gone.
  auto other = std::make_unique<bdsm::HeapArena>(MultiClusterJob<TestType>::required_bytes(cap));
  job->quiesce();
  arena->reset();
  const std::span<std::byte> junk =
      arena->template alloc<std::byte>(MultiClusterJob<TestType>::required_bytes(cap));
  std::fill(junk.begin(), junk.end(), std::byte{0xA5});
  (void)quiesced();
  REQUIRE(job->init(*other, cap) == Status::ok);
  CHECK(quiesced());
  CHECK_FALSE(job->executor_bound());
  dissolved();
  list();
  REQUIRE(job->template bind_executor<SpinWait>(ex) == Status::ok);
  runs();
  (void)quiesced();
  // An init() refused for its capacity: the job uninitialized and unbound, its members let go.
  auto bad = cap;
  bad.whole = -1;
  CHECK(job->init(*other, bad) == Status::invalid_argument);
  CHECK(quiesced());
  CHECK_FALSE(job->initialized());
  CHECK_FALSE(job->executor_bound());
  dissolved();
  other->reset();
  REQUIRE(job->init(*other, cap) == Status::ok);
  list();
  REQUIRE(job->template bind_executor<SpinWait>(ex) == Status::ok);
  runs();
  (void)quiesced();
  job.reset();  // the job destroyed before its members
  CHECK(quiesced());
  for (Side<TestType>* s : {a.get(), b.get(), c.get()}) CHECK_FALSE(s->cl().in_multi_cluster_job());
}

// ---------------------------------------------------------------------------------------------------
// The assemblies
// ---------------------------------------------------------------------------------------------------

namespace {

/// The cases' chord: two keys, one sub-stepped, its cluster's participant bound `bound`.
bdsm::KeyChordSpec chord_spec(int bound) {
  bdsm::KeyChordSpec cs;
  cs.fs = kFs;
  cs.keys = 2;
  for (int k = 0; k < 2; ++k) {
    cs.key[k] = bdsm::default_piano_key(100 - k, kFs);
    cs.key[k].substeps = k == 0 ? 2 : 0;
  }
  cs.max_participants = bound;
  return cs;
}

/// Where an assembly stands in the job of the case below.
enum class Place : std::uint8_t {
  main,     ///< per sample, the job's first cluster: participant 0 drives it
  claimed,  ///< per sample, its driver a unit whichever participant claims
  whole,    ///< its process() of the job's samples as one unit
};
constexpr Place kPlaces[3] = {Place::main, Place::claimed, Place::whole};  ///< each once, in list order

/// An observer that counts what it is told.
struct CallCount {
  int calls = 0;  ///< begin_sample's and end_sample's calls
  /// Counted.
  void begin_sample(int /*k*/, bool /*audited*/) noexcept BDSM_NONBLOCKING { ++calls; }
  /// Counted.
  void end_sample(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept BDSM_NONBLOCKING {
    ++calls;
  }
};

/// An assembly of the case below and its serial twin, with a job's output of each; and, where the job steps
/// the assembly whole, its unit (bdsm::WholeJobUnit). A BridgeKey has two channels, the others one.
template <class T, class Key>
struct Seat {
  static constexpr bool kBridge = std::is_same_v<Key, bdsm::BridgeKey<T>>;  ///< a BridgeKey
  static constexpr bool kChord = std::is_same_v<Key, bdsm::KeyChord<T>>;    ///< a KeyChord: no telemetry
  static constexpr int kChannels = kBridge ? 2 : 1;                         ///< its output channels
  static constexpr int kMost = 2 * bdsm::kControlPeriod;                    ///< the longest process() call
  std::unique_ptr<Key> key = std::make_unique<Key>();                       ///< the assembly in the job
  std::unique_ptr<Key> twin = std::make_unique<Key>();                      ///< its serial twin
  Place place = Place::main;                                                ///< where list() last put it
  float out[2][kMost] = {};                                                 ///< the last output, per channel
  float want[2][kMost] = {};                                                ///< the twin's
  double energy[kMost] = {};                                                ///< its own jobs' telemetry
  CallCount heard;                                                          ///< its own jobs' observer
  /// What hands `energy` over (a chord's stays unused); a member, so that a call kept too long writes there.
  std::conditional_t<kBridge, bdsm::BridgeKeyTelemetry, bdsm::KeyTelemetry> telemetry{};

  /// n samples of the assembly's process() with all that a call may bring: outputs, telemetry, an observer.
  void process_heard(int n) {
    telemetry.energy = energy;
    if constexpr (kBridge)
      key->process(out[0], out[1], n, &telemetry, &heard);
    else if constexpr (kChord)
      key->process(out[0], n, &heard);
    else
      key->process(out[0], n, &telemetry, &heard);
  }
  /// Its cluster, for the job's capacity.
  [[nodiscard]] const Cluster<T>& cluster() const { return std::as_const(*key).cluster(); }
  /// Listed in `job` at `at`: its index per sample, 0 whole, -1 refused.
  int list(MultiClusterJob<T>& job, Place at) {
    place = at;
    if (at == Place::whole) return key->join_whole(job, this) ? 0 : -1;
    return key->join(job);
  }
  /// The buffers of the next job, where the job's hooks write them.
  void open() {
    if (place == Place::whole) return;
    if constexpr (kBridge)
      key->open_job(out[0], out[1]);
    else
      key->open_job(out[0]);
  }
  /// n samples of `of`'s serial process() into `to`.
  template <bool Audit>
  static void process(Key& of, float (&to)[2][kMost], int n) noexcept BDSM_NONBLOCKING {
    if constexpr (kBridge)
      of.template process<Audit>(to[0], to[1], n);
    else
      of.template process<Audit>(to[0], n);
  }
  /// The whole unit's work: the key's serial process().
  template <bool Audit>
  void run(int samples) noexcept BDSM_NONBLOCKING {
    process<Audit>(*key, out, samples);
  }
  /// Nothing mixed: the case compares `out`.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
};

}  // namespace

// Claim: an assembly joins a job of several clusters per sample (join, with the hooks its own jobs call; its
// buffers from open_job) or whole (join_whole, a unit calling its process()), and its output is its serial
// twin's; before its first open_job there a per-sample one steps and writes nowhere, neither outputs nor
// telemetry, and calls no observer, though jobs of its own had them before (they may be gone); a join() that
// is refused leaves the buffers just opened; joined() and BridgeKey's outputs_deferred() say so; process()
// between two jobs steps it alone, as its twin. Method: a BridgeKey (its outputs trailing at a bound of 4, on
// the driver at 1), a KeyChord and a StringKey, each first through jobs of its own, then all in one job, each
// in turn as its main cluster, a claimed one and one stepped whole, against twins; a job before any open_job,
// all that the calls before brought marked; then 300 samples a turn in jobs to each tick, some audited, the
// string key struck within them; exact bits of the float outputs and of the audited balance. (Every state and
// double: T21's joint scenes.)
TEMPLATE_TEST_CASE("the assemblies in a job of several clusters: join, join_whole, open_job", "[multi]",
                   float, double) {
  using Bridge = bdsm::BridgeKey<TestType>;
  using Chord = bdsm::KeyChord<TestType>;
  using String = bdsm::StringKey<TestType>;
  for (const int bound : {4, 1})
    for (int turn = 0; turn < 3; ++turn) {
      INFO("participant bound " << bound << ", turn " << turn);
      LoneExecutor ex(bound);
      bdsm::BridgeKeySpec bs = bdsm::default_bridge_key(72, kFs);
      bs.key.max_participants = bound;
      const bdsm::KeyChordSpec cs = chord_spec(bound);
      bdsm::StringKeySpec ss = bdsm::default_piano_key(88, kFs);
      ss.max_participants = bound;
      bdsm::HeapArena arena(
          2 * (Bridge::required_bytes(bs) + Chord::required_bytes(cs) + String::required_bytes(ss)));
      Seat<TestType, Bridge> bridge;
      Seat<TestType, String> string;
      Seat<TestType, Chord> chord;
      for (Bridge* k : {bridge.key.get(), bridge.twin.get()}) REQUIRE(k->init(arena, bs) == Status::ok);
      for (String* k : {string.key.get(), string.twin.get()}) REQUIRE(k->init(arena, ss) == Status::ok);
      for (Chord* k : {chord.key.get(), chord.twin.get()}) REQUIRE(k->init(arena, cs) == Status::ok);
      // Turn 0: the bridge key main, the string key claimed, the chord whole; then each moves on by one.
      const auto each = [&](auto&& f) {
        f(bridge, kPlaces[turn]);
        f(string, kPlaces[(turn + 1) % 3]);
        f(chord, kPlaces[(turn + 2) % 3]);
      };
      typename MultiClusterJob<TestType>::Capacity cap;
      cap.max_participants = bound;
      cap.whole = 1;
      cap.objects = Bridge::kJobObjects + Chord::kJobObjects + String::kJobObjects;
      each([&](auto& x, Place at) {
        if (at != Place::whole) cap.add(x.cluster().capacity());
      });
      for (Bridge* k : {bridge.key.get(), bridge.twin.get()}) REQUIRE(k->strike_velocity(90.0));
      for (Chord* k : {chord.key.get(), chord.twin.get()})
        for (int i = 0; i < cs.keys; ++i) REQUIRE(k->strike_velocity(i, 110.0));
      // A control period and a half each through two jobs of its own, with buffers, telemetry and an observer
      // that a job of several must forget, and the second job's place in the call.
      constexpr int kHalf = bdsm::kControlPeriod / 2;
      constexpr int kOwn = bdsm::kControlPeriod + kHalf;
      each([&](auto& x, Place) {
        using X = std::remove_reference_t<decltype(x)>;
        REQUIRE(x.key->template bind_executor<SpinWait>(ex) == Status::ok);
        REQUIRE(ex.begin_block(~std::uint64_t{0}, bound) == Status::ok);
        x.process_heard(kOwn);
        ex.end_block();
        CHECK(x.heard.calls == 2 * kOwn);
        CHECK(x.key->last_job_status() == Status::ok);
        x.key->unbind_executor();
        X::template process<false>(*x.twin, x.want, kOwn);
      });
      OwnedJob<TestType> oj(cap);
      for (const Place place : kPlaces)
        each([&](auto& x, Place at) {
          if (at == place) REQUIRE(x.list(oj.job, at) == (at == Place::claimed ? 1 : 0));
        });
      REQUIRE(oj.job.prepare() == Status::ok);
      REQUIRE(oj.job.template bind_executor<SpinWait>(ex) == Status::ok);
      // The other half before any open_job: every member steps, and only the whole one's unit writes.
      each([](auto& x, Place) {
        for (float (&channel)[std::remove_reference_t<decltype(x)>::kMost] : x.out)
          std::fill(std::begin(channel), std::end(channel), 7.0f);
        std::fill(std::begin(x.energy), std::end(x.energy), 7.0);
        x.heard.calls = 0;
      });
      REQUIRE(one_job(ex, oj.job, kHalf, bound, false) == Status::ok);
      each([](auto& x, Place at) {
        using X = std::remove_reference_t<decltype(x)>;
        X::template process<false>(*x.twin, x.want, kHalf);
        for (int c = 0; c < 2; ++c)
          for (int i = 0; i < X::kMost; ++i) {
            const bool written = at == Place::whole && c < X::kChannels && i < kHalf;
            CHECK(bits(x.out[c][i]) == bits(written ? x.want[c][i] : 7.0f));
          }
        CHECK(std::all_of(std::begin(x.energy), std::end(x.energy), [](double e) { return e == 7.0; }));
        CHECK(x.heard.calls == 0);
      });
      each([&](auto& x, Place at) {
        CHECK(x.key->joined() == (at != Place::whole));
        CHECK(x.key->template bind_executor<SpinWait>(ex) == Status::invalid_argument);
      });
      CHECK(bridge.key->outputs_deferred() == (bound > 1 && bridge.place != Place::whole));
      std::uint64_t seen[3] = {};
      for (int k = 0; k < 300;) {
        if (k == 96)
          for (String* x : {string.key.get(), string.twin.get()}) REQUIRE(x->strike_velocity(80.0));
        const int n = std::min(bridge.cluster().samples_to_tick(), 300 - k);
        const bool audit = (k / 32) % 3 == 1;
        each([&oj](auto& x, Place) {
          x.open();
          REQUIRE(x.key->join(oj.job) == -1);  // a member already: refused, the buffers just opened stay
        });
        REQUIRE(one_job(ex, oj.job, n, 1 + (k / 32) % bound, audit) == Status::ok);
        int which = 0;
        each([&](auto& x, Place) {
          using X = std::remove_reference_t<decltype(x)>;
          if (audit)
            X::template process<true>(*x.twin, x.want, n);
          else
            X::template process<false>(*x.twin, x.want, n);
          INFO("job at sample " << k << ", assembly " << which);
          for (int c = 0; c < X::kChannels; ++c)
            for (int i = 0; i < n; ++i) {
              REQUIRE(bits(x.out[c][i]) == bits(x.want[c][i]));
              seen[which] += x.want[c][i] != 0.0f ? 1U : 0U;
            }
          REQUIRE(bits(x.key->max_balance_error()) == bits(x.twin->max_balance_error()));
          ++which;
        });
        k += n;
      }
      for (const std::uint64_t n : seen) CHECK(n > 150);
      // Between two jobs an assembly may be stepped alone, by its process(): serially, as its twin.
      each([](auto& x, Place) {
        using X = std::remove_reference_t<decltype(x)>;
        X::template process<false>(*x.key, x.out, 1);
        X::template process<false>(*x.twin, x.want, 1);
        CHECK(bits(x.out[0][0]) == bits(x.want[0][0]));
      });
    }
}

// Claim: what an assembly refuses of a job of several clusters, and what its own plan-time calls leave of it:
// one that is not ready() joins none; a key or a chord, joined or joined whole, is refused beside a cluster
// whose owner declares its bridge or its output tail (a declared part held twice); kJobObjects is the room
// its declarations take; its init(), unbind_executor() and end dissolve the job. Method: a BridgeKey, a
// StringKey and a KeyChord, the calls in turn, at a bound of 4 and of 1.
TEMPLATE_TEST_CASE("an assembly not ready joins no job; its init, unbind and end dissolve the one it is in",
                   "[multi]", float, double) {
  using Bridge = bdsm::BridgeKey<TestType>;
  using Chord = bdsm::KeyChord<TestType>;
  using String = bdsm::StringKey<TestType>;
  for (const int bound : {4, 1}) {
    INFO("participant bound " << bound);
    bdsm::BridgeKeySpec bs = bdsm::default_bridge_key(72, kFs);
    bs.key.max_participants = bound;
    const bdsm::KeyChordSpec cs = chord_spec(bound);
    bdsm::StringKeySpec ss = bdsm::default_piano_key(88, kFs);
    ss.max_participants = bound;
    bdsm::HeapArena arena(Bridge::required_bytes(bs) + Chord::required_bytes(cs) +
                          String::required_bytes(ss));
    Seat<TestType, Bridge> bridge;
    Seat<TestType, String> string;
    Seat<TestType, Chord> chord;
    typename MultiClusterJob<TestType>::Capacity cap;
    cap.max_participants = bound;
    cap.whole = 1;
    cap.objects = Bridge::kJobObjects + Chord::kJobObjects + String::kJobObjects;
    {
      typename Cluster<TestType>::Capacity any = Side<TestType>::capacity(bound, 1);
      OwnedJob<TestType> oj(typename MultiClusterJob<TestType>::Capacity(cap).add(any));
      for (const Place at : {Place::main, Place::whole}) {
        CHECK(bridge.list(oj.job, at) == -1);
        CHECK(string.list(oj.job, at) == -1);
        CHECK(chord.list(oj.job, at) == -1);
      }
      CHECK(oj.job.clusters() + oj.job.wholes() == 0);
    }
    REQUIRE(bridge.key->init(arena, bs) == Status::ok);
    REQUIRE(string.key->init(arena, ss) == Status::ok);
    REQUIRE(chord.key->init(arena, cs) == Status::ok);
    cap.add(bridge.cluster().capacity()).add(string.cluster().capacity());
    // A part declared twice: another cluster whose owner says it holds a bridge, or the key's tail; and what
    // no one else holds, taken.
    const auto refused_beside = [&](auto& seat, const void* part, bool held) {
      Side<TestType> side(200.0, bound);
      const void* const holds[1] = {part};
      auto wide = cap;
      wide.objects += 1;
      OwnedJob<TestType> shared(wide.add(side.cl().capacity()));
      for (const Place at : {Place::claimed, Place::whole}) {
        INFO("stepped whole " << (at == Place::whole));
        REQUIRE(shared.job.add_cluster(side.cl(), static_cast<bdsm::NoJobHooks*>(nullptr), holds) == 0);
        REQUIRE(seat.list(shared.job, at) == (at == Place::whole ? 0 : 1));
        CHECK(shared.job.prepare() == (held ? Status::invalid_argument : Status::ok));
        shared.job.dissolve();
      }
    };
    refused_beside(bridge, &std::as_const(*bridge.key).tail(), true);
    refused_beside(bridge, &std::as_const(*bridge.key).bridge(), true);
    refused_beside(chord, &std::as_const(*chord.key).bridge(), true);
    refused_beside(bridge, &std::as_const(*chord.key).bridge(), false);
    CHECK_FALSE(bridge.key->joined());
    CHECK_FALSE(bridge.key->outputs_deferred());
    // init(), unbind_executor() and the end of a key: the job dissolved.
    OwnedJob<TestType> oj(cap);
    const auto listed = [&] {
      REQUIRE(bridge.list(oj.job, Place::main) == 0);
      REQUIRE(string.list(oj.job, Place::claimed) == 1);
      REQUIRE(chord.list(oj.job, Place::whole) == 0);
      REQUIRE(oj.job.prepare() == Status::ok);
    };
    listed();
    bridge.key->unbind_executor();
    CHECK(oj.job.clusters() == 0);
    listed();
    bdsm::HeapArena second(String::required_bytes(ss));
    REQUIRE(string.key->init(second, ss) == Status::ok);
    CHECK(oj.job.clusters() + oj.job.wholes() == 0);
    listed();
    chord.key.reset();
    CHECK(oj.job.clusters() + oj.job.wholes() == 0);
    CHECK_FALSE(bridge.key->joined());
  }
}

// Claim: a BridgeKey's radiation telemetry has its serial twin's bits where some jobs and calls record it and
// others skip it, whatever comes between open_job() and the job, and where a call's own job is refused and
// its samples step serially. A pressure is a difference from the sample before, so the first one recorded
// after samples that skipped it needs the velocities of just before its step (ready_radiation): a process()
// call between open_job() and run_job() moves them. Method: a key with the volume-velocity output, which
// computes the radiation only where it is recorded, at a bound of 4 (its outputs trail) and of 1, and its
// twin, struck; 120 rounds of open_job(), a process() call of 0 to 5 samples alone and a job of 1 to 8; then
// 60 calls of 8 samples through jobs of its own, half of them outside a block, where the job is refused; each
// job and call recording or not by a draw; exact bits of the output and of both mics' pressures. Coverage:
// recording after a job or call that did not, and the other way round.
TEMPLATE_TEST_CASE("a BridgeKey's radiation is exact across jobs and calls that skip it", "[multi]", float,
                   double) {
  using Bridge = bdsm::BridgeKey<TestType>;
  for (const int bound : {4, 1}) {
    INFO("participant bound " << bound);
    LoneExecutor ex(bound);
    bdsm::BridgeKeySpec bs = bdsm::default_bridge_key(84, kFs);
    bs.output = bdsm::BridgeKeyOutput::volume_velocity;
    bs.key.max_participants = bound;
    bdsm::HeapArena arena(2 * Bridge::required_bytes(bs));
    auto key = std::make_unique<Bridge>();
    auto twin = std::make_unique<Bridge>();
    for (Bridge* k : {key.get(), twin.get()}) {
      REQUIRE(k->init(arena, bs) == Status::ok);
      REQUIRE(k->strike_velocity(100.0));
    }
    OwnedJob<TestType> oj(
        room_for<TestType>({&std::as_const(*key).cluster()}, bound, 0, 0, Bridge::kJobObjects));
    REQUIRE(key->join(oj.job) == 0);
    REQUIRE(oj.job.prepare() == Status::ok);
    REQUIRE(oj.job.template bind_executor<SpinWait>(ex) == Status::ok);
    std::mt19937 rng(77U + static_cast<unsigned>(bound));
    float out[2][8] = {};
    float pressure[2][2][8] = {};  // per key and mic
    bdsm::BridgeKeyTelemetry record[2];
    for (int k = 0; k < 2; ++k)
      for (int m = 0; m < 2; ++m) record[k].radiation[m] = pressure[k][m];
    int starts = 0, stops = 0, sounding = 0;
    for (int round = 0; round < 120; ++round) {
      INFO("round " << round);
      const bool job_records = (rng() & 1U) != 0;
      const bool alone_records = (rng() & 1U) != 0;
      const int alone = static_cast<int>(rng() % 6U);
      key->open_job(out[0], nullptr, job_records ? &record[0] : nullptr);
      key->process(nullptr, nullptr, alone, alone_records ? &record[0] : nullptr);
      twin->process(nullptr, nullptr, alone, alone_records ? &record[1] : nullptr);
      const int left = std::as_const(*key).cluster().samples_to_tick();
      const int n = std::min(left, 1 + static_cast<int>(rng() % 8U));
      REQUIRE(one_job(ex, oj.job, n, bound, round % 3 == 0) == Status::ok);
      twin->process(out[1], nullptr, n, job_records ? &record[1] : nullptr);
      for (int i = 0; i < n; ++i) {
        REQUIRE(bits(out[0][i]) == bits(out[1][i]));
        for (int m = 0; m < 2; ++m) REQUIRE(bits(pressure[0][m][i]) == bits(pressure[1][m][i]));
        sounding += pressure[1][0][i] != 0.0f ? 1 : 0;
      }
      starts += alone > 0 && job_records && !alone_records ? 1 : 0;
      stops += alone > 0 && !job_records && alone_records ? 1 : 0;
    }
    CHECK(starts > 10);
    CHECK(stops > 10);
    CHECK(sounding > 100);
    // Through jobs of its own (unbinding takes it out of the job of several).
    key->unbind_executor();
    REQUIRE(key->template bind_executor<SpinWait>(ex) == Status::ok);
    bool before = false;
    int refused_starts = 0;
    for (int round = 0; round < 60; ++round) {
      INFO("jobs of its own, round " << round);
      const bool records = (rng() & 1U) != 0;
      const bool outside = (rng() & 1U) != 0;
      if (!outside) REQUIRE(ex.begin_block(~std::uint64_t{0}, bound) == Status::ok);
      key->process(out[0], nullptr, 8, records ? &record[0] : nullptr);
      if (!outside) ex.end_block();
      REQUIRE(key->last_job_status() == (outside ? Status::not_ready : Status::ok));
      twin->process(out[1], nullptr, 8, records ? &record[1] : nullptr);
      for (int i = 0; i < 8; ++i) {
        REQUIRE(bits(out[0][i]) == bits(out[1][i]));
        for (int m = 0; m < 2; ++m) REQUIRE(bits(pressure[0][m][i]) == bits(pressure[1][m][i]));
      }
      refused_starts += outside && records && !before ? 1 : 0;
      before = records;
    }
    CHECK(refused_starts > 2);
  }
}

// ---------------------------------------------------------------------------------------------------
// The bits, and the mix
// ---------------------------------------------------------------------------------------------------

namespace {

/// How a member stands in the job.
enum class Role : std::uint8_t {
  driver,    ///< per sample, its hooks without a trail (HookLog)
  trailing,  ///< per sample, its output made by its hooks' trailing unit (MixHooks)
  whole,     ///< stepped whole by a unit (MixUnit)
  bare,      ///< stepped whole by itself (add_whole's second form): nothing mixed
};
/// Stepped whole, by a unit or by itself.
constexpr bool is_whole(Role r) { return r == Role::whole || r == Role::bare; }

/// A member's output, one double per sample (string 0's boundary velocity times a gain), added into the job's
/// mix by after_job: the hooks of a per-sample member (captured at the sample's end, made by the trail) and
/// the unit of one stepped whole. Adds of several members round by their order, which the mix then shows. It
/// counts its calls, and those with Audit on, for the case to hold against the jobs it ran.
template <class T>
struct MixPart {
  const PlanScene<T>* scene = nullptr;     ///< the member's scene
  double gain = 1.0;                       ///< its gain in the mix
  double* mix = nullptr;                   ///< the job's mix, [kControlPeriod], or null: nothing mixed
  double seen[bdsm::kControlPeriod] = {};  ///< the captures
  double out[bdsm::kControlPeriod] = {};   ///< the member's output
  int mixed = 0;                           ///< after_job calls
  int mixed_audited = 0;                   ///< those with Audit on
  int made = 0;                            ///< samples of the output made: the trail's, or the whole unit's
  int made_audited = 0;                    ///< those with Audit on
  /// The output now: string 0's boundary velocity.
  [[nodiscard]] double output() const noexcept BDSM_NONBLOCKING {
    return static_cast<double>(scene->strings[0]->v_b());
  }
  /// Sample s of the output, by whoever makes it.
  template <bool Audit>
  void make(int s, double x) noexcept BDSM_NONBLOCKING {
    out[s] = x;
    ++made;
    made_audited += Audit ? 1 : 0;
  }
  /// Its samples' output into the mix, as after_job adds it.
  template <bool Audit>
  void add(int samples) noexcept BDSM_NONBLOCKING {
    ++mixed;
    mixed_audited += Audit ? 1 : 0;
    if (mix != nullptr)
      for (int s = 0; s < samples; ++s) mix[s] += gain * out[s];
  }
};
/// A per-sample member's output (bdsm::TrailingJobHooks): its driver captures it, its trailing unit makes it.
template <class T>
struct MixHooks : bdsm::NoJobHooks, MixPart<T> {
  /// The capture of sample s, on the member's driver.
  template <bool Audit>
  void at_sample_end(int s) noexcept BDSM_NONBLOCKING {
    this->seen[s] = this->output();
  }
  /// Sample s of the output, on the trailing unit's participant.
  template <bool Audit>
  void trail(int s) noexcept BDSM_NONBLOCKING {
    this->template make<Audit>(s, this->seen[s]);
  }
  /// The output mixed, on participant 0.
  template <bool Audit>
  void after_job(int samples) noexcept BDSM_NONBLOCKING {
    this->template add<Audit>(samples);
  }
};
/// A further trailing unit of a member (MultiClusterJob::add_trailing): its driver's captures again, into an
/// output and a mix of its own.
template <class T>
struct MixTrail : MixPart<T> {
  const MixHooks<T>* of = nullptr;  ///< the member's hooks, whose captures it reads
  /// Sample s of its output.
  template <bool Audit>
  void trail(int s) noexcept BDSM_NONBLOCKING {
    this->template make<Audit>(s, of->seen[s]);
  }
  /// Its output mixed, on participant 0.
  template <bool Audit>
  void after_job(int samples) noexcept BDSM_NONBLOCKING {
    this->template add<Audit>(samples);
  }
};
/// The output of a member stepped whole (bdsm::WholeJobUnit), made as it is stepped.
template <class T>
struct MixUnit : MixPart<T> {
  Cluster<T>* cluster = nullptr;  ///< the member's cluster
  /// The job's samples, by the cluster's serial step.
  template <bool Audit>
  void run(int samples) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < samples; ++s) {
      cluster->template step<Audit>();
      this->template make<Audit>(s, this->output());
    }
  }
  /// The output mixed, on participant 0.
  template <bool Audit>
  void after_job(int samples) noexcept BDSM_NONBLOCKING {
    this->template add<Audit>(samples);
  }
};

/// One member of a crew: a scene the job steps (b), its serial twin (a), its role, and what the job calls.
template <class T>
struct Member {
  std::unique_ptr<PlanScene<T>> a;  ///< the serial twin's scene
  std::unique_ptr<PlanScene<T>> b;  ///< the job's
  Role role = Role::driver;         ///< its role
  HookLog log;                      ///< a driver's hooks (no trail)
  MixHooks<T> hooks;                ///< a trailing member's
  MixUnit<T> unit;                  ///< a whole member's

  /// Both twins built with a participant bound of `bound`: b's board split and two of its strings, one more a
  /// unit, where `split`; a trailing unit in b's plan.
  void build(int bound, Role r, bool split) {
    role = r;
    a = std::make_unique<PlanScene<T>>();
    b = std::make_unique<PlanScene<T>>();
    a->build(bound);
    if (split) {
      b->set_split(3, 2);
      b->set_forms({{1, false, 2, 2}, {8, false, 2, 1}, {9, true, 1, 1}});
    }
    b->set_trailing(true);
    b->build(bound);
    hooks.scene = b.get();
    unit.scene = b.get();
    unit.cluster = &b->cl();
  }
  /// Listed in `job` by its role. The index of a per-sample member, 0 for a whole one; -1: refused.
  int list(MultiClusterJob<T>& job) {
    if (role == Role::whole) return job.add_whole(b->cl(), &unit) ? 0 : -1;
    if (role == Role::bare) return job.add_whole(b->cl()) ? 0 : -1;
    if (role == Role::trailing) return job.add_cluster(b->cl(), &hooks);
    return job.add_cluster(b->cl(), &log);
  }
  /// Both twins' states alike, bit for bit.
  [[nodiscard]] bool same() const { return bdsmtest::plan::same_bits(a->snapshot(), b->snapshot()); }
};

}  // namespace

// Claim: a job of several clusters gives each member the bits of its serial twin (every state, the contacts'
// and the audit's, signed zeros included), whatever its role (participant 0's driver, a claimed driver, its
// outputs in a trailing unit or not, a cluster stepped whole by a unit or by itself), with the hooks around
// each of its samples, its staged inputs at their samples and its clock its own, a whole one's crossing ticks
// inside a job; and participant 0 mixes the units' outputs in plan order: each claimed driver's own trailing
// unit, each whole cluster and each further trailing unit (add_trailing) in the order they were listed, the
// main cluster's last. Every unit's work and mix is called once per job, with the job's Audit. And each
// per-sample member's units have the preferred owners of its own jobs (LPT's, by their costs) at every cap.
// Method: six PlanScene twins, one claimed cluster's parts in rows and the other members' split and in the
// strings form, their clocks started apart, in jobs of random length, cap and Audit through the serial
// executor (SerialSync and SpinWait) and an executor of 8 whose workers never come, 1,200 samples each; exact
// bits; the mix against the twins' outputs added in plan order, another order shown to differ; the preference
// maps read entry by entry, some of them shown to differ from the ones the protocol's init() leaves (the
// units in order).
TEMPLATE_TEST_CASE("a job of several clusters gives each its serial twin's bits, the mix in plan order",
                   "[multi]", float, double) {
  constexpr int kMembers = 6;
  constexpr Role kRoles[kMembers] = {Role::trailing, Role::driver, Role::whole,
                                     Role::trailing, Role::whole,  Role::bare};
  for (int run = 0; run < 3; ++run) {
    INFO("executor " << run);
    SerialExecutor serial;
    LoneExecutor lone(8);
    std::vector<Member<TestType>> m(kMembers);
    MixTrail<TestType> further;  // a further trailing unit of member 3, listed after every member
    typename MultiClusterJob<TestType>::Capacity cap;
    cap.max_participants = 8;
    cap.whole = 3;
    cap.trailing = 1;
    double mix[bdsm::kControlPeriod] = {};
    std::mt19937 rng(300U + static_cast<unsigned>(run));
    for (int i = 0; i < kMembers; ++i) {
      Member<TestType>& x = m[static_cast<std::size_t>(i)];
      x.build(8, kRoles[i], i != 1);
      x.hooks.gain = x.unit.gain = 1.0 / (3.0 + 4.0 * i);
      x.hooks.mix = x.unit.mix = mix;
      for (PlanScene<TestType>* s : {x.a.get(), x.b.get()}) s->cl().set_sample_time(7 * i - 11);
      if (!is_whole(kRoles[i])) cap.add(x.b->cl().capacity());
    }
    further.of = &m[3].hooks;
    further.gain = 0.17;
    further.mix = mix;
    OwnedJob<TestType> oj(cap);
    for (Member<TestType>& x : m) REQUIRE(x.list(oj.job) >= 0);
    REQUIRE(oj.job.add_trailing(2, &further));  // member 3 is the job's cluster 2
    REQUIRE(oj.job.prepare() == Status::ok);
    // The mix's order, each unit's output by its member: the listed units (members 1 and 5 mix nothing), then
    // member 0's trail, the main cluster's.
    struct Mixed {
      int member;                     // whose output
      const MixPart<TestType>* part;  // the unit that makes and mixes it
    };
    const Mixed order[5] = {
        {2, &m[2].unit}, {3, &m[3].hooks}, {4, &m[4].unit}, {3, &further}, {0, &m[0].hooks}};
    // The preferred owners, as in each member's own job.
    int index = 0;
    int moved = 0;
    for (Member<TestType>& x : m) {
      if (is_whole(x.role)) continue;
      for (int t = 0; t < bdsm::kJobTables; ++t) {
        const auto table = static_cast<bdsm::JobTable>(t);
        const auto units = static_cast<std::uint32_t>(x.b->cl().job_plan().table_units(table));
        for (int c = 1; c <= 8; ++c)
          for (std::uint32_t u = 0; u <= units; ++u) {
            const std::uint32_t own = x.b->cl().job_preference(table, c, u);
            REQUIRE((own == ~std::uint32_t{0}) == (u == units));
            REQUIRE(oj.job.preference(index, table, c, u) == own);
            moved += u < units && own != u ? 1 : 0;
          }
      }
      ++index;
    }
    CHECK(index == oj.job.clusters());
    CHECK(moved > 0);
    bdsm::rt::Executor& ex = run < 2 ? static_cast<bdsm::rt::Executor&>(serial) : lone;
    REQUIRE((run == 0 ? oj.job.template bind_executor<SerialSync>(ex)
                      : oj.job.template bind_executor<SpinWait>(ex)) == Status::ok);
    int other_order = 0;
    int staged = 0;
    int jobs = 0, audited_jobs = 0, audited_samples = 0;
    int crossed = 0;  // jobs in which a cluster stepped whole passed its tick
    for (int done = 0; done < 1200;) {
      int n = bdsm::kControlPeriod;
      for (Member<TestType>& x : m)
        if (!is_whole(x.role)) n = std::min(n, x.b->cl().samples_to_tick());
      n = 1 + static_cast<int>(rng() % static_cast<unsigned>(n));
      for (Member<TestType>& x : m) crossed += is_whole(x.role) && n > x.b->cl().samples_to_tick() ? 1 : 0;
      const int cap_n = 1 + static_cast<int>(rng() % static_cast<unsigned>(ex.max_participants()));
      const bool audit = (rng() & 1U) != 0;
      for (int i = 0; i < kMembers; ++i) {
        Member<TestType>& x = m[static_cast<std::size_t>(i)];
        const std::int64_t t = done + 13 * i;  // each member's events at times of its own
        x.a->events(t);
        x.b->events(t);
        x.log.clear();
      }
      // A per-sample member's input inside the job, on its twin before that sample.
      const int at = static_cast<int>(rng() % static_cast<unsigned>(n));
      REQUIRE(m[1].b->cl().stage_bank_effort(at, 0, 2, 0.05) == Status::ok);
      ++staged;
      std::fill(std::begin(mix), std::end(mix), 0.0);
      REQUIRE(one_job(ex, oj.job, n, cap_n, audit) == Status::ok);
      REQUIRE(oj.job.last_fault() == Status::ok);
      // The twins, serially, their outputs kept.
      double out[kMembers][bdsm::kControlPeriod] = {};
      for (int i = 0; i < kMembers; ++i) {
        Member<TestType>& x = m[static_cast<std::size_t>(i)];
        for (int s = 0; s < n; ++s) {
          if (i == 1 && s == at) x.a->cl().external_bank_effort(0, 2, 0.05);
          serial_steps(x.a->cl(), 1, audit);
          out[i][s] = static_cast<double>(x.a->strings[0]->v_b());
        }
        INFO("member " << i << ", job at " << done << " of " << n << " samples, cap " << cap_n);
        REQUIRE(x.same());
      }
      REQUIRE(m[1].log.is_job(n, audit));
      for (int s = 0; s < n; ++s) {
        double want = 0.0;
        double reversed = 0.0;
        for (int k = 0; k < 5; ++k) {
          want += order[k].part->gain * out[order[k].member][s];
          reversed += order[4 - k].part->gain * out[order[4 - k].member][s];
        }
        REQUIRE(bits(mix[s]) == bits(want));
        other_order += bits(want) != bits(reversed) ? 1 : 0;
      }
      done += n;
      ++jobs;
      audited_jobs += audit ? 1 : 0;
      audited_samples += audit ? n : 0;
      for (const Mixed& x : order) {
        INFO("member " << x.member << "'s unit, after " << jobs << " jobs");
        REQUIRE(x.part->mixed == jobs);
        REQUIRE(x.part->mixed_audited == audited_jobs);
        REQUIRE(x.part->made == done);
        REQUIRE(x.part->made_audited == audited_samples);
      }
    }
    CHECK(other_order > 0);
    CHECK(staged > 0);
    CHECK(crossed > 0);
    CHECK(audited_jobs > 0);
    CHECK(audited_jobs < jobs);
  }
}

// ---------------------------------------------------------------------------------------------------
// The misuse fuzz (the API tier's one fuzz)
// ---------------------------------------------------------------------------------------------------

namespace {

/// What fuzz runs did, by kind, for the cases' coverage checks.
enum class Did : int {
  job,             ///< a job that ran
  whole_job,       ///< ... with a cluster stepped whole among its members
  crowd,           ///< ... of all three members
  refused_job,     ///< a run_job refused
  list,            ///< a member listed
  refused_list,    ///< a listing refused: no room, or in the job already
  prepare,         ///< the job prepared
  stale_prepare,   ///< its prepare() refused: no per-sample cluster
  bind,            ///< the job bound
  refused_bind,    ///< a binding refused
  unbind,          ///< the job's binding dropped
  own_bind,        ///< a member asked to take an executor of its own
  member_prepare,  ///< a member's cluster prepared again
  rebuild,         ///< a member's cluster initialized again
  destroy,         ///< a member destroyed and made anew
  dissolve,        ///< dissolve()
  init,            ///< the job initialized again, or replaced
  input,           ///< an input staged for a sample before its cluster's next tick
  late_input,      ///< ... at the tick or past it: no job reaches it until the clock moves
  refused_input,   ///< an input for a cluster stepped whole: refused
  alone,           ///< a member stepped serially between two jobs
  clock,           ///< a member's clock set
  map,             ///< new preferred owners for a member
  refused_map,     ///< ... of a job unprepared, or of a cluster it steps whole: refused
  count            ///< the number of kinds
};
/// How often each kind of thing was done.
struct FuzzCounts {
  int of[static_cast<std::size_t>(Did::count)] = {};  ///< by Did
  /// One more of kind `what`.
  void one(Did what) { ++of[static_cast<std::size_t>(what)]; }
  /// The counts of `o` added.
  void add(const FuzzCounts& o) {
    for (std::size_t k = 0; k < std::size(of); ++k) of[k] += o.of[k];
  }
};

/// The misuse fuzz (the cases' comment): `steps` random operations on one job and three members' twins, with
/// the serial executor, one of 8 whose workers never come, one of 9 (above the bound: refused), and the test
/// pool where given. The model (listed, prepared, bound, ...) says what each call must return.
template <class T, class Pool, class Tick>
FuzzCounts multi_fuzz(unsigned seed, int steps, Pool* pool, Tick&& tick) {
  constexpr int kBound = 8;
  constexpr int kMembers = 3;
  std::mt19937 rng(seed);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
  FuzzCounts n;
  // The executors go last: the job and the members quiesce them as they go.
  SerialExecutor serial;
  LoneExecutor lone(kBound);
  LoneExecutor over(kBound + 1);
  const auto executor = [&](int i) -> bdsm::rt::Executor& {
    if (i == 0) return serial;
    if (i == 1) return lone;
    if (i == 2) return over;
    return *pool;
  };
  std::vector<std::unique_ptr<Member<T>>> m;
  const auto member = [&](int i) {
    auto x = std::make_unique<Member<T>>();
    x->build(kBound, static_cast<Role>(draw(4)), draw(2) == 0);
    return i < 0 ? nullptr : std::move(x);
  };
  for (int i = 0; i < kMembers; ++i) m.push_back(member(i));
  typename MultiClusterJob<T>::Capacity cap;
  cap.max_participants = kBound;
  cap.whole = 2;
  {
    // Room for two per-sample members of the largest scene a member may be: a third is refused.
    PlanScene<T> split;
    split.set_split(3, 2);
    split.set_forms({{1, false, 2, 2}, {8, false, 2, 1}, {9, true, 1, 1}});
    split.set_trailing(true);
    split.build(kBound);
    cap.add(split.cl().capacity()).add(split.cl().capacity());
  }
  auto arena = std::make_unique<bdsm::HeapArena>(MultiClusterJob<T>::required_bytes(cap));
  auto job = std::make_unique<MultiClusterJob<T>>();
  REQUIRE(job->init(*arena, cap) == Status::ok);
  // The model.
  std::vector<int> listed(kMembers, -2);  // a per-sample member's index, -1 whole, -2 not listed
  bool prepared = false;
  int bound_to = -1;
  std::uint64_t block = 0;
  int late[kMembers] = {-1, -1, -1};  // the latest sample an input is staged for, per member
  double pending[kMembers][bdsm::kControlPeriod] = {};
  const auto gone = [&] {  // the job dissolved
    std::fill(listed.begin(), listed.end(), -2);
    prepared = false;
  };
  const auto drop_inputs = [&](int i) {
    late[i] = -1;
    std::fill(std::begin(pending[i]), std::end(pending[i]), 0.0);
  };
  const auto per_sample = [&] {
    return static_cast<int>(std::count_if(listed.begin(), listed.end(), [](int k) { return k >= 0; }));
  };
  const auto wholes = [&] { return static_cast<int>(std::count(listed.begin(), listed.end(), -1)); };
  // Member k listed in its role, where the job has room and it is in none.
  const auto list_member = [&](int k) {
    const auto sk = static_cast<std::size_t>(k);
    Member<T>& y = *m[sk];
    const bool whole = is_whole(y.role);
    const bool fits = listed[sk] == -2 && (whole ? wholes() < 2 : per_sample() < 2);
    const int index = per_sample();
    const int got = y.list(*job);
    REQUIRE((got >= 0) == fits);
    if (fits) {
      listed[sk] = whole ? -1 : index;
      if (!whole) REQUIRE(got == index);
      prepared = false;
    }
    n.one(fits ? Did::list : Did::refused_list);
    REQUIRE(y.b->cl().in_multi_cluster_job() == (listed[sk] != -2));
  };
  const auto prepare_job = [&] {
    const Status want = per_sample() > 0 ? Status::ok : Status::not_ready;
    REQUIRE(job->prepare() == want);
    prepared = want == Status::ok;
    n.one(prepared ? Did::prepare : Did::stale_prepare);
  };
  // Bound to one of the executors: the pool half the time, where there is one.
  const auto bind_job = [&] {
    const int e = pool != nullptr && draw(2) == 0 ? 3 : draw(3);
    Status got = Status::ok;
    if (e == 3)
      got = job->template bind_executor<typename Pool::Wait>(*pool);
    else if (e == 0 && draw(2) == 0)
      got = job->template bind_executor<SerialSync>(serial);
    else
      got = job->template bind_executor<SpinWait>(executor(e));
    const Status want = !prepared ? Status::not_ready : e == 2 ? Status::invalid_argument : Status::ok;
    REQUIRE(got == want);
    if (got == Status::ok) bound_to = e;
    n.one(got == Status::ok ? Did::bind : Did::refused_bind);
  };
  // One job, its length and cap in range or just out of it, short of a staged input now and then.
  const auto run_job = [&] {
    int left = bdsm::kControlPeriod;
    int need = 0;
    for (int k = 0; k < kMembers; ++k)
      if (listed[static_cast<std::size_t>(k)] >= 0) {
        left = std::min(left, m[static_cast<std::size_t>(k)]->b->cl().samples_to_tick());
        need = std::max(need, late[k] + 1);
      }
    const int least = draw(10) == 0 || need > left ? 1 : std::max(need, 1);  // below need: refused
    const int len = draw(12) == 0 ? (draw(2) == 0 ? 0 : left + 1) : least + draw(left - least + 1);
    bdsm::rt::Executor& e = executor(bound_to < 0 ? 0 : bound_to);
    const int most = std::min(kBound, e.max_participants());
    const int c = draw(12) == 0 ? (draw(2) == 0 ? 0 : most + 1) : 1 + draw(most);
    const bool audit = draw(2) == 0;
    const Status want = !prepared || bound_to < 0                                  ? Status::not_ready
                        : len < 1 || len > left || len < need || c < 1 || c > most ? Status::invalid_argument
                                                                                   : Status::ok;
    REQUIRE(e.begin_block(++block, std::clamp(c, 1, e.max_participants())) == Status::ok);
    const Status got = audit ? job->template run_job<true>(len, c) : job->template run_job<false>(len, c);
    e.end_block();
    REQUIRE(got == want);
    n.one(got == Status::ok ? Did::job : Did::refused_job);
    // An input staged past the next tick refuses every job until its member's clock stands early enough in
    // a period: moved there, on both twins.
    for (int k = 0; need > left && k < kMembers; ++k) {
      Member<T>& y = *m[static_cast<std::size_t>(k)];
      if (late[k] < y.b->cl().samples_to_tick()) continue;
      y.a->cl().set_sample_time(0);
      y.b->cl().set_sample_time(0);
    }
    if (got == Status::ok) {
      REQUIRE(job->last_fault() == Status::ok);
      if (wholes() > 0) n.one(Did::whole_job);
      if (per_sample() + wholes() == kMembers) n.one(Did::crowd);
      for (int k = 0; k < kMembers; ++k) {
        Member<T>& y = *m[static_cast<std::size_t>(k)];
        if (listed[static_cast<std::size_t>(k)] == -2) continue;
        for (int s = 0; s < len; ++s) {
          if (listed[static_cast<std::size_t>(k)] >= 0 && pending[k][s] != 0.0)
            y.a->cl().external_bank_effort(0, 1, pending[k][s]);
          serial_steps(y.a->cl(), 1, audit);
        }
        if (listed[static_cast<std::size_t>(k)] >= 0) drop_inputs(k);
      }
    }
  };
  for (int step = 0; step < steps; ++step) {
    INFO("seed " << seed << ", step " << step);
    const int op = draw(100);
    const int i = draw(kMembers);
    const auto si = static_cast<std::size_t>(i);
    Member<T>& x = *m[si];
    if (op < 34) {
      for (int r = draw(4); r >= 0; --r) run_job();
    } else if (op < 48) {
      // Set up: every member that fits listed, in a random order, the job prepared and bound.
      int order[kMembers] = {0, 1, 2};
      std::shuffle(std::begin(order), std::end(order), rng);
      for (const int k : order) list_member(k);
      prepare_job();
      bind_job();
    } else if (op < 53) {
      list_member(i);
    } else if (op < 58) {
      prepare_job();
    } else if (op < 63) {
      bind_job();
    } else if (op < 65) {
      job->unbind_executor();
      bound_to = -1;
      n.one(Did::unbind);
    } else if (op < 71) {
      // A member prepared again: the job stale.
      REQUIRE(x.a->cl().prepare() == Status::ok);
      REQUIRE(x.b->cl().prepare() == Status::ok);
      if (listed[si] != -2) prepared = false;
      n.one(Did::member_prepare);
    } else if (op < 78) {
      // An input for a sample of a member's next job.
      const int s = draw(8) == 0 ? bdsm::kControlPeriod - 1 : draw(x.b->cl().samples_to_tick());
      const bool takes = listed[si] >= 0 && s >= late[i];
      if (takes) {
        REQUIRE(x.b->cl().stage_bank_effort(s, 0, 1, 0.03) == Status::ok);
        pending[i][s] += 0.03;
        late[i] = s;
        n.one(s < x.b->cl().samples_to_tick() ? Did::input : Did::late_input);
      } else if (listed[si] == -1) {  // stepped whole: no driver would add it
        REQUIRE(x.b->cl().stage_bank_effort(s, 0, 1, 0.03) == Status::invalid_argument);
        REQUIRE(x.b->cl().staged_inputs() == 0);
        n.one(Did::refused_input);
      }
    } else if (op < 84) {
      // The member stepped alone between two jobs, and events: as its twin. (Its staged inputs wait.)
      const int len = 1 + draw(5);
      const bool audit = draw(2) == 0;
      const std::int64_t t = draw(4000);
      x.a->events(t);
      x.b->events(t);
      serial_steps(x.a->cl(), len, audit);
      serial_steps(x.b->cl(), len, audit);
      n.one(Did::alone);
    } else if (op < 87) {
      const std::int64_t t = static_cast<std::int64_t>(draw(200)) - 100;
      x.a->cl().set_sample_time(t);
      x.b->cl().set_sample_time(t);
      n.one(Did::clock);
    } else if (op < 89) {
      // A member takes no executor of its own; a cluster in no job does (and is then listed nowhere).
      const Status got = x.b->cl().template bind_executor<SpinWait>(lone);
      REQUIRE(got == (listed[si] != -2 ? Status::invalid_argument : Status::ok));
      if (got == Status::ok) {
        REQUIRE(x.list(*job) == -1);
        x.b->cl().unbind_executor();
      }
      n.one(Did::own_bind);
    } else if (op < 93) {
      // New preferred owners for a member's rows: any permutation gives the same bits.
      if (prepared && listed[si] >= 0) {
        const int units = x.b->cl().job_plan().table_units(bdsm::JobTable::apply);
        std::vector<std::uint32_t> order(static_cast<std::size_t>(units));
        for (std::size_t u = 0; u < order.size(); ++u) order[u] = static_cast<std::uint32_t>(u);
        std::shuffle(order.begin(), order.end(), rng);
        const std::uint32_t starts[3] = {0, static_cast<std::uint32_t>(draw(units + 1)),
                                         static_cast<std::uint32_t>(units)};
        REQUIRE(job->set_preference(listed[si], bdsm::JobTable::apply, 2, order, starts) == Status::ok);
        if (units > 0) REQUIRE(job->preference(listed[si], bdsm::JobTable::apply, 2, 0) == order[0]);
        n.one(Did::map);
      } else {
        // None of an unprepared job, nor of a cluster it does not step per sample.
        const int none = !prepared ? 0 : draw(2) == 0 ? -1 : job->clusters();
        const std::uint32_t starts[2] = {0, 0};
        REQUIRE(job->set_preference(none, bdsm::JobTable::apply, 1, {}, starts) == Status::invalid_argument);
        REQUIRE(job->preference(none, bdsm::JobTable::apply, 1, 0) == ~std::uint32_t{0});
        n.one(Did::refused_map);
      }
    } else if (op < 95) {
      // A member's init() again: out of the job, which is dissolved.
      const bool was = listed[si] != -2;
      x.a->rebuild_cluster();
      x.b->rebuild_cluster();
      drop_inputs(i);
      if (was) gone();
      n.one(Did::rebuild);
    } else if (op < 97) {
      // A member destroyed, and another in its place.
      const bool was = listed[si] != -2;
      m[si].reset();
      if (was) gone();
      m[si] = member(i);
      drop_inputs(i);
      n.one(Did::destroy);
    } else if (op < 98) {
      job->dissolve();
      gone();
      n.one(Did::dissolve);
    } else {
      // The job initialized again on a new arena, or replaced by a new one.
      auto next = std::make_unique<bdsm::HeapArena>(MultiClusterJob<T>::required_bytes(cap));
      if (draw(2) == 0) {
        job.reset();
        job = std::make_unique<MultiClusterJob<T>>();
      }
      REQUIRE(job->init(*next, cap) == Status::ok);
      arena = std::move(next);
      gone();
      bound_to = -1;
      n.one(Did::init);
    }
    REQUIRE(job->prepared() == prepared);
    REQUIRE(job->executor_bound() == (bound_to >= 0));
    REQUIRE(job->clusters() == per_sample());
    REQUIRE(job->wholes() == wholes());
    for (const auto& y : m) REQUIRE(y->same());
    tick();
  }
  return n;
}

}  // namespace

// Claim (the API tier's fuzz of a job of several clusters): through random sequences of lists (in the
// capacity's room and past it, twice, bound to an executor), prepares (the job's and its members'), bindings
// (the serial executor, one whose workers never come, one above the bound: refused), jobs (lengths and caps
// in range and just out of it, on each member's own clock), staged inputs (some past the job), members
// stepped alone between jobs, clock jumps, preferred owners, member rebuilds and destructions, dissolutions
// and inits, every refusal is the documented one and changes nothing, every job gives each member its serial
// twin's bits, and nothing crashes or hangs. Method: three PlanScene twins and a model of the job's state; 6
// seeds x 1,500 operations by default (BDSM_CLUSTER_FUZZ_SEEDS, BDSM_CLUSTER_FUZZ_STEPS); every kind of
// operation asserted to occur.
TEMPLATE_TEST_CASE(
    "misuse fuzz of a job of several clusters: refusals as documented, otherwise the twins' bits",
    "[multi][fuzz]", float, double) {
  const int seeds = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_SEEDS", 6);
  const int steps = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_STEPS", 1500);
  using NoPool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  FuzzCounts all;
  for (int s = 0; s < seeds; ++s)
    all.add(multi_fuzz<TestType, NoPool>(1200U + static_cast<unsigned>(s), steps, nullptr, [] {}));
  for (std::size_t k = 0; k < std::size(all.of); ++k) {
    INFO("kind " << k << " of Did");
    CHECK(all.of[k] > 0);
  }
}

// Claim: the misuse fuzz with the test pool's threads among the executors (the hooked spin policy, every
// seeded control on: workers skipping, late, stopped and delayed, a perturbed claim order, the straggler held
// at its first claim until the next publish or quiesce()), so that lists, re-prepares, inits and
// destructions meet workers still inside the job: no hang (the watchdog), no race (ThreadSanitizer, in the
// tsan label), the twins' bits; and the workers claimed units and the straggler was held. Method: the fuzz
// with a pool of min(3, cores - 1) workers, more operations until both happened (at most 20 rounds: how many
// it takes is thread timing's, [timing-dependent]).
TEMPLATE_TEST_CASE("misuse fuzz of a job of several clusters, with threads: stragglers met, the twins' bits",
                   "[multi][fuzz][tsan][timing-dependent]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int workers = std::min(3, bdsmtest::pool::max_spin_p() - 1);
  if (workers < 1) SKIP("one core: no worker to run beside the caller");
  const int seeds = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_SEEDS", 2);
  const int steps = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_STEPS", 1000);
  for (int s = 0; s < seeds; ++s) {
    typename Pool::Options o;
    o.workers = workers;
    o.controls = bdsmtest::pool::all_controls(1700U + static_cast<std::uint64_t>(s));
    Pool pool(o);  // before the twins: the job quiesces it as it goes
    bdsmtest::Watchdog wd("the misuse fuzz of a job of several clusters",
                          [&pool](std::FILE* f) { pool.dump(f); });
    const auto count = [&pool, workers](auto field) {
      std::uint64_t sum = 0;
      for (int w = 1; w <= workers; ++w) sum += (pool.counts(w).*field).load(std::memory_order_relaxed);
      return sum;
    };
    FuzzCounts n;
    int rounds = 0;
    do {
      n = multi_fuzz<TestType, Pool>(1700U + static_cast<unsigned>(s) + 17U * static_cast<unsigned>(rounds),
                                     steps, &pool, [&wd] { wd.tick(); });
      ++rounds;
    } while ((count(&bdsmtest::pool::Counts::units) == 0 || count(&bdsmtest::pool::Counts::straggles) == 0) &&
             rounds < 20);
    pool.quiesce();
    WARN("misuse fuzz with threads, seed "
         << s << ": " << rounds << " round(s) of " << steps << " operations; worker units "
         << count(&bdsmtest::pool::Counts::units) << ", straggler holds "
         << count(&bdsmtest::pool::Counts::straggles) << "; last round: jobs "
         << n.of[static_cast<std::size_t>(Did::job)] << ", of three clusters "
         << n.of[static_cast<std::size_t>(Did::crowd)]);
    CHECK(count(&bdsmtest::pool::Counts::units) > 0);
    CHECK(count(&bdsmtest::pool::Counts::straggles) > 0);
    CHECK(count(&bdsmtest::pool::Counts::straggler_units) == 0);
  }
}
