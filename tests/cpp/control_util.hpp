#pragma once
// Helpers for the control-layer tests: a recording sink, a driver that scripts MIDI at
// absolute sample times, block splitting, and a seeded random event stream.

#include <algorithm>
#include <bit>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"

namespace bdsmtest {

/// Records everything a ControlLayer emits. process() is nonblocking, so the callbacks only
/// write through raw pointers into storage sized here, never allocate.
struct Recorder : bdsm::ControlSink {
  explicit Recorder(int capacity = 1 << 16, int full_frames = 0)
      : throws_store(static_cast<std::size_t>(capacity)),
        releases_store(static_cast<std::size_t>(capacity)),
        sound_off_store(static_cast<std::size_t>(capacity)),
        hash_store(static_cast<std::size_t>(capacity)),
        time_store(static_cast<std::size_t>(capacity)),
        frame_store(static_cast<std::size_t>(full_frames)),
        throws(throws_store.data()),
        releases(releases_store.data()),
        sound_offs(sound_off_store.data()),
        frame_hash(hash_store.data()),
        frame_time(time_store.data()),
        frames(frame_store.data()),
        cap(capacity),
        frames_cap(full_frames) {}

  std::vector<bdsm::HammerThrow> throws_store;
  std::vector<bdsm::KeyRelease> releases_store;
  std::vector<std::int64_t> sound_off_store;
  std::vector<std::uint64_t> hash_store;
  std::vector<std::int64_t> time_store;
  std::vector<bdsm::ControlFrame> frame_store;
  bdsm::HammerThrow* throws;
  bdsm::KeyRelease* releases;
  std::int64_t* sound_offs;
  std::uint64_t* frame_hash;
  std::int64_t* frame_time;
  bdsm::ControlFrame* frames;  ///< the first frames_cap frames in full
  int cap;
  int frames_cap;
  int n_throws = 0;
  int n_releases = 0;
  int n_sound_offs = 0;
  int n_frames = 0;
  bool overflow = false;
  // Render coverage. The driver sets block_start before each process() call.
  std::int64_t block_start = 0;
  std::int64_t rendered_to = 0;
  long render_calls = 0;
  bool render_gap = false;  ///< a render that did not start where the last one ended, or was empty

  static constexpr std::uint64_t mix(std::uint64_t h, std::uint64_t x) noexcept {
    for (int i = 0; i < 8; ++i) {
      h ^= (x >> (8 * i)) & 0xFFU;
      h *= 1099511628211ULL;
    }
    return h;
  }
  /// FNV-1a over every field of a frame that carries data (no padding bytes).
  static std::uint64_t hash(const bdsm::ControlFrame& f) noexcept {
    std::uint64_t h = 1469598103934665603ULL;
    h = mix(h, static_cast<std::uint64_t>(f.time));
    h = mix(h, static_cast<std::uint64_t>(f.num_dampers));
    h = mix(h, static_cast<std::uint64_t>(f.num_pedals));
    for (int d = 0; d < f.num_dampers; ++d) h = mix(h, std::bit_cast<std::uint64_t>(f.engagement[d]));
    for (int i = 0; i < f.num_pedals; ++i) {
      h = mix(h, std::bit_cast<std::uint64_t>(f.pedal_position[i]));
      h = mix(h, std::bit_cast<std::uint64_t>(f.pedal_lift[i]));
    }
    for (const bdsm::Bits128* b : {&f.changed, &f.keys_down, &f.strikes_pending, &f.sostenuto_held}) {
      h = mix(h, b->w[0]);
      h = mix(h, b->w[1]);
    }
    h = mix(h, (f.sostenuto_on ? 1U : 0U) | (f.una_corda_on ? 2U : 0U));
    return h;
  }

