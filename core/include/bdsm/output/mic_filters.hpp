#pragma once
// -- Output / MicFilters: the microphones' sound, from the forces on the bridges ----------------------------
// OBJECT:    MicFilters, what up to eight microphones hear of the soundboard and of the room around it: the
//            forces on the bridges, filtered with one table of responses for each microphone. A table can be
//            changed for another while notes ring, as when somebody moves the microphone.
// INVARIANT: with tables that never change the output is the forces convolved with the tables' responses, to
//            rounding. A new table fades in while the old one fades out, in each layer of blocks from its
//            next block on, with weights that add up to one; no table is written to while anything can read
//            it. The output depends on the forces, the tables and the samples from which they may be heard,
//            bit for bit: not on which thread does which unit, nor into how many units the work is cut, nor
//            on how many samples are taken at a time or how early. Nothing on the audio path allocates, locks
//            or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_mic_filters.cpp's "the sound is the direct convolution's", "a new table fades in,
//            layer by layer", "units in any order, of any length, and blocks of any length give the same
//            bits", "sound may be taken a tick ahead of its forces", "a table is never handed out while
//            something can hear it" and "a microphone goes silent and comes back"; static: BDSM_NONBLOCKING,
//            by -Werror=function-effects in the tests where the compiler has it. How long a unit takes no
//            test can say: bench_microphones.cpp measures it.
// SEE:       ADR-0007 4.4, 5 and 13 (the method, and what one hears of it); mic_plan.hpp (how a response is
//            cut into layers of blocks, and why); real_fft.hpp; gliding_delay.hpp (the way to the
//            microphone); mic_filters.cpp (the work itself).
//
// What comes in, what goes out. put() takes the force at the end of every string on its bridge, up and down
// and across [N], for one sample or for a block of them. take() gives one signal for each microphone, in
// pascal.
//
//   forces at the strings' ends   472   put()
//     -> forces at the points     184   where the board's own model gathers them (four points for an end)
//     -> forces in the patterns   176   the ways in which the bridges move, the slow ones first
//     -> spectra of blocks              one transform for eight patterns
//     -> products with the table        a sum over all patterns, for each microphone
//     -> back into samples              one transform for four microphones
//     -> the way to the microphone      a delay that glides
//   sound at each microphone            take()
//
// Everything up to the spectra is the same for all microphones. So the first costs most, and each further one
// little more than its products.
//
// When things happen. The work is done once a tick, 64 samples at 48 kHz, in a round. Round T has the forces
// up to sample 64 T and makes the sound from there on; what it leaves for later the next rounds add to. A
// round has four steps, each of which needs all of the one before it:
//
//   0   the forces at the strings' ends onto the points and the patterns
//   1   the first layer's transforms, of the block that ends with this tick
//   2   its products with the tables
//   3   the way back, and the sound into the store
//
// A later layer's block takes as many rounds as it is long, beginning with the one after its input is
// complete. It uses the steps of all these rounds: first for the transforms, then for the products, bin after
// bin, then for the way back, and in one of its last steps its sound goes to the store. So the long blocks'
// work is done beside the first layer's, a little in each step, and nobody waits for the longest transform.
//
// Units. A step is cut into units, pieces of work that several threads can do at the same time and in any
// order: each writes what no other one of its step reads or writes. None takes much longer than
// Spec::longest_unit_us. That is for threads that have something more urgent to do, such as the board's next
// samples: they can do a unit in any gap. So a long transform is cut too, and twice. Its passes follow each
// other from step to step, and several units do one pass together. The filters find the cut by themselves
// (Course), from estimates of what everything takes. For the piano's 176 patterns, one microphone that moves
// and units of 5 us it is this:
//
//   layer   block   steps   transforms   products   way back   units in each step
//   0         128       4            1          1          1   12 for the forces, then 11, 5, 1
//   1         256       8            2          3          1   6
//   2        1024      28           12          7          3   8
//   3        8192     224           42         10          8   5
//   round                                                            31, 30, 24 and 20
//
// (The layer's units are there in every step, but not all of them have something to do in each: the longest
// block is done after a third of its rounds, and the rest is time to spare.)
//
// begin() comes before a round, and then all units, step after step; run() does them on one thread. While a
// round is under way put() and take() may be called, but not begin(). Whether the sound that take() needs is
// still being made says needs_round().
//
// Who calls. put(), begin(), take() and what else stands with them under "The audio path" come one at a time,
// never two at once. They need not come from one thread. They may be units of a job themselves, done by
// whoever is free, if each is over, and its thread has said so (release, acquire), before the next one
// begins. "The audio thread" is whoever has that turn.
//
// Tables. A table is one microphone's filter for one place, aim and kind, MicPlan::numbers() of them. Tables
// belong to the filters. A thread that is not the audio thread, the builder, borrows a free one, writes it
// and hands it over:
//
//   free --borrow()--> borrowed --hand_over()--> ready --begin()--> in use --begin()--> free
//                                                (audio thread, from here on)
//
// Each step is one atomic word, so nobody waits for anybody. Of several that are ready for a microphone,
// begin() takes the newest and frees the rest. In use it stays until the last layer has faded to a newer one.
// `from`, the first sample at which it may be heard, makes a render repeatable: there the builder hands over
// each table in time, and the fade begins at a sample that the events alone decide.
//
// The change from one table to the next. Each layer goes over when its next block begins, with two sums for
// the time of the fade, kFade; so a microphone that moves counts as two. The longest layer follows 75 ms
// later. That is no matter: it holds only the low ringing, which hardly changes with the place. A microphone
// that is turned off fades to nothing the same way, and keeps its table.
//
// The way to the microphone. The responses in a table begin with the first sound, not with the force: the
// time in between is a number of its own, hand_over()'s `delay`. If it were in the table, two tables of
// neighboring places would hold the same sound a few samples apart, and the treble would cancel while they
// fade. So they are in step, and the delay behind them glides from the one to the other. The sound leaves
// plan.start() + GlidingDelay::kBehind samples after the force at the earliest: 72 samples, 1.5 ms.
//
// Ahead. The responses begin a whole tick after the force, because a block has to be full before it can be
// worked out. So when round T is done, no force that is still to come can add to what is heard in the tick
// behind its own forces, the samples 64 T to 64 T + 63. A host may take this tick before any force of it is
// there: the board can be a tick late without the microphones being so.
//
// Bits. Every sum has one order: over the points, over the groups of patterns, over the parts, over the
// eight lanes. The units share no sum, so the threads cannot change it. What reaches the store does so layer
// by layer, each in a step of its own.
//
// Not here: how a table is made; the threads (rt/ahead_job.hpp); level, panorama and the mix; the forces
// (the board's assembly).

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/output/gliding_delay.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::output {

/// The microphones' filters (the overview). It owns no memory: the arena and the plan must outlive it. The
/// builder's side is for any thread, one call for a table at a time; the rest is the audio thread's, whoever
/// that is at the time ("Who calls"), and, for the units of a round, its helpers'.
class MicFilters {
 public:
  static constexpr int kMostMics = 8;     ///< microphones, at most
  static constexpr int kMostTables = 64;  ///< tables, at most
  static constexpr int kSteps = 4;        ///< steps of a round
  static constexpr int kNone = -1;        ///< no table
  static constexpr double kFade = 0.02;   ///< how long one table takes to fade into the next [s]

  /// What the filters are made for. Its arrays are read by init() alone; the plan must stay.
  struct Spec {
    const MicPlan* plan = nullptr;  ///< how the responses are cut
    int inputs = 0;                 ///< how many forces put() takes
    int points = 0;                 ///< points on the bridges
    std::span<const int> point;     ///< [inputs][4]: the points that an input pushes, all in one run; empty:
                                    ///< input i is point i
    std::span<const double> point_weight;  ///< [inputs][4]: ... and how much of it each one gets
    std::span<const double> pattern;  ///< [points][plan->layer(0).patterns]: a point's share in each pattern
    std::span<const int> run;      ///< [runs + 1]: the points of run r are run[r] .. run[r + 1] - 1; a run's
                                   ///< patterns move no other points (one bridge, one direction)
    int mics = 1;                  ///< microphones, 1 to kMostMics
    int tables = 4;                ///< tables for all of them together, more than microphones
    int most_delay = 4096;         ///< the longest way behind the filters [samples]
    int most_block = 512;          ///< the most samples from a put() to its take()
    double longest_unit_us = 5.0;  ///< how long a unit may take, on the machine whose times stand in
                                   ///< mic_filters.cpp, while one of the microphones moves [us]
  };

  MicFilters() noexcept = default;
  MicFilters(const MicFilters&) = delete;
  MicFilters& operator=(const MicFilters&) = delete;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// The name of the first part of `s` that init() would refuse; null if there is none: a number out of its
  /// range, an array of the wrong length, a pattern that moves points of two runs, a plan that is not ready.
  [[nodiscard]] static const char* invalid_field(const Spec& s) noexcept;
  /// The bytes of arena that init() takes; 0 for a spec that it would refuse.
  [[nodiscard]] static std::size_t required_bytes(const Spec& s) noexcept;
  /// Makes the filters, silent and with all tables free. invalid_argument for a spec that invalid_field()
  /// finds fault with, out_of_memory for an arena too small. Either leaves them unusable (ready() is false).
  Status init(Arena& arena, const Spec& s) noexcept;
  /// Forgets all sound: as if there had been no force yet, and the next sample were the first. The tables
  /// stay with their microphones, and a fade under way is over. For a host's reset; it writes some 15 MB. Not
  /// during a round.
  void clear() noexcept BDSM_NONBLOCKING;

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// How many microphones there are.
  [[nodiscard]] int mics() const noexcept { return mics_; }
  /// How the tables are cut, once ready().
  [[nodiscard]] const MicPlan& plan() const noexcept { return *plan_; }
  /// The samples of a tick (the overview).
  [[nodiscard]] int tick() const noexcept { return tick_; }

  // =========================================================================================================
  // The builder's side: any thread but the audio thread
  // =========================================================================================================

  /// A free table to write in, or kNone. It stays the caller's until hand_over() or give_back(). There are
  /// always enough if there are four more tables than microphones and one microphone moves at a time.
  [[nodiscard]] int borrow() noexcept;
  /// The numbers of a borrowed table, MicPlan::numbers() of them; what was in it before is still there.
  [[nodiscard]] double* numbers(int table) noexcept {
    return table_.data() + static_cast<std::size_t>(table) * numbers_;
  }
  /// The table is written: microphone `mic` may use it from sample `from` on (counted from the last clear();
  /// 0: at once). `delay`: how many samples later than the table says the sound arrives; it may be negative.
  void hand_over(int table, int mic, double delay, std::int64_t from) noexcept;
  /// The table is not needed after all.
  void give_back(int table) noexcept;

  // =========================================================================================================
  // The audio path: one call at a time, from whatever thread
  // =========================================================================================================

  /// Microphone m on or off: from the next round on it fades to its table, or to nothing. All are on at
  /// first, and silent until their first table comes.
  void set_on(int m, bool on) noexcept BDSM_NONBLOCKING { on_[at(m)] = on; }
  /// How much longer than its table says the sound of microphone m takes [samples], for the player's trim and
  /// for ways that count from the nearest microphone. The sum is held to 0 .. most_delay. From the next round
  /// on.
  void set_offset(int m, double samples) noexcept BDSM_NONBLOCKING { offset_[at(m)] = samples; }
  /// The delay that microphone m's newest table came with [samples].
  [[nodiscard]] double way(int m) const noexcept BDSM_NONBLOCKING { return way_[at(m)]; }
  /// Whether microphone m has a table.
  [[nodiscard]] bool has_table(int m) const noexcept BDSM_NONBLOCKING { return newest_[at(m)] != kNone; }

  /// One sample's forces: x[i] for the inputs [N]. Not when full().
  void put(const double* x) noexcept BDSM_NONBLOCKING;
  /// The forces of the next n samples, input by input: x[i * n + t] for sample t of input i [N]; null: there
  /// are none, which is silence. No more samples than the tick still lacks. This is the order in which the
  /// filters need them, so nobody has to turn them round. Single samples and blocks may follow each other
  /// within a tick, and the sound has the same bits (test_mic_filters.cpp, "forces come one sample at a time
  /// or in blocks").
  void put(const double* x, int n) noexcept BDSM_NONBLOCKING;
  /// A tick's forces are complete: begin() has to come before the next put().
  [[nodiscard]] bool full() const noexcept BDSM_NONBLOCKING { return filled_ == tick_; }
  /// A new round, when full() and all of the round before is done. After it, all its units.
  void begin() noexcept BDSM_NONBLOCKING;

  /// The sound of the next n samples: out[m][i] for microphone m [Pa]. They may reach to the end of the tick
  /// behind the last round's forces ("Ahead" above): after T rounds, all samples before (T + 1) tick() can be
  /// taken, whatever has been put in since. The round under way must be done if needs_round(n).
  void take(double* const* out, int n) noexcept BDSM_NONBLOCKING;
  /// Whether take(n) needs the last round that has begun.
  [[nodiscard]] bool needs_round(int n) const noexcept BDSM_NONBLOCKING {
    return (taken_ + n - 1) / tick_ >= round_;
  }

  // -- The work of a round (the overview) -------------------------------------------------------------------

  /// How many steps a round has, each of which needs all of the one before it: a job's groups, one after the
  /// other.
  [[nodiscard]] static constexpr int groups() noexcept { return kSteps; }
  /// How many units step g has. Units are counted through all steps.
  [[nodiscard]] int units_of(int g) const noexcept BDSM_NONBLOCKING {
    return border_[at(g + 1)] - border_[at(g)];
  }
  /// What unit p takes on average over many rounds [ns], at least 1: on the machine whose times stand in
  /// mic_filters.cpp, with one microphone that moves.
  [[nodiscard]] int cost_of(int p) const noexcept;
  /// What the longest unit takes, by the same estimates [ns]: more than Spec::longest_unit_us only where the
  /// work cannot be cut so finely.
  [[nodiscard]] double longest_unit_ns() const noexcept;
  /// Unit p, when all units of the steps before its own are done.
  void unit(int p) noexcept BDSM_NONBLOCKING;
  /// The whole round, on this thread.
  void run() noexcept BDSM_NONBLOCKING;

 private:
  static constexpr std::size_t kPair = 2 * static_cast<std::size_t>(kMicLanes);  ///< numbers of a group's bin
  static constexpr int kVoices = kMicLanes;                                      ///< voices of one way back

  /// Who may touch a table (the overview).
  enum class Owner : std::int32_t {
    nobody,   ///< free
    builder,  ///< borrowed
    ready,    ///< handed over, not yet seen by the audio thread
    audio     ///< a microphone's newest, or still heard
  };
  /// A table's word, and what hand_over() says about it.
  struct TableState {
    /// Whoever it names may write what stands below, and the numbers.
    std::atomic<Owner> owner{Owner::nobody};
    int mic = 0;             ///< whose it is
    double delay = 0.0;      ///< hand_over()'s
    std::int64_t from = 0;   ///< hand_over()'s
    std::int64_t order = 0;  ///< later ones are greater
    int users = 0;           ///< the audio thread's count: layers that hear it, and newest_
  };
  /// What one layer hears for one microphone: a table, and while it fades a second.
  struct Voice {
    int now = kNone;     ///< the table
    int next = kNone;    ///< the one that fades in; kNone: to silence
    bool fades = false;  ///< there is a next
    int at = 0;          ///< samples of the fade that are over
  };
  /// Some steps of a transform there or back (RealFft) that a unit does in one step of the round.
  struct Stage {
    int first = 0, end = 0;  ///< the transform's steps first .. end - 1
    int cut = 1;             ///< how many units share them
    double ns = 0.0;         ///< what each of these takes
  };
  /// All stages of a transform.
  struct Stages {
    static constexpr int kMost = 12;   ///< RealFft has fewer steps
    int count = 0;                     ///< how many there are
    std::array<Stage, kMost> stage{};  ///< one after the other
    /// The most units that share a stage.
    [[nodiscard]] int most_cut() const noexcept;
    /// What the longest unit takes [ns].
    [[nodiscard]] double longest_ns() const noexcept;
  };
  /// How a later layer's work on one block is spread over the steps of its rounds, and over the units of each
  /// step: first the input's transforms, then the products, then the way back, and in a step that is the
  /// layer's own the sound to the store. What is left of the block's steps passes idly.
  struct Course {
    int units = 0;         ///< of the layer, in every step; 0: there is no such course
    int share = 1;         ///< units that a transform has to itself, neighbors
    int at_once = 1;       ///< transforms that are under way at the same time
    int together = 1;      ///< whole ones that a unit does one after the other in a step
    Stages there, back;    ///< the stages of the input's transforms, and of the way back
    int turning = 0;       ///< steps for the transforms of all groups
    int multiplying = 0;   ///< steps for the products
    int returning = 0;     ///< steps for the way back of all sets of voices
    int adding = 0;        ///< the step in which the sound goes to the store, counted from the block's first
    int pieces = 1;        ///< of each microphone's sound in that step, which the units share
    double mean_ns = 0.0;  ///< what a unit takes on average over all of the block's steps
    double longest_ns = 0.0;  ///< the most that one takes in a step
  };
  /// The first layer's work, which is the same in every round.
  struct First {
    std::array<int, kSteps> units{};       ///< in each step
    std::array<double, kSteps> mean_ns{};  ///< what each of them takes
    double longest_ns = 0.0;               ///< the most that one takes in any step
  };
  /// One layer of blocks, and where its block stands.
  struct Layer {
    const MicLayer* cut = nullptr;  ///< its lengths and bins
    RealFft<double> fft;            ///< transforms of cut->size samples
    int rounds = 1;                 ///< rounds from one block to the next
    Course course;                  ///< who does what when; of a later layer
                    /// The spectra of the last blocks, one for each part that has the bin, as MicPlan::at()
                    /// has a table's
    /// numbers: [bin][slot][group][2][lane].
    std::span<double> past;
    /// [parts + 1]: in a ring of n slots, where the block under way stands; the one before it stands behind
    /// it.
    std::span<int> slot;
    std::span<double> sum;      ///< [set of voices][2][bin][voice]: products, summed over all patterns
    std::span<double> sound;    ///< [set of voices][sample][voice]: the way back
    std::span<double> turning;  ///< [transform at the same time][fft.work()]: what stands between its steps

    std::span<int> border;               ///< where each stretch of bins begins, step by step, unit by unit
    int round = 0;                       ///< which of its rounds this one is
    std::int64_t end = 0;                ///< ticks that had been put in when its input was complete
    std::array<Voice, kMostMics> voice;  ///< for each microphone
  };
  /// Where the block under way has its bins among a layer's spectra: what RealFft asks for.
  struct Place {
    const int* first;    ///< MicLayer::first
    const int* slot;     ///< Layer::slot
    std::ptrdiff_t row;  ///< numbers of a bin in one block
    /// From a group's first number of bin 0, slot 0, to that of bin k.
    BDSM_ALWAYS_INLINE std::ptrdiff_t operator()(int k) const noexcept BDSM_NONBLOCKING {
      return (first[k] + slot[first[k + 1] - first[k]]) * row;
    }
  };
  /// Points that only share patterns among themselves, and the inputs that push them.
  struct Run {
    int point = 0, points = 0;  ///< the first, and how many
    int input = 0, inputs = 0;  ///< where its inputs stand in input_, and how many
    int patterns = 0;           ///< how many patterns move them
    std::size_t weight = 0;     ///< [groups of eight of these][point][lane] in weight_
    std::size_t place = 0;      ///< their numbers among all patterns, from here on in number_
  };
  /// A run and some samples of the tick: the work of the first step comes in such pieces.
  struct Stretch {
    int run = 0;                  ///< which
    int sample = 0, samples = 0;  ///< the first, and how many
  };
  /// Where one group's stored forces lie.
  struct Ring {
    std::size_t place = 0;  ///< [2 ticks][tick samples][lane] in force_
    int ticks = 0;          ///< how many ticks it holds, each twice, so that any stretch lies in one piece
  };
  /// How many numbers each array has.
  struct Sizes;

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// The sizes for a spec that init() takes.
  static Sizes sizes(const Spec& s) noexcept;
  /// op(array, how many) for each array: required_bytes() counts them, init() takes them.
  template <class Op>
  void each_array(const Sizes& z, Op&& op) noexcept;
  /// How the first layer's steps are cut: into as few units as keep below the longest that is wished for.
  static First first_of(const Spec& s) noexcept;
  /// The course of a later layer: the one with the fewest units of which none takes too long.
  static Course course_of(const Spec& s, int j) noexcept;
  /// Layer j's course with so many units and none longer than `grain_ns`; none (no units) if that cannot be.
  static Course try_course(const Spec& s, int j, int units, double grain_ns) noexcept;
  /// The stages of a transform whose steps take ns[0] .. ns[steps - 1], none longer than `grain_ns`.
  static Stages stages_of(const double* ns, int steps, double grain_ns) noexcept;
  /// Ticks of forces that a group's ring holds if this is the longest layer that takes it.
  static int ring_ticks(const MicLayer& cut, const Course& course, int tick) noexcept;

  // Plan time, step by step (init()).
  /// Which inputs push each point, run by run.
  void set_up_inputs(const Spec& s) noexcept;
  /// The weights between points and patterns, run by run.
  void set_up_patterns(const Spec& s) noexcept;
  /// The first step's work, in units that take about the same time.
  void set_up_stretches(const Spec& s) noexcept;
  /// Where each group's forces are kept.
  void set_up_rings() noexcept;
  /// Layer j's rounds, and its bins in stretches of equal work.
  void set_up_layer(int j) noexcept;

  // The start of a round (begin()).
  /// The delay that microphone m's way should have now [samples].
  [[nodiscard]] double delay_for(int m) const noexcept BDSM_NONBLOCKING;
  /// Ready tables become their microphones' newest.
  void take_new_tables() noexcept BDSM_NONBLOCKING;
  /// Fades of a layer go on, end and begin.
  void change_voices(Layer& layer) noexcept BDSM_NONBLOCKING;
  /// One user more for a table.
  void hold(int table) noexcept BDSM_NONBLOCKING;
  /// One user less; without any it is free.
  void let_go(int table) noexcept BDSM_NONBLOCKING;

  // The work of a round (unit()).
  /// Which step unit p belongs to.
  [[nodiscard]] int step_of(int p) const noexcept BDSM_NONBLOCKING;
  /// Unit i of the first layer in a step.
  void first_layer(int step, int i) noexcept BDSM_NONBLOCKING;
  /// Unit i of another layer in a step.
  void later_layer(int j, int step, int i) noexcept BDSM_NONBLOCKING;
  /// A run's forces in some samples, from the strings' ends to its patterns.
  void onto_patterns(const Stretch& piece) noexcept BDSM_NONBLOCKING;
  /// From the strings' ends onto the run's points: onto_patterns()'s first half.
  void onto_points(const Run& run, int first, int samples) noexcept BDSM_NONBLOCKING;
  /// The tick's forces in eight patterns to those of the ticks before it.
  void into_ring(int group) noexcept BDSM_NONBLOCKING;
  /// Where a layer's block of a group's forces begins in force_.
  [[nodiscard]] const double* block_of(const Layer& layer, int group) const noexcept BDSM_NONBLOCKING;
  /// Where the spectrum of that block goes.
  [[nodiscard]] static RealFft<double>::Spectrum<Place> spectrum_of(const Layer& layer,
                                                                    int group) noexcept BDSM_NONBLOCKING;
  /// Unit i's share of the transforms in step `step` of the course.
  void turn(Layer& layer, int step, int i) noexcept BDSM_NONBLOCKING;
  /// A stretch of bins of layer j: the sums over parts and patterns, for every voice.
  void multiply(int j, int stretch) noexcept BDSM_NONBLOCKING;
  /// Unit i's share of the way back in step `step` of it.
  void turn_back(Layer& layer, int step, int i) noexcept BDSM_NONBLOCKING;
  /// Whether anybody hears anything in a set of voices.
  [[nodiscard]] bool is_heard(const Layer& layer, int set) const noexcept BDSM_NONBLOCKING;
  /// Whom a layer hears in its present block: their numbers among the voices, and their tables.
  int voices_of(const Layer& layer, int* voice, const double** table) const noexcept BDSM_NONBLOCKING;
  /// Piece number `piece` of `pieces` of a layer's sound for microphone m into the store, with its fade.
  void add_sound(const Layer& layer, int m, int piece, int pieces) noexcept BDSM_NONBLOCKING;

  // -- What it was made for ---------------------------------------------------------------------------------
  const MicPlan* plan_ = nullptr;         ///< the cut
  bool ready_ = false;                    ///< init() has succeeded
  int tick_ = 0;                          ///< samples of a tick
  int inputs_ = 0;                        ///< forces of a sample
  int stride_ = 0;                        ///< the same filled up to a multiple of eight
  int points_ = 0;                        ///< points on the bridges
  int mics_ = 0;                          ///< microphones
  int tables_ = 0;                        ///< tables
  First first_;                           ///< the first layer's units
  std::array<int, kSteps + 1> border_{};  ///< the units of all steps before each one
  int sets_ = 1;                          ///< sets of kVoices voices: four microphones share one
  int most_delay_ = 0;                    ///< [samples]
  std::size_t numbers_ = 0;               ///< numbers of a table

  // -- The forces on their way to the patterns --------------------------------------------------------------
  std::span<double> in_;           ///< [2][tick][stride], or [2][place in input_][tick] where by_input_ says
                                   ///< so: the tick that is being filled, and the round's
  std::span<int> input_;           ///< the inputs, run by run
  std::span<double> turned_;       ///< [place in input_][tick]: the round's tick, if it did not come so
  std::span<double> on_point_;     ///< [points][tick]: the forces at the points
  std::span<int> feed_;            ///< [points + 1]: where each point's inputs begin in the next two
  std::span<int> feed_input_;      ///< an input that pushes the point, by its place in input_
  std::span<double> feed_weight_;  ///< how much of it the point gets
  std::span<Run> run_;             ///< the runs of points
  std::span<double> weight_;       ///< the points' shares in the patterns, run by run
  std::span<int> number_;          ///< the patterns of each run, in their order
  std::span<Stretch> stretch_;     ///< the pieces of the first step
  std::span<int> stretch_border_;  ///< [units of the first step + 1]: which of them each unit does
  std::span<double> fresh_;        ///< [pattern][tick]: the round's forces in the patterns
  std::span<Ring> ring_;           ///< for each group of patterns
  std::span<double> force_;        ///< the forces in the patterns, as far back as the blocks reach

  // -- The filters and the store of sound -------------------------------------------------------------------
  std::array<Layer, MicPlan::kLayers> layer_;  ///< the layers of blocks
  std::span<TableState> state_;                ///< each table's word
  std::span<double> table_;                    ///< [table][numbers]
  std::span<double> ramp_;                     ///< the new table's weight in each sample of a fade
  std::span<double> sound_;  ///< [microphone][mask + 1]: sample t at t & mask, before its way
  std::size_t mask_ = 0;     ///< the store's length less one, a power of two less one
  int future_ = 0;           ///< how far beyond the forces the filters write, in samples
  BetweenSamples between_;   ///< for the ways that glide
  std::array<GlidingDelay, kMostMics> delay_;  ///< the way to each microphone
  std::span<double> goal_;  ///< [kept ticks][microphone]: where the way goes from each tick on
  int goals_ = 1;           ///< ticks whose goals are kept

  // -- Where things stand (the audio thread's) --------------------------------------------------------------
  int filled_ = 0;                          ///< samples of the present tick that are in
  int writing_ = 0;                         ///< which half of in_ put() fills
  std::array<bool, 2> by_input_{};          ///< for each half: each input's samples lie side by side
  std::int64_t round_ = 0;                  ///< rounds begun, which are ticks put in
  std::int64_t taken_ = 0;                  ///< samples taken out
  std::array<int, kMostMics> newest_{};     ///< each microphone's newest table
  std::array<bool, kMostMics> on_{};        ///< set_on()'s
  std::array<double, kMostMics> way_{};     ///< the newest table's delay
  std::array<double, kMostMics> offset_{};  ///< set_offset()'s
  std::atomic<std::int64_t> order_{0};      ///< tables handed over so far
};

}  // namespace bdsm::output
