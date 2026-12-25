// High-band loading (ADR-0002 section 5, step A1 part 2; the tests of 9.3): the bilinear
// Kelvin-Voigt element, one-port elements in a bank, the default resistance R = 4M/n from the
// board, the exact audit of the absorbed energy, the FDN drive's high-pass, and the treble
// decay with and without the elements.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/synthetic_board.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kFN = 1500.0;

std::complex<double> kv_mobility(double R, double k, double m, double omega) {
  return 1.0 / std::complex<double>(R, omega * m - k / omega);
}

/// ADR-0002 5.3's element for R at fs: k_c = 2 pi f_N R, m_c = R / omega_w(16 kHz) with the
/// warped omega_w = 2 fs tan(pi 16 kHz / fs).
struct KV {
  double R = 0.0, k = 0.0, m = 0.0;
};
KV kv_defaults(double R, double fs) {
  return {R, 2.0 * kPi * kFN * R, R / (2.0 * fs * std::tan(kPi * 16000.0 / fs))};
}

/// The audit's sum for one bank: T * sum_i u_i^2, fused in element order.
double drive_energy(const bdsm::ModalBank<double>& b) {
  double s = 0.0;
  for (const double u : b.element_drive_row()) s = bdsm::fmadd(u, u, s);
  return b.step() * s;
}

/// The ADR draft's synthetic board, for the tests that check the draft's numbers.
struct OwnedSyntheticBoard {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::SyntheticBoard board;
  explicit OwnedSyntheticBoard(const bdsm::SyntheticBoardSpec& spec = {}) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::SyntheticBoard::required_bytes(spec));
    REQUIRE(board.init(*arena, spec) == bdsm::Status::ok);
  }
};

/// The board stand-in, BridgeKey's default board.
struct OwnedBoard {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::StandinBoard board;
  explicit OwnedBoard(const bdsm::BoardStandinSpec& spec = bdsm::default_board_standin()) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::StandinBoard::required_bytes(spec));
    REQUIRE(board.init(*arena, spec) == bdsm::Status::ok);
  }
};

}  // namespace

TEST_CASE("the bilinear Kelvin-Voigt element realizes R, k_c and m_c and the warped mobility",
          "[high_band][element]") {
  double worst_level = 0.0;
  double worst_mobility = 0.0;
  double min_re = 1e300;  // passivity (ADR-0002 5.5): Re Y_E > 0 at every frequency
  // ADR-0002 5.4: pole matching on the warped m_c realizes 0.497, 0.595, 0.925 R and 0.468,
  // 0.567, 0.917 k_c at 44.1, 48 and 96 kHz, whatever R.
  const double pole_matched_R[3] = {0.497, 0.595, 0.925};
  const double pole_matched_k[3] = {0.468, 0.567, 0.917};
  const double rates[3] = {44100.0, 48000.0, 96000.0};
  for (int r = 0; r < 3; ++r) {
    const double fs = rates[r];
    double min_resistive = 1e300;
    for (const double R : {377.0, 904.0, 265.0, 1.0, 5000.0}) {
      const KV e = kv_defaults(R, fs);
      const double k = e.k;
      const double m = e.m;
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_bilinear_mode(m, R, k, fs, c) == bdsm::Status::ok);
      const bdsm::PhysicalMode got = bdsm::realized_physical_mode(c, fs);
      worst_level = std::max({worst_level, std::fabs(got.damping / R - 1.0),
                              std::fabs(got.stiffness / k - 1.0), std::fabs(got.mass / m - 1.0)});
      for (int i = 0; i <= 400; ++i) {
        const double f = 20.0 * std::pow(0.49 * fs / 20.0, i / 400.0);
        const bdsm::Mobility y = bdsm::discrete_mobility(c, fs, f);
        const std::complex<double> yc = kv_mobility(R, k, m, 2.0 * fs * std::tan(kPi * f / fs));
        worst_mobility =
            std::max(worst_mobility, std::abs(std::complex<double>(y.re, y.im) - yc) / std::abs(yc));
        min_re = std::min(min_re, y.re);
      }
      for (double f = 1500.0; f <= 16000.0; f += 25.0)
        min_resistive = std::min(min_resistive, R * bdsm::discrete_mobility(c, fs, f).re);
      // Pole matching for comparison (why ADR-0002 Q6(c) chose the bilinear design).
      bdsm::ModeCoeffs pm_c;
      REQUIRE(bdsm::design_physical_mode(m, R, k, fs, pm_c) == bdsm::Status::ok);
      const bdsm::PhysicalMode pmr = bdsm::realized_physical_mode(pm_c, fs);
      CHECK(std::fabs(pmr.damping / R - pole_matched_R[r]) < 0.002);
      CHECK(std::fabs(pmr.stiffness / k - pole_matched_k[r]) < 0.002);
    }
    INFO("fs " << fs);
    CHECK(min_resistive >= 0.5);
    WARN("fs " << fs << ": min R Re Y_E over 1.5-16 kHz = " << min_resistive);
  }
  WARN("realized R, k_c, m_c: worst relative error "
       << worst_level << "; discrete against warped continuous mobility " << worst_mobility);
  CHECK(worst_level <= 1e-12);
  CHECK(worst_mobility <= 1e-12);
  CHECK(min_re > 0.0);
  // A lossless element is exactly lossless: delta = 0.
  bdsm::ModeCoeffs c0;
  REQUIRE(bdsm::design_bilinear_mode(2e-3, 0.0, 3.5e6, 48000.0, c0) == bdsm::Status::ok);
  CHECK(c0.delta == 0.0);
  CHECK(c0.damping == 0.0);
  // The design refuses what is not a passive element.
  CHECK(bdsm::design_bilinear_mode(0.0, 1.0, 1.0, 48000.0, c0) == bdsm::Status::invalid_argument);
  CHECK(bdsm::design_bilinear_mode(1.0, -1.0, 1.0, 48000.0, c0) == bdsm::Status::invalid_argument);
  CHECK(bdsm::design_bilinear_mode(1.0, 1.0, -1.0, 48000.0, c0) == bdsm::Status::invalid_argument);
  CHECK(bdsm::design_bilinear_mode(1.0, 1.0, 1.0, 0.0, c0) == bdsm::Status::invalid_argument);
}

