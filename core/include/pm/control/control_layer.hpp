#pragma once
// ControlLayer: MIDI in, hammer throws and damper engagement out. M3 spec map I2: B3 (una
// corda latch), B4 (touch curve, CC88), B5 (the pre-roll hook), B11 (release velocity),
// B12-B15 (half-pedal, sostenuto, damper-less keys, a data-driven pedal map), B24 (timing),
// B25 (edge cases). The physics consumes the output through a sink (A3 dampers, A5 piano).
//
// Timing (B24). Time is the absolute sample count since reset(). Within process():
//   - an event takes effect at its sample (plus the pre-roll, ControlSpec::pre_roll_samples);
//     events at one sample apply in arrival order, delayed ones before new arrivals;
//   - a control tick runs at every multiple of kControlPeriod of the absolute count, after
//     the events at that sample, so a frame reflects everything up to and including its own
//     sample; a block that ends on a tick leaves it to the next block, after that block's
//     events at offset 0. Everything a block of n > 0 samples emits is timed in
//     [start, start + n);
//   - pedal positions are one-pole smoothed (Tier A). The response is evaluated in closed
//     form, p(t) = target + (p(t0) - target) exp(-(t - t0) / (tau fs)) from the last change
//     t0, at events and ticks only: the per-sample one-pole without per-sample work;
//   - release and sostenuto ramps are evaluated in closed form from their start sample.
// Every state change happens at an event or a tick, at a time the event stream alone fixes,
// so the output does not depend on how the host splits blocks.
//
// The sink receives, in time order: render(offset, count) for the samples between actions
// (offsets within the block), on_throw at a hammer throw, on_release at a key release,
// on_sound_off at CC120, and on_tick with the frame for [time, time + kControlPeriod).
// Sinks derive from ControlSink and hide what they use (static dispatch, no virtual calls).
//
// Real time: nothing allocates (all storage is fixed capacity, about 14 kB); process(), the
// per-event and per-tick functions and the setters are PM_NONBLOCKING. configure() runs off
// the audio thread.

#include <cmath>
#include <cstdint>
#include <limits>

#include "pm/config.hpp"
#include "pm/control/control_spec.hpp"
#include "pm/control/curves.hpp"
#include "pm/control/midi.hpp"
#include "pm/fp.hpp"

namespace pm {

/// One MIDI 1.0 message at a sample offset in the block passed to ControlLayer::process.
struct TimedMidi {
  std::int32_t offset = 0;  ///< 0 <= offset < block size; events sorted by offset
  std::uint8_t size = 0;    ///< bytes used (1-3); a longer message (SysEx) is ignored
  std::uint8_t bytes[3] = {0, 0, 0};
};

/// A hammer throw: the physics strikes key `key` with `speed_mps` before rendering sample `time`.
struct HammerThrow {
  std::int64_t time = 0;     ///< absolute sample of the throw (note-on plus the pre-roll)
  std::int64_t arrival = 0;  ///< absolute sample of the note-on
  double speed_mps = 0.0;    ///< touch curve (B4)
  double touch = 0.0;        ///< u' = u^gamma in [0, 1]
  std::uint16_t velocity14 = 0;
  std::int16_t damper = -1;  ///< the key's damper, lifted while the key is down (-1: none, B14)
  std::uint8_t key = 0;      ///< MIDI note
  bool una_corda = false;    ///< shift pedal on at the throw: latched for this strike (B3)
  bool restrike = false;     ///< the key was already down
};

/// A key release (the first note-off of a key that is down, or CC123).
struct KeyRelease {
  std::int64_t time = 0;
  double ramp_s = 0.0;  ///< the damper's fall time from the release velocity (B11); 0 without one
  std::uint16_t velocity14 = 0;
  std::int16_t damper = -1;
  std::uint8_t key = 0;
};

/// One control tick: damper engagement targets for samples [time, time + kControlPeriod),
/// piecewise constant (B9), and the pedal state sampled at `time`.
struct ControlFrame {
  std::int64_t time = 0;  ///< absolute sample, a multiple of kControlPeriod
  int num_dampers = 0;
  int num_pedals = 0;
  /// 0 lifted, 1 fully engaged: (1 - pedal lift) (1 - hold), control_spec.hpp. After reset()
  /// every damper is engaged and the first frame reports changes against that.
  double engagement[ControlSpec::kMaxDampers] = {};
  Bits128 changed;  ///< dampers whose engagement differs from the previous frame
  /// lift pedals: smoothed position in [0, 1] at `time`; switches: value / 127.
  double pedal_position[ControlSpec::kMaxPedals] = {};
  /// lift pedals: LiftCurve(position); switches: 1 on, 0 off.
  double pedal_lift[ControlSpec::kMaxPedals] = {};
  Bits128 keys_down;
  /// Keys with a throw still to come (pre-roll): their dampers are lifted already; the
  /// physics wakes their strings at this tick (B5 option a).
  Bits128 strikes_pending;
  Bits128 sostenuto_held;  ///< dampers the sostenuto holds up
  bool sostenuto_on = false;
  bool una_corda_on = false;
};

/// Empty sink: derive from it and hide the callbacks you need.
struct ControlSink {
  void render(int /*offset*/, int /*count*/) noexcept {}
  void on_throw(const HammerThrow& /*t*/) noexcept {}
  void on_release(const KeyRelease& /*r*/) noexcept {}
  void on_sound_off(std::int64_t /*time*/) noexcept {}
  void on_tick(const ControlFrame& /*f*/) noexcept {}
};

class ControlLayer {
 public:
  /// Events the pre-roll can hold. When a note-on would overflow it, the queued events take
  /// effect at once, in order (early, but never reordered), and overflow_count() counts it.
  static constexpr int kMaxPendingEvents = 256;
  /// Smoothed positions count as settled this many time constants after a change (e^-40).
  static constexpr double kSettledTimeConstants = 40.0;

