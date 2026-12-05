#pragma once
// Two-axis bridge (ADR-0002 section 4). Each bridge segment k has two velocity degrees of
// freedom, both ports of the board bank: vertical v_k (the bridge cap's velocity normal to the
// board) and horizontal h_k (in the board plane, perpendicular to the segment's mean string
// direction). The board bank numbers its ports [v_0 .. v_{K-1} | h_0 .. h_{K-1}]; the Cluster
// orders a host's loaded rows by bank port, so its segment system is [v | h] (ADR-0002 4.5).
//
// Both axes reach the same board modes (4.2): w_v,kn is mode n's shape averaged along segment
// k's bridge line, and w_h,kn = -(s_r l_k / |Gamma_k|) int h_k . grad phi_n ds its slope across
// the segment times the lever arm l_k of the cap above the mid-surface (rocking). The segment
// admittance Y_H = W diag(y0) W^T (the bank's Y0) is then a Gram matrix, so the bridge is
// passive for any weights, and the cross term Y_vh needs no parameter of its own.
//
// Each string polarization is its own Craig-Bampton string on its own row with weight 1
// (4.3): vertical on v_k, horizontal on h_k. horizontal_admittance_factor is retired here (the
// horizontal level comes from l_k and s_r); M2's StringKey keeps it as a legacy assembly.
//
// A BoardDescription is what step I5's stand-in fills (modes, masses, segment weights for both
// axes); synthetic_board.hpp makes a placeholder until it lands.

#include <cmath>
#include <cstddef>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

/// The hammer's tilt [rad] from the board normal in the segment frame, for a signed horizontal
/// fraction h in [-1, 1] (ADR-0002 4.3, amending ADR-0001 9.4):
///   theta = sign(h) atan2(|h|, 1 - |h|),
/// odd to the bit: hammer_tilt_rad(-h) == -hammer_tilt_rad(h) for every h, the zeros included.
/// For h >= 0 it is M2's atan2(h, 1 - h) exactly (+0.05: 3.01 degrees); M2's map was not odd
/// (-0.05 gave -2.73 degrees). The contact row is {(hammer, 1), (vertical polarization,
/// -cos theta), (horizontal polarization, -sin theta)}: the force splits as (cos, sin) F.
[[nodiscard]] inline double hammer_tilt_rad(double horizontal_fraction) noexcept {
  const double a = std::fabs(horizontal_fraction);
  return std::copysign(std::atan2(a, 1.0 - a), horizontal_fraction);
}

/// A board for the two-axis bridge (ADR-0002 4.1-4.2, 8.3 B16-B17): what the board stand-in
/// (step I5), and at M10 the FEM tables, fill. Non-owning views; the producer keeps the storage
/// alive while a TwoAxisBridge is built from it (the bridge copies what it keeps).
struct BoardDescription {
  int modes = 0;     ///< N
  int segments = 0;  ///< K (DESIGN.md: 16); the board bank gets 2K ports
  /// Per mode n (N entries each): damped frequency [Hz], the pole target of pole matching
  /// (0 < f < 0.45 fs); decay rate sigma [1/s] >= 0 (T60 = 3 ln 10 / sigma); modal mass [kg]
  /// of the shape the weights below sample (M/4 for the unit sin x sin shapes of a simply
  /// supported plate of mass M).
  std::span<const double> freq_hz;
  std::span<const double> decay_per_s;
  std::span<const double> mass_kg;
  /// Segment weights, K x N, row-major ([k N + n]), dimensionless:
  ///   vertical   w_v,kn = (1/|Gamma_k|) int_Gamma_k phi_n ds  (line average, B17)
  ///   horizontal w_h,kn = -(s_r l_k/|Gamma_k|) int_Gamma_k h_k . grad phi_n ds  (rocking, 4.2)
  std::span<const double> w_vertical;
  std::span<const double> w_horizontal;
  /// Optional (empty: none): volume velocity per unit modal velocity, int phi_n dA [m^2], N
  /// entries. TwoAxisBridge::volume_velocity() sums it: a radiation proxy until the virtual
  /// microphones (I5) exist.
  std::span<const double> volume_m2;
};

