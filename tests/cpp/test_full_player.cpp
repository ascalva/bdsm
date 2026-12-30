// -- Tests / FullPlayer: a full piano under a host that cuts the time as it likes ---------------------------
// OBJECT:    assemblies/full_player.hpp: the small piano of four keys, a host whose buffers have any
//            length, the microphones' filters or the plainest of ears, and threads that come and go.
// INVARIANT: the reference is the same piano without a player, which is given whole blocks with their
//            messages (Plain). What the microphones ought to hear of it say filters that are fed by hand
//            with its forces, sample by sample (Microphones::heard).
// ENFORCED:  by construction. A host reads the sound of its samples as soon as play() has returned, never
//            later (Host::read), so sound that is not there yet shows everywhere.
// SEE:       full_player.hpp (the overview); test_full_piano.cpp (the piano itself);
//            test_loop_microphones.cpp (the ears); test_list_job.cpp (the threads' part).
//
// What could go wrong, and which case would show it:
//
//   a message in the wrong block, or at a wrong sample of it;      "any buffers"
//   sound read before it is there; a delay that nobody needs
//   a delay that is too short for ears that hear at once; a call   "how late, and how long a call waits"
//   that waits for more blocks than it has to
//   a call that leaves before a worker has come, and all its       "small buffers, and nobody comes"
//   work to the next one
//   a change that acts before a note that was sent ahead of it,    "changes between two notes"
//   or behind the next one
//   an "all sound off" that reaches back into sound that some      "all sound off"
//   hosts have heard and others not
//   the audio thread and the workers at the same place at the      "on several threads" (ThreadSanitizer)
//   same time
//   a piano at rest that keeps the threads busy, or its ears       "asleep"
//   one that is to stay awake and falls asleep, or never does      "kept awake"
//   an event without a place; a plan that is none; an allocation   "refusals, a full ring, and nothing
//                                                                  allocates"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/full_piano.hpp"
#include "bdsm/assemblies/full_player.hpp"
#include "bdsm/assemblies/loop_microphones.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/list_job.hpp"
#include "bdsm/rt/sync.hpp"

#include "full_piano_rig.hpp"
#include "mic_filters_fixture.hpp"
#include "rt_probe.hpp"
#include "small_full_piano.hpp"
#include "test_pool.hpp"

namespace {

using namespace fullrig;
using bdsm::FullPiano;
using bdsm::FullPianoPlan;
using bdsm::FullPlayer;
using bdsm::FullPlayerPlan;
using bdsm::LoopMicrophones;
using bdsm::LoopRows;
using bdsm::TimedMidi;
using Board = Tabled::Board;

constexpr int kRows = 24;                     ///< the small piano's: twelve strings, up and down, then across
constexpr std::size_t kNumbers = kRows * kB;  ///< forces in a block
constexpr int kSamples = kBlocks * kB;        ///< the whole piece

/// The small piano, at the rate of the microphones' plan (mic_filters_fixture.hpp).
const Small& small() {
  static const Small one(44100.0);
  return one;
}

// ===========================================================================================================
// Ears
// ===========================================================================================================

/// Ears that keep every force, and hear it at once: the plainest there are.
class Recorder {
 public:
  /// Room for so many blocks.
  explicit Recorder(int blocks) : kept_(at(blocks) * kNumbers) {}
  [[nodiscard]] bool fits(LoopRows rows) const noexcept { return rows.count() == kRows; }
  void hear(std::int64_t first, const double* forces) noexcept BDSM_NONBLOCKING {
    const auto from = static_cast<std::size_t>(first) * kRows;
    for (std::size_t i = 0; i < kNumbers && from + i < kept_.size(); ++i)
      kept_[from + i] = forces != nullptr ? forces[i] : 0.0;
  }
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return 0; }
  int open(int /*step*/) noexcept BDSM_NONBLOCKING { return 0; }
  void run(int /*step*/, int /*unit*/) noexcept BDSM_NONBLOCKING {}
  void clear() noexcept BDSM_NONBLOCKING {}
  void reset() noexcept BDSM_NONBLOCKING {}
  [[nodiscard]] std::int64_t heard_after(std::int64_t blocks) const noexcept BDSM_NONBLOCKING {
    return blocks * kB;
  }
  /// "Microphone" 0 is the force on the first string's end up and down, 1 the one across.
  void sound(int mic, std::int64_t first, int n, double* out) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i) {
      const std::int64_t t = first + i;
      out[i] = t < 0 ? 0.0
                     : kept_[at(static_cast<int>(t / kB)) * kNumbers + at(mic * (kRows / 2) * kB) +
                             at(static_cast<int>(t % kB))];
    }
  }
  /// The forces of all blocks there is room for, [block][row][32].
  [[nodiscard]] std::span<const double> all() const { return kept_; }

 private:
  std::vector<double> kept_;
};
static_assert(bdsm::SoundInLoop<Recorder>);
static_assert(bdsm::SoundInLoop<LoopMicrophones>);

