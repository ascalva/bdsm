// -- Junctions / BlockBoard at work: the full soundboard from block to block --------------------------------
// OBJECT:    all of BlockBoard but its few getters, for signals in double and in float.
// INVARIANT: a unit of a step writes places that no other unit of that step writes or reads, and reads only
//            what the steps before have finished; every sum has one order. So the bits do not depend on the
//            threads.
// ENFORCED:  test: tests/cpp/test_block_board.cpp (against a plain board of the same table, with the loop
//            solved sample by sample; units in another order; the energy; what rests).
// SEE:       block_board.hpp (the model, and the words used here); block_board_kernels.hpp (the products);
//            closed_loop.hpp (the letters of the closing); tools/bdsmtools/blocks/play.py (the same in
//            numpy).
//
// The file goes the way of a block. First plan time: the memory, the table's numbers turned into the order in
// which they are read, and the work cut into units. Then the far part, the closing, the closing for some
// rows, and the end. Last the books: the energy.
//
// Three small conventions. A `course` is 34 numbers, 32 changes of speed, then the speed and the place at the
// block's start. `first` is the first of eight points that are worked on together. And every array that
// several threads write begins on a granule of 128 bytes (Arena::kMaxAlign), which is what this Mac's caches
// share.

#include "bdsm/junctions/block_board.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bdsm {
namespace {

using namespace block_board_detail;

// -----------------------------------------------------------------------------------------------------------
// How the work is cut
// -----------------------------------------------------------------------------------------------------------

/// How a narrow band's modes lie in panels.
struct Panels {
  int patterns = 0;   ///< in time, 6 or 8
  int lanes = 0;      ///< modes of a panel
  int panels = 0;     ///< how many
  int row = 0;        ///< the patterns, filled up to whole registers
  double cost = 0.0;  ///< of all panels, in multiplications or so
};

/// Narrow band j in panels for signals of type T. A panel's modes hear and say r patterns along the bridges,
/// times those in time; the 14 are what a panel costs beside that: the state's step and the patterns in time.
template <class T>
Panels panels_of(const LoopTable& t, int j) noexcept {
  const LoopNarrow n = t.narrow(j);
  Panels p;
  p.patterns = n.patterns;
  p.lanes = panel_modes<T>(n.patterns);
  p.panels = (n.modes + p.lanes - 1) / p.lanes;
  p.row = whole_registers<T>(n.patterns);
  p.cost = p.panels * (t.band(n.band).patterns + 14.0) * p.patterns * p.lanes;
  return p;
}

/// What all narrow bands cost together.
template <class T>
double cost_of_all(const LoopTable& t) noexcept {
  double all = 0.0;
  for (int j = 0; j < t.counts().narrow; ++j) all += panels_of<T>(t, j).cost;
  return all;
}

/// Into how many pieces a narrow band is cut, so that none is dearer than a 48th of all: with six threads
/// each takes about eight, and the last ones to finish differ by less than two percent of the step.
int pieces_of(const Panels& p, double all) noexcept {
  constexpr double kPieces = 48.0;
  const int wanted = static_cast<int>(std::ceil(p.cost * kPieces / all));
  return std::min(p.panels, std::max(1, wanted));
}

/// Into how many units a band's way in is cut: the widest bands have twice the work of the others.
int slices_of(int patterns) noexcept { return patterns > 48 ? 2 : 1; }

// -----------------------------------------------------------------------------------------------------------
// Courses
// -----------------------------------------------------------------------------------------------------------

/// Adds to a course a speed that is `speed` at the block's start and changes its sign from sample to sample.
void add_swing(double speed, double* course) noexcept BDSM_NONBLOCKING {
  course[kBlock] += speed;
  for (int m = 0; m < kBlock; m += 2) {
    course[m] -= 2.0 * speed;
    course[m + 1] += 2.0 * speed;
  }
}

/// out = the sum of four rows, each times its weight.
void read_four(const RowReads& read, const double* rows, int row, int n,
               double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
  const double* const p0 = rows + read.point[0] * row;
  const double* const p1 = rows + read.point[1] * row;
  const double* const p2 = rows + read.point[2] * row;
  const double* const p3 = rows + read.point[3] * row;
  for (int m = 0; m < n; ++m)
    out[m] =
        read.weight[0] * p0[m] + read.weight[1] * p1[m] + read.weight[2] * p2[m] + read.weight[3] * p3[m];
}

/// The state (q, v) of a spring's modes over a block: x = step x + into f.
void swing_spring(const double (&step)[2][2], const double (&into)[2][2], const double* f,
                  double* x) noexcept BDSM_NONBLOCKING {
  const double q = step[0][0] * x[0] + step[0][1] * x[1] + into[0][0] * f[0] + into[0][1] * f[1];
  const double v = step[1][0] * x[0] + step[1][1] * x[1] + into[1][0] * f[0] + into[1][1] * f[1];
  x[0] = q;
  x[1] = v;
}

/// What a row pulls more that is not in more_pull()'s list.
constexpr double kNothing[kBlock] = {};

/// The i-th rows of four groups, each 32 numbers, laid side by side.
template <int N>
void lay_in(const double* const (&rows)[kAbreast], int i, Lanes<N>& lanes) noexcept BDSM_NONBLOCKING {
  const double *const r0 = rows[0], *const r1 = rows[1], *const r2 = rows[2], *const r3 = rows[3];
  for (int m = 0; m < kBlock; ++m) {
    double* const x = lanes[m][i];
    x[0] = r0[m], x[1] = r1[m], x[2] = r2[m], x[3] = r3[m];
  }
}

/// And back. Two lanes may go to the same place if they have the same numbers.
template <int N>
void lay_out(const Lanes<N>& lanes, int i, double* const (&rows)[kAbreast]) noexcept BDSM_NONBLOCKING {
  double *const r0 = rows[0], *const r1 = rows[1], *const r2 = rows[2], *const r3 = rows[3];
  for (int m = 0; m < kBlock; ++m) {
    const double* const x = lanes[m][i];
    r0[m] = x[0], r1[m] = x[1], r2[m] = x[2], r3[m] = x[3];
  }
}

/// Zeros.
void clear_all(std::span<double> x) noexcept BDSM_NONBLOCKING { std::fill(x.begin(), x.end(), 0.0); }

}  // namespace

// ===========================================================================================================
// Plan time: the memory
// ===========================================================================================================

