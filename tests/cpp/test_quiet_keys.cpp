// The quiet path of the sub-stepped keys (core/include/bdsm/junctions/cluster_quiet.hpp and
// substep_quiet.hpp; ADR-0003 4.4, the serial path made smaller exactly): a key whose contacts provably
// cannot close takes a shorter host step and gives the same bits.
//
// The path in whole pianos of random keys, on against off, is test_live_set.cpp's, whose scenes hold keys of
// both kinds, and T21's, whose reference has it off. Here is what those cannot show by themselves:
//
//   the pass      quiet_idle against the idle passes it repeats (substep_idle.hpp), on made-up states and
//                 tables: one string or two twins, every K, 1 to 25 modes, contiguous columns and a layout's
//                 blocks, random, signed-zero, subnormal and non-finite values, IEEE and flush-to-zero, and
//                 its instantiation on the SIMD layer's scalar reference types; that a pass writes q and v of
//                 its modes and nothing else; and the energy a quiet key forms when it is asked for one.
//   left behind   one key beside its double with the path off: after every step the flows, rates and energies
//                 that a quiet step leaves out read as the double's do, through every call a client has, and
//                 after the calls that are no step; and so while the thread takes and drops flush-to-zero
//                 between two steps, with the strings' states among the smallest numbers, or rounds another
//                 way.
//   the bound     a certified key on a row shaken as hard as the certificate allows, under a damper that
//                 jumps: at every flow the idle path asks its predicate about, the predicate's rate is at
//                 most what the certificate allows for, and the predicate says no.
//   who may       what a quiet key asks of its parts, and what keeps one from ever being quiet; a fast
//                 cluster that its host gives back in the middle of a quiet spell goes on by itself as if it
//                 had not been quiet.
//
// The mutants M27a (a certificate that forgets the jumps to come), M27b (a contact's floor not looked at) and
// M28 (a relation formed ahead stands over a damper's commit) are built from this file
// (tests/cpp/CMakeLists.txt): each must fail the cases tagged with its name (scripts/mutants/run.sh).

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/junctions/substep_idle.hpp"
#include "bdsm/junctions/substep_quiet.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "retune_util.hpp"

namespace bdsm {
/// What the certificate's test reads of it: the compression each contact must stay below ...
struct SubstepTestAccess {
  /// Contact c's floor in group g [m].
  [[nodiscard]] static double floor(const SubstepGroup<double>& g, int c) { return g.floor_[c]; }
};
/// ... and the margin its rates are kept by.
struct ClusterTestAccess {
  static constexpr double kMargin = Cluster<double>::kLiveMargin;
};
}  // namespace bdsm

