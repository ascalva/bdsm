#pragma once
// -- Junctions / BlockBoard: the full soundboard, every mode of it, in blocks of 32 samples -----------------
// OBJECT:    the computed soundboard's modes, the spring that stands for all modes above them, and the give
//            of the wood around each string's pins, taken from block to block; and in each block the loop
//            with the strings, closed: they say how they would pull if their ends kept their speed, and they
//            get how their ends move and how they pull in the end.
// INVARIANT: no mode of the table is left out or replaced. Under forces that stay the same the board stays
//            where it is. The energy in it grows by no more than the strings' work. Between init() and the
//            end nothing allocates, locks or calls the system, and the bits do not depend on which thread
//            took which unit.
// ENFORCED:  test: tests/cpp/test_block_board.cpp ("the far part is the plain board's", "strings and board in
//            blocks are the loop solved sample by sample", "no energy comes out of strings and board", "the
//            board has what the forces gave, or less", "what rests stays at rest", "units in any order give
//            the same bits", and the cases of the rows that pull otherwise); that no mode can give more than
//            it got: tools/bdsmtools/blocks/proof.py, for every table of record; static: BDSM_NONBLOCKING,
//            by -Werror=function-effects in the tests.
// SEE:       tables/loop_table.hpp (the numbers); board_rows.hpp (rows and points); closed_loop.hpp (the
//            loop); block_board_kernels.hpp (the inner loops); tools/bdsmtools/blocks/play.py (the same
//            board in forty lines, slow and short) and courses.py, design.py (where its numbers come from);
//            assemblies/full_board.hpp (the same board stepped sample by sample); ADR-0012 9.
//
// The full soundboard has some 8,000 modes and is met by 236 strings, each with two directions of its end.
// Stepped sample by sample, every string's end pushes every mode and hears every mode, 48,000 times a second:
// about 8 million multiplications a sample. No string has a partial above 16 kHz, so a table may count the
// modes above 16.2 kHz, two of five, to the spring that stands for all that is higher still. The other 4,600
// ring, every one of them. Over a block of 32 samples their motion can be had with a fifteenth of the work,
// some 500,000 multiplications a sample. Nothing is simplified for that. It is only said in fewer words.
//
// A block
// -------
// The board does not know what the strings will pull in the next 32 samples, for that depends on how it
// moves. So a block has two parts, and an end:
//
//   far       what is known when the block begins: how the rows move in it if nothing pulls, a. It is all
//             that the modes still do of the forces before.
//   closing   the strings say how they pull if their rows keep their speed, r, and how they answer a move, z.
//             Then d = a + Y * e and e = -(r + z * d) are solved for all 32 samples at once
//             (closed_loop.hpp), and every row knows its move d and its force e.
//   end       the forces of the block are laid by for the next far part.
//
// A row's move in a block is written as a course, 34 numbers: the changes of its speed in the 32 samples, its
// speed at the start and its place at the start.
//
// The far part, in patterns
// -------------------------
// A mode turns over 32 samples by an angle, and shrinks a little; that is one 2 x 2 matrix, and exact. The
// work is in what the modes hear and say. Three things make it short:
//
//   along the bridges   the bridges are stiff bars. 176 points carry the motion of all rows, and the modes
//                       of a band of 1.8 kHz bend them in 58 to 110 patterns only.
//   in time             modes that lie within 300 Hz stay together for the two thirds of a millisecond that a
//                       block lasts. What they hear of 32 forces, and what they say about 34 numbers, takes 6
//                       or 8 patterns in time.
//   in memory           so a mode's whole traffic with the world is a matrix of patterns by patterns, and
//                       neighbouring modes are worked on side by side in the registers (a panel).
//
// The forces at the points become patterns in time (gather), then patterns of a band along the bridges, then
// those of its narrow bands (patterns_in). The modes swing on (modes). What they say goes the same way back
// (patterns_sum, points_out), and the rows read it off the points (rows_free).
//
// Rest, and the way back to the modes
// -----------------------------------
// Strings pull a bridge down with a steady force, and patterns miss a little of what a mode does with it. If
// the steady force went through them, the board would creep. So every row keeps two numbers of the block
// before, its references: the mean of its force, and how much of it changes sign from sample to sample. The
// modes hear only what the references leave, g = e - references, and they are counted from where the
// references alone would hold them. What these do to the points is known without any modes: a place under
// steady forces, and a speed that swings under swinging ones, by one matrix each. If nothing changes, g is 0,
// and nothing moves. So the references are in a already: "if nothing pulls" means nothing beyond them.
//
// What strings and rows know of the place and the speed is a sum over all d so far. The modes know it too,
// and after a block the two differ by the errors of the block. So the row is led back: a jump of the speed
// goes into the first d, and a gap in the place is spread over the block by a bump, whose speed rises and
// falls as 1 - cos. Errors do not add up from block to block.
//
// Strings that answer otherwise
// -----------------------------
// The closed loop holds for strings that answer by its z. A string under a hammer, or one that a damper sinks
// into, does not. For such rows the difference is taken as a further pull: e = -(r + dr + z * d), where dr
// depends on the d that it brings about, so it has to be found by trying. One looks at those rows only (ask,
// kBegin, kPeek), works out how much more they pull, says so (more_pull) and looks again (kAgain), as often
// as one wants. The last time everything is worked out (kFinish). ClosedLoop::local tells beforehand what the
// rows of one key will do.
//
// Work for several threads
// ------------------------
// A block is a list of steps, and a step is cut into units. Any thread may take any unit; all units of a step
// must be done before the next step begins. Every unit writes places of its own, and where units have to be
// added up, the next step does it in a fixed order.
//
//     one block:          kFar          -> free_moves(), speeds(), places()
//                         set_pulls(r)
//                         kClosing      -> moves(), forces()
//                         kEnd
//
//     with rows that      kFar; set_pulls(r)
//     pull otherwise:     kBegin; ask(rows, n)
//                         kPeek                       -> moves() at the groups of those rows
//                         more_pull(rows, n, dr); kAgain, as often as wanted
//                         more_pull(rows, n, dr); kFinish     -> moves(), forces() everywhere
//                         kEnd
//
// kEnd and the next kFar need nothing of the next block, so they may run as soon as the forces are known.
//
// Numbers, and where they lie
// ---------------------------
// All numbers are doubles, and the table's are played as the file has them: for these it was proved that the
// board gives no energy (tools/bdsmtools/blocks/proof.py). What is rounded on the way through a block is paid
// for by half of every mode's resistance, which is kept for that (design.py, "The resistances").
//
// A block reads all of the board's numbers and all of the closed loop's, 6.4 and 8.4 MB for the Steinway B's
// board, far more than lies close to a processor. So beside the multiplications it counts how often a number
// has to come from afar. A panel's weights are read for the way in and are still at hand for the way out.
// Half of each of the loop's symmetric matrices serves for all of it. And the patterns along the bridges,
// which both ways need, are there once: the way in reads them turned over.
//
// Not here: the strings (whoever has them gives r, z and dr), the microphones (output/mic_filters.hpp takes
// the forces at the rows), and which thread takes what.

