#pragma once
// -- Tests / The accuracy gate: is another form of the step at least as right as the engine's? --------------
// OBJECT:    the gate of ADR-0003 2.1 with the rule of ADR-0015 7. A piano plays a scene; at forty moments or
//            more the exact step (exact_step.hpp) and a candidate start from the piano's own state, all three
//            go on through the same samples, and the candidate's distance from the exact motion is compared
//            with the engine's. run_gate() plays it, Tally judges, Verdict says what was found in words and
//            numbers.
// INVARIANT: the engine's piano is never changed by being judged; engine, exact step and candidate see the
//            same state at a run's start and the same dampers in every sample; a verdict names every
//            quantity that fails, over which stretch of time, by how much, and the limit.
// ENFORCED:  test: test_gate.cpp's "The gate: ..." cases (the engine against itself passes; steps with an
//            error of known size fail, each by the quantity that the error touches; numbers made up on both
//            sides of every limit).
// SEE:       ADR-0003 2.1 and 7.3 (why, and what is compared), ADR-0015 7 (the rule, and how often it is
//            right), ADR-0017 9 (LV1: the scenes for strings in blocks); test_gate.cpp (how to run it on the
//            whole piano), test_block_key.cpp (a candidate that is judged by it).
//
// Why a ratio over many runs. Two forms of the step that are equally good round differently, so neither is
// always the nearer one to the truth. One run says who was lucky. Over forty runs, each a little different
// (other keys, other strengths, other moments), the luck evens out and what is left is whether one of them is
// worse. So for each quantity and run the gate takes the candidate's error over the engine's, and the mean of
// these ratios counts.
//
//   quantities   the speeds of the bridge's rows; the felts' forces; what the microphones hear of the board;
//                and at a run's end every number of the state, weighted so that its square is an energy
//   measures     the root of the mean square of the error, and its largest value
//   stretches    the first millisecond of a run, its first 20 ms, and all of it. An error that builds up
//                slowly shows in the longer ones, one that is there from the start in the shortest
//
// The rule (Tally::verdict). With m the mean of a ratio over the runs and u its uncertainty (twice its
// standard error, 95%), the candidate fails
//
//   - where m - u > 1.1: it is worse on average, and that is no chance;
//   - where its largest error in any run is above five times the engine's largest in any run: an error that
//     comes only now and then does not show in a mean;
//   - when more of its solves for the felts' forces missed their tolerance than of the engine's.
//
// While some u is above 0.1 more runs are played, up to 200. What is uncertain even then is neither passed
// nor failed ("open"), and goes to the project's owner. With fewer than forty runs a verdict calls itself a
// trial.
//
// What it does not judge. The energy balance of a candidate is a test of its own (T3; LV3 for blocks). The
// network behind the board and the case only listen, to numbers that are judged here.
//
// How to put a new form of the step through it. Derive from Candidate: begin() takes over the engine's state,
// go() plays the next samples with the events, dampers and hammers it is given and returns what the engine's
// Player would have recorded, end() returns the state in the exact step's order (CoupledStep::state_of reads
// it from a cluster). Then run_gate() with each of the scenes below. A form that replaces the computation of
// some keys only can take the exact step for all the rest (Deputy in exact_step.hpp; keys_in_blocks.hpp does
// it).
//
// Hammers thrown in a run. The engine is the one that plays the notes. What the player notes of a throw (how
// fast, which strings, which felt) is given to the others before the same sample, and to know beforehand
// which felts are to be followed, a run's note-ons are looked up before it begins (`to_throw`).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

#include "exact/dd.hpp"
#include "exact/exact_step.hpp"

namespace bdsmtest::exact {

struct MicNow {
  friend constexpr auto reveal(MicNow) noexcept;
};
struct MicBefore {
  friend constexpr auto reveal(MicBefore) noexcept;
};
struct PianoBlocksMember {
  friend constexpr auto reveal(PianoBlocksMember) noexcept;
};
template struct Reveal<MicNow, &bdsm::TwoAxisBridge<double>::mic_now_>;
template struct Reveal<MicBefore, &bdsm::TwoAxisBridge<double>::mic_prev_>;
template struct Reveal<PianoBlocksMember, &bdsm::Piano<double>::blocks_>;
/// Which of these tags reveals the blocks of a piano of type P.
template <class P>
struct BlocksOf;
template <>
struct BlocksOf<bdsm::Piano<double>> {
  using Tag = PianoBlocksMember;
};

// ===========================================================================================================
// The rule
// ===========================================================================================================

/// The gate's limits (ADR-0015 7). Tests play fewer runs; the numbers that decide stay.
struct Rule {
  int starts = 40;       ///< runs at least
  int most = 200;        ///< and at most, while a mean is uncertain
  double limit = 1.1;    ///< the most that a mean ratio may be
  double spread = 0.1;   ///< the uncertainty of a mean above which more runs are played
  double outlier = 5.0;  ///< the most that the largest error may be, over the engine's largest
};

/// What the gate found.
enum class Result : std::uint8_t {
  passed,  ///< nowhere worse
  failed,  ///< worse somewhere: Verdict::reasons
  open,    ///< still uncertain after the most runs
};
struct Verdict {
  Result result = Result::open;
  int runs = 0;
  std::vector<std::string> reasons;  ///< one sentence for everything that failed or stayed open
  std::string table;                 ///< every ratio, a line each

