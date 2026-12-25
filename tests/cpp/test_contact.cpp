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

#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/contact.hpp"

#include "test_util.hpp"

namespace {

constexpr double kT = 1.0 / 48000.0;
constexpr double kEpsD = std::numeric_limits<double>::epsilon();

/// |F - Phi(x(F))| of the scalar problem F = Phi(d0, d0 + ddf - h F).
double contact_residual(const bdsm::ContactLaw& law, double d0, double ddf, double h, double F,
                        double T = kT) {
  double phi = 0.0;
  double dphi = 0.0;
  law.force(d0, d0 + ddf - h * F, T, phi, dphi);
  return std::fabs(F - phi);
}

/// The scalar root by bisection of the increasing R(F) on [0, Phi(d0 + ddf)], to the last bit.
double bisection_root(const bdsm::ContactLaw& law, double d0, double ddf, double h, double T = kT) {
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
bool is_root(const bdsm::ContactLaw& law, double d0, double ddf, double h, double F, double T = kT) {
  const double ref = bisection_root(law, d0, ddf, h, T);
  double phi = 0.0, dphi = 0.0;
  law.force(d0, d0 + ddf - h * F, T, phi, dphi);
  const double rounding = 8.0 * kEpsD * dphi * (std::fabs(d0) + std::fabs(ddf) + h * std::fabs(F));
  const double allowed = std::fmax(std::fmax(1e-9 * std::fmax(F, bdsm::kContactTinyForce), rounding),
                                   4.0 * contact_residual(law, d0, ddf, h, ref, T));
  return std::fabs(F - phi) <= allowed &&
         std::fabs(F - ref) <= 1e-8 * std::fmax(ref, bdsm::kContactTinyForce);
}

/// The work F dd - (V(d0 + dd) - V(d0)) of a scalar solve's force at the motion it causes.
double scalar_work(const bdsm::ContactLaw& law, double d0, double ddf, double h, double F) {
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
ContactRun run_contacts(bdsm::Cluster<double>& cl, int n, Push push) {
  ContactRun r;
  bdsmtest::AuditRun<double> audit;
  const double e0 = cl.energy();
  double work = 0.0;
  double gross = 0.0;
  for (int k = 0; k < n; ++k) {
    push(cl);
    audit.step(cl, 1e-30);
    const bdsm::ClusterAudit& au = cl.last_audit();
    work += au.ext_work;
    gross += au.gross_work;
    const double allowed =
        1e-9 * (e0 + std::fmax(work, 0.0)) + 100.0 * std::numeric_limits<double>::epsilon() * gross + 1e-300;
    r.worst_excess = std::fmax(r.worst_excess, (cl.energy() - e0 - work) / allowed);
    for (int c = 0; c < cl.contacts(); ++c) {
      const bdsm::ContactState& st = cl.contact_state(c);
      if (!st.active) {
        if (st.force != 0.0 || !st.converged) ++r.bad_inactive;
        continue;
      }
      ++r.active_steps;
      const bdsm::ContactSolve replay = bdsm::solve_contact(cl.contact_law(c), st.start_compression,
                                                            st.free_increment, st.half_T_b, kT, st.force, 50);
      r.max_replay_error = std::fmax(r.max_replay_error, std::fabs(replay.force - st.force) /
                                                             std::fmax(st.force, bdsm::kContactTinyForce));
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
double rebuilt_residual(const bdsm::Cluster<double>& cl, int c, double T) {
  const bdsm::ContactState& st = cl.contact_state(c);
  const double d0 = st.start_compression;
  const double x = d0 + st.free_increment - st.half_T_b * st.force;
  double phi = 0.0, dphi = 0.0;
  if (d0 > 0.0 || x > 0.0) cl.contact_law(c).force(d0, x, T, phi, dphi);
  const double x_scale = std::fabs(d0) + std::fabs(st.free_increment) + st.half_T_b * std::fabs(st.force);
  const double tol =
      1e-9 * std::fmax(std::fabs(st.force), bdsm::kContactTinyForce) + 8.0 * kEpsD * dphi * x_scale;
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
FailRun run_failing(bdsm::Cluster<double>& cl, int n, double T, Push push) {
  FailRun r;
  const double e0 = cl.energy();
  double work = 0.0, gross = 0.0, prev_gross = 0.0;
  std::uint64_t counted = cl.newton_failures();
  for (int k = 0; k < n; ++k) {
    push(cl, k);
    const double eb = cl.energy();
    cl.step<true>();
    const double ea = cl.energy();
    const bdsm::ClusterAudit& au = cl.last_audit();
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
      const bdsm::ContactState& st = cl.contact_state(c);
      const bdsm::ContactLaw& law = cl.contact_law(c);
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

/// A chain wall - m - ... - m - wall of `bodies` rigid bodies of `mass` (bodies + 1 contacts,
/// laws from_reference(2000/2000/1000/2000 N at 1 mm, alpha 1.5/2.5/3.5/1.0, lambda), each
/// compressed by 10 um), the end bodies thrown together at 0.5 m/s and pushed together by
/// `push` N: the review's stiff chains.
struct Chain {
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<double>>> banks;
  bdsmtest::OwnedCluster<double> oc;
  double mass, push, fs;
  Chain(int bodies, double mass_kg, double push_n, double lambda, double fs_hz)
      : oc({.banks = bodies,
            .strings = 0,
            .ports = bodies,
            .junctions = 0,
            .contacts = bodies + 1,
            .terms = 2 * bodies + 2,
            .host_ports = 1},
           fs_hz),
        mass(mass_kg),
        push(push_n),
        fs(fs_hz) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_rigid_body(mass, fs, c) == bdsm::Status::ok);
    bdsm::Cluster<double>& cl = oc.cluster;
    for (int i = 0; i < bodies; ++i) {
      banks.push_back(std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, fs));
      banks.back()->bank.set_mode(0, c);
      banks.back()->bank.set_weight(0, 0, 1.0);
      REQUIRE(cl.add_bank(&banks.back()->bank) == i);
      REQUIRE(cl.bank_port(i, 0) == i);
    }
    constexpr double kF1[4] = {2000.0, 2000.0, 1000.0, 2000.0}, kAlpha[4] = {1.5, 2.5, 3.5, 1.0};
    for (int k = 0; k <= bodies; ++k) {
      const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(kF1[k % 4], 1e-3, kAlpha[k % 4], lambda);
      if (k == 0) {
        const bdsm::Term row[1] = {{0, -1.0}};
        REQUIRE(cl.add_contact(row, law) == k);
      } else if (k == bodies) {
        const bdsm::Term row[1] = {{bodies - 1, 1.0}};
        REQUIRE(cl.add_contact(row, law) == k);
      } else {
        const bdsm::Term row[2] = {{k - 1, 1.0}, {k, -1.0}};
        REQUIRE(cl.add_contact(row, law) == k);
      }
    }
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    for (int k = 0; k <= bodies; ++k) cl.set_contact_compression(k, 1e-5);
    banks.front()->bank.set_state(0, 0.0, 0.5);
    banks.back()->bank.set_state(0, 0.0, -0.5);
  }
  FailRun run(int steps) {
    const int last = static_cast<int>(banks.size()) - 1;
    return run_failing(oc.cluster, steps, 1.0 / fs, [this, last](bdsm::Cluster<double>& cc, int) {
      cc.external_bank_effort(0, 0, push);
      cc.external_bank_effort(last, 0, -push);
    });
  }
  [[nodiscard]] double kinetic() const {
    double ke = 0.0;
    for (const auto& b : banks) ke += 0.5 * mass * b->bank.velocity(0) * b->bank.velocity(0);
    return ke;
  }
};

// Scenes of the review's passivity fuzz (pfuzz2: 1-5 bodies of 1 ug-1 kg, rigid or one
// physical mode; 2-8 contacts on walls, pairs, duplicate, opposed, scaled and random rows;
// one rigid or spring-damper junction; omega_c T of 1 to 1e4), dumped at full precision so
// that every platform runs the same scene (the generator's distributions differ between
// standard libraries).
struct FzBody {
  int rigid;                   ///< 1: rigid body of `mass`; 0: one mode (mass, r, k)
  double mass, r, k, v, push;  ///< mode, initial velocity, constant push (N)
};
struct FzJunction {
  int kind, a, b;  ///< -1 none, 0 rigid, 1 spring-damper on the row (port a, 1), (port b, -1)
  double k, c;
};
struct FzTerm {
  int port;  ///< -1: unused
  double coeff;
};
struct FzContact {
  FzTerm terms[3];
  double k, alpha, c, d0;
};
struct FzScene {
  int seed;
  double fs;
  std::vector<FzBody> bodies;
  FzJunction junction;
  std::vector<FzContact> contacts;
  int alternate, period;  ///< the push reverses every period steps when alternate
};

/// What a fuzz scene's run reports.
struct FzRun {
  bool finite = true;
  std::uint64_t failures = 0, sweeps = 0, freezes = 0, glues = 0, unverified = 0;
  /// The smallest per-contact F dd - (V(d+) - V(d)) on a failed step that took a checked
  /// candidate, over the step scale (the audit's measure, from the discrete-gradient force:
  /// potentials lose these digits here).
  double min_work_failed = 0.0;
  /// The same with each contact's rounding floor added (run_fuzz_scene): what the fallback's
  /// check of the predicted work guarantees at the actual motion, on every platform.
  double min_margin_failed = 0.0;
  /// The smallest per-contact work on a step where no candidate passed the check, over the step
  /// scale: the least negative candidate is taken there, bounded by nothing but T4's bound.
  double min_work_unverified = 0.0;
  double worst_excess = 0.0;  ///< T4's double bound
  /// Failed steps on which a contact held by the rigid junction (its row a multiple of the
  /// junction's: no force moves it) missed its own law, F = Phi(d, d + dd_free), by more than
  /// 1e-6 of the force. (Its B entries are rounding, so its free increment is known only to
  /// about 1e-8 here; a rigid row given no force misses by all of it.)
  long rigid_misses = 0;
  long rigid_rows = 0;
};

/// Contact c's row is a multiple of a rigid junction's row (a, 1), (b, -1).
bool on_rigid_row(const FzScene& sc, int c) {
  if (sc.junction.kind != 0) return false;
  const FzTerm* t = sc.contacts[static_cast<std::size_t>(c)].terms;
  if (t[0].port < 0 || t[1].port < 0 || t[2].port >= 0) return false;
  const bool ab = t[0].port == sc.junction.a && t[1].port == sc.junction.b;
  const bool ba = t[0].port == sc.junction.b && t[1].port == sc.junction.a;
  return (ab || ba) && t[0].coeff == -t[1].coeff;
}

FzRun run_fuzz_scene(const FzScene& sc, int steps) {
  const double fs = sc.fs;
  const int nb = static_cast<int>(sc.bodies.size());
  const int nc = static_cast<int>(sc.contacts.size());
  std::vector<std::unique_ptr<bdsmtest::OwnedBank<double>>> banks;
  for (const FzBody& b : sc.bodies) {
    banks.push_back(std::make_unique<bdsmtest::OwnedBank<double>>(1, 1, fs));
    bdsm::ModeCoeffs mc;
    REQUIRE((b.rigid != 0 ? bdsm::design_rigid_body(b.mass, fs, mc)
                          : bdsm::design_physical_mode(b.mass, b.r, b.k, fs, mc)) == bdsm::Status::ok);
    banks.back()->bank.set_mode(0, mc);
    banks.back()->bank.set_weight(0, 0, 1.0);
  }
  bdsmtest::OwnedCluster<double> oc({.banks = nb,
                                     .strings = 0,
                                     .ports = nb,
                                     .junctions = 1,
                                     .contacts = nc,
                                     .terms = 4 * nc + 4,
                                     .host_ports = 1},
                                    fs);
  bdsm::Cluster<double>& cl = oc.cluster;
  for (int b = 0; b < nb; ++b) {
    REQUIRE(cl.add_bank(&banks[static_cast<std::size_t>(b)]->bank) == b);
    REQUIRE(cl.bank_port(b, 0) == b);
  }
  if (sc.junction.kind >= 0) {
    const bdsm::Term row[2] = {{sc.junction.a, 1.0}, {sc.junction.b, -1.0}};
    REQUIRE((sc.junction.kind == 0 ? cl.add_rigid(row)
                                   : cl.add_spring_damper(row, sc.junction.k, sc.junction.c)) == 0);
  }
  for (int c = 0; c < nc; ++c) {
    const FzContact& fc = sc.contacts[static_cast<std::size_t>(c)];
    bdsm::Term row[3];
    std::size_t n = 0;
    for (const FzTerm& t : fc.terms)
      if (t.port >= 0) row[n++] = {t.port, t.coeff};
    bdsm::ContactLaw law;
    law.k = fc.k;
    law.alpha = fc.alpha;
    law.c = fc.c;
    REQUIRE(cl.add_contact(std::span<const bdsm::Term>(row, n), law) == c);
  }
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  for (int c = 0; c < nc; ++c) cl.set_contact_compression(c, sc.contacts[static_cast<std::size_t>(c)].d0);
  for (int b = 0; b < nb; ++b)
    banks[static_cast<std::size_t>(b)]->bank.set_state(0, 0.0, sc.bodies[static_cast<std::size_t>(b)].v);
  FzRun r;
  const double e0 = cl.energy();
  double work = 0.0, gross = 0.0, prev_gross = 0.0;
  std::uint64_t counted = 0;
  std::uint64_t unverified = 0;
  for (int k = 0; k < steps; ++k) {
    const double sign = sc.alternate != 0 && (k / sc.period) % 2 == 1 ? -1.0 : 1.0;
    for (int b = 0; b < nb; ++b)
      if (sc.bodies[static_cast<std::size_t>(b)].push != 0.0)
        cl.external_bank_effort(b, 0, sign * sc.bodies[static_cast<std::size_t>(b)].push);
    const double eb = cl.energy();
    cl.step<true>();
    const double ea = cl.energy();
    const bdsm::ClusterAudit& au = cl.last_audit();
    if (!std::isfinite(ea) || !std::isfinite(au.ext_work)) {
      r.finite = false;
      break;
    }
    work += au.ext_work;
    gross += au.gross_work;
    const double scale = std::fmax(std::fmax(std::fmax(eb, ea), std::fabs(au.ext_work) + au.dissipated),
                                   std::fmax(std::fmax(au.gross_work, prev_gross), 1e-300));
    prev_gross = au.gross_work;
    const double allowed = 1e-9 * (e0 + std::fmax(work, 0.0)) + 100.0 * kEpsD * gross + 1e-300;
    r.worst_excess = std::fmax(r.worst_excess, (ea - e0 - work) / allowed);
    const bool took_unverified = cl.contact_unverified() != unverified;
    unverified = cl.contact_unverified();
    if (took_unverified)
      r.min_work_unverified = std::fmin(r.min_work_unverified, au.contact_actual_dissipated_min / scale);
    if (cl.newton_failures() != counted && !took_unverified) {
      r.min_work_failed = std::fmin(r.min_work_failed, au.contact_actual_dissipated_min / scale);
      // The fallback checks each candidate's work at the motion the solver predicts, dd =
      // free_increment - half_T_b F. The audit measures it at the banks' actual motion. The two
      // differ by the prediction's rounding, which a junction amplifies: where it cancels most
      // of a row's own admittance sum_k coeff_k^2 Y0_k (amplification A = that over B_cc), B
      // and the free increment keep only eps A of their size. dd then carries up to eps A
      // (|free_increment| + |half_T_b F|), and the work F dd - (V(d+) - V(d)) up to
      // (|F| + |F_el| + |Phi|) times that (16 times, for margin). In scene 497 (a k = 3e26 wall
      // on a 2.5 ug body tied to a 0.76 kg one: A = 3e8) the floor reaches 6e-5 of the step
      // scale; the build's rounding (fused multiply-adds, libm) decides how much of it shows,
      // up to 3e-6 so far. The freeze's energy-creating mutants leave -1.1e-3 there.
      for (int c = 0; c < nc; ++c) {
        const bdsm::ContactState& st = cl.contact_state(c);
        double own = 0.0;
        for (const FzTerm& t : sc.contacts[static_cast<std::size_t>(c)].terms)
          if (t.port >= 0) own += t.coeff * t.coeff * banks[static_cast<std::size_t>(t.port)]->bank.Y0(0, 0);
        const double b_cc = 2.0 * fs * st.half_T_b;
        const double amp = std::fmax(1.0, own / std::fmax(b_cc, 1e-300 + 1e-12 * own));
        const double d0 = st.start_compression;
        const double d1 = st.compression;
        const bdsm::ContactLaw::Eval ev = cl.contact_law(c).eval(d0, d1, 1.0 / fs);
        const double w = (st.force - ev.fe) * (d1 - d0);
        const double ddd =
            16.0 * kEpsD * amp * (std::fabs(st.free_increment) + std::fabs(st.half_T_b * st.force));
        const double floor = (std::fabs(st.force) + std::fabs(ev.fe) + std::fabs(ev.phi)) * ddd;
        r.min_margin_failed = std::fmin(r.min_margin_failed, (w + floor) / scale);
      }
    }
    if (cl.newton_failures() != counted) {
      for (int c = 0; c < nc; ++c)
        if (on_rigid_row(sc, c)) {
          const bdsm::ContactState& st = cl.contact_state(c);
          const double d0 = st.start_compression;
          const double x = d0 + st.free_increment - st.half_T_b * st.force;
          double phi = 0.0, dphi = 0.0;
          if (d0 > 0.0 || x > 0.0) cl.contact_law(c).force(d0, x, 1.0 / fs, phi, dphi);
          if (std::fabs(st.force - phi) > 1e-6 * std::fmax(std::fmax(st.force, phi), 1e-12)) ++r.rigid_misses;
        }
    }
    counted = cl.newton_failures();
  }
  for (int c = 0; c < nc; ++c) r.rigid_rows += on_rigid_row(sc, c) ? 1 : 0;
  r.failures = cl.newton_failures();
  r.sweeps = cl.contact_fallback_sweeps();
  r.freezes = cl.contact_freezes();
  r.glues = cl.contact_glues();
  r.unverified = cl.contact_unverified();
  return r;
}

}  // namespace

TEST_CASE("discrete-gradient force conserves the potential exactly", "[contact]") {
  const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.0);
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
  const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.5);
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
  using bdsm::ContactLaw;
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
  const bdsm::ContactLaw felt = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  // Piano regime: warm start near the previous force.
  const double h_felt = 0.5 * T * 0.22;
  bdsm::ContactSolve s = bdsm::solve_contact(felt, 4e-4, 1e-6, h_felt, T, 10.0);
  CHECK(s.converged);
  CHECK(s.iterations <= 6);
  CHECK(contact_residual(felt, 4e-4, 1e-6, h_felt, s.force) <= 1e-9 * s.force);
  // Open and cannot close: exactly zero, no iterations.
  s = bdsm::solve_contact(felt, -1e-4, 5e-5, 1e-6, T, 0.0);
  CHECK(s.force == 0.0);
  CHECK(s.iterations == 0);
  // A brutally stiff contact with a cold start still converges in the log-x variable, also
  // from d0 > 0 when the root releases past x = 0 (an F step: log x cannot reach it).
  const bdsm::ContactLaw stiff = bdsm::ContactLaw::from_reference(2000.0, 1e-3, 3.5, 0.0);
  const double h_stiff = 0.5 * T * 50.0;
  for (const double d0 : {0.0, 1e-4, 2e-4, 3e-4, 4e-4}) {
    const double ddf = 2e-4 - 1.5 * d0;
    s = bdsm::solve_contact(stiff, d0, ddf, h_stiff, T, 0.0, 12);
    INFO("d0 " << d0);
    CHECK(s.converged);
    CHECK(contact_residual(stiff, d0, ddf, h_stiff, s.force) <= 1e-9 * s.force);
    CHECK(is_root(stiff, d0, ddf, h_stiff, s.force));
  }
  // Capped at one iteration: the fallback must not create energy.
  s = bdsm::solve_contact(stiff, 1e-4, 3e-4, h_stiff, T, 0.0, 1);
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
  bdsm::ContactLaw law;
  law.k = 90222490.250208214;
  law.alpha = 1.635864466557615;
  law.c = 0.0;
  const double d0 = 7.6022432586094172e-06;
  const double ddf = -2.4703357449652418e-06;
  const double h = 7.4019077889652082e-05;
  const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, ddf, h, kT, 0.003346742941209499);
  CHECK(s.converged);
  CHECK(s.force == Catch::Approx(0.10633538449).epsilon(1e-9));
  CHECK(d0 + ddf - h * s.force < 0.0);
  CHECK(contact_residual(law, d0, ddf, h, s.force) <= 1e-9 * s.force);
}

TEST_CASE("solve_contact: an overflowing log-x step bisects instead of converging (conf13)", "[contact]") {
  // Warm start 5e-20 m above x = 0 and above the root: L / L' overflowed exp, the step went
  // to F = -inf, inf <= 1e-9 inf passed the step test, and the solver returned F = 0 flagged
  // converged while the contact compressed (about 0.47 J created in one step).
  const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(2000.0, 1e-3, 3.0, 0.0);
  const double d0 = 5e-4, ddf = 5e-4, h = 1.2e-5;
  const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, ddf, h, kT, 83.333333333333329);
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
  CHECK(bdsm::solve_contact_step_converged(10.0, 10.0 - 1e-11, 4e-11, 3.0, tol));
  CHECK(bdsm::solve_contact_step_converged(10.0, 10.0, 0.0, 3.0, tol));
  // conf13: the step overflowed to -inf (or NaN) with a residual small enough to pass alone.
  CHECK_FALSE(bdsm::solve_contact_step_converged(83.3, -inf, 1e-9, 3.0, tol));
  CHECK_FALSE(bdsm::solve_contact_step_converged(83.3, inf, 1e-9, 3.0, tol));
  CHECK_FALSE(bdsm::solve_contact_step_converged(83.3, nan, 1e-9, 3.0, tol));
  // conf11: a log-x step of 1e-12 of the force while the residual is 35% of it.
  CHECK_FALSE(bdsm::solve_contact_step_converged(0.069, 0.069 * (1.0 + 1e-12), -0.037, 0.5, tol));
  // A step above rel_tol of the force is not converged, whatever the residual.
  CHECK_FALSE(bdsm::solve_contact_step_converged(10.0, 10.0 + 1e-6, 0.0, 3.0, tol));
  // The confirmation test bounds the error itself (R' >= 1, so |f - F*| <= |r|): rel_tol of
  // the force plus the rounding of x times Phi'.
  CHECK(bdsm::solve_contact_confirmed(1.5e-7, 1.4e-16, 1.0, 1e-3, tol));
  CHECK(bdsm::solve_contact_confirmed(1.5e-7, 1e-17, 1e9, 1e-2, tol));  // 8 eps Phi' x = 1.8e-8 N
  CHECK_FALSE(bdsm::solve_contact_confirmed(1.5e-7, -5.15e-4, 2.6e9, 2e-2, tol));
  CHECK_FALSE(bdsm::solve_contact_confirmed(1.5e-7, 1e-15, 0.0, 1e-3, tol));
}

// numerics D3: a barely touching contact (d0 = 6e-12 m) whose root releases 0.7 um past x = 0.
// From the bracket end f0 (x = 0) kappa = (T/2) b Phi' is 2e14, so the F step's residual test,
// |r| <= 2 (1 + kappa) 1e-9 f, allowed |r| = 55 000 f: the solve stopped after one evaluation,
// flagged converged, 6.3e-5 below the root (R(F) = -8.2e-3 N). Where (1 + kappa) rel_tol > 1 a
// step must now be confirmed by an evaluation at the new force.
TEST_CASE("solve_contact: an F step with kappa > 1 / rel_tol converges only when confirmed (numerics D3)",
          "[contact]") {
  bdsm::ContactLaw law;
  law.k = 5627822073.0461206;
  law.alpha = 1.0024858993266728;
  law.c = 3251123.4537273301;
  const double T = 8.594465856206642e-4;
  const double d0 = 6.2510405758834684e-12, ddf = 0.010836424202834509, h = 71637.100072120855;
  const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, ddf, h, T, 4.5171449526401445e-8);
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
    const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(
        log_u(1.0, 2000.0), 1e-3, 1.5 + 2.0 * u(rng), u(rng) < 0.3 ? 0.0 : u(rng));
    const double d0 = (u(rng) - 0.5) * 2e-3;
    const double ddf = (u(rng) < 0.5 ? -1.0 : 1.0) * log_u(1e-8, 1e-3);
    const double h = 0.5 * kT * log_u(1e-4, 1e3);
    const double warm = u(rng) < 0.5 ? 0.0 : log_u(1e-3, 1e4);
    const int first_iter = 1 + static_cast<int>(u(rng) * 6.0);
    bdsm::ContactResume where;
    const bdsm::ContactSolve first = bdsm::solve_contact(law, d0, ddf, h, kT, warm, first_iter, 1e-9, &where);
    const bdsm::ContactSolve whole = bdsm::solve_contact(law, d0, ddf, h, kT, warm, first_iter + 12);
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
    const bdsm::ContactSolve resumed = bdsm::solve_contact_resume(law, d0, ddf, h, kT, where, 12);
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
    bdsm::ContactLaw law;
    law.k = p.k;
    law.alpha = p.alpha;
    law.c = p.c;
    double phi_hi = 0.0, dphi = 0.0;
    law.force(p.d0, p.d0 + p.ddf, p.T, phi_hi, dphi);
    const bdsm::ContactSolve s = bdsm::solve_contact(law, p.d0, p.ddf, p.h, p.T, p.warm);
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
  bdsm::ContactLaw law;
  law.k = 259812274.2783533;
  law.alpha = 1.8462261288217798;
  law.c = 224334176.6984317;
  const double d0 = 0.00057301348277604466, ddf = -2.1369301635271649e-05, h = 0.0083098062562768065;
  const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, ddf, h, kT, 0.0);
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
      const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(log_u(1.0, 2000.0), 1e-3, alpha, lambda);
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
      const bdsm::ContactSolve s = bdsm::solve_contact(law, d0, ddf, h, kT, warm);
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
  bdsmtest::OwnedBank<double> hammer(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, c) == bdsm::Status::ok);
  hammer.bank.set_mode(0, c);
  hammer.bank.set_weight(0, 0, 1.0);
  for (double lambda : {0.0, 0.3}) {
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 1, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ih = cl.add_bank(&hammer.bank);
    const bdsm::Term row[1] = {{cl.bank_port(ih, 0), 1.0}};  // compression rate = hammer velocity
    REQUIRE(cl.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, lambda)) == 0);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    cl.set_contact_compression(0, -1e-5);
    hammer.bank.set_state(0, 0.0, 2.0);
    bdsmtest::AuditRun<double> audit;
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
  bdsmtest::OwnedBank<double> hammer(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_rigid_body(0.008, fs, c) == bdsm::Status::ok);
  hammer.bank.set_mode(0, c);
  hammer.bank.set_weight(0, 0, 1.0);
  for (const double lambda : {0.0, 0.3, 1.0}) {
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 1, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ih = cl.add_bank(&hammer.bank);
    const bdsm::Term row[1] = {{cl.bank_port(ih, 0), 1.0}};
    REQUIRE(cl.add_contact(row, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, lambda)) == 0);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    cl.set_contact_compression(0, -1e-5);
    hammer.bank.set_state(0, 0.0, 2.0);
    double worst_gap = 0.0, total_actual = 0.0, total_law = 0.0, min_actual = 0.0;
    for (int k = 0; k < 2000; ++k) {
      const double e = cl.energy();
      cl.step<true>();
      const bdsm::ClusterAudit& au = cl.last_audit();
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
    bdsmtest::OwnedBank<double> mass(1, 1, fs);
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_rigid_body(1e-5, fs, c) == bdsm::Status::ok);
    mass.bank.set_mode(0, c);
    mass.bank.set_weight(0, 0, 1.0);
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 2, .terms = 2, .host_ports = 1},
        fs);
    auto& cl = oc.cluster;
    const int ib = cl.add_bank(&mass.bank);
    const bdsm::Term row[1] = {{cl.bank_port(ib, 0), 1.0}};
    REQUIRE(cl.add_contact(row, bdsm::ContactLaw::from_reference(wall.f1, 1e-3, wall.a1, 0.0)) == 0);
    REQUIRE(cl.add_contact(row, bdsm::ContactLaw::from_reference(wall.f2, 1e-3, wall.a2, 0.0)) == 1);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    cl.set_contact_compression(0, 0.0);
    cl.set_contact_compression(1, -2e-6);
    mass.bank.set_state(0, 0.0, 0.3);
    const ContactRun r = run_contacts(
        cl, 48000, [&](bdsm::Cluster<double>& cc) { cc.external_bank_effort(ib, 0, wall.push_n); });
    INFO("walls " << wall.f1 << " N^" << wall.a1 << ", " << wall.f2 << " N^" << wall.a2 << ", push "
                  << wall.push_n << " N: excess " << r.worst_excess << " of the bound, passivity "
                  << r.min_passivity);
    check_contact_run(r);
  }
}

