#pragma once
// -- Assemblies / CaseAhead: the knocks on the piano's case, a block before anybody hears them -------------
// OBJECT:    CaseAhead, the case of a piano that goes in blocks of 32 samples: what keys, hammers and
//            pedals knock on it in a block, the block's 32 samples of its sound as one unit of work, and
//            that sound kept until it has got to the microphones.
// INVARIANT: what a microphone hears is the engine's case (case_noise.hpp) under the same knocks at the
//            same samples, bit for bit, as late as its distance says; nearer than the least delay that
//            init() was given it is heard after that. The sound of a block stands before the block has
//            been worked out, so no thread ever waits for it. Without a case in the spec everything is
//            silence. No function on the audio path allocates, locks or calls the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_case_ahead.cpp (beside the engine's piano with the same music; delays; a clear
//            and a reset; refusals; nothing allocates); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       case_noise.hpp (the case and what an impact on it is); piano.hpp (the same knocks in a piano
//            that goes sample by sample); full_piano.hpp (who uses this); piano_spec.hpp (which knocks
//            there are, and how loud).
//
// Not all that one hears of a piano comes from its strings. A key that is pressed lands on a felt, the
// hammer falls back on its rail, a pedal hits its stop. All that knocks on the wooden case, and the case
// sounds. It is a small sound, but a piano without it seems to be played by nobody.
//
// Only the microphones hear the case. Nothing of it goes back into strings or board, so it can be worked
// out apart from them. And it can be worked out in advance. The case is farther from the microphones than
// the board: 60 and 40 samples for the pair that the default piano has. What it does in this block
// therefore reaches them in the next one at the earliest, and its 32 samples may be computed at any time
// until then:
//
//   block k      sound(): what is heard of the case in block k, made in block k - 1 or before
//                key_landed(), hammer_landed(), pedals(): what happens in block k
//                run(): the case's own samples of block k, to be heard from block k + 1 on
//
// run() is one unit of work for any thread. It takes 6 us on a fast core while the case only rings, half
// a microsecond when it is still, and 13 to 300 us for a few blocks after one to twenty keys have landed
// together: impacts on one body are solved together (case_noise.hpp).
//
// The least delay. A microphone near the case would have to hear it sooner than its samples are there. It
// gets them late then, by `least` samples at the most. For microphones that are given their sound block
// by block the least delay is a block. If whoever asks for the sound does not wait for the last blocks of
// a buffer (full_piano.hpp, "Who listens"), it is as many samples as can be missing then.
//
// Who asks for a long buffer at once reads samples that were made some blocks ago. How far back they stay
// to be read is init()'s `kept`.
//
// Which knock when. A key reaches its felt in the sample in which its hammer is thrown. A hammer lands on
// its rail one sample after it was caught, with the energy that it had then. The engine's keys with small
// steps of their own have no returning hammer (piano_spec.hpp, hammer_return). A pedal lands when it
// comes within kPedalStop of an end of its way, as fast as it has moved between two control ticks.
//
// Not here: how the sound is spread to microphones elsewhere in the room, and how loud it is mixed in.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/case_bank.hpp"
#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// The case's knocks, block by block (the overview). It owns no memory: the arena must outlive it. One
/// thread at a time, any one; but sound() may be read by others while a block is under way, as it says.
class CaseAhead {
 public:
  using Noise = CaseNoise<double>;
  static constexpr int kBlock = kControlPeriod;   ///< samples in a block
  static constexpr int kChannels = 2;             ///< the microphones that a piano has built in
  static constexpr int kKeys = PianoSpec::kKeys;  ///< 88
  static constexpr double kPedalStop =
      0.05;  ///< a pedal has landed at this distance from an end [of its way]
  static constexpr double kMostDelayS = 1.0;      ///< the longest delay [s]: 340 m of air
  static constexpr int kMostLeast = 32 * kBlock;  ///< the largest least delay [samples]
  static constexpr int kMostKept = 1 << 16;       ///< the most samples that stay to be read

