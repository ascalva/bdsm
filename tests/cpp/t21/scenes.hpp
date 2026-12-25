#pragma once
// T21's scene library (scene.hpp's interface): the scenes, and library(), the list every consumer
// walks (read-tests.md 3.4's table; the P3 plan, P3.1). Public API of the tree before P3 only
// (scene.hpp). Templates on the sample type; each scene in three lengths with its own schedule:
//   1. typical             bench_dampers' typical scene (builders.hpp: DampedStrings): 472 piano
//                          strings, 32 rows, 312 dashpots engaged;
//      typical_rows        the same strings ordered by host row at build time (9.1);
//      typical_rows_ranges the same with the board split 4 x 4 and the pedal's ramps: the order
//                          A5's builder is to emit, beside range units (P3.6);
//   2. typical_pedal       pedal ramps through the DamperDriver: host updates at every ramp tick;
//   3. wired               bench_core's wired scene (builders.hpp: PianoScaleWired): 460 strings,
//                          32 high-band elements, the FDN tail and the mics;
//      wired_rows          the same strings ordered by host row;
//   4. wired_key           BridgeKey, MIDI 60: a contact, a restrike, the FDN, the mics,
//                          telemetry, audited samples;
//   5. proxy_8             the review's piano proxy (proxy.hpp), hammers on the 8 held keys (23
//      proxy_8_detuned     contacts), undetuned and detuned, the chord struck ff, catches after
//                          every sample, string impedance changes committed at ticks;
//      proxy_8_pedal       the detuned chord, its strings ordered by host row, struck with the pedal down,
//                          which then comes up over the ticks of its contacts: host updates of 30 rows
//                          between contact samples (P3.6);
//   6. proxy_88_chord      the proxy with 88 hammers (236 contacts, 560 solver ports): the ff
//      proxy_88_top        chord, and the top ten keys struck ff;
//   7. top_chord_ff_<n>    KeyChord's top octave struck ff, n = 2, 5 and 10 (BM_TopChordFF's
//                          chord at the selection table's K): A6 runs of several keys in one pass,
//                          re-solves, the restrike at block 24, catches;
//   8. damped_key_<m>_k<K> StringKey, MIDI m in {43, 60, 84, 89}, sub-stepped at K = 2 and 4,
//                          with the table's damper: the note-on lift, a strike, the catch, a ramp
//                          down, half pedal, a lift and restrike, the damper down;
//      shared_keys         four damped sub-stepped keys on one host (A5's shape), struck staggered,
//                          dampers engaged and lifted mid-run;
//   9. typical_efforts     external string and board efforts at random samples; with one NaN;
//      typical_nonfinite
//      proxy_8_efforts     the same on the proxy;
//  10. subnormal           a small cluster at 64 x min(): results underflowing into subnormals;
//      retune              a host update whose commit hook changes tensions: parametric work;
//  12. large_bank          typical's strings on a 3,433-mode, 32-port synthetic board split for the
//                          job path (ADR-0003 4.3's L0), another partition per seed;
//      typical_ranges      typical_efforts' cluster with its board split 4 x 4;
//      wired_ranges        wired's with its board split 5 x 7 (its 32 high-band elements inside the
//                          port ranges);
//      shared_keys_ranges  shared_keys with its board split 3 x 5: range units beside the groups'.
//                          (Split where the tree has Cluster::set_bank_ranges, P3.4 on; the serial
//                          step's bits are the same split or not.)
//  13. typical_units       the strings form and split strings (P3.5; builders.hpp's StringOptions; asked
//                          where the tree has Cluster::set_string_units and set_string_ranges):
//                          typical_efforts' cluster with every string a unit of its own;
//      typical_split       with every string split, 2 mode and 2 port ranges: its runs' two- and three-port
//                          strings, the fused kernels' range form; one non-finite effort, at 3/4 of the
//                          run;
//      typical_split_banks the same strings without runs (per bank, blocked columns), 3 mode ranges, the
//                          board split beside them; every effort finite;
//      split_arena         a sixth of the strings, each in the arena (per bank, contiguous columns);
//      split_ports4        the same strings in a layout with four bank ports each (runs of two passes), and a
//                          non-finite effort at 3/4 of the run;
//      split_long          a twelfth of them with six and eight bank ports (the generic path);
//      proxy_8_split       proxy_8_efforts with every string split: solved efforts on split strings, the
//                          hammers' contacts, impedance changes at ticks;
//      chord_units         a KeyChord whose host-rate keys' strings are units beside two sub-stepped keys;
//      subnormal_split     subnormal with every string split, and two strings on no row whose first end
//                          flows are lanes of -0 that only a segment's padding turns +0 (mutant M23).
// Not here: the joint scenes of several clusters (joint.hpp); T4's random scenes (read-tests.md 3.4's row 13)
// are T4's. The seeded schedules draw from mt19937_64's raw output (Draw), so a seed gives one schedule with
// every standard library.
//
// Each scene also shows the job path's seams (scene.hpp's "The job path's seams"): a cluster scene
// its cluster and the work after its step (after_step), an assembly scene its assembly and call
// buffers of kCallSamples samples, into which step() makes its one-sample process() call and from
// which show() puts a sample where Parts reads it. On a tree whose process() takes an observer (P3.3
// on: takes_observer) the call hands it ShowSample, which shows each sample with its outputs in
// double (Parts::observed); on an older tree (Leg B's base) it makes the call without one, shows the
// sample after it, and Parts::observed stays empty (there are no doubles to show). Either way step()
// makes the calls it made before the seams, in the same order.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

#include "t21/builders.hpp"
#include "t21/proxy.hpp"
#include "t21/scene.hpp"

namespace bdsm::t21 {

/// The event of a strike of key a at MIDI velocity v.
[[nodiscard]] inline Event strike_at(std::int64_t sample, int key, double velocity) noexcept {
  return Event{sample, EventKind::strike, key, 0, velocity};
}

// ---- the assemblies' process() calls -------------------------------------------------------------------

/// process()'s observer in an assembly scene: after each sample of the call, the sample shown where
/// Parts reads it, with its outputs in double (S::show_sample, which the scene's show() also calls).
/// It has the members an observer of process() has (assembly_process.hpp, P3.3 on), nonblocking as
/// process() is; it changes nothing process() computes.
template <class S>
struct ShowSample {
  S* scene = nullptr;  ///< the scene whose call it is
  /// Before sample k's step: nothing.
  void begin_sample(int /*k*/, bool /*audited*/) noexcept BDSM_NONBLOCKING {}
  /// After sample k: shown, y its doubles before their cast.
  void end_sample(int k, bool audited, std::span<const double> y) noexcept BDSM_NONBLOCKING {
    scene->show_sample(k, audited, y);
  }
};

/// The members of process()'s observer (assembly_process.hpp), doing nothing: the observer type of
/// takes_observer's requires-expressions, which only name it (process() puts no constraint on its
/// observer's type, so any observer's call compiles where this one's does).
struct ObserverProbe {
  void begin_sample(int /*k*/, bool /*audited*/) noexcept {}
  void end_sample(int /*k*/, bool /*audited*/, std::span<const double> /*y*/) noexcept {}
};

/// Whether this tree's process() of the assembly A (BridgeKey<T>, KeyChord<T> or StringKey<T>)
/// takes an observer, and so hands it each sample's outputs in double: P3.3 on (KeyChord's from
/// 3626c20, StringKey's from da97baa, BridgeKey's from 178a588); false on an older tree, Leg B's
/// base. The requires-expression is false where the call does not compile, so this compiles on both
/// trees. It decides process_call()'s form, and whether a scene shows Parts::observed: Leg B's scene
/// digest hashes the observed doubles only where they exist (scene_digest.cpp), and digests.py
/// compares them where both trees have them.
template <class A>
inline constexpr bool takes_observer = false;
template <class T>
inline constexpr bool takes_observer<BridgeKey<T>> =
    requires(BridgeKey<T>& key, float* out, const BridgeKeyTelemetry* tel, ObserverProbe* obs) {
      key.template process<true>(out, out, 1, tel, obs);
    };
template <class T>
inline constexpr bool takes_observer<KeyChord<T>> = requires(
    KeyChord<T>& chord, float* out, ObserverProbe* obs) { chord.template process<true>(out, 1, obs); };
template <class T>
inline constexpr bool takes_observer<StringKey<T>> =
    requires(StringKey<T>& key, float* out, const KeyTelemetry* tel, ObserverProbe* obs) {
      key.template process<true>(out, 1, tel, obs);
    };

/// key.process<Audit>() into b's buffers for n samples with ShowSample as its observer, on a tree
/// whose process() takes one (takes_observer); on an older tree the same call without it, each
/// sample shown after the call with no doubles (n is 1 there: step()'s call, so the one sample shown
/// is the last).
template <bool Audit, class T, class S>
void process_call(BridgeKey<T>& key, const CallBuffers& b, int n, S& scene) noexcept {
  if constexpr (takes_observer<BridgeKey<T>>) {
    ShowSample<S> obs{&scene};
    key.template process<Audit>(b.out0, b.out1, n, b.bridge_telemetry, &obs);
  } else {
    key.template process<Audit>(b.out0, b.out1, n, b.bridge_telemetry);
    for (int k = 0; k < n; ++k) scene.show_sample(k, Audit, {});
  }
}
/// The same for a KeyChord: chord.process<Audit>(b.out0, n, observer).
template <bool Audit, class T, class S>
void process_call(KeyChord<T>& chord, const CallBuffers& b, int n, S& scene) noexcept {
  if constexpr (takes_observer<KeyChord<T>>) {
    ShowSample<S> obs{&scene};
    chord.template process<Audit>(b.out0, n, &obs);
  } else {
    chord.template process<Audit>(b.out0, n);
    for (int k = 0; k < n; ++k) scene.show_sample(k, Audit, {});
  }
}
/// The same for a StringKey: key.process<Audit>(b.out0, n, b.key_telemetry, observer).
template <bool Audit, class T, class S>
void process_call(StringKey<T>& key, const CallBuffers& b, int n, S& scene) noexcept {
  if constexpr (takes_observer<StringKey<T>>) {
    ShowSample<S> obs{&scene};
    key.template process<Audit>(b.out0, n, b.key_telemetry, &obs);
  } else {
    key.template process<Audit>(b.out0, n, b.key_telemetry);
    for (int k = 0; k < n; ++k) scene.show_sample(k, Audit, {});
  }
}

/// y's first doubles into `observed` (the rest left as they were): what show_sample keeps of a
/// sample's observed doubles.
inline void keep_observed(std::span<double> observed, std::span<const double> y) noexcept {
  for (std::size_t i = 0; i < observed.size() && i < y.size(); ++i) observed[i] = y[i];
}

/// The buffers of an assembly scene's process() calls, a Call per set: two sets in turn, so that every call
/// writes where the call before it did not. A job whose hooks kept a former call's buffers leaves the shown
/// sample at values of two calls before, which the records show.
template <class Call>
class CallSets {
 public:
  /// The next call's set.
  [[nodiscard]] Call& next() noexcept { return sets_[at_ ^= 1]; }
  /// The last call's.
  [[nodiscard]] Call& last() noexcept { return sets_[at_]; }
  /// Both, to set up.
  [[nodiscard]] std::span<Call> all() noexcept { return sets_; }

