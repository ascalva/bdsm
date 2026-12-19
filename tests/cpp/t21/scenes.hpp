#pragma once
// T21's scene library (scene.hpp's interface): the scenes, and library(), the list every consumer
// walks (read-tests.md 3.4's table; the P3 plan, P3.1). Public API of the tree before P3 only
// (scene.hpp). Templates on the sample type; each scene in three lengths with its own schedule:
//   1. typical             bench_dampers' typical scene (builders.hpp: DampedStrings): 468 piano
//                          strings, 32 rows, 308 dashpots engaged;
//      typical_rows        the same strings ordered by host row at build time (9.1);
//   2. typical_pedal       pedal ramps through the DamperDriver: host updates at every ramp tick;
//   3. wired               bench_core's wired scene (builders.hpp: PianoScaleWired): 460 strings,
//                          32 high-band elements, the FDN tail and the mics;
//      wired_rows          the same strings ordered by host row;
//   4. wired_key           BridgeKey, MIDI 60: a contact, a restrike, the FDN, the mics,
//                          telemetry, audited samples;
//   5. proxy_8             the review's piano proxy (proxy.hpp), hammers on the 8 held keys (23
//      proxy_8_detuned     contacts), undetuned and detuned, the chord struck ff, catches after
//                          every sample, string impedance changes committed at ticks;
//   6. proxy_88_chord      the proxy with 88 hammers (234 contacts, 556 solver ports): the ff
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
//      retune              a host update whose commit hook changes tensions: parametric work.
// Not here: the two-cluster scenes (3.5) and the large bank (row 12) come with P3.5's and the
// board's units; T4's random scenes (row 13) are T4's. The seeded schedules draw from mt19937_64's
// raw output (Draw), so a seed gives one schedule with every standard library.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <vector>

#include "pm/assemblies/board_standin.hpp"
#include "pm/assemblies/bridge.hpp"
#include "pm/assemblies/bridge_key.hpp"
#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/fdn_drive.hpp"
#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/standin_board.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/assemblies/substep_table.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/junctions/substep.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"

#include "t21/builders.hpp"
#include "t21/proxy.hpp"
#include "t21/scene.hpp"

namespace pm::t21 {

/// The event of a strike of key a at MIDI velocity v.
[[nodiscard]] inline Event strike_at(std::int64_t sample, int key, double velocity) noexcept {
  return Event{sample, EventKind::strike, key, 0, velocity};
}

// ---- 4. wired_key ---------------------------------------------------------------------------------

/// BridgeKey of MIDI 60 at 48 kHz (default_bridge_key: the board stand-in, its 32 high-band
/// elements, the FDN and two mics), every telemetry output recorded, the elements' drive tee'd
/// into a buffer. Quick: 4,800 samples, struck at 0 (velocity 100) and again at 2,400 (60) while
/// the strings ring; TSan: 512, the restrike at 400, after the first throw's catch (at sample 329 in
/// double); full: 24,000, a strike every 4,800 samples.
template <class T>
class WiredKeyScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t /*seed*/) {
    auto s = std::unique_ptr<WiredKeyScene>(new WiredKeyScene());
    const BridgeKeySpec spec = default_bridge_key(60, 48000.0);
    s->arena_ = std::make_unique<HeapArena>(BridgeKey<T>::required_bytes(spec) +
                                            FdnDriveBuffer::required_bytes(kMaxDrive, 1));
    s->key_ = std::make_unique<BridgeKey<T>>();
    if (s->key_->init(*s->arena_, spec) != Status::ok) return nullptr;
    s->channels_ = s->key_->bridge().high_band_elements();
    if (s->channels_ > kMaxDrive || s->drive_.init(*s->arena_, s->channels_, 1) != Status::ok) return nullptr;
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
    s->tel_.vertical = &s->vertical_;
    s->tel_.horizontal = &s->horizontal_;
    s->tel_.volume = &s->volume_;
    s->tel_.force = &s->force_;
    s->tel_.energy = &s->energy_;
    s->tel_.balance_error = &s->balance_;
    s->tel_.high_band = &s->high_band_;
    s->tel_.drive = &s->drive_;
    s->tel_.radiation[0] = &s->radiation_[0];
    s->tel_.radiation[1] = &s->radiation_[1];
    s->tel_.fdn[0] = &s->fdn_[0];
    s->tel_.fdn[1] = &s->fdn_[1];
    s->tel_.fdn_energy = &s->fdn_energy_;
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
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return "wired_key"; }
  bool apply(const Event& e) noexcept override {
    return e.kind == EventKind::strike && key_->strike_velocity(e.value);
  }
  void step(bool audit) noexcept override {
    drive_.rewind();
    if (audit)
      key_->template process<true>(&out_[0], &out_[1], 1, &tel_);
    else
      key_->template process<false>(&out_[0], &out_[1], 1, &tel_);
    for (int c = 0; c < channels_; ++c) drive_frame_[c] = drive_.at(0, c);
  }

 private:
  static constexpr int kMaxDrive = 64;
  WiredKeyScene() = default;

  std::unique_ptr<HeapArena> arena_;
  std::unique_ptr<BridgeKey<T>> key_;
  FdnDriveBuffer drive_;
  BridgeKeyTelemetry tel_;
  int channels_ = 0;
  float out_[2] = {};
  float vertical_ = 0.0f, horizontal_ = 0.0f, volume_ = 0.0f, force_ = 0.0f;
  float radiation_[2] = {};
  float fdn_[2] = {};
  float drive_frame_[kMaxDrive] = {};
  double energy_ = 0.0, fdn_energy_ = 0.0, balance_ = 0.0, high_band_ = 0.0;
};

