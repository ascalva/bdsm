#pragma once
// -- Engine / FullGrand: the piano on the full soundboard, played like the other two ------------------------
// OBJECT:    FullGrand, the whole piano on a soundboard with all its modes (assemblies/full_player.hpp), its
//            memory, and the functions by which GrandPiano plays any piano: messages, samples, parameters,
//            sleep, threads. LentEars, the place in it for whoever listens.
// INVARIANT: every message and every parameter acts at the sample at which it was given, so the bits of the
//            sound depend neither on the host's buffers nor on the threads; the sound of a sample is there as
//            soon as the host asks for it, without a delay; nothing that a host has sent is forgotten, not
//            even when the piano is left in the middle of one of its blocks; what the audio thread calls
//            allocates nothing, locks nothing and calls no system.
// ENFORCED:  test: test_full_grand.cpp ("the same bits whatever the blocks", "... whatever the threads", "a
//            buffer is played at once", "a parameter that moves", "one that is left in the middle of a
//            block", "more messages than there is room for", "asleep it wakes nobody", "what each partial
//            holds", "another piano while it plays", "the metal in the bass", "refusals", "which table is
//            whose", "T5 ...");
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0021 (why the loop between strings and board is closed once a block, what that costs, and
//            how many threads it takes); full_player.hpp (blocks, and a host that asks for any number of
//            samples); full_piano.hpp (the piano); grand_piano.hpp (who plays it, and how the board is
//            chosen); mics_in_loop.hpp (who listens).
//
// The computed soundboard has 4,607 modes up to 16.2 kHz where the small live board has 1,972 up to 10. A
// piano that solves strings and bridge in every sample cannot carry that many in time. This one closes the
// loop between them once in 32 samples and gives the work of a block, in lists, to six threads (ADR-0021).
//
// GrandPiano talks to its pianos as if they were at the present sample: play this message, take this
// parameter, give me the next n samples. Two of them are. This one is a block or two away, on whatever
// threads have time. This file is the translation:
//
//   GrandPiano asks                       and here
//   process(a message, no samples)        the message goes into the player's ring, for the present sample
//   set_control_params, set_half_pedal    the numbers that have changed go there, one by one, and behind them
//                                           the word to take them all at once ("Numbers through a ring")
//   process(nothing, n samples)           the blocks may begin whose samples have all come; it returns when
//                                           the sound of these n is there; or it hands out n samples of those
//                                           that have been played at once ("At once")
//   asleep()                              strings and board are at rest and no block is under way: the next
//                                           call has work for one thread only
//   reset(), and to leave it              what is under way is finished first
//
// No delay. The microphones' filters hear a force 72 samples later at the earliest, and a block that is one
// late is therefore still in time (loop_microphones.hpp). So the player never has to hold the sound back.
//
// At once. GrandPiano asks for 32 samples at the most, since its messages and ticks come in between. For the
// workers each such call is a new job, and the audio thread stays with it until they have come over from the
// last one (list_job.hpp, "Seeing the workers in"). A host would wait for that in every buffer: measured with
// six threads, for 37% of a buffer of 128 samples and for 23% of one of 64. But the host's buffer brings all
// its messages at the beginning. So GrandPiano sends them ahead, each for its sample, and has all their
// samples played in one go (play_ahead()). The calls for these then find them done, and the host waits for 25
// to 27% and for 2%. No parameter may change on the way, for it would come too late. What another thread
// brings in the meantime (a microphone's new place, another piano) has no sample of its own, and acts behind
// them.
//
// Numbers through a ring. The touch, the dampers' times and the pedal's curve are the control layer's, which
// runs on the thread that begins a block. The audio thread may not write there. What it wants to say goes
// through the ring as pairs of what and how much, in order with the notes, and is put together again on the
// other side, in a copy that belongs to that side. A number that is as it was is not said again.
//
// Who listens. The piano has its ears for good, but they are only a place: LentEars passes everything on to
// the microphones that somebody has lent it, or to nobody. So a second piano can be made while the first one
// plays, and the microphones move from the one to the other in an instant (GrandPiano's "Another piano while
// it plays").
//
// Built in. How strong the dampers are and how soft the shifted hammer's felt is are parts of the strings'
// own tables here. A player's change of either is heard after the next prepare (grand_piano.hpp).
//
// The metal in the bass (ADR-0009). What the board's table has, the piano has. A table may give the strings'
// ends three directions instead of two: up and down, across, and along the string. Then every string holds
// its bridge in its own direction as well, like a thin rod of steel, softly struck or not; and one that
// swings far gets longer by it, which pulls on the bridge and on the string itself (loop_sources.hpp,
// loud_key.hpp). On a table of two directions the strings do neither, and the piano is the one of before to
// the last bit. So there is nothing to choose here but the table. The ears need the third direction as well,
// or nobody hears what the strings pull there.
//
// Threads. Six at most, whatever the front end has: more would take the last fast cores of an M2 Pro from the
// host, and then all of them wait for each other (ADR-0021 6). With fewer than five it cannot keep up when
// much is played.
//
// Memory. For the Steinway B 54 MB of the board's and 56 of the strings', all of it on the heap and held
// here; the object itself has 0.1 MB. keep() gives all of that to a keeper but the object, which is whoever's
// who has made it.
//
// Not here: how the board's table is found and what the strings' tension is (grand_piano.cpp); the levels
// and the mix; the threads (rt/executor.hpp).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "bdsm/assemblies/case_ahead.hpp"
#include "bdsm/assemblies/full_player.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/control/control_layer.hpp"
#include "bdsm/control/control_spec.hpp"
#include "bdsm/control/curves.hpp"
#include "bdsm/engine/mics_in_loop.hpp"
#include "bdsm/junctions/loop_board.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/memory_keeper.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm::engine {

// ===========================================================================================================
// Who listens
// ===========================================================================================================

/// Ears that belong to somebody else (the overview, "Who listens"): SoundInLoop for a player, whoever has
/// lent them or nobody. The rows of the piano and the filters' tick are for the lender to compare
/// (FullGrand::lend).
class LentEars {
 public:
  /// The tick of the filters that will be lent [samples]: a whole number of blocks.
  void set_tick(int samples) noexcept { tick_ = samples; }
  /// From the next block on these listen; null: nobody. While no block is under way.
  void lend(MicsInLoop* ears) noexcept BDSM_NONBLOCKING { ears_ = ears; }
  /// MicsInLoop::change(), if there is somebody.
  void change(int what, double value) noexcept BDSM_NONBLOCKING {
    if (ears_ != nullptr) ears_->change(what, value);
  }

  /// Any rows.
  [[nodiscard]] bool fits(LoopRows /*rows*/) const noexcept { return true; }
  /// The next block and its forces, or none.
  void hear(std::int64_t first, const double* forces) noexcept BDSM_NONBLOCKING {
    if (ears_ != nullptr) ears_->hear(first, forces);
  }
  /// In how many lists they work in this block.
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return ears_ != nullptr ? ears_->steps() : 0; }
  /// Step `step` begins; how many units it has.
  int open(int step) noexcept BDSM_NONBLOCKING { return ears_ != nullptr ? ears_->open(step) : 0; }
  /// Unit `unit` of it.
  void run(int step, int unit) noexcept BDSM_NONBLOCKING {
    if (ears_ != nullptr) ears_->run(step, unit);
  }
  /// What rings inside is gone.
  void clear() noexcept BDSM_NONBLOCKING {
    if (ears_ != nullptr) ears_->clear();
  }
  /// A new beginning.
  void reset() noexcept BDSM_NONBLOCKING {
    if (ears_ != nullptr) ears_->reset();
  }
  /// What the filters say of themselves (LoopMicrophones::heard_after), who may not be there yet.
  [[nodiscard]] std::int64_t heard_after(std::int64_t blocks) const noexcept BDSM_NONBLOCKING {
    return blocks * kLoopBlock / tick_ * tick_ + tick_;
  }

 private:
  MicsInLoop* ears_ = nullptr;  ///< whose they are; null: nobody listens
  int tick_ = 2 * kLoopBlock;   ///< set_tick()'s
};
static_assert(SoundInLoop<LentEars>);

