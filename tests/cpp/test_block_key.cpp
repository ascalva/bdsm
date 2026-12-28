// -- Tests / struck keys in blocks: the felt's law, the solve, the gate, the books --------------------------
// OBJECT:    the tests of junctions/block_key.hpp (a key whose hammer is followed small step by small step
//            while its strings go in blocks) and of the felt's law as it reads it (SmallStepLaw in
//            junctions/contact.hpp).
// INVARIANT: the reference is never the code under test: the law and the forces of single steps are found
//            again in numbers of 32 digits, and struck keys play among the strings and the bridge of the
//            exact step (exact/exact_step.hpp), which follows their hammers too, in its own way.
// ENFORCED:  test: this file, in the default test run, on pianos of a few keys. The case tagged [.gate] puts
//            all 88 keys through the gate at every rate; it takes minutes and is run by name:
//            test_block_key "[.gate]".
// SEE:       ADR-0017 3.3, 9 (LV1, LV2 and LV3 for struck keys) and A.2; exact/gate.hpp (the rule and the
//            scenes), exact/keys_in_blocks.hpp (the candidate); test_block_dampers.cpp and
//            test_block_strings.cpp (the same strings when no hammer is near); test_gate.cpp (the exact
//            step's own tests, with hammers thrown in the run).
//
// What could go wrong, and which case would show it.
//
//   the law: a wrong term of the series, a seam where the        "the felt's law in small steps is the law"
//   quotient takes over, digits lost
//   the solve: a wrong line of the matrix, a solution missed or  "a hammer's felts are solved", "struck
//   taken too early, the slower way not needed or not there      keys pass the gate"
//   the geometry: a sign, a share, a gap; what the damper does   "struck keys pass the gate" (every run ends
//   in the hammer's small step; a blow in the middle of a block  with the state of every partial)
//   a hammer that is taken away too early, or stays too long     "a hammer that comes back"
//   what enters the strings is not what the hammer lost          "an audited block balances"
//   the state inside a block, when somebody asks for it          "a block that ends early"
//   what is left of a block that nobody closes                   "a dropped block leaves nothing behind"
//   what is left of a block that is gone through again           "a block again"
//   the last moves of a bridge that is solved once a block       "the bridge's last word", "the last
//                                                                word under a hammer"
//   a sum whose order depends on the vectors' width              "the same bits at width 1"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_message.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/junctions/block_damper.hpp"
#include "bdsm/junctions/block_key.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/rt/arena.hpp"

#include "block_rig.hpp"
#include "exact/dd.hpp"
#include "exact/exact_step.hpp"
#include "exact/gate.hpp"
#include "exact/keys_in_blocks.hpp"
#include "rt_probe.hpp"

namespace {

using namespace bdsmtest::exact;
using bdsm::BlockDampedString;
using bdsm::BlockKey;
using bdsm::ContactLaw;
using bdsm::FeltStep;
using bdsm::kMaxHammerFelts;
using bdsm::SmallStepLaw;
using bdsm::Status;

using blockrig::Dd;
using blockrig::Eight;
using blockrig::ExactDamped;
using blockrig::kFs;
using blockrig::kFull;
using blockrig::Sixteen;
using blockrig::state_error;
using blockrig::ThirtyTwo;

constexpr double kT = 1.0 / kFs;

// ===========================================================================================================
// Helpers
// ===========================================================================================================

/// The gate's seven keys (test_gate.cpp): hammers at the host's rate and in small steps, wound and plain
/// strings, two and three to a note; C8 has no damper.
const std::vector<int> kKeys{36, 48, 60, 67, 76, 88, 108};

/// The default piano with these keys only, or with all of them for an empty list; sample by sample, because
/// it is what the keys in blocks are compared with.
std::unique_ptr<bdsm::PianoSpec> piano_of(const std::vector<int>& notes, double fs = kFs) {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(fs));
  spec->blocks = false;
  if (!notes.empty())
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      spec->keys[k].present =
          std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  return spec;
}

/// The keys that the cases on single ones take: A0 has one string, A1 two, the others three; F6 goes in two
/// small steps a sample, and has the piano's highest damper; A#6 goes in four, as no other key does; it and
/// C8 have no damper.
const std::vector<int> kWorkshop{21, 33, 60, 89, 94, 108};

/// Their strings.
const bdsm::Piano<double>& workshop() {
  static const auto spec = piano_of(kWorkshop);
  static bdsm::HeapArena arena(bdsm::Piano<double>::required_bytes(*spec));
  static const auto piano = [] {
    auto p = std::make_unique<bdsm::Piano<double>>();
    REQUIRE(p->init(arena, *spec) == Status::ok);
    return p;
  }();
  return *piano;
}

/// One key of the workshop in blocks, on two rows of its own, on which its strings stand as row_of() says.
/// The rows move as `moves` says.
template <int B, int Lanes = bdsm::kBlockLanes>
struct OneKey {
  using Key = BlockKey<B, Lanes>;
  using Unison = typename Key::template Unison<double>;

  int k = 0;
  typename Key::Size size;
  std::vector<Unison> strings;
  ContactLaw felt;
  double y0 = 0.0;    ///< the hammer's speed per newton in a small step [m/(N s)]
  double full = 0.0;  ///< the damper's strength at rest on the first string [kg/s]; 0 without one
  std::unique_ptr<bdsm::HeapArena> arena;
  Key key;
  std::array<std::array<double, static_cast<std::size_t>(B)>, 2> moves{};
  std::array<double, 2> places{}, speeds{};  ///< of the rows, at the block's start
  bool by_hand = false;                      ///< a sample's moves are handed to the key, not read in `moves`
  std::function<void()> opened;              ///< called by the story when it has opened a block

  /// The row of string s. The second unison string stands the other way round than its neighbors, as in no
  /// piano: a row taken for a direction of motion shows.
  static constexpr std::size_t row_of(int s) { return at(s / 2 == 1 ? 1 - s % 2 : s % 2); }

  explicit OneKey(int note) : k(note - bdsm::PianoSpec::kLowestNote) {
    const bdsm::Piano<double>& piano = workshop();
    const bdsm::StringKeySpec& spec = piano.spec().keys[k].key;
    size.felts = spec.unison;
    size.steps = std::max(spec.substeps, 1);
    size.points = piano.string(k, 0, 0).dashpot_points();
    felt = spec.hammer.felt_law();
    y0 = piano.hammer(k).y0(0);
    full = piano.string(k, 0, 0).dashpot();
    const bdsm::HammerPush push = bdsm::hammer_push(spec.hammer.horizontal_fraction);
    for (int c = 0; c < size.felts; ++c) {
      Unison& u = strings.emplace_back();
      for (int t = 0; t < 2; ++t) {
        u.string[at(t)] = &piano.string(k, c, t);
        size.partials[at(2 * c + t)] = piano.string(k, c, t).bank().modes();
        u.row[at(t)] = static_cast<int>(row_of(2 * c + t));
      }
      u.weight = {0.8, -0.6};  // as no piano has them, so that a forgotten one shows
      u.share = {-push.vertical, -push.horizontal};
    }
    arena = std::make_unique<bdsm::HeapArena>(Key::required_bytes(size));
    REQUIRE(key.init(*arena, size) == Status::ok);
    REQUIRE(build() == Status::ok);
    for (int r = 0; r < 2; ++r) key.follow(r, moves[at(r)].data());
  }
  Status build() { return key.build(std::span<const Unison>(strings), 0, felt, y0, kT); }

  /// The strings ring as after an earlier blow.
  void stir(std::mt19937_64& rng) {
    std::vector<double> q, v;
    for (int s = 0; s < key.strings(); ++s) {
      blockrig::strike(rng, *strings[at(s / 2)].string[at(s % 2)], q, v);
      auto& x = key.string(s / 2, s % 2);
      for (int n = 0; n < x.partials(); ++n) x.set_state(n, 0.1 * q[at(n)], 0.1 * v[at(n)]);
    }
  }
  void set_dampers(double strength) {
    for (int s = 0; s < key.strings(); ++s) REQUIRE(key.set_strength(s / 2, s % 2, strength) == Status::ok);
  }
  /// The rows' next B moves [m/s], as a bridge makes them after a blow.
  void draw(std::mt19937_64& rng) {
    std::normal_distribution<double> d(0.0, 2e-4);
    for (auto& row : moves)
      for (double& x : row) x = d(rng);
  }
  /// Sample m of the block after the bridge. By hand, `moves` has no number for it until that is over.
  void after(int m) {
    if (!by_hand) return key.after(m);
    const std::array<double, 2> now{moves[0][at(m)], moves[1][at(m)]};
    for (auto& row : moves) row[at(m)] = std::numeric_limits<double>::quiet_NaN();
    key.after(m, now.data());
    for (std::size_t r = 0; r < 2; ++r) moves[r][at(m)] = now[r];
  }
  /// The rows after the first `samples` of these moves.
  void go_on(int samples = B) {
    for (std::size_t r = 0; r < 2; ++r)
      for (int m = 0; m < samples; ++m)
        places[r] += kT * (speeds[r] + 0.5 * moves[r][at(m)]), speeds[r] += moves[r][at(m)];
  }
};

