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
//
// Round 4's findings, fixed after d86da9d, and their tests:
//   (a) The step's dashpot had two sources: a run's free terms read the dashpot record's c
//       (StringLayout::dashpot_terms, and the per-bank path's hybrid_free too), its effort the
//       cluster's view synced at commits (Cluster::dashpot_effort), so a c set outside the commit
//       hook ran one without the other. Now one int, the cluster's StringSlot::dash_port, decides
//       for the free terms, the effort, the audit and the run's gate, and names the port. A
//       dashpot engaged outside the hook runs neither term until its commit (bit for bit as a twin
//       that never set it, in arenas, in a layout with the runs off, and in a run); one lifted or
//       unported outside the hook keeps both on the synced port, with zero terms, until prepare().
//   (b) DamperDriver staged a damper's unsettled strings again with every frame, so a commit that
//       could never succeed (no dashpot port, an unprepared bank) cost a host update at every
//       control tick. Now such a string is blocked: not staged, reported (blocked,
//       blocked_strings), staged again once it can take its c; a commit failing at its tick is
//       counted (failed_commits) and not repeated.
// The verification of (a)'s fix found one more path: a commit staged as a value
// (set_string_impedance, or update_string_impedances, A2's compatible form for strings whose
// constants changed) took the string's Z', G' and Y' but not its dashpot, which only a hook commit
// synced. Now every commit does: a dashpot changed outside the hook and committed as a value runs
// as the hook's would, bit for bit, and T3 holds across the commit.
// Its second pass left three mutants no case killed; these cases kill them:
//   - The driver clearing a string's block only while the string is unsettled: a blocked string
//     whose damper returns to the c it last took stayed reported as blocked, with nothing pending.
//   - The effort, or the audit, taking the dashpot record's port instead of the synced one. They
//     part only when a port changes outside a prepare(). Moved onto the hammer port, the effort
//     would overwrite the spring-damper's there (the string differs from a twin re-set on its own
//     port at every step); engaged there, the audit would mix two ports' flows in fbar; removed
//     (-1), the audit would read the end flow just before the string's rows, which a NaN guard
//     string fills in a layout. The removed port's effort would land in e_int[-1], a slot no step
//     reads (the last of the previous string's row, or of the last string's external-effort row):
//     nothing shows that write, and the cases do not try.
// Its third pass found that the moved-and-engaged case checked the audit alone: the free terms on
// the record's port (CBString::dashpot_free taking it) and the effort's sum skipping the record's
// port (in the cluster or in the kernel) passed every case. The case now checks each dashpot term
// on the synced port at every step: those mutants fail it at all 200 steps after the move, as do
// the free terms' bank start flow or Y0 row and the effort's Y0 row taken at the record's port
// (not f0's psi_d: the strings are unattached, v_b = 0).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kRows = 4;

/// A board of 16 modes on kRows rows.
template <class T>
void fill_board(bdsm::ModalBank<T>& b) {
  for (int n = 0; n < 16; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(90.0 + 31.0 * n, 8.0 + 0.3 * n, 0.4, kFs, c) == bdsm::Status::ok);
    b.set_mode(n, c);
    for (int r = 0; r < kRows; ++r) b.set_weight(r, n, std::sin((n + 1) * 0.43 * (r + 1)));
  }
  b.prepare();
}

