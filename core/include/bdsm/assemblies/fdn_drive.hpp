#pragma once
// The two-axis bridge's drive into the high-band FDN tail (ADR-0002 5.5 and Q6(e); DESIGN.md
// L224): the interface between step A1 (the bridge's high-band elements) and step I6 (the FDN
// tail). TwoAxisBridge::drive_fdn pushes its elements' drives through a HighBandDrive into a
// sink once per sample.
//
// Channels: one per high-band element, channel i for element i of the bridge's list; with
// default_high_band's list (every kappa_hb > 0), element (segment k, axis a) on channel
// c = a K + k (a = 0 vertical, 1 horizontal; the board bank's port order, K segments). Per
// sample, a channel's drive is sqrt(R_c) times the element dashpot's step-mean velocity,
// high-passed at f_N (the in-band part is booked as heat, not driven), in sqrt(W): its square is
// about the power the element absorbs above f_N. The FDN decides how it mixes the channels into
// its lines.
//
// A sink is any type with
//   int drive_channels() const          the channels it takes (2K: 32 for 16 segments)
//   void add_drive(int channel, double) accumulate this sample's drive on a channel
//   void end_drive_sample()             the sample is complete: consume or store it
// all noexcept and real-time safe (the bridge calls them on the thread that steps the BridgeKey, or on the
// participant that runs its trailing output unit, one of them at a time; no virtual call or
// allocation is needed, since the caller is a template on the sink). FdnDriveBuffer is a
// sink that records the drive (tests, telemetry); HighBandTail (high_band_tail.hpp) is the FDN
// tail as a sink, one line per channel. HighBandDrive below is the only high-pass on the path.

#include <cmath>
#include <concepts>
#include <cstddef>
#include <numbers>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

template <class S>
concept FdnDriveSink = requires(S& s, const S& cs, int channel, double value) {
  { cs.drive_channels() } noexcept -> std::convertible_to<int>;
  { s.add_drive(channel, value) } noexcept;
  { s.end_drive_sample() } noexcept;
};

/// A sink that records frames x channels of drive (channel-interleaved, float) from an arena.
class FdnDriveBuffer {
 public:
  static std::size_t required_bytes(int channels, int frames) noexcept {
    if (channels < 1 || frames < 1) return 0;
    return Arena::bytes_for<float>(static_cast<std::size_t>(channels) * static_cast<std::size_t>(frames)) +
           Arena::kAlign;
  }
  /// Carve the buffer. invalid_argument for channels or frames < 1, out_of_memory for a small
  /// arena; either leaves it with no channels.
  Status init(Arena& arena, int channels, int frames) noexcept {
    channels_ = frames_ = 0;
    if (channels < 1 || frames < 1) return Status::invalid_argument;
    data_ = arena.alloc<float>(static_cast<std::size_t>(channels) * static_cast<std::size_t>(frames));
    if (arena.failed()) return Status::out_of_memory;
    channels_ = channels;
    frames_ = frames;
    rewind();
    return Status::ok;
  }

  [[nodiscard]] int drive_channels() const noexcept { return channels_; }
  /// Accumulate on the current frame; ignored past the last frame or for a bad channel.
  void add_drive(int channel, double value) noexcept BDSM_NONBLOCKING {
    if (channel < 0 || channel >= channels_ || frame_ >= frames_) return;
    data_[static_cast<std::size_t>(frame_) * static_cast<std::size_t>(channels_) +
          static_cast<std::size_t>(channel)] += static_cast<float>(value);
  }
  void end_drive_sample() noexcept BDSM_NONBLOCKING {
    if (frame_ < frames_) ++frame_;
  }
  /// Zero every frame and start again at frame 0 (once per block).
  void rewind() noexcept BDSM_NONBLOCKING {
    for (float& x : data_) x = 0.0f;
    frame_ = 0;
  }