/// The forces of a hammer's small step in 32 digits, by the way that cannot fail and that solve_felts takes
/// only at need, here to the last digit.
void forces_of(const FeltStep* f, int felts, double away, const Law<dd>& law, double tau, dd* F) {
  dd back = 0.0;
  for (int c = 0; c < felts; ++c) F[c] = 0.0;
  for (int outer = 0; outer < 200; ++outer) {
    dd all = 0.0, give = 1.0;
    for (int c = 0; c < felts; ++c) {
      dd slope = 0.0;
      for (int inner = 0; inner < 400; ++inner) {
        const dd end = dd(f[c].d) + dd(f[c].way) - back - dd(f[c].open) * F[c];
        const auto p = law.push(dd(f[c].d), end, dd(tau));
        const dd q = dd(1.0) / (dd(1.0) + p.slope * dd(f[c].open));
        dd next = F[c] - q * (F[c] - p.force);
        if (next < dd(0.0)) next = 0.0;
        const double step = std::fabs(value(next - F[c]));
        F[c] = next, slope = p.slope * q;
        if (step <= 1e-29 * value(next)) break;
      }
      all += F[c], give += dd(away) * slope;
    }
    const dd next = back - (back - dd(away) * all) / give;
    const double step = std::fabs(value(next - back));
    back = next;
    if (step <= 1e-29 * value(back)) break;
  }
}

}  // namespace

// ===========================================================================================================
// One small step
// ===========================================================================================================

// Claim: SmallStepLaw is ContactLaw's force and slope but for rounding, and that stays below 1.5e-15 of the
// elastic force or of the force itself, the larger of the two, 2e-16 in the mean; near the middle of a blow,
// where a felt hardly moves in a step, eval() loses a hundred times as much. Method: random felts,
// compressions and ways over seven decades, with the step's length of the host's rate and of eight small
// steps, against the law in 32 digits. Among the exponents are two to which 1 cannot be added exactly, as to
// some of the piano's (its potentials must not be raised to the sum), and three that no felt has: with the
// last two the series goes less far.
TEST_CASE("keys in blocks: the felt's law in small steps is the law, to its last digits",
          "[blocks][contact]") {
  std::mt19937_64 rng(5);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  const int steps = kFull ? 20000 : 2000;
  for (const double tau : {kT, kT / 8.0})
    for (const double alpha : {1.0, 1.5, 2.2, 2.6, 3.017, 3.1, 3.5, 5.0, 12.3, 13.5, 20.0}) {
      INFO("exponent " << alpha << ", steps of " << tau << " s");
      double worst = 0.0, sum = 0.0, sum_near = 0.0, engine_near = 0.0, slope = 0.0;
      int near = 0, pulls = 0;
      for (int i = 0; i < steps; ++i) {
        const double loss = u(rng) < 0.2 ? 0.0 : 0.5 * u(rng);
        const ContactLaw felt = ContactLaw::from_reference(30.0 + 300.0 * u(rng), 1e-3, alpha, loss);
        const double d = 1e-3 * std::pow(10.0, -4.0 * u(rng)) * (u(rng) < 0.1 ? -1.0 : 1.0);
        const double way = (u(rng) < 0.5 ? 1.0 : -1.0) * std::fabs(d) * std::pow(10.0, 0.5 - 7.0 * u(rng));
        const Law<dd> law(felt);
        const auto truth = law.push(dd(d), dd(d) + dd(way), dd(tau));
        const SmallStepLaw::Push mine = SmallStepLaw(felt, tau).at(d, way);
        if (value(truth.force) == 0.0) {
          pulls += mine.force == 0.0 && mine.slope == 0.0 ? 0 : 1;
          continue;
        }
        const double scale = std::max(value(truth.force), value(law.elastic(dd(d), dd(d) + dd(way))));
        const double off = std::fabs(value(dd(mine.force) - truth.force)) / scale;
        worst = std::max(worst, off), sum += off;
        slope = std::max(slope, std::fabs(mine.slope / value(truth.slope) - 1.0));
        if (d > 0.0 && std::fabs(way) < 0.19 * d) {
          sum_near += off, ++near;
          engine_near += std::fabs(value(dd(felt.eval(d, d + way, tau).phi) - truth.force)) / scale;
        }
      }
      CHECK(pulls == 0);
      CHECK(worst < (alpha < 6.0 ? 1.5e-15 : 3e-15));
      CHECK(sum / steps < (alpha < 6.0 ? 2.5e-16 : 8e-16));
      CHECK(slope < 2e-5);
      CHECK(near > steps / 2);
      if (alpha < 6.0) CHECK(engine_near > 30.0 * sum_near);
    }
  // The edges: a felt that stays open, one that stays where it is, one that is hardly compressed at all.
  const SmallStepLaw law(ContactLaw::from_reference(60.0, 1e-3, 2.5, 0.1), kT);
  CHECK(law.at(-1e-6, 1e-7).force == 0.0);
  CHECK(law.at(0.0, 0.0).force == 0.0);
  CHECK(std::fabs(law.at(2e-4, 0.0).force / (60.0 * std::pow(0.2, 2.5)) - 1.0) < 1e-15);
  for (const double d : {5e-324, 1e-310, 1e-250})
    for (const double way : {0.0, d, -d}) CHECK(law.at(d, way).force == 0.0);
}