#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/junctions/block_board_kernels.hpp"
#include "bdsm/junctions/board_rows.hpp"
#include "bdsm/junctions/closed_loop.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/tables/loop_table.hpp"

namespace bdsm {

/// What the threads do together, one step after the other (the overview, "Work for several threads").
enum class BoardStep : int {
  patterns_in,   ///< the points' forces of the last block, as patterns of every band
  modes,         ///< every mode over the last block
  patterns_sum,  ///< what the modes of a band say together
  points_out,    ///< how the points move if nothing pulls
  rows_free,     ///< and the rows: a
  pushes,        ///< what the points feel of r + z * a
  spectra,       ///< that, by frequency
  solve,         ///< the closed loop
  points_back,   ///< its answer, by sample
  moves,         ///< d and the forces of every row
  solve_some,    ///< the last three, for the points that some rows read
  points_some,   ///< ...
  moves_some,    ///< and for the groups of those rows
  pulls_some,    ///< what the points feel of rows that pull more
  spectra_some,  ///< and that by frequency
  gather         ///< the forces of the block that ends: at the points, and as patterns in time
};

/// The board (the overview). One object for all threads; memory from an arena.
class BlockBoard {
 public:
  using Step = BoardStep;                           ///< what run() takes
  static constexpr int kBlock = LoopTable::kBlock;  ///< samples in a block