TEST_CASE("a light hammer on two heavy bodies: the joint impact conserves energy", "[contact]") {
  // Both contacts share the 0.1 g hammer's port (coupling B01^2 / (B00 B11) = 0.9998).
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> hammer(1, 1, fs), body_a(1, 1, fs), body_b(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_rigid_body(1e-4, fs, c) == bdsm::Status::ok);
  hammer.bank.set_mode(0, c);
  REQUIRE(bdsm::design_rigid_body(1.0, fs, c) == bdsm::Status::ok);
  body_a.bank.set_mode(0, c);
  REQUIRE(bdsm::design_rigid_body(1.3, fs, c) == bdsm::Status::ok);
  body_b.bank.set_mode(0, c);
  for (auto* b : {&hammer.bank, &body_a.bank, &body_b.bank}) b->set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 0, .ports = 3, .junctions = 0, .contacts = 2, .terms = 4, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ih = cl.add_bank(&hammer.bank), ia = cl.add_bank(&body_a.bank), ibb = cl.add_bank(&body_b.bank);
  const int ph = cl.bank_port(ih, 0), pa = cl.bank_port(ia, 0), pb = cl.bank_port(ibb, 0);
  const bdsm::Term r0[2] = {{ph, 1.0}, {pa, -1.0}}, r1[2] = {{ph, 1.0}, {pb, -1.0}};
  const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(2000.0, 1e-3, 1.5, 0.0);
  REQUIRE(cl.add_contact(r0, law) == 0);
  REQUIRE(cl.add_contact(r1, law) == 1);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_contact_compression(0, -1e-5);
  cl.set_contact_compression(1, -1.3e-5);
  hammer.bank.set_state(0, 0.0, 3.0);
  const double e0 = cl.energy();
  const ContactRun r = run_contacts(cl, 48000, [](bdsm::Cluster<double>&) {});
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
  bdsmtest::OwnedBank<double> mass(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_rigid_body(1e-5, fs, c) == bdsm::Status::ok);
  mass.bank.set_mode(0, c);
  mass.bank.set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 3, .terms = 3, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&mass.bank);
  const bdsm::Term row[1] = {{cl.bank_port(ib, 0), 1.0}};
  const bdsm::ContactLaw wall = bdsm::ContactLaw::from_reference(2000.0, 1e-3, 1.0, 0.0);
  for (int k = 0; k < 3; ++k) REQUIRE(cl.add_contact(row, wall) == k);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_contact_compression(0, 0.0);
  cl.set_contact_compression(1, -2e-6);
  cl.set_contact_compression(2, -5e-6);
  mass.bank.set_state(0, 0.0, 0.3);
  const ContactRun r =
      run_contacts(cl, 48000, [&](bdsm::Cluster<double>& cc) { cc.external_bank_effort(ib, 0, 10.0); });
  INFO("excess " << r.worst_excess << " of the bound, passivity " << r.min_passivity);
  check_contact_run(r);
}

