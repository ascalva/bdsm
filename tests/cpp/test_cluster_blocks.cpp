// -- Tests / Strings and bridge in blocks (junctions/cluster_blocks.hpp), on pianos -------------------------
// OBJECT:    ClusterBlocks as the piano uses it (PianoSpec::blocks): the calm scenes of ADR-0017's step 5,
//            strings that ring under the pedal, that are held, and that rest under their dampers.
// INVARIANT: what cluster_blocks.hpp states.
// ENFORCED:  test: this file, in the default test run, on a piano of seven keys. The cases tagged [.gate] put
//            all 88 keys through it at every rate; they take minutes and are run by name:
//            test_cluster_blocks "[.gate]".
// SEE:       ADR-0017 9 (LV1, LV2 and LV3, which are here for the calm scenes); exact/gate.hpp (the rule),
//            exact/in_blocks.hpp (the candidate); test_block_strings.cpp, test_block_dampers.cpp and
//            test_board_blocks.cpp (the parts, each by itself).
//
// The blocks round in another order than the step, so no test here can ask for the same bits. What takes
// their place is the gate: from one state both forms go on beside the step with 32 digits, and the blocks may
// not be farther from it than the engine is. The energy balance says beside that that no term is missing, and
// a piano that goes in and out of blocks while it is played has to sound like one that never does.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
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

