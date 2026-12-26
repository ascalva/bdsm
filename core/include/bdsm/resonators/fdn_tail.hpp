#pragma once
// -- Resonators / FdnTail: a soundboard's high band as a feedback delay network -----------------------------
// OBJECT:    one feedback delay network (FDN) standing for a soundboard's diffuse vibration above its
//            modal bank (above f_N, where the board's modes overlap): L = 16 or 32 delay lines of
//            distinct prime lengths summing to the board's n fs, an orthogonal Hadamard feedback, a
//            loss filter per line fitted to the board's decay, one drive per line and two microphone
//            taps. Its samples are in sqrt(W): a stored sample b holds the energy T b^2.
// INVARIANT: one-way: nothing it computes reaches its drive; every line passes at most its floor
//            target exp(-pi eta floor_hz m_i / fs) at every frequency, from the stored coefficients
//            (exactly at DC; the tests read line_gain to 1e-12 elsewhere, its own rounding), and the
//            stored feedback s H never gains energy (L s^2 <= 1 exactly), so undriven it never
//            gains energy, and with eta > 0 it loses energy at every frequency, DC included; the
//            stored energy balances every step, E+ - E = T ||u||^2 + 2 T y . u - D with D >= 0 (in
//            exact arithmetic; in floating point to rounding, 64 rounding units per step in the
//            tests); FdnAudit::input is drive_energy to the bit; the outputs depend neither on the
//            block size nor on the audit, bit for bit; the per-sample functions never allocate, lock
//            or call the system (BDSM_NONBLOCKING), and configure() allocates nothing either.
// ENFORCED:  structural (the drive is read through a const pointer, and the network holds no pointer
//            to anything but its own delay store; that store is one span carved at init, every other
//            array a fixed member); test: test_fdn_tail.cpp's "FdnTail loss filters: no line
//            passes more than the floor's target at any frequency", "FdnTail stored loss sections pass
//            at most 1 at DC: b1 = 1 - p - b0 is rounded down", "FdnTail 32 lines: distinct primes
//            summing to n fs, refused counts, the scale", "FdnTail energy balance per step: input,
//            coupling, dissipation", "FdnTail input energy equals the high-passed drive's energy,
//            bit-exact", "FdnTail output is independent of the block size", and the cases named below
//            where each rule is; test_realtime.cpp's "T5 no allocation in the high-band FDN and its
//            drive high-pass" (configure() under the hook too); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it (clang 20+); and at
//            run time CI's rtsan job (RealtimeSanitizer).
// SEE:       ADR-0002 5.5 and 5.7 (the design), 8.3's gap B21 and 9.3 item 4 (its scope and tests);
//            ADR-0004 8 and 9 (the full modal board replaces it on the board's path); fdn_tail.cpp
//            (the design functions); fdn_drive.hpp (the drive and its high-pass); high_band_tail.hpp
//            (the bridge's sink and the mics' level rule).
//
// Above about 1.5 kHz a soundboard's modes crowd together: each mode's bandwidth exceeds the spacing
// to the next, and the board's response is a diffuse field, described by two numbers: its modal
// density n, in modes per Hz, and its loss factor eta, by which a field at frequency f decays as
// exp(-sigma t), sigma = pi eta f. The board's modal bank stops at that frequency, f_N (1.5 kHz on the
// stand-in), and this network carries the band above it as a statistical stand-in: it has the board's
// modal density and decay, not its mode shapes. The bridge's high-band elements, one-port modes of the
// board bank that absorb the power the missing modes would take (ADR-0002 5.1-5.5), drive it with
// what they absorb above f_N, and two virtual microphones hear it. Nothing flows back into the bridge:
// the elements' resistance already is the diffuse field's reaction there (ADR-0002 5.5).
//
// Status (decided 2026-12-06; ADR-0004 8 and 9). The board's full modal set up to 0.45 fs replaces the
// high-band elements and this network as the board's high band, for accuracy: they leave the board's
// path when the modal path lands, and their code stays only as a test reference until that path
// passes its tests. FdnTail itself stays in the core as it is; whether the closed lid wants a
// statistical late field is a question for the air ADR.
//
// The model (ADR-0002 5.7). L delay lines, line i m_i samples long, are joined through a lossless
// mixing matrix. A network whose lines hold M = sum_i m_i samples has M resonances (poles) spread
// around the unit circle, a modal density of M / fs per Hz, so with
//
//   sum_i m_i = n fs   (to 2 samples)
//
// the network has the board's modal density, whatever L. Each line's loss filter H_i sets the decay,
// by Jot's rule: if a line of length m attenuates by exp(-sigma m / fs) at f, every closed loop through
// the lines, of total length M', attenuates by exp(-sigma M' / fs), so every pole near f sits at
// radius exp(-sigma / fs), decaying at sigma. For the field's sigma(f) = pi eta f that is, per pass,
//
//   ln|H_i(w)| = -c_i w,        c_i = eta m_i / 2,
//
// and a T60 (the time to decay by 60 dB) of 3 ln 10 / (pi eta f): ADR-0002's 2.2 / (eta f), 73 ms at
// 1.5 kHz and 28 ms at 4 kHz with eta = 0.02.
//
//   n        the board's asymptotic modal density [1/Hz] (BoardHighBand::modal_density_per_hz)
//   eta      its loss factor (dimensionless; BoardHighBand::loss_factor)
//   f_N      the top of its modal bank [Hz] (BoardHighBand::modal_cutoff_hz)
//   fs, T    the sample rate [Hz] and the step T = 1/fs [s]
//   L        the line count, 16 or 32 (FdnTailParams::lines); i < L names a line
//   m_i      line i's length [samples], a prime (line_length(i))
//   w        a frequency in radians per sample, 2 pi f / fs, in [0, pi]; W = tan(w/2) its prewarped
//            form, the loss fit's coordinate
//   c_i      line i's loss per radian per sample, eta m_i / 2 (dimensionless)
//   u_i      line i's drive [sqrt(W)]: u_i^2 is the power it carries
//
// One sample (tick, in the code's names). The lines share one store, buf: line i holds its m_i
// samples from buf[off_i] on, and pos_i is the slot it reads and then writes this sample, so a value
// written now is read again m_i samples later. x is a working vector of L values:
//
//   step   code                                               the math
//   1      x_i = buf[off_i + pos_i]                           o_i, line i's output (its oldest sample)
//   2      x_i = gain_i x_i; for each section k < K:          the loss filter: the gain g_i <= 1,
//            y = fmadd(b0, x_i, z); z = fmadd(p, y, b1 x_i);  then K first-order sections in
//            x_i = y                                          transposed direct form II
//   3      fdn::fwht(x, L); x_i = scale_ x_i                  y = s H x, the feedback
//   4      x_i = x_i + u_i                                    w = y + u, the line inputs
//   5      buf[off_i + pos_i] = x_i; pos_i + 1, 0 at m_i      w_i into line i, where o_i was
//   6      mic_j = sum_i mic_[j][i] x_i                       the two outputs, c_j . w [sqrt(W)]
//
// H is the L x L Sylvester Hadamard matrix (entries +-1, H H^T = L I) and s = scale_ its scale. The
// taps read the line inputs w, so each output carries the current drive as well as the field
// (ADR-0004 4.4). (w names these inputs here and a frequency elsewhere, as in the code.)
//
// Life cycle. One thread at a time calls a network: it has no synchronization.
//
//   when          function                         does
//   plan time     required_bytes, capacity_for     sizes the delay store
//                 init(arena, capacity, fs)        carves the store; the network is silent
//                 validate(p, fs)                  configure's refusals, with no store and no fit
//                 configure(p)                     the design: lengths, loss filters, taps; clears
//   per sample    step, process, process_audited   one tick per frame (the thread that steps the key, or
//                                                  the participant that runs its trailing output unit)
//   any time      clear, energy, the queries       clear and energy are real-time safe
//
// configure() is not for the audio thread: it fits the loss filters (BM_FdnConfigure: about 14 ms at
// 48 kHz on the M2 Pro, PROGRESS.md), but it allocates nothing. A failed configure() leaves the
// network unconfigured, and an unconfigured network outputs zeros.
//
// Delay lines (fdn::line_lengths). The lengths are L distinct primes spread over n fs / L
// (1 +- length_spread), jittered and ordered by the seed, whose sum is round(n fs) to 2 samples.
// Distinct primes share no factor: were every length a multiple of some d > 1, so would every loop
// be, and the lossless network's response would repeat every fs / d in frequency. The spread keeps
// the lines' first echoes apart in time. Where length_spread has no such set,
// max_length_spread lets the network take the smallest wider spread on a 0.01 grid that has one
// (length_spread() reports it); a board whose n fs no allowed spread reaches is refused
// (invalid_argument). For 32 lines no spread reaches a total below 2704 samples: the 32 primes from
// 17 up sum to 2706.
//
// Feedback (fdn::fwht, fdn::hadamard_scale). s H with s = 1/sqrt(L) is orthogonal: it keeps the energy
// of what it mixes, so the loss filters alone set the decay (Jot's rule asks for a lossless feedback),
// and it sends every line into every other with equal weight, the fullest mixing. The fast
// Walsh-Hadamard transform applies H in L log2 L additions and no multiplication. s is 1/4 exactly
// for 16 lines; 1/sqrt(32) has no exact value, so for 32 the stored s is the largest T with
// 32 s^2 <= 1 exactly, and the stored matrix never gains energy; the share 1 - L s^2 it loses per
// pass (3.4e-8 in float, below 2e-16 in double) is booked as dissipation.
//
// Drive. Each line takes one drive, added to its input (step 4): an isometric injection (the identity
// from drives to lines), so the drives' power arrives whole, whatever L. The bridge has two high-band
// elements per segment (32 for 16 segments on two axes, both axes driving the same board modes
// above f_N), each on its own line, so its network has L = 32 (high_band_tail.hpp); 16 is the
// standalone default. The bridge sends each element's u = sqrt(R) vbar (R its resistance [kg/s], vbar
// its step-mean velocity [m/s]) high-passed at f_N (HighBandDrive, fdn_drive.hpp), so u^2 is about the
// power the element absorbs above f_N.
//
// Loss filters (fdn::fit_loss, fdn::choose_sections). Line i's filter is a gain g_i <= 1 and K
// first-order shelving sections, fitted to the target -c_i w in log magnitude, by relative error,
// over the fit band [fit_lo_hz, fit_hi_hz] (by default 2 f_N / 3 to 16 kHz, at most 0.35 fs). A
// relative error e in ln|H| makes the T60 there about 1 / (1 + e) times the target's, so
// fit_tolerance (5%) bounds the band's T60 error. K is the fewest sections that meet it (or, where
// none does, the best count found), the same for every line, so that one loop runs every line's
// section k.
//
// Floor. Below the band nothing is fitted; floor_hz (default f_N / 4) bounds the loss from below
// instead. The target is held at the floor's level below it, -c_i max(w, w_floor), and g_i is at most
// exp(-c_i w_floor) while every section passes at most 1, so line i passes at most that at every
// frequency, stored coefficients included: by Jot's rule the field decays at least at
// sigma(floor_hz) at every frequency, DC included (a T60 of 293 ms on the default board: 375 Hz,
// eta 0.02; "FdnTail: a DC load decays even with one loss section"). The default f_N / 4 lets the
// fit bend down to the band's slope. The model's attenuation is concave in tan^2(w/2), so with its
// gain at most the floor's level it can meet the target's value and slope at w only where
// w - sin(w) / 2 >= w_floor, from about 2 w_floor up: f_N / 2, below the band's 2 f_N / 3. A floor
// at f_N / 2 leaves the band's low edge 9-10% too lossy for any K from 5 to 12 (test_fdn_tail.cpp,
// "FdnTail fit_loss matches the reference fits").
//
// A section (fdn::shelf_coeffs) is the bilinear image of the shelf (1 + S/beta) / (1 + S/alpha),
// beta > alpha, its corners prewarped (alpha = tan(pi f_pole / fs); on the unit circle S = j W), in
// transposed direct form II:
//
//   y = b0 x + z,      z+ = b1 x + p y,      p = (1 - alpha) / (1 + alpha),      b0 + b1 = 1 - p,
//
// so |H|^2 = (1 + W^2 / beta^2) / (1 + W^2 / alpha^2): 1 at DC, falling to (alpha / beta)^2 at
// Nyquist; beta -> infinity gives the plain bilinear lowpass (a zero at Nyquist).
//
// Why a section's energy is exact. With DC gain 1 a section is passive with the storage P z^2,
// P = 1 / ((1 - b0)(1 - p)): per step, in exact arithmetic,
//
//   x^2 - y^2 = P (z+^2 - z^2) + mu (z - (1 - b0) x)^2,        mu = (p + b0) / (1 - b0) > 0:
//
// what goes in minus what comes out is the change of what it stores plus a dissipation >= 0. The
// dissipation form vanishes on the DC steady state (z = (1 - b0) x there), which fixes P; in the
// corners mu = (beta + alpha) / (beta - alpha), and the plain lowpass has P = 2 / (1 - p^2), mu = 1.
// Stored in T, p and q = 1 - p are both exact and b1 is q - b0 rounded down (fdn::store_shelf): the
// stored DC gain (b0 + b1) / q is 1 or just below, never above. configure() computes P, mu and
// 1 - b0 in double from the stored b0 and p, for energy() and the audit.
//
// Why the sections keep a filter memory z, where modes keep (q, v). A section is a loss filter, not a
// mode: nothing sets its state or retunes it while it rings (configure() clears the network), and the
// one question asked of it, its stored energy, is P z^2, exact per step.
//
// Energy and the audit (FdnAudit). With b the lines' stored samples, the stored energy is
//
//   E = T (sum over the lines' stored samples of b^2 + sum over the sections of P z^2)   [J].
//
// Of the stored samples a step changes only the L it reads: they held o and now hold w = y + u, where
// ||w||^2 = ||y||^2 + 2 y . u + ||u||^2. With ||s H x||^2 = L s^2 ||x||^2 and the sections' identity
// summed down each line, per step, in exact arithmetic,
//
//   E+ - E = T ||u||^2 + 2 T y . u - D,
//   D = T sum_i [ (1 - g_i^2) o_i^2 + sum_k mu_ik (z_ik - (1 - b0_ik) x_ik)^2 ] + T (1 - L s^2) ||x||^2,
//
// with x_ik the input of section k of line i and x the vector entering the matrix; D >= 0 term by
// term. T ||u||^2 is the incident drive energy, the number the bridge books (drive_energy, to the
// bit). 2 T y . u is the drive's work against the field already in the lines: zero on average for a
// broadband drive, not for a tonal one, and reported on its own (FdnAudit::coupling). In a combined
// audit with the bridge both are outside work, because the bridge's cluster has already booked the
// elements' whole absorbed energy as dissipated (BridgeKey::process<true>). process_audited books
// the three terms in double beside the step, with gross, the scale their rounding follows; the tests
// close every step to 64 rounding units (eps of T times gross, plus eps of double times E).
//
// Calibration. To the board: the total delay n fs gives the network the board's modal density, the
// loss filters its decay at eta, and the drive is what its missing modes would absorb. To the mics:
// the default taps are orthogonal and of unit norm (fdn::default_mic_taps), so in a steady diffuse
// state a tap's mean square is E / n_net, n_net = total_delay() / fs (modal_density_per_hz()); the
// level rule (high_band_mic_gain, high_band_tail.hpp) scales each tap so that a joule in the network
// sounds at f_N like a joule in the board's top modes.
//
// Why the per-sample loop is a template on L (run, run_lines, tick). With L a compile-time constant
// every loop over the lines has a known trip count, which lets the compiler unroll and vectorize it;
// run() picks 16 or 32 once per call, not per sample.
//
// Why four partial sums in the taps (tick, step 6). Four independent accumulators let four
// multiply-adds run at once instead of one chain of L; their order, and the tree that joins them, are
// written in the source, so no compiler reorders them.
//
// Not here: the drive's high-pass at f_N (HighBandDrive, fdn_drive.hpp: one fourth-order Butterworth
// per element, the only high-pass on the path, ADR-0002 question 6 (e); the network takes its output
// as its drive, with no high-pass of its own); the elements and their drives (ModalBank's one-port
// elements; bridge.hpp, TwoAxisBridge::drive_fdn); the bridge's sink and the mics' level rule
// (high_band_tail.hpp: HighBandTail, high_band_mic_gain); the combined audit (bridge_key.hpp,
// BridgeKey::process); the bridge's parameters (bridge_key_fdn_defaults); the design functions'
// bodies (fdn_tail.cpp).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm {

