// The board stand-in (step I5) and the FDN tail (step I6) wired into the two-axis bridge (step
// A1): one frame (board_frame.hpp) for the rocking, the hammer and the output; one source of
// R; one drive path into one 32-line network; the combined audit; the two mics.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/board_frame.hpp"
#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/synthetic_board.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "spruce_fixture.hpp"

namespace {

constexpr double kFs = 48000.0;
constexpr double kPi = std::numbers::pi;

struct OwnedStandin {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::StandinBoard board;
  explicit OwnedStandin(const bdsm::BoardStandinSpec& spec = bdsm::default_board_standin()) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::StandinBoard::required_bytes(spec));
    REQUIRE(board.init(*arena, spec) == bdsm::Status::ok);
  }
};

template <class T>
struct OwnedKey {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::BridgeKey<T>> key = std::make_unique<bdsm::BridgeKey<T>>();
  explicit OwnedKey(const bdsm::BridgeKeySpec& spec) {  // on the default stand-in
    arena = std::make_unique<bdsm::HeapArena>(bdsm::BridgeKey<T>::required_bytes(spec));
    REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
  }
  OwnedKey(const bdsm::BridgeKeySpec& spec, const bdsm::BoardDescription& d) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::BridgeKey<T>::required_bytes(spec, d));
    REQUIRE(key->init(*arena, spec, d) == bdsm::Status::ok);
  }
};

/// Gauss-Legendre, 8 points on [-1, 1].
constexpr double kGlX[8] = {-0.9602898564975363, -0.7966664774136267, -0.5255324099163290,
                            -0.1834346424956498, 0.1834346424956498,  0.5255324099163290,
                            0.7966664774136267,  0.9602898564975363};
constexpr double kGlW[8] = {0.1012285362903763, 0.2223810344533745, 0.3137066458778873, 0.3626837833783620,
                            0.3626837833783620, 0.3137066458778873, 0.2223810344533745, 0.1012285362903763};

/// The deflection along +z of a simply supported plate a x b in modal state q (unit sin x sin
/// shapes with half-wave counts (i, j)).
struct PlateField {
  double a = 0.0, b = 0.0;
  std::vector<int> i, j;
  std::vector<double> q;
  [[nodiscard]] double w(double x, double y) const {
    double s = 0.0;
    for (std::size_t n = 0; n < q.size(); ++n)
      s += q[n] * std::sin(i[n] * kPi * x / a) * std::sin(j[n] * kPi * y / b);
    return s;
  }
  /// The cap's in-plane displacement along (hx, hy) by Kirchhoff kinematics, the cap at normal
  /// coordinate zeta: a point at zeta moves in-plane by -zeta grad w (the slope by central
  /// differences, not the closed form).
  [[nodiscard]] double cap_inplane(double x, double y, double hx, double hy, double zeta) const {
    constexpr double d = 1e-6;
    const double slope = (w(x + d * hx, y + d * hy) - w(x - d * hx, y - d * hy)) / (2.0 * d);
    return -zeta * slope;
  }
};

/// RBJ band-pass (0 dB peak) in double, transposed direct form II.
struct Bandpass {
  double b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  Bandpass(double fc, double q, double fs) {
    const double w = 2 * kPi * fc / fs, alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    b0 = alpha / a0;
    b2 = -alpha / a0;
    a1 = -2 * std::cos(w) / a0;
    a2 = (1 - alpha) / a0;
  }
  double operator()(double x) {
    const double y = b0 * x + z1;
    z1 = -a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

/// Fourth-order Butterworth low-pass at fc (two bilinear biquads, prewarped).
struct Lowpass4 {
  double c[2][5] = {};
  double z[2][2] = {};
  Lowpass4(double fc, double fs) {
    const double K = std::tan(kPi * fc / fs);
    const double q[2] = {0.5 / std::cos(kPi / 8.0), 0.5 / std::cos(3.0 * kPi / 8.0)};
    for (int s = 0; s < 2; ++s) {
      const double norm = 1.0 / (1.0 + K / q[s] + K * K);
      c[s][0] = K * K * norm;
      c[s][1] = 2.0 * K * K * norm;
      c[s][2] = K * K * norm;
      c[s][3] = 2.0 * (K * K - 1.0) * norm;
      c[s][4] = (1.0 - K / q[s] + K * K) * norm;
    }
  }
  double operator()(double x) {
    for (int s = 0; s < 2; ++s) {
      const double y = c[s][0] * x + z[s][0];
      z[s][0] = c[s][1] * x - c[s][3] * y + z[s][1];
      z[s][1] = c[s][2] * x - c[s][4] * y;
      x = y;
    }
    return x;
  }
};

}  // namespace

// ---------------------------------------------------------------------------------------
// One frame

TEST_CASE("the stand-in through the bridge: its ports move as the cap does by Kirchhoff kinematics",
          "[wire][frame]") {
  // Random modal displacements of the bridge's board bank; each port's displacement against
  // the cap's motion computed from first principles in the board frame (z away from the
  // strings, the cap on the strings' side at zeta = -l): vertical = the line average of w, h
  // = s_r times the line average of -zeta dw/dh (central differences, Gauss-Legendre on 1 cm
  // pieces of the segment's polyline).
  OwnedStandin ob;
  const bdsm::BoardStandin& s = ob.board.standin();
  const bdsm::BoardDescription d = ob.board.description();
  REQUIRE(bdsm::invalid_board_field(d, kFs) == nullptr);
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(arena, d, kFs) == bdsm::Status::ok);
  PlateField f;
  f.a = s.length_x_m;
  f.b = s.width_y_m;
  std::mt19937_64 rng(11);
  std::uniform_real_distribution<double> u(-1e-6, 1e-6);
  for (int n = 0; n < s.modes; ++n) {
    f.i.push_back(s.mode[static_cast<std::size_t>(n)].i);
    f.j.push_back(s.mode[static_cast<std::size_t>(n)].j);
    f.q.push_back(u(rng));
    br.board().set_state(n, f.q.back(), 0.0);
  }
  const double s_r = bdsm::default_board_standin().bridges.rocking_scale;
  double worst = 0.0, scale = 0.0;
  for (int k = 0; k < s.segments; ++k) {
    const bdsm::BoardSegment& g = s.segment[k];
    const double zeta = -g.lever_m;  // the strings' side of a board whose z points away from them
    double wv = 0.0, wh = 0.0, len = 0.0;
    for (int v = g.vertex_begin; v + 1 < g.vertex_begin + g.vertex_count; ++v) {
      const double x0 = s.vertex_x_m[v], y0 = s.vertex_y_m[v], x1 = s.vertex_x_m[v + 1],
                   y1 = s.vertex_y_m[v + 1];
      const double piece = std::hypot(x1 - x0, y1 - y0);
      const int sub = std::max(1, static_cast<int>(std::ceil(piece / 0.01)));
      for (int p = 0; p < sub; ++p)
        for (int gq = 0; gq < 8; ++gq) {
          const double t = (p + 0.5 * (1.0 + kGlX[gq])) / sub;
          const double x = x0 + t * (x1 - x0), y = y0 + t * (y1 - y0);
          const double wt = 0.5 * kGlW[gq] * piece / sub;
          wv += wt * f.w(x, y);
          wh += wt * s_r * f.cap_inplane(x, y, g.h_dir_x, g.h_dir_y, zeta);
        }
      len += piece;
    }
    wv /= len;
    wh /= len;
    const double pv = br.board().port_displacement(br.vertical_port(k));
    const double ph = br.board().port_displacement(br.horizontal_port(k));
    scale = std::max({scale, std::fabs(wv), std::fabs(wh)});
    worst = std::max({worst, std::fabs(pv - wv), std::fabs(ph - wh)});
    INFO("segment " << k << ": v " << pv << " vs " << wv << ", h " << ph << " vs " << wh);
    CHECK(std::fabs(pv - wv) <= 1e-8 * std::fabs(wv) + 1e-15);
    CHECK(std::fabs(ph - wh) <= 1e-7 * std::fabs(wh) + 1e-15);
    CHECK(ph * wh > 0.0);  // the sign: fails if the rocking's sign flips
  }
  std::printf("[wire] stand-in ports against Kirchhoff kinematics of the cap: worst %.2e of %.2e\n", worst,
              scale);
  CHECK(worst <= 1e-7 * scale);
}

TEST_CASE("the synthetic board follows the same frame", "[wire][frame]") {
  // As above at the synthetic board's own sample points (it averages over 9 points per segment).
  const bdsm::SyntheticBoardSpec spec;
  bdsm::HeapArena barena(bdsm::SyntheticBoard::required_bytes(spec));
  bdsm::SyntheticBoard sb;
  REQUIRE(sb.init(barena, spec) == bdsm::Status::ok);
  const bdsm::BoardDescription d = sb.description();
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(arena, d, kFs) == bdsm::Status::ok);
  PlateField f;
  f.a = spec.a_m;
  f.b = spec.b_m;
  std::mt19937_64 rng(12);
  std::uniform_real_distribution<double> u(-1e-6, 1e-6);
  for (int n = 0; n < d.modes; ++n) {
    f.i.push_back(sb.mode_i(n));
    f.j.push_back(sb.mode_j(n));
    f.q.push_back(u(rng));
    br.board().set_state(n, f.q.back(), 0.0);
  }
  const int S = spec.samples_per_segment;
  for (int k = 0; k < d.segments; ++k) {
    const double lever = k < spec.bass_segments ? spec.lever_bass_m : spec.lever_treble_m;
    double wv = 0.0, wh = 0.0;
    for (int q = 0; q < S; ++q) {
      const double x = sb.sample_x(k, q), y = sb.sample_y(k, q);
      wv += f.w(x, y) / S;
      wh += spec.rocking_scale * f.cap_inplane(x, y, 0.0, 1.0, -lever) / S;  // strings along x: h = +y
    }
    const double pv = br.board().port_displacement(br.vertical_port(k));
    const double ph = br.board().port_displacement(br.horizontal_port(k));
    INFO("segment " << k);
    CHECK(std::fabs(pv - wv) <= 1e-9 * std::fabs(wv) + 1e-15);
    CHECK(std::fabs(ph - wh) <= 1e-7 * std::fabs(wh) + 1e-15);
    CHECK(ph * wh > 0.0);
  }
}

TEST_CASE("a positive horizontal fraction pushes the string away from the board and toward +h",
          "[wire][frame]") {
  // The strings attach with weight 1, so a string's vertical coordinate is the port's (+z, away
  // from the strings) and its horizontal one +h_k. In the first contact samples the hammer is
  // the only force on the strings, and the two polarizations are the same string (detune 0):
  // their hammer-point velocities point along the push d = (-cos theta, sin theta) in (z, h).
  for (const double hf : {0.3, -0.3, 0.05, -0.05}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    spec.key.unison = 1;
    spec.key.hammer.horizontal_fraction = hf;
    OwnedKey<double> ok(spec);
    bdsm::BridgeKey<double>& key = *ok.key;
    REQUIRE(key.strike(2.0));
    int contact = 0;
    for (int n = 0; n < 2000 && contact < 3; ++n) {
      key.process(nullptr, 1);
      if (key.cluster().contact_state(0).force > 0.0) ++contact;
    }
    REQUIRE(contact == 3);
    const double vv = key.string(0, 0).flow_end(0);
    const double vh = key.string(0, 1).flow_end(0);
    const double theta = bdsm::hammer_tilt_rad(hf);
    INFO("h_f " << hf << ": v " << vv << ", h " << vh);
    CHECK(vv < 0.0);       // away from the board, along -z
    CHECK(vh * hf > 0.0);  // toward +h_k for h_f > 0
    CHECK(std::fabs(vh / -vv - std::tan(theta)) <= 1e-6 * std::fabs(std::tan(theta)));
    // The string's end moves with its port: its coordinates are the board frame's.
    const bdsm::ModalBank<double>& b = key.bridge().board();
    CHECK(key.string(0, 0).v_b() == b.flow_end(key.bridge().vertical_port(key.segment())));
    CHECK(key.string(0, 1).v_b() == b.flow_end(key.bridge().horizontal_port(key.segment())));
  }
}

// ---------------------------------------------------------------------------------------
// One source of R

TEST_CASE("the stand-in's high-band resistances are the bridge's defaults, to the bit", "[wire][high_band]") {
  OwnedStandin ob;
  const bdsm::BoardStandin& s = ob.board.standin();
  const bdsm::BoardDescription d = ob.board.description();
  CHECK(d.plate_mass_kg == s.rigidities.mass_kg);
  CHECK(d.modal_density_per_hz == s.modal_density_per_hz);
  CHECK(s.resistance_kg_s == bdsm::high_band_resistance_kg_s(d.plate_mass_kg, d.modal_density_per_hz));
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    bdsm::HighBandElement el[64];
    const int ne = bdsm::default_high_band(d, fs, el);
    REQUIRE(ne == 2 * s.segments);
    for (int k = 0; k < s.segments; ++k) {
      INFO("fs " << fs << ", segment " << k);
      CHECK(el[k].segment == k);
      CHECK(el[k].axis == bdsm::BridgeAxis::vertical);
      CHECK(el[k].resistance_kg_s == s.segment[k].r_v_kg_s);
      CHECK(el[s.segments + k].axis == bdsm::BridgeAxis::horizontal);
      CHECK(el[s.segments + k].resistance_kg_s == s.segment[k].r_h_kg_s);
      CHECK(s.segment[k].r_v_kg_s == s.resistance_kg_s);
    }
  }
  std::printf("[wire] stand-in R_v %.4f kg/s on every segment, R_h %.1f (bass) / %.1f (treble) kg/s\n",
              s.resistance_kg_s, s.segment[0].r_h_kg_s, s.segment[s.segments - 1].r_h_kg_s);
}

namespace {

/// int_0^L sin(i pi x / L) dx by Gauss-Legendre, 8 points on each half-wave.
double half_wave_integral(int i, double L) {
  const double h = L / i;
  double s = 0.0;
  for (int w = 0; w < i; ++w)
    for (int q = 0; q < 8; ++q) {
      const double x = h * (w + 0.5 * (kGlX[q] + 1.0));
      s += 0.5 * h * kGlW[q] * std::sin(i * kPi * x / L);
    }
  return s;
}

/// A stand-in whose loss factor and modal cap are not FdnTailParams' board defaults (0.02 and
/// 1500 Hz, which the default stand-in shares).
bdsm::BoardStandinSpec standin_eta_035_fn_1200() {
  bdsm::BoardStandinSpec s = bdsm::default_board_standin();
  s.plate.loss_factor = 0.035;
  s.plate.max_freq_hz = 1200.0;
  return s;
}

}  // namespace

