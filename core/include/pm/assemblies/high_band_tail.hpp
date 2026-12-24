#pragma once
// The bridge's high band as one network (ADR-0002 5.5, 5.7, 8.3 B21 and B22): the FDN tail
// (resonators/fdn_tail.hpp) as the sink of the two-axis bridge's drive (fdn_drive.hpp).
//
// One network. The FDN stands for the board's modes above f_N, which both axes drive (the
// rocking reaches the same modes as the vertical), so it has the board's modal density: one
// network with total delay n fs (or a few more samples, where those are too few for 32 lines:
// kMinNetworkSamples, bridge_key.hpp), decaying at the board's loss factor (T60(f) = 3 ln 10 /
// (pi eta f)). The bridge's 2K elements (32 for 16 segments) drive it one line each, channel c
// on line c, an isometric injection: the network takes L = 32 lines (16 when the drive has at
// most 16 channels). The drive is the elements' u = sqrt(R) vbar high-passed at f_N by the
// bridge's HighBandDrive, the only high-pass on the path.
//
// One-way. Nothing flows back into the bridge (the elements' resistance already is the
// diffuse field's reaction). The bridge's cluster books each element's whole T u^2 as
// dissipated; the network's input, T ||u_hp||^2 plus the coupling 2 T y . u_hp, is outside
// work in a combined audit: E_cluster + E_fdn changes by the cluster's external work, minus
// its dissipation, plus the network's input and coupling, minus the network's dissipation.
//
// Output. Mic j of the board description hears the board's own radiation (its far-field
// weights on the modal accelerations and velocities, TwoAxisBridge::radiate) plus g_j times
// the network's tap j. The calibration rule (high_band_mic_gain): in a steady diffuse state
// with stored energy E, a unit-norm tap's mean square is E / n_net (n_net = total delay / fs
// stands for the modal density; every stored sample holds E / (n_net fs) on average), while
// the board's modes radiate <p_j^2> = eps_jn E_n, eps_jn = ((omega_n ra_jn)^2 + rv_jn^2) / m_n
// per joule in mode n. So g_j = sqrt(n_net <eps_j>), <eps_j> the mean over the bank's modes in
// the top band [f_N 2^-b, f_N] (b = 1/3 octave by default): at f_N a joule in the network
// sounds like a joule in the board's top modes. Both stores fill alike (the element's
// resistance is the mean-value 1/R the modes give, and both decay at eta), so the output
// spectrum continues across f_N; the residual step comes from the element and the high-pass
// near f_N (both below 1/R there) and from the band's mode-to-mode spread.
//
// That holds for elements of the plate's own R. The piano's have kStandinHighBandScale = 3 times
// as much (board_standin.hpp), so for the same force they pass on a third of the power, 4.8 dB
// less. The rest stays in the strings, whose partials up there ring the longer for it: a loud note
// is 1.4 to 1.7 dB softer above f_N in its first 50 ms than with the plate's own R, and 2 to 4.5 dB
// louder half a second later. The rule itself does not change: a joule in the network still sounds
// like a joule in the board's top modes.

#include <cmath>
#include <cstddef>

#include "pm/assemblies/bridge.hpp"
#include "pm/assemblies/fdn_drive.hpp"
#include "pm/config.hpp"
#include "pm/resonators/fdn_tail.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

/// The FDN level rule's parameters (ADR-0002 B22).
struct HighBandCalibration {
  /// The largest level_scale: the bound StringKeySpec puts on |output_gain|.
  static constexpr double kMaxLevelScale = 1.0e6;
  /// The modes in [f_N 2^-band_octaves, f_N] set the board's radiation per joule: finite and
  /// > 0, and the band must hold at least one of the board's modes. An empty band leaves the
  /// rule without a reference (high_band_mic_gain is 0 there), so BridgeKey refuses it.
  double band_octaves = 1.0 / 3.0;
  /// Multiplies the rule's gain (1: the rule), in [0, kMaxLevelScale]. At 0 the network is
  /// silent at the mics; it still runs and stays in the audit.
  double level_scale = 1.0;
};

/// Whether a mode at f_hz lies in the level rule's band [lo_hz, hi_hz].
[[nodiscard]] inline bool in_calibration_band(double f_hz, double lo_hz, double hi_hz) noexcept {
  return !(f_hz < lo_hz || f_hz > hi_hz);
}