 private:
  Call sets_[2];
  std::size_t at_ = 0;  ///< the last call's set
};

// ---- 4. wired_key ---------------------------------------------------------------------------------

/// BridgeKey of MIDI 60 at 48 kHz (default_bridge_key: the board stand-in, its 32 high-band
/// elements, the FDN and two mics), every telemetry output recorded, the elements' drive tee'd
/// into a buffer. Quick: 4,800 samples, struck at 0 (velocity 100) and again at 2,400 (60) while
/// the strings ring; TSan: 512, the restrike at 400, after the first throw's catch (at sample 329 in
/// double); full: 24,000, a strike every 4,800 samples. Its call buffers (the two channels, every
/// telemetry array and the drive's frames: two sets in turn) hold kCallSamples samples; Parts reads the
/// shown sample (show_sample) and, observed (where takes_observer), the key's seven doubles (BridgeKey's
/// ObservedValue: both channels, each mic's radiation and FDN part, the volume velocity).
template <class T>
class WiredKeyScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t /*seed*/) {
    auto s = std::unique_ptr<WiredKeyScene>(new WiredKeyScene());
    BridgeKeySpec spec = default_bridge_key(60, 48000.0);
    set_participant_bound(spec.key, kSceneParticipants);
    s->arena_ = std::make_unique<HeapArena>(BridgeKey<T>::required_bytes(spec) +
                                            2 * FdnDriveBuffer::required_bytes(kMaxDrive, kCallSamples));
    s->key_ = std::make_unique<BridgeKey<T>>();
    if (s->key_->init(*s->arena_, spec) != Status::ok) return nullptr;
    s->channels_ = s->key_->bridge().high_band_elements();
    if (s->channels_ > kMaxDrive) return nullptr;
    s->length_ = length;
    switch (length) {
      case Length::quick:
        s->samples_ = 4800;
        s->events_ = {strike_at(0, 0, 100.0), strike_at(2400, 0, 60.0)};
        break;
      case Length::tsan:
        s->samples_ = 512;
        s->events_ = {strike_at(0, 0, 100.0), strike_at(400, 0, 60.0)};
        break;
      case Length::full:
        s->samples_ = 24000;
        for (int k = 0; k < 5; ++k) s->events_.push_back(strike_at(4800 * k, 0, k % 2 == 0 ? 100.0 : 60.0));
        break;
    }
    for (Call& c : s->calls_.all()) {
      if (c.drive.init(*s->arena_, s->channels_, kCallSamples) != Status::ok) return nullptr;
      c.tel.vertical = c.vertical;
      c.tel.horizontal = c.horizontal;
      c.tel.volume = c.volume;
      c.tel.force = c.force;
      c.tel.energy = c.energy;
      c.tel.balance_error = c.balance;
      c.tel.high_band = c.high_band;
      c.tel.drive = &c.drive;
      c.tel.radiation[0] = c.radiation[0];
      c.tel.radiation[1] = c.radiation[1];
      c.tel.fdn[0] = c.fdn[0];
      c.tel.fdn[1] = c.fdn[1];
      c.tel.fdn_energy = c.fdn_energy;
    }
    Parts<T>& p = s->parts_;
    p.bridge_keys = {s->key_.get()};
    p.key_hammers = {&std::as_const(s->key_->hammer())};
    p.float_outputs = {std::span<const float>(s->out_),
                       std::span<const float>(&s->vertical_, 1),
                       std::span<const float>(&s->horizontal_, 1),
                       std::span<const float>(&s->volume_, 1),
                       std::span<const float>(&s->force_, 1),
                       std::span<const float>(s->radiation_),
                       std::span<const float>(s->fdn_),
                       std::span<const float>(s->drive_frame_, static_cast<std::size_t>(s->channels_))};
    p.double_outputs = {std::span<const double>(&s->energy_, 1), std::span<const double>(&s->fdn_energy_, 1)};
    p.audit_outputs = {std::span<const double>(&s->balance_, 1), std::span<const double>(&s->high_band_, 1)};
    if constexpr (takes_observer<BridgeKey<T>>) p.observed = {std::span<const double>(s->observed_)};
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return "wired_key"; }
  bool apply(const Event& e) noexcept override {
    return e.kind == EventKind::strike && key_->strike_velocity(e.value);
  }
  void step(bool audit) noexcept override {
    const CallBuffers b = begin_call();
    if (audit)
      process_call<true>(*key_, b, 1, *this);
    else
      process_call<false>(*key_, b, 1, *this);
  }
  [[nodiscard]] AssemblyRef<T> assembly() noexcept override { return {key_.get(), nullptr, nullptr}; }
  [[nodiscard]] CallBuffers begin_call() noexcept override {
    Call& c = calls_.next();
    c.drive.rewind();  // a call's drive frames start at frame 0
    return CallBuffers{c.out0, c.out1, &c.tel, nullptr};
  }
  void show(int k, bool audited, std::span<const double> y) noexcept override { show_sample(k, audited, y); }
  /// show()'s work, and ShowSample's: sample k of the call buffers into the fields Parts reads (the
  /// audit outputs only when audited: a plain sample leaves them stale, as process() does), y kept.
  void show_sample(int k, bool audited, std::span<const double> y) noexcept {
    const auto i = static_cast<std::size_t>(k);
    const Call& call = calls_.last();
    out_[0] = call.out0[i];
    out_[1] = call.out1[i];
    vertical_ = call.vertical[i];
    horizontal_ = call.horizontal[i];
    volume_ = call.volume[i];
    force_ = call.force[i];
    for (int j = 0; j < 2; ++j) {
      radiation_[j] = call.radiation[j][i];
      fdn_[j] = call.fdn[j][i];
    }
    for (int c = 0; c < channels_; ++c) drive_frame_[c] = call.drive.at(k, c);
    energy_ = call.energy[i];
    fdn_energy_ = call.fdn_energy[i];
    if (audited) {
      balance_ = call.balance[i];
      high_band_ = call.high_band[i];
    }
    keep_observed(observed_, y);
  }

 private:
  static constexpr int kMaxDrive = 64;
  static constexpr int kObservedValues = 7;  ///< BridgeKey's ObservedValue count (P3.3 on)
  WiredKeyScene() = default;

  /// A process() call's buffers, a sample per index (the telemetry's arrays, BridgeKeyTelemetry).
  struct Call {
    float out0[kCallSamples] = {};
    float out1[kCallSamples] = {};
    float vertical[kCallSamples] = {};
    float horizontal[kCallSamples] = {};
    float volume[kCallSamples] = {};
    float force[kCallSamples] = {};
    float radiation[2][kCallSamples] = {};
    float fdn[2][kCallSamples] = {};
    double energy[kCallSamples] = {};
    double fdn_energy[kCallSamples] = {};
    double balance[kCallSamples] = {};
    double high_band[kCallSamples] = {};
    FdnDriveBuffer drive;    ///< the elements' drive, kCallSamples frames
    BridgeKeyTelemetry tel;  ///< the arrays above, as process() takes them
  };

  std::unique_ptr<HeapArena> arena_;
  std::unique_ptr<BridgeKey<T>> key_;
  CallSets<Call> calls_;
  int channels_ = 0;
  // The shown sample (show_sample), which Parts reads.
  float out_[2] = {};
  float vertical_ = 0.0f, horizontal_ = 0.0f, volume_ = 0.0f, force_ = 0.0f;
  float radiation_[2] = {};
  float fdn_[2] = {};
  float drive_frame_[kMaxDrive] = {};
  double energy_ = 0.0, fdn_energy_ = 0.0, balance_ = 0.0, high_band_ = 0.0;
  double observed_[kObservedValues] = {};
};

// ---- 7. top_chord_ff_<n> -----------------------------------------------------------------------------

/// Sets cs.string_units = on where a chord's spec has it (P3.5 on: every host-rate string a unit of its own
/// in the chord's jobs), and does nothing where it has none.
template <class Spec>
void set_chord_units(Spec& cs, bool on) noexcept {
  if constexpr (requires { cs.string_units = on; }) cs.string_units = on;
}

/// A KeyChord on the board stand-in, its keys struck ff (velocity 127) together, each at the selection
/// table's K at 48 kHz (a K below 2: the host rate): BM_TopChordFF's chord, the top octave's first N keys (C8
/// down); and chord_units, whose host-rate strings are units of the chord's jobs: C4, E4, G4 and C7 at the
/// host rate, C#7 on C7's bridge segment and F7 on one of its own sub-stepped, two unison strings each, so
/// that a row's folds take units alone, units and sub-stepped strings, or those alone. Those three keys'
/// segments are named here, since which notes share one hangs on the strings' lengths. Blocks of 128 samples:
/// quick 48 blocks, the restrike at block 24; TSan 8 blocks, the restrike at block 6 (the quick schedule's
/// would fall outside the cut); full 200 blocks, a restrike every 24. Its call buffers (two in turn) hold
/// kCallSamples samples each; Parts reads the shown sample and, observed (where takes_observer), the output
/// in double.
template <class T>
class ChordScene final : public Scene<T> {
 public:
  static constexpr int kBlock = 128;

  /// The top octave's first N keys: top_chord_ff_<N>.
  template <int N>
  static std::unique_ptr<Scene<T>> top(Length length, std::uint64_t /*seed*/) {
    KeyChordSpec cs;
    cs.fs = 48000.0;
    cs.keys = N;
    for (int k = 0; k < N; ++k) cs.key[k] = at_table_k(108 - k, cs.fs);
    return build(cs, N == 2 ? "top_chord_ff_2" : N == 5 ? "top_chord_ff_5" : "top_chord_ff_10", length);
  }
  /// chord_units.
  static std::unique_ptr<Scene<T>> units(Length length, std::uint64_t /*seed*/) {
    KeyChordSpec cs;
    cs.fs = 48000.0;
    constexpr int kNotes[] = {60, 64, 67, 96, 97, 101};
    constexpr int kSegments[] = {-1, -1, -1, 14, 14, 15};  // -1: the note's own
    cs.keys = 6;
    for (int k = 0; k < cs.keys; ++k) {
      cs.key[k] = at_table_k(kNotes[k], cs.fs);
      cs.segment[k] = kSegments[k];
      if (k < 4) cs.key[k].substeps = 0;  // at the host rate, whatever the table says
      cs.key[k].unison = 2;
    }
    set_chord_units(cs, true);
    return build(cs, "chord_units", length);
  }

 private:
  /// MIDI note's key at the selection table's K.
  static StringKeySpec at_table_k(int note, double fs) {
    StringKeySpec ks = default_piano_key(note, fs);
    const int K = substep_count(note, fs);
    ks.substeps = K >= 2 ? K : 0;
    return ks;
  }
  static std::unique_ptr<Scene<T>> build(KeyChordSpec cs, const char* name, Length length) {
    auto s = std::unique_ptr<ChordScene>(new ChordScene());
    s->name_ = name;
    set_participant_bound(cs, kSceneParticipants);
    s->arena_ = std::make_unique<HeapArena>(KeyChord<T>::required_bytes(cs));
    s->chord_ = std::make_unique<KeyChord<T>>();
    if (s->chord_->init(*s->arena_, cs) != Status::ok) return nullptr;
    s->length_ = length;
    int blocks = 48;
    int restrike = 24;
    if (length == Length::tsan) {
      blocks = 8;
      restrike = 6;
    } else if (length == Length::full) {
      blocks = 200;
    }
    s->samples_ = static_cast<std::int64_t>(blocks) * kBlock;
    for (int b = 0; b < blocks; b += restrike)
      for (int k = 0; k < cs.keys; ++k)
        s->events_.push_back(strike_at(static_cast<std::int64_t>(b) * kBlock, k, 127.0));
    s->parts_.chords = {s->chord_.get()};
    s->parts_.float_outputs = {std::span<const float>(&s->out_, 1)};
    if constexpr (takes_observer<KeyChord<T>>)
      s->parts_.observed = {std::span<const double>(&s->observed_, 1)};
    return s;
  }

