#pragma once
// -- Bench / bdsm_threads: a MIDI file as messages at samples -----------------------------------------------
// OBJECT:    read_midi_file(), the reader of the performances a load plays from a file: those of the
//            performance test T19 (tests/python/data/t19_typical.mid and t19_dense.mid, made by
//            bdsmtools.render.t19).
// INVARIANT: it reads what it understands or nothing: a file that is not there, is cut short, breaks the
//            format's rules or holds something this reader leaves out (a second tempo, SMPTE time, tracks
//            that follow each other: format 2) gives no message at all.
// ENFORCED:  review; a load whose file gives no message does not build, and the runner names it.
// SEE:       loads.hpp (PianoLoad, its one user); tools/bdsmtools/render/midi.py (the project's full reader).
//
// A standard MIDI file is a header chunk, "MThd" with a format, a count of tracks and the ticks per quarter
// note, and a chunk "MTrk" per track. A track is a list of events, each behind the ticks since the one
// before. Those deltas, and the lengths of what is skipped, are written in groups of seven bits, the high bit
// set on all but the last. A channel message may leave out its status byte when it is the last one's
// ("running status"). A tempo is a meta event, in microseconds per quarter note.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace bdsmbench {

/// A MIDI channel message and when it acts.
struct TimedMessage {
  std::int64_t sample = 0;     ///< samples from the performance's start
  std::uint8_t bytes[3] = {};  ///< status, data 1, data 2 (0 for a message of two bytes)
};

/// The bytes of a MIDI file read one after another; `ok` turns false, for good, at the first read past the
/// end.
struct MidiBytes {
  const std::vector<std::uint8_t>& data;  ///< the whole file
  std::size_t at = 0;                     ///< the next byte
  bool ok = true;                         ///< every read so far was inside the file

  std::uint32_t byte() {
    if (at >= data.size()) ok = false;
    return ok ? data[at++] : 0U;
  }
  /// n bytes passed over.
  void skip(std::size_t n) {
    if (!ok || n > data.size() - at)
      ok = false;
    else
      at += n;
  }
  /// An unsigned number of `n` bytes, the highest first.
  std::uint32_t number(int n) {
    std::uint32_t v = 0;
    for (int i = 0; i < n; ++i) v = v << 8U | byte();
    return v;
  }
  /// A number in groups of seven bits (the overview), four of them at most.
  std::uint32_t variable() {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
      const std::uint32_t b = byte();
      v = v << 7U | (b & 0x7FU);
      if ((b & 0x80U) == 0) return v;
    }
    ok = false;
    return 0;
  }
};

/// The channel messages of the MIDI file at `path`, in time order, at sample rate fs [Hz]; none where the
/// file cannot be read as the overview says. Off the audio thread.
[[nodiscard]] inline std::vector<TimedMessage> read_midi_file(const std::string& path, double fs) {
  std::vector<std::uint8_t> data;
  std::FILE* const f = std::fopen(path.c_str(), "rb");
  if (f == nullptr) return {};
  for (int c = std::fgetc(f); c != EOF; c = std::fgetc(f)) data.push_back(static_cast<std::uint8_t>(c));
  std::fclose(f);
  struct AtTick {
    std::uint64_t tick;
    TimedMessage message;
  };
  std::vector<AtTick> found;
  std::uint32_t tempo_us = 500'000;  // a quarter note's length where the file says nothing: 120 a minute
  bool tempo_said = false;
  MidiBytes in{data};
  if (in.number(4) != 0x4D546864U || in.number(4) != 6) return {};  // "MThd", its six bytes
  if (in.number(2) > 1) return {};                                  // 0 or 1: the tracks play together
  const std::uint32_t tracks = in.number(2);
  const std::uint32_t per_quarter = in.number(2);
  if (per_quarter == 0 || (per_quarter & 0x8000U) != 0) return {};  // the latter: SMPTE time
  for (std::uint32_t t = 0; t < tracks && in.ok; ++t) {
    if (in.number(4) != 0x4D54726BU) return {};  // "MTrk"
    const std::uint32_t length = in.number(4);
    const std::size_t end = in.at + length;
    std::uint64_t tick = 0;
    std::uint32_t status = 0;
    while (in.ok && in.at < end) {
      tick += in.variable();
      std::uint32_t b = in.byte();
      if (b == 0xFFU) {  // a meta event: its type, its length, its bytes
        const std::uint32_t type = in.byte();
        const std::uint32_t n = in.variable();
        if (type == 0x51U && n == 3) {
          if (tick != 0 || tempo_said) return {};
          tempo_us = in.number(3);
          tempo_said = true;
        } else {
          in.skip(n);
        }
        continue;
      }
      if (b == 0xF0U || b == 0xF7U) {  // system exclusive: its length, its bytes
        in.skip(in.variable());
        continue;
      }
      if ((b & 0x80U) != 0) {
        status = b;
        b = in.byte();
      }
      if (status < 0x80U || status >= 0xF0U) return {};
      const bool two = (status & 0xE0U) == 0xC0U;  // a program change or channel pressure: one data byte
      AtTick e{tick, {}};
      const std::uint32_t second = two ? 0U : in.byte();
      if (b > 0x7FU || second > 0x7FU) return {};  // a data byte has seven bits
      e.message.bytes[0] = static_cast<std::uint8_t>(status);
      e.message.bytes[1] = static_cast<std::uint8_t>(b);
      e.message.bytes[2] = static_cast<std::uint8_t>(second);
      found.push_back(e);
    }
    if (in.at != end) return {};  // the last event ran past its track
  }
  if (!in.ok) return {};
  // Tracks are read one after another; what they hold at one tick stays in their order.
  std::stable_sort(found.begin(), found.end(),
                   [](const AtTick& a, const AtTick& b) { return a.tick < b.tick; });
  const double samples_per_tick = fs * 1e-6 * tempo_us / per_quarter;
  std::vector<TimedMessage> out;
  for (AtTick& e : found) {
    e.message.sample = static_cast<std::int64_t>(static_cast<double>(e.tick) * samples_per_tick + 0.5);
    out.push_back(e.message);
  }
  return out;
}

}  // namespace bdsmbench