/// One key's string for these rigs: the table's first string, 21 modes (not a multiple of the
/// lane count: padded segments).
bdsm::StringPhysics phys(int note) {
  bdsm::StringPhysics sp = bdsm::default_piano_key(note, kFs).strings[0];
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
  std::unique_ptr<bdsmtest::OwnedBank<T>> board;
  std::unique_ptr<bdsm::HeapArena> larena;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> lstr;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<T>>> ostr;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;

  ProbeRig(bool use_layout, int interior_ports, int layout_ports, bool damper_first_ = false)
      : interior(interior_ports), damper_first(damper_first_) {
    const int S = static_cast<int>(notes.size());
    board = std::make_unique<bdsmtest::OwnedBank<T>>(16, kRows, kFs);
    fill_board(board->bank);
    if (use_layout) {
      typename bdsm::StringLayout<T>::Capacity lc{S, 0, layout_ports};
      for (const int note : notes) lc.modes += bdsm::string_mode_count(phys(note), kFs);
      larena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*larena, lc) == bdsm::Status::ok);
    }
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(
        typename bdsm::Cluster<T>::Capacity{.banks = 1, .strings = S, .host_ports = kRows}, kFs);
    bdsm::Cluster<T>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    for (int i = 0; i < S; ++i) {
      const int note = notes[static_cast<std::size_t>(i)];
      const bdsm::StringPhysics sp = phys(note);
      const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
      const int modes = bdsm::string_mode_count(sp, kFs);
      if (use_layout) {
        lstr.push_back(std::make_unique<bdsm::CBString<T>>());
        REQUIRE(lstr.back()->init(layout, modes, interior, kFs) == bdsm::Status::ok);
      } else {
        ostr.push_back(std::make_unique<bdsmtest::OwnedString<T>>(modes, interior, kFs));
      }
      bdsm::CBString<T>& st = str(i);
      const double pos3[3] = {0.125, 0.31, dk.position};
      const double pos2[2] = {damper_first ? dk.position : 0.125, damper_first ? 0.125 : dk.position};
      REQUIRE(
          bdsm::configure_cb_string(
              st, sp, interior == 3 ? std::span<const double>(pos3, 3) : std::span<const double>(pos2, 2)) ==
          bdsm::Status::ok);
      const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
      REQUIRE(bdsm::configure_damper(st, sp, damper_port(), dk, (i % 3 == 2 ? 0.0 : 1.0) * c_full) ==
              bdsm::Status::ok);
      REQUIRE(c.add_string(&st, 0, i % kRows, 1.0) == i);
    }
    for (int i = 0; i < S; ++i) {
      const bdsm::Term row[1] = {{c.string_port(i, hammer_port()), 1.0}};
      REQUIRE(c.add_spring_damper(row, 3000.0 + 500.0 * i, 0.4) == i);
    }
    c.set_string_runs(use_layout);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.string_runs() == (use_layout ? 1 : 0));
    for (int i = 0; i < S; ++i)
      for (int n = 0; n < str(i).bank().modes(); ++n)
        str(i).bank().set_state(n, 1e-6 * std::sin(0.7 * n + i), 1e-2 * std::cos(1.3 * n + 0.5 * i));
    c.sync_boundaries();
  }
  [[nodiscard]] int damper_port() const { return damper_first ? 0 : interior - 1; }
  [[nodiscard]] int hammer_port() const { return damper_first ? 1 : 0; }
  bdsm::CBString<T>& str(int i) {
    return lstr.empty() ? ostr[static_cast<std::size_t>(i)]->str : *lstr[static_cast<std::size_t>(i)];
  }
  /// Sample k: a hammer-port pulse on one string at a time, then the step (audited every fifth).
  void step(int k) {
    bdsm::Cluster<T>& c = oc->cluster;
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
      const bdsm::ModalBank<T>& b = str(i).bank();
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
  CHECK(first_difference<double>(2, 3, 600) == -1);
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
  const bdsm::StringPhysics sp = phys(note);
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
  const int modes = bdsm::string_mode_count(sp, kFs);
  bdsmtest::OwnedBank<double> board(16, kRows, kFs);
  fill_board(board.bank);
  bdsmtest::OwnedString<double> os(modes, 4, kFs);
  const double pos[4] = {0.125, dk.position, 0.27, 0.41};
  REQUIRE(bdsm::configure_cb_string(os.str, sp, pos) == bdsm::Status::ok);
  const double c_full = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
  REQUIRE(bdsm::configure_damper(os.str, sp, 1, dk, c_full) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<double> oc(
      bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 1, .host_ports = kRows}, kFs);
  REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
  REQUIRE(oc.cluster.add_string(&os.str, 0, 1, 1.0) == 0);
  const bdsm::Term row[1] = {{oc.cluster.string_port(0, 3), 1.0}};
  REQUIRE(oc.cluster.add_spring_damper(row, 4000.0, 0.3) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  REQUIRE(oc.cluster.string_run(0) == -1);  // five bank ports: the per-bank path
  for (int n = 0; n < modes; ++n)
    os.str.bank().set_state(n, 1e-6 * std::sin(0.7 * n), 1e-2 * std::cos(1.3 * n));
  oc.cluster.sync_boundaries();
  double worst = 0.0, prev_gross = 0.0;
  for (int k = 0; k < 400; ++k) {
    const double e0 = oc.cluster.energy();
    oc.cluster.step<true>();
    const double e1 = oc.cluster.energy();
    const bdsm::ClusterAudit& au = oc.cluster.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    worst = std::max(worst, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
    prev_gross = au.gross_work;
  }
  INFO("T3 over 400 audited steps: " << worst);
  CHECK(worst < 1e-12);
}

// ------------------------------------------------------------------ finding (a): one source

namespace {

enum class Storage { arena, layout_per_bank, layout_runs };

/// Round 4's finding (a). Three damped strings (hammer and damper ports) in their own arenas or in
/// one StringLayout (with the runs off: the per-bank path; on: one run), unattached, so that their
/// Z' and G' load no host and only the dashpot's terms and the solver move their modes. A grounded
/// spring-damper on each hammer port (the dashpot's ftilde corrections reach the solver there).
/// String 0's dashpot is engaged at prepare(), which opens a run's dashpot gate; strings 1 and 2
/// are lifted. The commit hook sets string s's dashpot to target[s]. With guard (a layout only),
/// the layout's segment 0 holds a fourth string ahead of the cluster's three, outside the cluster,
/// whose flows are not finite (a NaN velocity): its rows sit just before string 0's in the
/// layout's stores, so a read of string 0's port -1 (its end flow, flow_end(-1)) meets a NaN.
template <class T>
struct SplitRig {
  static constexpr int kS = 3;
  static constexpr int kNotes[kS] = {36, 43, 50};
  static constexpr int kGuardNote = 29;
  std::unique_ptr<bdsm::HeapArena> larena;
  bdsm::StringLayout<T> layout;
  std::unique_ptr<bdsm::CBString<T>> guard;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> lstr;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<T>>> ostr;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  double c_full[kS] = {};
  double target[kS] = {};

  explicit SplitRig(Storage storage, bool with_guard = false) {
    REQUIRE((storage != Storage::arena || !with_guard));
    if (storage != Storage::arena) {
      typename bdsm::StringLayout<T>::Capacity lc{kS + (with_guard ? 1 : 0), 0, 3};
      for (const int note : kNotes) lc.modes += bdsm::string_mode_count(phys(note), kFs);
      if (with_guard) lc.modes += bdsm::string_mode_count(phys(kGuardNote), kFs);
      larena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*larena, lc) == bdsm::Status::ok);
    }
    if (with_guard) {
      const bdsm::StringPhysics sp = phys(kGuardNote);
      guard = std::make_unique<bdsm::CBString<T>>();
      REQUIRE(guard->init(layout, bdsm::string_mode_count(sp, kFs), 2, kFs) == bdsm::Status::ok);
      REQUIRE(guard->layout_segment() == 0);
      const double pos[2] = {0.125, 0.13};
      REQUIRE(bdsm::configure_cb_string(*guard, sp, pos) == bdsm::Status::ok);
    }
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(
        typename bdsm::Cluster<T>::Capacity{.banks = 0, .strings = kS, .host_ports = 0}, kFs);
    bdsm::Cluster<T>& c = oc->cluster;
    for (int s = 0; s < kS; ++s) {
      const bdsm::StringPhysics sp = phys(kNotes[s]);
      const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(kNotes[s]);
      const int modes = bdsm::string_mode_count(sp, kFs);
      if (storage == Storage::arena) {
        ostr.push_back(std::make_unique<bdsmtest::OwnedString<T>>(modes, 2, kFs));
      } else {
        lstr.push_back(std::make_unique<bdsm::CBString<T>>());
        REQUIRE(lstr.back()->init(layout, modes, 2, kFs) == bdsm::Status::ok);
      }
      const double pos[2] = {0.125, dk.position};
      REQUIRE(bdsm::configure_cb_string(str(s), sp, pos) == bdsm::Status::ok);
      c_full[s] = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
      target[s] = s == 0 ? c_full[s] : 0.0;
      REQUIRE(bdsm::configure_damper(str(s), sp, 1, dk, target[s]) == bdsm::Status::ok);
      REQUIRE(c.add_string(&str(s)) == s);
    }
    for (int s = 0; s < kS; ++s) {
      const bdsm::Term row[1] = {{c.string_port(s, 0), 1.0}};
      REQUIRE(c.add_spring_damper(row, 2500.0 + 700.0 * s, 0.3) == s);
    }
    c.set_string_runs(storage == Storage::layout_runs);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.string_runs() == (storage == Storage::layout_runs ? 1 : 0));
    c.set_string_commit_hook(&SplitRig::hook, this);
    for (int s = 0; s < kS; ++s)
      for (int n = 0; n < str(s).bank().modes(); ++n)
        str(s).bank().set_state(n, 1e-6 * std::sin(0.9 * n + s), 1e-2 * std::cos(1.1 * n + 0.4 * s));
    if (guard) {
      guard->bank().set_state(0, 0.0, std::numeric_limits<double>::quiet_NaN());  // every flow NaN
      REQUIRE(std::isnan(guard->bank().flow_end(guard->beta_port())));
      REQUIRE(str(0).layout_segment() == 1);
    }
  }
  bdsm::Cluster<T>& cl() { return oc->cluster; }
  bdsm::CBString<T>& str(int s) {
    return lstr.empty() ? ostr[static_cast<std::size_t>(s)]->str : *lstr[static_cast<std::size_t>(s)];
  }
  static void hook(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<SplitRig*>(ctx);
    (void)self->str(s).set_dashpot(self->target[s]);
  }
  /// Sample k: hammer-port pulses, then the step (audited every seventh).
  void step(int k) {
    const int t = k % 150;
    if (t < 12) cl().external_string_effort(k / 150 % kS, 0, 0.4 * std::sin(0.3 * t));
    if (k % 7 == 3)
      cl().template step<true>();
    else
      cl().template step<false>();
  }
  /// Every mode's state, every port's end flow, each R0, and the audit's dissipation.
  std::vector<double> snapshot() {
    std::vector<double> v;
    for (int s = 0; s < kS; ++s) {
      const bdsm::ModalBank<T>& b = str(s).bank();
      for (int n = 0; n < b.modes(); ++n) {
        v.push_back(static_cast<double>(b.position(n)));
        v.push_back(static_cast<double>(b.velocity(n)));
      }
      for (int a = 0; a < b.ports(); ++a) v.push_back(b.flow_end(a));
      v.push_back(str(s).R0());
    }
    v.push_back(cl().last_audit().dissipated);
    v.push_back(cl().last_audit().damper_dissipated);
    return v;
  }
};

