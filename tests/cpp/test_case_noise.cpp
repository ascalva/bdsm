// Case bank and action impactors (ADR-0002 step I7, gap B20): the placeholder description,
// T3 energy books with impacts, passivity, velocity scaling, block-size invariance, sleep and
// wake under the -110 dBFS output bound (B23), and the event queue.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/case_bank.hpp"
#include "bdsm/assemblies/case_noise.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

constexpr double kPi = 3.14159265358979323846;

template <class T>
struct OwnedCase {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::CaseNoise<T>> cn;
  bdsm::Status status = bdsm::Status::not_ready;
  explicit OwnedCase(const bdsm::CaseNoiseSpec& spec = {}) {
    const std::size_t bytes = bdsm::CaseNoise<T>::required_bytes(spec);
    arena = std::make_unique<bdsm::HeapArena>(bytes > 0 ? bytes : 64);
    cn = std::make_unique<bdsm::CaseNoise<T>>();
    status = cn->init(*arena, spec);
  }
};

enum EvKind { kKey, kHammer, kPress, kRelease };

/// An event at an absolute sample.
struct Ev {
  std::int64_t t = 0;
  EvKind kind = kKey;
  int index = 60;  ///< MIDI note or pedal
  double speed = 1.0;
  double mass = 0.008;  ///< hammer return only
};

template <class T>
bool push(bdsm::CaseNoise<T>& cn, const Ev& e, int offset) {
  switch (e.kind) {
    case kKey:
      return cn.key_bottom(e.index, e.speed, offset);
    case kHammer:
      return cn.hammer_return(e.index, e.mass, e.speed, offset);
    case kPress:
      return cn.pedal_impact(e.index, true, e.speed, offset);
    case kRelease:
      return cn.pedal_impact(e.index, false, e.speed, offset);
  }
  return false;
}

struct Rendered {
  std::vector<float> mic[2];
  std::vector<float> force;
  std::vector<double> energy;
  std::vector<double> balance;
};

/// Render n samples in blocks of `block`, pushing each event (sorted by time) in the block that
/// holds it, at its offset there.
template <class T, bool Audit = false>
Rendered render(bdsm::CaseNoise<T>& cn, const std::vector<Ev>& evs, int n, int block) {
  Rendered r;
  for (auto& m : r.mic) m.assign(static_cast<std::size_t>(n), 0.0f);
  r.force.assign(static_cast<std::size_t>(n), 0.0f);
  r.energy.assign(static_cast<std::size_t>(n), 0.0);
  r.balance.assign(static_cast<std::size_t>(n), 0.0);
  std::size_t next = 0;
  for (int k0 = 0; k0 < n; k0 += block) {
    const int len = std::min(block, n - k0);
    const std::int64_t t0 = cn.sample_time();
    while (next < evs.size() && evs[next].t < t0 + len) {
      push(cn, evs[next], static_cast<int>(evs[next].t - t0));
      ++next;
    }
    float* mics[2] = {r.mic[0].data() + k0, r.mic[1].data() + k0};
    bdsm::CaseTelemetry tel;
    tel.force = r.force.data() + k0;
    tel.energy = r.energy.data() + k0;
    tel.balance_error = r.balance.data() + k0;
    cn.template process<Audit>(mics, len, &tel);
  }
  return r;
}

/// Radiated energy of both mics over [from, to) [Pa^2 s].
double radiated(const Rendered& r, int from, int to, double fs) {
  double e = 0.0;
  for (const auto& m : r.mic)
    for (int k = from; k < to && k < static_cast<int>(m.size()); ++k) {
      const auto x = static_cast<double>(m[static_cast<std::size_t>(k)]);
      e += x * x;
    }
  return e / fs;
}

double peak(const std::vector<float>& x) {
  double p = 0.0;
  for (float v : x) p = std::max(p, std::fabs(static_cast<double>(v)));
  return p;
}

/// Key speed at bottoming for a MIDI velocity: the default hammer's throw over the action ratio.
double key_speed(const bdsm::CaseNoiseSpec& spec, double velocity) {
  return spec.key_speed_for_hammer(bdsm::HammerSpec{}.speed_for_velocity(velocity));
}

struct OwnedDescription {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::CaseDescription d;
  bdsm::Status status = bdsm::Status::not_ready;
  explicit OwnedDescription(const bdsm::CaseBankSpec& spec) {
    arena = std::make_unique<bdsm::HeapArena>(std::max<std::size_t>(bdsm::case_bank_bytes(spec), 64));
    status = bdsm::make_case_bank(spec, *arena, d);
  }
};

}  // namespace

