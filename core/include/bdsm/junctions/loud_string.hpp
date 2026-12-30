#pragma once
// -- Junctions / LoudString: a string that swings so far that it is stretched, through a block --------------
// OBJECT:    what the stretch of one loud string does in 32 samples: how its own swing lengthens it, how that
//            changes the pull inside it from place to place, and what this pulls on its partials across, on
//            its partials along itself and on its end. It comes out as what the string pulls on the bridge
//            beyond what it would pull without a stretch, and as what its motion becomes beyond that. And
//            what the mean of its stretch does, if the string is not worth so much.
// INVARIANT: all its forces are the slopes of one energy, energy(), which depends on the string's shape
//            alone, so a string that lies still in any shape is neither driven nor braked by them; a string
//            without a swing gets none. What the partials are given and what the bridge is pulled with is one
//            and the same momentum, to rounding. Whatever a pass is given, what it hands on are finite
//            numbers. glide() leaves the string the energy that it has. The same bits on every thread and
//            for vectors of any width. No function on the audio path allocates, locks or calls the system
//            (BDSM_NONBLOCKING).
// ENFORCED:  test: test_loud_string.cpp (its energy against the integral over the string's length; its forces
//            against that energy; a pass against the same string solved with sums written out, with a felt
//            and without; its momentum; which partials take part; a pass that runs away; the mean against
//            passes, in pull and pitch; a stretch that comes and goes; refusals); static: BDSM_NONBLOCKING,
//            by -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0009 (2 to 4: the physics, the exact step, and what of it is heard); loud_key.hpp (which
//            strings are loud, the bridge's answers, and the ledger that keeps the energy from rising);
//            loop_string.hpp (the same string without a stretch); resonators/string_along.hpp (its motion
//            along itself); loop_contract.hpp (moves, pulls, blocks).
//
// A string that is plucked aside is longer than one that lies straight. The steel resists that, so the pull
// inside it rises, and it does so twice in every swing, once on each side. For a quiet note this is nothing.
// But the low strings of a piano are long, and at fortissimo they swing by millimetres. After a blow of 6 m/s
// the pull inside the A0 of a Steinway B rises by 4 % of itself, in the mean over its length, and as it rises
// and falls it pushes the string along itself, against the bridge. That is heard as a growl, as metal: tones
// that belong to no partial of the string but to their sums and differences, strongest where the string has a
// partial along itself.
//
// The shape. Let x run from the far end (0) to the bridge (L). Across, in each of its two directions t, the
// string's slope is
//
//   y_t'(x) = a_t0 + sum_n a_tn cos(n pi x / L),    a_n = n pi q_n / L,   a_0 = u / L
//
// with q_n the partials and u the end's place. Along itself it is displaced by w(x), a straight line to the
// end's place w_L with the partials w_k on it (string_along.hpp). A piece dx has become longer by the share
//
//   w'(x) + p(x),     p = (y_1'^2 + y_2'^2) / 2 = p_0 + sum_k p_k cos(k pi x / L)
//
//   p_0 = 1/2 sum_t [a_t0^2 + 1/2 sum_n a_tn^2]
//   p_k = 1/2 sum_t [sum_{n >= 0} a_tn a_t,n+k + 1/2 sum_{0 < m < k} a_tm a_t,k-m]      (a_t0 twice in it)
//
// The energy. Lengthening costs E A / 2 for a stretch by itself, and T0, the tension, is in the string from
// the start. What is quadratic in the motion belongs to the partials as they are. Beyond them there is, with
// C = E A - T0 and b_k = k pi w_k / L,
//
//   V = C L [p_0^2 / 2 + p_0 w_L / L + 1/2 sum_k p_k (p_k / 2 + b_k)]
//
// All forces follow from it. Inside the string the pull is higher by S(x) = C (p + w'), whose parts are
// S_0 = C (p_0 + w_L / L) and S_k = C (p_k + b_k). Then
//
//   on the partial q_n    -(n pi / L) (L / 4) [2 S_0 a_n + sum_k S_k (a_n+k + a_|n-k|)]
//   on the partial w_k    -(k pi / L) (L / 2) C p_k
//   on the bridge         across  S_0 a_0 + 1/2 sum_k S_k a_k,    along  C p_0      (what the string pulls)
//
// In the code a_0 is written twice as large, and a_-n = a_n. Then every sum over n is one long even row of
// products of neighbours k apart, without exceptions at the end.
//
// Two of these are left out. Only the direction in which the hammer strikes, up and down, makes the pull
// uneven (S_k, p_k for k > 0); across counts for the even part S_0 alone. That is 0.1 dB after one blow. And
// partials take part only up to where they matter: all across below kTopHz and all along below kAlongTopHz,
// and above these as many as the last registers have room for, which cost nothing, but none that is out of
// the kicks' reach (below). A string without partials along of its own has the even part alone.
//
// A block. The stretch is a force that depends on where the string is, so nobody knows its course before the
// string has gone through the block. But between two samples the string is linear, and that is known exactly.
// So the force acts as a kick at every sample's edge: a kick, the exact motion of a sample, the next kick. A
// kick that a sample begins with counts half in it and half in the one before. The pass does this for two
// motions side by side:
//
//   the whole motion     the string as it is: with its kicks, with the moves of its end and, if a hammer is
//                        at it, with the force of its felt. From it come the slopes, and so the kicks
//   the kicks' own       only what the kicks have made, from rest at the block's start. This is what comes on
//                        top of the string that loop_string.hpp or loop_key.hpp takes through the same block,
//                        and is added to it when the block is over (give())
//
// What the string pulls on the bridge beyond that other string is, per sample, the momentum that the kicks'
// own motion hands to the end, sum M_n v_n, and the pull on the end itself. As that motion is exact, momentum
// is neither lost nor made: the board feels what the string's partials got.
//
// The end's moves. The pass runs before the board closes its loop, or before it closes it for the last time.
// So it is given the moves that the end would make without the stretch, and the board's answers: how the end
// moves, l samples later, when this string pulls by one newton more. With these it adds what its own pulls
// do to its end as they come. How the pulls of other strings change in the same 32 samples it does not hear;
// that comes with the next block (loud_key.hpp).
//
// The end also moves within a sample, and how far depends on what the string pulls in that very sample. Along
// itself this can be known in time: what the string pulls there follows from its shape across alone, from
// p_0 and p_k, wherever its end is. So that pull comes first, then the end's move along itself, and only then
// the stretch, which needs the end's place (EndAlong). At the top this order matters. A string there is
// short, so one sample's move changes w_L / L by a good part of p_0, and both go at twice a partial's pitch,
// up to half the sample rate. If the kicks saw the end where it would be without its last move, S_0 would
// have the wrong size at the wrong time of its period, and that brings energy: the fourth partial of a C7
// that rang on, its stretch a fiftieth of its tension, had five times its energy after 30 blocks. Across, the
// end's place is one slope among many. There its move counts from the next sample on, and so does what the
// last part of a sample's pull across does to the end along itself.
//
// Under a hammer. How hard the felt pushes depends on where the string is, and that is worked out before the
// pass (loop_key.hpp), for the string without the stretch of this block. In the bass this is as good as the
// truth, for in 32 samples a long string hardly gets anywhere. A short one swings several times. If kicks
// moved it under a felt that knows nothing of them, its tone would come to depend on where in a block the
// blow falls: by 1 dB at C5 and by 11 at C7. And there the stretch does little while the felt is at the
// string. Solved in 64 steps a sample, a blow of 6 m/s leaves no partial of C5 louder or softer by more than
// 0.1 dB because of it, none of C6 by more than 0.2, and of the first five of C7 none, either. So a string
// whose stretch is even gets no kicks in a sample in which the felt pushes. It pulls on the bridge as its
// shape says, but its partials do not feel that. When the felt has let go, the kicks go on with the very next
// sample. What the stretch has come to hold in the meantime its partials have not paid for; kept() says how
// much that is, and the ledger sees to it (loud_key.hpp).
//
// How far kicks reach. A kick a sample stands for a pull that acts all the time. For a partial that turns by
// the angle x in a sample this is good only while the pull inside the string has not risen by more than
// (2 / x) cot(x / 2) of itself. Beyond that the kicks do not hold the partial any more, they drive it, and it
// swings up without end. At a quarter of the sample rate the limit is 127 %, at 20 kHz of 48 it is 20 %, and
// a top string that is struck hard a few times comes near that. So no partial above kReach takes part. And
// every pass is looked at when it is over. A string breaks when it is about a hundredth longer than it would
// be without any tension, and its tension takes up half of that already. So a pull of more than kMostStretch
// C is none that a string could show, and one that is no number is none at all. Then the pass has run away
// and has found nothing: the string goes through this block without its stretch.
//
// Partials in steps. A partial that goes in steps is a little too fast for the place that it has, by
// tan(x) / x, x being half the angle by which it turns in a small step. Its slope counts twice in what the
// stretch does to it: once as it makes the stretch, and once as the stretch pulls on it. So a_n carries the
// root of this factor. A partial along goes in one step a sample, and a push that comes in kicks holds it
// less than a steady one, once more by the same factor. So b_k carries all of it. Both stand in V like this,
// and energy and forces belong together as before.
//
// Without a pass. Of the strings that sound together a few are so loud that they drown what the stretch of
// all others does: whatever comes and goes with a swing, that is. One thing they do not drown. While a string
// swings its pull is higher in the mean, too, so all its partials are a little too high, and the pitch glides
// down as the note dies away. By itself nobody hears that of a soft string. But a tone of the piano is the
// sum of two or three strings and of others that sing along, and which of them stand against each other at a
// moment is a matter of their pitches: a thousandth of a semitone turns it round within seconds. So a string
// without a pass keeps the mean of its even pull, as it is while each partial swings by itself,
//
//   S = C / 8 sum_t sum_n (n pi / L)^2 R_tn,    R_tn = q_n^2 + v_n^2 / w_n^2                        mean()
//
// with w_n = 2 pi times the partial's pitch. This falls as slowly as the note does, so it needs no samples.
// The string pulls its end along itself by S, all through a block. And when the block is over every partial
// has got ahead by the angle that a higher pull makes in 32 samples:
//
//   32 T (n pi / L)^2 L / (4 m_n w_n) [S + C w_L / L + C / 16 (n pi / L)^2 R_tn]                      glide()
//
// (The last term is there because the pull is highest just when the partial itself is at its farthest.) Such
// a turn takes no energy and brings none, if v_n is the speed that the partial has beyond its share in the
// end's, -M_n / m_n V, for by that its energy goes. S itself holds V of above for p_0 = S / C and no p_k.
//
// Where a string goes over from the mean to passes, or back, its pull must not jump, for that would be heard
// as a click. So in the first pass the stretch comes within the block, from nothing to all of it, and in the
// last one it goes likewise (Block::starts, Block::ends). The rest of the pull along itself is the mean's.
//
// How loud. level() is the mean square, over the string's length, of what the stretch adds to the pull
// inside it: C^2 (p_0^2 + 1/2 sum p_k^2). It says whether the string is worth its pass. A pass costs about as
// much as going through the block sample by sample would: 0.7 us a sample for A0, 0.4 for a string of C2 and
// 0.1 to 0.2 from C4 up, on one core of an M2 Pro (BM_LoudKeys).
//
// Not here: which strings are loud, and what happens to the energy (loud_key.hpp); the uneven part in the
// other direction; the exact step for renders (ADR-0009, 4).

