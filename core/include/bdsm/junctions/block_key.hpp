#pragma once
// -- Junctions / BlockKey: a struck key in blocks, its hammer followed small step by small step -------------
// OBJECT:    one key whose hammer is near its strings: the hammer, its felt on each of the one to three
//            unison strings, and these strings in both directions of their motion with their damper; in
//            blocks of B samples of K small steps each. The strings' partials are visited once in a block. In
//            between only what the strings answer at the strike point is followed, and there the felts'
//            forces are found in every small step, before the bridge is solved.
// INVARIANT: the same step as the engine's own struck key (a hammer's contacts on strings that keep their
//            touches: cluster.hpp, substep.hpp), exactly in exact arithmetic: at whatever sample the hammer
//            is thrown, whether it returns to the strings, and whether the damper falls on them meanwhile
//            (but in a block whose moves the bridge changes at its end, realign(): there the strings are
//            exact under the pushes that they had, and the audit says what energy the change brought); no
//            felt pulls, F >= 0, and each takes energy or none; what a push does in the strings is felt by
//            them, by the hammer and by the bridge without any delay; a block taken again from its mark()
//            has the bits of the first time; one order for every sum, so the same bits at every vector
//            width; the audio-path functions never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_block_key.cpp (the accuracy gate on pianos whose struck keys go through here, all
//            around them exact: blows at every sample of a block, three in 40 ms, dampers that fall on
//            strings a felt still touches, hammers that return; the audit's balance; random contacts against
//            the same equations in 32 digits; a block again, and the bridge's last word; the same bits at
//            width 1; refusals); structural (F is a maximum with 0); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it.
// SEE:       ADR-0017 3.3 and A.2 (a struck key in blocks); ADR-0016 (why a hammer's push stays in its string
//            for the length of a sample, which is what lets each key be solved by itself); contact.hpp (the
//            felt's law, SmallStepLaw); block_touch.hpp (what the strings answer, and the passes over their
//            partials); block_damper.hpp (a string whose hammer is away); assemblies/piano.hpp (who throws a
//            hammer, and when it is caught).
//
// The blow. A hammer flies at the strings of its key, squeezes its felt on them for a few thousandths of a
// second (up to five in the bass, a fraction of one in the highest octave) and is thrown back. The strings
// give way meanwhile: waves run from the strike point to both ends of each string and come back under the
// felt. So the force depends on where the string is at that moment, and where the string is depends on all
// the force so far. Nothing of that can be computed ahead.
//
// But little of it needs the partials. As under a damper (block_damper.hpp), all that ties a string's
// partials together is what goes on at a few places: here the strike point, and the damper's two points if it
// lies on the string. What these places hear in the block to come if nothing pushes there is known from the
// state at the block's start (the head). And what a push at one of them makes the others hear later, and the
// bridge, is a row of numbers that does not change (the short sums' rows). So a blow is followed on some
// hundred numbers a string, and the partials take in the pushes of the whole block at once when it is over
// (the tail).
//
// One small step. Let h be half a small step tau, V the hammer's speed, positive towards the strings, and d_c
// the compression of its felt on unison string c. That string moves in two directions t, each a string of its
// own to the engine. a_ct says how fast the felt closes per speed of string t at the strike point (minus the
// cosine and the sine of the hammer's tilt), s_ct what that point hears: twice its mean speed in this small
// step if the felt did not push now. If no felt of the hammer pushed in this step, d_c would grow by
//
//   way_c = h (2 V + sum_t a_ct s_ct)
//
// A force F_c on the string is a push of -a_ct F_c at its strike point, which gives way at once by Y_ct per
// newton, and slows the hammer by y F_c, y = tau / m with m its mass. With all the felts' forces,
//
//   d_c+ = d_c + way_c - open_c F_c - away sum_q F_q,     open_c = h sum_t a_ct^2 Y_ct,   away = h y
//   F_c  = Phi(d_c, d_c+)                                 the felt's law over the step (contact.hpp)
//
// The strings of a key touch each other through the hammer alone: that is the sum over q.
//
// The damper. Where it lies on the string, its pull is found first, as if there were no hammer: e_p = -g_p
// s_p (block_damper.hpp). In the same small step it also answers the hammer's push, by -g_p Y_hp per newton,
// with Y_hp what a push at the strike point does at once at the damper's point p. Put together, the strike
// point hears less, and gives way less:
//
//   s_h -> s_h - sum_p g_p Y_hp s_p,      Y_h -> Y_h - sum_p g_p Y_hp^2
//
// Then the forces are found as above, and the damper's pulls follow from them. (SpineString does this for
// each string; the hammer does not notice whether there is a damper.)
//
// Finding the forces (solve_felts). Phi rises with d+ and is curved upwards (it is a mean of k s^alpha times
// a factor that grows evenly, and 0 where that is negative), and d+ falls with the forces. From the last
// three forces, extrapolated, Newton's method is there in two or three rounds. Its matrix is a diagonal and
// one term that all felts share, so its step is written down at once: with q_c = 1 / (1 + Phi'_c open_c) and
// the misses G_c = F_c - Phi_c,
//
//   step_c = q_c (-G_c - Phi'_c away S),     S = sum_c q_c (-G_c) / (1 + sum_c q_c Phi'_c away)
//
// When that does not come nearer quickly enough (once in a million steps or so, after a poor guess), a slower
// way takes over that cannot fail. Let b = away sum F be how far the hammer is thrown back in the step. For a
// given b every felt is alone: F_c - Phi_c(d_c + way_c - b - open_c F_c) rises with F_c and is curved
// downwards. Newton's method on such a function never oversteps from below, and from above it does so once.
// The same holds for the one unknown that is left, b - away sum F_c(b). So both rounds, the inner and the
// outer one, walk up to their solutions from below, and the solution is the only one.
//
// How exact. One step of Newton's method leaves an error of the size of the last one's square. The forces are
// taken as found when the last step was below 1e-8 of them, which puts what is left below a double's last
// digit. What remains is the rounding of the law, some 2e-16 of the felt's elastic force (SmallStepLaw). (A
// felt that comes apart so fast that it hardly pushes may have a force below 1e-8 of its elastic one. Then
// the steps end in that rounding, and are over when they are no larger.) The engine's own evaluation
// (ContactLaw::eval) makes a hundred times that rounding, which is nearly all the error that the engine's
// forces have; with it a key in blocks would be as far off as they are, and no nearer.
//
// A block, for whoever owns the bridge. The strings of a key stand on up to six of its rows. A key that is in
// here has its strings out of the rows' common sums: it gives their whole push itself.
//
//   open()         a block begins: what the strike points hear and the strings push if nothing happens
//   before(m)      sample m, before the bridge: its K small steps. push(r, m) is then what the key's strings
//                  push on its row r in that sample, all of it
//   ... the bridge is solved, and writes the row's move into the place that follow() named ...
//   after(m)       what that move does at the strike points and in the strings, from the next sample on
//   close()        the block is over: pushes and moves into the partials
//
// No move of the bridge reaches a felt in the sample in which it happens, and no push at the strike point the
// bridge but through push(): that is ADR-0016, and a string that does not have that property is refused. So
// every key is solved by itself, on any thread, between two solutions of the bridge.
//
// A blow at any sample. The strings go as calm ones, in blocks of their own, until their hammer is thrown.
// Suppose that happens at sample s of a block. The strings' partials still stand at the block's start then,
// because a head changes no state. So the key takes them from there (enter), and goes through the samples 0
// to s - 1 again with the bridge's moves that have happened (catch_up), on the short sums alone. Then
// strike(), and the key goes on from sample s as if it had been in here since the block's start. No other
// string notices. The row's sums must lose the key's strings from sample s on: their owner's work.
//
// When it leaves. A hammer that has been thrown back may meet its strings once more, up to 2 ms later: at
// full force those of the lowest twelve notes do, and some others. So the key stays until its hammer is
// caught (clear, stop), and to the end of that block. Then the strings' states go back into the calm strings'
// tables: place and speed are the same two numbers in every kind of table (BlockPartials::copy_state).
//
// A block more than once. Where the bridge is solved for a whole block at a time, as the full soundboard's
// will be, its moves are not known sample by sample. The key goes through the block with the moves as they
// are reckoned so far; from what it says the bridge is solved again; and the key may be asked once more. For
// that, mark() keeps the block's start, right after enter() or open(), and back() returns to it as if
// nothing had happened: hammer, felts, damper, and what every place hears.
//
// Some time the asking ends, and the last solution changes the moves once more, by d - d', d' the ones that
// the key was told. The forces of the felts stay as they were found; the error that this leaves is the
// asker's to weigh. But what has been pushed must be what the bridge was solved with, or energy would come
// from nowhere. The solution reckoned that every string answers d - d' in a known way: as a free string
// or, if it was made for strings under their dampers, as such a one. For the latter pull_more() brings the
// pulls that make the string answer like that, whether its damper lies on it or not. Then realign() moves
// the felts' distances along with the strike points, which go with d - d' and with those pulls, and
// close(), with the last moves in the places that follow() named, takes everything into the partials.
// What is left over is energy: the forces F were found with strike points that went a little otherwise than
// they do now, and the hammer's books and the strings' differ by F times that difference. An audited block
// says how much it is (BlockKeyAudit::error), so that whoever solves the bridge can keep it small.
//
//   mark()         right after open() or enter()
//   back()         the block from its start again, as often as it takes
//   string(c, t).pull_more(p, e)    after the last sample: what comes on top at a damper's point
//   realign(d - d')                 after that: the distances between hammer and strings; both may come
//                                   more than once, each time with what is new
//
// Three blows in 40 ms, trills: strike() takes the hammer from wherever it is, in the air or on the strings.
//
// The damper may fall at any block's edge and lift at any sample (set_strength), as it does at a new blow.
//
// The energy (audited_close). Hammer m V^2 / 2, each felt its potential V(d), the strings theirs. In a sample
// that changes by what the bridge does on the strings' ends, less the losses: the partials', the damper's,
// and the felts' (Phi - F_el)(d+ - d) >= 0. The audit takes the strings partial by partial through the
// block's samples again with the pushes that were found here, so an error anywhere between what the strike
// point was said to hear and what the partials do shows in the balance. What a damper takes follows from its
// pulls alone, tau e^2 / c, which tests them, too. After pull_more() or realign() they are no longer what
// the felt's law says under the moves that count, and each pull is taken times the speed of its point.
// What the hammer's felts do on the strings is known twice: from the hammer's books, and from the partials'
// own speeds. The difference is the error that a change of the moves at the block's end brings.
//
// What it costs. On one thread of an M2 Pro, at the least, a sample in which the felts press takes 0.14 us
// for a key of one string, 0.27 with two and 0.42 with three, and about twice that for keys of two small
// steps a sample; one evaluation of the law is 11 ns of it. The passes over the partials at a block's edges
// are some 0.1 us a sample in the highest octave and 0.8 where three long strings go in small steps (F2). A
// blow in the middle of a block costs 6 us at once in the mean over the keys, 15 at most: the strings' head
// again, now with the strike point, and the samples that have passed. (bench_blocks.cpp, BM_BlockKeys, has
// ten keys at once.)
//
// Not here: which strings share a row, and the bridge; the throw's speed, and when a hammer is caught, which
// are the piano's; loud strings, whose partials feel each other (ADR-0006), so that they cannot run ahead.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/resonators/block_partials.hpp"
#include "bdsm/resonators/block_touch.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The felts of one hammer in one small step
// ===========================================================================================================

