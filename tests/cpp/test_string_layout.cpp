// StringLayout: the contiguous-mode layout of Craig-Bampton strings (PROGRESS.md open
// question 10). Alignment, padding and capacity limits; the run kernels against the
// per-bank path, bit for bit, on a hand-built mixed scene and on random scenes (float and
// double, audited steps included); through and after non-finite efforts; under flush-to-zero
// (equal up to the sign of zero); the segment skip that string sleep would use; and the build's
// floating-point rules that the bit-identity rests on.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "test_util.hpp"

namespace {

using Layout32 = bdsm::StringLayout<float>;

bdsm::StringPhysics string_at(double f0, int max_modes) {
  bdsm::StringPhysics s;
  s.max_modes = max_modes;
  s.tension_n = bdsm::string_tension_for_f0(s, f0);
  return s;
}

/// Bitwise equality of two doubles (+0 and -0 differ, NaNs with one payload agree).
bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

/// Where two snapshots first differ: the index, or -1 when they are bitwise equal.
long first_difference(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return 0;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same_bits(a[i], b[i])) return static_cast<long>(i);
  return -1;
}

// ------------------------------------------------------------------ scenes

/// How a scene stores its strings: each in its own arena (the per-bank path), or in
/// StringLayouts (runs), or in StringLayouts with the cluster's runs disabled (the per-bank
/// path on layout storage).
enum class Storage { arena, layout, layout_per_bank };

/// One string of a scene: interior ports, physics, host (bank index or -1), host port,
/// attachment weight, and which layout to carve it from (-1: an arena, whatever the policy).
struct StringPlan {
  int interior = 1;
  bdsm::StringPhysics physics;
  int host = 0;
  int host_port = 0;
  double weight = 1.0;
  int layout = 0;
};

/// A scene built from plans under one storage policy. Layout strings are carved in
/// carve_order (indices into plans), so a scene can put segments out of cluster order.
template <class T>
struct Scene {
  double fs = 48000.0;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<T>>> banks;
  std::vector<std::unique_ptr<bdsm::HeapArena>> arenas;
  std::vector<std::unique_ptr<bdsm::StringLayout<T>>> layouts;
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  std::unique_ptr<bdsmtest::OwnedCluster<T>> oc;
  std::vector<int> contact_ids;

  bdsm::Cluster<T>& cl() { return oc->cluster; }

  /// Carve every string (layout ones in carve_order), then configure them.
  void build_strings(const std::vector<StringPlan>& plans, const std::vector<int>& carve_order,
                     Storage storage, int n_layouts) {
    const bool use_layouts = storage != Storage::arena;
    strings.clear();
    for (std::size_t i = 0; i < plans.size(); ++i) strings.push_back(std::make_unique<bdsm::CBString<T>>());
    if (use_layouts) {
      for (int l = 0; l < n_layouts; ++l) {
        typename bdsm::StringLayout<T>::Capacity cap{0, 0, bdsm::StringLayout<T>::kMaxPorts};
        for (const StringPlan& p : plans)
          if (p.layout == l) {
            ++cap.strings;
            cap.modes += bdsm::string_mode_count(p.physics, fs);
          }
        arenas.push_back(std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(cap)));
        layouts.push_back(std::make_unique<bdsm::StringLayout<T>>());
        REQUIRE(layouts.back()->init(*arenas.back(), cap) == bdsm::Status::ok);
      }
    }
    for (const int i : carve_order) {
      const StringPlan& p = plans[static_cast<std::size_t>(i)];
      const int modes = bdsm::string_mode_count(p.physics, fs);
      bdsm::CBString<T>& s = *strings[static_cast<std::size_t>(i)];
      if (use_layouts && p.layout >= 0) {
        REQUIRE(s.init(*layouts[static_cast<std::size_t>(p.layout)], modes, p.interior, fs) ==
                bdsm::Status::ok);
      } else {
        arenas.push_back(
            std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(modes, p.interior)));
        REQUIRE(s.init(*arenas.back(), modes, p.interior, fs) == bdsm::Status::ok);
      }
    }
    for (std::size_t i = 0; i < plans.size(); ++i) {
      std::vector<double> pos;
      for (int k = 0; k < plans[i].interior; ++k)
        pos.push_back(0.05 + 0.18 * k + 0.011 * static_cast<double>(i));
      REQUIRE(bdsm::configure_cb_string(*strings[i], plans[i].physics, pos) == bdsm::Status::ok);
    }
  }

  /// Every quantity a step changes, as doubles (float widens exactly): modes, boundaries,
  /// port flows, bank states, contact states and the energy.
  [[nodiscard]] std::vector<double> snapshot() const {
    std::vector<double> x;
    for (const auto& s : strings) {
      const bdsm::ModalBank<T>& b = s->bank();
      for (int n = 0; n < b.modes(); ++n) {
        x.push_back(b.position(n));
        x.push_back(b.velocity(n));
      }
      for (int p = 0; p < b.ports(); ++p) {
        x.push_back(b.flow_now(p));
        x.push_back(b.flow_free(p));
        x.push_back(b.flow_end(p));
        x.push_back(b.external_effort(p));
      }
      for (int i = 0; i < s->interior_ports(); ++i) x.push_back(s->ftilde(i));
      x.push_back(s->u_b());
      x.push_back(s->v_b());
      x.push_back(s->v_b_start());
      x.push_back(s->R0());
      x.push_back(s->energy());
    }
    for (const auto& ob : banks) {
      for (int n = 0; n < ob->bank.modes(); ++n) {
        x.push_back(ob->bank.position(n));
        x.push_back(ob->bank.velocity(n));
      }
      for (int p = 0; p < ob->bank.ports(); ++p) x.push_back(ob->bank.flow_end(p));
    }
    const bdsm::Cluster<T>& c = oc->cluster;
    for (int k = 0; k < c.contacts(); ++k) {
      x.push_back(c.contact_state(k).force);
      x.push_back(c.contact_state(k).compression);
    }
    x.push_back(c.energy());
    return x;
  }

  [[nodiscard]] std::vector<double> audit_snapshot() const {
    const bdsm::ClusterAudit& a = oc->cluster.last_audit();
    return {
        a.dissipated, a.ext_work,        a.constraint_work, a.contact_dissipated, a.contact_actual_dissipated,
        a.gross_work, a.prediction_error};
  }
};

/// Resonant modes on every port of a bank.
template <class T>
void fill_bank(bdsm::ModalBank<T>& bank, double f1, double decay, double mass, double fs, double seed) {
  for (int n = 0; n < bank.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(f1 * (1.0 + 0.83 * n), decay * (1.0 + 0.1 * n), mass, fs, c) ==
            bdsm::Status::ok);
    bank.set_mode(n, c);
    for (int p = 0; p < bank.ports(); ++p) bank.set_weight(p, n, std::sin((n + 1) * (0.37 + seed) * (p + 1)));
  }
  bank.prepare();
}

/// The hand-built mixed scene: two hosts (a 6-port board on the generic kernels, a 2-port
/// bar), a plate and a hammer; strings with 0 to 3 interior ports from two layouts, carved
/// partly out of cluster order, plus two arena strings (one with 5 interior ports, beyond the
/// layout's kernels); a rigid and a spring-damper junction, contacts from the hammer on three
/// strings (the joint solve) and one between a plate and a string.
template <class T>
void build_mixed(Scene<T>& sc, Storage storage) {
  const double fs = sc.fs;
  sc.banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(12, 6, fs));  // 0: board, 6 ports
  sc.banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(3, 2, fs));   // 1: bar, 2 ports
  sc.banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(5, 1, fs));   // 2: plate
  sc.banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(1, 1, fs));   // 3: hammer
  fill_bank(sc.banks[0]->bank, 55.0, 15.0, 0.4, fs, 0.0);
  fill_bank(sc.banks[1]->bank, 140.0, 8.0, 0.05, fs, 0.21);
  fill_bank(sc.banks[2]->bank, 310.0, 4.0, 0.02, fs, 0.47);
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, hc) == bdsm::Status::ok);
  sc.banks[3]->bank.set_mode(0, hc);
  sc.banks[3]->bank.set_weight(0, 0, 1.0);
  sc.banks[3]->bank.prepare();

  // interior, physics (f0, max modes), host, host port, weight, layout
  const double wh = std::sqrt(0.1);
  const std::vector<StringPlan> plans = {
      {1, string_at(110.0, 48), 0, 0, 1.0, 0}, {1, string_at(110.3, 48), 0, 0, wh, 0},
      {2, string_at(262.0, 9), 0, 1, 1.0, 0},  {2, string_at(262.4, 16), 0, 2, 1.0, 0},
      {0, string_at(523.0, 7), 0, 3, 1.0, 0},  {3, string_at(196.0, 17), 0, 4, 1.0, 0},
      {3, string_at(392.0, 1), -1, 0, 1.0, 0}, {5, string_at(330.0, 12), 1, 0, 1.0, -1},
      {1, string_at(147.0, 30), 1, 1, 0.7, 1}, {1, string_at(1760.0, 48), 0, 5, 1.0, 0},
      {2, string_at(659.0, 8), 0, 2, wh, -1},  {1, string_at(87.0, 25), 0, 1, 1.0, 0},
      {2, string_at(98.0, 3), 1, 1, 1.0, 1},
  };
  // Strings 9 and 11 are carved before string 6: their segments follow 5, out of cluster order.
  const std::vector<int> carve = {0, 1, 2, 3, 4, 5, 9, 11, 6, 7, 8, 10, 12};
  sc.build_strings(plans, carve, storage, 2);

  typename bdsm::Cluster<T>::Capacity cap{
      .banks = 4, .strings = 13, .ports = 16, .junctions = 2, .contacts = 4, .terms = 24, .host_ports = 8};
  sc.oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, fs);
  bdsm::Cluster<T>& cl = sc.cl();
  if (storage == Storage::layout_per_bank) cl.set_string_runs(false);
  for (auto& b : sc.banks) REQUIRE(cl.add_bank(&b->bank) >= 0);
  for (std::size_t i = 0; i < plans.size(); ++i)
    REQUIRE(cl.add_string(sc.strings[i].get(), plans[i].host, plans[i].host_port, plans[i].weight) ==
            static_cast<int>(i));
  const int ph = cl.bank_port(3, 0);
  const bdsm::ContactLaw felt = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  for (const int s : {2, 3, 5}) {  // one hammer on three strings: the joint contact solve
    const bdsm::Term row[2] = {{ph, 1.0}, {cl.string_port(s, 0), -1.0}};
    const int c = cl.add_contact(row, felt);
    REQUIRE(c >= 0);
    sc.contact_ids.push_back(c);
  }
  const int pp = cl.bank_port(2, 0);
  const bdsm::Term plate_string[2] = {{pp, 1.0}, {cl.string_port(8, 0), -1.0}};
  sc.contact_ids.push_back(
      cl.add_contact(plate_string, bdsm::ContactLaw::from_reference(400.0, 1e-3, 2.0, 0.05)));
  REQUIRE(sc.contact_ids.back() >= 0);
  const bdsm::Term rigid[2] = {{cl.bank_port(1, 1), 1.0}, {pp, -1.0}};
  REQUIRE(cl.add_rigid(rigid) >= 0);
  const bdsm::Term spring[2] = {{cl.bank_port(0, 5), 1.0}, {cl.string_port(5, 2), -1.0}};
  REQUIRE(cl.add_spring_damper(spring, 3e4, 2.0) >= 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  for (const int c : sc.contact_ids) cl.set_contact_compression(c, -2e-5);
  sc.banks[3]->bank.set_state(0, 0.0, 2.5);  // the hammer flies at the strings
}

