// Damped strings in StringLayout runs (the cost follow-up of ADR-0002 step A3): the fused one-pass
// kernel of three-port strings (hammer, damper, beta) and the dashpot terms that the layout computes
// from its contiguous records, against the per-bank path (two passes, the dashpot terms of the
// string objects), bit for bit. The scene: piano strings (every third key, its unisons and both
// polarizations, up to 24 modes) on a board, damped strings with hammer and damper ports,
// damper-only strings and undamped strings in runs of their port counts; dampers engaged, lifted and
// half engaged at control ticks and at note-on samples (lift_now), every damper lifted for a while
// (no engaged dashpot in a run); hammer-port efforts off the tick grid; audited steps between
// unaudited ones. Strings in their own arenas, in a layout with the runs off, and in a layout with
// the runs on; float and double; and under flush-to-zero, where the paths agree up to the sign of
// zero (string_layout.hpp).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/denormal.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kRows = 8;

enum class Storage { arena, layout_per_bank, layout_runs };
enum class Kind { damped, damper_only, undamped };  // ports: hammer + damper, damper, hammer

struct Spec {
  pm::StringPhysics sp;
  pm::DamperKeySpec dk;
  double c_full = 0.0;
  Kind kind = Kind::undamped;
  int damper = -1;
  int row = 0;
};

/// The scene's strings in cluster order: runs of damped strings, undamped strings, damped strings
/// again and damper-only strings (four runs in a layout).
std::vector<Spec> scene_specs() {
  std::vector<Spec> damped, undamped, only;
  for (int note = 21; note <= 108; note += 3) {
    const pm::StringKeySpec ks = pm::default_piano_key(note, kFs);
    const pm::DamperKeySpec dk = pm::default_piano_damper(note);
    for (int u = 0; u < ks.unison; ++u)
      for (int pol = 0; pol < 2; ++pol) {
        Spec s;
        s.sp = ks.strings[u];
        s.sp.max_modes = 24;
        s.dk = dk;
        s.row = (note - 21) * kRows / 88;
        if (dk.has_damper) {
          s.c_full = pm::damper_c_for_t60(s.sp, dk.position, dk.width_m, dk.t60_s);
          s.damper = note - 21;
          s.kind = (note / 3 + u) % 4 == 0 ? Kind::damper_only : Kind::damped;
          (s.kind == Kind::damper_only ? only : damped).push_back(s);
        } else {
          undamped.push_back(s);
        }
      }
  }
  std::vector<Spec> out;
  const std::size_t half = damped.size() / 2;
  out.insert(out.end(), damped.begin(), damped.begin() + static_cast<std::ptrdiff_t>(half));
  out.insert(out.end(), undamped.begin(), undamped.end());
  out.insert(out.end(), damped.begin() + static_cast<std::ptrdiff_t>(half), damped.end());
  out.insert(out.end(), only.begin(), only.end());
  return out;
}

template <class T>
struct Scene {
  std::vector<Spec> specs = scene_specs();
  std::unique_ptr<pmtest::OwnedBank<T>> board;
  std::unique_ptr<pm::HeapArena> larena;
  pm::StringLayout<T> layout;
  std::vector<std::unique_ptr<pm::CBString<T>>> lstr;
  std::vector<std::unique_ptr<pmtest::OwnedString<T>>> ostr;
  std::unique_ptr<pmtest::OwnedCluster<T>> oc;
  std::unique_ptr<pm::HeapArena> darena;
  pm::DamperDriver<T> drv;
  int engaged_to_lifted = 0, lifted_to_engaged = 0;
  std::vector<double> last_c;

