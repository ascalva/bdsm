#pragma once
// -- Assemblies / Piano: all 88 keys on one soundboard, played by MIDI, heard by two mics -------------------
// OBJECT:    one whole piano: every key's strings, hammer, felts and damper on one two-axis bridge, on its
//            segments or each string at a place of its own (the full board), solved together every sample;
//            the board's high band driving an FDN tail; the case struck by keys, hammers and pedals; the
//            control layer that turns MIDI into throws, damper movements and pedals; two output channels; and
//            the books of where the energy went. Stepped by the thread that calls it, or, where its spec asks
//            for that, in jobs that several threads share.
// INVARIANT: with the same data and the same ports a key alone on the piano's board steps as a BridgeKey
//            does, to rounding; bit for bit, until its second stroke, if the strings go sample by sample
//            (between strokes the hammer is held here, and its distances carry another rounding); the output
//            does not depend on how the stream is split into blocks, bit for bit (every event acts at its
//            sample, control ticks fall on the absolute sample count), nor on how many threads step it; with
//            Audit every step's balance (the cluster and the FDN, the FDN's input booked as outside work)
//            closes to the cluster's own bound, and every joule a throw brings leaves through a named book;
//            asleep, its output has the bits of a piano at rest that is still stepped, and what it left out
//            when it fell asleep could not have been heard; a value turned before a reset makes the piano
//            built with it, bit for bit; what the audio thread calls allocates nothing.
// ENFORCED:  test: test_piano.cpp's "one key of the piano is a BridgeKey, bit for bit", "the piano's bits do
//            not depend on how the stream is split into blocks", "a performance closes its energy books step
//            by step", "una corda ..." and "the piano refuses what it cannot build ..."; test_piano_jobs.cpp
//            (a performance through jobs against the serial one, bit for bit, sample by sample and in
//            blocks); test_piano_full_board.cpp (every string at its own place, held against the segments);
//            test_piano_sleep.cpp (sleep, and lingering); test_piano_turned.cpp (what a player may turn);
//            test_cluster_blocks.cpp (in blocks: the accuracy gate, the energy, to and fro, the same bits
//            for every buffer); test_realtime.cpp's "T5 no allocation in the piano: ..."; static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it, and at
//            run time CI's rtsan job.
// SEE:       piano_spec.hpp (what it is built from); piano_strings.hpp (the strings' data); bridge_key.hpp
//            (one key on this bridge, the model of the step below); cluster.hpp (the coupled step);
//            control_layer.hpp, dampers.hpp, case_noise.hpp, high_band_tail.hpp (the parts it wires);
//            full_board.hpp (the board with a place for every string); piano_sleep.hpp (what may fall
//            asleep); ADR-0002 3.1, 4, 6.7 and 8.3 (the decisions); ADR-0003 4.2 (why the strings stand in
//            row order); ADR-0004 (the full board); ADR-0017, junctions/cluster_blocks.hpp and
//            cluster_blocks_job.hpp (strings in blocks, on one thread and on several); ADR-0012,
//            live_ahead.hpp and junctions/cluster_chunks_job.hpp (the same on the live board).
//
// The whole instrument is one coupled system. 88 hammers, 236 strings (each two polarizations, so 472
// Craig-Bampton strings), 69 dampers and the board meet at the bridge: 16 segments with a vertical and a
// horizontal axis, 32 rows of the board's bank. A string struck in the bass moves the bridge under every
// other string, and those that are free (a held key, a raised pedal) ring with it. Nothing here computes that
// sympathy: it is what the coupled step does, because every string hangs on the same board
// (Cluster::step(), which solves the bridge, the felts and the strings together within each sample).
//
// What this file adds to the parts is the wiring and the playing:
//
//   building   (init)      each string from its table row; strings in bridge-row order; a key whose contact
//                          is too short for the sample rate in a fast cluster of its own; dampers; the case
//   an event   (at its     note-on: the damper lifts (one host update), the hammer is thrown, the key bottoms
//               sample)    note-off, pedals: the control layer's ramps, which the next ticks carry out
//   a tick     (every 32   each damper's coefficient for the next 32 samples; pedals that reach their stops
//               samples)
//   a sample               the step, the FDN, the catches, the mics (below)
//   a sub-block (up to 32  the case's impacts, its delay to the mics, the two channels
//               samples)
//
// One sample, in order (render()):
//
//   1. cluster_.step()      the board, every string, the felts in contact and the sub-stepped keys, together
//   2. board_.drive_fdn()   what the board's high-band elements absorbed, high-passed, into the FDN; its step
//   3. catch_hammers()      a hammer clear of its strings by the catch distance is taken by the backcheck
//   4. board_.radiate()     each mic's pressure from the board's modes, plus the FDN's tap
//   5. balance()            with Audit: this step's energy balance
//
// Throwing a hammer (ADR-0002 B5, B3). The control layer gives the key and the hammer's speed v. The action
// itself is not modeled, so the throw places the hammer two samples of travel below the nearest string it is
// to strike, moving at v: the first contact step then starts from zero force. Contact i's compression d_i is
// the hammer's position less string i's (and its gap h_i, piano_spec.hpp), so a throw shifts every d_i of the
// key by one common amount and each string's motion under the felt is kept. A string still vibrating from the
// last stroke is met where it is: loud or soft, early or late. The damper is lifted first, at the same
// sample, so the hammer never strikes a damped string.
//
// Una corda (B3). The pedal's state is taken at the throw, per key. The shifted hammer misses its leftmost
// string: that contact is moved kAwayM out of reach, and back by the same amount at the next throw, so the
// string's motion in between is not lost from d_i. The other strings meet a softer part of the felt, a
// contact law with another stiffness. The law changes only while every contact of the key is open, because a
// compressed felt's energy V(d) is a function of its stiffness: throw_hammer() opens them first.
//
// Catching it (the backcheck). Once every contact of a key is open by the catch distance (1 cm) and the
// hammer falls away, it is caught: its velocity goes to zero and its kinetic energy leaves the cluster. A
// host-rate key's caught hammer lands on the case at the next sample with that energy
// (CaseNoise::hammer_return); a sub-stepped key's energy is discarded (piano_spec.hpp, hammer_return). From
// then until its next throw the mechanism holds it, so its contacts are out of reach as a missed string's
// are: left within reach, a bass string struck again and again in step with its own swing, which grows past
// the centimetre, threw caught hammers off, 14 times in two seconds of C1 at velocity 127. Only hammers in
// flight are looked at (in_flight_), so 88 keys at rest cost nothing here.
//
// Two boards. The simple one, the stand-in (standin_board.hpp), is made from the spec. It has 81 modes up to
// 1.5 kHz, and elements and the network above them; the strings of a stretch of bridge push its segment
// together, 16 of them. The full one (full_board.hpp) comes computed, from a table: every mode up to 21.6 kHz
// or 0.45 of the sample rate, whichever is lower, and a segment for each string, so two rows for each: some
// 470 with the default piano. It is given to init(), and the high band and the network are then off, since
// nothing is left for them to stand for. All that changes here is where a string stands (place_of) and where
// the microphones are (Ground). It takes about a hundred times the arithmetic of the simple one, for renders
// that have the time.
//
// Why the strings stand in the order of their bridge rows. Cluster string s is not key order: all strings of
// row v_0 come first, then v_1, ..., v_15, h_0, ..., h_15; inside a row the damped host-rate strings, the
// undamped ones, then the sub-stepped ones, each in key order. A row's strings are what one participant of
// the parallel step will own (ADR-0003 4.2), and host-rate strings of one port count next to each other are
// one run of the contiguous layout (string_layout.hpp), stepped in one pass. The order within a row is the
// order its reactions are summed in, so it is part of the output's bits and never changes with the schedule.
//
// The two mics. The board's radiation and the FDN's tap reach mic j together. The case is farther away or
// nearer by r_case - r_board, so its pressure is delayed by that difference over the speed of sound, to the
// nearest sample (60 and 40 samples at 48 kHz with the default mics). Channel j is
//   gain (p_board,j + p_fdn,j + case_gain p_case,j),   gain = mic_gain_per_pa output_gain,
// summed in double and rounded to float once, where it is written (the case's pressure arrives in float
// already). A board with one mic is heard on both channels, the same signal; of one with more, the first two.
// The safety limiter is not here: whoever renders runs it on the channels (the engine facade, or bdsmcore's
// render).
//
// Energy (Audit). Stored: E = the cluster's (strings, board, elements, hammers, felts) plus the FDN's. Each
// step must close
//   E+ - E = ext_work - dissipated - caught + parametric + fdn_input - fdn_dissipated,
// the FDN's input being outside work, since the elements' absorbed energy is already in `dissipated` (the
// path is one way: ADR-0002 5.5). Between steps only a throw or a clear changes E, and each books what it
// did, so over any stretch of playing E closes against the sum of the books (PianoBooks). The case keeps
// books of its own (CaseNoise::books()): what a catch hands it leaves here as `caught`.
//
// Sleep (ADR-0002 3.1, the note of 2026-12-23). A piano nobody plays is still stepped: the last partials die
// away for the better part of a minute, and numbers go on being computed when they have. So every 50 ms with
// no hammer in flight the piano looks at the energy it still holds and asks whether that could ever be heard
// (piano_sleep.hpp: a bound no state of that energy exceeds). Two looks in a row that say no, and it falls
// asleep: strings, board, network and hammers go to rest at once, what they held is booked as lost
// (PianoBooks::slept), and from then on a sample is a zero. The next note wakes it, from rest, at its own
// sample. Both happen on the audio thread between two samples, with nobody to help, so neither may take long,
// and what stands still is not added up for them: on the live board the 32 samples in which the piano falls
// asleep take a quarter of the instructions of 32 that sound, and so does a note that wakes it at the worst
// place in a control tick (2026-12-27).
//
// It sleeps as a whole or not at all. Strings that slept one by one would save nothing: the board shakes all
// of them as long as one sounds, and a string that stops answering changes how the others decay, so none may
// stop before everything is nearly silent (measured on this piano, 2026-12-23: none for a single sample of
// playing). What sleep saves is the case of a piano that is loaded and not played.
//
// To linger. A wake has its price where every buffer counts. The piano begins its blocks anew, alone on the
// audio thread, and its numbers have left the caches meanwhile. Above all, macOS wakes the threads that
// share its work on the slow cores once they have been idle for some seconds, and moves them to fast ones
// only after a millisecond or more. On the live board, with movable microphones, the first note after a
// sleep took 1.2 to 2.4 times a buffer of 256 samples, and 0.6 to 0.8 of it if the piano had stayed awake
// (M2 Pro, 2026-12-28). So a front end that plays live may have the piano go on being stepped at rest, for
// minutes or for ever, once it has nothing more to say (linger_for). Nobody hears the difference: it is what
// falling asleep would have left out. A front end that sees notes coming, as when a song starts, may also
// have it woken before the first of them, in a buffer in which it slept and which therefore has room for a
// wake.
//
// While it sleeps, three things go on. The case, which hears the pedals (a pedal pressed is heard, and wakes
// nothing: no string moves with it) and sleeps by a rule of its own. The dampers, which follow the keys and
// pedals as ever, so that the next note finds them where they belong. And time. A piano that sleeps gives
// the same samples, bit for bit, as one that was stilled at the same sample and went on stepping. (Only what
// energy() reports may differ in its last bit: the network's is added up from where its delay lines stand,
// and those stand still while it sleeps.) And since the looks fall on control ticks, the output still does
// not depend on how the stream is split into blocks.
//
// In the float build (BDSM_FLOAT, not the default) a piano that has been played stays awake at the default
// level. Rounding leaves the ends of its strings standing a little off the board they hang on, like springs
// held stretched, and that energy does not die away (some 1e-16 J after a chord, where 4e-18 would count as
// silence). It goes on being stepped, as every piano did before there was sleep.
//
// Through jobs. bind_executor() gives the piano an executor: a pool of worker threads, or the caller alone. A
// stretch of samples then runs as a job of the cluster (cluster_job.hpp), whose units the threads share: the
// bridge's rows with the strings on them, the sub-stepped keys, the board. What stands around step() in the
// loop above stands in the job's hooks (JobHooks), and its output part runs behind the step:
//
//   who                            what, for each sample
//   the thread that steps the      the energy before the step (Audit); after it the catches; then a copy of
//   cluster (the caller)           what the outputs read: the high band's drives, the board's velocities
//   whichever thread takes the     the FDN on the copied drives and the mics on the copied velocities,
//   job's trailing output unit     sample after sample, while the cluster steps on (job_plan.hpp)
//   the caller, after the job      the balances, from both sides' records; then the case and the channels,
//                                  as ever
//
// Each is the function the serial loop calls, on the same numbers in the same order, so the bits are the
// serial loop's however many threads there are. A piano has a job path only where its spec asks for one
// (PianoSpec::max_participants). bdsmrender steps serially; whoever plays live binds a pool of real-time
// threads to it, and has the piano in blocks ("In blocks" below), whose jobs are of another kind.
// bench/bdsm_threads measures both.
//
// What rests costs little. A host-rate key whose hammer rests leaves the cluster's loops with its contacts by
// itself (the live set, ADR-0003 4.4: cluster_live.hpp), so a chord costs what its own keys cost. And a piano
// asleep has no jobs: nothing is stepped.
//
// In blocks (PianoSpec::blocks, on by default; ADR-0017). A string that no hammer strikes meets nothing but
// the bridge and its damper, and then it can be taken 16 samples at a time. Of a string that is being struck
// only what happens under the felt has to be followed more closely than that. This costs a quarter of the
// step above, while all strings ring as well as with every damper down: a string whose damper rests on it
// goes by the partials that it has together with the felt (PianoSpec::own_partials). The piano keeps tables
// of the strings, the hammers and the board for that (blocks_, board_blocks_), and plays all its music with
// them:
//
//   the first control tick   the motion goes from the cluster into the tables (ClusterBlocks::enter), hammers
//                            in flight included; or before it, for whoever wants that done (enter_blocks)
//   every sample             the blocks' own; then the network, the catches and the mics, as ever
//   a control tick           the dampers' new strengths, for the block that begins there; and whether a pedal
//                            is on its way to them (ClusterBlocks::expect_dampers)
//   a throw                  at its own sample, inside a block or not (ClusterBlocks::strike); its damper
//                            lifts with it
//   after a sleep, and       from rest, at once, wherever in a tick that is
//   after a clear()
//   a note on the very       from rest, before it is struck: the note comes before that sample's tick
//   first sample
//
// The motion goes back into the cluster only when somebody wants to see it there (leave_blocks), for a key
// that is held silently, and for the blow of a hammer that no block can follow (no key of the default piano
// has one: a string struck close to its end, or in more than eight small steps a sample). At the next tick at
// which nothing of that is left it returns.
//
// With an executor a stretch in blocks is a job of another kind (cluster_blocks_job.hpp). At each block's
// start the threads share out the strings, a few neighbours at a time, and in every sample the struck keys;
// the caller solves the bridge in between, sees to the catches, and copies what the outputs need of the
// sample for whichever thread makes them behind it (BlockHooks). A stretch that is audited, or in which
// somebody records a key or an energy, the caller plays alone. The bits are the same either way.
//
// Two blocks make a tick, so what a tick changes changes between blocks; and a buffer may end inside one. So
// the output still does not depend on how the stream is split, nor on whether anybody audits or records it.
// It is the same step, rounded in another order: a render in blocks differs in its last digits from one
// without, and is the nearer of the two to the exact result (the accuracy gate, test_cluster_blocks.cpp).
//
// The step above it, sample by sample, stays: it plays a piano on a full board, whose strings stand one by
// one and which has no blocks yet, and one below 44.1 kHz, where some dampers reach the bridge within a
// sample; and it is what the gate measures blocks against. blocks_ready() tells which of the two a piano has.
//
// While it goes in blocks the cluster's parts, the hammers and what the dampers have applied stand for an
// earlier motion, not the present one, and the cluster's last_audit() for an earlier step. energy(),
// string_energy(), key_energy(), the recordings and the books know that; whoever wants to read a string, a
// hammer, a damper or the board itself asks for leave_blocks() first.
//
// The live board (ADR-0012) is a third one, for playing with the full board's modes below 10 kHz. In blocks
// it is a body of its own (LiveBodyAhead), and which body the blocks stand on is the piano's type:
// Piano<T, LiveBodyAhead> is a live piano, Piano<T> one on either of the other boards. A live piano is built
// from a LiveBoard. Its cluster stands on the same board written out mode by mode for every string, as a full
// board, which no thread could play in time: it is there for whatever goes sample by sample, such as a key
// held silently, until the next tick. The passes over the live board's modes are a second group's work
// (bind_board_executor), and a stretch with the first group is a job of a third kind
// (cluster_chunks_job.hpp).
//
// What may be turned while it plays (set_control_params and the three calls after it): how velocities become
// speeds and times, where in its travel the pedal lifts the dampers, how strong they are, how soft the
// shifted hammer's felt is, what the sostenuto catches. None of it touches a string's or the board's own
// numbers, so it costs nothing worth naming: a new number for the next event or the next tick, and for the
// dampers one tick in which all of them move. Nothing is smoothed: what a player hears of a change is the
// next note, or dampers that press harder, and either starts from the motion that is there.
//
// Not here: what a string, a felt, a damper or the board is (the files above); the levels that a host moves
// (the engine facade's instrument, grand_piano.hpp; the bound that sleep is decided by takes the spec's
// gains, so a gain that moves must bring its largest value there); tuning (milestone 4).

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

