// Hunt-Crossley contact: discrete-gradient identities, Newton solver, and T3 (energy
// balance with contacts, double build, zero Newton non-convergences).
#include <cmath>
#include <memory>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/junctions/contact.hpp"

#include "test_util.hpp"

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

TEST_CASE("solve_contact converges and returns a passive force when capped", "[contact]") {
  const double T = 1.0 / 48000.0;
  const pm::ContactLaw felt = pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  // Piano regime: warm start near the previous force.
  pm::ContactSolve s = pm::solve_contact(felt, 4e-4, 1e-6, 0.5 * T * 0.22, T, 10.0);
  CHECK(s.converged);
  CHECK(s.iterations <= 6);
  double phi = 0.0, dphi = 0.0;
  felt.force(4e-4, 4e-4 + 1e-6 - 0.5 * T * 0.22 * s.force, T, phi, dphi);
  CHECK(s.force == Catch::Approx(phi).epsilon(1e-9));
  // Open and cannot close: exactly zero, no iterations.
  s = pm::solve_contact(felt, -1e-4, 5e-5, 1e-6, T, 0.0);
  CHECK(s.force == 0.0);
  CHECK(s.iterations == 0);
  // A brutally stiff contact with a cold start still converges in the log-x variable.
  const pm::ContactLaw stiff = pm::ContactLaw::from_reference(2000.0, 1e-3, 3.5, 0.0);
  s = pm::solve_contact(stiff, 0.0, 2e-4, 0.5 * T * 50.0, T, 0.0, 12);
  CHECK(s.converged);
  // Capped at one iteration: the fallback must not create energy.
  s = pm::solve_contact(stiff, 1e-4, 3e-4, 0.5 * T * 50.0, T, 0.0, 1);
  CHECK_FALSE(s.converged);
  const double x = 1e-4 + 3e-4 - 0.5 * T * 50.0 * s.force;
  double fe = 0.0, dfe = 0.0;
  stiff.elastic(1e-4, x, fe, dfe);
  CHECK((s.force - fe) * (x - 1e-4) >= -1e-18);  // work beyond the stored energy is >= 0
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
