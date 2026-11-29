// T5: real-time safety. Zero heap allocations inside the per-sample functions, checked
// with a global operator new hook. The rtsan preset runs the same test under
// RealtimeSanitizer, which aborts on any allocation, lock or syscall inside a
// [[clang::nonblocking]] function.
#include <atomic>
#include <cstdlib>
#include <new>

#include <catch2/catch_test_macros.hpp>

#include "pm/junctions/cluster.hpp"
#include "pm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {
thread_local bool g_watch = false;
std::atomic<long> g_allocs{0};

void* counted_alloc(std::size_t n) {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
  if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
  throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
  return std::malloc(n == 0 ? 1 : n);
}
void* operator new(std::size_t n, std::align_val_t al) {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
  void* p = nullptr;
  const std::size_t a =
      static_cast<std::size_t>(al) < sizeof(void*) ? sizeof(void*) : static_cast<std::size_t>(al);
  if (posix_memalign(&p, a, n == 0 ? a : n) != 0) throw std::bad_alloc();
  return p;
}
void* operator new(std::size_t n, std::align_val_t al, const std::nothrow_t&) noexcept {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
  void* p = nullptr;
  const std::size_t a =
      static_cast<std::size_t>(al) < sizeof(void*) ? sizeof(void*) : static_cast<std::size_t>(al);
  return posix_memalign(&p, a, n == 0 ? a : n) == 0 ? p : nullptr;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

TEST_CASE("T5 no allocation in bank, string and cluster processing", "[rt][T5]") {
  const double fs = 48000.0;
  // A representative cluster: board host, two CB strings, a hammer with a contact,
  // a rigid junction and a spring-damper.
  pmtest::OwnedBank<pm::sample_t> board(8, 2, fs), hammer(1, 1, fs), plate(6, 1, fs);
  for (int n = 0; n < 8; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(80.0 * (n + 1), 20.0, 0.3, fs, c) == pm::Status::ok);
    board.bank.set_mode(n, c);
    board.bank.set_weight(0, n, 1.0);
    board.bank.set_weight(1, n, std::cos(0.9 * n));
  }
  for (int n = 0; n < 6; ++n) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_resonant_mode(300.0 * (n + 1), 10.0, 0.05, fs, c) == pm::Status::ok);
    plate.bank.set_mode(n, c);
    plate.bank.set_weight(0, n, 1.0);
  }
  pm::ModeCoeffs hc;
  REQUIRE(pm::design_rigid_body(0.008, fs, hc) == pm::Status::ok);
  hammer.bank.set_mode(0, hc);
  hammer.bank.set_weight(0, 0, 1.0);
  pm::StringPhysics sp;
  sp.tension_n = pm::string_tension_for_f0(sp, 261.6);
  pmtest::OwnedString<pm::sample_t> sv(pm::string_mode_count(sp, fs), 1, fs),
      sh(pm::string_mode_count(sp, fs), 1, fs);
  const double pos[1] = {0.125};
  REQUIRE(pm::configure_cb_string(sv.str, sp, pos) == pm::Status::ok);
  REQUIRE(pm::configure_cb_string(sh.str, sp, pos) == pm::Status::ok);

  pmtest::OwnedCluster<pm::sample_t> oc(
      {.banks = 3, .strings = 2, .ports = 6, .junctions = 2, .contacts = 1, .terms = 12, .host_ports = 4},
      fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&board.bank), ih = cl.add_bank(&hammer.bank), ip = cl.add_bank(&plate.bank);
  const int s0 = cl.add_string(&sv.str, ib, 0, 1.0), s1 = cl.add_string(&sh.str, ib, 0, std::sqrt(0.1));
  const int ph = cl.bank_port(ih, 0), pv = cl.string_port(s0, 0), pz = cl.string_port(s1, 0);
  const pm::Term contact[3] = {{ph, 1.0}, {pv, -0.9986}, {pz, -0.0526}};
  REQUIRE(cl.add_contact(contact, pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1)) == 0);
  const pm::Term rigid[2] = {{cl.bank_port(ib, 1), 1.0}, {cl.bank_port(ip, 0), -1.0}};
  REQUIRE(cl.add_rigid(rigid) >= 0);
  REQUIRE(cl.prepare() == pm::Status::ok);
  hammer.bank.set_state(0, 0.0, 3.0);  // hammer flying at 3 m/s, touching the string

  g_allocs = 0;
  g_watch = true;
  for (int k = 0; k < 20000; ++k) {
    if (k % 4096 == 0) cl.external_bank_effort(ib, 1, 0.1);
    cl.step<false>();
    if (k % 1000 == 0) cl.step<true>();
  }
  g_watch = false;
  CHECK(g_allocs.load() == 0);
  CHECK(cl.newton_iterations() > 0);  // the contact was exercised
  CHECK(cl.newton_failures() == 0);
}

TEST_CASE("T5 the allocation hook itself detects allocations", "[rt][T5]") {
  static void* volatile sink = nullptr;  // a direct operator new call cannot be elided
  g_allocs = 0;
  g_watch = true;
  sink = ::operator new(64);
  g_watch = false;
  ::operator delete(sink);
  CHECK(g_allocs.load() == 1);
}
