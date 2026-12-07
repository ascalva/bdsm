// T4: stability fuzz. Random scenes (banks with 1-16 ports, a few with 17-32, rigid bodies,
// one-port damped elements on banks (ADR-0002 5.3: bilinear Kelvin-Voigt modes, some lossless),
// Craig-Bampton strings on hosts, rigid and spring-damper junctions, Hunt-Crossley contacts,
// random impulses), 1 s each. Pass: no NaN or Inf, and stored energy bounded by the initial energy
// plus the input work at every step,
//
//   E_k - E_0 - W_k - sum_{j<=k, impulse} min(|r_j|, cap S_j)
//       <= tol (E_0 + max(W_k, 0)) + 100 eps sum_{j<=k} G_j,
//
// with tol = 1e-2, eps = FLT_EPSILON, cap = 100 eps in float and tol = 1e-9, eps = DBL_EPSILON,
// cap = tol in double. G_j is step j's gross port work: rounding acts on the efforts and flows
// every solve handles, so it grows with sum G, while a structural energy source grows with the
// stored energy and fails the bound (ADR-0001 section 7).
// r_j = dE_j - (W_j - D_j) is the audit's residual on the (about ten) steps that carry an
// impulse, and S_j that step's energy scale: the input work's own rounding, up to cap S_j, is
// not counted as excess. (The float cap was tol, 1% of S_j, until external work booked at 98%
// of the truth passed.) An impulse on a port held by nearly redundant rigid rows does
// rounding-level work, amplified by the rows' conditioning (up to about 1000 eps G seen),
// which no fixed multiple of eps G bounds; a resting scene then failed at its first step.
// The double run also checks the per-step balance on steps whose contact solve converged,
// and every contact's actual work F dd - (V(d+) - V(d)) >= 0 on every step, converged or not.
// Newton non-convergences are reported, not failed: the random contacts span regimes far
// stiffer and faster than any instrument. T3 (the hammer) requires zero non-convergences.
//
// PM_FUZZ_SCENES sets the scene count of the audio path's sample type, pm::sample_t: double, or
// float in the float configuration (default 1000; the fuzz-full ctest entry runs 10000). The
// other type's run takes a tenth of it, or all of it from 10000 scenes up (so fuzz-full runs
// both types, and the double energy criterion, on all of its scenes). PM_FUZZ_FLOAT_SCENES and
// PM_FUZZ_DOUBLE_SCENES override the float and the double count. Any count from 1 up is a valid
// run: both types make the same checks on their counts (check_t4), the ones that confirm what
// the fuzz reached from 50 scenes run up; the T4_fuzz_quick ctest entry runs 10 (1 in the
// tenth's type).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/config.hpp"
#include "pm/junctions/cluster.hpp"
#include "pm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

/// The environment variable, or nullptr. (MSVC deprecates getenv, C4996; a test reading its
/// own configuration is the intended use.)
const char* env_value(const char* name) {
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
  return std::getenv(name);
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
}

int env_count(const char* name, int fallback) {
  const char* env = env_value(name);
  return env != nullptr ? std::max(1, std::atoi(env)) : fallback;
}

int scene_count() { return env_count("PM_FUZZ_SCENES", 1000); }

/// T4's scene count for sample type T (see the file comment).
template <class T>
int scene_count_for() {
  const int n = scene_count();
  const int other = n >= 10000 ? n : std::max(1, n / 10);
  return env_count(std::is_same_v<T, float> ? "PM_FUZZ_FLOAT_SCENES" : "PM_FUZZ_DOUBLE_SCENES",
                   std::is_same_v<T, pm::sample_t> ? n : other);
}

