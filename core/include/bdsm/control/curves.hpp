#pragma once
// -- Control / curves: how a key press, a key release and a pedal become numbers for the physics ------------
// OBJECT:    three maps from what a player does to what the model takes: TouchCurve (how hard a key is
//            struck, to the hammer's speed [m/s]), ReleaseRamp (how fast it is let go, to the time its
//            damper takes to fall [s]) and LiftCurve (how far a pedal is down, to how far it lifts the
//            dampers). Plain values with their constants as data; velocities in 14 bits (velocity14).
// INVARIANT: each map is monotonic and meets its end values exactly: speed v_min at velocity 0 and v_max
//            at 127, fall time slow_s and fast_s there, lift 0 and 1 outside the pedal's span. With
//            gamma 1 and no velocity prefix a TouchCurve is HammerSpec::speed_for_velocity bit for bit.
// ENFORCED:  test: test_control.cpp's "with no CC88 and gamma 1 the touch curve is speed_for_velocity
//            bit for bit" (384,000 pairs of a curve and a velocity), "touch curve table over CC88 and
//            gamma; exact endpoints; monotone", "release velocity sets the damper fall time: 100 ms at 0,
//            54.5 ms at 64, 30 ms at 127" and "half-pedal lift curve: bite and width".
// SEE:       midi.hpp (where the 14-bit velocities come from); control_layer.hpp (when each map is used);
//            string_key.hpp's HammerSpec (the hammer's own map of a 7-bit velocity); DESIGN.md, "Hammer",
//            "Dampers and pedals" and "Dynamics: velocity as a physical input"; ADR-0002 8.3, rows B4,
//            B11 and B12-B13 (the defaults).
//
// A physical instrument never turns velocity into loudness or brightness (DESIGN.md, "Dynamics"). It turns
// it into one physical input, the hammer's speed, and the felt and the strings make the difference in sound.
// The maps here are that step for the hammer and for the two motions of a damper: falling with its key, and
// lifted by a pedal. (The stub instrument, engine/stub_piano.hpp, has no physics: it does scale its sines by
// velocity.)
//
// 1. Touch. With u in [0, 1] the velocity as a fraction of the scale, the hammer's speed is
//
//      v = v_min (v_max / v_min)^(u^gamma)        0.5 and 6 m/s by default, gamma 1
//
// With gamma 1 equal steps of velocity are equal ratios of speed: with the defaults a step of 1 in 127 is
// 12^(1/127), 2.0%, wherever it is taken. The exponent gamma bends the touch without moving its ends:
// above 1 the middle of the scale is softer, below 1 harder.
//
// 2. Release. A key let go fast drops its damper fast. With u the release velocity's fraction:
//
//      t = slow (fast / slow)^u                   100 ms at velocity 0, 54.5 ms at 64, 30 ms at 127
//
// t is how long the damper takes from fully lifted to fully on the string; control_layer.hpp moves it
// along a smoothstep over that time.
//
// 3. Half-pedal. A sustain pedal lifts nothing at first, then all the dampers within a short part of its
// travel, and the player can hold it there, with the dampers brushing the strings. With p the pedal's
// position in [0, 1]:
//
//      lift = smoothstep((p - bite) / width + 1/2)        0 up to bite - width/2, 1 from bite + width/2
//
// Why 14 bits. A MIDI 1.0 velocity has seven bits. A keyboard with a finer sensor sends seven more ahead
// of the note (controller 88, midi.hpp): v14 = 128 velocity + prefix, 0 to 16383.
//
// Why the scale tops out at 127 * 128 and not at 16383. A keyboard that sends no prefix must reach v_max:
// its largest value is 127 * 128 = 16256. So u = v14 / 16256, and the few values above it (127 with a
// prefix) stay at 1. That also keeps DESIGN.md's formula, vel / 127, exact for every 7-bit velocity.
//
// Not here: the pedal's smoothing in time and the damper's motion along its ramp (control_layer.hpp); what
// a damper does to its string (resonators/cb_string.hpp's dashpot, wired by assemblies/dampers.hpp). Every
// constant is a field, so another value is a change of data; the half-pedal's two are placeholders
// (ADR-0002, question 3).

