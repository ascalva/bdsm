#pragma once
// -- Tests / Piano jobs fixture: a piano through jobs, held against itself on one thread -------------------
// OBJECT:    what test_piano_jobs.cpp and test_piano_live.cpp share: two performances; a piano with all that
//            it writes (TwinOn); two of them in lockstep, one of them bound to an executor (lockstep,
//            play_on); and a few samples in every order in which threads can share them (every_order).
// INVARIANT: the two pianos are built from one spec and play the same events in calls of the same lengths;
//            they are compared on bit patterns after every call, in what they wrote and in what they are.
// ENFORCED:  by construction; what a comparison must have met to mean something is checked in play_on().
// SEE:       test_piano_jobs.cpp (its overview says how the path is checked, and why like this);
//            t21/records.hpp (the records compared); turns.hpp (threads that take turns); rt_probe.hpp (how a
//            thread's allocations are counted).
//
// How a piano is built is a type (Stage): on the simplified board from the spec alone (OnStandin), or on a
// live one (test_piano_live.cpp).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "rt_probe.hpp"
#include "t21/records.hpp"
#include "t21/run_check.hpp"
#include "turns.hpp"

namespace bdsmtest::piano_jobs {

// ===========================================================================================================
// What is played
// ===========================================================================================================

/// A MIDI message at an absolute sample.
struct At {
  std::int64_t time = 0;       ///< the sample it acts at
  std::uint8_t bytes[3] = {};  ///< the message
};
inline At on(std::int64_t t, int note, int velocity) {
  return {t, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
inline At off(std::int64_t t, int note) { return {t, {0x80, static_cast<std::uint8_t>(note), 64}}; }
inline At cc(std::int64_t t, int controller, int value) {
  return {t, {0xB0, static_cast<std::uint8_t>(controller), static_cast<std::uint8_t>(value)}};
}
/// The controllers it uses.
inline constexpr int kSustain = 64, kSostenuto = 66, kUnaCorda = 67, kAllSoundOff = 120;

/// The longest call to a piano whose strings may go in blocks [samples]: several whole control ticks.
inline constexpr int kLongInBlocks = 300;

/// The twelve keys of most cases. At 48 kHz those from 55 up run in sub-steps, those from 90 up have no
/// damper; 21 has one string, 36 two, the rest three.
inline constexpr std::initializer_list<int> kTwelve = {21, 36, 48, 55, 60, 64, 67, 72, 84, 91, 100, 108};
/// How long performance() is [samples].
inline constexpr int kPerformance = 3600;

/// The performance on those keys (the overview).
inline std::vector<At> performance() {
  std::vector<At> p;
  const auto play = [&p](std::initializer_list<At> events) { p.insert(p.end(), events); };
  // A loud chord.
  play({on(0, 36, 120), on(0, 60, 115), on(3, 64, 127), on(10, 84, 120), on(10, 100, 127)});
  // The pedal goes down: every damper lifts, tick by tick. Two keys are let go under it, still sounding.
  play({cc(300, kSustain, 127), off(420, 60), off(420, 64)});
  // The other pedal shifts the hammers, which miss their leftmost strings.
  play({cc(700, kUnaCorda, 127), on(760, 60, 70), on(761, 72, 90), on(800, 64, 1), cc(900, kUnaCorda, 0)});
  // One key again and again, its hammer thrown before it is caught.
  play({on(1000, 60, 127), on(1100, 60, 127), on(1190, 60, 127)});
  // The pedal comes up, and the dampers fall on what rings.
  play({cc(1300, kSustain, 0), off(1400, 84), on(1500, 91, 100), on(1500, 21, 110), on(1530, 55, 90)});
  // Everything still at once, and a start from rest.
  play({cc(2200, kAllSoundOff, 0), on(2300, 48, 100), on(2300, 67, 100), on(2301, 36, 30)});
  // The middle pedal holds one damper up.
  play({cc(2500, kSostenuto, 127), off(2600, 48), cc(2900, kSostenuto, 0)});
  play({on(3000, 108, 127), on(3010, 72, 127), off(3300, 72)});
  return p;
}

/// How long performance_with_rests() is [samples].
inline constexpr int kWithRests = 9000;

/// A quieter one, for a piano whose strings go in blocks: some 15 ms after a blow every hammer is back, and
/// until the next one nothing is left but the strings' visits and the bridge. Notes ring under the pedal and
/// without it, the dampers fall on them, everything is stilled at once and struck again from rest.
inline std::vector<At> performance_with_rests() {
  return {cc(0, kSustain, 127),  on(0, 36, 90),
          on(3, 60, 80),         on(10, 84, 100),
          on(2000, 64, 90),      off(2050, 36),
          off(2050, 60),         on(3200, 100, 110),
          cc(4300, kSustain, 0), off(4310, 84),
          on(5200, 72, 60),      on(5210, 48, 100),
          off(5900, 72),         cc(6900, kAllSoundOff, 0),
          on(7300, 21, 90),      on(7301, 55, 70),
          off(8500, 55)};
}

/// The default piano with these notes only (all 88 for none), sample by sample, its job path for up to
/// `threads` threads and its board split as `ranges` says.
inline std::unique_ptr<bdsm::PianoSpec> piano_of(std::initializer_list<int> notes, int threads,
                                                 bdsm::BoardRanges ranges = {}) {
  auto spec = std::make_unique<bdsm::PianoSpec>(bdsm::default_piano_spec(48000.0));
  if (notes.size() > 0)
    for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k)
      spec->keys[k].present =
          std::find(notes.begin(), notes.end(), bdsm::PianoSpec::kLowestNote + k) != notes.end();
  spec->max_participants = threads;
  spec->board_ranges = ranges;
  spec->blocks = false;
  return spec;
}

/// The same with its strings in blocks.
inline std::unique_ptr<bdsm::PianoSpec> blocks_of(std::initializer_list<int> notes, int threads) {
  auto spec = piano_of(notes, threads);
  spec->blocks = true;
  return spec;
}

// ===========================================================================================================
// A piano and everything it writes
// ===========================================================================================================

/// The recordings of a PianoTelemetry, as rows of one buffer.
enum Recording : std::size_t {
  kEnergy,
  kBalance,
  kBoard0,
  kBoard1,
  kFdn0,
  kFdn1,
  kCase0,
  kCase1,
  kForce,
  kCompression,
  kHammer,
  kKeyEnergy,
  kPickup,
  kRecordings  ///< how many
};
inline constexpr const char* kRecordingNames[kRecordings] = {
    "energy", "balance_error", "board 0",     "board 1",         "fdn 0",      "fdn 1", "case 0",
    "case 1", "force",         "compression", "hammer_velocity", "key_energy", "pickup"};
/// What a buffer holds where nothing was written: no sample of a performance.
inline constexpr double kUntouched = -777.0;

/// What one call is asked to write.
struct Asked {
  bool out[2] = {true, true};    ///< the channels
  std::uint32_t recordings = 0;  ///< a bit per Recording; 0: no telemetry at all
  int note = -1;                 ///< the key they watch
  [[nodiscard]] bool has(std::size_t r) const { return (recordings >> r & 1U) != 0U; }
};
/// The n-th call's: everything; nothing; what an audit reads; all but the energy; the outputs' parts. Every
/// fifth call has one channel, every seventh none.
inline Asked asked_of(int n) {
  constexpr std::uint32_t kAll = (1U << kRecordings) - 1U;
  constexpr std::uint32_t kSets[] = {kAll, 0U, (1U << kEnergy) | (1U << kBalance), kAll & ~(1U << kEnergy),
                                     (1U << kBoard1) | (1U << kFdn0) | (1U << kCase0) | (1U << kPickup)};
  constexpr int kNotes[] = {60, 84, 21, 5, 64, 100};  // 5: a key no piano has
  Asked a;
  a.recordings = kSets[n % 5];
  a.note = kNotes[n % 6];
  if (n % 5 == 4) a.out[0] = false;
  if (n % 7 == 6) a.out[0] = a.out[1] = false;
  return a;
}

/// The n-th call's of a piano whose strings go in blocks: a call in which somebody watches a key or an energy
/// is no job, so most ask for the outputs alone, or for the outputs' parts beside them, as a plug-in does.
inline Asked asked_in_blocks(int n) {
  if (n % 7 == 6) return asked_of(n);
  Asked a;
  if (n % 2 == 1) {
    for (const Recording r : {kBoard0, kBoard1, kFdn0, kFdn1, kCase0, kCase1}) a.recordings |= 1U << r;
    a.out[0] = a.out[1] = n % 4 == 3;
  }
  return a;
}

/// How a test's pianos are built: from the spec alone, on the simplified board that it describes.
template <class Sample>
struct OnStandin {
  using T = Sample;
  using Piano = bdsm::Piano<T>;
  static std::size_t required_bytes(const bdsm::PianoSpec& spec) { return Piano::required_bytes(spec); }
  static bdsm::Status init(Piano& piano, bdsm::Arena& arena, const bdsm::PianoSpec& spec) {
    return piano.init(arena, spec);
  }
};

/// A built piano, the arena it stands in, and the buffers of a whole run, sample `at` of them the run's.
template <class Stage>
struct TwinOn {
  using T = typename Stage::T;
  using Piano = typename Stage::Piano;
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<Piano> piano = std::make_unique<Piano>();
  std::size_t length;           ///< the run's samples
  std::vector<float> out[2];    ///< the channels
  std::vector<double> records;  ///< kRecordings rows of `length`
  bdsm::PianoTelemetry tel[2];  ///< a call's, one after the other, so that no two calls in a row share one
  int calls = 0;
  /// Where a live piano's second group runs: its blocks begin and end with the calls. Null: it has none.
  bdsm::rt::Executor* beside = nullptr;

  TwinOn(const bdsm::PianoSpec& spec, int samples) : length(static_cast<std::size_t>(samples)) {
    build(spec);
    for (std::vector<float>& ch : out) ch.assign(length, static_cast<float>(kUntouched));
    records.assign(kRecordings * length, kUntouched);
  }
  void build(const bdsm::PianoSpec& spec) {
    const std::size_t bytes = Stage::required_bytes(spec);
    REQUIRE(bytes > 0);
    auto room = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(Stage::init(*piano, *room, spec) == bdsm::Status::ok);
    arena = std::move(room);  // the last one's bytes go once nothing stands in them
  }
  Piano* operator->() { return piano.get(); }

  /// T21's view of the piano's parts: its cluster with everything in it, the bridge, the network, the
  /// dampers.
  [[nodiscard]] bdsm::t21::Parts<T> parts() const {
    const Piano& p = *piano;
    bdsm::t21::Parts<T> s;
    s.clusters = {&p.cluster()};
    s.bridges = {&p.bridge()};
    s.tails = {&p.tail()};
    s.dampers = {{&p.dampers(), p.strings()}};
    return s;
  }

  /// One process() call of n samples with the messages of `script` that fall in them, writing what `asked`
  /// says from sample `at` of the buffers.
  template <bool Audit>
  void call(const std::vector<At>& script, std::size_t at, int n, const Asked& asked) {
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
    const auto row = [&](std::size_t r) { return asked.has(r) ? records.data() + r * length + at : nullptr; };
    bdsm::PianoTelemetry& t = tel[calls++ % 2];
    t = bdsm::PianoTelemetry{};
    t.energy = row(kEnergy);
    t.balance_error = row(kBalance);
    for (std::size_t j = 0; j < 2; ++j) {
      t.board[j] = row(kBoard0 + j);
      t.fdn[j] = row(kFdn0 + j);
      t.case_noise[j] = row(kCase0 + j);
    }
    t.note = asked.note;
    t.force = row(kForce);
    t.compression = row(kCompression);
    t.hammer_velocity = row(kHammer);
    t.key_energy = row(kKeyEnergy);
    t.pickup = row(kPickup);
    bdsmtest::rt::g_watch = true;  // this thread's allocations count from here (lockstep reads them)
    piano->template process<Audit>(
        events.data(), static_cast<int>(events.size()), asked.out[0] ? out[0].data() + at : nullptr,
        asked.out[1] ? out[1].data() + at : nullptr, n, asked.recordings != 0 ? &t : nullptr);
    bdsmtest::rt::g_watch = false;
  }
};

/// The first sample of the run where the two wrote different bits, by name; empty when there is none.
template <class Stage>
std::string first_difference(const TwinOn<Stage>& a, const TwinOn<Stage>& b) {
  char text[160];
  for (int j = 0; j < 2; ++j) {
    if (std::memcmp(a.out[j].data(), b.out[j].data(), a.length * sizeof(float)) == 0) continue;
    for (std::size_t s = 0; s < a.length; ++s)
      if (std::bit_cast<std::uint32_t>(a.out[j][s]) != std::bit_cast<std::uint32_t>(b.out[j][s])) {
        std::snprintf(text, sizeof text, "channel %d, sample %zu: %.9g and %.9g", j, s,
                      static_cast<double>(a.out[j][s]), static_cast<double>(b.out[j][s]));
        return text;
      }
  }
  if (std::memcmp(a.records.data(), b.records.data(), a.records.size() * sizeof(double)) == 0) return {};
  for (std::size_t i = 0; i < a.records.size(); ++i)
    if (std::bit_cast<std::uint64_t>(a.records[i]) != std::bit_cast<std::uint64_t>(b.records[i])) {
      std::snprintf(text, sizeof text, "%s, sample %zu: %.17g and %.17g", kRecordingNames[i / a.length],
                    i % a.length, a.records[i], b.records[i]);
      return text;
    }
  return {};
}

/// The first of the two pianos' states that differ, by T21's name; empty when none does. `audited`: the last
/// call was.
template <class T>
std::string first_state(const bdsm::t21::Recorder<T>& a, const bdsm::t21::Recorder<T>& b, std::int64_t sample,
                        bool audited) {
  std::vector<std::uint64_t> sa(a.slot_words(), 0);
  std::vector<std::uint64_t> sb(b.slot_words(), 0);
  a.fill_begin(sa, sample, audited);
  a.fill_end(sa, sample, audited);
  b.fill_begin(sb, sample, audited);
  b.fill_end(sb, sample, audited);
  bdsm::t21::Comparison c;
  bdsm::t21::compare_slot(a, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return bdsm::t21::describe(c.first);
  return {};
}

/// What the piano keeps beside its cluster: the books, the case's energy, which hammers fly, whether it
/// sleeps.
template <class Piano>
std::vector<std::uint64_t> own_state(const Piano& p) {
  const bdsm::PianoBooks& b = p.books();
  std::vector<std::uint64_t> s;
  for (const double x : {b.thrown, b.caught, b.cleared, b.slept, b.dissipated, b.high_band, b.dampers,
                         b.contacts, b.external, b.parametric, b.fdn_input, b.fdn_dissipated,
                         b.max_step_error, p.case_noise().ready() ? p.case_noise().energy() : 0.0})
    s.push_back(std::bit_cast<std::uint64_t>(x));
  for (int k = 0; k < bdsm::PianoSpec::kKeys; ++k) s.push_back(p.in_flight(k) ? 1U : 0U);
  s.push_back(static_cast<std::uint64_t>(p.sample_time()));
  s.push_back(p.solver_failures());
  s.push_back(p.asleep() ? 1U : 0U);
  return s;
}

// ===========================================================================================================
// The lockstep
// ===========================================================================================================

/// What a lockstep met.
struct Covered {
  int calls = 0;
  int audited = 0;
  int crossed = 0;  ///< calls that crossed a control tick: two jobs or more
  int throws = 0;   ///< calls in which a hammer was thrown
  int catches = 0;  ///< calls in which one was caught
  int blocks = 0;   ///< calls after which the strings stood in blocks (piano.hpp, "In blocks")
  int left = 0;     ///< and of these, those after which both pianos were made to leave them
};

/// The overview's comparison: `a` serial, `b` bound to `ex`, over `samples` samples from where they stand, in
/// calls of 1 to `longest`, b's under a cap drawn from 1 to `max_cap`, each inside a block of the executor.
/// Between two calls, now and then, what a host does to a piano off its audio path's events: a silent key
/// down and up again. Pianos whose strings go in blocks are made to leave them after some calls, at the same
/// ones, so that the states compared are the present ones (after the others they are those of the time at
/// which the blocks began: the same too). `tick` feeds a watchdog.
template <class Stage, class Tick>
Covered lockstep(TwinOn<Stage>& a, TwinOn<Stage>& b, bdsm::rt::Executor& ex, int max_cap,
                 const std::vector<At>& script, std::size_t from, int samples, int longest,
                 std::uint64_t seed, Tick&& tick) {
  const bdsm::t21::Recorder<typename Stage::T> ra(a.parts()), rb(b.parts());
  REQUIRE(ra.same_layouts(rb));
  REQUIRE(b->executor_bound());
  REQUIRE_FALSE(a->executor_bound());
  std::mt19937_64 rng(seed);
  Covered cov;
  static std::uint64_t block = 0;
  const long allocated = bdsmtest::rt::g_allocs.load();
  std::size_t k = from;
  const std::size_t end = from + static_cast<std::size_t>(samples);
  while (k < end) {
    tick();
    int n = static_cast<int>(std::min<std::size_t>(1 + rng() % static_cast<std::uint64_t>(longest), end - k));
    // Blocks are whole ticks: every second call ends at one, where the strings then stand in blocks.
    if (a->blocks_ready() && (rng() & 1U) != 0)
      n = static_cast<int>(std::min<std::size_t>((k + static_cast<std::size_t>(n) + 31) / 32 * 32, end) - k);
    const bool audit = a->blocks_ready() ? rng() % 6 == 0 : (rng() & 1U) != 0;
    const int cap = 1 + static_cast<int>(rng() % static_cast<std::uint64_t>(max_cap));
    const Asked asked = a->blocks_ready() ? asked_in_blocks(cov.calls) : asked_of(cov.calls);
    if (cov.calls % 16 == 5) REQUIRE(a->hold_silently(55, true) == b->hold_silently(55, true));
    if (cov.calls % 16 == 13) REQUIRE(a->hold_silently(55, false) == b->hold_silently(55, false));
    REQUIRE(b->set_job_participants(cap) == bdsm::Status::ok);
    const double thrown = a->books().thrown, caught = a->books().caught;
    cov.crossed += n > bdsm::samples_to_tick(b->sample_time()) ? 1 : 0;
    REQUIRE(ex.begin_block(++block, cap) == bdsm::Status::ok);
    if (b.beside != nullptr)
      REQUIRE(b.beside->begin_block(block, b.beside->max_participants()) == bdsm::Status::ok);
    if (audit) {
      a.template call<true>(script, k, n, asked);
      b.template call<true>(script, k, n, asked);
    } else {
      a.template call<false>(script, k, n, asked);
      b.template call<false>(script, k, n, asked);
    }
    ex.end_block();
    if (b.beside != nullptr) b.beside->end_block();
    INFO("call " << cov.calls << " at " << k << ", " << n << " samples, audited " << audit << ", cap "
                 << cap);
    REQUIRE(b->last_job_status() == bdsm::Status::ok);
    REQUIRE(b->cluster().last_job_fault() ==
            bdsm::Status::ok);  // no phase refused: it would run on the caller
    const std::string wrote = first_difference(a, b);
    INFO(wrote);
    REQUIRE(wrote.empty());
    REQUIRE(a->in_blocks() == b->in_blocks());
    if (b->in_blocks()) {
      ++cov.blocks;
      if (cov.calls % 3 != 0) {
        ++cov.left;
        a->leave_blocks();
        b->leave_blocks();
      }
    }
    const std::string state = first_state(ra, rb, a->sample_time() - 1, audit);
    INFO(state);
    REQUIRE(state.empty());
    REQUIRE(own_state(*a.piano) == own_state(*b.piano));
    cov.throws += a->books().thrown != thrown ? 1 : 0;
    cov.catches += a->books().caught != caught ? 1 : 0;
    cov.audited += audit ? 1 : 0;
    ++cov.calls;
    k += static_cast<std::size_t>(n);
  }
  CHECK(bdsmtest::rt::g_allocs.load() == allocated);  // in process(), on this thread; a worker's: its probe's
  return cov;
}

/// The piano of `spec` as a plug-in or a render has it today: without a job path.
inline std::unique_ptr<bdsm::PianoSpec> serial_of(const bdsm::PianoSpec& spec) {
  auto s = std::make_unique<bdsm::PianoSpec>(spec);
  s->max_participants = 0;
  s->board_ranges = {};
  s->board_participants = 0;
  return s;
}

/// Which of the two is played.
enum class Music : std::uint8_t { dense, with_rests };

/// The lockstep of a performance on `spec` through `ex` waiting as Wait says, beside the same piano without a
/// job path: the whole performance, then reset() and its first 400 samples again. The quieter one comes in
/// longer calls. `spec` says how many threads the job path has room for. bind(twin) follows
/// the binding of the second piano.
template <class Stage, class Wait, class Tick, class Bind>
void play_on(const bdsm::PianoSpec& spec, bdsm::rt::Executor& ex, int max_cap, std::uint64_t seed,
             Tick&& tick, Music music, Bind&& bind) {
  constexpr int kAgain = 400;
  const bool rests = music == Music::with_rests;
  const int length = rests ? kWithRests : kPerformance;
  const int longest = rests ? kLongInBlocks : 97;
  TwinOn<Stage> a(*serial_of(spec), length + kAgain);
  TwinOn<Stage> b(spec, length + kAgain);
  REQUIRE(b->template bind_executor<Wait>(ex) == bdsm::Status::ok);
  bind(b);
  const bdsm::ClusterPlan& plan = b->cluster().job_plan();
  REQUIRE(plan.mode_ranges() == (spec.board_ranges.whole() ? 0 : spec.board_ranges.modes));
  REQUIRE(plan.port_ranges() == (spec.board_ranges.whole() ? 0 : spec.board_ranges.ports));
  const std::vector<At> script = rests ? performance_with_rests() : performance();
  const Covered cov = lockstep(a, b, ex, max_cap, script, 0, length, longest, seed, tick);
  // What must have happened for the agreement to mean something.
  CHECK(cov.calls > (rests ? 40 : 50));
  CHECK(cov.audited > (spec.blocks ? 3 : 15));
  CHECK(cov.crossed > (spec.blocks ? 20 : 30));
  CHECK(cov.throws > (rests ? 4 : 5));
  CHECK(cov.catches > (rests ? 4 : 5));
  if (spec.blocks) {
    CHECK(cov.blocks > cov.calls / 2);
    CHECK(cov.left > 1);
    CHECK(cov.left < cov.blocks);
  }
  CHECK(a->books().cleared > 0.0);
  CHECK(a->energy() > 0.0);
  CHECK(std::isfinite(a->energy()));
  // In float one contact solve of the performance misses its tolerance (2026-12-23), in both pianos alike.
  if (sizeof(typename Stage::T) == sizeof(double)) CHECK(a->solver_failures() == 0);
  a->reset();
  b->reset();
  (void)lockstep(a, b, ex, max_cap, script, static_cast<std::size_t>(length), kAgain, longest, seed + 1,
                 tick);
}

// ===========================================================================================================
// In chosen orders
// ===========================================================================================================

using bdsmtest::turns::EveryOrder;
using bdsmtest::turns::SeededOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

/// A piano's states after a plain sample, in the words of T21's record, but for two counts: of a bank's
/// changes and of the dampers' since the piano was built. One that has been reset more often has higher ones,
/// and plays the same.
inline std::vector<std::uint64_t> states_of(const bdsm::t21::Recorder<double>& r, std::int64_t sample) {
  std::vector<std::uint64_t> words(r.slot_words(), 0);
  r.fill_begin(words, sample, false);
  r.fill_end(words, sample, false);
  const std::size_t end = bdsm::t21::kSlotHeader + r.begin_layout().words;
  for (const bdsm::t21::Quantity& q : r.end_layout(false).quantities)
    if (q.name.ends_with(".edits") || q.name.ends_with(".commits"))
      std::fill_n(words.begin() + static_cast<std::ptrdiff_t>(end + q.offset), q.count, 0U);
  return words;
}

/// `samples` samples of a piano in blocks as one job, in every order that takes the turn away from somebody
/// who could have kept it at most `most_taken` times: each must leave the serial piano's outputs and states.
/// The piano plays `script` from rest up to sample `before`, where they begin, on one thread (somebody
/// watches a key: no job). Then they come, and behind them a few more on one thread, in which anything that
/// the job left undone would show. The next order begins with reset(). The orders gone through.
template <class Stage>
std::uint64_t every_order(const char* what, const bdsm::PianoSpec& spec, const std::vector<At>& script,
                          int before, int samples, int participants, int most_taken) {
  const Asked asked;  // the outputs alone
  Asked watching;     // and a key's force
  watching.recordings = 1U << kForce, watching.note = 60;
  constexpr int kAfter = 5;
  const auto from = static_cast<std::size_t>(before), behind = from + static_cast<std::size_t>(samples);
  // 1. What must come out.
  TwinOn<Stage> a(*serial_of(spec), before + samples + kAfter);
  a.template call<false>(script, 0, before, watching);
  a.template call<false>(script, from, samples, asked);
  a.template call<false>(script, behind, kAfter, watching);
  a->leave_blocks();
  // 2. Every order.
  EveryOrder order(most_taken);
  TurnPool pool(participants, order);
  TwinOn<Stage> b(spec, before + samples + kAfter);
  REQUIRE(b->template bind_executor<TurnWait>(pool) == bdsm::Status::ok);
  const bdsm::t21::Recorder<double> ra(a.parts()), rb(b.parts());
  REQUIRE(ra.same_layouts(rb));
  const std::int64_t last = a->sample_time() - 1;
  const std::vector<std::uint64_t> want = states_of(ra, last);
  std::uint64_t wrong = 0;
  do {
    b->reset();
    b.template call<false>(script, 0, before, watching);
    for (std::vector<float>& ch : b.out)
      std::fill(ch.begin() + before, ch.end(), static_cast<float>(kUntouched));
    REQUIRE(b->in_blocks());
    const std::uint64_t jobs = pool.generation();
    REQUIRE(pool.begin_block(1, participants) == bdsm::Status::ok);
    b.template call<false>(script, from, samples, asked);
    pool.end_block();
    REQUIRE(pool.generation() == jobs + 1);  // one job, and it was not refused
    REQUIRE(b->last_job_status() == bdsm::Status::ok);
    pool.quiesce();  // whoever still stands in it leaves, touching nothing
    b.template call<false>(script, behind, kAfter, watching);
    b->leave_blocks();
    const bool same = first_difference(a, b).empty() && states_of(rb, last) == want &&
                      own_state(*a.piano) == own_state(*b.piano);
    wrong += same ? 0 : 1;
  } while (order.next());
  std::uint64_t by_workers = 0;
  for (int p = 1; p < participants; ++p) by_workers += pool.units(p);
  std::printf("[piano-turns] %s, %d samples, P = %d, at most %d taken: %llu orders, %llu units on workers\n",
              what, samples, participants, most_taken, static_cast<unsigned long long>(order.orders()),
              static_cast<unsigned long long>(by_workers));
  INFO(what << ", " << participants << " participants, at most " << most_taken << " taken");
  CHECK(wrong == 0);
  CHECK_FALSE(order.broken());
  CHECK(pool.straggler_units() == 0);
  CHECK(by_workers > 0);
  return order.orders();
}

/// Two hammers on their strings when a block ends: three samples then have every phase that a job in blocks
/// can have. A bass key that goes at the host's rate and a high one with small steps; a third key rests.
inline const std::vector<At>& two_blows() {
  static const std::vector<At> script = {on(3, 48, 110), on(5, 84, 100)};
  return script;
}

/// A hammer that is caught while another one is on its strings: two blows, laid so that the first hammer's
/// catch comes after the last sample but one of a block; and the sample after which it comes. The first is a
/// key at the host's rate, whose hammer is heard to land.
template <class Stage>
std::pair<std::vector<At>, int> caught_before_an_edge(const bdsm::PianoSpec& spec) {
  TwinOn<Stage> p(*serial_of(spec), 1);
  const int first = p->key_of(48), second = p->key_of(84);
  // The sample after which the first hammer is caught, and whether the other one flies then.
  const auto play_to_the_catch = [&](const std::vector<At>& script) -> std::pair<int, bool> {
    p->reset();
    for (int s = 0; s < 4000; ++s) {
      const bool flew = p->in_flight(first);
      p.template call<true>(script, 0, 1, Asked{});
      if (flew && !p->in_flight(first)) return {s, p->in_flight(second)};
    }
    return {0, false};
  };
  const int flight = play_to_the_catch({on(0, 48, 110)}).first;
  for (int d = 0; d < bdsm::kControlPeriod; ++d) {
    const std::vector<At> script = {on(d, 48, 110), on(d + flight - 20, 84, 110)};
    const auto [at, other] = play_to_the_catch(script);
    if (at % bdsm::kControlPeriod == 14 && other) return {script, at};
  }
  return {{}, 0};
}

}  // namespace bdsmtest::piano_jobs
