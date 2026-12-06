#pragma once
// FdnTail: the board's high band above its modal bank, a feedback delay network of L = 16 or
// 32 lines (FdnTailParams::lines). ADR-0002 5.5, 5.7 and 8.3 B21; DESIGN.md L224.
//
// Above f_N the board's modes overlap and the bank stops. The high-band element of each
// bridge segment absorbs power R vbar^2 there (ADR-0002 5.5); this network carries that
// energy as the diffuse field's reverberation and radiates it to two virtual microphones.
// It is one-way: nothing flows back into the bridge. The bridge drives one network: its 32
// elements (16 segments x two axes, both driving the same board modes above f_N) one line
// each, so L = 32 there (high_band_tail.hpp); 16 is the standalone default.
//
// Per sample, with o the L line outputs (the oldest samples), u the drive:
//
//   x = L(o)            per-line loss filter: a gain g_i <= 1, then K first-order shelf
//                       sections (DC gain 1, falling to alpha/beta at Nyquist)
//   y = s H x           L x L Sylvester Hadamard, s = 1/sqrt(L): 1/4 exactly for 16; for 32
//                       the largest float (double) with 32 s^2 <= 1, so ||y|| <= ||x|| holds
//                       for the stored scale and its shortfall (1 - L s^2) ||x||^2, at most a
//                       few rounding units, is booked as dissipation
//   w = y + u           one drive per line (an isometric injection)
//   lines <- w          a value written now is read again m_i samples later
//   mic_j = c_j . w     two taps; ||c_j|| = 1 by default, orthogonal, signs from the seed
//
// Delay. Line lengths are distinct primes spread around n fs / L whose sum is n fs to 2
// samples, so the network's modal density is the board's asymptotic density n, whatever L.
// Where the spread asked for (length_spread) has no such set, max_length_spread lets the
// network take the smallest wider spread on a 0.01 grid that has one (length_spread() reports
// the spread used); a board whose n fs no allowed spread reaches is refused (invalid_argument).
// validate() is configure()'s refusals without an arena or the loss fit.
//
// Loss. A field with loss factor eta decays at sigma(f) = pi eta f, T60 = 3 ln 10 / (pi eta
// f) (the ADR's 2.2 / (eta f)). Line i of length m_i must then attenuate by
// exp(-sigma m_i / fs) = exp(-c_i w) per pass, c_i = eta m_i / 2, w = 2 pi f / fs: every
// loop of total length M decays by exp(-sigma M / fs), so every pole near f sits at radius
// exp(-sigma / fs) (Jot's rule). The filter of each line is a gain and K sections fitted to
// that target (log magnitude, relative error) over the fit band; K is the fewest sections
// that meet fit_tolerance, the same for all lines (one vector loop).
//
// Floor. Below the band nothing is fitted; floor_hz bounds the loss from below instead. The
// gain is at most the floor's per-pass target exp(-c_i w_floor) and every section passes at
// most 1, so line i passes at most that at every frequency (stored coefficients included):
// by Jot's rule, as in the band, the field decays at least at sigma(floor_hz) at every
// frequency, and the network never stores energy. The default f_N / 4 lets the fit bend
// down to the band's slope: the sections' attenuation is concave in tan^2(w/2), so from a
// gain at the floor's level the model can meet the target's value and slope only from
// 2 w_floor up. A floor at f_N / 2, a third below the default band, leaves the band's low
// edge 9-10% too lossy for any K from 5 to 12.
//
// A section is the bilinear image of (1 + s/beta) / (1 + s/alpha), beta > alpha (corners
// prewarped: alpha = tan(pi f_pole / fs)), in transposed direct form II:
//
//   y = b0 x + z,  z+ = b1 x + p y,   p = (1 - alpha)/(1 + alpha),  b0 + b1 = 1 - p.
//
// Its DC gain is 1, so it is passive exactly with storage P z^2, P = 1 / ((1 - b0)(1 - p)),
// and dissipates mu (z - (1 - b0) x)^2 per step, mu = (p + b0) / (1 - b0) > 0: the
// dissipation form vanishes on the DC steady state, which fixes P. beta -> infinity gives
// the plain bilinear lowpass (zero at Nyquist, P = 2 / (1 - p^2), mu = 1). Stored in T, p
// and 1 - p are both exact and b1 is 1 - p - b0 rounded down (fdn::store_shelf): the stored
// DC gain is 1 or just below, never above.
//
// Energy (state in sqrt(W): a drive u = sqrt(R) vbar carries power u^2):
//
//   E = T (sum over all line slots s^2 + sum over sections P z^2)
//
// Each step, exactly in exact arithmetic,
//
//   E+ - E = T ||u||^2 + 2 T y . u - D,
//   D = T sum_i [ (1 - g_i^2) o_i^2 + sum_k mu_ik (z_ik - (1 - b0_ik) x_ik)^2 ]
//       + T (1 - L s^2) ||x||^2 >= 0,
//
// x_ik the input of section k, x the vector entering the matrix. T ||u||^2 is the incident
// drive energy, the number the bridge's high-pass books (FdnTail::drive_energy, bit-exact).
// 2 T y . u is the drive's work against the field already in the lines: it averages to zero
// for a broadband drive and is reported on its own (FdnAudit::coupling). Both are outside
// work in a combined audit with the bridge: the bridge's cluster has already booked the
// elements' whole absorbed energy as dissipated (the network is one-way).
//
// Memory: the delay lines come from an Arena sized at init (max_total_delay samples); every
// other array is a fixed member. configure() designs the network (not on the audio thread,
// no allocation); step, process, process_audited, clear and energy never allocate.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