 public:
  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    return e.kind == EventKind::strike && chord_->strike_velocity(e.a, e.value);
  }
  void step(bool audit) noexcept override {
    const CallBuffers b = begin_call();
    if (audit)
      process_call<true>(*chord_, b, 1, *this);
    else
      process_call<false>(*chord_, b, 1, *this);
  }
  [[nodiscard]] AssemblyRef<T> assembly() noexcept override { return {nullptr, chord_.get(), nullptr}; }
  [[nodiscard]] CallBuffers begin_call() noexcept override {
    return CallBuffers{calls_.next().out, nullptr, nullptr, nullptr};
  }
  void show(int k, bool audited, std::span<const double> y) noexcept override { show_sample(k, audited, y); }
  /// show()'s work, and ShowSample's: sample k's output into the field Parts reads, y kept.
  void show_sample(int k, bool /*audited*/, std::span<const double> y) noexcept {
    out_ = calls_.last().out[static_cast<std::size_t>(k)];
    keep_observed(std::span<double>(&observed_, 1), y);
  }

 private:
  ChordScene() = default;

  /// A process() call's output, a sample per index.
  struct Call {
    float out[kCallSamples] = {};
  };

  const char* name_ = "";
  std::unique_ptr<HeapArena> arena_;
  std::unique_ptr<KeyChord<T>> chord_;
  CallSets<Call> calls_;
  float out_ = 0.0f;       ///< the shown sample's, which Parts reads
  double observed_ = 0.0;  ///< its output in double (P3.3 on)
};

// ---- 8. damped_key_<m>_k<K> --------------------------------------------------------------------------

/// StringKey of MIDI m at 48 kHz, sub-stepped at K, with the table's damper on every string
/// (StringKeySpec::damper), every KeyTelemetry output recorded. One cycle of 2,880 samples (60
/// blocks of 48): at 0 the note-on lift (lift_now) and a strike at velocity 100; from 960 the
/// damper ramps down over 320 samples (a smoothstep, one engagement per control tick); at 1,600
/// half pedal (0.5); at 1,920 a lift and a restrike at 60; at 2,400 the damper down (1). Quick: one
/// cycle; full: ten; TSan: 672 samples (14 blocks) holding every kind: the lift and strike at 0,
/// the ramp from 160 to 288, half pedal at 352, the lift and restrike at 576, after the first
/// throw's catch (at 193 to 511 in double, MIDI 89 to 43), the damper down at 640. Its call
/// buffers (the output and every telemetry array: two sets in turn) hold kCallSamples samples; Parts reads
/// the shown sample and, observed (where takes_observer), the output in double.
template <class T>
class DampedKeyScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(int note, int K, const char* name, Length length) {
    auto s = std::unique_ptr<DampedKeyScene>(new DampedKeyScene());
    s->name_ = name;
    StringKeySpec spec = default_piano_key(note, 48000.0);
    spec.substeps = K;
    spec.damper = default_piano_damper(note);
    set_participant_bound(spec, kSceneParticipants);
    s->arena_ = std::make_unique<HeapArena>(StringKey<T>::required_bytes(spec));
    s->key_ = std::make_unique<StringKey<T>>();
    if (s->key_->init(*s->arena_, spec) != Status::ok) return nullptr;
    s->length_ = length;
    if (length == Length::tsan) {
      s->samples_ = 672;
      s->cycle(0, 160, 128, 352, 576, 640);
    } else {
      const int cycles = length == Length::full ? 10 : 1;
      s->samples_ = 2880 * cycles;
      for (int c = 0; c < cycles; ++c) {
        const std::int64_t t0 = 2880 * c;
        s->cycle(t0, t0 + 960, 320, t0 + 1600, t0 + 1920, t0 + 2400);
      }
    }
    for (Call& c : s->calls_.all())
      c.tel =
          KeyTelemetry{c.tf[0], c.tf[1], c.tf[2], c.tf[3], c.tf[4], c.tf[5], c.tf[6], c.energy, c.balance};
    s->parts_.string_keys = {s->key_.get()};
    s->parts_.key_hammers = {&std::as_const(*s->key_).hammer()};
    s->parts_.float_outputs = {std::span<const float>(&s->out_, 1), std::span<const float>(s->tf_)};
    s->parts_.double_outputs = {std::span<const double>(&s->energy_, 1)};
    s->parts_.audit_outputs = {std::span<const double>(&s->balance_, 1)};
    if constexpr (takes_observer<StringKey<T>>)
      s->parts_.observed = {std::span<const double>(&s->observed_, 1)};
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    switch (e.kind) {
      case EventKind::strike:
        return key_->strike_velocity(e.value);
      case EventKind::damper:
        (void)key_->damper().set_engagement(e.b, e.value);
        return true;
      case EventKind::damper_lift:
        return key_->damper().lift_now(e.b) == Status::ok;
      default:
        return false;
    }
  }
  void step(bool audit) noexcept override {
    const CallBuffers b = begin_call();
    if (audit)
      process_call<true>(*key_, b, 1, *this);
    else
      process_call<false>(*key_, b, 1, *this);
  }
  [[nodiscard]] AssemblyRef<T> assembly() noexcept override { return {nullptr, nullptr, key_.get()}; }
  [[nodiscard]] CallBuffers begin_call() noexcept override {
    Call& c = calls_.next();
    return CallBuffers{c.out, nullptr, nullptr, &c.tel};
  }
  void show(int k, bool audited, std::span<const double> y) noexcept override { show_sample(k, audited, y); }
  /// show()'s work, and ShowSample's: sample k of the call buffers into the fields Parts reads (the
  /// balance error only when audited, which alone writes it), y kept.
  void show_sample(int k, bool audited, std::span<const double> y) noexcept {
    const auto i = static_cast<std::size_t>(k);
    const Call& call = calls_.last();
    out_ = call.out[i];
    for (int j = 0; j < 7; ++j) tf_[j] = call.tf[j][i];
    energy_ = call.energy[i];
    if (audited) balance_ = call.balance[i];
    keep_observed(std::span<double>(&observed_, 1), y);
  }

 private:
  DampedKeyScene() = default;

  /// A process() call's buffers, a sample per index (KeyTelemetry's arrays: its seven floats, in
  /// its order, then the energy and the balance error).
  struct Call {
    float out[kCallSamples] = {};
    float tf[7][kCallSamples] = {};
    double energy[kCallSamples] = {};
    double balance[kCallSamples] = {};
    KeyTelemetry tel;  ///< the arrays above, as process() takes them
  };

  // One cycle's events: the lift and strike at `strike`, the ramp down from `ramp` over `ramp_len`
  // samples (one engagement per control tick), half pedal at `half`, the lift and restrike at
  // `restrike`, the damper down at `down`.
  void cycle(std::int64_t strike, std::int64_t ramp, int ramp_len, std::int64_t half, std::int64_t restrike,
             std::int64_t down) {
    this->events_.push_back(Event{strike, EventKind::damper_lift, 0, 0, 0.0});
    this->events_.push_back(strike_at(strike, 0, 100.0));
    for (int t = 0; t <= ramp_len; t += kControlPeriod) {
      const double x = static_cast<double>(t) / static_cast<double>(ramp_len);
      this->events_.push_back(Event{ramp + t, EventKind::damper, 0, 0, x * x * (3.0 - 2.0 * x)});
    }
    this->events_.push_back(Event{half, EventKind::damper, 0, 0, 0.5});
    this->events_.push_back(Event{restrike, EventKind::damper_lift, 0, 0, 0.0});
    this->events_.push_back(strike_at(restrike, 0, 60.0));
    this->events_.push_back(Event{down, EventKind::damper, 0, 0, 1.0});
  }

  const char* name_ = "";
  std::unique_ptr<HeapArena> arena_;
  std::unique_ptr<StringKey<T>> key_;
  CallSets<Call> calls_;
  // The shown sample (show_sample), which Parts reads.
  float out_ = 0.0f;
  float tf_[7] = {};
  double energy_ = 0.0;
  double balance_ = 0.0;
  double observed_ = 0.0;  ///< its output in double (P3.3 on)
};

// ---- schedules' draws ----------------------------------------------------------------------------

/// A schedule's seeded draws, from mt19937_64's raw output: the standard fixes the engine but not
/// its distributions, so a schedule is the same with every standard library.
class Draw {
 public:
  explicit Draw(std::uint64_t seed) : rng_(seed) {}
  /// Uniform in [0, n), n > 0 (the modulo's bias is immaterial here).
  std::uint64_t below(std::uint64_t n) { return rng_() % n; }
  /// Uniform in [0, 1), a multiple of 2^-53.
  double unit() { return static_cast<double>(rng_() >> 11) * 0x1.0p-53; }
  double sign() { return (rng_() & 1U) != 0 ? 1.0 : -1.0; }

 private:
  std::mt19937_64 rng_;
};

/// Sorts a schedule by sample, stably (events of one sample keep the order they were made in).
inline void sort_events(std::vector<Event>& ev) {
  std::stable_sort(ev.begin(), ev.end(), [](const Event& a, const Event& b) { return a.sample < b.sample; });
}

/// External efforts at random samples in [begin, end) (read-tests.md 3.4's row 9): each sample with
/// probability 1/8 takes one to three, each on a string (seven in ten: port 0, the hammer's, or a
/// damped string's port 1, the felt's) or on a board row (port b of bank 0), (1..10) mN of either
/// sign. two_ports(s): whether string s has a second interior port. (No hammer takes one: an effort
/// on a caught hammer would move it, and a scene's restrikes throw caught hammers.)
template <class TwoPorts>
void effort_events(std::vector<Event>& ev, Draw& d, std::int64_t begin, std::int64_t end, int strings,
                   int rows, TwoPorts two_ports) {
  for (std::int64_t k = begin; k < end; ++k) {
    if (d.below(8) != 0) continue;
    const int n = 1 + static_cast<int>(d.below(3));
    for (int i = 0; i < n; ++i) {
      const std::uint64_t what = d.below(10);
      const double v = d.sign() * (1.0 + 9.0 * d.unit()) * 1e-3;
      if (what < 7) {
        const int s = static_cast<int>(d.below(static_cast<std::uint64_t>(strings)));
        const int port = two_ports(s) ? static_cast<int>(d.below(2)) : 0;
        ev.push_back(Event{k, EventKind::string_effort, s, port, v});
      } else {
        ev.push_back(Event{k, EventKind::bank_effort, 0,
                           static_cast<int>(d.below(static_cast<std::uint64_t>(rows))), v});
      }
    }
  }
}

/// The pedal at engagement `value` for every key with a damper that is not held (damper note - 21 of drv), at
/// the next tick. Always true: a pedal event is never refused.
template <class T>
bool pedal_to(DamperDriver<T>& drv, double value) noexcept {
  for (int note = 21; note <= 108; ++note)
    if (default_piano_damper(note).has_damper && !held_key(note)) (void)drv.set_engagement(note - 21, value);
  return true;
}

// ---- 1, 2, 9: typical and its variants -------------------------------------------------------------

/// What a typical scene adds to typical's cluster.
enum class TypicalVariant : std::uint8_t {
  plain,        ///< typical alone (read-tests.md 3.4's row 1)
  rows,         ///< its strings ordered by host row at build time (9.1's "strings ordered by row")
  rows_ranges,  ///< the same with the board split for the job path, and pedal's ramps (P3.6)
  pedal,        ///< pedal ramps: host updates at every tick of a ramp (row 2); no added partial
  efforts,      ///< external efforts at random samples (row 9)
  nonfinite,    ///< the same, and one non-finite effort (row 9's NaN run)
  ranges,       ///< efforts' run with the board split for the job path (P3.4)
  large,        ///< the same on the 3,433-mode board, the partition by the seed (row 12)
  // P3.5's, each efforts' run with its strings as typical_options says:
  units,         ///< every string a unit
  split,         ///< every string split (runs: the fused kernels), one non-finite effort
  split_banks,   ///< every string split, without runs (per bank, blocked), and the board split
  split_arena,   ///< a sixth of the strings, split, in the arena (per bank, contiguous)
  split_ports4,  ///< the same strings with four bank ports, in runs (two passes), one non-finite effort
  split_long,    ///< a twelfth of them with six and eight bank ports (the generic path), split
};

