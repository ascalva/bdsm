// -- Resonators / FdnTail design: the line lengths, the loss fit, the taps, configure() ---------------------
// OBJECT:    the plan-time half of FdnTail (fdn_tail.hpp): the line-length search (fdn::line_lengths),
//            the loss fit (fdn::fit_loss, a projected Levenberg-Marquardt), the sections' coefficients
//            and their stored form (fdn::shelf_coeffs, fdn::store_shelf), the default taps, FdnTail's
//            validate() and configure(), the design's queries (line_gain, target_gain, target_t60),
//            and the instantiations for float and double.
// INVARIANT: every design keeps its bounds whatever its inputs: fit_loss's gain at most
//            exp(-c w_floor) and every zero above its pole, each stored section passing at most 1 at
//            DC, each line's stored gain at most its floor target; line_lengths returns ok only with a
//            sum within kLengthSlack of the total; validate() refuses (invalid_argument) exactly the p
//            and fs that init() or configure() refuse whatever the capacity; nothing here allocates,
//            and nothing here runs on the audio thread.
// ENFORCED:  test: test_fdn_tail.cpp, the cases named at each function, among them "FdnTail::validate
//            is configure()'s refusals, without an arena or the fit" (validate against configure on
//            each refusal and on random parameter sets); test_realtime.cpp's "T5 no allocation in the
//            high-band FDN and its drive high-pass" (configure() under the allocation hook). That none
//            of it runs on the audio thread is a convention: no function here is BDSM_NONBLOCKING, and
//            the per-sample path (fdn_tail.hpp) calls none of them.
// SEE:       fdn_tail.hpp (the model, the per-sample tick, the overview); ADR-0002 5.5 and 5.7;
//            la/dense.hpp (the Cholesky solve the fit uses).
//
// Overview. A feedback delay network is a handful of echoes that feed each other: 16 or 32 delay lines, whose
// ends are mixed and sent round again. fdn_tail.hpp explains why that sounds like a soundboard's many crowded
// high modes. Two things make it a particular board. The lines' lengths, together, say how many modes there
// are to the hertz; and a small filter at the end of each line says how fast they die away, the high ones
// sooner. This file finds both. From top to bottom:
//
//   1. line_lengths: as many different prime numbers as there are lines, spread around their mean, whose sum
//      is the wanted total. First every line takes the prime nearest to its place, then lines are moved to
//      other primes until the sum is right;
//   2. fit_loss: the loss filter of one line, a gain and up to 12 sections, each with a pole and a zero. The
//      filter should lose more the higher the frequency, in proportion, which no small filter does exactly.
//      So its numbers are found by going downhill from several starts (descend) and keeping the best;
//   3. shelf_coeffs and store_shelf: a section's three coefficients, and how they are rounded so that no
//      section ever makes anything louder;
//   4. default_mic_taps: how the two microphones listen to the lines;
//   5. plan_network: what configure() decides before any fit: whether the parameters can be met, and the
//      lengths. validate() is this step alone;
//   6. design_losses: every line's filter, with one number of sections for all, the smallest that is good
//      enough;
//   7. FdnTail::configure: the plan, the losses, and then everything is stored where the per-sample tick
//      reads it.
//
// The design runs in double, while an instrument is built or changed; only what the tick reads is rounded to
// T. Its work arrays are on the stack (about 21 KB in a descent, about 7 KB in each of design_losses' three
// sets of fits), so nothing allocates.
#include "bdsm/resonators/fdn_tail.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <span>

#include "bdsm/la/dense.hpp"

namespace bdsm {

namespace {

// ===========================================================================================================
// Constants and the seeded generator
// ===========================================================================================================

constexpr double kPi = 3.14159265358979323846;                    ///< pi, to double's precision
constexpr double kLn1000 = 6.907755278982137;                     ///< 3 ln 10: T60 = kLn1000 / sigma
constexpr double kInf = std::numeric_limits<double>::infinity();  ///< also for an error that is not a number

/// SplitMix64, a small random generator: a counter that goes on by a fixed odd number, its bits then mixed.
/// The same seed gives the same numbers on every machine, so a design depends on its parameters alone.
struct SplitMix64 {
  std::uint64_t counter;  ///< the seed, before the first number is drawn

