// -- Tests / Bridge pull: how far beside its strings' pitch a key sounds, and a piano tuned for it ----------
// OBJECT:    assemblies/bridge_pull.hpp: bridge_pull, tune_on_board and pitch_weight, on made-up live boards.
// INVARIANT: the pull is worked out here once more from the string's plain numbers and from each mode's mass,
//            damping and stiffness as they are stepped, and then heard: a note is played, and the frequencies
//            of its partials are measured in the sound.
// ENFORCED:  ctest, from this file.
// SEE:       bridge_pull.hpp (the formula); made_live_board.hpp (the boards); ADR-0013 10, TU3 (the same on
//            the real board, which is a study's work and not a test's).

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_pull.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "made_live_board.hpp"

namespace {

using bdsm::BridgePull;
using bdsm::PianoSpec;
using bdsm::Status;
using bdsm::StringKeySpec;
using bdsm::StringPhysics;
/// The piano on a live board, as the plug-in plays it.
using LivePiano = bdsm::Piano<double, bdsm::LiveBodyAhead>;

constexpr double kFs = 48000.0;
constexpr double kPi = std::numbers::pi;
/// The keys of these tests' pianos: with one string, two and three, wound and plain, from A0 to C8.
constexpr std::array kNotes{21, 36, 48, 55, 60, 64, 67, 72, 84, 91, 100, 108};

/// The place of a note among the keys.
constexpr int key_of(int note) { return note - PianoSpec::kLowestNote; }

double cents(double hz, double from_hz) { return 1200.0 * std::log2(hz / from_hz); }

/// The mean of a key's offsets in its unison [cent].
double mean_detune(const StringKeySpec& key) {
  double sum = 0.0;
  for (int j = 0; j < key.unison; ++j) sum += key.detune_cents[j];
  return sum / key.unison;
}

/// The default piano with the keys of kNotes only, as the live board wants one.
std::unique_ptr<PianoSpec> piano() {
  auto spec = std::make_unique<PianoSpec>(bdsm::default_piano_spec(kFs));
  for (bdsm::PianoKeySpec& key : spec->keys) key.present = false;
  for (const int note : kNotes) spec->keys[key_of(note)].present = true;
  spec->blocks = true;
  spec->high_band = spec->fdn = spec->own_partials = false;
  spec->board_ahead = 1;
  return spec;
}

/// A live board made from a table that a test knows.
struct Board {
  explicit Board(const bdsmtest::MadeLive& made) : file(made.table().file()) {
    REQUIRE(table.open(file) == Status::ok);
    memory = std::make_unique<bdsm::HeapArena>(bdsm::LiveBoard::required_bytes(table));
    REQUIRE(live.init(*memory, table, kFs) == Status::ok);
  }
  std::vector<std::byte> file;
  bdsm::ModeTable table;
  std::unique_ptr<bdsm::HeapArena> memory;
  bdsm::LiveBoard live;
};

/// The table of a board made up at random, with a place for every string of piano().
bdsmtest::MadeLive random_board(unsigned seed) {
  const auto spec = piano();
  bdsmtest::MadeLive::Size size;
  size.note.clear(), size.unison.clear();
  for (const int note : kNotes)
    for (int i = 0; i < spec->keys[key_of(note)].key.unison; ++i) {
      size.note.push_back(static_cast<std::uint8_t>(note));
      size.unison.push_back(static_cast<std::uint8_t>(i));
    }
  return {seed, size};
}

/// The same, but made for the formula, which speaks of a key whose strings swing as one, in one direction,
/// away from the board's modes. The strings of a key stand at one place, nothing moves them across, and the
/// modes that the ear's partials meet, those below 2 kHz, lie half-way between two semitones, where none of
/// these partials is. (On a real bridge the strings of a key stand 6 mm apart, and moving up and down hardly
/// moves them across. On a random one every string goes its own way.)
///
/// It is made for one seed, 3, whose board pulls no key by more than 4.6 cent. The formula is a first order:
/// with the next mode half a semitone away it misses by some p^2 / 50 for a pull of p cent. Other seeds have
/// keys that are pulled by 5 to 40, or a mode that rings on within a bass key's own partials, and are no case
/// for a bound of a third of a cent. (The Steinway B's board pulls by 3.4 at most.)
bdsmtest::MadeLive one_place_a_key(unsigned seed) {
  bdsmtest::MadeLive made = random_board(seed);
  const auto strings = static_cast<std::size_t>(made.strings());
  const auto slices = static_cast<std::size_t>(made.size.slices);
  const auto as_the_first = [](auto& rows, std::size_t row, std::size_t width) {
    std::copy_n(rows.begin() + static_cast<std::ptrdiff_t>((row - 1) * width), width,
                rows.begin() + static_cast<std::ptrdiff_t>(row * width));
  };
  for (std::size_t s = 1; s < strings; ++s)
    if (made.size.unison[s] > 0) {
      as_the_first(made.string_point, s, 4), as_the_first(made.string_point_weight, s, 4);
      as_the_first(made.own_weight, s, slices);
    }
  std::fill(made.string_point_weight.begin() + static_cast<std::ptrdiff_t>(4 * strings),
            made.string_point_weight.end(), 0.0);
  std::fill(made.own_weight.begin() + static_cast<std::ptrdiff_t>(slices * strings), made.own_weight.end(),
            0.0);
  std::fill(made.give_above.begin(), made.give_above.end(), 0.0);
  int low = 0;  // the modes below 2 kHz: every three semitones from 107 Hz
  while (107.0 * std::exp2(low / 4.0) < 2000.0) ++low;
  for (int n = 0; n < made.modes; ++n) {
    const double hz = n < low ? 440.0 * std::exp2((n * 3 - 24.5) / 12.0)
                              : 2100.0 + (made.size.top_hz - 2100.0) * (n - low + 0.5) / (made.modes - low);
    made.freq_hz[static_cast<std::size_t>(n)] = hz;
    made.decay_per_s[static_cast<std::size_t>(n)] = made.size.loss * kPi * hz;
  }
  for (auto& band : made.band)
    for (double& w : band.weight) w *= 0.35;  // as easily moved as a real board's, more or less
  return made;
}

/// The one that most cases have.
const bdsm::LiveBoard& board() {
  static const Board made(random_board(3));
  return made.live;
}

// ===========================================================================================================
// The formula once more
// ===========================================================================================================

/// How far a mode gives way in step with a push of 1 N at hz [m/N]: Re 1 / (k - m W^2 + i W c) W / w, from
/// its mass, damping and stiffness as they are stepped, at the frequency W that the steps make of w.
double mode_give(const bdsm::ModeCoeffs& c, double hz) {
  const bdsm::PhysicalMode m = bdsm::realized_physical_mode(c, kFs);
  const double w = 2.0 * kPi * hz, warped = 2.0 * kFs * std::tan(0.5 * w / kFs);
  const std::complex<double> way =
      1.0 / std::complex<double>(m.stiffness - m.mass * warped * warped, warped * m.damping);
  return way.real() * warped / w;
}

/// The pull of a key of plain strings [cent], all partials with their weights: ADR-0013 2.2 and 2.3.
double pull_by_hand(const PianoSpec& spec, const bdsm::LiveBoard& on, int note) {
  const StringKeySpec& key = spec.keys[key_of(note)].key;
  std::vector<double> mean(static_cast<std::size_t>(on.modes())), one(mean.size());
  std::vector<double> own(static_cast<std::size_t>(on.own_modes()));
  for (int j = 0; j < key.unison; ++j) {
    const int end = on.string_of(note, j);
    on.speeds_of_end(end, one.data());
    for (std::size_t n = 0; n < one.size(); ++n) mean[n] += one[n] / key.unison;
    for (int m = 0; m < on.own_modes(); ++m)
      own[static_cast<std::size_t>(m)] += on.own_weight(end, m) / key.unison;
  }
  const StringPhysics s = bdsm::string_detuned(key.strings[0], mean_detune(key));
  const double k = bdsm::string_bending_term_n(s);
  double sum = 0.0, weights = 0.0;
  for (int n = 1; n <= 10; ++n) {
    const double hz = n * bdsm::string_f0(s) * std::sqrt(1.0 + bdsm::string_inharmonicity(s) * n * n);
    if (n > 1 && hz >= 6000.0) break;
    double give = 0.0;
    for (int m = 0; m < on.modes(); ++m)
      give +=
          mean[static_cast<std::size_t>(m)] * mean[static_cast<std::size_t>(m)] * mode_give(on.mode(m), hz);
    for (int m = 0; m < on.own_modes(); ++m)
      give +=
          own[static_cast<std::size_t>(m)] * own[static_cast<std::size_t>(m)] * mode_give(on.own_mode(m), hz);
    const double pull = -1200.0 / std::log(2.0) * key.unison * (s.tension_n + k * n * n) / s.length_m * give;
    const double x = std::log2(hz / 600.0) / 0.8;
    const double weight = std::fabs(std::sin(n * kPi / 8.0)) * std::exp(-0.5 * x * x) / n;
    sum += weight * pull, weights += weight;
  }
  return sum / weights;
}

// ===========================================================================================================
// What is heard
// ===========================================================================================================

/// The frequency of what sounds near `near_hz` [Hz] in x from sample `from` on: the mean of its instantaneous
/// frequency, each instant weighted by its intensity (ADR-0013 2.3). The sound is moved down by near_hz and
/// averaged over windows of 4,096 samples, 512 apart; from one to the next its phase turns by the difference.
double heard_hz(const std::vector<float>& x, double near_hz, std::size_t from) {
  constexpr std::size_t kWindow = 4096, kHop = 512;
  std::vector<std::complex<double>> turn(kWindow);
  for (std::size_t i = 0; i < kWindow; ++i)
    turn[i] = std::polar(0.5 - 0.5 * std::cos(2.0 * kPi * (static_cast<double>(i) + 0.5) / kWindow),
                         -2.0 * kPi * near_hz * static_cast<double>(i) / kFs);
  std::complex<double> before, turned;
  for (std::size_t t = from; t + kWindow <= x.size(); t += kHop) {
    std::complex<double> now;
    for (std::size_t i = 0; i < kWindow; ++i) now += static_cast<double>(x[t + i]) * turn[i];
    now *= std::polar(1.0, -2.0 * kPi * near_hz * static_cast<double>(t) / kFs);
    turned += std::conj(before) * now;
    before = now;
  }
  return near_hz + std::arg(turned) * kFs / (2.0 * kPi * static_cast<double>(kHop));
}

/// How far a key sounds beside hz, the first partial that its strings had by themselves when they were
/// `asked` [cent]: half a second of a soft note, its partials with the weights that they have for the pitch.
double heard_cents(const PianoSpec& spec, const PianoSpec& asked, const bdsm::LiveBoard& on, int note) {
  auto one = std::make_unique<PianoSpec>(spec);
  for (int k = 0; k < PianoSpec::kKeys; ++k) one->keys[k].present = k == key_of(note);
  bdsm::HeapArena of_strings(bdsm::PianoStringTable::required_bytes(*one));
  bdsm::PianoStringTable strings;
  REQUIRE(bdsm::make_piano_strings(*one, of_strings, strings) == Status::ok);
  bdsm::HeapArena arena(LivePiano::required_bytes(*one, strings, on));
  auto piano = std::make_unique<LivePiano>();
  REQUIRE(piano->init(arena, *one, strings, on) == Status::ok);
  bdsm::TimedMidi strike;
  strike.size = 3;
  strike.bytes[0] = 0x90, strike.bytes[1] = static_cast<std::uint8_t>(note), strike.bytes[2] = 40;
  std::vector<float> l(26000), r(l.size());
  piano->process(&strike, 1, l.data(), r.data(), static_cast<int>(l.size()));

  const StringKeySpec& key = asked.keys[key_of(note)].key;
  const StringPhysics s = bdsm::string_detuned(key.strings[0], mean_detune(key));
  double most = 0.0, sum = 0.0, weights = 0.0;
  const auto weight = [&](int n) {
    const double hz = bdsm::string_mode_freq(s, n);
    return n == 1 || hz < 6000.0 ? bdsm::pitch_weight(n, hz) : 0.0;
  };
  for (int n = 1; n <= 10; ++n) most = std::max(most, weight(n));
  for (int n = 1; n <= 10; ++n) {
    if (weight(n) < 0.05 * most) continue;  // it says little, and may be too faint to be measured
    const double hz = bdsm::string_mode_freq(s, n);
    sum += weight(n) * cents(heard_hz(l, hz, 1500), hz), weights += weight(n);
  }
  return sum / weights;
}

/// Everything in a piano but its strings' tensions is the same.
bool alike_but_for_tensions(const PianoSpec& a, const PianoSpec& b) {
  auto x = std::make_unique<PianoSpec>(a);
  for (int k = 0; k < PianoSpec::kKeys; ++k)
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j)
      x->keys[k].key.strings[j].tension_n = b.keys[k].key.strings[j].tension_n;
  return std::memcmp(x.get(), &b, sizeof(PianoSpec)) == 0;
}

}  // namespace