bool same(const std::vector<double>& a, const std::vector<double>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

/// Whether a and b are the same double, bit for bit.
bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

/// Whether a dashpot's free terms ran in the last step: they write the record's f0 and s.
struct FreeTermsTrace {
  double f0 = 0.0, s = 0.0;
  bool ran(const bdsm::CBDashpot& dp) {
    const bool changed =
        std::memcmp(&dp.f0, &f0, sizeof(double)) != 0 || std::memcmp(&dp.s, &s, sizeof(double)) != 0;
    f0 = dp.f0;
    s = dp.s;
    return changed;
  }
};

template <class T>
void engaged_outside_the_hook(Storage storage) {
  // x engages string 1's dashpot outside the commit hook at step 100 (CBString::set_dashpot on a
  // string of a prepared cluster: its Z', G' and g change at once, and the cluster reads them
  // wherever it uses them, but its view of the dashpot only at the string's next commit:
  // StringSlot::dash_port); y does not. Both stage the same engagement through the hook at step
  // 200, committed at the tick of step 224. With one view of the dashpot, x's step runs neither
  // the free terms nor the effort of string 1 until that commit, so x and y agree bit for bit at
  // every step (the string is unattached: Z' and G' reach nothing). Before the fix x's free terms
  // read the record's c and ran from step 100 while its effort waited for the commit: they
  // corrected the hammer port's ftilde, which its spring-damper read (in a run, whose gate string
  // 0 holds open, and on the per-bank path, whose hybrid_free read c as well).
  SplitRig<T> x(storage), y(storage);
  FreeTermsTrace trace;
  int differing = 0, split = 0, ran_count = 0;
  for (int k = 0; k < 600; ++k) {
    if (k == 100) {
      REQUIRE(x.str(1).set_dashpot(x.c_full[1]) == bdsm::Status::ok);
      CHECK(x.str(1).dashpot_engaged());
      CHECK_FALSE(x.cl().string_dashpot_engaged(1));
    }
    if (k == 200) {
      for (SplitRig<T>* r : {&x, &y}) {
        r->target[1] = r->c_full[1];
        REQUIRE(r->cl().stage_string_update(1) == bdsm::Status::ok);
      }
    }
    x.step(k);
    y.step(k);
    differing += same(x.snapshot(), y.snapshot()) ? 0 : 1;
    const bool ran = trace.ran(x.str(1).dashpot_state());
    split += ran != x.cl().string_dashpot_engaged(1) ? 1 : 0;
    ran_count += ran ? 1 : 0;
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", storage " << static_cast<int>(storage) << ": " << differing << " steps differ from the twin, "
       << split << " steps with string 1's free terms against the cluster's engagement, " << ran_count
       << " steps with its free terms");
  CHECK(x.cl().string_dashpot_engaged(1));
  CHECK(differing == 0);
  CHECK(split == 0);
  CHECK(ran_count == 600 - 224);  // from the commit's tick on, every step
}

template <class T>
void lifted_outside_the_hook(Storage storage, bool with_guard = false) {
  // The reverse: string 0's dashpot lifted outside the hook at step 100 (c = 0, so g = 0) and its
  // port removed outside a prepare() at step 300 (set_dashpot_port(-1), a configuration change
  // that needs one). The cluster's view keeps the dashpot engaged on port 1 until prepare(): its
  // free terms and its effort keep running together, with g = 0 (exact zeros), and never on the
  // record's port -1 (before the fix the effort wrote e_int[-1], outside the string's effort row,
  // and the audit read flow_end(-1): psi(-1) and the bank's end flow before its row). After the
  // prepare() at step 450 neither runs. With the guard string (SplitRig) the layout's rows just
  // before string 0's hold NaN: an audit that read flow_end(-1) would book T 0 NaN^2, a NaN, and
  // nothing of the cluster may turn non-finite.
  SplitRig<T> x(storage, with_guard);
  FreeTermsTrace trace;
  int split = 0, ran_count = 0, not_finite = 0;
  for (int k = 0; k < 600; ++k) {
    if (k == 100) REQUIRE(x.str(0).set_dashpot(0.0) == bdsm::Status::ok);
    if (k == 300) REQUIRE(x.str(0).set_dashpot_port(-1) == bdsm::Status::ok);
    if (k == 450) REQUIRE(x.cl().prepare() == bdsm::Status::ok);
    x.step(k);
    const bool ran = trace.ran(x.str(0).dashpot_state());
    split += ran != x.cl().string_dashpot_engaged(0) ? 1 : 0;
    ran_count += ran ? 1 : 0;
    for (const double v : x.snapshot()) not_finite += std::isfinite(v) ? 0 : 1;
    if (k >= 100 && k % 7 == 3) CHECK(x.cl().last_audit().damper_dissipated == 0.0);  // c = 0 from step 100
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", storage " << static_cast<int>(storage) << (with_guard ? ", guard" : "") << ": " << split
       << " steps with string 0's free terms against the cluster's engagement, " << ran_count
       << " steps with its free terms, " << not_finite << " values not finite");
  CHECK_FALSE(x.cl().string_dashpot_engaged(0));
  CHECK(split == 0);
  CHECK(ran_count == 450);
  CHECK(not_finite == 0);
}

template <class T>
void moved_outside_prepare(Storage storage) {
  // String 0's dashpot moved outside a prepare() at step 100 (set_dashpot_port, which resets the
  // record to c = 0 on its new port): in x onto port 0, the hammer port, where its spring-damper's
  // solver port sits (a port prepare() refuses for a dashpot); in y off the string (-1); in z onto
  // its own port 1 (the record's reset alone). No dashpot term reads the record's port: until the
  // next prepare() or commit its free terms, its effort and the audit stay on the synced port 1,
  // with the record's zero terms, so x, y and z agree bit for bit and the view stays engaged. An
  // effort sent to the record's port would overwrite x's spring-damper effort on port 0 with a
  // zero (the string would stop feeling it), and write y's one slot before the string's effort
  // row (a slot no step reads: y would not show it).
  SplitRig<T> x(storage), y(storage), z(storage);
  int differing_x = 0, differing_y = 0;
  for (int k = 0; k < 400; ++k) {
    if (k == 100) {
      REQUIRE(x.str(0).set_dashpot_port(0) == bdsm::Status::ok);
      REQUIRE(y.str(0).set_dashpot_port(-1) == bdsm::Status::ok);
      REQUIRE(z.str(0).set_dashpot_port(1) == bdsm::Status::ok);
    }
    x.step(k);
    y.step(k);
    z.step(k);
    const std::vector<double> zs = z.snapshot();
    differing_x += same(x.snapshot(), zs) ? 0 : 1;
    differing_y += same(y.snapshot(), zs) ? 0 : 1;
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", storage " << static_cast<int>(storage) << ": " << differing_x
       << " steps of the dashpot moved onto the hammer port and " << differing_y
       << " of the one removed differ from the twin re-set on its own port");
  CHECK(x.cl().string_dashpot_engaged(0));
  CHECK(y.cl().string_dashpot_engaged(0));
  CHECK(differing_x == 0);
  CHECK(differing_y == 0);
}

template <class T>
void moved_and_engaged_outside_prepare(Storage storage) {
  // String 0's dashpot moved onto port 0 and engaged there at c_full at step 100, outside a
  // prepare() and outside the commit hook (set_dashpot_port, then set_dashpot: the record holds
  // port 0, c_full and port 0's g and G_d, and the string's live Z', G' and Y' are eliminated at
  // port 0, so G'_0 = 0). Every dashpot term stays on the synced port 1, with the record's
  // coefficients; the case checks each at every step, bit for bit, from public values (before
  // the move the record's port is 1 too):
  //   - the free terms: f0 is port 1's start flow, s = f0 + ftilde_1, and ftilde_0 is corrected
  //     with Y0's row 1 (dashpot_free corrects every ftilde_i but the dashpot's own);
  //   - the effort, seen in string 0's reaction (unattached: delta = 0): reaction_of with the live
  //     Z', R0 and G' and the efforts e_0, the spring-damper's, and e_1 = -g (s - G_d delta +
  //     Y0(1, 0) e_0), written out rather than computed by CBString::dashpot_effort, so that its
  //     sum's skip index and Y0 row are checked too (after the move G'_0 = 0: e_0 reaches the
  //     reaction through e_1 alone);
  //   - the audit, at the steps SplitRig::step audits: the damper dissipation is the record's
  //     T c fbar^2 with the end flow at port 1 (CBString::dashpot_dissipation(record, T,
  //     flow_end(1)); string 0 is the only one engaged in the view).
  // A dashpot term that reads the record's port (the free terms' port, the bank's start flow
  // there or Y0 row; the effort's slot, Y0 row or sum's skip index, in the cluster or in the
  // kernel) fails its check at each of the 200 steps after the move; the audit's end flow there
  // (which would mix two ports' flows in fbar) fails at each audited one. Every value stays
  // finite. Not checked: f0's constraint-mode part psi_d v_b, zero on an unattached string, so a
  // psi_d taken at the record's port passes.
  SplitRig<T> x(storage);
  int f0_off = 0, s_off = 0, ftilde_off = 0, effort_off = 0;
  int audited = 0, mismatched = 0, zero = 0, not_finite = 0;
  for (int k = 0; k < 300; ++k) {
    if (k == 100) {
      REQUIRE(x.str(0).set_dashpot_port(0) == bdsm::Status::ok);
      REQUIRE(x.str(0).set_dashpot(x.c_full[0]) == bdsm::Status::ok);
      REQUIRE(x.str(0).dashpot_port() == 0);
    }
    x.step(k);
    for (const double v : x.snapshot()) not_finite += std::isfinite(v) ? 0 : 1;
    const bdsm::CBString<T>& st = x.str(0);
    const bdsm::CBDashpot& dp = st.dashpot_state();
    f0_off += same_bits(dp.f0, st.flow_now(1)) ? 0 : 1;
    s_off += same_bits(dp.s, dp.f0 + st.ftilde(1)) ? 0 : 1;
    const double ftilde0 = bdsm::fmadd(-(dp.g * dp.s), st.bank().Y0(1, 0),
                                       bdsm::fmadd(st.psi(0), st.v_b_start(), st.bank().flow_free(0)));
    ftilde_off += same_bits(st.ftilde(0), ftilde0) ? 0 : 1;
    double e[2] = {0.0 + -x.cl().junction_force(0), 0.0};
    e[1] = -dp.g * bdsm::fmadd(st.bank().Y0(1, 0), e[0], bdsm::fmadd(-dp.G_d, 0.0, dp.s));
    bdsm::CBBoundary bd{};
    bd.Z = st.Z();
    bd.R0 = st.R0();
    const double G[2] = {st.G(0), st.G(1)};
    effort_off +=
        same_bits(x.cl().string_reaction(0), bdsm::CBString<T>::reaction_of(bd, 2, G, e, 0.0)) ? 0 : 1;
    if (k % 7 != 3) continue;  // the steps SplitRig::step audits
    const double got = x.cl().last_audit().damper_dissipated;
    ++audited;
    mismatched +=
        same_bits(got, bdsm::CBString<T>::dashpot_dissipation(dp, 1.0 / kFs, st.flow_end(1))) ? 0 : 1;
    zero += got > 0.0 ? 0 : 1;
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", storage " << static_cast<int>(storage) << ": steps of 300 off the synced port: f0 " << f0_off
       << ", s " << s_off << ", ftilde_0 " << ftilde_off << ", the effort " << effort_off << "; "
       << mismatched << " of " << audited
       << " audited steps book another damper dissipation than the synced port's, " << zero << " book none; "
       << not_finite << " values not finite");
  CHECK(x.cl().string_dashpot_engaged(0));
  CHECK(f0_off == 0);
  CHECK(s_off == 0);
  CHECK(ftilde_off == 0);
  CHECK(effort_off == 0);
  CHECK(audited == 43);
  CHECK(mismatched == 0);
  CHECK(zero == 0);
  CHECK(not_finite == 0);
}

}  // namespace