// ===========================================================================================================
// The board and the parameters: what configure() takes
// ===========================================================================================================

/// The board as the high band sees it (ADR-0002 5.1, 5.7): three numbers. The defaults are ADR-0002
/// 5.1's draft stand-in (6326 samples of delay at 48 kHz, as 5.7 sizes it); a BridgeKey passes its own
/// board's (BridgeKey::network_params). configure() refuses each outside the range given.
struct BoardHighBand {
  double modal_density_per_hz = 0.1318;  ///< n [1/Hz], > 0 and finite: the total delay is n fs
  double loss_factor = 0.02;             ///< eta, in [0, 1]: decay rate pi eta f [1/s]; 0 is lossless
  double modal_cutoff_hz = 1500.0;       ///< f_N [Hz], in (0, fs/2): the top of the board's modal bank
};

/// The design parameters of one FdnTail, which configure() takes and validate() checks. Zero means
/// "derived from the board" where stated. configure() refuses (invalid_argument) a board out of range
/// (BoardHighBand), a floor at or above fs / 2, a fit band empty once derived and clamped, a
/// fit_tolerance not above 0, sections outside [0, kMaxSections], a line count other than 16 or 32, a
/// spread outside [0, 0.9], an n fs short of 32 samples per line, and values that leave a line's fit
/// refused once rounded (FdnTail::configure). A NaN fails every bound; in floor_hz and fit_lo_hz it
/// means the default. The bridge's defaults are bridge_key_fdn_defaults() (bridge_key.hpp): 32 lines,
/// spread 0.5, widening to 0.9.
struct FdnTailParams {
  /// The board the network stands for: n, eta and f_N.
  BoardHighBand board;
  /// The floor [Hz] (the overview's "Floor"): every line passes at most its target at floor_hz, at
  /// every frequency. 0 or below (or NaN): f_N / 4. It must lie below fs / 2.
  double floor_hz = 0.0;
  double fit_lo_hz = 0.0;       ///< loss fit band, low edge [Hz]; 0 or below (or NaN): 2 f_N / 3
  double fit_hi_hz = 16000.0;   ///< loss fit band, high edge [Hz]; clamped to 0.35 fs
  double fit_tolerance = 0.05;  ///< max relative error of the per-pass attenuation in the band (> 0)
  /// Loss sections per line. 0: the fewest meeting fit_tolerance, or, where two more in a
  /// row no longer help (or at kMaxSections), the best count found (fdn::choose_sections);
  /// fit_error() reports it. 1 to kMaxSections: that count, whatever its error.
  int sections = 0;
  double length_spread = 0.3;  ///< line lengths spread over n fs / L (1 +- spread), in [0, 0.9]
  /// The widest spread the lengths may take where length_spread has no set for n fs
  /// (fdn::line_lengths): the network then takes the smallest spread length_spread + k 0.01
  /// (k >= 1, the last capped at this value) that has one. In [0, 0.9]; at or below
  /// length_spread (0, the default) only length_spread is tried. FdnTail::length_spread()
  /// reports the spread used.
  double max_length_spread = 0.0;
  /// Seeds the line lengths' jitter and order, and the taps' rows and signs (default_mic_taps).
  std::uint64_t seed = 1;
  bool lossless = false;  ///< unit gains and no sections (energy-conservation tests); eta 0 does the same
  /// Delay lines L: 16 or 32 (the Hadamard sizes the network takes). The bridge's network has
  /// one line per high-band element, 32 for 16 segments on two axes (ADR-0002 5.7).
  int lines = 16;
};

