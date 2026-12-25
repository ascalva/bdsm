// Host update service (ADR-0002 3.7, step A2): the control-rate updates of the host blocks when
// strings' port impedances change (dampers, the note-on lift, later tension). The incremental
// paths against a full rebuild over long random sequences, Woodbury and the refactor against
// Sherman-Morrison, the refresh rules, member lists, T3 across updates (a damper does no
// parametric work), the incremental contact refresh against an eager one, the timing of
// updates on the absolute sample counter whatever the block size, and a moved strike point (G
// and Y0 change, Z does not) against prepare() and an eager refresh.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;
using Cl = bdsm::Cluster<double>;
using Method = bdsm::HostUpdateMethod;

/// A board bank with random signed weights (a dense, positive semidefinite Y_H).
void fill_board(bdsm::ModalBank<double>& b, int seed) {
  std::mt19937 rng(static_cast<unsigned>(seed));
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < b.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, 0.05 + 0.01 * n, kFs, c) ==
            bdsm::Status::ok);
    b.set_mode(n, c);
    for (int p = 0; p < b.ports(); ++p) b.set_weight(p, n, u(rng));
  }
  b.prepare();
}

/// A per-mode loss damper at fixed mass and mapped stiffness (ADR-0002 Q3's fallback, B9): the
/// damped coefficients add 2 m kappa sin^2(n pi x_d) of damping to each mode (bilinear design on
/// the mode's own mass and stiffness), so engaging or lifting it changes the string's Z_s, G and
/// Y but no stored-energy constant. The commit hook applies each string's target state.
struct LossDampers {
  static constexpr double kKappa = 60.0;  // [1/s]
  static constexpr double kPosition = 0.13;
  std::vector<bdsm::CBString<double>*> str;
  std::vector<std::vector<bdsm::ModeCoeffs>> free, damped;
  std::vector<int> target;
  std::vector<double> kbb_scale;  // a parametric change instead (K_bb), for the booking test
  std::vector<double> kbb0;
  int commits = 0;

  void add(bdsm::CBString<double>& s, const bdsm::StringPhysics& sp) {
    const double m = 0.5 * bdsm::string_mu(sp) * sp.length_m;
    std::vector<bdsm::ModeCoeffs> f, d;
    for (int k = 0; k < s.bank().modes(); ++k) {
      const int n = k + 1;
      bdsm::ModeCoeffs c0, c1;
      REQUIRE(bdsm::design_resonant_mode(bdsm::string_mode_freq(sp, n), bdsm::string_mode_decay(sp, n), m,
                                         kFs, c0) == bdsm::Status::ok);
      REQUIRE(s.bank().y0(k) == c0.y0);  // what configure_cb_string designed
      const double sn = std::sin(n * std::numbers::pi * kPosition);
      REQUIRE(bdsm::design_bilinear_mode(c0.mass, c0.damping + 2.0 * c0.mass * kKappa * sn * sn, c0.stiffness,
                                         kFs, c1) == bdsm::Status::ok);
      REQUIRE(c1.mass == c0.mass);
      REQUIRE(c1.stiffness == c0.stiffness);
      f.push_back(c0);
      d.push_back(c1);
    }
    str.push_back(&s);
    free.push_back(f);
    damped.push_back(d);
    target.push_back(0);
    kbb_scale.push_back(1.0);
    kbb0.push_back(s.boundary_stiffness());
  }

  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<LossDampers*>(ctx);
    const auto i = static_cast<std::size_t>(s);
    bdsm::CBString<double>& st = *self->str.data()[i];
    const bdsm::ModeCoeffs* c =
        self->target.data()[i] != 0 ? self->damped.data()[i].data() : self->free.data()[i].data();
    for (int k = 0; k < st.bank().modes(); ++k) st.bank().set_mode(k, c[k]);
    st.set_boundary(st.boundary_mass(), self->kbb0.data()[i] * self->kbb_scale.data()[i]);
    (void)st.prepare();
    ++self->commits;
  }
};

/// A moved strike point (DESIGN.md Tier B), as a commit hook: string s's interior port 0 moves to
/// x[s], its modal weights to sin(n pi x) and psi to x. G and the interior Y0 change; the boundary
/// weights, M_bb, K_bb and the modes do not, so Z_s stays the same bit for bit and no host row
/// changes. set() computes the weights outside the hook (std::sin is no nonblocking function).
struct StrikePoints {
  std::vector<bdsm::CBString<double>*> str;
  std::vector<std::vector<double>> w;
  std::vector<double> x;
  int commits = 0;

  void add(bdsm::CBString<double>& s) {
    str.push_back(&s);
    w.emplace_back(static_cast<std::size_t>(s.bank().modes()), 0.0);
    x.push_back(0.0);
  }
  void set(int s, double xn) {
    const auto i = static_cast<std::size_t>(s);
    for (std::size_t k = 0; k < w[i].size(); ++k)
      w[i][k] = std::sin(static_cast<double>(k + 1) * std::numbers::pi * xn);
    x[i] = xn;
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<StrikePoints*>(ctx);
    const auto i = static_cast<std::size_t>(s);
    bdsm::CBString<double>& st = *self->str.data()[i];
    const double* wi = self->w.data()[i].data();
    for (int k = 0; k < st.bank().modes(); ++k) st.bank().set_weight(0, k, wi[k]);
    st.set_psi(0, self->x.data()[i]);
    (void)st.prepare();
    ++self->commits;
  }
};