  /// The next 64 random bits. The step (2^64 over the golden ratio), the shifts and the factors are the
  /// generator's published ones.
  std::uint64_t next() noexcept {
    std::uint64_t bits = (counter += 0x9e3779b97f4a7c15ULL);
    bits = (bits ^ (bits >> 30)) * 0xbf58476d1ce4e5b9ULL;
    bits = (bits ^ (bits >> 27)) * 0x94d049bb133111ebULL;
    return bits ^ (bits >> 31);
  }
  /// A number in [0, 1), from the 53 highest bits: as many as a double holds.
  double uniform() noexcept { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
};

// ===========================================================================================================
// The line lengths: distinct primes with a given sum (line_lengths' steps)
// ===========================================================================================================

// How far line_lengths looks. All of these are chosen.
constexpr int kShortestLine = 17;     ///< no line is shorter [samples]
constexpr double kWindowBelow = 0.8;  ///< the primes looked at begin at this share of mean (1 - spread) ...
constexpr double kWindowAbove = 1.2;  ///< ... and end at this one of mean (1 + spread): room to move
constexpr int kWindowRoom = 16;       ///< ... and this many samples higher, for short lines
constexpr int kNear = 3;              ///< a line moves at most to its third free prime
constexpr int kMostRounds = 256;      ///< so many moves at most; a set that needs more is not found

/// The stretch of whole numbers whose primes the lines may take, both ends included.
struct PrimeWindow {
  int lowest = 0;   ///< [samples]
  int highest = 0;  ///< [samples]
  /// Whether a length lies in it.
  [[nodiscard]] bool contains(int length) const noexcept { return length >= lowest && length <= highest; }
};

/// The primes one line could move to in one direction, the nearest first.
struct NearPrimes {
  int prime[kNear] = {};  ///< the first `count` hold
  int count = 0;          ///< how many there are: fewer than kNear at the window's ends
};

/// Two lines to move at once, one to a longer length and one to a shorter one.
struct PairMove {
  int longer_line = -1;    ///< which line grows; -1: no pair helps
  int longer_length = 0;   ///< ... and to what [samples]
  int shorter_line = -1;   ///< which line shrinks
  int shorter_length = 0;  ///< ... and to what [samples]
  int still_missing = 0;   ///< how far the sum is off afterwards, without its sign [samples]
};

/// Whether n is prime: trial division by 2, then by odd d while d <= n / d (d * d <= n, without
/// overflow). The lengths are at most a few thousand, so this is cheap.
bool is_prime(int n) noexcept {
  if (n < 2) return false;
  if (n % 2 == 0) return n == 2;
  for (int d = 3; d <= n / d; d += 2)
    if (n % d == 0) return false;
  return true;
}

/// Whether one of these lines has this length already.
bool taken(std::span<const int> lines, int length) noexcept {
  return std::find(lines.begin(), lines.end(), length) != lines.end();
}

/// Where the lines should lie: evenly over mean (1 +- spread (1 - 1/L)), each moved by lot by up to a quarter
/// of their distance, and dealt out to the lines by lot (Fisher and Yates's shuffle).
void draw_places(double mean, double spread, std::uint64_t seed, std::span<double> place) noexcept {
  const int L = static_cast<int>(place.size());
  SplitMix64 rng{seed};
  for (int i = 0; i < L; ++i) {
    const double from_0_to_1 = (i + 0.5) / L;
    const double even = mean * (1.0 + spread * (2.0 * from_0_to_1 - 1.0));
    place[static_cast<std::size_t>(i)] = even + mean * spread / L * (rng.uniform() - 0.5);
  }
  for (int i = L - 1; i > 0; --i) {
    const int j = static_cast<int>(rng.next() % static_cast<std::uint64_t>(i + 1));
    std::swap(place[static_cast<std::size_t>(i)], place[static_cast<std::size_t>(j)]);
  }
}

/// The free prime nearest to `place`, the lower of two that are equally near; 0 if the window has none left.
int nearest_free_prime(double place, const PrimeWindow& window, std::span<const int> lines) noexcept {
  const int middle = static_cast<int>(std::lround(place));
  for (int distance = 0; distance <= window.highest; ++distance)
    for (const int length : {middle - distance, middle + distance})
      if (window.contains(length) && is_prime(length) && !taken(lines, length)) return length;
  return 0;
}

/// Up to kNear free primes beyond the length `from`, in direction +1 or -1.
NearPrimes free_primes_beyond(int from, int direction, const PrimeWindow& window,
                              std::span<const int> lines) noexcept {
  NearPrimes near;
  for (int length = from + direction; near.count < kNear && window.contains(length); length += direction)
    if (is_prime(length) && !taken(lines, length)) near.prime[near.count++] = length;
  return near;
}

/// Moves one line to its next free prime toward the wanted sum: the line whose move leaves the least missing.
/// `missing` is the wanted sum less the present one, and is kept up to date. False, moving nothing, where
/// every such move would leave as much missing as before, or more.
bool move_one_line(std::span<int> lines, const PrimeWindow& window, int& missing) noexcept {
  const int direction = missing > 0 ? 1 : -1;
  std::size_t best_line = 0;
  int best_length = 0;  // none yet
  int least = std::abs(missing);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    const NearPrimes near = free_primes_beyond(lines[i], direction, window, lines);
    if (near.count == 0) continue;
    const int left = std::abs(missing - (near.prime[0] - lines[i]));
    if (left < least) {
      best_line = i;
      best_length = near.prime[0];
      least = left;
    }
  }
  if (best_length == 0) return false;
  missing -= best_length - lines[best_line];
  lines[best_line] = best_length;
  return true;
}

/// Looks for the shorter line to go with line `longer_line` at `longer_length`, and puts the pair into `best`
/// if it leaves less missing than the pair there.
void pair_with_shorter(std::span<const int> lines, const NearPrimes (&below)[fdn::kMaxLines], int longer_line,
                       int longer_length, int missing, PairMove& best) noexcept {
  const int grows = longer_length - lines[static_cast<std::size_t>(longer_line)];
  for (int j = 0; j < static_cast<int>(lines.size()); ++j) {
    if (j == longer_line) continue;
    for (int b = 0; b < below[j].count; ++b) {
      const int shorter_length = below[j].prime[b];
      if (shorter_length == longer_length) continue;  // two lines may not take the same prime
      const int left = std::abs(missing - grows - (shorter_length - lines[static_cast<std::size_t>(j)]));
      if (left < best.still_missing) best = {longer_line, longer_length, j, shorter_length, left};
    }
  }
}

/// Moves two lines, one up and one down, each to one of its kNear nearest free primes: the pair that leaves
/// the least missing. For when every line's next prime is at least twice as far off as what is missing.
/// False, moving nothing, where no pair leaves less missing than before.
bool move_two_lines(std::span<int> lines, const PrimeWindow& window, int& missing) noexcept {
  const int L = static_cast<int>(lines.size());
  NearPrimes above[fdn::kMaxLines], below[fdn::kMaxLines];
  for (int i = 0; i < L; ++i) {
    const int length = lines[static_cast<std::size_t>(i)];
    above[i] = free_primes_beyond(length, 1, window, lines);
    below[i] = free_primes_beyond(length, -1, window, lines);
  }
  PairMove best;
  best.still_missing = std::abs(missing);
  for (int i = 0; i < L; ++i)
    for (int a = 0; a < above[i].count; ++a)
      pair_with_shorter(lines, below, i, above[i].prime[a], missing, best);
  if (best.longer_line < 0) return false;

  int& longer = lines[static_cast<std::size_t>(best.longer_line)];
  int& shorter = lines[static_cast<std::size_t>(best.shorter_line)];
  missing -= (best.longer_length - longer) + (best.shorter_length - shorter);
  longer = best.longer_length;
  shorter = best.shorter_length;
  return true;
}

}  // namespace

namespace fdn {

/// Refuses what the header lists, gives every line the prime nearest to its place, and moves lines until the
/// sum is right.
Status line_lengths(int total, double spread, std::uint64_t seed, std::span<int> out) noexcept {
  // 1. What cannot be: refused before out is written.
  const int L = static_cast<int>(out.size());
  if (!valid_line_count(L)) return Status::invalid_argument;
  if (total < L * kMinMeanLength) return Status::invalid_argument;
  if (!(spread >= 0.0 && spread <= kMaxLengthSpread)) return Status::invalid_argument;

  // 2. A place for every line, and the primes that may be taken.
  const double mean = static_cast<double>(total) / L;
  double place[kMaxLines];
  draw_places(mean, spread, seed, std::span<double>(place, out.size()));
  const int lowest = static_cast<int>(std::floor(kWindowBelow * mean * (1.0 - spread)));
  const int highest = static_cast<int>(std::ceil(kWindowAbove * mean * (1.0 + spread)));
  const PrimeWindow window{std::max(kShortestLine, lowest), highest + kWindowRoom};

  // 3. The lines in turn take the free primes nearest to their places.
  int missing = total;
  for (std::size_t i = 0; i < out.size(); ++i) {
    const int prime = nearest_free_prime(place[i], window, out.first(i));
    if (prime == 0) return Status::invalid_argument;
    out[i] = prime;
    missing -= prime;
  }

  // 4. Lines are moved until nothing is missing or no move helps. All the primes are odd, so every move
  //    changes the sum by an even number, and an odd total stays 1 off at best.
  for (int round = 0; round < kMostRounds && missing != 0; ++round) {
    if (move_one_line(out, window, missing)) continue;
    if (!move_two_lines(out, window, missing)) break;
  }
  // A sum further off would have another number of modes to the hertz.
  return std::abs(missing) <= kLengthSlack ? Status::ok : Status::invalid_argument;
}

}  // namespace fdn

// ===========================================================================================================
// The loss fit: the problem
// ===========================================================================================================
//
// The filter of one line is a gain and K sections, each with a pole and a zero (fdn::LossFit). The fit does
// not work on these numbers but on logarithms:
//
//   x[0] = ln gain,   x[1 + k] = ln alpha_k,   x[1 + K + k] = ln(beta_k / alpha_k),   k = 0 .. K - 1,
//
// alpha_k the pole's corner and beta_k the zero's. So every number stays positive, a step is relative to it,
// and every bound is a limit on one parameter alone: the last one, for instance, keeps a zero above its pole.

namespace {

constexpr int kFitPoints = 48;                         ///< the frequencies at which the filter is compared
constexpr int kCheckPoints = 256;                      ///< the denser ones at which its error is reported
constexpr int kMaxParams = 2 * fdn::kMaxSections + 1;  ///< the gain, and a pole and a ratio per section

// The limits on the parameters, all chosen.
constexpr double kLogPoleMax = 5.0;    ///< alpha = 148: corner at 0.498 fs, transparent in any band
constexpr double kLogPoleBelow = 4.0;  ///< a pole at most e^4 = 55 times below the band's low edge
constexpr double kLogRatioMin = 0.1;   ///< beta >= 1.105 alpha: bounded storage weight
constexpr double kLogRatioMax = 20.0;  ///< beta = 5e8 alpha: a plain lowpass
constexpr double kLogGainMin = -50.0;  ///< the gain at least e^-50 (about 2e-22), unless the target is lower

/// One fit's data: how many sections, the limits that depend on the line, and the target at every frequency.
struct FitProblem {
  int sections = 0;           ///< K, the sections fitted
  double log_pole_min = 0.0;  ///< ln tan(w_lo / 2) - kLogPoleBelow, at most kLogPoleMax
  double log_gain_max = 0.0;  ///< -c w_floor: no line passes more than the floor's target
  bool free_zeros = true;     ///< false: every zero held where it is (plain lowpass sections)

