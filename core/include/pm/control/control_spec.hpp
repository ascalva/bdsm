#pragma once
// -- Control / ControlSpec: a keyboard and its pedals as data -----------------------------------------------
// OBJECT:    the description of an instrument's controls that a ControlLayer runs: which MIDI notes are
//            keys, which key lifts which damper, which controller is which pedal and what it lifts, how
//            far ahead a note is announced (the pre-roll), and the parameters a host may turn while it
//            plays (ControlParams: touch, release ramp, sostenuto). Plain values: the piano is one such
//            description (piano_control_spec(), at the end), an extended keyboard or a kit another.
// INVARIANT: a spec that invalid_field() passes is safe to run: every index in its range, one damper per
//            key at most, one sostenuto and one una corda pedal at most, no controller the decoder keeps
//            for itself, and every curve and time in use finite and in range. A refused spec changes
//            nothing.
// ENFORCED:  test: test_control_layer.cpp's "configure validates the map and keeps the previous one on
//            failure" (each field broken in turn), "the piano map: 88 keys, dampers up to F6, CC64 lift,
//            CC66 sostenuto, CC67 una corda" and "the map is data: two lift pedals on disjoint dampers, a
//            pedal-only damper, a partial sostenuto"; ControlLayer::configure() calls invalid_field().
// SEE:       control_layer.hpp (the engine that runs a spec, and the timing); curves.hpp (the curves);
//            midi.hpp (the controllers); assemblies/dampers.hpp (what a damper does to its string);
//            DESIGN.md, "Dampers and pedals"; ADR-0002, question 3, and 8.3, rows B3, B5 and B11-B15.
//
// A piano's controls are 88 keys and three pedals. What they do to the strings goes through two things
// only: a hammer thrown at a key's strings, and dampers lifted off strings or lowered onto them. This file
// says who acts on what; the engine in control_layer.hpp has no key or pedal of its own.
//
// How far a damper is on its string is its engagement: 0 fully lifted, 1 fully down. Two things may keep
// damper d up, a lift pedal and a hold (its key's or the sostenuto's), and both must let go before it rests:
//
//   engagement_d = (1 - pedal lift_d) (1 - hold_d)
//
//   pedal lift_d   the largest lift in [0, 1] of the lift pedals that act on d: each pedal's smoothed
//                  position through its half-pedal curve (LiftCurve)
//   hold_d         the largest in [0, 1] of: its key down (1); a strike announced on its key and still to
//                  come (1); its key's release ramp, from 1 to 0; the sostenuto's hold (1), then its ramp
//
// The three kinds of pedal (PedalRole). A MIDI controller (CC) is a numbered pedal, wheel or knob with a
// value from 0 to 127:
//   lift        the sustain pedal, controller 64: continuous, so a half-pressed one half-damps
//   sostenuto   controller 66, a switch: at the moment it goes down it catches the dampers that are up,
//               and holds just those until it comes up again
//   shift       una corda, controller 67, a switch: read once per note, when its hammer is thrown, so a
//               pedal moved during a note does not change it
//
// The pre-roll, an option the piano does not use. With pre_roll_samples = 0, the default and the decision of
// ADR-0002 (8.3, row B5), every event takes effect at its own sample. With N > 0 all of them take effect N
// samples late and a note-on is announced at once, so that the damper lifts, and the physics can wake the
// string (a silent one is not computed), before the hammer lands, at the price of N samples of latency.
//
// Not here: the force of a damper on its string (a dashpot, its coefficient the engagement times the full
// one: assemblies/dampers.hpp sets it, resonators/cb_string.hpp has the physics); velocities and their
// curves (curves.hpp); time (control_layer.hpp).

#include <bit>
#include <cmath>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/control/curves.hpp"
#include "pm/control/midi.hpp"

namespace pm {

// ===========================================================================================================
// Sets of keys or dampers
// ===========================================================================================================

/// A set of up to 128 small numbers, one bit each: MIDI notes or dampers. A plain value; every function is
/// a few instructions (range() a loop of at most 128), real-time safe, and takes any int: a number outside
/// 0-127 is in no set.
struct Bits128 {
  std::uint64_t w[2] = {0, 0};  ///< bit i mod 64 of word i / 64 is number i