/// A board host with H rows and S strings (string i on row i % H; every fifth string a
/// horizontal-like weight 0.3), `keys` hammers each with a contact on strings 2k and 2k + 1,
/// and optionally a plate joined to board row H - 1 by a spring-damper (a junction on a host
/// row).
struct Rig {
  int H, S, keys;
  bool junction;
  std::unique_ptr<bdsmtest::OwnedBank<double>> board, plate;
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  std::vector<bdsm::StringPhysics> phys;
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<double>>> hammers;
  std::unique_ptr<bdsmtest::OwnedCluster<double>> oc;
  std::vector<int> hammer_bank;
  LossDampers dampers;
  StrikePoints strikes;  // a second commit hook (use_strike_hook)

  Rig(int h, int s, int k, bool junc, int board_modes = 60, int max_modes = 16, int seed = 7)
      : H(h), S(s), keys(k), junction(junc) {
    board = std::make_unique<bdsmtest::OwnedBank<double>>(board_modes, H, kFs);
    fill_board(board->bank, seed);
    Cl::Capacity cap{.banks = 1 + keys + (junction ? 1 : 0),
                     .strings = S,
                     .ports = 3 * keys + (junction ? 2 : 0),
                     .junctions = junction ? 1 : 0,
                     .contacts = 2 * keys,
                     .terms = 4 * keys + (junction ? 2 : 0),
                     .host_ports = H};
    oc = std::make_unique<bdsmtest::OwnedCluster<double>>(cap, kFs);
    Cl& c = oc->cluster;
    REQUIRE(c.add_bank(&board->bank) == 0);
    for (int i = 0; i < S; ++i) {
      bdsm::StringPhysics sp;
      sp.length_m = 1.1 - 0.01 * i;
      sp.core_diameter_m = 1.0e-3;
      sp.max_modes = max_modes;
      sp.tension_n = bdsm::string_tension_for_f0(sp, 65.0 * std::pow(2.0, i / 16.0));
      phys.push_back(sp);
      strings.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs));
      const double pos[1] = {0.12};
      REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
      REQUIRE(c.add_string(&strings.back()->str, 0, i % H, i % 5 == 4 ? 0.3 : 1.0) == i);
      dampers.add(strings.back()->str, sp);
      strikes.add(strings.back()->str);
    }
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(0.008, kFs, hc) == bdsm::Status::ok);
    for (int j = 0; j < keys; ++j) {
      hammers.push_back(std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, kFs));
      hammers.back()->bank.set_mode(0, hc);
      hammers.back()->bank.set_weight(0, 0, 1.0);
      hammers.back()->bank.prepare();
      hammer_bank.push_back(c.add_bank(&hammers.back()->bank));
      const int ph = c.bank_port(hammer_bank.back(), 0);
      for (int u = 0; u < 2; ++u) {
        const bdsm::Term row[2] = {{ph, 1.0}, {c.string_port(2 * j + u, 0), -1.0}};
        REQUIRE(c.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == 2 * j + u);
      }
    }
    if (junction) {
      plate = std::make_unique<bdsmtest::OwnedBank<double>>(6, 1, kFs);
      for (int n = 0; n < 6; ++n) {
        bdsm::ModeCoeffs pc;
        REQUIRE(bdsm::design_resonant_mode(300.0 * (n + 1), 10.0, 0.05, kFs, pc) == bdsm::Status::ok);
        plate->bank.set_mode(n, pc);
        plate->bank.set_weight(0, n, 1.0);
      }
      plate->bank.prepare();
      const int ip = c.add_bank(&plate->bank);
      const bdsm::Term spring[2] = {{c.bank_port(0, H - 1), 1.0}, {c.bank_port(ip, 0), -1.0}};
      REQUIRE(c.add_spring_damper(spring, 2.0e4, 5.0) == 0);
    }
    REQUIRE(c.prepare() == bdsm::Status::ok);
    for (int ct = 0; ct < 2 * keys; ++ct) c.set_contact_compression(ct, -4e-4);  // a 0.4 mm gap
    c.set_string_commit_hook(&LossDampers::commit, &dampers);
  }
  Cl& cl() { return oc->cluster; }
  /// Throw hammer k at v [m/s] toward its strings.
  void strike(int k, double v) { hammers[static_cast<std::size_t>(k)]->bank.set_state(0, 0.0, v); }
  /// Stage a damper move of string s (engaged or lifted) for the next host update.
  void damper(int s, bool engaged) {
    dampers.target[static_cast<std::size_t>(s)] = engaged ? 1 : 0;
    REQUIRE(cl().stage_string_update(s) == bdsm::Status::ok);
  }
  /// Make the strike-point move the commit hook instead of the dampers.
  void use_strike_hook() { cl().set_string_commit_hook(&StrikePoints::commit, &strikes); }
};

/// max |M Y_H - ref| / max |ref| over the host rows, and whether M Y_H is symmetric to the bit.
double my_distance(const Cl& c, const std::vector<double>& ref, bool& symmetric) {
  const int n = c.host_ports();
  double d = 0.0, scale = 0.0;
  symmetric = true;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      const double r = ref[static_cast<std::size_t>(i * n + j)];
      d = std::max(d, std::fabs(c.host_MY(i, j) - r));
      scale = std::max(scale, std::fabs(r));
      symmetric = symmetric && c.host_MY(i, j) == c.host_MY(j, i);
    }
  return d / scale;
}
std::vector<double> my_copy(const Cl& c) {
  const int n = c.host_ports();
  std::vector<double> m(static_cast<std::size_t>(n * n));
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) m[static_cast<std::size_t>(i * n + j)] = c.host_MY(i, j);
  return m;
}

