// T4: stability fuzz. Random scenes (banks, rigid bodies, Craig-Bampton strings on hosts,
// rigid and spring-damper junctions, Hunt-Crossley contacts, random impulses), 1 s each.
// Pass: no NaN or Inf, and stored energy never exceeds initial energy plus input work.
// Newton non-convergences are reported, not failed: the random contacts span regimes far
// stiffer and faster than any instrument, and the solver's passive fallback keeps the
// energy bound even then. T3 (the hammer) requires zero non-convergences.
//
// PM_FUZZ_SCENES sets the scene count (default 1000; the fuzz-full ctest entry runs 10000).
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/junctions/cluster.hpp"
#include "pm/resonators/string_modes.hpp"

#include "test_util.hpp"

namespace {

int scene_count() {
  if (const char* env = std::getenv("PM_FUZZ_SCENES")) return std::max(1, std::atoi(env));
  return 1000;
}

struct FuzzStats {
  int scenes = 0;
  int rejected = 0;  // prepare() refused the topology (redundant rigid constraints)
  int nonfinite = 0;
  int energy_violations = 0;
  double worst_energy_excess = 0.0;  // max (E - E0 - W) / (E0 + W + tiny)
  double worst_balance_error = 0.0;  // double scenes only
  std::uint64_t worst_seed = 0;      // scene with the largest energy excess or balance error
  std::uint64_t newton_failures = 0;
  std::uint64_t contact_steps = 0;
  std::uint64_t unconverged_steps = 0;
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

template <class T>
bool build_scene(Scene<T>& sc, std::uint64_t seed, double fs, double duration_s) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> uni(0.0, 1.0);
  auto irand = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };

  const int n_banks = irand(1, 4);
  for (int b = 0; b < n_banks; ++b) {
    const bool rigid = uni(rng) < 0.15;
    const int modes = rigid ? 1 : irand(1, 24);
    const int ports = irand(1, 4);
    auto ob = std::make_unique<pmtest::OwnedBank<T>>(modes, ports, fs);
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
    ob->bank.prepare();
    sc.banks.push_back(std::move(ob));
  }

  const int n_strings = irand(0, 3);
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