/// The field of c the level rule cannot use on board d, or nullptr: "level_scale" unless it is
/// in [0, HighBandCalibration::kMaxLevelScale] (NaN is not); "band_octaves" unless it is finite
/// and > 0 and the band [f_N 2^-band_octaves, f_N] holds at least one of d's modes (none
/// without a band edge).
[[nodiscard]] inline const char* invalid_high_band_calibration(const HighBandCalibration& c,
                                                               const BoardDescription& d) noexcept {
  if (!(c.level_scale >= 0.0 && c.level_scale <= HighBandCalibration::kMaxLevelScale)) return "level_scale";
  if (!(c.band_octaves > 0.0) || !std::isfinite(c.band_octaves) || !(d.band_edge_hz > 0.0))
    return "band_octaves";
  const double lo = d.band_edge_hz * std::exp2(-c.band_octaves);
  const std::size_t n = d.modes > 0 ? static_cast<std::size_t>(d.modes) : 0;
  for (std::size_t i = 0; i < n && i < d.freq_hz.size(); ++i)
    if (in_calibration_band(d.freq_hz[i], lo, d.band_edge_hz)) return nullptr;
  return "band_octaves";
}

/// The FDN's gain at mic `mic` of board d (calibration rule above), for a network whose
/// realized modal density is network_density_per_hz [1/Hz]: sqrt(n_net <eps_j>) scaled by
/// c.level_scale, in Pa per sqrt(W) of tap output. 0 when d has no such mic, no band edge or
/// no mode in the band, or the arguments are out of range.
[[nodiscard]] inline double high_band_mic_gain(const BoardDescription& d, int mic,
                                               double network_density_per_hz,
                                               const HighBandCalibration& c = {}) noexcept {
  if (mic < 0 || mic >= d.mics || !(d.band_edge_hz > 0.0) || !(network_density_per_hz > 0.0) ||
      !(c.band_octaves > 0.0) || !(c.level_scale >= 0.0) || !std::isfinite(c.level_scale))
    return 0.0;
  const auto n = static_cast<std::size_t>(d.modes);
  if (d.freq_hz.size() != n || d.mass_kg.size() != n ||
      d.mic_accel.size() < (static_cast<std::size_t>(mic) + 1) * n ||
      d.mic_vel.size() < (static_cast<std::size_t>(mic) + 1) * n)
    return 0.0;
  const double lo = d.band_edge_hz * std::exp2(-c.band_octaves);
  double sum = 0.0;
  int count = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const double f = d.freq_hz[i];
    if (!in_calibration_band(f, lo, d.band_edge_hz)) continue;
    const double w = 2.0 * 3.14159265358979323846 * f;
    const double ra = d.mic_accel[static_cast<std::size_t>(mic) * n + i];
    const double rv = d.mic_vel[static_cast<std::size_t>(mic) * n + i];
    sum += ((w * ra) * (w * ra) + rv * rv) / d.mass_kg[i];
    ++count;
  }
  if (count == 0) return 0.0;
  return c.level_scale * std::sqrt(network_density_per_hz * sum / count);
}

/// The FDN tail as the bridge's drive sink: collects one frame of high-passed drives (channel c
/// on line c), then step() runs the network on it.
template <class T>
class HighBandTail {
 public:
  static constexpr int kMics = fdn::kMics;

  HighBandTail() noexcept = default;
  HighBandTail(const HighBandTail&) = delete;
  HighBandTail& operator=(const HighBandTail&) = delete;

  /// The line count for `channels` drive channels (one line each): 16 up to 16, else 32;
  /// 0 for more than fdn::kMaxLines or fewer than 1.
  [[nodiscard]] static int lines_for(int channels) noexcept {
    if (channels < 1 || channels > fdn::kMaxLines) return 0;
    return channels <= fdn::kLines ? fdn::kLines : fdn::kMaxLines;
  }

  /// Arena bytes init() needs for a board of modal density n at fs (0 for a bad one).
  static std::size_t required_bytes(double modal_density_per_hz, double fs) noexcept {
    const int cap = FdnTail<T>::capacity_for(modal_density_per_hz, fs);
    return cap > 0 ? FdnTail<T>::required_bytes(cap) + Arena::kAlign : 0;
  }