/// T4's energy bound for sample type T: tolerance on E0 + W+, and the rounding unit on sum G.
template <class T>
struct EnergyBound {
  static constexpr bool kFloat = sizeof(T) == sizeof(float);
  static constexpr double kTol = kFloat ? 1e-2 : 1e-9;
  static constexpr double kEps = kFloat ? static_cast<double>(std::numeric_limits<float>::epsilon())
                                        : std::numeric_limits<double>::epsilon();
  /// Cap on an impulse step's forgiven residual, per unit of the step's energy scale. Double:
  /// tol, which the per-step balance check enforces on its own. Float has no per-step check,
  /// and tol = 1e-2 forgave real errors of about 1% of S_j on every impulse step (external
  /// work booked at 98% of the truth passed); its cap is 100 FLT_EPSILON, a rounding level.
  static constexpr double kImpulseCap = kFloat ? 100.0 * kEps : kTol;
  /// The part of an impulse step's audit residual r = dE - (W - D) that the bound does not
  /// count as excess: the input work's own rounding, up to kImpulseCap times the step's energy
  /// scale. A larger residual is an error, not rounding, and stays in the excess.
  static double impulse_rounding(double residual, double step_scale) {
    return std::fmin(std::fabs(residual), kImpulseCap * step_scale);
  }
  /// The excess E - E0 - W, less the input work's own rounding (input_rounding: the sum of
  /// impulse_rounding over the impulse steps), as a fraction of the allowance
  /// tol (E0 + W+) + 100 eps sum G: the scene passes while this stays <= 1.
  static double ratio(double energy, double e0, double w_in, double gross_cum, double input_rounding) {
    return (energy - e0 - w_in - input_rounding) /
           (kTol * (e0 + std::fmax(w_in, 0.0)) + 100.0 * kEps * gross_cum + 1e-300);
  }
};

/// A step's energy scale: stored energy before and after, input plus dissipation, and the
/// gross port work of this and the previous step (a rigid junction projects away the
/// previous step's rounding residual; ADR-0001 section 7).
double step_scale(double eb, double ea, const pm::ClusterAudit& au, double prev_gross) {
  return std::fmax(std::fmax(std::fmax(eb, ea), std::fabs(au.ext_work) + au.dissipated),
                   std::fmax(std::fmax(au.gross_work, prev_gross), 1e-30));
}

struct FuzzStats {
  int scenes = 0;
  int rejected = 0;  // prepare() refused the topology (redundant rigid constraints)
  int nonfinite = 0;
  int energy_violations = 0;
  double worst_energy_ratio = 0.0;  // max over steps of EnergyBound::ratio (pass < 1)
  std::uint64_t worst_energy_seed = 0;
  double worst_balance_error = 0.0;  // double scenes only, steps whose contact solve converged
  std::uint64_t worst_balance_seed = 0;
  double worst_passivity = 0.0;  // double: most negative per-contact F dd - dV over the step scale
  std::uint64_t worst_passivity_seed = 0;
  int passivity_violations = 0;  // double: scenes with a contact below -1e-9 of the step scale
  // Steps whose booked dissipation is negative (below -1e-12 of the step scale): energy
  // booked as negative dissipation balances exactly, so the balance alone cannot see it.
  std::uint64_t negative_dissipation_steps = 0;
  double worst_dissipation = 0.0;  // most negative step dissipation over the step scale
  std::uint64_t newton_failures = 0;
  std::uint64_t contact_steps = 0;
  std::uint64_t unconverged_steps = 0;
  std::uint64_t bad_contact_states = 0;  // inactive contacts with F != 0 or converged false
  int max_bank_ports = 0;
  int banks_with_elements = 0;
  int elements = 0;
};

template <class T>
struct Scene {
  std::vector<std::unique_ptr<pmtest::OwnedBank<T>>> banks;
  std::vector<std::unique_ptr<pmtest::OwnedString<T>>> strings;
  std::unique_ptr<pmtest::OwnedCluster<T>> oc;
  struct Input {
    int step;
    bool to_string;
    int owner;
    int port;
    double effort;
  };
  std::vector<Input> inputs;
};

double log_uniform(std::mt19937_64& rng, double lo, double hi) {
  std::uniform_real_distribution<double> u(std::log(lo), std::log(hi));
  return std::exp(u(rng));
}

