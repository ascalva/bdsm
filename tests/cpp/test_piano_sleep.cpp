// -- Tests / Piano sleep: when a piano may stop, and that nobody hears it -----------------------------------
// OBJECT:    piano_sleep.hpp (the bound) and piano.hpp's sleep: the looks, falling asleep, the sleep itself,
//            the wake, and how long a piano may linger before it; and reset(), which shares its rest.
// INVARIANT: what the two headers state: no state of a given energy is louder than the bound says; a piano
//            that has fallen asleep would never have been heard again; asleep it gives the bits of a piano at
//            rest; the books close; the output does not depend on the blocks; one that lingers sleeps by just
//            so much later, or never.
// ENFORCED:  test: this file, in the default test run.
// SEE:       piano_sleep.hpp (the proof these cases try to break); test_cluster_rest.cpp (Cluster::rest(),
//            the rest that a sleep begins with); test_piano.cpp (the piano awake).
//
// How. The bound is tried where it is hardest: with the velocities and the drive that make the most of a
// joule, found by asking the board and the network themselves (both are linear, so a unit at a time tells
// everything). The sleep is compared with a piano that does not sleep. Most cases raise the level that counts
// as silence from -110 dB to -30 or -10: the rule is the same, and the piano gets there in a second or two
// instead of twenty.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_sleep.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

constexpr double kFs = 48000.0;

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// A MIDI message at an absolute sample.
struct At {
  std::int64_t time = 0;
  std::uint8_t bytes[3] = {};
};
At on(std::int64_t t, int note, int velocity) {
  return {t, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
At off(std::int64_t t, int note) { return {t, {0x80, static_cast<std::uint8_t>(note), 64}}; }
At cc(std::int64_t t, int controller, int value) {
  return {t, {0xB0, static_cast<std::uint8_t>(controller), static_cast<std::uint8_t>(value)}};
}
/// The same, `by` samples later.
std::vector<At> later(std::vector<At> script, std::int64_t by) {
  for (At& e : script) e.time += by;
  return script;
}

int index_of(int note) { return note - bdsm::PianoSpec::kLowestNote; }

/// The default piano with these notes only, silent from `level_dbfs` down. C4 takes two sub-steps a sample,
/// whatever the selection table says for it: which keys do moves with the board and the strings.
std::unique_ptr<bdsm::PianoSpec> piano_of(std::initializer_list<int> notes, double level_dbfs) {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    spec->keys[k].present =
        std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  spec->keys[index_of(60)].key.substeps = 2;
  spec->sleep_bound_dbfs = level_dbfs;
  return spec;
}

/// A built piano, the arena it stands in, and what it has played so far: its output, and the strings'
/// pressures at the microphones before the gain, the board's (0, 1) and the network's (2, 3), in double. A
/// float would hide a difference in the last bits.
template <class T>
struct Rig {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<T>> piano = std::make_unique<bdsm::Piano<T>>();
  std::vector<float> out[2];
  std::vector<double> exact[4];

  explicit Rig(const bdsm::PianoSpec& spec) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::Piano<T>::required_bytes(spec));
    REQUIRE(piano->init(*arena, spec) == bdsm::Status::ok);
  }
  bdsm::Piano<T>& operator*() { return *piano; }
  bdsm::Piano<T>* operator->() { return piano.get(); }

  /// `n` samples in one call, with the events of `script` that fall in them. With telemetry of the caller's
  /// own, `exact` is not written.
  template <bool Audit = false>
  void block(const std::vector<At>& script, int n, const bdsm::PianoTelemetry* tel = nullptr) {
    const std::int64_t start = piano->sample_time();
    std::vector<bdsm::TimedMidi> events;
    for (const At& e : script)
      if (e.time >= start && e.time < start + n) {
        bdsm::TimedMidi m;
        m.offset = static_cast<std::int32_t>(e.time - start);
        m.size = 3;
        std::copy(std::begin(e.bytes), std::end(e.bytes), std::begin(m.bytes));
        events.push_back(m);
      }
    const std::size_t at = out[0].size();
    for (std::vector<float>& ch : out) ch.resize(at + static_cast<std::size_t>(n));
    bdsm::PianoTelemetry mine;
    if (tel == nullptr) {
      for (std::vector<double>& x : exact) x.resize(at + static_cast<std::size_t>(n));
      for (int mic = 0; mic < 2; ++mic) {
        mine.board[mic] = exact[mic].data() + at;
        mine.fdn[mic] = exact[2 + mic].data() + at;
      }
      tel = &mine;
    }
    piano->template process<Audit>(events.data(), static_cast<int>(events.size()), out[0].data() + at,
                                   out[1].data() + at, n, tel);
  }
  /// Blocks of one control period until it sleeps, or `limit` samples; whether it does. The last block began
  /// with the tick it fell asleep at.
  bool to_sleep(const std::vector<At>& script, std::int64_t limit) {
    while (!piano->asleep() && piano->sample_time() < limit) block(script, bdsm::kControlPeriod);
    return piano->asleep();
  }
  /// What it holds could still be heard.
  [[nodiscard]] bool loud() const {
    const double network = piano->tail().energy();
    return !piano->loudness().silent(piano->energy() - network, network);
  }
};

