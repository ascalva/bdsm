// Real-time building blocks: arena, SPSC queue, denormal guard, SIMD helpers.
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
