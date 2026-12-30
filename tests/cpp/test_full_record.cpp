// -- Tests / the full piano on its board of record: rest, silence, and how far it is from making energy ----
// OBJECT:    what the small boards of the other tests cannot show, because it hangs on the real board's own
//            numbers: a whole grand of 88 keys on the table that is played. That what was pushed comes back,
//            that it falls silent after the last key, and that no block makes energy while all dampers
//            tremble halfway, nor would with a hundred times the fault that playing leaves.
// INVARIANT: the strings, hammers and board are those that play; only the board can be pushed from outside,
//            and be told wrongly what the strings say (Tried).
// ENFORCED:  by hand. The table is worked out by tools from the geometry (tools/bdsmtools/blocks) and is no
//            part of the repository, so where nobody names it these cases are skipped, on CI always:
//              BDSM_LOOP_TABLE=<a table for blocks>.bdsmt test_full_record
//            Either grand, either rate; on a table with rows along the strings these hold their bridge in
//            that direction, too (FullPianoPlan::along). It takes some minutes on one thread, and says what
//            it found. PROGRESS.md has the numbers of the tables of record.
// SEE:       ADR-0012, section 9 (LF5: the limits of rest and silence); ADR-0021; assemblies/full_piano.hpp;
//            junctions/loop_strings.hpp ("What becomes of the energy"); test_full_piano.cpp and
//            test_block_board.cpp (the same questions on small boards, on every machine).
//
// What could go wrong, and which case would show it:
//
//   a force that stays for long moves the board for good,       "what was pushed comes back"
//   or the strings and the board disagree where a row is
//   a piano that hums on when nobody plays                      "silence after the last key"
//   energy from nowhere, from strings that nobody asked         "the books at half pedal"
//   playing that is near the edge without anybody knowing;      "how far it is to the edge"
//   books that would not see it
//
// Left out on purpose, or by mistake. Whoever plays does not ask the strings under felts what they make of a
// block's own moves (loop_strings.hpp, "Who is asked"). What they would have said is a force that the string
// has felt and the board has not: energy from nowhere, or gone there. No proof says that this can never add
// up to a gain. So the last case makes the fault larger until it does. It asks all strings, and tells the
// board (1 - n) times what they say: with n = 0 the board hears everything, with 1 nothing, as in playing,
// and with n so many times the fault, with the same sign.
//
// The books. After every block: what strings, hammers, felts and board hold, less what they held before, less
// what the hammers brought, less the work of the forces from outside. All that is left is what the losses
// took, so it is never above 0, but for the rounding of sums: 1e-14 of the most that was ever held.
//
// While a force from outside stands for long, though, single blocks say little. The board tells all of what
// its modes do but some hundred-thousandths (block_board.hpp, "Rest, and the way back to the modes"), and
// the force times what is missing comes into the books as work that nobody has done. When the board has all
// but settled under the force, a block loses less than that, for the losses go with the square of the speed.
// But the motion swings to and fro, and the error with it, so it adds up to nothing. Under such a force the
// books are therefore read every half second. In the end nothing moves any more, and what they say is the
// rounding of some 700 blocks: up to 1.1e-14 of what is held, by the tables of record.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/assemblies/loop_sources.hpp"
#include "bdsm/assemblies/piano_model.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_strings.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/tables/loop_table.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "full_piano_rig.hpp"

namespace {

using namespace fullrig;
using bdsm::FullPiano;
using bdsm::FullPianoPlan;
using bdsm::LoopBoard;
using bdsm::LoopRows;
using bdsm::LoopStrings;
using bdsm::LoopTable;
using Asks = LoopStrings::Asks;

constexpr double kRounding = 1e-14;  ///< what a block may gain, over the most that was held
/// And what half a second may, some 700 blocks that each round anew.
constexpr double kRoundingOfMany = 5e-14;

// ===========================================================================================================
// The piano of record
// ===========================================================================================================

/// The board that is played, and what a test may do to it.
struct Tried : LoopBoard {
  std::vector<double> push;  ///< [row][32]: a force on every row beside the string's [N]; or empty
  double left_out = 1.0;     ///< n of the overview; it matters only if all strings are asked
  const LoopStrings* strings = nullptr;  ///< whose words they are: a struck key's are always passed on