/// The small piano's rows as the microphones' filters see a bridge: every row is a point, and a pattern
/// moves either the twelve that go up and down or the twelve across.
mic_fixture::Bridges rows_as_points() {
  mic_fixture::Bridges b(false);
  constexpr int kAll = mic_fixture::kPatterns[0];
  std::mt19937 g(78);
  std::normal_distribution<double> d;
  b.inputs = b.points = kRows, b.run = {0, kRows / 2, kRows};
  b.pattern.assign(at(kRows * kAll), 0.0);
  for (int p = 0; p < kRows; ++p)
    for (int q = p < kRows / 2 ? 0 : 1; q < kAll; q += 2) b.pattern[at(p * kAll + q)] = d(g);
  return b;
}

/// Two microphones that hear noise which dies away, for any response will do: as the ears of a player,
/// and as filters to be fed by hand.
struct Microphones {
  mic_fixture::Bridges bridges = rows_as_points();
  mic_fixture::Filters by_hand{bridges, 2, 4};
  bdsm::HeapArena memory{
      LoopMicrophones::required_bytes(by_hand.spec, FullPlayer<Board, LoopMicrophones>::kKept)};
  LoopMicrophones ears;

  Microphones() {
    REQUIRE(ears.init(memory, by_hand.spec, FullPlayer<Board, LoopMicrophones>::kKept) == Status::ok);
    for (int m = 0; m < 2; ++m) {
      const std::vector<double> numbers = mic_fixture::table(
          by_hand.plan, mic_fixture::response(by_hand.plan, 90 + static_cast<unsigned>(m)));
      by_hand.use_table(numbers, m, 10.0 * m, 0);
      const int t = ears.filters().borrow();
      std::copy(numbers.begin(), numbers.end(), ears.filters().numbers(t));
      ears.filters().hand_over(t, m, 10.0 * m, 0);
    }
    // Every table in its place from the first sample on.
    ears.settle();
    const std::vector<double> nothing(at(kRows));
    while (!by_hand.filters.full()) by_hand.filters.put(nothing.data());
    by_hand.filters.begin(), by_hand.filters.run(), by_hand.filters.clear();
  }
  /// What they hear of these forces, [block][row][32], each sample put in and then taken out.
  std::array<std::vector<double>, 2> heard(std::span<const double> forces) {
    const std::size_t n = forces.size() / kRows;
    std::vector<std::vector<double>> y(2, std::vector<double>(n));
    std::array<double, kRows> x{};
    for (std::size_t t = 0; t < n; ++t) {
      for (std::size_t r = 0; r < kRows; ++r) x[r] = forces[t / kB * kNumbers + r * kB + t % kB];
      by_hand.filters.put(x.data());
      by_hand.take(y, static_cast<std::int64_t>(t), 1);
      if (by_hand.filters.full()) by_hand.filters.begin(), by_hand.filters.run();
    }
    return {y[0], y[1]};
  }
};

// ===========================================================================================================
// The piano without a player, and with one
// ===========================================================================================================

/// The reference: the piano gets whole blocks, each with its messages.
struct Plain {
  Tabled on{small()};
  Recorder ears;
  FullPiano<Board, Recorder> piano;
  std::array<std::vector<double>, 2>
      knocks;  ///< [microphone][sample]: the case, no less late than the filters
  Plain(const Score& score, int blocks) : ears(blocks) {
    FullPianoPlan plan = small().plan();
    plan.case_delay = 2 * kB;
    REQUIRE(piano.init(plan, on.board, ears) == Status::ok);
    for (std::vector<double>& x : knocks) x.resize(at(blocks * kB));
    for (int k = 0; k < blocks; ++k) {
      for (int j = 0; j < 2; ++j) piano.knocks().sound(j, k * kB, kB, knocks[at(j)].data() + k * kB);
      const std::vector<TimedMidi> now = score.in(k * kB, kB);
      piano.play(now.data(), static_cast<int>(now.size()));
    }
  }
};

/// A host. It sends what a score has in each of its buffers, has them played in as many parts as it
/// takes, and reads the sound of each part at once.
template <class Ears>
struct Host {
  Tabled on{small()};
  Ears& ears;
  Score score;
  FullPlayer<Board, Ears> player;
  bool ahead = false;  ///< a buffer's messages come in a call before it, which is for no samples
  std::array<std::vector<double>, 2> sound, knocks;  ///< [microphone][sample]: all that it got

