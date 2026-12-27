// -- Tests / Newest: the box for the newest value -----------------------------------------------------------
// OBJECT:    rt/newest.hpp, on one thread and between two.
// INVARIANT: the reader gets the newest value, whole, and each at most once.
// ENFORCED:  ctest, from this file, under ThreadSanitizer too (the label tsan).
// SEE:       newest.hpp (the three places).

#include <array>
#include <atomic>
#include <cstdint>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/rt/newest.hpp"

namespace {

using bdsm::rt::Newest;

/// More than a machine writes at once: all numbers are alike, so a mixture of two values shows.
struct Large {
  std::array<std::uint64_t, 24> numbers{};
  /// All of them i.
  static Large of(std::uint64_t i) {
    Large x;
    x.numbers.fill(i);
    return x;
  }
  [[nodiscard]] bool whole() const {
    bool same = true;
    for (const std::uint64_t n : numbers) same = same && n == numbers[0];
    return same;
  }
};

}  // namespace

TEST_CASE("only the newest is taken out", "[newest]") {
  Newest<int> box;
  int x = -1;
  CHECK_FALSE(box.fresh());
  CHECK_FALSE(box.take(x));
  CHECK(x == -1);
  // Any number of values between two takes, and any number of takes between two values.
  int value = 0;
  for (const int puts : {1, 2, 3, 0, 4, 1, 1, 0, 7}) {
    for (int i = 0; i < puts; ++i) box.put(++value);
    CHECK(box.fresh() == (puts > 0));
    CHECK(box.take(x) == (puts > 0));
    CHECK(x == value);
    CHECK_FALSE(box.fresh());
    CHECK_FALSE(box.take(x));
    CHECK(x == value);
  }
  box.put(77);
  box.clear();
  CHECK_FALSE(box.take(x));
  box.put(78);
  CHECK(box.take(x));
  CHECK(x == 78);
}

// One thread writes 1, 2, 3 and so on, as fast as it can; the other takes what it finds. The writer
// goes on from 1 only when that was taken. On a busy machine it may else have written the last one
// before the other thread gets its turn, and nothing was taken in between.
TEST_CASE("values stay whole between two threads", "[newest][tsan]") {
  constexpr std::uint64_t kLast = 200000;
  Newest<Large> box;
  std::atomic<bool> first_taken{false};
  std::thread writer([&] {
    box.put(Large::of(1));
    while (!first_taken.load()) std::this_thread::yield();
    for (std::uint64_t i = 2; i <= kLast; ++i) box.put(Large::of(i));
  });
  std::uint64_t before = 0, taken = 0;
  bool whole = true, rising = true;
  Large x;
  while (before < kLast) {
    if (!box.take(x)) continue;
    whole = whole && x.whole(), rising = rising && x.numbers[0] > before;
    before = x.numbers[0], ++taken;
    if (taken == 1) first_taken.store(true);
  }
  writer.join();
  CHECK(whole);
  CHECK(rising);
  CHECK(taken > 1);
  CHECK_FALSE(box.take(x));  // the last one was the newest
}
