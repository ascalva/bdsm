// ADR-0002 step A3 (dampers): review round 4's probes and findings, kept in the suite.
//
// Round 4 verified the dashpot's speedup (m3/dampers-cost at 67c6fc9). Its probes cover what the
// suite did not, and each kills a mutant the suite let through; all of them pass at d86da9d:
//   1. A layout whose port capacity exceeds a run's port count (Capacity::ports 4 holding
//      three-port damped strings, the damper on interior port 1). StringLayout::dashpot_terms
//      reads the dashpot's Y0 row with the segment's own stride P, as the bank does
//      (ModalBank::Y0_row). Every other layout in the suite had ports() == 3, where the strides P
//      and ports() coincide for three-port strings, and the damper-only strings have their damper
//      on port 0, where the stride does not matter: a dashpot_terms reading row d with stride
//      ports() passed the whole suite (mutant M2).
//   2. Four-port damped strings (hammer, an extra port, the damper on port 2) in a run of their
//      own: the two-pass four-port kernel with the dashpot terms from the layout's records.
//   3. A damper on interior port 0 with the hammer on port 1 (three ports). Everywhere else the
//      damper sits on the last interior port, where an interior count one short in the dashpot
//      terms changes nothing (mutant M25).
//   4. A per-bank string with four interior ports and a junction on interior port 3: the only
//      reader of the fourth slot of a string's effort row, which Cluster::clear_interior writes
//      inline (mutant M7: slot 3 not cleared; the junction's efforts pile up and T3 fails).
// Cases 1-3 put a solver port (a grounded spring-damper) on each string's hammer port: the
// dashpot's Y0 row and its interior count only feed the ftilde corrections of the other interior
// ports, which reach the result only through a solver port there. They compare layout runs with
// arena strings (the per-bank path), bit for bit.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kRows = 4;

/// A board of 16 modes on kRows rows.
template <class T>
void fill_board(pm::ModalBank<T>& b) {
  for (int n = 0; n < 16; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(90.0 + 31.0 * n, 8.0 + 0.3 * n, 0.4, kFs, c) == pm::Status::ok);
    b.set_mode(n, c);
    for (int r = 0; r < kRows; ++r) b.set_weight(r, n, std::sin((n + 1) * 0.43 * (r + 1)));
  }
  b.prepare();
}

/// One key's string for these rigs: the table's first string, 21 modes (not a multiple of the
/// lane count: padded segments).
pm::StringPhysics phys(int note) {
  pm::StringPhysics sp = pm::default_piano_key(note, kFs).strings[0];
  sp.max_modes = 21;
  return sp;
}

/// Six damped strings on a board, each with a grounded spring-damper on its hammer port; every
/// third dashpot lifted (c = 0). `interior` 2: hammer and damper ports (P = 3), the damper last
/// unless damper_first (damper on port 0, hammer on port 1); 3: hammer, an extra port and the
/// damper (P = 4). use_layout: the strings in one StringLayout of port capacity layout_ports (one
/// run), else each in its own arena (the per-bank path).
template <class T>
struct ProbeRig {
  int interior;
  bool damper_first;
  std::vector<int> notes{24, 31, 40, 47, 55, 62};
  std::unique_ptr<pmtest::OwnedBank<T>> board;
  std::unique_ptr<pm::HeapArena> larena;
  pm::StringLayout<T> layout;
  std::vector<std::unique_ptr<pm::CBString<T>>> lstr;
  std::vector<std::unique_ptr<pmtest::OwnedString<T>>> ostr;
  std::unique_ptr<pmtest::OwnedCluster<T>> oc;