TEST_CASE("one-port elements in a bank: Y0, flows, displacement, the exact audit and sleep",
          "[high_band][bank]") {
  constexpr double fs = 48000.0;
  constexpr int kModes = 5;
  constexpr int kPorts = 6;  // the generic kernels (more than four ports)
  for (const int ports : {kPorts, 3}) {
    INFO("ports " << ports);
    bdsmtest::OwnedBank<double> plain(kModes, ports, fs);
    bdsmtest::OwnedBank<double> with(kModes, ports, fs, 3);
    std::mt19937_64 rng(7);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (int n = 0; n < kModes; ++n) {
      bdsm::ModeCoeffs c;
      REQUIRE(bdsm::design_resonant_mode(90.0 + 211.0 * n, 4.0 + n, 0.02 + 0.01 * n, fs, c) ==
              bdsm::Status::ok);
      plain.bank.set_mode(n, c);
      with.bank.set_mode(n, c);
      for (int p = 0; p < ports; ++p) {
        const double w = u(rng);
        plain.bank.set_weight(p, n, w);
        with.bank.set_weight(p, n, w);
      }
    }
    // Two stacked elements on port 2, a lossless one on port 0.
    const int port_of[3] = {2, 2, 0};
    const double R_of[3] = {377.0, 120.0, 0.0};
    bdsm::ModeCoeffs ec[3];
    for (int i = 0; i < 3; ++i) {
      const KV e = kv_defaults(R_of[i] > 0.0 ? R_of[i] : 500.0, fs);
      REQUIRE(bdsm::design_bilinear_mode(e.m, R_of[i], e.k, fs, ec[i]) == bdsm::Status::ok);
      REQUIRE(with.bank.set_element(i, port_of[i], ec[i]) == bdsm::Status::ok);
    }
    CHECK(with.bank.set_element(3, 0, ec[0]) == bdsm::Status::invalid_argument);
    CHECK(with.bank.set_element(0, ports, ec[0]) == bdsm::Status::invalid_argument);
    plain.bank.prepare();
    with.bank.prepare();
    REQUIRE(with.bank.elements() == 3);
    // Y0: the dense sum, then y0_E on the element's diagonal, in element order; nothing else.
    for (int a = 0; a < ports; ++a)
      for (int b = 0; b < ports; ++b) {
        double want = plain.bank.Y0(a, b);
        if (a == b)
          for (int i = 0; i < 3; ++i)
            if (port_of[i] == a) want += with.bank.element_y0(i);
        CHECK(with.bank.Y0(a, b) == want);
      }
    // Random steps with external and solved efforts: f+ = f_free + Y0 e, the per-step balance,
    // the elements' part booked as T sum u^2 to the bit, the port displacement with q_E.
    double worst_balance = 0.0;
    double worst_prediction = 0.0;
    double ext[bdsm::ModalBank<double>::kMaxPorts] = {};
    double eff[bdsm::ModalBank<double>::kMaxPorts] = {};
    for (int step = 0; step < 3000; ++step) {
      for (int p = 0; p < ports; ++p) {
        ext[p] = (step % 7 == 0) ? u(rng) : 0.0;
        eff[p] = u(rng);
      }
      const double e0 = with.bank.energy();
      with.bank.free_pass(ext);
      with.bank.apply<true>(eff);
      const double e1 = with.bank.energy();
      const bdsm::BankStepAudit& au = with.bank.last_audit();
      const double scale = std::max({e0, e1, au.gross_work, 1e-30});
      worst_balance = std::max(worst_balance, std::fabs((e1 - e0) - (au.port_work - au.dissipated)) / scale);
      REQUIRE(au.element_dissipated == drive_energy(with.bank));
      REQUIRE(au.element_dissipated >= 0.0);
      REQUIRE(au.dissipated >= au.element_dissipated);
      for (int a = 0; a < ports; ++a) {
        double pred = with.bank.flow_free(a);
        double scale_a = std::fabs(pred);
        for (int b = 0; b < ports; ++b) {
          pred += with.bank.Y0(a, b) * eff[b];
          scale_a += std::fabs(with.bank.Y0(a, b) * eff[b]);
        }
        worst_prediction = std::max(worst_prediction, std::fabs(with.bank.flow_end(a) - pred) / scale_a);
      }
      if (step % 500 == 0) {
        double x = 0.0;
        for (int n = 0; n < kModes; ++n) x = bdsm::fmadd(with.bank.weight(2, n), with.bank.position(n), x);
        x += with.bank.element_position(0);
        x += with.bank.element_position(1);
        CHECK(with.bank.port_displacement(2) == x);
      }
    }
    WARN(ports << " ports: worst per-step balance " << worst_balance << ", worst |f+ - (f_free + Y0 e)| over "
               << "|f_free| + sum |Y0 e| " << worst_prediction);
    CHECK(worst_balance < 1e-13);
    CHECK(worst_prediction < 1e-13);
    // Sleep discards the elements with the modes.
    REQUIRE(with.bank.set_sleep(1e9, 0.0) == bdsm::Status::ok);
    with.bank.set_element_state(0, 1e-6, 2e-3);
    const double before = with.bank.energy();
    double el = 0.0;
    for (int i = 0; i < 3; ++i) el += with.bank.element_energy(i);
    REQUIRE(el > 0.0);
    const double discarded = with.bank.control_tick();
    CHECK(with.bank.asleep());
    CHECK(discarded == before);
    CHECK(with.bank.energy() == 0.0);
    for (int i = 0; i < 3; ++i) {
      CHECK(with.bank.element_velocity(i) == 0.0);
      CHECK(with.bank.element_position(i) == 0.0);
      CHECK(with.bank.element_drive(i) == 0.0);
    }
  }
}

