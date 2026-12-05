#pragma once
// StubPiano: the engine behind PM Piano until the piano assembly replaces it (spec map I1).
//
// It is a routing check, not an instrument: a quiet sine per sounding key (no physics), so a
// host shows that MIDI, buses, parameters and state reach the engine.
//   - Keys 21-108 (A0-C8), equal temperament at A4 = 440 Hz; other notes are ignored, and so
//     are keys at or above 0.45 fs. Omni: every channel plays the same 88 keys.
//   - Note on: the key ramps linearly to kPeakLevel x velocity / 127 in kAttackS, from where
//     it is (a restrike keeps its phase). Note off, or note on with velocity 0: a linear
//     release to silence in kReleaseS, deferred while the sustain pedal is down.
//   - CC64 >= 64 holds released keys; CC64 < 64 and CC121 release them. CC123 releases every
//     key; CC120 silences every key at once.
//   - output_gain_db scales the sum; sidechain_monitor adds the sidechain input to the output
//     (the B28 routing check: the plugin does no DSP itself). Both follow a one-pole smoother
//     with time constant kSmoothingS (Tier A) from the sample their change takes effect at;
//     a change before the first sample after prepare() or reset() applies without a ramp.
//     The other parameters are stored only.
//   - The keys are mono: both outputs carry their sum, plus the sidechain channel of their side.
// Everything runs per sample, so a block split anywhere gives the same output, bit for bit.

#include <array>

#include "pm/config.hpp"
#include "pm/engine/engine.hpp"
#include "pm/engine/piano_params.hpp"

namespace pm::engine {

class StubPiano final : public Engine {
 public:
  static constexpr int kLowestKey = 21;    ///< A0
  static constexpr int kHighestKey = 108;  ///< C8
  static constexpr int kKeys = kHighestKey - kLowestKey + 1;
  static constexpr double kPeakLevel = 0.05;  ///< per key at velocity 127 and 0 dB: -26 dBFS
  static constexpr double kAttackS = 0.005;
  static constexpr double kReleaseS = 0.050;
  static constexpr double kSmoothingS = 0.010;

  StubPiano() noexcept : Engine(piano::kParams) {}

  /// Keys whose envelope is not silent.
  [[nodiscard]] int sounding_keys() const noexcept;
  [[nodiscard]] bool sustain_down() const noexcept { return sustain_; }

 protected:  // Engine's hooks, as Engine declares them (the class is final)
  Status on_prepare(double sample_rate_hz, int max_block) noexcept override;
  void on_reset() noexcept PM_NONBLOCKING override;
  void on_midi(const MidiMessage& m) noexcept PM_NONBLOCKING override;
  void on_param(int index, float value) noexcept PM_NONBLOCKING override;
  void render(const float* in_l, const float* in_r, float* out_l, float* out_r,
              int n) noexcept PM_NONBLOCKING override;

 private:
  struct Key {
    double c = 1.0;  ///< phasor: cos and sin of the phase
    double s = 0.0;
    double env = 0.0;        ///< amplitude
    double target = 0.0;     ///< where the ramp ends
    double step = 0.0;       ///< per-sample ramp increment (0: not ramping)
    bool held = false;       ///< the key is down
    bool sustained = false;  ///< released while the sustain pedal was down
    bool sounding = false;
  };

  void note_on(int key, int velocity) noexcept PM_NONBLOCKING;
  void note_off(int key) noexcept PM_NONBLOCKING;
  void release(Key& k) const noexcept PM_NONBLOCKING;
  void release_unheld() noexcept PM_NONBLOCKING;

  std::array<Key, kKeys> keys_{};
  std::array<double, kKeys> rot_c_{};  ///< cos and sin of each key's phase increment
  std::array<double, kKeys> rot_s_{};
  std::array<bool, kKeys> audible_{};  ///< below 0.45 fs at this rate
  double attack_samples_ = 1.0;
  double release_samples_ = 1.0;
  double smooth_ = 1.0;  ///< one-pole coefficient per sample
  double gain_ = 1.0;
  double gain_target_ = 1.0;
  double monitor_ = 0.0;
  double monitor_target_ = 0.0;
  bool sustain_ = false;
  bool fresh_ = true;  ///< nothing rendered since prepare or reset: parameters apply without a ramp
};

}  // namespace pm::engine