/// The default piano with these keys only, or with all of them for an empty list.
bdsm::PianoSpec piano_of(const std::vector<int>& notes, double fs = 48000.0) {
  bdsm::PianoSpec spec = bdsm::default_piano_spec(fs);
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
/// The calm scenes: ADR-0017's "ringing, held and resting strings".
std::vector<Scene> calm(const std::vector<int>& keys, double fs) {
  return {ringing(keys, fs), held(keys, fs), resting(keys, fs)};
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
    std::size_t n = decltype(blocks)::fixed_bytes(3, 2, 3, 3);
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

/// A piano that is played, its strings in blocks or not, and what it gives: the sound of the board at both
/// microphones in double, as the piano records it, and the channels.
struct Played {
  std::vector<double> board[2];
  std::vector<float> out[2];
  int ticks_in_blocks = 0;
};
Played play(bdsm::Piano<double>& piano, const std::vector<Event>& events, int n) {
  constexpr int kTick = bdsm::kControlPeriod;
  Played p;
  for (int j = 0; j < 2; ++j) p.board[j].resize(at(n)), p.out[j].resize(at(n));
  for (int i = 0; i < n; i += kTick) {
    std::vector<bdsm::TimedMidi> midi;
    for (const Event& e : events)
      if (e.at >= i && e.at < i + kTick) {
        bdsm::TimedMidi m;
        m.offset = e.at - i, m.size = 3;
        std::copy(e.bytes.begin(), e.bytes.end(), std::begin(m.bytes));
        midi.push_back(m);
      }
    bdsm::PianoTelemetry t;
    for (int j = 0; j < 2; ++j) t.board[j] = &p.board[j][at(i)];
    piano.process(midi.data(), static_cast<int>(midi.size()), &p.out[0][at(i)], &p.out[1][at(i)], kTick, &t);
    p.ticks_in_blocks += piano.in_blocks() ? 1 : 0;
  }
  return p;
}
/// Notes struck, held, let go and struck again, the pedal down and up, with calm stretches in between.
std::vector<Event> music() {
  std::vector<Event> e{note_on(100, 60, 100), note_on(117, 67, 70), note_off(9000, 60)};
  append(e, {note_on(14005, 60, 40), pedal(20000, 127), note_on(24011, 36, 110), note_off(26000, 36)});
  append(e, {note_off(30000, 67), note_on(36001, 88, 90), note_on(36500, 108, 90), pedal(47000, 0)});
  append(e, {note_on(52000, 48, 64), note_off(52100, 48)});
  return e;
}
/// The largest difference of two recordings over the largest value of the second one.
double apart(const std::vector<double>& a, const std::vector<double>& b) {
  double off = 0.0, most = 0.0;
  for (std::size_t i = 0; i < a.size(); ++i)
    off = std::max(off, std::fabs(a[i] - b[i])), most = std::max(most, std::fabs(b[i]));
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
/// the engine. (Measured on 2026-12-25, whole piano, 48 kHz: 0.3 to 0.6 of its distance for the bridge, 0.1
/// for the microphones, 0.2 to 0.5 for the state.)
TEST_CASE("Strings in blocks pass the gate", "[blocks][gate]") {
  Rule rule;
  if (!kFull) rule.starts = 2;
  const bdsm::PianoSpec spec = piano_of(kKeys);
  for (Scene& scene : calm(kKeys, 48000.0)) {
    if (!kFull) scene.length = 96;
    InBlocks blocks(spec);
    const Verdict v = run_gate(scene, spec, blocks, rule);
    INFO(v.text());
    CHECK(v.result == Result::passed);
  }
}

/// The same with the motion handed back and taken over again at every control tick.
TEST_CASE("Strings in blocks pass the gate, in and out at every tick", "[blocks][gate]") {
  if (!kFull) SKIP("two more minutes of 32 digits, too long for this build");
  const bdsm::PianoSpec spec = piano_of(kKeys);
  const Scene scene = held(kKeys, 48000.0);
  InBlocks blocks(spec, bdsm::kControlPeriod);
  const Verdict v = run_gate(scene, spec, blocks);
  INFO(v.text());
  CHECK(v.result == Result::passed);
}

/// The whole piano at every rate, with the numbers printed. Hidden: some ten minutes.
TEST_CASE("The whole piano in blocks passes the gate", "[.gate]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const bdsm::PianoSpec spec = piano_of({}, fs);
  for (const Scene& scene : calm(all_keys(), fs)) {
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

// ===========================================================================================================
// LV3: the energy
// ===========================================================================================================

/// What strings and board hold falls by what partials, felts and board lose, over each block, and string by
/// string in each of its samples; what the strings push one by one is what the bridge was solved with; and
/// the audit's state, taken sample by sample, is the tail's. (ADR-0017 asks for 1e-9 in the balance. Measured
/// on 2026-12-25 on the whole piano: 6e-15 over a block, 8e-15 in a string's sample, 4e-14 for the pushes,
/// 1e-13 between the states. The bounds here leave room for other machines' rounding.)
TEST_CASE("Audited blocks close their energy balance", "[blocks][audit]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of(kKeys));
  for (const Scene& scene : calm(kKeys, 48000.0)) {
    INFO(scene.name);
    Player player(spec);
    REQUIRE(player.ready());
    play_lead(player, scene, 1);
    PianoBlocks& blocks = blocks_of(player);
    blocks.leave();  // the lead may have ended in blocks
    REQUIRE(blocks.enter());
    double first = 0.0, lost = 0.0;
    for (int i = 0; i < (kFull ? 300 : 20); ++i) {
      blocks.run<true>([](int) noexcept {});
      const bdsm::ClusterBlockAudit& a = blocks.last_audit();
      if (i == 0) first = a.before;
      lost += a.dissipated;
      CHECK(a.error() < 1e-12);
      CHECK(a.sample_error < 1e-12);
      CHECK(a.push_error < 1e-11);
      CHECK(a.apart < 1e-11);
      CHECK(a.dissipated > 0.0);
      CHECK((a.damper_dissipated > 0.0) == (scene.name.starts_with("ringing") == false));
      // A block without an audit in between changes nothing of the next one's books.
      if (i % 5 == 4) blocks.run([](int) noexcept {});
      if (i % 5 == 4) lost += a.after - blocks.energy();
    }
    CHECK(std::fabs(first - lost - blocks.energy()) < 1e-12 * first);
  }
}

/// Whoever asks for the energy between two blocks, or has one of them audited, changes no bit of what
/// follows.
TEST_CASE("Asking and auditing change no bit", "[blocks][audit]") {
  const bdsm::PianoSpec spec = with_blocks(piano_of(kKeys));
  Player a(spec), b(spec);
  const Scene scene = held(kKeys, 48000.0);
  std::vector<double> speeds[2];
  for (Player* p : {&a, &b}) {
    play_lead(*p, scene, 2);
    PianoBlocks& blocks = blocks_of(*p);
    blocks.leave();
    REQUIRE(blocks.enter());
    const auto keep = [&](int) noexcept {
      for (int r = 0; r < blocks.rows(); ++r) speeds[p == &b].push_back(blocks.row_speed(r));
    };
    for (int i = 0; i < 40; ++i) {
      if (p == &b && i % 3 == 1) CHECK(blocks.energy() > 0.0);
      p == &b&& i % 5 == 2 ? blocks.run<true>(keep) : blocks.run(keep);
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
  blocks.leave();
  REQUIRE(blocks.enter());
  const auto& body = blocks.body();
  std::vector<dd> sum;
  double most = 0.0;
  for (int r = 0; r < blocks.rows(); ++r) sum.emplace_back(blocks.row_speed(r));
  for (int i = 0; i < (kFull ? 30000 : 300); ++i)
    blocks.run([&](int) noexcept {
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
  if (blocks.inside()) blocks.leave();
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
  // 1. 60 blocks: the rows' speeds and the strings' forces on them, sample by sample.
  double off = 0.0, most = 0.0, force_off = 0.0, force_most = 0.0;
  for (int i = 0; i < 60; ++i)
    b.blocks.run([&](int) noexcept {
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
    });
  INFO("speeds apart by " << off << " of " << most << ", forces by " << force_off << " of " << force_most);
  CHECK(off < 1e-12 * most);
  CHECK(force_off < 1e-12 * force_most);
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

/// What blocks cannot take is refused at plan time, and then nothing is ready; a hammer on its way keeps the
/// motion where it is.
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
  SECTION("a hammer in flight") {
    SmallCluster c;
    REQUIRE(c.in_blocks() == Status::ok);
    c.near.bank.set_state(0, 0.0, 0.5);
    CHECK_FALSE(c.blocks.enter());
    CHECK_FALSE(c.blocks.inside());
    c.near.bank.set_state(0, 0.0, 0.0);
    CHECK(c.blocks.enter());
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

/// The same music on a piano that goes in blocks wherever it can and on one that never does. Every strike and
/// every damper after a calm stretch starts from what the blocks have left. (Measured on 2026-12-25: 2e-11 of
/// the loudest sample.)
TEST_CASE("A piano that goes in blocks sounds like one that does not", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  CHECK_FALSE(plain->blocks_ready());
  REQUIRE(blocks->blocks_ready());
  const int n = kFull ? 64000 : 16000;
  const Played a = play(*plain.piano, music(), n), b = play(*blocks.piano, music(), n);
  CHECK(a.ticks_in_blocks == 0);
  CHECK(b.ticks_in_blocks > n / bdsm::kControlPeriod / 3);
  for (int j = 0; j < 2; ++j) {
    INFO("microphone " << j << ": " << apart(b.board[j], a.board[j]));
    CHECK(apart(b.board[j], a.board[j]) < 1e-10);
  }
}

/// What a client reads of a piano in blocks is the present motion, not the one that the cluster was left
/// with.
TEST_CASE("A piano in blocks tells its energy, and hands its motion back when asked", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of(kKeys);
  OwnedPiano plain(spec), blocks(with_blocks(spec));
  const std::vector<Event> chord_only{note_on(100, 60, 100), note_on(117, 67, 70)};
  (void)play(*plain.piano, chord_only, 9600), (void)play(*blocks.piano, chord_only, 9600);
  REQUIRE(blocks->in_blocks());
  const double whole = plain->energy();
  const int c4 = blocks->key_of(60);
  CHECK(std::fabs(blocks->energy() - whole) < 1e-12 * whole);
  CHECK(std::fabs(blocks->key_energy(c4) - plain->key_energy(c4)) < 1e-12 * whole);
  blocks->leave_blocks();
  CHECK_FALSE(blocks->in_blocks());
  CHECK(std::fabs(blocks->energy() - whole) < 1e-12 * whole);
  CHECK(std::fabs(blocks->string(c4, 0, 0).flow_end(0) - plain->string(c4, 0, 0).flow_end(0)) < 1e-12);
  // It goes on as if nobody had asked.
  const Played a = play(*plain.piano, {}, 640), b = play(*blocks.piano, {}, 640);
  CHECK(b.ticks_in_blocks == 20);
  CHECK(apart(b.board[0], a.board[0]) < 1e-10);
}

/// clear() and reset() in the middle of a block's stretch; after a reset the same notes give the same bits.
/// And a piano in blocks falls asleep and wakes like any other.
TEST_CASE("A piano in blocks is stilled, reset, put to sleep and woken", "[blocks][piano]") {
  OwnedPiano p(with_blocks(piano_of(kKeys)));
  const std::vector<Event> notes{note_on(100, 60, 100), note_off(4000, 60)};
  const Played first = play(*p.piano, notes, 9600);
  REQUIRE(p->in_blocks());
  p->clear();
  CHECK_FALSE(p->in_blocks());
  CHECK(p->energy() == 0.0);
  const Played silence = play(*p.piano, {}, 320);
  CHECK(std::all_of(silence.board[0].begin(), silence.board[0].end(), [](double x) { return x == 0.0; }));
  (void)play(*p.piano, notes, 9600);
  p->reset();
  const Played again = play(*p.piano, notes, 9600);
  CHECK((again.out[0] == first.out[0]));
  CHECK((again.out[1] == first.out[1]));
  if (!kFull) return;
  (void)play(*p.piano, {}, 480000);
  CHECK(p->asleep());
  CHECK_FALSE(p->in_blocks());
  (void)play(*p.piano, notes, 9600);
  CHECK_FALSE(p->asleep());
  CHECK(p->in_blocks());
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
  CHECK(b.ticks_in_blocks > 0);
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
  CHECK(again.ticks_in_blocks > 0);
  CHECK(std::all_of(again.board[0].begin(), again.board[0].end(), [](double x) { return std::isfinite(x); }));
  CHECK(p->energy() > 0.0);
}

/// Below 44.1 kHz not every damper keeps its touches. Such a piano is built all the same and goes sample by
/// sample, with the bits of one that was not asked for blocks.
TEST_CASE("A piano whose dampers reach the bridge goes without blocks", "[blocks][piano]") {
  const bdsm::PianoSpec spec = piano_of({}, 22050.0);
  OwnedPiano plain(spec), asked(with_blocks(spec));
  CHECK_FALSE(asked->blocks_ready());
  const Played a = play(*plain.piano, music(), 3200), b = play(*asked.piano, music(), 3200);
  CHECK(b.ticks_in_blocks == 0);
  CHECK((a.board[0] == b.board[0]));
}
