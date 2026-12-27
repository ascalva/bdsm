// Two-axis bridge (ADR-0002 section 4, step A1): the host block factor and its rank-one
// updates, the board description and its Gram admittance, the signed hammer tilt, and the
// two-axis key's energy audit and polarization coupling.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/synthetic_board.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;

bdsm::StringPhysics ideal_string(double f0, double length) {
  bdsm::StringPhysics s;
  s.length_m = length;
  s.core_diameter_m = 1.0e-3;
  s.youngs_pa = 0.0;
  s.b1 = 0.0;
  s.b2 = 0.0;
  s.tension_n = bdsm::string_tension_for_f0(s, f0);
  return s;
}

/// Per-step balance of a cluster step, normalized as ADR-0001 section 7 (prev_gross carries the
/// previous step's gross work).
template <class T>
double audited_step(bdsm::Cluster<T>& cl, double& prev_gross) {
  const double e0 = cl.energy();
  cl.template step<true>();
  const double e1 = cl.energy();
  const bdsm::ClusterAudit& au = cl.last_audit();
  const double err = (e1 - e0) - (au.ext_work - au.dissipated);
  const double denom =
      std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
  prev_gross = au.gross_work;
  return std::fabs(err) / denom;
}

/// A board bank with `ports` ports and `modes` modes, weights from a smooth pattern (or random
/// signed weights with a seed).
void fill_board(bdsm::ModalBank<double>& b, int seed = -1) {
  std::mt19937 rng(static_cast<unsigned>(seed < 0 ? 1 : seed));
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  for (int n = 0; n < b.modes(); ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(60.0 + 37.0 * n, 3.0 + 0.1 * n, 0.05 + 0.01 * n, kFs, c) ==
            bdsm::Status::ok);
    b.set_mode(n, c);
    for (int p = 0; p < b.ports(); ++p)
      b.set_weight(p, n,
                   seed < 0 ? std::sin((n + 1) * 0.41 * (p + 1)) + 0.1 * std::cos(0.7 * n * p) : u(rng));
  }
  b.prepare();
}

/// The smallest pivot of S = I + Z^1/2 Y Z^1/2 over the loaded host rows (host_Z > 0) with
/// index in [first, last), from host_Y and host_Z: Gaussian elimination in the cluster's row
/// order, whose pivots are the Cholesky factor's L_jj^2. Y_H is zero across hosts, so a range
/// over several hosts gives the smallest of their blocks' pivots. Infinity with no loaded row.
double smallest_pivot(const bdsm::Cluster<double>& cl, int first, int last) {
  std::vector<int> rows;
  for (int a = first; a < last; ++a)
    if (cl.host_Z(a) > 0.0) rows.push_back(a);
  const std::size_t n = rows.size();
  std::vector<double> s(n * n), zr(n);
  for (std::size_t i = 0; i < n; ++i) zr[i] = std::sqrt(cl.host_Z(rows[i]));
  for (std::size_t i = 0; i < n; ++i)
    for (std::size_t j = 0; j < n; ++j)
      s[i * n + j] = (i == j ? 1.0 : 0.0) + zr[i] * cl.host_Y(rows[i], rows[j]) * zr[j];
  double smallest = std::numeric_limits<double>::infinity();
  for (std::size_t k = 0; k < n; ++k) {
    const double p = s[k * n + k];
    smallest = std::min(smallest, p);
    for (std::size_t i = k + 1; i < n; ++i)
      for (std::size_t j = k + 1; j < n; ++j) s[i * n + j] -= s[i * n + k] / p * s[k * n + j];
  }
  return smallest;
}

/// A string for the pivot tests (an ideal string on 16 modes).
std::unique_ptr<bdsmtest::OwnedString<double>> pivot_string(double f0) {
  bdsm::StringPhysics sp = ideal_string(f0, 0.7);
  sp.max_modes = 16;
  auto s = std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs);
  const double pos[1] = {0.13};
  REQUIRE(bdsm::configure_cb_string(s->str, sp, pos) == bdsm::Status::ok);
  return s;
}

}  // namespace