  [[nodiscard]] int frames() const noexcept { return frames_; }
  /// Frames completed since the last rewind.
  [[nodiscard]] int frames_written() const noexcept { return frame_; }
  [[nodiscard]] float at(int frame, int channel) const noexcept {
    return data_[static_cast<std::size_t>(frame) * static_cast<std::size_t>(channels_) +
                 static_cast<std::size_t>(channel)];
  }

 private:
  std::span<float> data_;
  int channels_ = 0;
  int frames_ = 0;
  int frame_ = 0;
};

static_assert(FdnDriveSink<FdnDriveBuffer>);

/// A sink that takes the drive and drops it (a bridge driving no FDN).
struct NullDriveSink {
  int channels = 0;
  [[nodiscard]] int drive_channels() const noexcept { return channels; }
  void add_drive(int /*channel*/, double /*value*/) noexcept BDSM_NONBLOCKING {}
  void end_drive_sample() noexcept BDSM_NONBLOCKING {}
};
static_assert(FdnDriveSink<NullDriveSink>);

/// A sink that writes one sample's drives into a caller's array (channel c at out[c]): the
/// frame a standalone FdnTail takes.
template <class T>
struct FrameDriveSink {
  T* out = nullptr;
  int channels = 0;
  [[nodiscard]] int drive_channels() const noexcept { return channels; }
  void add_drive(int channel, double value) noexcept BDSM_NONBLOCKING {
    if (channel >= 0 && channel < channels) out[channel] = static_cast<T>(value);
  }
  void end_drive_sample() noexcept BDSM_NONBLOCKING {}
};

/// A sink that hands every drive to two sinks (the network and a recorder): the high-pass
/// runs once per sample whatever listens to it.
template <FdnDriveSink A, FdnDriveSink B>
struct TeeDriveSink {
  A* first = nullptr;
  B* second = nullptr;
  [[nodiscard]] int drive_channels() const noexcept { return first->drive_channels(); }
  void add_drive(int channel, double value) noexcept BDSM_NONBLOCKING {
    first->add_drive(channel, value);
    second->add_drive(channel, value);
  }
  void end_drive_sample() noexcept BDSM_NONBLOCKING {
    first->end_drive_sample();
    second->end_drive_sample();
  }
};

/// The high-pass between the elements' drives and the FDN (ADR-0002 5.5, Q6(e)): per channel a
/// 4th-order Butterworth high-pass at f_N (two bilinear biquads, prewarped; -3 dB at f_N,
/// -24 dB at f_N/2 and below by 24 dB per octave, within 0.02 dB of unity from 2 f_N), so the
/// FDN rings on only what the elements absorb above f_N; the cluster books every element's
/// whole T u^2 as dissipated, and the in-band part leaves as heat. Outside the cluster and
/// one-way: nothing flows back into the bridge.
///
/// push() takes one sample's raw drives u_i = sqrt(R_i) vbar_i (ModalBank::element_drive_row,
/// the exact values the audit books) and hands the filtered values to a sink, channel i for
/// element i. Call it once per sample, every sample, from the first: its state is the filter's
/// memory. Coefficients are designed in double and rounded once to T; the state runs in T.
template <class T>
class HighBandDrive {
 public:
  static constexpr int kSections = 2;
  static constexpr int kMaxChannels = 256;

  static std::size_t required_bytes(int channels) noexcept {
    if (channels < 1 || channels > kMaxChannels) return 0;
    return Arena::bytes_for<T>(2 * kSections * static_cast<std::size_t>(channels)) + Arena::kAlign;
  }

