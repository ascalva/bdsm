#pragma once
// -- Control / ControlLayer: MIDI in; hammer throws and the dampers' engagement out, on time ----------------
// OBJECT:    the player's side of an instrument: every key's, pedal's and damper's state, run over the
//            events of each audio block. It takes MIDI messages with their sample offsets, and tells a
//            sink, in time order, what the physics must do: strike this key at this speed, this key was
//            let go, here is how far each damper is down for the next 32 samples, now render so many.
// INVARIANT: the throws, releases, sound-offs and frames that the sink gets depend only on the spec, the
//            sample rate, the setters' calls and the events with their absolute times, bit for bit, never
//            on how the host cuts time into blocks; the render calls between them cover every sample once,
//            in order;
//            process(), reset() and the setters never allocate, lock or call the system
//            (BDSM_NONBLOCKING; all storage is fixed, about 14 kB).
// ENFORCED:  test: test_control_layer.cpp's "block-size invariance: blocks of 1, 7, 32, 128, 1024 and
//            random splits are bit-identical", "timing: ticks on the absolute count, events at their
//            sample, clamped offsets, empty blocks" and a case per behaviour below; test_realtime.cpp's
//            "T5 no allocation in the control layer: events, ticks, pre-roll, setters"; static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests where the compiler has it.
// SEE:       control_spec.hpp (the keyboard as data, and what engagement is); midi.hpp (what a message
//            decodes to); curves.hpp (the curves); assemblies/dampers.hpp (a sink's side: engagement to
//            dashpots); ADR-0002 8.3, rows B3-B5, B11-B15, B24 and B25 (the decisions).
//
// A pianist does two things to a string: throws a hammer at it, and lets a damper touch it or not. This
// layer turns a stream of MIDI messages into exactly those, and it says when: a throw to the sample, a damper
// at the next control tick (below).
//
//   event                       what happens at its sample
//   note-on                     a hammer throw at the touch curve's speed (on_throw); the key is down, and
//                               the next frame has its damper up
//   first note-off of a key     its damper starts to fall, over the release velocity's time (on_release)
//   sustain pedal               a new target for its smoothed position, which lifts the dampers by degrees
//   sostenuto pedal             going down it catches the raised dampers; coming up it lets them fall
//   una corda pedal             remembered, and read by every throw after it
//   all sound off (120)         on_sound_off: the sink silences the physics; keys and pedals stay as they are
//   reset controllers (121)     every pedal to 0
//   all notes off (123)         every key that is down is released
//
// Time is the number of samples since reset(). An event takes effect at its own sample (or a fixed number of
// samples later, the pre-roll, if the spec announces its notes ahead: control_spec.hpp). Every 32nd sample,
// at the multiples of kControlPeriod, comes a control tick: the layer works out how far each damper is on its
// string and gives the sink a ControlFrame, which holds until the next tick. What process() does at each
// stop, in this order:
//
//   1. events the pre-roll delayed until now, oldest first
//   2. the messages that arrive at this sample, in arrival order
//   3. the control tick, if this sample is a multiple of 32: so a frame knows of every event at its sample
//   4. render the samples up to the next stop: the next message, delayed event, tick or the block's end
//
// A block that ends on a tick leaves that tick to the next block, after the messages at that block's first
// sample; they are at the same time, and must come first. So everything a block of n > 0 samples emits is
// timed in [start, start + n).
//
// Why the output does not depend on the blocks. Every change of state happens at an event or a tick, at a
// time the event stream alone fixes, and everything that moves in between is a closed form of the time since
// its last change, never a recursion over samples or blocks. The two forms:
//
//   a pedal's position    p(t) = target + (p(t0) - target) exp(-(t - t0) / (tau fs)), from its last change
//                         at t0: the one-pole filter's own answer, tau its time constant [s]
//   a falling damper      hold(t) = 1 - smoothstep((t - t_release) / ramp), from 1 to 0 over the ramp
//                         [samples] of its release velocity (curves.hpp's ReleaseRamp)
//
// They are evaluated at ticks and events only, so nothing here costs work per sample.
//
// A sink is a type derived from ControlSink that hides the callbacks it wants. process() is a template over
// it, so the calls are ordinary inline ones, not virtual. The order of the calls is the order in time.
//
// Not here: the physics of any of it. The layer never sees a string: a sink strikes the hammers, sets the
// dampers' dashpots and renders. Nor is anything here a piano's: see control_spec.hpp. The plugin's stub
// instrument (engine/stub_piano.hpp) does not use this layer: it reads its MIDI itself.