/// Drive a mixed scene for one step k: impulses on string and bank ports at fixed steps,
/// a restrike of the hammer, then the step (audited every 7th).
template <class T>
void drive_mixed(Scene<T>& sc, int k) {
  bdsm::Cluster<T>& cl = sc.cl();
  if (k % 997 == 3) cl.external_string_effort(0, 0, 0.3);
  if (k % 1301 == 50) cl.external_string_effort(5, 2, -0.2);
  if (k % 1777 == 9) cl.external_string_effort(7, 4, 0.05);  // the arena string's fifth port
  if (k % 2003 == 77) cl.external_string_effort(12, 1, 0.1);
  if (k % 613 == 11) cl.external_bank_effort(0, 3, 0.02);
  if (k == 4000) sc.banks[3]->bank.set_state(0, 0.0, 4.0);
  // Changes through a string's bank between steps void what a run precomputed for it: a
  // state set directly, and a retune at control rate followed by prepare().
  if (k == 3001) sc.strings[1]->bank().set_state(2, 1e-7, -1e-3);
  if (k == 6002) {
    for (const int s : {0, 9}) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(500.0 + 30.0 * s, 3.0, 0.002, sc.fs, c) == bdsm::Status::ok);
      sc.strings[static_cast<std::size_t>(s)]->bank().set_mode(1, c);
      REQUIRE(sc.strings[static_cast<std::size_t>(s)]->prepare() == bdsm::Status::ok);
    }
    REQUIRE(cl.prepare() == bdsm::Status::ok);
  }
  if (k % 7 == 0)
    cl.template step<true>();
  else
    cl.template step<false>();
}

template <class T>
void check_mixed_scene() {
  Scene<T> per_bank, runs, layout_per_bank;
  build_mixed(per_bank, Storage::arena);
  build_mixed(runs, Storage::layout);
  build_mixed(layout_per_bank, Storage::layout_per_bank);
  // The runs the cluster formed: {0, 1} (2 ports), {2, 3} (3), {4} (1), {5} (4: string 6 is
  // not on the next segment), {6} (4), {8} (2, the second layout), {9} (2), {11} (2), {12} (3);
  // strings 7 and 10 are arena strings.
  bdsm::Cluster<T>& cr = runs.cl();
  CHECK(cr.string_runs() == 9);
  CHECK(cr.string_run(0) == cr.string_run(1));
  CHECK(cr.string_run(2) == cr.string_run(3));
  CHECK(cr.string_run(5) != cr.string_run(6));
  CHECK(cr.string_run(7) == -1);
  CHECK(cr.string_run(10) == -1);
  CHECK(layout_per_bank.cl().string_runs() == 0);
  CHECK(per_bank.cl().string_runs() == 0);

  const int steps = static_cast<int>(0.25 * per_bank.fs);
  long first_diff_step = -1;
  long first_diff_index = -1;
  bool audit_same = true;
  double peak_force = 0.0;
  for (int k = 0; k < steps && first_diff_step < 0; ++k) {
    drive_mixed(per_bank, k);
    drive_mixed(runs, k);
    drive_mixed(layout_per_bank, k);
    const std::vector<double> ref = per_bank.snapshot();
    for (const Scene<T>* other : {&runs, &layout_per_bank}) {
      const long d = first_difference(ref, other->snapshot());
      if (d >= 0) {
        first_diff_step = k;
        first_diff_index = d;
      }
    }
    if (k % 7 == 0) {
      const std::vector<double> au = per_bank.audit_snapshot();
      audit_same = audit_same && first_difference(au, runs.audit_snapshot()) < 0 &&
                   first_difference(au, layout_per_bank.audit_snapshot()) < 0;
    }
    for (const int c : per_bank.contact_ids)
      peak_force = std::fmax(peak_force, per_bank.cl().contact_state(c).force);
  }
  INFO("first difference at step " << first_diff_step << ", snapshot index " << first_diff_index);
  CHECK(first_diff_step == -1);
  CHECK(audit_same);
  // The scene exercised what it should: contacts, the joint solve, and the energy audit.
  CHECK(peak_force > 1.0);
  CHECK(per_bank.cl().newton_iterations() > 0);
  CHECK(per_bank.cl().newton_failures() == runs.cl().newton_failures());
}

// The build's floating-point rules (bdsm/fp.hpp, bdsm_fp_rules), on which the bit-identity of the
// run kernels and the per-bank path rests: no compiler contracts a multiply-add on its own, and
// bdsm::fmadd fuses exactly where <cmath> reports fast hardware FMA for the type. The kernels
// are instantiated in this translation unit, which links bdsm_core and so gets its rules. If a
// rule broke, the equivalence tests below could still pass with one compiler and fail with
// another, as they did with contraction on: Apple clang 21 passed them, AppleClang 17 did not.
#if defined(FP_FAST_FMAF)
static_assert(bdsm::kFastFma<float>, "FP_FAST_FMAF is defined: fmadd<float> must be std::fma");
#else
static_assert(!bdsm::kFastFma<float>, "FP_FAST_FMAF is not defined: fmadd<float> must not fuse");
#endif
#if defined(FP_FAST_FMA)
static_assert(bdsm::kFastFma<double>, "FP_FAST_FMA is defined: fmadd<double> must be std::fma");
#else
static_assert(!bdsm::kFastFma<double>, "FP_FAST_FMA is not defined: fmadd<double> must not fuse");
#endif

/// a = 1 + 2^-e with 2e > digits, so a * a - 1 = 2^(1-e) + 2^-2e is exact only when the
/// product is not rounded first: rounded, a * a drops the 2^-2e, less than half an ulp of 1
/// (2^-digits). Float e = 13, double 27.
template <class T>
struct FmaProbe {
  static constexpr int e = (std::numeric_limits<T>::digits + 2) / 2;
  T a;
  T c;
  FmaProbe() {
    volatile T va = T(1) + std::ldexp(T(1), -e);  // volatile: no constant folding
    volatile T vc = T(-1);
    a = va;
    c = vc;
  }
  static T unfused() { return std::ldexp(T(1), 1 - e); }
  static T fused() { return std::ldexp(T(1), 1 - e) + std::ldexp(T(1), -2 * e); }
};

template <class T>
void check_fp_rules() {
  const FmaProbe<T> p;
  REQUIRE(FmaProbe<T>::fused() != FmaProbe<T>::unfused());
  // Implicit contraction is off: one expression and a compound assignment both round the
  // product first (a compiler that contracts would fuse either).
  const T expr = p.a * p.a + p.c;
  T acc = p.c;
  acc += p.a * p.a;
  CHECK(expr == FmaProbe<T>::unfused());
  CHECK(acc == FmaProbe<T>::unfused());
  // fmadd fuses exactly where the target has fast FMA for T.
  CHECK(bdsm::fmadd(p.a, p.a, p.c) == (bdsm::kFastFma<T> ? FmaProbe<T>::fused() : FmaProbe<T>::unfused()));
}

}  // namespace

TEST_CASE("the build's floating-point rules: no implicit contraction, fmadd fused where FMA is fast",
          "[layout][fp]") {
  INFO("fast FMA: float " << bdsm::kFastFma<float> << ", double " << bdsm::kFastFma<double>);
  check_fp_rules<float>();
  check_fp_rules<double>();
}

namespace {

template <class T>
void check_segments() {
  using Layout = bdsm::StringLayout<T>;
  INFO((sizeof(T) == 4 ? "float" : "double"));
  const double fs = 48000.0;
  const int counts[] = {1, 7, 8, 9, 15, 16, 17, 48};
  typename Layout::Capacity cap{8, 0, 3};
  for (const int n : counts) cap.modes += n;
  const std::size_t bytes = Layout::required_bytes(cap);
  bdsm::HeapArena arena(bytes);
  Layout layout;
  REQUIRE(layout.init(arena, cap) == bdsm::Status::ok);
  CHECK(arena.used() == bytes);  // required_bytes is exact
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  for (const int n : counts) {
    strings.push_back(std::make_unique<bdsm::CBString<T>>());
    REQUIRE(strings.back()->init(layout, n, 2, fs) == bdsm::Status::ok);
  }
  int expect_offset = 0;
  for (int g = 0; g < layout.strings(); ++g) {
    INFO("segment " << g << " with " << counts[g] << " modes");
    CHECK(layout.segment_offset(g) == expect_offset);
    // Three ports: padded to the kernels' chunk of four slots (ADR-0003 6.3), not to eight.
    CHECK(layout.segment_offset(g) % 4 == 0);
    CHECK(layout.segment_slots(g) % 4 == 0);
    CHECK(layout.segment_slots(g) >= counts[g]);
    CHECK(layout.segment_slots(g) < counts[g] + 4);
    CHECK(layout.segment_modes(g) == counts[g]);
    CHECK(layout.segment_ports(g) == 3);
    // Every segment's first block starts on a 64-byte boundary (Arena::kAlign), so every column
    // chunk of its blocks is aligned to its size (whole NEON and AVX2 vectors, no cache line
    // crossed), in float and double.
    CHECK(reinterpret_cast<std::uintptr_t>(layout.segment_q(g)) % bdsm::Arena::kAlign == 0);
    CHECK(Layout::block_stride(3) == 4 * (5 + 3));
    CHECK(layout.segment_column(g, Layout::kQ).chunk_stride() == Layout::block_stride(3));
    // Its blocks follow the previous segment's, at most one alignment unit apart.
    if (g > 0) {
      const auto prev = reinterpret_cast<std::uintptr_t>(layout.segment_q(g - 1));
      const auto end = prev + static_cast<std::uintptr_t>(layout.segment_slots(g - 1) / 4) *
                                  Layout::block_stride(3) * sizeof(T);
      CHECK(reinterpret_cast<std::uintptr_t>(layout.segment_q(g)) >= end);
      CHECK(reinterpret_cast<std::uintptr_t>(layout.segment_q(g)) < end + bdsm::Arena::kAlign);
    }
    CHECK(strings[static_cast<std::size_t>(g)]->layout() == &layout);
    CHECK(strings[static_cast<std::size_t>(g)]->layout_segment() == g);
    expect_offset += layout.segment_slots(g);
  }
  CHECK(layout.slots_used() == expect_offset);
  CHECK(layout.modes_used() == cap.modes);
  // The padding is inert: a configured string leaves every slot past its modes at zero, in every
  // column of its blocks: +0 in q, v, y0 and its three ports' weights, and -0 in the negated
  // coefficients ndk and ncq, the negation of zero coefficients (mode_kernels.hpp, "Signs").
  for (std::size_t i = 0; i < strings.size(); ++i) {
    const bdsm::StringPhysics sp = string_at(110.0, counts[i]);
    REQUIRE(bdsm::string_mode_count(sp, fs) == counts[i]);
    const double pos[2] = {0.125, 0.4};
    REQUIRE(bdsm::configure_cb_string(*strings[i], sp, pos) == bdsm::Status::ok);
    strings[i]->bank().set_state(0, 1e-3, -0.25);  // a state in the blocks
  }
  for (int g = 0; g < layout.strings(); ++g) {
    INFO("segment " << g);
    REQUIRE(Layout::block_columns(layout.segment_ports(g)) == Layout::kW0 + 3);
    for (int c = 0; c < Layout::block_columns(layout.segment_ports(g)); ++c)
      for (int k = layout.segment_modes(g); k < layout.segment_slots(g); ++k) {
        const T x = layout.segment_column(g, c)[static_cast<std::size_t>(k)];
        const bool negated = c == Layout::kNdk || c == Layout::kNcq;
        CHECK((x == T{0} && std::signbit(x) == negated));
      }
  }
  // A string's bank views its segment's blocks: mode n of each block column is the bank's.
  for (int g = 0; g < layout.strings(); ++g) {
    INFO("segment " << g);
    const bdsm::ModalBank<T>& b = strings[static_cast<std::size_t>(g)]->bank();
    long nonzero = 0;
    for (int n = 0; n < b.modes(); ++n) {
      const auto k = static_cast<std::size_t>(n);
      CHECK(static_cast<double>(layout.segment_column(g, Layout::kQ)[k]) == b.position(n));
      CHECK(static_cast<double>(layout.segment_column(g, Layout::kV)[k]) == b.velocity(n));
      CHECK(static_cast<double>(layout.segment_column(g, Layout::kY0)[k]) == b.y0(n));
      CHECK(static_cast<double>(layout.segment_column(g, Layout::kNdk)[k]) == -b.delta(n));
      CHECK(static_cast<double>(layout.segment_column(g, Layout::kNcq)[k]) == -b.c_q(n));
      for (int a = 0; a < b.ports(); ++a) {
        CHECK(static_cast<double>(layout.segment_column(g, Layout::kW0 + a)[k]) == b.weight(a, n));
        nonzero += b.weight(a, n) != 0.0 ? 1 : 0;
      }
      nonzero += (b.y0(n) != 0.0 ? 1 : 0) + (b.position(n) != 0.0 ? 1 : 0);
    }
    CHECK(nonzero > 0);
  }

  // Full: a ninth string, and refused inits consume nothing.
  bdsm::CBString<T> extra;
  CHECK(extra.init(layout, 1, 2, fs) == bdsm::Status::out_of_memory);
  CHECK_FALSE(extra.initialized());
  CHECK(extra.bank().ports() == 0);
  CHECK(layout.strings() == 8);

  // Each segment is padded to its kernels' chunk: 8 slots for one or two ports, 4 for three or
  // four; the next segment follows at once.
  typename Layout::Capacity mixed_cap{8, 8 * 9, 4};
  bdsm::HeapArena mixed_arena(Layout::required_bytes(mixed_cap));
  Layout mixed;
  REQUIRE(mixed.init(mixed_arena, mixed_cap) == bdsm::Status::ok);
  std::vector<std::unique_ptr<bdsm::CBString<T>>> mixed_strings;
  const int interior[] = {0, 2, 1, 3, 2, 0, 3, 1};
  const int expect_slots[] = {16, 12, 16, 12, 12, 16, 12, 16};
  int offset = 0;
  for (int i = 0; i < 8; ++i) {
    mixed_strings.push_back(std::make_unique<bdsm::CBString<T>>());
    REQUIRE(mixed_strings.back()->init(mixed, 9, interior[i], fs) == bdsm::Status::ok);
    INFO("segment " << i << ", " << interior[i] + 1 << " ports");
    CHECK(mixed.segment_slots(i) == expect_slots[i]);
    CHECK(static_cast<std::size_t>(mixed.segment_slots(i)) % Layout::block_modes(interior[i] + 1) == 0);
    CHECK(mixed.segment_offset(i) == offset);
    CHECK(reinterpret_cast<std::uintptr_t>(mixed.segment_q(i)) % bdsm::Arena::kAlign == 0);
    offset += expect_slots[i];
  }
  CHECK(mixed.slots_used() == offset);
}

}  // namespace