/// The strings of a typical variant (builders.hpp's StringOptions). A string gets a mode range per block of
/// its kernels at most, so the piano's shortest (3 modes) keep one beside their port ranges, but on the
/// generic path (split_long), which cuts anywhere: three.
[[nodiscard]] inline StringOptions typical_options(TypicalVariant v) noexcept {
  StringOptions o;
  switch (v) {
    case TypicalVariant::units:
      o.units = true;
      break;
    case TypicalVariant::split:
      o.mode_ranges = o.port_ranges = 2;
      break;
    case TypicalVariant::split_banks:
      o.runs = false;
      o.mode_ranges = 3;
      o.port_ranges = 2;
      break;
    case TypicalVariant::split_arena:
      o.arena = true;
      o.mode_ranges = 3;
      o.port_ranges = 3;
      break;
    case TypicalVariant::split_ports4:
      o.interior = 3;
      o.mode_ranges = 3;
      o.port_ranges = 3;
      break;
    case TypicalVariant::split_long:
      o.arena = true;
      o.interior = 5;
      o.interior_odd = 7;
      o.mode_ranges = 4;
      o.port_ranges = 3;
      break;
    default:
      break;
  }
  return o;
}

/// The strings a typical variant has: the piano's 472, or every sixth or twelfth of them. pedal's go without
/// the added partial (ADR-0016): their dampers change the bridge's matrix, as those of a string touched close
/// to its end do. (rows_ranges ramps the pedal on the piano's own.)
[[nodiscard]] inline std::vector<DampedStringSpec> typical_strings(TypicalVariant v) {
  const std::vector<DampedStringSpec> all = piano_strings(true);
  const std::size_t every = v == TypicalVariant::split_long                                         ? 12
                            : v == TypicalVariant::split_arena || v == TypicalVariant::split_ports4 ? 6
                                                                                                    : 1;
  std::vector<DampedStringSpec> out;
  for (std::size_t i = 0; i < all.size(); i += every) out.push_back(all[i]);
  for (DampedStringSpec& s : out) s.added = v != TypicalVariant::pedal;
  return out;
}

/// large_bank's board: 3,433 modes, as many as the board stand-in's plate of plain spruce had up to 0.45 fs
/// at 48 kHz (ADR-0004's full modal board; today's stiffer one has 1,283), here make_damper_board's synthetic
/// ones, 50 to 17,210 Hz.
inline constexpr int kLargeBoardModes = 3433;

/// The board's split of a typical scene: typical_ranges' 4 x 4, typical_split_banks' 3 x 5 (its ranges beside
/// the strings', in the same tables), large_bank's by its seed (1, 2, 3, 4, then again): even and small,
/// uneven, a unit per 107 modes with every port in one, and one mode range with a unit per port. Not split
/// for the other variants.
[[nodiscard]] inline BoardSplit typical_split(TypicalVariant v, std::uint64_t seed) noexcept {
  if (v == TypicalVariant::ranges || v == TypicalVariant::rows_ranges) return BoardSplit{4, 4};
  if (v == TypicalVariant::split_banks) return BoardSplit{3, 5};
  if (v != TypicalVariant::large) return BoardSplit{};
  constexpr BoardSplit kSplits[4] = {{8, 8}, {3, 5}, {32, 1}, {1, 32}};
  return kSplits[(seed + 3) % 4];
}

/// bench_dampers' typical scene (BM_DamperTypical/0, DampedStrings): the piano's 472 strings (88
/// keys, the table's unisons, two polarizations) in one StringLayout on a 300-mode, 32-row board
/// (two axes), the 8 held keys' dampers lifted and the other 312 dashpots engaged, every string's
/// first mode at velocity 1e-3. Quick 4,800 samples, TSan 256, full 24,000. Variants:
///   - rows: the same strings sorted by host row (four layout runs instead of two);
///   - rows_ranges: rows' strings with the board split 4 x 4, and pedal's schedule. Quick 2,400 samples;
///   - pedal: the pedal pressed over 4 ticks (engagement 0.75, 0.5, 0.25, 0 for every key not
///     held) and released from 960 over 16 ticks (1/16 .. 1), every 2,400 samples; each ramp's tick
///     commits a host update on the 26 rows with damped strings. TSan: pressed at 0 and 32,
///     released over the 6 ticks from 64 to 224, so all 8 ticks of the cut update;
///   - efforts: string and board efforts at random samples (effort_events), seeded;
///   - nonfinite: the same, and a NaN effort on one string's hammer port at 3/4 of the run (quick
///     3,600, TSan 192, full 18,000): every value of the cluster is NaN from then on (the layout's
///     per-segment path for a non-finite effort; Level 0 compares a NaN as a NaN);
///   - ranges: efforts' schedule with the board split 4 x 4 for the job path (typical_split), so that
///     known efforts on the board's rows land in its range units;
///   - large: the same on a board of kLargeBoardModes modes, split by the seed. Quick 1,600 samples,
///     TSan 128, full 12,000 (its board costs eleven times typical's);
///   - units to split_long: efforts' schedule on strings in the forms, storages and port counts of
///     typical_options (the overview's 13), split and split_ports4 with nonfinite's NaN too (sixteen times,
///     every third sample, on a string of two mode ranges or more, so that other units run beside its free
///     pass). Quick 1,200 samples, TSan 192, full 12,000.
template <class T>
class TypicalScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(TypicalVariant v, const char* name, Length length,
                                         std::uint64_t seed) {
    auto s = std::unique_ptr<TypicalScene>(new TypicalScene());
    s->name_ = name;
    const bool large = v == TypicalVariant::large;
    const bool forms = v >= TypicalVariant::units;  // P3.5's
    const bool by_row = v == TypicalVariant::rows || v == TypicalVariant::rows_ranges;
    s->ds_ = std::make_unique<DampedStrings<T>>(
        typical_strings(v), kRows, true, 0.0, by_row ? StringOrder::by_row : StringOrder::source,
        kSceneParticipants, typical_split(v, seed), large ? kLargeBoardModes : DampedStrings<T>::kBoardModes,
        typical_options(v));
    DampedStrings<T>& ds = *s->ds_;
    if (!ds.ok || !ds.cluster.prepared()) return nullptr;
    s->length_ = length;
    s->samples_ = length == Length::quick ? 4800 : length == Length::tsan ? 256 : 24000;
    if (large) s->samples_ = length == Length::quick ? 1600 : length == Length::tsan ? 128 : 12000;
    if (forms) s->samples_ = length == Length::quick ? 1200 : length == Length::tsan ? 192 : 12000;
    if (v == TypicalVariant::rows_ranges && length == Length::quick) s->samples_ = 2400;  // one ramp each way
    std::vector<Event>& ev = s->events_;
    if (v == TypicalVariant::pedal || v == TypicalVariant::rows_ranges) {
      if (length == Length::tsan) {
        ev.push_back(Event{0, EventKind::pedal, 0, 0, 0.5});
        ev.push_back(Event{32, EventKind::pedal, 0, 0, 0.0});
        for (int j = 0; j < 6; ++j) ev.push_back(Event{64 + 32 * j, EventKind::pedal, 0, 0, (j + 1) / 6.0});
      } else {
        for (std::int64_t t0 = 0; t0 < s->samples_; t0 += 2400) {
          for (int j = 0; j < 4; ++j)
            ev.push_back(Event{t0 + 32 * j, EventKind::pedal, 0, 0, 0.75 - 0.25 * j});
          for (int j = 0; j < 16; ++j)
            ev.push_back(Event{t0 + 960 + 32 * j, EventKind::pedal, 0, 0, (j + 1) / 16.0});
        }
      }
    } else if (v != TypicalVariant::plain && !by_row) {  // the variants with efforts
      Draw d(seed);
      const auto two = [&ds](int str) {
        return ds.strings[static_cast<std::size_t>(str)]->interior_ports() > 1;
      };
      const int n = static_cast<int>(ds.strings.size());
      effort_events(ev, d, 0, s->samples_, n, kRows, two);
      if (v == TypicalVariant::nonfinite || v == TypicalVariant::split || v == TypicalVariant::split_ports4) {
        int str = static_cast<int>(d.below(n));
        int times = 1;
        // Split strings': a non-finite effort's free pass is the whole segment's, one unit's work, and a
        // second unit that ran it too would race. ThreadSanitizer sees that only where a worker takes one of
        // two units: so the string is one of two mode ranges or more (over 16 modes: two blocks of its
        // kernels at least), and the effort comes 16 times, every third sample, over several jobs and caps.
        if (v != TypicalVariant::nonfinite) {
          times = 16;
          while (ds.strings[static_cast<std::size_t>(str)]->bank().modes() <= 16) str = (str + 1) % n;
        }
        for (int k = 0; k < times; ++k)
          ev.push_back(Event{s->samples_ * 3 / 4 + 3 * k, EventKind::string_effort, str, 0,
                             std::numeric_limits<double>::quiet_NaN()});
      }
      sort_events(ev);
    }
    Parts<T>& p = s->parts_;
    p.clusters = {&ds.cluster};
    p.banks = {&ds.board};
    for (const auto& str : ds.strings) p.strings.push_back(str.get());
    p.dampers = {DamperPart<T>{&ds.drv, static_cast<int>(ds.strings.size())}};
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    DampedStrings<T>& ds = *ds_;
    switch (e.kind) {
      case EventKind::pedal:
        return pedal_to(ds.drv, e.value);
      case EventKind::bank_effort:
        if (!takes_effort(e)) return false;
        ds.cluster.external_bank_effort(e.a, e.b, e.value);
        return true;
      case EventKind::string_effort:
        if (!takes_effort(e)) return false;
        ds.cluster.external_string_effort(e.a, e.b, e.value);
        return true;
      default:
        return false;
    }
  }
  void step(bool audit) noexcept override {
    if (audit)
      ds_->cluster.template step<true>();
    else
      ds_->cluster.template step<false>();
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &ds_->cluster; }
  /// A board effort on bank 0's rows, a string effort on one of a string's interior ports.
  [[nodiscard]] bool takes_effort(const Event& e) const noexcept override {
    const DampedStrings<T>& ds = *ds_;
    if (e.kind == EventKind::bank_effort) return e.a == 0 && e.b >= 0 && e.b < kRows;
    if (e.kind != EventKind::string_effort) return false;
    return e.a >= 0 && e.a < static_cast<int>(ds.strings.size()) && e.b >= 0 &&
           e.b < ds.strings[static_cast<std::size_t>(e.a)]->interior_ports();
  }

  /// The scene's cluster and its strings' specs (the library's own tests).
  [[nodiscard]] const DampedStrings<T>& strings() const noexcept { return *ds_; }

 private:
  static constexpr int kRows = 32;
  TypicalScene() = default;

  const char* name_ = "";
  std::unique_ptr<DampedStrings<T>> ds_;
};

// ---- 3: wired and its row-ordered variant ----------------------------------------------------------