TEST_CASE("Dampers review: a dashpot engaged outside the commit hook runs neither term until its commit",
          "[dampers][A3][probe][one-source]") {
  for (const Storage storage : {Storage::arena, Storage::layout_per_bank, Storage::layout_runs}) {
    engaged_outside_the_hook<float>(storage);
    engaged_outside_the_hook<double>(storage);
  }
}

TEST_CASE("Dampers review: a dashpot lifted or unported outside the hook keeps both terms on the synced port",
          "[dampers][A3][probe][one-source]") {
  for (const Storage storage : {Storage::arena, Storage::layout_per_bank, Storage::layout_runs}) {
    lifted_outside_the_hook<float>(storage);
    lifted_outside_the_hook<double>(storage);
  }
  // In a layout, with the guard string ahead of string 0. (In an arena the slots before a string's
  // rows are alignment padding, which no call sets, and c = 0 books 0 for any finite value there.)
  for (const Storage storage : {Storage::layout_per_bank, Storage::layout_runs}) {
    lifted_outside_the_hook<float>(storage, true);
    lifted_outside_the_hook<double>(storage, true);
  }
}

TEST_CASE("Dampers review: a dashpot moved outside prepare() keeps its effort on the synced port",
          "[dampers][A3][probe][one-source]") {
  for (const Storage storage : {Storage::arena, Storage::layout_per_bank, Storage::layout_runs}) {
    moved_outside_prepare<float>(storage);
    moved_outside_prepare<double>(storage);
  }
}