// ===========================================================================================================
// The pull
// ===========================================================================================================

TEST_CASE("Bridge pull: which partials say what the pitch is", "[bridge_pull]") {
  // The strike at one eighth of the string leaves partial 8 out.
  CHECK(bdsm::pitch_weight(8, 600.0) < 1e-15);
  // At one and the same pitch the lower one counts more, by 1 / n and what the strike gives.
  CHECK(std::fabs(bdsm::pitch_weight(1, 600.0) - std::sin(kPi / 8.0)) < 1e-15);
  // An octave away from 600 Hz a partial counts exp(-1 / (2 0.8^2)) of what it does there, above as below.
  const double octave = std::exp(-0.5 / 0.64);
  CHECK(std::fabs(bdsm::pitch_weight(3, 1200.0) / bdsm::pitch_weight(3, 600.0) - octave) < 1e-12);
  CHECK(std::fabs(bdsm::pitch_weight(3, 300.0) / bdsm::pitch_weight(3, 600.0) - octave) < 1e-12);
  // ADR-0013 2.3: for C4 it is partials 2 and 3, for C6 the first.
  const auto loudest = [](double f1) {
    int best = 1;
    for (int n = 2; n <= 10; ++n)
      if (bdsm::pitch_weight(n, n * f1) > bdsm::pitch_weight(best, best * f1)) best = n;
    return best;
  };
  CHECK(loudest(261.63) == 2);
  CHECK(loudest(1046.5) == 1);
  CHECK(loudest(110.0) >= 3);
}

