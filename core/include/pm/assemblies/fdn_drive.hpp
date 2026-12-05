#pragma once
// The two-axis bridge's drive into the high-band FDN tail (ADR-0002 5.5 and Q6(e); DESIGN.md
// L224): the interface between step A1 (the bridge's high-band elements, part 2) and step I6
// (the FDN tail). Nothing here drives anything yet.
//
// Channels: one per high-band element, element (segment k, axis a) on channel c = a K + k (a = 0
// vertical, 1 horizontal; the board bank's port order, K segments). Per sample, a channel's
// drive is sqrt(R_c) times the element dashpot's step-mean velocity, high-passed at f_N (the
// in-band part is booked as heat, not driven), in sqrt(W): its square is the power the element
// absorbs above f_N. The FDN decides how it mixes the channels into its lines.
//
// A sink is any type with
//   int drive_channels() const          the channels it takes (2K: 32 for 16 segments)
//   void add_drive(int channel, double) accumulate this sample's drive on a channel
//   void end_drive_sample()             the sample is complete: consume or store it
// all noexcept and real-time safe (the bridge calls them on the audio thread, so no virtual
// call or allocation is needed: the caller is a template on the sink). FdnDriveBuffer is a
// sink that records the drive (tests, and the bridge's own use until I6 lands).

#include <concepts>
#include <cstddef>
#include <span>

#include "pm/config.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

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
  void add_drive(int channel, double value) noexcept PM_NONBLOCKING {
    if (channel < 0 || channel >= channels_ || frame_ >= frames_) return;
    data_[static_cast<std::size_t>(frame_) * static_cast<std::size_t>(channels_) +
          static_cast<std::size_t>(channel)] += static_cast<float>(value);
  }
  void end_drive_sample() noexcept PM_NONBLOCKING {
    if (frame_ < frames_) ++frame_;
  }
  /// Zero every frame and start again at frame 0 (once per block).
  void rewind() noexcept PM_NONBLOCKING {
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

}  // namespace pm