TEST_CASE("an element in a bank has the designed discrete mobility, measured in time", "[high_band][bank]") {
  for (const double fs : {44100.0, 96000.0}) {
    bdsmtest::OwnedBank<double> ob(1, 1, fs, 1);
    bdsm::ModeCoeffs dummy;
    REQUIRE(bdsm::design_resonant_mode(100.0, 1.0, 1.0, fs, dummy) == bdsm::Status::ok);
    ob.bank.set_mode(0, dummy);  // weight 0 on the port: only the element moves it
    const KV e = kv_defaults(377.0, fs);
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_bilinear_mode(e.m, e.R, e.k, fs, c) == bdsm::Status::ok);
    REQUIRE(ob.bank.set_element(0, 0, c) == bdsm::Status::ok);
    ob.bank.prepare();
    for (const int cycles : {11, 60, 300, 1200}) {
      constexpr int kN = 4410;  // samples per window: an integer number of cycles
      const double f = fs * cycles / (kN * (fs / 44100.0));
      const int N = static_cast<int>(kN * (fs / 44100.0));
      ob.bank.clear();
      std::complex<double> acc(0.0, 0.0);
      for (int n = 0; n < 4 * N; ++n) {
        const double eff = std::cos(2.0 * kPi * f * n / fs);
        ob.bank.free_pass(nullptr);
        ob.bank.apply(&eff);
        const double vbar = 0.5 * (ob.bank.flow_now(0) + ob.bank.flow_end(0));
        if (n >= 3 * N) acc += vbar * std::polar(1.0, -2.0 * kPi * f * n / fs);
      }
      const std::complex<double> measured = 2.0 * acc / static_cast<double>(N);
      const bdsm::Mobility y = bdsm::discrete_mobility(c, fs, f);
      const std::complex<double> want(y.re, y.im);
      INFO("fs " << fs << ", f " << f);
      CHECK(std::abs(measured - want) / std::abs(want) < 1e-9);
      // ... and the drive is sqrt(R) vbar of the last step.
      CHECK(std::fabs(ob.bank.element_drive(0) -
                      std::sqrt(377.0) * 0.5 * (ob.bank.flow_now(0) + ob.bank.flow_end(0))) <=
            1e-15 * std::fabs(ob.bank.element_drive(0)) + 1e-300);
    }
  }
}