// Claim: solve_felts finds the only forces that satisfy one small step of a hammer on one to three strings,
// whatever the step: the guess far off, felts that touch or let go in it, blows ten times as fast as any and
// strings that give way ten times as much. Newton's method does it alone but now and then, and the slower way
// does the rest. Method: random steps against the same equations in 32 digits.
TEST_CASE("keys in blocks: a hammer's felts are solved", "[blocks][contact]") {
  std::mt19937_64 rng(7);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  const int steps = kFull ? 4000 : 600;
  for (const bool hard : {false, true}) {
    double worst = 0.0;
    long evaluations = 0;
    int careful = 0, misses = 0, most = 0, pressed = 0;
    for (int i = 0; i < steps; ++i) {
      const int felts = 1 + static_cast<int>(3.0 * u(rng));
      const double tau = kT / (1 + static_cast<int>(3.0 * u(rng)));
      const double force = (20.0 + 300.0 * u(rng)) * (hard ? std::pow(10.0, 3.0 * u(rng)) : 1.0);
      const ContactLaw felt =
          ContactLaw::from_reference(force, 1e-3, 1.5 + 2.5 * u(rng), (hard ? 1.5 : 0.3) * u(rng));
      const SmallStepLaw law(felt, tau);
      const double h = 0.5 * tau, away = h * tau / (0.003 + 0.01 * u(rng));
      const double speed = (hard ? 60.0 : 6.0) * (2.0 * u(rng) - 1.0);
      const double d = 1e-3 * std::pow(10.0, -4.0 * u(rng)) * (u(rng) < 0.3 ? -1.0 : 1.0);
      FeltStep f[kMaxHammerFelts];
      for (int c = 0; c < felts; ++c) {
        f[c].law = &law;
        f[c].d = d * (1.0 + 0.1 * u(rng));
        f[c].way = speed * tau * (1.0 + 0.1 * u(rng));
        f[c].open = h * (0.02 + 0.5 * u(rng)) * (hard ? 10.0 : 1.0);
        f[c].start = u(rng) < 0.5 ? 0.0 : 3.0 * felt.potential(f[c].d) / std::fabs(f[c].d);
      }
      double F[kMaxHammerFelts] = {};
      const bdsm::FeltSolve how = bdsm::solve_felts(f, felts, away, F);
      evaluations += how.evaluations, most = std::max(most, how.evaluations);
      careful += how.careful ? 1 : 0, misses += how.converged ? 0 : 1;
      dd truth[kMaxHammerFelts];
      forces_of(f, felts, away, Law<dd>(felt), tau, truth);
      double largest = 0.0;
      for (int c = 0; c < felts; ++c) largest = std::max(largest, value(truth[c]));
      pressed += largest > 0.0 ? 1 : 0;
      for (int c = 0; c < felts; ++c) {
        CHECK(F[c] >= 0.0);
        const double off = std::fabs(value(dd(F[c]) - truth[c]));
        worst = std::max(worst, largest > 0.0 ? off / largest : off);
      }
    }
    std::printf(
        "[blocks] %d %s steps of a hammer, %d with a force: off by %.1e of it at most, %.1f evaluations of "
        "the law in the mean and %d at most, %d by the slower way\n",
        steps, hard ? "hard" : "usual", pressed, worst, static_cast<double>(evaluations) / steps, most,
        careful);
    CHECK(misses == 0);
    CHECK(worst < 2e-12);  // where a felt comes apart so fast that its force is the rest of a difference
    CHECK(evaluations < (hard ? 20 : 7) * static_cast<long>(steps));
    CHECK(most < 250);
    if (kFull) CHECK(careful > 0);
  }

  // A felt that comes apart just not too fast to push: its force is as little as the law's rounding allows,
  // so no step of Newton's method need ever be small beside it. That is noticed, and at once. The ways are
  // neighbors, one last digit after the other.
  constexpr double kLoss = 0.8;
  const ContactLaw lossy = ContactLaw::from_reference(60.0, 1e-3, 2.5, kLoss);
  const SmallStepLaw apart(lossy, kT);
  int most_apart = 0;
  double off_apart = 0.0;
  for (const double left : {1e-7, 1e-10, 1e-13, -1e-10}) {
    double way = -(kT / kLoss) * (1.0 - left);
    for (int i = 0; i < (kFull ? 1000 : 50); ++i, way = std::nextafter(way, 0.0)) {
      const FeltStep one[kMaxHammerFelts] = {{&apart, 4e-4, way, 1.6e-6, i % 2 == 0 ? 0.0 : 1.0}, {}, {}};
      double F[kMaxHammerFelts] = {};
      const bdsm::FeltSolve how = bdsm::solve_felts(one, 1, 2.7e-8, F);
      dd truth[kMaxHammerFelts];
      forces_of(one, 1, 2.7e-8, Law<dd>(lossy), kT, truth);
      CHECK(how.converged);
      most_apart = std::max(most_apart, how.evaluations);
      off_apart = std::max(off_apart, std::fabs(value(dd(F[0]) - truth[0])));
    }
  }
  CHECK(most_apart < 20);
  CHECK(off_apart < 2e-15 * apart.at(4e-4, -kT / kLoss).elastic);

  // A string out of the hammer's reach has no force, and changes nothing for the others.
  const SmallStepLaw law(ContactLaw::from_reference(60.0, 1e-3, 2.5, 0.1), kT);
  FeltStep f[kMaxHammerFelts], g[kMaxHammerFelts];
  for (int c = 0; c < 3; ++c) f[c] = g[c] = {&law, 3e-4 * (1.0 + 0.1 * c), 1e-5, 1e-6, 0.0};
  f[0].law = nullptr;
  g[0] = f[1], g[1] = f[2];
  double three[kMaxHammerFelts] = {}, two[kMaxHammerFelts] = {};
  CHECK(bdsm::solve_felts(f, 3, 1e-8, three).converged);
  CHECK(bdsm::solve_felts(g, 2, 1e-8, two).converged);
  CHECK(three[0] == 0.0);
  CHECK(three[1] > 0.0);
  CHECK((three[1] == two[0] && three[2] == two[1]));
  // Strings whose motion has blown up: no force, said at once.
  f[2].way = std::numeric_limits<double>::quiet_NaN();
  const bdsm::FeltSolve lost = bdsm::solve_felts(f, 3, 1e-8, three);
  CHECK_FALSE(lost.converged);
  CHECK(lost.evaluations == 0);
  CHECK((three[0] == 0.0 && three[1] == 0.0 && three[2] == 0.0));
}

// ===========================================================================================================
// Among exact neighbours
// ===========================================================================================================

/// The scenes in which hammers strike.
static std::vector<Scene> blows(const std::vector<int>& keys, double fs = kFs) {
  return {struck(keys, fs), let_go(keys, fs), struck_within(keys, fs), three_blows(keys, fs)};
}

// Claim (ADR-0017's LV1 for struck keys): struck keys in blocks are nearer to the exact motion than the
// engine is, whatever sample the hammer is thrown at, with dampers that fall on strings which a felt still
// touches, with three blows in 40 ms, with the una corda pedal down. Method: the accuracy gate with
// KeysInBlocks, so that every error is the struck keys' own. In the full run the third scene is played B
// times, which puts its blows at every sample of a block.
TEMPLATE_TEST_CASE("keys in blocks: struck keys pass the gate", "[blocks][gate]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  const auto spec = piano_of(kKeys);
  for (Scene& scene : blows(kKeys)) {
    Rule rule;
    // Few runs, for the errors lie far below the engine's; more of them only where a mean is not clear yet,
    // as on the bridge in the first millisecond, where the engine itself is off by no more than its last
    // digits.
    rule.starts = !kFull ? 2 : scene.name == "struck at any sample" ? B : 6;
    rule.most = kFull ? 32 : 2;
    rule.spread = kFull ? 0.5 : 1e9;
    if (!kFull) scene.length = 64;
    KeysInBlocks<B> candidate;
    const Verdict v = run_gate(scene, *spec, candidate, rule);
    INFO(v.text());
    CHECK(v.result == Result::passed);
    for (const auto& k : candidate.keys()) CHECK(k->ok());
  }
}

// Claim (ADR-0017 3.3): a hammer that was thrown back and still meets its strings again does so in blocks as
// in the exact step: the same felts press in the same samples, as hard. Method: keys struck at full force,
// alone, their forces sample by sample for 12 ms: five whose hammers come back, two of them twice, and three
// whose hammers do not. A second meeting is one that begins after five samples or more without a force.
TEST_CASE("keys in blocks: a hammer that comes back", "[blocks][piano]") {
  int again = 0;
  double worst = 0.0, latest = 0.0;
  const std::vector<int> notes =
      kFull ? std::vector<int>{21, 28, 32, 40, 51, 64, 85, 108} : std::vector<int>{85};
  for (const int note : notes) {
    INFO("note " << note);
    const auto spec = piano_of({note});
    Player engine(*spec);
    REQUIRE(engine.ready());
    Inputs inputs;
    inputs.events = {note_on(5, note, 127)};
    const int n = kFull ? 576 : 192;
    const std::vector<FeltId> felts = engine.felts_thrown(inputs.events);
    CoupledStep<dd> truth = take_over<dd>(engine.piano(), Order::as_listed, felts);
    KeysInBlocks<16> blocks;
    REQUIRE(blocks.begin(engine.piano(), felts));
    (void)engine.record(inputs, n, felts);
    const Motion is = follow(truth, inputs, n);
    const Motion now = blocks.go(inputs, n);
    REQUIRE(is.force.size() == now.force.size());
    // (After its two samples of flight the hammer stands exactly at the resting strings, so there a force is
    // 0 or some 1e-40 N as the last digit falls.)
    constexpr double kNone = 1e-9;
    double most = 0.0, off = 0.0;
    int apart = 0, silent = n;
    for (int i = 0; i < n; ++i) {
      bool presses = false;
      for (std::size_t f = 0; f < felts.size(); ++f) {
        const std::size_t x = at(i) * felts.size() + f;
        const double a = value(is.force[x]), b = value(now.force[x]);
        most = std::max(most, a), off = std::max(off, std::fabs(a - b));
        apart += (a > kNone) == (b > kNone) ? 0 : 1;
        presses = presses || a > kNone;
      }
      if (presses && silent >= 5 && silent < n) ++again, latest = std::max(latest, silent / kFs);
      if (presses)
        silent = 0;
      else if (silent < n)
        ++silent;
    }
    CHECK(most > 5.0);
    CHECK(apart == 0);
    worst = std::max(worst, off / most);
  }
  std::printf(
      "[blocks] %zu keys at full force: %d second meetings, the latest after %.1f ms; forces off by %.1e\n",
      notes.size(), again, 1e3 * latest, worst);
  CHECK(worst < 1e-13);
  if (kFull) CHECK(again == 7);
}

/// All 88 keys at every rate, forty runs of each scene and more: the gate that decides (ADR-0017 9). Hidden:
/// minutes for each rate.
TEST_CASE("keys in blocks: the whole piano's keys pass the gate", "[.gate]") {
  std::vector<int> all;
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) all.push_back(bdsm::PianoSpec::kLowestNote + k);
  const double fs = GENERATE(44100.0, 48000.0, 96000.0);
  const auto spec = piano_of({}, fs);
  for (const Scene& scene : blows(all, fs)) {
    KeysInBlocks<16> candidate;
    const Verdict v = run_gate(scene, *spec, candidate);
    std::printf("%s\n", v.text().c_str());
    CHECK(v.result == Result::passed);
  }
}

