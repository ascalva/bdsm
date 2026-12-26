// -- Tests / Local touch: what pushes a string stays in it for the sample in which it acts (ADR-0016) -------
// OBJECT:    the added partial: its pole (string_modes.hpp), its weights and the test which ports keep their
//            touches (cb_string.hpp), the levers of a string in small steps (substep.hpp), on the piano's
//            keys.
// INVARIANT: what the overview of cb_string.hpp says under "The added partial".
// ENFORCED:  test: this file, in the default test run.
// SEE:       ADR-0016 7 (its tests L1 to L8; here L1, L2 and the damper's half of L5, the string's part of
// it);
//            test_piano_physics.py and test_piano.cpp (sound, energy and the whole instrument).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "t21/records.hpp"

namespace {

/// What is left of a unit push at interior port i that the end feels in the same sample, on the sample's
/// mean: the string's own number for one step a sample, the mean of the levers less psi for more.
double share_left(const bdsm::CBString<double>& s, int i) {
  const int K = s.added_steps();
  if (K == 1) return std::fabs(s.bank().Y0(s.beta_port(), i) / s.bank().step() - s.psi(i));
  double lever[bdsm::CBString<double>::kMaxSteps];
  s.levers(i, K, lever);
  double mean = 0.0;
  for (int j = 0; j < K; ++j) mean += lever[j] / K;
  return std::fabs(mean - s.psi(i));
}

/// The factor a damper's weights carry for the trapezoidal rule, at the added partial.
double loss_factor(const bdsm::CBString<double>& s) {
  const int last = s.bank().modes() - 1;
  const double x = 0.5 * s.bank().step() * std::sqrt(s.bank().stiffness(last) / s.bank().mass(last));
  return std::sqrt(1.0 + x * x);
}

/// The piano's default keys at rate fs.
std::unique_ptr<bdsm::PianoSpec> keys_at(double fs) {
  return std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(fs));
}

}  // namespace

// Claim: a string's bank holds the partials it keeps and one more, the first it leaves out, at most at 0.42
// of the bridge's rate, which dies by 60 dB in 2 ms, or not at all on a string that loses nothing. Method:
// the strings of all 88 keys at four rates, against the closed forms.
TEST_CASE("the added partial lies above the string's own and dies within two milliseconds",
          "[strings][local]") {
  for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
    const auto spec = keys_at(fs);
    for (const bdsm::PianoKeySpec& key : spec->keys) {
      const bdsm::StringPhysics s = bdsm::StringKey<double>::polarized(key.key, 0, 0);
      const int n = bdsm::string_mode_count(s, fs);
      REQUIRE(bdsm::string_bank_modes(s, fs) == n + 1);
      const bdsm::StringPole p =
          bdsm::string_added_pole(bdsm::string_mode_freq(s, n + 1), bdsm::string_mode_decay(s, n + 1), fs);
      CHECK(p.freq_hz > bdsm::string_mode_freq(s, n));
      CHECK(p.freq_hz <= 0.42 * fs);
      CHECK(std::fabs(std::exp(-0.002 * p.decay_per_s) - 1e-3) < 1e-12);
    }
  }
  CHECK(bdsm::string_added_pole(1000.0, 0.0, 48000.0).decay_per_s == 0.0);
}