  void render(int offset, int count) noexcept {
    if (count <= 0 || block_start + offset != rendered_to) render_gap = true;
    rendered_to = block_start + offset + count;
    ++render_calls;
  }
  void on_throw(const bdsm::HammerThrow& t) noexcept {
    if (n_throws < cap) {
      throws[n_throws++] = t;
    } else {
      overflow = true;
    }
  }
  void on_release(const bdsm::KeyRelease& r) noexcept {
    if (n_releases < cap) {
      releases[n_releases++] = r;
    } else {
      overflow = true;
    }
  }
  void on_sound_off(std::int64_t time) noexcept {
    if (n_sound_offs < cap) {
      sound_offs[n_sound_offs++] = time;
    } else {
      overflow = true;
    }
  }
  void on_tick(const bdsm::ControlFrame& f) noexcept {
    if (n_frames >= cap) {
      overflow = true;
      return;
    }
    if (n_frames < frames_cap) frames[n_frames] = f;
    frame_time[n_frames] = f.time;
    frame_hash[n_frames] = hash(f);
    ++n_frames;
  }
};

inline bool same(const bdsm::HammerThrow& a, const bdsm::HammerThrow& b) {
  return a.time == b.time && a.arrival == b.arrival &&
         std::bit_cast<std::uint64_t>(a.speed_mps) == std::bit_cast<std::uint64_t>(b.speed_mps) &&
         std::bit_cast<std::uint64_t>(a.touch) == std::bit_cast<std::uint64_t>(b.touch) &&
         a.velocity14 == b.velocity14 && a.damper == b.damper && a.key == b.key &&
         a.una_corda == b.una_corda && a.restrike == b.restrike;
}

inline bool same(const bdsm::KeyRelease& a, const bdsm::KeyRelease& b) {
  return a.time == b.time &&
         std::bit_cast<std::uint64_t>(a.ramp_s) == std::bit_cast<std::uint64_t>(b.ramp_s) &&
         a.velocity14 == b.velocity14 && a.damper == b.damper && a.key == b.key;
}

/// A MIDI message at an absolute sample time.
struct TimedEvent {
  std::int64_t time = 0;
  bdsm::TimedMidi msg;
};

inline TimedEvent midi_at(std::int64_t time, int b0, int b1 = 0, int b2 = 0, int size = 3) {
  TimedEvent e;
  e.time = time;
  e.msg.size = static_cast<std::uint8_t>(size);
  e.msg.bytes[0] = static_cast<std::uint8_t>(b0);
  e.msg.bytes[1] = static_cast<std::uint8_t>(b1);
  e.msg.bytes[2] = static_cast<std::uint8_t>(b2);
  return e;
}

/// Runs stream (sorted by time) through layer to `total` samples in blocks whose sizes cycle
/// through `sizes`, collecting each block's events with their offsets.
inline void run_blocks(bdsm::ControlLayer& layer, Recorder& rec, const std::vector<TimedEvent>& stream,
                       std::int64_t total, const std::vector<int>& sizes) {
  std::vector<bdsm::TimedMidi> block;
  block.reserve(stream.size());
  std::size_t next = 0;
  std::size_t si = 0;
  while (layer.now() < total) {
    std::int64_t n = sizes[si++ % sizes.size()];
    if (layer.now() + n > total) n = total - layer.now();
    block.clear();
    while (next < stream.size() && stream[next].time < layer.now() + n) {
      bdsm::TimedMidi m = stream[next].msg;
      m.offset = static_cast<std::int32_t>(stream[next].time - layer.now());
      block.push_back(m);
      ++next;
    }
    rec.block_start = layer.now();
    layer.process(block.data(), static_cast<int>(block.size()), static_cast<int>(n), rec);
  }
}

/// Scripts MIDI at absolute times and reads frames at chosen ticks. Events must be added in
/// time order, each no earlier than the time already run to.
class Rig {
 public:
  explicit Rig(const bdsm::ControlSpec& spec = bdsm::piano_control_spec(), double fs = 48000.0,
               int full_frames = 0)
      : layer(std::make_unique<bdsm::ControlLayer>()), rec(std::make_unique<Recorder>(1 << 16, full_frames)) {
    status = layer->configure(spec, fs);
  }

  void midi(std::int64_t t, int b0, int b1, int b2) { events.push_back(midi_at(t, b0, b1, b2)); }
  void on(std::int64_t t, int note, int vel, int channel = 0) { midi(t, 0x90 | channel, note, vel); }
  void off(std::int64_t t, int note, int vel = 64, int channel = 0) { midi(t, 0x80 | channel, note, vel); }
  void cc(std::int64_t t, int number, int value, int channel = 0) { midi(t, 0xB0 | channel, number, value); }