// ===========================================================================================================
// One key by itself
// ===========================================================================================================

namespace {

/// What happens to a key in the cases below, block by block over 40 ms, its strings ringing from the start:
/// three blows, each at another sample of its block, the second with the una corda pedal down, the third
/// while that hammer may still be near; a damper that lies on the strings in some blocks and not in others;
/// hammers that are caught when they are clear.
template <int B>
struct Story {
  static constexpr int kBlocks = (kFull ? 1920 : 480) / B;

  struct Blow {
    int sample;
    double speed;
    bool una_corda;
  };
  static constexpr std::array<Blow, 3> kBlows{
      {{3 + B, 5.5, false}, {640 + 11, 1.4, true}, {704 + 6, 6.0, false}}};

  /// The damper's strength in block k, of its full one.
  static double damper(int k) { return k % 7 < 3 ? std::fabs(std::cos(0.4 * k)) : 0.0; }
  /// The blow before sample i, or nullptr.
  static const Blow* blow(int i) {
    for (const Blow& b : kBlows)
      if (b.sample == i) return &b;
    return nullptr;
  }
  /// Plays it on a key: `ended(k)` closes block k, `sample(m, i)` is called after sample m of a block, sample
  /// i of the story.
  template <bool Audit, class Key, class Sample, class Ended>
  static void play(Key& one, std::mt19937_64& rng, Sample&& sample, Ended&& ended) {
    const std::array<double, kMaxHammerFelts> gaps{-3e-3, -3.01e-3, -2.99e-3};
    one.stir(rng);
    for (int k = 0; k < kBlocks; ++k) {
      if (one.full > 0.0) one.set_dampers(one.full * damper(k));
      one.draw(rng);
      if (k == 0)
        one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
      else
        one.key.open(one.speeds.data());
      if (one.opened) one.opened();
      for (int m = 0; m < B; ++m) {
        if (const Blow* b = blow(k * B + m)) {
          one.key.strike(b->speed, b->una_corda ? 1 : 0);
          ContactLaw felt = one.felt;
          if (b->una_corda) felt.k *= 0.6, felt.c *= 0.6;
          REQUIRE(one.key.set_felt(felt));
        }
        one.key.template before<Audit>(m);
        sample(m, k * B + m);
        one.after(m);
        if (one.key.clear(1e-3)) (void)one.key.stop();
      }
      ended(k);
      one.go_on();
    }
  }
};

}  // namespace

// Claim: an audited block balances in every sample: what strings, hammer and felts gain is the bridge's work
// less what the partials, the dampers and the felts lose (ADR-0001 3.2; ADR-0017's LV3); each of the three
// only takes; what the strings got is what hammer and felts gave, so that nothing is left over; and an audit
// changes no bit. Method: the workshop's keys through the story above, the balance relative to the step's
// scale and without what the audit calls an error; the walked partials against the block's own.
TEMPLATE_TEST_CASE("keys in blocks: an audited block balances and changes no bit", "[blocks][energy]", Eight,
                   Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  double worst = 0.0, apart = 0.0, by_felts = 0.0, by_dampers = 0.0;
  for (const int note : kWorkshop) {
    INFO("note " << note);
    OneKey<B> audited(note), plain(note);
    std::vector<double> heard;
    std::mt19937_64 rng(23), again(23);
    std::vector<double> states;
    const auto keep = [&states](const auto& key) {
      for (int s = 0; s < key.strings(); ++s) {
        const auto& x = key.string(s / 2, s % 2);
        for (int n = 0; n < x.partials(); ++n)
          states.push_back(x.position(n)), states.push_back(x.velocity(n));
      }
    };
    double felts = 0.0, dampers = 0.0, all = 0.0;
    Story<B>::template play<true>(
        audited, rng,
        [&](int m, int) {
          for (int r = 0; r < 2; ++r) heard.push_back(audited.key.push(r, m));
          for (int c = 0; c < audited.key.felts(); ++c) heard.push_back(audited.key.force(c));
        },
        [&](int) {
          bdsm::BlockKeyAudit<B> a;
          audited.key.audited_close(audited.places.data(), audited.speeds.data(), a);
          keep(audited.key);
          for (std::size_t m = 0; m < static_cast<std::size_t>(B); ++m) {
            const double lost = a.partials[m] + a.dampers[m] + a.felts[m];
            const double scale = a.before[m] + a.after[m] + std::fabs(a.work[m]) + lost;
            worst = std::max(worst, std::fabs(a.after[m] - a.before[m] - a.work[m] + lost) / scale);
            CHECK(std::fabs(a.error[m]) < 1e-13 * scale);
            CHECK(a.partials[m] >= 0.0);
            CHECK(a.dampers[m] >= 0.0);
            CHECK(a.felts[m] >= -1e-15 * scale);
            felts += a.felts[m], dampers += a.dampers[m], all += lost;
          }
          apart = std::max(apart, a.apart);
        });
    by_felts = std::max(by_felts, felts / all), by_dampers = std::max(by_dampers, dampers / all);
    CHECK(audited.key.misses() == 0);

    // The same without the audit.
    std::size_t next = 0, differ = 0, seen = 0;
    const std::vector<double> before = std::move(states);
    states.clear();
    Story<B>::template play<false>(
        plain, again,
        [&](int m, int) {
          for (int r = 0; r < 2; ++r) differ += heard[next++] == plain.key.push(r, m) ? 0 : 1;
          for (int c = 0; c < plain.key.felts(); ++c) differ += heard[next++] == plain.key.force(c) ? 0 : 1;
        },
        [&](int) {
          plain.key.close();
          keep(plain.key);
        });
    REQUIRE(states.size() == before.size());
    for (; seen < states.size(); ++seen) differ += states[seen] == before[seen] ? 0 : 1;
    CHECK(differ == 0);
  }
  std::printf(
      "[blocks] B = %d, struck keys audited: balance to %.1e, the walked state %.1e from the block's; the "
      "hammer's felts take up to %.0f%% of all losses, the dampers up to %.0f%%\n",
      B, worst, apart, 100.0 * by_felts, 100.0 * by_dampers);
  CHECK(worst < 1e-13);
  CHECK(apart < 1e-12);
  CHECK(by_felts > 0.1);
  CHECK(by_dampers > 0.1);
}

// Claim: a block may end after any of its samples: the strings are walked there, and what follows is the same
// motion but for rounding. Method: a blow on each of the workshop's keys, 12 ms on a bridge that moves, once
// in whole blocks and once in blocks of 5, 16 and 11 samples by turns: forces, compressions and pushes sample
// by sample, and the partials at the end.
TEMPLATE_TEST_CASE("keys in blocks: a block that ends early", "[blocks]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  constexpr int kLength = 576;
  double worst = 0.0;
  for (const int note : kWorkshop) {
    INFO("note " << note);
    std::array<std::vector<double>, 2> moves;
    std::mt19937_64 rng(41);
    std::normal_distribution<double> d(0.0, 2e-4);
    for (auto& row : moves)
      for (int i = 0; i < kLength; ++i) row.push_back(d(rng));
    std::vector<double> heard[2], states[2];
    for (const bool early : {false, true}) {
      OneKey<B> one(note);
      std::mt19937_64 again(43);
      one.stir(again);
      if (one.full > 0.0) one.set_dampers(0.3 * one.full);  // a felt that stays on the ringing string
      const std::array<double, 3> gaps{-3e-3, -3.01e-3, -2.99e-3};
      for (int i = 0, k = 0; i < kLength; ++k) {
        const int length = std::min({kLength - i, B, early ? (k % 3 == 0 ? 5 : k % 3 == 1 ? 16 : 11) : B});
        one.moves = {};
        for (std::size_t r = 0; r < 2; ++r) std::copy_n(moves[r].begin() + i, length, one.moves[r].begin());
        if (i == 0) {
          one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
          one.key.strike(5.0);
        } else {
          one.key.open(one.speeds.data());
        }
        for (int m = 0; m < length; ++m) {
          one.key.before(m);
          for (int r = 0; r < 2; ++r) heard[early].push_back(one.key.push(r, m));
          for (int c = 0; c < one.key.felts(); ++c)
            heard[early].push_back(one.key.force(c)), heard[early].push_back(1e4 * one.key.compression(c));
          one.key.after(m);
        }
        if (length == B) {
          one.key.close();
        } else {  // every string by a walk through the samples that there were
          for (int s = 0; s < one.key.strings(); ++s) {
            auto& x = one.key.string(s / 2, s % 2);
            const double w = x.source().weight;
            const std::size_t row = one.row_of(s);
            double u_b = w * one.places[row], v_b = w * one.speeds[row];
            x.begin_walk();
            for (int m = 0; m < length; ++m) (void)x.walk(m, one.moves[row][at(m)], u_b, v_b);
            x.take_walk();
          }
        }
        one.go_on(length);
        i += length;
      }
      for (int s = 0; s < one.key.strings(); ++s) {
        const auto& x = one.key.string(s / 2, s % 2);
        for (int n = 0; n < x.partials(); ++n) states[early].push_back(x.velocity(n));
      }
    }
    for (const auto* both : {&heard[0], &states[0]}) {
      double off = 0.0, most = 0.0;
      REQUIRE(both[0].size() == both[1].size());
      for (std::size_t i = 0; i < both[0].size(); ++i)
        off = std::max(off, std::fabs(both[0][i] - both[1][i])), most = std::max(most, std::fabs(both[0][i]));
      worst = std::max(worst, off / most);
    }
  }
  std::printf("[blocks] B = %d, blocks that end early: off by %.1e of the largest\n", B, worst);
  CHECK(worst < 1e-12);
}

