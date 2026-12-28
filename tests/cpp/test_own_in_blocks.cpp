// -- Tests / own partials in the piano: when a string goes over to them, and what that changes --------------
// OBJECT:    the strings of a piano in blocks that go by the partials which they have with their resting
//            dampers (ClusterBlocks, "Dampers"; PianoSpec::own_partials): when they go over and when they
//            come back, and that nothing else notices.
// INVARIANT: what own_partials.hpp and cluster_blocks.hpp state of them.
// ENFORCED:  test: this file, on a piano of seven keys; the cases tagged [.gate] put all 88 keys through it
//            at every rate, each scene a section of its own: test_own_in_blocks "The whole piano by its own
//            partials passes the gate" -c "held at 48000 Hz".
// SEE:       ADR-0017 3.4 and 9 (LV7); test_own_partials.cpp (single strings, at every strength);
//            test_cluster_blocks.cpp, whose cases all run with own partials too: the same bits for every
//            buffer, the energy of audited samples, a stop anywhere, sleep, reset, blows.
//
// A string changes over some blocks after its damper has come to rest. The gate of the other file begins with
// the engine's state, and its shortest stretch, a millisecond, is over before most strings have changed. So
// here all of them go over in the very first block. On the live board none does for a second after a pedal;
// these pianos stand on the simplified one, which has no such wait, and the case about it asks for one
// (CalmNeeded).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/junctions/cluster_blocks.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/dd.hpp"
#include "exact/exact_step.hpp"
#include "exact/gate.hpp"
#include "exact/in_blocks.hpp"

namespace bdsmtest::exact {

struct BlockMembers {
  friend constexpr auto reveal(BlockMembers) noexcept;
};
template struct Reveal<BlockMembers, &PianoBlocks::member_>;
struct DampedTables {
  friend constexpr auto reveal(DampedTables) noexcept;
};
template struct Reveal<DampedTables, &PianoBlocks::damped_>;
struct CalmNeeded {
  friend constexpr auto reveal(CalmNeeded) noexcept;
};
template struct Reveal<CalmNeeded, &PianoBlocks::calm_needed_>;

}  // namespace bdsmtest::exact

namespace {

using namespace bdsmtest::exact;
using bdsm::Status;

/// Full length in every build but the sanitizers' (no NDEBUG), where a sample takes thirty times as long.
#ifdef NDEBUG
constexpr bool kFull = true;
#else
constexpr bool kFull = false;
#endif
constexpr int kBlock = PianoBlocks::kBlock;

/// Seven keys from C2 to C8: hammers at the host's rate and in small steps, wound and plain strings, and C8,
/// which has no damper.
const std::vector<int> kKeys{36, 48, 60, 67, 76, 88, 108};

/// The default piano with these keys only, or with all of them for an empty list; in blocks, or, for the
/// engine that the gate judges by, sample by sample.
bdsm::PianoSpec piano_of(const std::vector<int>& notes, double fs = 48000.0, bool blocks = true) {
  bdsm::PianoSpec spec = bdsm::default_piano_spec(fs);
  if (!notes.empty())
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      spec.keys[k].present =
          std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  spec.blocks = blocks;
  return spec;
}
/// All of them.
std::vector<int> all_keys() {
  std::vector<int> notes;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) notes.push_back(bdsm::PianoSpec::kLowestNote + k);
  return notes;
}

/// The pedal is pressed and let up again while a chord is held: every string under a damper changes to the
/// free partials and, when its damper is back, to its own again. From run to run the pedal comes at another
/// sample and from another height, so that the strings know of it early, late, or only when their dampers
/// move.
Scene pedal_taps(const std::vector<int>& keys, double fs) {
  Scene s("the pedal pressed and let up", fs);
  s.length = Scene::ticks(40.0, fs);
  s.play = [keys, fs, lead = s.lead](int i) {
    constexpr std::array<int, 4> kFrom{0, 24, 40, 47};  // of 127; from 48 on a damper lifts
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    append(e, chord(keys, i, Scene::samples(2.0, fs) - lead));
    e.push_back(pedal(1 - lead, kFrom[static_cast<std::size_t>(i % 4)]));
    e.push_back(pedal((i * 5 + 3) % 32, 127));
    e.push_back(pedal(Scene::samples(9.0, fs) + i % 32, 0));
    return e;
  };
  return s;
}

