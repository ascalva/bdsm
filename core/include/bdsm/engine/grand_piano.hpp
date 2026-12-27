#pragma once
// -- Engine / GrandPiano: the whole piano, as a front end plays it ------------------------------------------
// OBJECT:    GrandPiano, the instrument BDSM Piano is made for: the piano of 88 keys on one of two
//            soundboards (assemblies/piano.hpp) behind the facade. It builds the piano for the host's sample
//            rate, hands it the MIDI messages and the samples to play, shares its steps among an executor's
//            threads, and mixes what the microphones hear of the board, of the board's high band and of the
//            case, at levels that a host may move while it plays.
// INVARIANT: with every level at its default the output has the bits of Piano::process() on the same
//            messages; it depends on absolute sample positions alone, never on the host's blocks or on the
//            number of threads; a level glides and never jumps while the piano plays; the piano is built in
//            prepare() only, and a prepare() at the rate it has, for the same board and for dampers as
//            strong, keeps it; what the audio thread calls allocates nothing.
// ENFORCED:  test: test_grand_piano.cpp ("GrandPiano: the piano's own samples", "... whatever the blocks",
//            "... a level glides", "... kept at the same rate, built anew at another", "... built for the
//            dampers it is to have", "... on a pool's threads", "... asleep it wakes nobody", "T5
//            GrandPiano ..." for the allocations);
//            test_grand_piano_live.cpp (the same on the live board, with a second group of threads); static:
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
//                            has if that is the piano for it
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
// then takes 11 us on one thread, whether every string rings under the pedal or has its damper on it, and 27
// in the first 128 samples after ten hard blows; on four threads 4 and 9 (piano.hpp, "In blocks"). At 48 kHz
// there are 20.8.
//
// Building. A prepare() at a new rate makes the piano anew: every string's modes, the coupling matrices, the
// tables of the board and of the strings in blocks. That took 0.7 s at 44.1 to 96 kHz on an M2 Pro
// (2026-12-26), on the thread that prepares. It is not done in the background: a render would have to wait
// for it, a performance would lose its first notes, and the same events would no longer give the same
// samples. The memory, 67 MB, is on the heap, held by the instrument and freed when the next one is built or
// the instrument goes.
//
// On the simplified board the dampers' strength is built in. A string under its resting damper goes by the
// partials that the two have together, which are found for one strength (PianoSpec::own_partials_strength).
// Which one that is the front end says before it prepares (use_dampers): the project's. Under any other, as
// when a player turns the parameter, the dampers are computed: the same sound to its last digits, for three
// times the work at each such string.
//
// Which piano. By default the engine's grand of 211 cm on the simplified soundboard (default_piano_spec). A
// test may give another description, such as a piano of a few keys, which costs a fraction.
//
// The live soundboard (ADR-0012). Given the table of one (use_live_board), the next prepare() builds the same
// strings, hammers and case on it: a board with every mode of the computed one below 10 kHz, 1,972 for the
// Steinway B's, and for each key a few that stand for what lies above. It is the same instrument to the host,
// with four differences.
//
// - *It takes a second group of threads* (engine.hpp, "The second group of threads"). How the board's modes
//   will move is worked out some blocks of four samples ahead, kBlocksAhead, by kThreadsAhead workers, while
//   the first group shares the strings. The look-ahead is a part of the piano's bits and always the same; how
//   many workers come is not.
// - *It costs more.* On an M2 Pro, us a sample at 48 kHz, of which there are 21: some 60 to 100 on one
//   thread, 12 to 18 on four with three ahead.
// - *It has no high band of its own kind.* The network that the simplified board has above its modes is left
//   out, and high_band_level_db with it.
// - *Its dampers are computed.* On the simplified board a string under its resting damper goes by the
//   partials that the two have together ("Building", above), which is a third of the work. But when a pedal
//   goes down all those strings change over at once, in the very buffers in which the dampers move. So most
//   buffers are cheaper and the longest is dearer, and it is the longest that has to be in time. On an M2
//   Pro, four threads and three ahead, buffers of 128, a new pedal with a chord every 0.6 s (2026-12-26):
//   nine buffers in ten took 59 % of their time or less instead of 75, and the longest 99 instead of 86; with
//   the movable microphones 104 instead of 92, too late.
//
// It takes a second and a half to build and holds 99 MB, 286 with the movable microphones (below).
//
// The table is read in prepare() and no longer needed after it. Its microphones are its own, and so is how
// loud it is there: the board computed for the Steinway B, with its crown and the strings' steel, is 3.8 LU
// under the simplified one in a dense performance and 2.9 LU in a sparse one (the first 20 s of T19's two,
// 2026-12-27). kLiveLevel takes the mean of the two away, so that a change of the board is no change of
// loudness. The loudest sample of the dense one is then 0.76, below the limiter's knee.
//
// Movable microphones (ADR-0007). Given their two files as well (use_microphones), a piano on the live board
// is heard by four microphones that stand anywhere around it, instead of the board's own two. Everything
// about them is a part of its own, GrandMicrophones: the filters, the travel times, the knocks of the case at
// each place, the desk. What this file does is to hand it the parameters, the ticks and the blocks, and to
// put the output's gain and the sidechain behind it:
//
//   out_j[i] = g[i] ( G s_j[i] + m[i] side_j[i] )       s the desk's sum [Pa], with c p_c in it
//
// Four further outputs (engine.hpp) have the microphones before the mix, for a host that mixes by itself
// (mic_rig.hpp): G times what goes there, and neither the output's gain nor the sidechain. With the built-in
// microphones of either board they are silent.
//
// Where the microphones stand and what they are is the project's (set_mic_rig), and may change while notes
// ring; threads of the front end then make the new filters (microphones()->work()). After each prepare() the
// front end calls microphones()->settle(), which makes at once what is missing, so that a render has the
// right microphones from its first sample on. A sound is 1.7 ms late at the least, the way of 57 cm.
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
// Not yet here: a change of the board while notes ring (ADR-0012 8, ADR-0014 4.3): now it ends them.

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <utility>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/mic_rig.hpp"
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
  /// The piano on the live soundboard.
  using LivePiano = Piano<double, LiveBodyAhead>;

  /// The time constant of every level's smoothing [s].
  static constexpr double kSmoothingS = 0.010;
  /// Workers that the live board's passes are worth: with three they keep ahead of the strings, and a
  /// performance core of an M2 Pro stays the host's.
  static constexpr int kThreadsAhead = 3;
  /// The most that may share them.
  static constexpr int kMostThreadsAhead = 7;
  /// How many blocks of four samples ahead they are: what three workers need (with four, one would do).
  static constexpr int kBlocksAhead = 2;
  /// The first group's threads with which a piano on the live board still keeps up (the overview): it takes
  /// 58 to 67 % of a buffer's time on four, 73 on three, and on two it would take more than there is.
  static constexpr int kThreadsNeeded = 3;
  /// The live board's level over the simplified one's, a factor on the pressure (the overview): 3.3 dB.
  static constexpr double kLiveLevel = 1.47;
  /// The same for the movable microphones as a new project has them: 8 dB less, since they stand closer.
  static constexpr double kMicsLevel = 0.40;
  /// How much louder than at the board's own microphones a piano may be heard with movable ones [dB]: 24 for
  /// a desk's level turned up all the way, 20 for a place close to the strings. Its sleep comes later by
  /// that.
  static constexpr double kMicsCloserDb = 44.0;

  /// No piano yet, the parameters at their defaults, no executor. `spec_of` describes the piano that
  /// prepare() builds; of its description the gains, the bound of its sleep and the number of threads are
  /// set here (the overview).
  explicit GrandPiano(SpecOf spec_of = &standard_piano) noexcept
      : Engine(piano::kParams), spec_of_(spec_of) {}

  /// Off the audio thread, before a prepare(): from that one on the piano stands on the live soundboard whose
  /// table is in `file`, the bytes of a table's file (tables/mode_table.hpp); on the simplified one again if
  /// `file` is empty. The bytes stay where they are until the next call or the end of the engine. A table
  /// that is none, or none of a live board for this piano, makes that prepare() refuse (invalid_argument).
  void use_live_board(std::span<const std::byte> file) noexcept;
  /// Off the audio thread, before a prepare(): from that one on, if it builds a piano on the live board, the
  /// movable microphones hear it whose two files are given (mic_builder.hpp: the board's, the air's); its own
  /// two again if both are empty. The bytes stay where they are until the next call or the end of the engine.
  /// Files that don't belong to the live board's table (GrandMicrophones::misfit) make that prepare() refuse
  /// (invalid_argument).
  void use_microphones(std::span<const std::byte> board, std::span<const std::byte> air) noexcept;
  /// Off the audio thread, before a prepare(): from that one on the piano is one that is built for dampers of
  /// this strength, a value of the parameter damper_strength_scale; at first 1. It changes how much work the
  /// piano has and nothing that one hears: how strong the dampers are the parameter says (the overview's
  /// "Building"). If the piano there is was built for another strength, that prepare() builds it anew.
  void use_dampers(float strength_scale) noexcept;
  /// Where the microphones stand and what they are, from now on and through every later prepare(). Off the
  /// audio thread, one thread at a time, and not during a prepare(). If there are microphones, tell those who
  /// call their work().
  void set_mic_rig(const MicRig& rig) noexcept;
  /// What was set last; the usual rig at first.
  [[nodiscard]] const MicRig& mic_rig() const noexcept { return rig_; }
  /// The microphones that hear the piano, for the front end's helpers and its picture; null where there are
  /// none. Another object, or none, after each prepare(): no helper may be in it meanwhile.
  [[nodiscard]] GrandMicrophones* microphones() noexcept { return mics_.get(); }
  /// The piano there is stands on a live board.
  [[nodiscard]] bool on_live_board() const noexcept { return live_ != nullptr; }
  /// kThreadsAhead for a piano on the live board, 0 for one on the simplified one.
  [[nodiscard]] int threads_ahead() const noexcept override { return table_.empty() ? 0 : kThreadsAhead; }
  /// kThreadsNeeded for a piano on the live board; on the simplified one a thread alone keeps up.
  [[nodiscard]] int threads_needed() const noexcept override { return table_.empty() ? 1 : kThreadsNeeded; }

  /// Off the audio thread, right after prepare(rate, max_block, &executor): the piano's steps are shared
  /// among that executor's threads from the next process() on, waiting as Wait says. Refused, nothing
  /// changing: before a prepare() with an executor (not_ready), with another one than prepare() was given
  /// (invalid_argument), or as Piano::bind_executor refuses.
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& threads) noexcept {
    if (!has_piano() || executor() == nullptr) return Status::not_ready;
    if (&threads != executor()) return Status::invalid_argument;
    return with_piano([&](auto& piano) { return piano.template bind_executor<Wait>(threads); });
  }
  /// The same for the second group's executor, prepare()'s `ahead`: the live board's passes go to its
  /// workers. not_ready also for a piano on the simplified board, which has none.
  template <rt::WaitPolicy Wait>
  Status bind_ahead(rt::Executor& threads) noexcept {
    if (live_ == nullptr || ahead() == nullptr) return Status::not_ready;
    if (&threads != ahead()) return Status::invalid_argument;
    const Status s = live_->bind_board_executor<Wait>(threads);
    ahead_bound_ = s == Status::ok;
    if (ahead_bound_ && mics_ != nullptr) return mics_->share_threads();
    return s;
  }

  /// The piano it plays, for tests and reports; null before the first prepare() that built one, and while it
  /// plays the one on the live board.
  [[nodiscard]] const Piano<sample_t>* piano() const noexcept { return piano_.get(); }
  /// That one; null where there is none.
  [[nodiscard]] const LivePiano* live_piano() const noexcept { return live_.get(); }

  /// On the audio thread, between two calls of process(): what each partial of key `key` (0 for A0) holds
  /// [J], as Piano::partial_energies() has it, for a picture. While there is no piano, or while it sleeps, 0
  /// and nothing but zeros.
  int partial_energies(int key, std::span<double> to) const noexcept BDSM_NONBLOCKING;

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
  /// The live board's passes go to the second executor's threads.
  [[nodiscard]] bool has_work_ahead() const noexcept BDSM_NONBLOCKING override { return ahead_bound_; }
  /// All of them, or none of its workers while the piano sleeps and its microphones have rung out.
  [[nodiscard]] int on_block_participants_ahead(int cap) noexcept BDSM_NONBLOCKING override;
  /// The microphones' tick (GrandMicrophones::tick).
  void on_control_tick() noexcept BDSM_NONBLOCKING override {
    if (mics_ != nullptr) mics_->tick();
  }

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
  /// none). What a failure leaves behind is not ready(): on_prepare() throws it away.
  Status build(double sample_rate_hz, int threads) noexcept;
  /// The piano of `spec` and `strings` on the live board of table_, in arena_.
  Status build_live(PianoSpec& spec, const PianoStringTable& strings) noexcept;
  /// One of the two is there.
  [[nodiscard]] bool has_piano() const noexcept BDSM_NONBLOCKING {
    return piano_ != nullptr || live_ != nullptr;
  }
  /// f(the piano), whichever of the two there is; there is one.
  template <class F>
  auto with_piano(F&& f) noexcept {
    return live_ != nullptr ? std::forward<F>(f)(*live_) : std::forward<F>(f)(*piano_);
  }
  /// The same, to look at only.
  template <class F>
  auto with_piano(F&& f) const noexcept {
    return live_ != nullptr ? std::forward<F>(f)(std::as_const(*live_))
                            : std::forward<F>(f)(std::as_const(*piano_));
  }
  /// Every level at its target, without a glide.
  void settle_levels() noexcept BDSM_NONBLOCKING;
  /// Entry `entry` of the microphones' (piano_params.hpp), counted from the first one's level.
  void set_microphone(int entry, double v) noexcept BDSM_NONBLOCKING;
  /// The half pedal as the two parameters ask, kept inside the pedal's travel (the overview), to the piano.
  void give_half_pedal() noexcept BDSM_NONBLOCKING;
  /// The stretch's stems, the sidechain and the levels, into the outputs (the overview's "The mix").
  void mix(const float* in_l, const float* in_r, float* out_l, float* out_r, int n) noexcept BDSM_NONBLOCKING;
  /// The same with the movable microphones in the place of the board's stems (the overview).
  void mix_microphones(const float* in_l, const float* in_r, float* out_l, float* out_r,
                       int n) noexcept BDSM_NONBLOCKING;
  /// The next prepare() builds a piano with movable microphones.
  [[nodiscard]] bool wants_microphones() const noexcept { return !table_.empty() && !mic_board_.empty(); }

  SpecOf spec_of_;           ///< what to build
  Level gain_;               ///< output_gain_db, as a factor: g
  Level high_band_;          ///< high_band_level_db: h
  Level knocks_;             ///< case_noise_level_db: c
  Level monitor_{0.0, 0.0};  ///< sidechain_monitor, 0 or 1: m
  double smooth_ = 1.0;      ///< the part of the way a level covers in a sample
  ControlParams controls_;   ///< touch, dampers' times and sostenuto as the last event left them
  LiftCurve half_pedal_;     ///< and the half pedal, as the two parameters say it
  bool fresh_ = true;        ///< nothing rendered since prepare() or reset(): levels move at once
  double full_scale_ = 0.0;  ///< full scale per pascal at the microphones, the board's level in it: G
  Stems stems_;              ///< the present stretch's

  std::span<const std::byte> table_;                ///< use_live_board()'s file; empty: the simplified board
  std::span<const std::byte> mic_board_, mic_air_;  ///< use_microphones()'s files; empty: none
  MicRig rig_ = usual_rig();                        ///< where they stand, and what they are
  double dampers_ = 1.0;      ///< use_dampers()'s strength, as on_param() would give it to the piano
  bool other_board_ = false;  ///< another board than the present piano's, or other microphones
  bool new_block_ = false;    ///< the microphones have not been told of this block yet
  bool ahead_bound_ = false;  ///< the live board's passes are bound to ahead()

  // The piano stands on the arena, so it is declared after it and goes first. Its destructor waits until no
  // worker is inside a job of it. At most one of the two is there.
  std::unique_ptr<HeapArena> arena_;        ///< the piano's memory
  std::unique_ptr<Piano<sample_t>> piano_;  ///< the piano on the simplified board; null: none was built
  std::unique_ptr<LivePiano> live_;         ///< the piano on the live one; null likewise
  std::unique_ptr<GrandMicrophones> mics_;  ///< its movable microphones, which let go of it first; or null
};

}  // namespace bdsm::engine
