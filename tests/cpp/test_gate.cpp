// -- Tests / The accuracy gate, and the exact step that it judges by ----------------------------------------
// OBJECT:    exact/dd.hpp (numbers of 32 digits), exact/exact_step.hpp (the coupled step written a second
//            time, in them) and exact/gate.hpp (the rule by which another form of the step is let in).
// INVARIANT: what the three headers state.
// ENFORCED:  test: this file, in the default test run, on a piano of seven keys. The cases tagged [.gate] put
//            the whole piano through the gate. They take minutes, so they are hidden and run by name:
//            test_gate "[.gate]".
// SEE:       ADR-0003 2.1 and 7.3, ADR-0015 7, ADR-0017 8 (step 1) and 9 (LV1).
//
// How a referee is tested. The exact step is right if it is the engine's step, so it must agree with the
// engine as far as a double's 16 digits go. That alone would not show an error which both make. So its energy
// is balanced as well, which no wrong term survives, and its own rounding is measured by adding everything up
// in the reverse order. The gate is right if it lets the engine itself through and stops a step that is
// worse. The steps that are worse are made here, each with one error of known size, and the gate has to name
// the quantity that the error touches.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/contact.hpp"

#include "exact/dd.hpp"
#include "exact/exact_step.hpp"
#include "exact/gate.hpp"

namespace {

using namespace bdsmtest::exact;

/// Full length in every build but the sanitizers' (no NDEBUG), where a sample takes thirty times as long.
#ifdef NDEBUG
constexpr bool kFull = true;
#else
constexpr bool kFull = false;
#endif

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// Seven keys from C2 to C8. At 48 kHz four of their hammers go at the host's rate and three in two small
/// steps (C8's in three at 44.1 and 96 kHz). C2 has two wound strings, the others three plain ones; C8 has no
/// damper.
const std::vector<int> kKeys{36, 48, 60, 67, 76, 88, 108};

/// The default piano with these keys only, or with all of them for an empty list; sample by sample, as the
/// engine that the gate measures against.
std::unique_ptr<bdsm::PianoSpec> piano_of(const std::vector<int>& notes, double fs = 48000.0) {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(fs));
  spec->blocks = false;
  if (!notes.empty())
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      spec->keys[k].present =
          std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  return spec;
}

/// The scenes of strings in blocks (ADR-0017's LV1, and one of LV5's) that throw no hammer in a run.
std::vector<Scene> scenes(const std::vector<int>& keys, double fs = 48000.0) {
  return {ringing(keys, fs), held(keys, fs), struck(keys, fs), let_go(keys, fs), pedal_moves(keys, fs)};
}
/// Those that throw some.
std::vector<Scene> scenes_with_blows(const std::vector<int>& keys, double fs = 48000.0) {
  return {struck_within(keys, fs), three_blows(keys, fs)};
}

/// Whether two numbers agree to `digits` of the first one.
bool agree(dd a, dd b, double digits) {
  return std::fabs(value(a - b)) <= std::pow(10.0, -digits) * std::fabs(value(a));
}

/// The largest difference between two recordings of a quantity, over the largest value of the second one (0
/// for a quantity that is zero throughout).
double difference(const std::vector<dd>& a, const std::vector<dd>& b) {
  REQUIRE(a.size() == b.size());
  double off = 0.0, peak = 0.0;
  for (std::size_t i = 0; i < b.size(); ++i) {
    off = std::max(off, std::fabs(value(a[i] - b[i])));
    peak = std::max(peak, std::fabs(value(b[i])));
  }
  return peak > 0.0 ? off / peak : off;
}

/// A piano that has played what comes before a run of `scene`, and what happens in the run.
struct Start {
  std::unique_ptr<bdsm::PianoSpec> spec;
  Player player;
  Inputs inputs;