/// What the high-band tail needs from the board (ADR-0002 5.1, 5.7).
struct BoardHighBand {
  double modal_density_per_hz = 0.1318;  ///< asymptotic modal density n [1/Hz]: total delay n fs
  double loss_factor = 0.02;             ///< eta: decay rate pi eta f [1/s]
  double modal_cutoff_hz = 1500.0;       ///< f_N, the top of the board's modal bank
};

/// Parameters of one FdnTail. Zero means "derived from the board" where stated.
struct FdnTailParams {
  BoardHighBand board;
  double floor_hz = 0.0;        ///< every line passes at most its target at floor_hz, at every f; 0: f_N / 4
  double fit_lo_hz = 0.0;       ///< loss fit band, low edge; 0: 2 f_N / 3
  double fit_hi_hz = 16000.0;   ///< loss fit band, high edge; clamped to 0.35 fs
  double fit_tolerance = 0.05;  ///< max relative error of the per-pass attenuation in the band
  /// Loss sections per line. 0: the fewest meeting fit_tolerance, or, where two more in a
  /// row no longer help (or at kMaxSections), the best count found (fdn::choose_sections);
  /// fit_error() reports it.
  int sections = 0;
  double length_spread = 0.3;  ///< line lengths spread over n fs / L (1 +- spread), in [0, 0.9]
  /// The widest spread the lengths may take where length_spread has no set for n fs
  /// (fdn::line_lengths): the network then takes the smallest spread length_spread + k 0.01
  /// (k >= 1, the last capped at this value) that has one. In [0, 0.9]; at or below
  /// length_spread (0, the default) only length_spread is tried. FdnTail::length_spread()
  /// reports the spread used.
  double max_length_spread = 0.0;
  std::uint64_t seed = 1;  ///< line-length jitter and order, microphone tap signs
  bool lossless = false;   ///< unit loss filters (energy-conservation tests)
  /// Delay lines L: 16 or 32 (the Hadamard sizes the network takes). The bridge's network has
  /// one line per high-band element, 32 for 16 segments on two axes (ADR-0002 5.7).
  int lines = 16;
};

/// Energy terms over the steps of one process_audited call, added to the caller's totals [J].
/// E+ - E = input + coupling - dissipated, to rounding: eps of the sample type times gross,
/// plus eps of double times E (energy() sums every slot).
struct FdnAudit {
  double input = 0.0;       ///< T ||u||^2 per step: the incident drive energy
  double coupling = 0.0;    ///< 2 T y . u per step: the drive's work against the field in the lines
  double dissipated = 0.0;  ///< energy the loss filters absorbed (>= 0)
  double gross = 0.0;       ///< the scale rounding acts on
};