// ===========================================================================================================
// The piano
// ===========================================================================================================

/// The piano on the full soundboard (the overview). On the heap, since its threads hold its address: neither
/// copyable nor movable. One thread at a time for everything but bind and unbind, which are for a thread that
/// prepares, while no audio runs.
class FullGrand {
 public:
  using Board = LoopBoard;                     ///< the soundboard, whose loop is closed in blocks
  using Player = FullPlayer<Board, LentEars>;  ///< who plays the piano in a host's buffers
  static constexpr int kMostThreads = 6;       ///< that work on it at once, the audio thread among them
  static constexpr int kThreadsNeeded = 5;     ///< with fewer, buffers come late when much is played
  static_assert(MicsInLoop::kKept >= Player::kKept);

  /// Not ready until init().
  FullGrand() noexcept = default;
  /// Waits until no worker is inside.
  ~FullGrand() { player_.unbind(); }
  FullGrand(const FullGrand&) = delete;
  FullGrand& operator=(const FullGrand&) = delete;

  // =========================================================================================================
  // Off the audio thread
  // =========================================================================================================

  /// Whether the file `full` is the table in blocks, for this sample rate, of the soundboard that the small
  /// live board's table `live` was made from: null if it is; "the file" if it is no whole table; else the
  /// first array that is missing or doesn't fit ("block.samples": it is not one in blocks; "block.rate_hz":
  /// it is for another rate; "mode.freq_hz": for another soundboard). The modes tell. A small live board has
  /// those of the whole one below 10 kHz, unchanged, so they are the first of the full one's, number for
  /// number, and two soundboards never agree in a thousand frequencies. init() doesn't look at this: a piano
  /// can be played on two boards that don't belong together, but it is then set by the one and heard on the
  /// other. Reads all of `full`, about a millisecond, unless the first look says no.
  [[nodiscard]] static const char* misfit(std::span<const std::byte> full, std::span<const std::byte> live,
                                          double rate_hz) noexcept;
  /// Whether a piano on the board of this table's file has the metal in the bass (the overview): the strings'
  /// ends have three directions there. False for a file that is no table in blocks. Reads its directory.
  [[nodiscard]] static bool brings_metal(std::span<const std::byte> full) noexcept;