TEST_CASE("Dampers review: a dashpot moved and engaged outside prepare() keeps every term on the synced port",
          "[dampers][A3][probe][one-source]") {
  for (const Storage storage : {Storage::arena, Storage::layout_per_bank, Storage::layout_runs}) {
    moved_and_engaged_outside_prepare<float>(storage);
    moved_and_engaged_outside_prepare<double>(storage);
  }
}

// ------------------------------------------------------------------ finding (a): value commits

namespace {

template <class T>
void value_commit_after_outside_change(Storage storage, int s, bool compat) {
  // The verification of finding (a)'s fix: x changes string s's dashpot outside the commit hook at
  // step 100 (CBString::set_dashpot: string 1, lifted at prepare(), engaged at c_full; string 0,
  // engaged at prepare(), lifted) and commits the string at once as a value: through
  // update_string_impedances({s}), A2's compatible form for strings whose constants changed (it
  // stages their current Z), or through set_string_impedance(s, its Z) and apply_host_updates. y
  // makes the same change in the commit hook (stage_string_update, apply_host_updates). Either
  // commit takes the string's Z' into its record and its G' and Y' into the solver blocks, and so
  // must take its dashpot: x and y agree bit for bit at every step, and x's view of the dashpot
  // follows the string from the commit on. Before the fix only a hook commit synced the view: x
  // stepped an engaged string's eliminated Z', G' and Y' with neither dashpot term (T3 2.4e-7 in
  // the next case), and kept a lifted one's terms running, as exact zeros, with the view engaged.
  SplitRig<T> x(storage), y(storage);
  const double c = s == 1 ? x.c_full[1] : 0.0;
  FreeTermsTrace trace;
  int differing = 0, split = 0, ran_count = 0;
  for (int k = 0; k < 600; ++k) {
    if (k == 100) {
      REQUIRE(x.str(s).set_dashpot(c) == bdsm::Status::ok);
      if (compat) {
        const int list[1] = {s};
        REQUIRE(x.cl().update_string_impedances(list) == bdsm::Status::ok);
      } else {
        REQUIRE(x.cl().set_string_impedance(s, x.str(s).Z()) == bdsm::Status::ok);
        REQUIRE(x.cl().apply_host_updates() == bdsm::Status::ok);
      }
      CHECK(x.cl().last_host_update().strings == 1);
      CHECK(x.cl().string_dashpot_engaged(s) == x.str(s).dashpot_engaged());
      y.target[s] = c;
      REQUIRE(y.cl().stage_string_update(s) == bdsm::Status::ok);
      REQUIRE(y.cl().apply_host_updates() == bdsm::Status::ok);
    }
    x.step(k);
    y.step(k);
    differing += same(x.snapshot(), y.snapshot()) ? 0 : 1;
    const bool ran = trace.ran(x.str(s).dashpot_state());
    split += ran != x.cl().string_dashpot_engaged(s) ? 1 : 0;
    ran_count += ran ? 1 : 0;
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", storage " << static_cast<int>(storage) << ", string " << s
       << (compat ? ", update_string_impedances: " : ", set_string_impedance: ") << differing
       << " steps differ from the hook's twin, " << split << " steps with string " << s
       << "'s free terms against the cluster's engagement, " << ran_count << " steps with its free terms");
  CHECK(x.cl().string_dashpot_engaged(s) == (s == 1));
  CHECK(differing == 0);
  CHECK(split == 0);
  CHECK(ran_count == (s == 1 ? 500 : 100));  // from the commit on (string 1), until it (string 0)
}

/// T3 over 300 audited steps of ProbeRig's six strings on the board (arenas, the per-bank path,
/// or one layout run). At step 40 string 2's dashpot (lifted at prepare()) is engaged and string
/// 0's lifted, outside the commit hook, and both strings are committed at once through
/// update_string_impedances: their Z' enters the board's host rows, their G' and Y' the solver
/// blocks, and their dashpots the step.
double t3_value_commit(bool use_layout) {
  ProbeRig<double> r(use_layout, 2, 3);
  bdsm::Cluster<double>& c = r.oc->cluster;
  double worst = 0.0, prev_gross = 0.0;
  for (int k = 0; k < 300; ++k) {
    if (k == 40) {
      const int note = r.notes[2];
      const bdsm::StringPhysics sp = phys(note);
      const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
      REQUIRE(r.str(2).set_dashpot(bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s)) ==
              bdsm::Status::ok);
      REQUIRE(r.str(0).set_dashpot(0.0) == bdsm::Status::ok);
      const int list[2] = {0, 2};
      REQUIRE(c.update_string_impedances(list) == bdsm::Status::ok);
      CHECK(c.last_host_update().strings == 2);
      CHECK(c.string_dashpot_engaged(2));
      CHECK_FALSE(c.string_dashpot_engaged(0));
    }
    const int t = k % 200;
    if (t < 20) c.external_string_effort(k / 200 % 6, r.hammer_port(), 0.5 * std::sin(0.2 * t));
    const double e0 = c.energy();
    c.step<true>();
    const double e1 = c.energy();
    const bdsm::ClusterAudit& au = c.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
    worst = std::max(worst, std::fabs(err) / std::max({e0, e1, au.gross_work, prev_gross, 1e-30}));
    prev_gross = au.gross_work;
  }
  return worst;
}

}  // namespace

