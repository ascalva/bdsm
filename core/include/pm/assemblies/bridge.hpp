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
// axes, and the high band's M, n, f_N and kappa_hb); synthetic_board.hpp makes a placeholder
// until it lands.
//
// High band (ADR-0002 section 5): the bank stops at f_N, and the unresolved modes above it are a
// series Kelvin-Voigt element per segment and axis (HighBandElement: R in parallel with k_c, plus
// m_c), a one-port mode of the board bank built by the bilinear design, so R, k_c and m_c are
// exact. default_high_band derives ADR-0002's defaults from the description: R_v = 4M/n,
// R_h = R_v / kappa_hb, k_c = 2 pi f_N R, m_c = R / omega_w(16 kHz); every value is a parameter
// per segment (decision 5, Q6). The cluster books the elements' absorbed energy as
// high_band_dissipated; drive_fdn() hands it, high-passed at f_N, to the FDN tail (step I6).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>

#include "pm/assemblies/fdn_drive.hpp"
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
  /// The high band above the bank (ADR-0002 5.1, 5.3), what default_high_band derives the
  /// elements from; optional (0 or empty: not given; default_high_band then refuses):
  ///   plate_mass_kg         M, the board's mass with its ribs [kg]
  ///   modal_density_per_hz  n, its modes per Hz above the bank (the general orthotropic
  ///                         density (ab/pi) sqrt(rho h) int_0^pi/2 D(theta)^-1/2 dtheta)
  ///   band_edge_hz          f_N, the top of the bank's modal band
  ///   kappa_hb              K entries, kappa_hb,k = s_r^2 l_k^2 k_h(f_N)^2 / 2: the rocking's
  ///                         horizontal level relative to the vertical at f_N (k_h the bending
  ///                         wavenumber across segment k), >= 0
  double plate_mass_kg = 0.0;
  double modal_density_per_hz = 0.0;
  double band_edge_hz = 0.0;
  std::span<const double> kappa_hb;
};

/// The axes of a bridge segment (ADR-0002 4.1): the board bank's port of segment k on axis a
/// is a K + k.
enum class BridgeAxis : std::uint8_t { vertical = 0, horizontal = 1 };

/// One high-band element (ADR-0002 5.2-5.3): a Kelvin-Voigt one-port in series with the board
/// bank at segment k's port on one axis, a resistance R in parallel with a spring k_c, plus a
/// mass m_c,
///   Y_E(omega) = 1 / (R + k_c / (i omega) + i omega m_c),
/// standing for the board modes above f_N in mean-value form. It is a one-port mode of the
/// board bank (ModalBank::set_element) built by the bilinear design (design_bilinear_mode), so
/// R, k_c and m_c are realized exactly and its discrete mobility is Y_E at the warped
/// frequency. Each (segment, axis) may hold several, stacked in series (a frequency-dependent
/// R later); the defaults put one on each.
struct HighBandElement {
  int segment = 0;
  BridgeAxis axis = BridgeAxis::vertical;
  double resistance_kg_s = 0.0;  ///< R >= 0
  double stiffness_n_m = 0.0;    ///< k_c >= 0
  double mass_kg = 0.0;          ///< m_c > 0
};

/// The first field of e that a bridge with `segments` segments refuses ("segment", "axis",
/// "resistance_kg_s", "stiffness_n_m", "mass_kg"), or nullptr: a segment in range, a valid
/// axis, R >= 0 and k_c >= 0 finite, m_c > 0 finite.
[[nodiscard]] inline const char* invalid_high_band_element(const HighBandElement& e, int segments) noexcept {
  if (e.segment < 0 || e.segment >= segments) return "segment";
  if (e.axis != BridgeAxis::vertical && e.axis != BridgeAxis::horizontal) return "axis";
  if (!(e.resistance_kg_s >= 0.0) || !std::isfinite(e.resistance_kg_s)) return "resistance_kg_s";
  if (!(e.stiffness_n_m >= 0.0) || !std::isfinite(e.stiffness_n_m)) return "stiffness_n_m";
  if (!(e.mass_kg > 0.0) || !std::isfinite(e.mass_kg)) return "mass_kg";
  return nullptr;
}

/// The warped angular frequency omega_w = (2/T) tan(pi f T) [rad/s] at which the bilinear
/// design's discrete response equals the continuous one at f: for 0 < f < fs/2.
[[nodiscard]] inline double warped_omega(double freq_hz, double fs) noexcept {
  return 2.0 * fs * std::tan(std::numbers::pi * freq_hz / fs);
}