  Start(const Scene& scene, int run, double fs = 48000.0) : spec(piano_of(kKeys, fs)), player(*spec) {
    REQUIRE(player.ready());
    for (int i = 0; i <= run; ++i) {
      std::vector<Event> before;
      inputs.events.clear();
      for (Event e : scene.play(i)) {
        if (e.at >= 0) {
          inputs.events.push_back(e);
          continue;
        }
        e.at += scene.lead;
        before.push_back(e);
      }
      player.play(before, scene.lead);
    }
  }
  /// The exact step from here, with the hammers that the run will throw.
  template <class R>
  [[nodiscard]] CoupledStep<R> step(Order order = Order::as_listed) const {
    return take_over<R>(player.piano(), order, player.felts_thrown(inputs.events));
  }
};

}  // namespace

// ===========================================================================================================
// Numbers of 32 digits
// ===========================================================================================================

/// Identities that hold for real numbers, on numbers whose digits fill both halves.
TEST_CASE("32 digits: sums, products, quotients and roots", "[gate]") {
  const dd third = dd(1.0) / dd(3.0), seventh = dd(1.0) / dd(7.0);
  CHECK(agree(third * dd(3.0), 1.0, 31.0));
  CHECK(agree(third * seventh * dd(21.0), 1.0, 31.0));
  CHECK(agree(third - seventh, dd(4.0) / dd(21.0), 31.0));
  CHECK(agree((third + seventh) * (third - seventh), third * third - seventh * seventh, 30.0));
  CHECK(agree(root(dd(2.0)) * root(dd(2.0)), 2.0, 31.0));
  CHECK(value(root(dd(0.0))) == 0.0);
  // What a double loses: 1 + 2^-80 - 1.
  const double tiny = std::ldexp(1.0, -80);
  CHECK(value((dd(1.0) + dd(tiny)) - dd(1.0)) == tiny);
  // The order looks at the second half where the first ones are equal.
  CHECK(dd(1.0) < dd(1.0) + dd(tiny));
  CHECK(dd(1.0) - dd(tiny) < dd(1.0));
  CHECK_FALSE(dd(1.0) + dd(tiny) <= dd(1.0));
  CHECK(magnitude(dd(-2.0, 1e-20)) == dd(2.0, -1e-20));
}

/// Constants known to more than 32 digits (e and log 10 as the sum of two doubles), and the functions against
/// each other over the range that a felt's compressions and exponents take.
TEST_CASE("32 digits: exp, log and pow", "[gate]") {
  CHECK(agree(exponential(1.0), dd(2.718281828459045091e+00, 1.445646891729250158e-16), 30.0));
  CHECK(agree(logarithm(10.0), dd(2.302585092994045901e+00, -2.170756223382249351e-16), 30.0));
  CHECK(agree(power(dd(2.0), dd(0.5)), root(dd(2.0)), 30.0));
  for (const double x : {3e-9, 1e-6, 4.7e-4, 0.3, 1.0, 7.5, 1e4}) {
    INFO("x " << x);
    CHECK(std::fabs(value(logarithm(exponential(dd(x).hi < 600.0 ? dd(x) : dd(1.0))) -
                          (x < 600.0 ? x : 1.0))) <= 1e-30 * std::max(x, 1.0));
    CHECK(agree(power(dd(x), dd(2.5)) * power(dd(x), dd(1.5)), dd(x) * dd(x) * dd(x) * dd(x), 29.0));
    CHECK(agree(power(dd(x), dd(1.0) / dd(3.0)) * power(dd(x), dd(2.0) / dd(3.0)), x, 29.0));
  }
}

// ===========================================================================================================
// The exact step
// ===========================================================================================================