constexpr int kMaxFuzzBanks = 4;
constexpr int kMaxFuzzPorts = 32;     // ModalBank::kMaxPorts: the generic kernels (P > 4) run too
constexpr int kCommonFuzzPorts = 16;  // most banks draw 1-16 ports; about 8% draw 17-32
constexpr int kMaxFuzzElements = 4;   // one-port elements per bank (half the banks have some)
constexpr int kMaxFuzzStrings = 3;
constexpr int kMaxFuzzContacts = 3;

template <class T>
bool build_scene(Scene<T>& sc, std::uint64_t seed, double fs, double duration_s) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  auto irand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
  // Wide banks and one-port elements draw from their own stream, so the rest of a scene draws
  // as it did before they existed (a wide bank's extra weights excepted).
  std::mt19937_64 erng(seed ^ 0x5DEECE66DULL);
  auto eirand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(erng); };

  const int n_banks = irand(1, kMaxFuzzBanks);
  for (int b = 0; b < n_banks; ++b) {
    const bool rigid = uni(rng) < 0.15;
    const int modes = rigid ? 1 : irand(1, 24);
    int ports = irand(1, kCommonFuzzPorts);
    if (std::uniform_real_distribution<double>(0.0, 1.0)(erng) < 0.08)
      ports = eirand(kCommonFuzzPorts + 1, kMaxFuzzPorts);
    const int elements = eirand(0, 1) == 0 ? 0 : eirand(1, kMaxFuzzElements);
    auto ob = std::make_unique<pmtest::OwnedBank<T>>(modes, ports, fs, elements);
    for (int n = 0; n < modes; ++n) {
      pm::ModeCoeffs c;
      const double mass = log_uniform(rng, 1e-4, 10.0);
      pm::Status st;
      if (rigid) {
        st = pm::design_rigid_body(mass, fs, c);
      } else {
        const double f = log_uniform(rng, 20.0, 0.45 * fs);
        const double sigma = uni(rng) < 0.2 ? 0.0 : pm::decay_from_t60(log_uniform(rng, 0.02, 60.0));
        st = pm::design_resonant_mode(f, sigma, mass, fs, c);
      }
      if (st != pm::Status::ok) return false;
      ob->bank.set_mode(n, c);
      for (int p = 0; p < ports; ++p) ob->bank.set_weight(p, n, 2.0 * uni(rng) - 1.0);
    }
    for (int i = 0; i < elements; ++i) {
      // R from 1 to 3000 kg/s (10% lossless), k_c from 1e3 to 1e8 N/m (10% none), m_c from
      // 0.1 to 100 g: from a soft, nearly free mass to the bridge's stiff high-band element.
      const double R = log_uniform(erng, 1.0, 3000.0) * (eirand(0, 9) == 0 ? 0.0 : 1.0);
      const double k = log_uniform(erng, 1e3, 1e8) * (eirand(0, 9) == 0 ? 0.0 : 1.0);
      const double m = log_uniform(erng, 1e-4, 0.1);
      pm::ModeCoeffs c;
      if (pm::design_bilinear_mode(m, R, k, fs, c) != pm::Status::ok) return false;
      if (ob->bank.set_element(i, eirand(0, ports - 1), c) != pm::Status::ok) return false;
    }
    ob->bank.prepare();
    sc.banks.push_back(std::move(ob));
  }

  const int n_strings = irand(0, kMaxFuzzStrings);
  for (int s = 0; s < n_strings; ++s) {
    pm::StringPhysics sp;
    sp.length_m = log_uniform(rng, 0.05, 2.0);
    sp.core_diameter_m = log_uniform(rng, 0.5e-3, 2e-3);
    sp.youngs_pa = uni(rng) < 0.3 ? 0.0 : 2e11;
    sp.b1 = uni(rng) < 0.2 ? 0.0 : log_uniform(rng, 0.05, 5.0);
    sp.b2 = uni(rng) < 0.2 ? 0.0 : log_uniform(rng, 1e-11, 1e-8);
    sp.max_modes = irand(4, 48);
    sp.tension_n = pm::string_tension_for_f0(sp, log_uniform(rng, 27.5, 4000.0));
    const int interior = irand(1, 2);
    auto os = std::make_unique<pmtest::OwnedString<T>>(pm::string_mode_count(sp, fs), interior, fs);
    double pos[2] = {0.02 + 0.96 * uni(rng), 0.02 + 0.96 * uni(rng)};
    if (pm::configure_cb_string(
            os->str, sp, std::span<const double>(pos, static_cast<std::size_t>(interior))) != pm::Status::ok)
      return false;
    sc.strings.push_back(std::move(os));
  }

  // Room for every bank and string port as a solver port, and for each host's ports.
  constexpr int kPortRoom = kMaxFuzzBanks * kMaxFuzzPorts + 2 * kMaxFuzzStrings;
  typename pm::Cluster<T>::Capacity cap{.banks = n_banks,
                                        .strings = std::max(1, n_strings),
                                        .ports = kPortRoom,
                                        .junctions = 6,
                                        .contacts = kMaxFuzzContacts,
                                        .terms = 32,
                                        .host_ports = kPortRoom};
  sc.oc = std::make_unique<pmtest::OwnedCluster<T>>(cap, fs);
  pm::Cluster<T>& cl = sc.oc->cluster;
  for (auto& b : sc.banks) cl.add_bank(&b->bank);
  for (int s = 0; s < n_strings; ++s) {
    const int host = uni(rng) < 0.2 ? -1 : irand(0, n_banks - 1);
    const int hport = host >= 0 ? irand(0, sc.banks[static_cast<std::size_t>(host)]->bank.ports() - 1) : 0;
    const double r = uni(rng);
    const double w = r < 0.5 ? 1.0 : (r < 0.75 ? std::sqrt(0.1) : 0.1 + 0.9 * uni(rng));
    cl.add_string(&sc.strings[static_cast<std::size_t>(s)]->str, host, hport, w);
  }
  // Solver ports: a random selection of bank and string ports.
  std::vector<int> sports;
  for (int b = 0; b < n_banks; ++b)
    for (int p = 0; p < sc.banks[static_cast<std::size_t>(b)]->bank.ports(); ++p)
      if (uni(rng) < 0.6) {
        const int id = cl.bank_port(b, p);
        if (id >= 0) sports.push_back(id);
      }
  for (int s = 0; s < n_strings; ++s)
    for (int p = 0; p < sc.strings[static_cast<std::size_t>(s)]->str.interior_ports(); ++p)
      if (uni(rng) < 0.7) {
        const int id = cl.string_port(s, p);
        if (id >= 0) sports.push_back(id);
      }
  auto pick = [&]() {
    return sports[static_cast<std::size_t>(irand(0, static_cast<int>(sports.size()) - 1))];
  };
  if (!sports.empty()) {
    const int n_j = irand(0, 4);
    for (int j = 0; j < n_j; ++j) {
      pm::Term row[2];
      int count = 1;
      row[0] = {pick(), uni(rng) < 0.5 ? 1.0 : 0.3 + 1.2 * uni(rng)};
      if (sports.size() > 1 && uni(rng) < 0.85) {
        int other = pick();
        for (int tries = 0; other == row[0].port && tries < 8; ++tries) other = pick();
        if (other != row[0].port) {
          row[1] = {other, -(uni(rng) < 0.5 ? 1.0 : 0.3 + 1.2 * uni(rng))};
          count = 2;
        }
      }
      const std::span<const pm::Term> terms(row, static_cast<std::size_t>(count));
      if (uni(rng) < 0.3)
        cl.add_rigid(terms);
      else
        cl.add_spring_damper(terms, log_uniform(rng, 10.0, 1e7),
                             uni(rng) < 0.3 ? 0.0 : log_uniform(rng, 1e-3, 1e3));
    }
    const int n_c = irand(0, kMaxFuzzContacts);
    for (int c = 0; c < n_c && sports.size() > 1; ++c) {
      const int a = pick();
      int b2 = pick();
      for (int tries = 0; b2 == a && tries < 8; ++tries) b2 = pick();
      if (b2 == a) break;
      const pm::Term row[2] = {{a, 1.0}, {b2, -1.0}};
      const pm::ContactLaw law = pm::ContactLaw::from_reference(
          log_uniform(rng, 1.0, 2000.0), 1e-3, 1.5 + 2.0 * uni(rng), uni(rng) < 0.3 ? 0.0 : uni(rng));
      const int id = cl.add_contact(row, law);
      if (id >= 0) cl.set_contact_compression(id, (uni(rng) - 0.7) * 1e-3);
    }
  }
  if (cl.prepare() != pm::Status::ok) return false;

  // Impulses: Poisson, about 10 per second, on any bank or string interior port.
  const int steps = static_cast<int>(duration_s * fs);
  const int n_in = 1 + std::poisson_distribution<int>(10.0 * duration_s)(rng);
  for (int i = 0; i < n_in; ++i) {
    typename Scene<T>::Input in{};
    in.step = i == 0 ? 0 : irand(0, steps - 1);
    in.to_string = n_strings > 0 && uni(rng) < 0.5;
    if (in.to_string) {
      in.owner = irand(0, n_strings - 1);
      in.port = irand(0, sc.strings[static_cast<std::size_t>(in.owner)]->str.interior_ports() - 1);
    } else {
      in.owner = irand(0, n_banks - 1);
      in.port = irand(0, sc.banks[static_cast<std::size_t>(in.owner)]->bank.ports() - 1);
    }
    in.effort = (uni(rng) < 0.5 ? -1.0 : 1.0) * log_uniform(rng, 1e-3, 1e2);
    sc.inputs.push_back(in);
  }
  return true;
}

