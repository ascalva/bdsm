#pragma once
// -- Resonators / OwnPartials: a string under a resting damper, kept by partials of its own ----------------
// OBJECT:    the partials that a string has together with the felt that rests on it: found from the free
//            string's (OwnPartials), with the change of coordinates between the two, both ways; and such a
//            string in blocks of B samples (BlockOwnString).
// INVARIANT: the same step as the engine's own string under its dashpot, exactly in exact arithmetic: the
//            felt pulls as hard as ever, only the coordinates are others; as many own partials as free ones,
//            none missing and none twice, or build() refuses; every number is worked out with 32 digits and
//            rounded once; the same bits at every vector width; the audio-path functions never allocate,
//            lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_own_partials.cpp (every damped string of the piano, from a hundredth to ten times
//            its damper's strength, against the step in 32 digits; felts that do not touch some partials; to
//            and fro a hundred times; the engine's rounding error as the measure; the same bits at width 1;
//            the bound on the energy; refusals); structural (build() compares the sum and the product of what
//            it found with what the string says they are, and adds the motions up to the whole string).
// SEE:       ADR-0017 3.4, A.2 and question 2 (why, and what it costs); junctions/block_damper.hpp (the same
//            string by the free string's partials, for a damper that moves); block_kernels.hpp (the loops,
//            which are a free string's); block_partials.hpp (the free partials' state); cb_string.hpp ("The
//            dashpot", "A pair").
//
// The idea. A felt that rests on a string pulls at all its partials at once, and so ties them together:
// block_damper.hpp has to find the pulls of a whole block before any partial can move. But a string with a
// felt on it is still a thing that rings by itself when it is left alone. So it has partials, only others
// than the free string has: a little off in pitch, and dying within a fraction of a second. If the string is
// kept by those, there is no damper left to compute. Each of them goes its own way, and costs what a partial
// of a free string costs. Nothing is left out by that. The felt still pulls at every partial of the free
// string; the motion is the same, written down by other numbers.
//
// The equations. Partial n of the free string has the mass m_n, the stiffness k_n and the loss r_n [kg/s].
// The felt touches the string at one point or two; w_pn is the weight of partial n at point p. With c the
// felt's strength [kg/s] and e_p its pull,
//
//   m_n q_n'' + r_n q_n' + k_n q_n = sum_p w_pn e_p,      e_p = -c sum_n w_pn q_n'
//
// The engine takes them in small steps of 2 h seconds (ADR-0001 2.1). Such a step turns a motion that goes
// like e^(s t) into one that goes by the factor z = (1 + h s) / (1 - h s) a step, and leaves its shape as it
// is. So the own partials of the step are those of the equations, and they can be looked for in s, where they
// lie as far apart as the string's partials do in frequency.
//
// What an own partial is. Put q_n = u_n e^(s t) into the equations, with Q_n(s) = m_n s^2 + r_n s + k_n. Then
// u_n = sum_p w_pn e_p / Q_n(s), and what is left of the felt is one equation for each of its points,
//
//   B(s) e = 0,      B(s) = 1/c + s sum_n w_n w_n' / Q_n(s)                a 2 x 2 matrix for two points
//
// It has a solution where det B(s) = 0. These s come in pairs: two conjugate numbers for a partial that
// swings, two real ones for one that is damped too strongly to swing and only creeps back. (Under the piano's
// own dampers there is none of those. The first turn up under a felt half as strong again, and under one four
// times as strong some strings have two or three.) Either way a pair is the two roots of s^2 - sigma s + pi
// with real sigma and pi.
//
// Finding them all (own_partials.cpp). With the poles multiplied away, det B(s) is a polynomial P(s) of
// degree 2 N whose roots are just these N pairs. They are improved all together, starting from the free
// string's own. If all pairs but one were right already, then P(s) over the quadratics of the others would be
// that one's quadratic, and its values at the two roots of the present guess would say by how much sigma and
// pi are off:
//
//   phi_k(s) = P(s) / prod_{l != k} (s^2 - sigma_l s + pi_l),    phi_k(r) = (sigma_k - sigma) r - (pi_k - pi)
//
// (Durand and Kerner's method, with quadratics in place of single roots.) Under the piano's dampers this
// takes 4 to 11 rounds in double and then two with 32 digits. Under a felt some times as strong it may not
// settle; then it goes by way of half the strength. At the end the sum and the product of all roots are held
// against what the equations say they are, which no missing root and no double one would pass. One thing the
// search cannot know: which two of four real roots belong together, because any two make a quadratic. The
// next paragraph says how they are told apart. And if the felt lies in a node of some partial, w_n = 0, it
// does not touch that one at all: then the free partial is an own one as it stands, and takes no part in the
// search.
//
// Place and speed again. The state of the free partials, x = (q, v), is a sum over the own ones. Each has a
// plane of its own in which its part of the state moves, spanned by two vectors, and any two will do. One
// choice is special. A felt acts on partial n through partial l as it acts on l through n. Therefore the form
//
//   J(x, x') = sum_n (k_n q_n q'_n - m_n v_n v'_n)      for x' = x twice the potential less the kinetic
//   energy
//
// is zero between the planes of any two own partials. So the vectors of each plane can be chosen such that
// J(U_1, U_1) = 1, J(U_2, U_2) = -1 and J(U_1, U_2) = 0: the first counts like a place, the second like a
// speed. (So a plane needs both kinds. Of two creeping motions that make one, J is positive for the one that
// a stiffness holds back and negative for the one that a mass does, and by that the real roots are paired.)
// Then an own partial looks like any other partial, and the way back needs no inverse of a matrix:
//
//   x = sum_k (U_k1 y_k1 + U_k2 y_k2),         y_k1 = J(U_k1, x),   y_k2 = -J(U_k2, x)
//
// One table of 4 N^2 numbers serves both ways. And it tells whether all is there: put the second line into
// the first, and every state must come out as it went in. build() asks that of each free partial's place and
// speed.
//
// Energy. Own partials share it, unlike free ones: what two of them hold together is more or less than what
// each would hold by itself. Who wants to know a string's energy takes its state to the free partials first.
// But often the question is only whether a string is as good as still, and a bound is enough. Two vectors
// share at most what the larger of them allows, so
//
//   energy of sum_k U_k y_k  <=  sum_k most_k (y_k1^2 + y_k2^2) / 2
//
// with a number per own partial that build() works out: 1 if it goes its own way, 15 at most for the lowest
// strings of the piano. The own partials that ring on longest are those that the felt hardly touches, and
// they are the ones that share the least: half a second after a blow the bound is one to four times the
// energy, for a whole piano that dies away 1.5 times. And it costs a sum over the partials.
//
// The sums of a change of coordinates. Own partial k is for the most part free partial k; it has less of the
// neighbours, and hardly anything of those far away. If the 2 N parts of a number were added up as they lie
// in memory, the sum would be rounded 2 N times at its full size: 6.6 units of rounding (1.1e-16) for a
// change to and fro. So each sum begins at both ends, goes towards the partial itself and takes that last.
// And that last part is taken with 32 digits. The rounding of a number in a table is the same every time: it
// does not average out but adds up, and a string that changed a hundred times in a tenth of a second would
// end 2.3 times as far from the exact step as the engine's string. As it is, a change to and fro costs 0.9
// units, and the hundred leave the string at 0.4 of the engine's distance.
//
// The end moves on. The free partials are counted from the string's end, which goes with the bridge. While
// the end keeps a steady speed v_b the felt goes on pulling, and the string settles into a small bend xi v_b.
// The own partials are counted from that one: x = xi v_b + sum_k U_k y_k. So in a sample in which the row's
// speed changes by d
//
//   y+ = A y + b d           A = (the small step in the plane)^K;  b: what the move leaves in y, less xi's
//   part push = g y + D f         on the row [N]; f: its speed at the sample's start;  D: the drag, the
//   steady pull
//
// which is a free partial's sample (block_tables.hpp) and one number more for the whole string. Its answer to
// a move of the row has the drag in it from the next sample on.
//
// How exact. A rounding in y is as large in x as the vectors U are long, and here lies what limits the
// method: where two own partials nearly coincide the vectors grow. Under the piano's dampers the longest is
// 1.9 (a factor of 3.8 in the energy), and most hardly differ from 1; under felts up to fifty times as strong
// the factor was 23 at most. build() refuses a string for which it passes 100, and such a string stays with
// block_damper.hpp.
//
// What it costs. A partial takes what one of a free string takes, whatever the small steps and the points of
// the felt: a third to a quarter of the work under a damper that is computed. The table takes 32 N^2 bytes,
// 80 kB for fifty partials and 320 for a hundred, and strings with the same numbers share it (the two
// directions of motion of every string of the piano do: same()). A change of coordinates reads it once: 3 to
// 4 us a string of the piano in the mean, and next to nothing for one at rest. Making it takes 3 ms a
// string, and up to 10.
//
// Not here: a felt that moves (block_damper.hpp: a string changes over when its damper comes to rest, and
// back when it lifts); hammers; which strings share a table, and when a string changes over; the bridge.