TEST_CASE("layout segments are aligned and padded, and the layout keeps to its capacity", "[layout][arena]") {
  check_segments<double>();
  check_segments<float>();
}

namespace {

/// Runs of P-port segments of every mode count modulo 8 whose products are subnormal (zero mode
/// coefficients, so the state stays put; weights 1/2; velocities -1.5 times the smallest normal), so
/// that under flush-to-zero every lane sum is -0 unless an inert slot adds +0, where the multiply-add
/// is fused (unfused, the flushed product -0 is added to a lane of +0, which stays +0). The runs' sums are
/// those of the segment padded to its kernels' chunk (four slots for three or four ports, eight for
/// one or two): a segment with padding ends every step with end flows of +0, and one without
/// padding with -0. Each step cycles the effort kinds, so the fused step's four variants (one to
/// three ports) or the four-port apply's two run. Returns the end flows of -0 seen on segments
/// without padding.
template <class T, int P>
long check_padding_sums() {
  const int counts[] = {1, 3, 4, 5, 8, 9, 11, 12, 13, 16, 20, 23, 24, 28, 36, 44, 48};
  const int K = static_cast<int>(sizeof counts / sizeof counts[0]);
  typename bdsm::StringLayout<T>::Capacity cap{K, 0, bdsm::StringLayout<T>::kMaxPorts};
  for (const int n : counts) cap.modes += n;
  bdsm::HeapArena arena(bdsm::StringLayout<T>::required_bytes(cap));
  bdsm::StringLayout<T> layout;
  REQUIRE(layout.init(arena, cap) == bdsm::Status::ok);
  std::vector<std::unique_ptr<bdsm::CBString<T>>> strings;
  for (const int n : counts) {
    strings.push_back(std::make_unique<bdsm::CBString<T>>());
    REQUIRE(strings.back()->init(layout, n, P - 1, 48000.0) == bdsm::Status::ok);
    bdsm::ModalBank<T>& b = strings.back()->bank();
    for (int m = 0; m < n; ++m) {
      for (int a = 0; a < P; ++a) b.set_weight(a, m, 0.5);
      b.set_state(m, 0.0, -1.5 * static_cast<double>(std::numeric_limits<T>::min()));
    }
  }
  long unpadded_negative = 0;
  std::vector<double> ext(static_cast<std::size_t>(K * 4)), eff(static_cast<std::size_t>(K * 4));
  bdsm::DenormalGuard guard;
  for (int step = 0; step < 8; ++step) {
    for (int i = 0; i < K * 4; ++i) {
      ext[static_cast<std::size_t>(i)] = (step & 1) != 0 ? 1e-3 * (1 + i % 3) : 0.0;
      eff[static_cast<std::size_t>(i)] = (step & 2) != 0 ? -2e-3 * (1 + i % 5) : 0.0;
    }
    layout.template free_run<P, false>(0, K, P > 1 ? ext.data() : nullptr, 4, nullptr);
    layout.template apply_run<P, false>(
        0, K, P > 1 ? eff.data() : nullptr, 4, [](int) noexcept { return 0.0; }, nullptr);
    for (int g = 0; g < K; ++g) {
      const bool padded = layout.segment_slots(g) != counts[g];
      INFO(P << " ports, " << counts[g] << " modes (" << layout.segment_slots(g) << " slots), step " << step);
      for (int a = 0; a < P; ++a) {
        const double f = strings[static_cast<std::size_t>(g)]->bank().flow_end(a);
        CHECK(f == 0.0);
        if (padded)
          CHECK_FALSE(std::signbit(f));
        else if (std::signbit(f))
          ++unpadded_negative;
      }
    }
  }
  return unpadded_negative;
}

}  // namespace

TEST_CASE("a segment's padding turns its flushed end flows +0, under flush-to-zero", "[layout][padding]") {
  // The scene reaches end flows of -0 on the segments without padding where the multiply-add is
  // fused (the check's own test); with an unfused one (x86-64 without FMA) every sum stays +0.
  SECTION("double") {
    const long n[] = {check_padding_sums<double, 1>(), check_padding_sums<double, 2>(),
                      check_padding_sums<double, 3>(), check_padding_sums<double, 4>()};
    if (bdsm::kFastFma<double>)
      for (const long k : n) CHECK(k > 0);
  }
  SECTION("float") {
    const long n[] = {check_padding_sums<float, 1>(), check_padding_sums<float, 2>(),
                      check_padding_sums<float, 3>(), check_padding_sums<float, 4>()};
    if (bdsm::kFastFma<float>)
      for (const long k : n) CHECK(k > 0);
  }
}

namespace {

/// The beta end flow of one layout string (P - 1 interior ports, `modes` modes, no host, no effort)
/// after one cluster step with IEEE subnormals, through its run or (runs false) through its own bank
/// (Cluster::set_string_runs(false)), from q = +0 and v = -copysign(denorm_min, w_beta) in every mode.
/// The free increment is then an exact zero, so v+ = v, and every product w_beta v+ is negative and
/// below half the smallest subnormal (|w_beta| < 1/2).
template <class T>
double underflowed_beta_flow(int P, int modes, bool runs) {
  const double fs = 48000.0;
  const typename bdsm::StringLayout<T>::Capacity cap{1, modes, bdsm::StringLayout<T>::kMaxPorts};
  bdsm::HeapArena arena(bdsm::StringLayout<T>::required_bytes(cap));
  bdsm::StringLayout<T> layout;
  REQUIRE(layout.init(arena, cap) == bdsm::Status::ok);
  bdsm::CBString<T> s;
  REQUIRE(s.init(layout, modes, P - 1, fs) == bdsm::Status::ok);
  const bdsm::StringPhysics sp = string_at(110.0, modes);
  REQUIRE(bdsm::string_mode_count(sp, fs) == modes);
  std::vector<double> pos;
  for (int k = 0; k < P - 1; ++k) pos.push_back(0.11 + 0.21 * k);
  REQUIRE(bdsm::configure_cb_string(s, sp, pos) == bdsm::Status::ok);
  bdsmtest::OwnedCluster<T> oc(
      {.banks = 1, .strings = 1, .ports = 8, .junctions = 1, .contacts = 1, .terms = 8, .host_ports = 4}, fs);
  if (!runs) REQUIRE(oc.cluster.set_string_runs(false) == bdsm::Status::ok);
  REQUIRE(oc.cluster.add_string(&s, -1, 0, 1.0) == 0);
  REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
  REQUIRE(oc.cluster.string_runs() == (runs ? 1 : 0));
  bdsm::ModalBank<T>& b = s.bank();
  const auto tiny = static_cast<double>(std::numeric_limits<T>::denorm_min());
  for (int n = 0; n < modes; ++n) {
    REQUIRE(std::fabs(b.weight(P - 1, n)) < 0.5);
    b.set_state(n, 0.0, -std::copysign(tiny, b.weight(P - 1, n)));
  }
  oc.cluster.template step<false>();
  for (int n = 0; n < modes; ++n) CHECK(same_bits(b.velocity(n), -std::copysign(tiny, b.weight(P - 1, n))));
  return b.flow_end(P - 1);
}

}  // namespace

// The run path agrees with the per-bank path up to the sign of a zero sum with IEEE subnormals too
// (string_layout.hpp, "Zero signs"; the verification of 2026-12-13, its probe). Where the
// multiply-add is fused, each lane of the beta end flow rounds to -0 once a whole chunk of modes has
// run, and the bank's scalar tail leaves the lanes past its modes at -0, so the per-bank flow is -0;
// the run path adds an inert slot's +0 x +0 to those lanes, which turns them, and the flow, +0. A
// segment without padding (a whole number of chunks) gives -0 on both paths, and one shorter than
// a chunk +0 on both (a lane no mode reaches stays +0). Unfused (x86-64 without FMA) each product
// rounds to -0 first and a lane of +0 stays +0: +0 on both paths.
TEST_CASE("with IEEE subnormals a padded run turns an end flow of -0 from underflowed products +0",
          "[layout][padding]") {
  REQUIRE_FALSE(bdsm::DenormalGuard::active());
  auto run = [](auto tag) {
    using T = decltype(tag);
    long differ = 0;
    for (int P = 1; P <= 4; ++P) {
      const int L = static_cast<int>(bdsm::StringLayout<T>::block_modes(P));
      for (const int modes : {L - 1, L, L + 1, 2 * L, 2 * L + 3}) {
        const double per_bank = underflowed_beta_flow<T>(P, modes, false);
        const double run_path = underflowed_beta_flow<T>(P, modes, true);
        INFO((sizeof(T) == 4 ? "float" : "double")
             << ", " << P << " ports, " << modes << " modes: per bank " << per_bank << ", run " << run_path);
        const bool whole_chunk = bdsm::kFastFma<T> && modes >= L;
        CHECK(per_bank == 0.0);
        CHECK(run_path == 0.0);
        CHECK(std::signbit(per_bank) == whole_chunk);
        CHECK(std::signbit(run_path) == (whole_chunk && modes % L == 0));
        differ += same_bits(per_bank, run_path) ? 0 : 1;
      }
    }
    // Every padded segment with a whole chunk: modes L + 1 and 2L + 3 at each port count.
    CHECK(differ == (bdsm::kFastFma<T> ? 8 : 0));
  };
  run(double{});
  run(float{});
}