// Claim (ADR-0016 L1): no hammer and no damper of the piano reaches the bridge in the sample in which it
// pushes, at any of the four rates and on strings tuned up to 300 cents up or down; the added partial's
// weight is at most 1.5 at a hammer and 3 at a damper (less its factor), and no string gives way more than a
// tenth too far. Method: every string of every key, built as the keys build theirs, in the small steps the
// table gives the key.
TEST_CASE("no touch of the piano reaches the bridge in its own sample", "[strings][local][L1]") {
  double worst_share = 0.0, worst_push = 0.0, worst_loss = 0.0, worst_give = 0.0;
  int strings = 0;
  for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
    const auto spec = keys_at(fs);
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) {
      const bdsm::StringKeySpec& key = spec->keys[k].key;
      const int steps = std::max(key.substeps, 1);
      for (const double cents : {-300.0, 0.0, 300.0}) {
        const bdsm::StringPhysics s =
            bdsm::string_detuned(bdsm::StringKey<double>::polarized(key, 0, 0), cents);
        const int modes = bdsm::string_bank_modes(s, fs);
        const int ports = key.damper.has_damper ? 2 : 1;
        bdsm::HeapArena arena(bdsm::CBString<double>::required_bytes(modes, ports));
        bdsm::CBString<double> str;
        REQUIRE(str.init(arena, modes, ports, steps * fs) == bdsm::Status::ok);
        const double at[2] = {key.hammer.strike_position, key.damper.position};
        INFO("key " << k + bdsm::PianoSpec::kLowestNote << " at " << fs << " Hz, " << cents << " cents, "
                    << steps << " steps");
        REQUIRE(bdsm::configure_cb_string(str, s,
                                          std::span<const double>(at, static_cast<std::size_t>(ports)),
                                          fs) == bdsm::Status::ok);
        REQUIRE(bdsm::set_span_port(str, s, 0, key.hammer.strike_position, key.hammer.width_m) ==
                bdsm::Status::ok);
        if (ports == 2) REQUIRE(bdsm::configure_damper(str, s, 1, key.damper, 10.0) == bdsm::Status::ok);
        CHECK(str.added_steps() == steps);
        CHECK(str.keeps(0));
        if (ports == 2) CHECK(str.keeps(1));
        for (int i = 0; i < ports; ++i) worst_share = std::max(worst_share, share_left(str, i));
        worst_push = std::max(worst_push, std::fabs(str.bank().weight(0, modes - 1)));
        if (ports == 2)
          worst_loss = std::max(worst_loss, std::fabs(str.bank().weight(1, modes - 1)) / loss_factor(str));
        const double h = 0.5 * key.hammer.width_m / s.length_m;
        worst_give = std::max(worst_give, str.give(0) / bdsm::string_give(s, key.hammer.strike_position, h));
        ++strings;
      }
    }
  }
  INFO(strings << " strings: share left " << worst_share << ", weight at a hammer " << worst_push
               << ", at a damper " << worst_loss << ", give " << worst_give);
  CHECK(worst_share < 1e-14);
  CHECK(worst_push <= 1.5);
  CHECK(worst_loss <= 3.0);
  CHECK(worst_give <= 1.1);
  CHECK(worst_push > 0.4);  // the correction is not nothing
}

// Claim (ADR-0016 6): a point close to the bridge does not keep its touches: the added partial does not act
// on it, and the string is there the string without one. Method: A0, C4 and C8 with a point 5 mm from the
// bridge (on A0 from where its winding ends) and one at an eighth, beside the same strings without the added
// partial.
TEST_CASE("a touch close to the bridge is solved with it, as before", "[strings][local]") {
  const double fs = 48000.0;
  const auto spec = keys_at(fs);
  for (const int note : {21, 60, 108}) {
    INFO("note " << note);
    const bdsm::StringPhysics s =
        bdsm::StringKey<double>::polarized(spec->keys[note - bdsm::PianoSpec::kLowestNote].key, 0, 0);
    const double at[2] = {1.0 - (s.bare_bridge_m + 0.005) / s.length_m, 0.125};
    const int modes = bdsm::string_bank_modes(s, fs);
    bdsm::HeapArena arena(2 * bdsm::CBString<double>::required_bytes(modes, 2));
    bdsm::CBString<double> with, without;
    REQUIRE(with.init(arena, modes, 2, fs) == bdsm::Status::ok);
    REQUIRE(without.init(arena, modes - 1, 2, fs) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_cb_string(with, s, at, fs) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_cb_string(without, s, at, fs) == bdsm::Status::ok);
    CHECK(without.added_steps() == 0);
    CHECK_FALSE(with.keeps(0));
    CHECK(with.keeps(1));
    CHECK(with.bank().weight(0, modes - 1) == 0.0);
    CHECK(with.G(0) == without.G(0));
    CHECK(with.G(1) == 0.0);
    CHECK(without.G(1) != 0.0);
  }
}