#include "bdsm/assemblies/assembly_process.hpp"
#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano_sleep.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/cluster_blocks.hpp"
#include "bdsm/junctions/cluster_blocks_job.hpp"
#include "bdsm/junctions/cluster_chunks_job.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm {

// ===========================================================================================================
// What a render may record, and the energy books
// ===========================================================================================================

/// Per-sample recordings of one process() call: each buffer nullable, of the call's n samples, none
/// overlapping another or an output. A value type the caller fills; read during the call only.
struct PianoTelemetry {
  double* energy = nullptr;                    ///< the stored energy after the step [J] (O(modes))
  double* balance_error = nullptr;             ///< the step's relative balance error (process<true>)
  double* board[2] = {nullptr, nullptr};       ///< per channel: the board's radiation [Pa]
  double* fdn[2] = {nullptr, nullptr};         ///< the FDN's part [Pa]
  double* case_noise[2] = {nullptr, nullptr};  ///< the case's, delayed, before case_gain [Pa] (0: no case)
  /// The MIDI note whose key the buffers below watch; they stay untouched for one the piano does not have.
  int note = -1;
  double* force = nullptr;        ///< its hammer's force on its strings [N] (sub-stepped: the step's mean)
  double* compression = nullptr;  ///< its felt's largest compression on the strings it is to meet [m]
                                  ///< (negative: the distance to the nearest)
  double* hammer_velocity = nullptr;  ///< its hammer's velocity [m/s], positive toward the strings
  double* key_energy = nullptr;       ///< the energy in its strings [J], sum over them of H_s (O(modes))
  double* pickup = nullptr;           ///< string 0's vertical velocity at its pickup [m/s] (0 without one)
};

/// Where the energy went since init() or reset() (the overview's "Energy"). The first four are kept by every
/// render; the rest by process<true> only, so a balance over a stretch of playing needs it audited
/// throughout.
struct PianoBooks {
  double thrown = 0.0;      ///< hammers' kinetic energy at their throws, less what each throw took away [J]
  double caught = 0.0;      ///< hammers' kinetic energy at their catches (part of it into the case) [J]
  double cleared = 0.0;     ///< what clears discarded (all sound off), the case's own energy apart [J]
  double slept = 0.0;       ///< what it held when it fell asleep: lost then, all at once [J]. In blocks an
                            ///< audited call books that; any other a little more (look()), where some
                            ///< 1e-17 J count as silence
  double dissipated = 0.0;  ///< the cluster's losses: strings, board, felts, dampers, high band [J]
  double high_band = 0.0;   ///< of it, the board's high-band elements [J]
  double dampers = 0.0;     ///< of it, the dampers [J]
  double contacts = 0.0;    ///< of it, the hammers' felts [J]
  double external = 0.0;    ///< known efforts' work (none in normal playing) [J]
  double parametric = 0.0;  ///< work of constants changed at control rate (0 for dampers) [J]
  double fdn_input = 0.0;   ///< energy the network took from its drives and their coupling [J]
  double fdn_dissipated = 0.0;  ///< and lost [J]
  double max_step_error = 0.0;  ///< the largest relative balance error of any audited step (infinity for a
                                ///< step whose energy is not a number)

  /// What must be stored now if E was 0 at the start, from the books [J].
  [[nodiscard]] double expected_energy() const noexcept {
    return thrown + external + parametric + fdn_input - caught - cleared - slept - dissipated -
           fdn_dissipated;
  }
  /// The sizes of all that came in and all that went, added up [J], so a joule counts when it comes and again
  /// when it goes: the scale a closing error is judged by.
  [[nodiscard]] double turnover() const noexcept {
    return std::fabs(thrown) + std::fabs(external) + std::fabs(parametric) + std::fabs(fdn_input) + caught +
           cleared + slept + dissipated + fdn_dissipated;
  }
};

// ===========================================================================================================
// Piano
// ===========================================================================================================

/// One piano (the overview). T is the banks' per-mode type (sample_t: double, or float in the BDSM_FLOAT
/// build); Below what its blocks stand on, the board in blocks: the simplified one, or LiveBodyAhead for a
/// live piano. Life cycle: init() builds it from a PianoSpec in an arena, off the audio thread; then
/// process() per block on the audio thread. It owns no heap memory: its banks, strings and tables view the
/// arena, which must outlive it. The object itself is 2.4 MB in double (88 fast clusters and groups): keep it
/// off the stack. One thread at a time; not copyable.
template <class T, class Below = BoardBlocks<4>>
class Piano {
 public:
  /// A live piano: its blocks stand on a body that solves for itself, and it is built from a LiveBoard.
  static constexpr bool kLive = SolvesInChunks<Below>;
  static constexpr int kKeys = PianoSpec::kKeys;                ///< 88
  static constexpr int kLowestNote = PianoSpec::kLowestNote;    ///< key 0 is this MIDI note (21, A0)
  static constexpr int kMaxUnison = StringKeySpec::kMaxUnison;  ///< strings per key at most
  static constexpr int kMaxStrings = 2 * kMaxUnison * kKeys;    ///< polarizations counted singly
  static constexpr int kChannels = 2;                           ///< output channels, one per mic
  /// How far out of reach a contact is moved [m] that must not close: the string an una corda throw misses,
  /// and every string of a caught hammer. More than any felt compresses and any string moves, a power of two
  /// so that adding it back costs no more than its own last bit.
  static constexpr double kAwayM = 1.0;
  /// How late the case's sound may be at a mic, after the board's [s]: 343 m of extra way. More is a slip in
  /// a mic's place or in the speed of sound, and would make the delay lines as long as it says.
  static constexpr double kMaxCaseDelayS = 1.0;

  // =========================================================================================================
  // Construction and plan time
  // =========================================================================================================

  Piano() = default;
  /// Waits until the workers of an executor still bound have left the last job, before any part goes. Off the
  /// audio thread.
  ~Piano() { cluster_.quiesce(); }
  /// Not copyable: its parts hold each other's addresses.
  Piano(const Piano&) = delete;
  Piano& operator=(const Piano&) = delete;

  /// The first field init() refuses, as a short name, or null. `key` (nullable) takes the key's index
  /// where it is one of a key's fields, else -1. bdsm::invalid_field(spec)'s names first, then on the board
  /// `board`: "board", "mics" (none), StringKey's names for a key ("unison", "strings", "hammer.felt",
  /// "damper", ...), "segment", BridgeKey's for the high band and the network ("high_band", "fdn",
  /// "fdn_calibration"), "case" for what CaseNoise refuses. Plan time.
  static const char* invalid_field(const PianoSpec& spec, const BoardDescription& board,
                                   int* key = nullptr) noexcept {
    return refused(spec, ground_of(spec, board), key);
  }
  /// The same on the spec's own board stand-in, which it generates for the check ("board" for one that cannot
  /// be); and "case_delay" for a mic that hears the case more than kMaxCaseDelayS after the board, which only
  /// the stand-in's distances tell.
  static const char* invalid_field(const PianoSpec& spec, int* key = nullptr) noexcept {
    if (key != nullptr) *key = -1;
    const std::size_t bytes = StandinBoard::required_bytes(spec.board);
    if (bytes == 0) return "board";
    HeapArena arena(bytes);
    StandinBoard board;
    if (board.init(arena, spec.board) != Status::ok) return "board";
    const Ground g = ground_of(spec, board.description());
    if (const char* f = refused(spec, g, key)) return f;
    return case_too_late(spec, g) ? "case_delay" : nullptr;
  }
  /// The same on the full soundboard `board`: "board" for one that is not ready() or was made for another
  /// sample rate, "high_band" or "fdn" for a spec that has them on (the board has all of its modes itself),
  /// "segment" for a key that asks for a segment, or has a string for which the board has no place; the
  /// others as above.
  static const char* invalid_field(const PianoSpec& spec, const FullBoard& board,
                                   int* key = nullptr) noexcept {
    // As on the simple board. The description of a board that is not ready() is empty; a ready one's says
    // which rate it is for, and has none of the numbers that a high band or a network is made from.
    const Ground g = ground_of(board);
    if (const char* f = refused(spec, g, key)) return f;
    return case_too_late(spec, g) ? "case_delay" : nullptr;
  }

  /// The same on the live board `board`, for a live piano: "board" for one that is not ready(). (A spec
  /// without blocks is not refused: the piano then goes sample by sample, some ten times too slowly to be
  /// played.) It writes the board out for the check, in heap memory of its own.
  static const char* invalid_field(const PianoSpec& spec, const LiveBoard& board, int* key = nullptr) noexcept
    requires kLive
  {
    if (key != nullptr) *key = -1;
    const char* field = "board";
    written_out(board, [&](const FullBoard& full) noexcept {
      const Ground g = ground_of(full, &board);
      field = refused(spec, g, key);
      if (field == nullptr && case_too_late(spec, g)) field = "case_delay";
    });
    return field;
  }

  /// Arena bytes init(arena, spec, strings) needs at most, or 0 for a spec invalid_field refuses or a table
  /// that is not this spec's. Plan time: it generates the board and searches the network's line lengths.
  static std::size_t required_bytes(const PianoSpec& spec, const PianoStringTable& strings) noexcept {
    const std::size_t standin_bytes = StandinBoard::required_bytes(spec.board);
    if (standin_bytes == 0) return 0;
    HeapArena arena(standin_bytes);
    StandinBoard standin;
    if (standin.init(arena, spec.board) != Status::ok) return 0;
    const std::size_t parts = bytes_on(spec, strings, ground_of(spec, standin.description()));
    return parts > 0 ? standin_bytes + parts : 0;
  }
  /// The same for a piano on the full board `board`, which stays where it is (init(arena, spec, strings,
  /// board)).
  static std::size_t required_bytes(const PianoSpec& spec, const PianoStringTable& strings,
                                    const FullBoard& board) noexcept {
    return invalid_field(spec, board) == nullptr ? bytes_on(spec, strings, ground_of(board)) : 0;
  }
  /// The same for a live piano on `board` (init(arena, spec, strings, board)).
  static std::size_t required_bytes(const PianoSpec& spec, const PianoStringTable& strings,
                                    const LiveBoard& board) noexcept
    requires kLive
  {
    std::size_t bytes = 0;
    written_out(board, [&](const FullBoard& full) noexcept {
      const Ground g = ground_of(full, &board);
      if (!case_too_late(spec, g)) bytes = bytes_on(spec, strings, g);
    });
    return bytes;
  }
  /// The same with the strings' table make_piano_strings fills.
  static std::size_t required_bytes(const PianoSpec& spec) noexcept {
    if (bdsm::invalid_field(spec) != nullptr) return 0;
    HeapArena arena(PianoStringTable::required_bytes(spec));
    PianoStringTable strings;
    return make_piano_strings(spec, arena, strings) == Status::ok ? required_bytes(spec, strings) : 0;
  }

  /// Build the piano of `spec` with the strings of `strings` in the arena, which must have
  /// required_bytes(spec, strings) bytes left. Off the audio thread; it takes some milliseconds.
  /// invalid_argument for a spec invalid_field refuses or a table whose rows do not fit it (a string without
  /// a row, a row invalid_field(PianoString) refuses), and the first failure of a part otherwise; every
  /// failure leaves the piano not ready(). After it the piano is at rest at sample 0: hammers at the catch
  /// distance, keys and pedals up, every damper on its strings. It steps serially: an executor bound before
  /// is let go, whatever the call returns.
  Status init(Arena& arena, const PianoSpec& spec, const PianoStringTable& strings) noexcept {
    give_up();
    if (StandinBoard::required_bytes(spec.board) == 0) return Status::invalid_argument;
    if (const Status s = standin_.init(arena, spec.board); s != Status::ok) return s;
    return init_on(arena, spec, strings, ground_of(spec, standin_.description()));
  }
  /// The same on the full soundboard `board` in place of the spec's own: every string at its own place on the
  /// bridge, every mode of the board, and its microphones. Of spec.board only the air counts then. The board
  /// is read here and not needed afterwards, nor its table. invalid_argument for what
  /// invalid_field(spec, board) names.
  Status init(Arena& arena, const PianoSpec& spec, const PianoStringTable& strings,
              const FullBoard& board) noexcept {
    give_up();
    standin_.drop();
    if (invalid_field(spec, board) != nullptr) return Status::invalid_argument;
    return init_on(arena, spec, strings, ground_of(board));
  }
  /// A live piano on the live board `board`, which is read here and not needed afterwards, nor its table.
  /// Written out for every string it stands in heap memory of its own for the length of the call: some 50 MB
  /// for the board of record. invalid_argument for what invalid_field(spec, board) names, and for strings
  /// that the board in blocks cannot be solved with.
  Status init(Arena& arena, const PianoSpec& spec, const PianoStringTable& strings,
              const LiveBoard& board) noexcept
    requires kLive
  {
    give_up();
    standin_.drop();
    Status status = Status::invalid_argument;
    written_out(board, [&](const FullBoard& full) noexcept {
      const Ground g = ground_of(full, &board);
      if (!case_too_late(spec, g)) status = init_on(arena, spec, strings, g);
    });
    return status;
  }
  /// The same with the table of the stiff-string formulas, which lives in heap memory of its own for the
  /// length of the call.
  Status init(Arena& arena, const PianoSpec& spec) noexcept {
    give_up();
    if (bdsm::invalid_field(spec) != nullptr) return Status::invalid_argument;
    HeapArena table_arena(PianoStringTable::required_bytes(spec));
    PianoStringTable strings;
    if (const Status s = make_piano_strings(spec, table_arena, strings); s != Status::ok) return s;
    return init(arena, spec, strings);
  }

  // =========================================================================================================
  // Playing: the audio thread (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================

  /// Render n samples into the two channels (nullable) with `count` MIDI messages, each at its offset in
  /// the block (ControlLayer::process: a message with an offset outside it is taken into it, one out of order
  /// acts at its predecessor's sample). The overview says what an event, a tick and a sample do. With Audit,
  /// every step's energy balance and the books (O(modes) more per sample). n = 0 applies the events. A piano
  /// that is not ready() writes silence. With an executor bound (bind_executor) the samples run as jobs, with
  /// the bits of the step taken sample by sample; the caller then opens the executor's block around the call
  /// (Executor::begin_block).
  template <bool Audit = false>
  void process(const TimedMidi* events, int count, float* out0, float* out1, int n,
               const PianoTelemetry* tel = nullptr) noexcept BDSM_NONBLOCKING {
    if (!ready_) {
      for (float* out : {out0, out1})
        if (out != nullptr)
          for (int s = 0; s < n; ++s) out[s] = 0.0f;
      return;
    }
    if (executor_bound()) jobs_.status = Status::ok;  // render() notes a job refused in any stretch
    if constexpr (kLive) board_blocks_.begin_buffer(board_participants_);
    Player<Audit> player{this, {out0, out1}, tel};
    control_.process(events, count, n, player);
  }

  /// Hold key `note` down without a throw, or let it go: a key pressed so slowly that its hammer never
  /// reaches the strings. Its damper is off its strings from this sample until it is let go, and then falls
  /// with the next control tick (at once, not in a release's ramp). For the sympathetic-resonance test and
  /// for silent chords; MIDI has no message for it, and the control layer does not know of it: the sostenuto
  /// pedal does not catch such a key's damper, and controllers 120, 121 and 123 do not let it go (reset()
  /// does). False for a note the piano does not have or without a damper.
  bool hold_silently(int note, bool down) noexcept BDSM_NONBLOCKING {
    const int k = key_of(note);
    const int d = ready_ && k >= 0 ? control_.damper_of(note) : -1;
    if (d < 0) return false;
    leave_blocks();
    held_[k] = down;
    if (down) (void)dampers_.lift_now(d);
    return true;
  }

  // =========================================================================================================
  // What a player may turn: on the audio thread, between process() calls
  // =========================================================================================================
  // The spec has the first values and init() goes back to them; clear() and reset() leave them as they are. A
  // value out of range changes nothing and returns false, and so does any value for a piano that is not
  // ready(). Set before a reset(), or after it and before the first event, they make the piano that a spec
  // with these values makes, bit for bit (test_piano_turned.cpp), with one exception in the last digits
  // (set_damper_strength).

