// -- Tests / Piano, turned: what a player may change while the piano plays ----------------------------------
// OBJECT:    piano.hpp's set_control_params, set_half_pedal, set_una_corda_felt and set_damper_strength, and
//            the factor of assemblies/dampers.hpp that the last one sets.
// INVARIANT: a piano turned before it plays is the piano built with those numbers, bit for bit (to twelve
//            digits where the dampers' strength is turned to one that the strings' own partials are not made
//            for); one turned while it plays takes them at the next throw, release or control tick, never in
//            the middle of a hammer's flight, and its energy books stay closed; a number out of range changes
//            nothing. All of it holds for a piano that goes sample by sample and for one in blocks, and both
//            take a number at the same moment.
// ENFORCED:  test: this file, in the default test run.
// SEE:       piano.hpp ("What may be turned while it plays"); control_layer.hpp (the parameters' own rules);
//            test_grand_piano.cpp (a host's parameters, which end in these calls); test_piano.cpp (una corda,
//            the dampers and the books of a piano that nobody turns).
//
// The piano is described once (PianoSpec) and then played. Six of its numbers may change later: how a
// velocity becomes a hammer's speed, how a release becomes a damper's fall, what the sostenuto catches, where
// the pedal lifts, how soft the shifted hammer's felt is, how strong the dampers are. There are then two ways
// to the same instrument, a description with other numbers and a call, and the first case holds one against
// the other. It is the strictest thing to ask, and needs no second opinion about what the numbers mean: that
// is tested where the numbers live. The other cases look at the moment of the change.
//
// A piano in blocks (ADR-0017) carries its strings, felts and dampers in tables of its own, so whatever is
// turned has to reach those as well. So the cases run both ways, but for the one that reads what the dampers
// have applied to the cluster's strings: in blocks that is an earlier state.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr int kTick = bdsm::kControlPeriod;

// ===========================================================================================================
// A small piano, and what is played on it
// ===========================================================================================================

/// The keys: one string, two, three, three in sub-steps, and one without a damper.
const std::initializer_list<int> kNotes = {24, 36, 48, 60, 100};