  /// The whole finding, for a test's message or a file.
  [[nodiscard]] std::string text() const {
    std::string out = table;
    out += result == Result::passed ? "passed" : result == Result::failed ? "failed" : "open";
    out += " after " + std::to_string(runs) + " runs\n";
    for (const std::string& r : reasons) out += "  " + r + "\n";
    return out;
  }
};

/// The candidate's errors against the engine's, run by run, and the judgement over them. A cell is one ratio:
/// a quantity ("the bridge") over a stretch of the runs by one measure ("over 20 ms, rms").
class Tally {
 public:
  explicit Tally(const Rule& rule) : rule_(rule) {}

  /// One run's errors in one cell, each over the largest value that the quantity took.
  void add(const std::string& quantity, const std::string& how, double engine, double candidate) {
    Cell* c = nullptr;
    for (Cell& one : cells_)
      if (one.quantity == quantity && one.how == how) c = &one;
    if (c == nullptr) {
      c = &cells_.emplace_back();
      c->quantity = quantity;
      c->how = how;
    }
    // Where the engine has made no error at all, neither may the candidate.
    const double none = candidate == 0.0 ? 1.0 : std::numeric_limits<double>::infinity();
    c->ratio.push_back(engine > 0.0 ? candidate / engine : none);
    c->engine += engine;
    c->candidate += candidate;
    c->engine_most = std::max(c->engine_most, engine);
    c->candidate_most = std::max(c->candidate_most, candidate);
  }
  /// One run is complete, with the felts' solves that missed their tolerance in it.
  void close_run(std::uint64_t engine_misses, std::uint64_t candidate_misses) {
    ++runs_;
    engine_misses_ += engine_misses;
    candidate_misses_ += candidate_misses;
  }
  /// Whether more runs are asked for: too few yet, or a mean that is still too uncertain, unless the
  /// candidate has failed already.
  [[nodiscard]] bool wants_more() const {
    if (runs_ < rule_.starts) return true;
    return runs_ < rule_.most && result() == Result::open;
  }
  /// The judgement so far.
  [[nodiscard]] Result result() const {
    if (candidate_misses_ > engine_misses_) return Result::failed;
    Result all = Result::passed;
    for (const Cell& c : cells_) {
      const Result one = judge(c);
      if (one == Result::failed) return one;
      if (one == Result::open) all = one;
    }
    return all;
  }
  /// The judgement in words and numbers. Of each quantity the reasons name the worst cell; the table has all.
  [[nodiscard]] Verdict verdict() const {
    Verdict v;
    v.runs = runs_;
    v.result = result();
    std::vector<const Cell*> worst;  // per quantity that is not passed
    for (const Cell& c : cells_) {
      const double n = static_cast<double>(c.ratio.size());
      v.table += print("  %-18s %-20s %8.3f +- %-7.3f errors %.1e and %.1e, at worst %.1e and %.1e\n",
                       c.quantity.c_str(), c.how.c_str(), mean(c), uncertainty(c), c.engine / n,
                       c.candidate / n, c.engine_most, c.candidate_most);
      if (judge(c) == Result::passed) continue;
      const Cell** same = nullptr;
      for (const Cell*& w : worst)
        if (w->quantity == c.quantity) same = &w;
      if (same == nullptr)
        worst.push_back(&c);
      else if (weight(c) > weight(**same))
        *same = &c;
    }
    for (const Cell* c : worst) {
      const double n = static_cast<double>(c->ratio.size());
      const double m = mean(*c), u = uncertainty(*c);
      const std::string where = c->quantity + " " + c->how + ": ";
      if (!(m - u <= rule_.limit))
        v.reasons.push_back(where +
                            print("%.2f +- %.2f times the engine's error, and %.1f is the most. Of the "
                                  "largest value it is %.1e, the engine's %.1e",
                                  m, u, rule_.limit, c->candidate / n, c->engine / n));
      else if (c->candidate_most > rule_.outlier * c->engine_most)
        v.reasons.push_back(where +
                            print("in its worst run %.1f times the engine's worst error, and %.0f is the "
                                  "most. Of the largest value it is %.1e, the engine's %.1e",
                                  c->candidate_most / c->engine_most, rule_.outlier, c->candidate_most,
                                  c->engine_most));
      else
        v.reasons.push_back(where +
                            print("%.2f +- %.2f times the engine's error, too uncertain to tell", m, u));
    }
    if (candidate_misses_ > engine_misses_)
      v.reasons.push_back("the felts' solves missed their tolerance " + std::to_string(candidate_misses_) +
                          " times, the engine's " + std::to_string(engine_misses_));
    if (runs_ < Rule{}.starts)
      v.reasons.push_back("a trial: " + std::to_string(runs_) + " runs, and the gate asks for " +
                          std::to_string(Rule{}.starts));
    return v;
  }