/// The two ways to the elastic force, the quotient and the sum for near compressions, meet where one takes
/// over from the other; and the law is the engine's.
TEST_CASE("The exact step's felt law is the engine's, and has no seam", "[gate]") {
  const bdsm::ContactLaw felt = bdsm::ContactLaw::from_reference(30.0, 4e-4, 2.7, 0.8);
  const Law<dd> law(felt);
  for (const double e : {0.019, 0.004, 5e-4, 1e-5}) {
    const double m = 3e-4;
    INFO("half the difference over the mean " << e);
    // The quotient loses the digits that the two potentials have in common.
    CHECK(agree(law.elastic(m * (1.0 - e), m * (1.0 + e)), law.elastic(m * (1.0 - e), m * (1.0 + e), 0.0),
                29.0 + std::log10(e)));
  }
  const double tau = 1.0 / 96000.0;
  for (const auto& [d0, d1] : {std::tuple{-1e-5, 2e-5}, std::tuple{1e-4, 1.1e-4}, std::tuple{3e-4, 2.9999e-4},
                               std::tuple{2e-4, -1e-6}, std::tuple{2e-4, 1e-4}, std::tuple{-1e-5, -2e-6}}) {
    INFO("from " << d0 << " to " << d1);
    const auto mine = law.push(d0, d1, tau);
    const auto engine = felt.eval(d0, d1, tau);
    CHECK(std::fabs(value(mine.force) - engine.phi) <= 1e-11 * engine.phi);
    CHECK(std::fabs(value(mine.slope) - engine.dphi) <= 1e-3 * std::fabs(engine.dphi));
  }
}

/// Ten milliseconds from three states of each scene: engine and exact step, written apart, agree to rounding.
TEST_CASE("The exact step is the engine's, but for rounding", "[gate]") {
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const int samples = kFull ? 480 : 48;
  for (const Scene& scene : scenes(kKeys, fs)) {
    INFO(scene.name << " at " << fs << " Hz");
    Start start(scene, 1, fs);
    CoupledStep<dd> exact = take_over<dd>(start.player.piano());
    CoupledStep<double> doubles = take_over<double>(start.player.piano());
    REQUIRE(exact.refusal() == "");
    REQUIRE(exact.rows() == start.player.cluster().host_ports());
    CHECK(exact.felts().empty() != scene.name.starts_with("struck"));
    const Motion engine = start.player.record(start.inputs, samples, exact.felts());
    const Motion truth = follow(exact, start.inputs, samples);
    const Motion plain = follow(doubles, start.inputs, samples);
    CHECK(difference(engine.bridge, truth.bridge) < 2e-13);
    CHECK(difference(engine.force, truth.force) < 1e-11);
    CHECK(difference(engine.sound, truth.sound) < 1e-12);
    if (kFull && scene.name == "struck and let go at once") CHECK(exact.meetings() > 0);
    // The same equations in doubles, their sums as they come: rounding of the same size.
    CHECK(difference(plain.bridge, truth.bridge) < 2e-13);
    CHECK(difference(plain.force, truth.force) < 1e-11);
  }
}

/// The energy of every sample is that of the sample before less the losses, to the sixteenth digit, which is
/// as far as the plan's own rounded numbers go together; and a string that goes the sample in one piece, its
/// end moving, arrives where the two parts of the step bring it.
TEST_CASE("The exact step closes its energy balance", "[gate]") {
  for (const Scene& scene : scenes(kKeys)) {
    INFO(scene.name);
    Start start(scene, 0);
    CoupledStep<dd> exact = take_over<dd>(start.player.piano());
    REQUIRE(exact.refusal() == "");
    const int samples = kFull ? 240 : 48;
    (void)start.player.record(start.inputs, samples, exact.felts());
    std::size_t next = 0;
    double error = 0.0, mismatch = 0.0;
    for (int i = 0; i < samples; ++i) {
      for (; next < start.inputs.dampers.size() && start.inputs.dampers[next].at == i; ++next)
        exact.set_dampers(start.inputs.dampers[next].strength);
      const auto balance = exact.balance();
      error = std::max(error, balance.error);
      mismatch = std::max(mismatch, balance.mismatch);
    }
    CHECK(error < 1e-16);
    CHECK(mismatch < 1e-28);
  }
}