namespace fdn {

inline constexpr int kLines = 16;     ///< the default line count
inline constexpr int kMaxLines = 32;  ///< the most lines a network takes
inline constexpr int kMics = 2;

/// A line count the network takes: 16 or 32.
[[nodiscard]] constexpr bool valid_line_count(int lines) noexcept { return lines == 16 || lines == 32; }
inline constexpr int kMaxSections = 12;
inline constexpr int kMinMeanLength = 32;          ///< samples per line on average, at least
inline constexpr int kLengthSlack = 2;             ///< line_lengths' sum is the total to this many samples
inline constexpr double kMaxLengthSpread = 0.9;    ///< the widest spread line_lengths takes
inline constexpr double kLengthSpreadStep = 0.01;  ///< the grid FdnTailParams::max_length_spread widens on

/// One line's loss filter in the prewarped form the fit uses (W = tan(w/2)):
/// ln|H(w)| = ln gain - 1/2 sum_k [ln(1 + W^2 / alpha_k^2) - ln(1 + W^2 / beta_k^2)].
struct LossFit {
  double gain = 1.0;
  int sections = 0;
  double pole[kMaxSections] = {};  ///< alpha_k = tan(pi f_pole / fs), ascending
  double zero[kMaxSections] = {};  ///< beta_k > alpha_k (huge: a plain lowpass section)
  double max_rel_error = 0.0;      ///< over the fit band (dense grid), against the target; never NaN
};

/// Digital coefficients of the section with prewarped corners alpha < beta:
/// H(z) = (b0 + b1 z^-1) / (1 - p z^-1).
struct ShelfCoeffs {
  double b0 = 1.0, b1 = 0.0, p = 0.0;
};
ShelfCoeffs shelf_coeffs(double alpha, double beta) noexcept;

/// The section as FdnTail stores it in T, with a DC gain (b0 + b1) / (1 - p) of at most 1
/// in the stored numbers: p and q = 1 - p both exact (whichever lies in [0.5, 2] is rounded,
/// the other is its complement, exact by Sterbenz's lemma), b0 rounded to nearest, and
/// b1 = q - b0 rounded down. That difference is exact for b0 / 2 <= q <= 2 b0 (Sterbenz)
/// and for q < b0 / 2 (then p >= 0.5, so q is a multiple of 2^-24 in float, 2^-53 in
/// double, and b0 <= 1). q > 2 b0 takes a section close to a plain lowpass whose q the
/// rounding of p moves past 2 b0 (for the fit's beta <= e^20 alpha, only in float): then
/// q - b0 rounds where it crosses a power of two, and it must round down.
void store_shelf(const ShelfCoeffs& sc, float& b0, float& b1, float& p) noexcept;
void store_shelf(const ShelfCoeffs& sc, double& b0, double& b1, double& p) noexcept;

/// Line lengths: L = out.size() distinct primes (L 16 or 32) around total / L (1 +- spread,
/// jittered and ordered by the seed) whose sum is total to within kLengthSlack samples (an odd
/// total is missed by at least 1: an even number of odd primes has an even sum).
/// invalid_argument for another L, if total < L kMinMeanLength, spread outside
/// [0, kMaxLengthSpread] or the search finds no such set among the primes of
/// [max(17, 0.8 (1 - spread) mean), 1.2 (1 + spread) mean + 16], mean = total / L; ok is never
/// returned with a sum further off. (For L = 16, checked against an exhaustive search for
/// totals 512-20000, spreads 0-0.9 and seeds 1-4: it refuses only where no such set exists.
/// For L = 32 no spread has a set below a total of 2704: the 32 primes from 17 to 163 sum to
/// 2706.)
Status line_lengths(int total, double spread, std::uint64_t seed, std::span<int> out) noexcept;
/// The 16-line set.
inline Status line_lengths(int total, double spread, std::uint64_t seed, int (&out)[kLines]) noexcept {
  return line_lengths(total, spread, seed, std::span<int>(out));
}

/// The per-pass target ln|H| = -c max(w, w_floor) (w in radians per sample).
double loss_target(double c, double w_floor, double w) noexcept;

/// The fitted model's ln|H(w)|.
double loss_model(const LossFit& f, double w) noexcept;

/// Fit the gain and `sections` (pole, zero) pairs (1 <= sections <= kMaxSections) to
/// loss_target over [w_lo, w_hi] (0 < w_lo < w_hi < pi), minimizing the relative error of
/// ln|H| (projected Levenberg-Marquardt from four plain-lowpass starts, plus `warm`, a fit
/// with at most `sections` sections whose missing ones start transparent). The gain stays at
/// or below exp(-c w_floor), the target's level below w_floor, and every zero above its
/// pole, so |H| <= gain at every w: the filter is passive, and lossy everywhere for
/// w_floor > 0. The gain's lower bound, e^-50, gives way where the target's level lies below
/// it (c w_floor > 50): the gain is held at that level, and is 0 (max_rel_error infinite)
/// where exp(-c w_floor) underflows, w_floor = +inf included. Pole corners lie between
/// tan(w_lo / 2) / e^4 and 0.498 fs (alpha = e^5), held at the top for a band that starts
/// above it. Where no start's cost is finite (the squared relative residuals overflow for a
/// target near 0, a tiny c; they are NaN for an infinite one) the design is the first
/// start, clamped to these bounds, and max_rel_error shows the misfit (a point whose error
/// is NaN counts as infinite). invalid_argument on bad arguments.
Status fit_loss(double c, double w_floor, double w_lo, double w_hi, int sections, LossFit& out,
                const LossFit* warm = nullptr) noexcept;

/// The section count of a search (choose_sections) and its worst fit error.
struct SectionChoice {
  int sections = 0;
  double error = 0.0;
};

/// configure()'s search for the section count (FdnTailParams::sections = 0). fit(K) designs
/// every line with K sections and returns the worst fit error; keep() saves the design fitted
/// last. Counts are tried one at a time from k0 (clamped to [1, kMaxSections]) up, and the
/// first whose error meets `tolerance` is chosen. A count whose error is not 2% below the
/// best so far is a stall: one line's fit can stall for a count and recover at the next, so
/// the search ends only after two stalls in a row, or at kMaxSections, and then chooses the
/// best count (the first to reach the lowest error, to 2%). keep() runs whenever the count
/// just fitted becomes the best, and always for the first, whatever its error (an infinite
/// one included); a choice whose error misses the tolerance is the design keep() saved last.
template <class Fit, class Keep>
SectionChoice choose_sections(int k0, double tolerance, Fit&& fit, Keep&& keep) noexcept {
  k0 = k0 < 1 ? 1 : (k0 > kMaxSections ? kMaxSections : k0);
  SectionChoice best{k0, 0.0};
  int stalled = 0;
  for (int k = k0;; ++k) {
    const double err = fit(k);
    if (err <= tolerance) return {k, err};
    if (k == k0 || err < 0.98 * best.error) {
      best = {k, err};
      stalled = 0;
      keep();
    } else if (++stalled == 2) {
      return best;
    }
    if (k == kMaxSections) return best;
  }
}

/// Microphone tap j (0 or 1) of the default set for `lines` lines (16 or 32; taps[j][i] for
/// i < lines): s_i H(r_j, i) / sqrt(lines) with seeded signs s and two distinct Hadamard rows
/// r_0, r_1 (neither the all-ones row), so the two taps are orthogonal with unit norm. For 16
/// lines the set the 16-line overload gives.
void default_mic_taps(std::uint64_t seed, int lines, double (&taps)[kMics][kMaxLines]) noexcept;
/// The 16-line set.
void default_mic_taps(std::uint64_t seed, double (&taps)[kMics][kLines]) noexcept;

/// The feedback's scale s for L lines: 1/4 for 16; for 32 the largest value of T with
/// 32 s^2 <= 1 exactly (1/sqrt(32) rounded down where it rounds up), so the stored matrix
/// s H never gains energy.
template <class T>
[[nodiscard]] T hadamard_scale(int lines) noexcept {
  if (lines == 16) return T(0.25);
  T s = static_cast<T>(1.0 / std::sqrt(static_cast<double>(lines)));
  // lines s^2 - 1 as one rounding of the exact value, whose sign it keeps.
  const auto above = [lines](T x) {
    const auto xd = static_cast<double>(x);
    return std::fma(static_cast<double>(lines) * xd, xd, -1.0) > 0.0;
  };
  while (above(s)) s = std::nextafter(s, T(0));
  return s;
}

/// Fast Walsh-Hadamard transform of n (a power of two) values in place (unnormalized: H v with
/// entries +-1, Sylvester's order).
template <class T>
PM_ALWAYS_INLINE void fwht(T* v, int n) noexcept PM_NONBLOCKING {
  for (int h = 1; h < n; h <<= 1) {
    for (int i = 0; i < n; i += 2 * h) {
      for (int j = i; j < i + h; ++j) {
        const T a = v[j];
        const T b = v[j + h];
        v[j] = a + b;
        v[j + h] = a - b;
      }
    }
  }
}
/// The 16-point transform.
template <class T>
PM_ALWAYS_INLINE void fwht16(T* v) noexcept PM_NONBLOCKING {
  fwht(v, kLines);
}

}  // namespace fdn