namespace {

namespace sd = bdsm::substep_detail;
using bdsm::Status;

constexpr double kFs = 48000.0;

/// The same bits, or both NaN.
bool same(double a, double b) {
  return (std::isnan(a) && std::isnan(b)) ||
         std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// ===========================================================================================================
// The pass against the idle passes
// ===========================================================================================================

/// What a case's values are drawn from.
enum class Kind { moderate, zeros, subnormal, specials };
constexpr std::array<Kind, 4> kKinds{Kind::moderate, Kind::zeros, Kind::subnormal, Kind::specials};

class Gen {
 public:
  explicit Gen(std::uint64_t seed) : rng_(seed) {}
  double u() { return std::uniform_real_distribution<double>(-1.0, 1.0)(rng_); }
  int below(int n) { return static_cast<int>(rng_() % static_cast<std::uint64_t>(n)); }
  /// A value of kind `kind`, of about `s`.
  double of(Kind kind, double s) {
    if (kind == Kind::zeros && below(3) != 0) return below(2) != 0 ? 0.0 : -0.0;
    if (kind == Kind::subnormal && below(2) != 0) return std::ldexp(u(), -500 - below(570));
    if (kind == Kind::specials && below(300) == 0)
      return below(3) == 0 ? std::numeric_limits<double>::quiet_NaN()
                           : std::copysign(std::numeric_limits<double>::infinity(), u());
    return s * u();
  }

 private:
  std::mt19937_64 rng_;
};

/// Two strings' states on one set of tables: as the idle passes read them (contiguous, one column after
/// another) and as the quiet pass does (its blocks).
struct Twins {
  std::size_t n = 0;
  int K = 0;
  double h = 0.0;
  std::vector<double> c, aqq, aqv, avq, avv, w, fa, fb, uq, uv, phq, phv, mass, stiff;
  std::vector<double> blocks;
  std::vector<double> q[2], v[2];
  double dv[2] = {};
  double e[2][sd::kQuietMaxSteps] = {};

  Twins(Gen& g, Kind kind, std::size_t modes, int steps) : n(modes), K(steps) {
    const auto nk = n * static_cast<std::size_t>(K);
    std::vector<double> mc(n);
    h = std::fabs(g.of(Kind::moderate, 1e-5));
    for (std::vector<double>* a : {&c, &aqq, &aqv, &avq, &avv, &w, &mc}) {
      a->resize(n);
      for (double& x : *a) x = g.of(kind, 1.0);
    }
    for (std::vector<double>* a : {&uq, &uv, &phq, &phv}) {
      a->resize(nk);
      for (double& x : *a) x = g.of(kind, 1e-2);
    }
    // The columns the quiet pass forms from others are what the group's tables made them (substep_tables,
    // substep_dash_constants): fa = m c (A_vv - 1), fb = m c A_vq, and the last U_j's q part h times its v
    // part.
    for (std::size_t i = 0; i < n; ++i) {
      fa.push_back(mc[i] * (avv[i] - 1.0));
      fb.push_back(mc[i] * avq[i]);
      if (K > 0) uq[nk - n + i] = uv[nk - n + i] * h;
      mass.push_back(std::fabs(g.of(Kind::moderate, 1e-3)));
      stiff.push_back(std::fabs(g.of(Kind::moderate, 1e3)));
    }
    const bool dash = K > 0;
    constexpr auto L = static_cast<std::size_t>(sd::kIdleLanes);
    const std::size_t stride = sd::quiet_stride(K, dash);
    blocks.assign(sd::quiet_doubles(n, K, dash), 0.0);
    for (std::size_t i = 0; i < n; ++i) {
      const auto put = [&](int col, double x) {
        blocks[i / L * stride + static_cast<std::size_t>(col) * L + i % L] = x;
      };
      put(sd::kQuietC, c[i]);
      put(sd::kQuietAqq, aqq[i]);
      put(sd::kQuietAqv, aqv[i]);
      put(sd::kQuietAvq, avq[i]);
      put(sd::kQuietAvv, avv[i]);
      put(sd::kQuietMc, mc[i]);
      put(sd::kQuietW, w[i]);
      for (int j = 0; j < K; ++j) {
        const std::size_t r = static_cast<std::size_t>(j) * n + i;
        put(sd::quiet_phq(j), phq[r]);
        put(sd::quiet_phv(j), phv[r]);
        put(sd::quiet_uv(K, j), uv[r]);
        if (j + 1 < K) put(sd::quiet_uq(K, j), uq[r]);
      }
    }
    for (int s = 0; s < 2; ++s) {
      for (std::size_t i = 0; i < n; ++i) {
        q[s].push_back(g.of(kind, 1e-5));
        v[s].push_back(g.of(kind, 1e-2));
      }
      dv[s] = g.of(kind, 1e-3);
      for (int j = 0; j < K; ++j) e[s][j] = g.of(kind, 10.0);
    }
  }
};

/// One string's state after a host step, and its sums.
struct After {
  std::vector<double> q, v;
  double x = 0.0, dy = 0.0, e2 = 0.0;
  double p[sd::kQuietMaxSteps] = {};
};

/// String s of t through the idle pass that a step without the quiet path takes, and the lifted relation's
/// sum as that step forms it (Cluster::substep_idle_relation).
After by_idle_pass(const Twins& t, int s) {
  After a{t.q[s], t.v[s]};
  sd::IdleRow<double> r;
  r.n = t.n;
  r.q = a.q.data();
  r.v = a.v.data();
  r.mass = t.mass.data();
  r.stiff = t.stiff.data();
  r.w[0] = t.w.data();
  r.c = t.c.data();
  r.aqq = t.aqq.data();
  r.aqv = t.aqv.data();
  r.avq = t.avq.data();
  r.avv = t.avv.data();
  r.fa = t.fa.data();
  r.fb = t.fb.data();
  r.uq = t.uq.data();
  r.uv = t.uv.data();
  r.phq = t.phq.data();
  r.phv = t.phv.data();
  if (t.K > 0) {
    sd::IdleSums sums;
    sd::fused_idle_pk<double, false>(1, t.K, r, t.dv[s], t.e[s], sums);
    a.x = sums.x;
    a.dy = sums.dy[0];
    a.e2 = sums.e2;
    for (int j = 0; j < t.K; ++j) a.p[j] = sums.p[j];
  } else {
    sd::LiftedSums sums;
    sd::lifted_idle_p<double, false>(1, r, t.dv[s], sums);
    a.dy = sums.dy[0];
    a.e2 = sums.e2;
    for (std::size_t i = 0; i < t.n; ++i)
      a.x = bdsm::fmadd(t.fa[i], a.v[i], bdsm::fmadd(t.fb[i], a.q[i], a.x));
  }
  return a;
}

/// quiet_idle on the scalar reference types, dispatched as quiet_idle_k dispatches the native ones.
template <int KD, class A>
void ref_pass(int strings, int K, const sd::QuietRow& r, sd::QuietSums* out, A addr) {
  if constexpr (KD <= sd::kQuietMaxSteps) {
    if (K != KD) return ref_pass<KD + 1>(strings, K, r, out, addr);
    if (strings == 2)
      sd::quiet_idle<KD, 2, A, true>(r.n, r.stride, r.blocks, r.h, r.q[0], r.v[0], r.q[1], r.v[1], r.dv, r.e,
                                     out, addr);
    else
      sd::quiet_idle<KD, 1, A, true>(r.n, r.stride, r.blocks, r.h, r.q[0], r.v[0], nullptr, nullptr, r.dv,
                                     r.e, out, addr);
  }
}

/// The strings [first, first + strings) of t through the quiet pass, their states in blocks of `chunk` modes
/// `gap` elements apart (0: contiguous), inside a buffer of sentinels. `wrote_only_modes` tells whether every
/// sentinel is still there.
std::array<After, 2> by_quiet_pass(const Twins& t, int first, int strings, std::size_t chunk, std::size_t gap,
                                   bool ref, bool& wrote_only_modes) {
  const bdsm::ModeOffsets at{gap, chunk == 8 ? 3U : 2U};
  const auto offset = [&](std::size_t i) { return gap == 0 ? i : at(i); };
  const std::size_t room = offset(t.n + chunk) + chunk;
  const auto sentinel = [](std::size_t i) { return -1e300 - 1e285 * static_cast<double>(i); };
  std::vector<double> mem[4];
  sd::QuietRow row;
  row.n = t.n;
  row.stride = sd::quiet_stride(t.K, t.K > 0);
  row.blocks = t.blocks.data();
  row.h = t.h;
  for (int k = 0; k < strings; ++k) {
    const int s = first + k;
    for (int which = 0; which < 2; ++which) {
      std::vector<double>& m = mem[2 * k + which];
      m.resize(room);
      for (std::size_t i = 0; i < room; ++i) m[i] = sentinel(i);
      for (std::size_t i = 0; i < t.n; ++i) m[offset(i)] = which == 0 ? t.q[s][i] : t.v[s][i];
    }
    row.q[k] = mem[2 * k].data();
    row.v[k] = mem[2 * k + 1].data();
    row.dv[k] = t.dv[s];
    for (int j = 0; j < t.K; ++j) row.e[k][j] = t.e[s][j];
  }
  sd::QuietSums sums[2];
  if (gap == 0)
    ref ? ref_pass<0>(strings, t.K, row, sums, bdsm::kernels::Contig{})
        : sd::quiet_idle_k(strings, t.K, row, sums);
  else
    ref ? ref_pass<0>(strings, t.K, row, sums, at) : sd::quiet_idle_k(strings, t.K, row, sums, at);
  std::array<After, 2> out;
  for (int k = 0; k < strings; ++k) {
    After& a = out[static_cast<std::size_t>(k)];
    a.x = sums[k].x;
    a.dy = sums[k].dy;
    for (int j = 0; j < t.K; ++j) a.p[j] = sums[k].p[j];
    a.e2 = gap == 0 ? sd::quiet_energy2(t.K > 0, t.n, row.q[k], row.v[k], t.mass.data(), t.stiff.data())
                    : sd::quiet_energy2(t.K > 0, t.n, row.q[k], row.v[k], t.mass.data(), t.stiff.data(), at);
    for (int which = 0; which < 2; ++which) {
      std::vector<double>& m = mem[2 * k + which];
      for (std::size_t i = 0; i < t.n; ++i) {
        (which == 0 ? a.q : a.v).push_back(m[offset(i)]);
        m[offset(i)] = sentinel(offset(i));
      }
      for (std::size_t i = 0; i < room; ++i) wrote_only_modes = wrote_only_modes && m[i] == sentinel(i);
    }
  }
  return out;
}

/// The first number that differs, or "".
std::string difference(const After& a, const After& b, int K) {
  for (std::size_t i = 0; i < a.q.size(); ++i) {
    if (!same(a.q[i], b.q[i])) return "q" + std::to_string(i);
    if (!same(a.v[i], b.v[i])) return "v" + std::to_string(i);
  }
  if (!same(a.x, b.x)) return "x";
  if (!same(a.dy, b.dy)) return "dy";
  if (!same(a.e2, b.e2)) return "e2";
  for (int j = 0; j < K; ++j)
    if (!same(a.p[j], b.p[j])) return "p" + std::to_string(j);
  return "";
}

TEST_CASE("quiet pass: the idle passes' bits, one string or two", "[quiet][pass]") {
  int cases = 0;
  int wrong = 0;
  for (const bool ftz : {false, true}) {
    std::unique_ptr<bdsm::DenormalGuard> guard;
    if (ftz) guard = std::make_unique<bdsm::DenormalGuard>();
    Gen g(ftz ? 7 : 3);
    for (const Kind kind : kKinds)
      for (int K = 0; K <= sd::kQuietMaxSteps; ++K)
        for (std::size_t n = 1; n <= 25; ++n) {
          const Twins t(g, kind, n, K);
          const After want[2] = {by_idle_pass(t, 0), by_idle_pass(t, 1)};
          struct Form {
            int first, strings;
            std::size_t chunk, gap;
            bool ref;
          };
          for (const Form f : {Form{0, 2, 4, 0, false}, Form{0, 1, 4, 0, false}, Form{1, 1, 4, 0, false},
                               Form{0, 2, 4, 24, false}, Form{1, 1, 8, 48, false}, Form{0, 2, 8, 41, false},
                               Form{0, 2, 4, 0, true}, Form{1, 1, 8, 48, true}}) {
            bool clean = true;
            const std::array<After, 2> got =
                by_quiet_pass(t, f.first, f.strings, f.chunk, f.gap, f.ref, clean);
            ++cases;
            std::string at = clean ? "" : "an element that is no mode of it";
            for (int k = 0; k < f.strings && at.empty(); ++k)
              at = difference(want[f.first + k], got[static_cast<std::size_t>(k)], K);
            if (at.empty() || ++wrong > 5) continue;
            FAIL_CHECK("K = " << K << ", " << n << " modes, kind " << static_cast<int>(kind) << ", strings "
                              << f.strings << " from " << f.first << ", gap " << f.gap << ", ref " << f.ref
                              << (ftz ? ", flush-to-zero" : "") << ": " << at);
          }
        }
  }
  CHECK(wrong == 0);
  std::printf("[quiet] %d passes give the idle passes' bits\n", cases);
}

// ===========================================================================================================
// One key and its double
// ===========================================================================================================

/// How a key of these tests is made.
struct KeySpec {
  int K = 2;
  int unison = 1;
  double f0 = 900.0;
  int modes = 14;
  double gap = 2e-3;          ///< the hammer's, at rest [m]
  bool blocks = false;        ///< its strings on a StringLayout
  double c = 0.0;             ///< the dampers' c [kg/s]
  double board_kg = 0.05;     ///< the board's one mode
  double plane_detune = 0.0;  ///< the second plane's tension over the first's, less 1
  /// Changes the fast strings before they are prepared (and the contact rows' ports are fixed).
  std::function<void(int, bdsm::CBString<double>&)> edit;
  int contact_port = 0;  ///< the port of every string that its contact is on
  /// One contact more, between the hammer and this port of the first string's planes, whose others are on
  /// port 0 (0: none).
  int other_port = 0;
};

/// A sub-stepped key on a one-mode board, by hand: a hammer over one to three strings of two planes, each
/// with a contact port, a damper's port and one more.
class OneKey {
 public:
  explicit OneKey(const KeySpec& s) : spec(s), next_c(s.c), arena(std::size_t{1} << 21) {
    const double fs = s.K * kFs;
    const int n = 2 * s.unison;
    if (s.blocks && layout.init(arena, {n, n * s.modes, 4}) != Status::ok) return;
    bdsm::ModeCoeffs c;
    if (board.init(arena, 1, 1, kFs) != Status::ok || hammer.init(arena, 1, 1, fs) != Status::ok) return;
    if (bdsm::design_resonant_mode(120.0, 20.0, s.board_kg, kFs, c) != Status::ok) return;
    board.set_mode(0, c);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    if (bdsm::design_rigid_body(4e-3, fs, c) != Status::ok) return;
    hammer.set_mode(0, c);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    if (cl.init(arena,
                {.banks = 1,
                 .strings = n,
                 .ports = 1,
                 .contacts = 0,
                 .terms = 1,
                 .host_ports = 1,
                 .substep_groups = 1},
                kFs) != Status::ok ||
        fast.init(arena,
                  {.banks = 1,
                   .strings = n,
                   .ports = 3 * (s.unison + 1),
                   .contacts = s.unison + 1,
                   .terms = 3 * (s.unison + 1),
                   .host_ports = 0},
                  fs) != Status::ok ||
        group.init(arena, &fast, s.K, n * s.modes, n * s.modes) != Status::ok)
      return;
    const int host = cl.add_bank(&board);
    const int g = cl.add_substep_group(&group);
    const int ham = fast.add_bank(&hammer);
    for (int u = 0; u < s.unison; ++u) {
      bdsm::Term row[3] = {{fast.bank_port(ham, 0), 1.0}, {0, 0.0}, {0, 0.0}};
      for (int pol = 0; pol < 2; ++pol) {
        bdsm::CBString<double>& str = strings[static_cast<std::size_t>(2 * u + pol)];
        bdsm::StringPhysics& sp = physics[static_cast<std::size_t>(2 * u + pol)];
        sp.length_m = 0.4;
        sp.max_modes = s.modes;
        sp.tension_n = bdsm::string_tension_for_f0(sp, s.f0 * (1.0 + 1e-3 * u));
        if (pol == 1) sp.tension_n *= 1.0 + s.plane_detune;
        if ((s.blocks ? str.init(layout, s.modes, 3, fs) : str.init(arena, s.modes, 3, fs)) != Status::ok ||
            bdsm::configure_cb_string(str, sp, at) != Status::ok || str.set_dashpot_port(1) != Status::ok)
          return;
        if (s.edit) s.edit(2 * u + pol, str);
        if (str.prepare() != Status::ok || str.set_dashpot(s.c) != Status::ok) return;
        const int f = fast.add_string(&str);
        const int out = cl.add_substep_string(g, f, host, 0, pol == 0 ? 1.0 : 0.6);
        if (f < 0 || out < 0) return;
        row[1 + pol] = {fast.string_port(f, s.contact_port), pol == 0 ? -0.95 : -0.3};
      }
      if (fast.add_contact(row, bdsm::ContactLaw::from_reference(80.0, 1e-3, 2.5, 0.01)) != u) return;
    }
    if (s.other_port > 0) {
      const bdsm::Term row[3] = {{fast.bank_port(ham, 0), 1.0},
                                 {fast.string_port(0, s.other_port), -0.95},
                                 {fast.string_port(1, s.other_port), -0.3}};
      if (fast.add_contact(row, bdsm::ContactLaw::from_reference(80.0, 1e-3, 2.5, 0.01)) != s.unison) return;
    }
    cl.set_string_commit_hook(&OneKey::commit, this);
    if (cl.prepare() != Status::ok) return;
    for (int c2 = 0; c2 < fast.contacts(); ++c2) fast.set_contact_compression(c2, -s.gap);
    ok = true;
  }

  /// The hammer thrown at `speed` from where it stands.
  void strike(double speed) { hammer.set_state(0, hammer.position(0), speed); }
  /// The dampers' next c, taken at the next control tick.
  void damp(double c) {
    next_c = c;
    for (int s = 0; s < 2 * spec.unison; ++s) (void)cl.stage_string_update(s);
  }
  /// String s's tension times `by`, at the next control tick.
  void retune(int s, double by) {
    const auto i = static_cast<std::size_t>(s);
    REQUIRE(tunings[i].design(physics[i], by, strings[i]));
    (void)cl.stage_string_update(s);
  }
  static void commit(void* me, int s) noexcept BDSM_NONBLOCKING {
    auto& k = *static_cast<OneKey*>(me);
    const auto i = static_cast<std::size_t>(s);
    k.tunings[i].set(k.strings[i]);
    (void)k.strings[i].set_dashpot(k.next_c);
  }

  static constexpr double at[3] = {0.12, 0.31, 0.44};  ///< the ports' places on every string
  KeySpec spec;
  double next_c = 0.0;
  std::array<bdsm::StringPhysics, 6> physics;
  std::array<bdsmtest::Retuned, 6> tunings;  ///< what the next commits set
  bool ok = false;
  bdsm::HeapArena arena;
  bdsm::ModalBank<double> board, hammer;
  bdsm::StringLayout<double> layout;
  std::array<bdsm::CBString<double>, 6> strings;
  bdsm::Cluster<double> fast;
  bdsm::SubstepGroup<double> group;
  bdsm::Cluster<double> cl;  // after its parts: it goes first
};

/// The calling thread's subnormals flushed to zero, or kept.
void flush_to_zero(bool on) noexcept {
  static const std::uint64_t kept = bdsm::rt::read_fp_control();
  static const std::uint64_t flushed = [] {
    const bdsm::DenormalGuard guard;
    return bdsm::rt::read_fp_control();
  }();
  bdsm::rt::write_fp_control(on ? flushed : kept);
}

/// Everything a client can read of a key between two steps, in one row of numbers.
std::vector<double> read_all(const OneKey& k) {
  std::vector<double> x{k.cl.energy(),
                        k.board.position(0),
                        k.board.velocity(0),
                        k.hammer.position(0),
                        k.hammer.velocity(0),
                        k.hammer.flow_end(0),
                        static_cast<double>(k.group.last_runs()),
                        static_cast<double>(k.group.idle_steps()),
                        static_cast<double>(k.fast.sample_time())};
  for (int s = 0; s < 2 * k.spec.unison; ++s) {
    const bdsm::CBString<double>& str = k.strings[static_cast<std::size_t>(s)];
    const bdsm::SubstepString<double>& st = k.group.string(s);
    for (int p = 0; p <= str.interior_ports(); ++p) {
      x.push_back(str.bank().flow_end(p));
      x.push_back(str.bank().flow_now(p));
      if (p < str.interior_ports()) x.push_back(str.flow_end(p));
    }
    for (const double f : str.bank().flow_end_row()) x.push_back(f);
    for (const double f : str.bank().flow_now_row()) x.push_back(f);
    for (int n = 0; n < str.bank().modes(); ++n) {
      x.push_back(str.bank().position(n));
      x.push_back(str.bank().velocity(n));
    }
    x.insert(x.end(), {str.bank().energy(), str.v_b(), str.u_b(), st.vhat, st.vhat_prev, st.slow.u_b,
                       st.slow.v_b, k.group.relation(s), st.eacc});
  }
  for (int c = 0; c < k.spec.unison; ++c) {
    const bdsm::ContactState& cs = k.fast.contact_state(c);
    x.insert(x.end(),
             {cs.compression, cs.rate, cs.force, cs.start_compression, cs.free_increment, cs.half_T_b,
              cs.warm_start, k.group.mean_force(c), static_cast<double>(k.group.contact_substeps(c)),
              cs.active ? 1.0 : 0.0, cs.converged ? 1.0 : 0.0, static_cast<double>(cs.iterations)});
  }
  return x;
}

/// The first number that two such rows do not share, or -1.
int first_difference(const std::vector<double>& a, const std::vector<double>& b) {
  REQUIRE(a.size() == b.size());
  for (std::size_t j = 0; j < a.size(); ++j)
    if (!same(a[j], b[j])) return static_cast<int>(j);
  return -1;
}

/// A key and its double, which has the path off.
struct Doubled {
  explicit Doubled(const KeySpec& spec)
      : on(std::make_unique<OneKey>(spec)), off(std::make_unique<OneKey>(spec)) {
    REQUIRE((on->ok && off->ok));
    on->cl.set_live_set(bdsm::Cluster<double>::LiveSet::on);
    on->cl.set_live_check(bdsm::Cluster<double>::LiveCheck::off);  // it would settle the key at every solve
    off->cl.set_live_set(bdsm::Cluster<double>::LiveSet::off);
  }
  /// Both of them through f.
  template <class F>
  void both(F&& f) {
    f(*on);
    f(*off);
  }
  /// What a client reads of one and not of the other (first_difference).
  [[nodiscard]] int difference() const { return first_difference(read_all(*on), read_all(*off)); }

  std::unique_ptr<OneKey> on, off;
};

/// The key of `spec` and its double with the path off, `samples` steps, `play` acting on both before each:
/// what a client reads is the same after every step, or after some of them (a reader may come at any time,
/// and reading must change nothing). Returns the quiet steps.
int beside_its_double(const KeySpec& spec, int samples, const std::function<void(OneKey&, int)>& play) {
  Doubled keys(spec);
  int quiet = 0;
  int first_wrong = -1;
  int which = -1;
  for (int i = 0; i < samples; ++i) {
    keys.both([&](OneKey& k) {
      play(k, i);
      k.cl.step<false>();
    });
    quiet += keys.on->group.quiet() ? 1 : 0;
    if (first_wrong >= 0 || (i % 3 != 0 && i % 64 > 9)) continue;
    which = keys.difference();
    if (which >= 0) first_wrong = i;
  }
  INFO("K = " << spec.K << ", unison " << spec.unison << ", blocks " << spec.blocks << ", c " << spec.c
              << ", detune " << spec.plane_detune << ": number " << which << " at step " << first_wrong);
  CHECK(first_wrong == -1);
  return quiet;
}

TEST_CASE("quiet keys: what a quiet step leaves behind reads right", "[quiet][behind][M27b][M28]") {
  std::int64_t quiet = 0;
  std::int64_t steps = 0;
  for (const int K : {1, 2, 3, 6})
    for (const bool blocks : {false, true})
      for (const double c : {0.0, 4.0})
        for (const double detune : {0.0, 1e-3}) {
          KeySpec s;
          s.K = K;
          s.unison = 1 + K % 3;
          s.blocks = blocks;
          s.c = c;
          s.plane_detune = detune;
          constexpr int kSamples = 4000;
          const int q = beside_its_double(s, kSamples, [](OneKey& k, int i) {
            if (i == 200 || i == 1500) k.strike(3.0);
            if (i == 900 || i == 2300) {  // the backcheck
              k.hammer.set_state(0, 0.0, 0.0);
              for (int u = 0; u < k.spec.unison; ++u) k.fast.set_contact_compression(u, -k.spec.gap);
            }
            if (i == 1000) k.damp(6.0);
            if (i == 1200) k.damp(0.0);
            if (i == 2600) k.board.set_state(0, 0.0, 0.05);
            if (i == 3000) k.strings[1].bank().set_state(2, 1e-6, 0.02);
          });
          CHECK(q > kSamples / 4);
          quiet += q;
          steps += kSamples;
        }
  std::printf("[quiet] one key beside its double: %lld of %lld steps quiet\n", static_cast<long long>(quiet),
              static_cast<long long>(steps));
}

TEST_CASE("quiet keys: a call between two steps leaves the last step's numbers", "[quiet][behind]") {
  // Each of these voids the relation that the last commit formed ahead, or changes a string's constants: with
  // its weights alone, the stored flows are the last step's until its prepare(). What a client reads after
  // the call, and after the next steps, is the double's.
  struct Call {
    const char* name;
    std::function<void(OneKey&)> make;
  };
  const auto heavier = [](OneKey& k, int string) {
    bdsm::ModalBank<double>& bank = k.strings[static_cast<std::size_t>(string)].bank();
    for (const int port : {0, 3}) bank.set_weight(port, 2, 1.01 * bank.weight(port, 2));
  };
  const Call calls[] = {
      {"sync_boundaries()", [](OneKey& k) { k.cl.sync_boundaries(); }},
      {"a damper's commit",
       [](OneKey& k) {
         k.damp(6.0);
         CHECK(k.cl.apply_host_updates() == Status::ok);
       }},
      {"a retune",
       [](OneKey& k) {
         k.retune(0, 1.01);
         CHECK(k.cl.apply_host_updates() == Status::ok);
       }},
      {"prepare()", [](OneKey& k) { CHECK(k.cl.prepare() == Status::ok); }},
      {"prepare(), rounding upward",
       [](OneKey& k) {
         std::fesetround(FE_UPWARD);
         CHECK(k.cl.prepare() == Status::ok);
         std::fesetround(FE_TONEAREST);
       }},
      {"complete_idle_contacts(), rounding upward",
       [](OneKey& k) {
         std::fesetround(FE_UPWARD);
         k.cl.complete_idle_contacts();
         std::fesetround(FE_TONEAREST);
       }},
      {"weights set by hand", [heavier](OneKey& k) { heavier(k, 0); }},
      {"weights set by hand, then another string's retune",
       [heavier](OneKey& k) {
         heavier(k, 1);
         k.retune(0, 1.01);
         CHECK(k.cl.apply_host_updates() == Status::ok);
       }},
      {"weights set by hand, then complete_idle_contacts()",
       [heavier](OneKey& k) {
         heavier(k, 1);
         k.cl.complete_idle_contacts();
       }},
  };
  for (const Call& call : calls)
    for (const double c : {0.0, 4.0}) {
      INFO(call.name << ", c " << c);
      KeySpec s;
      s.unison = 2;
      s.c = c;
      Doubled keys(s);
      keys.both([](OneKey& k) {
        k.board.set_state(0, 0.0, 0.05);
        k.cl.sync_boundaries();
        for (int i = 0; i < 400; ++i) k.cl.step<false>();
      });
      REQUIRE(keys.on->group.quiet());
      keys.both(call.make);
      CHECK(keys.difference() == -1);
      for (int i = 0; i < 3; ++i) {
        keys.both([](OneKey& k) { k.cl.step<false>(); });
        CHECK(keys.difference() == -1);
      }
    }
}

TEST_CASE("quiet keys: a contact can be read after its string was initialized again", "[quiet][behind]") {
  // Its rate is formed from the strings as they are; one without its memory (no ports here), or without the
  // contact's port, leaves the number of an earlier step.
  for (const auto& [ports, contact_port] : {std::pair{0, 0}, {1, 0}, {1, 2}}) {
    INFO(ports << " ports, the contact's " << contact_port);
    KeySpec s;
    s.c = 4.0;
    s.contact_port = contact_port;
    const auto k = std::make_unique<OneKey>(s);
    REQUIRE(k->ok);
    k->board.set_state(0, 0.0, 0.05);
    k->cl.sync_boundaries();
    for (int i = 0; i < 400; ++i) k->cl.step<false>();
    REQUIRE(k->group.quiet());
    bdsm::HeapArena memory(ports == 0 ? std::size_t{64} : std::size_t{1} << 16);
    const Status st = k->strings[0].init(memory, s.modes, ports == 0 ? 3 : ports, 2.0 * kFs);
    CHECK((st == Status::ok) == (ports > 0));
    CHECK(std::isfinite(k->fast.contact_state(0).rate));
    CHECK(k->fast.contact_state(0).compression < 0.0);
  }
}

TEST_CASE("quiet keys: the floating-point mode may change between two steps", "[quiet][behind][modes]") {
  // A sum that the idle path forms at a step's begin is formed in that step's mode, and one that a commit
  // stored in the commit's; a quiet step forms both at the commit. Strings ring out through a double's last
  // decades, where the two modes give other bits. In a third of the scenes the mode changes at the control
  // ticks, where a commit retunes a string, before the step itself looks at the mode; in another third the
  // commit is made by hand in the old mode, and ends the quiet spell, before the mode changes.
  enum class Retune { none, at_the_tick, by_hand };
  std::int64_t quiet = 0;
  for (const Retune retune : {Retune::none, Retune::at_the_tick, Retune::by_hand})
    for (const int K : {1, 2, 5})
      for (const double c : {0.0, 4.0})
        for (const double size : {1e-290, 1e-300, 1e-304, 1e-307, 1e-309}) {
          KeySpec s;
          s.K = K;
          s.unison = 2;
          s.c = c;
          quiet += beside_its_double(s, 2000, [size, retune](OneKey& k, int i) {
            const int spell = retune == Retune::none ? 61 : retune == Retune::at_the_tick ? 64 : 71;
            const bool changes = i % spell == 0 && i > 0;
            if (retune == Retune::by_hand && changes) flush_to_zero(i / spell % 2 == 0);  // the last step's
            if (retune != Retune::none && changes)
              k.retune(i / spell % 4, i / spell % 8 < 4 ? 1.001 : 1.0 / 1.001);
            if (retune == Retune::by_hand && changes) CHECK(k.cl.apply_host_updates() == Status::ok);
            flush_to_zero(i / spell % 2 == 1);
            if (i % 700 == 100)
              for (int j = 0; j < 4; ++j)
                for (int n = 0; n < k.spec.modes; ++n)
                  k.strings[static_cast<std::size_t>(j)].bank().set_state(n, size * 1e-4 * ((n + j) % 3 - 1),
                                                                          size * (1 + (n * 7 + j) % 5));
          });
          flush_to_zero(false);
        }
  CHECK(quiet > 90000);
}

TEST_CASE("quiet keys: a key is quiet only in the rounding mode of its tables", "[quiet][modes]") {
  // The pass forms three columns of the tables from their factors, as the tables did: rounded another way
  // they would be others. The mode is the tables' (before prepare()), another from the first step on, or
  // another from the middle on; a string retuned later has tables of that one, its neighbors of the first.
  for (const int mode : {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO})
    for (const int from : {-1, 0, 500}) {
      INFO("rounding mode " << mode << " from step " << from);
      KeySpec s;
      s.unison = 2;
      s.c = 4.0;
      if (from < 0) std::fesetround(mode);
      const int quiet = beside_its_double(s, 1200, [mode, from](OneKey& k, int i) {
        std::fesetround(from < 0 || i >= from ? mode : FE_TONEAREST);
        if (i == 0) k.board.set_state(0, 0.0, 0.05);
        if (i == 800) k.retune(1, 1.01);
      });
      std::fesetround(FE_TONEAREST);
      CHECK((from < 0 ? quiet > 1000 : from == 0 ? quiet == 0 : quiet > 400 && quiet <= 500));
    }
}

TEST_CASE("quiet keys: a string that these tests retune is the one its new tension builds",
          "[quiet][retune]") {
  // retune_util.hpp designs the modes before the commit that sets them, where configure_cb_string does both.
  const double at[3] = {0.12, 0.31, 0.44};
  bdsm::HeapArena arena(std::size_t{1} << 16);
  bdsm::StringPhysics sp;
  sp.max_modes = 24;
  for (const double by : {1.001, 0.8, 1.7}) {
    std::array<bdsm::CBString<double>, 2> s;
    for (bdsm::CBString<double>& str : s) {
      REQUIRE(str.init(arena, 24, 3, kFs) == Status::ok);
      REQUIRE(bdsm::configure_cb_string(str, sp, at) == Status::ok);
    }
    bdsmtest::Retuned next;
    bdsm::StringPhysics retuned = sp, built = sp;
    REQUIRE(next.design(retuned, by, s[0]));
    next.set(s[0]);
    built.tension_n *= by;
    REQUIRE(bdsm::configure_cb_string(s[1], built, at) == Status::ok);
    CHECK(retuned.tension_n == built.tension_n);
    REQUIRE(s[0].prepared());
    for (int n = 0; n < 24; ++n) {
      const bdsm::ModalBank<double>&a = s[0].bank(), &b = s[1].bank();
      CHECK((a.c_q(n) == b.c_q(n) && a.delta(n) == b.delta(n) && a.y0(n) == b.y0(n) &&
             a.mass(n) == b.mass(n) && a.stiffness(n) == b.stiffness(n)));
    }
    CHECK((s[0].boundary_stiffness() == s[1].boundary_stiffness() && s[0].Z() == s[1].Z() &&
           s[0].R0() == s[1].R0()));
    for (int i = 0; i < 3; ++i)
      CHECK((s[0].G(i) == s[1].G(i) && s[0].ftilde(i) == s[1].ftilde(i) && s[0].Y(i, 2) == s[1].Y(i, 2)));
    // A tension whose modes no longer fit below half the rate is refused: nothing changes.
    const double z = s[0].Z();
    CHECK_FALSE(next.design(retuned, 1e4, s[0]));
    next.set(s[0]);
    CHECK((retuned.tension_n == built.tension_n && s[0].Z() == z));
  }
}

// ===========================================================================================================
// Who may be quiet, and who no longer is
// ===========================================================================================================

/// Whether the key of `spec` is quiet after 300 steps at rest.
bool gets_quiet(const KeySpec& spec, const std::function<void(OneKey&)>& change = {}) {
  OneKey k(spec);
  REQUIRE(k.ok);
  k.cl.set_live_set(bdsm::Cluster<double>::LiveSet::on);
  if (change) change(k);
  for (int i = 0; i < 300; ++i) k.cl.step<false>();
  return k.group.quiet();
}

TEST_CASE("quiet keys: what keeps a key from being quiet", "[quiet][refusals]") {
  const auto with = [](auto KeySpec::* field, auto value) {
    KeySpec s;
    s.*field = value;
    return s;
  };
  CHECK(gets_quiet({}));
  CHECK(gets_quiet(with(&KeySpec::K, 6)));
  CHECK_FALSE(gets_quiet(with(&KeySpec::K, 7)));           // more sub-steps than the pass unrolls
  CHECK_FALSE(gets_quiet(with(&KeySpec::gap, 1e-10)));     // no room
  CHECK_FALSE(gets_quiet(with(&KeySpec::other_port, 2)));  // sound: contacts on two ports of one string
  CHECK_FALSE(gets_quiet({}, [](OneKey& k) { k.group.set_explicit_reference(true); }));
  CHECK_FALSE(gets_quiet({}, [](OneKey& k) { k.cl.set_live_set(bdsm::Cluster<double>::LiveSet::off); }));
  // A number of the tables near a double's ends: a product of it might lose digits, or be flushed.
  for (const auto& [weight, may] : {std::pair{0.0, true}, {1e-90, true}, {1e-110, false}, {1e110, false}}) {
    INFO("a mode's weight of " << weight);
    KeySpec s;
    s.edit = [w = weight](int, bdsm::CBString<double>& str) { str.bank().set_weight(0, 3, w); };
    CHECK(gets_quiet(s) == may);
  }
  // A mode that gains energy by itself, or one whose energy is not what its mass and stiffness say.
  for (const auto& [c_q, delta] : {std::pair{1.0, -1e-9}, {1.07, 0.0}}) {
    KeySpec s;
    s.edit = [c_q, delta](int, bdsm::CBString<double>& str) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(2000.0, 0.0, 1e-3, 2.0 * kFs, c) == Status::ok);
      c.c_q *= c_q;
      c.delta += delta;
      str.bank().set_mode(5, c);
    };
    CHECK_FALSE(gets_quiet(s));
  }
}