/// Half a second in which the pedal goes down and up every 45 ms, on strings that ring on from run to run:
/// what a change of coordinates leaves would add up here, some eleven times to and fro for every string.
Scene pedal_again(const std::vector<int>& keys, double fs) {
  Scene s("the pedal again and again", fs);
  s.length = Scene::ticks(500.0, fs);
  s.play = [keys, fs, lead = s.lead](int i) {
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    append(e, chord(keys, i, Scene::samples(2.0, fs) - lead));
    for (int k = 0; k < 11; ++k) {
      const int down = Scene::samples(45.0 * k, fs) + (i * 5 + 3) % 32;
      e.push_back(pedal(down, 127));
      e.push_back(pedal(down + Scene::samples(8.0 + k % 3, fs), 0));
    }
    return e;
  };
  return s;
}

/// The engine's motion carried on in blocks, every string whose damper rests by its own partials from the
/// first block on.
class OwnAtOnce final : public Candidate {
 public:
  explicit OwnAtOnce(const bdsm::PianoSpec& spec) : in_(spec) {}
  void lead(const std::vector<Event>& events, int n) override { in_.lead(events, n); }
  [[nodiscard]] bool begin(const bdsm::Piano<double>& engine, const std::vector<FeltId>& resting) override {
    if (!in_.begin(engine, resting)) return false;
    for (auto& string : in_.blocks().*reveal(BlockMembers{})) string.lain = 1 << 20;
    return true;
  }
  [[nodiscard]] Motion go(const Inputs& inputs, int n) override {
    Motion m = in_.go(inputs, n);
    most_ = std::max(most_, in_.blocks().own_strings());
    return m;
  }
  [[nodiscard]] CoupledStep<dd>::State end(const CoupledStep<dd>& truth) override { return in_.end(truth); }
  [[nodiscard]] std::uint64_t misses() const override { return in_.misses(); }
  /// The most strings that went by their own partials after a stretch.
  [[nodiscard]] int most() const { return most_; }

 private:
  InBlocks in_;
  int most_ = 0;
};

/// A piano in blocks with its memory.
struct Played {
  explicit Played(const bdsm::PianoSpec& spec) : arena(bdsm::Piano<double>::required_bytes(spec)) {
    REQUIRE(piano->init(arena, spec) == Status::ok);
    REQUIRE(piano->blocks_ready());
  }
  /// The next n samples, `events` at theirs, counted from the first; the board's sound at the first
  /// microphone. With Audit the largest error of a sample's energy balance goes into `error`.
  template <bool Audit = false>
  std::vector<double> play(const std::vector<Event>& events, int n) {
    std::vector<bdsm::TimedMidi> midi;
    for (const Event& e : events) {
      bdsm::TimedMidi m;
      m.offset = e.at, m.size = 3;
      std::copy(e.bytes.begin(), e.bytes.end(), std::begin(m.bytes));
      midi.push_back(m);
    }
    std::vector<double> sound(static_cast<std::size_t>(n));
    std::vector<float> l(sound.size()), r(sound.size());
    std::vector<double> errors(Audit ? sound.size() : 0U);
    bdsm::PianoTelemetry t;
    t.board[0] = sound.data();
    if (Audit) t.balance_error = errors.data();
    piano->template process<Audit>(midi.data(), static_cast<int>(midi.size()), l.data(), r.data(), n, &t);
    for (const double e : errors) error = std::max(error, e);
    return sound;
  }
  [[nodiscard]] PianoBlocks& blocks() const { return (*piano).*reveal(PianoBlocksMember{}); }

  bdsm::HeapArena arena;
  std::unique_ptr<bdsm::Piano<double>> piano = std::make_unique<bdsm::Piano<double>>();
  double error = 0.0;  ///< the largest of a sample's balance since the piano was built
};

/// The keys of `notes` that have a damper, and how many strings these have, each direction counted.
int damped_strings(const bdsm::PianoSpec& spec) {
  int n = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    if (spec.keys[k].present && spec.keys[k].key.damper.has_damper) n += 2 * spec.keys[k].key.unison;
  return n;
}

}  // namespace

// ===========================================================================================================
// LV7: the gate
// ===========================================================================================================

