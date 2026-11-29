// Hunt-Crossley contact: discrete-gradient identities, Newton solver, and T3 (energy
// balance with contacts, double build, zero Newton non-convergences).
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <random>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/junctions/contact.hpp"

#include "test_util.hpp"

namespace {

constexpr double kT = 1.0 / 48000.0;

/// |F - Phi(x(F))| of the scalar problem F = Phi(d0, d0 + ddf - h F).
double contact_residual(const pm::ContactLaw& law, double d0, double ddf, double h, double F) {
  double phi = 0.0;
  double dphi = 0.0;
  law.force(d0, d0 + ddf - h * F, kT, phi, dphi);
  return std::fabs(F - phi);
}

/// The scalar root by bisection of the increasing R(F) on [0, Phi(d0 + ddf)], to the last bit.
double bisection_root(const pm::ContactLaw& law, double d0, double ddf, double h) {
  double hi = 0.0;
  double dphi = 0.0;
  law.force(d0, d0 + ddf, kT, hi, dphi);
  double lo = 0.0;
  for (int i = 0; i < 2000; ++i) {
    const double mid = 0.5 * (lo + hi);
    if (mid <= lo || mid >= hi) break;
    double phi = 0.0;
    law.force(d0, d0 + ddf - h * mid, kT, phi, dphi);
    if (mid - phi > 0.0)
      hi = mid;
    else
      lo = mid;
  }
  return 0.5 * (lo + hi);
}

/// A converged result must be a root: residual within 1e-9 of the force, or within 4x the
/// residual of the bisection root (the precision floor: evaluation noise times 1 + kappa).
bool is_root(const pm::ContactLaw& law, double d0, double ddf, double h, double F) {
  const double ref = bisection_root(law, d0, ddf, h);
  const double allowed =
      std::fmax(1e-9 * std::fmax(F, pm::kContactTinyForce), 4.0 * contact_residual(law, d0, ddf, h, ref));
  return contact_residual(law, d0, ddf, h, F) <= allowed &&
         std::fabs(F - ref) <= 1e-8 * std::fmax(ref, pm::kContactTinyForce);
}

}  // namespace

TEST_CASE("discrete-gradient force conserves the potential exactly", "[contact]") {
  const pm::ContactLaw law = pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.0);
  for (double d0 : {-2e-4, 0.0, 1e-5, 3e-4, 8e-4}) {
    for (double d1 : {-1e-4, 2e-6, 3.00001e-4, 5e-4, 1.2e-3}) {
      if (d0 == d1) continue;
      double f = 0.0, df = 0.0;
      law.elastic(d0, d1, f, df);
      // F_el (d1 - d0) = V(d1) - V(d0): energy-conserving by construction.
      const double dv = law.potential(d1) - law.potential(d0);
      CHECK(f * (d1 - d0) == Catch::Approx(dv).epsilon(1e-10).margin(1e-24));
      CHECK(f >= 0.0);
      CHECK(df >= 0.0);  // secant slope of a convex potential rises with d1
    }
  }
  // On both sides of the series/quotient switch, the force matches a long-double quotient.
  auto reference = [&](long double a, long double b) {
    const long double e = static_cast<long double>(law.alpha) + 1.0L;
    return static_cast<long double>(law.k) * (std::pow(b, e) - std::pow(a, e)) / (e * (b - a));
  };
  double f_series = 0.0, d = 0.0;
  for (double rel : {0.99e-4, 1.01e-4, 1e-6}) {
    const double d0 = 4e-4, d1 = 4e-4 * (1.0 + rel);
    law.elastic(d0, d1, f_series, d);
    const long double ref = reference(static_cast<long double>(d0), static_cast<long double>(d1));
    CHECK(f_series == Catch::Approx(static_cast<double>(ref)).epsilon(1e-11));
  }
  // Continuous limit: F_el(d, d) -> k d^alpha.
  law.elastic(5e-4, 5e-4 * (1.0 + 1e-9), f_series, d);
  CHECK(f_series == Catch::Approx(law.k * std::pow(5e-4, law.alpha)).epsilon(1e-8));
}

TEST_CASE("damping dissipates and never creates energy, clamped or not", "[contact]") {
  const pm::ContactLaw law = pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.5);
  const double T = 1.0 / 48000.0;
  for (double d0 : {1e-5, 3e-4, 8e-4}) {
    for (double dd : {-5e-4, -1e-4, -1e-6, 1e-6, 1e-4}) {
      CHECK(law.step_dissipation(d0, d0 + dd, T) >= 0.0);
    }
  }
}

