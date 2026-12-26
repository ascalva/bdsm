// -- Tests / Piano through jobs: the whole instrument on several threads against itself on one --------------
// OBJECT:    piano.hpp's job paths (its overview's "Through jobs" and "In blocks"; the latter's is
//            junctions/cluster_blocks_job.hpp): what bind_executor() binds, and what process() gives with an
//            executor bound.
// INVARIANT: a performance through jobs has the serial performance's bits (Level 0, signed zeros included):
//            both channels, every recording, every state of the piano and its energy books, after every call,
//            whatever the threads do and however many there are; no process() call allocates on any of its
//            threads, or frees on a worker's; the binding refuses what it cannot take, and no call of it
//            leaves a piano that sounds different.
// ENFORCED:  test: this file, in the default test run; the cases with threads carry the label tsan and run
//            alone, under a watchdog, and CI runs them under ThreadSanitizer too.
// SEE:       test_assembly_process.cpp (the same check of the one-key assemblies); test_piano.cpp and
//            test_cluster_blocks.cpp (whether the serial piano is right, sample by sample and in blocks);
//            t21/records.hpp (the records compared); turns.hpp (threads that take turns in a chosen order);
//            rt_probe.hpp (how a thread's allocations are counted).
//
// How the path is checked. Two pianos built from one spec play the same events in calls of the same random
// lengths. One steps serially; the other is bound to an executor. After every call the two must agree on bit
// patterns: in what they wrote, and in what they are (T21's records: every bank's and string's modes, the
// cluster's vectors, the contacts, the network, the bridge's carries, the dampers). A thread that read a
// value before it was written, or a balance booked out of order, shows as a different bit within the call
// that did it.
//
// What a job path can get wrong here is where it hands work over, so each call asks for something else: other
// recordings or none, one channel or none, audited or not, another cap on its threads. Each writes to the
// next stretch of one long buffer, as a host's blocks do, so a hook that still held the last call's pointers
// would write where this one does not.
//
// The performance is short (3,600 samples) and dense: a loud chord, both pedals, strikes on a hammer still in
// flight, keys let go under the pedal, all sound off, a silent key. Twelve keys carry most cases: single
// strings, pairs and triples, at the host rate and in sub-steps, damped and undamped. All 88 play in one.
//
// A piano whose strings go in blocks of 16 samples has a job of another kind, so it goes through all this
// too. It plays the dense performance, in which several hammers are nearly always on their strings, and a
// quieter one, in which the last hammer comes back and the strings ring on alone. And because its driver
// goes from one kind of phase to another several times a sample, a few of its samples are gone through in
// every order in which two threads can share them ("In chosen orders").

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_fixture.hpp"
#include "rt_probe.hpp"
#include "t21/records.hpp"
#include "t21/run_check.hpp"
#include "test_pool.hpp"
#include "turns.hpp"
#include "watchdog.hpp"

namespace {

// ===========================================================================================================
// What is played
// ===========================================================================================================

/// A MIDI message at an absolute sample.
struct At {
  std::int64_t time = 0;       ///< the sample it acts at
  std::uint8_t bytes[3] = {};  ///< the message
};
At on(std::int64_t t, int note, int velocity) {
  return {t, {0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity)}};
}
At off(std::int64_t t, int note) { return {t, {0x80, static_cast<std::uint8_t>(note), 64}}; }
At cc(std::int64_t t, int controller, int value) {
  return {t, {0xB0, static_cast<std::uint8_t>(controller), static_cast<std::uint8_t>(value)}};
}
/// The controllers it uses.
constexpr int kSustain = 64, kSostenuto = 66, kUnaCorda = 67, kAllSoundOff = 120;

/// The longest call to a piano whose strings may go in blocks [samples]: several whole control ticks.
constexpr int kLongInBlocks = 300;

/// The twelve keys of most cases. At 48 kHz those from 55 up run in sub-steps, those from 90 up have no
/// damper; 21 has one string, 36 two, the rest three.
constexpr std::initializer_list<int> kTwelve = {21, 36, 48, 55, 60, 64, 67, 72, 84, 91, 100, 108};
/// How long performance() is [samples].
constexpr int kPerformance = 3600;

