// Hunt-Crossley contact: discrete-gradient identities, Newton solver, and T3 (energy
// balance with contacts, double build, zero Newton non-convergences).
#include <chrono>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/junctions/contact.hpp"

#include "test_util.hpp"

namespace {

constexpr double kT = 1.0 / 48000.0;
constexpr double kEpsD = std::numeric_limits<double>::epsilon();

/// |F - Phi(x(F))| of the scalar problem F = Phi(d0, d0 + ddf - h F).
double contact_residual(const pm::ContactLaw& law, double d0, double ddf, double h, double F, double T = kT) {
  double phi = 0.0;
  double dphi = 0.0;
  law.force(d0, d0 + ddf - h * F, T, phi, dphi);
  return std::fabs(F - phi);
}

/// The scalar root by bisection of the increasing R(F) on [0, Phi(d0 + ddf)], to the last bit.
double bisection_root(const pm::ContactLaw& law, double d0, double ddf, double h, double T = kT) {
  double hi = 0.0;
  double dphi = 0.0;
  law.force(d0, d0 + ddf, T, hi, dphi);
  double lo = 0.0;
  for (int i = 0; i < 2000; ++i) {
    const double mid = 0.5 * (lo + hi);
    if (mid <= lo || mid >= hi) break;
    double phi = 0.0;
    law.force(d0, d0 + ddf - h * mid, T, phi, dphi);
    if (mid - phi > 0.0)
      hi = mid;
    else
      lo = mid;
  }
  return 0.5 * (lo + hi);
}

/// A converged result must be a root: its residual within 1e-9 of the force, or within the
/// solver's own rounding floor 8 eps Phi'(x) x_scale with x_scale = |d0| + |ddf| + h F (the
/// rounding of the end compression x times the slope, as in solve_contact_confirmed and the
/// cluster's joint residual), or within 4x the residual of the bisection root (evaluation noise
/// times 1 + kappa); and the force within 1e-8 of the bisection root.
bool is_root(const pm::ContactLaw& law, double d0, double ddf, double h, double F, double T = kT) {
  const double ref = bisection_root(law, d0, ddf, h, T);
  double phi = 0.0, dphi = 0.0;
  law.force(d0, d0 + ddf - h * F, T, phi, dphi);
  const double rounding = 8.0 * kEpsD * dphi * (std::fabs(d0) + std::fabs(ddf) + h * std::fabs(F));
  const double allowed = std::fmax(std::fmax(1e-9 * std::fmax(F, pm::kContactTinyForce), rounding),
                                   4.0 * contact_residual(law, d0, ddf, h, ref, T));
  return std::fabs(F - phi) <= allowed && std::fabs(F - ref) <= 1e-8 * std::fmax(ref, pm::kContactTinyForce);
}

/// The work F dd - (V(d0 + dd) - V(d0)) of a scalar solve's force at the motion it causes.
double scalar_work(const pm::ContactLaw& law, double d0, double ddf, double h, double F) {
  const double x = d0 + ddf - h * F;
  return F * (x - d0) - (law.potential(x) - law.potential(d0));
}

/// Checks after every step of a double run with contacts.
struct ContactRun {
  std::uint64_t failures = 0;
  double max_balance = 0.0;  ///< per-step balance (T3)
  /// max (E - E0 - W) / (1e-9 (E0 + W+) + 100 eps sum G): T4's double energy bound, < 1
  double worst_excess = 0.0;
  double min_passivity = 0.0;    ///< most negative per-contact F dd - dV over the step scale
  double min_dissipation = 0.0;  ///< most negative booked step dissipation over the step scale
  /// Active contacts: the scalar problem in ContactState (the other contacts' final
  /// forces) solved again, against the force applied.
  double max_replay_error = 0.0;
  int bad_inactive = 0;  ///< inactive contacts with F != 0 or converged false
  long active_steps = 0;
};

/// Run n steps; push(cl) adds the step's external efforts.
template <class Push>
ContactRun run_contacts(pm::Cluster<double>& cl, int n, Push push) {
  ContactRun r;
  pmtest::AuditRun<double> audit;
  const double e0 = cl.energy();
  double work = 0.0;
  double gross = 0.0;
  for (int k = 0; k < n; ++k) {
    push(cl);
    audit.step(cl, 1e-30);
    const pm::ClusterAudit& au = cl.last_audit();
    work += au.ext_work;
    gross += au.gross_work;
    const double allowed =
        1e-9 * (e0 + std::fmax(work, 0.0)) + 100.0 * std::numeric_limits<double>::epsilon() * gross + 1e-300;
    r.worst_excess = std::fmax(r.worst_excess, (cl.energy() - e0 - work) / allowed);
    for (int c = 0; c < cl.contacts(); ++c) {
      const pm::ContactState& st = cl.contact_state(c);
      if (!st.active) {
        if (st.force != 0.0 || !st.converged) ++r.bad_inactive;
        continue;
      }
      ++r.active_steps;
      const pm::ContactSolve replay = pm::solve_contact(cl.contact_law(c), st.start_compression,
                                                        st.free_increment, st.half_T_b, kT, st.force, 50);
      r.max_replay_error = std::fmax(r.max_replay_error, std::fabs(replay.force - st.force) /
                                                             std::fmax(st.force, pm::kContactTinyForce));
    }
  }
  r.failures = cl.newton_failures();
  r.max_balance = audit.max_rel_error;
  r.min_passivity = audit.min_rel_contact_dissipation;
  r.min_dissipation = audit.min_rel_dissipation;
  return r;
}

void check_contact_run(const ContactRun& r) {
  CHECK(r.failures == 0);
  CHECK(r.max_balance < 1e-9);
  CHECK(r.worst_excess < 1.0);
  CHECK(r.min_passivity > -1e-12);
  CHECK(r.min_dissipation > -1e-12);  // the balance alone accepts energy booked as negative dissipation
  CHECK(r.bad_inactive == 0);
  CHECK(r.max_replay_error < 1e-8);
  CHECK(r.active_steps > 0);
}

/// Contact c's joint residual |G_c| = |F_c - Phi_c(x_c)| rebuilt from its ContactState (the
/// scalar problem given the other contacts' final forces), over the cluster's tolerance
/// 1e-9 F_c + 8 eps Phi_c' x_scale: above 1 misses it.
double rebuilt_residual(const pm::Cluster<double>& cl, int c, double T) {
  const pm::ContactState& st = cl.contact_state(c);
  const double d0 = st.start_compression;
  const double x = d0 + st.free_increment - st.half_T_b * st.force;
  double phi = 0.0, dphi = 0.0;
  if (d0 > 0.0 || x > 0.0) cl.contact_law(c).force(d0, x, T, phi, dphi);
  const double x_scale = std::fabs(d0) + std::fabs(st.free_increment) + st.half_T_b * std::fabs(st.force);
  const double tol =
      1e-9 * std::fmax(std::fabs(st.force), pm::kContactTinyForce) + 8.0 * kEpsD * dphi * x_scale;
  return std::fabs(st.force - phi) / tol;
}

/// Checks after every step of a double run whose contact solve may fail.
struct FailRun {
  std::uint64_t failures = 0;  ///< newton_failures over the run
  long missed_steps = 0;       ///< steps whose rebuilt joint residual misses the tolerance
  /// Steps counted as failed whose residual meets the tolerance, or the other way round.
  long miscounted_steps = 0;
  bool finite = true;
  /// max (E - E0 - W) / (1e-9 (E0 + W+) + 100 eps sum G): T4's double energy bound, < 1
  double worst_excess = 0.0;
  /// Most negative per-contact F dd - (V(d+) - V(d)), computed here from the law's potential
  /// and the contact's states, over the step scale: the contacts' passivity, failed or not.
  double min_passivity = 0.0;
  /// max |audit's per-contact minimum - the one computed here| over the step scale.
  double audit_gap = 0.0;
};

/// Run n steps at time step T; push(cl, k) adds step k's external efforts.
template <class Push>
FailRun run_failing(pm::Cluster<double>& cl, int n, double T, Push push) {
  FailRun r;
  const double e0 = cl.energy();
  double work = 0.0, gross = 0.0, prev_gross = 0.0;
  std::uint64_t counted = cl.newton_failures();
  for (int k = 0; k < n; ++k) {
    push(cl, k);
    const double eb = cl.energy();
    cl.step<true>();
    const double ea = cl.energy();
    const pm::ClusterAudit& au = cl.last_audit();
    if (!std::isfinite(ea) || !std::isfinite(au.ext_work)) {
      r.finite = false;
      break;
    }
    work += au.ext_work;
    gross += au.gross_work;
    const double scale = std::fmax(std::fmax(std::fmax(eb, ea), std::fabs(au.ext_work) + au.dissipated),
                                   std::fmax(std::fmax(au.gross_work, prev_gross), 1e-30));
    prev_gross = au.gross_work;
    const double allowed = 1e-9 * (e0 + std::fmax(work, 0.0)) + 100.0 * kEpsD * gross + 1e-300;
    r.worst_excess = std::fmax(r.worst_excess, (ea - e0 - work) / allowed);
    bool missed = false;
    double w_min = 0.0;
    for (int c = 0; c < cl.contacts(); ++c) {
      const pm::ContactState& st = cl.contact_state(c);
      const pm::ContactLaw& law = cl.contact_law(c);
      const double d0 = st.start_compression, d1 = st.compression;
      const double w = st.force * (d1 - d0) - (law.potential(d1) - law.potential(d0));
      w_min = c == 0 ? w : std::fmin(w_min, w);
      missed = missed || rebuilt_residual(cl, c, T) > 1.0;
    }
    r.min_passivity = std::fmin(r.min_passivity, w_min / scale);
    r.audit_gap = std::fmax(r.audit_gap, std::fabs(au.contact_actual_dissipated_min - w_min) / scale);
    const bool failed = cl.newton_failures() != counted;
    counted = cl.newton_failures();
    r.missed_steps += missed ? 1 : 0;
    r.miscounted_steps += failed != missed ? 1 : 0;
  }
  r.failures = cl.newton_failures();
  return r;
}

/// A scene that fails some steps: finite, under T4's double bound, every contact passive on
/// every step (computed independently, and the audit agreeing), and newton_failures counting
/// exactly the steps whose joint residual misses the tolerance.
void check_failing_run(const FailRun& r) {
  CHECK(r.finite);
  CHECK(r.failures > 0);
  CHECK(r.worst_excess < 1.0);
  CHECK(r.min_passivity > -1e-12);
  CHECK(r.audit_gap < 1e-12);
  CHECK(r.miscounted_steps == 0);
  CHECK(static_cast<long>(r.failures) == r.missed_steps);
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

// The step test alone accepted two kinds of false convergence, which the slope gate and the
// root-side test now keep the solver from reaching (so no solve_contact input reaches them):
// a log-x step that overflowed to -inf (inf <= 1e-9 inf held), and a tiny log-x step far from
// the root, crawling toward x = 0+. The predicate is tested directly.
TEST_CASE("solve_contact: the step-convergence predicate and its confirmation (conf11, conf13)",
          "[contact]") {
  constexpr double tol = 1e-9;
  constexpr double inf = std::numeric_limits<double>::infinity();
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  // Near a root, |r| = (1 + kappa) |step|: a step of 1e-11 at f = 10 with kappa = 3.
  CHECK(pm::solve_contact_step_converged(10.0, 10.0 - 1e-11, 4e-11, 3.0, tol));
  CHECK(pm::solve_contact_step_converged(10.0, 10.0, 0.0, 3.0, tol));
  // conf13: the step overflowed to -inf (or NaN) with a residual small enough to pass alone.
  CHECK_FALSE(pm::solve_contact_step_converged(83.3, -inf, 1e-9, 3.0, tol));
  CHECK_FALSE(pm::solve_contact_step_converged(83.3, inf, 1e-9, 3.0, tol));
  CHECK_FALSE(pm::solve_contact_step_converged(83.3, nan, 1e-9, 3.0, tol));
  // conf11: a log-x step of 1e-12 of the force while the residual is 35% of it.
  CHECK_FALSE(pm::solve_contact_step_converged(0.069, 0.069 * (1.0 + 1e-12), -0.037, 0.5, tol));
  // A step above rel_tol of the force is not converged, whatever the residual.
  CHECK_FALSE(pm::solve_contact_step_converged(10.0, 10.0 + 1e-6, 0.0, 3.0, tol));
  // The confirmation test bounds the error itself (R' >= 1, so |f - F*| <= |r|): rel_tol of
  // the force plus the rounding of x times Phi'.
  CHECK(pm::solve_contact_confirmed(1.5e-7, 1.4e-16, 1.0, 1e-3, tol));
  CHECK(pm::solve_contact_confirmed(1.5e-7, 1e-17, 1e9, 1e-2, tol));  // 8 eps Phi' x = 1.8e-8 N
  CHECK_FALSE(pm::solve_contact_confirmed(1.5e-7, -5.15e-4, 2.6e9, 2e-2, tol));
  CHECK_FALSE(pm::solve_contact_confirmed(1.5e-7, 1e-15, 0.0, 1e-3, tol));
}

// numerics D3: a barely touching contact (d0 = 6e-12 m) whose root releases 0.7 um past x = 0.
// From the bracket end f0 (x = 0) kappa = (T/2) b Phi' is 2e14, so the F step's residual test,
// |r| <= 2 (1 + kappa) 1e-9 f, allowed |r| = 55 000 f: the solve stopped after one evaluation,
// flagged converged, 6.3e-5 below the root (R(F) = -8.2e-3 N). Where (1 + kappa) rel_tol > 1 a
// step must now be confirmed by an evaluation at the new force.
TEST_CASE("solve_contact: an F step with kappa > 1 / rel_tol converges only when confirmed (numerics D3)",
          "[contact]") {
  pm::ContactLaw law;
  law.k = 5627822073.0461206;
  law.alpha = 1.0024858993266728;
  law.c = 3251123.4537273301;
  const double T = 8.594465856206642e-4;
  const double d0 = 6.2510405758834684e-12, ddf = 0.010836424202834509, h = 71637.100072120855;
  const pm::ContactSolve s = pm::solve_contact(law, d0, ddf, h, T, 4.5171449526401445e-8);
  const double ref = bisection_root(law, d0, ddf, h, T);
  INFO("F " << s.force << " converged " << s.converged << " after " << s.iterations << ", root " << ref);
  CHECK(ref == Catch::Approx(1.5127783e-7).epsilon(1e-7));
  if (s.converged) CHECK(is_root(law, d0, ddf, h, s.force, T));
  // Converged or not, the force lies in the bracket and does no negative work.
  CHECK(s.force >= 0.0);
  CHECK(scalar_work(law, d0, ddf, h, s.force) >= -1e-12 * law.potential(d0));
}

// solve_contact_resume continues a missed solve exactly where it stopped: max_iter iterations
// and then n more are the same iterations as max_iter + n at once (the single-contact retry).
TEST_CASE("solve_contact_resume continues a missed solve exactly", "[contact]") {
  std::mt19937_64 rng(0x7e5ULL);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  auto log_u = [&](double lo, double hi) {
    return std::exp(std::log(lo) + u(rng) * (std::log(hi) - std::log(lo)));
  };
  int missed = 0, resumed_converged = 0;
  for (int i = 0; i < 20000; ++i) {
    const pm::ContactLaw law = pm::ContactLaw::from_reference(log_u(1.0, 2000.0), 1e-3, 1.5 + 2.0 * u(rng),
                                                              u(rng) < 0.3 ? 0.0 : u(rng));
    const double d0 = (u(rng) - 0.5) * 2e-3;
    const double ddf = (u(rng) < 0.5 ? -1.0 : 1.0) * log_u(1e-8, 1e-3);
    const double h = 0.5 * kT * log_u(1e-4, 1e3);
    const double warm = u(rng) < 0.5 ? 0.0 : log_u(1e-3, 1e4);
    const int first_iter = 1 + static_cast<int>(u(rng) * 6.0);
    pm::ContactResume where;
    const pm::ContactSolve first = pm::solve_contact(law, d0, ddf, h, kT, warm, first_iter, 1e-9, &where);
    const pm::ContactSolve whole = pm::solve_contact(law, d0, ddf, h, kT, warm, first_iter + 12);
    INFO("problem " << i);
    if (first.converged) {
      REQUIRE(first.force == whole.force);
      REQUIRE(first.iterations == whole.iterations);
      continue;
    }
    ++missed;
    CHECK(where.iterations == first_iter);
    // The next iterate lies in the bracket. From the clamped region the bisection took the
    // midpoint of the bracket before it shrank to the clamp boundary: 5 of these did not.
    CHECK(where.lo <= where.next);
    CHECK(where.next <= where.hi);
    const pm::ContactSolve resumed = pm::solve_contact_resume(law, d0, ddf, h, kT, where, 12);
    REQUIRE(resumed.force == whole.force);
    REQUIRE(resumed.iterations == whole.iterations);
    REQUIRE(resumed.converged == whole.converged);
    if (resumed.converged) ++resumed_converged;
  }
  CHECK(missed > 1000);  // the comparison covers resumes, not only converged first solves
  CHECK(resumed_converged > 500);
}

// numerics D5: when |ddf| is below half an ulp of d0, c = d0 + ddf rounds to d0 and the
// no-work fallback F = ddf / h fell outside the bracket: negative (adhesive) for ddf < 0, or
// above Phi(c). Both inputs are from the MPFR fuzz (compressions below 1e-150 m).
TEST_CASE("solve_contact: the no-work fallback stays in [0, Phi(c)] when c rounds to d0 (numerics D5)",
          "[contact]") {
  struct Problem {
    double k, alpha, c, T, d0, ddf, h, warm;
  };
  for (const Problem p :
       {Problem{13782197300.798767, 1.0, 31936389.568093829, 3.7144715695978944e-05, 1.2174159608237028e-215,
                -1.6674088575301715e-245, 2.1253369573322252e-07, 0.0},
        Problem{122.33974163264925, 1.1883330592028027, 0.014537365938565097, 1.2574659035949259e-05,
                1.4808407307241316e-173, 1.0971353811839855e-202, 1.2800610492729973e-14,
                3.2649280896752752e-204}}) {
    pm::ContactLaw law;
    law.k = p.k;
    law.alpha = p.alpha;
    law.c = p.c;
    double phi_hi = 0.0, dphi = 0.0;
    law.force(p.d0, p.d0 + p.ddf, p.T, phi_hi, dphi);
    const pm::ContactSolve s = pm::solve_contact(law, p.d0, p.ddf, p.h, p.T, p.warm);
    INFO("d0 " << p.d0 << " ddf " << p.ddf << ": F " << s.force << ", Phi(c) " << phi_hi);
    CHECK(s.force >= 0.0);
    CHECK(s.force <= phi_hi);
  }
}

// critic D0: problem 18177 of the sampler's family 0 below with k one ulp above what
// from_reference gives here (std::pow(1e-3, alpha) rounded the other way, as another libm may).
// The solve converges 4.3e-15 from the bisection root with R(F) = 9.97e-13 N: 1.39 times the old
// limit max(1e-9 F, 4 R(ref)), which compared two rounding-noise samples (kappa is about 1e5), but
// 0.09 of the solver's own rounding floor 8 eps Phi' x_scale. is_root must accept it.
TEST_CASE("is_root accepts a correct root at the solver's rounding floor (critic D0)", "[contact]") {
  pm::ContactLaw law;
  law.k = 259812274.2783533;
  law.alpha = 1.8462261288217798;
  law.c = 224334176.6984317;
  const double d0 = 0.00057301348277604466, ddf = -2.1369301635271649e-05, h = 0.0083098062562768065;
  const pm::ContactSolve s = pm::solve_contact(law, d0, ddf, h, kT, 0.0);
  const double ref = bisection_root(law, d0, ddf, h);
  INFO("F " << s.force << " converged " << s.converged << ", root " << ref << ", R(F) "
            << contact_residual(law, d0, ddf, h, s.force) << ", R(ref) "
            << contact_residual(law, d0, ddf, h, ref));
  REQUIRE(s.converged);
  CHECK(std::fabs(s.force - ref) <= 1e-13 * ref);
  CHECK(is_root(law, d0, ddf, h, s.force));
}

TEST_CASE("solve_contact on random problems over the fuzz law ranges matches bisection", "[contact]") {
  // Four families of 30 000 problems: general, releasing from d0 > 0 (roots on both sides
  // of x = 0), stiff near release (constructed with 0 < x* < d0/20 and kappa* in [1, 1e4]),
  // and damped felt (lambda 0.3-1.5 s/m) releasing. Warm starts: cold, near the root,
  // anywhere in the bracket, or far. Every converged result must be a root (is_root); every
  // capped one must be passive up to the rounding of its compression increment. The
  // non-convergence ceilings are about twice the measured counts (1248, 428, 3606, 200; 1294
  // and 475 in families 0 and 1 before the clamped branch bisected the shrunk bracket), so a
  // lost safeguard fails here: bisecting from the clamped region instead of the boundary
  // Newton step raised families 0 and 3 to 4283 and 2368.
  constexpr long kCeiling[4] = {2600, 950, 7200, 400};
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
    CHECK(unconverged < kCeiling[fam]);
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
    CHECK(audit.min_rel_contact_dissipation > -1e-12);
    CHECK(audit.min_rel_dissipation > -1e-12);
    CHECK(cl.newton_failures() == 0);
  }
}

// disp07: the audit books each contact's actual work, F dd - (V(d+) - V(d)), next to the
// law's dissipation (Phi - F_el) dd. Where the law is met they agree; the actual one is the
// passivity measure that holds converged or not.
TEST_CASE("contact audit: actual dissipation matches the law's and is never negative", "[contact]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> hammer(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(0.008, fs, c) == pm::Status::ok);
  hammer.bank.set_mode(0, c);
  hammer.bank.set_weight(0, 0, 1.0);
  for (const double lambda : {0.0, 0.3, 1.0}) {
    pmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 1, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ih = cl.add_bank(&hammer.bank);
    const pm::Term row[1] = {{cl.bank_port(ih, 0), 1.0}};
    REQUIRE(cl.add_contact(row, pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, lambda)) == 0);
    REQUIRE(cl.prepare() == pm::Status::ok);
    cl.set_contact_compression(0, -1e-5);
    hammer.bank.set_state(0, 0.0, 2.0);
    double worst_gap = 0.0, total_actual = 0.0, total_law = 0.0, min_actual = 0.0;
    for (int k = 0; k < 2000; ++k) {
      const double e = cl.energy();
      cl.step<true>();
      const pm::ClusterAudit& au = cl.last_audit();
      const double scale = std::fmax(std::fmax(e, cl.energy()), au.gross_work);
      worst_gap =
          std::fmax(worst_gap, std::fabs(au.contact_actual_dissipated - au.contact_dissipated) / scale);
      min_actual = std::fmin(min_actual, au.contact_actual_dissipated_min / scale);
      total_actual += au.contact_actual_dissipated;
      total_law += au.contact_dissipated;
    }
    INFO("lambda " << lambda);
    CHECK(cl.newton_failures() == 0);
    CHECK(worst_gap < 1e-12);
    CHECK(min_actual > -1e-15);
    CHECK(total_actual == Catch::Approx(total_law).epsilon(1e-9).margin(1e-15));
    if (lambda == 0.0) CHECK(std::fabs(total_actual) < 1e-12 * 0.5 * 0.008 * 4.0);  // lossless
    if (lambda > 0.0) CHECK(total_actual > 0.0);
  }
}