/// The lists of bands and of pieces have spans of their own inside, so each entry is made whole and then put
/// into the list, if there is one: when the bytes are only counted, or the arena is full, there is none.
template <class T>
template <class A>
void BlockBoard<T>::carve(A& arena, const LoopTable& t) noexcept {
  constexpr std::size_t kAlign = Arena::kMaxAlign;
  const LoopCounts& n = t.counts();
  const RowCounts c = BoardRows::count(t);
  points_ = n.points, eights_ = n.points / kGroup, strips_ = n.points / kStrip, wide_ = kPatterns * n.bands;
  const std::size_t P = at(points_), square = P * P, wide = at(wide_), R = at(c.rows), K = at(kBlock);

  // 1. The bands.
  bands_ = arena.template alloc<Band>(at(n.bands));
  int slices = 0;
  for (int b = 0; b < n.bands; ++b) {
    Band x;
    x.patterns = t.band(b).patterns, x.first_narrow = t.band(b).first_narrow, x.narrow = t.band(b).narrow;
    const std::size_t r = at(x.patterns);
    x.points = arena.template alloc<float, kAlign>(P * r);
    x.points_turned = arena.template alloc<float, kAlign>(r * P);
    x.in = arena.template alloc<T, kAlign>(r * at(kPatterns));
    x.out = arena.template alloc<T, kAlign>(r * at(kPatterns));
    slices += slices_of(x.patterns);
    if (!bands_.empty()) bands_[at(b)] = x;
  }
  slices_ = arena.template alloc<Slice>(at(slices));

  // 2. The narrow bands, and their pieces.
  const double all = cost_of_all<T>(t);
  int pieces = 0;
  for (int j = 0; j < n.narrow; ++j) pieces += pieces_of(panels_of<T>(t, j), all);
  narrow_ = arena.template alloc<Narrow>(at(n.narrow));
  pieces_ = arena.template alloc<Piece>(at(pieces));
  piece_of_ = arena.template alloc<int>(at(pieces));
  int piece = 0;
  for (int j = 0; j < n.narrow; ++j) {
    const LoopNarrow of = t.narrow(j);
    const Panels p = panels_of<T>(t, j);
    const std::size_t r = at(t.band(of.band).patterns), row = at(p.row), patterns = at(p.patterns);
    const std::size_t panels = at(p.panels), modes = panels * at(p.lanes);
    Narrow x;
    x.band = of.band, x.modes = of.modes, x.patterns = p.patterns, x.lanes = p.lanes, x.panels = p.panels;
    x.row = p.row, x.first_piece = piece, x.pieces = pieces_of(p, all);
    x.mix_in = arena.template alloc<T, kAlign>(at(kPatterns) * row);
    x.mix_out = arena.template alloc<T, kAlign>(patterns * at(kPatterns));
    x.weight = arena.template alloc<float, kAlign>(modes * r);
    x.into = arena.template alloc<float, kAlign>(modes * 2 * patterns);
    x.out = arena.template alloc<float, kAlign>(modes * 2 * patterns);
    x.step = arena.template alloc<double, kAlign>(modes * 4);
    x.state = arena.template alloc<double, kAlign>(modes * 2);
    x.period = arena.template alloc<double, kAlign>(modes);
    x.in = arena.template alloc<T, kAlign>(r * row);
    for (int i = 0; i < x.pieces; ++i, ++piece) {
      const Piece y{j, x.panels * i / x.pieces, x.panels * (i + 1) / x.pieces,
                    arena.template alloc<T, kAlign>(r * row)};
      if (!pieces_.empty()) pieces_[at(piece)] = y;
    }
    if (!narrow_.empty()) narrow_[at(j)] = x;
  }

  // 3. The other tables.
  time_in_ = arena.template alloc<T, kAlign>(K * wide);
  time_out_ = arena.template alloc<T, kAlign>(wide * at(kCourseRow));
  rest_ = arena.template alloc<double, kAlign>(square);
  swing_ = arena.template alloc<double, kAlign>(square);
  resistance_ = arena.template alloc<double, kAlign>(square);
  spring_points_ = arena.template alloc<float, kAlign>(square);
  for (std::span<Abreast>* x : {&row_unit_, &asked_unit_, &changed_unit_})
    *x = arena.template alloc<Abreast>(at(c.groups));
  for (std::span<double>* x : {&cos_even_, &cos_odd_, &sin_even_, &sin_odd_, &back_cos_even_, &back_cos_odd_,
                               &back_sin_even_, &back_sin_odd_})
    *x = arena.template alloc<double, kAlign>(at(kHalf + 1) * at(kHalf));

  // 4. The signals.
  for (std::span<double>* x : {&a_, &d_, &e_, &g_, &y_, &held_, &back_, &more_seen_})
    *x = arena.template alloc<double, kAlign>(R * K);
  for (std::span<double>* x : {&speed_, &place_, &steady_, &swinging_, &next_steady_, &next_swinging_})
    *x = arena.template alloc<double, kAlign>(R);
  own_state_ = arena.template alloc<double, kAlign>(2 * R);
  for (std::span<double>* x : {&point_steady_, &point_swinging_})
    *x = arena.template alloc<double, kAlign>(P);
  point_in_ = arena.template alloc<T, kAlign>(P * wide);
  point_out_ = arena.template alloc<T, kAlign>(P * wide);
  point_course_ = arena.template alloc<double, kAlign>(P * at(kCourse));
  for (std::span<double>* x : {&point_answer_, &some_answer_})
    *x = arena.template alloc<double, kAlign>(P * K);
  for (std::span<double>* x : {&spring_in_, &spring_state_, &spring_out_})
    *x = arena.template alloc<double, kAlign>(2 * P);
  for (std::span<double>* x : {&push_, &more_, &answer_, &some_})
    *x = arena.template alloc<double, kAlign>(at(eights_) * at(kBins * 2 * kGroup));
  asked_ = arena.template alloc<int>(at(c.groups));
  changed_ = arena.template alloc<int>(at(c.groups));
  where_ = arena.template alloc<int>(R);
  in_changed_ = arena.template alloc<bool>(R);
}

/// The lines of init() that take memory, with a counter in the arena's place.
template <class T>
std::size_t BlockBoard<T>::required_bytes(const LoopTable& t) noexcept {
  BlockBoard board;
  ByteCount bytes;
  if (t.counts().points > 0) board.carve(bytes, t);
  return bytes.bytes;
}

/// Memory first, then the numbers, then the work's units. A board that does not come out is an empty one.
template <class T>
Status BlockBoard<T>::init(Arena& arena, const LoopTable& t, const BoardRows& rows) noexcept {
  *this = BlockBoard{};
  const LoopCounts& n = t.counts();
  if (n.points == 0 || !rows.ready() || rows.counts().points != n.points || rows.counts().rows != n.rows())
    return Status::invalid_argument;
  carve(arena, t);
  if (arena.failed()) {
    *this = BlockBoard{};
    return Status::out_of_memory;
  }
  sample_s_ = 1.0 / t.rate_hz();
  rows_ = &rows;
  read_bands(t);
  read_modes(t);
  read_the_rest(t);
  cut_work(t);
  make_transform();
  std::fill(where_.begin(), where_.end(), -1);
  return Status::ok;
}

// ===========================================================================================================
// Plan time: the numbers, in the order in which they are read
// ===========================================================================================================

/// The bands' patterns: along the bridges as the table has them, and turned over for the way in; in time as
/// what they do to a course.
template <class T>
void BlockBoard<T>::read_bands(const LoopTable& t) noexcept {
  const LoopArrays& x = t.arrays();
  for (int b = 0; b < t.counts().bands; ++b) {
    const Band& band = bands_[at(b)];
    const int r = band.patterns;
    for (int p = 0; p < points_; ++p)
      for (int i = 0; i < r; ++i)
        band.points[at(p * r + i)] = band.points_turned[at(i * points_ + p)] =
            static_cast<float>(t.band(b).point_weight.number(at(p), at(i)));
    // The table says what a pattern does to the speeds at the 33 edges of the samples and to the place at the
    // start, in units of a block's time; a course has the changes of speed, one speed, and the place in
    // metres.
    for (int i = 0; i < kPatterns; ++i) {
      const int column = b * kPatterns + i;
      for (int m = 0; m < kBlock; ++m)
        time_in_[at(m * wide_ + column)] = static_cast<T>(x.time_in.number(at(b * kBlock + m), at(i)));
      T* const course = time_out_.data() + at(column * kCourseRow);
      const std::size_t first = at(b * kCourse);
      for (int m = 0; m < kBlock; ++m)
        course[m] = static_cast<T>(x.time_out.number(first + at(m) + 1, at(i)) -
                                   x.time_out.number(first + at(m), at(i)));
      course[kSpeed] = static_cast<T>(x.time_out.number(first, at(i)));
      course[kPlace] = static_cast<T>(x.time_out.number(first + at(kPlace), at(i)) * kBlock * sample_s_);
    }
  }
}

