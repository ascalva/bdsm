// T5 for the host update service's table-change path (ADR-0002 step A2), from its second
// adversarial round: a host bank whose modes change rebuilds every block (bank->prepare(),
// build_hosts) under an allocation hook, without allocating.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "rt_probe.hpp"
#include "test_util.hpp"

// T5's hook is rt_probe.cpp's (linked in).
using bdsmtest::rt::g_allocs;
using bdsmtest::rt::g_watch;

namespace {
constexpr double kFs = 48000.0;
struct Toggle {
  bdsm::CBString<double>* str[4] = {};
  bdsm::ModeCoeffs sets[4][2][64];
  int state[4] = {};
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* t = static_cast<Toggle*>(ctx);
    t->state[s] = 1 - t->state[s];
    for (int n = 0; n < t->str[s]->bank().modes(); ++n)
      t->str[s]->bank().set_mode(n, t->sets[s][t->state[s]][n]);
    (void)t->str[s]->prepare();
  }
};
}  // namespace

TEST_CASE("T5 no allocation on the host update service's table-change path", "[rt][T5][host-updates]") {
  bdsmtest::OwnedBank<double> board(16, 3, kFs), hammer(1, 1, kFs), plate(4, 1, kFs);
  bdsm::ModeCoeffs tables[2][16];
  for (int n = 0; n < 16; ++n) {
    REQUIRE(bdsm::design_resonant_mode(70.0 * (n + 1), 20.0, 0.3, kFs, tables[0][n]) == bdsm::Status::ok);
    REQUIRE(bdsm::design_resonant_mode(73.0 * (n + 1), 21.0, 0.32, kFs, tables[1][n]) == bdsm::Status::ok);
    board.bank.set_mode(n, tables[0][n]);
    for (int p = 0; p < 3; ++p) board.bank.set_weight(p, n, std::cos(0.9 * n + 1.3 * p));
  }
  for (int n = 0; n < 4; ++n) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(300.0 * (n + 1), 10.0, 0.05, kFs, c) == bdsm::Status::ok);
    plate.bank.set_mode(n, c);
    plate.bank.set_weight(0, n, 1.0);
  }
  bdsm::ModeCoeffs hc;
  REQUIRE(bdsm::design_rigid_body(0.008, kFs, hc) == bdsm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  bdsm::StringPhysics sp;
  sp.max_modes = 40;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 196.0);
  const int modes = bdsm::string_mode_count(sp, kFs);
  REQUIRE(modes <= 64);
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strs;
  auto toggle = std::make_unique<Toggle>();
  const double m = 0.5 * bdsm::string_mu(sp) * sp.length_m;
  for (int s = 0; s < 4; ++s) {
    strs.push_back(std::make_unique<bdsmtest::OwnedString<double>>(modes, 1, kFs));
    const double pos[1] = {0.125};
    REQUIRE(bdsm::configure_cb_string(strs.back()->str, sp, pos) == bdsm::Status::ok);
    toggle->str[s] = &strs.back()->str;
    for (int n = 0; n < modes; ++n) {
      bdsm::ModeCoeffs& c0 = toggle->sets[s][0][n];
      REQUIRE(bdsm::design_resonant_mode(bdsm::string_mode_freq(sp, n + 1),
                                         bdsm::string_mode_decay(sp, n + 1), m, kFs, c0) == bdsm::Status::ok);
      REQUIRE(bdsm::design_bilinear_mode(c0.mass, c0.damping + 0.5 * c0.mass, c0.stiffness, kFs,
                                         toggle->sets[s][1][n]) == bdsm::Status::ok);
    }
  }
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 4, .ports = 4, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 3},
      kFs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ih = cl.add_bank(&hammer.bank), ip = cl.add_bank(&plate.bank);
  for (int s = 0; s < 4; ++s)
    REQUIRE(cl.add_string(&strs[static_cast<std::size_t>(s)]->str, ib, s % 2, 1.0) == s);
  const bdsm::Term contact[2] = {{cl.bank_port(ih, 0), 1.0}, {cl.string_port(0, 0), -1.0}};
  REQUIRE(cl.add_contact(contact, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == 0);
  const bdsm::Term spring[2] = {{cl.bank_port(ib, 2), 1.0}, {cl.bank_port(ip, 0), -1.0}};
  REQUIRE(cl.add_spring_damper(spring, 2.0e4, 5.0) >= 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_string_commit_hook(&Toggle::commit, toggle.get());
  cl.set_contact_compression(0, -2e-4);
  int topo = 0, updates = 0;
  g_allocs = 0;
  g_watch = true;
  for (int k = 0; k < 8000; ++k) {
    if (k % 1000 == 100) hammer.bank.set_state(0, 0.0, 2.0);
    if (k % 500 == 7) {  // the board's table changes (as a material change would), then a damper move
      const int t = (k / 500) % 2;
      for (int n = 0; n < 16; ++n) board.bank.set_mode(n, tables[t][n]);
      (void)cl.stage_string_update(k % 4);
    }
    if (k % 97 == 5) (void)cl.stage_string_update((k / 97) % 4);
    const std::int64_t before = cl.last_host_update().sample;
    if (k % 3 == 0)
      cl.step<true>();
    else
      cl.step<false>();
    if (cl.last_host_update().sample != before) {
      ++updates;
      topo += cl.last_host_update().topology_rebuild ? 1 : 0;
    }
  }
  g_watch = false;
  std::printf(
      "[host-updates review] T5 table-change path: %d updates (%d with every block built), allocations %ld, "
      "prepared %d\n",
      updates, topo, g_allocs.load(), cl.prepared() ? 1 : 0);
  CHECK(g_allocs.load() == 0);
  CHECK(topo > 0);
  CHECK(cl.prepared());
}