TEST_CASE("Case bank: the placeholder modes, ports and radiation weights", "[case]") {
  const bdsm::CaseBankSpec spec;
  OwnedDescription ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::CaseDescription& d = ob.d;
  REQUIRE(d.modes == 64);
  CHECK(d.keybed_ports == 6);
  CHECK(d.rail_ports == 3);
  CHECK(d.contact_ports() == 10);
  CHECK(d.lyre_port() == 9);
  CHECK(d.mics == 2);
  const double log_span = std::log(spec.max_freq_hz / spec.min_freq_hz);
  for (int n = 0; n < d.modes; ++n) {
    const bdsm::CaseMode& m = d.mode[static_cast<std::size_t>(n)];
    INFO("mode " << n);
    // Inside its own log step, so in range and in order.
    const double u = std::log(m.freq_hz / spec.min_freq_hz) / log_span;
    CHECK(u >= static_cast<double>(n) / d.modes - 1e-12);
    CHECK(u <= static_cast<double>(n + 1) / d.modes + 1e-12);
    CHECK(m.loss_factor >= spec.loss_low - 1e-15);
    CHECK(m.loss_factor <= spec.loss_high + 1e-15);
    CHECK(std::fabs(m.loss_factor - (spec.loss_low + (spec.loss_high - spec.loss_low) * u)) <= 1e-14);
    CHECK(std::fabs(m.decay_per_s - kPi * m.loss_factor * m.freq_hz) <= 1e-12 * m.decay_per_s);
    CHECK(m.mass_kg == spec.modal_mass_kg);
    CHECK(m.order >= 1);
    CHECK(m.order <= spec.max_order);
    if (n > 0) CHECK(m.freq_hz > d.mode[static_cast<std::size_t>(n - 1)].freq_hz);
  }
  CHECK(d.mode[0].freq_hz >= spec.min_freq_hz);
  CHECK(d.mode[63].freq_hz <= spec.max_freq_hz);
  // Port coordinates: the keybed and rail ports span the keyboard.
  CHECK(d.port_y[d.keybed_port(0)] == 0.0);
  CHECK(d.port_y[d.keybed_port(5)] == 1.0);
  CHECK(d.port_y[d.rail_port(0)] == 0.0);
  CHECK(d.port_y[d.rail_port(1)] == 0.5);
  CHECK(d.port_y[d.rail_port(2)] == 1.0);
  // Shapes: |w| <= sqrt(2), and a mean square near the participation's (about 0.4) over modes.
  double ms = 0.0;
  for (int p = 0; p < d.contact_ports(); ++p)
    for (int n = 0; n < d.modes; ++n) {
      const double w = d.weight_at(p, n);
      CHECK(std::fabs(w) <= std::sqrt(2.0) + 1e-15);
      ms += w * w;
    }
  ms /= d.contact_ports() * d.modes;
  CHECK(ms > 0.2);
  CHECK(ms < 0.8);
  // Radiation: rho S D / (2 pi r) with |S| <= area and D in [1/2, 1).
  for (int m = 0; m < d.mics; ++m) {
    const bdsm::VirtualMicSpec& mic = spec.mics[m];
    const double dx = mic.dx_m - spec.centre_dx_m, dy = mic.dy_m - spec.centre_dy_m,
                 dz = mic.z_m - spec.centre_z_m;
    const double r = std::sqrt(dx * dx + dy * dy + dz * dz);
    CHECK(std::fabs(d.mic_distance_m[m] - r) <= 1e-12 * r);
    const double top = spec.air_density_kg_m3 * spec.radiating_area_m2 / (2.0 * kPi * r);
    for (int n = 0; n < d.modes; ++n) {
      const double ra = std::fabs(d.rad_accel_at(m, n));
      CHECK(ra <= top);
      CHECK(ra >= 0.5 * spec.participation_min * top);
    }
  }
}