/// The largest magnitude of either channel from sample `from` on.
float peak(const std::vector<float> (&out)[2], std::size_t from = 0) {
  float p = 0.0F;
  for (const std::vector<float>& ch : out)
    for (std::size_t i = from; i < ch.size(); ++i) p = std::max(p, std::fabs(ch[i]));
  return p;
}

/// The first sample at which two renders differ, in a channel of the output or in a pressure; -1 if they
/// never do. (0 equals -0.)
template <class T>
std::int64_t first_difference(const Rig<T>& a, const Rig<T>& b) {
  const std::size_t n = a.out[0].size();
  if (b.out[0].size() != n || a.exact[0].size() != n || b.exact[0].size() != n) return 0;
  for (std::size_t i = 0; i < n; ++i) {
    for (int ch = 0; ch < 2; ++ch)
      if (!(a.out[ch][i] == b.out[ch][i])) return static_cast<std::int64_t>(i);
    for (int k = 0; k < 4; ++k)
      if (!(a.exact[k][i] == b.exact[k][i])) return static_cast<std::int64_t>(i);
  }
  return -1;
}

/// A soft chord on a damped bass key, a damped sub-stepped one and one high enough to have no damper, let go
/// after 50 ms.
const std::initializer_list<int> kNotes = {36, 60, 100};
std::vector<At> chord() {
  std::vector<At> s;
  for (const int note : kNotes) s.push_back(on(3, note, 50));
  for (const int note : kNotes) s.push_back(off(2401 + note, note));
  return s;
}
constexpr std::int64_t kLongest = 20 * 48000;  ///< how long the cases wait for a piano to sleep [samples]

}  // namespace

// ===========================================================================================================
// The bound
// ===========================================================================================================

// Claim: the mics' sum over the board's modes is at most board_loudness() times the root of their kinetic
// energy, and the bound is what the worst velocities reach. Method: radiate() is linear in this step's and
// the last step's velocities, so one mode at a time gives its weights; the velocities along weight / mass,
// with one joule each step and opposite signs, are the worst; and random ones stay below. Then the same with
// the higher half of the modes moved up twelvefold and made exact at rest, as a computed board's highest are:
// the engine steps such a mode with another mass, and its energy is of that one.
TEST_CASE("the board's loudest state stays below its bound", "[piano][A4][bound]") {
  const auto spec = piano_of({60}, -110.0);
  Rig<double> rig(*spec);
  bdsm::BoardDescription d = rig->standin().description();
  const bool at_rest = GENERATE(false, true);
  std::vector<bdsm::ModeRole> role(static_cast<std::size_t>(d.modes), bdsm::ModeRole::plain);
  std::vector<double> higher(d.freq_hz.begin(), d.freq_hz.end());
  if (at_rest) {
    for (std::size_t i = role.size() / 2; i < role.size(); ++i) {
      role[i] = bdsm::ModeRole::quasistatic;
      higher[i] *= 12.0;
    }
    d.role = role;
    d.freq_hz = higher;
  }
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d, 0));
  bdsm::TwoAxisBridge<double> bridge;
  REQUIRE(bridge.init(arena, d, kFs, {}) == bdsm::Status::ok);
  const auto n = static_cast<std::size_t>(d.modes);
  std::vector<double> v(n, 0.0);
  const std::vector<double> zero(n, 0.0);
  double p[bdsm::kMaxBoardMics] = {};
  // The pressure after a step at `last` and one at `now`.
  const auto heard = [&](const std::vector<double>& last, const std::vector<double>& now, int mic) {
    bridge.reset_radiation();
    bridge.radiate(last, p);
    bridge.radiate(now, p);
    return p[mic];
  };
  // Scaled to a kinetic energy of 1 J, with the masses that the engine steps.
  const auto mass = [&](std::size_t i) { return bridge.board().mass(static_cast<int>(i)); };
  if (at_rest) REQUIRE(mass(n - 1) < 0.5 * d.mass_kg[n - 1]);
  const auto one_joule = [&](std::vector<double> x) {
    double e = 0.0;
    for (std::size_t i = 0; i < n; ++i) e += 0.5 * mass(i) * x[i] * x[i];
    for (double& y : x) y /= std::sqrt(e);
    return x;
  };
  for (int mic = 0; mic < 2; ++mic) {
    std::vector<double> worst_now(n), worst_last(n);
    for (std::size_t i = 0; i < n; ++i) {
      v[i] = 1.0;
      worst_now[i] = heard(zero, v, mic) / mass(i);
      worst_last[i] = heard(v, zero, mic) / mass(i);
      v[i] = 0.0;
    }
    const double bound = bdsm::board_loudness(d, mic, kFs);
    const double reached = heard(one_joule(worst_last), one_joule(worst_now), mic);
    INFO("mic " << mic << ": bound " << bound << " Pa per sqrt(J), reached " << reached);
    CHECK(reached <= bound * (1.0 + 1e-12));
    CHECK(reached >= bound * (1.0 - 1e-12));
    std::mt19937_64 rng(7);
    std::normal_distribution<double> normal;
    double most = 0.0;
    for (int trial = 0; trial < 200; ++trial) {
      std::vector<double> a(n), b(n);
      for (std::size_t i = 0; i < n; ++i) {
        a[i] = normal(rng);
        b[i] = normal(rng);
      }
      most = std::max(most, std::fabs(heard(one_joule(a), one_joule(b), mic)));
    }
    CHECK(most < bound);
    // And it is the piano's, with the gain.
    if (!at_rest) CHECK(rig->loudness().coupled[mic] >= spec->mic_gain_per_pa * bound);
  }
}