TEST_CASE(
    "the stand-in's description: its f_N, eta and n, every mode below f_N, the volume weights int phi dA",
    "[wire][frame]") {
  // StandinBoard copies the stand-in into the BoardDescription the bridge, the high band, the
  // network and the volume proxy read: f_N is the plate's modal cap (every bank mode at or below
  // it, the highest within a few mean spacings), eta and n are the stand-in's, and mode n's
  // volume weight is int phi_n dA of its unit sin x sin shape, integrated here by quadrature (0
  // for an even half-wave count on either axis).
  for (const bdsm::BoardStandinSpec& spec : {bdsm::default_board_standin(), standin_eta_035_fn_1200()}) {
    OwnedStandin ob(spec);
    const bdsm::BoardStandin& s = ob.board.standin();
    const bdsm::BoardDescription d = ob.board.description();
    INFO("plate f_N " << spec.plate.max_freq_hz << " Hz, eta " << spec.plate.loss_factor);
    CHECK(d.band_edge_hz == spec.plate.max_freq_hz);
    CHECK(d.band_edge_hz == s.max_freq_hz);
    CHECK(d.loss_factor == spec.plate.loss_factor);
    CHECK(d.loss_factor == s.loss_factor);
    CHECK(d.modal_density_per_hz == s.modal_density_per_hz);
    REQUIRE(d.volume_m2.size() == static_cast<std::size_t>(d.modes));
    const double a = s.length_x_m, b = s.width_y_m;
    double top = 0.0, worst = 0.0;
    int above = 0, odd = 0;
    for (int m = 0; m < d.modes; ++m) {
      const auto i = static_cast<std::size_t>(m);
      const bdsm::PlateMode& pmode = s.mode[i];
      top = std::fmax(top, d.freq_hz[i]);
      above += d.freq_hz[i] > d.band_edge_hz ? 1 : 0;
      const double v = half_wave_integral(pmode.i, a) * half_wave_integral(pmode.j, b);
      worst = std::fmax(worst, std::fabs(d.volume_m2[i] - v) / (a * b));
      odd += (pmode.i % 2 == 1 && pmode.j % 2 == 1) ? 1 : 0;
    }
    std::printf(
        "[wire] stand-in description (f_N %.0f Hz, eta %.3f): %d modes, the highest %.2f Hz\n"
        "       (%.2f mean spacings below f_N), %d odd-odd; volume weights against quadrature: worst\n"
        "       %.2e of the plate's area\n",
        d.band_edge_hz, d.loss_factor, d.modes, top, (d.band_edge_hz - top) * d.modal_density_per_hz, odd,
        worst);
    CHECK(above == 0);
    CHECK((d.band_edge_hz - top) * d.modal_density_per_hz < 3.0);
    CHECK(odd > 0);
    CHECK(odd < d.modes);
    CHECK(worst < 1e-12);
  }
}

// ---------------------------------------------------------------------------------------
// One network, the combined audit

TEST_CASE("the combined audit closes per step: the cluster, its 32 elements and the 32-line FDN",
          "[wire][audit]") {
  struct Case {
    int note, unison, velocity;
  };
  for (const Case c : {Case{60, 3, 110}, Case{96, 1, 90}, Case{33, 2, 70}}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(c.note, kFs);
    spec.key.unison = c.unison;
    OwnedKey<double> ok(spec);
    bdsm::BridgeKey<double>& key = *ok.key;
    REQUIRE(key.bridge().high_band_elements() == 32);
    REQUIRE(key.tail().ready());
    REQUIRE(key.tail().network().lines() == 32);
    REQUIRE(key.strike_velocity(c.velocity));
    bdsm::HeapArena darena(bdsm::FdnDriveBuffer::required_bytes(32, 1));
    bdsm::FdnDriveBuffer buf;
    REQUIRE(buf.init(darena, 32, 1) == bdsm::Status::ok);
    bdsm::BridgeKeyTelemetry tel;
    double hb = 0.0;
    tel.high_band = &hb;
    tel.drive = &buf;
    double input = 0.0, coupling = 0.0, absorbed = 0.0;
    const int n = static_cast<int>(0.15 * kFs);
    for (int k = 0; k < n; ++k) {
      buf.rewind();
      key.process<true>(nullptr, 1, &tel);
      const bdsm::FdnAudit& fa = key.tail().last_audit();
      // The network's input is the high-pass's output energy, booked by both to the bit.
      REQUIRE(fa.input == key.bridge().drive().last_energy());
      input += fa.input;
      coupling += fa.coupling;
      absorbed += hb;
    }
    std::printf(
        "[wire] note %d unison %d: combined T3 %.2e; the FDN took %.1f%% of the elements' "
        "absorbed energy (coupling %.2e of its input), holds %.3e J\n",
        c.note, c.unison, key.max_balance_error(), 100.0 * input / absorbed, coupling / input,
        key.fdn_energy());
    CHECK(key.max_balance_error() < 1e-9);
    CHECK(input > 0.0);
    CHECK(input < absorbed);
    CHECK(key.fdn_energy() > 0.0);
  }
}

TEST_CASE("the float key's combined audit", "[wire][audit]") {
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
  OwnedKey<float> ok(spec);
  REQUIRE(ok.key->strike_velocity(100));
  ok.key->process<true>(nullptr, static_cast<int>(0.1 * kFs));
  std::printf("[wire] float C4 unison 3: combined T3 %.2e\n", ok.key->max_balance_error());
  CHECK(ok.key->max_balance_error() < 1e-4);
}

TEST_CASE("the network takes one element per line: channel c on line c, an isometric injection",
          "[wire][fdn]") {
  // HighBandTail puts drive channel c on line c (high_band_tail.hpp). On an empty network a
  // channel alone reaches the mics through its own line's taps, and the input is T times the
  // drives' squares summed: two elements of one line pair (channels 2m and 2m + 1) driven with
  // opposite drives put T (u^2 + u^2) into two lines, where one line for both would take nothing.
  auto run = [](auto tag) {
    using T = decltype(tag);
    OwnedStandin ob;
    const bdsm::BoardDescription d = ob.board.description();
    const bdsm::FdnTailParams p = bdsm::BridgeKey<T>::network_params(bdsm::default_bridge_key(60, kFs), d);
    bdsm::HeapArena arena(bdsm::HighBandTail<T>::required_bytes(d.modal_density_per_hz, kFs));
    auto tail = std::make_unique<bdsm::HighBandTail<T>>();
    REQUIRE(tail->init(arena, 32, kFs, p) == bdsm::Status::ok);
    const bdsm::FdnTail<T>& net = tail->network();
    REQUIRE(net.lines() == 32);
    const double dt = 1.0 / kFs;
    int wrong_tap = 0, wrong_input = 0;
    for (int c = 0; c < 32; ++c) {
      tail->clear();
      tail->add_drive(c, 0.5);
      tail->template step<true>();
      wrong_input += tail->last_audit().input == dt * 0.25 ? 0 : 1;
      for (int j = 0; j < 2; ++j) wrong_tap += tail->out(j) == 0.5 * net.mic_tap(j, c) ? 0 : 1;
    }
    for (int m = 0; m < 16; ++m) {
      tail->clear();
      tail->add_drive(2 * m, 0.5);
      tail->add_drive(2 * m + 1, -0.5);
      tail->template step<true>();
      wrong_input += tail->last_audit().input == dt * 0.5 ? 0 : 1;
    }
    // Every channel at once, each its own drive: the input is the frame's energy in lane order.
    tail->clear();
    T frame[32];
    for (int c = 0; c < 32; ++c) {
      frame[c] = static_cast<T>(0.01 * (c + 1) * (c % 3 == 0 ? -1.0 : 1.0));
      tail->add_drive(c, static_cast<double>(frame[c]));
    }
    tail->template step<true>();
    CHECK(tail->last_audit().input == bdsm::FdnTail<T>::drive_energy(frame, 32, dt));
    INFO((sizeof(T) == 4 ? "float" : "double"));
    CHECK(wrong_input == 0);
    CHECK(wrong_tap == 0);
  };
  run(double{});
  run(float{});
}

TEST_CASE("the network takes the board's n, eta and f_N: a board whose eta and f_N are not the defaults",
          "[wire][fdn]") {
  // BridgeKey hands the description's n, eta and f_N to the network (network_params). The
  // default stand-in's eta 0.02 and f_N 1500 Hz are also BoardHighBand's defaults, so a key
  // that handed the network a default, or a wrong one, could build the same network there. On a
  // stand-in with eta 0.035 and f_N 1200 Hz the key's network has the board's numbers: its
  // parameters, its target decay T60(f) = 3 ln 10 / (pi eta f), each line's per-pass target and
  // the fit to it; the drive's high-pass sits at the same f_N.
  const bdsm::BoardStandinSpec bs = standin_eta_035_fn_1200();
  const bdsm::BoardHighBand defaults;
  REQUIRE(bs.plate.loss_factor != defaults.loss_factor);
  REQUIRE(bs.plate.max_freq_hz != defaults.modal_cutoff_hz);
  OwnedStandin ob(bs);
  const bdsm::BoardDescription d = ob.board.description();
  REQUIRE(d.loss_factor == 0.035);
  REQUIRE(d.band_edge_hz == 1200.0);
  const bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
  auto run = [&](auto tag) {
    using T = decltype(tag);
    const bdsm::FdnTailParams p = bdsm::BridgeKey<T>::network_params(spec, d);
    CHECK(p.board.modal_density_per_hz == d.modal_density_per_hz);
    CHECK(p.board.loss_factor == d.loss_factor);
    CHECK(p.board.modal_cutoff_hz == d.band_edge_hz);
    OwnedKey<T> k(spec, d);
    REQUIRE(k.key->tail().ready());
    const bdsm::FdnTail<T>& net = k.key->tail().network();
    CHECK(net.params().board.loss_factor == 0.035);
    CHECK(net.params().board.modal_cutoff_hz == 1200.0);
    CHECK(net.params().board.modal_density_per_hz == d.modal_density_per_hz);
    CHECK(k.key->bridge().band_edge_hz() == 1200.0);
    double worst_fit = 0.0;
    for (const double f : {1000.0, 2000.0, 4000.0, 8000.0}) {
      const double t60 = 3.0 * std::log(10.0) / (kPi * 0.035 * f);
      CHECK(std::fabs(net.target_t60(f) / t60 - 1.0) < 1e-12);
      for (int i = 0; i < net.lines(); ++i) {
        const double target = std::exp(-kPi * 0.035 * f * net.line_length(i) / kFs);
        CHECK(std::fabs(net.target_gain(i, f) / target - 1.0) < 1e-12);
        worst_fit = std::fmax(worst_fit, std::fabs(std::log(net.line_gain(i, f)) / std::log(target) - 1.0));
      }
    }
    std::printf(
        "[wire] eta 0.035, f_N 1200 Hz (%s): the network's per-pass loss within %.1f%% of the board's\n",
        sizeof(T) == 4 ? "float" : "double", 100.0 * worst_fit);
    CHECK(worst_fit < 0.06);  // fit_tolerance 5% over the fit band [2 f_N / 3, 16 kHz]
  };
  run(double{});
  run(float{});
}

TEST_CASE("below f_N / 2 the FDN's drive is at least 20 dB below the elements' dissipation (engine level)",
          "[wire][fdn]") {
  // ADR-0002 9.3 item 4 on the engine: the elements' drives u = sqrt(R) vbar as the cluster
  // books them (T u^2 dissipated) and the high-passed drive the network takes, each low-passed
  // at f_N / 2 (fourth-order Butterworth) per channel and summed over 0.5 s.
  for (const int note : {36, 48, 60, 72}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, kFs);
    OwnedKey<double> ok(spec);
    bdsm::BridgeKey<double>& key = *ok.key;
    const double fn = key.bridge().band_edge_hz();
    REQUIRE(key.strike_velocity(100));
    bdsm::HeapArena darena(bdsm::FdnDriveBuffer::required_bytes(32, 1));
    bdsm::FdnDriveBuffer buf;
    REQUIRE(buf.init(darena, 32, 1) == bdsm::Status::ok);
    bdsm::BridgeKeyTelemetry tel;
    tel.drive = &buf;
    std::vector<Lowpass4> raw(32, Lowpass4(0.5 * fn, kFs)), hp(32, Lowpass4(0.5 * fn, kFs));
    double e_raw = 0.0, e_hp = 0.0;
    for (int k = 0; k < static_cast<int>(0.5 * kFs); ++k) {
      buf.rewind();
      key.process(nullptr, 1, &tel);
      const std::span<const double> u = key.bridge().board().element_drive_row();
      for (int c = 0; c < 32; ++c) {
        const double a = raw[static_cast<std::size_t>(c)](u[static_cast<std::size_t>(c)]);
        const double b = hp[static_cast<std::size_t>(c)](static_cast<double>(buf.at(0, c)));
        e_raw += a * a;
        e_hp += b * b;
      }
    }
    const double db = 10.0 * std::log10(e_hp / e_raw);
    std::printf("[wire] note %d: below f_N/2 the drive is %.1f dB under the elements' dissipation\n", note,
                db);
    CHECK(db <= -20.0);
  }
}

TEST_CASE("the key's output is independent of the block size", "[wire][block]") {
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
  const int n = static_cast<int>(0.25 * kFs);
  auto run = [&](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    std::vector<float> ref0(static_cast<std::size_t>(n)), ref1(static_cast<std::size_t>(n));
    {
      OwnedKey<T> ok(spec);
      REQUIRE(ok.key->strike_velocity(90));
      ok.key->process(ref0.data(), ref1.data(), n);
    }
    CHECK(*std::max_element(ref0.begin(), ref0.end()) > 0.0f);
    for (const int block : {1, 7, 64, 480, 512}) {
      OwnedKey<T> ok(spec);
      REQUIRE(ok.key->strike_velocity(90));
      std::vector<float> o0(static_cast<std::size_t>(n)), o1(static_cast<std::size_t>(n));
      for (int at = 0; at < n; at += block) {
        const int m = std::min(block, n - at);
        ok.key->process(o0.data() + at, o1.data() + at, m);
      }
      INFO("block " << block);
      CHECK(o0 == ref0);
      CHECK(o1 == ref1);
    }
  };
  run(double{});
  run(float{});
}

// ---------------------------------------------------------------------------------------
// The polarization pair in the weak-coupling limit (ADR-0002 4.3-4.4, from first principles), and
// each of its modes at its own complex frequency (pair_modes)