 private:
  struct Cell {
    std::string quantity, how;
    std::vector<double> ratio;                       ///< per run: the candidate's error over the engine's
    double engine = 0.0, candidate = 0.0;            ///< the errors' sums over the runs
    double engine_most = 0.0, candidate_most = 0.0;  ///< and their largest
  };
  [[nodiscard]] static double mean(const Cell& c) {
    double sum = 0.0;
    for (const double r : c.ratio) sum += r;
    return sum / static_cast<double>(c.ratio.size());
  }
  /// Twice the standard error of the mean; without limit for a single run.
  [[nodiscard]] static double uncertainty(const Cell& c) {
    const auto n = static_cast<double>(c.ratio.size());
    if (n < 2.0) return std::numeric_limits<double>::infinity();
    const double m = mean(c);
    double sum = 0.0;
    for (const double r : c.ratio) sum += (r - m) * (r - m);
    return 2.0 * std::sqrt(sum / (n - 1.0) / n);
  }
  /// The rule for one cell (the overview). Written so that a NaN and an infinite ratio fail.
  [[nodiscard]] Result judge(const Cell& c) const {
    const double m = mean(c), u = uncertainty(c);
    if (!std::isfinite(m) || m - u > rule_.limit) return Result::failed;
    if (!(c.candidate_most <= rule_.outlier * c.engine_most)) return Result::failed;
    return u <= rule_.spread ? Result::passed : Result::open;
  }
  /// How bad a cell is, to name the worst of a quantity: a failed one before one that is only uncertain.
  [[nodiscard]] double weight(const Cell& c) const {
    const double m = mean(c);
    if (std::isnan(m)) return std::numeric_limits<double>::infinity();
    return judge(c) == Result::failed ? 1e6 + m : m;
  }
  /// printf into a string.
  template <class... Args>
  [[nodiscard]] static std::string print(const char* format, Args... args) {
    std::array<char, 400> s{};
    std::snprintf(s.data(), s.size(), format, args...);
    return s.data();
  }