TEST_CASE("the signed hammer tilt is odd to the bit and is M2's map for h >= 0", "[bridge][tilt]") {
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  std::vector<double> hs = {0.0, 0.05, 0.5, 1.0, 1e-300, 0.999999, 0.25};
  for (int i = 0; i < 1000; ++i) hs.push_back(u(rng));
  for (const double h : hs) {
    const double tp = bdsm::hammer_tilt_rad(h);
    const double tm = bdsm::hammer_tilt_rad(-h);
    CHECK(tm == -tp);
    CHECK(std::signbit(tm) != std::signbit(tp));  // the zeros too
    CHECK(tp == std::atan2(h, 1.0 - h));          // M2's map for h >= 0
    CHECK(tp >= 0.0);
    CHECK(tp <= 0.5 * bdsmtest::kPi);
  }
  // +-0.05 now give +-3.01 degrees (M2's atan2(h, 1 - h) gave -2.73 for -0.05).
  CHECK(std::fabs(bdsm::hammer_tilt_rad(-0.05) * 180.0 / bdsmtest::kPi + 3.0128) < 1e-3);
  // The contact rows of +h and -h mirror the horizontal coefficient only.
  bdsm::Term rp[3], rm[3];
  bdsm::TwoAxisBridge<double>::hammer_row(0, 1, 2, 0.05, rp);
  bdsm::TwoAxisBridge<double>::hammer_row(0, 1, 2, -0.05, rm);
  CHECK(rp[0].coeff == 1.0);
  CHECK(rp[1].coeff == rm[1].coeff);
  CHECK(rp[2].coeff == -rm[2].coeff);
  CHECK(rp[2].coeff < 0.0);
  // StringKey takes the signed range [-1, 1].
  bdsm::StringKeySpec ks = bdsm::default_piano_key(60, kFs);
  ks.hammer.horizontal_fraction = -0.05;
  CHECK(bdsm::StringKey<double>::invalid_field(ks) == nullptr);
  ks.hammer.horizontal_fraction = -1.0;
  CHECK(bdsm::StringKey<double>::invalid_field(ks) == nullptr);
}

TEST_CASE("the host block factor matches LU, with the rows of Z = 0 last in bank-port order",
          "[bridge][host]") {
  bdsmtest::OwnedBank<double> board(40, 6, kFs), other(4, 2, kFs);
  fill_board(board.bank);
  fill_board(other.bank);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 4, .ports = 8, .junctions = 2, .contacts = 0, .terms = 4, .host_ports = 6},
      kFs);
  bdsm::Cluster<double>& cl = oc.cluster;
  REQUIRE(cl.add_bank(&board.bank) == 0);
  REQUIRE(cl.add_bank(&other.bank) == 1);
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  const int ports[4] = {4, 1, 3, 5};
  const double weights[4] = {1.0, 0.7, 1.3, 0.0};  // weight 0: a row with Z = 0
  for (int i = 0; i < 4; ++i) {
    bdsm::StringPhysics sp = ideal_string(110.0 * (1.0 + 0.37 * i), 0.6);
    sp.max_modes = 24;
    strings.push_back(
        std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs));
    const double pos[1] = {0.13};
    REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
    REQUIRE(cl.add_string(&strings.back()->str, 0, ports[i], weights[i]) == i);
  }
  for (int j = 0; j < 2; ++j) {
    const bdsm::Term row[2] = {{cl.bank_port(0, 2 * j), 1.0}, {cl.bank_port(1, j), -1.0}};
    REQUIRE(cl.add_spring_damper(row, 3e3, 0.4) == j);
  }
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  const int H = cl.host_ports();
  REQUIRE(H == 6);
  const int order[6] = {1, 3, 4, 0, 2, 5};  // loaded rows, then Z = 0, each by bank port
  for (int a = 0; a < H; ++a) {
    CHECK(cl.host_bank_port(a) == order[a]);
    CHECK((cl.host_Z(a) > 0.0) == (a < 3));
  }
  // Reference: M = (I + Y Z)^-1 by LU, MY = M Y.
  std::vector<double> A(36), Mref(36), MYref(36), x(6);
  std::vector<int> piv(6);
  for (int i = 0; i < H; ++i)
    for (int j = 0; j < H; ++j) A[i * H + j] = (i == j ? 1.0 : 0.0) + cl.host_Y(i, j) * cl.host_Z(j);
  REQUIRE(bdsm::la::lu_factor(A.data(), H, piv.data()));
  for (int c = 0; c < H; ++c) {
    for (int i = 0; i < H; ++i) x[i] = i == c ? 1.0 : 0.0;
    bdsm::la::lu_solve(A.data(), piv.data(), H, x.data());
    for (int i = 0; i < H; ++i) Mref[i * H + c] = x[i];
  }
  double scale = 0.0, err_my = 0.0, err_m = 0.0;
  for (int i = 0; i < H; ++i)
    for (int j = 0; j < H; ++j) {
      double s = 0.0;
      for (int k = 0; k < H; ++k) s += Mref[i * H + k] * cl.host_Y(k, j);
      MYref[i * H + j] = s;
      scale = std::max(scale, std::fabs(s));
    }
  for (int i = 0; i < H; ++i)
    for (int j = 0; j < H; ++j) {
      err_my = std::max(err_my, std::fabs(cl.host_MY(i, j) - MYref[i * H + j]));
      err_m = std::max(err_m, std::fabs(cl.host_M(i, j) - Mref[i * H + j]));
      CHECK(cl.host_MY(i, j) == cl.host_MY(j, i));
    }
  std::printf(
      "[bridge] block factor vs LU (H = 6, 3 rows with Z = 0): MY %.2e relative, M %.2e; min pivot %.6f\n",
      err_my / scale, err_m, cl.host_min_pivot());
  CHECK(err_my <= 1e-14 * scale);
  CHECK(err_m <= 1e-14);
  CHECK(cl.host_min_pivot() >= 1.0);
  // The elimination is exact: T3 per step with external efforts on strings and ports.
  double prev = 0.0, worst = 0.0;
  for (int k = 0; k < 4000; ++k) {
    if (k % 97 == 3) cl.external_string_effort(k % 4, 0, 0.2);
    if (k % 61 == 7) cl.external_bank_effort(0, k % 6, 0.05);
    worst = std::max(worst, audited_step(cl, prev));
  }
  CHECK(worst < 1e-9);
}