TEST_CASE("the board gives R = 4M/n, which predicts its mode count above f_N; the default elements",
          "[high_band][board]") {
  bdsm::SyntheticBoardSpec spec;
  OwnedSyntheticBoard ob(spec);
  const bdsm::BoardDescription d = ob.board.description();
  REQUIRE(bdsm::invalid_board_field(d, 48000.0) == nullptr);
  const double R = 4.0 * d.plate_mass_kg / d.modal_density_per_hz;
  bdsm::SyntheticBoardSpec to3k = spec;
  to3k.fmax_hz = 2.0 * spec.fmax_hz;
  const int count = bdsm::SyntheticBoard::mode_count(to3k) - bdsm::SyntheticBoard::mode_count(spec);
  const double predicted = d.modal_density_per_hz * spec.fmax_hz;
  WARN("R_v = 4M/n = " << R << " kg/s (n " << d.modal_density_per_hz
                       << " /Hz); modes in (f_N, 2 f_N]: " << count << ", predicted " << predicted);
  CHECK(std::fabs(R - 377.0) < 1.0);  // ADR-0002 5.1's stand-in value
  CHECK(std::fabs(predicted / count - 1.0) <= 0.05);
  CHECK(d.band_edge_hz == spec.fmax_hz);
  REQUIRE(d.kappa_hb.size() == 16);
  for (int k = 0; k < 16; ++k) {
    const double want = k < spec.bass_segments ? 1.424 : 0.417;  // adr0002-final/a1
    CHECK(std::fabs(d.kappa_hb[static_cast<std::size_t>(k)] - want) < 0.002);
  }
  bdsm::HighBandElement el[64];
  const int ne = bdsm::default_high_band(d, 48000.0, el);
  REQUIRE(ne == 32);
  for (int k = 0; k < 16; ++k) {
    const bdsm::HighBandElement& v = el[k];
    const bdsm::HighBandElement& h = el[16 + k];
    CHECK(v.segment == k);
    CHECK(v.axis == bdsm::BridgeAxis::vertical);
    CHECK(h.segment == k);
    CHECK(h.axis == bdsm::BridgeAxis::horizontal);
    CHECK(v.resistance_kg_s == 4.0 * d.plate_mass_kg / d.modal_density_per_hz);
    CHECK(h.resistance_kg_s == v.resistance_kg_s / d.kappa_hb[static_cast<std::size_t>(k)]);
    CHECK(std::fabs(h.resistance_kg_s - (k < spec.bass_segments ? 265.0 : 904.0)) < 2.0);
    CHECK(v.stiffness_n_m == 2.0 * kPi * kFN * v.resistance_kg_s);
    CHECK(v.mass_kg == v.resistance_kg_s / bdsm::warped_omega(16000.0, 48000.0));
    CHECK(bdsm::warped_omega(16000.0, 48000.0) == 2.0 * 48000.0 * std::tan(kPi * 16000.0 / 48000.0));
    CHECK(bdsm::invalid_high_band_element(v, 16) == nullptr);
    CHECK(bdsm::invalid_high_band_element(h, 16) == nullptr);
  }
  // Every value a parameter: the rules scale R (and k_c, m_c with it), move the crossover.
  bdsm::HighBandRules rules;
  rules.resistance_scale = 2.0;
  rules.crossover_hz = 1000.0;
  bdsm::HighBandElement el2[64];
  REQUIRE(bdsm::default_high_band(d, 48000.0, el2, rules) == 32);
  CHECK(el2[3].resistance_kg_s == 2.0 * el[3].resistance_kg_s);
  CHECK(el2[3].stiffness_n_m == 2.0 * kPi * 1000.0 * el2[3].resistance_kg_s);
  // No rocking: no horizontal elements (R_h would be infinite).
  bdsm::SyntheticBoardSpec flat = spec;
  flat.rocking_scale = 0.0;
  OwnedSyntheticBoard ob0(flat);
  CHECK(bdsm::default_high_band(ob0.board.description(), 48000.0, el2) == 16);
  // Refusals: a description without the high-band fields, a short output.
  bdsm::BoardDescription bare = d;
  bare.plate_mass_kg = 0.0;
  CHECK(bdsm::default_high_band(bare, 48000.0, el2) == 0);
  CHECK(bdsm::default_high_band(d, 48000.0, std::span<bdsm::HighBandElement>(el2, 31)) == 0);
}