TEST_CASE("contact law validation: from_reference and valid() refuse bad or non-finite input", "[contact]") {
  constexpr double inf = std::numeric_limits<double>::infinity();
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  using pm::ContactLaw;
  CHECK(ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1).valid());
  CHECK(ContactLaw::from_reference(2000.0, 1e-3, 1.0, 0.0).valid());
  for (const double f : {0.0, -1.0, inf, nan})
    CHECK_FALSE(ContactLaw::from_reference(f, 1e-3, 2.6, 0.1).valid());
  // d_ref = 0 used to give k = c = inf, which valid() accepted (a contact that never pushes).
  for (const double d : {0.0, -1e-3, inf, nan})
    CHECK_FALSE(ContactLaw::from_reference(130.0, d, 2.6, 0.1).valid());
  for (const double a : {0.8, -2.0, inf, nan})
    CHECK_FALSE(ContactLaw::from_reference(130.0, 1e-3, a, 0.1).valid());
  for (const double l : {-0.1, inf, nan})
    CHECK_FALSE(ContactLaw::from_reference(130.0, 1e-3, 2.6, l).valid());
  CHECK_FALSE(ContactLaw::from_reference(130.0, 1e-300, 3.5, 0.0).valid());  // k overflows
  CHECK_FALSE(ContactLaw::from_reference(1e300, 1e-3, 3.5, 1.0).valid());    // c overflows
  ContactLaw law = ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  law.k = inf;
  CHECK_FALSE(law.valid());
  law = ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  law.c = inf;
  CHECK_FALSE(law.valid());
  law = ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  law.alpha = inf;
  CHECK_FALSE(law.valid());
}

TEST_CASE("solve_contact converges and returns a passive force when capped", "[contact]") {
  const double T = kT;
  const pm::ContactLaw felt = pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  // Piano regime: warm start near the previous force.
  const double h_felt = 0.5 * T * 0.22;
  pm::ContactSolve s = pm::solve_contact(felt, 4e-4, 1e-6, h_felt, T, 10.0);
  CHECK(s.converged);
  CHECK(s.iterations <= 6);
  CHECK(contact_residual(felt, 4e-4, 1e-6, h_felt, s.force) <= 1e-9 * s.force);
  // Open and cannot close: exactly zero, no iterations.
  s = pm::solve_contact(felt, -1e-4, 5e-5, 1e-6, T, 0.0);
  CHECK(s.force == 0.0);
  CHECK(s.iterations == 0);
  // A brutally stiff contact with a cold start still converges in the log-x variable, also
  // from d0 > 0 when the root releases past x = 0 (an F step: log x cannot reach it).
  const pm::ContactLaw stiff = pm::ContactLaw::from_reference(2000.0, 1e-3, 3.5, 0.0);
  const double h_stiff = 0.5 * T * 50.0;
  for (const double d0 : {0.0, 1e-4, 2e-4, 3e-4, 4e-4}) {
    const double ddf = 2e-4 - 1.5 * d0;
    s = pm::solve_contact(stiff, d0, ddf, h_stiff, T, 0.0, 12);
    INFO("d0 " << d0);
    CHECK(s.converged);
    CHECK(contact_residual(stiff, d0, ddf, h_stiff, s.force) <= 1e-9 * s.force);
    CHECK(is_root(stiff, d0, ddf, h_stiff, s.force));
  }
  // Capped at one iteration: the fallback must not create energy.
  s = pm::solve_contact(stiff, 1e-4, 3e-4, h_stiff, T, 0.0, 1);
  CHECK_FALSE(s.converged);
  const double x = 1e-4 + 3e-4 - h_stiff * s.force;
  double fe = 0.0, dfe = 0.0;
  stiff.elastic(1e-4, x, fe, dfe);
  CHECK((s.force - fe) * (x - 1e-4) >= -1e-18);  // work beyond the stored energy is >= 0
}

TEST_CASE("solve_contact: a release past x = 0 from d0 > 0 is solved, not stalled (conf11)", "[contact]") {
  // The root has x* < 0 (the contact opens within the step). The secant Phi(d0, x) tends to
  // V(d0) / d0 as x -> 0+, so log-x iterates crept to x = 3e-20 and the step test reported
  // convergence at F = 0.069 N against a root of 0.106 N (residual 109%).
  pm::ContactLaw law;
  law.k = 90222490.250208214;
  law.alpha = 1.635864466557615;
  law.c = 0.0;
  const double d0 = 7.6022432586094172e-06;
  const double ddf = -2.4703357449652418e-06;
  const double h = 7.4019077889652082e-05;
  const pm::ContactSolve s = pm::solve_contact(law, d0, ddf, h, kT, 0.003346742941209499);
  CHECK(s.converged);
  CHECK(s.force == Catch::Approx(0.10633538449).epsilon(1e-9));
  CHECK(d0 + ddf - h * s.force < 0.0);
  CHECK(contact_residual(law, d0, ddf, h, s.force) <= 1e-9 * s.force);
}