TEST_CASE("host_min_pivot() is the smallest pivot of the loaded blocks: 1 with none, 0 with no factor",
          "[bridge][host][pivot]") {
  // The two-axis key's block (v_k, h_k, dense with rocking) on the placeholder board. The
  // accessor reported min(1, smallest pivot), so 1 for every passive host.
  {
    const bdsm::SyntheticBoardSpec spec;
    bdsm::HeapArena arena(bdsm::SyntheticBoard::required_bytes(spec));
    bdsm::SyntheticBoard sb;
    REQUIRE(sb.init(arena, spec) == bdsm::Status::ok);
    const bdsm::BoardDescription d = sb.description();
    for (const int note : {60, 96}) {
      bdsm::BridgeKeySpec ks = bdsm::default_bridge_key(note, kFs, sb.segment_of_note(note));
      ks.output = bdsm::BridgeKeyOutput::volume_velocity;  // the synthetic board has no mics
      bdsm::HeapArena karena(bdsm::BridgeKey<double>::required_bytes(ks, d));
      auto key = std::make_unique<bdsm::BridgeKey<double>>();
      REQUIRE(key->init(karena, ks, d) == bdsm::Status::ok);
      const bdsm::Cluster<double>& cl = key->cluster();
      const double pivot = smallest_pivot(cl, 0, cl.host_ports());
      std::printf("[bridge] two-axis key %d: host_min_pivot() %.6f, smallest pivot computed here %.6f\n",
                  note, cl.host_min_pivot(), pivot);
      CHECK(pivot > 1.0 + 1e-6);
      CHECK(std::fabs(cl.host_min_pivot() - pivot) <= 1e-12 * pivot);
    }
  }
  // Two hosts, each with loaded rows (and a row with Z = 0 on the first): the smallest pivot of
  // both blocks. The second block's light strings put it there.
  bdsmtest::OwnedBank<double> board(40, 6, kFs), other(12, 4, kFs);
  fill_board(board.bank);
  fill_board(other.bank, 5);
  {
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 2, .strings = 5, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 5},
        kFs);
    bdsm::Cluster<double>& cl = oc.cluster;
    CHECK(cl.host_min_pivot() == 0.0);  // no factor before the first build
    REQUIRE(cl.add_bank(&board.bank) == 0);
    REQUIRE(cl.add_bank(&other.bank) == 1);
    std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
    const int banks[5] = {0, 0, 0, 1, 1};
    const int ports[5] = {4, 1, 2, 3, 0};
    const double weights[5] = {1.0, 0.7, 0.0, 0.2, 0.15};
    for (int i = 0; i < 5; ++i) {
      strings.push_back(pivot_string(98.0 * (1.0 + 0.29 * i)));
      REQUIRE(cl.add_string(&strings.back()->str, banks[i], ports[i], weights[i]) == i);
    }
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    REQUIRE(cl.host_ports() == 5);  // host 0: rows 0-1 loaded, row 2 with Z = 0; host 1: rows 3-4
    const double first = smallest_pivot(cl, 0, 3);
    const double second = smallest_pivot(cl, 3, 5);
    std::printf("[bridge] two hosts: host_min_pivot() %.9f, the blocks' smallest pivots %.9f, %.9f\n",
                cl.host_min_pivot(), first, second);
    CHECK(second > 1.0 + 1e-6);
    CHECK(first > second);
    CHECK(std::fabs(cl.host_min_pivot() - second) <= 1e-12 * second);
  }
  // No loaded row: 1. A host whose only row has Z = 0 (a string of weight 0), and no host.
  for (const int host : {0, -1}) {
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1},
        kFs);
    REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
    auto str = pivot_string(110.0);
    REQUIRE(oc.cluster.add_string(&str->str, host, 2, 0.0) == 0);
    REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
    CHECK(oc.cluster.host_ports() == (host == 0 ? 1 : 0));
    CHECK(oc.cluster.host_min_pivot() == 1.0);
  }
  // A failed build leaves no factor (0), not the previous build's pivot: three loaded rows on a
  // capacity of two.
  {
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 3, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 2},
        kFs);
    REQUIRE(oc.cluster.add_bank(&board.bank) == 0);
    std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
    for (int i = 0; i < 3; ++i) strings.push_back(pivot_string(130.0 + 40.0 * i));
    REQUIRE(oc.cluster.add_string(&strings[0]->str, 0, 0, 1.0) == 0);
    REQUIRE(oc.cluster.add_string(&strings[1]->str, 0, 3, 1.0) == 1);
    REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
    CHECK(oc.cluster.host_min_pivot() > 1.0);
    REQUIRE(oc.cluster.add_string(&strings[2]->str, 0, 5, 1.0) == 2);
    CHECK(oc.cluster.prepare() == bdsm::Status::out_of_memory);
    CHECK(oc.cluster.host_min_pivot() == 0.0);
  }
  // A build the pivot check refuses (an active bank: one mode with y0 < 0, so Y_H is not
  // positive semidefinite) reports the smallest pivot it reached; one whose factorization
  // breaks down (S <= 0) reports 0.
  for (const double s : {0.75, -1.0}) {
    auto str = pivot_string(110.0);
    REQUIRE(str->str.prepare() == bdsm::Status::ok);
    bdsmtest::OwnedBank<double> active(1, 1, kFs);
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(80.0, 3.0, 0.05, kFs, c) == bdsm::Status::ok);
    c.y0 = (s - 1.0) / str->str.Z();  // S = 1 + Z y0 = s
    active.bank.set_mode(0, c);
    active.bank.set_weight(0, 0, 1.0);
    active.bank.prepare();
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 1, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 1},
        kFs);
    REQUIRE(oc.cluster.add_bank(&active.bank) == 0);
    REQUIRE(oc.cluster.add_string(&str->str, 0, 0, 1.0) == 0);
    CHECK(oc.cluster.prepare() == bdsm::Status::unstable);
    CHECK(std::fabs(oc.cluster.host_min_pivot() - (s > 0.0 ? s : 0.0)) <= 1e-12);
  }
}

