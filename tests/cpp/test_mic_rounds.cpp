// -- Tests / MicRounds: filters that work in rounds, beside a board's passes, give the bits of one thread ---
// OBJECT:    the tests of bdsm/assemblies/mic_rounds.hpp: made-up filters whose rounds the workers of a pool
//            take whenever the passes of a live board leave them time, held against the same filters worked
//            out at once on one thread.
// INVARIANT: the filters are nonsense, but nonsense of the right shape: steps of which each takes in all that
//            the one before it has left, what is written while a round runs apart from what it reads, and a
//            sound that hangs on every force so far. So a unit that runs twice, too early or beside the
//            caller gives other bits, or a data race that ThreadSanitizer reports.
// ENFORCED:  by construction.
// SEE:       mic_rounds.hpp; test_ahead_job.cpp (two jobs for one group, by themselves); test_live_pass.cpp
//            (the passes); test_mic_filters.cpp (the real filters).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/live_body.hpp"
#include "bdsm/assemblies/mic_rounds.hpp"
#include "bdsm/rt/arena.hpp"

#include "made_live_board.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::MicRounds;
using bdsm::Status;
using bdsmtest::pool::HookedParkWait;
using bdsmtest::pool::HookedSpinWait;
using bdsmtest::pool::kTsan;
using bdsmtest::pool::TestPool;

/// i as an index.
constexpr std::size_t at(int i) { return static_cast<std::size_t>(i); }

/// Made-up filters in the shape of MicFilters: four forces come in sample by sample and two sounds go out, 16
/// samples to a round, whose sound is due 4 samples after the round has begun. A round has four steps.
class MadeFilters {
 public:
  static constexpr int kInputs = 4, kTick = 16, kLate = 4, kSteps = 4, kUnits = 5;

  [[nodiscard]] bool ready() const noexcept { return true; }
  [[nodiscard]] static constexpr int groups() noexcept { return kSteps; }
  [[nodiscard]] int units_of(int) const noexcept { return kUnits; }
  [[nodiscard]] int cost_of(int p) const noexcept { return 1 + p % 3; }

  void clear() noexcept BDSM_NONBLOCKING { *this = MadeFilters(); }
  void put(const double* x) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < kInputs; ++i) in_[at(writing_)][at(filled_ * kInputs + i)] = x[i];
    ++filled_;
  }
  [[nodiscard]] bool full() const noexcept BDSM_NONBLOCKING { return filled_ == kTick; }
  void begin() noexcept BDSM_NONBLOCKING { writing_ = 1 - writing_, filled_ = 0, ++round_; }
  /// The sound before the first round reaches it is silence.
  [[nodiscard]] bool needs_round(int n) const noexcept BDSM_NONBLOCKING {
    return taken_ + n > (round_ - 1) * kTick + kLate;
  }
  void take(double* const* out, int n) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i, ++taken_)
      for (int m = 0; m < 2; ++m) out[m][i] = sound_[at(m)][at(static_cast<int>(taken_ % kKept))];
  }

  /// Unit p: a state of its own, driven by the round's forces in the first step, by all that the step before
  /// has left in the others. The last step's units each write some of the sound of the round's 16 samples,
  /// kLate samples on.
  void unit(int p) noexcept BDSM_NONBLOCKING {
    const int g = p / kUnits, u = p % kUnits;
    double drive = 0.0;
    if (g == 0)
      for (double x : in_[at(1 - writing_)]) drive = 0.7 * drive + x * (1.0 + u);
    else
      for (int k = 0; k < kUnits; ++k) drive = 0.7 * drive + state_[at((g - 1) * kUnits + k)];
    double x = state_[at(p)];
    for (int k = 0; k < 60; ++k) x = 0.95 * x + (0.01 + 0.001 * p) * drive;
    state_[at(p)] = x;
    for (int j = u; g == kSteps - 1 && j < 2 * kTick; j += kUnits)
      sound_[at(j % 2)][at(static_cast<int>(((round_ - 1) * kTick + kLate + j / 2) % kKept))] = x * (1.0 + j);
  }
  /// All units in order.
  void run() noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < kSteps * kUnits; ++p) unit(p);
  }

 private:
  static constexpr int kKept = 8 * kTick;  ///< samples of sound that are kept
  std::array<std::array<double, kTick * kInputs>, 2> in_{};
  std::array<double, kSteps * kUnits> state_{};
  std::array<std::array<double, kKept>, 2> sound_{};
  int filled_ = 0, writing_ = 0;
  std::int64_t round_ = 0, taken_ = 0;
};