  /// Another touch, other fall times of the dampers and another sostenuto (ControlParams) from the present
  /// sample on: the next throw, release or catch goes by them. A damper on its way down keeps its ramp.
  bool set_control_params(const ControlParams& params) noexcept BDSM_NONBLOCKING {
    return ready_ && control_.set_params(params);
  }
  /// Another half-pedal curve, for every pedal that lifts dampers, from the next control tick on.
  bool set_half_pedal(const LiftCurve& curve) noexcept BDSM_NONBLOCKING {
    if (!ready_ || !curve.valid()) return false;
    for (int i = 0; i < spec_.control.num_pedals; ++i) {
      const PedalSpec& pedal = spec_.control.pedals[i];
      if (pedal.role == PedalRole::lift) (void)control_.set_pedal_curve(i, curve, pedal.smoothing_s);
    }
    return true;
  }
  /// The felt of a shifted hammer from the next throw on, as the factor in (0, 1] on the force of the normal
  /// one (PianoSpec::una_corda_felt_scale). A hammer in flight keeps the felt it was thrown with. O(keys).
  bool set_una_corda_felt(double scale) noexcept BDSM_NONBLOCKING {
    if (!ready_ || !(scale > 0.0 && scale <= 1.0)) return false;
    for (int k = 0; k < kKeys; ++k)
      if (keys_[k].present) keys_[k].soft_law = soft_law(k, scale);
    return true;
  }
  /// Every damper's strength from the next control tick on: a factor in [0, PianoSpec::kMaxDamperStrength] on
  /// what the spec gives it. The tick that takes it moves every damper that is on its strings, and so costs
  /// what one of a moving pedal costs. At sample 0, before the first note, the dampers are laid down anew at
  /// once, so that no rounding of a change tells such a piano from one built with that strength.
  ///
  /// In blocks something else tells them apart. The partials by which a string goes while its damper rests on
  /// it (PianoSpec::own_partials) are made by init(), for one strength alone, 1 unless the spec says
  /// otherwise; under any other the damper is computed. That is the same sound to the last digits, but it
  /// takes about three times the work for such a string. So whoever knows the strength when the piano is
  /// built puts it into the spec: into PianoSpec::damper_strength for good, or into own_partials_strength if
  /// this function is going to set it.
  bool set_damper_strength(double factor) noexcept BDSM_NONBLOCKING {
    if (!ready_ || !(factor <= PianoSpec::kMaxDamperStrength)) return false;
    if (factor == dampers_.strength()) return true;
    if (!dampers_.set_strength(factor)) return false;
    if (still_ && control_.now() == 0) lay_dampers();
    return true;
  }

  // =========================================================================================================
  // Stopping
  // =========================================================================================================

  /// Everything still, at once: strings, board, network and case at rest, hammers back at the catch distance.
  /// The energy it takes away is booked as cleared, but for the case's: the case begins again, with impacts
  /// under way or to come dropped and its own books (CaseNoise::books()) at zero. Keys, pedals and dampers
  /// stay as they are, and time goes on. What MIDI's all sound off (controller 120) does.
  ///
  /// It writes every mode of the piano, so one that finds the piano as the last one left it does nothing: a
  /// panic sends the message on all 16 channels at once. It also cures a state that has become not finite;
  /// the books, which have added such a number up, only a reset() does.
  void clear() noexcept BDSM_NONBLOCKING {
    if (!ready_ || still_) return;
    books_.cleared += energy();
    clear_motion();
    go_in_blocks_at_rest();
  }

  /// clear(), then sample 0 again: keys and pedals up, no event pending, the books at zero. The same events
  /// then give a new piano's output, bit for bit (test_piano_sleep.cpp, "after a reset the piano is a new
  /// one, bit for bit").
  void reset() noexcept BDSM_NONBLOCKING {
    if (!ready_) return;
    clear_motion();
    control_.reset();
    cluster_.set_sample_time(0);
    for (bool& h : held_) h = false;
    for (double& p : pedal_) p = 0.0;
    books_ = PianoBooks{};
    wake();
    look_in_ = hold_ticks_;
    lay_dampers();
  }

  /// From now on the piano goes on being stepped for `seconds` after the look at which it would have fallen
  /// asleep, if no note comes, and then sleeps (the overview's "To linger"). 0, as after init(): it sleeps at
  /// once. Infinity: it never does, and one that sleeps now wakes, at rest, in this very call: that is all
  /// of a wake's own work, on the thread that asks. A time that follows an infinite one counts from the call
  /// at the earliest. Less than 0, or not a number, is 0. clear() and reset() leave it as it is; to a piano
  /// without sleep (PianoSpec::sleep) it says nothing. Between two process() calls.
  void linger_for(double seconds) noexcept BDSM_NONBLOCKING {
    if (!ready_) return;
    constexpr double kForEver = std::numeric_limits<double>::infinity();
    const double before = linger_looks_;
    linger_looks_ = std::fmax(0.0, seconds) * spec_.fs / (static_cast<double>(hold_ticks_) * kControlPeriod);
    if (linger_looks_ < kForEver) {
      if (before == kForEver) lingered_ = 0.0;
    } else if (asleep_) {
      wake();
      go_in_blocks_at_rest();
    }
  }

  /// The motion into the blocks now, instead of in the next process() call, whose first control tick would
  /// take it there. That reads every string's partials and tables and begins the board's first blocks: some
  /// hundredth of the work of 256 samples, but all of it on the thread that asks, before any other can help.
  /// So whoever makes a piano for the audio thread does it first (GrandPiano::make). What is played then has
  /// the same bits either way. True if the motion is in blocks. False: the next sample does not begin a
  /// control tick, or the piano sleeps, or it has no blocks (blocks_ready()), or what moves cannot go in yet
  /// (ClusterBlocks::enter). Between two process() calls. O(partials + modes times the bridges' ports).
  bool enter_blocks() noexcept BDSM_NONBLOCKING {
    return ready_ && !asleep_ && blocks_.ready() && goes_in_blocks();
  }

  /// The motion back from the blocks into the strings' and the board's own banks, where string(), bridge()
  /// and cluster() show it: places, speeds, energies, the felts' distances. What they tell of a step (forces
  /// and rates of contacts, reactions, ports' flows, elements' drives) stays that of the cluster's own last
  /// one. The piano goes in blocks again at the next tick. Between two process() calls, at any sample.
  /// Nothing if the motion is there already. O(partials), inside a block times the samples since its start.
  void leave_blocks() noexcept BDSM_NONBLOCKING {
    if (!blocks_.inside()) return;
    blocks_.leave();
    board_.prime_radiation();             // the mics' memory of the board's last speeds
    (void)cluster_.apply_host_updates();  // the dampers that have moved in blocks, which the ticks staged
  }

  // =========================================================================================================
  // The job path (the overview's "Through jobs")
  // =========================================================================================================
  // bind_executor and unbind_executor off the audio thread, set_job_participants between process() calls.