/// ADR-0002 5.3's element for a resistance R on (segment, axis): k_c = 2 pi f_c R (crossover
/// at f_c) and m_c = R / omega_w(f_m) (resistive up to f_m in the discrete domain). With R = 0
/// both vanish, which design_bilinear_mode refuses (m_c = 0): an R of zero is a lossless
/// element given explicitly (k_c and m_c of some R' > 0, then R = 0).
[[nodiscard]] inline HighBandElement kelvin_voigt_element(int segment, BridgeAxis axis,
                                                          double resistance_kg_s, double crossover_hz,
                                                          double mass_sizing_hz, double fs) noexcept {
  HighBandElement e;
  e.segment = segment;
  e.axis = axis;
  e.resistance_kg_s = resistance_kg_s;
  e.stiffness_n_m = 2.0 * std::numbers::pi * crossover_hz * resistance_kg_s;
  e.mass_kg = resistance_kg_s / warped_omega(mass_sizing_hz, fs);
  return e;
}

/// The rules default_high_band follows (ADR-0002 5.1, 5.3, Q6), each a parameter.
struct HighBandRules {
  /// Crossover f_c of k_c = 2 pi f_c R [Hz]; 0: the board's band edge f_N (the default).
  double crossover_hz = 0.0;
  /// m_c = R / omega_w(f_m): the discrete element stays resistive (R Re Y_E >= 0.5) up to
  /// about f_m [Hz]. Capped at 0.45 fs (below 35.6 kHz sample rates).
  double mass_sizing_hz = 16000.0;
  /// Multiplies every default R (and with it k_c and m_c): 1 is R_v = 4M/n.
  double resistance_scale = 1.0;
};

/// The elements of a two-axis bridge on board d at fs by ADR-0002's defaults: per segment k,
/// one vertical element with R_v = 4 M / n, then (after every vertical one) one horizontal
/// element with R_h = R_v / kappa_hb,k (continuity with the rocking at f_N, Q6(d)); k_c and m_c
/// by kelvin_voigt_element. A segment with kappa_hb,k = 0 (no rocking) gets no horizontal
/// element: R_h would be infinite, Y_E = 0. So with every kappa > 0 element a K + k sits on
/// axis a of segment k, the FDN drive channel of part 1's interface (fdn_drive.hpp).
/// Writes at most out.size() elements and returns how many it wrote; 0 when d lacks the
/// high-band fields (plate_mass_kg, modal_density_per_hz, band_edge_hz > 0, kappa_hb of K
/// entries), when the rules are out of range (crossover >= 0 and below fs/2, mass sizing > 0,
/// scale > 0, finite), or when out is too small for all of them.
[[nodiscard]] inline int default_high_band(const BoardDescription& d, double fs,
                                           std::span<HighBandElement> out,
                                           const HighBandRules& rules = {}) noexcept {
  const int K = d.segments;
  if (K < 1 || !(fs > 0.0) || !std::isfinite(fs)) return 0;
  if (!(d.plate_mass_kg > 0.0) || !std::isfinite(d.plate_mass_kg) || !(d.modal_density_per_hz > 0.0) ||
      !std::isfinite(d.modal_density_per_hz) || !(d.band_edge_hz > 0.0) || !(d.band_edge_hz < 0.5 * fs) ||
      d.kappa_hb.size() != static_cast<std::size_t>(K))
    return 0;
  const double fc = rules.crossover_hz > 0.0 ? rules.crossover_hz : d.band_edge_hz;
  if (!(rules.crossover_hz >= 0.0) || !(fc < 0.5 * fs) || !(rules.mass_sizing_hz > 0.0) ||
      !std::isfinite(rules.mass_sizing_hz) || !(rules.resistance_scale > 0.0) ||
      !std::isfinite(rules.resistance_scale))
    return 0;
  const double fm = std::fmin(rules.mass_sizing_hz, 0.45 * fs);
  int count = K;
  for (int k = 0; k < K; ++k) {
    const double kap = d.kappa_hb[static_cast<std::size_t>(k)];
    if (!(kap >= 0.0) || !std::isfinite(kap)) return 0;
    if (kap > 0.0) ++count;
  }
  if (out.size() < static_cast<std::size_t>(count)) return 0;
  const double rv = rules.resistance_scale * 4.0 * d.plate_mass_kg / d.modal_density_per_hz;
  int i = 0;
  for (int k = 0; k < K; ++k)
    out[static_cast<std::size_t>(i++)] = kelvin_voigt_element(k, BridgeAxis::vertical, rv, fc, fm, fs);
  for (int k = 0; k < K; ++k) {
    const double kap = d.kappa_hb[static_cast<std::size_t>(k)];
    if (kap > 0.0)
      out[static_cast<std::size_t>(i++)] =
          kelvin_voigt_element(k, BridgeAxis::horizontal, rv / kap, fc, fm, fs);
  }
  return i;
}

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
  if (!(d.plate_mass_kg >= 0.0) || !std::isfinite(d.plate_mass_kg)) return "plate_mass_kg";
  if (!(d.modal_density_per_hz >= 0.0) || !std::isfinite(d.modal_density_per_hz))
    return "modal_density_per_hz";
  if (!(d.band_edge_hz >= 0.0) || !(d.band_edge_hz < 0.5 * fs)) return "band_edge_hz";
  if (!d.kappa_hb.empty()) {
    if (d.kappa_hb.size() != static_cast<std::size_t>(d.segments)) return "kappa_hb";
    for (const double kap : d.kappa_hb)
      if (!(kap >= 0.0) || !std::isfinite(kap)) return "kappa_hb";
  }
  return nullptr;
}

