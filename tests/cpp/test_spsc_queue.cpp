// -- Tests / SpscQueue: its two threads at once -------------------------------------------------------------
// OBJECT:    bdsm::SpscQueue (rt/spsc_queue.hpp) between a thread that pushes and one that pops.
// INVARIANT: no message is lost, doubled, torn or out of its order, however the two threads run.
// ENFORCED:  test (this file), by the numbers; and the "tsan" job runs it under ThreadSanitizer, which sees a
//            message that is read while it is written even if the numbers come out right.
// SEE:       spsc_queue.hpp (why the order holds); test_rt.cpp (the queue on one thread: full, empty, a
//            failed init); plugin/common/hand_notes.hpp (who uses it between two threads).
//
// The queue is right if a message is there before the index that shows it. A processor with a weak order of
// memory, as Apple's, may turn the two around if the code doesn't forbid it, and then the reader finds an old
// message, or a half of one. That takes two threads that are at work in the same moment. So neither waits
// politely here: each tries again at once, and gives its time away only after a thousand failures, for a
// machine that has no second core for the other.

#include <array>
#include <atomic>
#include <cstdint>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/spsc_queue.hpp"

namespace {

/// A message of four words, each made from its number, so that one that is torn doesn't fit together.
struct Message {
  std::uint64_t number = 0;            ///< the how-manieth it is
  std::array<std::uint64_t, 3> all{};  ///< of()'s
  /// Message `n`.
  static Message of(std::uint64_t n) { return {n, {~n, n * 3, n ^ 0x5555}}; }
  friend bool operator==(const Message&, const Message&) = default;
};

/// How many go through it.
constexpr std::uint64_t kMessages = 200000;

/// What a thread does that finds the queue full, or empty (the overview).
struct Impatient {
  int failures = 0;  ///< so far
  void operator()() {
    if (++failures % 1000 == 0) std::this_thread::yield();
  }
};

}  // namespace

// Claim: what one thread pushes the other one pops, whole and in order, also if the reader or the writer is
// the slower one, so that the queue is mostly full or mostly empty.
TEST_CASE("a queue between two threads", "[rt][tsan]") {
  bdsm::HeapArena arena(4096);
  bdsm::SpscQueue<Message> queue;
  REQUIRE(queue.init(arena, 15) == bdsm::Status::ok);
  // The slower one does something else for a while after each message.
  const auto dawdle = [](bool slow) {
    [[maybe_unused]] volatile int done = 0;  // else the compiler leaves the loop out
    for (int i = 0; slow && i < 20; ++i) done = i;
  };
  for (const int slow : {0, 1, 2}) {  // nobody, the writer, the reader
    CAPTURE(slow);
    std::atomic<bool> stop{false};
    std::thread writer([&] {
      Impatient wait;
      for (std::uint64_t n = 0; n < kMessages && !stop.load(std::memory_order_relaxed);) {
        if (queue.push(Message::of(n)))
          ++n, dawdle(slow == 1);
        else
          wait();
      }
    });
    std::uint64_t next = 0;
    bool right = true;
    Impatient wait;
    while (right && next < kMessages) {
      Message got;
      if (queue.pop(got))
        right = got == Message::of(next++), dawdle(slow == 2);
      else
        wait();
    }
    stop = true;
    writer.join();
    CHECK(right);
    CHECK(next == kMessages);
    Message more;
    CHECK((!right || !queue.pop(more)));
  }
}