// conf12: block Gauss-Seidel stopped after 8 sweeps with forces that were not passive
// against the actual motion. A 10 mg mass pressed into two stiff lossless walls on one port
// (B rank 1, Gauss-Seidel rate about 0.96 per sweep) hit the cap on 2 237 steps and created
// 170 E0, while every per-contact flag read converged.
TEST_CASE("two stiff walls on one light port: the joint contact solve is exact and passive", "[contact]") {
  struct Wall {
    double f1, a1, f2, a2, push_n;
  };
  for (const Wall wall : {Wall{2000.0, 1.0, 2000.0, 1.0, 10.0}, Wall{2000.0, 2.5, 1000.0, 3.5, 30.0}}) {
    const double fs = 48000.0;
    pmtest::OwnedBank<double> mass(1, 1, fs);
    pm::ModeCoeffs c;
    REQUIRE(pm::design_rigid_body(1e-5, fs, c) == pm::Status::ok);
    mass.bank.set_mode(0, c);
    mass.bank.set_weight(0, 0, 1.0);
    pmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 2, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ib = cl.add_bank(&mass.bank);
    const pm::Term row[1] = {{cl.bank_port(ib, 0), 1.0}};
    REQUIRE(cl.add_contact(row, pm::ContactLaw::from_reference(wall.f1, 1e-3, wall.a1, 0.0)) == 0);
    REQUIRE(cl.add_contact(row, pm::ContactLaw::from_reference(wall.f2, 1e-3, wall.a2, 0.0)) == 1);
    REQUIRE(cl.prepare() == pm::Status::ok);
    cl.set_contact_compression(0, 0.0);
    cl.set_contact_compression(1, -2e-6);
    mass.bank.set_state(0, 0.0, 0.3);
    const ContactRun r = run_contacts(
        cl, 48000, [&](pm::Cluster<double>& cc) { cc.external_bank_effort(ib, 0, wall.push_n); });
    INFO("walls " << wall.f1 << " N^" << wall.a1 << ", " << wall.f2 << " N^" << wall.a2 << ", push "
                  << wall.push_n << " N: excess " << r.worst_excess << " of the bound, passivity "
                  << r.min_passivity);
    check_contact_run(r);
  }
}