  Host(Ears& e, Score s, const FullPlayerPlan& plan = {.piano = small().plan()})
      : ears(e), score(std::move(s)) {
    REQUIRE(player.init(plan, on.board, ears) == Status::ok);
  }
  /// The next n samples.
  void buffer(int n, int participants = 1) {
    int refused = 0;
    for (const TimedMidi& m : score.in(player.time(), n)) refused += !player.send(m);
    if (refused > 0) FAIL("no place for " << refused << " messages");
    if (ahead) player.play(0, participants);
    for (int left = n; left > 0;) {
      const int part = std::min(left, player.kMostSamples);
      player.play(part, participants);
      read(part);
      left -= part;
    }
  }
  /// The last n samples that can be heard now.
  void read(int n) {
    const std::int64_t from = player.heard() - n;
    for (int j = 0; j < 2; ++j) {
      const auto more = [n](std::vector<double>& x) {
        x.resize(x.size() + at(n));
        return x.data() + x.size() - n;
      };
      ears.sound(j, from, n, more(sound[at(j)]));
      player.knocks().sound(j, from, n, more(knocks[at(j)]));
    }
  }
  /// Up to sample `end`, in buffers of these lengths again and again.
  void play_to(std::int64_t end, const std::vector<int>& cut, int participants = 1) {
    for (std::size_t i = 0; player.time() < end; ++i)
      buffer(static_cast<int>(std::min<std::int64_t>(cut[i % cut.size()], end - player.time())),
             participants);
  }
};

/// An executor whose workers never come.
struct Deserted final : bdsm::rt::Executor {
  int calls = 0;  ///< how many jobs it was given
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return 4; }
  [[nodiscard]] Status begin_block(std::uint64_t, int) noexcept BDSM_NONBLOCKING override {
    return Status::ok;
  }
  void end_block() noexcept BDSM_NONBLOCKING override {}
  [[nodiscard]] Status run(const bdsm::rt::Job& /*j*/, int) noexcept BDSM_NONBLOCKING override {
    ++calls;
    return Status::ok;
  }
  void quiesce() noexcept override {}
};

/// Buffers as no host has them.
std::vector<int> any_buffers(unsigned seed) {
  std::mt19937 g(seed);
  std::vector<int> cut(97);
  for (int& n : cut) n = 1 + static_cast<int>(g() % (g() % 3 == 0 ? 700 : 70));
  return cut;
}

// ===========================================================================================================
// Any buffers
// ===========================================================================================================

// Claim: whatever buffers a host asks for, it hears the piano as the microphones do, to the last bit and
// without any delay; the case likewise, and as much later as it is given room to be behind with its work.
// That holds too if the messages come in calls for no samples.
// Method: the forces of the piano without a player, through filters that are fed by hand.
TEST_CASE("full player: any buffers, and the microphones without a delay", "[full_player]") {
  const Score score = a_short_piece();
  const Plain plain(score, kBlocks);
  Microphones by_hand;
  const std::array<std::vector<double>, 2> want = by_hand.heard(plain.ears.all());
  CHECK((largest(want[0]) > 0.0 && largest(want[1]) > 0.0 && largest(plain.knocks[0]) > 0.0));
  const std::vector<std::vector<int>> cuts = {
      {64}, {128}, {1, 30, 33, 64, 65, 31}, {700, 512, 513, 2048}, any_buffers(3)};
  for (std::size_t i = 0; i < cuts.size(); ++i) {
    CAPTURE(i);
    Microphones mics;
    Host<LoopMicrophones> host(mics.ears, score);
    CHECK(host.player.delay() == 0);
    host.play_to(kSamples, cuts[i]);
    CHECK((host.player.time() == kSamples && host.player.heard() == kSamples));
    CHECK((host.sound == want));
    CHECK((host.knocks == plain.knocks));
    CHECK(host.player.lost() == 0);
  }
  // A host may call for no samples, to bring messages alone.
  Microphones others;
  Host<LoopMicrophones> empty_calls(others.ears, score);
  empty_calls.ahead = true;
  empty_calls.play_to(kSamples, any_buffers(5));
  CHECK((empty_calls.sound == want && empty_calls.knocks == plain.knocks));

  Microphones mics;
  FullPlayerPlan with_room{.piano = small().plan()};
  with_room.piano.case_spare = 48;
  Host<LoopMicrophones> host(mics.ears, score, with_room);
  host.play_to(kSamples, any_buffers(4));
  CHECK((host.player.delay() == 0 && host.sound == want));
  for (std::size_t j = 0; j < 2; ++j) {
    CHECK(host.player.knocks().delay(static_cast<int>(j)) == 2 * kB + 48);
    CHECK(largest(std::span(host.knocks[j]).first(48)) == 0.0);
    CHECK(std::equal(host.knocks[j].begin() + 48, host.knocks[j].end(), plain.knocks[j].begin()));
  }
}