#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/la/dd.hpp"
#include "bdsm/resonators/block_kernels.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_touch.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// OwnPartials
// ===========================================================================================================

/// One own partial as a sample sees it, for a string whose end moves with its row (w = 1): the overview's A,
/// b and g in the coordinates (y_1, y_2), with 32 digits. BlockOwnString makes its table from them. Plan
/// time.
struct OwnPartial {
  la::Dd2x2 map;  ///< A
  la::Dd by_q;    ///< b_1, per m/s of the end's move
  la::Dd by_v;    ///< b_2
  la::Dd push_q;  ///< g_1 [N]
  la::Dd push_v;  ///< g_2 [N]
};

/// The partials that a string has together with a damper of one strength, and the way between them and the
/// free string's: the overview at the top of this file.
///
/// Life cycle: init from an arena; build from the string's numbers (a TouchSource whose places are the felt's
/// points) and the felt's strength. Then any number of BlockOwnStrings may use it, all with these numbers,
/// from any thread. It owns no memory: its columns are views of the arena, which must outlive it.
class OwnPartials {
 public:
  /// By how much a rounding may grow in the change of coordinates (the overview's "How exact").
  static constexpr double kMostGrowth = 100.0;

  /// An uninitialized object (partials() 0) until init.
  OwnPartials() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  OwnPartials(const OwnPartials&) = delete;
  OwnPartials& operator=(const OwnPartials&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials; 0 for none.
  static std::size_t required_bytes(int partials) noexcept {
    if (partials < 1) return 0;
    const std::size_t rows = rows_for(partials);
    return Arena::bytes_for<double>(4 * rows * static_cast<std::size_t>(partials)) +
           4 * Arena::bytes_for<double>(rows) + Arena::bytes_for<double>(static_cast<std::size_t>(partials)) +
           Arena::bytes_for<Same>(static_cast<std::size_t>(partials)) +
           Arena::bytes_for<OwnPartial>(static_cast<std::size_t>(partials));
  }
  /// The numbers of 32 digits that build() needs to work with, for a string of `partials` partials.
  static std::size_t scratch(int partials) noexcept {
    return partials < 1 ? 0 : kScratchRows * static_cast<std::size_t>(partials);
  }
  /// Carves the columns from the arena. invalid_argument for partials < 1 (the arena untouched),
  /// out_of_memory if they do not fit; after a failure the object is uninitialized. Plan time.
  Status init(Arena& arena, int partials) noexcept {
    partials_ = 0;
    built_ = false;
    if (partials < 1) return Status::invalid_argument;
    const std::size_t rows = rows_for(partials);
    planes_ = arena.alloc<double>(4 * rows * static_cast<std::size_t>(partials));
    for (std::span<double>* column : {&stiffness_, &mass_, &bend_q_, &bend_v_})
      *column = arena.alloc<double>(rows);
    most_ = arena.alloc<double>(static_cast<std::size_t>(partials));
    same_ = arena.alloc<Same>(static_cast<std::size_t>(partials));
    own_ = arena.alloc<OwnPartial>(static_cast<std::size_t>(partials));
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    return Status::ok;
  }

  /// Whether two strings are the same to the last bit, but for the share that each takes of its row's speed:
  /// then they have the same own partials under the same felt, and one OwnPartials serves both. O(partials).
  /// Plan time.
  [[nodiscard]] static bool same(const TouchSource& a, const TouchSource& b) noexcept;
  /// Finds the own partials of the string whose numbers are `string` (its places are the felt's one or two
  /// points, in kMaxTouchSteps small steps a sample at most) under a felt of strength c > 0 [kg/s].
  ///
  /// invalid_argument for a source or a strength out of range, or too little scratch (scratch() numbers);
  /// unstable if they could not all be found, or if a rounding would grow by more than kMostGrowth: the
  /// string then has to stay with its damper's kernels. built() says which. Plan time, O(partials^2): some 3
  /// ms a string.
  Status build(const TouchSource& string, double c, std::span<la::Dd> scratch) noexcept;

  // ---------------------------------------------------------------------------------------------------------
  // The change of coordinates: the audio path, at a block's edge
  // ---------------------------------------------------------------------------------------------------------

  /// The own partials' state y of the string whose free partials' state is that of `from`, its end moving at
  /// v_b [m/s]: put(k, y_k1, y_k2) is called once for every own partial k. sums: 8 partials() doubles to work
  /// with. O(partials^2).
  ///
  /// Width: the most lanes at once; the bits do not depend on it.
  template <int Width = kSumLanes, class Put>
  void to_own(const BlockPartials& from, double v_b, double* sums, Put&& put) const noexcept BDSM_NONBLOCKING;
  /// The free partials' state of the string whose own partials' state is y = (place(k), speed(k)), its end
  /// moving at v_b [m/s], into `to`. O(partials^2).
  template <int Width = kSumLanes, class Place, class Speed>
  void to_free(Place&& place, Speed&& speed, double v_b, BlockPartials& to) const noexcept BDSM_NONBLOCKING;

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// The number of partials, own or free (0 until init).
  [[nodiscard]] int partials() const noexcept BDSM_NONBLOCKING { return partials_; }
  /// The last build() has found them all.
  [[nodiscard]] bool built() const noexcept BDSM_NONBLOCKING { return built_; }
  /// The felt's strength [kg/s] for which they were found.
  [[nodiscard]] double strength() const noexcept BDSM_NONBLOCKING { return strength_; }
  /// Own partial k, the slowest first.
  [[nodiscard]] const OwnPartial& own(int k) const noexcept { return own_[static_cast<std::size_t>(k)]; }
  /// D, the push on the row per speed of the row [N s/m], for a string whose end moves with it (w = 1).
  [[nodiscard]] la::Dd drag() const noexcept { return drag_; }
  /// By how much a rounding of the state may grow, in energy, on the way from one set of partials to the
  /// other.
  [[nodiscard]] double growth() const noexcept { return growth_; }
  /// most_k of the overview's "Energy": own partial k counts at most so much times (y_k1^2 + y_k2^2) / 2 in
  /// the string's energy, whatever the others do.
  [[nodiscard]] double most(int k) const noexcept BDSM_NONBLOCKING {
    return most_[static_cast<std::size_t>(k)];
  }
  /// What the settled bend xi holds [J] when the end moves at 1 m/s.
  [[nodiscard]] double bend_energy() const noexcept BDSM_NONBLOCKING { return bend_energy_; }
  /// The rounds that the last build() took in double, all strengths on the way together.
  [[nodiscard]] int rounds() const noexcept { return rounds_; }

 private:
  /// Rows of partials() numbers in build()'s scratch.
  static constexpr std::size_t kScratchRows = 24;

  /// The last and largest part of a sum, a x + b y, with the two numbers to 32 digits.
  struct Last {
    double a = 0.0, b = 0.0;          ///< the numbers, rounded
    double a_low = 0.0, b_low = 0.0;  ///< and what the rounding has left of them
    /// The whole sum: a x + b y + rest.
    double operator()(double x, double y, double rest) const noexcept BDSM_NONBLOCKING {
      return fmadd(a, x, fmadd(b, y, fmadd(a_low, x, fmadd(b_low, y, rest))));
    }
  };
  /// What own partial n and free partial n have of each other: the last part of their sums (the overview's
  /// "The sums of a change of coordinates").
  struct Same {
    std::array<Last, 2> to_free;  ///< q_n from (y_1, y_2), and v_n from (y_2, y_1)
    std::array<Last, 2> to_own;   ///< y_1 from (q_n, -v_n), and y_2 from (v_n, -q_n), both from the bend on
  };
  /// Fills most_ from the finished planes and mass_. sums: two rows of build()'s scratch.
  void weigh_planes(std::array<std::span<la::Dd>, 2> sums) noexcept;
  /// The free partials in chunks of kBlockLanes, the last one filled up.
  static constexpr std::size_t rows_for(int partials) noexcept {
    return static_cast<std::size_t>((partials + kBlockLanes - 1) / kBlockLanes * kBlockLanes);
  }
  /// Where the numbers of own partial k for the free partials of chunk c begin: 8 doubles each of U_k1's
  /// places, U_k2's places, U_k1's speeds, U_k2's speeds.
  [[nodiscard]] std::size_t cell(int c, int k) const noexcept BDSM_NONBLOCKING {
    return 4 * static_cast<std::size_t>(kBlockLanes) *
           (static_cast<std::size_t>(c) * static_cast<std::size_t>(partials_) + static_cast<std::size_t>(k));
  }

  std::span<double> planes_;     ///< U: chunk after chunk of the free partials, in each all own ones (cell)
  std::span<Same> same_;         ///< U between own and free partial n, by n; it is 0 in planes_
  std::span<double> stiffness_;  ///< k_n [N/m]
  std::span<double> mass_;       ///< m_n as the small step has it [kg]
  std::span<double> bend_q_;     ///< xi, the places per speed of the end [s]
  std::span<double> bend_v_;     ///< and the speeds
  std::span<double> most_;       ///< most(), by own partials
  std::span<OwnPartial> own_;    ///< by rising angle per sample
  la::Dd drag_;                  ///< drag()
  double bend_energy_ = 0.0;     ///< bend_energy()
  double strength_ = 0.0;        ///< strength()
  double growth_ = 0.0;          ///< growth()
  int partials_ = 0;             ///< partials()
  int rounds_ = 0;               ///< rounds()
  bool built_ = false;           ///< built()
};

// -- The change of coordinates ------------------------------------------------------------------------------
// The overview's "The sums of a change of coordinates": far partials first, the partial itself last.

/// Declared above. The table is read twice over, half of it each time: upwards for what the free partials
/// below an own one say to it, downwards for those above.
template <int Width, class Put>
void OwnPartials::to_own(const BlockPartials& from, double v_b, double* BDSM_RESTRICT sums,
                         Put&& put) const noexcept BDSM_NONBLOCKING {
  // Sums over the free partials are kept in kSumLanes lanes, the even partials in one and the odd ones in the
  // other. Own partial k has two chains of them, for the free partials below its own chunk and for those
  // above.
  constexpr int W = Width < kSumLanes ? Width : kSumLanes, L = kBlockLanes;
  using V = simd::vec<double, W>;
  const int N = partials_, chunks = (N + L - 1) / L;
  double* const below = sums;
  double* const above = sums + 2 * kSumLanes * N;
  for (int i = 0; i < 4 * kSumLanes * N; ++i) sums[i] = 0.0;

  // The state of a chunk of free partials from the settled bend on; and as J counts it, k q and -m v, with
  // the negatives of both. (0 in the places beyond the last partial.)
  alignas(kCacheLine) double x_q[L], x_v[L], q[L], v[L], less_q[L], less_v[L];
  const auto read = [&](int c) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < L; ++i) {
      const int n = c * L + i;
      const auto at = static_cast<std::size_t>(n);
      x_q[i] = n < N ? fmadd(-bend_q_[at], v_b, from.position(n)) : 0.0;
      x_v[i] = n < N ? fmadd(-bend_v_[at], v_b, from.velocity(n)) : 0.0;
      q[i] = n < N ? stiffness_[at] * x_q[i] : 0.0, v[i] = n < N ? mass_[at] * x_v[i] : 0.0;
      less_q[i] = -q[i], less_v[i] = -v[i];
    }
  };
  // Adds that chunk's part of J(U_k1, x) and -J(U_k2, x) to the sums of the own partials first <= k < last.
  const auto add = [&](int c, int first, int last, double* BDSM_RESTRICT s) noexcept BDSM_NONBLOCKING {
    const double* BDSM_RESTRICT u = planes_.data() + cell(c, first);
    for (int k = first; k < last; ++k, u += 4 * L, s += 2 * kSumLanes) BDSM_SIMD_UNROLL
    for (int j = 0; j < kSumLanes; j += W) {
      V one = V::load(s + j), two = V::load(s + kSumLanes + j);
      BDSM_SIMD_UNROLL
      for (int i = j; i < L; i += kSumLanes) {
        one = simd::fmadd(V::load(u + i), V::load(q + i),
                          simd::fmadd(V::load(u + 2 * L + i), V::load(less_v + i), one));
        two = simd::fmadd(V::load(u + L + i), V::load(less_q + i),
                          simd::fmadd(V::load(u + 3 * L + i), V::load(v + i), two));
      }
      simd::store(s + j, one), simd::store(s + kSumLanes + j, two);
    }
  };

  // 1. From the lowest free partials up, for the own partials above them.
  for (int c = 0; c + 1 < chunks; ++c) {
    read(c);
    add(c, (c + 1) * L, N, below + 2 * kSumLanes * (c + 1) * L);
  }
  // 2. From the highest down. When a chunk's turn comes, its own partials have heard all others: they take
  //    the chunk itself, and of that at last the free partial of their own number.
  for (int c = chunks - 1; c >= 0; --c) {
    read(c);
    const int first = c * L, last = first + L < N ? first + L : N;
    double* const s = below + 2 * kSumLanes * first;
    for (int i = 0; i < 2 * kSumLanes * (last - first); ++i) s[i] += above[2 * kSumLanes * first + i];
    add(c, first, last, s);
    for (int k = first; k < last; ++k) {
      const double* const x = below + 2 * kSumLanes * k;
      const Same& own = same_[static_cast<std::size_t>(k)];
      const double here = x_q[k - first], there = x_v[k - first];
      put(k, own.to_own[0](here, -there, x[0] + x[1]), own.to_own[1](there, -here, x[2] + x[3]));
    }
    add(c, 0, first, above);
  }
}