// Claim: whatever drives the network with one joule, no tap gives more than network_loudness() times the root
// of network_build_up(); and a drive in step with the network does give more than the energy alone would, so
// the factor is not for nothing. Method: the network is linear, so the drive that makes the most of its
// energy is known: the tap's own answers to one impulse per line, played backwards. The largest value any
// drive reaches is the root of their sum of squares.
TEST_CASE("the drive that fills the network best stays below its bound", "[piano][A4][bound]") {
  const auto spec = piano_of({60}, -110.0);
  Rig<double> rig(*spec);
  auto& network = const_cast<bdsm::FdnTail<double>&>(rig->tail().network());  // the piano is not played here
  const int lines = network.lines();
  const std::size_t n = 9600;  // 0.2 s: 40 dB down even at the network's floor, some 200 where it is driven
  for (int mic = 0; mic < 2; ++mic) {
    std::vector<double> answer(n * static_cast<std::size_t>(lines));
    double u[bdsm::fdn::kMaxLines] = {};
    double tap[2] = {};
    double squares = 0.0;
    for (int i = 0; i < lines; ++i) {
      network.clear();
      for (std::size_t k = 0; k < n; ++k) {
        u[i] = k == 0 ? 1.0 : 0.0;
        network.step(u, tap);
        answer[k * static_cast<std::size_t>(lines) + static_cast<std::size_t>(i)] = tap[mic];
        squares += tap[mic] * tap[mic];
      }
    }
    // The answers backwards, scaled so that all of it is one joule: T sum of u^2 = 1.
    network.clear();
    const double scale = std::sqrt(kFs / squares);
    double joules = 0.0;
    for (std::size_t k = 0; k < n; ++k) {
      for (int i = 0; i < lines; ++i) {
        u[i] = scale * answer[(n - 1 - k) * static_cast<std::size_t>(lines) + static_cast<std::size_t>(i)];
        joules += u[i] * u[i] / kFs;
      }
      network.step(u, tap);
    }
    const double stored = bdsm::network_loudness(network, mic, kFs);
    const double bound = stored * std::sqrt(bdsm::network_build_up(network));
    INFO("mic " << mic << ": " << tap[mic] << " sqrt(W) from " << joules << " J of drive; the bound " << bound
                << ", from as much stored " << stored);
    CHECK(std::fabs(joules - 1.0) <= 1e-9);
    CHECK(tap[mic] <= bound);
    CHECK(tap[mic] > stored);
    CHECK(tap[mic] > 0.1 * bound);
  }
}