// numerics D0: two lossless walls on one 16.3 mg body (opposing rows, B of rank 1) at
// 22.05 kHz, pushed by 49.6 N that alternates every 200 steps; the contact resonance at the
// operating compression is about omega_c T = 7. The joint Newton fails on some steps. Its
// last Gauss-Seidel sweep left forces passive only against each other's values mid-sweep: a
// contact did -0.39 J, -31.7 J, ... -1.29e9 J of work on failed steps, and the energy went
// from E0 + W = 0.12 J to 1.4e9 J by step 1322. The second review's freeze made it passive
// (218 failed steps). Now the fallback's Gauss-Seidel sweeps meet the joint tolerance on every
// such step: the scene converges throughout.
TEST_CASE("two walls on a light body: the fallback's sweeps converge where the joint Newton fails",
          "[contact]") {
  const double fs = 22050.0;
  bdsm::ContactLaw w0, w1;
  w0.k = 7590481080149.3535;
  w0.alpha = 3.3177640997648146;
  w1.k = 19322273365832.688;
  w1.alpha = 3.5555048895504844;
  bdsmtest::OwnedBank<double> body(1, 1, fs);
  bdsm::ModeCoeffs mc;
  REQUIRE(bdsm::design_rigid_body(1.0 / (fs * 2.7749342065143967), fs, mc) == bdsm::Status::ok);
  body.bank.set_mode(0, mc);
  body.bank.set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 2, .terms = 2, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ib = cl.add_bank(&body.bank);
  const int p = cl.bank_port(ib, 0);
  const bdsm::Term r0[1] = {{p, 1.0}}, r1[1] = {{p, -1.0}};
  REQUIRE(cl.add_contact(r0, w0) == 0);
  REQUIRE(cl.add_contact(r1, w1) == 1);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_contact_compression(0, -4.9498662324535812e-05);
  cl.set_contact_compression(1, -8.6589956549353989e-07);
  body.bank.set_state(0, 0.0, 0.006295789852513169);
  const double push = 49.599657859407102;
  const FailRun r = run_failing(cl, 2000, 1.0 / fs, [&](bdsm::Cluster<double>& cc, int k) {
    cc.external_bank_effort(ib, 0, (k / 200) % 2 == 0 ? push : -push);
  });
  INFO(r.failures << " failed steps, excess " << r.worst_excess << " of the bound, passivity "
                  << r.min_passivity << ", audit gap " << r.audit_gap);
  CHECK(r.finite);
  CHECK(r.failures == 0);
  CHECK(r.missed_steps == 0);
  CHECK(r.worst_excess < 1.0);
  CHECK(r.min_passivity > -1e-12);
}

// contact D0: a stiff chain wall - m - m - wall of 1 mg bodies (three lossless contacts), the
// end bodies thrown together at 0.5 m/s and pushed together with 200 N. The old fallback
// created energy on failed steps until the run went non-finite (at 2 N, step 1308). With no
// damping the fallback's sweeps rarely pass the passivity check, so most failed steps take
// the freeze; with the pivot limit at 0 every freeze that needs a pivot fails and the glue
// takes its place. Every failed step must pass the check.
TEST_CASE("multi-contact solve failures take a passive force: a stiff three-contact chain", "[contact]") {
  for (const int pivot_limit : {-1, 0}) {
    Chain chain(2, 1e-6, 200.0, 0.0, 48000.0);
    bdsm::Cluster<double>& cl = chain.oc.cluster;
    cl.set_freeze_pivot_limit(pivot_limit);
    const FailRun r = chain.run(4000);
    INFO("pivot limit " << pivot_limit << ": " << r.failures << " failed steps ("
                        << cl.contact_fallback_sweeps() << " sweeps, " << cl.contact_freezes() << " freezes, "
                        << cl.contact_glues() << " glues, " << cl.contact_unverified()
                        << " unverified), excess " << r.worst_excess << " of the bound, passivity "
                        << r.min_passivity << ", audit gap " << r.audit_gap);
    check_failing_run(r);
    CHECK(r.failures > 100);  // 367
    CHECK(cl.contact_unverified() == 0);
    CHECK(cl.contact_fallback_sweeps() + cl.contact_freezes() + cl.contact_glues() <= r.failures);
    if (pivot_limit == 0) {
      CHECK(cl.contact_freezes() == 0);
      CHECK(cl.contact_glues() > 100);
    } else {
      CHECK(cl.contact_freezes() > 100);
      CHECK(cl.contact_glues() == 0);
    }
  }
}