// ===========================================================================================================
// The audit of a block
// ===========================================================================================================

/// The energy terms of the steps of one process_audited call, added to the caller's totals [J], in
/// double. With E the stored energy (energy()) before and E+ after,
///
///   E+ - E = input + coupling - dissipated
///
/// holds to rounding: eps of the sample type times gross, plus eps of double times E (energy() sums
/// every stored sample). The tests allow 64 such units per step ("FdnTail energy balance per step:
/// input, coupling, dissipation"; "FdnTail 32 lines: lossless energy and the per-step balance").
struct FdnAudit {
  double input = 0.0;       ///< T ||u||^2 per step: the incident drive energy (drive_energy's sums)
  double coupling = 0.0;    ///< 2 T y . u per step: the drive's work against the field in the lines
  double dissipated = 0.0;  ///< D per step: what the loss filters and the matrix's shortfall took (>= 0)
  /// The scale rounding acts on: T times the squares a step forms (each line's output o_i^2, each
  /// section's input x^2 and storage P z^2 before and after, the line inputs ||w||^2) and the
  /// |y_i u_i|, plus the input.
  double gross = 0.0;
};

// ===========================================================================================================
// fdn: the design functions (plan time) and the feedback transform
// ===========================================================================================================
// Free functions, so that each is tested on its own (test_fdn_tail.cpp). FdnTail::configure() calls
// the design functions, whose bodies are in fdn_tail.cpp; the per-sample tick calls fwht. None of
// them allocates, and fwht alone runs on the audio path.