  /// Room for all this, before the piano is made: `key[s]` is the key of string s.
  void prepare(std::vector<int> key) {
    key_ = std::move(key);
    pulls_.assign(rows().numbers(), 0.0);
    more_.assign(rows().numbers(), 0.0);
  }
  /// As the board has it, with the force from outside. A pull is a force down, a push one up.
  void set_pulls(const double* r) noexcept BDSM_NONBLOCKING {
    if (push.empty()) return LoopBoard::set_pulls(r);
    for (std::size_t i = 0; i < push.size(); ++i) pulls_[i] = r[i] - push[i];
    LoopBoard::set_pulls(pulls_.data());
  }
  /// As the board has it, but calm strings are passed on wrongly.
  void more_pull(const int* rows, int n, const double* more) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i) {
      const int string = rows[i] % LoopBoard::rows().strings;
      const bool struck = strings->struck(key_[static_cast<std::size_t>(string)]);
      const double told = struck ? 1.0 : 1.0 - left_out;
      for (int k = i * kB; k < (i + 1) * kB; ++k) more_[static_cast<std::size_t>(k)] = told * more[k];
    }
    LoopBoard::more_pull(rows, n, more_.data());
  }

 private:
  std::vector<int> key_;
  std::vector<double> pulls_, more_;  ///< what the board is told: it reads them until the block is closed
};

/// Nobody listens.
struct Nobody {
  [[nodiscard]] bool fits(LoopRows /*rows*/) const noexcept { return true; }
  void hear(std::int64_t /*first*/, const double* /*forces*/) noexcept BDSM_NONBLOCKING {}
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return 0; }
  int open(int /*step*/) noexcept BDSM_NONBLOCKING { return 0; }
  void run(int /*step*/, int /*unit*/) noexcept BDSM_NONBLOCKING {}
  void clear() noexcept BDSM_NONBLOCKING {}
  void reset() noexcept BDSM_NONBLOCKING {}
};
static_assert(bdsm::BoardInLoop<Tried> && bdsm::EarsInLoop<Nobody>);

/// The table that BDSM_LOOP_TABLE names, and the grand whose board it is. A case is skipped without one.
struct Record {
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  LoopTable loop;
  std::unique_ptr<PianoSpec> spec;
  std::unique_ptr<Strings> strings;

  Record() {
    // 1. The file.
    const char* const name = std::getenv("BDSM_LOOP_TABLE");
    if (name == nullptr) SKIP("BDSM_LOOP_TABLE names no table for blocks (the file's header)");
    INFO(name);
    std::FILE* const f = std::fopen(name, "rb");
    REQUIRE(f != nullptr);
    std::array<std::byte, 1 << 16> some{};
    for (std::size_t n = 0; (n = std::fread(some.data(), 1, some.size(), f)) > 0;)
      file.insert(file.end(), some.begin(), some.begin() + static_cast<std::ptrdiff_t>(n));
    std::fclose(f);
    REQUIRE(table.open(file) == Status::ok);
    REQUIRE(loop.open(table) == Status::ok);
    // 2. Whose it is: the two grands have different numbers of strings.
    for (int i = 0; i < bdsm::kPianoModels; ++i) {
      const auto model = static_cast<bdsm::PianoModel>(i);
      auto one = std::make_unique<PianoSpec>(bdsm::default_piano_spec(loop.rate_hz(), model));
      if (bdsm::LoopSources::fits(*one, loop)) spec = std::move(one);
    }
    REQUIRE(spec != nullptr);
    // 3. Without its case, which takes from a hammer what the hammer has left and gives nothing back.
    spec->case_noise = false;
    strings = std::make_unique<Strings>(*spec);
  }
  /// So many whole blocks last about `seconds`.
  [[nodiscard]] int blocks(double seconds) const {
    return static_cast<int>(std::lround(seconds * loop.rate_hz() / kB));
  }
  /// The first sample of the block that begins then.
  [[nodiscard]] std::int64_t sample(double seconds) const {
    return static_cast<std::int64_t>(blocks(seconds)) * kB;
  }
  /// Begins a line of the report: which piano, at what rate, and in how many directions its strings pull.
  void say() const {
    std::printf(
        "[record] %d cm, %.0f Hz, %d directions: ", spec->model == bdsm::PianoModel::grand_211 ? 211 : 274,
        loop.rate_hz(), loop.counts().directions);
  }
};