TEST_CASE("rank-one host updates agree with a full rebuild after 1000 random updates",
          "[bridge][host][rank1]") {
  constexpr int H = 32;
  bdsmtest::OwnedBank<double> board(80, H, kFs);
  fill_board(board.bank);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 2 * H, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = H},
      kFs);
  bdsm::Cluster<double>& cl = oc.cluster;
  REQUIRE(cl.add_bank(&board.bank) == 0);
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  std::vector<double> k0;
  for (int i = 0; i < 2 * H; ++i) {
    bdsm::StringPhysics sp = ideal_string(55.0 * std::pow(2.0, i / 12.0), 1.2 - 0.012 * i);
    sp.max_modes = 12;
    strings.push_back(
        std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs));
    const double pos[1] = {0.12};
    REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
    REQUIRE(cl.add_string(&strings.back()->str, 0, i % H, 1.0) == i);
    k0.push_back(strings.back()->str.boundary_stiffness());
  }
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  for (int k = 0; k < 64; ++k) cl.step();
  cl.set_host_refresh_updates(1 << 20);
  std::mt19937 rng(2026);
  std::uniform_int_distribution<int> pick(0, 2 * H - 1);
  std::uniform_real_distribution<double> factor(0.25, 4.0);
  auto change = [&](int s) {
    bdsm::CBString<double>& str = strings[static_cast<std::size_t>(s)]->str;
    str.set_boundary(str.boundary_mass(), k0[static_cast<std::size_t>(s)] * factor(rng));
    REQUIRE(str.prepare() == bdsm::Status::ok);
    const int one[1] = {s};
    REQUIRE(cl.update_string_impedances(one) == bdsm::Status::ok);
  };
  for (int u = 0; u < 1000; ++u) {
    change(pick(rng));
    if (u % 100 == 0) cl.step();
  }
  CHECK(cl.host_updates() == 1000);
  std::vector<double> my(H * H);
  double scale = 0.0;
  for (int i = 0; i < H; ++i)
    for (int j = 0; j < H; ++j) {
      my[i * H + j] = cl.host_MY(i, j);
      scale = std::max(scale, std::fabs(my[i * H + j]));
      CHECK(cl.host_MY(i, j) == cl.host_MY(j, i));
    }
  REQUIRE(cl.prepare() == bdsm::Status::ok);  // the full rebuild
  double drift = 0.0;
  for (int i = 0; i < H; ++i)
    for (int j = 0; j < H; ++j) drift = std::max(drift, std::fabs(my[i * H + j] - cl.host_MY(i, j)));
  std::printf("[bridge] 1000 rank-one updates at H = 32 against a rebuild: %.2e relative (min pivot %.4f)\n",
              drift / scale, cl.host_min_pivot());
  CHECK(drift <= 1e-12 * scale);
  // The default refresh: a rebuild after kHostRefreshUpdates updates.
  cl.set_host_refresh_updates(0);
  for (int u = 0; u < 70; ++u) change(pick(rng));
  // Updates 1-64 accumulate, the 65th is a rebuild (the count restarts), 66-70 accumulate.
  CHECK(cl.host_updates() == 70 - bdsm::Cluster<double>::kHostRefreshUpdates - 1);
  CHECK(cl.update_string_impedances(std::span<const int>{}) == bdsm::Status::ok);
  const int bad[1] = {2 * H};
  CHECK(cl.update_string_impedances(bad) == bdsm::Status::invalid_argument);
}