#include <cmath>
#include <cstdint>

#include "bdsm/fp.hpp"

namespace bdsm {

// ===========================================================================================================
// Velocities in 14 bits, and the smoothstep
// ===========================================================================================================

/// Largest 14-bit velocity: velocity byte 127 with a prefix (controller 88) of 127.
inline constexpr int kVelocity14Max = 16383;
/// The 14-bit value of velocity byte 127 with no prefix, 16256: the top of the velocity scale. Values above
/// it (127 with a prefix) saturate there, so a 7-bit velocity keeps DESIGN.md's map exactly, v(127) = v_max
/// included (the overview says why).
inline constexpr int kVelocity14Full = 127 * 128;

/// 14-bit velocity from the velocity byte (upper seven bits) and the prefix (lower seven). Bits of either
/// argument above the seventh are dropped.
constexpr std::uint16_t velocity14(int velocity7, int prefix7 = 0) noexcept {
  return static_cast<std::uint16_t>(((static_cast<unsigned>(velocity7) & 0x7FU) << 7U) |
                                    (static_cast<unsigned>(prefix7) & 0x7FU));
}

/// The velocity as a fraction of the scale, u = min(1, v14 / (127 * 128)), in [0, 1]. For a velocity byte
/// vel with no prefix this is exactly the double vel / 127.0: 128 vel and 16256 are exact in double, and an
/// IEEE division rounds the true quotient, which is the same number either way.
constexpr double velocity_fraction(std::uint16_t v14) noexcept {
  const double u = static_cast<double>(v14) / static_cast<double>(kVelocity14Full);
  return u > 1.0 ? 1.0 : u;
}

/// 3 x^2 - 2 x^3 on [0, 1]; 0 below (and for NaN), 1 above: from 0 to 1 with no slope at either end, so a
/// damper that follows it starts and stops moving without a jump of its speed.
constexpr double smoothstep(double x) noexcept {
  if (!(x > 0.0)) return 0.0;
  if (x >= 1.0) return 1.0;
  return x * x * fmadd(-2.0, x, 3.0);
}

// ===========================================================================================================
// The three curves
// ===========================================================================================================

/// Key velocity to hammer speed: u = velocity_fraction(v14), the touch u' = u^gamma, and
/// v = v_min (v_max / v_min)^u'. A plain value; ControlParams holds the one in use.
///
/// With gamma = 1 and no prefix it is HammerSpec::speed_for_velocity (string_key.hpp) bit for bit at every
/// velocity 0-127: the same operations in the same order, the same exact ends, and the same clamp between
/// the two speeds. So a note through the control layer and one struck by StringKey::strike_velocity set the
/// same hammer off at the same speed, to the last bit.
struct TouchCurve {
  /// Fastest speed a curve takes [m/s]; equals HammerSpec::kMaxSpeedMps (the first test above pins it).
  static constexpr double kMaxSpeedMps = 100.0;

  double v_min_mps = 0.5;  ///< speed at velocity 0 [m/s], in (0, kMaxSpeedMps] (DESIGN.md: 0.5-6 m/s)
  double v_max_mps = 6.0;  ///< speed at velocity 127 and above [m/s], in (0, kMaxSpeedMps]; may be the slower
  double gamma = 1.0;      ///< touch exponent, > 0 (a host parameter); 1 keeps DESIGN.md's map