// Claim: ears that hear every force at once make the sound 31 samples late, and no more; each spare block
// adds 32. A call waits for those blocks only whose sound it hands over: with the filters two are left
// for the threads, with plain ears nothing but the spare blocks. Alone a thread leaves nothing. Method:
// the recorder's forces against those of the piano without a player; which blocks have not begun after
// each call, for a player that hopes in vain for a second thread.
TEST_CASE("full player: how late, and how long a call waits", "[full_player]") {
  const Score score = a_short_piece();
  constexpr int kSome = 300;  // blocks
  const Plain plain(score, kSome);
  for (const int spare : {0, 1, 3}) {
    CAPTURE(spare);
    Recorder ears(kSome);
    Host<Recorder> host(ears, score, {.piano = small().plan(), .spare_blocks = spare});
    const int late = 31 + spare * kB;
    CHECK(host.player.delay() == late);
    host.play_to(kSome * kB, any_buffers(4));
    std::array<std::vector<double>, 2> want, knocks;
    for (int j = 0; j < 2; ++j) {
      want[at(j)].assign(at(kSome * kB), 0.0);
      plain.ears.sound(j, 0, kSome * kB - late, want[at(j)].data() + late);
    }
    CHECK((host.sound == want));
    CHECK(largest(want[0]) > 0.0);
  }

  // The most samples of blocks that might have begun and have not.
  const auto left = [&]<class Ears>(Ears& ears, int spare, int n, int participants) {
    Host<Ears> host(ears, score, {.piano = small().plan(), .max_participants = 2, .spare_blocks = spare});
    std::int64_t most = 0;
    for (int i = 0; i < 40; ++i) {
      host.buffer(n, participants);
      most = std::max(most, host.player.time() / kB * kB - host.player.piano().time());
    }
    host.player.finish();
    CHECK(host.player.piano().time() == host.player.time() / kB * kB);
    return static_cast<int>(most);
  };
  Recorder plainest(200);
  CHECK(left(plainest, 0, 128, 2) == 0);
  CHECK(left(plainest, 1, 128, 2) == kB);
  CHECK(left(plainest, 3, 64, 2) == 3 * kB);
  // The filters' sound is there in the middle of a block's work, before the strings of that block have
  // finished. So the caller goes before anybody has begun one of the two that are left.
  Microphones mics;
  for (const int n : {64, 100, 128}) CHECK(left(mics.ears, 0, n, 2) == 2 * kB);
  CHECK(left(mics.ears, 0, 128, 1) == 0);
}

// Claim: a call that has its sound ready stays for the workers whom it has called. If none of them comes it
// does the first of its new blocks itself, so that no call ever has the new blocks of two to do. Method: an
// executor whose workers never come. The case's sound is made in the middle of a block's work, and says how
// far that is.
TEST_CASE("full player: small buffers, and nobody comes", "[full_player]") {
  for (const int n : {32, 64, 100}) {
    CAPTURE(n);
    Microphones mics;
    Deserted nobody;
    Host<LoopMicrophones> host(mics.ears, a_short_piece(), {.piano = small().plan(), .max_participants = 4});
    REQUIRE(host.player.bind<bdsm::rt::SpinWait>(nobody) == Status::ok);
    std::int64_t missing = 0;  // the most samples of a call's first new block that were not made in it
    for (int i = 0; i < 100; ++i) {
      const std::int64_t before = host.player.time() / kB;
      host.buffer(n, 4);
      const std::int64_t first = std::min(before + 1, host.player.time() / kB);  // this one, or the last
      missing = std::max(missing, first * kB - host.player.knocks().time());
    }
    CHECK(nobody.calls > 0);
    CHECK(missing == 0);
    host.player.unbind();
  }
}

// ===========================================================================================================
// Changes
// ===========================================================================================================

/// Whose changes they are: number 0 is the speed of the hardest blow, any other is only written down.
struct Turner {
  FullPlayer<Board, Recorder>* player = nullptr;
  struct Turn {
    std::int64_t when = 0;
    int what = 0;
    double value = 0.0;
    bool operator==(const Turn&) const = default;
  };
  std::array<Turn, 8> written{};
  std::size_t count = 0;  ///< how many of them there are
  static void changed(void* me, int what, double value) noexcept BDSM_NONBLOCKING {
    auto& t = *static_cast<Turner*>(me);
    FullPiano<Board, Recorder>& piano = t.player->piano();
    if (t.count < t.written.size()) t.written[t.count++] = {piano.time(), what, value};
    if (what != 0) return;
    bdsm::ControlParams p = piano.control().params();
    p.touch.v_max_mps = value;
    (void)piano.control().set_params(p);
  }
  /// So far.
  [[nodiscard]] std::vector<Turn> turns() const {
    return {written.begin(), written.begin() + static_cast<std::ptrdiff_t>(count)};
  }
};

