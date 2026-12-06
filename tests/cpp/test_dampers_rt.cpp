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

#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/control/control_layer.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {
thread_local bool g_watch = false;
std::atomic<long> g_allocs{0};
void* counted(std::size_t n) {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
  if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
  std::abort();
}
}  // namespace
void* operator new(std::size_t n) { return counted(n); }
void* operator new[](std::size_t n) { return counted(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return counted(n); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return counted(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
constexpr double kFs = 48000.0;
using T = pm::sample_t;

struct Piano : pm::ControlSink {
  static constexpr int kKeys = 4;
  const int notes[kKeys] = {33, 48, 60, 72};
  std::unique_ptr<pm::HeapArena> arena;
  pm::ModalBank<T> board;
  pm::StringLayout<T> layout;
  pm::CBString<T> str[kKeys];
  pm::ModalBank<T> hammer[kKeys];
  pm::Cluster<T> cluster;
  pm::DamperDriver<T> drv;
  pm::ControlLayer ctl;
  double sink = 0.0;

  Piano() {
    arena = std::make_unique<pm::HeapArena>(std::size_t{1} << 22);
    REQUIRE(board.init(*arena, 8, 2, kFs) == pm::Status::ok);
    for (int n = 0; n < 8; ++n) {
      pm::ModeCoeffs c;
      REQUIRE(pm::design_resonant_mode(70.0 + 41.0 * n, 4.0, 0.2, kFs, c) == pm::Status::ok);
      board.set_mode(n, c);
      board.set_weight(0, n, std::sin(0.7 * (n + 1)));
      board.set_weight(1, n, std::cos(0.4 * (n + 1)));
    }
    board.prepare();
    REQUIRE(layout.init(*arena, pm::StringLayout<T>::Capacity{3, 3 * 24, 3}) == pm::Status::ok);
    REQUIRE(cluster.init(*arena,
                         pm::Cluster<T>::Capacity{.banks = 1 + kKeys,
                                                  .strings = kKeys,
                                                  .ports = 2 * kKeys,
                                                  .junctions = 0,
                                                  .contacts = kKeys,
                                                  .terms = 2 * kKeys,
                                                  .host_ports = 2},
                         kFs) == pm::Status::ok);
    REQUIRE(drv.init(*arena, cluster, kKeys, 69) == pm::Status::ok);
    REQUIRE(cluster.add_bank(&board) == 0);
    for (int k = 0; k < kKeys; ++k) {
      pm::StringPhysics sp = pm::default_piano_key(notes[k], kFs).strings[0];
      sp.max_modes = 24;
      const int m = pm::string_mode_count(sp, kFs);
      // Three strings in the layout (one run), the last from the arena (the per-bank path).
      REQUIRE((k < 3 ? str[k].init(layout, m, 2, kFs) : str[k].init(*arena, m, 2, kFs)) == pm::Status::ok);
      const pm::DamperKeySpec dk = pm::default_piano_damper(notes[k]);
      const double pos[2] = {0.125, dk.position};
      REQUIRE(pm::configure_cb_string(str[k], sp, pos) == pm::Status::ok);
      const double c = pm::damper_c_for_t60(sp, dk.position, dk.width_m, dk.t60_s);
      REQUIRE(pm::configure_damper(str[k], sp, 1, dk, c) == pm::Status::ok);
      REQUIRE(cluster.add_string(&str[k], 0, k % 2) == k);
      REQUIRE(drv.add_string(notes[k] - 21, k, &str[k], c) == pm::Status::ok);
    }
    for (int k = 0; k < kKeys; ++k) {
      pm::ModeCoeffs hc;
      REQUIRE(pm::design_rigid_body(0.008, kFs, hc) == pm::Status::ok);
      REQUIRE(hammer[k].init(*arena, 1, 1, kFs) == pm::Status::ok);
      hammer[k].set_mode(0, hc);
      hammer[k].set_weight(0, 0, 1.0);
      hammer[k].prepare();
      const int hb = cluster.add_bank(&hammer[k]);
      const pm::Term row[2] = {{cluster.bank_port(hb, 0), 1.0}, {cluster.string_port(k, 0), -1.0}};
      REQUIRE(cluster.add_contact(row, pm::HammerSpec{}.felt_law()) == k);
    }
    REQUIRE(cluster.prepare() == pm::Status::ok);
    REQUIRE(cluster.string_runs() == 1);
    for (int k = 0; k < kKeys; ++k) cluster.set_contact_compression(k, -4e-4);
    drv.attach();
    REQUIRE(ctl.configure(pm::piano_control_spec(), kFs) == pm::Status::ok);
  }
  void render(int, int count) noexcept {
    for (int i = 0; i < count; ++i) {
      cluster.step();
      sink += board.flow_end(0);
    }
  }
  void on_tick(const pm::ControlFrame& f) noexcept { drv.on_tick(f); }
  void on_throw(const pm::HammerThrow& t) noexcept {
    if (t.damper >= 0) (void)drv.lift_now(t.damper);
    for (int k = 0; k < kKeys; ++k)
      if (notes[k] == t.key) {
        cluster.set_contact_compression(k, -4e-4);
        hammer[k].set_state(0, 0.0, t.speed_mps);
      }
  }
};

pm::TimedMidi msg(int offset, int b0, int b1, int b2) {
  pm::TimedMidi m;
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
  std::vector<std::vector<pm::TimedMidi>> blocks(240);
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