// contact-freeze D2: the freeze dissipates nothing, so damped stiff chains locked into a
// period-2 orbit of the trapezoidal rule: every other step failed, the contacts' damping never
// acted, and a fifth of the energy stayed kinetic (wall - m - m - m - wall of 10 mg bodies,
// lambda 0.3 s/m, 20 N: 23 999 failed steps of 48 000, kinetic energy 1.19e-3 J of 5.33e-3 J).
// The fallback now tries Gauss-Seidel sweeps first and takes their forces when every contact
// is passive: they keep the laws' damping. The same chain of 1 mg bodies needs all 8 sweeps
// (with 4 it locked in).
TEST_CASE("damped stiff chains settle: the fallback keeps the laws' damping (contact-freeze D2)",
          "[contact]") {
  struct Case {
    double mass;
    long max_failures;  ///< measured 1 and 20
  };
  for (const Case cs : {Case{1e-5, 10}, Case{1e-6, 200}}) {
    Chain chain(3, cs.mass, 20.0, 0.3, 48000.0);
    const FailRun early = chain.run(4800);
    const double ke_early = chain.kinetic() / chain.oc.cluster.energy();
    const FailRun r = chain.run(19200);
    const double ke_end = chain.kinetic() / chain.oc.cluster.energy();
    bdsm::Cluster<double>& cl = chain.oc.cluster;
    INFO("mass " << cs.mass << ": " << r.failures << " failed steps (" << cl.contact_fallback_sweeps()
                 << " sweeps, " << cl.contact_freezes() << " freezes), kinetic / energy " << ke_early
                 << " at 0.1 s, " << ke_end << " at 0.5 s");
    CHECK(early.finite);
    CHECK(r.finite);
    CHECK(static_cast<long>(r.failures) <= cs.max_failures);
    CHECK(ke_early < 1e-6);  // settled within 0.1 s: the period-2 orbit kept about 0.2
    CHECK(ke_end < 1e-20);
    CHECK(early.min_passivity > -1e-12);
    CHECK(r.min_passivity > -1e-12);
    CHECK(early.miscounted_steps + r.miscounted_steps == 0);
  }
}

// contact-freeze D1 and D3: scenes of the review's passivity fuzz. With a junction that cancels
// most of a row's admittance (amplification 3e8, 5e6 and 6e6 in the first three), the freeze
// raised its regularization for every contact and kept the regularized compression of stiff
// held ones: contact work of -1.1e-3, -0.17 and -5e-3 of the step scale on failed steps, the
// energy 1e22 times its start in 104425, T4's double bound exceeded by 1.5e9, 8e30 and 1e13. The
// regularization is now per row, refined up to 3 times with each force kept >= 0, and every
// fallback force is checked before it is taken. The last three scenes catch freezes that are
// wrong but still checked (regularization 1e-9 in 298; rigid rows put into the LCP in 276 and
// 300367, where they created energy): those fail the check and fall to the glue or to no
// verified candidate. The work is judged with its rounding floor (run_fuzz_scene): the
// predicted motion's rounding, which the rigid junction amplifies 3e8-fold in 497 (a 2.5 ug
// body tied to a 0.76 kg one, pushed with 1.6e10 N).
TEST_CASE("review fuzz scenes: every multi-contact fallback stays passive (contact-freeze D1, D3)",
          "[contact]") {
  const FzScene scenes[] = {
      {497,
       44100,
       {{1, 0.26662803017306042, 0, 0, 1.3938143097166404, -15502280431.59157},
        {1, 0.00010722350003020669, 0, 0, -0.39001665775781297, 0},
        {0, 2.4656189886093521e-09, 5.1671262053025931e-09, 0.044830553321631494, -0.27759443866700934,
         53.643319171807043},
        {0, 0.75987977498197978, 57.882337204394766, 92224072.722698241, -0.27759443866700934, 0},
        {0, 7.2539279784784141e-06, 2.3692557472195911e-07, 0.0656624652288091, 0, 0}},
       {0, 2, 3, 0, 0},
       {{{{2, 0.5}, {3, -0.5}, {-1, 0.0}}, 26050114008667.203, 2.401230380830194, 0, 0},
        {{{2, -1}, {3, 1}, {-1, 0.0}}, 14000914.064784976, 1, 0, -4.1245296889518953e-05},
        {{{1, -1}, {-1, 0.0}, {-1, 0.0}},
         2.7919054644075105e+20,
         3.2415966514092944,
         3.684892119801757e+20,
         -0.00055521673852583411},
        {{{2, -1}, {-1, 0.0}, {-1, 0.0}},
         3.4259559429797135e+26,
         3.8817463124331408,
         5.2282724798681468e+26,
         0},
        {{{0, -1}, {-1, 0.0}, {-1, 0.0}},
         5.8204119244068471e+21,
         2.7440420069787845,
         0,
         0.00056481051428871676},
        {{{2, -1}, {3, 1}, {-1, 0.0}}, 3886987443044.9424, 1.8593919125615705, 0, 2.0797344177217627e-06},
        {{{3, 3.0065229567026028}, {0, 2.2022280666088974}, {-1, 0.0}},
         5.7052543040367016e+21,
         2.5758237087355909,
         0,
         0},
        {{{1, 1}, {0, -1}, {-1, 0.0}}, 850758679082.19849, 1, 1974890236817.3149, 0.00041756622171510842}},
       1,
       300},
      {104425,
       44100,
       {{1, 4.5892328474020362e-09, 0, 0, -0.20460608549761394, 0},
        {1, 4.0512172802102881e-06, 0, 0, -0.15952755605580957, -6313224912.3228922},
        {0, 1.4033761406561609e-07, 9.1479503314473887e-07, 0.0011666554304423133, 0.46575100783263956,
         0.020379660658726709}},
       {1, 1, 0, 189208517.46551174, 0.035981271314427826},
       {{{{1, -1}, {0, 1}, {-1, 0.0}}, 3.657539791422064e+17, 2.4611024322452089, 0, 0.00060293502123228673},
        {{{2, -0.53669558216834112}, {1, 0.18202224567981887}, {-1, 0.0}},
         3.8123327158171776e+17,
         2.6409613448259766,
         0,
         -4.8669701552140238e-05},
        {{{2, 0.55004414099184651}, {-1, 0.0}, {-1, 0.0}},
         3368331444329624.5,
         2.3366985028820575,
         0,
         -1.9561977062536454e-07},
        {{{1, -1}, {0, 1}, {-1, 0.0}},
         1.1127276578984562e+24,
         2.9947182112424473,
         1.484595638958396e+22,
         2.2910075735645538e-06},
        {{{0, -1.1402325529431592}, {2, 3.5032650340755906}, {1, -0.11475827298797141}},
         2.0802987025805554e+23,
         3.3011533800219581,
         5.6733587475217868e+20,
         -2.7175147212032164e-07},
        {{{2, -2.246981141318813}, {0, 1.7701009356012436}, {-1, 0.0}},
         4227294116414.2075,
         2.5,
         0,
         2.3024357213518309e-06},
        {{{2, -2.246981141318813}, {0, 1.7701009356012436}, {-1, 0.0}},
         112.00443625496507,
         1,
         0,
         -0.00015061216995402546}},
       1,
       285},
      {302251,
       22050,
       {{0, 0.0052759680052958703, 0.0043964648579623558, 32.263619564162205, -0.30809259825175833,
         -9.5584726286587003},
        {1, 1.5316346291006615e-09, 0, 0, -0.58556871582804204, 0},
        {1, 1.8932521657441007e-07, 0, 0, 0.02093912087088113, 4527074.4422386624}},
       {1, 2, 1, 658618.61421813385, 382.8886600328176},
       {{{{1, 0.91597368152684344}, {0, -1.4857593497576345}, {-1, 0.0}},
         2.6423354242605619e+17,
         3.8006682999399573,
         1.0248532086854222e+17,
         0},
        {{{1, 0.84004811237437993}, {-1, 0.0}, {-1, 0.0}},
         1495612024.8175015,
         2.2938182840667798,
         201909127.42069131,
         6.6158448894116615e-07},
        {{{2, -1}, {-1, 0.0}, {-1, 0.0}},
         5.1591796803667418e+17,
         3.2173174383097467,
         1.1666597168464655e+18,
         0},
        {{{1, -1}, {0, 1}, {-1, 0.0}},
         7172516800.5511684,
         2.7124889721286252,
         401949012.88756692,
         4.6577022310047295e-06},
        {{{2, 1}, {1, -1}, {-1, 0.0}},
         1.2230328978013442e+17,
         3.066190193907901,
         3.1474957112339494e+17,
         8.4508678236518988e-05},
        {{{1, -1}, {0, 1}, {-1, 0.0}}, 7652.6199824271816, 1, 10800.686767104937, 2.4341093062091412e-08},
        {{{0, -1}, {-1, 0.0}, {-1, 0.0}}, 1.5354212829574249e+18, 2.5, 0, 0},
        {{{1, -1}, {-1, 0.0}, {-1, 0.0}}, 598266084361525, 3.2423119164459635, 0, 4.5516554804338615e-05}},
       1,
       234},
      {298,
       22050,
       {{0, 3.493726054430523e-09, 1.0954030499894706e-08, 0.001791966017060593, 3.2198655824762752, 0},
        {1, 2.0843330805989651e-07, 0, 0, -0.80318588836588278, 0},
        {0, 0.0013377165740339194, 0.0004663376309150067, 1182.2494198685108, -0.13453960086956571, 0},
        {1, 4.9952288561109224e-05, 0, 0, -0.11233139846909769, -3.519029386533592}},
       {1, 1, 3, 105953212.3048521, 0.025610076728769273},
       {{{{0, -0.47809983282675589}, {-1, 0.0}, {-1, 0.0}},
         259.25485555739812,
         1.2247005254282379,
         1.9883772713685777,
         1.4881820542292115e-07},
        {{{2, 1}, {-1, 0.0}, {-1, 0.0}},
         1.7588841671904069e+18,
         2.4799584813815589,
         1.1675715997475899e+18,
         0},
        {{{0, -0.23904991641337794}, {-1, 0.0}, {-1, 0.0}},
         513208853835885.94,
         3.0745884879682115,
         1196717410154781,
         -3.8651579538819393e-06},
        {{{2, -1}, {-1, 0.0}, {-1, 0.0}},
         8722930527.5908623,
         1.5,
         2217829173.0935297,
         1.8557964756251621e-07},
        {{{0, -0.47809983282675589}, {-1, 0.0}, {-1, 0.0}},
         1653897.0472516725,
         1,
         27594.922501453279,
         -1.9288638227090158e-06},
        {{{2, -1}, {1, 1}, {-1, 0.0}},
         5622903036439263,
         1.8215607649413399,
         28103768556932.977,
         8.8335111712618293e-07},
        {{{3, -1}, {0, 1}, {-1, 0.0}}, 10590167544.273512, 2.4714502232488611, 19266087288.290051, 0},
        {{{3, -1}, {2, 1}, {-1, 0.0}},
         797564415324897.88,
         1.6212691734140385,
         2202066430452639.2,
         -1.0662530595380215e-06}},
       0,
       20},
      {276,
       22050,
       {{1, 0.00024772206840182779, 0, 0, 0.006970172650206879, 0},
        {0, 2.2532491261514101e-08, 2.7110829481394588e-08, 0.1528194597314278, 0.35156866210770149,
         -133.45396248209082},
        {1, 4.1895779658466122e-05, 0, 0, 0.35156866210770149, 0},
        {1, 9.0191921294417335e-07, 0, 0, 0, 0}},
       {0, 2, 1, 0, 0},
       {{{{0, 1}, {-1, 0.0}, {-1, 0.0}}, 150049976412.30753, 1.2541384700337987, 0, -1.5677631789743637e-07},
        {{{0, -1}, {-1, 0.0}, {-1, 0.0}},
         7.8881124561425293e+17,
         2.3609071946670879,
         1318645209986036.8,
         -9.4159945083378934e-06},
        {{{2, 1}, {1, -1}, {-1, 0.0}}, 90376653681.572235, 2.2046909850069172, 0, 0},
        {{{2, 1}, {1, -1}, {-1, 0.0}},
         149789336499610.88,
         2.1891340204059522,
         486846486192.09302,
         4.7780317446525866e-07},
        {{{0, 0.5}, {-1, 0.0}, {-1, 0.0}},
         3.0042319883245584e+20,
         2.6330766675330839,
         0,
         2.7639814486559585e-05}},
       1,
       257},
      {300367,
       48000,
       {{1, 2.1083218376790375e-08, 0, 0, 0.030307325304676162, -0.0019105922444172235},
        {0, 1.899262715215139e-09, 1.8482207654873044e-07, 0.0012258911863024375, -0.00036522806577694356, 0},
        {0, 2.9249964744664812e-05, 0.089451478425327524, 990.60064357060423, -0.00036522806577694356,
         6.9959103127565164e-07}},
       {0, 2, 1, 0, 0},
       {{{{1, 0.13762284979264514}, {-1, 0.0}, {-1, 0.0}}, 24728590986.29047, 1, 0, 1.515714176146658e-06},
        {{{2, 1}, {-1, 0.0}, {-1, 0.0}},
         1.1341824085206273e+21,
         3.7417917497895772,
         0,
         -6.3640650419862169e-06},
        {{{1, -1}, {2, 1}, {-1, 0.0}}, 23293638351.760101, 2.0852857529027706, 64413478.058799751, 0},
        {{{2, -1}, {0, 1}, {-1, 0.0}}, 4107.2799637694015, 1.3648889768297012, 2578.9330065985864, 0},
        {{{2, -1}, {1, 1}, {-1, 0.0}}, 15375342795.1768, 2.5973269015533438, 0, -8.982311509683601e-06},
        {{{2, -0.5}, {1, 0.5}, {-1, 0.0}}, 15000649.824827351, 1.4044998905442552, 2322319.9477975871, 0},
        {{{2, 1}, {0, -1}, {-1, 0.0}},
         3075729320519.2715,
         2.5753397395146251,
         24990337161.304737,
         -2.2900570531549189e-07},
        {{{2, -1}, {-1, 0.0}, {-1, 0.0}}, 1187412953.8759456, 1.5, 0, 0}},
       1,
       303},
  };
  for (const FzScene& sc : scenes) {
    const FzRun r = run_fuzz_scene(sc, 2000);
    INFO("scene " << sc.seed << ": " << r.failures << " failed steps (" << r.sweeps << " sweeps, "
                  << r.freezes << " freezes, " << r.glues << " glues, " << r.unverified
                  << " unverified), worst work " << r.min_work_failed << " of the step scale ("
                  << r.min_margin_failed << " with the measurement floor; " << r.min_work_unverified
                  << " unverified), excess " << r.worst_excess << " of T4's bound");
    CHECK(r.finite);
    CHECK(r.failures > 100);
    CHECK(r.worst_excess < 1.0);
    // Every checked candidate is passive within T4's double check (-1e-9 of the step scale) once
    // the rounding floor is added: at worst -5.3e-13 in these scenes on Apple clang arm64,
    // g++-16, clang 23 (Debug, ASan) and x86_64 without FMA. The raw measure in scene 497 is
    // -6.3e-7, -4.6e-7, -4.6e-7 and -2.9e-6 there. A step where no candidate passed takes the
    // least negative one, bounded by T4's bound alone (497: 2 such steps on Apple clang, at
    // -2.6e-7 raw; 15 on x86_64).
    CHECK(r.min_margin_failed > -1e-9);
    // A contact held by the rigid junction keeps its law in the fallback (497: 3 such rows).
    CHECK(r.rigid_misses == 0);
    if (sc.seed == 497) CHECK(r.rigid_rows == 3);
    // Every failed step took a checked force (104425's unverified steps sit at -1e-12 to -1e-9
    // of the scale, the precision of its predicted motion).
    if (sc.seed != 104425) CHECK(r.glues + r.unverified <= r.failures / 20);
  }
}