// Claim: a change acts at its own sample: on the notes behind it, and not on those that were sent ahead
// of it at the same sample; and it makes no difference in which buffers it all comes. An event that is
// sent late acts no earlier than the ones before it. Method: three notes and two changes of touch in one
// block; the hammers' energies against pianos with the one touch or the other from the start.
TEST_CASE("full player: changes between two notes", "[full_player]") {
  constexpr double kSoft = 3.0, kHard = 6.0;  // [m/s]
  struct Event {
    Message message;  // or a change, if its value is not 0
    double value = 0.0;
  };
  const std::vector<Event> events = {{on(100, 45, 100)},     {on(110, 0, 0), kSoft}, {on(120, 60, 100)},
                                     {on(120, 0, 0), kHard}, {on(120, 76, 100)},     {on(125, 93, 100)}};
  std::vector<std::vector<double>> forces;
  std::vector<double> thrown;
  for (const std::vector<int>& cut : {std::vector<int>{128}, {1}, {105, 7, 8, 200}, {640}}) {
    Recorder ears(20);
    Turner turner;
    Host<Recorder> host(ears, Score({}),
                        {.piano = small().plan(), .owner = &turner, .changed = &Turner::changed});
    turner.player = &host.player;
    for (std::size_t i = 0; host.player.time() < 640; ++i) {
      const int n = static_cast<int>(std::min<std::int64_t>(cut[i % cut.size()], 640 - host.player.time()));
      for (const Event& e : events) {
        const std::int64_t offset = e.message.time - host.player.time();
        if (offset < 0 || offset >= n) continue;
        const Score one({{offset, e.message.bytes}});
        CHECK((e.value != 0.0 ? host.player.change(0, e.value, static_cast<int>(offset))
                              : host.player.send(one.in(0, n)[0])));
      }
      host.buffer(n);
    }
    CHECK((turner.turns() == std::vector<Turner::Turn>{{110, 0, kSoft}, {120, 0, kHard}}));
    forces.emplace_back(ears.all().begin(), ears.all().end());
    thrown.push_back(host.player.piano().books().thrown);
  }
  for (std::size_t i = 1; i < forces.size(); ++i) CHECK((forces[i] == forces[0] && thrown[i] == thrown[0]));

  const auto alone = [](double speed, const Score& score) {
    Recorder ears(20);
    Tabled on(small());
    FullPiano<Board, Recorder> piano;
    REQUIRE(piano.init(small().plan(), on.board, ears) == Status::ok);
    bdsm::ControlParams p = piano.control().params();
    p.touch.v_max_mps = speed;
    REQUIRE(piano.control().set_params(p));
    for (int k = 0; k < 20; ++k) {
      const std::vector<TimedMidi> now = score.in(k * kB, kB);
      piano.play(now.data(), static_cast<int>(now.size()));
    }
    return piano.books().thrown;
  };
  const double want = alone(kHard, Score({on(100, 45, 100), on(120, 76, 100), on(125, 93, 100)})) +
                      alone(kSoft, Score({on(120, 60, 100)}));
  CHECK(std::fabs(thrown[0] - want) < 1e-12 * want);
  CHECK(std::fabs(thrown[0] - alone(kHard, Score({on(1, 45, 100), on(1, 60, 100), on(1, 76, 100),
                                                  on(1, 93, 100)}))) > 0.01 * want);

  // Late ones, and what is no change.
  Recorder ears(20);
  Turner turner;
  Host<Recorder> host(ears, Score({}),
                      {.piano = small().plan(), .owner = &turner, .changed = &Turner::changed});
  turner.player = &host.player;
  CHECK(host.player.change(3, 0.5, 40));
  CHECK(host.player.change(4, 1.5, 7));
  CHECK(host.player.change(5, 2.5, -9));
  CHECK(host.player.change(6, 3.5, 90));
  CHECK_FALSE(host.player.change(-1, 1.0, 0));
  host.buffer(64);
  host.buffer(64);
  CHECK(host.player.change(7, 4.5, -5));  // none was sent for so late a sample, but these are over
  host.buffer(42);
  CHECK(host.player.change(8, 5.5, -5));  // in the middle of a block
  host.buffer(32);
  CHECK((turner.turns() ==
         std::vector<Turner::Turn>{
             {40, 3, 0.5}, {40, 4, 1.5}, {40, 5, 2.5}, {90, 6, 3.5}, {128, 7, 4.5}, {170, 8, 5.5}}));
}

// ===========================================================================================================
// All sound off
// ===========================================================================================================

constexpr int kOff = 5500;    ///< everything is silenced at this sample,
constexpr int kAgain = 5600;  ///< and here is the next note