TEST_CASE("Dampers review: a value commit takes a dashpot changed outside the hook, as a hook commit does",
          "[dampers][A3][probe][one-source]") {
  for (const Storage storage : {Storage::arena, Storage::layout_per_bank, Storage::layout_runs})
    for (const int s : {1, 0})
      for (const bool compat : {true, false}) {
        value_commit_after_outside_change<float>(storage, s, compat);
        value_commit_after_outside_change<double>(storage, s, compat);
      }
}

TEST_CASE("Dampers review: T3 holds across a value commit of dashpots changed outside the hook",
          "[dampers][A3][probe][one-source][T3]") {
  for (const bool use_layout : {false, true}) {
    const double worst = t3_value_commit(use_layout);
    INFO((use_layout ? "a layout run" : "arenas") << ": T3 over 300 audited steps " << worst);
    CHECK(worst < 1e-12);
  }
}

// ------------------------------------------------------------------ finding (b): commits that fail

namespace {

/// Round 4's finding (b): two damped strings (C3 and C4, dampers 0 and 1) on a board, driven by
/// a DamperDriver, both dampers engaged at prepare(), ringing. ticks() sends the same frame at
/// each of k control ticks and steps a tick's samples after each: the frame's staged strings
/// are committed at the tick's first sample, one host update per tick with anything staged.
struct DriverRig {
  std::unique_ptr<bdsmtest::OwnedBank<double>> board;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> str;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  std::unique_ptr<bdsm::HeapArena> darena;
  bdsm::DamperDriver<double> drv;
  double c_full[2] = {};