/// Most felts of a hammer: one on each unison string.
inline constexpr int kMaxHammerFelts = 3;

/// One felt in a small step, before the forces are known (the overview's "One small step").
struct FeltStep {
  const SmallStepLaw* law = nullptr;  ///< its law
  double d = 0.0;                     ///< d_c, its compression at the step's start [m]
  double way = 0.0;                   ///< by how much that grows if no felt of the hammer pushes [m]
  double open = 0.0;                  ///< by how much less per newton of its own force [m/N], >= 0
  double start = 0.0;                 ///< a guess of the force, >= 0 [N]
};

/// How the forces were found.
struct FeltSolve {
  int evaluations = 0;    ///< of the law
  bool careful = false;   ///< the slower way was needed
  bool converged = true;  ///< false: a way was not finite, or the slower way ran out of rounds
};

namespace detail {

/// The largest step, over the force, after which Newton's method has arrived: what is left is of the size of
/// its square.
inline constexpr double kFeltTol = 1e-8;
/// And over the felt's elastic force: a step that is no larger is the law's own rounding.
inline constexpr double kFeltNoise = 2e-15;

/// Newton's method on all U felts at once from the forces in F (the overview's step_c). True when it has
/// arrived; false as soon as a round does not halve the largest miss.
template <int U>
bool felts_newton(const FeltStep (&f)[kMaxHammerFelts], double away, double (&F)[kMaxHammerFelts],
                  FeltSolve& how) noexcept BDSM_NONBLOCKING {
  double before = 0.0;
  for (int round = 0; round < 12; ++round) {
    // 1. Every felt at the compression to which these forces lead: its miss, and its line of the matrix.
    double all = 0.0;
    BDSM_SIMD_UNROLL
    for (int c = 0; c < U; ++c) all += F[c];
    const double back = away * all;
    double own[U], shared[U], noise[U], step[U];
    double sum = 0.0, give = 1.0, miss = 0.0;
    BDSM_SIMD_UNROLL
    for (int c = 0; c < U; ++c) {
      own[c] = shared[c] = noise[c] = 0.0;
      if (f[c].law == nullptr) continue;
      const SmallStepLaw::Push p = f[c].law->at(f[c].d, f[c].way - fmadd(f[c].open, F[c], back));
      ++how.evaluations;
      const double off = F[c] - p.force;
      const double q = 1.0 / fmadd(p.slope, f[c].open, 1.0);
      own[c] = -(off * q);
      shared[c] = p.slope * away * q;
      noise[c] = kFeltNoise * p.elastic;
      sum += own[c];
      give += shared[c];
      miss = std::fmax(miss, std::fabs(off));
    }
    // 2. The step. No felt pulls: a force ends at 0.
    const double total = sum / give;
    double most = 0.0;
    BDSM_SIMD_UNROLL
    for (int c = 0; c < U; ++c) {
      const double next = std::fmax(0.0, F[c] + fmadd(-shared[c], total, own[c]));
      step[c] = next - F[c];
      F[c] = next;
      most = std::fmax(most, next);
    }
    // 3. Arrived? What a step leaves in a felt's force is of the size of step^2 / force, and it is measured
    //    by the largest force on the hammer. A step that is only the law's rounding is the last one, too.
    bool done = true;
    BDSM_SIMD_UNROLL
    for (int c = 0; c < U; ++c)
      done =
          done && (step[c] * step[c] <= kFeltTol * kFeltTol * F[c] * most || std::fabs(step[c]) <= noise[c]);
    if (done) return true;
    if (round > 0 && !(miss < 0.5 * before)) return false;
    before = miss;
  }
  return false;
}

/// The slower way that cannot fail (the overview): how far the hammer is thrown back as the only unknown, the
/// felts one by one for each value of it, and once more for the last one. False if a bound on the rounds was
/// hit, which no felt of a piano has done (test_block_key.cpp counts them); the forces are then its last.
inline bool felts_one_by_one(const FeltStep (&f)[kMaxHammerFelts], int felts, double away,
                             double (&F)[kMaxHammerFelts], FeltSolve& how) noexcept BDSM_NONBLOCKING {
  constexpr int kOuter = 25, kInner = 40;
  for (double& x : F) x = 0.0;
  double back = 0.0;
  bool known = false;  // `back` is the solution's
  for (int outer = 0; outer < kOuter; ++outer) {
    double all = 0.0, give = 1.0, noise = 0.0;
    bool found = true;
    for (int c = 0; c < felts; ++c) {
      if (f[c].law == nullptr) continue;
      double slope = 0.0, least = 0.0;
      bool arrived = false;
      for (int inner = 0; inner < kInner && !arrived; ++inner) {
        const SmallStepLaw::Push p = f[c].law->at(f[c].d, f[c].way - fmadd(f[c].open, F[c], back));
        ++how.evaluations;
        const double q = 1.0 / fmadd(p.slope, f[c].open, 1.0);
        const double next = std::fmax(0.0, fmadd(-q, F[c] - p.force, F[c]));
        least = kFeltNoise * p.elastic;
        arrived = std::fabs(next - F[c]) <= std::fmax(kFeltTol * next, least);
        F[c] = next;
        slope = p.slope * q;  // by how much the force falls per meter that the hammer goes back
      }
      found = found && arrived;
      all += F[c];
      give = fmadd(away, slope, give);
      noise = fmadd(away, least, noise);
    }
    if (known && found) return true;
    const double next = back - (back - away * all) / give;
    known = found && std::fabs(next - back) <= std::fmax(kFeltTol * next, noise);
    back = next;
  }
  return false;
}

}  // namespace detail

/// The forces F [N], F_c >= 0, of the first `felts` felts of a hammer in one small step (the overview's
/// equation). A felt whose law is null is out of the hammer's reach: its force is 0. `away`: by how much
/// every compression falls per newton on the hammer [m/N].
///
/// F_c is found from f[c].start. Some 6 to 9 evaluations of the law for three felts that press, a hundred in
/// the worst steps that have been tried; none if no felt can close. No force, and not converged, if some way
/// is not finite: whoever owns the strings has a motion that has blown up, and finds out by it at once
/// instead of after a thousand rounds. Audio thread.
inline FeltSolve solve_felts(const FeltStep (&f)[kMaxHammerFelts], int felts, double away,
                             double (&F)[kMaxHammerFelts]) noexcept BDSM_NONBLOCKING {
  FeltSolve how;
  FeltStep live[kMaxHammerFelts];
  bool any = false;
  for (int c = 0; c < felts; ++c) {
    F[c] = 0.0;
    how.converged = how.converged && std::isfinite(f[c].d + f[c].way);
    // Open at the start, and still open at the end if nobody pushes: any force opens it further.
    if (f[c].law == nullptr || (f[c].d <= 0.0 && f[c].d + f[c].way <= 0.0)) continue;
    live[c] = f[c];
    F[c] = f[c].start;
    any = true;
  }
  if (!how.converged) F[0] = F[1] = F[2] = 0.0;
  if (!any || !how.converged) return how;
  const bool found = felts == 3   ? detail::felts_newton<3>(live, away, F, how)
                     : felts == 2 ? detail::felts_newton<2>(live, away, F, how)
                                  : detail::felts_newton<1>(live, away, F, how);
  if (found) return how;
  how.careful = true;
  how.converged = detail::felts_one_by_one(live, felts, away, F, how);
  return how;
}

