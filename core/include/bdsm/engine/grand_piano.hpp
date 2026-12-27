#pragma once
// -- Engine / GrandPiano: the whole piano, as a front end plays it ------------------------------------------
// OBJECT:    GrandPiano, the instrument BDSM Piano is made for: the piano of 88 keys on one soundboard
//            (assemblies/piano.hpp) behind the facade. It builds the piano for the host's sample rate, hands
//            it the MIDI messages and the samples to play, shares its steps among an executor's threads, and
//            mixes what the microphones hear of the board, of the board's high band and of the case, at
//            levels that a host may move while it plays.
// INVARIANT: with every level at its default the output has the bits of Piano::process() on the same
//            messages; it depends on absolute sample positions alone, never on the host's blocks or on the
//            number of threads; a level glides and never jumps while the piano plays; the piano is built in
//            prepare() only, and a prepare() at the rate it has keeps it; what the audio thread calls
//            allocates nothing.
// ENFORCED:  test: test_grand_piano.cpp ("GrandPiano: the piano's own samples", "... whatever the blocks",
//            "... a level glides", "... kept at the same rate, built anew at another", "... on a pool's
//            threads", "... asleep it wakes nobody", "T5 GrandPiano ..." for the allocations); static:
//            BDSM_NONBLOCKING, by -Wfunction-effects (an error in CI's builds); and at run time
//            RealtimeSanitizer, in CI's rtsan jobs.
// SEE:       engine.hpp (the facade: events, ticks, the block's threads); assemblies/piano.hpp (the
//            instrument, its jobs and its sleep); piano_params.hpp (the parameters); stub_piano.hpp (a
//            sine per key: the small instrument of the facade's and the pools' tests); ADR-0002's step A9.
//
// The piano brings everything that makes it a piano. It decodes its own MIDI, keeps its own control ticks,
// and knows what a pedal does to a damper. What is left for this file is to meet the host:
//
//   the facade calls         and this instrument
//   on_prepare(rate)         lets go of the last threads; builds the piano for the rate, or keeps the one it
//                            has if the rate is the same
//   on_param(a level)        gives the level a new target
//   on_param(anything else)  hands the number to the piano: what a key, a hammer, a damper or a pedal does
//   on_midi(message)         hands it on at once: Piano::process() with one message and no samples
//   render(n samples)        Piano::process() with n samples and no message, then the mix
//   on_block_participants    all the threads the front end allows, or one alone while the piano sleeps
//   on_reset()               puts everything to rest, at sample 0
//
// Two clocks that agree. The facade counts samples from its last prepare() or reset(), and so does the
// piano's control layer, whose ticks fall on multiples of kControlPeriod. Both start together, so the
// facade's sub-blocks, which end at every tick, never cut one of the piano's. A message handed over with no
// samples behind it acts at the piano's present sample and leaves a tick that is due there to the next
// samples: the order that the facade promises too.
//
// The mix. The piano can record what it adds up (PianoTelemetry): for each microphone the pressure from the
// board's modes p_b, from the network that stands for the board above its modes p_f, and from the case p_c,
// which arrives late if the case is farther away, all in pascals. This file takes the three and does the
// last sum itself, so that each has a level of its own. Channel j at sample i is
//
//   out_j[i] = g[i] ( G (p_b + h[i] p_f + c[i] p_c) + m[i] side_j[i] )
//
//   G   (the piano's own)     full scale per pascal at the microphones (PianoSpec::mic_gain_per_pa)
//   g   output_gain_db        the output's level
//   h   high_band_level_db    the high band's
//   c   case_noise_level_db   the case's: keys, hammers and pedals landing
//   m   sidechain_monitor     0 or 1: the sidechain, to hear that it arrives
//
// in double, rounded to float once. With g = h = c = 1 and m = 0 these are the operations of the piano's own
// sum in the same order, hence the same bits.
//
// How a level moves. Each follows its target by one-pole smoothing with time constant kSmoothingS, sample by
// sample from the change's own sample on, so nothing depends on where a block ends. A change that comes
// before the first sample after prepare() or reset() applies at once: nothing sounds that could click.
//
// Levels and sleep. A piano that nobody plays falls asleep once nothing it still holds could be heard
// (piano.hpp, "Sleep"), and it decides that by its gains. A gain that may rise later has to count with its
// largest value there, or turning a knob up would uncover where the sound was cut off. So the piano is built
// with the largest output gain and case level that the parameters allow, and its threshold lies lower by the
// high band's largest boost. Neither number reaches the sound, which is mixed here.
//
// Threads. bind_executor() gives the piano's steps to a pool. A job is at most one sub-block long, and every
// block's number of participants goes to the piano before each. An awake piano costs much the same whatever
// it plays, since its whole board shakes with one string, so every block of it gets all the threads that the
// front end allows; one that sleeps costs nothing and gets one, and nobody is woken for it.
//
// What it costs. The piano goes with its strings in blocks of 16 samples (ADR-0017). On an M2 Pro a sample
// then takes 10 us on one thread while notes ring under the pedal, 24 with all dampers down and some 28 in
// the hardest playing; on four threads 4 to 10 (piano.hpp, "In blocks"). At 48 kHz there are 20.8.
//
// Building. A prepare() at a new rate makes the piano anew: every string's modes, the coupling matrices, the
// tables of the board and of the strings in blocks. That took 0.2 to 0.4 s at 44.1 to 96 kHz on an M2 Pro
// (2026-12-25), on the thread that prepares. It is not done in the background: a render would have to wait
// for it, a performance would lose its first notes, and the same events would no longer give the same
// samples. The memory, one arena of 28 MB and the piano object of 4 MB, is on the heap, held by the
// instrument and freed when the next one is built or the instrument goes.
//
// Which piano. By default the engine's grand of 211 cm on the simplified soundboard (default_piano_spec). A
// test may give another description, such as a piano of a few keys, which costs a fraction.
//
// What a player turns besides the levels: the touch, the dampers' times and strength, the half pedal, the
// sostenuto and the una corda felt. Each is a number of the piano's own (piano.hpp, "What may be turned"),
// and acts from its sample on without a glide: on the next note, the next release, the next control tick. Two
// things are done to it on the way.
//
// - *Digits.* A host's value is a float, and 0.03 as a float is 0.0299999993. The number meant is the decimal
//   one, so every value is taken to six places after the point. At the defaults the piano then has its own
//   numbers, and hence its own bits.
// - *The half pedal's ends.* The dampers rise over `width` of the pedal's travel around `bite`. A rise that
//   began before the travel does would leave them half lifted for ever, so the bite is kept at least half the
//   width away from either end.
//
// Not yet here: the full soundboard and its microphones (ADR-0012, ADR-0007).