// Claim: the high-pass between the board's drives and the network gives back, up to any sample, at most what
// it was given up to then; it may hold a third of an impulse for later; and 10 ms after its input has ended
// (the shortest hold) what is still to come of it is nothing. Those three are why a look counts the energy
// that the look before it found, and why a second one is enough. Method: the piano's own filter at three
// sample rates, with an impulse, a step, noise, a tone at the corner, and a drive made to fill it: its own
// answer backwards.
TEST_CASE("the filter before the network gives back at most what it was given", "[piano][A4][bound]") {
  struct Sum final {
    double squares = 0.0;
    [[nodiscard]] int drive_channels() const noexcept { return 1; }
    void add_drive(int /*channel*/, double y) noexcept BDSM_NONBLOCKING { squares += y * y; }
    void end_drive_sample() noexcept BDSM_NONBLOCKING {}
  };
  const auto spec = piano_of({60}, -110.0);
  const double corner = Rig<double>(*spec)->standin().description().band_edge_hz;
  REQUIRE(corner == 1500.0);
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    bdsm::HeapArena arena(bdsm::HighBandDrive<double>::required_bytes(1));
    bdsm::HighBandDrive<double> filter;
    REQUIRE(filter.init(arena, 1, corner, fs) == bdsm::Status::ok);
    const auto hold = static_cast<std::size_t>(bdsm::PianoSpec::kMinSleepHoldS * fs);
    const std::size_t n = 4 * hold;
    // Its answer to an impulse, for the drive that fills it.
    std::vector<double> answer(n);
    bdsm::FrameDriveSink<double> frame{nullptr, 1};
    for (std::size_t i = 0; i < n; ++i) {
      const double u[1] = {i == 0 ? 1.0 : 0.0};
      frame.out = &answer[i];
      filter.push(u, frame);
    }
    std::mt19937_64 rng(5);
    std::normal_distribution<double> normal;
    const char* const names[] = {"an impulse", "a step", "noise", "a tone at the corner",
                                 "the answer backwards"};
    for (int kind = 0; kind < 5; ++kind) {
      filter.reset();
      Sum out;
      double in = 0.0;
      double most = 0.0;  // the largest ratio of what came out to what went in, over all samples
      for (std::size_t i = 0; i < n; ++i) {
        const double angle = 2.0 * std::numbers::pi * corner * static_cast<double>(i) / fs;
        const double u[1] = {kind == 0   ? (i == 0 ? 1.0 : 0.0)
                             : kind == 1 ? 1.0
                             : kind == 2 ? normal(rng)
                             : kind == 3 ? std::sin(angle)
                                         : answer[n - 1 - i]};
        in += u[0] * u[0];
        filter.push(u, out);
        most = std::fmax(most, out.squares / in);
        if (kind == 0 && i == 0) CHECK(out.squares < 0.8);
      }
      INFO(names[kind] << " at " << fs << " Hz: at most " << most << " of the drive came out by any sample");
      CHECK(most <= 1.0 + 1e-12);
      CHECK(most > 0.3);
      // The input has ended. All that still comes, and what of it comes later than the shortest hold.
      const double zero[1] = {0.0};
      const double before = out.squares;
      for (std::size_t i = 0; i < hold; ++i) filter.push(zero, out);
      CHECK(out.squares <= in * (1.0 + 1e-12));
      CHECK(out.squares >= before);
      Sum late;
      for (std::size_t i = 0; i < n; ++i) filter.push(zero, late);
      INFO("later than the hold: " << late.squares / in);
      CHECK(late.squares <= 1e-28 * in);
    }
  }
}

// Claim: no number, no silence. Method: the bound asked with energies that are not finite, and a network
// without losses, for which nothing is ever quiet for good: that piano does not sleep, at rest or not.
TEST_CASE("what is not a number is not silent", "[piano][A4][bound]") {
  bdsm::PianoLoudness l;
  l.coupled[0] = l.coupled[1] = 100.0;
  l.network[0] = l.network[1] = 10.0;
  l.silence = 1e-3;
  CHECK(l.silent(0.0, 0.0));
  CHECK(l.silent(1e-12, 1e-12));
  CHECK_FALSE(l.silent(1e-6, 0.0));
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  CHECK_FALSE(l.silent(nan, 0.0));
  CHECK_FALSE(l.silent(0.0, nan));
  CHECK_FALSE(l.silent(inf, 0.0));
  l.coupled[1] = inf;
  CHECK_FALSE(l.silent(1e-300, 0.0));
  CHECK_FALSE(l.silent(0.0, 0.0));

  const auto spec = piano_of({60}, -20.0);
  spec->fdn_params.lossless = true;
  Rig<double> rig(*spec);
  CHECK(std::isinf(rig->loudness().coupled[0]));
  CHECK_FALSE(rig.to_sleep({}, 24000));
}

// Claim: a level or a hold that means nothing is refused by name; sleep switched off is off. Method: the
// values one at a time.
TEST_CASE("the piano's sleep is checked, and can be off", "[piano][A4]") {
  const auto spec = piano_of({60}, -20.0);
  CHECK(bdsm::invalid_field(*spec) == nullptr);
  for (const double level :
       {1.0, std::numeric_limits<double>::quiet_NaN(), -std::numeric_limits<double>::infinity()}) {
    spec->sleep_bound_dbfs = level;
    REQUIRE(bdsm::invalid_field(*spec) != nullptr);
    CHECK(std::string(bdsm::invalid_field(*spec)) == "sleep_bound_dbfs");
  }
  spec->sleep_bound_dbfs = -20.0;
  for (const double hold : {-1.0, 0.0, 0.005, 61.0, std::numeric_limits<double>::quiet_NaN()}) {
    spec->sleep_hold_s = hold;
    REQUIRE(bdsm::invalid_field(*spec) != nullptr);
    CHECK(std::string(bdsm::invalid_field(*spec)) == "sleep_hold_s");
  }
  spec->sleep_hold_s = 0.05;
  Rig<double> sleeper(*spec);
  CHECK(sleeper.to_sleep({}, 24000));
  CHECK(sleeper->sample_time() <= 2 * 2400 + 2 * bdsm::kControlPeriod);  // two looks, 50 ms apart
  spec->sleep = false;
  Rig<double> awake(*spec);
  CHECK_FALSE(awake.to_sleep({}, 24000));
}

// ===========================================================================================================
// Falling asleep
// ===========================================================================================================