/// Per-step balance of an audited step with the update's parametric work (ADR-0001 section 7's
/// normalization; prev_gross carries the previous step's gross work).
double audited_step(Cl& c, double& prev_gross) {
  const double e0 = c.energy();
  c.step<true>();
  const double e1 = c.energy();
  const bdsm::ClusterAudit& au = c.last_audit();
  const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
  const double denom =
      std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
  prev_gross = au.gross_work;
  return std::fabs(err) / denom;
}

}  // namespace

TEST_CASE("host updates agree with a full rebuild after long random sequences", "[host][A2][rank1]") {
  Rig rig(32, 64, 0, false, 80, 12);
  Cl& c = rig.cl();
  for (int k = 0; k < 64; ++k) c.step();
  c.set_host_refresh_updates(1 << 30);
  std::vector<double> z0;
  for (int s = 0; s < rig.S; ++s) z0.push_back(rig.strings[static_cast<std::size_t>(s)]->str.Z());
  std::mt19937 rng(2026);
  std::uniform_int_distribution<int> pick(0, rig.S - 1);
  std::uniform_real_distribution<double> factor(0.25, 4.0);
  std::uniform_int_distribution<int> batch(1, 6);
  // (a) 1000 updates, increases and decreases, in ticks of 1-6 strings.
  int updates = 0;
  while (updates < 1000) {
    const int k = batch(rng);
    for (int i = 0; i < k; ++i) {
      const int s = pick(rng);
      REQUIRE(c.set_string_impedance(s, z0[static_cast<std::size_t>(s)] * factor(rng)) == bdsm::Status::ok);
    }
    REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
    updates += c.last_host_update().rows;
    CHECK(c.last_host_update().rebuilt_blocks == 0);
    c.step();
  }
  std::vector<double> my = my_copy(c);
  std::vector<double> zh;
  for (int a = 0; a < c.host_ports(); ++a) zh.push_back(c.host_Z(a));
  double min_den = 1.0;  // smallest denominator seen is reported per update; rerun for it below
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);  // the full rebuild from the strings' Z
  bool sym = false;
  const double drift = my_distance(c, my, sym);
  bool zh_equal = true;
  for (int a = 0; a < c.host_ports(); ++a)
    zh_equal = zh_equal && c.host_Z(a) == zh[static_cast<std::size_t>(a)];
  std::printf("[host] %d row updates at H = 32 (ticks of 1-6 strings) against a rebuild: %.2e relative\n",
              updates, drift);
  CHECK(drift <= 1e-13);
  CHECK(sym);
  CHECK(zh_equal);  // Z_H from the member lists is the rebuild's sum, bit for bit
  // (b) 10^4 toggles of random strings between Z0 and 3 Z0 (a damper engaging and lifting), as
  // the ADR's e7 measured, then 10^4 toggles of one row, the worst case for accumulation; no
  // refresh in either.
  std::vector<int> on(static_cast<std::size_t>(rig.S), 0);
  for (int s = 0; s < rig.S; ++s)
    REQUIRE(c.set_string_impedance(s, z0[static_cast<std::size_t>(s)]) == bdsm::Status::ok);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);  // start from a clean factor
  for (int t = 0; t < 10000; ++t) {
    const int s = pick(rng);
    int& o = on[static_cast<std::size_t>(s)];
    o = 1 - o;
    REQUIRE(c.set_string_impedance(s, z0[static_cast<std::size_t>(s)] * (o != 0 ? 3.0 : 1.0)) ==
            bdsm::Status::ok);
    REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
    min_den = std::min(min_den, c.last_host_update().min_denominator);
  }
  my = my_copy(c);
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
  const double toggles = my_distance(c, my, sym);
  CHECK(sym);
  for (int t = 0; t < 10000; ++t) {
    REQUIRE(c.set_string_impedance(5, z0[5] * ((t & 1) != 0 ? 1.0 : 3.0)) == bdsm::Status::ok);
    REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
    min_den = std::min(min_den, c.last_host_update().min_denominator);
  }
  my = my_copy(c);
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
  const double one_row = my_distance(c, my, sym);
  std::printf(
      "[host] 10^4 toggles against a rebuild: random strings %.2e, one row %.2e relative (smallest "
      "denominator %.3f)\n",
      toggles, one_row, min_den);
  CHECK(toggles <= 3e-14);
  CHECK(one_row <= 1e-13);
  CHECK(sym);
}

