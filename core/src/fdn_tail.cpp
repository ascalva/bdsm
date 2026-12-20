// FdnTail design: line lengths, loss-filter fit, microphone taps, drive high-pass.
// Off the audio thread; no allocation.
#include "pm/resonators/fdn_tail.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>

#include "pm/la/dense.hpp"

namespace pm {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLn1000 = 6.907755278982137;  // 3 ln 10: T60 = kLn1000 / sigma

struct SplitMix64 {
  std::uint64_t s;
  std::uint64_t next() noexcept {
    std::uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  double uniform() noexcept { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
};

bool is_prime(int n) noexcept {
  if (n < 2) return false;
  if (n % 2 == 0) return n == 2;
  for (int d = 3; d <= n / d; d += 2)
    if (n % d == 0) return false;
  return true;
}

bool used(const int* v, int count, int x) noexcept {
  for (int i = 0; i < count; ++i)
    if (v[i] == x) return true;
  return false;
}

// Up to kNear primes past `from` in direction dir (+1 or -1) within [lo, hi] that no line of
// v holds, nearest first; returns how many.
constexpr int kNear = 3;
int free_primes(const int* v, int count, int from, int dir, int lo, int hi, int (&c)[kNear]) noexcept {
  int n = 0;
  for (int x = from + dir; n < kNear && x >= lo && x <= hi; x += dir)
    if (is_prime(x) && !used(v, count, x)) c[n++] = x;
  return n;
}

// ---- loss fit -------------------------------------------------------------------------
//
// Parameters: x[0] = ln gain; x[1 + k] = ln alpha_k; x[1 + K + k] = ln(beta_k / alpha_k).

constexpr int kFitPoints = 48;
constexpr int kCheckPoints = 256;
constexpr int kMaxParams = 2 * fdn::kMaxSections + 1;
constexpr double kLogPoleMax = 5.0;    // alpha = 148: corner at 0.498 fs, transparent in any band
constexpr double kLogPoleBelow = 4.0;  // a pole at most e^4 = 55 times below the band's low edge
constexpr double kLogRatioMin = 0.1;   // beta >= 1.105 alpha: bounded storage weight
constexpr double kLogRatioMax = 20.0;  // beta = 5e8 alpha: a plain lowpass
constexpr double kLogGainMin = -50.0;

struct FitProblem {
  int sections = 0;
  double log_pole_min = 0.0;    // at most kLogPoleMax
  double log_gain_max = 0.0;    // -c w_floor: no line passes more than the floor's target
  bool free_zeros = true;       // false: every zero held where it is (plain lowpass sections)
  double w2[kFitPoints] = {};   // tan^2(w/2)
  double t[kFitPoints] = {};    // target ln|H|
  double inv[kFitPoints] = {};  // 1 / |target|

  // lower(a) <= upper(a) for every a (std::clamp requires it): where the floor's target lies
  // below e^kLogGainMin (c w_floor > 50) the gain is held at the target.
  [[nodiscard]] double lower(int a) const noexcept {
    return a == 0 ? std::min(kLogGainMin, log_gain_max) : a <= sections ? log_pole_min : kLogRatioMin;
  }
  [[nodiscard]] double upper(int a) const noexcept {
    return a == 0 ? log_gain_max : a <= sections ? kLogPoleMax : kLogRatioMax;
  }
};

// e^{-2 ln alpha} and e^{-2 ln beta} per section.
void corner_weights(const FitProblem& P, const double* x, double* ea, double* eb) noexcept {
  for (int k = 0; k < P.sections; ++k) {
    ea[k] = std::exp(-2.0 * x[1 + k]);
    eb[k] = std::exp(-2.0 * (x[1 + k] + x[1 + P.sections + k]));
  }
}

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

void clamp_params(const FitProblem& P, double* x) noexcept {
  for (int a = 0; a < 2 * P.sections + 1; ++a) x[a] = std::clamp(x[a], P.lower(a), P.upper(a));
}

// Levenberg-Marquardt with Marquardt scaling, projected on the bounds: a parameter at a
// bound whose descent direction points out of the box is held for the step (so a section
// parked at a bound does not stall the others), and every step is clamped.
double fit_lm(const FitProblem& P, double* x) noexcept {
  const int K = P.sections, n = 2 * K + 1;
  double r[kFitPoints], rn[kFitPoints], J[kFitPoints * kMaxParams];
  double A[kMaxParams * kMaxParams], M[kMaxParams * kMaxParams], g[kMaxParams], d[kMaxParams], xn[kMaxParams];
  clamp_params(P, x);
  double cost = fit_cost(P, x, r);
  double lambda = 1e-3;
  for (int it = 0; it < 300; ++it) {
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
    bool held[kMaxParams];
    for (int a = 0; a < n; ++a)
      held[a] = (!P.free_zeros && a > K) || (x[a] <= P.lower(a) && g[a] > 0.0) ||
                (x[a] >= P.upper(a) && g[a] < 0.0);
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
    if (!accepted || gain <= 1e-13 * cost) break;
  }
  return cost;
}

// The largest T at or below x.
template <class T>
T round_down(double x) noexcept {
  T t = static_cast<T>(x);
  if (static_cast<double>(t) > x) t = std::nextafter(t, -std::numeric_limits<T>::infinity());
  return t;
}

// a - b rounded down in T. Knuth's TwoSum recovers the rounding error of a - b exactly
// (additions only, so no contraction applies); a negative error means the rounded
// difference lies above the exact one.
template <class T>
T sub_down(T a, T b) noexcept {
  const T s = a - b;
  const T bv = s - a;
  const T av = s - bv;
  const T err = (a - av) + ((-b) - bv);  // a - b = s + err exactly
  return err < T(0) ? std::nextafter(s, -std::numeric_limits<T>::infinity()) : s;
}

// fdn::store_shelf: one section in T whose DC gain (b0 + b1) / (1 - p) is at most 1 in the
// stored numbers (the header says when q - b0 rounds).
template <class T>
void store_section(const fdn::ShelfCoeffs& sc, T& b0, T& b1, T& p) noexcept {
  T q;
  if (sc.p >= 0.5) {
    p = static_cast<T>(sc.p);
    q = T(1) - p;
  } else {
    q = static_cast<T>(1.0 - sc.p);
    p = T(1) - q;
  }
  b0 = static_cast<T>(sc.b0);
  b1 = sub_down(q, b0);
}

// The arguments fdn::fit_loss takes (it refuses the others); configure()'s plan checks every
// line's with the same test before fitting.
bool fit_arguments_valid(double c, double w_floor, double w_lo, double w_hi, int sections) noexcept {
  return c > 0.0 && std::isfinite(c) && w_floor >= 0.0 && w_lo > 0.0 && w_hi > w_lo && w_hi < kPi &&
         sections >= 1 && sections <= fdn::kMaxSections;
}

}  // namespace

namespace fdn {

Status line_lengths(int total, double spread, std::uint64_t seed, std::span<int> out_span) noexcept {
  const int L = static_cast<int>(out_span.size());
  if (!valid_line_count(L) || total < L * kMinMeanLength || !(spread >= 0.0) || !(spread <= 0.9))
    return Status::invalid_argument;
  int* const out = out_span.data();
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
  // Close the miss: each round moves one line to its next free prime toward the total, the
  // move that leaves the smallest miss. Where no such move shrinks it (every line's next
  // free prime that way is more than twice the miss away), one line moves up and another
  // down, each to one of its kNear nearest free primes. Every move changes the sum by an
  // even number (odd primes), so an odd total ends at best 1 off.
  for (int it = 0; it < 256 && miss != 0; ++it) {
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
    if (bi < 0) break;
    miss -= (bi_len - out[bi]) + (bj_len - out[bj]);
    out[bi] = bi_len;
    out[bj] = bj_len;
  }
  return std::abs(miss) <= kLengthSlack ? Status::ok : Status::invalid_argument;
}

double loss_target(double c, double w_floor, double w) noexcept { return -c * std::max(w, w_floor); }

double loss_model(const LossFit& f, double w) noexcept {
  const double t = std::tan(0.5 * w);
  double m = std::log(f.gain);
  for (int k = 0; k < f.sections; ++k) {
    const double qa = t / f.pole[k], qb = t / f.zero[k];
    m -= 0.5 * (std::log1p(qa * qa) - std::log1p(qb * qb));
  }
  return m;
}

ShelfCoeffs shelf_coeffs(double alpha, double beta) noexcept {
  const double k = alpha / (1.0 + alpha), ib = 1.0 / beta;
  return {k * (1.0 + ib), k * (1.0 - ib), (1.0 - alpha) / (1.0 + alpha)};
}

void store_shelf(const ShelfCoeffs& sc, float& b0, float& b1, float& p) noexcept {
  store_section(sc, b0, b1, p);
}
void store_shelf(const ShelfCoeffs& sc, double& b0, double& b1, double& p) noexcept {
  store_section(sc, b0, b1, p);
}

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
  // double); the descent cannot move then, and the first start, clamped, is the design.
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
  //    four ways (Stirling: a uniform spacing 1/c in w gives the linear slope).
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
  //    (where it barely changes the fit, so the descent can find where it helps).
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
  out = LossFit{};
  out.gain = std::exp(best[0]);
  out.sections = K;
  int order[kMaxSections];
  for (int k = 0; k < K; ++k) order[k] = k;
  std::sort(order, order + K, [&](int a, int b) { return best[1 + a] < best[1 + b]; });
  for (int k = 0; k < K; ++k) {
    out.pole[k] = std::exp(best[1 + order[k]]);
    out.zero[k] = out.pole[k] * std::exp(best[1 + K + order[k]]);
  }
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

void default_mic_taps(std::uint64_t seed, int lines, double (&taps)[kMics][kMaxLines]) noexcept {
  // Rows 1..L-1 of H (row 0, all ones, would hear only the lines' sum); for 16 lines the
  // draws of the original 16-line set.
  const int L = lines == kMaxLines ? kMaxLines : kLines;
  const auto rows = static_cast<unsigned>(L - 1);
  const double a = L == kLines ? 0.25 : 1.0 / std::sqrt(static_cast<double>(L));
  SplitMix64 rng{seed ^ 0x6d69632d74617073ULL};
  const unsigned r0 = 1u + static_cast<unsigned>(rng.next() % rows);
  unsigned r1 = 1u + static_cast<unsigned>(rng.next() % (rows - 1u));
  if (r1 >= r0) ++r1;
  for (int i = 0; i < kMaxLines; ++i) taps[0][i] = taps[1][i] = 0.0;
  for (int i = 0; i < L; ++i) {
    const double s = (rng.next() >> 63) != 0 ? -1.0 : 1.0;
    const auto ui = static_cast<unsigned>(i);
    taps[0][i] = s * ((std::popcount(r0 & ui) & 1) != 0 ? -a : a);
    taps[1][i] = s * ((std::popcount(r1 & ui) & 1) != 0 ? -a : a);
  }
}

void default_mic_taps(std::uint64_t seed, double (&taps)[kMics][kLines]) noexcept {
  double t[kMics][kMaxLines];
  default_mic_taps(seed, kLines, t);
  for (int j = 0; j < kMics; ++j)
    for (int i = 0; i < kLines; ++i) taps[j][i] = t[j][i];
}

}  // namespace fdn

namespace {

// What configure() fixes from its parameters before the loss fit.
struct NetworkPlan {
  int lines = 0;
  int len[fdn::kMaxLines] = {};
  double spread = 0.0;  // the spread the lengths use
  double floor_hz = 0.0;
  bool lossless = false;
  // The fit's arguments (lossy only): floor and band in radians per sample, c_i = eta m_i / 2.
  double w_floor = 0.0, w_lo = 0.0, w_hi = 0.0;
  double c[fdn::kMaxLines] = {};
  double c_max = 0.0;
};

// configure()'s checks of p at fs, in its order, and the line lengths: invalid_argument for a
// parameter out of range, no set of lengths at the spreads p allows (length_spread, then
// length_spread + k kLengthSpreadStep up to max_length_spread), or a line whose fit arguments
// fdn::fit_loss refuses; out_of_memory where n fs or the lengths' sum exceeds `capacity`
// samples. FdnTail::validate is this with the largest capacity.
Status plan_network(const FdnTailParams& p, double fs, int capacity, NetworkPlan& out) noexcept {
  const BoardHighBand& bd = p.board;
  const double nyq = 0.5 * fs;
  if (!(bd.modal_density_per_hz > 0.0) || !std::isfinite(bd.modal_density_per_hz) ||
      !(bd.loss_factor >= 0.0) || !(bd.loss_factor <= 1.0) || !(bd.modal_cutoff_hz > 0.0) ||
      !(bd.modal_cutoff_hz < nyq))
    return Status::invalid_argument;
  const double floor_hz = p.floor_hz > 0.0 ? p.floor_hz : 0.25 * bd.modal_cutoff_hz;
  const double lo_hz = p.fit_lo_hz > 0.0 ? p.fit_lo_hz : bd.modal_cutoff_hz * (2.0 / 3.0);
  const double hi_hz = std::min(p.fit_hi_hz, 0.35 * fs);
  if (!(floor_hz < nyq) || !(lo_hz > 0.0) || !(hi_hz > lo_hz) || !(p.fit_tolerance > 0.0) || p.sections < 0 ||
      p.sections > fdn::kMaxSections)
    return Status::invalid_argument;
  if (!fdn::valid_line_count(p.lines)) return Status::invalid_argument;
  const int L = p.lines;
  const double total_d = std::round(bd.modal_density_per_hz * fs);
  if (!(total_d >= L * fdn::kMinMeanLength)) return Status::invalid_argument;
  if (total_d > static_cast<double>(capacity)) return Status::out_of_memory;
  if (!(p.length_spread >= 0.0) || !(p.length_spread <= fdn::kMaxLengthSpread) ||
      !(p.max_length_spread >= 0.0) || !(p.max_length_spread <= fdn::kMaxLengthSpread))
    return Status::invalid_argument;
  const auto total = static_cast<int>(total_d);
  const std::span<int> lens(out.len, static_cast<std::size_t>(L));
  double spread = p.length_spread;
  Status st = fdn::line_lengths(total, spread, p.seed, lens);
  for (int k = 1; st != Status::ok && spread < p.max_length_spread; ++k) {
    spread = std::min(p.length_spread + k * fdn::kLengthSpreadStep, p.max_length_spread);
    st = fdn::line_lengths(total, spread, p.seed, lens);
  }
  if (st != Status::ok) return st;
  int sum = 0;
  for (int i = 0; i < L; ++i) sum += out.len[i];
  if (sum > capacity) return Status::out_of_memory;
  out.lines = L;
  out.spread = spread;
  out.floor_hz = floor_hz;
  out.lossless = p.lossless || bd.loss_factor == 0.0;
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

template <class T>
Status FdnTail<T>::validate(const FdnTailParams& p, double fs_hz) noexcept {
  if (!(fs_hz > 0.0) || !(fs_hz < 1e7)) return Status::invalid_argument;  // init()'s rate
  NetworkPlan plan;
  return plan_network(p, fs_hz, std::numeric_limits<int>::max(), plan) == Status::ok
             ? Status::ok
             : Status::invalid_argument;
}

template <class T>
Status FdnTail<T>::configure(const FdnTailParams& p) noexcept {
  configured_ = false;
  if (!initialized_) return Status::not_ready;
  NetworkPlan plan;
  if (const Status st = plan_network(p, fs_, capacity_, plan); st != Status::ok) return st;
  const int L = plan.lines;
  const int* const lens = plan.len;

  // Loss filters.
  const bool lossless = plan.lossless;
  fdn::LossFit fits[fdn::kMaxLines];
  double err = 0.0;
  int K = 0;
  if (!lossless) {
    const double w_floor = plan.w_floor, w_lo = plan.w_lo, w_hi = plan.w_hi;
    const double* const c = plan.c;
    const double c_max = plan.c_max;
    // Fit every line with `sections` sections, warm-started from `warm` (the fits with one
    // section fewer) so that adding a section never makes a line's fit worse. A fit refused
    // leaves its LossFit as it was: the network is refused instead (plan_network has refused
    // the arguments fit_loss refuses; this stays as the backstop).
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
    if (p.sections > 0) {
      K = p.sections;
      err = fit_all(K, fits, nullptr);
    } else {
      // Start just below the slope estimate: the steepest target slope in the band, in
      // nepers per neper of tan(w/2), is c max 2W / (1 + W^2); a section gives at most 1.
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
      if (!(err <= p.fit_tolerance))
        for (int i = 0; i < L; ++i) fits[i] = best[i];
    }
    if (refused) return Status::invalid_argument;
  }

  floor_hz_ = plan.floor_hz;
  spread_ = plan.spread;
  eta_ = lossless ? 0.0 : p.board.loss_factor;
  total_ = 0;
  for (int i = 0; i < L; ++i) {
    len_[i] = lens[i];
    off_[i] = total_;
    total_ += lens[i];
    // At most the floor's target, also as stored; with sections that pass at most 1 at DC
    // (store_section), line_gain(i, f) <= target_gain(i, 0) at every f.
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
  scale_ = fdn::hadamard_scale<T>(L);
  {
    // 1 - L s^2 as one rounding of the exact value (exact for a float s): >= 0.
    const auto sd = static_cast<double>(scale_);
    matrix_loss_ = -std::fma(static_cast<double>(L) * sd, sd, -1.0);
  }
  double taps[kMics][fdn::kMaxLines] = {};
  fdn::default_mic_taps(p.seed, L, taps);
  for (int j = 0; j < kMics; ++j) set_mic_taps(j, taps[j]);
  params_ = p;
  configured_ = true;
  clear();
  return Status::ok;
}

template <class T>
double FdnTail<T>::line_gain(int i, double f_hz) const noexcept {
  const double w = 2.0 * kPi * f_hz / fs_;
  double g = static_cast<double>(gain_[i]);
  const double cw = std::cos(w), sw = std::sin(w);
  for (int k = 0; k < sections_; ++k) {
    const double b0 = static_cast<double>(b0_[k][i]), b1 = static_cast<double>(b1_[k][i]);
    const double pk = static_cast<double>(p_[k][i]);
    // |b0 + b1 e^{-jw}| and |1 - p e^{-jw}| from their real and imaginary parts: expanded,
    // b0^2 + 2 b0 b1 cos w + b1^2 cancels near Nyquist for b0 ~ b1 and can round negative.
    const double nr = b0 + b1 * cw, ni = b1 * sw, dr = 1.0 - pk * cw, di = pk * sw;
    g *= std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
  }
  return g;
}

template <class T>
double FdnTail<T>::target_gain(int i, double f_hz) const noexcept {
  return std::exp(-kPi * eta_ * std::max(f_hz, floor_hz_) * len_[i] / fs_);
}

template <class T>
double FdnTail<T>::target_t60(double f_hz) const noexcept {
  return eta_ > 0.0 ? kLn1000 / (kPi * eta_ * std::max(f_hz, floor_hz_))
                    : std::numeric_limits<double>::infinity();
}

template class FdnTail<float>;
template class FdnTail<double>;

}  // namespace pm