// Claim: the rules may give a range of keys its own share of the bridge's resistance (HighBandRules::
// middle_scale): the segments whose keys all lie in it have it whole, the two across its ends by the share of
// their keys, the others nothing of it; on both axes, k_c and m_c with it. Method: the stand-in's sixteen
// segments with the piano's rules, three times 4M/n and from C3 to B5 half of that. Which keys a segment has
// is read off the board's map by hand: segment 7 has A#2 to C#3, two of its four in the range, segment 14
// A#5 to A6, two of twelve. Then a board that names no keys, which has no middle, and the refusals.
TEST_CASE("the middle keys' segments have their own share of the bridge's resistance", "[high_band][board]") {
  OwnedBoard ob;
  bdsm::BoardDescription d = ob.board.description();
  REQUIRE(d.segments == 16);
  const auto segment_of = [&](int note) { return bdsm::board_segment_of_note(d, note); };
  REQUIRE((segment_of(45) == 6 && segment_of(46) == 7 && segment_of(49) == 7 && segment_of(50) == 8));
  REQUIRE((segment_of(81) == 13 && segment_of(82) == 14 && segment_of(93) == 14 && segment_of(94) == 15));
  const bdsm::HighBandRules rules = bdsm::standin_high_band_rules();
  bdsm::HighBandElement el[64];
  REQUIRE(bdsm::default_high_band(d, 48000.0, el, rules) == 32);
  const double smooth = 4.0 * d.plate_mass_kg / d.modal_density_per_hz;
  for (int k = 0; k < 16; ++k) {
    INFO("segment " << k);
    const double scale = k == 7    ? 3.0 * std::pow(0.5, 2.0 / 4.0)
                         : k == 14 ? 3.0 * std::pow(0.5, 2.0 / 12.0)
                                   : (k >= 8 && k <= 13 ? 1.5 : 3.0);
    const bdsm::HighBandElement& v = el[k];
    const bdsm::HighBandElement& h = el[16 + k];
    CHECK(std::fabs(v.resistance_kg_s / (scale * smooth) - 1.0) < 1e-14);
    CHECK(h.resistance_kg_s == v.resistance_kg_s / d.kappa_hb[static_cast<std::size_t>(k)]);
    CHECK(v.stiffness_n_m == 2.0 * kPi * kFN * v.resistance_kg_s);
    CHECK(v.mass_kg == v.resistance_kg_s / bdsm::warped_omega(16000.0, 48000.0));
  }
  // A board that names no keys: every segment as the rest.
  d.note_segment = {};
  REQUIRE(bdsm::default_high_band(d, 48000.0, el, rules) == 32);
  for (int k = 0; k < 16; ++k) CHECK(el[k].resistance_kg_s == 3.0 * smooth);
  // Refusals.
  for (const double wrong :
       {0.0, -0.5, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
    bdsm::HighBandRules bad = rules;
    bad.middle_scale = wrong;
    CHECK(bdsm::default_high_band(d, 48000.0, el, bad) == 0);
  }
}

TEST_CASE(
    "a two-axis key with high-band elements keeps the balance; high_band_dissipated is T sum u^2 to the bit",
    "[high_band][audit]") {
  OwnedBoard ob;
  const bdsm::BoardDescription d = ob.board.description();
  for (const int note : {60, 96}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, 48000.0, ob.board.segment_of_note(note));
    REQUIRE(bdsm::BridgeKey<double>::invalid_field(spec, d) == nullptr);
    bdsm::HeapArena arena(bdsm::BridgeKey<double>::required_bytes(spec, d));
    auto key = std::make_unique<bdsm::BridgeKey<double>>();
    REQUIRE(key->init(arena, spec, d) == bdsm::Status::ok);
    const bdsm::ModalBank<double>& board = key->bridge().board();
    REQUIRE(board.elements() == 32);
    // Passivity of the segment system with the elements on Y_H's diagonal: the block factor's
    // pivots of S = I + Z^1/2 Y_ss Z^1/2 stay >= 1 (ADR-0002 4.5, 5.5).
    CHECK(key->cluster().host_min_pivot() >= 1.0 - 1e-12);
    REQUIRE(key->strike_velocity(90.0));
    double hb = 0.0;
    bdsm::BridgeKeyTelemetry tel;
    tel.high_band = &hb;
    double total_hb = 0.0;
    double total_diss = 0.0;
    for (int n = 0; n < 6000; ++n) {
      key->template process<true>(nullptr, 1, &tel);
      REQUIRE(hb == drive_energy(board));
      REQUIRE(key->cluster().last_audit().high_band_dissipated == hb);
      total_hb += hb;
      total_diss += key->cluster().last_audit().dissipated;
    }
    INFO("note " << note);
    CHECK(key->max_balance_error() < 1e-9);
    CHECK(total_hb > 0.0);
    WARN("note " << note << ": balance " << key->max_balance_error() << ", high band " << total_hb << " J of "
                 << total_diss << " J dissipated in 125 ms");
    // A parametric change at control rate: element 'segment' (vertical) to 1.5 R; its stored
    // energy changes by the reported work, then the balance holds again.
    const int seg = spec.segment;
    bdsm::HighBandElement e = key->bridge().high_band_element(seg);
    REQUIRE(e.segment == seg);
    e = bdsm::kelvin_voigt_element(seg, bdsm::BridgeAxis::vertical, 1.5 * e.resistance_kg_s, kFN, 16000.0,
                                   48000.0);
    const double e0 = key->energy();
    double work = 0.0;
    REQUIRE(key->bridge().set_high_band_element(seg, e, work) == bdsm::Status::ok);
    REQUIRE(key->cluster().refresh_hosts() == bdsm::Status::ok);
    CHECK(std::fabs(key->energy() - e0 - work) <= 1e-14 * e0);
    CHECK(work != 0.0);
    key->reset_balance_error();
    key->template process<true>(nullptr, 2000);
    CHECK(key->max_balance_error() < 1e-9);
    bdsm::HighBandElement wrong = e;
    wrong.axis = bdsm::BridgeAxis::horizontal;
    CHECK(key->bridge().set_high_band_element(seg, wrong, work) == bdsm::Status::invalid_argument);
  }
}