// contact D3: the fallback's check itself (its tolerance kPassiveTol, its scale, and that the
// freeze is checked at all) had no test that fails without it. Five scenes of the review's
// passivity fuzz without a junction (omega_c T of 1-1e4), whose first steps fail and take a
// candidate that the check decides. In 299, 383, 467 and 817 the gross work of the pushes
// (2e2-3e13 N) dwarfs the stored energy, and the first sweeps' margins lie between -1e-9 and
// -1e-12 of the step scale: a 1e-9 tolerance, or a scale that counts the gross work 1000 times,
// takes one of them and ends T4's double bound 4e2-1.2e4 times over within two steps (here the
// worst excess is 2e-3 of it). In 285 (k up to 3.5e20 at 192 kHz) the freeze of step 3 fails
// the check and the glue is taken (worst contact work -6e-14 of the scale); taken unchecked, the
// freeze's worst contact does -1.0e-8 of it. On Apple clang arm64, g++-16, clang 23 (Debug, ASan)
// and x86_64 without FMA the five scenes' worst failed-step work is -4.3e-13 of the scale and
// their worst excess 1.8e-3 of T4's bound.
TEST_CASE("the fallback's check decides on gross-dominated steps (contact D3)", "[contact]") {
  const FzScene scenes[] = {
      {285,
       192000,
       {{0, 2.2658235592925044e-05, 3.3069563764935708e-06, 44.025616322220174, 0.054092021359318038,
         -0.12481974828894915},
        {0, 0.037306280878941681, 17.124136538221563, 497805251.09826732, 0, 0},
        {1, 1.9926095895023938e-08, 0, 0, 0.031877432974177979, 218.63949081238479},
        {0, 0.3662440611629833, 6729.091870599801, 6928532453.8019533, -0.10343275565933571, 0}},
       {-1, -1, -1, 0, 0},
       {{{{3, 1}, {-1, 0.0}, {-1, 0.0}},
         4.2262854476548614e+17,
         1.7206026354942794,
         0,
         2.1153293569670027e-05},
        {{{2, 2.8058357339633289}, {-1, 0.0}, {-1, 0.0}},
         1002435220486.217,
         2.3957533230309185,
         0,
         -9.9181921091678825e-05},
        {{{3, 1}, {2, -1}, {-1, 0.0}}, 1609829411.0461838, 2.5711129938739599, 0, -0.00058031913312866926},
        {{{0, 4.2944743975703012}, {-1, 0.0}, {-1, 0.0}},
         70967562126007664,
         3.0694734891518434,
         1.5402196444649318e+17,
         -1.0244386326347456e-06},
        {{{2, -1}, {-1, 0.0}, {-1, 0.0}},
         3.5424322451548956e+20,
         2.6728786967178824,
         0,
         -5.0839958973119777e-07},
        {{{3, -1}, {2, 1}, {-1, 0.0}}, 53530886612446168, 2.0147765393975776, 81273970776621408, 0},
        {{{0, -4.2944743975703012}, {-1, 0.0}, {-1, 0.0}},
         1509967969408599,
         3.9874153333386135,
         0,
         -0.00077708409969160105}},
       0,
       26},
      {299,
       48000,
       {{0, 3.5806673726424871e-07, 0.00029023511737653451, 4670.221199683976, -0.038361747337162501, 0},
        {1, 0.70832097221838086, 0, 0, 3.9794828402330999, -684665228.91321111},
        {1, 0.00087750998266653045, 0, 0, 0.045492524533041111, 49059.51413452487}},
       {-1, -1, -1, 0, 0},
       {{{{2, -1}, {0, 1}, {-1, 0.0}}, 51055484128.538956, 2.2313889559414819, 0, -5.2225885179232612e-06},
        {{{2, -1}, {0, 1}, {-1, 0.0}},
         9772415.5070250351,
         1.4842193134924886,
         685936.53086711036,
         5.2746935247532806e-05},
        {{{0, 1}, {-1, 0.0}, {-1, 0.0}}, 8602579989.5965881, 2.2056939996523428, 0, 2.8507842040243532e-06},
        {{{2, 1.3718982809174527}, {-1, 0.0}, {-1, 0.0}},
         1216473336750634,
         1.329445427924649,
         0,
         -1.3221531680550062e-07},
        {{{1, -1}, {-1, 0.0}, {-1, 0.0}}, 472731752547835, 1.1260236151851468, 0, 0},
        {{{2, -1}, {1, 1}, {-1, 0.0}},
         789244202506.21216,
         2.2238821613057942,
         1678162086467.4204,
         -8.4064143570097312e-05},
        {{{0, -1}, {2, 1}, {-1, 0.0}}, 1.2507076635432358e+18, 2.5, 0, 4.2773725326289068e-07},
        {{{0, -1}, {-1, 0.0}, {-1, 0.0}}, 212930969.52001473, 1.5, 0, 6.0972298373222795e-06}},
       0,
       269},
      {383,
       192000,
       {{0, 2.0941866187936775e-09, 4.6726957559595663e-07, 0.00028146294265985356, -0.69356003187506265,
         -0.0032290448976939235},
        {1, 0.19801876982645236, 0, 0, -0.39849420721267526, 32681944365269.031}},
       {-1, -1, -1, 0, 0},
       {{{{1, 1}, {-1, 0.0}, {-1, 0.0}},
         4.8104308234162725e+21,
         3.0286194236510102,
         2.7656042085822916e+21,
         1.1340232028709129e-06},
        {{{1, -1}, {-1, 0.0}, {-1, 0.0}},
         7.0755200321054531e+23,
         3.3249115734968773,
         7.2464729450206412e+23,
         1.3885189101493725e-06},
        {{{1, -1}, {-1, 0.0}, {-1, 0.0}},
         4.9160251263360002e+20,
         1.8145609447866251,
         2.5179657355652265e+18,
         1.4874806121097536e-05},
        {{{1, 1}, {0, -1}, {-1, 0.0}}, 3903059945.959909, 1, 2884257439.5994611, 0.00033702324015852652},
        {{{0, -0.64640875295250477}, {-1, 0.0}, {-1, 0.0}},
         84307846237507392,
         3.3420945364579953,
         1.634826585566369e+17,
         -7.4758030708475716e-06},
        {{{1, 1}, {-1, 0.0}, {-1, 0.0}},
         6414524355762989,
         1.8172045880765724,
         14278827068340804,
         0.00020993380209867479}},
       0,
       25},
      {467,
       48000,
       {{1, 2.0898501932563437e-09, 0, 0, 0.008077741741672563, 8.4555271591104904e-05},
        {1, 1.0802999325159199e-08, 0, 0, 1.4512159593998519, -63246.936534924949},
        {1, 2.1492615543662837e-06, 0, 0, -8.7996082895830224e-06, 0},
        {1, 3.1566677260871516e-07, 0, 0, 0.016168778709746236, 0},
        {1, 6.290997039525817e-09, 0, 0, 0.50875309105477751, 16428.01344280718}},
       {-1, -1, -1, 0, 0},
       {{{{2, 1}, {4, -1}, {-1, 0.0}},
         4546139257.0019321,
         1.1558711739853345,
         78161715.243128598,
         2.0033153665813797e-05},
        {{{2, -1}, {4, 1}, {-1, 0.0}},
         8.6084177976207237e+18,
         3.5243712791446073,
         7.9482080737923758e+18,
         -1.9253425623278265e-07},
        {{{3, 1}, {1, -1}, {-1, 0.0}}, 56155079.979105547, 1, 0, -0.00043758783461593135},
        {{{4, -1}, {0, 1}, {-1, 0.0}}, 70847649.55756022, 1.7379096953533575, 0, -1.447792211928241e-07},
        {{{2, -1}, {4, 1}, {-1, 0.0}},
         1.0650206255111627e+23,
         3.5520292062239212,
         2.0192817920406677e+22,
         -2.2512225200891352e-07},
        {{{3, -1}, {-1, 0.0}, {-1, 0.0}}, 181791382414131.06, 2.8032843586876584, 0, 5.7074600660936858e-06}},
       0,
       89},
      {817,
       192000,
       {{1, 0.00014833711530244946, 0, 0, 0.30963497641550997, 1357.5826842291369},
        {1, 1.7754973876076175e-06, 0, 0, 0.10882151885062462, -18402.250408717915}},
       {-1, -1, -1, 0, 0},
       {{{{0, 1}, {-1, 0.0}, {-1, 0.0}}, 475896827781776.44, 1, 1072632300092120.2, -1.9882656474346252e-05},
        {{{0, -1}, {-1, 0.0}, {-1, 0.0}},
         1.2333861103698588e+23,
         3.9084141551101519,
         0,
         -8.1173052135770642e-07},
        {{{0, 1}, {1, -1}, {-1, 0.0}}, 1520907.2867440288, 1, 0, -9.6753465368805405e-06},
        {{{0, 0.5}, {1, -0.5}, {-1, 0.0}}, 970149833878.59119, 1.5, 0, -2.1035299489888378e-06}},
       0,
       394}};
  for (const FzScene& sc : scenes) {
    const FzRun r = run_fuzz_scene(sc, 6);
    INFO("scene " << sc.seed << ": " << r.failures << " failed steps (" << r.sweeps << " sweeps, "
                  << r.freezes << " freezes, " << r.glues << " glues, " << r.unverified
                  << " unverified), worst work " << r.min_work_failed << " of the step scale, excess "
                  << r.worst_excess << " of T4's bound");
    CHECK(r.finite);
    CHECK(r.failures > 0);
    CHECK(r.worst_excess < 1.0);
    CHECK(r.min_work_failed > -1e-10);
  }
}