template <class T>
class FdnTail {
 public:
  static constexpr int kLines = fdn::kLines;  ///< the default line count (FdnTailParams::lines)
  static constexpr int kMaxLines = fdn::kMaxLines;
  static constexpr int kMics = fdn::kMics;
  static constexpr int kMaxSections = fdn::kMaxSections;

  FdnTail() noexcept = default;
  FdnTail(const FdnTail&) = delete;
  FdnTail& operator=(const FdnTail&) = delete;

  static std::size_t required_bytes(int max_total_delay) noexcept {
    return max_total_delay > 0 ? Arena::bytes_for<T>(static_cast<std::size_t>(max_total_delay)) : 0;
  }

  /// A delay capacity that holds the network of a board with this modal density at fs_hz:
  /// n fs rounded up, plus 64 samples (the lengths miss n fs by at most fdn::kLengthSlack).
  static int capacity_for(double modal_density_per_hz, double fs_hz) noexcept {
    const double m = std::ceil(modal_density_per_hz * fs_hz);
    return m > 0.0 && m < 1e8 ? static_cast<int>(m) + 64 : 0;
  }

  /// Carve the delay store (max_total_delay samples) from the arena. Leaves the network
  /// unconfigured. invalid_argument for a non-positive capacity or sample rate.
  Status init(Arena& arena, int max_total_delay, double fs_hz) noexcept {
    initialized_ = false;
    configured_ = false;
    if (!(max_total_delay > 0) || !(fs_hz > 0.0) || !(fs_hz < 1e7)) return Status::invalid_argument;
    buf_ = arena.alloc<T>(static_cast<std::size_t>(max_total_delay));
    if (arena.failed() || buf_.empty()) {
      buf_ = {};
      return Status::out_of_memory;
    }
    capacity_ = max_total_delay;
    fs_ = fs_hz;
    dt_ = 1.0 / fs_hz;
    initialized_ = true;
    return Status::ok;
  }

