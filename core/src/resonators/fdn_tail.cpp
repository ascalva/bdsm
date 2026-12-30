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
// Overview. fdn_tail.hpp's overview teaches the model; this file designs one network, in the order
// configure() runs it:
//
//   part   where                    does
//   1      plan_network             checks p at fs in configure()'s order, and finds the line lengths
//                                   (fdn::line_lengths, widening the spread where max_length_spread lets)
//   2      configure(), the fit     fits every line with fdn::fit_loss for a section count K, given or
//                                   searched (fdn::choose_sections), each count warm-started from the last
//   3      configure(), the store   lengths and offsets, gains rounded down, sections stored by
//                                   fdn::store_shelf with their energy weights; the feedback's scale and
//                                   its loss; the default taps; then clear()
//
// validate() is part 1 alone, with no store. The design runs in double, off the audio thread; only
// what the per-sample tick reads is rounded to T. Its work arrays are on the stack (about 21 KB in
// fit_lm, about 7 KB in each of configure()'s three LossFit arrays), so nothing allocates.
#include "bdsm/resonators/fdn_tail.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>

#include "bdsm/la/dense.hpp"

namespace bdsm {

namespace {

// ===========================================================================================================
// Helpers: constants, the seeded generator, primes
// ===========================================================================================================

constexpr double kPi = 3.14159265358979323846;  ///< pi, to double's precision
constexpr double kLn1000 = 6.907755278982137;   ///< 3 ln 10: T60 = kLn1000 / sigma

/// The SplitMix64 generator: a 64-bit counter stepped by the golden-ratio constant, then mixed. One
/// stream per seed, the same on every platform, so a design is deterministic for its seed.
struct SplitMix64 {
  std::uint64_t s;  ///< the state, the seed at first
  /// The next 64 random bits.
  std::uint64_t next() noexcept {
    std::uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  /// A double in [0, 1) from the top 53 bits of next().
  double uniform() noexcept { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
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

/// Whether x is among v[0], ..., v[count - 1]: a length another line already holds.
bool used(const int* v, int count, int x) noexcept {
  for (int i = 0; i < count; ++i)
    if (v[i] == x) return true;
  return false;
}

constexpr int kNear = 3;  ///< free_primes' most: the three nearest free primes one way
/// Up to kNear primes past `from` in direction dir (+1 or -1) within [lo, hi] that no line of
/// v holds, nearest first, into c; returns how many (0 to kNear). The moves that close a sum on its
/// total (line_lengths) take them.
int free_primes(const int* v, int count, int from, int dir, int lo, int hi, int (&c)[kNear]) noexcept {
  int n = 0;
  for (int x = from + dir; n < kNear && x >= lo && x <= hi; x += dir)
    if (is_prime(x) && !used(v, count, x)) c[n++] = x;
  return n;
}

// ===========================================================================================================
// The loss fit (fit_loss's machinery)
// ===========================================================================================================
// Parameters: x[0] = ln gain; x[1 + k] = ln alpha_k; x[1 + K + k] = ln(beta_k / alpha_k). As
// logarithms every value stays positive, a step is relative to its value, and every bound is a box
// on one parameter: ln(beta_k / alpha_k) >= kLogRatioMin keeps each zero above its pole.

constexpr int kFitPoints = 48;                         ///< the fit's grid: points log-spaced over the band
constexpr int kCheckPoints = 256;                      ///< max_rel_error's grid, denser, over the same band
constexpr int kMaxParams = 2 * fdn::kMaxSections + 1;  ///< the gain, and a pole and a ratio per section
constexpr double kLogPoleMax = 5.0;    ///< alpha = 148: corner at 0.498 fs, transparent in any band
constexpr double kLogPoleBelow = 4.0;  ///< a pole at most e^4 = 55 times below the band's low edge
constexpr double kLogRatioMin = 0.1;   ///< beta >= 1.105 alpha: bounded storage weight
constexpr double kLogRatioMax = 20.0;  ///< beta = 5e8 alpha: a plain lowpass
constexpr double kLogGainMin = -50.0;  ///< the gain at least e^-50 (about 2e-22), unless the target is lower

/// One fit's data: its section count, its bounds, and the grid with the target on it.
struct FitProblem {
  int sections = 0;             ///< K, the sections fitted
  double log_pole_min = 0.0;    ///< ln tan(w_lo / 2) - kLogPoleBelow, at most kLogPoleMax
  double log_gain_max = 0.0;    ///< -c w_floor: no line passes more than the floor's target
  bool free_zeros = true;       ///< false: every zero held where it is (plain lowpass sections)
  double w2[kFitPoints] = {};   ///< tan^2(w/2)
  double t[kFitPoints] = {};    ///< target ln|H|
  double inv[kFitPoints] = {};  ///< 1 / |target|

  /// Parameter a's lower bound: the gain's, a pole's (log_pole_min) or a ratio's (kLogRatioMin).
  /// lower(a) <= upper(a) for every a (std::clamp requires it): where the floor's target lies
  /// below e^kLogGainMin (c w_floor > 50) the gain is held at the target.
  [[nodiscard]] double lower(int a) const noexcept {
    return a == 0 ? std::min(kLogGainMin, log_gain_max) : a <= sections ? log_pole_min : kLogRatioMin;
  }
  /// Parameter a's upper bound: the gain's (the floor's target), a pole's or a ratio's.
  [[nodiscard]] double upper(int a) const noexcept {
    return a == 0 ? log_gain_max : a <= sections ? kLogPoleMax : kLogRatioMax;
  }
};

/// e^{-2 ln alpha} and e^{-2 ln beta} per section: 1 / alpha_k^2 into ea and 1 / beta_k^2 into eb,
/// the factors of W^2 in the model. The first overflows for a pole below e^-354.9.
void corner_weights(const FitProblem& P, const double* x, double* ea, double* eb) noexcept {
  for (int k = 0; k < P.sections; ++k) {
    ea[k] = std::exp(-2.0 * x[1 + k]);
    eb[k] = std::exp(-2.0 * (x[1 + k] + x[1 + P.sections + k]));
  }
}

/// The cost at x: half the sum of the squared relative residuals r_j = (m_j - t_j) / |t_j| over the
/// grid, m_j the model's ln|H| (loss_model's form); r receives them. log1p keeps the small terms
/// accurate. The cost overflows for a target near 0 and is NaN for an infinite one.
double fit_cost(const FitProblem& P, const double* x, double* r) noexcept {
  double ea[fdn::kMaxSections], eb[fdn::kMaxSections];
  corner_weights(P, x, ea, eb);
  double cost = 0.0;
  for (int j = 0; j < kFitPoints; ++j) {
    double m = x[0];
    for (int k = 0; k < P.sections; ++k)
      m -= 0.5 * (std::log1p(P.w2[j] * ea[k]) - std::log1p(P.w2[j] * eb[k]));
    r[j] = (m - P.t[j]) * P.inv[j];
    cost += r[j] * r[j];
  }
  return 0.5 * cost;
}

/// Project x onto the box: each parameter clamped to [lower, upper].
void clamp_params(const FitProblem& P, double* x) noexcept {
  for (int a = 0; a < 2 * P.sections + 1; ++a) x[a] = std::clamp(x[a], P.lower(a), P.upper(a));
}

/// Levenberg-Marquardt with Marquardt scaling, projected on the bounds: a parameter at a
/// bound whose descent direction points out of the box is held for the step (so a section
/// parked at a bound does not stall the others), and every step is clamped.
/// Descends from x (clamped first) and leaves the best point found in x; returns its cost. At most
/// 300 iterations of up to 40 tries each; it stops where no try lowers the cost, or where a step
/// gains less than 1e-13 of the cost. With a NaN cost no step is ever accepted.
double fit_lm(const FitProblem& P, double* x) noexcept {
  const int K = P.sections, n = 2 * K + 1;
  double r[kFitPoints], rn[kFitPoints], J[kFitPoints * kMaxParams];
  double A[kMaxParams * kMaxParams], M[kMaxParams * kMaxParams], g[kMaxParams], d[kMaxParams], xn[kMaxParams];
  clamp_params(P, x);
  double cost = fit_cost(P, x, r);
  double lambda = 1e-3;
  for (int it = 0; it < 300; ++it) {
    // 1. The Jacobian of the residuals, row j. With qa = W^2 / alpha^2 and qb = W^2 / beta^2:
    //    dm/d(ln gain) = 1, dm/d(ln alpha_k) = qa / (1 + qa) - qb / (1 + qb) and
    //    dm/d(ln(beta_k / alpha_k)) = -qb / (1 + qb); each times 1 / |t_j|.
    double ea[fdn::kMaxSections], eb[fdn::kMaxSections];
    corner_weights(P, x, ea, eb);
    for (int j = 0; j < kFitPoints; ++j) {
      double* row = J + j * n;
      row[0] = P.inv[j];
      for (int k = 0; k < K; ++k) {
        const double qa = P.w2[j] * ea[k], qb = P.w2[j] * eb[k];
        const double fb = qb / (1.0 + qb);
        row[1 + k] = P.inv[j] * (qa / (1.0 + qa) - fb);
        row[1 + K + k] = -P.inv[j] * fb;
      }
    }
    // 2. The normal equations: the gradient g = J^T r, and A = J^T J, each entry formed once and
    //    mirrored, so A is symmetric bit for bit.
    for (int a = 0; a < n; ++a) {
      g[a] = 0.0;
      for (int j = 0; j < kFitPoints; ++j) g[a] += J[j * n + a] * r[j];
      for (int b = 0; b <= a; ++b) {
        double s = 0.0;
        for (int j = 0; j < kFitPoints; ++j) s += J[j * n + a] * J[j * n + b];
        A[a * n + b] = s;
        A[b * n + a] = s;
      }
    }
    // 3. Held for this iteration: a parameter at a bound whose descent direction, -g, points out of
    //    the box, and the zeros while they are not free.
    bool held[kMaxParams];
    for (int a = 0; a < n; ++a)
      held[a] = (!P.free_zeros && a > K) || (x[a] <= P.lower(a) && g[a] > 0.0) ||
                (x[a] >= P.upper(a) && g[a] < 0.0);
    // 4. Damped steps: solve (A + lambda (diag A + 1e-12)) d = -g on the free parameters (a held
    //    one's row and column are the identity's, so its step is 0; the 1e-12 damps a parameter the
    //    residuals do not see), clamp the step into the box, and keep it if it lowers the cost
    //    (then damp a third as much), else damp four times more, up to 1e15. A matrix the Cholesky
    //    factorization refuses is damped ten times more.
    bool accepted = false;
    double gain = 0.0;
    for (int tries = 0; tries < 40 && !accepted; ++tries) {
      for (int a = 0; a < n * n; ++a) M[a] = A[a];
      for (int a = 0; a < n; ++a) M[a * n + a] += lambda * (A[a * n + a] + 1e-12);
      for (int a = 0; a < n; ++a) {
        d[a] = held[a] ? 0.0 : -g[a];
        if (!held[a]) continue;
        for (int b = 0; b < n; ++b) {
          M[a * n + b] = 0.0;
          M[b * n + a] = 0.0;
        }
        M[a * n + a] = 1.0;
      }
      if (!la::cholesky_factor(M, n)) {
        lambda *= 10.0;
        continue;
      }
      la::cholesky_solve(M, n, d);
      for (int a = 0; a < n; ++a) xn[a] = x[a] + d[a];
      clamp_params(P, xn);
      const double cn = fit_cost(P, xn, rn);
      if (cn < cost) {
        gain = cost - cn;
        cost = cn;
        for (int a = 0; a < n; ++a) x[a] = xn[a];
        for (int j = 0; j < kFitPoints; ++j) r[j] = rn[j];
        lambda = std::max(lambda / 3.0, 1e-15);
        accepted = true;
      } else {
        lambda *= 4.0;
        if (lambda > 1e15) break;
      }
    }
    // 5. Stop where no try helped, or where the step gained too little to matter.
    if (!accepted || gain <= 1e-13 * cost) break;
  }
  return cost;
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
  const T s = a - b;
  const T bv = s - a;
  const T av = s - bv;
  const T err = (a - av) + ((-b) - bv);  // a - b = s + err exactly
  return err < T(0) ? std::nextafter(s, -std::numeric_limits<T>::infinity()) : s;
}

/// fdn::store_shelf: one section in T whose DC gain (b0 + b1) / (1 - p) is at most 1 in the
/// stored numbers (the header says when q - b0 rounds): p and q exact, b0 to nearest, b1 = q - b0
/// rounded down.
template <class T>
void store_section(const fdn::ShelfCoeffs& sc, T& b0, T& b1, T& p) noexcept {
  // 1. p and q = 1 - p, both exact: round the one in [0.5, 2] and take the other as its
  //    complement (Sterbenz: exact).
  T q;
  if (sc.p >= 0.5) {
    p = static_cast<T>(sc.p);
    q = T(1) - p;
  } else {
    q = static_cast<T>(1.0 - sc.p);
    p = T(1) - q;
  }
  // 2. b0 to nearest; b1 = q - b0 rounded down, so that b0 + b1 <= q exactly.
  b0 = static_cast<T>(sc.b0);
  b1 = sub_down(q, b0);
}

/// The arguments fdn::fit_loss takes (it refuses the others); configure()'s plan checks every
/// line's with the same test before fitting. c > 0 and finite, w_floor >= 0 (+inf passes),
/// 0 < w_lo < w_hi < pi, 1 <= sections <= kMaxSections; each written so that a NaN fails it.
bool fit_arguments_valid(double c, double w_floor, double w_lo, double w_hi, int sections) noexcept {
  return c > 0.0 && std::isfinite(c) && w_floor >= 0.0 && w_lo > 0.0 && w_hi > w_lo && w_hi < kPi &&
         sections >= 1 && sections <= fdn::kMaxSections;
}

}  // namespace

// ===========================================================================================================
// fdn: the design functions (their docs are in fdn_tail.hpp)
// ===========================================================================================================

namespace fdn {

/// fdn_tail.hpp's line_lengths: targets spread and shuffled by the seed, the nearest free prime for
/// each, then moves that close the sum on the total: at most 256 rounds, each comparing at most
/// L^2 kNear^2 pairs of moves.
Status line_lengths(int total, double spread, std::uint64_t seed, std::span<int> out_span) noexcept {
  // 1. Refuse what the header lists, before out is written.
  const int L = static_cast<int>(out_span.size());
  if (!valid_line_count(L) || total < L * kMinMeanLength || !(spread >= 0.0) || !(spread <= 0.9))
    return Status::invalid_argument;
  int* const out = out_span.data();
  // 2. The targets: L values evenly over mean (1 +- spread (1 - 1/L)), each jittered by up to a
  //    quarter of their spacing, then shuffled (Fisher-Yates), all by the seed: which line gets
  //    which length.
  SplitMix64 rng{seed};
  const double mean = static_cast<double>(total) / L;
  double t[kMaxLines];
  for (int i = 0; i < L; ++i) {
    const double frac = (i + 0.5) / L;
    t[i] = mean * (1.0 + spread * (2.0 * frac - 1.0)) + mean * spread / L * (rng.uniform() - 0.5);
  }
  for (int i = L - 1; i > 0; --i) {
    const int j = static_cast<int>(rng.next() % static_cast<std::uint64_t>(i + 1));
    std::swap(t[i], t[j]);
  }
  // 3. The window of candidates, primes from 17 up (all odd); each line in turn takes the free prime
  //    nearest its target, the lower one first at equal distance. None left: refused.
  const int lo = std::max(17, static_cast<int>(std::floor(0.8 * mean * (1.0 - spread))));
  const int hi = static_cast<int>(std::ceil(1.2 * mean * (1.0 + spread))) + 16;
  for (int i = 0; i < L; ++i) {
    const int base = static_cast<int>(std::lround(t[i]));
    int pick = 0;
    for (int dist = 0; pick == 0 && dist <= hi; ++dist) {
      for (const int cand : {base - dist, base + dist})
        if (cand >= lo && cand <= hi && is_prime(cand) && !used(out, i, cand)) {
          pick = cand;
          break;
        }
    }
    if (pick == 0) return Status::invalid_argument;
    out[i] = pick;
  }
  int sum = 0;
  for (int i = 0; i < L; ++i) sum += out[i];
  int miss = total - sum;
  // 4. Close the miss: each round moves one line to its next free prime toward the total, the
  //    move that leaves the smallest miss. Where no such move shrinks it (every line's next
  //    free prime that way is more than twice the miss away), one line moves up and another
  //    down, each to one of its kNear nearest free primes. Every move changes the sum by an
  //    even number (odd primes), so an odd total ends at best 1 off. At most 256 rounds.
  for (int it = 0; it < 256 && miss != 0; ++it) {
    // 4a. One line, to its nearest free prime toward the total: the line that leaves the smallest
    //     miss, if any shrinks it.
    int best = -1, best_len = 0, best_abs = std::abs(miss);
    for (int i = 0; i < L; ++i) {
      int c[kNear];
      if (free_primes(out, L, out[i], miss > 0 ? 1 : -1, lo, hi, c) == 0) continue;
      const int a2 = std::abs(miss - (c[0] - out[i]));
      if (a2 < best_abs) {
        best = i;
        best_len = c[0];
        best_abs = a2;
      }
    }
    if (best >= 0) {
      miss -= best_len - out[best];
      out[best] = best_len;
      continue;
    }
    // 4b. Two lines, one up and one down to distinct free primes: the pair that leaves the smallest
    //     miss, if any shrinks it.
    int up[kMaxLines][kNear], down[kMaxLines][kNear], n_up[kMaxLines], n_down[kMaxLines];
    for (int i = 0; i < L; ++i) {
      n_up[i] = free_primes(out, L, out[i], 1, lo, hi, up[i]);
      n_down[i] = free_primes(out, L, out[i], -1, lo, hi, down[i]);
    }
    int bi = -1, bj = -1, bi_len = 0, bj_len = 0;
    for (int i = 0; i < L; ++i)
      for (int a = 0; a < n_up[i]; ++a)
        for (int j = 0; j < L; ++j)
          for (int b = 0; b < n_down[j]; ++b) {
            if (j == i || up[i][a] == down[j][b]) continue;
            const int a2 = std::abs(miss - (up[i][a] - out[i]) - (down[j][b] - out[j]));
            if (a2 < best_abs) {
              bi = i;
              bj = j;
              bi_len = up[i][a];
              bj_len = down[j][b];
              best_abs = a2;
            }
          }
    // No move of one or two lines shrinks the miss: the search ends here.
    if (bi < 0) break;
    miss -= (bi_len - out[bi]) + (bj_len - out[bj]);
    out[bi] = bi_len;
    out[bj] = bj_len;
  }
  // 5. ok only within the slack: a sum further off would realize another modal density.
  return std::abs(miss) <= kLengthSlack ? Status::ok : Status::invalid_argument;
}

/// -c max(w, w_floor): the target held at the floor's level below it.
double loss_target(double c, double w_floor, double w) noexcept { return -c * std::max(w, w_floor); }

/// ln gain - 1/2 sum_k [ln(1 + (t / alpha_k)^2) - ln(1 + (t / beta_k)^2)], t = tan(w/2); log1p keeps
/// a section far above w accurate.
double loss_model(const LossFit& f, double w) noexcept {
  const double t = std::tan(0.5 * w);
  double m = std::log(f.gain);
  for (int k = 0; k < f.sections; ++k) {
    const double qa = t / f.pole[k], qb = t / f.zero[k];
    m -= 0.5 * (std::log1p(qa * qa) - std::log1p(qb * qb));
  }
  return m;
}

/// The bilinear image of (1 + S/beta) / (1 + S/alpha), divided through by 1 + alpha (fdn_tail.hpp).
ShelfCoeffs shelf_coeffs(double alpha, double beta) noexcept {
  const double k = alpha / (1.0 + alpha), ib = 1.0 / beta;
  return {k * (1.0 + ib), k * (1.0 - ib), (1.0 - alpha) / (1.0 + alpha)};
}

/// store_section in float.
void store_shelf(const ShelfCoeffs& sc, float& b0, float& b1, float& p) noexcept {
  store_section(sc, b0, b1, p);
}
/// store_section in double.
void store_shelf(const ShelfCoeffs& sc, double& b0, double& b1, double& p) noexcept {
  store_section(sc, b0, b1, p);
}

/// fdn_tail.hpp's fit_loss: the grid and the bounds, then fit_lm from each start in turn, the
/// lowest cost kept; then the design, sorted by pole, and its error on the dense grid. Up to ten
/// descents of fit_lm.
Status fit_loss(double c, double w_floor, double w_lo, double w_hi, int sections, LossFit& out,
                const LossFit* warm) noexcept {
  if (!fit_arguments_valid(c, w_floor, w_lo, w_hi, sections)) return Status::invalid_argument;
  FitProblem P;
  P.sections = sections;
  // A band whose low edge lies above the poles' top corner (0.498 fs) holds them there.
  P.log_pole_min = std::min(std::log(std::tan(0.5 * w_lo)) - kLogPoleBelow, kLogPoleMax);
  // Every section passes at most 1, so the gain caps |H| at every frequency: bounded by the
  // floor's target, no frequency below the band (where nothing is fitted) can keep more.
  P.log_gain_max = loss_target(c, w_floor, 0.0);
  // The grid: kFitPoints frequencies log-spaced from w_lo to w_hi, each with tan^2(w/2), the
  // target and the residual's weight 1 / |target|.
  for (int j = 0; j < kFitPoints; ++j) {
    const double w = w_lo * std::pow(w_hi / w_lo, static_cast<double>(j) / (kFitPoints - 1));
    const double tn = std::tan(0.5 * w);
    P.w2[j] = tn * tn;
    P.t[j] = loss_target(c, w_floor, w);
    P.inv[j] = 1.0 / std::fabs(P.t[j]);
  }
  const int K = sections, n = 2 * K + 1;
  // The first start is kept whatever its cost, so the design is always one the bounds
  // allow; a later one replaces it only with a lower cost (a NaN counts as +inf). No start
  // has a finite cost where the squared relative residuals overflow (a target near 0: a tiny
  // c) or are not numbers (an infinite target: w_floor = +inf, or c w_floor past the largest
  // double); the descent cannot move then, and the first start, clamped, is the design. Equal
  // costs do not replace. Test: "FdnTail fit_loss: a finite cost replaces a NaN one; with no finite
  // cost the first start stays".
  constexpr double kInf = std::numeric_limits<double>::infinity();
  double best[kMaxParams] = {};
  double best_cost = kInf;
  bool have_best = false;
  auto keep = [&](const double* x, double cost) noexcept {
    if (have_best && !(cost < best_cost)) return;
    have_best = true;
    best_cost = std::isnan(cost) ? kInf : cost;
    for (int a = 0; a < n; ++a) best[a] = x[a];
  };
  // 1. Plain lowpass sections (zeros held at the top bound), poles spread over the band
  //    four ways (Stirling: a uniform spacing 1/c in w gives the linear slope). With
  //    alpha_k = (k + 1) spread / c, about 2 spread / c apart in w, the sum over the poles below
  //    W of ln(W / alpha_k) is about W c / spread (Stirling's formula for ln N!): linear in W, and
  //    the target's slope (c w ~ 2 c W) at spread 0.5, a spacing of 1/c in w.
  P.free_zeros = false;
  for (const double spread : {0.3, 0.6, 1.0, 2.0}) {
    double x[kMaxParams];
    x[0] = loss_target(c, w_floor, 0.0);
    for (int k = 0; k < K; ++k) {
      x[1 + k] = std::log((k + 1) * spread / c);
      x[1 + K + k] = kLogRatioMax;
    }
    keep(x, fit_lm(P, x));
  }
  // 2. The same spreads with every zero free, starting a factor 20 above its pole.
  P.free_zeros = true;
  for (const double spread : {0.3, 0.6, 1.0, 2.0}) {
    double x[kMaxParams];
    x[0] = loss_target(c, w_floor, 0.0);
    for (int k = 0; k < K; ++k) {
      x[1 + k] = std::log((k + 1) * spread / c);
      x[1 + K + k] = std::log(20.0);
    }
    keep(x, fit_lm(P, x));
  }
  // 3. From the best fit so far, every zero released a factor 4 above the band's top edge
  //    (where it barely changes the fit, so the descent can find where it helps), or a factor 4
  //    above its pole where that is higher.
  {
    double x[kMaxParams];
    for (int a = 0; a < n; ++a) x[a] = best[a];
    const double log_top = std::log(4.0 * std::tan(0.5 * w_hi));
    for (int k = 0; k < K; ++k) x[1 + K + k] = std::max(log_top - x[1 + k], std::log(4.0));
    keep(x, fit_lm(P, x));
  }
  // 4. The warm start: a fit with fewer sections, the missing ones parked transparent.
  if (warm != nullptr && warm->sections >= 1 && warm->sections <= K && warm->gain > 0.0) {
    double x[kMaxParams];
    x[0] = std::log(warm->gain);
    for (int k = 0; k < K; ++k) {
      const bool have = k < warm->sections;
      x[1 + k] = have ? std::log(warm->pole[k]) : kLogPoleMax;
      x[1 + K + k] = have ? std::log(warm->zero[k] / warm->pole[k]) : kLogRatioMax;
    }
    keep(x, fit_lm(P, x));
  }
  // 5. The design: the gain, and the sections sorted by pole, each with its own zero.
  out = LossFit{};
  out.gain = std::exp(best[0]);
  out.sections = K;
  int order[kMaxSections];
  // Each goes to its place among those before it. (In std::sort GCC sees reads behind so short an array when
  // it compiles with -O3, and there are none.)
  for (int k = 0; k < K; ++k) {
    int place = k;
    for (; place > 0 && best[1 + order[place - 1]] > best[1 + k]; --place) order[place] = order[place - 1];
    order[place] = k;
  }
  for (int k = 0; k < K; ++k) {
    out.pole[k] = std::exp(best[1 + order[k]]);
    out.zero[k] = out.pole[k] * std::exp(best[1 + K + order[k]]);
  }
  // 6. Its error on the dense grid: the largest relative error of ln|H| against the target.
  double err = 0.0;
  for (int j = 0; j < kCheckPoints; ++j) {
    const double w = w_lo * std::pow(w_hi / w_lo, static_cast<double>(j) / (kCheckPoints - 1));
    const double t = loss_target(c, w_floor, w);
    const double e = std::fabs((loss_model(out, w) - t) / t);
    err = std::isnan(e) ? kInf : std::max(err, e);  // a point whose error is not a number: infinite
  }
  out.max_rel_error = err;
  return Status::ok;
}

/// fdn_tail.hpp's default_mic_taps: two distinct rows r_0, r_1 of H (row 0 excluded) and one sign per
/// line, from the seed xored with the bytes of "mic-taps".
void default_mic_taps(std::uint64_t seed, int lines, double (&taps)[kMics][kMaxLines]) noexcept {
  // Rows 1..L-1 of H, drawn as the original 16-line set drew them: for 16 lines these are its
  // draws. (Row 0 is all ones, but with the seeded signs its tap would weight every line by
  // +-1/sqrt(L) as the other rows' taps do: leaving it out keeps the draws, and nothing more.)
  const int L = lines == kMaxLines ? kMaxLines : kLines;
  const auto rows = static_cast<unsigned>(L - 1);
  const double a = L == kLines ? 0.25 : 1.0 / std::sqrt(static_cast<double>(L));
  SplitMix64 rng{seed ^ 0x6d69632d74617073ULL};
  // r_0 from rows 1..L-1; r_1 from the L-2 rows left, skipping r_0: two distinct rows.
  const unsigned r0 = 1u + static_cast<unsigned>(rng.next() % rows);
  unsigned r1 = 1u + static_cast<unsigned>(rng.next() % (rows - 1u));
  if (r1 >= r0) ++r1;
  for (int i = 0; i < kMaxLines; ++i) taps[0][i] = taps[1][i] = 0.0;
  // Tap j on line i: the line's sign s_i (one top bit per draw) times H(r_j, i) / sqrt(L), with
  // H(r, i) = (-1)^popcount(r & i), Sylvester's order (fwht's). The shared signs keep the taps
  // orthogonal, as their rows are.
  for (int i = 0; i < L; ++i) {
    const double s = (rng.next() >> 63) != 0 ? -1.0 : 1.0;
    const auto ui = static_cast<unsigned>(i);
    taps[0][i] = s * ((std::popcount(r0 & ui) & 1) != 0 ? -a : a);
    taps[1][i] = s * ((std::popcount(r1 & ui) & 1) != 0 ? -a : a);
  }
}

/// The 32-line form for 16 lines, copied into the 16-line array.
void default_mic_taps(std::uint64_t seed, double (&taps)[kMics][kLines]) noexcept {
  double t[kMics][kMaxLines];
  default_mic_taps(seed, kLines, t);
  for (int j = 0; j < kMics; ++j)
    for (int i = 0; i < kLines; ++i) taps[j][i] = t[j][i];
}

}  // namespace fdn

// ===========================================================================================================
// The plan: configure()'s checks and the line lengths, shared with validate()
// ===========================================================================================================

namespace {

/// What configure() fixes from its parameters before the loss fit. Built by plan_network;
/// configure() designs the loss filters from it, validate() only asks whether it was built.
struct NetworkPlan {
  int lines = 0;                 ///< L
  int len[fdn::kMaxLines] = {};  ///< m_i [samples]
  double spread = 0.0;           ///< the spread the lengths use
  double floor_hz = 0.0;         ///< the floor [Hz]: p.floor_hz, or f_N / 4
  bool lossless = false;         ///< p.lossless, or eta 0: no loss filters
  /// The fit's arguments (lossy only): floor and band in radians per sample, c_i = eta m_i / 2.
  double w_floor = 0.0, w_lo = 0.0, w_hi = 0.0;
  double c[fdn::kMaxLines] = {};  ///< c_i, line i's loss per radian per sample
  double c_max = 0.0;             ///< the largest c_i: the section search's starting estimate
};

/// configure()'s checks of p at fs, in its order, and the line lengths: invalid_argument for a
/// parameter out of range, no set of lengths at the spreads p allows (length_spread, then
/// length_spread + k kLengthSpreadStep up to max_length_spread), or a line whose fit arguments
/// fdn::fit_loss refuses; out_of_memory where n fs or the lengths' sum exceeds `capacity`
/// samples. FdnTail::validate is this with the largest capacity. The order matters to the status
/// returned (out_of_memory for n fs is checked before the spreads), not to whether p is refused.
/// Plan time; no allocation.
Status plan_network(const FdnTailParams& p, double fs, int capacity, NetworkPlan& out) noexcept {
  // 1. The board: n > 0 and finite, eta in [0, 1], f_N in (0, fs/2); each written so that a NaN
  //    fails it.
  const BoardHighBand& bd = p.board;
  const double nyq = 0.5 * fs;
  if (!(bd.modal_density_per_hz > 0.0) || !std::isfinite(bd.modal_density_per_hz) ||
      !(bd.loss_factor >= 0.0) || !(bd.loss_factor <= 1.0) || !(bd.modal_cutoff_hz > 0.0) ||
      !(bd.modal_cutoff_hz < nyq))
    return Status::invalid_argument;
  // 2. The floor and the fit band, defaults derived from f_N (a value not above 0, or NaN, takes
  //    the default), the band's top clamped to 0.35 fs; then the fit's other parameters.
  const double floor_hz = p.floor_hz > 0.0 ? p.floor_hz : 0.25 * bd.modal_cutoff_hz;
  const double lo_hz = p.fit_lo_hz > 0.0 ? p.fit_lo_hz : bd.modal_cutoff_hz * (2.0 / 3.0);
  const double hi_hz = std::min(p.fit_hi_hz, 0.35 * fs);
  if (!(floor_hz < nyq) || !(lo_hz > 0.0) || !(hi_hz > lo_hz) || !(p.fit_tolerance > 0.0) || p.sections < 0 ||
      p.sections > fdn::kMaxSections)
    return Status::invalid_argument;
  // 3. The line count; the total delay round(n fs), at least kMinMeanLength per line and within the
  //    capacity; the two spreads' range.
  if (!fdn::valid_line_count(p.lines)) return Status::invalid_argument;
  const int L = p.lines;
  const double total_d = std::round(bd.modal_density_per_hz * fs);
  if (!(total_d >= L * fdn::kMinMeanLength)) return Status::invalid_argument;
  if (total_d > static_cast<double>(capacity)) return Status::out_of_memory;
  if (!(p.length_spread >= 0.0) || !(p.length_spread <= fdn::kMaxLengthSpread) ||
      !(p.max_length_spread >= 0.0) || !(p.max_length_spread <= fdn::kMaxLengthSpread))
    return Status::invalid_argument;
  // 4. The lengths: at length_spread, then on the 0.01 grid above it up to max_length_spread
  //    (k times the step, not a running sum, so the grid does not drift), the first spread with a
  //    set.
  const auto total = static_cast<int>(total_d);
  const std::span<int> lens(out.len, static_cast<std::size_t>(L));
  double spread = p.length_spread;
  Status st = fdn::line_lengths(total, spread, p.seed, lens);
  for (int k = 1; st != Status::ok && spread < p.max_length_spread; ++k) {
    spread = std::min(p.length_spread + k * fdn::kLengthSpreadStep, p.max_length_spread);
    st = fdn::line_lengths(total, spread, p.seed, lens);
  }
  if (st != Status::ok) return st;
  // The lengths may sum to 2 samples above round(n fs): the store must hold them too.
  int sum = 0;
  for (int i = 0; i < L; ++i) sum += out.len[i];
  if (sum > capacity) return Status::out_of_memory;
  out.lines = L;
  out.spread = spread;
  out.floor_hz = floor_hz;
  out.lossless = p.lossless || bd.loss_factor == 0.0;
  // 5. A lossy network: the fit's arguments per line, checked as fit_loss will check them.
  if (!out.lossless) {
    out.w_floor = 2.0 * kPi * floor_hz / fs;
    out.w_lo = 2.0 * kPi * lo_hz / fs;
    out.w_hi = 2.0 * kPi * hi_hz / fs;
    out.c_max = 0.0;
    for (int i = 0; i < L; ++i) {
      out.c[i] = 0.5 * bd.loss_factor * out.len[i];
      out.c_max = std::max(out.c_max, out.c[i]);
      // Parameters that pass the checks above but round to nothing: c_i = 0 for the least
      // subnormal eta, w_lo = 0 for a subnormal fit_lo_hz (any section count fit_loss takes).
      if (!fit_arguments_valid(out.c[i], out.w_floor, out.w_lo, out.w_hi, 1)) return Status::invalid_argument;
    }
  }
  return Status::ok;
}

}  // namespace

// ===========================================================================================================
// FdnTail: validate, configure, and the design as realized
// ===========================================================================================================

/// fdn_tail.hpp's validate: init()'s rate check, then plan_network with no capacity limit (so no
/// out_of_memory but for n fs past the largest int, which counts as a refusal too).
template <class T>
Status FdnTail<T>::validate(const FdnTailParams& p, double fs_hz) noexcept {
  if (!(fs_hz > 0.0) || !(fs_hz < 1e7)) return Status::invalid_argument;  // init()'s rate
  NetworkPlan plan;
  return plan_network(p, fs_hz, std::numeric_limits<int>::max(), plan) == Status::ok
             ? Status::ok
             : Status::invalid_argument;
}

/// fdn_tail.hpp's configure, in three parts: the plan, the loss fit, the store. Nothing is stored
/// until the plan and every fit have passed, so a refusal leaves the old design in the members,
/// unused (configured_ is false).
template <class T>
Status FdnTail<T>::configure(const FdnTailParams& p) noexcept {
  // 1. Unconfigured, and so silent, until the last step; then the plan (checks and lengths).
  configured_ = false;
  if (!initialized_) return Status::not_ready;
  NetworkPlan plan;
  if (const Status st = plan_network(p, fs_, capacity_, plan); st != Status::ok) return st;
  const int L = plan.lines;
  const int* const lens = plan.len;

  // 2. Loss filters.
  const bool lossless = plan.lossless;
  fdn::LossFit fits[fdn::kMaxLines];
  double err = 0.0;
  int K = 0;
  if (!lossless) {
    const double w_floor = plan.w_floor, w_lo = plan.w_lo, w_hi = plan.w_hi;
    const double* const c = plan.c;
    const double c_max = plan.c_max;
    // Fit every line with `sections` sections, warm-started from `warm` (the fits with one
    // section fewer), so that adding a section makes a line's fit worse by at most the new
    // section's own small loss: one of its starts is the last count's fit with the new section
    // parked transparent, and the descent only lowers the cost from there. (That loss matters only
    // for a target near 0, a tiny eta: fit_error()'s doc.) A fit refused leaves its LossFit as it
    // was: the network is refused instead (plan_network has refused the arguments fit_loss
    // refuses; this stays as the backstop).
    bool refused = false;
    auto fit_all = [&](int sections, fdn::LossFit(&f)[fdn::kMaxLines], const fdn::LossFit* warm) noexcept {
      double e = 0.0;
      for (int i = 0; i < L; ++i) {
        if (fdn::fit_loss(c[i], w_floor, w_lo, w_hi, sections, f[i], warm != nullptr ? &warm[i] : nullptr) !=
            Status::ok)
          refused = true;
        e = std::max(e, f[i].max_rel_error);
      }
      return e;
    };
    // 2a. A count given: every line fitted with it, whatever its error.
    if (p.sections > 0) {
      K = p.sections;
      err = fit_all(K, fits, nullptr);
    } else {
      // 2b. The count searched. Start just below the slope estimate: the steepest target slope in
      //     the band, in nepers per neper of tan(w/2), is c max 2W / (1 + W^2); a section gives at
      //     most 1. (The slope d(c w) / d(ln W) = 2 c W / (1 + W^2) peaks at W = 1, w = pi / 2, so
      //     the W used is the band's nearest 1; c max is the largest c_i.)
      const double wl = std::tan(0.5 * w_lo), wh = std::tan(0.5 * w_hi);
      const double wpk = std::clamp(1.0, wl, wh);
      const double slope = c_max * 2.0 * wpk / (1.0 + wpk * wpk);
      const int k0 = std::clamp(static_cast<int>(std::ceil(slope)) - 1, 1, kMaxSections);
      // Add sections until the tolerance is met, or keep the best count (fdn::choose_sections
      // has the rule). Each count starts from the fits of the one before; `best` holds the
      // design of the best count so far (the first count's whatever its error: an infinite
      // one, from a gain that underflows to 0, must not leave it unset).
      fdn::LossFit prev[fdn::kMaxLines], best[fdn::kMaxLines];
      const fdn::SectionChoice choice = fdn::choose_sections(
          k0, p.fit_tolerance,
          [&](int k) noexcept {
            if (k > k0)
              for (int i = 0; i < L; ++i) prev[i] = fits[i];
            return fit_all(k, fits, k > k0 ? prev : nullptr);
          },
          [&]() noexcept {
            for (int i = 0; i < L; ++i) best[i] = fits[i];
          });
      K = choice.sections;
      err = choice.error;
      // Missed: fits holds the last count tried, which need not be the best; restore the best.
      if (!(err <= p.fit_tolerance))
        for (int i = 0; i < L; ++i) fits[i] = best[i];
    }
    if (refused) return Status::invalid_argument;
  }

  // 3. The store: the lengths and their offsets, then per line its gain and its sections.
  floor_hz_ = plan.floor_hz;
  spread_ = plan.spread;
  eta_ = lossless ? 0.0 : p.board.loss_factor;
  total_ = 0;
  for (int i = 0; i < L; ++i) {
    len_[i] = lens[i];
    off_[i] = total_;
    total_ += lens[i];
    // At most the floor's target, also as stored; with sections that pass at most 1 at DC
    // (store_section), line_gain(i, f) <= target_gain(i, 0) at every f. target_gain reads eta_,
    // floor_hz_ and len_[i], all of the new design by here. Test: "FdnTail loss filters: no line
    // passes more than the floor's target at any frequency".
    gain_[i] = lossless ? T(1) : round_down<T>(std::min(fits[i].gain, target_gain(i, 0.0)));
    for (int k = 0; k < kMaxSections; ++k) {
      if (k >= K) {  // unused: identity, never run, no storage
        b0_[k][i] = T(1);
        b1_[k][i] = T(0);
        p_[k][i] = T(0);
        store_[k][i] = mu_[k][i] = dc_[k][i] = 0.0;
        continue;
      }
      fdn::store_shelf(fdn::shelf_coeffs(fits[i].pole[k], fits[i].zero[k]), b0_[k][i], b1_[k][i], p_[k][i]);
      // Storage and dissipation weights of the section as stored (DC gain 1, or below 1 by
      // an ulp of b1 where T cannot hold 1 - p - b0).
      const double b0 = static_cast<double>(b0_[k][i]), pk = static_cast<double>(p_[k][i]);
      dc_[k][i] = 1.0 - b0;
      mu_[k][i] = (pk + b0) / (1.0 - b0);
      store_[k][i] = 1.0 / ((1.0 - b0) * (1.0 - pk));
    }
  }
  sections_ = K;
  fit_error_ = err;
  lines_ = L;
  // 4. The feedback's scale, and the energy share it loses per pass, booked by the audit.
  scale_ = fdn::hadamard_scale<T>(L);
  {
    // 1 - L s^2 as one rounding of the exact value (exact for a float s): >= 0.
    const auto sd = static_cast<double>(scale_);
    matrix_loss_ = -std::fma(static_cast<double>(L) * sd, sd, -1.0);
  }
  // 5. The default taps (lines_ is L now, which set_mic_taps reads), the parameters, and a clear
  //    state: configured from here.
  double taps[kMics][fdn::kMaxLines] = {};
  fdn::default_mic_taps(p.seed, L, taps);
  for (int j = 0; j < kMics; ++j) set_mic_taps(j, taps[j]);
  params_ = p;
  configured_ = true;
  clear();
  return Status::ok;
}

/// g_i times each stored section's |H(e^{jw})| at w = 2 pi f / fs, in double.
template <class T>
double FdnTail<T>::line_gain(int i, double f_hz) const noexcept {
  const double w = 2.0 * kPi * f_hz / fs_;
  double g = static_cast<double>(gain_[i]);
  const double cw = std::cos(w), sw = std::sin(w);
  for (int k = 0; k < sections_; ++k) {
    const double b0 = static_cast<double>(b0_[k][i]), b1 = static_cast<double>(b1_[k][i]);
    const double pk = static_cast<double>(p_[k][i]);
    // |b0 + b1 e^{-jw}| and |1 - p e^{-jw}| from their real and imaginary parts: expanded,
    // b0^2 + 2 b0 b1 cos w + b1^2 cancels near Nyquist for b0 ~ b1 and can round negative
    // ("FdnTail line_gain is finite up to Nyquist and never rises with f").
    const double nr = b0 + b1 * cw, ni = b1 * sw, dr = 1.0 - pk * cw, di = pk * sw;
    g *= std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
  }
  return g;
}

/// exp(-pi eta max(f, floor) m_i / fs); eta_ is 0 when lossless, so the target is 1.
template <class T>
double FdnTail<T>::target_gain(int i, double f_hz) const noexcept {
  return std::exp(-kPi * eta_ * std::max(f_hz, floor_hz_) * len_[i] / fs_);
}

/// 3 ln 10 / (pi eta max(f, floor)), infinite when lossless.
template <class T>
double FdnTail<T>::target_t60(double f_hz) const noexcept {
  return eta_ > 0.0 ? kLn1000 / (kPi * eta_ * std::max(f_hz, floor_hz_))
                    : std::numeric_limits<double>::infinity();
}

// The two sample types: the out-of-line members above for float and double (fdn_tail.hpp, at its
// end, says why the header declares no extern template).
template class FdnTail<float>;
template class FdnTail<double>;

}  // namespace bdsm