/// The piece with a silence in it.
Score with_a_silence() {
  std::vector<Message> notes = a_short_piece().all;
  for (int channel = 0; channel < 16; ++channel) {
    Message m = cc(kOff, 120, 0);
    m.bytes[0] = static_cast<std::uint8_t>(0xB0 + channel);
    notes.push_back(m);
  }
  notes.push_back(on(kAgain, 45, 90));
  return Score(notes);
}

// Claim: "all sound off" is heard within two blocks, of the strings and of the case, and it is heard at
// the same sample whatever the host's buffers are. Method: the same piece in different buffers. In one of
// them the call that brings the message asks for much more than the block it falls into; in another each
// block is asked for by itself.
TEST_CASE("full player: all sound off", "[full_player]") {
  std::vector<std::array<std::vector<double>, 2>> sound, knocks;
  const std::vector<std::vector<int>> cuts = {{64}, {32}, {2048}, any_buffers(5)};
  for (const std::vector<int>& cut : cuts) {
    Microphones mics;
    Host<LoopMicrophones> host(mics.ears, with_a_silence());
    host.play_to(10000, cut);
    sound.push_back(host.sound), knocks.push_back(host.knocks);
  }
  for (std::size_t i = 1; i < cuts.size(); ++i) CHECK((sound[i] == sound[0] && knocks[i] == knocks[0]));
  // What could be heard when the message's block began: up to the end of the tick behind the last one
  // that was full (loop_microphones.hpp).
  constexpr std::size_t kSilent = kOff / kB * kB / 64 * 64 + 64, kNext = kAgain / 64 * 64 + 64;
  static_assert(kSilent - kOff <= 2 * kB && kNext > kSilent);
  for (std::size_t j = 0; j < 2; ++j) {
    const std::span<const double> heard = sound[0][j];
    CHECK(largest(heard.subspan(kSilent - 32, 32)) > 1e-3 * largest(heard));
    CHECK(largest(heard.subspan(kSilent, kNext - kSilent)) == 0.0);
    CHECK(largest(heard.subspan(kNext, 1000)) > 1e-3 * largest(heard));
    // The case is two blocks ahead of its knocks (case_ahead.hpp), and those are gone then, too.
    constexpr std::size_t kCaseSilent = kOff / kB * kB + 64;
    const std::span<const double> knocked = knocks[0][j];
    CHECK(largest(knocked.subspan(kCaseSilent - 32, 32)) > 1e-6 * largest(knocked));
    CHECK(largest(knocked.subspan(kCaseSilent, kAgain - kCaseSilent)) == 0.0);
    CHECK(largest(knocked.subspan(kAgain, 1000)) > 1e-3 * largest(knocked));
  }
}

// ===========================================================================================================
// Threads
// ===========================================================================================================

// Claim: with threads that come and go the host hears the same bits, while the last blocks of each call
// are still under way when it reads. So it does after a reset in the middle of it all, and if its calls
// for messages alone fall among the threads' work. Method: against one thread.
TEST_CASE("full player: on several threads", "[full_player][tsan]") {
  const Score score = with_a_silence();
  const int samples = bdsmtest::pool::kTsan ? 220 * kB : kSamples;
  Microphones for_one, for_many;
  Host<LoopMicrophones> one(for_one.ears, score);
  one.play_to(samples, {128});

  const int participants = std::min(4, bdsmtest::pool::max_spin_p());
  Host<LoopMicrophones> many(for_many.ears, score,
                             {.piano = small().plan(), .max_participants = participants});
  using Wait = bdsmtest::pool::HookedParkWait;
  bdsmtest::pool::TestPool<Wait> pool(
      {.workers = participants - 1, .controls = bdsmtest::pool::all_controls(5)});
  REQUIRE(many.player.bind<Wait>(pool) == Status::ok);
  const std::vector<int> cut = {128, 128, 64, 100, 300, 28};
  std::uint64_t id = 0;
  int asleep = 0;
  const auto play_to = [&](std::int64_t end) {
    for (std::size_t i = 0; many.player.time() < end; ++i) {
      REQUIRE(pool.begin_block(++id, participants) == Status::ok);
      many.buffer(static_cast<int>(std::min<std::int64_t>(cut[i % cut.size()], end - many.player.time())),
                  participants);
      pool.end_block();
      asleep += many.player.quiet();  // it may be asked at any time
    }
  };
  play_to(samples);
  CHECK(asleep == 0);
  CHECK((many.sound == one.sound));
  CHECK((many.knocks == one.knocks));

  many.player.reset();
  CHECK((many.player.time() == 0 && many.player.heard() == 0));
  for (std::vector<double>* x : {&many.sound[0], &many.sound[1], &many.knocks[0], &many.knocks[1]})
    x->clear();
  constexpr int kMore = 100 * kB;
  many.ahead = true;  // and the messages in calls for no samples, from here on
  play_to(kMore);
  for (std::size_t j = 0; j < 2; ++j) {
    CHECK(apart(many.sound[j], std::span(one.sound[j]).first(kMore)) == 0.0);
    CHECK(apart(many.knocks[j], std::span(one.knocks[j]).first(kMore)) == 0.0);
  }
  many.player.unbind();
  CHECK(many.player.piano().time() == kMore);
}