  /// Design the network for p and clear its state: line lengths, loss filters, taps. Not
  /// for the audio thread (it fits the filters); allocates nothing. On failure the network
  /// is unconfigured and processes silence. out_of_memory if n fs exceeds the capacity;
  /// invalid_argument for a parameter out of range, no set of line lengths for n fs at the
  /// spreads p allows, or a parameter that leaves a line's fit refused once rounded
  /// (fdn::fit_loss: eta m_i / 2 or 2 pi fit_lo_hz / fs rounding to 0).
  Status configure(const FdnTailParams& p) noexcept;

  /// configure()'s refusals without an arena or the loss fit (plan time: it searches the line
  /// lengths, no allocation): invalid_argument where init(arena, capacity, fs_hz) or
  /// configure(p) refuses p, whatever the capacity; else ok, and a network initialized at
  /// fs_hz with capacity_for(n, fs_hz) samples or more configures p.
  static Status validate(const FdnTailParams& p, double fs_hz) noexcept;

  /// Zero every line and section state (energy 0). Bounded work, no allocation.
  void clear() noexcept PM_NONBLOCKING {
    if (!initialized_) return;
    for (T& s : buf_) s = T(0);
    for (int i = 0; i < kMaxLines; ++i) pos_[i] = 0;
    for (int k = 0; k < kMaxSections; ++k)
      for (int i = 0; i < kMaxLines; ++i) z_[k][i] = T(0);
  }

  /// One sample: u (lines() drives in sqrt(W), nullable for none), out (kMics, nullable).
  void step(const T* u, T* out) noexcept PM_NONBLOCKING {
    T m0 = T(0), m1 = T(0);
    if (configured_) {
      if (lines_ == fdn::kMaxLines)
        tick<false, fdn::kMaxLines>(u, m0, m1, nullptr);
      else
        tick<false, fdn::kLines>(u, m0, m1, nullptr);
    }
    if (out != nullptr) {
      out[0] = m0;
      out[1] = m1;
    }
  }