  /// Without a case until init(): silent.
  CaseAhead() noexcept = default;
  CaseAhead(const CaseAhead&) = delete;
  CaseAhead& operator=(const CaseAhead&) = delete;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// The case of `piano` as case_noise.hpp wants it, heard at `mic`, one or two places: they stand as the
  /// board's do, from its middle.
  [[nodiscard]] static CaseNoiseSpec noise_of(const PianoSpec& piano,
                                              std::span<const VirtualMicSpec> mic) noexcept {
    CaseNoiseSpec c = piano.case_spec;
    c.fs = piano.fs;
    copy_board_mics(piano.board, c.bank);  // for the air's density and the speed of sound in it
    c.bank.mic_count = static_cast<int>(mic.size());
    for (std::size_t m = 0; m < std::min(mic.size(), std::size_t{kChannels}); ++m) c.bank.mics[m] = mic[m];
    const double scale = piano.case_gain * piano.mic_gain_per_pa * piano.output_gain;
    c.output_scale_fs_per_pa = scale > 0.0 ? scale : 1.0;
    return c;
  }
  /// How many samples later than the board's its sound arrives at microphone m of `c`, to the nearest
  /// one: 0 if it arrives sooner, -1 if later than kMostDelayS.
  [[nodiscard]] static int distance_samples(const CaseNoiseSpec& c, int m) noexcept {
    const VirtualMicSpec& mic = c.bank.mics[m];
    const double from_case =
        std::hypot(mic.dx_m - c.bank.centre_dx_m, mic.dy_m - c.bank.centre_dy_m, mic.z_m - c.bank.centre_z_m);
    const double from_board = std::hypot(mic.dx_m, mic.dy_m, mic.z_m);
    const double late_s = (from_case - from_board) / c.bank.sound_speed_m_s;
    if (!(late_s <= kMostDelayS)) return -1;
    return static_cast<int>(std::fmax(std::floor(late_s * c.fs + 0.5), 0.0));
  }

  /// Arena bytes that init() takes, exactly; 0 without a case, and for what it refuses.
  [[nodiscard]] static std::size_t required_bytes(const PianoSpec& piano, std::span<const VirtualMicSpec> mic,
                                                  int least = kBlock, int kept = kBlock) noexcept {
    if (!piano.case_noise || !fits(piano, mic, least, kept)) return 0;
    const CaseNoiseSpec c = noise_of(piano, mic);
    return Noise::required_bytes(c) + kChannels * Arena::bytes_for<double>(line_length(c, least, kept));
  }
  /// The case of `piano`, if it has one, at rest and the pedals up, heard at one or two places (one: both
  /// channels hear the same); `least`: the shortest delay [samples]; `kept`: how many samples behind
  /// made() can still be read. invalid_argument, the arena untouched, for no microphone or more than two,
  /// a case that CaseNoise refuses, a microphone more than kMostDelayS farther from the case than from
  /// the board, a least delay outside kBlock .. kMostLeast, and `kept` outside kBlock .. kMostKept.
  Status init(Arena& arena, const PianoSpec& piano, std::span<const VirtualMicSpec> mic, int least = kBlock,
              int kept = kBlock) noexcept {
    noise_.drop();  // the arena of an earlier init() may be gone
    sounds_ = false;
    line_ = {}, delay_ = {};
    delay_.fill(kBlock), least_ = kBlock;
    if (!fits(piano, mic, least, kept)) return Status::invalid_argument;
    delay_.fill(least), least_ = least;
    for (int i = 0; i < ControlSpec::kMaxPedals; ++i) pedal_[at(i)] = pedal_of(piano.control.pedals[i].role);
    ticks_per_s_ = piano.fs / kBlock;
    travel_m_ = piano.pedal_travel_m, fastest_mps_ = piano.pedal_max_speed_mps;
    keys_ = piano.key_bottoming, pedals_ = piano.pedal_lyre;
    for (int k = 0; k < kKeys; ++k) {
      const StringKeySpec& key = piano.keys[k].key;
      const bool returns = piano.hammer_return && piano.keys[k].present && key.substeps == 0;
      hammer_kg_[at(k)] = returns ? key.hammer.mass_kg : 0.0;
    }
    if (piano.case_noise) {
      const CaseNoiseSpec c = noise_of(piano, mic);
      if (const Status s = noise_.init(arena, c); s != Status::ok) return s;
      const std::size_t length = line_length(c, least, kept);
      for (int j = 0; j < kChannels; ++j) {
        line_[at(j)] = arena.alloc<double>(length);
        delay_[at(j)] = std::max(distance_samples(c, std::min(j, c.bank.mic_count - 1)), least);
      }
      if (arena.failed()) return Status::out_of_memory;
      mask_ = length - 1;
      sounds_ = true;
    }
    reset();
    return Status::ok;
  }