TEST_CASE("with eta = 0 and R = 0 the two-axis system conserves energy over 10 s", "[high_band][audit]") {
  constexpr double fs = 48000.0;
  bdsm::BoardStandinSpec spec = bdsm::default_board_standin();
  spec.plate.loss_factor = 0.0;
  OwnedBoard ob(spec);
  const bdsm::BoardDescription d = ob.board.description();
  bdsm::HighBandElement el[64];
  const int ne = bdsm::default_high_band(d, fs, el);
  REQUIRE(ne == 32);
  for (int i = 0; i < ne; ++i) el[i].resistance_kg_s = 0.0;  // k_c and m_c kept: lossless
  bdsm::StringPhysics sp;
  sp.length_m = 0.3;
  sp.core_diameter_m = 1.0e-3;
  sp.b1 = 0.0;
  sp.b2 = 0.0;
  sp.max_modes = 24;
  sp.tension_n = bdsm::string_tension_for_f0(sp, 523.25);
  const int sm = bdsm::string_mode_count(sp, fs);
  bdsm::Cluster<double>::Capacity cap{
      .banks = 1, .strings = 2, .ports = 1, .junctions = 0, .contacts = 0, .terms = 1, .host_ports = 32};
  bdsm::HeapArena arena(bdsm::TwoAxisBridge<double>::required_bytes(d, ne) +
                        2 * bdsm::CBString<double>::required_bytes(sm, 1) +
                        bdsm::Cluster<double>::required_bytes(cap) + 8 * bdsm::Arena::kAlign);
  bdsm::TwoAxisBridge<double> br;
  REQUIRE(br.init(arena, d, fs, std::span<const bdsm::HighBandElement>(el, static_cast<std::size_t>(ne))) ==
          bdsm::Status::ok);
  bdsm::CBString<double> sv, sh;
  const double pos[1] = {0.12};
  REQUIRE(sv.init(arena, sm, 1, fs) == bdsm::Status::ok);
  REQUIRE(sh.init(arena, sm, 1, fs) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(sv, sp, pos) == bdsm::Status::ok);
  REQUIRE(bdsm::configure_cb_string(sh, sp, pos) == bdsm::Status::ok);
  bdsm::Cluster<double> cl;
  REQUIRE(cl.init(arena, cap, fs) == bdsm::Status::ok);
  const int b = cl.add_bank(&br.board());
  int iv = -1, ih = -1;
  const int seg = ob.board.segment_of_note(72);
  REQUIRE(br.attach(cl, b, seg, &sv, &sh, iv, ih));
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  sv.bank().set_state(0, 0.0, 0.3);
  sv.bank().set_state(3, 0.0, 0.1);
  sh.bank().set_state(1, 0.0, 0.2);
  cl.sync_boundaries();
  const double e0 = cl.energy();
  double worst = 0.0;
  for (int n = 0; n < static_cast<int>(10.0 * fs); ++n) {
    cl.step();
    if (n % 4800 == 0) worst = std::max(worst, std::fabs(cl.energy() / e0 - 1.0));
  }
  worst = std::max(worst, std::fabs(cl.energy() / e0 - 1.0));
  WARN("10 s lossless two-axis run (board, 32 elements with R = 0, 2 strings): worst relative energy drift "
       << worst);
  CHECK(worst <= 1e-7);
}

TEST_CASE("the FDN drive is the elements' drive high-passed at f_N", "[high_band][fdn]") {
  // The filter: -3 dB at f_N, at least 20 dB down at f_N / 2 and below, flat from 2 f_N.
  for (const double fs : {44100.0, 48000.0, 96000.0}) {
    struct Probe {
      double out = 0.0;
      [[nodiscard]] int drive_channels() const noexcept { return 1; }
      void add_drive(int, double v) noexcept { out = v; }
      void end_drive_sample() noexcept {}
    };
    static_assert(bdsm::FdnDriveSink<Probe>);
    bdsm::HeapArena arena(bdsm::HighBandDrive<double>::required_bytes(1));
    bdsm::HighBandDrive<double> hp;
    REQUIRE(hp.init(arena, 1, kFN, fs) == bdsm::Status::ok);
    for (const double f : {50.0, 200.0, 500.0, 750.0, 1500.0, 3000.0, 6000.0, 15000.0}) {
      hp.reset();
      Probe pr;
      double pin = 0.0, pout = 0.0;
      const int N = static_cast<int>(fs);  // 1 s: integer cycles for these f
      for (int n = 0; n < 2 * N; ++n) {
        const double x = std::sin(2.0 * kPi * f * n / fs);
        const double u[1] = {x};
        hp.push(u, pr);
        if (n >= N) {
          pin += x * x;
          pout += pr.out * pr.out;
        }
      }
      const double db = 10.0 * std::log10(pout / pin);
      INFO("fs " << fs << ", f " << f << ": " << db << " dB");
      if (f <= 0.5 * kFN) CHECK(db <= -20.0);
      if (f == kFN) CHECK(std::fabs(db + 3.0103) < 0.01);
      if (f >= 2.0 * kFN) CHECK(db >= -0.02);
    }
    CHECK(hp.init(arena, 1, 0.5 * fs, fs) == bdsm::Status::invalid_argument);
  }
  // Through a key: the buffer holds exactly HP(u) of the bank's drives; the in-band share of
  // the elements' absorption leaves as heat (a reported diagnostic, ADR-0002 5.5).
  OwnedBoard ob;
  const bdsm::BoardDescription d = ob.board.description();
  for (const int note : {60, 96}) {
    const bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, 48000.0, ob.board.segment_of_note(note));
    bdsm::HeapArena arena(bdsm::BridgeKey<double>::required_bytes(spec, d) +
                          bdsm::FdnDriveBuffer::required_bytes(32, 1) +
                          bdsm::HighBandDrive<double>::required_bytes(32));
    auto key = std::make_unique<bdsm::BridgeKey<double>>();
    REQUIRE(key->init(arena, spec, d) == bdsm::Status::ok);
    bdsm::FdnDriveBuffer buf;
    REQUIRE(buf.init(arena, 32, 1) == bdsm::Status::ok);
    bdsm::HighBandDrive<double> mine;
    REQUIRE(mine.init(arena, 32, d.band_edge_hz, 48000.0) == bdsm::Status::ok);
    REQUIRE(key->bridge().drive().cutoff_hz() == d.band_edge_hz);
    struct Rec {
      double v[32] = {};
      [[nodiscard]] int drive_channels() const noexcept { return 32; }
      void add_drive(int c, double x) noexcept { v[c] = x; }
      void end_drive_sample() noexcept {}
    } rec;
    REQUIRE(key->strike_velocity(90.0));
    bdsm::BridgeKeyTelemetry tel;
    tel.drive = &buf;
    double hb = 0.0;
    tel.high_band = &hb;
    double absorbed = 0.0, driven = 0.0;
    for (int n = 0; n < 24000; ++n) {
      buf.rewind();
      key->template process<true>(nullptr, 1, &tel);
      mine.push(key->bridge().board().element_drive_row(), rec);
      for (int c = 0; c < 32; ++c) REQUIRE(buf.at(0, c) == static_cast<float>(rec.v[c]));
      REQUIRE(key->bridge().drive().last_energy() == mine.last_energy());
      absorbed += hb;
      driven += mine.last_energy();
    }
    WARN("note " << note << ": the FDN takes " << 100.0 * driven / absorbed
                 << "% of the elements' absorbed energy (0.5 s); the rest, below f_N, is heat");
    CHECK(driven > 0.0);
    CHECK(driven < absorbed);
  }
}

