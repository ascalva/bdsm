#pragma once
// -- Engine / GrandPiano: the whole piano, as a front end plays it ------------------------------------------
// OBJECT:    GrandPiano, the instrument BDSM Piano is made for: one of two pianos of 88 keys, on one of
//            three soundboards (assemblies/piano.hpp, engine/full_grand.hpp), behind the facade. It builds
//            the piano for the host's sample rate and in its tuning, hands it the MIDI messages and the
//            samples to play, shares its steps among an executor's threads, and mixes what the microphones
//            hear of the board, of the board's high band and of the case, at levels that a host may move
//            while it plays. It also lets another piano take the place of the one that plays: so a player
//            hears another tuning.
// INVARIANT: with every level at its default the output has the bits of Piano::process() on the same
//            messages, or of FullPlayer::play(); it depends on absolute sample positions alone, never on the
//            host's blocks or on the number of threads; a level glides and never jumps while the piano plays;
//            a prepare() at the rate it has, for the same piano on the same board, the same tuning and
//            dampers as strong, keeps it, and any other builds the one it is for; a piano that takes another
//            one's place has from its first sample on the bits of one that prepare() built; if somebody keeps
//            its memory in place, that holds for every piano that plays, from before its first sample until
//            it is freed; what the audio thread calls allocates nothing.
// ENFORCED:  test: test_grand_piano.cpp ("GrandPiano: the piano's own samples", "... whatever the blocks",
//            "... a level glides", "... kept at the same rate, built anew at another", "... the other piano
//            from the next prepare on", "... built for the dampers it is to have", "... on a pool's
//            threads", "... asleep it wakes nobody", "T5 GrandPiano ..." for the allocations);
//            test_grand_piano_live.cpp (the same on the live board, with a second group of threads; and "...
//            which piano a board is for");
//            test_full_grand.cpp (the same on the full one);
//            test_grand_change.cpp (its tuning, and another piano while it plays); static:
//            BDSM_NONBLOCKING, by -Wfunction-effects (an error in CI's builds); and at run time
//            RealtimeSanitizer, in CI's rtsan jobs.
// SEE:       engine.hpp (the facade: events, ticks, the block's threads); assemblies/piano.hpp (the
//            instrument, its jobs and its sleep); full_grand.hpp (the one on the full board);
//            piano_params.hpp (the parameters); assemblies/piano_model.hpp (which pianos there are);
//            assemblies/piano_tuning.hpp (how one is tuned); change_over.hpp (how the audio thread and
//            another one exchange an instrument); stub_piano.hpp (a sine per key: the small instrument of
//            the facade's and the pools' tests); ADR-0002's step A9; ADR-0013 (tuning).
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
// To wake costs the live board more than some buffers have (piano.hpp, "To linger"). Who plays it live
// therefore says for how long it is to stay awake once it has fallen silent (linger_for): two minutes, say,
// and as long as a song runs. The microphones listen for as long as the piano is awake.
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
// (2026-12-26), on the thread that prepares. A prepare() doesn't do it in the background: a render would have
// to wait for it, a performance would lose its first notes, and the same events would no longer give the same
// samples. The memory, 67 MB, is on the heap, held by the instrument and freed when the next one is built or
// the instrument goes.
//
// The dampers' strength is built in, on every board. A string under its resting damper goes by the partials
// that the two have together, which are found for one strength (PianoSpec::own_partials_strength). Which one
// that is the front end says before it prepares (use_dampers): the project's. Under any other, as when a
// player turns the parameter, the dampers are computed: the same sound to its last digits, for three times
// the work at each such string. (On the full board the parameter waits for the next prepare(), see there.)
//
// Which piano. There are two to choose from (use_piano), with the tables of default_piano_spec: the grand of
// 211 cm, which is there at first, and the concert grand of 274 cm. The second one has other strings, longer
// ones and seven more, under the same hammers; so its partials lie differently, and so does the curve by
// which a tuner stretches it. Each has a computed soundboard of its own, whose files the front end brings
// along; misfit() says whether a live board's table belongs to a piano. On the simplified board the strings
// of either stand on the same plate. The gain at the microphones is the same for both, so which one is
// louder their physics says. On the full board (below) the concert grand takes a good fifth more of a
// buffer's time: 31 % of 128 samples at 48 kHz where the other one takes 26, on six threads of an M2 Pro (a
// dense piece, four microphones; 30 December 2026).
//
// A test may give another description, such as a piano of a few keys, which costs a fraction.
//
// The live soundboard (ADR-0012). Given the table of one (use_live_board), the next prepare() builds the same
// strings, hammers and case on it: a board with every mode of the computed one below 10 kHz, 1,972 for the
// Steinway B's and 3,046 for the concert grand's, and for each key a few that stand for what lies above. It
// is the same instrument to the host, with three differences.
//
// - *It takes a second group of threads* (engine.hpp, "The second group of threads"). How the board's modes
//   will move is worked out some blocks of four samples ahead, kBlocksAhead, by kThreadsAhead workers, while
//   the first group shares the strings. The look-ahead is a part of the piano's bits and always the same; how
//   many workers come is not.
// - *It costs more.* On an M2 Pro, us a sample at 48 kHz, of which there are 21: some 60 to 100 on one
//   thread, 12 to 18 on four with three ahead.
// - *It has no high band of its own kind.* The network that the simplified board has above its modes is left
//   out, and high_band_level_db with it.
//
// It takes two seconds to build and holds 104 MB, 297 with the movable microphones (below). Of these 0.6 s
// and 33 MB are for the partials under the dampers.
//
// How near it comes to a buffer's end. The longest buffer has to be in time, too. Two things make long ones:
//
// - *A piece without the pedal.* Nearly every string has its damper on it then, and computing all of them is
//   two thirds of the strings' work. So they go by their own partials ("Building", above).
// - *A pedal that goes down.* All strings would have to change over from those to the free string's partials
//   before their dampers move, a millisecond's work and more within a few milliseconds. So while a pedal is
//   in use, and for a second after it, they stay with their computed dampers (cluster_blocks.hpp, "Dampers at
//   rest").
//
// Whether that is right only a clock can tell, on a host's threads. Measured on an M2 Pro with the Steinway
// B's board, four threads for the strings and three ahead of them, the movable microphones and buffers of 128
// at 48 kHz (2026-12-27); in % of a buffer's time: the median, what 99 of 100 and 999 of 1,000 keep below,
// the longest of 7,000 to 21,000, and the median of those in which a pedal goes down.
//
//                                              median    99  99.9  longest   pedal
//   a dense piece without the pedal                63    71    77       99
//      every damper computed                       77    84    91       98
//   a sparse piece, every 2 s a new pedal          61    80    83       91      74
//      no wait after a pedal                       60    74    90       98      91
//      every damper computed                       62    82    86       91      75
//   every 0.6 s a chord and a new pedal            61    80    91       95      72
//      no wait after a pedal                       61    88    95      105      90
//      every damper computed                       59    78    89       97      71
//
// With three threads for the strings instead of four, one buffer in forty to seventy was late in the last of
// these pieces, whichever way the strings went; and one in nine without the pedal, with every damper
// computed. So it takes four (kThreadsNeeded).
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
// Where a new project has them, two of them close over the hammers, they hear the piano louder than the
// board's own two. kMicsLevel takes that away: in T19's dense performance the piano is then a third of an LU
// softer than on the simplified board, in the sparse one as much louder.
//
// The full soundboard (ADR-0021). Every mode of the computed board up to 16 kHz, 4,607 for the Steinway B's
// and 7,355 for the concert grand's, and behind them a spring that stands for all the rest. The next
// prepare() builds the piano on it if it has been given that board's table (use_full_board), and with it the
// small live board's of the same soundboard and the microphones' two files. The strings, the hammers and the
// case are the same again, but played in another way: strings and board in blocks of 32 samples, on one group
// of up to six threads (full_grand.hpp). To the host it is the same instrument, with these differences.
//
// - *It takes five or six threads*, and no second group. The two last fast cores of an M2 Pro stay the
//   host's.
// - *The dampers' strength and the soft pedal's felt wait for a prepare().* They are in the tables of its
//   strings. So the front end says beforehand what the project has (use_dampers, use_una_corda), and a player
//   who turns one of them hears it once the piano has been built anew.
// - *It is heard by the movable microphones or not at all.* Without their files the prepare() refuses.
// - *A table is for one sample rate.* At another one the prepare() refuses as well, and whoever chooses the
//   table chooses the small live board there.
// - *It may have the metal in the bass* (ADR-0009). Its table comes in two kinds. With the one every string
//   also pulls along itself, softly struck ones too, and one that is struck hard stretches in its swing;
//   with the other the strings do neither (full_grand.hpp). So the choice of the table is the choice of the
//   metal. The microphones' files need patterns for it, or the prepare() refuses. Files that have them do
//   for every other piano, which sounds as with files that have none, bit for bit.
//
// It takes its pitch and its level from the small live board. Below 10 kHz the two have the same modes; so
// the bridge pulls the strings by the same cents, and a performance is as loud on the one as on the other,
// to within 0.02 dB (28 December 2026).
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
// Which tuning. Without one the strings have the tensions of their tables: equal temperament at 440 Hz. With
// one (use_tuning) every string is brought to its pitch before the piano is built (piano_tuning.hpp), so a
// tuned piano is built, played and put to sleep like any other. The tuning belongs to the project, like the
// places of the microphones. It is no parameter: nothing lies between two scales.
//
// Either way that is the pitch of the strings with both ends held. The bridge moves, and pulls each key
// aside: on the board computed for the Steinway B by 0.5 cent on the median key and by up to 3.4 in the top
// octave, where all are flat. A tuner listens to the sound. So on the live board the strings are set as far
// to the other side (bridge_pull.hpp), whatever the tuning, and each key sounds at its pitch. On the
// simplified board, whose pulls are as large, they are left where they are.
//
// Memory at rest. A key that nobody has struck for a while sleeps, and nothing of what belongs to it is read:
// its strings' modes, their partials under the damper, its hammer. A system that is short of memory takes
// such pages away, and the next blow would wait for them (rt/memory_keeper.hpp). So whoever plays the piano
// live brings a keeper (keep_memory). Into its hands go the memory that the piano is built in, the piano's
// own object, and what the movable microphones hear with; not what their tables are made with, which only the
// front end's helpers read. With microphones that comes to some 200 MB, on either live board.
//
// Another piano while it plays. A tuning is in every mode of every string, so another tuning takes another
// piano. A thread of the front end makes it beside the one that plays, and then the two change places
// (change_over.hpp has the agreement between the two threads):
//
//   the front end's thread                        the audio thread
//   order(): what the piano was made from,        plays
//     but with the new tuning
//   make(): 0.8 to 2 s; the piano is then at
//     rest in its blocks
//   ask_for() the change                          at its next control tick the sound begins to fade (on the
//                                                 full board once all is out that it has played at once)
//   waits until has_left()                        30 ms later it leaves the piano, and plays silence
//   change(): microphones and workers let go of
//     the old piano; the new one gets the
//     parameters, the microphones, the workers
//   drops the old one, 70 to 110 MB               at the first control tick of its next block it takes the
//                                                 new one up, with the pedals and the messages that waited
//
// What rang is gone then, and what is struck afterwards has the new tuning. From that tick on the output has
// the bits of a piano that was prepared with the tuning, for it is the same piano: made by the same function
// from the same order, at rest at its sample 0. The levels and the sidechain go on through all of it.
//
// A piano on the full board may still have messages that wait for its next block when it is left. The audio
// thread takes them back, and the new one gets them before those that have come since.
//
// Why the new one waits for the next block. The facade opens a block on the executors where there are jobs,
// at the block's start, and while the audio thread has no piano there are none. Without an open block the
// executors refuse the jobs, and the piano would do all its work on one thread, too slowly on the live board.
//
// A prepare() in between ends the change: the piano that is there is built or kept as always, and whoever
// wanted another one asks again. Where no blocks come, since the host has stopped or keeps the plug-in from
// playing, the front end does the audio thread's part as well (change_now). It must only be sure that none
// begins meanwhile.
//
// Not yet here: the other grand, another board or other dampers in the same way (ADR-0012 8, ADR-0014 4.3),
// which end the notes at a prepare() now; a tuning that moves under notes that ring (ADR-0013 6).

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

