#pragma once
// Data of the control layer: which notes are keys, which key lifts which damper, which
// controller does what to which dampers, and the Tier-B parameters (curves, ramps, sostenuto
// mode). M3 spec map B3, B5, B11-B15. Nothing here is piano-specific engine code (DESIGN.md
// "Piano assembly", B15): the piano is one ControlSpec, piano_control_spec() below, and a
// kit or an extended keyboard is another.
//
// Damper engagement (B12): engagement_d = (1 - pedal lift_d) (1 - hold_d), where
//   pedal lift_d = the largest LiftCurve output of the lift pedals acting on d, and
//   hold_d = the largest of: its key down (1), a strike pending on its key (1), its key's
//            release ramp, and its sostenuto hold or release ramp.
// 0 is fully lifted, 1 fully engaged.

#include <bit>
#include <cmath>
#include <cstdint>

#include "pm/config.hpp"
#include "pm/control/curves.hpp"
#include "pm/control/midi.hpp"

namespace pm {

/// 128-bit set: dampers or MIDI notes.
struct Bits128 {
  std::uint64_t w[2] = {0, 0};

  [[nodiscard]] constexpr bool test(int i) const noexcept {
    if (i < 0 || i >= 128) return false;
    const auto u = static_cast<unsigned>(i);
    return ((w[u >> 6U] >> (u & 63U)) & 1U) != 0U;
  }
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
  [[nodiscard]] constexpr bool any() const noexcept { return (w[0] | w[1]) != 0U; }
  [[nodiscard]] constexpr int count() const noexcept { return std::popcount(w[0]) + std::popcount(w[1]); }
  /// Bits first..last (inclusive, clipped to 0-127).
  static constexpr Bits128 range(int first, int last) noexcept {
    Bits128 b;
    for (int i = first < 0 ? 0 : first; i <= last && i < 128; ++i) b.set(i);
    return b;
  }
  static constexpr Bits128 all() noexcept { return Bits128{{~std::uint64_t{0}, ~std::uint64_t{0}}}; }
  friend constexpr bool operator==(const Bits128&, const Bits128&) = default;
};

enum class PedalRole : std::uint8_t {
  lift,       ///< continuous damper lift (sustain, CC64): smoothed position through a LiftCurve
  sostenuto,  ///< switch: at its rising edge it catches dampers and holds them until it is released
  shift,      ///< switch latched per key at the hammer throw (una corda, CC67, B3)
};

enum class SostenutoMode : std::uint8_t {
  /// B13 default: at the rising edge, catch every damper whose total lift (1 - engagement)
  /// is at least ControlParams::sostenuto_catch_lift, as a real sostenuto rod catches any
  /// raised damper. With the sustain pedal up it is "the dampers of keys down".
  mechanical,
  /// DESIGN.md's literal text: catch only the dampers of keys that are down.
  keys_down,
};

struct PedalSpec {
  static constexpr double kMaxSmoothingS = 1.0;

  std::uint8_t controller = midi_cc::kSustain;  ///< MIDI CC number (not 88 or 120-127)
  PedalRole role = PedalRole::lift;
  std::uint8_t on_value = 64;  ///< switches: on while the value is >= on_value (MIDI 1.0: 64)
  LiftCurve curve;             ///< lift: half-pedal curve (B12; host parameters bite and width)
  /// lift: one-pole time constant [s] of the position (DESIGN.md Tier A, 5-20 ms); 0 jumps.
  double smoothing_s = 0.010;
  Bits128 dampers = Bits128::all();  ///< lift and sostenuto: the dampers it acts on
};

/// Tier-B parameters: ControlLayer's setters replace them on the audio thread.
struct ControlParams {
  TouchCurve touch;     ///< B4
  ReleaseRamp release;  ///< B11
  SostenutoMode sostenuto_mode = SostenutoMode::mechanical;
  /// mechanical: the least total lift the rod catches, in (0, 1] (B13). Not 0: a damper
  /// resting on its string cannot be caught.
  double sostenuto_catch_lift = 0.5;
  /// Release velocity with which dampers fall when the sostenuto lets them go (B13: 64).
  std::uint16_t sostenuto_release_velocity14 = velocity14(64);
  /// Release velocity of the keys CC123 (All Notes Off) releases (MIDI 1.0 default 64).
  std::uint16_t notes_off_release_velocity14 = velocity14(64);
};

struct ControlSpec {
  static constexpr int kMaxKeys = 128;  ///< MIDI notes
  static constexpr int kMaxDampers = 128;
  static constexpr int kMaxPedals = 8;
  /// The shortest pre-roll other than 0: one control period, so that a tick falls between
  /// every note-on and its throw (B5, pre_roll_samples).
  static constexpr int kMinPreRollSamples = kControlPeriod;
  static constexpr int kMaxPreRollSamples = 4096;
  static constexpr double kMaxFsHz = 1.0e7;

  int lowest_note = 21;  ///< the keyboard: notes outside lowest..highest are ignored
  int highest_note = 108;
  std::uint16_t channel_mask = 0xFFFF;  ///< omni
  int num_dampers = 0;
  /// The note whose key lifts damper d, or -1 for a damper only pedals lift. A key lifts at
  /// most one damper; keys with none are damper-less (B14).
  std::int16_t damper_key[kMaxDampers] = {};
  int num_pedals = 0;
  PedalSpec pedals[kMaxPedals];
  /// B5 hook for ADR-0002. 0: every event takes effect at its own sample (option b, an
  /// event-time update in the physics). N > 0: every event takes effect N samples late
  /// (option a, a note pre-roll the plugin reports as latency), while a note-on marks its
  /// key's strike pending at once, so its damper lifts at the first tick at or after the
  /// note-on and ControlFrame::strikes_pending names the key for the wake. That tick comes
  /// before the throw for a note-on at any sample only if N >= kControlPeriod, so a nonzero
  /// N runs from kMinPreRollSamples to kMaxPreRollSamples: a shorter one could throw the
  /// hammer at a damped string that no frame woke (tested). A pending strike is not a key
  /// down: the sostenuto does not catch it, so with N = kControlPeriod the output is the
  /// N = 0 output one tick later, except for those early lifts (tested).
  int pre_roll_samples = 0;
  ControlParams params;  ///< initial Tier-B values
};

/// The first field of params that ControlLayer rejects, as a short name, or nullptr.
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

/// The first field of spec that ControlLayer::configure rejects at sample rate fs, as a short
/// name, or nullptr when it is valid. Off the audio thread.
inline const char* invalid_field(const ControlSpec& spec, double fs) noexcept {
  if (!(fs > 0.0 && fs <= ControlSpec::kMaxFsHz)) return "fs";
  if (spec.lowest_note < 0 || spec.highest_note > 127 || spec.lowest_note > spec.highest_note)
    return "note_range";
  if (spec.num_dampers < 0 || spec.num_dampers > ControlSpec::kMaxDampers) return "num_dampers";
  Bits128 keys_with_damper;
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

/// The piano's control data (B3, B12-B15), as a preset: notes lowest..highest are keys, the
/// keys up to highest_damped each lift one damper (damper d belongs to note lowest + d), CC64
/// lifts every damper through the half-pedal curve, CC66 is the sostenuto and CC67 the una
/// corda latch. Defaults: 88 keys (21-108), dampers up to F6 (89), so the top 19 keys have
/// none (DESIGN.md "No dampers above about F6"). The piano builder wires it; nothing in the
/// control layer branches on it.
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
  s.pedals[0] = PedalSpec{};  // CC64 lift, bite 0.5, width 0.25, 10 ms, every damper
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