  DriverRig() {
    board = std::make_unique<bdsmtest::OwnedBank<double>>(16, kRows, kFs);
    fill_board(board->bank);
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(
        bdsm::Cluster<double>::Capacity{.banks = 1, .strings = 2, .host_ports = kRows}, kFs);
    bdsm::Cluster<double>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    darena = std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<double>::required_bytes(2, 2));
    REQUIRE(drv.init(*darena, c, 2, 2) == bdsm::Status::ok);
    for (int s = 0; s < 2; ++s) {
      const int note = 48 + 12 * s;
      const bdsm::StringPhysics sp = phys(note);
      const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
      str.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 2, kFs));
      bdsm::CBString<double>& st = str.back()->str;
      const double pos[2] = {0.125, dk.position};
      REQUIRE(bdsm::configure_cb_string(st, sp, pos) == bdsm::Status::ok);
      c_full[s] = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
      REQUIRE(bdsm::configure_damper(st, sp, 1, dk, c_full[s]) == bdsm::Status::ok);
      REQUIRE(c.add_string(&st, 0, s, 1.0) == s);
      REQUIRE(drv.add_string(s, s, &st, c_full[s]) == bdsm::Status::ok);
    }
    REQUIRE(c.prepare() == bdsm::Status::ok);
    drv.attach();
    for (int s = 0; s < 2; ++s)
      for (int n = 0; n < st(s).bank().modes(); ++n)
        st(s).bank().set_state(n, 1e-6 * std::sin(0.7 * n + s), 1e-2 * std::cos(1.3 * n));
    c.sync_boundaries();
  }
  bdsm::CBString<double>& st(int s) { return str[static_cast<std::size_t>(s)]->str; }
  bdsm::Cluster<double>& cl() { return oc->cluster; }
  void ticks(int k, double e0, double e1) {
    for (int t = 0; t < k; ++t) {
      REQUIRE(cl().sample_time() % bdsm::kControlPeriod == 0);
      (void)drv.set_engagement(0, e0);
      (void)drv.set_engagement(1, e1);
      for (int n = 0; n < bdsm::kControlPeriod; ++n) cl().step();
    }
  }
};

}  // namespace