  /// Whether every field is in its range (false for a NaN). ControlLayer takes only a valid curve.
  [[nodiscard]] bool valid() const noexcept {
    return in_speed_range(v_min_mps) && in_speed_range(v_max_mps) && gamma > 0.0 && std::isfinite(gamma);
  }
  /// The touch u' in [0, 1] of a 14-bit velocity. gamma = 1 skips pow, so u' is u exactly.
  [[nodiscard]] double touch(std::uint16_t v14) const noexcept {
    const double u = velocity_fraction(v14);
    return gamma == 1.0 ? u : std::pow(u, gamma);
  }
  /// Hammer speed [m/s] for a 14-bit velocity: speed_for_touch(touch(v14)).
  [[nodiscard]] double speed_mps(std::uint16_t v14) const noexcept { return speed_for_touch(touch(v14)); }
  /// Hammer speed [m/s] for a touch u' in [0, 1]: exactly v_min at 0, exactly v_max at 1, otherwise clamped
  /// between the two (rounding can put the power past an end, and the curve may fall instead of rise).
  [[nodiscard]] double speed_for_touch(double u) const noexcept {
    if (u == 0.0) return v_min_mps;  // the ends by name: v_min * (v_max / v_min) need not round to v_max
    if (u == 1.0) return v_max_mps;
    const double v = v_min_mps * std::pow(v_max_mps / v_min_mps, u);
    const double lo = std::fmin(v_min_mps, v_max_mps);
    const double hi = std::fmax(v_min_mps, v_max_mps);
    return v < lo ? lo : (v > hi ? hi : v);
  }

 private:
  /// Whether v [m/s] is a speed a curve may end on (false for a NaN).
  static bool in_speed_range(double v) noexcept { return v > 0.0 && v <= kMaxSpeedMps; }
};

/// Release velocity to the damper's fall time: t = slow (fast / slow)^u with u = velocity_fraction(v14).
/// Defaults: 100 ms at release velocity 0, 54.5 ms at 64 (a release with no velocity of its own, midi.hpp)
/// and 30 ms at 127: DESIGN.md's "ramps in over 30-100 ms on key release". A plain value.
struct ReleaseRamp {
  static constexpr double kMaxTimeS = 60.0;  ///< longest fall time a ramp takes [s]

  double slow_s = 0.100;  ///< fall time at release velocity 0 [s], in (0, kMaxTimeS]
  double fast_s = 0.030;  ///< fall time at release velocity 127 and above [s], in (0, kMaxTimeS]

  /// Whether both times are in their range (false for a NaN).
  [[nodiscard]] bool valid() const noexcept {
    return slow_s > 0.0 && slow_s <= kMaxTimeS && fast_s > 0.0 && fast_s <= kMaxTimeS;
  }
  /// Fall time [s] for a 14-bit release velocity, exact at both ends.
  [[nodiscard]] double time_s(std::uint16_t v14) const noexcept {
    const double u = velocity_fraction(v14);
    if (u == 0.0) return slow_s;
    if (u == 1.0) return fast_s;
    return slow_s * std::pow(fast_s / slow_s, u);
  }
};

/// Pedal position to damper lift: lift = smoothstep((p - bite) / width + 1/2) for the position p in [0, 1].
/// No lift up to bite - width/2 (so a bite below width/2 lifts a little with the pedal at rest), full lift
/// from bite + width/2, half of it at bite; a width of 0 is a switch at bite (lift 1 from p >= bite). A plain
/// value; each lift pedal (PedalSpec) has its own.
struct LiftCurve {
  double bite = 0.5;    ///< the position of half lift, in [0, 1] (a placeholder, and a host parameter)
  double width = 0.25;  ///< the span of positions over which the dampers rise, in [0, 2] (likewise)

  /// Whether both fields are in their range (false for a NaN).
  [[nodiscard]] bool valid() const noexcept {
    return bite >= 0.0 && bite <= 1.0 && width >= 0.0 && width <= 2.0;
  }
  /// The lift in [0, 1] at a pedal position in [0, 1]: 0 the dampers rest on the strings, 1 they are clear.
  [[nodiscard]] double lift(double position) const noexcept {
    if (width > 0.0) return smoothstep((position - bite) / width + 0.5);
    return position >= bite ? 1.0 : 0.0;
  }
};

}  // namespace bdsm