  explicit Scene(Storage storage) {
    const int S = static_cast<int>(specs.size());
    board = std::make_unique<pmtest::OwnedBank<T>>(40, kRows, kFs);
    for (int n = 0; n < 40; ++n) {
      pm::ModeCoeffs c;
      REQUIRE(pm::design_resonant_mode(70.0 + 23.0 * n, 6.0 + 0.2 * n, 0.4, kFs, c) == pm::Status::ok);
      board->bank.set_mode(n, c);
      for (int r = 0; r < kRows; ++r) board->bank.set_weight(r, n, std::sin((n + 1) * 0.41 * (r + 1)));
    }
    board->bank.prepare();
    if (storage != Storage::arena) {
      typename pm::StringLayout<T>::Capacity lc{S, 0, 3};
      for (const Spec& s : specs) lc.modes += pm::string_mode_count(s.sp, kFs);
      larena = std::make_unique<pm::HeapArena>(pm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*larena, lc) == pm::Status::ok);
    }
    oc = std::make_unique<pmtest::OwnedCluster<T>>(
        typename pm::Cluster<T>::Capacity{.banks = 1, .strings = S, .host_ports = kRows}, kFs);
    pm::Cluster<T>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    darena = std::make_unique<pm::HeapArena>(pm::DamperDriver<T>::required_bytes(S, 88));
    REQUIRE(drv.init(*darena, c, S, 88) == pm::Status::ok);
    for (int i = 0; i < S; ++i) {
      const Spec& s = specs[static_cast<std::size_t>(i)];
      const int modes = pm::string_mode_count(s.sp, kFs);
      const int interior = s.kind == Kind::damped ? 2 : 1;
      if (storage == Storage::arena) {
        ostr.push_back(std::make_unique<pmtest::OwnedString<T>>(modes, interior, kFs));
      } else {
        lstr.push_back(std::make_unique<pm::CBString<T>>());
        REQUIRE(lstr.back()->init(layout, modes, interior, kFs) == pm::Status::ok);
      }
      pm::CBString<T>& st = str(i);
      const double pos[2] = {s.kind == Kind::damper_only ? s.dk.position : 0.125, s.dk.position};
      REQUIRE(pm::configure_cb_string(st, s.sp,
                                      std::span<const double>(pos, static_cast<std::size_t>(interior))) ==
              pm::Status::ok);
      if (s.kind != Kind::undamped) {
        REQUIRE(pm::configure_damper(st, s.sp, interior - 1, s.dk, s.c_full) == pm::Status::ok);
        REQUIRE(drv.add_string(s.damper, i, &st, s.c_full) == pm::Status::ok);
      }
      REQUIRE(c.add_string(&st, 0, s.row, (i % 3 == 0) ? 0.6 : 1.0) == i);
    }
    drv.attach();
    c.set_string_runs(storage == Storage::layout_runs);
    REQUIRE(c.prepare() == pm::Status::ok);
    REQUIRE(c.string_runs() == (storage == Storage::layout_runs ? 4 : 0));
    // Every string ringing.
    for (int i = 0; i < S; ++i)
      for (int n = 0; n < str(i).bank().modes(); ++n)
        str(i).bank().set_state(n, 1e-6 * std::sin(0.7 * n + i), 1e-2 * std::cos(1.3 * n + 0.5 * i));
    c.sync_boundaries();
    for (int i = 0; i < S; ++i) last_c.push_back(str(i).dashpot());
  }
  pm::Cluster<T>& cl() { return oc->cluster; }
  pm::CBString<T>& str(int i) {
    return lstr.empty() ? ostr[static_cast<std::size_t>(i)]->str : *lstr[static_cast<std::size_t>(i)];
  }

  /// Sample k of the performance: frames at the control ticks (engagements 0, 0.37 or 1 per
  /// damper, every damper lifted from sample 1600 to 2400), lifts at note-on samples, hammer
  /// efforts off the tick grid; then the step (audited every seventh).
  void step(int k) {
    pm::Cluster<T>& c = cl();
    if (k % pm::kControlPeriod == 0) {
      const int phase = k / 160;
      for (int d = 0; d < 88; ++d) {
        const int r = (d * 5 + phase) % 3;
        const double e = (k >= 1600 && k < 2400) ? 0.0 : (r == 0 ? 0.0 : (r == 1 ? 0.37 : 1.0));
        (void)drv.set_engagement(d, e);
      }
    }
    if (k % 173 == 61) REQUIRE(drv.lift_now((k / 173 * 7) % 69) == pm::Status::ok);
    for (int i = 0; i < static_cast<int>(specs.size()); i += 5) {
      if (specs[static_cast<std::size_t>(i)].kind == Kind::damper_only) continue;  // port 0 is the damper
      const int t = (k + 29 * i) % 300;
      if (t < 25) c.external_string_effort(i, 0, 0.8 * std::sin(0.13 * t) * (1 + i % 4));
    }
    if (k % 7 == 3)
      c.template step<true>();
    else
      c.template step<false>();
    for (int i = 0; i < static_cast<int>(specs.size()); ++i) {
      const double now = str(i).dashpot();
      const double was = last_c[static_cast<std::size_t>(i)];
      if (was > 0.0 && now == 0.0) ++engaged_to_lifted;
      if (was == 0.0 && now > 0.0) ++lifted_to_engaged;
      last_c[static_cast<std::size_t>(i)] = now;
    }
  }

  /// Every mode's state, every port's end flow and every boundary, then the audit's sums.
  std::vector<double> snapshot() {
    std::vector<double> v;
    for (int i = 0; i < static_cast<int>(specs.size()); ++i) {
      const pm::ModalBank<T>& b = str(i).bank();
      for (int n = 0; n < b.modes(); ++n) {
        v.push_back(static_cast<double>(b.position(n)));
        v.push_back(static_cast<double>(b.velocity(n)));
      }
      for (int a = 0; a < b.ports(); ++a) v.push_back(b.flow_end(a));
      v.push_back(str(i).u_b());
      v.push_back(str(i).v_b());
      v.push_back(str(i).R0());
    }
    for (int n = 0; n < board->bank.modes(); ++n) v.push_back(static_cast<double>(board->bank.velocity(n)));
    const pm::ClusterAudit& au = cl().last_audit();
    v.push_back(au.dissipated);
    v.push_back(au.damper_dissipated);
    v.push_back(au.ext_work);
    return v;
  }
};

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

