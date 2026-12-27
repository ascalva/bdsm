// -- Tests / ClusterBlocks: strings and bridge in blocks, on pianos (junctions/cluster_blocks.hpp) ----------
// OBJECT:    ClusterBlocks as the piano uses it (PianoSpec::blocks): strings that ring under the pedal, that
//            are held, that rest under their dampers, dampers that move and hammers that strike (ADR-0017's
//            steps 5, 6a and 6b).
// INVARIANT: what cluster_blocks.hpp states.
// ENFORCED:  test: this file, in the default test run, on a piano of seven keys. The cases tagged [.gate] put
//            all 88 keys through it at every rate; each scene takes minutes and is a section of its own:
//            test_cluster_blocks "The whole piano in blocks passes the gate" -c "struck at 48000 Hz".
// SEE:       ADR-0017 9 (LV1 to LV5, which are here for these scenes); exact/gate.hpp (the rule),
//            exact/in_blocks.hpp (the candidate); test_block_strings.cpp, test_block_dampers.cpp,
//            test_block_key.cpp and test_board_blocks.cpp (the parts, each by itself).
//
// The blocks round in another order than the step, so no test here can ask for the step's bits. What takes
// their place is the gate: from one state both forms go on beside the step with 32 digits, and the blocks may
// not be farther from it than the engine is. The energy balance says beside that that no term is missing, and
// a piano that goes in and out of blocks while it is played has to sound like one that never does. What has
// to be the same bits is one piano in blocks and another, whatever buffers it is asked for and whoever reads
// or audits it meanwhile.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/cluster_blocks.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/dd.hpp"
#include "exact/exact_step.hpp"
#include "exact/gate.hpp"
#include "exact/in_blocks.hpp"
#include "test_util.hpp"

namespace {

using namespace bdsmtest::exact;
using bdsm::Status;

/// Full length in every build but the sanitizers' (no NDEBUG), where a sample takes thirty times as long.
#ifdef NDEBUG
constexpr bool kFull = true;
#else
constexpr bool kFull = false;
#endif

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// Seven keys from C2 to C8, as in test_gate.cpp: hammers at the host's rate and in small steps, wound and
/// plain strings, and C8, which has no damper.
const std::vector<int> kKeys{36, 48, 60, 67, 76, 88, 108};

/// The default piano with these keys only, or with all of them for an empty list, sample by sample: what the
/// same piano with_blocks() is compared with.
bdsm::PianoSpec piano_of(const std::vector<int>& notes, double fs = 48000.0) {
  bdsm::PianoSpec spec = sample_by_sample(bdsm::default_piano_spec(fs));
  if (!notes.empty())
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      spec.keys[k].present =
          std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  return spec;
}
std::vector<int> all_keys() {
  std::vector<int> notes;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) notes.push_back(bdsm::PianoSpec::kLowestNote + k);
  return notes;
}
/// The scenes without a hammer in flight: ADR-0017's "ringing, held and resting strings" and "the moving
/// pedal".
std::vector<Scene> calm_scenes(const std::vector<int>& keys, double fs) {
  return {ringing(keys, fs), held(keys, fs), resting(keys, fs), pedal_moves(keys, fs)};
}
/// Those with hammers: thrown just before the run and at any sample of it, with the una corda pedal or
/// without, on strings at rest and on strings that ring; dampers that fall on a string which its felt still
/// touches; three blows in 40 ms.
std::vector<Scene> blows(const std::vector<int>& keys, double fs) {
  return {struck(keys, fs), let_go(keys, fs), struck_within(keys, fs), three_blows(keys, fs)};
}
std::vector<Scene> scenes(const std::vector<int>& keys, double fs) {
  std::vector<Scene> all = calm_scenes(keys, fs);
  for (Scene& s : blows(keys, fs)) all.push_back(std::move(s));
  return all;
}

/// A piano that plays what comes before run i of a scene and stands at that run's start.
void play_lead(Player& player, const Scene& scene, int i) {
  std::vector<Event> before;
  for (Event e : scene.play(i))
    if (e.at < 0) {
      e.at += scene.lead;
      before.push_back(e);
    }
  player.play(before, scene.lead);
}

/// A bank as BoardBlocks reads a board: its modes and weights, and no microphones. High-band elements, if it
/// has any, all move with row 0 and do nothing there.
struct BankSource {
  const bdsm::ModalBank<double>& bank;
  [[nodiscard]] int modes() const { return bank.modes(); }
  [[nodiscard]] int rows() const { return bank.ports(); }
  [[nodiscard]] int mics() const { return 0; }
  [[nodiscard]] int elements() const { return bank.elements(); }
  [[nodiscard]] double fs_hz() const { return bank.fs(); }
  [[nodiscard]] bdsm::ModeCoeffs mode(int n) const {
    bdsm::ModeCoeffs c;
    c.c_q = bank.c_q(n), c.delta = bank.delta(n), c.y0 = bank.y0(n);
    c.c_v = 0.5 * bank.step() * c.c_q + c.delta;
    c.mass = bank.mass(n), c.stiffness = bank.stiffness(n), c.damping = c.delta / c.y0;
    return c;
  }
  [[nodiscard]] double weight(int r, int n) const { return bank.weight(r, n); }
  [[nodiscard]] double mic_acceleration(int, int) const { return 0.0; }
  [[nodiscard]] double mic_velocity(int, int) const { return 0.0; }
  [[nodiscard]] bdsm::RowElement element(int) const { return {0, {.y0 = 1.0}}; }
};
static_assert(bdsm::BoardSource<BankSource>);

/// A cluster that has what a piano has not: strings of weights 0.7 and -0.4 on one row, whose places in the
/// cluster are not next to each other; one of weight 1 on another row; a row on which no string stands, only
/// a hammer's felt that is a hand's breadth away; and a second hammer whose felt could meet a string.
struct SmallCluster {
  static constexpr double kFs = 48000.0;
  bdsmtest::OwnedBank<double> board{6, 3, kFs}, near{1, 1, kFs}, far{1, 1, kFs};
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  bdsmtest::OwnedCluster<double> owned;
  bdsm::BoardBlocks<4> body;
  bdsm::ClusterBlocks<double, bdsm::BoardBlocks<4>, 16> blocks;
  std::unique_ptr<bdsm::HeapArena> memory;

  explicit SmallCluster(bool prepared = true)
      : owned({.banks = 3,
               .strings = 3,
               .ports = 8,
               .junctions = 1,
               .contacts = 2,
               .terms = 6,
               .host_ports = 3},
              kFs) {
    for (int n = 0; n < 6; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(110.0 * (1.0 + 1.37 * n), 6.0 + n, 0.4, kFs, c) == Status::ok);
      board.bank.set_mode(n, c);
      for (int p = 0; p < 3; ++p) board.bank.set_weight(p, n, std::cos(0.7 * n + 1.1 * p));
    }
    board.bank.prepare();
    for (auto* hammer : {&near, &far}) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_rigid_body(0.009, kFs, c) == Status::ok);
      hammer->bank.set_mode(0, c);
      hammer->bank.set_weight(0, 0, 1.0);
      hammer->bank.prepare();
    }
    const std::array<double, 3> f0{196.0, 261.6, 197.1};
    for (const double f : f0) {
      bdsm::StringPhysics p;
      p.length_m = 0.6, p.core_diameter_m = 1.0e-3;
      p.tension_n = bdsm::string_tension_for_f0(p, f);
      strings.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_mode_count(p, kFs), 1, kFs));
      const double strike[1] = {0.12};
      REQUIRE(bdsm::configure_cb_string(strings.back()->str, p, strike) == Status::ok);
    }
    bdsm::Cluster<double>& c = owned.cluster;
    const int ib = c.add_bank(&board.bank), in = c.add_bank(&near.bank), out = c.add_bank(&far.bank);
    REQUIRE(c.add_string(&strings[0]->str, ib, 2, 0.7) == 0);
    REQUIRE(c.add_string(&strings[1]->str, ib, 0, 1.0) == 1);
    REQUIRE(c.add_string(&strings[2]->str, ib, 2, -0.4) == 2);
    const bdsm::ContactLaw felt = bdsm::HammerSpec{}.felt_law();
    const bdsm::Term on_string[2] = {{c.bank_port(in, 0), 1.0}, {c.string_port(1, 0), -1.0}};
    const bdsm::Term on_board[2] = {{c.bank_port(out, 0), 1.0}, {c.bank_port(ib, 1), -1.0}};
    REQUIRE(c.add_contact(on_string, felt) == 0);
    REQUIRE(c.add_contact(on_board, felt) == 1);
    if (!prepared) return;
    REQUIRE(c.prepare() == Status::ok);
    c.set_contact_compression(0, -0.02);
    c.set_contact_compression(1, -0.1);
  }
  /// Its strings and its board in blocks.
  Status in_blocks() {
    const std::size_t bytes = bytes_for_body() + bytes_for_blocks();
    memory = std::make_unique<bdsm::HeapArena>(bytes);
    if (const Status s = body.init(*memory, BankSource{board.bank}); s != Status::ok) return s;
    const Status s = blocks.init(*memory, owned.cluster, body);
    if (s == Status::ok) CHECK(memory->used() == bytes);
    return s;
  }
  [[nodiscard]] static std::size_t bytes_for_body() {
    return bdsm::BoardBlocks<4>::required_bytes(6, 3, 0, 0);
  }
  [[nodiscard]] std::size_t bytes_for_blocks() const {
    std::size_t n = decltype(blocks)::fixed_bytes(3, 2, 3, 3, 0);
    for (const auto& s : strings) n += decltype(blocks)::string_bytes(s->str.bank().modes(), 1, 0);
    return n;
  }
  /// A push on every string for a few samples, and some more samples.
  void pluck() {
    bdsm::Cluster<double>& c = owned.cluster;
    for (int i = 0; i < 320; ++i) {
      for (int s = 0; i < 20 && s < 3; ++s) c.external_string_effort(s, 0, 5.0 - 2.0 * s);
      c.step();
    }
  }
};