TEST_CASE("quiet keys: a fast cluster given back in a quiet spell goes on by itself", "[quiet][release]") {
  // Two keys alike, one stepped with the path off; both hosts give their fast clusters back (init()) in the
  // middle of a quiet spell, and the fast clusters step alone from there, the hammers thrown at the strings.
  for (const bool prepare_first : {false, true}) {
    KeySpec s;
    s.unison = 2;
    s.c = 3.0;
    const auto a = std::make_unique<OneKey>(s);
    const auto b = std::make_unique<OneKey>(s);
    REQUIRE((a->ok && b->ok));
    b->cl.set_live_set(bdsm::Cluster<double>::LiveSet::off);
    int quiet = 0;
    for (OneKey* k : {a.get(), b.get()}) {
      k->strings[0].bank().set_state(1, 0.0, 0.3);
      for (int i = 0; i < 400; ++i) {
        k->cl.step<false>();
        quiet += k->group.quiet() ? 1 : 0;
      }
      bdsm::HeapArena other(std::size_t{1} << 16);
      REQUIRE(k->cl.init(other, {.banks = 1, .strings = 1, .host_ports = 1}, kFs) == Status::ok);
      if (prepare_first) REQUIRE(k->fast.prepare() == Status::ok);
      k->strike(2.0);
    }
    CHECK(quiet > 300);
    std::int64_t wrong = 0;
    for (int i = 0; i < 2000; ++i) {
      a->fast.step<false>();
      b->fast.step<false>();
      for (int c = 0; c < s.unison; ++c) {
        const bdsm::ContactState& x = a->fast.contact_state(c);
        const bdsm::ContactState& y = b->fast.contact_state(c);
        wrong += same(x.compression, y.compression) && same(x.rate, y.rate) && same(x.force, y.force) ? 0 : 1;
      }
      for (int j = 0; j < 4; ++j)
        for (int p = 0; p < 3; ++p)
          wrong += same(a->strings[static_cast<std::size_t>(j)].flow_end(p),
                        b->strings[static_cast<std::size_t>(j)].flow_end(p))
                       ? 0
                       : 1;
    }
    CHECK(wrong == 0);
  }
}

