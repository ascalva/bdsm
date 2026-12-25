#pragma once
// -- Control / MidiDecoder: one MIDI 1.0 message in, one event for the keyboard out -------------------------
// OBJECT:    the decoder of the control layer's input: the messages a piano plays from (notes, their
//            velocities, the pedals' controllers) and those any receiver should honour (all sound off,
//            reset all controllers, all notes off). Its only state is one waiting velocity prefix per
//            channel, and the keyboard it plays: a range of notes and a set of channels.
// INVARIANT: any bytes decode, to one event or to none: a message that is malformed, or on a channel it does
//            not listen to, changes nothing and gives MidiEventKind::none; no byte past the message's own
//            length is read; decode() and reset() never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_control.cpp's "the decoder maps MIDI 1.0 messages to key, control and mode
//            events" (a row for every message below, the short and malformed ones among them), "CC88 is
//            the low seven bits of the next note message on its channel (CA-031)" and "the key range and
//            channel mask are data"; test_realtime.cpp's "T5 no allocation in the control layer: events,
//            ticks, pre-roll, setters"; static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests
//            where the compiler has it.
// SEE:       control_layer.hpp (what an event does, and when); curves.hpp (the 14-bit velocity and what
//            it becomes); control_spec.hpp (which controller is which pedal); DESIGN.md, "MIDI and MPE";
//            ADR-0002 8.3, rows B4, B11 and B25 (the decisions).
//
// The messages on a MIDI 1.0 channel are two or three bytes long. The first, the status byte, has its top
// bit set: its upper four bits say what the message is, its lower four which of the 16 channels it is for.
// The data bytes after it have the top bit clear, so each holds seven bits, 0-127. (A system message, status
// 0xF0 to 0xFF, is for no channel, and a system exclusive one can be of any length: all ignored.)
//
//   status   data                  what the decoder makes of it
//   0x9n     note, velocity        key_down; with velocity 0 it is a note-off (below)
//   0x8n     note, velocity        key_up, the velocity being how fast the key came up
//   0xBn     controller, value     control, or one of the messages the decoder takes itself (below)
//   others                         none: pressure, program change, pitch bend, system messages
//
// A controller (CC, "control change") is a numbered pedal, wheel or knob, its value 0-127.
//
// decode() takes one complete message with its status byte in front, as the plugin's framework (JUCE's
// MidiBuffer) and a reader of Standard MIDI Files deliver it. (On a cable a sender may leave out a status
// byte that repeats, the "running status"; whoever reads a cable puts it back first.)
//
// The rules, where MIDI leaves a choice or a trap:
//   - Omni: every channel of the channel mask plays the one keyboard.
//   - Notes outside [lowest_note, highest_note] (21-108 for 88 keys) are ignored.
//   - A note-on with velocity 0 is a note-off with release velocity 64 (MIDI 1.0), since a sender may use
//     it to stay in running status.
//   - Controller 88, the High Resolution Velocity Prefix (MMA/AMEI CA-031), adds seven bits to a velocity:
//     its value is the lower half of a 14-bit velocity whose upper half is the velocity byte of the next
//     note message on the same channel. Other messages may come in between. The note message uses the
//     prefix up, and it is 0 again, the value that adds nothing. A note-on with velocity 0 stays a
//     note-off: the prefix has no effect on it, but is used up all the same. A note outside the key range
//     uses it up too: it is the next note message. Source: CA-031 as quoted on the Bome forum ("CC #88
//     High Resolution Velocity Prefix", forum.bome.com/t/3169) and summarized on midi.org; the MIDI
//     Association's PDF is for members only.
//   - Controller 121 (Reset All Controllers) clears the channel's prefix too. The recommended practice
//     that lists what it resets (RP-015) is older than controller 88, so this is our reading.
//   - Controller 123 (All Notes Off) releases every key, and so do the mode messages 124-127, which MIDI
//     1.0 says turn all notes off as well. The change of mode they ask for is ignored: always omni.
//   - Controller 122 (Local Control) belongs to an instrument with a keyboard of its own: ignored.
//
// Not here: what an event does to a key or a damper, and when (control_layer.hpp); which controller is
// which pedal (control_spec.hpp's PedalSpec); MIDI 2.0 and per-note expression (MPE).

#include <cstdint>

#include "bdsm/config.hpp"
#include "bdsm/control/curves.hpp"

