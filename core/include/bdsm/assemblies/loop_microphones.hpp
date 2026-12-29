#pragma once
// -- Assemblies / LoopMicrophones: the microphones that hear a full piano -----------------------------------
// OBJECT:    LoopMicrophones, the microphones' filters (output/mic_filters.hpp) as the ears of a piano
//            that goes in blocks of 32 samples (full_piano.hpp): they take the forces on the bridges
//            block by block, do their rounds beside the piano's own lists, and keep what each microphone
//            hears until the host wants it.
// INVARIANT: each microphone's sound is that of the filters under the same forces, bit for bit, whoever
//            does the units and however the host cuts the time. What can be heard once stands: no later
//            block changes it. So the host may read it while the piano goes on. A pause in the filters'
//            work leaves out nothing but zeros. No function on the audio path allocates, locks or calls
//            the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_loop_microphones.cpp (against the filters fed by hand and against the sum that
//            defines them; pauses; a clear at any block; refusals; nothing allocates);
//            test_full_player.cpp (with a whole piano, any buffers, on threads); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       full_piano.hpp (EarsInLoop: what a piano asks of its ears); mic_filters.hpp (the filters and
//            their rounds); full_player.hpp (who reads the sound); live_microphones.hpp (the same filters
//            on the piano that goes sample by sample).
//
// The filters work in ticks of 64 samples: when a tick's forces are in, a round of four steps makes the
// sound of the next 64 samples. Such a tick is two of the piano's blocks. (At 96 kHz it is 128 samples
// and four blocks, and everything in this overview that counts samples counts twice as many.)
//
//   block 0   put its forces in
//   block 1   put its forces in | the round's four steps | take the sound of the 64 samples behind this
//             block
//   block 2   put its forces in
//   ...
//
// Each entry is a step for the piano (EarsInLoop::steps), done in a list of the piano's while that is
// busy with its board. So the round costs time and nobody waits for it.
//
// Nobody waits for the sound either. No microphone hears a force at once: the filters' first sound comes
// 72 samples behind it. That is why a round makes sound that lies ahead, up to 64 samples behind the last
// force that it knows (mic_filters.hpp, "Ahead"). When b blocks are done, everything before sample
// heard_after(b) can be heard:
//
//   b                  0     1     2     3     4   ...
//   forces up to       0    32    64    96   128
//   heard_after(b)    64    64   128   128   192
//
// A host that asks for the samples up to t has brought all events before t, so the blocks that end at t
// or before can be done; and heard_after() of these is never less than t. The piano has no delay of its
// own, therefore, however the host cuts the time.
//
// What can be heard stands. The host may read the sound up to heard_after(b) while the piano is at block
// b or later. So a clear(), which "all sound off" brings, takes nothing of that back: what the
// microphones have ringing inside is gone, and the last 32 to 64 samples that were made already are
// heard.
//
// Rest. The filters hold sound for some three seconds after the last force. When that is over, and the
// piano still sleeps, there is nothing in them but zeros. Then they rest: the forces are not put in, no
// round is worked out, and a little unit writes silence. The first force wakes them, in its own block.
// The filters' clock stands still meanwhile. That is no matter but for the sample from which on a table
// may be heard (MicFilters::hand_over): while notes ring say 0, as soon as possible. New tables are taken
// in by a round only, and it takes them some time to fade in. So whoever hands one over to microphones at
// rest wakes them with listen_for().
//
// Not here: the tables and where a microphone stands, its level, its place between the loudspeakers, the
// sound of the case (engine/grand_microphones.hpp has all of that for the live piano).

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/output/gliding_delay.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/rt/arena.hpp"

#if !defined(BDSM_EMBEDDED)
namespace bdsm {

/// The microphones of a full piano (the overview): ears as EarsInLoop has them. They own no memory: the
/// arena and the filters' plan must outlive them.
class LoopMicrophones {
 public:
  using Filters = output::MicFilters;                 ///< who makes the sound
  static constexpr int kBlock = kLoopBlock;           ///< samples in a block of the piano
  static constexpr int kSteps = Filters::kSteps + 2;  ///< the most lists of a block: put, the round, take
  static constexpr int kMostKept = 1 << 20;           ///< the most samples that stay to be read

  /// Not ready until init().
  LoopMicrophones() noexcept = default;
  LoopMicrophones(const LoopMicrophones&) = delete;
  LoopMicrophones& operator=(const LoopMicrophones&) = delete;

  // =========================================================================================================
  // Plan time
  // =========================================================================================================