#include <cmath>
#include <cstdint>
#include <limits>

#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/control/midi.hpp"
#include "bdsm/fp.hpp"

namespace bdsm {

// ===========================================================================================================
// What goes in, and what a sink gets
// ===========================================================================================================

/// One MIDI 1.0 message at a sample offset in the block passed to ControlLayer::process. A plain value, so a
/// host's MIDI buffer copies into an array of them without allocating.
struct TimedMidi {
  std::int32_t offset = 0;            ///< its sample in the block, 0 to block size - 1; sorted by offset
  std::uint8_t size = 0;              ///< bytes used (1-3); a longer message (system exclusive) is ignored
  std::uint8_t bytes[3] = {0, 0, 0};  ///< the message, status byte first (midi.hpp)
};

/// A hammer throw: the physics strikes key `key` with `speed_mps` before rendering sample `time`.
struct HammerThrow {
  std::int64_t time = 0;     ///< the throw's sample, counted from reset(): the note-on's plus the pre-roll
  std::int64_t arrival = 0;  ///< the note-on's own sample
  double speed_mps = 0.0;    ///< the hammer's speed [m/s], from the touch curve
  double touch = 0.0;        ///< the touch u' = u^gamma in [0, 1] behind that speed (curves.hpp)
  std::uint16_t velocity14 = 0;  ///< the velocity it came from, in 14 bits
  std::int16_t damper = -1;      ///< the key's damper, up for as long as the key is down (-1: it has none)
  std::uint8_t key = 0;          ///< the key's MIDI note
  bool una_corda = false;        ///< whether the una corda pedal was down at the throw: fixed for this strike
  bool restrike = false;         ///< whether the key was already down (two note-ons with no note-off between)
};

/// A key let go: by the first note-off after its note-on, or by All Notes Off (controller 123).
struct KeyRelease {
  std::int64_t time = 0;         ///< its sample, counted from reset()
  double ramp_s = 0.0;           ///< how long the key's damper takes to fall [s]; 0 for a key without one
  std::uint16_t velocity14 = 0;  ///< the release velocity, in 14 bits
  std::int16_t damper = -1;      ///< the key's damper (-1: it has none)
  std::uint8_t key = 0;          ///< the key's MIDI note
};

/// One control tick: how far each damper is on its string for the samples [time, time + kControlPeriod),
/// constant over them, and the keys and pedals as they stand at `time`. The sink reads it during on_tick;
/// the layer writes the next one over it.
struct ControlFrame {
  std::int64_t time = 0;  ///< the tick's sample, a multiple of kControlPeriod
  int num_dampers = 0;    ///< how many entries of engagement count
  int num_pedals = 0;     ///< how many entries of pedal_position and pedal_lift count
  /// Per damper: 0 lifted, 1 fully on its string, (1 - pedal lift) (1 - hold) (control_spec.hpp). After
  /// reset() every damper is on its string, and the first frame reports its changes against that.
  double engagement[ControlSpec::kMaxDampers] = {};
  Bits128 changed;  ///< the dampers whose engagement differs from the last frame's: the ones to update
  /// Per pedal: a lift pedal's smoothed position in [0, 1] at `time`; a switch's value / 127.
  double pedal_position[ControlSpec::kMaxPedals] = {};
  /// Per pedal: a lift pedal's lift, its position through its LiftCurve; a switch's state, 1 on or 0 off.
  double pedal_lift[ControlSpec::kMaxPedals] = {};
  /// Per pedal: the lift that it is going to, which a lift pedal's smoothed position reaches only later: so a
  /// sink knows that dampers will move before the first one does. A switch's is its lift.
  double pedal_goal[ControlSpec::kMaxPedals] = {};
  Bits128 keys_down;  ///< the keys that are down
  /// The keys with a throw still to come (only with a pre-roll): their dampers are up already, and the
  /// physics can wake their strings at this tick.
  Bits128 strikes_pending;
  Bits128 sostenuto_held;     ///< the dampers the sostenuto holds up
  bool sostenuto_on = false;  ///< whether the sostenuto pedal is down
  bool una_corda_on = false;  ///< whether the una corda pedal is down
};

/// What ControlLayer::process calls, all doing nothing: derive from it and hide the callbacks you need. The
/// calls are resolved at compile time, on the derived type. They run on the audio thread, inside process(),
/// so they must be real-time safe themselves; a callback may ask the layer its state (engagement_now).
struct ControlSink {
  /// Render `count` samples (at least 1) from `offset` in the block on.
  void render(int /*offset*/, int /*count*/) noexcept {}
  /// Strike a key.
  void on_throw(const HammerThrow& /*t*/) noexcept {}
  /// A key was let go.
  void on_release(const KeyRelease& /*r*/) noexcept {}
  /// All Sound Off (controller 120) at this sample: silence everything that rings.
  void on_sound_off(std::int64_t /*time*/) noexcept {}
  /// The dampers and pedals from this tick on.
  void on_tick(const ControlFrame& /*f*/) noexcept {}
};

// ===========================================================================================================
// The control layer
// ===========================================================================================================

/// One instrument's control layer (the overview above). Off the audio thread: construct, configure(). On
/// it: process() once per block, and the setters and reset() between blocks. One thread at a time. A value
/// of fixed size that owns no memory outside itself.
class ControlLayer {
 public:
  /// Events the pre-roll can hold. When one more arrives, all the queued events take effect at once, in
  /// order (early, but never reordered), and overflow_count() counts it. A strike thrown so may come before
  /// any tick has lifted its damper or named its key (ControlFrame::strikes_pending).
  static constexpr int kMaxPendingEvents = 256;
  /// A smoothed position counts as settled this many time constants after a change: what is left, e^-40 of
  /// the step or 4e-18, is below a double's rounding at 1.
  static constexpr double kSettledTimeConstants = 40.0;