TEST_CASE("Dampers review: a string whose dashpot port was removed costs no host update per tick",
          "[dampers][A3][probe][driver]") {
  // Before the fix the driver staged a damper's unsettled strings again with every frame, and the
  // commit of a string without a dashpot port failed at every tick: one host update per control
  // tick, for as long as the frames came (41 commits over these 40 ticks, the last update at the
  // last tick). Now such a string is blocked, reported and not staged.
  DriverRig r;
  r.ticks(2, 1.0, 1.0);  // settled: nothing staged
  CHECK(r.drv.commits() == 0);
  // String 0's dashpot port removed after add_string (prepared, as a configuration change must
  // be): its set_dashpot refuses every c.
  REQUIRE(r.st(0).set_dashpot_port(-1) == bdsm::Status::ok);
  REQUIRE(r.cl().prepare() == bdsm::Status::ok);
  const std::int64_t first = r.cl().sample_time();
  r.ticks(40, 0.0, 0.0);  // both dampers lift, then 39 equal frames
  INFO("commits " << r.drv.commits() << ", last host update at sample " << r.cl().last_host_update().sample
                  << " (the lift's tick: " << first << ")");
  CHECK(r.drv.commits() == 1);  // string 1's lift, once
  CHECK(r.cl().last_host_update().sample == first);
  CHECK(r.drv.failed_commits() == 0);
  CHECK(r.drv.blocked(0));
  CHECK_FALSE(r.drv.blocked(1));
  CHECK(r.drv.blocked_strings() == 1);
  CHECK(r.st(1).dashpot() == 0.0);
  CHECK(r.drv.applied(0) == r.c_full[0]);  // what string 0 last took
  // The port back (prepared again; its c is 0 now): the next frame stages it, the tick commits it.
  REQUIRE(r.st(0).set_dashpot_port(1) == bdsm::Status::ok);
  REQUIRE(r.cl().prepare() == bdsm::Status::ok);
  r.ticks(1, 0.0, 0.0);
  CHECK_FALSE(r.drv.blocked(0));
  CHECK(r.drv.blocked_strings() == 0);
  CHECK(r.drv.applied(0) == 0.0);
  CHECK(r.drv.commits() == 2);
  r.ticks(1, 1.0, 1.0);  // and both engage again
  CHECK(r.st(0).dashpot() == r.c_full[0]);
  CHECK(r.st(1).dashpot() == r.c_full[1]);
  CHECK(r.cl().string_dashpot_engaged(0));
  CHECK(r.drv.commits() == 4);
  CHECK(r.drv.failed_commits() == 0);
}

TEST_CASE("Dampers review: a string whose bank is not prepared is blocked until it is",
          "[dampers][A3][probe][driver]") {
  DriverRig r;
  r.ticks(1, 1.0, 1.0);
  // String 1's bank changed after prepare() (here a weight set to its own value: prepared() is
  // false until the next prepare, and set_dashpot refuses with not_ready).
  bdsm::ModalBank<double>& b = r.st(1).bank();
  b.set_weight(0, 0, b.weight(0, 0));
  REQUIRE_FALSE(b.prepared());
  const std::int64_t before = r.cl().last_host_update().sample;
  r.ticks(30, 1.0, 0.0);  // damper 1 lifts, then 29 equal frames
  CHECK(r.drv.commits() == 0);
  CHECK(r.cl().last_host_update().sample == before);
  CHECK(r.drv.blocked(1));
  CHECK(r.drv.blocked_strings() == 1);
  CHECK(r.st(1).dashpot() == r.c_full[1]);
  // Prepared again: the next frame stages the lift.
  REQUIRE(r.st(1).prepare() == bdsm::Status::ok);
  r.ticks(1, 1.0, 0.0);
  CHECK_FALSE(r.drv.blocked(1));
  CHECK(r.drv.commits() == 1);
  CHECK(r.st(1).dashpot() == 0.0);
  CHECK_FALSE(r.cl().string_dashpot_engaged(1));
}

TEST_CASE("Dampers review: a commit that fails at its tick is counted and not repeated",
          "[dampers][A3][probe][driver]") {
  // The string could take its c at the frame and not at the tick (its port removed in between):
  // the hook's set_dashpot fails once, failed_commits counts it, and from the next frame on the
  // string is blocked instead of staged.
  DriverRig r;
  r.ticks(1, 1.0, 1.0);
  REQUIRE(r.drv.set_engagement(0, 0.0) == 1);  // staged for the next tick
  REQUIRE(r.st(0).set_dashpot_port(-1) == bdsm::Status::ok);
  for (int n = 0; n < bdsm::kControlPeriod; ++n) r.cl().step();  // the tick: the commit fails
  CHECK(r.drv.commits() == 1);
  CHECK(r.drv.failed_commits() == 1);
  CHECK_FALSE(r.cl().string_dashpot_engaged(0));  // the commit synced the cluster's view
  r.ticks(20, 0.0, 1.0);
  CHECK(r.drv.commits() == 1);
  CHECK(r.drv.failed_commits() == 1);
  CHECK(r.drv.blocked(0));
}

TEST_CASE("Dampers review: a blocked string whose damper returns to the c it last took is not blocked",
          "[dampers][A3][probe][driver]") {
  // String 0 is blocked by a lift it cannot take (its port removed), then its damper engages again
  // before the port is back: the frame's c is the c the string last took, so the string is
  // settled and nothing is pending. It is no longer reported as blocked, and nothing is staged or
  // committed.
  DriverRig r;
  r.ticks(1, 1.0, 1.0);
  REQUIRE(r.st(0).set_dashpot_port(-1) == bdsm::Status::ok);
  REQUIRE(r.cl().prepare() == bdsm::Status::ok);
  const std::int64_t before = r.cl().last_host_update().sample;
  r.ticks(3, 0.0, 1.0);  // damper 0 lifts: string 0 cannot take c = 0
  REQUIRE(r.drv.blocked(0));
  REQUIRE(r.drv.blocked_strings() == 1);
  r.ticks(3, 1.0, 1.0);  // and engages again: c_full, the c it last took
  CHECK_FALSE(r.drv.blocked(0));
  CHECK(r.drv.blocked_strings() == 0);
  CHECK(r.drv.applied(0) == r.c_full[0]);
  CHECK(r.drv.set_engagement(0, 1.0) == 0);  // settled: an equal frame does nothing
  CHECK(r.cl().staged_strings() == 0);
  CHECK(r.drv.commits() == 0);
  CHECK(r.cl().last_host_update().sample == before);
}
