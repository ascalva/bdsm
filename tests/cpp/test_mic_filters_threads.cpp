// -- Tests / MicFilters on several threads: the same bits as on one -----------------------------------------
// OBJECT:    output/mic_filters.hpp with its round's pieces spread over three threads, the samples coming and
//            going on a fourth, and a builder on a fifth that borrows, writes and hands over tables all the
//            while.
// INVARIANT: the threads wait for each other only where the overview says they must: a group's units for its
//            prepare(), its finish() for its units, join() for all groups, begin() for the round before.
// ENFORCED:  ctest, from this file, under ThreadSanitizer too (the label tsan).
// SEE:       mic_filters.hpp (the pieces, the tables' owners); test_mic_filters.cpp (that the bits are the
//            right ones); mic_filters_fixture.hpp.
//
// Why it matters. Two pieces that write to the same number would be heard once in a while as a click that
// nobody can repeat. ThreadSanitizer sees such a pair whether or not it does harm in that run.
//
// How it works. A crew of three takes the pieces of a round in turn, each piece as a ticket: a thread takes
// the next one, waits until what it depends on is done, and does it. That is a poor way to share work and a
// good one to bring the pieces together in ever new ways. The audio thread puts samples in while the crew
// works, and closes the round when it needs the sound.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_filters.hpp"

#include "mic_filters_fixture.hpp"

namespace {

using bdsm::output::MicFilters;
using namespace mic_fixture;

/// Three threads that do the pieces of one round after the other.
class Crew {
 public:
  explicit Crew(MicFilters& f) : filters_(f) {
    for (std::thread& t : crew_) t = std::thread([this] { work(); });
  }
  Crew(const Crew&) = delete;
  Crew& operator=(const Crew&) = delete;
  ~Crew() {
    over_.store(true);
    for (std::thread& t : crew_) t.join();
  }
  /// The pieces of the round that begin() has just begun are there to be taken.
  void open() {
    for (auto& d : done_) d.store(0, std::memory_order_relaxed);
    groups_done_.store(0, std::memory_order_relaxed);
    ticket_.store(round_ * kTickets, std::memory_order_release);
    is_open_ = true;
  }
  /// All pieces are done, the join too.
  void close() {
    if (!is_open_) return;
    while (closed_.load(std::memory_order_acquire) != round_) std::this_thread::yield();
    ++round_;
    is_open_ = false;
  }

 private:
  static constexpr std::int64_t kTickets = 1024;  ///< more than a round has pieces and stragglers

  /// Take the next piece, wait for what comes before it, do it.
  void work() {
    const int groups = MicFilters::groups(), units = filters_.units_of(0), each = units + 1;
    while (!over_.load()) {
      std::int64_t t = ticket_.load(std::memory_order_acquire);
      const std::int64_t round = t / kTickets;
      const auto piece = static_cast<int>(t % kTickets);
      if (t < 0 || piece >= groups * each ||
          !ticket_.compare_exchange_weak(t, t + 1, std::memory_order_acq_rel)) {
        std::this_thread::yield();
        continue;
      }
      // Group by group: the first ticket prepares, the others are units, and whoever ends the last one
      // finishes.
      const int g = piece / each, u = piece % each - 1;
      std::atomic<int>& done = done_[at(g)];
      if (u < 0) {
        filters_.prepare(g);
        done.fetch_add(1, std::memory_order_acq_rel);
        continue;
      }
      while (done.load(std::memory_order_acquire) == 0) std::this_thread::yield();
      filters_.unit(g * units + u);
      if (done.fetch_add(1, std::memory_order_acq_rel) != units) continue;
      filters_.finish(g);
      if (groups_done_.fetch_add(1, std::memory_order_acq_rel) != groups - 1) continue;
      filters_.join();
      closed_.store(round, std::memory_order_release);
    }
  }

  MicFilters& filters_;
  std::array<std::atomic<int>, static_cast<std::size_t>(MicFilters::groups())>
      done_{};                            ///< each group's pieces
  std::atomic<int> groups_done_{0};       ///< groups finished
  std::atomic<std::int64_t> ticket_{-1};  ///< round * kTickets + the next piece
  std::atomic<std::int64_t> closed_{-1};  ///< the last round that is joined
  std::atomic<bool> over_{false};         ///< go home
  std::int64_t round_ = 0;                ///< the audio thread's: the round that is open or comes next
  bool is_open_ = false;                  ///< the audio thread's
  std::array<std::thread, 3> crew_;       ///< last: they use all of the above
};

}  // namespace

// The crew against one thread, bit for bit, with the tables handed over before the first sample. Meanwhile a
// builder gives a third microphone, whose sound nobody compares, new tables as fast as it can, filled with
// numbers of its own; it writes each table right after it has borrowed it, so that a reader that is late
// would be seen.
TEST_CASE("a round on several threads gives the bits of one", "[mic_filters][tsan]") {
  const Bridges b(true);
  const Pushes pushes(b, 12000, 40, 21);
  std::vector<std::vector<double>> alone, together(3, std::vector<double>(at(pushes.samples)));
  {
    Filters f(b, 3, 8);
    f.use(response(f.plan, 22), 0, 7.5, 0);
    f.use(response(f.plan, 23), 1, 2.0, 3000);
    alone = f.play(pushes);
  }
  Filters f(b, 3, 8);
  f.use(response(f.plan, 22), 0, 7.5, 0);
  f.use(response(f.plan, 23), 1, 2.0, 3000);
  std::atomic<bool> over{false};
  int built = 0;
  std::thread builder([&] {
    std::mt19937 g(24);
    while (!over.load()) {
      const int t = f.filters.borrow();
      if (t == MicFilters::kNone) {
        std::this_thread::yield();
        continue;
      }
      std::fill_n(f.filters.numbers(t), f.plan.numbers(), 1e-3 * (g() % 100));
      f.filters.hand_over(t, 2, g() % 90, 0);
      ++built;
    }
  });
  {
    Crew crew(f.filters);
    std::mt19937 g(25);
    std::vector<double> x(at(pushes.inputs));
    for (std::int64_t t = 0; t < pushes.samples;) {
      const auto n = static_cast<int>(std::min<std::int64_t>(
          pushes.samples - t, 1 + static_cast<std::int64_t>(g() % Filters::kMostBlock)));
      for (int i = 0; i < n; ++i) {
        pushes.at_sample(t + i, x);
        f.filters.put(x.data());
        if (f.filters.full()) crew.close(), f.filters.begin(), crew.open();
      }
      if (f.filters.needs_round(n)) crew.close();
      f.take(together, t, n);
      t += n;
    }
    crew.close();
  }
  over.store(true);
  builder.join();
  CHECK((alone[0] == together[0]));
  CHECK((alone[1] == together[1]));
  CHECK(built > 3);
}
