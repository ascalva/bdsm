// A cluster's job plan, its memory and its binding (core/include/bdsm/junctions/{job_plan,
// cluster_job}.hpp, cluster.hpp's Capacity; ADR-0003 4.2, 4.3, 5.2, 5.4, 15.4; the P3 plan, P3.3 to P3.5),
// the API tier: validation written with the code.
// - The job path's memory is carved at init() from the capacity, so Cluster::required_bytes counts
//   it exactly, for every participant bound, log, range room and scratch size; a bound of 0 carves
//   nothing for it, whatever the other job-path fields say. Its capacity fields are checked: the
//   participant bound within the protocol's sanity limit (64), the counts' signs, each phase table's
//   units within the protocol's per-table limit; a refused capacity is refused by init() too.
// - The plan, rebuilt at every prepare(): a unit per host row, its strings as pieces in string order
//   (run sub-ranges, per-bank and sub-stepped strings), then a unit per piece of the strings on no
//   row; every table's preferred owners per cap are LPT's (computed again here), replaceable at a
//   tick; a topology change is planned again at the next prepare().
// - A split board (P3.4): set_bank_ranges' refusals (each changing nothing), and the ranges a split
//   asked of PlanScene's board makes at prepare() (clamped, non-empty, covering its modes and ports in
//   order) with their tables, estimates and LPT maps. Its job's bits: test_cluster_job.cpp.
// - The strings form and split strings (P3.5): set_string_units' and set_string_ranges' refusals (each
//   changing nothing) and prepare()'s when the rows need more room; every table of a plan with rows in both
//   forms against a hand-written list; a split string's ranges, on PlanScene and, over every small size, on
//   a plan built alone (ClusterPlan). Their jobs' bits: test_cluster_job.cpp.
// - Binding: bind_executor's refusals (each changing nothing), one part one use (a bound cluster
//   refuses a part used twice; the serial step keeps accepting it), who quiesces (a counting
//   executor), and a job's bits against the serial step at every participant count and audit
//   pattern, with the hooks around each sample (PlanScene twins in lockstep,
//   cluster_job_fixture.hpp).
// - The assemblies (StringKey, BridgeKey, KeyChord): their specs take their cluster's participant
//   bound, and the last two's the split of their board; their init() quiesces the bound executor before
//   it carves anything again (a counting executor that records the arena's used bytes at each quiesce),
//   and their destruction quiesces it (a count, which cannot show the order against their members'
//   destruction: the case's comment).
// - The binding fuzz (the API tier's one fuzz): random jobs, bindings, unbindings, prepares, strings
//   added, splits asked of the board and forms of the strings, preference maps, clock jumps, staged
//   impedances, init() again,
//   destruction and fresh executors: every refusal the documented one, changing nothing; every job the
//   serial twin's bits. With the test pool's threads (every seeded control on, the straggler among
//   them), and a case where every worker is held as a straggler when prepare(), init() or the
//   destruction comes: in the tsan label, RUN_SERIAL, under the watchdog.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <memory>
#include <ostream>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "cluster_job_fixture.hpp"
#include "coverage_loop.hpp"
#include "job_fixture.hpp"
#include "t21/records.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

constexpr double kFs = 48000.0;

/// A capacity with a bit of everything, the job-path fields at their defaults.
template <class T>
typename bdsm::Cluster<T>::Capacity some_capacity() {
  typename bdsm::Cluster<T>::Capacity c;
  c.banks = 3;
  c.strings = 8;
  c.ports = 6;
  c.junctions = 2;
  c.contacts = 2;
  c.terms = 12;
  c.host_ports = 4;
  c.substep_groups = 1;
  return c;
}

/// init() on an arena of exactly required_bytes(c) succeeds and uses all of it; on one kAlign unit
/// less it fails (out_of_memory) and leaves the cluster uninitialized.
template <class T>
void check_exact(const typename bdsm::Cluster<T>::Capacity& c) {
  const std::size_t need = bdsm::Cluster<T>::required_bytes(c);
  REQUIRE(need != std::numeric_limits<std::size_t>::max());
  {
    bdsm::HeapArena arena(need);
    bdsm::Cluster<T> cl;
    REQUIRE(cl.init(arena, c, kFs) == bdsm::Status::ok);
    CHECK(arena.used() == need);
    CHECK(cl.initialized());
  }
  bdsm::HeapArena small(need - bdsm::Arena::kAlign);
  bdsm::Cluster<T> cl;
  CHECK(cl.init(small, c, kFs) == bdsm::Status::out_of_memory);
  CHECK_FALSE(cl.initialized());
}

}  // namespace

// Claim: Cluster::required_bytes is exact with the job path's memory (the plan's records, the job
// plan's block, the participants' scratch, the input log), for participant bounds 0 .. 64, logs of
// the default size and of 0 .. 1000 entries, range room, room for strings that are units, a trailing output
// unit and scratch of 0 to 300 doubles (a granule's 16 and one past it). Method: init on an arena of exactly
// that size uses all of it; one 64-byte unit less is out_of_memory. Exact bytes, no tolerance.
TEMPLATE_TEST_CASE("Cluster::required_bytes is exact with the job's memory, for every participant bound",
                   "[cluster][plan][arena]", float, double) {
  using Cl = bdsm::Cluster<TestType>;
  for (const int bound : {0, 1, 2, 3, 8, bdsm::rt::JobPlan::kMaxParticipants}) {
    for (const int log : {-1, 0, 7, 1000}) {
      for (const int scratch : {0, 1, 16, 17, 300}) {
        INFO("bound " << bound << ", log " << log << ", scratch " << scratch);
        typename Cl::Capacity c = some_capacity<TestType>();
        c.max_participants = bound;
        c.input_log = log;
        c.participant_scratch = scratch;
        check_exact<TestType>(c);
        c.mode_ranges = 5;
        c.port_ranges = 3;
        check_exact<TestType>(c);
        c.trailing_units = 1;
        check_exact<TestType>(c);
        c.string_units = 6;
        check_exact<TestType>(c);
      }
    }
  }
  // The job path's memory grows with the bound; a bound of 0 carves none of it, whatever the
  // other job-path fields say.
  typename Cl::Capacity none = some_capacity<TestType>();
  none.max_participants = 0;
  typename Cl::Capacity none_big = none;
  none_big.input_log = 100000;
  none_big.participant_scratch = 4096;
  none_big.mode_ranges = 64;
  none_big.port_ranges = 64;
  none_big.string_units = 64;
  none_big.trailing_units = 1;
  CHECK(Cl::required_bytes(none_big) == Cl::required_bytes(none));
  std::size_t last = Cl::required_bytes(none);
  for (int bound = 1; bound <= bdsm::rt::JobPlan::kMaxParticipants; ++bound) {
    typename Cl::Capacity c = some_capacity<TestType>();
    c.max_participants = bound;
    const std::size_t bytes = Cl::required_bytes(c);
    CHECK(bytes > last);
    last = bytes;
  }
}

// Claim: the job-path fields are checked by capacity_fits (and so by init, invalid_argument, before
// the arena is touched): the participant bound in 0 .. 64 (the protocol's sanity limit,
// rt::JobPlan::kMaxParticipants; no compile-time cap below it), the log at -1 (its default) or more,
// the range room, the string units' and the scratch non-negative, the trailing output units 0 or 1, and, with
// a bound, each table's units at most rt::JobPlan::kMaxEntries, the most a table of the protocol takes: the
// free table's (a unit per host row and per string, plus the mode-range room), the ports table's (the
// port-range room), the groups table's (the sub-stepped groups) and, once a string may be a unit, the advance
// table's (a unit per host row and per string, plus the port-range room) and the strings table's (the string
// units, plus the mode-range room). Method: one field out of range at a time; init on a large arena.
TEMPLATE_TEST_CASE("Capacity's job-path fields are checked: the participant bound's sanity limit, the counts",
                   "[cluster][plan][arena]", float, double) {
  using Cl = bdsm::Cluster<TestType>;
  const typename Cl::Capacity good = some_capacity<TestType>();
  REQUIRE(Cl::capacity_fits(good));
  const auto refused = [](const typename Cl::Capacity& c) {
    CHECK_FALSE(Cl::capacity_fits(c));
    CHECK(Cl::required_bytes(c) == std::numeric_limits<std::size_t>::max());
    bdsm::HeapArena arena(1 << 20);
    Cl cl;
    CHECK(cl.init(arena, c, kFs) == bdsm::Status::invalid_argument);
    CHECK(arena.used() == 0);
    CHECK_FALSE(cl.initialized());
  };
  for (const int bound : {-1, bdsm::rt::JobPlan::kMaxParticipants + 1, std::numeric_limits<int>::max()}) {
    INFO("bound " << bound);
    typename Cl::Capacity c = good;
    c.max_participants = bound;
    refused(c);
  }
  {
    typename Cl::Capacity c = good;
    c.input_log = -2;
    refused(c);
  }
  for (int field = 0; field < 5; ++field) {
    INFO("field " << field);
    typename Cl::Capacity c = good;
    (field == 0   ? c.mode_ranges
     : field == 1 ? c.port_ranges
     : field == 2 ? c.participant_scratch
     : field == 3 ? c.string_units
                  : c.trailing_units) = -1;
    refused(c);
  }
  {
    typename Cl::Capacity c = good;  // at most one trailing output unit
    c.trailing_units = 1;
    CHECK(Cl::capacity_fits(c));
    c.trailing_units = 2;
    refused(c);
  }
  // Each table's units at most kMaxEntries with a bound: the free table's host rows + strings + mode
  // ranges, the ports table's port ranges, the groups table's groups.
  constexpr auto kMax = static_cast<int>(bdsm::rt::JobPlan::kMaxEntries);
  typename Cl::Capacity edge = good;
  edge.mode_ranges = kMax - edge.host_ports - edge.strings;
  edge.port_ranges = kMax;
  edge.substep_groups = kMax;
  CHECK(Cl::capacity_fits(edge));
  for (int field = 0; field < 3; ++field) {
    INFO("over by one: field " << field);
    typename Cl::Capacity over = edge;
    ++(field == 0 ? over.mode_ranges : field == 1 ? over.port_ranges : over.substep_groups);
    refused(over);
    over.max_participants = 0;  // no job path: the room is not carved, so not checked
    CHECK(Cl::capacity_fits(over));
  }
  // With room for a string unit, the port ranges join the rows in the advance table: past it by the rows and
  // strings at that edge. Then the strings table: its units and the mode ranges.
  typename Cl::Capacity units = edge;
  units.string_units = 1;
  refused(units);
  units.port_ranges = kMax - units.host_ports - units.strings;
  CHECK(Cl::capacity_fits(units));
  ++units.port_ranges;
  refused(units);
  --units.port_ranges;
  units.string_units = kMax - units.mode_ranges;
  CHECK(Cl::capacity_fits(units));
  ++units.string_units;
  refused(units);
}

// ---------------------------------------------------------------------------------------------------
// The plan: rows, pieces, the units on no row, the preferred owners
// ---------------------------------------------------------------------------------------------------

namespace {

using bdsmtest::plan::PieceView;
using bdsmtest::plan::PlanScene;

/// Unit u's pieces as PieceViews.
std::vector<PieceView> pieces_of(const bdsm::ClusterPlan& p, int u) {
  std::vector<PieceView> v;
  for (const bdsm::PlanPiece& x : p.pieces(u))
    v.push_back({x.first, x.count, x.kind == bdsm::PieceKind::run});
  return v;
}

/// Every string in exactly one piece, every piece's strings consecutive and of its kind's count.
void check_cover(const bdsm::ClusterPlan& p, int strings) {
  std::vector<int> seen(static_cast<std::size_t>(strings), 0);
  int pieces = 0;
  for (int u = 0; u < p.units(); ++u)
    for (const bdsm::PlanPiece& x : p.pieces(u)) {
      ++pieces;
      CHECK(x.count >= 1);
      if (x.kind != bdsm::PieceKind::run) CHECK(x.count == 1);
      CHECK((x.kind == bdsm::PieceKind::run) == (x.run >= 0));
      for (int s = x.first; s < x.first + x.count; ++s) ++seen[static_cast<std::size_t>(s)];
    }
  CHECK(pieces == p.pieces());
  for (int s = 0; s < strings; ++s) {
    INFO("string " << s);
    CHECK(seen[static_cast<std::size_t>(s)] == 1);
  }
}

/// LPT as the plan documents it, written again here: table k's units (the free table holds the whole
/// host banks' units and a split bank's mode ranges too) by (cost desc, index asc), each to the
/// least-loaded participant (lowest on a tie); each participant's units in ascending order.
std::vector<std::uint32_t> lpt_order(const bdsm::ClusterPlan& p, bdsm::JobTable k, int cap,
                                     std::vector<std::uint32_t>& starts) {
  const int n = p.table_units(k);
  std::vector<int> idx(static_cast<std::size_t>(n));
  for (int u = 0; u < n; ++u) idx[static_cast<std::size_t>(u)] = u;
  std::sort(idx.begin(), idx.end(), [&](int a, int b) {
    return p.cost(k, a) > p.cost(k, b) || (p.cost(k, a) == p.cost(k, b) && a < b);
  });
  std::vector<double> load(static_cast<std::size_t>(cap), 0.0);
  std::vector<int> owner(static_cast<std::size_t>(n), 0);
  for (const int u : idx) {
    const auto best = static_cast<std::size_t>(std::min_element(load.begin(), load.end()) - load.begin());
    owner[static_cast<std::size_t>(u)] = static_cast<int>(best);
    load[best] += p.cost(k, u);
  }
  std::vector<std::uint32_t> order;
  starts.assign(1, 0);
  for (int q = 0; q < cap; ++q) {
    for (int u = 0; u < n; ++u)
      if (owner[static_cast<std::size_t>(u)] == q) order.push_back(static_cast<std::uint32_t>(u));
    starts.push_back(static_cast<std::uint32_t>(order.size()));
  }
  return order;
}

}  // namespace