/// A rigid body of `mass` pushed by `push_n` into a lossless wall from_reference(f1, 1 mm,
/// alpha) at fs, starting at the wall's surface at 0.3 m/s: one contact.
struct PushedWall {
  bdsmtest::OwnedBank<double> body;
  bdsmtest::OwnedCluster<double> oc;
  int ib = -1;
  double push = 0.0;
  double fs = 0.0;
  /// A rigid body of `mass` at x = 0 against a wall from_reference(f1 N at 1 mm, alpha,
  /// lambda), moving into it at v0, pushed into it by push_n N every step.
  PushedWall(double mass, double push_n, double f1, double alpha, double fs_hz, double lambda = 0.0,
             double v0 = 0.3)
      : body(1, 1, fs_hz),
        oc({.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 1, .terms = 1, .host_ports = 1},
           fs_hz),
        push(push_n),
        fs(fs_hz) {
    bdsm::ModeCoeffs c;
    REQUIRE(bdsm::design_rigid_body(mass, fs, c) == bdsm::Status::ok);
    body.bank.set_mode(0, c);
    body.bank.set_weight(0, 0, 1.0);
    bdsm::Cluster<double>& cl = oc.cluster;
    ib = cl.add_bank(&body.bank);
    const bdsm::Term row[1] = {{cl.bank_port(ib, 0), 1.0}};
    REQUIRE(cl.add_contact(row, bdsm::ContactLaw::from_reference(f1, 1e-3, alpha, lambda)) == 0);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    cl.set_contact_compression(0, 0.0);
    body.bank.set_state(0, 0.0, v0);
  }
  FailRun run(int steps) {
    return run_failing(oc.cluster, steps, 1.0 / fs,
                       [this](bdsm::Cluster<double>& cc, int) { cc.external_bank_effort(ib, 0, push); });
  }
};

// integration D0: a missed single-contact solve was retried once, with a fresh 6-iteration
// solve from its passive bracket end. Two kinds of step need more. A fast closure climbs
// linearly from the secant start (7-13 iterations in all; the T3 restrikes): the solve now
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

// contact D3: the scalar fallback, on a scene that fails many steps: every solve stage capped at
// 3 iterations (set_scalar_iteration_limit, a testing aid), so that about 350 of its 24 000 steps
// return the passive end of their bracket. Keeping the last iterate instead (DESIGN.md's literal
// rule) did work of -7e-5 of the step scale here and failed T4's double bound by 3e7. Physical
// scenes reach the fallback too, rarely (below).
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

// The scalar fallback without a testing aid: bodies of 0.3-5 mg bouncing on nearly linear walls of
// 1.4-7 MN at 1 mm (kappa 1e3-1e6). Random one-wall scenes rarely fail: 4 of 24 000 over
// 0.1 mg-1 kg and walls of 1 N-10 MN at 1 mm, 28 of 12 000 over 0.1 mg-10 g and 1 kN-10 MN,
// every one a body below 10 mg on a wall above 0.15 MN. At a re-onset the warm start,
// extrapolated from the last two forces, lies 15-40 times above the root, and the solve needs
// 21-24 iterations: more than the solve and both its retries give. Each such step must stay
// passive, and every counted step must miss the joint tolerance. (Here a converged scalar solve
// can also leave a joint residual above the tolerance: at kappa of 1e6 and above that tolerance
// asks for the force to about 16 ulps, and the solve stops once its Newton step is below 1e-9
// of the force; the third verification measured up to 1.5e4 times the tolerance at kappa 7.5e8,
// the force 5.4e-11 from the root; ADR-0001 5.4.)
TEST_CASE("single-contact solve failures on physical scenes: milligram bodies on meganewton walls",
          "[contact]") {
  struct Scene {
    double fs, mass, f1, alpha, lambda, v, push;
  };
  std::uint64_t failures = 0;
  for (const Scene s : {Scene{48000.0, 1.4347427893556025e-06, 7092568.2203755118, 1.0802269348203131,
                              0.068981314038527544, 2.9256922219828483, 0.027680284492722064},
                        Scene{48000.0, 1.4e-6, 7e6, 1.08, 0.07, 3.0, 0.03},
                        Scene{22050.0, 3.2243533223176624e-07, 1363927.7780567061, 1.0002307692846493,
                              0.81353789232103835, 2.5484645082235744, 0.023027587090101345},
                        Scene{48000.0, 5.4064367661386908e-06, 2701018.2860167911, 1.005845517016783,
                              0.053480831243267017, 0.20389337379440547, 0.078616431371004061},
                        Scene{48000.0, 9.6524362345473455e-07, 1467880.8856782266, 1.1138701768550172, 0.0,
                              0.25089250304753602, 0.023871303285985686},
                        Scene{44100.0, 5.0488460479134146e-07, 1487597.6857061766, 1.1456341146406768,
                              0.16970783591601532, 3.0562978159684917, 0.0022310435083564995}}) {
    PushedWall w(s.mass, s.push, s.f1, s.alpha, s.fs, s.lambda, s.v);
    const FailRun r = w.run(static_cast<int>(0.1 * s.fs));
    INFO("mass " << s.mass << " on " << s.f1 << " N at 1 mm, alpha " << s.alpha << ", " << s.fs
                 << " Hz: " << r.failures << " failed steps, " << r.missed_steps
                 << " missing the joint tolerance, excess " << r.worst_excess << ", passivity "
                 << r.min_passivity);
    CHECK(r.finite);
    CHECK(r.worst_excess < 1.0);
    CHECK(r.min_passivity > -1e-12);
    CHECK(r.audit_gap < 1e-12);
    CHECK(r.missed_steps - static_cast<long>(r.failures) == r.miscounted_steps);  // counted => missed
    CHECK(w.oc.cluster.contact_freezes() == 0);
    failures += r.failures;
  }
  CHECK(failures > 0);  // 33 on arm64 macOS
}

// ADR-0001 5.4 bounds the contact solve's law evaluations per sample: 29 for one contact (a
// 6-iteration solve, its 12-iteration continuation and its restart, with their setup, and the
// joint residual), 139 C + 16 R + 448 for C >= 2 contacts, R of them on rigid rows. The bound is
// checked on scenes that fail steps: the milligram bodies on meganewton walls above (their worst
// step takes 29), the stiff three-contact chain (285 at most), and 16 walls on one body whose
// laws overflow (k = 1e300 N/m, c = 1e304 N s/m^2, compressed 1 mm), so that every joint Newton
// step is not finite: it ends the Newton at once and the fallback follows (1497 evaluations in a
// step, against a bound of 2672). Until the third review a non-finite step ran a Gauss-Seidel
// sweep instead, counted as one evaluation, up to 16 times a step: 3396 here (contact D3). The
// counts are the same on Apple clang arm64, g++-16, clang 23 (Debug, ASan) and x86_64 without FMA.
TEST_CASE("the contact solve's law evaluations per sample stay within their bound", "[contact]") {
  // Most evaluations in one step over n steps; push(cl, k) adds step k's external efforts.
  const auto most = [](bdsm::Cluster<double>& cl, int n, const auto& push) {
    std::uint64_t worst = 0;
    for (int k = 0; k < n; ++k) {
      push(cl, k);
      const std::uint64_t before = cl.contact_law_evaluations();
      cl.step<false>();
      worst = std::max(worst, cl.contact_law_evaluations() - before);
    }
    return worst;
  };
  struct Wall {
    double fs, mass, f1, alpha, lambda, v, push;
  };
  std::uint64_t lone = 0;
  for (const Wall s : {Wall{48000.0, 1.4347427893556025e-06, 7092568.2203755118, 1.0802269348203131,
                            0.068981314038527544, 2.9256922219828483, 0.027680284492722064},
                       Wall{22050.0, 3.2243533223176624e-07, 1363927.7780567061, 1.0002307692846493,
                            0.81353789232103835, 2.5484645082235744, 0.023027587090101345},
                       Wall{48000.0, 5.4064367661386908e-06, 2701018.2860167911, 1.005845517016783,
                            0.053480831243267017, 0.20389337379440547, 0.078616431371004061},
                       Wall{48000.0, 9.6524362345473455e-07, 1467880.8856782266, 1.1138701768550172, 0.0,
                            0.25089250304753602, 0.023871303285985686},
                       Wall{44100.0, 5.0488460479134146e-07, 1487597.6857061766, 1.1456341146406768,
                            0.16970783591601532, 3.0562978159684917, 0.0022310435083564995}}) {
    PushedWall w(s.mass, s.push, s.f1, s.alpha, s.fs, s.lambda, s.v);
    lone = std::max(lone,
                    most(w.oc.cluster, static_cast<int>(0.1 * s.fs),
                         [&w](bdsm::Cluster<double>& cl, int) { cl.external_bank_effort(w.ib, 0, w.push); }));
  }
  INFO("one contact: at most " << lone << " law evaluations in a step");
  CHECK(lone <= 29);
  CHECK(lone >= 20);  // the scenes reach the retries

  Chain chain(2, 1e-6, 200.0, 0.0, 48000.0);
  const std::uint64_t chained = most(chain.oc.cluster, 4000, [](bdsm::Cluster<double>& cl, int) {
    cl.external_bank_effort(0, 0, 200.0);
    cl.external_bank_effort(1, 0, -200.0);
  });
  INFO("stiff chain, 3 contacts: at most " << chained << " in a step, " << chain.oc.cluster.newton_failures()
                                           << " failed steps");
  CHECK(chain.oc.cluster.newton_failures() > 100);
  CHECK(chained <= 139 * 3 + 448);

  constexpr int kWalls = 16;
  const double fs = 48000.0;
  bdsmtest::OwnedBank<double> body(1, 1, fs);
  bdsm::ModeCoeffs mc;
  REQUIRE(bdsm::design_rigid_body(1e-3, fs, mc) == bdsm::Status::ok);
  body.bank.set_mode(0, mc);
  body.bank.set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc({.banks = 1,
                                     .strings = 0,
                                     .ports = 1,
                                     .junctions = 0,
                                     .contacts = kWalls,
                                     .terms = kWalls,
                                     .host_ports = 1},
                                    fs);
  bdsm::Cluster<double>& cl = oc.cluster;
  const int ib = cl.add_bank(&body.bank);
  const int port = cl.bank_port(ib, 0);
  bdsm::ContactLaw overflowing;
  overflowing.k = 1e300;
  overflowing.alpha = 1.0;
  overflowing.c = 1e304;
  for (int c = 0; c < kWalls; ++c) {
    const bdsm::Term row[1] = {{port, c % 2 == 0 ? 1.0 : -1.0}};
    REQUIRE(cl.add_contact(row, overflowing) == c);
  }
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  for (int c = 0; c < kWalls; ++c) cl.set_contact_compression(c, 1e-3);
  body.bank.set_state(0, 0.0, 0.1);
  const std::uint64_t walls =
      most(cl, 4, [ib](bdsm::Cluster<double>& cc, int) { cc.external_bank_effort(ib, 0, 10.0); });
  INFO(kWalls << " overflowing walls: at most " << walls << " in a step, " << cl.newton_failures()
              << " failed steps");
  CHECK(cl.newton_failures() == 4);
  CHECK(walls <= 139 * kWalls + 448);
}