  /// The piano `spec` on the full board of `table`, with the strings' numbers in `strings`. `small`: the
  /// small live board that was made from the same soundboard, for the two places at which the case is heard.
  /// For at most `threads` threads (0: none but the caller's). Nobody listens at first. What the arguments
  /// point to may go afterwards. invalid_argument for a table of another sample rate or of a piano with other
  /// strings, for a small board that numbers the strings otherwise, and for what the parts refuse;
  /// out_of_memory. A little over a second. Once for each object.
  Status init(const PianoSpec& spec, const PianoStringTable& strings, const LoopTable& table,
              const LiveBoard& small, int threads) noexcept;
  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// Its strings have the metal in the bass (the overview), and its ears should hear three directions.
  [[nodiscard]] bool has_metal() const noexcept { return board_.rows().axes == kLoopAxes; }

  /// The blocks from now on go to the executor's workers as well, waiting as Wait says. FullPlayer::bind().
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& threads) noexcept {
    const Status s = player_.template bind<Wait>(threads);
    bound_ = s == Status::ok;
    return s;
  }
  /// What is under way is done, and the workers are let go.
  void unbind_executor() noexcept {
    player_.unbind();
    bound_ = false;
  }
  /// An executor's workers share the blocks.
  [[nodiscard]] bool executor_bound() const noexcept BDSM_NONBLOCKING { return bound_; }

  /// `ears` listen from the next block on; null: nobody. They must outlive the piano, or a lend(nullptr).
  /// invalid_argument, and nobody listens, for ears that were made for other rows or another tick. After
  /// finish().
  Status lend(MicsInLoop* ears) noexcept;
  /// Its memory goes into `keeper`'s hands (rt/memory_keeper.hpp); null: into nobody's.
  void keep(rt::MemoryKeeper* keeper) noexcept;

  // =========================================================================================================
  // As any piano of GrandPiano's (assemblies/piano.hpp has the same functions)
  // =========================================================================================================

  /// Silence, and sample 0: keys and pedals up, no message waits. What a player has turned stays.
  void reset() noexcept BDSM_NONBLOCKING;
  /// `count` messages for the present sample, then the next n samples, 0 to kControlPeriod. `record`, unless
  /// it is null: the case's pressure at its two places [Pa] goes there, and zeros in the place of the board's
  /// two microphones and of the network, which this piano has not got. (The two nulls stand where other
  /// pianos have their outputs.) While ahead() is more than 0 the messages are ignored, since they have been
  /// sent, and n is no more than that.
  void process(const TimedMidi* messages, int count, std::nullptr_t /*left*/, std::nullptr_t /*right*/, int n,
               const PianoTelemetry* record = nullptr) noexcept BDSM_NONBLOCKING;
  /// How many threads the coming blocks may have: `participants`, but no more than kMostThreads and than
  /// init() was told of.
  void set_job_participants(int participants) noexcept BDSM_NONBLOCKING {
    participants_ = std::clamp(participants, 1, most_);
  }

  /// The touch, the dampers' times and the sostenuto from the present sample on. Of ControlParams the numbers
  /// that a player can turn: the touch curve's three, the ramp's two, and the mode.
  bool set_control_params(const ControlParams& params) noexcept BDSM_NONBLOCKING;
  /// The curve of every pedal that lifts dampers, from the present sample on.
  bool set_half_pedal(const LiftCurve& curve) noexcept BDSM_NONBLOCKING;
  /// Nothing, and false: the soft pedal's felt is built in (the overview, "Built in").
  static bool set_una_corda_felt(double /*scale*/) noexcept BDSM_NONBLOCKING { return false; }
  /// Nothing, and false: the dampers' strength is built in, too.
  static bool set_damper_strength(double /*factor*/) noexcept BDSM_NONBLOCKING { return false; }
  /// It stays awake for so long after it has fallen silent (FullPlayer::linger_for); infinity: always.
  void linger_for(double seconds) noexcept BDSM_NONBLOCKING {
    linger_s_ = seconds;
    (void)player_.linger_for(seconds);  // no room: process() says it again
  }
  /// It has nothing to do before the first sample.
  static bool enter_blocks() noexcept BDSM_NONBLOCKING { return true; }

  /// Strings and board are at rest, nothing waits, and no block is under way. (The ears may ring on.)
  [[nodiscard]] bool asleep() const noexcept BDSM_NONBLOCKING { return player_.quiet(); }
  /// How many samples process() has given since the reset.
  [[nodiscard]] std::int64_t sample_time() const noexcept BDSM_NONBLOCKING { return player_.time() - ahead_; }
  /// The piano's description.
  [[nodiscard]] const PianoSpec& spec() const noexcept { return spec_; }
  /// The player's keys and pedals. After finish().
  [[nodiscard]] const ControlLayer& control() const noexcept { return player_.piano().control(); }
  /// The case, for where it is.
  [[nodiscard]] const CaseAhead::Noise& case_noise() const noexcept { return player_.knocks().noise(); }
  /// How much later than the board's its sound arrives at place j [samples].
  [[nodiscard]] int case_delay(int j) const noexcept { return player_.knocks().delay(j); }
  /// What each partial of key `key` (0 for A0) holds [J], as Piano::partial_energies() has it: at the last
  /// block's end, 32 samples ago at most. How many partials it has, as far as there is room; 0 for a key that
  /// is not there. O(partials), and their square for a string that goes by its own. After finish().
  int partial_energies(int key, std::span<double> to) const noexcept BDSM_NONBLOCKING;

  // =========================================================================================================
  // What only this one needs
  // =========================================================================================================

  /// The most samples that play_ahead() takes: whole blocks.
  static constexpr int kFarthest = Player::kMostSamples;
  static_assert(kFarthest % kLoopBlock == 0);
  /// A message for a sample that play_ahead() is about to play, `offset` samples behind the present one; in
  /// the order of the offsets. Only while ahead() is 0.
  void send_ahead(const TimedMidi& message, int offset) noexcept BDSM_NONBLOCKING { send(message, offset); }
  /// The next `samples` samples at once, 1 to kFarthest (the overview). process() then hands them out. Only
  /// while ahead() is 0.
  void play_ahead(int samples) noexcept BDSM_NONBLOCKING;
  /// So many samples have been played that nobody has fetched yet.
  [[nodiscard]] int ahead() const noexcept BDSM_NONBLOCKING { return ahead_; }

  /// What has been begun is done, here if nobody else does it. Then no other thread is in the piano.
  void finish() noexcept BDSM_NONBLOCKING { player_.finish(); }
  /// After finish(): every message that no block has taken goes to f(message), and every change acts now
  /// (FullPlayer::take_back).
  template <class F>
  void take_back(F&& f) noexcept BDSM_NONBLOCKING {
    player_.take_back(f);
  }
  /// The same, and the messages wait again: so whoever wants to set something at once, while no audio runs,
  /// is not overtaken by what was said before.
  void catch_up() noexcept BDSM_NONBLOCKING {
    finish();
    take_back([this](const TimedMidi& m) noexcept BDSM_NONBLOCKING { send(m); });
  }
  /// MicsInLoop::change(what, value) at the present sample. False, and nothing happens, if the ring is full:
  /// then say it again.
  bool tell_ears(int what, double value) noexcept BDSM_NONBLOCKING { return say(kEars + what, value); }
  /// The sample up to which, but not including, process() has come. The sound can be read as far as that, and
  /// ahead() samples farther.
  [[nodiscard]] std::int64_t heard() const noexcept BDSM_NONBLOCKING { return player_.heard() - ahead_; }

  /// The player, for reports and tests.
  [[nodiscard]] Player& player() noexcept BDSM_NONBLOCKING { return player_; }

 private:
  /// What a change in the ring is about (the overview, "Numbers through a ring").
  enum Change : int {
    kGamma,                 ///< TouchCurve::gamma,
    kSpeedMin,              ///< v_min_mps
    kSpeedMax,              ///< and v_max_mps
    kReleaseFast,           ///< ReleaseRamp::fast_s
    kReleaseSlow,           ///< and slow_s
    kSostenuto,             ///< 1: SostenutoMode::keys_down, 0: mechanical
    kBite,                  ///< LiftCurve::bite
    kWidth,                 ///< and width
    kNumbers,               ///< so many numbers have a value
    kTakeTouch = kNumbers,  ///< the first six act from here on
    kTakePedal,             ///< and the last two
    kEars                   ///< from here on they are MicsInLoop's
  };

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Both boards have the same strings, and number them alike.
  [[nodiscard]] static bool same_strings(const LoopTable& table, const LiveBoard& small) noexcept;

  /// A message into the ring, for `offset` samples behind the player's present one. If there is no room, the
  /// next play_ahead() sees to what may hang on it.
  void send(const TimedMidi& message, int offset = 0) noexcept BDSM_NONBLOCKING {
    TimedMidi there = message;
    there.offset = offset;
    if (!player_.send(there)) behind_ = true;
  }
  /// A change into the ring; false if there is no room.
  bool say(int what, double value) noexcept BDSM_NONBLOCKING {
    if (player_.change(what, value, 0)) return true;
    behind_ = true;
    return false;
  }
  /// The numbers from `first` on, as far as they are news, and then `take`.
  bool tell(std::span<const double> numbers, int first, int take) noexcept BDSM_NONBLOCKING;
  /// Something has been lost, for more came at once than the ring holds: all numbers are said again, and all
  /// keys and pedals go up, since a release may be among it.
  void make_up() noexcept BDSM_NONBLOCKING;

  /// FullPlayerPlan::changed.
  static void changed(void* me, int what, double value) noexcept BDSM_NONBLOCKING {
    static_cast<FullGrand*>(me)->change(what, value);
  }
  /// A change comes out of the ring, on the thread that begins the block.
  void change(int what, double value) noexcept BDSM_NONBLOCKING;

  // -- For good, from init() --------------------------------------------------------------------------------
  bool ready_ = false;                       ///< ready()
  int most_ = 1;                             ///< the most threads that may work on it
  PianoSpec spec_;                           ///< spec()
  std::unique_ptr<HeapArena> board_memory_;  ///< the board's
  Board board_;                              ///< the soundboard
  LentEars ears_;                            ///< the place for whoever listens

  // -- The audio thread's -----------------------------------------------------------------------------------
  bool bound_ = false;                   ///< executor_bound()
  bool behind_ = false;                  ///< the ring was full
  int participants_ = 1;                 ///< of the coming blocks
  int ahead_ = 0;                        ///< ahead()
  double linger_s_ = 0.0;                ///< linger_for()'s
  ControlParams touch_;                  ///< set_control_params()'s last,
  LiftCurve pedal_;                      ///< and set_half_pedal()'s
  std::array<double, kNumbers> told_{};  ///< what the ring has taken of these; not a number: nothing yet

  // -- Theirs who begin the blocks --------------------------------------------------------------------------
  ControlParams taken_touch_;  ///< the same as it has come out of the ring,
  LiftCurve taken_pedal_;      ///< number by number

  Player player_;  ///< the piano and its blocks. The last member: it goes first, and waits for the threads
};

}  // namespace bdsm::engine