/// bench_core's wired scene (BM_PianoScaleTwoAxisWired/230/48/1, PianoScaleWired): 230 synthetic
/// strings x 2 polarizations at a 48-mode cap (13,947 modes with the board's 81) on the board
/// stand-in's two-axis bridge with its 32 high-band elements, the 32-line FDN tail and the two mics,
/// every string's first mode at velocity 1e-3. A sample: the cluster's step, the elements' drive
/// into the FDN, its step, the mics' radiation. Quick 4,800, TSan 256, full 24,000; no events.
/// wired_rows: the same strings sorted by host row (the vertical rows', then the horizontal ones').
/// wired_ranges: wired with its board split 5 x 7 for the job path, uneven in modes (81) and ports, so
/// that the elements' scatter runs inside every port range.
template <class T>
class WiredScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(bool by_row, const char* name, Length length, std::uint64_t /*seed*/,
                                         BoardSplit split = {}) {
    auto s = std::unique_ptr<WiredScene>(new WiredScene());
    s->name_ = name;
    s->w_ = std::make_unique<PianoScaleWired<T>>(
        230, 48, true, by_row ? StringOrder::by_row : StringOrder::source, kSceneParticipants, split);
    PianoScaleWired<T>& w = *s->w_;
    if (!w.ok || !w.tail.ready() || w.br.mics() < 1) return nullptr;
    s->length_ = length;
    s->samples_ = length == Length::quick ? 4800 : length == Length::tsan ? 256 : 24000;
    Parts<T>& p = s->parts_;
    p.clusters = {&w.cluster};
    for (const auto& str : w.strings) p.strings.push_back(str.get());
    p.bridges = {&w.br};
    p.tails = {&w.tail};
    p.double_outputs = {std::span<const double>(s->mics_, static_cast<std::size_t>(w.br.mics()))};
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& /*e*/) noexcept override { return false; }
  void step(bool audit) noexcept override {
    if (audit)
      w_->cluster.template step<true>();
    else
      w_->cluster.template step<false>();
    after_step(audit);
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &w_->cluster; }
  /// The elements' drive into the FDN, its step, then the mics' radiation from the board's modes.
  void after_step(bool audit) noexcept override {
    PianoScaleWired<T>& w = *w_;
    w.br.drive_fdn(w.tail);
    if (audit)
      w.tail.template step<true>();
    else
      w.tail.template step<false>();
    w.br.radiate(mics_);
  }

  [[nodiscard]] const PianoScaleWired<T>& wired() const noexcept { return *w_; }

 private:
  WiredScene() = default;

  const char* name_ = "";
  std::unique_ptr<PianoScaleWired<T>> w_;
  double mics_[kMaxBoardMics] = {};
};

// ---- 5, 6, 9: the piano proxy ------------------------------------------------------------------------

/// Which proxy scene.
enum class ProxyVariant : std::uint8_t {
  keys8,          ///< hammers on the 8 held keys, the profile study's undetuned strings
  keys8_detuned,  ///< the same with the review's detuned strings
  keys8_efforts,  ///< keys8_detuned with string and board efforts at random samples
  keys8_split,    ///< the same with every string split for the job path (P3.5)
  keys8_pedal,    ///< keys8_detuned, its strings by row, the dampers on a pedal released during the chord
                  ///< (P3.6); without the added partial, so that the release changes the bridge's matrix
  chord88,        ///< hammers on all 88 keys (detuned), the 8 held keys struck: the ff chord
  top88,          ///< hammers on all 88 keys (detuned), the top ten (C8 down) struck
};

/// The review's piano proxy (proxy.hpp: ProxyPiano), its struck keys thrown at velocity 127 (ff)
/// together, the backcheck after every sample, and a string's port impedance changed by +-0.2% at
/// random samples (mean gap 64; set_string_impedance, committed at the next tick: the review's
/// impedance changes at ticks). The 8-key scenes: quick 4,800 samples, struck at 0 and 2,400; full
/// 24,000, struck every 2,400 (the review's runs: 1,702 contact samples detuned, 1,648 not, at most
/// 23 live contacts); TSan 512, struck at 0 and again at 448, after the first throw's last catch (at
/// 360; the first at 196). The 88-hammer scenes: quick 2,400, struck at 0 and 1,200; full 24,000,
/// every 2,400; TSan: the chord's as the 8-key ones', the top ten's 256, struck at 0 and 192 (caught
/// at 145-163). keys8_efforts adds string and board efforts at random samples (effort_events), and
/// keys8_split is its run with every string split (quick 2,400 samples, struck at 0 and 1,200).
/// keys8_pedal's strings are sorted by host row, and it has no impedance changes: the pedal is down at each
/// strike (every damper but the held keys' lifted), comes up over the 16 ticks after it (engagement 1/16 ..
/// 1, a host update of the damped strings' rows at each, the first of them while contacts are live) and goes
/// down again over the 4 ticks before the next strike; quick 2,400 samples, struck at 0 and 1,216; full
/// 24,000, every 2,400; TSan 512, struck at 0 and 448, the release over 8 ticks.
template <class T>
class ProxyScene final : public Scene<T> {
 public:
  static constexpr int kTop[10] = {99, 100, 101, 102, 103, 104, 105, 106, 107, 108};

  /// by_row: the strings sorted by host row (keys8_pedal's always are; the library's others are not: the
  /// runner of bench/bdsm_threads asks).
  static std::unique_ptr<Scene<T>> build(ProxyVariant v, const char* name, Length length, std::uint64_t seed,
                                         bool by_row = false) {
    auto s = std::unique_ptr<ProxyScene>(new ProxyScene());
    s->name_ = name;
    const bool all = v == ProxyVariant::chord88 || v == ProxyVariant::top88;
    const bool split = v == ProxyVariant::keys8_split;
    const bool pedal = v == ProxyVariant::keys8_pedal;
    StringOptions options;
    if (split) options.mode_ranges = options.port_ranges = 2;
    s->piano_ =
        std::make_unique<ProxyPiano<T>>(all, v != ProxyVariant::keys8, kSceneParticipants, options, pedal,
                                        pedal || by_row ? StringOrder::by_row : StringOrder::source);
    ProxyPiano<T>& pp = *s->piano_;
    if (!pp.ok) return nullptr;
    s->length_ = length;
    std::int64_t period = 2400;
    std::int64_t restrike = 2400;
    if (length == Length::tsan) {
      s->samples_ = v == ProxyVariant::top88 ? 256 : 512;
      restrike = v == ProxyVariant::top88 ? 192 : 448;
    } else if (length == Length::quick) {
      const bool half = all || split || pedal;
      s->samples_ = half ? 2400 : 4800;
      restrike = pedal ? 1216 : half ? 1200 : 2400;  // the pedal's: on a tick, as its ramps
    } else {
      s->samples_ = 24000;
    }
    std::vector<Event>& ev = s->events_;
    // The pedal around the strike at t: down with it at the run's start (else by the ramp before it), up over
    // the ticks after it.
    const std::int64_t next = length == Length::full ? period : restrike;
    const int up = length == Length::tsan ? 8 : 16;
    const auto pedal_around = [&](std::int64_t t) {
      if (t == 0) ev.push_back(Event{0, EventKind::pedal, 0, 0, 0.0});
      for (int j = 1; j <= up; ++j)
        ev.push_back(Event{t + 32 * j, EventKind::pedal, 0, 0, static_cast<double>(j) / up});
      for (int j = 1; j <= 4; ++j)
        ev.push_back(Event{t + next - 32 * (5 - j), EventKind::pedal, 0, 0, 1.0 - 0.25 * j});
    };
    const auto strike_set = [&](std::int64_t t) {
      if (pedal) pedal_around(t);
      if (v == ProxyVariant::top88) {
        for (const int note : kTop) ev.push_back(strike_at(t, note - 21, 127.0));
      } else {
        for (const int note : kHeldKeys) ev.push_back(strike_at(t, note - 21, 127.0));
      }
    };
    if (length == Length::full) {
      for (std::int64_t t = 0; t < s->samples_; t += period) strike_set(t);
    } else {
      strike_set(0);
      strike_set(restrike);
    }
    std::erase_if(ev, [&s](const Event& e) { return e.sample >= s->samples_; });  // a ramp past the end
    Draw d(seed);
    const int n = static_cast<int>(pp.strings.size());
    for (std::int64_t t = static_cast<std::int64_t>(d.below(64)); !pedal && t < s->samples_;
         t += 16 + static_cast<std::int64_t>(d.below(97)))
      ev.push_back(Event{t, EventKind::impedance, static_cast<int>(d.below(static_cast<std::uint64_t>(n))), 0,
                         1.0 + 0.002 * d.sign()});
    if (v == ProxyVariant::keys8_efforts || split) {
      const auto two = [&pp](int str) {
        return pp.strings[static_cast<std::size_t>(str)]->interior_ports() > 1;
      };
      effort_events(ev, d, 0, s->samples_, n, pp.br.board().ports(), two);
    }
    sort_events(ev);
    Parts<T>& p = s->parts_;
    p.clusters = {&pp.cluster};
    for (const auto& h : pp.hammers) {
      p.banks.push_back(h.get());
      p.hammers.push_back(h.get());
    }
    for (const auto& k : pp.keys) p.key_hammers.push_back(k.hammer);
    for (const auto& str : pp.strings) p.strings.push_back(str.get());
    p.bridges = {&pp.br};
    if (pedal) p.dampers = {DamperPart<T>{&pp.drv, static_cast<int>(pp.strings.size())}};
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    ProxyPiano<T>& pp = *piano_;
    switch (e.kind) {
      case EventKind::pedal:
        return pedal_to(pp.drv, e.value);
      case EventKind::strike: {
        typename ProxyPiano<T>::Key* k = pp.key(e.a);
        if (k == nullptr) return false;
        const double speed = k->spec.speed_for_velocity(e.value);
        if (!(speed > 0.0 && speed <= HammerSpec::kMaxSpeedMps)) return false;
        pp.strike(*k, speed);
        return true;
      }
      case EventKind::impedance:
        if (e.a < 0 || e.a >= static_cast<int>(pp.strings.size())) return false;
        return pp.cluster.set_string_impedance(
                   e.a, pp.strings[static_cast<std::size_t>(e.a)]->Z() * e.value) == Status::ok;
      case EventKind::bank_effort:
        if (!takes_effort(e)) return false;
        pp.cluster.external_bank_effort(e.a, e.b, e.value);
        return true;
      case EventKind::string_effort:
        if (!takes_effort(e)) return false;
        pp.cluster.external_string_effort(e.a, e.b, e.value);
        return true;
      default:
        return false;
    }
  }
  void step(bool audit) noexcept override {
    if (audit)
      piano_->cluster.template step<true>();
    else
      piano_->cluster.template step<false>();
    after_step(audit);
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &piano_->cluster; }
  /// The backcheck: every hammer moving away and far enough from its strings caught.
  void after_step(bool /*audit*/) noexcept override { piano_->catch_all(); }
  /// A board effort on the board's ports, a string effort on one of a string's interior ports.
  [[nodiscard]] bool takes_effort(const Event& e) const noexcept override {
    const ProxyPiano<T>& pp = *piano_;
    if (e.kind == EventKind::bank_effort)
      return e.a == pp.board_bank && e.b >= 0 && e.b < pp.br.board().ports();
    if (e.kind != EventKind::string_effort) return false;
    return e.a >= 0 && e.a < static_cast<int>(pp.strings.size()) && e.b >= 0 &&
           e.b < pp.strings[static_cast<std::size_t>(e.a)]->interior_ports();
  }

  [[nodiscard]] const ProxyPiano<T>& piano() const noexcept { return *piano_; }

 private:
  ProxyScene() = default;

  const char* name_ = "";
  std::unique_ptr<ProxyPiano<T>> piano_;
};

// ---- several damped sub-stepped keys on one host (A5's shape) ----------------------------------------