/// Every mode's numbers in its lane of its panel. The lanes behind a narrow band's last mode stay zeros.
template <class T>
void BlockBoard<T>::read_modes(const LoopTable& t) noexcept {
  const LoopArrays& x = t.arrays();
  for (int j = 0; j < t.counts().narrow; ++j) {
    const Narrow& n = narrow_[at(j)];
    for (int i = 0; i < kPatterns; ++i)
      for (int k = 0; k < n.patterns; ++k) {
        n.mix_in[at(i * n.row + k)] = static_cast<T>(x.mix_in.number(at(j * kPatterns + i), at(k)));
        n.mix_out[at(k * kPatterns + i)] = static_cast<T>(x.mix_out.number(at(j * kPatterns + i), at(k)));
      }
    const LoopBand& band = t.band(n.band);
    const int r = band.patterns, L = n.lanes, first = t.narrow(j).first;
    for (int i = 0; i < n.modes; ++i) {
      const int panel = i / L, lane = i % L;
      const std::size_t mode = at(first + i);
      for (int q = 0; q < r; ++q)
        n.weight[at((panel * r + q) * L + lane)] =
            static_cast<float>(band.mode_weight.number(mode - at(band.first), at(q)));
      // The table keeps 8 numbers for q and then 8 for v, whatever the patterns are.
      for (int state = 0; state < 2; ++state)
        for (int k = 0; k < n.patterns; ++k) {
          const std::size_t place = at(((panel * 2 + state) * n.patterns + k) * L + lane);
          const std::size_t column = at(state * LoopTable::kMostNarrow + k);
          n.into[place] = static_cast<float>(x.into.number(mode, column));
          n.out[place] = static_cast<float>(x.out.number(mode, column));
        }
      for (int k = 0; k < 4; ++k) n.step[at((panel * 4 + k) * L + lane)] = x.block_step.number(mode, at(k));
      n.period[at(i)] = 1.0 / x.turn_per_s.number(mode);
    }
  }
}

/// What the references do to the points, the spring for the modes above the last one, and the bump that leads
/// a row back to its place.
template <class T>
void BlockBoard<T>::read_the_rest(const LoopTable& t) noexcept {
  const LoopArrays& x = t.arrays();
  for (std::size_t p = 0; p < at(points_); ++p)
    for (std::size_t q = 0; q < at(points_); ++q) {
      rest_[p * at(points_) + q] = x.rest.number(p, q);
      swing_[p * at(points_) + q] = x.swing.number(p, q);
      resistance_[p * at(points_) + q] = x.point_resistance.number(p, q);
      spring_points_[p * at(points_) + q] = static_cast<float>(x.spring_points.number(p, q));
    }
  for (int i = 0; i < 2; ++i) {
    for (int k = 0; k < 2; ++k) {
      spring_step_[i][k] = x.spring_step.number(at(i), at(k));
      spring_into_[i][k] = x.spring_into.number(at(i), at(k));
      spring_out_of_[i][k] = x.spring_out.number(at(i), at(k));
    }
    double* const course = spring_course_[i];
    for (int m = 0; m < kBlock; ++m) {
      spring_time_in_[m][i] = x.spring_time_in.number(at(m), at(i));
      course[m] = x.spring_time_out.number(at(m) + 1, at(i)) - x.spring_time_out.number(at(m), at(i));
    }
    course[kSpeed] = x.spring_time_out.number(0, at(i));
    course[kPlace] = x.spring_time_out.number(at(kPlace), at(i)) * kBlock * sample_s_;
  }
  spring_in_time_ = x.spring_in_time;
  spring_rest_ = x.spring_rest_m;
  spring_swing_ = x.spring_swing_m_per_s;
  spring_period_s_ = 1.0 / x.spring_turn_per_s;
  spring_resistance_ = x.spring_resistance * sample_s_;
  // A row that is moved by 1 m within a block, from rest to rest: its speeds at the edges are
  // (1 - cos(2 pi j / 32)) / (32 T), and the sum of the mean speeds times T is 1.
  double before = 0.0;
  for (int m = 0; m < kBlock; ++m) {
    const double speed =
        (1.0 - std::cos(2.0 * std::numbers::pi * ((m + 1) % kBlock) / kBlock)) / (kBlock * sample_s_);
    bump_[m] = speed - before;
    before = speed;
  }
}

/// The units of a step are taken in their order, so the dearest come first and the cheap ones fill what is
/// left between the threads. Equal ones keep the table's order, so that every build cuts alike.
template <class T>
void BlockBoard<T>::cut_work(const LoopTable& t) noexcept {
  int n = 0;
  for (int b = 0; b < t.counts().bands; ++b) {
    const int r = bands_[at(b)].patterns, cuts = slices_of(r);
    // Whole tiles of `multiply` have four rows.
    for (int c = 0; c < cuts; ++c)
      slices_[at(n++)] = {b, r * c / cuts / 4 * 4, c + 1 == cuts ? r : r * (c + 1) / cuts / 4 * 4};
  }
  std::sort(slices_.begin(), slices_.end(), [](const Slice& x, const Slice& y) noexcept {
    const int one = x.last - x.first, other = y.last - y.first;
    return one != other ? one > other : x.band != y.band ? x.band < y.band : x.first < y.first;
  });

  for (std::size_t i = 0; i < piece_of_.size(); ++i) piece_of_[i] = static_cast<int>(i);
  std::sort(piece_of_.begin(), piece_of_.end(), [this](int x, int y) noexcept {
    const auto cost = [this](int i) noexcept {
      const Piece& p = pieces_[at(i)];
      const Narrow& of = narrow_[at(p.narrow)];
      return (p.last - p.first) * (bands_[at(of.band)].patterns + 14) * of.patterns * of.lanes;
    };
    return cost(x) != cost(y) ? cost(x) > cost(y) : x < y;
  });

  // The rows' steps: all groups, four by four. (The list of those asked for is free before the first block.)
  const int groups = rows_->counts().groups;
  for (int g = 0; g < groups; ++g) asked_[at(g)] = g;
  row_units_ = side_by_side(asked_.data(), groups, row_unit_);
}

/// Neighbours of the list come together, so the rows of a unit mostly lie side by side in memory.
template <class T>
int BlockBoard<T>::side_by_side(const int* groups, int n,
                                std::span<Abreast> units) const noexcept BDSM_NONBLOCKING {
  int made = 0;
  for (int rows = LoopTable::kUnison; rows > 0; --rows) {
    int count = kAbreast;  // in the unit that is being filled; none is yet
    for (int k = 0; k < n; ++k) {
      if (rows_->groups()[at(groups[k])].rows != rows) continue;
      if (count == kAbreast) ++made, count = 0;
      Abreast& unit = units[at(made - 1)];
      std::fill(unit.group + count, unit.group + kAbreast, groups[k]);
      unit.count = ++count;
    }
  }
  return made;
}

/// With x(m) at the even samples m = 2i and at the odd ones m = 2i + 1, bin k of the transform of 64 is
///
///     sum over i of x(2i) exp(-j pi k 2i / 32) + sum over i of x(2i + 1) exp(-j pi k (2i + 1) / 32),
///
/// and for bin 32 - k the first sum is conjugated and the second is conjugated and negated. On the way back
/// every bin but the first and the last stands for itself and its mirror image; bin 16 is its own partner
/// here, so it is counted half in each of the two sums.
template <class T>
void BlockBoard<T>::make_transform() noexcept {
  for (int k = 0; k <= kHalf; ++k)
    for (int i = 0; i < kHalf; ++i) {
      const double even = std::numbers::pi * (k * 2 * i % (2 * kBlock)) / kBlock;
      const double odd = std::numbers::pi * (k * (2 * i + 1) % (2 * kBlock)) / kBlock;
      const std::size_t there = at(k * kHalf + i), back = at(i * (kHalf + 1) + k);
      cos_even_[there] = std::cos(even), cos_odd_[there] = std::cos(odd);
      sin_even_[there] = std::sin(even), sin_odd_[there] = std::sin(odd);
      const double scale = (k == 0 ? 1.0 : 2.0) * (k == kHalf ? 0.5 : 1.0) / (2.0 * kBlock);
      back_cos_even_[back] = scale * std::cos(even), back_cos_odd_[back] = scale * std::cos(odd);
      back_sin_even_[back] = scale * std::sin(even), back_sin_odd_[back] = scale * std::sin(odd);
    }
}

