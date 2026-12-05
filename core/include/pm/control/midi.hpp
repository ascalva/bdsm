#pragma once
// MIDI 1.0 decoding for the control layer: the messages DESIGN.md "MIDI and MPE" lists for
// the piano (notes, velocity with the CC88 prefix, release velocity, pedals) and the channel
// mode messages a receiver must honour. M3 spec map B4, B11, B25.
//
// Input is one complete message: status byte first, running status already expanded, as
// JUCE's MidiBuffer and the Standard MIDI File reader deliver it. Rules:
//   - Omni by default: every channel in the channel mask plays the one keyboard.
//   - Notes outside [lowest_note, highest_note] (21-108 for 88 keys) are ignored.
//   - A note-on with velocity 0 is a note-off with release velocity 64 (MIDI 1.0).
//   - CC88, High Resolution Velocity Prefix (MMA/AMEI CA-031): its value is the lower seven
//     bits of a 14-bit velocity whose upper seven are the velocity byte of the next note-on
//     or note-off on the same channel. Other messages may come in between; the note message
//     consumes the prefix, which then returns to its default of 0. A note-on with velocity 0
//     is still a note-off and the prefix has no effect on it (it is consumed all the same).
//     A note outside the key range consumes it too: it is the next note message. Source:
//     CA-031 as quoted on the Bome forum ("CC #88 High Resolution Velocity Prefix",
//     forum.bome.com/t/3169) and summarized on midi.org; the MIDI Association's PDF is
//     members-only.
//   - CC121 (Reset All Controllers) also clears the channel's prefix (its default is 0;
//     RP-015 predates CC88, so this is our reading).
//   - CC123 (All Notes Off) and the mode messages CC124-127, which MIDI 1.0 says also turn
//     all notes off, release every key. The mode change itself is ignored (always omni).
//   - Everything else (system messages, aftertouch, pitch bend, program change, CC122,
//     malformed messages) decodes to nothing.

#include <cstdint>

#include "pm/config.hpp"
#include "pm/control/curves.hpp"

namespace pm {

/// MIDI 1.0 controller numbers the decoder and the piano's pedal map use.
namespace midi_cc {
inline constexpr std::uint8_t kSustain = 64;
inline constexpr std::uint8_t kSostenuto = 66;
inline constexpr std::uint8_t kSoft = 67;
inline constexpr std::uint8_t kHighResVelocity = 88;
inline constexpr std::uint8_t kAllSoundOff = 120;
inline constexpr std::uint8_t kResetAllControllers = 121;
inline constexpr std::uint8_t kLocalControl = 122;
inline constexpr std::uint8_t kAllNotesOff = 123;
/// The decoder handles these itself, so a pedal map cannot claim them.
constexpr bool reserved(int cc) noexcept {
  constexpr int kPrefix = kHighResVelocity;
  constexpr int kFirstChannelMode = kAllSoundOff;
  return cc == kPrefix || cc >= kFirstChannelMode;
}
}  // namespace midi_cc

enum class MidiEventKind : std::uint8_t {
  none,               ///< ignored, malformed, or consumed (a CC88 prefix)
  key_down,           ///< note-on with velocity 1-127
  key_up,             ///< note-off, or note-on with velocity 0
  control,            ///< a control change the decoder does not handle itself
  all_sound_off,      ///< CC120
  reset_controllers,  ///< CC121
  all_notes_off,      ///< CC123 and the mode messages CC124-127
};

/// One decoded message. key events: number is the note and velocity14 the 14-bit (release)
/// velocity; control: number is the controller and value its 7-bit value.
struct MidiEvent {
  MidiEventKind kind = MidiEventKind::none;
  std::uint8_t channel = 0;  ///< 0-15
  std::uint8_t number = 0;
  std::uint8_t value = 0;
  std::uint16_t velocity14 = 0;
};

class MidiDecoder {
 public:
  static constexpr int kChannels = 16;
  /// 14-bit release velocity of a note-on with velocity 0: 64, the MIDI 1.0 default.
  static constexpr std::uint16_t kDefaultReleaseVelocity14 = velocity14(64);