// ---- 7. top_chord_ff_<n> -----------------------------------------------------------------------------

/// BM_TopChordFF's chord: n keys of the top octave (C8 down), each at the selection table's K at
/// 48 kHz (a K below 2: the host rate), on the board stand-in, struck ff (velocity 127) together.
/// Blocks of 128 samples: quick 48 blocks, the restrike at block 24; TSan 8 blocks, the restrike at
/// block 6 (the quick schedule's would fall outside the cut); full 200 blocks, a restrike every 24.
template <class T, int N>
class TopChordScene final : public Scene<T> {
 public:
  static constexpr int kBlock = 128;

  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t /*seed*/) {
    auto s = std::unique_ptr<TopChordScene>(new TopChordScene());
    KeyChordSpec cs;
    cs.fs = 48000.0;
    cs.keys = N;
    for (int k = 0; k < N; ++k) {
      cs.key[k] = default_piano_key(108 - k, cs.fs);
      const int K = substep_count(108 - k, cs.fs);
      cs.key[k].substeps = K >= 2 ? K : 0;
    }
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
      for (int k = 0; k < N; ++k)
        s->events_.push_back(strike_at(static_cast<std::int64_t>(b) * kBlock, k, 127.0));
    s->parts_.chords = {s->chord_.get()};
    s->parts_.float_outputs = {std::span<const float>(&s->out_, 1)};
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return kName; }
  bool apply(const Event& e) noexcept override {
    return e.kind == EventKind::strike && chord_->strike_velocity(e.a, e.value);
  }
  void step(bool audit) noexcept override {
    if (audit)
      chord_->template process<true>(&out_, 1);
    else
      chord_->template process<false>(&out_, 1);
  }

 private:
  static constexpr const char* kName = N == 2   ? "top_chord_ff_2"
                                       : N == 5 ? "top_chord_ff_5"
                                                : "top_chord_ff_10";
  TopChordScene() = default;

  std::unique_ptr<HeapArena> arena_;
  std::unique_ptr<KeyChord<T>> chord_;
  float out_ = 0.0f;
};

// ---- 8. damped_key_<m>_k<K> --------------------------------------------------------------------------

