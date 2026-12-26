#pragma once
// -- Assemblies / OwnBlocks: the live board's own modes of every key, four samples at a time ----------------
// OBJECT:    the modes that each key of the live board has for itself, those that stand for everything above
//            the split: how fast every string's end would move with them if nobody pushed, what the pushes of
//            the last samples add to that, and what the microphones hear of them.
// INVARIANT: every mode goes through every push with ModalBank's own step, so its state is rounded as the
//            bank's, but for the order in which the pushes of a key's strings on a mode are added up; no push
//            acts late; the numbers do not depend on which thread runs which piece, nor on the vector width;
//            no function of a block allocates, locks or calls the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_body.cpp (against the bank, sample by sample, with none, one and two blocks of
//            look-ahead; the energy balance); static: BDSM_NONBLOCKING, by -Werror=function-effects in the
//            tests wherever the compiler has it.
// SEE:       live_board.hpp ("Above the split": what these modes are); live_blocks.hpp (the modes below it,
//            whose schedule this one keeps: the pass some blocks ahead, the pushes' answers from tables);
//            live_body.hpp (both together under the strings); own_blocks.cpp (the tables).
//
// A key has a set of these modes for each direction, some 16 of them, and only the key's own one to three
// strings push on them and move with them. All sets have the same modes; what differs is how much each
// string has of each. So the steps of four sets are one computation on four numbers at a time:
//
//   set     the own modes of one key in one direction
//   pack    four sets side by side, of four neighboring keys: every array has a set's number in one of four
//           lanes
//   seat    where a string's end has its numbers: pack, string (0, 1, 2), lane; 12 to a pack. Seats without a
//           string are pushed with 0 and read by nobody.
//   chunk   four packs: eight neighboring keys, four of them up and down, the same four across, then the
//           other four. What a sample does with a chunk touches no other one, and its 48 seats are three of
//           Apple's cache lines in every array (128 bytes each, and the arrays begin on one): so chunks can
//           go to different threads.
//
// The schedule is that of LiveBlocks, sample for sample: a pass takes in a block of pushes and reads off the
// free speeds of a later block; what is pushed meanwhile acts through tables. Here a table is small, for each
// set and each lag d a symmetric 3 x 3 matrix K_d between its strings. Whoever pushes a chunk does what the
// next two samples need of it at once. The rest are pieces for others (later), and they may wait until the
// sample after the push has been solved in the rows: that is when the strings' other threads get their work
// (live_body.hpp).
//
// A push is a sample late in coming: the force on a string's end is known when the rows' motion is
// (live_body.hpp), and by then the thread that has it may already be at work on the next sample. So the two
// sides count for themselves: free_moves() is about the sample to come, push_now() about the last one solved.
//
// A microphone hears the acceleration of these modes alone: p = sum ra (v+ - v) / T. So it is one row that
// nobody pushes, whose speed now less its speed a sample ago is the sound.
//
// What it costs, for 88 keys with 14 broad modes and 2 give modes each way (Apple M2 Pro, one thread, us a
// sample, the least of some hundred short runs beside other programs, 2026-12-25): the pass 3.6; the free
// moves 0.3; what a push does at the strings 0.15 for each lag, and at two microphones 0.1. So the pushes of
// a sample take some 0.8, and what they do later 1.1 with a block of look-ahead and 2.1 with two.
//
// Not here: the solution of a sample, and the threads.

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/sync.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

/// What a class that lists its arrays does with the list (OwnBlocks::each_array): counts the arena's bytes
/// for them ...
struct CountArrays {
  std::size_t bytes = 0;  ///< so far
  /// One array of n numbers; shared: it begins on a cache line of its own (rt::kSharingGranule).
  template <class T>
  void operator()(const std::span<T>&, std::size_t n, bool shared = false) noexcept {
    bytes += shared ? Arena::bytes_for<T, Arena::kMaxAlign>(n) : Arena::bytes_for<T>(n);
  }
};
/// ... and takes them from it.
struct TakeArrays {
  Arena& arena;  ///< from here
  /// Likewise.
  template <class T>
  void operator()(std::span<T>& x, std::size_t n, bool shared = false) noexcept {
    x = shared ? arena.alloc<T, Arena::kMaxAlign>(n) : arena.alloc<T>(n);
  }
};

