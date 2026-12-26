#pragma once
// -- Assemblies / LiveBody: the live board under the strings, with their pull solved for --------------------
// OBJECT:    the whole live board as what the strings' ends stand on: all its modes in blocks of four
//            samples, the ways from every string's end to them, and in each sample the one motion on which
//            strings and board agree.
// INVARIANT: in every sample the force on each string's end is the one that the string has for the very move
//            that the board makes under all forces of that sample: nothing is felt late, in either direction;
//            what the strings give is what the modes get (one set of weights for both ways); the bits do not
//            depend on which thread runs which piece; no function of a block allocates, locks or calls the
//            system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_body.cpp (against the same board written out mode by mode in the engine's bank
//            and solved with a full matrix, sample by sample, with none, one and two blocks of look-ahead;
//            the energy balance of every sample; the pieces in any order); structural (one set of weights
//            for both ways); static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0012 3 and Appendix A (the form; why the bridge can be solved in its rows); live_board.hpp
//            (points, rows, own modes); live_blocks.hpp and own_blocks.hpp (the modes in time);
//            junctions/cluster_blocks.hpp (the strings above it); live_ahead.hpp (its passes on threads of
//            their own); live_body.cpp (the matrices).
//
// A piano's 236 strings have 472 ends' directions on the bridges, and the full board's matrix between them
// has 472 x 472 numbers: too many to multiply by in every sample. But the live board meets them in only some
// 130 rows, and what does not go through the rows, the keys' own modes, couples no more than three strings
// each. So the sample is solved in the rows, and the rest set by set.
//
// Let v be the ends' speeds, u the rows', o what the own modes add; B = W C the way from the rows to the ends
// (live_board.hpp); T the sample. For one sample write
//
//   e = -(Z d + R)          the forces on the ends: d is how much their speed changes in this sample, R is
//                           what the strings pull if it does not, Z what they answer to the change; both
//                           come from the strings (cluster_blocks.hpp)
//   du = a - z,  z = -M_0 f          the rows: a if nobody pushed, M_0 what a push does at once
//   do = b + Y e                     the own modes, set by set, likewise
//   d = B du + do,  f = B^T e        the two ways
//
// Put the last three into the first: (1 + Z Y) e = -(Z (B du + b) + R). With M = (1 + Z Y)^-1, a 3 x 3 matrix
// for each set, and Q = M Z, which is symmetric:
//
//   x = M (Z b + R)                  the strings' pull if the rows kept their speed
//   e = -(x + Q B du)
//   f = -(y + S du)                  y = B^T x,  S = B^T Q B: what the strings on them are to the rows
//   z = H (y + S a)                  H = (M_0^-1 + S)^-1 = (1 + M_0 S)^-1 M_0
//
// M, Q, S and H are the plan's. S couples only rows of one run (a bridge and a direction), H all of them. So
// a sample is, in this order:
//
//   gather   1  b                             the own modes' free moves
//            2  x, then W^T x                 set by set; then what that is at the points
//   solve    3  y = C^T (W^T x)               at the rows
//            4  a, z = H (y + S a), du = a - z
//            5  f = -(y + S du)               and the rows are pushed: their speeds u, the points' C u
//   spread   6  s = W (C u)                   the rows' motion at every end, made anew from their speeds
//            7  e = -(x + Q (s - s before))   and the own modes are pushed: v = s + o
//
// In its own sample a row moves as the solution says. From the next one on its speed is read from the modes,
// which have felt f. So a rounding in H moves one sample's forces by as much, and nothing drifts.
//
// Who does what. gather and spread go by chunks of eight keys (own_blocks.hpp): a chunk has its strings' ends
// in both directions, its own modes, and the few points between the first and the last one that its strings
// stand on. No chunk needs another one. The solution is one thread's. What its forces do in later samples is
// added up in pieces: what the next one needs (soon), and the rest (later). So a sample is two stretches of
// work that several threads can share:
//
//   the ends       for each chunk: spread of sample k, then at once gather of sample k + 1;
//                  beside them, piece by piece, what the forces of k do in k + 1
//   the solution   solve of k + 1, on one thread;
//                  beside it, piece by piece, what the forces of k do in k + 2 and after that
//
// On one thread the same functions follow each other (sample), and the bits are the same. The pieces of the
// modes' pass are LiveBlocks's, with OwnBlocks's units as one band more; a second group of threads
// can make them ahead of the samples (live_ahead.hpp).
//
// Many points of a live board are rows themselves (the table's maker takes the rows from among the points).
// For those C is a one and zeros, and they are copied; only the others are products. W is a small full matrix
// for each pack: its twelve seats, and the 5 to 12 points that these read.
//
// Audits. The passes leave the modes up to a dozen samples behind the strings. energy() and audit_sample()
// walk the rest of the way in copies, sample by sample in the bank's arithmetic, and change nothing.
//
// What it costs, on the table of record under 236 strings (Apple M2 Pro, one thread, us a sample; the least
// of some hundred short runs beside other programs, 2026-12-25):
//
//                              the pass    gather   solve   spread   soon   later   together
//   without look-ahead           29          1.4     3.7     2.5      0.9     1.2       38
//   a block of look-ahead        29          1.5     3.8     2.7      1.2     7.3       46
//   two blocks                   29          1.5     3.7     2.7      1.2    14.0       50
//
// The same board written out, sample by sample, takes some 250. The solution's 140 kB of tables are
// a little more than the nearest cache holds: its parts take 2.5 us together if each is measured by itself.
//
// Why blocks of four samples. With the kernels as they are, blocks of two and of eight both make the pass a
// third dearer; what comes later is 3.5 us with two and 19 with eight.
//
// Not here: the strings; the threads; how an instrument chooses its board.