  Rule rule_;
  std::vector<Cell> cells_;
  int runs_ = 0;
  std::uint64_t engine_misses_ = 0, candidate_misses_ = 0;
};

// ===========================================================================================================
// What is played, and what is recorded
// ===========================================================================================================

/// A MIDI message, `at` samples after a stretch's first sample.
struct Event {
  int at = 0;
  std::array<std::uint8_t, 3> bytes{};
};
[[nodiscard]] inline Event note_on(int at, int note, int velocity) {
  return {at, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
[[nodiscard]] inline Event note_off(int at, int note) {
  return {at, {0x80, static_cast<std::uint8_t>(note), 64}};
}
[[nodiscard]] inline Event pedal(int at, int value) {
  return {at, {0xB0, 64, static_cast<std::uint8_t>(value)}};
}
[[nodiscard]] inline Event una_corda(int at, bool down) {
  return {at, {0xB0, 67, static_cast<std::uint8_t>(down ? 127 : 0)}};
}
[[nodiscard]] inline bool throws(const Event& e) { return e.bytes[0] == 0x90 && e.bytes[2] > 0; }

/// What a computation has made of a stretch, sample after sample: per sample the rows of the bridge [m/s],
/// the felts' mean forces [N] in the order of CoupledStep::felts(), and the mics' pressures of the board
/// [Pa].
struct Motion {
  std::vector<dd> bridge, force, sound;
};
/// What drives a stretch: the events in it, and what they led to in the engine: the dampers' strengths from
/// each sample on where they change, and the hammers that were thrown.
struct Inputs {
  struct Dampers {
    int at = 0;                    ///< from this sample of the stretch on
    std::vector<double> strength;  ///< CoupledStep::damper_strengths
  };
  struct Hammer {
    int at = 0;  ///< before this sample of the stretch
    Throw how;
  };
  std::vector<Event> events;
  std::vector<Dampers> dampers;
  std::vector<Hammer> hammers;
};

/// The same piano with every string sample by sample: the step that the gate measures everything else against
/// (ADR-0017 3.2). A piano of the default spec goes in blocks.
[[nodiscard]] inline bdsm::PianoSpec sample_by_sample(bdsm::PianoSpec spec) {
  spec.blocks = false;
  return spec;
}

inline constexpr int kMics = 2;  ///< the two channels

/// A piano of the engine, of type P, that plays events and is recorded sample by sample.
template <class P>
class PlayerOf {
 public:
  /// The piano of `spec` on the spec's own board ...
  explicit PlayerOf(const bdsm::PianoSpec& spec)
      : PlayerOf(P::required_bytes(spec),
                 [&spec](P& piano, bdsm::Arena& arena) { return piano.init(arena, spec); }) {}
  /// ... or the one that init(piano, arena) builds in an arena of so many bytes.
  template <class Init>
  PlayerOf(std::size_t bytes, Init&& init)
      : arena_(std::make_unique<bdsm::HeapArena>(bytes)),
        piano_(std::make_unique<P>()),
        ready_(init(*piano_, *arena_) == bdsm::Status::ok) {}

  [[nodiscard]] bool ready() const { return ready_; }
  [[nodiscard]] const P& piano() const { return *piano_; }
  /// The same piano, to call what the player does not.
  [[nodiscard]] P& piano() { return *piano_; }
  [[nodiscard]] const bdsm::Cluster<double>& cluster() const { return piano_->cluster(); }

  /// n samples with the events that fall in them.
  void play(const std::vector<Event>& events, int n) {
    std::vector<float> left(at(n)), right(at(n));
    std::vector<bdsm::TimedMidi> midi = midi_of(events, 0, n);
    piano_->process(midi.data(), static_cast<int>(midi.size()), left.data(), right.data(), n);
  }
  /// The same, recorded: the motion, and in `inputs` the dampers' strengths as they change. (Those are the
  /// cluster's. A piano whose strings go in blocks, where the cluster has neither motion nor dampers for a
  /// while, has its motion recorded from the blocks, and its dampers not.)
  Motion record(Inputs& inputs, int n, const std::vector<FeltId>& felts) {
    Motion out;
    const auto& host = (cluster().*reveal(ClusterHosts{}))[0];
    const bdsm::ModalBank<double>& board = *(cluster().*reveal(ClusterBanks{}))[at(host.bank)];
    const auto& blocks = (*piano_).*reveal(typename BlocksOf<P>::Tag{});
    for (int i = 0; i < n; ++i) {
      std::vector<bdsm::TimedMidi> midi = midi_of(inputs.events, i, 1);
      float left = 0.0F, right = 0.0F;
      std::array<double, kMics> heard{};
      bdsm::PianoTelemetry telemetry;
      for (int j = 0; j < kMics; ++j) telemetry.board[j] = &heard[at(j)];
      piano_->process(midi.data(), static_cast<int>(midi.size()), &left, &right, 1, &telemetry);
      for (const Event& e : inputs.events)
        if (e.at == i && throws(e)) inputs.hammers.push_back({i, throw_of(e)});
      // The dampers move at the start of a step, so what they are after it they were in it.
      std::vector<double> now = CoupledStep<dd>::damper_strengths(cluster());
      if (now != strengths_) {
        strengths_ = now;
        inputs.dampers.push_back({i, std::move(now)});
      }
      for (int r = 0; r < cluster().host_ports(); ++r)
        out.bridge.emplace_back(blocks.inside() ? blocks.row_speed(r)
                                                : board.flow_end(cluster().host_bank_port(r)));
      for (const FeltId& f : felts) {
        if (blocks.inside())
          out.force.emplace_back(
              blocks.force(f.group < 0 ? cluster() : *cluster().substep_group(f.group).fast(), f.contact));
        else
          out.force.emplace_back(f.group < 0 ? cluster().contact_state(f.contact).force
                                             : cluster().substep_group(f.group).mean_force(f.contact));
      }
      for (const double p : heard) out.sound.emplace_back(p);
    }
    return out;
  }
  /// How many solves for the felts' forces have missed their tolerance so far.
  [[nodiscard]] std::uint64_t misses() const { return piano_->solver_failures(); }
  /// The felts of a key's hammer, in the order of its unison strings.
  [[nodiscard]] std::vector<FeltId> felts_of(int note) const {
    std::vector<FeltId> out;
    const int k = note - P::kLowestNote;
    int group = -1;
    for (int g = 0; g < cluster().substep_groups(); ++g)
      if (cluster().substep_group(g).fast() == &piano_->contact_cluster(k)) group = g;
    for (int i = 0; i < piano_->spec().keys[k].key.unison; ++i)
      out.push_back({group, piano_->contact_id(k, i)});
    return out;
  }
  /// The felts of all hammers that these events will throw.
  [[nodiscard]] std::vector<FeltId> felts_thrown(const std::vector<Event>& events) const {
    std::vector<FeltId> out;
    for (const Event& e : events)
      if (throws(e))
        for (const FeltId& f : felts_of(e.bytes[1])) out.push_back(f);
    return out;
  }

 private:
  /// The hammer that a note-on has just thrown, after the first sample of its flight. How fast, the touch
  /// curve says; which of its strings it was sent past (una corda), and with which felt, stands in its
  /// contacts.
  [[nodiscard]] Throw throw_of(const Event& e) const {
    Throw t;
    const auto& home = piano_->contact_cluster(e.bytes[1] - P::kLowestNote);
    t.felts = felts_of(e.bytes[1]);
    t.speed_mps = piano_->spec().control.params.touch.speed_mps(bdsm::velocity14(e.bytes[2]));
    t.first = home.contact_state(t.felts[0].contact).compression < CoupledStep<dd>::kReach ? 1 : 0;
    t.law = home.contact_law(t.felts[0].contact);
    return t;
  }
  /// The events in the n samples from `from` on, as the piano takes them.
  [[nodiscard]] static std::vector<bdsm::TimedMidi> midi_of(const std::vector<Event>& events, int from,
                                                            int n) {
    std::vector<bdsm::TimedMidi> out;
    for (const Event& e : events) {
      if (e.at < from || e.at >= from + n) continue;
      bdsm::TimedMidi m;
      m.offset = e.at - from;
      m.size = 3;
      std::copy(e.bytes.begin(), e.bytes.end(), std::begin(m.bytes));
      out.push_back(m);
    }
    return out;
  }

  std::unique_ptr<bdsm::HeapArena> arena_;
  std::unique_ptr<P> piano_;
  bool ready_ = false;
  std::vector<double> strengths_;  ///< the dampers as last recorded
};
/// The piano that the gate judges by.
using Player = PlayerOf<bdsm::Piano<double>>;

/// A CoupledStep taken over from a piano's present state, with its microphones. `to_throw`: felts of hammers
/// at rest that will be thrown.
template <class R>
[[nodiscard]] CoupledStep<R> take_over(const bdsm::Piano<double>& piano, Order order = Order::as_listed,
                                       std::vector<FeltId> to_throw = {}) {
  CoupledStep<R> step(piano.cluster(), order, std::move(to_throw));
  if (step.refusal().empty())
    step.listen(piano.bridge().*reveal(MicNow{}), piano.bridge().*reveal(MicBefore{}), piano.bridge().mics());
  return step;
}
/// Its motion through a stretch, with the dampers that the engine had, and the hammers that it threw.
template <class R>
[[nodiscard]] Motion follow(CoupledStep<R>& step, const Inputs& inputs, int n) {
  Motion out;
  std::size_t next = 0, thrown = 0;
  for (int i = 0; i < n; ++i) {
    for (; next < inputs.dampers.size() && inputs.dampers[next].at == i; ++next)
      step.set_dampers(inputs.dampers[next].strength);
    for (; thrown < inputs.hammers.size() && inputs.hammers[thrown].at == i; ++thrown)
      step.strike(inputs.hammers[thrown].how);
    step.step();
    for (int r = 0; r < step.rows(); ++r) out.bridge.emplace_back(step.row(r));
    for (int f = 0; f < static_cast<int>(step.felts().size()); ++f) out.force.emplace_back(step.force(f));
    for (int j = 0; j < kMics; ++j) out.sound.emplace_back(step.sound(j));
  }
  return out;
}

// ===========================================================================================================
// The candidates
// ===========================================================================================================

/// Another form of the step, for the gate. One is used for all runs of a scene, in this order: for each run
/// lead(), begin(), go() once or several times, end().
class Candidate {
 public:
  Candidate() = default;
  Candidate(const Candidate&) = delete;
  Candidate& operator=(const Candidate&) = delete;
  virtual ~Candidate() = default;

  /// What the engine plays before a run, for a candidate that plays along.
  virtual void lead(const std::vector<Event>& /*events*/, int /*n*/) {}
  /// Take over the engine's state. `to_throw`: the felts of hammers at rest that the run will throw, which
  /// are recorded like those in flight. False if it cannot.
  [[nodiscard]] virtual bool begin(const bdsm::Piano<double>& engine,
                                   const std::vector<FeltId>& to_throw) = 0;
  /// The next n samples.
  [[nodiscard]] virtual Motion go(const Inputs& inputs, int n) = 0;
  /// The state now, in the order of the exact step `truth`.
  [[nodiscard]] virtual CoupledStep<dd>::State end(const CoupledStep<dd>& truth) = 0;
  /// Solves for the felts' forces that have missed their tolerance, since the first run.
  [[nodiscard]] virtual std::uint64_t misses() const { return 0; }
};

/// The engine itself: a second piano of the same plan that plays the same notes.
class Twin final : public Candidate {
 public:
  explicit Twin(const bdsm::PianoSpec& spec) : player_(sample_by_sample(spec)) {}
  void lead(const std::vector<Event>& events, int n) override { player_.play(events, n); }
  [[nodiscard]] bool begin(const bdsm::Piano<double>& engine, const std::vector<FeltId>& to_throw) override {
    felts_ = take_over<dd>(engine, Order::as_listed, to_throw).felts();
    return player_.ready() && player_.piano().energy() == engine.energy();
  }
  [[nodiscard]] Motion go(const Inputs& inputs, int n) override {
    Inputs mine;
    mine.events = inputs.events;
    return player_.record(mine, n, felts_);
  }
  [[nodiscard]] CoupledStep<dd>::State end(const CoupledStep<dd>& truth) override {
    return truth.state_of(player_.cluster());
  }
  [[nodiscard]] std::uint64_t misses() const override { return player_.misses(); }

 private:
  Player player_;
  std::vector<FeltId> felts_;
};

/// The step of exact_step.hpp in the numbers of R, with an error put in on purpose (or none): R = double is
/// the same equations in another order of the sums, R = dd with an error has that error and no other.
template <class R>
class Stepped final : public Candidate {
 public:
  explicit Stepped(std::function<void(CoupledStep<R>&)> spoil = {}) : spoil_(std::move(spoil)) {}
  [[nodiscard]] bool begin(const bdsm::Piano<double>& engine, const std::vector<FeltId>& to_throw) override {
    step_ = std::make_unique<CoupledStep<R>>(take_over<R>(engine, Order::as_listed, to_throw));
    if (!step_->refusal().empty()) return false;
    if (spoil_) spoil_(*step_);
    return true;
  }
  [[nodiscard]] Motion go(const Inputs& inputs, int n) override { return follow(*step_, inputs, n); }
  [[nodiscard]] CoupledStep<dd>::State end(const CoupledStep<dd>& /*truth*/) override {
    const auto mine = step_->state();
    return {mine.x, mine.scale};
  }

 private:
  std::function<void(CoupledStep<R>&)> spoil_;
  std::unique_ptr<CoupledStep<R>> step_;
};

// ===========================================================================================================
// The scenes
// ===========================================================================================================

/// What is played for a gate: before every run `lead` samples, then the run itself. Each run is a little
/// different from the others. The functions below make scenes of runs of 20 ms at the rate fs.
struct Scene {
  std::string name;
  int lead = 0;    ///< samples before a run, long enough for the hammers of its notes to be back at rest
  int length = 0;  ///< samples of a run
  /// Run i's events, by samples from its start: negative ones fall into the lead.
  std::function<std::vector<Event>(int i)> play;

  /// Both are whole control ticks, so that a run begins where strings in blocks have a state.
  Scene(std::string called, double fs)
      : name(std::move(called)), lead(ticks(62.5, fs)), length(ticks(20.0, fs)) {}
  /// The whole control ticks nearest to so many milliseconds, in samples.
  [[nodiscard]] static int ticks(double ms, double fs) {
    constexpr int n = bdsm::kControlPeriod;
    return n * static_cast<int>(std::lround(0.001 * ms * fs / n));
  }
  /// So many milliseconds in samples.
  [[nodiscard]] static int samples(double ms, double fs) {
    return static_cast<int>(std::lround(0.001 * ms * fs));
  }
};

/// The keys and strengths of run i: three of the keys, each time others, from soft to hard.
[[nodiscard]] inline std::vector<Event> chord(const std::vector<int>& keys, int i, int at_sample) {
  std::vector<Event> out;
  const int n = static_cast<int>(keys.size());
  for (int j = 0; j < 3; ++j) {
    const int key = keys[at((i * 2 + j * 3) % n)];
    out.push_back(note_on(at_sample, key, 35 + (i * 23 + j * 31) % 85));
  }
  return out;
}
/// The keys of run i let go.
[[nodiscard]] inline std::vector<Event> release(const std::vector<int>& keys, int i, int at_sample) {
  std::vector<Event> out;
  for (const Event& e : chord(keys, i, at_sample)) out.push_back(note_off(at_sample, e.bytes[1]));
  return out;
}
inline void append(std::vector<Event>& to, const std::vector<Event>& more) {
  to.insert(to.end(), more.begin(), more.end());
}

/// Chords ring under the pedal: no damper touches a string, no hammer is near.
[[nodiscard]] inline Scene ringing(const std::vector<int>& keys, double fs) {
  Scene s("ringing under the pedal", fs);
  s.play = [keys, lead = s.lead, strike = Scene::samples(2.0, fs), up = Scene::samples(30.0, fs)](int i) {
    std::vector<Event> e{pedal(-lead, 127)};
    append(e, chord(keys, i, strike - lead));
    append(e, release(keys, i, up - lead));
    return e;
  };
  return s;
}
/// Chords are held without the pedal: their strings ring, the dampers lie on all others.
[[nodiscard]] inline Scene held(const std::vector<int>& keys, double fs) {
  Scene s("held, the other strings damped", fs);
  s.play = [keys, lead = s.lead, strike = Scene::samples(2.0, fs)](int i) {
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    append(e, chord(keys, i, strike - lead));
    return e;
  };
  return s;
}
/// Chords have been struck and let go again: every damper lies on its strings, which have all but died away.
[[nodiscard]] inline Scene resting(const std::vector<int>& keys, double fs) {
  Scene s("at rest, every damper down", fs);
  s.lead = Scene::ticks(100.0, fs);  // the dampers take some 60 ms to fall
  s.play = [keys, lead = s.lead, strike = Scene::samples(2.0, fs), up = Scene::samples(8.0, fs)](int i) {
    std::vector<Event> e = chord(keys, i, strike - lead);
    append(e, release(keys, i, up - lead));
    return e;
  };
  return s;
}
/// Hammers strike in the run: the chord is thrown in the last sample before it.
[[nodiscard]] inline Scene struck(const std::vector<int>& keys, double fs) {
  Scene s("struck", fs);
  s.play = [keys, lead = s.lead](int i) {
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    append(e, chord(keys, i, -1));
    return e;
  };
  return s;
}
/// Hammers strike, and the keys are let go within a millisecond: the dampers fall on strings that the felts
/// still touch.
[[nodiscard]] inline Scene let_go(const std::vector<int>& keys, double fs) {
  Scene s("struck and let go at once", fs);
  s.play = [keys, fs](int i) {
    std::vector<Event> e = chord(keys, i, -1);
    append(e, release(keys, i, Scene::samples(0.2 + 0.1 * (i % 7), fs)));
    return e;
  };
  return s;
}
/// Chords struck in the run, each run's before another sample of a control tick: 32 runs go through all of
/// them. In every fourth the una corda pedal is down.
[[nodiscard]] inline Scene struck_within(const std::vector<int>& keys, double fs) {
  Scene s("struck at any sample", fs);
  s.play = [keys, lead = s.lead](int i) {
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    e.push_back(una_corda(-lead, i % 4 == 3));
    append(e, chord(keys, i, (i * 5 + 3) % 32));
    return e;
  };
  return s;
}
/// The same chord three times in 40 ms: the later blows meet strings that ring, and a hammer that is still on
/// its way back, or has just been caught. In every other run the keys are let go in between, so that dampers
/// fall and lift again.
[[nodiscard]] inline Scene three_blows(const std::vector<int>& keys, double fs) {
  Scene s("three blows in 40 ms", fs);
  s.length = Scene::ticks(40.0, fs);
  s.play = [keys, fs, lead = s.lead](int i) {
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    for (int b = 0; b < 3; ++b) {
      const int blow = Scene::samples(13.0 * b, fs) + (i * 5 + 3) % 32;
      append(e, chord(keys, i, blow));
      if (i % 2 == 0 && b < 2) append(e, release(keys, i, blow + Scene::samples(6.0, fs)));
    }
    return e;
  };
  return s;
}
/// The pedal goes down, or comes up, all through the run, with a chord ringing.
[[nodiscard]] inline Scene pedal_moves(const std::vector<int>& keys, double fs) {
  Scene s("the pedal moves", fs);
  s.play = [keys, lead = s.lead, length = s.length, strike = Scene::samples(2.0, fs)](int i) {
    std::vector<Event> e;
    if (i > 0) e = release(keys, i - 1, -lead);
    append(e, chord(keys, i, strike - lead));
    for (int k = 0; k <= 16; ++k) {
      const int value = std::min(127, 8 * k);
      e.push_back(pedal(k * (length - 1) / 16, i % 2 == 0 ? value : 127 - value));
    }
    return e;
  };
  return s;
}

// ===========================================================================================================
// The gate
// ===========================================================================================================

/// Play `scene` on `engine` and judge `candidate` against it (the overview has the rule).
[[nodiscard]] inline Verdict run_gate(const Scene& scene, Player& engine, Candidate& candidate,
                                      const Rule& rule = {}) {
  constexpr int kChunk = 960;  // a run goes in stretches of at most this, so that a long one needs no memory
  struct Sums {
    double engine = 0.0, candidate = 0.0;            ///< the errors' squares, added up
    double engine_most = 0.0, candidate_most = 0.0;  ///< the largest errors
    double peak = 0.0;                               ///< the largest value of the quantity
    double count = 0.0;
  };
  Verdict failed;
  failed.result = Result::failed;
  if (!engine.ready()) {
    failed.reasons.emplace_back("the piano could not be built");
    return failed;
  }
  // The stretches of time: 1 ms, 20 ms, and the whole run (once, if a run is no longer than that).
  const double fs = engine.cluster().fs();
  std::vector<std::pair<std::string, int>> stretches{{"1 ms", static_cast<int>(std::lround(0.001 * fs))},
                                                     {"20 ms", static_cast<int>(std::lround(0.020 * fs))}};
  while (!stretches.empty() && 1.05 * stretches.back().second >= scene.length) stretches.pop_back();
  const double seconds = scene.length / fs;
  char whole[32];
  if (seconds < 1.0)
    std::snprintf(whole, sizeof whole, "%.3g ms", 1000.0 * seconds);
  else
    std::snprintf(whole, sizeof whole, "%.3g s", seconds);
  stretches.emplace_back(whole, scene.length);
  static constexpr const char* kNames[3] = {"the bridge", "the felts' forces", "the microphones"};

  Tally tally(rule);
  for (int i = 0; tally.wants_more(); ++i) {
    // 1. What comes before the run, on both, and the start from the engine's state.
    std::vector<Event> before, during;
    for (Event e : scene.play(i)) {
      if (e.at < 0) {
        e.at += scene.lead;
        before.push_back(e);
      } else {
        during.push_back(e);
      }
    }
    engine.play(before, scene.lead);
    candidate.lead(before, scene.lead);
    const std::vector<FeltId> to_throw = engine.felts_thrown(during);
    CoupledStep<dd> truth = take_over<dd>(engine.piano(), Order::as_listed, to_throw);
    if (!truth.refusal().empty()) {
      failed.reasons.push_back("the exact step cannot follow this piano: " + truth.refusal());
      return failed;
    }
    if (!candidate.begin(engine.piano(), to_throw)) {
      failed.reasons.emplace_back("the candidate could not take over the engine's state");
      return failed;
    }
    const std::uint64_t engine_misses = engine.misses(), candidate_misses = candidate.misses();
    // 2. The run, stretch by stretch: the engine first, which tells what its dampers did.
    std::vector<Sums> sums(3 * stretches.size());
    for (int from = 0; from < scene.length; from += kChunk) {
      const int n = std::min(kChunk, scene.length - from);
      Inputs inputs;
      for (Event e : during)
        if (e.at >= from && e.at < from + n) {
          e.at -= from;
          inputs.events.push_back(e);
        }
      const Motion was = engine.record(inputs, n, truth.felts());
      const Motion is = follow(truth, inputs, n);
      const Motion now = candidate.go(inputs, n);
      const std::array<const std::vector<dd>*, 3> a{&was.bridge, &was.force, &was.sound};
      const std::array<const std::vector<dd>*, 3> t{&is.bridge, &is.force, &is.sound};
      const std::array<const std::vector<dd>*, 3> b{&now.bridge, &now.force, &now.sound};
      for (std::size_t q = 0; q < 3; ++q) {
        const std::size_t width = t[q]->size() / at(n);
        if (b[q]->size() != t[q]->size()) {
          failed.reasons.push_back(std::string("the candidate recorded no ") + kNames[q]);
          return failed;
        }
        for (std::size_t x = 0; x < t[q]->size(); ++x) {
          const int sample = from + static_cast<int>(x / width);
          const double da = std::fabs(value((*a[q])[x] - (*t[q])[x]));
          const double db = std::fabs(value((*b[q])[x] - (*t[q])[x]));
          const double size = std::fabs(value((*t[q])[x]));
          for (std::size_t w = 0; w < stretches.size(); ++w) {
            if (sample >= stretches[w].second) continue;
            Sums& s = sums[q * stretches.size() + w];
            s.engine += da * da;
            s.candidate += db * db;
            s.engine_most = std::max(s.engine_most, da);
            // A NaN is an error without limit, not one that a maximum passes over.
            s.candidate_most =
                std::isnan(db) ? std::numeric_limits<double>::infinity() : std::max(s.candidate_most, db);
            s.peak = std::max(s.peak, size);
            s.count += 1.0;
          }
        }
      }
    }
    // 3. The run's errors, each over the largest value of its quantity in that stretch.
    for (std::size_t q = 0; q < 3; ++q)
      for (std::size_t w = 0; w < stretches.size(); ++w) {
        const Sums& s = sums[q * stretches.size() + w];
        if (!(s.peak > 0.0)) continue;  // no felt touched a string
        const std::string over = "over " + stretches[w].first;
        tally.add(kNames[q], over + ", rms", std::sqrt(s.engine / s.count) / s.peak,
                  std::sqrt(s.candidate / s.count) / s.peak);
        tally.add(kNames[q], over + ", largest", s.engine_most / s.peak, s.candidate_most / s.peak);
      }
    const auto is = truth.state();
    const auto was = truth.state_of(engine.cluster());
    const auto now = candidate.end(truth);
    if (now.x.size() != is.x.size()) {
      failed.reasons.emplace_back("the candidate's state has another size than the engine's");
      return failed;
    }
    Sums s;
    for (std::size_t x = 0; x < is.x.size(); ++x) {
      if (std::isnan(was.x[x].hi)) continue;  // a hammer that the engine has caught
      const double da = is.scale[x] * std::fabs(value(was.x[x] - is.x[x]));
      const double db = is.scale[x] * std::fabs(value(now.x[x] - is.x[x]));
      s.engine += da * da;
      s.candidate += db * db;
      s.engine_most = std::max(s.engine_most, da);
      s.candidate_most =
          std::isnan(db) ? std::numeric_limits<double>::infinity() : std::max(s.candidate_most, db);
      s.peak = std::max(s.peak, is.scale[x] * std::fabs(value(is.x[x])));
      s.count += 1.0;
    }
    if (s.peak > 0.0) {
      tally.add("the final state", "rms", std::sqrt(s.engine / s.count) / s.peak,
                std::sqrt(s.candidate / s.count) / s.peak);
      tally.add("the final state", "largest", s.engine_most / s.peak, s.candidate_most / s.peak);
    }
    tally.close_run(engine.misses() - engine_misses, candidate.misses() - candidate_misses);
  }
  Verdict v = tally.verdict();
  char head[200];
  std::snprintf(head, sizeof head, "%s, %.0f Hz, runs of %s: the candidate's error over the engine's\n",
                scene.name.c_str(), fs, whole);
  v.table = head + v.table;
  return v;
}
/// The same on a piano of `spec`.
[[nodiscard]] inline Verdict run_gate(const Scene& scene, const bdsm::PianoSpec& spec, Candidate& candidate,
                                      const Rule& rule = {}) {
  Player engine(sample_by_sample(spec));
  return run_gate(scene, engine, candidate, rule);
}

}  // namespace bdsmtest::exact