/// The keys' own modes in blocks of four samples (the file's overview). Built from a LiveBoard at plan time;
/// it owns no memory. The order of calls is LiveBlocks's, block by block:
///
///   unit(p) for every p, on any threads; then join()
///   begin()
///   4 times:  free_moves(c, a) for every chunk c;  solve;  solved();
///             push_now(c, e) for every chunk;  heard();  offer(), and later(p) for every p
class OwnBlocks {
 public:
  static constexpr int kSamples = LiveBlocks::kSamples;   ///< samples in a block
  static constexpr int kLanes = 4;                        ///< sets in a pack
  static constexpr int kStrings = LiveBoard::kMaxUnison;  ///< strings that a set may have
  static constexpr int kSeats = kLanes * kStrings;        ///< seats in a pack
  static constexpr int kChunkKeys = 8;                    ///< keys in a chunk, in both directions
  static constexpr int kChunkPacks = kChunkKeys / kLanes * LiveBoard::kDirections;  ///< its packs
  static constexpr int kChunkSeats = kChunkPacks * kSeats;                          ///< and seats
  static constexpr int kMostAhead = LiveBlocks::kMostAhead;  ///< blocks of look-ahead, at most

  OwnBlocks() noexcept = default;
  OwnBlocks(const OwnBlocks&) = delete;
  OwnBlocks& operator=(const OwnBlocks&) = delete;

  // =========================================================================================================
  // Building (plan time)
  // =========================================================================================================

  /// The arena bytes that init() takes for board b; 0 if b is not ready(), has no keys, or ahead is not 0 ..
  /// kMostAhead.
  [[nodiscard]] static std::size_t required_bytes(const LiveBoard& b, int ahead) noexcept;
  /// What it would have for board b, which is ready(): how many seats ...
  [[nodiscard]] static int seats_for(const LiveBoard& b) noexcept {
    return static_cast<int>(sizes(b, 0).packs) * kSeats;
  }
  /// ... and units of a pass.
  [[nodiscard]] static int units_for(const LiveBoard& b) noexcept {
    return (static_cast<int>(sizes(b, 0).packs) + kUnitPacks - 1) / kUnitPacks;
  }
  /// Build the blocks of board b's own modes, at rest, with a pass `ahead` blocks ahead of the samples, 0 ..
  /// kMostAhead. invalid_argument where required_bytes() is 0; out_of_memory for an arena too small. Either
  /// leaves it unusable (ready() is false). O(ends x modes) for every lag.
  Status init(Arena& arena, const LiveBoard& b, int ahead) noexcept;

  /// init() has succeeded (and no later one failed).
  [[nodiscard]] bool ready() const noexcept { return ready_; }
  /// How many keys have strings.
  [[nodiscard]] int keys() const noexcept { return keys_; }
  /// How many sets, the empty ones among them that fill the last chunk up.
  [[nodiscard]] int sets() const noexcept { return packs_ * kLanes; }
  /// How many chunks.
  [[nodiscard]] int chunks() const noexcept BDSM_NONBLOCKING { return packs_ / kChunkPacks; }
  /// The set of the k-th key that has strings, in direction 0 (up and down) or 1 (across): four keys up and
  /// down, the same four across, then the next four.
  [[nodiscard]] static constexpr int set_of(int k, int direction) noexcept {
    return (k / kLanes * LiveBoard::kDirections + direction) * kLanes + k % kLanes;
  }
  /// How many modes a set has.
  [[nodiscard]] int modes() const noexcept { return modes_; }
  /// How many seats, the empty ones among them.
  [[nodiscard]] int seats() const noexcept { return packs_ * kSeats; }
  /// The seat of string i (0 .. 2) of set s.
  [[nodiscard]] static constexpr int seat_of(int s, int i) noexcept {
    return s / kLanes * kSeats + i * kLanes + s % kLanes;
  }
  /// The seat of the board's end `end` (LiveBoard's numbering).
  [[nodiscard]] int seat_of(int end) const noexcept BDSM_NONBLOCKING { return seat_[at(end)]; }
  /// What a push of 1 N on string j of set s does to the speed of its string i in the same sample
  /// [m/s per N].
  [[nodiscard]] double answer(int s, int i, int j) const noexcept {
    return table(0)[at(s / kLanes * kPairs + pair(i, j)) * kLanes + at(s % kLanes)];
  }