// Claim: until it sleeps, a piano that may sleep gives the bits of one that may not; and once it sleeps, what
// the other goes on to play stays below the level it was promised to, for good. Method: the two side by side
// through a chord and its decay, and two seconds beyond the moment the first falls asleep. Without the case,
// whose impacts are not the strings' business. The other's energy never rises again, which is what the
// promise rests on.
TEST_CASE("a piano that may sleep is never heard again", "[piano][A4]") {
  const auto spec = piano_of(kNotes, -30.0);
  spec->case_noise = false;
  Rig<double> sleeper(*spec);
  spec->sleep = false;
  Rig<double> awake(*spec);
  const std::vector<At> script = chord();
  REQUIRE(sleeper.to_sleep(script, kLongest));
  const auto asleep_at = static_cast<std::size_t>(sleeper->sample_time()) - bdsm::kControlPeriod;
  while (awake->sample_time() < sleeper->sample_time()) awake.block(script, bdsm::kControlPeriod);
  CHECK_FALSE(awake.loud());
  double energy = awake->energy();
  bool rose = false;
  for (int b = 0; b < 40; ++b) {
    sleeper.block({}, 2400);
    awake.block({}, 2400);
    rose = rose || awake->energy() > energy;
    energy = awake->energy();
  }
  CHECK_FALSE(rose);
  const std::int64_t first = first_difference(sleeper, awake);
  INFO("asleep at " << static_cast<double>(asleep_at) / kFs << " s; the renders part at sample " << first
                    << "; from there the other peaks at " << peak(awake.out, asleep_at) << " of full scale");
  CHECK(first >= static_cast<std::int64_t>(asleep_at));
  CHECK(peak(sleeper.out, asleep_at) == 0.0F);
  CHECK(peak(awake.out, asleep_at) > 0.0F);
  CHECK(peak(awake.out, asleep_at) <= 0.0316F);  // -30 dB
  CHECK(peak(awake.out) > 0.0316F);
}

// Claim: a piano sleeps only while no hammer flies, and as soon as it may. Method: a gain so small that
// nothing it does can be heard, so that the hammers alone keep it awake, and the shortest hold: it sleeps at
// the second look after each catch, and a throw wakes it until the next.
TEST_CASE("a hammer in flight keeps the piano awake", "[piano][A4]") {
  const auto spec = piano_of({36, 72}, 0.0);
  spec->mic_gain_per_pa = 1e-9;
  spec->sleep_hold_s = bdsm::PianoSpec::kMinSleepHoldS;
  Rig<double> rig(*spec);
  const std::vector<At> script = {on(1000, 36, 3), on(1010, 72, 30), on(6000, 72, 1)};
  const int looks = 2 * static_cast<int>(bdsm::PianoSpec::kMinSleepHoldS * kFs / bdsm::kControlPeriod);
  int since_flight = 0;
  int slept = 0;
  bool good = true;
  while (rig->sample_time() < 12000) {
    rig.block(script, bdsm::kControlPeriod);
    const bool flies = rig->in_flight(index_of(36)) || rig->in_flight(index_of(72));
    since_flight = flies ? 0 : since_flight + 1;
    good = good && !(flies && rig->asleep()) && !(since_flight > looks + 1 && !rig->asleep());
    slept += rig->asleep() ? 1 : 0;
  }
  CHECK(good);
  CHECK(slept > 0);
  CHECK(slept < 375);
}

// Claim: what a piano still held when it fell asleep is booked, and with it the books close as before.
// Method: an audited chord, its decay, the sleep and a note after it: every step's balance, and what is
// stored against what the books say.
TEST_CASE("the books close over a sleep", "[piano][A4][T3]") {
  const auto spec = piano_of(kNotes, -10.0);
  Rig<double> rig(*spec);
  const std::vector<At> script = chord();
  while (!rig->asleep() && rig->sample_time() < kLongest) rig.block<true>(script, 480);
  REQUIRE(rig->asleep());
  const double slept = rig->books().slept;
  CHECK(slept > 0.0);
  CHECK(rig->energy() == 0.0);
  CHECK(rig->cluster().energy() == 0.0);
  CHECK(rig->tail().energy() == 0.0);
  CHECK(std::fabs(rig->books().expected_energy()) <= 1e-10 * rig->books().turnover());
  std::vector<double> energy(480, 1.0), error(480, 1.0), board(480, 1.0), fdn(480, 1.0), key(480, 1.0);
  bdsm::PianoTelemetry tel;
  tel.energy = energy.data();
  tel.balance_error = error.data();
  tel.board[0] = board.data();
  tel.fdn[1] = fdn.data();
  tel.note = 60;
  tel.key_energy = key.data();
  rig.block<true>({}, 480, &tel);
  for (const std::vector<double>* const x : {&energy, &error, &board, &fdn, &key})
    CHECK(std::all_of(x->begin(), x->end(), [](double y) { return y == 0.0; }));
  const std::int64_t t = rig->sample_time();
  for (int b = 0; b < 10; ++b) rig.block<true>({on(t + 100, 60, 90)}, 480);
  CHECK_FALSE(rig->asleep());
  CHECK(rig->books().slept == slept);
  CHECK(rig->books().max_step_error <= 1e-9);
  CHECK(std::fabs(rig->energy() - rig->books().expected_energy()) <= 1e-10 * rig->books().turnover());
  CHECK(rig->solver_failures() == 0);
}

