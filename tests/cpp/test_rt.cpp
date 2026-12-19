// Real-time building blocks: arena, SPSC queue, floating-point control and denormal guard, SIMD
// helpers.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/rt/spsc_queue.hpp"
#include "pm/simd/simd.hpp"
#include "pm/version.hpp"

TEST_CASE("version and sample type are reported", "[rt]") {
  REQUIRE(std::strlen(pm::version()) > 0);
  // The audio path is double unless this is the float configuration (PM_FLOAT).
#if defined(PM_FLOAT) && PM_FLOAT
  STATIC_REQUIRE(std::is_same_v<pm::sample_t, float>);
  STATIC_REQUIRE_FALSE(pm::kDoubleBuild);
  CHECK(std::strcmp(pm::sample_type_name(), "float") == 0);
#else
  STATIC_REQUIRE(std::is_same_v<pm::sample_t, double>);
  STATIC_REQUIRE(pm::kDoubleBuild);
  CHECK(std::strcmp(pm::sample_type_name(), "double") == 0);
#endif
}

TEST_CASE("arena hands out zeroed, aligned blocks and reports overflow", "[rt]") {
  pm::HeapArena arena(4096);
  auto a = arena.alloc<float>(10);
  auto b = arena.alloc<double>(3);
  REQUIRE(a.size() == 10);
  REQUIRE(b.size() == 3);
  REQUIRE(reinterpret_cast<std::uintptr_t>(a.data()) % pm::Arena::kAlign == 0);
  REQUIRE(reinterpret_cast<std::uintptr_t>(b.data()) % pm::Arena::kAlign == 0);
  for (float x : a) REQUIRE(x == 0.0f);
  REQUIRE(arena.used() == pm::Arena::bytes_for<float>(10) + pm::Arena::bytes_for<double>(3));
  REQUIRE_FALSE(arena.failed());

  auto big = arena.alloc<double>(100000);
  REQUIRE(big.empty());
  REQUIRE(arena.failed());
}

TEST_CASE("static arena works without the heap", "[rt]") {
  pm::StaticArena<1024> arena;
  auto a = arena.alloc<int>(16);
  REQUIRE(a.size() == 16);
  REQUIRE(arena.capacity() == 1024);
}

TEST_CASE("spsc queue preserves order and reports full and empty", "[rt]") {
  pm::HeapArena arena(4096);
  pm::SpscQueue<int> q;
  REQUIRE(q.init(arena, 4) == pm::Status::ok);
  REQUIRE(q.capacity() >= 4);
  int v = 0;
  REQUIRE_FALSE(q.pop(v));
  for (int i = 0; i < static_cast<int>(q.capacity()); ++i) REQUIRE(q.push(i));
  REQUIRE_FALSE(q.push(99));
  for (int i = 0; i < static_cast<int>(q.capacity()); ++i) {
    REQUIRE(q.pop(v));
    REQUIRE(v == i);
  }
  REQUIRE_FALSE(q.pop(v));
}

TEST_CASE("arena refuses a request whose byte count overflows", "[rt]") {
  pm::HeapArena arena(4096);
  // n sizeof(double) wraps to 8 bytes: the old check handed out n doubles in 64 bytes, and
  // zeroing them ran off the block.
  const std::size_t wraps = std::numeric_limits<std::size_t>::max() / sizeof(double) + 2;
  REQUIRE(arena.alloc<double>(wraps).empty());
  REQUIRE(arena.failed());
  REQUIRE(arena.used() == 0);
  arena.reset();
  // Exactly the space left fits; one more byte does not.
  REQUIRE(arena.alloc<double>(4096 / sizeof(double)).size() == 4096 / sizeof(double));
  REQUIRE_FALSE(arena.failed());
  REQUIRE(arena.alloc<char>(1).empty());
  REQUIRE(arena.failed());
}

TEST_CASE("a failed spsc queue init leaves an empty queue", "[rt]") {
  pm::HeapArena arena(4096);
  pm::SpscQueue<int> q;
  REQUIRE(q.init(arena, 15) == pm::Status::ok);
  REQUIRE(q.capacity() == 15);
  REQUIRE(q.push(7));
  int v = 0;
  REQUIRE(q.pop(v));
  REQUIRE(v == 7);
  // Head and tail are both 1 now, so the re-init must reset each of them: with tail reset
  // and head left at 1, push writes through the empty span (mask 0: next = 0 != head);
  // with head reset and tail left at 1, pop reads from it.
  // A re-init on the rest of the arena fails (1024 ints need 4096 bytes). The old init kept
  // the stale mask, head and tail: push wrote through the empty span and pop read from it.
  REQUIRE(q.init(arena, 1000) == pm::Status::out_of_memory);
  REQUIRE(q.capacity() == 0);
  REQUIRE_FALSE(q.push(42));
  REQUIRE_FALSE(q.pop(v));
  // Capacities near the size_t range are out_of_memory: capacity + 1 used to wrap (a queue
  // of 1 for SIZE_MAX), or the doubling overflowed into an endless loop.
  REQUIRE(q.init(arena, std::numeric_limits<std::size_t>::max()) == pm::Status::out_of_memory);
  REQUIRE(q.init(arena, std::numeric_limits<std::size_t>::max() / 2) == pm::Status::out_of_memory);
  REQUIRE(q.capacity() == 0);
  REQUIRE_FALSE(q.push(42));
}