// Claim (ADR-0016 L5, the string's part): a damper changes its string's modes and nothing at the bridge: the
// string's impedance there is the same, bit for bit, whatever the damper's coefficient. Method: C4 with its
// damper at rest, half lifted and lifted; and a string without the added partial, whose impedance does move.
TEST_CASE("a damper leaves what the bridge feels of its string as it is", "[strings][local][L5]") {
  const double fs = 48000.0;
  const auto spec = keys_at(fs);
  const bdsm::StringKeySpec& key = spec->keys[60 - bdsm::PianoSpec::kLowestNote].key;
  const bdsm::StringPhysics s = bdsm::StringKey<double>::polarized(key, 0, 0);
  for (const bool added : {true, false}) {
    const int modes = added ? bdsm::string_bank_modes(s, fs) : bdsm::string_mode_count(s, fs);
    bdsm::HeapArena arena(bdsm::CBString<double>::required_bytes(modes, 2));
    bdsm::CBString<double> str;
    REQUIRE(str.init(arena, modes, 2, fs) == bdsm::Status::ok);
    const double at[2] = {key.hammer.strike_position, key.damper.position};
    REQUIRE(bdsm::configure_cb_string(str, s, at, fs) == bdsm::Status::ok);
    REQUIRE(bdsm::configure_damper(str, s, 1, key.damper, 0.0) == bdsm::Status::ok);
    const double lifted = str.Z();
    int same = 0;
    for (const double c : {40.0, 7.5, 1e4, 0.0}) {
      REQUIRE(str.set_dashpot(c) == bdsm::Status::ok);
      same += str.Z() == lifted ? 1 : 0;
      if (added) CHECK(str.G(0) == 0.0);
    }
    CHECK(same == (added ? 4 : 1));
  }
}

// Claim (ADR-0016 L5): the bridge's matrix stands still while the pedal moves. Method: a chord on keys of
// both kinds, high and low, held while the pedal goes down and up in small steps and the keys are let go; the
// host's rows' impedances and its solved matrix after every tick against those at the start, bit for bit.
TEST_CASE("the bridge's matrix stands still while the dampers move", "[piano][local][L5]") {
  const auto spec = keys_at(48000.0);
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) spec->keys[k].present = k % 9 == 3;
  spec->sleep = false;
  spec->blocks = false;  // the claim is about the cluster's own step
  bdsm::HeapArena arena(bdsm::Piano<double>::required_bytes(*spec));
  auto piano = std::make_unique<bdsm::Piano<double>>();
  REQUIRE(piano->init(arena, *spec) == bdsm::Status::ok);
  const bdsm::Cluster<double>& c = piano->cluster();
  const auto matrix = [&c] {
    std::vector<double> m;
    for (int a = 0; a < c.host_ports(); ++a) {
      m.push_back(c.host_Z(a));
      for (int b = 0; b < c.host_ports(); ++b) m.push_back(c.host_MY(a, b));
    }
    return m;
  };
  const std::vector<double> before = matrix();
  const std::uint64_t commits = piano->dampers().commits();
  float out[2][32];
  int moved = 0;
  for (int tick = 0; tick < 600; ++tick) {
    bdsm::TimedMidi m;
    m.size = 3;
    const int value = tick < 300 ? tick * 127 / 300 : (600 - tick) * 127 / 300;
    m.bytes[0] = 0xB0;
    m.bytes[1] = 64;
    m.bytes[2] = static_cast<std::uint8_t>(value);
    if (tick == 20) m.bytes[0] = 0x90, m.bytes[1] = 60, m.bytes[2] = 100;
    piano->process(&m, 1, out[0], out[1], 32);
    moved += matrix() == before ? 0 : 1;
  }
  CHECK(piano->dampers().commits() > commits + 1000);
  CHECK(moved == 0);
}