  // One entry for each of the kFitPoints frequencies w.
  double tan2[kFitPoints] = {};    ///< tan^2(w/2), the frequency as the sections see it
  double target[kFitPoints] = {};  ///< the wanted ln|H|
  double weight[kFitPoints] = {};  ///< 1 / |target|, which makes an error a relative one

  /// How many parameters there are.
  [[nodiscard]] int params() const noexcept { return 2 * sections + 1; }
  /// Parameter a's lower limit: the gain's, a pole's (log_pole_min) or a ratio's (kLogRatioMin).
  /// lower(a) <= upper(a) for every a (std::clamp requires it): where the floor's target lies
  /// below e^kLogGainMin (c w_floor > 50) the gain is held at the target.
  [[nodiscard]] double lower(int a) const noexcept {
    if (a == 0) return std::min(kLogGainMin, log_gain_max);
    return a <= sections ? log_pole_min : kLogRatioMin;
  }
  /// Parameter a's upper limit: the gain's (the floor's target), a pole's or a ratio's.
  [[nodiscard]] double upper(int a) const noexcept {
    if (a == 0) return log_gain_max;
    return a <= sections ? kLogPoleMax : kLogRatioMax;
  }
};

/// The frequency number j of `count` that are spread over the band from w_lo to w_hi, evenly in pitch [rad
/// per sample].
double band_frequency(double w_lo, double w_hi, int j, int count) noexcept {
  return w_lo * std::pow(w_hi / w_lo, static_cast<double>(j) / (count - 1));
}

/// The problem of one line (fit_loss's arguments).
FitProblem make_problem(double c, double w_floor, double w_lo, double w_hi, int sections) noexcept {
  FitProblem problem;
  problem.sections = sections;
  // A band whose low edge lies above the poles' top corner (0.498 fs) holds them there.
  problem.log_pole_min = std::min(std::log(std::tan(0.5 * w_lo)) - kLogPoleBelow, kLogPoleMax);
  // Every section passes at most 1, so the gain caps |H| at every frequency: bounded by the
  // floor's target, no frequency below the band (where nothing is fitted) can keep more.
  problem.log_gain_max = fdn::loss_target(c, w_floor, 0.0);
  for (int j = 0; j < kFitPoints; ++j) {
    const double w = band_frequency(w_lo, w_hi, j, kFitPoints);
    const double tan_half = std::tan(0.5 * w);
    problem.tan2[j] = tan_half * tan_half;
    problem.target[j] = fdn::loss_target(c, w_floor, w);
    problem.weight[j] = 1.0 / std::fabs(problem.target[j]);
  }
  return problem;
}

/// The arguments fdn::fit_loss takes (it refuses the others); plan_network checks every line's with the same
/// test before any fit. c > 0 and finite, w_floor >= 0 (+inf passes), 0 < w_lo < w_hi < pi,
/// 1 <= sections <= kMaxSections; each written so that a NaN fails it.
bool fit_arguments_valid(double c, double w_floor, double w_lo, double w_hi, int sections) noexcept {
  if (!(c > 0.0 && std::isfinite(c))) return false;
  if (!(w_floor >= 0.0)) return false;
  if (!(w_lo > 0.0 && w_hi > w_lo)) return false;
  if (!(w_hi < kPi)) return false;
  return sections >= 1 && sections <= fdn::kMaxSections;
}

/// 1 / alpha_k^2 and 1 / beta_k^2 of every section, the factors of tan^2(w/2) in the filter's formula. The
/// first overflows for a pole below e^-354.9.
struct CornerWeights {
  double pole[fdn::kMaxSections];  ///< 1 / alpha_k^2, for k below the section count
  double zero[fdn::kMaxSections];  ///< 1 / beta_k^2
  /// Of the filter with these parameters.
  CornerWeights(const FitProblem& problem, const double* x) noexcept {
    for (int k = 0; k < problem.sections; ++k) {
      pole[k] = std::exp(-2.0 * x[1 + k]);
      zero[k] = std::exp(-2.0 * (x[1 + k] + x[1 + problem.sections + k]));
    }
  }
};

/// The cost at x: half the sum of the squared relative errors r_j = (m_j - t_j) / |t_j| over the frequencies,
/// m_j the filter's ln|H| (loss_model's form) and t_j the target. `error` receives them. log1p keeps the
/// small terms accurate. The cost overflows for a target near 0 and is NaN for an infinite one.
double fit_cost(const FitProblem& problem, const double* x, double* error) noexcept {
  const CornerWeights corner(problem, x);
  double cost = 0.0;
  for (int j = 0; j < kFitPoints; ++j) {
    double model = x[0];
    for (int k = 0; k < problem.sections; ++k)
      model -=
          0.5 * (std::log1p(problem.tan2[j] * corner.pole[k]) - std::log1p(problem.tan2[j] * corner.zero[k]));
    error[j] = (model - problem.target[j]) * problem.weight[j];
    cost += error[j] * error[j];
  }
  return 0.5 * cost;
}

// ===========================================================================================================
// The loss fit: going downhill
// ===========================================================================================================
//
// Levenberg and Marquardt's method. Near a point the errors change nearly in a straight line with the
// parameters, so the best step follows from a small system of equations. Far from the best point that step is
// too bold; adding a damping lambda to the system's diagonal makes it shorter and turns it downhill. Lambda
// falls when a step helped and rises when it did not. The limits on the parameters are kept by clamping every
// step into them, and by leaving out a parameter that stands at a limit and wants to go beyond it, so that
// one section parked at its limit does not hold up the others.

// How the damping goes, and when a descent ends. All chosen.
constexpr int kMostSteps = 300;            ///< steps in one descent
constexpr int kMostTries = 40;             ///< dampings tried for one step
constexpr double kFirstDamping = 1e-3;     ///< lambda at the start
constexpr double kDampingFalls = 3.0;      ///< after a step that helped, lambda is divided by this ...
constexpr double kDampingRises = 4.0;      ///< ... after one that did not, multiplied by this ...
constexpr double kDampingJumps = 10.0;     ///< ... and by this where the system cannot be solved
constexpr double kLeastDamping = 1e-15;    ///< lambda falls no further
constexpr double kMostDamping = 1e15;      ///< beyond this no step is worth trying
constexpr double kUnseenDamping = 1e-12;   ///< added to the diagonal, for a parameter that no error feels
constexpr double kWorthwhileGain = 1e-13;  ///< a step that takes less than this of the cost ends the descent

/// The memory of one descent, some 21 KB, which its steps share. Nothing here is set at first: each step
/// writes what the next one reads. n is the number of parameters; the matrices are n x n, row by row.
struct DescentWork {
  double error[kFitPoints];                   ///< the relative errors at the present point
  double slope[kFitPoints * kMaxParams];      ///< entry j n + a: how error j changes with parameter a
  double uphill[kMaxParams];                  ///< g, how the cost rises with each parameter; downhill is -g
  double curvature[kMaxParams * kMaxParams];  ///< the system's matrix A, the sum of the slopes' products
  bool held[kMaxParams];                      ///< the parameters that stay where they are in this step
  double damped[kMaxParams * kMaxParams];     ///< A with its damping, as the solver takes it apart
  double step[kMaxParams];                    ///< the step d
  double next[kMaxParams];                    ///< the point it leads to ...
  double next_error[kFitPoints];              ///< ... and the errors there
};

/// Brings every parameter within its limits.
void clamp_params(const FitProblem& problem, double* x) noexcept {
  for (int a = 0; a < problem.params(); ++a) x[a] = std::clamp(x[a], problem.lower(a), problem.upper(a));
}

/// How each error changes with each parameter. With qa = tan^2(w/2) / alpha^2 and qb = tan^2(w/2) / beta^2
/// the filter's ln|H| changes by 1 with ln gain, by qa / (1 + qa) - qb / (1 + qb) with ln alpha_k, and by -qb
/// / (1 + qb) with ln(beta_k / alpha_k); each times 1 / |target|.
void find_slopes(const FitProblem& problem, const double* x, DescentWork& work) noexcept {
  const int K = problem.sections;
  const CornerWeights corner(problem, x);
  for (int j = 0; j < kFitPoints; ++j) {
    double* const row = work.slope + j * problem.params();
    row[0] = problem.weight[j];
    for (int k = 0; k < K; ++k) {
      const double qa = problem.tan2[j] * corner.pole[k];
      const double qb = problem.tan2[j] * corner.zero[k];
      const double of_zero = qb / (1.0 + qb);
      row[1 + k] = problem.weight[j] * (qa / (1.0 + qa) - of_zero);
      row[1 + K + k] = -problem.weight[j] * of_zero;
    }
  }
}

/// The system's two sides from the slopes J and the errors r: g = J^T r and A = J^T J. Each entry of A is
/// formed once and mirrored, so A is symmetric bit for bit.
void set_up_system(int n, DescentWork& work) noexcept {
  for (int a = 0; a < n; ++a) {
    work.uphill[a] = 0.0;
    for (int j = 0; j < kFitPoints; ++j) work.uphill[a] += work.slope[j * n + a] * work.error[j];
    for (int b = 0; b <= a; ++b) {
      double sum = 0.0;
      for (int j = 0; j < kFitPoints; ++j) sum += work.slope[j * n + a] * work.slope[j * n + b];
      work.curvature[a * n + b] = sum;
      work.curvature[b * n + a] = sum;
    }
  }
}

/// Which parameters stay where they are: one at a limit whose way downhill, -g, leads out, and the zeros
/// while they are not free.
void hold_params(const FitProblem& problem, const double* x, DescentWork& work) noexcept {
  for (int a = 0; a < problem.params(); ++a) {
    const bool is_ratio = a > problem.sections;
    const bool at_lower = x[a] <= problem.lower(a) && work.uphill[a] > 0.0;
    const bool at_upper = x[a] >= problem.upper(a) && work.uphill[a] < 0.0;
    work.held[a] = (is_ratio && !problem.free_zeros) || at_lower || at_upper;
  }
}

/// Solves (A + lambda (diag A + kUnseenDamping)) d = -g for the step d. A held parameter's row and column are
/// those of the unit matrix, so its step is 0. False where the matrix is not positive definite, as far as the
/// solver can see.
bool solve_step(int n, double lambda, DescentWork& work) noexcept {
  for (int a = 0; a < n * n; ++a) work.damped[a] = work.curvature[a];
  for (int a = 0; a < n; ++a) work.damped[a * n + a] += lambda * (work.curvature[a * n + a] + kUnseenDamping);
  for (int a = 0; a < n; ++a) {
    work.step[a] = work.held[a] ? 0.0 : -work.uphill[a];
    if (!work.held[a]) continue;
    for (int b = 0; b < n; ++b) {
      work.damped[a * n + b] = 0.0;
      work.damped[b * n + a] = 0.0;
    }
    work.damped[a * n + a] = 1.0;
  }
  if (!la::cholesky_factor(work.damped, n)) return false;
  la::cholesky_solve(work.damped, n, work.step);
  return true;
}

/// Tries one damping after the other until a step lowers the cost, and takes it: x, its errors and `cost` are
/// then the new point's. Returns by how much the cost fell, 0 if no try lowered it.
double take_step(const FitProblem& problem, double* x, double& cost, double& lambda,
                 DescentWork& work) noexcept {
  const int n = problem.params();
  for (int tries = 0; tries < kMostTries; ++tries) {
    if (!solve_step(n, lambda, work)) {
      lambda *= kDampingJumps;
      continue;
    }
    for (int a = 0; a < n; ++a) work.next[a] = x[a] + work.step[a];
    clamp_params(problem, work.next);
    const double next_cost = fit_cost(problem, work.next, work.next_error);
    if (next_cost < cost) {
      const double fell = cost - next_cost;
      cost = next_cost;
      for (int a = 0; a < n; ++a) x[a] = work.next[a];
      for (int j = 0; j < kFitPoints; ++j) work.error[j] = work.next_error[j];
      lambda = std::max(lambda / kDampingFalls, kLeastDamping);
      return fell;
    }
    lambda *= kDampingRises;
    if (lambda > kMostDamping) break;
  }
  return 0.0;
}

/// Goes downhill from x, brought within its limits first, and leaves the best point found in x; returns its
/// cost. It ends where no step lowers the cost, or where one gains too little to matter. With a NaN cost no
/// step is ever taken.
double descend(const FitProblem& problem, double* x) noexcept {
  DescentWork work;
  clamp_params(problem, x);
  double cost = fit_cost(problem, x, work.error);
  double lambda = kFirstDamping;
  for (int steps = 0; steps < kMostSteps; ++steps) {
    find_slopes(problem, x, work);
    set_up_system(problem.params(), work);
    hold_params(problem, x, work);
    const double fell = take_step(problem, x, cost, lambda, work);
    if (!(fell > kWorthwhileGain * cost)) break;
  }
  return cost;
}

// ===========================================================================================================
// The loss fit: where to start, and what to keep
// ===========================================================================================================

/// How the poles of the first starts are spread over the band, four ways (start_spread). Chosen, around the
/// 0.5 that gives the target's own slope.
constexpr double kStartSpreads[] = {0.3, 0.6, 1.0, 2.0};
/// A zero that is free from the start begins this many times above its pole.
constexpr double kStartZeroAbove = 20.0;
/// A zero that is released later begins this many times above the band's top edge, or its pole. Both chosen.
constexpr double kReleaseZeroAbove = 4.0;

/// The best point so far. The first one offered is kept whatever its cost, so that there is always a design
/// the limits allow; a later one takes its place only with a lower cost (a NaN counts as infinite). No start
/// has a finite cost where the squared relative errors overflow (a target near 0: a tiny c) or are not
/// numbers (an infinite target: w_floor = +inf, or c w_floor past the largest double). A descent cannot move
/// then, and the first start, within its limits, is the design. Test: "FdnTail fit_loss: a finite cost
/// replaces a NaN one; with no finite cost the first start stays".
struct BestFit {
  double x[kMaxParams] = {};  ///< its parameters
  double cost = kInf;         ///< its cost
  bool any = false;           ///< whether one was offered yet