// A lone contact's step is judged as several contacts' are, by the joint residual, whose tolerance
// allows the rounding of x times Phi'. A fast release on damped felt decays toward the damping
// clamp, where Phi is a small difference and that rounding exceeds 1e-9 of the force, which the
// scalar step test asks for: there 200 iterations converge no better, the passive bracket end is
// within the joint tolerance, and these steps were counted as failures (a 10 g body thrown at
// 30 m/s on lambda 1 s/m felt: 14 in 0.1 s, every one with its joint residual met; a 1 g body 9,
// a 0.56 kg one 6). With a second contact, open, the joint path counts the same steps right. In
// the last scene (an 82 g body at 52 m/s on linear felt, lambda 0.44 s/m, at 192 kHz) the joint
// Newton's one-live branch meets such a step itself: the branch's scalar solve misses and its
// passive end meets the joint tolerance, 5 times in 0.1 s on Apple clang arm64 (piano D2). The
// branch counts them converged; returning the passive end as a failure first, as before
// 9a8c2cc, miscounts them. No toolchain of the four counts a failure here.
TEST_CASE("a lone contact's step is judged by the joint residual: fast releases on damped felt",
          "[contact]") {
  struct Scene {
    double fs, mass, f1, alpha, lambda, v;
  };
  for (const Scene s :
       {Scene{96000.0, 1e-2, 100.0, 2.5, 1.0, 30.0}, Scene{48000.0, 1e-3, 10.0, 2.5, 1.0, 30.0},
        Scene{96000.0, 0.56417311376818213, 4.8887714042716279, 2.4608652960030346, 0.62489863958296488,
              69.06375012435997},
        Scene{192000.0, 0.082151439787493188, 30.054447195419854, 1.0, 0.44217992971778031,
              52.174698043194816}}) {
    PushedWall w(s.mass, 0.0, s.f1, s.alpha, s.fs, s.lambda, s.v);
    const FailRun r = w.run(static_cast<int>(0.1 * s.fs));
    INFO("one contact: " << s.mass << " kg at " << s.fs << " Hz: " << r.failures << " failed steps, "
                         << r.missed_steps << " missing the joint tolerance");
    CHECK(r.finite);
    CHECK(r.failures == 0);
    CHECK(r.miscounted_steps == 0);
    CHECK(r.min_passivity > -1e-12);

    bdsmtest::OwnedBank<double> body(1, 1, s.fs);
    bdsmtest::OwnedCluster<double> oc(
        {.banks = 1, .strings = 0, .ports = 1, .junctions = 0, .contacts = 2, .terms = 2, .host_ports = 1},
        s.fs);
    bdsm::ModeCoeffs mc;
    REQUIRE(bdsm::design_rigid_body(s.mass, s.fs, mc) == bdsm::Status::ok);
    body.bank.set_mode(0, mc);
    body.bank.set_weight(0, 0, 1.0);
    bdsm::Cluster<double>& cl = oc.cluster;
    const int ib = cl.add_bank(&body.bank);
    const bdsm::Term wall[1] = {{cl.bank_port(ib, 0), 1.0}};
    const bdsm::Term far_wall[1] = {{0, -1.0}};
    const bdsm::ContactLaw law = bdsm::ContactLaw::from_reference(s.f1, 1e-3, s.alpha, s.lambda);
    REQUIRE(cl.add_contact(wall, law) == 0);
    REQUIRE(cl.add_contact(far_wall, law) == 1);
    REQUIRE(cl.prepare() == bdsm::Status::ok);
    cl.set_contact_compression(0, 0.0);
    cl.set_contact_compression(1, -100.0);  // never reached
    body.bank.set_state(0, 0.0, s.v);
    const FailRun r2 =
        run_failing(cl, static_cast<int>(0.1 * s.fs), 1.0 / s.fs, [](bdsm::Cluster<double>&, int) {});
    INFO("with an open second contact: " << r2.failures << " failed steps, " << r2.missed_steps
                                         << " missing the joint tolerance");
    CHECK(r2.finite);
    CHECK(r2.failures == 0);
    CHECK(r2.miscounted_steps == 0);
    CHECK(cl.contact_fallback_sweeps() + cl.contact_freezes() + cl.contact_glues() +
              cl.contact_unverified() ==
          0);
  }
}

