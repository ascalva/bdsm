// The assemblies' process() (assemblies/assembly_process.hpp; the P3 plan, P3.3): its per-sample work
// around the cluster's step, written as functions, the observer that sees each sample's outputs in
// double before their cast to float, and process() through the cluster's jobs on a bound executor.
// - Why it matters. Level 0 (ADR-0003 2.1) compares every output and double intermediate bit for bit,
//   and the float cast hides most differences of the double it rounds (ADR-0003 2.4 item 9), so T21's
//   records need the outputs in double; and an observer must change nothing, or a check that watches
//   would not check what runs unwatched.
// - How. Twins in lockstep, built alike and struck alike: one processed without an observer, one with
//   an observer writing its outputs, one with an observer and no output buffer (where the output is
//   computed for the observer alone). Blocks of random length, audited and plain alternating at random.
//   After every block the twins' float outputs are compared on bit patterns, and every state T21's
//   records show (tests/cpp/t21/records.hpp: every bank's modes and flows, every string, the cluster's
//   per-sample vectors, the groups, the contacts, the assembly's catch flags and balance carry) is
//   compared on bit patterns too. The observer checks its own calls: begin and end at every sample, in
//   order, with the call's sample index and Audit, and each output's cast equal to the twin's float.
// - Through jobs (Level 0: bit for bit, signed zeros included). Twins in lockstep again: one processed
//   serially, one bound to an executor (its process() calls run as the cluster's jobs, the per-sample
//   work in the job's hooks, which each call hands its buffers and observer), both observed; calls of
//   random length (several jobs when they cross a tick), audited at random, a random participant cap
//   per call; each call writing somewhere new (from its first sample on, in buffers as long as the
//   run, its telemetry struct not the last call's), handed one of two observers or none in turn, now
//   and then no output buffer or no telemetry, so that hooks that kept a former call's would write or
//   report where this call does not; compared after every call as above (every sample written so
//   far), the observed doubles of the two included. Executors: the serial executor with SerialSync
//   and with SpinWait, one of 8 whose workers never come (participant 0 claims every unit), and, in
//   the tsan label, the test pool's threads at P = 2 .. 8 with every seeded control. A BridgeKey's
//   outputs trail its cluster there (a participant bound above 1: the trailing output unit), its
//   observer's ends after each job; the serial executors run it at a bound of 1 too. And the binding's
//   API: its refusals, unbinding, init(), a call outside a block (serial, the bits the same, the
//   refusal kept), a cluster bound with other hooks (serial), the participant cap.
// - What init() leaves: an assembly never initialized, or whose init() failed, is idle and reads nothing of
//   its last memory; a refused init() leaves it as it was; a BridgeKey initialized again with another bound,
//   board or output path runs by the new spec alone. And across an owner's calls: an audited call's balance
//   starts from the last one's gross work.
// - The rows a job leaves for its output unit (JobRows) keep the two threads' cache lines apart.
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "job_fixture.hpp"
#include "t21/records.hpp"
#include "test_pool.hpp"
#include "watchdog.hpp"

