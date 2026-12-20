#pragma once
// Control curves of the keyboard control layer: the touch curve (MIDI velocity to hammer
// speed), the release ramp (release velocity to damper fall time) and the half-pedal lift
// curve. DESIGN.md "Hammer", "Dampers and pedals" and "Dynamics"; M3 spec map B4, B11, B12.
//
// Every constant is a parameter whose default is the spec map's proposal, so a different
// answer is a data change. Velocities are 14-bit: the MIDI 1.0 velocity byte is the upper
// seven bits and the CC88 High Resolution Velocity Prefix the lower seven (MMA/AMEI CA-031).

#include <cmath>
#include <cstdint>

#include "pm/fp.hpp"

namespace pm {

/// Largest 14-bit velocity: velocity byte 127 with a CC88 prefix of 127.
inline constexpr int kVelocity14Max = 16383;
/// 14-bit value of velocity byte 127 with no prefix: the top of the velocity scale. Values
/// above it (127 with a prefix) saturate there, so a 7-bit velocity keeps DESIGN.md's map
/// exactly, including v(127) = v_max (B4).
inline constexpr int kVelocity14Full = 127 * 128;

/// 14-bit velocity from the velocity byte (upper seven bits) and the CC88 prefix (lower).
constexpr std::uint16_t velocity14(int velocity7, int prefix7 = 0) noexcept {
  return static_cast<std::uint16_t>(((static_cast<unsigned>(velocity7) & 0x7FU) << 7U) |
                                    (static_cast<unsigned>(prefix7) & 0x7FU));
}

/// u = min(1, v14 / (127 * 128)). For a velocity byte vel with no prefix this is exactly
/// vel / 127.0: 128 vel and 16256 are exact, and IEEE division rounds the same rational
/// vel / 127 either way.
constexpr double velocity_fraction(std::uint16_t v14) noexcept {
  const double u = static_cast<double>(v14) / static_cast<double>(kVelocity14Full);
  return u > 1.0 ? 1.0 : u;
}

/// 3x^2 - 2x^3 on [0, 1]; 0 below (and for NaN), 1 above.
constexpr double smoothstep(double x) noexcept {
  if (!(x > 0.0)) return 0.0;
  if (x >= 1.0) return 1.0;
  return x * x * fmadd(-2.0, x, 3.0);
}

/// Touch curve (B4): u = velocity_fraction(v14), u' = u^gamma,
/// v = v_min (v_max / v_min)^u'. With gamma = 1 and no prefix it is
/// HammerSpec::speed_for_velocity bit for bit for every velocity 0-127: the same operations
/// in the same order, exact endpoints, and the same clamp into [min, max] of the two speeds.
struct TouchCurve {
  /// Fastest speed a curve takes [m/s]; equals HammerSpec::kMaxSpeedMps (a test pins it).
  static constexpr double kMaxSpeedMps = 100.0;

  double v_min_mps = 0.5;  ///< speed at velocity 0 (DESIGN.md: 0.5-6 m/s for the piano)
  double v_max_mps = 6.0;  ///< speed at velocity 127 and above
  double gamma = 1.0;      ///< touch exponent (host parameter); 1 keeps DESIGN.md's map

  [[nodiscard]] bool valid() const noexcept {
    return in_speed_range(v_min_mps) && in_speed_range(v_max_mps) && gamma > 0.0 && std::isfinite(gamma);
  }
  /// u' in [0, 1]. gamma = 1 skips pow, so u' is u exactly.
  [[nodiscard]] double touch(std::uint16_t v14) const noexcept {
    const double u = velocity_fraction(v14);
    return gamma == 1.0 ? u : std::pow(u, gamma);
  }
  /// Hammer speed [m/s] for a 14-bit velocity: speed_for_touch(touch(v14)).
  [[nodiscard]] double speed_mps(std::uint16_t v14) const noexcept { return speed_for_touch(touch(v14)); }
  /// Hammer speed [m/s] for a touch u' in [0, 1]: exactly v_min at 0, exactly v_max at 1,
  /// otherwise clamped into [min, max] of the two (rounding can put the power past an end).
  [[nodiscard]] double speed_for_touch(double u) const noexcept {
    if (u == 0.0) return v_min_mps;
    if (u == 1.0) return v_max_mps;
    const double v = v_min_mps * std::pow(v_max_mps / v_min_mps, u);
    const double lo = std::fmin(v_min_mps, v_max_mps);
    const double hi = std::fmax(v_min_mps, v_max_mps);
    return v < lo ? lo : (v > hi ? hi : v);
  }

 private:
  static bool in_speed_range(double v) noexcept { return v > 0.0 && v <= kMaxSpeedMps; }
};

/// Damper fall time from the release velocity (B11): t = slow (fast / slow)^u with
/// u = velocity_fraction(v14). Defaults: 100 ms at release velocity 0, 54.5 ms at 64, 30 ms
/// at 127 (DESIGN.md: "ramped in over 30-100 ms on key release").
struct ReleaseRamp {
  static constexpr double kMaxTimeS = 60.0;  ///< longest fall time a ramp takes

  double slow_s = 0.100;  ///< fall time at release velocity 0
  double fast_s = 0.030;  ///< fall time at release velocity 127

  [[nodiscard]] bool valid() const noexcept {
    return slow_s > 0.0 && slow_s <= kMaxTimeS && fast_s > 0.0 && fast_s <= kMaxTimeS;
  }
  /// Fall time [s], exact at both ends.
  [[nodiscard]] double time_s(std::uint16_t v14) const noexcept {
    const double u = velocity_fraction(v14);
    if (u == 0.0) return slow_s;
    if (u == 1.0) return fast_s;
    return slow_s * std::pow(fast_s / slow_s, u);
  }
};

/// Half-pedal lift curve (B12): lift = smoothstep((p - bite) / width + 1/2) for the pedal
/// position p in [0, 1]. No lift below bite - width/2, full lift above bite + width/2; a
/// width of 0 is a switch at bite (lift 1 from p >= bite).
struct LiftCurve {
  double bite = 0.5;    ///< position of half lift
  double width = 0.25;  ///< span of positions over which the dampers lift

  [[nodiscard]] bool valid() const noexcept {
    return bite >= 0.0 && bite <= 1.0 && width >= 0.0 && width <= 2.0;
  }
  [[nodiscard]] double lift(double position) const noexcept {
    if (width > 0.0) return smoothstep((position - bite) / width + 0.5);
    return position >= bite ? 1.0 : 0.0;
  }
};

}  // namespace pm