// Claim: the plan holds one unit per host row (rows() of them, in build_hosts' order), each with its
// row's strings as pieces in string order: a run's strings that follow each other in string order on
// one row as one piece, every per-bank and sub-stepped string a piece of its own; rows that carry
// only a junction's port hold none; every string is in exactly one piece. With the runs off, every
// string a per-bank piece. On a KeyChord with a host-rate and a sub-stepped key on one segment, each
// row holds the host-rate key's strings, then the sub-stepped key's, in string order. Method: the
// plans of PlanScene (cluster_job_fixture.hpp) against its hand-written expectation; the chord's.
TEMPLATE_TEST_CASE(
    "the plan's rows hold their strings in string order, as run sub-ranges, per-bank and "
    "sub-stepped pieces",
    "[cluster][plan]", float, double) {
  for (const bool runs : {true, false}) {
    INFO("runs " << runs);
    PlanScene<TestType> sc;
    sc.build(4, runs);
    const bdsm::ClusterPlan& p = sc.cl().job_plan();
    const auto rows = bdsmtest::plan::expected_rows(runs);
    REQUIRE(p.rows() == static_cast<int>(rows.size()));
    for (int h = 0; h < p.rows(); ++h) {
      INFO("row " << h);
      CHECK(p.unit(h).row == h);
      CHECK(pieces_of(p, h) == rows[static_cast<std::size_t>(h)]);
    }
    CHECK(p.rows() == sc.cl().host_ports());
    check_cover(p, static_cast<int>(bdsmtest::plan::scene_strings().size()));
  }
  // Sub-stepped pieces: key 0 at the host rate, key 1 sub-stepped (K = 3), both on segment 14, two
  // unison strings each; strings 0-3 key 0's (v, h, v, h), 4-7 key 1's. Rows: segment 14's
  // vertical port, then its horizontal one (the board's ports are [v_0 .. v_15 | h_0 .. h_15]).
  bdsm::KeyChordSpec cs;
  cs.keys = 2;
  for (int k = 0; k < 2; ++k) {
    cs.key[k] = bdsm::default_piano_key(k == 0 ? 84 : 96, cs.fs);
    cs.key[k].unison = 2;
    cs.key[k].substeps = k == 0 ? 0 : 3;
    cs.segment[k] = 14;
  }
  bdsm::HeapArena arena(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
  REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
  const bdsm::ClusterPlan& p = chord->cluster().job_plan();
  REQUIRE(p.rows() == 2);
  REQUIRE(p.units() == 2);
  for (int h = 0; h < 2; ++h) {
    INFO("row " << h);
    const auto pieces = p.pieces(h);
    REQUIRE(pieces.size() == 4);
    for (int i = 0; i < 4; ++i) {
      const bdsm::PlanPiece& x = pieces[static_cast<std::size_t>(i)];
      CHECK(x.first == h + 2 * i);  // v: 0, 2, 4, 6; h: 1, 3, 5, 7
      CHECK(x.count == 1);
      CHECK(x.kind == (i < 2 ? bdsm::PieceKind::string : bdsm::PieceKind::substep));
    }
  }
  check_cover(p, 8);
}

// Claim: the strings on no row (unattached) get units of their own after the rows, a unit per piece
// cut by the same rule (a run's consecutive rowless strings one piece), in string order; their units
// own no host row (row -1). Method: PlanScene's rowless strings (5 and 6 of run A, 11 per-bank).
TEMPLATE_TEST_CASE("strings on no row get units of their own, after the rows", "[cluster][plan]", float,
                   double) {
  for (const bool runs : {true, false}) {
    INFO("runs " << runs);
    PlanScene<TestType> sc;
    sc.build(2, runs);
    const bdsm::ClusterPlan& p = sc.cl().job_plan();
    const auto rowless = bdsmtest::plan::expected_rowless(runs);
    REQUIRE(p.units() == p.rows() + static_cast<int>(rowless.size()));
    for (std::size_t i = 0; i < rowless.size(); ++i) {
      const int u = p.rows() + static_cast<int>(i);
      INFO("unit " << u);
      CHECK(p.unit(u).row == -1);
      CHECK(pieces_of(p, u) == std::vector<PieceView>{rowless[i]});
    }
  }
}

// Claim: each table's preferred owners per cap (1 .. the bound) are LPT's on the plan's cost
// estimates, set in the job protocol's maps at prepare(): the units by cost, longest first, each to
// the least-loaded participant; each participant's share in ascending unit order; a permutation of
// the table's units (the free table holds a unit per whole host bank after the row and rowless
// units; with no split bank the ports and modes tables are empty). The estimates: in R1 and R3 a
// unit's strings' modes plus 16 per string, in R5 one per string; a host bank's unit its modes times
// its ports plus one. set_job_preference replaces a map (and refuses one that is not a permutation),
// and the next prepare() restores LPT's. Method: LPT computed again in the test from the plan's costs.
TEMPLATE_TEST_CASE("the preferred owners are LPT's, a permutation for every phase and cap", "[cluster][plan]",
                   float, double) {
  PlanScene<TestType> sc;
  sc.build(8);
  bdsm::Cluster<TestType>& c = sc.cl();
  const bdsm::ClusterPlan& p = c.job_plan();
  // The estimates of row 0 (board p0: strings 0, 1, 3) and of the rowless run piece (5, 6).
  const auto modes = [&](int s) {
    return static_cast<double>(sc.strings[static_cast<std::size_t>(s)]->bank().modes());
  };
  CHECK(p.cost(bdsm::JobTable::free, 0) == (modes(0) + 16.0) + (modes(1) + 16.0) + (modes(3) + 16.0));
  CHECK(p.cost(bdsm::JobTable::apply, 0) == p.cost(bdsm::JobTable::free, 0));
  CHECK(p.cost(bdsm::JobTable::advance, 0) == 3.0);
  CHECK(p.cost(bdsm::JobTable::advance, 4) == 0.0);  // board p5: no string
  CHECK(p.cost(bdsm::JobTable::free, p.rows()) == (modes(5) + 16.0) + (modes(6) + 16.0));
  // The host banks' units in the free table, in bank order: the board (12 modes, 6 ports) and the
  // bar (3 modes, 2 ports); the plate and the hammer host no string. No bank is split.
  REQUIRE(p.bank_units() == 2);
  CHECK(p.unit_bank(0) == 0);
  CHECK(p.unit_bank(1) == 1);
  CHECK(p.table_units(bdsm::JobTable::free) == p.units() + 2);
  CHECK(p.table_units(bdsm::JobTable::apply) == p.units());
  CHECK(p.table_units(bdsm::JobTable::advance) == p.units());
  CHECK(p.table_units(bdsm::JobTable::ports) == 0);
  CHECK(p.table_units(bdsm::JobTable::modes) == 0);
  CHECK(p.cost(bdsm::JobTable::free, p.units()) == 12.0 * 7.0);
  CHECK(p.cost(bdsm::JobTable::free, p.units() + 1) == 3.0 * 3.0);
  for (int k = 0; k < bdsm::kJobTables; ++k) {
    const auto kind = static_cast<bdsm::JobTable>(k);
    const int units = p.table_units(kind);
    for (int cap = 1; cap <= c.participant_bound(); ++cap) {
      INFO("table " << k << ", cap " << cap);
      std::vector<std::uint32_t> starts;
      const std::vector<std::uint32_t> order = lpt_order(p, kind, cap, starts);
      std::vector<int> seen(static_cast<std::size_t>(units), 0);
      for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(units); ++i) {
        const std::uint32_t u = c.job_preference(kind, cap, i);
        CHECK(u == order[i]);
        if (u < static_cast<std::uint32_t>(units)) ++seen[u];
      }
      for (const int s : seen) CHECK(s == 1);
      CHECK(c.job_preference(kind, cap, static_cast<std::uint32_t>(units)) == ~std::uint32_t{0});
    }
  }
  // A map replaced at a tick, a broken one refused, LPT's back at the next prepare().
  const std::uint32_t n = static_cast<std::uint32_t>(p.units());
  std::vector<std::uint32_t> rev(n);
  for (std::uint32_t i = 0; i < n; ++i) rev[i] = n - 1 - i;
  const std::uint32_t starts2[3] = {0, n / 2, n};
  CHECK(c.set_job_preference(bdsm::JobTable::apply, 2, rev, starts2) == bdsm::Status::ok);
  CHECK(c.job_preference(bdsm::JobTable::apply, 2, 0) == n - 1);
  std::vector<std::uint32_t> dup = rev;
  dup[1] = dup[0];
  CHECK(c.set_job_preference(bdsm::JobTable::apply, 2, dup, starts2) == bdsm::Status::invalid_argument);
  CHECK(c.job_preference(bdsm::JobTable::apply, 2, 0) == n - 1);  // unchanged
  CHECK(c.set_job_preference(bdsm::JobTable::apply, 9, rev, starts2) == bdsm::Status::invalid_argument);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  std::vector<std::uint32_t> starts;
  CHECK(c.job_preference(bdsm::JobTable::apply, 2, 0) == lpt_order(p, bdsm::JobTable::apply, 2, starts)[0]);
}

// ---------------------------------------------------------------------------------------------------
// Binding, quiescing, one part one use, the job's bits
// ---------------------------------------------------------------------------------------------------

namespace {

using bdsm::rt::SerialExecutor;
using bdsm::rt::SerialSync;
using bdsm::rt::SpinWait;
using bdsmtest::job::LoneExecutor;
using bdsmtest::plan::HookLog;
using bdsmtest::plan::TrailLog;

/// One job of n samples on executor ex (one block), cap participants, Audit audit.
template <class T>
bdsm::Status one_job(bdsm::rt::Executor& ex, bdsm::Cluster<T>& c, int n, int cap, bool audit) {
  static std::uint64_t block = 0;
  REQUIRE(ex.begin_block(++block, cap <= ex.max_participants() ? cap : 1) == bdsm::Status::ok);
  const bdsm::Status st = audit ? c.template run_job<true>(n, cap) : c.template run_job<false>(n, cap);
  ex.end_block();
  return st;
}

/// n serial steps, Audit audit.
template <class T>
void serial_steps(bdsm::Cluster<T>& c, int n, bool audit) {
  for (int s = 0; s < n; ++s) {
    if (audit)
      c.template step<true>();
    else
      c.template step<false>();
  }
}

/// Samples left before the cluster's next control tick.
template <class T>
int left_in_tick(const bdsm::Cluster<T>& c) {
  const auto t = static_cast<std::uint64_t>(c.sample_time());
  return bdsm::kControlPeriod - static_cast<int>(t % bdsm::kControlPeriod);
}

/// Twins in lockstep for `samples` samples: a stepped serially, b in jobs on ex of random lengths
/// (never across a tick), caps (1 .. max_cap) and Audit, the scene's events at each job's start on
/// both; every job's snapshot compared bit for bit, and its hook log when b is bound with `log`.
template <class T>
void lockstep(PlanScene<T>& a, PlanScene<T>& b, bdsm::rt::Executor& ex, int max_cap, std::int64_t samples,
              unsigned seed, HookLog* log) {
  std::mt19937 rng(seed);
  while (b.cl().sample_time() < samples) {
    const std::int64_t t = b.cl().sample_time();
    REQUIRE(a.cl().sample_time() == t);
    const int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(left_in_tick(b.cl())));
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(max_cap));
    const bool audit = (rng() & 1U) != 0;
    a.events(t);
    b.events(t);
    serial_steps(a.cl(), n, audit);
    if (log != nullptr) log->clear();
    REQUIRE(one_job(ex, b.cl(), n, cap, audit) == bdsm::Status::ok);
    REQUIRE(b.cl().last_job_fault() == bdsm::Status::ok);
    INFO("job at sample " << t << ", " << n << " samples, cap " << cap << ", audit " << audit);
    REQUIRE(bdsmtest::plan::same_bits(a.snapshot(), b.snapshot()));
    if (log != nullptr) REQUIRE(log->is_job(n, audit));
  }
}

}  // namespace

// Claim: a job of n samples (run_job<Audit>) gives the bits of n calls of step<Audit>() (every
// state, the contacts' and the audit's, signed zeros included) at every participant count and audit
// pattern, with the bound hooks called around each sample in order (at_sample_begin, after_tail,
// at_sample_end, the job's sample index and Audit). Method: PlanScene twins in lockstep for 2,400
// samples in jobs of random length (never across a tick), cap and Audit: through the serial executor
// with SerialSync and with SpinWait (the threaded path at P = 1), and through an executor of 8 whose
// workers never come (caps 1-8: participant 0 claims every unit). Exact bits, no tolerance.
TEMPLATE_TEST_CASE("a job gives the serial step's bits at every participant count and audit pattern",
                   "[cluster][job]", float, double) {
  for (int mode = 0; mode < 3; ++mode) {
    INFO("mode " << mode);
    // The executors and the hooks before the twins: b's cluster quiesces its executor as it goes, so
    // the executor must outlive it (Cluster::bind_executor; the asan build caught the reverse).
    HookLog log;
    SerialExecutor serial;
    LoneExecutor lone(8);
    PlanScene<TestType> a;
    PlanScene<TestType> b;
    a.build(8);
    b.build(8);
    bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
    if (mode == 0)
      REQUIRE(b.cl().template bind_executor<SerialSync>(serial, &log) == bdsm::Status::ok);
    else
      REQUIRE(b.cl().template bind_executor<SpinWait>(ex, &log) == bdsm::Status::ok);
    lockstep(a, b, ex, mode == 2 ? 8 : 1, 2400, 1000U + static_cast<unsigned>(mode), &log);
    // The job refuses what it documents, running nothing.
    const auto before = b.snapshot();
    REQUIRE(ex.begin_block(1, 1) == bdsm::Status::ok);
    CHECK(b.cl().template run_job<false>(0, 1) == bdsm::Status::invalid_argument);
    CHECK(b.cl().template run_job<false>(left_in_tick(b.cl()) + 1, 1) == bdsm::Status::invalid_argument);
    CHECK(b.cl().template run_job<false>(1, 0) == bdsm::Status::invalid_argument);
    CHECK(b.cl().template run_job<false>(1, ex.max_participants() + 1) == bdsm::Status::invalid_argument);
    ex.end_block();
    CHECK(b.cl().template run_job<false>(1, 1) == bdsm::Status::not_ready);  // outside a block
    CHECK(bdsmtest::plan::same_bits(before, b.snapshot()));
  }
}