TEST_CASE("quiet keys: a string left out of its group for a while keeps its last relation",
          "[quiet][release]") {
  // A key's host and fast cluster are made again over the key's first two strings only, stepped, and made
  // again over all four: relation() of every string is then its own last step's, though the last commits
  // before either change had formed the coming steps' relations. Beside a double with the path off.
  const auto rebuild = [](OneKey& k, bdsm::HeapArena& memory, int strings) {
    REQUIRE(
        k.cl.init(memory,
                  {.banks = 1, .strings = 4, .ports = 1, .terms = 1, .host_ports = 1, .substep_groups = 1},
                  kFs) == Status::ok);
    REQUIRE(k.fast.init(memory,
                        {.banks = 1, .strings = 4, .ports = 6, .contacts = 2, .terms = 6, .host_ports = 0},
                        k.spec.K * kFs) == Status::ok);
    const int host = k.cl.add_bank(&k.board);
    const int g = k.cl.add_substep_group(&k.group);
    const int hammer = k.fast.add_bank(&k.hammer);
    for (int s = 0; s < strings; ++s) {
      const int f = k.fast.add_string(&k.strings[static_cast<std::size_t>(s)]);
      REQUIRE(k.cl.add_substep_string(g, f, host, 0, 1.0) == s);
    }
    for (int u = 0; u < strings / 2; ++u) {
      const bdsm::Term row[3] = {{k.fast.bank_port(hammer, 0), 1.0},
                                 {k.fast.string_port(2 * u, 0), -0.95},
                                 {k.fast.string_port(2 * u + 1, 0), -0.3}};
      REQUIRE(k.fast.add_contact(row, bdsm::ContactLaw::from_reference(80.0, 1e-3, 2.5, 0.01)) == u);
    }
    REQUIRE(k.cl.prepare() == Status::ok);
    for (int c = 0; c < k.fast.contacts(); ++c) k.fast.set_contact_compression(c, -k.spec.gap);
  };
  for (const int between : {0, 400}) {
    INFO(between << " steps without two strings");
    KeySpec s;
    s.unison = 2;
    s.c = 3.0;
    Doubled keys(s);
    std::vector<double> relations[2];
    for (OneKey* k : {keys.on.get(), keys.off.get()}) {
      std::vector<double>& mine = relations[k == keys.on.get() ? 0 : 1];
      const auto note = [&](int strings) {
        for (int i = 0; i < strings; ++i) mine.push_back(k->group.relation(i));
      };
      bdsm::HeapArena half(std::size_t{1} << 18), whole(std::size_t{1} << 18), none(std::size_t{1} << 16);
      k->board.set_state(0, 0.0, 0.05);
      k->cl.sync_boundaries();
      for (int i = 0; i < 400; ++i) k->cl.step<false>();
      CHECK(k->group.quiet() == (k == keys.on.get()));
      rebuild(*k, half, 2);
      note(2);
      for (int i = 0; i < between; ++i) k->cl.step<false>();
      rebuild(*k, whole, 4);
      note(4);
      for (int i = 0; i < 3; ++i) k->cl.step<false>();
      note(4);
      // The group back before its host's and its fast cluster's memory goes.
      REQUIRE(k->cl.init(none, {.banks = 1, .strings = 1, .host_ports = 1}, kFs) == Status::ok);
    }
    CHECK(first_difference(relations[0], relations[1]) == -1);
  }
}