/// The first field of d that a TwoAxisBridge at sample rate fs refuses ("modes", "segments",
/// "freq_hz", ...), or nullptr when it takes d: at least one mode, 1 to ModalBank::kMaxPorts / 2
/// segments, every span of its size, frequencies in (0, 0.45 fs), decays >= 0 and masses > 0,
/// every value finite.
[[nodiscard]] inline const char* invalid_board_field(const BoardDescription& d, double fs) noexcept {
  if (d.modes < 1) return "modes";
  if (d.segments < 1 || 2 * d.segments > ModalBank<double>::kMaxPorts) return "segments";
  if (!(fs > 0.0) || !std::isfinite(fs)) return "fs";
  const auto n = static_cast<std::size_t>(d.modes);
  const std::size_t kn = n * static_cast<std::size_t>(d.segments);
  if (d.freq_hz.size() != n) return "freq_hz";
  if (d.decay_per_s.size() != n) return "decay_per_s";
  if (d.mass_kg.size() != n) return "mass_kg";
  if (d.w_vertical.size() != kn) return "w_vertical";
  if (d.w_horizontal.size() != kn) return "w_horizontal";
  if (!d.volume_m2.empty() && d.volume_m2.size() != n) return "volume_m2";
  for (std::size_t i = 0; i < n; ++i) {
    if (!(d.freq_hz[i] > 0.0 && d.freq_hz[i] < 0.45 * fs)) return "freq_hz";
    if (!(d.decay_per_s[i] >= 0.0) || !std::isfinite(d.decay_per_s[i])) return "decay_per_s";
    if (!(d.mass_kg[i] > 0.0) || !std::isfinite(d.mass_kg[i])) return "mass_kg";
    if (!d.volume_m2.empty() && !std::isfinite(d.volume_m2[i])) return "volume_m2";
  }
  for (std::size_t i = 0; i < kn; ++i) {
    if (!std::isfinite(d.w_vertical[i])) return "w_vertical";
    if (!std::isfinite(d.w_horizontal[i])) return "w_horizontal";
  }
  return nullptr;
}

/// The board bank of a two-axis bridge, built from a BoardDescription: N modes, 2K ports
/// [v_0 .. v_{K-1} | h_0 .. h_{K-1}], pole-matched modes (design_resonant_mode).
template <class T>
class TwoAxisBridge {
 public:
  TwoAxisBridge() noexcept = default;
  TwoAxisBridge(const TwoAxisBridge&) = delete;
  TwoAxisBridge& operator=(const TwoAxisBridge&) = delete;

  /// Arena bytes init() needs for d (0 for a description invalid_board_field refuses at any
  /// rate: counts and span sizes).
  static std::size_t required_bytes(const BoardDescription& d) noexcept {
    if (d.modes < 1 || d.segments < 1 || 2 * d.segments > ModalBank<T>::kMaxPorts) return 0;
    return ModalBank<T>::required_bytes(d.modes, 2 * d.segments) +
           Arena::bytes_for<double>(static_cast<std::size_t>(d.modes)) + Arena::kAlign;
  }