  ControlLayer() noexcept {
    for (std::int16_t& d : key_damper_) d = -1;
  }

  /// Validate (invalid_field) and take spec at sample rate fs, then reset(). Off the audio
  /// thread. Returns invalid_argument and changes nothing for an invalid spec.
  Status configure(const ControlSpec& spec, double fs) noexcept {
    if (invalid_field(spec, fs) != nullptr) return Status::invalid_argument;
    spec_ = spec;
    params_ = spec.params;
    fs_ = fs;
    (void)decoder_.configure(spec.lowest_note, spec.highest_note, spec.channel_mask);
    for (std::int16_t& d : key_damper_) d = -1;
    for (int d = 0; d < spec.num_dampers; ++d)
      if (spec.damper_key[d] >= 0) key_damper_[spec.damper_key[d]] = static_cast<std::int16_t>(d);
    sostenuto_pedal_ = -1;
    shift_pedal_ = -1;
    for (int i = 0; i < spec.num_pedals; ++i) {
      if (spec.pedals[i].role == PedalRole::sostenuto) sostenuto_pedal_ = i;
      if (spec.pedals[i].role == PedalRole::shift) shift_pedal_ = i;
    }
    configured_ = true;
    reset();
    return Status::ok;
  }

  /// Time 0, every key up, every pedal at 0, no CC88 prefix and nothing pending; every damper
  /// engaged. Emits nothing. The Tier-B parameters stay as they are.
  void reset() noexcept PM_NONBLOCKING {
    now_ = 0;
    next_tick_ = 0;
    decoder_.reset();
    queue_head_ = 0;
    queue_count_ = 0;
    overflows_ = 0;
    for (KeyState& k : keys_) k = KeyState{};
    keys_down_ = Bits128{};
    pending_keys_ = Bits128{};
    for (int d = 0; d < ControlSpec::kMaxDampers; ++d) {
      sos_release_time_[d] = kNever;
      sos_ramp_samples_[d] = 1.0;
    }
    sos_held_ = Bits128{};
    for (PedalState& p : pedals_) p = PedalState{};
    frame_ = ControlFrame{};
    frame_.num_dampers = spec_.num_dampers;
    frame_.num_pedals = spec_.num_pedals;
    for (int d = 0; d < spec_.num_dampers; ++d) frame_.engagement[d] = 1.0;
  }