// Claim: a specification of the study's board that no board can have is refused, by the name of its first bad
// field, and builds nothing; one whose plate has no mode up to its limit builds nothing either, though each
// of its fields is good.
TEST_CASE("the synthetic board refuses what is no board, naming the field", "[bridge][board]") {
  using Spec = bdsm::SyntheticBoardSpec;
  const auto builds_nothing = [](const Spec& s) {
    CHECK(bdsm::SyntheticBoard::mode_count(s) == 0);
    CHECK(bdsm::SyntheticBoard::required_bytes(s) == 0);
    bdsm::HeapArena arena(1 << 20);
    bdsm::SyntheticBoard sb;
    CHECK(sb.init(arena, s) == bdsm::Status::invalid_argument);
    CHECK_FALSE(sb.ready());
    CHECK(arena.used() == 0);
  };
  const auto refused = [&](const char* name, auto edit) {
    Spec s;
    edit(s);
    INFO(name);
    const char* const field = bdsm::invalid_field(s);
    REQUIRE(field != nullptr);
    CHECK(std::string_view(field) == name);
    builds_nothing(s);
  };
  REQUIRE(bdsm::invalid_field(Spec{}) == nullptr);
  const double nan = std::nan("");
  refused("a_m", [](Spec& s) { s.a_m = 0.0; });
  refused("b_m", [&](Spec& s) { s.b_m = nan; });
  refused("thickness_m", [](Spec& s) { s.thickness_m = -0.009; });
  refused("density_kg_m3", [](Spec& s) { s.density_kg_m3 = 0.0; });
  refused("e_long_pa", [](Spec& s) { s.e_long_pa = 0.0; });
  refused("e_radial_pa", [](Spec& s) { s.e_radial_pa = 0.0; });
  refused("g_lr_pa", [](Spec& s) { s.g_lr_pa = 0.0; });
  refused("nu_lr", [](Spec& s) { s.nu_lr = -0.1; });
  refused("rib_stiffness", [](Spec& s) { s.rib_stiffness = 0.0; });
  refused("rib_mass", [](Spec& s) { s.rib_mass = 0.0; });
  refused("loss_factor", [](Spec& s) { s.loss_factor = 2.0; });
  refused("fmax_hz", [](Spec& s) { s.fmax_hz = 0.0; });
  refused("margin_m", [](Spec& s) { s.margin_m = 0.5 * s.b_m; });
  refused("segments", [](Spec& s) { s.segments = Spec::kMaxSegments + 1; });
  refused("bass_segments", [](Spec& s) { s.bass_segments = 0; });
  refused("bass_segments", [](Spec& s) { s.bass_segments = s.segments; });  // none for the treble bridge
  refused("samples_per_segment", [](Spec& s) { s.samples_per_segment = 0; });
  refused("lever_treble_m", [&](Spec& s) { s.lever_treble_m = nan; });
  refused("lever_bass_m", [&](Spec& s) { s.lever_bass_m = nan; });
  refused("rocking_scale", [](Spec& s) { s.rocking_scale = -1.0; });

  Spec too_low;
  too_low.fmax_hz = 1.0;  // below the plate's lowest mode
  REQUIRE(bdsm::invalid_field(too_low) == nullptr);
  builds_nothing(too_low);
}