namespace {

/// One partial's two polarizations on segment k, coupled through the segment's 2 x 2
/// admittance Y (the board's modes as the bank realizes them, plus the high-band elements)
/// to first order: the coupled pair are Y's eigenvectors (complex symmetric, e^T e = 1), the
/// prompt the vertical-like one, the aftersound the horizontal-like one (ADR-0002 4.4's
/// labels; pair_modes below takes the slower as the aftersound, each mode at its own
/// frequency); each decays at b1 + b2 w^2 + (T/L)(1 + B n^2) Re lambda (ADR-0002 5.6 with Y's
/// eigenvalue); the hammer's push d = (-cos theta, sin theta) (board_frame.hpp) gives each the
/// amplitude e^T d, and the output hears mode m through the board's response to its bridge
/// force e_m:
/// O_m = sum_n G_n y_n (w_v,n e_m,v + w_h,n e_m,h), G_n the volume integral (output -1) or mic
/// j's far-field factor i w ra + rv (output j).
struct PairResult {
  double f_hz = 0.0;
  double t60_prompt = 0.0, t60_after = 0.0;
  double level_db = 0.0;   ///< the aftersound's amplitude at the output against the prompt's, at the start
  double rho_modal = 0.0;  ///< Re Y_vh / sqrt(Re Y_vv Re Y_hh), the modal part (ADR-0002 4.2's rho)
  double share_v = 0.0, share_h = 0.0;  ///< Re Y_E / Re Y on each axis, averaged over +-1/6 octave
  std::complex<double> amp_after{};     ///< e_a^T d
};

/// discrete_mobility's closed form (mode_design.hpp) at a complex angular frequency w
/// (e^{i w t}: Im w > 0 decays), z = e^{i w T}, with z - 1 = 2i sin(wT/2) e^{i wT/2} and
/// z + 1 = 2 cos(wT/2) e^{i wT/2} (no cancellation near z = 1).
std::complex<double> mobility_at(const bdsm::ModeCoeffs& c, double fs, std::complex<double> w) {
  const double T = 1.0 / fs, h = 0.5 * T;
  const std::complex<double> half = 0.5 * T * w, e = std::exp(std::complex<double>(0.0, 1.0) * half);
  const std::complex<double> zm1 = std::complex<double>(0.0, 2.0) * std::sin(half) * e;
  const std::complex<double> zp1 = 2.0 * std::cos(half) * e;
  return c.y0 * zp1 * zm1 / (2.0 * (zm1 * (zm1 + (h * c.c_q + c.delta)) + (h * c.c_q) * zp1));
}

struct PairBoard {
  const bdsm::BoardDescription* d = nullptr;
  std::vector<bdsm::ModeCoeffs> modes;
  std::vector<bdsm::HighBandElement> el;
  std::vector<bdsm::ModeCoeffs> ec;
  double fs = kFs;
  /// The board of desc at `rate` [Hz], with the elements above its modes (unless `elements` is false) sized
  /// by `rules`: the plain ones, or a key's own (BridgeKeySpec::high_band_rules).
  PairBoard(const bdsm::BoardDescription& desc, double rate, bool elements = true,
            const bdsm::HighBandRules& rules = {})
      : d(&desc), fs(rate) {
    for (int m = 0; m < desc.modes; ++m) {
      const auto i = static_cast<std::size_t>(m);
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(desc.freq_hz[i], desc.decay_per_s[i], desc.mass_kg[i], fs, c) ==
              bdsm::Status::ok);
      modes.push_back(c);
    }
    if (elements) {
      bdsm::HighBandElement buf[64];
      const int ne = bdsm::default_high_band(desc, fs, buf, rules);
      for (int e = 0; e < ne; ++e) {
        el.push_back(buf[e]);
        bdsm::ModeCoeffs c;
        REQUIRE(bdsm::design_bilinear_mode(buf[e].mass_kg, buf[e].resistance_kg_s, buf[e].stiffness_n_m, fs,
                                           c) == bdsm::Status::ok);
        ec.push_back(c);
      }
    }
  }
  struct Y2 {
    std::complex<double> vv, vh, hh, ev, eh;  // ev, eh: the elements' part on each axis
    std::complex<double> av, ah;              // output transfer of a unit force on v_k and h_k
  };
  [[nodiscard]] Y2 at(int seg, double f, int output) const {
    Y2 y{};
    const auto N = static_cast<std::size_t>(d->modes);
    const std::complex<double> iw(0.0, 2.0 * kPi * f);
    for (std::size_t m = 0; m < N; ++m) {
      const bdsm::Mobility mb = bdsm::discrete_mobility(modes[m], fs, f);
      const std::complex<double> ym(mb.re, mb.im);
      const double wv = d->w_vertical[static_cast<std::size_t>(seg) * N + m];
      const double wh = d->w_horizontal[static_cast<std::size_t>(seg) * N + m];
      y.vv += wv * wv * ym;
      y.vh += wv * wh * ym;
      y.hh += wh * wh * ym;
      std::complex<double> g = 0.0;
      if (output < 0)
        g = d->volume_m2.empty() ? 0.0 : d->volume_m2[m];
      else
        g = iw * d->mic_accel[static_cast<std::size_t>(output) * N + m] +
            d->mic_vel[static_cast<std::size_t>(output) * N + m];
      y.av += g * ym * wv;
      y.ah += g * ym * wh;
    }
    for (std::size_t e = 0; e < el.size(); ++e) {
      if (el[e].segment != seg) continue;
      const bdsm::Mobility mb = bdsm::discrete_mobility(ec[e], fs, f);
      (el[e].axis == bdsm::BridgeAxis::vertical ? y.ev : y.eh) += std::complex<double>(mb.re, mb.im);
    }
    return y;
  }
  /// Y_vv, Y_vh and Y_hh at a complex angular frequency w, the elements in Y_vv and Y_hh.
  struct Y3 {
    std::complex<double> vv, vh, hh;
  };
  [[nodiscard]] Y3 at_w(int seg, std::complex<double> w) const {
    Y3 y{};
    const auto N = static_cast<std::size_t>(d->modes);
    for (std::size_t m = 0; m < N; ++m) {
      const std::complex<double> ym = mobility_at(modes[m], fs, w);
      const double wv = d->w_vertical[static_cast<std::size_t>(seg) * N + m];
      const double wh = d->w_horizontal[static_cast<std::size_t>(seg) * N + m];
      y.vv += wv * wv * ym;
      y.vh += wv * wh * ym;
      y.hh += wh * wh * ym;
    }
    for (std::size_t e = 0; e < el.size(); ++e) {
      if (el[e].segment != seg) continue;
      (el[e].axis == bdsm::BridgeAxis::vertical ? y.vv : y.hh) += mobility_at(ec[e], fs, w);
    }
    return y;
  }
};

PairResult pair_analysis(const PairBoard& pb, int seg, const bdsm::StringPhysics& sp, double hf, int output) {
  PairResult r;
  const int n = 1;
  const double f = bdsm::string_mode_freq(sp, n);
  r.f_hz = f;
  const PairBoard::Y2 y = pb.at(seg, f, output);
  r.rho_modal = y.vh.real() / std::sqrt(y.vv.real() * y.hh.real());
  const std::complex<double> yvv = y.vv + y.ev, yhh = y.hh + y.eh, yvh = y.vh;
  const std::complex<double> mean = 0.5 * (yvv + yhh), half = 0.5 * (yvv - yhh);
  std::complex<double> disc = std::sqrt(half * half + yvh * yvh);
  if ((std::conj(half) * disc).real() < 0.0) disc = -disc;  // lambda_p is the one near Y_vv
  const std::complex<double> lp = mean + disc, la = mean - disc;
  std::complex<double> ep[2] = {lp - yhh, yvh}, ea[2] = {yvh, la - yvv};
  const std::complex<double> np = std::sqrt(ep[0] * ep[0] + ep[1] * ep[1]);
  const std::complex<double> na = std::sqrt(ea[0] * ea[0] + ea[1] * ea[1]);
  for (auto& c : ep) c /= np;
  for (auto& c : ea) c /= na;
  const bdsm::HammerPush push = bdsm::hammer_push(hf);
  const std::complex<double> ap = ep[0] * push.vertical + ep[1] * push.horizontal;
  const std::complex<double> aa = ea[0] * push.vertical + ea[1] * push.horizontal;
  const std::complex<double> op = y.av * ep[0] + y.ah * ep[1];
  const std::complex<double> oa = y.av * ea[0] + y.ah * ea[1];
  const double B = bdsm::string_inharmonicity(sp);
  const double c = (sp.tension_n / sp.length_m) * (1.0 + B * n * n);
  const double s0 = bdsm::string_mode_decay(sp, n);
  r.t60_prompt = bdsm::t60_from_decay(s0 + c * lp.real());
  r.t60_after = bdsm::t60_from_decay(s0 + c * la.real());
  r.level_db = 20.0 * std::log10(std::abs(aa * oa) / std::abs(ap * op));
  r.amp_after = aa;
  // In-band shares (ADR-0002 5.5): the element's Re Y against the axis's whole, +-1/6 octave.
  constexpr int kPoints = 40;
  double ev = 0.0, eh = 0.0, tv = 0.0, th = 0.0;
  for (int j = 0; j < kPoints; ++j) {
    const double fj = f * std::pow(2.0, -1.0 / 6.0 + (1.0 / 3.0) * j / (kPoints - 1));
    if (!(fj < 0.45 * pb.fs)) continue;
    const PairBoard::Y2 yj = pb.at(seg, fj, -1);
    ev += yj.ev.real();
    eh += yj.eh.real();
    tv += yj.vv.real() + yj.ev.real();
    th += yj.hh.real() + yj.eh.real();
  }
  r.share_v = tv > 0.0 ? ev / tv : 0.0;
  r.share_h = th > 0.0 ? eh / th : 0.0;
  return r;
}

/// The energy v^2 + w^2 q^2 of a string bank's first mode.
double first_mode_energy(const bdsm::CBString<double>& s, double w1) {
  const bdsm::ModalBank<double>& b = s.bank();
  const double q = b.position(0), v = b.velocity(0);
  return v * v + w1 * w1 * q * q;
}

}  // namespace

namespace {

/// The pair's mixing ratio at frequency f on segment k (board_frame.hpp): the vertical-like
/// mode's eigenvector is (1, eps), the horizontal-like one's (-eps, 1), with
/// eps = Y_vh / (lambda_p - Y_hh) exactly (lambda_p the vertical-like eigenvalue, as
/// pair_analysis picks it) and Y_vh / (Y_vv - Y_hh) to first order; the elements are in Y_vv and
/// Y_hh, not in Y_vh.
struct PairEps {
  std::complex<double> eps, eps_weak, y_vh, d_vh;  ///< d_vh = Y_vv - Y_hh
  double rho = 0.0;                                ///< Re Y_vh / sqrt(Re Y_vv Re Y_hh), modal part
};

PairEps pair_eps(const PairBoard& pb, int seg, double f) {
  const PairBoard::Y2 y = pb.at(seg, f, -1);
  PairEps r;
  r.rho = y.vh.real() / std::sqrt(y.vv.real() * y.hh.real());
  const std::complex<double> yvv = y.vv + y.ev, yhh = y.hh + y.eh;
  const std::complex<double> mean = 0.5 * (yvv + yhh), half = 0.5 * (yvv - yhh);
  std::complex<double> disc = std::sqrt(half * half + y.vh * y.vh);
  if ((std::conj(half) * disc).real() < 0.0) disc = -disc;  // as pair_analysis: lambda_p near Y_vv
  r.eps = y.vh / (mean + disc - yhh);
  r.eps_weak = y.vh / (yvv - yhh);
  r.y_vh = y.vh;
  r.d_vh = yvv - yhh;
  return r;
}

int sign_of(double x) { return x > 0.0 ? 1 : (x < 0.0 ? -1 : 0); }

/// One mode of the pair: its complex angular frequency w (e^{i w t}: decay Im w, frequency
/// Re w / 2 pi) and its eigenvector (x, y) in (v, h), up to a complex factor.
struct PairMode {
  std::complex<double> w{}, x{}, y{};
  [[nodiscard]] double t60() const { return bdsm::t60_from_decay(w.imag()); }
  /// The push's amplitude on the mode, e^T d with d = (-cos theta, sin theta) (board_frame.hpp),
  /// up to a factor common to every tilt.
  [[nodiscard]] std::complex<double> amp(double hf) const {
    const bdsm::HammerPush p = bdsm::hammer_push(hf);
    return x * p.vertical + y * p.horizontal;
  }
  /// The mode at a tilt of +hf against -hf [dB].
  [[nodiscard]] double tilt_gap_db(double hf = 0.05) const {
    return 20.0 * std::log10(std::abs(amp(hf)) / std::abs(amp(-hf)));
  }
  /// -Re(x conj y): its sign is the louder tilt's for this mode (board_frame.hpp).
  [[nodiscard]] double louder_tilt() const { return -(x * std::conj(y)).real(); }
};

/// Two modes, labelled as pair_analysis labels them: the vertical-like one (its eigenvalue near
/// Y_vv) and the horizontal-like one. The aftersound is the slower of the two, whichever it is;
/// the prompt the faster.
struct ModePair {
  PairMode vertical, horizontal;
  [[nodiscard]] bool vertical_slower() const { return vertical.w.imag() < horizontal.w.imag(); }
  [[nodiscard]] const PairMode& aftersound() const { return vertical_slower() ? vertical : horizontal; }
  [[nodiscard]] const PairMode& prompt() const { return vertical_slower() ? horizontal : vertical; }
  /// Each mode's eps: the vertical-like mode is (1, eps_v), the horizontal-like one (-eps_h, 1).
  [[nodiscard]] std::complex<double> eps_v() const { return vertical.y / vertical.x; }
  [[nodiscard]] std::complex<double> eps_h() const { return -horizontal.x / horizontal.y; }
};

/// The pair of a string's first partial on segment seg (board_frame.hpp), in two forms:
///   weak: to first order, Y at the string's own f_n for both modes, w = w_n + i c lambda with
///         w_n = 2 pi f_n + i sigma_n and c = (T/L)(1 + B n^2) (pair_analysis's decays), the
///         eigenvectors (1, eps) and (-eps, 1);
///   own:  each mode at its own complex frequency, the roots w of det((w - w_n) I - i c Y(w)) = 0
///         with Y at the complex w, by Newton from the weak roots (whose labels they keep), the
///         eigenvectors Y(w)'s.
struct PairModes {
  ModePair weak, own;
  double rho = 0.0;
  std::complex<double> eps;  ///< eps at f_n (PairEps::eps): the weak pair's
  bool converged = false;
};

PairModes pair_modes(const PairBoard& pb, int seg, const bdsm::StringPhysics& sp) {
  const int n = 1;
  const double f = bdsm::string_mode_freq(sp, n);
  const PairBoard::Y2 y = pb.at(seg, f, -1);
  const std::complex<double> yvv = y.vv + y.ev, yhh = y.hh + y.eh;
  const std::complex<double> mean = 0.5 * (yvv + yhh), half = 0.5 * (yvv - yhh);
  std::complex<double> disc = std::sqrt(half * half + y.vh * y.vh);
  if ((std::conj(half) * disc).real() < 0.0) disc = -disc;  // as pair_analysis: lambda_p near Y_vv
  const std::complex<double> lp = mean + disc, la = mean - disc;
  const double B = bdsm::string_inharmonicity(sp);
  const double c = (sp.tension_n / sp.length_m) * (1.0 + B * n * n);
  const std::complex<double> wn(2.0 * kPi * f, bdsm::string_mode_decay(sp, n)), i(0.0, 1.0);
  PairModes m;
  m.rho = y.vh.real() / std::sqrt(y.vv.real() * y.hh.real());
  m.eps = y.vh / (lp - yhh);
  m.weak.vertical = {wn + i * c * lp, 1.0, m.eps};
  m.weak.horizontal = {wn + i * c * la, -m.eps, 1.0};
  // (w - w_n) I - i c Y(w) = (a b; b e).
  const auto matrix = [&](std::complex<double> w, std::complex<double>& a, std::complex<double>& b,
                          std::complex<double>& e) {
    const PairBoard::Y3 yw = pb.at_w(seg, w);
    a = w - wn - i * c * yw.vv;
    b = -i * c * yw.vh;
    e = w - wn - i * c * yw.hh;
  };
  const auto det = [&](std::complex<double> w) {
    std::complex<double> a, b, e;
    matrix(w, a, b, e);
    return a * e - b * b;
  };
  const auto solve = [&](const PairMode& start, PairMode& out) {
    std::complex<double> w = start.w;
    for (int it = 0; it < 60; ++it) {
      const std::complex<double> dw = 1e-6 * std::abs(w);  // det is analytic in w
      const std::complex<double> step = det(w) * (2.0 * dw) / (det(w + dw) - det(w - dw));
      w -= step;
      if (std::abs(step) <= 1e-12 * std::abs(w)) {
        std::complex<double> a, b, e;
        matrix(w, a, b, e);
        // The matrix is singular at the root: its null vector from the larger row.
        out = std::norm(a) >= std::norm(e) ? PairMode{w, b, -a} : PairMode{w, e, -b};
        return true;
      }
    }
    return false;
  };
  m.converged = solve(m.weak.vertical, m.own.vertical) && solve(m.weak.horizontal, m.own.horizontal);
  return m;
}

/// The engine's late sound on one key of board d (spruce_fixture.hpp's data) for a tilt h_f: one string,
/// velocity 90, no network (it is one-way), the volume-velocity output (unheard); the horizontal string's
/// first-mode energy over [t0, t1], its mean and its T60 (a line through its level).
struct LateEnergy {
  double mean = 0.0, t60 = 0.0;
};
LateEnergy engine_late(const bdsm::BoardDescription& d, int note, double hf, double t0, double t1) {
  bdsm::BridgeKeySpec spec = bdsmtest::spruce_bridge_key(note, kFs);
  spec.key.unison = 1;
  spec.key.hammer.horizontal_fraction = hf;
  spec.fdn = false;
  spec.output = bdsm::BridgeKeyOutput::volume_velocity;
  OwnedKey<double> ok(spec, d);
  bdsm::BridgeKey<double>& key = *ok.key;
  const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 1);
  const double w1 = 2.0 * kPi * bdsm::string_mode_freq(sp, 1);
  REQUIRE(key.strike_velocity(90));
  key.process(nullptr, static_cast<int>(t0 * kFs));
  const int m = static_cast<int>((t1 - t0) * kFs);
  LateEnergy r;
  double st = 0, sl = 0, stt = 0, stl = 0;
  for (int k = 0; k < m; ++k) {
    key.process(nullptr, 1);
    const double e = first_mode_energy(key.string(0, 1), w1);
    r.mean += e / m;
    const double t = k / kFs, l = 10.0 * std::log10(e);
    st += t;
    sl += l;
    stt += t * t;
    stl += t * l;
  }
  const double slope = (m * stl - st * sl) / (m * stt - st * st);  // dB/s
  r.t60 = -60.0 / slope;
  return r;
}

}  // namespace

