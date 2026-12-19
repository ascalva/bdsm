#pragma once
// T21's scene library (scene.hpp's interface): the scenes, and library(), the list every consumer
// walks. Public API of the tree before P3 only (scene.hpp). The first scenes, written with Leg B's
// scene digest (P3.1): read-tests.md 3.4's
//   4. wired_key           BridgeKey, MIDI 60: a contact, a restrike, the FDN, the mics,
//                          telemetry, audited samples;
//   7. top_chord_ff_<n>    KeyChord's top octave struck ff, n = 2, 5 and 10 (BM_TopChordFF's
//                          chord at the selection table's K): A6 runs of several keys in one pass,
//                          re-solves, the restrike at block 24, catches;
//   8. damped_key_<m>_k<K> StringKey, MIDI m in {43, 60, 84, 89}, sub-stepped at K = 2 and 4,
//                          with the table's damper: the note-on lift, a strike, the catch, a ramp
//                          down, half pedal, a lift and restrike, the damper down.
// The rest of the table (typical, wired, the proxy, the shared-host keys, the pedal ramp, the
// retune, external efforts, the subnormal scene, the row-ordered variants) joins library() as it
// is written. These schedules draw nothing: their builders take the seed and leave it unused.

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>

#include "pm/assemblies/bridge_key.hpp"
#include "pm/assemblies/dampers.hpp"
#include "pm/assemblies/fdn_drive.hpp"
#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/assemblies/substep_table.hpp"
#include "pm/rt/arena.hpp"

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
  };
  return entries;
}

}  // namespace pm::t21