  ProbeRig(bool use_layout, int interior_ports, int layout_ports, bool damper_first_ = false)
      : interior(interior_ports), damper_first(damper_first_) {
    const int S = static_cast<int>(notes.size());
    board = std::make_unique<pmtest::OwnedBank<T>>(16, kRows, kFs);
    fill_board(board->bank);
    if (use_layout) {
      typename pm::StringLayout<T>::Capacity lc{S, 0, layout_ports};
      for (const int note : notes) lc.modes += pm::string_mode_count(phys(note), kFs);
      larena = std::make_unique<pm::HeapArena>(pm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*larena, lc) == pm::Status::ok);
    }
    oc = std::make_unique<pmtest::OwnedCluster<T>>(
        typename pm::Cluster<T>::Capacity{.banks = 1, .strings = S, .host_ports = kRows}, kFs);
    pm::Cluster<T>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    for (int i = 0; i < S; ++i) {
      const int note = notes[static_cast<std::size_t>(i)];
      const pm::StringPhysics sp = phys(note);
      const pm::DamperKeySpec dk = pm::default_piano_damper(note);
      const int modes = pm::string_mode_count(sp, kFs);
      if (use_layout) {
        lstr.push_back(std::make_unique<pm::CBString<T>>());
        REQUIRE(lstr.back()->init(layout, modes, interior, kFs) == pm::Status::ok);
      } else {
        ostr.push_back(std::make_unique<pmtest::OwnedString<T>>(modes, interior, kFs));
      }
      pm::CBString<T>& st = str(i);
      const double pos3[3] = {0.125, 0.31, dk.position};
      const double pos2[2] = {damper_first ? dk.position : 0.125, damper_first ? 0.125 : dk.position};
      REQUIRE(pm::configure_cb_string(st, sp,
                                      interior == 3 ? std::span<const double>(pos3, 3)
                                                    : std::span<const double>(pos2, 2)) == pm::Status::ok);
      const double c_full = pm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
      REQUIRE(pm::configure_damper(st, sp, damper_port(), dk, (i % 3 == 2 ? 0.0 : 1.0) * c_full) ==
              pm::Status::ok);
      REQUIRE(c.add_string(&st, 0, i % kRows, 1.0) == i);
    }
    for (int i = 0; i < S; ++i) {
      const pm::Term row[1] = {{c.string_port(i, hammer_port()), 1.0}};
      REQUIRE(c.add_spring_damper(row, 3000.0 + 500.0 * i, 0.4) == i);
    }
    c.set_string_runs(use_layout);
    REQUIRE(c.prepare() == pm::Status::ok);
    REQUIRE(c.string_runs() == (use_layout ? 1 : 0));
    for (int i = 0; i < S; ++i)
      for (int n = 0; n < str(i).bank().modes(); ++n)
        str(i).bank().set_state(n, 1e-6 * std::sin(0.7 * n + i), 1e-2 * std::cos(1.3 * n + 0.5 * i));
    c.sync_boundaries();
  }
  [[nodiscard]] int damper_port() const { return damper_first ? 0 : interior - 1; }
  [[nodiscard]] int hammer_port() const { return damper_first ? 1 : 0; }
  pm::CBString<T>& str(int i) {
    return lstr.empty() ? ostr[static_cast<std::size_t>(i)]->str : *lstr[static_cast<std::size_t>(i)];
  }
  /// Sample k: a hammer-port pulse on one string at a time, then the step (audited every fifth).
  void step(int k) {
    pm::Cluster<T>& c = oc->cluster;
    const int t = k % 200;
    if (t < 20) c.external_string_effort(k / 200 % 6, hammer_port(), 0.5 * std::sin(0.2 * t));
    if (k % 5 == 1)
      c.template step<true>();
    else
      c.template step<false>();
  }
  /// Every mode's state, every port's end flow, each boundary velocity and R0, and the dampers'
  /// audited dissipation.
  std::vector<double> snapshot() {
    std::vector<double> v;
    for (int i = 0; i < static_cast<int>(notes.size()); ++i) {
      const pm::ModalBank<T>& b = str(i).bank();
      for (int n = 0; n < b.modes(); ++n) {
        v.push_back(static_cast<double>(b.position(n)));
        v.push_back(static_cast<double>(b.velocity(n)));
      }
      for (int a = 0; a < b.ports(); ++a) v.push_back(b.flow_end(a));
      v.push_back(str(i).v_b());
      v.push_back(str(i).R0());
    }
    v.push_back(oc->cluster.last_audit().damper_dissipated);
    return v;
  }
};