  // =========================================================================================================
  // The state
  // =========================================================================================================

  /// At rest, before a first block.
  void clear() noexcept BDSM_NONBLOCKING;
  /// Give mode m of set s the place q [m] and the speed v [m/s]: after clear() or stop(), and before
  /// start_here().
  void put(int s, int m, double q, double v) noexcept BDSM_NONBLOCKING {
    double* const x = state_of(s, m);
    x[0] = q, x[kLanes] = v;
  }
  /// After the last put(): the strings' ends move as the modes do.
  void start_here() noexcept BDSM_NONBLOCKING;
  /// Mode m of set s: its place [m] after stop(), or before the first block ...
  [[nodiscard]] double position(int s, int m) const noexcept BDSM_NONBLOCKING { return state_of(s, m)[0]; }
  /// ... and its speed [m/s].
  [[nodiscard]] double velocity(int s, int m) const noexcept BDSM_NONBLOCKING {
    return state_of(s, m)[kLanes];
  }
  /// Every push into the modes, after the last one, wherever in a block that is; the next block begins there.
  /// On one thread, and no pass may be under way.
  void stop() noexcept BDSM_NONBLOCKING;
  /// The modes after the last push. It changes nothing: they walk there in a copy, from where the passes have
  /// brought them. On one thread, and no pass may be under way. O(modes) for each sample of the way.
  [[nodiscard]] ModesNow now() const noexcept BDSM_NONBLOCKING;

  // =========================================================================================================
  // The modes' side: the pass for the next block
  // =========================================================================================================

  /// How many units, pieces of the pass.
  [[nodiscard]] int units() const noexcept { return (packs_ + kUnitPacks - 1) / kUnitPacks; }
  /// Multiply-adds of unit p in a block, some: for sharing the units out (LiveBlocks::cost_of).
  [[nodiscard]] int cost_of(int p) const noexcept {
    return (end_of(p) - p * kUnitPacks) * kLanes * modes_ * kSamples * (2 * kStrings + mics_ + 8);
  }
  /// Unit p of the pass: its sets take in the block of pushes that is due, and say how fast their seats and
  /// what the microphones hear of them will move in the block that the pass is for.
  void unit(int p) noexcept BDSM_NONBLOCKING;
  /// The end of the pass, after every unit.
  void join() noexcept BDSM_NONBLOCKING;

  // =========================================================================================================
  // The samples' side
  // =========================================================================================================

  /// The next block begins, whose pass is done. With a look-ahead push_now() and heard() of the last sample
  /// before it may come after this. The pass for the block `ahead` blocks after it may begin when they are
  /// done: it takes these pushes in, and writes where heard() has read.
  void begin() noexcept BDSM_NONBLOCKING;

  /// By how much the speed [m/s] of each seat of chunk c changes in the block's next sample if nothing pushes
  /// in it: a[i], at the seats' own places in it. Once a sample, before the chunk's push.
  void free_moves(int c, double* a) noexcept BDSM_NONBLOCKING;
  /// The sample's forces are known: push_now() is about it from now on, and free_moves() about the next one.
  void solved() noexcept BDSM_NONBLOCKING {
    due_block_ = block_, due_ = m_;
    ++m_;
  }
  /// That sample's forces e[i] [N] on the seats of chunk c, 0 on the empty ones: they move the strings' ends,
  /// and the later samples and the modes will feel them.
  void push_now(int c, const double* e) noexcept BDSM_NONBLOCKING;
  /// After every chunk's push: what the microphones hear of it. Then offer() has to be called, before the
  /// next sample's heard(); and then later(p) for every piece p, by any thread, in any order, before the
  /// heard() of the sample after that one and before the next offer().
  void heard() noexcept BDSM_NONBLOCKING;
  /// The last push is the one that later() is about, until the next offer().
  void offer() noexcept BDSM_NONBLOCKING { offered_block_ = last_block_, offered_ = last_; }
  /// How many pieces later() comes in.
  [[nodiscard]] int later_pieces() const noexcept BDSM_NONBLOCKING {
    return (packs_ + kPiecePacks - 1) / kPiecePacks;
  }
  /// Numbers of a table that piece p reads: for sharing the pieces out.
  [[nodiscard]] int cost_of_later(int p) const noexcept {
    const int packs = packs_ - p * kPiecePacks < kPiecePacks ? packs_ - p * kPiecePacks : kPiecePacks;
    return packs * kLanes * (2 * kPairs + kStrings * mics_);
  }
  /// Piece p of what the offered push does from the third sample after it on, and at the microphones from the
  /// second.
  void later(int p) noexcept BDSM_NONBLOCKING;