/// Declared above: eight free partials at a time, each chunk of the table read once.
template <int Width, class Place, class Speed>
void OwnPartials::to_free(Place&& place, Speed&& speed, double v_b,
                          BlockPartials& to) const noexcept BDSM_NONBLOCKING {
  constexpr int L = kBlockLanes,
                W = Width < simd::chunk_width<double, L>() ? Width : simd::chunk_width<double, L>();
  constexpr int J = L / W;
  using V = simd::vec<double, W>;
  const int N = partials_;
  for (int c = 0; c * L < N; ++c) {
    // Every free partial of the chunk is a sum over all own ones, on top of the settled bend, in two chains:
    // q and v from below and more_q and more_v from above.
    const double* BDSM_RESTRICT const u = planes_.data() + cell(c, 0);
    const auto add = [&](int k, V* BDSM_RESTRICT q, V* BDSM_RESTRICT v) noexcept BDSM_NONBLOCKING {
      const V one = V::broadcast(place(k)), two = V::broadcast(speed(k));
      const double* BDSM_RESTRICT const p = u + 4 * L * k;
      BDSM_SIMD_UNROLL
      for (int j = 0; j < J; ++j) {
        q[j] = simd::fmadd(V::load(p + j * W), one, simd::fmadd(V::load(p + L + j * W), two, q[j]));
        v[j] =
            simd::fmadd(V::load(p + 2 * L + j * W), one, simd::fmadd(V::load(p + 3 * L + j * W), two, v[j]));
      }
    };
    const int first = c * L, last = first + L < N ? first + L : N;
    V q[J], v[J], more_q[J], more_v[J];
    const V by = V::broadcast(v_b);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) {
      q[j] = v[j] = V::zero();
      more_q[j] = simd::mul(V::load(bend_q_.data() + first + j * W), by);
      more_v[j] = simd::mul(V::load(bend_v_.data() + first + j * W), by);
    }
    for (int k = 0; k < first; ++k) add(k, q, v);
    for (int k = N - 1; k >= last; --k) add(k, more_q, more_v);
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) q[j] = simd::add(q[j], more_q[j]), v[j] = simd::add(v[j], more_v[j]);
    for (int k = first; k < last; ++k) add(k, q, v);
    alignas(kCacheLine) double out_q[L], out_v[L];
    BDSM_SIMD_UNROLL
    for (int j = 0; j < J; ++j) simd::store(out_q + j * W, q[j]), simd::store(out_v + j * W, v[j]);
    // Last the own partial of the same number.
    for (int n = first; n < last; ++n) {
      const Same& own = same_[static_cast<std::size_t>(n)];
      const double one = place(n), two = speed(n);
      to.set_state(n, own.to_free[0](one, two, out_q[n - first]), own.to_free[1](two, one, out_v[n - first]));
    }
  }
  to.still_the_rest();
}