/// A live board whose passes a pool makes, with the filters' rounds behind them, against the filters alone.
/// The forces on the board's first ends are the filters' input. Buffers of 1 to 70 samples; now and then the
/// filters are cleared.
template <class Wait>
void beside_the_passes(TestPool<Wait>& ex, unsigned seed, int samples) {
  const std::vector<std::byte> file = bdsmtest::MadeLive(seed).table().file();
  bdsm::ModeTable table;
  REQUIRE(table.open(file) == Status::ok);
  bdsm::HeapArena of_board(bdsm::LiveBoard::required_bytes(table));
  bdsm::LiveBoard board;
  REQUIRE(board.init(of_board, table, 48000.0) == Status::ok);
  const int most = ex.max_participants();
  bdsm::HeapArena of_body(bdsm::LiveBodyAhead::required_bytes(board, 1, most));
  bdsm::LiveBodyAhead body;
  const std::vector<double> z(at(2 * board.strings()), 4.0);
  REQUIRE((body.init(of_body, board, 1, most) == Status::ok && body.take_strings(z.data()) == Status::ok));
  MadeFilters shared, alone;
  bdsm::HeapArena of_rounds(MicRounds<MadeFilters>::required_bytes(shared, most));
  MicRounds<MadeFilters> rounds;
  REQUIRE(rounds.init(of_rounds, shared, most) == Status::ok);
  if (most > 1) {
    REQUIRE(body.template bind<Wait>(ex) == Status::ok);
    REQUIRE(body.stand_behind(rounds) == Status::ok);
  }

  std::mt19937 rng(seed);
  std::normal_distribution<double> g;
  std::vector<double> r(z.size());
  std::array<std::vector<double>, 2> a, b;
  bdsmtest::Watchdog dog("mic rounds", [&ex](std::FILE* f) { ex.dump(f); });
  std::uint64_t buffer = 0;
  bool same = true;
  double most_heard = 0.0;
  for (int k = 0; k < samples;) {
    dog.tick();
    const int n = std::min(samples - k, 1 + static_cast<int>(rng() % 70));
    REQUIRE(ex.begin_block(++buffer, most) == Status::ok);
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(most));
    body.begin_buffer(cap), rounds.begin_buffer(cap);
    for (int s = 0; s < n; ++s, ++k) {
      if (k % bdsm::LiveBody::kSamples == 0) body.begin();
      for (double& x : r) x = 0.1 * g(rng);
      body.sample(r.data());
      rounds.put(body.forces());
      alone.put(body.forces());
      if (alone.full()) alone.begin(), alone.run();
    }
    double *to_a[2], *to_b[2];
    for (std::size_t m = 0; m < 2; ++m) {
      a[m].assign(at(n), 0.0), b[m].assign(at(n), 0.0);
      to_a[m] = a[m].data(), to_b[m] = b[m].data();
    }
    rounds.take(to_a, n), alone.take(to_b, n);
    same = same && a == b;
    for (double x : b[0]) most_heard = std::max(most_heard, std::fabs(x));
    ex.end_block();
    REQUIRE(same);
    if (buffer % 40 == 39) rounds.clear(), alone.clear();
  }
  CHECK(most_heard > 0.0);
}

}  // namespace

// Claim: the sound is that of the filters worked out at once on one thread, to the last bit, for 1 to 5
// participants which come late, stay away, stop and hesitate, with buffers that end anywhere, beside the
// passes of a live board on the same threads; also on waits that park.
TEST_CASE("mic rounds: the bits of one thread, beside the board's passes", "[mic_rounds][tsan]") {
  constexpr int kSamples = kTsan ? 600 : 6000;
  for (int p = 1; p <= std::min(bdsmtest::pool::max_spin_p(), 5); ++p) {
    CAPTURE(p);
    TestPool<HookedSpinWait> pool({.workers = p - 1, .controls = bdsmtest::pool::all_controls(200U + p)});
    beside_the_passes(pool, 60U + p, kSamples);
  }
  TestPool<HookedParkWait> pool({.workers = 3, .controls = bdsmtest::pool::all_controls(210)});
  beside_the_passes(pool, 70, kSamples);
}

// Claim: without a group the caller works each round out itself, when it is wanted; and what cannot be is
// refused, by a body without a group too.
TEST_CASE("mic rounds: alone, and what is refused", "[mic_rounds]") {
  MadeFilters filters, twin;
  bdsm::HeapArena memory(MicRounds<MadeFilters>::required_bytes(filters, 3)), small(64);
  MicRounds<MadeFilters> rounds;
  CHECK_FALSE(rounds.ready());
  CHECK(rounds.init(memory, filters, 0) == Status::invalid_argument);
  CHECK(rounds.init(small, filters, 3) == Status::out_of_memory);
  CHECK_FALSE(rounds.ready());
  REQUIRE(rounds.init(memory, filters, 3) == Status::ok);
  bdsm::LiveBodyAhead body;
  CHECK(body.stand_behind(rounds) == Status::not_ready);
  rounds.begin_buffer(2);
  double sound[2] = {}, other[2] = {};
  double *to[2] = {&sound[0], &sound[1]}, *from[2] = {&other[0], &other[1]};
  bool same = true;
  for (int k = 0; k < 100; ++k) {
    const double x[MadeFilters::kInputs] = {std::sin(0.1 * k), 1.0, -0.3 * k, 0.5};
    rounds.put(x), twin.put(x);
    if (twin.full()) twin.begin(), twin.run();
    rounds.take(to, 1), twin.take(from, 1);
    same = same && sound[0] == other[0] && sound[1] == other[1];
  }
  CHECK((same && sound[0] != 0.0));
}