TEST_CASE("Bridge pull: the formula, worked out by hand", "[bridge_pull]") {
  const auto spec = piano();
  BridgePull pull;
  REQUIRE(bdsm::bridge_pull(*spec, board(), pull) == Status::ok);
  double largest = 0.0;
  for (const int note : kNotes) {
    const StringPhysics& s = spec->keys[key_of(note)].key.strings[0];
    if (s.winding_mass_kg_m > 0.0) continue;  // a wound string has bare ends: not the plain formula
    const double by_hand = pull_by_hand(*spec, board(), note);
    INFO("note " << note << ": " << pull.cents[key_of(note)] << " cent, by hand " << by_hand);
    CHECK(std::fabs(pull.cents[key_of(note)] - by_hand) < 1e-9 * std::max(1.0, std::fabs(by_hand)));
    largest = std::max(largest, std::fabs(by_hand));
  }
  CHECK(largest > 1.0);  // else it says little
  // A key that is left out is not pulled.
  CHECK(pull.cents[key_of(61)] == 0.0);
}

TEST_CASE("Bridge pull: on the board written out for every string", "[bridge_pull]") {
  const auto spec = piano();
  const bdsm::LiveAtEveryString every(board());
  bdsm::HeapArena arena(bdsm::FullBoard::required_bytes(every));
  bdsm::FullBoard full;
  REQUIRE(full.init_from(arena, every) == Status::ok);
  BridgePull live, out;
  REQUIRE(bdsm::bridge_pull(*spec, board(), live) == Status::ok);
  REQUIRE(bdsm::bridge_pull(*spec, full, out) == Status::ok);
  for (const int note : kNotes) {
    INFO("note " << note);
    CHECK(std::fabs(live.cents[key_of(note)] - out.cents[key_of(note)]) < 1e-6);
  }
}