namespace {

// ---------------------------------------------------------------------------------------------------
// Records and the observer
// ---------------------------------------------------------------------------------------------------

/// Records of a and b (T21's records: every state the parts show) as of sample k, compared on bit
/// patterns; an empty string when equal, else the first difference named in full.
template <class T>
std::string compare_records(const bdsm::t21::Recorder<T>& ra, const bdsm::t21::Recorder<T>& rb,
                            std::int64_t k, bool audit) {
  std::vector<std::uint64_t> sa(ra.slot_words(), 0);
  std::vector<std::uint64_t> sb(rb.slot_words(), 0);
  ra.fill_begin(sa, k, audit);
  ra.fill_end(sa, k, audit);
  rb.fill_begin(sb, k, audit);
  rb.fill_end(sb, k, audit);
  bdsm::t21::Comparison c;
  bdsm::t21::compare_slot(ra, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return bdsm::t21::describe(c.first);
  return {};
}

/// An observer that notes what process() hands it, per call: every begin, step and end in order, the
/// outputs in double, and the first irregularity (a sample out of order, an Audit that is not the
/// call's, a count of values that is not `width`). In order: each sample begun, stepped and ended before
/// the next begins; or, of a key whose outputs trail its cluster (deferred), each begun and stepped
/// before the next begins and the ends after the steps of their job, in sample order. Its buffer is
/// sized before the call (start), so that nothing inside process() allocates.
struct NotingObserver {
  int width = 1;                ///< values per sample the assembly hands on
  bool deferred = false;        ///< the assembly's outputs_deferred() (a BridgeKey's; else false)
  bool audit = false;           ///< the call's Audit
  int begun = 0;                ///< begin_sample calls this call
  int steps = 0;                ///< stepped calls this call
  int ended = 0;                ///< end_sample calls this call
  int most_behind = 0;          ///< the most samples stepped and not ended when one ended (deferred: > 1)
  const char* fault = nullptr;  ///< the first irregularity, or null
  std::vector<double> buf;      ///< every value, sample by sample: width values per sample
  double* y = nullptr;          ///< buf's data, written inside process() without allocating
  std::size_t used = 0;         ///< values written

  void start(bool a, int n) {
    audit = a;
    begun = steps = ended = 0;
    fault = nullptr;
    buf.assign(static_cast<std::size_t>(n * width), 0.0);
    y = buf.data();
    used = 0;
  }
  void note(const char* f) noexcept BDSM_NONBLOCKING {
    if (fault == nullptr) fault = f;
  }
  void begin_sample(int k, bool audited) noexcept BDSM_NONBLOCKING {
    if (k != begun || steps != begun || audited != audit) note("begin out of order");
    if (!deferred && ended != begun) note("begin before the last sample's end");
    ++begun;
  }
  void stepped(int k, bool audited) noexcept BDSM_NONBLOCKING {
    if (k != steps || begun != steps + 1 || audited != audit) note("step out of order");
    ++steps;
  }
  void end_sample(int k, bool audited, std::span<const double> v) noexcept BDSM_NONBLOCKING {
    if (k != ended || steps <= ended || steps != begun || audited != audit) note("end out of order");
    if (!deferred && steps != ended + 1) note("end after a later sample's step");
    if (steps - ended > most_behind) most_behind = steps - ended;
    if (static_cast<int>(v.size()) != width) note("width");
    ++ended;
    for (const double x : v) {
      if (used < buf.size()) y[used] = x;
      ++used;
    }
  }
  [[nodiscard]] double at(int k, int j = 0) const { return buf[static_cast<std::size_t>(k * width + j)]; }
};

/// An observer without a stepped, which is optional, and five whose stepped process() would never call
/// (bdsm::ObservesSteps), so that they are refused at compile time (bdsm::StepsAsDocumented): one that may
/// throw, one that takes the sample alone, one that takes the outputs too, one that takes a pointer (which a
/// literal 0 would pass for), and a private one.
struct NoSteps {
  void begin_sample(int /*k*/, bool /*audited*/) noexcept BDSM_NONBLOCKING {}
  void end_sample(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept BDSM_NONBLOCKING {}
};
struct ThrowingSteps : NoSteps {
  void stepped(int /*k*/, bool /*audited*/) {}
};
static_assert(bdsm::ObservesSteps<NotingObserver> && bdsm::StepsAsDocumented<NotingObserver>);
static_assert(!bdsm::ObservesSteps<NoSteps> && bdsm::StepsAsDocumented<NoSteps>);
struct SampleSteps : NoSteps {
  void stepped(int /*k*/) noexcept {}
};
struct OutputSteps : NoSteps {
  void stepped(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept {}
};
struct PointerSteps : NoSteps {
  void stepped(const char* /*name*/, bool /*audited*/) noexcept {}
};
class HiddenSteps : public NoSteps {
  void stepped(int /*k*/, bool /*audited*/) noexcept {}
};
static_assert(!bdsm::StepsAsDocumented<ThrowingSteps> && !bdsm::StepsAsDocumented<SampleSteps> &&
              !bdsm::StepsAsDocumented<OutputSteps> && !bdsm::StepsAsDocumented<PointerSteps> &&
              !bdsm::StepsAsDocumented<HiddenSteps>);

/// Observers without a stepped, of shapes a lookup that derives from them could refuse, or draw a warning
/// from: an interface (virtual functions, its destructor protected), one that only it may destroy (a private
/// virtual destructor) or that nothing destroys (a deleted one), a union, a final class and a const one.
/// process() takes them all. A stepped of another form is still seen in an interface, and one that may throw
/// beside a virtual destructor: refused.
class SinkInterface {
 public:
  virtual void begin_sample(int k, bool audited) noexcept BDSM_NONBLOCKING = 0;
  virtual void end_sample(int k, bool audited, std::span<const double> y) noexcept BDSM_NONBLOCKING = 0;

 protected:
  ~SinkInterface() = default;
};
class SelfOwnedSink : public NoSteps {
  virtual ~SelfOwnedSink() = default;
};
struct EndlessSink : NoSteps {
  virtual ~EndlessSink() = delete;
};
union UnionSink {
  int i;
  float f;
};
class SinkWithSampleSteps : public SinkInterface {
 public:
  virtual void stepped(int k) noexcept BDSM_NONBLOCKING = 0;

 protected:
  ~SinkWithSampleSteps() = default;
};
struct FinalSink final : NoSteps {};
struct VirtualThrowingSteps : ThrowingSteps {
  virtual ~VirtualThrowingSteps() = default;
};
static_assert(bdsm::StepsAsDocumented<SinkInterface> && bdsm::StepsAsDocumented<SelfOwnedSink> &&
              bdsm::StepsAsDocumented<EndlessSink> && bdsm::StepsAsDocumented<UnionSink> &&
              bdsm::StepsAsDocumented<FinalSink> && bdsm::StepsAsDocumented<const NoSteps>);
static_assert(!bdsm::StepsAsDocumented<SinkWithSampleSteps> && !bdsm::StepsAsDocumented<const HiddenSteps> &&
              !bdsm::StepsAsDocumented<VirtualThrowingSteps>);

/// The bits of x as float equal f's.
bool same_float(double x, float f) {
  return std::bit_cast<std::uint32_t>(static_cast<float>(x)) == std::bit_cast<std::uint32_t>(f);
}

// ---------------------------------------------------------------------------------------------------
// The lockstep
// ---------------------------------------------------------------------------------------------------

/// Whether an assembly's process() calls its observer's ends after each job rather than each sample.
template <class A>
bool outputs_deferred(const A& a) {
  if constexpr (requires { a.outputs_deferred(); })
    return a.outputs_deferred();
  else
    return false;
}

/// Bit patterns of two float buffers' first n values equal.
bool same_floats(std::span<const float> a, std::span<const float> b, std::size_t n) {
  for (std::size_t i = 0; i < n; ++i)
    if (std::bit_cast<std::uint32_t>(a[i]) != std::bit_cast<std::uint32_t>(b[i])) return false;
  return true;
}
/// Bit patterns of two double buffers' first n values equal.
bool same_doubles(std::span<const double> a, std::span<const double> b, std::size_t n) {
  for (std::size_t i = 0; i < n; ++i)
    if (std::bit_cast<std::uint64_t>(a[i]) != std::bit_cast<std::uint64_t>(b[i])) return false;
  return true;
}

/// What one lockstep covered.
struct Covered {
  int blocks = 0;
  int audited = 0;
  int catches = 0;  ///< hammers caught inside the compared blocks
};

/// The observer lockstep (the file comment) of three parts built alike: a processed without an
/// observer, b with one, both writing their outputs and telemetry; c with one and no output or
/// telemetry buffer. Blocks of 1 .. max_block samples (cut at the parts' events), audited at random,
/// for `samples` samples. A Part has: parts (T21's), events(k) and event_at(k) (between blocks),
/// run<Audit>(n, buffers, obs) (process() into its own buffers, or into none), same_outputs(other,
/// n) (its outputs and telemetry on bit patterns), out_at(k, j) (output channel j at sample k),
/// keys() and caught(key), max_balance_error(); kWidth, the observer's values per sample.
template <class T, class Part>
Covered observer_lockstep(Part& a, Part& b, Part& c, std::int64_t samples, int max_block,
                          std::uint64_t seed) {
  const bdsm::t21::Recorder<T> ra(a.parts), rb(b.parts), rc(c.parts);
  REQUIRE(ra.same_layouts(rb));
  REQUIRE(ra.same_layouts(rc));
  NotingObserver ob, oc;
  ob.width = oc.width = Part::kWidth;
  std::mt19937_64 rng(seed);
  Covered cov;
  std::vector<char> was(static_cast<std::size_t>(a.keys()), 0);
  std::int64_t k = 0;
  while (k < samples) {
    a.events(k);
    b.events(k);
    c.events(k);
    for (int key = 0; key < a.keys(); ++key) was[static_cast<std::size_t>(key)] = a.caught(key) ? 1 : 0;
    int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(max_block));
    for (int i = 1; i < n; ++i)
      if (a.event_at(k + i)) {
        n = i;
        break;
      }
    n = static_cast<int>(std::min<std::int64_t>(n, samples - k));
    const bool audit = (rng() & 1U) != 0;
    ob.start(audit, n);
    oc.start(audit, n);
    if (audit) {
      a.template run<true>(n, true, static_cast<bdsm::NoSampleObserver*>(nullptr));
      b.template run<true>(n, true, &ob);
      c.template run<true>(n, false, &oc);
    } else {
      a.template run<false>(n, true, static_cast<bdsm::NoSampleObserver*>(nullptr));
      b.template run<false>(n, true, &ob);
      c.template run<false>(n, false, &oc);
    }
    INFO("block at " << k << ", " << n << " samples, audit " << audit);
    REQUIRE(ob.fault == nullptr);
    REQUIRE(oc.fault == nullptr);
    REQUIRE(ob.begun == n);
    REQUIRE(ob.steps == n);
    REQUIRE(ob.ended == n);
    REQUIRE(oc.begun == n);
    REQUIRE(oc.steps == n);
    REQUIRE(oc.ended == n);
    REQUIRE(ob.used == static_cast<std::size_t>(n * Part::kWidth));
    REQUIRE(oc.used == static_cast<std::size_t>(n * Part::kWidth));
    REQUIRE(a.same_outputs(b, n));
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < Part::kWidth; ++j) {
        INFO("sample " << i << ", value " << j);
        if (j < Part::kChannels) REQUIRE(same_float(ob.at(i, j), a.out_at(i, j)));
        REQUIRE(std::bit_cast<std::uint64_t>(ob.at(i, j)) == std::bit_cast<std::uint64_t>(oc.at(i, j)));
      }
    const std::string ab = compare_records(ra, rb, k + n - 1, audit);
    const std::string ac = compare_records(ra, rc, k + n - 1, audit);
    INFO(ab << " / " << ac);
    REQUIRE(ab.empty());
    REQUIRE(ac.empty());
    REQUIRE(std::bit_cast<std::uint64_t>(a.max_balance_error()) ==
            std::bit_cast<std::uint64_t>(b.max_balance_error()));
    REQUIRE(std::bit_cast<std::uint64_t>(a.max_balance_error()) ==
            std::bit_cast<std::uint64_t>(c.max_balance_error()));
    for (int key = 0; key < a.keys(); ++key)
      cov.catches += was[static_cast<std::size_t>(key)] == 0 && a.caught(key) ? 1 : 0;
    ++cov.blocks;
    cov.audited += audit ? 1 : 0;
    k += n;
  }
  return cov;
}

// ---------------------------------------------------------------------------------------------------
// The assemblies
// ---------------------------------------------------------------------------------------------------

/// A KeyChord of three keys on the board stand-in's bridge: MIDI 84 at the host rate, 96 sub-stepped at
/// K = 3 and 103 at K = 2, two unison strings each (test_cluster_job.cpp's chord), so that a catch can
/// happen on a host-rate key and on a sub-stepped one. Every key struck at 0, key 1 again at 1,500 and
/// key 2 at 1,530.
template <class T>
struct ChordPart {
  static constexpr int kWidth = 1;     ///< the observer's values per sample: the output
  static constexpr int kChannels = 1;  ///< of which output channels
  int bound = 1;                       ///< the chord's participant bound (KeyChordSpec::max_participants)
  bdsm::BoardRanges ranges{};          ///< its board's split in its jobs (KeyChordSpec::board_ranges)
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::KeyChord<T>> chord;
  bdsm::t21::Parts<T> parts;
  std::vector<float> out;
  void build(int max_block) {
    bdsm::KeyChordSpec cs;
    cs.max_participants = bound;
    cs.board_ranges = ranges;
    cs.keys = 3;
    const int notes[3] = {84, 96, 103};
    const int ks[3] = {0, 3, 2};
    for (int k = 0; k < 3; ++k) {
      cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
      cs.key[k].unison = 2;
      cs.key[k].substeps = ks[k];
    }
    arena = std::make_unique<bdsm::HeapArena>(bdsm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<bdsm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == bdsm::Status::ok);
    parts.chords = {chord.get()};
    size(max_block);
  }
  /// The output buffer, m samples long, zeroed.
  void size(int m) { out.assign(static_cast<std::size_t>(m), 0.0f); }
  void events(std::int64_t k) {
    if (k == 0)
      for (int key = 0; key < 3; ++key) REQUIRE(chord->strike_velocity(key, 90.0 + 10.0 * key));
    if (k == 1500) REQUIRE(chord->strike_velocity(1, 70.0));
    if (k == 1530) REQUIRE(chord->strike_velocity(2, 120.0));
  }
  [[nodiscard]] bool event_at(std::int64_t k) const { return k == 0 || k == 1500 || k == 1530; }
  /// One process() call of n samples, observed by obs (nullable), writing its output from sample `at`
  /// of the buffer (with `buffers`; into none without). The chord has no telemetry to hand on.
  template <bool Audit, class Obs>
  void run(int n, bool buffers, Obs* obs, int at = 0, bool /*telemetry*/ = true) {
    chord->template process<Audit>(buffers ? out.data() + at : nullptr, n, obs);
  }
  [[nodiscard]] bool same_outputs(const ChordPart& o, int n) const {
    return same_floats(out, o.out, static_cast<std::size_t>(n));
  }
  [[nodiscard]] float out_at(int k, int /*j*/) const { return out[static_cast<std::size_t>(k)]; }
  [[nodiscard]] int keys() const { return 3; }
  [[nodiscard]] bool caught(int key) const { return bdsm::ClusterTestAccess::caught(*chord, key); }
  [[nodiscard]] double max_balance_error() const { return chord->max_balance_error(); }
  bdsm::KeyChord<T>& assembly() { return *chord; }
};

/// A StringKey of MIDI `note` (default_piano_key, unison 3) at the host rate (K = 0) or sub-stepped at K,
/// with the piano table's damper or none, every KeyTelemetry output recorded: T21's damped key's cycle
/// (the note-on lift and a strike at velocity 100 at 0, the damper ramped down from 960 over 320
/// samples one engagement per control tick, half pedal at 1,600, a lift and a restrike at 60 at 1,920,
/// the damper down at 2,400); without a damper, the strikes alone.
template <class T>
struct StringKeyPart {
  static constexpr int kWidth = 1;
  static constexpr int kChannels = 1;
  static constexpr int kFloats = 7;  ///< KeyTelemetry's float outputs
  int note = 60;
  int substeps = 0;
  bool damper = false;
  int bound = 1;  ///< the key's participant bound (StringKeySpec::max_participants)
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::StringKey<T>> key;
  bdsm::t21::Parts<T> parts;
  std::vector<float> out, tf;  ///< the output and the float telemetry (kFloats buffers of out's length)
  std::vector<double> energy, balance;
  /// The telemetry the calls are handed, the two in turn, each pointing at its call's samples: a
  /// call's struct is not the last call's.
  bdsm::KeyTelemetry tel[2];
  int calls = 0;  ///< run() calls so far
  void build(int max_block) {
    bdsm::StringKeySpec spec = bdsm::default_piano_key(note, 48000.0);
    spec.max_participants = bound;
    spec.substeps = substeps;
    if (damper) spec.damper = bdsm::default_piano_damper(note);
    arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<T>::required_bytes(spec));
    key = std::make_unique<bdsm::StringKey<T>>();
    REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
    parts.string_keys = {key.get()};
    size(max_block);
  }
  /// The output and telemetry buffers, m samples each, zeroed.
  void size(int m) {
    const auto c = static_cast<std::size_t>(m);
    out.assign(c, 0.0f);
    tf.assign(kFloats * c, 0.0f);
    energy.assign(c, 0.0);
    balance.assign(c, 0.0);
  }
  void events(std::int64_t k) {
    const bool d = damper;
    if ((k == 0 || k == 1920) && d) REQUIRE(key->damper().lift_now(0) == bdsm::Status::ok);
    if (k == 0) REQUIRE(key->strike_velocity(100.0));
    if (k == 1920) REQUIRE(key->strike_velocity(60.0));
    if (!d) return;
    if (k >= 960 && k <= 1280 && (k - 960) % bdsm::kControlPeriod == 0) {
      const double x = static_cast<double>(k - 960) / 320.0;
      (void)key->damper().set_engagement(0, x * x * (3.0 - 2.0 * x));
    }
    if (k == 1600) (void)key->damper().set_engagement(0, 0.5);
    if (k == 2400) (void)key->damper().set_engagement(0, 1.0);
  }
  [[nodiscard]] bool event_at(std::int64_t k) const {
    if (k == 0 || k == 1920) return true;
    return damper &&
           ((k >= 960 && k <= 1280 && (k - 960) % bdsm::kControlPeriod == 0) || k == 1600 || k == 2400);
  }
  /// One process() call of n samples, observed by obs (nullable), writing from sample `at` of the
  /// buffers: with `buffers`, the output and (with `telemetry`) every telemetry output; without, none.
  template <bool Audit, class Obs>
  void run(int n, bool buffers, Obs* obs, int at = 0, bool telemetry = true) {
    const std::size_t m = out.size();
    float* f = tf.data() + at;
    bdsm::KeyTelemetry& t = tel[calls++ % 2];
    t = bdsm::KeyTelemetry{f,         f + m,     f + 2 * m,          f + 3 * m,          f + 4 * m,
                           f + 5 * m, f + 6 * m, energy.data() + at, balance.data() + at};
    if (buffers)
      key->template process<Audit>(out.data() + at, n, telemetry ? &t : nullptr, obs);
    else
      key->template process<Audit>(nullptr, n, nullptr, obs);
  }
  [[nodiscard]] bool same_outputs(const StringKeyPart& o, int n) const {
    const auto c = static_cast<std::size_t>(n);
    bool ok = same_floats(out, o.out, c) && same_doubles(energy, o.energy, c) &&
              same_doubles(balance, o.balance, c);
    const std::size_t m = out.size();
    for (std::size_t j = 0; j < kFloats; ++j)
      ok = ok && same_floats(std::span<const float>(tf).subspan(j * m),
                             std::span<const float>(o.tf).subspan(j * m), c);
    return ok;
  }
  [[nodiscard]] float out_at(int k, int /*j*/) const { return out[static_cast<std::size_t>(k)]; }
  [[nodiscard]] int keys() const { return 1; }
  [[nodiscard]] bool caught(int /*key*/) const { return bdsm::ClusterTestAccess::caught(*key); }
  [[nodiscard]] double max_balance_error() const { return key->max_balance_error(); }
  bdsm::StringKey<T>& assembly() { return *key; }
};

/// A BridgeKey of MIDI 60 (default_bridge_key: the board stand-in, its 32 high-band elements, the FDN
/// tail and two mics), every telemetry output recorded (the elements' drive into a buffer, rewound
/// before every call), struck at velocity 100 at 0 and at 60 at 1,200, after the first throw's catch.
/// With `note` and `substeps`, another key, its hammer side sub-stepped in its fast cluster, where the
/// catch and the force telemetry read the contacts. `bare`, the proxy's other paths: the stand-in without
/// its volume weights, so that the proxy is the segment's vertical velocity, and no FDN, the elements'
/// drive still recorded.
/// With `proxy`, the volume-velocity output instead of the mics, and the radiation recorded on every
/// other call only, so that the radiation's carry is primed after calls that skipped it (ready_radiation).
/// Its run() without buffers writes no output but the same telemetry: what a call computes follows
/// its telemetry (the radiation, the volume velocity), and the parts must compute alike. Without
/// telemetry it records none (the job lockstep's calls, both twins alike).
template <class T>
struct BridgeKeyPart {
  static constexpr int kWidth = bdsm::BridgeKey<T>::kObserved;
  static constexpr int kChannels = 2;
  static constexpr int kFloats = 8;   ///< vertical, horizontal, volume, force, radiation 0-1, fdn 0-1
  static constexpr int kDoubles = 4;  ///< energy, balance_error, high_band, fdn_energy
  static constexpr int kMaxDrive = 64;
  bool proxy = false;
  bool bare = false;           ///< the proxy on a board without volume weights, without the FDN
  bool given = false;          ///< on a board's description (as `bare`), not on the key's own stand-in
  bool fdn = true;             ///< with the FDN tail (BridgeKeySpec::fdn), where not `bare`
  bool elements = true;        ///< with the board's high-band elements (without them no FDN either)
  int note = 60;               ///< the key's MIDI note
  int substeps = 0;            ///< its sub-steps K (its key spec's): 0, at the host rate
  int bound = 1;               ///< the key's participant bound (its key spec's max_participants)
  bdsm::BoardRanges ranges{};  ///< its board's split in its jobs (BridgeKeySpec::board_ranges)
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::BridgeKey<T>> key;
  bdsm::FdnDriveBuffer drive;
  int channels = 0;
  int calls = 0;
  bdsm::t21::Parts<T> parts;
  std::vector<float> out0, out1, tf, frames;  ///< the channels, the float telemetry, the drive frames
  std::vector<double> td;                     ///< the double telemetry
  /// The telemetry the calls are handed, the two in turn, each pointing at its call's samples: a
  /// call's struct is not the last call's.
  bdsm::BridgeKeyTelemetry tel[2];
  /// The key built, its drive buffer for calls of up to max_block samples, its buffers max_block
  /// samples long. A part built before is built again as it now stands: the same key, initialized again
  /// on its arena, reset, so that its new parts are carved over its last ones (the first build's arena
  /// has `room` bytes at least).
  void build(int max_block, std::size_t room = 0) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, 48000.0);
    spec.key.substeps = substeps;
    spec.key.max_participants = bound;
    spec.board_ranges = ranges;
    if (proxy || bare) spec.output = bdsm::BridgeKeyOutput::volume_velocity;
    spec.fdn = fdn && !bare;
    spec.high_band = elements;
    const bool described = given || bare;
    // The stand-in, built here so that its description can lose its weights; init() copies what it keeps.
    const bdsm::BoardStandinSpec ss = bdsm::default_board_standin();
    bdsm::HeapArena board_arena(bdsm::StandinBoard::required_bytes(ss));
    bdsm::StandinBoard board;
    REQUIRE(board.init(board_arena, ss) == bdsm::Status::ok);
    bdsm::BoardDescription d = board.description();
    if (bare) d.volume_m2 = {};
    const std::size_t bytes =
        described ? bdsm::BridgeKey<T>::required_bytes(spec, d) : bdsm::BridgeKey<T>::required_bytes(spec);
    REQUIRE(bytes > 0);
    if (key == nullptr) {
      arena = std::make_unique<bdsm::HeapArena>(
          std::max(room, bytes + bdsm::FdnDriveBuffer::required_bytes(kMaxDrive, max_block)));
      key = std::make_unique<bdsm::BridgeKey<T>>();
    } else {
      key->cluster().quiesce();  // before its arena is reset (Cluster::init); init() then unbinds it
      arena->reset();
    }
    REQUIRE((described ? key->init(*arena, spec, d) : key->init(*arena, spec)) == bdsm::Status::ok);
    REQUIRE(key->bridge().volume_velocity_available() == !bare);
    // The network and the stand-in this init() made, or none: a former init()'s dropped, so that no call on
    // them reaches the memory they lay in (energy() and clear() of a key at rest change nothing) or shows
    // what it last did.
    REQUIRE(key->tail().ready() == (spec.fdn && elements));
    REQUIRE(key->standin().ready() == !described);
    REQUIRE((key->standin().standin().modes > 0) == !described);
    REQUIRE(key->tail().energy() == 0.0);
    REQUIRE(key->tail().network().energy() == 0.0);
    REQUIRE((key->tail().network().capacity() > 0) == (spec.fdn && elements));
    REQUIRE((key->tail().out(0) == 0.0 && key->tail().out(1) == 0.0));
    REQUIRE(key->tail().last_audit().gross == 0.0);
    key->tail().clear();
    channels = key->bridge().high_band_elements();
    REQUIRE((channels > 0) == elements);
    REQUIRE(channels <= kMaxDrive);
    if (elements) REQUIRE(drive.init(*arena, channels, max_block) == bdsm::Status::ok);
    parts.bridge_keys = {key.get()};
    size(max_block);
  }
  /// The output, telemetry and frame buffers, m samples each, zeroed.
  void size(int m) {
    const auto c = static_cast<std::size_t>(m);
    out0.assign(c, 0.0f);
    out1.assign(c, 0.0f);
    tf.assign(kFloats * c, 0.0f);
    td.assign(kDoubles * c, 0.0);
    frames.assign(static_cast<std::size_t>(channels) * c, 0.0f);
  }
  void events(std::int64_t k) {
    if (k == 0) REQUIRE(key->strike_velocity(100.0));
    if (k == 1200) REQUIRE(key->strike_velocity(60.0));
  }
  [[nodiscard]] bool event_at(std::int64_t k) const { return k == 0 || k == 1200; }
  /// One process() call of n samples, observed by obs (nullable), writing from sample `at` of the
  /// buffers: the channels with `buffers` (none without), and with `telemetry` every telemetry output
  /// and, of a key with elements, the drive (copied into frames), else no telemetry.
  template <bool Audit, class Obs>
  void run(int n, bool buffers, Obs* obs, int at = 0, bool telemetry = true) {
    const std::size_t m = out0.size();
    float* f = tf.data() + at;
    double* d = td.data() + at;
    bdsm::BridgeKeyTelemetry& t = tel[calls % 2];
    t = bdsm::BridgeKeyTelemetry{};
    t.vertical = f;
    t.horizontal = f + m;
    t.volume = f + 2 * m;
    t.force = f + 3 * m;
    t.radiation[0] = f + 4 * m;
    t.radiation[1] = f + 5 * m;
    t.fdn[0] = f + 6 * m;
    t.fdn[1] = f + 7 * m;
    t.energy = d;
    t.balance_error = d + m;
    t.high_band = d + 2 * m;
    t.fdn_energy = d + 3 * m;
    if (elements) {
      t.drive = &drive;
      drive.rewind();
    }
    if ((proxy || bare) && calls % 2 == 1) t.radiation[0] = t.radiation[1] = nullptr;
    key->template process<Audit>(buffers ? out0.data() + at : nullptr, buffers ? out1.data() + at : nullptr,
                                 n, telemetry ? &t : nullptr, obs);
    if (elements) REQUIRE(drive.frames_written() == (telemetry ? n : 0));
    if (telemetry)
      for (int i = 0; i < n; ++i)
        for (int ch = 0; ch < channels; ++ch)
          frames[static_cast<std::size_t>((at + i) * channels + ch)] = drive.at(i, ch);
    ++calls;
  }
  [[nodiscard]] bool same_outputs(const BridgeKeyPart& o, int n) const {
    const auto c = static_cast<std::size_t>(n);
    const std::size_t m = out0.size();
    bool ok = same_floats(out0, o.out0, c) && same_floats(out1, o.out1, c) &&
              same_floats(frames, o.frames, c * static_cast<std::size_t>(channels));
    for (std::size_t j = 0; j < kFloats; ++j)
      ok = ok && same_floats(std::span<const float>(tf).subspan(j * m),
                             std::span<const float>(o.tf).subspan(j * m), c);
    for (std::size_t j = 0; j < kDoubles; ++j)
      ok = ok && same_doubles(std::span<const double>(td).subspan(j * m),
                              std::span<const double>(o.td).subspan(j * m), c);
    return ok;
  }
  [[nodiscard]] float out_at(int k, int j) const {
    return (j == 0 ? out0 : out1)[static_cast<std::size_t>(k)];
  }
  [[nodiscard]] int keys() const { return 1; }
  [[nodiscard]] bool caught(int /*key*/) const { return bdsm::ClusterTestAccess::caught(*key); }
  [[nodiscard]] double max_balance_error() const { return key->max_balance_error(); }
  bdsm::BridgeKey<T>& assembly() { return *key; }
};