namespace fdn {

inline constexpr int kLines = 16;     ///< the default line count
inline constexpr int kMaxLines = 32;  ///< the most lines a network takes
inline constexpr int kMics = 2;       ///< microphone taps per network

/// A line count the network takes: 16 or 32, the Sylvester Hadamard sizes it is built for (the fixed
/// arrays hold kMaxLines; the taps' sums take four lines at a time).
[[nodiscard]] constexpr bool valid_line_count(int lines) noexcept { return lines == 16 || lines == 32; }
inline constexpr int kMaxSections = 12;            ///< loss sections per line, at most (the arrays' size)
inline constexpr int kMinMeanLength = 32;          ///< samples per line on average, at least
inline constexpr int kLengthSlack = 2;             ///< line_lengths' sum is the total to this many samples
inline constexpr double kMaxLengthSpread = 0.9;    ///< the widest spread line_lengths takes
inline constexpr double kLengthSpreadStep = 0.01;  ///< the grid FdnTailParams::max_length_spread widens on
inline constexpr double kMaxRateHz = 1e7;          ///< a sampling rate lies below this; chosen

// -- The loss filters: one section, the stored form, the fit ------------------------------------------------

/// One line's loss filter in the prewarped form the fit uses (W = tan(w/2)):
/// ln|H(w)| = ln gain - 1/2 sum_k [ln(1 + W^2 / alpha_k^2) - ln(1 + W^2 / beta_k^2)].
/// Every zero lies above its pole, so each section passes at most 1 and |H| <= gain at every w.
struct LossFit {
  double gain = 1.0;               ///< the broadband gain, at most exp(-c w_floor) (fit_loss)
  int sections = 0;                ///< K, the sections in use
  double pole[kMaxSections] = {};  ///< alpha_k = tan(pi f_pole / fs), ascending
  double zero[kMaxSections] = {};  ///< beta_k > alpha_k (huge: a plain lowpass section)
  double max_rel_error = 0.0;      ///< over the fit band (dense grid), against the target; never NaN
};

/// Digital coefficients of the section with prewarped corners alpha < beta:
/// H(z) = (b0 + b1 z^-1) / (1 - p z^-1). The defaults are the identity.
struct ShelfCoeffs {
  double b0 = 1.0, b1 = 0.0, p = 0.0;  ///< the numerator b0, b1 and the pole p
};
/// The section with prewarped corners alpha < beta (pole and zero, each tan(pi f / fs)), the bilinear
/// image of (1 + S/beta) / (1 + S/alpha), in double: b0 = k (1 + 1/beta), b1 = k (1 - 1/beta),
/// p = (1 - alpha) / (1 + alpha), with k = alpha / (1 + alpha). Its DC gain (b0 + b1) / (1 - p) is 1
/// in exact arithmetic, and |H| = alpha / beta at Nyquist.
ShelfCoeffs shelf_coeffs(double alpha, double beta) noexcept;

/// The section as FdnTail stores it in T, with a DC gain (b0 + b1) / (1 - p) of at most 1
/// in the stored numbers: p and q = 1 - p both exact (whichever lies in [0.5, 2] is rounded,
/// the other is its complement, exact by Sterbenz's lemma: x - y is exact for y / 2 <= x <= 2 y),
/// b0 rounded to nearest, and b1 = q - b0 rounded down, so that b0 + b1 <= q exactly.
///
/// That difference is exact for b0 / 2 <= q <= 2 b0 (Sterbenz) and for q < b0 / 2 (then p >= 0.5,
/// so q is a multiple of 2^-24 in float, 2^-53 in double, and b0 <= 1). In exact arithmetic
/// q / b0 = 2 beta / (beta + 1) < 2; q > 2 b0 takes a section close to a plain lowpass whose q the
/// rounding of p moves past 2 b0 (for the fit's beta <= e^20 alpha, only in float): then q - b0
/// rounds where it crosses a power of two, and it must round down. Test: "FdnTail stored loss
/// sections pass at most 1 at DC: b1 = 1 - p - b0 is rounded down".
void store_shelf(const ShelfCoeffs& sc, float& b0, float& b1, float& p) noexcept;
/// The same in double.
void store_shelf(const ShelfCoeffs& sc, double& b0, double& b1, double& p) noexcept;

// -- The line lengths ---------------------------------------------------------------------------------------

/// Line lengths for a total delay of `total` samples: L = out.size() distinct primes (L 16 or 32)
/// around total / L (1 +- spread, jittered and ordered by the seed) whose sum is total to within
/// kLengthSlack samples. An odd total is missed by at least 1: every candidate is an odd prime (at
/// least 17), and an even number of odd primes has an even sum.
///
/// invalid_argument for another L, if total < L kMinMeanLength, spread outside
/// [0, kMaxLengthSpread] (NaN too) or the search finds no such set among the primes of
/// [max(17, floor(0.8 (1 - spread) mean)), ceil(1.2 (1 + spread) mean) + 16], mean = total / L; ok is
/// never returned with a sum further off. A refusal may leave out partly written. Plan time;
/// deterministic for a seed.
///
/// How close the search comes. For L = 16 it was checked, when this rule was written (commit
/// 2b438b7), against an exhaustive search (a subset sum over the window's primes) for totals 512-4000
/// and every 7th total to 20000, spreads 0-0.9 and seeds 1-4: it refuses only where no such set
/// exists. For L = 32 no spread has a set below a total of 2704: the 32 primes from 17 to 163 sum to
/// 2706. Tests: "FdnTail line lengths: ok only within 2 samples of the total"; "FdnTail 32 lines:
/// distinct primes summing to n fs, refused counts, the scale".
Status line_lengths(int total, double spread, std::uint64_t seed, std::span<int> out) noexcept;
/// The 16-line set: line_lengths on out's 16 entries.
inline Status line_lengths(int total, double spread, std::uint64_t seed, int (&out)[kLines]) noexcept {
  return line_lengths(total, spread, seed, std::span<int>(out));
}

/// The per-pass target ln|H| = -c max(w, w_floor) (w in radians per sample), in nepers: for line i,
/// c = c_i = eta m_i / 2, the field's decay over one pass above the floor, held at the floor's level
/// below it.
double loss_target(double c, double w_floor, double w) noexcept;

/// The fitted model's ln|H(w)| in nepers (LossFit's form), in double.
double loss_model(const LossFit& f, double w) noexcept;

/// Fit the gain and `sections` (pole, zero) pairs (1 <= sections <= kMaxSections) to
/// loss_target over [w_lo, w_hi] (0 < w_lo < w_hi < pi), minimizing the squared relative errors of
/// ln|H| on 48 log-spaced points: projected Levenberg-Marquardt from four plain-lowpass starts,
/// the same four with their zeros free, the best of those with its zeros moved above the band, and
/// `warm`, a fit with at most `sections` sections whose missing ones start transparent; the
/// lowest cost wins. max_rel_error is then measured on 256 log-spaced points, and the poles come
/// out ascending.
///
/// Bounds. The gain stays at or below exp(-c w_floor), the target's level below w_floor, and every
/// zero above its pole (beta >= e^0.1 alpha), so |H| <= gain at every w: the filter is passive, and
/// lossy everywhere for w_floor > 0. The gain's lower bound, e^-50, gives way where the target's
/// level lies below it (c w_floor > 50): the gain is held at that level, and is 0 (max_rel_error
/// infinite) where exp(-c w_floor) underflows, w_floor = +inf included. Pole corners lie between
/// tan(w_lo / 2) / e^4 and 0.498 fs (alpha = e^5), held at the top for a band that starts above
/// it.
///
/// Where no start's cost is finite (the squared relative residuals overflow for a target near 0, a
/// tiny c; they are NaN for an infinite one) the design is the first start, clamped to these
/// bounds, and max_rel_error shows the misfit (a point whose error is NaN counts as infinite).
/// invalid_argument on bad arguments (c > 0 and finite, w_floor >= 0, the band and the count as
/// above), leaving out untouched. Plan time. Tests: "FdnTail fit_loss matches the reference fits";
/// "FdnTail fit_loss: where no start has a finite cost the design still keeps its bounds".
Status fit_loss(double c, double w_floor, double w_lo, double w_hi, int sections, LossFit& out,
                const LossFit* warm = nullptr) noexcept;

/// The section count of a search (choose_sections) and its worst fit error.
struct SectionChoice {
  int sections = 0;    ///< the count chosen
  double error = 0.0;  ///< its worst fit error over the lines (fit()'s value for it)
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
/// A NaN error never meets the tolerance and never becomes the best after the first count. Tests:
/// "FdnTail section count: the search's rule on given error sequences"; "FdnTail section count: a
/// stalled line does not stop the search; the design is the one reported".
template <class Fit, class Keep>
SectionChoice choose_sections(int k0, double tolerance, Fit&& fit, Keep&& keep) noexcept {
  // The first count to try, within the counts a line takes.
  k0 = k0 < 1 ? 1 : (k0 > kMaxSections ? kMaxSections : k0);
  SectionChoice best{k0, 0.0};
  int stalled = 0;
  for (int k = k0;; ++k) {
    const double err = fit(k);
    // 1. Met: the fewest sections that meet the tolerance (written err <= tolerance, so a NaN fails).
    if (err <= tolerance) return {k, err};
    // 2. A new best: the first count whatever its error, so that a design is always kept, or a count
    //    at least 2% below the best so far; save its design, since a later count may be worse.
    //    Otherwise a stall: one is forgiven (a line's fit can stall at one count and recover at the
    //    next), and two in a row end the search on the best count.
    if (k == k0 || err < 0.98 * best.error) {
      best = {k, err};
      stalled = 0;
      keep();
    } else if (++stalled == 2) {
      return best;
    }
    // 3. No more sections to add.
    if (k == kMaxSections) return best;
  }
}

// -- The microphone taps and the feedback -------------------------------------------------------------------

/// Microphone tap j (0 or 1) of the default set for `lines` lines (16 or 32; taps[j][i] for
/// i < lines): s_i H(r_j, i) / sqrt(lines) with seeded signs s and two distinct Hadamard rows
/// r_0, r_1 (neither the all-ones row), so the two taps are orthogonal with unit norm. For 16
/// lines the set the 16-line overload gives; any count but 32 is taken as 16. The entries from
/// `lines` up are 0. The draws come from the seed xored with the bytes of "mic-taps", a stream
/// apart from the line lengths'.
void default_mic_taps(std::uint64_t seed, int lines, double (&taps)[kMics][kMaxLines]) noexcept;
/// The 16-line set.
void default_mic_taps(std::uint64_t seed, double (&taps)[kMics][kLines]) noexcept;

/// The feedback's scale s for L lines: 1/4 for 16; for 32 the largest value of T with
/// 32 s^2 <= 1 exactly (1/sqrt(32) rounded down where it rounds up), so the stored matrix
/// s H never gains energy. Test: "FdnTail 32 lines: distinct primes summing to n fs, refused counts,
/// the scale".
template <class T>
[[nodiscard]] T hadamard_scale(int lines) noexcept {
  // 16 is a square: 1/4 is exact.
  if (lines == 16) return T(0.25);
  // 1/sqrt(L) rounded in double and then in T: it may land above the exact value.
  T s = static_cast<T>(1.0 / std::sqrt(static_cast<double>(lines)));
  // lines s^2 - 1 as one rounding of the exact value, whose sign it keeps.
  const auto above = [lines](T x) {
    const auto xd = static_cast<double>(x);
    return std::fma(static_cast<double>(lines) * xd, xd, -1.0) > 0.0;
  };
  // Step down until lines s^2 <= 1 holds exactly. For 32 lines float and double already land
  // below, so this is a guard.
  while (above(s)) s = std::nextafter(s, T(0));
  return s;
}

/// Fast Walsh-Hadamard transform of n (a power of two) values in place (unnormalized: H v with
/// entries +-1, Sylvester's order). n log2 n additions and subtractions, in an order fixed by the
/// source; real-time safe.
template <class T>
BDSM_ALWAYS_INLINE void fwht(T* v, int n) noexcept BDSM_NONBLOCKING {
  // log2 n stages of butterflies (a + b, a - b) on pairs h apart: stage h turns blocks of H_h into
  // blocks of H_2h by Sylvester's recursion, H_2h = [[H_h, H_h], [H_h, -H_h]]. So
  // H(r, i) = (-1)^popcount(r & i), the rows default_mic_taps reads.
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
/// The 16-point transform. Nothing calls it since the network took 32 lines too (the tick calls
/// fwht with L; commit 2b834ee); it stays as the 16-line form.
template <class T>
BDSM_ALWAYS_INLINE void fwht16(T* v) noexcept BDSM_NONBLOCKING {
  fwht(v, kLines);
}

}  // namespace fdn

// ===========================================================================================================
// FdnTail
// ===========================================================================================================

/// One high-band network. The model, the update and the energy are the overview at the top of this
/// file.
///
/// T is the sample type of the lines, sections and taps (sample_t: double, or float in the BDSM_FLOAT
/// build); the design (fdn_tail.cpp), the energy and the audit are in double. Life cycle: init (an
/// arena), configure (a design), then per sample step or process; clear() at any time; configure()
/// again redesigns and clears. The network owns no memory but its fixed member arrays: the delay
/// store is a view of the arena, which must outlive it. It has no synchronization: one thread at a
/// time calls it (the plan builder; then the thread that steps the BridgeKey, or the participant that runs
/// its trailing output unit). fdn_tail.cpp instantiates it for float and double.
template <class T>
class FdnTail {
 public:
  // =========================================================================================================
  // Construction and plan time: sizes, storage, the design
  // =========================================================================================================