template <class T>
void run_scene(Scene<T>& sc, double fs, double duration_s, FuzzStats& st, std::uint64_t seed) {
  pm::Cluster<T>& cl = sc.oc->cluster;
  const int steps = static_cast<int>(duration_s * fs);
  const double e0 = cl.energy();
  double w_in = 0.0;
  double gross_cum = 0.0;
  double prev_gross = 0.0;
  double input_rounding = 0.0;
  bool finite = true;
  double worst_ratio = 0.0;
  double worst_passivity = 0.0;
  for (const auto& b : sc.banks) {
    st.max_bank_ports = std::max(st.max_bank_ports, b->bank.ports());
    st.elements += b->bank.elements();
    if (b->bank.elements() > 0) ++st.banks_with_elements;
  }
  for (int k = 0; k < steps && finite; ++k) {
    bool impulse = false;
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
      impulse = true;
      if (in.to_string)
        cl.external_string_effort(in.owner, in.port, in.effort);
      else
        cl.external_bank_effort(in.owner, in.port, in.effort);
    }
    const double eb = cl.energy();
    cl.template step<true>();
    const double ea = cl.energy();
    const pm::ClusterAudit& au = cl.last_audit();
    w_in += au.ext_work;
    gross_cum += au.gross_work;
    if (!std::isfinite(ea) || !std::isfinite(au.ext_work)) {
      finite = false;
      break;
    }
    const double denom = step_scale(eb, ea, au, prev_gross);
    if (impulse)
      input_rounding += EnergyBound<T>::impulse_rounding((ea - eb) - (au.ext_work - au.dissipated), denom);
    worst_ratio = std::fmax(worst_ratio, EnergyBound<T>::ratio(ea, e0, w_in, gross_cum, input_rounding));
    // Every booked dissipation (bank damping, dampers, contact laws, sleep) is >= 0 by
    // construction.
    if (au.dissipated < -1e-12 * denom) ++st.negative_dissipation_steps;
    st.worst_dissipation = std::fmin(st.worst_dissipation, au.dissipated / denom);
    bool all_converged = true;
    for (int c = 0; c < cl.contacts(); ++c) {
      const pm::ContactState& cst = cl.contact_state(c);
      all_converged = all_converged && cst.converged;
      st.contact_steps += cst.active ? 1u : 0u;
      // The state describes the final forces: outside the active set, F = 0 and converged.
      if (!cst.active && (cst.force != 0.0 || !cst.converged)) ++st.bad_contact_states;
    }
    if (!all_converged) ++st.unconverged_steps;
    if constexpr (sizeof(T) == sizeof(double)) {
      // Every contact's actual work, converged or not.
      worst_passivity = std::fmin(worst_passivity, au.contact_actual_dissipated_min / denom);
      // The per-step balance books each contact law's dissipation, so it also tests the
      // contact solve's residual: it is checked where the solve met its tolerance.
      if (all_converged) {
        const double err = std::fabs((ea - eb) - (au.ext_work - au.dissipated)) / denom;
        if (err > st.worst_balance_error) {
          st.worst_balance_error = err;
          st.worst_balance_seed = seed;
        }
      }
    }
    prev_gross = au.gross_work;
  }
  ++st.scenes;
  st.newton_failures += cl.newton_failures();
  if (!finite) ++st.nonfinite;
  if (worst_ratio > 1.0) ++st.energy_violations;
  if (worst_ratio > st.worst_energy_ratio) {
    st.worst_energy_ratio = worst_ratio;
    st.worst_energy_seed = seed;
  }
  if (worst_passivity < -1e-9) ++st.passivity_violations;
  if (worst_passivity < st.worst_passivity) {
    st.worst_passivity = worst_passivity;
    st.worst_passivity_seed = seed;
  }
}