/// The first step at which the layout run and the per-bank path differ in any bit, or -1.
template <class T>
long first_difference(int interior, int layout_ports, int steps, bool damper_first = false) {
  ProbeRig<T> a(false, interior, layout_ports, damper_first), r(true, interior, layout_ports, damper_first);
  for (int k = 0; k < steps; ++k) {
    a.step(k);
    r.step(k);
    const std::vector<double> x = a.snapshot(), y = r.snapshot();
    REQUIRE(x.size() == y.size());
    if (std::memcmp(x.data(), y.data(), x.size() * sizeof(double)) != 0) return k;
  }
  return -1;
}

}  // namespace

TEST_CASE("Dampers review: three-port damped strings in a layout of port capacity 4 match the per-bank path",
          "[dampers][A3][probe][layout]") {
  // The layout's port rows have stride 4, the strings' Y0 blocks stride 3 (the bank's): a
  // dashpot_terms reading the damper's Y0 row with the layout's stride reads the wrong row.
  CHECK(first_difference<float>(2, 4, 600) == -1);
  CHECK(first_difference<double>(2, 4, 600) == -1);
  CHECK(first_difference<float>(2, 3, 600) == -1);
}

TEST_CASE("Dampers review: four-port damped strings (damper on port 2) in a run match the per-bank path",
          "[dampers][A3][probe][layout]") {
  CHECK(first_difference<float>(3, 4, 600) == -1);
  CHECK(first_difference<double>(3, 4, 600) == -1);
}

TEST_CASE("Dampers review: a damper on interior port 0 ahead of the hammer port matches the per-bank path",
          "[dampers][A3][probe][layout]") {
  // The dashpot's free terms correct ftilde_i for every interior port i != d. With the damper on
  // the last interior port an interior count one short changes nothing; with the damper on port 0
  // it skips the hammer port's correction, which the hammer's spring-damper reads.
  CHECK(first_difference<float>(2, 3, 600, true) == -1);
  CHECK(first_difference<double>(2, 3, 600, true) == -1);
}

TEST_CASE("Dampers review: a per-bank string with four interior ports and a junction on port 3 keeps T3",
          "[dampers][A3][probe][T3]") {
  const int note = 40;
  const pm::StringPhysics sp = phys(note);
  const pm::DamperKeySpec dk = pm::default_piano_damper(note);
  const int modes = pm::string_mode_count(sp, kFs);
  pmtest::OwnedBank<double> board(16, kRows, kFs);
  fill_board(board.bank);
  pmtest::OwnedString<double> os(modes, 4, kFs);
  const double pos[4] = {0.125, dk.position, 0.27, 0.41};
  REQUIRE(pm::configure_cb_string(os.str, sp, pos) == pm::Status::ok);
  const double c_full = pm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  REQUIRE(pm::configure_damper(os.str, sp, 1, dk, c_full) == pm::Status::ok);
  pmtest::OwnedCluster<double> oc(
      pm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = kRows}, kFs);
  REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
  REQUIRE(oc.cluster.add_string(&os.str, 0, 1, 1.0) == 0);
  const pm::Term row[1] = {{oc.cluster.string_port(0, 3), 1.0}};
  REQUIRE(oc.cluster.add_spring_damper(row, 4000.0, 0.3) == 0);
  REQUIRE(oc.cluster.prepare() == pm::Status::ok);
  REQUIRE(oc.cluster.string_run(0) == -1);  // five bank ports: the per-bank path
  for (int n = 0; n < modes; ++n)
    os.str.bank().set_state(n, 1e-6 * std::sin(0.7 * n), 1e-2 * std::cos(1.3 * n));
  oc.cluster.sync_boundaries();
  double worst = 0.0, prev_gross = 0.0;
  for (int k = 0; k < 400; ++k) {
    const double e0 = oc.cluster.energy();
    oc.cluster.step<true>();
    const double e1 = oc.cluster.energy();
    const pm::ClusterAudit& au = oc.cluster.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    worst = std::max(worst, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
    prev_gross = au.gross_work;
  }
  INFO("T3 over 400 audited steps: " << worst);
  CHECK(worst < 1e-12);
}