/// From the engine's state, all damped strings at once by their own partials: nowhere farther from the exact
/// step than the engine, over 1 ms, 20 ms and the whole run: strings that rest under their dampers, that the
/// bridge moves, and that change to and fro for a pedal (there twelve runs, a trial). In short builds, where
/// the engine takes minutes to begin a run, only the last.
TEST_CASE("Strings by their own partials pass the gate", "[blocks][damper][gate]") {
  const bdsm::PianoSpec spec = piano_of(kKeys, 48000.0, false);
  std::vector<Scene> scenes{pedal_taps(kKeys, 48000.0)};
  if (kFull) scenes.push_back(held(kKeys, 48000.0)), scenes.push_back(resting(kKeys, 48000.0));
  for (Scene& scene : scenes) {
    Rule rule;
    if (scene.length > Scene::ticks(20.0, 48000.0)) rule.starts = 12, rule.most = 40;
    if (!kFull) rule.starts = 2, scene.length = 96;
    OwnAtOnce own(spec);
    const Verdict v = run_gate(scene, spec, own, rule);
    INFO(v.text());
    CHECK(v.result == Result::passed);
    CHECK(own.most() > 0);
  }
}

/// The whole piano at every rate, with the numbers printed. Hidden: a scene takes some minutes.
TEST_CASE("The whole piano by its own partials passes the gate", "[.gate]") {
  for (const double fs : {44100.0, 48000.0, 96000.0})
    for (const Scene& scene :
         {held(all_keys(), fs), resting(all_keys(), fs), pedal_taps(all_keys(), fs), struck(all_keys(), fs),
          let_go(all_keys(), fs), struck_within(all_keys(), fs), three_blows(all_keys(), fs)})
      DYNAMIC_SECTION(scene.name << " at " << static_cast<int>(fs) << " Hz") {
        const bdsm::PianoSpec spec = piano_of({}, fs, false);
        OwnAtOnce own(spec);
        const Verdict v = run_gate(scene, spec, own);
        std::printf("%sat most %d strings by their own partials\n\n", v.text().c_str(), own.most());
        CHECK(v.result == Result::passed);
        CHECK(own.most() > 0);
      }
}

// ===========================================================================================================
// When a string changes over
// ===========================================================================================================

/// A string goes over to its own partials when its damper has lain on it for some blocks, and not all of them
/// in the same one; a key that is struck has its strings back at once, and they stay with the free partials
/// as long as the damper is up. At rest there is nothing to take along, and all of them are there from the
/// first block. Where the piano is told to wait after a pedal, as it does by itself on the live board, none
/// goes over before that time is up, and then again a few in each block.
TEST_CASE("Damped strings go over to their own partials one after the other", "[blocks][damper][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  Played p(spec);
  const int all = damped_strings(spec), key = 2 * spec.keys[60 - bdsm::PianoSpec::kLowestNote].key.unison;
  REQUIRE(p.blocks().own_strings_built() == all);
  (void)p.play({}, kBlock);
  CHECK(p.blocks().own_strings() == all);
  // A note: its strings leave, the others stay.
  (void)p.play({note_on(5, 60, 90)}, 4800);
  CHECK(p.blocks().own_strings() == all - key);
  // The pedal down for a while, and up. Its dampers come down together; from then on a few strings a block.
  (void)p.play({note_off(0, 60), pedal(0, 127)}, 9600);
  CHECK(p.blocks().own_strings() == 0);
  const auto one_after_the_other = [&] {
    int before = 0, most = 0, blocks = 0;
    for (; blocks < 200 && before < all; ++blocks) {
      (void)p.play({}, kBlock);
      const int now = p.blocks().own_strings();
      CHECK(now >= before);
      most = std::max(most, now - before), before = now;
    }
    CHECK(before == all);
    CHECK(blocks < 200);
    CHECK(most <= all / 64 + 1);
  };
  (void)p.play({pedal(0, 0)}, 32);
  one_after_the_other();
  // The same with a wait of 500 blocks after the pedal.
  p.blocks().*reveal(CalmNeeded{}) = 500;
  (void)p.play({pedal(0, 127)}, 9600);
  (void)p.play({pedal(0, 0)}, 500 * kBlock);
  CHECK(p.blocks().own_strings() == 0);
  one_after_the_other();
}

/// A pedal that is pressed takes no string by surprise: when the first damper moves, all have gone back to
/// the free partials, a few in each block. One that is only touched, and does not lift a damper, changes
/// nothing. (From where the foot has it then the way to the dampers is shorter, and what is not back in time
/// comes back at once.)
TEST_CASE("A pedal on its way has the strings back before it reaches the dampers",
          "[blocks][damper][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  Played p(spec);
  const int all = damped_strings(spec);
  (void)p.play({note_on(5, 60, 90), note_off(1200, 60)}, 9600);
  REQUIRE(p.blocks().own_strings() == all);
  (void)p.play({pedal(3, 30), pedal(2400, 0)}, 9600);
  CHECK(p.blocks().own_strings() == all);
  const auto pressed = [&] {  // the least that a damper is on its string, by the last tick
    double least = 1.0;
    for (int d = 0; d < p.piano->dampers().dampers(); ++d)
      least = std::min(least, p.piano->dampers().engagement(d));
    return least;
  };
  REQUIRE(pressed() == 1.0);
  int before = all, most = 0;
  for (int block = 0; block < 100 && pressed() == 1.0; ++block) {
    (void)p.play(block == 0 ? std::vector<Event>{pedal(3, 127)} : std::vector<Event>{}, kBlock);
    const int now = p.blocks().own_strings();
    most = std::max(most, before - now), before = now;
    if (pressed() < 1.0) CHECK(now == 0);
  }
  CHECK(pressed() < 1.0);
  CHECK(before == 0);
  CHECK(most <= all / 10 + 2);
}