  /// `frames` samples. drive: frames x lines(), interleaved by frame (nullable for none);
  /// out0, out1: one value per frame each (nullable). Bit-identical to `frames` step() calls.
  void process(const T* drive, T* out0, T* out1, int frames) noexcept PM_NONBLOCKING {
    run<false>(drive, out0, out1, frames, nullptr);
  }

  /// process() plus the energy terms of these steps, added to `audit`.
  void process_audited(const T* drive, T* out0, T* out1, int frames,
                       FdnAudit& audit) noexcept PM_NONBLOCKING {
    run<true>(drive, out0, out1, frames, &audit);
  }

  /// T ||u||^2 for one frame of `lines` drives, summed in lane order in double as
  /// s = fmadd(u_i, u_i, s), then times T: the sum HighBandDrive::last_energy and ModalBank's
  /// element audit use, so the bridge's booked number and the network's FdnAudit::input agree
  /// to the bit.
  static double drive_energy(const T* u, int lines, double dt) noexcept PM_NONBLOCKING {
    double s = 0.0;
    for (int i = 0; i < lines; ++i) {
      const double v = static_cast<double>(u[i]);
      s = fmadd(v, v, s);
    }
    return dt * s;
  }
  /// For a 16-line frame.
  static double drive_energy(const T* u, double dt) noexcept PM_NONBLOCKING {
    return drive_energy(u, kLines, dt);
  }

  /// Stored energy [J]: T (sum of squares over every line slot + section storages).
  [[nodiscard]] double energy() const noexcept PM_NONBLOCKING {
    if (!configured_) return 0.0;
    double lines = 0.0;
    for (int n = 0; n < total_; ++n) {
      const double v = static_cast<double>(buf_[static_cast<std::size_t>(n)]);
      lines += v * v;
    }
    double sections = 0.0;
    for (int k = 0; k < sections_; ++k)
      for (int i = 0; i < lines_; ++i) {
        const double z = static_cast<double>(z_[k][i]);
        sections += store_[k][i] * z * z;
      }
    return dt_ * (lines + sections);
  }

  /// Replace microphone tap `mic` (lines() weights, applied to the line inputs w).
  void set_mic_taps(int mic, const double* taps) noexcept {
    if (mic < 0 || mic >= kMics || taps == nullptr) return;
    for (int i = 0; i < lines_; ++i) mic_[mic][i] = static_cast<T>(taps[i]);
  }
  /// The network's line count L (FdnTailParams::lines once configured).
  [[nodiscard]] int lines() const noexcept { return lines_; }
  /// The feedback's stored scale s (fdn::hadamard_scale) and the energy share 1 - L s^2 it
  /// loses per pass (0 for 16 lines), which the audit books as dissipation.
  [[nodiscard]] double feedback_scale() const noexcept { return static_cast<double>(scale_); }
  [[nodiscard]] double feedback_loss() const noexcept { return matrix_loss_; }
  [[nodiscard]] double mic_tap(int mic, int line) const noexcept {
    return static_cast<double>(mic_[mic][line]);
  }

  [[nodiscard]] bool initialized() const noexcept { return initialized_; }
  [[nodiscard]] bool configured() const noexcept { return configured_; }
  [[nodiscard]] double fs() const noexcept { return fs_; }
  [[nodiscard]] int capacity() const noexcept { return capacity_; }
  [[nodiscard]] int total_delay() const noexcept { return total_; }
  [[nodiscard]] int line_length(int i) const noexcept { return len_[i]; }
  /// The spread the line lengths use: params().length_spread, or the wider one
  /// max_length_spread let configure() take (0 unconfigured).
  [[nodiscard]] double length_spread() const noexcept { return configured_ ? spread_ : 0.0; }
  [[nodiscard]] int sections() const noexcept { return sections_; }
  /// Realized modal density sum m_i / fs [1/Hz] (the loss filters add a little group delay).
  [[nodiscard]] double modal_density_per_hz() const noexcept { return static_cast<double>(total_) / fs_; }
  /// Largest relative error of the fitted per-pass attenuation over the fit band (design).
  /// Infinite where a line's floor target underflows to 0 (eta near 1, a floor near Nyquist).
  /// Far above 1 for an eta too small for any section to follow (the most transparent loses
  /// about 1e-5 neper per pass at 16 kHz): 4.2e4 at eta 1e-12 and 2.3e193 at 1e-200 for the
  /// stand-in at 48 kHz, whose lines still pass at most their floor targets.
  [[nodiscard]] double fit_error() const noexcept { return fit_error_; }
  [[nodiscard]] const FdnTailParams& params() const noexcept { return params_; }