  /// Carve the filter states for `channels` drives with the cutoff f_N (0 < f_N < fs/2) at fs.
  /// invalid_argument for a bad count, cutoff or rate, out_of_memory for a small arena; either
  /// leaves it with no channels.
  Status init(Arena& arena, int channels, double cutoff_hz, double fs) noexcept {
    channels_ = 0;
    if (channels < 1 || channels > kMaxChannels || !(fs > 0.0) || !std::isfinite(fs) || !(cutoff_hz > 0.0) ||
        !(cutoff_hz < 0.5 * fs))
      return Status::invalid_argument;
    state_ = arena.alloc<T>(2 * kSections * static_cast<std::size_t>(channels));
    if (arena.failed()) return Status::out_of_memory;
    // Butterworth poles of order 4: Q = 1 / (2 cos(pi/8)) and 1 / (2 cos(3 pi/8)).
    const double K = std::tan(std::numbers::pi * cutoff_hz / fs);
    const double q[kSections] = {0.5 / std::cos(std::numbers::pi / 8.0),
                                 0.5 / std::cos(3.0 * std::numbers::pi / 8.0)};
    for (int s = 0; s < kSections; ++s) {
      const double norm = 1.0 / (1.0 + K / q[s] + K * K);
      Biquad& b = sec_[s];
      b.b0 = static_cast<T>(norm);
      b.b1 = static_cast<T>(-2.0 * norm);
      b.b2 = static_cast<T>(norm);
      b.a1 = static_cast<T>(2.0 * (K * K - 1.0) * norm);
      b.a2 = static_cast<T>((1.0 - K / q[s] + K * K) * norm);
    }
    cutoff_hz_ = cutoff_hz;
    T_ = 1.0 / fs;
    channels_ = channels;
    reset();
    return Status::ok;
  }

  [[nodiscard]] int channels() const noexcept { return channels_; }
  [[nodiscard]] double cutoff_hz() const noexcept { return cutoff_hz_; }

  /// |H(e^{jw})| at f_hz from the stored coefficients (in double).
  [[nodiscard]] double magnitude(double f_hz) const noexcept {
    const double w = 2.0 * std::numbers::pi * f_hz * T_;
    const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
    double m = 1.0;
    for (const Biquad& b : sec_) {
      const auto b0 = static_cast<double>(b.b0), b1 = static_cast<double>(b.b1),
                 b2 = static_cast<double>(b.b2);
      const auto a1 = static_cast<double>(b.a1), a2 = static_cast<double>(b.a2);
      const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
      const double dr = 1.0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
      m *= std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
    }
    return m;
  }

  /// Zero every channel's filter memory and the energy count.
  void reset() noexcept BDSM_NONBLOCKING {
    for (T& x : state_) x = T(0);
    last_energy_ = 0.0;
  }

  /// One sample: y_i = HP(u_i) for i < min(channels(), u.size()), add_drive(i, y_i) on the sink,
  /// then end_drive_sample(). Channels beyond u.size() take a zero input.
  template <FdnDriveSink S>
  void push(std::span<const double> u, S& sink) noexcept BDSM_NONBLOCKING {
    double e = 0.0;
    for (int c = 0; c < channels_; ++c) {
      const auto i = static_cast<std::size_t>(c);
      T x = i < u.size() ? static_cast<T>(u[i]) : T(0);
      T* st = &state_[2 * kSections * i];
      for (int s = 0; s < kSections; ++s) {
        const Biquad& b = sec_[s];
        T& s1 = st[2 * s];
        T& s2 = st[2 * s + 1];
        const T y = fmadd(b.b0, x, s1);  // transposed direct form II
        s1 = fmadd(b.b1, x, fmadd(-b.a1, y, s2));
        s2 = fmadd(b.b2, x, -b.a2 * y);
        x = y;
      }
      const auto y = static_cast<double>(x);
      e = fmadd(y, y, e);
      sink.add_drive(c, y);
    }
    last_energy_ = T_ * e;
    sink.end_drive_sample();
  }

  /// T sum_i y_i^2 of the last push (in channel order, fused as ModalBank's audit sums and
  /// FdnTail::drive_energy): the energy handed to the FDN in that sample [J], equal to the
  /// network's FdnAudit::input to the bit.
  [[nodiscard]] double last_energy() const noexcept { return last_energy_; }

 private:
  struct Biquad {
    T b0 = T(0), b1 = T(0), b2 = T(0), a1 = T(0), a2 = T(0);
  };
  Biquad sec_[kSections];
  std::span<T> state_;
  double cutoff_hz_ = 0.0;
  double T_ = 0.0;
  double last_energy_ = 0.0;
  int channels_ = 0;
};

}  // namespace bdsm
