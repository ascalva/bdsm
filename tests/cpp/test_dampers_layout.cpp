// Damped strings in StringLayout runs (the cost follow-up of ADR-0002 step A3): the fused one-pass
// kernel of three-port strings (hammer, damper, beta) and the dashpot terms that the layout computes
// from its contiguous records, against the per-bank path (two passes, the dashpot terms of the
// string objects), bit for bit. The scene: piano strings (every third key, its unisons and both
// polarizations, up to 24 modes) on a board, damped strings with hammer and damper ports,
// damper-only strings and undamped strings in runs of their port counts; dampers engaged, lifted and
// half engaged at control ticks and at note-on samples (lift_now), every damper lifted for a while
// (no engaged dashpot in a run); hammer-port efforts off the tick grid; audited steps between
// unaudited ones. Strings in their own arenas, in a layout with the runs off, and in a layout with
// the runs on; float and double; a layout of port capacity 4 as well (its port rows' stride is not
// the three-port strings' P, by which the dashpot's Y0 row is read); and under flush-to-zero, where
// the paths agree up to the sign of zero (string_layout.hpp).
//
// Flush-to-zero needs subnormals to flush. At the scene's own scale (states of 1e-6 m and 1e-2 m/s,
// efforts of about 1 N, the table's dampers) none arises in its 3200 steps, in float or double: the
// arena strings under flush-to-zero equal the same strings with IEEE subnormals bit for bit, so the
// flush-to-zero case compared nothing that flush-to-zero changes. It cannot at that scale: from
// those states to float's subnormal range is about 640 dB, more than a second of decay at the
// table's strongest damper (60 dB in 0.1 s), against the 67 ms the scene runs. The flush-to-zero
// cases therefore also run the scene scaled down (every string state and effort times 1e-30 or
// 1e-39 in float, 1e-300 or 1e-309 in double; the dashpots and the coupling are linear, so it is the
// same scene; its first 600 steps), where flush-to-zero must change the result (the arena strings
// differ from an IEEE twin) and the three storages must still agree up to the sign of a zero, which
// they then use (the subnormal starting states flush to zeros of either sign). Without
// flush-to-zero the scaled scenes, subnormals and all, agree bit for bit.
//
// Last, free_run's asleep branch with a dashpot, which no Cluster reaches (sleep string by string,
// ADR-0002 3.3 to 3.9, is not built): an asleep segment's dashpot terms against a sleeping string's
// hybrid_free.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kRows = 8;

enum class Storage { arena, layout_per_bank, layout_runs };
enum class Kind { damped, damper_only, undamped };  // ports: hammer + damper, damper, hammer