/// What a piano gave while it was played: the sound of the board at both microphones in double, as the piano
/// records it, and the channels; of one that was recorded in full also its energy, and what key kWatched did.
struct Played {
  std::vector<double> board[2];
  std::vector<float> out[2];
  std::vector<double> energy, error, key_energy, pickup, compression, force, hammer;
  int in_blocks = 0;  ///< after how many of the samples its strings went in blocks
};
constexpr int kWatched = 60;
/// How it is asked for its samples: in buffers of `buffer` samples, or for a negative number of 1 to that
/// many, always other ones; with one key recorded in full, or only its hammer's force, or not at all.
struct Asked {
  int buffer = bdsm::kControlPeriod;
  int note = kWatched;  ///< the key that is recorded
  bool force = false;
  bool in_full = false;
};
template <bool Audit = false>
Played play(bdsm::Piano<double>& piano, const std::vector<Event>& events, int n, Asked asked = {}) {
  Played p;
  for (int j = 0; j < 2; ++j) p.board[j].resize(at(n)), p.out[j].resize(at(n));
  for (auto* x : {&p.energy, &p.error, &p.key_energy, &p.pickup, &p.compression, &p.force, &p.hammer})
    x->resize(asked.in_full ? at(n) : 0U);
  if (asked.force) p.force.resize(at(n));
  for (int i = 0, turn = 0; i < n; ++turn) {
    const int count = std::min(n - i, asked.buffer > 0 ? asked.buffer : 1 + turn * 37 % -asked.buffer);
    std::vector<bdsm::TimedMidi> midi;
    for (const Event& e : events)
      if (e.at >= i && e.at < i + count) {
        bdsm::TimedMidi m;
        m.offset = e.at - i, m.size = 3;
        std::copy(e.bytes.begin(), e.bytes.end(), std::begin(m.bytes));
        midi.push_back(m);
      }
    bdsm::PianoTelemetry t;
    for (int j = 0; j < 2; ++j) t.board[j] = &p.board[j][at(i)];
    if (asked.in_full) {
      t.energy = &p.energy[at(i)], t.balance_error = &p.error[at(i)];
      t.note = asked.note, t.key_energy = &p.key_energy[at(i)];
      t.pickup = &p.pickup[at(i)], t.compression = &p.compression[at(i)];
      t.force = &p.force[at(i)], t.hammer_velocity = &p.hammer[at(i)];
    }
    if (asked.force) t.note = asked.note, t.force = &p.force[at(i)];
    piano.process<Audit>(midi.data(), static_cast<int>(midi.size()), &p.out[0][at(i)], &p.out[1][at(i)],
                         count, &t);
    p.in_blocks += piano.in_blocks() ? count : 0;
    i += count;
  }
  return p;
}
/// Notes struck, held, let go and struck again; the pedal down, half up and up, slowly and at once; events on
/// no particular sample. And from 3000 on: two keys at one control tick under the una corda pedal, one of
/// them again while its hammer flies and, let go in between, a third time at the edge of a block; the other
/// let go while its felt may still touch the strings.
std::vector<Event> music() {
  std::vector<Event> e{note_on(100, 60, 100), note_on(117, 67, 70), note_off(9000, 60)};
  append(e, {una_corda(3000, true), note_on(3200, 48, 90), note_on(3200, 76, 60), una_corda(3210, false)});
  append(e, {note_off(3230, 76), note_on(3261, 48, 110), note_off(3290, 48), note_on(3344, 48, 50)});
  append(e, {note_on(14005, 60, 40), pedal(20000, 127), note_on(24011, 36, 110), note_off(26000, 36)});
  append(e, {note_off(30000, 67), note_on(36001, 88, 90), note_on(36500, 108, 90)});
  for (int k = 0; k < 12; ++k) e.push_back(pedal(41000 + 411 * k, 127 - 6 * k));
  append(e, {pedal(47000, 0), note_on(52000, 48, 64), note_off(52100, 48)});
  return e;
}
/// The largest difference of two recordings over the largest value of the second one.
template <class X>
double apart(const std::vector<X>& a, const std::vector<X>& b) {
  double off = 0.0, most = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const auto x = static_cast<double>(a[i]), y = static_cast<double>(b[i]);
    off = std::max(off, std::fabs(x - y)), most = std::max(most, std::fabs(y));
  }
  return off / most;
}
/// A piano of `spec` with its memory.
struct OwnedPiano {
  bdsm::HeapArena arena;
  std::unique_ptr<bdsm::Piano<double>> piano = std::make_unique<bdsm::Piano<double>>();
  explicit OwnedPiano(const bdsm::PianoSpec& spec) : arena(bdsm::Piano<double>::required_bytes(spec)) {
    REQUIRE(piano->init(arena, spec) == Status::ok);
  }
  bdsm::Piano<double>* operator->() { return piano.get(); }
};

}  // namespace

// ===========================================================================================================
// LV1: the gate
// ===========================================================================================================

/// From the engine's state, 40 times in each scene: the blocks are nowhere farther from the exact step than
/// the engine. (Measured on 2026-12-25, whole piano, 44.1 to 96 kHz: 0.1 to 0.6 of its distance for the
/// bridge, 0.1 for the microphones, at most 0.4 for the state.)
TEST_CASE("Strings in blocks pass the gate", "[blocks][gate]") {
  Rule rule;
  if (!kFull) rule.starts = 2;
  const bdsm::PianoSpec spec = piano_of(kKeys);
  const bool strikes = GENERATE(false, true);
  for (Scene& scene : strikes ? blows(kKeys, 48000.0) : calm_scenes(kKeys, 48000.0)) {
    if (!kFull) scene.length = 96;
    InBlocks blocks(spec);
    const Verdict v = run_gate(scene, spec, blocks, rule);
    INFO(v.text());
    CHECK(v.result == Result::passed);
  }
}

/// The same with the motion handed back again and again: at every control tick, where it goes straight in
/// again; and after 53 samples, which is anywhere in a block, while the pedal moves, and while hammers are on
/// their way to the strings, on them and on their way back.
TEST_CASE("Strings in blocks pass the gate, in and out all the time", "[blocks][gate]") {
  if (!kFull) SKIP("two more minutes of 32 digits, too long for this build");
  const bdsm::PianoSpec spec = piano_of(kKeys);
  const int stay = GENERATE(bdsm::kControlPeriod, 53, 54);
  const Scene scene = stay == 53   ? pedal_moves(kKeys, 48000.0)
                      : stay == 54 ? struck_within(kKeys, 48000.0)
                                   : held(kKeys, 48000.0);
  InBlocks blocks(spec, stay);
  const Verdict v = run_gate(scene, spec, blocks);
  INFO(v.text());
  CHECK(v.result == Result::passed);
}

/// The whole piano at every rate, with the numbers printed. Hidden: a scene takes some minutes. Each is a
/// section, "held, the other strings damped at 44100 Hz", so that one can be run by itself.
TEST_CASE("The whole piano in blocks passes the gate", "[.gate]") {
  for (const double fs : {44100.0, 48000.0, 96000.0})
    for (const Scene& scene : scenes(all_keys(), fs))
      DYNAMIC_SECTION(scene.name << " at " << static_cast<int>(fs) << " Hz") {
        const bdsm::PianoSpec spec = piano_of({}, fs);
        InBlocks blocks(spec);
        const Verdict v = run_gate(scene, spec, blocks);
        std::printf("%s\n", v.text().c_str());
        CHECK(v.result == Result::passed);
      }
}

/// Ten calm seconds, for an error that always goes the same way and is too small for any shorter run
/// (ADR-0015 7). Two runs, a trial, on the seven keys.
TEST_CASE("Ten calm seconds in blocks pass the gate", "[.gate]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  Scene scene = ringing(kKeys, 48000.0);
  scene.length = 480000;
  Rule rule;
  rule.starts = 2;
  InBlocks blocks(spec);
  const Verdict v = run_gate(scene, spec, blocks, rule);
  std::printf("%s\n", v.text().c_str());
  CHECK(v.result == Result::passed);
}

/// A minute of playing, notes again and again, releases, the pedal, both forms beside the exact step: no
/// error grows. Measured by what sounds in the same second, the blocks are over the last ten seconds no
/// farther from it than over the first ten, and never farther than the engine (ADR-0017 9, LV2). On the
/// seven keys, with every second printed. Hidden: some twenty minutes.
TEST_CASE("A minute of playing in blocks does not drift", "[.gate]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  constexpr int kSecond = 48000, kSeconds = 60, kStretch = 960;
  // Every 187 ms another key, held for 0.1 to 0.7 s; the pedal is down for two seconds in five.
  std::vector<Event> music;
  for (int i = 0; i * 8976 < (kSeconds - 1) * kSecond; ++i) {
    const int key = kKeys[at(i * 3 % 7)], from = 100 + i * 8976 + i % 32;
    music.push_back(note_on(from, key, 30 + i * 41 % 98));
    music.push_back(note_off(from + 4800 + i * 7717 % 28800, key));
  }
  for (int i = 0; i < kSeconds; i += 5) {
    music.push_back(pedal(i * kSecond + 1500, 127));
    music.push_back(pedal((i + 2) * kSecond + 1507, 0));
  }
  Player engine(spec);
  InBlocks blocks(spec);
  REQUIRE(engine.ready());
  const std::vector<FeltId> felts = engine.felts_thrown(music);
  CoupledStep<dd> truth = take_over<dd>(engine.piano(), Order::as_listed, felts);
  REQUIRE(truth.refusal().empty());
  REQUIRE(blocks.begin(engine.piano(), felts));
  // Per second the largest of the bridge's speeds, and the error of either form, rms, over it.
  std::vector<double> error[2];
  for (int second = 0; second < kSeconds; ++second) {
    double peak = 0.0, sum[2] = {}, count = 0.0;
    for (int from = second * kSecond; from < (second + 1) * kSecond; from += kStretch) {
      Inputs inputs;
      for (Event e : music)
        if (e.at >= from && e.at < from + kStretch) e.at -= from, inputs.events.push_back(e);
      const Motion form[2] = {engine.record(inputs, kStretch, felts), blocks.go(inputs, kStretch)};
      const Motion is = follow(truth, inputs, kStretch);
      for (std::size_t i = 0; i < is.bridge.size(); ++i) {
        peak = std::max(peak, std::fabs(value(is.bridge[i])));
        for (std::size_t f = 0; f < 2; ++f) {
          const double off = value(form[f].bridge[i] - is.bridge[i]);
          sum[f] += off * off;
        }
      }
      count += static_cast<double>(is.bridge.size());
    }
    for (std::size_t f = 0; f < 2; ++f) error[f].push_back(std::sqrt(sum[f] / count) / peak);
    std::printf("second %2d: largest speed %.2e m/s, errors over it %.2e and %.2e\n", second, peak,
                error[0].back(), error[1].back());
    std::fflush(stdout);
  }
  const auto mean = [](const std::vector<double>& e, int from) {
    double all = 0.0;
    for (int i = from; i < from + 10; ++i) all += e[at(i)] * e[at(i)];
    return std::sqrt(all / 10.0);
  };
  const double first = mean(error[1], 0), last = mean(error[1], kSeconds - 10);
  CAPTURE(first, last, mean(error[0], 0), mean(error[0], kSeconds - 10));
  CHECK(last < 1.5 * first);
  CHECK(first < 1.1 * mean(error[0], 0));
  CHECK(last < 1.1 * mean(error[0], kSeconds - 10));
}

// ===========================================================================================================
// LV3: the energy
// ===========================================================================================================