/// Whoever asks meanwhile changes no bit, and the books of the blocks in which strings change over close like
/// all others. Method: a chord, and the pedal down and up nine times, on two pianos: one played in long
/// stretches, one in short ones of any length and asked for its energy and a string's after each; and a third
/// one audited.
TEST_CASE("Asking and auditing change no bit while strings change over", "[blocks][damper][piano]") {
  constexpr int n = kFull ? 19200 : 2400;
  std::vector<Event> music{note_on(37, 48, 100), note_on(1003, 67, 80), note_off(4000, 48)};
  for (int k = 0; k < 9; ++k) append(music, {pedal(1500 + 2011 * k, 127), pedal(2100 + 2011 * k, 0)});
  const auto part = [&music](int from, int count) {
    std::vector<Event> some;
    for (Event e : music)
      if (e.at >= from && e.at < from + count) e.at -= from, some.push_back(e);
    return some;
  };
  const bdsm::PianoSpec spec = piano_of(kKeys);
  Played plain(spec), asked(spec), audited(spec);
  std::vector<double> a, b, c;
  int changes = 0, before = 0;
  for (int at = 0; at < n; at += kBlock) {
    const std::vector<double> x = plain.play(part(at, kBlock), kBlock);
    a.insert(a.end(), x.begin(), x.end());
    const int now = plain.blocks().own_strings();
    changes += now != before ? 1 : 0, before = now;
  }
  for (int at = 0, turn = 0; at < n; ++turn) {
    const int count = std::min(1 + turn * 37 % 61, n - at);
    const std::vector<double> x = asked.play(part(at, count), count);
    b.insert(b.end(), x.begin(), x.end());
    CHECK(asked.piano->energy() >= asked.piano->string_energy(asked.piano->key_of(76), 0, turn % 2));
    // Between two blocks the bound is above the energy, inside one it is the energy.
    const double energy = asked.blocks().energy(), bound = asked.blocks().energy_at_most();
    CHECK((asked.blocks().position() == 0 ? energy <= bound * (1.0 + 1e-12) : energy == bound));
    at += count;
  }
  for (int at = 0; at < n; at += 480) {
    const std::vector<double> x = audited.play<true>(part(at, 480), 480);
    c.insert(c.end(), x.begin(), x.end());
  }
  CHECK(a == b);
  CHECK(a == c);
  CHECK(changes > (kFull ? 100 : 5));
  CHECK(audited.error > 0.0);
  CHECK(audited.error < 1e-12);
}