// integration D1: StringKey::strike moves every compression with set_contact_compression,
// which kept the old contact's force history, so a restrike during contact warm-started at
// 2 F_prev - F_prev2 of the previous contact (note 82: 164.3 N against a root of 32.6 N), and the
// cold onset never applied to it. A moved contact starts a new contact.
TEST_CASE("set_contact_compression starts a new contact: the next warm start is cold", "[contact]") {
  PushedWall w(1e-5, 100.0, 1000.0, 2.5, 48000.0);  // pressed into its wall: in contact
  bdsm::Cluster<double>& cl = w.oc.cluster;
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
  bdsmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs), m(1, 1, fs);
  bdsm::ModeCoeffs c;
  REQUIRE(bdsm::design_rigid_body(0.02, fs, c) == bdsm::Status::ok);
  a.bank.set_mode(0, c);
  REQUIRE(bdsm::design_rigid_body(0.05, fs, c) == bdsm::Status::ok);
  b.bank.set_mode(0, c);
  REQUIRE(bdsm::design_rigid_body(0.03, fs, c) == bdsm::Status::ok);
  m.bank.set_mode(0, c);
  for (auto* bk : {&a.bank, &b.bank, &m.bank}) bk->set_weight(0, 0, 1.0);
  bdsmtest::OwnedCluster<double> oc(
      {.banks = 3, .strings = 0, .ports = 3, .junctions = 2, .contacts = 1, .terms = 8, .host_ports = 1}, fs);
  auto& cl = oc.cluster;
  const int ia = cl.add_bank(&a.bank), ib = cl.add_bank(&b.bank), im = cl.add_bank(&m.bank);
  const int pa = cl.bank_port(ia, 0), pb = cl.bank_port(ib, 0), bdsm_ = cl.bank_port(im, 0);
  const bdsm::Term spring_row[2] = {{pa, 1.0}, {pb, -1.0}};
  const bdsm::Term rigid_row[2] = {{pb, 1.0}, {bdsm_, -1.0}};
  const bdsm::Term contact_row[1] = {{pa, 1.0}};
  CHECK(cl.add_spring_damper(spring_row, 1e4, -0.02) == -1);
  CHECK(cl.add_spring_damper(spring_row, inf, 1.0) == -1);
  const int j = cl.add_spring_damper(spring_row, 1e4, 1.0);
  const int jr = cl.add_rigid(rigid_row);
  REQUIRE(j == 0);
  REQUIRE(jr == 1);
  CHECK(cl.add_contact(contact_row, bdsm::ContactLaw::from_reference(130.0, 0.0, 2.6, 0.1)) == -1);
  const bdsm::ContactLaw felt = bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, 0.1);
  REQUIRE(cl.add_contact(contact_row, felt) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  cl.set_contact_compression(0, -1.0);  // far away: the contact stays open

  const std::string before = cl.describe();
  for (const double damping : {-0.02, nan, inf})
    CHECK(cl.set_spring_damper(j, 1e4, damping) == bdsm::Status::invalid_argument);
  for (const double stiffness : {-1.0, nan, inf})
    CHECK(cl.set_spring_damper(j, stiffness, 1.0) == bdsm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(j, 0.0, 0.0) == bdsm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(-1, 1e4, 1.0) == bdsm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(2, 1e4, 1.0) == bdsm::Status::invalid_argument);
  CHECK(cl.set_spring_damper(jr, 1e4, 1.0) == bdsm::Status::invalid_argument);  // rigid
  CHECK(cl.describe() == before);
  CHECK(cl.prepared());
  CHECK(cl.set_spring_damper(j, 2e4, 0.5) == bdsm::Status::ok);
  CHECK_FALSE(cl.prepared());
  REQUIRE(cl.prepare() == bdsm::Status::ok);

  CHECK(cl.set_contact_law(0, bdsm::ContactLaw::from_reference(130.0, 1e-3, 2.6, -0.1)) ==
        bdsm::Status::invalid_argument);
  CHECK(cl.set_contact_law(0, bdsm::ContactLaw::from_reference(130.0, 1e-3, 0.8, 0.1)) ==
        bdsm::Status::invalid_argument);
  CHECK(cl.set_contact_law(1, felt) == bdsm::Status::invalid_argument);
  CHECK(cl.set_contact_law(-1, felt) == bdsm::Status::invalid_argument);
  CHECK(cl.contact_law(0).k == felt.k);
  CHECK(cl.contact_law(0).c == felt.c);
  const bdsm::ContactLaw harder = bdsm::ContactLaw::from_reference(400.0, 1e-3, 2.6, 0.1);
  CHECK(cl.set_contact_law(0, harder) == bdsm::Status::ok);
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
// rounding left w_2 = -9.1e-9 (arm64, where bdsm::fmadd fuses), which flipped 2 in; the re-solve gave
// z_2 = -0.65, which flipped it out; the cap of 2^C pivots ended it (48 us here; 150 ms with 12
// open contacts added).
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
    const int pivots = bdsm::lcp_least_index(n, M.data(), reg.data(), q.data(), kTol, budget, z.data(),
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
  // Without the regularization's scale the method cycles on index 2 where rounding makes it
  // (arm64, where bdsm::fmadd fuses: w_2 = -9.1e-9): the repeated basis stops it at its 7th
  // pivot (-2) instead of the budget (-1, after 2^20 pivots here). Rounded without FMA (x86-64
  // without FMA, MSVC), w_2 = +1.67e-8, and the same problem does not cycle and solves in 6
  // pivots. Either way it never runs to the budget.
  std::vector<double> z(k8), L(k8 * k8), r(k8);
  std::vector<int> basic(k8), idx(k8);
  int m = 0;
  const int unregularized = bdsm::lcp_least_index(k8, M8, nullptr, q8, kTol, 1 << 20, z.data(), basic.data(),
                                                  idx.data(), m, L.data(), r.data());
  INFO("without the regularization's scale: " << unregularized);
  CHECK((unregularized == -2 || (unregularized >= 0 && unregularized <= 8)));
  // A budget below the pivots it needs ends it with -1.
  const std::vector<double> reg8(k8, kReg);
  CHECK(bdsm::lcp_least_index(k8, M8, reg8.data(), q8, kTol, 2, z.data(), basic.data(), idx.data(), m,
                              L.data(), r.data()) == -1);
  // The repeated-basis stop on a cycle that no rounding decides (skeptic-pr-1): n = 1, M = [1],
  // q = [0.25] and a tolerance of -2 flip index 0 in (w = 0.25 < 0.5) and out again (z = -0.25 <
  // 1), all in exact arithmetic. The stop returns -2 at once on every build; without it the
  // method cycles to the budget (-1).
  const double m1[1] = {1.0};
  const double q1[1] = {0.25};
  CHECK(bdsm::lcp_least_index(1, m1, nullptr, q1, -2.0, 1 << 20, z.data(), basic.data(), idx.data(), m,
                              L.data(), r.data()) == -2);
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
        if (!bdsm::la::cholesky_factor(L.data(), static_cast<int>(mb))) continue;
        bdsm::la::cholesky_solve(L.data(), static_cast<int>(mb), rr.data());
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
    const int pivots = bdsm::lcp_least_index(n, M.data(), reg.data(), q.data(), 1e-12, 2 * n * n + 8,
                                             z.data(), basic.data(), idx.data(), m, Ls.data(), r.data());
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
  bdsmtest::OwnedBank<double> a(1, 1, fs), b(1, 1, fs);
  bdsm::ModeCoeffs mc;
  REQUIRE(bdsm::design_rigid_body(0.01, fs, mc) == bdsm::Status::ok);
  for (auto* bk : {&a.bank, &b.bank}) {
    bk->set_mode(0, mc);
    bk->set_weight(0, 0, 1.0);
  }
  using Cl = bdsm::Cluster<double>;
  const Cl::Capacity cap{
      .banks = 2, .strings = 1, .ports = 2, .junctions = 1, .contacts = 1, .terms = 4, .host_ports = 1};
  // Every topology call refuses, prepare() is not_ready, step() does nothing.
  auto refuses = [&](Cl& cl) {
    CHECK_FALSE(cl.initialized());
    CHECK(cl.add_bank(&a.bank) == -1);
    CHECK(cl.bank_port(0, 0) == -1);
    const bdsm::Term row[2] = {{0, 1.0}, {1, -1.0}};
    CHECK(cl.add_rigid(row) == -1);
    CHECK(cl.add_spring_damper(row, 1e3, 1.0) == -1);
    CHECK(cl.add_contact(row, bdsm::ContactLaw::from_reference(100.0, 1e-3, 2.0, 0.0)) == -1);
    CHECK(cl.prepare() == bdsm::Status::not_ready);
    CHECK_FALSE(cl.prepared());
    cl.step<true>();
    CHECK(cl.contacts() == 0);
    CHECK(cl.energy() == 0.0);
    CHECK(cl.newton_failures() == 0);
  };
  for (const int short_lines : {1, 4, 30}) {
    INFO(short_lines << " cache lines short");
    bdsm::HeapArena arena(Cl::required_bytes(cap) - static_cast<std::size_t>(short_lines) * bdsm::kCacheLine);
    Cl cl;
    REQUIRE(cl.init(arena, cap, fs) == bdsm::Status::out_of_memory);
    refuses(cl);
  }
  // A failed re-init of a working, prepared cluster drops its components and preparation.
  bdsm::HeapArena full(Cl::required_bytes(cap));
  Cl cl;
  REQUIRE(cl.init(full, cap, fs) == bdsm::Status::ok);
  CHECK(cl.initialized());
  REQUIRE(cl.add_bank(&a.bank) == 0);
  REQUIRE(cl.add_bank(&b.bank) == 1);
  const bdsm::Term tie[2] = {{cl.bank_port(0, 0), 1.0}, {cl.bank_port(1, 0), -1.0}};
  REQUIRE(cl.add_rigid(tie) == 0);
  REQUIRE(cl.prepare() == bdsm::Status::ok);
  bdsm::HeapArena tiny(bdsm::kCacheLine);
  REQUIRE(cl.init(tiny, cap, fs) == bdsm::Status::out_of_memory);
  refuses(cl);
  // Bad arguments are refused before the arena is touched.
  bdsm::HeapArena spare(Cl::required_bytes(cap));
  CHECK(cl.init(spare, cap, 0.0) == bdsm::Status::invalid_argument);
  CHECK(cl.init(spare, cap, std::numeric_limits<double>::infinity()) == bdsm::Status::invalid_argument);
  Cl::Capacity negative = cap;
  negative.contacts = -1;
  CHECK(cl.init(spare, negative, fs) == bdsm::Status::invalid_argument);
  CHECK(spare.used() == 0);
  refuses(cl);
  // A cluster that was never initialized has zero capacity.
  Cl fresh;
  refuses(fresh);
  // The same arena then initializes it.
  CHECK(fresh.init(spare, cap, fs) == bdsm::Status::ok);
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
        bdsm::StringKeySpec spec = bdsm::default_piano_key(note, fs);
        spec.unison = unison;
        auto arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
        auto key = std::make_unique<bdsm::StringKey<double>>();
        REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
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
    bdsm::StringKeySpec spec = bdsm::default_piano_key(rs.note, fs);
    spec.unison = 1;
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
    auto key = std::make_unique<bdsm::StringKey<double>>();
    REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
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
// on fast closures, which need 7-13 in all: note 82 with 20 strikes 1 ms apart failed 2 steps
// (93.1 N applied where the root was 32.6 N, balance 0.16), note 89 with strikes 15 samples
// apart 7, and single 50 and 100 m/s throws one each. Now a moved contact starts cold and a
// missed solve continues from its bracket. Unison 3 retries the same way when a scalar solve of
// the warm-start gate misses (note 73; note 96 at 11.025 kHz, a rate bdsmcore takes: 7 failed steps
// without) or one of its contacts is live alone in the joint solve (note 60 at 11.025 kHz: 1).
// Bursts of 3-5 strikes all within 1 ms (gaps of 4-7 samples at 22.05 kHz; 88 notes, unison 1-3,
// three MIDI patterns and 50 m/s): 467 of 10 560 runs failed at ee3eba7 (note 82, three 50 m/s
// strikes 7 samples apart: 3 failed steps, balance 0.10; note 100, five velocity-127 strikes
// 5 samples apart: 1), none now.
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
                         Throws{11025.0, 60, 3, 10, 77, 90.0}, Throws{22050.0, 82, 1, 3, 7, 50.0},
                         Throws{22050.0, 100, 1, 5, 5, 6.0}}) {
    bdsm::StringKeySpec spec = bdsm::default_piano_key(t.note, t.fs);
    spec.unison = t.unison;
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
    auto key = std::make_unique<bdsm::StringKey<double>>();
    REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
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
          bdsm::StringKeySpec spec = bdsm::default_piano_key(note, fs);
          spec.unison = unison;
          spec.hammer.felt_lambda_s_m = lambda;
          auto arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
          auto key = std::make_unique<bdsm::StringKey<double>>();
          REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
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

// A unison-3 throw at the speed cap on damped felt (lambda 1 s/m): at the onset step the gate's
// scalar solves, made one after another, leave two contacts where the damping clamps Phi to zero
// once all three forces act. There Phi' = 0, so the joint Newton sent their forces to zero and
// the line search crawled (steps of 1/16 to 1/32) until the evaluations ran out: of 76 032 throws
// (88 notes, lambda 0.1-1, 6-100 m/s, 11.025-96 kHz, unison 1-3), 8 failed one step each, all at
// lambda 1 and 100 m/s, with balance errors up to 1.4e-4. The joint step now treats such a
// contact as the scalar solve does, from the clamp boundary, and none fails. Since the line
// search cuts the step by 4 after a large rise of the merit, those throws converge without the
// clamp-boundary step too; velocity-127 restrikes of default keys at 11.025 and 16 kHz on felt of
// lambda 0.85-0.95 s/m still need it: without it each fails one step (balance 1.8e-5 and 7.1e-10)
// on arm64 clang, g++-16, clang 23 Debug and x86_64 without FMA alike, and with it each converges
// within 9 of the 16 joint evaluations on all four.
TEST_CASE("T3 at the speed cap on damped felt: the joint step from the damping clamp", "[contact][T3]") {
  struct Throw {
    double fs;
    int note;
    double lambda_s_m;
    std::vector<int> restrikes;  ///< velocity-127 strikes at these samples; none: one 100 m/s throw
  };
  for (const Throw& t : {Throw{11025.0, 90, 1.0, {}}, Throw{16000.0, 100, 1.0, {}},
                         Throw{22050.0, 105, 1.0, {}}, Throw{11025.0, 90, 0.95354607853156037, {0, 24, 56}},
                         Throw{16000.0, 88, 0.85019411510821141, {0, 38, 47}}}) {
    bdsm::StringKeySpec spec = bdsm::default_piano_key(t.note, t.fs);
    spec.unison = 3;
    spec.hammer.felt_lambda_s_m = t.lambda_s_m;
    spec.hammer.v_min_mps = 0.5;
    spec.hammer.v_max_mps = bdsm::HammerSpec::kMaxSpeedMps;
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
    auto key = std::make_unique<bdsm::StringKey<double>>();
    REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
    if (t.restrikes.empty()) REQUIRE(key->strike(bdsm::HammerSpec::kMaxSpeedMps));
    int done = 0;
    for (const int at : t.restrikes) {
      key->process<true>(nullptr, at - done);
      done = at;
      REQUIRE(key->strike_velocity(127.0));
    }
    key->process<true>(nullptr, static_cast<int>(0.03 * t.fs));
    INFO("note " << t.note << " at " << t.fs << " Hz, lambda " << t.lambda_s_m << ", " << t.restrikes.size()
                 << " strikes");
    CHECK(key->newton_failures() == 0);
    CHECK(key->max_balance_error() < 1e-9);
    CHECK(key->cluster().contact_fallback_sweeps() == 0);
  }
}

// Hammer specs the third verification found failing T3. Each must converge on every step with a
// per-step balance below 1e-9.
//  - Note 100 at 22.05 kHz, unison 1, v_max 100 on lambda = 1 s/m felt, velocity 127 at samples
//    0, 8 and 10 (piano D1): step 15, a re-contact after the hammer bounced off, needs 13
//    iterations, 7 of them in the continuation of the missed solve. With kRetryIterations = 6,
//    steps 15 and 17 failed (5384 N applied where the root is 5031 N; balance 0.043 and 0.061).
//  - A unison-3 key on heavily damped felt (piano D0: note 34, 18.1 g, 1257 N at 1 mm, alpha 2.80,
//    lambda 7.41 s/m, one velocity-127 strike), which 3e5bea5's clamp-boundary step made fail. At
//    a release (step 56) the LU's rounding left one contact at 1.5e-16 N, clamped by its damping;
//    the extension past the clamp boundary gave it a residual of 24 N, and its step, cut off at
//    zero by the projection, moved the other two forces 1% past their roots, again and again until
//    the evaluations ran out. That contact's extension has its root below zero, so its step now
//    keeps Phi' = 0, which steps to F = 0.
//  - Note 98 at 11.025 kHz, unison 3, lambda 0.532 s/m, v_max 100, velocity 127 at samples 0, 3 and
//    6 (critic D0). At step 8 the three strings meet a hammer at about 100 m/s, 9 mm per sample.
//    The gate's solves, one after another, left 4015, 3132 and 2430 N where the roots are 2783,
//    2791 and 2775 N; the first two contacts end released, the Newton's full steps raised the
//    merit 1e5- to 3e7-fold, and halving accepted t = 1/8 after 4 evaluations, three times: the
//    evaluations ran out one short. The step is now cut by 4 after such a rise.
//  - Note 27 at 22.05 kHz, unison 3, 2.5 g, 1821 N at 1 mm, alpha 1.58, lambda 6.51 s/m, MIDI
//    velocities 88, 63 and 127 at samples 0, 34 and 85 (a spec of piano D0's fuzz that passed
//    before 3e5bea5). At step 87 the gate leaves 4309, 2584 and 1561 N where every root is 2394 N,
//    and the full steps raise the merit 1e5-fold: cut by 4 only after shortened steps, the Newton
//    still halved each full step first and used up its evaluations with a residual of 1.5e-2 N
//    left.
// On Apple clang arm64, g++-16, clang 23 (Debug, ASan and UBSan) and x86_64 without FMA alike,
// all four converge on every step, with a per-step balance of at most 4.3e-15.
TEST_CASE("T3 on hammer specs at the edge of the envelope (third verification)", "[contact][T3]") {
  struct Strike {
    int at;           ///< sample
    double velocity;  ///< MIDI velocity
  };
  struct Spec {
    double fs;
    int note, unison;
    double mass_kg, felt_force_1mm_n, felt_alpha;  ///< 0: the key's own
    double lambda_s_m, v_min_mps;
    std::vector<Strike> strikes;
    int tail;  ///< samples after the last strike
  };
  const Spec specs[] = {
      {22050.0, 100, 1, 0.0, 0.0, 0.0, 1.0, 0.3, {{0, 127.0}, {8, 127.0}, {10, 127.0}}, 661},
      {22050.0,
       34,
       3,
       0.018086493510309023,
       1256.7108862504031,
       2.8021597411015238,
       7.4137164049136279,
       0.5,
       {{0, 127.0}},
       661},
      {11025.0, 98, 3, 0.0, 0.0, 0.0, 0.53232495181935691, 0.5, {{0, 127.0}, {3, 127.0}, {6, 127.0}}, 330},
      {22050.0,
       27,
       3,
       0.0025299701754181343,
       1820.7596730605869,
       1.5769194306533163,
       6.5104433067596315,
       0.3,
       {{0, 88.0}, {34, 63.0}, {85, 127.0}},
       661},
  };
  for (const Spec& s : specs) {
    bdsm::StringKeySpec spec = bdsm::default_piano_key(s.note, s.fs);
    spec.unison = s.unison;
    if (s.mass_kg > 0.0) spec.hammer.mass_kg = s.mass_kg;
    if (s.felt_force_1mm_n > 0.0) spec.hammer.felt_force_1mm_n = s.felt_force_1mm_n;
    if (s.felt_alpha > 0.0) spec.hammer.felt_alpha = s.felt_alpha;
    spec.hammer.felt_lambda_s_m = s.lambda_s_m;
    spec.hammer.v_min_mps = s.v_min_mps;
    spec.hammer.v_max_mps = bdsm::HammerSpec::kMaxSpeedMps;
    auto arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<double>::required_bytes(spec));
    auto key = std::make_unique<bdsm::StringKey<double>>();
    REQUIRE(key->init(*arena, spec) == bdsm::Status::ok);
    int done = 0;
    for (const Strike& st : s.strikes) {
      key->process<true>(nullptr, st.at - done);
      done = st.at;
      REQUIRE(key->strike_velocity(st.velocity));
    }
    key->process<true>(nullptr, s.tail);
    INFO("note " << s.note << " unison " << s.unison << " at " << s.fs << " Hz, lambda " << s.lambda_s_m);
    CHECK(key->newton_failures() == 0);
    CHECK(key->max_balance_error() < 1e-9);
  }
}