// ---------------------------------------------------------------------------------------------------
// Through jobs
// ---------------------------------------------------------------------------------------------------

/// What one job lockstep covered.
struct JobCovered {
  int calls = 0;
  int audited = 0;
  int catches = 0;          ///< hammers caught inside the compared calls
  int multi_job_calls = 0;  ///< calls that crossed a tick: two jobs or more
  int max_cap = 0;
  int most_behind = 0;  ///< b's observers': the most samples stepped and not yet ended as one ended
};

/// The job lockstep (the file comment) of two parts built alike: a processed serially, b through jobs
/// on ex (bound by the caller), both handed the same buffers' places and observers. Calls of 1 ..
/// max_block samples (cut at the parts' events), audited at random, b's participant cap drawn from 1
/// .. max_cap per call (set_job_participants), each b call inside an executor block of its own, for
/// `samples` samples. Each call writes somewhere new, as a renderer hands its successive blocks: from
/// its first sample k of the parts' buffers (sized to `samples` here, zeroed), its telemetry struct not
/// the last call's; and each part has two observers, the call handing on the first, the second or
/// none in turn; every fifth call has no output buffer (unless it has no observer either, so that
/// every call's outputs show, written or observed) and every seventh no telemetry. So hooks that kept
/// a former call's buffers, telemetry or observer would write where this call does not, or tell an
/// observer it was not handed. After every call: the outputs and telemetry so far (every sample
/// before k + n), each observer's samples (the one handed on: n, with the twin's doubles; the other:
/// none), the records (T21's) and the balance errors, on bit patterns; b's call ran through jobs (its
/// last job status ok), its last job as its plan has it (no fault: a phase the protocol refused would run
/// on the driver, with the same bits). `tick` feeds a watchdog.
template <class T, class Part, class Tick>
JobCovered job_lockstep(Part& a, Part& b, bdsm::rt::Executor& ex, int max_cap, std::int64_t samples,
                        int max_block, std::uint64_t seed, Tick&& tick) {
  const bdsm::t21::Recorder<T> ra(a.parts), rb(b.parts);
  REQUIRE(ra.same_layouts(rb));
  REQUIRE(b.assembly().executor_bound());
  a.size(static_cast<int>(samples));
  b.size(static_cast<int>(samples));
  NotingObserver oa[2], ob[2];  // each twin's two observers
  for (int i = 0; i < 2; ++i) {
    oa[i].width = ob[i].width = Part::kWidth;
    ob[i].deferred = outputs_deferred(std::as_const(b.assembly()));
  }
  std::mt19937_64 rng(seed);
  JobCovered cov;
  std::vector<char> was(static_cast<std::size_t>(a.keys()), 0);
  static std::uint64_t block = 0;
  std::int64_t k = 0;
  while (k < samples) {
    tick();
    REQUIRE(a.assembly().cluster().sample_time() == b.assembly().cluster().sample_time());
    a.events(k);
    b.events(k);
    for (int key = 0; key < a.keys(); ++key) was[static_cast<std::size_t>(key)] = a.caught(key) ? 1 : 0;
    int n = 1 + static_cast<int>(rng() % static_cast<unsigned>(max_block));
    for (int i = 1; i < n; ++i)
      if (a.event_at(k + i)) {
        n = i;
        break;
      }
    n = static_cast<int>(std::min<std::int64_t>(n, samples - k));
    const bool audit = (rng() & 1U) != 0;
    const int cap = 1 + static_cast<int>(rng() % static_cast<unsigned>(max_cap));
    REQUIRE(b.assembly().set_job_participants(cap) == bdsm::Status::ok);
    const bool multi = n > bdsm::samples_to_tick(b.assembly().cluster().sample_time());
    // What this call is handed (the comment above): where it writes, which observer, which buffers.
    const int at = static_cast<int>(k);
    const int pick = cov.calls % 3;                        // the observer handed on: 0, 1, or none (2)
    const bool buffers = pick == 2 || cov.calls % 5 != 4;  // none on an observed fifth call
    const bool telemetry = cov.calls % 7 != 6;
    for (int i = 0; i < 2; ++i) {
      oa[i].start(audit, n);
      ob[i].start(audit, n);
    }
    NotingObserver* const pa = pick < 2 ? &oa[pick] : nullptr;
    NotingObserver* const pb = pick < 2 ? &ob[pick] : nullptr;
    REQUIRE(ex.begin_block(++block, cap) == bdsm::Status::ok);
    if (audit) {
      a.template run<true>(n, buffers, pa, at, telemetry);
      b.template run<true>(n, buffers, pb, at, telemetry);
    } else {
      a.template run<false>(n, buffers, pa, at, telemetry);
      b.template run<false>(n, buffers, pb, at, telemetry);
    }
    ex.end_block();
    INFO("call at " << k << ", " << n << " samples, audit " << audit << ", cap " << cap << ", observer "
                    << pick << ", buffers " << buffers << ", telemetry " << telemetry);
    REQUIRE(b.assembly().last_job_status() == bdsm::Status::ok);
    REQUIRE(b.assembly().cluster().last_job_fault() == bdsm::Status::ok);
    for (int i = 0; i < 2; ++i) {
      INFO("observer " << i);
      const int seen = i == pick ? n : 0;  // the one handed on sees the call's samples, the other none
      REQUIRE(oa[i].fault == nullptr);
      REQUIRE(ob[i].fault == nullptr);
      REQUIRE(oa[i].ended == seen);
      REQUIRE(ob[i].begun == seen);
      REQUIRE(ob[i].steps == seen);
      REQUIRE(ob[i].ended == seen);
      REQUIRE(oa[i].used == ob[i].used);
      REQUIRE(same_doubles(oa[i].buf, ob[i].buf, oa[i].used));
    }
    REQUIRE(a.same_outputs(b, at + n));  // every sample so far: nothing written where it should not be
    const std::string diff = compare_records(ra, rb, k + n - 1, audit);
    INFO(diff);
    REQUIRE(diff.empty());
    REQUIRE(std::bit_cast<std::uint64_t>(a.max_balance_error()) ==
            std::bit_cast<std::uint64_t>(b.max_balance_error()));
    for (int key = 0; key < a.keys(); ++key)
      cov.catches += was[static_cast<std::size_t>(key)] == 0 && a.caught(key) ? 1 : 0;
    ++cov.calls;
    cov.audited += audit ? 1 : 0;
    cov.multi_job_calls += multi ? 1 : 0;
    cov.max_cap = std::max(cov.max_cap, cap);
    cov.most_behind = std::max({cov.most_behind, ob[0].most_behind, ob[1].most_behind});
    k += n;
  }
  return cov;
}