// ===========================================================================================================
// Between two blocks
// ===========================================================================================================

/// Nothing of the state belongs to a loop, so one pointer is all there is to change.
template <class T>
Status BlockBoard<T>::use(const ClosedLoop& loop) noexcept BDSM_NONBLOCKING {
  if (!ready() || !loop.ready() || loop.points() != points_) return Status::invalid_argument;
  loop_ = &loop;
  return Status::ok;
}

/// Every state, every reference and what was gathered of the last block: zeros.
template <class T>
void BlockBoard<T>::clear() noexcept BDSM_NONBLOCKING {
  // The rows' free moves are made of the states, so they go with them: whoever clears the board between the
  // far part and the closing gets a board at rest at once.
  for (const Narrow& n : narrow_) clear_all(n.state);
  std::fill(point_in_.begin(), point_in_.end(), T(0));
  for (const std::span<double> x :
       {spring_in_, spring_state_, own_state_, speed_, place_, steady_, swinging_, next_steady_,
        next_swinging_, point_steady_, point_swinging_, a_, d_, e_, g_})
    clear_all(x);
}

// ===========================================================================================================
// A block: who does what
// ===========================================================================================================

/// Most steps have the units that cut_work() made; the steps for some rows have as many as those rows need.
template <class T>
int BlockBoard<T>::units(Step step) const noexcept BDSM_NONBLOCKING {
  // Without a loop there is nothing to close.
  const bool closing = step >= Step::pushes && step <= Step::spectra_some;
  if (closing && loop_ == nullptr) return 0;
  switch (step) {
    case Step::patterns_in:
      return static_cast<int>(slices_.size()) + 1;  // the last is the spring
    case Step::modes:
      return static_cast<int>(pieces_.size());
    case Step::patterns_sum:
      return static_cast<int>(bands_.size());
    case Step::points_out:
    case Step::spectra:
    case Step::points_back:
    case Step::gather:
      return eights_;
    case Step::rows_free:
    case Step::pushes:
    case Step::moves:
      return row_units_;
    case Step::solve:
    case Step::solve_some:
      return kBins - 1;  // the first bin and the last make one unit
    case Step::points_some:
      return n_out_eights_;
    case Step::moves_some:
      return n_asked_units_;
    case Step::pulls_some:
      return n_changed_units_;
    case Step::spectra_some:
      return n_in_eights_;
  }
  return 0;
}

/// Finds what the unit stands for and does it.
template <class T>
void BlockBoard<T>::run(Step step, int unit) noexcept BDSM_NONBLOCKING {
  switch (step) {
    case Step::patterns_in:
      return at(unit) < slices_.size() ? patterns_in(slices_[at(unit)]) : spring_step();
    case Step::modes: {
      const Piece& piece = pieces_[at(piece_of_[at(unit)])];
      if (narrow_[at(piece.narrow)].patterns == 6) return swing_on<panel_modes<T>(6), 6>(piece);
      return swing_on<panel_modes<T>(8), 8>(piece);
    }
    case Step::patterns_sum:
      return patterns_sum(bands_[at(unit)]);
    case Step::points_out:
      return points_out(unit * kGroup);
    case Step::rows_free: {
      const Abreast& these = row_unit_[at(unit)];
      for (int k = 0; k < these.count; ++k) {
        const RowGroup& group = rows_->groups()[at(these.group[k])];
        for (int i = 0; i < group.rows; ++i) end_of_row(group.row[i]);
        for (int i = 0; i < group.rows; ++i) row_free(group, i);
      }
      return;
    }
    case Step::pushes:
    case Step::moves:
      return run_rows(step, row_unit_[at(unit)]);
    case Step::spectra:
      return spectra(unit);
    case Step::solve:
    case Step::solve_some:
      // The numbers of the first bin and of the last are real, and they are the cheapest; the others from the
      // top down, for those in doubles are the dearest.
      if (unit > 0) return solve_bin(kBins - 1 - unit, step == Step::solve_some);
      solve_bin(0, step == Step::solve_some);
      return solve_bin(kBins - 1, step == Step::solve_some);
    case Step::points_back:
      return from_spectrum(spectrum_of(answer_, unit), point_answer_.data() + at(unit * kGroup * kBlock));
    case Step::points_some: {
      const int eight = out_eights_[unit];
      return from_spectrum(spectrum_of(some_, eight), some_answer_.data() + at(eight * kGroup * kBlock));
    }
    case Step::moves_some:
      return run_rows(step, asked_unit_[at(unit)]);
    case Step::pulls_some:
      return run_rows(step, changed_unit_[at(unit)]);
    case Step::spectra_some:
      return spectra_some(in_eights_[unit]);
    case Step::gather:
      return gather(unit * kGroup);
  }
}

// ===========================================================================================================
// The far part: what the last block's forces do in this one
// ===========================================================================================================

/// From patterns in time at every point to patterns along the bridges: first those of the wide band, then of
/// the narrow ones in it.
template <class T>
void BlockBoard<T>::patterns_in(const Slice& slice) noexcept BDSM_NONBLOCKING {
  const Band& band = bands_[at(slice.band)];
  const int count = slice.last - slice.first;
  T* const wide = band.in.data() + at(slice.first * kPatterns);
  multiply(count, kPatterns, points_, band.points_turned.data() + at(slice.first * points_), points_,
           point_in_.data() + at(slice.band * kPatterns), wide_, wide, kPatterns);
  for (int j = band.first_narrow; j < band.first_narrow + band.narrow; ++j) {
    const Narrow& n = narrow_[at(j)];
    multiply(count, n.row, kPatterns, wide, kPatterns, n.mix_in.data(), n.row,
             n.in.data() + at(slice.first * n.row), n.row);
  }
}

/// The spring at the points: one state for each, for its own forces.
template <class T>
void BlockBoard<T>::spring_step() noexcept BDSM_NONBLOCKING {
  for (int p = 0; p < points_; ++p) {
    double* const x = spring_state_.data() + at(2 * p);
    swing_spring(spring_step_, spring_into_, spring_in_.data() + at(2 * p), x);
    for (int i = 0; i < 2; ++i)
      spring_out_[at(2 * p + i)] = spring_out_of_[0][i] * x[0] + spring_out_of_[1][i] * x[1];
  }
}

/// A panel's weights pass through the processor once: read for the way in, they are still in the nearest
/// cache for the way out, and where the signals are doubles they lie there widened.
template <class T>
template <int Modes, int Patterns>
void BlockBoard<T>::swing_on(const Piece& piece) noexcept BDSM_NONBLOCKING {
  constexpr bool kWiden = sizeof(T) > sizeof(float);
  constexpr int kRow = whole_registers<T>(Patterns);
  const Narrow& n = narrow_[at(piece.narrow)];
  const int r = bands_[at(n.band)].patterns;
  alignas(kCacheLine) T kept[kWiden ? LoopTable::kMostPoints * Modes : 1];
  alignas(kCacheLine) T heard[Patterns * Modes];
  alignas(kCacheLine) T said[Modes * kRow] = {};  // [mode][pattern]; zeros behind the last pattern
  std::fill(piece.sum.begin(), piece.sum.end(), T(0));
  for (int panel = piece.first; panel < piece.last; ++panel) {
    const float* const weight = n.weight.data() + at(panel * r * Modes);
    modes_hear<Modes, Patterns>(r, weight, n.in.data(), n.row, heard, kept);
    modes_step<Modes, Patterns>(
        n.into.data() + at(panel * 2 * Patterns * Modes), n.out.data() + at(panel * 2 * Patterns * Modes),
        n.step.data() + at(panel * 4 * Modes), heard, n.state.data() + at(panel * 2 * Modes), said);
    if constexpr (kWiden)
      multiply(r, kRow, Modes, kept, Modes, said, kRow, piece.sum.data(), n.row, true);
    else
      multiply(r, kRow, Modes, weight, Modes, said, kRow, piece.sum.data(), n.row, true);
  }
}