#include <array>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/resonators/pair_body.hpp"
#include "bdsm/resonators/pair_state.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

/// One loud string's tables and its pass through a block: the overview at the top of this file.
///
/// Life cycle: init from an arena, build from the string's numbers. Then, block after block, pass(), and when
/// the block is over give() and, if it has partials along of its own, give_along(). Or, for a block without a
/// pass, glide() when it is over. Between two passes it remembers only what the last one has made. It owns no
/// memory: its arrays are views of the arena. One thread at a time, any one.
class LoudString {
 public:
  /// All partials across below this pitch take part [Hz], and as many more as the last registers have room
  /// for, which cost nothing;
  static constexpr double kTopHz = 4500.0;
  /// and all along below this one, likewise.
  static constexpr double kAlongTopHz = 8000.0;
  /// But none from this share of the sample rate on: the overview's "How far kicks reach".
  static constexpr double kReach = 0.25;
  /// A string that its swing makes longer by this share of itself breaks.
  static constexpr double kMostStretch = 0.005;
  /// Most places in its rows: its end and its partials across, in whole chunks.
  static constexpr int kMostPlaces = 192;
  /// Most lags of its products, 0 included: one more than partials along can take part.
  static constexpr int kMostLags = 24;

  /// What it is made from.
  struct Source {
    const PairBody* across = nullptr;  ///< its numbers across, both directions alike (LoopString::body())
    /// Those of its partials along itself, at one step a sample; nullptr: it has none of its own, and its
    /// stretch is even.
    const PairBody* along = nullptr;
    /// The weight of each partial across at the place where the hammer strikes; empty: no hammer.
    std::span<const double> strike;
    double stretch_n = 0.0;  ///< C = E A - T0 [N]
    double length_m = 0.0;   ///< L [m]
  };
  /// How the string moves at a moment.
  struct Motion {
    const double* state = nullptr;                ///< by its free partials, as pair_state.hpp lays them out
    std::array<double, kPairDirections> place{};  ///< its end, up and across [m],
    std::array<double, kPairDirections> speed{};  ///< and its speed [m/s]
    /// Its partials along, laid out likewise, both directions the same; read only if it has some.
    const double* along = nullptr;
    double along_place = 0.0;  ///< its end along itself [m],
    double along_speed = 0.0;  ///< and its speed [m/s]
  };
  /// The block that a pass goes through. Three lines of 32 numbers each time: up, across, along.
  struct Block {
    /// How the end would move if the stretch pulled nothing in this block, the contract's d [m/s].
    std::array<const double*, kLoopAxes> moves{};
    /// answers[i][j][l]: by how much the move in direction i grows, l samples after one newton more of pull
    /// in direction j [m/(N s)]. Before the first number stand kLead zeros. nullptr: none is known.
    std::array<std::array<const double*, kLoopAxes>, kLoopAxes> answers{};
    /// The mean force of the hammer's felt on the string in each sample [N]; nullptr: no hammer is near.
    const double* felt = nullptr;
    /// By how much the felt closes per speed of the strike point, up and across (LoopHammerSource::share).
    std::array<double, kPairDirections> share{};
    /// kept() of the block before if that has ended waiting(), otherwise what the stretch holds now [J].
    double kept = 0.0;
    /// How much of the stretch there is when the block starts and when it ends: 1, or 0 where the string
    /// comes from its mean or goes over to it. On the way neither end has a corner.
    double starts = 1.0, ends = 1.0;
    double mean = 0.0;  ///< and mean(), which has the rest of the pull along itself [N]
    /// What the string pulls on the bridge beyond a string without a stretch [N]: written by the pass.
    std::array<double*, kLoopAxes> pulls{};
  };
  /// Zeros that a row of answers has before its first number: a sum may then take eight results at once.
  static constexpr int kLead = 8;