TEST_CASE("a light hammer on two heavy bodies: the joint impact conserves energy", "[contact]") {
  // Both contacts share the 0.1 g hammer's port (coupling B01^2 / (B00 B11) = 0.9998).
  const double fs = 48000.0;
  pmtest::OwnedBank<double> hammer(1, 1, fs), body_a(1, 1, fs), body_b(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(1e-4, fs, c) == pm::Status::ok);
  hammer.bank.set_mode(0, c);
  REQUIRE(pm::design_rigid_body(1.0, fs, c) == pm::Status::ok);
  body_a.bank.set_mode(0, c);
  REQUIRE(pm::design_rigid_body(1.3, fs, c) == pm::Status::ok);
  body_b.bank.set_mode(0, c);
  for (auto* b : {&hammer.bank, &body_a.bank, &body_b.bank}) b->set_weight(0, 0, 1.0);
  pmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 0, .ports = 3, .junctions = 0, .contacts = 2, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ih = cl.add_bank(&hammer.bank), ia = cl.add_bank(&body_a.bank), ibb = cl.add_bank(&body_b.bank);
  const int ph = cl.bank_port(ih, 0), pa = cl.bank_port(ia, 0), pb = cl.bank_port(ibb, 0);
  const pm::Term r0[2] = {{ph, 1.0}, {pa, -1.0}}, r1[2] = {{ph, 1.0}, {pb, -1.0}};
  const pm::ContactLaw law = pm::ContactLaw::from_reference(2000.0, 1e-3, 1.5, 0.0);
  REQUIRE(cl.add_contact(r0, law) == 0);
  REQUIRE(cl.add_contact(r1, law) == 1);
  REQUIRE(cl.prepare() == pm::Status::ok);
  cl.set_contact_compression(0, -1e-5);
  cl.set_contact_compression(1, -1.3e-5);
  hammer.bank.set_state(0, 0.0, 3.0);
  const double e0 = cl.energy();
  const ContactRun r = run_contacts(cl, 48000, [](pm::Cluster<double>&) {});
  check_contact_run(r);
  CHECK(std::fabs(cl.energy() / e0 - 1.0) < 1e-9);  // lossless and no input
}