/// The job lockstep of one assembly kind through executor ex with wait policy Wait (b bound with it),
/// caps up to max_cap; the parts, with a participant bound of 8 unless `make` sets another, set up by
/// `make` before they are built. Checks the coverage every run must have: calls crossing ticks, audited
/// calls, `throws` catches, and more than six calls (so that each thing job_lockstep varies per call
/// varies); and a BridgeKey's outputs trailing its cluster exactly when its bound is above 1.
template <class T, class Part, class Wait, class Make, class Tick>
void job_run(bdsm::rt::Executor& ex, int max_cap, std::int64_t samples, std::uint64_t seed, int throws,
             Make&& make, Tick&& tick) {
  Part a, b;
  a.bound = b.bound = 8;
  make(a);
  make(b);
  a.build(97);
  b.build(97);
  CHECK_FALSE(outputs_deferred(std::as_const(b.assembly())));  // unbound
  REQUIRE(b.assembly().template bind_executor<Wait>(ex) == bdsm::Status::ok);
  constexpr bool kBridgeKey = std::is_same_v<Part, BridgeKeyPart<T>>;
  if constexpr (requires { b.ranges; }) {  // the board's split, as asked
    const bdsm::ClusterPlan& p = b.assembly().cluster().job_plan();
    REQUIRE(p.mode_ranges() == (b.ranges.whole() ? 0 : b.ranges.modes));
    REQUIRE(p.port_ranges() == (b.ranges.whole() ? 0 : b.ranges.ports));
  }
  CHECK(outputs_deferred(std::as_const(b.assembly())) == (kBridgeKey && b.bound > 1));
  const JobCovered cov = job_lockstep<T>(a, b, ex, max_cap, samples, 97, seed, tick);
  CHECK((cov.most_behind > 1) == (kBridgeKey && b.bound > 1));
  CHECK(cov.calls > 6);
  CHECK(cov.audited > 5);
  CHECK(cov.multi_job_calls > 5);
  CHECK(cov.catches == throws);
  if (max_cap > 1) CHECK(cov.max_cap == max_cap);
}

}  // namespace

// Claim: KeyChord::process with an observer writes the float outputs it writes without one, bit for
// bit, and leaves every state the same (the observer changes nothing, nor does the output computed for
// an observer where out is null); the observer sees begin_sample and end_sample at every sample, in
// order, with the call's sample index and Audit, and end_sample's one value is the output in double
// whose cast process() writes. Method: observer_lockstep() of three chords over 2,400 samples (every
// key struck, two struck again, the hammers caught) in blocks of 1-97 samples, audited at random; after
// every block the outputs and the observer's values compared on bit patterns, and the three chords'
// records (T21's) compared. Exact bits, no tolerance.
TEMPLATE_TEST_CASE(
    "KeyChord: the observer sees each output in double, the bits process() casts, and changes nothing",
    "[assembly][observer]", float, double) {
  ChordPart<TestType> a, b, c;
  a.build(97);
  b.build(97);
  c.build(97);
  const Covered cov = observer_lockstep<TestType>(a, b, c, 2400, 97, 97);
  CHECK(cov.audited > 10);
  // The catch ran inside the compared blocks: every throw (three strikes, two restrikes) was caught.
  CHECK(cov.catches == 5);
}

// Claim: the same of StringKey::process, its telemetry included (every KeyTelemetry output, the
// balance error of audited samples): at the host rate without a damper (MIDI 60, unison 3: the M2 key),
// and sub-stepped at K = 2 with the piano table's damper through T21's damped-key cycle (the note-on
// lift, the ramp committed at ticks, half pedal, the restrike, the damper down). Method:
// observer_lockstep() over 2,880 samples in blocks of 1-97, audited at random; both throws caught.
TEMPLATE_TEST_CASE(
    "StringKey: the observer sees each output in double, the bits process() casts, and changes nothing",
    "[assembly][observer]", float, double) {
  for (const bool sub : {false, true}) {
    INFO("sub-stepped and damped " << sub);
    StringKeyPart<TestType> a, b, c;
    for (StringKeyPart<TestType>* p : {&a, &b, &c}) {
      p->note = sub ? 84 : 60;
      p->substeps = sub ? 2 : 0;
      p->damper = sub;
      p->build(97);
    }
    const Covered cov = observer_lockstep<TestType>(a, b, c, 2880, 97, 31U + (sub ? 1U : 0U));
    CHECK(cov.audited > 10);
    CHECK(cov.catches == 2);
  }
}