  /// Without a string until init.
  LoudString() noexcept = default;
  /// Not copyable: a copy would be a second view of the same storage.
  LoudString(const LoudString&) = delete;
  LoudString& operator=(const LoudString&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials across and `along` along itself
  /// (0: none of its own); 0 for what init() refuses.
  [[nodiscard]] static std::size_t required_bytes(int partials, int along) noexcept;
  /// Carves everything from the arena. invalid_argument for partials < 1 or along < 0 (the arena untouched),
  /// out_of_memory if it does not fit; after a failure there is no string. Plan time.
  Status init(Arena& arena, int partials, int along) noexcept;
  /// Makes the tables. invalid_argument, and the string must be built again before use, unless the bodies are
  /// built and have the partials that init() was told, those along at one step a sample of the same length;
  /// `strike` is empty or has a number for each partial across; and C and L are above 0 and finite. Plan
  /// time, some microseconds.
  Status build(const Source& source) noexcept;

  // ---------------------------------------------------------------------------------------------------------
  // The audio path
  // ---------------------------------------------------------------------------------------------------------

  /// Through a block from `from`, the string's motion at its start. Keeps what the kicks have made for
  /// give() and give_along(). If it runs away (the overview), all of that is 0, and so are the pulls.
  void pass(const Motion& from, const Block& block) noexcept BDSM_NONBLOCKING;
  /// What the last pass's kicks have made comes on top of `state` at the block's end, by free partials.
  void give(double* state) const noexcept BDSM_NONBLOCKING;
  /// Likewise of the partials along, in both directions of their state. Nothing if it has none.
  void give_along(double* state) const noexcept BDSM_NONBLOCKING;
  /// How loud the string was where the last pass began: the overview's "How loud" [N^2].
  [[nodiscard]] double level() const noexcept BDSM_NONBLOCKING { return level_; }
  /// Whether the last pass has ended without kicks, because a felt pushed: the overview's "Under a hammer".
  [[nodiscard]] bool waiting() const noexcept BDSM_NONBLOCKING { return waiting_; }
  /// And if so, what the stretch has held at its last kick or since then, whichever is more [J].
  [[nodiscard]] double kept() const noexcept BDSM_NONBLOCKING { return kept_; }

  /// A string without a pass: S of the overview's "Without a pass" [N], for a motion by its free partials
  /// whose end has the speed `speed`, up and across [m/s];
  [[nodiscard]] double mean(const double* state,
                            const std::array<double, kPairDirections>& speed) const noexcept BDSM_NONBLOCKING;
  /// and its partials get ahead by what a pull that is higher by `pull` [N] all along the string has made of
  /// them in a block, and by their own.
  void glide(double* state, const std::array<double, kPairDirections>& speed,
             double pull) const noexcept BDSM_NONBLOCKING;
  /// What S = `pull` holds with the string's end at `along_place` along itself [J].
  [[nodiscard]] double energy_of(double pull, double along_place) const noexcept BDSM_NONBLOCKING {
    return pull * fmadd(0.5 * pull / stretch_n_, length_m_, along_place);
  }
  /// How much a string is pulled more tightly by its end alone if that stands at `along_place` [N].
  [[nodiscard]] double pull_of(double along_place) const noexcept BDSM_NONBLOCKING {
    return stretch_n_ * along_place / length_m_;
  }

  /// The same as level() for any motion,
  [[nodiscard]] double level(const Motion& at) const noexcept BDSM_NONBLOCKING;
  /// and V [J], what the stretch holds there. Below 0 if the string is let out along itself; with the motion
  /// along, whose energy the partials along and the end's spring have, never.
  [[nodiscard]] double energy(const Motion& at) const noexcept BDSM_NONBLOCKING;

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// How many partials across take part (0 until build),
  [[nodiscard]] int partials() const noexcept BDSM_NONBLOCKING { return partials_; }
  /// and how many along. 0: the stretch is even.
  [[nodiscard]] int along() const noexcept BDSM_NONBLOCKING { return along_; }
  /// About how much time a pass takes, a place in its rows counting 1: four lags cost each place 0.42 more,
  /// and every pass has 42 to begin with. On one core of an M2 Pro, 1 is 0.077 us a block; that is within a
  /// tenth of what was timed for every key of two grands but three, which take up to 15 % less.
  [[nodiscard]] double work() const noexcept { return 42.0 + places_ * (1.0 + 0.42 * groups_); }

 private:
  static constexpr int kB = kLoopBlock;       ///< samples in a block
  static constexpr int kD = kPairDirections;  ///< directions across
  static constexpr int kGroup = 4;            ///< lags that go together
  static constexpr int kMostGroups = kMostLags / kGroup;

  /// The columns of the table across, a number for each place: 0 the end, n + 1 partial n.
  enum Column : int {
    kA0,      ///< the exact motion over a sample: place from place,
    kA1,      ///< place from speed [s],
    kA2,      ///< speed from place [1/s],
    kA3,      ///< speed from speed
    kGq,      ///< what a move of the end by 1 m/s in the sample adds to the place at its end [s],
    kGv,      ///< and to the speed
    kHq,      ///< what a steady push of 1 N at the strike point adds in a sample to the place [m/N],
    kHv,      ///< and to the speed [m/(N s)]
    kSlope,   ///< the slope a_n that a place makes [1/m]
    kKick,    ///< a kick's change of speed per bracket in the overview's force on q_n [m/(N s)]
    kEnd,     ///< M_n, the momentum that a speed hands to the end [kg]
    kStrike,  ///< the weight at the strike point
    kColumns
  };
  /// The same along itself, a number for each lag k: partial k - 1; lag 0 has none.
  enum AlongColumn : int {
    kB0,      ///< kA0 to kA3,
    kB1,      ///< likewise
    kB2,      ///< likewise
    kB3,      ///< likewise
    kBGq,     ///< kGq,
    kBGv,     ///< kGv,
    kBSlope,  ///< the slope b_k that a place makes [1/m]
    kBKick,   ///< a kick's change of speed per p_k [m/s]
    kBEnd,    ///< kEnd
    kThere,   ///< 1 where there is a partial, else 0
    kAlongColumns
  };
  /// What glide() and mean() have to know of a partial. Four numbers and no more: every string that sounds
  /// reads them in every block, and by then the board has been through the caches.
  struct Turn {
    double slope = 0.0;  ///< (n pi / L)^2 with the root that kSlope has in it, squared [1/m^2],
    double still = 0.0;  ///< 1 / w_n^2 [s^2],
    double ahead = 0.0;  ///< w_n times the tangent of half the angle, per newton of pull [1/(N s)], and
    double share = 0.0;  ///< M_n / m_n
  };
  /// Places come in chunks of eight, and a chunk of a motion is the places up, the speeds up, and the same
  /// across.
  static constexpr int kChunk = 2 * kD * kBlockLanes;

  /// What the string's shape pulls at one moment, in each of its three directions.
  struct Looked {
    std::array<double, kLoopAxes> push{};  ///< the half of the kicks' momentum at the end [N s]
    std::array<double, kLoopAxes> end{};   ///< the pull on the end itself [N]
    double even = 0.0;                     ///< p_0
    double move = 0.0;                     ///< the end's move along itself in the sample that ends here [m/s]
  };
  /// The string's end along itself where a sample ends, as far as it is known before a look: the overview's
  /// "The end's moves".
  struct EndAlong {
    double place = 0.0;   ///< its place, all but what its move in that sample makes of it [m]
    double move = 0.0;    ///< that move [m/s], all but what the string pulls along where the sample ends
    double answer = 0.0;  ///< by how much it grows with each newton of that pull [m/(N s)]
  };
  /// Room for a pass, on the stack.
  struct Room;
  /// Sums over the places after a sample.
  struct Sums {
    std::array<double, kD> free{};     ///< the momentum of the kicks' own motion at the end [N s]
    std::array<double, kD> squares{};  ///< of the slopes; up and down only if the stretch is even
  };

  /// The motion `from` into the room, and its slopes.
  void enter(const Motion& from, Room& x) const noexcept BDSM_NONBLOCKING;
  /// The squares of the slopes that stand in the room.
  [[nodiscard]] Sums squares(const Room& x) const noexcept BDSM_NONBLOCKING;
  /// From one kick to the next, both motions across (`own` is that of the kicks alone): the kicks, the
  /// exact sample, and the slopes at its end. owed: what the end's moves of the sample before have not done
  /// yet; push: the hammer's force in this one, up and across [N].
  template <bool Struck, bool Even>
  Sums sample(Room& x, double* own, const std::array<double, kLoopAxes>& owed,
              const std::array<double, kD>& push) const noexcept BDSM_NONBLOCKING;
  /// The same along itself: returns the momentum of the kicks' own motion there [N s].
  template <int J>
  double sample_along(Room& x, double* own, double owed) const noexcept BDSM_NONBLOCKING;
  /// What the slopes in the room pull with J groups of lags; the kicks go into the room. On the way it finds
  /// how the end has moved along itself, and moves the room's partials along with it. part: how much of the
  /// stretch there is.
  template <int J>
  Looked look(Room& x, const Sums& sums, const EndAlong& end, double part) const noexcept BDSM_NONBLOCKING;
  /// look() for whichever J the string has, and an end that stands at end_along [m].
  Looked look_at(Room& x, double end_along) const noexcept BDSM_NONBLOCKING;
  /// The kicks across from an even pull alone, for direction t.
  double even_kicks(const double* slopes, double pull, double* kick) const noexcept BDSM_NONBLOCKING;
  /// The overview's "How loud" from what look() has found.
  [[nodiscard]] double loudness(const Room& x, const Looked& at) const noexcept BDSM_NONBLOCKING;
  /// pass() for J groups of lags.
  template <int J, bool Struck>
  void go(const Motion& from, const Block& block) noexcept BDSM_NONBLOCKING;
  /// And with J known.
  template <int J>
  void go(const Motion& from, const Block& block) noexcept BDSM_NONBLOCKING {
    block.felt != nullptr ? go<J, true>(from, block) : go<J, false>(from, block);
  }
  /// go() for whichever J the string has: pass() before it looks at what has been found.
  void go_on(const Motion& from, const Block& block) noexcept BDSM_NONBLOCKING;

  /// Column c of the table across at place i.
  [[nodiscard]] double& cell(int c, int i) noexcept {
    return table_[static_cast<std::size_t>((i / kBlockLanes * kColumns + c) * kBlockLanes + i % kBlockLanes)];
  }

  std::span<double> table_;        ///< [chunk][column][8]
  std::span<double> along_table_;  ///< [column][lag]
  std::span<Turn> turn_;           ///< [n]: for a string without a pass
  std::span<double> own_;          ///< [chunk][kChunk]: what the last pass's kicks have made across,
  std::span<double> own_along_;    ///< and along, [place, speed][lag]
  double stretch_n_ = 0.0;         ///< C [N]
  double length_m_ = 0.0;          ///< L [m]
  double sample_ = 0.0;            ///< T [s]
  double rate_ = 0.0;              ///< 1 / T [1/s]
  double level_ = 0.0;             ///< level()
  double kept_ = 0.0;              ///< kept()
  int all_ = 0;                    ///< partials across that the string has,
  int all_along_ = 0;              ///< and along
  int room_ = 0;                   ///< places for which the tables have room,
  int places_ = 0;                 ///< and those that a pass goes over, a multiple of 8
  int lags_ = 0;                   ///< lags in the table along
  int partials_ = 0;               ///< partials()
  int along_ = 0;                  ///< along()
  int groups_ = 0;                 ///< J: groups of lags in use
  bool waiting_ = false;           ///< waiting()
};

}  // namespace bdsm