// Claim (ADR-0016 L2): a second pass with the bridge's true motion changes no force. A key in small steps
// solves its contacts once, before the bridge (SubstepGroup::one_pass), as if the string's end went on at the
// last sample's speed. Method: the same key twice, once as it is and once with the explicit reference, which
// asks the contact laws at the solved motion and runs the small steps again from there. C4 with its damper
// on, C6 and C8, struck at 6 m/s and once more in the contact, on a board so light that the end's speed
// changes fast. Every force of every small step for 60 ms, within 1e-9 of the largest (measured: 2.4e-13 at
// most); one run a sample against two.
TEST_CASE("a second pass with the bridge's true motion changes no force", "[strings][local][L2]") {
  for (const int note : {60, 84, 108}) {
    INFO("note " << note);
    bdsm::StringKeySpec spec = bdsm::default_piano_key(note, 48000.0);
    spec.unison = 3;
    spec.substeps = bdsm::substep_count(note, 48000.0) > 1 ? bdsm::substep_count(note, 48000.0) : 2;
    if (note == 60) spec.damper = bdsm::default_piano_damper(note);
    std::unique_ptr<bdsm::HeapArena> arena[2];
    std::unique_ptr<bdsm::StringKey<double>> key[2];
    for (int i = 0; i < 2; ++i) {
      arena[i] = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
      key[i] = std::make_unique<bdsm::StringKey<double>>();
      REQUIRE(key[i]->init(*arena[i], spec) == bdsm::Status::ok);
    }
    key[1]->substep_group().set_explicit_reference(true);
    const bdsm::SubstepGroup<double>* g[2] = {&key[0]->cluster().substep_group(0),
                                              &key[1]->cluster().substep_group(0)};
    CHECK(g[0]->one_pass());
    CHECK_FALSE(g[1]->one_pass());
    double peak = 0.0, worst = 0.0;
    float y = 0.0F;
    for (int n = 0; n < 2880; ++n) {
      if (n == 0 || n == 20)
        for (const auto& k : key) REQUIRE(k->strike(n == 0 ? 6.0 : 2.0));
      for (const auto& k : key) k->process(&y, 1);
      if (!g[0]->last_active()) continue;
      for (int c = 0; c < 3; ++c)
        for (int j = 0; j < spec.substeps; ++j) {
          const double f = g[0]->run_contact(c).F[j];
          peak = std::max(peak, f);
          worst = std::max(worst, std::fabs(f - g[1]->run_contact(c).F[j]));
        }
    }
    INFO("largest force " << peak << " N, largest difference " << worst << " N");
    CHECK(peak > 20.0);
    CHECK(worst <= 1e-9 * peak);
    CHECK(g[0]->max_runs() == 1);
    CHECK(g[0]->runs() == g[0]->active_steps());
    CHECK(key[0]->newton_failures() == 0);
  }
}

// Claim (ADR-0016 L2): the contacts do not feel the bridge's motion of their own sample. So a key in small
// steps is through after one run, however hard it is struck and whatever sounds beside it, and the contacts
// of two keys at the host's rate have nothing to do with each other. Method: ten keys of the piano, high and
// low, struck together at 6 m/s and once more while they ring, the pedal down and then up; the most runs any
// key took in a sample, and the admittance between the contacts of different hammers.
TEST_CASE("a key is solved by itself, in one run", "[piano][local][L2]") {
  const auto spec = keys_at(48000.0);
  const std::vector<int> notes = {24, 36, 48, 59, 60, 72, 84, 96, 102, 104, 107};
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    spec->keys[k].present =
        std::find(notes.begin(), notes.end(), k + bdsm::PianoSpec::kLowestNote) != notes.end();
  spec->sleep = false;
  spec->blocks = false;  // the claim is about the cluster's own step
  bdsm::HeapArena arena(bdsm::Piano<double>::required_bytes(*spec));
  auto piano = std::make_unique<bdsm::Piano<double>>();
  REQUIRE(piano->init(arena, *spec) == bdsm::Status::ok);
  std::vector<bdsm::TimedMidi> chord;
  const auto add = [&chord](int offset, int status, int data, int value) {
    bdsm::TimedMidi m;
    m.offset = offset;
    m.size = 3;
    m.bytes[0] = static_cast<std::uint8_t>(status);
    m.bytes[1] = static_cast<std::uint8_t>(data);
    m.bytes[2] = static_cast<std::uint8_t>(value);
    chord.push_back(m);
  };
  add(0, 0xB0, 64, 127);
  for (const int n : notes) add(1, 0x90, n, 127);
  for (const int n : notes) add(1500, 0x90, n, 127);
  add(2600, 0xB0, 64, 0);
  std::vector<float> out[2] = {std::vector<float>(4800), std::vector<float>(4800)};
  piano->process(chord.data(), static_cast<int>(chord.size()), out[0].data(), out[1].data(), 4800);
  const bdsm::Cluster<double>& c = piano->cluster();
  int groups = 0;
  for (int g = 0; g < c.substep_groups(); ++g) {
    CHECK(c.substep_group(g).active_steps() > 20);
    CHECK(c.substep_group(g).max_runs() == 1);
    ++groups;
  }
  CHECK(groups >= 5);
  CHECK(piano->solver_failures() == 0);
  // The host-rate keys' contacts, in key order, a hammer's strings together.
  std::vector<int> hammer;
  for (const int n : notes) {
    const bdsm::StringKeySpec& key = spec->keys[n - bdsm::PianoSpec::kLowestNote].key;
    if (key.substeps == 0) hammer.insert(hammer.end(), static_cast<std::size_t>(key.unison), n);
  }
  REQUIRE(static_cast<int>(hammer.size()) == c.contacts());
  int apart = 0;
  for (int i = 0; i < c.contacts(); ++i)
    for (int j = 0; j < c.contacts(); ++j) {
      const double b = bdsm::ClusterTestAccess::contact_admittance(c, i, j);
      if (hammer[static_cast<std::size_t>(i)] == hammer[static_cast<std::size_t>(j)]) continue;
      ++apart;
      CHECK(b == 0.0);
    }
  CHECK(apart > 10);
}