  /// Offers the point `candidate` of n parameters.
  void offer(const double* candidate, int n, double candidate_cost) noexcept {
    if (any && !(candidate_cost < cost)) return;
    any = true;
    cost = std::isnan(candidate_cost) ? kInf : candidate_cost;
    for (int a = 0; a < n; ++a) x[a] = candidate[a];
  }
};

/// A start with the gain at its limit, the poles spread over the band, and every zero `log_ratio` (as a
/// logarithm) above its pole. The poles are alpha_k = (k + 1) spread / c. That is about 2 spread / c apart in
/// w, and below a frequency W = tan(w/2) their logarithms add up to about W c / spread (Stirling's formula
/// for ln N!): the loss grows in proportion to the frequency, as the target does, with the target's slope at
/// spread 0.5.
void start_spread(const FitProblem& problem, double c, double spread, double log_ratio, double* x) noexcept {
  const int K = problem.sections;
  x[0] = problem.log_gain_max;
  for (int k = 0; k < K; ++k) {
    x[1 + k] = std::log((k + 1) * spread / c);
    x[1 + K + k] = log_ratio;
  }
}

/// A start from the best point so far with every zero released a little above the band's top edge, where it
/// barely changes the filter yet and the descent can find where it helps; or above its pole where that is
/// higher.
void start_released(const FitProblem& problem, const BestFit& best, double w_hi, double* x) noexcept {
  const int K = problem.sections;
  for (int a = 0; a < problem.params(); ++a) x[a] = best.x[a];
  const double log_top = std::log(kReleaseZeroAbove * std::tan(0.5 * w_hi));
  for (int k = 0; k < K; ++k) x[1 + K + k] = std::max(log_top - x[1 + k], std::log(kReleaseZeroAbove));
}

/// A start from a fit with as many sections or fewer. The sections it does not have are parked where they do
/// nothing: pole and zero above every band.
void start_warm(const FitProblem& problem, const fdn::LossFit& warm, double* x) noexcept {
  const int K = problem.sections;
  x[0] = std::log(warm.gain);
  for (int k = 0; k < K; ++k) {
    const bool has_it = k < warm.sections;
    x[1 + k] = has_it ? std::log(warm.pole[k]) : kLogPoleMax;
    x[1 + K + k] = has_it ? std::log(warm.zero[k] / warm.pole[k]) : kLogRatioMax;
  }
}

/// The filter with these parameters, its sections sorted by pole, each with its own zero.
fdn::LossFit filter_of(const double* x, int sections) noexcept {
  fdn::LossFit fit;
  fit.gain = std::exp(x[0]);
  fit.sections = sections;
  int order[fdn::kMaxSections];
  for (int k = 0; k < sections; ++k) order[k] = k;
  std::sort(order, order + sections, [&](int a, int b) { return x[1 + a] < x[1 + b]; });
  for (int k = 0; k < sections; ++k) {
    fit.pole[k] = std::exp(x[1 + order[k]]);
    fit.zero[k] = fit.pole[k] * std::exp(x[1 + sections + order[k]]);
  }
  return fit;
}

/// The largest relative error of a filter's ln|H| in the band. A frequency whose error is not a number counts
/// as infinitely wrong.
double largest_error(const fdn::LossFit& fit, double c, double w_floor, double w_lo, double w_hi) noexcept {
  double largest = 0.0;
  for (int j = 0; j < kCheckPoints; ++j) {
    const double w = band_frequency(w_lo, w_hi, j, kCheckPoints);
    const double target = fdn::loss_target(c, w_floor, w);
    const double error = std::fabs((fdn::loss_model(fit, w) - target) / target);
    largest = std::isnan(error) ? kInf : std::max(largest, error);
  }
  return largest;
}

// ===========================================================================================================
// The stored sections: rounding that never raises the DC gain
// ===========================================================================================================

/// The largest T at or below x. For T = double, x itself; for float, x rounded to nearest and
/// stepped down one ulp where that went above x.
template <class T>
T round_down(double x) noexcept {
  T t = static_cast<T>(x);
  if (static_cast<double>(t) > x) t = std::nextafter(t, -std::numeric_limits<T>::infinity());
  return t;
}

/// a - b rounded down in T. Knuth's TwoSum recovers the rounding error of a - b exactly
/// (additions only, so no contraction applies); a negative error means the rounded
/// difference lies above the exact one, and it steps one ulp down. An exact difference (error 0),
/// or one rounded down already, stays.
template <class T>
T sub_down(T a, T b) noexcept {
  const T difference = a - b;
  const T b_seen = difference - a;
  const T a_seen = difference - b_seen;
  const T error = (a - a_seen) + ((-b) - b_seen);  // a - b = difference + error exactly
  return error < T(0) ? std::nextafter(difference, -std::numeric_limits<T>::infinity()) : difference;
}

/// fdn::store_shelf: one section in T whose DC gain (b0 + b1) / (1 - p) is at most 1 in the
/// stored numbers (the header says when q - b0 rounds): p and q = 1 - p exact, b0 to nearest, b1 = q - b0
/// rounded down.
template <class T>
void store_section(const fdn::ShelfCoeffs& exact, T& b0, T& b1, T& p) noexcept {
  // 1. p and q = 1 - p, both exact: round the one in [0.5, 2] and take the other as its
  //    complement (Sterbenz: exact).
  T q;
  if (exact.p >= 0.5) {
    p = static_cast<T>(exact.p);
    q = T(1) - p;
  } else {
    q = static_cast<T>(1.0 - exact.p);
    p = T(1) - q;
  }
  // 2. b0 to nearest; b1 = q - b0 rounded down, so that b0 + b1 <= q exactly.
  b0 = static_cast<T>(exact.b0);
  b1 = sub_down(q, b0);
}

}  // namespace

// ===========================================================================================================
// fdn: the loss filters and the taps (their docs are in fdn_tail.hpp)
// ===========================================================================================================

namespace fdn {

/// -c max(w, w_floor): the target held at the floor's level below it.
double loss_target(double c, double w_floor, double w) noexcept { return -c * std::max(w, w_floor); }

/// ln gain - 1/2 sum_k [ln(1 + (W / alpha_k)^2) - ln(1 + (W / beta_k)^2)], W = tan(w/2); log1p keeps
/// a section far above w accurate.
double loss_model(const LossFit& f, double w) noexcept {
  const double tan_half = std::tan(0.5 * w);
  double log_gain = std::log(f.gain);
  for (int k = 0; k < f.sections; ++k) {
    const double over_pole = tan_half / f.pole[k];
    const double over_zero = tan_half / f.zero[k];
    log_gain -= 0.5 * (std::log1p(over_pole * over_pole) - std::log1p(over_zero * over_zero));
  }
  return log_gain;
}

/// The bilinear image of (1 + S/beta) / (1 + S/alpha), divided through by 1 + alpha (fdn_tail.hpp).
ShelfCoeffs shelf_coeffs(double alpha, double beta) noexcept {
  const double k = alpha / (1.0 + alpha);
  const double one_over_beta = 1.0 / beta;
  return {k * (1.0 + one_over_beta), k * (1.0 - one_over_beta), (1.0 - alpha) / (1.0 + alpha)};
}

/// store_section in float.
void store_shelf(const ShelfCoeffs& sc, float& b0, float& b1, float& p) noexcept {
  store_section(sc, b0, b1, p);
}
/// store_section in double.
void store_shelf(const ShelfCoeffs& sc, double& b0, double& b1, double& p) noexcept {
  store_section(sc, b0, b1, p);
}

/// Goes downhill from each start in turn, up to ten of them, and keeps the point with the lowest cost.
Status fit_loss(double c, double w_floor, double w_lo, double w_hi, int sections, LossFit& out,
                const LossFit* warm) noexcept {
  if (!fit_arguments_valid(c, w_floor, w_lo, w_hi, sections)) return Status::invalid_argument;
  FitProblem problem = make_problem(c, w_floor, w_lo, w_hi, sections);
  BestFit best;
  double x[kMaxParams];

  // 1. Plain lowpass sections: every zero held at its upper limit, far above everything.
  problem.free_zeros = false;
  for (const double spread : kStartSpreads) {
    start_spread(problem, c, spread, kLogRatioMax, x);
    best.offer(x, problem.params(), descend(problem, x));
  }
  // 2. The same poles with every zero free.
  problem.free_zeros = true;
  for (const double spread : kStartSpreads) {
    start_spread(problem, c, spread, std::log(kStartZeroAbove), x);
    best.offer(x, problem.params(), descend(problem, x));
  }
  // 3. The best of those, its zeros released above the band.
  start_released(problem, best, w_hi, x);
  best.offer(x, problem.params(), descend(problem, x));
  // 4. The fit that the caller has already, if it is one with no more sections than this.
  if (warm != nullptr && warm->sections >= 1 && warm->sections <= sections && warm->gain > 0.0) {
    start_warm(problem, *warm, x);
    best.offer(x, problem.params(), descend(problem, x));
  }

  out = filter_of(best.x, sections);
  out.max_rel_error = largest_error(out, c, w_floor, w_lo, w_hi);
  return Status::ok;
}

/// Two distinct rows r_0, r_1 of H (row 0 excluded) and one sign per line, from the seed xored with the
/// bytes of "mic-taps".
void default_mic_taps(std::uint64_t seed, int lines, double (&taps)[kMics][kMaxLines]) noexcept {
  const int L = lines == kMaxLines ? kMaxLines : kLines;
  const double level = L == kLines ? 0.25 : 1.0 / std::sqrt(static_cast<double>(L));  // 1 / sqrt(L)
  SplitMix64 rng{seed ^ 0x6d69632d74617073ULL};
  // 1. r_0 from rows 1..L-1; r_1 from the L-2 rows left, skipping r_0. They are drawn as the original 16-line
  //    set drew them: for 16 lines these are its draws. (Row 0 is all ones, but with the seeded signs its tap
  //    would weight every line by +-1/sqrt(L) as the other rows' taps do: leaving it out keeps the draws, and
  //    nothing more.)
  const auto rows = static_cast<unsigned>(L - 1);
  const unsigned r0 = 1u + static_cast<unsigned>(rng.next() % rows);
  unsigned r1 = 1u + static_cast<unsigned>(rng.next() % (rows - 1u));
  if (r1 >= r0) ++r1;
  // 2. Tap j on line i: the line's sign s_i (one top bit per draw) times H(r_j, i) / sqrt(L), with
  //    H(r, i) = (-1)^popcount(r & i), Sylvester's order (fwht's). The shared signs keep the taps
  //    orthogonal, as their rows are.
  for (int i = 0; i < kMaxLines; ++i) taps[0][i] = taps[1][i] = 0.0;
  for (int i = 0; i < L; ++i) {
    const double sign = (rng.next() >> 63) != 0 ? -1.0 : 1.0;
    const auto column = static_cast<unsigned>(i);
    taps[0][i] = sign * ((std::popcount(r0 & column) & 1) != 0 ? -level : level);
    taps[1][i] = sign * ((std::popcount(r1 & column) & 1) != 0 ? -level : level);
  }
}

/// The 32-line form for 16 lines, copied into the 16-line array.
void default_mic_taps(std::uint64_t seed, double (&taps)[kMics][kLines]) noexcept {
  double wide[kMics][kMaxLines];
  default_mic_taps(seed, kLines, wide);
  for (int j = 0; j < kMics; ++j)
    for (int i = 0; i < kLines; ++i) taps[j][i] = wide[j][i];
}

}  // namespace fdn

// ===========================================================================================================
// The plan: configure()'s checks and the line lengths, shared with validate()
// ===========================================================================================================

namespace {

// What the parameters leave open is derived from the board and the rate (FdnTailParams says why).
constexpr double kFloorShare = 0.25;         ///< the floor, as a share of f_N
constexpr double kBandLowShare = 2.0 / 3.0;  ///< the fit band's low edge, as a share of f_N
constexpr double kBandTopShare = 0.35;       ///< the highest the band may go, as a share of fs

/// What configure() fixes from its parameters before the loss fit. Built by plan_network;
/// configure() designs the loss filters from it, validate() only asks whether it was built.
struct NetworkPlan {
  int lines = 0;                 ///< L
  int len[fdn::kMaxLines] = {};  ///< m_i [samples]
  double spread = 0.0;           ///< the spread the lengths use
  double floor_hz = 0.0;         ///< the floor [Hz]: p.floor_hz, or f_N / 4
  bool lossless = false;         ///< p.lossless, or eta 0: no loss filters