TEST_CASE("the tilt's sign against the rocking's: the engine's aftersound follows the pair analysis",
          "[wire][frame][sign]") {
  // C4, one string, on the stand-in: the aftersound's amplitude for h_f = +0.05 against -0.05,
  // measured as the horizontal string's first-mode energy at 15-16 s (the prompt, which falls by
  // 60 dB in 11 s on this board and the aftersound in 49, is then 48 dB under it in that string
  // or more), against the pair's |e_a^T d+| / |e_a^T d-| from the segment's admittance, the
  // slower mode at its own frequency (pair_modes; the first-order pair is printed beside it). At
  // one tilt the push all but cancels in that mode, by 19 dB against the other, so a small error of
  // the mode's direction counts. The pair analysis takes the push from board_frame.hpp, the engine
  // from its contact row: flipping the hammer's sign in either fails here; the Kirchhoff tests above
  // fail if the rocking's flips.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  const PairBoard pb(d, kFs, true, bdsm::default_bridge_key(60, kFs).high_band_rules);
  double late[2] = {};
  double predicted = 0.0;
  PairResult pr[2];
  for (int s = 0; s < 2; ++s) {
    const double hf = s == 0 ? 0.05 : -0.05;
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    spec.key.unison = 1;
    spec.key.hammer.horizontal_fraction = hf;
    OwnedKey<double> ok(spec);
    bdsm::BridgeKey<double>& key = *ok.key;
    const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 1);
    pr[s] = pair_analysis(pb, key.segment(), sp, hf, -1);
    const PairModes pair = pair_modes(pb, key.segment(), sp);
    REQUIRE(pair.converged);
    predicted = pair.own.aftersound().tilt_gap_db(0.05);
    const double w1 = 2.0 * kPi * bdsm::string_mode_freq(sp, 1);
    REQUIRE(key.strike_velocity(90));
    key.process(nullptr, static_cast<int>(15.0 * kFs));
    double e = 0.0;
    const int m = static_cast<int>(1.0 * kFs);
    for (int k = 0; k < m; ++k) {
      key.process(nullptr, 1);
      e += first_mode_energy(key.string(0, 1), w1) / m;
    }
    late[s] = e;
  }
  const double measured = 10.0 * std::log10(late[0] / late[1]);
  const double weak = 20.0 * std::log10(std::abs(pr[0].amp_after) / std::abs(pr[1].amp_after));
  std::printf(
      "[wire] C4 on the stand-in: rho %+.3f (modal, f1 %.2f Hz); aftersound h_f = +0.05 vs -0.05: "
      "engine %+.2f dB, the pair %+.2f dB (to first order %+.2f); levels at the output (pair, volume "
      "velocity): %.1f / %.1f dB\n",
      pr[0].rho_modal, pr[0].f_hz, measured, predicted, weak, pr[0].level_db, pr[1].level_db);
  CHECK(measured * predicted > 0.0);
  CHECK(std::fabs(measured - predicted) < 0.5);
  CHECK(std::fabs(measured) > 1.0);
}

TEST_CASE("the aftersound's louder tilt is the slower mode's at its own frequency; rho's sign misses 11 keys",
          "[wire][frame][sign]") {
  // board_frame.hpp: the push d = (-cos theta, sin theta) gives a mode (x, y) in (v, h) the
  // amplitude -x cos theta + y sin theta, so |.|^2 = |x|^2 c^2 + |y|^2 s^2 - 2 Re(x conj y) s c
  // (s = sin theta, c = cos theta): the louder tilt has the sign of -Re(x conj y). The
  // aftersound is the slower mode: the horizontal-like (-eps_h, 1), louder for Re eps_h's sign,
  // or the vertical-like (1, eps_v), louder for -Re eps_v's. Each mode at its own complex
  // frequency; to first order (the weak pair) both at f1, where the eigenvectors are orthogonal
  // and the prompt, the other mode, is the quieter for the aftersound's louder tilt. At their
  // own frequencies nearly so: the aftersound's level against the prompt moves the aftersound's
  // way at every output. Every key of the stand-in (one string, h_f = +-0.05) in the pair
  // analysis; the next cases measure the engine. The keys listed below are those of the plate of plain
  // spruce, whose 227 modes lie closer to the strings' fundamentals (spruce_fixture.hpp).
  OwnedStandin ob(bdsmtest::spruce_standin());
  const bdsm::BoardDescription d = ob.board.description();
  const PairBoard pb(d, kFs);
  // mobility_at is discrete_mobility on the real axis.
  double worst_mobility = 0.0;
  for (const bdsm::ModeCoeffs& mc : pb.modes)
    for (const double f : {20.0, 61.7, 311.0, 1500.0, 9000.0}) {
      const bdsm::Mobility r = bdsm::discrete_mobility(mc, kFs, f);
      const std::complex<double> ref(r.re, r.im);
      worst_mobility =
          std::fmax(worst_mobility, std::abs(mobility_at(mc, kFs, 2.0 * kPi * f) - ref) / std::abs(ref));
    }
  CHECK(worst_mobility < 1e-12);
  const double th = bdsm::hammer_tilt_rad(0.05), s = std::sin(th), c = std::cos(th);
  std::vector<int> misses, vertical_slower, weak_vertical_slower, weak_misses, eps_flips, eps_rho_differ;
  std::vector<int> prompt_louder;
  int converged = 0, distinct = 0, rule_holds = 0, eps_rule_holds = 0, output_agrees = 0;
  int weak_rule_holds = 0, weak_prompt_quieter = 0, weak_agrees = 0, d_resistive = 0, reactive_leads = 0;
  double worst_formula = 0.0, worst_t60 = 0.0, worst_prompt_louder = 0.0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::BridgeKeySpec spec = bdsmtest::spruce_bridge_key(note, kFs);
    const int seg = bdsm::board_segment_of_note(d, note);
    const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 1);
    const PairModes m = pair_modes(pb, seg, sp);
    converged += m.converged ? 1 : 0;
    distinct += std::abs(m.own.vertical.w - m.own.horizontal.w) > 1e-9 * std::abs(m.own.vertical.w) ? 1 : 0;
    const PairMode& a = m.own.aftersound();
    const double gap = a.tilt_gap_db();
    const double x2 = std::norm(a.x), y2 = std::norm(a.y), xy = (a.x * std::conj(a.y)).real();
    const double formula = 10.0 * std::log10((x2 * c * c + y2 * s * s - 2.0 * xy * s * c) /
                                             (x2 * c * c + y2 * s * s + 2.0 * xy * s * c));
    worst_formula = std::fmax(worst_formula, std::fabs(gap - formula));
    rule_holds += sign_of(gap) == sign_of(a.louder_tilt()) ? 1 : 0;
    eps_rule_holds += sign_of(gap) == (m.own.vertical_slower() ? -sign_of(m.own.eps_v().real())
                                                               : sign_of(m.own.eps_h().real()))
                          ? 1
                          : 0;
    const double prompt_gap = m.own.prompt().tilt_gap_db();
    if (sign_of(prompt_gap) != -sign_of(gap)) {
      prompt_louder.push_back(note);
      worst_prompt_louder = std::fmax(worst_prompt_louder, std::fabs(prompt_gap));
    }
    // The output hears each mode through a factor the tilt does not change, so the aftersound's
    // level against the prompt moves by gap - prompt_gap.
    output_agrees += sign_of(gap - prompt_gap) == sign_of(gap) ? 1 : 0;
    if (m.own.vertical_slower()) vertical_slower.push_back(note);
    // The weak pair: its rule in eps form is exact (orthogonal eigenvectors), its T60s are
    // pair_analysis's; where its aftersound's louder tilt differs from the pair at its own
    // frequencies, and where Re eps at f1 differs in sign from Re eps_h.
    const PairMode& wa = m.weak.aftersound();
    weak_rule_holds +=
        sign_of(wa.tilt_gap_db()) == (m.weak.vertical_slower() ? -1 : 1) * sign_of(m.eps.real()) ? 1 : 0;
    weak_prompt_quieter += sign_of(m.weak.prompt().tilt_gap_db()) == -sign_of(wa.tilt_gap_db()) ? 1 : 0;
    const PairResult pr = pair_analysis(pb, seg, sp, 0.05, -1);
    worst_t60 = std::fmax(worst_t60, std::fabs(pr.t60_after - m.weak.horizontal.t60()) +
                                         std::fabs(pr.t60_prompt - m.weak.vertical.t60()));
    if (m.weak.vertical_slower()) weak_vertical_slower.push_back(note);
    if (sign_of(wa.tilt_gap_db()) != sign_of(gap)) weak_misses.push_back(note);
    if (sign_of(m.eps.real()) != sign_of(m.own.eps_h().real())) eps_flips.push_back(note);
    // Re eps to first order: the sign of Re Y_vh Re D + Im Y_vh Im D, rho's only while the
    // resistive product leads.
    const PairEps e = pair_eps(pb, seg, pr.f_hz);
    weak_agrees += sign_of(e.eps_weak.real()) == sign_of(e.eps.real()) ? 1 : 0;
    d_resistive += e.d_vh.real() > 0.0 ? 1 : 0;
    if (sign_of(e.eps.real()) != sign_of(e.rho)) {
      eps_rho_differ.push_back(note);
      const double resistive = e.y_vh.real() * e.d_vh.real(), reactive = e.y_vh.imag() * e.d_vh.imag();
      reactive_leads +=
          (std::fabs(reactive) > std::fabs(resistive) && sign_of(reactive) == sign_of(e.eps.real())) ? 1 : 0;
    }
    if (sign_of(gap) != sign_of(m.rho)) {
      misses.push_back(note);
      std::printf(
          "[wire] tilt rule, MIDI %3d (segment %2d, f1 %7.2f Hz): rho %+.3f, eps_h %+.4f%+.4fi, the\n"
          "       aftersound %s-like (T60 %.2f s, the prompt %.2f s): the tilt of rho's sign %.3f dB "
          "quieter\n",
          note, seg, pr.f_hz, m.rho, m.own.eps_h().real(), m.own.eps_h().imag(),
          m.own.vertical_slower() ? "vertical" : "horizontal", a.t60(), m.own.prompt().t60(), std::fabs(gap));
    }
  }
  std::printf(
      "[wire] tilt rule on the stand-in: the aftersound's louder tilt is -Re(x conj y)'s on %d of 88 keys\n"
      "       (formula to %.1e dB), the vertical-like mode the slower on %zu; rho's sign misses %zu keys;\n"
      "       the weak pair's aftersound differs on %zu; the prompt louder for the same tilt on %zu, by at\n"
      "       most %.3f dB\n",
      rule_holds, worst_formula, vertical_slower.size(), misses.size(), weak_misses.size(),
      prompt_louder.size(), worst_prompt_louder);
  CHECK(converged == 88);
  CHECK(distinct == 88);
  CHECK(worst_formula < 1e-9);
  CHECK(rule_holds == 88);
  CHECK(eps_rule_holds == 88);
  CHECK(output_agrees == 88);
  CHECK(prompt_louder == std::vector<int>{39, 62});
  CHECK(worst_prompt_louder < 0.1);
  // Re D > 0 at every key does not make the horizontal-like mode the slower everywhere: with
  // |eps| near 1 (MIDI 63: 0.99) either can be; at 74 the two decay within 1.4% of each other.
  CHECK(d_resistive == 88);
  CHECK(vertical_slower == std::vector<int>{63, 74});
  CHECK(misses == std::vector<int>{35, 40, 43, 64, 75, 78, 81, 83, 84, 104, 105});
  // The weak pair: its rule is exact, its T60s pair_analysis's; it gives the aftersound's louder
  // tilt wrong at 35 (a board mode by f1: Re eps changes sign between f1 and the mode's own
  // frequency) and 74 (its labels: the vertical-like mode the slower only at its own frequency).
  CHECK(weak_rule_holds == 88);
  CHECK(weak_prompt_quieter == 88);
  CHECK(worst_t60 < 1e-9);
  CHECK(weak_vertical_slower == std::vector<int>{63});
  CHECK(weak_misses == std::vector<int>{35, 74});
  CHECK(eps_flips == std::vector<int>{35});
  CHECK(weak_agrees == 88);
  CHECK(eps_rho_differ == std::vector<int>{40, 43, 63, 64, 74, 75, 78, 81, 83, 84, 104, 105});
  CHECK(reactive_leads == static_cast<int>(eps_rho_differ.size()));
}

TEST_CASE("where rho's sign misses the engine's aftersound follows the pair at its own frequency",
          "[wire][frame][sign]") {
  // Four keys of the case above (on its data) where the tilt of rho's sign is the quieter, two
  // of each sign of rho, two of them with |rho| above 0.4, each with the horizontal-like mode the
  // slower: one string, h_f = +-0.05, the aftersound measured as the C4 case does (the
  // horizontal string's first-mode energy), over a window where the beat with the prompt has
  // died out; against the pair at its own frequency (and the weak pair, printed).
  struct Key {
    int note;
    double t0, t1;  // the window [s]
  };
  OwnedStandin ob(bdsmtest::spruce_standin());
  const bdsm::BoardDescription d = ob.board.description();
  const PairBoard pb(d, kFs);
  for (const Key kk : {Key{40, 3.0, 3.5}, Key{75, 2.0, 2.5}, Key{81, 2.5, 3.0}, Key{83, 2.0, 2.5}}) {
    const bdsm::BridgeKeySpec spec = bdsmtest::spruce_bridge_key(kk.note, kFs);
    const PairModes m = pair_modes(pb, bdsm::board_segment_of_note(d, kk.note),
                                   bdsm::StringKey<double>::polarized(spec.key, 0, 1));
    REQUIRE(m.converged);
    const double measured = 10.0 * std::log10(engine_late(d, kk.note, 0.05, kk.t0, kk.t1).mean /
                                              engine_late(d, kk.note, -0.05, kk.t0, kk.t1).mean);
    const double predicted = m.own.aftersound().tilt_gap_db();
    std::printf(
        "[wire] MIDI %d: rho %+.3f, Re eps_h %+.4f; aftersound h_f = +0.05 vs -0.05 (%.1f-%.1f s):\n"
        "       engine %+.2f dB, pair analysis %+.2f dB (the weak pair %+.2f dB)\n",
        kk.note, m.rho, m.own.eps_h().real(), kk.t0, kk.t1, measured, predicted,
        m.weak.aftersound().tilt_gap_db());
    INFO("MIDI " << kk.note);
    CHECK_FALSE(m.own.vertical_slower());
    CHECK(sign_of(m.rho) != sign_of(predicted));
    CHECK(sign_of(measured) == sign_of(m.own.eps_h().real()));
    CHECK(sign_of(measured) == sign_of(predicted));
    CHECK(std::fabs(measured) > 0.3);
    CHECK(std::fabs(measured - predicted) < 0.25);
  }
}