/// The pieces of every narrow band in the order of their panels, and that as the wide band's patterns in
/// time.
template <class T>
void BlockBoard<T>::patterns_sum(const Band& band) noexcept BDSM_NONBLOCKING {
  for (int j = band.first_narrow; j < band.first_narrow + band.narrow; ++j) {
    const Narrow& n = narrow_[at(j)];
    const std::span<T> all = pieces_[at(n.first_piece)].sum;
    for (int k = n.first_piece + 1; k < n.first_piece + n.pieces; ++k) {
      const std::span<T> more = pieces_[at(k)].sum;
      for (std::size_t i = 0; i < all.size(); ++i) all[i] += more[i];
    }
    multiply(band.patterns, kPatterns, n.patterns, all.data(), n.row, n.mix_out.data(), kPatterns,
             band.out.data(), kPatterns, j > band.first_narrow);
  }
}

/// The courses of eight points, by all three that move them: the modes, the spring, and the references.
template <class T>
void BlockBoard<T>::points_out(int first) noexcept BDSM_NONBLOCKING {
  // 1. The modes: all bands' patterns along the bridges, and then their courses.
  T* const out = point_out_.data() + at(first * wide_);
  for (std::size_t b = 0; b < bands_.size(); ++b) {
    const Band& band = bands_[b];
    multiply(kGroup, kPatterns, band.patterns, band.points.data() + at(first * band.patterns), band.patterns,
             band.out.data(), kPatterns, out + b * at(kPatterns), wide_);
  }
  alignas(kCacheLine) T said[kGroup * kCourseRow];
  multiply(kGroup, kCourseRow, wide_, out, wide_, time_out_.data(), kCourseRow, said, kCourseRow);
  double* const courses = point_course_.data() + at(first * kCourse);
  for (int p = 0; p < kGroup; ++p)
    for (int m = 0; m < kCourse; ++m)
      courses[p * kCourse + m] = static_cast<double>(said[p * kCourseRow + m]);
  // 2. The spring: its matrix joins the points.
  alignas(kCacheLine) double spring[kGroup * 2];
  multiply(kGroup, 2, points_, spring_points_.data() + at(first * points_), points_, spring_out_.data(), 2,
           spring, 2);
  multiply(kGroup, kCourse, 2, spring, 2, spring_course_[0], kCourse, courses, kCourse, true);
  // 3. The references: where they hold the points, and how they let them swing.
  for (int p = 0; p < kGroup; ++p) {
    double* const course = courses + p * kCourse;
    const std::size_t row = at((first + p) * points_);
    course[kPlace] += simd::dot(rest_.data() + row, point_steady_.data(), at(points_));
    add_swing(simd::dot(swing_.data() + row, point_swinging_.data(), at(points_)), course);
  }
}

/// What a row brings from the last block: its speed and its place, which are sums of all d so far; its
/// references; and the state of its own spring.
template <class T>
void BlockBoard<T>::end_of_row(int row) noexcept BDSM_NONBLOCKING {
  const double* const d = d_.data() + at(row * kBlock);
  const double* const g = g_.data() + at(row * kBlock);
  // The mean speed of sample m has half of d(m) and all of those before it, so d(m) counts for the 32 - m -
  // 1/2 samples that are left of the block.
  double speed = speed_[at(row)], way = kBlock * speed;
  for (int m = 0; m < kBlock; ++m) {
    speed += d[m];
    way += (kBlock - m - 0.5) * d[m];
  }
  speed_[at(row)] = speed;
  place_[at(row)] += sample_s_ * way;
  steady_[at(row)] = next_steady_[at(row)];
  swinging_[at(row)] = next_swinging_[at(row)];
  double f[2] = {};
  for (int m = 0; m < kBlock; ++m) {
    f[0] += spring_time_in_[m][0] * g[m];
    f[1] += spring_time_in_[m][1] * g[m];
  }
  swing_spring(spring_step_, spring_into_, f, own_state_.data() + at(2 * row));
}

/// The course of the four points that the row reads, with its own spring, and led back to where the row is;
/// and of that the changes of speed.
template <class T>
void BlockBoard<T>::row_free(const RowGroup& group, int i) noexcept BDSM_NONBLOCKING {
  const int row = group.row[i];
  // 1. The own springs of the group, as this row feels them.
  double x[2] = {}, steady = 0.0, swinging = 0.0;
  for (int j = 0; j < group.rows; ++j) {
    const std::size_t other = at(group.row[j]);
    x[0] += group.give[i][j] * own_state_[2 * other];
    x[1] += group.give[i][j] * own_state_[2 * other + 1];
    steady += group.give[i][j] * steady_[other];
    swinging += group.give[i][j] * swinging_[other];
  }
  // 2. The course that the modes and springs say.
  alignas(kCacheLine) double course[kCourse];
  read_four(rows_->reads(row), point_course_.data(), kCourse, kCourse, course);
  for (int p = 0; p < 2; ++p) {
    const double own = spring_out_of_[0][p] * x[0] + spring_out_of_[1][p] * x[1];
    for (int m = 0; m < kCourse; ++m) course[m] += own * spring_course_[p][m];
  }
  course[kPlace] += spring_rest_ * steady;
  add_swing(spring_swing_ * swinging, course);
  // 3. The way back to it. The jump goes into the first d, so half of it is missing in the way of the first
  //    sample; the gap, with that half, is spread over the block.
  const double jump = course[kSpeed] - speed_[at(row)];
  const double gap = course[kPlace] - place_[at(row)] + 0.5 * sample_s_ * jump;
  double* const a = a_.data() + at(row * kBlock);
  for (int m = 0; m < kBlock; ++m) a[m] = course[m] + gap * bump_[m];
  a[0] += jump;
}

// ===========================================================================================================
// The closing
// ===========================================================================================================

/// The kernels are written for groups of a known size, so that nothing in them is asked twice.
template <class T>
void BlockBoard<T>::run_rows(Step step, const Abreast& unit) noexcept BDSM_NONBLOCKING {
  switch (rows_->groups()[at(unit.group[0])].rows) {
    case 1:
      return run_groups<1>(step, unit);
    case 2:
      return run_groups<2>(step, unit);
    default:
      return run_groups<3>(step, unit);
  }
}

/// The four steps that solve strings behind their own springs.
template <class T>
template <int N>
void BlockBoard<T>::run_groups(Step step, const Abreast& unit) noexcept BDSM_NONBLOCKING {
  if (step == Step::pushes) return push<N>(unit);
  if (step == Step::pulls_some) return pull_more<N>(unit);
  return move<N>(unit, step == Step::moves_some);
}

/// From the loop, row by row, to where the kernel reads it.
template <class T>
template <int N>
void BlockBoard<T>::answers(const Abreast& unit, Answers<N>& by) const noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < N; ++i) {
    const double* z[kAbreast];
    for (int k = 0; k < kAbreast; ++k) {
      const RowGroup& group = rows_->groups()[at(unit.group[k])];
      z[k] = loop_->answer(group.row[i]);
      for (int j = 0; j < N; ++j) by.settle[i][j][k] = loop_->settle(group, i, j);
    }
    lay_in<N>(z, i, by.z);
  }
}