  /// Realized per-pass gain |H_i(e^{jw})| of line i at f_hz, from the stored coefficients.
  [[nodiscard]] double line_gain(int i, double f_hz) const noexcept;
  /// The target per-pass gain exp(-pi eta max(f, floor) m_i / fs) of line i. Below floor_hz
  /// a cap: line_gain(i, f) <= target_gain(i, 0) at every f.
  [[nodiscard]] double target_gain(int i, double f_hz) const noexcept;
  /// Target T60 [s] at f_hz: 3 ln 10 / (pi eta max(f, floor)); below floor_hz the longest.
  [[nodiscard]] double target_t60(double f_hz) const noexcept;

 private:
  template <bool kAudit>
  void run(const T* drive, T* out0, T* out1, int frames, FdnAudit* au) noexcept PM_NONBLOCKING {
    if (lines_ == fdn::kMaxLines)
      run_lines<kAudit, fdn::kMaxLines>(drive, out0, out1, frames, au);
    else
      run_lines<kAudit, fdn::kLines>(drive, out0, out1, frames, au);
  }

  template <bool kAudit, int L>
  void run_lines(const T* drive, T* out0, T* out1, int frames, FdnAudit* au) noexcept PM_NONBLOCKING {
    for (int n = 0; n < frames; ++n) {
      T m0 = T(0), m1 = T(0);
      if (configured_)
        tick<kAudit, L>(drive != nullptr ? drive + static_cast<std::ptrdiff_t>(n) * L : nullptr, m0, m1, au);
      if (out0 != nullptr) out0[n] = m0;
      if (out1 != nullptr) out1[n] = m1;
    }
  }

  template <bool kAudit, int L>
  PM_ALWAYS_INLINE void tick(const T* PM_RESTRICT u, T& m0, T& m1, FdnAudit* au) noexcept PM_NONBLOCKING {
    alignas(kCacheLine) T x[L];
    T* PM_RESTRICT buf = buf_.data();
    for (int i = 0; i < L; ++i) x[i] = buf[off_[i] + pos_[i]];

    double diss = 0.0, gross = 0.0;
    if constexpr (kAudit) {
      for (int i = 0; i < L; ++i) {
        const double o = static_cast<double>(x[i]);
        const double g = static_cast<double>(gain_[i]);
        diss += (1.0 - g * g) * (o * o);
        gross += o * o;
      }
    }
    for (int i = 0; i < L; ++i) x[i] *= gain_[i];
    for (int k = 0; k < sections_; ++k) {
      if constexpr (kAudit) {
        for (int i = 0; i < L; ++i) {
          const double xi = static_cast<double>(x[i]);
          const double zi = static_cast<double>(z_[k][i]);
          const double d = zi - dc_[k][i] * xi;
          diss += mu_[k][i] * (d * d);
          gross += xi * xi + store_[k][i] * zi * zi;
        }
      }
      for (int i = 0; i < L; ++i) {
        const T y = fmadd(b0_[k][i], x[i], z_[k][i]);
        z_[k][i] = fmadd(p_[k][i], y, b1_[k][i] * x[i]);
        x[i] = y;
      }
      if constexpr (kAudit) {
        for (int i = 0; i < L; ++i) {
          const double zi = static_cast<double>(z_[k][i]);
          gross += store_[k][i] * zi * zi;
        }
      }
    }

    if constexpr (kAudit) {
      if (matrix_loss_ > 0.0) {  // the stored scale's shortfall from 1/sqrt(L)
        double x2 = 0.0;
        for (int i = 0; i < L; ++i) {
          const double xi = static_cast<double>(x[i]);
          x2 += xi * xi;
        }
        diss += matrix_loss_ * x2;
      }
    }
    fdn::fwht(x, L);
    const T s = scale_;
    for (int i = 0; i < L; ++i) x[i] *= s;

    if constexpr (kAudit) {
      double in = 0.0, coup = 0.0;
      if (u != nullptr) {
        in = drive_energy(u, L, dt_);
        for (int i = 0; i < L; ++i) {
          const double ui = static_cast<double>(u[i]);
          const double yi = static_cast<double>(x[i]);
          coup += yi * ui;
          gross += std::fabs(yi * ui);
        }
      }
      au->input += in;
      au->coupling += 2.0 * dt_ * coup;
      au->dissipated += dt_ * diss;
      au->gross += dt_ * gross + in;
    }

    if (u != nullptr)
      for (int i = 0; i < L; ++i) x[i] += u[i];
    for (int i = 0; i < L; ++i) buf[off_[i] + pos_[i]] = x[i];
    for (int i = 0; i < L; ++i) pos_[i] = pos_[i] + 1 == len_[i] ? 0 : pos_[i] + 1;

    // Taps in four interleaved partial sums (short dependency chains), then a fixed tree.
    T a0[4] = {T(0), T(0), T(0), T(0)}, a1[4] = {T(0), T(0), T(0), T(0)};
    for (int i = 0; i < L; i += 4)
      for (int j = 0; j < 4; ++j) {
        a0[j] = fmadd(mic_[0][i + j], x[i + j], a0[j]);
        a1[j] = fmadd(mic_[1][i + j], x[i + j], a1[j]);
      }
    m0 = (a0[0] + a0[1]) + (a0[2] + a0[3]);
    m1 = (a1[0] + a1[1]) + (a1[2] + a1[3]);

    if constexpr (kAudit) {
      double w2 = 0.0;
      for (int i = 0; i < L; ++i) {
        const double wi = static_cast<double>(x[i]);
        w2 += wi * wi;
      }
      au->gross += dt_ * w2;
    }
  }