TEST_CASE("layout capacity, refused inits and refused strings", "[layout][arena]") {
  const double fs = 48000.0;
  // Capacities init refuses, before touching the arena.
  const Layout32::Capacity bad[] = {{-1, 10, 2},
                                    {1, -1, 2},
                                    {1, 10, 0},
                                    {1, 10, Layout32::kMaxPorts + 1},
                                    {1, std::numeric_limits<int>::max(), 2}};
  for (const Layout32::Capacity& c : bad) {
    INFO("strings " << c.strings << " modes " << c.modes << " ports " << c.ports);
    CHECK_FALSE(Layout32::capacity_fits(c));
    CHECK(Layout32::required_bytes(c) == std::numeric_limits<std::size_t>::max());
    bdsm::HeapArena arena(1024);
    Layout32 layout;
    CHECK(layout.init(arena, c) == bdsm::Status::invalid_argument);
    CHECK_FALSE(layout.initialized());
    CHECK(arena.used() == 0);
  }
  // A 32-bit target counts its storage in 32 bits: a capacity whose bytes pass that is refused.
  const Layout32::Capacity big{1 << 20, 1 << 28, 4};
  CHECK(Layout32::capacity_fits(big));
  CHECK_FALSE(Layout32::capacity_fits(big, std::numeric_limits<std::uint32_t>::max()));

  // One alignment unit short: out_of_memory, and the layout stays uninitialized.
  const Layout32::Capacity cap{2, 20, 2};
  bdsm::HeapArena small(Layout32::required_bytes(cap) - bdsm::Arena::kAlign);
  Layout32 layout;
  CHECK(layout.init(small, cap) == bdsm::Status::out_of_memory);
  CHECK_FALSE(layout.initialized());
  bdsm::CBString<float> s;
  CHECK(s.init(layout, 4, 1, fs) == bdsm::Status::invalid_argument);  // not initialized
  CHECK_FALSE(s.initialized());

  bdsm::HeapArena arena(Layout32::required_bytes(cap));
  REQUIRE(layout.init(arena, cap) == bdsm::Status::ok);
  // Refused arguments consume no segment.
  CHECK(s.init(layout, 0, 1, fs) == bdsm::Status::invalid_argument);            // no mode
  CHECK(s.init(layout, 4, 2, fs) == bdsm::Status::invalid_argument);            // 3 ports > 2
  CHECK(s.init(layout, 4, -1, fs) == bdsm::Status::invalid_argument);           // negative interior count
  CHECK(s.init(layout, 4, 1, std::nan("")) == bdsm::Status::invalid_argument);  // no sample rate
  CHECK(s.init(layout, 21, 1, fs) == bdsm::Status::out_of_memory);              // more modes than left
  CHECK(layout.strings() == 0);
  REQUIRE(s.init(layout, 12, 1, fs) == bdsm::Status::ok);
  bdsm::CBString<float> s2;
  CHECK(s2.init(layout, 9, 1, fs) == bdsm::Status::out_of_memory);  // 12 + 9 > 20 modes
  REQUIRE(s2.init(layout, 8, 0, fs) == bdsm::Status::ok);
  bdsm::CBString<float> s3;
  CHECK(s3.init(layout, 1, 0, fs) == bdsm::Status::out_of_memory);  // two strings already
  CHECK(layout.strings() == 2);

  // A string whose layout init failed is refused by a cluster, as one whose arena init failed.
  bdsmtest::OwnedCluster<float> oc(
      {.banks = 1, .strings = 2, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1}, fs);
  CHECK(oc.cluster.add_string(&s3) == -1);
  // A re-init from an arena leaves the layout: its string is then an arena string.
  bdsm::HeapArena own(bdsm::CBString<float>::required_bytes(5, 1));
  REQUIRE(s.init(own, 5, 1, fs) == bdsm::Status::ok);
  CHECK(s.layout() == nullptr);
  CHECK(s.layout_segment() == -1);
}

TEST_CASE("a string whose bank left its layout runs on the per-bank path", "[layout][cluster]") {
  auto run = [](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    const double fs = 48000.0;
    const bdsm::StringPhysics sp = string_at(220.0, 20);
    const int modes = bdsm::string_mode_count(sp, fs);
    const typename bdsm::StringLayout<T>::Capacity cap{2, 2 * modes, 2};
    bdsm::HeapArena arena(bdsm::StringLayout<T>::required_bytes(cap) +
                          bdsm::ModalBank<T>::required_bytes(modes, 2));
    bdsm::StringLayout<T> layout;
    REQUIRE(layout.init(arena, cap) == bdsm::Status::ok);
    bdsm::CBString<T> a, b;
    for (bdsm::CBString<T>* s : {&a, &b}) {
      REQUIRE(s->init(layout, modes, 1, fs) == bdsm::Status::ok);
      const double pos[1] = {0.125};
      REQUIRE(bdsm::configure_cb_string(*s, sp, pos) == bdsm::Status::ok);
    }
    bdsmtest::OwnedBank<T> host(4, 1, fs);
    fill_bank(host.bank, 90.0, 5.0, 0.1, fs, 0.0);
    bdsmtest::OwnedCluster<T> oc(
        {.banks = 1, .strings = 2, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1},
        fs);
    REQUIRE(oc.cluster.add_bank(&host.bank) == 0);
    REQUIRE(oc.cluster.add_string(&a, 0, 0, 1.0) == 0);
    REQUIRE(oc.cluster.add_string(&b, 0, 0, 1.0) == 1);
    REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
    CHECK(layout.holds(a));
    CHECK(oc.cluster.string_runs() == 1);
    CHECK(oc.cluster.string_run(1) == 0);
    // b's bank is re-initialized directly from the arena: the layout no longer holds it, so the
    // next prepare() leaves it on the per-bank path instead of running its stale segment.
    REQUIRE(b.bank().init(arena, modes, 2, fs) == bdsm::Status::ok);
    const double pos[1] = {0.125};
    REQUIRE(bdsm::configure_string_modes(b.bank(), sp, pos) == bdsm::Status::ok);
    CHECK_FALSE(layout.holds(b));
    CHECK(layout.holds(a));
    REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
    CHECK(oc.cluster.string_run(0) == 0);
    CHECK(oc.cluster.string_run(1) == -1);
    oc.cluster.external_string_effort(1, 0, 0.5);
    for (int k = 0; k < 100; ++k) oc.cluster.step();
    CHECK(b.bank().energy() > 0.0);  // it moved through its own bank
  };
  run(double{});
  run(float{});
}

TEST_CASE("the run kernels are bit-identical to the per-bank path on a mixed scene", "[layout][energy]") {
  SECTION("float") { check_mixed_scene<float>(); }
  SECTION("double") { check_mixed_scene<double>(); }
}

// ------------------------------------------------------------------ the accessors

// ADR-0003 6.3: a layout that stores its modes in blocks reaches a string's modes through strided
// per-string accessors, and every per-bank function must keep working on it. These cases pin
// what each accessor gives on layout strings (runs and the per-bank path on the layout) against
// arena strings, bit for bit, on the mixed scene: every per-mode read, T3's energy balance, and
// a state round trip (the bindings hold no layout string, so it stands in for theirs).

namespace {

/// Every per-mode accessor of the scene's strings and what is built from them: each mode's
/// state, coefficients and weights, Y0, each port's displacement and flows, the bank's and the
/// string's energy.
template <class T>
std::vector<double> accessor_snapshot(const Scene<T>& sc) {
  std::vector<double> x;
  for (const auto& s : sc.strings) {
    const bdsm::ModalBank<T>& b = s->bank();
    x.push_back(b.modes());
    x.push_back(b.ports());
    for (int n = 0; n < b.modes(); ++n) {
      x.push_back(b.position(n));
      x.push_back(b.velocity(n));
      x.push_back(b.y0(n));
      x.push_back(b.mass(n));
      x.push_back(b.stiffness(n));
      for (int p = 0; p < b.ports(); ++p) x.push_back(b.weight(p, n));
    }
    for (int p = 0; p < b.ports(); ++p) {
      for (int q = 0; q < b.ports(); ++q) x.push_back(b.Y0(p, q));
      x.push_back(b.port_displacement(p));
      x.push_back(b.flow_now(p));
      x.push_back(b.flow_free(p));
      x.push_back(b.flow_end(p));
    }
    x.push_back(b.energy());
    x.push_back(s->energy());
  }
  return x;
}

/// The three storages of the mixed scene (arena strings, runs, the per-bank path on the layout).
template <class T>
struct ThreeScenes {
  Scene<T> arena, runs, per_bank;
  ThreeScenes() {
    build_mixed(arena, Storage::arena);
    build_mixed(runs, Storage::layout);
    build_mixed(per_bank, Storage::layout_per_bank);
  }
  /// Where the layout scenes' snapshots (f) first differ from the arena scene's, or -1.
  template <class F>
  long first_difference_of(F f) const {
    const std::vector<double> ref = f(arena);
    for (const Scene<T>* other : {&runs, &per_bank}) {
      const long d = first_difference(ref, f(*other));
      if (d >= 0) return d;
    }
    return -1;
  }
  template <class F>
  void each(F f) {
    f(arena);
    f(runs);
    f(per_bank);
  }
};

template <class T>
void check_accessors() {
  ThreeScenes<T> sc;
  // Configured and prepared, before any step: coefficients, weights, Y0, the zero state.
  CHECK(sc.first_difference_of(accessor_snapshot<T>) == -1);
  long diff = -1;
  int diff_step = -1;
  for (int k = 0; k < 6500 && diff < 0; ++k) {  // past the restrike, the state set and the retune
    sc.each([k](Scene<T>& s) { drive_mixed(s, k); });
    if (k % 97 == 0 || k == 3001 || k == 6002) {
      diff = sc.first_difference_of(accessor_snapshot<T>);
      diff_step = k;
    }
  }
  INFO("first difference at step " << diff_step << ", index " << diff);
  CHECK(diff == -1);
}

/// A state to write through set_state. With `edges`: zeros of both signs and T's subnormals among
/// ordinary values of both signs; without: ordinary values only.
double pattern_state(int s, int n, int which, bool edges) {
  const int c = (s * 7 + n * 3 + which) % 6;
  if (!edges || c >= 5) return (c % 2 ? -1e-4 : 1e-4) * (1.5 + std::cos(1.7 * n + s + which));
  switch (c) {
    case 0:
      return 0.0;
    case 1:
      return -0.0;
    case 2:
      return (n % 2 ? -1.0 : 1.0) * std::sin(0.3 + s + n) * 1e-6;
    case 3:
      return 1e-310 * (s + 1);  // subnormal in double, zero in float
    default:
      return -static_cast<double>(std::numeric_limits<float>::denorm_min()) * (n + 2);  // float subnormal
  }
}

/// Write pattern_state into every mode of every string through set_state; whether every mode
/// reads back as T holds the written value, bit for bit (signed zeros included).
template <class T>
bool write_pattern(ThreeScenes<T>& sc, bool edges) {
  bool read_back = true;
  sc.each([&read_back, edges](Scene<T>& s) {
    for (std::size_t i = 0; i < s.strings.size(); ++i) {
      bdsm::ModalBank<T>& b = s.strings[i]->bank();
      const int si = static_cast<int>(i);
      for (int n = 0; n < b.modes(); ++n)
        b.set_state(n, pattern_state(si, n, 0, edges), pattern_state(si, n, 1, edges));
      for (int n = 0; n < b.modes(); ++n) {
        const auto q = static_cast<double>(static_cast<T>(pattern_state(si, n, 0, edges)));
        const auto v = static_cast<double>(static_cast<T>(pattern_state(si, n, 1, edges)));
        read_back = read_back && same_bits(b.position(n), q) && same_bits(b.velocity(n), v);
      }
    }
  });
  return read_back;
}

/// Snapshot differences between a and b: values (beyond the sign of zero) and zero signs alone.
struct Differences {
  long values = 0;
  long zero_signs = 0;
};
Differences differences(const std::vector<double>& a, const std::vector<double>& b) {
  Differences d;
  if (a.size() != b.size()) {
    d.values = 1;
    return d;
  }
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same_bits(a[i], b[i])) ++(a[i] == b[i] ? d.zero_signs : d.values);
  return d;
}