// integration D0: regression scene i with a third identical wall on the same row (start
// compressions 0, -2 um, -5 um). The third contact sits at its activation boundary near the
// root, and the joint Newton's live set changed from one evaluation to the next; 1980 steps a
// second failed, and their last Gauss-Seidel sweep created up to 19 (E0 + |W|). A contact live
// once in a step now stays live for the rest of it, and the Newton gets 16 evaluations: with 8
// it stopped one step short of convergence on 4799 steps.
TEST_CASE("three parallel walls on one light port: the joint solve converges and stays passive",
          "[contact]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> mass(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(1e-5, fs, c) == pm::Status::ok);
  mass.bank.set_mode(0, c);
  mass.bank.set_weight(0, 0, 1.0);
  pmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 3, .terms = 3, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&mass.bank);
  const pm::Term row[1] = {{cl.bank_port(ib, 0), 1.0}};
  const pm::ContactLaw wall = pm::ContactLaw::from_reference(2000.0, 1e-3, 1.0, 0.0);
  for (int k = 0; k < 3; ++k) REQUIRE(cl.add_contact(row, wall) == k);
  REQUIRE(cl.prepare() == pm::Status::ok);
  cl.set_contact_compression(0, 0.0);
  cl.set_contact_compression(1, -2e-6);
  cl.set_contact_compression(2, -5e-6);
  mass.bank.set_state(0, 0.0, 0.3);
  const ContactRun r =
      run_contacts(cl, 48000, [&](pm::Cluster<double>& cc) { cc.external_bank_effort(ib, 0, 10.0); });
  INFO("excess " << r.worst_excess << " of the bound, passivity " << r.min_passivity);
  check_contact_run(r);
}

// numerics D0: two lossless walls on one 16.3 mg body (opposing rows, B of rank 1) at
// 22.05 kHz, pushed by 49.6 N that alternates every 200 steps; the contact resonance at the
// operating compression is about omega_c T = 7. The joint solve fails on some steps. Its last
// Gauss-Seidel sweep left forces passive only against each other's values mid-sweep: a
// contact did -0.39 J, -31.7 J, ... -1.29e9 J of work on failed steps, and the energy went
// from E0 + W = 0.12 J to 1.4e9 J by step 1322. A failed step now takes the freeze force. With
// the pivot cap at 0 every freeze that needs a pivot glues every contact instead (the last
// resort), which must be passive too.
TEST_CASE("multi-contact solve failures take a passive force: two walls on a light body", "[contact]") {
  const double fs = 22050.0;
  pm::ContactLaw w0, w1;
  w0.k = 7590481080149.3535;
  w0.alpha = 3.3177640997648146;
  w1.k = 19322273365832.688;
  w1.alpha = 3.5555048895504844;
  for (const int pivot_limit : {-1, 0}) {
    pmtest::OwnedBank<double> body(1, 1, fs);
    pm::ModeCoeffs mc;
    REQUIRE(pm::design_rigid_body(1.0 / (fs * 2.7749342065143967), fs, mc) == pm::Status::ok);
    body.bank.set_mode(0, mc);
    body.bank.set_weight(0, 0, 1.0);
    pmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 2, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ib = cl.add_bank(&body.bank);
    const int p = cl.bank_port(ib, 0);
    const pm::Term r0[1] = {{p, 1.0}}, r1[1] = {{p, -1.0}};
    REQUIRE(cl.add_contact(r0, w0) == 0);
    REQUIRE(cl.add_contact(r1, w1) == 1);
    REQUIRE(cl.prepare() == pm::Status::ok);
    cl.set_freeze_pivot_limit(pivot_limit);
    cl.set_contact_compression(0, -4.9498662324535812e-05);
    cl.set_contact_compression(1, -8.6589956549353989e-07);
    body.bank.set_state(0, 0.0, 0.006295789852513169);
    const double push = 49.599657859407102;
    const FailRun r = run_failing(cl, 2000, 1.0 / fs, [&](pm::Cluster<double>& cc, int k) {
      cc.external_bank_effort(ib, 0, (k / 200) % 2 == 0 ? push : -push);
    });
    INFO("pivot limit " << pivot_limit << ": " << r.failures << " failed steps, " << cl.contact_freezes()
                        << " freezes, " << cl.contact_glues() << " glued, excess " << r.worst_excess
                        << " of the bound, passivity " << r.min_passivity << ", audit gap " << r.audit_gap);
    check_failing_run(r);
    // 218 (207 glued) failed steps; 620 when the live set is rebuilt at every evaluation.
    CHECK(r.failures < 400);
    CHECK(cl.contact_freezes() > 0);
    CHECK(cl.contact_freezes() <= r.failures);
    if (pivot_limit == 0)
      CHECK(cl.contact_glues() > 0);
    else
      CHECK(cl.contact_glues() == 0);
  }
}