#include <array>
#include <memory>

#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm::engine {

/// The piano behind the facade (the overview). Engine's life cycle and threads; with an executor, its jobs
/// also run on the executor's workers, inside process(). A small object: the piano itself is on the heap.
class GrandPiano final : public Engine {
 public:
  /// Describes the piano to build for a sample rate [Hz].
  using SpecOf = PianoSpec (*)(double fs) noexcept;

  /// The time constant of every level's smoothing [s].
  static constexpr double kSmoothingS = 0.010;

  /// No piano yet, the parameters at their defaults, no executor. `spec_of` describes the piano that
  /// prepare() builds; of its description the gains, the bound of its sleep and the number of threads are
  /// set here (the overview).
  explicit GrandPiano(SpecOf spec_of = &standard_piano) noexcept
      : Engine(piano::kParams), spec_of_(spec_of) {}

  /// Off the audio thread, right after prepare(rate, max_block, &executor): the piano's steps are shared
  /// among that executor's threads from the next process() on, waiting as Wait says. Refused, nothing
  /// changing: before a prepare() with an executor (not_ready), with another one than prepare() was given
  /// (invalid_argument), or as Piano::bind_executor refuses.
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& threads) noexcept {
    if (piano_ == nullptr || executor() == nullptr) return Status::not_ready;
    return &threads == executor() ? piano_->bind_executor<Wait>(threads) : Status::invalid_argument;
  }

  /// The piano it plays, for tests and reports; null before the first prepare() that built one.
  [[nodiscard]] const Piano<sample_t>* piano() const noexcept { return piano_.get(); }

  /// default_piano_spec() of the grand of 211 cm: what BDSM Piano plays.
  static PianoSpec standard_piano(double fs) noexcept;

 protected:  // Engine's hooks, as Engine declares them (the class is final)
  /// The piano for this rate: the one that it has, if it fits, or a new one; at rest at sample 0, without an
  /// executor. As Piano::init and Piano::required_bytes refuse; out_of_memory if there is none.
  Status on_prepare(double sample_rate_hz, int max_block) noexcept override;
  /// Everything at rest at sample 0, and every level where its parameter wants it.
  void on_reset() noexcept BDSM_NONBLOCKING override;
  /// A message for the piano, which acts on it at its present sample.
  void on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING override;
  /// A level begins to move to where its parameter wants it; anything else is the piano's, from now on.
  void on_param(int index, float value) noexcept BDSM_NONBLOCKING override;
  /// The next n samples of the piano, at most a sub-block, mixed into both channels (the overview's "The
  /// mix"). in_l, in_r: the sidechain, or null.
  void render(const float* in_l, const float* in_r, float* out_l, float* out_r,
              int n) noexcept BDSM_NONBLOCKING override;
  /// The piano's steps go to an executor's threads.
  [[nodiscard]] bool has_jobs() const noexcept BDSM_NONBLOCKING override;
  /// All of them, or one while the piano sleeps and nothing waits for it (the overview's "Threads").
  [[nodiscard]] int on_block_participants(int cap) noexcept BDSM_NONBLOCKING override;

 private:
  /// A linear factor on its way to where a parameter wants it.
  struct Level {
    double now = 1.0;     ///< the factor at the last sample
    double target = 1.0;  ///< where it is going
    /// One sample on: `a` of the way that is left. Close to the target it lands there, so that a level that
    /// has settled is exactly what was asked for, and no difference shrinks for ever.
    double step(double a) noexcept BDSM_NONBLOCKING;
  };
  /// What a stretch of samples brought to the microphones [Pa], a row per channel. The piano's output unit
  /// writes it, on whichever thread runs it, so it keeps cache lines of its own.
  struct alignas(rt::kSharingGranule) Stems {
    using Row = std::array<double, kControlPeriod>;  ///< a value per sample of a sub-block
    std::array<Row, 2> board{};                      ///< from the board's modes
    std::array<Row, 2> high_band{};                  ///< from the network above them
    std::array<Row, 2> knocks{};                     ///< from the case
  };

  /// Lets go of the last piano and builds one for this rate, with a job path for `threads` participants (0:
  /// none). On failure there is none.
  Status build(double sample_rate_hz, int threads) noexcept;
  /// Every level at its target, without a glide.
  void settle_levels() noexcept BDSM_NONBLOCKING;
  /// The half pedal as the two parameters ask, kept inside the pedal's travel (the overview), to the piano.
  void give_half_pedal() noexcept BDSM_NONBLOCKING;
  /// The stretch's stems, the sidechain and the levels, into the outputs (the overview's "The mix").
  void mix(const float* in_l, const float* in_r, float* out_l, float* out_r, int n) noexcept BDSM_NONBLOCKING;

  SpecOf spec_of_;           ///< what to build
  Level gain_;               ///< output_gain_db, as a factor: g
  Level high_band_;          ///< high_band_level_db: h
  Level knocks_;             ///< case_noise_level_db: c
  Level monitor_{0.0, 0.0};  ///< sidechain_monitor, 0 or 1: m
  double smooth_ = 1.0;      ///< the part of the way a level covers in a sample
  ControlParams controls_;   ///< touch, dampers' times and sostenuto as the last event left them
  LiftCurve half_pedal_;     ///< and the half pedal, as the two parameters say it
  bool fresh_ = true;        ///< nothing rendered since prepare() or reset(): levels move at once
  Stems stems_;              ///< the present stretch's

  // The piano stands on the arena, so it is declared after it and goes first. Its destructor waits until no
  // worker is inside a job of it.
  std::unique_ptr<HeapArena> arena_;        ///< the piano's memory
  std::unique_ptr<Piano<sample_t>> piano_;  ///< the piano; null: none was built
};

}  // namespace bdsm::engine