template <class T>
void check_round_trip() {
  ThreeScenes<T> sc;
  for (int k = 0; k < 1500; ++k) sc.each([k](Scene<T>& s) { drive_mixed(s, k); });
  // Read every mode's state through the accessors and write it back: the state is unchanged,
  // bit for bit, in every storage, and the three agree on everything the writes recompute.
  bool unchanged = true;
  sc.each([&unchanged](Scene<T>& s) {
    for (const auto& str : s.strings) {
      bdsm::ModalBank<T>& b = str->bank();
      const auto m = static_cast<std::size_t>(b.modes());
      std::vector<double> q(m);
      std::vector<double> v(m);
      for (std::size_t n = 0; n < m; ++n) {
        q[n] = b.position(static_cast<int>(n));
        v[n] = b.velocity(static_cast<int>(n));
      }
      for (std::size_t n = 0; n < m; ++n) b.set_state(static_cast<int>(n), q[n], v[n]);
      for (std::size_t n = 0; n < m; ++n)
        unchanged = unchanged && same_bits(b.position(static_cast<int>(n)), q[n]) &&
                    same_bits(b.velocity(static_cast<int>(n)), v[n]);
    }
  });
  CHECK(unchanged);
  CHECK(sc.first_difference_of(accessor_snapshot<T>) == -1);

  // A written state of ordinary values: it reads back as T holds it, and the three storages go
  // on from it bit for bit.
  CHECK(write_pattern(sc, false));
  CHECK(sc.first_difference_of(accessor_snapshot<T>) == -1);
  long diff = -1;
  int diff_step = -1;
  for (int k = 1500; k < 3500 && diff < 0; ++k) {
    sc.each([k](Scene<T>& s) { drive_mixed(s, k); });
    diff = sc.first_difference_of([](const Scene<T>& s) { return s.snapshot(); });
    diff_step = k;
  }
  INFO("first difference at step " << diff_step << ", index " << diff);
  CHECK(diff == -1);
  CHECK(sc.first_difference_of(accessor_snapshot<T>) == -1);

  // A written state with zeros of both signs and subnormals: the accessors carry every bit, and
  // the per-bank path on the layout and the run path stay bit for bit the arena strings'. The run
  // path takes a string's last modes in a padded vector chunk where the per-bank path has its
  // scalar tail; an exactly zero increment from zeros of opposite signs has the source's sign in
  // both (mode_kernels.hpp, "Signs"; before the negated columns the tail folded the negation and
  // the chunk did not, and the two differed in such signs, about one per step here).
  CHECK(write_pattern(sc, true));
  CHECK(sc.first_difference_of(accessor_snapshot<T>) == -1);
  Differences per_bank;
  Differences runs;
  for (int k = 3500; k < 4500; ++k) {
    sc.each([k](Scene<T>& s) { drive_mixed(s, k); });
    const std::vector<double> ref = sc.arena.snapshot();
    const Differences p = differences(ref, sc.per_bank.snapshot());
    const Differences r = differences(ref, sc.runs.snapshot());
    per_bank.values += p.values;
    per_bank.zero_signs += p.zero_signs;
    runs.values += r.values;
    runs.zero_signs += r.zero_signs;
  }
  INFO(
      "from a state with signed zeros and subnormals, 1000 steps: the run path differs from the arena "
      "strings in "
      << runs.zero_signs << " zero signs and " << runs.values << " values");
  CHECK(per_bank.values == 0);
  CHECK(per_bank.zero_signs == 0);
  CHECK(runs.values == 0);
  CHECK(runs.zero_signs == 0);
}

/// T3 (every step audited): the per-step balance error of each storage, which must agree bit for
/// bit; returns the arena scene's worst relative error.
template <class T>
double check_t3() {
  ThreeScenes<T> sc;
  bdsmtest::AuditRun<T> audit[3];
  Scene<T>* scenes[3] = {&sc.arena, &sc.runs, &sc.per_bank};
  bool same_audit = true;
  for (int k = 0; k < 6000; ++k) {
    for (int i = 0; i < 3; ++i) {
      Scene<T>& s = *scenes[i];
      bdsm::Cluster<T>& cl = s.cl();
      // drive_mixed's impulses, restrike and state set, every step audited (no retune).
      if (k % 997 == 3) cl.external_string_effort(0, 0, 0.3);
      if (k % 1301 == 50) cl.external_string_effort(5, 2, -0.2);
      if (k % 1777 == 9) cl.external_string_effort(7, 4, 0.05);
      if (k % 2003 == 77) cl.external_string_effort(12, 1, 0.1);
      if (k % 613 == 11) cl.external_bank_effort(0, 3, 0.02);
      if (k == 4000) s.banks[3]->bank.set_state(0, 0.0, 4.0);
      if (k == 3001) s.strings[1]->bank().set_state(2, 1e-7, -1e-3);
      audit[i].step(cl, 1e-12);
    }
    for (int i = 1; i < 3; ++i)
      same_audit = same_audit && same_bits(audit[i].max_rel_error, audit[0].max_rel_error) &&
                   same_bits(audit[i].cumulative_input, audit[0].cumulative_input) &&
                   same_bits(audit[i].cumulative_dissipated, audit[0].cumulative_dissipated);
  }
  CHECK(same_audit);
  CHECK(sc.first_difference_of([](const Scene<T>& s) { return s.snapshot(); }) == -1);
  CHECK(audit[0].cumulative_dissipated > 0.0);
  return audit[0].max_rel_error;
}

}  // namespace

TEST_CASE("every per-mode accessor reads the same on layout strings as on arena strings",
          "[layout][accessors]") {
  SECTION("float") { check_accessors<float>(); }
  SECTION("double") { check_accessors<double>(); }
}

TEST_CASE("a layout string's state round trip through the accessors", "[layout][accessors]") {
  SECTION("float") { check_round_trip<float>(); }
  SECTION("double") { check_round_trip<double>(); }
}

TEST_CASE("T3's energy balance on layout strings, through the accessors' energy",
          "[layout][accessors][energy]") {
  SECTION("float") {
    const double worst = check_t3<float>();
    WARN("T3 on the mixed scene (float): worst per-step balance error " << worst);
    CHECK(worst < 1e-6);
  }
  SECTION("double") {
    const double worst = check_t3<double>();
    WARN("T3 on the mixed scene (double): worst per-step balance error " << worst);
    CHECK(worst < 1e-9);
  }
}

namespace {

/// A random scene: 1-3 banks (1-8 ports), 1-12 strings with 0-4 interior ports (4 takes the
/// per-bank path) from up to two layouts in shuffled carve order, random hosts and weights,
/// up to 3 junctions and 3 contacts, and impulses on string and bank ports.
template <class T>
bool build_random(Scene<T>& sc, std::uint64_t seed, Storage storage,
                  std::vector<std::pair<int, std::pair<int, int>>>& impulses) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  auto irand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
  const double fs = sc.fs;
  const int n_banks = irand(1, 3);
  for (int b = 0; b < n_banks; ++b) {
    sc.banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(irand(1, 20), irand(1, 8), fs));
    fill_bank(sc.banks.back()->bank, 40.0 + 200.0 * uni(rng), 2.0 + 20.0 * uni(rng), 0.01 + uni(rng), fs,
              uni(rng));
  }
  const int n_strings = irand(1, 12);
  std::vector<StringPlan> plans;
  for (int s = 0; s < n_strings; ++s) {
    StringPlan p;
    p.interior = irand(0, 4);
    p.physics = string_at(30.0 * std::pow(2.0, 6.0 * uni(rng)), irand(1, 48));
    p.host = uni(rng) < 0.15 ? -1 : irand(0, n_banks - 1);
    p.host_port = p.host >= 0 ? irand(0, sc.banks[static_cast<std::size_t>(p.host)]->bank.ports() - 1) : 0;
    p.weight = uni(rng) < 0.5 ? 1.0 : 0.2 + 0.8 * uni(rng);
    p.layout = (p.interior > 3 || uni(rng) < 0.1) ? -1 : irand(0, 1);
    plans.push_back(p);
  }
  std::vector<int> carve(static_cast<std::size_t>(n_strings));
  for (int s = 0; s < n_strings; ++s) carve[static_cast<std::size_t>(s)] = s;
  if (uni(rng) < 0.5) std::shuffle(carve.begin(), carve.end(), rng);
  sc.build_strings(plans, carve, storage, 2);

  typename bdsm::Cluster<T>::Capacity cap{.banks = n_banks,
                                          .strings = n_strings,
                                          .ports = 40,
                                          .junctions = 3,
                                          .contacts = 3,
                                          .terms = 12,
                                          .host_ports = 24};
  sc.oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, fs);
  bdsm::Cluster<T>& cl = sc.cl();
  if (storage == Storage::layout_per_bank) cl.set_string_runs(false);
  for (auto& b : sc.banks) cl.add_bank(&b->bank);
  for (int s = 0; s < n_strings; ++s) {
    const StringPlan& p = plans[static_cast<std::size_t>(s)];
    cl.add_string(sc.strings[static_cast<std::size_t>(s)].get(), p.host, p.host_port, p.weight);
  }
  std::vector<int> sports;
  for (int b = 0; b < n_banks; ++b)
    for (int p = 0; p < sc.banks[static_cast<std::size_t>(b)]->bank.ports(); ++p)
      if (uni(rng) < 0.5) sports.push_back(cl.bank_port(b, p));
  for (int s = 0; s < n_strings; ++s)
    for (int p = 0; p < plans[static_cast<std::size_t>(s)].interior; ++p)
      if (uni(rng) < 0.5) sports.push_back(cl.string_port(s, p));
  std::erase(sports, -1);
  auto pick = [&] { return sports[static_cast<std::size_t>(irand(0, static_cast<int>(sports.size()) - 1))]; };
  if (sports.size() > 1) {
    for (int j = irand(0, 3); j > 0; --j) {
      const int a = pick();
      int b = pick();
      for (int tries = 0; b == a && tries < 8; ++tries) b = pick();
      if (a == b) break;
      const bdsm::Term row[2] = {{a, 1.0}, {b, -(0.5 + uni(rng))}};
      if (uni(rng) < 0.3)
        cl.add_rigid(row);
      else
        cl.add_spring_damper(row, 1e3 + 1e5 * uni(rng), uni(rng));
    }
    for (int c = irand(0, 3); c > 0; --c) {
      const int a = pick();
      int b = pick();
      for (int tries = 0; b == a && tries < 8; ++tries) b = pick();
      if (a == b) break;
      const bdsm::Term row[2] = {{a, 1.0}, {b, -1.0}};
      const int id = cl.add_contact(
          row, bdsm::ContactLaw::from_reference(50.0 + 500.0 * uni(rng), 1e-3, 1.5 + 2.0 * uni(rng),
                                                uni(rng) < 0.3 ? 0.0 : 0.2 * uni(rng)));
      if (id >= 0) cl.set_contact_compression(id, (uni(rng) - 0.7) * 1e-4);
    }
  }
  if (cl.prepare() != bdsm::Status::ok) return false;
  for (int i = irand(2, 6); i > 0; --i) {
    const bool to_string = uni(rng) < 0.6;
    const int owner = to_string ? irand(0, n_strings - 1) : irand(0, n_banks - 1);
    const int ports = to_string ? plans[static_cast<std::size_t>(owner)].interior
                                : sc.banks[static_cast<std::size_t>(owner)]->bank.ports();
    if (ports == 0) continue;
    // encoded as (step, (owner + 1000 if a string, port))
    impulses.push_back({irand(0, 1500), {owner + (to_string ? 1000 : 0), irand(0, ports - 1)}});
  }
  return true;
}