TEST_CASE("Woodbury and the refactor agree with the rank-one path", "[host][A2][woodbury]") {
  constexpr int H = 32;
  Rig r1(H, 64, 0, false, 80, 12), rw(H, 64, 0, false, 80, 12), rr(H, 64, 0, false, 80, 12);
  r1.cl().set_host_update_method(Method::rank_one);
  rw.cl().set_host_update_method(Method::woodbury);
  rr.cl().set_host_update_method(Method::rebuild);
  for (Rig* r : {&r1, &rw, &rr}) r->cl().set_host_refresh_updates(1 << 30);
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> factor(0.3, 3.0);
  double worst_w = 0.0, worst_r = 0.0;
  for (const int k : {1, 2, 4, 8, 16, 32}) {
    for (int rep = 0; rep < 4; ++rep) {
      std::vector<int> rows(H);
      for (int i = 0; i < H; ++i) rows[static_cast<std::size_t>(i)] = i;
      std::shuffle(rows.begin(), rows.end(), rng);
      for (int i = 0; i < k; ++i) {
        const int s = rows[static_cast<std::size_t>(i)] + H * (rep & 1);  // one string on each of k rows
        const double z = r1.strings[static_cast<std::size_t>(s)]->str.Z() * factor(rng);
        for (Rig* r : {&r1, &rw, &rr}) REQUIRE(r->cl().set_string_impedance(s, z) == bdsm::Status::ok);
      }
      for (Rig* r : {&r1, &rw, &rr}) REQUIRE(r->cl().apply_host_updates() == bdsm::Status::ok);
      CHECK(r1.cl().last_host_update().rank_one_rows == k);
      CHECK(rw.cl().last_host_update().woodbury_rows == k);
      CHECK(rr.cl().last_host_update().rebuilt_blocks == 1);
      bool sym = false;
      const std::vector<double> ref = my_copy(r1.cl());
      worst_w = std::max(worst_w, my_distance(rw.cl(), ref, sym));
      CHECK(sym);
      worst_r = std::max(worst_r, my_distance(rr.cl(), ref, sym));
      CHECK(sym);
    }
  }
  std::printf("[host] H = 32, k = 1-32 rows per update: Woodbury %.2e and refactor %.2e from rank-one\n",
              worst_w, worst_r);
  CHECK(worst_w <= 1e-13);
  CHECK(worst_r <= 1e-13);
  // Staging order within an update does not matter: the strings commit in string order.
  Rig a(8, 16, 0, false), b(8, 16, 0, false);
  for (int s = 0; s < 16; s += 3) REQUIRE(a.cl().set_string_impedance(s, 2.0 + s) == bdsm::Status::ok);
  for (int s = 15; s >= 0; --s)
    if (s % 3 == 0) REQUIRE(b.cl().set_string_impedance(s, 2.0 + s) == bdsm::Status::ok);
  REQUIRE(a.cl().apply_host_updates() == bdsm::Status::ok);
  REQUIRE(b.cl().apply_host_updates() == bdsm::Status::ok);
  bool same = true;
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 8; ++j) same = same && a.cl().host_MY(i, j) == b.cl().host_MY(i, j);
  CHECK(same);
}