/// StringKey of MIDI m at 48 kHz, sub-stepped at K, with the table's damper on every string
/// (StringKeySpec::damper), every KeyTelemetry output recorded. One cycle of 2,880 samples (60
/// blocks of 48): at 0 the note-on lift (lift_now) and a strike at velocity 100; from 960 the
/// damper ramps down over 320 samples (a smoothstep, one engagement per control tick); at 1,600
/// half pedal (0.5); at 1,920 a lift and a restrike at 60; at 2,400 the damper down (1). Quick: one
/// cycle; full: ten; TSan: 672 samples (14 blocks) holding every kind: the lift and strike at 0,
/// the ramp from 160 to 288, half pedal at 352, the lift and restrike at 576, after the first
/// throw's catch (at 193 to 511 in double, MIDI 89 to 43), the damper down at 640.
template <class T>
class DampedKeyScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(int note, int K, const char* name, Length length) {
    auto s = std::unique_ptr<DampedKeyScene>(new DampedKeyScene());
    s->name_ = name;
    StringKeySpec spec = default_piano_key(note, 48000.0);
    spec.substeps = K;
    spec.damper = default_piano_damper(note);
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
    s->tel_ = KeyTelemetry{&s->tf_[0], &s->tf_[1], &s->tf_[2],  &s->tf_[3],  &s->tf_[4],
                           &s->tf_[5], &s->tf_[6], &s->energy_, &s->balance_};
    s->parts_.string_keys = {s->key_.get()};
    s->parts_.key_hammers = {&std::as_const(*s->key_).hammer()};
    s->parts_.float_outputs = {std::span<const float>(&s->out_, 1), std::span<const float>(s->tf_)};
    s->parts_.double_outputs = {std::span<const double>(&s->energy_, 1)};
    s->parts_.audit_outputs = {std::span<const double>(&s->balance_, 1)};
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
    if (audit)
      key_->template process<true>(&out_, 1, &tel_);
    else
      key_->template process<false>(&out_, 1, &tel_);
  }

 private:
  DampedKeyScene() = default;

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
  KeyTelemetry tel_;
  float out_ = 0.0f;
  float tf_[7] = {};
  double energy_ = 0.0;
  double balance_ = 0.0;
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

// ---- 1, 2, 9: typical and its variants -------------------------------------------------------------

/// What a typical scene adds to typical's cluster.
enum class TypicalVariant : std::uint8_t {
  plain,      ///< typical alone (read-tests.md 3.4's row 1)
  rows,       ///< its strings ordered by host row at build time (9.1's "strings ordered by row")
  pedal,      ///< pedal ramps: host updates at every tick of a ramp (row 2)
  efforts,    ///< external efforts at random samples (row 9)
  nonfinite,  ///< the same, and one non-finite effort (row 9's NaN run)
};