template <class T>
void check_random_scenes(int scenes, int steps) {
  int compared = 0;
  int with_runs = 0;
  for (int i = 0; i < scenes; ++i) {
    const std::uint64_t seed = 0x5eed0000u + static_cast<std::uint64_t>(i);
    Scene<T> a, b, c;
    std::vector<std::pair<int, std::pair<int, int>>> ia, ib, ic;
    const bool ok_a = build_random(a, seed, Storage::arena, ia);
    const bool ok_b = build_random(b, seed, Storage::layout, ib);
    const bool ok_c = build_random(c, seed, Storage::layout_per_bank, ic);
    REQUIRE(ok_a == ok_b);
    REQUIRE(ok_a == ok_c);
    if (!ok_a) continue;  // a redundant rigid set, refused alike
    ++compared;
    with_runs += b.cl().string_runs() > 0 ? 1 : 0;
    long diff_step = -1;
    for (int k = 0; k < steps && diff_step < 0; ++k) {
      for (Scene<T>* sc : {&a, &b, &c}) {
        for (const auto& [step, target] : ia) {
          if (step != k) continue;
          if (target.first >= 1000)
            sc->cl().external_string_effort(target.first - 1000, target.second, 0.5);
          else
            sc->cl().external_bank_effort(target.first, target.second, 0.05);
        }
        if (k % 5 == 0)
          sc->cl().template step<true>();
        else
          sc->cl().template step<false>();
      }
      if (k % 50 == 49 || k == steps - 1) {
        const std::vector<double> ref = a.snapshot();
        if (first_difference(ref, b.snapshot()) >= 0 || first_difference(ref, c.snapshot()) >= 0 ||
            first_difference(a.audit_snapshot(), b.audit_snapshot()) >= 0)
          diff_step = k;
      }
    }
    INFO("seed " << seed << ": first difference by step " << diff_step);
    CHECK(diff_step == -1);
  }
  CHECK(compared > scenes / 2);
  CHECK(with_runs > compared / 2);
}

}  // namespace

TEST_CASE("random scenes: the run kernels and the per-bank path agree bit for bit", "[layout][energy]") {
  // 120 scenes in the audio path's type, bdsm::sample_t (double, or float in the float
  // configuration), 40 in the other.
  constexpr bool kDoublePath = std::is_same_v<bdsm::sample_t, double>;
  SECTION("float") { check_random_scenes<float>(kDoublePath ? 40 : 120, 2000); }
  SECTION("double") { check_random_scenes<double>(kDoublePath ? 120 : 40, 2000); }
}

namespace {

/// Two identical sets of layout strings, stepped without a cluster: one string by string
/// (ModalBank and CBString calls), one by the run kernels with an asleep mask.
template <class T>
struct SkipRig {
  static constexpr int kStrings = 6;
  double fs = 48000.0;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> s[kStrings];
  std::uint8_t asleep[kStrings] = {};

  SkipRig() {
    typename bdsm::StringLayout<T>::Capacity cap{kStrings, 0, 3};
    const int modes[kStrings] = {48, 9, 17, 1, 30, 8};
    for (const int m : modes) cap.modes += m;
    arena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(cap));
    REQUIRE(layout.init(*arena, cap) == bdsm::Status::ok);
    for (int i = 0; i < kStrings; ++i) {
      REQUIRE(s[i].init(layout, modes[i], 2, fs) == bdsm::Status::ok);
      const bdsm::StringPhysics sp = string_at(200.0 + 37.0 * i, modes[i]);
      REQUIRE(bdsm::string_mode_count(sp, fs) == modes[i]);
      const double pos[2] = {0.12, 0.33};
      REQUIRE(bdsm::configure_cb_string(s[i], sp, pos) == bdsm::Status::ok);
      for (int n = 0; n < modes[i]; ++n)
        s[i].bank().set_state(n, 1e-6 * std::cos(n + i), 1e-3 * std::sin(n + 2 * i));
    }
  }

  /// Put string i's bank to sleep the way a bank does (zeroed state), and flag it. Its sleep
  /// stays enabled (disabling it would wake it), but no control tick runs afterwards, so no
  /// further sleep decision is taken.
  void sleep(int i) {
    REQUIRE(s[i].bank().set_sleep(1e9, 0.0) == bdsm::Status::ok);
    for (int k = 0; k < bdsm::kControlPeriod; ++k) {
      s[i].bank().free_pass(nullptr);
      s[i].bank().apply(nullptr);
    }
    s[i].bank().control_tick();
    REQUIRE(s[i].bank().asleep());
    REQUIRE(s[i].bank().energy() == 0.0);
    asleep[i] = 1;
  }

  // One step string by string: free pass and hybrid terms, then the modes with interior
  // efforts e (2 per string) and boundary changes delta; audited or not.
  void step_per_bank(const double* ext, const double* e, const double* delta, bool audit) {
    for (int i = 0; i < kStrings; ++i) {
      double x[3] = {ext[2 * i], ext[2 * i + 1], 0.0};
      s[i].bank().free_pass(x);
      s[i].hybrid_free();
    }
    for (int i = 0; i < kStrings; ++i) {
      if (audit)
        s[i].template apply_modes<true>(e + 2 * i, delta[i]);
      else
        s[i].template apply_modes<false>(e + 2 * i, delta[i]);
    }
  }
  void step_runs(const double* ext, const double* e, const double* delta, bool mask, bool audit) {
    std::uint8_t* m = mask ? asleep : nullptr;
    const auto delta_of = [delta](int i) noexcept BDSM_NONBLOCKING { return delta[i]; };
    if (audit) {
      layout.template free_run<3, true>(0, kStrings, ext, 2, m);
      layout.template apply_run<3, true>(0, kStrings, e, 2, delta_of, m);
    } else {
      layout.template free_run<3, false>(0, kStrings, ext, 2, m);
      layout.template apply_run<3, false>(0, kStrings, e, 2, delta_of, m);
    }
  }
  [[nodiscard]] std::vector<double> snapshot() const {
    std::vector<double> x;
    for (const auto& str : s) {
      for (int n = 0; n < str.bank().modes(); ++n) {
        x.push_back(str.bank().position(n));
        x.push_back(str.bank().velocity(n));
      }
      for (int p = 0; p < 3; ++p) {
        x.push_back(str.bank().flow_free(p));
        x.push_back(str.bank().flow_end(p));
      }
      x.push_back(str.R0());
      x.push_back(str.ftilde(0));
      x.push_back(str.bank().last_audit().dissipated);
      x.push_back(str.bank().last_audit().gross_work);
      x.push_back(str.bank().asleep() ? 1.0 : 0.0);
    }
    return x;
  }
};

/// The asleep mask on run kernels of sample type T: skip and wake, and a flagged segment left
/// untouched.
template <class T>
void check_asleep_segments() {
  INFO((sizeof(T) == 4 ? "float" : "double"));
  SkipRig<T> ref, run;
  for (SkipRig<T>* r : {&ref, &run}) {
    r->sleep(1);
    r->sleep(4);
  }
  double ext[2 * SkipRig<T>::kStrings] = {};
  double e[2 * SkipRig<T>::kStrings] = {};
  double delta[SkipRig<T>::kStrings] = {};
  for (int k = 0; k < 600; ++k) {
    for (int i = 0; i < SkipRig<T>::kStrings; ++i) {
      ext[2 * i] = (k == 100 && i == 1) ? 0.4 : 0.0;     // wakes string 1 in the free pass
      e[2 * i + 1] = (k == 300 && i == 4) ? -0.2 : 0.0;  // wakes string 4 in the apply
      e[2 * i] = (i == 0 || i == 2) ? 1e-3 * std::sin(0.01 * k * (i + 1)) : 0.0;
      delta[i] = (i == 1 || i == 4) ? 0.0 : 1e-7 * std::cos(0.02 * k + i);
    }
    const bool audit = k % 3 == 0;
    ref.step_per_bank(ext, e, delta, audit);
    run.step_runs(ext, e, delta, true, audit);
    INFO("step " << k);
    REQUIRE(first_difference(ref.snapshot(), run.snapshot()) == -1);
    if (k == 99) {  // asleep until their efforts: zero state, zero flows, no mode work
      CHECK(run.s[1].bank().energy() == 0.0);
      CHECK(run.s[4].bank().flow_end(2) == 0.0);
      CHECK(run.asleep[1] == 1);
    }
  }
  // Each woke on its effort: the mask byte cleared, the bank awake and ringing.
  CHECK(run.asleep[1] == 0);
  CHECK(run.asleep[4] == 0);
  CHECK_FALSE(run.s[1].bank().asleep());
  CHECK(run.s[1].bank().energy() > 0.0);
  CHECK(run.s[4].bank().energy() > 0.0);

  // A flagged segment is not touched at all: even a string that is not at rest keeps its
  // state, reports zero free flows, and the others run as without the mask.
  SkipRig<T> frozen, free_ref;
  frozen.asleep[2] = 1;
  std::vector<double> before;
  for (int n = 0; n < frozen.s[2].bank().modes(); ++n) before.push_back(frozen.s[2].bank().velocity(n));
  const double zero[2 * SkipRig<T>::kStrings] = {};  // no effort anywhere: nothing wakes
  for (int k = 0; k < 64; ++k) {
    frozen.step_runs(zero, zero, zero, true, k % 2 == 0);
    free_ref.step_runs(zero, zero, zero, false, k % 2 == 0);
  }
  for (int n = 0; n < frozen.s[2].bank().modes(); ++n)
    CHECK(frozen.s[2].bank().velocity(n) == before[static_cast<std::size_t>(n)]);
  CHECK(frozen.s[2].bank().flow_free(2) == 0.0);
  for (const int i : {0, 1, 3, 4, 5})
    for (int n = 0; n < frozen.s[i].bank().modes(); ++n)
      CHECK(same_bits(frozen.s[i].bank().velocity(n), free_ref.s[i].bank().velocity(n)));
}

}  // namespace

TEST_CASE("an asleep segment is skipped and wakes on an effort, as a sleeping bank does", "[layout][sleep]") {
  check_asleep_segments<double>();
  check_asleep_segments<float>();
}

namespace {

// ------------------------------------------------------------------ non-finite efforts

/// Which strings the board hosts: all four, or strings 0 and 2 only, strings 1 and 3 being
/// added with add_string's default host (-1: a fixed boundary). A string with no host has a
/// zero boundary velocity change, so its beta effort stays finite whatever its external
/// efforts are: a non-finite external effort reaches its fused pass through x alone.
enum class Hosts { all, even };

/// A 4-port board and four strings (on the board as `hosts` says) with `interior` interior
/// ports each (P = interior + 1 ports: one and two run the fused pass, three and four the two
/// passes), with 13, 19, 21 and 30 modes, so every segment is padded.
template <class T>
void build_board(Scene<T>& sc, Storage storage, int interior, Hosts hosts = Hosts::all) {
  const double fs = sc.fs;
  sc.banks.push_back(std::make_unique<bdsmtest::OwnedBank<T>>(12, 4, fs));
  fill_bank(sc.banks[0]->bank, 70.0, 12.0, 0.3, fs, 0.13);
  const int modes[4] = {13, 19, 21, 30};
  std::vector<StringPlan> plans;
  for (int s = 0; s < 4; ++s)
    plans.push_back({interior, string_at(110.0 * (1.0 + 0.37 * s), modes[s]), 0, s,
                     s % 2 == 1 ? std::sqrt(0.1) : 1.0, 0});
  sc.build_strings(plans, {0, 1, 2, 3}, storage, 1);
  for (int s = 0; s < 4; ++s) REQUIRE(sc.strings[static_cast<std::size_t>(s)]->bank().modes() == modes[s]);
  typename bdsm::Cluster<T>::Capacity cap{
      .banks = 1, .strings = 4, .ports = 16, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 4};
  sc.oc = std::make_unique<bdsmtest::OwnedCluster<T>>(cap, fs);
  bdsm::Cluster<T>& cl = sc.cl();
  if (storage == Storage::layout_per_bank) cl.set_string_runs(false);
  REQUIRE(cl.add_bank(&sc.banks[0]->bank) == 0);
  for (int s = 0; s < 4; ++s) {
    bdsm::CBString<T>* const str = sc.strings[static_cast<std::size_t>(s)].get();
    if (hosts == Hosts::all || s % 2 == 0)
      REQUIRE(cl.add_string(str, 0, s, plans[static_cast<std::size_t>(s)].weight) == s);
    else
      REQUIRE(cl.add_string(str) == s);  // no host
  }
  REQUIRE(cl.prepare() == bdsm::Status::ok);
}

/// How a scene is brought back to rest: every bank cleared, or every mode set to rest one by
/// one (ModalBank::set_state); then the strings' boundaries reset and synced.
enum class Reset { clear, set_state };

template <class T>
void reset_scene(Scene<T>& sc, Reset how) {
  std::vector<bdsm::ModalBank<T>*> banks;
  for (auto& b : sc.banks) banks.push_back(&b->bank);
  for (auto& s : sc.strings) banks.push_back(&s->bank());
  for (bdsm::ModalBank<T>* b : banks) {
    if (how == Reset::clear) {
      b->clear();
    } else {
      for (int n = 0; n < b->modes(); ++n) b->set_state(n, 0.0, 0.0);
    }
  }
  for (auto& s : sc.strings) s->reset_boundary();
  sc.cl().sync_boundaries();
}

/// Bitwise equality of two snapshots, except that NaNs agree whatever their payloads.
bool same_bits_or_nan(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same_bits(a[i], b[i]) && !(std::isnan(a[i]) && std::isnan(b[i]))) return false;
  return true;
}

