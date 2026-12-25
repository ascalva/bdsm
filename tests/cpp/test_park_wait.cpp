// ParkWait (pools/include/bdsm/pools/park_wait.hpp; ADR-0003 5.3 and 5.2's protocol note of 2026-12-19,
// question 2; the P3 plan, P3.2) on its own, without a pool or a job:
// - its facts: a wait policy, neither serial nor real-time; the hooks' calls in order (a wait met at
//   once never parks); signal advances the progress word whether or not anyone sleeps;
// - no lost wake: waiters that park on every round of a signaler wake for every round, and read what
//   the signaler wrote before its count, so the count's release store and acquire load carry the
//   data (ParkWait's relaxed words and fences carry none). A lost wake hangs a round: ctest's
//   TIMEOUT. The test pool's tests (test_pool.cpp) run ParkWait inside jobs, above the cores too.
// The threaded case is in the tsan label, RUN_SERIAL (tests/cpp/CMakeLists.txt).
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/rt/sync.hpp"

namespace {

int env_int(const char* name, int fallback) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != '\0' ? std::atoi(v) : fallback;
}

// Hooks that count their calls, per waiter (wait_ctx: its State, used by that waiter alone).
struct CountingHooks {
  struct alignas(bdsm::rt::kSharingGranule) State {
    std::uint64_t claims = 0, boundaries = 0, waits = 0, parks = 0, ends = 0;
    bool parked_outside = false;  // a park outside a wait, or an end without its begin
    bool in_wait = false;
  };
  explicit CountingHooks(void* wait_ctx) noexcept : s(static_cast<State*>(wait_ctx)) {}
  [[nodiscard]] bdsm::rt::ClaimAdvice before_claim(const bdsm::rt::SwitchPoint& /*at*/) noexcept {
    if (s != nullptr) ++s->claims;
    return bdsm::rt::ClaimAdvice::claim;
  }
  void unit_boundary(const bdsm::rt::SwitchPoint& /*at*/) noexcept {
    if (s != nullptr) ++s->boundaries;
  }
  void wait_begin(const bdsm::rt::SwitchPoint& /*at*/) noexcept {
    if (s == nullptr) return;
    ++s->waits;
    s->in_wait = true;
  }
  void wait_park(const bdsm::rt::SwitchPoint& /*at*/) noexcept {
    if (s == nullptr) return;
    ++s->parks;
    if (!s->in_wait) s->parked_outside = true;
  }
  void wait_end(const bdsm::rt::SwitchPoint& /*at*/) noexcept {
    if (s == nullptr) return;
    ++s->ends;
    if (!s->in_wait) s->parked_outside = true;
    s->in_wait = false;
  }
  State* s;
};
static_assert(bdsm::pools::WaitHooks<CountingHooks>);

using Counted = bdsm::pools::ParkWait<CountingHooks, 1>;  // parks after one check

}  // namespace

TEST_CASE(
    "ParkWait: a wait policy, neither serial nor real-time; its hooks in order; signal advances the word",
    "[park]") {
  STATIC_REQUIRE(bdsm::rt::WaitPolicy<bdsm::pools::ParkWait<>>);
  STATIC_REQUIRE(bdsm::rt::WaitPolicy<Counted>);
  STATIC_REQUIRE(!bdsm::pools::ParkWait<>::kRealtime);  // the real-time pool cannot instantiate it (2(a))
  STATIC_REQUIRE(!bdsm::pools::ParkWait<>::kSerial);
  STATIC_REQUIRE(bdsm::pools::kParkSpins > 0);

  CountingHooks::State state;
  Counted wait(&state);
  bdsm::rt::Progress progress;
  const bdsm::rt::SwitchPoint at{};
  CHECK(wait.before_claim(at) == bdsm::rt::ClaimAdvice::claim);
  wait.unit_boundary(at);
  int checks = 0;
  wait.wait_for(at, [&] { return ++checks >= 1; }, progress);  // met at its first check: no park
  CHECK(checks == 1);
  CHECK(state.claims == 1);
  CHECK(state.boundaries == 1);
  CHECK(state.waits == 1);
  CHECK(state.parks == 0);
  CHECK(state.ends == 1);
  CHECK(progress.sleepers.load() == 0);

  const std::uint32_t before = progress.word.load();
  wait.signal(progress);  // nobody sleeps: the word advances, nobody is woken
  wait.signal(progress);
  CHECK(progress.word.load() == before + 2);
  CHECK(progress.sleepers.load() == 0);

  bdsm::pools::ParkWait<> plain(nullptr);  // the default hooks do nothing
  checks = 0;
  plain.wait_for(at, [&] { return ++checks >= 3; }, progress);  // met while it spins
  CHECK(checks == 3);
}