// ===========================================================================================================
// The certificate
// ===========================================================================================================

/// What the shaken rows' scenes counted.
struct Shaken {
  std::int64_t quiet = 0;           ///< the steps the key was quiet
  std::int64_t steps = 0;           ///< all steps
  std::uint64_t disagreements = 0;  ///< the predicate's yes under a certificate
  double most = 0.0;                ///< the largest share of the certificate's rate that the predicate's took
};

/// What a key's predicate is asked about at a step, as of the step's start: per string sqrt(2 E) of its modes
/// and its last two held flows, and the hammer's flow.
struct Asked {
  double y[6] = {}, held[6] = {}, held_before[6] = {};
  double hammer = 0.0;

  explicit Asked(const OneKey& k) : hammer(k.hammer.flow_end(0)) {
    for (int j = 0; j < 2 * k.spec.unison; ++j) {
      y[j] = std::sqrt(2.0 * k.strings[static_cast<std::size_t>(j)].bank().energy());
      held[j] = k.group.string(j).vhat;
      held_before[j] = k.group.string(j).vhat_prev;
    }
  }
  /// The largest of contact c's rates in the predicate, at the step's begin and at the solve that led to k's
  /// state, over the rate its certificate allows for, keep / (2 T kMargin).
  [[nodiscard]] double share(const OneKey& k, int c) const {
    const bdsm::SubstepContact& sc = k.group.run_contact(c);
    double begin = hammer;
    double solve = hammer;
    for (int t = 0; t < sc.n_str; ++t) {
      const int j = sc.str[t];
      const bdsm::SubstepString<double>& st = k.group.string(j);
      const auto rate = [&](double u) {
        return sc.w_abs[t] * (y[j] + (st.engaged ? st.dterm * std::fabs(u) : 0.0)) +
               sc.w_jump[t] * std::fabs(u - held[j]) + sc.c_psi[t] * u;
      };
      begin += rate(2.0 * held[j] - held_before[j]);
      solve += rate(st.vhat);
    }
    const double allowed =
        -bdsm::SubstepTestAccess::floor(k.group, c) * kFs / (2.0 * bdsm::ClusterTestAccess::kMargin);
    return std::fmax(begin, solve) / allowed;
  }
};