// Claim: the same of BridgeKey::process, its FDN, mics and telemetry included (every
// BridgeKeyTelemetry output, the elements' drive frames), and the observer's seven values per sample
// (the two channels before their cast, each mic's radiation and FDN part, the volume velocity: the
// output path's double intermediates) bit for bit across the three keys: with the mics output, and
// with the volume-velocity proxy whose radiation is recorded on every other call (the carry primed
// after calls that skipped it). Method: observer_lockstep() over 2,400 samples in blocks of 1-97,
// audited at random; both throws caught.
TEMPLATE_TEST_CASE(
    "BridgeKey: the observer sees each output in double, the bits process() casts, and changes nothing",
    "[assembly][observer]", float, double) {
  for (const bool proxy : {false, true}) {
    INFO("proxy " << proxy);
    BridgeKeyPart<TestType> a, b, c;
    for (BridgeKeyPart<TestType>* p : {&a, &b, &c}) {
      p->proxy = proxy;
      p->build(97);
    }
    const Covered cov = observer_lockstep<TestType>(a, b, c, 2400, 97, 53U + (proxy ? 1U : 0U));
    CHECK(cov.audited > 10);
    CHECK(cov.catches == 2);
  }
}

// Claim: an assembly's process() through jobs gives the serial process()'s bits: every output, every
// telemetry value (BridgeKey's drive frames too), every state T21's records show (the catch flags, the
// balance's carry and the radiation's carry included), the balance error, and every double the observer
// sees (through the hooks' SampleObserverRef against the serial loop's direct calls), after every call;
// for a KeyChord with a host-rate and two sub-stepped keys, a StringKey at the host rate and one
// sub-stepped and damped through T21's damped-key cycle, and a BridgeKey with its FDN and mics, with
// the proxy, with the proxy on a board without volume weights and no FDN, and sub-stepped (MIDI 100, K =
// 2). Calls of 1-97 samples cross ticks (two or more jobs), with a
// random cap per call, each call writing where a renderer's next block would (from its first sample of
// buffers as long as the run), handed the first observer, the second or none in turn, an observed fifth call
// without an output buffer and every seventh without telemetry: the bits are the serial call's whatever a
// call is handed, and nothing is written where a call did not ask. Through the serial executor with
// SerialSync and with SpinWait (P = 1), and one of 8 whose workers never come (caps 1-8: participant 0
// runs every unit in each cap's preferred order). The BridgeKeys at a participant bound of 8, their outputs
// trailing their cluster (the trailing output unit); and on the serial executor, all but the one without
// volume weights at a bound of 1 too (the sub-stepped one with SerialSync only), their outputs after each
// sample. With SpinWait the chord's board split 5 x 7 beside its groups, and the mics' key's 4 x 5, its
// elements' drives captured from the split board. Method: job_lockstep(), float and double. Exact bits, no
// tolerance.
TEMPLATE_TEST_CASE("the assemblies through jobs give the serial process()'s bits, serial executors",
                   "[assembly][job]", float, double) {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  const auto none = [] {};
  const auto chord = [](ChordPart<TestType>&) {};
  const auto split_chord = [](ChordPart<TestType>& p) { p.ranges = {5, 7}; };
  const auto m2 = [](StringKeyPart<TestType>&) {};
  const auto damped = [](StringKeyPart<TestType>& p) {
    p.note = 84;
    p.substeps = 2;
    p.damper = true;
  };
  const auto mics = [](BridgeKeyPart<TestType>&) {};
  const auto split_mics = [](BridgeKeyPart<TestType>& p) { p.ranges = {4, 5}; };
  const auto proxy = [](BridgeKeyPart<TestType>& p) { p.proxy = true; };
  const auto mics_1 = [](BridgeKeyPart<TestType>& p) { p.bound = 1; };
  const auto proxy_1 = [](BridgeKeyPart<TestType>& p) {
    p.proxy = true;
    p.bound = 1;
  };
  const auto bare = [](BridgeKeyPart<TestType>& p) { p.bare = true; };
  const auto top = [](BridgeKeyPart<TestType>& p) {
    p.note = 100;
    p.substeps = 2;
  };
  const auto top_1 = [](BridgeKeyPart<TestType>& p) {
    p.note = 100;
    p.substeps = 2;
    p.bound = 1;
  };
  for (int mode = 0; mode < 3; ++mode) {
    INFO("mode " << mode);
    bdsm::rt::SerialExecutor serial;  // before the parts, which quiesce it as they go
    bdsmtest::job::LoneExecutor lone(8);
    bdsm::rt::Executor& ex = mode == 2 ? static_cast<bdsm::rt::Executor&>(lone) : serial;
    const int cap = mode == 2 ? 8 : 1;
    const std::uint64_t seed = 900U + static_cast<std::uint64_t>(mode);
    if (mode == 0) {
      job_run<TestType, ChordPart<TestType>, SerialSync>(ex, cap, 2400, seed, 5, chord, none);
      job_run<TestType, StringKeyPart<TestType>, SerialSync>(ex, cap, 2880, seed + 10, 2, m2, none);
      job_run<TestType, StringKeyPart<TestType>, SerialSync>(ex, cap, 2880, seed + 20, 2, damped, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 30, 2, mics, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 40, 2, proxy, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 50, 2, mics_1, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 60, 2, proxy_1, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 70, 2, top, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 80, 2, top_1, none);
      job_run<TestType, BridgeKeyPart<TestType>, SerialSync>(ex, cap, 2400, seed + 90, 2, bare, none);
    } else {
      job_run<TestType, ChordPart<TestType>, SpinWait>(ex, cap, 2400, seed, 5, split_chord, none);
      job_run<TestType, StringKeyPart<TestType>, SpinWait>(ex, cap, 2880, seed + 10, 2, m2, none);
      job_run<TestType, StringKeyPart<TestType>, SpinWait>(ex, cap, 2880, seed + 20, 2, damped, none);
      job_run<TestType, BridgeKeyPart<TestType>, SpinWait>(ex, cap, 2400, seed + 30, 2, split_mics, none);
      job_run<TestType, BridgeKeyPart<TestType>, SpinWait>(ex, cap, 2400, seed + 40, 2, proxy, none);
      job_run<TestType, BridgeKeyPart<TestType>, SpinWait>(ex, cap, 2400, seed + 70, 2, top, none);
      job_run<TestType, BridgeKeyPart<TestType>, SpinWait>(ex, cap, 2400, seed + 90, 2, bare, none);
      if (mode == 1) {
        job_run<TestType, BridgeKeyPart<TestType>, SpinWait>(ex, cap, 2400, seed + 50, 2, mics_1, none);
        job_run<TestType, BridgeKeyPart<TestType>, SpinWait>(ex, cap, 2400, seed + 60, 2, proxy_1, none);
      }
    }
  }
}

// Claim: the same with the test pool's threads (participants 1 .. P - 1 claiming the cluster's units
// beside the caller, which runs the driver and the assemblies' hooks), the hooked spin policy and every
// seeded control on (workers late, absent, delayed inside units and before claims, a perturbed claim
// order, the straggler), and the caller under flush-to-zero (DenormalGuard) at odd P, which the workers
// take from it: P = 2 .. bdsmtest::pool::max_spin_p() (8 at most, the twins' bound; 4 under ThreadSanitizer
// unless BDSM_P3_MAX_P says more; never above the cores), a random cap per call; and the workers ran units.
// The wired key, whose outputs trail its cluster, also, at P = 2 and 3, with every worker held until the
// caller has left the job (caller_first: the caller takes the trailing unit itself, so it never waits on a
// worker that has not come). The chord's board split 4 x 5 at even P, the wired key's at odd P. No race
// (ThreadSanitizer, in the tsan label), no hang (the watchdog). Method: job_lockstep() on the chord (1,600
// samples: the three first throws caught, the restrikes at 1,500 and 1,530 still in flight), the
// sub-stepped damped key (2,000: the first throw caught, the restrike at 1,920 in flight), the wired
// key (1,500: the first throw caught, the restrike at 1,200 in flight) and the sub-stepped one (1,200: its
// one throw caught), per P, float and double.
TEMPLATE_TEST_CASE(
    "the assemblies through jobs give the serial process()'s bits with the test pool's threads",
    "[assembly][job][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  using W = typename Pool::Wait;
  const int max_p = std::min(8, bdsmtest::pool::max_spin_p());
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    typename Pool::Options o;
    o.workers = P - 1;
    o.controls = bdsmtest::pool::all_controls(700U + static_cast<std::uint64_t>(P));
    Pool pool(o);  // before the parts: they quiesce it as they go
    bdsmtest::Watchdog wd("the assemblies through jobs with threads",
                          [&pool](std::FILE* f) { pool.dump(f); });
    const auto tick = [&wd] { wd.tick(); };
    std::optional<bdsm::DenormalGuard> ftz;  // the caller's floating-point control, which the workers copy
    if (P % 2 == 1) ftz.emplace();
    const std::uint64_t seed = 1000U + 100U * static_cast<std::uint64_t>(P);
    const bdsm::BoardRanges whole{};
    const bdsm::BoardRanges split{4, 5};
    job_run<TestType, ChordPart<TestType>, W>(
        pool, P, 1600, seed, 3, [&](ChordPart<TestType>& p) { p.ranges = P % 2 == 0 ? split : whole; }, tick);
    job_run<TestType, StringKeyPart<TestType>, W>(
        pool, P, 2000, seed + 10, 1,
        [](StringKeyPart<TestType>& p) {
          p.note = 84;
          p.substeps = 2;
          p.damper = true;
        },
        tick);
    job_run<TestType, BridgeKeyPart<TestType>, W>(
        pool, P, 1500, seed + 20, 1,
        [&](BridgeKeyPart<TestType>& p) { p.ranges = P % 2 == 0 ? whole : split; }, tick);
    job_run<TestType, BridgeKeyPart<TestType>, W>(
        pool, P, 1200, seed + 40, 1,
        [](BridgeKeyPart<TestType>& p) {
          p.note = 100;
          p.substeps = 2;
        },
        tick);
    if (P <= 3) {
      typename Pool::Options of;
      of.workers = P - 1;
      of.controls = bdsmtest::pool::all_controls(750U + static_cast<std::uint64_t>(P),
                                                 bdsmtest::pool::Serialize::caller_first);
      Pool first(of);
      bdsmtest::Watchdog wf("the wired key, the caller first", [&first](std::FILE* f) { first.dump(f); });
      job_run<TestType, BridgeKeyPart<TestType>, W>(
          first, P, 1500, seed + 30, 1, [](BridgeKeyPart<TestType>&) {}, [&wf] { wf.tick(); });
    }
    pool.quiesce();
    std::uint64_t units = 0;
    for (int w = 1; w < P; ++w) units += pool.counts(w).units.load(std::memory_order_relaxed);
    WARN("assemblies through jobs with threads, P " << P << ": worker units " << units);
    CHECK(units > 0);
  }
}