TEST_CASE("ParkWait: waiters parking on every round lose no wake and see what the signaler wrote",
          "[park][tsan]") {
  // One signaler, three waiters. Each round the signaler waits until every waiter has finished the
  // round before (relaxed loads: no edge), delays at random (zero included, so that every
  // interleaving of the lost-wakeup pair comes up), writes the round's datum (plain), stores the
  // count (release) and signals. Waiters check once, then park.
  constexpr int kWaiters = 3;
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
  const int rounds = env_int("BDSM_P3_JOBS", 400);
#else
  const int rounds = env_int("BDSM_P3_JOBS", 4000);
#endif
#else
  const int rounds = env_int("BDSM_P3_JOBS", 4000);
#endif
  std::array<CountingHooks::State, kWaiters> states{};
  bdsm::rt::Progress progress;
  std::atomic<std::uint32_t> count{0};  // the protocol's word: its release store and acquire load
  std::vector<std::uint64_t> data(static_cast<std::size_t>(rounds) + 1, 0);
  std::array<std::atomic<int>, kWaiters> finished{};
  std::array<std::atomic<int>, kWaiters> wrong{};
  std::vector<std::thread> waiters;
  waiters.reserve(kWaiters);
  for (int i = 0; i < kWaiters; ++i) {
    waiters.emplace_back([&, i] {
      const auto me = static_cast<std::size_t>(i);
      for (int r = 1; r <= rounds; ++r) {
        Counted wait(&states[me]);
        const bdsm::rt::SwitchPoint at{bdsm::rt::Switch::wait_count, false, i + 1, 0, -1, r, 0, 1};
        wait.wait_for(
            at, [&] { return count.load(std::memory_order_acquire) >= static_cast<std::uint32_t>(r); },
            progress);
        if (data[static_cast<std::size_t>(r)] != static_cast<std::uint64_t>(r) * 7U) {
          wrong[me].fetch_add(1, std::memory_order_relaxed);
        }
        finished[me].store(r, std::memory_order_relaxed);
      }
    });
  }
  std::mt19937 rng(5);
  bdsm::pools::ParkWait<> signaler(nullptr);
  for (int r = 1; r <= rounds; ++r) {
    for (int i = 0; i < kWaiters; ++i) {
      while (finished[static_cast<std::size_t>(i)].load(std::memory_order_relaxed) < r - 1)
        bdsm::rt::cpu_relax();
    }
    const unsigned spins = rng() % 4 == 0 ? 0 : static_cast<unsigned>(rng() % 3000);
    for (unsigned s = 0; s < spins; ++s) bdsm::rt::cpu_relax();
    data[static_cast<std::size_t>(r)] = static_cast<std::uint64_t>(r) * 7U;
    count.store(static_cast<std::uint32_t>(r), std::memory_order_release);
    signaler.signal(progress);
  }
  for (std::thread& t : waiters) t.join();
  std::uint64_t parks = 0;
  for (std::size_t i = 0; i < states.size(); ++i) {
    INFO("waiter " << i + 1);
    CHECK(wrong[i].load() == 0);
    CHECK(finished[i].load() == rounds);
    CHECK(states[i].waits == static_cast<std::uint64_t>(rounds));
    CHECK(states[i].ends == static_cast<std::uint64_t>(rounds));
    CHECK_FALSE(states[i].parked_outside);
    parks += states[i].parks;
  }
  CHECK(progress.sleepers.load() == 0);
  WARN("ParkWait: " << rounds << " rounds, " << kWaiters << " waiters, " << parks << " parks");
  CHECK(parks > static_cast<std::uint64_t>(rounds) / 2);  // the park path, not the spin, was tested
}