  /// Process one block of n samples: each event takes effect at its offset (plus the
  /// pre-roll), and the sink receives the actions and render calls in time order (header
  /// comment). An offset outside [0, n) is clamped into it, and an event earlier than its
  /// predecessor takes effect at its predecessor's sample. Unconfigured, it only renders.
  template <class Sink>
  void process(const TimedMidi* events, int count, int n, Sink& sink) noexcept PM_NONBLOCKING {
    if (n < 0) n = 0;
    if (events == nullptr || count < 0) count = 0;
    const std::int64_t start = now_;
    const std::int64_t end = start + n;
    if (!configured_) {
      if (n > 0) sink.render(0, n);
      now_ = end;
      return;
    }
    std::int64_t prev = start;
    int i = 0;
    // Everything the sink receives in a block of n > 0 samples is timed in [start, end); an
    // empty block applies its events at now() and leaves the tick to the next block.
    do {
      apply_due(sink);
      while (i < count) {
        const std::int64_t t = event_time(events[i], start, n, prev);
        if (t > now_) break;
        prev = t;
        arrive(events[i], sink);
        ++i;
      }
      if (n == 0) break;
      if (now_ == next_tick_) {
        tick(sink);
        next_tick_ += kControlPeriod;
      }
      std::int64_t next = end < next_tick_ ? end : next_tick_;
      if (i < count) {
        const std::int64_t t = event_time(events[i], start, n, prev);
        if (t < next) next = t;
      }
      if (queue_count_ > 0 && queue_[queue_head_].time < next) next = queue_[queue_head_].time;
      sink.render(static_cast<int>(now_ - start), static_cast<int>(next - now_));
      now_ = next;
    } while (now_ < end);
  }

  /// Replace the Tier-B parameters (host parameters, B26), effective from now(). Returns
  /// false and changes nothing when invalid_field(params) names a field.
  bool set_params(const ControlParams& params) noexcept PM_NONBLOCKING {
    if (invalid_field(params) != nullptr) return false;
    params_ = params;
    return true;
  }

  /// Change a lift pedal's curve and smoothing time from now() on; its position stays
  /// continuous. Returns false and changes nothing for another role or invalid values.
  bool set_pedal_curve(int pedal, const LiftCurve& curve, double smoothing_s) noexcept PM_NONBLOCKING {
    if (pedal < 0 || pedal >= spec_.num_pedals) return false;
    PedalSpec& p = spec_.pedals[pedal];
    if (p.role != PedalRole::lift || !curve.valid()) return false;
    if (!(smoothing_s >= 0.0 && smoothing_s <= PedalSpec::kMaxSmoothingS)) return false;
    PedalState& ps = pedals_[pedal];
    ps.y0 = smoothed(ps, now_, tau_samples(pedal));
    ps.t0 = now_;
    p.curve = curve;
    p.smoothing_s = smoothing_s;
    return true;
  }

  // State.
  [[nodiscard]] bool configured() const noexcept { return configured_; }
  [[nodiscard]] std::int64_t now() const noexcept { return now_; }
  [[nodiscard]] double fs() const noexcept { return fs_; }
  [[nodiscard]] const ControlSpec& spec() const noexcept { return spec_; }
  [[nodiscard]] const ControlParams& params() const noexcept { return params_; }
  [[nodiscard]] const MidiDecoder& decoder() const noexcept { return decoder_; }
  /// The frame of the last tick.
  [[nodiscard]] const ControlFrame& frame() const noexcept { return frame_; }
  [[nodiscard]] bool key_down(int note) const noexcept { return keys_down_.test(note); }
  [[nodiscard]] bool strike_pending(int note) const noexcept { return pending_keys_.test(note); }
  [[nodiscard]] int damper_of(int note) const noexcept {
    return (note >= 0 && note < ControlSpec::kMaxKeys) ? key_damper_[note] : -1;
  }
  [[nodiscard]] int pedal_value(int pedal) const noexcept {
    return (pedal >= 0 && pedal < spec_.num_pedals) ? pedals_[pedal].value : 0;
  }
  /// Smoothed position in [0, 1] of a lift pedal at now() (value / 127 for a switch).
  [[nodiscard]] double pedal_position(int pedal) const noexcept {
    if (pedal < 0 || pedal >= spec_.num_pedals) return 0.0;
    if (spec_.pedals[pedal].role != PedalRole::lift) return pedals_[pedal].value / 127.0;
    return smoothed(pedals_[pedal], now_, tau_samples(pedal));
  }
  [[nodiscard]] bool sostenuto_on() const noexcept {
    return sostenuto_pedal_ >= 0 && pedals_[sostenuto_pedal_].on;
  }
  [[nodiscard]] bool una_corda_on() const noexcept { return shift_pedal_ >= 0 && pedals_[shift_pedal_].on; }
  [[nodiscard]] bool sostenuto_holds(int damper) const noexcept { return sos_held_.test(damper); }
  /// Engagement of a damper at now(), which may lie between ticks: for an event-time update
  /// in the physics (B5 option b), for example from a sink's on_throw.
  [[nodiscard]] double engagement_now(int damper) const noexcept {
    if (damper < 0 || damper >= spec_.num_dampers) return 1.0;
    double lift[ControlSpec::kMaxPedals];
    pedal_lifts(now_, lift);
    return engagement_at(damper, now_, lift);
  }
  /// Times the pre-roll queue overflowed (see kMaxPendingEvents).
  [[nodiscard]] std::uint32_t overflow_count() const noexcept { return overflows_; }