  static constexpr int kLines = fdn::kLines;              ///< the default line count (FdnTailParams::lines)
  static constexpr int kMaxLines = fdn::kMaxLines;        ///< the most lines a network takes
  static constexpr int kMics = fdn::kMics;                ///< microphone taps
  static constexpr int kMaxSections = fdn::kMaxSections;  ///< loss sections per line, at most

  /// An uninitialized network (initialized() and configured() false, no store): step and process
  /// write zeros and energy() is 0 until init and configure.
  FdnTail() noexcept = default;
  /// Not copyable: a copy would be a second view of the same delay store.
  FdnTail(const FdnTail&) = delete;
  FdnTail& operator=(const FdnTail&) = delete;

  /// Bytes init(arena, max_total_delay, fs) carves from an arena: one array of max_total_delay
  /// samples of T, as Arena::bytes_for counts it, exactly; 0 for a count that is not positive.
  /// Plan time.
  static std::size_t required_bytes(int max_total_delay) noexcept {
    return max_total_delay > 0 ? Arena::bytes_for<T>(static_cast<std::size_t>(max_total_delay)) : 0;
  }

  /// A delay capacity that holds the network of a board with this modal density at fs_hz:
  /// n fs rounded up, plus 64 samples (the lengths miss n fs by at most fdn::kLengthSlack).
  /// 0 where n fs is not in (0, 1e8) (NaN included): no capacity init takes.
  static int capacity_for(double modal_density_per_hz, double fs_hz) noexcept {
    const double m = std::ceil(modal_density_per_hz * fs_hz);
    return m > 0.0 && m < 1e8 ? static_cast<int>(m) + 64 : 0;
  }