// Claim: a key whose block is dropped in its middle, its hammer in the air, as when the piano is reset, plays
// after that as a new one does, to the bit; and it makes no difference whether it reads a sample's moves
// where follow() said or is handed them. Method: the workshop's keys through the story, new ones and dropped
// ones; the dropped ones' dampers lie on their strings from the story's first block on, which a string that
// still stood in its old block would refuse.
TEMPLATE_TEST_CASE("keys in blocks: a dropped block leaves nothing behind", "[blocks]", Eight, Sixteen,
                   ThirtyTwo) {
  constexpr int B = TestType::B;
  for (const int note : kWorkshop) {
    INFO("note " << note);
    std::vector<double> all[2];
    for (const bool dropped : {false, true}) {
      OneKey<B> one(note);
      if (dropped) {
        std::mt19937_64 other(37);
        const std::array<double, 3> gaps{-1e-3, -2e-3, -1e-3};
        one.stir(other);
        one.draw(other);
        one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
        one.key.strike(5.0);
        for (int m = 0; m < B / 2 + 1; ++m) one.key.before(m), one.key.after(m);
        REQUIRE(one.key.compression(0) > 0.0);
        if (one.full > 0.0) REQUIRE(one.key.set_strength(0, 0, one.full) == Status::not_ready);
        for (int s = 0; s < one.key.strings(); ++s) one.key.string(s / 2, s % 2).abandon();
      }
      one.by_hand = dropped;
      std::mt19937_64 rng(31);
      Story<B>::template play<false>(
          one, rng,
          [&](int m, int) {
            for (int r = 0; r < 2; ++r) all[dropped].push_back(one.key.push(r, m));
            for (int c = 0; c < one.key.felts(); ++c)
              all[dropped].push_back(one.key.force(c)), all[dropped].push_back(one.key.compression(c));
          },
          [&](int) { one.key.close(); });
      for (int s = 0; s < one.key.strings(); ++s) {
        const auto& x = one.key.string(s / 2, s % 2);
        for (int n = 0; n < x.partials(); ++n) all[dropped].push_back(x.position(n));
      }
    }
    CHECK(std::all_of(all[0].begin(), all[0].end(), [](double x) { return std::isfinite(x); }));
    CHECK((all[0] == all[1]));
  }
}

namespace {

/// Everything that a key says while it goes through the story, its books, and its strings' states at the end.
/// Every other block ends with a last word that changes nothing.
template <int B>
std::vector<double> heard_of(OneKey<B>& one) {
  std::vector<double> all;
  std::mt19937_64 rng(31);
  Story<B>::template play<true>(
      one, rng,
      [&](int m, int) {
        for (int r = 0; r < 2; ++r) all.push_back(one.key.push(r, m));
        for (int c = 0; c < one.key.felts(); ++c)
          all.push_back(one.key.force(c)), all.push_back(one.key.compression(c));
        all.push_back(one.key.speed());
      },
      [&](int k) {
        const std::array<double, static_cast<std::size_t>(B)> none{};
        const std::array<const double*, 2> nothing{none.data(), none.data()};
        if (k % 2 == 1) one.key.template realign<true>(nothing.data());
        bdsm::BlockKeyAudit<B> a;
        one.key.audited_close(one.places.data(), one.speeds.data(), a);
        for (const auto* x : {&a.before, &a.after, &a.work, &a.partials, &a.dampers, &a.felts, &a.error})
          all.insert(all.end(), x->begin(), x->end());
      });
  for (int s = 0; s < one.key.strings(); ++s) {
    const auto& x = one.key.string(s / 2, s % 2);
    for (int n = 0; n < x.partials(); ++n) all.push_back(x.position(n)), all.push_back(x.velocity(n));
  }
  return all;
}

/// Goes through the block that has just been opened in two ways that are not to count: other moves, a blow
/// through another felt, a damper that lifts; the first time to the block's end, with pulls on top, which a
/// key without a damper must not take, a last word on the moves, and pulls that no word follows. Each time
/// back to the start.
template <int B>
void false_starts(OneKey<B>& one, std::mt19937_64& rng) {
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  std::uniform_int_distribution<int> sample(0, B - 1);
  const bool flies = one.key.thrown();
  one.key.mark();
  for (const bool whole : {true, false}) {
    const int thrown = sample(rng), lifted = sample(rng);
    for (int m = 0; m < (whole ? B : thrown + 1); ++m) {
      if (m == lifted && one.full > 0.0) one.set_dampers(0.0);
      if (m == thrown) {
        one.key.strike(3.0 + u(rng));
        ContactLaw other = one.felt;
        other.k *= 0.8;
        REQUIRE(one.key.set_felt(other));
      }
      one.key.before(m);
      const std::array<double, 2> move{1e-3 * u(rng), 1e-3 * u(rng)};
      one.key.after(m, move.data());
    }
    if (whole) {
      std::vector<double> pulls(at(B * one.size.steps));
      for (double& e : pulls) e = u(rng);
      one.key.string(0, 0).pull_more(std::max(one.size.points - 1, 0), pulls.data());
      std::array<double, static_cast<std::size_t>(B)> off{};
      for (double& d : off) d = 1e-3 * u(rng);
      const std::array<const double*, 2> offs{off.data(), off.data()};
      one.key.realign(offs.data());
      one.key.string(0, 1).pull_more(0, pulls.data());
    }
    one.key.back();
    REQUIRE(one.key.thrown() == flies);
  }
}

}  // namespace

// Claim: a block can be gone through again from its start as often as one likes, and nothing is left of the
// other times, to the bit. Method: the workshop's keys through the story, once straight on and once with
// false_starts() in every block.
TEMPLATE_TEST_CASE("keys in blocks: a block again", "[blocks]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  for (const int note : kWorkshop) {
    INFO("note " << note);
    OneKey<B> once(note), again(note);
    std::mt19937_64 other(61);
    again.opened = [&] { false_starts(again, other); };
    const std::vector<double> want = heard_of(once), got = heard_of(again);
    CHECK(std::all_of(want.begin(), want.end(), [](double x) { return std::isfinite(x); }));
    CHECK((want == got));
    CHECK(again.key.evaluations() > once.key.evaluations());
  }
}