TEST_CASE("quiet keys: the certificate beside the predicate, on a shaken row", "[quiet][bound][M27a]") {
  // The row's speed walks at random or alternates, up to just under the rows' cap or through it, under
  // dampers that jump at the ticks; the hammer rests at gaps from a tenth of a millimeter, so that
  // certificates run out by motion and by the floor. In every fifth scene each jump of the row feeds the
  // string, a high one, so that its speed grows for as long as the certificate stands. At every step of a
  // quiet key the rates its predicate would find, at the begin and at the solve, are held against the rate
  // the certificate allows for: its own bound, 2.5 times below what would close the contact; and the exact
  // predicate is asked too (set_live_check).
  std::mt19937_64 rng(19);
  const auto uni = [&rng](double lo, double hi) {
    return lo + (hi - lo) * std::uniform_real_distribution<double>(0.0, 1.0)(rng);
  };
  Shaken all;
  for (int scene = 0; scene < 90; ++scene) {
    const int manner = scene % 5;
    KeySpec s;
    s.K = 1 + scene % 6;
    s.unison = 1 + scene % 3;
    s.gap = 1e-4 * std::pow(manner == 4 ? 2.0 : 300.0, uni(0.0, 1.0));
    s.f0 = manner == 4 ? 3000.0 * std::pow(3.0, uni(0.0, 1.0)) : 200.0 * std::pow(15.0, uni(0.0, 1.0));
    s.modes = std::clamp(static_cast<int>(0.9 * std::min(16e3, 0.45 * s.K * kFs) / s.f0), 1, 14);
    s.board_kg = 100.0;
    s.c = uni(0.0, 1.0) < 0.5 ? 0.0 : 0.01 * std::pow(1e4, uni(0.0, 1.0));
    OneKey k(s);
    REQUIRE(k.ok);
    k.cl.set_live_set(bdsm::Cluster<double>::LiveSet::on);
    k.cl.set_live_check(bdsm::Cluster<double>::LiveCheck::count);
    const double top = std::pow(10.0, manner == 4 ? uni(-1.0, 0.0) : uni(-3.0, 0.1));  // [m/s]; the cap is 1
    const double push = top * std::pow(10.0, uni(-2.0, 0.0));
    double speed = 0.0;
    for (int i = 0; i < 6000; ++i) {
      const double want =
          manner == 0   ? uni(-top, top)
          : manner == 1 ? (i % 2 == 0 ? top : -top)
          : manner == 2 ? std::clamp(speed + uni(-0.1, 0.1) * top, -top, top)
          : manner == 3 ? top * std::sin(i * 0.02)
                        // against the beta flow, a jump adds to the modes' energy
                        : std::clamp(speed - std::copysign(push, k.strings[0].bank().flow_end(3)), -top, top);
      k.cl.external_bank_effort(0, 0, s.board_kg * (want - speed) * kFs);
      speed = want;
      if (i % 500 == 250) k.damp(uni(0.0, 1.0) < 0.3 ? 0.0 : 0.01 * std::pow(1e4, uni(0.0, 1.0)));
      const Asked asked(k);
      k.cl.step<false>();
      ++all.steps;
      if (!k.group.quiet()) continue;
      ++all.quiet;
      for (int c = 0; c < s.unison; ++c) all.most = std::fmax(all.most, asked.share(k, c));
    }
    all.disagreements += k.cl.live_disagreements();
  }
  CHECK(all.disagreements == 0);
  CHECK(all.most <= 1.0);
  CHECK(all.most > 0.5);  // the bound is not idle
  CHECK(all.quiet > all.steps / 10);
  std::printf(
      "[quiet] shaken rows: %lld of %lld steps quiet, the predicate against %llu times; its rates reach "
      "%.3f of what the certificates allow for\n",
      static_cast<long long>(all.quiet), static_cast<long long>(all.steps),
      static_cast<unsigned long long>(all.disagreements), all.most);
}

}  // namespace