TEST_CASE("solve_contact: an overflowing log-x step bisects instead of converging (conf13)", "[contact]") {
  // Warm start 5e-20 m above x = 0 and above the root: L / L' overflowed exp, the step went
  // to F = -inf, inf <= 1e-9 inf passed the step test, and the solver returned F = 0 flagged
  // converged while the contact compressed (about 0.47 J created in one step).
  const pm::ContactLaw law = pm::ContactLaw::from_reference(2000.0, 1e-3, 3.0, 0.0);
  const double d0 = 5e-4, ddf = 5e-4, h = 1.2e-5;
  const pm::ContactSolve s = pm::solve_contact(law, d0, ddf, h, kT, 83.333333333333329);
  CHECK(s.converged);
  CHECK(s.force == Catch::Approx(75.9295978983).epsilon(1e-9));
  CHECK(contact_residual(law, d0, ddf, h, s.force) <= 1e-9 * s.force);
}

TEST_CASE("solve_contact on random problems over the fuzz law ranges matches bisection", "[contact]") {
  // Four families of 30 000 problems: general, releasing from d0 > 0 (roots on both sides
  // of x = 0), stiff near release (constructed with 0 < x* < d0/20 and kappa* in [1, 1e4]),
  // and damped felt (lambda 0.3-1.5 s/m) releasing. Warm starts: cold, near the root,
  // anywhere in the bracket, or far. Every converged result must be a root (is_root); every
  // capped one must be passive up to the rounding of its compression increment.
  std::mt19937_64 rng(0x5a3b1eULL);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  auto log_u = [&](double lo, double hi) {
    return std::exp(std::log(lo) + u(rng) * (std::log(hi) - std::log(lo)));
  };
  constexpr double kEps = std::numeric_limits<double>::epsilon();
  long total_unconverged = 0;
  for (int fam = 0; fam < 4; ++fam) {
    long problems = 0, unconverged = 0, false_converged = 0, active_fallbacks = 0;
    while (problems < 30000) {
      const double alpha = fam == 3 ? 2.2 + 1.3 * u(rng) : 1.5 + 2.0 * u(rng);
      const double lambda = fam == 3 ? 0.3 + 1.2 * u(rng) : (u(rng) < 0.3 ? 0.0 : u(rng));
      const pm::ContactLaw law = pm::ContactLaw::from_reference(log_u(1.0, 2000.0), 1e-3, alpha, lambda);
      double d0 = 0.0, ddf = 0.0, h = 0.0;
      if (fam == 0) {
        d0 = (u(rng) - 0.5) * 2e-3;
        ddf = (u(rng) < 0.5 ? -1.0 : 1.0) * log_u(1e-8, 1e-3);
        h = 0.5 * kT * log_u(1e-4, 1e3);
      } else if (fam == 1) {
        d0 = log_u(1e-6, 1e-3);
        ddf = -d0 * log_u(0.2, 3.0);
        h = 0.5 * kT * log_u(1e-4, 1e3);
      } else if (fam == 2) {
        d0 = log_u(1e-5, 1e-3);
        const double xs = d0 * log_u(1e-6, 0.05);
        double phi = 0.0, dphi = 0.0;
        law.force(d0, xs, kT, phi, dphi);
        if (!(phi > 0.0 && dphi > 0.0)) continue;
        h = log_u(1.0, 1e4) / dphi;
        ddf = xs + h * phi - d0;
      } else {
        d0 = log_u(1e-5, 1e-3);
        ddf = (u(rng) - 0.5) * 2.0 * d0;
        h = 0.5 * kT * log_u(1e-2, 10.0);
      }
      if (d0 <= 0.0 && d0 + ddf <= 0.0) continue;
      double phi_hi = 0.0, dphi = 0.0;
      law.force(d0, d0 + ddf, kT, phi_hi, dphi);
      if (!(phi_hi > 0.0)) continue;
      const double ref = bisection_root(law, d0, ddf, h);
      if (fam == 3 && !(d0 + ddf - h * ref < d0)) continue;
      const double w = u(rng);
      const double warm = w < 0.25   ? 0.0
                          : w < 0.5  ? ref * (1.0 + 0.05 * (u(rng) - 0.5))
                          : w < 0.75 ? 1.2 * phi_hi * u(rng)
                                     : log_u(1e-3, 1e4);
      ++problems;
      const pm::ContactSolve s = pm::solve_contact(law, d0, ddf, h, kT, warm);
      if (s.converged) {
        if (!is_root(law, d0, ddf, h, s.force)) ++false_converged;
        continue;
      }
      ++unconverged;
      const double x = d0 + ddf - h * s.force;
      double fe = 0.0, dfe = 0.0;
      law.elastic(d0, x, fe, dfe);
      const double size = std::fabs(s.force) + std::fabs(fe);
      const double tol =
          1e-12 * size * std::fabs(x - d0) + 16.0 * kEps * size * (std::fabs(d0) + std::fabs(ddf));
      if ((s.force - fe) * (x - d0) < -tol) ++active_fallbacks;  // F dd - dV < 0
    }
    INFO("family " << fam);
    CHECK(false_converged == 0);
    CHECK(active_fallbacks == 0);
    CHECK(unconverged < problems / 5);  // a coarse guard: the counts are reported below
    WARN("solve_contact family " << fam << ": " << problems << " problems, " << unconverged
                                 << " not converged in 6 iterations, " << false_converged
                                 << " false convergences");
    total_unconverged += unconverged;
  }
  WARN("solve_contact: " << total_unconverged << " of 120000 random problems not converged in 6 iterations");
}