TEST_CASE("denormal guard flushes subnormal results", "[rt]") {
  volatile float tiny = std::numeric_limits<float>::min();  // smallest normal
  {
    pm::DenormalGuard guard;
    REQUIRE(pm::DenormalGuard::active());
    volatile float r = tiny * 0.25f;  // would be subnormal
    REQUIRE(r == 0.0f);
  }
}

namespace {

// Puts the calling thread's control register back as the test found it, however the test ends.
struct FpControlRestore {
  std::uint64_t saved = pm::rt::read_fp_control();
  FpControlRestore() = default;
  FpControlRestore(const FpControlRestore&) = delete;
  FpControlRestore& operator=(const FpControlRestore&) = delete;
  ~FpControlRestore() { pm::rt::write_fp_control(saved); }
};

// The job code calls both from its nonblocking job functions: this caller is compiled under the
// test targets' -Werror=function-effects, so a blocking effect in either fails the build.
std::uint64_t fp_control_round_trip() noexcept PM_NONBLOCKING {
  const std::uint64_t v = pm::rt::read_fp_control();
  pm::rt::write_fp_control(v);
  return pm::rt::read_fp_control();
}

// tiny / 4 on the calling thread: 2^-128 (a subnormal) with IEEE subnormals, 0 under FTZ.
float quarter_of_smallest_normal() {
  volatile float tiny = std::numeric_limits<float>::min();
  volatile float r = tiny * 0.25f;
  return r;
}

}  // namespace

TEST_CASE("the floating-point control register round-trips, and FTZ is set and restored through it",
          "[rt][fp]") {
  const FpControlRestore restore;
  const std::uint64_t own = pm::rt::read_fp_control();
  REQUIRE_FALSE(pm::DenormalGuard::active());  // a test thread starts with IEEE subnormals
  CHECK(fp_control_round_trip() == own);
  CHECK(pm::rt::read_fp_control() == own);

  // DenormalGuard sets FTZ through write_fp_control and puts back the register it read.
  std::uint64_t flushing = 0;
  {
    const pm::DenormalGuard guard;
    flushing = pm::rt::read_fp_control();
  }
  CHECK(pm::rt::read_fp_control() == own);
  CHECK(flushing != own);

  // A flushing caller's register written on this thread flushes here, as a worker loads the
  // caller's state at its first claim ...
  pm::rt::write_fp_control(flushing);
  CHECK(pm::rt::read_fp_control() == flushing);
  CHECK(pm::DenormalGuard::active());
  CHECK(quarter_of_smallest_normal() == 0.0f);
  // ... and its own register written back keeps subnormals again, as the worker restores its
  // own at the job's exit.
  pm::rt::write_fp_control(own);
  CHECK(pm::rt::read_fp_control() == own);
  CHECK_FALSE(pm::DenormalGuard::active());
  CHECK(quarter_of_smallest_normal() == std::ldexp(1.0f, -128));
}

TEST_CASE("a job's copy of the control state keeps the control bits and drops the status flags", "[rt][fp]") {
  const FpControlRestore restore;
  const std::uint64_t own = pm::rt::read_fp_control();
#if defined(PM_DENORMAL_X86)
  // MXCSR's six sticky exception flags (bits 0-5) are status, not control (ADR-0003 2.4 item 3:
  // the control state is what a worker loads).
  STATIC_REQUIRE(pm::rt::kFpStatusFlags == 0x3F);
  pm::rt::write_fp_control(own | 0x3F);  // every flag raised by hand
  CHECK((pm::rt::read_fp_control() & 0x3F) == 0x3F);
  CHECK(pm::rt::fp_control_copy() == (own & ~std::uint64_t{0x3F}));
  pm::rt::write_fp_control(own & ~std::uint64_t{0x3F});
  volatile double one = 1.0;
  volatile double third = one / 3.0;  // inexact: raises PE (bit 5) by itself
  (void)third;
  CHECK((pm::rt::read_fp_control() & 0x20) != 0);
  CHECK(pm::rt::fp_control_copy() == (own & ~std::uint64_t{0x3F}));
  pm::rt::write_fp_control(own);
#else
  // FPCR (AArch64) holds control bits only: the copy is the register.
  STATIC_REQUIRE(pm::rt::kFpStatusFlags == 0);
  CHECK(pm::rt::fp_control_copy() == own);
#endif
  // The copy keeps the control bits: a flushing caller's copy flushes where a worker writes it.
  std::uint64_t copy = 0;
  {
    const pm::DenormalGuard guard;
    copy = pm::rt::fp_control_copy();
  }
  REQUIRE_FALSE(pm::DenormalGuard::active());
  CHECK((copy & pm::rt::kFpStatusFlags) == 0);
  pm::rt::write_fp_control(copy);
  CHECK(pm::DenormalGuard::active());
  CHECK(quarter_of_smallest_normal() == 0.0f);
}

TEST_CASE("simd dot and abs_sum match a plain loop", "[rt]") {
  float a[19];
  float b[19];
  float ref = 0.0f;
  float ref_abs = 0.0f;
  for (int i = 0; i < 19; ++i) {
    a[i] = static_cast<float>(i) - 9.0f;
    b[i] = 0.5f * static_cast<float>(i);
    ref += a[i] * b[i];
    ref_abs += a[i] < 0 ? -a[i] : a[i];
  }
  REQUIRE(pm::simd::dot(a, b, 19) == ref);  // exact: all products and sums are small integers/halves
  REQUIRE(pm::simd::abs_sum(a, 19) == ref_abs);
}