/// A piano of that table at rest, its books, and where its rows are by what the strings are told.
struct Played {
  bdsm::HeapArena arena;
  Tried board;
  Nobody ears;
  FullPiano<Tried, Nobody> piano;
  double sample_s;
  std::vector<double> speed, place;  ///< [row]: the sum of all moves [m/s], and of that [m]
  double held = 0.0;                 ///< the energy after the last block [J]
  double most = 0.0;                 ///< the largest after any block [J]
  double thrown = 0.0;               ///< what the hammers brought, less what they had when caught [J]
  double more = 0.0;                 ///< what the last block has gained by the books: below 0 it lost [J]
  double gain = 0.0;                 ///< the most that a block has gained by the books [J]
  double gained = 0.0;               ///< all such gains together [J]

  Played(const Record& record, Asks asks, double left_out = 1.0)
      : arena(LoopBoard::required_bytes(record.loop)), sample_s(1.0 / record.loop.rate_hz()) {
    REQUIRE(board.init(arena, record.loop) == Status::ok);
    std::vector<int> key;
    for (int s = 0; s < record.loop.counts().strings; ++s)
      key.push_back(record.loop.note(s) - PianoSpec::kLowestNote);
    board.prepare(std::move(key));
    board.left_out = left_out;
    board.strings = &piano.strings();
    const bdsm::VirtualMicSpec above{0.0, 0.0, 1.0};  // a plan has one, though nobody listens
    FullPianoPlan plan;
    plan.piano = record.spec.get();
    plan.table = &record.strings->table;
    plan.mics = {&above, 1};
    plan.rounds.asks = asks;
    plan.along = record.loop.counts().directions == bdsm::kLoopAxes;
    REQUIRE(piano.init(plan, board, ears) == Status::ok);
    speed.assign(at(board.rows().count()), 0.0);
    place.assign(speed.size(), 0.0);
  }
  /// The next block with these messages, and its books.
  void block(const Score& score) {
    const std::vector<bdsm::TimedMidi> now = score.in(piano.time(), kB);
    piano.play(now.data(), static_cast<int>(now.size()));
    // 1. Where the rows go, and what the forces from outside did: force times way, sample by sample. A move
    //    is made half at the sample's start and half at its end, so its mean speed has half of it.
    double work = 0.0;
    const double* const d = board.moves();
    for (std::size_t r = 0; r < speed.size(); ++r)
      for (std::size_t m = 0; m < kB; ++m) {
        const double way = sample_s * (speed[r] + 0.5 * d[r * kB + m]);
        if (!board.push.empty()) work += board.push[r * kB + m] * way;
        speed[r] += d[r * kB + m];
        place[r] += way;
      }
    // 2. The energy, beside what came.
    const double now_held = piano.energy(), now_thrown = piano.books().thrown - piano.books().caught;
    more = (now_held - held) - (now_thrown - thrown) - work;
    held = now_held;
    thrown = now_thrown;
    most = std::fmax(most, held);
    gain = std::fmax(gain, more);
    gained += std::fmax(more, 0.0);
  }
  /// The books have seen a gain. (Written so that an energy which is no number counts as one.)
  [[nodiscard]] bool gains() const { return !(std::isfinite(held) && gain <= kRounding * most); }
  /// There is no use in going on: a hundred times what was brought, or no number any more.
  [[nodiscard]] bool wild() const { return !(held <= 100.0 * std::fmax(thrown, 1.0)); }
  /// The farthest that a row is from where it was at rest [m].
  [[nodiscard]] double farthest() const {
    double x = 0.0;
    for (const double p : place) x = std::fmax(x, std::fabs(p));
    return x;
  }
};

/// Keys all over the keyboard, 160 a second and each let go 20 ms later, while the pedal stands halfway and
/// trembles: every damper presses a little, now more and now less, and every string sounds. No other playing
/// has so many strings that nobody asks and that do not answer as the board reckons.
Score trembling(const Record& record, double seconds) {
  std::mt19937 rng(11);
  std::vector<Message> all;
  const std::int64_t end = record.sample(seconds);
  for (std::int64_t t = 0; t < end; t += 1200) all.push_back(cc(t, 64, 56 + static_cast<int>(rng() % 17)));
  for (std::int64_t t = 500; t < end; t += 300) {
    const int note = 21 + static_cast<int>(rng() % 88);
    all.push_back(on(t, note, 40 + static_cast<int>(rng() % 88)));
    all.push_back(off(t + 900, note));
  }
  return Score(all);
}