namespace {

/// Energy v^2 + w^2 q^2 of string mode n-1, the partial n of a key's vertical polarization.
struct DecayRun {
  std::vector<double> e1, e2;  // partials 1 and 2, per sample
};

DecayRun run_key(const bdsm::BoardDescription& d, const bdsm::BridgeKeySpec& spec, double seconds) {
  bdsm::HeapArena arena(bdsm::BridgeKey<double>::required_bytes(spec, d));
  auto key = std::make_unique<bdsm::BridgeKey<double>>();
  REQUIRE(key->init(arena, spec, d) == bdsm::Status::ok);
  const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 0);
  const double w1 = 2.0 * kPi * bdsm::string_mode_freq(sp, 1);
  const double w2 = 2.0 * kPi * bdsm::string_mode_freq(sp, 2);
  REQUIRE(key->strike_velocity(80.0));
  const int N = static_cast<int>(seconds * spec.key.fs);
  DecayRun r;
  r.e1.reserve(static_cast<std::size_t>(N));
  r.e2.reserve(static_cast<std::size_t>(N));
  const bdsm::ModalBank<double>& b = key->string(0, 0).bank();
  for (int n = 0; n < N; ++n) {
    key->process(nullptr, 1);
    const double q1 = b.position(0), v1 = b.velocity(0), q2 = b.position(1), v2 = b.velocity(1);
    r.e1.push_back(v1 * v1 + w1 * w1 * q1 * q1);
    r.e2.push_back(v2 * v2 + w2 * w2 * q2 * q2);
  }
  return r;
}

/// T60 [s] from a least-squares line through 10 log10(e) from t0 until the level has fallen
/// 30 dB below its value at t0 (or the record ends).
double fit_t60(const std::vector<double>& e, double fs, double t0) {
  const auto i0 = static_cast<std::size_t>(t0 * fs);
  const double l0 = 10.0 * std::log10(e[i0]);
  double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0, m = 0.0;
  for (std::size_t i = i0; i < e.size(); ++i) {
    const double l = 10.0 * std::log10(e[i]);
    if (l < l0 - 30.0) break;
    const double t = static_cast<double>(i) / fs;
    sx += t;
    sy += l;
    sxx += t * t;
    sxy += t * l;
    m += 1.0;
  }
  const double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx);  // dB/s
  return -60.0 / slope;
}

