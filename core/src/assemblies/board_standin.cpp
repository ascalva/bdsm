#include "bdsm/assemblies/board_standin.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "bdsm/assemblies/board_frame.hpp"
#include "bdsm/assemblies/piano_tables.hpp"

// Plan-time and control-rate code, not the audio path. The arithmetic mirrors
// tools/bdsmtools/fem/board_standin.py operation by operation (no fused multiply-adds).

namespace bdsm {
namespace {

constexpr double kPi = std::numbers::pi;

struct Pt {
  double x = 0.0;
  double y = 0.0;
};

bool finite_nonneg(double v) noexcept { return std::isfinite(v) && v >= 0.0; }

// Point at arc position s on the polyline pts[0, n) with cumulative arc lengths cum.
Pt arc_point(const Pt* pts, const double* cum, int n, double s) noexcept {
  int ub = 0;  // first vertex past s
  while (ub < n && cum[ub] <= s) ++ub;
  const int k = std::clamp(ub - 1, 0, n - 2);
  const double t = (s - cum[k]) / (cum[k + 1] - cum[k]);
  return {pts[k].x + t * (pts[k + 1].x - pts[k].x), pts[k].y + t * (pts[k + 1].y - pts[k].y)};
}

// Landing points of the keys A0..C8: the scale's shape mapped onto the plate, margin_m inside
// the rim. Needs validate()'s key lengths (positive, not all equal), margin and plate.
void landing_points(const BoardStandinSpec& spec, double* x, double* y) noexcept {
  const BridgeLayoutSpec& br = spec.bridges;
  double lmin = br.key_length_m[0];
  double lmax = br.key_length_m[0];
  for (int k = 1; k < kBoardKeys; ++k) {
    lmin = std::fmin(lmin, br.key_length_m[k]);
    lmax = std::fmax(lmax, br.key_length_m[k]);
  }
  const double m = br.margin_m;
  const double a = spec.plate.length_x_m;
  const double b = spec.plate.width_y_m;
  for (int k = 0; k < kBoardKeys; ++k) {
    x[k] = m + (br.key_length_m[k] - lmin) / (lmax - lmin) * (a - 2.0 * m);
    y[k] = m + static_cast<double>(k) / static_cast<double>(kBoardKeys - 1) * (b - 2.0 * m);
  }
}

// One bridge: the polyline through the landing points of the keys [lo, hi) (0 = A0), its
// cumulative arc lengths, its cut into `segments` equal arcs (bounds[0, segments]), and the
// segment on this bridge that holds each key's landing point.
struct BridgeArcs {
  int points = 0;
  Pt pts[kBoardKeys];
  double cum[kBoardKeys];
  double bounds[BridgeLayoutSpec::kMaxSegments + 1];
  int key_segment[kBoardKeys];
};

void bridge_arcs(const double* lx, const double* ly, int lo, int hi, int segments, BridgeArcs& out) noexcept {
  const int np = hi - lo;
  out.points = np;
  for (int v = 0; v < np; ++v) out.pts[v] = {lx[lo + v], ly[lo + v]};
  out.cum[0] = 0.0;
  for (int v = 1; v < np; ++v)
    out.cum[v] =
        out.cum[v - 1] + std::hypot(out.pts[v].x - out.pts[v - 1].x, out.pts[v].y - out.pts[v - 1].y);
  const double tot = out.cum[np - 1];
  for (int s = 0; s < segments; ++s)
    out.bounds[s] = tot * static_cast<double>(s) / static_cast<double>(segments);
  out.bounds[segments] = tot;
  for (int v = 0; v < np; ++v) {
    int s = 0;
    while (s + 1 < segments && out.bounds[s + 1] <= out.cum[v]) ++s;
    out.key_segment[v] = s;
  }
}

// Per-index trig factors of one straight piece: phi_ij = sin(k_x x) sin(k_y y) separates, so
// every phase plate_piece_average needs is a sum or difference of an x and a y phase, and the
// angle-addition formulas need only 4 (imax + jmax) sines and cosines per piece instead of 6
// per mode. Indices past kMaxIndex fall back to plate_piece_average.
constexpr int kMaxIndex = 256;

struct AxisFactors {
  double c[kMaxIndex + 1];   // cos(k mid)
  double s[kMaxIndex + 1];   // sin(k mid)
  double ch[kMaxIndex + 1];  // cos(k delta / 2)
  double sh[kMaxIndex + 1];  // sin(k delta / 2)
};

void fill_axis(AxisFactors& f, int top, double length, double mid, double delta) noexcept {
  for (int i = 1; i <= top; ++i) {
    const double k = static_cast<double>(i) * kPi / length;  // as plate_modes: bit-identical
    f.c[i] = std::cos(k * mid);
    f.s[i] = std::sin(k * mid);
    f.ch[i] = std::cos(0.5 * (k * delta));
    f.sh[i] = std::sin(0.5 * (k * delta));
  }
}

// sin(u) / u from sin(u) (computed by angle addition, absolute error about 1e-16): the series
// below 1e-2, where the quotient would lose digits, is exact to 3e-22.
double sinc_from(double u, double sin_u) noexcept {
  if (std::fabs(u) < 1.0e-2) {
    const double u2 = u * u;
    return 1.0 - u2 / 6.0 * (1.0 - u2 / 20.0 * (1.0 - u2 / 42.0));
  }
  return sin_u / u;
}

// wv += ln * (average of phi), wh += ln * (average of h . grad phi) along (x0, y0) -> (x1, y1).
void accumulate_piece(std::span<const PlateMode> modes, double a, double b, double x0, double y0, double x1,
                      double y1, double ln, double hx, double hy, double* wv, double* wh) noexcept {
  int imax = 0;
  int jmax = 0;
  for (const PlateMode& m : modes) {
    imax = std::max(imax, std::min(m.i, kMaxIndex));
    jmax = std::max(jmax, std::min(m.j, kMaxIndex));
  }
  AxisFactors fx;
  AxisFactors fy;
  const double dx = x1 - x0;
  const double dy = y1 - y0;
  fill_axis(fx, imax, a, 0.5 * (x0 + x1), dx);
  fill_axis(fy, jmax, b, 0.5 * (y0 + y1), dy);
  for (std::size_t n = 0; n < modes.size(); ++n) {
    const PlateMode& m = modes[n];
    double phi = 0.0;
    double gx = 0.0;
    double gy = 0.0;
    if (m.i > kMaxIndex || m.j > kMaxIndex) {
      const ShapeAverage av = plate_piece_average(m, x0, y0, x1, y1);
      phi = av.phi;
      gx = av.dphi_dx;
      gy = av.dphi_dy;
    } else {
      const double cx = fx.c[m.i];
      const double sx = fx.s[m.i];
      const double cy = fy.c[m.j];
      const double sy = fy.s[m.j];
      const double cos_m = cx * cy + sx * sy;  // cos(kx xm - ky ym)
      const double cos_p = cx * cy - sx * sy;
      const double sin_m = sx * cy - cx * sy;
      const double sin_p = sx * cy + cx * sy;
      const double um = 0.5 * (m.kx_rad_m * dx - m.ky_rad_m * dy);
      const double up = 0.5 * (m.kx_rad_m * dx + m.ky_rad_m * dy);
      const double a1 = fx.sh[m.i] * fy.ch[m.j];
      const double a2 = fx.ch[m.i] * fy.sh[m.j];
      const double sm = sinc_from(um, a1 - a2);
      const double sp = sinc_from(up, a1 + a2);
      phi = 0.5 * (cos_m * sm - cos_p * sp);
      gx = 0.5 * m.kx_rad_m * (sin_p * sp - sin_m * sm);
      gy = 0.5 * m.ky_rad_m * (sin_p * sp + sin_m * sm);
    }
    wv[n] += ln * phi;
    wh[n] += ln * (hx * gx + hy * gy);
  }
}

}  // namespace

BoardStandinSpec default_board_standin(PianoModel model) noexcept {
  BoardStandinSpec s;
  s.bridges.first_treble_note = first_treble_note(model);
  for (int k = 0; k < kBoardKeys; ++k) {
    const StringKeySpec key = default_piano_key(kBoardLowestNote + k, 48000.0, model);
    s.bridges.key_length_m[k] = key.strings[0].length_m;
    s.bridges.key_strings[k] = key.unison;
  }
  return s;
}

Status validate(const BoardStandinSpec& spec) noexcept {
  if (validate(spec.plate) != Status::ok) return Status::invalid_argument;
  const BridgeLayoutSpec& br = spec.bridges;
  // Not as a sum, which two counts near INT_MAX would overflow past the check.
  if (br.bass_segments < 1 || br.treble_segments < 1 ||
      br.bass_segments > BridgeLayoutSpec::kMaxSegments - br.treble_segments)
    return Status::invalid_argument;
  if (br.first_treble_note < kBoardLowestNote + 2 || br.first_treble_note > kBoardHighestNote - 1)
    return Status::invalid_argument;
  if (!finite_nonneg(br.margin_m) || !(2.0 * br.margin_m < spec.plate.length_x_m) ||
      !(2.0 * br.margin_m < spec.plate.width_y_m))
    return Status::invalid_argument;
  if (!finite_nonneg(br.bass_lever_m) || !finite_nonneg(br.treble_lever_m) ||
      !finite_nonneg(br.rocking_scale))
    return Status::invalid_argument;
  const double s2 = br.string_dir_x * br.string_dir_x + br.string_dir_y * br.string_dir_y;
  if (!std::isfinite(s2) || !(std::fabs(s2 - 1.0) <= 1.0e-9)) return Status::invalid_argument;
  double lmin = std::numeric_limits<double>::infinity();
  double lmax = -lmin;
  for (int k = 0; k < kBoardKeys; ++k) {
    const double l = br.key_length_m[k];
    if (!std::isfinite(l) || !(l > 0.0)) return Status::invalid_argument;
    if (br.key_strings[k] < 1 || br.key_strings[k] > 3) return Status::invalid_argument;
    lmin = std::fmin(lmin, l);
    lmax = std::fmax(lmax, l);
  }
  if (!(lmax > lmin)) return Status::invalid_argument;
  if (spec.mic_count < 1 || spec.mic_count > BoardStandinSpec::kMaxMics) return Status::invalid_argument;
  for (int m = 0; m < spec.mic_count; ++m) {
    const VirtualMicSpec& mic = spec.mics[m];
    if (!std::isfinite(mic.dx_m) || !std::isfinite(mic.dy_m) || !std::isfinite(mic.z_m) || mic.z_m == 0.0)
      return Status::invalid_argument;
  }
  if (!std::isfinite(spec.air_density_kg_m3) || !(spec.air_density_kg_m3 > 0.0) ||
      !std::isfinite(spec.sound_speed_m_s) || !(spec.sound_speed_m_s > 0.0))
    return Status::invalid_argument;
  // Every segment holds at least one key: equal arcs leave a segment empty when its bridge has
  // too few keys for its segments (first_treble_note 23 puts 2 keys on the 6 bass segments).
  double lx[kBoardKeys];
  double ly[kBoardKeys];
  landing_points(spec, lx, ly);
  const int split = br.first_treble_note - kBoardLowestNote;
  const int lo[2] = {0, split};
  const int hi[2] = {split, kBoardKeys};
  const int segments[2] = {br.bass_segments, br.treble_segments};
  BridgeArcs arcs;
  for (int bridge = 0; bridge < 2; ++bridge) {
    bridge_arcs(lx, ly, lo[bridge], hi[bridge], segments[bridge], arcs);
    int keys[BridgeLayoutSpec::kMaxSegments] = {};
    for (int v = 0; v < arcs.points; ++v) ++keys[arcs.key_segment[v]];
    for (int s = 0; s < segments[bridge]; ++s)
      if (keys[s] == 0) return Status::invalid_argument;
  }
  return Status::ok;
}

namespace {

int capacity_for(const BoardStandinSpec& spec, int extra_modes) noexcept {
  if (validate(spec) != Status::ok || extra_modes < 0) return -1;
  const int n = plate_mode_count(spec.plate, spec.plate.max_freq_hz);
  if (n < 1 || n > kMaxPlateModes - extra_modes) return -1;
  return n + extra_modes;
}

}  // namespace

std::size_t board_standin_bytes(const BoardStandinSpec& spec, int extra_modes) noexcept {
  const int cap = capacity_for(spec, extra_modes);
  if (cap < 1) return 0;
  const auto c = static_cast<std::size_t>(cap);
  return Arena::bytes_for<PlateMode>(c) +
         Arena::bytes_for<double>(static_cast<std::size_t>(2 * BoardStandin::kMaxSegments) * c) +
         2 * Arena::bytes_for<double>(static_cast<std::size_t>(BoardStandin::kMaxMics) * c);
}

Status board_standin_alloc(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out,
                           int extra_modes) noexcept {
  const int cap = capacity_for(spec, extra_modes);
  if (cap < 1) return Status::invalid_argument;
  const auto c = static_cast<std::size_t>(cap);
  const std::span<PlateMode> mode = arena.alloc<PlateMode>(c);
  const std::span<double> weight =
      arena.alloc<double>(static_cast<std::size_t>(2 * BoardStandin::kMaxSegments) * c);
  const std::span<double> ra = arena.alloc<double>(static_cast<std::size_t>(BoardStandin::kMaxMics) * c);
  const std::span<double> rv = arena.alloc<double>(static_cast<std::size_t>(BoardStandin::kMaxMics) * c);
  if (mode.empty() || weight.empty() || ra.empty() || rv.empty()) return Status::out_of_memory;
  out = BoardStandin{};
  out.mode_capacity = cap;
  out.mode = mode;
  out.weight = weight;
  out.rad_accel = ra;
  out.rad_vel = rv;
  return Status::ok;
}

Status board_standin_generate(const BoardStandinSpec& spec, BoardStandin& d) noexcept {
  if (validate(spec) != Status::ok) return Status::invalid_argument;
  if (d.mode_capacity < 1) return Status::not_ready;
  const auto cap = static_cast<std::size_t>(d.mode_capacity);
  if (d.mode.size() < cap ||
      d.weight.size() < 2 * static_cast<std::size_t>(BoardStandin::kMaxSegments) * cap ||
      d.rad_accel.size() < static_cast<std::size_t>(BoardStandin::kMaxMics) * cap ||
      d.rad_vel.size() < static_cast<std::size_t>(BoardStandin::kMaxMics) * cap)
    return Status::not_ready;
  const OrthotropicPlateSpec& p = spec.plate;
  const BridgeLayoutSpec& br = spec.bridges;
  PlateRigidities rig;
  if (const Status s = plate_rigidities(p, rig); s != Status::ok) return s;
  int count = 0;
  if (const Status s = plate_modes(p, p.max_freq_hz, d.mode.first(cap), count); s != Status::ok) return s;
  if (count < 1) return Status::invalid_argument;
  const double a = p.length_x_m;
  const double b = p.width_y_m;

  d.modes = count;
  d.rigidities = rig;
  d.length_x_m = a;
  d.width_y_m = b;
  d.max_freq_hz = p.max_freq_hz;
  d.loss_factor = p.loss_factor;
  d.modal_density_per_hz = plate_modal_density(p);
  d.resistance_kg_s = high_band_resistance_kg_s(rig.mass_kg, d.modal_density_per_hz);

  landing_points(spec, d.landing_x_m, d.landing_y_m);

  const double hx = -br.string_dir_y;  // h = z x s
  const double hy = br.string_dir_x;
  const double theta_h = std::atan2(hy, hx);
  const double kh = plate_bending_wavenumber(rig, p.max_freq_hz, theta_h);
  const int split = br.first_treble_note - kBoardLowestNote;
  struct Range {
    int lo;
    int hi;
    int segments;
    double lever;
  };
  const Range ranges[2] = {{0, split, br.bass_segments, br.bass_lever_m},
                           {split, kBoardKeys, br.treble_segments, br.treble_lever_m}};
  const int S = br.bass_segments + br.treble_segments;
  d.segments = S;
  int seg_index = 0;
  int vtx = 0;
  BridgeArcs arcs;
  for (int bridge = 0; bridge < 2; ++bridge) {
    const Range& rg = ranges[bridge];
    bridge_arcs(d.landing_x_m, d.landing_y_m, rg.lo, rg.hi, rg.segments, arcs);
    const int np = arcs.points;
    const Pt* pts = arcs.pts;
    const double* cum = arcs.cum;
    const double* bounds = arcs.bounds;
    const int ns = rg.segments;
    for (int v = 0; v < np; ++v) d.note_segment[rg.lo + v] = seg_index + arcs.key_segment[v];
    const double kap = (br.rocking_scale * rg.lever * kh) * (br.rocking_scale * rg.lever * kh) / 2.0;
    for (int s = 0; s < ns; ++s, ++seg_index) {
      BoardSegment& g = d.segment[seg_index];
      g = BoardSegment{};
      const double lo = bounds[s];
      const double hi = bounds[s + 1];
      g.bridge = bridge;
      g.vertex_begin = vtx;
      const Pt first = arc_point(pts, cum, np, lo);
      d.vertex_x_m[vtx] = first.x;
      d.vertex_y_m[vtx] = first.y;
      ++vtx;
      for (int v = 0; v < np; ++v) {
        if (lo < cum[v] && cum[v] < hi) {
          d.vertex_x_m[vtx] = pts[v].x;
          d.vertex_y_m[vtx] = pts[v].y;
          ++vtx;
        }
      }
      const Pt last = arc_point(pts, cum, np, hi);
      d.vertex_x_m[vtx] = last.x;
      d.vertex_y_m[vtx] = last.y;
      ++vtx;
      g.vertex_count = vtx - g.vertex_begin;
      g.length_m = hi - lo;
      const Pt c = arc_point(pts, cum, np, 0.5 * (lo + hi));
      g.centre_x_m = c.x;
      g.centre_y_m = c.y;
      g.first_note = -1;
      for (int v = 0; v < np; ++v) {
        if (d.note_segment[rg.lo + v] != seg_index) continue;
        const int note = kBoardLowestNote + rg.lo + v;
        if (g.first_note < 0) g.first_note = note;
        g.last_note = note;
        g.strings += br.key_strings[rg.lo + v];
      }
      g.h_dir_x = hx;
      g.h_dir_y = hy;
      g.lever_m = rg.lever;
      g.kappa_hb = kap;
      g.r_v_kg_s = d.resistance_kg_s;
      g.r_h_kg_s = kap > 0.0 ? d.resistance_kg_s / kap : std::numeric_limits<double>::infinity();

      // Line-averaged weights over the polyline (exact per straight piece).
      double* wv = d.weight.data() + static_cast<std::size_t>(seg_index) * cap;
      double* wh = d.weight.data() + static_cast<std::size_t>(S + seg_index) * cap;
      for (int n = 0; n < count; ++n) {
        wv[n] = 0.0;
        wh[n] = 0.0;
      }
      double total = 0.0;
      for (int q = g.vertex_begin; q + 1 < g.vertex_begin + g.vertex_count; ++q) {
        const double x0 = d.vertex_x_m[q];
        const double y0 = d.vertex_y_m[q];
        const double x1 = d.vertex_x_m[q + 1];
        const double y1 = d.vertex_y_m[q + 1];
        const double ln = std::hypot(x1 - x0, y1 - y0);
        accumulate_piece(d.mode.first(static_cast<std::size_t>(count)), a, b, x0, y0, x1, y1, ln, hx, hy, wv,
                         wh);
        total += ln;
      }
      // The board frame (board_frame.hpp): the cap sits on the strings' side, at zeta = -l
      // along z, and moves by +l grad w.
      const double lever_scale = board_frame::kRockingSign * br.rocking_scale * rg.lever;
      for (int n = 0; n < count; ++n) {
        wv[n] = wv[n] / total;
        wh[n] = lever_scale * wh[n] / total;
      }
    }
  }
  d.vertex_total = vtx;

  // Far-field radiation weights.
  d.mics = spec.mic_count;
  for (int mi = 0; mi < spec.mic_count; ++mi) {
    const VirtualMicSpec& mic = spec.mics[mi];
    const double r = std::sqrt(mic.dx_m * mic.dx_m + mic.dy_m * mic.dy_m + mic.z_m * mic.z_m);
    d.mic_distance_m[mi] = r;
    const double alpha = mic.dx_m / r;
    const double beta = mic.dy_m / r;
    const double scale = spec.air_density_kg_m3 / (2.0 * kPi * r) * (mic.z_m >= 0.0 ? 1.0 : -1.0);
    double* ga = d.rad_accel.data() + static_cast<std::size_t>(mi) * cap;
    double* gv = d.rad_vel.data() + static_cast<std::size_t>(mi) * cap;
    for (int n = 0; n < count; ++n) {
      const PlateMode& md = d.mode[static_cast<std::size_t>(n)];
      const double w = 2.0 * kPi * md.freq_hz;
      const double k = w / spec.sound_speed_m_s;
      double xr = 0.0;
      double xi = 0.0;
      double yr = 0.0;
      double yi = 0.0;
      plate_far_field_1d(md.i, a, k * alpha, xr, xi);
      plate_far_field_1d(md.j, b, k * beta, yr, yi);
      const double g_re = scale * (xr * yr - xi * yi);
      const double g_im = scale * (xr * yi + xi * yr);
      ga[n] = g_re;
      gv[n] = -w * g_im;
    }
  }
  return Status::ok;
}

Status make_board_standin(const BoardStandinSpec& spec, Arena& arena, BoardStandin& out) noexcept {
  if (const Status s = board_standin_alloc(spec, arena, out); s != Status::ok) return s;
  return board_standin_generate(spec, out);
}

}  // namespace bdsm