// contact D0: a stiff chain wall - m - m - wall of 1 mg bodies (three lossless contacts), the
// end bodies thrown together at 0.5 m/s and pushed with 2 N. The old fallback created energy
// on failed steps until the run went non-finite at step 1308.
TEST_CASE("multi-contact solve failures take a passive force: a stiff three-contact chain", "[contact]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(1e-6, fs, c) == pm::Status::ok);
  for (auto* bk : {&a.bank, &b.bank}) {
    bk->set_mode(0, c);
    bk->set_weight(0, 0, 1.0);
  }
  pmtest::OwnedCluster<double> oc(
      {.banks = 2, .strings = 0, .ports = 2, .junctions = 0, .contacts = 3, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ibb = cl.add_bank(&b.bank);
  const int pa = cl.bank_port(ia, 0), pb = cl.bank_port(ibb, 0);
  const pm::Term left[1] = {{pa, -1.0}}, middle[2] = {{pa, 1.0}, {pb, -1.0}}, right[1] = {{pb, 1.0}};
  REQUIRE(cl.add_contact(left, pm::ContactLaw::from_reference(2000.0, 1e-3, 1.5, 0.0)) == 0);
  REQUIRE(cl.add_contact(middle, pm::ContactLaw::from_reference(2000.0, 1e-3, 2.5, 0.0)) == 1);
  REQUIRE(cl.add_contact(right, pm::ContactLaw::from_reference(1000.0, 1e-3, 3.5, 0.0)) == 2);
  REQUIRE(cl.prepare() == pm::Status::ok);
  for (int k = 0; k < 3; ++k) cl.set_contact_compression(k, 1e-5);
  a.bank.set_state(0, 0.0, 0.5);
  b.bank.set_state(0, 0.0, -0.5);
  const FailRun r = run_failing(cl, 4000, 1.0 / fs, [&](pm::Cluster<double>& cc, int) {
    cc.external_bank_effort(ia, 0, 2.0);
    cc.external_bank_effort(ibb, 0, -2.0);
  });
  INFO(r.failures << " failed steps, " << cl.contact_freezes() << " freezes, excess " << r.worst_excess
                  << " of the bound, passivity " << r.min_passivity << ", audit gap " << r.audit_gap);
  check_failing_run(r);
  CHECK(cl.contact_freezes() > 0);
}

/// A rigid body of `mass` pushed by `push_n` into a lossless wall from_reference(f1, 1 mm,
/// alpha) at fs, starting at the wall's surface at 0.3 m/s: one contact.
struct PushedWall {
  pmtest::OwnedBank<double> body;
  pmtest::OwnedCluster<double> oc;
  int ib = -1;
  double push = 0.0;
  double fs = 0.0;
  PushedWall(double mass, double push_n, double f1, double alpha, double fs_hz)
      : body(1, 1, fs_hz),
        oc({.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 1, .terms = 1, .host_ports = 1},
           fs_hz),
        push(push_n),
        fs(fs_hz) {
    pm::ModeCoeffs c;
    REQUIRE(pm::design_rigid_body(mass, fs, c) == pm::Status::ok);
    body.bank.set_mode(0, c);
    body.bank.set_weight(0, 0, 1.0);
    pm::Cluster<double>& cl = oc.cluster;
    ib = cl.add_bank(&body.bank);
    const pm::Term row[1] = {{cl.bank_port(ib, 0), 1.0}};
    REQUIRE(cl.add_contact(row, pm::ContactLaw::from_reference(f1, 1e-3, alpha, 0.0)) == 0);
    REQUIRE(cl.prepare() == pm::Status::ok);
    cl.set_contact_compression(0, 0.0);
    body.bank.set_state(0, 0.0, 0.3);
  }
  FailRun run(int steps) {
    return run_failing(oc.cluster, steps, 1.0 / fs,
                       [this](pm::Cluster<double>& cc, int) { cc.external_bank_effort(ib, 0, push); });
  }
};

// integration D0: a missed single-contact solve was retried once, with a fresh 6-iteration
// solve from its passive bracket end. Two kinds of step need more. A fast closure climbs
// linearly from the secant start (7-12 iterations in all; the T3 restrikes): the solve now
// continues from its bracket and next iterate for up to 12 more. A contact that releases within
// about 1e-11 m of x = 0 at the end of the step bisects toward a root that lies within
// rounding of the passive bracket end: if the continuation misses, a fresh solve from that end
// converges in one or two iterations. These bodies graze their walls once per bounce. Before,
// 173 steps of the first scene failed in 0.5 s (and some step in 873 of 3456 such scenes; none
// now); with the continuation alone, 1 and 29 steps of these two did.
TEST_CASE("single-contact retries converge on bodies pushed into stiff walls (integration D0)", "[contact]") {
  struct Scene {
    double mass, push, f1, alpha;
  };
  for (const Scene sc : {Scene{1e-5, 100.0, 1000.0, 2.5}, Scene{1e-5, 1000.0, 2000.0, 1.0}}) {
    PushedWall w(sc.mass, sc.push, sc.f1, sc.alpha, 48000.0);
    const FailRun r = w.run(24000);
    INFO("mass " << sc.mass << " push " << sc.push << " wall " << sc.f1 << " N^" << sc.alpha << ": "
                 << r.failures << " failed steps, excess " << r.worst_excess << ", passivity "
                 << r.min_passivity);
    CHECK(r.finite);
    CHECK(r.failures == 0);
    CHECK(r.worst_excess < 1.0);
    CHECK(r.min_passivity > -1e-12);
    CHECK(r.miscounted_steps == 0);
  }
}

// contact D3: the scalar fallback. With the retries no physical single-contact scene was found
// that still misses (above), so this one caps every solve stage at 3 iterations
// (set_scalar_iteration_limit, a testing aid): about 350 of its 24 000 steps then return the
// passive end of their bracket. Keeping the last iterate instead (DESIGN.md's literal rule) did
// work of -7e-5 of the step scale here and failed T4's double bound by 3e7.
TEST_CASE("single-contact solve failures return the passive end of the bracket", "[contact]") {
  PushedWall w(1e-5, 100.0, 1000.0, 2.5, 48000.0);
  w.oc.cluster.set_scalar_iteration_limit(3);
  const FailRun r = w.run(24000);
  INFO(r.failures << " failed steps, excess " << r.worst_excess << " of the bound, passivity "
                  << r.min_passivity << ", audit gap " << r.audit_gap);
  check_failing_run(r);
  CHECK(r.failures > 100);
  CHECK(r.failures < 1000);
  CHECK(w.oc.cluster.contact_freezes() == 0);  // one contact: the scalar fallback, never the freeze
}

// integration D1: StringKey::strike moves every compression with set_contact_compression,
// which kept the old contact's force history, so a restrike during contact warm-started at
// 2 F_prev - F_prev2 of the previous contact (note 82: 164.3 N against a root of 32.6 N), and the
// cold onset never applied to it. A moved contact starts a new contact.
TEST_CASE("set_contact_compression starts a new contact: the next warm start is cold", "[contact]") {
  PushedWall w(1e-5, 100.0, 1000.0, 2.5, 48000.0);  // pressed into its wall: in contact
  pm::Cluster<double>& cl = w.oc.cluster;
  for (int k = 0; k < 200; ++k) {
    cl.external_bank_effort(w.ib, 0, w.push);
    cl.step<false>();
  }
  REQUIRE(cl.contact_state(0).force > 0.0);
  CHECK(cl.contact_state(0).warm_start > 0.0);  // extrapolated from the last two forces
  cl.set_contact_compression(0, cl.contact_state(0).compression);
  cl.external_bank_effort(w.ib, 0, w.push);
  cl.step<false>();
  CHECK(cl.contact_state(0).warm_start == 0.0);
  CHECK(cl.contact_state(0).force > 0.0);
  cl.external_bank_effort(w.ib, 0, w.push);
  cl.step<false>();
  CHECK(cl.contact_state(0).warm_start == 0.0);  // cold at onset: the force before the last is 0
  CHECK(cl.newton_failures() == 0);
}

// conf14: the control-rate setters skipped the checks of add_spring_damper / add_contact,
// so a negative damper (energy x3.2 in 1 s) or an invalid law got in.
TEST_CASE("control-rate setters validate like add_spring_damper and add_contact", "[contact][cluster]") {
  constexpr double inf = std::numeric_limits<double>::infinity();
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  const double fs = 48000.0;
  pmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs), m(1, 1, fs);
  pm::ModeCoeffs c;
  REQUIRE(pm::design_rigid_body(0.02, fs, c) == pm::Status::ok);
  a.bank.set_mode(0, c);
  REQUIRE(pm::design_rigid_body(0.05, fs, c) == pm::Status::ok);
  b.bank.set_mode(0, c);
  REQUIRE(pm::design_rigid_body(0.03, fs, c) == pm::Status::ok);
  m.bank.set_mode(0, c);
  for (auto* bk : {&a.bank, &b.bank, &m.bank}) bk->set_weight(0, 0, 1.0);
  pmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 0, .ports = 3, .junctions = 2, .contacts = 1, .terms = 8, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank), im = cl.add_bank(&m.bank);
  const int pa = cl.bank_port(ia, 0), pb = cl.bank_port(ib, 0), pm_ = cl.bank_port(im, 0);
  const pm::Term spring_row[2] = {{pa, 1.0}, {pb, -1.0}};
  const pm::Term rigid_row[2] = {{pb, 1.0}, {pm_, -1.0}};
  const pm::Term contact_row[1] = {{pa, 1.0}};
  CHECK(cl.add_spring_damper(spring_row, 1e4, -0.02) == -1);
  CHECK(cl.add_spring_damper(spring_row, inf, 1.0) == -1);
  const int j = cl.add_spring_damper(spring_row, 1e4, 1.0);
  const int jr = cl.add_rigid(rigid_row);
  REQUIRE(j == 0);
  REQUIRE(jr == 1);
  CHECK(cl.add_contact(contact_row, pm::ContactLaw::from_reference(130.0, 0.0, 2.6, 0.1)) == -1);
  const pm::ContactLaw felt = pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  REQUIRE(cl.add_contact(contact_row, felt) == 0);
  REQUIRE(cl.prepare() == pm::Status::ok);
  cl.set_contact_compression(0, -1.0);  // far away: the contact stays open

  const std::string before = cl.describe();
  for (const double damping : {-0.02, nan, inf})
    CHECK(cl.set_spring_damper(j, 1e4, damping) == pm::Status::invalid_argument);
  for (const double stiffness : {-1.0, nan, inf})
    CHECK(cl.set_spring_damper(j, stiffness, 1.0) == pm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(j, 0.0, 0.0) == pm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(-1, 1e4, 1.0) == pm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(2, 1e4, 1.0) == pm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(jr, 1e4, 1.0) == pm::Status::invalid_argument);  // rigid
  CHECK(cl.describe() == before);
  CHECK(cl.prepared());
  CHECK(cl.set_spring_damper(j, 2e4, 0.5) == pm::Status::ok);
  CHECK_FALSE(cl.prepared());
  REQUIRE(cl.prepare() == pm::Status::ok);

  CHECK(cl.set_contact_law(0, pm::ContactLaw::from_reference(130.0, 1e-3, 2.6, -0.1)) ==
        pm::Status::invalid_argument);
  CHECK(cl.set_contact_law(0, pm::ContactLaw::from_reference(130.0, 1e-3, 0.8, 0.1)) ==
        pm::Status::invalid_argument);
  CHECK(cl.set_contact_law(1, felt) == pm::Status::invalid_argument);
  CHECK(cl.set_contact_law(-1, felt) == pm::Status::invalid_argument);
  CHECK(cl.contact_law(0).k == felt.k);
  CHECK(cl.contact_law(0).c == felt.c);
  const pm::ContactLaw harder = pm::ContactLaw::from_reference(400.0, 1e-3, 2.6, 0.1);
  CHECK(cl.set_contact_law(0, harder) == pm::Status::ok);
  CHECK(cl.contact_law(0).k == harder.k);
  cl.set_contact_compression(3, 5.0);  // a bad index is ignored
  CHECK(cl.contact_state(0).compression == -1.0);

  // The accepted damper is passive: after a kick, energy never rises.
  cl.external_bank_effort(ia, 0, 1.0);
  cl.step<true>();
  double prev = cl.energy();
  bool rose = false;
  for (int k = 0; k < 4800; ++k) {
    cl.step<true>();
    rose = rose || cl.energy() > prev * (1.0 + 1e-12);
    prev = cl.energy();
  }
  CHECK_FALSE(rose);
}