template <class T>
FuzzStats fuzz(int scenes, std::uint64_t seed0, double duration_s) {
  const double fs = 48000.0;
  FuzzStats st;
  for (int i = 0; i < scenes; ++i) {
    Scene<T> sc;
    if (!build_scene(sc, seed0 + static_cast<std::uint64_t>(i), fs, duration_s)) {
      ++st.rejected;
      continue;
    }
    run_scene(sc, fs, duration_s, st, seed0 + static_cast<std::uint64_t>(i));
  }
  return st;
}

/// The checks both T4 cases make, of n scenes: whichever type gets the full count and whichever
/// the tenth depends on the configuration, so no check here depends on the type. At most a
/// fifth of the topologies may be refused (none in a run of fewer than five), and from 50 scenes
/// run up the fuzz must have reached the generic kernels, the wide banks and the one-port
/// elements.
void check_t4(const FuzzStats& st, int n) {
  CHECK(st.nonfinite == 0);
  CHECK(st.energy_violations == 0);
  CHECK(st.negative_dissipation_steps == 0);
  CHECK(st.bad_contact_states == 0);
  CHECK(st.rejected <= n / 5);
  if (st.scenes >= 50) {
    CHECK(st.max_bank_ports > 4);                 // the generic kernels (P > 4) ran
    CHECK(st.max_bank_ports > kCommonFuzzPorts);  // and wide banks
    CHECK(st.banks_with_elements > 0);
  }
}

}  // namespace