  // =========================================================================================================
  // A block: one thread, `sample` counts from the block's start
  // =========================================================================================================

  /// Before sample `sample` a hammer has been thrown at `hammer_mps` [m/s]: its key, MIDI note `note`,
  /// reaches its felt.
  void key_landed(int note, double hammer_mps, int sample) noexcept BDSM_NONBLOCKING {
    if (sounds_ && keys_)
      (void)noise_.key_bottom(note, noise_.spec().key_speed_for_hammer(hammer_mps), sample);
  }
  /// After sample `sample` the hammer of key k (0: A0) was caught, with `energy_j` left in it [J]: it
  /// lands one sample later. Those of a block come before its run().
  void hammer_landed(int k, double energy_j, int sample) noexcept BDSM_NONBLOCKING {
    const double mass = hammer_kg_[at(k)];
    if (sounds_ && mass > 0.0)
      (void)noise_.hammer_return(PianoSpec::kLowestNote + k, mass, std::sqrt(2.0 * energy_j / mass),
                                 sample + 1);
  }
  /// The pedals at the block's start. One lands when it comes within kPedalStop of an end of its way.
  void pedals(const ControlFrame& f) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < f.num_pedals; ++i) {
      const double now = f.pedal_position[i];
      const double before = std::exchange(was_[at(i)], now);
      const bool down = before < 1.0 - kPedalStop && now >= 1.0 - kPedalStop;
      const bool up = before > kPedalStop && now <= kPedalStop;
      if (!sounds_ || !pedals_ || (!down && !up)) continue;
      const double speed = std::fmin(std::fabs(now - before) * ticks_per_s_ * travel_m_, fastest_mps_);
      (void)noise_.pedal_impact(pedal_[at(i)], down, speed);
    }
  }
  /// The case's own samples of the block, when all that happens in it is known: the unit of work. It ends
  /// the block.
  void run() noexcept BDSM_NONBLOCKING {
    if (sounds_) {
      std::array<std::array<float, kBlock>, kChannels> p{};
      float* const mics[Noise::kMaxMics] = {p[0].data(), p[1].data()};
      noise_.process(mics, kBlock);
      for (int j = 0; j < kChannels; ++j) {
        const std::array<float, kBlock>& heard = p[at(std::min(j, noise_.mics() - 1))];
        for (int m = 0; m < kBlock; ++m) line_[at(j)][place(made_ + m)] = static_cast<double>(heard[at(m)]);
      }
    }
    made_ += kBlock;
  }

  // =========================================================================================================
  // What is heard
  // =========================================================================================================

  /// The case at the built-in microphone `channel` in the samples `first` to first + n - 1, counted from
  /// the reset: out[0 .. n - 1] [Pa], without the spec's case_gain. All must have been made, so first + n
  /// is at most made() + delay(channel); and none may be gone, so `first` is at least made() less
  /// init()'s `kept`. Any thread may read them, also while a later block is run.
  void sound(int channel, std::int64_t first, int n, double* out) const noexcept BDSM_NONBLOCKING {
    const std::span<double> line = line_[at(channel)];
    for (int i = 0; i < n; ++i) out[i] = sounds_ ? line[place(first + i - delay_[at(channel)])] : 0.0;
  }
  /// How many samples later than the board's its sound arrives at the built-in microphone `channel`: what
  /// its distance says, or the least delay.
  [[nodiscard]] int delay(int channel) const noexcept BDSM_NONBLOCKING { return delay_[at(channel)]; }
  /// The least delay: so many samples behind made() can be heard at every microphone.
  [[nodiscard]] int least() const noexcept BDSM_NONBLOCKING { return least_; }
  /// How many samples have been made since the reset.
  [[nodiscard]] std::int64_t made() const noexcept BDSM_NONBLOCKING { return made_; }

  // =========================================================================================================
  // Between two blocks
  // =========================================================================================================

  /// The case at rest, and what was on its way to the microphones is gone, but for the next least()
  /// samples: these can be heard already, and somebody may be reading them. The pedals stay where they
  /// are, and time goes on.
  void clear() noexcept BDSM_NONBLOCKING {
    if (!sounds_) return;
    noise_.reset();
    for (int j = 0; j < kChannels; ++j)  // sample t is heard at t + delay
      for (std::int64_t t = made_ + least_ - delay_[at(j)]; t < made_; ++t) line_[at(j)][place(t)] = 0.0;
  }
  /// As after init(): silence, the pedals up, and sample 0. Nobody may be reading.
  void reset() noexcept BDSM_NONBLOCKING {
    if (sounds_) noise_.reset();
    for (const std::span<double> line : line_) std::fill(line.begin(), line.end(), 0.0);
    was_ = {};
    made_ = 0;
  }
  /// The case itself; not ready() without one.
  [[nodiscard]] const Noise& noise() const noexcept BDSM_NONBLOCKING { return noise_; }

 private:
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Where sample t stands in a line: also for one before the first, which is silence.
  [[nodiscard]] std::size_t place(std::int64_t t) const noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(t) & mask_;
  }
  /// The case's pedal of a role (CaseNoiseSpec::pedals: left, middle, right).
  static constexpr int pedal_of(PedalRole role) noexcept {
    return role == PedalRole::shift ? 0 : role == PedalRole::sostenuto ? 1 : 2;
  }
  /// What init() takes.
  static bool fits(const PianoSpec& piano, std::span<const VirtualMicSpec> mic, int least,
                   int kept) noexcept {
    if (mic.empty() || mic.size() > std::size_t{kChannels} || least < kBlock || least > kMostLeast ||
        kept < kBlock || kept > kMostKept)
      return false;
    if (!piano.case_noise) return true;
    const CaseNoiseSpec c = noise_of(piano, mic);
    if (Noise::invalid_field(c) != nullptr) return false;
    for (int m = 0; m < c.bank.mic_count; ++m)
      if (distance_samples(c, m) < 0) return false;
    return true;
  }
  /// The samples of a line, a power of two: the longest delay, what is read with it, and a block that is
  /// being written meanwhile.
  static std::size_t line_length(const CaseNoiseSpec& c, int least, int kept) noexcept {
    int longest = least;
    for (int m = 0; m < c.bank.mic_count; ++m) longest = std::max(longest, distance_samples(c, m));
    return std::bit_ceil(static_cast<std::size_t>(longest + kept + kBlock));
  }

  Noise noise_;                                        ///< the case
  std::array<std::span<double>, kChannels> line_{};    ///< its last samples at each microphone [Pa]
  std::size_t mask_ = 0;                               ///< a line's length less one
  std::int64_t made_ = 0;                              ///< made()
  std::array<int, kChannels> delay_{kBlock, kBlock};   ///< delay()
  int least_ = kBlock;                                 ///< least()
  std::array<double, kKeys> hammer_kg_{};              ///< the hammers' masses; 0: it is not heard
  std::array<int, ControlSpec::kMaxPedals> pedal_{};   ///< which of the case's pedals each one is
  std::array<double, ControlSpec::kMaxPedals> was_{};  ///< where they were a block ago, 0 (up) to 1
  double ticks_per_s_ = 0.0, travel_m_ = 0.0, fastest_mps_ = 0.0;  ///< a landing pedal's speed
  bool sounds_ = false;                                            ///< there is a case
  bool keys_ = false, pedals_ = false;                             ///< whether these knock
};

}  // namespace bdsm