  // -- What to run, in this order (the overview) ------------------------------------------------------------
  static constexpr Step kFar[] = {Step::patterns_in, Step::modes, Step::patterns_sum, Step::points_out,
                                  Step::rows_free};  ///< a block's first part
  static constexpr Step kClosing[] = {Step::pushes, Step::spectra, Step::solve, Step::points_back,
                                      Step::moves};                ///< its second, if all strings answer by z
  static constexpr Step kBegin[] = {Step::pushes, Step::spectra};  ///< before the first look at some rows
  static constexpr Step kPeek[] = {Step::solve_some, Step::points_some, Step::moves_some};  ///< that look
  static constexpr Step kAgain[] = {Step::pulls_some, Step::spectra_some, Step::solve_some, Step::points_some,
                                    Step::moves_some};  ///< and one after more_pull()
  static constexpr Step kFinish[] = {Step::pulls_some, Step::spectra_some, Step::solve, Step::points_back,
                                     Step::moves};  ///< after the last more_pull()
  static constexpr Step kEnd[] = {Step::gather};    ///< a block's end

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The arena bytes that init() takes for this table.
  [[nodiscard]] static std::size_t required_bytes(const LoopTable& t) noexcept;
  /// Takes the board from the table, at rest. `rows` are this table's, and must outlive the board; the table
  /// may go. invalid_argument for a table that is not open or for the rows of another, out_of_memory for an
  /// arena too small; either leaves it unusable.
  Status init(Arena& arena, const LoopTable& t, const BoardRows& rows) noexcept;
  /// Whether init() has succeeded.
  [[nodiscard]] bool ready() const noexcept BDSM_NONBLOCKING { return rows_ != nullptr; }
  /// The rows, points and groups.
  [[nodiscard]] const BoardRows& rows() const noexcept BDSM_NONBLOCKING { return *rows_; }
  /// After its rows have left some out, or taken them in again (BoardRows::leave_out): the steps that go over
  /// rows go over those that have a string. The moves and forces of the others stay 0. The board is at rest
  /// then, as after clear(), and without a loop. Plan time.
  void cut_rows() noexcept;

  // -- Between two blocks, on one thread --------------------------------------------------------------------

  /// Closes the loop with this one from the next closing on; it must stay as it is until another is used.
  /// Nothing of the board's state belongs to a loop, so nothing has to be carried over. invalid_argument for
  /// one that is not ready or for another board, and then the one before stays. As long as there is none, the
  /// steps of the closing have no units.
  Status use(const ClosedLoop& loop) noexcept BDSM_NONBLOCKING;
  /// The one in use, or nullptr.
  [[nodiscard]] const ClosedLoop* loop() const noexcept BDSM_NONBLOCKING { return loop_; }
  /// The board at rest, and nothing known of a block before.
  void clear() noexcept BDSM_NONBLOCKING;

  // -- A block ----------------------------------------------------------------------------------------------

  /// How many units a step has now.
  [[nodiscard]] int units(Step step) const noexcept BDSM_NONBLOCKING;
  /// One unit of a step (the overview says in which order).
  void run(Step step, int unit) noexcept BDSM_NONBLOCKING;
  /// A whole list, one unit after the other on this thread.
  template <std::size_t N>
  void run(const Step (&list)[N]) noexcept BDSM_NONBLOCKING {
    for (const Step step : list)
      for (int unit = 0; unit < units(step); ++unit) run(step, unit);
  }