struct Spec {
  bdsm::StringPhysics sp;
  bdsm::DamperKeySpec dk;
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
    const bdsm::StringKeySpec ks = bdsm::default_piano_key(note, kFs);
    const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(note);
    for (int u = 0; u < ks.unison; ++u)
      for (int pol = 0; pol < 2; ++pol) {
        Spec s;
        s.sp = ks.strings[u];
        s.sp.max_modes = 24;
        s.dk = dk;
        s.row = (note - 21) * kRows / 88;
        if (dk.has_damper) {
          s.c_full = bdsm::damper_c_for_t60(s.sp, dk.position, dk.width_m, dk.t60_s);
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
  std::unique_ptr<bdsmtest::OwnedBank<T>> board;
  std::unique_ptr<bdsm::HeapArena> larena;
  bdsm::StringLayout<T> layout;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> lstr;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<T>>> ostr;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  std::unique_ptr<bdsm::HeapArena> darena;
  bdsm::DamperDriver<T> drv;
  int engaged_to_lifted = 0, lifted_to_engaged = 0;
  std::vector<double> last_c;
  double scale = 1.0;  // of every string's initial state and of the hammer efforts

  explicit Scene(Storage storage, double scale_ = 1.0, int layout_ports = 3) : scale(scale_) {
    const int S = static_cast<int>(specs.size());
    board = std::make_unique<bdsmtest::OwnedBank<T>>(40, kRows, kFs);
    for (int n = 0; n < 40; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(70.0 + 23.0 * n, 6.0 + 0.2 * n, 0.4, kFs, c) == bdsm::Status::ok);
      board->bank.set_mode(n, c);
      for (int r = 0; r < kRows; ++r) board->bank.set_weight(r, n, std::sin((n + 1) * 0.41 * (r + 1)));
    }
    board->bank.prepare();
    if (storage != Storage::arena) {
      typename bdsm::StringLayout<T>::Capacity lc{S, 0, layout_ports};
      for (const Spec& s : specs) lc.modes += bdsm::string_mode_count(s.sp, kFs);
      larena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*larena, lc) == bdsm::Status::ok);
    }
    oc = std::make_unique<bdsmtest::OwnedCluster<T>>(
        typename bdsm::Cluster<T>::Capacity{.banks = 1, .strings = S, .host_ports = kRows}, kFs);
    bdsm::Cluster<T>& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    darena = std::make_unique<bdsm::HeapArena>(bdsm::DamperDriver<T>::required_bytes(S, 88));
    REQUIRE(drv.init(*darena, c, S, 88) == bdsm::Status::ok);
    for (int i = 0; i < S; ++i) {
      const Spec& s = specs[static_cast<std::size_t>(i)];
      const int modes = bdsm::string_mode_count(s.sp, kFs);
      const int interior = s.kind == Kind::damped ? 2 : 1;
      if (storage == Storage::arena) {
        ostr.push_back(std::make_unique<bdsmtest::OwnedString<T>>(modes, interior, kFs));
      } else {
        lstr.push_back(std::make_unique<bdsm::CBString<T>>());
        REQUIRE(lstr.back()->init(layout, modes, interior, kFs) == bdsm::Status::ok);
      }
      bdsm::CBString<T>& st = str(i);
      const double pos[2] = {s.kind == Kind::damper_only ? s.dk.position : 0.125, s.dk.position};
      REQUIRE(bdsm::configure_cb_string(st, s.sp,
                                        std::span<const double>(pos, static_cast<std::size_t>(interior))) ==
              bdsm::Status::ok);
      if (s.kind != Kind::undamped) {
        REQUIRE(bdsm::configure_damper(st, s.sp, interior - 1, s.dk, s.c_full) == bdsm::Status::ok);
        REQUIRE(drv.add_string(s.damper, i, &st, s.c_full) == bdsm::Status::ok);
      }
      REQUIRE(c.add_string(&st, 0, s.row, (i % 3 == 0) ? 0.6 : 1.0) == i);
    }
    drv.attach();
    c.set_string_runs(storage == Storage::layout_runs);
    REQUIRE(c.prepare() == bdsm::Status::ok);
    REQUIRE(c.string_runs() == (storage == Storage::layout_runs ? 4 : 0));
    // Every string ringing.
    for (int i = 0; i < S; ++i)
      for (int n = 0; n < str(i).bank().modes(); ++n)
        str(i).bank().set_state(n, scale * 1e-6 * std::sin(0.7 * n + i),
                                scale * 1e-2 * std::cos(1.3 * n + 0.5 * i));
    c.sync_boundaries();
    for (int i = 0; i < S; ++i) last_c.push_back(str(i).dashpot());
  }
  bdsm::Cluster<T>& cl() { return oc->cluster; }
  bdsm::CBString<T>& str(int i) {
    return lstr.empty() ? ostr[static_cast<std::size_t>(i)]->str : *lstr[static_cast<std::size_t>(i)];
  }

  /// Sample k of the performance: frames at the control ticks (engagements 0, 0.37 or 1 per
  /// damper, every damper lifted from sample 1600 to 2400), lifts at note-on samples, hammer
  /// efforts off the tick grid; then the step (audited every seventh).
  void step(int k) {
    bdsm::Cluster<T>& c = cl();
    if (k % bdsm::kControlPeriod == 0) {
      const int phase = k / 160;
      for (int d = 0; d < 88; ++d) {
        const int r = (d * 5 + phase) % 3;
        const double e = (k >= 1600 && k < 2400) ? 0.0 : (r == 0 ? 0.0 : (r == 1 ? 0.37 : 1.0));
        (void)drv.set_engagement(d, e);
      }
    }
    if (k % 173 == 61) REQUIRE(drv.lift_now((k / 173 * 7) % 69) == bdsm::Status::ok);
    for (int i = 0; i < static_cast<int>(specs.size()); i += 5) {
      if (specs[static_cast<std::size_t>(i)].kind == Kind::damper_only) continue;  // port 0 is the damper
      const int t = (k + 29 * i) % 300;
      if (t < 25) c.external_string_effort(i, 0, scale * 0.8 * std::sin(0.13 * t) * (1 + i % 4));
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

  /// Every mode's state, every port's end flow and every boundary, the free hybrid terms (R0 and
  /// each interior port's ftilde, which a dashpot's free terms correct: without a solver port on
  /// the hammer port the step itself never reads that correction), then the audit's sums.
  std::vector<double> snapshot() {
    std::vector<double> v;
    for (int i = 0; i < static_cast<int>(specs.size()); ++i) {
      const bdsm::ModalBank<T>& b = str(i).bank();
      for (int n = 0; n < b.modes(); ++n) {
        v.push_back(static_cast<double>(b.position(n)));
        v.push_back(static_cast<double>(b.velocity(n)));
      }
      for (int a = 0; a < b.ports(); ++a) v.push_back(b.flow_end(a));
      v.push_back(str(i).u_b());
      v.push_back(str(i).v_b());
      v.push_back(str(i).R0());
      for (int p = 0; p < str(i).interior_ports(); ++p) v.push_back(str(i).ftilde(p));
    }
    for (int n = 0; n < board->bank.modes(); ++n) v.push_back(static_cast<double>(board->bank.velocity(n)));
    const bdsm::ClusterAudit& au = cl().last_audit();
    v.push_back(au.dissipated);
    v.push_back(au.damper_dissipated);
    v.push_back(au.ext_work);
    return v;
  }

  /// Subnormal values among the strings' mode states (in T) and port flows, boundaries and R0
  /// (double), now.
  [[nodiscard]] int subnormals() {
    int n_sub = 0;
    auto count_t = [&n_sub](T x) { n_sub += std::fpclassify(x) == FP_SUBNORMAL ? 1 : 0; };
    auto count_d = [&n_sub](double x) { n_sub += std::fpclassify(x) == FP_SUBNORMAL ? 1 : 0; };
    for (int i = 0; i < static_cast<int>(specs.size()); ++i) {
      const bdsm::ModalBank<T>& b = str(i).bank();
      for (int n = 0; n < b.modes(); ++n) {
        count_t(b.position(n));
        count_t(b.velocity(n));
      }
      for (int a = 0; a < b.ports(); ++a) count_d(b.flow_end(a));
      count_d(str(i).u_b());
      count_d(str(i).v_b());
      count_d(str(i).R0());
    }
    return n_sub;
  }
};

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

/// The first index where two snapshots differ, or -1: in any bit, or with zero_sign beyond the
/// sign of a zero (+0.0 and -0.0 agree; nothing else that differs in a bit does, not a zero and
/// a subnormal, not two NaNs).
long first_difference(const std::vector<double>& a, const std::vector<double>& b, bool zero_sign) {
  if (a.size() != b.size()) return 0;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same_bits(a[i], b[i]) && !(zero_sign && a[i] == 0.0 && b[i] == 0.0)) return static_cast<long>(i);
  return -1;
}