// contact-freeze D0: the freeze LCP of review fuzz scene 481 (8 contacts: opposed, duplicate and
// scaled rows, so M is singular up to the regularization 1e-12). Murty's least-index method
// 2-cycled in floating point: on the basis {0 1 3 5 7}, where z_3 = -z_7 = 1.06e10, the
// rounding left w_2 = -9.1e-9, which flipped 2 in; the re-solve gave z_2 = -0.65, which flipped
// it out; the cap of 2^C pivots ended it (48 us here; 150 ms with 12 open contacts added).
// Complementarity is now judged no finer than the regularization changes the basic equations
// (max reg_a |z_a|, 0.01 on that basis), a repeated basis stops the method at once, and the
// budget is 2 n^2 + 8 pivots.
TEST_CASE(
    "freeze LCP: the cycling problem of review fuzz scene 481 ends within its budget (contact-freeze D0)",
    "[contact]") {
  constexpr int k8 = 8;
  constexpr double q8[k8] = {-14.527577807797368,    -1565.6248637807266, 0.0048430905621230256,
                             0.39217437324102705,    1565.8058822617095,  -0.0048430905621230256,
                             -0.0048430905621230256, 0.37093523981636678};
  constexpr double M8[k8 * k8] = {1.0000000000010001,
                                  0,
                                  0.035446480777837283,
                                  -0.78167936502238544,
                                  0,
                                  -0.035446480777837283,
                                  -0.035446480777837283,
                                  -0.78167936502238544,
                                  0,
                                  1.0000000000010001,
                                  0,
                                  0,
                                  -1,
                                  0,
                                  0,
                                  0,
                                  0.035446480777837283,
                                  0,
                                  1.0000000000010001,
                                  0,
                                  0,
                                  -0.99999999999999989,
                                  -0.99999999999999989,
                                  0,
                                  -0.78167936502238533,
                                  0,
                                  0,
                                  1.0000000000010001,
                                  0,
                                  0,
                                  0,
                                  1,
                                  0,
                                  -1,
                                  0,
                                  0,
                                  1.0000000000010001,
                                  0,
                                  0,
                                  0,
                                  -0.035446480777837283,
                                  0,
                                  -0.99999999999999989,
                                  0,
                                  0,
                                  1.0000000000010001,
                                  0.99999999999999989,
                                  0,
                                  -0.035446480777837283,
                                  0,
                                  -0.99999999999999989,
                                  0,
                                  0,
                                  0.99999999999999989,
                                  1.0000000000010001,
                                  0,
                                  -0.78167936502238533,
                                  0,
                                  0,
                                  1,
                                  0,
                                  0,
                                  0,
                                  1.0000000000010001};
  constexpr double kReg = 1e-12;
  constexpr double kTol = 1e-12;
  for (const int n : {8, 20}) {
    // Embedded among n - 8 independent contacts (unit rows, positive gaps), as the freeze sees
    // open contacts on other bodies.
    const auto nu = static_cast<std::size_t>(n);
    std::vector<double> M(nu * nu, 0.0), q(nu, 1.0), reg(nu, kReg), z(nu), L(nu * nu), r(nu);
    std::vector<int> basic(nu), idx(nu);
    for (std::size_t i = 0; i < nu; ++i) {
      if (i >= k8) {
        M[i * nu + i] = 1.0 + kReg;
        continue;
      }
      q[i] = q8[i];
      for (std::size_t j = 0; j < k8; ++j) M[i * nu + j] = M8[i * k8 + j];
    }
    int m = 0;
    const int budget = 2 * n * n + 8;
    const auto t0 = std::chrono::steady_clock::now();
    const int pivots = pm::lcp_least_index(n, M.data(), reg.data(), q.data(), kTol, budget, z.data(),
                                           basic.data(), idx.data(), m, L.data(), r.data());
    const double us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    INFO("n " << n << ": " << pivots << " pivots");
    REQUIRE(pivots >= 0);
    CHECK(pivots <= 8);  // 6
    // The solution is complementary to the regularization's scale.
    double zreg = 0.0;
    for (std::size_t i = 0; i < nu; ++i)
      if (basic[i] != 0) zreg = std::fmax(zreg, kReg * std::fabs(z[i]));
    CHECK(zreg < 1e-8);
    for (std::size_t i = 0; i < nu; ++i) {
      double w = q[i], size = std::fabs(q[i]);
      for (std::size_t j = 0; j < nu; ++j) {
        w += M[i * nu + j] * z[j];
        size += std::fabs(M[i * nu + j] * z[j]);
      }
      CHECK(z[i] >= -(kTol * size + zreg));
      CHECK(w >= -(kTol * size + zreg));
      if (basic[i] == 0) CHECK(z[i] == 0.0);
      if (basic[i] != 0) CHECK(std::fabs(w) <= 1e-12 * size + 2.0 * zreg);
    }
    WARN("review fuzz scene 481's freeze LCP among " << n << " contacts: " << pivots << " pivots in " << us
                                                     << " us");
  }
  // Without the regularization's scale the method cycles on index 2: the repeated basis stops
  // it at its 7th pivot (-2) instead of the budget (-1, after 2^20 pivots here).
  std::vector<double> z(k8), L(k8 * k8), r(k8);
  std::vector<int> basic(k8), idx(k8);
  int m = 0;
  CHECK(pm::lcp_least_index(k8, M8, nullptr, q8, kTol, 1 << 20, z.data(), basic.data(), idx.data(), m,
                            L.data(), r.data()) == -2);
  // A budget below the pivots it needs ends it with -1.
  const std::vector<double> reg8(k8, kReg);
  CHECK(pm::lcp_least_index(k8, M8, reg8.data(), q8, kTol, 2, z.data(), basic.data(), idx.data(), m, L.data(),
                            r.data()) == -1);
}