  /// Build the network (plan time: it fits the loss filters) for `channels` drive channels on
  /// a board with p.board's n, eta and f_N, with p.lines lines (at least lines_for(channels)).
  /// invalid_argument for a bad count or parameters FdnTail::configure refuses, out_of_memory
  /// for a small arena.
  Status init(Arena& arena, int channels, double fs, const FdnTailParams& p) noexcept {
    channels_ = 0;
    const int cap = capacity(channels, fs, p);
    if (cap <= 0) return Status::invalid_argument;
    if (const Status s = fdn_.init(arena, cap, fs); s != Status::ok) return s;
    if (const Status s = fdn_.configure(p); s != Status::ok) return s;
    channels_ = channels;
    clear();
    return Status::ok;
  }

  /// Forget the network: not ready(), no drive channel, silence, energy() 0, until init() builds one again.
  /// For an owner initialized again without a network: the last one's delay store lies in an arena that may
  /// be gone, and no call here touches it (FdnTail::drop). Plan time. Test: test_assembly_process.cpp's "a
  /// BridgeKey initialized again runs by its new spec alone".
  void drop() noexcept {
    fdn_.drop();
    channels_ = 0;
    for (T& x : frame_) x = T(0);
    out_[0] = out_[1] = T(0);
    audit_ = {};
  }

  /// init()'s refusals without an arena or the loss fit (FdnTail::validate): invalid_argument
  /// where init(arena, channels, fs, p) refuses whatever the arena, else ok (and init builds
  /// the network in an arena of required_bytes(p.board.modal_density_per_hz, fs)).
  [[nodiscard]] static Status validate(int channels, double fs, const FdnTailParams& p) noexcept {
    return capacity(channels, fs, p) > 0 ? FdnTail<T>::validate(p, fs) : Status::invalid_argument;
  }

  // ---------------------------------------------------------------- FdnDriveSink
  [[nodiscard]] int drive_channels() const noexcept { return channels_; }
  void add_drive(int channel, double value) noexcept PM_NONBLOCKING {
    if (channel < 0 || channel >= channels_) return;
    frame_[channel] += static_cast<T>(value);
  }
  void end_drive_sample() noexcept PM_NONBLOCKING {}

  /// Run the network on the frame collected since the last step (once per sample, after the
  /// bridge's drive_fdn; a sample with no drive runs on zeros), then clear the frame. With
  /// Audit, last_audit() holds this step's terms.
  template <bool Audit = false>
  void step() noexcept PM_NONBLOCKING {
    if (channels_ == 0) return;
    if constexpr (Audit) {
      FdnAudit a;
      fdn_.process_audited(frame_, &out_[0], &out_[1], 1, a);
      audit_ = a;
    } else {
      fdn_.process(frame_, &out_[0], &out_[1], 1);
    }
    for (T& x : frame_) x = T(0);
  }

  /// Tap j's output of the last step (in sqrt(W), unit-norm taps).
  [[nodiscard]] double out(int mic) const noexcept { return static_cast<double>(out_[mic]); }
  /// The last audited step's terms (input T ||u||^2, coupling, dissipation, gross).
  [[nodiscard]] const FdnAudit& last_audit() const noexcept { return audit_; }
  /// Stored energy [J] (O(total delay)).
  [[nodiscard]] double energy() const noexcept PM_NONBLOCKING { return fdn_.energy(); }
  [[nodiscard]] bool ready() const noexcept { return channels_ > 0; }
  [[nodiscard]] FdnTail<T>& network() noexcept { return fdn_; }
  [[nodiscard]] const FdnTail<T>& network() const noexcept { return fdn_; }

  /// Zero the network, the frame and the outputs.
  void clear() noexcept PM_NONBLOCKING {
    fdn_.clear();
    for (T& x : frame_) x = T(0);
    out_[0] = out_[1] = T(0);
    audit_ = {};
  }

 private:
  /// The delay capacity init() carves for `channels` channels at fs with p, or 0 for a bad
  /// count (p.lines short of lines_for(channels)) or density.
  static int capacity(int channels, double fs, const FdnTailParams& p) noexcept {
    const int need = lines_for(channels);
    if (need == 0 || !fdn::valid_line_count(p.lines) || p.lines < need) return 0;
    return FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs);
  }

  FdnTail<T> fdn_;
  alignas(kCacheLine) T frame_[fdn::kMaxLines] = {};
  T out_[kMics] = {};
  FdnAudit audit_{};
  int channels_ = 0;
};

static_assert(FdnDriveSink<HighBandTail<float>>);

}  // namespace pm