/// bench_dampers' typical scene (BM_DamperTypical/0, DampedStrings): the piano's 468 strings (88
/// keys, the table's unisons, two polarizations) in one StringLayout on a 300-mode, 32-row board
/// (two axes), the 8 held keys' dampers lifted and the other 308 dashpots engaged, every string's
/// first mode at velocity 1e-3. Quick 4,800 samples, TSan 256, full 24,000. Variants:
///   - rows: the same strings sorted by host row (four layout runs instead of two);
///   - pedal: the pedal pressed over 4 ticks (engagement 0.75, 0.5, 0.25, 0 for every key not
///     held) and released from 960 over 16 ticks (1/16 .. 1), every 2,400 samples; each ramp's tick
///     commits a host update on the 26 rows with damped strings. TSan: pressed at 0 and 32,
///     released over the 6 ticks from 64 to 224, so all 8 ticks of the cut update;
///   - efforts: string and board efforts at random samples (effort_events), seeded;
///   - nonfinite: the same, and a NaN effort on one string's hammer port at 3/4 of the run (quick
///     3,600, TSan 192, full 18,000): every value of the cluster is NaN from then on (the layout's
///     per-segment path for a non-finite effort; Level 0 compares a NaN as a NaN).
template <class T>
class TypicalScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(TypicalVariant v, const char* name, Length length,
                                         std::uint64_t seed) {
    auto s = std::unique_ptr<TypicalScene>(new TypicalScene());
    s->name_ = name;
    s->ds_ = std::make_unique<DampedStrings<T>>(
        piano_strings(true), kRows, true, 0.0,
        v == TypicalVariant::rows ? StringOrder::by_row : StringOrder::source);
    DampedStrings<T>& ds = *s->ds_;
    if (!ds.ok || !ds.cluster.prepared()) return nullptr;
    s->length_ = length;
    s->samples_ = length == Length::quick ? 4800 : length == Length::tsan ? 256 : 24000;
    std::vector<Event>& ev = s->events_;
    if (v == TypicalVariant::pedal) {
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
    } else if (v == TypicalVariant::efforts || v == TypicalVariant::nonfinite) {
      Draw d(seed);
      const auto damped = [&ds](int str) { return ds.placed[static_cast<std::size_t>(str)].dk.has_damper; };
      const int n = static_cast<int>(ds.strings.size());
      effort_events(ev, d, 0, s->samples_, n, kRows, damped);
      if (v == TypicalVariant::nonfinite)
        ev.push_back(Event{s->samples_ * 3 / 4, EventKind::string_effort, static_cast<int>(d.below(n)), 0,
                           std::numeric_limits<double>::quiet_NaN()});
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
        for (int note = 21; note <= 108; ++note)
          if (default_piano_damper(note).has_damper && !held_key(note))
            (void)ds.drv.set_engagement(note - 21, e.value);
        return true;
      case EventKind::bank_effort:
        if (e.a != 0 || e.b < 0 || e.b >= kRows) return false;
        ds.cluster.external_bank_effort(e.a, e.b, e.value);
        return true;
      case EventKind::string_effort:
        if (e.a < 0 || e.a >= static_cast<int>(ds.strings.size()) || e.b < 0 ||
            e.b >= ds.strings[static_cast<std::size_t>(e.a)]->interior_ports())
          return false;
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
/// strings x 2 polarizations at a 48-mode cap (14,093 modes with the board's 227) on the board
/// stand-in's two-axis bridge with its 32 high-band elements, the 32-line FDN tail and the two mics,
/// every string's first mode at velocity 1e-3. A sample: the cluster's step, the elements' drive
/// into the FDN, its step, the mics' radiation. Quick 4,800, TSan 256, full 24,000; no events.
/// wired_rows: the same strings sorted by host row (the vertical rows', then the horizontal ones').
template <class T>
class WiredScene final : public Scene<T> {
 public:
  static std::unique_ptr<Scene<T>> build(bool by_row, const char* name, Length length,
                                         std::uint64_t /*seed*/) {
    auto s = std::unique_ptr<WiredScene>(new WiredScene());
    s->name_ = name;
    s->w_ = std::make_unique<PianoScaleWired<T>>(230, 48, true,
                                                 by_row ? StringOrder::by_row : StringOrder::source);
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
    PianoScaleWired<T>& w = *w_;
    if (audit) {
      w.cluster.template step<true>();
      w.br.drive_fdn(w.tail);
      w.tail.template step<true>();
    } else {
      w.cluster.template step<false>();
      w.br.drive_fdn(w.tail);
      w.tail.template step<false>();
    }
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
/// every 2,400; TSan: the chord's as the 8-key ones', the top ten's 256, struck at 0 and 160 (caught
/// at 115-118). keys8_efforts adds string and board efforts at random samples (effort_events).
template <class T>
class ProxyScene final : public Scene<T> {
 public:
  static constexpr int kTop[10] = {99, 100, 101, 102, 103, 104, 105, 106, 107, 108};

  static std::unique_ptr<Scene<T>> build(ProxyVariant v, const char* name, Length length,
                                         std::uint64_t seed) {
    auto s = std::unique_ptr<ProxyScene>(new ProxyScene());
    s->name_ = name;
    const bool all = v == ProxyVariant::chord88 || v == ProxyVariant::top88;
    s->piano_ = std::make_unique<ProxyPiano<T>>(all, v != ProxyVariant::keys8);
    ProxyPiano<T>& pp = *s->piano_;
    if (!pp.ok) return nullptr;
    s->length_ = length;
    std::int64_t period = 2400;
    std::int64_t restrike = 2400;
    if (length == Length::tsan) {
      s->samples_ = v == ProxyVariant::top88 ? 256 : 512;
      restrike = v == ProxyVariant::top88 ? 160 : 448;
    } else if (length == Length::quick) {
      s->samples_ = all ? 2400 : 4800;
      restrike = all ? 1200 : 2400;
    } else {
      s->samples_ = 24000;
    }
    std::vector<Event>& ev = s->events_;
    const auto strike_set = [&](std::int64_t t) {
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
    Draw d(seed);
    const int n = static_cast<int>(pp.strings.size());
    for (std::int64_t t = static_cast<std::int64_t>(d.below(64)); t < s->samples_;
         t += 16 + static_cast<std::int64_t>(d.below(97)))
      ev.push_back(Event{t, EventKind::impedance, static_cast<int>(d.below(static_cast<std::uint64_t>(n))), 0,
                         1.0 + 0.002 * d.sign()});
    if (v == ProxyVariant::keys8_efforts) {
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
    return s;
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  bool apply(const Event& e) noexcept override {
    ProxyPiano<T>& pp = *piano_;
    switch (e.kind) {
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
        if (e.a != pp.board_bank || e.b < 0 || e.b >= pp.br.board().ports()) return false;
        pp.cluster.external_bank_effort(e.a, e.b, e.value);
        return true;
      case EventKind::string_effort:
        if (e.a < 0 || e.a >= static_cast<int>(pp.strings.size()) || e.b < 0 ||
            e.b >= pp.strings[static_cast<std::size_t>(e.a)]->interior_ports())
          return false;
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
    piano_->catch_all();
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
/// 43, 60, 72 and 89 (G2-F6, the damped and sub-stepped set at 48 kHz, ADR-0003 4.6), each at the
/// selection table's K, its hammer, strings (hammer, pickup and damper ports), contacts and fast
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
    auto s = std::unique_ptr<SharedKeysScene>(new SharedKeysScene());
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

  [[nodiscard]] const char* name() const noexcept override { return "shared_keys"; }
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
    std::size_t bytes = StandinBoard::required_bytes(standin) + TwoAxisBridge<T>::required_bytes(d0, ne);
    int strings = 0;
    for (int k = 0; k < kKeys; ++k) {
      StringKeySpec& ks = spec_[k];
      ks = default_piano_key(kNotes[k], kSceneFs);
      ks.damper = default_piano_damper(kNotes[k]);
      ks.substeps = substep_count(kNotes[k], kSceneFs);
      if (ks.substeps < 2 || !ks.damper.has_damper) return false;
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
  static void commit(void* ctx, int s) noexcept PM_NONBLOCKING {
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
template <class T>
class SubnormalScene final : public Scene<T> {
 public:
  static constexpr int kRows = 4;
  static constexpr int kBoardModes = 16;
  static constexpr int kStrings = 8;

  static std::unique_ptr<Scene<T>> build(Length length, std::uint64_t seed) {
    auto s = std::unique_ptr<SubnormalScene>(new SubnormalScene());
    if (!s->init()) return nullptr;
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

  [[nodiscard]] const char* name() const noexcept override { return "subnormal"; }
  bool apply(const Event& e) noexcept override {
    switch (e.kind) {
      case EventKind::bank_effort:
        if (e.a != 0 || e.b < 0 || e.b >= kRows) return false;
        cluster_.external_bank_effort(0, e.b, e.value);
        return true;
      case EventKind::string_effort:
        if (e.a < 0 || e.a >= kStrings || e.b < 0 ||
            e.b >= strings_[static_cast<std::size_t>(e.a)]->interior_ports())
          return false;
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

 private:
  SubnormalScene() = default;

  bool init() {
    std::vector<StringPhysics> sp;
    std::vector<DamperKeySpec> dk;
    typename StringLayout<T>::Capacity lc{kStrings, 0, 3};
    for (int i = 0; i < kStrings; ++i) {
      const int note = 30 + 10 * i;
      sp.push_back(default_piano_key(note, kSceneFs).strings[0]);
      DamperKeySpec dmp = default_piano_damper(note);
      dmp.has_damper = dmp.has_damper && (i == 2 || i == 5);
      dk.push_back(dmp);
      lc.modes += string_mode_count(sp.back(), kSceneFs);
    }
    typename Cluster<T>::Capacity cap{.banks = 1,
                                      .strings = kStrings,
                                      .ports = 1,
                                      .junctions = 0,
                                      .contacts = 0,
                                      .terms = 1,
                                      .host_ports = kRows};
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
    if (cluster_.prepare() != Status::ok) return false;
    const double tiny = 64.0 * static_cast<double>(std::numeric_limits<T>::min());
    const auto at = [tiny](int n, int salt) {
      return ((n + salt) % 2 == 0 ? 1.0 : -1.0) * static_cast<double>(1 + (n + 3 * salt) % 4) * tiny;
    };
    for (int n = 0; n < board_.modes(); ++n) board_.set_state(n, at(n, 0), at(n, 1));
    for (int i = 0; i < kStrings; ++i) {
      ModalBank<T>& b = strings_[static_cast<std::size_t>(i)]->bank();
      for (int n = 0; n < b.modes(); ++n) b.set_state(n, at(n, 2 + i), at(n, 3 + i));
    }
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
      {"top_chord_ff_2", &TopChordScene<T, 2>::build},
      {"top_chord_ff_5", &TopChordScene<T, 5>::build},
      {"top_chord_ff_10", &TopChordScene<T, 10>::build},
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
  };
  return entries;
}

}  // namespace pm::t21