namespace bdsm {

// ===========================================================================================================
// The controller numbers, and what a message decodes to
// ===========================================================================================================

/// MIDI 1.0 controller numbers the decoder and the piano's pedal map use.
namespace midi_cc {
inline constexpr std::uint8_t kSustain = 64;               ///< the right pedal: the dampers' lift
inline constexpr std::uint8_t kSostenuto = 66;             ///< the middle pedal
inline constexpr std::uint8_t kSoft = 67;                  ///< the left pedal: una corda
inline constexpr std::uint8_t kHighResVelocity = 88;       ///< the prefix: a velocity's lower seven bits
inline constexpr std::uint8_t kAllSoundOff = 120;          ///< silence at once, whatever still rings
inline constexpr std::uint8_t kResetAllControllers = 121;  ///< here: every pedal to 0, the prefix cleared
inline constexpr std::uint8_t kLocalControl = 122;         ///< a keyboard's own link to its sound: ignored
inline constexpr std::uint8_t kAllNotesOff = 123;          ///< the first of those that release every key
/// Whether the decoder takes controller cc itself (the prefix, and 120 and above, the channel mode
/// messages), so that a pedal map cannot claim it: control_spec.hpp's invalid_field refuses such a pedal.
constexpr bool reserved(int cc) noexcept {
  constexpr int kPrefix = kHighResVelocity;
  constexpr int kFirstChannelMode = kAllSoundOff;
  return cc == kPrefix || cc >= kFirstChannelMode;
}
}  // namespace midi_cc

/// What a message is to the keyboard.
enum class MidiEventKind : std::uint8_t {
  none,               ///< ignored, malformed, or consumed (a CC88 prefix)
  key_down,           ///< note-on with velocity 1-127
  key_up,             ///< note-off, or note-on with velocity 0
  control,            ///< a control change the decoder does not handle itself
  all_sound_off,      ///< CC120
  reset_controllers,  ///< CC121
  all_notes_off,      ///< CC123 and the mode messages CC124-127
};

/// One decoded message, a plain value: which fields count depends on kind (a none's mean nothing).
struct MidiEvent {
  MidiEventKind kind = MidiEventKind::none;  ///< what it is
  std::uint8_t channel = 0;                  ///< its channel, 0-15
  std::uint8_t number = 0;                   ///< keys: the note; controllers: which one
  std::uint8_t value = 0;                    ///< controllers: the value, 0-127
  std::uint16_t velocity14 = 0;              ///< keys: the (release) velocity in 14 bits (curves.hpp)
};

// ===========================================================================================================
// The decoder
// ===========================================================================================================

/// Decodes messages for one keyboard (the overview above has the rules). A fresh one plays 88 keys on every
/// channel. One thread uses it at a time: the audio thread, inside ControlLayer::process(); configure() is
/// for before that. It holds no memory outside itself.
class MidiDecoder {
 public:
  static constexpr int kChannels = 16;  ///< a MIDI 1.0 port's channels
  /// The 14-bit release velocity of a note-on with velocity 0: 64, the MIDI 1.0 default.
  static constexpr std::uint16_t kDefaultReleaseVelocity14 = velocity14(64);

  // -- Configuration, off the audio thread ------------------------------------------------------------------

  /// Accept notes lowest_note..highest_note (0-127, lowest <= highest) on the channels whose bit is set in
  /// channel_mask (bit 0 is the channel a musician calls 1). Clears every prefix. Returns false and changes
  /// nothing for an invalid range.
  bool configure(int lowest_note, int highest_note, std::uint16_t channel_mask) noexcept {
    if (lowest_note < 0 || highest_note > 127 || lowest_note > highest_note) return false;
    lowest_ = static_cast<std::uint8_t>(lowest_note);
    highest_ = static_cast<std::uint8_t>(highest_note);
    channels_ = channel_mask;
    reset();
    return true;
  }

  // -- Per message, on the audio thread ---------------------------------------------------------------------
  /// Clear every channel's prefix: nothing waits for a next note message.
  void reset() noexcept BDSM_NONBLOCKING {
    for (std::uint8_t& p : prefix_) p = 0;
  }

  /// Decode one complete message of `size` bytes, status byte first (the overview has the rules). Real-time
  /// safe; a few branches. Null bytes, no bytes, too few for the status, a data byte in front, or a status
  /// byte among the data: none. Bytes after the message's own are not looked at.
  MidiEvent decode(const std::uint8_t* bytes, int size) noexcept BDSM_NONBLOCKING {
    MidiEvent ev;
    if (bytes == nullptr || size < 1) return ev;
    const std::uint8_t status = bytes[0];
    if (status < 0x80 || status >= 0xF0) return ev;  // a data byte first, or a system message
    const unsigned type = status & 0xF0U;
    const unsigned ch = status & 0x0FU;
    if (((static_cast<unsigned>(channels_) >> ch) & 1U) == 0U) return ev;
    // Program change (0xC) and channel pressure (0xD) carry one data byte, every other type two.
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
          // A note-on with velocity 0 lands here too, and has no release velocity of its own to give.
          ev.kind = MidiEventKind::key_up;
          ev.velocity14 = type == 0x80U ? velocity14(d2, prefix) : kDefaultReleaseVelocity14;
        }
        ev.number = d1;
        // Off the keyboard: dropped here and not sooner, so that the note has used up its prefix.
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
        } else if (d1 >= midi_cc::kAllNotesOff) {  // 123, and the mode messages 124-127
          ev.kind = MidiEventKind::all_notes_off;
        } else if (d1 != midi_cc::kLocalControl) {
          ev.kind = MidiEventKind::control;
        }
        return ev;
      default:
        return ev;  // poly and channel pressure, program change, pitch bend
    }
  }

  // -- State ------------------------------------------------------------------------------------------------
  /// The prefix waiting on `channel` (0-15) for its next note message (0: none; 0 for any other channel).
  [[nodiscard]] std::uint8_t pending_prefix(int channel) const noexcept {
    return (channel >= 0 && channel < kChannels) ? prefix_[channel] : 0;
  }
  /// The lowest note it plays.
  [[nodiscard]] int lowest_note() const noexcept { return lowest_; }
  /// The highest note it plays.
  [[nodiscard]] int highest_note() const noexcept { return highest_; }
  /// The channels it listens to, bit 0 the first.
  [[nodiscard]] std::uint16_t channel_mask() const noexcept { return channels_; }

 private:
  std::uint8_t prefix_[kChannels] = {};  ///< per channel: controller 88's value for the next note message
  std::uint8_t lowest_ = 21;             ///< the lowest note played (A0)
  std::uint8_t highest_ = 108;           ///< the highest (C8)
  std::uint16_t channels_ = 0xFFFF;      ///< the channels listened to: all 16
};

}  // namespace bdsm