/// In every sample what strings and board hold falls by what partials, felts and board lose, and each string
/// balances by itself; what the strings push one by one is what the bridge was solved with; and where a block
/// ends the state taken sample by sample is the tail's. (ADR-0017 asks for 1e-9 in the balance. The bounds
/// here leave room for other machines' rounding.)
TEST_CASE("Audited samples close their energy balance", "[blocks][audit]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of(kKeys));
  for (const Scene& scene : calm_scenes(kKeys, 48000.0)) {
    INFO(scene.name);
    Player player(spec);
    REQUIRE(player.ready());
    play_lead(player, scene, 1);
    PianoBlocks& blocks = blocks_of(player);
    piano_in(player).leave_blocks();  // the lead may have ended in blocks, under dampers that moved
    REQUIRE(blocks.enter());
    const double first = blocks.energy();
    double lost = 0.0, balance = 0.0, by_string = 0.0, pushes = 0.0, apart = 0.0;
    const bool damped = !scene.name.starts_with("ringing");
    bool losses = true;  // something is lost in every sample, and in dampers wherever one lies on a string
    for (int i = 0; i < (kFull ? 300 : 20); ++i) {
      // Every eleventh block goes without an audit, which changes nothing of the next one's books.
      const double before = i % 11 == 10 ? blocks.energy() : 0.0;
      if (i % 11 == 10) {
        blocks.run(PianoBlocks::kBlock, [](int) noexcept {});
        lost += before - blocks.energy();
        continue;
      }
      blocks.run<true>(PianoBlocks::kBlock, [&](int) noexcept {
        const bdsm::ClusterBlocksAudit& a = blocks.last_audit();
        lost += a.step.dissipated;
        balance = std::max(balance, a.error()), by_string = std::max(by_string, a.string_error);
        pushes = std::max(pushes, a.push_error), apart = std::max(apart, a.apart);
        losses = losses && a.step.dissipated > 0.0 && (a.step.damper_dissipated > 0.0) == damped;
      });
    }
    CAPTURE(balance, by_string, pushes, apart);
    CHECK(losses);
    CHECK(balance < 1e-12);
    CHECK(by_string < 1e-12);
    CHECK(pushes < 1e-11);
    CHECK(apart > 0.0);
    CHECK(apart < 1e-11);
    CHECK(std::fabs(first - lost - blocks.energy()) < 1e-12 * first);
  }
}

/// Blows of every strength on all keys, each before another sample of a block, some on a hammer that is still
/// on its way: hammer, felts and strings of a key balance among themselves in every sample, no felt gives
/// more than it took, and what the throws bring and the catches take away is all that changes besides.
TEST_CASE("A struck key closes its own books", "[blocks][audit]") {
  Player player(with_blocks(piano_of(kKeys)));
  REQUIRE(player.ready());
  play_lead(player, held(kKeys, 48000.0), 1);
  bdsm::Piano<double>& piano = piano_in(player);
  PianoBlocks& blocks = blocks_of(player);
  piano.leave_blocks();
  REQUIRE(blocks.enter());
  const double first = blocks.energy();
  double thrown = 0.0, caught = 0.0, lost = 0.0;
  double balance = 0.0, by_key = 0.0, pushes = 0.0, apart = 0.0, least = 0.0;
  const auto go = [&](int count) {
    blocks.run<true>(count, [&](int) noexcept {
      const bdsm::ClusterBlocksAudit& a = blocks.last_audit();
      lost += a.step.dissipated;
      balance = std::max(balance, a.error()), by_key = std::max(by_key, a.string_error);
      pushes = std::max(pushes, a.push_error), apart = std::max(apart, a.apart);
      least = std::min(least, a.step.contact_actual_dissipated_min);
    });
  };
  for (int i = 0, turn = 0; i < (kFull ? 4800 : 1200); ++i) {
    if (i % 131 == 3) {
      const int k = piano.key_of(kKeys[at(turn * 3 % 7)]), u = piano.unison(k);
      const int hammer = blocks.hammer_of(piano.contact_cluster(k), piano.contact_id(k, 0));
      REQUIRE(hammer >= 0);
      const bdsm::ContactLaw felt = piano.spec().keys[k].key.hammer.felt_law();
      thrown += blocks.strike(hammer, 0.4 + 0.9 * (turn % 5), u > 1 && turn % 4 == 3 ? 1 : 0, felt);
      // Every third time once more after a few samples, when it has not reached the strings or has just.
      if (turn % 3 == 1) {
        go(turn % 7);
        thrown += blocks.strike(hammer, 2.0, 0, felt);
      }
      ++turn;
    }
    go(1);
    for (int h = 0; h < 7; ++h)
      if (blocks.clear(h, 0.01)) caught += blocks.hold(h);
  }
  CAPTURE(balance, by_key, pushes, apart, first, thrown, caught, lost);
  CHECK(std::fabs(first + thrown - caught - lost - blocks.energy()) < 1e-12 * (first + thrown));
  CHECK(balance < 1e-12);
  CHECK(by_key < 1e-12);
  CHECK(pushes < 1e-11);
  CHECK(apart > 0.0);
  CHECK(apart < 1e-11);
  CHECK(least == 0.0);
  CHECK(thrown > first);
  CHECK(caught > 0.0);
  CHECK(blocks.misses() == 0);
}

/// Whoever asks for the energy, for one string or for a felt's distance, or has samples audited, changes no
/// bit of what follows; nor does it matter how many samples a call takes.
TEST_CASE("Asking, auditing and cutting change no bit", "[blocks][audit]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of(kKeys));
  Player a(spec), b(spec);
  const Scene scene = held(kKeys, 48000.0);
  std::vector<double> speeds[2];
  for (Player* p : {&a, &b}) {
    play_lead(*p, scene, 2);
    PianoBlocks& blocks = blocks_of(*p);
    piano_in(*p).leave_blocks();
    REQUIRE(blocks.enter());
    std::vector<double>& mine = speeds[p == &b];
    mine.resize(at(960 * blocks.rows()));
    std::size_t next = 0;
    const auto keep = [&](int) noexcept {
      for (int r = 0; r < blocks.rows(); ++r) mine[next++] = blocks.row_speed(r);
    };
    if (p == &a) blocks.run(960, keep);
    for (int i = 0, n = 0; p == &b && n < 960; ++i) {
      const int count = std::min(1 + i * 7 % 41, 960 - n);
      i % 3 == 1 ? blocks.run<true>(count, keep) : blocks.run(count, keep);
      n += count;
      CHECK(blocks.position() == n % PianoBlocks::kBlock);
      if (i % 4 == 0) CHECK(blocks.energy() > 0.0);
      if (i % 4 == 1) CHECK(blocks.string_energy(i % blocks.strings()) >= 0.0);
      if (i % 4 == 2) CHECK(blocks.compression(p->cluster(), 0) < 0.0);
      if (i % 4 == 3) blocks.settle();
    }
  }
  CHECK((speeds[0] == speeds[1]));
}

// ===========================================================================================================
// LV2: no drift
// ===========================================================================================================

/// The strings are given the bridge's moves and never its speed. After ten seconds the moves added up are
/// still the speed, for every row. (ADR-0017 allows 1e-13 of the largest speed. With each move the difference
/// of two speeds as the board carries them there is nothing to drift: measured on 2026-12-25, 4e-17.)
TEST_CASE("The strings' ends never drift from the bridge", "[blocks]") {
  Player player(with_blocks(piano_of(kKeys)));
  REQUIRE(player.ready());
  const Scene scene = ringing(kKeys, 48000.0);
  play_lead(player, scene, 0);
  PianoBlocks& blocks = blocks_of(player);
  piano_in(player).leave_blocks();
  REQUIRE(blocks.enter());
  const auto& body = blocks.body();
  std::vector<dd> sum;
  double most = 0.0;
  for (int r = 0; r < blocks.rows(); ++r) sum.emplace_back(blocks.row_speed(r));
  blocks.run(kFull ? 480000 : 4800, [&](int) noexcept {
    for (int r = 0; r < blocks.rows(); ++r) {
      const int port = player.cluster().host_bank_port(r);
      sum[at(r)] = sum[at(r)] + dd(body.move(port));
      most = std::max(most, std::fabs(body.flow(port)));
    }
  });
  double off = 0.0;
  for (int r = 0; r < blocks.rows(); ++r)
    off = std::max(off, std::fabs(value(sum[at(r)] - dd(blocks.row_speed(r)))));
  INFO("apart by " << off << " of a largest " << most);
  CHECK(off < 1e-15 * most);
}

/// In and out at once is no step at all: the board and every string's end have the bits that they had, the
/// partials' speeds to the rounding of being counted from another speed. The ends are the point here. The
/// cluster adds their places up by themselves, so on a piano that has been played they stand off the board's
/// own displacement by some roundings. (Found by the gate at 96 kHz on 2026-12-25, after two seconds: the way
/// out had put them on the board, forty times the engine's error in a run of 20 ms.)
TEST_CASE("In and out of blocks at once, nothing has moved", "[blocks]") {
  Player player(with_blocks(piano_of(kKeys)));
  REQUIRE(player.ready());
  for (int i = 0; i < 3; ++i) play_lead(player, held(kKeys, 48000.0), i);
  const bdsm::Piano<double>& piano = player.piano();
  PianoBlocks& blocks = blocks_of(player);
  piano_in(player).leave_blocks();  // with the dampers that moved on the strings
  const auto& board = piano.bridge().board();
  std::vector<double> ends, modes, places, speeds, felts;
  const auto read = [&] {
    std::vector<double> e, m, x, v, d;
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      for (int i = 0; i < piano.unison(k); ++i) {
        d.push_back(piano.contact_cluster(k).contact_state(piano.contact_id(k, i)).compression);
        for (int pol = 0; pol < 2; ++pol) {
          const auto& string = piano.string(k, i, pol);
          const int s = piano.string_index(k, i, pol);
          e.push_back((*(player.cluster().*reveal(ClusterStrings{}))[at(s)].bd).u_b);
          for (int n = 0; n < string.bank().modes(); ++n)
            x.push_back(string.bank().position(n)), v.push_back(string.bank().velocity(n));
        }
      }
    for (int n = 0; n < board.modes(); ++n) m.push_back(board.position(n)), m.push_back(board.velocity(n));
    ends = e, modes = m, places = x, speeds = v, felts = d;
  };
  read();
  const std::vector<double> ends0 = ends, modes0 = modes, places0 = places, speeds0 = speeds, felts0 = felts;
  // The point of the case: some ends do stand off the board.
  bool off_the_board = false;
  for (int k = 0, s = 0; k < bdsm::PianoSpec::kKeys; ++k)
    for (int i = 0; i < 2 * piano.unison(k); ++i, ++s) {
      const int id = piano.string_index(k, i / 2, i % 2);
      const int port = player.cluster().host_bank_port(player.cluster().string_host_row(id));
      off_the_board = off_the_board || ends[at(s)] != board.port_displacement(port);
    }
  CHECK(off_the_board);
  REQUIRE(blocks.enter());
  blocks.leave();
  read();
  CHECK((ends == ends0));
  CHECK((modes == modes0));
  CHECK((places == places0));
  CHECK(apart(speeds, speeds0) < 1e-15);
  CHECK(apart(felts, felts0) < 1e-15);
}

// ===========================================================================================================
// A cluster that is no piano
// ===========================================================================================================