TEST_CASE("Case bank: deterministic generation, validation and sizing", "[case]") {
  const bdsm::CaseBankSpec spec;
  OwnedDescription a(spec), b(spec);
  REQUIRE(a.status == bdsm::Status::ok);
  REQUIRE(b.status == bdsm::Status::ok);
  for (int n = 0; n < a.d.modes; ++n) {
    CHECK(a.d.mode[static_cast<std::size_t>(n)].freq_hz == b.d.mode[static_cast<std::size_t>(n)].freq_hz);
    for (int p = 0; p < a.d.contact_ports(); ++p) CHECK(a.d.weight_at(p, n) == b.d.weight_at(p, n));
    for (int m = 0; m < a.d.mics; ++m) CHECK(a.d.rad_accel_at(m, n) == b.d.rad_accel_at(m, n));
  }
  bdsm::CaseBankSpec other = spec;
  other.seed += 1;
  OwnedDescription c(other);
  REQUIRE(c.status == bdsm::Status::ok);
  int differ = 0;
  for (int n = 0; n < c.d.modes; ++n) differ += c.d.weight_at(0, n) != a.d.weight_at(0, n) ? 1 : 0;
  CHECK(differ == c.d.modes);

  // The default mics are the board stand-in's default pair; copy_board_mics copies another's.
  const bdsm::BoardStandinSpec board;
  for (int m = 0; m < bdsm::CaseBankSpec::kMaxMics; ++m) {
    CHECK(spec.mics[m].dx_m == board.mics[m].dx_m);
    CHECK(spec.mics[m].dy_m == board.mics[m].dy_m);
    CHECK(spec.mics[m].z_m == board.mics[m].z_m);
  }
  bdsm::BoardStandinSpec moved = board;
  moved.mic_count = 3;
  moved.mics[2] = {0.1, 0.2, -2.0};
  moved.air_density_kg_m3 = 1.2;
  bdsm::CaseBankSpec copied = spec;
  bdsm::copy_board_mics(moved, copied);
  CHECK(copied.mic_count == 3);
  CHECK(copied.mics[2].z_m == -2.0);
  CHECK(copied.air_density_kg_m3 == 1.2);
  CHECK(bdsm::validate(copied) == bdsm::Status::ok);

  // A field that no case can have: refused, the refusal names it, and no memory is asked for.
  REQUIRE(bdsm::invalid_field(spec) == nullptr);
  const auto refused = [&](const char* name, auto edit) {
    bdsm::CaseBankSpec s = spec;
    edit(s);
    INFO(name);
    const char* const field = bdsm::invalid_field(s);
    REQUIRE(field != nullptr);
    CHECK(std::string_view(field) == name);
    CHECK(bdsm::validate(s) == bdsm::Status::invalid_argument);
    CHECK(bdsm::case_bank_bytes(s) == 0);
  };
  using Spec = bdsm::CaseBankSpec;
  const double nan = std::nan("");
  refused("modes", [](Spec& s) { s.modes = 0; });
  refused("modes", [](Spec& s) { s.modes = Spec::kMaxModes + 1; });
  refused("min_freq_hz", [](Spec& s) { s.min_freq_hz = 0.0; });
  refused("max_freq_hz", [](Spec& s) { s.max_freq_hz = s.min_freq_hz; });
  refused("max_freq_hz", [&](Spec& s) { s.max_freq_hz = nan; });
  refused("freq_jitter", [](Spec& s) { s.freq_jitter = 1.0; });
  refused("freq_jitter", [](Spec& s) { s.freq_jitter = -0.1; });
  refused("loss_low", [](Spec& s) { s.loss_low = 0.0; });
  refused("loss_high", [](Spec& s) { s.loss_high = 1.0; });
  refused("modal_mass_kg", [](Spec& s) { s.modal_mass_kg = 0.0; });
  refused("keybed_ports", [](Spec& s) { s.keybed_ports = 1; });
  refused("keybed_ports", [](Spec& s) { s.keybed_ports = Spec::kMaxKeybedPorts + 1; });
  refused("rail_ports", [](Spec& s) { s.rail_ports = 0; });
  refused("rail_ports", [](Spec& s) { s.rail_ports = Spec::kMaxRailPorts + 1; });
  refused("max_order", [](Spec& s) { s.max_order = 0; });
  refused("max_order", [](Spec& s) { s.max_order = 65; });
  refused("participation_min", [](Spec& s) { s.participation_min = 0.0; });
  refused("radiating_area_m2", [](Spec& s) { s.radiating_area_m2 = -1.0; });
  refused("centre_dx_m", [&](Spec& s) { s.centre_dx_m = nan; });
  refused("centre_dy_m", [&](Spec& s) { s.centre_dy_m = nan; });
  refused("centre_z_m", [&](Spec& s) { s.centre_z_m = nan; });
  refused("air_density_kg_m3", [](Spec& s) { s.air_density_kg_m3 = 0.0; });
  refused("sound_speed_m_s", [](Spec& s) { s.sound_speed_m_s = 0.0; });
  refused("mic_count", [](Spec& s) { s.mic_count = 0; });
  refused("mic_count", [](Spec& s) { s.mic_count = Spec::kMaxMics + 1; });
  refused("mics", [&](Spec& s) { s.mics[0].dx_m = nan; });
  refused("mics", [](Spec& s) { s.mics[1] = {s.centre_dx_m, s.centre_dy_m, s.centre_z_m}; });

  // Sizing: an arena one byte short fails; a description too small for the spec is refused.
  const std::size_t bytes = bdsm::case_bank_bytes(spec);
  REQUIRE(bytes > 0);
  bdsm::HeapArena small(bytes - 64);
  bdsm::CaseDescription d;
  CHECK(bdsm::case_bank_alloc(spec, small, d) == bdsm::Status::out_of_memory);
  bdsm::CaseBankSpec fewer = spec;
  fewer.modes = 8;
  OwnedDescription f(fewer);
  REQUIRE(f.status == bdsm::Status::ok);
  CHECK(bdsm::case_bank_generate(spec, f.d) == bdsm::Status::invalid_argument);
  CHECK(f.d.modes == 8);  // left unchanged
}

TEST_CASE("Case bank: init_case_bank builds the modes, contact ports and mic ports", "[case]") {
  const bdsm::CaseBankSpec spec;
  OwnedDescription ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const double fs = 48000.0;
  bdsm::HeapArena arena(bdsm::ModalBank<double>::required_bytes(ob.d.modes, bdsm::case_bank_ports(ob.d)));
  bdsm::ModalBank<double> bank;
  REQUIRE(bdsm::init_case_bank(bank, arena, ob.d, fs) == bdsm::Status::ok);
  CHECK(bank.modes() == 64);
  CHECK(bank.ports() == 12);
  for (int n = 0; n < bank.modes(); ++n) {
    CHECK(bank.mass(n) == spec.modal_mass_kg);
    for (int p = 0; p < ob.d.contact_ports(); ++p) CHECK(bank.weight(p, n) == ob.d.weight_at(p, n));
    for (int m = 0; m < ob.d.mics; ++m)
      CHECK(bank.weight(bdsm::case_mic_port(ob.d, m), n) == ob.d.rad_accel_at(m, n));
  }
  for (int p = 0; p < bank.ports(); ++p) {
    CHECK(bank.Y0(p, p) > 0.0);
    for (int q = 0; q < bank.ports(); ++q) CHECK(bank.Y0(p, q) == bank.Y0(q, p));
  }
  // A mode at or above fs / 2 is refused.
  bdsm::HeapArena arena2(bdsm::ModalBank<double>::required_bytes(ob.d.modes, bdsm::case_bank_ports(ob.d)));
  bdsm::ModalBank<double> bank2;
  CHECK(bdsm::init_case_bank(bank2, arena2, ob.d, 7000.0) == bdsm::Status::invalid_argument);
  bdsm::CaseDescription empty;
  CHECK(bdsm::init_case_bank(bank2, arena2, empty, fs) == bdsm::Status::not_ready);
}