// ===========================================================================================================
// Asleep, and awake again
// ===========================================================================================================

// Claim: a piano that sleeps gives the bits of one that is at rest and goes on stepping: while it sleeps,
// when it wakes, and after; and what goes on without the strings goes on (the pedals' noise, the dampers, a
// key held silently). Method: beside the sleeper a piano that does not sleep, set to rest by hand at the
// sample at which the other fell asleep. Then to both the same: the pedal down and up and down, a note under
// it, one with the soft pedal, a key held silently, releases, and a second sleep.
TEMPLATE_TEST_CASE("asleep, a piano gives the bits of one at rest", "[piano][A4]", double, float) {
  using T = TestType;
  const auto spec = piano_of(kNotes, -40.0);  // so low that the case, too, has come to rest by then
  Rig<T> sleeper(*spec);
  spec->sleep = false;
  Rig<T> still(*spec);
  const std::vector<At> script = chord();
  REQUIRE(sleeper.to_sleep(script, kLongest));
  REQUIRE(sleeper->case_noise().idle());
  while (still->sample_time() + bdsm::kControlPeriod < sleeper->sample_time())
    still.block(script, bdsm::kControlPeriod);
  REQUIRE(still->case_noise().idle());  // or the clear below would silence more than the strings
  still->clear();
  still.block(script, bdsm::kControlPeriod);

  const std::int64_t t = sleeper->sample_time();
  std::vector<At> next = {cc(t + 700, 64, 127), cc(t + 4000, 64, 0), cc(t + 9000, 64, 100)};
  bool heard_pedal = false;
  for (int b = 0; b < 30; ++b) {
    const std::size_t from = sleeper.out[0].size();
    sleeper.block(next, 480);
    still.block(next, 480);
    CHECK(sleeper->asleep());  // a pedal wakes no string
    heard_pedal = heard_pedal || peak(sleeper.out, from) > 0.0F;
  }
  CHECK(heard_pedal);
  CHECK(first_difference(sleeper, still) == -1);
  const std::int64_t u = sleeper->sample_time();
  next = {on(u + 5, 60, 80),   cc(u + 2000, 67, 127), on(u + 2100, 100, 60),
          cc(u + 5000, 64, 0), off(u + 5100, 60),     off(u + 6000, 100)};
  CHECK(sleeper->hold_silently(36, true));
  CHECK(still->hold_silently(36, true));
  sleeper.block(next, 9600);
  still.block(next, 9600);
  CHECK_FALSE(sleeper->asleep());
  CHECK(peak(sleeper.out, static_cast<std::size_t>(u)) > 0.01F);
  CHECK(first_difference(sleeper, still) == -1);
  // And asleep once more, having been awake.
  sleeper->hold_silently(36, false);
  CHECK(sleeper.to_sleep(next, u + kLongest));
}

// Claim: a damper on its way when the piano falls asleep arrives as it would have at rest, to the last bit.
// Method: a new piano sleeps at its second look; a pedal pressed or let go shortly before still moves the
// dampers at that very tick. Beside it a piano that does not sleep, stilled at the same sample; then notes to
// both. (What the dampers were given at that tick waited for the first step after the sleep, once. By then
// more had moved, the bridge's block was updated in another order, and the notes differed in their last
// bits.) The case is left out: the pedal's own noise would be silenced with the strings.
TEST_CASE("a pedal that moves as the piano falls asleep keeps the bits", "[piano][A4]") {
  constexpr std::int64_t kSecondLook = 4768;  // where a new piano sleeps, at the default hold
  struct Pedal {
    int value, lead;  // set to this, so many samples before
  };
  for (const Pedal& p : {Pedal{127, 420}, Pedal{0, 300}, Pedal{70, 600}, Pedal{80, 1000}}) {
    INFO("the pedal to " << p.value << ", " << p.lead << " samples before");
    const auto spec = piano_of(kNotes, -110.0);
    spec->case_noise = false;
    Rig<double> sleeper(*spec);
    spec->sleep = false;
    Rig<double> still(*spec);
    std::vector<At> script = {cc(kSecondLook - p.lead, 64, p.value), on(6000, 60, 90), on(6100, 36, 70),
                              on(8000, 60, 100), on(9000, 100, 100)};
    if (p.value == 0) script.push_back(cc(10, 64, 127));
    sleeper.block(script, static_cast<int>(kSecondLook));
    still.block(script, static_cast<int>(kSecondLook));
    REQUIRE_FALSE(sleeper->asleep());
    const std::uint64_t given = sleeper->dampers().commits();
    sleeper.block(script, bdsm::kControlPeriod);
    REQUIRE(sleeper->asleep());
    CHECK(sleeper->dampers().commits() > given);  // the dampers did move at this tick
    CHECK(sleeper->cluster().staged_strings() == 0);
    still->clear();
    still.block(script, bdsm::kControlPeriod);
    sleeper.block(script, 9600);
    still.block(script, 9600);
    CHECK(first_difference(sleeper, still) == -1);
    CHECK(peak(sleeper.out, 6000) > 0.01F);
  }
}