  /// Arena bytes that init() takes, exactly; 0 for what it refuses.
  [[nodiscard]] static std::size_t required_bytes(Filters::Spec s, int kept) noexcept {
    if (!fit(s, kept)) return 0;
    return Filters::required_bytes(s) + Arena::bytes_for<double>(at(s.mics) * length_for(s, kept)) +
           Arena::bytes_for<double>(at(s.inputs) + at(s.plan->tick()));
  }
  /// The filters `s`, whose inputs are the rows of the piano's loop, in their order; silent, all tables
  /// free. `s.most_block` does not count. `kept`: how many samples behind heard_after() of the block
  /// under way can be read. invalid_argument for what Filters::invalid_field() names, for a tick that is
  /// no whole number of blocks, and for `kept` outside kBlock .. kMostKept; out_of_memory for an arena
  /// too small. Either leaves them not ready().
  Status init(Arena& arena, Filters::Spec s, int kept) noexcept {
    ready_ = false;
    if (!fit(s, kept)) return Status::invalid_argument;
    if (const Status made = filters_.init(arena, s); made != Status::ok) return made;
    mask_ = length_for(s, kept) - 1;
    sound_ = arena.alloc<double>(at(s.mics) * (mask_ + 1));
    inputs_ = s.inputs, tick_ = s.plan->tick();
    line_ = arena.alloc<double>(at(inputs_) + at(tick_));
    if (arena.failed()) return Status::out_of_memory;
    // The longest that anything stays in the filters: the response, the way behind it, and the blocks of
    // the last layer, whose input is a block old when its output begins and whose output takes another
    // block.
    rings_for_ = s.plan->end() + output::GlidingDelay::reach(s.most_delay) +
                 4 * s.plan->layer(output::MicPlan::kLayers - 1).size;
    ready_ = true;
    clean_ = false;
    reset();
    return Status::ok;
  }
  /// init() has succeeded, and no later one failed.
  [[nodiscard]] bool ready() const noexcept { return ready_; }

  /// The filters: their builder's side (borrow(), numbers(), hand_over()) is for any thread; set_on() and
  /// set_offset() are for the thread that calls hear(), before it does.
  [[nodiscard]] Filters& filters() noexcept BDSM_NONBLOCKING { return filters_; }

  /// Every table that has been handed over takes its place at once, and all sound is forgotten, as after
  /// a reset(). For the preparing thread: so a piano has its microphones from its first sample on.
  void settle() noexcept {
    if (!ready_) return;
    std::fill(line_.begin(), line_.end(), 0.0);
    while (!filters_.full()) filters_.put(line_.data());
    filters_.begin();
    filters_.run();
    clean_ = false;
    reset();
  }

  // =========================================================================================================
  // What the piano asks of its ears (EarsInLoop)
  // =========================================================================================================

  /// They are made for these rows, or for the strings' first two directions of three: then they do not hear
  /// what the strings pull along themselves.
  [[nodiscard]] bool fits(LoopRows rows) const noexcept {
    return ready_ && (rows.count() == inputs_ || (rows.axes == kLoopAxes && 2 * rows.strings == inputs_));
  }

  /// The block that begins at sample `first`, and the forces in it, [row][32] [N]; nullptr: none.
  void hear(std::int64_t first, const double* forces) noexcept BDSM_NONBLOCKING {
    forces_ = forces;
    before_ = static_cast<int>(first % tick_);
    next_ = first + kBlock;
    // 1. Awake or at rest. They go to rest with a whole tick only, but may wake in the middle of one.
    quiet_ = forces != nullptr ? 0 : std::min(quiet_ + kBlock, rings_for_);
    const bool nothing = quiet_ >= rings_for_ && listens_ == 0;
    rests_ = nothing && (rests_ || before_ == 0);
    listens_ = std::max(listens_ - kBlock, 0);
    // 2. What there is to do in this block.
    const bool last = before_ + kBlock == tick_;
    steps_ = rests_ ? (last ? 1 : 0) : (last ? kSteps : 1);
  }
  /// In how many lists they work in this block.
  [[nodiscard]] int steps() const noexcept BDSM_NONBLOCKING { return steps_; }
  /// Step `step` begins; how many units it has. The round begins with its first step, when all forces are
  /// in.
  int open(int step) noexcept BDSM_NONBLOCKING {
    if (rests_ || step == 0 || step == kSteps - 1) return 1;
    if (step == 1) {
      filters_.begin();
      put_ = 0, unit_ = 0;
    } else {
      unit_ += filters_.units_of(step - 2);  // the filters count through all steps
    }
    return filters_.units_of(step - 1);
  }
  /// Unit `unit` of it.
  void run(int step, int unit) noexcept BDSM_NONBLOCKING {
    if (rests_) return silence();
    if (step == 0) return put();
    if (step < kSteps - 1) return filters_.unit(unit_ + unit);
    std::array<double*, Filters::kMostMics> out{};
    for (int m = 0; m < filters_.mics(); ++m) out[at(m)] = place(m, next_);
    filters_.take(out.data(), tick_);
  }
  /// All that rings inside is gone; what can be heard already stays (the overview). It writes some 15 MB
  /// if anything has sounded, a few milliseconds.
  void clear() noexcept BDSM_NONBLOCKING {
    if (!ready_) return;
    if (!clean_) {
      filters_.clear();
      // The sound of the first tick, which no round makes: it is silence. Then taking is a tick ahead of
      // putting in for good.
      std::array<double*, Filters::kMostMics> nowhere{};
      nowhere.fill(line_.data() + inputs_);
      filters_.take(nowhere.data(), tick_);
    }
    clean_ = true;
    put_ = 0;
    quiet_ = rings_for_, rests_ = true;
  }
  /// A new beginning: also the sound that is there is gone, and the next block begins at sample 0.
  void reset() noexcept BDSM_NONBLOCKING {
    clear();
    std::fill(sound_.begin(), sound_.end(), 0.0);
    steps_ = 0;
  }