TEST_CASE("Case bank: the sleep energy bounds every mic at -110 dBFS in free decay (B23)", "[case][sleep]") {
  const bdsm::CaseBankSpec spec;
  OwnedDescription ob(spec);
  REQUIRE(ob.status == bdsm::Status::ok);
  const bdsm::CaseDescription& d = ob.d;
  const double fs = 48000.0;
  const double scale = 1.0;
  const double bound = std::pow(10.0, -110.0 / 20.0);
  const double es = bdsm::case_sleep_energy(d, fs, scale, -110.0);
  REQUIRE(es > 0.0);
  // It scales as (bound / scale)^2.
  CHECK(std::fabs(bdsm::case_sleep_energy(d, fs, 10.0, -110.0) - es / 100.0) <= 1e-12 * es);
  CHECK(std::fabs(bdsm::case_sleep_energy(d, fs, 1.0, -90.0) - es * 100.0) <= 1e-10 * es);
  CHECK(bdsm::case_sleep_energy(d, fs, 0.0, -110.0) == 0.0);
  CHECK(bdsm::case_sleep_energy(d, 7000.0, 1.0, -110.0) == 0.0);  // a mode above fs / 2

  bdsm::HeapArena arena(bdsm::ModalBank<double>::required_bytes(d.modes, bdsm::case_bank_ports(d)));
  bdsm::ModalBank<double> bank;
  REQUIRE(bdsm::init_case_bank(bank, arena, d, fs) == bdsm::Status::ok);
  // The worst state for mic 0 at t = 0: velocities only, E_n proportional to g_0n^2 and signs
  // that add (the Cauchy-Schwarz equality case), at total energy E_sleep. Every later sample of
  // every mic stays below the bound, and mic 0 comes within a few dB of it.
  double g2 = 0.0;
  std::vector<double> g(static_cast<std::size_t>(d.modes)), om(static_cast<std::size_t>(d.modes));
  for (int n = 0; n < d.modes; ++n) {
    const bdsm::CaseMode& m = d.mode[static_cast<std::size_t>(n)];
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, fs, c) == bdsm::Status::ok);
    const double omega = std::sqrt(c.stiffness / c.mass);
    const double sigma = 0.5 * c.damping / c.mass;
    om[static_cast<std::size_t>(n)] = omega;
    g[static_cast<std::size_t>(n)] =
        std::fabs(d.rad_accel_at(0, n)) * (omega + 2.0 * sigma) * std::sqrt(2.0 / c.mass);
    g2 += g[static_cast<std::size_t>(n)] * g[static_cast<std::size_t>(n)];
  }
  for (int variant = 0; variant < 3; ++variant) {
    for (int n = 0; n < d.modes; ++n) {
      const bdsm::CaseMode& m = d.mode[static_cast<std::size_t>(n)];
      const double gn = g[static_cast<std::size_t>(n)];
      const double en = es * gn * gn / g2;
      const double vmag = std::sqrt(2.0 * en / m.mass_kg);
      const double sgn = d.rad_accel_at(0, n) < 0.0 ? -1.0 : 1.0;
      if (variant == 0) bank.set_state(n, 0.0, -sgn * vmag);  // a = -Omega^2 q - 2 Sigma v: v against
      if (variant == 1) bank.set_state(n, sgn * vmag / om[static_cast<std::size_t>(n)], 0.0);  // displaced
      if (variant == 2) bank.set_state(n, 0.0, (n % 2 == 0 ? 1.0 : -1.0) * vmag);
    }
    REQUIRE(std::fabs(bank.energy() - es) <= 1e-6 * es);
    double worst = 0.0;
    for (int k = 0; k < static_cast<int>(fs); ++k) {
      bank.free_pass(nullptr);
      bank.apply(nullptr);
      for (int m = 0; m < d.mics; ++m) {
        const int q = bdsm::case_mic_port(d, m);
        worst = std::max(worst, std::fabs((bank.flow_end(q) - bank.flow_now(q)) * fs) * scale);
      }
    }
    INFO("variant " << variant << ": worst " << 20.0 * std::log10(worst) << " dBFS");
    CHECK(worst <= bound);
    if (variant < 2) CHECK(worst >= bound * std::pow(10.0, -12.0 / 20.0));
    bank.clear();
  }
}

