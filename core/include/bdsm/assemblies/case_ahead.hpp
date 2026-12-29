#pragma once
// -- Assemblies / CaseAhead: the knocks on the piano's case, a block before anybody hears them -------------
// OBJECT:    CaseAhead, the case of a piano that goes in blocks of 32 samples: what keys, hammers and
//            pedals knock on it in a block, its sound made in one unit of work for each block, and that
//            sound kept until it has got to the microphones.
// INVARIANT: what a microphone hears is the engine's case (case_noise.hpp) under the same knocks at the
//            same samples, bit for bit, as late as its distance says; nearer than the least delay that
//            init() was given it is heard after that. The sound of a block stands before the block has
//            been worked out, so no thread ever waits for it. A unit may stop before it has made all
//            samples of its block; which samples it makes changes none of them, and never is one missing
//            that somebody may read. Without a case in the spec everything is silence. No function on the
//            audio path allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_case_ahead.cpp (beside the engine's piano with the same music; delays; many keys
//            at once, with and without room to be behind; a clear and a reset; refusals; nothing
//            allocates); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the
//            compiler has it.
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
// The least delay. A microphone near the case would have to hear it sooner than its samples are there. It
// gets them late then, by `least` samples at the most. For microphones that are given their sound block
// by block the least delay is a block. If whoever asks for the sound does not wait for the last blocks of
// a buffer (full_piano.hpp, "Who listens"), it is as many samples as can be missing then.
//
// Who asks for a long buffer at once reads samples that were made some blocks ago. How far back they stay
// to be read is init()'s `kept`.
//
// Many keys at once. run() is one unit of work for any thread. It takes 6 us on a fast core while the case
// only rings, and half a microsecond when it is still. But impacts on one body are solved together
// (case_noise.hpp), in every sample anew. For the two or three blocks in which the keys of a chord lie on
// their felts that takes 14 us a block for one key, 110 to 130 for ten, and 270 to 380 for twenty or more.
// The rest of the list that the unit stands in keeps six threads busy for 130 to 200. So after a chord of
// both forearms five of them would wait for one.
//
// Nobody needs the samples so soon. If all who listen hear the case at least least + spare samples after
// its knocks, then `spare` samples of a block may still be missing when it is over. So the unit counts how
// often it has worked out the law of a felt, which is what its time goes with, and stops after kAtOnce
// times, unless more would be missing than may be. The units of the next blocks make the rest:
//
//   88 keys land           337   382   164    24    24    24   us, if every unit does all of its block
//   the same, 80 to spare  154   153   144   149   283    28   us: the fifth has to go on, or 81 were missing
//   20 keys, 80 to spare   152   142   140   140   112    26   us
//
// To have this room the case is heard after least + spare samples where the distance alone would let it be
// heard sooner. Four microphones as a new project has them stand far enough: the nearest hear the case 151
// samples after a knock (engine/grand_microphones.hpp), 64 of them are the least delay, and kUsualSpare fits
// into the rest. One that is moved close to the keys hears them up to 1.7 ms late.
//
// A count, and no clock: so it does not depend on the machine or on what else runs which unit makes which
// sample, and a test can say how much each one may do.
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
  static constexpr int kMostLeast = 32 * kBlock;  ///< the largest least delay [samples],
  static constexpr int kMostSpare = 32 * kBlock;  ///< and the most that it may be longer to leave room
  static constexpr int kMostKept = 1 << 16;       ///< the most samples that stay to be read
  static constexpr int kUsualSpare = 80;          ///< the room that a new project's microphones leave
  /// A unit stops when it has worked out a felt's law so often, if it may (the overview, "Many keys at
  /// once"): some 0.15 ms.
  static constexpr int kAtOnce = 2000;
  static constexpr int kMostWaiting = 1024;  ///< knocks that can wait for their sample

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
                                                  int least = kBlock, int kept = kBlock,
                                                  int spare = 0) noexcept {
    if (!piano.case_noise || !fits(piano, mic, least, kept, spare)) return 0;
    const CaseNoiseSpec c = noise_of(piano, mic);
    return Noise::required_bytes(c) + Arena::bytes_for<Knock>(kMostWaiting) +
           kChannels * Arena::bytes_for<double>(line_length(c, least + spare, kept));
  }
  /// The case of `piano`, if it has one, at rest and the pedals up, heard at one or two places (one: both
  /// channels hear the same); `least`: the shortest delay [samples]; `kept`: how many samples before
  /// time() can still be read; `spare`: how many samples of a block may be missing when it is over, for
  /// which every delay is least + spare at least. invalid_argument, the arena untouched, for no microphone
  /// or more than two, a case that CaseNoise refuses, a microphone more than kMostDelayS farther from the
  /// case than from the board, a least delay outside kBlock .. kMostLeast, `kept` outside kBlock ..
  /// kMostKept, and `spare` outside 0 .. kMostSpare.
  Status init(Arena& arena, const PianoSpec& piano, std::span<const VirtualMicSpec> mic, int least = kBlock,
              int kept = kBlock, int spare = 0) noexcept {
    noise_.drop();  // the arena of an earlier init() may be gone
    sounds_ = false;
    line_ = {}, delay_ = {}, waiting_ = {};
    delay_.fill(kBlock), least_ = kBlock, spare_ = 0, dropped_ = 0;
    if (!fits(piano, mic, least, kept, spare)) return Status::invalid_argument;
    delay_.fill(least + spare), least_ = least;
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
      waiting_ = arena.alloc<Knock>(kMostWaiting);
      const std::size_t length = line_length(c, least + spare, kept);
      for (int j = 0; j < kChannels; ++j) {
        line_[at(j)] = arena.alloc<double>(length);
        delay_[at(j)] = std::max(distance_samples(c, std::min(j, c.bank.mic_count - 1)), least + spare);
      }
      if (arena.failed()) return Status::out_of_memory;
      mask_ = length - 1;
      sounds_ = true;
    }
    spare_ = std::min(delay_[0], delay_[1]) - least;  // more than was asked for where all are farther away
    reset();
    return Status::ok;
  }

  // =========================================================================================================
  // A block: one thread, `sample` counts from the block's start
  // =========================================================================================================

  /// Before sample `sample` a hammer has been thrown at `hammer_mps` [m/s]: its key, MIDI note `note`,
  /// reaches its felt.
  void key_landed(int note, double hammer_mps, int sample) noexcept BDSM_NONBLOCKING {
    if (keys_)
      expect(CaseImpactKind::key_bottom, note, noise_.spec().key_speed_for_hammer(hammer_mps), sample);
  }
  /// After sample `sample` the hammer of key k (0: A0) was caught, with `energy_j` left in it [J]: it
  /// lands one sample later. Those of a block come before its run().
  void hammer_landed(int k, double energy_j, int sample) noexcept BDSM_NONBLOCKING {
    const double mass = hammer_kg_[at(k)];
    if (mass > 0.0)
      expect(CaseImpactKind::hammer_return, PianoSpec::kLowestNote + k, std::sqrt(2.0 * energy_j / mass),
             sample + 1);
  }
  /// The pedals at the block's start. One lands when it comes within kPedalStop of an end of its way.
  void pedals(const ControlFrame& f) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < f.num_pedals; ++i) {
      const double now = f.pedal_position[i];
      const double before = std::exchange(was_[at(i)], now);
      const bool down = before < 1.0 - kPedalStop && now >= 1.0 - kPedalStop;
      const bool up = before > kPedalStop && now <= kPedalStop;
      if (!pedals_ || (!down && !up)) continue;
      const double speed = std::fmin(std::fabs(now - before) * ticks_per_s_ * travel_m_, fastest_mps_);
      expect(down ? CaseImpactKind::pedal_press : CaseImpactKind::pedal_release, pedal_[at(i)], speed, 0);
    }
  }
  /// The case's own samples up to the end of the block, when all that happens in it is known: the unit of
  /// work. It ends the block. It may leave some for the next one (the overview, "Many keys at once").
  void run() noexcept BDSM_NONBLOCKING {
    time_ += kBlock;
    if (!sounds_) made_ = time_;
    const std::uint64_t enough = noise_.law_evaluations() + kAtOnce;
    while (made_ < time_ && (made_ < time_ - spare_ || noise_.law_evaluations() < enough)) make();
  }

  // =========================================================================================================
  // What is heard
  // =========================================================================================================

  /// The case at the built-in microphone `channel` in the samples `first` to first + n - 1, counted from
  /// the reset: out[0 .. n - 1] [Pa], without the spec's case_gain. All must be there, so first + n is at
  /// most time() + least(); and none may be gone, so `first` is at least time() less init()'s `kept`. Any
  /// thread may read them, also while a later block is run.
  void sound(int channel, std::int64_t first, int n, double* out) const noexcept BDSM_NONBLOCKING {
    const std::span<double> line = line_[at(channel)];
    for (int i = 0; i < n; ++i) out[i] = sounds_ ? line[place(first + i - delay_[at(channel)])] : 0.0;
  }
  /// How many samples later than the board's its sound arrives at the built-in microphone `channel`: what
  /// its distance says, or the least delay and the room to be behind.
  [[nodiscard]] int delay(int channel) const noexcept BDSM_NONBLOCKING { return delay_[at(channel)]; }
  /// The least delay: so many samples after time() can be heard at every microphone.
  [[nodiscard]] int least() const noexcept BDSM_NONBLOCKING { return least_; }
  /// The samples of all blocks that are over, since the reset.
  [[nodiscard]] std::int64_t time() const noexcept BDSM_NONBLOCKING { return time_; }
  /// So many of them may still have to be made: init()'s `spare`, or more where the distances leave more,
  [[nodiscard]] int spare() const noexcept BDSM_NONBLOCKING { return spare_; }
  /// and so many have to be. For the thread that run() is on, or between two blocks.
  [[nodiscard]] int behind() const noexcept BDSM_NONBLOCKING { return static_cast<int>(time_ - made_); }
  /// Knocks that found no room since init(), here or in the case.
  [[nodiscard]] std::uint64_t dropped() const noexcept BDSM_NONBLOCKING {
    return dropped_ + noise_.dropped_events();
  }

  // =========================================================================================================
  // Between two blocks
  // =========================================================================================================

  /// The case at rest, and what was on its way to the microphones is gone, but for the next least()
  /// samples: these can be heard already, and somebody may be reading them. What had still to be made is
  /// silence now. The pedals stay where they are, and time goes on.
  void clear() noexcept BDSM_NONBLOCKING {
    if (!sounds_) return;
    noise_.reset();
    first_ = last_ = 0;
    for (int j = 0; j < kChannels; ++j)  // sample t is heard at t + delay
      for (std::int64_t t = time_ + least_ - delay_[at(j)]; t < time_; ++t) line_[at(j)][place(t)] = 0.0;
    made_ = time_;
  }
  /// As after init(): silence, the pedals up, and sample 0. Nobody may be reading.
  void reset() noexcept BDSM_NONBLOCKING {
    if (sounds_) noise_.reset();
    for (const std::span<double> line : line_) std::fill(line.begin(), line.end(), 0.0);
    was_ = {};
    first_ = last_ = 0;
    time_ = made_ = 0;
  }
  /// The case itself; not ready() without one.
  [[nodiscard]] const Noise& noise() const noexcept BDSM_NONBLOCKING { return noise_; }

 private:
  /// A knock that waits for its sample.
  struct Knock {
    std::int64_t sample = 0;                           ///< it lands before this one, counted from the reset
    double speed_mps = 0.0;                            ///< how fast [m/s]
    int index = 0;                                     ///< the MIDI note, or which of the case's pedals
    CaseImpactKind kind = CaseImpactKind::key_bottom;  ///< what lands
  };

  /// Something lands before sample `sample` of the block under way. It takes its place behind all that
  /// lands before it or with it: the case adds up what lands in one sample in this order.
  void expect(CaseImpactKind kind, int index, double speed_mps, int sample) noexcept BDSM_NONBLOCKING {
    if (!sounds_) return;
    if (last_ - first_ == kMostWaiting) {
      ++dropped_;
      return;
    }
    const Knock k{.sample = time_ + sample, .speed_mps = speed_mps, .index = index, .kind = kind};
    std::uint64_t i = last_++;
    for (; i != first_ && waiting(i - 1).sample > k.sample; --i) waiting(i) = waiting(i - 1);
    waiting(i) = k;
  }
  /// Knock number i since the last silence.
  Knock& waiting(std::uint64_t i) noexcept BDSM_NONBLOCKING { return waiting_[i % kMostWaiting]; }
  /// Tells the case of a knock that lands now.
  void land(const Knock& k) noexcept BDSM_NONBLOCKING {
    switch (k.kind) {
      case CaseImpactKind::key_bottom:
        return (void)noise_.key_bottom(k.index, k.speed_mps);
      case CaseImpactKind::hammer_return:
        return (void)noise_.hammer_return(k.index, hammer_kg_[at(k.index - PianoSpec::kLowestNote)],
                                          k.speed_mps);
      case CaseImpactKind::pedal_press:
      case CaseImpactKind::pedal_release:
        return (void)noise_.pedal_impact(k.index, k.kind == CaseImpactKind::pedal_press, k.speed_mps);
    }
  }
  /// The case's next sample, or all up to the next knock or the block's end if nothing lies on a felt.
  void make() noexcept BDSM_NONBLOCKING {
    for (; first_ != last_ && waiting(first_).sample <= made_; ++first_) land(waiting(first_));
    std::int64_t end = time_;
    if (first_ != last_) end = std::min(end, waiting(first_).sample);
    if (noise_.active_impacts() + noise_.pending_events() > 0) end = made_ + 1;
    const int n = static_cast<int>(std::min<std::int64_t>(end - made_, kBlock));  // the rest in another go
    std::array<std::array<float, kBlock>, kChannels> p{};
    float* const mics[Noise::kMaxMics] = {p[0].data(), p[1].data()};
    noise_.process(mics, n);
    for (int j = 0; j < kChannels; ++j) {
      const std::array<float, kBlock>& heard = p[at(std::min(j, noise_.mics() - 1))];
      for (int m = 0; m < n; ++m) line_[at(j)][place(made_ + m)] = static_cast<double>(heard[at(m)]);
    }
    made_ += n;
  }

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
  static bool fits(const PianoSpec& piano, std::span<const VirtualMicSpec> mic, int least, int kept,
                   int spare) noexcept {
    if (mic.empty() || mic.size() > std::size_t{kChannels} || least < kBlock || least > kMostLeast ||
        kept < kBlock || kept > kMostKept || spare < 0 || spare > kMostSpare)
      return false;
    if (!piano.case_noise) return true;
    const CaseNoiseSpec c = noise_of(piano, mic);
    if (Noise::invalid_field(c) != nullptr) return false;
    for (int m = 0; m < c.bank.mic_count; ++m)
      if (distance_samples(c, m) < 0) return false;
    return true;
  }
  /// The samples of a line, a power of two: the longest delay, `shortest` at least, what is read with it,
  /// and a block that is being written meanwhile.
  static std::size_t line_length(const CaseNoiseSpec& c, int shortest, int kept) noexcept {
    int longest = shortest;
    for (int m = 0; m < c.bank.mic_count; ++m) longest = std::max(longest, distance_samples(c, m));
    return std::bit_ceil(static_cast<std::size_t>(longest + kept + kBlock));
  }

  Noise noise_;                                        ///< the case
  std::array<std::span<double>, kChannels> line_{};    ///< its last samples at each microphone [Pa]
  std::size_t mask_ = 0;                               ///< a line's length less one
  std::int64_t time_ = 0;                              ///< time()
  std::int64_t made_ = 0;                              ///< the samples that the case has made since the reset
  std::array<int, kChannels> delay_{kBlock, kBlock};   ///< delay()
  int least_ = kBlock;                                 ///< least()
  int spare_ = 0;                                      ///< spare()
  std::span<Knock> waiting_;                           ///< the knocks to come: number i at i % kMostWaiting,
  std::uint64_t first_ = 0;                            ///< from this one
  std::uint64_t last_ = 0;                             ///< up to, but not including, this one
  std::uint64_t dropped_ = 0;                          ///< those that found no room
  std::array<double, kKeys> hammer_kg_{};              ///< the hammers' masses; 0: it is not heard
  std::array<int, ControlSpec::kMaxPedals> pedal_{};   ///< which of the case's pedals each one is
  std::array<double, ControlSpec::kMaxPedals> was_{};  ///< where they were a block ago, 0 (up) to 1
  double ticks_per_s_ = 0.0, travel_m_ = 0.0, fastest_mps_ = 0.0;  ///< a landing pedal's speed
  bool sounds_ = false;                                            ///< there is a case
  bool keys_ = false, pedals_ = false;                             ///< whether these knock
};

}  // namespace bdsm