/// Weights that are not 1, strings out of order, a row without strings: a small cluster in blocks and its
/// twin that is stepped go the same way, and once the motion has been handed back the cluster goes on from
/// there.
TEST_CASE("A small cluster in blocks goes as it does step by step", "[blocks]") {
  SmallCluster a, b;
  REQUIRE(b.in_blocks() == Status::ok);
  a.pluck(), b.pluck();
  bdsm::Cluster<double>&stepped = a.owned.cluster, &cluster = b.owned.cluster;
  REQUIRE(stepped.energy() == cluster.energy());
  REQUIRE(b.blocks.enter());
  CHECK(b.blocks.inside());
  CHECK(std::fabs(b.blocks.energy() - stepped.energy()) < 1e-14 * stepped.energy());
  // 1. 60 blocks and a part of one: the rows' speeds and the strings' forces on them, sample by sample; what
  //    the strings do inside the blocks; and how far the hammers are, one from a string, one from the board.
  const int part = GENERATE(0, 1, 6, 15);
  double off = 0.0, most = 0.0, force_off = 0.0, force_most = 0.0, inner_off = 0.0;
  b.blocks.run(960 + part, [&](int i) noexcept {
    stepped.step();
    for (int r = 0; r < 3; ++r) {
      const double v = a.board.bank.flow_end(stepped.host_bank_port(r));
      off = std::max(off, std::fabs(b.blocks.row_speed(r) - v)), most = std::max(most, std::fabs(v));
      double e = 0.0;
      for (int s = 0; s < 3; ++s)
        if (stepped.string_host_row(s) == r)
          e -= (s == 0 ? 0.7 : s == 1 ? 1.0 : -0.4) * stepped.string_reaction(s);
      force_off = std::max(force_off, std::fabs(b.blocks.row_force(r) - e));
      force_most = std::max(force_most, std::fabs(e));
    }
    if (i % 7 != 0) return;
    for (int s = 0; s < 3; ++s)
      inner_off =
          std::max(inner_off, std::fabs(b.blocks.port_speed(s, 0) - a.strings[at(s)]->str.flow_end(0)));
  });
  INFO("speeds apart by " << off << " of " << most << ", forces by " << force_off << " of " << force_most
                          << ", at the strings' ports by " << inner_off);
  CHECK(off < 1e-12 * most);
  CHECK(force_off < 1e-12 * force_most);
  CHECK(inner_off < 1e-12);
  CHECK(b.blocks.position() == part);
  for (int k = 0; k < 2; ++k)
    CHECK(std::fabs(b.blocks.compression(cluster, k) - stepped.contact_state(k).compression) < 1e-16);
  for (int s = 0; s < 3; ++s)
    CHECK(std::fabs(b.blocks.string_energy(s) - stepped.energy()) < stepped.energy());  // finite, and a part
  for (int r = 0; r < 3; ++r)  // the row without a string as well
    CHECK(std::fabs(b.blocks.row_place(r) - a.board.bank.port_displacement(stepped.host_bank_port(r))) <
          1e-16);
  // 2. Back: every part's state, and the hammers' distances, which no block has followed.
  b.blocks.leave();
  CHECK_FALSE(b.blocks.inside());
  CHECK(std::fabs(cluster.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  for (int k = 0; k < 2; ++k)
    CHECK(std::fabs(cluster.contact_state(k).compression - stepped.contact_state(k).compression) < 1e-16);
  for (int i = 0; i < 480; ++i) stepped.step(), cluster.step();
  for (int r = 0; r < 3; ++r)
    CHECK(std::fabs(b.board.bank.flow_end(r) - a.board.bank.flow_end(r)) < 1e-12 * most);
}

/// A key in a cluster that is no piano: two unison strings in two directions each, which hang on their rows
/// with weights that are not 1, two of them on one row with opposite signs, beside a string that no hammer
/// strikes. Each has a damper, lifted at first.
struct SmallKey {
  /// What the hammer or its strings have besides, which no hammer in blocks can have.
  enum class Also : std::uint8_t {
    nothing,
    a_rail,           ///< a stop behind the hammer, which touches it alone
    a_second_hammer,  ///< another one on the same strings
  };
  static constexpr double kFs = 48000.0;
  // String c of the key in direction t is number 2 c + t; the fifth is the other one.
  static constexpr std::array<double, 5> kF0{196.0, 196.3, 195.6, 196.1, 294.0};  ///< [Hz]
  static constexpr std::array<int, 5> kRow{0, 2, 0, 1, 0};                        ///< where each stands
  static constexpr std::array<double, 5> kWeight{0.7, 1.0, -0.4, 1.0, 1.0};       ///< and by what weight
  /// How fast a felt closes per speed of its string in either direction (cos and sin of 0.12).
  static constexpr std::array<double, 2> kShare{-0.9928086358538663, -0.11971220728891936};
  bdsmtest::OwnedBank<double> board{6, 3, kFs}, hammer{1, 1, kFs}, second{1, 1, kFs};
  std::vector<std::unique_ptr<bdsmtest::OwnedString<double>>> strings;
  bdsmtest::OwnedCluster<double> owned;
  bdsm::ContactLaw felt = bdsm::HammerSpec{}.felt_law();
  bdsm::BoardBlocks<4> body;
  bdsm::ClusterBlocks<double, bdsm::BoardBlocks<4>, 16> blocks;
  std::unique_ptr<bdsm::HeapArena> memory;
  double away = 0.0;  ///< by how much a felt that passes its string by is held away [m]

  explicit SmallKey(Also also = Also::nothing, double out_of_reach_m = 1.0)
      : owned({.banks = 3,
               .strings = 5,
               .ports = 14,
               .junctions = 0,
               .contacts = 4,
               .terms = 12,
               .host_ports = 3},
              kFs),
        away(out_of_reach_m) {
    for (int n = 0; n < 6; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(95.0 * (1.0 + 1.37 * n), 6.0 + n, 0.4, kFs, c) == Status::ok);
      board.bank.set_mode(n, c);
      for (int p = 0; p < 3; ++p) board.bank.set_weight(p, n, std::cos(0.9 * n + 1.3 * p));
    }
    board.bank.prepare();
    bdsm::ModeCoeffs free;
    REQUIRE(bdsm::design_rigid_body(0.009, kFs, free) == Status::ok);
    for (bdsm::ModalBank<double>* h : {&hammer.bank, &second.bank}) {
      h->set_mode(0, free);
      h->set_weight(0, 0, 1.0);
      h->prepare();
    }
    bdsm::Cluster<double>& c = owned.cluster;
    const int ib = c.add_bank(&board.bank), ih = c.add_bank(&hammer.bank);
    for (std::size_t s = 0; s < 5; ++s) {
      bdsm::StringPhysics p;
      p.length_m = 0.6, p.core_diameter_m = 1.0e-3;
      p.tension_n = bdsm::string_tension_for_f0(p, kF0[s]);
      strings.push_back(
          std::make_unique<bdsmtest::OwnedString<double>>(bdsm::string_bank_modes(p, kFs), 2, kFs));
      const double strike_and_damper[2] = {0.12, 0.2};
      REQUIRE(bdsm::configure_cb_string(strings.back()->str, p, strike_and_damper, kFs) == Status::ok);
      REQUIRE(strings.back()->str.set_dashpot_port(1) == Status::ok);
      REQUIRE(c.add_string(&strings.back()->str, ib, kRow[s], kWeight[s]) >= 0);
    }
    const auto strikes = [&c](int bank) {  // its felt on both unison strings
      for (int u = 0; u < 2; ++u) {
        const bdsm::Term on[3] = {{c.bank_port(bank, 0), 1.0},
                                  {c.string_port(2 * u, 0), kShare[0]},
                                  {c.string_port(2 * u + 1, 0), kShare[1]}};
        REQUIRE(c.add_contact(on, bdsm::HammerSpec{}.felt_law()) >= 0);
      }
    };
    strikes(ih);
    if (also == Also::a_rail) {
      const bdsm::Term behind[1] = {{c.bank_port(ih, 0), -1.0}};
      REQUIRE(c.add_contact(behind, felt) == 2);
    }
    if (also == Also::a_second_hammer) strikes(c.add_bank(&second.bank));
    REQUIRE(c.prepare() == Status::ok);
    for (int u = 0; u < c.contacts(); ++u) c.set_contact_compression(u, -0.02 - 0.001 * u);
    // Its strings and its board in blocks.
    using Blocks = decltype(blocks);
    bdsm::BlockKey<Blocks::kBlock>::Size size;
    size.felts = 2, size.steps = 1, size.points = 1;
    const int hammers = also == Also::a_second_hammer ? 2 : also == Also::a_rail ? 0 : 1;
    std::size_t bytes = bdsm::BoardBlocks<4>::required_bytes(6, 3, 0, 0) +
                        Blocks::fixed_bytes(5, c.contacts(), 3, 3, hammers);
    for (std::size_t i = 0; i < 5; ++i) {
      const int modes = strings[i]->str.bank().modes();
      if (i < 4) size.partials[i] = modes;
      bytes += Blocks::string_bytes(modes, 1, 1);
    }
    bytes += static_cast<std::size_t>(hammers) * Blocks::key_bytes(size);
    memory = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(body.init(*memory, BankSource{board.bank}) == Status::ok);
    REQUIRE(blocks.init(*memory, c, body, away) == Status::ok);
    REQUIRE(memory->used() == bytes);
    // The strings ring already.
    for (int i = 0; i < 320; ++i) {
      for (int s = 0; i < 20 && s < 5; ++s) c.external_string_effort(s, 0, 2.0 - 0.7 * s);
      c.step();
    }
  }
  /// The hammer thrown at `speed` before the cluster's next step, as the piano throws it: two samples of
  /// travel below the nearest string, or below the second one, if it is to miss the first.
  void throw_hammer(double speed, bool misses = false) {
    bdsm::Cluster<double>& c = owned.cluster;
    double d[2];
    for (int u = 0; u < 2; ++u) d[u] = c.contact_state(u).compression;
    const double nearest = misses ? d[1] : std::max(d[0], d[1]);
    for (int u = 0; u < 2; ++u)
      c.set_contact_compression(u, d[u] - nearest - 2.0 * speed / kFs - (misses && u == 0 ? away : 0.0));
    hammer.bank.set_state(0, 0.0, speed);
    dampers(0.0);
  }
  /// The dampers of its four strings press with c [kg/s] from the cluster's next step on.
  void dampers(double c) {
    for (int s = 0; s < 4; ++s) {
      REQUIRE(strings[at(s)]->str.set_dashpot(c) == Status::ok);
      REQUIRE(owned.cluster.stage_string_update(s) == Status::ok);
    }
    REQUIRE(owned.cluster.apply_host_updates() == Status::ok);
  }
};

/// A blow at any sample of a block, on strings of any weight, and the way back into the cluster while the
/// felt is pressed, or once the hammer is on its way back: beside a twin that goes step by step.
TEST_CASE("A hammer strikes in a small cluster as it does step by step", "[blocks]") {
  SmallKey a, b;
  bdsm::Cluster<double>&stepped = a.owned.cluster, &cluster = b.owned.cluster;
  REQUIRE(stepped.energy() == cluster.energy());
  REQUIRE(b.blocks.hammer_of(cluster, 0) == 0);
  REQUIRE(b.blocks.hammer_of(cluster, 1) == 0);
  CHECK(b.blocks.hammer_of(cluster, 2) == -1);
  const int before = 32 + GENERATE(0, 1, 7, 15), after = GENERATE(20, 61, 400);
  const double pressed = GENERATE(0.0, 1.5);  // the dampers', until the hammer is thrown
  CAPTURE(before, after, pressed);
  a.dampers(pressed), b.dampers(pressed);
  REQUIRE(b.blocks.enter());
  double off = 0.0, most = 0.0, force_off = 0.0, force_most = 0.0;
  const auto beside = [&](int) noexcept {
    stepped.step();
    for (int r = 0; r < 3; ++r) {
      const double v = a.board.bank.flow_end(stepped.host_bank_port(r));
      off = std::max(off, std::fabs(b.blocks.row_speed(r) - v)), most = std::max(most, std::fabs(v));
    }
    for (int u = 0; u < 2; ++u) {
      const double f = stepped.contact_state(u).force;
      force_off = std::max(force_off, std::fabs(b.blocks.force(cluster, u) - f));
      force_most = std::max(force_most, f);
    }
  };
  b.blocks.run(before, beside);
  CHECK(force_most == 0.0);
  a.throw_hammer(1.7);
  CHECK(b.blocks.strike(0, 1.7, 0, b.felt) == 0.5 * a.hammer.bank.mass(0) * 1.7 * 1.7);
  // Whoever asks before the next sample hears of the throw already.
  CHECK(b.blocks.hammer_speed(0) == 1.7);
  CHECK(std::fabs(b.blocks.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  for (int u = 0; u < 2; ++u)
    CHECK(std::fabs(b.blocks.compression(cluster, u) - stepped.contact_state(u).compression) < 1e-15);
  b.blocks.run(after, beside);
  INFO("speeds apart by " << off << " of " << most << ", forces by " << force_off << " of " << force_most);
  CHECK(force_most > 4.0);  // the shortest run ends while the felts are pressed
  CHECK(off < 1e-12 * most);
  CHECK(force_off < 1e-11 * force_most);
  CHECK(std::fabs(b.blocks.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  // Out and in again at once, with the hammer wherever it is: nothing is lost on the way. (That the dampers
  // have lifted with the throw, the cluster has to be told.)
  b.blocks.leave();
  b.dampers(0.0);
  CHECK(std::fabs(cluster.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  REQUIRE(b.blocks.enter());
  CHECK(std::fabs(b.blocks.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  b.blocks.run(5, beside);
  CHECK(force_off < 1e-11 * force_most);
  // Back, and on step by step, both.
  b.blocks.leave();
  CHECK(std::fabs(cluster.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  CHECK(std::fabs(b.hammer.bank.velocity(0) - a.hammer.bank.velocity(0)) < 1e-11);
  for (int u = 0; u < 2; ++u)
    CHECK(std::fabs(cluster.contact_state(u).compression - stepped.contact_state(u).compression) < 1e-14);
  for (int i = 0; i < 480; ++i) stepped.step(), cluster.step();
  for (int r = 0; r < 3; ++r)
    CHECK(std::fabs(b.board.bank.flow_end(r) - a.board.bank.flow_end(r)) < 1e-11 * most);
  // And in again, while the twin is stepped: the blocks take over a hammer that flies.
  REQUIRE(b.blocks.enter());
  CHECK(b.blocks.hammer_speed(0) == b.hammer.bank.velocity(0));
  CHECK(std::fabs(b.blocks.energy() - cluster.energy()) < 1e-13 * cluster.energy());
  b.blocks.run(64, beside);
  CHECK(off < 1e-11 * most);
  CHECK(std::fabs(b.blocks.hammer_speed(0) - a.hammer.bank.velocity(0)) < 1e-11);
}

/// A hammer goes into the blocks at an edge: it is in flight when they take the motion over, or is thrown
/// just before a block begins. What is said then, before the first sample, counts in that block: dampers that
/// come down on its strings again, and a stop, after which the next block begins anew. And who asks then
/// hears of the hammer already; a felt that passes its string by, as with the una corda pedal, stores nothing
/// however far it would be pressed.
TEST_CASE("What is said between a throw and the next block counts in it", "[blocks]") {
  SmallKey a, b;
  bdsm::Cluster<double>&stepped = a.owned.cluster, &cluster = b.owned.cluster;
  const bool in_flight = GENERATE(true, false), misses = GENERATE(false, true), stops = GENERATE(true, false);
  const double pressed = GENERATE(0.0, 1.5);
  CAPTURE(in_flight, misses, stops, pressed);
  if (in_flight) {
    a.throw_hammer(1.7, misses), b.throw_hammer(1.7, misses);
    for (int i = 0; i < 9; ++i) stepped.step(), cluster.step();
    REQUIRE(cluster.contact_state(misses ? 1 : 0).force > 0.0);
    REQUIRE((cluster.contact_state(0).force > 0.0) == !misses);
  }
  REQUIRE(b.blocks.enter());
  if (!in_flight) a.throw_hammer(1.7, misses), (void)b.blocks.strike(0, 1.7, misses ? 1 : 0, b.felt);
  CHECK(std::fabs(b.blocks.energy() - stepped.energy()) < 1e-12 * stepped.energy());
  CHECK(b.blocks.hammer_speed(0) == a.hammer.bank.velocity(0));
  a.dampers(pressed);
  for (int s = 0; s < 4; ++s) REQUIRE(b.blocks.set_damper(s, pressed) == Status::ok);
  if (stops) b.blocks.stop();
  double off = 0.0, most = 0.0;
  b.blocks.run(100, [&](int) noexcept {
    stepped.step();
    for (int r = 0; r < 3; ++r) {
      const double v = a.board.bank.flow_end(stepped.host_bank_port(r));
      off = std::max(off, std::fabs(b.blocks.row_speed(r) - v)), most = std::max(most, std::fabs(v));
    }
  });
  INFO("speeds apart by " << off << " of " << most);
  CHECK(off < 1e-12 * most);
  CHECK(std::fabs(b.blocks.energy() - stepped.energy()) < 1e-12 * stepped.energy());
}

/// A hammer that nobody catches flies on. When one of its felts has come farther from its string than half of
/// what an owner holds a felt away, and the other has not yet, neither is one that is held.
TEST_CASE("A hammer that has flown far by itself is not taken for one that is held", "[blocks]") {
  SmallKey key;
  bdsm::Cluster<double>& cluster = key.owned.cluster;
  key.throw_hammer(1.7);
  int samples = 0;
  while (cluster.contact_state(1).compression > -0.5 * key.away && samples < 48000) cluster.step(), ++samples;
  REQUIRE(cluster.contact_state(0).compression > -0.5 * key.away);
  REQUIRE(cluster.contact_state(1).compression < -0.5 * key.away);
  const double energy = cluster.energy(), speed = key.hammer.bank.velocity(0);
  REQUIRE(key.blocks.enter());
  CHECK(std::fabs(key.blocks.energy() - energy) < 1e-12 * energy);
  key.blocks.run(40, [](int) noexcept {});
  CHECK(key.blocks.hammer_speed(0) == speed);
}

/// By how much farther a felt hangs from one of its strings than from the next is given by the plan. After a
/// thousand blows it is still that number, but for the rounding of the strings' places: what the sums of a
/// flight have rounded in the two distances is gone with it. (Handed on from blow to blow it was a random
/// walk, 6e-16 m here. The minute of playing above showed it, on 2026-12-25: its errors grew with the root
/// of the time.)
TEST_CASE("A thousand blows leave the felts as far from their strings as the plan has them", "[blocks]") {
  SmallKey key(SmallKey::Also::nothing, 0.0);  // nothing is added to a distance, so it can be read exactly
  auto& blocks = key.blocks;
  const bdsm::Cluster<double>& cluster = key.owned.cluster;
  const bdsm::CBString<double>& string = key.strings[0]->str;
  // How far felt u would be closed with its two strings at 0.
  const auto apart = [&](int u) {
    double strings = 0.0;
    for (int t = 0; t < 2; ++t) {
      const bdsm::BlockPartials& partials = blocks.string(2 * u + t);
      double x =
          string.psi(0) * SmallKey::kWeight[at(2 * u + t)] * blocks.row_place(SmallKey::kRow[at(2 * u + t)]);
      for (int n = 0; n < partials.partials(); ++n)
        x = std::fma(key.strings[at(2 * u + t)]->str.bank().weight(0, n), partials.position(n), x);
      strings = std::fma(SmallKey::kShare[at(t)], x, strings);
    }
    return blocks.compression(cluster, u) - strings;
  };
  REQUIRE(blocks.enter());
  blocks.run(16, [](int) noexcept {});
  blocks.settle();
  const double plan = apart(1) - apart(0);
  CHECK(std::fabs(plan + 0.001) < 1e-9);
  for (int blow = 0; blow < (kFull ? 1000 : 50); ++blow) {
    blocks.strike(0, 0.5 + 0.01 * (blow * 37 % 150), 0, key.felt);
    int samples = 0;
    for (; !blocks.clear(0, 1e-3) && samples < 4800; ++samples) blocks.run(1, [](int) noexcept {});
    REQUIRE(samples < 4800);
    (void)blocks.hold(0);
    blocks.run(32 - blocks.position(), [](int) noexcept {});
  }
  blocks.settle();
  CHECK(std::fabs(apart(1) - apart(0) - plan) < 1e-17);
}

/// What blocks cannot take is refused at plan time, and then nothing is ready; a hammer on its way that
/// cannot strike in blocks keeps the motion where it is.
TEST_CASE("Blocks refuse what they cannot take", "[blocks]") {
  SECTION("a cluster that is not prepared") {
    SmallCluster c(false);
    CHECK(c.in_blocks() == Status::invalid_argument);
    CHECK_FALSE(c.blocks.ready());
    CHECK_FALSE(c.blocks.enter());
  }
  SECTION("a linear junction") {
    SmallCluster c(false);
    bdsm::Cluster<double>& cl = c.owned.cluster;
    const bdsm::Term join[2] = {{cl.bank_port(0, 1), 1.0}, {cl.bank_port(2, 0), -1.0}};
    REQUIRE(cl.add_rigid(join) >= 0);
    REQUIRE(cl.prepare() == Status::ok);
    CHECK(c.in_blocks() == Status::invalid_argument);
  }
  SECTION("a body of another size") {
    SmallCluster c;
    // The board has 6 modes, 3 rows and no elements. Each of these bodies differs in one of the three.
    const std::array<std::array<int, 3>, 5> sizes{{{6, 2, 0}, {6, 4, 0}, {5, 3, 0}, {7, 3, 0}, {6, 3, 1}}};
    for (const auto& [modes, rows, elements] : sizes) {
      INFO(modes << " modes, " << rows << " rows, " << elements << " elements");
      bdsmtest::OwnedBank<double> other(modes, rows, SmallCluster::kFs, elements);
      for (int n = 0; n < modes; ++n) {
        bdsm::ModeCoeffs m;
        REQUIRE(bdsm::design_resonant_mode(100.0 + 70.0 * n, 5.0, 0.4, SmallCluster::kFs, m) == Status::ok);
        other.bank.set_mode(n, m);
        for (int p = 0; p < rows; ++p) other.bank.set_weight(p, n, 1.0);
      }
      other.bank.prepare();
      bdsm::HeapArena memory(1 << 22);
      bdsm::BoardBlocks<4> body;
      REQUIRE(body.init(memory, BankSource{other.bank}) == Status::ok);
      CHECK(c.blocks.init(memory, c.owned.cluster, body) == Status::invalid_argument);
    }
  }
  SECTION("an arena one byte too small") {
    SmallCluster c;
    bdsm::HeapArena body_memory(SmallCluster::bytes_for_body());
    REQUIRE(c.body.init(body_memory, BankSource{c.board.bank}) == Status::ok);
    bdsm::HeapArena small(c.bytes_for_blocks() - bdsm::Arena::kAlign);
    CHECK(c.blocks.init(small, c.owned.cluster, c.body) == Status::out_of_memory);
    CHECK_FALSE(c.blocks.ready());
  }
  SECTION("a damper where there is none, or a strength that is no strength") {
    SmallCluster c;
    CHECK(c.blocks.set_damper(0, 0.0) == Status::invalid_argument);  // not ready
    REQUIRE(c.in_blocks() == Status::ok);
    CHECK(c.blocks.set_damper(0, 0.0) == Status::ok);  // it has none, and none lies on it
    CHECK(c.blocks.set_damper(0, 0.5) == Status::invalid_argument);
    CHECK(c.blocks.set_damper(-1, 0.0) == Status::invalid_argument);
    CHECK(c.blocks.set_damper(3, 0.0) == Status::invalid_argument);
    Player player(with_blocks(piano_of({48})));
    PianoBlocks& blocks = blocks_of(player);
    REQUIRE(blocks.ready());
    CHECK(blocks.set_damper(0, 0.5) == Status::ok);
    CHECK(blocks.set_damper(0, -0.5) == Status::invalid_argument);
    CHECK(blocks.set_damper(0, std::nan("")) == Status::invalid_argument);
    CHECK(blocks.set_damper(0, std::numeric_limits<double>::infinity()) == Status::invalid_argument);
  }
  SECTION("a hammer in flight whose string moves in one direction only: it cannot strike in blocks") {
    SmallCluster c;
    REQUIRE(c.in_blocks() == Status::ok);
    for (int contact = 0; contact < 2; ++contact) CHECK(c.blocks.hammer_of(c.owned.cluster, contact) == -1);
    c.near.bank.set_state(0, 0.0, 0.5);
    CHECK_FALSE(c.blocks.enter());
    CHECK_FALSE(c.blocks.inside());
    c.near.bank.set_state(0, 0.0, 0.0);
    CHECK(c.blocks.enter());
  }
  SECTION("a hammer on a rail, which would fly through it") {
    SmallKey c(SmallKey::Also::a_rail);
    CHECK(c.blocks.hammer_of(c.owned.cluster, 0) == -1);
    CHECK(c.blocks.enter());  // at rest it is in nobody's way
    c.blocks.leave();
    c.hammer.bank.set_state(0, 0.0, 0.5);
    CHECK_FALSE(c.blocks.enter());
  }
  SECTION("a second hammer on the same strings") {
    SmallKey c(SmallKey::Also::a_second_hammer);
    CHECK(c.blocks.hammer_of(c.owned.cluster, 0) == 0);
    CHECK(c.blocks.hammer_of(c.owned.cluster, 2) == -1);
    c.hammer.bank.set_state(0, 0.0, 0.5);
    CHECK(c.blocks.enter());
    c.blocks.leave();
    c.second.bank.set_state(0, 0.0, 0.5);
    CHECK_FALSE(c.blocks.enter());
  }
  SECTION("a hammer in flight whose felts have two laws") {
    SmallKey c;
    bdsm::ContactLaw softer = c.felt;
    softer.k *= 0.6;
    REQUIRE(c.owned.cluster.set_contact_law(1, softer) == Status::ok);
    CHECK(c.blocks.enter());  // the next throw says which one it is
    c.blocks.leave();
    c.hammer.bank.set_state(0, 0.0, 0.5);
    CHECK_FALSE(c.blocks.enter());
  }
  SECTION("a change of a string that waits for the next step") {
    SmallCluster c;
    REQUIRE(c.in_blocks() == Status::ok);
    REQUIRE(c.owned.cluster.stage_string_update(0) == Status::ok);
    CHECK_FALSE(c.blocks.enter());
    REQUIRE(c.owned.cluster.apply_host_updates() == Status::ok);
    CHECK(c.blocks.enter());
  }
  SECTION("a hammer that a spring will throw") {
    SmallCluster c(false);
    bdsm::ModeCoeffs sprung;
    REQUIRE(bdsm::design_resonant_mode(60.0, 1.0, 0.008, SmallCluster::kFs, sprung) == Status::ok);
    c.near.bank.set_mode(0, sprung);
    c.near.bank.prepare();
    REQUIRE(c.owned.cluster.prepare() == Status::ok);
    c.owned.cluster.set_contact_compression(0, -0.02);
    c.owned.cluster.set_contact_compression(1, -0.1);
    REQUIRE(c.in_blocks() == Status::ok);
    c.near.bank.set_state(0, -0.005, 0.0);  // it stands still, but not for long
    CHECK_FALSE(c.blocks.enter());
    c.near.bank.set_state(0, 0.0, 0.0);
    CHECK(c.blocks.enter());
  }
}

// ===========================================================================================================
// The piano
// ===========================================================================================================

/// The same music on a piano in blocks, which it never leaves, and on one that goes sample by sample: at the
/// microphones, and in the channels with the case and what the caught hammers do to it. (Measured on
/// 2026-12-25: 2e-11 of the loudest sample.)
TEST_CASE("A piano that goes in blocks sounds like one that does not", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  CHECK_FALSE(plain->blocks_ready());
  REQUIRE(blocks->blocks_ready());
  const int n = kFull ? 64000 : 16000;
  const Played a = play(*plain.piano, music(), n), b = play(*blocks.piano, music(), n);
  CHECK(a.in_blocks == 0);
  CHECK(b.in_blocks == n);
  for (int j = 0; j < 2; ++j) {
    INFO("microphone " << j << ": " << apart(b.board[j], a.board[j]));
    CHECK(apart(b.board[j], a.board[j]) < 1e-10);
    CHECK(apart(b.out[j], a.out[j]) < 1e-6);
  }
  CHECK(blocks->solver_failures() == 0);
  CHECK(blocks->books().thrown > 0.0);
  CHECK(std::fabs(blocks->books().thrown - plain->books().thrown) < 1e-12 * plain->books().thrown);
  CHECK(std::fabs(blocks->books().caught - plain->books().caught) < 1e-10 * plain->books().thrown);
}

/// The same bits for buffers of any length, wherever they cut a block, whether the piano is recorded or its
/// energy is audited or neither; and the balance closes in every sample, in blocks or not.
TEST_CASE("A piano in blocks gives the same bits for every buffer, recorded or audited", "[blocks][piano]") {
  bdsm::PianoSpec spec = with_blocks(piano_of(kKeys));
  spec.pickups = true;
  OwnedPiano p(spec);
  const int n = kFull ? 60000 : 6000;
  const Played whole = play(*p.piano, music(), n, {.buffer = 512});
  const auto same = [&whole](const Played& x) {
    return x.board[0] == whole.board[0] && x.board[1] == whole.board[1] && x.out[0] == whole.out[0] &&
           x.out[1] == whole.out[1];
  };
  for (const int buffer : {1, 7, 32, 48, -300}) {
    CAPTURE(buffer);
    p->reset();
    CHECK(same(play(*p.piano, music(), n, {.buffer = buffer})));
  }
  p->reset();
  const Played audited = play<true>(*p.piano, music(), n, {.buffer = -100, .in_full = true});
  CHECK(same(audited));
  CHECK(audited.in_blocks == n);
  CHECK(*std::max_element(audited.error.begin(), audited.error.end()) < 1e-12);
  // The books of the whole performance close as well, across every way in and out.
  const bdsm::PianoBooks& books = p->books();
  const double stored =
      books.thrown - books.caught - books.dissipated + books.fdn_input - books.fdn_dissipated;
  CHECK(std::fabs(stored - p->energy()) < 1e-12 * books.thrown);
}

/// What is recorded in blocks is what the step records: the energies, a string's speed at its pickup, the
/// hammer's speed and force, and how far it is from its strings, at rest as well.
TEST_CASE("Recordings of a piano in blocks are those of the step", "[blocks][piano]") {
  bdsm::PianoSpec spec = piano_of(kKeys);
  spec.pickups = true;
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  const std::vector<Event> events{note_on(100, 60, 100), note_on(117, 67, 70), note_off(1500, 60),
                                  note_on(2011, 60, 60)};
  const int n = kFull ? 9600 : 3200;
  const Played a = play(*plain.piano, events, n, {.in_full = true});
  const Played b = play(*blocks.piano, events, n, {.buffer = -50, .in_full = true});
  CHECK(b.in_blocks == n);
  CHECK(apart(b.energy, a.energy) < 1e-12);
  CHECK(apart(b.key_energy, a.key_energy) < 1e-12);
  CHECK(apart(b.pickup, a.pickup) < 1e-11);
  CHECK(apart(b.compression, a.compression) < 1e-10);
  CHECK(apart(b.force, a.force) < 1e-9);
  CHECK(apart(b.hammer, a.hammer) < 1e-10);
  CHECK(*std::max_element(b.force.begin(), b.force.end()) > 1.0);
}

/// Every hammer of the piano at five strengths: it meets its strings, leaves them and, where it does, comes
/// back to them in the very samples in which it does in the step (ADR-0017 9, LV6). At full force 23 of the
/// 88 come back, up to some milliseconds later.
TEST_CASE("Every hammer comes back when it does in the step", "[blocks][piano]") {
  int again = 0;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; k += kFull ? 1 : 11) {
    const int note = bdsm::PianoSpec::kLowestNote + k;
    CAPTURE(note);
    const bdsm::PianoSpec spec = piano_of({note});
    OwnedPiano plain(spec), blocks(with_blocks(spec));
    for (const int velocity : {25, 55, 85, 105, 127}) {
      CAPTURE(velocity);
      std::vector<double> force[2];
      for (OwnedPiano* p : {&plain, &blocks}) {
        (*p)->clear();
        const Played got = play(*p->piano, {note_on(3 + velocity % 29, note, velocity)}, 2400,
                                {.buffer = 480, .note = note, .force = true});
        force[p == &blocks] = got.force;
      }
      // Where the felts close, and where the last one opens. A hammer is thrown from exactly two samples of
      // travel, so at the end of the second it stands on its string to a rounding, with a force of nothing
      // or of 1e-30 N: that is no touch yet.
      const auto touches = [](const std::vector<double>& f) {
        std::vector<int> at_sample;
        for (std::size_t i = 1; i < f.size(); ++i)
          if ((f[i] > 1e-9) != (f[i - 1] > 1e-9)) at_sample.push_back(static_cast<int>(i));
        return at_sample;
      };
      const std::vector<int> step = touches(force[0]), mine = touches(force[1]);
      CHECK(step.size() >= 2);
      CHECK(mine == step);
      again += velocity == 127 && step.size() > 2 ? 1 : 0;
    }
  }
  INFO(again << " hammers come back at full force");
  CHECK(again > (kFull ? 10 : 0));
}

/// A key that no block can follow, here one without a damper whose strings take sixteen small steps in a
/// sample, takes the piano out of its blocks for its blow alone: at the first tick after the catch they go
/// on. All other hammers strike in blocks, before and after.
TEST_CASE("A key that cannot be struck in blocks is struck without them", "[blocks][piano]") {
  bdsm::PianoSpec spec = piano_of({60, 105});
  spec.keys[105 - bdsm::PianoSpec::kLowestNote].key.substeps = 16;
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  REQUIRE(blocks->blocks_ready());
  const auto beside = [&](const std::vector<Event>& events) {
    const Played a = play(*plain.piano, events, 4800), b = play(*blocks.piano, events, 4800);
    CHECK(apart(b.board[0], a.board[0]) < 1e-10);
    return b.in_blocks;
  };
  CHECK(beside({note_on(100, 60, 90)}) == 4800);
  const int around = beside({note_on(50, 105, 100), note_on(60, 60, 70)});
  CHECK(around >= 32);
  CHECK(around < 4800);
  CHECK(beside({note_on(1, 60, 110)}) == 4800);
}

/// What a client reads of a piano in blocks is the present motion, not the one that the cluster was left
/// with; and it can have the motion back at any sample.
TEST_CASE("A piano in blocks tells its energy, and hands its motion back when asked", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  const int n = GENERATE(9600, 9611, 9631);
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  // C4 is let go before the question comes, and the pedal moves: the dampers are under way.
  const std::vector<Event> events{note_on(100, 60, 100), note_on(117, 67, 70), note_off(9000, 60),
                                  pedal(9300, 70)};
  (void)play(*plain.piano, events, n), (void)play(*blocks.piano, events, n);
  REQUIRE(blocks->in_blocks());
  const double whole = plain->energy();
  const int c4 = blocks->key_of(60);
  CHECK(std::fabs(blocks->energy() - whole) < 1e-12 * whole);
  CHECK(std::fabs(blocks->key_energy(c4) - plain->key_energy(c4)) < 1e-12 * whole);
  blocks->leave_blocks();
  CHECK_FALSE(blocks->in_blocks());
  CHECK(std::fabs(blocks->energy() - whole) < 1e-12 * whole);
  CHECK(std::fabs(blocks->string(c4, 0, 0).flow_end(0) - plain->string(c4, 0, 0).flow_end(0)) < 1e-12);
  CHECK(blocks->dampers().applied(blocks->string_index(c4, 0, 0)) ==
        plain->dampers().applied(plain->string_index(c4, 0, 0)));
  // It goes on as if nobody had asked: step by step to the next tick, then in blocks.
  const Played a = play(*plain.piano, {}, 640), b = play(*blocks.piano, {}, 640);
  CHECK(b.in_blocks > 600);
  CHECK(apart(b.board[0], a.board[0]) < 1e-10);
  // A key held silently lifts its damper at this very sample, and the blocks with it.
  REQUIRE(plain->hold_silently(48, true));
  REQUIRE(blocks->hold_silently(48, true));
  const Played c = play(*plain.piano, {}, 640), d = play(*blocks.piano, {}, 640);
  CHECK(d.in_blocks > 600);
  CHECK(apart(d.board[0], c.board[0]) < 1e-10);
}

/// What each partial of a key holds, for whoever draws it: in blocks what it is step by step at the edge
/// where the block under way began, whether the string is free, struck, damped or under way between them, and
/// for the keys whose strings go in small steps. And that they are the partials: together nearly all of the
/// key's energy, and one that has a node where the hammer strikes gets little.
TEST_CASE("A piano tells what each partial of a key holds", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  const int n = GENERATE(170, 4811, 9631);
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  std::vector<Event> events;
  for (std::size_t i = 0; i < kKeys.size(); ++i)
    events.push_back(note_on(20 * static_cast<int>(i), kKeys[i], 90));
  if (n > 9000)
    for (const int note : {48, 76}) events.push_back(note_off(9000, note));
  (void)play(*plain.piano, events, n - n % 16), (void)play(*blocks.piano, events, n);
  REQUIRE(blocks->in_blocks());
  bool small_steps = false;
  for (const int note : kKeys) {
    INFO("note " << note << " at sample " << n);
    const int k = plain->key_of(note);
    small_steps = small_steps || spec.keys[k].key.substeps > 0;
    std::array<double, 256> step{}, block{};
    block.fill(1.0);  // it is not added to
    const int partials = plain->partial_energies(k, step);
    REQUIRE(partials > 0);
    REQUIRE(partials < static_cast<int>(step.size()));
    CHECK(blocks->partial_energies(k, block) == partials);
    double most = 0.0, all = 0.0, off = 0.0;
    for (std::size_t i = 0; i < step.size(); ++i) {
      most = std::fmax(most, step[i]), all += step[i];
      off = std::fmax(off, std::fabs(block[i] - step[i]));
      if (static_cast<int>(i) >= partials) CHECK(step[i] == 0.0);
      CHECK(step[i] >= 0.0);
    }
    CHECK(off < 1e-10 * most);
    if (n > 4000) CHECK(std::fabs(all - plain->key_energy(k)) < 0.05 * all);
    // Only as far as there is room, and those the same.
    std::array<double, 3> few{};
    CHECK(plain->partial_energies(k, few) == 3);
    CHECK(few == std::array<double, 3>{step[0], step[1], step[2]});
  }
  CHECK(small_steps);
  // E5's hammer strikes near a tenth of the string, where the tenth partial has a node.
  std::array<double, 16> e5{};
  const int k = plain->key_of(76);
  REQUIRE(std::fabs(10.0 * spec.keys[k].key.hammer.strike_position - 1.0) < 0.02);
  (void)plain->partial_energies(k, e5);
  if (n == 4811) CHECK(e5[9] < 0.1 * std::fmin(e5[8], e5[10]));
  CHECK(plain->partial_energies(k - 1, e5) == 0);  // a key that is not in this piano
  CHECK(e5 == std::array<double, 16>{});
}

/// The motion back in the middle of a blow, just before the felts meet the strings, while they are pressed
/// and when the hammers are on their way back: the cluster goes on with it, and at the next tick the blocks
/// take the hammers over in flight.
TEST_CASE("A piano in blocks hands its hammers back in the middle of a blow", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  // C2 at the piano's rate, C4 likewise, E6 in small steps; the pedal has the dampers half down.
  const std::vector<Event> events{pedal(0, 60), note_on(97, 36, 80), note_on(98, 60, 100),
                                  note_on(100, 88, 110)};
  const int n = GENERATE(101, 103, 117, 160, 300);
  CAPTURE(n);
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  (void)play(*plain.piano, events, n), (void)play(*blocks.piano, events, n);
  REQUIRE(blocks->in_blocks());
  blocks->leave_blocks();
  CHECK_FALSE(blocks->in_blocks());
  CHECK(std::fabs(blocks->energy() - plain->energy()) < 1e-12 * plain->energy());
  for (const int note : {36, 60, 88}) {
    CAPTURE(note);
    const int k = plain->key_of(note);
    CHECK(blocks->in_flight(k) == plain->in_flight(k));
    CHECK(std::fabs(blocks->hammer(k).velocity(0) - plain->hammer(k).velocity(0)) < 1e-11);
    for (int i = 0; i < plain->unison(k); ++i) {
      const auto felt = [&](OwnedPiano& p) {
        return p->contact_cluster(k).contact_state(p->contact_id(k, i)).compression;
      };
      CHECK(std::fabs(felt(blocks) - felt(plain)) < 1e-14);
    }
  }
  const int more = kFull ? 6400 : 640;
  const Played a = play(*plain.piano, {}, more), b = play(*blocks.piano, {}, more);
  CHECK(b.in_blocks >= more - bdsm::kControlPeriod);
  CHECK(apart(b.board[0], a.board[0]) < 1e-10);
}

/// And such a hammer, caught when it is in blocks again, is at rest from then on, for whoever asks in there
/// and out here: the piano holds no more energy than one that never left, and falls asleep when that one
/// does. (Found on 2026-12-25: the cluster kept the speed that the hammer had had when it was handed back, so
/// the next stay in blocks sent it off once more, and nobody caught it.)
TEST_CASE("A hammer handed back in the middle of a blow is caught once", "[blocks][piano]") {
  bdsm::PianoSpec spec = piano_of({48, 60, 84});
  spec.sleep_bound_dbfs = -10.0;  // the piano is asleep within a second
  OwnedPiano plain(spec), p(with_blocks(spec));
  const std::vector<Event> notes{note_on(3, 48, 30), note_on(5, 60, 20), note_on(9, 84, 30)};
  const std::vector<Event> off{note_off(0, 48), note_off(0, 60), note_off(0, 84)};
  for (OwnedPiano* x : {&plain, &p}) {
    (void)play(*x->piano, notes, 60);
    (*x)->leave_blocks();
    (void)play(*x->piano, off, 4000);
  }
  REQUIRE(p->in_blocks());
  for (const int k : {48, 60, 84}) REQUIRE_FALSE(p->in_flight(p->key_of(k)));
  CHECK(std::fabs(p->energy() / plain->energy() - 1.0) < 1e-6);
  p->leave_blocks();
  for (const int k : {48, 60, 84}) CHECK(p->hammer(p->key_of(k)).velocity(0) == 0.0);
  CHECK(std::fabs(p->energy() / plain->energy() - 1.0) < 1e-6);
  for (OwnedPiano* x : {&plain, &p}) (void)play(*x->piano, {}, 44000);
  CHECK(plain->asleep());
  CHECK(p->asleep());
}

/// clear() and reset() wherever in a block, with a hammer in flight or without; after a reset the same notes
/// give the same bits, and after a clear() a note between two control ticks finds the piano in blocks. And
/// it falls asleep and wakes like any other, in blocks from the first note on.
TEST_CASE("A piano in blocks is stilled, reset, put to sleep and woken", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  OwnedPiano plain(spec), p(with_blocks(spec));
  const std::vector<Event> notes{note_on(100, 60, 100), note_off(4000, 60)};
  const int n = GENERATE(9600, 9611, 131);  // the last one: the felts are pressed
  CAPTURE(n);
  const Played first = play(*p.piano, notes, 9600);
  p->reset();
  (void)play(*p.piano, notes, n);
  REQUIRE(p->in_blocks());
  p->clear();
  CHECK(p->in_blocks());
  CHECK(p->energy() == 0.0);
  const Played silence = play(*p.piano, {}, 325);
  CHECK(std::all_of(silence.board[0].begin(), silence.board[0].end(), [](double x) { return x == 0.0; }));
  // Both stilled at the same sample, both struck in the same tick.
  (void)play(*plain.piano, notes, n);
  plain->clear();
  p->reset(), (void)play(*p.piano, notes, n), p->clear();
  const std::vector<Event> soon{note_on(3, 60, 90), note_on(5, 48, 60)};
  const Played c = play(*plain.piano, soon, 3200), d = play(*p.piano, soon, 3200);
  CHECK(d.in_blocks == 3200);
  CHECK(apart(d.board[0], c.board[0]) < 1e-10);
  p->reset();
  const Played again = play(*p.piano, notes, 9600);
  CHECK((again.out[0] == first.out[0]));
  CHECK((again.out[1] == first.out[1]));
  if (!kFull || n != 9600) return;
  plain->reset(), (void)play(*plain.piano, notes, 9600);
  (void)play(*plain.piano, {}, 480000), (void)play(*p.piano, {}, 480000);
  REQUIRE(plain->asleep());
  REQUIRE(p->asleep());
  CHECK_FALSE(p->in_blocks());
  const Played e = play(*plain.piano, notes, 9600), f = play(*p.piano, notes, 9600);
  CHECK_FALSE(p->asleep());
  CHECK(f.in_blocks == 9600 - 96);  // from the buffer of 32 samples on in which it was woken
  CHECK(apart(f.board[0], e.board[0]) < 1e-10);
}

/// Samples in which nothing moves are passed over (ClusterBlocks::stay_at_rest): wherever in a control tick a
/// piano is stilled, its blocks then stand as if they had made every sample since the tick, and the notes
/// after it have the same bits, under dampers that lie as under a half pedal. (A piano that a note wakes goes
/// the same way.)
TEST_CASE("Samples of a piano at rest need not be made", "[blocks][piano]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of({48, 60}));
  OwnedPiano passed(spec), made(spec);
  PianoBlocks& blocks = (*made.piano).*reveal(PianoBlocksMember{});
  const int half = GENERATE(0, 60);
  for (int n = 0; n < bdsm::kControlPeriod; n += kFull ? 1 : 5) {
    CAPTURE(half, n);
    for (OwnedPiano* const p : {&passed, &made}) {
      (*p)->reset();
      (void)play(*p->piano, {pedal(0, half), note_on(0, 60, 100)}, 640 + n);
      (*p)->clear();
    }
    // The other one's blocks are entered once more, and make them.
    REQUIRE(blocks.enter());
    blocks.run(n, [](int) noexcept {});
    REQUIRE(blocks.position() == n % PianoBlocks::kBlock);
    const std::vector<Event> notes{note_on(0, 60, 90), note_on(7, 48, 60), note_off(300, 60), pedal(320, 0)};
    const Played a = play(*passed.piano, notes, 960), b = play(*made.piano, notes, 960);
    CHECK(a.in_blocks == 960);
    CHECK(b.in_blocks == 960);
    for (int j = 0; j < 2; ++j) {
      CHECK((a.board[j] == b.board[j]));
      CHECK((a.out[j] == b.out[j]));
    }
  }
}

/// enter_blocks(), which the engine asks for before it hands a new piano to the audio thread: the first
/// sample then finds the blocks begun, and the bits are those of a piano that goes in with it, a new one or
/// one that has been reset. Notes, a half pedal and stronger dampers that come between the two count from the
/// first block on. It goes in only where a control tick begins, awake, and with blocks; else nothing changes.
TEST_CASE("A piano may go in blocks before its first sample", "[blocks][piano]") {
  const bool reset = GENERATE(false, true);
  const double strength = GENERATE(1.0, 1.7);
  CAPTURE(reset, strength);
  const bdsm::PianoSpec spec = with_blocks(piano_of(kKeys));
  OwnedPiano early(spec), late(spec);
  if (reset)
    for (OwnedPiano* const p : {&early, &late})
      (void)play(*p->piano, {pedal(0, 60), note_on(100, 60, 100)}, 1000), (*p)->reset();
  CHECK_FALSE(early->in_blocks());
  REQUIRE(early->enter_blocks());
  CHECK(early->in_blocks());
  CHECK(early->enter_blocks());  // it is there
  CHECK(early->energy() == 0.0);
  REQUIRE(early->set_damper_strength(strength));
  REQUIRE(late->set_damper_strength(strength));

  const std::vector<Event> notes{pedal(0, 60),       note_on(0, 60, 100), note_on(0, 48, 40),
                                 note_off(2000, 60), pedal(2400, 0),      note_on(3000, 60, 90)};
  const int n = kFull ? 24000 : 4800;
  const Played a = play(*early.piano, notes, n), b = play(*late.piano, notes, n);
  CHECK(a.in_blocks == n);
  CHECK(b.in_blocks == n);
  for (int j = 0; j < 2; ++j) {
    CHECK((a.board[j] == b.board[j]));
    CHECK((a.out[j] == b.out[j]));
  }

  (void)play(*early.piano, {}, 5);  // into a tick
  early->leave_blocks();
  CHECK_FALSE(early->enter_blocks());
  CHECK_FALSE(early->in_blocks());
  (void)play(*early.piano, {}, 64);
  CHECK(early->in_blocks());
  OwnedPiano plain(piano_of(kKeys));
  CHECK_FALSE(plain->enter_blocks());
}

/// The same reset under a half pedal, with the strings in blocks and one under way: the dampers come back at
/// full strength, in the blocks' tables as well, and the piano gives a new one's bits. (Found by a review on
/// 2026-12-25: the tables kept the half strength.)
TEST_CASE("A reset under a half pedal leaves nothing behind in the blocks", "[blocks][piano]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of({48, 60}));
  OwnedPiano used(spec), fresh(spec);
  (void)play(*used.piano, {pedal(0, 60), note_on(100, 60, 100), note_off(4000, 60)}, 24000);
  REQUIRE(used->in_blocks());
  REQUIRE(used->dampers().engagement(0) > 0.1);
  REQUIRE(used->dampers().engagement(0) < 0.9);
  used->reset();
  // The note comes at once: the first stay in blocks is then the one that hears its damper.
  const std::vector<Event> notes{note_on(0, 60, 100), note_off(400, 60)};
  const int n = kFull ? 24000 : 6400;
  const Played a = play(*used.piano, notes, n), b = play(*fresh.piano, notes, n);
  CHECK(b.in_blocks > 0);
  CHECK((a.board[0] == b.board[0]));
  CHECK((a.board[1] == b.board[1]));
}

/// The same with a hammer in the air, before, in and behind its contact: the strings of its key then stand in
/// the middle of a block of their own that nobody closes any more. The next blow on that key, inside a block
/// and on strings that ring along under their damper, must find the damper on them in the samples before it,
/// and the piano gives a new one's bits. (Found by the pools session on 2026-12-25, by playing a performance
/// twice: the damper was refused, because the table was still at the block from before the reset.)
TEST_CASE("A reset with a hammer in the air leaves nothing behind in the blocks", "[blocks][piano]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of({48, 60}));
  OwnedPiano used(spec), fresh(spec);
  const int in_the_air = GENERATE(5, 40, 150);  // samples since the blow
  const bool sound_off = GENERATE(false, true);
  CAPTURE(in_the_air, sound_off);
  (void)play(*used.piano, {note_on(103, 60, 100)}, 103 + in_the_air);
  REQUIRE(used->in_flight(used->key_of(60)));
  if (sound_off) used->clear();
  used->reset();
  const std::vector<Event> notes{note_on(0, 48, 110), note_on(1609, 60, 100), note_off(2400, 60)};
  const int n = kFull ? 6400 : 2400;
  const Played a = play(*used.piano, notes, n), b = play(*fresh.piano, notes, n);
  CHECK(b.in_blocks == n);
  CHECK((a.board[0] == b.board[0]));
  CHECK((a.board[1] == b.board[1]));
}

/// clear() and reset() bring back a piano whose motion is no longer made of numbers (piano.hpp promises it),
/// from blocks as well, whose tables have places behind the last partial that nobody would think of. (Found
/// by a review on 2026-12-25.)
TEST_CASE("A piano in blocks is healed of a state that is no number", "[blocks][piano]") {
  const bool reset = GENERATE(false, true);
  OwnedPiano p(with_blocks(piano_of({48, 60})));
  const std::vector<Event> note{note_on(0, 60, 100)};
  (void)play(*p.piano, note, 9600);
  p->leave_blocks();
  auto& bank = const_cast<bdsm::ModalBank<double>&>(p->string(p->key_of(60), 0, 0).bank());
  bank.set_state(0, std::nan(""), 0.0);
  (void)play(*p.piano, {}, 64);
  REQUIRE(p->in_blocks());
  REQUIRE(std::isnan(p->energy()));
  reset ? p->reset() : p->clear();
  CHECK(p->energy() == 0.0);
  const Played again = play(*p.piano, note, 9600);
  CHECK(again.in_blocks > 0);
  CHECK(std::all_of(again.board[0].begin(), again.board[0].end(), [](double x) { return std::isfinite(x); }));
  CHECK(p->energy() > 0.0);
}

/// A piano that is built again, in blocks or without, leaves the memory of the first time alone, whatever is
/// asked of it: that memory may be gone. (A pattern stands in it here. On 2026-12-25 a clear() wrote into
/// it, and solver_failures() read there.)
TEST_CASE("A piano that is built again does not touch its old memory", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of({48, 60});
  const bool in_blocks = GENERATE(false, true);
  constexpr std::byte pattern{0xA5};
  std::vector<std::byte> old(bdsm::Piano<double>::required_bytes(with_blocks(spec)) + 256);
  bdsm::SubArena before(old);
  bdsm::HeapArena now(bdsm::Piano<double>::required_bytes(with_blocks(spec)));
  auto piano = std::make_unique<bdsm::Piano<double>>();
  REQUIRE(piano->init(before, with_blocks(spec)) == Status::ok);
  (void)play(*piano, {note_on(3, 60, 100)}, 100);
  std::fill(old.begin(), old.end(), pattern);
  REQUIRE(piano->init(now, in_blocks ? with_blocks(spec) : spec) == Status::ok);
  CHECK(piano->solver_failures() == 0);
  (void)play(*piano, {note_on(3, 48, 90)}, 700);
  piano->clear();
  piano->reset();
  (void)play(*piano, {note_on(3, 60, 90)}, 700);
  piano->leave_blocks();
  CHECK(std::all_of(old.begin(), old.end(), [=](std::byte b) { return b == pattern; }));
}

/// Below 44.1 kHz not every damper keeps its touches. Such a piano is built all the same and goes sample by
/// sample, with the bits of one that was not asked for blocks.
TEST_CASE("A piano whose dampers reach the bridge goes without blocks", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of({}, 22050.0);
  OwnedPiano plain(spec), asked(with_blocks(spec));
  CHECK_FALSE(asked->blocks_ready());
  const Played a = play(*plain.piano, music(), 3200), b = play(*asked.piano, music(), 3200);
  CHECK(b.in_blocks == 0);
  CHECK((a.board[0] == b.board[0]));
}