/// Four damped sub-stepped keys on one host, built on the Cluster API as test_substep_dampers.cpp
/// builds its groups, on KeyChord's shape (the board stand-in's two-axis bridge with its high-band
/// elements; each key's strings on its segment, each polarization on its own row, weight 1): MIDI
/// 43, 60, 72 and 89 (G2-F6, the damped and sub-stepped set at 48 kHz of ADR-0003 4.6), each at two
/// steps a sample, its hammer, strings (hammer, pickup and damper ports), contacts and fast
/// cluster in its SubstepGroup, the table's damper on every string, one DamperDriver on the host
/// (damper k: key k's strings). KeyChord refuses a damper; today only T4's random scenes have this.
/// One cycle of 2,880 samples: key k lifted at once and struck at 24 k (velocity 80 + 10 k), so
/// that their contacts overlap and one host step runs several groups; key 0's damper engaged at 96
/// and key 1's half at 160, while the others are in contact; keys lifted and struck again at
/// 1,440 + 12 k, key 2's damper engaged at 1,500 mid-run; every damper down at 2,400 + 16 k. Quick:
/// one cycle; full: ten. TSan: 864 samples: the strikes and the engagements of 0-160, the catches
/// (at 237, 313, 410 and 693, MIDI 89 to 43), the restrikes at 720 + 12 k, key 2 engaged at 768,
/// every damper down at 800 + 16 k.
template <class T>
class SharedKeysScene final : public Scene<T> {
 public:
  static constexpr int kKeys = 4;
  static constexpr int kNotes[kKeys] = {43, 60, 72, 89};
  static constexpr int kPorts = 3;  // hammer, pickup, damper

  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t /*seed*/) {
    return build_split(length, "shared_keys", BoardSplit{});
  }
  /// As build, the board split for the job path as `split` says.
  static std::unique_ptr<Scene<T>> build_split(Length length, const char* name, BoardSplit split) {
    auto s = std::unique_ptr<SharedKeysScene>(new SharedKeysScene());
    s->name_ = name;
    s->split_ = split;
    if (!s->init()) return nullptr;
    s->length_ = length;
    if (length == Length::tsan) {
      s->samples_ = 864;
      s->opening(0);
      for (int k = 0; k < kKeys; ++k) s->lift_strike(720 + 12 * k, k, 100.0 - 10.0 * k);
      s->events_.push_back(Event{768, EventKind::damper, 2, 0, 1.0});
      for (int k = 0; k < kKeys; ++k) s->events_.push_back(Event{800 + 16 * k, EventKind::damper, k, 0, 1.0});
    } else {
      const int cycles = length == Length::full ? 10 : 1;
      s->samples_ = 2880 * cycles;
      for (int c = 0; c < cycles; ++c) {
        const std::int64_t t0 = 2880 * c;
        s->opening(t0);
        for (int k = 0; k < kKeys; ++k) s->lift_strike(t0 + 1440 + 12 * k, k, 100.0 - 10.0 * k);
        s->events_.push_back(Event{t0 + 1500, EventKind::damper, 2, 0, 1.0});
        for (int k = 0; k < kKeys; ++k)
          s->events_.push_back(Event{t0 + 2400 + 16 * k, EventKind::damper, k, 0, 1.0});
      }
    }
    sort_events(s->events_);
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    if (e.a < 0 || e.a >= kKeys) return false;
    switch (e.kind) {
      case EventKind::strike:
        return strike(e.a, spec_[e.a].hammer.speed_for_velocity(e.value));
      case EventKind::damper:
        (void)drv_.set_engagement(e.a, e.value);
        return true;
      case EventKind::damper_lift:
        return drv_.lift_now(e.a) == Status::ok;
      default:
        return false;
    }
  }
  void step(bool audit) noexcept override {
    if (audit)
      host_.template step<true>();
    else
      host_.template step<false>();
    after_step(audit);
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &host_; }
  /// Every key's backcheck in key order, then the output: the board's volume velocity (or its port 0's
  /// end flow), times 4.
  void after_step(bool /*audit*/) noexcept override {
    for (int k = 0; k < kKeys; ++k) catch_hammer(k);
    const double v = br_.volume_velocity_available() ? br_.volume_velocity() : br_.board().flow_end(0);
    out_ = static_cast<float>(4.0 * v);
  }

  [[nodiscard]] const Cluster<T>& host() const noexcept { return host_; }
  [[nodiscard]] int substeps(int k) const noexcept { return spec_[k].substeps; }

 private:
  SharedKeysScene() = default;

  bool init() {
    const BoardStandinSpec standin = default_board_standin();
    HeapArena probe(StandinBoard::required_bytes(standin));
    StandinBoard sizing;
    if (sizing.init(probe, standin) != Status::ok) return false;
    const BoardDescription d0 = sizing.description();
    HighBandElement el[2 * ModalBank<T>::kMaxPorts];
    const int ne = default_high_band(d0, kSceneFs, el);
    typename Cluster<T>::Capacity hc;
    hc.banks = 1;
    hc.strings = 0;
    hc.ports = 0;
    hc.junctions = 0;
    hc.contacts = 0;
    hc.terms = 0;
    hc.host_ports = 2 * ModalBank<T>::kMaxPorts;
    hc.substep_groups = kKeys;
    set_participant_bound(hc, kSceneParticipants);  // the host's; the fast clusters' stay at the default
    set_range_room(hc, split_);
    std::size_t bytes = StandinBoard::required_bytes(standin) + TwoAxisBridge<T>::required_bytes(d0, ne);
    int strings = 0;
    for (int k = 0; k < kKeys; ++k) {
      StringKeySpec& ks = spec_[k];
      ks = default_piano_key(kNotes[k], kSceneFs);
      ks.damper = default_piano_damper(kNotes[k]);
      ks.substeps = 2;  // a number of the scene's: the table's moves with the board and the strings
      if (!ks.damper.has_damper) return false;
      const int ns = 2 * ks.unison;
      hc.strings += ns;
      strings += ns;
      int modes = 0;
      for (int i = 0; i < ns; ++i) {
        const int m = string_mode_count(StringKey<T>::polarized(ks, i / 2, i % 2), kSceneFs);
        bytes += CBString<T>::required_bytes(m, kPorts);
        modes += m;
      }
      typename Cluster<T>::Capacity fc;
      fc.banks = 1;
      fc.strings = ns;
      fc.ports = 1 + ns;
      fc.junctions = 0;
      fc.contacts = ks.unison;
      fc.terms = 3 * ks.unison;
      fc.host_ports = 0;
      fast_cap_[k] = fc;
      modes_[k] = modes;
      bytes += ModalBank<T>::required_bytes(1, 1) + Cluster<T>::required_bytes(fc) +
               SubstepGroup<T>::required_bytes(modes, ks.substeps, modes) + 8 * Arena::kAlign;
    }
    bytes +=
        Cluster<T>::required_bytes(hc) + DamperDriver<T>::required_bytes(strings, kKeys) + 16 * Arena::kAlign;
    arena_ = std::make_unique<HeapArena>(bytes);
    if (standin_.init(*arena_, standin) != Status::ok) return false;
    const BoardDescription d = standin_.description();
    if (br_.init(*arena_, d, kSceneFs, std::span<const HighBandElement>(el, static_cast<std::size_t>(ne))) !=
        Status::ok)
      return false;
    if (host_.init(*arena_, hc, kSceneFs) != Status::ok) return false;
    const int ib = host_.add_bank(&br_.board());
    if (!ask_split(host_, ib, split_)) return false;
    if (drv_.init(*arena_, host_, strings, kKeys) != Status::ok) return false;
    for (int k = 0; k < kKeys; ++k)
      if (!build_key(k, ib, d)) return false;
    drv_.attach();
    if (host_.prepare() != Status::ok) return false;  // prepares the fast clusters too
    for (int k = 0; k < kKeys; ++k)
      for (int i = 0; i < spec_[k].unison; ++i)
        fast_[k].set_contact_compression(contacts_[k][i], -spec_[k].hammer.catch_distance_m);
    Parts<T>& p = this->parts_;
    p.clusters.push_back(&host_);
    for (int k = 0; k < kKeys; ++k) p.clusters.push_back(&fast_[k]);
    for (int k = 0; k < kKeys; ++k) {
      p.banks.push_back(&hammers_[k]);
      p.hammers.push_back(&hammers_[k]);
      p.key_hammers.push_back(&hammers_[k]);
    }
    for (int k = 0; k < kKeys; ++k)
      for (int i = 0; i < 2 * spec_[k].unison; ++i) p.strings.push_back(&strings_[k][i]);
    p.bridges = {&br_};
    p.dampers = {DamperPart<T>{&drv_, strings}};
    p.float_outputs = {std::span<const float>(&out_, 1)};
    return true;
  }

  bool build_key(int k, int ib, const BoardDescription& d) {
    const StringKeySpec& ks = spec_[k];
    const int K = ks.substeps;
    const double fs_fast = K * kSceneFs;
    ModalBank<T>& hammer = hammers_[k];
    if (hammer.init(*arena_, 1, 1, fs_fast) != Status::ok) return false;
    ModeCoeffs hc;
    if (design_rigid_body(ks.hammer.mass_kg, fs_fast, hc) != Status::ok) return false;
    hammer.set_mode(0, hc);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    const double pos[kPorts] = {ks.hammer.strike_position, ks.pickup_position, ks.damper.position};
    for (int i = 0; i < 2 * ks.unison; ++i) {
      const StringPhysics sp = StringKey<T>::polarized(ks, i / 2, i % 2);
      CBString<T>& str = strings_[k][i];
      if (str.init(*arena_, string_mode_count(sp, kSceneFs), kPorts, fs_fast) != Status::ok) return false;
      if (configure_cb_string(str, sp, std::span<const double>(pos, kPorts)) != Status::ok) return false;
      if (ks.hammer.width_m > 0.0 &&
          set_span_port(str, sp, 0, ks.hammer.strike_position, ks.hammer.width_m) != Status::ok)
        return false;
      c_full_[k][i] = damper_c_for_t60(sp, ks.damper.position, ks.damper.width_m, ks.damper.t60_s);
      if (configure_damper(str, sp, 2, ks.damper, c_full_[k][i]) != Status::ok) return false;
    }
    Cluster<T>& fast = fast_[k];
    if (fast.init(*arena_, fast_cap_[k], fs_fast) != Status::ok) return false;
    if (groups_[k].init(*arena_, &fast, K, modes_[k], modes_[k]) != Status::ok) return false;
    const int ph = fast.bank_port(fast.add_bank(&hammer), 0);
    const int gi = host_.add_substep_group(&groups_[k]);
    if (gi < 0) return false;
    const int seg = board_segment_of_note(d, ks.midi_note);
    for (int i = 0; i < ks.unison; ++i) {
      const int sv = fast.add_string(&strings_[k][2 * i]);
      const int sh = fast.add_string(&strings_[k][2 * i + 1]);
      if (sv < 0 || sh < 0) return false;
      const int ov = host_.add_substep_string(gi, sv, ib, br_.vertical_port(seg), 1.0);
      const int oh = host_.add_substep_string(gi, sh, ib, br_.horizontal_port(seg), 1.0);
      if (ov < 0 || oh < 0) return false;
      if (drv_.add_string(k, ov, &strings_[k][2 * i], c_full_[k][2 * i]) != Status::ok ||
          drv_.add_string(k, oh, &strings_[k][2 * i + 1], c_full_[k][2 * i + 1]) != Status::ok)
        return false;
      Term row[3];
      TwoAxisBridge<T>::hammer_row(ph, fast.string_port(sv, 0), fast.string_port(sh, 0),
                                   ks.hammer.horizontal_fraction, row);
      contacts_[k][i] = fast.add_contact(row, ks.hammer.felt_law());
      if (contacts_[k][i] < 0) return false;
    }
    return true;
  }

  // The schedule's opening: key k lifted and struck at t0 + 24 k; key 0's damper engaged at
  // t0 + 96 and key 1's half at t0 + 160.
  void opening(std::int64_t t0) {
    for (int k = 0; k < kKeys; ++k) lift_strike(t0 + 24 * k, k, 80.0 + 10.0 * k);
    this->events_.push_back(Event{t0 + 96, EventKind::damper, 0, 0, 1.0});
    this->events_.push_back(Event{t0 + 160, EventKind::damper, 1, 0, 0.5});
  }
  void lift_strike(std::int64_t t, int k, double velocity) {
    this->events_.push_back(Event{t, EventKind::damper_lift, k, 0, 0.0});
    this->events_.push_back(strike_at(t, k, velocity));
  }

  // KeyChord::strike on key k's fast cluster.
  bool strike(int k, double speed) noexcept {
    if (!(speed > 0.0 && speed <= HammerSpec::kMaxSpeedMps)) return false;
    Cluster<T>& cc = fast_[k];
    const double gap = 2.0 * speed / kSceneFs;
    double dmax = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < spec_[k].unison; ++i)
      dmax = std::fmax(dmax, cc.contact_state(contacts_[k][i]).compression);
    for (int i = 0; i < spec_[k].unison; ++i) {
      const double dd = cc.contact_state(contacts_[k][i]).compression;
      cc.set_contact_compression(contacts_[k][i], dd - dmax - gap);
    }
    hammers_[k].set_state(0, 0.0, speed);
    caught_[k] = false;
    return true;
  }
  // KeyChord's backcheck.
  void catch_hammer(int k) noexcept {
    if (caught_[k]) return;
    if (hammers_[k].velocity(0) >= 0.0) return;
    for (int i = 0; i < spec_[k].unison; ++i)
      if (fast_[k].contact_state(contacts_[k][i]).compression > -spec_[k].hammer.catch_distance_m) return;
    hammers_[k].set_state(0, 0.0, 0.0);
    caught_[k] = true;
  }

  const char* name_ = "shared_keys";
  BoardSplit split_;
  std::unique_ptr<HeapArena> arena_;
  StringKeySpec spec_[kKeys];
  typename Cluster<T>::Capacity fast_cap_[kKeys];
  int modes_[kKeys] = {};
  StandinBoard standin_;
  TwoAxisBridge<T> br_;
  Cluster<T> host_;
  ModalBank<T> hammers_[kKeys];
  CBString<T> strings_[kKeys][2 * StringKeySpec::kMaxUnison];
  double c_full_[kKeys][2 * StringKeySpec::kMaxUnison] = {};
  Cluster<T> fast_[kKeys];
  SubstepGroup<T> groups_[kKeys];
  DamperDriver<T> drv_;
  int contacts_[kKeys][StringKeySpec::kMaxUnison] = {};
  bool caught_[kKeys] = {true, true, true, true};
  float out_ = 0.0f;
};