/// y = q * (r + references + z * a), what the points feel of the strings if they do not answer, and how the
/// rows move under it.
///
/// The references are here because the modes and the loop see g, what they leave of a force. With them among
/// the pulls the strings' law gives it at once: g = -(r + references + z * d).
template <class T>
template <int N>
void BlockBoard<T>::push(const Abreast& unit) noexcept BDSM_NONBLOCKING {
  Answers<N> by;
  answers<N>(unit, by);
  alignas(kCacheLine) Lanes<N> pull, move;
  for (int i = 0; i < N; ++i) {
    const double *r[kAbreast], *a[kAbreast];
    double even[kAbreast], odd[kAbreast];
    for (int k = 0; k < kAbreast; ++k) {
      const std::size_t row = at(rows_->groups()[at(unit.group[k])].row[i]);
      r[k] = pulls_ + row * at(kBlock), a[k] = a_.data() + row * at(kBlock);
      even[k] = steady_[row] + swinging_[row], odd[k] = steady_[row] - swinging_[row];
    }
    for (int m = 0; m < kBlock; m += 2)
      for (int k = 0; k < kAbreast; ++k) {
        pull[m][i][k] = r[k][m] + even[k];
        pull[m + 1][i][k] = r[k][m + 1] + odd[k];
      }
    lay_in<N>(a, i, move);
  }
  solve_forward<N>(by, spring_in_time_, pull, move);
  for (int i = 0; i < N; ++i) {
    double *y[kAbreast], *held[kAbreast];
    for (int k = 0; k < kAbreast; ++k) {
      const std::size_t row = at(rows_->groups()[at(unit.group[k])].row[i]);
      y[k] = y_.data() + row * at(kBlock), held[k] = held_.data() + row * at(kBlock);
    }
    lay_out<N>(pull, i, y);
    lay_out<N>(move, i, held);
  }
}

/// The strings push each point by the weights by which their rows read it.
template <class T>
void BlockBoard<T>::spectra(int group) noexcept BDSM_NONBLOCKING {
  alignas(kCacheLine) double at_points[kGroup * kBlock] = {};
  for (int p = 0; p < kGroup; ++p)
    for (const PointRow& r : rows_->readers(group * kGroup + p)) {
      const double* const y = y_.data() + at(r.row * kBlock);
      for (int m = 0; m < kBlock; ++m) at_points[p * kBlock + m] += r.weight * y[m];
    }
  to_spectrum(at_points, spectrum_of(push_, group));
}

/// The sums that make_transform() has, for eight points at a time: four products of small matrices, and bins
/// k and 32 - k from the same four.
template <class T>
void BlockBoard<T>::to_spectrum(const double* points, double* spectrum) const noexcept BDSM_NONBLOCKING {
  alignas(kCacheLine) double even[kHalf * kGroup], odd[kHalf * kGroup];  // [sample][point]
  for (int i = 0; i < kHalf; ++i)
    for (int p = 0; p < kGroup; ++p) {
      even[i * kGroup + p] = points[p * kBlock + 2 * i];
      odd[i * kGroup + p] = points[p * kBlock + 2 * i + 1];
    }
  constexpr int kLow = kHalf + 1;  // the bins 0 .. 16
  alignas(kCacheLine) double ce[kLow * kGroup], co[kLow * kGroup], se[kLow * kGroup], so[kLow * kGroup];
  multiply(kLow, kGroup, kHalf, cos_even_.data(), kHalf, even, kGroup, ce, kGroup);
  multiply(kLow, kGroup, kHalf, cos_odd_.data(), kHalf, odd, kGroup, co, kGroup);
  multiply(kLow, kGroup, kHalf, sin_even_.data(), kHalf, even, kGroup, se, kGroup);
  multiply(kLow, kGroup, kHalf, sin_odd_.data(), kHalf, odd, kGroup, so, kGroup);
  for (int k = 0; k < kLow; ++k) {
    double* const low = spectrum + k * 2 * kGroup;
    double* const high = spectrum + (kBlock - k) * 2 * kGroup;
    for (int p = 0; p < kGroup; ++p) {
      const int i = k * kGroup + p;
      // Bin 16 is its own partner: both lines write it, and the second is the same number.
      high[p] = ce[i] - co[i];
      high[kGroup + p] = se[i] - so[i];
      low[p] = ce[i] + co[i];
      low[kGroup + p] = -(se[i] + so[i]);
    }
  }
}

/// The same way back: the bins k and 32 - k are joined first, and then four products.
template <class T>
void BlockBoard<T>::from_spectrum(const double* spectrum, double* points) const noexcept BDSM_NONBLOCKING {
  constexpr int kLow = kHalf + 1;
  alignas(kCacheLine) double re_sum[kLow * kGroup], re_off[kLow * kGroup];
  alignas(kCacheLine) double im_sum[kLow * kGroup], im_off[kLow * kGroup];
  for (int k = 0; k < kLow; ++k) {
    const double* const low = spectrum + k * 2 * kGroup;
    const double* const high = spectrum + (kBlock - k) * 2 * kGroup;
    for (int p = 0; p < kGroup; ++p) {
      const int i = k * kGroup + p;
      re_sum[i] = low[p] + high[p];
      re_off[i] = low[p] - high[p];
      im_sum[i] = -(low[kGroup + p] + high[kGroup + p]);
      im_off[i] = -(low[kGroup + p] - high[kGroup + p]);
    }
  }
  alignas(kCacheLine) double even[kHalf * kGroup], odd[kHalf * kGroup];
  multiply(kHalf, kGroup, kLow, back_cos_even_.data(), kLow, re_sum, kGroup, even, kGroup);
  multiply(kHalf, kGroup, kLow, back_sin_even_.data(), kLow, im_off, kGroup, even, kGroup, true);
  multiply(kHalf, kGroup, kLow, back_cos_odd_.data(), kLow, re_off, kGroup, odd, kGroup);
  multiply(kHalf, kGroup, kLow, back_sin_odd_.data(), kLow, im_sum, kGroup, odd, kGroup, true);
  for (int i = 0; i < kHalf; ++i)
    for (int p = 0; p < kGroup; ++p) {
      points[p * kBlock + 2 * i] = even[i * kGroup + p];
      points[p * kBlock + 2 * i + 1] = odd[i * kGroup + p];
    }
}

/// The bins that the loop keeps in floats are multiplied by signals of type T, those in doubles by doubles.
template <class T>
void BlockBoard<T>::solve_bin(int bin, bool some) noexcept BDSM_NONBLOCKING {
  if (bin < ClosedLoop::kFloatBins)
    return some ? solve_some<float, T>(loop_->low(bin), bin) : solve<float, T>(loop_->low(bin), bin);
  return some ? solve_some<double, double>(loop_->high(bin), bin)
              : solve<double, double>(loop_->high(bin), bin);
}

/// One frequency, all points: the pushes are laid side by side, multiplied, and laid back group by group.
template <class T>
template <class G, class X>
void BlockBoard<T>::solve(const G* matrix, int bin) noexcept BDSM_NONBLOCKING {
  alignas(kCacheLine) X x[2][LoopTable::kMostPoints];
  alignas(kCacheLine) double y[2][LoopTable::kMostPoints];
  for (int e = 0; e < eights_; ++e) {
    const double* const from = spectrum_of(push_, e) + bin * 2 * kGroup;
    for (int part = 0; part < 2; ++part)
      for (int p = 0; p < kGroup; ++p) x[part][e * kGroup + p] = static_cast<X>(from[part * kGroup + p]);
  }
  for (double* const part : y) std::fill_n(part, points_, 0.0);
  symmetric_product(strips_, matrix, x[0], x[1], y[0], y[1]);
  for (int e = 0; e < eights_; ++e) {
    double* const there = spectrum_of(answer_, e) + bin * 2 * kGroup;
    for (int part = 0; part < 2; ++part) std::copy_n(y[part] + e * kGroup, kGroup, there + part * kGroup);
  }
}

