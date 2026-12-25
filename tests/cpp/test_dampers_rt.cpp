// T5 for the dampers (ADR-0002 step A3): the control layer driving the dashpots through the host
// update service (ticks, note-on lifts at event samples, release ramps, half-pedal, sostenuto)
// and the cluster stepping damped strings (a layout run and a per-bank string), under a global
// operator new hook, without allocating.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "rt_probe.hpp"
#include "test_util.hpp"

// T5's hook is rt_probe.cpp's (linked in).
using bdsmtest::rt::g_allocs;
using bdsmtest::rt::g_watch;

namespace {
constexpr double kFs = 48000.0;
using T = bdsm::sample_t;

struct Piano : bdsm::ControlSink {
  static constexpr int kKeys = 4;
  const int notes[kKeys] = {33, 48, 60, 72};
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> board;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str[kKeys];
  bdsm::ModalBank<T> hammer[kKeys];
  bdsm::Cluster<T> cluster;
  bdsm::DamperDriver<T> drv;
  bdsm::ControlLayer ctl;
  double sink = 0.0;

  Piano() {
    arena = std::make_unique<bdsm::HeapArena>(std::size_t{1} << 22);
    REQUIRE(board.init(*arena, 8, 2, kFs) == bdsm::Status::ok);
    for (int n = 0; n < 8; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(70.0 + 41.0 * n, 4.0, 0.2, kFs, c) == bdsm::Status::ok);
      board.set_mode(n, c);
      board.set_weight(0, n, std::sin(0.7 * (n + 1)));
      board.set_weight(1, n, std::cos(0.4 * (n + 1)));
    }
    board.prepare();
    REQUIRE(layout.init(*arena, bdsm::StringLayout<T>::Capacity{3, 3 * 24, 3}) == bdsm::Status::ok);
    REQUIRE(cluster.init(*arena,
                         bdsm::Cluster<T>::Capacity{.banks = 1 + kKeys,
                                                    .strings = kKeys,
                                                    .ports = 2 * kKeys,
                                                    .junctions = 0,
                                                    .contacts = kKeys,
                                                    .terms = 2 * kKeys,
                                                    .host_ports = 2},
                         kFs) == bdsm::Status::ok);
    REQUIRE(drv.init(*arena, cluster, kKeys, 69) == bdsm::Status::ok);
    REQUIRE(cluster.add_bank(&board) == 0);
    for (int k = 0; k < kKeys; ++k) {
      bdsm::StringPhysics sp = bdsm::default_piano_key(notes[k], kFs).strings[0];
      sp.max_modes = 24;
      const int m = bdsm::string_mode_count(sp, kFs);
      // Three strings in the layout (one run), the last from the arena (the per-bank path).
      REQUIRE((k < 3 ? str[k].init(layout, m, 2, kFs) : str[k].init(*arena, m, 2, kFs)) == bdsm::Status::ok);
      const bdsm::DamperKeySpec dk = bdsm::default_piano_damper(notes[k]);
      const double pos[2] = {0.125, dk.position};
      REQUIRE(bdsm::configure_cb_string(str[k], sp, pos) == bdsm::Status::ok);
      const double c = bdsm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
      REQUIRE(bdsm::configure_damper(str[k], sp, 1, dk, c) == bdsm::Status::ok);
      REQUIRE(cluster.add_string(&str[k], 0, k % 2) == k);
      REQUIRE(drv.add_string(notes[k] - 21, k, &str[k], c) == bdsm::Status::ok);
    }
    for (int k = 0; k < kKeys; ++k) {
      bdsm::ModeCoeffs hc;
      REQUIRE(bdsm::design_rigid_body(0.008, kFs, hc) == bdsm::Status::ok);
      REQUIRE(hammer[k].init(*arena, 1, 1, kFs) == bdsm::Status::ok);
      hammer[k].set_mode(0, hc);
      hammer[k].set_weight(0, 0, 1.0);
      hammer[k].prepare();
      const int hb = cluster.add_bank(&hammer[k]);
      const bdsm::Term row[2] = {{cluster.bank_port(hb, 0), 1.0}, {cluster.string_port(k, 0), -1.0}};
      REQUIRE(cluster.add_contact(row, bdsm::HammerSpec{}.felt_law()) == k);
    }
    REQUIRE(cluster.prepare() == bdsm::Status::ok);
    REQUIRE(cluster.string_runs() == 1);
    for (int k = 0; k < kKeys; ++k) cluster.set_contact_compression(k, -4e-4);
    drv.attach();
    REQUIRE(ctl.configure(bdsm::piano_control_spec(), kFs) == bdsm::Status::ok);
  }
  void render(int, int count) noexcept {
    for (int i = 0; i < count; ++i) {
      cluster.step();
      sink += board.flow_end(0);
    }
  }
  void on_tick(const bdsm::ControlFrame& f) noexcept { drv.on_tick(f); }
  void on_throw(const bdsm::HammerThrow& t) noexcept {
    if (t.damper >= 0) (void)drv.lift_now(t.damper);
    for (int k = 0; k < kKeys; ++k)
      if (notes[k] == t.key) {
        cluster.set_contact_compression(k, -4e-4);
        hammer[k].set_state(0, 0.0, t.speed_mps);
      }
  }
};

bdsm::TimedMidi msg(int offset, int b0, int b1, int b2) {
  bdsm::TimedMidi m;
  m.offset = offset;
  m.size = 3;
  m.bytes[0] = static_cast<std::uint8_t>(b0);
  m.bytes[1] = static_cast<std::uint8_t>(b1);
  m.bytes[2] = static_cast<std::uint8_t>(b2);
  return m;
}
}  // namespace

TEST_CASE("T5 no allocation in the dampers: ticks, note-on lifts, ramps, pedals", "[rt][T5][dampers]") {
  auto p = std::make_unique<Piano>();
  // One block's events per block index (built before watching).
  std::vector<std::vector<bdsm::TimedMidi>> blocks(240);
  blocks[1] = {msg(17, 0x90, 48, 100), msg(40, 0x90, 60, 90)};
  blocks[10] = {msg(3, 0xB0, 64, 64)};
  blocks[20] = {msg(5, 0x80, 48, 127), msg(33, 0x90, 33, 80)};
  blocks[40] = {msg(0, 0xB0, 66, 127), msg(9, 0xB0, 64, 0)};
  blocks[60] = {msg(12, 0x80, 60, 0), msg(50, 0x80, 33, 64), msg(51, 0x90, 72, 110)};
  blocks[90] = {msg(1, 0xB0, 66, 0), msg(2, 0x90, 48, 70)};
  blocks[120] = {msg(30, 0xB0, 64, 127)};
  blocks[150] = {msg(0, 0x80, 48, 64), msg(1, 0x80, 72, 64), msg(63, 0xB0, 64, 0)};
  const std::uint64_t commits0 = p->drv.commits();
  g_allocs = 0;
  g_watch = true;
  for (auto& b : blocks) p->ctl.process(b.data(), static_cast<int>(b.size()), 64, *p);
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(p->drv.commits() > commits0 + 20);  // the hook ran: ticks and lifts happened
  CHECK(std::isfinite(p->sink));
}