/// The first index where two snapshots differ (bitwise, or up to the sign of zero), or -1.
long first_difference(const std::vector<double>& a, const std::vector<double>& b, bool zero_sign) {
  if (a.size() != b.size()) return 0;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same_bits(a[i], b[i]) && !(zero_sign && a[i] == 0.0 && b[i] == 0.0)) return static_cast<long>(i);
  return -1;
}

template <class T>
void compare_paths(bool ftz) {
  std::unique_ptr<pm::DenormalGuard> guard;
  if (ftz) guard = std::make_unique<pm::DenormalGuard>();
  Scene<T> arena(Storage::arena), per_bank(Storage::layout_per_bank), runs(Storage::layout_runs);
  int diff_step = -1, diff_ref = -1;
  long diff_index = -1;
  constexpr int kSteps = 3200;
  for (int k = 0; k < kSteps; ++k) {
    arena.step(k);
    per_bank.step(k);
    runs.step(k);
    if (diff_step >= 0) continue;
    const std::vector<double> ref = arena.snapshot();
    const long d1 = first_difference(ref, per_bank.snapshot(), ftz);
    const long d2 = first_difference(ref, runs.snapshot(), ftz);
    if (d1 >= 0 || d2 >= 0) {
      diff_step = k;
      diff_ref = d1 >= 0 ? 1 : 2;
      diff_index = d1 >= 0 ? d1 : d2;
    }
  }
  std::printf(
      "[dampers layout] %s%s: %d steps, %zu strings; class changes %d engaged->lifted, %d lifted->engaged; "
      "first difference at step %d (variant %d, index %ld)\n",
      sizeof(T) == 4 ? "float" : "double", ftz ? ", flush-to-zero" : "", kSteps, runs.specs.size(),
      runs.engaged_to_lifted, runs.lifted_to_engaged, diff_step, diff_ref, diff_index);
  CHECK(runs.engaged_to_lifted > 100);
  CHECK(runs.lifted_to_engaged > 100);
  CHECK(diff_step == -1);
}

}  // namespace

TEST_CASE("damped strings in layout runs match the per-bank path bit for bit", "[dampers][layout]") {
  compare_paths<float>(false);
  compare_paths<double>(false);
}

TEST_CASE("under flush-to-zero damped layout runs match the per-bank path up to the sign of zero",
          "[dampers][layout][ftz]") {
  compare_paths<float>(true);
  compare_paths<double>(true);
}

TEST_CASE("a layout string's dashpot record lives in the layout and an init resets it", "[dampers][layout]") {
  pm::StringPhysics sp = pm::default_piano_key(48, kFs).strings[0];
  sp.max_modes = 16;
  const pm::DamperKeySpec dk = pm::default_piano_damper(48);
  const int modes = pm::string_mode_count(sp, kFs);
  const pm::StringLayout<double>::Capacity lc{3, 3 * modes, 3};
  pm::HeapArena arena(pm::StringLayout<double>::required_bytes(lc));
  pm::StringLayout<double> layout;
  REQUIRE(layout.init(arena, lc) == pm::Status::ok);
  pm::CBString<double> a, b;
  REQUIRE(a.init(layout, modes, 2, kFs) == pm::Status::ok);
  REQUIRE(b.init(layout, modes, 2, kFs) == pm::Status::ok);
  CHECK(a.dashpot_port() == -1);  // carved records start without a dashpot (the arena zeroes them)
  CHECK(&b.dashpot_state() == &a.dashpot_state() + 1);  // neighbouring records
  const double pos[2] = {0.125, dk.position};
  REQUIRE(pm::configure_cb_string(b, sp, pos) == pm::Status::ok);
  REQUIRE(pm::configure_damper(b, sp, 1, dk, 1.25) == pm::Status::ok);
  CHECK(b.dashpot_engaged());
  CHECK(b.dashpot() == 1.25);
  // An init elsewhere moves the record back into the string and leaves the layout's record as it
  // was; an init in the layout again starts a fresh record.
  pm::HeapArena own(pm::CBString<double>::required_bytes(modes, 2));
  REQUIRE(b.init(own, modes, 2, kFs) == pm::Status::ok);
  CHECK(b.dashpot_port() == -1);
  CHECK(&b.dashpot_state() != &a.dashpot_state() + 1);
  pm::CBString<double> c;
  REQUIRE(c.init(layout, modes, 2, kFs) == pm::Status::ok);
  CHECK(c.dashpot_port() == -1);
  CHECK(&c.dashpot_state() == &a.dashpot_state() + 2);
}