  // -- What the last push left ------------------------------------------------------------------------------

  /// Every seat's speed [m/s] after its chunk's last push (after start_here(): at the start), seats()
  /// numbers.
  [[nodiscard]] const double* flows() const noexcept BDSM_NONBLOCKING { return speed_.data(); }
  /// What microphone j hears of these modes [Pa] in the last push's sample.
  [[nodiscard]] double pressure(int j) const noexcept BDSM_NONBLOCKING { return pressure_[at(j)]; }

 private:
  static constexpr int kPairs = 6;  ///< numbers of a symmetric 3 x 3 matrix
  static constexpr int kUnitPacks =
      12;  ///< packs in a unit: some 2 us of work, as much as LiveBlocks's units
  static constexpr int kPiecePacks = 16;  ///< packs in a piece of later()
  /// What a push does at the strings this many samples later is worked out with the push, and at the
  /// microphones one less; the rest by later() (the overview).
  static constexpr int kSoon = 2;

  static constexpr std::size_t kB = kSamples;  ///< samples in a block, as a size
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  static constexpr std::size_t kSlots = LiveBlocks::kSlots;  ///< blocks whose numbers are kept
  /// Which of the kSlots places a block's numbers have.
  static constexpr std::size_t slot(std::int64_t block) noexcept {
    return static_cast<std::size_t>(block) % kSlots;
  }
  /// Where the number for strings i and j stands among a matrix's six: (0,0) (0,1) (0,2) (1,1) (1,2) (2,2).
  static constexpr int pair(int i, int j) noexcept {
    return i <= j ? i * (5 - i) / 2 + j : j * (5 - j) / 2 + i;
  }

  /// The widest vector for the four sets of a pack.
  using Vec = simd::vec<double, simd::chunk_width<double, kLanes>()>;
  static constexpr int kW = Vec::width;   ///< its numbers
  static constexpr int kJ = kLanes / kW;  ///< vectors for a pack's four sets

  /// One mode, the same in every set.
  struct Mode {
    double ncq = 0.0, ndk = 0.0, y0 = 0.0;  ///< the step's numbers: -c_q, -delta, y0 (ModalBank)
    double loss_t = 0.0;                    ///< T times the damping (LiveBlocks's kLossT)
    double half_m = 0.0, half_k = 0.0;      ///< half its mass and half its stiffness
    /// Its free speed in the block that follows its state (0) and in the ones after that, sample by sample:
    /// per place, and per speed.
    double reach[1 + kMostAhead][2][kSamples] = {};
  };

