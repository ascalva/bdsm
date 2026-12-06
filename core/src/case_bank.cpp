// Case bank description: placeholder modes, port weights and mic radiation weights
// (case_bank.hpp has the model).
#include "pm/assemblies/case_bank.hpp"

#include <cmath>
#include <cstdint>

#include "pm/fp.hpp"

namespace pm {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSqrt2 = 1.41421356237309504880;
constexpr std::uint64_t kGolden = 0x9E3779B97F4A7C15ull;

bool finite_positive(double v) noexcept { return std::isfinite(v) && v > 0.0; }

/// splitmix64: a small, portable, seeded generator (the draws are part of the placeholder).
struct SplitMix64 {
  std::uint64_t state = 0;
  std::uint64_t next() noexcept {
    std::uint64_t z = (state += kGolden);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  /// Uniform in [0, 1) with 53 random bits.
  double uniform() noexcept { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
};

double distance_to_mic(const CaseBankSpec& s, const VirtualMicSpec& m) noexcept {
  const double dx = m.dx_m - s.centre_dx_m;
  const double dy = m.dy_m - s.centre_dy_m;
  const double dz = m.z_m - s.centre_z_m;
  return std::sqrt(fmadd(dx, dx, fmadd(dy, dy, dz * dz)));
}

/// Keyboard coordinate of port i of `count` evenly spaced ports (one port sits in the middle).
double port_coordinate(int i, int count) noexcept {
  return count > 1 ? static_cast<double>(i) / static_cast<double>(count - 1) : 0.5;
}

}  // namespace

void copy_board_mics(const BoardStandinSpec& board, CaseBankSpec& spec) noexcept {
  spec.mic_count = board.mic_count;
  for (int m = 0; m < CaseBankSpec::kMaxMics; ++m) spec.mics[m] = board.mics[m];
  spec.air_density_kg_m3 = board.air_density_kg_m3;
  spec.sound_speed_m_s = board.sound_speed_m_s;
}

Status validate(const CaseBankSpec& s) noexcept {
  const bool ok = s.modes >= 1 && s.modes <= CaseBankSpec::kMaxModes && finite_positive(s.min_freq_hz) &&
                  std::isfinite(s.max_freq_hz) && s.max_freq_hz > s.min_freq_hz && s.freq_jitter >= 0.0 &&
                  s.freq_jitter < 1.0 && finite_positive(s.loss_low) && s.loss_low < 1.0 &&
                  finite_positive(s.loss_high) && s.loss_high < 1.0 && finite_positive(s.modal_mass_kg) &&
                  s.keybed_ports >= 2 && s.keybed_ports <= CaseBankSpec::kMaxKeybedPorts &&
                  s.rail_ports >= 1 && s.rail_ports <= CaseBankSpec::kMaxRailPorts && s.max_order >= 1 &&
                  s.max_order <= 64 && s.participation_min > 0.0 && s.participation_min <= 1.0 &&
                  std::isfinite(s.radiating_area_m2) && s.radiating_area_m2 >= 0.0 &&
                  std::isfinite(s.centre_dx_m) && std::isfinite(s.centre_dy_m) &&
                  std::isfinite(s.centre_z_m) && s.mic_count >= 1 && s.mic_count <= CaseBankSpec::kMaxMics &&
                  finite_positive(s.air_density_kg_m3) && finite_positive(s.sound_speed_m_s);
  if (!ok) return Status::invalid_argument;
  for (int m = 0; m < s.mic_count; ++m) {
    const VirtualMicSpec& mic = s.mics[m];
    if (!(std::isfinite(mic.dx_m) && std::isfinite(mic.dy_m) && std::isfinite(mic.z_m)))
      return Status::invalid_argument;
    if (!(distance_to_mic(s, mic) >= 0.01)) return Status::invalid_argument;
  }
  return Status::ok;
}

std::size_t case_bank_bytes(const CaseBankSpec& spec) noexcept {
  if (validate(spec) != Status::ok) return 0;
  const auto c = static_cast<std::size_t>(spec.modes);
  return Arena::bytes_for<CaseMode>(c) +
         Arena::bytes_for<double>(static_cast<std::size_t>(CaseDescription::kMaxContactPorts) * c) +
         Arena::bytes_for<double>(static_cast<std::size_t>(CaseDescription::kMaxMics) * c);
}

Status case_bank_alloc(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept {
  if (validate(spec) != Status::ok) return Status::invalid_argument;
  const auto c = static_cast<std::size_t>(spec.modes);
  const std::span<CaseMode> mode = arena.alloc<CaseMode>(c);
  const std::span<double> weight =
      arena.alloc<double>(static_cast<std::size_t>(CaseDescription::kMaxContactPorts) * c);
  const std::span<double> ra = arena.alloc<double>(static_cast<std::size_t>(CaseDescription::kMaxMics) * c);
  if (mode.empty() || weight.empty() || ra.empty()) return Status::out_of_memory;
  out = CaseDescription{};
  out.mode_capacity = spec.modes;
  out.mode = mode;
  out.weight = weight;
  out.rad_accel = ra;
  return Status::ok;
}

Status case_bank_generate(const CaseBankSpec& s, CaseDescription& d) noexcept {
  if (validate(s) != Status::ok || s.modes > d.mode_capacity) return Status::invalid_argument;
  const int N = s.modes;
  const int K = s.keybed_ports;
  const int R = s.rail_ports;
  d.modes = N;
  d.keybed_ports = K;
  d.rail_ports = R;
  d.mics = s.mic_count;
  for (int p = 0; p < CaseDescription::kMaxContactPorts; ++p) d.port_y[p] = 0.0;
  for (int i = 0; i < K; ++i) d.port_y[d.keybed_port(i)] = port_coordinate(i, K);
  for (int i = 0; i < R; ++i) d.port_y[d.rail_port(i)] = port_coordinate(i, R);
  for (int m = 0; m < CaseDescription::kMaxMics; ++m)
    d.mic_distance_m[m] = m < s.mic_count ? distance_to_mic(s, s.mics[m]) : 0.0;
  // Unused rows stay zero, so a description reads the same whatever was in the arena.
  for (double& w : d.weight) w = 0.0;
  for (double& r : d.rad_accel) r = 0.0;

  const double log_span = std::log(s.max_freq_hz / s.min_freq_hz);
  const double two_pi = 2.0 * kPi;
  for (int n = 0; n < N; ++n) {
    SplitMix64 rng{s.seed + static_cast<std::uint64_t>(n) * kGolden};
    const double xi = rng.uniform() - 0.5;
    const double a_kb = s.participation_min + (1.0 - s.participation_min) * rng.uniform();
    const double th_kb = two_pi * rng.uniform();
    const double a_rail = s.participation_min + (1.0 - s.participation_min) * rng.uniform();
    const double th_rail = two_pi * rng.uniform();
    const double a_lyre = s.participation_min + (1.0 - s.participation_min) * rng.uniform();
    const double th_lyre = two_pi * rng.uniform();
    const double b_rad = s.participation_min + (1.0 - s.participation_min) * rng.uniform();
    const double sign = rng.uniform() < 0.5 ? -1.0 : 1.0;
    double dir[CaseBankSpec::kMaxMics];
    for (double& v : dir) v = 0.5 + 0.5 * rng.uniform();

    CaseMode& m = d.mode[static_cast<std::size_t>(n)];
    const double u = (static_cast<double>(n) + 0.5 + s.freq_jitter * xi) / static_cast<double>(N);
    m.freq_hz = s.min_freq_hz * std::exp(u * log_span);
    const double t = std::log(m.freq_hz / s.min_freq_hz) / log_span;
    m.loss_factor = fmadd(s.loss_high - s.loss_low, t, s.loss_low);
    m.decay_per_s = kPi * m.loss_factor * m.freq_hz;
    m.mass_kg = s.modal_mass_kg;
    const double j = std::round(static_cast<double>(s.max_order) * std::sqrt(m.freq_hz / s.max_freq_hz));
    m.order = j < 1.0 ? 1 : static_cast<int>(j);
    const double k = kPi * static_cast<double>(m.order);

    const auto cap = static_cast<std::size_t>(d.mode_capacity);
    const auto col = static_cast<std::size_t>(n);
    for (int i = 0; i < K; ++i) {
      const int p = d.keybed_port(i);
      d.weight[static_cast<std::size_t>(p) * cap + col] =
          a_kb * kSqrt2 * std::cos(fmadd(k, d.port_y[p], th_kb));
    }
    for (int i = 0; i < R; ++i) {
      const int p = d.rail_port(i);
      d.weight[static_cast<std::size_t>(p) * cap + col] =
          a_rail * kSqrt2 * std::cos(fmadd(k, d.port_y[p], th_rail));
    }
    d.weight[static_cast<std::size_t>(d.lyre_port()) * cap + col] = a_lyre * kSqrt2 * std::cos(th_lyre);
    const double area = sign * b_rad * s.radiating_area_m2;
    for (int mi = 0; mi < s.mic_count; ++mi)
      d.rad_accel[static_cast<std::size_t>(mi) * cap + col] =
          s.air_density_kg_m3 * area * dir[mi] / (two_pi * d.mic_distance_m[mi]);
  }
  return Status::ok;
}

Status make_case_bank(const CaseBankSpec& spec, Arena& arena, CaseDescription& out) noexcept {
  if (const Status s = case_bank_alloc(spec, arena, out); s != Status::ok) return s;
  return case_bank_generate(spec, out);
}

double case_sleep_energy(const CaseDescription& d, double fs, double output_scale,
                         double bound_dbfs) noexcept {
  if (d.modes <= 0 || d.modes > d.mode_capacity || d.mics <= 0) return 0.0;
  if (!(output_scale > 0.0) || !std::isfinite(output_scale) || !std::isfinite(bound_dbfs)) return 0.0;
  double g2[CaseDescription::kMaxMics] = {};
  for (int n = 0; n < d.modes; ++n) {
    const CaseMode& m = d.mode[static_cast<std::size_t>(n)];
    ModeCoeffs c;
    if (design_resonant_mode(m.freq_hz, m.decay_per_s, m.mass_kg, fs, c) != Status::ok) return 0.0;
    const double omega = std::sqrt(c.stiffness / c.mass);
    const double sigma = 0.5 * c.damping / c.mass;
    const double gain = (omega + 2.0 * sigma) * std::sqrt(2.0 / c.mass);
    for (int mi = 0; mi < d.mics; ++mi) {
      const double g = std::fabs(d.rad_accel_at(mi, n)) * gain;
      g2[mi] = fmadd(g, g, g2[mi]);
    }
  }
  double gmax = 0.0;
  for (int mi = 0; mi < d.mics; ++mi) gmax = std::fmax(gmax, std::sqrt(g2[mi]));
  if (!(gmax > 0.0)) return 0.0;  // the mics hear nothing: no output bound to keep
  const double level = std::pow(10.0, bound_dbfs / 20.0) / (output_scale * gmax);
  return level * level;
}

}  // namespace pm