TEST_CASE("a host block refactors after 64 updates and below the smallest denominator",
          "[host][A2][refresh]") {
  Rig rig(16, 32, 0, false);
  Cl& c = rig.cl();
  const double z5 = rig.strings[5]->str.Z();
  auto change = [&](int s, double z) {
    REQUIRE(c.set_string_impedance(s, z) == bdsm::Status::ok);
    REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  };
  // 64 single-row updates accumulate; the 65th refactors (and the count restarts).
  for (int u = 0; u < 64; ++u) change(5, z5 * (1.0 + 0.01 * (u + 1)));
  CHECK(c.host_updates() == 64);
  CHECK(c.last_host_update().rebuilt_blocks == 0);
  change(5, z5 * 0.5);
  CHECK(c.last_host_update().rebuilt_blocks == 1);
  CHECK(c.host_updates() == 0);
  std::vector<double> my = my_copy(c);
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
  bool sym = false;
  CHECK(my_distance(c, my, sym) == 0.0);  // the refactor is the rebuild's factor, bit for bit
  // A tick of k rows that would pass 64 refactors instead of updating.
  for (int u = 0; u < 60; ++u) change(5, z5 * (1.0 + 0.01 * (u % 7)));
  CHECK(c.host_updates() == 60);
  for (int s = 0; s < 8; ++s)
    REQUIRE(c.set_string_impedance(s, 1.5 * rig.strings[static_cast<std::size_t>(s)]->str.Z()) ==
            bdsm::Status::ok);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(c.last_host_update().rows == 8);
  CHECK(c.last_host_update().rebuilt_blocks == 1);
  CHECK(c.host_updates() == 0);
  // A decrease by four orders of magnitude on a heavily loaded row: the denominator
  // 1 + dZ (M Y_H)_hh falls below 1e-3, and the block is refactored instead.
  change(5, 1e7);  // an increase: denominator >= 1
  CHECK(c.last_host_update().min_denominator >= 1.0);
  CHECK(c.last_host_update().rebuilt_blocks == 0);
  change(5, z5);
  const bdsm::HostUpdateReport rep = c.last_host_update();
  std::printf("[host] Z 1e7 -> %.3f kg/s on one row: denominator %.2e, block refactored\n", z5,
              rep.min_denominator);
  CHECK(rep.min_denominator < Cl::kHostMinDenominator);
  CHECK(rep.rebuilt_blocks == 1);
  my = my_copy(c);
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
  CHECK(my_distance(c, my, sym) == 0.0);
  CHECK(c.host_min_pivot() >= 1.0 - 1e-12);
  // Errors: bad index or impedance stage nothing; an empty apply is ok.
  CHECK(c.set_string_impedance(-1, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.set_string_impedance(rig.S, 1.0) == bdsm::Status::invalid_argument);
  CHECK(c.set_string_impedance(0, 0.0) == bdsm::Status::invalid_argument);
  CHECK(c.set_string_impedance(0, std::nan("")) == bdsm::Status::invalid_argument);
  CHECK(c.stage_string_update(rig.S) == bdsm::Status::invalid_argument);
  CHECK(c.staged_strings() == 0);
  CHECK(c.apply_host_updates() == bdsm::Status::ok);
}

TEST_CASE("host row member lists equal a scan in string order", "[host][A2][members]") {
  // Two host banks, rows with strings and rows with a junction port only, unattached strings
  // and strings of weight 0.
  bdsmtest::OwnedBank<double> b0(30, 6, kFs), b1(30, 4, kFs);
  fill_board(b0.bank, 3);
  fill_board(b1.bank, 4);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 40, .ports = 2, .junctions = 1, .contacts = 0, .terms = 2, .host_ports = 10},
      kFs);
  Cl& c = oc.cluster;
  REQUIRE(c.add_bank(&b0.bank) == 0);
  REQUIRE(c.add_bank(&b1.bank) == 1);
  std::mt19937 rng(5);
  std::uniform_int_distribution<int> host(-1, 1), row0(0, 4), row1(0, 2), wsel(0, 5);
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  for (int i = 0; i < 40; ++i) {
    bdsm::StringPhysics sp;
    sp.max_modes = 8;
    sp.tension_n = bdsm::string_tension_for_f0(sp, 110.0 + 7.0 * i);
    strings.push_back(
        std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs));
    const double pos[1] = {0.12};
    REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
    const int h = host(rng);
    const double w = wsel(rng) == 0 ? 0.0 : 0.5 + 0.1 * wsel(rng);
    REQUIRE(c.add_string(&strings.back()->str, h, h == 0 ? row0(rng) : row1(rng), w) == i);
  }
  const bdsm::Term spring[2] = {{c.bank_port(0, 5), 1.0}, {c.bank_port(1, 3), -1.0}};  // rows without strings
  REQUIRE(c.add_spring_damper(spring, 1e4, 1.0) == 0);
  REQUIRE(c.prepare() == bdsm::Status::ok);
  int listed = 0, empty_rows = 0;
  for (int a = 0; a < c.host_ports(); ++a) {
    std::vector<int> scan;
    for (int s = 0; s < 40; ++s)
      if (c.string_host_row(s) == a) scan.push_back(s);
    const std::span<const int> m = c.host_row_members(a);
    CHECK(std::vector<int>(m.begin(), m.end()) == scan);
    listed += static_cast<int>(m.size());
    empty_rows += m.empty() ? 1 : 0;
  }
  int attached = 0;
  for (int s = 0; s < 40; ++s) attached += c.string_host_row(s) >= 0 ? 1 : 0;
  CHECK(listed == attached);
  CHECK(empty_rows == 2);  // the junction's rows
  // Z_H through the service (member lists) equals the rebuild's string-order sum, bit for bit;
  // the junction sits on rows of the changed blocks, so it is refactored.
  for (int s = 0; s < 40; s += 3)
    REQUIRE(c.set_string_impedance(s, 1.7 * strings[static_cast<std::size_t>(s)]->str.Z()) ==
            bdsm::Status::ok);
  REQUIRE(c.apply_host_updates() == bdsm::Status::ok);
  CHECK(c.last_host_update().junctions_refactored);
  std::vector<double> zh;
  for (int a = 0; a < c.host_ports(); ++a) zh.push_back(c.host_Z(a));
  REQUIRE(c.refresh_hosts() == bdsm::Status::ok);
  bool equal = true;
  for (int a = 0; a < c.host_ports(); ++a) equal = equal && c.host_Z(a) == zh[static_cast<std::size_t>(a)];
  CHECK(equal);
}

namespace {

/// One scene of damper moves and strikes at samples counted from the rig's first step:
/// kind 0 stages a damper move (applied at the next tick); kind 1 lifts key `arg`'s dampers and
/// applies at once (B5: the note-on lift at the note-on sample), then throws its hammer; kind 2
/// raises string `arg`'s K_bb by 5% (a stored-energy constant, as tension would).
struct Event {
  int t = 0;
  int kind = 0;
  int arg = 0;
  bool engaged = false;
};

std::vector<Event> scene_events(int strings, int keys, int length, int seed) {
  std::vector<Event> ev;
  for (int s = 0; s < strings; ++s) ev.push_back({0, 0, s, true});  // every damper engaged
  std::mt19937 rng(static_cast<unsigned>(seed));
  std::uniform_int_distribution<int> pick(0, strings - 1), gap(40, 400);
  for (int k = 0; k < keys; ++k) ev.push_back({200 + 1513 * k, 1, k, false});
  for (int t = 37; t < length; t += gap(rng)) ev.push_back({t, 0, pick(rng), (rng() & 1u) != 0});
  std::stable_sort(ev.begin(), ev.end(), [](const Event& a, const Event& b) { return a.t < b.t; });
  return ev;
}

void apply_event(Rig& rig, const Event& e) {
  Cl& c = rig.cl();
  if (e.kind == 0) {
    rig.damper(e.arg, e.engaged);
  } else if (e.kind == 1) {
    rig.damper(2 * e.arg, false);
    rig.damper(2 * e.arg + 1, false);
    REQUIRE(c.apply_host_updates<true>() == bdsm::Status::ok);
    REQUIRE(c.last_host_update().sample == c.sample_time());
    CHECK(c.last_host_update().parametric_work == 0.0);
    rig.strike(e.arg, 2.5 + 0.5 * e.arg);
  } else {
    rig.dampers.kbb_scale[static_cast<std::size_t>(e.arg)] *= 1.05;
    REQUIRE(c.stage_string_update(e.arg) == bdsm::Status::ok);
  }
}

}  // namespace

