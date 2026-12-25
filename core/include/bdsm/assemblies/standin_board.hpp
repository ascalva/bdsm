#pragma once
// The board stand-in (ADR-0002 step I5, board_standin.hpp) as the two-axis bridge's board: the
// BoardDescription BridgeKey builds on by default. Everything is in the board frame of
// board_frame.hpp, which the stand-in's generator, the bridge and the hammer share.
//
// The description views the stand-in's own storage where it is laid out as the bridge reads it
// (the 2S x N port weights, port-major: [v_0 .. v_S-1 | h_0 .. h_S-1], and the mics' far-field
// weights) and copies the rest into arrays from the same arena at plan time: per mode the
// frequency, decay and modal mass, its volume integral int phi dA (the radiation proxy), and
// per segment kappa_hb. The high band's inputs are the stand-in's own M, n, f_N and eta, so
// default_high_band's R_v = 4M/n and R_h = R_v / kappa_hb equal the stand-in's r_v_kg_s and
// r_h_kg_s to the bit (both use high_band_resistance_kg_s).

#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// How the piano's bridge on the simplified board sizes its elements above the board's modes (ADR-0002 5.3):
/// kStandinHighBandScale times the smooth plate's resistance, and from C3 to B5 kStandinMiddleScale of that.
/// default_piano_spec and default_bridge_key take these, so that a key by itself and the same key in the
/// piano lose alike. HighBandRules' own defaults are the smooth plate's.
[[nodiscard]] inline HighBandRules standin_high_band_rules() noexcept {
  HighBandRules rules;
  rules.resistance_scale = kStandinHighBandScale;
  rules.middle_scale = kStandinMiddleScale;
  return rules;
}

class StandinBoard {
 public:
  StandinBoard() noexcept = default;
  StandinBoard(const StandinBoard&) = delete;
  StandinBoard& operator=(const StandinBoard&) = delete;

  /// Arena bytes init() takes for spec: 0 for a spec init() refuses, one that validate() refuses or whose
  /// board has no mode.
  static std::size_t required_bytes(const BoardStandinSpec& spec) noexcept {
    const std::size_t board = board_standin_bytes(spec);
    if (board == 0) return 0;
    const int n = plate_mode_count(spec.plate, spec.plate.max_freq_hz);
    if (n < 1) return 0;
    return board + 4 * Arena::bytes_for<double>(static_cast<std::size_t>(n)) + 2 * Arena::kAlign;
  }

  /// Generate the stand-in for spec and its description's arrays (plan time, off the audio
  /// thread). invalid_argument for a spec validate() refuses or whose board has no mode, out_of_memory for a
  /// small arena; either leaves the board not ready().
  Status init(Arena& arena, const BoardStandinSpec& spec) noexcept {
    ready_ = false;
    if (const Status s = make_board_standin(spec, arena, s_); s != Status::ok) return s;
    if (s_.mode_capacity != s_.modes) return Status::invalid_argument;  // the views need it
    const auto n = static_cast<std::size_t>(s_.modes);
    freq_ = arena.alloc<double>(n);
    decay_ = arena.alloc<double>(n);
    mass_ = arena.alloc<double>(n);
    volume_ = arena.alloc<double>(n);
    if (arena.failed()) return Status::out_of_memory;
    const double a = s_.length_x_m, b = s_.width_y_m;
    for (std::size_t i = 0; i < n; ++i) {
      const PlateMode& m = s_.mode[i];
      freq_[i] = m.freq_hz;
      decay_[i] = m.decay_per_s;
      mass_[i] = m.mass_kg;
      // int_0^a sin(i pi x / a) dx = (a / (i pi)) (1 - (-1)^i), and the same along y.
      const double vx = (m.i % 2 != 0) ? 2.0 * a / (std::numbers::pi * m.i) : 0.0;
      const double vy = (m.j % 2 != 0) ? 2.0 * b / (std::numbers::pi * m.j) : 0.0;
      volume_[i] = vx * vy;
    }
    for (int k = 0; k < s_.segments; ++k) kappa_[k] = s_.segment[k].kappa_hb;
    ready_ = true;
    return Status::ok;
  }

  /// Forget the board: not ready(), description() empty and standin() without modes or arrays, until init()
  /// generates one again (for an owner initialized again on another board: this one's arrays lie in an arena
  /// that may be gone). A description() taken before holds as long as that arena: what it views in this
  /// object itself, the note map and kappa_hb, stays. Plan time. Test: test_assembly_process.cpp's "a
  /// BridgeKey initialized again on its own stand-in's description stands where it stood".
  void drop() noexcept {
    ready_ = false;
    s_.modes = s_.mode_capacity = 0;
    s_.mode = {};
    s_.weight = s_.rad_accel = s_.rad_vel = {};
  }
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] const BoardStandin& standin() const noexcept { return s_; }
  /// The segment that carries MIDI note `note` (21..108), or -1 (for every note when not ready()).
  [[nodiscard]] int segment_of_note(int note) const noexcept {
    return ready_ ? s_.segment_of_note(note) : -1;
  }

  /// The description: views into this object and its arena, which hold until init() generates another board
  /// or either goes. Empty when not ready().
  [[nodiscard]] BoardDescription description() const noexcept {
    BoardDescription d;
    if (!ready_) return d;
    const auto n = static_cast<std::size_t>(s_.modes);
    const std::size_t kn = static_cast<std::size_t>(s_.segments) * n;
    d.modes = s_.modes;
    d.segments = s_.segments;
    d.freq_hz = freq_;
    d.decay_per_s = decay_;
    d.mass_kg = mass_;
    d.w_vertical = std::span<const double>(s_.weight.data(), kn);
    d.w_horizontal = std::span<const double>(s_.weight.data() + kn, kn);
    d.volume_m2 = volume_;
    d.plate_mass_kg = s_.rigidities.mass_kg;
    d.modal_density_per_hz = s_.modal_density_per_hz;
    d.band_edge_hz = s_.max_freq_hz;
    d.loss_factor = s_.loss_factor;
    d.kappa_hb = std::span<const double>(kappa_, static_cast<std::size_t>(s_.segments));
    d.note_segment = std::span<const int>(s_.note_segment, static_cast<std::size_t>(kBoardKeys));
    d.mics = s_.mics;
    d.mic_accel = std::span<const double>(s_.rad_accel.data(), static_cast<std::size_t>(s_.mics) * n);
    d.mic_vel = std::span<const double>(s_.rad_vel.data(), static_cast<std::size_t>(s_.mics) * n);
    return d;
  }

 private:
  BoardStandin s_;
  std::span<double> freq_, decay_, mass_, volume_;
  double kappa_[BoardStandin::kMaxSegments] = {};
  bool ready_ = false;
};

}  // namespace bdsm
