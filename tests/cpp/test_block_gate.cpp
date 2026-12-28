// -- Tests / BlockGate: a host's blocks kept out of an instance, without a host and without JUCE ------------
// OBJECT:    the tests of plugin/common/block_gate.hpp: who gets in while it is open, closed once and closed
//            twice; whoever closes it waiting for a visitor, for ever or for a while; and both sides at full
//            speed on four threads.
// INVARIANT: every wait for a thread is bounded, but for the one that is the gate's own: if that never ended,
//            ctest's TIMEOUT would end the case.
// ENFORCED:  test (these cases): those with threads in the tsan label, RUN_SERIAL, under ThreadSanitizer in
//            CI's job of that name.
// SEE:       block_gate.hpp (the two counts, and why their order matters); tests/plugin/test_plugin_grand.cpp
//            and test_plugin_pool.cpp (the gate in an instance, behind JUCE's wrappers' lock and without it).
//
// What no run shows. A visitor that looked before it counted itself would be caught at once by the last case.
// But a gate whose steps were in acquire and release order alone, which C++ allows to go wrong, passes all of
// them on an M2 Pro: that they are sequentially consistent is right by block_gate.hpp's argument, not by a
// test.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "block_gate.hpp"
#include "block_pool_fixture.hpp"

namespace {

using bdsm::plugin::BlockGate;
using bdsmtest::block_pool::kSlow;
using bdsmtest::block_pool::wait_until;
using namespace std::chrono_literals;

/// A visitor that comes now and goes at once gets in.
bool open_to_visitors(BlockGate& gate) { return static_cast<bool>(BlockGate::Visit(gate)); }

}  // namespace

// Claim: a visitor gets in unless somebody keeps the gate closed, and two who do have both to go before it is
// open. Method: one thread, step by step.
TEST_CASE("block gate: closed by one or two", "[plugin][gate]") {
  BlockGate gate;
  CHECK((open_to_visitors(gate) && !gate.closed()));
  std::optional<BlockGate::Closed> first(std::in_place, gate), second(std::in_place, gate);
  CHECK((*first && *second && gate.closed() && !open_to_visitors(gate)));
  first.reset();
  CHECK((gate.closed() && !open_to_visitors(gate)));
  second.reset();
  CHECK((!gate.closed() && open_to_visitors(gate)));
}

// Claim: whoever will wait no longer than so long gives up after that time, not before, while a visitor is
// inside, and leaves the gate as it was: open, or closed by somebody else. Method: one thread that is both.
TEST_CASE("block gate: who closes it gives up", "[plugin][gate]") {
  BlockGate gate;
  std::optional<BlockGate::Visit> visitor(std::in_place, gate);
  REQUIRE(*visitor);
  for (const std::chrono::milliseconds longest : {0ms, 20ms}) {
    const auto begun = std::chrono::steady_clock::now();
    CHECK_FALSE(static_cast<bool>(BlockGate::Closed(gate, longest)));
    CHECK(std::chrono::steady_clock::now() - begun >= longest);
    CHECK((!gate.closed() && open_to_visitors(gate)));  // a second visitor beside the first
  }
  visitor.reset();
  const BlockGate::Closed other(gate);
  CHECK(static_cast<bool>(BlockGate::Closed(gate, 0ms)));  // nobody is inside
  CHECK((gate.closed() && !open_to_visitors(gate)));       // and `other` is still there
}

// Claim: whoever will wait for as long as it takes does, and visitors who come meanwhile are turned back.
// Method: a visitor inside while another thread closes the gate.
TEST_CASE("block gate: who closes it waits", "[plugin][gate][tsan]") {
  BlockGate gate;
  int left_behind = 0;  // no atomic: the gate alone orders the two threads
  std::atomic<bool> alone{false};
  std::optional<BlockGate::Visit> visitor(std::in_place, gate);
  REQUIRE(*visitor);
  std::thread other([&] {
    const BlockGate::Closed closed(gate);
    CHECK(left_behind == 1);
    alone = true;
  });
  CHECK(wait_until([&] { return gate.closed(); }, 10.0 * kSlow));
  CHECK_FALSE(open_to_visitors(gate));
  std::this_thread::sleep_for(30ms);
  CHECK_FALSE(alone);
  left_behind = 1;
  visitor.reset();
  other.join();
  CHECK((alone && open_to_visitors(gate)));
}

// Claim: nobody is ever inside while the gate is closed, each side sees all that the other has done, and
// neither keeps the other out for good. Method: two threads that visit, as a block and a reset of the host's,
// and two that close the gate, one after the other as under an instance's lock, on data without any atomic:
// one that the closing side writes in two halves, and one that a visitor writes.
TEST_CASE("block gate: both sides at full speed", "[plugin][gate][tsan]") {
  const int rounds = bdsmtest::block_pool::kTsan ? 2'000 : 20'000;
  BlockGate gate;
  std::mutex one_at_a_time;                   // the instance's lock
  std::int64_t half = 0, other_half = 0;      // the closing side's: never unequal for a visitor
  std::int64_t blocks = 0;                    // the first visitor's: it never moves while the gate is closed
  std::atomic<int> closing{2};                // threads that have rounds left
  std::atomic<std::int64_t> in{0}, back{0};   // visits, and those that were turned back
  std::atomic<std::int64_t> torn{0}, met{0};  // halves unequal, and blocks that ran while it was closed

  const auto visits = [&](bool is_block) {
    for (std::uint32_t k = 0; closing.load(std::memory_order_relaxed) > 0; ++k) {
      if (const BlockGate::Visit visit(gate); visit) {
        if (half != other_half) torn.fetch_add(1, std::memory_order_relaxed);
        if (is_block) ++blocks;
        in.fetch_add(1, std::memory_order_relaxed);
      } else {
        back.fetch_add(1, std::memory_order_relaxed);
      }
      // Outside for longer than inside, by a time that varies, so that both sides often come together.
      for (std::uint32_t wait = k * 2654435761U >> 26U; wait > 0; --wait)
        std::atomic_signal_fence(std::memory_order_seq_cst);
    }
  };
  const auto closes = [&] {
    for (int k = 0; k < rounds; ++k) {
      const std::lock_guard<std::mutex> lock(one_at_a_time);
      const BlockGate::Closed closed(gate);
      const std::int64_t before = blocks;
      ++half;
      if (k % 64 == 0) std::this_thread::yield();
      ++other_half;
      if (blocks != before) met.fetch_add(1, std::memory_order_relaxed);
    }
    closing.fetch_sub(1);
  };
  std::thread block(visits, true), reset(visits, false), timer(closes), host(closes);
  for (std::thread* const t : {&timer, &host, &block, &reset}) t->join();

  CAPTURE(in.load(), back.load(), blocks);
  CHECK((torn == 0 && met == 0));
  CHECK((half == 2 * rounds && other_half == half));
  CHECK((in > 0 && blocks > 0));
  CHECK((!gate.closed() && open_to_visitors(gate)));
}