  /// Build the board bank in the arena (off the audio thread). invalid_argument, touching
  /// nothing, for a description invalid_board_field refuses; out_of_memory for a small arena.
  /// The bridge is ready() only after init has returned ok.
  Status init(Arena& arena, const BoardDescription& d, double fs) noexcept {
    ready_ = false;
    if (invalid_board_field(d, fs) != nullptr) return Status::invalid_argument;
    const int K = d.segments;
    if (Status s = board_.init(arena, d.modes, 2 * K, fs); s != Status::ok) return s;
    volume_ = {};
    if (!d.volume_m2.empty()) {
      volume_ = arena.alloc<double>(static_cast<std::size_t>(d.modes));
      if (arena.failed()) return Status::out_of_memory;
      for (int n = 0; n < d.modes; ++n)
        volume_[static_cast<std::size_t>(n)] = d.volume_m2[static_cast<std::size_t>(n)];
    }
    for (int n = 0; n < d.modes; ++n) {
      const auto i = static_cast<std::size_t>(n);
      ModeCoeffs c;
      if (const Status s = design_resonant_mode(d.freq_hz[i], d.decay_per_s[i], d.mass_kg[i], fs, c);
          s != Status::ok)
        return s;
      board_.set_mode(n, c);
      for (int k = 0; k < K; ++k) {
        const std::size_t kn = static_cast<std::size_t>(k) * static_cast<std::size_t>(d.modes) + i;
        board_.set_weight(k, n, d.w_vertical[kn]);
        board_.set_weight(K + k, n, d.w_horizontal[kn]);
      }
    }
    board_.prepare();
    segments_ = K;
    ready_ = true;
    return Status::ok;
  }

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] int segments() const noexcept { return segments_; }
  /// The description had volume weights (volume_velocity() is the radiation proxy).
  [[nodiscard]] bool volume_velocity_available() const noexcept { return !volume_.empty(); }
  [[nodiscard]] ModalBank<T>& board() noexcept { return board_; }
  [[nodiscard]] const ModalBank<T>& board() const noexcept { return board_; }
  /// Board-bank port of segment k's vertical and horizontal degree of freedom.
  [[nodiscard]] int vertical_port(int k) const noexcept { return k; }
  [[nodiscard]] int horizontal_port(int k) const noexcept { return segments_ + k; }

  /// Attach one string's polarizations to segment k of the board, which is bank board_bank of
  /// cl: the vertical on v_k, the horizontal on h_k, weight 1 each (ADR-0002 4.3). Writes the
  /// cluster's string indices to sv and sh; false (with sv, sh as add_string returned them)
  /// if either attachment fails, or k is out of range.
  bool attach(Cluster<T>& cl, int board_bank, int k, CBString<T>* vertical, CBString<T>* horizontal, int& sv,
              int& sh) const noexcept {
    sv = sh = -1;
    if (k < 0 || k >= segments_) return false;
    sv = cl.add_string(vertical, board_bank, vertical_port(k), 1.0);
    sh = cl.add_string(horizontal, board_bank, horizontal_port(k), 1.0);
    return sv >= 0 && sh >= 0;
  }

  /// The hammer's contact row on one string (ADR-0002 4.3): (hammer_port, 1),
  /// (vertical_string_port, -cos theta), (horizontal_string_port, -sin theta), with theta =
  /// hammer_tilt_rad(horizontal_fraction). The ports are cluster solver ports.
  static void hammer_row(int hammer_port, int vertical_string_port, int horizontal_string_port,
                         double horizontal_fraction, Term out[3]) noexcept {
    const double theta = hammer_tilt_rad(horizontal_fraction);
    out[0] = {hammer_port, 1.0};
    out[1] = {vertical_string_port, -std::cos(theta)};
    out[2] = {horizontal_string_port, -std::sin(theta)};
  }

  /// The board's volume velocity sum_n V_n v_n [m^3/s] from its end-of-step mode velocities
  /// (0 without volume weights): a radiation proxy. O(N), accumulated in double.
  [[nodiscard]] double volume_velocity() const noexcept PM_NONBLOCKING {
    double u = 0.0;
    for (std::size_t n = 0; n < volume_.size(); ++n)
      u = fmadd(volume_[n], board_.velocity(static_cast<int>(n)), u);
    return u;
  }

 private:
  ModalBank<T> board_;
  std::span<double> volume_;
  int segments_ = 0;
  bool ready_ = false;
};

}  // namespace pm