/// The board bank of a two-axis bridge, built from a BoardDescription: N modes, 2K ports
/// [v_0 .. v_{K-1} | h_0 .. h_{K-1}], pole-matched modes (design_resonant_mode), and the
/// high-band elements (ADR-0002 section 5) as the bank's one-port elements, element i on the
/// port of its (segment, axis), by the bilinear design (design_bilinear_mode). A Cluster that
/// hosts the board books the elements' absorbed energy in ClusterAudit::high_band_dissipated
/// (part of `dissipated`); drive_fdn() hands their drives, high-passed at f_N, to the FDN.
template <class T>
class TwoAxisBridge {
 public:
  TwoAxisBridge() noexcept = default;
  TwoAxisBridge(const TwoAxisBridge&) = delete;
  TwoAxisBridge& operator=(const TwoAxisBridge&) = delete;

  /// Most high-band elements a bridge takes.
  static constexpr int kMaxElements = HighBandDrive<T>::kMaxChannels < ModalBank<T>::kMaxElements
                                          ? HighBandDrive<T>::kMaxChannels
                                          : ModalBank<T>::kMaxElements;

  /// Arena bytes init() needs for d with `elements` high-band elements (0 for a description
  /// invalid_board_field refuses at any rate: counts and span sizes; or an element count out of
  /// range).
  static std::size_t required_bytes(const BoardDescription& d, int elements = 0) noexcept {
    if (d.modes < 1 || d.segments < 1 || 2 * d.segments > ModalBank<T>::kMaxPorts) return 0;
    if (elements < 0 || elements > kMaxElements) return 0;
    std::size_t b = ModalBank<T>::required_bytes(d.modes, 2 * d.segments, elements) +
                    Arena::bytes_for<double>(static_cast<std::size_t>(d.modes)) + Arena::kAlign;
    if (elements > 0)
      b += Arena::bytes_for<HighBandElement>(static_cast<std::size_t>(elements)) +
           HighBandDrive<T>::required_bytes(elements);
    return b;
  }

  /// Build the board bank in the arena (off the audio thread), with the high-band elements
  /// `high_band` (default_high_band for ADR-0002's; empty: none), element i on the bank's port
  /// of its (segment, axis) and on drive channel i. invalid_argument, touching nothing, for a
  /// description invalid_board_field refuses, an element invalid_high_band_element refuses, or
  /// more than kMaxElements; out_of_memory for a small arena. The drive's high-pass sits at the
  /// description's band_edge_hz, or without one at its highest mode frequency. The bridge is
  /// ready() only after init has returned ok.
  Status init(Arena& arena, const BoardDescription& d, double fs,
              std::span<const HighBandElement> high_band = {}) noexcept {
    ready_ = false;
    if (invalid_board_field(d, fs) != nullptr) return Status::invalid_argument;
    if (high_band.size() > static_cast<std::size_t>(kMaxElements)) return Status::invalid_argument;
    for (const HighBandElement& e : high_band)
      if (invalid_high_band_element(e, d.segments) != nullptr) return Status::invalid_argument;
    const int K = d.segments;
    const int E = static_cast<int>(high_band.size());
    segments_ = K;  // the ports below need it
    if (Status s = board_.init(arena, d.modes, 2 * K, fs, E); s != Status::ok) return s;
    volume_ = {};
    elements_ = {};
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
    if (E > 0) {
      elements_ = arena.alloc<HighBandElement>(high_band.size());
      if (arena.failed()) return Status::out_of_memory;
      double f_top = d.band_edge_hz;
      if (!(f_top > 0.0))
        for (const double f : d.freq_hz) f_top = std::fmax(f_top, f);
      if (Status s = drive_.init(arena, E, f_top, fs); s != Status::ok) return s;
      for (int i = 0; i < E; ++i) {
        const HighBandElement& e = high_band[static_cast<std::size_t>(i)];
        elements_[static_cast<std::size_t>(i)] = e;
        ModeCoeffs c;
        if (const Status s = design_bilinear_mode(e.mass_kg, e.resistance_kg_s, e.stiffness_n_m, fs, c);
            s != Status::ok)
          return s;
        if (const Status s = board_.set_element(i, element_port(e), c); s != Status::ok) return s;
      }
    }
    board_.prepare();
    fs_ = fs;
    ready_ = true;
    return Status::ok;
  }