  std::span<T> buf_;
  int capacity_ = 0;
  int total_ = 0;
  int sections_ = 0;
  int lines_ = fdn::kLines;
  double fs_ = 0.0;
  double dt_ = 0.0;
  double fit_error_ = 0.0;
  bool initialized_ = false;
  bool configured_ = false;
  FdnTailParams params_{};
  double floor_hz_ = 0.0;
  double spread_ = 0.0;       ///< the spread the line lengths use
  double eta_ = 0.0;          ///< loss factor the filters realize (0 when lossless)
  T scale_ = T(0.25);         ///< the feedback's s (fdn::hadamard_scale)
  double matrix_loss_ = 0.0;  ///< 1 - L s^2 >= 0, exact for float s (0 for 16 lines)

  alignas(kCacheLine) int len_[kMaxLines] = {};
  alignas(kCacheLine) int off_[kMaxLines] = {};
  alignas(kCacheLine) int pos_[kMaxLines] = {};
  alignas(kCacheLine) T gain_[kMaxLines] = {};
  alignas(kCacheLine) T b0_[kMaxSections][kMaxLines] = {};
  alignas(kCacheLine) T b1_[kMaxSections][kMaxLines] = {};
  alignas(kCacheLine) T p_[kMaxSections][kMaxLines] = {};
  alignas(kCacheLine) T z_[kMaxSections][kMaxLines] = {};
  alignas(kCacheLine) T mic_[kMics][kMaxLines] = {};
  // From the stored coefficients, in double: the section's storage weight P, its
  // dissipation weight mu and the DC state ratio 1 - b0 (energy and audit only).
  double store_[kMaxSections][kMaxLines] = {};
  double mu_[kMaxSections][kMaxLines] = {};
  double dc_[kMaxSections][kMaxLines] = {};
};

// The drive's high-pass at f_N (ADR-0002 5.5, Q6(e)) is the bridge's HighBandDrive
// (assemblies/fdn_drive.hpp): one fourth-order Butterworth per element channel, whose output
// this network takes as its drive. There is no second high-pass on the network's side.

// No `extern template` declarations here: with them, clang emits these classes' inline
// members as available_externally in every including file, EliminateAvailableExternally turns
// them into declarations that keep the sanitize_realtime attribute, and LLVM 20's
// RealtimeSanitizerPass then crashes on a declaration (CI's rtsan jobs, clang-20, since
// efb37e1). fdn_tail.cpp still instantiates FdnTail for float and double.

}  // namespace pm