  // -- Construction and configuration, off the audio thread -------------------------------------------------

  /// A layer with no keys or pedals: process() only renders until configure() succeeds.
  ControlLayer() noexcept {
    for (std::int16_t& d : key_damper_) d = -1;
  }

  /// Check spec (invalid_field) and take a copy of it, at the sample rate fs [Hz], then reset(). Returns
  /// invalid_argument and changes nothing for an invalid spec. Off the audio thread.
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

  // -- Per block, on the audio thread -----------------------------------------------------------------------

  /// Back to time 0: every key up, every pedal at 0, every damper on its string (unless a lift curve is above
  /// 0 at position 0, its bite below width / 2), no velocity prefix waiting and no event pending. Tells the
  /// sink nothing. The parameters (set_params, set_pedal_curve) stay.
  void reset() noexcept BDSM_NONBLOCKING {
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

  /// Process one block of n samples with its `count` messages: each takes effect at its offset (plus the
  /// pre-roll), and the sink gets the actions and the render calls in time order (the overview above has
  /// the order at one sample). An offset outside [0, n) is clamped into it, and a message earlier than its
  /// predecessor takes effect at its predecessor's sample. A block of 0 samples applies its messages at
  /// now() and renders nothing. Unconfigured, it only renders. Real-time safe if the sink is; the cost is
  /// per event and per tick (bench_control.cpp's BM_ControlBlock).
  template <class Sink>
  void process(const TimedMidi* events, int count, int n, Sink& sink) noexcept BDSM_NONBLOCKING {
    if (n < 0) n = 0;
    if (events == nullptr || count < 0) count = 0;
    const std::int64_t start = now_;
    const std::int64_t end = start + n;
    if (!configured_) {
      if (n > 0) sink.render(0, n);
      now_ = end;
      return;
    }
    std::int64_t prev = start;  // the sample of the message before the next one
    int i = 0;                  // the next message to arrive
    // One pass per stop: a sample at which something happens. The loop's test comes last, so a block of 0
    // samples still applies its messages, and it leaves the tick to the next block: a later message at the
    // same sample must come before it. A block that ends on a tick stops there too, for the same reason.
    do {
      // 1. What the pre-roll delayed until now: it arrived before anything that arrives now.
      apply_due(sink);
      // 2. The messages at this sample.
      while (i < count) {
        const std::int64_t t = event_time(events[i], start, n, prev);
        if (t > now_) break;
        prev = t;
        arrive(events[i], sink);
        ++i;
      }
      if (n == 0) break;
      // 3. The tick, after the events at its sample.
      if (now_ == next_tick_) {
        tick(sink);
        next_tick_ += kControlPeriod;
      }
      // 4. Render up to the next stop, which is past now(): every event and tick due now is done.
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

  // -- Parameters, on the audio thread between blocks -------------------------------------------------------

  /// Replace the parameters a host may turn, effective from now(): the next throw, release or catch uses
  /// them, and a damper already falling keeps its ramp. Returns false and changes nothing when
  /// invalid_field(params) names a field.
  bool set_params(const ControlParams& params) noexcept BDSM_NONBLOCKING {
    if (invalid_field(params) != nullptr) return false;
    params_ = params;
    return true;
  }

  /// Change a lift pedal's curve and smoothing time [s] from now() on. Its position glides on from where it
  /// is (with a smoothing time of 0 it jumps to where it was going); its lift may jump with the curve.
  /// Returns false and changes nothing for another role or invalid values.
  bool set_pedal_curve(int pedal, const LiftCurve& curve, double smoothing_s) noexcept BDSM_NONBLOCKING {
    if (pedal < 0 || pedal >= spec_.num_pedals) return false;
    PedalSpec& p = spec_.pedals[pedal];
    if (p.role != PedalRole::lift || !curve.valid()) return false;
    if (!(smoothing_s >= 0.0 && smoothing_s <= PedalSpec::kMaxSmoothingS)) return false;
    // Where the position is now becomes the start of a new glide, before the time constant changes.
    PedalState& ps = pedals_[pedal];
    ps.y0 = smoothed(ps, now_, tau_samples(pedal));
    ps.t0 = now_;
    p.curve = curve;
    p.smoothing_s = smoothing_s;
    return true;
  }

  // -- State ------------------------------------------------------------------------------------------------
  // Questions about now(), for the thread that runs process(), the sink's callbacks included. None changes
  // anything. An index that does not exist answers no, -1 or 0; from engagement_now, 1 (on its string).

  /// Whether configure() has succeeded.
  [[nodiscard]] bool configured() const noexcept { return configured_; }
  /// The time: samples since reset().
  [[nodiscard]] std::int64_t now() const noexcept { return now_; }
  /// The sample rate [Hz].
  [[nodiscard]] double fs() const noexcept { return fs_; }
  /// The keyboard it runs, with the pedal curves as they stand (set_pedal_curve changes them here); its
  /// params are the ones it started with (params() has the current ones).
  [[nodiscard]] const ControlSpec& spec() const noexcept { return spec_; }
  /// The parameters in use.
  [[nodiscard]] const ControlParams& params() const noexcept { return params_; }
  /// The decoder, for its velocity prefixes and its key range.
  [[nodiscard]] const MidiDecoder& decoder() const noexcept { return decoder_; }
  /// The last tick's frame (after reset() and before the first tick: every damper on its string).
  [[nodiscard]] const ControlFrame& frame() const noexcept { return frame_; }
  /// Whether a key is down.
  [[nodiscard]] bool key_down(int note) const noexcept { return keys_down_.test(note); }
  /// Whether a key has a throw waiting in the pre-roll.
  [[nodiscard]] bool strike_pending(int note) const noexcept { return pending_keys_.test(note); }
  /// The damper a key lifts, or -1.
  [[nodiscard]] int damper_of(int note) const noexcept {
    return (note >= 0 && note < ControlSpec::kMaxKeys) ? key_damper_[note] : -1;
  }
  /// The last value of a pedal's controller, 0-127.
  [[nodiscard]] int pedal_value(int pedal) const noexcept {
    return (pedal >= 0 && pedal < spec_.num_pedals) ? pedals_[pedal].value : 0;
  }
  /// The smoothed position in [0, 1] of a lift pedal at now() (value / 127 for a switch).
  [[nodiscard]] double pedal_position(int pedal) const noexcept {
    if (pedal < 0 || pedal >= spec_.num_pedals) return 0.0;
    if (spec_.pedals[pedal].role != PedalRole::lift) return pedals_[pedal].value / 127.0;
    return smoothed(pedals_[pedal], now_, tau_samples(pedal));
  }
  /// Whether the sostenuto pedal is down (false without one).
  [[nodiscard]] bool sostenuto_on() const noexcept {
    return sostenuto_pedal_ >= 0 && pedals_[sostenuto_pedal_].on;
  }
  /// Whether the una corda pedal is down (false without one).
  [[nodiscard]] bool una_corda_on() const noexcept { return shift_pedal_ >= 0 && pedals_[shift_pedal_].on; }
  /// Whether the sostenuto holds a damper up.
  [[nodiscard]] bool sostenuto_holds(int damper) const noexcept { return sos_held_.test(damper); }
  /// How far a damper is on its string at now(), which may lie between two ticks: for physics that must act
  /// at an event's own sample. A sink's on_throw finds the struck key's damper already up here, while the
  /// frame that says so comes at the next tick.
  [[nodiscard]] double engagement_now(int damper) const noexcept {
    if (damper < 0 || damper >= spec_.num_dampers) return 1.0;
    double lift[ControlSpec::kMaxPedals];
    pedal_lifts(now_, lift);
    return engagement_at(damper, now_, lift);
  }
  /// How often the pre-roll queue overflowed since reset() (kMaxPendingEvents).
  [[nodiscard]] std::uint32_t overflow_count() const noexcept { return overflows_; }

 private:
  // -- Internals: the state's pieces ------------------------------------------------------------------------

  /// The start of a ramp that never began.
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::min();

  /// One key.
  struct KeyState {
    std::int64_t release_time = kNever;  ///< when it was last let go: the start of its damper's fall
    double ramp_samples = 1.0;           ///< how long that fall takes [samples]
    std::uint16_t pending = 0;           ///< its note-ons waiting in the pre-roll
    bool down = false;                   ///< whether it is down
  };
  /// One pedal. A lift pedal's smoothed position at time t is target + (y0 - target) exp(-(t - t0) / tau).
  struct PedalState {
    std::int64_t t0 = 0;     ///< lift: when it last changed (a message, or a new curve)
    double y0 = 0.0;         ///< lift: its position then, in [0, 1]
    double target = 0.0;     ///< lift: where it is going, value / 127
    std::uint8_t value = 0;  ///< the last value of its controller, 0-127
    bool on = false;         ///< switches: whether it is down, value >= on_value
  };
  /// One event waiting in the pre-roll.
  struct Delayed {
    std::int64_t time = 0;     ///< when it takes effect
    std::int64_t arrival = 0;  ///< when it arrived
    MidiEvent event;           ///< what it is
  };

  // -- Internals: what moves, as functions of time ----------------------------------------------------------

  /// The absolute sample of a message in a block of n samples from `start` on: its offset clamped into the
  /// block, and never before `prev`, its predecessor's (so a badly sorted buffer keeps its order).
  static std::int64_t event_time(const TimedMidi& e, std::int64_t start, int n, std::int64_t prev) noexcept {
    std::int64_t off = e.offset < 0 ? 0 : e.offset;
    if (off > n - 1) off = n > 0 ? n - 1 : 0;
    const std::int64_t t = start + off;
    return t < prev ? prev : t;
  }

  /// A lift pedal's smoothing time constant in samples.
  [[nodiscard]] double tau_samples(int pedal) const noexcept { return spec_.pedals[pedal].smoothing_s * fs_; }

  /// A lift pedal's position at time t, for a time constant tau [samples]: the closed form of the overview.
  /// Exactly the target when it is not smoothed (tau 0) or has settled: a pedal at rest reads its value / 127
  /// and not nearly so, and gives the same engagement at every tick, so that no damper changes.
  static double smoothed(const PedalState& ps, std::int64_t t, double tau) noexcept {
    if (!(tau > 0.0) || ps.y0 == ps.target) return ps.target;
    const std::int64_t dt = t - ps.t0;
    if (dt <= 0) return ps.y0;
    const double x = static_cast<double>(dt) / tau;
    if (x >= kSettledTimeConstants) return ps.target;
    return fmadd(ps.y0 - ps.target, std::exp(-x), ps.target);
  }

  /// Every pedal's lift at time t into lift[0..num_pedals): a lift pedal's position through its curve, a
  /// switch's 0 or 1.
  void pedal_lifts(std::int64_t t, double* lift) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < spec_.num_pedals; ++i) {
      const PedalSpec& p = spec_.pedals[i];
      if (p.role == PedalRole::lift) {
        lift[i] = p.curve.lift(smoothed(pedals_[i], t, tau_samples(i)));
      } else {
        lift[i] = pedals_[i].on ? 1.0 : 0.0;
      }
    }
  }

  /// How far key `note` holds its damper up at time t, in [0, 1]: 1 while it is down, then along its release
  /// ramp to 0. A strike waiting in the pre-roll lifts the damper for the physics but is not a key down, so
  /// it counts only `with_pending`.
  [[nodiscard]] double key_hold(int note, std::int64_t t, bool with_pending) const noexcept {
    const KeyState& k = keys_[note];
    if (k.down || (with_pending && k.pending > 0)) return 1.0;
    if (k.release_time == kNever) return 0.0;
    return 1.0 - smoothstep(static_cast<double>(t - k.release_time) / k.ramp_samples);
  }

  /// How far the sostenuto holds damper d up at time t, in [0, 1]: 1 while it holds it, then along its own
  /// ramp to 0.
  [[nodiscard]] double sostenuto_hold(int d, std::int64_t t) const noexcept {
    if (sos_held_.test(d)) return 1.0;
    if (sos_release_time_[d] == kNever) return 0.0;
    return 1.0 - smoothstep(static_cast<double>(t - sos_release_time_[d]) / sos_ramp_samples_[d]);
  }

  /// The engagement of damper d at time t, (1 - pedal lift) (1 - hold), given every pedal's lift at t. Of
  /// several pedals only the highest lift counts, and of its key's and the sostenuto's holds the higher one.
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

  // -- Internals: events ------------------------------------------------------------------------------------

  /// Apply the events the pre-roll delayed until now, in the order they arrived.
  template <class Sink>
  void apply_due(Sink& sink) noexcept BDSM_NONBLOCKING {
    while (queue_count_ > 0 && queue_[queue_head_].time <= now_) {
      const Delayed d = queue_[queue_head_];
      queue_head_ = (queue_head_ + 1) % kMaxPendingEvents;
      --queue_count_;
      apply(d.event, d.arrival, sink);
    }
  }

  /// A message arrives at now(): decode it, then apply it, or with a pre-roll queue it (and mark a note-on's
  /// key as struck soon).
  template <class Sink>
  void arrive(const TimedMidi& m, Sink& sink) noexcept BDSM_NONBLOCKING {
    const MidiEvent e = decoder_.decode(m.bytes, m.size <= 3 ? m.size : 0);
    if (e.kind == MidiEventKind::none) return;
    if (spec_.pre_roll_samples == 0) {
      apply(e, now_, sink);
      return;
    }
    if (queue_count_ == kMaxPendingEvents) {  // full: everything queued takes effect now, in order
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

  /// One event takes effect at now(): the table of the overview.
  template <class Sink>
  void apply(const MidiEvent& e, std::int64_t arrival, Sink& sink) noexcept BDSM_NONBLOCKING {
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

  /// A key goes down: the throw, with the touch curve and the una corda pedal as they are now. A key that is
  /// already down is struck again.
  template <class Sink>
  void press_key(int note, std::uint16_t v14, std::int64_t arrival, Sink& sink) noexcept BDSM_NONBLOCKING {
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

  /// A key is let go: its damper starts to fall, over the release velocity's time. A note-off for a key that
  /// is up does nothing.
  template <class Sink>
  void release_key(int note, std::uint16_t v14, Sink& sink) noexcept BDSM_NONBLOCKING {
    KeyState& k = keys_[note];
    if (!k.down) return;  // a restruck key's second note-off, or a stray one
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

  /// Pedal i's controller takes `value` (0-127) at now(): a lift pedal starts a new glide from where it is; a
  /// switch may cross its threshold, and the sostenuto acts on the crossing.
  void set_pedal(int i, std::uint8_t value) noexcept BDSM_NONBLOCKING {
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

  /// The sostenuto goes down: of the dampers it acts on, hold up those its mode catches (SostenutoMode). A
  /// damper caught on its way down goes back up, all the way.
  void sostenuto_catch(const PedalSpec& p) noexcept BDSM_NONBLOCKING {
    double lift[ControlSpec::kMaxPedals];
    pedal_lifts(now_, lift);
    for (int d = 0; d < spec_.num_dampers; ++d) {
      if (!p.dampers.test(d)) continue;
      bool catches = false;
      if (params_.sostenuto_mode == SostenutoMode::keys_down) {
        catches = spec_.damper_key[d] >= 0 && keys_[spec_.damper_key[d]].down;
      } else {
        // A strike still in the pre-roll came after this edge in the event order: not caught.
        // The same rule for every way a damper can be up: its key, a pedal, a ramp not yet finished.
        catches = 1.0 - engagement_at(d, now_, lift, false) >= params_.sostenuto_catch_lift;
      }
      if (catches) {
        sos_held_.set(d);
        sos_release_time_[d] = kNever;
      }
    }
  }

  /// The sostenuto comes up: the dampers it held start to fall, all over the time of the parameters'
  /// sostenuto release velocity. (One whose key or another pedal still holds it stays up: engagement_at.)
  void sostenuto_release() noexcept BDSM_NONBLOCKING {
    const double ramp = params_.release.time_s(params_.sostenuto_release_velocity14) * fs_;
    for (int d = 0; d < spec_.num_dampers; ++d) {
      if (!sos_held_.test(d)) continue;
      sos_release_time_[d] = now_;
      sos_ramp_samples_[d] = ramp;
    }
    sos_held_ = Bits128{};
  }

  // -- Internals: the control tick --------------------------------------------------------------------------

  /// The control tick at now(): the next frame, from the state as it stands, to the sink.
  template <class Sink>
  void tick(Sink& sink) noexcept BDSM_NONBLOCKING {
    frame_.time = now_;
    pedal_lifts(now_, frame_.pedal_lift);
    for (int i = 0; i < spec_.num_pedals; ++i) {
      const PedalSpec& p = spec_.pedals[i];
      frame_.pedal_position[i] = pedal_position(i);
      frame_.pedal_goal[i] =
          p.role == PedalRole::lift ? p.curve.lift(pedals_[i].target) : frame_.pedal_lift[i];
    }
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

  // -- Data -------------------------------------------------------------------------------------------------

  ControlSpec spec_;            ///< the keyboard and pedals (set_pedal_curve changes a pedal's curve here)
  ControlParams params_;        ///< the parameters in use
  MidiDecoder decoder_;         ///< the messages' decoder, with the spec's key range and channels
  double fs_ = 48000.0;         ///< the sample rate [Hz]
  bool configured_ = false;     ///< whether configure() has succeeded
  int sostenuto_pedal_ = -1;    ///< which pedal is the sostenuto, or -1
  int shift_pedal_ = -1;        ///< which pedal is the una corda, or -1
  std::int64_t now_ = 0;        ///< the time: samples since reset()
  std::int64_t next_tick_ = 0;  ///< the next control tick's sample, a multiple of kControlPeriod
  std::int16_t key_damper_[ControlSpec::kMaxKeys] = {};  ///< per note: the damper its key lifts, or -1
  KeyState keys_[ControlSpec::kMaxKeys];                 ///< per note: the key's state
  Bits128 keys_down_;                                    ///< the keys that are down, as a set
  Bits128 pending_keys_;                                 ///< the keys with a throw waiting in the pre-roll
  PedalState pedals_[ControlSpec::kMaxPedals];           ///< per pedal: its state
  std::int64_t sos_release_time_[ControlSpec::kMaxDampers] = {};  ///< per damper: when the sostenuto let go
  double sos_ramp_samples_[ControlSpec::kMaxDampers] = {};  ///< per damper: how long it then takes to fall
  Bits128 sos_held_;                                        ///< the dampers the sostenuto holds up
  Delayed queue_[kMaxPendingEvents];                        ///< the pre-roll: a ring of delayed events
  int queue_head_ = 0;                                      ///< the oldest one's place in the ring
  int queue_count_ = 0;                                     ///< how many are waiting
  std::uint32_t overflows_ = 0;                             ///< how often the ring was full
  ControlFrame frame_;                                      ///< the last tick's frame
};

}  // namespace bdsm