// ===========================================================================================================
// SpineString
// ===========================================================================================================

/// One string of a struck key, in one direction of its motion: what its strike point and its damper's points
/// hear in the present block, and what it pushes on its row, kept up to date with every push and every move.
///
/// "Spine" is ADR-0017's word for the samples of a block that are taken one by one. Its life is its key's
/// (BlockKey), which calls everything here but the state's functions and pull_more(), which whoever solves
/// the bridge calls. It owns no memory: its rows are views of the arena. One thread at a time.
///
/// Places: 0 the strike point, 1 and 2 the damper's points. While the damper is up a block goes with place 0
/// alone.
template <int B, int Lanes = kBlockLanes>
class SpineString : public BlockPartials {
 public:
  /// Most points of a damper.
  static constexpr int kMaxPoints = kMaxTouchPlaces - 1;

  /// An uninitialized string (partials() 0) until init.
  SpineString() noexcept = default;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly) for a string of `partials` partials at `steps` small steps a sample,
  /// with a damper of `points` points (0: without one); 0 for what init() refuses.
  static std::size_t required_bytes(int partials, int steps, int points) noexcept {
    if (!sizes_ok(partials, steps, points)) return 0;
    const int places = 1 + points;
    std::size_t bytes =
        carved_bytes(partials, touch_chunk(places)) +
        static_cast<std::size_t>(places) * Arena::bytes_for<double>(static_cast<std::size_t>(partials));
    for (const Rows& r : rows_for(steps, places))
      bytes += Arena::bytes_for<double>(TimeRows::size(r.rows, r.length));
    return bytes;
  }
  /// Carves the string's rows from the arena, at rest and every coefficient zero. invalid_argument for sizes
  /// out of range (the arena untouched), out_of_memory if they do not fit; after a failure the string is
  /// uninitialized. Plan time.
  Status init(Arena& arena, int partials, int steps, int points) noexcept {
    partials_ = 0;
    built_ = open_ = false;
    if (!sizes_ok(partials, steps, points)) return Status::invalid_argument;
    const int places = 1 + points;
    if (!carve(arena, partials, touch_chunk(places))) return Status::out_of_memory;
    partials_ = 0;  // until everything else fits as well
    for (std::size_t p = 0; p < static_cast<std::size_t>(places); ++p)
      at_[p] = arena.alloc<double>(static_cast<std::size_t>(partials));
    TimeRows* const mine[] = {&sums_.heard, &sums_.moved, &sums_.pushed, &hears_, &pushes_, &marked_.hears};
    const auto sizes = rows_for(steps, places);
    for (std::size_t i = 0; i < sizes.size(); ++i) {
      mine[i]->data = arena.alloc<double>(TimeRows::size(sizes[i].rows, sizes[i].length));
      mine[i]->stride = TimeRows::size(1, sizes[i].length);
    }
    if (arena.failed()) return Status::out_of_memory;
    partials_ = partials;
    steps_ = steps;
    places_ = places;
    in_use_ = 1;
    return Status::ok;
  }
  /// Makes the tables of `string`, which takes the steps of init() in a sample of `sample_s` seconds, hangs
  /// on its row with weight `weight`, and is struck at interior port `hammer_port`. Its damper is lifted; its
  /// state is left alone.
  ///
  /// invalid_argument, changing nothing, unless the string is prepared for such steps, has partials() modes
  /// and a dashpot of init()'s points, hammer_port is another interior port, every one of these ports keeps
  /// its touches (CBString::keeps), and weight is finite. Plan time.
  template <class T>
  Status build(const CBString<T>& string, int hammer_port, double sample_s, double weight) noexcept {
    const int first = string.dashpot_port(), points = places_ - 1;
    if (partials_ == 0 || !string.prepared() || string.bank().modes() != partials_ ||
        string.dashpot_points() != points || hammer_port < 0 || hammer_port >= string.interior_ports() ||
        !(sample_s > 0.0) || !std::isfinite(weight) ||
        !(std::fabs(string.bank().step() * steps_ - sample_s) < 1e-9 * sample_s))
      return Status::invalid_argument;
    const std::array<int, kMaxTouchPlaces> ports{hammer_port, first, first + 1};
    for (std::size_t p = 0; p < static_cast<std::size_t>(places_); ++p)
      if (!string.keeps(ports[p]) || (p > 0 && ports[p] == hammer_port)) return Status::invalid_argument;
    take(string, steps_, sample_s, weight);
    TouchSource source;
    source.partials = &source_;
    source.places = places_;
    for (std::size_t p = 0; p < static_cast<std::size_t>(places_); ++p) {
      for (int n = 0; n < partials_; ++n)
        at_[p][static_cast<std::size_t>(n)] = string.bank().weight(ports[p], n);
      string.levers(ports[p], steps_, lever_[p].data());
      give_[p] = string.bank().Y0(ports[p], ports[p]);
      across_[p] = string.bank().Y0(hammer_port, ports[p]);
      source.weight[p] = at_[p];
      source.lever[p] = lever_[p];
    }
    psi_ = string.psi(hammer_port);
    sums_.free = std::span<double>(free_).subspan(TimeRows::kLead);
    slow_ = make_touch_tables<B>(source, table_, sums_);
    built_ = true;
    open_ = false;
    in_use_ = 1;
    return set_strength(0.0);
  }

  // ---------------------------------------------------------------------------------------------------------
  // The audio path
  // ---------------------------------------------------------------------------------------------------------

  /// The damper's strength c [kg/s] from the next small step on; 0 lifts it. At a block's edge any strength;
  /// inside a block (between open and close) a damper that lies on the string may lift or change, but one
  /// that was up at the block's start stays up: not_ready then, as before build(). invalid_argument for a
  /// strength that is negative or not finite, or for a string without a damper. O(1).
  Status set_strength(double c) noexcept BDSM_NONBLOCKING {
    if (!(c >= 0.0) || !std::isfinite(c) || (c > 0.0 && places_ == 1)) return Status::invalid_argument;
    if (!built_ || (open_ && c > 0.0 && in_use_ == 1)) return Status::not_ready;
    strength_ = c;
    gives_ = give_[0];
    const double hc = 0.5 * c;
    for (std::size_t p = 1; p < static_cast<std::size_t>(places_); ++p) {
      gain_[p] = hc / fmadd(hc, give_[p], 1.0);
      taken_[p] = gain_[p] * across_[p];
      gives_ = fmadd(-taken_[p], across_[p], gives_);
    }
    return Status::ok;
  }
  /// The damper's strength, as set [kg/s].
  [[nodiscard]] double strength() const noexcept BDSM_NONBLOCKING { return strength_; }

  /// The strike point's distance from its rest [m] at a block's edge, the string's end being at u_b [m].
  /// O(partials).
  [[nodiscard]] double place(double u_b) const noexcept BDSM_NONBLOCKING {
    double y = psi_ * u_b;
    for (int n = 0; n < partials_; ++n) y = fmadd(at_[0][static_cast<std::size_t>(n)], position(n), y);
    return y;
  }

  /// Opens a block, the row's speed being `speed` [m/s]: what the places will hear and the string push if the
  /// row keeps that speed and nothing acts.
  void open(double speed) noexcept BDSM_NONBLOCKING {
    in_use_ = strength_ > 0.0 ? places_ : 1;
    open_ = true;
    if (in_use_ == 1)
      open_as<1>(speed);
    else if (in_use_ == 2)
      open_as<2>(speed);
    else
      open_as<3>(speed);
  }
  /// Twice the strike point's mean speed in small step i of the block if the hammer does not push in it, the
  /// damper's pull of that step included [m/s]. Everything before step i must have been told.
  [[nodiscard]] double hears(int i) const noexcept BDSM_NONBLOCKING {
    double s = hears_.row(0)[i];
    for (int p = 1; p < in_use_; ++p) s = fmadd(-taken_[static_cast<std::size_t>(p)], hears_.row(p)[i], s);
    return s;
  }
  /// By how much the hammer's push of 1 N in a small step raises the strike point's speed at that step's end
  /// [m/(N s)], the damper answering.
  [[nodiscard]] double gives() const noexcept BDSM_NONBLOCKING { return gives_; }
  /// Small step j of sample m: the hammer pushes with e [N], and the damper pulls. What both do later is
  /// added to what is heard and pushed from then on. Steps come in their order. Cheaper by a third, or for
  /// nothing without a damper, where e is 0.
  void push(int m, int j, double e) noexcept BDSM_NONBLOCKING {
    if (in_use_ == 1) {
      if (e != 0.0) spread<1, 0>(m, j, {e});
      return;
    }
    pressed_[static_cast<std::size_t>(m)] = strength_;
    const auto pull = [this, i = steps_ * m + j, e](std::size_t p) noexcept BDSM_NONBLOCKING {
      return -(gain_[p] * fmadd(across_[p], e, hears_.row(static_cast<int>(p))[i]));
    };
    if (in_use_ == 2) {
      const double all[2] = {e, pull(1)};
      e != 0.0 ? spread<2, 0>(m, j, all) : spread<2, 1>(m, j, all);
    } else {
      const double all[3] = {e, pull(1), pull(2)};
      e != 0.0 ? spread<3, 0>(m, j, all) : spread<3, 1>(m, j, all);
    }
  }
  /// What the string pushes on its row in sample m [N], all of it: w (P_free - P_now) / T as
  /// BlockString::head has it, the pushes' part and that of the moves before m included. After sample m's
  /// last push().
  [[nodiscard]] double row_push(int m) const noexcept BDSM_NONBLOCKING {
    return row_[static_cast<std::size_t>(m)];
  }
  /// The row's speed has changed by d [m/s] in sample m.
  void moved(int m, double d) noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < in_use_; ++p) add(hears_.row(p), sums_.moved.row(p), d, steps_ * (m + 1), steps_ * B);
    add(row_.data(), sums_.free.data(), d, m, B);  // the first of these answers is 0
  }

  /// Keeps the open block as it is, for back(): right after open(), before anything was pushed or moved.
  void mark() noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < in_use_; ++p) std::copy_n(hears_.row(p), steps_ * B, marked_.hears.row(p));
    marked_.row = row_;
    marked_.strength = strength_;
    marked_.in_use = in_use_;
  }
  /// The open block as mark() found it: nothing has been pushed or moved in it, and the damper is as strong
  /// as it was then.
  void back() noexcept BDSM_NONBLOCKING {
    in_use_ = marked_.in_use;
    begin_pushes();
    for (int p = 0; p < in_use_; ++p) std::copy_n(marked_.hears.row(p), steps_ * B, hears_.row(p));
    row_ = marked_.row;
    (void)set_strength(marked_.strength);
  }
  /// Pulls at the damper's point p, from 0 on, on top of all that has been pushed in the block: e[i every]
  /// in small step i < steps() B [N]. Between the block's last sample and close(), whether the damper lies
  /// on the string or not; a string that has no such point takes none. Neither hears() nor row_push() knows
  /// of them; realign() does, which comes after them. O(steps() B).
  void pull_more(int p, const double* e, std::size_t every = 1) noexcept BDSM_NONBLOCKING {
    const int F = steps_ * B, place = 1 + p;
    if (p < 0 || place >= places_) return;  // the 19 highest keys have no damper, and no rows for one
    for (; in_use_ < places_; ++in_use_) std::fill_n(pushes_.row(in_use_), F, 0.0);
    lawful_ = false;
    // How far the strike point gets by them. A pull of 1 N is heard there in its own small step, with Y_hp,
    // and in every later one of the block: the earlier it is, the more of them.
    const double* const heard = sums_.heard.row(RowByPair::of(0, place));
    double* const push = pushes_.row(place);
    double all = across_[static_cast<std::size_t>(place)];
    for (int i = F - 1; i >= 0; --i) {
      const double pull = e[static_cast<std::size_t>(i) * every];
      push[i] += pull;
      more_way_ = fmadd(all, pull, more_way_);
      all += heard[F - 1 - i];
    }
  }
  /// The last word on the row's moves, between the block's last sample and close(): in truth its speed
  /// changed by off[m] [m/s] more in sample m than moved() was told. Every push stays as it was. Returns how
  /// much farther the strike point is at the block's end by these moves and by the pulls of pull_more() [m].
  /// If it is said again, it is for moves and pulls that have come since. O(steps() B).
  double realign(const double* off) noexcept BDSM_NONBLOCKING {
    lawful_ = false;
    // A place that hears s in a small step goes h s in it. A move is heard from the next sample on.
    const double* const heard = sums_.moved.row(0);
    double way = more_way_, all = 0.0;
    more_way_ = 0.0;
    for (int later = 1; later < B; ++later) {
      for (int j = 0; j < steps_; ++j) all += heard[steps_ * (later - 1) + j];
      way = fmadd(all, off[B - 1 - later], way);
    }
    return source_.half * way;
  }

  /// Closes the block: its pushes and the row's B moves [m/s] taken into the partials.
  void close(const double* moves) noexcept BDSM_NONBLOCKING {
    if (in_use_ == 1)
      close_as<1>(moves);
    else if (in_use_ == 2)
      close_as<2>(moves);
    else
      close_as<3>(moves);
    open_ = false;
  }

  /// The walk through the open block (BlockPartials, "The walk"), sample m, the one after the last it took:
  /// the row's speed changes by `move` in it [m/s]; u_b [m] and v_b [m/s], the end's place and speed, go
  /// along. It pushes the partials with what push() was told, so sample m must have been through that, and
  /// with what pull_more() brought. What the damper took is BlockWalk::felt, what the hammer's felt did
  /// BlockWalk::struck. O(partials times small steps).
  BlockWalk walk(int m, double move, double& u_b, double& v_b) noexcept BDSM_NONBLOCKING {
    const double T = source_.sample;
    const double d = source_.weight * move;  // the change of the end's speed
    const double mean = fmadd(0.5, d, v_b);
    const Walked w = walk_sample(m, d, mean);
    // The end's own equation (substep.hpp, "The slow equation"): its bare mass, its spring, the momentum that
    // the partials took up, less the share of the pushes that the end carries.
    const double reaction = schur_ * d / T + k_bb_ * fmadd(0.5 * T, mean, u_b) + w.momentum / T - w.carried;
    u_b = fmadd(T, mean, u_b);
    v_b += d;
    return {w.loss, w.felt, reaction, mean, w.struck};
  }
  /// The block under way, if there is one, will not be closed: the string is about to get another state.
  void abandon() noexcept BDSM_NONBLOCKING { open_ = false; }
  /// The string stands where its walk is from now on, and the block under way is over: for a string that
  /// leaves its block before the end.
  void take_walk() noexcept BDSM_NONBLOCKING {
    BlockPartials::take_walk();
    open_ = false;
  }
  /// close(moves), and beside it the block's walk into `audit`; u_b [m] and v_b [m/s]: the string's end at
  /// the block's start. The state is close()'s, audited or not. Ten to twenty times the work of close() alone
  /// for blocks of 16; when asked for.
  void audited_close(const double* moves, double u_b, double v_b,
                     BlockAudit<B>& audit) noexcept BDSM_NONBLOCKING {
    begin_walk();
    audit = {};
    audit.energy[0] = walk_energy(u_b, v_b);
    for (int m = 0; m < B; ++m) {
      const auto i = static_cast<std::size_t>(m);
      const BlockWalk w = walk(m, moves[m], u_b, v_b);
      audit.reaction[i] = w.reaction;
      audit.dissipated[i] = w.dissipated;
      audit.felt[i] = w.felt;
      audit.end_speed[i] = w.end_speed;
      audit.struck[i] = w.struck;
      audit.energy[i + 1] = walk_energy(u_b, v_b);
    }
    close(moves);
    audit.apart = walk_apart();
  }

 private:
  /// The vector width of a loop whose natural chunk is L lanes.
  template <int L>
  static constexpr int kWide =
      simd::chunk_width<double, L>() < Lanes ? simd::chunk_width<double, L>() : Lanes;
  static constexpr int kSumWide = kWide<kSumBlock>;      ///< and of the short sums
  static constexpr int kMostSteps = B * kMaxTouchSteps;  ///< small steps in a block, for arrays on the stack

  /// How many rows of how many numbers.
  struct Rows {
    int rows, length;
  };
  /// The rows of a string: heard, moved, pushed (TouchSums), what the places hear, the pushes there, and
  /// mark()'s copy of what they hear.
  static constexpr std::array<Rows, 6> rows_for(int steps, int places) noexcept {
    const int pairs = places * (places + 1) / 2, F = steps * B;
    return {{{pairs, F}, {places, F}, {places * steps, B}, {places, F}, {places, F}, {places, F}}};
  }
  /// What init() takes.
  static constexpr bool sizes_ok(int partials, int steps, int points) noexcept {
    return partials >= 1 && steps >= 1 && steps <= kMaxTouchSteps && points >= 0 && points <= kMaxPoints;
  }

  /// open() with P places in use.
  template <int P>
  void open_as(double speed) noexcept BDSM_NONBLOCKING {
    constexpr std::size_t kStride = kMostSteps + kSumBlock;
    alignas(kCacheLine) double flows[P * kStride];
    row_.fill(0.0);
    touch_head<B, P, kWide<kSumLanes>>(table_.data(), chunks_, slow_, steps_, flows, kStride, row_.data(),
                                       places_);
    // What a place hears: its speed at both edges of the small step, and twice its share of the end's speed.
    const double twice = 2.0 * source_.weight * speed;
    for (std::size_t p = 0; p < static_cast<std::size_t>(P); ++p) {
      const double* f = flows + p * kStride;
      double* s = hears_.row(static_cast<int>(p));
      for (int m = 0; m < B; ++m)
        for (std::size_t j = 0; j < static_cast<std::size_t>(steps_); ++j, ++f, ++s)
          *s = fmadd(lever_[p][j], twice, f[0] + f[1]);
    }
    begin_pushes();
  }
  /// Nothing has been pushed yet in the open block.
  void begin_pushes() noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < in_use_; ++p) std::fill_n(pushes_.row(p), steps_ * B, 0.0);
    lawful_ = true;
    more_way_ = 0.0;
  }
  /// close() with P places in use.
  template <int P>
  void close_as(const double* moves) noexcept BDSM_NONBLOCKING {
    touch_tail<B, P, kWide<kBlockLanes>>(table_.data(), chunks_, slow_, steps_, moves, pushes_.row(0),
                                         pushes_.stride, places_);
  }

  /// y[i] += a[i - first] x for i from `first` up to `end`, which is a multiple of kSumBlock: eight at a
  /// time. The eight that `first` lies in begin before it, where the row `a` reads its leading zeros
  /// (TimeRows).
  static void add(double* BDSM_RESTRICT y, const double* BDSM_RESTRICT a, double x, int first,
                  int end) noexcept BDSM_NONBLOCKING {
    using V = simd::vec<double, kSumWide>;
    const V by = V::broadcast(x);
    for (int at = first / kSumBlock * kSumBlock; at < end; at += kSumBlock) {
      BDSM_SIMD_UNROLL
      for (int v = 0; v < kSumBlock; v += kSumWide)
        simd::store(y + at + v, simd::fmadd(V::load(a + (at - first) + v), by, V::load(y + at + v)));
    }
  }
  /// The pushes e at P places in small step j of sample m, into everything that hears of them later. Those
  /// before place `From` are 0 and stay out of it.
  template <int P, int From>
  void spread(int m, int j, const double (&e)[P]) noexcept BDSM_NONBLOCKING {
    using V = simd::vec<double, kSumWide>;
    const int i = steps_ * m + j, F = steps_ * B;
    V x[P];
    BDSM_SIMD_UNROLL
    for (int q = From; q < P; ++q) {
      x[q] = V::broadcast(e[q]);
      pushes_.row(q)[i] = e[q];
    }
    // y += sum_q a_q x_q for eight numbers in a row, the places one after the other.
    const auto take_in = [&x](double* y, const double* const(&a)[P]) noexcept BDSM_NONBLOCKING {
      BDSM_SIMD_UNROLL
      for (int v = 0; v < kSumBlock; v += kSumWide) {
        V sum = V::load(y + v);
        BDSM_SIMD_UNROLL
        for (int q = From; q < P; ++q) sum = simd::fmadd(V::load(a[q] + v), x[q], sum);
        simd::store(y + v, sum);
      }
    };
    // 1. What the places hear from the next small step on.
    for (int at = (i + 1) / kSumBlock * kSumBlock; at < F; at += kSumBlock)
      for (int p = 0; p < P; ++p) {
        const double* a[P];
        for (int q = From; q < P; ++q) a[q] = sums_.heard.row(RowByPair::of(p, q)) + (at - i - 1);
        take_in(hears_.row(p) + at, a);
      }
    // 2. What the row feels, from this sample on.
    for (int at = m / kSumBlock * kSumBlock; at < B; at += kSumBlock) {
      const double* a[P];
      for (int q = From; q < P; ++q) a[q] = sums_.pushed.row(q * steps_ + j) + (at - m);
      take_in(row_.data() + at, a);
    }
  }

  /// What mark() keeps of a block's start.
  struct Mark {
    TimeRows hears;               ///< hears_
    std::array<double, B> row{};  ///< row_
    double strength = 0.0;        ///< strength_
    int in_use = 1;               ///< in_use_
  };
  /// What walk_sample() finds.
  struct Walked {
    double loss = 0.0;      ///< the partials' dissipation [J]
    double felt = 0.0;      ///< what the damper took, the pulls of pull_more() with it [J]
    double struck = 0.0;    ///< what the hammer's felt did [J]
    double momentum = 0.0;  ///< what sum M_n v_n gained in the small steps [kg m/s]
    double carried = 0.0;   ///< the mean share of the pushes that the end carries [N]
  };
  /// Moves the walk on by sample m, in which the end's speed changes by d [m/s] and is `mean` in the mean,
  /// under the pushes that the block has had. Partial by partial, in double.
  ///
  /// A push e does tau e vbar in a small step, vbar the mean speed of its place. A damper that follows its
  /// law takes tau e^2 / c without anybody knowing vbar, so vbar is worked out for the strike point alone
  /// then, and for the damper's points when somebody else has had a word in their pulls or in the moves.
  Walked walk_sample(int m, double d, double mean) noexcept BDSM_NONBLOCKING {
    Walked w;
    const double h = source_.half, pressed = pressed_[static_cast<std::size_t>(m)];
    const std::size_t followed = lawful_ ? 1 : static_cast<std::size_t>(in_use_);
    const auto each = [this](auto&& f) noexcept BDSM_NONBLOCKING {
      for (std::size_t n = 0; n < static_cast<std::size_t>(partials_); ++n) f(n);
    };
    double before = 0.0, after = 0.0;
    // Half the end's change before the small steps, half after them.
    each([&](std::size_t n) noexcept BDSM_NONBLOCKING {
      walk_v_[n] = fmadd(-0.5 * share(static_cast<int>(n)), d, walk_v_[n]);
      before = fmadd(source_.end[n], walk_v_[n], before);
    });
    for (int j = 0; j < steps_; ++j) {
      std::array<double, kMaxTouchPlaces> e{};
      std::array<double, kMaxTouchPlaces> twice{};  // twice the mean speed of each place that is followed
      for (int p = 0; p < in_use_; ++p) {
        const auto k = static_cast<std::size_t>(p);
        const double lever = lever_[k][static_cast<std::size_t>(j)];
        e[k] = pushes_.row(p)[steps_ * m + j];
        w.carried += lever * e[k] / steps_;
        if (k < followed)
          twice[k] = 2.0 * lever * mean;
        else if (pressed > 0.0)
          w.felt += 2.0 * h * e[k] * e[k] / pressed;
      }
      each([&](std::size_t n) noexcept BDSM_NONBLOCKING {
        double push = 0.0;
        for (std::size_t k = 0; k < static_cast<std::size_t>(in_use_); ++k)
          push = fmadd(at_[k][n], e[k], push);
        const double v = walk_v_[n];
        const double v1 = fmadd(source_.y0[n], push,
                                v - fmadd(source_.c_q[n], fmadd(h, v, walk_q_[n]), source_.delta[n] * v));
        const double speed = 0.5 * (v + v1);
        w.loss += 2.0 * h * source_.delta[n] / source_.y0[n] * speed * speed;
        walk_q_[n] = fmadd(h, v + v1, walk_q_[n]);
        walk_v_[n] = v1;
        for (std::size_t k = 0; k < followed; ++k) twice[k] = fmadd(at_[k][n], v + v1, twice[k]);
      });
      w.struck += h * e[0] * twice[0];
      for (std::size_t k = 1; k < followed; ++k) w.felt -= h * e[k] * twice[k];
    }
    each([&](std::size_t n) noexcept BDSM_NONBLOCKING {
      after = fmadd(source_.end[n], walk_v_[n], after);
      walk_v_[n] = fmadd(-0.5 * share(static_cast<int>(n)), d, walk_v_[n]);
    });
    w.momentum = after - before;
    return w;
  }

  std::array<std::span<double>, kMaxTouchPlaces> at_;  ///< per place: its weight for each partial
  TouchSums sums_;                                     ///< what is heard and pushed; they do not change
  TimeRows hears_;                                     ///< s_p(i) as known so far, a row for each place [m/s]
  TimeRows pushes_;                                    ///< the pushes of this block, likewise [N]
  alignas(kCacheLine) std::array<double, B> row_{};    ///< row_push(m) as known so far [N]
  std::array<double, TimeRows::kLead + B> free_{};     ///< h_free(r) behind its leading zeros [N s/m]
  std::array<std::array<double, kMaxTouchSteps>, kMaxTouchPlaces> lever_{};  ///< psi_pj
  std::array<double, kMaxTouchPlaces> give_{};    ///< Y_pp, what a place gives way to a push there [s/kg]
  std::array<double, kMaxTouchPlaces> across_{};  ///< Y_hp, and to one at the strike point
  std::array<double, kMaxTouchPlaces> gain_{};    ///< g_p, the damper's [kg/s]
  std::array<double, kMaxTouchPlaces> taken_{};   ///< g_p Y_hp
  double gives_ = 0.0;                            ///< gives()
  double strength_ = 0.0;                         ///< c [kg/s]
  std::array<double, B> pressed_{};               ///< c in each sample of the block, while a damper is on
  double psi_ = 0.0;                              ///< the strike point's share of the end's place
  int steps_ = 0;                                 ///< K
  int places_ = 1;                                ///< the table's
  int in_use_ = 1;                                ///< of them, in this block
  bool open_ = false;                             ///< between open() and close()
  bool lawful_ = true;     ///< the damper pulls as its law says under the moves that close() is told
  double more_way_ = 0.0;  ///< how far the pulls since realign() carry the strike point, over h [m/s]
  Mark marked_;            ///< the open block's, once mark() was called
};