// ===========================================================================================================
// Asleep
// ===========================================================================================================

// Claim: a player that has nothing to do says so, before the first note and when the last one has died
// away, and its ears rest too after a while; the next note is heard as on a new piano, to rounding.
// Method: two notes that are let go, a long silence, one more; against a player that is given that one
// only.
TEST_CASE("full player: asleep", "[full_player]") {
  FullPlayerPlan plan{.piano = small().plan()};
  plan.piano.silent_j = 1e-7;
  constexpr int kLast = 90048;  // the beginning of a tick
  Microphones mics, others;
  Host<LoopMicrophones> host(
      mics.ears,
      Score({on(10, 45, 90), on(500, 60, 40), off(9000, 45), off(9000, 60), on(kLast + 19, 76, 90)}), plan);
  CHECK(host.player.quiet());
  host.buffer(128);
  CHECK_FALSE(host.player.quiet());
  std::int64_t slept = 0, rested = 0;
  while (host.player.time() < kLast) {
    host.buffer(static_cast<int>(std::min<std::int64_t>(128, kLast - host.player.time())));
    if (slept == 0 && host.player.quiet()) slept = host.player.time();
    if (rested == 0 && mics.ears.rests()) rested = host.player.time();
    if (slept > 0 && !host.player.quiet()) FAIL("awake at " << host.player.time());
  }
  std::printf("[player] asleep at %.2f s, the microphones at %.2f s\n", static_cast<double>(slept) / 44100.0,
              static_cast<double>(rested) / 44100.0);
  CHECK((slept > 9000 && rested > slept));
  // An event that waits ends the quiet.
  CHECK(host.player.quiet());
  CHECK(host.player.send({}));
  CHECK_FALSE(host.player.quiet());
  host.play_to(kLast + 4000, {128});

  Host<LoopMicrophones> fresh(others.ears, Score({on(19, 76, 90)}), plan);
  fresh.play_to(4000, {128});
  for (std::size_t j = 0; j < 2; ++j) {
    const double loud = largest(fresh.sound[j]);
    CHECK(loud > 0.0);
    CHECK(apart(std::span(host.sound[j]).subspan(kLast), fresh.sound[j]) < 1e-13 * loud);
  }

  // A reset in the middle of a note: nothing sounds any more, and nothing waits.
  CHECK(host.player.send({}));
  CHECK_FALSE((host.player.quiet() || mics.ears.rests()));
  host.player.reset();
  CHECK((host.player.quiet() && mics.ears.rests()));
}

// Claim: a player that is to stay awake does so from the coming buffer on, and one that sleeps wakes in it.
// To say the same again is no event: a player that sleeps stays quiet. The word holds over a reset, also one
// that comes before the word has reached the piano; it can be said again when there was no room for it; and
// when it is taken back the piano falls asleep. Method: no notes; buffers of 128.
TEST_CASE("full player: kept awake", "[full_player]") {
  constexpr double kForEver = std::numeric_limits<double>::infinity();
  FullPlayerPlan plan{.piano = small().plan()};
  plan.piano.silent_j = 1e-7;
  Microphones mics;
  Host<LoopMicrophones> host(mics.ears, Score({}), plan);
  auto& player = host.player;
  const auto quiet_after = [&](int buffers) {
    for (int k = 0; k < buffers; ++k) host.buffer(128);
    return player.quiet();
  };
  CHECK((player.linger_for(0.0) && player.linger_for(-2.0) && player.quiet()));  // nothing new
  CHECK(quiet_after(3));
  CHECK(player.linger_for(kForEver));
  CHECK_FALSE(player.quiet());
  CHECK_FALSE(quiet_after(100));
  CHECK((player.linger_for(kForEver) && !player.piano().asleep()));
  // Taken back, but there is no room; then there is.
  while (player.send(Score({cc(3, 1, 64)}).in(0, 32)[0])) {
  }
  CHECK_FALSE(player.linger_for(0.0));
  CHECK_FALSE(quiet_after(100));
  CHECK(player.linger_for(0.0));
  CHECK(quiet_after(100));
  // The word and a reset, whichever comes first.
  CHECK(player.linger_for(kForEver));
  player.reset();
  CHECK_FALSE((player.quiet() || player.piano().asleep()));
  CHECK_FALSE(quiet_after(100));
  player.reset();
  CHECK_FALSE(quiet_after(100));
  CHECK(player.linger_for(0.0));
  player.reset();
  CHECK((player.quiet() && player.piano().asleep()));
  for (const std::vector<double>& x : host.sound) CHECK(largest(x) == 0.0);
}