/// What compare_paths saw. Steps count from 0; -1: never.
struct Comparison {
  bool skipped = false;  // flush-to-zero asked for and not settable on this target
  // The first step at which a layout path differs from the arena strings beyond the sign of a
  // zero, with the path (1 runs off, 2 runs on) and the snapshot index.
  int value_step = -1;
  int value_variant = -1;
  long value_index = -1;
  int exact_step = -1;      // the first step at which one differs in any bit
  int sign_only_steps = 0;  // steps at which one differs only in the sign of a zero
  // Flush-to-zero only: the first step at which the arena strings differ from their IEEE twin.
  int flushed_step = -1;
  int subnormal_steps = 0;  // steps whose IEEE state (the twin, or the arena strings) holds a subnormal
  int engaged_to_lifted = 0, lifted_to_engaged = 0;
};

/// The scene at `scale` in arenas, in a layout with the runs off and in a layout of port capacity
/// layout_ports with the runs on, stepped alike for `steps` steps (3200: the whole script, every
/// damper lifted from step 1600 to 2400), with flush-to-zero on (ftz) or off. With it on, an arena
/// twin steps beside them with IEEE subnormals (the guard is set around the other three's steps
/// only), to see what flush-to-zero changed.
template <class T>
Comparison compare_paths(bool ftz, double scale, int layout_ports = 3, int steps = 3200) {
  Scene<T> arena(Storage::arena, scale), per_bank(Storage::layout_per_bank, scale, layout_ports),
      runs(Storage::layout_runs, scale, layout_ports);
  std::unique_ptr<Scene<T>> ieee;
  if (ftz) ieee = std::make_unique<Scene<T>>(Storage::arena, scale);
  Comparison r;
  for (int k = 0; k < steps; ++k) {
    if (ieee) ieee->step(k);
    {
      std::unique_ptr<bdsm::DenormalGuard> guard;
      if (ftz) {
        guard = std::make_unique<bdsm::DenormalGuard>();
        if (!bdsm::DenormalGuard::active()) {
          WARN("flush-to-zero cannot be set on this target: scenario skipped");
          r.skipped = true;
          return r;
        }
      }
      arena.step(k);
      per_bank.step(k);
      runs.step(k);
    }
    const std::vector<double> ref = arena.snapshot();
    if (ieee) {
      if (r.flushed_step < 0 && first_difference(ref, ieee->snapshot(), false) >= 0) r.flushed_step = k;
      r.subnormal_steps += ieee->subnormals() > 0 ? 1 : 0;
    } else {
      r.subnormal_steps += arena.subnormals() > 0 ? 1 : 0;
    }
    bool sign_only = false;
    for (int variant = 1; variant <= 2; ++variant) {
      const std::vector<double> x = (variant == 1 ? per_bank : runs).snapshot();
      const long bits = first_difference(ref, x, false);
      const long values = first_difference(ref, x, true);
      if (bits >= 0 && r.exact_step < 0) r.exact_step = k;
      if (values >= 0 && r.value_step < 0) {
        r.value_step = k;
        r.value_variant = variant;
        r.value_index = values;
      }
      sign_only = sign_only || (bits >= 0 && values < 0);
    }
    r.sign_only_steps += sign_only ? 1 : 0;
  }
  r.engaged_to_lifted = runs.engaged_to_lifted;
  r.lifted_to_engaged = runs.lifted_to_engaged;
  std::printf(
      "[dampers layout] %s, scale %g, layout ports %d%s: %zu strings; class changes %d engaged->lifted, %d "
      "lifted->engaged; %d steps with a subnormal (IEEE); first bitwise difference at step %d, beyond the "
      "sign of zero at step %d (variant %d, index %ld); %d steps differing only in a zero's sign%s\n",
      sizeof(T) == 4 ? "float" : "double", scale, layout_ports, ftz ? ", flush-to-zero" : "",
      runs.specs.size(), r.engaged_to_lifted, r.lifted_to_engaged, r.subnormal_steps, r.exact_step,
      r.value_step, r.value_variant, r.value_index, r.sign_only_steps,
      ftz ? (r.flushed_step >= 0 ? "; flush-to-zero changed the arena strings from that step on"
                                 : "; flush-to-zero changed nothing")
          : "");
  if (ftz && r.flushed_step >= 0)
    std::printf("[dampers layout]   (first flushed at step %d)\n", r.flushed_step);
  CHECK(r.engaged_to_lifted > steps / 32);  // about 0.18 per step each way
  CHECK(r.lifted_to_engaged > steps / 32);
  return r;
}

}  // namespace