// ===========================================================================================================
// BlockKey
// ===========================================================================================================

/// One block of a key taken sample by sample: what the balance needs, per sample (BlockKey::audited_close).
/// Energies in joules. In every sample after - before = work - partials - dampers - felts + error, and what
/// the key holds after one sample it holds before the next, but for a throw or a catch between them.
template <int B>
struct BlockKeyAudit {
  std::array<double, B> before{};    ///< stored at the sample's start (after a throw): strings, hammer, felts
  std::array<double, B> after{};     ///< and at its end, before a catch
  std::array<double, B> work{};      ///< what the bridge did on the strings' ends
  std::array<double, B> partials{};  ///< the partials' losses, >= 0
  std::array<double, B> dampers{};   ///< what the damper took, >= 0 unless realign() had to follow
  std::array<double, B> felts{};     ///< what the hammer's felts took, >= 0 but for rounding
  /// What came from nowhere: what the felts did on the strings, less what hammer and felts gave for it. A few
  /// roundings, but where realign() moved strike points on which a felt had pressed; in the last sample it is
  /// also what the felts hold more for being where realign() put them.
  std::array<double, B> error{};
  double apart = 0.0;  ///< the largest BlockAudit::apart of its strings
};

/// One key while its hammer is near: the overview at the top of this file.
///
/// Life cycle: init from an arena and build from the key's prepared strings, at plan time; follow() names
/// where the bridge's moves will stand. When the hammer is to be thrown: the strings' states (string(c, t).
/// copy_state), set_strength, enter, catch_up, strike. Then for every sample before, (the bridge), after; for
/// every block close and open. When the hammer has been caught (clear, stop) and the block closed, the states
/// go back. It owns no memory: the arena must outlive it. One thread at a time.
template <int B, int Lanes = kBlockLanes>
class BlockKey {
 public:
  using String = SpineString<B, Lanes>;
  static constexpr int kBlock = B;                             ///< the samples in a block
  static constexpr int kMaxFelts = kMaxHammerFelts;            ///< most unison strings
  static constexpr int kDirections = 2;                        ///< in which each of them moves
  static constexpr int kMaxStrings = kMaxFelts * kDirections;  ///< strings as the engine counts them