TEST_CASE("T4 stability fuzz, float", "[fuzz][T4]") {
  const int n = scene_count_for<float>();
  const FuzzStats st = fuzz<float>(n, 0x5eed0000ULL, 1.0);
  WARN("T4 float: " << st.scenes << " scenes run, " << st.rejected << " rejected topologies, " << st.nonfinite
                    << " non-finite, " << st.energy_violations << " energy violations, worst energy excess "
                    << st.worst_energy_ratio << " of the bound (seed " << st.worst_energy_seed << "), "
                    << st.contact_steps << " active contact steps, " << st.newton_failures
                    << " Newton failures, up to " << st.max_bank_ports << " ports per bank, " << st.elements
                    << " one-port elements on " << st.banks_with_elements << " banks");
  check_t4(st, n);
}

TEST_CASE("T4 stability fuzz, double with per-step balance and contact passivity", "[fuzz][T4]") {
  const int n = scene_count_for<double>();
  const FuzzStats st = fuzz<double>(n, 0xd0b1e000ULL, 1.0);
  WARN("T4 double: " << st.scenes << " scenes, " << st.rejected << " rejected, worst energy excess "
                     << st.worst_energy_ratio << " of the bound (seed " << st.worst_energy_seed
                     << "), worst per-step balance error (converged steps) " << st.worst_balance_error
                     << " (seed " << st.worst_balance_seed << "), worst contact passivity "
                     << st.worst_passivity << " (seed " << st.worst_passivity_seed << "), "
                     << st.unconverged_steps << " steps with an unconverged contact, " << st.newton_failures
                     << " Newton failures, " << st.contact_steps
                     << " active contact steps, worst dissipation " << st.worst_dissipation << ", up to "
                     << st.max_bank_ports << " ports per bank, " << st.elements << " one-port elements on "
                     << st.banks_with_elements << " banks");
  check_t4(st, n);
  CHECK(st.worst_balance_error < 1e-9);
  CHECK(st.passivity_violations == 0);
}