TEST_CASE("the engine's aftersound is the pair's slower mode at its own frequency (MIDI 63 and 35)",
          "[wire][frame][sign]") {
  // MIDI 63: |eps| = 0.99 and the vertical-like mode is the slower (7.9 s against 4.2 s)
  // although Re(Y_vv - Y_hh) > 0, so the aftersound is (1, eps_v), louder for the tilt of
  // -Re eps_v's sign (rho's here). MIDI 35: a board mode sits 0.62 Hz above f1, Y moves fast
  // there, and Re eps changes sign between f1 and the horizontal-like mode's own frequency: the
  // weak pair has the wrong sign, the pair at its own frequency the engine's. The engine and the data
  // as in the case above, late enough for the prompt to have died out: the tilt gap and the T60 are the
  // slower mode's.
  OwnedStandin ob(bdsmtest::spruce_standin());
  const bdsm::BoardDescription d = ob.board.description();
  const PairBoard pb(d, kFs);
  for (const int note : {63, 35}) {
    const double t0 = 6.0, t1 = 6.5;
    const bdsm::BridgeKeySpec spec = bdsmtest::spruce_bridge_key(note, kFs);
    const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 1);
    const PairModes m = pair_modes(pb, bdsm::board_segment_of_note(d, note), sp);
    REQUIRE(m.converged);
    const LateEnergy plus = engine_late(d, note, 0.05, t0, t1), minus = engine_late(d, note, -0.05, t0, t1);
    const double measured = 10.0 * std::log10(plus.mean / minus.mean);
    const PairMode& a = m.own.aftersound();
    const double predicted = a.tilt_gap_db(), weak = m.weak.aftersound().tilt_gap_db();
    // The bank mode nearest f1 and how far, in its half-power half-width sigma / 2 pi.
    const double f1 = bdsm::string_mode_freq(sp, 1);
    std::size_t nearest = 0;
    for (std::size_t k = 1; k < static_cast<std::size_t>(d.modes); ++k)
      if (std::fabs(d.freq_hz[k] - f1) < std::fabs(d.freq_hz[nearest] - f1)) nearest = k;
    const double widths = std::fabs(d.freq_hz[nearest] - f1) / (d.decay_per_s[nearest] / (2.0 * kPi));
    const std::complex<double> eps_a = m.own.vertical_slower() ? m.own.eps_v() : m.own.eps_h();
    std::printf(
        "[wire] MIDI %d (f1 %.3f Hz; board mode %zu at %.2f Hz, %.2f /s: %.2f half-widths away): rho %+.3f,\n"
        "       eps at f1 %+.4f%+.4fi, the aftersound %s-like at %+.3f Hz from f1 (T60 %.2f s, the prompt\n"
        "       %.2f s), its eps %+.4f%+.4fi; h_f = +0.05 vs -0.05 (%.1f-%.1f s): engine %+.2f dB (T60\n"
        "       %.2f / %.2f s), pair analysis %+.2f dB, the weak pair %+.2f dB\n",
        note, f1, nearest, d.freq_hz[nearest], d.decay_per_s[nearest], widths, m.rho, m.eps.real(),
        m.eps.imag(), m.own.vertical_slower() ? "vertical" : "horizontal", a.w.real() / (2.0 * kPi) - f1,
        a.t60(), m.own.prompt().t60(), eps_a.real(), eps_a.imag(), t0, t1, measured, plus.t60, minus.t60,
        predicted, weak);
    INFO("MIDI " << note);
    CHECK(sign_of(measured) == sign_of(predicted));
    CHECK(std::fabs(measured) > 0.3);
    CHECK(std::fabs(measured - predicted) < 0.1);
    for (const double t60 : {plus.t60, minus.t60}) CHECK(std::fabs(t60 / a.t60() - 1.0) < 0.05);
    if (note == 63) {
      CHECK(m.own.vertical_slower());
      CHECK(m.weak.vertical_slower());
      CHECK(sign_of(predicted) == -sign_of(m.own.eps_v().real()));
      CHECK(sign_of(predicted) == sign_of(m.rho));
    } else {
      CHECK_FALSE(m.own.vertical_slower());
      CHECK(widths < 2.0);
      CHECK(sign_of(predicted) == sign_of(m.own.eps_h().real()));
      CHECK(sign_of(m.eps.real()) != sign_of(m.own.eps_h().real()));
      CHECK(sign_of(weak) != sign_of(measured));
    }
  }
}

TEST_CASE(
    "measurements: the aftersound's tilt on all 88 keys, the engine against the pair at its own frequency",
    "[.][wire-tilt-88]") {
  // ./test_wire "[wire-tilt-88]": every key of the stand-in as the cases above measure it (one
  // string, h_f = +-0.05, the horizontal string's first-mode energy over 0.5 s), the window
  // where the aftersound should lead the prompt by 45 dB (the weak pair's start levels in that
  // string, the T60s of the pair at its own frequencies), from 1 s and at most 20 s. Keys whose
  // two modes decay within 5% of each other have no distinct aftersound and are not compared.
  // On spruce_fixture.hpp's data, as the cases above.
  OwnedStandin ob(bdsmtest::spruce_standin());
  const bdsm::BoardDescription d = ob.board.description();
  const PairBoard pb(d, kFs);
  int compared = 0, sign_agrees = 0, within_025 = 0, capped = 0;
  std::vector<int> no_distinct, sign_misses;
  double worst = 0.0;
  for (int note = 21; note <= 108; ++note) {
    const bdsm::BridgeKeySpec spec = bdsmtest::spruce_bridge_key(note, kFs);
    const PairModes m = pair_modes(pb, bdsm::board_segment_of_note(d, note),
                                   bdsm::StringKey<double>::polarized(spec.key, 0, 1));
    REQUIRE(m.converged);
    const PairMode &a = m.own.aftersound(), &p = m.own.prompt();
    const double predicted = a.tilt_gap_db();
    if (a.t60() < 1.05 * p.t60()) {
      no_distinct.push_back(note);
      std::printf("[wire-tilt-88] MIDI %3d: T60 %.2f / %.2f s, no distinct aftersound (pair %+.3f dB)\n",
                  note, a.t60(), p.t60(), predicted);
      continue;
    }
    // The start levels in the horizontal string (weak pair, e^T e normalization): A_k = e_k^T d.
    const PairMode &wa = m.weak.aftersound(), &wp = m.weak.prompt();
    double lead = 1e300;  // the aftersound's start level against the prompt's [dB], worse tilt
    for (const double hf : {0.05, -0.05}) {
      const std::complex<double> la = wa.amp(hf) / (wa.x * wa.x + wa.y * wa.y) * wa.y;
      const std::complex<double> lp = wp.amp(hf) / (wp.x * wp.x + wp.y * wp.y) * wp.y;
      lead = std::fmin(lead, 20.0 * std::log10(std::abs(la) / std::abs(lp)));
    }
    const double rate = 60.0 / p.t60() - 60.0 / a.t60();  // dB/s
    double t0 = std::fmax(1.0, (45.0 - lead) / rate);
    if (t0 > 20.0) {
      t0 = 20.0;
      ++capped;
    }
    const LateEnergy plus = engine_late(d, note, 0.05, t0, t0 + 0.5),
                     minus = engine_late(d, note, -0.05, t0, t0 + 0.5);
    const double measured = 10.0 * std::log10(plus.mean / minus.mean);
    ++compared;
    sign_agrees += sign_of(measured) == sign_of(predicted) ? 1 : 0;
    if (sign_of(measured) != sign_of(predicted)) sign_misses.push_back(note);
    within_025 += std::fabs(measured - predicted) < 0.25 ? 1 : 0;
    worst = std::fmax(worst, std::fabs(measured - predicted));
    std::printf(
        "[wire-tilt-88] MIDI %3d: the aftersound %s-like, T60 %.2f s (the prompt %.2f s, the engine %.2f s); "
        "%.1f-%.1f s: engine %+.3f dB, pair %+.3f dB, weak pair %+.3f dB; rho %+.3f\n",
        note, m.own.vertical_slower() ? "vertical" : "horizontal", a.t60(), p.t60(),
        0.5 * (plus.t60 + minus.t60), t0, t0 + 0.5, measured, predicted, m.weak.aftersound().tilt_gap_db(),
        m.rho);
  }
  std::printf(
      "[wire-tilt-88] %d keys compared (%zu without a distinct aftersound, %d windows at 20 s): the engine's "
      "sign\n"
      "               is the pair's on %d, within 0.25 dB on %d, worst %.3f dB\n",
      compared, no_distinct.size(), capped, sign_agrees, within_025, worst);
  CHECK(sign_misses.empty());
}

// ---------------------------------------------------------------------------------------
// The output: the board's radiation and the FDN, continuous across f_N

namespace {

/// Band powers of a signal by Welch (Hann, 8192 points, hop 4096), summed over the DFT bins in
/// each band [lo_i, hi_i).
std::vector<double> band_powers(const std::vector<double>& x, double fs, const std::vector<double>& lo,
                                const std::vector<double>& hi) {
  constexpr int kN = 8192, kHop = 4096;
  std::vector<double> win(kN);
  for (int i = 0; i < kN; ++i) win[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / kN);
  std::vector<double> p(lo.size(), 0.0);
  const double df = fs / kN;
  for (std::size_t b = 0; b < lo.size(); ++b) {
    const int k0 = static_cast<int>(std::ceil(lo[b] / df)), k1 = static_cast<int>(std::ceil(hi[b] / df));
    for (int k = k0; k < k1; ++k) {
      const std::complex<double> step = std::polar(1.0, -2.0 * kPi * k / kN);
      for (std::size_t at = 0; at + kN <= x.size(); at += kHop) {
        std::complex<double> rot(1.0, 0.0), acc(0.0, 0.0);
        for (int i = 0; i < kN; ++i) {
          acc += win[static_cast<std::size_t>(i)] * x[at + static_cast<std::size_t>(i)] * rot;
          rot *= step;
        }
        p[b] += std::norm(acc);
      }
    }
  }
  return p;
}

struct ContinuityRun {
  std::vector<double> board[2], fdn[2];
  double gain[2] = {};
};

/// The stand-in's bridge with its 32 elements and the 32-line network, every port in `ports`
/// driven by independent white force noise (1 N rms) for `seconds`; the mics' board and FDN
/// parts after a 0.5 s start.
ContinuityRun continuity_run(const std::vector<int>& ports, double seconds) {
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  bdsm::HighBandElement el[64];
  const int ne = bdsm::default_high_band(d, kFs, el);
  REQUIRE(ne == 32);
  bdsm::FdnTailParams p = bdsm::bridge_key_fdn_defaults();
  p.board.modal_density_per_hz = d.modal_density_per_hz;
  p.board.loss_factor = d.loss_factor;
  p.board.modal_cutoff_hz = d.band_edge_hz;
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d, ne) +
                        bdsm::HighBandTail<double>::required_bytes(d.modal_density_per_hz, kFs));
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(arena, d, kFs, std::span<const bdsm::HighBandElement>(el, 32)) == bdsm::Status::ok);
  auto tail = std::make_unique<bdsm::HighBandTail<double>>();
  REQUIRE(tail->init(arena, ne, kFs, p) == bdsm::Status::ok);
  ContinuityRun r;
  for (int j = 0; j < 2; ++j)
    r.gain[j] = bdsm::high_band_mic_gain(d, j, tail->network().modal_density_per_hz());
  std::mt19937_64 rng(7);
  std::normal_distribution<double> nd(0.0, 1.0);
  std::vector<double> eff(32, 0.0);
  const int n0 = static_cast<int>(0.5 * kFs), n = static_cast<int>(seconds * kFs);
  for (int k = 0; k < n0 + n; ++k) {
    for (const int pt : ports) eff[static_cast<std::size_t>(pt)] = nd(rng);
    br.board().free_pass(nullptr);
    br.board().apply<false>(eff.data());
    br.drive_fdn(*tail);
    tail->step();
    double pr[bdsm::kMaxBoardMics] = {};
    br.radiate(pr);
    if (k < n0) continue;
    for (int j = 0; j < 2; ++j) {
      r.board[j].push_back(pr[j]);
      r.fdn[j].push_back(r.gain[j] * tail->out(j));
    }
  }
  return r;
}

}  // namespace

// Claim: TwoAxisBridge's drive and radiation on copies of a step's board rows (the elements' drives; the
// mode velocities, copy_velocities) give the live calls' bits, whatever the board does after the copies
// were taken: what a trailing output unit needs, which runs a sample's outputs while the board steps on
// (ADR-0003 4.9). Method: two bridges with their 32 elements under the same white forces on every port
// for 400 steps; one drives and radiates live after each step, the other from the copies of the step
// before, after its board has moved on; each sample's high-passed drives, their energy and both mics'
// pressures compared by their bits, in float (under flush-to-zero too) and double.
TEMPLATE_TEST_CASE("the drive and the radiation on copies of a step's board rows give the live calls' bits",
                   "[wire][output]", float, double) {
  using T = TestType;
  const bool ftz = GENERATE(false, true);
  INFO("flush-to-zero " << ftz);
  std::optional<bdsm::DenormalGuard> guard;
  if (ftz) guard.emplace();
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  bdsm::HighBandElement el[64];
  const int ne = bdsm::default_high_band(d, kFs, el);
  REQUIRE(ne == 32);
  const std::span<const bdsm::HighBandElement> elements(el, 32);
  bdsm::HeapArena arena(2 * bdsm::TwoAxisBridge<T>::required_bytes(d, ne) + 2 * bdsm::Arena::kAlign);
  bdsm::TwoAxisBridge<T> live, late;
  REQUIRE(live.init(arena, d, kFs, elements) == bdsm::Status::ok);
  REQUIRE(late.init(arena, d, kFs, elements) == bdsm::Status::ok);
  const auto n = static_cast<std::size_t>(d.modes);
  constexpr int kSteps = 400;
  struct Sample {  // one sample's drives, their energy and the pressures
    double drive[32] = {};
    double energy = 0.0;
    double p[bdsm::kMaxBoardMics] = {};
  };
  std::vector<Sample> a(kSteps), b(kSteps);
  std::vector<T> v(n);
  std::vector<double> u(32), eff(32);
  std::mt19937_64 rng(29);
  std::normal_distribution<double> nd(0.0, 1.0);
  const auto from_copies = [&](Sample& s) {
    bdsm::FrameDriveSink<double> sink{s.drive, 32};
    late.drive_fdn(std::span<const double>(u), sink);
    s.energy = late.drive().last_energy();
    late.radiate(std::span<const T>(v), s.p);
  };
  for (int k = 0; k <= kSteps; ++k) {
    // In the second half, from rest, forces that leave float's velocities subnormal (flush-to-zero's case).
    for (double& e : eff) e = nd(rng) * (k < kSteps / 2 ? 1.0 : 1e-38);
    if (k == kSteps / 2)
      for (bdsm::TwoAxisBridge<T>* br : {&live, &late}) br->board().clear();
    for (bdsm::TwoAxisBridge<T>* br : {&live, &late}) {
      br->board().free_pass(nullptr);
      br->board().template apply<false>(eff.data());
    }
    if (k > 0) from_copies(b[static_cast<std::size_t>(k - 1)]);  // the board has moved on
    if (k == kSteps) break;
    Sample& s = a[static_cast<std::size_t>(k)];
    bdsm::FrameDriveSink<double> sink{s.drive, 32};
    live.drive_fdn(sink);
    s.energy = live.drive().last_energy();
    live.radiate(s.p);
    late.copy_velocities(std::span<T>(v));
    const std::span<const double> row = late.board().element_drive_row();
    REQUIRE(row.size() == u.size());
    std::copy(row.begin(), row.end(), u.begin());
  }
  int differing = 0;
  double loudest = 0.0;
  for (int k = 0; k < kSteps; ++k) {
    const Sample& x = a[static_cast<std::size_t>(k)];
    const Sample& y = b[static_cast<std::size_t>(k)];
    differing += std::memcmp(&x, &y, sizeof(Sample)) == 0 ? 0 : 1;
    loudest = std::fmax(loudest, std::fabs(x.p[0]));
  }
  CHECK(differing == 0);
  CHECK(loudest > 0.0);
}