// lcp_least_index on random LCPs with a symmetric positive definite M (n of 1 to 6, condition
// numbers up to about 1e4) finds the unique solution: the one basis among all 2^n whose basic z
// and non-basic w are >= 0.
TEST_CASE("freeze LCP: random small problems match the enumeration of every basis", "[contact]") {
  std::mt19937_64 rng(0x1cbe55ULL);
  std::uniform_real_distribution<double> u(-1.0, 1.0);
  int mismatches = 0, failures = 0;
  for (int trial = 0; trial < 3000; ++trial) {
    const int n = 1 + trial % 6;
    const auto nu = static_cast<std::size_t>(n);
    std::vector<double> A(nu * nu), M(nu * nu), q(nu), reg(nu, 0.0);
    for (double& a : A) a = u(rng);
    const double shift = std::pow(10.0, -4.0 * (u(rng) + 1.0) / 2.0);  // 1e-4 .. 1
    for (std::size_t i = 0; i < nu; ++i)
      for (std::size_t j = 0; j < nu; ++j) {
        double s = i == j ? shift : 0.0;
        for (std::size_t k = 0; k < nu; ++k) s += A[i * nu + k] * A[j * nu + k];
        M[i * nu + j] = s;
      }
    for (double& x : q) x = u(rng);
    // Enumeration: every basis, solved by Cholesky; keep the complementary one.
    std::vector<double> best(nu, 0.0), L(nu * nu), rr(nu);
    int found = 0;
    for (int mask = 0; mask < (1 << n); ++mask) {
      std::vector<int> ix;
      for (int i = 0; i < n; ++i)
        if ((mask >> i) & 1) ix.push_back(i);
      const auto mb = ix.size();
      std::vector<double> zb(nu, 0.0);
      if (mb > 0) {
        for (std::size_t a = 0; a < mb; ++a) {
          for (std::size_t b = 0; b < mb; ++b)
            L[a * mb + b] = M[static_cast<std::size_t>(ix[a]) * nu + static_cast<std::size_t>(ix[b])];
          rr[a] = -q[static_cast<std::size_t>(ix[a])];
        }
        if (!pm::la::cholesky_factor(L.data(), static_cast<int>(mb))) continue;
        pm::la::cholesky_solve(L.data(), static_cast<int>(mb), rr.data());
        for (std::size_t a = 0; a < mb; ++a) zb[static_cast<std::size_t>(ix[a])] = rr[a];
      }
      bool ok = true;
      for (std::size_t i = 0; i < nu && ok; ++i) {
        double w = q[i];
        for (std::size_t j = 0; j < nu; ++j) w += M[i * nu + j] * zb[j];
        ok = ((mask >> i) & 1) != 0 ? zb[i] >= -1e-9 : w >= -1e-9;
      }
      if (ok && ++found == 1) best = zb;
    }
    REQUIRE(found >= 1);
    std::vector<double> z(nu), Ls(nu * nu), r(nu);
    std::vector<int> basic(nu), idx(nu);
    int m = 0;
    const int pivots = pm::lcp_least_index(n, M.data(), reg.data(), q.data(), 1e-12, 2 * n * n + 8, z.data(),
                                           basic.data(), idx.data(), m, Ls.data(), r.data());
    if (pivots < 0) {
      ++failures;
      continue;
    }
    double scale = 0.0, err = 0.0;
    for (std::size_t i = 0; i < nu; ++i) {
      scale = std::fmax(scale, std::fabs(best[i]));
      err = std::fmax(err, std::fabs(z[i] - best[i]));
    }
    if (err > 1e-8 * std::fmax(scale, 1.0)) ++mismatches;
  }
  CHECK(failures == 0);
  CHECK(mismatches == 0);
}