// Debug helper (hidden): PM_FUZZ_SEED=<n> [PM_FUZZ_DOUBLE=1] test_fuzz "[.debug]"
template <class T>
static void trace_seed(std::uint64_t seed) {
  const double fs = 48000.0;
  Scene<T> sc;
  REQUIRE(build_scene(sc, seed, fs, 1.0));
  pm::Cluster<T>& cl = sc.oc->cluster;
  WARN("banks " << sc.banks.size() << " strings " << sc.strings.size() << " contacts " << cl.contacts());
  WARN("scene topology: " << cl.describe());
  for (std::size_t b = 0; b < sc.banks.size(); ++b)
    WARN("bank " << b << ": modes " << sc.banks[b]->bank.modes() << " ports " << sc.banks[b]->bank.ports()
                 << " Y0(0,0) " << sc.banks[b]->bank.Y0(0, 0));
  int unconv = 0;
  auto replay = [&](int k) {
    for (int c = 0; c < cl.contacts(); ++c) {
      const auto& st = cl.contact_state(c);
      if (st.converged || unconv >= 3) continue;
      ++unconv;
      WARN("unconverged at step " << k << ": d0 " << st.start_compression << " ddf " << st.free_increment
                                  << " hTb " << st.half_T_b << " warm " << st.warm_start);
      const pm::ContactSolve sol =
          pm::solve_contact(cl.contact_law(c), st.start_compression, st.free_increment, st.half_T_b, 1.0 / fs,
                            st.warm_start, 200);
      WARN("  replay with 200 iterations (others' final forces): converged "
           << sol.converged << " after " << sol.iterations << " F " << sol.force << " (applied " << st.force
           << ")");
    }
  };
  const double e0 = cl.energy();
  double w_in = 0.0, gross_cum = 0.0, worst = 0.0, prev_g = 0.0, input_rounding = 0.0;
  int printed = 0;
  for (int k = 0; k < 48000 && printed < 8; ++k) {
    bool impulse = false;
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
      impulse = true;
      if (in.to_string)
        cl.external_string_effort(in.owner, in.port, in.effort);
      else
        cl.external_bank_effort(in.owner, in.port, in.effort);
    }
    const double eb = cl.energy();
    cl.template step<true>();
    const double ea = cl.energy();
    const auto& au = cl.last_audit();
    replay(k);
    w_in += au.ext_work;
    gross_cum += au.gross_work;
    const double denom = step_scale(eb, ea, au, prev_g);
    if (impulse)
      input_rounding += EnergyBound<T>::impulse_rounding((ea - eb) - (au.ext_work - au.dissipated), denom);
    const double ratio = EnergyBound<T>::ratio(ea, e0, w_in, gross_cum, input_rounding);
    bool conv = true;
    for (int c = 0; c < cl.contacts(); ++c) conv = conv && cl.contact_state(c).converged;
    const double berr = std::fabs((ea - eb) - (au.ext_work - au.dissipated)) / denom;
    prev_g = au.gross_work;
    if ((conv && berr > 1e-9) || au.contact_actual_dissipated_min < -1e-9 * denom) {
      ++printed;
      if (printed == 1) {
        for (std::size_t b = 0; b < sc.banks.size(); ++b)
          WARN("  bank " << b << " E " << sc.banks[b]->bank.energy());
        for (std::size_t i = 0; i < sc.strings.size(); ++i) {
          const auto& st = sc.strings[i]->str;
          const double coupling = st.v_b() * st.bank().flow_end(st.beta_port());
          WARN("  string " << i << " reaction " << cl.string_reaction(static_cast<int>(i)) << " v_b "
                           << st.v_b() << " host port flow " << sc.banks[0]->bank.flow_end(0));
          WARN("  string " << i << " E " << st.energy() << " = modes " << st.bank().energy() << " + vb*P "
                           << coupling << " + Mbb " << 0.5 * st.boundary_mass() * st.v_b() * st.v_b()
                           << " + Kbb " << 0.5 * st.boundary_stiffness() * st.u_b() * st.u_b() << "  (u_b "
                           << st.u_b() << " v_b " << st.v_b() << ")");
        }
      }
      std::string cs2;
      for (int c = 0; c < cl.contacts(); ++c) {
        const auto& st = cl.contact_state(c);
        cs2 += " [F=" + std::to_string(st.force) + " d=" + std::to_string(st.compression) +
               " act=" + std::to_string(st.active) + " it=" + std::to_string(st.iterations) + "]";
      }
      WARN("balance step " << k << ": rel " << berr << " E " << eb << " -> " << ea << " ext " << au.ext_work
                           << " diss " << au.dissipated << " cdiss " << au.contact_dissipated << " actual "
                           << au.contact_actual_dissipated << " (min " << au.contact_actual_dissipated_min
                           << ") constraint " << au.constraint_work << " gross " << au.gross_work
                           << " prediction " << au.prediction_error << cs2);
    }
    if (ratio > 2.0 * worst && ratio > 0.1) {
      worst = ratio;
      ++printed;
      std::string cs;
      for (int c = 0; c < cl.contacts(); ++c) {
        const auto& st = cl.contact_state(c);
        cs += " [F=" + std::to_string(st.force) + " d=" + std::to_string(st.compression) +
              " act=" + std::to_string(st.active) + " it=" + std::to_string(st.iterations) + "]";
      }
      for (int c = 0; c < cl.contacts(); ++c) {
        const auto& st = cl.contact_state(c);
        if (st.converged) continue;
        WARN("  unconverged contact " << c << ": d0 " << st.start_compression << " ddf " << st.free_increment
                                      << " hTb " << st.half_T_b << " warm " << st.warm_start);
      }
      WARN("step " << k << ": E " << eb << " -> " << ea << " ext " << au.ext_work << " W_in " << w_in
                   << " gross " << au.gross_work << " diss " << au.dissipated << " cdiss "
                   << au.contact_dissipated << " constraint " << au.constraint_work << " excess " << ratio
                   << " of the bound" << cs);
    }
  }
}

TEST_CASE("fuzz single seed trace", "[.debug]") {
  const char* seed_env = env_value("PM_FUZZ_SEED");
  REQUIRE(seed_env != nullptr);
  const std::uint64_t seed = std::strtoull(seed_env, nullptr, 0);
  if (env_value("PM_FUZZ_DOUBLE") != nullptr)
    trace_seed<double>(seed);
  else
    trace_seed<float>(seed);
}