// ===========================================================================================================
// At rest
// ===========================================================================================================

// Claim: a force that stays for twenty seconds moves the bridges, and two seconds after it has gone no row is
// more than a nanometre from where it was (ADR-0012, LF5), neither by what the strings were told nor by what
// the board says itself. And of its work nothing is made more: the piano loses something in every half second
// under the force (the overview, "The books"), and in every block when the force has gone. Method: 1 N on
// every eighth row at once, up and down by turns, which is more than the one row that the limit speaks of;
// the dampers are down.
TEST_CASE("full piano on record: what was pushed comes back", "[record]") {
  const bdsm::DenormalGuard small_numbers;
  const Record record;
  const Score nothing({});
  Played p(record, Asks::struck);
  const int rows = p.board.rows().count();
  p.board.push.assign(p.board.rows().numbers(), 0.0);
  const auto push = [&](double newtons) {
    for (int r = 5, i = 0; r < rows; r += 8, ++i)
      std::fill_n(p.board.push.begin() + r * kB, kB, i % 2 == 0 ? newtons : -newtons);
  };
  push(1.0);
  double in_half_a_second = -1.0;  // the most that one has gained
  for (int i = 0; i < 40; ++i) {
    double more = 0.0;
    for (int k = record.blocks(0.5); k > 0; --k) p.block(nothing), more += p.more;
    in_half_a_second = std::fmax(in_half_a_second, more);
  }
  const double under = p.farthest(), in_a_block = p.gain;
  p.gain = 0.0;  // from here on every block counts
  push(0.0);
  for (int k = record.blocks(2.0); k > 0; --k) p.block(nothing);
  double apart = 0.0;  // between the strings' reckoning and the board's
  for (int r = 0; r < rows; ++r)
    apart = std::fmax(apart, std::fabs(p.board.board().places()[r] - p.place[at(r)]));
  record.say();
  std::printf("1 N on every eighth row for 20 s moves one by %.3g um; 2 s later %.2g nm are left,",
              1e6 * under, 1e9 * p.farthest());
  std::printf(" strings and board %.2g nm apart; %.3g J held,", 1e9 * apart, p.most);
  std::printf(" half a second under the force gained %.1e J, a block of it %.1e, and one behind it %.1e\n",
              in_half_a_second, in_a_block, p.gain);
  CHECK(under > 1e-7);
  CHECK(p.farthest() < 1e-9);
  CHECK(apart < 1e-9);
  CHECK(in_half_a_second <= kRoundingOfMany * p.most);
  CHECK_FALSE(p.gains());
}

// Claim: when the last key and the pedal are let go the piano falls silent, at most one and a half times as
// late as the engine's piano on the whole board (ADR-0012, LF5). That one needs 4.06 s for this on the grand
// of 211 cm at 48 kHz (the research on the full board, 27 December 2026); nobody has timed the other grand,
// which is held to the same number. Silent: strings and board hold less than 9.5e-18 J, below which the
// engine's piano may sleep. Method: twelve keys from A0 to D#7 ring under the pedal for ten seconds.
TEST_CASE("full piano on record: silence after the last key", "[record]") {
  const bdsm::DenormalGuard small_numbers;
  const Record record;
  constexpr double kSilent = 9.5e-18, kEngine = 4.06;
  const std::int64_t let_go = record.sample(10.0);
  std::vector<Message> all = {cc(0, 64, 127), cc(let_go, 64, 0)};
  int i = 0;
  for (const int note : {21, 26, 33, 39, 46, 53, 59, 66, 73, 80, 87, 99}) {
    all.push_back(on(40 + 37 * i++, note, 90));
    all.push_back(off(let_go, note));
  }
  const Score score(all);
  Played p(record, Asks::struck);
  while (p.piano.time() < let_go) p.block(score);
  const double then = p.held;
  std::int64_t loud = let_go;  // the end of the last block with more than silence
  while (p.piano.time() < let_go + record.sample(3.0 * kEngine)) {
    p.block(score);
    if (!(p.held <= kSilent)) loud = p.piano.time();
  }
  const double after_s = static_cast<double>(loud - let_go) / record.loop.rate_hz();
  record.say();
  std::printf("let go with %.3g J it is silent after %.2f s, with %.1e J in the end; a block gained %.1e J\n",
              then, after_s, p.held, p.gain);
  CHECK(then > 1e-3);
  CHECK(after_s < 1.5 * kEngine);
  CHECK_FALSE(p.gains());
}