TEST_CASE("the synthetic board's segment admittance is a Gram matrix, dense with rocking",
          "[bridge][board]") {
  const bdsm::SyntheticBoardSpec spec;
  REQUIRE(bdsm::SyntheticBoard::mode_count(spec) == 182);  // the stand-in's count up to 1500 Hz
  bdsm::HeapArena arena(bdsm::SyntheticBoard::required_bytes(spec));
  bdsm::SyntheticBoard sb;
  REQUIRE(sb.init(arena, spec) == bdsm::Status::ok);
  // ADR-0002 4.4's assignment: C4 on segment 9; the bridges split at G2.
  CHECK(sb.segment_of_note(21) == 0);
  CHECK(sb.segment_of_note(42) == 5);
  CHECK(sb.segment_of_note(43) == 6);
  CHECK(sb.segment_of_note(60) == 9);
  CHECK(sb.segment_of_note(108) == 15);
  const bdsm::BoardDescription d = sb.description();
  REQUIRE(bdsm::invalid_board_field(d, kFs) == nullptr);
  bdsm::HeapArena barena(bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(barena, d, kFs) == bdsm::Status::ok);
  const bdsm::ModalBank<double>& b = br.board();
  REQUIRE(b.ports() == 32);
  // Y_H = W diag(y0) W^T: the bank's Y0 is exactly that sum.
  double worst = 0.0;
  for (int p = 0; p < 32; ++p)
    for (int q = 0; q < 32; ++q) {
      double s = 0.0;
      for (int n = 0; n < b.modes(); ++n) s = bdsm::fmadd(b.weight(p, n) * b.weight(q, n), b.y0(n), s);
      worst = std::max(worst, std::fabs(s - b.Y0(p, q)) / std::max(1e-300, std::fabs(b.Y0(p, p))));
    }
  CHECK(worst <= 1e-15);
  // Rocking couples the axes, but no segment is the shared degree of freedom (|rho| = 1).
  double rho_max = 0.0;
  int dense = 0;
  for (int k = 0; k < 16; ++k) {
    const double yvv = b.Y0(br.vertical_port(k), br.vertical_port(k));
    const double yhh = b.Y0(br.horizontal_port(k), br.horizontal_port(k));
    const double yvh = b.Y0(br.vertical_port(k), br.horizontal_port(k));
    REQUIRE(yvv > 0.0);
    REQUIRE(yhh > 0.0);
    rho_max = std::max(rho_max, std::fabs(yvh) / std::sqrt(yvv * yhh));
    dense += yvh != 0.0 ? 1 : 0;
  }
  CHECK(dense == 16);
  CHECK(rho_max < 0.99);
  // C4's segment: kappa_h = Re Y_hh / Re Y_vv and |Y_vh| / |Y_vv| of the continuous mobility at
  // 261.6 Hz (ADR-0002 4.2: 0.098 for |Y_vh|/|Y_vv| at C4; kappa_h 0.12 median over 200-400 Hz).
  {
    const int k = sb.segment_of_note(60);
    const double w = 2.0 * bdsmtest::kPi * 261.6;
    std::complex<double> yvv, yhh, yvh;
    for (int n = 0; n < d.modes; ++n) {
      const double wn = 2.0 * bdsmtest::kPi * d.freq_hz[n];
      const double sg = d.decay_per_s[n];
      const double w0sq = wn * wn + sg * sg;  // undamped omega^2 from the damped pole
      const std::complex<double> y =
          std::complex<double>(0.0, w) / (d.mass_kg[n] * std::complex<double>(w0sq - w * w, 2.0 * sg * w));
      const double wv = d.w_vertical[k * d.modes + n];
      const double wh = d.w_horizontal[k * d.modes + n];
      yvv += wv * wv * y;
      yhh += wh * wh * y;
      yvh += wv * wh * y;
    }
    const double kappa = yhh.real() / yvv.real();
    const double ratio = std::abs(yvh) / std::abs(yvv);
    std::printf("[bridge] synthetic board, C4 segment %d at 261.6 Hz: kappa_h %.3f, |Y_vh|/|Y_vv| %.3f\n", k,
                kappa, ratio);
    CHECK(kappa > 0.0);
    CHECK(kappa < 1.0);
    CHECK(ratio > 0.0);
  }
  // Passive for any weights: random signed weights on 32 rows, every row loaded, pivots >= 1.
  for (int seed = 1; seed <= 3; ++seed) {
    bdsmtest::OwnedBank<double> rb(64, 32, kFs);
    fill_board(rb.bank, seed);
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 32, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 32},
        kFs);
    REQUIRE(oc.cluster.add_bank(&rb.bank) == 0);
    std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
    for (int i = 0; i < 32; ++i) {
      bdsm::StringPhysics sp = ideal_string(80.0 + 13.0 * i, 0.9);
      sp.max_modes = 8;
      strings.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(sp, kFs), 1, kFs));
      const double pos[1] = {0.1};
      REQUIRE(bdsm::configure_cb_string(strings.back()->str, sp, pos) == bdsm::Status::ok);
      REQUIRE(oc.cluster.add_string(&strings.back()->str, 0, i, 1.0) == i);
    }
    REQUIRE(oc.cluster.prepare() == bdsm::Status::ok);
    CHECK(oc.cluster.host_min_pivot() >= 1.0 - 1e-12);
  }
}

namespace {

/// One string's two polarizations on a board bank, built by hand: the vertical on port vport,
/// the horizontal on hport with weight wh (-1: unattached), optionally struck by a hammer.
struct HandKey {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::CBString<double> s[2];
  bdsm::ModalBank<double> hammer;
  bdsm::Cluster<double> cl;
  int contact = -1;