  /// What the strings pull in this block if their rows keep their speed, [row][sample] [N]. It must stay
  /// until kClosing or kBegin is through. One thread.
  void set_pulls(const double* r) noexcept BDSM_NONBLOCKING { pulls_ = r; }
  /// The rows, n of them and each once, that kPeek and kAgain are to work out; the others of their groups
  /// come with them. Any time before kPeek, on one thread.
  void ask(const int* rows, int n) noexcept BDSM_NONBLOCKING;
  /// Row rows[i], n of them and each once, pulls by dr[i][sample] [N] more than all that was said before in
  /// this block. dr must stay until kAgain or kFinish is through. One thread.
  void more_pull(const int* rows, int n, const double* dr) noexcept BDSM_NONBLOCKING;

  /// After kFar: the changes of the rows' speeds if nothing pulls but the references, a [row][sample] [m/s].
  [[nodiscard]] const double* free_moves() const noexcept BDSM_NONBLOCKING { return a_.data(); }
  /// After kFar: the block's references, each row's steady force [N],
  [[nodiscard]] const double* steady() const noexcept BDSM_NONBLOCKING { return steady_.data(); }
  /// and by how much more it has in the even samples and less in the odd ones [N].
  [[nodiscard]] const double* swinging() const noexcept BDSM_NONBLOCKING { return swinging_.data(); }
  /// After kFar: the rows' speeds at the block's start [m/s].
  [[nodiscard]] const double* speeds() const noexcept BDSM_NONBLOCKING { return speed_.data(); }
  /// After kFar: how far the rows have moved, at the block's start: T times the sum of their mean speeds [m].
  [[nodiscard]] const double* places() const noexcept BDSM_NONBLOCKING { return place_.data(); }
  /// After the closing: the changes of the rows' speeds, d [row][sample] [m/s].
  [[nodiscard]] const double* moves() const noexcept BDSM_NONBLOCKING { return d_.data(); }
  /// After the closing: the forces on the rows, e [row][sample] [N].
  [[nodiscard]] const double* forces() const noexcept BDSM_NONBLOCKING { return e_.data(); }

  // -- For the books ----------------------------------------------------------------------------------------

  /// The energy in the board at a block's start [J]: what the modes and the springs have, and what the
  /// resistances hold under forces that have become references. After kEnd and kFar; it goes through all
  /// modes on this thread, a third of a millisecond for a grand's 8,000: for a look now and then whether all
  /// is quiet.
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING;

 private:
  static constexpr int kGroup = LoopTable::kPointGroup;       ///< points that are handled together
  static constexpr int kPatterns = LoopTable::kTimePatterns;  ///< in time, of a band
  static constexpr int kBins = ClosedLoop::kBins;             ///< frequencies of the closed loop
  static constexpr int kHalf = kBlock / 2;                    ///< even samples of a block, and odd ones
  static constexpr int kCourse = LoopTable::kEdges;           ///< the numbers of a course (the overview)
  static constexpr int kSpeed = kBlock;                       ///< where the speed at the start stands in it
  static constexpr int kPlace = kBlock + 1;                   ///< and the place
  static constexpr int kAbreast = block_board_detail::kAbreast;  ///< groups of rows that go side by side
  static constexpr int kMostRows = BoardRows::kMostRows;         ///< of any board
  static constexpr int kMostStrips = LoopTable::kMostPoints / block_board_detail::kStrip;  ///< of its points