TEST_CASE("damped strings in layout runs match the per-bank path bit for bit", "[dampers][layout]") {
  for (const int ports : {3, 4}) {
    CHECK(compare_paths<float>(false, 1.0, ports).exact_step == -1);
    CHECK(compare_paths<double>(false, 1.0, ports).exact_step == -1);
  }
}

// The scaled scenes run 600 steps: subnormal arithmetic is slow on some x86 CPUs, and 600 steps
// hold some 110 engagement changes each way, at ticks and at note-on samples.
constexpr int kScaledSteps = 600;

TEST_CASE("with IEEE subnormals scaled-down damped layout runs still match the per-bank path bit for bit",
          "[dampers][layout][subnormal]") {
  // The flush-to-zero scenes below without the guard: subnormals arise and stay, and the paths
  // agree in every bit (string_layout.hpp: the claim holds with IEEE subnormals).
  for (const double scale : {1e-30, 1e-39}) {
    const Comparison r = compare_paths<float>(false, scale, 3, kScaledSteps);
    CHECK(r.subnormal_steps > 0);
    CHECK(r.exact_step == -1);
  }
  for (const double scale : {1e-300, 1e-309}) {
    const Comparison r = compare_paths<double>(false, scale, 3, kScaledSteps);
    CHECK(r.subnormal_steps > 0);
    CHECK(r.exact_step == -1);
  }
}