/// A MIDI message at an absolute sample.
struct At {
  std::int64_t time = 0;       ///< the sample
  std::uint8_t bytes[3] = {};  ///< the message
};
At on(std::int64_t t, int note, int velocity) {
  return {t, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
At off(std::int64_t t, int note, int velocity) {
  return {t, {0x80, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
At cc(std::int64_t t, int controller, int value) {
  return {t, {0xB0, static_cast<std::uint8_t>(controller), static_cast<std::uint8_t>(value)}};
}

/// Key index of a note.
int index_of(int note) { return note - bdsm::PianoSpec::kLowestNote; }

/// The default piano with kNotes only, in blocks or sample by sample.
std::unique_ptr<bdsm::PianoSpec> small_piano(bool blocks) {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(kFs));
  spec->blocks = blocks;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
    spec->keys[k].present =
        std::find(kNotes.begin(), kNotes.end(), bdsm::PianoSpec::kLowestNote + k) != kNotes.end();
  spec->keys[index_of(60)].key.substeps = 2;
  return spec;
}

/// A piano, its memory, and what it has played: the channels, and in double, where a last bit shows, the
/// board's and the network's pressures at the first microphone.
template <class T>
struct Rig {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<T>> piano = std::make_unique<bdsm::Piano<T>>();
  std::vector<float> out[2];
  std::vector<double> exact[2];

  explicit Rig(const bdsm::PianoSpec& spec)
      : arena(std::make_unique<bdsm::HeapArena>(bdsm::Piano<T>::required_bytes(spec))) {
    REQUIRE(piano->init(*arena, spec) == bdsm::Status::ok);
    REQUIRE(piano->blocks_ready() == spec.blocks);
  }
  bdsm::Piano<T>* operator->() { return piano.get(); }

  /// `n` samples in one call, with the events of `script` that fall in them.
  template <bool Audit = false>
  void play(const std::vector<At>& script, int n) {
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
    const std::size_t end = at + static_cast<std::size_t>(n);
    for (std::vector<float>& x : out) x.resize(end);
    for (std::vector<double>& x : exact) x.resize(end);
    bdsm::PianoTelemetry record;
    record.board[0] = exact[0].data() + at;
    record.fdn[0] = exact[1].data() + at;
    piano->template process<Audit>(events.data(), static_cast<int>(events.size()), out[0].data() + at,
                                   out[1].data() + at, n, &record);
  }
  /// Sample 0 again, with nothing recorded.
  void restart() {
    piano->reset();
    for (std::vector<float>& x : out) x.clear();
    for (std::vector<double>& x : exact) x.clear();
  }
};

/// Whether two renders are the same, bit for bit (0 equals -0).
template <class T>
bool same(const Rig<T>& a, const Rig<T>& b) {
  return a.out[0] == b.out[0] && a.out[1] == b.out[1] && a.exact[0] == b.exact[0] && a.exact[1] == b.exact[1];
}

/// How far two renders of one length are apart: the largest difference of two samples of a pressure, as a
/// share of that pressure's largest one. (The channels are the pressures' sum, rounded to float.)
template <class T>
double apart(const Rig<T>& a, const Rig<T>& b) {
  double most = 0.0;
  for (int which = 0; which < 2; ++which) {
    const std::vector<double>& x = a.exact[which];
    const std::vector<double>& y = b.exact[which];
    REQUIRE(x.size() == y.size());
    double difference = 0.0, largest = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
      difference = std::fmax(difference, std::fabs(x[i] - y[i]));
      largest = std::fmax(largest, std::fabs(y[i]));
    }
    most = std::fmax(most, difference / largest);
  }
  return most;
}

/// The largest sample of the first channel.
template <class T>
float peak(const Rig<T>& r) {
  float p = 0.0F;
  for (const float v : r.out[0]) p = std::max(p, std::fabs(v));
  return p;
}

/// A piece in which every one of the six numbers has its part: strokes at several velocities, with the
/// shifted hammer and without; releases fast and slow; a pedal that stops half way; a sostenuto that goes
/// down while keys are held under the other pedal.
std::vector<At> piece() {
  return {on(0, 24, 100),    on(3, 36, 60),      on(5, 48, 30),     on(40, 60, 90),    on(41, 100, 70),
          off(1500, 36, 0),  off(1600, 48, 127), cc(2400, 67, 127), on(2500, 48, 90),  on(2510, 60, 40),
          on(2520, 36, 80),  cc(3000, 67, 0),    cc(3200, 64, 52),  off(3300, 24, 64), off(3310, 48, 20),
          cc(4000, 66, 127), off(4200, 36, 64),  off(4210, 60, 64), cc(4800, 64, 0),   cc(5600, 66, 0),
          on(6000, 48, 110)};
}
constexpr int kPiece = 8000;  ///< how much of it is compared [samples]

// ===========================================================================================================
// The six numbers, each by both ways
// ===========================================================================================================

/// One thing to turn: how a description says it, and how a call does.
struct Turn {
  const char* what;                    ///< for a message
  void (*describe)(bdsm::PianoSpec&);  ///< written into a spec
  template <class T>
  void turn(bdsm::Piano<T>& p) const {  ///< asked of a piano
    bdsm::PianoSpec s = p.spec();
    describe(s);
    CHECK(p.set_control_params(s.control.params));
    CHECK(p.set_half_pedal(s.control.pedals[0].curve));
    CHECK(p.set_una_corda_felt(s.una_corda_felt_scale));
    CHECK(p.set_damper_strength(s.damper_strength));
  }
};

/// The six, each alone.
const Turn kSingle[] = {
    {"touch",
     [](bdsm::PianoSpec& s) { s.control.params.touch = {.v_min_mps = 0.3, .v_max_mps = 8.0, .gamma = 1.7}; }},
    {"release", [](bdsm::PianoSpec& s) { s.control.params.release = {.slow_s = 0.2, .fast_s = 0.012}; }},
    {"sostenuto",
     [](bdsm::PianoSpec& s) { s.control.params.sostenuto_mode = bdsm::SostenutoMode::keys_down; }},
    {"half pedal", [](bdsm::PianoSpec& s) { s.control.pedals[0].curve = {.bite = 0.4, .width = 0.6}; }},
    {"una corda felt", [](bdsm::PianoSpec& s) { s.una_corda_felt_scale = 0.35; }},
    {"damper strength", [](bdsm::PianoSpec& s) { s.damper_strength = 2.3; }},
};
/// And all six at once.
const Turn kTogether{"all of them", [](bdsm::PianoSpec& s) {
                       for (const Turn& t : kSingle) t.describe(s);
                     }};
/// The usual numbers again.
const Turn kUsual{"the usual ones", [](bdsm::PianoSpec& s) {
                    s.control.params = {};
                    s.control.pedals[0].curve = {};
                  }};

}  // namespace

// Claim: a piano that is turned and then reset, or reset and then turned before anything is played, is the
// piano built with those numbers: the same samples, bit for bit, whatever it played before. And each number
// is heard in the piece, so the comparison sees it. Method: for each of the six and for all at once, a new
// piano of that description against one of the usual description that has played something else, is turned,
// reset, and plays the piece; the same with the reset first; and the usual piano as the control. All of it
// sample by sample, in blocks with every damper computed, and in blocks as a piano is played.
//
// The last form has one exception. A string whose damper rests on it goes by partials that init() has made
// for the strength of the spec (PianoSpec::own_partials). Under another strength its damper is computed. So
// a piano built with that strength and one turned to it take two ways to the same motion, and the last digits
// tell which: 5e-15 of the loudest sample in this piece.
TEMPLATE_TEST_CASE("a piano turned before it plays is the one built so, bit for bit", "[piano][A9]", double,
                   float) {
  using T = TestType;
  const int form = GENERATE(0, 1, 2);  // the three of the claim, in its order
  const bool blocks = form > 0, own_partials = form == 2;
  INFO("in blocks: " << blocks << ", with own partials: " << own_partials);
  const auto usual = small_piano(blocks);
  usual->own_partials = own_partials;
  REQUIRE(usual->control.pedals[0].role == bdsm::PedalRole::lift);
  Rig<T> untouched(*usual);
  untouched.play(piece(), kPiece);
  CHECK(peak(untouched) > 0.01F);
  std::vector<Turn> turns(std::begin(kSingle), std::end(kSingle));
  turns.push_back(kTogether);
  Rig<T> turned(*usual);
  for (const Turn& t : turns) {
    INFO(t.what);
    auto spec = std::make_unique<bdsm::PianoSpec>(*usual);
    t.describe(*spec);
    Rig<T> built(*spec);
    built.play(piece(), kPiece);
    CHECK_FALSE(same(built, untouched));
    for (const bool reset_first : {false, true}) {
      INFO("the reset first: " << reset_first);
      turned.play({on(turned->sample_time() + 7, 48, 100), cc(turned->sample_time() + 900, 64, 127)}, 2000);
      kUsual.turn(*turned.piano);  // so that only this turn is left
      if (reset_first) turned.restart();
      t.turn(*turned.piano);
      if (!reset_first) turned.restart();
      turned.play(piece(), kPiece);
      if (own_partials && spec->damper_strength != usual->damper_strength)
        CHECK(apart(turned, built) <= 1e-12);
      else
        CHECK(same(turned, built));
    }
  }
}

// Claim: a piano whose strings' own partials are made for the strength it is turned to
// (PianoSpec::own_partials_strength) is the one built with that strength, bit for bit in this form too; and
// at the usual strength, for which it then has none, it is the usual piano to twelve digits. Method: two keys
// struck while the other strings, shaken by the bridge, stay under their dampers, on both pairs. That the
// second pair differs in its last digits says that the strings of the first did go by their own partials.
TEMPLATE_TEST_CASE("a piano made for the strength it is turned to is the one built so", "[piano][A9]", double,
                   float) {
  using T = TestType;
  const std::vector<At> two_keys{on(0, 36, 90), on(5, 48, 70), off(3000, 48, 64)};
  const auto usual = small_piano(true);
  const auto strong = std::make_unique<bdsm::PianoSpec>(*usual);
  strong->damper_strength = 2.3;
  const auto to_be_turned = std::make_unique<bdsm::PianoSpec>(*usual);
  to_be_turned->own_partials_strength = 2.3;
  Rig<T> turned(*to_be_turned);

  CHECK(turned->set_damper_strength(2.3));
  turned.play(two_keys, kPiece);
  Rig<T> built(*strong);
  built.play(two_keys, kPiece);
  CHECK(same(turned, built));

  turned.restart();
  CHECK(turned->set_damper_strength(1.0));
  turned.play(two_keys, kPiece);
  Rig<T> plain(*usual);
  plain.play(two_keys, kPiece);
  CHECK_FALSE(same(turned, plain));
  CHECK(apart(turned, plain) <= 1e-12);
}

// Claim: a hammer in flight keeps the felt it was thrown with, and the next shifted throw has the new one,
// also when the last throw was shifted too; an ordinary throw has the ordinary felt. Method: the law of each
// of the key's contacts, for a host-rate key and one in sub-steps, after two shifted throws with a change of
// the felt between them, and after an ordinary one.
TEST_CASE("the shifted hammer's felt changes from one throw to the next", "[piano][A9][B3]") {
  const auto spec = small_piano(GENERATE(false, true));
  Rig<double> rig(*spec);
  const auto softness = [&](int note) {  // the felt's force over the ordinary one's, on the last string
    const int k = index_of(note);
    const bdsm::ContactLaw law = rig->contact_cluster(k).contact_law(rig->contact_id(k, rig->unison(k) - 1));
    return law.k / spec->keys[k].key.hammer.felt_law().k;
  };
  rig.play({cc(0, 67, 127), on(10, 48, 100), on(10, 60, 100)}, 20);
  for (const int note : {48, 60}) CHECK(std::fabs(softness(note) - 0.6) <= 1e-15);
  REQUIRE(rig->in_flight(index_of(48)));
  CHECK(rig->set_una_corda_felt(0.25));
  rig.play({}, 100);
  for (const int note : {48, 60}) CHECK(std::fabs(softness(note) - 0.6) <= 1e-15);
  rig.play({on(200, 48, 100), on(200, 60, 100)}, 100);
  for (const int note : {48, 60}) CHECK(std::fabs(softness(note) - 0.25) <= 1e-15);
  rig.play({cc(300, 67, 0), on(300, 48, 100), on(300, 60, 100)}, 100);
  for (const int note : {48, 60}) CHECK(softness(note) == 1.0);
}

// Claim: another strength reaches every damper that is on its strings with the next control tick, and no
// damper that is lifted; one half way down gets its half of it; and a damper that falls later falls with it.
// Method: the coefficient that the cluster has taken for each string (DamperDriver::applied) against the
// string's full one, before the tick, after it, and after a release.
TEST_CASE("the dampers' strength acts from the next tick on", "[piano][A9][B11]") {
  const auto spec = small_piano(false);
  Rig<double> rig(*spec);
  const auto share = [&](int note) {  // of the string's full coefficient
    const int s = rig->string_index(index_of(note), 0, 0);
    return rig->dampers().applied(s) / rig->dampers().full(s);
  };
  rig.play({on(0, 48, 90)}, kTick + 5);
  CHECK(share(36) == 1.0);
  CHECK(share(48) == 0.0);
  CHECK(rig->set_damper_strength(2.5));
  rig.play({}, kTick - 5);  // to the next tick, which has not come yet
  CHECK(share(36) == 1.0);
  rig.play({}, 1);
  CHECK(std::fabs(share(36) - 2.5) <= 1e-15);
  CHECK(std::fabs(share(24) - 2.5) <= 1e-15);
  CHECK(share(48) == 0.0);
  // Half way down its strings: the engagement's share of the new strength, whatever it is.
  const std::int64_t t = rig->sample_time();
  rig.play({off(t, 48, 64)}, 1300);
  const double down = rig->control().frame().engagement[rig->control().damper_of(48)];
  REQUIRE(down > 0.05);
  REQUIRE(down < 0.95);
  CHECK(std::fabs(share(48) - 2.5 * down) <= 1e-14);
  rig.play({}, 9600);
  CHECK(std::fabs(share(48) - 2.5) <= 1e-15);
  CHECK(rig->set_damper_strength(0.0));
  rig.play({}, kTick);
  CHECK(share(48) == 0.0);
  CHECK(rig->dampers().failed_commits() == 0);
  CHECK(rig->dampers().blocked_strings() == 0);
}

// Claim: a piano in blocks takes each number at the moment at which one that goes sample by sample takes it.
// Method: both play the piece, and every 370 samples, which is hardly ever a tick or a block's edge, both are
// turned: to one of the six numbers' other values, then back, one after the other. The pressures at the first
// microphone agree to rounding, over the loudest one. Measured on 2026-12-25: 1.6e-12 Pa apart, the loudest
// 1.4 Pa; and 0.04 Pa apart when a change of the dampers' strength was kept from the blocks.
TEST_CASE("a piano in blocks is turned at the same moments", "[piano][A9]") {
  Rig<double> by_sample(*small_piano(false));
  Rig<double> in_blocks(*small_piano(true));
  const std::vector<At> script = piece();
  constexpr int kStretch = 370;
  int turned = 0;
  for (int at = 0; at + kStretch <= kPiece; at += kStretch, ++turned) {
    const Turn& t = kSingle[static_cast<std::size_t>(turned / 2) % std::size(kSingle)];
    for (Rig<double>* const rig : {&by_sample, &in_blocks}) {
      (turned % 2 == 0 ? t : kUsual).turn(*rig->piano);
      rig->play(script, kStretch);
    }
    if (at > 0) CHECK(in_blocks->in_blocks());
  }
  double loudest = 0.0;
  double off = 0.0;
  for (const int part : {0, 1})
    for (std::size_t s = 0; s < by_sample.exact[part].size(); ++s) {
      loudest = std::max(loudest, std::fabs(by_sample.exact[part][s]));
      off = std::max(off, std::fabs(by_sample.exact[part][s] - in_blocks.exact[part][s]));
    }
  INFO("off by " << off << " Pa, the loudest " << loudest << " Pa");
  CHECK(off <= 1e-10 * loudest);
}

// Claim: a stronger damper stills its strings sooner. Method: the energy left in C3's strings 0.15 s after
// the damper has fallen, for five strengths. Measured on 2026-12-25, at strengths 0, 0.25, 0.5, 1 and 2: 16,
// 0.71, 0.092, 0.0023 and 0.00010 mJ, so each step leaves less than a seventh of the last.
TEST_CASE("a stronger damper stills a string sooner", "[piano][A9]") {
  const auto spec = small_piano(GENERATE(false, true));
  Rig<double> rig(*spec);
  double last = std::numeric_limits<double>::infinity();
  for (const double strength : {0.0, 0.25, 0.5, 1.0, 2.0}) {
    CHECK(rig->set_damper_strength(strength));
    rig.restart();
    rig.play({on(0, 48, 90), off(2400, 48, 127)}, 2400 + 1440 + 7200);  // its fall takes 30 ms
    const double left = rig->key_energy(index_of(48));
    INFO("strength " << strength << ": " << left << " J left");
    CHECK(left < last / 5.0);
    last = left;
  }
}

// Claim: another half-pedal curve acts on a pedal that is held, with the next tick. Method: the pedal at half
// its travel, where the usual curve has the dampers half lifted, and a curve that has them clear there.
TEST_CASE("the half pedal's curve acts on a pedal that is held", "[piano][A9][B12]") {
  const auto spec = small_piano(GENERATE(false, true));
  Rig<double> rig(*spec);
  rig.play({cc(0, 64, 64)}, 9600);
  const int d = rig->control().damper_of(36);
  CHECK(std::fabs(rig->dampers().engagement(d) - 0.5) < 0.05);
  CHECK(rig->set_half_pedal({.bite = 0.2, .width = 0.2}));
  rig.play({}, kTick);
  CHECK(rig->dampers().engagement(d) == 0.0);
  CHECK(rig->set_half_pedal({.bite = 0.8, .width = 0.2}));
  rig.play({}, kTick);
  CHECK(rig->dampers().engagement(d) == 1.0);
}

// Claim (T3): the energy books close over a performance in which all of it is turned again and again, to the
// bound of a performance that nobody turns; nothing that is turned does work on the strings. Method: the
// audited step, and every 700 samples other numbers, their extremes among them. Measured on 2026-12-25:
// 1.8e-15 at the worst step, and 2.2e-15 J off the books of 3.5 J that went through.
TEST_CASE("the energy books close while a piano is turned", "[piano][A9][T3]") {
  const auto spec = small_piano(GENERATE(false, true));
  Rig<double> rig(*spec);
  const std::vector<At> script = piece();
  const double strengths[] = {4.0, 0.0, 1.0, 0.3, 2.0};
  const double felts[] = {0.1, 1.0, 0.6};
  const bdsm::LiftCurve curves[] = {{.bite = 0.5, .width = 0.01}, {.bite = 0.3, .width = 0.6}, {}};
  for (int i = 0; i < 12; ++i) {
    const auto pick = [i](const auto& from) { return from[static_cast<std::size_t>(i) % std::size(from)]; };
    bdsm::ControlParams params;
    params.touch.gamma = i % 2 == 0 ? 0.25 : 4.0;
    params.touch.v_max_mps = 12.0;
    params.release = {.slow_s = 0.01, .fast_s = 0.005};
    CHECK(rig->set_control_params(params));
    CHECK(rig->set_damper_strength(pick(strengths)));
    CHECK(rig->set_una_corda_felt(pick(felts)));
    CHECK(rig->set_half_pedal(pick(curves)));
    rig.play<true>(script, 700);
  }
  const bdsm::PianoBooks& books = rig->books();
  INFO("max step error " << books.max_step_error << ", off the books by "
                         << rig->energy() - books.expected_energy() << " J of " << books.turnover());
  CHECK(books.max_step_error <= 1e-9);
  CHECK(std::fabs(rig->energy() - books.expected_energy()) <= 1e-10 * books.turnover());
  CHECK(books.parametric == 0.0);
  CHECK(books.dampers > 0.0);
  CHECK(rig->solver_failures() == 0);
}

// Claim: a number out of range is refused and changes nothing; a piano that was never built refuses all.
// Method: bad numbers in the middle of the piece, and the bits of a piano that was asked nothing.
TEST_CASE("a piano refuses what is out of range", "[piano][A9]") {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInf = std::numeric_limits<double>::infinity();
  const auto spec = small_piano(GENERATE(false, true));
  Rig<double> asked(*spec);
  Rig<double> left_alone(*spec);
  asked.play(piece(), 3000);
  left_alone.play(piece(), 3000);
  bdsm::ControlParams bad;
  bad.touch.gamma = 0.0;
  CHECK_FALSE(asked->set_control_params(bad));
  CHECK_FALSE(asked->set_half_pedal({.bite = 1.1, .width = 0.2}));
  CHECK_FALSE(asked->set_half_pedal({.bite = 0.5, .width = kNan}));
  for (const double scale : {0.0, -0.5, 1.01, kNan}) CHECK_FALSE(asked->set_una_corda_felt(scale));
  for (const double factor : {-0.1, 2.0 * bdsm::PianoSpec::kMaxDamperStrength, kNan, kInf})
    CHECK_FALSE(asked->set_damper_strength(factor));
  asked.play(piece(), kPiece - 3000);
  left_alone.play(piece(), kPiece - 3000);
  CHECK(same(asked, left_alone));

  const auto none = std::make_unique<bdsm::Piano<double>>();
  CHECK_FALSE(none->set_control_params({}));
  CHECK_FALSE(none->set_half_pedal({}));
  CHECK_FALSE(none->set_una_corda_felt(0.6));
  CHECK_FALSE(none->set_damper_strength(1.0));
}