  /// Accept notes lowest_note..highest_note (0-127, lowest <= highest) on the channels whose
  /// bit is set in channel_mask (bit 0 is channel 1). Clears every prefix. Returns false and
  /// changes nothing for an invalid range.
  bool configure(int lowest_note, int highest_note, std::uint16_t channel_mask) noexcept {
    if (lowest_note < 0 || highest_note > 127 || lowest_note > highest_note) return false;
    lowest_ = static_cast<std::uint8_t>(lowest_note);
    highest_ = static_cast<std::uint8_t>(highest_note);
    channels_ = channel_mask;
    reset();
    return true;
  }

  /// Clear every channel's prefix.
  void reset() noexcept PM_NONBLOCKING {
    for (std::uint8_t& p : prefix_) p = 0;
  }

  /// Decode one complete message of size bytes (see the header comment for the rules).
  MidiEvent decode(const std::uint8_t* bytes, int size) noexcept PM_NONBLOCKING {
    MidiEvent ev;
    if (bytes == nullptr || size < 1) return ev;
    const std::uint8_t status = bytes[0];
    if (status < 0x80 || status >= 0xF0) return ev;  // a data byte first, or a system message
    const unsigned type = status & 0xF0U;
    const unsigned ch = status & 0x0FU;
    if (((static_cast<unsigned>(channels_) >> ch) & 1U) == 0U) return ev;
    const int need = (type == 0xC0U || type == 0xD0U) ? 2 : 3;
    if (size < need) return ev;
    for (int i = 1; i < need; ++i)
      if (bytes[i] >= 0x80) return ev;  // a status byte where data belongs
    const std::uint8_t d1 = bytes[1];
    const std::uint8_t d2 = need > 2 ? bytes[2] : 0;
    ev.channel = static_cast<std::uint8_t>(ch);
    switch (type) {
      case 0x90U:
      case 0x80U: {
        const std::uint8_t prefix = prefix_[ch];
        prefix_[ch] = 0;  // the next note message consumes the prefix, whatever happens to it
        if (type == 0x90U && d2 > 0) {
          ev.kind = MidiEventKind::key_down;
          ev.velocity14 = velocity14(d2, prefix);
        } else {
          ev.kind = MidiEventKind::key_up;
          ev.velocity14 = type == 0x80U ? velocity14(d2, prefix) : kDefaultReleaseVelocity14;
        }
        ev.number = d1;
        if (d1 < lowest_ || d1 > highest_) ev.kind = MidiEventKind::none;
        return ev;
      }
      case 0xB0U:
        ev.number = d1;
        ev.value = d2;
        if (d1 == midi_cc::kHighResVelocity) {
          prefix_[ch] = d2;
        } else if (d1 == midi_cc::kAllSoundOff) {
          ev.kind = MidiEventKind::all_sound_off;
        } else if (d1 == midi_cc::kResetAllControllers) {
          prefix_[ch] = 0;
          ev.kind = MidiEventKind::reset_controllers;
        } else if (d1 >= midi_cc::kAllNotesOff) {
          ev.kind = MidiEventKind::all_notes_off;
        } else if (d1 != midi_cc::kLocalControl) {
          ev.kind = MidiEventKind::control;
        }
        return ev;
      default:
        return ev;  // poly and channel pressure, program change, pitch bend
    }
  }

  /// The prefix waiting on channel (0-15) for its next note message (0: none).
  [[nodiscard]] std::uint8_t pending_prefix(int channel) const noexcept {
    return (channel >= 0 && channel < kChannels) ? prefix_[channel] : 0;
  }
  [[nodiscard]] int lowest_note() const noexcept { return lowest_; }
  [[nodiscard]] int highest_note() const noexcept { return highest_; }
  [[nodiscard]] std::uint16_t channel_mask() const noexcept { return channels_; }

 private:
  std::uint8_t prefix_[kChannels] = {};
  std::uint8_t lowest_ = 21;
  std::uint8_t highest_ = 108;
  std::uint16_t channels_ = 0xFFFF;
};

}  // namespace pm