/// The same for the strips that were asked for: at the first look all points push, and later those that
/// changed.
template <class T>
template <class G, class X>
void BlockBoard<T>::solve_some(const G* matrix, int bin) noexcept BDSM_NONBLOCKING {
  alignas(kCacheLine) X x[2][LoopTable::kMostPoints];
  alignas(kCacheLine) double y[2][LoopTable::kMostPoints];
  int all[kMostStrips];
  for (int s = 0; s < strips_; ++s) all[s] = s;
  const std::span<double> pushed = first_look_ ? push_ : more_;
  const int* const in = first_look_ ? all : in_strips_;
  const int n_in = first_look_ ? strips_ : n_in_strips_;
  // Two strips make eight points: strip s is the lower or the upper half of the eight points s / 2.
  for (int i = 0; i < n_in; ++i) {
    const double* const from = spectrum_of(pushed, in[i] / 2) + bin * 2 * kGroup + in[i] % 2 * kStrip;
    for (int part = 0; part < 2; ++part)
      for (int p = 0; p < kStrip; ++p) x[part][in[i] * kStrip + p] = static_cast<X>(from[part * kGroup + p]);
  }
  for (int i = 0; i < n_out_strips_; ++i)
    for (double* const part : y) std::fill_n(part + out_strips_[i] * kStrip, kStrip, 0.0);
  symmetric_product_some(matrix, in, n_in, out_strips_, n_out_strips_, x[0], x[1], y[0], y[1]);
  for (int i = 0; i < n_out_strips_; ++i) {
    const int s = out_strips_[i];
    double* const there = spectrum_of(some_, s / 2) + bin * 2 * kGroup + s % 2 * kStrip;
    for (int part = 0; part < 2; ++part) std::copy_n(y[part] + s * kStrip, kStrip, there + part * kGroup);
  }
}

/// The points move by -G * p (closed_loop.hpp), and the row reads four of them.
template <class T>
void BlockBoard<T>::read_answer(int row, std::span<const double> answer,
                                double* back) const noexcept BDSM_NONBLOCKING {
  read_four(rows_->reads(row), answer.data(), kBlock, kBlock, back);
  for (int m = 0; m < kBlock; ++m) back[m] = -back[m];
}

/// What the points do at the rows, b, is all that these have to wait for. The strings pull by z' * b more,
/// and their ends move by b, less what the springs give way under that. When some rows are looked at again,
/// a further pull adds to what the points have answered before.
template <class T>
template <int N>
void BlockBoard<T>::move(const Abreast& unit, bool some) noexcept BDSM_NONBLOCKING {
  Answers<N> by;
  answers<N>(unit, by);
  alignas(kCacheLine) Lanes<N> pull = {}, move;
  for (int i = 0; i < N; ++i) {
    alignas(kCacheLine) double heard[kAbreast][kBlock];
    const double* b[kAbreast];
    for (int k = 0; k < kAbreast; ++k) {
      const int row = rows_->groups()[at(unit.group[k])].row[i];
      double* const back = back_.data() + at(row * kBlock);
      b[k] = some ? back : heard[k];
      if (k >= unit.count) {
        std::copy_n(heard[k - 1], kBlock, heard[k]);  // the last group again
        continue;
      }
      read_answer(row, some ? some_answer_ : point_answer_, heard[k]);
      if (!some) continue;
      for (int m = 0; m < kBlock; ++m) back[m] = first_look_ ? heard[k][m] : back[m] + heard[k][m];
    }
    lay_in<N>(b, i, move);
  }
  solve_forward<N>(by, spring_in_time_, pull, move);
  for (int i = 0; i < N; ++i) {
    alignas(kCacheLine) double pulls[kAbreast][kBlock], moves[kAbreast][kBlock];
    lay_out<N>(pull, i, {pulls[0], pulls[1], pulls[2], pulls[3]});
    lay_out<N>(move, i, {moves[0], moves[1], moves[2], moves[3]});
    for (int k = 0; k < unit.count; ++k)
      finish(rows_->groups()[at(unit.group[k])].row[i], pulls[k], moves[k]);
  }
}

/// g = -(y + z' * b) and e = g + references: the same numbers go to both sides of the bridge, and what the
/// strings give the board gets. d is the move that the string's own law has seen, so it is what belongs to
/// these forces. And the references for the next block follow from them.
template <class T>
void BlockBoard<T>::finish(int row, const double* pulls, const double* moves) noexcept BDSM_NONBLOCKING {
  const std::size_t first = at(row * kBlock);
  const double *const y = y_.data() + first, *const held = held_.data() + first;
  double *const g = g_.data() + first, *const e = e_.data() + first, *const d = d_.data() + first;
  const double references[2] = {steady_[at(row)] + swinging_[at(row)], steady_[at(row)] - swinging_[at(row)]};
  double sum[2] = {};  // of the even samples, and of the odd ones
  for (int m = 0; m < kBlock; m += 2)
    for (int odd = 0; odd < 2; ++odd) {
      g[m + odd] = -(y[m + odd] + pulls[m + odd]);
      e[m + odd] = g[m + odd] + references[odd];
      d[m + odd] = held[m + odd] + moves[m + odd];
      sum[odd] += e[m + odd];
    }
  next_steady_[at(row)] = (sum[0] + sum[1]) / kBlock;
  next_swinging_[at(row)] = (sum[0] - sum[1]) / kBlock;
}

// ===========================================================================================================
// The closing for some rows
// ===========================================================================================================

/// In the order in which the rows name them.
template <class T>
int BlockBoard<T>::groups_of(const int* rows, int n, int* groups) const noexcept BDSM_NONBLOCKING {
  bool there[kMostRows] = {};
  int count = 0;
  for (int i = 0; i < n; ++i) {
    const int g = rows_->group_of(rows[i]);
    if (!there[g]) groups[count++] = g;
    there[g] = true;
  }
  return count;
}

/// A strip is four points, half of a group of eight.
template <class T>
void BlockBoard<T>::points_of(const int* groups, int n, int* strips, int& n_strips, int* eights,
                              int& n_eights) const noexcept BDSM_NONBLOCKING {
  bool read[kMostStrips] = {};
  for (int k = 0; k < n; ++k) {
    const RowGroup& group = rows_->groups()[at(groups[k])];
    for (int i = 0; i < group.rows; ++i)
      for (const int p : rows_->reads(group.row[i]).point) read[p / kStrip] = true;
  }
  n_strips = n_eights = 0;
  for (int s = 0; s < strips_; s += 2) {
    if (read[s]) strips[n_strips++] = s;
    if (read[s + 1]) strips[n_strips++] = s + 1;
    if (read[s] || read[s + 1]) eights[n_eights++] = s / 2;
  }
}

/// The next look is the first one: it takes all that the strings push.
template <class T>
void BlockBoard<T>::ask(const int* rows, int n) noexcept BDSM_NONBLOCKING {
  n_asked_ = groups_of(rows, n, asked_.data());
  n_asked_units_ = side_by_side(asked_.data(), n_asked_, asked_unit_);
  points_of(asked_.data(), n_asked_, out_strips_, n_out_strips_, out_eights_, n_out_eights_);
  first_look_ = true;
}

/// Notes which rows pull more, and which groups and points that concerns; the threads do the rest.
template <class T>
void BlockBoard<T>::more_pull(const int* rows, int n, const double* dr) noexcept BDSM_NONBLOCKING {
  std::fill(where_.begin(), where_.end(), -1);
  std::fill(in_changed_.begin(), in_changed_.end(), false);
  for (int i = 0; i < n; ++i) where_[at(rows[i])] = i;
  n_changed_ = groups_of(rows, n, changed_.data());
  for (int k = 0; k < n_changed_; ++k) {
    const RowGroup& group = rows_->groups()[at(changed_[at(k)])];
    for (int i = 0; i < group.rows; ++i) in_changed_[at(group.row[i])] = true;
  }
  n_changed_units_ = side_by_side(changed_.data(), n_changed_, changed_unit_);
  points_of(changed_.data(), n_changed_, in_strips_, n_in_strips_, in_eights_, n_in_eights_);
  more_pull_ = dr;
  first_look_ = false;
}

