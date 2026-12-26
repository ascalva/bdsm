#pragma once
// -- Engine / StubPiano: a quiet sine per key, what BDSM Piano plays until it takes the piano (step A9) -----
// OBJECT:    StubPiano, an instrument without physics: 88 keys, each a sine with a linear envelope, their
//            sum with an output gain and the sidechain monitor; rendered serially, or as a job whose units
//            are runs of neighbouring keys (KeyRun), shared among an executor's participants.
// INVARIANT: the job's output is the serial render's, bit for bit, at every number of participants and
//            whoever runs which unit; a unit writes its own keys and its own rows only; everything runs per
//            sample, so a block split anywhere gives the same output, bit for bit; nothing allocates (the
//            job's memory is inside the object).
// ENFORCED:  test: test_engine.cpp ("StubPiano ..." the keys; "B24 ..." the splits; "StubPiano: the job ..."
//            on the calling thread, and who may bind it), test_engine_jobs.cpp (the serial render's bits on
//            the real-time and the offline pool at every count, block size and split); the mutant W13, the
//            keys mixed in the order their units finished (scripts/mutants); static: BDSM_NONBLOCKING, by
//            -Wfunction-effects (an error in CI's builds); and at run time RealtimeSanitizer, in CI's rtsan
//            jobs.
// SEE:       engine.hpp (the facade, and how a block gets its threads); rt/job.hpp (JobPlan, the job's
//            protocol); piano_params.hpp (the parameters); grand_piano.hpp (the piano whose place it holds);
//            ADR-0003 5.5 (threads on demand).
//
// It is a routing check, not an instrument: it lets a host show that MIDI, buses, parameters, state and
// threads reach the engine.
//   - Keys 21-108 (A0-C8), equal temperament at A4 = 440 Hz; other notes are ignored, and so are keys at or
//     above 0.45 fs. Omni: every channel plays the same 88 keys.
//   - Note on: the key ramps linearly to kPeakLevel x velocity / 127 in kAttackS, from where it is (a
//     restrike keeps its phase). Note off, or note on with velocity 0: a linear release to silence in
//     kReleaseS, deferred while the sustain pedal is down.
//   - CC64 >= 64 holds released keys; CC64 < 64 and CC121 release them. CC123 releases every key; CC120
//     silences every key at once.
//   - sidechain_monitor adds the sidechain input to the keys' sum (the plugin does no DSP itself, so this
//     shows that the bus arrives), and output_gain_db scales both. Each follows a one-pole smoother with time
//     constant kSmoothingS from the sample its change takes effect at; a change before the first sample after
//     prepare() or reset() applies without a ramp. The other parameters are stored only.
//   - The keys are mono: both outputs carry their sum, plus the sidechain channel of their side.
//
// The sum. Key k turns a phasor (c, s) by its phase increment each sample, kept at length 1 by one Newton
// step, and scales it by its envelope. The keys' sum at sample i is a chain in key order, one fmadd per key:
//
//   sum[i] = 0;   for k = 0 .. 87, if it sounds:   sum[i] = fmadd(env_k[i], s_k[i], sum[i])
//
// The job. The keys do not hear each other, so any thread may play any of them; only the chain has an order.
// So the work is split in two:
//
//   a unit (one KeyRun, any participant)    plays its kKeysPerUnit keys for the sub-block, and writes each
//                                           one's env_k[i] and s_k[i] into rows of its own
//   the mix (the audio thread, at the end)  folds the rows into the sum, unit by unit, key by key: the chain
//                                           above, in its order
//
// Every multiplication and rounding is then the serial render's, on the same operands in the same order,
// whoever played the key and whenever: the bits are the same by construction. After the sum the two paths
// are one: the gain and the monitor, on the audio thread. The serial render stays beside the job as its
// reference, and is what runs without an executor, before bind_executor(), or if a job is refused.
//
// How many threads. All 88 keys take 0.33 us per sample on an M2 Pro (kKeyCostS), 1.6% of a sample's time at
// 48 kHz, so threads on demand give the stub one participant at any rate below 710 kHz; a job runs on more
// only where the front end sets an exact count, as tests of the pools do. The prediction's two constants are
// placeholders: the piano brings a calibrated model.
//
// Not here: a piano (the assemblies in bdsm/assemblies); the pools (pools/).

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm::engine {

/// The stub instrument (the overview). Engine's life cycle and threads; with an executor, its jobs' units
/// also run on the executor's workers, inside process().
class StubPiano final : public Engine {
 public:
  static constexpr int kLowestKey = 21;                       ///< A0, as a MIDI note
  static constexpr int kHighestKey = 108;                     ///< C8
  static constexpr int kKeys = kHighestKey - kLowestKey + 1;  ///< 88
  static constexpr double kPeakLevel = 0.05;                  ///< per key at velocity 127, 0 dB: -26 dBFS
  static constexpr double kAttackS = 0.005;                   ///< the ramp from silence to the peak [s]
  static constexpr double kReleaseS = 0.050;                  ///< the ramp back to silence [s]
  static constexpr double kSmoothingS = 0.010;                ///< the gain's and the monitor's smoother [s]
  static constexpr int kKeysPerUnit = 4;                      ///< a job's unit: this many neighbours
  static constexpr int kUnits = (kKeys + kKeysPerUnit - 1) / kKeysPerUnit;  ///< the units of a job: 22
  /// One key's sample on one thread [s]: 3.8 ns on an M2 Pro (BM_EngineStub at 10 and at 88 keys).
  static constexpr double kKeyCostS = 4e-9;
  /// The part of a sample's time one participant should take at most before the block gets another.
  static constexpr double kTargetShare = 0.25;

  /// The keys silent, the parameters at their defaults, no executor.
  StubPiano() noexcept : Engine(piano::kParams) {}

  /// Off the audio thread, right after prepare(rate, max_block, &executor): binds the job to that executor,
  /// whose wait policy is Wait; from the next process() on the keys are played by its participants. Refused,
  /// nothing changing: before a prepare() with an executor (not_ready), with another executor than prepare()
  /// sized the job for (invalid_argument), or JobPlan::bind's own refusals.
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& executor) noexcept {
    if (!plan_.ready()) return Status::not_ready;
    return &executor == this->executor() ? plan_.bind<Wait>(executor) : Status::invalid_argument;
  }

  /// Keys whose envelope is not silent.
  [[nodiscard]] int sounding_keys() const noexcept BDSM_NONBLOCKING;
  /// The sustain pedal is down.
  [[nodiscard]] bool sustain_down() const noexcept { return sustain_; }

 protected:  // Engine's hooks, as Engine declares them (the class is final)
  Status on_prepare(double sample_rate_hz, int max_block) noexcept override;
  void on_reset() noexcept BDSM_NONBLOCKING override;
  void on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING override;
  void on_param(int index, float value) noexcept BDSM_NONBLOCKING override;
  void render(const float* in_l, const float* in_r, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override;
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override { return plan_.bound(); }
  /// The sounding keys' cost against kTargetShare of the period (the overview).
  [[nodiscard]] int on_block_participants(int cap) noexcept BDSM_NONBLOCKING override;

 private:
  /// One key: a phasor and a linear envelope.
  struct Key {
    double c = 1.0;          ///< the phasor: the cosine of the phase
    double s = 0.0;          ///< and its sine, what is heard
    double env = 0.0;        ///< the envelope: the sine's amplitude
    double target = 0.0;     ///< where the ramp ends
    double step = 0.0;       ///< the ramp's increment per sample (0: not ramping)
    bool held = false;       ///< the key is down
    bool sustained = false;  ///< released while the sustain pedal was down
    bool sounding = false;   ///< not silent
  };
  using Row = std::array<double, kControlPeriod>;  ///< a value per sample of a sub-block
  /// A unit of the job: a run of neighbouring keys, and what they played in the sub-block, two rows per key.
  /// Written by whoever plays it, read by the mix, on granules of its own.
  struct alignas(rt::kSharingGranule) KeyRun {
    StubPiano* piano = nullptr;                ///< whose keys
    std::size_t first = 0;                     ///< the first one's index in keys_
    std::size_t count = 0;                     ///< how many, at most kKeysPerUnit
    std::array<bool, kKeysPerUnit> sounded{};  ///< key first + j sounded: its rows are to be mixed
    std::array<Row, kKeysPerUnit> env{};       ///< its envelope
    std::array<Row, kKeysPerUnit> s{};         ///< its sine
  };
  /// The job's memory: the runs, and a plan of kUnits units for the most participants a plan may have.
  static constexpr std::size_t kJobBytes =
      Arena::bytes_for<KeyRun>(kUnits) +
      rt::JobPlan::required_bytes(
          rt::JobPlan::Shape{.subblocks = kUnits, .max_participants = rt::JobPlan::kMaxParticipants});

  /// Key `note` (a MIDI note) is struck at `velocity`, 1-127; ignored off the keyboard, and at or above
  /// 0.45 fs.
  void note_on(int note, int velocity) noexcept BDSM_NONBLOCKING;
  /// It is let go.
  void note_off(int note) noexcept BDSM_NONBLOCKING;
  /// The key's release to silence starts.
  void release(Key& k) const noexcept BDSM_NONBLOCKING;
  /// The pedal went up: every key it alone was holding is released.
  void release_unheld() noexcept BDSM_NONBLOCKING;

  /// The serial render: every sounding key, in key order, played for `len` samples and added to `sum`.
  void play_keys(Row& sum, std::size_t len) noexcept BDSM_NONBLOCKING;
  /// Builds the job for executor(), or drops it (null). Refused as JobPlan::init refuses it: an executor of
  /// more participants than a plan may have.
  Status build_job() noexcept;
  /// The sub-block's n samples as a job, the keys' sum in job_sum_. False: refused, and nothing ran.
  bool run_job(int n) noexcept BDSM_NONBLOCKING;
  /// A unit: the KeyRun at `ctx` plays its keys for n samples (rt::SubBlockFn).
  static void play_run(void* ctx, int n, int participant) noexcept BDSM_NONBLOCKING;
  /// Its mix, on the audio thread, the units in key order: its rows folded into job_sum_ (rt::SubBlockFn).
  static void mix_run(void* ctx, int n, int participant) noexcept BDSM_NONBLOCKING;

  std::array<Key, kKeys> keys_{};      ///< the keys, by index (note - kLowestKey)
  std::array<double, kKeys> rot_c_{};  ///< the cosine of each key's phase increment
  std::array<double, kKeys> rot_s_{};  ///< and the sine
  std::array<bool, kKeys> audible_{};  ///< below 0.45 fs at this rate
  double attack_samples_ = 1.0;        ///< kAttackS in samples, at least 1
  double release_samples_ = 1.0;       ///< kReleaseS in samples, at least 1
  double smooth_ = 1.0;                ///< the smoothers' coefficient per sample
  double gain_ = 1.0;                  ///< the output gain now
  double gain_target_ = 1.0;           ///< where it is going
  double monitor_ = 0.0;               ///< the sidechain's level now
  double monitor_target_ = 0.0;        ///< where it is going: 0 or 1
  bool sustain_ = false;               ///< sustain_down()
  bool fresh_ = true;  ///< nothing rendered since prepare or reset: parameters apply without a ramp

  // The job (the overview). The plan is declared last, so that its destructor runs first: it waits until no
  // worker is still inside the job function, which reads the plan's words in job_arena_.
  Row job_sum_{};                     ///< the mix's sum, for render() to take
  StaticArena<kJobBytes> job_arena_;  ///< the runs' rows and the plan's words
  std::span<KeyRun> runs_;            ///< the units, in key order; empty without an executor
  rt::JobPlan plan_;                  ///< the job
};

}  // namespace bdsm::engine