/// One non-finite effort (`bad`, on string 1's last interior port or on the board) at
/// bad_step, a reset 50 steps later, then 250 steps of finite pulses, audited every 5th step,
/// in the three storages. Before the effort and after the reset every snapshot must agree bit
/// for bit; in between, bit for bit or both NaN (the run path takes the bank's form on such a
/// step, so it has inf where the bank has inf).
template <class T>
void check_nonfinite(Hosts hosts, int interior, double bad, bool on_string, Reset how, int bad_step) {
  Scene<T> arena, runs, per_bank;
  build_board(arena, Storage::arena, interior, hosts);
  build_board(runs, Storage::layout, interior, hosts);
  build_board(per_bank, Storage::layout_per_bank, interior, hosts);
  REQUIRE(runs.cl().string_runs() == 1);
  const int reset_step = bad_step + 50;
  long exact_diff = -1;   // first step at which an exact comparison failed
  long nonfin_diff = -1;  // first step in the non-finite phase at which the classes differed
  bool went_nonfinite = false;
  for (int k = 0; k < reset_step + 250; ++k) {
    for (Scene<T>* sc : {&arena, &runs, &per_bank}) {
      bdsm::Cluster<T>& cl = sc->cl();
      if (interior > 0 && k % 37 == 1) cl.external_string_effort(k % 4, 0, 0.3);
      if (k % 53 == 7) cl.external_bank_effort(0, k % 4, 0.05);
      if (k == bad_step) {
        if (on_string)
          cl.external_string_effort(1, interior - 1, bad);
        else
          cl.external_bank_effort(0, 2, bad);
      }
      if (k == reset_step) reset_scene(*sc, how);
      if (k % 5 == 0)
        cl.template step<true>();
      else
        cl.template step<false>();
    }
    const std::vector<double> ref = arena.snapshot();
    const bool exact = k < bad_step || k >= reset_step;
    if (k == reset_step - 1)
      went_nonfinite = std::any_of(ref.begin(), ref.end(), [](double x) { return !std::isfinite(x); });
    for (const Scene<T>* other : {&runs, &per_bank}) {
      const std::vector<double> x = other->snapshot();
      if (exact && exact_diff < 0 && first_difference(ref, x) >= 0) exact_diff = k;
      if (!exact && nonfin_diff < 0 && !same_bits_or_nan(ref, x)) nonfin_diff = k;
    }
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << (hosts == Hosts::all ? ", every string hosted" : ", strings 1 and 3 without a host")
       << ", interior ports " << interior << ", effort " << bad
       << (on_string ? " on string 1" : " on the board") << ", reset by "
       << (how == Reset::clear ? "clear()" : "set_state()") << ", at step " << bad_step
       << ": first exact difference at step " << exact_diff << ", first non-finite-phase difference at step "
       << nonfin_diff);
  CHECK(exact_diff == -1);
  CHECK(nonfin_diff == -1);
  // The effort did make the scene non-finite where it is non-finite as T.
  CHECK(went_nonfinite == !std::isfinite(static_cast<T>(bad)));
}

}  // namespace

TEST_CASE(
    "a non-finite effort leaves no trace in a layout string's padding: after a reset the run path matches",
    "[layout][nonfinite]") {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  const double bad[] = {nan, inf, -inf, 1e39};  // 1e39: finite as a double, inf once cast to float
  // Hosts::even puts the string effort on a string with no host, where only the external
  // efforts carry it: the case for which the fused pass checks x as well as e.
  for (const Hosts hosts : {Hosts::all, Hosts::even})
    for (int interior = 0; interior <= 3; ++interior)
      for (const double b : bad)
        for (const bool on_string : {false, true}) {
          if (on_string && interior == 0) continue;  // one-port strings: beta only, reached through the board
          for (const Reset how : {Reset::clear, Reset::set_state})
            for (const int bad_step : {100, 101}) {  // an audited step (100) or not (101)
              check_nonfinite<float>(hosts, interior, b, on_string, how, bad_step);
              check_nonfinite<double>(hosts, interior, b, on_string, how, bad_step);
            }
        }
}

namespace {

// ------------------------------------------------------------------ flush-to-zero

/// Equality of two snapshots up to the sign of zero: bit for bit, except that +0.0 and -0.0
/// agree. The first index where they differ, or -1.
long first_difference_but_zero_sign(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return 0;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (!same_bits(a[i], b[i]) && !(a[i] == 0.0 && b[i] == 0.0)) return static_cast<long>(i);
  return -1;
}

/// Every mode of every bank (board and strings) set to a state of size `scale` (subnormal in
/// T for the smaller scales), the boundaries synced, then 600 steps with pulses of that size,
/// with flush-to-zero on or off. With it off the three storages must agree bit for bit on these
/// scenes (with IEEE subnormals only a fused product below half the smallest subnormal makes a lane
/// -0.0: string_layout.hpp, "Zero signs", and the padding test above); with it on, up to the sign
/// of zero (a lane sum flushed to -0.0 becomes +0.0 when an inert slot of the run path's padding
/// adds its +0.0). Returns the number of steps on which
/// the run path differed from the arena strings only in the sign of a zero.
template <class T>
int check_flush(int interior, double scale, bool ftz) {
  Scene<T> arena, runs, per_bank;
  build_board(arena, Storage::arena, interior);
  build_board(runs, Storage::layout, interior);
  build_board(per_bank, Storage::layout_per_bank, interior);
  bool subnormal = false;  // the scene starts with subnormal states in T
  for (Scene<T>* sc : {&arena, &runs, &per_bank}) {
    std::vector<bdsm::ModalBank<T>*> banks;
    for (auto& b : sc->banks) banks.push_back(&b->bank);
    for (auto& str : sc->strings) banks.push_back(&str->bank());
    for (bdsm::ModalBank<T>* b : banks)
      for (int n = 0; n < b->modes(); ++n) {
        const double q = scale * (n + 1) * ((n % 3) - 1.0);
        b->set_state(n, q, -scale * 3.0 * (n + 2) * (n % 2 == 1 ? 1.0 : -1.0));
        subnormal = subnormal || std::fpclassify(static_cast<T>(q)) == FP_SUBNORMAL;
      }
    sc->cl().sync_boundaries();
  }
  long exact_diff = -1, sign_diff = -1;
  int sign_only_steps = 0;
  {
    std::unique_ptr<bdsm::DenormalGuard> guard;
    if (ftz) guard = std::make_unique<bdsm::DenormalGuard>();
    if (bdsm::DenormalGuard::active() != ftz) {
      WARN("flush-to-zero cannot be " << (ftz ? "set" : "cleared") << " on this target: scenario skipped");
      return 0;
    }
    for (int k = 0; k < 600; ++k) {
      for (Scene<T>* sc : {&arena, &runs, &per_bank}) {
        bdsm::Cluster<T>& cl = sc->cl();
        if (interior > 0 && k % 41 == 3) cl.external_string_effort(k % 4, 0, scale * 10.0);
        if (k % 59 == 7) cl.external_bank_effort(0, k % 4, -scale * 5.0);
        cl.template step<false>();
      }
      const std::vector<double> ref = arena.snapshot();
      bool sign_only = false;
      for (const Scene<T>* other : {&runs, &per_bank}) {
        const std::vector<double> x = other->snapshot();
        const bool bits = first_difference(ref, x) < 0;
        const bool values = first_difference_but_zero_sign(ref, x) < 0;
        if (!bits && exact_diff < 0) exact_diff = k;
        if (!values && sign_diff < 0) sign_diff = k;
        sign_only = sign_only || (!bits && values);
      }
      sign_only_steps += sign_only ? 1 : 0;
    }
  }
  INFO((sizeof(T) == 4 ? "float" : "double")
       << ", interior ports " << interior << ", scale " << scale << ", flush-to-zero " << (ftz ? "on" : "off")
       << ": first bitwise difference at step " << exact_diff
       << ", first difference beyond the sign of zero at step " << sign_diff);
  if (!ftz) CHECK(exact_diff == -1);
  CHECK(sign_diff == -1);
  if (scale < static_cast<double>(std::numeric_limits<T>::min())) CHECK(subnormal);
  return sign_only_steps;
}

}  // namespace

TEST_CASE("under flush-to-zero the run path matches the per-bank path up to the sign of zero",
          "[layout][ftz]") {
  int sign_only = 0;
  for (const int interior : {0, 1, 3})
    for (const bool ftz : {false, true}) {
      for (const double scale : {1e-30, 1e-39, 1e-42}) sign_only += check_flush<float>(interior, scale, ftz);
      for (const double scale : {1e-300, 1e-309, 1e-311})
        sign_only += check_flush<double>(interior, scale, ftz);
    }
  WARN("steps on which the run path differed only in the sign of a zero: " << sign_only);
}

// ---- A layout string's own bank in blocks: an arena bank's steps, zero signs included ----------