/// q * dr, for the points and for the groups themselves: pulls without a move.
template <class T>
template <int N>
void BlockBoard<T>::pull_more(const Abreast& unit) noexcept BDSM_NONBLOCKING {
  Answers<N> by;
  answers<N>(unit, by);
  alignas(kCacheLine) Lanes<N> pull, move = {};
  for (int i = 0; i < N; ++i) {
    const double* dr[kAbreast];
    for (int k = 0; k < kAbreast; ++k) {
      const int there = where_[at(rows_->groups()[at(unit.group[k])].row[i])];
      dr[k] = there >= 0 ? more_pull_ + at(there) * at(kBlock) : kNothing;
    }
    lay_in<N>(dr, i, pull);
  }
  solve_forward<N>(by, spring_in_time_, pull, move);
  for (int i = 0; i < N; ++i)
    for (int k = 0; k < unit.count; ++k) {
      const std::size_t first = at(rows_->groups()[at(unit.group[k])].row[i] * kBlock);
      double *const seen = more_seen_.data() + first, *const y = y_.data() + first;
      double* const held = held_.data() + first;
      for (int m = 0; m < kBlock; ++m) {
        seen[m] = pull[m][i][k];
        y[m] += pull[m][i][k];
        held[m] += move[m][i][k];
      }
    }
}

/// The transform of what is pulled more. It is added to the pushes of all rows too, for the last solve takes
/// those.
template <class T>
void BlockBoard<T>::spectra_some(int group) noexcept BDSM_NONBLOCKING {
  alignas(kCacheLine) double at_points[kGroup * kBlock] = {};
  for (int p = 0; p < kGroup; ++p)
    for (const PointRow& r : rows_->readers(group * kGroup + p)) {
      if (!in_changed_[at(r.row)]) continue;
      const double* const seen = more_seen_.data() + at(r.row * kBlock);
      for (int m = 0; m < kBlock; ++m) at_points[p * kBlock + m] += r.weight * seen[m];
    }
  double* const more = spectrum_of(more_, group);
  double* const push = spectrum_of(push_, group);
  to_spectrum(at_points, more);
  for (int i = 0; i < kBins * 2 * kGroup; ++i) push[i] += more[i];
}

// ===========================================================================================================
// The end of a block
// ===========================================================================================================

/// The forces at eight points, as patterns in time for the modes and for the spring; and the references that
/// hold from the next block on.
template <class T>
void BlockBoard<T>::gather(int first) noexcept BDSM_NONBLOCKING {
  alignas(kCacheLine) double force[kGroup * kBlock] = {};
  for (int p = 0; p < kGroup; ++p) {
    double steady = 0.0, swinging = 0.0;
    for (const PointRow& r : rows_->readers(first + p)) {
      const double* const g = g_.data() + at(r.row * kBlock);
      for (int m = 0; m < kBlock; ++m) force[p * kBlock + m] += r.weight * g[m];
      steady += r.weight * next_steady_[at(r.row)];
      swinging += r.weight * next_swinging_[at(r.row)];
    }
    point_steady_[at(first + p)] = steady;
    point_swinging_[at(first + p)] = swinging;
  }
  alignas(kCacheLine) T signal[kGroup * kBlock];
  for (int i = 0; i < kGroup * kBlock; ++i) signal[i] = static_cast<T>(force[i]);
  multiply(kGroup, wide_, kBlock, signal, kBlock, time_in_.data(), wide_,
           point_in_.data() + at(first * wide_), wide_);
  multiply(kGroup, 2, kBlock, force, kBlock, spring_time_in_[0], 2, spring_in_.data() + at(first * 2), 2);
}

// ===========================================================================================================
// The books
// ===========================================================================================================

/// Half of |x|^2 over all modes, x being the state that a mode of the plain board would have: what is
/// carried, and where the references hold it, (steady / Omega, -T/2 swinging) for a mode that feels them
/// by 1. And what the resistances hold.
///
/// A resistance R gives way as long as a force is new: by T R g in a sample, g being what the references
/// leave of the force. Once the force has become a reference this is over, and the points stand 32 T R s
/// farther on than the modes alone would have them (s: the steady reference). So it is a spring: a force
/// that goes slowly gets its work back, one that goes at once loses it. In a block the resistance is given
/// T R sum((references + g) g). The mean of g is what s changes by, its swinging part is what the swinging
/// reference w changes by, and neither meets the other or the rest of g in the sum. So this is
///
///     half of 32 T R (s^2 + w^2), after the block less before it,
///     + half of 32 T R (the change of s, squared, and that of w) + T R (the rest of g, squared),
///
/// where the first line is what it holds, and the second what is lost, which is never negative.
template <class T>
double BlockBoard<T>::energy() const noexcept BDSM_NONBLOCKING {
  if (!ready()) return 0.0;
  const double back = -0.5 * sample_s_, held = 0.5 * kBlock * sample_s_;
  double all = 0.0;
  // 1. The modes: the references as patterns of their band, and then as each mode feels them.
  for (const Narrow& n : narrow_) {
    const Band& band = bands_[at(n.band)];
    double steady[LoopTable::kMostPoints] = {}, swinging[LoopTable::kMostPoints] = {};
    for (int q = 0; q < band.patterns; ++q)
      for (int p = 0; p < points_; ++p) {
        const double weight = static_cast<double>(band.points[at(p * band.patterns + q)]);
        steady[q] += weight * point_steady_[at(p)];
        swinging[q] += weight * point_swinging_[at(p)];
      }
    for (int i = 0; i < n.modes; ++i) {
      const int panel = i / n.lanes, lane = i % n.lanes;
      double of_steady = 0.0, of_swinging = 0.0;
      for (int q = 0; q < band.patterns; ++q) {
        const double weight = static_cast<double>(n.weight[at((panel * band.patterns + q) * n.lanes + lane)]);
        of_steady += weight * steady[q];
        of_swinging += weight * swinging[q];
      }
      const double x = n.state[at(panel * 2 * n.lanes + lane)] + of_steady * n.period[at(i)];
      const double v = n.state[at((panel * 2 + 1) * n.lanes + lane)] + of_swinging * back;
      all += 0.5 * (x * x + v * v);
    }
  }
  // 2. The spring's modes: x' L x / 2 with the points' states x.
  for (int s = 0; s < 2; ++s) {
    double x[LoopTable::kMostPoints];
    for (int p = 0; p < points_; ++p)
      x[p] = spring_state_[at(2 * p + s)] +
             (s == 0 ? point_steady_[at(p)] * spring_period_s_ : point_swinging_[at(p)] * back);
    for (int p = 0; p < points_; ++p)
      for (int q = 0; q < points_; ++q)
        all += 0.5 * x[p] * static_cast<double>(spring_points_[at(p * points_ + q)]) * x[q];
  }
  // 3. The resistances of the modes and the points, all in one matrix.
  for (int p = 0; p < points_; ++p)
    for (int q = 0; q < points_; ++q)
      all += held * resistance_[at(p * points_ + q)] *
             (point_steady_[at(p)] * point_steady_[at(q)] + point_swinging_[at(p)] * point_swinging_[at(q)]);
  // 4. The rows' own springs, group by group, and the resistance that each has.
  for (const RowGroup& group : rows_->groups())
    for (int s = 0; s < 2; ++s) {
      double x[LoopTable::kUnison] = {};
      for (int i = 0; i < group.rows; ++i) {
        const std::size_t row = at(group.row[i]);
        x[i] =
            own_state_[2 * row + at(s)] + (s == 0 ? steady_[row] * spring_period_s_ : swinging_[row] * back);
      }
      const std::span<const double> of = s == 0 ? steady_ : swinging_;
      for (int i = 0; i < group.rows; ++i)
        for (int j = 0; j < group.rows; ++j)
          all += group.give[i][j] * (0.5 * x[i] * x[j] +
                                     held * spring_resistance_ * of[at(group.row[i])] * of[at(group.row[j])]);
    }
  return all;
}

template class BlockBoard<double>;
template class BlockBoard<float>;

}  // namespace bdsm