  /// Carve the delay store (max_total_delay samples, zeroed by the arena) and set the sample rate.
  /// Leaves the network unconfigured: it is silent until configure(). Plan time.
  ///
  /// invalid_argument, before the arena is touched, for a capacity that is not positive or a rate
  /// outside (0, 1e7) Hz (NaN included); out_of_memory where the arena cannot hold the store, or
  /// had already failed (Arena::failed() stays set). Either leaves it uninitialized, also after an
  /// earlier init had succeeded.
  Status init(Arena& arena, int max_total_delay, double fs_hz) noexcept {
    // 1. Start uninitialized and unconfigured, so that every failure below leaves it so.
    initialized_ = false;
    configured_ = false;
    // 2. Refuse before the arena is touched. Written !(x > 0 && x < max), so a NaN fails too.
    if (!(max_total_delay > 0)) return Status::invalid_argument;
    if (!(fs_hz > 0.0 && fs_hz < fdn::kMaxRateHz)) return Status::invalid_argument;
    // 3. The store. An arena that fails, now or before, leaves no store at all, never a short one.
    buf_ = arena.alloc<T>(static_cast<std::size_t>(max_total_delay));
    if (arena.failed() || buf_.empty()) {
      buf_ = {};
      return Status::out_of_memory;
    }
    // 4. The size and the rate; the step in double, for the audit and the design.
    capacity_ = max_total_delay;
    fs_ = fs_hz;
    dt_ = 1.0 / fs_hz;
    initialized_ = true;
    return Status::ok;
  }

  /// Forget the store: neither initialized() nor configured(), capacity() 0, so that process() writes
  /// silence, energy() is 0 and clear() does nothing, until init() and configure(). What the last design
  /// chose (lines(), params() and the like) stays to be read, as after an init(). For an owner that goes on
  /// without a network while the store's arena may go. Plan time.
  void drop() noexcept {
    initialized_ = configured_ = false;
    capacity_ = 0;
    buf_ = {};
  }

  /// Design the network for p and clear its state: line lengths, loss filters, taps (fdn_tail.cpp;
  /// the overview's sections). Not for the audio thread (it fits the filters: BM_FdnConfigure,
  /// about 14 ms at 48 kHz); allocates nothing ("T5 no allocation in the high-band FDN and its drive
  /// high-pass" watches it). A fit that misses fit_tolerance is no failure: fit_error() reports it.
  ///
  /// not_ready before init. out_of_memory if round(n fs), or the lengths' sum, exceeds the capacity;
  /// invalid_argument for a parameter out of range (FdnTailParams), no set of line lengths for n fs
  /// at the spreads p allows, or a parameter that leaves a line's fit refused once rounded
  /// (fdn::fit_loss: eta m_i / 2 or 2 pi fit_lo_hz / fs rounding to 0). On failure the network
  /// is unconfigured and processes silence. Tests: "FdnTail configure: the stand-in's delay, taps and
  /// refusals"; "FdnTail configure: a line whose loss fit is refused makes the network refused".
  Status configure(const FdnTailParams& p) noexcept;

  /// configure()'s refusals without an arena or the loss fit (plan time: it searches the line
  /// lengths, no allocation): invalid_argument where init(arena, capacity, fs_hz) or
  /// configure(p) refuses p, whatever the capacity; else ok, and, where capacity_for(n, fs_hz) is
  /// not 0 (n fs below 1e8), a network initialized at fs_hz with that many samples or more
  /// configures p. Test: "FdnTail::validate is configure()'s refusals, without an arena or the fit".
  static Status validate(const FdnTailParams& p, double fs_hz) noexcept;

  // =========================================================================================================
  // Per sample: the audio path (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================

  /// Zero every line and section state (energy 0); the design stays. Bounded work, O(capacity()),
  /// no allocation: real-time safe. Does nothing before init; configure() ends with it.
  void clear() noexcept BDSM_NONBLOCKING {
    if (!initialized_) return;
    // The whole store, beyond the lines in use too, and every line's slot and section memory.
    for (T& s : buf_) s = T(0);
    for (int i = 0; i < kMaxLines; ++i) pos_[i] = 0;
    for (int k = 0; k < kMaxSections; ++k)
      for (int i = 0; i < kMaxLines; ++i) z_[k][i] = T(0);
  }