// ===========================================================================================================
// The piano tuned for it
// ===========================================================================================================

TEST_CASE("Bridge pull: what is taken out is the pull of the strings as they are left", "[bridge_pull]") {
  const auto asked = piano();
  auto spec = std::make_unique<PianoSpec>(*asked);
  BridgePull taken, left;
  REQUIRE(bdsm::tune_on_board(*spec, board(), taken) == Status::ok);
  REQUIRE(bdsm::bridge_pull(*spec, board(), left) == Status::ok);
  CHECK(alike_but_for_tensions(*spec, *asked));
  for (int k = 0; k < PianoSpec::kKeys; ++k) {
    const StringKeySpec &key = spec->keys[k].key, &was = asked->keys[k].key;
    INFO("key " << k << ": " << taken.cents[k] << " cent taken out, " << left.cents[k] << " there");
    if (!spec->keys[k].present) {
      CHECK(std::memcmp(&key, &was, sizeof key) == 0);
      continue;
    }
    CHECK(std::fabs(taken.cents[k] - left.cents[k]) < 0.02);
    // All strings of the key by the same amount, the other way.
    for (int j = 0; j < StringKeySpec::kMaxUnison; ++j)
      CHECK(std::fabs(
                cents(bdsm::string_mode_freq(key.strings[j], 1), bdsm::string_mode_freq(was.strings[j], 1)) +
                taken.cents[k]) < 1e-6);
  }
}