TEST_CASE("the FDN's level continues the board's radiation across f_N", "[wire][output]") {
  // Broadband force noise on the bridge: below f_N the mics hear the board's modes, above it the
  // network, at the level the calibration rule (high_band_mic_gain) gives. Third-octave bands
  // just below and just above f_N: the step between them, and the board's own slope below.
  const double fn = 1500.0;
  std::vector<double> lo, hi;
  for (int m = -3; m < 3; ++m) {
    lo.push_back(fn * std::exp2(m / 3.0));
    hi.push_back(fn * std::exp2((m + 1) / 3.0));
  }
  struct Drive {
    const char* name;
    std::vector<int> ports;
  };
  std::vector<int> vertical, all, c4;
  for (int p = 0; p < 16; ++p) vertical.push_back(p);
  for (int p = 0; p < 32; ++p) all.push_back(p);
  {
    OwnedStandin ob;
    const int k = ob.board.segment_of_note(60);
    c4 = {k, 16 + k};
  }
  for (const Drive& dr : {Drive{"every vertical port", vertical}, Drive{"all 32 ports", all},
                          Drive{"C4's segment, both axes", c4}}) {
    const ContinuityRun r = continuity_run(dr.ports, 3.0);
    for (int j = 0; j < 2; ++j) {
      std::vector<double> sum(r.board[j].size());
      for (std::size_t i = 0; i < sum.size(); ++i) sum[i] = r.board[j][i] + r.fdn[j][i];
      const std::vector<double> pb = band_powers(r.board[j], kFs, lo, hi);
      const std::vector<double> pf = band_powers(r.fdn[j], kFs, lo, hi);
      const std::vector<double> ps = band_powers(sum, kFs, lo, hi);
      std::printf("[wire] continuity, %s, mic %d (gain %.4g Pa/sqrt(W)): third-octave levels [dB]\n", dr.name,
                  j, r.gain[j]);
      for (std::size_t b = 0; b < lo.size(); ++b)
        std::printf("    %6.0f-%6.0f Hz: board %7.2f, FDN %7.2f, sum %7.2f\n", lo[b], hi[b],
                    10.0 * std::log10(pb[b]), 10.0 * std::log10(pf[b]), 10.0 * std::log10(ps[b]));
      const double step = 10.0 * std::log10(ps[3] / ps[2]);
      const double slope = 10.0 * std::log10(pb[2] / pb[1]);
      // The sum alone cannot pin the network's level: above f_N the board's modes still radiate
      // (mass-controlled) about as loud as the network. So also, two-sided: the network's part
      // just above f_N against the board's part just below (the residual, -0.7 to -3.2 dB here, is
      // the high-pass and the element near f_N).
      const double handover = 10.0 * std::log10(pf[3] / pb[2]);
      std::printf(
          "    step at f_N: %+.2f dB (the board's slope below: %+.2f dB per third-octave); the FDN "
          "above against the board below: %+.2f dB\n",
          step, slope, handover);
      CHECK(std::fabs(step) < 6.0);
      CHECK(std::fabs(handover) < 4.0);
    }
  }
}

namespace {

/// The field invalid_field names, or "(none)".
std::string field_name(const char* field) { return field != nullptr ? field : "(none)"; }

/// Largest |sample| of both channels after a velocity-90 strike, over n samples.
double strike_peak(bdsm::BridgeKey<double>& key, int n) {
  REQUIRE(key.strike_velocity(90.0));
  std::vector<float> o0(static_cast<std::size_t>(n)), o1(static_cast<std::size_t>(n));
  key.process(o0.data(), o1.data(), n);
  double peak = 0.0;
  for (std::size_t i = 0; i < o0.size(); ++i)
    peak = std::fmax(peak,
                     std::fmax(std::fabs(static_cast<double>(o0[i])), std::fabs(static_cast<double>(o1[i]))));
  return peak;
}

}  // namespace

TEST_CASE("a key heard through the mics needs a board with mics", "[wire][output]") {
  // On a board without mics the mics output has nothing to hear: radiate() writes nothing and
  // high_band_mic_gain is 0, so both channels were exact zeros while the 32-line network ran.
  // Such a key is refused, naming "output"; the volume proxy still builds on it.
  const bdsm::SyntheticBoardSpec sspec;
  bdsm::HeapArena barena(bdsm::SyntheticBoard::required_bytes(sspec));
  bdsm::SyntheticBoard sb;
  REQUIRE(sb.init(barena, sspec) == bdsm::Status::ok);
  OwnedStandin ob;
  bdsm::BoardDescription bare = ob.board.description();  // the stand-in with its mics removed
  bare.mics = 0;
  bare.mic_accel = {};
  bare.mic_vel = {};
  const int n = static_cast<int>(0.2 * kFs);
  for (const bdsm::BoardDescription& d : {sb.description(), bare}) {
    REQUIRE(d.mics == 0);
    REQUIRE(bdsm::invalid_board_field(d, kFs) == nullptr);
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    REQUIRE(spec.output == bdsm::BridgeKeyOutput::mics);  // the default
    CHECK(field_name(bdsm::BridgeKey<double>::invalid_field(spec, d)) == "output");
    CHECK(field_name(bdsm::BridgeKey<float>::invalid_field(spec, d)) == "output");
    CHECK(bdsm::BridgeKey<double>::required_bytes(spec, d) == 0);
    spec.output = bdsm::BridgeKeyOutput::volume_velocity;
    REQUIRE(bdsm::BridgeKey<double>::invalid_field(spec, d) == nullptr);
    const std::size_t bytes = bdsm::BridgeKey<double>::required_bytes(spec, d);
    REQUIRE(bytes > 0);
    {
      bdsm::BridgeKeySpec mics = spec;
      mics.output = bdsm::BridgeKeyOutput::mics;
      bdsm::HeapArena arena(bytes);
      auto key = std::make_unique<bdsm::BridgeKey<double>>();
      CHECK(key->init(arena, mics, d) == bdsm::Status::invalid_argument);
      CHECK_FALSE(key->ready());
    }
    OwnedKey<double> k(spec, d);
    const double peak = strike_peak(*k.key, n);
    std::printf("[wire] a board without mics (%d modes), volume proxy: peak %.3g\n", d.modes, peak);
    CHECK(peak > 0.0);
  }
  // A board with mics: the mics output builds and sounds.
  OwnedKey<double> k(bdsm::default_bridge_key(60, kFs));
  REQUIRE(k.key->bridge().mics() == 2);
  CHECK(strike_peak(*k.key, n) > 0.0);
}

TEST_CASE("the mics output: an ff C4 peaks at about -7.3 dBFS; the proxy keeps output_gain",
          "[wire][output]") {
  // The mics' pressure [Pa] went out through StringKey's output_gain (4.0, calibrated for M2's
  // board velocity in m/s): an ff C4 peaked at +14.9 dBFS. The mics have their own placeholder
  // gain now (BridgeKeySpec::mic_gain_per_pa, full scale per pascal); the volume-velocity proxy
  // keeps output_gain.
  const int n = static_cast<int>(0.3 * kFs);  // the peak comes in the first 40 ms
  auto ff_peak = [n](auto tag) {
    using T = decltype(tag);
    OwnedKey<T> k(bdsm::default_bridge_key(60, kFs));
    REQUIRE(k.key->spec().key.unison == 3);
    REQUIRE(k.key->strike_velocity(127));
    std::vector<float> o0(static_cast<std::size_t>(n)), o1(static_cast<std::size_t>(n));
    k.key->process(o0.data(), o1.data(), n);
    double peak = 0.0;
    for (std::size_t i = 0; i < o0.size(); ++i)
      peak = std::fmax(
          peak, std::fmax(std::fabs(static_cast<double>(o0[i])), std::fabs(static_cast<double>(o1[i]))));
    return 20.0 * std::log10(peak);
  };
  const double dbfs = ff_peak(float{}), dbfs_d = ff_peak(double{});
  std::printf("[wire] ff C4 (velocity 127, unison 3) through the mics: peak %+.2f dBFS (double key %+.2f)\n",
              dbfs, dbfs_d);
  CHECK(dbfs > -8.5);
  CHECK(dbfs < -6.5);
  CHECK(std::fabs(dbfs_d - dbfs) < 0.05);
  // The proxy: output_gain times the volume velocity on both channels.
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
  spec.output = bdsm::BridgeKeyOutput::volume_velocity;
  CHECK(spec.key.output_gain == 4.0);
  auto proxy = [&](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    OwnedKey<T> k(spec);
    REQUIRE(k.key->strike_velocity(127));
    std::vector<float> o0(static_cast<std::size_t>(n)), o1(static_cast<std::size_t>(n)),
        vol(static_cast<std::size_t>(n));
    bdsm::BridgeKeyTelemetry tel;
    tel.volume = vol.data();
    k.key->process(o0.data(), o1.data(), n, &tel);
    double worst = 0.0, peak = 0.0;
    for (std::size_t i = 0; i < o0.size(); ++i) {
      const double want = spec.key.output_gain * static_cast<double>(vol[i]);
      worst = std::fmax(worst, std::fabs(static_cast<double>(o0[i]) - want) / (std::fabs(want) + 1e-30));
      peak = std::fmax(peak, std::fabs(want));
      CHECK(o1[i] == o0[i]);
    }
    CHECK(peak > 0.0);
    CHECK(worst < 1e-6);
  };
  proxy(double{});
  proxy(float{});
}

TEST_CASE("the proxy skips radiate() unless the mics' radiation is recorded; the recording stays exact",
          "[wire][output]") {
  // With output = volume_velocity the mics are not heard, so radiate() runs only on calls that
  // record the radiation telemetry. It carries the previous step's velocities, so a call that
  // records after calls that skipped it must start from the carry radiate() would have held:
  // key B records on every other block, key A on every block, key C never; their outputs agree
  // to the bit, and B's recordings are A's.
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
  spec.output = bdsm::BridgeKeyOutput::volume_velocity;
  OwnedKey<double> a(spec), b(spec), c(spec);
  for (auto* k : {&a, &b, &c}) REQUIRE(k->key->strike_velocity(100));
  constexpr int kBlock = 480, kBlocks = 6;
  std::vector<float> ra[2], rb[2];
  for (auto& v : ra) v.assign(kBlock, 0.0f);
  for (auto& v : rb) v.assign(kBlock, 0.0f);
  std::vector<float> oa(kBlock), ob(kBlock), oc(kBlock);
  int compared = 0;
  for (int blk = 0; blk < kBlocks; ++blk) {
    bdsm::BridgeKeyTelemetry ta, tb;
    ta.radiation[0] = ra[0].data();
    ta.radiation[1] = ra[1].data();
    const bool record = blk % 2 == 1;
    if (record) {
      tb.radiation[0] = rb[0].data();
      tb.radiation[1] = rb[1].data();
    }
    a.key->process(oa.data(), kBlock, &ta);
    b.key->process(ob.data(), kBlock, &tb);
    c.key->process(oc.data(), kBlock);
    INFO("block " << blk);
    CHECK(ob == oa);
    CHECK(oc == oa);
    if (record) {
      CHECK(rb[0] == ra[0]);
      CHECK(rb[1] == ra[1]);
      ++compared;
    }
  }
  CHECK(compared == kBlocks / 2);
  CHECK(*std::max_element(ra[0].begin(), ra[0].end()) > 0.0f);
}

TEST_CASE("each mic's channel is its own radiation plus its own FDN tap at the calibrated gain",
          "[wire][output]") {
  // The mics output's channel j is mic_gain_per_pa (p_j + y_j): p_j the board's radiation at
  // mic j, y_j = fdn_gain(j) times the network's tap j. Sample by sample on C7 (one string),
  // where the network carries about a third of mic 0's energy: each FDN part against its own
  // tap, each channel against its own mic's parts (the telemetry's, before the gain), to 1e-10
  // of the part's energy. The two parts differ by far more than that, so a channel that drops
  // its FDN part, or takes the other mic's, fails.
  auto run = [](auto tag) {
    using T = decltype(tag);
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(96, kFs);
    spec.key.unison = 1;
    OwnedKey<T> k(spec);
    bdsm::BridgeKey<T>& key = *k.key;
    REQUIRE(key.tail().ready());
    REQUIRE(key.strike_velocity(90));
    const double g = spec.mic_gain_per_pa;
    double resid[2] = {}, part[2] = {}, other = 0.0;
    int tap_off = 0;
    for (int s = 0; s < static_cast<int>(0.1 * kFs); ++s) {
      float o[2] = {}, rad[2] = {}, fdn[2] = {};
      bdsm::BridgeKeyTelemetry tel;
      for (int j = 0; j < 2; ++j) {
        tel.radiation[j] = &rad[j];
        tel.fdn[j] = &fdn[j];
      }
      key.process(&o[0], &o[1], 1, &tel);
      for (int j = 0; j < 2; ++j) {
        tap_off += fdn[j] == static_cast<float>(key.fdn_gain(j) * key.tail().out(j)) ? 0 : 1;
        const double e =
            static_cast<double>(o[j]) - g * (static_cast<double>(rad[j]) + static_cast<double>(fdn[j]));
        resid[j] += e * e;
        const double y = g * static_cast<double>(fdn[j]);
        part[j] += y * y;
      }
      const double d01 = g * (static_cast<double>(fdn[0]) - static_cast<double>(fdn[1]));
      other += d01 * d01;
    }
    std::printf(
        "[wire] mics output (%s, C7): channel residual %.1e / %.1e of each FDN part; the parts' "
        "difference %.2f of their mean energy\n",
        sizeof(T) == 4 ? "float" : "double", resid[0] / part[0], resid[1] / part[1],
        other / (0.5 * (part[0] + part[1])));
    CHECK(tap_off == 0);
    CHECK(part[0] > 0.0);
    CHECK(part[1] > 0.0);
    CHECK(resid[0] < 1e-10 * part[0]);
    CHECK(resid[1] < 1e-10 * part[1]);
    CHECK(other > 1e-3 * (part[0] + part[1]));
  };
  run(double{});
  run(float{});
}

namespace {

/// What a key spec gets on board d: the field invalid_field names, required_bytes, and init's
/// status in an arena with room for the key and its network whatever required_bytes says (so
/// that init's own refusal shows, not the arena's); the network's lines and total delay.
struct KeyBuild {
  std::string field;
  std::size_t bytes = 0;
  bdsm::Status status = bdsm::Status::ok;
  bool ready = false;
  int lines = 0;
  int total = 0;
  double spread = 0.0;    ///< the spread its line lengths use
  std::vector<int> lens;  ///< its line lengths
};

template <class T>
KeyBuild build_key(const bdsm::BridgeKeySpec& spec, const bdsm::BoardDescription& d) {
  KeyBuild b;
  b.field = field_name(bdsm::BridgeKey<T>::invalid_field(spec, d));
  b.bytes = bdsm::BridgeKey<T>::required_bytes(spec, d);
  bdsm::BridgeKeySpec bare = spec;
  bare.fdn = false;
  const std::size_t room = std::max(
      b.bytes, bdsm::BridgeKey<T>::required_bytes(bare, d) +
                   bdsm::HighBandTail<T>::required_bytes(d.modal_density_per_hz, spec.key.fs) + 4096);
  bdsm::HeapArena arena(room);
  auto key = std::make_unique<bdsm::BridgeKey<T>>();
  b.status = key->init(arena, spec, d);
  b.ready = key->ready();
  if (b.ready && key->tail().ready()) {
    const bdsm::FdnTail<T>& net = key->tail().network();
    b.lines = net.lines();
    b.total = net.total_delay();
    b.spread = net.length_spread();
    for (int i = 0; i < b.lines; ++i) b.lens.push_back(net.line_length(i));
  }
  return b;
}

}  // namespace