// Claim: an assembly's binding refuses as documented, changing nothing, and process() runs through
// jobs exactly when the assembly's own hooks are bound: bind_executor refuses a key that is not ready
// (not_ready), an executor above the key's participant bound and SerialSync on more than one
// participant (invalid_argument); set_job_participants refuses unbound (not_ready) and a cap outside
// 1 .. the executor's maximum (invalid_argument); a call spanning ticks runs one job per stretch
// between ticks; a call outside the executor's block has its first job refused (not_ready, kept in
// last_job_status()) and runs serially with the serial twin's bits; unbind_executor and init() leave
// process() serial, and binding again works; a cluster bound directly (Cluster::bind_executor, other
// hooks) leaves process() serial (no job runs). Method: a StringKey (and a KeyChord for the direct
// binding) against a serial twin, compared by T21's records and their outputs, the jobs counted through
// the serial executor's generation.
TEMPLATE_TEST_CASE(
    "binding an assembly: refusals, unbinding, init(), a call outside a block, the participants",
    "[assembly][job][bind]", float, double) {
  using bdsm::rt::SerialSync;
  using bdsm::rt::SpinWait;
  bdsm::rt::SerialExecutor serial;  // before the keys, which quiesce it as they go
  bdsmtest::job::LoneExecutor lone(4);
  bdsmtest::job::LoneExecutor big(9);
  bdsm::NoSampleObserver* const none = nullptr;
  // Not ready: a key never built.
  {
    bdsm::StringKey<TestType> idle;
    CHECK(idle.template bind_executor<SerialSync>(serial) == bdsm::Status::not_ready);
    CHECK_FALSE(idle.executor_bound());
    CHECK(idle.set_job_participants(1) == bdsm::Status::not_ready);
  }
  StringKeyPart<TestType> a, b;
  a.bound = b.bound = 4;
  a.build(97);
  b.build(97);
  // Refusals: above the bound; SerialSync on four participants. Nothing bound.
  CHECK(b.key->template bind_executor<SpinWait>(big) == bdsm::Status::invalid_argument);
  CHECK(b.key->template bind_executor<SerialSync>(lone) == bdsm::Status::invalid_argument);
  CHECK_FALSE(b.key->executor_bound());
  CHECK(b.key->set_job_participants(1) == bdsm::Status::not_ready);
  // The cap: bound to four participants, 1-4 taken, 0 and 5 refused, the cap unchanged.
  REQUIRE(b.key->template bind_executor<SpinWait>(lone) == bdsm::Status::ok);
  CHECK(b.key->executor_bound());
  CHECK(b.key->job_participants() == 4);
  CHECK(b.key->set_job_participants(0) == bdsm::Status::invalid_argument);
  CHECK(b.key->set_job_participants(5) == bdsm::Status::invalid_argument);
  CHECK(b.key->job_participants() == 4);
  CHECK(b.key->set_job_participants(3) == bdsm::Status::ok);
  CHECK(b.key->job_participants() == 3);
  // Bound again, to the serial executor with SerialSync: the cap becomes its one participant.
  REQUIRE(b.key->template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(b.key->job_participants() == 1);
  std::int64_t k = 0;
  const auto step_both = [&](StringKeyPart<TestType>& x, StringKeyPart<TestType>& y, int n, bool in_block,
                             bool audit) {
    const bdsm::t21::Recorder<TestType> rx(x.parts), ry(y.parts);
    if (audit)
      x.template run<true>(n, true, none);
    else
      x.template run<false>(n, true, none);
    if (in_block) REQUIRE(serial.begin_block(static_cast<std::uint64_t>(k) + 1, 1) == bdsm::Status::ok);
    if (audit)
      y.template run<true>(n, true, none);
    else
      y.template run<false>(n, true, none);
    if (in_block) serial.end_block();
    REQUIRE(x.same_outputs(y, n));
    k += n;
    const std::string diff = compare_records(rx, ry, k - 1, audit);
    INFO(diff);
    REQUIRE(diff.empty());
  };
  a.events(0);
  b.events(0);
  // From sample 0, 75 samples: jobs of 32, 32 and 11.
  std::uint64_t g = serial.generation();
  step_both(a, b, 75, true, true);
  CHECK(serial.generation() - g == 3);
  CHECK(b.key->last_job_status() == bdsm::Status::ok);
  // Outside a block: the first job refused, the call serial, the bits the same.
  g = serial.generation();
  step_both(a, b, 40, false, false);
  CHECK(serial.generation() == g);
  CHECK(b.key->last_job_status() == bdsm::Status::not_ready);
  // Inside a block again, from 115: jobs of 13 (to the tick at 128) and 7.
  g = serial.generation();
  step_both(a, b, 20, true, true);
  CHECK(serial.generation() - g == 2);
  CHECK(b.key->last_job_status() == bdsm::Status::ok);
  // Unbound: serial.
  b.key->unbind_executor();
  CHECK_FALSE(b.key->executor_bound());
  g = serial.generation();
  step_both(a, b, 30, true, false);
  CHECK(serial.generation() == g);
  // init() unbinds (the arena reset first, after a quiesce: the key's parts carved again), and binding
  // again works.
  REQUIRE(b.key->template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  serial.quiesce();
  for (StringKeyPart<TestType>* x : {&a, &b}) {
    x->arena->reset();
    REQUIRE(x->key->init(*x->arena, x->key->spec()) == bdsm::Status::ok);
  }
  CHECK_FALSE(b.key->executor_bound());
  REQUIRE(b.key->template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  k = 0;
  a.events(0);
  b.events(0);
  g = serial.generation();
  step_both(a, b, 50, true, true);
  CHECK(serial.generation() - g == 2);
  // A cluster bound with other hooks (the chord's cluster bound directly): the chord's process() stays
  // serial, and no job runs.
  ChordPart<TestType> c, d;
  c.build(97);
  d.build(97);
  REQUIRE(d.chord->cluster().template bind_executor<SerialSync>(serial) == bdsm::Status::ok);
  CHECK(d.chord->cluster().executor_bound());
  CHECK_FALSE(d.chord->executor_bound());
  c.events(0);
  d.events(0);
  c.template run<false>(64, true, none);
  REQUIRE(serial.begin_block(8888, 1) == bdsm::Status::ok);
  g = serial.generation();
  d.template run<false>(64, true, none);
  serial.end_block();
  CHECK(serial.generation() == g);
  CHECK(c.same_outputs(d, 64));
}

namespace {

/// One audited process() call of n samples into `out`, its telemetry (of an assembly that has one) null.
template <class A>
void one_call(A& a, float* out, int n, NotingObserver& obs) {
  if constexpr (requires { a.template process<true>(out, n, nullptr, &obs); })
    a.template process<true>(out, n, nullptr, &obs);
  else
    a.template process<true>(out, n, &obs);
}

/// The stored energy of a's network (a BridgeKey's fdn_energy()); 1 for an assembly that has none.
template <class A>
double fdn_energy_of(const A& a) {
  if constexpr (requires { a.fdn_energy(); })
    return a.fdn_energy();
  else
    return 1.0;
}

/// An assembly that is not ready(): silence over whatever the buffer held, no observer's call, no energy, no
/// executor, and none taken.
template <class A>
void check_idle(A& a) {
  constexpr int kSamples = 40;  // past a control tick
  CHECK_FALSE(a.ready());
  CHECK(a.energy() == 0.0);
  if constexpr (requires { a.fdn_energy(); }) CHECK(a.fdn_energy() == 0.0);
  CHECK_FALSE(a.executor_bound());
  CHECK_FALSE(a.cluster().executor_bound());
  CHECK(a.job_participants() == 1);
  CHECK(a.last_job_status() == bdsm::Status::ok);
  NotingObserver obs;
  obs.start(true, kSamples);
  std::vector<float> out(kSamples, 1.0f);
  one_call(a, out.data(), kSamples, obs);
  CHECK(std::all_of(out.begin(), out.end(), [](float x) { return same_float(0.0, x); }));
  CHECK(obs.begun + obs.steps + obs.ended == 0);
  bdsmtest::job::LoneExecutor lone(1);
  CHECK(a.template bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::not_ready);
}

/// Which init() check_init_leaves asks for: one that builds the assembly, one refused before it touches
/// anything, or one whose spec is refused on the board it has just generated.
enum class Ask { good, refused, refused_on_its_board };

/// What an init() leaves of assembly `a`, which init(arena, ask) initializes, returning its status, and
/// strike() strikes. Never initialized, it is check_idle(). Built, bound to `lone` (four participants),
/// struck and sounding, with a job refused (a call outside a block): a refused init() leaves it so, its cap
/// and its last refusal kept; one into an arena too small (out_of_memory), whether the build ends at its
/// first carve, further on or at its last, or, where `generates`, one refused on its generated board leaves
/// it check_idle(), even once the arena it was carved from is gone; and an init() with room builds it again,
/// and its outputs and energy have the first one's bits.
template <class A, class Init, class Strike>
void check_init_leaves(A& a, bdsmtest::job::LoneExecutor& lone, std::size_t bytes, bool generates,
                       Init&& init, Strike&& strike) {
  constexpr int kSamples = 64;
  std::unique_ptr<bdsm::HeapArena> arena;
  const auto sound = [&] {
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    REQUIRE(init(*arena, Ask::good) == bdsm::Status::ok);
    REQUIRE(a.template bind_executor<bdsm::rt::SpinWait>(lone) == bdsm::Status::ok);
    REQUIRE(strike());
    std::vector<float> out(kSamples);
    NotingObserver obs;
    obs.start(true, kSamples);
    one_call(a, out.data(), kSamples, obs);  // the first job refused, the call serial
    REQUIRE(a.last_job_status() == bdsm::Status::not_ready);
    return out;
  };
  check_idle(a);
  const std::vector<float> first = sound();
  const double e = a.energy(), fdn = fdn_energy_of(a);
  REQUIRE(e > 0.0);
  REQUIRE(fdn > 0.0);
  bdsm::HeapArena tiny(256);
  CHECK(init(tiny, Ask::refused) == bdsm::Status::invalid_argument);
  CHECK(tiny.used() == 0);
  CHECK(a.ready());
  CHECK(a.executor_bound());
  CHECK(a.job_participants() == 4);
  CHECK(a.last_job_status() == bdsm::Status::not_ready);
  CHECK(a.energy() == e);
  CHECK(fdn_energy_of(a) == fdn);
  const std::size_t used = arena->used();
  for (const std::size_t room : {std::size_t{64}, used / 4, used / 2, used - used / 4, used - 1}) {
    INFO("an arena of " << room << " bytes for a build of " << used);
    if (!a.ready()) sound();
    bdsm::HeapArena small(room);
    CHECK(init(small, Ask::good) == bdsm::Status::out_of_memory);
    arena.reset();
    check_idle(a);
  }
  if (generates) {
    sound();
    bdsm::HeapArena other(bytes);
    CHECK(init(other, Ask::refused_on_its_board) == bdsm::Status::invalid_argument);
    arena.reset();
    check_idle(a);
  }
  CHECK(same_floats(sound(), first, first.size()));
  CHECK(a.energy() == e);
  CHECK(fdn_energy_of(a) == fdn);
}

}  // namespace

// Claim: what an init() leaves, for each assembly and each overload. An assembly never initialized, and one
// whose last init() failed (an arena too small, for any part of it, or a spec refused on the board it has
// just generated), is idle: process() writes silence and calls no observer, energy() (and a BridgeKey's
// fdn_energy()) is 0, no executor is bound to it or to its cluster and none can be (not_ready), its cap and
// its last job's status are a fresh one's, and none of this reads the memory its last good init() carved,
// which may be gone. (Were a binding left, the destructor would quiesce an executor its caller may have
// freed, and an init() again would carve over memory a straggler may still read.) An init() refused before it
// touches anything (invalid_argument: a spec, a stand-in's, or a stand-in without a mode) leaves a sounding
// assembly as it was, its executor bound. An init() with room builds it again. Method: check_init_leaves();
// under AddressSanitizer a read of the arena that is gone fails the run.
TEMPLATE_TEST_CASE("an init() that fails leaves an assembly idle, a refused one leaves it as it was",
                   "[assembly][job][init]", float, double) {
  bdsmtest::job::LoneExecutor lone(4);  // before the assemblies, which quiesce it as they go
  bdsm::HeapArena board_arena(bdsm::StandinBoard::required_bytes(bdsm::default_board_standin()));
  bdsm::StandinBoard board;  // the described overloads' board
  REQUIRE(board.init(board_arena, bdsm::default_board_standin()) == bdsm::Status::ok);
  bdsm::BoardStandinSpec no_mics = bdsm::default_board_standin();  // a stand-in that validate() refuses
  no_mics.mic_count = 0;
  bdsm::BoardStandinSpec no_modes =
      bdsm::default_board_standin();  // one it takes, its band below its first mode
  no_modes.plate.max_freq_hz = 29.7;
  REQUIRE(bdsm::validate(no_modes) == bdsm::Status::ok);
  REQUIRE(bdsm::StandinBoard::required_bytes(no_modes) == 0);
  for (const int substeps : {0, 3}) {
    INFO("StringKey, " << substeps << " sub-steps");
    bdsm::StringKeySpec spec = bdsm::default_piano_key(60, 48000.0);
    spec.max_participants = 4;
    spec.substeps = substeps;
    if (substeps > 0) spec.damper = bdsm::default_piano_damper(60);  // carved after the cluster, as its group
    bdsm::StringKeySpec bad = spec;
    bad.unison = 0;
    auto key = std::make_unique<bdsm::StringKey<TestType>>();
    check_init_leaves(
        *key, lone, bdsm::StringKey<TestType>::required_bytes(spec), false,
        [&](bdsm::Arena& x, Ask ask) { return key->init(x, ask == Ask::good ? spec : bad); },
        [&] { return key->strike_velocity(100.0); });
  }
  for (const bool described : {false, true}) {
    INFO("BridgeKey, init() on " << (described ? "a board's description" : "its stand-in"));
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, 48000.0);
    spec.key.max_participants = 4;
    bdsm::BridgeKeySpec bad = spec;
    bad.key.unison = 0;
    auto key = std::make_unique<bdsm::BridgeKey<TestType>>();
    check_init_leaves(
        *key, lone, bdsm::BridgeKey<TestType>::required_bytes(spec), !described,
        [&](bdsm::Arena& x, Ask ask) {
          if (described) return key->init(x, ask == Ask::good ? spec : bad, board.description());
          if (ask == Ask::refused) {
            CHECK(key->init(x, spec, no_modes) == bdsm::Status::invalid_argument);
            return key->init(x, spec, no_mics);
          }
          return key->init(x, ask == Ask::good ? spec : bad);
        },
        [&] { return key->strike_velocity(100.0); });
  }
  for (const bool described : {false, true}) {
    INFO("KeyChord, init() on " << (described ? "a board's description" : "its stand-in"));
    bdsm::KeyChordSpec cs;
    cs.keys = 1;
    cs.key[0] = bdsm::default_piano_key(72, cs.fs);
    cs.key[0].unison = 1;
    cs.max_participants = 4;
    bdsm::KeyChordSpec bad = cs;
    bad.keys = 0;
    auto chord = std::make_unique<bdsm::KeyChord<TestType>>();
    check_init_leaves(
        *chord, lone, bdsm::KeyChord<TestType>::required_bytes(cs), !described,
        [&](bdsm::Arena& x, Ask ask) {
          if (described) return chord->init(x, ask == Ask::good ? cs : bad, board.description());
          if (ask == Ask::refused) {
            CHECK(chord->init(x, cs, no_modes) == bdsm::Status::invalid_argument);
            return chord->init(x, cs, no_mics);
          }
          return chord->init(x, ask == Ask::good ? cs : bad);
        },
        [&] { return chord->strike_velocity(0, 100.0); });
  }
}

// Claim: a BridgeKey may be initialized again, on another arena, on the description() of the stand-in it
// stands on, and once more on the same copy of that description, as after an init() that ran out of memory:
// the stand-in goes with the first, but what a description views in it stays, its note map above all, which
// gives the key its segment. The key then has the bits of a fresh key on the same board. Method: three keys
// whose segments differ, each against a fresh key on the default stand-in, the same board: the segments, and
// 400 samples from a strike, after each init(). Exact bits, no tolerance.
TEMPLATE_TEST_CASE("a BridgeKey initialized again on its own stand-in's description stands where it stood",
                   "[assembly][init]", float, double) {
  constexpr int kSamples = 400;
  for (const int note : {33, 60, 84}) {
    INFO("MIDI " << note);
    const bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, 48000.0);  // segment -1: the note's own
    const std::size_t bytes = bdsm::BridgeKey<TestType>::required_bytes(spec);
    bdsm::HeapArena first(bytes), second(bytes), third(bytes), other(bytes), tiny(256);
    auto key = std::make_unique<bdsm::BridgeKey<TestType>>();
    auto fresh = std::make_unique<bdsm::BridgeKey<TestType>>();
    REQUIRE(fresh->init(other, spec) == bdsm::Status::ok);
    REQUIRE(fresh->segment() > 0);  // so that a lost note map, which gives segment 0, shows
    std::vector<float> y(kSamples);
    REQUIRE(fresh->strike_velocity(100.0));
    fresh->process(y.data(), kSamples);
    const auto stands_where_it_stood = [&] {
      CHECK_FALSE(key->standin().ready());
      CHECK(key->standin().segment_of_note(note) == -1);  // the dropped board's map is a description's alone
      CHECK(key->segment() == fresh->segment());
      std::vector<float> x(kSamples);
      REQUIRE(key->strike_velocity(100.0));
      key->process(x.data(), kSamples);
      CHECK(same_floats(x, y, x.size()));
    };
    REQUIRE(key->init(first, spec) == bdsm::Status::ok);
    // Its arrays lie in `first`, its note map in the key itself.
    const bdsm::BoardDescription board = key->standin().description();
    REQUIRE(key->init(second, spec, board) == bdsm::Status::ok);
    stands_where_it_stood();
    REQUIRE(key->init(tiny, spec, board) == bdsm::Status::out_of_memory);
    REQUIRE(key->init(third, spec, board) == bdsm::Status::ok);
    stands_where_it_stood();
  }
}

// Claim: a BridgeKey initialized again runs by its new spec alone, whatever its last init() left. Its outputs
// trail its cluster exactly when the new participant bound is above 1 (outputs_deferred(), its observer's
// ends, the hooks its cluster takes); it has a network, a high-pass and a stand-in only where this init()
// made them (tail().ready(), standin().ready(), the records' high-pass energy: the last network's delay
// lines lie where the new parts are carved, so a key that went on stepping them would write over itself);
// and through jobs it gives a fresh key's process()'s bits. Method: one key initialized six times on one
// arena, reset each time, so that every init() changes what the one before it made (the bound 8, 1, 2, 3,
// 1 and 2, the FDN, the elements, whose board), each time bound to an executor whose workers never come
// and run in job_lockstep() against a fresh key of the same spec, 400 samples from a strike, past its
// catch. (At the host rate: a sub-stepped key's records hold its strings' edit counts, which count over a
// string's life, whatever inits it.) Exact bits, no tolerance.
TEMPLATE_TEST_CASE("a BridgeKey initialized again runs by its new spec alone", "[assembly][job][init]", float,
                   double) {
  struct Init {
    int bound;      // the participant bound
    bool fdn;       // with the FDN
    bool elements;  // with the board's high-band elements
    bool given;     // on a board's description, not the key's own stand-in
  };
  constexpr Init kInits[] = {
      {8, true, true, false},   // the outputs trail; the network and the stand-in made
      {1, false, true, true},   // the outputs after each sample; neither
      {2, true, true, false},   // the smallest bound they trail at; both again
      {3, false, false, true},  // no elements either
      {1, true, true, true},    // the network on a board's description
      {2, false, true, false},  // the network off, all else a default key's
  };
  constexpr std::size_t kRoom = std::size_t{8} << 20;              // bytes: more than any of these keys takes
  bdsmtest::job::LoneExecutor one(1), two(2), three(3), eight(8);  // before the keys, which quiesce them
  BridgeKeyPart<TestType> b;                                       // the key initialized again
  std::uint64_t seed = 7100;
  for (const Init& i : kInits) {
    INFO("bound " << i.bound << ", FDN " << i.fdn << ", elements " << i.elements << ", a board's description "
                  << i.given);
    BridgeKeyPart<TestType> a;  // a fresh key of the same spec, processed serially
    for (BridgeKeyPart<TestType>* p : {&a, &b}) {
      p->bound = i.bound;
      p->fdn = i.fdn;
      p->elements = i.elements;
      p->given = i.given;
      p->build(97, kRoom);
    }
    CHECK_FALSE(b.key->executor_bound());
    bdsm::rt::Executor& ex = i.bound == 1 ? one : i.bound == 2 ? two : i.bound == 3 ? three : eight;
    REQUIRE(b.key->template bind_executor<bdsm::rt::SpinWait>(ex) == bdsm::Status::ok);
    REQUIRE(b.key->outputs_deferred() == (i.bound > 1));
    const JobCovered cov = job_lockstep<TestType>(a, b, ex, i.bound, 400, 97, ++seed, [] {});
    CHECK((cov.most_behind > 1) == (i.bound > 1));
    CHECK(cov.catches == 1);
  }
}

namespace {

/// Every state of p's key scaled by s: the strings' and the board's modes; the hammer, the elements, the
/// high-pass and the FDN at rest; the cluster's boundary flows summed again. Between process() calls.
template <class T>
void scale_state(BridgeKeyPart<T>& p, double s) {
  bdsm::BridgeKey<T>& k = *p.key;
  const auto scale = [s](bdsm::ModalBank<T>& b) {
    for (int i = 0; i < b.modes(); ++i) b.set_state(i, s * b.position(i), s * b.velocity(i));
  };
  for (int i = 0; i < k.spec().key.unison; ++i)
    for (int pol = 0; pol < 2; ++pol) scale(k.string(i, pol).bank());
  scale(k.bridge().board());
  for (int e = 0; e < k.bridge().high_band_elements(); ++e) k.bridge().board().set_element_state(e, 0.0, 0.0);
  k.hammer().set_state(0, 0.0, 0.0);
  k.bridge().drive().reset();
  k.tail().clear();
  k.cluster().sync_boundaries();
}

}  // namespace

// Claim: the first balance of an audited process() call through jobs takes the last audited call's gross
// work into its scale (BridgeKey::balance), as the serial loop's does, whether the outputs trail the cluster
// (a bound of 8) or not (1): balance_error is the serial twin's bits at every sample. Where a key's state
// is of one size over both calls the stored energy decides the scale and hides a carry that is lost, so
// here all but 1e-16 of the energy goes between them (the state scaled by 1e-8), and the last call's gross
// work decides. Method: twins struck alike, 320 audited samples, the scaling, 32 more, b on the serial
// executor; and a third key, serial, whose carry is dropped between the calls (reset_balance_error()): its
// first error is another, so the case sees the carry. Exact bits, no tolerance.
TEMPLATE_TEST_CASE("BridgeKey through jobs: an audited call's balance starts from the last one's gross work",
                   "[assembly][job][balance]", float, double) {
  constexpr int kFirst = 320, kSecond = 32;
  bdsm::NoSampleObserver* const none = nullptr;
  for (const int bound : {8, 1}) {
    INFO("bound " << bound);
    bdsm::rt::SerialExecutor serial;  // before the keys
    BridgeKeyPart<TestType> a, b, dropped;
    for (BridgeKeyPart<TestType>* p : {&a, &b, &dropped}) {
      p->bound = bound;
      p->build(kFirst + kSecond);
    }
    REQUIRE(b.key->template bind_executor<bdsm::rt::SerialSync>(serial) == bdsm::Status::ok);
    REQUIRE(serial.begin_block(1, 1) == bdsm::Status::ok);
    for (BridgeKeyPart<TestType>* p : {&a, &b, &dropped}) {
      p->events(0);
      p->template run<true>(kFirst, true, none);
      scale_state(*p, 1e-8);
      if (p == &dropped) p->key->reset_balance_error();
      p->template run<true>(kSecond, true, none, kFirst);
    }
    serial.end_block();
    REQUIRE(b.key->last_job_status() == bdsm::Status::ok);
    REQUIRE(a.same_outputs(b, kFirst + kSecond));
    const auto error = [](const BridgeKeyPart<TestType>& p, int k) {  // balance_error: td's second array
      return p.td[p.out0.size() + static_cast<std::size_t>(k)];
    };
    CHECK(error(a, kFirst) > 0.0);
    CHECK(error(dropped, kFirst) != error(a, kFirst));
  }
}

namespace {

/// A commit hook (Cluster::set_string_commit_hook) that leaves the committed string's boundary
/// impossible (its mass far below Y_bb / T: Z < 0, as test_cluster_job.cpp's failing hook), so that the
/// host update fails at the next tick and the cluster is unprepared from that sample on.
template <class T>
struct BreakingHook {
  bdsm::BridgeKey<T>* key = nullptr;
  int commits = 0;
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<BreakingHook*>(ctx);
    bdsm::CBString<T>& st = self->key->string(s / 2, s % 2);
    st.set_boundary(1e-9 * st.boundary_mass(), st.boundary_stiffness());
    (void)st.prepare();
    ++self->commits;
  }
};

}  // namespace