// ===========================================================================================================
// Energy
// ===========================================================================================================

// Claim: by the rule that plays no block gains anything, in the music that is hardest on it. Method: the
// books of every block of ten seconds while all dampers tremble halfway.
TEST_CASE("full piano on record: the books at half pedal", "[record]") {
  const bdsm::DenormalGuard small_numbers;
  const Record record;
  constexpr double kSeconds = 10.0;
  const Score score = trembling(record, kSeconds);
  Played p(record, Asks::struck);
  for (int k = record.blocks(kSeconds); k > 0; --k) p.block(score);
  record.say();
  std::printf("%.0f s at half pedal: %.3g J brought, %.3g held at the most, %.3g in the end;", kSeconds,
              p.thrown, p.most, p.held);
  std::printf(" a block gained %.1e J, all %.1e J\n", p.gain, p.gained);
  CHECK(p.thrown > 1.0);
  CHECK_FALSE(p.gains());
}

// Claim: playing is far from the edge. With a hundred times the fault that playing leaves still no block
// gains; and with some more the energy grows without end, and the books show it, so that the case before this
// one would have seen a fault. Method: the overview, "Left out on purpose, or by mistake"; the fault is made
// larger until something gains.
TEST_CASE("full piano on record: how far it is to the edge", "[record]") {
  const bdsm::DenormalGuard small_numbers;
  const Record record;
  constexpr double kSeconds = 3.0;
  const Score score = trembling(record, kSeconds);
  double holds = 0.0, gains = 0.0;  // the largest n with which it held, and the first with which it did not
  for (const double times : {1.0, 100.0, 200.0, 300.0, 1000.0, 3000.0}) {
    Played p(record, Asks::all, times);
    int k = 0;
    while (k < record.blocks(kSeconds) && !p.wild()) p.block(score), ++k;
    record.say();
    std::printf(
        "%.0f times the fault, %.2f s: %.3g J brought, %.3g held at the most, a block gained %.1e J\n", times,
        k * kB / record.loop.rate_hz(), p.thrown, p.most, p.gain);
    if (p.gains()) {
      gains = times;
      break;
    }
    holds = times;
  }
  CHECK(holds >= 100.0);
  CHECK(gains > holds);
}

// Claim: what the last case makes larger is the fault of playing itself: with n = 1 it is the playing, to
// rounding, although the board gets there by its other way, a whole closing and then one more, where playing
// goes to the struck keys' rows alone. And with n = 0 it is not, so somebody has something to say here that
// playing leaves out. Method: the forces on all rows, for half a second.
TEST_CASE("full piano on record: once the fault is the playing itself", "[record]") {
  const bdsm::DenormalGuard small_numbers;
  const Record record;
  const Score score = trembling(record, 0.5);
  Played plays(record, Asks::struck), once(record, Asks::all, 1.0), never(record, Asks::all, 0.0);
  double all = 0.0, of_once = 0.0, of_never = 0.0;  // squares of the forces, and of what the others are off
  for (int k = record.blocks(0.5); k > 0; --k) {
    for (Played* const p : {&plays, &once, &never}) p->block(score);
    const double* const f = plays.board.forces();
    for (std::size_t i = 0; i < plays.board.rows().numbers(); ++i) {
      const double a = once.board.forces()[i] - f[i], b = never.board.forces()[i] - f[i];
      all += f[i] * f[i], of_once += a * a, of_never += b * b;
    }
  }
  record.say();
  std::printf("playing leaves out %.1f dB of the forces; once the fault is playing to %.0f dB\n",
              10.0 * std::log10(of_never / all), 10.0 * std::log10(of_once / all));
  CHECK(all > 0.0);
  CHECK(of_once < 1e-20 * all);
  CHECK(of_never > 1e-12 * all);
}

}  // namespace