TEST_CASE("Bridge pull: the key sounds where it should", "[bridge_pull]") {
  const Board on(one_place_a_key(3));
  const auto asked = piano();
  // The strings of a unison at one pitch: those that lie apart also beat, which is no matter of the bridge.
  for (const int note : kNotes)
    for (double& cents : asked->keys[key_of(note)].key.detune_cents) cents = 0.0;
  auto spec = std::make_unique<PianoSpec>(*asked);
  BridgePull pull;
  REQUIRE(bdsm::tune_on_board(*spec, on.live, pull) == Status::ok);
  double before = 0.0, after = 0.0;
  for (const int note : kNotes) {
    if (note < 36) continue;  // its partials lie too close together for this way of measuring
    const double by_strings = heard_cents(*asked, *asked, on.live, note);
    const double by_sound = heard_cents(*spec, *asked, on.live, note);
    INFO("note " << note << ": pull " << pull.cents[key_of(note)] << ", heard before " << by_strings
                 << ", after " << by_sound);
    CHECK(std::fabs(by_sound) < 0.3);
    before = std::max(before, std::fabs(by_strings)), after = std::max(after, std::fabs(by_sound));
  }
  INFO("the worst key: " << before << " cent before, " << after << " after");
  CHECK(before > 3.0 * after);
}

TEST_CASE("Bridge pull: a bridge that does not move", "[bridge_pull]") {
  bdsmtest::MadeLive made = random_board(5);
  for (auto& band : made.band) std::fill(band.weight.begin(), band.weight.end(), 0.0);
  std::fill(made.own_weight.begin(), made.own_weight.end(), 0.0);
  std::fill(made.give_above.begin(), made.give_above.end(), 0.0);
  const Board held(made);
  const auto asked = piano();
  auto spec = std::make_unique<PianoSpec>(*asked);
  BridgePull pull;
  REQUIRE(bdsm::tune_on_board(*spec, held.live, pull) == Status::ok);
  for (const double cents : pull.cents) CHECK(cents == 0.0);
  CHECK(std::memcmp(spec.get(), asked.get(), sizeof(PianoSpec)) == 0);
}