  /// One sample: u (lines() drives in sqrt(W), nullable for none), out (kMics, nullable).
  /// out[j] is mic j's output c_j . w [sqrt(W)]; an unconfigured network writes zeros. Bit for bit
  /// one frame of process() ("FdnTail output is independent of the block size").
  void step(const T* u, T* out) noexcept BDSM_NONBLOCKING {
    T m0 = T(0), m1 = T(0);
    // The line count picks the tick, whose loops then know L.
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
  void process(const T* drive, T* out0, T* out1, int frames) noexcept BDSM_NONBLOCKING {
    run<false>(drive, out0, out1, frames, nullptr);
  }

  /// process() plus the energy terms of these steps, added to `audit`. The terms are computed
  /// beside the steps, in double, and change no bit of the outputs or the state.
  void process_audited(const T* drive, T* out0, T* out1, int frames,
                       FdnAudit& audit) noexcept BDSM_NONBLOCKING {
    run<true>(drive, out0, out1, frames, &audit);
  }

  // -- Energy: the drive's, booked by the bridge; the network's own -----------------------------------------

  /// T ||u||^2 for one frame of `lines` drives, summed in line order in double as
  /// s = fmadd(u_i, u_i, s), then times T: the sum HighBandDrive::last_energy and ModalBank's
  /// element audit use, so the bridge's booked number and the network's FdnAudit::input agree
  /// to the bit. (HighBandDrive forms it on the same high-passed values; ModalBank on the drives
  /// before the high-pass.) dt is T [s]. Test: "FdnTail 32 lines: the input is the high-pass's
  /// energy to the bit; decay, blocks, seeds".
  static double drive_energy(const T* u, int lines, double dt) noexcept BDSM_NONBLOCKING {
    double s = 0.0;
    for (int i = 0; i < lines; ++i) {
      const double v = static_cast<double>(u[i]);
      s = fmadd(v, v, s);
    }
    return dt * s;
  }
  /// For a 16-line frame.
  static double drive_energy(const T* u, double dt) noexcept BDSM_NONBLOCKING {
    return drive_energy(u, kLines, dt);
  }

  /// Stored energy [J]: T (sum of squares over every line slot + section storages), in double:
  /// the configured lines' samples in store order, then P z^2 over the sections in use. 0 while
  /// unconfigured. O(total delay); BridgeKey's audited path reads it twice per sample.
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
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

  // =========================================================================================================
  // Taps and queries (any time; indices not checked)
  // =========================================================================================================

  /// Replace microphone tap `mic` (lines() weights, applied to the line inputs w), rounded to T.
  /// A bad mic or a null taps is ignored. The norm is not checked: the level rule
  /// (high_band_mic_gain) assumes unit norm, as the defaults have. configure() writes the defaults
  /// (fdn::default_mic_taps) over these.
  void set_mic_taps(int mic, const double* taps) noexcept {
    if (mic < 0 || mic >= kMics || taps == nullptr) return;
    for (int i = 0; i < lines_; ++i) mic_[mic][i] = static_cast<T>(taps[i]);
  }
  /// The network's line count L (FdnTailParams::lines once configured; kLines before).
  [[nodiscard]] int lines() const noexcept { return lines_; }
  /// The feedback's stored scale s (fdn::hadamard_scale).
  [[nodiscard]] double feedback_scale() const noexcept { return static_cast<double>(scale_); }
  /// The energy share 1 - L s^2 the stored feedback loses per pass (0 for 16 lines; 3.4e-8 for 32 in
  /// float, below 2e-16 in double), which the audit books as dissipation.
  [[nodiscard]] double feedback_loss() const noexcept { return matrix_loss_; }
  /// Tap `mic`'s weight on line `line`, as stored (rounded to T).
  [[nodiscard]] double mic_tap(int mic, int line) const noexcept {
    return static_cast<double>(mic_[mic][line]);
  }

  /// init() has succeeded.
  [[nodiscard]] bool initialized() const noexcept { return initialized_; }
  /// configure() has succeeded since: the network runs; else it outputs zeros.
  [[nodiscard]] bool configured() const noexcept { return configured_; }
  /// The sample rate fs [Hz] (init; 0 before).
  [[nodiscard]] double fs() const noexcept { return fs_; }
  /// The delay store's size [samples] (init's max_total_delay; 0 before).
  [[nodiscard]] int capacity() const noexcept { return capacity_; }
  /// The total delay sum m_i [samples] of the last design (0 until the first configure).
  [[nodiscard]] int total_delay() const noexcept { return total_; }
  /// Line i's length m_i [samples].
  [[nodiscard]] int line_length(int i) const noexcept { return len_[i]; }
  /// The spread the line lengths use: params().length_spread, or the wider one
  /// max_length_spread let configure() take (0 unconfigured).
  [[nodiscard]] double length_spread() const noexcept { return configured_ ? spread_ : 0.0; }
  /// K, the loss sections per line (0 when lossless).
  [[nodiscard]] int sections() const noexcept { return sections_; }
  /// Realized modal density sum m_i / fs [1/Hz] (the loss filters add a little group delay). 0 from
  /// init to the first configure; not a number before init, where fs() is 0.
  [[nodiscard]] double modal_density_per_hz() const noexcept { return static_cast<double>(total_) / fs_; }
  /// Largest relative error of the fitted per-pass attenuation over the fit band (design).
  /// Infinite where a line's floor target underflows to 0 (eta near 1, a floor near Nyquist).
  /// Far above 1 for an eta too small for any section to follow (the most transparent loses
  /// about 1e-5 neper per pass at 16 kHz): 4.2e4 at eta 1e-12 and 2.3e193 at 1e-200 for the
  /// stand-in at 48 kHz (measured 2026-12-05, commit 6bc5957), whose lines still pass at most their
  /// floor targets.
  [[nodiscard]] double fit_error() const noexcept { return fit_error_; }
  /// The parameters of the last successful configure().
  [[nodiscard]] const FdnTailParams& params() const noexcept { return params_; }

  // -- The loss design as realized, against its targets (for tests and analysis; fdn_tail.cpp) --------------

  /// Realized per-pass gain |H_i(e^{jw})| of line i at f_hz, from the stored coefficients. Finite
  /// up to Nyquist and never rising with f ("FdnTail line_gain is finite up to Nyquist and never
  /// rises with f").
  [[nodiscard]] double line_gain(int i, double f_hz) const noexcept;
  /// The target per-pass gain exp(-pi eta max(f, floor) m_i / fs) of line i. Below floor_hz
  /// a cap: line_gain(i, f) <= target_gain(i, 0) at every f. 1 when lossless.
  [[nodiscard]] double target_gain(int i, double f_hz) const noexcept;
  /// Target T60 [s] at f_hz: 3 ln 10 / (pi eta max(f, floor)); below floor_hz the longest.
  /// Infinite when lossless.
  [[nodiscard]] double target_t60(double f_hz) const noexcept;

 private:
  // =========================================================================================================
  // Internals: storing a design (plan time; fdn_tail.cpp)
  // =========================================================================================================

  /// Stores line i's loss filter: its gain, and its sections_ sections with the weights of their energy.
  /// configure() has set the line's length, the floor and the loss factor before.
  void store_line(int i, const fdn::LossFit& fit) noexcept;

  // =========================================================================================================
  // Internals: the per-sample loop
  // =========================================================================================================

  /// process() and process_audited(): dispatch on the line count once per call, so that
  /// run_lines' loop has L as a compile-time constant.
  template <bool kAudit>
  void run(const T* drive, T* out0, T* out1, int frames, FdnAudit* au) noexcept BDSM_NONBLOCKING {
    if (lines_ == fdn::kMaxLines)
      run_lines<kAudit, fdn::kMaxLines>(drive, out0, out1, frames, au);
    else
      run_lines<kAudit, fdn::kLines>(drive, out0, out1, frames, au);
  }

  /// `frames` ticks of L lines: frame n's drives at drive + n L (none for a null drive), mic j's
  /// output n to out0[n] or out1[n] where given; zeros while unconfigured.
  template <bool kAudit, int L>
  void run_lines(const T* drive, T* out0, T* out1, int frames, FdnAudit* au) noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < frames; ++n) {
      T m0 = T(0), m1 = T(0);
      if (configured_)
        tick<kAudit, L>(drive != nullptr ? drive + static_cast<std::ptrdiff_t>(n) * L : nullptr, m0, m1, au);
      if (out0 != nullptr) out0[n] = m0;
      if (out1 != nullptr) out1[n] = m1;
    }
  }