TEST_CASE("the default key builds from 16 to 96 kHz; invalid_field names fdn where init refuses it",
          "[wire][fdn]") {
  // bridge_key_fdn_defaults() asks for 32 lines at spread 0.5, which has a set of 32 distinct primes
  // summing to n fs at no total below 4108 samples and at every total from 4120: on the stand-in (n 0.0611
  // /Hz) from about 67.4 kHz. Below, the spread widens, and below 45.8 kHz the network gets
  // kMinNetworkSamples samples, more than n fs, which would be too few for 32 lines at any spread.
  // Where a network could not be built, invalid_field once passed the spec, required_bytes sized it and init
  // refused it (FdnTail::configure), so bdsmcore raised RuntimeError, not ValueError. The contract:
  // invalid_field names the field init refuses, or nullptr, and then required_bytes sizes the key and init
  // builds it.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  auto contract = [&](const bdsm::BridgeKeySpec& spec, const char* what) {
    const KeyBuild f = build_key<float>(spec, d);
    const KeyBuild g = build_key<double>(spec, d);
    std::printf(
        "[wire] %s at %.0f Hz: invalid_field %s, required_bytes %zu, init %d; network %d lines, "
        "total %d (n fs %.1f), spread %.2f\n",
        what, spec.key.fs, f.field.c_str(), f.bytes, static_cast<int>(f.status), f.lines, f.total,
        d.modal_density_per_hz * spec.key.fs, f.spread);
    for (const KeyBuild& b : {f, g}) {
      INFO(what << " at " << spec.key.fs << " Hz: invalid_field " << b.field << ", required_bytes " << b.bytes
                << ", init " << static_cast<int>(b.status));
      CHECK((b.field == "(none)") == (b.bytes > 0));
      CHECK((b.field == "(none)") == (b.status == bdsm::Status::ok));
      CHECK(b.ready == (b.status == bdsm::Status::ok));
      CHECK((b.status == bdsm::Status::ok || b.status == bdsm::Status::invalid_argument));
    }
    CHECK(f.field == g.field);
    CHECK(f.total == g.total);
    CHECK(f.spread == g.spread);
    CHECK(f.lens == g.lens);
    return f;
  };
  // The default key at the usual rates: it builds, its 32-line network at n fs or the least size. Its
  // lengths are fdn::line_lengths' at spread 0.5 where 0.5 has a set, else at the first wider spread on the
  // 0.01 grid that has one.
  for (const double fs : {16000.0, 22050.0, 24000.0, 32000.0, 44100.0, 48000.0, 64000.0, 96000.0}) {
    const KeyBuild b = contract(bdsm::default_bridge_key(60, fs), "the default key");
    CHECK(b.field == "(none)");
    CHECK(b.status == bdsm::Status::ok);
    CHECK(b.lines == 32);
    const int total =
        static_cast<int>(std::lround(std::fmax(d.modal_density_per_hz * fs, bdsm::kMinNetworkSamples)));
    CHECK(std::abs(b.total - total) <= bdsm::fdn::kLengthSlack);
    double want = -1.0;
    std::vector<int> m(32);
    for (int k = 0; k <= 40 && want < 0.0; ++k) {
      const double s =
          k == 0 ? 0.5 : std::min(0.5 + k * bdsm::fdn::kLengthSpreadStep, bdsm::fdn::kMaxLengthSpread);
      if (bdsm::fdn::line_lengths(total, s, 1, std::span<int>(m)) == bdsm::Status::ok) want = s;
    }
    INFO(fs << " Hz: spread " << b.spread << ", the grid's first " << want);
    CHECK(b.spread == want);
    CHECK(b.lens == m);
    if (fs <= 44100.0) CHECK(std::fabs(b.spread - 0.75) < 1e-12);
    if (fs == 48000.0) CHECK(std::fabs(b.spread - 0.73) < 1e-12);
    if (fs == 64000.0) CHECK(std::fabs(b.spread - 0.56) < 1e-12);
    if (fs == 96000.0) CHECK(b.spread == 0.5);
  }
  // With the spread held at 0.5 (max_length_spread 0) neither 2800 nor 2934 samples have a set: the key is
  // refused naming "fdn", and builds without the network.
  for (const double fs : {22050.0, 48000.0}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, fs);
    spec.fdn_params.max_length_spread = 0.0;
    CHECK(contract(spec, "spread 0.5 held").field == "fdn");
    spec.fdn = false;
    const KeyBuild b = contract(spec, "the key without its network");
    CHECK(b.status == bdsm::Status::ok);
    CHECK(b.lines == 0);
  }
  // Network parameters FdnTail refuses, at 48 kHz: each one names "fdn".
  for (int c = 0; c < 6; ++c) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    bdsm::FdnTailParams& p = spec.fdn_params;
    const char* what = "";
    switch (c) {
      case 0:
        p.length_spread = 0.95;
        what = "length_spread 0.95";
        break;
      case 1:
        p.sections = bdsm::fdn::kMaxSections + 1;
        what = "sections 13";
        break;
      case 2:
        p.fit_tolerance = 0.0;
        what = "fit_tolerance 0";
        break;
      case 3:
        p.floor_hz = 0.5 * kFs;
        what = "floor_hz at Nyquist";
        break;
      case 4:
        p.fit_hi_hz = 500.0;
        what = "fit_hi_hz below the band's low edge";
        break;
      default:
        p.fit_lo_hz = 1e-320;  // w_lo = 2 pi f / fs rounds to 0: the fit refuses
        what = "fit_lo_hz 1e-320";
        break;
    }
    CHECK(contract(spec, what).field == "fdn");
  }
  // At 22.05 kHz the key rings through its network and keeps the combined audit.
  {
    const double fs = 22050.0;
    OwnedKey<double> k(bdsm::default_bridge_key(60, fs));
    REQUIRE(k.key->tail().ready());
    REQUIRE(k.key->strike_velocity(90.0));
    const int n = static_cast<int>(0.15 * fs);
    std::vector<float> o0(static_cast<std::size_t>(n)), o1(static_cast<std::size_t>(n));
    k.key->process<true>(o0.data(), o1.data(), n);
    double peak = 0.0;
    for (int i = 0; i < n; ++i)
      peak = std::fmax(peak, std::fmax(std::fabs(static_cast<double>(o0[static_cast<std::size_t>(i)])),
                                       std::fabs(static_cast<double>(o1[static_cast<std::size_t>(i)]))));
    std::printf(
        "[wire] the default key at 22.05 kHz: peak %.3g, worst combined balance %.2e, FDN energy %.3g J\n",
        peak, k.key->max_balance_error(), k.key->fdn_energy());
    CHECK(peak > 0.0);
    CHECK(k.key->max_balance_error() < 1e-9);
    CHECK(k.key->fdn_energy() > 0.0);
  }
}

TEST_CASE("radiate() is the far field of the step's mean acceleration and velocity", "[wire][output]") {
  // ADR-0002 B22 (bridge.hpp): p_j = sum_n ra_jn (v+_n - v_n) fs + rv_jn (v+_n + v_n) / 2, v+ this
  // step's modal velocities and v the previous step's (0 after init or reset_radiation). The
  // velocities are set by hand over steps that carry, and the pressure is summed here term by
  // term from the description's weights.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  REQUIRE(d.mics == 2);
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(arena, d, kFs) == bdsm::Status::ok);
  REQUIRE(br.mics() == 2);
  const auto N = static_cast<std::size_t>(d.modes);
  std::mt19937_64 rng(11);
  std::normal_distribution<double> nd(0.0, 1e-3);
  std::vector<double> prev(N, 0.0), now(N);  // at rest before the first step
  double worst = 0.0, smallest_velocity_term = 1.0;
  for (int step = 0; step < 6; ++step) {
    if (step == 4) {  // forget the carry: this step starts from rest again
      br.reset_radiation();
      std::fill(prev.begin(), prev.end(), 0.0);
    }
    for (std::size_t m = 0; m < N; ++m) {
      now[m] = nd(rng);
      br.board().set_state(static_cast<int>(m), 0.0, now[m]);
    }
    double p[bdsm::kMaxBoardMics] = {};
    br.radiate(p);
    for (int j = 0; j < 2; ++j) {
      double accel = 0.0, vel = 0.0, size = 0.0;
      for (std::size_t m = 0; m < N; ++m) {
        const std::size_t i = static_cast<std::size_t>(j) * N + m;
        const double a = (now[m] - prev[m]) * kFs, v = 0.5 * (now[m] + prev[m]);
        accel += d.mic_accel[i] * a;
        vel += d.mic_vel[i] * v;
        size += std::fabs(d.mic_accel[i] * a) + std::fabs(d.mic_vel[i] * v);
      }
      worst = std::fmax(worst, std::fabs(p[j] - (accel + vel)) / size);
      smallest_velocity_term = std::fmin(smallest_velocity_term, std::fabs(vel) / size);
    }
    prev = now;
  }
  std::printf("[wire] radiate(): worst error %.2e of the terms' size; the velocity term >= %.2e of it\n",
              worst, smallest_velocity_term);
  CHECK(worst < 1e-12);
  CHECK(smallest_velocity_term > 1e-9);  // far above the tolerance: a dropped or flipped term shows
}

namespace {

/// The level rule's g_j = sqrt(n_net <eps_j>) on board d, computed here (ADR-0002 B22):
/// eps_jn = ((2 pi f_n ra_jn)^2 + rv_jn^2) / m_n, mode n's mean-square pressure at mic j per
/// joule; <.> the mean over the modes in [f_N 2^-octaves, f_N].
double level_rule(const bdsm::BoardDescription& d, int mic, double octaves, double n_net) {
  const auto N = static_cast<std::size_t>(d.modes);
  const double lo = d.band_edge_hz * std::exp2(-octaves);
  double sum = 0.0;
  int count = 0;
  for (std::size_t m = 0; m < N; ++m) {
    const double f = d.freq_hz[m];
    if (f < lo || f > d.band_edge_hz) continue;
    const std::size_t i = static_cast<std::size_t>(mic) * N + m;
    const double wa = 2.0 * kPi * f * d.mic_accel[i], rv = d.mic_vel[i];
    sum += (wa * wa + rv * rv) / d.mass_kg[m];
    ++count;
  }
  REQUIRE(count >= 10);
  return std::sqrt(n_net * sum / count);
}

}  // namespace

TEST_CASE("the FDN's gain at each mic is the level rule's sqrt(n_net <eps_j>) over the top third-octave",
          "[wire][output]") {
  // n_net is the network's realized total delay / fs; the band [f_N 2^-1/3, f_N] by default.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  OwnedKey<double> k(bdsm::default_bridge_key(60, kFs));
  OwnedKey<float> kf(bdsm::default_bridge_key(60, kFs));
  const bdsm::FdnTail<double>& net = k.key->tail().network();
  const double n_net = net.modal_density_per_hz();
  CHECK(n_net == static_cast<double>(net.total_delay()) / kFs);
  CHECK(std::fabs(n_net / d.modal_density_per_hz - 1.0) < 1e-3);
  // The calibration's parameters reach the key: level_scale multiplies, band_octaves picks the band.
  bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
  spec.fdn_calibration.level_scale = 0.5;
  spec.fdn_calibration.band_octaves = 1.0;
  OwnedKey<double> ks(spec);
  const double ks_net = ks.key->tail().network().modal_density_per_hz();
  for (int j = 0; j < 2; ++j) {
    const double g = level_rule(d, j, 1.0 / 3.0, n_net);
    std::printf("[wire] mic %d: FDN gain %.6f Pa/sqrt(W), the rule %.6f\n", j, k.key->fdn_gain(j), g);
    CHECK(std::fabs(k.key->fdn_gain(j) / g - 1.0) < 1e-12);
    CHECK(std::fabs(bdsm::high_band_mic_gain(d, j, n_net) / g - 1.0) < 1e-12);
    CHECK(kf.key->fdn_gain(j) == k.key->fdn_gain(j));
    CHECK(std::fabs(ks.key->fdn_gain(j) / (0.5 * level_rule(d, j, 1.0, ks_net)) - 1.0) < 1e-12);
  }
  CHECK(bdsm::high_band_mic_gain(d, 2, n_net) == 0.0);  // no such mic
  CHECK(bdsm::high_band_mic_gain(d, 0, 0.0) == 0.0);
}

TEST_CASE("an fdn_calibration the level rule cannot use is refused, naming it", "[wire][output]") {
  // level_scale of -1 or NaN, or band_octaves of 0, -1 or so small that [f_N 2^-b, f_N] holds
  // no bank mode, passed invalid_field, and init built a key whose network rang at gain 0 (or
  // NaN) at both mics. Now invalid_field names "fdn_calibration" wherever the network is built,
  // required_bytes is 0 and init refuses; where the network is off the calibration is unused.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  double top = 0.0;  // the bank's highest mode: the narrowest band that holds one ends there
  for (int m = 0; m < d.modes; ++m) top = std::fmax(top, d.freq_hz[static_cast<std::size_t>(m)]);
  REQUIRE(top < d.band_edge_hz);
  const double narrowest = std::log2(d.band_edge_hz / top);
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  struct Bad {
    const char* what;
    double level_scale, band_octaves;
  };
  const Bad bad[] = {{"level_scale -1", -1.0, 1.0 / 3.0},
                     {"level_scale NaN", nan, 1.0 / 3.0},
                     {"level_scale inf", inf, 1.0 / 3.0},
                     {"level_scale 2e6", 2.0e6, 1.0 / 3.0},
                     {"band_octaves 0", 1.0, 0.0},
                     {"band_octaves -1", 1.0, -1.0},
                     {"band_octaves NaN", 1.0, nan},
                     {"band_octaves inf", 1.0, inf},
                     {"band_octaves 1e-4 (no bank mode in the band)", 1.0, 1e-4},
                     {"band_octaves just short of the top mode", 1.0, 0.99 * narrowest}};
  auto refused = [&](auto tag, const bdsm::BridgeKeySpec& spec) {
    using T = decltype(tag);
    const KeyBuild b = build_key<T>(spec, d);
    CHECK(b.field == "fdn_calibration");
    CHECK(b.bytes == 0);
    CHECK(b.status == bdsm::Status::invalid_argument);
    CHECK_FALSE(b.ready);
  };
  for (const Bad& c : bad) {
    INFO(c.what);
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    spec.fdn_calibration.level_scale = c.level_scale;
    spec.fdn_calibration.band_octaves = c.band_octaves;
    refused(double{}, spec);
    refused(float{}, spec);
    spec.output = bdsm::BridgeKeyOutput::volume_velocity;  // the network still runs and reports its gain
    refused(double{}, spec);
    // Without the network (or without the elements that drive it) the calibration is unused.
    bdsm::BridgeKeySpec off = spec;
    off.fdn = false;
    CHECK(bdsm::BridgeKey<double>::invalid_field(off, d) == nullptr);
    off = spec;
    off.high_band = false;
    CHECK(bdsm::BridgeKey<double>::invalid_field(off, d) == nullptr);
  }
  // At the limits: level_scale 0 (the network silent at the mics, still in the audit) and the
  // bound 1e6; the narrowest band that holds the top mode; a band over the whole bank.
  struct Good {
    double level_scale, band_octaves;
  };
  for (const Good c :
       {Good{0.0, 1.0 / 3.0}, Good{1.0e6, 1.0 / 3.0}, Good{1.0, 1.01 * narrowest}, Good{1.0, 20.0}}) {
    INFO("level_scale " << c.level_scale << ", band_octaves " << c.band_octaves);
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    spec.fdn_calibration.level_scale = c.level_scale;
    spec.fdn_calibration.band_octaves = c.band_octaves;
    const KeyBuild b = build_key<double>(spec, d);
    CHECK(b.field == "(none)");
    CHECK(b.status == bdsm::Status::ok);
    OwnedKey<double> k(spec, d);
    for (int j = 0; j < 2; ++j) {
      const double g = k.key->fdn_gain(j);
      CHECK(std::isfinite(g));
      CHECK((c.level_scale == 0.0 ? g == 0.0 : g > 0.0));
    }
  }
  std::printf(
      "[wire] fdn_calibration: the top mode %.2f Hz, so band_octaves >= %.3e holds a mode below\n"
      "       f_N %.0f Hz\n",
      top, narrowest, d.band_edge_hz);
}