TEST_CASE("Bridge pull: a string at the end of its reach keeps its pitch", "[bridge_pull]") {
  int stayed = 0, followed = 0;
  for (const int note : kNotes) {
    const auto asked = piano();
    StringKeySpec& key = asked->keys[key_of(note)].key;
    const StringKeySpec made = key;
    // Its strings so many cents beside the pitch that they were made for.
    const auto go = [&](double by) {
      for (int j = 0; j < StringKeySpec::kMaxUnison; ++j) {
        const double f1_hz = bdsm::string_mode_freq(made.strings[j], 1) * std::exp2(by / 1200.0);
        key.strings[j].tension_n = bdsm::string_tension_for_f1(made.strings[j], f1_hz);
      }
    };
    for (const double side : {-12000.0, 12000.0}) {
      // The last pitch on this side at which the engine can still build the key, to a millionth of a cent.
      double good = 0.0, beyond = side;
      while (std::fabs(beyond - good) > 1e-6) {
        const double half = 0.5 * (good + beyond);
        go(half);
        (bdsm::key_can_sound(key, kFs) ? good : beyond) = half;
      }
      go(good);

      auto spec = std::make_unique<PianoSpec>(*asked);
      BridgePull there, taken;
      REQUIRE(bdsm::bridge_pull(*asked, board(), there) == Status::ok);
      REQUIRE(bdsm::tune_on_board(*spec, board(), taken) == Status::ok);
      const int k = key_of(note);
      INFO("note " << note << ", " << good << " cent from its pitch: pulled by " << there.cents[k]);
      CHECK(alike_but_for_tensions(*spec, *asked));
      CHECK(bdsm::key_can_sound(spec->keys[k].key, kFs));
      if (there.cents[k] * side < 0.0) {  // to make up for it the strings would have to go farther
        CHECK(taken.cents[k] == 0.0);
        CHECK(std::memcmp(&spec->keys[k].key, &key, sizeof key) == 0);
        ++stayed;
      } else {
        CHECK(taken.cents[k] != 0.0);
        ++followed;
      }
      for (const int other : kNotes)  // the piano's other keys have what they need all the same
        if (other != note) CHECK(taken.cents[key_of(other)] != 0.0);
    }
  }
  CHECK(stayed >= 12);  // else the board is one that says little here
  CHECK(followed >= 3);
}

TEST_CASE("Bridge pull: what is refused leaves everything as it was", "[bridge_pull]") {
  const auto asked = piano();
  auto spec = std::make_unique<PianoSpec>(*asked);
  BridgePull pull;
  pull.cents[0] = 7.0;
  const auto untouched = [&](Status expected, Status got) {
    CHECK(got == expected);
    CHECK(pull.cents[0] == 7.0);
  };
  untouched(Status::not_ready, bdsm::tune_on_board(*spec, bdsm::LiveBoard{}, pull));
  untouched(Status::not_ready, bdsm::tune_on_board(*spec, bdsm::FullBoard{}, pull));
  CHECK(std::memcmp(spec.get(), asked.get(), sizeof(PianoSpec)) == 0);
  // Another sample rate than the board's.
  spec->fs = 44100.0;
  untouched(Status::invalid_argument, bdsm::tune_on_board(*spec, board(), pull));
  *spec = *asked;
  // A key for which the board has no place.
  spec->keys[key_of(61)].present = true;
  untouched(Status::invalid_argument, bdsm::tune_on_board(*spec, board(), pull));
  *spec = *asked;
  // More strings than a key can have, and one without a pitch.
  spec->keys[key_of(60)].key.unison = StringKeySpec::kMaxUnison + 1;
  untouched(Status::invalid_argument, bdsm::tune_on_board(*spec, board(), pull));
  *spec = *asked;
  spec->keys[key_of(60)].key.strings[0].tension_n = -1.0;
  untouched(Status::invalid_argument, bdsm::tune_on_board(*spec, board(), pull));
}