 private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min();

  struct KeyState {
    std::int64_t release_time = kNever;  ///< start of the damper's release ramp
    double ramp_samples = 1.0;           ///< its length
    std::uint16_t pending = 0;           ///< note-ons waiting in the pre-roll
    bool down = false;
  };
  /// A lift pedal's smoothed position is target + (y0 - target) exp(-(t - t0) / tau).
  struct PedalState {
    std::int64_t t0 = 0;
    double y0 = 0.0;
    double target = 0.0;
    std::uint8_t value = 0;  ///< last 7-bit value
    bool on = false;         ///< switches: value >= on_value
  };
  struct Delayed {
    std::int64_t time = 0;
    std::int64_t arrival = 0;
    MidiEvent event;
  };

  static std::int64_t event_time(const TimedMidi& e, std::int64_t start, int n, std::int64_t prev) noexcept {
    std::int64_t off = e.offset < 0 ? 0 : e.offset;
    if (off > n - 1) off = n > 0 ? n - 1 : 0;
    const std::int64_t t = start + off;
    return t < prev ? prev : t;
  }

  [[nodiscard]] double tau_samples(int pedal) const noexcept { return spec_.pedals[pedal].smoothing_s * fs_; }

  static double smoothed(const PedalState& ps, std::int64_t t, double tau) noexcept {
    if (!(tau > 0.0) || ps.y0 == ps.target) return ps.target;
    const std::int64_t dt = t - ps.t0;
    if (dt <= 0) return ps.y0;
    const double x = static_cast<double>(dt) / tau;
    if (x >= kSettledTimeConstants) return ps.target;
    return fmadd(ps.y0 - ps.target, std::exp(-x), ps.target);
  }

  /// Every pedal's lift at time t (lift pedals through their curve, switches 0 or 1).
  void pedal_lifts(std::int64_t t, double* lift) const noexcept PM_NONBLOCKING {
    for (int i = 0; i < spec_.num_pedals; ++i) {
      const PedalSpec& p = spec_.pedals[i];
      if (p.role == PedalRole::lift) {
        lift[i] = p.curve.lift(smoothed(pedals_[i], t, tau_samples(i)));
      } else {
        lift[i] = pedals_[i].on ? 1.0 : 0.0;
      }
    }
  }

  /// The key's hold on its damper at time t. A pending strike (pre-roll) lifts the damper
  /// for the physics but is not a key down, so it counts only `with_pending`.
  [[nodiscard]] double key_hold(int note, std::int64_t t, bool with_pending) const noexcept {
    const KeyState& k = keys_[note];
    if (k.down || (with_pending && k.pending > 0)) return 1.0;
    if (k.release_time == kNever) return 0.0;
    return 1.0 - smoothstep(static_cast<double>(t - k.release_time) / k.ramp_samples);
  }

  [[nodiscard]] double sostenuto_hold(int d, std::int64_t t) const noexcept {
    if (sos_held_.test(d)) return 1.0;
    if (sos_release_time_[d] == kNever) return 0.0;
    return 1.0 - smoothstep(static_cast<double>(t - sos_release_time_[d]) / sos_ramp_samples_[d]);
  }

  /// (1 - pedal lift) (1 - hold) of damper d at time t, given every pedal's lift at t.
  [[nodiscard]] double engagement_at(int d, std::int64_t t, const double* lift,
                                     bool with_pending = true) const noexcept {
    double pedal = 0.0;
    for (int i = 0; i < spec_.num_pedals; ++i)
      if (spec_.pedals[i].role == PedalRole::lift && spec_.pedals[i].dampers.test(d) && lift[i] > pedal)
        pedal = lift[i];
    double hold = 0.0;
    const int key = spec_.damper_key[d];
    if (key >= 0) hold = key_hold(key, t, with_pending);
    const double sh = sostenuto_hold(d, t);
    if (sh > hold) hold = sh;
    return (1.0 - pedal) * (1.0 - hold);
  }