namespace {

/// Every mode's position and velocity and every port's free and end flows, as doubles.
template <class T>
std::vector<double> bank_snapshot(const bdsm::ModalBank<T>& b) {
  std::vector<double> out;
  for (int k = 0; k < b.modes(); ++k) {
    out.push_back(b.position(k));
    out.push_back(b.velocity(k));
  }
  for (int a = 0; a < b.ports(); ++a) {
    out.push_back(b.flow_free(a));
    out.push_back(b.flow_end(a));
  }
  return out;
}

/// The bank kernels' scalar tail takes the last n % L modes (L = 8 for one or two ports, 4 for
/// three or four), and the compiler vectorizes some of its iterations. A layout string's bank runs
/// its blocked kernels' tail on the modes of its last block, the same loop, so it must store the
/// same bits as an arena bank, at every tail length: here from states of zeros of both signs in
/// every combination (q = +0, v = -0 gives an exactly zero increment from a zero product and a zero
/// addend of opposite signs), small values, subnormals and ordinary values, through direct bank
/// calls (free_pass and apply, without and with efforts), each step compared bit for bit. Such an
/// increment is +0 in every mode, vector or scalar, in every build (mode_kernels.hpp, "Signs"; the
/// scalar kernels' -fmadd had stored -0 where the compiler kept the negation and +0 where it folded
/// it).
template <class T>
void check_bank_tails(bool ftz, long& compared, long& minus_zero, long& plus_zero) {
  INFO((sizeof(T) == 4 ? "float" : "double") << (ftz ? ", flush-to-zero" : ", IEEE subnormals"));
  const double fs = 48000.0;
  const T sub = std::numeric_limits<T>::denorm_min() * T(5);
  for (int P = 1; P <= 4; ++P) {
    const int L = static_cast<int>(bdsm::ModalBank<T>::block_modes(P));
    for (int n = 1; n <= 3 * L; ++n) {
      INFO("ports " << P << ", modes " << n);
      typename bdsm::StringLayout<T>::Capacity cap{1, n, 4};
      bdsm::HeapArena la(bdsm::StringLayout<T>::required_bytes(cap));
      bdsm::StringLayout<T> layout;
      REQUIRE(layout.init(la, cap) == bdsm::Status::ok);
      bdsm::CBString<T> blocked;
      bdsm::CBString<T> arena_string;
      bdsm::HeapArena aa(bdsm::CBString<T>::required_bytes(n, P - 1));
      REQUIRE(blocked.init(layout, n, P - 1, fs) == bdsm::Status::ok);
      REQUIRE(arena_string.init(aa, n, P - 1, fs) == bdsm::Status::ok);
      const bdsm::StringPhysics sp = string_at(110.0, n);
      REQUIRE(bdsm::string_mode_count(sp, fs) == n);
      std::vector<double> pos;
      for (int k = 0; k < P - 1; ++k) pos.push_back(0.11 + 0.21 * k);
      REQUIRE(bdsm::configure_cb_string(blocked, sp, pos) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(arena_string, sp, pos) == bdsm::Status::ok);
      bdsm::ModalBank<T>& b = blocked.bank();
      bdsm::ModalBank<T>& a = arena_string.bank();
      for (int step = 0; step < 8; ++step) {
        // The state: step 0 (+0, -0) in every mode; then every sign combination, small values and
        // subnormals by mode, shifted each step.
        for (int k = 0; k < n; ++k) {
          const int c = step == 0 ? 0 : (k + step) % 7;
          const double q = c == 0 || c == 2   ? 0.0
                           : c == 1 || c == 3 ? -0.0
                           : c == 4           ? static_cast<double>(sub)
                                              : 1e-4;
          const double v = c == 0 || c == 1   ? -0.0
                           : c == 2 || c == 3 ? 0.0
                           : c == 5           ? -static_cast<double>(sub)
                                              : -3e-3;
          a.set_state(k, q, v);
          b.set_state(k, q, v);
        }
        double ext[4] = {};
        double eff[4] = {};
        if (step % 3 == 2) ext[0] = 1e-3;
        if (step % 4 == 3) eff[P - 1] = -2e-3;
        const bool any_ext = step % 3 == 2;
        const bool any_eff = step % 4 == 3;
        for (int sub_step = 0; sub_step < 2; ++sub_step) {
          a.free_pass(any_ext ? ext : nullptr);
          b.free_pass(any_ext ? ext : nullptr);
          a.apply(any_eff ? eff : nullptr);
          b.apply(any_eff ? eff : nullptr);
          const std::vector<double> sa = bank_snapshot(a);
          const std::vector<double> sb = bank_snapshot(b);
          INFO("step " << step << "." << sub_step << ", first difference at " << first_difference(sa, sb));
          CHECK(first_difference(sa, sb) == -1);
          ++compared;
          if (step == 0 && sub_step == 0 && !any_ext && !any_eff) {
            for (int k = 0; k < n; ++k) {
              const double v = a.velocity(k);
              if (v == 0.0) (std::signbit(v) ? minus_zero : plus_zero) += 1;
            }
          }
        }
      }
    }
  }
}

}  // namespace

TEST_CASE("a layout string's own bank steps as an arena bank's at every tail length, zero signs included",
          "[layout][blocks]") {
  long compared = 0, minus_zero = 0, plus_zero = 0;
  SECTION("IEEE subnormals") {
    check_bank_tails<double>(false, compared, minus_zero, plus_zero);
    check_bank_tails<float>(false, compared, minus_zero, plus_zero);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_bank_tails<double>(true, compared, minus_zero, plus_zero);
    check_bank_tails<float>(true, compared, minus_zero, plus_zero);
  }
  // From (+0, -0) the first step's velocities show each mode's stored increment: +0 in every mode
  // (-0 + +0), whichever loop and backend ran it.
  INFO(compared << " steps compared; after the first step from (+0, -0): " << minus_zero << " velocities -0, "
                << plus_zero << " +0");
  CHECK(compared > 0);
  CHECK(minus_zero == 0);
  CHECK(plus_zero > 0);
}

namespace {

/// A value of every class the sums meet: ordinary values of both signs and wide range, zeros of
/// both signs, subnormals, the extremes, and rarely an infinity or NaN.
double special_value(std::mt19937_64& rng, double tiny, double huge) {
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  switch (rng() % 12) {
    case 0:
      return 0.0;
    case 1:
      return -0.0;
    case 2:
      return u(rng) * tiny * 64.0;  // subnormal in T
    case 3:
      return u(rng) * huge;
    case 4:
      return rng() % 32 == 0 ? (rng() % 2 ? 1.0 : -1.0) * std::numeric_limits<double>::infinity() : 1.0;
    case 5:
      return rng() % 64 == 0 ? std::numeric_limits<double>::quiet_NaN() : -1.0;
    default:
      return u(rng) * std::ldexp(1.0, static_cast<int>(rng() % 40) - 20);
  }
}

/// Bitwise equality, or both NaN (ADR-0003 2.1: a NaN is compared as a NaN).
bool same_value_bits(double a, double b) { return (std::isnan(a) && std::isnan(b)) || same_bits(a, b); }

/// The blocked forms of decision 3 (2026-12-13, docs/PROGRESS.md, P5b's question 9) on a layout
/// string's bank, against an arena string's: ModalBank::with_mode_runs, with_modes' blocked form
/// (each block's modes as one run, read from the run's first element), and column_dot, which
/// recompute_flows takes on strided columns (each lane vector read as two halves of four). From
/// the same weights, coefficients and states, values of every class among them, a segment's Y0
/// (prepare(): sums in mode order through with_mode_runs) and its flows (recompute_flows, after
/// prepare() and after a set_state: column_dot against simd::dot) must hold an arena bank's bits,
/// a NaN compared as a NaN; and a sum through with_mode_runs over any first m modes must visit
/// them in with_modes' order, in runs that start a block and lie in it, and hold the bits of the
/// same sum through with_modes (AnyModes on the blocks) and through an arena bank's single run. On
/// segments of one to four ports (blocks of 8 modes for one or two, 4 for three or four) and every
/// mode count mod 8, up to three lane vectors.
template <class T>
void check_blocked_forms(bool ftz, long& compared, long& differ) {
  INFO((sizeof(T) == 4 ? "float" : "double") << (ftz ? ", flush-to-zero" : ", IEEE subnormals"));
  const double fs = 48000.0;
  const double tiny = static_cast<double>(std::numeric_limits<T>::denorm_min());
  const double huge = 0.5 * static_cast<double>(std::numeric_limits<T>::max());
  std::mt19937_64 rng(0x5b10c3dull + sizeof(T) + (ftz ? 1u : 0u));
  for (int P = 1; P <= 4; ++P) {
    const std::size_t L = bdsm::ModalBank<T>::block_modes(P);
    for (int n = 1; n <= 24; ++n) {
      INFO("ports " << P << ", modes " << n);
      typename bdsm::StringLayout<T>::Capacity cap{1, n, 4};
      bdsm::HeapArena la(bdsm::StringLayout<T>::required_bytes(cap));
      bdsm::StringLayout<T> layout;
      REQUIRE(layout.init(la, cap) == bdsm::Status::ok);
      bdsm::CBString<T> blocked;
      bdsm::CBString<T> arena_string;
      bdsm::HeapArena aa(bdsm::CBString<T>::required_bytes(n, P - 1));
      REQUIRE(blocked.init(layout, n, P - 1, fs) == bdsm::Status::ok);
      REQUIRE(arena_string.init(aa, n, P - 1, fs) == bdsm::Status::ok);
      bdsm::ModalBank<T>& b = blocked.bank();
      bdsm::ModalBank<T>& a = arena_string.bank();
      for (int trial = 0; trial < 3; ++trial) {
        for (int k = 0; k < n; ++k) {
          bdsm::ModeCoeffs c;
          c.y0 = special_value(rng, tiny, huge);
          c.mass = 1.0 + k;
          c.stiffness = 1e3 * (k + 1);
          a.set_mode(k, c);
          b.set_mode(k, c);
          for (int p = 0; p < P; ++p) {
            const double w = special_value(rng, tiny, huge);
            a.set_weight(p, k, w);
            b.set_weight(p, k, w);
          }
          const double q = special_value(rng, tiny, huge);
          const double v = special_value(rng, tiny, huge);
          a.set_state(k, q, v);
          b.set_state(k, q, v);
        }
        a.prepare();
        b.prepare();
        // Y0 and the flows prepare() recomputed; then the flows of a set_state.
        for (int p = 0; p < P; ++p) {
          for (int r = 0; r < P; ++r) differ += same_value_bits(a.Y0(p, r), b.Y0(p, r)) ? 0 : 1;
          differ +=
              same_value_bits(a.flow_end(p), b.flow_end(p)) && same_value_bits(a.flow_now(p), b.flow_now(p))
                  ? 0
                  : 1;
        }
        const int k = static_cast<int>(rng() % static_cast<unsigned>(n));
        const double q = special_value(rng, tiny, huge);
        const double v = special_value(rng, tiny, huge);
        a.set_state(k, q, v);
        b.set_state(k, q, v);
        for (int p = 0; p < P; ++p)
          differ +=
              same_value_bits(a.flow_end(p), b.flow_end(p)) && same_value_bits(a.flow_now(p), b.flow_now(p))
                  ? 0
                  : 1;
        // with_mode_runs over the first m modes, against with_modes and the arena bank's one run.
        for (int m = 0; m <= n; ++m) {
          const auto M = static_cast<std::size_t>(m);
          double s_runs = 0.0;
          double s_any = 0.0;
          double s_arena = 0.0;
          std::size_t next = 0;
          bool in_blocks = true;
          b.with_mode_runs(M, [&](auto acc, std::size_t i0, std::size_t i1) {
            in_blocks = in_blocks && i0 == next && i0 % L == 0 && i0 < i1 && i1 - i0 <= L;
            next = i1;
            for (std::size_t i = i0; i < i1; ++i)
              s_runs = bdsm::fmadd(b.position(static_cast<int>(i), acc), b.velocity(static_cast<int>(i), acc),
                                   s_runs);
          });
          b.with_modes([&](auto acc) {
            for (std::size_t i = 0; i < M; ++i)
              s_any = bdsm::fmadd(b.position(static_cast<int>(i), acc), b.velocity(static_cast<int>(i), acc),
                                  s_any);
          });
          int arena_runs = 0;
          a.with_mode_runs(M, [&](auto acc, std::size_t i0, std::size_t i1) {
            arena_runs += i0 == 0 && i1 == M ? 1 : 100;
            for (std::size_t i = i0; i < i1; ++i)
              s_arena = bdsm::fmadd(a.position(static_cast<int>(i), acc),
                                    a.velocity(static_cast<int>(i), acc), s_arena);
          });
          differ += in_blocks && next == M && arena_runs == 1 && same_value_bits(s_runs, s_any) &&
                            same_value_bits(s_runs, s_arena)
                        ? 0
                        : 1;
        }
        ++compared;
      }
    }
  }
}

}  // namespace

TEST_CASE(
    "the blocked forms give the contiguous forms' bits on segments of every port count and mode count mod 8",
    "[layout][blocks]") {
  long compared = 0;
  long differ = 0;
  SECTION("IEEE subnormals") {
    check_blocked_forms<double>(false, compared, differ);
    check_blocked_forms<float>(false, compared, differ);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_blocked_forms<double>(true, compared, differ);
    check_blocked_forms<float>(true, compared, differ);
  }
  INFO(compared << " configurations compared, " << differ << " differences");
  CHECK(compared == 2 * 4 * 24 * 3);
  CHECK(differ == 0);
}