  typename pm::Cluster<T>::Capacity cap{.banks = n_banks,
                                        .strings = std::max(1, n_strings),
                                        .ports = 24,
                                        .junctions = 6,
                                        .contacts = 3,
                                        .terms = 32,
                                        .host_ports = 16};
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
      if (uni(rng) < 0.6) sports.push_back(cl.bank_port(b, p));
  for (int s = 0; s < n_strings; ++s)
    for (int p = 0; p < sc.strings[static_cast<std::size_t>(s)]->str.interior_ports(); ++p)
      if (uni(rng) < 0.7) sports.push_back(cl.string_port(s, p));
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
    const int n_c = irand(0, 2);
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
  bool finite = true;
  double worst_excess = 0.0;
  for (int k = 0; k < steps && finite; ++k) {
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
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
    // Rounding acts on the gross work (forces times flows at every port), not on the
    // stored energy, which can be tiny when constraints immobilize a forced port.
    const double scale = e0 + std::fmax(w_in, 0.0) + gross_cum + 1e-30;
    worst_excess = std::fmax(worst_excess, (ea - e0 - w_in) / scale);
    bool all_converged = true;
    for (int c = 0; c < cl.contacts(); ++c) all_converged = all_converged && cl.contact_state(c).converged;
    if (!all_converged) ++st.unconverged_steps;
    // The per-step balance holds where the contact law is met; a step whose Newton solve
    // hit the iteration cap uses the passive fallback, which dissipates a little more
    // than the law (checked by the energy bound instead).
    if constexpr (sizeof(T) == sizeof(double)) {
      if (!all_converged) {
        prev_gross = au.gross_work;
        continue;
      }
      const double err = (ea - eb) - (au.ext_work - au.dissipated);
      const double denom = std::fmax(std::fmax(std::fmax(eb, ea), std::fabs(au.ext_work) + au.dissipated),
                                     std::fmax(std::fmax(au.gross_work, prev_gross), 1e-30));
      if (std::fabs(err) / denom > st.worst_balance_error) {
        st.worst_balance_error = std::fabs(err) / denom;
        st.worst_seed = seed;
      }
    }
    prev_gross = au.gross_work;
    for (int c = 0; c < cl.contacts(); ++c) st.contact_steps += cl.contact_state(c).active ? 1u : 0u;
  }
  ++st.scenes;
  st.newton_failures += cl.newton_failures();
  if (!finite) ++st.nonfinite;
  // Float rounding allows a tiny excess; anything structural would be orders larger.
  const double tol = sizeof(T) == sizeof(float) ? 1e-3 : 1e-9;
  if (worst_excess > tol) ++st.energy_violations;
  if (worst_excess > st.worst_energy_excess) {
    st.worst_energy_excess = worst_excess;
    if constexpr (sizeof(T) == sizeof(float)) st.worst_seed = seed;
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

}  // namespace

TEST_CASE("T4 stability fuzz, float audio path", "[fuzz][T4]") {
  const int n = scene_count();
  const FuzzStats st = fuzz<float>(n, 0x5eed0000ULL, 1.0);
  WARN("T4 float: " << st.scenes << " scenes run, " << st.rejected << " rejected topologies, " << st.nonfinite
                    << " non-finite, " << st.energy_violations << " energy violations, worst excess "
                    << st.worst_energy_excess << ", " << st.contact_steps << " active contact steps, "
                    << st.newton_failures << " Newton failures, worst seed " << st.worst_seed);
  CHECK(st.nonfinite == 0);
  CHECK(st.energy_violations == 0);
  CHECK(st.rejected < n / 5);
}

TEST_CASE("T4 stability fuzz, double with per-step balance", "[fuzz][T4]") {
  const int n = std::max(1, scene_count() / 10);
  const FuzzStats st = fuzz<double>(n, 0xd0b1e000ULL, 1.0);
  WARN("T4 double: " << st.scenes << " scenes, worst per-step balance error (converged steps) "
                     << st.worst_balance_error << ", " << st.unconverged_steps
                     << " steps with an unconverged contact"
                     << ", worst excess " << st.worst_energy_excess << ", " << st.newton_failures
                     << " Newton failures, worst seed " << st.worst_seed);
  CHECK(st.nonfinite == 0);
  CHECK(st.energy_violations == 0);
  CHECK(st.worst_balance_error < 1e-9);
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
      WARN("  replay with 200 iterations: converged " << sol.converged << " after " << sol.iterations << " F "
                                                      << sol.force);
    }
  };
  const double e0 = cl.energy();
  double w_in = 0.0, gross_cum = 0.0, worst = 0.0, prev_g = 0.0;
  int printed = 0;
  for (int k = 0; k < 48000 && printed < 8; ++k) {
    for (const auto& in : sc.inputs) {
      if (in.step != k) continue;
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
    const double excess = (ea - e0 - w_in) / (e0 + std::fmax(w_in, 0.0) + gross_cum + 1e-30);
    bool conv = true;
    for (int c = 0; c < cl.contacts(); ++c) conv = conv && cl.contact_state(c).converged;
    const double berr = std::fabs((ea - eb) - (au.ext_work - au.dissipated)) /
                        std::fmax(std::fmax(std::fmax(eb, ea), std::fabs(au.ext_work) + au.dissipated),
                                  std::fmax(std::fmax(au.gross_work, prev_g), 1e-30));
    prev_g = au.gross_work;
    if (conv && berr > 1e-9 && printed < 8) {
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
                           << " diss " << au.dissipated << " cdiss " << au.contact_dissipated
                           << " constraint " << au.constraint_work << " gross " << au.gross_work
                           << " prediction " << au.prediction_error << cs2);
    }
    if (excess > 2.0 * worst && excess > 1e-4) {
      worst = excess;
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
                   << au.contact_dissipated << " constraint " << au.constraint_work << " excess " << excess
                   << cs);
    }
  }
}

TEST_CASE("fuzz single seed trace", "[.debug]") {
  const char* seed_env = std::getenv("PM_FUZZ_SEED");
  REQUIRE(seed_env != nullptr);
  const std::uint64_t seed = std::strtoull(seed_env, nullptr, 0);
  if (std::getenv("PM_FUZZ_DOUBLE") != nullptr)
    trace_seed<double>(seed);
  else
    trace_seed<float>(seed);
}