// ---- a retune: parametric work at a host update ------------------------------------------------------

/// A host update whose commit hook changes strings' tensions, so that it books nonzero parametric
/// work (ADR-0002 3.6; a damper's update books none and leaves the energy as it was: cluster.hpp's
/// ClusterAudit::parametric_work), and only this scene can show an energy taken on the wrong side
/// of the host update. Twelve keys from A1 to D#7 (every 6th note from 33, their first unison
/// string's two polarizations: 24 strings, rows 0-7 vertical, the horizontal polarizations on the
/// vertical rows at weight sqrt(0.1)) in one StringLayout on a 64-mode, 8-row board, every string's
/// first mode at velocity 1e-3. A retune event (string a's tension times `value`, 1 +- 0.5-2%)
/// designs the string's new modes and K_bb at once and stages its commit; the scene's commit hook
/// sets them and re-prepares the string at the next tick. The cluster's clock starts at 1, so that
/// its ticks fall on odd samples, which Leg B's digest audits: their parametric work is booked.
/// Retunes at random samples (mean gap 160; 96 in the TSan cut): quick 4,800 samples, TSan 256,
/// full 24,000.
template <class T>
class RetuneScene final : public Scene<T> {
 public:
  static constexpr int kRows = 8;
  static constexpr int kBoardModes = 64;
  static constexpr int kStrings = 24;

  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t seed) {
    auto s = std::unique_ptr<RetuneScene>(new RetuneScene());
    if (!s->init()) return nullptr;
    s->length_ = length;
    s->samples_ = length == Length::quick ? 4800 : length == Length::tsan ? 256 : 24000;
    Draw d(seed);
    const std::int64_t gap = length == Length::tsan ? 32 : 64;  // the cut's retunes compressed
    for (std::int64_t t = 1 + static_cast<std::int64_t>(d.below(static_cast<std::uint64_t>(gap)));
         t < s->samples_;
         t += gap + static_cast<std::int64_t>(d.below(static_cast<std::uint64_t>(2 * gap + 65)))) {
      const int str = static_cast<int>(d.below(kStrings));
      s->events_.push_back(Event{t, EventKind::retune, str, 0, 1.0 + d.sign() * (0.005 + 0.015 * d.unit())});
    }
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return "retune"; }
  bool apply(const Event& e) noexcept override {
    if (e.kind != EventKind::retune || e.a < 0 || e.a >= kStrings || !(e.value > 0.5 && e.value < 2.0))
      return false;
    const auto i = static_cast<std::size_t>(e.a);
    StringPhysics sp = sp_[i];
    sp.tension_n *= e.value;
    CBString<T>& str = *strings_[i];
    const double m = 0.5 * string_mu(sp) * sp.length_m;
    for (int k = 0; k < str.bank().modes(); ++k) {
      const int n = k + 1;
      if (design_resonant_mode(string_mode_freq(sp, n), string_mode_decay(sp, n), m, kSceneFs,
                               coeffs_[i][static_cast<std::size_t>(k)]) != Status::ok)
        return false;
    }
    sp_[i] = sp;
    kbb_[i] = sp.tension_n / sp.length_m;
    pending_[i] = 1;
    return cluster_.stage_string_update(e.a) == Status::ok;
  }
  void step(bool audit) noexcept override {
    if (audit)
      cluster_.template step<true>();
    else
      cluster_.template step<false>();
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &cluster_; }

 private:
  RetuneScene() = default;

  bool init() {
    typename StringLayout<T>::Capacity lc{kStrings, 0, 2};
    for (int i = 0; i < kStrings; ++i) {
      const StringKeySpec ks = default_piano_key(33 + 6 * (i / 2), kSceneFs);
      sp_.push_back(ks.strings[0]);
      lc.modes += string_mode_count(ks.strings[0], kSceneFs);
    }
    typename Cluster<T>::Capacity cap{.banks = 1,
                                      .strings = kStrings,
                                      .ports = 1,
                                      .junctions = 0,
                                      .contacts = 0,
                                      .terms = 1,
                                      .host_ports = kRows};
    set_participant_bound(cap, kSceneParticipants);
    arena_ = std::make_unique<HeapArena>(ModalBank<T>::required_bytes(kBoardModes, kRows) +
                                         StringLayout<T>::required_bytes(lc) +
                                         Cluster<T>::required_bytes(cap) + 65536);
    if (board_.init(*arena_, kBoardModes, kRows, kSceneFs) != Status::ok ||
        layout_.init(*arena_, lc) != Status::ok || cluster_.init(*arena_, cap, kSceneFs) != Status::ok)
      return false;
    make_damper_board(board_, kBoardModes, kRows, false);
    (void)cluster_.add_bank(&board_);
    for (int i = 0; i < kStrings; ++i) {
      auto str = std::make_unique<CBString<T>>();
      const auto si = static_cast<std::size_t>(i);
      if (str->init(layout_, string_mode_count(sp_[si], kSceneFs), 1, kSceneFs) != Status::ok) return false;
      const double pos[1] = {0.125};
      if (configure_cb_string(*str, sp_[si], pos) != Status::ok) return false;
      if (cluster_.add_string(str.get(), 0, (i / 2) % kRows, i % 2 == 0 ? 1.0 : std::sqrt(0.1)) != i)
        return false;
      coeffs_.emplace_back(static_cast<std::size_t>(str->bank().modes()));
      strings_.push_back(std::move(str));
    }
    kbb_.assign(kStrings, 0.0);
    pending_.assign(kStrings, 0);
    cluster_.set_string_commit_hook(&RetuneScene::commit, this);
    if (cluster_.prepare() != Status::ok) return false;
    cluster_.set_sample_time(1);
    for (auto& str : strings_) str->bank().set_state(0, 0.0, 1e-3);
    Parts<T>& p = this->parts_;
    p.clusters = {&cluster_};
    p.banks = {&board_};
    for (const auto& str : strings_) p.strings.push_back(str.get());
    return true;
  }

  // The commit hook: string s takes its pending retune (its modes and K_bb, designed by apply()),
  // re-prepared as every hook leaves it.
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<RetuneScene*>(ctx);
    const auto i = static_cast<std::size_t>(s);
    if (self->pending_.data()[i] == 0) return;
    CBString<T>& str = *self->strings_.data()[i];
    const ModeCoeffs* c = self->coeffs_.data()[i].data();
    for (int k = 0; k < str.bank().modes(); ++k) str.bank().set_mode(k, c[k]);
    str.set_boundary(str.boundary_mass(), self->kbb_.data()[i]);
    (void)str.prepare();
    self->pending_.data()[i] = 0;
  }

  std::unique_ptr<HeapArena> arena_;
  ModalBank<T> board_;
  StringLayout<T> layout_;
  std::vector<std::unique_ptr<CBString<T>>> strings_;
  std::vector<StringPhysics> sp_;
  std::vector<std::vector<ModeCoeffs>> coeffs_;
  std::vector<double> kbb_;
  std::vector<std::uint8_t> pending_;
  Cluster<T> cluster_;
};

// ---- 10: subnormal -----------------------------------------------------------------------------------