// ===========================================================================================================
// What cannot be
// ===========================================================================================================

/// A recorder that is said to be so many samples ahead of its forces, or behind them if there is a minus.
struct Shifted : Recorder {
  explicit Shifted(int samples) : Recorder(0), ahead(samples) {}
  [[nodiscard]] std::int64_t heard_after(std::int64_t blocks) const noexcept BDSM_NONBLOCKING {
    return std::max<std::int64_t>(blocks * kB + ahead, 0);
  }
  int ahead;
};

// Claim: a plan that is none, and ears that are too far from their forces, are refused, and leave a
// player that does nothing; an event that finds no place is counted, and there is place again when the
// others have been played; and playing allocates nothing.
TEST_CASE("full player: refusals, a full ring, and nothing allocates", "[full_player][rt]") {
  const FullPlayerPlan good{.piano = small().plan()};
  Tabled on(small());
  Recorder ears(0);
  FullPlayer<Board, Recorder> player;

  // 1. Before init(), and after one that failed.
  const auto does_nothing = [&] {
    CHECK_FALSE(player.ready());
    CHECK_FALSE(player.send({}));
    CHECK_FALSE((player.change(1, 1.0, 0) || player.linger_for(1.0) || player.linger_for(0.0)));
    player.play(100, 1), player.finish(), player.reset();
    CHECK((player.time() == 0 && player.lost() == 0));
    CHECK_FALSE(player.quiet());
  };
  does_nothing();
  const auto refused = [&](auto&& change) {
    REQUIRE(player.init(good, on.board, ears) == Status::ok);
    CHECK(player.ready());
    FullPlayerPlan bad = good;
    change(bad);
    CHECK(player.init(bad, on.board, ears) == Status::invalid_argument);
    does_nothing();
  };
  refused([](FullPlayerPlan& p) { p.max_participants = 0; });
  refused([](FullPlayerPlan& p) { p.max_participants = bdsm::rt::ListJob::kMaxParticipants + 1; });
  refused([](FullPlayerPlan& p) { p.spare_blocks = -1; });
  refused([](FullPlayerPlan& p) { p.spare_blocks = FullPlayer<Board, Recorder>::kMostSpare + 1; });
  refused([](FullPlayerPlan& p) { p.piano.piano = nullptr; });
  FullPlayer<Board, Shifted> shifted;
  constexpr int kMost = FullPlayer<Board, Shifted>::kMostAhead;
  Shifted far(kMost), too_far(kMost + 1), late(31 - kMost), too_late(30 - kMost);
  CHECK(shifted.init(good, on.board, far) == Status::ok);
  CHECK((shifted.delay() == 0 && shifted.knocks().least() == kMost));
  CHECK(shifted.init(good, on.board, too_far) == Status::invalid_argument);
  CHECK(shifted.init(good, on.board, late) == Status::ok);
  CHECK(shifted.delay() == kMost);
  CHECK(shifted.init(good, on.board, too_late) == Status::invalid_argument);
  CHECK_FALSE(shifted.ready());

  // 2. More events than there are places.
  REQUIRE(player.init(good, on.board, ears) == Status::ok);
  const TimedMidi harmless = Score({cc(3, 1, 64)}).in(0, 32)[0];
  int sent = 0;
  while (sent <= player.kMostWaiting && player.send(harmless)) ++sent;
  CHECK((sent == player.kMostWaiting && player.lost() == 1));
  CHECK_FALSE(player.change(2, 0.0, 500));
  CHECK(player.lost() == 2);
  player.play(20, 1);  // no block yet
  CHECK_FALSE(player.send(harmless));
  player.play(12, 1);
  CHECK(player.send(harmless));
  CHECK(player.lost() == 3);

  // 3. Nothing allocates.
  Microphones mics;
  Host<LoopMicrophones> host(mics.ears, Score({}));
  std::vector<std::vector<TimedMidi>> messages;
  const Score score = with_a_silence();
  for (int k = 0; k < 100; ++k) messages.push_back(score.in(k * 100, 100));
  std::array<double, 100> out{};
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int k = 0; k < 100; ++k) {
    for (const TimedMidi& m : messages[at(k)]) (void)host.player.send(m);
    (void)host.player.change(1, 1.0, 99);
    (void)host.player.linger_for(static_cast<double>(k));
    host.player.play(100, 1);
    mics.ears.sound(0, host.player.heard() - 100, 100, out.data());
    host.player.knocks().sound(0, host.player.heard() - 100, 100, out.data());
  }
  host.player.reset();
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
}

}  // namespace