  /// How much of everything a board makes.
  struct Sizes {
    int keys = 0;           ///< that have strings
    std::size_t packs = 0;  ///< of their sets
    std::size_t modes = 0;  ///< of a set
    std::size_t mics = 0;   ///< microphones
    std::size_t lags = 0;   ///< tables K_d
    std::size_t ends = 0;   ///< of strings
  };
  /// The sizes for board b with `ahead` blocks of look-ahead; no packs if they cannot be built.
  static Sizes sizes(const LiveBoard& b, int ahead) noexcept;
  /// op(array, how many) for every array, or op(array, how many, true) for one of which several threads write
  /// parts: required_bytes() counts them, init() takes them.
  template <class Op>
  void each_array(const Sizes& z, Op&& op) noexcept {
    const std::size_t seats = z.packs * kSeats, units = (z.packs + kUnitPacks - 1) / kUnitPacks,
                      pieces = (z.packs + kPiecePacks - 1) / kPiecePacks, chunks = z.packs / kChunkPacks;
    op(seat_, z.ends), op(mode_, z.modes);
    op(state_, z.packs * z.modes * 2 * kLanes);
    op(weight_, seats * z.modes), op(hear_, z.packs * z.mics * z.modes * kLanes);
    op(answer_, z.lags * z.packs * kPairs * kLanes), op(heard_lag_, z.lags * z.mics * seats);
    op(speeds_, units * z.modes * kB * kLanes), op(heard_share_, units * kB * z.mics);
    // By seats, whose chunks go to different threads.
    constexpr bool kShared = true;
    op(pushes_, kSlots * kB * seats, kShared), op(free_, kSlots * kB * seats, kShared);
    op(soon_, kSlots * kB * seats, kShared), op(later_, kSlots * kB * seats, kShared);
    op(now_, seats, kShared), op(speed_, seats, kShared), op(heard_part_, chunks);
    op(heard_free_, kSlots * kB * z.mics);
    op(heard_soon_, kSlots * kB * z.mics), op(heard_later_, kSlots * kB * pieces * z.mics);
    op(heard_, z.mics), op(pressure_, z.mics);
  }
  /// The weights of key k's set in a direction: its strings' and the microphones', from board b. k counts the
  /// keys that have strings, key is its number on the board.
  void take_set(const LiveBoard& b, int k, int key, int direction) noexcept;
  /// The tables K_d and the microphones' for `lags` lags, from the weights and the modes' step.
  void make_tables(int lags, const LiveBoard& b) noexcept;

  // -- Where things are -------------------------------------------------------------------------------------

  /// The pack after unit p's last one.
  [[nodiscard]] int end_of(int p) const noexcept BDSM_NONBLOCKING {
    return (p + 1) * kUnitPacks < packs_ ? (p + 1) * kUnitPacks : packs_;
  }
  /// Mode m of set s: its place, and kLanes numbers on its speed.
  [[nodiscard]] double* state_of(int s, int m) const noexcept BDSM_NONBLOCKING {
    return &state_[at((s / kLanes * modes_ + m) * 2 * kLanes + s % kLanes)];
  }
  /// The speeds of string i of pack p per speed of a mode: [modes][kLanes].
  [[nodiscard]] const double* weights(int p, int i) const noexcept BDSM_NONBLOCKING {
    return &weight_[at((p * kStrings + i) * modes_ * kLanes)];
  }
  /// What microphone j hears of the modes of pack p: [modes][kLanes].
  [[nodiscard]] const double* hearing(int p, int j) const noexcept BDSM_NONBLOCKING {
    return &hear_[at((p * mics_ + j) * modes_ * kLanes)];
  }
  /// K_d of every pack: [packs][kPairs][kLanes].
  [[nodiscard]] const double* table(int d) const noexcept BDSM_NONBLOCKING {
    return &answer_[at(d * packs_ * kPairs * kLanes)];
  }
  /// In an array of [kSlots][kB][n]: sample k from the start of a block on, as far as its pushes reach.
  [[nodiscard]] static double* sample_of(std::span<double> x, std::size_t n, std::int64_t block,
                                         int k) noexcept BDSM_NONBLOCKING {
    return x.data() + (slot(block + k / kSamples) * kB + at(k % kSamples)) * n;
  }
  /// The last sample, from a block's start on, that a push of this block reaches directly.
  [[nodiscard]] int last_direct() const noexcept BDSM_NONBLOCKING { return kSamples * (1 + ahead_) - 1; }

  // -- The work ---------------------------------------------------------------------------------------------