// Claim (ADR-0016 L2): the contacts of keys at the bridge's rate are solved one hammer at a time, and what
// comes out obeys the laws of all contacts together. Method: eight keys from A0 to E3 on one segment of the
// stand-in board, struck together at 6 m/s and again in the contact, and the same chord on strings without
// the added partial, which is one system. In every sample each contact's force is its law's at the motion
// that all forces together give it (start_compression, free_increment and half_T_b say it); the balance of
// energy; and the Newton iterations, which count a contact at every step of the system it is in: a hammer
// that is through does not wait for the others (8497 against 8959).
TEST_CASE("each hammer is solved by itself", "[strings][local][L2]") {
  std::uint64_t iterations[2] = {};
  for (const bool added : {true, false}) {
    INFO("added partial " << added);
    bdsm::KeyChordSpec cs;
    cs.keys = 8;
    for (int k = 0; k < cs.keys; ++k) {
      cs.key[k] = bdsm::default_piano_key(21 + 4 * k + (k == 7 ? 3 : 0), cs.fs);
      cs.key[k].added_partial = added;
      cs.segment[k] = 3;
    }
    bdsm::HeapArena arena(bdsm::KeyChord<double>::required_bytes(cs));
    auto chord = std::make_unique<bdsm::KeyChord<double>>();
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
    const bdsm::Cluster<double>& c = chord->cluster();
    int pressed = 0, most = 0;
    double worst = 0.0;
    float y = 0.0F;
    for (int n = 0; n < 700; ++n) {
      if (n == 0 || n == 60)
        for (int k = 0; k < cs.keys; ++k) REQUIRE(chord->strike(k, n == 0 ? 6.0 : 2.0));
      chord->process<true>(&y, 1);
      int now = 0;
      for (int i = 0; i < c.contacts(); ++i) {
        const bdsm::ContactState& s = c.contact_state(i);
        if (!s.active) continue;
        ++now;
        const double end = s.start_compression + s.free_increment - s.half_T_b * s.force;
        const double phi = c.contact_law(i).eval(s.start_compression, end, 1.0 / cs.fs).phi;
        worst = std::max(worst, std::fabs(s.force - phi) / std::max(std::fabs(s.force), 1.0));
      }
      pressed += now;
      most = std::max(most, now);
    }
    INFO(pressed << " contacts pressed, " << most << " at once; worst law " << worst << ", balance "
                 << chord->max_balance_error());
    CHECK(most >= 10);
    CHECK(worst < 1e-9);
    CHECK(chord->max_balance_error() < 1e-9);
    CHECK(chord->newton_failures() == 0);
    iterations[added ? 0 : 1] = c.newton_iterations();
  }
  INFO("iterations by themselves " << iterations[0] << ", together " << iterations[1]);
  CHECK(iterations[0] < iterations[1]);
}