#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/assemblies/board_blocks.hpp"
#include "bdsm/assemblies/live_blocks.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/own_blocks.hpp"
#include "bdsm/config.hpp"
#include "bdsm/la/dense_strips.hpp"
#include "bdsm/la/symmetric_strips.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// The live board under the strings (the file's overview). Built from a LiveBoard at plan time, then told
/// what the strings are; it owns no memory. The order of calls on one thread, for each block of four samples:
///
///   begin()               with the pass for this block, unless its pieces have been run already
///   4 times: sample(r)    then force(), flow(), move() and pressure() tell of it
class LiveBody {
 public:
  static constexpr int kSamples = LiveBlocks::kSamples;  ///< samples in a block

  LiveBody() noexcept = default;
  LiveBody(const LiveBody&) = delete;
  LiveBody& operator=(const LiveBody&) = delete;

  // =========================================================================================================
  // Building (plan time)
  // =========================================================================================================

  /// The arena bytes that init() takes for board b; 0 if it would refuse.
  [[nodiscard]] static std::size_t required_bytes(const LiveBoard& b, int ahead) noexcept;
  /// How many seats it would have for board b, which is ready() ...
  [[nodiscard]] static int seats_for(const LiveBoard& b) noexcept { return OwnBlocks::seats_for(b); }
  /// ... and in how many units its passes would come.
  [[nodiscard]] static int units_for(const LiveBoard& b) noexcept {
    return LiveBlocks::units_for(b) + OwnBlocks::units_for(b);
  }
  /// Build the body of board b, at rest, with the modes' pass `ahead` blocks ahead of the samples, 0 to
  /// LiveBlocks::kMostAhead. It needs take_strings() before its first sample. invalid_argument for another
  /// number, for a board that is not ready() or has no strings, and for one on which a key's strings stand on
  /// both bridges; out_of_memory for an arena too small. Either leaves it unusable (ready() is false).
  Status init(Arena& arena, const LiveBoard& b, int ahead) noexcept;
  /// What the strings are: z[i] >= 0 [N s/m], by how much the force on end i answers a change of its speed
  /// within a sample (Z), rows() numbers. invalid_argument for a number that is negative or not finite;
  /// unstable for strings that are so much stiffer than the board that a sample could not be solved to ten
  /// digits (live_body.cpp has the limit, some 250 times what a piano's strings are to the board of record),
  /// and where a number goes out of double's range. Either leaves it unusable. The same numbers again cost
  /// nothing. O(ends x rows^2 + rows^3).
  Status take_strings(const double* z) noexcept;