  HandKey(bdsm::ModalBank<double>& board, int vport, int hport, double wh, const bdsm::StringKeySpec& ks) {
    const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(ks, 0, 0);
    const int modes = bdsm::string_mode_count(sp, kFs);
    const bdsm::Cluster<double>::Capacity cap{
        .banks = 2, .strings = 2, .ports = 3, .junctions = 0, .contacts = 1, .terms = 3, .host_ports = 2};
    arena = std::make_unique<bdsm::HeapArena>(2 * bdsm::CBString<double>::required_bytes(modes, 2) +
                                              bdsm::ModalBank<double>::required_bytes(1, 1) +
                                              bdsm::Cluster<double>::required_bytes(cap) + 1024);
    const double pos[2] = {ks.hammer.strike_position, ks.pickup_position};
    for (int pol = 0; pol < 2; ++pol) {
      REQUIRE(s[pol].init(*arena, modes, 2, kFs) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(s[pol], bdsm::StringKey<double>::polarized(ks, 0, pol), pos) ==
              bdsm::Status::ok);
    }
    REQUIRE(hammer.init(*arena, 1, 1, kFs) == bdsm::Status::ok);
    bdsm::ModeCoeffs hc;
    REQUIRE(bdsm::design_rigid_body(ks.hammer.mass_kg, kFs, hc) == bdsm::Status::ok);
    hammer.set_mode(0, hc);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    REQUIRE(cl.init(*arena, cap, kFs) == bdsm::Status::ok);
    REQUIRE(cl.add_bank(&board) == 0);
    REQUIRE(cl.add_bank(&hammer) == 1);
    REQUIRE(cl.add_string(&s[0], 0, vport, 1.0) == 0);
    REQUIRE(cl.add_string(&s[1], hport >= 0 ? 0 : -1, std::max(hport, 0), wh) == 1);
    bdsm::Term row[3];
    bdsm::TwoAxisBridge<double>::hammer_row(cl.bank_port(1, 0), cl.string_port(0, 0), cl.string_port(1, 0),
                                            ks.hammer.horizontal_fraction, row);
    contact = cl.add_contact(row, ks.hammer.felt_law());
    REQUIRE(contact == 0);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    cl.set_contact_compression(contact, -ks.hammer.catch_distance_m);
  }
  void strike(double v) {
    cl.set_contact_compression(contact, -2.0 * v / kFs);
    hammer.set_state(0, 0.0, v);
  }
};

/// A synthetic two-axis board (rocking scale s_r) built into its own arena.
struct Board {
  bdsm::HeapArena arena{1 << 22};
  bdsm::SyntheticBoard sb;
  bdsm::TwoAxisBridge<double> br;
  explicit Board(double rocking) {
    bdsm::SyntheticBoardSpec spec;
    spec.rocking_scale = rocking;
    REQUIRE(sb.init(arena, spec) == bdsm::Status::ok);
    REQUIRE(br.init(arena, sb.description(), kFs) == bdsm::Status::ok);
  }
};

/// The board stand-in (BridgeKey's default board) with rocking scale s_r, as Board.
struct StandinTestBoard {
  bdsm::HeapArena arena{1 << 23};
  bdsm::StandinBoard sb;
  bdsm::TwoAxisBridge<double> br;
  explicit StandinTestBoard(double rocking) {
    bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
    spec.bridges.rocking_scale = rocking;
    REQUIRE(sb.init(arena, spec) == bdsm::Status::ok);
    REQUIRE(br.init(arena, sb.description(), kFs) == bdsm::Status::ok);
  }
};

/// Largest |volume velocity| over n steps.
double run_volume(HandKey& hk, const bdsm::TwoAxisBridge<double>& br, int n) {
  double peak = 0.0;
  for (int k = 0; k < n; ++k) {
    hk.cl.step();
    peak = std::max(peak, std::fabs(br.volume_velocity()));
  }
  return peak;
}

}  // namespace