TEST_CASE("under flush-to-zero damped layout runs match the per-bank path up to the sign of zero",
          "[dampers][layout][ftz]") {
  // At the scene's own scale nothing is flushed (see the header); scaled down, flush-to-zero must
  // change the result (flushed_step) while the three storages agree up to the sign of a zero.
  int sign_only = 0;
  for (const double scale : {1.0, 1e-30, 1e-39}) {
    const Comparison r = compare_paths<float>(true, scale, 3, scale < 1.0 ? kScaledSteps : 3200);
    if (r.skipped) continue;
    CHECK(r.value_step == -1);
    if (scale < 1.0) CHECK(r.flushed_step >= 0);
    sign_only += r.sign_only_steps;
  }
  for (const double scale : {1.0, 1e-300, 1e-309}) {
    const Comparison r = compare_paths<double>(true, scale, 3, scale < 1.0 ? kScaledSteps : 3200);
    if (r.skipped) continue;
    CHECK(r.value_step == -1);
    if (scale < 1.0) CHECK(r.flushed_step >= 0);
    sign_only += r.sign_only_steps;
  }
  std::printf(
      "[dampers layout] flush-to-zero: %d steps on which a layout path differed only in a zero's sign\n",
      sign_only);
}

TEST_CASE("the comparison's sign-of-zero allowance accepts +0.0 against -0.0 and nothing else",
          "[dampers][layout][ftz]") {
  const double sub = std::numeric_limits<double>::denorm_min();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<double> zero{0.0, 1.0}, neg_zero{-0.0, 1.0};
  CHECK(first_difference(zero, neg_zero, true) == -1);
  CHECK(first_difference(zero, neg_zero, false) == 0);
  CHECK(first_difference(zero, std::vector<double>{sub, 1.0}, true) == 0);
  CHECK(first_difference(neg_zero, std::vector<double>{-sub, 1.0}, true) == 0);
  CHECK(first_difference(std::vector<double>{nan}, std::vector<double>{-nan}, true) == 0);
  CHECK(first_difference(std::vector<double>{1.0, 0.0}, std::vector<double>{1.0, -0.0}, true) == -1);
  CHECK(first_difference(std::vector<double>{1.0, 0.0}, std::vector<double>{std::nextafter(1.0, 2.0), 0.0},
                         true) == 0);
}