// ===========================================================================================================
// BlockOwnString
// ===========================================================================================================

/// Fills a block table (block_kernels.hpp) with the own partials of `shape` for a string that takes the share
/// w of its row's speed, and `answers` with the string's answers to the row's moves, h(0) = 0 .. h(B - 1),
/// the drag in them. Returns how many of the chunks go by differences. Plan time; allocates nothing.
template <int B>
int make_own_table(const OwnPartials& shape, double w, std::span<double> table,
                   std::span<double, B> answers) noexcept;

/// One string polarization under a resting damper in blocks of B samples, by the string's own partials: the
/// overview at the top of this file. It answers to the calls of a BlockDampedString.
///
/// Life cycle: init from an arena; build from its OwnPartials; take() the state from the string's other table
/// when the damper has come to rest; per block head, (the bridge), tail; give() the state back at a block's
/// edge before the damper moves. It owns no memory, and its OwnPartials must outlive it. One thread at a
/// time.
template <int B>
class BlockOwnString {
 public:
  /// The samples in a block.
  static constexpr int kBlock = B;

  /// An uninitialized string (partials() 0) until init.
  BlockOwnString() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  BlockOwnString(const BlockOwnString&) = delete;
  BlockOwnString& operator=(const BlockOwnString&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials; 0 for none.
  static std::size_t required_bytes(int partials) noexcept {
    return partials < 1 ? 0
                        : Arena::bytes_for<double>(chunks_for(partials) * kBlockChunk) +
                              Arena::bytes_for<double>(8 * static_cast<std::size_t>(partials));
  }
  /// Carves the table from the arena, at rest and every coefficient zero. invalid_argument for partials < 1
  /// (the arena untouched), out_of_memory if it does not fit; after a failure the string is uninitialized.
  /// Plan time.
  Status init(Arena& arena, int partials) noexcept {
    partials_ = chunks_ = slow_ = 0;
    shape_ = nullptr;
    if (partials < 1) return Status::invalid_argument;
    table_ = arena.alloc<double>(chunks_for(partials) * kBlockChunk);
    sums_ = arena.alloc<double>(8 * static_cast<std::size_t>(partials));
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    chunks_ = static_cast<int>(chunks_for(partials));
    answers_ = {};
    return Status::ok;
  }
  /// Makes the table from `shape`, for a string that takes the share `weight` of its row's speed. The state
  /// is left alone. invalid_argument, changing nothing, unless the shape is built() and has partials()
  /// partials and the weight is finite. Plan time.
  Status build(const OwnPartials& shape, double weight) noexcept {
    if (partials_ == 0 || !shape.built() || shape.partials() != partials_ || !std::isfinite(weight))
      return Status::invalid_argument;
    slow_ = make_own_table<B>(shape, weight, table_, std::span<double, B>(answers_));
    drag_ = weight * weight * shape.drag().hi;
    weight_ = weight;
    shape_ = &shape;
    return Status::ok;
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path
  // ---------------------------------------------------------------------------------------------------------

  /// Takes the state over from `from`, the same string by its free partials, at a block's edge at which the
  /// row moves at `speed` [m/s]. O(partials^2), but O(partials) where nothing moves: a piano that wakes has
  /// all its strings to change in its first block.
  template <int Width = kSumLanes>
  void take(const BlockPartials& from, double speed) noexcept BDSM_NONBLOCKING {
    if (speed == 0.0 && from.at_rest()) return rest();
    shape_->template to_own<Width>(from, weight_ * speed, sums_.data(),
                                   [this](int k, double q, double v) noexcept BDSM_NONBLOCKING {
                                     *cell(kPlace, k) = q;
                                     *cell(kSpeed, k) = v;
                                   });
    // The places behind the last partial, as BlockPartials::still_the_rest() does.
    for (int k = partials_; k < chunks_ * kBlockLanes; ++k) *cell(kPlace, k) = *cell(kSpeed, k) = 0.0;
  }
  /// Gives the state to `to`, the same string by its free partials: take() undone, at the same price.
  template <int Width = kBlockLanes>
  void give(BlockPartials& to, double speed) const noexcept BDSM_NONBLOCKING {
    if (speed == 0.0 && at_rest()) return to.rest();
    shape_->template to_free<Width>([this](int k) noexcept BDSM_NONBLOCKING { return *cell(kPlace, k); },
                                    [this](int k) noexcept BDSM_NONBLOCKING { return *cell(kSpeed, k); },
                                    weight_ * speed, to);
  }

  /// Opens a block: adds what the string will push on its row in each of the next B samples to pushes [N], if
  /// the row keeps the speed `speed` [m/s] that it has now. The felt's pulls are in it.
  void head(double speed, double* pushes) noexcept BDSM_NONBLOCKING {
    block_head<B>(table_.data(), chunks_, slow_, pushes);
    const double steady = drag_ * speed;
    for (int m = 0; m < B; ++m) pushes[m] += steady;
  }
  /// Closes the block that head() opened: the row's B moves, the changes of its speed [m/s], taken into the
  /// state.
  void tail(const double* moves) noexcept BDSM_NONBLOCKING {
    block_tail<B>(table_.data(), chunks_, slow_, moves);
  }
  /// The string's answers h(r), r = 1 .. B - 1 [N s/m], at index r (index 0 holds 0): what it pushes r
  /// samples after the row's speed has changed by one.
  [[nodiscard]] const std::array<double, B>& answers() const noexcept BDSM_NONBLOCKING { return answers_; }

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// The number of partials (0 until init).
  [[nodiscard]] int partials() const noexcept BDSM_NONBLOCKING { return partials_; }
  /// Every own partial's state is 0: the string is at rest, if its row is. O(1) for one that is not.
  [[nodiscard]] bool at_rest() const noexcept BDSM_NONBLOCKING {
    int k = 0;
    while (k < partials_ && *cell(kPlace, k) == 0.0 && *cell(kSpeed, k) == 0.0) ++k;
    return k == partials_;
  }
  /// The string's energy [J], or a number above it that takes no change of coordinates (the overview's
  /// "Energy"), at a block's edge at which the row moves at `speed` [m/s] and the string's end by itself
  /// holds `end` [J] (BlockPartials::end_energy). NaN for a state that is no number. O(partials).
  ///
  /// The partials' part P is that of the bend and of the own partials together, and of two motions together
  /// the root of the energy is at most the sum of the roots. So it is with the end, whose momentum the
  /// partials share: H <= (sqrt P + sqrt end)^2, because the end weighs more than all that it moves of them.
  [[nodiscard]] double energy_at_most(double end, double speed) const noexcept BDSM_NONBLOCKING {
    double sum = 0.0;
    for (int k = 0; k < partials_; ++k) {
      const double q = *cell(kPlace, k), v = *cell(kSpeed, k);
      sum = fmadd(shape_->most(k), q * q + v * v, sum);
    }
    const double bend = std::fabs(weight_ * speed) * std::sqrt(shape_->bend_energy());
    const double root = std::sqrt(0.5 * sum) + bend + std::sqrt(end);
    return root * root;
  }
  /// What build() was given; nullptr before.
  [[nodiscard]] const OwnPartials* shape() const noexcept BDSM_NONBLOCKING { return shape_; }

 private:
  /// Every place of the table at rest, those behind the last partial too.
  void rest() noexcept BDSM_NONBLOCKING {
    for (int k = 0; k < chunks_ * kBlockLanes; ++k) *cell(kPlace, k) = *cell(kSpeed, k) = 0.0;
  }
  /// The chunks that hold `partials` partials.
  static constexpr std::size_t chunks_for(int partials) noexcept {
    return static_cast<std::size_t>((partials + kBlockLanes - 1) / kBlockLanes);
  }
  /// Where own partial k's number in a column of the table is.
  [[nodiscard]] double* cell(int column, int k) const noexcept BDSM_NONBLOCKING {
    return table_.data() + k / kBlockLanes * kBlockChunk + column * kBlockLanes + k % kBlockLanes;
  }

  std::span<double> table_;             ///< the chunks of columns, the state among them
  std::span<double> sums_;              ///< take()'s to work with
  std::array<double, B> answers_{};     ///< h(r) at r [N s/m]
  const OwnPartials* shape_ = nullptr;  ///< the own partials
  double drag_ = 0.0;                   ///< the push on the row per speed of the row [N s/m]
  double weight_ = 1.0;                 ///< w, the string's share of its row's speed
  int partials_ = 0;                    ///< how many
  int chunks_ = 0;                      ///< of the table
  int slow_ = 0;                        ///< the first of them, by differences
};

}  // namespace bdsm