namespace {

template <class B>
void dark_mode_case(const char* name) {
  // One C4 string, detune 0, no strike: both polarizations start in their fundamental, in M2's
  // dark combination -w y_v + y_h (w = sqrt 0.1): on one shared row it exerts no net force.
  bdsm::StringKeySpec ks = bdsm::default_piano_key(60, kFs);
  ks.polarization_detune_cents = 0.0;
  const double w = std::sqrt(0.1);
  const double v0 = 1e-2;
  auto start = [&](HandKey& hk, double av, double ah) {
    hk.s[0].bank().set_state(0, 0.0, av * v0);
    hk.s[1].bank().set_state(0, 0.0, ah * v0);
    hk.cl.sync_boundaries();
  };
  const int n = static_cast<int>(0.2 * kFs);
  B shared_board(0.0);  // M2's shared degree of freedom: both polarizations on v_k
  const int k = shared_board.sb.segment_of_note(60);
  HandKey shared(shared_board.br.board(), k, k, w, ks);
  start(shared, -w, 1.0);
  const double dark = run_volume(shared, shared_board.br, n);
  B rock_board(1.0);  // two axes with rocking
  HandKey two_axis(rock_board.br.board(), rock_board.br.vertical_port(k), rock_board.br.horizontal_port(k),
                   1.0, ks);
  start(two_axis, -w, 1.0);
  const double lit = run_volume(two_axis, rock_board.br, n);
  B ref_board(1.0);  // the vertical alone, the same energy
  HandKey ref(ref_board.br.board(), ref_board.br.vertical_port(k), ref_board.br.horizontal_port(k), 1.0, ks);
  start(ref, std::sqrt(1.0 + w * w), 0.0);
  const double vertical = run_volume(ref, ref_board.br, n);
  std::printf(
      "[bridge] %s: dark combination, peak volume velocity vs the vertical alone: shared row %.1f dB, two "
      "axes "
      "with rocking %.1f dB\n",
      name, 20.0 * std::log10(std::max(dark, 1e-300) / vertical), 20.0 * std::log10(lit / vertical));
  CHECK(dark <= 1e-10 * vertical);  // exactly dark up to rounding
  CHECK(lit >= 1e-4 * vertical);    // above -80 dB: no dark mode
}

template <class B>
void bit_identity_case() {
  bdsm::StringKeySpec ks = bdsm::default_piano_key(60, kFs);
  ks.polarization_detune_cents = 0.0;
  B two(0.0);  // 32 ports, horizontal rows with zero weights
  const int k = two.sb.segment_of_note(60);
  const bdsm::BoardDescription d = two.sb.description();
  // A vertical-only bank: the same modes and vertical weights on 16 ports.
  bdsmtest::OwnedBank<double> vonly(d.modes, d.segments, kFs);
  for (int n = 0; n < d.modes; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(d.freq_hz[n], d.decay_per_s[n], d.mass_kg[n], kFs, c) ==
            bdsm::Status::ok);
    vonly.bank.set_mode(n, c);
    for (int s = 0; s < d.segments; ++s) vonly.bank.set_weight(s, n, d.w_vertical[s * d.modes + n]);
  }
  vonly.bank.prepare();
  HandKey a(two.br.board(), two.br.vertical_port(k), two.br.horizontal_port(k), 1.0, ks);
  HandKey b(vonly.bank, k, -1, 1.0, ks);  // the horizontal on a fixed end
  a.strike(3.0);
  b.strike(3.0);
  int differ = 0;
  for (int i = 0; i < 9600; ++i) {
    a.cl.step();
    b.cl.step();
    const double ya = two.br.board().flow_end(two.br.vertical_port(k));
    const double yb = vonly.bank.flow_end(k);
    differ += (ya == yb) ? 0 : 1;  // == treats +0 and -0 alike
  }
  CHECK(differ == 0);
  CHECK(two.br.board().flow_end(two.br.horizontal_port(k)) == 0.0);
}

}  // namespace

TEST_CASE("rocking leaves no exact dark mode: the horizontal polarization reaches the board",
          "[bridge][dark]") {
  dark_mode_case<Board>("draft geometry");
  dark_mode_case<StandinTestBoard>("stand-in");
}

TEST_CASE("with zero rocking weights the vertical output is bit-identical to a vertical-only bridge",
          "[bridge][regression]") {
  SECTION("the draft geometry") { bit_identity_case<Board>(); }
  SECTION("the stand-in") { bit_identity_case<StandinTestBoard>(); }
}

TEST_CASE("the FDN drive buffer is a drive sink: channels by element, frames by sample", "[bridge][fdn]") {
  static_assert(bdsm::FdnDriveSink<bdsm::FdnDriveBuffer>);
  bdsm::HeapArena arena(bdsm::FdnDriveBuffer::required_bytes(32, 4));
  bdsm::FdnDriveBuffer buf;
  REQUIRE(buf.init(arena, 32, 4) == bdsm::Status::ok);
  CHECK(buf.drive_channels() == 32);
  buf.add_drive(3, 0.5);
  buf.add_drive(3, 0.25);  // accumulates within a sample
  buf.add_drive(16 + 3, -1.0);
  buf.add_drive(32, 9.0);  // ignored: no such channel
  buf.end_drive_sample();
  buf.add_drive(0, 2.0);
  buf.end_drive_sample();
  CHECK(buf.frames_written() == 2);
  CHECK(buf.at(0, 3) == 0.75f);
  CHECK(buf.at(0, 19) == -1.0f);
  CHECK(buf.at(1, 0) == 2.0f);
  CHECK(buf.at(1, 3) == 0.0f);
  for (int i = 0; i < 10; ++i) buf.end_drive_sample();
  buf.add_drive(0, 1.0);  // past the last frame: ignored
  CHECK(buf.frames_written() == 4);
  buf.rewind();
  CHECK(buf.frames_written() == 0);
  CHECK(buf.at(0, 3) == 0.0f);
  bdsm::FdnDriveBuffer none;
  CHECK(none.init(arena, 0, 4) == bdsm::Status::invalid_argument);
  CHECK(none.drive_channels() == 0);
}