// Claim (B24, with sleep): the samples of a piano that falls asleep and wakes are the same however the stream
// is cut. Method: one render in blocks of the control period, others in blocks of 1, 7, 480 and drawn sizes;
// both channels, the books, and the state of sleep at the end.
TEST_CASE("sleep does not depend on how the stream is split into blocks", "[piano][A4][B24]") {
  const auto spec = piano_of(kNotes, -10.0);
  Rig<double> reference(*spec);
  REQUIRE(reference.to_sleep(chord(), kLongest));
  std::vector<At> script = chord();
  const std::int64_t t = reference->sample_time();
  for (const At& e : later(chord(), t + 1234)) script.push_back(e);
  while (reference->sample_time() < t + 12000) reference.block(script, bdsm::kControlPeriod);
  const std::int64_t end = reference->sample_time();
  for (const int size : {1, 7, 480, 0}) {
    INFO("blocks of " << size << " (0: drawn)");
    Rig<double> rig(*spec);
    std::mt19937 rng(11);
    while (rig->sample_time() < end) {
      const int n = size > 0 ? size : static_cast<int>(rng() % 700);
      rig.block(script, static_cast<int>(std::min<std::int64_t>(n, end - rig->sample_time())));
    }
    CHECK(first_difference(rig, reference) == -1);
    CHECK(rig->asleep() == reference->asleep());
    CHECK(rig->books().slept == reference->books().slept);
    CHECK(rig->books().thrown == reference->books().thrown);
    CHECK(rig->books().caught == reference->books().caught);
  }
}

// ===========================================================================================================
// A reset
// ===========================================================================================================

// Claim: after reset() the same events give a new piano's output, bit for bit, whatever was played before:
// dampers that moved and rounded the bridge's block as they did, hammers thrown again in flight, a soft
// pedal, a sleep. Method: a piece on a new piano; the same piece on one that has played it, let its keys and
// its pedal go, slept, and is reset in the middle of other notes. The energy after every block, and the
// books, too.
TEMPLATE_TEST_CASE("after a reset the piano is a new one, bit for bit", "[piano][A4][B25]", double, float) {
  using T = TestType;
  const auto spec = piano_of({30, 36, 48, 60, 72, 100}, 0.0);
  std::vector<At> piece = {cc(0, 64, 127)};
  for (const int note : {30, 36, 48, 60, 72, 100}) piece.push_back(on(5, note, 100));
  piece.push_back(on(40, 60, 30));
  piece.push_back(on(1500, 72, 20));
  piece.push_back(on(1700, 72, 127));
  piece.push_back(cc(2500, 67, 127));
  piece.push_back(on(2600, 48, 90));
  piece.push_back(cc(3000, 64, 0));
  piece.push_back(off(3100, 48));
  piece.push_back(cc(3500, 67, 0));
  piece.push_back(on(3600, 36, 110));
  piece.push_back(cc(5000, 64, 60));
  constexpr int kBlocks = 40, kSize = 240;  // what is compared
  std::vector<At> let_go = piece;
  let_go.push_back(cc(kBlocks * kSize, 64, 0));
  for (const int note : {30, 36, 60, 72, 100}) let_go.push_back(off(kBlocks * kSize, note));
  Rig<T> played(*spec);
  REQUIRE(played.to_sleep(let_go, kLongest));
  const std::int64_t t = played->sample_time();
  played.block({on(t + 3, 30, 90), cc(t + 100, 64, 127), on(t + 900, 60, 120)}, 1000);
  CHECK(played->hold_silently(48, true));
  played->reset();
  CHECK(played->sample_time() == 0);
  CHECK_FALSE(played->asleep());
  for (std::vector<float>& ch : played.out) ch.clear();
  for (std::vector<double>& x : played.exact) x.clear();
  Rig<T> fresh(*spec);
  int energies = 0;
  for (int b = 0; b < kBlocks; ++b) {
    played.block(piece, kSize);
    fresh.block(piece, kSize);
    energies += played->energy() == fresh->energy() ? 1 : 0;
  }
  CHECK(peak(fresh.out) > 0.1F);
  CHECK(first_difference(played, fresh) == -1);
  CHECK(energies == kBlocks);
  CHECK(played->books().thrown == fresh->books().thrown);
  CHECK(played->books().caught == fresh->books().caught);
}

// ===========================================================================================================
// To linger
// ===========================================================================================================

/// The default piano with middle C alone, and what it plays here: a soft short note, which is silent (-10 dB)
/// after a third of a second. These cases count time, and an awake piano's second takes the sanitizers
/// minutes.
std::unique_ptr<bdsm::PianoSpec> soon_silent() { return piano_of({60}, -10.0); }
std::vector<At> short_note() { return {on(3, 60, 20), off(1001, 60)}; }