  /// A band of modes: its patterns along the bridges.
  struct Band {
    int patterns = 0;          ///< r
    int row = 0;               ///< these filled up to whole registers
    int first_narrow = 0;      ///< its first narrow band
    int narrow = 0;            ///< and how many it has
    std::span<double> points;  ///< [point][row]: how each point moves with a pattern, and how it pushes it
    std::span<double> in;      ///< [r][12]: the forces of the last block, in both kinds of patterns
    std::span<double> out;     ///< [r][12]: what the modes say
  };
  /// A narrow band: its modes in panels, 8 or 4 side by side. In the arrays of a panel the mode comes last.
  struct Narrow {
    int band = 0;               ///< the band it lies in
    int modes = 0;              ///< how many it has
    int patterns = 0;           ///< in time, 6 or 8
    int lanes = 0;              ///< the modes of a panel; those behind the last mode are all zeros
    int panels = 0;             ///< how many of them
    int row = 0;                ///< its patterns in time, filled up to whole registers
    int first_piece = 0;        ///< its first piece
    int pieces = 0;             ///< and how many it is cut into
    std::span<double> mix_in;   ///< [12][row]: its patterns, made of the band's
    std::span<double> mix_out;  ///< [pattern][12]: and back
    std::span<double> weight;   ///< [panel][r][mode]: how much of each of the band's patterns a mode has
    std::span<double> into;     ///< [panel][q, v][pattern][mode]: how the forces push its state
    std::span<double> out;      ///< [panel][q, v][pattern][mode]: with which patterns the state is seen
    std::span<double> step;    ///< [panel][qq, qv, vq, vv][mode]: the state after a block from the one before
    std::span<double> state;   ///< [panel][q, v][mode]: what the references leave of (Omega q, v)
    std::span<double> period;  ///< [panel][mode]: 1 / Omega [s], for energy()
    std::span<double> in;      ///< [r][row]: the forces, in its patterns
  };
  /// Some panels of a narrow band: a unit of BoardStep::modes, with a sum of its own.
  struct Piece {
    int narrow = 0;         ///< the narrow band
    int first = 0;          ///< its first panel
    int last = 0;           ///< and the one behind its last
    std::span<double> sum;  ///< [r][row]: what its modes say
  };
  /// Some of a band's patterns: a unit of BoardStep::patterns_in.
  struct Slice {
    int band = 0;   ///< the band
    int first = 0;  ///< its first pattern
    int last = 0;   ///< and the one behind its last
  };

  /// Up to four groups with as many rows each: a unit of the rows' steps. In the closing they are solved side
  /// by side, a lane for each (block_board_kernels.hpp); the last one stands in the lanes that are left too.
  struct Abreast {
    int count = 0;             ///< how many
    int group[kAbreast] = {};  ///< which, for every lane
  };

  /// i as an index.
  static constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

  // Plan time.
  template <class A>
  void carve(A& arena, const LoopTable& t) noexcept;  ///< takes the memory from an Arena, or counts it
  void read_bands(const LoopTable& t) noexcept;       ///< the bands and their patterns in time
  void read_modes(const LoopTable& t) noexcept;       ///< the narrow bands and their modes
  void read_the_rest(const LoopTable& t) noexcept;    ///< the spring, and what the references do
  void cut_work(const LoopTable& t) noexcept;         ///< the units: dearest first
  void make_transform() noexcept;                     ///< the cosines and sines