  /// What init() needs to know.
  struct Size {
    int felts = 0;                            ///< unison strings, 1 to kMaxFelts
    std::array<int, kMaxStrings> partials{};  ///< of string t of unison string c, at kDirections c + t
    int steps = 1;                            ///< K, small steps in a sample
    int points = 0;                           ///< of the key's damper; 0 without one
  };
  /// One unison string and the hammer's felt on it, for build().
  template <class T>
  struct Unison {
    std::array<const CBString<T>*, kDirections> string{};  ///< its two directions of motion
    std::array<double, kDirections> weight{1.0, 1.0};      ///< w: the end's speed over the row's
    std::array<int, kDirections> row{};  ///< on which of the key's rows each stands, 0 to kMaxStrings - 1
    std::array<double, kDirections> share{};  ///< a: how fast the felt closes per speed of the strike point
  };

  /// An uninitialized key (felts() 0) until init.
  BlockKey() noexcept = default;
  /// Not copyable: its strings are views of an arena.
  BlockKey(const BlockKey&) = delete;
  BlockKey& operator=(const BlockKey&) = delete;

  // ---------------------------------------------------------------------------------------------------------
  // Plan time
  // ---------------------------------------------------------------------------------------------------------

  /// Arena bytes init() uses (exactly); 0 for what it refuses.
  static std::size_t required_bytes(const Size& s) noexcept {
    if (s.felts < 1 || s.felts > kMaxFelts) return 0;
    std::size_t bytes = 0;
    for (int i = 0; i < s.felts * kDirections; ++i) {
      const std::size_t one = String::required_bytes(s.partials[at(i)], s.steps, s.points);
      if (one == 0) return 0;
      bytes += one;
    }
    return bytes;
  }
  /// Carves the strings from the arena. invalid_argument for sizes out of range (the arena untouched),
  /// out_of_memory if they do not fit; after a failure the key is uninitialized. Plan time.
  Status init(Arena& arena, const Size& s) noexcept {
    felts_ = 0;
    built_ = thrown_ = false;
    evaluations_ = careful_ = misses_ = 0;
    if (required_bytes(s) == 0) return Status::invalid_argument;
    for (int i = 0; i < s.felts * kDirections; ++i)
      if (const Status st = strings_[at(i)].init(arena, s.partials[at(i)], s.steps, s.points);
          st != Status::ok)
        return st;
    felts_ = s.felts;
    steps_ = s.steps;
    return Status::ok;
  }
  /// Makes the tables of a key whose felts() unison strings are `strings`, each struck at its interior port
  /// `hammer_port` through a felt of law `felt`, by a hammer that gains y0 [m/(N s)] of speed per newton in a
  /// small step (tau over its mass: ModalBank::y0 of its bank). sample_s: a sample [s]. The hammer is at rest
  /// and every damper lifted.
  ///
  /// invalid_argument unless the law is valid(), y0 and sample_s are positive and finite, every share is
  /// finite, every row is within the key's, and every string is one that SpineString::build takes; the key is
  /// then not built(). Plan time: some 2 us a partial.
  template <class T>
  Status build(std::span<const Unison<T>> strings, int hammer_port, const ContactLaw& felt, double y0,
               double sample_s) noexcept {
    built_ = thrown_ = false;
    if (felts_ == 0 || strings.size() != at(felts_) || !felt.valid() || !(y0 > 0.0) || !std::isfinite(y0) ||
        !(sample_s > 0.0) || !std::isfinite(sample_s))
      return Status::invalid_argument;
    rows_ = 0;
    for (int c = 0; c < felts_; ++c)
      for (int t = 0; t < kDirections; ++t) {
        const Unison<T>& u = strings[at(c)];
        const int row = u.row[at(t)];
        if (row < 0 || row >= kMaxStrings || !std::isfinite(u.share[at(t)]) || u.string[at(t)] == nullptr)
          return Status::invalid_argument;
        if (const Status s = string(c, t).build(*u.string[at(t)], hammer_port, sample_s, u.weight[at(t)]);
            s != Status::ok)
          return s;
        row_of_[at(c * kDirections + t)] = row;
        rows_ = std::max(rows_, row + 1);
        felt_[at(c)].share[at(t)] = u.share[at(t)];
      }
    half_ = 0.5 * sample_s / steps_;
    y0_ = y0;
    away_ = half_ * y0;
    law_ = SmallStepLaw(felt, 2.0 * half_);
    speed_ = 0.0;
    built_ = true;
    weigh();
    return Status::ok;
  }
  /// Where the moves of the key's row r stand [m/s]: B doubles, the block's sample m at m, written by whoever
  /// solves the bridge before after(m). They must outlive the key's use. At any time between two blocks.
  void follow(int r, const double* moves) noexcept BDSM_NONBLOCKING { moves_[at(r)] = moves; }