#include "bdsm/assemblies/live_ahead.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_tuning.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/engine/change_over.hpp"
#include "bdsm/engine/engine.hpp"
#include "bdsm/engine/full_grand.hpp"
#include "bdsm/engine/grand_microphones.hpp"
#include "bdsm/engine/mic_rig.hpp"
#include "bdsm/engine/piano_params.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/memory_keeper.hpp"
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
  /// The first group's threads with which a piano on the live board keeps up whatever is played (the
  /// overview, "How near it comes to a buffer's end"). On three some buffers are late at every new pedal.
  static constexpr int kThreadsNeeded = 4;
  /// The computed boards' level over the simplified one's, a factor on the pressure (the overview): 3.3 dB.
  static constexpr double kLiveLevel = 1.47;
  /// The same for the movable microphones as a new project has them (the overview): 7.6 dB less.
  static constexpr double kMicsLevel = 0.61;
  /// How much louder than at the board's own microphones a piano may be heard with movable ones [dB]: 24 for
  /// a desk's level turned up all the way, 20 for a place close to the strings. Its sleep comes later by
  /// that.
  static constexpr double kMicsCloserDb = 44.0;

  /// What a piano is made from: two orders that are alike in all but the keeper make the same piano, bit for
  /// bit. A plain value of 2 KB. The files' bytes are the front end's.
  struct Order {
    SpecOf spec_of = nullptr;              ///< describes the piano
    double fs = 0.0;                       ///< for this sample rate [Hz]
    int threads = 0;                       ///< the most that may share its jobs; 0: it has none
    double dampers = 1.0;                  ///< use_dampers()'s strength, as on_param() would give it
    double felt = 0.6;                     ///< use_una_corda()'s scale, likewise
    std::span<const std::byte> board;      ///< the live board's table; empty: the simplified board
    std::span<const std::byte> full;       ///< the full board's; empty: the live or the simplified board
    std::span<const std::byte> mic_board;  ///< the movable microphones' files, the board's; empty: none
    std::span<const std::byte> mic_air;    ///< and the air's
    std::uint32_t ground = 0;  ///< counts the changes of these four: the same bytes may be another file
    bool tuned = false;        ///< it is tuned as the next one says; else as its tables have it
    PianoTuning tuning;        ///< -
    rt::MemoryKeeper* keeper = nullptr;  ///< who keeps its memory in place; null: nobody
  };
  /// A piano that has been made, and the memory it stands on. One thread at a time; the front end's may keep
  /// it, look whether it is ready() and drop() it.
  struct Made {
    /// None yet.
    Made() noexcept = default;
    Made(const Made&) = delete;
    Made& operator=(const Made&) = delete;
    /// There is a piano, and it can play.
    [[nodiscard]] bool ready() const noexcept {
      if (full != nullptr) return full->ready();
      return live != nullptr ? live->ready() : simple != nullptr && simple->ready();
    }
    /// The piano goes, and then its memory.
    void drop() noexcept { kept.let_go(), full.reset(), live.reset(), simple.reset(), arena.reset(); }
    /// `keeper` keeps the piano and its memory in place from now on; null: nobody does.
    void keep(rt::MemoryKeeper* keeper) noexcept;
    /// This one for that one.
    void swap(Made& other) noexcept;

    Order order;              ///< what it was made from
    ControlParams touch;      ///< the touch, the dampers' times and the sostenuto that it begins with
    double full_scale = 0.0;  ///< full scale per pascal at its microphones
    // The piano stands on the arena, so it is declared after it and goes first. Its destructor waits until no
    // worker is inside a job of it. At most one of the three is there.
    std::unique_ptr<HeapArena> arena;         ///< the memory; the third one has its own
    std::unique_ptr<Piano<sample_t>> simple;  ///< the piano on the simplified board, or null
    std::unique_ptr<LivePiano> live;          ///< the piano on the live one, or null
    std::unique_ptr<FullGrand> full;          ///< the piano on the full one, or null
    rt::KeptMemory kept;                      ///< the piano's own object, in the keeper's hands; or nothing
  };

  /// No piano yet, the parameters at their defaults, no executor. `describe` gives the description of the
  /// piano that prepare() builds, of which the gains, the bound of its sleep and the number of threads are
  /// set here (the overview).
  explicit GrandPiano(SpecOf describe = &standard_piano) noexcept : Engine(piano::kParams) {
    next_.spec_of = describe;
  }

  // -- What the next prepare() builds -----------------------------------------------------------------------

  /// Off the audio thread, before a prepare(): from that one on it builds this piano (the overview's "Which
  /// piano"); at first the constructor's. What else it is to have, its own live board, full board and
  /// microphones or none of them, the caller gives it as well.
  void use_piano(PianoModel model) noexcept { next_.spec_of = spec_of(model); }
  /// Off the audio thread, before a prepare(): from that one on the piano stands on the live soundboard whose
  /// table is in `file`, the bytes of a table's file (tables/mode_table.hpp); on the simplified one again if
  /// `file` is empty. The bytes stay where they are until the next call or the end of the engine. A table
  /// that is none, or none of a live board for this piano, makes that prepare() refuse (invalid_argument).
  void use_live_board(std::span<const std::byte> file) noexcept;
  /// Off the audio thread, before a prepare(): from that one on the piano stands on the full soundboard whose
  /// table in blocks is in `file` (tables/loop_table.hpp); on the live or the simplified one again if `file`
  /// is empty. It needs the live board's table besides, computed from the same soundboard, which is the
  /// caller's word, and the microphones' files. The bytes stay as those do. With a table that brings the
  /// metal in the bass (FullGrand::brings_metal) the piano has it. That prepare() refuses (invalid_argument)
  /// where one of these is missing, for a table that is none, for one that is for another sample rate or
  /// another piano, and for one with the metal if the microphones' files know nothing of it.
  void use_full_board(std::span<const std::byte> file) noexcept;
  /// Off the audio thread, before a prepare(): from that one on, if it builds a piano on the live board, the
  /// movable microphones hear it whose two files are given (mic_builder.hpp: the board's, the air's); its own
  /// two again if both are empty. The bytes stay where they are until the next call or the end of the engine.
  /// Files that don't belong to the live board's table (GrandMicrophones::misfit) make that prepare() refuse
  /// (invalid_argument).
  void use_microphones(std::span<const std::byte> board, std::span<const std::byte> air) noexcept;
  /// Off the audio thread, before a prepare(): from that one on the piano is one that is built for dampers of
  /// this strength, a value of the parameter damper_strength_scale; at first 1. It changes how much work the
  /// piano has and nothing that one hears: how strong the dampers are the parameter says (the overview's
  /// "Building"). On the full board they are as strong as this says, and the parameter changes nothing. If
  /// the piano there is was built for another strength, that prepare() builds it anew.
  void use_dampers(float strength_scale) noexcept;
  /// Off the audio thread, before a prepare(): from that one on a piano on the full board has a felt this
  /// soft where a shifted hammer strikes, a value of the parameter una_corda_felt_scale; at first its
  /// default. Any other piano takes that from the parameter alone.
  void use_una_corda(float felt_scale) noexcept;
  /// Off the audio thread, before a prepare(): from that one on the piano is tuned like this; null: as its
  /// tables have it, which is so at first. A tuning that tune_piano() refuses for this piano makes that
  /// prepare() refuse (invalid_argument).
  void use_tuning(const PianoTuning* tuning) noexcept;

  // -- The microphones' places ------------------------------------------------------------------------------

  /// Where the microphones stand and what they are, from now on and through every later prepare(). Off the
  /// audio thread, one thread at a time, and not during a prepare(). If there are microphones, tell those who
  /// call their work().
  void set_mic_rig(const MicRig& rig) noexcept;
  /// What was set last; the usual rig at first.
  [[nodiscard]] const MicRig& mic_rig() const noexcept { return rig_; }
  /// The microphones that hear the piano, for the front end's helpers and its picture; null where there are
  /// none. Another object, or none, after each prepare(): no helper may be in it meanwhile.
  [[nodiscard]] GrandMicrophones* microphones() noexcept { return mics_.get(); }

  // -- Another piano while it plays (the overview) ----------------------------------------------------------
  //
  // For a thread of the front end, one at a time, and never while a prepare() or a use_...() may run; only
  // make() may.

  /// What the piano there is was made from, but tuned like this; null: as its tables have it. With the keeper
  /// that there is now.
  [[nodiscard]] Order order(const PianoTuning* tuning) const noexcept;
  /// Makes the piano of an order: `made` drops the one it has first. All that can be done before its first
  /// sample is done then (Piano::enter_blocks), so that the audio thread's first block with it is no longer
  /// than the next ones; and its memory is in the order's keeper's hands. It touches no engine, so it may run
  /// while one plays and while one is prepared; the bytes of the live board's table must stay until it
  /// returns. Refuses as a prepare() would, and `made` is then not ready(). On an ordinary thread, for which
  /// 512 KB of stack are enough.
  static Status make(const Order& order, Made& made) noexcept;
  /// The audio thread is to leave its piano, since this one shall take its place: ok, and has_left() will
  /// tell. invalid_argument for one that was made by another order than the present one's, but for the
  /// tuning; not_ready before a prepare(), and while a change is under way.
  Status ask_for(const Made& made) noexcept;
  /// The audio thread has left it. Never, if a prepare() has come in between.
  [[nodiscard]] bool has_left() const noexcept { return change_.has_left(); }
  /// A piano has been asked for, and its change() is still to come. A prepare() ends that.
  [[nodiscard]] bool is_asked() const noexcept { return change_.asked() || change_.has_left(); }
  /// Once the audio thread has left: `made` takes the piano's place, and the old one is in `made`. The next
  /// prepare() is then for this tuning. Some milliseconds. Refused, changing nothing: not_ready before
  /// has_left(), invalid_argument as ask_for() has it. Any other status is a binding's
  /// that failed (bind_executor): the new one plays, but on too few threads.
  Status change(Made& made) noexcept;
  /// ask_for() and change() in one, whatever has been asked for before, for a front end that knows that no
  /// process() runs nor will begin until it returns; also where the last piano has not been taken up yet.
  /// Refused, changing nothing: not_ready before a prepare(), invalid_argument as ask_for() has it. Any other
  /// status is as change() has it.
  Status change_now(Made& made) noexcept;
  /// The piano there is has this tuning, number by number; null: that of its tables.
  [[nodiscard]] bool has_tuning(const PianoTuning* tuning) const noexcept;

  // -- What there is, and its threads -----------------------------------------------------------------------

  /// The piano there is stands on a live board, the small one.
  [[nodiscard]] bool on_live_board() const noexcept { return piano_.live != nullptr; }
  /// It stands on the full one.
  [[nodiscard]] bool on_full_board() const noexcept { return piano_.full != nullptr; }
  /// And its strings have the metal in the bass.
  [[nodiscard]] bool has_metal() const noexcept { return piano_.full != nullptr && piano_.full->has_metal(); }
  /// kThreadsAhead for a piano on the live board; 0 for the two others, which have one group of threads.
  [[nodiscard]] int threads_ahead() const noexcept override {
    return next_.board.empty() || !next_.full.empty() ? 0 : kThreadsAhead;
  }
  /// kThreadsNeeded for a piano on the live board, FullGrand's for one on the full board; on the simplified
  /// one a thread alone keeps up.
  [[nodiscard]] int threads_needed() const noexcept override {
    if (!next_.full.empty()) return FullGrand::kThreadsNeeded;
    return next_.board.empty() ? 1 : kThreadsNeeded;
  }
  /// The full board goes best with as many as it can use, more than one cluster of cores has; the others have
  /// no wish.
  [[nodiscard]] int threads_best() const noexcept override {
    return next_.full.empty() ? 0 : FullGrand::kMostThreads;
  }

  /// The memory of the piano there is, of its microphones and of every later piano goes into `keeper`'s hands
  /// (the overview's "Memory at rest"); null: into nobody's.
  void keep_memory(rt::MemoryKeeper* keeper) noexcept override;

  /// Off the audio thread, right after prepare(rate, max_block, &executor): the piano's steps are shared
  /// among that executor's threads from the next process() on, waiting as Wait says. Refused, nothing
  /// changing: before a prepare() with an executor (not_ready), with another one than prepare() was given
  /// (invalid_argument), or as Piano::bind_executor refuses.
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& threads) noexcept {
    if (!has_piano() || executor() == nullptr) return Status::not_ready;
    if (&threads != executor()) return Status::invalid_argument;
    const Status s = with_piano([&](auto& piano) { return piano.template bind_executor<Wait>(threads); });
    bind_again_ = s == Status::ok ? &GrandPiano::bind_executor<Wait> : nullptr;
    return s;
  }
  /// The same for the second group's executor, prepare()'s `ahead`: the live board's passes go to its
  /// workers. not_ready also for a piano on another board, which has none.
  template <rt::WaitPolicy Wait>
  Status bind_ahead(rt::Executor& threads) noexcept {
    if (piano_.live == nullptr || ahead() == nullptr) return Status::not_ready;
    if (&threads != ahead()) return Status::invalid_argument;
    const Status s = piano_.live->bind_board_executor<Wait>(threads);
    ahead_bound_ = s == Status::ok;
    bind_ahead_again_ = ahead_bound_ ? &GrandPiano::bind_ahead<Wait> : nullptr;
    if (ahead_bound_ && mics_ != nullptr) return mics_->share_threads();
    return s;
  }

  /// The piano it plays, for tests and reports; null before the first prepare() that built one, and while it
  /// plays one on a computed board. Another one after a prepare() that built one, or a change().
  [[nodiscard]] const Piano<sample_t>* piano() const noexcept { return piano_.simple.get(); }
  /// The one on the live board; null where there is none.
  [[nodiscard]] const LivePiano* live_piano() const noexcept { return piano_.live.get(); }
  /// The one on the full board; null where there is none.
  [[nodiscard]] FullGrand* full_piano() noexcept { return piano_.full.get(); }
  /// The same, to look at only.
  [[nodiscard]] const FullGrand* full_piano() const noexcept { return piano_.full.get(); }

  /// On the audio thread, between two calls of process(): from now on a piano on a computed board goes on
  /// being stepped for `seconds` when it could fall asleep, this one and each that comes after it; 0, as at
  /// first: it sleeps at once; infinity: never, and one that sleeps wakes: the small live one in this very
  /// call (Piano::linger_for), the full one with its next block. So after a block in which it slept is the
  /// time to ask: that block has room for the wake, and the next one gets all its threads (which may still
  /// need a block to come up to speed: piano.hpp, "To linger"). A piano on the simplified board falls asleep
  /// as ever: it wakes in a small part of any buffer, and a set may have many.
  void linger_for(double seconds) noexcept BDSM_NONBLOCKING;
  /// What the last call of that said [s].
  [[nodiscard]] double lingers_for() const noexcept { return linger_s_; }

  /// On the audio thread, between two calls of process(): the piano has come to the end of everything that it
  /// has begun. Only the one on the full board goes on, on other threads, when process() has returned, and
  /// then the caller helps them, for the time of one of its blocks at most. To be called once by whoever is
  /// going to ask for many keys (partial_energies). No sample changes by it.
  void finish() const noexcept BDSM_NONBLOCKING;
  /// Likewise: what each partial of key `key` (0 for A0) holds [J], as Piano::partial_energies() has it, for
  /// a picture. While there is no piano, or while it sleeps, 0 and nothing but zeros. It calls finish().
  int partial_energies(int key, std::span<double> to) const noexcept BDSM_NONBLOCKING;

  /// default_piano_spec() of the grand of 211 cm: what BDSM Piano plays at first.
  static PianoSpec standard_piano(double fs) noexcept;
  /// The same of the concert grand of 274 cm.
  static PianoSpec concert_piano(double fs) noexcept;
  /// Whichever of the two describes this piano.
  [[nodiscard]] static SpecOf spec_of(PianoModel model) noexcept {
    return model == PianoModel::grand_274 ? &concert_piano : &standard_piano;
  }
  /// Whether `live` is the table of a small live board that has a place for every string of this piano and
  /// for no other: null if it is; "the file" if it is no whole table; else the first array that is missing or
  /// doesn't fit, "string.note" for the board of a piano with other strings. For whoever has files to choose
  /// from: the two pianos differ by the third strings of seven keys. Reads all of a live board's table, some
  /// milliseconds, and of any other the beginning.
  [[nodiscard]] static const char* misfit(std::span<const std::byte> live, PianoModel model) noexcept;

 protected:  // Engine's hooks, as Engine declares them (the class is final)
  /// The piano for this rate: the one that it has, if it fits, or a new one; at rest at sample 0, without an
  /// executor. As Piano::init and Piano::required_bytes refuse; out_of_memory if there is none.
  Status on_prepare(double sample_rate_hz, int max_block) noexcept override;
  /// Everything at rest at sample 0, and every level where its parameter wants it. A change to another piano
  /// goes on; what has waited for that one is forgotten.
  void on_reset() noexcept BDSM_NONBLOCKING override;
  /// A message for the piano, which acts on it at its present sample; while another one is to come, for that.
  void on_midi(const MidiMessage& m) noexcept BDSM_NONBLOCKING override;
  /// A level begins to move to where its parameter wants it; anything else is the piano's, from now on, or
  /// the next one's.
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
  [[nodiscard]] bool has_work_ahead() const noexcept BDSM_NONBLOCKING override {
    return may_ask() && ahead_bound_;
  }
  /// All of them, or none of its workers while the piano sleeps and its microphones have rung out.
  [[nodiscard]] int on_block_participants_ahead(int cap) noexcept BDSM_NONBLOCKING override;
  /// The audio thread's part in a change to another piano; then the microphones' tick
  /// (GrandMicrophones::tick).
  void on_control_tick() noexcept BDSM_NONBLOCKING override;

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

  /// make(), and the order's movable microphones as well, if it has any: set up as `rig` says, into `mics`.
  /// Both null: without them, for a piano that others are going to hear.
  static Status make(const Order& order, Made& made, const MicRig* rig,
                     std::unique_ptr<GrandMicrophones>* mics) noexcept;
  /// Its part for the computed boards: the piano of `spec`, whose gains are set already, and whose strings
  /// are still tuned each for itself.
  static Status make_on_computed(PianoSpec& spec, Made& made, const MicRig* rig,
                                 std::unique_ptr<GrandMicrophones>* mics) noexcept;
  /// And of that the piano itself, on the small live board.
  static Status make_live(PianoSpec& spec, const PianoStringTable& strings, const LiveBoard& small,
                          Made& made) noexcept;
  /// Or on the full one; `small` is that of the same soundboard.
  static Status make_full(const PianoSpec& spec, const PianoStringTable& strings, const LiveBoard& small,
                          Made& made) noexcept;
  /// The piano of an order is heard by movable microphones.
  [[nodiscard]] static bool with_microphones(const Order& o) noexcept {
    return !o.board.empty() && !o.mic_board.empty();
  }
  /// Two orders make the same piano, but perhaps for the tuning.
  [[nodiscard]] static bool alike(const Order& a, const Order& b) noexcept;
  /// `made` can play what `wanted` asks for.
  [[nodiscard]] static bool serves(const Made& made, const Order& wanted) noexcept;
  /// The microphones and the executors' workers let go of the piano.
  void let_go() noexcept;

  /// One of the three is there.
  [[nodiscard]] bool has_piano() const noexcept BDSM_NONBLOCKING {
    return piano_.simple != nullptr || piano_.live != nullptr || piano_.full != nullptr;
  }
  /// f(the piano), whichever of the three there is; there is one.
  template <class F>
  auto with_piano(F&& f) noexcept {
    if (piano_.full != nullptr) return std::forward<F>(f)(*piano_.full);
    return piano_.live != nullptr ? std::forward<F>(f)(*piano_.live) : std::forward<F>(f)(*piano_.simple);
  }
  /// The same, to look at only.
  template <class F>
  auto with_piano(F&& f) const noexcept {
    if (piano_.full != nullptr) return std::forward<F>(f)(std::as_const(*piano_.full));
    return piano_.live != nullptr ? std::forward<F>(f)(std::as_const(*piano_.live))
                                  : std::forward<F>(f)(std::as_const(*piano_.simple));
  }
  /// linger_s_ to the piano, if it is one that lingers.
  void say_how_long() noexcept BDSM_NONBLOCKING;
  /// The audio thread may look at the piano: it has it, or there is a new one that it may take up.
  [[nodiscard]] bool may_ask() const noexcept BDSM_NONBLOCKING {
    return !change_.gone() || change_.is_back();
  }
  /// The audio thread lets go of its piano: silence from here on, and what the next one has to know of it is
  /// kept.
  void leave() noexcept BDSM_NONBLOCKING;
  /// It may take up the new one, which is there: a block has been opened for its jobs, or it has none.
  [[nodiscard]] bool may_take_up() const noexcept BDSM_NONBLOCKING;
  /// It plays the new one, which hears what has waited for it.
  void take_up() noexcept BDSM_NONBLOCKING;

  /// The full piano has played samples that are still to be handed out, and had the messages that fall into
  /// them (full_grand.hpp, "At once").
  [[nodiscard]] bool plays_ahead() const noexcept BDSM_NONBLOCKING {
    return !change_.gone() && piano_.full != nullptr && piano_.full->ahead() > 0;
  }
  /// In render(), on the full board: it plays at once as much of the host's buffer as it may.
  void play_at_once() noexcept BDSM_NONBLOCKING;

  /// The level that a parameter sets; null: it sets none.
  Level* level_of(int index) noexcept BDSM_NONBLOCKING;
  /// Every level at its target, without a glide.
  void settle_levels() noexcept BDSM_NONBLOCKING;
  /// A parameter that sets no level, to the piano or to its microphones.
  void give(int index, float value) noexcept BDSM_NONBLOCKING;
  /// Entry `entry` of the microphones' (piano_params.hpp), counted from the first one's level.
  void set_microphone(int entry, double v) noexcept BDSM_NONBLOCKING;
  /// The half pedal as the two parameters ask, kept inside the pedal's travel (the overview), to the piano.
  void give_half_pedal() noexcept BDSM_NONBLOCKING;
  /// The stretch's stems, the sidechain and the levels, into the outputs (the overview's "The mix").
  void mix(const float* in_l, const float* in_r, float* out_l, float* out_r, int n) noexcept BDSM_NONBLOCKING;
  /// The same with the movable microphones in the place of the board's stems (the overview).
  void mix_microphones(const float* in_l, const float* in_r, float* out_l, float* out_r,
                       int n) noexcept BDSM_NONBLOCKING;

  /// A parameter as the facade gave it, by its place in the table.
  using Values = std::array<float, piano::param::count>;

  Level gain_;               ///< output_gain_db, as a factor: g
  Level high_band_;          ///< high_band_level_db: h
  Level knocks_;             ///< case_noise_level_db: c
  Level monitor_{0.0, 0.0};  ///< sidechain_monitor, 0 or 1: m
  double smooth_ = 1.0;      ///< the part of the way a level covers in a sample
  ControlParams controls_;   ///< touch, dampers' times and sostenuto as the last event left them
  LiftCurve half_pedal_;     ///< and the half pedal, as the two parameters say it
  bool fresh_ = true;        ///< nothing rendered since prepare() or reset(): levels move at once
  double linger_s_ = 0.0;    ///< lingers_for()
  double full_scale_ = 0.0;  ///< full scale per pascal at the microphones, the board's level in it: G
  Stems stems_;              ///< the present stretch's

  Order next_;                ///< what the next prepare() builds, but for what that one says itself
  MicRig rig_ = usual_rig();  ///< where the movable microphones stand, and what they are
  bool new_block_ = false;    ///< the microphones have not been told of this block yet
  bool turned_ = false;       ///< a parameter has changed since the last tick, which may have to act on it
  bool ahead_bound_ = false;  ///< the live board's passes are bound to ahead()

  // For a change to another piano:
  ChangeOver change_;         ///< whose the piano is, and what waits for the next one
  Values given_{};            ///< every parameter as it is now
  Values left_with_{};        ///< and as it was when the audio thread left the old piano
  std::uint64_t blocks_ = 0;  ///< blocks that the facade had opened by then, and been refused
  /// How to bind a new piano to the same threads: bind_executor() and bind_ahead() with the waiting that they
  /// were called with; null: the piano is not bound.
  using Bind = Status (GrandPiano::*)(rt::Executor&) noexcept;
  Bind bind_again_ = nullptr;        ///< to executor()
  Bind bind_ahead_again_ = nullptr;  ///< to ahead()

  Made piano_;                              ///< the piano there is
  std::unique_ptr<GrandMicrophones> mics_;  ///< its movable microphones, which let go of it first; or null
};

}  // namespace bdsm::engine