/// The step's rounding, by adding up everything in the reverse order: some fifteen digits below what the gate
/// has to tell apart. ADR-0003 7.3 asks for a hundred times below it.
TEST_CASE("The exact step's own error", "[gate]") {
  const int samples = kFull ? 480 : 48;
  for (const Scene& scene : scenes(kKeys)) {
    INFO(scene.name);
    Start start(scene, 2);
    CoupledStep<dd> forward = take_over<dd>(start.player.piano());
    CoupledStep<dd> backward = take_over<dd>(start.player.piano(), Order::reversed);
    REQUIRE(backward.refusal() == "");
    (void)start.player.record(start.inputs, samples, forward.felts());
    const Motion a = follow(forward, start.inputs, samples);
    const Motion b = follow(backward, start.inputs, samples);
    CHECK(difference(b.bridge, a.bridge) < 1e-29);
    CHECK(difference(b.sound, a.sound) < 1e-28);
    CHECK(difference(b.force, a.force) < 1e-28);
    CHECK(forward.felt_miss() < 1e-27);
    // The same numbers of the state in both, though the one holds them in the reverse order.
    const auto x = forward.state(), y = backward.state();
    REQUIRE(x.x.size() == y.x.size());
    CHECK(x.scale == y.scale);
    CHECK(difference(y.x, x.x) < 1e-28);
  }
}

/// Hammers thrown in the run: at rest before, on their way back, with the una corda pedal (run 3 of the first
/// scene), on strings that ring already. The exact step throws them as the engine does, balances its energy
/// from each throw on, and loses no digit by it. The engine is off by up to 1e-11 here, more than after a
/// throw before the run: it keeps a resting hammer a metre away, a metre's last digit is 1e-16 m, and the
/// felt gives way by a ten-thousandth of a metre.
TEST_CASE("The exact step follows hammers thrown in the run", "[gate]") {
  for (const Scene& scene : scenes_with_blows(kKeys))
    for (const int run : {0, 3}) {
      INFO(scene.name << ", run " << run);
      Start start(scene, run);
      CoupledStep<dd> exact = start.step<dd>(), backward = start.step<dd>(Order::reversed);
      REQUIRE(exact.refusal() == "");
      const int samples = !kFull ? 48 : scene.length < 1000 ? 480 : 1500;
      const Motion engine = start.player.record(start.inputs, samples, exact.felts());
      REQUIRE(start.inputs.hammers.size() >= 3);
      if (scene.name == "struck at any sample")
        CHECK(start.inputs.hammers[0].how.first == (run == 3 ? 1 : 0));
      const Motion truth = follow(exact, start.inputs, samples);
      CHECK(difference(engine.bridge, truth.bridge) < 3e-11);
      CHECK(difference(engine.force, truth.force) < 3e-11);
      CHECK(difference(engine.sound, truth.sound) < 3e-11);
      const Motion again = follow(backward, start.inputs, samples);
      CHECK(difference(again.bridge, truth.bridge) < 1e-28);
      CHECK(difference(again.force, truth.force) < 1e-27);

      // The balance, sample by sample.
      Start twin(scene, run);
      CoupledStep<dd> audited = twin.step<dd>();
      std::size_t dampers = 0, hammers = 0;
      double error = 0.0;
      for (int i = 0; i < samples; ++i) {
        for (; dampers < start.inputs.dampers.size() && start.inputs.dampers[dampers].at == i; ++dampers)
          audited.set_dampers(start.inputs.dampers[dampers].strength);
        for (; hammers < start.inputs.hammers.size() && start.inputs.hammers[hammers].at == i; ++hammers)
          audited.strike(start.inputs.hammers[hammers].how);
        error = std::max(error, audited.balance().error);
      }
      CHECK(hammers == start.inputs.hammers.size());
      CHECK(error < 1e-16);
    }
}

/// What it does not know it refuses, and says why.
TEST_CASE("The exact step refuses what it cannot follow", "[gate]") {
  const bdsm::Cluster<double> nothing;
  CHECK(CoupledStep<dd>(nothing).refusal() == "the cluster is not prepared");
  // At 16 kHz the strings of C8 have too few partials left for the hammer to keep its touches (ADR-0016).
  const auto spec = piano_of({108}, 16000.0);
  Player low(*spec);
  REQUIRE(low.ready());
  low.play({note_on(0, 108, 90)}, 1);
  const std::string why = take_over<dd>(low.piano()).refusal();
  INFO(why);
  CHECK(why.find("does not keep its touches") != std::string::npos);
}

// ===========================================================================================================
// The gate
// ===========================================================================================================