TEST_CASE("CaseNoise: invalid specs, events out of range and the queue", "[case]") {
  const bdsm::CaseNoiseSpec spec;
  CHECK(bdsm::CaseNoise<float>::invalid_field(spec) == nullptr);
  auto field = [&](auto edit) {
    bdsm::CaseNoiseSpec s = spec;
    edit(s);
    const char* f = bdsm::CaseNoise<float>::invalid_field(s);
    CHECK(bdsm::CaseNoise<float>::required_bytes(s) == 0);
    return std::string(f != nullptr ? f : "");
  };
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.fs = 0.0; }) == "fs");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.fs = 8000.0; }) == "fs");  // 4 kHz modes above 0.45 fs
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.bank.modes = 0; }) == "bank");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.key.mass_kg = 0.0; }) == "key");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.key.felt.alpha = 0.5; }) == "key");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.action_ratio = 0.0; }) == "action_ratio");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.rail_felt.force_1mm_n = -1.0; }) == "rail_felt");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.pedal_count = 9; }) == "pedal_count");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.pedals[2].lyre_weight = 0.0; }) == "pedals");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.pedals[0].impactor.mass_kg = 1e9; }) == "pedals");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.slots = 0; }) == "slots");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.event_capacity = 0; }) == "event_capacity");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.output_scale_fs_per_pa = 0.0; }) == "output_scale_fs_per_pa");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.sleep_bound_dbfs = 1.0; }) == "sleep_bound_dbfs");
  CHECK(field([](bdsm::CaseNoiseSpec& s) { s.sleep_hold_s = -1.0; }) == "sleep_hold_s");
  {
    bdsm::CaseNoiseSpec s = spec;
    s.slots = 0;
    bdsm::HeapArena arena(1 << 20);
    bdsm::CaseNoise<float> cn;
    CHECK(cn.init(arena, s) == bdsm::Status::invalid_argument);
    CHECK_FALSE(cn.ready());
    CHECK_FALSE(cn.key_bottom(60, 1.0));
    CHECK(cn.mics() == 0);
    float out[4] = {1, 1, 1, 1};
    float* mics[2] = {out, nullptr};
    cn.process(mics, 4);  // no mics: nothing written
    CHECK(out[3] == 1.0f);
  }
  {
    bdsm::HeapArena tiny(1024);
    bdsm::CaseNoise<float> cn;
    CHECK(cn.init(tiny, spec) == bdsm::Status::out_of_memory);
    CHECK_FALSE(cn.ready());
  }

  bdsm::CaseNoiseSpec s = spec;
  s.event_capacity = 4;
  OwnedCase<double> oc(s);
  REQUIRE(oc.status == bdsm::Status::ok);
  bdsm::CaseNoise<double>& cn = *oc.cn;
  CHECK(cn.mics() == 2);
  CHECK_FALSE(cn.key_bottom(20, 1.0));
  CHECK_FALSE(cn.key_bottom(109, 1.0));
  CHECK_FALSE(cn.key_bottom(60, 0.0));
  CHECK_FALSE(cn.key_bottom(60, bdsm::CaseNoiseSpec::kMaxSpeedMps * 1.01));
  CHECK_FALSE(cn.key_bottom(60, std::nan("")));
  CHECK_FALSE(cn.hammer_return(60, 0.0, 1.0));
  CHECK_FALSE(cn.hammer_return(60, 0.008, -1.0));
  CHECK_FALSE(cn.pedal_impact(3, true, 0.1));
  CHECK_FALSE(cn.pedal_impact(-1, true, 0.1));
  CHECK(cn.pending_events() == 0);
  CHECK(cn.key_bottom(21, 0.2, 5));
  CHECK(cn.key_bottom(108, 0.2, -3));  // counts as offset 0
  CHECK(cn.hammer_return(60, 0.008, 1.0, 5));
  CHECK(cn.pedal_impact(2, true, 0.2, 100));
  CHECK_FALSE(cn.pedal_impact(2, false, 0.2, 1));  // full
  CHECK(cn.dropped_events() == 1);
  CHECK(cn.pending_events() == 4);
  cn.process<true>(nullptr, 4);
  CHECK(cn.active_impacts() == 1);  // the event at offset 0
  CHECK(cn.pending_events() == 3);
  // Offsets 5, 5 and 100 are past the block: all three take effect at the next block's start.
  cn.process<true>(nullptr, 4);
  CHECK(cn.active_impacts() == 4);
  CHECK(cn.pending_events() == 0);
  CHECK(cn.sample_time() == 8);
  cn.reset();
  CHECK(cn.pending_events() == 0);
  CHECK(cn.active_impacts() == 0);
  CHECK(cn.sample_time() == 0);
  CHECK(cn.energy() == 0.0);
  CHECK(cn.books().injected == 0.0);
}

TEST_CASE("CaseNoise: an event past the block takes effect at the next block's start, before its own",
          "[case]") {
  // Two keys: A pushed at offset 9 of a 4-sample block (takes effect at sample 4), B pushed at
  // offset 0 of the next block. A starts first: the same as pushing A, then B, at sample 4.
  const bdsm::CaseNoiseSpec spec;
  OwnedCase<double> x(spec), y(spec);
  REQUIRE(x.status == bdsm::Status::ok);
  REQUIRE(y.status == bdsm::Status::ok);
  std::vector<float> ax(400), ay(400);
  float* mx[2] = {ax.data(), nullptr};
  float* my[2] = {ay.data(), nullptr};
  x.cn->key_bottom(40, 0.5, 9);
  x.cn->process(mx, 4);
  x.cn->key_bottom(80, 0.9, 0);
  float* mx2[2] = {ax.data() + 4, nullptr};
  x.cn->process(mx2, 396);
  y.cn->process(my, 4);
  y.cn->key_bottom(40, 0.5, 0);
  y.cn->key_bottom(80, 0.9, 0);
  float* my2[2] = {ay.data() + 4, nullptr};
  y.cn->process(my2, 396);
  CHECK(ax == ay);
  CHECK(peak(ax) > 0.0);
}

TEST_CASE("CaseNoise: a block of n = 0 applies its events at the next block's start, before its own",
          "[case]") {
  // engine.hpp: a block of n = 0 applies its events at sample_time(). Key A pushed at offset 9
  // before a block of n = 0 (or of n < 0, which counts as 0), then key B at offset 0 of the next
  // block: the same as pushing A, then B, at offset 0, as if there had been no empty block. With
  // one slot B steals A's, so the order of the two at one sample is heard as well.
  for (const int slots : {24, 1}) {
    CAPTURE(slots);
    bdsm::CaseNoiseSpec spec;
    spec.slots = slots;
    const auto one_block = [&spec](bool a_first) {
      OwnedCase<double> c(spec);
      REQUIRE(c.status == bdsm::Status::ok);
      std::vector<float> a(400);
      float* m[2] = {a.data(), nullptr};
      if (a_first) c.cn->key_bottom(40, 0.5, 0);
      c.cn->key_bottom(80, 0.9, 0);
      if (!a_first) c.cn->key_bottom(40, 0.5, 0);
      c.cn->process(m, 400);
      return a;
    };
    const std::vector<float> ay = one_block(true);
    CHECK(peak(ay) > 0.0);
    if (slots == 1) CHECK(ay != one_block(false));
    for (const int empty : {0, -3}) {
      CAPTURE(empty);
      OwnedCase<double> x(spec);
      REQUIRE(x.status == bdsm::Status::ok);
      std::vector<float> ax(400, 1.0f);
      float* mx[2] = {ax.data(), nullptr};
      x.cn->key_bottom(40, 0.5, 9);
      x.cn->process(mx, empty);
      CHECK(ax[0] == 1.0f);  // nothing written
      CHECK(x.cn->sample_time() == 0);
      CHECK(x.cn->pending_events() == 1);
      x.cn->key_bottom(80, 0.9, 0);
      x.cn->process(mx, 400);
      CHECK(ax == ay);
    }
  }
}