  /// Whether i is in the set.
  [[nodiscard]] constexpr bool test(int i) const noexcept {
    if (i < 0 || i >= 128) return false;
    const auto u = static_cast<unsigned>(i);
    return ((w[u >> 6U] >> (u & 63U)) & 1U) != 0U;
  }
  /// Put i in, or with on = false take it out.
  constexpr void set(int i, bool on = true) noexcept {
    if (i < 0 || i >= 128) return;
    const auto u = static_cast<unsigned>(i);
    const std::uint64_t bit = std::uint64_t{1} << (u & 63U);
    if (on) {
      w[u >> 6U] |= bit;
    } else {
      w[u >> 6U] &= ~bit;
    }
  }
  /// Whether anything is in it.
  [[nodiscard]] constexpr bool any() const noexcept { return (w[0] | w[1]) != 0U; }
  /// How many are in it.
  [[nodiscard]] constexpr int count() const noexcept { return std::popcount(w[0]) + std::popcount(w[1]); }
  /// The set first..last, both included, clipped to 0-127 (empty when last < first).
  static constexpr Bits128 range(int first, int last) noexcept {
    Bits128 b;
    for (int i = first < 0 ? 0 : first; i <= last && i < 128; ++i) b.set(i);
    return b;
  }
  /// Every number, 0-127.
  static constexpr Bits128 all() noexcept { return Bits128{{~std::uint64_t{0}, ~std::uint64_t{0}}}; }
  /// Equal when they hold the same numbers.
  friend constexpr bool operator==(const Bits128&, const Bits128&) = default;
};

// ===========================================================================================================
// The pedals, and the parameters a host may turn
// ===========================================================================================================

/// What a pedal does (the overview above compares the three).
enum class PedalRole : std::uint8_t {
  lift,       ///< continuous damper lift (sustain, CC64): its smoothed position through a LiftCurve
  sostenuto,  ///< switch: at its rising edge it catches dampers and holds them until it is released
  shift,      ///< switch read per key at the hammer throw (una corda, CC67)
};

/// Which dampers a sostenuto pedal catches as it goes down.
enum class SostenutoMode : std::uint8_t {
  /// The default: every damper whose total lift (1 - engagement) is at least
  /// ControlParams::sostenuto_catch_lift, as a real sostenuto rod catches any raised damper, whoever raised
  /// it. With the sustain pedal up and no damper still falling, those are the dampers of the keys down.
  mechanical,
  /// Only the dampers of keys that are down, also under a sustain pedal: DESIGN.md's option.
  keys_down,
};

/// One pedal: a controller, what it does, and to which dampers. A plain value inside a ControlSpec. Fields
/// that only another role uses are ignored (on_value must be at most 127 all the same).
struct PedalSpec {
  static constexpr double kMaxSmoothingS = 1.0;  ///< longest smoothing time a pedal takes [s]

  std::uint8_t controller = midi_cc::kSustain;  ///< its MIDI controller, 0-127 but not 88 or 120 and above
  PedalRole role = PedalRole::lift;             ///< what it does
  std::uint8_t on_value = 64;  ///< switches: on while the controller's value is >= on_value (MIDI 1.0: 64)
  LiftCurve curve;             ///< lift: the half-pedal curve (its bite and width are host parameters)
  /// lift: the time constant [s] of the one-pole filter that smooths the position, in [0, kMaxSmoothingS];
  /// 0 jumps. The default is inside the 5-20 ms that DESIGN.md gives its audio-rate parameters: so a
  /// controller's steps do not become jumps of the damping.
  double smoothing_s = 0.010;
  Bits128 dampers = Bits128::all();  ///< lift and sostenuto: the dampers it acts on
};

/// The parameters a host may change while the instrument plays, at control rate. ControlLayer::set_params
/// replaces them on the audio thread, effective at once; ramps and catches already begun keep their values.
struct ControlParams {
  TouchCurve touch;                                          ///< key velocity to hammer speed
  ReleaseRamp release;                                       ///< release velocity to damper fall time
  SostenutoMode sostenuto_mode = SostenutoMode::mechanical;  ///< which dampers a sostenuto pedal catches
  /// mechanical: the least total lift the rod catches, in (0, 1]. Not 0: a damper resting on its string
  /// cannot be caught.
  double sostenuto_catch_lift = 0.5;
  /// The release velocity with which the dampers fall when the sostenuto lets them go (64, the middle).
  std::uint16_t sostenuto_release_velocity14 = velocity14(64);
  /// The release velocity of the keys that All Notes Off (controller 123) releases (MIDI 1.0's default, 64).
  std::uint16_t notes_off_release_velocity14 = velocity14(64);
};

// ===========================================================================================================
// The instrument's controls
// ===========================================================================================================

/// One instrument's keys, dampers and pedals, and how it is timed. Built off the audio thread (by
/// piano_control_spec below, or field by field), checked by invalid_field, copied by
/// ControlLayer::configure. A plain value of fixed size.
struct ControlSpec {
  static constexpr int kMaxKeys = 128;     ///< MIDI notes
  static constexpr int kMaxDampers = 128;  ///< what a Bits128 holds
  static constexpr int kMaxPedals = 8;     ///< the most pedals an instrument has
  /// The shortest pre-roll other than 0: one control period (kControlPeriod, 32 samples), so that a control
  /// tick falls between a note-on and its throw (pre_roll_samples), unless the queue of delayed events
  /// overflows (ControlLayer::kMaxPendingEvents).
  static constexpr int kMinPreRollSamples = kControlPeriod;
  static constexpr int kMaxPreRollSamples = 4096;  ///< the longest pre-roll [samples] (85 ms at 48 kHz)
  static constexpr double kMaxFsHz = 1.0e7;        ///< the highest sample rate a layer is configured for [Hz]