TEST_CASE("a layout string's dashpot record lives in the layout and an init resets it", "[dampers][layout]") {
  bdsm::StringPhysics sp = bdsm::default_piano_key(48, kFs).strings[0];
  sp.max_modes = 16;
  const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(48);
  const int modes = bdsm::string_mode_count(sp, kFs);
  const bdsm::StringLayout<double>::Capacity lc{3, 3 * modes, 3};
  bdsm::HeapArena arena(bdsm::StringLayout<double>::required_bytes(lc));
  bdsm::StringLayout<double> layout;
  REQUIRE(layout.init(arena, lc) == bdsm::Status::ok);
  bdsm::CBString<double> a, b;
  REQUIRE(a.init(layout, modes, 2, kFs) == bdsm::Status::ok);
  REQUIRE(b.init(layout, modes, 2, kFs) == bdsm::Status::ok);
  CHECK(a.dashpot_port() == -1);  // carved records start without a dashpot (Arena::alloc: CBDashpot{})
  CHECK(&b.dashpot_state() == &a.dashpot_state() + 1);  // neighbouring records
  const double pos[2] = {0.125, dk.position};
  REQUIRE(bdsm::configure_cb_string(b, sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_damper(b, sp, 1, dk, 1.25) == bdsm::Status::ok);
  CHECK(b.dashpot_engaged());
  CHECK(b.dashpot() == 1.25);
  // An init elsewhere moves the record back into the string and leaves the layout's record as it
  // was; an init in the layout again starts a fresh record.
  bdsm::HeapArena own(bdsm::CBString<double>::required_bytes(modes, 2));
  REQUIRE(b.init(own, modes, 2, kFs) == bdsm::Status::ok);
  CHECK(b.dashpot_port() == -1);
  CHECK(&b.dashpot_state() != &a.dashpot_state() + 1);
  bdsm::CBString<double> c;
  REQUIRE(c.init(layout, modes, 2, kFs) == bdsm::Status::ok);
  CHECK(c.dashpot_port() == -1);
  CHECK(&c.dashpot_state() == &a.dashpot_state() + 2);
}

TEST_CASE("an asleep segment adds its dashpot's free terms as a sleeping string's hybrid_free does",
          "[dampers][layout][sleep]") {
  // Ready for sleep string by string (ADR-0002 3.3 to 3.9), which no Cluster runs (it passes no asleep
  // mask to free_run). A sleeping string still has its hybrid terms, and with a moving boundary its
  // dashpot's terms are not zero: f0 = psi_d v_b, s = f0 + ftilde_d. free_run's asleep branch must
  // add them as its awake branch does (review round 4: a mutant without them passed the suite,
  // the branch being unreachable). Four damped strings (hammer and damper ports, dashpots 0 and 2
  // engaged) in a layout, and their twins in arenas; strings 1 and 2 asleep; every boundary moving.
  // One free pass of the run with the asleep mask equals, bit for bit, each twin's free_pass and
  // hybrid_free; the asleep segments stay asleep (no effort wakes them).
  constexpr int kS = 4;
  const int notes[kS] = {36, 43, 50, 57};
  bdsm::StringLayout<double>::Capacity lc{kS, 0, 3};
  std::vector<bdsm::StringPhysics> sp;
  for (const int note : notes) {
    sp.push_back(bdsm::default_piano_key(note, kFs).strings[0]);
    sp.back().max_modes = 19;
    lc.modes += bdsm::string_mode_count(sp.back(), kFs);
  }
  bdsm::HeapArena arena(bdsm::StringLayout<double>::required_bytes(lc));
  bdsm::StringLayout<double> layout;
  REQUIRE(layout.init(arena, lc) == bdsm::Status::ok);
  bdsm::CBString<double> lay[kS];
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> own;
  std::uint8_t asleep[kS] = {0, 1, 1, 0};
  for (int s = 0; s < kS; ++s) {
    const auto su = static_cast<std::size_t>(s);
    const int modes = bdsm::string_mode_count(sp[su], kFs);
    const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(notes[s]);
    const double c = s % 2 == 0 ? bdsm::damper_c_for_t60(sp[su], dk.position, dk.width_m, dk.t60_s) : 0.0;
    own.push_back(std::make_unique<bdsmtest::OwnedString<double>>(modes, 2, kFs));
    REQUIRE(lay[s].init(layout, modes, 2, kFs) == bdsm::Status::ok);
    for (bdsm::CBString<double>* str : {&lay[s], &own.back()->str}) {
      const double pos[2] = {0.125, dk.position};
      REQUIRE(bdsm::configure_cb_string(*str, sp[su], pos) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_damper(*str, sp[su], 1, dk, c) == bdsm::Status::ok);
      for (int n = 0; n < modes; ++n)
        str->bank().set_state(n, 1e-6 * std::sin(0.8 * n + s), 1e-2 * std::cos(n));
      if (asleep[s] != 0) {  // to sleep the way a bank does: zero state, then the mask
        REQUIRE(str->bank().set_sleep(1e9, 0.0) == bdsm::Status::ok);
        for (int k = 0; k < bdsm::kControlPeriod; ++k) {
          str->bank().free_pass(nullptr);
          str->bank().apply(nullptr);
        }
        (void)str->bank().control_tick();
        REQUIRE(str->bank().asleep());
      }
      str->set_boundary_state(2e-7 * (s + 1), 3e-3 * (s % 2 == 0 ? 1.0 : -1.0));
    }
  }
  REQUIRE(lay[0].dashpot_engaged());
  REQUIRE(lay[2].dashpot_engaged());
  const auto dash_of = [&lay](int i) noexcept BDSM_NONBLOCKING {
    return lay[i].dashpot_engaged() ? lay[i].dashpot_port() : -1;
  };
  layout.free_run<3, false, true>(0, kS, nullptr, 0, asleep, bdsm::StringLayout<double>::NoCallback{},
                                  dash_of);
  for (int s = 0; s < kS; ++s) {
    bdsm::CBString<double>& o = own[static_cast<std::size_t>(s)]->str;
    o.bank().free_pass(nullptr);
    o.hybrid_free();
    INFO("string " << s << (asleep[s] != 0 ? " (asleep)" : ""));
    CHECK(same_bits(lay[s].R0(), o.R0()));
    for (int i = 0; i < 2; ++i) CHECK(same_bits(lay[s].ftilde(i), o.ftilde(i)));
    for (int p = 0; p < 3; ++p) CHECK(same_bits(lay[s].bank().flow_free(p), o.bank().flow_free(p)));
    CHECK(same_bits(lay[s].dashpot_state().f0, o.dashpot_state().f0));
    CHECK(same_bits(lay[s].dashpot_state().s, o.dashpot_state().s));
    if (s == 2) CHECK(o.dashpot_state().s != 0.0);  // an asleep string's dashpot terms do act
  }
  CHECK(asleep[1] == 1);
  CHECK(asleep[2] == 1);
}