  /// The next block is the first one: the modes stand at its start.
  void restart() noexcept BDSM_NONBLOCKING;
  /// One mode of a pack's four sets through some samples of pushes (own_blocks.cpp, which alone uses it).
  template <bool Audit>
  void go(const Mode& c, const double* w, int apart, const double* const* e, int samples, Vec (&q)[kJ],
          Vec (&v)[kJ], Vec (&lost)[kJ]) const noexcept BDSM_NONBLOCKING;
  /// f() for every mode as it is after the last push (likewise).
  template <class F>
  void each_now(F&& f) const noexcept BDSM_NONBLOCKING;
  /// How fast the seats of pack p, and what the microphones hear of it (added to heard, [kB][mics]), move in
  /// four samples, for the speeds nu [modes][kB][kLanes] of its modes: into x[kB], each at the pack's seats.
  void share(int p, const double* nu, double* const* x, double* heard) const noexcept BDSM_NONBLOCKING;
  /// What the pushes e do d samples later at the seats of packs first, ..., end - 1: y += K_d e.
  void answer(int d, const double* e, int first, int end, double* y) const noexcept BDSM_NONBLOCKING;
  /// ... and at the microphones: y[j] is added to.
  void hear(int d, const double* e, int first, int end, double* y) const noexcept BDSM_NONBLOCKING;

  /// What a chunk's push is at the microphones, on a cache line of its own: several threads write theirs at
  /// the same time.
  struct alignas(rt::kSharingGranule) Heard {
    double x[kSoon][kMaxBoardMics];  ///< in its own sample, and in the next one
  };

  int packs_ = 0, keys_ = 0, modes_ = 0, mics_ = 0, ahead_ = 0;
  double h_ = 0.0;                  ///< half a sample [s]
  std::int64_t done_ = 0;           ///< the passes that are done, and the block that the next one is for
  std::int64_t block_ = -1;         ///< the block whose samples are under way; -1 before the first
  int m_ = 0;                       ///< its next sample, for free_moves()
  std::int64_t due_block_ = 0;      ///< of the push under way (solved): its block
  int due_ = 0;                     ///< and its sample
  std::int64_t last_block_ = 0;     ///< the same of the last push that is complete
  int last_ = 0;                    ///< (heard)
  std::int64_t offered_block_ = 0;  ///< the same of the push that later() is about
  int offered_ = 0;                 ///< (offer)
  bool ready_ = false;

  std::span<int> seat_;            ///< per end of the board
  std::span<Mode> mode_;           ///< per mode of a set
  std::span<double> state_;        ///< [packs][modes][q, v][kLanes]
  std::span<double> weight_;       ///< [packs][kStrings][modes][kLanes]: a string's speed per speed of a mode
  std::span<double> hear_;         ///< [packs][mics][modes][kLanes]: the sound's row, 1/T in it [Pa s/m]
  std::span<double> answer_;       ///< [lags][packs][kPairs][kLanes]: K_d [m/s per N]
  std::span<double> heard_lag_;    ///< [lags][mics][seats]: the same for the microphones [Pa/N]
  std::span<double> pushes_;       ///< [kSlots][kB][seats] [N]
  std::span<double> free_;         ///< [kSlots][kB][seats]: the free speeds, from the pass [m/s]
  std::span<double> heard_free_;   ///< [kSlots][kB][mics]: ... at the microphones
  std::span<double> speeds_;       ///< [units][modes][kB][kLanes]: room for a pack's free speeds
  std::span<double> heard_share_;  ///< [units][kB][mics]: every unit's part of heard_free_
  std::span<double> soon_;         ///< [kSlots][kB][seats]: what pushes do within kSoon samples
  std::span<double> later_;        ///< ... and what earlier ones do, from later()
  std::span<double> heard_soon_;   ///< [kSlots][kB][mics]: the same at the microphones ...
  std::span<double> heard_later_;  ///< [kSlots][kB][pieces][mics]: ... every piece's part by itself
  std::span<Heard> heard_part_;    ///< per chunk
  std::span<double> now_;          ///< [seats]: the speeds in the sample under way
  std::span<double> speed_;        ///< [seats]: the speeds at its start
  std::span<double> heard_;        ///< [mics]: the microphones' rows after the last sample
  std::span<double> pressure_;     ///< [mics] [Pa]
};

}  // namespace bdsm