  /// From now on process() runs its samples as jobs of `executor`, waiting as Wait says, each with as many of
  /// its threads as it has (set_job_participants). Refused, changing nothing: not_ready before init(), and as
  /// Cluster::bind_executor refuses, an executor with more threads than spec().max_participants among it. The
  /// executor must outlive the binding, which ends with unbind_executor(), init() or the piano.
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& executor) noexcept {
    if (!ready_) return Status::not_ready;
    if (const Status s = bind_assembly<Wait>(cluster_, executor, &hooks_, jobs_); s != Status::ok) return s;
    if (!blocks_.ready()) return Status::ok;
    const Status s = block_jobs_.template bind<Wait>(executor);
    if (s != Status::ok) unbind_executor();  // both or none
    return s;
  }
  /// process() steps serially again. Waits until the executor's workers have left the last job.
  void unbind_executor() noexcept {
    cluster_.unbind_executor();
    block_jobs_.unbind();
  }
  /// process() runs through jobs.
  [[nodiscard]] bool executor_bound() const noexcept BDSM_NONBLOCKING {
    return cluster_.executor_bound_with(&hooks_);
  }
  /// A live piano's second group, which makes the passes over the board's modes ahead of the samples: the
  /// workers of `executor`, waiting as Wait says. Refused, changing nothing: not_ready before init() and for
  /// a spec without a group (PianoSpec::board_participants). Whoever calls process() opens this executor's
  /// block after the other one's. The binding ends with unbind_board_executor(), init() or the piano.
  template <rt::WaitPolicy Wait>
  Status bind_board_executor(rt::Executor& executor) noexcept
    requires kLive
  {
    return ready_ ? board_blocks_.template bind<Wait>(executor) : Status::not_ready;
  }
  /// The caller's thread makes the passes itself again. Waits until the workers have left the last one.
  void unbind_board_executor() noexcept
    requires kLive
  {
    board_blocks_.unbind();
  }
  /// From the next process() on so many threads make the passes, the caller among them (at least 1 count, and
  /// at most the spec's board_participants).
  void set_board_participants(int participants) noexcept BDSM_NONBLOCKING
    requires kLive
  {
    board_participants_ = participants;
  }

  /// Whoever hears the strings through the live board's bridges: tell(ctx, forces) gets the force of every
  /// string's end on its bridge [N] after each sample that process() makes, one after the other and without
  /// a gap: listener_inputs() numbers by the body's seats (seat_of_end), 0 at the empty ones and while the
  /// piano sleeps. They are read before it returns, on the thread that solves the bridge. Null: nobody.
  /// Between two process() calls. It stays through reset() and init(). A piano whose blocks are not ready
  /// (blocks_ready()) tells nobody.
  void set_listener(void (*tell)(void* ctx, const double* forces) noexcept BDSM_NONBLOCKING,
                    void* ctx) noexcept BDSM_NONBLOCKING
    requires kLive
  {
    hear_ = tell, listener_ = ctx;
  }
  /// How many numbers that is.
  [[nodiscard]] int listener_inputs() const noexcept
    requires kLive
  {
    return board_blocks_.seats();
  }
  /// Which of them is end `end` of the live board: every string up and down in the board's order, then every
  /// string across.
  [[nodiscard]] int seat_of_end(int end) const noexcept
    requires kLive
  {
    return board_blocks_.seat_of(end);
  }
  /// Another job for the board's group, which it does when no pass is open to it: rounds.bind_behind(job)
  /// as MicRounds has it (mic_rounds.hpp). After bind_board_executor(); what ends that binding ends this one.
  template <class Rounds>
  Status stand_behind_board(Rounds& rounds) noexcept
    requires kLive
  {
    return board_blocks_.stand_behind(rounds);
  }

  /// At most this many threads share each job, 1 to the executor's own number: ok; invalid_argument outside
  /// that and not_ready unbound, changing nothing.
  Status set_job_participants(int participants) noexcept BDSM_NONBLOCKING {
    return set_assembly_participants(jobs_, executor_bound(), participants);
  }
  /// How many that is.
  [[nodiscard]] int job_participants() const noexcept { return jobs_.participants; }
  /// The last process() call with an executor bound: ok, or why the last refused job of it was refused; its
  /// samples ran serially.
  [[nodiscard]] Status last_job_status() const noexcept { return jobs_.status; }

  // =========================================================================================================
  // Queries
  // =========================================================================================================
  // Of a piano that is ready(); after a failed init() the parts may stand on an arena that is gone.

  /// The last init() succeeded: there is a piano to play.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// What it was built from.
  [[nodiscard]] const PianoSpec& spec() const noexcept { return spec_; }
  /// Samples rendered since init() or reset().
  [[nodiscard]] std::int64_t sample_time() const noexcept { return control_.now(); }
  /// The stored energy [J]: the cluster's (board, strings, hammers, felts) and the FDN's. The case's is
  /// case_noise().energy(). O(modes), inside a block for each of its samples so far; asleep there is none to
  /// add up.
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
    return asleep_ ? 0.0 : coupled_energy() + (tail_.ready() ? tail_.energy() : 0.0);
  }
  /// The piano is at rest and not stepped, until the next note (the overview's "Sleep").
  [[nodiscard]] bool asleep() const noexcept BDSM_NONBLOCKING { return asleep_; }
  /// What the energy left can still become at the channels, which sleep is decided by.
  [[nodiscard]] const PianoLoudness& loudness() const noexcept { return loudness_; }
  /// Where the energy went since init() or reset(): what throws, catches and clears moved always, the losses
  /// of audited samples only.
  [[nodiscard]] const PianoBooks& books() const noexcept { return books_; }
  /// Steps whose contact solve missed its tolerance, the sub-stepped keys' and the case's included; of
  /// strings in blocks the small steps.
  [[nodiscard]] std::uint64_t solver_failures() const noexcept {
    return cluster_.newton_failures() + (case_.ready() ? case_.solver_failures() : 0) + blocks_.misses();
  }
  /// The key of a MIDI note, 0 .. 87, or -1 for a note the piano does not have.
  [[nodiscard]] int key_of(int note) const noexcept BDSM_NONBLOCKING {
    const int k = note - kLowestNote;
    return (k >= 0 && k < kKeys && keys_[k].present) ? k : -1;
  }
  /// Key k's hammer is between its throw and its catch.
  [[nodiscard]] bool in_flight(int k) const noexcept {
    return (in_flight_[k / 64] >> (static_cast<unsigned>(k) % 64U) & 1U) != 0U;
  }
  /// The strings and the board go in blocks at present (the overview's "In blocks"): what string(), hammer(),
  /// bridge(), dampers().applied() and cluster() show is then an earlier motion, until leave_blocks().
  [[nodiscard]] bool in_blocks() const noexcept BDSM_NONBLOCKING { return blocks_.inside(); }
  /// It goes in blocks: the spec has them on, the board is its own simple one, and every damper keeps its
  /// touches (at 44.1 kHz and above). False: it goes sample by sample, always.
  [[nodiscard]] bool blocks_ready() const noexcept BDSM_NONBLOCKING { return blocks_.ready(); }
  /// The energy in key k's strings [J], sum over them of H_s (O(modes)); 0 for a key left out.
  [[nodiscard]] double key_energy(int k) const noexcept BDSM_NONBLOCKING {
    double e = 0.0;
    for (int i = 0; i < unison(k); ++i)
      for (int pol = 0; pol < 2; ++pol) e += string_energy(k, i, pol);
    return e;
  }
  /// The energy H_s of one string polarization [J] (a sub-stepped key's from its group: substep.hpp's "Energy
  /// at host nodes"). O(modes).
  [[nodiscard]] double string_energy(int k, int i, int pol) const noexcept BDSM_NONBLOCKING {
    if (blocks_.inside()) return blocks_.string_energy(keys_[k].string[i][pol]);
    const CBString<T>& str = string(k, i, pol);
    if (!substepped(k)) return str.energy();
    const SubstepString<T>& st = group_string(k, i, pol);
    const double vh = st.vhat;
    const double modes =
        str.bank().energy() + vh * str.bank().flow_end(str.beta_port()) + 0.5 * st.mc2 * vh * vh;
    return modes + 0.5 * st.slow.schur_mass * st.slow.v_b * st.slow.v_b +
           0.5 * st.slow.k_bb * st.slow.u_b * st.slow.u_b;
  }
  /// What each partial of key k holds [J], summed over its strings and the two ways in which each of them
  /// swings: `to` from the first partial on, 0 behind the last. How many it has set, the partials of the
  /// string that has the most, or as many as there is room for; 0 for a key left out.
  ///
  /// A partial's energy is that of its swing between the string's two ends, m v^2 / 2 + k q^2 / 2, as seen
  /// from the end on the bridge. What the bridge's own motion gives the string is in none of them, so they
  /// add up to key_energy() only while the bridge is at rest; as a rule nearly.
  ///
  /// While the piano goes in blocks (in_blocks()) this is how it was at the edge where the strings' block
  /// under way began, 16 samples ago at most. That is near enough for a picture, and a question costs a sixth
  /// of one for the present sample: O(modes), and a change of coordinates for a string under its damper.
  int partial_energies(int k, std::span<double> to) const noexcept BDSM_NONBLOCKING {
    std::fill(to.begin(), to.end(), 0.0);
    int most = 0;
    for (int i = 0; i < unison(k); ++i)
      for (int pol = 0; pol < 2; ++pol) most = std::max(most, add_partial_energies(k, i, pol, to));
    return std::min(most, static_cast<int>(to.size()));
  }
  /// The mean force of key k's felt on unison string i over the last sample [N].
  [[nodiscard]] double felt_force(int k, int i) const noexcept BDSM_NONBLOCKING {
    const int c = keys_[k].contact[i];
    if (blocks_.inside()) return blocks_.force(contact_cluster(k), c);
    return substepped(k) ? groups_[k].mean_force(c) : contact_cluster(k).contact_state(c).force;
  }
  /// The unison strings of key k (0 for a key left out).
  [[nodiscard]] int unison(int k) const noexcept BDSM_NONBLOCKING {
    return keys_[k].present ? spec_.keys[k].key.unison : 0;
  }
  /// Key k's contact runs in sub-steps (PianoSpec's keys[k].key.substeps > 0).
  [[nodiscard]] bool substepped(int k) const noexcept BDSM_NONBLOCKING {
    return spec_.keys[k].key.substeps > 0;
  }
  /// The bridge segment on which unison string i of key k stands: on the stand-in the same for all of a key's
  /// strings, on a full board its own.
  [[nodiscard]] int segment(int k, int i = 0) const noexcept { return keys_[k].segment[i]; }
  /// The cluster index of string i of key k in a polarization (0 vertical, 1 horizontal): its place in the
  /// row order.
  [[nodiscard]] int string_index(int k, int i, int pol) const noexcept BDSM_NONBLOCKING {
    return keys_[k].string[i][pol];
  }
  /// That string. While the piano goes in blocks (in_blocks()) its motion here is an earlier one, and so are
  /// the hammers', the bridge's and the cluster's: leave_blocks() brings the present one.
  [[nodiscard]] const CBString<T>& string(int k, int i, int pol) const noexcept BDSM_NONBLOCKING {
    return strings_[string_index(k, i, pol)];
  }
  /// The cluster that holds key k's hammer and contacts: the piano's, or the key's fast one.
  [[nodiscard]] const Cluster<T>& contact_cluster(int k) const noexcept BDSM_NONBLOCKING {
    return substepped(k) ? fast_[k] : cluster_;
  }
  /// The index there of key k's contact with string i.
  [[nodiscard]] int contact_id(int k, int i) const noexcept { return keys_[k].contact[i]; }
  /// Key k's hammer: one mode without stiffness, its velocity positive toward the strings; in blocks an
  /// earlier one (string()). (Its position counts from its throw, for steps sample by sample only: nothing
  /// reads it.)
  [[nodiscard]] const ModalBank<T>& hammer(int k) const noexcept { return hammers_[k]; }
  /// The strings, polarizations counted singly.
  [[nodiscard]] int strings() const noexcept { return n_strings_; }
  /// The coupled step of strings, hammers and board; in blocks with an earlier motion (string()).
  [[nodiscard]] const Cluster<T>& cluster() const noexcept { return cluster_; }
  /// The bridge, and the board under it; in blocks with an earlier motion (string()).
  [[nodiscard]] const TwoAxisBridge<T>& bridge() const noexcept { return board_; }
  /// The network that rings above the board's modes.
  [[nodiscard]] const HighBandTail<T>& tail() const noexcept { return tail_; }
  /// The case, which knocks when keys, hammers and pedals land.
  [[nodiscard]] const CaseNoise<T>& case_noise() const noexcept { return case_; }
  /// The keys and the pedals: MIDI made into throws and dampers' ways.
  [[nodiscard]] const ControlLayer& control() const noexcept { return control_; }
  /// The dampers, where they are and how hard each presses; what the cluster has of it (applied()) is an
  /// earlier state in blocks.
  [[nodiscard]] const DamperDriver<T>& dampers() const noexcept { return dampers_; }
  /// The simple board it stands on; not ready() for a piano on a full board.
  [[nodiscard]] const StandinBoard& standin() const noexcept { return standin_; }
  /// The FDN's calibrated gain at channel j's mic [Pa per sqrt(W)] (0 without the network).
  [[nodiscard]] double fdn_gain(int j) const noexcept { return fdn_gain_[j]; }
  /// How many samples later than the board's the case's sound reaches channel j's mic.
  [[nodiscard]] int case_delay(int j) const noexcept { return case_delay_[j]; }

 private:
  // =========================================================================================================
  // Building
  // =========================================================================================================

  /// The strings in blocks of 16 samples (ADR-0017 3.3) on the board in blocks. That one's are of 4: for the
  /// simplified board's 80 modes they cost the least (board_blocks.hpp, "What it costs, and when it pays"),
  /// and for the live one's 2,400 too (live_body.hpp).
  using Blocks = ClusterBlocks<T, Below, 16>;
  /// A stretch of them, shared among threads.
  using BlockJobs = std::conditional_t<kLive, ClusterChunksJob<T, Below, 16>, ClusterBlocksJob<T, Below, 16>>;

  static constexpr int kMaxElements = BridgeKey<T>::kMaxElements;  ///< high-band elements at most
  static constexpr int kPolarizations = 2;                         ///< vertical, horizontal

  /// Where a string stands within its bridge row (the overview's order).
  enum class RowPart : std::uint8_t {
    damped,      ///< a host-rate string with a damper: hammer, damper and bridge ports
    undamped,    ///< a host-rate string without one: hammer and bridge ports
    substepped,  ///< a sub-stepped key's: its modes are its fast cluster's
  };

  /// One key's place in the piano: what the audio thread needs of it at a throw, a catch and a tick.
  struct Key {
    bool present = false;                         ///< the piano has it
    int segment[kMaxUnison] = {};                 ///< the bridge segment of each of its strings
    int string[kMaxUnison][kPolarizations] = {};  ///< its strings' cluster indices
    int contact[kMaxUnison] = {-1, -1, -1};       ///< its contacts, in contact_cluster()
    int hammer = -1;  ///< its hammer's number in blocks_ (hammer_of), -1 if it cannot strike there
    /// Moved out of reach (kAwayM): all while the hammer is held, the missed one while it flies una corda.
    bool away[kMaxUnison] = {};
    bool soft = false;    ///< its contacts have the una corda law
    ContactLaw law;       ///< the felt's law
    ContactLaw soft_law;  ///< and with the una corda pedal down
  };

  /// What a spec and its strings' table add up to (sizes_of).
  struct Sizes {
    int keys = 0;            ///< keys present
    int host_keys = 0;       ///< of them stepped at the host rate
    int strings = 0;         ///< strings, polarizations counted singly
    int host_strings = 0;    ///< of them at the host rate
    int layout_strings = 0;  ///< of those the layout's segments (in_layout())
    int layout_modes = 0;    ///< the modes of these
    int ports = 1;           ///< the widest string's ports, its bridge port included
    std::size_t fast_bytes =
        0;  ///< the arena bytes of the sub-stepped keys' own parts, and of strings of their own
  };

  /// What the strings stand on, and who hears it: the spec's stand-in, or a full board.
  struct Ground {
    BoardDescription d;               ///< the board as the channels hear it (heard())
    const FullBoard* full = nullptr;  ///< a full board, with a place for every string; null: the stand-in
    const LiveBoard* live = nullptr;  ///< the live board that `full` is written out from; null: another one
    VirtualMicSpec mics[kMaxBoardMics];  ///< the microphones of d
  };
  /// The spec's stand-in as the ground: `standin` describes it, its microphones are the spec's.
  static Ground ground_of(const PianoSpec& spec, const BoardDescription& standin) noexcept {
    Ground g;
    g.d = heard(standin);
    for (int m = 0; m < g.d.mics && m < kMaxBoardMics; ++m) g.mics[m] = spec.board.mics[m];
    return g;
  }
  /// A full board as the ground, and the live one that it is written out from, if it is that. Its microphones
  /// stand where its table was computed for.
  static Ground ground_of(const FullBoard& board, const LiveBoard* live = nullptr) noexcept {
    Ground g;
    g.d = heard(board.description());
    g.full = &board;
    g.live = live;
    for (int m = 0; m < g.d.mics && m < kMaxBoardMics; ++m) {
      const double* const at = board.mic_place_m(m);
      g.mics[m] = {at[0], at[1], at[2]};
    }
    return g;
  }
  /// f(full) with the live board `board` written out for every string as a full one, which lives in heap
  /// memory for the length of the call. Nothing if that cannot be done.
  template <class F>
  static void written_out(const LiveBoard& board, F&& f) noexcept {
    if (!board.ready()) return;
    const LiveAtEveryString every(board);
    HeapArena arena(FullBoard::required_bytes(every));
    FullBoard full;
    if (full.init_from(arena, every) == Status::ok) f(full);
  }
  /// The bridge segment on which string i of key k stands; -1: there is none.
  static int place_of(const PianoSpec& spec, const Ground& g, int k, int i) noexcept {
    const int asked = spec.keys[k].segment;
    if (g.full != nullptr) return asked >= 0 ? -1 : g.full->string_of(kLowestNote + k, i);
    return asked >= 0 ? asked : board_segment_of_note(g.d, kLowestNote + k);
  }
  /// invalid_field()'s part that is the same for every board.
  static const char* refused(const PianoSpec& spec, const Ground& g, int* key) noexcept {
    if (const char* f = bdsm::invalid_field(spec, key)) return f;
    if (invalid_board_field(g.d, spec.fs) != nullptr) return "board";
    if (g.d.mics < 1) return "mics";
    int first = -1;
    for (int k = 0; k < kKeys; ++k) {
      if (!spec.keys[k].present) continue;
      if (first < 0) first = k;
      if (key != nullptr) *key = k;
      if (const char* f = StringKey<T>::invalid_field(spec.keys[k].key)) return f;
      for (int i = 0; i < spec.keys[k].key.unison; ++i) {
        const int seg = place_of(spec, g, k, i);
        if (seg < 0 || seg >= g.d.segments) return "segment";
      }
      if (key != nullptr) *key = -1;
    }
    if (const char* f = BridgeKey<T>::invalid_field(bridge_view(spec, first), g.d)) return f;
    if (spec.case_noise && CaseNoise<T>::invalid_field(case_spec_of(spec, g)) != nullptr) return "case";
    return nullptr;
  }
  /// Some microphone hears the case more than kMaxCaseDelayS after the board.
  static bool case_too_late(const PianoSpec& spec, const Ground& g) noexcept {
    return spec.case_noise && delay_capacity(spec, case_spec_of(spec, g)) == 0;
  }
  /// The arena bytes of everything but the stand-in's own arrays; 0 for what refused() refuses.
  static std::size_t bytes_on(const PianoSpec& spec, const PianoStringTable& strings,
                              const Ground& ground) noexcept {
    const BoardDescription& d = ground.d;
    if (refused(spec, ground, nullptr) != nullptr) return 0;
    HighBandElement e[kMaxElements];
    const int ne = BridgeKey<T>::high_band_of(bridge_view(spec, first_key(spec)), d, e);
    const Sizes z = sizes_of(spec, strings);
    if (z.strings == 0) return 0;
    std::size_t b = TwoAxisBridge<T>::required_bytes(d, ne);
    if (spec.fdn && ne > 0)
      b += HighBandTail<T>::required_bytes(
          BridgeKey<T>::network_params(bridge_view(spec, first_key(spec)), d).board.modal_density_per_hz,
          spec.fs);
    if (z.layout_strings > 0) b += StringLayout<T>::required_bytes(layout_capacity(z));
    b += z.fast_bytes;  // the sub-stepped keys' strings, fast clusters and groups
    b += static_cast<std::size_t>(z.keys) * ModalBank<T>::required_bytes(1, 1);
    b += Cluster<T>::required_bytes(capacity(spec, z, d));
    if (spec.max_participants > 0) b += Captures::bytes_for(d.modes, ne);
    if (asks_for_blocks(spec, ground)) b += block_bytes(spec, strings, ground, ne, z);
    b += DamperDriver<T>::required_bytes(z.strings, spec.control.num_dampers);
    if (spec.case_noise) {
      const CaseNoiseSpec cs = case_spec_of(spec, ground);
      const std::size_t delay = delay_capacity(spec, cs);
      if (delay == 0) return 0;
      b += CaseNoise<T>::required_bytes(cs) + kChannels * Arena::bytes_for<double>(delay);
    }
    return b + 16 * Arena::kAlign;
  }

  /// The spec wants blocks, and there is a board in blocks to put under the strings: this type's own
  /// (`Below`), which a live piano makes from its live board and any other from the simplified one. A full
  /// board has none.
  static bool asks_for_blocks(const PianoSpec& spec, const Ground& g) noexcept {
    return spec.blocks && (kLive ? g.live != nullptr : g.full == nullptr);
  }
  /// The arena bytes of what build_blocks() builds.
  static std::size_t block_bytes(const PianoSpec& spec, const PianoStringTable& strings, const Ground& g,
                                 int elements, const Sizes& z) noexcept {
    const int ports = kPolarizations * g.d.segments;
    int rows = 0;
    std::size_t b = 0;
    if constexpr (kLive) {
      rows = Below::seats_for(*g.live);
      b = Below::required_bytes(*g.live, spec.board_ahead, std::max(spec.board_participants, 1)) +
          Arena::bytes_for<double>(static_cast<std::size_t>(rows));
    } else {
      // The board answers for all its segments, the strings' sums only for those on which strings stand.
      for (int seg = 0; seg < g.d.segments; ++seg)
        for (int k = 0; k < kKeys; ++k)
          if (spec.keys[k].present && place_of(spec, g, k, 0) == seg) {
            rows += kPolarizations;
            break;
          }
      b = Below::required_bytes(g.d.modes, ports, g.d.mics, elements);
    }
    b += Blocks::fixed_bytes(z.strings, z.strings / kPolarizations, rows, ports, z.keys);
    int most_own = 0;
    for (int k = 0; k < kKeys; ++k) {
      if (!spec.keys[k].present) continue;
      const StringKeySpec& ks = spec.keys[k].key;
      typename BlockKey<Blocks::kBlock>::Size key;
      key.felts = ks.unison, key.steps = ks.substeps > 0 ? ks.substeps : 1, key.points = ks.damper.ports();
      for (int i = 0; i < ks.unison; ++i)
        for (int pol = 0; pol < kPolarizations; ++pol) {
          const int modes = piano_bank_modes(strings.at(k, i, pol), spec.fs);
          key.partials[static_cast<std::size_t>(kPolarizations * i + pol)] = modes;
          b += Blocks::string_bytes(modes, key.steps, key.points);
          if (!spec.own_partials || key.points == 0) continue;
          const bool first = pol == 0 || !one_string(strings.at(k, i, 0), strings.at(k, i, pol));
          b += Blocks::own_bytes(modes, first);
          most_own = most_own < modes ? modes : most_own;
        }
      b += Blocks::key_bytes(key);
    }
    if (spec.own_partials) b += Arena::bytes_for<double>(static_cast<std::size_t>(z.strings));
    if (most_own > 0) b += Blocks::own_work_bytes(z.strings, most_own);
    if (spec.max_participants > 0) b += BlockJobs::required_bytes(z.strings, spec.max_participants);
    return b;
  }
  /// Two directions of a string's motion that are the same string to the last bit: the same partials, and the
  /// same felt on them. Their own partials under the damper are the same then.
  static bool one_string(const PianoString& a, const PianoString& b) noexcept {
    const auto same = [](std::span<const double> x, std::span<const double> y) noexcept {
      return std::equal(x.begin(), x.end(), y.begin(), y.end());
    };
    return same(a.freq_hz, b.freq_hz) && same(a.decay_per_s, b.decay_per_s) && same(a.mass_kg, b.mass_kg) &&
           same(a.boundary_kg, b.boundary_kg) && same(a.damper, b.damper) &&
           same(a.damper_rest, b.damper_rest) && a.damper_psi == b.damper_psi &&
           a.damper_rest_psi == b.damper_rest_psi && a.damper_full_kg_s == b.damper_full_kg_s;
  }

  /// The lowest key that the spec has (0 if it has none).
  static int first_key(const PianoSpec& spec) noexcept {
    for (int k = 0; k < kKeys; ++k)
      if (spec.keys[k].present) return k;
    return 0;
  }
  /// Key k as a BridgeKey with the piano's high band and network: whose checks, elements and network
  /// parameters are the piano's too. Without its damper, which a BridgeKey refuses.
  static BridgeKeySpec bridge_view(const PianoSpec& spec, int k) noexcept {
    BridgeKeySpec b;
    b.key = spec.keys[k].key;
    b.key.damper.has_damper = false;
    b.segment = 0;
    b.high_band = spec.high_band;
    b.high_band_rules = spec.high_band_rules;
    b.fdn = spec.fdn;
    b.fdn_params = spec.fdn_params;
    b.fdn_calibration = spec.fdn_calibration;
    b.mic_gain_per_pa = spec.mic_gain_per_pa;
    return b;
  }
  /// The case as the builder makes it: the spec's, at the piano's rate, heard by the board's mics, asleep
  /// where the piano's own gains put it below the bound.
  static CaseNoiseSpec case_spec_of(const PianoSpec& spec, const Ground& g) noexcept {
    CaseNoiseSpec c = spec.case_spec;
    c.fs = spec.fs;
    copy_board_mics(spec.board, c.bank);  // the air, and the stand-in's microphones
    c.bank.mic_count = g.d.mics;
    for (int m = 0; m < g.d.mics; ++m) c.bank.mics[m] = g.mics[m];
    const double scale = spec.case_gain * spec.mic_gain_per_pa * spec.output_gain;
    c.output_scale_fs_per_pa = scale > 0.0 ? scale : 1.0;
    return c;
  }
  /// The board with the mics the channels hear, at most kChannels of them: radiate() costs per mic.
  static BoardDescription heard(BoardDescription d) noexcept {
    if (d.mics <= kChannels) return d;
    const std::size_t n = static_cast<std::size_t>(kChannels) * static_cast<std::size_t>(d.modes);
    d.mics = kChannels;
    d.mic_accel = d.mic_accel.first(n);
    d.mic_vel = d.mic_vel.first(n);
    return d;
  }
  /// The mic channel j hears: mic j, or the board's only one.
  [[nodiscard]] static int mic_of(int j, int mics) noexcept { return j < mics ? j : mics - 1; }

  /// Samples the case's sound reaches mic m after the board's: the difference of their distances over the
  /// speed of sound, to the nearest sample; 0 for a mic nearer to the case (its sound is then late by that
  /// difference, since the board's is not delayed); -1 past kMaxCaseDelayS.
  static int case_delay_of(const PianoSpec& spec, const CaseNoiseSpec& cs, int m) noexcept {
    const VirtualMicSpec& mic = cs.bank.mics[m];
    const double r_case = std::hypot(mic.dx_m - cs.bank.centre_dx_m, mic.dy_m - cs.bank.centre_dy_m,
                                     mic.z_m - cs.bank.centre_z_m);
    const double r_board = std::sqrt(mic.dx_m * mic.dx_m + mic.dy_m * mic.dy_m + mic.z_m * mic.z_m);
    const double late_s = (r_case - r_board) / cs.bank.sound_speed_m_s;
    if (!(late_s <= kMaxCaseDelayS)) return -1;
    const double samples = std::floor(late_s * spec.fs + 0.5);
    return samples > 0.0 ? static_cast<int>(samples) : 0;
  }
  /// The case delay lines' length: a power of two above the longest delay; 0 with one past kMaxCaseDelayS.
  static std::size_t delay_capacity(const PianoSpec& spec, const CaseNoiseSpec& cs) noexcept {
    int longest = 0;
    for (int m = 0; m < cs.bank.mic_count; ++m) {
      const int d = case_delay_of(spec, cs, m);
      if (d < 0) return 0;
      longest = d > longest ? d : longest;
    }
    return std::bit_ceil(static_cast<std::size_t>(longest) + 1);
  }

  /// Whether a host-rate string with these ports goes into the layout, whose passes take so many at most. One
  /// with a pickup and both points of a damper has one too many: it gets storage of its own and steps by
  /// itself, slower and with the same arithmetic. (Pickups are for tests.)
  static constexpr bool in_layout(const PianoStringPorts& ports) noexcept {
    return ports.count + 1 <= StringLayout<T>::kMaxPorts;
  }
  /// Counts what a spec and its strings' table ask for: every arena size and capacity below follows from it.
  static Sizes sizes_of(const PianoSpec& spec, const PianoStringTable& strings) noexcept {
    Sizes z;
    for (int k = 0; k < kKeys; ++k) {
      if (!spec.keys[k].present) continue;
      const StringKeySpec& ks = spec.keys[k].key;
      const PianoStringPorts ports = PianoStringPorts::of(spec.pickups, ks.damper.ports());
      int modes = 0;
      std::size_t string_bytes = 0;
      for (int i = 0; i < ks.unison; ++i)
        for (int pol = 0; pol < kPolarizations; ++pol) {
          const int n = piano_bank_modes(strings.at(k, i, pol), spec.fs);
          modes += n;
          string_bytes += CBString<T>::required_bytes(n, ports.count);
        }
      ++z.keys;
      z.strings += kPolarizations * ks.unison;
      if (ks.substeps > 0) {
        z.fast_bytes += string_bytes + Cluster<T>::required_bytes(fast_capacity(ks.unison)) +
                        SubstepGroup<T>::required_bytes(modes, ks.substeps, ports.points * modes);
      } else {
        ++z.host_keys;
        z.host_strings += kPolarizations * ks.unison;
        if (in_layout(ports)) {
          z.layout_strings += kPolarizations * ks.unison;
          z.layout_modes += modes;
          z.ports = ports.count + 1 > z.ports ? ports.count + 1 : z.ports;
        } else {
          z.fast_bytes += string_bytes;
        }
      }
    }
    return z;
  }
  /// The room of the host-rate strings' layout: for those that go into it (in_layout()).
  static StringLayout<T>::Capacity layout_capacity(const Sizes& z) noexcept {
    typename StringLayout<T>::Capacity c;
    c.strings = z.layout_strings;
    c.modes = z.layout_modes;
    c.ports = z.ports;
    return c;
  }
  /// The piano's cluster: the board, a hammer bank and the contacts of each host-rate key, every string, a
  /// group per sub-stepped key; and the job path the spec asks for, its outputs in a trailing unit.
  static Cluster<T>::Capacity capacity(const PianoSpec& spec, const Sizes& z,
                                       const BoardDescription& d) noexcept {
    typename Cluster<T>::Capacity c;
    c.banks = 1 + z.host_keys;
    c.strings = z.strings;
    c.ports = z.host_keys + z.host_strings;  // a hammer's port, and one per string at its strike point
    c.junctions = 0;
    c.contacts = z.host_strings / kPolarizations;  // one felt per unison string, over both polarizations
    c.terms = 3 * c.contacts;
    c.host_ports = kPolarizations * d.segments;
    c.wide_ports = wide_ports(d);
    c.substep_groups = z.keys - z.host_keys;
    c.max_participants = spec.max_participants;
    add_range_room(c, spec.board_ranges);
    c.trailing_units = spec.max_participants > 0 ? 1 : 0;
    return c;
  }
  /// A sub-stepped key's fast cluster: its hammer, its strings (unattached there) and its contacts.
  static Cluster<T>::Capacity fast_capacity(int unison) noexcept {
    typename Cluster<T>::Capacity c;
    c.banks = 1;
    c.strings = kPolarizations * unison;
    c.ports = 1 + kPolarizations * unison;
    c.junctions = 0;
    c.contacts = unison;
    c.terms = 3 * unison;
    c.host_ports = 0;
    c.max_participants = 0;
    return c;
  }

  /// Where in its bridge row a string of key k stands.
  [[nodiscard]] RowPart part_of(int k) const noexcept {
    const StringKeySpec& ks = spec_.keys[k].key;
    if (ks.substeps > 0) return RowPart::substepped;
    return ks.damper.has_damper ? RowPart::damped : RowPart::undamped;
  }
  /// visit(k, i, pol) for every string in the order of the bridge's rows (the overview): the vertical rows,
  /// then the horizontal ones; in a row its parts in RowPart's order, each in key and unison order. Stops at
  /// the first Status that is not ok and returns it.
  template <class Visit>
  Status in_row_order(int segments, Visit&& visit) const noexcept {
    for (int pol = 0; pol < kPolarizations; ++pol)
      for (int seg = 0; seg < segments; ++seg)
        for (const RowPart part : {RowPart::damped, RowPart::undamped, RowPart::substepped})
          for (int k = 0; k < kKeys; ++k) {
            if (!keys_[k].present || part_of(k) != part) continue;
            for (int i = 0; i < unison(k); ++i)
              if (keys_[k].segment[i] == seg)
                if (const Status s = visit(k, i, pol); s != Status::ok) return s;
          }
    return Status::ok;
  }

  /// What every init() does before anything else: the piano is not ready, and no executor is bound to it. The
  /// executor's workers may still look at the last job, so this waits for them, and only then may a part be
  /// carved again, or the arena of the last init() go.
  void give_up() noexcept {
    ready_ = false;
    unbind_executor();
    if constexpr (kLive) unbind_board_executor();
    block_jobs_.reset();
    blocks_.release();
    jobs_ = AssemblyJobs{};
  }
  /// init()'s last part, on the board `g`: the checks, every part, ready().
  Status init_on(Arena& arena, const PianoSpec& spec, const PianoStringTable& strings,
                 const Ground& g) noexcept {
    if (refused(spec, g, nullptr) != nullptr) return Status::invalid_argument;
    if (const Status s = build(arena, spec, strings, g); s != Status::ok) return s;
    ready_ = true;
    return Status::ok;
  }
  /// Every part again, in the arena (init_on()).
  Status build(Arena& arena, const PianoSpec& spec, const PianoStringTable& table, const Ground& g) noexcept {
    const BoardDescription& d = g.d;
    spec_ = spec;
    books_ = PianoBooks{};
    prev_gross_ = 0.0;
    linger_looks_ = 0.0;
    still_ = false;
    wake();
    in_flight_[0] = in_flight_[1] = 0;
    for (bool& h : held_) h = false;
    for (double& p : pedal_) p = 0.0;
    for (Key& key : keys_) key = Key{};
    captures_ = Captures{};
    const double fs = spec.fs;
    const Sizes z = sizes_of(spec, table);

    // 1. The board, its high band and the network.
    const BridgeKeySpec view = bridge_view(spec, first_key(spec));
    HighBandElement elements[kMaxElements];
    const int ne = BridgeKey<T>::high_band_of(view, d, elements);
    if (Status s = board_.init(arena, d, fs,
                               std::span<const HighBandElement>(elements, static_cast<std::size_t>(ne)));
        s != Status::ok)
      return s;
    tail_.drop();  // the network of an earlier init(), whose arena may be gone
    for (double& gain : fdn_gain_) gain = 0.0;
    if (spec.fdn && ne > 0) {
      if (Status s = tail_.init(arena, ne, fs, BridgeKey<T>::network_params(view, d)); s != Status::ok)
        return s;
      for (int j = 0; j < kChannels; ++j)
        fdn_gain_[j] = high_band_mic_gain(d, mic_of(j, d.mics), tail_.network().modal_density_per_hz(),
                                          spec.fdn_calibration);
    }

    // 2. Every string's place: its cluster index, in row order.
    for (int k = 0; k < kKeys; ++k) {
      keys_[k].present = spec.keys[k].present;
      if (!keys_[k].present) continue;
      for (int i = 0; i < unison(k); ++i) keys_[k].segment[i] = place_of(spec, g, k, i);
    }
    n_strings_ = 0;
    (void)in_row_order(d.segments, [&](int k, int i, int pol) {
      keys_[k].string[i][pol] = n_strings_++;
      return Status::ok;
    });

    // 3. The strings, in that order, so that a row's host-rate strings are neighbors in the layout; a
    //    sub-stepped key's are stored apart, at its fast rate.
    if (z.layout_strings > 0)
      if (Status s = layout_.init(arena, layout_capacity(z)); s != Status::ok) return s;
    if (Status s = in_row_order(
            d.segments,
            [&](int k, int i, int pol) { return build_string(arena, table.at(k, i, pol), k, i, pol); });
        s != Status::ok)
      return s;

    // 4. The cluster: the board, then the keys' hammers and groups, the strings in row order, the contacts.
    if (Status s = cluster_.init(arena, capacity(spec, z, d), fs); s != Status::ok) return s;
    if (spec.max_participants > 0)
      if (Status s = captures_.init(arena, d.modes, ne); s != Status::ok) return s;
    board_bank_ = cluster_.add_bank(&board_.board());
    if (board_bank_ < 0) return Status::out_of_memory;  // no room for its ports: capacity()'s wide_ports
    int hammer_bank[kKeys];
    int group[kKeys];
    for (int k = 0; k < kKeys; ++k)
      if (keys_[k].present)
        if (Status s = build_hammer(arena, k, hammer_bank[k], group[k]); s != Status::ok) return s;
    if (Status s = in_row_order(d.segments,
                                [&](int k, int i, int pol) { return attach_string(k, i, pol, group[k]); });
        s != Status::ok)
      return s;
    for (int k = 0; k < kKeys; ++k)
      if (keys_[k].present)
        if (Status s = add_contacts(k, hammer_bank[k]); s != Status::ok) return s;

    // 5. The dampers, each on every string of its key, driven through the cluster's host updates.
    if (Status s = build_dampers(arena); s != Status::ok) return s;

    if (Status s = ask_board_ranges(cluster_, board_bank_, spec.board_ranges); s != Status::ok) return s;
    if (Status s = cluster_.prepare(); s != Status::ok) return s;  // prepares the fast clusters too
    for (int k = 0; k < kKeys; ++k)
      if (keys_[k].present) rest_hammer(k);

    if (Status s = build_blocks(arena, g); s != Status::ok) return s;

    // 6. How loud what it holds can become, and how often it asks: the hold in whole control ticks, at least
    //    one.
    //    A gain of 0 counts as 1, as for the case: an output that is off says nothing about the piano.
    const int mics[kChannels] = {mic_of(0, d.mics), mic_of(1, d.mics)};
    const double gain = spec.mic_gain_per_pa * spec.output_gain;
    loudness_ = piano_loudness(d, mics, tail_.ready() ? &tail_.network() : nullptr, fdn_gain_,
                               gain > 0.0 ? gain : 1.0, fs, spec.sleep_bound_dbfs);
    const double ticks = std::ceil(spec.sleep_hold_s * fs / kControlPeriod);
    look_in_ = hold_ticks_ = ticks > 1.0 ? static_cast<int>(ticks) : 1;

    // 7. The case, and MIDI.
    if (Status s = build_case(arena, spec, g); s != Status::ok) return s;
    return control_.configure(spec.control, fs);
  }

  /// String i of key k in polarization pol from its table row: in the layout at the host rate (in_layout()),
  /// or in the arena at the key's fast rate.
  Status build_string(Arena& arena, const PianoString& row, int k, int i, int pol) noexcept {
    if (bdsm::invalid_field(row) != nullptr) return Status::invalid_argument;
    const StringKeySpec& ks = spec_.keys[k].key;
    const PianoStringPorts ports = PianoStringPorts::of(spec_.pickups, ks.damper.ports());
    const int modes = piano_bank_modes(row, spec_.fs);
    CBString<T>& str = strings_[keys_[k].string[i][pol]];
    const Status s = ks.substeps > 0    ? str.init(arena, modes, ports.count, ks.substeps * spec_.fs)
                     : in_layout(ports) ? str.init(layout_, modes, ports.count, spec_.fs)
                                        : str.init(arena, modes, ports.count, spec_.fs);
    if (s != Status::ok) return s;
    return configure_piano_string(str, row, ports, spec_.fs, ks.damper.compensate_warping);
  }

  /// Key k's hammer, a rigid body, in the cluster its contacts run in: the piano's (its bank index into
  /// `bank`), or a fast cluster built here with the key's strings, registered with the piano's as group
  /// `group`.
  Status build_hammer(Arena& arena, int k, int& bank, int& group) noexcept {
    const StringKeySpec& ks = spec_.keys[k].key;
    const int K = ks.substeps;
    const double rate = K > 0 ? K * spec_.fs : spec_.fs;
    ModalBank<T>& hammer = hammers_[k];
    if (Status s = hammer.init(arena, 1, 1, rate); s != Status::ok) return s;
    ModeCoeffs c;
    if (Status s = design_rigid_body(ks.hammer.mass_kg, rate, c); s != Status::ok) return s;
    hammer.set_mode(0, c);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    bank = group = -1;
    if (K == 0) {
      bank = cluster_.add_bank(&hammer);
      return bank < 0 ? Status::out_of_memory : Status::ok;
    }
    Cluster<T>& fast = fast_[k];
    if (Status s = fast.init(arena, fast_capacity(ks.unison), rate); s != Status::ok) return s;
    int modes = 0;
    for (int i = 0; i < ks.unison; ++i)
      for (int pol = 0; pol < kPolarizations; ++pol) modes += string(k, i, pol).bank().modes();
    if (Status s = groups_[k].init(arena, &fast, K, modes, ks.damper.ports() * modes); s != Status::ok)
      return s;
    bank = fast.add_bank(&hammer);
    // The fast cluster numbers its strings as a BridgeKey's does: unison string i's vertical polarization
    // 2 i, its horizontal one 2 i + 1.
    for (int i = 0; i < ks.unison; ++i)
      for (int pol = 0; pol < kPolarizations; ++pol)
        if (fast.add_string(&strings_[keys_[k].string[i][pol]]) != fast_string(i, pol))
          return Status::out_of_memory;
    group = cluster_.add_substep_group(&groups_[k]);
    return bank < 0 || group < 0 ? Status::out_of_memory : Status::ok;
  }
  /// The index of string i's polarization in its key's fast cluster.
  [[nodiscard]] static constexpr int fast_string(int i, int pol) noexcept { return kPolarizations * i + pol; }

  /// Hang string i of key k on its bridge row, weight 1: the vertical polarization on v_k, the horizontal on
  /// h_k (ADR-0002 4.3). The cluster numbers strings as they come, which is their place already.
  Status attach_string(int k, int i, int pol, int group) noexcept {
    const int seg = keys_[k].segment[i];
    const int port = pol == 0 ? board_.vertical_port(seg) : board_.horizontal_port(seg);
    const int place = keys_[k].string[i][pol];
    const int s = substepped(k)
                      ? cluster_.add_substep_string(group, fast_string(i, pol), board_bank_, port, 1.0)
                      : cluster_.add_string(&strings_[place], board_bank_, port, 1.0);
    return s == place ? Status::ok : Status::out_of_memory;
  }

  /// Key k's felts: one contact per unison string, between the hammer and both polarizations at the strike
  /// point (TwoAxisBridge::hammer_row, which carries the hammer's tilt).
  Status add_contacts(int k, int hammer_bank) noexcept {
    const HammerSpec& h = spec_.keys[k].key.hammer;
    Key& key = keys_[k];
    Cluster<T>& cc = contacts_of(k);
    key.law = h.felt_law();
    key.soft_law = soft_law(k, spec_.una_corda_felt_scale);
    const int hammer_port = cc.bank_port(hammer_bank, 0);
    for (int i = 0; i < unison(k); ++i) {
      const int v = cc.string_port(substepped(k) ? fast_string(i, 0) : key.string[i][0], 0);
      const int hz = cc.string_port(substepped(k) ? fast_string(i, 1) : key.string[i][1], 0);
      Term row[3];
      TwoAxisBridge<T>::hammer_row(hammer_port, v, hz, h.horizontal_fraction, row);
      key.contact[i] = cc.add_contact(row, key.law);
      if (key.contact[i] < 0) return Status::out_of_memory;
    }
    return Status::ok;
  }

  /// The felt of key k's hammer where a shifted one strikes: the normal felt with `scale` times its force.
  [[nodiscard]] ContactLaw soft_law(int k, double scale) const noexcept BDSM_NONBLOCKING {
    HammerSpec soft = spec_.keys[k].key.hammer;
    soft.felt_force_1mm_n *= scale;
    return soft.felt_law();
  }

  /// The strings' and the board's tables for blocks, where the piano can have them. A piano whose dampers do
  /// not all keep their touches (at rates below 44.1 kHz) is refused by them: it then goes sample by sample,
  /// blocks_ready() false.
  Status build_blocks(Arena& arena, const Ground& g) noexcept {
    if (!asks_for_blocks(spec_, g)) return Status::ok;
    if constexpr (kLive) {
      board_participants_ = spec_.board_participants;
      if (Status s = board_blocks_.init(arena, *g.live, spec_.board_ahead, std::max(board_participants_, 1));
          s != Status::ok)
        return s;
      end_force_ = arena.alloc<double>(static_cast<std::size_t>(board_blocks_.seats()));
      if (arena.failed()) return Status::out_of_memory;
    } else {
      if (Status s = board_blocks_.init(arena, BridgeSource<T>(board_, g.d)); s != Status::ok) return s;
    }
    // The strengths at which the dampers are to rest, by strings: the product that the driver makes of the
    // same two numbers (DamperDriver), so that its bits are found again.
    std::span<double> resting;
    if (spec_.own_partials) resting = arena.alloc<double>(static_cast<std::size_t>(n_strings_));
    for (std::size_t i = 0; i < resting.size(); ++i)
      resting[i] = spec_.own_partials_strength * dampers_.full(static_cast<int>(i));
    const Status s = blocks_.init(arena, cluster_, board_blocks_, kAwayM, resting);
    if (s != Status::ok) return s == Status::invalid_argument ? Status::ok : s;
    for (int k = 0; k < kKeys; ++k)
      if (keys_[k].present) keys_[k].hammer = blocks_.hammer_of(contact_cluster(k), keys_[k].contact[0]);
    return spec_.max_participants > 0 ? block_jobs_.init(arena, blocks_, spec_.max_participants) : Status::ok;
  }
  /// The damper driver over the control layer's dampers, each engaged on every string of its key.
  Status build_dampers(Arena& arena) noexcept {
    const int n = spec_.control.num_dampers;
    if (Status s = dampers_.init(arena, cluster_, n > 0 ? n_strings_ : 0, n); s != Status::ok) return s;
    cluster_.set_string_commit_hook(nullptr, nullptr);
    if (n == 0) return Status::ok;
    for (int damper = 0; damper < n; ++damper) {
      const int k = spec_.control.damper_key[damper] - kLowestNote;
      if (!keys_[k].present) continue;
      for (int i = 0; i < unison(k); ++i)
        for (int pol = 0; pol < kPolarizations; ++pol) {
          const int s = keys_[k].string[i][pol];
          // The string's own c, as configure_piano_string left it: its damper's at rest.
          if (Status st = dampers_.add_string(damper, s, &strings_[s], strings_[s].dashpot());
              st != Status::ok)
            return st;
        }
    }
    dampers_.attach();
    return Status::ok;
  }

  /// The case, where the spec has one, and the delay from it to each channel's mic.
  Status build_case(Arena& arena, const PianoSpec& spec, const Ground& g) noexcept {
    case_.drop();  // the case of an earlier init(), whose arena may be gone
    has_case_ = spec.case_noise;
    delay_mask_ = delay_at_ = 0;
    for (int j = 0; j < kChannels; ++j) {
      delay_[j] = {};
      case_delay_[j] = 0;
    }
    if (!has_case_) return Status::ok;
    const CaseNoiseSpec cs = case_spec_of(spec, g);
    const std::size_t length = delay_capacity(spec, cs);
    if (length == 0) return Status::invalid_argument;
    if (Status s = case_.init(arena, cs); s != Status::ok) return s;
    for (int j = 0; j < kChannels; ++j) {
      delay_[j] = arena.alloc<double>(length);
      case_delay_[j] = case_delay_of(spec, cs, mic_of(j, cs.bank.mic_count));
    }
    delay_mask_ = length - 1;
    return arena.failed() ? Status::out_of_memory : Status::ok;
  }

  // =========================================================================================================
  // Events and ticks
  // =========================================================================================================

  /// contact_cluster(), to write to.
  [[nodiscard]] Cluster<T>& contacts_of(int k) noexcept BDSM_NONBLOCKING {
    return substepped(k) ? fast_[k] : cluster_;
  }
  /// Key k's hammer flies from now on, or (`on` false) it does no longer: the bit that in_flight() reads.
  void set_in_flight(int k, bool on) noexcept BDSM_NONBLOCKING {
    const std::uint64_t bit = std::uint64_t{1} << (static_cast<unsigned>(k) % 64U);
    if (on)
      in_flight_[k / 64] |= bit;
    else
      in_flight_[k / 64] &= ~bit;
  }

  /// How far contact i of key k is really closed [m]: negative, its string's distance from the felt. A
  /// contact moved out of reach has kAwayM added back.
  [[nodiscard]] double compression(int k, int i) const noexcept BDSM_NONBLOCKING {
    const double d = contact_cluster(k).contact_state(keys_[k].contact[i]).compression;
    return keys_[k].away[i] ? d + kAwayM : d;
  }
  /// Contact i of key k at compression d [m], within reach or moved out of it.
  void set_compression(int k, int i, double d, bool away) noexcept BDSM_NONBLOCKING {
    keys_[k].away[i] = away;
    contacts_of(k).set_contact_compression(keys_[k].contact[i], away ? d - kAwayM : d);
  }

  /// Key k's hammer held below its strings: every string at its gap past the catch distance and out of reach,
  /// the normal felt, no motion.
  void rest_hammer(int k) noexcept BDSM_NONBLOCKING {
    Key& key = keys_[k];
    Cluster<T>& cc = contacts_of(k);
    const double rest = spec_.keys[k].key.hammer.catch_distance_m;
    for (int i = 0; i < unison(k); ++i) {
      set_compression(k, i, -rest - spec_.keys[k].hammer_gap_m[i], true);
      if (key.soft) (void)cc.set_contact_law(key.contact[i], key.law);
    }
    key.soft = false;
    hammers_[k].set_state(0, 0.0, 0.0);
    set_in_flight(k, false);
  }

  /// A note-on (ControlLayer's on_throw): the damper off the strings, the hammer thrown, the key on its
  /// punching, all at this sample.
  void note_on(const HammerThrow& t) noexcept BDSM_NONBLOCKING {
    const int k = key_of(t.key);
    if (k < 0) return;
    still_ = false;
    const bool slept = asleep_;
    wake();
    // Also on the very first sample, whose tick is still to come: else the hammer would fly in the cluster
    // and be taken over from there, and its next blows would end in other digits than after enter_blocks().
    if (slept || cluster_.sample_time() == 0) go_in_blocks_at_rest();
    if (blocks_.inside() && keys_[k].hammer >= 0) {
      if (t.damper >= 0) (void)dampers_.set_engagement(t.damper, 0.0);  // the cluster takes it later
      throw_in_blocks(k, t.speed_mps, t.una_corda);
    } else {
      leave_blocks();
      if (t.damper >= 0) (void)dampers_.lift_now(t.damper);
      throw_hammer(k, t.speed_mps, t.una_corda);
    }
    if (has_case_ && spec_.key_bottoming)
      (void)case_.key_bottom(t.key, case_.spec().key_speed_for_hammer(t.speed_mps));
  }

  /// Throw key k's hammer at `speed` [m/s] (the overview), from wherever it is: one still in flight is taken
  /// back and thrown again. `una_corda`: the shifted hammer. The books take the kinetic energy it gets, less
  /// what the old throw still held in the hammer and in felts it was pressing.
  void throw_hammer(int k, double speed, bool una_corda) noexcept BDSM_NONBLOCKING {
    Key& key = keys_[k];
    Cluster<T>& cc = contacts_of(k);
    ModalBank<T>& hammer = hammers_[k];
    const int u = unison(k);
    // 1. What this throw takes away: the hammer's motion, and the potential of felts still compressed under
    //    the law they were compressed with.
    double before = kinetic_energy(hammer);
    for (int i = 0; i < u; ++i) {
      const int c = key.contact[i];
      before += cc.contact_law(c).potential(cc.contact_state(c).compression);
    }
    // 2. The strings it is to strike: all, or with the pedal down all but the leftmost of several.
    const int first = una_corda && u > 1 ? 1 : 0;
    double nearest = -std::numeric_limits<double>::infinity();
    for (int i = first; i < u; ++i) nearest = std::fmax(nearest, compression(k, i));
    // 3. The hammer moves as one body, so every compression shifts alike, the nearest string to two samples
    //    of travel away. A missed string goes out of reach. Every contact is open after this.
    const double gap = 2.0 * speed / spec_.fs;
    for (int i = 0; i < u; ++i) set_compression(k, i, compression(k, i) - nearest - gap, i < first);
    // 4. The felt it meets them with, now that no felt stores energy. A shifted hammer's is given anew at
    //    every throw, because set_una_corda_felt() may have changed it since the last.
    if (una_corda || key.soft) {
      for (int i = 0; i < u; ++i)
        (void)cc.set_contact_law(key.contact[i], una_corda ? key.soft_law : key.law);
      key.soft = una_corda;
    }
    hammer.set_state(0, 0.0, speed);
    set_in_flight(k, true);
    books_.thrown += kinetic_energy(hammer) - before;
  }
  /// The same throw for strings in blocks (ClusterBlocks::strike), which lift the key's damper with it.
  void throw_in_blocks(int k, double speed, bool una_corda) noexcept BDSM_NONBLOCKING {
    Key& key = keys_[k];
    const int u = unison(k);
    const int missed = una_corda && u > 1 ? 1 : 0;
    books_.thrown += blocks_.strike(key.hammer, speed, missed, una_corda ? key.soft_law : key.law);
    // What the cluster has to know if the motion comes back to it while the hammer flies.
    for (int i = 0; i < u; ++i) {
      key.away[i] = i < missed;
      if (una_corda || key.soft)
        (void)contacts_of(k).set_contact_law(key.contact[i], una_corda ? key.soft_law : key.law);
    }
    key.soft = una_corda;
    set_in_flight(k, true);
  }
  /// A hammer's kinetic energy [J], from what its bank holds: a float bank rounds the speed and the mass, and
  /// the books must take what the cluster has.
  [[nodiscard]] static double kinetic_energy(const ModalBank<T>& hammer) noexcept BDSM_NONBLOCKING {
    const double v = hammer.velocity(0);
    return 0.5 * hammer.mass(0) * v * v;
  }

  /// A control tick (ControlLayer's on_tick), before the sample it falls on: every damper's engagement for
  /// the next kControlPeriod samples (the step commits those that changed; asleep there is none, and they are
  /// committed here), the pedals' landings, and at every hold_ticks_-th tick a look at what is left. Audit:
  /// that of the call.
  template <bool Audit>
  void tick(const ControlFrame& f) noexcept BDSM_NONBLOCKING {
    const int n = f.num_dampers < dampers_.dampers() ? f.num_dampers : dampers_.dampers();
    for (int d = 0; d < n; ++d) {
      const int k = spec_.control.damper_key[d] - kLowestNote;
      (void)dampers_.set_engagement(d, held_[k] ? 0.0 : f.engagement[d]);
      if (blocks_.inside()) set_felts_in_blocks(k);
    }
    // A pedal on its way down has not reached the dampers yet: some milliseconds in which their strings can
    // get ready one after the other.
    bool soon = false;
    for (int i = 0; i < f.num_pedals; ++i)
      soon = soon || (spec_.control.pedals[i].role == PedalRole::lift && f.pedal_goal[i] > 0.0);
    blocks_.expect_dampers(soon);
    if (has_case_ && spec_.pedal_lyre) land_pedals(f);
    if (!asleep_ && spec_.sleep && --look_in_ <= 0) look<Audit>();
    // No step commits what a sleeping piano's dampers were given, from the tick on at which it falls asleep.
    if (asleep_) (void)cluster_.apply_host_updates();
  }

  /// Key k's damper as strong as its driver now has it, on each of its strings, for the block that begins at
  /// this tick. (The cluster has it staged, and takes it when the motion comes back: leave_blocks.)
  void set_felts_in_blocks(int k) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < unison(k); ++i)
      for (int pol = 0; pol < kPolarizations; ++pol) {
        const int s = keys_[k].string[i][pol];
        (void)blocks_.set_damper(s, dampers_.wanted(s));
      }
  }

  /// Whether what the piano holds can still be heard (piano_sleep.hpp), and if two looks in a row said no,
  /// hold_ticks_ apart, to sleep (the overview); if it is to linger, after as many more as that takes.
  /// Between two looks nothing can have come back: only a throw brings energy, and a second look finds the
  /// energy of any that came and went. What the strings and the board lost between the two may still be on
  /// its way to the network, so the second counts what the first found (piano_sleep.hpp, "The filter between
  /// them"). The energy takes a pass over every mode, so it is asked for only when nothing plainer says that
  /// the piano sounds: a hammer in flight, or the last sample. And in blocks a bound on it has to do
  /// (ClusterBlocks::energy_at_most), since the energy itself would take longer than some buffers are long.
  /// Under an audit the bound decides too, so that the piano falls asleep at the same tick; but then nobody
  /// waits for a buffer, and the books get the energy itself.
  template <bool Audit>
  void look() noexcept BDSM_NONBLOCKING {
    look_in_ = hold_ticks_;
    bool silent = false;
    if ((in_flight_[0] | in_flight_[1]) == 0 && heard_ <= loudness_.silence) {
      const double now = blocks_.inside() ? blocks_.energy_at_most() : coupled_energy();
      // (Written so that a `now` that is not a number stays one, and is loud.)
      const double coupled = was_silent_ && looked_ > now ? looked_ : now;
      silent = loudness_.silent(coupled, network_energy());
      looked_ = now;
    }
    if (!silent) lingered_ = 0.0;
    if (silent && was_silent_ && ++lingered_ > linger_looks_)
      fall_asleep((Audit ? coupled_energy() : looked_) + network_energy());
    was_silent_ = silent;
  }
  /// Everything but the case to rest, what it held [J] booked as lost, and no step until the next throw.
  void fall_asleep(double held) noexcept BDSM_NONBLOCKING {
    books_.slept += held;
    still_strings();
    asleep_ = true;
  }
  /// The piano steps again, from rest if it slept (a throw, a new beginning, or one that is not to sleep any
  /// more). The looks begin anew: two more must find it silent.
  void wake() noexcept BDSM_NONBLOCKING {
    asleep_ = was_silent_ = false;
    heard_ = lingered_ = 0.0;
  }

  /// Every damper on its strings. One that reaches the bridge has updated the bridge's block in place when it
  /// moved, which leaves that update's rounding in it: the block is built again from the strings as they then
  /// stand. One that keeps its touches (ADR-0016), as all do in a piano that goes in blocks, is not in the
  /// block at all: that is still the one that was built, and to build it again would take 0.16 s on the live
  /// board (2026-12-27), on the audio thread of a host that resets there.
  void lay_dampers() noexcept BDSM_NONBLOCKING {
    for (int d = 0; d < dampers_.dampers(); ++d) (void)dampers_.set_engagement(d, 1.0);
    (void)cluster_.apply_host_updates();
    if (cluster_.host_updates() > 0) (void)cluster_.refresh_hosts();
  }

  /// The pedals that reached a stop since the last tick, as impacts into the case. A pedal's position runs
  /// from 0 (up) to 1 (down); the control layer smooths the sustain pedal's, so it only approaches its ends,
  /// and a pedal counts as landed within kPedalStop of one. Its speed is the position's rate times the
  /// pedal's travel, at most pedal_max_speed_mps.
  void land_pedals(const ControlFrame& f) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < f.num_pedals; ++i) {
      const double now = f.pedal_position[i];
      const double before = pedal_[i];
      pedal_[i] = now;
      const bool down = before < 1.0 - kPedalStop && now >= 1.0 - kPedalStop;
      const bool up = before > kPedalStop && now <= kPedalStop;
      if (!down && !up) continue;
      still_ = false;
      const double rate = std::fabs(now - before) * spec_.fs / kControlPeriod;
      (void)case_.pedal_impact(case_pedal(spec_.control.pedals[i].role), down,
                               std::fmin(rate * spec_.pedal_travel_m, spec_.pedal_max_speed_mps));
    }
  }
  /// The case's pedal of a role (CaseNoiseSpec::pedals: left, middle, right).
  [[nodiscard]] static int case_pedal(PedalRole role) noexcept BDSM_NONBLOCKING {
    switch (role) {
      case PedalRole::shift:
        return 0;
      case PedalRole::sostenuto:
        return 1;
      case PedalRole::lift:
        return 2;
    }
    return 2;
  }

  /// Strings, board, network and hammers at rest, each hammer back at the catch distance; nothing booked
  /// (falling asleep, and the clears).
  void still_strings() noexcept BDSM_NONBLOCKING {
    blocks_.drop();
    for (int k = 0; k < kKeys; ++k)
      if (keys_[k].present) rest_hammer(k);
    cluster_.rest();
    board_.drive().reset();
    board_.reset_radiation();
    if (tail_.ready()) tail_.clear();
    prev_gross_ = 0.0;
  }
  /// Everything at rest, the case too (clear(), reset()); nothing booked.
  void clear_motion() noexcept BDSM_NONBLOCKING {
    still_strings();
    if (has_case_) {
      case_.reset();
      for (const std::span<double>& line : delay_)
        for (double& x : line) x = 0.0;
    }
    still_ = true;
  }

  // =========================================================================================================
  // Samples
  // =========================================================================================================

  /// The control layer's sink for one process() call: what each event, tick and stretch of samples does to
  /// the piano. It lives on the audio thread's stack for the call.
  template <bool Audit>
  struct Player {
    Piano* piano;               ///< the piano
    float* out[kChannels];      ///< the call's channels, each nullable
    const PianoTelemetry* tel;  ///< the call's recordings, or null

    /// `count` samples with nothing in between, from `offset` on in the call's buffers.
    void render(int offset, int count) noexcept BDSM_NONBLOCKING {
      piano->template render<Audit>(out, tel, offset, count);
    }
    /// A hammer leaves its key.
    void on_throw(const HammerThrow& t) noexcept BDSM_NONBLOCKING { piano->note_on(t); }
    /// A key goes up. Nothing to do for the piano: its damper comes down over the next ticks (on_tick).
    void on_release(const KeyRelease& /*r*/) noexcept BDSM_NONBLOCKING {}
    /// All sound off: everything still at once.
    void on_sound_off(std::int64_t /*time*/) noexcept BDSM_NONBLOCKING { piano->clear(); }
    /// A control tick: where the dampers and the pedals are now.
    void on_tick(const ControlFrame& f) noexcept BDSM_NONBLOCKING { piano->template tick<Audit>(f); }
  };

  /// `count` samples (1 to kControlPeriod: the control layer stops at every tick) with nothing in between,
  /// sample s of them at offset + s in the call's buffers: the strings, the board and the network (play, or
  /// sleep_through), then the case and the channels.
  template <bool Audit>
  void render(float* const* out, const PianoTelemetry* tel, int offset, int count) noexcept BDSM_NONBLOCKING {
    still_ = false;
    double mix[kChannels][kControlPeriod];
    bool with_case = false;  // the case is in the mix already
    if (asleep_)
      sleep_through(mix, tel, offset, count);
    else
      with_case = play<Audit>(mix, tel, offset, count);
    if (!with_case) hear(mix, count - 1);
    if (has_case_ && !with_case) {
      mix_case<Audit>(mix, tel, offset, 0, count);
    } else if (!has_case_ && tel != nullptr) {
      for (double* const silent : tel->case_noise)
        for (int s = 0; silent != nullptr && s < count; ++s) silent[offset + s] = 0.0;
    }
    const double gain = spec_.mic_gain_per_pa * spec_.output_gain;
    for (int j = 0; j < kChannels; ++j)
      if (out[j] != nullptr)
        for (int s = 0; s < count; ++s) out[j][offset + s] = static_cast<float>(gain * mix[j][s]);
  }

  /// How loud sample s of the mix is, before the case: what look() goes by.
  void hear(const double (*mix)[kControlPeriod], int s) noexcept BDSM_NONBLOCKING {
    heard_ =
        spec_.mic_gain_per_pa * spec_.output_gain * std::fmax(std::fabs(mix[0][s]), std::fabs(mix[1][s]));
  }

  /// The samples of a stretch, strings, board and network: the overview's sample loop, as a job where an
  /// executor is bound, each channel's share into `mix` [Pa]. True if the case is in it already, and the
  /// last sample heard without it (a job in blocks, BlockHooks).
  template <bool Audit>
  bool play(double (*mix)[kControlPeriod], const PianoTelemetry* tel, int offset,
            int count) noexcept BDSM_NONBLOCKING {
    int s = 0;
    if (blocks_.ready() && goes_in_blocks()) return play_blocks<Audit>(mix, tel, offset, count);
    if (executor_bound()) {
      hooks_.tel = tel;
      hooks_.mix = mix;
      hooks_.offset = offset;
      const Status earlier = jobs_.status;  // the call's stretches before this one, which run_jobs forgets
      s = run_jobs<Audit>(cluster_, hooks_, count, jobs_);  // all of them, unless a job was refused
      if (jobs_.status == Status::ok) jobs_.status = earlier;
    }
    for (; s < count; ++s) {
      [[maybe_unused]] double e0 = 0.0;
      if constexpr (Audit) e0 = energy();
      cluster_.template step<Audit>();
      step_network<Audit>(board_.board().element_drive_row());
      [[maybe_unused]] const double caught = catch_hammers(s);
      double p[kMaxBoardMics] = {};
      board_.radiate(p);
      mix_sample(p, mix, s, tel, offset + s);
      tell_listener();
      [[maybe_unused]] double error = 0.0;
      if constexpr (Audit) error = balance(e0, energy(), caught, cluster_.last_audit(), network_audit());
      if (tel != nullptr) {
        record_key(*tel, offset + s);
        record_step(*tel, offset + s, tel->energy != nullptr ? energy() : 0.0, error);
      }
    }
    return false;
  }
  /// Whether the next samples go in blocks. The motion goes in at a control tick, where blocks begin, and
  /// stays.
  bool goes_in_blocks() noexcept BDSM_NONBLOCKING {
    if (blocks_.inside()) return true;
    if (samples_to_tick(cluster_.sample_time()) != kControlPeriod) return false;
    (void)cluster_.apply_host_updates();  // the dampers as this tick has set them, which enter() reads
    return blocks_.enter();
  }
  /// A piano at rest goes in blocks at once, anywhere in a control tick, instead of at the next one: when it
  /// wakes, when it has been stilled, and when its first note comes on its first sample. Else a note before
  /// that tick would begin sample by sample. Blocks begin at ticks, so the samples since the last one are
  /// passed over again; nothing moves in them. (On the first sample there are none, and what moves already
  /// goes in with it.)
  void go_in_blocks_at_rest() noexcept BDSM_NONBLOCKING {
    if (asleep_ || !blocks_.ready() || blocks_.inside()) return;
    (void)cluster_.apply_host_updates();
    if (!blocks_.enter()) return;
    blocks_.stay_at_rest(kControlPeriod - samples_to_tick(cluster_.sample_time()));
  }
  /// The outputs of a stretch in blocks as a job makes them. The thread that solves the bridge copies what
  /// they need of a sample (capture): the high-band elements' drives, the pressure at each mic, and which
  /// hammers were caught. Another thread makes them behind it, sample after sample (trail): the network, the
  /// mics, and the case with its knocks, none of which the bridge ever feels.
  struct BlockHooks {
    Piano* piano;
    double (*mix)[kControlPeriod];
    const PianoTelemetry* tel;
    int offset;
    int count;         ///< the stretch's samples
    int landings = 0;  ///< hammers caught in it so far

    /// After sample s, on the thread that solves the bridge: both of these.
    void capture(int s) noexcept BDSM_NONBLOCKING {
      copy(s);
      catch_hammers(s);
    }
    /// What the outputs need of it, copied.
    void copy(int s) noexcept BDSM_NONBLOCKING {
      Captures& c = piano->captures_;
      const std::span<const double> u = piano->board_blocks_.element_drive();
      const std::span<double> kept = c.drives.row(s);
      for (std::size_t i = 0; i < kept.size(); ++i) kept[i] = u[i];
      const std::span<double> p = c.pressures.row(s);
      for (int j = 0; j < piano->board_blocks_.mics(); ++j)
        p[static_cast<std::size_t>(j)] = piano->board_blocks_.pressure(j);
      piano->tell_listener();
    }
    /// The hammers that are clear of their strings after it, caught.
    void catch_hammers(int s) noexcept BDSM_NONBLOCKING {
      Captures& c = piano->captures_;
      (void)piano->catch_in_blocks([&](const Landing& l) noexcept BDSM_NONBLOCKING {
        c.landing[static_cast<std::size_t>(landings++)] = l;
      });
      c.landed[static_cast<std::size_t>(s)] = landings;
    }
    /// The outputs of sample s from those copies, behind the bridge, on whichever thread has taken this on.
    void trail(int s) noexcept BDSM_NONBLOCKING {
      const Captures& c = piano->captures_;
      piano->template step_network<false>(c.drives.row(s));
      piano->mix_sample(c.pressures.row(s).data(), mix, s, tel, offset + s);
      if (s == count - 1) piano->hear(mix, s);
      if (!piano->has_case_) return;
      piano->template mix_case<false>(mix, tel, offset, s, 1);
      // A hammer caught in this sample lands with the next one.
      const auto until = static_cast<std::size_t>(c.landed[static_cast<std::size_t>(s)]);
      const auto from = static_cast<std::size_t>(s > 0 ? c.landed[static_cast<std::size_t>(s - 1)] : 0);
      for (std::size_t i = from; i < until; ++i) piano->land(c.landing[i], 0);
    }
  };
  /// Whether somebody asks for what only the thread that steps can tell: a key's recording, an energy.
  [[nodiscard]] bool watched(const PianoTelemetry* tel) const noexcept BDSM_NONBLOCKING {
    return tel != nullptr &&
           (key_of(tel->note) >= 0 || tel->energy != nullptr || tel->balance_error != nullptr);
  }
  /// `count` samples in blocks (the overview's "In blocks"), into `mix` [Pa]: as a job where an executor is
  /// bound, unless the stretch is audited or watched. Returns as play() does.
  template <bool Audit>
  bool play_blocks(double (*mix)[kControlPeriod], const PianoTelemetry* tel, int offset,
                   int count) noexcept BDSM_NONBLOCKING {
    bool with_case = false;
    if (!Audit && executor_bound() && !watched(tel)) {
      BlockHooks hooks{this, mix, tel, offset, count};
      const Status s = block_jobs_.run(count, jobs_.participants,
                                       static_cast<std::uint64_t>(cluster_.sample_time()), hooks);
      with_case = s == Status::ok;
      if (!with_case) jobs_.status = s;  // refused, and nothing has run: this thread plays the stretch
    }
    if (!with_case) {
      blocks_.template run<Audit>(count, [&](int s) noexcept BDSM_NONBLOCKING {
        [[maybe_unused]] double fdn0 = 0.0;
        if constexpr (Audit) fdn0 = network_energy();
        step_network<Audit>(board_blocks_.element_drive());
        double p[kMaxBoardMics] = {};
        for (int j = 0; j < board_blocks_.mics(); ++j) p[j] = board_blocks_.pressure(j);
        mix_sample(p, mix, s, tel, offset + s);
        tell_listener();
        // The case's samples of the stretch are still to come (mix_case), so a hammer lands ahead of them.
        [[maybe_unused]] const double caught =
            catch_in_blocks([&](const Landing& l) noexcept BDSM_NONBLOCKING { land(l, s + 1); });
        [[maybe_unused]] double error = 0.0;
        if constexpr (Audit) {
          const ClusterBlocksAudit& a = blocks_.last_audit();
          error =
              balance(a.before + fdn0, a.after - caught + network_energy(), caught, a.step, network_audit());
        }
        if (tel != nullptr) {
          record_key(*tel, offset + s);
          record_step(*tel, offset + s, tel->energy != nullptr ? energy() : 0.0, error);
        }
      });
    }
    cluster_.set_sample_time(cluster_.sample_time() + count);
    return with_case;
  }
  /// The same of a piano asleep: nothing to hear, and the cluster's clock kept.
  void sleep_through(double (*mix)[kControlPeriod], const PianoTelemetry* tel, int offset,
                     int count) noexcept BDSM_NONBLOCKING {
    for (int j = 0; j < kChannels; ++j)
      for (int s = 0; s < count; ++s) {
        mix[j][s] = 0.0;
        if (tel != nullptr && tel->board[j] != nullptr) tel->board[j][offset + s] = 0.0;
        if (tel != nullptr && tel->fdn[j] != nullptr) tel->fdn[j][offset + s] = 0.0;
      }
    for (int s = 0; tel != nullptr && s < count; ++s) {
      record_key(*tel, offset + s);
      record_step(*tel, offset + s, 0.0, 0.0);
    }
    for (int s = 0; s < count; ++s) tell_listener();
    cluster_.set_sample_time(cluster_.sample_time() + count);
  }
  /// The forces of the sample just made, to a live piano's listener (set_listener).
  void tell_listener() noexcept BDSM_NONBLOCKING {
    if constexpr (kLive) {
      if (hear_ == nullptr || !blocks_.ready()) return;
      if (blocks_.inside()) return hear_(listener_, board_blocks_.forces());
      for (int end = 0; end < board_blocks_.rows(); ++end)
        end_force_[static_cast<std::size_t>(board_blocks_.seat_of(end))] =
            asleep_ ? 0.0 : cluster_.port_effort(board_bank_, end);
      hear_(listener_, end_force_.data());
    }
  }

  /// The network's part of a sample: what the high band's elements absorbed, their drives u [sqrt(W)],
  /// high-passed into it, and its step. Nothing without a network.
  template <bool Audit>
  void step_network(std::span<const double> u) noexcept BDSM_NONBLOCKING {
    if (!tail_.ready()) return;
    board_.drive_fdn(u, tail_);
    tail_.template step<Audit>();
  }
  /// The energy of strings, board, hammers and felts [J], wherever their motion is.
  [[nodiscard]] double coupled_energy() const noexcept BDSM_NONBLOCKING {
    return blocks_.inside() ? blocks_.energy() : cluster_.energy();
  }
  /// The network's stored energy [J]; 0 without one.
  [[nodiscard]] double network_energy() const noexcept BDSM_NONBLOCKING {
    return tail_.ready() ? tail_.energy() : 0.0;
  }
  /// Where its energy went in its last audited step; zeros without a network.
  [[nodiscard]] FdnAudit network_audit() const noexcept BDSM_NONBLOCKING {
    return tail_.ready() ? tail_.last_audit() : FdnAudit{};
  }
  /// Sample s of the mix: the board's pressure p at each channel's mic plus the network's tap there, after
  /// their step; and the two parts into the call's recordings at `at`.
  void mix_sample(const double* p, double (*mix)[kControlPeriod], int s, const PianoTelemetry* tel,
                  int at) const noexcept BDSM_NONBLOCKING {
    const int mics = board_.mics();
    for (int j = 0; j < kChannels; ++j) {
      const double board = p[mic_of(j, mics)];
      const double fdn = tail_.ready() ? fdn_gain_[j] * tail_.out(mic_of(j, mics)) : 0.0;
      mix[j][s] = board + fdn;
      if (tel != nullptr && tel->board[j] != nullptr) tel->board[j][at] = board;
      if (tel != nullptr && tel->fdn[j] != nullptr) tel->fdn[j][at] = fdn;
    }
  }

  /// The backcheck after a step (the overview), over the hammers in flight in key order; `s` is the step's
  /// place in the stretch being rendered. Returns the kinetic energy it took out of the cluster [J].
  double catch_hammers(int s) noexcept BDSM_NONBLOCKING {
    double caught = 0.0;
    for (std::size_t w = 0; w < 2; ++w)
      for (std::uint64_t bits = in_flight_[w]; bits != 0; bits &= bits - 1) {
        const int k = static_cast<int>(64 * w) + std::countr_zero(bits);
        const double v = hammers_[k].velocity(0);
        if (v >= 0.0 || !clear_of_strings(k)) continue;
        caught += kinetic_energy(hammers_[k]);
        hammers_[k].set_state(0, 0.0, 0.0);
        set_in_flight(k, false);
        for (int i = 0; i < unison(k); ++i) set_compression(k, i, compression(k, i), true);  // held
        // It lands on the case one sample later: the case's steps for this stretch are still to come, and the
        // next sample's is the first the caught hammer is no longer in the cluster for.
        if (has_case_ && spec_.hammer_return && !substepped(k))
          (void)case_.hammer_return(kLowestNote + k, hammers_[k].mass(0), -v, s + 1);
      }
    books_.caught += caught;
    return caught;
  }
  /// The same for strings in blocks, land(Landing) called for every hammer whose knock is heard.
  template <class Land>
  double catch_in_blocks(Land&& land) noexcept BDSM_NONBLOCKING {
    double caught = 0.0;
    for (std::size_t w = 0; w < 2; ++w)
      for (std::uint64_t bits = in_flight_[w]; bits != 0; bits &= bits - 1) {
        const int k = static_cast<int>(64 * w) + std::countr_zero(bits);
        const int h = keys_[k].hammer;
        if (!blocks_.clear(h, spec_.keys[k].key.hammer.catch_distance_m)) continue;
        const double v = blocks_.hammer_speed(h);
        caught += blocks_.hold(h);
        set_in_flight(k, false);
        for (int i = 0; i < unison(k); ++i) keys_[k].away[i] = true;
        if (has_case_ && spec_.hammer_return && !substepped(k))
          land(Landing{kLowestNote + k, hammers_[k].mass(0), -v});
      }
    books_.caught += caught;
    return caught;
  }
  /// A caught hammer on its way to the case.
  struct Landing {
    int note = 0;            ///< its key's MIDI note
    double mass_kg = 0.0;    ///< its mass
    double speed_mps = 0.0;  ///< and its speed when it was caught
  };
  /// It lands `offset` samples into the case's next ones.
  void land(const Landing& l, int offset) noexcept BDSM_NONBLOCKING {
    (void)case_.hammer_return(l.note, l.mass_kg, l.speed_mps, offset);
  }
  /// Every felt of key k is open by the catch distance.
  [[nodiscard]] bool clear_of_strings(int k) const noexcept BDSM_NONBLOCKING {
    const Cluster<T>& cc = contact_cluster(k);
    const double rest = spec_.keys[k].key.hammer.catch_distance_m;
    for (int i = 0; i < unison(k); ++i)
      if (cc.contact_state(keys_[k].contact[i]).compression > -rest) return false;
    return true;
  }

  /// The case's samples `first` to first + count - 1 of the stretch: its impacts and modes (nothing of it
  /// feeds back into the piano), each mic's pressure through its delay into the mix.
  template <bool Audit>
  void mix_case(double (*mix)[kControlPeriod], const PianoTelemetry* tel, int offset, int first,
                int count) noexcept BDSM_NONBLOCKING {
    float p[kChannels][kControlPeriod];
    float* const mics[CaseNoise<T>::kMaxMics] = {p[0], p[1], nullptr, nullptr};
    case_.template process<Audit>(mics, count);
    for (int s = first; s < first + count; ++s) {
      for (int j = 0; j < kChannels; ++j) {
        delay_[j][delay_at_] = static_cast<double>(p[mic_of(j, case_.mics())][s - first]);
        const double late = delay_[j][(delay_at_ - static_cast<std::size_t>(case_delay_[j])) & delay_mask_];
        mix[j][s] = fmadd(spec_.case_gain, late, mix[j][s]);
        if (tel != nullptr && tel->case_noise[j] != nullptr) tel->case_noise[j][offset + s] = late;
      }
      delay_at_ = (delay_at_ + 1) & delay_mask_;
    }
  }

  /// The audited balance of a step (the overview's "Energy"), into the books: e0 and e1 the stored energy
  /// before and after it, `caught` catch_hammers()'s, au the cluster's audit and fa the network's. The error
  /// is relative to the step's scale, as BridgeKey's: the largest of the energies, the work and losses of the
  /// step, and the gross work of this step and the last, whose rounding the sums carry: so the steps come in
  /// order. Returns it.
  double balance(double e0, double e1, double caught, const ClusterAudit& au,
                 const FdnAudit& fa) noexcept BDSM_NONBLOCKING {
    const double outside = fa.input + fa.coupling;
    const double err =
        (e1 - e0) - (au.ext_work - au.dissipated - caught + au.parametric_work + outside - fa.dissipated);
    const double gross = au.gross_work + fa.gross;
    const double scale = std::fmax(
        std::fmax(std::fmax(e0, e1), std::fabs(au.ext_work) + std::fabs(au.parametric_work) + au.dissipated +
                                         caught + std::fabs(outside) + fa.dissipated),
        std::fmax(std::fmax(gross, prev_gross_), 1e-30));
    prev_gross_ = gross;
    // A step that is not a number is the worst there is; the maxima here and below would pass over it.
    const double rel = std::isfinite(err) ? std::fabs(err) / scale : std::numeric_limits<double>::infinity();
    books_.dissipated += au.dissipated;
    books_.high_band += au.high_band_dissipated;
    books_.dampers += au.damper_dissipated;
    books_.contacts += au.contact_dissipated;
    books_.external += au.ext_work;
    books_.parametric += au.parametric_work;
    books_.fdn_input += outside;
    books_.fdn_dissipated += fa.dissipated;
    books_.max_step_error = std::fmax(books_.max_step_error, rel);
    return rel;
  }

  /// The recordings of a whole step, at index `at` of the call's buffers: the stored energy after it [J]
  /// (read only where it is recorded) and its balance error.
  static void record_step(const PianoTelemetry& t, int at, double energy_j,
                          double error) noexcept BDSM_NONBLOCKING {
    if (t.energy != nullptr) t.energy[at] = energy_j;
    if (t.balance_error != nullptr) t.balance_error[at] = error;
  }
  /// The recordings of the watched key after the step just taken, at index `at` of the call's buffers.
  void record_key(const PianoTelemetry& t, int at) const noexcept BDSM_NONBLOCKING {
    const int k = key_of(t.note);
    if (k < 0) return;
    if (t.force != nullptr) {
      double force = 0.0;
      for (int i = 0; i < unison(k); ++i) force += felt_force(k, i);
      t.force[at] = force;
    }
    if (t.compression != nullptr) {
      double d = -std::numeric_limits<double>::infinity();
      for (int i = 0; i < unison(k); ++i) d = std::fmax(d, felt_compression(k, i));
      t.compression[at] = d;
    }
    if (t.hammer_velocity != nullptr)
      t.hammer_velocity[at] = blocks_.inside() && keys_[k].hammer >= 0 ? blocks_.hammer_speed(keys_[k].hammer)
                                                                       : hammers_[k].velocity(0);
    if (t.key_energy != nullptr) t.key_energy[at] = key_energy(k);
    if (t.pickup != nullptr) t.pickup[at] = spec_.pickups ? pickup_speed(k) : 0.0;
  }

  /// How far that felt is compressed now [m]: of a hammer at rest its distance from the string, without what
  /// the mechanism holds it away; of one in flight a string that it misses stays out of reach.
  [[nodiscard]] double felt_compression(int k, int i) const noexcept BDSM_NONBLOCKING {
    const int c = keys_[k].contact[i];
    if (blocks_.inside()) {
      const double d = blocks_.compression(contact_cluster(k), c);
      return keys_[k].away[i] && !in_flight(k) ? d + kAwayM : d;
    }
    return in_flight(k) ? contact_cluster(k).contact_state(c).compression : compression(k, i);
  }
  /// The speed of key k's first string at its pickup [m/s]. (Sample by sample a sub-stepped key's lacks half
  /// of what the string's end has moved in the last sample: ClusterBlocks::port_speed.)
  [[nodiscard]] double pickup_speed(int k) const noexcept BDSM_NONBLOCKING {
    return blocks_.inside() ? blocks_.port_speed(string_index(k, 0, 0), 1) : string(k, 0, 0).flow_end(1);
  }

  // =========================================================================================================
  // Samples through jobs (the overview's "Through jobs")
  // =========================================================================================================

  /// What the stepping thread keeps of a sample for after the job. On sharing granules of its own, apart from
  /// all that the thread of the output unit touches meanwhile.
  struct alignas(rt::kSharingGranule) ClusterCapture {
    double e0 = 0.0;       ///< with Audit: the cluster's stored energy before the step [J]
    double e1 = 0.0;       ///< with Audit, or where it is recorded: and after the catches [J]
    double caught = 0.0;   ///< what the catches took [J]
    ClusterAudit audit{};  ///< with Audit: the step's audit
  };
  /// What the trailing unit keeps of it, for the same reader.
  struct alignas(rt::kSharingGranule) OutputCapture {
    double fdn0 = 0.0;  ///< with Audit: the network's stored energy before its step [J]
    double fdn1 = 0.0;  ///< with Audit, or where it is recorded: and after it [J]
    FdnAudit fdn{};     ///< with Audit: its audit
  };
  /// One job's samples, sample s of the job at entry s of each. The stepping thread writes a sample's cluster
  /// entry and rows before it ends the sample; the unit reads the rows after that and writes the output
  /// entry; the caller reads both entries after the job. Carved only for a piano with a job path.
  struct Captures {
    std::span<ClusterCapture> cluster;  ///< [kControlPeriod]
    std::span<OutputCapture> output;    ///< [kControlPeriod]
    JobRows<double> drives;             ///< the high-band elements' drives u [sqrt(W)]
    JobRows<T> velocities;              ///< the board's mode velocities after the step
    JobRows<double> pressures;          ///< in blocks: the board's pressure at each mic [Pa]
    /// In blocks: the hammers caught in the job, in their order. A key can be thrown between two jobs only,
    /// so none is caught twice in one.
    std::span<Landing> landing;                ///< [kKeys]
    std::array<int, kControlPeriod> landed{};  ///< how many of them after each sample

    /// The arena bytes init() takes for a board of this many modes and high-band elements.
    static std::size_t bytes_for(int modes, int elements) noexcept {
      return Arena::bytes_for<ClusterCapture>(kControlPeriod) +
             Arena::bytes_for<OutputCapture>(kControlPeriod) +
             JobRows<double>::bytes_for(static_cast<std::size_t>(elements)) +
             JobRows<T>::bytes_for(static_cast<std::size_t>(modes)) +
             JobRows<double>::bytes_for(kMaxBoardMics) + Arena::bytes_for<Landing>(kKeys);
    }
    /// Takes the rows for a board of this many modes and high-band elements from the arena.
    Status init(Arena& arena, int modes, int elements) noexcept {
      cluster = arena.alloc<ClusterCapture>(kControlPeriod);
      output = arena.alloc<OutputCapture>(kControlPeriod);
      drives.init(arena, static_cast<std::size_t>(elements));
      velocities.init(arena, static_cast<std::size_t>(modes));
      pressures.init(arena, kMaxBoardMics);
      landing = arena.alloc<Landing>(kKeys);
      return arena.failed() ? Status::out_of_memory : Status::ok;
    }
  };

  /// What the cluster's job calls around its samples (cluster_job.hpp, job_plan.hpp's TrailingJobHooks): the
  /// first three on the thread that steps the cluster, trail on whichever took the unit, after_job on the
  /// caller. render() sets the stretch before the job, and run_jobs its base; nobody writes them while it
  /// runs.
  struct JobHooks {
    Piano* piano = nullptr;                   ///< the piano (set where it is made)
    const PianoTelemetry* tel = nullptr;      ///< the call's recordings, or null
    double (*mix)[kControlPeriod] = nullptr;  ///< the stretch's mix, a row per channel
    int offset = 0;                           ///< where the stretch begins in the call's buffers
    int base = 0;                             ///< where the job begins in the stretch

    /// Before the job's sample s: with Audit, the energy it begins with.
    template <bool Audit>
    void at_sample_begin(int s) noexcept BDSM_NONBLOCKING {
      if constexpr (Audit)
        piano->captures_.cluster[static_cast<std::size_t>(s)].e0 = piano->cluster_.energy();
    }
    /// The cluster has stepped: hammers that are clear of their strings are caught, and what that took from
    /// the motion is noted for the balance.
    template <bool Audit>
    void after_tail(int s) noexcept BDSM_NONBLOCKING {
      piano->captures_.cluster[static_cast<std::size_t>(s)].caught = piano->catch_hammers(base + s);
    }
    /// The sample is over for the cluster: what the others need of it goes into the captures.
    template <bool Audit>
    void at_sample_end(int s) noexcept BDSM_NONBLOCKING {
      piano->template capture_sample<Audit>(*this, s);
    }
    /// The trailing unit's part of sample s: the network and the microphones, from the captures.
    template <bool Audit>
    void trail(int s) noexcept BDSM_NONBLOCKING {
      piano->template trail_sample<Audit>(*this, s);
    }
    /// All the job's samples are through: their balances and recordings, in order.
    template <bool Audit>
    void after_job(int samples) noexcept BDSM_NONBLOCKING {
      piano->template close_job<Audit>(*this, samples);
    }
  };

  /// The end of the job's sample s on the stepping thread: what the rest reads of the cluster, into the
  /// captures, and the watched key's recordings.
  template <bool Audit>
  void capture_sample(const JobHooks& h, int s) noexcept BDSM_NONBLOCKING {
    ClusterCapture& c = captures_.cluster[static_cast<std::size_t>(s)];
    if (Audit || (h.tel != nullptr && h.tel->energy != nullptr)) c.e1 = cluster_.energy();
    if constexpr (Audit) c.audit = cluster_.last_audit();
    if (tail_.ready()) {
      const std::span<const double> u = board_.board().element_drive_row();
      const std::span<double> row = captures_.drives.row(s);
      for (std::size_t i = 0; i < row.size(); ++i) row[i] = u[i];
    }
    board_.copy_velocities(captures_.velocities.row(s));
    tell_listener();
    if (h.tel != nullptr) record_key(*h.tel, h.offset + h.base + s);
  }
  /// The trailing unit's sample s: the network and the mics on the captured rows, into the mix. It touches
  /// nothing of the cluster. The network, the high-pass before it and the mics' carry are the unit's while
  /// the job runs.
  template <bool Audit>
  void trail_sample(const JobHooks& h, int s) noexcept BDSM_NONBLOCKING {
    OutputCapture& o = captures_.output[static_cast<std::size_t>(s)];
    if constexpr (Audit) o.fdn0 = network_energy();
    step_network<Audit>(captures_.drives.row(s));
    double p[kMaxBoardMics] = {};
    board_.radiate(std::span<const T>(captures_.velocities.row(s)), p);
    mix_sample(p, h.mix, h.base + s, h.tel, h.offset + h.base + s);
    if (Audit || (h.tel != nullptr && h.tel->energy != nullptr)) o.fdn1 = network_energy();
    if constexpr (Audit) o.fdn = network_audit();
  }
  /// After the job's samples, on the caller: their balances and the recordings of whole steps, in order.
  template <bool Audit>
  void close_job(const JobHooks& h, int samples) noexcept BDSM_NONBLOCKING {
    if (!Audit && h.tel == nullptr) return;
    for (int s = 0; s < samples; ++s) {
      const ClusterCapture& c = captures_.cluster[static_cast<std::size_t>(s)];
      const OutputCapture& o = captures_.output[static_cast<std::size_t>(s)];
      const double e1 = c.e1 + o.fdn1;
      double error = 0.0;
      if constexpr (Audit) error = balance(c.e0 + o.fdn0, e1, c.caught, c.audit, o.fdn);
      if (h.tel != nullptr) record_step(*h.tel, h.offset + h.base + s, e1, error);
    }
  }

  /// partial_energies() for one string polarization, added to `to`. How many partials the string has.
  ///
  /// Out of blocks the bank's speeds are counted from the string's end at the host's rate. A sub-stepped
  /// key's count from the mean speed of that end in the sample, vhat, so what the end has gained on it since
  /// is taken off, each partial's share of it (BlockPartials::load_state).
  int add_partial_energies(int k, int i, int pol, std::span<double> to) const noexcept BDSM_NONBLOCKING {
    if (blocks_.inside()) return blocks_.add_partial_energies(keys_[k].string[i][pol], to);
    const CBString<T>& str = string(k, i, pol);
    double held = 0.0;
    if (substepped(k)) {
      const SubstepString<T>& st = group_string(k, i, pol);
      held = st.slow.v_b - st.vhat;
    }
    const ModalBank<T>& bank = str.bank();
    const int n = std::min(bank.modes(), static_cast<int>(to.size()));
    for (int m = 0; m < n; ++m) {
      const double mass = bank.mass(m), q = bank.position(m);
      const double v = bank.velocity(m) - bank.weight(str.beta_port(), m) / mass * held;
      to[static_cast<std::size_t>(m)] += 0.5 * (mass * v * v + bank.stiffness(m) * q * q);
    }
    return bank.modes();
  }
  /// The group entry of a sub-stepped key's string (its slow record and held flow). The group lists the
  /// strings in the order they were attached, which is the row order's.
  [[nodiscard]] const SubstepString<T>& group_string(int k, int i, int pol) const noexcept BDSM_NONBLOCKING {
    const SubstepGroup<T>& g = groups_[k];
    int s = 0;
    while (s + 1 < g.strings() && g.string(s).fast != fast_string(i, pol)) ++s;
    return g.string(s);
  }

  // =========================================================================================================
  // State: the data members
  // =========================================================================================================

  /// A pedal within this of an end of its travel has landed there (land_pedals).
  static constexpr double kPedalStop = 0.05;

  PianoSpec spec_;                    ///< what it was built from
  StandinBoard standin_;              ///< the simple board's description; not ready() on a full board
  TwoAxisBridge<T> board_;            ///< the board, its bridge, high band and mics
  HighBandTail<T> tail_;              ///< the FDN (ready() only with the network on)
  StringLayout<T> layout_;            ///< the host-rate strings' modes
  CBString<T> strings_[kMaxStrings];  ///< every string, by cluster index
  ModalBank<T> hammers_[kKeys];       ///< every hammer, by key
  Cluster<T> cluster_;                ///< the coupled system
  Cluster<T> fast_[kKeys];            ///< a sub-stepped key's hammer, strings and contacts
  SubstepGroup<T> groups_[kKeys];     ///< and what ties it to cluster_
  DamperDriver<T> dampers_;           ///< the dampers, by control-layer index
  Below board_blocks_;                ///< the board in blocks (built where asks_for_blocks() says so)
  mutable Blocks blocks_;             ///< the strings in blocks; mutable: a query may have to settle them
  BlockJobs block_jobs_;              ///< a stretch of them shared among threads
  ControlLayer control_;              ///< MIDI, pedals, ticks
  CaseNoise<T> case_;                 ///< the case and the action's impacts
  Key keys_[kKeys];                   ///< the keys
  int n_strings_ = 0;                 ///< strings()
  int board_bank_ = -1;               ///< the board's index in cluster_
  std::uint64_t in_flight_[2] = {};   ///< a bit per key: its hammer is between a throw and its catch
  bool held_[kKeys] = {};             ///< held down silently (hold_silently)
  double pedal_[ControlSpec::kMaxPedals] = {};  ///< each pedal's position at the last tick
  double fdn_gain_[kChannels] = {};             ///< fdn_gain()
  bool has_case_ = false;                       ///< the case is built
  std::span<double> delay_[kChannels];          ///< the case's pressure on its way to each channel's mic
  std::size_t delay_mask_ = 0;                  ///< the delay lines' length less 1 (a power of two)
  std::size_t delay_at_ = 0;                    ///< where the next sample goes
  int case_delay_[kChannels] = {};              ///< case_delay()
  PianoBooks books_;                            ///< books()
  double prev_gross_ = 0.0;     ///< the last audited step's gross work [J], 0 after a rest (balance())
  PianoLoudness loudness_;      ///< loudness()
  double heard_ = 0.0;          ///< the strings' and network's last sample, the louder channel's [full scale]
  int hold_ticks_ = 1;          ///< control ticks from one look to the next: sleep_hold_s
  int look_in_ = 1;             ///< control ticks to the next look (look())
  double looked_ = 0.0;         ///< the coupled system's energy at the last look that asked for it [J]
  bool was_silent_ = false;     ///< the last look found nothing that could be heard
  double linger_looks_ = 0.0;   ///< looks for which it stays awake when it could sleep: linger_for()
  double lingered_ = 0.0;       ///< looks since it could, or since it need no longer stay awake for ever
  bool asleep_ = false;         ///< asleep()
  bool still_ = false;          ///< nothing has happened since the last clear (clear())
  bool ready_ = false;          ///< ready()
  JobHooks hooks_{this};        ///< what the cluster's jobs call (bind_executor)
  AssemblyJobs jobs_;           ///< how many threads share a job, and the last refusal
  int board_participants_ = 0;  ///< a live piano's: how many make the board's passes (0 and 1: the caller)
  /// A live piano's listener: what it is called by, and with (set_listener).
  void (*hear_)(void* ctx, const double* forces) noexcept BDSM_NONBLOCKING = nullptr;
  void* listener_ = nullptr;
  std::span<double> end_force_;  ///< [seats]: what it hears of a sample that is not in blocks [N]
  Captures captures_;            ///< a job's samples for its trailing unit; empty without a job path
};

}  // namespace bdsm