TEST_CASE("a joule in the network sounds at each mic like a joule in the board's top third-octave",
          "[wire][output]") {
  // The level rule as physics, each side measured through the code that renders it, per joule.
  // Board: each mode of [f_N 2^-1/3, f_N] rings alone on the bridge (no elements): radiate()'s
  // mean square over the bank's mean stored energy, averaged over the band's modes. Network: the
  // key's own 32-line FDN in a steady state, every line driven by white noise high-passed at
  // f_N (as the bridge's drive is): the mean square of fdn_gain(j) times tap j (the key's FDN
  // part at mic j) over the network's mean stored energy. The two agree within 0.5 dB: the
  // rule's premise (a unit-norm tap's mean square is E / n_net) holds to about 0.05 dB, and the
  // board side's discrete-time and damping terms stay below 0.1 dB.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  const auto N = static_cast<std::size_t>(d.modes);
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d));
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(arena, d, kFs) == bdsm::Status::ok);
  bdsm::ModalBank<double>& bank = br.board();
  const double lo = d.band_edge_hz * std::exp2(-1.0 / 3.0);
  constexpr int kRing = 512;  // at least 7 periods of the band's lowest mode
  double board_eps[2] = {};
  int count = 0;
  for (std::size_t m = 0; m < N; ++m) {
    if (d.freq_hz[m] < lo || d.freq_hz[m] > d.band_edge_hz) continue;
    double p[bdsm::kMaxBoardMics] = {};
    bank.set_state(static_cast<int>(m), 0.0, 1.0);
    br.radiate(p);  // carries this state's velocities into the first step
    double pp[2] = {}, e = 0.0;
    for (int s = 0; s < kRing; ++s) {
      bank.free_pass(nullptr);
      bank.apply<false>(nullptr);
      br.radiate(p);
      for (int j = 0; j < 2; ++j) pp[j] += p[j] * p[j];
      e += bank.energy();
    }
    for (int j = 0; j < 2; ++j) board_eps[j] += pp[j] / e;
    ++count;
    bank.set_state(static_cast<int>(m), 0.0, 0.0);
  }
  REQUIRE(count >= 10);
  OwnedKey<double> key(bdsm::default_bridge_key(60, kFs));
  bdsm::HighBandTail<double>& tail = key.key->tail();
  REQUIRE(tail.drive_channels() == 32);
  bdsm::HeapArena darena(bdsm::HighBandDrive<double>::required_bytes(32));
  bdsm::HighBandDrive<double> hp;
  REQUIRE(hp.init(darena, 32, d.band_edge_hz, kFs) == bdsm::Status::ok);
  std::mt19937_64 rng(5);
  std::normal_distribution<double> nd(0.0, 1.0);
  double u[32] = {};
  double yy[2] = {}, e = 0.0;
  int ne = 0;
  const int settle = static_cast<int>(0.5 * kFs), n = static_cast<int>(2.0 * kFs);
  for (int s = 0; s < settle + n; ++s) {
    for (double& x : u) x = nd(rng);
    hp.push(std::span<const double>(u, 32), tail);
    tail.step();
    if (s < settle) continue;
    for (int j = 0; j < 2; ++j) {
      const double y = key.key->fdn_gain(j) * tail.out(j);
      yy[j] += y * y;
    }
    if (s % 16 == 0) {
      e += tail.energy();
      ++ne;
    }
  }
  for (int j = 0; j < 2; ++j) {
    const double fdn = yy[j] / n / (e / ne), board = board_eps[j] / count;
    const double db = 10.0 * std::log10(fdn / board);
    std::printf(
        "[wire] mic %d: per joule, the network %.4g Pa^2/J, the board's top third-octave (%d modes) "
        "%.4g Pa^2/J: %+.3f dB\n",
        j, fdn, count, board, db);
    CHECK(std::fabs(db) < 0.5);
  }
}

// ---------------------------------------------------------------------------------------
// Measurements (hidden: ./test_wire "[wire-measure]"): ADR-0002 4.4's 88-key table and 5.5's
// in-band shares on the stand-in in the board frame, the pair analysis checked on the draft's
// geometry and against the engine at C4.

namespace {

struct KeyTable {
  double ratio_min = 1e300, ratio_max = 0.0, level_min = 1e300, level_max = -1e300;
  std::vector<double> ratio, level, sv, sh;
  int below_15 = 0, over_40 = 0, over_60 = 0;
};

KeyTable key_table(const PairBoard& pb, const bdsm::BoardDescription& d, double hf, int output,
                   std::vector<PairResult>* rows = nullptr) {
  KeyTable t;
  for (int note = 21; note <= 108; ++note) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, pb.fs);
    const int seg = bdsm::board_segment_of_note(d, note);
    const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 0);
    const PairResult r = pair_analysis(pb, seg, sp, hf, output);
    if (rows != nullptr) rows->push_back(r);
    const double ratio = r.t60_after / r.t60_prompt;
    t.ratio.push_back(ratio);
    t.level.push_back(r.level_db);
    t.sv.push_back(r.share_v);
    t.sh.push_back(r.share_h);
    t.ratio_min = std::min(t.ratio_min, ratio);
    t.ratio_max = std::max(t.ratio_max, ratio);
    t.level_min = std::min(t.level_min, r.level_db);
    t.level_max = std::max(t.level_max, r.level_db);
    if (ratio < 1.5) ++t.below_15;
    // Crossing level L_x = L_a T_a / (T_a - T_p): the aftersound becomes the louder stage that far
    // under the prompt's start (never when it decays as fast or faster).
    if (r.t60_after > r.t60_prompt) {
      const double lx = r.level_db * r.t60_after / (r.t60_after - r.t60_prompt);
      if (lx > -40.0) ++t.over_40;
      if (lx > -60.0) ++t.over_60;
    }
  }
  return t;
}

double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  const std::size_t n = v.size();
  return n % 2 == 1 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

void print_table(const char* name, const KeyTable& t) {
  std::printf(
      "[wire-measure] %s: aftersound/prompt T60 %.2f-%.2f (median %.2f), %d keys below 1.5; level at "
      "its start %.1f to %+.1f dB (median %.1f); overtakes above -40 / -60 dB: %d / %d keys\n",
      name, t.ratio_min, t.ratio_max, median(t.ratio), t.below_15, t.level_min, t.level_max, median(t.level),
      t.over_40, t.over_60);
}

/// A partial's stage: the envelope of x near f (complex demodulation, two 0.1 s boxcars),
/// fitted as a line in ln |z| over [t0, t1]: T60 and the amplitude extrapolated to t = 0.
struct Stage {
  double t60 = 0.0, amp0 = 0.0;
};
Stage fit_stage(const std::vector<double>& x, double fs, double f, double t0, double t1) {
  const auto n = x.size();
  const auto M = static_cast<std::size_t>(0.1 * fs);
  std::vector<std::complex<double>> z(n), s1(n), s2(n);
  for (std::size_t i = 0; i < n; ++i)
    z[i] = x[i] * std::polar(1.0, -2.0 * kPi * f * static_cast<double>(i) / fs);
  auto box = [M](const std::vector<std::complex<double>>& in, std::vector<std::complex<double>>& out) {
    std::complex<double> acc = 0.0;
    for (std::size_t i = 0; i < in.size(); ++i) {
      acc += in[i];
      if (i >= M) acc -= in[i - M];
      out[i] = acc / static_cast<double>(M);
    }
  };
  box(z, s1);
  box(s1, s2);
  const double delay = static_cast<double>(M - 1) / fs;  // two boxcars of M: (M - 1) samples
  double sx = 0, sy = 0, sxx = 0, sxy = 0, m = 0;
  for (std::size_t i = 2 * M; i < n; i += 240) {
    const double t = static_cast<double>(i) / fs - delay;
    if (t < t0 || t > t1) continue;
    const double y = std::log(std::abs(s2[i]));
    sx += t;
    sy += y;
    sxx += t * t;
    sxy += t * y;
    m += 1;
  }
  const double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx);
  const double icpt = (sy - slope * sx) / m;
  return {6.907755278982137 / -slope, 2.0 * std::exp(icpt)};
}

}  // namespace

TEST_CASE("measurements: the 88-key table, the in-band shares, the pair against the engine",
          "[.][wire-measure]") {
  // The draft's geometry first: the pair analysis against ADR-0002 4.4's eigen-analysis.
  {
    const bdsm::SyntheticBoardSpec spec;
    bdsm::HeapArena barena(bdsm::SyntheticBoard::required_bytes(spec));
    bdsm::SyntheticBoard sb;
    REQUIRE(sb.init(barena, spec) == bdsm::Status::ok);
    const bdsm::BoardDescription d = sb.description();
    const PairBoard pb(d, kFs);
    const bdsm::BridgeKeySpec c4 = bdsm::default_bridge_key(60, kFs);
    const PairResult r =
        pair_analysis(pb, sb.segment_of_note(60), bdsm::StringKey<double>::polarized(c4.key, 0, 0), 0.05, -1);
    std::printf(
        "[wire-measure] draft geometry, C4, h_f +0.05: prompt %.2f s, aftersound %.2f s, %.1f dB, rho %+.3f "
        "(ADR-0002 4.4: 3.53 s, 10.27 s, -33.5 dB; the engine, step A1: 3.48 s, 10.27 s, -33.2 dB)\n",
        r.t60_prompt, r.t60_after, r.level_db, r.rho_modal);
    print_table(
        "draft geometry, h_f +0.05, volume velocity (ADR-0002 4.4, 0.0 cent: 0.67-10.23, median 2.16, "
        "18 keys; -60.1 to +14.6 dB, median -28.7; 27 / 43)",
        key_table(pb, d, 0.05, -1));
    print_table("draft geometry, h_f -0.05, volume velocity", key_table(pb, d, -0.05, -1));
  }
  // The stand-in, with the elements that the piano has on it.
  OwnedStandin ob;
  const bdsm::BoardDescription d = ob.board.description();
  const PairBoard pb(d, kFs, true, bdsm::default_bridge_key(60, kFs).high_band_rules);
  std::vector<PairResult> rows;
  const KeyTable plus = key_table(pb, d, 0.05, -1, &rows);
  print_table("stand-in, h_f +0.05, volume velocity", plus);
  print_table("stand-in, h_f -0.05, volume velocity", key_table(pb, d, -0.05, -1));
  print_table("stand-in, h_f +0.05, mic 0", key_table(pb, d, 0.05, 0));
  print_table("stand-in, h_f +0.05, mic 1", key_table(pb, d, 0.05, 1));
  print_table("stand-in, h_f -0.05, mic 0", key_table(pb, d, -0.05, 0));
  int rho_pos = 0;
  for (const PairResult& r : rows) rho_pos += r.rho_modal > 0.0 ? 1 : 0;
  std::printf("[wire-measure] stand-in: rho at the key's own f1 positive on %d of 88 keys\n", rho_pos);
  std::printf(
      "[wire-measure] per key (stand-in, h_f +0.05, volume velocity): note f1 rho T60p T60a L_a share_v "
      "share_h\n");
  for (std::size_t i = 0; i < rows.size(); ++i)
    std::printf("    %3d %8.2f %+6.3f %6.2f %6.2f %+6.1f %5.1f%% %5.1f%%\n", static_cast<int>(21 + i),
                rows[i].f_hz, rows[i].rho_modal, rows[i].t60_prompt, rows[i].t60_after, rows[i].level_db,
                100.0 * rows[i].share_v, 100.0 * rows[i].share_h);
  // ADR-0002 5.5's in-band shares over the keys with f1 < f_N.
  std::vector<double> sv, sh;
  double max_v = 0.0, max_h = 0.0;
  for (const PairResult& r : rows) {
    if (!(r.f_hz < d.band_edge_hz)) continue;
    sv.push_back(r.share_v);
    sh.push_back(r.share_h);
    max_v = std::max(max_v, r.share_v);
    max_h = std::max(max_h, r.share_h);
  }
  std::printf(
      "[wire-measure] in-band shares (f1 < f_N, %zu keys): C4 %.1f%% / %.1f%%, C6 %.1f%% / %.1f%%, median "
      "%.1f%% / %.1f%%, max %.1f%% / %.1f%% (vertical / horizontal; I5's tables: C4 2.1 / 18.4, C6 54.4 / "
      "35.8, median 3.9 / 20.0, max 59.7 / 76.7)\n",
      sv.size(), 100.0 * rows[39].share_v, 100.0 * rows[39].share_h, 100.0 * rows[63].share_v,
      100.0 * rows[63].share_h, 100.0 * median(sv), 100.0 * median(sh), 100.0 * max_v, 100.0 * max_h);
  // The engine at C4, one string, both tilts: the stages at the volume velocity and mic 0.
  for (const double hf : {0.05, -0.05}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, kFs);
    spec.key.unison = 1;
    spec.key.hammer.horizontal_fraction = hf;
    OwnedKey<double> ok(spec);
    const int n = static_cast<int>(16.0 * kFs);
    std::vector<float> mic(static_cast<std::size_t>(n)), vol(static_cast<std::size_t>(n));
    bdsm::BridgeKeyTelemetry tel;
    tel.volume = vol.data();
    REQUIRE(ok.key->strike_velocity(90));
    ok.key->process(mic.data(), n, &tel);
    const PairResult pr =
        pair_analysis(pb, ok.key->segment(), bdsm::StringKey<double>::polarized(spec.key, 0, 0), hf, -1);
    const PairResult pm0 =
        pair_analysis(pb, ok.key->segment(), bdsm::StringKey<double>::polarized(spec.key, 0, 0), hf, 0);
    for (int which = 0; which < 2; ++which) {
      const std::vector<float>& src = which == 0 ? vol : mic;
      const std::vector<double> x(src.begin(), src.end());
      const Stage early = fit_stage(x, kFs, pr.f_hz, 0.05, 1.0);
      const Stage late = fit_stage(x, kFs, pr.f_hz, 10.0, 15.5);
      const double level = 20.0 * std::log10(late.amp0 / early.amp0);
      const PairResult& ref = which == 0 ? pr : pm0;
      std::printf(
          "[wire-measure] engine, stand-in C4, h_f %+.2f, %s: prompt %.2f s, aftersound %.2f s, %.1f dB "
          "(pair: %.2f s, %.2f s, %.1f dB)\n",
          hf, which == 0 ? "volume velocity" : "mic 0", early.t60, late.t60, level, ref.t60_prompt,
          ref.t60_after, ref.level_db);
    }
  }
}

// ---------------------------------------------------------------------------------------
// ADR-0002 9.2 item 3 on the stand-in

TEST_CASE("the stand-in key: Y_H symmetric, pivots >= 1, T3 across a rank-one update",
          "[wire][algebra][T3]") {
  bdsm::BridgeKeySpec ks = bdsm::default_bridge_key(60, kFs);
  REQUIRE(ks.key.unison == 3);
  OwnedKey<double> ok(ks);
  bdsm::BridgeKey<double>& key = *ok.key;
  bdsm::Cluster<double>& cl = key.cluster();
  REQUIRE(cl.host_ports() == 2);
  const int k = key.segment();
  CHECK(cl.host_bank_port(0) == k);
  CHECK(cl.host_bank_port(1) == 16 + k);
  CHECK(cl.host_min_pivot() >= 1.0);
  double asym = 0.0, scale = 0.0;
  for (int a = 0; a < cl.host_ports(); ++a)
    for (int b = 0; b < cl.host_ports(); ++b) {
      asym = std::max(asym, std::fabs(cl.host_Y(a, b) - cl.host_Y(b, a)));
      scale = std::max(scale, std::fabs(cl.host_Y(a, b)));
    }
  CHECK(asym <= 1e-15 * scale);
  REQUIRE(key.strike_velocity(100));
  key.process<true>(nullptr, 4800);
  const double before = key.max_balance_error();
  // A parametric change (K_bb of one string up 10%), booked apart; the host follows by one
  // rank-one update and the combined balance stays exact.
  bdsm::CBString<double>& s = key.string(1, 0);
  s.set_boundary(s.boundary_mass(), 1.1 * s.boundary_stiffness());
  REQUIRE(s.prepare() == bdsm::Status::ok);
  const int changed[1] = {bdsm::BridgeKey<double>::string_index(1, 0)};
  REQUIRE(cl.update_string_impedances(changed) == bdsm::Status::ok);
  CHECK(cl.host_updates() == 1);
  CHECK(cl.host_min_pivot() >= 1.0);
  key.reset_balance_error();
  key.process<true>(nullptr, 4800);
  std::printf(
      "[wire] stand-in C4 unison 3: min pivot %.6f, worst T3 %.2e before and %.2e after a rank-one update\n",
      cl.host_min_pivot(), before, key.max_balance_error());
  CHECK(before < 1e-9);
  CHECK(key.max_balance_error() < 1e-9);
  CHECK(key.newton_failures() == 0);
}