namespace {

/// Two BridgeKeys (the mics, the FDN, every telemetry output) in job_lockstep, b through jobs on ex with
/// wait policy Wait and caps up to max_cap: 700 samples from the strike, past its catch, then a failing
/// commit staged on string 0 of both, which leaves both clusters unprepared at the tick at 704, inside a
/// job, and 1,200 samples more (the hammer thrown again at their start: the second lockstep's events
/// start at its own 0). The failure and the coverage checked.
template <class T, class Wait, class Tick>
void unprepared_run(bdsm::rt::Executor& ex, int max_cap, std::uint64_t seed, Tick&& tick) {
  BridgeKeyPart<T> a, b;
  a.bound = b.bound = 8;
  a.build(97);
  b.build(97);
  REQUIRE(b.key->template bind_executor<Wait>(ex) == bdsm::Status::ok);
  REQUIRE(b.key->outputs_deferred());
  BreakingHook<T> ha{a.key.get()}, hb{b.key.get()};
  a.key->cluster().set_string_commit_hook(&BreakingHook<T>::commit, &ha);
  b.key->cluster().set_string_commit_hook(&BreakingHook<T>::commit, &hb);
  const JobCovered c0 = job_lockstep<T>(a, b, ex, max_cap, 700, 97, seed, tick);
  CHECK(c0.catches == 1);
  REQUIRE(a.key->cluster().stage_string_update(0) == bdsm::Status::ok);
  REQUIRE(b.key->cluster().stage_string_update(0) == bdsm::Status::ok);
  const JobCovered c1 = job_lockstep<T>(a, b, ex, max_cap, 1200, 97, seed + 10, tick);
  CHECK(ha.commits == 1);
  CHECK(hb.commits == 1);
  CHECK_FALSE(a.key->cluster().prepared());
  CHECK_FALSE(b.key->cluster().prepared());
  CHECK(a.key->cluster().sample_time() == b.key->cluster().sample_time());
  CHECK(c1.multi_job_calls > 3);
  CHECK(c1.audited >= 3);
}

}  // namespace