  /// init() has succeeded, and no later one failed: there are modes, and they have passes.
  [[nodiscard]] bool built() const noexcept { return built_; }
  /// ... and so has take_strings(): it can take samples.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return ready_; }
  /// How many ends of strings stand on it: every string up and down, then every string across, as
  /// LiveBoard numbers them.
  [[nodiscard]] int rows() const noexcept BDSM_NONBLOCKING { return ends_; }
  /// How many microphones.
  [[nodiscard]] int mics() const noexcept { return board_.mics(); }
  /// How many blocks the pass runs ahead.
  [[nodiscard]] int ahead() const noexcept { return board_.ahead(); }

  // =========================================================================================================
  // The state
  // =========================================================================================================

  /// Whether a bank holds this board written out (LiveAtEveryString), by its size: for load() and store().
  template <class T>
  [[nodiscard]] bool fits(const ModalBank<T>& bank) const noexcept {
    return built_ && bank.ports() == ends_ && bank.modes() == board_.modes() + own_modes();
  }
  /// At rest, before a first block.
  void clear() noexcept BDSM_NONBLOCKING;
  /// Take the motion of a bank that holds this board written out (LiveAtEveryString): every mode's place and
  /// speed. The next block begins there. O(modes x patterns).
  template <class T>
  void load(const ModalBank<T>& bank) noexcept BDSM_NONBLOCKING {
    board_.load(bank);
    own_.clear();
    for (int n = board_.modes(); n < board_.modes() + own_modes(); ++n)
      own_.put(set_of(n), mode_of(n), bank.position(n), bank.velocity(n));
    start_here();
  }
  /// Give the motion back to that bank: after stop(), or before the first block.
  template <class T>
  void store(ModalBank<T>& bank) const noexcept BDSM_NONBLOCKING {
    bank.set_states([this](int n) noexcept BDSM_NONBLOCKING { return place_of(n); },
                    [this](int n) noexcept BDSM_NONBLOCKING { return speed_of(n); });
  }
  /// Ends the block under way after the last sample, wherever in it that is: every mode is then there, and
  /// the next block begins there. On one thread, and no pass may be under way.
  void stop() noexcept BDSM_NONBLOCKING {
    board_.settle();
    own_.stop();
  }
  /// The energy of all modes after the last sample [J]. It changes nothing. O(modes x patterns) for each
  /// sample since the passes' state; on one thread, and no pass may be under way.
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
    return board_.now().energy + own_.now().energy;
  }
  /// What the last sample did with the energy, at the same price. To be asked before the next pass, begin()
  /// or stop(): after them its loss can no longer be told, and is 0 here (ModesNow::lost).
  [[nodiscard]] BoardSampleAudit audit_sample() const noexcept BDSM_NONBLOCKING;

  // =========================================================================================================
  // The modes' side: the pass for the next block, in LiveBlocks's pieces
  // =========================================================================================================

  /// The bands of the modes below the split, and one more for the keys' own modes.
  [[nodiscard]] int bands() const noexcept { return board_.bands() + 1; }
  /// The units of all of them; those of a band follow each other.
  [[nodiscard]] int units() const noexcept { return board_.units() + own_.units(); }
  /// How many units band b has.
  [[nodiscard]] int units_of_band(int b) const noexcept {
    return b < board_.bands() ? board_.units_of_band(b) : own_.units();
  }
  /// The band of unit p.
  [[nodiscard]] int band_of(int p) const noexcept {
    return p < board_.units() ? board_.band_of(p) : board_.bands();
  }
  /// Multiply-adds of unit p in a block, some (LiveBlocks::cost_of).
  [[nodiscard]] int cost_of(int p) const noexcept {
    return p < board_.units() ? board_.cost_of(p) : own_.cost_of(p - board_.units());
  }
  /// The same of band b's prepare() and finish() together.
  [[nodiscard]] int cost_of_band(int b) const noexcept {
    return b < board_.bands() ? board_.cost_of_band(b) : 0;
  }
  /// Before band b's units.
  void prepare(int b) noexcept BDSM_NONBLOCKING {
    if (b < board_.bands()) board_.prepare(b);
  }
  /// Unit p.
  void unit(int p) noexcept BDSM_NONBLOCKING {
    if (p < board_.units())
      board_.unit(p);
    else
      own_.unit(p - board_.units());
  }
  /// After band b's units.
  void finish(int b) noexcept BDSM_NONBLOCKING {
    if (b < board_.bands()) board_.finish(b);
  }
  /// The end of the pass, after every band.
  void join() noexcept BDSM_NONBLOCKING {
    board_.join();
    own_.join();
  }
  /// The pass for the next block is done.
  [[nodiscard]] bool passed() const noexcept BDSM_NONBLOCKING { return board_.passed(); }
  /// LiveBlocks::passes() ...
  [[nodiscard]] std::int64_t passes() const noexcept BDSM_NONBLOCKING { return board_.passes(); }
  /// ... and block().
  [[nodiscard]] std::int64_t block() const noexcept BDSM_NONBLOCKING { return board_.block(); }
  /// The whole pass, on one thread.
  void pass() noexcept BDSM_NONBLOCKING {
    for (int b = 0, p = 0; b < bands(); ++b) {
      prepare(b);
      for (const int end = p + units_of_band(b); p < end; ++p) unit(p);
      finish(b);
    }
    join();
  }

  // =========================================================================================================
  // The samples' side
  // =========================================================================================================

  /// The next block begins, after its pass, which is done here if nobody has done it. The pass for the block
  /// ahead() blocks after it may begin when the last sample before it is done, heard() included. With a
  /// look-ahead that sample's spread() and heard() may still be owed here; without one the pass is this one.
  void begin() noexcept BDSM_NONBLOCKING {
    if (!passed()) pass();
    next_block();
  }
  /// The same where its pass is known to be done. Passes for later blocks may be under way.
  void next_block() noexcept BDSM_NONBLOCKING {
    board_.begin();
    own_.begin();
  }

  /// begin() in two steps, for whoever has threads that make the passes ahead (LiveBodyAhead). The block
  /// begins here; once the last sample before it is done, the passes that need it may begin ...
  void turn() noexcept BDSM_NONBLOCKING { begin(); }
  /// ... which is for others: this one makes each pass when its block begins.
  void open_ahead() noexcept BDSM_NONBLOCKING {}

  /// The block's next sample, all of it on this thread. r[i]: R at end i, what its string pulls with [N] if
  /// the end keeps its speed (the overview). rows() numbers. (offer() comes before heard() here, so of the
  /// keys' own modes it offers the push of the sample before. That is still in time.)
  void sample(const double* r) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < ends_; ++i) pull_[seat(i)] = r[i];
    for (int c = 0; c < chunks(); ++c) gather(c, pull_.data());
    solve();
    offer();
    for (int p = 0; p < later_pieces(); ++p) soon(p), later(p);
    for (int c = 0; c < chunks(); ++c) spread(c);
    heard();
  }

  // -- A sample in parts, for whoever shares it out ---------------------------------------------------------
  //
  // For each sample, in this order: gather() for every chunk of keys, on any threads; solve() on one; then
  // spread() for every chunk, on any threads; heard() on one. A chunk may go from the spread() of one sample
  // straight on to the gather() of the next: then heard() comes after that. soon(p), for every p, comes
  // between one solve() and the next. offer() comes after heard(), and then later(p), for every p, before the
  // next soon() and the next offer().

  /// How many chunks of keys: eight keys each, in both directions.
  [[nodiscard]] int chunks() const noexcept BDSM_NONBLOCKING { return own_.chunks(); }
  /// The seats of a chunk: those of chunk c are c kChunkSeats and the ones after it. A seat is where an end
  /// has its numbers.
  static constexpr int kChunkSeats = OwnBlocks::kChunkSeats;
  /// How many seats: the ends', and empty ones between them.
  [[nodiscard]] int seats() const noexcept BDSM_NONBLOCKING { return own_.seats(); }
  /// The seat of end i.
  [[nodiscard]] int seat_of(int i) const noexcept BDSM_NONBLOCKING { return own_.seat_of(i); }

  /// A sample's first part (the overview), for chunk c: what its strings pull with at the points that they
  /// stand on. r[n]: R at seat n, 0 at an empty one, seats() numbers of which it reads the chunk's.
  void gather(int c, const double* r) noexcept BDSM_NONBLOCKING;
  /// Its second: how the rows move, and under which forces.
  void solve() noexcept BDSM_NONBLOCKING;
  /// Its third, for chunk c: what that is at the strings' ends, and the forces there.
  void spread(int c) noexcept BDSM_NONBLOCKING;
  /// Its end: what the microphones hear of the keys' own modes.
  void heard() noexcept BDSM_NONBLOCKING { own_.heard(); }

  /// How many pieces soon() and later() come in.
  [[nodiscard]] int later_pieces() const noexcept BDSM_NONBLOCKING {
    return board_.later_pieces() + own_.later_pieces();
  }
  /// Numbers of a table that piece p reads: for sharing the pieces out.
  [[nodiscard]] int cost_of_later(int p) const noexcept {
    return p < board_.later_pieces() ? board_.cost_of_later(p)
                                     : own_.cost_of_later(p - board_.later_pieces());
  }
  /// Piece p of what the last solution's forces do in the sample after it. (The keys' own modes see to that
  /// themselves, in spread().)
  void soon(int p) noexcept BDSM_NONBLOCKING {
    if (p < board_.later_pieces()) board_.soon(p);
  }
  /// The last forces are the ones that later() is about, until the next offer().
  void offer() noexcept BDSM_NONBLOCKING { board_.offer(), own_.offer(); }
  /// Piece p of what they do in the samples after that.
  void later(int p) noexcept BDSM_NONBLOCKING {
    if (p < board_.later_pieces())
      board_.later(p);
    else
      own_.later(p - board_.later_pieces());
  }

  // -- What the last sample left ----------------------------------------------------------------------------

  /// The force on end i in that sample [N], e: the opposite of the string's whole pull.
  [[nodiscard]] double force(int i) const noexcept BDSM_NONBLOCKING { return force_[seat(i)]; }
  /// By seats: the forces ...
  [[nodiscard]] const double* forces() const noexcept BDSM_NONBLOCKING { return force_.data(); }
  /// ... the ends' speeds [m/s] ...
  [[nodiscard]] const double* flows() const noexcept BDSM_NONBLOCKING { return flow_.data(); }
  /// ... and by how much they changed. Zeros at the empty ones.
  [[nodiscard]] const double* moves() const noexcept BDSM_NONBLOCKING { return move_.data(); }
  /// End i's speed after it [m/s] ...
  [[nodiscard]] double flow(int i) const noexcept BDSM_NONBLOCKING { return flow_[seat(i)]; }
  /// ... and by how much it changed [m/s].
  [[nodiscard]] double move(int i) const noexcept BDSM_NONBLOCKING { return move_[seat(i)]; }
  /// The sound at microphone j [Pa] in it.
  [[nodiscard]] double pressure(int j) const noexcept BDSM_NONBLOCKING {
    return board_.pressure(j) + own_.pressure(j);
  }
  /// What the elements above the modes would be driven with, by BoardBlocks's name for it: this board has
  /// none.
  [[nodiscard]] std::span<const double> element_drive() const noexcept BDSM_NONBLOCKING { return {}; }
  /// The modes below the split, for what they tell of themselves.
  [[nodiscard]] const LiveBlocks& board() const noexcept { return board_; }

 private:
  static constexpr int kRuns = LiveBoard::kRuns;        ///< of rows and points
  static constexpr int kSeats = OwnBlocks::kSeats;      ///< seats in a pack
  static constexpr int kLanes = OwnBlocks::kLanes;      ///< sets side by side in one
  static constexpr int kStrings = OwnBlocks::kStrings;  ///< strings of a set
  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }
  /// The seat of end i, as an index.
  [[nodiscard]] std::size_t seat(int i) const noexcept BDSM_NONBLOCKING { return at(own_.seat_of(i)); }

  /// A run of rows and the points that read them: a bridge and a direction.
  struct Run {
    int row = 0, rows = 0;     ///< its first row, and how many it has here: none, if no point reads them
    int first = 0;             ///< its first number in mixed_: one for each point that is no row itself
    la::DenseStrips reads;     ///< the shape of C for these points
    la::DenseStrips strings;   ///< the shape of S for the rows
    std::size_t c = 0, s = 0;  ///< where the numbers of both begin in c_ and s_
  };
  /// Which numbers of two arrays belong together.
  struct Pair {
    std::uint16_t point = 0;  ///< a point's, as LiveBoard counts them
    std::uint16_t with = 0;   ///< its row's, or its number's in mixed_
  };
  /// A pack's part of W: the points between the first and the last one that its strings read.
  struct Way {
    int point = 0;           ///< the first of them
    la::DenseStrips reads;   ///< kSeats rows, and a column for each of these points
    std::size_t weight = 0;  ///< where its numbers begin in w_
    std::size_t part = 0;    ///< and its forces on these points in part_
  };

  /// How much of everything a board makes.
  struct Sizes {
    std::size_t rows = 0;      ///< the board's, filled up
    std::size_t seats = 0;     ///< the strings' ends, filled up
    std::size_t points = 0;    ///< the board's, filled up
    std::size_t same = 0;      ///< points that are rows
    std::size_t others = 0;    ///< and those that are not
    std::size_t mixed = 0;     ///< numbers for these, each run's filled up
    std::size_t c = 0, s = 0;  ///< numbers of C and of S
    std::size_t w = 0;         ///< and of W
    std::size_t parts = 0;     ///< forces on points, pack by pack
    std::size_t solution = 0;  ///< numbers of H
    std::size_t answers = 0;   ///< a product with H under way
  };
  /// The runs of board b; returns the sizes, but for the seats' and what depends on them.
  static Sizes lay_out(const LiveBoard& b, Run (&run)[kRuns]) noexcept;
  /// op(array, how many) for every array, or op(array, how many, true) for one of which several threads write
  /// parts: required_bytes() counts them, init() takes them.
  template <class Op>
  void each_array(const Sizes& z, Op&& op) noexcept {
    op(same_, z.same), op(other_, z.others), op(way_, z.seats / at(kSeats));
    op(c_, z.c), op(s_, z.s), op(w_, z.w), op(solution_, z.solution);
    op(z_, z.seats), op(m_, z.seats * at(kStrings)), op(q_, z.seats * at(kStrings));
    op(row_, 4 * z.rows), op(springs_, z.rows + at(la::DenseStrips::kLane)), op(answers_, z.answers);
    op(point_, z.points), op(mixed_, z.mixed), op(point_force_, z.points), op(pull_, z.seats);
    // By chunks, which go to different threads.
    constexpr bool kShared = true;
    op(part_, z.parts, kShared), op(own_free_, z.seats, kShared), op(x_, z.seats, kShared);
    op(rigid_, z.seats, kShared), op(force_, z.seats, kShared), op(flow_, z.seats, kShared);
    op(move_, z.seats, kShared);
    // take_strings()'s: B and Q B, then two square matrices of rows, and a row's exchanges.
    op(plan_, 2 * z.seats * z.rows + 2 * z.rows * z.rows + z.rows), op(pivot_, z.rows);
  }

  /// M and Q of every set for the strings' z_. False if a set could not be solved.
  bool solve_sets() noexcept;
  /// S and H from Q. False if the rows could not be solved.
  bool solve_rows() noexcept;

  /// How many modes of the written-out board (LiveAtEveryString) are the keys' own.
  [[nodiscard]] int own_modes() const noexcept BDSM_NONBLOCKING {
    return own_.keys() * LiveBoard::kDirections * own_.modes();
  }
  /// The place of mode n of the written-out board [m].
  [[nodiscard]] double place_of(int n) const noexcept BDSM_NONBLOCKING {
    return n < board_.modes() ? board_.position(n) : own_.position(set_of(n), mode_of(n));
  }
  /// ... and its speed [m/s].
  [[nodiscard]] double speed_of(int n) const noexcept BDSM_NONBLOCKING {
    return n < board_.modes() ? board_.velocity(n) : own_.velocity(set_of(n), mode_of(n));
  }
  /// The set of the keys' own modes that mode n of the written-out board belongs to: there the keys follow
  /// each other, each up and down, then across ...
  [[nodiscard]] int set_of(int n) const noexcept BDSM_NONBLOCKING {
    const int i = (n - board_.modes()) / own_.modes();
    return OwnBlocks::set_of(i / LiveBoard::kDirections, i % LiveBoard::kDirections);
  }
  /// ... and which of the set's modes it is.
  [[nodiscard]] int mode_of(int n) const noexcept BDSM_NONBLOCKING {
    return (n - board_.modes()) % own_.modes();
  }

  /// Everything's speeds are read from the modes; no block before the next one.
  void start_here() noexcept BDSM_NONBLOCKING;
  /// point_ = C u: how fast the points move with the rows' speeds u.
  void to_points(const double* u) noexcept BDSM_NONBLOCKING;
  /// s = W point_ for pack p: its kSeats numbers.
  void to_ends(int p, double* s) const noexcept BDSM_NONBLOCKING;
  /// y = C^T (the packs' forces on the points, added up): at the rows.
  void to_rows(double* y) noexcept BDSM_NONBLOCKING;
  /// y += S d, run by run.
  void add_strings(const double* d, double* y) noexcept BDSM_NONBLOCKING;

  LiveBlocks board_;          ///< the modes below the split, pushed at the rows
  OwnBlocks own_;             ///< the keys' own, pushed at the seats
  int ends_ = 0;              ///< of strings
  bool built_ = false;        ///< init() has succeeded
  bool ready_ = false;        ///< ready()
  Run run_[kRuns];            ///< the runs
  la::SymmetricStrips half_;  ///< the shape of H
  double sample_s_ = 0.0;     ///< T [s]

  std::span<Pair> same_, other_;  ///< the points that are rows; the others, run by run
  std::span<Way> way_;            ///< per pack

  // The plan's matrices.
  std::span<double> c_, s_;     ///< C and S, run after run
  std::span<double> w_;         ///< W, pack after pack
  std::span<double> solution_;  ///< H
  std::span<double> z_;         ///< [seats]: the strings' Z [N s/m]
  std::span<double> m_, q_;     ///< [packs][kStrings][kStrings][kLanes]: M and Q, row by row
  // A sample's numbers.
  std::span<double> row_;           ///< four times [rows]: a, then du; y, then f; y + S a; -z
  std::span<double> springs_;       ///< a run's product with S
  std::span<double> answers_;       ///< a product with H under way
  std::span<double> point_;         ///< [points]: how fast they move with the rows [m/s]
  std::span<double> mixed_;         ///< the numbers of points that are no rows
  std::span<double> point_force_;   ///< [points]: what the strings pull on them with [N]
  std::span<double> part_;          ///< the same pack by pack (Way::part), a chunk's on lines of its own
  std::span<double> pull_;          ///< [seats]: R by seats, for sample()
  std::span<double> own_free_, x_;  ///< [seats]: b [m/s]; x [N]
  std::span<double> rigid_;         ///< [seats]: s [m/s]
  std::span<double> force_;         ///< [seats]: e [N]
  std::span<double> flow_, move_;   ///< [seats]: v and its change [m/s]
  // Room for take_strings().
  std::span<double> plan_;
  std::span<int> pivot_;
};

}  // namespace bdsm