/// While it dies away the piano asks every 50 ms whether anything can still be heard. A change of coordinates
/// for every string would take longer than some buffers of samples last, so a bound on the energy has to do.
/// Method: a few notes and then nothing, until the piano sleeps. In the tables that a change of coordinates
/// would write to (the strings' twins under the computed dampers) stands a mark, and nobody wipes it away. A
/// second piano is asked for its energy and for the bound in every block: the bound is above the energy,
/// never by much, and the piano falls asleep in the same block with the same sound. (In short builds it may
/// sleep while it can still be heard.)
TEST_CASE("Whether the piano may sleep is asked without a change of coordinates", "[blocks][damper][piano]") {
  bdsm::PianoSpec spec = piano_of(kKeys);
  if (!kFull) spec.sleep_bound_dbfs = 0.0;
  const int all = damped_strings(spec);
  constexpr double kMark = 1e200;
  constexpr int kMost = 40 * 48000 / kBlock;
  const std::vector<Event> music{note_on(5, 60, 70), note_on(5, 88, 60), note_on(17, 36, 50),
                                 note_off(4000, 60), note_off(4000, 88), note_off(4000, 36)};
  Played p(spec), asked(spec);
  std::vector<double> a = p.play(music, 9600), b = asked.play(music, 9600);
  REQUIRE(p.blocks().own_strings() == all);
  const auto marks = [&p](auto&& at) {
    for (const auto& string : p.blocks().*reveal(BlockMembers{}))
      if (string.resting > 0.0)
        at((p.blocks().*reveal(DampedTables{}))[static_cast<std::size_t>(string.string)]);
  };
  marks([](auto& twin) { twin.set_state(0, kMark, kMark); });
  int blocks = 0, wiped = 0;
  for (; blocks < kMost && !p.piano->asleep(); ++blocks) {
    int gone = 0;
    marks([&gone](const auto& twin) { gone += twin.position(0) == kMark ? 0 : 1; });
    wiped = std::max(wiped, gone);
    const std::vector<double> x = p.play({}, kBlock);
    a.insert(a.end(), x.begin(), x.end());
  }
  CHECK(p.piano->asleep());
  CHECK(wiped == 0);
  double farthest = 0.0;
  for (int k = 0; k < blocks; ++k) {
    const double energy = asked.blocks().energy(), bound = asked.blocks().energy_at_most();
    CHECK(energy <= bound * (1.0 + 1e-12));
    farthest = std::max(farthest, bound / energy);
    const std::vector<double> x = asked.play({}, kBlock);
    b.insert(b.end(), x.begin(), x.end());
    CHECK(asked.piano->asleep() == (k == blocks - 1));
  }
  std::printf("[blocks] asleep after %.1f s; the bound on the energy was up to %.2f times the energy\n",
              static_cast<double>(a.size()) / 48000.0, farthest);
  CHECK(a == b);
  CHECK(farthest < 4.0);
}

/// The sound with own partials and with computed dampers is the same but for rounding; and a piano without
/// blocks, or without own partials, asks for no memory for them. Method: a few notes, the pedal, notes let go
/// under it.
TEST_CASE("Own partials change the last digits only", "[blocks][damper][piano]") {
  std::vector<Event> music{note_on(100, 60, 100),  note_on(1117, 48, 90),  note_off(5000, 60),
                           note_on(9001, 76, 110), pedal(12000, 127),      note_off(13000, 48),
                           note_off(14000, 76),    note_on(16007, 36, 70), pedal(20000, 0),
                           note_on(24011, 60, 60), pedal(26000, 70),       pedal(29000, 0)};
  constexpr int n = kFull ? 38400 : 6400;
  std::erase_if(music, [](const Event& e) { return e.at >= n; });
  bdsm::PianoSpec spec = piano_of(kKeys);
  Played own(spec);
  spec.own_partials = false;
  const std::size_t bytes = bdsm::Piano<double>::required_bytes(spec);
  Played computed(spec);
  spec.own_partials = true;
  CHECK(own.arena.used() - computed.arena.used() == bdsm::Piano<double>::required_bytes(spec) - bytes);
  CHECK(computed.blocks().own_strings_built() == 0);
  const std::vector<double> a = own.play(music, n), b = computed.play(music, n);
  double off = 0.0, most = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i)
    off = std::max(off, std::fabs(a[i] - b[i])), most = std::max(most, std::fabs(b[i]));
  std::printf("[blocks] own partials against computed dampers: the sound differs by %.1e of its largest\n",
              off / most);
  CHECK(most > 0.0);
  CHECK(off > 0.0);
  CHECK(off < 1e-12 * most);
  CHECK(computed.blocks().own_strings() == 0);
}

/// A piano that has no dampers, the top keys of a grand, asks for own partials and gets none, and has the
/// memory that it needs all the same.
TEST_CASE("Keys without dampers have no own partials", "[blocks][damper][piano]") {
  Played p(piano_of({92, 96, 108}));
  CHECK(p.blocks().own_strings_built() == 0);
  const std::vector<double> sound = p.play({note_on(5, 96, 90), pedal(700, 127), pedal(2100, 0)}, 4800);
  CHECK(std::any_of(sound.begin(), sound.end(), [](double x) { return x != 0.0; }));
  CHECK(p.blocks().own_strings() == 0);
}

/// The pedal down and up again and again, on seven keys: a run of half a second is some eleven changes to and
/// fro for every string. Hidden: some minutes.
TEST_CASE("A pedal again and again adds nothing up", "[.gate]") {
  OwnAtOnce own(piano_of(kKeys, 48000.0, false));
  const Verdict v = run_gate(pedal_again(kKeys, 48000.0), piano_of(kKeys, 48000.0, false), own);
  std::printf("%s\n", v.text().c_str());
  CHECK(v.result == Result::passed);
}