// Claim: bind_executor refuses as Cluster documents, each refusal changing nothing (an earlier
// binding kept, its jobs still the serial step's): not_ready on an uninitialized cluster;
// invalid_argument for an executor above the participant bound (every one at a bound of 0), a hooks
// type given null hooks, hooks with a trailing output unit on a cluster whose plan has none
// (Capacity::trailing_units 0), SerialSync on an executor of more than one participant, a sub-stepped
// group's fast cluster (whose run_job refuses too). Binding again, to another executor, is allowed, and
// so are hooks without a trail on a cluster whose plan has the unit (it runs empty). Method: the refusals
// in turn on PlanScene clusters and a KeyChord's fast cluster.
TEMPLATE_TEST_CASE("bind_executor refuses as documented, changing nothing", "[cluster][bind]", float,
                   double) {
  LoneExecutor four(4);
  LoneExecutor two(2);
  SerialExecutor serial;
  {
    bdsm::Cluster<TestType> c;  // never initialized
    CHECK(c.template bind_executor<SpinWait>(serial) == bdsm::Status::not_ready);
    CHECK_FALSE(c.executor_bound());
    CHECK(c.template run_job<false>(1, 1) == bdsm::Status::not_ready);
  }
  {
    PlanScene<TestType> none;
    none.build(0);  // no job path
    CHECK(none.cl().template bind_executor<SerialSync>(serial) == bdsm::Status::invalid_argument);
    CHECK_FALSE(none.cl().executor_bound());
    CHECK(none.cl().job_plan().units() == 0);
  }
  PlanScene<TestType> a;
  PlanScene<TestType> b;
  a.build(2);
  b.build(2);
  bdsm::Cluster<TestType>& c = b.cl();
  CHECK(c.template bind_executor<SpinWait>(four) == bdsm::Status::invalid_argument);   // above the bound
  CHECK(c.template bind_executor<SerialSync>(two) == bdsm::Status::invalid_argument);  // SerialSync on 2
  CHECK_FALSE(c.executor_bound());
  REQUIRE(c.template bind_executor<SpinWait>(two) == bdsm::Status::ok);
  CHECK(c.executor_bound());
  HookLog* none_given = nullptr;
  CHECK(c.template bind_executor<SpinWait>(two, none_given) == bdsm::Status::invalid_argument);
  CHECK(c.template bind_executor<SpinWait>(four) == bdsm::Status::invalid_argument);
  TrailLog trail;  // hooks with a trailing unit: this plan has none
  CHECK(c.job_plan().trailing_units() == 0);
  CHECK(c.template bind_executor<SpinWait>(two, &trail) == bdsm::Status::invalid_argument);
  CHECK(c.executor_bound());
  lockstep(a, b, two, 2, 200, 77U, nullptr);                                  // the binding kept
  REQUIRE(c.template bind_executor<SerialSync>(serial) == bdsm::Status::ok);  // bound again, elsewhere
  lockstep(a, b, serial, 1, 400, 78U, nullptr);
  c.unbind_executor();
  CHECK_FALSE(c.executor_bound());
  REQUIRE(serial.begin_block(9, 1) == bdsm::Status::ok);
  CHECK(c.template run_job<false>(1, 1) == bdsm::Status::not_ready);
  serial.end_block();
  {
    PlanScene<TestType> d, e;  // the unit in the plan: hooks without a trail, then with one, then none
    d.build(2);
    e.set_trailing(true);
    e.build(2);
    CHECK(e.cl().job_plan().trailing_units() == 1);
    HookLog log;
    REQUIRE(e.cl().template bind_executor<SpinWait>(two, &log) == bdsm::Status::ok);
    lockstep(d, e, two, 2, 200, 79U, &log);
    const auto t0 = static_cast<int>(e.cl().sample_time());
    REQUIRE(e.cl().template bind_executor<SpinWait>(two, &trail) == bdsm::Status::ok);
    lockstep(d, e, two, 2, 400, 80U, nullptr);
    const int trails = trail.trails;
    CHECK(trails == static_cast<int>(e.cl().sample_time()) - t0);
    CHECK(trail.ends == trails);
    CHECK(trail.misplaced == 0);
    CHECK(trail.jobs > 1);
    REQUIRE(e.cl().template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
    lockstep(d, e, serial, 1, 600, 81U, nullptr);
    CHECK(trail.trails == trails);  // the hooks bound before are forgotten
  }
  // A sub-stepped group's fast cluster: its host steps it.
  bdsm::KeyChordSpec cs;
  cs.keys = 1;
  cs.key[0] = bdsm::default_piano_key(96, cs.fs);
  cs.key[0].unison = 1;
  cs.key[0].substeps = 3;
  bdsm::HeapArena arena(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
  REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
  bdsm::Cluster<TestType>& fast = chord->contact_cluster(0);
  REQUIRE(fast.owned_by_host());
  CHECK(fast.template bind_executor<SerialSync>(serial) == bdsm::Status::invalid_argument);
  CHECK_FALSE(fast.executor_bound());
  CHECK(fast.template run_job<false>(1, 1) == bdsm::Status::invalid_argument);
}

// Claim: one part, one use. A topology that uses one part twice (a bank added twice, a string's bank
// also added as a plain bank, a string added twice) is refused by a bound cluster's prepare()
// (invalid_argument, unprepared, the executor still bound, the plan of the last successful prepare()
// kept) and by bind_executor (invalid_argument, unbound); an unbound cluster's prepare() accepts it
// and its serial step runs, as before. A job on the refused cluster steps it unprepared: the clock
// advances, nothing else moves. Method: each of the three topologies, from a clean bound cluster.
TEMPLATE_TEST_CASE(
    "a bound cluster refuses a topology that uses a part twice; the serial step keeps accepting it",
    "[cluster][bind]", float, double) {
  const double fs = 48000.0;
  for (int kind = 0; kind < 3; ++kind) {
    INFO("kind " << kind);
    bdsmtest::OwnedBank<TestType> board(4, 2, fs);
    bdsmtest::plan::fill_bank(board.bank, 60.0, 10.0, 0.3, fs, 0.1);
    bdsmtest::OwnedString<TestType> str(8, 1, fs);
    const double pos[1] = {0.2};
    REQUIRE(bdsm::configure_cb_string(str.str, bdsmtest::plan::string_at(220.0, 8), pos) == bdsm::Status::ok);
    typename bdsm::Cluster<TestType>::Capacity cap{.banks = 3, .strings = 3, .ports = 4, .host_ports = 4};
    cap.max_participants = 2;
    const auto dup = [&](bdsm::Cluster<TestType>& c) {
      if (kind == 0) REQUIRE(c.add_bank(&board.bank) >= 0);
      if (kind == 1) REQUIRE(c.add_bank(&str.str.bank()) >= 0);
      if (kind == 2) REQUIRE(c.add_string(&str.str, 0, 1) >= 0);
    };
    {
      // Unbound: accepted, and the serial step runs.
      bdsmtest::OwnedCluster<TestType> oc(cap, fs);
      REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
      REQUIRE(oc.cluster.add_string(&str.str, 0, 0) == 0);
      dup(oc.cluster);
      CHECK(oc.cluster.prepare() == bdsm::Status::ok);
      oc.cluster.template step<true>();
      oc.cluster.template step<false>();
      CHECK(oc.cluster.prepared());
      // bind_executor refuses it, unbound.
      SerialExecutor serial;
      CHECK(oc.cluster.template bind_executor<SerialSync>(serial) == bdsm::Status::invalid_argument);
      CHECK_FALSE(oc.cluster.executor_bound());
    }
    // Bound, then the duplicate added: prepare() refuses it.
    SerialExecutor serial;
    bdsmtest::OwnedCluster<TestType> oc(cap, fs);
    bdsm::Cluster<TestType>& c = oc.cluster;
    REQUIRE(c.add_bank(&board.bank) == 0);
    REQUIRE(c.add_string(&str.str, 0, 0) == 0);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
    const int units = c.job_plan().units();
    dup(c);
    CHECK(c.prepare() == bdsm::Status::invalid_argument);
    CHECK_FALSE(c.prepared());
    CHECK(c.executor_bound());
    CHECK(c.job_plan().units() == units);
    // A job on it steps it unprepared: only the clock moves.
    const double q0 = board.bank.position(0);
    const std::int64_t t0 = c.sample_time();
    REQUIRE(one_job(serial, c, 5, 1, true) == bdsm::Status::ok);
    CHECK(c.sample_time() == t0 + 5);
    CHECK(board.bank.position(0) == q0);
  }
}

// Claim: who quiesces (cluster_job.hpp's overview): a bound cluster's prepare() and init(), a
// rebinding, unbind_executor and the cluster's destruction call the bound executor's quiesce();
// init() also forgets the binding (bind again after it); a first binding and an unbound cluster's
// prepare() have nothing to quiesce. A prepare() quiesces before it changes anything, and so does one that
// then refuses. Method: a LoneExecutor counting its quiesce() calls, and reading at the first of a prepare()
// that the cluster still stands as the last one left it, and that a bank whose coefficients were set since
// still waits for its constants, the first thing a prepare() makes.
TEMPLATE_TEST_CASE("who quiesces: init(), prepare() and the destructor of a bound cluster", "[cluster][bind]",
                   float, double) {
  LoneExecutor ex(4);  // outlives the scene, whose cluster quiesces it as it goes
  const auto cap = PlanScene<TestType>::capacity(4);
  // As the scene, for its second and third init().
  bdsm::HeapArena second(bdsm::Cluster<TestType>::required_bytes(cap));
  bdsm::HeapArena third(bdsm::Cluster<TestType>::required_bytes(cap));
  int q = 0;
  {
    PlanScene<TestType> sc;
    sc.build(4);
    bdsm::Cluster<TestType>& c = sc.cl();
    q = ex.quiesces();
    REQUIRE(c.prepare() == bdsm::Status::ok);
    CHECK(ex.quiesces() == q);  // unbound: nothing to quiesce
    REQUIRE(c.template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    CHECK(ex.quiesces() == q);  // nothing bound before
    // prepare() quiesces first: at the first of its quiesces the cluster is still prepared, and the plate,
    // its one mode set anew, is not yet.
    bdsm::ModalBank<TestType>& plate = sc.banks[2]->bank;
    struct Seen {
      const bdsm::Cluster<TestType>* cluster;
      const bdsm::ModalBank<TestType>* bank;
      int quiesces;
      bool cluster_at_first;
      bool bank_at_first;
    } seen{&c, &plate, 0, false, true};
    ex.at_quiesce(
        [](void* p) noexcept {
          Seen& s = *static_cast<Seen*>(p);
          if (s.quiesces++ > 0) return;
          s.cluster_at_first = s.cluster->prepared();
          s.bank_at_first = s.bank->prepared();
        },
        &seen);
    bdsm::ModeCoeffs mode;
    REQUIRE(bdsm::design_resonant_mode(320.0, 4.0, 0.02, sc.fs, mode) == bdsm::Status::ok);
    plate.set_mode(0, mode);
    REQUIRE_FALSE(plate.prepared());
    REQUIRE(c.prepare() == bdsm::Status::ok);
    CHECK(ex.quiesces() > q);
    CHECK(seen.cluster_at_first);
    CHECK_FALSE(seen.bank_at_first);
    CHECK(plate.prepared());
    // One that refuses (the board added twice: a bound cluster steps no part twice) has quiesced too, and
    // changed nothing.
    REQUIRE(c.add_bank(&sc.banks[0]->bank) >= 0);
    plate.set_mode(0, mode);
    seen.quiesces = 0;
    CHECK(c.prepare() == bdsm::Status::invalid_argument);
    CHECK(seen.quiesces > 0);
    CHECK_FALSE(plate.prepared());
    ex.at_quiesce(nullptr, nullptr);
    c.unbind_executor();
    REQUIRE(c.prepare() == bdsm::Status::ok);  // unbound, the serial step takes the part twice
    REQUIRE(c.init(second, cap, sc.fs) == bdsm::Status::ok);
    REQUIRE(c.template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    q = ex.quiesces();
    REQUIRE(c.template bind_executor<SpinWait>(ex) == bdsm::Status::ok);  // again: the same executor
    CHECK(ex.quiesces() > q);
    q = ex.quiesces();
    // init() again, on another arena: quiesced, and unbound.
    REQUIRE(c.init(third, cap, sc.fs) == bdsm::Status::ok);
    CHECK(ex.quiesces() > q);
    CHECK_FALSE(c.executor_bound());
    REQUIRE(ex.begin_block(1, 1) == bdsm::Status::ok);
    CHECK(c.template run_job<false>(1, 1) == bdsm::Status::not_ready);
    ex.end_block();
    // Bound again before any prepare(): jobs step the empty, unprepared cluster.
    REQUIRE(c.template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    REQUIRE(one_job(ex, c, 3, 2, false) == bdsm::Status::ok);
    CHECK(c.sample_time() == 3);
    q = ex.quiesces();
    c.unbind_executor();
    CHECK(ex.quiesces() == q + 1);
    REQUIRE(c.template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    q = ex.quiesces();
  }  // destroyed: its job plan quiesces the executor
  CHECK(ex.quiesces() > q);
}

// Claim: every successful prepare() rebuilds the plan from the topology: a string added (on a new
// host row) appears in its row's unit, the rows after it move up, the preferred owners are LPT's
// again; between the change and the prepare() a job steps the cluster unprepared (the clock alone,
// with the hooks), as step() does; the jobs after it give the serial step's bits. Method: PlanScene
// twins with room for one more string, a per-bank string added on the board's port 4.
TEMPLATE_TEST_CASE("a re-prepare rebuilds the plan after a topology change", "[cluster][plan][bind]", float,
                   double) {
  LoneExecutor ex(4);  // before the twins: b's cluster quiesces it as it goes
  HookLog log;
  PlanScene<TestType> a;
  PlanScene<TestType> b;
  a.build(4, true, 1);
  b.build(4, true, 1);
  REQUIRE(b.cl().template bind_executor<SpinWait>(ex, &log) == bdsm::Status::ok);
  lockstep(a, b, ex, 4, 300, 31U, &log);
  REQUIRE(b.cl().job_plan().rows() == 7);
  // A new per-bank string on board port 4, on both twins: unprepared until prepare().
  for (PlanScene<TestType>* sc : {&a, &b}) {
    REQUIRE(sc->add_extra_string(0, 4, 587.0));  // string 13
    CHECK_FALSE(sc->cl().prepared());
  }
  // Unprepared: a job advances the clock only, the hooks around each sample.
  const int n = left_in_tick(b.cl()) > 3 ? 3 : 1;
  serial_steps(a.cl(), n, true);
  log.clear();
  REQUIRE(one_job(ex, b.cl(), n, 3, true) == bdsm::Status::ok);
  CHECK(log.is_job(n, true));
  CHECK(bdsmtest::plan::same_bits(a.snapshot(), b.snapshot()));
  REQUIRE(a.cl().prepare() == bdsm::Status::ok);
  REQUIRE(b.cl().prepare() == bdsm::Status::ok);
  const bdsm::ClusterPlan& p = b.cl().job_plan();
  REQUIRE(p.rows() == 8);  // board p0-p4, p5; bar p0, p1
  CHECK(pieces_of(p, 4) == std::vector<PieceView>{{13, 1, false}});
  CHECK(pieces_of(p, 5).empty());  // board p5 moved up
  CHECK(pieces_of(p, 6) == std::vector<PieceView>{{9, 2, true}});
  check_cover(p, 14);
  std::vector<std::uint32_t> starts;
  CHECK(b.cl().job_preference(bdsm::JobTable::free, 3, 0) ==
        lpt_order(p, bdsm::JobTable::free, 3, starts)[0]);
  lockstep(a, b, ex, 4, 900, 32U, &log);
}

// Claim: a plan with fewer units than participants, none at all included, shares them out: every
// cap's map is LPT's, a permutation of the phase's units, the participants past them with empty
// shares, and a job at the bound's cap steps the cluster as step() does. (Before the fix, LPT kept a share's
// cursor in an array of one entry per unit, and wrote past it when the cap passed the units: bdsm_bench's
// junction cluster, with no host row and no string, crashed at init().) Method: two clusters at a bound of 8,
// one with two host rows (a string's and a spring's port), one with no string and no host row
// (BM_JunctionCluster's shape); their maps through job_preference; jobs at cap 8 on an executor of 8
// whose workers never come, against twins stepped serially.
TEMPLATE_TEST_CASE("a plan with fewer units than participants shares them out, every map a permutation",
                   "[cluster][plan]", float, double) {
  const double fs = 48000.0;
  for (const bool with_string : {true, false}) {
    INFO("with a string: " << with_string);
    bdsmtest::OwnedBank<TestType> b1(6, 2, fs);
    bdsmtest::OwnedBank<TestType> b2(6, 2, fs);
    bdsmtest::plan::fill_bank(b1.bank, 70.0, 9.0, 0.2, fs, 0.3);
    bdsmtest::plan::fill_bank(b2.bank, 70.0, 9.0, 0.2, fs, 0.3);
    bdsmtest::OwnedString<TestType> s1(8, 1, fs);
    bdsmtest::OwnedString<TestType> s2(8, 1, fs);
    const double pos[1] = {0.17};
    REQUIRE(bdsm::configure_cb_string(s1.str, bdsmtest::plan::string_at(196.0, 8), pos) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_cb_string(s2.str, bdsmtest::plan::string_at(196.0, 8), pos) == bdsm::Status::ok);
    typename bdsm::Cluster<TestType>::Capacity cap{.banks = 1,
                                                   .strings = with_string ? 1 : 0,
                                                   .ports = 2,
                                                   .junctions = 1,
                                                   .terms = 2,
                                                   .host_ports = with_string ? 2 : 0};
    cap.max_participants = 8;
    LoneExecutor ex(8);  // before the clusters: b's quiesces it as it goes
    bdsmtest::OwnedCluster<TestType> a(cap, fs);
    bdsmtest::OwnedCluster<TestType> b(cap, fs);
    for (auto* oc : {&a, &b}) {
      bdsm::Cluster<TestType>& c = oc->cluster;
      bdsm::ModalBank<TestType>& bank = oc == &a ? b1.bank : b2.bank;
      REQUIRE(c.add_bank(&bank) == 0);
      if (with_string) REQUIRE(c.add_string(oc == &a ? &s1.str : &s2.str, 0, 0) == 0);
      const bdsm::Term spring[2] = {{c.bank_port(0, 1), 1.0}, {c.bank_port(0, 0), -0.5}};
      REQUIRE(c.add_spring_damper(spring, 2e3, 0.5) >= 0);
      REQUIRE(c.prepare() == bdsm::Status::ok);
      bank.set_state(0, 0.0, 1e-3);
      if (with_string) c.sync_boundaries();
    }
    bdsm::Cluster<TestType>& c = b.cluster;
    const bdsm::ClusterPlan& p = c.job_plan();
    CHECK(p.units() == (with_string ? 2 : 0));       // with a string: its row, and the spring's other port's
    CHECK(p.bank_units() == (with_string ? 1 : 0));  // the bank hosts the string
    for (int k = 0; k < bdsm::kJobTables; ++k) {
      const auto kind = static_cast<bdsm::JobTable>(k);
      const int units = p.table_units(kind);
      for (int capn = 1; capn <= 8; ++capn) {
        std::vector<std::uint32_t> starts;
        const std::vector<std::uint32_t> order = lpt_order(p, kind, capn, starts);
        for (int i = 0; i < units; ++i)
          CHECK(c.job_preference(kind, capn, static_cast<std::uint32_t>(i)) ==
                order[static_cast<std::size_t>(i)]);
        CHECK(c.job_preference(kind, capn, static_cast<std::uint32_t>(units)) == ~std::uint32_t{0});
      }
    }
    REQUIRE(c.template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    for (int j = 0; j < 40; ++j) {
      const int n = left_in_tick(c);
      serial_steps(a.cluster, n, (j & 1) != 0);
      REQUIRE(one_job(ex, c, n, 8, (j & 1) != 0) == bdsm::Status::ok);
      CHECK(b1.bank.position(0) == b2.bank.position(0));
      CHECK(b1.bank.velocity(0) == b2.bank.velocity(0));
      if (with_string) CHECK(s1.str.v_b() == s2.str.v_b());
    }
  }
}

// ---------------------------------------------------------------------------------------------------
// A split board: the split asked, its ranges (ADR-0003 4.3's L0; the P3 plan, P3.4)
// ---------------------------------------------------------------------------------------------------

namespace {

/// Every table's preferred owners in c's job are LPT's on p's estimates, a permutation of the table's
/// units, for every cap 1 .. the bound.
template <class T>
void check_lpt_maps(const bdsm::Cluster<T>& c, const bdsm::ClusterPlan& p) {
  for (int k = 0; k < bdsm::kJobTables; ++k) {
    const auto table = static_cast<bdsm::JobTable>(k);
    const int units = p.table_units(table);
    for (int cap = 1; cap <= c.participant_bound(); ++cap) {
      INFO("table " << k << ", cap " << cap);
      std::vector<std::uint32_t> starts;
      const std::vector<std::uint32_t> order = lpt_order(p, table, cap, starts);
      std::vector<int> seen(static_cast<std::size_t>(units), 0);
      for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(units); ++i) {
        const std::uint32_t u = c.job_preference(table, cap, i);
        CHECK(u == order[i]);
        if (u < static_cast<std::uint32_t>(units)) ++seen[u];
      }
      for (const int n : seen) CHECK(n == 1);
      CHECK(c.job_preference(table, cap, static_cast<std::uint32_t>(units)) == ~std::uint32_t{0});
    }
  }
}

}  // namespace

// Claim: the sub-stepped groups are a table of their own, in group order, one unit per group whatever
// rows its strings hang on: the groups table of a chord with a host-rate key and two sub-stepped ones (K =
// 3 and 2) has two units and the row phases' tables none for them; a unit's estimate is its strings'
// modes times its K; the maps are LPT's; a chord with no sub-stepped key has none.
// Method: KeyChord's cluster plans, the modes counted from the groups' own fast clusters.
TEMPLATE_TEST_CASE("the sub-stepped groups are units of a table of their own", "[cluster][plan]", float,
                   double) {
  for (const bool substepped : {true, false}) {
    INFO("sub-stepped keys " << substepped);
    bdsm::KeyChordSpec cs;
    cs.keys = 3;
    const int notes[3] = {84, 96, 103};
    const int ks[3] = {0, 3, 2};
    for (int k = 0; k < 3; ++k) {
      cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
      cs.key[k].unison = 2;
      cs.key[k].substeps = substepped ? ks[k] : 0;
    }
    cs.max_participants = 3;
    bdsm::HeapArena arena(bdsm::KeyChord<TestType>::required_bytes(cs));
    auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
    const bdsm::Cluster<TestType>& c = chord->cluster();
    const bdsm::ClusterPlan& p = c.job_plan();
    REQUIRE(p.groups() == (substepped ? 2 : 0));
    CHECK(p.table_units(bdsm::JobTable::groups) == p.groups());
    CHECK(p.table_units(bdsm::JobTable::apply) == p.units());
    for (int g = 0; g < p.groups(); ++g) {
      const bdsm::Cluster<TestType>& fast = chord->contact_cluster(g + 1);  // groups in key order
      double modes = 0.0;
      for (int s = 0; s < bdsm::ClusterTestAccess::strings(fast); ++s)
        modes += bdsm::ClusterTestAccess::string(fast, s)->bank().modes();
      INFO("group " << g);
      CHECK(modes > 0.0);
      CHECK(p.cost(bdsm::JobTable::groups, g) == modes * ks[g + 1]);
    }
    check_lpt_maps(c, p);
  }
}

// Claim: set_bank_ranges refuses as Cluster documents, each refusal changing nothing (the splits asked
// before it, the built plan): not_ready on an uninitialized cluster; invalid_argument on a sub-stepped
// group's fast cluster, for a bank out of range and for a count below 1; out_of_memory when the splits
// asked of every bank would pass the capacity's range room (each split bank's mode ranges against
// Capacity::mode_ranges, its port ranges against port_ranges: none at the default capacity, nor
// without a job path). Not split (1 and 1) needs no room. A split takes effect at the next prepare()
// (the plan before it unchanged), a bank off the generic path stays whole whatever is asked, and
// init() forgets every split asked. Method: the calls in turn on PlanScene clusters (room for the
// board's 3 mode and 2 port ranges; none; no job path) and on a KeyChord's fast cluster.
TEMPLATE_TEST_CASE("set_bank_ranges refuses as documented, changing nothing", "[cluster][plan]", float,
                   double) {
  {
    bdsm::Cluster<TestType> c;  // never initialized
    CHECK(c.set_bank_ranges(0, 2, 2) == bdsm::Status::not_ready);
  }
  {
    PlanScene<TestType> none;
    none.build(0);  // no job path: no room carved
    CHECK(none.cl().set_bank_ranges(0, 2, 1) == bdsm::Status::out_of_memory);
    CHECK(none.cl().set_bank_ranges(0, 1, 1) == bdsm::Status::ok);
  }
  {
    PlanScene<TestType> plain;
    plain.build(4);  // a job path with the default room: none
    CHECK(plain.cl().set_bank_ranges(0, 2, 1) == bdsm::Status::out_of_memory);
    CHECK(plain.cl().set_bank_ranges(0, 1, 2) == bdsm::Status::out_of_memory);
    CHECK(plain.cl().set_bank_ranges(0, 1, 1) == bdsm::Status::ok);
    CHECK(plain.cl().job_plan().bank(0).mode_ranges == 1);
    CHECK(plain.cl().job_plan().bank(0).role == bdsm::BankRole::whole);
  }
  PlanScene<TestType> sc;
  sc.set_split(3, 2);  // room for 3 mode and 2 port ranges: the board takes them all
  sc.build(4);
  bdsm::Cluster<TestType>& c = sc.cl();
  const bdsm::ClusterPlan& p = c.job_plan();
  REQUIRE(p.bank(0).role == bdsm::BankRole::split);
  REQUIRE(p.mode_ranges() == 3);
  REQUIRE(p.port_ranges() == 2);
  const auto asked = [&p](int b) { return std::pair{p.bank(b).mode_ranges, p.bank(b).port_ranges}; };
  // Out of range, below 1: invalid_argument; past the room, alone or with the board's: out_of_memory.
  CHECK(c.set_bank_ranges(-1, 2, 2) == bdsm::Status::invalid_argument);
  CHECK(c.set_bank_ranges(4, 2, 2) == bdsm::Status::invalid_argument);  // the scene has 4 banks
  CHECK(c.set_bank_ranges(0, 0, 2) == bdsm::Status::invalid_argument);
  CHECK(c.set_bank_ranges(0, 2, 0) == bdsm::Status::invalid_argument);
  CHECK(c.set_bank_ranges(0, 4, 2) == bdsm::Status::out_of_memory);
  CHECK(c.set_bank_ranges(0, 3, 3) == bdsm::Status::out_of_memory);
  CHECK(c.set_bank_ranges(1, 1, 2) == bdsm::Status::out_of_memory);  // with the board's 3 and 2
  CHECK(asked(0) == std::pair{3, 2});
  CHECK(asked(1) == std::pair{1, 1});
  CHECK(p.mode_ranges() == 3);
  // The board whole again, its room taken by the bar, whose 2 ports are not the generic path: the
  // plan keeps its split until prepare(), which then makes both banks whole.
  CHECK(c.set_bank_ranges(0, 1, 1) == bdsm::Status::ok);
  CHECK(c.set_bank_ranges(1, 3, 2) == bdsm::Status::ok);
  CHECK(p.mode_ranges() == 3);
  CHECK(p.bank(0).role == bdsm::BankRole::split);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  CHECK(p.mode_ranges() == 0);
  CHECK(p.port_ranges() == 0);
  CHECK(p.bank(0).role == bdsm::BankRole::whole);
  CHECK(p.bank(1).role == bdsm::BankRole::whole);
  CHECK(p.bank_units() == 2);
  CHECK(asked(1) == std::pair{3, 2});
  // init() forgets every split asked: the bar's is gone; PlanScene asks the board's again.
  sc.rebuild_cluster();
  CHECK(asked(1) == std::pair{1, 1});
  CHECK(asked(0) == std::pair{3, 2});
  CHECK(p.bank(0).role == bdsm::BankRole::split);
  // A sub-stepped group's fast cluster: its host's job steps it.
  bdsm::KeyChordSpec cs;
  cs.keys = 1;
  cs.key[0] = bdsm::default_piano_key(96, cs.fs);
  cs.key[0].unison = 1;
  cs.key[0].substeps = 3;
  bdsm::HeapArena arena(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
  REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
  bdsm::Cluster<TestType>& fast = chord->contact_cluster(0);
  REQUIRE(fast.owned_by_host());
  CHECK(fast.set_bank_ranges(0, 1, 1) == bdsm::Status::invalid_argument);
}

// Claim: a host bank on the generic path with a split asked is split at prepare() into min(asked,
// modes) mode ranges and min(asked, ports) port ranges, each non-empty, in order, covering its modes
// and its ports, their lengths within one of each other; its mode ranges follow the whole banks' units
// in the free table and make the modes table, its port ranges the ports table; a mode range's estimate
// is its modes, a port range's its ports times the bank's modes; every table's preferred owners are
// LPT's, a permutation for every cap; a re-prepare keeps the split. The bar (2 ports) stays whole, the
// plate and the hammer (no string) stay on the driver. Two banks split at once share the tables bank by bank,
// each range costed by its own bank; a host of four ports, the most off the generic path, stays whole
// whatever is asked. Method: PlanScene's board (12 modes, 6 ports) split five ways, one of them clamped
// (40 x 9 asked: 12 x 6); BoardPair's two boards (9 modes and 5 ports, 14 and 7) and its bar (4 ports).
TEMPLATE_TEST_CASE("a split board's ranges partition its modes and ports, the asked split clamped",
                   "[cluster][plan]", float, double) {
  const std::pair<int, int> splits[] = {{2, 3}, {5, 1}, {1, 6}, {12, 6}, {40, 9}};
  for (const auto& [m, q] : splits) {
    INFO("split " << m << " x " << q);
    PlanScene<TestType> sc;
    sc.set_split(m, q);
    sc.build(5);
    bdsm::Cluster<TestType>& c = sc.cl();
    const bdsm::ClusterPlan& p = c.job_plan();
    const int modes = sc.banks[0]->bank.modes();
    const int ports = sc.banks[0]->bank.ports();
    REQUIRE(modes == 12);
    REQUIRE(ports == 6);
    const int em = std::min(m, modes);
    const int ep = std::min(q, ports);
    CHECK(p.bank(0).role == bdsm::BankRole::split);
    CHECK(p.bank(1).role == bdsm::BankRole::whole);
    CHECK(p.bank(2).role == bdsm::BankRole::driver);
    CHECK(p.bank(3).role == bdsm::BankRole::driver);
    REQUIRE(p.bank_units() == 1);
    CHECK(p.unit_bank(0) == 1);
    REQUIRE(p.mode_ranges() == em);
    REQUIRE(p.port_ranges() == ep);
    // Each split: consecutive non-empty ranges from 0 to the count, lengths within one.
    const auto check_cuts = [](const auto& range, int count, int n) {
      int next = 0;
      int shortest = n;
      int longest = 0;
      for (int r = 0; r < count; ++r) {
        const bdsm::PlanRange& x = range(r);
        CHECK(x.part == 0);
        CHECK(x.begin == next);
        CHECK(x.end > x.begin);
        shortest = std::min(shortest, x.end - x.begin);
        longest = std::max(longest, x.end - x.begin);
        next = x.end;
      }
      CHECK(next == n);
      CHECK(longest - shortest <= 1);
    };
    check_cuts([&p](int r) -> const bdsm::PlanRange& { return p.mode_range(r); }, em, modes);
    check_cuts([&p](int r) -> const bdsm::PlanRange& { return p.port_range(r); }, ep, ports);
    // The tables and their estimates.
    const int before = p.units() + p.bank_units();  // the free table's units before the mode ranges
    CHECK(p.table_units(bdsm::JobTable::free) == before + em);
    CHECK(p.table_units(bdsm::JobTable::apply) == p.units());
    CHECK(p.table_units(bdsm::JobTable::advance) == p.units());
    CHECK(p.table_units(bdsm::JobTable::modes) == em);
    CHECK(p.table_units(bdsm::JobTable::ports) == ep);
    CHECK(p.cost(bdsm::JobTable::free, p.units()) == 3.0 * 3.0);  // the bar: 3 modes x (2 ports + 1)
    for (int r = 0; r < em; ++r) {
      const double len = p.mode_range(r).end - p.mode_range(r).begin;
      CHECK(p.cost(bdsm::JobTable::free, before + r) == len);
      CHECK(p.cost(bdsm::JobTable::modes, r) == len);
    }
    for (int r = 0; r < ep; ++r)
      CHECK(p.cost(bdsm::JobTable::ports, r) == (p.port_range(r).end - p.port_range(r).begin) * 12.0);
    check_lpt_maps(c, p);
    // A re-prepare keeps the split.
    REQUIRE(c.prepare() == bdsm::Status::ok);
    CHECK(p.mode_ranges() == em);
    CHECK(p.port_ranges() == ep);
    check_lpt_maps(c, p);
  }
  // Two boards at once: A's ranges, then B's, in each table, each covering its own bank.
  using Pair = bdsmtest::plan::BoardPair<TestType>;
  Pair pair;
  pair.build(5, {2, 3}, {4, 2});
  const bdsm::ClusterPlan& p = pair.cl().job_plan();
  REQUIRE(p.mode_ranges() == 6);
  REQUIRE(p.port_ranges() == 5);
  REQUIRE(p.bank_units() == 1);
  CHECK(p.unit_bank(0) == Pair::kBar);
  const int cuts_modes[6][3] = {{Pair::kA, 0, 4}, {Pair::kA, 4, 9},  {Pair::kB, 0, 3},
                                {Pair::kB, 3, 7}, {Pair::kB, 7, 10}, {Pair::kB, 10, 14}};
  const int cuts_ports[5][3] = {
      {Pair::kA, 0, 1}, {Pair::kA, 1, 3}, {Pair::kA, 3, 5}, {Pair::kB, 0, 3}, {Pair::kB, 3, 7}};
  const int before = p.units() + p.bank_units();
  for (int r = 0; r < 6; ++r) {
    INFO("mode range " << r);
    const bdsm::PlanRange& x = p.mode_range(r);
    CHECK((x.part == cuts_modes[r][0] && x.begin == cuts_modes[r][1] && x.end == cuts_modes[r][2]));
    CHECK(p.cost(bdsm::JobTable::free, before + r) == x.end - x.begin);
    CHECK(p.cost(bdsm::JobTable::modes, r) == x.end - x.begin);
  }
  for (int r = 0; r < 5; ++r) {
    INFO("port range " << r);
    const bdsm::PlanRange& x = p.port_range(r);
    CHECK((x.part == cuts_ports[r][0] && x.begin == cuts_ports[r][1] && x.end == cuts_ports[r][2]));
    CHECK(p.cost(bdsm::JobTable::ports, r) == (x.end - x.begin) * (x.part == Pair::kA ? 9.0 : 14.0));
  }
  check_lpt_maps(pair.cl(), p);
  // The bar's four ports are the most the fused kernels take, so it is not on the generic path: it stays
  // whole whatever is asked, here with the room A gives up.
  REQUIRE(pair.cl().set_bank_ranges(Pair::kA, 1, 1) == bdsm::Status::ok);
  REQUIRE(pair.cl().set_bank_ranges(Pair::kBar, 2, 2) == bdsm::Status::ok);
  REQUIRE(pair.cl().prepare() == bdsm::Status::ok);
  CHECK(p.bank(Pair::kA).role == bdsm::BankRole::whole);
  CHECK(p.bank(Pair::kBar).role == bdsm::BankRole::whole);
  CHECK(p.bank(Pair::kB).role == bdsm::BankRole::split);
  CHECK(p.mode_ranges() == 4);
  CHECK(p.port_ranges() == 2);
}

// ---------------------------------------------------------------------------------------------------
// The strings form: strings as units, split strings (ADR-0003 15.4; the P3 plan, P3.5)
// ---------------------------------------------------------------------------------------------------

namespace {

using bdsmtest::plan::StringForm;

/// One unit of a table as the tests write it: what it works on, and which one.
struct TaskView {
  bdsm::TaskKind kind;
  int index;
  friend bool operator==(const TaskView&, const TaskView&) = default;
};
/// Catch2's print of a task: its kind's number and its index.
std::ostream& operator<<(std::ostream& os, const TaskView& t) {
  return os << static_cast<int>(t.kind) << ':' << t.index;
}
/// Table t's units, in the table's order.
std::vector<TaskView> tasks_of(const bdsm::ClusterPlan& p, bdsm::JobTable t) {
  std::vector<TaskView> v;
  for (int u = 0; u < p.table_units(t); ++u) v.push_back({p.task(t, u).kind, p.task(t, u).index});
  return v;
}
/// `n` units of one kind, their indices from 0.
std::vector<TaskView> run_of(bdsm::TaskKind kind, int n) {
  std::vector<TaskView> v;
  for (int i = 0; i < n; ++i) v.push_back({kind, i});
  return v;
}
/// `lists` one after the other.
std::vector<TaskView> joined(std::initializer_list<std::vector<TaskView>> lists) {
  std::vector<TaskView> v;
  for (const std::vector<TaskView>& l : lists) v.insert(v.end(), l.begin(), l.end());
  return v;
}

/// Checks that `count` ranges, range(r) for r = first .. first + count - 1, partition [0, n) in order into
/// ranges cut on multiples of `block` that hold numbers of blocks within one of each other, all of part
/// `part`.
template <class Range>
void check_partition(Range&& range, int first, int count, int part, int n, int block) {
  int next = 0;
  int fewest = n;
  int most = 0;
  for (int r = first; r < first + count; ++r) {
    const bdsm::PlanRange& x = range(r);
    CHECK(x.part == part);
    CHECK(x.begin == next);
    CHECK(x.end > x.begin);
    CHECK(x.begin % block == 0);
    const int blocks = (x.end - x.begin + block - 1) / block;
    fewest = std::min(fewest, blocks);
    most = std::max(most, blocks);
    next = x.end;
  }
  CHECK(next == n);
  CHECK(most - fewest <= 1);
}

}  // namespace

// Claim: a row any of whose strings was asked to be a unit is in the strings form: each of its strings is a
// piece and a unit of its own, for R1's free pass and R4s's modal pass, and the row unit is its folds (R1c's
// table, and R3's), with no task in R1; the other rows stay in the row form; a string on no row asked to be
// one is a unit of its own instead of part of its neighbours'. Every table lists its units once, kind after
// kind in JobTable's order. The estimates: a string's unit its modes plus 16; a fold of R3 16 a string, of
// R1c one a string; every table's preferred owners are LPT's, for every cap. A re-prepare keeps the asks; an
// ask taken back puts the row back in the row form. Method: PlanScene with strings 0 (row board p0: 0, 1,
// 3), 8 (board p2: 7, 8), 10 (bar p0: 9, 10) and the rowless 5 asked; the lists written out by hand.
TEMPLATE_TEST_CASE("strings as units: a row in the strings form, its folds, its strings' units",
                   "[cluster][plan][strings]", float, double) {
  using K = bdsm::TaskKind;
  using R = bdsm::StringRole;
  PlanScene<TestType> sc;
  sc.set_forms({{0, true, 1, 1}, {8, true, 1, 1}, {10, true, 1, 1}, {5, true, 1, 1}});
  sc.build(5);
  bdsm::Cluster<TestType>& c = sc.cl();
  const bdsm::ClusterPlan& p = c.job_plan();
  const auto check_plan = [&] {
    REQUIRE(p.rows() == 7);
    REQUIRE(p.units() == 10);
    // 1. The pieces: one a string in the rows in the strings form (0, 2 and 5); the others as ever.
    const std::vector<std::vector<PieceView>> rows = {{{0, 1, true}, {1, 1, true}, {3, 1, true}},
                                                      {{2, 1, true}, {4, 1, true}},
                                                      {{7, 1, false}, {8, 1, false}},
                                                      {{12, 1, true}},
                                                      {},
                                                      {{9, 1, true}, {10, 1, true}},
                                                      {},
                                                      {{5, 1, true}},
                                                      {{6, 1, true}},
                                                      {{11, 1, false}}};
    for (int u = 0; u < 10; ++u) {
      INFO("row unit " << u);
      CHECK(p.unit(u).row == (u < 7 ? u : -1));
      CHECK(p.unit(u).strings == (u == 0 || u == 2 || u == 5));
      CHECK(pieces_of(p, u) == rows[static_cast<std::size_t>(u)]);
    }
    check_cover(p, 13);
    const R roles[13] = {R::unit, R::unit, R::row,  R::unit, R::row, R::row, R::row,
                         R::unit, R::unit, R::unit, R::unit, R::row, R::row};
    for (int s = 0; s < 13; ++s) {
      INFO("string " << s);
      CHECK(p.string(s).role == roles[s]);
    }
    CHECK(p.string_units() == 7);
    CHECK(p.string_mode_ranges() == 0);
    CHECK(p.string_port_ranges() == 0);
    // 2. The tables: R1's row units in the row form, the two whole host banks, the strings; the folds of the
    //    three rows; the strings again in R4s; every row unit in R3 and R5; no range anywhere.
    const std::vector<TaskView> units = {{K::string, 0}, {K::string, 1}, {K::string, 3}, {K::string, 7},
                                         {K::string, 8}, {K::string, 9}, {K::string, 10}};
    CHECK(tasks_of(p, bdsm::JobTable::free) == joined({{{K::row, 1},
                                                        {K::row, 3},
                                                        {K::row, 4},
                                                        {K::row, 6},
                                                        {K::row, 7},
                                                        {K::row, 8},
                                                        {K::row, 9},
                                                        {K::bank, 0},
                                                        {K::bank, 1}},
                                                       units}));
    CHECK(p.row_form_units() == 7);
    CHECK(p.bank_units() == 2);
    CHECK(p.unit_bank(1) == 1);
    CHECK(tasks_of(p, bdsm::JobTable::folds) == std::vector<TaskView>{{K::row, 0}, {K::row, 2}, {K::row, 5}});
    CHECK(tasks_of(p, bdsm::JobTable::strings) == units);
    CHECK(tasks_of(p, bdsm::JobTable::apply) == run_of(K::row, 10));
    CHECK(tasks_of(p, bdsm::JobTable::advance) == run_of(K::row, 10));
    for (const bdsm::JobTable t : {bdsm::JobTable::free_ports, bdsm::JobTable::ports, bdsm::JobTable::modes})
      CHECK(p.table_units(t) == 0);
    // 3. The estimates, and the maps on them.
    const auto pass = [&](int s) {
      return static_cast<double>(sc.strings[static_cast<std::size_t>(s)]->bank().modes()) + 16.0;
    };
    for (int i = 0; i < 7; ++i) {
      CHECK(p.cost(bdsm::JobTable::free, 9 + i) == pass(units[static_cast<std::size_t>(i)].index));
      CHECK(p.cost(bdsm::JobTable::strings, i) == pass(units[static_cast<std::size_t>(i)].index));
    }
    CHECK(p.cost(bdsm::JobTable::apply, 0) == 3 * 16.0);
    CHECK(p.cost(bdsm::JobTable::apply, 1) == pass(2) + pass(4));
    CHECK(p.cost(bdsm::JobTable::folds, 0) == 3.0);
    CHECK(p.cost(bdsm::JobTable::advance, 0) == 3.0);
    check_lpt_maps(c, p);
  };
  check_plan();
  REQUIRE(c.prepare() == bdsm::Status::ok);
  check_plan();
  // Taken back, one ask at a time: row 0 is in the row form again once no string of it asks.
  REQUIRE(c.set_string_units(1, true) == bdsm::Status::ok);
  REQUIRE(c.set_string_units(0, false) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  check_plan();
  REQUIRE(c.set_string_units(1, false) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  CHECK_FALSE(p.unit(0).strings);
  CHECK(pieces_of(p, 0) == bdsmtest::plan::expected_rows(true)[0]);
  CHECK(p.string_units() == 4);
  // On a KeyChord a row in the strings form keeps its sub-stepped strings in its folds: a host-rate key and
  // a sub-stepped one on segment 14, two unison strings each (KeyChordSpec::string_units).
  bdsm::KeyChordSpec cs;
  cs.keys = 2;
  for (int k = 0; k < 2; ++k) {
    cs.key[k] = bdsm::default_piano_key(k == 0 ? 84 : 96, cs.fs);
    cs.key[k].unison = 2;
    cs.key[k].substeps = k == 0 ? 0 : 3;
    cs.segment[k] = 14;
  }
  cs.string_units = true;
  cs.max_participants = 3;
  bdsm::HeapArena arena(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
  REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
  const bdsm::ClusterPlan& q = chord->cluster().job_plan();
  CHECK(tasks_of(q, bdsm::JobTable::free) == joined({{{K::bank, 0}}, run_of(K::string, 4)}));
  CHECK(tasks_of(q, bdsm::JobTable::folds) == run_of(K::row, 2));
  CHECK(tasks_of(q, bdsm::JobTable::strings) == run_of(K::string, 4));
  for (int s = 0; s < 8; ++s) CHECK(q.string(s).role == (s < 4 ? R::unit : R::substep));
  CHECK(q.pieces(0).size() == 4);
  CHECK(q.cost(bdsm::JobTable::apply, 0) == 2 * 16.0 + 2 * 4.0);
  // A chord without a job path asks nothing, whatever its spec says.
  cs.max_participants = 0;
  bdsm::HeapArena arena0(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto serial = std::make_unique<bdsm::KeyChord<TestType>>();
  CHECK(serial->init(arena0, cs) == bdsm::Status::ok);
}

// Claim: a string asked to split is split at prepare() into min(asked, its blocks) mode ranges over its slots
// (a run string's padded slots, a per-bank one's modes), cut on whole blocks of its kernels (8 slots for its
// two ports) and holding numbers of blocks within one of each other, and min(asked, its ports) port ranges;
// its row is in the strings form, its fold beside the other strings' units; its mode ranges are units of R1
// and R4s, its port ranges of R1b and R5 behind the row units; a split string on no row has a fold of its
// own; the split board's ranges come first in the tables they share. The estimates: a mode range its slots, a
// port range its ports times the string's slots in R1b, a sixteenth of that in R5; LPT's maps for every cap.
// Method: PlanScene with strings 1 and 10 (runs), 8 (per bank) and the rowless 5 and 11 split, the board 4 x
// 3; the lists written out by hand. Then plans built alone (ClusterPlan): every string size of 1 to 70 slots
// with blocks of 1, 4 and 8, 1 to 5 ports and 1 to 12 mode ranges asked; and a string that may not be split
// (PlanString::splits: one-port elements on its bank) or with nothing to cut: a unit of its own instead.
TEMPLATE_TEST_CASE(
    "a split string's ranges partition its slots on whole blocks and its ports, the asked split clamped",
    "[cluster][plan][strings]", float, double) {
  using K = bdsm::TaskKind;
  using R = bdsm::StringRole;
  PlanScene<TestType> sc;
  sc.set_split(4, 3);
  sc.set_forms({{1, false, 2, 1}, {8, false, 5, 2}, {10, false, 1, 9}, {5, false, 3, 3}, {11, false, 1, 2}});
  sc.build(5);
  bdsm::Cluster<TestType>& c = sc.cl();
  const bdsm::ClusterPlan& p = c.job_plan();
  const R roles[13] = {R::unit, R::split, R::row,  R::unit,  R::row,   R::split, R::row,
                       R::unit, R::split, R::unit, R::split, R::split, R::row};
  for (int s = 0; s < 13; ++s) {
    INFO("string " << s);
    CHECK(p.string(s).role == roles[s]);
  }
  // The strings' slots: 1's 10 modes and 10's 8 padded to 16 and 8, 5's 6 to 8; 8's and 11's own 9 and 5.
  REQUIRE(sc.strings[1]->bank().modes() == 10);
  REQUIRE(sc.strings[8]->bank().modes() == 9);
  struct Cut {
    int string, slots, modes, ports;  // the ranges expected
  };
  const Cut cuts[5] = {{1, 16, 2, 1}, {5, 8, 1, 2}, {8, 9, 2, 2}, {10, 8, 1, 2}, {11, 5, 1, 2}};
  int m = 0;
  int q = 0;
  for (const Cut& x : cuts) {
    INFO("string " << x.string);
    check_partition([&p](int r) -> const bdsm::PlanRange& { return p.string_mode_range(r); }, m, x.modes,
                    x.string, x.slots, 8);
    check_partition([&p](int r) -> const bdsm::PlanRange& { return p.string_port_range(r); }, q, x.ports,
                    x.string, 2, 1);
    for (int r = 0; r < x.modes; ++r, ++m)
      CHECK(p.cost(bdsm::JobTable::strings, 4 + m) ==
            p.string_mode_range(m).end - p.string_mode_range(m).begin);
    for (int r = 0; r < x.ports; ++r, ++q) {
      const double sums = (p.string_port_range(q).end - p.string_port_range(q).begin) * double{1.0} * x.slots;
      CHECK(p.cost(bdsm::JobTable::free_ports, 3 + q) == sums);
      CHECK(p.cost(bdsm::JobTable::advance, p.units() + q) == sums / 16.0);
    }
  }
  REQUIRE(p.string_mode_ranges() == m);
  REQUIRE(p.string_port_ranges() == q);
  REQUIRE(m == 7);
  REQUIRE(q == 9);
  CHECK(p.mode_ranges() == 4);
  CHECK(p.port_ranges() == 3);
  // The tables. Row units: rows 0, 2 and 5 in the strings form, and the rowless 5 (unit 7) and 11 (unit 9).
  const std::vector<TaskView> units = {{K::string, 0}, {K::string, 3}, {K::string, 7}, {K::string, 9}};
  CHECK(tasks_of(p, bdsm::JobTable::free) ==
        joined({{{K::row, 1}, {K::row, 3}, {K::row, 4}, {K::row, 6}, {K::row, 8}, {K::bank, 1}},
                run_of(K::bank_range, 4),
                units,
                run_of(K::string_range, 7)}));
  CHECK(tasks_of(p, bdsm::JobTable::free_ports) ==
        joined({run_of(K::bank_range, 3), run_of(K::string_range, 9)}));
  CHECK(tasks_of(p, bdsm::JobTable::folds) ==
        std::vector<TaskView>{{K::row, 0}, {K::row, 2}, {K::row, 5}, {K::row, 7}, {K::row, 9}});
  CHECK(tasks_of(p, bdsm::JobTable::apply) == run_of(K::row, 10));
  CHECK(tasks_of(p, bdsm::JobTable::strings) == joined({units, run_of(K::string_range, 7)}));
  CHECK(tasks_of(p, bdsm::JobTable::advance) == joined({run_of(K::row, 10), run_of(K::string_range, 9)}));
  CHECK(tasks_of(p, bdsm::JobTable::modes) == run_of(K::bank_range, 4));
  CHECK(tasks_of(p, bdsm::JobTable::ports) == run_of(K::bank_range, 3));
  CHECK(p.cost(bdsm::JobTable::folds, 0) == 1.0 + 16.0 + 1.0);  // string 1's hybrid terms, and three links
  check_lpt_maps(c, p);

  // Plans alone: two strings, the first split, on a row, the second its neighbour.
  bdsm::ClusterPlan::Sizes z;
  z.participants = 1;
  z.rows = 1;
  z.strings = 2;
  z.units = 3;
  z.mode_ranges = 12;
  z.port_ranges = 12;
  z.string_units = 2;
  bdsm::HeapArena arena(1 << 16);
  bdsm::ClusterPlan plan;
  plan.carve(arena, z);
  REQUIRE_FALSE(arena.failed());
  bdsm::PlanString d;
  const auto build = [&plan, &d] {
    return plan.build(
        2, 1, 0, 0,
        [&d](int s) {
          bdsm::PlanString x = d;
          if (s == 1) x.slots = x.modes = 6;
          return x;
        },
        [](int) { return bdsm::PlanBankInfo{}; }, [](int) { return 0.0; });
  };
  d.row = 0;
  d.splits = true;
  for (const int block : {1, 4, 8})
    for (int slots = 1; slots <= 70; ++slots)
      for (int ranges = 1; ranges <= 12; ++ranges) {
        d.modes = d.slots = slots;
        d.block = block;
        d.ports = 1 + (slots + ranges) % 5;
        const int ports = 1 + (slots * 3 + ranges) % 7;
        INFO(slots << " slots in blocks of " << block << ", " << d.ports << " ports, " << ranges << " x "
                   << ports << " asked");
        REQUIRE(plan.ask_string_ranges(0, ranges, ports));
        REQUIRE(build());
        const int em = std::min(ranges, (slots + block - 1) / block);
        const int ep = std::min(ports, d.ports);
        if (ranges == 1 && ports == 1) {
          REQUIRE(plan.string_mode_ranges() == 0);
          continue;
        }
        REQUIRE(plan.string(0).role == R::split);
        REQUIRE(plan.string(1).role == R::unit);
        REQUIRE(plan.string_mode_ranges() == em);
        REQUIRE(plan.string_port_ranges() == ep);
        check_partition([&plan](int r) -> const bdsm::PlanRange& { return plan.string_mode_range(r); }, 0, em,
                        0, slots, block);
        check_partition([&plan](int r) -> const bdsm::PlanRange& { return plan.string_port_range(r); }, 0, ep,
                        0, d.ports, 1);
      }
  // It may not be split, or has no mode: whole, a unit beside its neighbour's on the row; on no row, a row
  // unit of its own, in the row form.
  d = {};
  d.modes = d.slots = 40;
  d.ports = 2;
  d.block = 8;
  REQUIRE(plan.ask_string_ranges(0, 4, 2));
  for (const bool empty : {false, true})
    for (const int row : {0, -1}) {
      INFO("no mode " << empty << ", row " << row);
      d.row = row;
      d.splits = empty;
      if (empty) d.modes = d.slots = 0;
      REQUIRE(build());
      CHECK(plan.string(0).role == (row == 0 ? R::unit : R::row));
      CHECK(plan.string(1).role == plan.string(0).role);
      CHECK(plan.string_mode_ranges() == 0);
      CHECK(plan.table_units(bdsm::JobTable::folds) == (row == 0 ? 1 : 0));
      CHECK(plan.pieces() == 2);
    }
}

// Claim: set_string_units and set_string_ranges refuse as Cluster documents, each refusal changing nothing
// (the asks before it, the built plan): not_ready on an uninitialized cluster; invalid_argument on a
// sub-stepped group's fast cluster, for a string out of range, for a sub-stepped string and for a count below
// 1; out_of_memory with no room for any string unit (the default capacity, and one without a job path) and
// when the splits asked of every bank and string would pass the range room, a bank's counted with a string's.
// Asking for nothing (no unit, 1 and 1) needs no room. prepare() returns out_of_memory, the cluster
// unprepared, when the asked rows hold more strings than Capacity::string_units, a string on no row counted
// only where it is split, and prepares again once they do not. An ask takes effect at the next prepare(), and
// init() forgets it. Method: the calls in turn on PlanScene clusters, one with room for exactly the three
// strings of its board's first row, and on a KeyChord's clusters.
TEMPLATE_TEST_CASE("set_string_units and set_string_ranges refuse as documented, changing nothing",
                   "[cluster][plan][strings]", float, double) {
  {
    bdsm::Cluster<TestType> c;  // never initialized
    CHECK(c.set_string_units(0, true) == bdsm::Status::not_ready);
    CHECK(c.set_string_ranges(0, 2, 2) == bdsm::Status::not_ready);
  }
  for (const int bound : {0, 4}) {
    INFO("no room, bound " << bound);
    PlanScene<TestType> none;
    none.build(bound);
    bdsm::Cluster<TestType>& c = none.cl();
    CHECK(c.set_string_units(0, true) == bdsm::Status::out_of_memory);
    CHECK(c.set_string_ranges(0, 2, 1) == bdsm::Status::out_of_memory);
    CHECK(c.set_string_units(0, false) == bdsm::Status::ok);
    CHECK(c.set_string_ranges(0, 1, 1) == bdsm::Status::ok);
    CHECK(c.prepare() == bdsm::Status::ok);
  }
  // Room for three string units, for 5 x 4 ranges; the board split 2 x 2 first.
  PlanScene<TestType> sc;
  sc.build(4);
  auto cap = PlanScene<TestType>::capacity(4, 0, 5, 4, 0, 3);
  auto arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<TestType>::required_bytes(cap));
  bdsm::Cluster<TestType>& c = sc.cl();
  REQUIRE(c.init(*arena, cap, kFs) == bdsm::Status::ok);
  sc.oc->arena = std::move(arena);
  sc.add_parts();
  REQUIRE(c.set_bank_ranges(0, 2, 2) == bdsm::Status::ok);
  REQUIRE(c.set_string_ranges(1, 2, 1) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  const bdsm::ClusterPlan& p = c.job_plan();
  REQUIRE(p.string(1).role == bdsm::StringRole::split);
  REQUIRE(p.string_units() == 2);
  const auto asked = [&p](int s) {
    return std::tuple{p.string(s).unit, p.string(s).mode_ranges, p.string(s).port_ranges};
  };
  for (const int s : {-1, 13}) {
    CHECK(c.set_string_units(s, true) == bdsm::Status::invalid_argument);
    CHECK(c.set_string_ranges(s, 2, 2) == bdsm::Status::invalid_argument);
  }
  CHECK(c.set_string_ranges(1, 0, 2) == bdsm::Status::invalid_argument);
  CHECK(c.set_string_ranges(1, 2, 0) == bdsm::Status::invalid_argument);
  CHECK(c.set_string_ranges(1, 4, 1) == bdsm::Status::out_of_memory);  // 4 with the board's 2: past 5
  CHECK(c.set_string_ranges(3, 1, 2) == bdsm::Status::out_of_memory);  // ports: 2 + 1 + 2 past 4
  CHECK(c.set_bank_ranges(0, 4, 2) == bdsm::Status::out_of_memory);    // the bank's with the string's 2
  CHECK(asked(1) == std::tuple{false, 2, 1});
  CHECK(asked(3) == std::tuple{false, 1, 1});
  CHECK(p.bank(0).mode_ranges == 2);
  CHECK(p.string_mode_ranges() == 2);
  CHECK(c.prepared());
  // A row more than the room: prepare() refuses, and nothing steps; taken back, it prepares again.
  REQUIRE(c.set_string_units(12, true) == bdsm::Status::ok);
  CHECK(p.string(12).role == bdsm::StringRole::row);  // not before the next prepare()
  CHECK(c.prepare() == bdsm::Status::out_of_memory);
  CHECK_FALSE(c.prepared());
  CHECK(p.units() == 0);
  REQUIRE(c.set_string_units(12, false) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  CHECK(p.string(1).role == bdsm::StringRole::split);
  CHECK(p.string(12).role == bdsm::StringRole::row);
  // A per-bank string on no row (11) is a unit of its own whatever is asked: only split does it take room.
  REQUIRE(c.set_string_units(11, true) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  CHECK(p.string(11).role == bdsm::StringRole::row);
  CHECK(p.string_units() == 2);
  REQUIRE(c.set_bank_ranges(0, 1, 1) == bdsm::Status::ok);  // range room for the string's 2 x 1
  REQUIRE(c.set_string_ranges(11, 2, 1) == bdsm::Status::ok);
  CHECK(c.prepare() == bdsm::Status::out_of_memory);
  CHECK_FALSE(c.prepared());
  REQUIRE(c.set_string_ranges(11, 1, 1) == bdsm::Status::ok);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  // init() forgets the asks.
  arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<TestType>::required_bytes(cap));
  REQUIRE(c.init(*arena, cap, kFs) == bdsm::Status::ok);
  sc.oc->arena = std::move(arena);
  sc.add_parts();
  REQUIRE(c.prepare() == bdsm::Status::ok);
  CHECK(asked(1) == std::tuple{false, 1, 1});
  CHECK(p.string_units() == 0);
  // A sub-stepped string, and a sub-stepped group's fast cluster.
  bdsm::KeyChordSpec cs;
  cs.keys = 1;
  cs.key[0] = bdsm::default_piano_key(96, cs.fs);
  cs.key[0].unison = 1;
  cs.key[0].substeps = 3;
  cs.string_units = true;  // no host-rate string: nothing to ask
  bdsm::HeapArena chord_arena(bdsm::KeyChord<TestType>::required_bytes(cs));
  auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
  REQUIRE(chord->init(chord_arena, cs) == bdsm::Status::ok);
  CHECK(chord->cluster().set_string_units(0, true) == bdsm::Status::invalid_argument);
  CHECK(chord->cluster().set_string_ranges(0, 1, 1) == bdsm::Status::invalid_argument);
  bdsm::Cluster<TestType>& fast = chord->contact_cluster(0);
  REQUIRE(fast.owned_by_host());
  CHECK(fast.set_string_units(0, false) == bdsm::Status::invalid_argument);
  CHECK(fast.set_string_ranges(0, 1, 1) == bdsm::Status::invalid_argument);
}

// ---------------------------------------------------------------------------------------------------
// The assemblies: their specs take the bound; their init() and destructor quiesce
// ---------------------------------------------------------------------------------------------------

// Claim: StringKey, BridgeKey and KeyChord, which prepare their cluster inside init(), take its
// participant bound in their specs (StringKeySpec::max_participants, BridgeKeySpec's key's, and
// KeyChordSpec's own), 0 .. 64, and refuse another ("max_participants"; required_bytes 0); a
// sub-stepped key's fast cluster keeps Capacity's default (its host steps it; held, it refuses an
// executor). BridgeKey and KeyChord take the split of their board's passes too (BoardRanges, their specs'
// board_ranges): asked at init(), its room carved with the participant bound, the board split so in the
// plan, up to a range per mode and port; whole by default and, whatever is asked, without a job path (a
// bound of 0); a count outside 1 .. BoardRanges::kMax refused ("board_ranges"). Method: the bound and the
// ranges read back from each cluster and its plan, on an arena of exactly required_bytes; the refusals at
// -1 and 65, and of counts of 0 and kMax + 1.
TEMPLATE_TEST_CASE("an assembly's spec takes its cluster's participant bound and its board's ranges",
                   "[cluster][plan][assembly]", float, double) {
  const double fs = 48000.0;
  // The plan splits the assembly's board (the stand-in's 81 modes, 32 ports) into just these ranges.
  const auto check_split = [](const bdsm::ClusterPlan& p, int modes, int ports) {
    CHECK(p.mode_ranges() == modes);
    CHECK(p.port_ranges() == ports);
    CHECK(p.bank(0).role == (modes > 0 ? bdsm::BankRole::split : bdsm::BankRole::whole));
  };
  constexpr int kMany = bdsm::BoardRanges::kMax;
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;  // before the assemblies: they outlive them
  const auto arena_of = [&arenas](std::size_t bytes) -> bdsm::HeapArena& {
    REQUIRE(bytes > 0);
    return *arenas.emplace_back(std::make_unique<bdsm::HeapArena>(bytes));
  };
  {
    bdsm::StringKeySpec spec = bdsm::default_piano_key(96, fs);
    spec.unison = 2;
    spec.substeps = 3;
    spec.max_participants = 5;
    bdsm::HeapArena arena(bdsm::StringKey<TestType>::required_bytes(spec));
    auto key = std::make_unique<bdsm::StringKey<TestType>>();
    REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
    CHECK(key->cluster().participant_bound() == 5);
    CHECK(key->contact_cluster().participant_bound() == 1);  // the fast cluster: Capacity's default
    CHECK(key->cluster().job_plan().rows() == 1);
    for (const int bad : {-1, bdsm::rt::JobPlan::kMaxParticipants + 1}) {
      spec.max_participants = bad;
      CHECK(std::string(bdsm::StringKey<TestType>::invalid_field(spec)) == "max_participants");
      CHECK(bdsm::StringKey<TestType>::required_bytes(spec) == 0);
    }
  }
  {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, fs);
    spec.key.max_participants = 7;
    bdsm::HeapArena arena(bdsm::BridgeKey<TestType>::required_bytes(spec));
    auto key = std::make_unique<bdsm::BridgeKey<TestType>>();
    REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
    CHECK(key->cluster().participant_bound() == 7);
    check_split(key->cluster().job_plan(), 0, 0);
    // The board split: a range per mode and per port, so that the plan fills the room its cluster carved
    // for the job's words (a count of too few units would refuse the prepare()); and the most a spec may
    // ask for, clamped by the plan to the board's own.
    for (const bdsm::BoardRanges r : {bdsm::BoardRanges{4, 5}, bdsm::BoardRanges{1, 2},
                                      bdsm::BoardRanges{81, 32}, bdsm::BoardRanges{kMany, kMany}}) {
      spec.board_ranges = r;
      REQUIRE(key->init(arena_of(bdsm::BridgeKey<TestType>::required_bytes(spec)), spec) == bdsm::Status::ok);
      check_split(key->cluster().job_plan(), std::min(r.modes, 81), std::min(r.ports, 32));
    }
    for (const bdsm::BoardRanges r : {bdsm::BoardRanges{0, 1}, bdsm::BoardRanges{1, 0},
                                      bdsm::BoardRanges{kMany + 1, 1}, bdsm::BoardRanges{1, kMany + 1}}) {
      spec.board_ranges = r;
      CHECK(std::string(bdsm::BridgeKey<TestType>::invalid_field(spec)) == "board_ranges");
      CHECK(bdsm::BridgeKey<TestType>::required_bytes(spec) == 0);
    }
    spec.board_ranges = {};
    spec.key.max_participants = bdsm::rt::JobPlan::kMaxParticipants + 1;
    CHECK(std::string(bdsm::BridgeKey<TestType>::invalid_field(spec)) == "max_participants");
  }
  {
    bdsm::KeyChordSpec cs;
    cs.keys = 2;
    for (int k = 0; k < 2; ++k) {
      cs.key[k] = bdsm::default_piano_key(k == 0 ? 72 : 96, cs.fs);
      cs.key[k].unison = 1;
      cs.key[k].substeps = k;
      cs.key[k].max_participants = 0;  // not the chord's: unused
    }
    cs.max_participants = 3;
    bdsm::HeapArena arena(bdsm::KeyChord<TestType>::required_bytes(cs));
    auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
    CHECK(chord->cluster().participant_bound() == 3);
    CHECK(chord->contact_cluster(1).participant_bound() == 1);  // Capacity's default
    check_split(chord->cluster().job_plan(), 0, 0);
    cs.board_ranges = {6, 3};
    REQUIRE(chord->init(arena_of(bdsm::KeyChord<TestType>::required_bytes(cs)), cs) == bdsm::Status::ok);
    check_split(chord->cluster().job_plan(), 6, 3);
    cs.max_participants = 0;  // no job path: nothing to split
    REQUIRE(chord->init(arena_of(bdsm::KeyChord<TestType>::required_bytes(cs)), cs) == bdsm::Status::ok);
    CHECK(chord->cluster().job_plan().mode_ranges() == 0);
    cs.max_participants = -1;
    CHECK(bdsm::KeyChord<TestType>::required_bytes(cs) == 0);  // refused: init() would refuse it
    bdsm::HeapArena board_arena(bdsm::StandinBoard::required_bytes(bdsm::default_board_standin()));
    bdsm::StandinBoard board;
    REQUIRE(board.init(board_arena, bdsm::default_board_standin()) == bdsm::Status::ok);
    CHECK(std::string(bdsm::KeyChord<TestType>::invalid_field(cs, board.description())) ==
          "max_participants");
    cs.max_participants = 3;
    cs.board_ranges = {6, 0};
    CHECK(bdsm::KeyChord<TestType>::required_bytes(cs) == 0);
    CHECK(std::string(bdsm::KeyChord<TestType>::invalid_field(cs, board.description())) == "board_ranges");
  }
}

// Claim: who quiesces, the assemblies' part: StringKey's init(), and BridgeKey's and KeyChord's in
// each overload (on the stand-in they build, or on a board's description), quiesce the executor bound
// to their cluster before they carve anything again (the stand-in, the board, the hammers, the
// strings: a straggler may still read the memory they reuse), and the cluster's init() then forgets
// the binding; and their destruction quiesces it. Method: a LoneExecutor bound through each
// assembly's bind_executor, watching the arena of the init() again (a fresh one, so its used bytes
// start at 0): its first quiesce() comes with 0 bytes used, and init() carves after it; then the
// destruction, counted. The count alone cannot show an order: the cluster's own init() quiesces too,
// after the parts are carved, so an assembly without its early unbind passed the count. Nor does the
// count show that an assembly's own destructor quiesces before its members go: the cluster's job plan
// quiesces as it goes too, so the count passes without it. No test here could see that order: by
// rt/job.hpp's rule R1 a worker still inside the job function once run() has returned reads only the
// protocol's words, the plan's immutable data and the preference maps, never an assembly's members,
// so the members that go before the cluster's job plan (those declared after the cluster) are not read
// either way. The assemblies' own quiesce is the design's (cluster_job.hpp's "Who quiesces").
TEMPLATE_TEST_CASE("an assembly's init() and destructor quiesce its cluster's executor",
                   "[cluster][bind][assembly]", float, double) {
  const double fs = 48000.0;
  LoneExecutor ex(4);  // outlives the assemblies
  bdsm::HeapArena board_arena(bdsm::StandinBoard::required_bytes(bdsm::default_board_standin()));
  bdsm::StandinBoard board;  // the described overloads' board
  REQUIRE(board.init(board_arena, bdsm::default_board_standin()) == bdsm::Status::ok);
  // An assembly built and bound, its init() again into `again` (watched), then its destruction.
  const auto check = [&ex](auto& assembly, bdsm::HeapArena& again, auto&& init_again) {
    REQUIRE(assembly->template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    const int q = ex.quiesces();
    ex.watch(&again);
    REQUIRE(init_again() == bdsm::Status::ok);
    ex.watch(nullptr);
    CHECK(ex.quiesces() > q);
    REQUIRE(ex.watched_quiesces() > 0);
    CHECK(ex.used_at_quiesce(0) == 0);  // the first quiesce before anything was carved
    CHECK(again.used() > 0);
    CHECK_FALSE(assembly->cluster().executor_bound());
    REQUIRE(assembly->template bind_executor<SpinWait>(ex) == bdsm::Status::ok);
    const int q2 = ex.quiesces();
    assembly.reset();
    CHECK(ex.quiesces() > q2);
  };
  {
    INFO("StringKey");
    bdsm::StringKeySpec spec = bdsm::default_piano_key(60, fs);
    spec.max_participants = 4;
    const std::size_t bytes = bdsm::StringKey<TestType>::required_bytes(spec);
    bdsm::HeapArena arena(bytes);
    bdsm::HeapArena again(bytes);
    auto key = std::make_unique<bdsm::StringKey<TestType>>();
    REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
    check(key, again, [&] { return key->init(again, spec); });
  }
  for (const bool described : {false, true}) {
    INFO("BridgeKey, init() on " << (described ? "a board's description" : "its stand-in"));
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, fs);
    spec.key.max_participants = 4;
    const std::size_t bytes = bdsm::BridgeKey<TestType>::required_bytes(spec);
    bdsm::HeapArena arena(bytes);
    bdsm::HeapArena again(bytes);
    auto key = std::make_unique<bdsm::BridgeKey<TestType>>();
    REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
    check(key, again,
          [&] { return described ? key->init(again, spec, board.description()) : key->init(again, spec); });
  }
  for (const bool described : {false, true}) {
    INFO("KeyChord, init() on " << (described ? "a board's description" : "its stand-in"));
    bdsm::KeyChordSpec cs;
    cs.keys = 1;
    cs.key[0] = bdsm::default_piano_key(72, cs.fs);
    cs.key[0].unison = 1;
    cs.max_participants = 4;
    const std::size_t bytes = bdsm::KeyChord<TestType>::required_bytes(cs);
    bdsm::HeapArena arena(bytes);
    bdsm::HeapArena again(bytes);
    auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
    check(chord, again,
          [&] { return described ? chord->init(again, cs, board.description()) : chord->init(again, cs); });
  }
}

// ---------------------------------------------------------------------------------------------------
// The binding fuzz (the API tier's one fuzz: validation, refusals, no crash, no hang, the twin's bits)
// ---------------------------------------------------------------------------------------------------

namespace {

/// Counts of what one fuzz run did, for its coverage checks.
struct FuzzCounts {
  int jobs = 0, refused_jobs = 0, binds = 0, refused_binds = 0, unbinds = 0, prepares = 0, topology = 0;
  int maps = 0, refused_maps = 0, clocks = 0, impedances = 0, inits = 0, destroys = 0, fresh = 0;
  int splits = 0, refused_splits = 0, split_jobs = 0, whole_jobs = 0;
  int forms = 0, refused_forms = 0, form_jobs = 0;
  int inits_bound = 0, destroys_bound = 0;
};

/// The executors a fuzz binds: 0 the serial executor (SerialSync or SpinWait), 1 one of 8 whose
/// workers never come, 2 one of 9 (above the bound: refused), 3 the test pool (threads; when given).
template <class Pool>
struct FuzzExecutors {
  std::unique_ptr<SerialExecutor> serial = std::make_unique<SerialExecutor>();
  LoneExecutor lone{8};
  LoneExecutor over{9};
  Pool* pool = nullptr;
  [[nodiscard]] bdsm::rt::Executor& at(int i) {
    if (i == 0) return *serial;
    if (i == 1) return lone;
    if (i == 2) return over;
    return *pool;
  }
};

/// The forms the fuzz asks of its job-path twin's strings at first: two split, one a unit of its own.
const std::vector<StringForm> kFuzzForms = {{1, false, 2, 2}, {8, false, 2, 1}, {9, true, 1, 1}};
/// Its board's first split, and the range room its capacity has beside the strings'. At namespace scope: a
/// constexpr pair local to the function template, read from a lambda, is an internal error of GCC 14's.
constexpr std::pair<int, int> kFuzzSplit{4, 3};

/// The binding fuzz (the test's comment): `steps` random operations on PlanScene twins, a serial and a
/// job-path one (its board split as kFuzzSplit at first, its strings as kFuzzForms), with FuzzExecutors' (the
/// pool among them, when not null); every refusal as documented and leaving the job-path twin as it was,
/// every job the serial twin's bits, the hooks checked per job. tick() feeds the watchdog.
template <class T, class Pool, class Tick>
FuzzCounts binding_fuzz(unsigned seed, int steps, Pool* pool, Tick&& tick) {
  constexpr int kBound = 8;
  constexpr int kExtra = 3;
  std::mt19937 rng(seed);
  const auto draw = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
  // The splits' numbers come from a generator of their own: the other operations are the ones the fuzz
  // drew before it asked for splits.
  std::mt19937 split_rng(seed + 7919U);
  const auto split_draw = [&split_rng](int n) {
    return static_cast<int>(split_rng() % static_cast<unsigned>(n));
  };
  std::pair<int, int> asked = kFuzzSplit;  // the split asked of b's board last
  std::pair<int, int> built = kFuzzSplit;  // the split b's plan was built with
  // The same for b's strings, the extra ones' places included; their capacity's room beside the board's.
  const std::pair<int, int> string_room = bdsmtest::plan::range_room(kFuzzForms);
  const auto first_forms = [] {
    std::vector<StringForm> f(13 + kExtra);
    for (std::size_t s = 0; s < f.size(); ++s) f[s].string = static_cast<int>(s);
    for (const StringForm& x : kFuzzForms) f[static_cast<std::size_t>(x.string)] = x;
    return f;
  };
  std::vector<StringForm> asked_forms = first_forms();
  std::vector<StringForm> built_forms = asked_forms;
  // Whether the splits asked of the board and the strings fit the room, as Cluster counts it.
  const auto fits = [&](std::pair<int, int> board, const std::vector<StringForm>& f) {
    std::pair<int, int> sum = bdsmtest::plan::range_room(f);
    if (board != std::pair{1, 1}) sum = {sum.first + board.first, sum.second + board.second};
    return sum.first <= kFuzzSplit.first + string_room.first &&
           sum.second <= kFuzzSplit.second + string_room.second;
  };
  FuzzExecutors<Pool> ex;
  ex.pool = pool;
  const int executors = pool != nullptr ? 4 : 3;
  auto a = std::make_unique<PlanScene<T>>();
  auto b = std::make_unique<PlanScene<T>>();
  a->build(kBound, true, kExtra);
  b->set_split(kFuzzSplit.first, kFuzzSplit.second);
  b->set_forms(kFuzzForms);
  b->build(kBound, true, kExtra);
  HookLog log;
  FuzzCounts n;
  int bound_to = -1;  // the executor b is bound to, -1: none
  bool serial_sync = false;
  bool hooked = false;
  std::uint64_t block = 0;
  const auto same = [&] { return bdsmtest::plan::same_bits(a->snapshot(), b->snapshot()); };
  const auto fresh_twins = [&] {
    a = std::make_unique<PlanScene<T>>();
    b = std::make_unique<PlanScene<T>>();
    a->build(kBound, true, kExtra);
    b->set_split(kFuzzSplit.first, kFuzzSplit.second);
    b->set_forms(kFuzzForms);
    b->build(kBound, true, kExtra);
    asked = built = kFuzzSplit;
    asked_forms = built_forms = first_forms();
    bound_to = -1;
  };
  // Binds c to executor i (with SerialSync when sync, the hooks when with_hooks): ok, or for the
  // executor of 9 (above the bound) invalid_argument with the binding kept.
  const auto bind_to = [&](bdsm::Cluster<T>& c, int i, bool sync, bool with_hooks) {
    bdsm::rt::Executor& e = ex.at(i);
    bdsm::Status got = bdsm::Status::ok;
    if (i == 3) {
      got = with_hooks ? c.template bind_executor<typename Pool::Wait>(*pool, &log)
                       : c.template bind_executor<typename Pool::Wait>(*pool);
    } else if (sync) {
      got = with_hooks ? c.template bind_executor<SerialSync>(e, &log)
                       : c.template bind_executor<SerialSync>(e);
    } else {
      got = with_hooks ? c.template bind_executor<SpinWait>(e, &log) : c.template bind_executor<SpinWait>(e);
    }
    if (i == 2) {  // above the bound: refused, the binding kept
      REQUIRE(got == bdsm::Status::invalid_argument);
      REQUIRE(c.executor_bound() == (bound_to >= 0));
      ++n.refused_binds;
      return;
    }
    REQUIRE(got == bdsm::Status::ok);
    bound_to = i;
    serial_sync = sync;
    hooked = with_hooks;
    ++n.binds;
  };
  for (int step = 0; step < steps; ++step) {
    INFO("seed " << seed << ", step " << step);
    if (split_draw(8) == 0) {
      // A split asked of b's board (the serial twin's step reads no plan), in the capacity's room or past
      // it, or none (1 x 1, one time in four): the plan keeps the split it was built with until the next
      // prepare().
      std::pair<int, int> want{1, 1};
      if (split_draw(4) != 0) want = {1 + split_draw(5), 1 + split_draw(4)};
      const bool room = want == std::pair{1, 1} || fits(want, asked_forms);
      REQUIRE(b->cl().set_bank_ranges(0, want.first, want.second) ==
              (room ? bdsm::Status::ok : bdsm::Status::out_of_memory));
      if (room) asked = want;
      ++(room ? n.splits : n.refused_splits);
    }
    if (split_draw(5) == 0) {
      // A form asked of one of b's strings, or of an index past them: a unit or not, or a split, in the room
      // or past it. The plan keeps the forms it was built with until the next prepare().
      const auto strings = static_cast<int>(b->strings.size());
      const int s = split_draw(strings + 1);
      const bool there = s < strings;
      if (split_draw(3) == 0) {
        const bool unit = split_draw(2) == 0;
        REQUIRE(b->cl().set_string_units(s, unit) ==
                (there ? bdsm::Status::ok : bdsm::Status::invalid_argument));
        if (there) asked_forms[static_cast<std::size_t>(s)].unit = unit;
        ++(there ? n.forms : n.refused_forms);
      } else {
        std::vector<StringForm> want = asked_forms;
        std::pair<int, int> split{1, 1};
        if (split_draw(3) != 0) split = {1 + split_draw(3), 1 + split_draw(3)};
        if (there) {
          want[static_cast<std::size_t>(s)].mode_ranges = split.first;
          want[static_cast<std::size_t>(s)].port_ranges = split.second;
        }
        const bool room = split == std::pair{1, 1} || fits(asked, want);
        REQUIRE(b->cl().set_string_ranges(s, split.first, split.second) ==
                (!there ? bdsm::Status::invalid_argument
                 : room ? bdsm::Status::ok
                        : bdsm::Status::out_of_memory));
        if (there && room) asked_forms = want;
        ++(there && room ? n.forms : n.refused_forms);
      }
    }
    const int op = draw(100);
    bdsm::Cluster<T>& cb = b->cl();
    if (op < 45) {
      // A job: its length and cap in range or just out of it, Audit at random; a refusal changes
      // nothing, a job gives the serial twin's bits.
      const int left = left_in_tick(cb);
      const int len = draw(8) == 0 ? (draw(2) == 0 ? 0 : left + 1 + draw(3)) : 1 + draw(left);
      bdsm::rt::Executor& e = bound_to >= 0 ? ex.at(bound_to) : ex.at(0);
      const int max_cap = bound_to >= 0 ? std::min(kBound, e.max_participants()) : 1;
      const int cap = draw(10) == 0 ? (draw(2) == 0 ? 0 : max_cap + 1) : 1 + draw(max_cap);
      const bool audit = draw(2) == 0;
      const bdsm::Status want = bound_to < 0               ? bdsm::Status::not_ready
                                : len < 1 || len > left    ? bdsm::Status::invalid_argument
                                : cap < 1 || cap > max_cap ? bdsm::Status::invalid_argument
                                                           : bdsm::Status::ok;
      const auto before = b->snapshot();
      log.clear();
      REQUIRE(e.begin_block(++block, std::clamp(cap, 1, e.max_participants())) == bdsm::Status::ok);
      const bdsm::Status got =
          audit ? cb.template run_job<true>(len, cap) : cb.template run_job<false>(len, cap);
      e.end_block();
      REQUIRE(got == want);
      if (got != bdsm::Status::ok) {
        ++n.refused_jobs;
        REQUIRE(bdsmtest::plan::same_bits(before, b->snapshot()));
      } else {
        ++n.jobs;
        ++(built == std::pair{1, 1} ? n.whole_jobs : n.split_jobs);
        n.form_jobs += cb.job_plan().table_units(bdsm::JobTable::folds) > 0 ? 1 : 0;
        serial_steps(a->cl(), len, audit);
        REQUIRE(cb.last_job_fault() == bdsm::Status::ok);
        REQUIRE(same());
        if (hooked) REQUIRE(log.is_job(len, audit));
      }
    } else if (op < 55) {
      const std::int64_t k = draw(4000);
      a->events(k);
      b->events(k);
    } else if (op < 63) {
      // Bind: an executor at random (the pool half the time, when there is one; SerialSync only on
      // the serial one), with the hooks or none.
      const int i = pool != nullptr && draw(2) == 0 ? 3 : draw(executors);
      bind_to(cb, i, i == 0 && draw(2) == 0, draw(2) == 0);
    } else if (op < 66) {
      cb.unbind_executor();
      REQUIRE_FALSE(cb.executor_bound());
      bound_to = -1;
      ++n.unbinds;
    } else if (op < 72) {
      // prepare() on both: the plan built again (after a topology change too).
      REQUIRE(a->cl().prepare() == bdsm::Status::ok);
      REQUIRE(cb.prepare() == bdsm::Status::ok);
      REQUIRE(cb.executor_bound() == (bound_to >= 0));
      built = asked;
      built_forms = asked_forms;
      ++n.prepares;
    } else if (op < 75) {
      // A string added to both (unprepared until the next prepare()).
      const int host = draw(2);
      const int port = host == 0 ? 4 : 0;
      const double f0 = 600.0 + 40.0 * draw(5);
      if (a->add_extra_string(host, port, f0)) {
        REQUIRE(b->add_extra_string(host, port, f0));
        ++n.topology;
      }
    } else if (op < 81) {
      // A preference map: a random permutation in random shares, or one with a unit repeated. The first
      // units are shuffled, as many as there are row and rowless units (or the table's all, where it has
      // fewer: a free table whose rows are in the strings form); the tables' others, the host banks' units,
      // the split board's and strings' ranges, go last, unshuffled, into the last share: so the fuzz draws
      // the random numbers it drew before those units existed. For the same reason it draws one of the three
      // row phases' tables, as it drew one of their three phases before the other tables existed (T21's Leg A
      // redraws every table's maps: t21/candidates.hpp's redraw_maps).
      const auto kind = static_cast<bdsm::JobTable>(draw(3));
      const int table = cb.job_plan().table_units(kind);
      const int units = std::min(cb.job_plan().units(), table);
      const int capn = 1 + draw(kBound);
      std::vector<std::uint32_t> order(static_cast<std::size_t>(units));
      for (int u = 0; u < units; ++u) order[static_cast<std::size_t>(u)] = static_cast<std::uint32_t>(u);
      std::shuffle(order.begin(), order.end(), rng);
      for (int u = units; u < table; ++u) order.push_back(static_cast<std::uint32_t>(u));
      std::vector<std::uint32_t> starts(static_cast<std::size_t>(capn) + 1, 0);
      for (int q = 1; q < capn; ++q)
        starts[static_cast<std::size_t>(q)] = static_cast<std::uint32_t>(draw(units + 1));
      starts[static_cast<std::size_t>(capn)] = static_cast<std::uint32_t>(table);
      std::sort(starts.begin(), starts.end());
      const bool broken = units >= 2 && draw(3) == 0;
      if (broken) order[1] = order[0];
      const bdsm::Status got = cb.set_job_preference(kind, capn, order, starts);
      REQUIRE(got == (broken ? bdsm::Status::invalid_argument : bdsm::Status::ok));
      ++(broken ? n.refused_maps : n.maps);
    } else if (op < 86) {
      // The clock moved on both (negative values too, and near a tick): host updates follow it.
      const std::int64_t t = static_cast<std::int64_t>(draw(200)) - 100;
      a->cl().set_sample_time(t);
      cb.set_sample_time(t);
      ++n.clocks;
    } else if (op < 91) {
      // A staged impedance on both: committed at the next tick, inside a step.
      const int s = draw(13);
      const double z = a->strings[static_cast<std::size_t>(s)]->Z() * (1.0 + 0.01 * draw(5));
      REQUIRE(a->cl().set_string_impedance(s, z) == cb.set_string_impedance(s, z));
      ++n.impedances;
    } else if (op < 96) {
      // init() again on both (the parts added again): b quiesced and unbound.
      if (bound_to >= 0) ++n.inits_bound;
      a->rebuild_cluster();
      b->rebuild_cluster();  // forgets the asks made since, then asks for the scene's own again
      REQUIRE_FALSE(b->cl().executor_bound());
      asked = built = kFuzzSplit;
      asked_forms = built_forms = first_forms();
      bound_to = -1;
      ++n.inits;
      if (draw(2) == 0) bind_to(b->cl(), pool != nullptr ? 3 : 1, false, draw(2) == 0);
    } else if (op < 98) {
      // b destroyed while bound or not (its cluster quiesces the executor first), then both anew.
      if (bound_to >= 0) ++n.destroys_bound;
      b.reset();
      fresh_twins();
      ++n.destroys;
      if (draw(2) == 0) bind_to(b->cl(), pool != nullptr ? 3 : 1, false, draw(2) == 0);
    } else {
      // A fresh serial executor, its generations from 1 again: bound if b was bound to the old one
      // (which binding then quiesces), then the old one goes.
      auto fresh = std::make_unique<SerialExecutor>();
      if (bound_to == 0) {
        bdsm::Status got = bdsm::Status::ok;
        if (serial_sync)
          got = hooked ? cb.template bind_executor<SerialSync>(*fresh, &log)
                       : cb.template bind_executor<SerialSync>(*fresh);
        else
          got = hooked ? cb.template bind_executor<SpinWait>(*fresh, &log)
                       : cb.template bind_executor<SpinWait>(*fresh);
        REQUIRE(got == bdsm::Status::ok);
      }
      ex.serial = std::move(fresh);
      ++n.fresh;
    }
    const bool split = built != std::pair{1, 1};
    REQUIRE(b->cl().job_plan().mode_ranges() == (split ? built.first : 0));
    REQUIRE(b->cl().job_plan().port_ranges() == (split ? built.second : 0));
    for (std::size_t s = 0; s < b->strings.size(); ++s)
      REQUIRE((b->cl().job_plan().string(static_cast<int>(s)).role == bdsm::StringRole::split) ==
              built_forms[s].split());
    tick();
  }
  b.reset();  // b's cluster quiesces its executor before the executors go
  return n;
}

}  // namespace

// Claim (the API tier's fuzz of the job path's binding): through random sequences of jobs (lengths
// and caps in range and just out of it, Audit at random), bindings (the serial executor with
// SerialSync and SpinWait, one of 8 whose workers never come, one of 9, above the bound, refused; with
// hooks and without), unbindings, re-prepares, strings added, splits asked of the board and forms of the
// strings, a unit or a split (in the capacity's room and past it, taken by the next prepare()), preference
// maps (valid and broken),
// clock jumps (negative ones and ticks), staged impedances, init() again and destruction (bound or
// not) and fresh executors whose generations start again, every refusal is the documented one and
// changes nothing, every job gives the serial twin's bits with its hooks around each sample, and
// nothing crashes or hangs. Method: PlanScene twins; 2 seeds x 400 operations by default
// (BDSM_CLUSTER_FUZZ_SEEDS, BDSM_CLUSTER_FUZZ_STEPS); every kind of operation asserted to occur.
TEMPLATE_TEST_CASE("binding fuzz: refusals as documented, otherwise the serial twin's bits",
                   "[cluster][bind][fuzz]", float, double) {
  const int seeds = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_SEEDS", 2);
  const int steps = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_STEPS", 400);
  FuzzCounts all;
  for (int s = 0; s < seeds; ++s) {
    using NoPool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
    const FuzzCounts n =
        binding_fuzz<TestType, NoPool>(500U + static_cast<unsigned>(s), steps, nullptr, [] {});
    all.jobs += n.jobs;
    all.refused_jobs += n.refused_jobs;
    all.binds += n.binds;
    all.refused_binds += n.refused_binds;
    all.unbinds += n.unbinds;
    all.prepares += n.prepares;
    all.topology += n.topology;
    all.maps += n.maps;
    all.refused_maps += n.refused_maps;
    all.splits += n.splits;
    all.refused_splits += n.refused_splits;
    all.split_jobs += n.split_jobs;
    all.whole_jobs += n.whole_jobs;
    all.forms += n.forms;
    all.refused_forms += n.refused_forms;
    all.form_jobs += n.form_jobs;
    all.clocks += n.clocks;
    all.impedances += n.impedances;
    all.inits += n.inits;
    all.destroys += n.destroys;
    all.fresh += n.fresh;
  }
  CHECK(all.jobs > 0);
  CHECK(all.refused_jobs > 0);
  CHECK(all.binds > 0);
  CHECK(all.refused_binds > 0);
  CHECK(all.unbinds > 0);
  CHECK(all.prepares > 0);
  CHECK(all.topology > 0);
  CHECK(all.maps > 0);
  CHECK(all.refused_maps > 0);
  CHECK(all.splits > 0);
  CHECK(all.refused_splits > 0);
  CHECK(all.split_jobs > 0);
  CHECK(all.whole_jobs > 0);
  CHECK(all.forms > 0);
  CHECK(all.refused_forms > 0);
  CHECK(all.form_jobs > 0);
  CHECK(all.clocks > 0);
  CHECK(all.impedances > 0);
  CHECK(all.inits > 0);
  CHECK(all.destroys > 0);
  CHECK(all.fresh > 0);
}

// Claim: the binding fuzz above, with the test pool's threads among the executors (the hooked spin
// policy, every seeded control on: skipped and late workers, delays, stops, a perturbed claim order
// and the straggler, held at its first claim until the next publish or quiesce()), so that bindings,
// re-prepares, init() and destruction meet workers still inside a job function: no hang (the
// watchdog), no race (ThreadSanitizer, in the tsan label), the twin's bits; and the workers claimed
// units and the straggler was held. Method: the fuzz with a pool of min(3, cores - 1) workers, more
// rounds of it until the workers ran units and a straggler was held (coverage_loop.hpp). How
// many that takes depends on thread timing, and so does the kernel work the test does
// ([timing-dependent]: Leg B compares its exit status alone, not its kernel digest; two runs made
// 146,332 and 248,648 kernel passes in P3.3's round 1).
TEMPLATE_TEST_CASE("binding fuzz with threads: init and destruction meet stragglers, the twin's bits",
                   "[cluster][bind][fuzz][tsan][timing-dependent]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int workers = std::min(3, bdsmtest::pool::max_spin_p() - 1);
  if (workers < 1) SKIP("one core: no worker to run beside the caller");
  const int seeds = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_SEEDS", 2);
  const int steps = bdsmtest::pool::env_int("BDSM_CLUSTER_FUZZ_STEPS", 400);
  for (int s = 0; s < seeds; ++s) {
    typename Pool::Options o;
    o.workers = workers;
    o.controls = bdsmtest::pool::all_controls(900U + static_cast<std::uint64_t>(s));
    Pool pool(o);  // before the twins: the clusters quiesce it as they go
    bdsmtest::Watchdog wd("the binding fuzz with threads", [&pool](std::FILE* f) { pool.dump(f); });
    const auto covered = [&pool, workers] {
      std::uint64_t units = 0;
      std::uint64_t straggles = 0;
      for (int w = 1; w <= workers; ++w) {
        units += pool.counts(w).units.load(std::memory_order_relaxed);
        straggles += pool.counts(w).straggles.load(std::memory_order_relaxed);
      }
      return units > 0 && straggles > 0;
    };
    FuzzCounts n;
    int rounds = 0;
    const bdsmtest::CoverageLoop loop(1);
    for (; loop.more(rounds, covered); ++rounds)
      n = binding_fuzz<TestType, Pool>(900U + static_cast<unsigned>(s) + 17U * static_cast<unsigned>(rounds),
                                       steps, &pool, [&wd] { wd.tick(); });
    pool.quiesce();
    std::uint64_t units = 0;
    std::uint64_t straggles = 0;
    for (int w = 1; w <= workers; ++w) {
      units += pool.counts(w).units.load(std::memory_order_relaxed);
      straggles += pool.counts(w).straggles.load(std::memory_order_relaxed);
    }
    WARN("binding fuzz with threads, seed "
         << s << ": " << rounds << " round(s) of " << steps << " operations; worker units " << units
         << ", straggler holds " << straggles << "; last round: jobs " << n.jobs << ", inits while bound "
         << n.inits_bound << ", destructions while bound " << n.destroys_bound);
    CHECK(units > 0);
    CHECK(straggles > 0);
  }
}

// Claim: a bound cluster's prepare(), its init() and its destruction, with every worker held as a
// straggler inside the job function of the job before (held at its first claim attempt until the next
// publish or a quiesce: the test pool's straggle control at 1), wait for the workers to leave (their
// quiesce releases them) and then rebuild or free what the stragglers read: no hang (the watchdog),
// no race or use after free (ThreadSanitizer in the tsan label; the asan build), and the stragglers
// start no unit; the jobs after a re-prepare and a re-init are the serial twin's. Method: PlanScene
// twins bound to a pool of min(3, cores - 1) workers; each operation right after a job. The jobs
// before each operation run until a worker is held, for at most kHoldWaitS seconds a round: a worker
// is held only if it gets a core while a job is open, so a loaded machine needs more jobs (200 once
// passed with no hold, 2026-12-20, while Leg B ran the tests eight at a time), and how many is
// thread timing's ([timing-dependent]: Leg B compares its exit status alone, not its kernel digest).
// A round with no hold in that time fails: the straggle control would not be holding workers.
TEMPLATE_TEST_CASE("prepare, init and destruction of a bound cluster with every worker held as a straggler",
                   "[cluster][bind][tsan][timing-dependent]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int workers = std::min(3, bdsmtest::pool::max_spin_p() - 1);
  if (workers < 1) SKIP("one core: no worker to run beside the caller");
  typename Pool::Options o;
  o.workers = workers;
  o.controls.seed = 77;
  o.controls.straggle = 1.0;
  Pool pool(o);  // before the twins: the clusters quiesce it as they go
  bdsmtest::Watchdog wd("a bound cluster with stragglers held", [&pool](std::FILE* f) { pool.dump(f); });
  auto a = std::make_unique<PlanScene<TestType>>();
  auto b = std::make_unique<PlanScene<TestType>>();
  a->build(8);
  b->build(8);
  const auto job = [&](int len) {
    REQUIRE(pool.begin_block(1, workers + 1) == bdsm::Status::ok);
    REQUIRE(b->cl().template run_job<false>(len, workers + 1) == bdsm::Status::ok);
    pool.end_block();
    serial_steps(a->cl(), len, false);
    REQUIRE(bdsmtest::plan::same_bits(a->snapshot(), b->snapshot()));
    wd.tick();
  };
  const auto held = [&] {
    std::uint64_t h = 0;
    for (int w = 1; w <= workers; ++w) h += pool.counts(w).straggles.load(std::memory_order_relaxed);
    return h;
  };
  REQUIRE(b->cl().template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
  constexpr int kHoldWaitS = 30;  // a round's bound on its jobs before a hold, in seconds (the claim)
  int most_jobs = 0;              // the most jobs a round ran before its hold (reported)
  for (int round = 0; round < 6; ++round) {
    // Jobs until a worker has been held (it may sit a job out, or come after the job ended), then
    // the operation, the next job's publish not yet made. Bounded by time, not by a count of jobs:
    // the jobs a hold takes depend on when the workers get a core.
    const std::uint64_t before = held();
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(kHoldWaitS);
    int jobs = 0;
    for (; held() == before && std::chrono::steady_clock::now() < until; ++jobs)
      job(1 + (jobs % left_in_tick(b->cl())));
    most_jobs = std::max(most_jobs, jobs);
    INFO("round " << round << ": " << jobs << " jobs waiting for a hold (at most " << kHoldWaitS << " s)");
    CHECK(held() > before);
    if (round % 3 == 0) {
      REQUIRE(a->cl().prepare() == bdsm::Status::ok);
      REQUIRE(b->cl().prepare() == bdsm::Status::ok);
    } else if (round % 3 == 1) {
      a->rebuild_cluster();
      b->rebuild_cluster();
      REQUIRE(b->cl().template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
    } else {
      b.reset();  // destroyed with stragglers held: its cluster quiesces the pool first
      a = std::make_unique<PlanScene<TestType>>();
      b = std::make_unique<PlanScene<TestType>>();
      a->build(8);
      b->build(8);
      REQUIRE(b->cl().template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
    }
    job(1);
  }
  b.reset();
  pool.quiesce();
  WARN("stragglers held before each operation: the most jobs a round ran before its hold " << most_jobs);
  for (int w = 1; w <= workers; ++w)
    CHECK(pool.counts(w).straggler_units.load(std::memory_order_relaxed) == 0);
}