/// A small cluster whose states and efforts sit near 64 x numeric_limits<T>::min(), so that its
/// results underflow into subnormals (for the floating-point state a worker copies: P3's FTZ and
/// DAZ; a natural decay never gets there in a test). Eight strings (MIDI 30 + 10 i, their first
/// unison string, one polarization; two of them damped, the dashpot engaged) in one StringLayout
/// on a 16-mode, 4-row board; every mode of every string and of the board starts at +-(1..4) x 64
/// min() in position and velocity (the strings' boundaries put on the board), and efforts of
/// +-(1..4) x 64 min() N land on random string and board ports at random samples (one in four).
/// Quick 960 samples, TSan 256, full 960 (read-tests.md 3.4: no full run of its own).
///
/// subnormal_split: the same with every string split for the job path (2 mode and 2 port ranges), and two
/// more strings on no row whose modes are constructed (flushed_lanes) so that under flush-to-zero every lane
/// of their first end flows is a sum of -0: with one string's modes in whole chunks the flows are -0, and the
/// other's segment's padding makes them +0 (string_layout.hpp's "Zero signs"). A port-range unit that skipped
/// the padding (mutant M23) gives -0 for both.
template <class T>
class SubnormalScene final : public Scene<T> {
 public:
  static constexpr int kRows = 4;
  static constexpr int kBoardModes = 16;
  static constexpr int kStrings = 8;      ///< the strings on the board's rows
  static constexpr int kConstructed = 2;  ///< subnormal_split's constructed ones, after them

  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t seed) {
    return build_as("subnormal", false, length, seed);
  }
  static std::unique_ptr<Scene<T>> build_split(Length length, std::uint64_t seed) {
    return build_as("subnormal_split", true, length, seed);
  }

 private:
  static std::unique_ptr<Scene<T>> build_as(const char* name, bool split, Length length, std::uint64_t seed) {
    auto s = std::unique_ptr<SubnormalScene>(new SubnormalScene());
    s->name_ = name;
    if (!s->init(split)) return nullptr;
    s->length_ = length;
    s->samples_ = length == Length::tsan ? 256 : 960;
    const double tiny = 64.0 * static_cast<double>(std::numeric_limits<T>::min());
    Draw d(seed);
    for (std::int64_t k = 0; k < s->samples_; ++k) {
      if (d.below(4) != 0) continue;
      const double v = d.sign() * static_cast<double>(1 + d.below(4)) * tiny;
      if (d.below(2) == 0) {
        const int str = static_cast<int>(d.below(kStrings));
        const int port = static_cast<int>(d.below(
            static_cast<std::uint64_t>(s->strings_[static_cast<std::size_t>(str)]->interior_ports())));
        s->events_.push_back(Event{k, EventKind::string_effort, str, port, v});
      } else {
        s->events_.push_back(Event{k, EventKind::bank_effort, 0, static_cast<int>(d.below(kRows)), v});
      }
    }
    return s;
  }

 public:
  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    switch (e.kind) {
      case EventKind::bank_effort:
        if (!takes_effort(e)) return false;
        cluster_.external_bank_effort(0, e.b, e.value);
        return true;
      case EventKind::string_effort:
        if (!takes_effort(e)) return false;
        cluster_.external_string_effort(e.a, e.b, e.value);
        return true;
      default:
        return false;
    }
  }
  void step(bool audit) noexcept override {
    if (audit)
      cluster_.template step<true>();
    else
      cluster_.template step<false>();
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &cluster_; }
  /// A board effort on bank 0's rows, a string effort on one of a string's interior ports.
  [[nodiscard]] bool takes_effort(const Event& e) const noexcept override {
    if (e.kind == EventKind::bank_effort) return e.a == 0 && e.b >= 0 && e.b < kRows;
    if (e.kind != EventKind::string_effort) return false;
    return e.a >= 0 && e.a < kStrings && e.b >= 0 &&
           e.b < strings_[static_cast<std::size_t>(e.a)]->interior_ports();
  }

 private:
  SubnormalScene() = default;

  const char* name_ = "";

  /// Modes of a constructed string: three chunks of the run kernels, and one mode less, a segment padded by
  /// one slot.
  static constexpr int constructed_modes(int i) noexcept { return 24 - i; }
  /// Every lane of the string's end flows after its first step a sum of -0 under flush-to-zero: every mode
  /// with q = +0, no coupling, decay 1/2 (v+ = v / 2, exactly) and y0 = 1; min the smallest normal number and
  /// L the kernels' chunk, chunk 0 with v = 3 min, chunk 1 with -3.5 min, both of weight 1, the rest with
  /// -3 min and weight +0. A lane adds 1.5 min, then -1.75 min: -0.25 min, subnormal, flushed to -0; the rest
  /// add +0 x (-1.5 min) = -0, and a padding slot +0 x +0 = +0 (test_string_ranges.cpp's construct_flushed).
  static void flushed_lanes(CBString<T>& str) {
    ModalBank<T>& b = str.bank();
    const auto L = static_cast<int>(ModalBank<T>::block_modes(b.ports()));
    const auto min = static_cast<double>(std::numeric_limits<T>::min());
    ModeCoeffs c;
    c.delta = 0.5;
    c.y0 = 1.0;
    c.mass = 1.0;
    constexpr double v[3] = {3.0, -3.5, -3.0};
    for (int n = 0; n < b.modes(); ++n) {
      const int chunk = std::min(n / L, 2);
      b.set_mode(n, c);
      for (int a = 0; a < b.ports(); ++a) b.set_weight(a, n, chunk < 2 ? 1.0 : 0.0);
      b.set_state(n, 0.0, v[chunk] * min);
    }
  }

  bool init(bool split) {
    const int constructed = split ? kConstructed : 0;
    StringOptions options;
    if (split) options.mode_ranges = options.port_ranges = 2;
    std::vector<StringPhysics> sp;
    std::vector<DamperKeySpec> dk;
    typename StringLayout<T>::Capacity lc{kStrings + constructed, 0, 3};
    for (int i = 0; i < constructed; ++i) lc.modes += constructed_modes(i);
    for (int i = 0; i < kStrings; ++i) {
      const int note = 30 + 10 * i;
      sp.push_back(default_piano_key(note, kSceneFs).strings[0]);
      DamperKeySpec dmp = default_piano_damper(note);
      dmp.has_damper = dmp.has_damper && (i == 2 || i == 5);
      dk.push_back(dmp);
      lc.modes += string_mode_count(sp.back(), kSceneFs);
    }
    typename Cluster<T>::Capacity cap{.banks = 1,
                                      .strings = kStrings + constructed,
                                      .ports = 1,
                                      .junctions = 0,
                                      .contacts = 0,
                                      .terms = 1,
                                      .host_ports = kRows};
    set_participant_bound(cap, kSceneParticipants);
    set_string_room(cap, cap.strings, options);
    arena_ = std::make_unique<HeapArena>(ModalBank<T>::required_bytes(kBoardModes, kRows) +
                                         StringLayout<T>::required_bytes(lc) +
                                         Cluster<T>::required_bytes(cap) + 65536);
    if (board_.init(*arena_, kBoardModes, kRows, kSceneFs) != Status::ok ||
        layout_.init(*arena_, lc) != Status::ok || cluster_.init(*arena_, cap, kSceneFs) != Status::ok)
      return false;
    make_damper_board(board_, kBoardModes, kRows, false);
    (void)cluster_.add_bank(&board_);
    for (int i = 0; i < kStrings; ++i) {
      const auto si = static_cast<std::size_t>(i);
      const bool damped = dk[si].has_damper;
      auto str = std::make_unique<CBString<T>>();
      if (str->init(layout_, string_mode_count(sp[si], kSceneFs), damped ? 2 : 1, kSceneFs) != Status::ok)
        return false;
      const double pos[2] = {0.125, dk[si].position};
      if (configure_cb_string(*str, sp[si], std::span<const double>(pos, damped ? 2 : 1)) != Status::ok)
        return false;
      if (cluster_.add_string(str.get(), 0, i % kRows, 1.0) != i) return false;
      if (damped) {
        const double c = damper_c_for_t60(sp[si], dk[si].position, dk[si].width_m, dk[si].t60_s);
        if (configure_damper(*str, sp[si], 1, dk[si], c) != Status::ok) return false;
      }
      strings_.push_back(std::move(str));
    }
    for (int i = 0; i < constructed; ++i) {
      // Designed as a string of that many modes first (its boundary's constants), its modes then replaced.
      auto str = std::make_unique<CBString<T>>();
      StringPhysics ph = default_piano_key(60, kSceneFs).strings[0];
      ph.max_modes = constructed_modes(i);
      const double pos[1] = {0.125};
      if (string_mode_count(ph, kSceneFs) != constructed_modes(i) ||
          str->init(layout_, constructed_modes(i), 1, kSceneFs) != Status::ok ||
          configure_cb_string(*str, ph, pos) != Status::ok)
        return false;
      if (cluster_.add_string(str.get()) != kStrings + i) return false;
      strings_.push_back(std::move(str));
    }
    if (!ask_string_forms(cluster_, kStrings + constructed, options) || cluster_.prepare() != Status::ok)
      return false;
    const double tiny = 64.0 * static_cast<double>(std::numeric_limits<T>::min());
    const auto at = [tiny](int n, int salt) {
      return ((n + salt) % 2 == 0 ? 1.0 : -1.0) * static_cast<double>(1 + (n + 3 * salt) % 4) * tiny;
    };
    for (int n = 0; n < board_.modes(); ++n) board_.set_state(n, at(n, 0), at(n, 1));
    for (int i = 0; i < kStrings; ++i) {
      ModalBank<T>& b = strings_[static_cast<std::size_t>(i)]->bank();
      for (int n = 0; n < b.modes(); ++n) b.set_state(n, at(n, 2 + i), at(n, 3 + i));
    }
    for (int i = 0; i < constructed; ++i) flushed_lanes(*strings_[static_cast<std::size_t>(kStrings + i)]);
    cluster_.sync_boundaries();
    Parts<T>& p = this->parts_;
    p.clusters = {&cluster_};
    p.banks = {&board_};
    for (const auto& str : strings_) p.strings.push_back(str.get());
    return true;
  }

  std::unique_ptr<HeapArena> arena_;
  ModalBank<T> board_;
  StringLayout<T> layout_;
  std::vector<std::unique_ptr<CBString<T>>> strings_;
  Cluster<T> cluster_;
};

// ---- the library ------------------------------------------------------------------------------------

/// Every scene, in a fixed order (the digests' and the driver's).
template <class T>
[[nodiscard]] std::span<const SceneEntry<T>> library() noexcept {
  static const SceneEntry<T> entries[] = {
      {"wired_key", &WiredKeyScene<T>::build},
      {"top_chord_ff_2", &ChordScene<T>::template top<2>},
      {"top_chord_ff_5", &ChordScene<T>::template top<5>},
      {"top_chord_ff_10", &ChordScene<T>::template top<10>},
      {"damped_key_43_k2",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(43, 2, "damped_key_43_k2", l); }},
      {"damped_key_43_k4",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(43, 4, "damped_key_43_k4", l); }},
      {"damped_key_60_k2",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(60, 2, "damped_key_60_k2", l); }},
      {"damped_key_60_k4",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(60, 4, "damped_key_60_k4", l); }},
      {"damped_key_84_k2",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(84, 2, "damped_key_84_k2", l); }},
      {"damped_key_84_k4",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(84, 4, "damped_key_84_k4", l); }},
      {"damped_key_89_k2",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(89, 2, "damped_key_89_k2", l); }},
      {"damped_key_89_k4",
       [](Length l, std::uint64_t) { return DampedKeyScene<T>::build(89, 4, "damped_key_89_k4", l); }},
      {"typical",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::plain, "typical", l, s);
       }},
      {"typical_rows",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::rows, "typical_rows", l, s);
       }},
      {"typical_rows_ranges",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::rows_ranges, "typical_rows_ranges", l, s);
       }},
      {"typical_pedal",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::pedal, "typical_pedal", l, s);
       }},
      {"typical_efforts",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::efforts, "typical_efforts", l, s);
       }},
      {"typical_nonfinite",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::nonfinite, "typical_nonfinite", l, s);
       }},
      {"wired", [](Length l, std::uint64_t s) { return WiredScene<T>::build(false, "wired", l, s); }},
      {"wired_rows",
       [](Length l, std::uint64_t s) { return WiredScene<T>::build(true, "wired_rows", l, s); }},
      {"proxy_8",
       [](Length l, std::uint64_t s) { return ProxyScene<T>::build(ProxyVariant::keys8, "proxy_8", l, s); }},
      {"proxy_8_detuned",
       [](Length l, std::uint64_t s) {
         return ProxyScene<T>::build(ProxyVariant::keys8_detuned, "proxy_8_detuned", l, s);
       }},
      {"proxy_8_efforts",
       [](Length l, std::uint64_t s) {
         return ProxyScene<T>::build(ProxyVariant::keys8_efforts, "proxy_8_efforts", l, s);
       }},
      {"proxy_8_pedal",
       [](Length l, std::uint64_t s) {
         return ProxyScene<T>::build(ProxyVariant::keys8_pedal, "proxy_8_pedal", l, s);
       }},
      {"proxy_88_chord",
       [](Length l, std::uint64_t s) {
         return ProxyScene<T>::build(ProxyVariant::chord88, "proxy_88_chord", l, s);
       }},
      {"proxy_88_top",
       [](Length l, std::uint64_t s) {
         return ProxyScene<T>::build(ProxyVariant::top88, "proxy_88_top", l, s);
       }},
      {"shared_keys", &SharedKeysScene<T>::build},
      {"retune", &RetuneScene<T>::build},
      {"subnormal", &SubnormalScene<T>::build},
      {"typical_ranges",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::ranges, "typical_ranges", l, s);
       }},
      {"wired_ranges",
       [](Length l, std::uint64_t s) {
         return WiredScene<T>::build(false, "wired_ranges", l, s, BoardSplit{5, 7});
       }},
      {"large_bank",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::large, "large_bank", l, s);
       }},
      {"shared_keys_ranges",
       [](Length l, std::uint64_t) {
         return SharedKeysScene<T>::build_split(l, "shared_keys_ranges", BoardSplit{3, 5});
       }},
      {"typical_units",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::units, "typical_units", l, s);
       }},
      {"typical_split",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::split, "typical_split", l, s);
       }},
      {"typical_split_banks",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::split_banks, "typical_split_banks", l, s);
       }},
      {"split_arena",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::split_arena, "split_arena", l, s);
       }},
      {"split_ports4",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::split_ports4, "split_ports4", l, s);
       }},
      {"split_long",
       [](Length l, std::uint64_t s) {
         return TypicalScene<T>::build(TypicalVariant::split_long, "split_long", l, s);
       }},
      {"proxy_8_split",
       [](Length l, std::uint64_t s) {
         return ProxyScene<T>::build(ProxyVariant::keys8_split, "proxy_8_split", l, s);
       }},
      {"chord_units", &ChordScene<T>::units},
      {"subnormal_split", &SubnormalScene<T>::build_split},
  };
  return entries;
}

}  // namespace bdsm::t21