  int lowest_note = 21;                 ///< the keyboard's first note (A0): lower ones are ignored
  int highest_note = 108;               ///< its last (C8): higher ones are ignored
  std::uint16_t channel_mask = 0xFFFF;  ///< the MIDI channels it plays, bit 0 the first: all (omni)
  int num_dampers = 0;                  ///< how many dampers there are, 0 to kMaxDampers
  /// The note whose key lifts damper d, or -1 for a damper only pedals lift. A key lifts at most one
  /// damper; a key that no entry names has none, as a piano's top keys do.
  std::int16_t damper_key[kMaxDampers] = {};
  int num_pedals = 0;            ///< how many of the pedals below are used, 0 to kMaxPedals
  PedalSpec pedals[kMaxPedals];  ///< the pedals; two may share a controller, and then both move with it
  /// The pre-roll [samples]: how late every event takes effect, 0 or kMinPreRollSamples to
  /// kMaxPreRollSamples.
  ///
  /// 0, the default: every event takes effect at its own sample, and the physics lifts the struck key's
  /// damper at that sample too (dampers.hpp's DamperDriver::lift_now).
  ///
  /// N > 0: every event takes effect N samples late, latency that a plugin would have to report. A note-on
  /// marks its key's strike pending at once, so the damper lifts at the first control tick at or after the
  /// note-on, and ControlFrame::strikes_pending names the key, whose strings the physics can wake then.
  ///
  /// Why not between 0 and one control period: only from N = kControlPeriod on does a tick come before the
  /// throw whatever sample the note-on falls on (as long as the queue of delayed events does not overflow).
  /// A shorter pre-roll could throw the hammer at a damped string that no frame woke
  /// (test_control_layer.cpp's "every pre-roll configure accepts lifts the damper and names the strike at a
  /// tick before the throw").
  ///
  /// A pending strike is not a key down: the sostenuto does not catch it. So with N = kControlPeriod the
  /// output is the N = 0 output one tick later, but for those early lifts (the same file's "with a
  /// 32-sample pre-roll the output is the event-time output shifted by one tick").
  int pre_roll_samples = 0;
  ControlParams params;  ///< the parameters it starts with
};

// ===========================================================================================================
// Validation
// ===========================================================================================================

/// The first field of params that a ControlLayer refuses, as a short name for a message, or nullptr when
/// all are valid. Also called on the audio thread, by ControlLayer::set_params: comparisons only.
inline const char* invalid_field(const ControlParams& cp) noexcept {
  if (!cp.touch.valid()) return "params.touch";
  if (!cp.release.valid()) return "params.release";
  if (cp.sostenuto_mode != SostenutoMode::mechanical && cp.sostenuto_mode != SostenutoMode::keys_down)
    return "params.sostenuto_mode";
  if (!(cp.sostenuto_catch_lift > 0.0 && cp.sostenuto_catch_lift <= 1.0))
    return "params.sostenuto_catch_lift";
  if (cp.sostenuto_release_velocity14 > kVelocity14Max) return "params.sostenuto_release_velocity14";
  if (cp.notes_off_release_velocity14 > kVelocity14Max) return "params.notes_off_release_velocity14";
  return nullptr;
}

/// The first field of spec that ControlLayer::configure refuses at sample rate fs [Hz], as a short name for
/// a message, or nullptr when the spec is valid. Off the audio thread; at most a pass over the dampers and
/// one over the pedals. Every comparison is written so that a NaN fails it.
inline const char* invalid_field(const ControlSpec& spec, double fs) noexcept {
  if (!(fs > 0.0 && fs <= ControlSpec::kMaxFsHz)) return "fs";
  if (spec.lowest_note < 0 || spec.highest_note > 127 || spec.lowest_note > spec.highest_note)
    return "note_range";
  if (spec.num_dampers < 0 || spec.num_dampers > ControlSpec::kMaxDampers) return "num_dampers";
  Bits128 keys_with_damper;  // one damper a key: a HammerThrow and a KeyRelease each name one
  for (int d = 0; d < spec.num_dampers; ++d) {
    const int k = spec.damper_key[d];
    if (k == -1) continue;
    if (k < spec.lowest_note || k > spec.highest_note || keys_with_damper.test(k)) return "damper_key";
    keys_with_damper.set(k);
  }
  if (spec.num_pedals < 0 || spec.num_pedals > ControlSpec::kMaxPedals) return "num_pedals";
  int sostenutos = 0;
  int shifts = 0;
  for (int i = 0; i < spec.num_pedals; ++i) {
    const PedalSpec& p = spec.pedals[i];
    if (p.controller > 127 || midi_cc::reserved(p.controller)) return "pedals.controller";
    if (p.on_value > 127) return "pedals.on_value";
    switch (p.role) {
      case PedalRole::lift:
        if (!p.curve.valid()) return "pedals.curve";
        if (!(p.smoothing_s >= 0.0 && p.smoothing_s <= PedalSpec::kMaxSmoothingS))
          return "pedals.smoothing_s";
        break;
      case PedalRole::sostenuto:
        if (++sostenutos > 1) return "pedals.role";  // one sostenuto rod
        break;
      case PedalRole::shift:
        if (++shifts > 1) return "pedals.role";  // one una corda latch
        break;
      default:
        return "pedals.role";
    }
  }
  if (spec.pre_roll_samples != 0 && (spec.pre_roll_samples < ControlSpec::kMinPreRollSamples ||
                                     spec.pre_roll_samples > ControlSpec::kMaxPreRollSamples))
    return "pre_roll_samples";
  return invalid_field(spec.params);
}

// ===========================================================================================================
// The piano, as one such description
// ===========================================================================================================

/// The piano's controls: notes lowest..highest are keys, the keys up to highest_damped each lift one damper
/// (damper d belongs to note lowest + d), controller 64 lifts every damper through the half-pedal curve, 66
/// is the sostenuto and 67 the una corda. Defaults: 88 keys (21-108), dampers up to F6 (89), so the top 19
/// keys have none: their strings ring so briefly that a piano leaves them undamped (DESIGN.md, "No dampers
/// above about F6"). Wiring it to the strings is the part of the piano's builder (ADR-0002, step A5); nothing
/// in the control layer asks whether it runs a piano. Not checked here: ControlLayer::configure does that.
inline ControlSpec piano_control_spec(int lowest_note = 21, int highest_note = 108,
                                      int highest_damped_note = 89) noexcept {
  ControlSpec s;
  s.lowest_note = lowest_note;
  s.highest_note = highest_note;
  s.num_dampers = 0;
  for (int k = lowest_note; k <= highest_damped_note && k <= highest_note; ++k) {
    if (s.num_dampers == ControlSpec::kMaxDampers) break;
    s.damper_key[s.num_dampers++] = static_cast<std::int16_t>(k);
  }
  s.num_pedals = 3;
  s.pedals[0] = PedalSpec{};  // the sustain: CC64, lift, bite 0.5, width 0.25, 10 ms, every damper
  s.pedals[1] = PedalSpec{};
  s.pedals[1].controller = midi_cc::kSostenuto;
  s.pedals[1].role = PedalRole::sostenuto;
  s.pedals[2] = PedalSpec{};
  s.pedals[2].controller = midi_cc::kSoft;
  s.pedals[2].role = PedalRole::shift;
  s.pedals[2].dampers = Bits128{};
  return s;
}

}  // namespace pm