  // The far part.
  void patterns_in(const Slice& slice) noexcept BDSM_NONBLOCKING;  ///< BoardStep::patterns_in, but one unit:
  void spring_step() noexcept BDSM_NONBLOCKING;                    ///< its last, the spring at the points
  template <int Modes, int Patterns>
  void swing_on(const Piece& piece) noexcept BDSM_NONBLOCKING;    ///< BoardStep::modes
  void patterns_sum(const Band& band) noexcept BDSM_NONBLOCKING;  ///< BoardStep::patterns_sum
  void points_out(int first) noexcept BDSM_NONBLOCKING;           ///< BoardStep::points_out, for eight points
  void end_of_row(int row) noexcept BDSM_NONBLOCKING;             ///< what a row brings from the last block
  void row_free(const RowGroup& group, int i) noexcept BDSM_NONBLOCKING;  ///< a of a group's row i
  // The closing.
  /// One of the four steps below, by the number of rows in a group.
  void run_rows(Step step, const Abreast& unit) noexcept BDSM_NONBLOCKING;
  /// The same for groups of N rows.
  template <int N>
  void run_groups(Step step, const Abreast& unit) noexcept BDSM_NONBLOCKING;
  /// How the strings of these groups answer, in lanes.
  template <int N>
  void answers(const Abreast& unit, block_board_detail::Answers<N>& by) const noexcept BDSM_NONBLOCKING;
  template <int N>
  void push(const Abreast& unit) noexcept BDSM_NONBLOCKING;  ///< BoardStep::pushes
  /// The transform of eight points, [point][sample] to [bin][8 real, 8 imaginary].
  void to_spectrum(const double* points, double* spectrum) const noexcept BDSM_NONBLOCKING;
  /// And back, the first 32 of the 64 samples.
  void from_spectrum(const double* spectrum, double* points) const noexcept BDSM_NONBLOCKING;
  void solve(int bin) noexcept BDSM_NONBLOCKING;       ///< BoardStep::solve, for all points
  void solve_some(int bin) noexcept BDSM_NONBLOCKING;  ///< BoardStep::solve_some, for those asked for
  /// What the points' answer is to a row, with its sign turned.
  void read_answer(int row, std::span<const double> answer, double* back) const noexcept BDSM_NONBLOCKING;
  template <int N>
  void move(const Abreast& unit, bool some) noexcept BDSM_NONBLOCKING;  ///< BoardStep::moves and moves_some
  /// d, g and e of a row: `pulls` and `moves` are what the points' answer adds to y and to `held`.
  void finish(int row, const double* pulls, const double* moves) noexcept BDSM_NONBLOCKING;
  template <int N>
  void pull_more(const Abreast& unit) noexcept BDSM_NONBLOCKING;  ///< BoardStep::pulls_some
  void spectra(int group) noexcept BDSM_NONBLOCKING;              ///< BoardStep::spectra, for eight points
  void spectra_some(int group) noexcept BDSM_NONBLOCKING;         ///< BoardStep::spectra_some, the same
  /// Puts n groups side by side, those with the most rows first; returns how many units that makes.
  int side_by_side(const int* groups, int n, std::span<Abreast> units) const noexcept BDSM_NONBLOCKING;
  /// The groups of n rows, each once. A row without a string has none.
  int groups_of(const int* rows, int n, int* groups) const noexcept BDSM_NONBLOCKING;
  /// The strips and the groups of eight points that some groups of rows read, in rising order.
  void points_of(const int* groups, int n, int* strips, int& n_strips, int* eights,
                 int& n_eights) const noexcept BDSM_NONBLOCKING;
  // The end.
  void gather(int first) noexcept BDSM_NONBLOCKING;  ///< BoardStep::gather, for eight points

  /// The spectrum of eight points in one of the arrays below.
  static double* spectrum_of(std::span<double> x, int eight) noexcept BDSM_NONBLOCKING {
    return x.data() + at(eight) * at(kBins * 2 * kGroup);
  }

  // =========================================================================================================
  // What does not change
  // =========================================================================================================
  const BoardRows* rows_ = nullptr;   ///< rows, points and groups; nullptr until init() has succeeded
  const ClosedLoop* loop_ = nullptr;  ///< the loop in use
  double sample_s_ = 0.0;             ///< T, the time of a sample [s]
  int points_ = 0;                    ///< P
  int eights_ = 0;                    ///< P / 8
  int strips_ = 0;                    ///< P / 4
  int wide_ = 0;                      ///< patterns in time of all bands side by side, 12 for each
  std::span<Band> bands_;             ///< [band]
  std::span<Narrow> narrow_;          ///< [narrow band]
  std::span<Piece> pieces_;           ///< narrow band after narrow band, panel after panel
  std::span<int> piece_of_;           ///< [unit]: the pieces, dearest first
  std::span<Slice> slices_;           ///< [unit], dearest first
  std::span<Abreast> row_unit_;       ///< [unit]: the groups of a unit of the rows' steps
  int row_units_ = 0;                 ///< how many units
  std::span<double> time_in_;         ///< [sample][wide]: the bands' patterns of a block's forces
  std::span<double> time_out_;        ///< [wide][course]: and the courses that they say
  double bump_[kBlock] = {};          ///< changes of speed that move a row by 1 m and leave it at rest [1/s]
  // The points under the references.
  std::span<double> rest_;        ///< [P][P]: their places under steady forces [m/N]
  std::span<double> swing_;       ///< [P][P]: their speeds at a block's start under swinging ones [m/(N s)]
  std::span<double> resistance_;  ///< [P][P]: the resistance in their answer [m/(N s)], for energy()
  // The spring that stands for the modes above the last one. All of these take the same step, so every point
  // has one state of them for its own forces, and a matrix joins the points on the way out. A row's own
  // spring takes that step too, with a state of its own.
  std::span<double> spring_points_;        ///< [P][P]: that matrix [1/kg]
  double spring_time_in_[kBlock][2] = {};  ///< its patterns in time, in
  double spring_course_[2][kCourse] = {};  ///< and out, as courses
  double spring_step_[2][2] = {};          ///< its state after a block from the one before
  double spring_into_[2][2] = {};          ///< [state][pattern]: how the forces push it
  double spring_out_of_[2][2] = {};        ///< [state][pattern]: with which patterns it is seen
  LoopSpring spring_in_time_;              ///< its change of speed after 1 N, sample by sample
  double spring_rest_ = 0.0;               ///< its place under 1 N that stays [m]
  double spring_swing_ = 0.0;              ///< its speed at a block's start under 1 N that swings [m/s]
  double spring_period_s_ = 0.0;           ///< 1 / Omega [s]
  double spring_resistance_ = 0.0;         ///< and its resistance [m/(N s)], for energy()
  // The transform of 64 samples, 32 of them zeros. Bins k and 32 - k take the same cosines and sines of the
  // even samples, and the same but for the sign of the odd ones; so 17 bins and two sums do for 33.
  std::span<double> cos_even_, cos_odd_, sin_even_, sin_odd_;  ///< [bin 0 .. 16][16 samples]
  std::span<double> back_cos_even_, back_cos_odd_, back_sin_even_, back_sin_odd_;  ///< [16 samples][bin]

