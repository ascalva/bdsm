#include "bdsm/assemblies/synthetic_board.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>

#include "bdsm/assemblies/board_frame.hpp"
#include "bdsm/fp.hpp"

namespace bdsm {

namespace {

constexpr double kPi = std::numbers::pi;

struct Plate {
  double Dx = 0.0, Dy = 0.0, Hc = 0.0, rh = 0.0;
};

bool finite_positive(double x) noexcept { return std::isfinite(x) && x > 0.0; }

bool spec_ok(const SyntheticBoardSpec& s) noexcept {
  const double plate[] = {s.a_m,         s.b_m,     s.thickness_m,   s.density_kg_m3, s.e_long_pa,
                          s.e_radial_pa, s.g_lr_pa, s.rib_stiffness, s.rib_mass,      s.fmax_hz};
  for (const double x : plate)
    if (!finite_positive(x)) return false;
  if (!(s.nu_lr >= 0.0) || !std::isfinite(s.nu_lr)) return false;
  if (!(s.loss_factor >= 0.0 && s.loss_factor < 2.0)) return false;
  if (!(s.margin_m >= 0.0) || !(2.0 * s.margin_m < s.a_m) || !(2.0 * s.margin_m < s.b_m)) return false;
  if (s.segments > SyntheticBoardSpec::kMaxSegments || s.bass_segments < 1 || s.bass_segments >= s.segments)
    return false;
  if (s.samples_per_segment < 1) return false;
  if (!std::isfinite(s.lever_treble_m) || !std::isfinite(s.lever_bass_m)) return false;
  return s.rocking_scale >= 0.0 && std::isfinite(s.rocking_scale);
}

Plate plate_of(const SyntheticBoardSpec& s) noexcept {
  Plate p;
  const double h3 = s.thickness_m * s.thickness_m * s.thickness_m / 12.0;
  p.Dx = s.e_long_pa * h3;
  p.Dy = s.e_radial_pa * h3 * s.rib_stiffness;
  const double nu_rl = s.nu_lr * s.e_radial_pa / s.e_long_pa;
  p.Hc = nu_rl * p.Dx + 2.0 * s.g_lr_pa * h3;
  p.rh = s.density_kg_m3 * s.thickness_m * s.rib_mass;
  return p;
}

double omega_of(const Plate& p, double kx, double ky) noexcept {
  const double kx2 = kx * kx;
  const double ky2 = ky * ky;
  return std::sqrt((p.Dx * kx2 * kx2 + 2.0 * p.Hc * kx2 * ky2 + p.Dy * ky2 * ky2) / p.rh);
}

// The general orthotropic modal density n = (a b / pi) sqrt(rho h) int_0^pi/2 D(theta)^-1/2
// dtheta [1/Hz], D(theta) = Dx cos^4 + 2 Hc cos^2 sin^2 + Dy sin^4 (ADR-0002 5.1, verifier R1):
// composite Simpson on 2048 intervals (the integrand is smooth and positive).
double modal_density(const SyntheticBoardSpec& s, const Plate& p) noexcept {
  constexpr int kIntervals = 2048;
  const double h = 0.5 * kPi / kIntervals;
  double sum = 0.0;
  for (int i = 0; i <= kIntervals; ++i) {
    const double t = i * h;
    const double c2 = std::cos(t) * std::cos(t);
    const double s2 = std::sin(t) * std::sin(t);
    const double f = 1.0 / std::sqrt(p.Dx * c2 * c2 + 2.0 * p.Hc * c2 * s2 + p.Dy * s2 * s2);
    sum += f * ((i == 0 || i == kIntervals) ? 1.0 : (i % 2 == 1 ? 4.0 : 2.0));
  }
  return s.a_m * s.b_m / kPi * std::sqrt(p.rh) * (sum * h / 3.0);
}

// Calls f(i, j, omega) for every mode up to fmax (the stand-in's enumeration).
template <class F>
void for_each_mode(const SyntheticBoardSpec& s, const Plate& p, F&& f) noexcept {
  const double wmax = 2.0 * kPi * s.fmax_hz;
  int imax = 1;
  while (omega_of(p, imax * kPi / s.a_m, 0.0) <= wmax) ++imax;
  for (int i = 1; i <= imax; ++i)
    for (int j = 1;; ++j) {
      const double w = omega_of(p, i * kPi / s.a_m, j * kPi / s.b_m);
      if (w > wmax) break;
      f(i, j, w);
    }
}

/// The strings' lengths that the draft was drawn with [m]: those of eight keys, and an even ratio between two
/// of them (the engine's own until 2026-12-23).
double draft_length_m(int note) noexcept {
  constexpr struct {
    int note;
    double length_m;
  } kKeys[] = {{21, 2.000}, {36, 1.450}, {48, 1.020}, {60, 0.620},
               {72, 0.320}, {84, 0.165}, {96, 0.085}, {108, 0.052}};
  int k = 0;
  while (k < 6 && kKeys[k + 1].note < note) ++k;
  const double t =
      static_cast<double>(note - kKeys[k].note) / static_cast<double>(kKeys[k + 1].note - kKeys[k].note);
  const double a = std::log(kKeys[k].length_m), b = std::log(kKeys[k + 1].length_m);
  return std::exp(fmadd(b - a, t, a));
}

/// Landing point of a note before mapping: x = L + 0.05 (agraffe 5 cm in), y by note.
double raw_x(int note) noexcept { return draft_length_m(note) + 0.05; }

}  // namespace

int SyntheticBoard::mode_count(const SyntheticBoardSpec& spec) noexcept {
  if (!spec_ok(spec)) return 0;
  int n = 0;
  for_each_mode(spec, plate_of(spec), [&n](int, int, double) noexcept { ++n; });
  return n;
}

std::size_t SyntheticBoard::required_bytes(const SyntheticBoardSpec& spec) noexcept {
  const int n = mode_count(spec);
  if (n == 0) return 0;
  const auto N = static_cast<std::size_t>(n);
  const auto KN = N * static_cast<std::size_t>(spec.segments);
  const auto KS =
      static_cast<std::size_t>(spec.segments) * static_cast<std::size_t>(spec.samples_per_segment);
  return 4 * Arena::bytes_for<double>(N) + 2 * Arena::bytes_for<double>(KN) + 2 * Arena::bytes_for<int>(N) +
         Arena::bytes_for<double>(static_cast<std::size_t>(spec.segments)) +
         2 * Arena::bytes_for<double>(KS) + Arena::kAlign;
}

bool SyntheticBoard::landing(int note, double& x_m, double& y_m) const noexcept {
  if (note < kLowNote || note > kHighNote || modes_ == 0) return false;
  double xmin = raw_x(kLowNote);
  double xmax = xmin;
  for (int n = kLowNote + 1; n <= kHighNote; ++n) {
    const double x = raw_x(n);
    xmin = std::fmin(xmin, x);
    xmax = std::fmax(xmax, x);
  }
  const double m = spec_.margin_m;
  x_m = m + (raw_x(note) - xmin) / (xmax - xmin) * (spec_.a_m - 2.0 * m);
  y_m = m + static_cast<double>(note - kLowNote) / static_cast<double>(kHighNote - kLowNote) *
                (spec_.b_m - 2.0 * m);
  return true;
}

Status SyntheticBoard::init(Arena& arena, const SyntheticBoardSpec& spec) noexcept {
  const int N = mode_count(spec);
  if (N == 0) return Status::invalid_argument;
  modes_ = 0;
  spec_ = spec;
  const auto n = static_cast<std::size_t>(N);
  const auto K = spec.segments;
  freq_ = arena.alloc<double>(n);
  decay_ = arena.alloc<double>(n);
  mass_ = arena.alloc<double>(n);
  vol_ = arena.alloc<double>(n);
  wv_ = arena.alloc<double>(n * static_cast<std::size_t>(K));
  wh_ = arena.alloc<double>(n * static_cast<std::size_t>(K));
  kappa_ = arena.alloc<double>(static_cast<std::size_t>(K));
  std::span<int> mi = arena.alloc<int>(n);
  std::span<int> mj = arena.alloc<int>(n);
  const std::size_t ks = static_cast<std::size_t>(K) * static_cast<std::size_t>(spec.samples_per_segment);
  sx_ = arena.alloc<double>(ks);
  sy_ = arena.alloc<double>(ks);
  if (arena.failed()) return Status::out_of_memory;
  mi_ = mi;
  mj_ = mj;
  const Plate p = plate_of(spec);
  mass_kg_ = p.rh * spec.a_m * spec.b_m;
  density_ = modal_density(spec, p);
  // Bending wavenumber across the segments (along y) at f_N: k_y^4 = rho h omega_N^2 / Dy.
  const double wn = 2.0 * kPi * spec.fmax_hz;
  const double ky2 = std::sqrt(p.rh * wn * wn / p.Dy);
  // Modes sorted by frequency (insertion sort; ties by i, then j).
  std::span<double> w = decay_;  // omega while sorting
  int count = 0;
  for_each_mode(spec, p, [&](int i, int j, double om) noexcept {
    int at = count++;
    while (at > 0) {
      const auto b = static_cast<std::size_t>(at - 1);
      const bool after = w[b] > om || (w[b] == om && (mi[b] > i || (mi[b] == i && mj[b] > j)));
      if (!after) break;
      w[b + 1] = w[b];
      mi[b + 1] = mi[b];
      mj[b + 1] = mj[b];
      --at;
    }
    w[static_cast<std::size_t>(at)] = om;
    mi[static_cast<std::size_t>(at)] = i;
    mj[static_cast<std::size_t>(at)] = j;
  });
  const double eta = spec.loss_factor;
  for (std::size_t m = 0; m < n; ++m) {
    const double om = w[m];
    const double sigma = 0.5 * eta * om;
    freq_[m] = std::sqrt(om * om - sigma * sigma) / (2.0 * kPi);  // damped: the pole target
    decay_[m] = sigma;
    mass_[m] = 0.25 * mass_kg_;
    const double odd_i = (mi[m] % 2 == 1) ? 2.0 : 0.0;  // 1 - (-1)^i
    const double odd_j = (mj[m] % 2 == 1) ? 2.0 : 0.0;
    vol_[m] = spec.a_m * spec.b_m / (kPi * kPi * mi[m] * mj[m]) * odd_i * odd_j;
  }
  // Bridges: bass [21, 43) and treble [43, 109), equal-arc segments along the landing points.
  modes_ = N;  // landing() needs it
  int k = 0;
  const int S = spec.samples_per_segment;
  for (int bridge = 0; bridge < 2; ++bridge) {
    const int n0 = bridge == 0 ? kLowNote : kBassBreakNote;
    const int n1 = bridge == 0 ? kBassBreakNote : kHighNote + 1;
    const int ns = bridge == 0 ? spec.bass_segments : spec.segments - spec.bass_segments;
    const double lever = (bridge == 0 ? spec.lever_bass_m : spec.lever_treble_m) * spec.rocking_scale;
    const int c = n1 - n0;
    double px[kHighNote - kLowNote + 1];
    double py[kHighNote - kLowNote + 1];
    double cum[kHighNote - kLowNote + 1];
    for (int t = 0; t < c; ++t) (void)landing(n0 + t, px[t], py[t]);
    cum[0] = 0.0;
    for (int t = 1; t < c; ++t) cum[t] = cum[t - 1] + std::hypot(px[t] - px[t - 1], py[t] - py[t - 1]);
    const double tot = cum[c - 1];
    const auto at = [&](double s, double& x, double& y) noexcept {
      int q = 0;  // the last point with cum <= s, at most c - 2
      while (q + 1 < c - 1 && cum[q + 1] <= s) ++q;
      const double t = (s - cum[q]) / (cum[q + 1] - cum[q]);
      x = px[q] + t * (px[q + 1] - px[q]);
      y = py[q] + t * (py[q + 1] - py[q]);
    };
    for (int sg = 0; sg < ns; ++sg, ++k) {
      kappa_[static_cast<std::size_t>(k)] = 0.5 * lever * lever * ky2;  // s_r^2 l_k^2 k_y^2 / 2
      const double lo = static_cast<double>(sg) / ns * tot;
      const double hi = static_cast<double>(sg + 1) / ns * tot;
      int first = -1;
      for (int t = 0; t < c && first < 0; ++t)
        if (cum[t] >= lo) first = n0 + t;
      first_note_[k] = first;
      const std::size_t row = static_cast<std::size_t>(k) * n;
      for (std::size_t m = 0; m < n; ++m) {
        wv_[row + m] = 0.0;
        wh_[row + m] = 0.0;
      }
      for (int q = 0; q < S; ++q) {
        double x = 0.0, y = 0.0;
        at(lo + (q + 0.5) / S * (hi - lo), x, y);
        sx_[static_cast<std::size_t>(k * S + q)] = x;
        sy_[static_cast<std::size_t>(k * S + q)] = y;
        for (std::size_t m = 0; m < n; ++m) {
          const double kx = mi[m] * kPi / spec.a_m;
          const double ky = mj[m] * kPi / spec.b_m;
          wv_[row + m] += std::sin(kx * x) * std::sin(ky * y);
          wh_[row + m] += ky * std::sin(kx * x) * std::cos(ky * y);
        }
      }
      for (std::size_t m = 0; m < n; ++m) {
        wv_[row + m] /= S;
        // The board frame (board_frame.hpp): the cap at zeta = -l moves by +l grad w.
        wh_[row + m] *= board_frame::kRockingSign * lever / S;
      }
    }
  }
  first_note_[k] = kHighNote + 1;
  for (int note = kLowNote; note <= kHighNote; ++note) note_segment_[note - kLowNote] = segment_of_note(note);
  return Status::ok;
}

BoardDescription SyntheticBoard::description() const noexcept {
  BoardDescription d;
  d.modes = modes_;
  d.segments = modes_ > 0 ? spec_.segments : 0;
  d.freq_hz = freq_;
  d.decay_per_s = decay_;
  d.mass_kg = mass_;
  d.w_vertical = wv_;
  d.w_horizontal = wh_;
  d.volume_m2 = vol_;
  if (modes_ > 0) {
    d.plate_mass_kg = mass_kg_;
    d.modal_density_per_hz = density_;
    d.band_edge_hz = spec_.fmax_hz;
    d.kappa_hb = kappa_;
    d.loss_factor = spec_.loss_factor;
    d.note_segment = std::span<const int>(note_segment_, static_cast<std::size_t>(kHighNote - kLowNote + 1));
  }
  return d;
}

int SyntheticBoard::segment_of_note(int note) const noexcept {
  if (modes_ == 0 || note < kLowNote || note > kHighNote) return -1;
  for (int k = 0; k < spec_.segments; ++k)
    if (note >= first_note_[k] && note < first_note_[k + 1]) return k;
  return -1;
}

}  // namespace bdsm