  // ---------------------------------------------------------------------------------------------------------
  // In: a hammer is to be thrown
  // ---------------------------------------------------------------------------------------------------------

  /// String t of unison string c: its partials' state, to be set before enter() and taken after close().
  [[nodiscard]] String& string(int c, int t) noexcept BDSM_NONBLOCKING {
    return strings_[at(c * kDirections + t)];
  }
  [[nodiscard]] const String& string(int c, int t) const noexcept BDSM_NONBLOCKING {
    return strings_[at(c * kDirections + t)];
  }
  /// The strength of the damper on that string from the next sample on [kg/s] (SpineString::set_strength,
  /// whose status it returns).
  Status set_strength(int c, int t, double strength) noexcept BDSM_NONBLOCKING {
    const Status s = string(c, t).set_strength(strength);
    weigh();
    return s;
  }
  /// The key goes in here at a block's start, its hammer at rest and out of the strings' reach: opens the
  /// block from the strings' states. Per row r: its place [m] and its speed [m/s] then. gaps[c] [m]: the
  /// felt's compression if hammer and string stood where they are counted from, negative for a gap; the
  /// hammer's throw needs only by how much these differ. O(partials).
  void enter(const double* places, const double* speeds, const double* gaps) noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < felts_; ++c) {
      Felt& f = felt_[at(c)];
      f.d = gaps[c];
      for (int t = 0; t < kDirections; ++t) f.d = fmadd(f.share[at(t)], place(c, t, places), f.d);
      f.last = {};
      f.mean = 0.0;
      f.reached = false;
    }
    speed_ = 0.0;
    thrown_ = false;
    open(speeds);
  }
  /// The block's first `passed` samples, which the bridge has gone through already, for a key that has just
  /// entered: its strings under their dampers, with the moves that stand where follow() said. Audit: as for
  /// before(), so that the block in which a hammer is thrown can be audited too.
  template <bool Audit = false>
  void catch_up(int passed) noexcept BDSM_NONBLOCKING {
    for (int m = 0; m < passed; ++m) {
      before<Audit>(m);
      after(m);
    }
  }
  /// The hammer is thrown before the next sample, at `speed` > 0 [m/s], from wherever it is, as
  /// Piano::throw_hammer does it: the nearest of the strings that it is to strike two samples of travel away,
  /// the others as much farther as they lie. first: the first unison string that it is to strike (1 with the
  /// una corda pedal: the shifted hammer misses the one before). A key's last string it strikes always.
  void strike(double speed, int first = 0) noexcept BDSM_NONBLOCKING {
    first = std::min(first, felts_ - 1);
    double nearest = felt_[at(first)].d;
    for (int c = first + 1; c < felts_; ++c) nearest = std::fmax(nearest, felt_[at(c)].d);
    const double gap = 4.0 * half_ * steps_ * speed;
    double open[kMaxFelts];
    for (int c = 0; c < felts_; ++c) open[c] = felt_[at(c)].d - nearest - gap;
    fly(speed, open, first);
  }
  /// A hammer in flight as it is: its speed [m/s] and its felts' compressions [m], those before `first` out
  /// of its reach. For a key that comes over from another form of the step.
  void fly(double speed, const double* compressions, int first = 0) noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < felts_; ++c) {
      Felt& f = felt_[at(c)];
      f.d = compressions[c];
      f.last = {};
      f.reached = c >= first;
    }
    speed_ = speed;
    thrown_ = true;
  }
  /// Another felt from the next sample on: the una corda pedal turns a softer side to the strings. A felt
  /// that is compressed must not change, for its stored energy would: right after strike() none is. False,
  /// changing nothing, if one is, or for a law that is not valid().
  bool set_felt(const ContactLaw& felt) noexcept BDSM_NONBLOCKING {
    if (!felt.valid()) return false;
    for (int c = 0; c < felts_; ++c)
      if (felt_[at(c)].reached && felt_[at(c)].d > 0.0) return false;
    law_ = SmallStepLaw(felt, 2.0 * half_);
    return true;
  }

  // ---------------------------------------------------------------------------------------------------------
  // Block by block, sample by sample
  // ---------------------------------------------------------------------------------------------------------

  /// Opens a block: speeds[r], row r's speed now [m/s]. enter() has opened the first.
  void open(const double* speeds) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strings(); ++s) strings_[at(s)].open(speeds[row_of_[at(s)]]);
  }
  /// Sample m before the bridge: the key's small steps, the felts' forces in each (the overview's "One small
  /// step"). With Audit the hammer's and the felts' books are kept, which audited_close() needs of every
  /// sample of its block.
  template <bool Audit = false>
  void before(int m) noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < felts_; ++c) felt_[at(c)].mean = 0.0;
    if constexpr (Audit) held_before_[at(m)] = stored(), felts_took_[at(m)] = 0.0;
    for (int j = 0, i = steps_ * m; j < steps_; ++j, ++i) {
      // 1. How far each compression would go if no felt pushed.
      FeltStep step[kMaxFelts];
      for (int c = 0; c < felts_; ++c) {
        const Felt& f = felt_[at(c)];
        double twice = 2.0 * speed_;
        for (int t = 0; t < kDirections; ++t) twice = fmadd(f.share[at(t)], string(c, t).hears(i), twice);
        step[c].law = f.reached ? &law_ : nullptr;
        step[c].d = f.d;
        step[c].way = half_ * twice;
        step[c].open = f.open;
        step[c].start = f.expected();
      }
      // 2. The forces.
      double F[kMaxFelts] = {};
      if (thrown_) {
        const FeltSolve how = solve_felts(step, felts_, away_, F);
        evaluations_ += static_cast<std::uint64_t>(how.evaluations);
        careful_ += how.careful ? 1U : 0U;
        misses_ += how.converged ? 0U : 1U;
      }
      // 3. The hammer, the compressions, and the strings, whose dampers pull whether a felt pushes or not.
      double all = 0.0;
      for (int c = 0; c < felts_; ++c) all += F[c];
      speed_ = fmadd(-y0_, all, speed_);
      for (int c = 0; c < felts_; ++c) {
        Felt& f = felt_[at(c)];
        const double d = f.d + (step[c].way - fmadd(away_, all, f.open * F[c]));
        if constexpr (Audit)
          if (f.reached)
            felts_took_[at(m)] += F[c] * (d - f.d) - (law_.law().potential(d) - law_.law().potential(f.d));
        f.d = d;
        f.last = {F[c], f.last[0], f.last[1]};
        f.mean += F[c] / steps_;
        for (int t = 0; t < kDirections; ++t) string(c, t).push(m, j, -(f.share[at(t)] * F[c]));
      }
    }
    if constexpr (Audit) held_after_[at(m)] = stored();
  }
  /// What the key's strings push on its row r in sample m, all of it [N]: to be added to what the row's other
  /// strings push (SpineString::row_push). After before(m).
  [[nodiscard]] double push(int r, int m) const noexcept BDSM_NONBLOCKING {
    double y = 0.0;
    for (int s = 0; s < strings(); ++s)
      if (row_of_[at(s)] == r) y += strings_[at(s)].row_push(m);
    return y;
  }
  /// Sample m after the bridge, whose moves in it stand where follow() said.
  void after(int m) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strings(); ++s) strings_[at(s)].moved(m, moves_[at(row_of_[at(s)])][m]);
  }
  /// The same with the moves of that sample at hand: move[r] is row r's. What follow() named is then read at
  /// close() alone.
  void after(int m, const double* move) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strings(); ++s) strings_[at(s)].moved(m, move[row_of_[at(s)]]);
  }
  /// The block is over: the strings' partials take in its pushes and the rows' moves.
  void close() noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strings(); ++s) strings_[at(s)].close(moves_[at(row_of_[at(s)])]);
  }
  /// close() with the block's books, every sample of which has gone through before<true>(), and its last
  /// word, if there was one, through realign<true>(): places[r] [m] and speeds[r] [m/s] are row r's at the
  /// block's start.
  void audited_close(const double* places, const double* speeds,
                     BlockKeyAudit<B>& audit) noexcept BDSM_NONBLOCKING {
    audit = {};
    audit.before = held_before_, audit.after = held_after_, audit.felts = felts_took_;
    // What hammer and felts gave the strings by their own books; what the strings got comes in below.
    for (std::size_t m = 0; m < static_cast<std::size_t>(B); ++m)
      audit.error[m] = held_after_[m] - held_before_[m] + felts_took_[m];
    const double T = 2.0 * half_ * steps_;
    for (int s = 0; s < strings(); ++s) {
      String& one = strings_[at(s)];
      const int r = row_of_[at(s)];
      const double w = one.source().weight;
      BlockAudit<B> a;
      one.audited_close(moves_[at(r)], w * places[r], w * speeds[r], a);
      for (std::size_t m = 0; m < static_cast<std::size_t>(B); ++m) {
        audit.before[m] += a.energy[m];
        audit.after[m] += a.energy[m + 1];
        audit.work[m] = fmadd(T * a.reaction[m], a.end_speed[m], audit.work[m]);
        audit.partials[m] += a.dissipated[m];
        audit.dampers[m] += a.felt[m];
        audit.error[m] += a.struck[m];
      }
      audit.apart = std::fmax(audit.apart, a.apart);
    }
  }

  // ---------------------------------------------------------------------------------------------------------
  // The block again, and the bridge's last word
  // ---------------------------------------------------------------------------------------------------------

  /// Keeps the block's start for back(): right after open() or enter(). It takes, together with back() and
  /// realign(), about 0.1 us a string on which no damper lies.
  void mark() noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strings(); ++s) strings_[at(s)].mark();
    marked_ = {felt_, law_, speed_, thrown_};
  }
  /// The block again from there, as if nothing had happened in it: throws and strengths are to be told once
  /// more. Only the counters go on (evaluations(), careful(), misses()): they count work.
  void back() noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < strings(); ++s) strings_[at(s)].back();
    felt_ = marked_.felt, law_ = marked_.law, speed_ = marked_.speed, thrown_ = marked_.thrown;
  }
  /// Between the block's last sample and close(): in truth row r's speed has changed by off[r][m] [m/s]
  /// more in sample m than after() was told, and pull_more() may have brought pulls. The felts'
  /// compressions follow the strike points there; every force stays as it was found. May come again with
  /// what has changed since. With Audit the books of the block's last sample follow: what the felts hold
  /// now, and BlockKeyAudit::error.
  template <bool Audit = false>
  void realign(const double* const* off) noexcept BDSM_NONBLOCKING {
    double held = 0.0;
    if constexpr (Audit) held = stored();
    for (int c = 0; c < felts_; ++c)
      for (int t = 0; t < kDirections; ++t)
        felt_[at(c)].d = fmadd(felt_[at(c)].share[at(t)],
                               string(c, t).realign(off[row_of_[at(c * kDirections + t)]]), felt_[at(c)].d);
    if constexpr (Audit) held_after_[at(B - 1)] += stored() - held;
  }

  /// Between two blocks: the strike point of the string under felt c is `by` [m] farther in direction t than
  /// the key's own steps have brought it. The felt's compression follows; no force changes.
  void shift(int c, int t, double by) noexcept BDSM_NONBLOCKING {
    felt_[at(c)].d = fmadd(felt_[at(c)].share[at(t)], by, felt_[at(c)].d);
  }

  // ---------------------------------------------------------------------------------------------------------
  // Out: the hammer is caught
  // ---------------------------------------------------------------------------------------------------------

  /// The hammer is on its way back, and every felt that can reach its string is open by `distance` [m] or
  /// more. Between two samples.
  [[nodiscard]] bool clear(double distance) const noexcept BDSM_NONBLOCKING {
    if (!thrown_ || !(speed_ < 0.0)) return false;
    for (int c = 0; c < felts_; ++c)
      if (felt_[at(c)].reached && felt_[at(c)].d > -distance) return false;
    return true;
  }
  /// The hammer stops where it is and touches nothing any more. Returns the kinetic energy that it had [J].
  double stop() noexcept BDSM_NONBLOCKING {
    const double lost = kinetic();
    speed_ = 0.0;
    thrown_ = false;
    for (int c = 0; c < felts_; ++c) felt_[at(c)].reached = false;
    return lost;
  }
  /// At a block's edge, the rows being at `places` [m]: felt c's gap as enter() takes it. O(partials).
  [[nodiscard]] double gap(int c, const double* places) const noexcept BDSM_NONBLOCKING {
    double g = felt_[at(c)].d;
    for (int t = 0; t < kDirections; ++t) g = fmadd(-felt_[at(c)].share[at(t)], place(c, t, places), g);
    return g;
  }

  // ---------------------------------------------------------------------------------------------------------
  // Queries
  // ---------------------------------------------------------------------------------------------------------

  /// The unison strings, each with a felt of the hammer; 0 until init.
  [[nodiscard]] int felts() const noexcept BDSM_NONBLOCKING { return felts_; }
  /// The strings as the engine counts them: every direction of motion is one.
  [[nodiscard]] int strings() const noexcept BDSM_NONBLOCKING { return felts_ * kDirections; }
  /// The rows of the bridge that they stand on, counted up to the last one that a string stands on.
  [[nodiscard]] int rows() const noexcept BDSM_NONBLOCKING { return rows_; }
  /// build() has succeeded since the last init().
  [[nodiscard]] bool built() const noexcept { return built_; }
  /// The hammer is between its throw and its catch.
  [[nodiscard]] bool thrown() const noexcept BDSM_NONBLOCKING { return thrown_; }
  /// Its speed, positive towards the strings [m/s].
  [[nodiscard]] double speed() const noexcept BDSM_NONBLOCKING { return speed_; }
  /// Its kinetic energy [J].
  [[nodiscard]] double kinetic() const noexcept BDSM_NONBLOCKING { return kinetic(speed_); }
  /// What that would be at a speed of v [m/s].
  [[nodiscard]] double kinetic(double v) const noexcept BDSM_NONBLOCKING {
    return half_ / y0_ * v * v;  // m = tau / y0
  }
  /// What the hammer and its felts hold now [J]: with the strings' energies all that the key holds.
  [[nodiscard]] double stored() const noexcept BDSM_NONBLOCKING {
    double e = kinetic();
    for (int c = 0; c < felts_; ++c)
      if (felt_[at(c)].reached) e += law_.law().potential(felt_[at(c)].d);
    return e;
  }
  /// stored() at the start of sample m, which has gone through before<true>() [J].
  [[nodiscard]] double held_before(int m) const noexcept BDSM_NONBLOCKING { return held_before_[at(m)]; }
  /// The same at that sample's end.
  [[nodiscard]] double held_after(int m) const noexcept BDSM_NONBLOCKING { return held_after_[at(m)]; }
  /// What the felts took in that sample [J].
  [[nodiscard]] double felts_took(int m) const noexcept BDSM_NONBLOCKING { return felts_took_[at(m)]; }
  /// Felt c's compression now [m], negative for a gap.
  [[nodiscard]] double compression(int c) const noexcept BDSM_NONBLOCKING { return felt_[at(c)].d; }
  /// Felt c's mean force over the last sample [N].
  [[nodiscard]] double force(int c) const noexcept BDSM_NONBLOCKING { return felt_[at(c)].mean; }
  /// How often the felts' law has been evaluated since init().
  [[nodiscard]] std::uint64_t evaluations() const noexcept BDSM_NONBLOCKING { return evaluations_; }
  /// The small steps since then that needed the slower way (solve_felts).
  [[nodiscard]] std::uint64_t careful() const noexcept BDSM_NONBLOCKING { return careful_; }
  /// And those whose forces were not found within its rounds.
  [[nodiscard]] std::uint64_t misses() const noexcept BDSM_NONBLOCKING { return misses_; }

 private:
  /// A container's index from an int that is not negative.
  static constexpr std::size_t at(int i) noexcept BDSM_NONBLOCKING { return static_cast<std::size_t>(i); }

  /// The hammer's felt on one unison string.
  struct Felt {
    std::array<double, kDirections> share{};  ///< a_ct
    double open = 0.0;                        ///< open_c [m/N]
    double d = 0.0;                           ///< d_c [m]
    std::array<double, 3> last{};  ///< the forces of the last three small steps, the latest first [N]
    double mean = 0.0;             ///< the mean force over the last sample [N]
    bool reached = false;          ///< the hammer can touch this string

    /// What the next force will be about: a parabola through the last three; a straight line, or 0, while
    /// there are fewer.
    [[nodiscard]] double expected() const noexcept BDSM_NONBLOCKING {
      if (!(last[0] > 0.0 && last[1] > 0.0)) return 0.0;
      const double next = last[2] > 0.0 ? 3.0 * (last[0] - last[1]) + last[2] : 2.0 * last[0] - last[1];
      return std::fmax(next, 0.0);
    }
  };

  /// What mark() keeps of the hammer at a block's start.
  struct Mark {
    std::array<Felt, kMaxFelts> felt{};  ///< felt_
    SmallStepLaw law;                    ///< law_
    double speed = 0.0;                  ///< speed_
    bool thrown = false;                 ///< thrown_
  };

  /// open_c of every felt, whenever what the strings give way by has changed.
  void weigh() noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < felts_; ++c) {
      double b = 0.0;
      for (int t = 0; t < kDirections; ++t) {
        const double a = felt_[at(c)].share[at(t)];
        b = fmadd(a * a, string(c, t).gives(), b);
      }
      felt_[at(c)].open = half_ * b;
    }
  }
  /// Where string t of unison string c is at the strike point, its row being at places[row].
  [[nodiscard]] double place(int c, int t, const double* places) const noexcept BDSM_NONBLOCKING {
    const String& s = string(c, t);
    return s.place(s.source().weight * places[row_of_[at(c * kDirections + t)]]);
  }

  std::array<String, kMaxStrings> strings_;             ///< string t of unison string c at kDirections c + t
  std::array<Felt, kMaxFelts> felt_{};                  ///< the hammer's felts, one on each unison string
  std::array<int, kMaxStrings> row_of_{};               ///< the row on which each string stands
  std::array<const double*, kMaxStrings> moves_{};      ///< follow()
  SmallStepLaw law_;                                    ///< the felt's
  double half_ = 0.0;                                   ///< h, half a small step [s]
  double y0_ = 0.0;                                     ///< y, the hammer's [m/(N s)]
  double away_ = 0.0;                                   ///< h y [m/N]
  double speed_ = 0.0;                                  ///< V [m/s]
  int felts_ = 0;                                       ///< unison strings
  int steps_ = 1;                                       ///< K
  int rows_ = 0;                                        ///< rows()
  bool built_ = false;                                  ///< built()
  bool thrown_ = false;                                 ///< thrown()
  Mark marked_;                                         ///< the open block's, once mark() was called
  std::uint64_t evaluations_ = 0;                       ///< evaluations()
  std::uint64_t careful_ = 0;                           ///< careful()
  std::uint64_t misses_ = 0;                            ///< misses()
  std::array<double, B> held_before_{}, held_after_{};  ///< audited: stored() around each sample of the block
  std::array<double, B> felts_took_{};                  ///< and what the felts took in it
};

}  // namespace bdsm