  // =========================================================================================================
  // What does
  // =========================================================================================================
  std::span<double> a_, d_, e_;  ///< [row][sample]: free moves, moves, forces
  std::span<double> g_;          ///< [row][sample]: what the references leave of e
  // What a row's string pulls and how its end moves if the points keep still: for r and a, and for all that
  // was pulled more.
  std::span<double> y_;                  ///< [row][sample]: q * (r + z * a)
  std::span<double> held_;               ///< [row][sample]: a, less what its own springs give way under y
  std::span<double> back_;               ///< [row][sample]: how the points answered in all looks so far
  std::span<double> more_seen_;          ///< [row][sample]: q * dr
  std::span<double> speed_, place_;      ///< [row]: at the block's start
  std::span<double> steady_, swinging_;  ///< [row]: this block's references [N]
  std::span<double> next_steady_, next_swinging_;    ///< [row]: and the next one's
  std::span<double> own_state_;                      ///< [row][2]: of the rows' own springs
  std::span<double> point_steady_, point_swinging_;  ///< [point]: the next block's references there
  std::span<double> point_in_, point_out_;           ///< [point][wide]: forces and motion in patterns in time
  std::span<double> point_course_;                   ///< [point][course]
  std::span<double> point_answer_, some_answer_;  ///< [point][sample]: of all points, and of those asked for
  std::span<double> spring_in_, spring_state_, spring_out_;  ///< [point][2]
  std::span<double> push_, more_, answer_, some_;  ///< spectra, [eight points][bin][8 real, 8 imaginary]
  const double* pulls_ = nullptr;                  ///< r
  const double* more_pull_ = nullptr;              ///< dr
  std::span<int> asked_, changed_;                 ///< groups of rows
  std::span<Abreast> asked_unit_, changed_unit_;   ///< and these side by side
  int n_asked_ = 0, n_changed_ = 0;                ///< how many groups
  int n_asked_units_ = 0, n_changed_units_ = 0;    ///< and units
  std::span<int> where_;                           ///< [row]: its place in more_pull()'s list, or -1
  std::span<bool> in_changed_;                     ///< [row]: its group is one of changed_
  int in_strips_[kMostStrips] = {},
      out_strips_[kMostStrips] = {};  ///< strips that push more, or are asked for
  int in_eights_[kMostStrips] = {}, out_eights_[kMostStrips] = {};  ///< and the groups of eight they are in
  int n_in_strips_ = 0, n_out_strips_ = 0, n_in_eights_ = 0, n_out_eights_ = 0;  ///< how many
  bool first_look_ = false;  ///< kPeek takes all pushes, kAgain only what is new
};

}  // namespace bdsm