// Claim: a piano that is to linger falls asleep by so much later than one that isn't; till then it goes on as
// that one would have if it had no sleep, which nobody hears; and a note begins the time anew. Method: the
// two side by side through a note and its decay, sample by sample and in blocks, until each sleeps; then
// both with a note and, while the one still lingers, another. The second time counts to a look more or less:
// one that has slept since the first note looks at other samples than one that has not.
TEST_CASE("a piano that lingers falls asleep by so much later", "[piano][A4]") {
  const std::unique_ptr<bdsm::PianoSpec> spec = soon_silent();
  spec->case_noise = false;
  spec->blocks = GENERATE(false, true);
  CAPTURE(spec->blocks);
  const std::int64_t look = std::llround(spec->sleep_hold_s * kFs);
  const double linger_s = 4.0 * spec->sleep_hold_s;
  const std::int64_t time = 4 * look;
  Rig<double> at_once(*spec), lingers(*spec);
  spec->sleep = false;
  Rig<double> awake(*spec);
  lingers->linger_for(linger_s);
  const std::vector<At> script = short_note();
  REQUIRE(at_once.to_sleep(script, kLongest));
  const std::int64_t slept = at_once->sample_time();
  REQUIRE(lingers.to_sleep(script, kLongest));
  CHECK(lingers->sample_time() == slept + time);
  while (awake->sample_time() < lingers->sample_time()) awake.block(script, bdsm::kControlPeriod);
  CHECK(first_difference(lingers, awake) >= slept + time - bdsm::kControlPeriod);
  CHECK(peak(lingers.out, static_cast<std::size_t>(slept - bdsm::kControlPeriod)) <= 0.3F);  // -10 dB

  // A note to each, and one more after half the time.
  std::int64_t second[2] = {};
  for (Rig<double>* const rig : {&at_once, &lingers}) {
    const std::int64_t from = (*rig)->sample_time();
    const std::vector<At> next = later(short_note(), from + slept + time / 2);
    std::vector<At> both = later(short_note(), from);
    both.insert(both.end(), next.begin(), next.end());
    bool between = false;
    while ((*rig)->sample_time() <= from + slept + time / 2) {  // the last one hears the second note begin
      rig->block(both, bdsm::kControlPeriod);
      between = between || (*rig)->asleep();
    }
    CHECK(between == (rig == &at_once));
    REQUIRE(rig->to_sleep(both, from + 2 * kLongest));
    second[rig == &lingers ? 1 : 0] = (*rig)->sample_time() - from;
  }
  CHECK(std::abs(second[1] - second[0] - time) <= look);
}

// Claim: a piano that is to linger for ever doesn't fall asleep; one that sleeps already wakes at once, at
// rest, so that it goes on giving silence and gives the next note the bits it has after a sleep; and once it
// is to linger for a time only, that counts from then, however long it has been silent. A time that is no
// number is none, and a reset leaves it. Method: two pianos asleep, one of them told so between two ticks;
// both go on for three looks, at each of which it would sleep, and with a note; and so once more with one
// that is reset.
TEST_CASE("a piano that lingers for ever does not sleep, and wakes if it does", "[piano][A4]") {
  const std::unique_ptr<bdsm::PianoSpec> spec = soon_silent();
  spec->blocks = GENERATE(false, true);
  CAPTURE(spec->blocks);
  const int look = static_cast<int>(std::lround(spec->sleep_hold_s * kFs));
  Rig<double> sleeper(*spec), roused(*spec);
  const std::vector<At> script = short_note();
  REQUIRE((sleeper.to_sleep(script, kLongest) && roused.to_sleep(script, kLongest)));
  for (Rig<double>* const rig : {&sleeper, &roused}) rig->block({}, 10);
  roused->linger_for(std::numeric_limits<double>::infinity());
  CHECK((sleeper->asleep() && !roused->asleep()));
  CHECK(roused->in_blocks() == spec->blocks);
  for (Rig<double>* const rig : {&sleeper, &roused}) rig->block({}, 3 * look + 22);
  CHECK((sleeper->asleep() && !roused->asleep()));
  const std::int64_t t = roused->sample_time();
  for (Rig<double>* const rig : {&sleeper, &roused})
    rig->block({on(t + 77, 60, 80), off(t + 4500, 60)}, 4800);
  CHECK(peak(roused.out, static_cast<std::size_t>(t)) > 0.01F);
  CHECK(first_difference(sleeper, roused) == -1);

  roused->reset();
  roused.block({}, 3 * look);
  CHECK_FALSE(roused->asleep());
  const double linger_s = 4.0 * spec->sleep_hold_s;
  roused->linger_for(linger_s);
  roused.block({}, 2 * look);
  roused->linger_for(linger_s);  // said again: the time runs on
  CHECK_FALSE(roused->asleep());
  roused.block({}, 4 * look);
  CHECK(roused->asleep());
  roused->linger_for(std::numeric_limits<double>::infinity());
  roused->linger_for(std::nan(""));
  roused.block({}, 2 * look + bdsm::kControlPeriod);
  CHECK(roused->asleep());
}