TEST_CASE("T3 holds across host updates; a damper or a lift does no parametric work", "[host][A2][T3]") {
  constexpr int kSteps = 12000;
  Rig rig(6, 12, 3, true);
  Cl& c = rig.cl();
  const std::vector<Event> ev = scene_events(rig.S, rig.keys, kSteps - 500, 21);
  double prev_gross = 0.0, worst = 0.0;
  int updates = 0, active_rows = 0, stale_rows = 0, junction_refactors = 0, same_z_updates = 0;
  std::size_t next = 0;
  for (int n = 0; n < kSteps; ++n) {
    while (next < ev.size() && ev[next].t == n) apply_event(rig, ev[next++]);
    const std::int64_t before = c.last_host_update().sample;
    worst = std::max(worst, audited_step(c, prev_gross));
    if (c.last_host_update().sample != before) {  // a tick applied staged moves
      const bdsm::HostUpdateReport& r = c.last_host_update();
      ++updates;
      CHECK(r.sample % bdsm::kControlPeriod == 0);
      CHECK(r.parametric_work == 0.0);  // Z_s, G and Y moved; no stored energy did
      CHECK(c.last_audit().parametric_work == 0.0);
      active_rows += r.contact_rows;
      // the plate's junction sits on a board row, and every update commits a board string,
      // whose G and Y0 may change with its Z or without (so also where no row changed): the
      // junction refactors at every update
      junction_refactors += r.junctions_refactored ? 1 : 0;
      same_z_updates += r.rows == 0 ? 1 : 0;
      for (int ct = 0; ct < 2 * rig.keys; ++ct) stale_rows += c.contact_row_fresh(ct) ? 0 : 1;
    }
  }
  std::printf(
      "[host] T3 over %d steps with %d tick updates (%d with no row changed; %d contact rows refreshed, %d "
      "left stale): worst %.2e\n",
      kSteps, updates, same_z_updates, active_rows, stale_rows, worst);
  CHECK(worst < 1e-9);
  CHECK(updates > 20);
  CHECK(same_z_updates > 0);
  CHECK(junction_refactors == updates);
  CHECK(c.newton_failures() == 0);
  CHECK(rig.dampers.commits > 0);

  // A change that does move a stored-energy constant (K_bb up 5%, as tension would) is booked
  // as the update's parametric work, and the balance holds with it.
  double param = 0.0, worst_p = 0.0;
  for (int n = 0; n < 640; ++n) {
    if (n % 64 == 5) apply_event(rig, {n, 2, (n / 64) % rig.S, false});
    worst_p = std::max(worst_p, audited_step(c, prev_gross));
    param += std::fabs(c.last_audit().parametric_work);
  }
  std::printf("[host] K_bb changes booked as parametric work: sum |W_p| %.3e J, worst T3 %.2e\n", param,
              worst_p);
  CHECK(param > 0.0);
  CHECK(worst_p < 1e-9);

  // A lone Z_s change, not matched by the string's dynamics, acts as a boundary mass T dZ: the
  // audit sees it (the mutant this test catches).
  double worst_m = 0.0;
  for (int n = 0; n < 640; ++n) {
    if (n == 3) REQUIRE(c.set_string_impedance(1, 1.5 * rig.strings[1]->str.Z()) == bdsm::Status::ok);
    worst_m = std::max(worst_m, audited_step(c, prev_gross));
  }
  std::printf("[host] a lone Z_s change of +50%%: worst T3 %.2e\n", worst_m);
  CHECK(worst_m > 1e3 * std::max(worst, 1e-16));
}

TEST_CASE("the incremental contact refresh equals an eager one, bit for bit", "[host][A2][contact]") {
  // The same scene on two identical rigs, every update applied between steps; after each, b
  // stores every contact block from M Y_H (refresh_contact_blocks) while a leaves stale rows.
  // With a junction on a host row, every update also refactors the junction and W, K.
  const bool junction = GENERATE(false, true);
  Rig a(6, 12, 3, junction), b(6, 12, 3, junction);
  const std::vector<Event> ev = scene_events(12, 3, 7000, 33);
  std::size_t next = 0;
  bool same = true;
  int stale = 0, active = 0;
  for (int n = 0; n < 8000; ++n) {
    bool update = false;
    while (next < ev.size() && ev[next].t == n) {
      apply_event(a, ev[next]);
      apply_event(b, ev[next]);
      update = true;
      ++next;
    }
    if (update) {
      REQUIRE(a.cl().apply_host_updates() == bdsm::Status::ok);
      REQUIRE(b.cl().apply_host_updates() == bdsm::Status::ok);
      b.cl().refresh_contact_blocks();
      active += a.cl().last_host_update().contact_rows;
      for (int ct = 0; ct < 6; ++ct) stale += a.cl().contact_row_fresh(ct) ? 0 : 1;
    }
    a.cl().step();
    b.cl().step();
    for (int p = 0; p < 9; ++p) same = same && a.cl().port_flow(p) == b.cl().port_flow(p);
    same = same && a.cl().energy() == b.cl().energy();
    for (int ct = 0; ct < 6; ++ct)
      same = same && a.cl().contact_state(ct).force == b.cl().contact_state(ct).force;
  }
  std::printf(
      "[host] incremental against eager contact refresh%s: %s over 8000 steps (%d active rows "
      "refreshed, %d stale rows seen)\n",
      junction ? " with a junction" : "", same ? "identical" : "DIFFERENT", active, stale);
  CHECK(same);
  CHECK(stale > 0);
  CHECK(active > 0);
}

