// The assemblies' process() (assemblies/assembly_process.hpp; the P3 plan, P3.3): its per-sample work
// around the cluster's step, written as functions, and the observer that sees each sample's outputs in
// double before their cast to float.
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
#include <algorithm>
#include <bit>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/assembly_process.hpp"
#include "pm/assemblies/bridge_key.hpp"
#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/fdn_drive.hpp"
#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"
#include "pm/rt/arena.hpp"

#include "t21/records.hpp"

namespace {

// ---------------------------------------------------------------------------------------------------
// Records and the observer
// ---------------------------------------------------------------------------------------------------

/// Records of a and b (T21's records: every state the parts show) as of sample k, compared on bit
/// patterns; an empty string when equal, else the first difference named in full.
template <class T>
std::string compare_records(const pm::t21::Recorder<T>& ra, const pm::t21::Recorder<T>& rb, std::int64_t k,
                            bool audit) {
  std::vector<std::uint64_t> sa(ra.slot_words(), 0);
  std::vector<std::uint64_t> sb(rb.slot_words(), 0);
  ra.fill_begin(sa, k, audit);
  ra.fill_end(sa, k, audit);
  rb.fill_begin(sb, k, audit);
  rb.fill_end(sb, k, audit);
  pm::t21::Comparison c;
  pm::t21::compare_slot(ra, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return pm::t21::describe(c.first);
  return {};
}

/// An observer that notes what process() hands it, per call: every begin and end in order, the
/// outputs in double, and the first irregularity (a sample out of order, an Audit that is not the
/// call's, a count of values that is not `width`). Its buffer is sized before the call (start), so
/// that nothing inside process() allocates.
struct NotingObserver {
  int width = 1;                ///< values per sample the assembly hands on
  bool audit = false;           ///< the call's Audit
  int begun = 0;                ///< begin_sample calls this call
  int ended = 0;                ///< end_sample calls this call
  const char* fault = nullptr;  ///< the first irregularity, or null
  std::vector<double> buf;      ///< every value, sample by sample: width values per sample
  double* y = nullptr;          ///< buf's data, written inside process() without allocating
  std::size_t used = 0;         ///< values written

  void start(bool a, int n) {
    audit = a;
    begun = ended = 0;
    fault = nullptr;
    buf.assign(static_cast<std::size_t>(n * width), 0.0);
    y = buf.data();
    used = 0;
  }
  void note(const char* f) noexcept PM_NONBLOCKING {
    if (fault == nullptr) fault = f;
  }
  void begin_sample(int k, bool audited) noexcept PM_NONBLOCKING {
    if (k != begun || ended != begun || audited != audit) note("begin out of order");
    ++begun;
  }
  void end_sample(int k, bool audited, std::span<const double> v) noexcept PM_NONBLOCKING {
    if (k != ended || begun != ended + 1 || audited != audit) note("end out of order");
    if (static_cast<int>(v.size()) != width) note("width");
    ++ended;
    for (const double x : v) {
      if (used < buf.size()) y[used] = x;
      ++used;
    }
  }
  [[nodiscard]] double at(int k, int j = 0) const { return buf[static_cast<std::size_t>(k * width + j)]; }
};

/// The bits of x as float equal f's.
bool same_float(double x, float f) {
  return std::bit_cast<std::uint32_t>(static_cast<float>(x)) == std::bit_cast<std::uint32_t>(f);
}

// ---------------------------------------------------------------------------------------------------
// The lockstep
// ---------------------------------------------------------------------------------------------------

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
  const pm::t21::Recorder<T> ra(a.parts), rb(b.parts), rc(c.parts);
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
      a.template run<true>(n, true, static_cast<pm::NoSampleObserver*>(nullptr));
      b.template run<true>(n, true, &ob);
      c.template run<true>(n, false, &oc);
    } else {
      a.template run<false>(n, true, static_cast<pm::NoSampleObserver*>(nullptr));
      b.template run<false>(n, true, &ob);
      c.template run<false>(n, false, &oc);
    }
    INFO("block at " << k << ", " << n << " samples, audit " << audit);
    REQUIRE(ob.fault == nullptr);
    REQUIRE(oc.fault == nullptr);
    REQUIRE(ob.begun == n);
    REQUIRE(ob.ended == n);
    REQUIRE(oc.begun == n);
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
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::KeyChord<T>> chord;
  pm::t21::Parts<T> parts;
  std::vector<float> out;
  void build(int max_block) {
    pm::KeyChordSpec cs;
    cs.keys = 3;
    const int notes[3] = {84, 96, 103};
    const int ks[3] = {0, 3, 2};
    for (int k = 0; k < 3; ++k) {
      cs.key[k] = pm::default_piano_key(notes[k], cs.fs);
      cs.key[k].unison = 2;
      cs.key[k].substeps = ks[k];
    }
    arena = std::make_unique<pm::HeapArena>(pm::KeyChord<T>::required_bytes(cs));
    chord = std::make_unique<pm::KeyChord<T>>();
    REQUIRE(chord->init(*arena, cs) == pm::Status::ok);
    parts.chords = {chord.get()};
    out.assign(static_cast<std::size_t>(max_block), 0.0f);
  }
  void events(std::int64_t k) {
    if (k == 0)
      for (int key = 0; key < 3; ++key) REQUIRE(chord->strike_velocity(key, 90.0 + 10.0 * key));
    if (k == 1500) REQUIRE(chord->strike_velocity(1, 70.0));
    if (k == 1530) REQUIRE(chord->strike_velocity(2, 120.0));
  }
  [[nodiscard]] bool event_at(std::int64_t k) const { return k == 0 || k == 1500 || k == 1530; }
  template <bool Audit, class Obs>
  void run(int n, bool buffers, Obs* obs) {
    chord->template process<Audit>(buffers ? out.data() : nullptr, n, obs);
  }
  [[nodiscard]] bool same_outputs(const ChordPart& o, int n) const {
    return same_floats(out, o.out, static_cast<std::size_t>(n));
  }
  [[nodiscard]] float out_at(int k, int /*j*/) const { return out[static_cast<std::size_t>(k)]; }
  [[nodiscard]] int keys() const { return 3; }
  [[nodiscard]] bool caught(int key) const { return pm::ClusterTestAccess::caught(*chord, key); }
  [[nodiscard]] double max_balance_error() const { return chord->max_balance_error(); }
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
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::StringKey<T>> key;
  pm::t21::Parts<T> parts;
  std::vector<float> out, tf;
  std::vector<double> energy, balance;
  pm::KeyTelemetry tel;
  void build(int max_block) {
    pm::StringKeySpec spec = pm::default_piano_key(note, 48000.0);
    spec.substeps = substeps;
    if (damper) spec.damper = pm::default_piano_damper(note);
    arena = std::make_unique<pm::HeapArena>(pm::StringKey<T>::required_bytes(spec));
    key = std::make_unique<pm::StringKey<T>>();
    REQUIRE(key->init(*arena, spec) == pm::Status::ok);
    parts.string_keys = {key.get()};
    const auto m = static_cast<std::size_t>(max_block);
    out.assign(m, 0.0f);
    tf.assign(kFloats * m, 0.0f);
    energy.assign(m, 0.0);
    balance.assign(m, 0.0);
    float* f = tf.data();
    tel = pm::KeyTelemetry{f,         f + m,     f + 2 * m,     f + 3 * m,     f + 4 * m,
                           f + 5 * m, f + 6 * m, energy.data(), balance.data()};
  }
  void events(std::int64_t k) {
    const bool d = damper;
    if ((k == 0 || k == 1920) && d) REQUIRE(key->damper().lift_now(0) == pm::Status::ok);
    if (k == 0) REQUIRE(key->strike_velocity(100.0));
    if (k == 1920) REQUIRE(key->strike_velocity(60.0));
    if (!d) return;
    if (k >= 960 && k <= 1280 && (k - 960) % pm::kControlPeriod == 0) {
      const double x = static_cast<double>(k - 960) / 320.0;
      (void)key->damper().set_engagement(0, x * x * (3.0 - 2.0 * x));
    }
    if (k == 1600) (void)key->damper().set_engagement(0, 0.5);
    if (k == 2400) (void)key->damper().set_engagement(0, 1.0);
  }
  [[nodiscard]] bool event_at(std::int64_t k) const {
    if (k == 0 || k == 1920) return true;
    return damper &&
           ((k >= 960 && k <= 1280 && (k - 960) % pm::kControlPeriod == 0) || k == 1600 || k == 2400);
  }
  template <bool Audit, class Obs>
  void run(int n, bool buffers, Obs* obs) {
    if (buffers)
      key->template process<Audit>(out.data(), n, &tel, obs);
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
  [[nodiscard]] bool caught(int /*key*/) const { return pm::ClusterTestAccess::caught(*key); }
  [[nodiscard]] double max_balance_error() const { return key->max_balance_error(); }
};

/// A BridgeKey of MIDI 60 (default_bridge_key: the board stand-in, its 32 high-band elements, the FDN
/// tail and two mics), every telemetry output recorded (the elements' drive into a buffer, rewound
/// before every call), struck at velocity 100 at 0 and at 60 at 1,200, after the first throw's catch.
/// With `proxy`, the volume-velocity output instead of the mics, and the radiation recorded on every
/// other call only, so that the radiation's carry is primed after calls that skipped it (begin_call).
/// Its run() without buffers writes no output but the same telemetry: what a call computes follows
/// its telemetry (the radiation, the volume velocity), and the parts must compute alike.
template <class T>
struct BridgeKeyPart {
  static constexpr int kWidth = pm::BridgeKey<T>::kObserved;
  static constexpr int kChannels = 2;
  static constexpr int kFloats = 8;   ///< vertical, horizontal, volume, force, radiation 0-1, fdn 0-1
  static constexpr int kDoubles = 4;  ///< energy, balance_error, high_band, fdn_energy
  static constexpr int kMaxDrive = 64;
  bool proxy = false;
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::BridgeKey<T>> key;
  pm::FdnDriveBuffer drive;
  int channels = 0;
  int calls = 0;
  pm::t21::Parts<T> parts;
  std::vector<float> out0, out1, tf, frames;
  std::vector<double> td;
  void build(int max_block) {
    pm::BridgeKeySpec spec = pm::default_bridge_key(60, 48000.0);
    if (proxy) spec.output = pm::BridgeKeyOutput::volume_velocity;
    arena = std::make_unique<pm::HeapArena>(pm::BridgeKey<T>::required_bytes(spec) +
                                            pm::FdnDriveBuffer::required_bytes(kMaxDrive, max_block));
    key = std::make_unique<pm::BridgeKey<T>>();
    REQUIRE(key->init(*arena, spec) == pm::Status::ok);
    channels = key->bridge().high_band_elements();
    REQUIRE(channels > 0);
    REQUIRE(channels <= kMaxDrive);
    REQUIRE(drive.init(*arena, channels, max_block) == pm::Status::ok);
    parts.bridge_keys = {key.get()};
    const auto m = static_cast<std::size_t>(max_block);
    out0.assign(m, 0.0f);
    out1.assign(m, 0.0f);
    tf.assign(kFloats * m, 0.0f);
    td.assign(kDoubles * m, 0.0);
    frames.assign(static_cast<std::size_t>(channels) * m, 0.0f);
  }
  void events(std::int64_t k) {
    if (k == 0) REQUIRE(key->strike_velocity(100.0));
    if (k == 1200) REQUIRE(key->strike_velocity(60.0));
  }
  [[nodiscard]] bool event_at(std::int64_t k) const { return k == 0 || k == 1200; }
  template <bool Audit, class Obs>
  void run(int n, bool buffers, Obs* obs) {
    const std::size_t m = out0.size();
    float* f = tf.data();
    double* d = td.data();
    pm::BridgeKeyTelemetry tel;
    tel.vertical = f;
    tel.horizontal = f + m;
    tel.volume = f + 2 * m;
    tel.force = f + 3 * m;
    tel.radiation[0] = f + 4 * m;
    tel.radiation[1] = f + 5 * m;
    tel.fdn[0] = f + 6 * m;
    tel.fdn[1] = f + 7 * m;
    tel.energy = d;
    tel.balance_error = d + m;
    tel.high_band = d + 2 * m;
    tel.fdn_energy = d + 3 * m;
    tel.drive = &drive;
    if (proxy && calls % 2 == 1) tel.radiation[0] = tel.radiation[1] = nullptr;
    drive.rewind();
    key->template process<Audit>(buffers ? out0.data() : nullptr, buffers ? out1.data() : nullptr, n, &tel,
                                 obs);
    REQUIRE(drive.frames_written() == n);
    for (int i = 0; i < n; ++i)
      for (int ch = 0; ch < channels; ++ch)
        frames[static_cast<std::size_t>(i * channels + ch)] = drive.at(i, ch);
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
  [[nodiscard]] bool caught(int /*key*/) const { return pm::ClusterTestAccess::caught(*key); }
  [[nodiscard]] double max_balance_error() const { return key->max_balance_error(); }
};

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