  // =========================================================================================================
  // What is heard
  // =========================================================================================================

  /// When `blocks` blocks have been heard since the reset, the sound of every sample before this one can
  /// be read.
  [[nodiscard]] std::int64_t heard_after(std::int64_t blocks) const noexcept BDSM_NONBLOCKING {
    return blocks * kBlock / tick_ * tick_ + tick_;
  }
  /// The sound at microphone `mic` in the samples `first` to first + n - 1, counted from the reset:
  /// out[0 .. n - 1] [Pa]. Any thread, also while later blocks are under way; but none before
  /// heard_after(b) - kept, if block b has begun. Samples before the first one are silence.
  void sound(int mic, std::int64_t first, int n, double* out) const noexcept BDSM_NONBLOCKING {
    const double* const line = sound_.data() + at(mic) * (mask_ + 1);
    for (int i = 0; i < n; ++i) out[i] = line[static_cast<std::size_t>(first + i) & mask_];
  }

  /// They go on working for the next `samples` samples at least, whatever the piano does: a new table is
  /// on its way. A second of it is plenty. For the thread that calls hear(), before it does.
  void listen_for(int samples) noexcept BDSM_NONBLOCKING { listens_ = std::max(listens_, samples); }
  /// They have nothing in them and nothing to do. For the thread that calls hear(), or when no block is
  /// under way.
  [[nodiscard]] bool rests() const noexcept BDSM_NONBLOCKING { return rests_; }

 private:
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// Whether init() takes these. Sets what of `s` is not the caller's: a tick's sound is taken as soon as
  /// it is made.
  static bool fit(Filters::Spec& s, int kept) noexcept {
    if (s.plan == nullptr || !s.plan->ready()) return false;
    s.most_block = s.plan->tick();
    return Filters::invalid_field(s) == nullptr && s.plan->tick() % kBlock == 0 && kept >= kBlock &&
           kept <= kMostKept;
  }
  /// The samples that are kept of each microphone, a power of two: those to be read, and a tick that is
  /// being written meanwhile.
  static std::size_t length_for(const Filters::Spec& s, int kept) noexcept {
    return std::bit_ceil(at(kept) + at(s.plan->tick()));
  }
  /// Where microphone m's tick of sound that begins at sample `first` stands, in one piece.
  double* place(int m, std::int64_t first) noexcept BDSM_NONBLOCKING {
    return sound_.data() + at(m) * (mask_ + 1) + (static_cast<std::size_t>(first) & mask_);
  }
  /// The block's forces go into the filters, sample by sample. They may have been cleared, or have
  /// rested, in the first part of this tick: then that is silence.
  void put() noexcept BDSM_NONBLOCKING {
    double* const x = line_.data();
    if (put_ < before_ || forces_ == nullptr) std::fill_n(x, inputs_, 0.0);
    for (; put_ < before_; ++put_) filters_.put(x);
    for (int m = 0; m < kBlock; ++m) {
      if (forces_ != nullptr)
        for (int i = 0; i < inputs_; ++i) x[i] = forces_[i * kBlock + m];
      filters_.put(x);
    }
    put_ += kBlock;
    clean_ = false;
  }
  /// At rest: the next tick's sound is silence.
  void silence() noexcept BDSM_NONBLOCKING {
    for (int m = 0; m < filters_.mics(); ++m) std::fill_n(place(m, next_), tick_, 0.0);
  }

  // -- For good, from init() ------------------------------------------------------------------------
  Filters filters_;          ///< the filters
  std::span<double> sound_;  ///< [microphone][mask_ + 1]: sample t at t & mask_ [Pa]
  std::span<double> line_;   ///< [inputs + tick]: the forces of one sample; and a tick that nobody hears
  std::size_t mask_ = 0;     ///< the length of a microphone's row less one
  int inputs_ = 0;           ///< the filters' inputs
  int tick_ = kBlock;        ///< samples of a tick
  int rings_for_ = 0;        ///< samples after the last force in which something can still be in the filters
  bool ready_ = false;       ///< ready()

  // -- The block under way --------------------------------------------------------------------------
  const double* forces_ = nullptr;  ///< hear()'s
  std::int64_t next_ = 0;           ///< the first sample behind it
  int before_ = 0;                  ///< samples of its tick that lie before it
  int steps_ = 0;                   ///< steps()
  int unit_ = 0;                    ///< the first unit of the open step, as the filters count

  // -- From block to block --------------------------------------------------------------------------
  int put_ = 0;        ///< samples of the present tick that are in the filters
  int quiet_ = 0;      ///< samples since the last force, up to rings_for_
  int listens_ = 0;    ///< listen_for()'s, what is left of it
  bool rests_ = true;  ///< rests()
  bool clean_ = true;  ///< nothing has been put in since the last clear()
};

}  // namespace bdsm
#endif  // !BDSM_EMBEDDED