TEST_CASE("hammer bouncing off a rigid wall: restitution and energy", "[contact]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> hammer(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(0.008, fs, c) == pm::Status::ok);
  hammer.bank.set_mode(0, c);
  hammer.bank.set_weight(0, 0, 1.0);
  for (double lambda : {0.0, 0.3}) {
    pmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 1, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ih = cl.add_bank(&hammer.bank);
    const pm::Term row[1] = {{cl.bank_port(ih, 0), 1.0}};  // compression rate = hammer velocity
    REQUIRE(cl.add_contact(row, pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, lambda)) == 0);
    REQUIRE(cl.prepare() == pm::Status::ok);
    cl.set_contact_compression(0, -1e-5);
    hammer.bank.set_state(0, 0.0, 2.0);
    pmtest::AuditRun<double> audit;
    for (int k = 0; k < 2000; ++k) audit.step(cl, 1e-30);
    const double v_out = hammer.bank.velocity(0);
    CHECK(v_out < 0.0);
    if (lambda == 0.0) {
      CHECK(v_out == Catch::Approx(-2.0).epsilon(1e-9));  // elastic: exact restitution
    } else {
      CHECK(-v_out < 2.0);  // damped: restitution below 1
      CHECK(-v_out > 1.0);
    }
    CHECK(audit.max_rel_error < 1e-12);
    CHECK(cl.newton_failures() == 0);
  }
}

// T3: per-sample balance error < 1e-9 (double), zero Newton non-convergences, on the M2
// key (hammer, two polarizations, one bridge segment on a lumped board).
TEST_CASE("T3 energy balance with contacts on the M2 key", "[contact][T3]") {
  const double fs = 48000.0;
  for (int note : {21, 60, 96}) {
    for (int unison : {1, 3}) {
      for (double vel : {10.0, 64.0, 127.0}) {
        pm::StringKeySpec spec = pm::default_piano_key(note, fs);
        spec.unison = unison;
        auto arena = std::make_unique<pm::HeapArena>(pm::StringKey<double>::required_bytes(spec));
        auto key = std::make_unique<pm::StringKey<double>>();
        REQUIRE(key->init(*arena, spec) == pm::Status::ok);
        key->strike_velocity(vel);
        key->process<true>(nullptr, static_cast<int>(0.15 * fs));
        INFO("note " << note << " unison " << unison << " velocity " << vel);
        CHECK(key->max_balance_error() < 1e-9);
        CHECK(key->newton_failures() == 0);
        CHECK(key->newton_iterations() > 0);
      }
    }
  }
}

// T3 with damped felt (crit01): lambda = c/k of 0.5-1.0 s/m is ordinary felt, and there the
// damping slope dominates Phi', which log x does not linearize. Treble keys at mf-ff, where
// the contact is shortest and the release fastest.
TEST_CASE("T3 on the treble with damped felt", "[contact][T3]") {
  const double fs = 48000.0;
  for (const int unison : {1}) {
    for (const double lambda : {0.1, 0.5, 1.0}) {
      for (int note = 88; note <= 108; ++note) {
        for (const double vel : {64.0, 100.0, 127.0}) {
          pm::StringKeySpec spec = pm::default_piano_key(note, fs);
          spec.unison = unison;
          spec.hammer.felt_lambda_s_m = lambda;
          auto arena = std::make_unique<pm::HeapArena>(pm::StringKey<double>::required_bytes(spec));
          auto key = std::make_unique<pm::StringKey<double>>();
          REQUIRE(key->init(*arena, spec) == pm::Status::ok);
          key->strike_velocity(vel);
          key->process<true>(nullptr, static_cast<int>(0.03 * fs));
          INFO("note " << note << " unison " << unison << " velocity " << vel << " lambda " << lambda);
          CHECK(key->newton_failures() == 0);
          CHECK(key->max_balance_error() < 1e-9);
        }
      }
    }
  }
}