  /// Process up to (not including) sample t, in one block.
  void run_to(std::int64_t t) {
    std::vector<bdsm::TimedMidi> block;
    while (next_ < events.size() && events[next_].time < t) {
      bdsm::TimedMidi m = events[next_].msg;
      m.offset = static_cast<std::int32_t>(events[next_].time - layer->now());
      block.push_back(m);
      ++next_;
    }
    rec->block_start = layer->now();
    layer->process(block.data(), static_cast<int>(block.size()), static_cast<int>(t - layer->now()), *rec);
  }
  /// The frame of the tick at `tick` (a multiple of kControlPeriod not yet run).
  const bdsm::ControlFrame& frame_at(std::int64_t tick) {
    run_to(tick + 1);
    return layer->frame();
  }
  /// Engagement of note's damper at the tick `tick`.
  double engagement(std::int64_t tick, int note) { return frame_at(tick).engagement[layer->damper_of(note)]; }

  std::unique_ptr<bdsm::ControlLayer> layer;
  std::unique_ptr<Recorder> rec;
  std::vector<TimedEvent> events;
  bdsm::Status status = bdsm::Status::not_ready;

 private:
  std::size_t next_ = 0;
};

/// A seeded stream of everything the decoder and the pedal map handle: notes with and
/// without CC88 prefixes on several channels, velocity-0 note-ons, restrikes, note-offs with
/// release velocity, a continuous CC64 (half-pedal sweeps), CC66 and CC67 toggles, unmapped
/// CCs, CC120, CC121 and CC123, out-of-range notes and malformed messages, several at one
/// sample, many on tick boundaries.
inline std::vector<TimedEvent> random_stream(std::uint32_t seed, std::int64_t total, int mean_gap = 40) {
  std::mt19937 rng(seed);
  std::uniform_int_distribution<int> gap(0, 2 * mean_gap);
  std::uniform_int_distribution<int> kind(0, 99);
  std::uniform_int_distribution<int> note(15, 115);
  std::uniform_int_distribution<int> vel(0, 127);
  std::uniform_int_distribution<int> channel(0, 3);
  std::vector<TimedEvent> s;
  std::int64_t t = 0;
  int sustain = 0;
  while (true) {
    const int g = gap(rng);
    t += g < mean_gap / 4 ? 0 : (g < mean_gap / 2 ? (32 - t % 32) % 32 : g);  // ties and tick boundaries
    if (t >= total) break;
    const int ch = channel(rng);
    const int k = kind(rng);
    if (k < 30) {
      if (k < 8) s.push_back(midi_at(t, 0xB0 | ch, 88, vel(rng)));
      s.push_back(midi_at(t, 0x90 | ch, note(rng), vel(rng)));  // velocity 0 is a release
    } else if (k < 55) {
      if (k < 35) s.push_back(midi_at(t, 0xB0 | ch, 88, vel(rng)));
      s.push_back(midi_at(t, 0x80 | ch, note(rng), vel(rng)));
    } else if (k < 80) {
      sustain = std::max(0, std::min(127, sustain + vel(rng) / 4 - 16));
      s.push_back(midi_at(t, 0xB0 | ch, 64, sustain));
    } else if (k < 86) {
      s.push_back(midi_at(t, 0xB0 | ch, 66, vel(rng) < 64 ? 0 : 127));
    } else if (k < 91) {
      s.push_back(midi_at(t, 0xB0 | ch, 67, vel(rng)));
    } else if (k < 94) {
      s.push_back(midi_at(t, 0xB0 | ch, 1, vel(rng)));
    } else if (k < 95) {
      s.push_back(midi_at(t, 0xB0 | ch, 120, 0));
    } else if (k < 96) {
      s.push_back(midi_at(t, 0xB0 | ch, 121, 0));
    } else if (k < 97) {
      s.push_back(midi_at(t, 0xB0 | ch, 123, 0));
    } else if (k < 98) {
      s.push_back(midi_at(t, 0x90 | ch, note(rng), 0x80 | vel(rng)));  // malformed
    } else if (k < 99) {
      s.push_back(midi_at(t, 0xF8, 0, 0, 1));  // clock
    } else {
      s.push_back(midi_at(t, 0xE0 | ch, 0, vel(rng)));  // pitch bend
    }
  }
  return s;
}

}  // namespace bdsmtest