/// The rule on numbers made up on both sides of every limit.
TEST_CASE("The gate: the rule, limit by limit", "[gate]") {
  const Rule rule;
  // `spread`: the runs' ratios lie by turns so much above and below the mean.
  const auto play = [&rule](double mean, double spread, int runs) {
    Tally t(rule);
    for (int i = 0; i < runs; ++i) {
      t.add("a", "rms", 1.0, mean + (i % 2 == 0 ? spread : -spread));
      t.close_run(0, 0);
    }
    return t;
  };
  CHECK(play(1.0, 0.0, 40).verdict().result == Result::passed);
  CHECK(play(1.09, 0.02, 40).verdict().result == Result::passed);
  // Above the limit by less than the uncertainty, which is 2 x 0.2 / sqrt(39): it may be chance.
  CHECK(play(1.13, 0.2, 40).verdict().result == Result::passed);
  CHECK(play(1.18, 0.2, 40).verdict().result == Result::failed);
  // Uncertain: more runs, and with 200 of them it is told.
  CHECK(play(1.0, 0.6, 40).verdict().result == Result::open);
  CHECK(play(1.0, 0.6, 40).wants_more());
  CHECK(play(1.0, 0.6, 200).verdict().result == Result::passed);
  CHECK(play(1.0, 0.9, 200).verdict().result == Result::open);
  CHECK_FALSE(play(1.0, 0.9, 200).wants_more());
  CHECK(play(1.0, 0.0, 39).wants_more());
  CHECK_FALSE(play(1.0, 0.0, 40).wants_more());

  SECTION("an error that comes in one run of forty") {
    Tally t(rule);
    for (int i = 0; i < 40; ++i) {
      t.add("a", "largest", 1.0, i == 7 ? 5.5 : 0.9);
      t.close_run(0, 0);
    }
    const Verdict v = t.verdict();
    CHECK(v.result == Result::failed);
    REQUIRE(v.reasons.size() == 1);
    CHECK(v.reasons[0].find("a largest: in its worst run 5.5 times") == 0);
  }
  SECTION("an error where the engine has none, and a number that is none") {
    for (const double x : {1e-30, std::numeric_limits<double>::quiet_NaN()}) {
      Tally t(rule);
      t.add("a", "rms", 0.0, x);
      t.close_run(0, 0);
      CHECK(t.verdict().result == Result::failed);
    }
    Tally t(rule);
    t.add("a", "rms", 0.0, 0.0);
    t.add("a", "rms", 0.0, 0.0);
    t.close_run(0, 0);
    CHECK(t.verdict().result == Result::passed);
  }
  SECTION("more solves missed than the engine's") {
    Tally t = play(1.0, 0.0, 40);
    t.close_run(3, 3);
    CHECK(t.verdict().result == Result::passed);
    t.close_run(0, 1);
    CHECK(t.verdict().result == Result::failed);
  }
  SECTION("the reasons name each quantity once, by its worst cell") {
    Tally t(rule);
    for (int i = 0; i < 40; ++i) {
      t.add("a", "over 1 ms, rms", 1e-16, 1e-16);
      t.add("a", "over 20 ms, rms", 1e-16, 3e-16);
      t.add("a", "over 20 ms, largest", 1e-15, 2e-15);
      t.add("b", "rms", 1e-16, 1e-16);
      t.close_run(0, 0);
    }
    const Verdict v = t.verdict();
    REQUIRE(v.reasons.size() == 1);
    CHECK(v.reasons[0] ==
          "a over 20 ms, rms: 3.00 +- 0.00 times the engine's error, and 1.1 is the most. Of the largest "
          "value it "
          "is 3.0e-16, the engine's 1.0e-16");
  }
}