TEST_CASE("CaseNoise T3: energy balance per step with impacts, zero solver failures", "[case][T3]") {
  const bdsm::CaseNoiseSpec spec;
  const double fs = spec.fs;
  const int n = static_cast<int>(0.06 * fs);
  struct Scene {
    const char* name;
    std::vector<Ev> evs;
  };
  std::vector<Scene> scenes;
  for (int note : {21, 60, 108})
    for (double vel : {1.0, 64.0, 127.0}) scenes.push_back({"key", {{0, kKey, note, key_speed(spec, vel)}}});
  for (double v : {0.2, 1.5, 4.0, 8.0})
    for (double m : {0.006, 0.011}) scenes.push_back({"hammer", {{0, kHammer, 50, v, m}}});
  for (int p = 0; p < 3; ++p)
    for (double v : {0.05, 0.5}) {
      scenes.push_back({"press", {{0, kPress, p, v}}});
      scenes.push_back({"release", {{0, kRelease, p, v}}});
    }
  // A chord at one sample (the joint solve), a chord spread over a few samples, and everything at
  // once: keys, their hammers' returns while the keys are in contact, and the pedal.
  std::vector<Ev> chord, spread, all;
  for (int i = 0; i < 10; ++i) chord.push_back({0, kKey, 48 + 3 * i, key_speed(spec, 120.0)});
  for (int i = 0; i < 10; ++i) spread.push_back({i % 3, kKey, 60 + i, key_speed(spec, 30.0 + 9.0 * i)});
  for (int i = 0; i < 8; ++i) {
    all.push_back({0, kKey, 40 + 5 * i, key_speed(spec, 100.0)});
    all.push_back({40 + i, kHammer, 40 + 5 * i, 2.0 + 0.1 * i, 0.009});
  }
  all.push_back({20, kPress, 2, 0.3});
  std::sort(all.begin(), all.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
  std::sort(spread.begin(), spread.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
  scenes.push_back({"chord", chord});
  scenes.push_back({"spread", spread});
  scenes.push_back({"all", all});
  for (const Scene& sc : scenes) {
    OwnedCase<double> oc(spec);
    REQUIRE(oc.status == bdsm::Status::ok);
    bdsm::CaseNoise<double>& cn = *oc.cn;
    const Rendered r = render<double, true>(cn, sc.evs, n, 64);
    const bdsm::CaseBooks& b = cn.books();
    INFO(sc.name << " (" << sc.evs.size() << " events, first speed " << sc.evs[0].speed << ")");
    CHECK(b.max_balance_error < 1e-9);
    CHECK(cn.solver_failures() == 0);
    CHECK(cn.newton_iterations() > 0);
    // Cumulative books: injected = stored + everything booked out.
    CHECK(std::fabs(b.injected - (cn.energy() + b.out())) <= 1e-9 * b.injected);
    // Passivity of each felt: the actual dissipation is >= 0 up to rounding.
    CHECK(b.contact_actual_min >= -1e-12 * b.injected);
    CHECK(b.contact_dissipated > 0.0);
    CHECK(b.case_dissipated > 0.0);
    CHECK(b.caught > 0.0);
    CHECK(b.stolen == 0.0);
    if (sc.evs.size() > 1 && sc.evs[0].t == sc.evs[1].t) CHECK(cn.joint_solves() > 0);
    // Passivity of the whole: the stored energy never exceeds what was injected so far.
    double injected = 0.0;
    std::size_t e = 0;
    for (int k = 0; k < n; ++k) {
      while (e < sc.evs.size() && sc.evs[e].t <= k) {
        injected += 0.5 *
                    (sc.evs[e].kind == kHammer ? sc.evs[e].mass
                     : sc.evs[e].kind == kKey  ? spec.key.mass_kg
                                               : spec.pedals[sc.evs[e].index].impactor.mass_kg) *
                    sc.evs[e].speed * sc.evs[e].speed;
        ++e;
      }
      if (!(r.energy[static_cast<std::size_t>(k)] <= injected * (1.0 + 1e-12))) {
        FAIL("energy above the injected total at sample " << k);
        break;
      }
    }
    CHECK(std::fabs(injected - b.injected) <= 1e-12 * injected);
  }
}

TEST_CASE("CaseNoise: float banks keep the books to float rounding", "[case][T3]") {
  const bdsm::CaseNoiseSpec spec;
  OwnedCase<float> oc(spec);
  REQUIRE(oc.status == bdsm::Status::ok);
  std::vector<Ev> evs;
  for (int i = 0; i < 6; ++i) evs.push_back({0, kKey, 50 + 7 * i, key_speed(spec, 127.0)});
  evs.push_back({30, kHammer, 60, 3.0, 0.008});
  evs.push_back({50, kRelease, 2, 0.3});
  const Rendered r = render<float, true>(*oc.cn, evs, 4800, 128);
  const bdsm::CaseBooks& b = oc.cn->books();
  CHECK(oc.cn->solver_failures() == 0);
  CHECK(b.max_balance_error < 1e-5);
  CHECK(std::fabs(b.injected - (oc.cn->energy() + b.out())) <= 1e-5 * b.injected);
  CHECK(peak(r.mic[0]) > 0.0);
}

TEST_CASE("CaseNoise: louder key thump at ff (DESIGN.md L447, B20)", "[case][velocity]") {
  const bdsm::CaseNoiseSpec spec;
  const double fs = spec.fs;
  const int n30 = static_cast<int>(0.03 * fs);
  double last_force = 0.0, last_energy = 0.0, last_peak = 0.0;
  double e20 = 0.0, e120 = 0.0;
  for (int vel = 1; vel <= 127; vel += 7) {
    for (int note : {33, 60, 96}) {
      OwnedCase<double> oc(spec);
      REQUIRE(oc.status == bdsm::Status::ok);
      const Rendered r = render<double>(*oc.cn, {{0, kKey, note, key_speed(spec, vel)}}, n30, n30);
      if (note != 60) continue;
      const double f = peak(r.force);
      const double e = radiated(r, 0, n30, fs);
      const double p = std::max(peak(r.mic[0]), peak(r.mic[1]));
      INFO("velocity " << vel);
      CHECK(f > last_force);
      CHECK(e > last_energy);
      CHECK(p > last_peak);
      last_force = f;
      last_energy = e;
      last_peak = p;
    }
  }
  for (double vel : {20.0, 120.0}) {
    OwnedCase<double> oc(spec);
    const Rendered r = render<double>(*oc.cn, {{0, kKey, 60, key_speed(spec, vel)}}, n30, n30);
    (vel == 20.0 ? e20 : e120) = radiated(r, 0, n30, fs);
  }
  const double rise_db = 10.0 * std::log10(e120 / e20);
  INFO("thump energy rise from velocity 20 to 120: " << rise_db << " dB");
  CHECK(rise_db >= 20.0);
  // Hammer returns and pedals scale too.
  for (EvKind kind : {kHammer, kPress, kRelease}) {
    double lf = 0.0, le = 0.0;
    for (double v : {0.05, 0.1, 0.2, 0.4, 0.8, 1.6, 3.2}) {
      OwnedCase<double> oc(spec);
      const Rendered r = render<double>(*oc.cn, {{0, kind, kind == kHammer ? 60 : 2, v, 0.008}}, n30, n30);
      const double f = peak(r.force);
      const double e = radiated(r, 0, n30, fs);
      INFO("kind " << kind << " speed " << v);
      CHECK(f > lf);
      CHECK(e > le);
      lf = f;
      le = e;
    }
  }
}

TEST_CASE("CaseNoise: block-size invariance", "[case]") {
  const bdsm::CaseNoiseSpec spec;
  std::vector<Ev> evs = {{3, kKey, 60, 0.6},
                         {3, kKey, 64, 0.6},
                         {3, kKey, 67, 0.6},
                         {50, kHammer, 60, 2.0, 0.008},
                         {77, kPress, 2, 0.25},
                         {500, kKey, 30, 0.2},
                         {501, kHammer, 64, 1.1, 0.01},
                         {2047, kRelease, 2, 0.3},
                         {3000, kKey, 100, 1.1}};
  const int n = 6000;
  auto run = [&](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    OwnedCase<T> ref(spec);
    REQUIRE(ref.status == bdsm::Status::ok);
    const Rendered a = render<T>(*ref.cn, evs, n, n);
    CHECK(peak(a.mic[0]) > 0.0);
    for (int block : {1, 7, 32, 33, 64, 480}) {
      OwnedCase<T> oc(spec);
      const Rendered b = render<T>(*oc.cn, evs, n, block);
      INFO("block " << block);
      CHECK(b.mic[0] == a.mic[0]);
      CHECK(b.mic[1] == a.mic[1]);
      CHECK(b.force == a.force);
    }
    // The audited path renders the same samples.
    OwnedCase<T> au(spec);
    const Rendered c = render<T, true>(*au.cn, evs, n, 37);
    CHECK(c.mic[0] == a.mic[0]);
  };
  run(double{});
  run(float{});
}

TEST_CASE("CaseNoise: the case sleeps under the -110 dBFS bound and wakes exactly (B23)", "[case][sleep]") {
  const bdsm::CaseNoiseSpec spec;
  const double fs = spec.fs;
  const double bound = std::pow(10.0, spec.sleep_bound_dbfs / 20.0);
  OwnedCase<double> oc(spec);
  REQUIRE(oc.status == bdsm::Status::ok);
  bdsm::CaseNoise<double>& cn = *oc.cn;
  CHECK(cn.sleep_energy() ==
        bdsm::case_sleep_energy(cn.description(), fs, spec.output_scale_fs_per_pa, spec.sleep_bound_dbfs));
  const int n = static_cast<int>(6.0 * fs);
  const Rendered r = render<double, true>(cn, {{0, kKey, 60, key_speed(spec, 127.0)}}, n, 256);
  REQUIRE(cn.idle());
  // Find the sample after which the output is exactly zero for good.
  int last = n - 1;
  while (last > 0 && r.mic[0][static_cast<std::size_t>(last)] == 0.0f &&
         r.mic[1][static_cast<std::size_t>(last)] == 0.0f)
    --last;
  const double t_sleep = (last + 1) / fs;
  INFO("asleep after " << t_sleep << " s");
  CHECK(t_sleep > 0.1);
  CHECK(t_sleep < 5.0);
  // Over the hold before it (50 ms), every output sample was below the bound.
  const int hold = static_cast<int>(spec.sleep_hold_s * fs);
  double worst = 0.0;
  for (int k = last - hold; k <= last; ++k)
    for (const auto& m : r.mic)
      worst = std::max(worst, std::fabs(static_cast<double>(m[static_cast<std::size_t>(k)])));
  INFO("loudest of the last 50 ms: " << 20.0 * std::log10(worst * spec.output_scale_fs_per_pa) << " dBFS");
  CHECK(worst * spec.output_scale_fs_per_pa <= bound);
  const bdsm::CaseBooks& b = cn.books();
  CHECK(b.slept > 0.0);
  CHECK(b.slept <= cn.sleep_energy());
  CHECK(b.max_balance_error < 1e-9);
  CHECK(std::fabs(b.injected - (cn.energy() + b.out())) <= 1e-9 * b.injected);
  CHECK(cn.energy() == 0.0);

  // Idle: process() writes zeros and moves nothing.
  std::vector<float> z(1000, 1.0f);
  float* mz[2] = {z.data(), nullptr};
  const std::int64_t t0 = cn.sample_time();
  cn.process<true>(mz, 1000);
  CHECK(peak(z) == 0.0);
  CHECK(cn.sample_time() == t0 + 1000);
  CHECK(cn.idle());

  // Wake: a key bottom on the sleeping case renders exactly what a fresh case renders for the
  // same event at the same phase of the control tick.
  const std::int64_t t1 = cn.sample_time();
  const int phase = static_cast<int>(t1 % bdsm::kControlPeriod);
  const Ev hit{t1 + 5, kKey, 72, key_speed(spec, 90.0)};
  const Rendered w = render<double>(cn, {hit}, 9600, 100);
  OwnedCase<double> fresh(spec);
  std::vector<float> pre(static_cast<std::size_t>(phase));
  float* mp[2] = {pre.data(), nullptr};
  if (phase > 0) fresh.cn->process(mp, phase);
  Ev hit2 = hit;
  hit2.t = phase + 5;
  const Rendered f = render<double>(*fresh.cn, {hit2}, 9600, 100);
  CHECK(w.mic[0] == f.mic[0]);
  CHECK(w.mic[1] == f.mic[1]);
  CHECK(peak(w.mic[0]) > 0.0);
}

TEST_CASE("CaseNoise: more impacts than slots steal the oldest, and the books still close", "[case][T3]") {
  bdsm::CaseNoiseSpec spec;
  spec.slots = 2;
  OwnedCase<double> oc(spec);
  REQUIRE(oc.status == bdsm::Status::ok);
  bdsm::CaseNoise<double>& cn = *oc.cn;
  const Rendered r =
      render<double, true>(cn, {{0, kKey, 50, 0.8}, {0, kKey, 60, 0.8}, {2, kKey, 70, 0.8}}, 2400, 64);
  CHECK(cn.steals() == 1);
  CHECK(cn.books().stolen > 0.0);
  CHECK(cn.books().max_balance_error < 1e-9);
  CHECK(cn.solver_failures() == 0);
  CHECK(std::fabs(cn.books().injected - (cn.energy() + cn.books().out())) <= 1e-9 * cn.books().injected);
  CHECK(peak(r.mic[0]) > 0.0);
}

TEST_CASE("CaseNoise: the energy the M2 backcheck discards is what hammer_return puts into the case",
          "[case][T3]") {
  // A5's wiring, done by hand: when StringKey's backcheck catches the hammer (its velocity drops
  // from v < 0 to exactly 0 with every contact open by the catch distance, so no force acted in
  // that step), hand the hammer's mass and |v| to the case.
  const double fs = 48000.0;
  const bdsm::StringKeySpec ks = bdsm::default_piano_key(60, fs);
  bdsm::HeapArena karena(bdsm::StringKey<double>::required_bytes(ks));
  auto key = std::make_unique<bdsm::StringKey<double>>();
  REQUIRE(key->init(karena, ks) == bdsm::Status::ok);
  bdsm::CaseNoiseSpec cs;
  OwnedCase<double> oc(cs);
  REQUIRE(oc.status == bdsm::Status::ok);
  bdsm::CaseNoise<double>& cn = *oc.cn;
  REQUIRE(key->strike_velocity(110.0));
  REQUIRE(cn.key_bottom(60, key_speed(cs, 110.0)));
  double v_prev = key->hammer().velocity(0);
  double discarded = 0.0;
  for (int k = 0; k < static_cast<int>(0.2 * fs); ++k) {
    key->process<true>(nullptr, 1);
    const double v = key->hammer().velocity(0);
    if (v == 0.0 && v_prev < 0.0 && discarded == 0.0) {
      discarded = 0.5 * ks.hammer.mass_kg * v_prev * v_prev;
      REQUIRE(cn.hammer_return(60, ks.hammer.mass_kg, -v_prev));
    }
    v_prev = v;
    cn.process<true>(nullptr, 1);
  }
  REQUIRE(discarded > 0.0);
  CHECK(key->max_balance_error() < 1e-9);  // the key booked exactly 1/2 m v^2 as caught
  const double key_injected = 0.5 * cs.key.mass_kg * key_speed(cs, 110.0) * key_speed(cs, 110.0);
  CHECK(std::fabs(cn.books().injected - (key_injected + discarded)) <= 1e-12 * cn.books().injected);
  CHECK(cn.books().max_balance_error < 1e-9);
  CHECK(cn.solver_failures() == 0);
}