// Claim: a key that was told other moves than the last ones ends its block where its strings and felts are
// under these. With what a damped string at rest answers to the difference on top (pull_more), each string
// has pushed on its row what a bridge reckoned with that was solved for damped strings, whether its own
// damper lies on it or not; and the books close. Method: the workshop's keys with a damper, the hammer at
// rest, six blocks, the difference as large as the moves; pushes, the strings' states and the felts'
// distances against the small steps in 32 digits, under the damper or under those pulls alone; the books also
// of a seventh block, in which only the moves change.
TEMPLATE_TEST_CASE("keys in blocks: the bridge's last word", "[blocks][energy]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  using Moves = std::array<std::array<double, static_cast<std::size_t>(B)>, 2>;
  double worst_push = 0.0, worst_state = 0.0, worst_way = 0.0, worst_balance = 0.0, unmended = 0.0;
  for (const int note : {21, 33, 60, 89})
    for (const bool rests : {true, false}) {
      INFO("note " << note << (rests ? ", under its damper" : ", its damper lifted"));
      OneKey<B> one(note);
      std::mt19937_64 rng(67);
      std::normal_distribution<double> wrong(0.0, 2e-4);
      one.stir(rng);
      one.speeds = {1.5e-3, -1e-3};
      one.set_dampers(rests ? one.full : 0.0);
      const int K = one.size.steps, P = one.size.points, F = B * K;
      // Beside each string: itself in 32 digits, and a damped one that is still, for its answers.
      struct Beside {
        ExactDamped exact;
        bdsm::HeapArena arena;
        BlockDampedString<B> damped;
        std::array<double, static_cast<std::size_t>(B)> pushes{};
      };
      std::vector<std::unique_ptr<Beside>> beside;
      for (int s = 0; s < one.key.strings(); ++s) {
        const auto& u = one.strings[at(s / 2)];
        const bdsm::CBString<double>& string = *u.string[at(s % 2)];
        const double w = u.weight[at(s % 2)];
        const int partials = string.bank().modes();
        auto& x = *beside.emplace_back(
            new Beside{ExactDamped(string, K, w),
                       bdsm::HeapArena(BlockDampedString<B>::required_bytes(partials, K, P)),
                       {}});
        REQUIRE(x.damped.init(x.arena, partials, K, P) == Status::ok);
        REQUIRE(x.damped.build(string, kT, w) == Status::ok);
        REQUIRE(x.damped.set_strength(one.full) == Status::ok);
        x.exact.speed = one.speeds[one.row_of(s)];
        for (int n = 0; n < partials; ++n)
          x.exact.q[at(n)] = one.key.string(s / 2, s % 2).position(n),
          x.exact.v[at(n)] = one.key.string(s / 2, s % 2).velocity(n);
      }
      const std::array<double, 3> gaps{-3e-3, -3.01e-3, -2.99e-3};
      // A block with moves that are not the last word; returns what they are off by.
      const auto told_wrong = [&](bool first) {
        one.draw(rng);
        Moves told, off;
        for (std::size_t r = 0; r < 2; ++r)
          for (std::size_t m = 0; m < static_cast<std::size_t>(B); ++m)
            told[r][m] = wrong(rng), off[r][m] = one.moves[r][m] - told[r][m];
        if (first)
          one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
        else
          one.key.open(one.speeds.data());
        for (int m = 0; m < B; ++m) {
          one.key.template before<true>(m);
          for (int s = 0; s < one.key.strings(); ++s)
            beside[at(s)]->pushes[at(m)] = one.key.string(s / 2, s % 2).row_push(m);
          const std::array<double, 2> now{told[0][at(m)], told[1][at(m)]};
          one.key.after(m, now.data());
        }
        return off;
      };
      // Closes the block and looks at its books.
      const auto audited = [&] {
        bdsm::BlockKeyAudit<B> a;
        one.key.audited_close(one.places.data(), one.speeds.data(), a);
        one.go_on();
        for (std::size_t m = 0; m < static_cast<std::size_t>(B); ++m) {
          const double lost = a.partials[m] + a.dampers[m] + a.felts[m];
          const double scale = a.before[m] + a.after[m] + std::fabs(a.work[m]) + std::fabs(lost);
          worst_balance =
              std::max(worst_balance, std::fabs(a.after[m] - a.before[m] - a.work[m] + lost) / scale);
          CHECK(a.error[m] == 0.0);  // no felt pressed
        }
        worst_state = std::max(worst_state, a.apart);
      };
      std::array<Dd, 2> place{};  // of the rows
      for (int k = 0; k < 6; ++k) {
        // 1. The block with moves that are not the last word.
        const Moves off = told_wrong(k == 0);
        // 2. The last word: what a string under its damper answers to the difference, on top; and the pushes
        //    with that answer against 32 digits.
        for (int s = 0; s < one.key.strings(); ++s) {
          Beside& x = *beside[at(s)];
          const auto& d = one.moves[one.row_of(s)];
          const auto& more = off[one.row_of(s)];
          double none[B] = {};
          x.damped.head(0.0, none);
          x.damped.settle(more.data());
          std::vector<double> e(at(P * F));
          for (int p = 0; p < P; ++p)
            for (int i = 0; i < F; ++i) e[at(P * i + p)] = x.damped.pull(p, i);
          x.damped.abandon();
          for (int p = 0; p < P; ++p) one.key.string(s / 2, s % 2).pull_more(p, &e[at(p)], at(P));
          double error = 0.0, most = 0.0;
          for (int m = 0; m < B; ++m) {
            ExactDamped::Pulls now{};
            for (int p = 0; p < P; ++p)
              for (int j = 0; j < K; ++j) now[at(p)][at(j)] = e[at(P * (K * m + j) + p)];
            const Dd y = rests ? x.exact.step(d[at(m)], one.full) : x.exact.step_under(d[at(m)], now);
            const double answer = bdsm::block_answer(x.damped.answers().data(), more.data(), m);
            error = std::max(error, std::fabs((Dd(x.pushes[at(m)]) + Dd(answer) - y).hi));
            most = std::max(most, std::fabs(y.hi));
            unmended = std::max(unmended, std::fabs(answer) / most);
          }
          worst_push = std::max(worst_push, error / most);
        }
        // 3. The felts' distances: the strike points' places, the hammer being where it was.
        const std::array<const double*, 2> offs{off[0].data(), off[1].data()};
        one.key.realign(offs.data());
        for (std::size_t r = 0; r < 2; ++r) {
          Dd v = one.speeds[r];
          for (const double d : one.moves[r]) place[r] += Dd(kT) * (v + Dd(0.5 * d)), v += Dd(d);
        }
        for (int c = 0; c < one.key.felts(); ++c) {
          const auto& u = one.strings[at(c)];
          Dd way = 0.0;
          for (std::size_t t = 0; t < 2; ++t) {
            const ExactDamped& x = beside[at(2 * c) + t]->exact;
            Dd y = Dd(u.string[t]->psi(0)) * Dd(u.weight[t]) * place[at(u.row[t])];
            for (std::size_t n = 0; n < x.q.size(); ++n)
              y += Dd(u.string[t]->bank().weight(0, static_cast<int>(n))) * x.q[n];
            way += Dd(u.share[t]) * y;
          }
          const Dd distance = Dd(gaps[at(c)]) + way;
          worst_way = std::max(worst_way, std::fabs(((Dd(one.key.compression(c)) - distance) / distance).hi));
        }
        // 4. The partials, and the books.
        audited();
        for (int s = 0; s < one.key.strings(); ++s) {
          const auto& x = one.key.string(s / 2, s % 2);
          const ExactDamped& exact = beside[at(s)]->exact;
          const double all = state_error(exact, [](int) { return 0.0; }, [](int) { return 0.0; });
          worst_state = std::max(worst_state, state_error(
                                                  exact, [&x](int n) { return x.position(n); },
                                                  [&x](int n) { return x.velocity(n); }) /
                                                  all);
        }
      }
      // 5. One more, with nothing on top. What its damper pulled follows the moves that it was told, not the
      //    last ones, and the books close all the same.
      const Moves off = told_wrong(false);
      const std::array<const double*, 2> offs{off[0].data(), off[1].data()};
      one.key.realign(offs.data());
      audited();
    }
  std::printf(
      "[blocks] B = %d, the bridge's last word: pushes off by %.1e, states by %.1e, the felts' distances "
      "by %.1e, balance to %.1e; the answer that was missing up to %.0e of a push\n",
      B, worst_push, worst_state, worst_way, worst_balance, unmended);
  CHECK(worst_push < 1e-13);
  CHECK(worst_state < 1e-13);
  CHECK(worst_way < 1e-14);
  CHECK(worst_balance < 1e-13);
  CHECK(unmended > 1e-3);
}