// Claim: a key whose host update fails at a tick inside a job (its cluster unprepared from that sample
// on: step() then only counts the sample) keeps its per-sample work through jobs as the serial
// process() keeps it around such a step, its outputs trailing the cluster included: the FDN still
// driven and stepped, the catch, the mics' radiation and both channels at every sample, the balance and
// the telemetry, from the board as it stands; the outputs, telemetry, records (the FDN's state and the
// radiation's carry among them) and observed doubles the serial twin's, bit for bit, before and after the
// failure, to the end of the run: so the driver captures and ends every sample of an unprepared cluster,
// or its trailing unit would wait for a capture that never comes. Method: unprepared_run() (its calls
// varying where they write, their observer and their buffers, as in the serial executors' case; b
// through the serial executor with SerialSync and with SpinWait, and with SpinWait on one of 8 workers
// that never come).
TEMPLATE_TEST_CASE(
    "an assembly whose host update fails inside a job keeps its per-sample work, as the serial twin",
    "[assembly][job][unprepared]", float, double) {
  const auto none = [] {};
  for (int mode = 0; mode < 3; ++mode) {
    INFO("mode " << mode);
    bdsm::rt::SerialExecutor serial;  // before the keys
    bdsmtest::job::LoneExecutor lone(8);
    const auto seed = 61U + static_cast<std::uint64_t>(mode);
    if (mode == 0) unprepared_run<TestType, bdsm::rt::SerialSync>(serial, 1, seed, none);
    if (mode == 1) unprepared_run<TestType, bdsm::rt::SpinWait>(lone, 8, seed, none);
    if (mode == 2) unprepared_run<TestType, bdsm::rt::SpinWait>(serial, 1, seed, none);
  }
}

// Claim: the same with the test pool's threads (P = 2 and 3, the hooked spin policy, every seeded control
// on): a worker trails the driver through an unprepared cluster's samples, and the outputs stay the
// serial twin's to the end of the run. No race (ThreadSanitizer), no hang (the watchdog). Method:
// unprepared_run().
TEMPLATE_TEST_CASE("an assembly whose host update fails inside a job, with the test pool's threads",
                   "[assembly][job][unprepared][tsan]", float, double) {
  using Pool = bdsmtest::pool::TestPool<bdsmtest::pool::HookedSpinWait>;
  const int max_p = std::min(3, bdsmtest::pool::max_spin_p());
  if (max_p < 2) SKIP("one core: no worker to run beside the caller");
  for (int P = 2; P <= max_p; ++P) {
    INFO("P " << P);
    typename Pool::Options o;
    o.workers = P - 1;
    o.controls = bdsmtest::pool::all_controls(820U + static_cast<std::uint64_t>(P));
    Pool pool(o);  // before the keys
    bdsmtest::Watchdog wd("an unprepared key through jobs with threads",
                          [&pool](std::FILE* f) { pool.dump(f); });
    unprepared_run<TestType, typename Pool::Wait>(pool, P, 90U + static_cast<std::uint64_t>(P),
                                                  [&wd] { wd.tick(); });
  }
}

// Claim: no two rows of a JobRows share a sharing granule, wherever in one the arena's block begins, so that
// the thread that fills a row and the one that reads the last do not take a cache line from each other; and
// bytes_for() is what init() carves. Method: rows of 1 to 300 values at both places where a block of an arena
// can begin in a granule; the granule of each row's last value against that of the next row's first.
TEMPLATE_TEST_CASE("the rows that a job leaves for its output unit share no granule", "[assembly][job]",
                   float, double) {
  const auto granule_of = [](const TestType& x) {
    return reinterpret_cast<std::uintptr_t>(&x) / bdsm::rt::kSharingGranule;
  };
  bool apart = true;
  for (std::size_t n = 1; n <= 300; ++n)
    for (const std::size_t before : {std::size_t{0}, bdsm::Arena::kAlign}) {
      const std::size_t bytes = bdsm::JobRows<TestType>::bytes_for(n);
      bdsm::HeapArena arena(before + bytes);
      (void)arena.alloc<std::byte>(before);
      bdsm::JobRows<TestType> rows;
      rows.init(arena, n);
      REQUIRE_FALSE(arena.failed());
      REQUIRE(arena.used() == before + bytes);
      REQUIRE(rows.row(0).size() == n);
      for (int s = 1; s < bdsm::kControlPeriod; ++s)
        apart = apart && granule_of(rows.row(s - 1).back()) < granule_of(rows.row(s).front());
    }
  CHECK(apart);
}
