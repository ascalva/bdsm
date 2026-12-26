// -- Tests / MicFilters on several threads: the same bits as on one -----------------------------------------
// OBJECT:    output/mic_filters.hpp with its round's pieces spread over three threads, the samples coming and
//            going on a fourth, and a builder on a fifth that borrows, writes and hands over tables all the
//            while.
// INVARIANT: the threads wait for each other only where the overview says they must: the units of a step for
//            those of the step before, begin() for the round before.
// ENFORCED:  ctest, from this file, under ThreadSanitizer too (the label tsan).
// SEE:       mic_filters.hpp (the pieces, the tables' owners); test_mic_filters.cpp (that the bits are the
//            right ones); mic_filters_fixture.hpp.
//
// Why it matters. Two pieces that write to the same number would be heard once in a while as a click that
// nobody can repeat. ThreadSanitizer sees such a pair whether or not it does harm in that run.
//
// How it works. A crew of three takes the units of a round in turn, each unit as a ticket: a thread takes the
// next one, waits until the step before is done, and does it. That is a poor way to share work and a good one
// to bring the units together in ever new ways. The audio thread puts samples in while the crew works, and
// closes the round when it needs the sound.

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

/// Three threads that do the units of one round after the other.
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
  /// The units of the round that begin() has just begun are there to be taken.
  void open() {
    done_.store(0, std::memory_order_relaxed);
    ticket_.store(round_ * kTickets, std::memory_order_release);
    is_open_ = true;
  }
  /// All units are done.
  void close() {
    if (!is_open_) return;
    while (closed_.load(std::memory_order_acquire) != round_) std::this_thread::yield();
    ++round_;
    is_open_ = false;
  }

 private:
  static constexpr std::int64_t kTickets = 4096;  ///< more than a round has units and stragglers

  /// Take the next unit, wait for the step before it, do it.
  void work() {
    std::vector<int> first{0};  // the first unit of each step, and the end
    for (int g = 0; g < MicFilters::groups(); ++g) first.push_back(first.back() + filters_.units_of(g));
    while (!over_.load()) {
      std::int64_t t = ticket_.load(std::memory_order_acquire);
      const std::int64_t round = t / kTickets;
      const auto p = static_cast<int>(t % kTickets);
      if (t < 0 || p >= first.back() || !ticket_.compare_exchange_weak(t, t + 1, std::memory_order_acq_rel)) {
        std::this_thread::yield();
        continue;
      }
      std::size_t step = 0;
      while (p >= first[step + 1]) ++step;
      while (done_.load(std::memory_order_acquire) < first[step]) std::this_thread::yield();
      filters_.unit(p);
      if (done_.fetch_add(1, std::memory_order_acq_rel) + 1 == first.back())
        closed_.store(round, std::memory_order_release);
    }
  }

  MicFilters& filters_;
  std::atomic<int> done_{0};              ///< units of the round that are done
  std::atomic<std::int64_t> ticket_{-1};  ///< round * kTickets + the next unit
  std::atomic<std::int64_t> closed_{-1};  ///< the last round that is done
  std::atomic<bool> over_{false};         ///< go home
  std::int64_t round_ = 0;                ///< the audio thread's: the round that is open or comes next
  bool is_open_ = false;                  ///< the audio thread's
  std::array<std::thread, 3> crew_;       ///< last: they use all of the above
};

/// The sound of the pushes with the crew at work: this thread puts the samples in and takes them out, in
/// blocks of random length, and waits for a round only when it needs its sound or the next one has to begin.
std::vector<std::vector<double>> play_with_a_crew(Filters& f, const Pushes& pushes) {
  std::vector<std::vector<double>> y(at(f.filters.mics()), std::vector<double>(at(pushes.samples)));
  Crew crew(f.filters);
  std::mt19937 g(25);
  std::vector<double> x(at(pushes.inputs));
  for (std::int64_t t = 0; t < pushes.samples;) {
    const auto n = static_cast<int>(
        std::min<std::int64_t>(pushes.samples - t, 1 + static_cast<std::int64_t>(g() % Filters::kMostBlock)));
    for (int i = 0; i < n; ++i) {
      pushes.at_sample(t + i, x);
      f.filters.put(x.data());
      if (f.filters.full()) crew.close(), f.filters.begin(), crew.open();
    }
    if (f.filters.needs_round(n)) crew.close();
    f.take(y, t, n);
    t += n;
  }
  crew.close();
  return y;
}

}  // namespace

// The crew against one thread, bit for bit, with the tables handed over before the first sample. Meanwhile a
// builder gives a third microphone, whose sound nobody compares, new tables as fast as it can, filled with
// numbers of its own; it writes each table right after it has borrowed it, so that a reader that is late
// would be seen. All of it twice: with units as the engine will have them, and with ones so short that every
// step of every layer is shared by several.
TEST_CASE("a round on several threads gives the bits of one", "[mic_filters][tsan]") {
  const Bridges b(true);
  const Pushes pushes(b, 12000, 40, 21);
  const auto set_up = [](Filters& f) {
    f.use(response(f.plan, 22), 0, 7.5, 0);
    f.use(response(f.plan, 23), 1, 2.0, 3000);
  };
  Filters one(b, 3, 8);
  set_up(one);
  const std::vector<std::vector<double>> alone = one.play(pushes);
  for (const double longest_unit_us : {5.0, 0.01}) {
    CAPTURE(longest_unit_us);
    Filters f(b, 3, 8, longest_unit_us);
    set_up(f);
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
    const std::vector<std::vector<double>> together = play_with_a_crew(f, pushes);
    over.store(true);
    builder.join();
    CHECK((alone[0] == together[0]));
    CHECK((alone[1] == together[1]));
    CHECK(built > 3);
  }
}