// Claim: with a hammer on the strings, too, the felts' compressions stay the distances between hammer and
// strings, whatever the key was told before the last word, and in however many parts that comes; the strings
// take in the pushes as they were found; and the books close in every sample and from block to block, what
// came from nowhere by the change of the moves in a place of its own. Method: a blow on each of the
// workshop's keys, 12 ms, all moves told wrong, every other block with pulls on top. At every block's edge
// the distances that gap() works out from the strings' own places: those of the unison strings differ as at
// the start, and at the host's rate they follow the hammer's way, its speed summed; and the energy of hammer,
// felts and strings, from their states: it has changed by what the books say.
TEMPLATE_TEST_CASE("keys in blocks: the last word under a hammer", "[blocks][energy]", Eight, Sixteen,
                   ThirtyTwo) {
  constexpr int B = TestType::B;
  double worst = 0.0, apart = 0.0, most = 0.0, balance = 0.0, blocks = 0.0, brought = 0.0;
  for (const int note : kWorkshop) {
    INFO("note " << note);
    OneKey<B> one(note);
    std::mt19937_64 rng(71);
    std::normal_distribution<double> wrong(0.0, 2e-4);
    one.stir(rng);
    if (one.full > 0.0) one.set_dampers(0.3 * one.full);
    const auto held = [&one] {
      double e = one.key.stored();
      for (int s = 0; s < one.key.strings(); ++s) {
        const auto& x = one.key.string(s / 2, s % 2);
        const double w = x.source().weight;
        e += x.energy(w * one.places[one.row_of(s)], w * one.speeds[one.row_of(s)]);
      }
      return e;
    };
    const std::array<double, 3> gaps{-3e-3, -3.01e-3, -2.99e-3};
    double way = 0.0, first = 0.0;  // the hammer's since the throw, and its distance less that way
    int presses = 0;
    for (int k = 0; k < 576 / B; ++k) {
      // 1. The block, every move told wrong.
      one.draw(rng);
      if (k == 0)
        one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
      else
        one.key.open(one.speeds.data());
      if (k == 0) one.key.strike(5.0);
      const double start = held();
      std::array<std::array<double, static_cast<std::size_t>(B)>, 2> off;
      for (int m = 0; m < B; ++m) {
        const double before = one.key.speed();
        one.key.template before<true>(m);
        way += 0.5 * kT * (before + one.key.speed());
        presses += one.key.force(0) > 0.0 ? 1 : 0;
        most = std::max(most, one.key.compression(0));
        const std::array<double, 2> told{wrong(rng), wrong(rng)};
        one.key.after(m, told.data());
        for (std::size_t r = 0; r < 2; ++r) off[r][at(m)] = one.moves[r][at(m)] - told[r];
      }
      // 2. The last word, a quarter of it and then the rest.
      std::vector<double> e(at(B * one.size.steps));
      for (double& x : e) x = 500.0 * wrong(rng);
      for (const double part : {0.25, 0.75}) {
        auto now = off;
        for (auto& row : now)
          for (double& d : row) d *= part;
        std::vector<double> pulls = e;
        for (double& x : pulls) x *= part;
        if (one.full > 0.0 && k % 2 == 1)
          for (int s = 0; s < one.key.strings(); ++s) one.key.string(s / 2, s % 2).pull_more(0, pulls.data());
        const std::array<const double*, 2> offs{now[0].data(), now[1].data()};
        one.key.template realign<true>(offs.data());
      }
      // 3. The books.
      bdsm::BlockKeyAudit<B> a;
      one.key.audited_close(one.places.data(), one.speeds.data(), a);
      one.go_on();
      apart = std::max(apart, a.apart);
      double change = 0.0;
      for (std::size_t m = 0; m < static_cast<std::size_t>(B); ++m) {
        const double lost = a.partials[m] + a.dampers[m] + a.felts[m];
        const double scale = a.before[m] + a.after[m] + std::fabs(a.work[m]) + a.partials[m] +
                             std::fabs(a.dampers[m]) + a.felts[m];
        const double gained = a.work[m] - lost + a.error[m];
        balance = std::max(balance, std::fabs(a.after[m] - a.before[m] - gained) / scale);
        brought = std::max(brought, std::fabs(a.error[m]) / scale);
        change += gained;
      }
      const double end = held();
      blocks = std::max(blocks, std::fabs(end - start - change) / (start + end));
      // 4. The distances.
      const double here = one.key.gap(0, one.places.data());
      for (int c = 1; c < one.key.felts(); ++c)
        worst =
            std::max(worst, std::fabs((one.key.gap(c, one.places.data()) - here) - (gaps[at(c)] - gaps[0])));
      if (one.size.steps > 1) continue;
      if (k == 0) first = here - way;
      worst = std::max(worst, std::fabs(here - way - first));
    }
    CHECK(presses > 5);
  }
  std::printf(
      "[blocks] B = %d, the last word under a hammer: distances off by %.1e m, compressions being up to %.1e "
      "m; the walked state %.1e from the block's; balance to %.1e in a sample and %.1e in a block, with up "
      "to %.1e from nowhere\n",
      B, worst, most, apart, balance, blocks, brought);
  CHECK(worst < 1e-15);
  CHECK(apart < 1e-12);
  CHECK(balance < 1e-13);
  CHECK(blocks < 1e-13);
  CHECK(brought > 1e-9);  // or nothing would have been put to the test
}

// Claim: a build gives the same bits at every vector width. Method: the workshop's keys through the story at
// the build's own width and at width 1, which is plain scalar code: every push, force and compression, and
// the strings' partials at the end.
TEMPLATE_TEST_CASE("keys in blocks: the same bits at width 1", "[blocks]", Eight, Sixteen, ThirtyTwo) {
  constexpr int B = TestType::B;
  for (const int note : kWorkshop) {
    INFO("note " << note);
    std::vector<double> all[2];
    const auto play = [&]<int Lanes>(std::integral_constant<int, Lanes>, std::vector<double>& out) {
      OneKey<B, Lanes> one(note);
      std::mt19937_64 rng(31);
      Story<B>::template play<false>(
          one, rng,
          [&](int m, int) {
            for (int r = 0; r < 2; ++r) out.push_back(one.key.push(r, m));
            for (int c = 0; c < one.key.felts(); ++c)
              out.push_back(one.key.force(c)), out.push_back(one.key.compression(c));
            out.push_back(one.key.speed());
          },
          [&](int) { one.key.close(); });
      for (int s = 0; s < one.key.strings(); ++s) {
        const auto& x = one.key.string(s / 2, s % 2);
        for (int n = 0; n < x.partials(); ++n) out.push_back(x.position(n)), out.push_back(x.velocity(n));
      }
    };
    play(std::integral_constant<int, bdsm::kBlockLanes>{}, all[0]);
    play(std::integral_constant<int, 1>{}, all[1]);
    REQUIRE(all[0].size() == all[1].size());
    std::size_t differ = 0;
    for (std::size_t i = 0; i < all[0].size(); ++i) differ += all[0][i] == all[1][i] ? 0 : 1;
    CHECK(differ == 0);
    CHECK(std::all_of(all[0].begin(), all[0].end(), [](double x) { return std::isfinite(x); }));
  }
}