/// The performance on those keys (the overview).
std::vector<At> performance() {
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
constexpr int kWithRests = 9000;

/// A quieter one, for a piano whose strings go in blocks: some 15 ms after a blow every hammer is back, and
/// until the next one nothing is left but the strings' visits and the bridge. Notes ring under the pedal and
/// without it, the dampers fall on them, everything is stilled at once and struck again from rest.
std::vector<At> performance_with_rests() {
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
std::unique_ptr<bdsm::PianoSpec> piano_of(std::initializer_list<int> notes, int threads,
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
std::unique_ptr<bdsm::PianoSpec> blocks_of(std::initializer_list<int> notes, int threads) {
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
constexpr const char* kRecordingNames[kRecordings] = {
    "energy", "balance_error", "board 0",     "board 1",         "fdn 0",      "fdn 1", "case 0",
    "case 1", "force",         "compression", "hammer_velocity", "key_energy", "pickup"};
/// What a buffer holds where nothing was written: no sample of a performance.
constexpr double kUntouched = -777.0;

/// What one call is asked to write.
struct Asked {
  bool out[2] = {true, true};    ///< the channels
  std::uint32_t recordings = 0;  ///< a bit per Recording; 0: no telemetry at all
  int note = -1;                 ///< the key they watch
  [[nodiscard]] bool has(std::size_t r) const { return (recordings >> r & 1U) != 0U; }
};
/// The n-th call's: everything; nothing; what an audit reads; all but the energy; the outputs' parts. Every
/// fifth call has one channel, every seventh none.
Asked asked_of(int n) {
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
Asked asked_in_blocks(int n) {
  if (n % 7 == 6) return asked_of(n);
  Asked a;
  if (n % 2 == 1) {
    for (const Recording r : {kBoard0, kBoard1, kFdn0, kFdn1, kCase0, kCase1}) a.recordings |= 1U << r;
    a.out[0] = a.out[1] = n % 4 == 3;
  }
  return a;
}

/// A built piano, the arena it stands in, and the buffers of a whole run, sample `at` of them the run's.
template <class T>
struct Twin {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::Piano<T>> piano = std::make_unique<bdsm::Piano<T>>();
  std::size_t length;           ///< the run's samples
  std::vector<float> out[2];    ///< the channels
  std::vector<double> records;  ///< kRecordings rows of `length`
  bdsm::PianoTelemetry tel[2];  ///< a call's, one after the other, so that no two calls in a row share one
  int calls = 0;

  Twin(const bdsm::PianoSpec& spec, int samples) : length(static_cast<std::size_t>(samples)) {
    build(spec);
    for (std::vector<float>& ch : out) ch.assign(length, static_cast<float>(kUntouched));
    records.assign(kRecordings * length, kUntouched);
  }
  void build(const bdsm::PianoSpec& spec) {
    const std::size_t bytes = bdsm::Piano<T>::required_bytes(spec);
    REQUIRE(bytes > 0);
    auto room = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(piano->init(*room, spec) == bdsm::Status::ok);
    arena = std::move(room);  // the last one's bytes go once nothing stands in them
  }
  bdsm::Piano<T>* operator->() { return piano.get(); }

  /// T21's view of the piano's parts: its cluster with everything in it, the bridge, the network, the
  /// dampers.
  [[nodiscard]] bdsm::t21::Parts<T> parts() const {
    const bdsm::Piano<T>& p = *piano;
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
template <class T>
std::string first_difference(const Twin<T>& a, const Twin<T>& b) {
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
template <class T>
std::vector<std::uint64_t> own_state(const bdsm::Piano<T>& p) {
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
template <class T, class Tick>
Covered lockstep(Twin<T>& a, Twin<T>& b, bdsm::rt::Executor& ex, int max_cap, const std::vector<At>& script,
                 std::size_t from, int samples, int longest, std::uint64_t seed, Tick&& tick) {
  const bdsm::t21::Recorder<T> ra(a.parts()), rb(b.parts());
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
    if (audit) {
      a.template call<true>(script, k, n, asked);
      b.template call<true>(script, k, n, asked);
    } else {
      a.template call<false>(script, k, n, asked);
      b.template call<false>(script, k, n, asked);
    }
    ex.end_block();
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
std::unique_ptr<bdsm::PianoSpec> serial_of(const bdsm::PianoSpec& spec) {
  auto s = std::make_unique<bdsm::PianoSpec>(spec);
  s->max_participants = 0;
  s->board_ranges = {};
  return s;
}

/// Which of the two is played.
enum class Music : std::uint8_t { dense, with_rests };

/// The lockstep of a performance on `spec` through `ex` waiting as Wait says, beside the same piano without a
/// job path: the whole performance, then reset() and its first 400 samples again. The quieter one comes in
/// longer calls. `spec` says how many threads the job path has room for.
template <class T, class Wait, class Tick>
void play(const bdsm::PianoSpec& spec, bdsm::rt::Executor& ex, int max_cap, std::uint64_t seed, Tick&& tick,
          Music music = Music::dense) {
  constexpr int kAgain = 400;
  const bool rests = music == Music::with_rests;
  const int length = rests ? kWithRests : kPerformance;
  const int longest = rests ? kLongInBlocks : 97;
  Twin<T> a(*serial_of(spec), length + kAgain);
  Twin<T> b(spec, length + kAgain);
  REQUIRE(b->template bind_executor<Wait>(ex) == bdsm::Status::ok);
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
  if (sizeof(T) == sizeof(double)) CHECK(a->solver_failures() == 0);
  a->reset();
  b->reset();
  (void)lockstep(a, b, ex, max_cap, script, static_cast<std::size_t>(length), kAgain, longest, seed + 1,
                 tick);
}

}  // namespace

// ===========================================================================================================
// The bits
// ===========================================================================================================

// Claim: a performance through jobs has the serial piano's bits with one thread doing all the work, whatever
// path it takes: the serial executor under SerialSync (no atomics at all) and under SpinWait, and an executor
// of eight whose other seven never come (the caller claims every unit itself, the output unit last). With the
// board whole and split into ranges of its modes and ports; with a piano that has no network, no case, no
// pickups and one mic, where the output unit has less to do; and with one built for the most threads there
// can be. Method: play(), float and double. Exact.
TEMPLATE_TEST_CASE("a performance through jobs has the serial piano's bits, one thread", "[piano][job]",
                   float, double) {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  const auto none = [] {};
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(8);
  play<TestType, SerialSync>(*piano_of(kTwelve, 1), serial, 1, 11, none);
  play<TestType, SpinWait>(*piano_of(kTwelve, 8, {4, 5}), serial, 1, 12, none);
  play<TestType, SpinWait>(*piano_of(kTwelve, 8), lone, 8, 13, none);
  play<TestType, SpinWait>(*piano_of(kTwelve, 8, {7, 3}), lone, 8, 14, none);
  auto bare = piano_of(kTwelve, 8);
  bare->fdn = false;
  bare->case_noise = false;
  bare->pickups = false;
  bare->board.mic_count = 1;
  play<TestType, SpinWait>(*bare, lone, 8, 15, none);
  constexpr int kMost = bdsm::rt::JobPlan::kMaxParticipants;
  bdsmtest::job::LoneExecutor most(kMost);
  play<TestType, SpinWait>(*piano_of(kTwelve, kMost), most, kMost, 16, none);
}

// Claim: the same with threads, at every number of them from 2 to 8 (4 under ThreadSanitizer; never more than
// the machine has cores), with every disturbance the test pool can make: workers late, absent, delayed inside
// units and between them, claiming in another order. No race (ThreadSanitizer), no hang (the watchdog). At
// odd counts the caller flushes subnormals to zero, which the workers take from it; at even ones the board is
// split. The workers took units, and one of them the output unit; none allocated or freed inside a block.
// When the piano goes, the pool's workers have left the last job. Method: play(), float and double, the
// workers under a probe. Exact.
TEMPLATE_TEST_CASE("a performance through jobs has the serial piano's bits, several threads",
                   "[piano][job][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = std::min(8, bdsmtest::pool::max_spin_p());
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  std::uint64_t trailed = 0;  // output units a worker took
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    bdsmtest::rt::Probe probe({.seccomp = false});  // the workers' allocations; joined before it ends
    {
      typename Pool::Options o;
      o.workers = P - 1;
      o.controls = bdsmtest::pool::all_controls(900U + static_cast<std::uint64_t>(P));
      o.probe = &probe;
      Pool pool(o);  // before the pianos, which quiesce it as they go
      bdsmtest::Watchdog wd("the piano through jobs", [&pool](std::FILE* f) { pool.dump(f); });
      std::optional<bdsm::DenormalGuard> flush;
      if (P % 2 == 1) flush.emplace();
      play<TestType, typename Pool::Wait>(
          *piano_of(kTwelve, 8, P % 2 == 0 ? bdsm::BoardRanges{4, 4} : bdsm::BoardRanges{}), pool, P,
          20U + static_cast<std::uint64_t>(P), [&wd] { wd.tick(); });
      CHECK(pool.quiesced());  // the bound piano is gone
      std::uint64_t units = 0;
      for (int w = 1; w < P; ++w) {
        const bdsmtest::pool::Counts& c = pool.counts(w);
        std::uint64_t in_phases = 0;
        for (const auto& n : c.phase_units) in_phases += n.load(std::memory_order_relaxed);
        units += c.units.load(std::memory_order_relaxed);
        trailed += c.units.load(std::memory_order_relaxed) - in_phases;
      }
      CHECK(units > 0);
    }
    for (int w = 1; w < P; ++w) {
      INFO(probe.describe(w));
      const bdsmtest::rt::ThreadCounts c = probe.counts(w);
      CHECK(c.regions > 0);
      if (bdsmtest::rt::Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
    }
  }
  CHECK(trailed > 0);
}

// Claim: the same with waits that park their threads (HookedParkWait), which is how the plug-in's pool will
// wait. Method: play() at P = 3, double.
TEST_CASE("a performance through jobs has the serial piano's bits, waits that park", "[piano][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedParkWait>;
  typename Pool::Options o;
  o.workers = 2;
  o.controls = bdsmtest::pool::all_controls(950);
  Pool pool(o);
  bdsmtest::Watchdog wd("the piano through jobs, parking", [&pool](std::FILE* f) { pool.dump(f); });
  play<double, typename Pool::Wait>(*piano_of(kTwelve, 3, {4, 4}), pool, 3, 41, [&wd] { wd.tick(); });
}

// Claim: the whole piano too: 88 keys, the pedal down, ten of them struck at velocity 127 at one sample,
// a chord as large as two hands play. Method: lockstep() of 1,000 samples at four threads (or the cores there
// are), the board split in fours. Exact.
TEST_CASE("all 88 keys through jobs have the serial piano's bits", "[piano][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int P = std::min(4, bdsmtest::pool::max_spin_p());
  if (P < 2) SKIP("one core: no worker to run beside the caller");
  constexpr int kSamples = 1000;
  typename Pool::Options o;
  o.workers = P - 1;
  o.controls = bdsmtest::pool::all_controls(960);
  Pool pool(o);
  bdsmtest::Watchdog wd("the whole piano through jobs", [&pool](std::FILE* f) { pool.dump(f); });
  const auto spec = piano_of({}, P, {4, 4});
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  REQUIRE(b->template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
  std::vector<At> script = {cc(0, kSustain, 127)};
  for (const int note : {28, 35, 40, 47, 52, 59, 64, 71, 76, 83}) script.push_back(on(100, note, 127));
  const Covered cov = lockstep(a, b, pool, P, script, 0, kSamples, 97, 61, [&wd] { wd.tick(); });
  CHECK(cov.throws == 1);
  CHECK(cov.catches > 0);
  CHECK(a->solver_failures() == 0);
}

// Claim: the piano falls asleep through jobs at the sample at which it does without them, sleeps as it does
// (a call to a sleeping piano is no job), and the next note finds it in jobs again. Method: lockstep() over
// one soft note let go at once, with everything below -10 dB of full scale taken for silence instead of -110,
// so that it sleeps within a second. In blocks and without. Exact.
TEST_CASE("a piano falls asleep and wakes through jobs as it does without them", "[piano][job]") {
  constexpr int kQuiet = 48000, kAfter = 600;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  spec->sleep_bound_dbfs = -10.0;
  bdsmtest::job::LoneExecutor lone(4);
  Twin<double> a(*serial_of(*spec), kQuiet + kAfter), b(*spec, kQuiet + kAfter);
  REQUIRE(b->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
  const std::vector<At> script = {on(0, 60, 20), off(200, 60), on(kQuiet + 100, 84, 90)};
  const auto none = [] {};
  (void)lockstep(a, b, lone, 4, script, 0, kQuiet, 480, 21, none);
  CHECK(b->asleep());
  CHECK(b->books().slept > 0.0);
  (void)lockstep(a, b, lone, 4, script, kQuiet, kAfter, 97, 22, none);
  CHECK_FALSE(b->asleep());
  CHECK(b->energy() > 0.0);
}

// ===========================================================================================================
// In blocks
// ===========================================================================================================

// Claim: a piano whose strings go in blocks gives through jobs the bits that it gives without them, one
// thread doing all the work: the strings' visits at each block's start, the struck keys in every sample, the
// outputs behind them; wherever a call cuts a block, and wherever the piano goes into its blocks and out of
// them. Method: play(), both performances, float and double, SerialSync and an executor whose other threads
// never come. Exact.
TEMPLATE_TEST_CASE("a performance in blocks has the serial piano's bits through jobs, one thread",
                   "[piano][job][blocks]", float, double) {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  const auto none = [] {};
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(8);
  play<TestType, SerialSync>(*blocks_of(kTwelve, 1), serial, 1, 71, none, Music::with_rests);
  play<TestType, SerialSync>(*blocks_of(kTwelve, 1), serial, 1, 73, none);
  play<TestType, SpinWait>(*blocks_of(kTwelve, 8), lone, 8, 72, none, Music::with_rests);
  play<TestType, SpinWait>(*blocks_of(kTwelve, 8), lone, 8, 74, none);
}

// Claim: the same with threads, at every number of them from 2 to 8 (4 under ThreadSanitizer; never more than
// the machine has cores), with every disturbance the test pool can make. At odd counts the caller flushes
// subnormals to zero. The workers took units of every sort: strings' visits, shares of the struck keys, the
// outputs; none allocated or freed inside a block. Method: as "... several threads" above, double, the
// quieter performance at odd counts and the dense one at even ones.
TEST_CASE("a performance in blocks has the serial piano's bits through jobs, several threads",
          "[piano][job][blocks][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = std::min(8, bdsmtest::pool::max_spin_p());
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  std::uint64_t visits = 0, shares = 0, trailed = 0;  // what the workers took of each sort
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    bdsmtest::rt::Probe probe({.seccomp = false});  // the workers' allocations; joined before it ends
    {
      typename Pool::Options o;
      o.workers = P - 1;
      o.controls = bdsmtest::pool::all_controls(970U + static_cast<std::uint64_t>(P));
      o.probe = &probe;
      Pool pool(o);
      bdsmtest::Watchdog wd("the piano in blocks through jobs", [&pool](std::FILE* f) { pool.dump(f); });
      std::optional<bdsm::DenormalGuard> flush;
      if (P % 2 == 1) flush.emplace();
      play<double, typename Pool::Wait>(
          *blocks_of(kTwelve, P), pool, P, 80U + static_cast<std::uint64_t>(P), [&wd] { wd.tick(); },
          P % 2 == 0 ? Music::dense : Music::with_rests);
      CHECK(pool.quiesced());  // the bound piano is gone
      for (int w = 1; w < P; ++w) {
        const bdsmtest::pool::Counts& c = pool.counts(w);
        std::uint64_t in_phases = 0;
        for (std::size_t k = 0; k < c.phase_units.size(); ++k) {
          const std::uint64_t n = c.phase_units[k].load(std::memory_order_relaxed);
          in_phases += n;
          (k == 0 ? visits : shares) += n;  // the kinds of cluster_blocks_job.hpp
        }
        trailed += c.units.load(std::memory_order_relaxed) - in_phases;
      }
    }
    for (int w = 1; w < P; ++w) {
      INFO(probe.describe(w));
      const bdsmtest::rt::ThreadCounts c = probe.counts(w);
      CHECK(c.regions > 0);
      if (bdsmtest::rt::Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
    }
  }
  CHECK(visits > 0);
  CHECK(shares > 0);
  CHECK(trailed > 0);
}

// Claim: the same with waits that park their threads, which is how the plug-in's pool waits.
TEST_CASE("a performance in blocks has the serial piano's bits through jobs, waits that park",
          "[piano][job][blocks][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedParkWait>;
  typename Pool::Options o;
  o.workers = 2;
  o.controls = bdsmtest::pool::all_controls(951);
  Pool pool(o);
  bdsmtest::Watchdog wd("the piano in blocks, parking", [&pool](std::FILE* f) { pool.dump(f); });
  play<double, typename Pool::Wait>(*blocks_of(kTwelve, 3), pool, 3, 42, [&wd] { wd.tick(); });
}

// Claim: and the whole piano, ten notes ringing under the pedal and every damper down. Method: lockstep() of
// 4,000 samples at four threads (or the cores there are), a strike at the start, the pedal up in the middle.
TEST_CASE("all 88 keys in blocks have the serial piano's bits through jobs", "[piano][job][blocks][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int P = std::min(4, bdsmtest::pool::max_spin_p());
  if (P < 2) SKIP("one core: no worker to run beside the caller");
  constexpr int kSamples = 4000;
  typename Pool::Options o;
  o.workers = P - 1;
  o.controls = bdsmtest::pool::all_controls(990);
  Pool pool(o);
  bdsmtest::Watchdog wd("the whole piano in blocks through jobs", [&pool](std::FILE* f) { pool.dump(f); });
  const auto spec = blocks_of({}, P);
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  REQUIRE(b->template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
  std::vector<At> script = {cc(0, kSustain, 127), cc(2600, kSustain, 0)};
  for (const int note : {28, 35, 40, 47, 52, 59, 64, 71, 76, 83}) script.push_back(on(100, note, 100));
  const Covered cov = lockstep(a, b, pool, P, script, 0, kSamples, kLongInBlocks, 62, [&wd] { wd.tick(); });
  CHECK(cov.throws == 1);
  CHECK((cov.blocks > 3 && cov.left > 1));
}

// ===========================================================================================================
// In chosen orders
// ===========================================================================================================

namespace {

using bdsmtest::turns::EveryOrder;
using bdsmtest::turns::SeededOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

/// A piano's states after a plain sample, in the words of T21's record, but for two counts: of a bank's
/// changes and of the dampers' since the piano was built. One that has been reset more often has higher ones,
/// and plays the same.
std::vector<std::uint64_t> states_of(const bdsm::t21::Recorder<double>& r, std::int64_t sample) {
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
std::uint64_t every_order(const char* what, const bdsm::PianoSpec& spec, const std::vector<At>& script,
                          int before, int samples, int participants, int most_taken) {
  const Asked asked;  // the outputs alone
  Asked watching;     // and a key's force
  watching.recordings = 1U << kForce, watching.note = 60;
  constexpr int kAfter = 5;
  const auto from = static_cast<std::size_t>(before), behind = from + static_cast<std::size_t>(samples);
  // 1. What must come out.
  Twin<double> a(*serial_of(spec), before + samples + kAfter);
  a.call<false>(script, 0, before, watching);
  a.call<false>(script, from, samples, asked);
  a.call<false>(script, behind, kAfter, watching);
  a->leave_blocks();
  // 2. Every order.
  EveryOrder order(most_taken);
  TurnPool pool(participants, order);
  Twin<double> b(spec, before + samples + kAfter);
  REQUIRE(b->bind_executor<TurnWait>(pool) == bdsm::Status::ok);
  const bdsm::t21::Recorder<double> ra(a.parts()), rb(b.parts());
  REQUIRE(ra.same_layouts(rb));
  const std::int64_t last = a->sample_time() - 1;
  const std::vector<std::uint64_t> want = states_of(ra, last);
  std::uint64_t wrong = 0;
  do {
    b->reset();
    b.call<false>(script, 0, before, watching);
    for (std::vector<float>& ch : b.out)
      std::fill(ch.begin() + before, ch.end(), static_cast<float>(kUntouched));
    REQUIRE(b->in_blocks());
    const std::uint64_t jobs = pool.generation();
    REQUIRE(pool.begin_block(1, participants) == bdsm::Status::ok);
    b.call<false>(script, from, samples, asked);
    pool.end_block();
    REQUIRE(pool.generation() == jobs + 1);  // one job, and it was not refused
    REQUIRE(b->last_job_status() == bdsm::Status::ok);
    pool.quiesce();  // whoever still stands in it leaves, touching nothing
    b.call<false>(script, behind, kAfter, watching);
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
const std::vector<At>& two_blows() {
  static const std::vector<At> script = {on(3, 48, 110), on(5, 84, 100)};
  return script;
}

/// A hammer that is caught while another one is on its strings: two blows, laid so that the first hammer's
/// catch comes after the last sample but one of a block; and the sample after which it comes. The first is a
/// key at the host's rate, whose hammer is heard to land.
std::pair<std::vector<At>, int> caught_before_an_edge(const bdsm::PianoSpec& spec) {
  Twin<double> p(*serial_of(spec), 1);
  const int first = p->key_of(48), second = p->key_of(84);
  // The sample after which the first hammer is caught, and whether the other one flies then.
  const auto play_to_the_catch = [&](const std::vector<At>& script) -> std::pair<int, bool> {
    p->reset();
    for (int s = 0; s < 4000; ++s) {
      const bool flew = p->in_flight(first);
      p.call<true>(script, 0, 1, Asked{});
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

}  // namespace

// Claim: a job in blocks leaves the serial piano's bits in every order in which its threads can share it:
// whatever moment a worker comes at, whoever finishes a phase last, whoever stays away. Method: every_order()
// of a few samples about a block's edge, two threads with two turns taken, which is what a missing wait needs
// to show (turns.hpp), three with one. Two struck keys whose strings close and open their blocks; a hammer
// that is caught, so that its strings go back to the others at the edge; a job of a single sample. (One turn
// under a sanitizer, where a run takes longer.) Exact.
TEST_CASE("a few samples in blocks have the serial piano's bits in every order",
          "[piano][job][blocks][turns]") {
  constexpr int kTwo = bdsm::t21::kSanitized ? 1 : 2;
  const auto two = blocks_of({48, 60, 84}, 2), three = blocks_of({48, 60, 84}, 3);
  every_order("two blows across an edge", *two, two_blows(), 15, 3, 2, kTwo);
  every_order("two blows across an edge", *three, two_blows(), 15, 3, 3, 1);
  every_order("a block's first sample", *two, two_blows(), 16, 1, 2, kTwo);
  const auto [script, at] = caught_before_an_edge(*two);
  REQUIRE_FALSE(script.empty());
  every_order("a hammer caught before an edge", *two, script, at - 1, 5, 2, kTwo);
}

// Claim: the same over whole performances, in orders that a seed draws, in which workers come late, or not at
// all, or hold a claimed unit until everybody else has finished. Method: play() on the turns pool at 2, 3, 5
// and 8 threads, whatever the machine's cores.
TEST_CASE("a performance in blocks has the serial piano's bits in drawn orders",
          "[piano][job][blocks][turns]") {
  const auto none = [] {};
  for (const int P : {2, 3, 5, 8}) {
    INFO("P " << P);
    const auto seed = 700U + static_cast<std::uint64_t>(P);
    TurnPool pool(P, std::make_unique<SeededOrder>(seed));
    play<double, TurnWait>(*blocks_of(kTwelve, P), pool, P, seed, none,
                           P % 2 == 0 ? Music::dense : Music::with_rests);
    std::uint64_t by_workers = 0;
    for (int p = 1; p < P; ++p) by_workers += pool.units(p);
    CHECK(by_workers > 1000);
    CHECK(pool.straggler_units() == 0);
  }
}

// ===========================================================================================================
// The binding
// ===========================================================================================================

namespace {

/// All that a call can ask for and still be a job: every recording and the books; in blocks the outputs and
/// their parts.
Asked everything(bool blocks) {
  Asked all;
  all.recordings = (1U << kRecordings) - 1U;
  all.note = 60;
  if (blocks) all = asked_in_blocks(3);
  return all;
}
/// One call of it.
void call_for_a_job(Twin<double>& p, const std::vector<At>& script, std::size_t at, int n, const Asked& asked,
                    bool blocks) {
  if (blocks)
    p.call<false>(script, at, n, asked);
  else
    p.call<true>(script, at, n, asked);
}

}  // namespace

// Claim: the binding refuses as piano.hpp says, changing nothing, and process() runs through jobs exactly
// while an executor is bound. Refused: a piano not built (not_ready), one whose spec asks for no job path, an
// executor with more threads than the spec's bound, SerialSync on several (invalid_argument); a cap unbound
// (not_ready) or outside 1 to the executor's threads (invalid_argument). A call outside the executor's block
// has its job refused and runs serially with the same bits, and last_job_status() says so. Unbinding and
// building again leave it serial, and it binds again. Method: a serial twin beside it, jobs counted by the
// serial executor's generation; in blocks and without.
TEST_CASE("binding a piano: refusals, the cap, a call outside a block, unbinding, init()", "[piano][job]") {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  bdsm::rt::SerialExecutor serial;
  bdsmtest::job::LoneExecutor lone(4);
  bdsmtest::job::LoneExecutor big(5);
  {
    auto idle = std::make_unique<bdsm::Piano<double>>();
    CHECK(idle->bind_executor<SerialSync>(serial) == bdsm::Status::not_ready);
    CHECK_FALSE(idle->executor_bound());
    CHECK(idle->set_job_participants(1) == bdsm::Status::not_ready);
  }
  {
    Twin<double> none(*piano_of({60, 84}, 0), 1);
    CHECK(none->bind_executor<SerialSync>(serial) == bdsm::Status::invalid_argument);
    CHECK_FALSE(none->executor_bound());
  }
  constexpr int kSamples = 400;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  CHECK(b->bind_executor<SpinWait>(big) == bdsm::Status::invalid_argument);
  CHECK(b->bind_executor<SerialSync>(lone) == bdsm::Status::invalid_argument);
  CHECK_FALSE(b->executor_bound());
  REQUIRE(b->bind_executor<SpinWait>(lone) == bdsm::Status::ok);
  CHECK(b->executor_bound());
  CHECK(b->job_participants() == 4);
  CHECK(b->set_job_participants(0) == bdsm::Status::invalid_argument);
  CHECK(b->set_job_participants(5) == bdsm::Status::invalid_argument);
  CHECK(b->set_job_participants(3) == bdsm::Status::ok);
  CHECK(b->job_participants() == 3);
  REQUIRE(lone.begin_block(1, 4) == bdsm::Status::ok);
  b->process(nullptr, 0, nullptr, nullptr, 32);
  lone.end_block();
  CHECK(lone.last_participants() == 3);  // the cap is the job's
  b->reset();
  REQUIRE(b->bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(b->job_participants() == 1);

  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100)};
  const Asked all = everything(blocks);
  std::size_t at = 0;
  // Both pianos n samples on, b's in a block or not; the jobs that ran.
  const auto step = [&](int n, bool in_block) {
    const std::uint64_t before = serial.generation();
    call_for_a_job(a, script, at, n, all, blocks);
    if (in_block) REQUIRE(serial.begin_block(at + 1, 1) == bdsm::Status::ok);
    call_for_a_job(b, script, at, n, all, blocks);
    if (in_block) serial.end_block();
    at += static_cast<std::size_t>(n);
    REQUIRE(first_difference(a, b).empty());
    REQUIRE(own_state(*a.piano) == own_state(*b.piano));
    return serial.generation() - before;
  };
  CHECK(step(75, true) == 4);  // cut at the event at 5 and at the ticks at 32 and 64
  CHECK(b->last_job_status() == bdsm::Status::ok);
  CHECK(step(40, false) == 0);
  CHECK(b->last_job_status() == bdsm::Status::not_ready);
  CHECK(step(20, true) == 2);  // from 115: to the tick at 128, and on
  CHECK(b->last_job_status() == bdsm::Status::ok);
  b->unbind_executor();
  CHECK_FALSE(b->executor_bound());
  CHECK(step(30, true) == 0);
  REQUIRE(b->bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(step(30, true) > 0);
  a.build(*serial_of(*spec));
  b.build(*spec);  // while bound: init() lets go of the executor first
  CHECK_FALSE(b->executor_bound());
  CHECK(step(50, true) == 0);
  REQUIRE(b->bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(step(50, true) > 0);
}

// Claim: a piano whose init() ran out of memory holds no executor and reads nothing of its last arena; built
// again it plays as at first. Method: a bound, sounding piano built into arenas of 1/4, 1/2, 3/4 and all but
// one byte of what it needs, its old arena gone; then built well and played, against its first bits. Under
// AddressSanitizer a read of the freed arena fails the run.
TEST_CASE("a piano whose init() failed holds no executor", "[piano][job]") {
  bdsmtest::job::LoneExecutor lone(4);
  constexpr int kSamples = 200;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4, {4, 4});
  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100)};
  std::unique_ptr<bdsm::HeapArena> arena;
  auto piano = std::make_unique<bdsm::Piano<double>>();
  const auto sound = [&] {
    auto room = std::make_unique<bdsm::HeapArena>(bdsm::Piano<double>::required_bytes(*spec));
    REQUIRE(piano->init(*room, *spec) == bdsm::Status::ok);
    arena = std::move(room);
    REQUIRE(piano->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
    bdsm::TimedMidi m[2];
    for (int i = 0; i < 2; ++i) {
      m[i].offset = static_cast<std::int32_t>(script[static_cast<std::size_t>(i)].time);
      m[i].size = 3;
      std::copy(std::begin(script[static_cast<std::size_t>(i)].bytes),
                std::end(script[static_cast<std::size_t>(i)].bytes), std::begin(m[i].bytes));
    }
    std::vector<float> out(kSamples);
    REQUIRE(lone.begin_block(1, 4) == bdsm::Status::ok);
    piano->process(m, 2, out.data(), nullptr, kSamples);
    lone.end_block();
    REQUIRE(piano->last_job_status() == bdsm::Status::ok);
    return out;
  };
  const std::vector<float> first = sound();
  CHECK(std::any_of(first.begin(), first.end(), [](float x) { return x != 0.0F; }));
  const std::size_t used = arena->used();
  for (const std::size_t room : {used / 4, used / 2, used - used / 4, used - 1}) {
    INFO("an arena of " << room << " bytes for a piano of " << used);
    bdsm::HeapArena small(room);
    CHECK(piano->init(small, *spec) != bdsm::Status::ok);
    arena.reset();
    CHECK_FALSE(piano->ready());
    CHECK_FALSE(piano->executor_bound());
    CHECK(piano->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::not_ready);
    std::vector<float> out(kSamples, 1.0F);
    piano->process(nullptr, 0, out.data(), nullptr, kSamples);
    CHECK(std::all_of(out.begin(), out.end(), [](float x) { return x == 0.0F; }));
    const std::vector<float> again = sound();
    CHECK(std::memcmp(again.data(), first.data(), first.size() * sizeof(float)) == 0);
  }
}

// Claim: the same where init() refuses the spec: nothing is built, and still the piano is not ready and holds
// no executor, which may then go, and so may the last arena. Method: a bound, sounding piano; a spec refused
// by itself (its gain), by the case's (a sample rate of its own) or by the strings' table (one row short),
// through both forms of init(); the executor's quiesce() calls counted, the last arena freed.
TEST_CASE("a piano whose init() refused its spec holds no executor", "[piano][job]") {
  using Double = bdsm::Piano<double>;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  enum class Bad { gain, table };
  for (const Bad bad : {Bad::gain, Bad::table}) {
    INFO("refused: " << (bad == Bad::gain ? "the output's gain" : "a table with a row too few"));
    bdsmtest::job::LoneExecutor lone(4);
    auto arena = std::make_unique<bdsm::HeapArena>(Double::required_bytes(*spec));
    auto piano = std::make_unique<Double>();
    REQUIRE(piano->init(*arena, *spec) == bdsm::Status::ok);
    REQUIRE(piano->bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
    CHECK(piano->set_job_participants(2) == bdsm::Status::ok);
    REQUIRE(lone.begin_block(1, 4) == bdsm::Status::ok);
    piano->process(nullptr, 0, nullptr, nullptr, 64);
    lone.end_block();
    const int before = lone.quiesces();
    auto wrong = std::make_unique<bdsm::PianoSpec>(*spec);
    bdsm::HeapArena room(Double::required_bytes(*spec));
    if (bad == Bad::gain) {
      wrong->output_gain = -1.0;
      CHECK(piano->init(room, *wrong) == bdsm::Status::invalid_argument);
    } else {
      bdsm::HeapArena table_arena(bdsm::PianoStringTable::required_bytes(*spec));
      bdsm::PianoStringTable table;
      REQUIRE(bdsm::make_piano_strings(*piano_of({60}, 4), table_arena, table) == bdsm::Status::ok);
      CHECK(piano->init(room, *spec, table) == bdsm::Status::invalid_argument);
    }
    arena.reset();
    CHECK_FALSE(piano->ready());
    CHECK_FALSE(piano->executor_bound());
    CHECK(piano->job_participants() == 1);
    CHECK(piano->set_job_participants(1) == bdsm::Status::not_ready);
    CHECK(lone.quiesces() > before);
    const int let_go = lone.quiesces();
    piano.reset();
    CHECK(lone.quiesces() == let_go);  // the executor might have been gone
  }
}

// Claim: with threads, a refused init() waits until no worker is inside the last job, so that the arena it
// ran in may go. Method: fifty times, a piano of two keys plays a block on the test pool, whose workers are
// made late on purpose, is refused a spec, and its arena is freed at once. Under ThreadSanitizer or
// AddressSanitizer a late worker's look at it fails the run.
TEST_CASE("a refused init() waits for the pool's workers", "[piano][job][tsan]") {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int P = std::min(4, bdsmtest::pool::max_spin_p());
  if (P < 2) SKIP("one core: no worker to run beside the caller");
  typename Pool::Options o;
  o.workers = P - 1;
  o.controls = bdsmtest::pool::all_controls(970);
  Pool pool(o);
  bdsmtest::Watchdog wd("a refused init()", [&pool](std::FILE* f) { pool.dump(f); });
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, P) : piano_of({60, 84}, P, {4, 4});
  auto wrong = std::make_unique<bdsm::PianoSpec>(*spec);
  wrong->output_gain = -1.0;
  auto piano = std::make_unique<bdsm::Piano<double>>();
  for (std::uint64_t i = 0; i < 50; ++i) {
    wd.tick();
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::Piano<double>::required_bytes(*spec));
    REQUIRE(piano->init(*arena, *spec) == bdsm::Status::ok);
    REQUIRE(piano->template bind_executor<typename Pool::Wait>(pool) == bdsm::Status::ok);
    REQUIRE(pool.begin_block(i + 1, P) == bdsm::Status::ok);
    piano->process(nullptr, 0, nullptr, nullptr, 40);
    pool.end_block();
    REQUIRE(piano->last_job_status() == bdsm::Status::ok);
    bdsm::HeapArena none(64);
    REQUIRE(piano->init(none, *wrong) == bdsm::Status::invalid_argument);
    REQUIRE(pool.quiesced());
    arena.reset();
  }
}

namespace {

/// The lone executor, but it takes only every other job.
class FickleExecutor final : public bdsm::rt::Executor {
 public:
  int ran = 0, refused = 0;  ///< jobs
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override {
    return lone_.max_participants();
  }
  [[nodiscard]] bdsm::Status begin_block(std::uint64_t id, int p) noexcept BDSM_NONBLOCKING override {
    return lone_.begin_block(id, p);
  }
  void end_block() noexcept BDSM_NONBLOCKING override { lone_.end_block(); }
  [[nodiscard]] bdsm::Status run(const bdsm::rt::Job& job, int p) noexcept BDSM_NONBLOCKING override {
    if ((ran + refused) % 2 == 1) {
      ++refused;
      return bdsm::Status::not_ready;
    }
    ++ran;
    return lone_.run(job, p);
  }
  void quiesce() noexcept override { lone_.quiesce(); }

 private:
  bdsmtest::job::LoneExecutor lone_{4};
};

}  // namespace

// Claim: a call in which any job was refused says so, though its last job ran, and has the serial bits all
// the same: the refused job's samples ran serially. Method: an executor that refuses every other job; calls
// of one to three jobs beside a serial twin.
TEST_CASE("a job refused inside a process() call is not hidden by the next", "[piano][job]") {
  constexpr int kSamples = 640;
  const bool blocks = GENERATE(false, true);
  CAPTURE(blocks);
  const auto spec = blocks ? blocks_of({60, 84}, 4) : piano_of({60, 84}, 4);
  FickleExecutor ex;
  Twin<double> a(*serial_of(*spec), kSamples);
  Twin<double> b(*spec, kSamples);
  REQUIRE(b->bind_executor<bdsm::rt::SpinWait>(ex) == bdsm::Status::ok);
  const std::vector<At> script = {on(0, 60, 100), on(5, 84, 100), on(200, 60, 90), off(350, 84)};
  const Asked all = everything(blocks);
  int hidden = 0;  // calls with a refusal before a job that ran
  for (std::size_t at = 0; at < kSamples; at += 40) {
    const int refused = ex.refused, jobs = ex.ran + ex.refused;
    REQUIRE(ex.begin_block(at + 1, 4) == bdsm::Status::ok);
    call_for_a_job(a, script, at, 40, all, blocks);
    call_for_a_job(b, script, at, 40, all, blocks);
    ex.end_block();
    INFO("the call at " << at << ": " << ex.ran + ex.refused - jobs << " jobs, " << ex.refused - refused
                        << " refused");
    REQUIRE(first_difference(a, b).empty());
    REQUIRE(own_state(*a.piano) == own_state(*b.piano));
    CHECK(b->last_job_status() == (ex.refused > refused ? bdsm::Status::not_ready : bdsm::Status::ok));
    hidden += ex.refused > refused && (ex.ran + ex.refused) % 2 == 1 ? 1 : 0;
  }
  CHECK(hidden > 0);
}

// Claim: a spec's job path is refused by name where it cannot be, and costs no memory where it is not asked
// for; required_bytes() counts what it carves, to the byte: what a piano has to spare is the same with a job
// path and without; in blocks nearly so. Method: the bounds of max_participants and board_ranges, each just
// inside and just outside; the bytes of a piano with and without; what init() used against what
// required_bytes() said.
TEST_CASE("the job path in a piano's spec: its bounds and its memory", "[piano][job]") {
  const auto name_of = [](const bdsm::PianoSpec& s) {
    const char* f = bdsm::invalid_field(s);
    return std::string(f == nullptr ? "" : f);
  };
  const auto spec = piano_of({60, 84}, 0);
  CHECK(name_of(*spec).empty());
  for (const int p : {-1, bdsm::rt::JobPlan::kMaxParticipants + 1}) {
    spec->max_participants = p;
    CHECK(name_of(*spec) == "max_participants");
  }
  spec->max_participants = bdsm::rt::JobPlan::kMaxParticipants;
  CHECK(name_of(*spec).empty());
  for (const bdsm::BoardRanges& r : {bdsm::BoardRanges{0, 1}, bdsm::BoardRanges{1, 0},
                                     bdsm::BoardRanges{bdsm::BoardRanges::kMax + 1, 1}}) {
    spec->board_ranges = r;
    CHECK(name_of(*spec) == "board_ranges");
  }
  spec->board_ranges = {};
  spec->blocks = GENERATE(false, true);
  CAPTURE(spec->blocks);
  std::size_t last = 0, spare = 0;
  for (const int p : {0, 1, 8}) {
    spec->max_participants = p;
    const std::size_t bytes = bdsm::Piano<double>::required_bytes(*spec);
    INFO(p << " participants: " << bytes << " bytes");
    CHECK(bytes > last);
    last = bytes;
    bdsm::HeapArena arena(bytes);
    auto piano = std::make_unique<bdsm::Piano<double>>();
    REQUIRE(piano->init(arena, *spec) == bdsm::Status::ok);
    REQUIRE(arena.used() <= bytes);
    if (p == 0) spare = bytes - arena.used();
    REQUIRE(bytes - arena.used() >= spare);
    // In blocks a piece is counted for every string, and there are fewer (cluster_blocks.hpp).
    CHECK(bytes - arena.used() - spare <= (spec->blocks ? 4096U : 0U));
  }
}