  [[nodiscard]] bool ready() const noexcept { return ready_; }
  [[nodiscard]] int segments() const noexcept { return segments_; }
  /// The description had volume weights (volume_velocity() is the radiation proxy).
  [[nodiscard]] bool volume_velocity_available() const noexcept { return !volume_.empty(); }
  [[nodiscard]] ModalBank<T>& board() noexcept { return board_; }
  [[nodiscard]] const ModalBank<T>& board() const noexcept { return board_; }

  // ---------------------------------------------------------------- high band

  [[nodiscard]] int high_band_elements() const noexcept { return static_cast<int>(elements_.size()); }
  /// Element i as configured (0 <= i < high_band_elements()).
  [[nodiscard]] const HighBandElement& high_band_element(int i) const noexcept {
    return elements_[static_cast<std::size_t>(i)];
  }
  /// The board-bank port of an element: a K + k.
  [[nodiscard]] int element_port(const HighBandElement& e) const noexcept {
    return e.axis == BridgeAxis::vertical ? vertical_port(e.segment) : horizontal_port(e.segment);
  }

  /// Control rate: replace element i's R, k_c and m_c with e's (its segment and axis must stay;
  /// invalid_argument, changing nothing, otherwise or for an element invalid_high_band_element
  /// refuses). Its state is kept, so its stored energy changes by `parametric_work_j` (after
  /// minus before), which the caller books as parametric work (ADR-0002 5.5). The board bank
  /// is left unprepared: call Cluster::refresh_hosts() (which prepares it) before the next step.
  Status set_high_band_element(int i, const HighBandElement& e, double& parametric_work_j) noexcept {
    parametric_work_j = 0.0;
    if (!ready_ || i < 0 || i >= high_band_elements()) return Status::invalid_argument;
    const HighBandElement& old = elements_[static_cast<std::size_t>(i)];
    if (e.segment != old.segment || e.axis != old.axis || invalid_high_band_element(e, segments_) != nullptr)
      return Status::invalid_argument;
    ModeCoeffs c;
    if (const Status s = design_bilinear_mode(e.mass_kg, e.resistance_kg_s, e.stiffness_n_m, fs_, c);
        s != Status::ok)
      return s;
    const double before = board_.element_energy(i);
    if (const Status s = board_.set_element(i, element_port(e), c); s != Status::ok) return s;
    parametric_work_j = board_.element_energy(i) - before;
    elements_[static_cast<std::size_t>(i)] = e;
    return Status::ok;
  }

  /// The FDN drive of the last step (audio thread, once per sample after the cluster's step):
  /// every element's u_i = sqrt(R_i) vbar_i, high-passed at f_N, on channel i of `sink`, then
  /// sink.end_drive_sample(). Nothing without elements. Call it on every sample once started:
  /// the high-pass keeps state.
  template <FdnDriveSink S>
  void drive_fdn(S& sink) noexcept PM_NONBLOCKING {
    if (elements_.empty()) return;
    drive_.push(board_.element_drive_row(), sink);
  }
  [[nodiscard]] const HighBandDrive<T>& drive() const noexcept { return drive_; }
  [[nodiscard]] HighBandDrive<T>& drive() noexcept { return drive_; }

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
  HighBandDrive<T> drive_;
  std::span<double> volume_;
  std::span<HighBandElement> elements_;
  double fs_ = 48000.0;
  int segments_ = 0;
  bool ready_ = false;
};

}  // namespace pm