/// Weak-coupling T60 of partial n (ADR-0002 5.6): sigma = string loss + (T/L)(1 + B n^2) Re Y,
/// Re Y the engine's own segment admittance (board modes and elements on v_k, discrete
/// mobilities as the bank realizes them) averaged over +-1/6 octave.
double weak_coupling_t60(const bdsm::BoardDescription& d, std::span<const bdsm::HighBandElement> el,
                         int segment, const bdsm::StringPhysics& sp, int n, double fs) {
  const double f = bdsm::string_mode_freq(sp, n);
  std::vector<bdsm::ModeCoeffs> modes(static_cast<std::size_t>(d.modes));
  for (int m = 0; m < d.modes; ++m) {
    const auto i = static_cast<std::size_t>(m);
    REQUIRE(bdsm::design_resonant_mode(d.freq_hz[i], d.decay_per_s[i], d.mass_kg[i], fs, modes[i]) ==
            bdsm::Status::ok);
  }
  std::vector<bdsm::ModeCoeffs> ec;
  for (const bdsm::HighBandElement& e : el) {
    if (e.segment != segment || e.axis != bdsm::BridgeAxis::vertical) continue;
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_bilinear_mode(e.mass_kg, e.resistance_kg_s, e.stiffness_n_m, fs, c) ==
            bdsm::Status::ok);
    ec.push_back(c);
  }
  constexpr int kPoints = 60;
  double re = 0.0;
  for (int j = 0; j < kPoints; ++j) {
    const double fj = f * std::pow(2.0, -1.0 / 6.0 + (1.0 / 3.0) * j / (kPoints - 1));
    double y = 0.0;
    for (int m = 0; m < d.modes; ++m) {
      const double w = d.w_vertical[static_cast<std::size_t>(segment) * static_cast<std::size_t>(d.modes) +
                                    static_cast<std::size_t>(m)];
      y += w * w * bdsm::discrete_mobility(modes[static_cast<std::size_t>(m)], fs, fj).re;
    }
    for (const bdsm::ModeCoeffs& c : ec) y += bdsm::discrete_mobility(c, fs, fj).re;
    re += y / kPoints;
  }
  const double B = bdsm::string_inharmonicity(sp);
  const double sigma = bdsm::string_mode_decay(sp, n) + (sp.tension_n / sp.length_m) * (1.0 + B * n * n) * re;
  return bdsm::t60_from_decay(sigma);
}

}  // namespace

TEST_CASE(
    "treble partials above f_N decay as the weak-coupling estimate, far faster than without the elements",
    "[high_band][treble]") {
  constexpr double fs = 48000.0;
  OwnedBoard ob;
  const bdsm::BoardDescription d = ob.board.description();
  // The board's elements with the resistance of ADR-0002 5.1, R_v = 4M/n, and with what the piano has, three
  // times that (kStandinHighBandScale). ADR-0002 9.3 asks for a decay within a factor of 2 of the estimate,
  // and at least 3 times as fast as without the elements, 2 times with the piano's. Measured: within 0.2% of
  // it, and 5.3 to 13 and 2.4 to 5.1 times as fast.
  for (const double scale : {1.0, bdsm::kStandinHighBandScale}) {
    bdsm::HighBandRules rules;
    rules.resistance_scale = scale;
    bdsm::HighBandElement el[64];
    const int ne = bdsm::default_high_band(d, fs, el, rules);
    REQUIRE(ne == 32);
    for (const int note : {84, 90, 96, 102, 108}) {
      bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(note, fs, ob.board.segment_of_note(note));
      spec.key.unison = 1;
      // On ends that take nothing: on the shortest strings their share (ADR-0006 3.1) would hide the
      // elements'.
      for (bdsm::StringPhysics& s : spec.key.strings) s.loss_ends_m_n = 0.0;
      spec.key.hammer.horizontal_fraction = 0.0;  // the vertical polarization alone is struck
      spec.high_band_rules = rules;
      const DecayRun with = run_key(d, spec, 0.6);
      spec.high_band = false;
      const DecayRun without = run_key(d, spec, 0.6);
      const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(spec.key, 0, 0);
      for (int n = 1; n <= 2; ++n) {
        const double f = bdsm::string_mode_freq(sp, n);
        if (f <= kFN) continue;
        const double t_with = fit_t60(n == 1 ? with.e1 : with.e2, fs, 0.02);
        const double t_without = fit_t60(n == 1 ? without.e1 : without.e2, fs, 0.02);
        const double est =
            weak_coupling_t60(d, std::span<const bdsm::HighBandElement>(el, 32), spec.segment, sp, n, fs);
        const double est0 = weak_coupling_t60(d, {}, spec.segment, sp, n, fs);
        WARN("R x " << scale << ", note " << note << " n" << n << " " << f << " Hz: T60 " << t_with
                    << " s with the elements (estimate " << est << "), " << t_without
                    << " s without (estimate " << est0 << ")");
        INFO("R x " << scale << ", note " << note << " partial " << n);
        CHECK(std::fabs(t_with / est - 1.0) <= 0.02);
        CHECK(t_without >= (scale == 1.0 ? 3.0 : 2.0) * t_with);
      }
    }
  }
  // Monotone in R: C7's first partial with R (and k_c, m_c) scaled by 0.5, 1 and 2.
  double prev = 0.0;
  for (const double scale : {0.5, 1.0, 2.0}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(96, fs, ob.board.segment_of_note(96));
    spec.key.unison = 1;
    spec.key.hammer.horizontal_fraction = 0.0;
    spec.high_band_rules.resistance_scale = scale;
    const double t = fit_t60(run_key(d, spec, 0.4).e1, fs, 0.02);
    WARN("C7 n1 with R x " << scale << ": T60 " << t << " s");
    CHECK(t > prev);
    prev = t;
  }
}