TEST_CASE("host updates land on ticks of the absolute sample counter, whatever the block size",
          "[host][A2][blocks]") {
  // The scene's events at absolute samples; the cluster's counter starts at 1005, so its ticks
  // fall at absolute multiples of kControlPeriod (1024, 1056, ...), not every 32 steps from its
  // start. Each run splits the stream differently; the driver delivers events at their samples.
  constexpr int kSteps = 6000;
  constexpr std::int64_t kStart = 1005;
  const std::vector<Event> ev = scene_events(12, 3, kSteps - 200, 47);
  auto run = [&](const std::vector<int>& blocks, std::vector<std::int64_t>* samples) {
    Rig rig(6, 12, 3, true);
    Cl& c = rig.cl();
    c.set_sample_time(kStart);
    std::vector<double> out;
    std::size_t next = 0, bi = 0;
    int n = 0;
    while (n < kSteps) {
      const int len = std::min(blocks[bi++ % blocks.size()], kSteps - n);
      for (int k = 0; k < len; ++k, ++n) {
        while (next < ev.size() && ev[next].t == n) apply_event(rig, ev[next++]);
        const std::int64_t before = c.last_host_update().sample;
        c.step();
        if (samples != nullptr && c.last_host_update().sample != before)
          samples->push_back(c.last_host_update().sample);
        out.push_back(rig.board->bank.flow_end(0));
        out.push_back(c.energy());
      }
    }
    return out;
  };
  std::vector<std::int64_t> ticks;
  const std::vector<double> ref = run({1}, &ticks);
  bool aligned = !ticks.empty();
  for (const std::int64_t t : ticks) aligned = aligned && t % bdsm::kControlPeriod == 0 && t >= kStart;
  CHECK(aligned);
  std::mt19937 rng(3);
  std::uniform_int_distribution<int> len(1, 700);
  std::vector<int> random_split;
  for (int i = 0; i < 64; ++i) random_split.push_back(len(rng));
  int identical = 0;
  for (const std::vector<int>& blocks : {std::vector<int>{7}, std::vector<int>{32}, std::vector<int>{128},
                                         std::vector<int>{1024}, random_split}) {
    const std::vector<double> out = run(blocks, nullptr);
    identical += out == ref ? 1 : 0;
  }
  std::printf(
      "[host] block sizes 1, 7, 32, 128, 1024 and a random split: %d of 5 bit-identical to block size 1 "
      "(%zu tick updates, the first at %lld)\n",
      identical, ticks.size(), static_cast<long long>(ticks.empty() ? -1 : ticks.front()));
  CHECK(identical == 5);
}

TEST_CASE("a moved strike point refreshes the solver blocks as prepare() does", "[host][A2][strike]") {
  // A moved strike point changes string s's G and interior Y0 but not Z_s, so no host row
  // changes. Yc's entries between s's ports and every port of its block carry G_s (ADR-0001 3.5),
  // and with them the junction's W and K and the contacts' Schur entries: the update refreshes
  // them as a change of Z would. Rig a moves the strike point through the service (the commit
  // hook, or the caller's re-prepare and update_string_impedances), rig p through prepare(); then
  // hammer s / 2 strikes, the moved string's contact closing first (string 5) or last (0 and 4;
  // string 11 has none). The runs are identical bit for bit, and T3 holds. (A block whose Z_H
  // stayed once counted as unchanged: with the junction on a board row, string 5 to x = 0.5 gave
  // T3 5.3e-8 and a run leaving prepare()'s at step 4.)
  const bool junction = GENERATE(false, true);
  const int path = GENERATE(0, 1);  // 0: stage_string_update; 1: update_string_impedances
  struct Move {
    int s;
    double x;
  };
  for (const Move mv : {Move{5, 0.5}, Move{0, 0.21}, Move{4, 0.37}, Move{11, 0.3}}) {
    Rig a(6, 12, 3, junction), p(6, 12, 3, junction);
    const int ports = 3 * a.keys + (junction ? 2 : 0);
    const double z0 = a.strings[static_cast<std::size_t>(mv.s)]->str.Z();
    for (Rig* r : {&a, &p}) {
      r->use_strike_hook();
      r->strikes.set(mv.s, mv.x);
    }
    if (path == 0) {
      REQUIRE(a.cl().stage_string_update(mv.s) == bdsm::Status::ok);
      REQUIRE(a.cl().apply_host_updates() == bdsm::Status::ok);
    } else {
      StrikePoints::commit(&a.strikes, mv.s);
      const int one[1] = {mv.s};
      REQUIRE(a.cl().update_string_impedances(one) == bdsm::Status::ok);
    }
    const bdsm::HostUpdateReport rep = a.cl().last_host_update();
    CHECK(a.strikes.commits == 1);
    CHECK(a.strings[static_cast<std::size_t>(mv.s)]->str.Z() == z0);
    CHECK(rep.strings == 1);
    CHECK(rep.rows == 0);  // no Z_H changed
    StrikePoints::commit(&p.strikes, mv.s);
    REQUIRE(p.cl().prepare() == bdsm::Status::ok);
    const int k = std::min(mv.s / 2, a.keys - 1);
    for (Rig* r : {&a, &p}) {
      for (int ct = 0; ct < 2 * r->keys; ++ct)
        r->cl().set_contact_compression(ct, ct % 2 == 0 ? -9e-4 : -4e-4);
      r->strike(k, 4.0);
    }
    double ga = 0.0, gp = 0.0, wa = 0.0, wp = 0.0, df = 0.0;
    int first = -1;
    for (int n = 0; n < 4000; ++n) {
      wa = std::max(wa, audited_step(a.cl(), ga));
      wp = std::max(wp, audited_step(p.cl(), gp));
      bool same = a.cl().energy() == p.cl().energy();
      for (int q = 0; q < ports; ++q) same = same && a.cl().port_flow(q) == p.cl().port_flow(q);
      for (int ct = 0; ct < 2 * a.keys; ++ct) {
        const double fa = a.cl().contact_state(ct).force, fp = p.cl().contact_state(ct).force;
        same = same && fa == fp;
        df = std::max(df, std::fabs(fa - fp));
      }
      if (!same && first < 0) first = n;
    }
    std::printf(
        "[host] strike point of string %d to %.2f (%s%s): first step differing from prepare() %d, "
        "max |dF| %.2e N; T3 service %.2e, prepare %.2e (junctions refactored %d, contact rows %d, "
        "diagonals %d)\n",
        mv.s, mv.x, path == 0 ? "hook" : "update_string_impedances", junction ? ", junction" : "", first, df,
        wa, wp, rep.junctions_refactored ? 1 : 0, rep.contact_rows, rep.contact_diagonals);
    CHECK(first < 0);
    CHECK(wa < 1e-9);
    CHECK(wp < 1e-9);
    CHECK(a.cl().newton_failures() == 0);
  }
}