  // The fit's arguments, of a network that loses anything.
  double w_floor = 0.0;           ///< the floor [rad per sample]
  double w_lo = 0.0;              ///< the fit band's low edge [rad per sample]
  double w_hi = 0.0;              ///< ... and its high edge [rad per sample]
  double c[fdn::kMaxLines] = {};  ///< c_i = eta m_i / 2, line i's loss per radian per sample
  double c_max = 0.0;             ///< the largest c_i: the section search's starting estimate
};

/// Whether the board is one: n > 0 and finite, eta in [0, 1], f_N in (0, fs/2); a NaN fails each.
bool board_valid(const BoardHighBand& board, double fs) noexcept {
  if (!(board.modal_density_per_hz > 0.0 && std::isfinite(board.modal_density_per_hz))) return false;
  if (!(board.loss_factor >= 0.0 && board.loss_factor <= 1.0)) return false;
  return board.modal_cutoff_hz > 0.0 && board.modal_cutoff_hz < 0.5 * fs;
}

/// Whether both spreads lie in line_lengths' range; a NaN fails.
bool spreads_valid(const FdnTailParams& p) noexcept {
  if (!(p.length_spread >= 0.0 && p.length_spread <= fdn::kMaxLengthSpread)) return false;
  return p.max_length_spread >= 0.0 && p.max_length_spread <= fdn::kMaxLengthSpread;
}

/// The frequencies between which a filter is fitted, and the one that it holds its loss below [Hz].
struct FitBand {
  double floor_hz = 0.0;  ///< p.floor_hz, or f_N / 4
  double lo_hz = 0.0;     ///< p.fit_lo_hz, or 2 f_N / 3
  double hi_hz = 0.0;     ///< p.fit_hi_hz, at most 0.35 fs
};

/// The band p asks for. A value not above 0, or a NaN, takes the default, which comes from f_N.
FitBand fit_band(const FdnTailParams& p, double fs) noexcept {
  const double cutoff_hz = p.board.modal_cutoff_hz;  // f_N
  FitBand band;
  band.floor_hz = p.floor_hz > 0.0 ? p.floor_hz : kFloorShare * cutoff_hz;
  band.lo_hz = p.fit_lo_hz > 0.0 ? p.fit_lo_hz : cutoff_hz * kBandLowShare;
  band.hi_hz = std::min(p.fit_hi_hz, kBandTopShare * fs);
  return band;
}

/// Whether a filter can be fitted as p asks: a floor below half the rate, a band that is not empty, a
/// tolerance above 0, and a number of sections that a line can have (0: to be searched). A NaN fails each.
bool fit_request_valid(const FdnTailParams& p, const FitBand& band, double fs) noexcept {
  if (!(band.floor_hz < 0.5 * fs)) return false;
  if (!(band.lo_hz > 0.0 && band.hi_hz > band.lo_hz)) return false;
  if (!(p.fit_tolerance > 0.0)) return false;
  return p.sections >= 0 && p.sections <= fdn::kMaxSections;
}

/// The lengths at p.length_spread, or at the first wider spread that has a set, up to p.max_length_spread.
/// The spreads are p.length_spread + k kLengthSpreadStep, k times the step and not a running sum, so that the
/// grid does not drift.
Status find_lengths(const FdnTailParams& p, int total, NetworkPlan& out) noexcept {
  const std::span<int> lengths(out.len, static_cast<std::size_t>(p.lines));
  out.spread = p.length_spread;
  Status status = fdn::line_lengths(total, out.spread, p.seed, lengths);
  for (int k = 1; status != Status::ok && out.spread < p.max_length_spread; ++k) {
    out.spread = std::min(p.length_spread + k * fdn::kLengthSpreadStep, p.max_length_spread);
    status = fdn::line_lengths(total, out.spread, p.seed, lengths);
  }
  return status;
}

/// The arguments of every line's fit. False where they round to something fdn::fit_loss refuses, though p
/// itself was fine: c_i = 0 for the least subnormal eta, w_lo = 0 for a subnormal fit_lo_hz.
bool set_fit_arguments(double loss_factor, const FitBand& band, double fs, NetworkPlan& out) noexcept {
  out.w_floor = 2.0 * kPi * band.floor_hz / fs;
  out.w_lo = 2.0 * kPi * band.lo_hz / fs;
  out.w_hi = 2.0 * kPi * band.hi_hz / fs;
  out.c_max = 0.0;
  for (int i = 0; i < out.lines; ++i) {
    out.c[i] = 0.5 * loss_factor * out.len[i];
    out.c_max = std::max(out.c_max, out.c[i]);
    constexpr int kAnySections = 1;  // the count was checked with p
    if (!fit_arguments_valid(out.c[i], out.w_floor, out.w_lo, out.w_hi, kAnySections)) return false;
  }
  return true;
}

/// configure()'s checks of p at fs, in its order, and the line lengths: invalid_argument for a
/// parameter out of range, no set of lengths at the spreads p allows (find_lengths), or a line whose fit
/// arguments fdn::fit_loss refuses; out_of_memory where n fs or the lengths' sum exceeds `capacity`
/// samples. FdnTail::validate is this with the largest capacity. The order matters to the status
/// returned (out_of_memory for n fs is checked before the spreads), not to whether p is refused.
/// Plan time; no allocation.
Status plan_network(const FdnTailParams& p, double fs, int capacity, NetworkPlan& out) noexcept {
  // 1. The board, and how its losses are to be fitted.
  if (!board_valid(p.board, fs)) return Status::invalid_argument;
  const FitBand band = fit_band(p, fs);
  if (!fit_request_valid(p, band, fs)) return Status::invalid_argument;

  // 2. The lines: how many, and round(n fs) samples in all, enough for each and no more than there is room
  //    for.
  if (!fdn::valid_line_count(p.lines)) return Status::invalid_argument;
  const double total = std::round(p.board.modal_density_per_hz * fs);
  if (!(total >= p.lines * fdn::kMinMeanLength)) return Status::invalid_argument;
  if (total > static_cast<double>(capacity)) return Status::out_of_memory;
  if (!spreads_valid(p)) return Status::invalid_argument;

  // 3. Their lengths, which may add up to 2 samples more than was asked for: there must be room for them too.
  if (const Status s = find_lengths(p, static_cast<int>(total), out); s != Status::ok) return s;
  int sum = 0;
  for (int i = 0; i < p.lines; ++i) sum += out.len[i];
  if (sum > capacity) return Status::out_of_memory;
  out.lines = p.lines;
  out.floor_hz = band.floor_hz;

  // 4. What the fits will be asked, unless nothing is to be lost.
  out.lossless = p.lossless || p.board.loss_factor == 0.0;
  if (!out.lossless && !set_fit_arguments(p.board.loss_factor, band, fs, out))
    return Status::invalid_argument;
  return Status::ok;
}

// ===========================================================================================================
// The losses: every line's filter
// ===========================================================================================================

/// The loss filters of all lines. Without losses it stays as it begins: every gain 1, and no sections.
struct LossDesign {
  int sections = 0;                   ///< K, the same for every line
  double error = 0.0;                 ///< the worst line's largest relative error in the band
  fdn::LossFit line[fdn::kMaxLines];  ///< the lines' filters, about 7 KB
};

/// Fits every line with `sections` sections and returns the worst line's error. `warm` holds the fits with
/// one section fewer, or is nullptr. Starting from them, a section more makes a line's fit worse by at most
/// the new section's own small loss: one of the starts is the last count's fit with the new section parked
/// where it does nothing, and from there the cost only falls. (That loss matters only for a target near 0, a
/// tiny eta: fit_error()'s doc.) `refused` is set where a line's arguments are refused; that line's fit then
/// stays as it was. plan_network has refused such arguments before, so this is a second guard.
double fit_all_lines(const NetworkPlan& plan, int sections, const fdn::LossFit* warm, LossDesign& design,
                     bool& refused) noexcept {
  double worst = 0.0;
  for (int i = 0; i < plan.lines; ++i) {
    const fdn::LossFit* const start = warm != nullptr ? &warm[i] : nullptr;
    if (fdn::fit_loss(plan.c[i], plan.w_floor, plan.w_lo, plan.w_hi, sections, design.line[i], start) !=
        Status::ok)
      refused = true;
    worst = std::max(worst, design.line[i].max_rel_error);
  }
  return worst;
}

/// The number of sections the search begins with: one less than the steepest slope of the target in the band
/// asks for. The slope is counted in nepers per neper of W = tan(w/2), of which a section gives at most 1.
/// The target c w has the slope 2 c W / (1 + W^2), steepest at W = 1, a quarter of the rate; so the band's W
/// nearest to 1 counts, and the longest line's c.
int first_section_count(const NetworkPlan& plan) noexcept {
  const double band_bottom = std::tan(0.5 * plan.w_lo);
  const double band_top = std::tan(0.5 * plan.w_hi);
  const double steepest = std::clamp(1.0, band_bottom, band_top);
  const double slope = plan.c_max * 2.0 * steepest / (1.0 + steepest * steepest);
  return std::clamp(static_cast<int>(std::ceil(slope)) - 1, 1, fdn::kMaxSections);
}

/// Adds sections until every line is within the tolerance, or keeps the best count there was
/// (fdn::choose_sections has the rule). Each count starts from the fits of the one before.
void search_sections(const NetworkPlan& plan, double tolerance, LossDesign& design, bool& refused) noexcept {
  const int first = first_section_count(plan);
  // The fits with one section fewer, and those of the best count so far: the first count's in any case, since
  // an infinite error, from a gain that underflows to 0, must not leave them unset.
  fdn::LossFit before[fdn::kMaxLines];
  fdn::LossFit best[fdn::kMaxLines];
  const auto copy = [](const fdn::LossFit(&from)[fdn::kMaxLines],
                       fdn::LossFit(&to)[fdn::kMaxLines]) noexcept {
    for (int i = 0; i < fdn::kMaxLines; ++i) to[i] = from[i];
  };
  const auto fit = [&](int count) noexcept {
    if (count == first) return fit_all_lines(plan, count, nullptr, design, refused);
    copy(design.line, before);
    return fit_all_lines(plan, count, before, design, refused);
  };
  const auto keep = [&]() noexcept { copy(design.line, best); };
  const fdn::SectionChoice choice = fdn::choose_sections(first, tolerance, fit, keep);
  design.sections = choice.sections;
  design.error = choice.error;
  // Where the tolerance was missed, the design is still the last count tried, which need not be the best.
  if (!(choice.error <= tolerance)) copy(best, design.line);
}

/// Every line's filter: with p.sections sections if p names a number, whatever the error, else with as many
/// as the tolerance needs. invalid_argument where a fit is refused.
Status design_losses(const NetworkPlan& plan, const FdnTailParams& p, LossDesign& design) noexcept {
  if (plan.lossless) return Status::ok;
  bool refused = false;
  if (p.sections > 0) {
    design.sections = p.sections;
    design.error = fit_all_lines(plan, p.sections, nullptr, design, refused);
  } else {
    search_sections(plan, p.fit_tolerance, design, refused);
  }
  return refused ? Status::invalid_argument : Status::ok;
}

}  // namespace

// ===========================================================================================================
// FdnTail: validate, configure, and the design as realized
// ===========================================================================================================

/// fdn_tail.hpp's validate: init()'s rate check, then plan_network with no capacity limit (so no
/// out_of_memory but for n fs past the largest int, which counts as a refusal too).
template <class T>
Status FdnTail<T>::validate(const FdnTailParams& p, double fs_hz) noexcept {
  if (!(fs_hz > 0.0 && fs_hz < fdn::kMaxRateHz)) return Status::invalid_argument;
  constexpr int kNoLimit = std::numeric_limits<int>::max();
  NetworkPlan plan;
  return plan_network(p, fs_hz, kNoLimit, plan) == Status::ok ? Status::ok : Status::invalid_argument;
}

/// fdn_tail.hpp's configure, in three parts: the plan, the losses, the store. Nothing is stored
/// until the plan and every fit have passed, so a refusal leaves the old design in the members,
/// unused (configured_ is false).
template <class T>
Status FdnTail<T>::configure(const FdnTailParams& p) noexcept {
  // 1. Unconfigured, and so silent, until the last step; then the design.
  configured_ = false;
  if (!initialized_) return Status::not_ready;
  NetworkPlan plan;
  if (const Status st = plan_network(p, fs_, capacity_, plan); st != Status::ok) return st;
  LossDesign losses;
  if (const Status st = design_losses(plan, p, losses); st != Status::ok) return st;

  // 2. The board's numbers, then the lines one after the other in the delay store. store_line reads the
  //    first three.
  floor_hz_ = plan.floor_hz;
  eta_ = plan.lossless ? 0.0 : p.board.loss_factor;
  sections_ = losses.sections;
  spread_ = plan.spread;
  fit_error_ = losses.error;
  lines_ = plan.lines;
  total_ = 0;
  for (int i = 0; i < plan.lines; ++i) {
    len_[i] = plan.len[i];
    off_[i] = total_;
    total_ += plan.len[i];
    store_line(i, losses.line[i]);
  }

  // 3. The feedback's scale s, and the energy share 1 - L s^2 it loses per pass, booked by the audit: one
  //    rounding of the exact value (exact for a float s), so not below 0.
  scale_ = fdn::hadamard_scale<T>(lines_);
  const auto s = static_cast<double>(scale_);
  matrix_loss_ = -std::fma(static_cast<double>(lines_) * s, s, -1.0);

  // 4. The default taps (set_mic_taps reads lines_), the parameters, and a clear state: configured from here.
  double taps[kMics][fdn::kMaxLines] = {};
  fdn::default_mic_taps(p.seed, lines_, taps);
  for (int j = 0; j < kMics; ++j) set_mic_taps(j, taps[j]);
  params_ = p;
  configured_ = true;
  clear();
  return Status::ok;
}

/// The gain at most the floor's target, also as stored. The sections pass at most 1 at DC (store_section), so
/// line_gain(i, f) <= target_gain(i, 0) at every f. Without losses the target is 1, and so is the gain. Test:
/// "FdnTail loss filters: no line passes more than the floor's target at any frequency".
template <class T>
void FdnTail<T>::store_line(int i, const fdn::LossFit& fit) noexcept {
  gain_[i] = round_down<T>(std::min(fit.gain, target_gain(i, 0.0)));
  for (int k = 0; k < sections_; ++k) {
    fdn::store_shelf(fdn::shelf_coeffs(fit.pole[k], fit.zero[k]), b0_[k][i], b1_[k][i], p_[k][i]);
    // The weights of what the section stores and loses (fdn_tail.hpp, "Why a section's energy is exact"), of
    // the section as stored: its DC gain 1, or below 1 by an ulp of b1 where T cannot hold 1 - p - b0.
    const double b0 = static_cast<double>(b0_[k][i]);
    const double pole = static_cast<double>(p_[k][i]);
    dc_[k][i] = 1.0 - b0;
    mu_[k][i] = (pole + b0) / (1.0 - b0);
    store_[k][i] = 1.0 / ((1.0 - b0) * (1.0 - pole));
  }
  // The sections beyond K are never run: they pass everything and store nothing.
  for (int k = sections_; k < kMaxSections; ++k) {
    b0_[k][i] = T(1);
    b1_[k][i] = T(0);
    p_[k][i] = T(0);
    store_[k][i] = mu_[k][i] = dc_[k][i] = 0.0;
  }
}

/// g_i times each stored section's |H(e^{jw})| at w = 2 pi f / fs, in double.
template <class T>
double FdnTail<T>::line_gain(int i, double f_hz) const noexcept {
  const double w = 2.0 * kPi * f_hz / fs_;
  const double cos_w = std::cos(w);
  const double sin_w = std::sin(w);
  double gain = static_cast<double>(gain_[i]);
  for (int k = 0; k < sections_; ++k) {
    const double b0 = static_cast<double>(b0_[k][i]);
    const double b1 = static_cast<double>(b1_[k][i]);
    const double p = static_cast<double>(p_[k][i]);
    // |b0 + b1 e^{-jw}| and |1 - p e^{-jw}| from their real and imaginary parts: expanded,
    // b0^2 + 2 b0 b1 cos w + b1^2 cancels near Nyquist for b0 ~ b1 and can round negative
    // ("FdnTail line_gain is finite up to Nyquist and never rises with f").
    const double top_re = b0 + b1 * cos_w;
    const double top_im = b1 * sin_w;
    const double bottom_re = 1.0 - p * cos_w;
    const double bottom_im = p * sin_w;
    gain *= std::sqrt((top_re * top_re + top_im * top_im) / (bottom_re * bottom_re + bottom_im * bottom_im));
  }
  return gain;
}

/// exp(-pi eta max(f, floor) m_i / fs); eta_ is 0 when lossless, so the target is 1.
template <class T>
double FdnTail<T>::target_gain(int i, double f_hz) const noexcept {
  return std::exp(-kPi * eta_ * std::max(f_hz, floor_hz_) * len_[i] / fs_);
}

/// 3 ln 10 / (pi eta max(f, floor)), infinite when lossless.
template <class T>
double FdnTail<T>::target_t60(double f_hz) const noexcept {
  return eta_ > 0.0 ? kLn1000 / (kPi * eta_ * std::max(f_hz, floor_hz_)) : kInf;
}

// The two sample types: the out-of-line members above for float and double (fdn_tail.hpp, at its
// end, says why the header declares no extern template).
template class FdnTail<float>;
template class FdnTail<double>;

}  // namespace bdsm