  /// Apply the events the pre-roll delayed until now.
  template <class Sink>
  void apply_due(Sink& sink) noexcept PM_NONBLOCKING {
    while (queue_count_ > 0 && queue_[queue_head_].time <= now_) {
      const Delayed d = queue_[queue_head_];
      queue_head_ = (queue_head_ + 1) % kMaxPendingEvents;
      --queue_count_;
      apply(d.event, d.arrival, sink);
    }
  }

  /// A message arrives at now(): decode it, then apply it, or queue it for the pre-roll.
  template <class Sink>
  void arrive(const TimedMidi& m, Sink& sink) noexcept PM_NONBLOCKING {
    const MidiEvent e = decoder_.decode(m.bytes, m.size <= 3 ? m.size : 0);
    if (e.kind == MidiEventKind::none) return;
    if (spec_.pre_roll_samples == 0) {
      apply(e, now_, sink);
      return;
    }
    if (queue_count_ == kMaxPendingEvents) {  // overflow: everything queued takes effect now
      ++overflows_;
      while (queue_count_ > 0) {
        const Delayed d = queue_[queue_head_];
        queue_head_ = (queue_head_ + 1) % kMaxPendingEvents;
        --queue_count_;
        apply(d.event, d.arrival, sink);
      }
    }
    if (e.kind == MidiEventKind::key_down) {
      KeyState& k = keys_[e.number];
      ++k.pending;  // at most kMaxPendingEvents, so it cannot wrap
      pending_keys_.set(e.number);
    }
    queue_[(queue_head_ + queue_count_) % kMaxPendingEvents] =
        Delayed{now_ + spec_.pre_roll_samples, now_, e};
    ++queue_count_;
  }

  /// One event takes effect at now().
  template <class Sink>
  void apply(const MidiEvent& e, std::int64_t arrival, Sink& sink) noexcept PM_NONBLOCKING {
    switch (e.kind) {
      case MidiEventKind::key_down:
        press_key(e.number, e.velocity14, arrival, sink);
        break;
      case MidiEventKind::key_up:
        release_key(e.number, e.velocity14, sink);
        break;
      case MidiEventKind::control:
        for (int i = 0; i < spec_.num_pedals; ++i)
          if (spec_.pedals[i].controller == e.number) set_pedal(i, e.value);
        break;
      case MidiEventKind::all_sound_off:
        sink.on_sound_off(now_);
        break;
      case MidiEventKind::reset_controllers:
        for (int i = 0; i < spec_.num_pedals; ++i) set_pedal(i, 0);
        break;
      case MidiEventKind::all_notes_off:
        for (int k = spec_.lowest_note; k <= spec_.highest_note; ++k)
          if (keys_[k].down) release_key(k, params_.notes_off_release_velocity14, sink);
        break;
      default:
        break;
    }
  }

  template <class Sink>
  void press_key(int note, std::uint16_t v14, std::int64_t arrival, Sink& sink) noexcept PM_NONBLOCKING {
    KeyState& k = keys_[note];
    if (k.pending > 0) {
      --k.pending;
      if (k.pending == 0) pending_keys_.set(note, false);
    }
    HammerThrow t;
    t.time = now_;
    t.arrival = arrival;
    t.touch = params_.touch.touch(v14);
    t.speed_mps = params_.touch.speed_for_touch(t.touch);
    t.velocity14 = v14;
    t.damper = key_damper_[note];
    t.key = static_cast<std::uint8_t>(note);
    t.una_corda = una_corda_on();
    t.restrike = k.down;
    k.down = true;
    keys_down_.set(note);
    sink.on_throw(t);
  }

  template <class Sink>
  void release_key(int note, std::uint16_t v14, Sink& sink) noexcept PM_NONBLOCKING {
    KeyState& k = keys_[note];
    if (!k.down) return;  // only the first note-off releases
    k.down = false;
    keys_down_.set(note, false);
    KeyRelease r;
    r.time = now_;
    r.velocity14 = v14;
    r.damper = key_damper_[note];
    r.key = static_cast<std::uint8_t>(note);
    if (r.damper >= 0) {
      r.ramp_s = params_.release.time_s(v14);
      k.release_time = now_;
      k.ramp_samples = r.ramp_s * fs_;
    }
    sink.on_release(r);
  }