  /// One sample of L lines: the overview's steps 1 to 6. u: L drives or nullptr; m0, m1: the taps'
  /// outputs. With kAudit, also the step's energy terms, added to *au: in double, from the values
  /// the step forms, beside it (they change none of its bits).
  template <bool kAudit, int L>
  BDSM_ALWAYS_INLINE void tick(const T* BDSM_RESTRICT u, T& m0, T& m1,
                               FdnAudit* au) noexcept BDSM_NONBLOCKING {
    // 1. Read: each line's output o_i, the sample written m_i steps ago, at its slot pos_i. x starts
    //    on a cache line, as the member arrays do, for the vector loops below.
    alignas(kCacheLine) T x[L];
    T* BDSM_RESTRICT buf = buf_.data();
    for (int i = 0; i < L; ++i) x[i] = buf[off_[i] + pos_[i]];

    // 2. Loss: the gain, then the sections. The audit books the gain's loss as (1 - g^2) o^2 per
    //    line, the dissipation form itself, never a difference of two energies, so it is >= 0
    //    whatever the rounding; gross takes each square the step forms.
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
    // Section k on every line at once (one vector loop per section; every line has K sections).
    for (int k = 0; k < sections_; ++k) {
      // The section's dissipation mu (z - (1 - b0) x)^2, from its input and memory before the update.
      if constexpr (kAudit) {
        for (int i = 0; i < L; ++i) {
          const double xi = static_cast<double>(x[i]);
          const double zi = static_cast<double>(z_[k][i]);
          const double d = zi - dc_[k][i] * xi;
          diss += mu_[k][i] * (d * d);
          gross += xi * xi + store_[k][i] * zi * zi;
        }
      }
      // Transposed direct form II: y = b0 x + z, z+ = b1 x + p y.
      for (int i = 0; i < L; ++i) {
        const T y = fmadd(b0_[k][i], x[i], z_[k][i]);
        z_[k][i] = fmadd(p_[k][i], y, b1_[k][i] * x[i]);
        x[i] = y;
      }
      // The storage after the update, for the scale.
      if constexpr (kAudit) {
        for (int i = 0; i < L; ++i) {
          const double zi = static_cast<double>(z_[k][i]);
          gross += store_[k][i] * zi * zi;
        }
      }
    }

    // 3. Mix: y = s H x. The audit books the stored scale's shortfall, (1 - L s^2) ||x||^2 on the
    //    vector entering the matrix; for 16 lines it is 0 and skipped. Too small to show in one
    //    step's check, a lost booking shows over many ("FdnTail 32 lines: the stored scale's
    //    shortfall is booked; the lossless audit closes over 100k steps").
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

    // The drive's two terms, against y before the drive is added: the input T ||u||^2, by the
    // bridge's own sum (drive_energy), and the coupling 2 T y . u. Then the step's totals, in J.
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

    // 4. Drive: w = y + u, one drive per line.
    if (u != nullptr)
      for (int i = 0; i < L; ++i) x[i] += u[i];
    // 5. Write w where o was read, and move each line's slot on (back to 0 at m_i).
    for (int i = 0; i < L; ++i) buf[off_[i] + pos_[i]] = x[i];
    for (int i = 0; i < L; ++i) pos_[i] = pos_[i] + 1 == len_[i] ? 0 : pos_[i] + 1;

    // 6. Taps on w, in four interleaved partial sums (short dependency chains), then a fixed tree.
    //    L is 16 or 32, a multiple of 4.
    T a0[4] = {T(0), T(0), T(0), T(0)}, a1[4] = {T(0), T(0), T(0), T(0)};
    for (int i = 0; i < L; i += 4)
      for (int j = 0; j < 4; ++j) {
        a0[j] = fmadd(mic_[0][i + j], x[i + j], a0[j]);
        a1[j] = fmadd(mic_[1][i + j], x[i + j], a1[j]);
      }
    m0 = (a0[0] + a0[1]) + (a0[2] + a0[3]);
    m1 = (a1[0] + a1[1]) + (a1[2] + a1[3]);

    // The line inputs' squares, for the scale.
    if constexpr (kAudit) {
      double w2 = 0.0;
      for (int i = 0; i < L; ++i) {
        const double wi = static_cast<double>(x[i]);
        w2 += wi * wi;
      }
      au->gross += dt_ * w2;
    }
  }

  // =========================================================================================================
  // State and storage: the data members
  // =========================================================================================================

  // -- The store, the sizes and the design's scalars --------------------------------------------------------
  /// The delay store [sqrt(W)]: line i's samples at [off_[i], off_[i] + len_[i]). A view of the arena
  /// init carved, capacity_ samples, zeroed; empty before init.
  std::span<T> buf_;
  int capacity_ = 0;          ///< samples in buf_ (init's max_total_delay); 0 before init
  int total_ = 0;             ///< sum m_i [samples] of the last design; 0 until the first configure
  int sections_ = 0;          ///< K, the loss sections per line in use (0 when lossless)
  int lines_ = fdn::kLines;   ///< L, 16 or 32 (kLines until the first configure)
  double fs_ = 0.0;           ///< the sample rate [Hz] (init; 0 before)
  double dt_ = 0.0;           ///< the step T = 1/fs [s] (init)
  double fit_error_ = 0.0;    ///< the design's worst relative fit error (fit_error())
  bool initialized_ = false;  ///< init has succeeded
  bool configured_ = false;   ///< configure has succeeded since; else the network outputs zeros
  FdnTailParams params_{};    ///< the parameters of the last successful configure
  double floor_hz_ = 0.0;     ///< the floor the design used [Hz]: params' floor_hz, or f_N / 4
  double spread_ = 0.0;       ///< the spread the line lengths use
  double eta_ = 0.0;          ///< loss factor the filters realize (0 when lossless)
  T scale_ = T(0.25);         ///< the feedback's s (fdn::hadamard_scale)
  double matrix_loss_ = 0.0;  ///< 1 - L s^2 >= 0, exact for float s (0 for 16 lines)

  // -- Per line: lines i < L in use, kMaxLines held ---------------------------------------------------------
  // Each array starts on a cache line (alignas), so the vector loops over the lines read aligned vectors.
  alignas(kCacheLine) int len_[kMaxLines] = {};  ///< m_i [samples]
  alignas(kCacheLine) int off_[kMaxLines] = {};  ///< line i's first slot in buf_: the lengths before it
  alignas(kCacheLine) int pos_[kMaxLines] = {};  ///< line i's slot this sample, in [0, m_i)
  alignas(kCacheLine) T gain_[kMaxLines] = {};   ///< g_i, rounded down to T: at most the floor's target
  /// Section k of line i (k < K): b0_, b1_ (the numerator) and p_ (the pole), as fdn::store_shelf
  /// stores them; for k >= K the identity (b0 1, b1 0, p 0), never run.
  alignas(kCacheLine) T b0_[kMaxSections][kMaxLines] = {};
  alignas(kCacheLine) T b1_[kMaxSections][kMaxLines] = {};  ///< see b0_
  alignas(kCacheLine) T p_[kMaxSections][kMaxLines] = {};   ///< see b0_
  alignas(kCacheLine) T z_[kMaxSections][kMaxLines] = {};   ///< section k of line i's memory [sqrt(W)]
  alignas(kCacheLine) T mic_[kMics][kMaxLines] = {};        ///< tap j's weight on line i
  // From the stored coefficients, in double: the section's storage weight P, its
  // dissipation weight mu and the DC state ratio 1 - b0 (energy and audit only).
  double store_[kMaxSections][kMaxLines] = {};  ///< P, the storage weight; 0 for k >= K
  double mu_[kMaxSections][kMaxLines] = {};     ///< mu, the dissipation weight; 0 for k >= K
  double dc_[kMaxSections][kMaxLines] = {};     ///< 1 - b0, the DC state ratio z / x; 0 for k >= K
};

// -- Instantiation ------------------------------------------------------------------------------------------
// No `extern template` declarations here: with them, clang emits this class's inline members as
// available_externally in every including file, EliminateAvailableExternally turns them into
// declarations that keep the sanitize_realtime attribute, and LLVM 20's RealtimeSanitizerPass then
// crashes on a declaration (CI's rtsan jobs, clang-20, since the network merged in efb37e1).
// fdn_tail.cpp still instantiates FdnTail for float and double.

}  // namespace bdsm