// Claim: init takes exactly the bytes it says; init and build refuse what they cannot work with; a damper
// cannot fall inside a block, a felt that is compressed cannot change, and pulls at a point that a string's
// damper does not have leave it as it is. Method: each refusal by itself.
TEST_CASE("keys in blocks: refusals, and the memory is exact", "[blocks]") {
  constexpr int B = 16;
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  using Key = BlockKey<B>;
  using Unison = Key::Unison<double>;
  OneKey<B> good(60);
  REQUIRE(good.size.felts == 3);
  REQUIRE(good.full > 0.0);

  // 1. Sizes.
  const std::size_t bytes = Key::required_bytes(good.size);
  CHECK(bytes > 0);
  const auto no_size = [&good](auto&& spoil) {
    Key::Size s = good.size;
    spoil(s);
    bdsm::HeapArena arena(64);
    Key key;
    return Key::required_bytes(s) == 0 && key.init(arena, s) == Status::invalid_argument &&
           arena.used() == 0 && key.felts() == 0;
  };
  CHECK(no_size([](Key::Size& s) { s.felts = 0; }));
  CHECK(no_size([](Key::Size& s) { s.felts = 4; }));
  CHECK(no_size([](Key::Size& s) { s.partials[5] = 0; }));
  CHECK(no_size([](Key::Size& s) { s.steps = 0; }));
  CHECK(no_size([](Key::Size& s) { s.steps = bdsm::kMaxTouchSteps + 1; }));
  CHECK(no_size([](Key::Size& s) { s.points = 3; }));
  bdsm::HeapArena arena(bytes), short_by_one(bytes - 1);
  Key key, homeless;
  CHECK(homeless.init(short_by_one, good.size) == Status::out_of_memory);
  CHECK(homeless.felts() == 0);
  REQUIRE(key.init(arena, good.size) == Status::ok);
  CHECK(arena.used() == bytes);
  CHECK_FALSE(key.built());

  // 2. What a key can be made of.
  const auto refused = [&](auto&& spoil) {
    std::vector<Unison> strings = good.strings;
    if (strings.size() != 3) return false;  // for GCC, which would warn of an empty one's null pointer
    int port = 0;
    ContactLaw felt = good.felt;
    double y0 = good.y0, sample = kT;
    spoil(strings, port, felt, y0, sample);
    return key.build(std::span<const Unison>(strings), port, felt, y0, sample) == Status::invalid_argument &&
           !key.built();
  };
  using Strings = std::vector<Unison>;
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) { s.pop_back(); }));
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) { s[1].string[1] = nullptr; }));
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) { s[2].row[0] = -1; }));
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) { s[2].row[0] = Key::kMaxStrings; }));
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) { s[0].share[1] = kNan; }));
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) { s[0].weight[1] = kInf; }));
  CHECK(refused([](Strings& s, int&, ContactLaw&, double&, double&) {
    s[0].string[0] = &workshop().string(0, 0, 0);  // A0's: another number of partials
  }));
  CHECK(refused([](Strings&, int& port, ContactLaw&, double&, double&) { port = -1; }));
  CHECK(refused([](Strings&, int& port, ContactLaw&, double&, double&) { port = 3; }));
  CHECK(refused(
      [](Strings& s, int& port, ContactLaw&, double&, double&) { port = s[0].string[0]->dashpot_port(); }));
  CHECK(refused([](Strings&, int&, ContactLaw& felt, double&, double&) { felt.k = 0.0; }));
  CHECK(refused([](Strings&, int&, ContactLaw& felt, double&, double&) { felt.alpha = 0.5; }));
  CHECK(refused([](Strings&, int&, ContactLaw&, double& y0, double&) { y0 = 0.0; }));
  CHECK(refused([](Strings&, int&, ContactLaw&, double& y0, double&) { y0 = kNan; }));
  CHECK(refused([](Strings&, int&, ContactLaw&, double&, double& sample) { sample = kInf; }));
  CHECK(refused([](Strings&, int&, ContactLaw&, double&, double& sample) { sample = 0.5 * kT; }));
  CHECK(homeless.build(std::span<const Unison>(good.strings), 0, good.felt, good.y0, kT) ==
        Status::invalid_argument);
  REQUIRE(key.build(std::span<const Unison>(good.strings), 0, good.felt, good.y0, kT) == Status::ok);
  CHECK(key.built());
  CHECK(key.rows() == 2);
  CHECK(key.strings() == 6);

  // 3. Dampers: at a block's edge any strength, inside a block only what lies on the string already.
  OneKey<B>& one = good;
  CHECK(one.key.set_strength(0, 0, -1.0) == Status::invalid_argument);
  CHECK(one.key.set_strength(0, 0, kNan) == Status::invalid_argument);
  CHECK(OneKey<B>(108).key.set_strength(0, 0, 1.0) == Status::invalid_argument);  // C8 has no damper
  const std::array<double, 3> gaps{-1e-3, -1e-3, -1e-3};
  one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
  CHECK(one.key.set_strength(0, 0, one.full) == Status::not_ready);
  CHECK(one.key.string(0, 0).strength() == 0.0);
  one.key.close();
  one.set_dampers(one.full);
  one.key.open(one.speeds.data());
  CHECK(one.key.set_strength(0, 0, 0.0) == Status::ok);
  CHECK(one.key.set_strength(0, 0, 0.5 * one.full) == Status::ok);

  // 4. The felt changes only while none is compressed.
  one.key.strike(5.0);
  ContactLaw soft = one.felt;
  soft.k *= 0.5;
  CHECK(one.key.set_felt(soft));
  soft.k = -1.0;
  CHECK_FALSE(one.key.set_felt(soft));
  for (int m = 0; m < B; ++m) one.key.before(m), one.key.after(m);
  REQUIRE(one.key.compression(0) > 0.0);
  CHECK_FALSE(one.key.set_felt(one.felt));
  CHECK_FALSE(one.key.clear(0.0));

  // 5. A shifted hammer misses the first string, but for a key that has no other.
  for (const int note : {21, 33, 60}) {
    INFO("note " << note);
    OneKey<B> soft_pedal(note);
    soft_pedal.key.enter(soft_pedal.places.data(), soft_pedal.speeds.data(), gaps.data());
    soft_pedal.key.strike(3.0, 1);
    for (int m = 0; m < B; ++m) soft_pedal.key.before(m), soft_pedal.key.after(m);
    CHECK((soft_pedal.key.force(0) > 0.0) == (note == 21));
    CHECK(soft_pedal.key.force(soft_pedal.key.felts() - 1) > 0.0);
  }

  // 6. Pulls where no damper's point is, C8's having none at all: string and felt stay at rest.
  for (const int note : {60, 108}) {
    INFO("note " << note);
    OneKey<B> rests(note);
    auto& string = rests.key.string(0, 0);
    const std::vector<double> pulls(at(B * rests.size.steps), 1.0);
    const std::array<const double*, 2> none{rests.moves[0].data(), rests.moves[1].data()};
    rests.key.enter(rests.places.data(), rests.speeds.data(), gaps.data());
    for (int m = 0; m < B; ++m) rests.key.before(m), rests.key.after(m);
    for (const int p : {-1, rests.size.points, rests.size.points + 1}) string.pull_more(p, pulls.data());
    rests.key.realign(none.data());
    rests.key.close();
    CHECK(rests.key.compression(0) == gaps[0]);
    for (int n = 0; n < string.partials(); ++n)
      CHECK((string.position(n) == 0.0 && string.velocity(n) == 0.0));
  }
}

// Claim: what a key says of itself is so: a hammer's speed and energy, its felts' compressions, whether it is
// clear, and gaps from which it comes back to where it was; nothing on the audio path allocates (T5). Method:
// a blow on one key, block by block, each call at least once under the watch.
TEST_CASE("keys in blocks: a blow from the throw to the catch, nothing allocates", "[blocks][rt]") {
  constexpr int B = 16;
  OneKey<B> one(60);
  const std::array<double, 3> gaps{-3e-3, -3.01e-3, -2.99e-3};
  const std::array<double, static_cast<std::size_t>(B)> none{};
  const std::array<const double*, 2> nothing{none.data(), none.data()};
  std::array<double, 3> again{};
  bdsm::BlockKeyAudit<B> audit;
  double most = 0.0, sum = 0.0, energy = 0.0, caught = 0.0;
  int blocks = 0;
  bool thrown = false;
  bdsmtest::rt::g_allocs = 0;
  bdsmtest::rt::g_watch = true;
  for (int s = 0; s < 6; ++s) (void)one.key.set_strength(s / 2, s % 2, one.full);
  one.key.string(0, 0).copy_state(one.key.string(0, 1));
  one.key.enter(one.places.data(), one.speeds.data(), gaps.data());
  one.key.catch_up<true>(5);
  for (int s = 0; s < 6; ++s) (void)one.key.set_strength(s / 2, s % 2, 0.0);
  one.key.strike(4.0);
  (void)one.key.set_felt(one.felt);
  thrown = one.key.thrown();
  energy = one.key.kinetic();
  for (int m = 5; m < B; ++m) one.key.before<true>(m), one.key.after(m);
  one.key.realign<true>(nothing.data());
  one.key.audited_close(one.places.data(), one.speeds.data(), audit);
  for (; one.key.thrown() && blocks < 60; ++blocks) {
    one.key.open(one.speeds.data());
    one.key.mark();
    one.key.before(0), one.key.after(0);
    one.key.back();
    for (int m = 0; m < B; ++m) {
      one.key.before(m);
      sum += one.key.push(0, m) + one.key.push(1, m) + one.key.compression(1);
      most = std::max(most, one.key.force(1));
      one.key.after(m);
      if (one.key.clear(1e-3)) caught = one.key.stop();
    }
    one.key.string(1, 0).pull_more(1, none.data());
    one.key.realign(nothing.data());
    one.key.close();
  }
  for (int c = 0; c < 3; ++c) again[at(c)] = one.key.gap(c, one.places.data());
  bdsmtest::rt::g_watch = false;
  CHECK(bdsmtest::rt::g_allocs.load() == 0);
  CHECK(thrown);
  CHECK_FALSE(one.key.thrown());
  CHECK(std::isfinite(sum));
  CHECK(most > 5.0);
  // The hammer's mass is tau / y0. It keeps a part of its energy, and stands still when it has been caught.
  const double mass = kT / one.size.steps / one.y0;
  CHECK(std::fabs(energy - 0.5 * mass * 16.0) < 1e-15);
  CHECK(caught > 0.0);
  CHECK(caught < 0.9 * energy);
  CHECK(one.key.kinetic() == 0.0);
  // The gaps are as far apart as they were; the hammer has fallen back by a millimeter.
  CHECK(std::fabs((again[1] - again[0]) - (gaps[1] - gaps[0])) < 1e-15);
  CHECK(std::fabs((again[2] - again[0]) - (gaps[2] - gaps[0])) < 1e-15);
  CHECK(one.key.evaluations() > 0);
  CHECK(one.key.misses() == 0);
}