  /// A pedal's controller takes `value` at now().
  void set_pedal(int i, std::uint8_t value) noexcept PM_NONBLOCKING {
    const PedalSpec& p = spec_.pedals[i];
    PedalState& ps = pedals_[i];
    ps.value = value;
    switch (p.role) {
      case PedalRole::lift: {
        const double tau = tau_samples(i);
        ps.y0 = smoothed(ps, now_, tau);
        ps.t0 = now_;
        ps.target = value / 127.0;
        break;
      }
      case PedalRole::sostenuto: {
        const bool on = value >= p.on_value;
        if (on && !ps.on) sostenuto_catch(p);
        if (!on && ps.on) sostenuto_release();
        ps.on = on;
        break;
      }
      case PedalRole::shift:
        ps.on = value >= p.on_value;
        break;
      default:
        break;
    }
  }

  /// Rising edge of the sostenuto: catch dampers (SostenutoMode, B13).
  void sostenuto_catch(const PedalSpec& p) noexcept PM_NONBLOCKING {
    double lift[ControlSpec::kMaxPedals];
    pedal_lifts(now_, lift);
    for (int d = 0; d < spec_.num_dampers; ++d) {
      if (!p.dampers.test(d)) continue;
      bool catches = false;
      if (params_.sostenuto_mode == SostenutoMode::keys_down) {
        catches = spec_.damper_key[d] >= 0 && keys_[spec_.damper_key[d]].down;
      } else {
        // A strike still in the pre-roll came after this edge in the event order: not caught.
        catches = 1.0 - engagement_at(d, now_, lift, false) >= params_.sostenuto_catch_lift;
      }
      if (catches) {
        sos_held_.set(d);
        sos_release_time_[d] = kNever;
      }
    }
  }

  /// Falling edge: the held dampers fall with the sostenuto release velocity.
  void sostenuto_release() noexcept PM_NONBLOCKING {
    const double ramp = params_.release.time_s(params_.sostenuto_release_velocity14) * fs_;
    for (int d = 0; d < spec_.num_dampers; ++d) {
      if (!sos_held_.test(d)) continue;
      sos_release_time_[d] = now_;
      sos_ramp_samples_[d] = ramp;
    }
    sos_held_ = Bits128{};
  }

  /// The control tick at now().
  template <class Sink>
  void tick(Sink& sink) noexcept PM_NONBLOCKING {
    frame_.time = now_;
    pedal_lifts(now_, frame_.pedal_lift);
    for (int i = 0; i < spec_.num_pedals; ++i) frame_.pedal_position[i] = pedal_position(i);
    Bits128 changed;
    for (int d = 0; d < spec_.num_dampers; ++d) {
      const double e = engagement_at(d, now_, frame_.pedal_lift);
      if (e != frame_.engagement[d]) changed.set(d);
      frame_.engagement[d] = e;
    }
    frame_.changed = changed;
    frame_.keys_down = keys_down_;
    frame_.strikes_pending = pending_keys_;
    frame_.sostenuto_held = sos_held_;
    frame_.sostenuto_on = sostenuto_on();
    frame_.una_corda_on = una_corda_on();
    sink.on_tick(frame_);
  }

  ControlSpec spec_;
  ControlParams params_;
  MidiDecoder decoder_;
  double fs_ = 48000.0;
  bool configured_ = false;
  int sostenuto_pedal_ = -1;
  int shift_pedal_ = -1;
  std::int64_t now_ = 0;
  std::int64_t next_tick_ = 0;
  std::int16_t key_damper_[ControlSpec::kMaxKeys] = {};
  KeyState keys_[ControlSpec::kMaxKeys];
  Bits128 keys_down_;
  Bits128 pending_keys_;
  PedalState pedals_[ControlSpec::kMaxPedals];
  std::int64_t sos_release_time_[ControlSpec::kMaxDampers] = {};
  double sos_ramp_samples_[ControlSpec::kMaxDampers] = {};
  Bits128 sos_held_;
  Delayed queue_[kMaxPendingEvents];
  int queue_head_ = 0;
  int queue_count_ = 0;
  std::uint32_t overflows_ = 0;
  ControlFrame frame_;
};

}  // namespace pm