namespace {
bool same_contact_state(const bdsm::ContactState& x, const bdsm::ContactState& y) {
  return x.force == y.force && x.compression == y.compression && x.rate == y.rate &&
         x.iterations == y.iterations && x.active == y.active && x.converged == y.converged &&
         x.start_compression == y.start_compression && x.free_increment == y.free_increment &&
         x.half_T_b == y.half_T_b && x.warm_start == y.warm_start;
}
}  // namespace

TEST_CASE("the reported contact state after strike-point moves equals an eager refresh's",
          "[host][A2][strike]") {
  // The contact telemetry (ContactState: solve_contact(law, start_compression, free_increment,
  // half_T_b, T, ...) reproduces the force) of an open contact reads its Schur entries with the
  // contacts in contact. Random strike-point moves (G and Y0, not Z) or, as the control, Z changes
  // over 9000 steps with strikes in between, on two identical rigs without a junction, applied
  // between steps; after each, b stores every contact block (refresh_contact_blocks) while a
  // leaves stale rows. Both report the same state at every step. (A move once left the rows of
  // the block's other contacts marked up to date, so an open contact on the moved string read its
  // entry with its in-contact neighbour stale: 1559 differing reports over this scene, the forces
  // equal.)
  const bool strike_points = GENERATE(true, false);
  Rig a(6, 12, 3, false), b(6, 12, 3, false);
  for (Rig* r : {&a, &b}) r->use_strike_hook();
  std::mt19937 rng(9);
  std::uniform_int_distribution<int> pick(0, 11);
  std::uniform_real_distribution<double> f(0.5, 2.0);
  int updates = 0, stale = 0, diffs_force = 0, diffs_state = 0, first_state = -1;
  for (int n = 0; n < 9000; ++n) {
    if (n % 700 == 13) {
      const int s = pick(rng);
      const double scale = f(rng);
      for (Rig* r : {&a, &b}) {
        if (strike_points) {
          r->strikes.set(s, 0.08 + 0.15 * scale);
          REQUIRE(r->cl().stage_string_update(s) == bdsm::Status::ok);
        } else {
          REQUIRE(r->cl().set_string_impedance(s, r->strings[static_cast<std::size_t>(s)]->str.Z() * scale) ==
                  bdsm::Status::ok);
        }
        REQUIRE(r->cl().apply_host_updates() == bdsm::Status::ok);
      }
      b.cl().refresh_contact_blocks();
      ++updates;
      for (int ct = 0; ct < 6; ++ct) stale += a.cl().contact_row_fresh(ct) ? 0 : 1;
    }
    if (n % 1500 == 40) {
      const int k = (n / 1500) % 3;
      for (Rig* r : {&a, &b}) {
        r->cl().set_contact_compression(2 * k, -9e-4);  // the first string's contact closes last
        r->cl().set_contact_compression(2 * k + 1, -4e-4);
        r->strike(k, 3.0);
      }
    }
    a.cl().step();
    b.cl().step();
    for (int ct = 0; ct < 6; ++ct) {
      diffs_force += a.cl().contact_state(ct).force != b.cl().contact_state(ct).force ? 1 : 0;
      if (!same_contact_state(a.cl().contact_state(ct), b.cl().contact_state(ct))) {
        ++diffs_state;
        if (first_state < 0) first_state = n;
      }
    }
  }
  std::printf(
      "[host] %s, incremental against eager contact refresh: %d updates (%d stale rows seen), force "
      "differences %d, reported-state differences %d (first at step %d)\n",
      strike_points ? "strike-point moves" : "Z changes", updates, stale, diffs_force, diffs_state,
      first_state);
  CHECK(updates == 13);
  CHECK(stale > 0);
  CHECK(diffs_force == 0);
  CHECK(diffs_state == 0);
}