/// The engine is as good as itself: a second piano that plays the same notes has the same errors, in every
/// quantity and scene, to the last bit.
TEST_CASE("The gate: the engine against itself passes", "[gate]") {
  Rule rule;
  if (!kFull) rule.starts = 2;
  const auto spec = piano_of(kKeys);
  for (Scene& scene : scenes(kKeys)) {
    scene.length = kFull ? 480 : 96;
    Twin twin(*spec);
    const Verdict v = run_gate(scene, *spec, twin, rule);
    INFO(v.text());
    CHECK(v.result == Result::passed);
    CHECK(v.runs == rule.starts);
    // Bridge and microphones over two stretches, the state, and in the struck scene the forces.
    CHECK(std::count(v.table.begin(), v.table.end(), '\n') == (scene.name.starts_with("struck") ? 15 : 11));
    CHECK(v.table.find("  1.000 +- 0.000 ") != std::string::npos);
  }
}

/// Every felt stiffer by a trillionth, in a step that is exact otherwise: the forces fail, and with them all
/// that follows from them. Where no hammer strikes the step is exact, and passes.
TEST_CASE("The gate: felts stiffer by 1e-12 fail, by name", "[gate]") {
  Rule rule;
  if (!kFull) rule.starts = 2;
  const auto spec = piano_of(kKeys);
  Stepped<dd> candidate([](CoupledStep<dd>& s) { s.stiffen_felts(1e-12); });
  Scene hit = struck(kKeys, 48000.0);
  hit.length = kFull ? 480 : 96;
  const Verdict v = run_gate(hit, *spec, candidate, rule);
  INFO(v.text());
  CHECK(v.result == Result::failed);
  CHECK(v.text().find("the felts' forces over ") != std::string::npos);
  // How much: a force that grows with d^2.5 or so against a string that gives way changes by less than its
  // stiffness does. The table has it in the third column of errors.
  CHECK(v.text().find("times the engine's error, and 1.1 is the most") != std::string::npos);

  Stepped<dd> again([](CoupledStep<dd>& s) { s.stiffen_felts(1e-12); });
  Scene calm = ringing(kKeys, 48000.0);
  calm.length = kFull ? 480 : 96;
  const Verdict w = run_gate(calm, *spec, again, rule);
  INFO(w.text());
  CHECK(w.result == Result::passed);
}

/// The square of every string partial's pitch kept to 48 bits of 53: hardly more than the engine's rounding
/// in the first millisecond, but it goes the same way in every period, and over 20 ms the bridge fails.
TEST_CASE("The gate: pitches 5 bits coarser fail over the longer stretch", "[gate]") {
  if (!kFull) SKIP("needs runs of 20 ms, too long for this build");
  const auto spec = piano_of(kKeys);
  Stepped<dd> candidate([](CoupledStep<dd>& s) { s.coarsen_pitches(48); });
  const Verdict v = run_gate(held(kKeys, 48000.0), *spec, candidate);
  INFO(v.text());
  CHECK(v.result == Result::failed);
  CHECK(std::any_of(v.reasons.begin(), v.reasons.end(),
                    [](const std::string& r) { return r.find("the bridge over 20 ms, ") == 0; }));
}

/// The whole piano at every rate, the engine against itself: how large the engine's own errors are, printed.
/// Whoever changes the step puts the new form in the Twin's place. Hidden: some minutes.
TEST_CASE("The gate on the whole piano", "[.gate]") {
  std::vector<int> all;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) all.push_back(bdsm::PianoSpec::kLowestNote + k);
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const auto spec = piano_of({}, fs);
  for (const Scene& scene : scenes(all, fs)) {
    Twin twin(*spec);
    const Verdict v = run_gate(scene, *spec, twin);
    std::printf("%s\n", v.text().c_str());
    CHECK(v.result == Result::passed);
  }
}

/// Ten calm seconds, for an error that always goes the same way and is too small for any shorter run
/// (ADR-0015 7). Two runs, a trial: an hour on the whole piano, so it has the seven keys.
TEST_CASE("The gate over ten calm seconds", "[.gate]") {
  const auto spec = piano_of(kKeys);
  Scene calm = ringing(kKeys, 48000.0);
  calm.length = 480000;
  Rule rule;
  rule.starts = 2;
  Twin twin(*spec);
  const Verdict v = run_gate(calm, *spec, twin, rule);
  std::printf("%s\n", v.text().c_str());
  CHECK(v.result == Result::passed);
}