// rest-round2 D1: a Cluster::init that ran out of arena kept its capacity and topology counts,
// so add_bank, add_rigid and prepare() succeeded on a cluster whose spans were empty, and step()
// (or, 30 cache lines short, prepare() itself) dereferenced them: UBSan reported a reference
// bound to a null pointer in solve_phase and build_effective_admittance, and a release build died
// with SIGSEGV. A never-initialized cluster had the default capacity and no storage at all.
TEST_CASE("a failed Cluster::init leaves the cluster uninitialized", "[cluster]") {
  const double fs = 48000.0;
  pmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  pm::ModeCoeffs mc;
  REQUIRE(pm::design_rigid_body(0.01, fs, mc) == pm::Status::ok);
  for (auto* bk : {&a.bank, &b.bank}) {
    bk->set_mode(0, mc);
    bk->set_weight(0, 0, 1.0);
  }
  using Cl = pm::Cluster<double>;
  const Cl::Capacity cap{
      .banks = 2, .strings = 1, .ports = 2, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 1};
  // Every topology call refuses, prepare() is not_ready, step() does nothing.
  auto refuses = [&](Cl& cl) {
    CHECK_FALSE(cl.initialized());
    CHECK(cl.add_bank(&a.bank) == -1);
    CHECK(cl.bank_port(0, 0) == -1);
    const pm::Term row[2] = {{0, 1.0}, {1, -1.0}};
    CHECK(cl.add_rigid(row) == -1);
    CHECK(cl.add_spring_damper(row, 1e3, 1.0) == -1);
    CHECK(cl.add_contact(row, pm::ContactLaw::from_reference(100.0, 1e-3, 2.0, 0.0)) == -1);
    CHECK(cl.prepare() == pm::Status::not_ready);
    CHECK_FALSE(cl.prepared());
    cl.step<true>();
    CHECK(cl.contacts() == 0);
    CHECK(cl.energy() == 0.0);
    CHECK(cl.newton_failures() == 0);
  };
  for (const int short_lines : {1, 4, 30}) {
    INFO(short_lines << " cache lines short");
    pm::HeapArena arena(Cl::required_bytes(cap) - static_cast<std::size_t>(short_lines) * pm::kCacheLine);
    Cl cl;
    REQUIRE(cl.init(arena, cap, fs) == pm::Status::out_of_memory);
    refuses(cl);
  }
  // A failed re-init of a working, prepared cluster drops its components and preparation.
  pm::HeapArena full(Cl::required_bytes(cap));
  Cl cl;
  REQUIRE(cl.init(full, cap, fs) == pm::Status::ok);
  CHECK(cl.initialized());
  REQUIRE(cl.add_bank(&a.bank) == 0);
  REQUIRE(cl.add_bank(&b.bank) == 1);
  const pm::Term tie[2] = {{cl.bank_port(0, 0), 1.0}, {cl.bank_port(1, 0), -1.0}};
  REQUIRE(cl.add_rigid(tie) == 0);
  REQUIRE(cl.prepare() == pm::Status::ok);
  pm::HeapArena tiny(pm::kCacheLine);
  REQUIRE(cl.init(tiny, cap, fs) == pm::Status::out_of_memory);
  refuses(cl);
  // Bad arguments are refused before the arena is touched.
  pm::HeapArena spare(Cl::required_bytes(cap));
  CHECK(cl.init(spare, cap, 0.0) == pm::Status::invalid_argument);
  CHECK(cl.init(spare, cap, std::numeric_limits<double>::infinity()) == pm::Status::invalid_argument);
  Cl::Capacity negative = cap;
  negative.contacts = -1;
  CHECK(cl.init(spare, negative, fs) == pm::Status::invalid_argument);
  CHECK(spare.used() == 0);
  refuses(cl);
  // A cluster that was never initialized has zero capacity.
  Cl fresh;
  refuses(fresh);
  // The same arena then initializes it.
  CHECK(fresh.init(spare, cap, fs) == pm::Status::ok);
  CHECK(fresh.initialized());
  CHECK(fresh.add_bank(&a.bank) == 0);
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

// T3 on a restrike (integration D1). With one contact, the step after onset was warm-started
// at the small onset force while the root, after a restrike, is 10-25 times larger: the one
// 6-iteration solve missed and returned its passive bracket end, about twice the root (C4: a
// one-sample click, per-step balance 4.9e-2). Onset now starts cold (the secant start from the
// classified bracket), and a missed single-contact solve is retried. The verifier's restrike
// stress (88 notes, 3696 runs per rate) failed 101 runs at 22.05 kHz; it fails none at 22.05,
// 44.1, 48 or 96 kHz now, but 18 runs with the cold onset alone (note 89 below) and 10 with the
// retry alone (note 87 below).
TEST_CASE("T3 restrike: unison 1 at 22.05 kHz, a second strike during or just after the first",
          "[contact][T3]") {
  const double fs = 22050.0;
  struct Restrike {
    int note;
    double first, second;  ///< hammer speeds [m/s]; negative: minus a MIDI velocity
    int gap_samples;       ///< second strike after this many samples
  };
  for (const Restrike rs :
       {Restrike{60, -127.0, -127.0, 22}, Restrike{89, -127.0, -64.0, 22}, Restrike{87, 10.0, 10.0, 66}}) {
    pm::StringKeySpec spec = pm::default_piano_key(rs.note, fs);
    spec.unison = 1;
    auto arena = std::make_unique<pm::HeapArena>(pm::StringKey<double>::required_bytes(spec));
    auto key = std::make_unique<pm::StringKey<double>>();
    REQUIRE(key->init(*arena, spec) == pm::Status::ok);
    auto speed = [&](double v) { return v > 0.0 ? v : spec.hammer.speed_for_velocity(-v); };
    REQUIRE(key->strike(speed(rs.first)));
    key->process<true>(nullptr, rs.gap_samples);
    REQUIRE(key->strike(speed(rs.second)));
    key->process<true>(nullptr, static_cast<int>(0.05 * fs));
    INFO("note " << rs.note << ": " << speed(rs.first) << " m/s, then " << speed(rs.second) << " m/s after "
                 << rs.gap_samples << " samples");
    CHECK(key->newton_failures() == 0);
    CHECK(key->max_balance_error() < 1e-9);
    CHECK(key->newton_iterations() > 0);
  }
}

// integration D0 and D1: dense restrikes and fast throws still failed T3 on unison-1 keys. A
// strike moved the contacts without clearing their force history, so a restrike during contact
// warm-started from the old contact's extrapolated force (note 82: 164.3 N against a root of
// 32.6 N), and the missed solve's one retry, 6 iterations from its passive bracket end, ran out
// on fast closures, which need 7-12 in all: note 82 with 20 strikes 1 ms apart failed 2 steps
// (93.1 N applied where the root was 32.6 N, balance 0.16), note 89 with strikes 15 samples
// apart 7, and single 50 and 100 m/s throws one each. Now a moved contact starts cold and a
// missed solve continues from its bracket. Unison 3 retries the same way when a scalar solve of
// the warm-start gate misses (note 73; note 96 at 11.025 kHz, a rate pmcore takes: 7 failed steps
// without) or one of its contacts is live alone in the joint solve (note 60 at 11.025 kHz: 1).
TEST_CASE("T3 restrike: three or more strikes within 1 ms, and fast throws", "[contact][T3]") {
  struct Throws {
    double fs;
    int note, unison;
    int strikes;
    int every;     ///< samples between strikes
    double speed;  ///< m/s; 0: the MIDI velocities 127, 64, 127, 10, 110 repeating
  };
  constexpr double kVelocities[5] = {127.0, 64.0, 127.0, 10.0, 110.0};
  for (const Throws t : {Throws{22050.0, 82, 1, 20, 22, 0.0}, Throws{22050.0, 89, 1, 20, 15, 0.0},
                         Throws{22050.0, 80, 1, 1, 1, 50.0}, Throws{22050.0, 60, 1, 1, 1, 100.0},
                         Throws{22050.0, 73, 3, 10, 110, 50.0}, Throws{11025.0, 96, 3, 10, 55, 100.0},
                         Throws{11025.0, 60, 3, 10, 77, 90.0}}) {
    pm::StringKeySpec spec = pm::default_piano_key(t.note, t.fs);
    spec.unison = t.unison;
    auto arena = std::make_unique<pm::HeapArena>(pm::StringKey<double>::required_bytes(spec));
    auto key = std::make_unique<pm::StringKey<double>>();
    REQUIRE(key->init(*arena, spec) == pm::Status::ok);
    for (int i = 0; i < t.strikes; ++i) {
      REQUIRE(key->strike(t.speed > 0.0 ? t.speed : spec.hammer.speed_for_velocity(kVelocities[i % 5])));
      key->process<true>(nullptr, t.every);
    }
    key->process<true>(nullptr, static_cast<int>(0.03 * t.fs));
    INFO("note " << t.note << " unison " << t.unison << " at " << t.fs << " Hz: " << t.strikes << " strikes "
                 << t.every << " samples apart at " << t.speed << " m/s (0: the MIDI pattern)");
    CHECK(key->newton_failures() == 0);
    CHECK(key->max_balance_error() < 1e-9);
    CHECK(key->newton_iterations() > 0);
  }
}

// T3 with damped felt (crit01): lambda = c/k of 0.5-1.0 s/m is ordinary felt, and there the
// damping slope dominates Phi', which log x does not linearize. Treble keys at mf-ff, where
// the contact is shortest and the release fastest.
TEST_CASE("T3 on the treble with damped felt", "[contact][T3]") {
  const double fs = 48000.0;
  for (const int unison : {1, 3}) {  // 3: the joint solve of the unison contacts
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
