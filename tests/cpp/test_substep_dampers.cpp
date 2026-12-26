// Physical dampers on sub-stepped keys (ADR-0002 Q3 on step A6; substep.hpp): a dashpot on an
// interior port of a sub-stepped string is an interior effort of the component, stepped by the
// fast cluster in a run and by the collapsed coupled map (A^K plus a rank-K correction through the
// K dashpot efforts) on the idle path, with the hybrid relation's x_r taken from the coupled K-step
// unit response. Checked here:
//   - the K = 1 identity: Z^(1) and the board's motion equal the host-rate damped key's (ADR-0001's
//     step with the dashpot eliminated: Z' = Z + g G_d^2);
//   - T3 with the dampers engaged, ramping and lifted in contact, at any phase, half-pedal ramps and
//     restrikes; the slow equation at the committed motion, with the dashpot's -psi_d <e_d>;
//   - agreement with the explicit fast-rate reference (SubstepGroup::set_explicit_reference);
//   - the damped decay of the K-step map against the exact damped string, with the warping
//     compensation at the sub-step (the default) and at the host step (a counterexample);
//   - the "can close within the step" bound's dashpot term, and a scene that needs it;
//   - the audit's damper subtotal against the explicit reference;
//   - the DamperDriver's commits, lifts, blocking and update_string_impedances on sub-stepped strings;
//   - one source for the step's dashpot: a change made outside the commit hook reaches neither the
//     fast side (its terms, its contact matrices, its strings' reactions) nor the tables until the
//     string's own commit, another string's commit included (the group's committed record); the
//     fast cluster's own prepare() and host update service refuse (also through
//     StringKey::contact_cluster()), so that no commit but the host's reaches it.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"

#include "eig_util.hpp"
#include "spruce_fixture.hpp"
#include "test_util.hpp"

namespace {

constexpr double kFs = 48000.0;

/// The table's damper of `note`, also where the piano has none (F#6 up), so that every key of the
/// tests carries one.
bdsm::DamperKeySpec damper_of(int note) {
  bdsm::DamperKeySpec d = bdsm::default_piano_damper(note);
  d.has_damper = true;
  return d;
}

/// The M2 key of `note` at kFs with the table's damper on every string, at the host rate (K = 0) or
/// sub-stepped.
bdsm::StringKeySpec damped_spec(int note, int unison, int K, double fs = kFs) {
  bdsm::StringKeySpec s = bdsm::default_piano_key(note, fs);
  s.unison = unison;
  s.substeps = K;
  s.damper = damper_of(note);
  return s;
}

template <class T>
struct Key {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::StringKey<T>> key;
};

template <class T>
Key<T> make_key(const bdsm::StringKeySpec& spec) {
  Key<T> k;
  k.arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<T>::required_bytes(spec));
  k.key = std::make_unique<bdsm::StringKey<T>>();
  REQUIRE(k.key->init(*k.arena, spec) == bdsm::Status::ok);
  return k;
}

double smoothstep(double x) {
  x = std::clamp(x, 0.0, 1.0);
  return x * x * (3.0 - 2.0 * x);
}

/// A scene of one key: a strike (lifting the damper at its sample, B5, or not), a release ramp of the
/// damper from a sample on (c = smoothstep(t / ramp) c_full, staged at each control tick), extra
/// lifts and restrikes, and half-pedal holds (the engagement held at a fraction for a while).
struct Scene {
  const char* name;
  int strike_at;           // -1: no strike
  double velocity;         // MIDI
  bool lift_at_strike;     // lift_now at the strike sample
  int release_at;          // the ramp's start (a host sample), -1 none
  double ramp_s;           // the ramp's length
  int length;              // host samples
  int restrike_at = -1;    // a second strike (in contact or ringing), -1 none
  int lift_again_at = -1;  // lift_now off the tick grid (an engagement change at any phase), -1 none
  double half = -1.0;      // from release_at on, hold the engagement at this fraction (half-pedal), -1 none
};

const Scene kScenes[] = {
    // A normal note: lifted at the strike, ringing, a 30 ms release ramp: the damped decay.
    {"note", 0, 127.0, true, 2400, 0.03, 4800},
    // The damper resting through the strike (no lift): the coupled runs in contact.
    {"down", 0, 127.0, false, -1, 0.03, 2400},
    // A 1 ms note: the release ramp starts while the hammer is on the strings.
    {"staccato", 0, 127.0, true, 48, 0.03, 2400},
    // A soft strike with the damper down.
    {"soft", 0, 30.0, false, -1, 0.03, 2400},
    // Lifted, a restrike inside the first contact, the damper lifted again off the tick grid after
    // a ramp started, and a half-pedal hold during the restrike's ringing.
    {"restrike", 0, 100.0, true, 30, 0.02, 3600, 20, 1337, 0.4},
};

/// One host step of a scene at sample n (its events first), the key's engagement tracked in eng.
template <class T, bool Audit>
void scene_step(bdsm::StringKey<T>& key, const Scene& sc, int n, double& eng) {
  const double fs = key.spec().fs;
  if (n == sc.strike_at || n == sc.restrike_at) {
    if (sc.lift_at_strike) {
      REQUIRE(key.damper().lift_now(0) == bdsm::Status::ok);
      eng = 0.0;
    }
    REQUIRE(key.strike_velocity(n == sc.strike_at ? sc.velocity : 0.8 * sc.velocity));
  }
  if (n == sc.lift_again_at) {
    REQUIRE(key.damper().lift_now(0) == bdsm::Status::ok);
    eng = 0.0;
  }
  if (n % bdsm::kControlPeriod == 0 && sc.release_at >= 0 && n >= sc.release_at &&
      (sc.lift_again_at < 0 || n < sc.lift_again_at || n > sc.lift_again_at + 400)) {
    double e = smoothstep((n - sc.release_at) / (sc.ramp_s * fs));
    if (sc.half >= 0.0 && n > sc.lift_again_at + 400) e = sc.half;
    if (e != eng) {
      (void)key.damper().set_engagement(0, e);
      eng = e;
    }
  }
  float out = 0.0f;
  key.template process<Audit>(&out, 1);
}

double peak_rel(const std::vector<double>& a, const std::vector<double>& b) {
  double d = 0.0;
  double p = 0.0;
  for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
    d = std::max(d, std::fabs(a[i] - b[i]));
    p = std::max(p, std::fabs(b[i]));
  }
  return p > 0.0 ? d / p : d;
}

/// The fast strings' states, energy-weighted (sqrt(k) q, sqrt(m) v per mode), in double.
template <class T>
void states_of(const bdsm::StringKey<T>& key, std::vector<double>& x) {
  x.clear();
  for (int i = 0; i < key.spec().unison; ++i)
    for (int pol = 0; pol < 2; ++pol) {
      const bdsm::ModalBank<T>& b = key.string(i, pol).bank();
      for (int n = 0; n < b.modes(); ++n) {
        x.push_back(static_cast<double>(b.position(n)) * std::sqrt(b.stiffness(n)));
        x.push_back(static_cast<double>(b.velocity(n)) * std::sqrt(b.mass(n)));
      }
    }
}

}  // namespace

// ------------------------------------------------------------------ K = 1 identity

// K = 1 is ADR-0001's step in the sub-stepped variables: with the dashpot engaged Z^(1) is the
// host-rate string's eliminated Z' = Z + g G_d^2 (a sum over the coupled unit response, computed
// another way), and the board moves as the host-rate damped key's through strikes, lifts, ramps
// and restrikes (double; the prototype measured 8.7e-14 and 2.3e-13 of the peak).
TEST_CASE("Damped sub-stepping: K = 1 is the host-rate damped key", "[substep][dampers][identity]") {
  for (int note : {43, 60, 84, 89}) {
    for (int unison : {1, 3}) {
      Key<double> a = make_key<double>(damped_spec(note, unison, 0));
      Key<double> b = make_key<double>(damped_spec(note, unison, 1));
      const bdsm::SubstepGroup<double>& g = b.key->cluster().substep_group(0);
      for (int s = 0; s < 2 * unison; ++s) {
        const double z = a.key->string(s / 2, s % 2).Z();
        INFO("note " << note << " string " << s << " Z' " << z << " Z^(1) " << g.impedance(s));
        CHECK(g.dashpot_engaged(s));
        CHECK(std::fabs(g.impedance(s) - z) <= 1e-12 * z);
      }
      for (const Scene& sc : kScenes) {
        Key<double> x = make_key<double>(damped_spec(note, unison, 0));
        Key<double> y = make_key<double>(damped_spec(note, unison, 1));
        double ex = 1.0;
        double ey = 1.0;
        std::vector<double> va;
        std::vector<double> vb;
        double zworst = 0.0;
        for (int n = 0; n < sc.length; ++n) {
          scene_step<double, false>(*x.key, sc, n, ex);
          scene_step<double, false>(*y.key, sc, n, ey);
          va.push_back(x.key->board().flow_end(0));
          vb.push_back(y.key->board().flow_end(0));
          if (n % 97 == 0) {  // Z^(1) follows each commit's Z'
            const bdsm::SubstepGroup<double>& gy = y.key->cluster().substep_group(0);
            for (int s = 0; s < 2 * unison; ++s) {
              const double z = x.key->string(s / 2, s % 2).Z();
              zworst = std::max(zworst, std::fabs(gy.impedance(s) - z) / z);
            }
          }
        }
        const double d = peak_rel(vb, va);
        INFO("note " << note << " unison " << unison << " scene " << sc.name << ": board " << d
                     << " of peak, Z " << zworst);
        CHECK(d <= 1e-12);
        CHECK(zworst <= 1e-12);
        CHECK(y.key->newton_failures() == 0);
        // A scene that moves the damper commits the group's strings (the "down" and "soft" scenes keep it).
        CHECK((y.key->cluster().substep_group(0).commits() > 0) == (sc.lift_at_strike || sc.release_at >= 0));
      }
    }
  }
}

// ------------------------------------------------------------------ T3

// The per-step power balance with the dampers engaged, ramping, lifted in contact, lifted again off
// the tick grid, held at half-pedal, and through restrikes: C2, G2, C4, C6 and F6 (the last damped key),
// sub-stepped whatever the table says, unison 1 and 3, K = 2, 4 and 8, double. The audit books the
// dashpot's dissipation on both paths (the idle map's from its K efforts, a run's as the fast
// cluster steps it, and the superposition's cross and response terms). Measured: at most 1.1e-14
// with a damper engaged or ramping (C4, unison 3, K = 2, the soft strike); 7.3e-14 at the restrike in
// contact, the damper lifted (A6's undamped path; its own matrix: 6.3e-14). The gate, 1e-11, is far
// below the A6 matrix's 1e-9.
TEST_CASE("Damped sub-stepping: T3 across engagement changes, in contact and idle",
          "[substep][dampers][T3]") {
  double worst = 0.0;
  int configs = 0;
  for (int note : {43, 60, 84, 89}) {
    for (int K : {2, 4, 8}) {
      for (int unison : {1, 3}) {
        for (const Scene& sc : kScenes) {
          Key<double> k = make_key<double>(damped_spec(note, unison, K));
          double eng = 1.0;
          double damper = 0.0;
          for (int n = 0; n < sc.length; ++n) {
            scene_step<double, true>(*k.key, sc, n, eng);
            damper += k.key->cluster().last_audit().damper_dissipated;
            CHECK(k.key->cluster().last_audit().damper_dissipated >= 0.0);
          }
          const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
          INFO("note " << note << " K " << K << " unison " << unison << " scene " << sc.name << ": balance "
                       << k.key->max_balance_error() << ", " << g.active_steps() << " active and "
                       << g.idle_steps() << " idle steps, " << g.commits() << " commits, damper dissipation "
                       << damper);
          CHECK(k.key->max_balance_error() < 1e-11);
          CHECK(k.key->newton_failures() == 0);
          CHECK(g.max_runs() <= bdsm::SubstepGroup<double>::kMaxPasses);
          CHECK(g.active_steps() > 0);
          CHECK(g.idle_steps() > 0);
          CHECK(damper > 0.0);
          worst = std::max(worst, k.key->max_balance_error());
          ++configs;
        }
      }
    }
  }
  INFO(configs << " configurations, worst balance " << worst);
  CHECK(configs == 4 * 3 * 2 * 5);
}

// Engagement changes at every phase of the contact: the commits land at control ticks, so the
// strike moves against the tick grid (0-31 samples) and the damper ramps up (a 2 ms staccato note:
// commits inside the contact, the first run after each takes the new tables) or lifts (lift_now at
// the strike's sample, then the dampers down again 1-4 ticks later, inside the contact): C4 and F6
// at K = 2 and 3, unison 3, double.
TEST_CASE("Damped sub-stepping: T3 with engagement changes at every phase of the contact",
          "[substep][dampers][T3]") {
  double worst = 0.0;
  int configs = 0;
  for (int note : {60, 89}) {
    for (int K : {2, 3}) {
      for (int phase = 0; phase < bdsm::kControlPeriod; phase += 3) {
        for (int ticks = 1; ticks <= 4; ++ticks) {
          Scene sc{"phase", phase, 127.0, ticks % 2 == 0, phase + 1, 0.002 * ticks, 800};
          Key<double> k = make_key<double>(damped_spec(note, 3, K));
          double eng = 1.0;
          for (int n = 0; n < sc.length; ++n) scene_step<double, true>(*k.key, sc, n, eng);
          const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
          INFO("note " << note << " K " << K << " strike at " << phase << ", ramp " << ticks
                       << " ticks: balance " << k.key->max_balance_error() << ", " << g.commits()
                       << " commits");
          CHECK(k.key->max_balance_error() < 1e-11);
          CHECK(k.key->newton_failures() == 0);
          CHECK(g.commits() > 0);
          worst = std::max(worst, k.key->max_balance_error());
          ++configs;
        }
      }
    }
  }
  INFO(configs << " configurations, worst balance " << worst);
  CHECK(configs == 2 * 2 * 11 * 4);
}

// The slow equation at the committed motion (test_substep's [condensation], with a damper):
//   Rbar = S delta / T + K_bb (u_b + T/2 v_b + T/4 delta) + (X_end - X_jumped) / T - sum_i psi_i <e_i>
// where sum_i psi_i <e_i> holds the dashpot's psi_d <e_d>: the run's (SubstepString::eacc, the fast
// cluster's efforts, the dashpot's included) or, idle, the K efforts of the collapsed map at the
// solved flow. The host solved with Z^(K) delta + R0^(K), whose x_r is the coupled unit response's:
// the identity holds only if the map, its efforts, kappa and the coupled response agree with it.
TEST_CASE("Damped sub-stepping: the slow equation holds at the committed motion",
          "[substep][dampers][condensation]") {
  for (int K : {1, 2, 4}) {
    for (const Scene& sc : kScenes) {
      Key<double> k = make_key<double>(damped_spec(60, 3, K));
      const bdsm::Cluster<double>& cl = k.key->cluster();
      const bdsm::SubstepGroup<double>& g = cl.substep_group(0);
      const double T = 1.0 / kFs;
      const int ns = g.strings();
      std::vector<double> x_prev(static_cast<std::size_t>(ns)), u0(static_cast<std::size_t>(ns)),
          v0(static_cast<std::size_t>(ns));
      auto beta_flow = [&](int s) {
        const bdsm::CBString<double>& str = k.key->string(s / 2, s % 2);
        return str.bank().flow_end(str.beta_port());
      };
      for (int s = 0; s < ns; ++s) x_prev[static_cast<std::size_t>(s)] = beta_flow(s);
      double worst_idle = 0.0;
      double worst_contact = 0.0;
      double scale = 0.0;
      double eng = 1.0;
      int engaged_idle = 0;
      for (int n = 0; n < sc.length; ++n) {
        for (int s = 0; s < ns; ++s) {
          u0[static_cast<std::size_t>(s)] = g.string(s).slow.u_b;
          v0[static_cast<std::size_t>(s)] = g.string(s).slow.v_b;
        }
        scene_step<double, false>(*k.key, sc, n, eng);
        for (int s = 0; s < ns; ++s) {
          const bdsm::SubstepString<double>& st = g.string(s);
          const bdsm::CBBoundary& sb = st.slow;
          const auto su = static_cast<std::size_t>(s);
          const double delta = sb.v_b - v0[su];
          const double x_end = beta_flow(s);
          const double x_jumped = x_prev[su] - st.mc2 * (st.vhat - st.vhat_prev);
          // The step's sum over sub-steps of sum_i psi_i e_i: the idle map's dashpot efforts at the
          // solved flow, or a run's, whose dashpot efforts move with the superposition by
          // (vhat - vrun) psi_d sum_j e_r,j (the contact efforts are frozen; the dashpot is linear).
          double e = (g.last_active() || st.engaged) ? st.eacc : 0.0;
          if (g.last_active() && st.engaged) {
            double er = 0.0;
            for (int j = 0; j < K; ++j) er += st.er[j];
            e += (st.vhat - st.vrun) * st.psid * er;
          }
          e /= K;
          const double rbar = sb.schur_mass * delta / T +
                              sb.k_bb * (u0[su] + 0.5 * T * v0[su] + 0.25 * T * delta) +
                              (x_end - x_jumped) / T - e;
          const double r = cl.string_reaction(st.outer);
          scale = std::max(scale, std::fabs(r));
          if (g.last_active()) {
            worst_contact = std::max(worst_contact, std::fabs(rbar - r));
          } else {
            worst_idle = std::max(worst_idle, std::fabs(rbar - r));
            engaged_idle += st.engaged ? 1 : 0;
          }
          x_prev[su] = x_end;
        }
      }
      INFO("K " << K << " scene " << sc.name << ": idle " << worst_idle << " contact " << worst_contact
                << " N of " << scale << " N; engaged idle string steps " << engaged_idle);
      CHECK(worst_idle <= 1e-12 * scale);
      CHECK(worst_contact <= 1e-12 * scale);
      CHECK(g.active_steps() > 10);
      CHECK(engaged_idle > 100);
    }
  }
}

// ------------------------------------------------------------------ the explicit reference

namespace {

struct Agreement {
  double board = 0.0;  // max_t |vb - vb_ref| / max_t |vb_ref|
  double state = 0.0;  // max_t |x - x_ref|_inf / max_t |x_ref|_inf over the energy-weighted states
  double gap = 0.0;    // max_t |d - d_ref| / max_t |d_ref| over the contacts' compressions
};

/// Key a (the collapsed coupled map: the default) against key r (the explicit fast-rate
/// reference, or another build) over a scene, in lockstep.
template <class T, class R>
Agreement lockstep(bdsm::StringKey<T>& a, bdsm::StringKey<R>& r, const Scene& sc) {
  Agreement out;
  double ea = 1.0;
  double er = 1.0;
  std::vector<double> x;
  std::vector<double> xr;
  double pb = 0.0, db = 0.0, px = 0.0, dx = 0.0, pd = 0.0, dd = 0.0;
  for (int n = 0; n < sc.length; ++n) {
    scene_step<T, false>(a, sc, n, ea);
    scene_step<R, false>(r, sc, n, er);
    for (int i = 0; i < a.spec().unison; ++i) {
      const double d = a.contact_cluster().contact_state(a.contact_id(i)).compression;
      const double dr = r.contact_cluster().contact_state(r.contact_id(i)).compression;
      pd = std::max(pd, std::fabs(dr));
      dd = std::max(dd, std::fabs(d - dr));
    }
    const double vb = a.board().flow_end(0);
    const double vr = r.board().flow_end(0);
    pb = std::max(pb, std::fabs(vr));
    db = std::max(db, std::fabs(vb - vr));
    states_of(a, x);
    states_of(r, xr);
    for (std::size_t i = 0; i < x.size(); ++i) {
      px = std::max(px, std::fabs(xr[i]));
      dx = std::max(dx, std::fabs(x[i] - xr[i]));
    }
  }
  out.board = pb > 0.0 ? db / pb : db;
  out.state = px > 0.0 ? dx / px : dx;
  out.gap = pd > 0.0 ? dd / pd : dd;
  return out;
}

}  // namespace

// The collapsed coupled map and the coupled superposition against the explicit fast-rate
// reference (SubstepGroup::set_explicit_reference: every host step K explicit sub-steps of the fast
// cluster at the committed flow, the dashpot stepped as any cluster steps one): the same equations
// in another order, so they agree to rounding (Level 1). Double: the board's velocity and the
// strings' states and the contacts' compressions within 1e-11 of their peaks (the prototype: 3.8e-13
// and 4.4e-13 for the first two). Float: the
// collapsed map in float is as close to the double reference as the reference in float is
// (within 2 times, plus 1e-7 of the peak). A felt at two points, as the keys have it, whose 2 K efforts at K
// = 8 are the most any test takes; and on single strings also at one (DamperKeySpec::two_points).
TEST_CASE("Damped sub-stepping: the collapsed coupled map agrees with explicit sub-steps",
          "[substep][dampers][reference]") {
  double worst_board = 0.0;
  double worst_state = 0.0;
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4, 8}) {
      for (const auto& [unison, two] : {std::pair{1, true}, std::pair{3, true}, std::pair{1, false}}) {
        for (const Scene& sc : kScenes) {
          bdsm::StringKeySpec spec = damped_spec(note, unison, K);
          spec.damper.two_points = two;
          Key<double> a = make_key<double>(spec);
          Key<double> r = make_key<double>(spec);
          REQUIRE(a.key->substep_group().string(0).points == (two ? 2 : 1));
          r.key->substep_group().set_explicit_reference(true);
          const Agreement ag = lockstep(*a.key, *r.key, sc);
          INFO("note " << note << " K " << K << " unison " << unison << (two ? "" : ", one point")
                       << " scene " << sc.name << ": board " << ag.board << ", states " << ag.state
                       << ", compressions " << ag.gap);
          CHECK(ag.board <= 1e-11);
          CHECK(ag.state <= 1e-11);
          CHECK(ag.gap <= 1e-11);
          CHECK(r.key->cluster().substep_group(0).idle_steps() == 0);  // the reference runs every step
          CHECK(a.key->cluster().substep_group(0).idle_steps() > 1000);
          worst_board = std::max(worst_board, ag.board);
          worst_state = std::max(worst_state, ag.state);
        }
      }
    }
  }
  INFO("double: worst board " << worst_board << ", worst states " << worst_state);
  CHECK(worst_board > 0.0);  // two orders of the same sums: not the same code
}

TEST_CASE("Damped sub-stepping: in float the collapsed map is as close to double as explicit sub-steps",
          "[substep][dampers][reference][float]") {
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4}) {
      for (const Scene& sc : {kScenes[0], kScenes[1], kScenes[2]}) {
        Key<double> ref = make_key<double>(damped_spec(note, 3, K));
        ref.key->substep_group().set_explicit_reference(true);
        Key<float> a = make_key<float>(damped_spec(note, 3, K));
        const Agreement fa = lockstep(*a.key, *ref.key, sc);
        Key<double> ref2 = make_key<double>(damped_spec(note, 3, K));
        ref2.key->substep_group().set_explicit_reference(true);
        Key<float> rf = make_key<float>(damped_spec(note, 3, K));
        rf.key->substep_group().set_explicit_reference(true);
        const Agreement fr = lockstep(*rf.key, *ref2.key, sc);
        INFO("note " << note << " K " << K << " scene " << sc.name << ": collapsed float " << fa.board
                     << " (states " << fa.state << "), explicit float " << fr.board << " (states " << fr.state
                     << ")");
        CHECK(fa.board <= 2.0 * fr.board + 1e-7);
        CHECK(fa.state <= 2.0 * fr.state + 1e-7);
      }
    }
  }
}

// ------------------------------------------------------------------ a key with every part at hand

namespace {

/// StringKey's damped key built here from the Cluster API, every part reachable (the tests below
/// set states, drive the board, change dashpots outside the commit hook): a lumped board, a rigid
/// hammer (optional) with a felt contact per unison string, the strings (hammer, pickup and damper
/// ports) at the host rate (K = 0) or sub-stepped, and a DamperDriver (one damper on every string)
/// on the host cluster's commit hook. No backcheck: a hammer that leaves the strings flies on.
/// warp_at_host: the felt's weights compensated with the host step T instead of the strings' own
/// (the sub-step's), a wrong choice the decay test measures. use_layout: the strings stored in one
/// StringLayout (consecutive segments, as a piano's may be), which a cluster may run as a string run.
/// pickup_ports: a solver port on each string's pickup port as well (pport; in no contact), so that a
/// string has two solver ports and the cluster's admittance has entries between them.
template <class T>
struct Rig {
  bdsm::StringKeySpec spec;
  bool with_hammer = true;
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> board;
  bdsm::ModalBank<T> hammer;
  std::unique_ptr<bdsm::HeapArena> sarena;  // the layout's store (use_layout)
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str[6];
  bdsm::Cluster<T> host;
  bdsm::Cluster<T> fast;
  bdsm::SubstepGroup<T> group;
  bdsm::DamperDriver<T> drv;
  int outer[6] = {-1, -1, -1, -1, -1, -1};
  int sport[6] = {-1, -1, -1, -1, -1, -1};  // the solver port on string k's hammer port (cc())
  int pport[6] = {-1, -1, -1, -1, -1, -1};  // ... on its pickup port (cc(); pickup_ports)
  int con[3] = {-1, -1, -1};
  double c_full[6] = {};
  double prev_gross = 0.0;

  explicit Rig(const bdsm::StringKeySpec& s, bool hammer_on = true, bool warp_at_host = false,
               bool use_layout = false, bool pickup_ports = false)
      : spec(s), with_hammer(hammer_on) {
    const int K = s.substeps;
    const double fs = s.fs;
    const double fsf = K > 0 ? K * fs : fs;
    const int ns = 2 * s.unison;
    int total = 0;
    for (int k = 0; k < ns; ++k)
      total += bdsm::string_mode_count(bdsm::StringKey<T>::polarized(s, k / 2, k % 2), fs);
    typename bdsm::Cluster<T>::Capacity hc;
    hc.banks = K > 0 ? 1 : 2;
    hc.strings = ns;
    const int sports = pickup_ports ? 2 * ns : ns;  // the strings' solver ports
    hc.ports = K > 0 ? 0 : 1 + sports;
    hc.junctions = 0;
    hc.contacts = K > 0 ? 0 : s.unison;
    hc.terms = K > 0 ? 0 : 3 * s.unison;
    hc.host_ports = 1;
    hc.substep_groups = K > 0 ? 1 : 0;
    typename bdsm::Cluster<T>::Capacity fc;
    fc.banks = 1;
    fc.strings = ns;
    fc.ports = 1 + sports;
    fc.junctions = 0;
    fc.contacts = s.unison;
    fc.terms = 3 * s.unison;
    fc.host_ports = 0;
    std::size_t bytes = 2 * bdsm::ModalBank<T>::required_bytes(1, 1) + bdsm::Cluster<T>::required_bytes(hc) +
                        bdsm::DamperDriver<T>::required_bytes(ns, 1) + 32 * bdsm::Arena::kAlign;
    for (int k = 0; k < ns; ++k)
      bytes += bdsm::CBString<T>::required_bytes(
          bdsm::string_mode_count(bdsm::StringKey<T>::polarized(s, k / 2, k % 2), fs), 3);
    if (K > 0)
      bytes += bdsm::Cluster<T>::required_bytes(fc) + bdsm::SubstepGroup<T>::required_bytes(total, K, total);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    bdsm::ModeCoeffs bc;
    REQUIRE(board.init(*arena, 1, 1, fs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_physical_mode(s.board.mass_kg, s.board.resistance_kg_s, s.board.stiffness_n_m, fs,
                                       bc) == bdsm::Status::ok);
    board.set_mode(0, bc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    bdsm::ModeCoeffs hmc;
    REQUIRE(hammer.init(*arena, 1, 1, fsf) == bdsm::Status::ok);
    REQUIRE(bdsm::design_rigid_body(s.hammer.mass_kg, fsf, hmc) == bdsm::Status::ok);
    hammer.set_mode(0, hmc);
    hammer.set_weight(0, 0, 1.0);
    hammer.prepare();
    const double pos[3] = {s.hammer.strike_position, s.pickup_position, s.damper.position};
    if (use_layout) {
      const typename bdsm::StringLayout<T>::Capacity lc{ns, total, 4};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == bdsm::Status::ok);
    }
    for (int k = 0; k < ns; ++k) {
      const bdsm::StringPhysics sp = bdsm::StringKey<T>::polarized(s, k / 2, k % 2);
      const int modes = bdsm::string_mode_count(sp, fs);
      if (use_layout)
        REQUIRE(str[k].init(layout, modes, 3, fsf) == bdsm::Status::ok);
      else
        REQUIRE(str[k].init(*arena, modes, 3, fsf) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(str[k], sp, std::span<const double>(pos, 3), fs) == bdsm::Status::ok);
      if (s.hammer.width_m > 0.0)
        REQUIRE(bdsm::set_span_port(str[k], sp, 0, s.hammer.strike_position, s.hammer.width_m) ==
                bdsm::Status::ok);
      c_full[k] = bdsm::damper_c_for_t60(sp, s.damper.position, s.damper.width_m, s.damper.t60_s);
      bdsm::DamperKeySpec d = s.damper;
      if (warp_at_host) d.compensate_warping = false;
      REQUIRE(bdsm::configure_damper(str[k], sp, 2, d, c_full[k]) == bdsm::Status::ok);
      if (warp_at_host) {  // the compensation's factor with the host step on the strings' bank
        bdsm::ModalBank<T>& b = str[k].bank();
        for (int n = 0; n < b.modes(); ++n) {
          const double x = 0.5 / fs * std::sqrt(b.stiffness(n) / b.mass(n));
          b.set_weight(2, n, b.weight(2, n) * std::sqrt(x * x + 1.0));
        }
        REQUIRE(str[k].prepare() == bdsm::Status::ok);
        REQUIRE(str[k].set_dashpot(c_full[k]) == bdsm::Status::ok);
      }
    }
    REQUIRE(host.init(*arena, hc, fs) == bdsm::Status::ok);
    REQUIRE(host.add_bank(&board) == 0);
    if (K > 0) {
      REQUIRE(fast.init(*arena, fc, fsf) == bdsm::Status::ok);
      REQUIRE(group.init(*arena, &fast, K, total, total) == bdsm::Status::ok);
    }
    bdsm::Cluster<T>& c = cc();
    const int ph = with_hammer ? c.bank_port(c.add_bank(&hammer), 0) : -1;
    const int gi = K > 0 ? host.add_substep_group(&group) : -1;
    const double wh = std::sqrt(s.horizontal_admittance_factor);
    const double theta = bdsm::hammer_tilt_rad(s.hammer.horizontal_fraction);
    for (int i = 0; i < s.unison; ++i) {
      int sv = -1;
      int sh = -1;
      if (K > 0) {
        sv = fast.add_string(&str[2 * i]);
        sh = fast.add_string(&str[2 * i + 1]);
        outer[2 * i] = host.add_substep_string(gi, sv, 0, 0, 1.0);
        outer[2 * i + 1] = host.add_substep_string(gi, sh, 0, 0, wh);
      } else {
        sv = outer[2 * i] = host.add_string(&str[2 * i], 0, 0, 1.0);
        sh = outer[2 * i + 1] = host.add_string(&str[2 * i + 1], 0, 0, wh);
      }
      REQUIRE(outer[2 * i] >= 0);
      REQUIRE(outer[2 * i + 1] >= 0);
      if (with_hammer) {
        sport[2 * i] = c.string_port(sv, 0);
        sport[2 * i + 1] = c.string_port(sh, 0);
      }
      if (pickup_ports) {
        pport[2 * i] = c.string_port(sv, 1);
        pport[2 * i + 1] = c.string_port(sh, 1);
        REQUIRE(pport[2 * i] >= 0);
        REQUIRE(pport[2 * i + 1] >= 0);
      }
      if (!with_hammer) continue;
      const bdsm::Term row[3] = {
          {ph, 1.0}, {sport[2 * i], -std::cos(theta)}, {sport[2 * i + 1], -std::sin(theta)}};
      con[i] = c.add_contact(row, s.hammer.felt_law());
      REQUIRE(con[i] >= 0);
    }
    REQUIRE(drv.init(*arena, host, ns, 1) == bdsm::Status::ok);
    for (int k = 0; k < ns; ++k) REQUIRE(drv.add_string(0, outer[k], &str[k], c_full[k]) == bdsm::Status::ok);
    drv.attach();
    REQUIRE(host.prepare() == bdsm::Status::ok);
    if (with_hammer)
      for (int i = 0; i < s.unison; ++i) c.set_contact_compression(con[i], -s.hammer.catch_distance_m);
  }

  [[nodiscard]] int strings() const { return 2 * spec.unison; }
  bdsm::Cluster<T>& cc() { return spec.substeps > 0 ? fast : host; }

  /// Replace the driver's commit hook with one that sets each committed string's dashpot to
  /// target[k] (string k of the rig: per-string commits the one damper cannot make).
  double target[6] = {};
  void use_targets() {
    for (int k = 0; k < strings(); ++k) target[k] = str[k].dashpot();
    host.set_string_commit_hook(&Rig::commit, this);
  }
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<Rig*>(ctx);
    for (int k = 0; k < self->strings(); ++k)
      if (self->outer[k] == s) (void)self->str[k].set_dashpot(self->target[k]);
  }

  /// StringKey::strike: the nearest string two host samples of travel above the hammer.
  void strike(double speed) {
    const double gap = 2.0 * speed / spec.fs;
    double dmax = -1e300;
    for (int i = 0; i < spec.unison; ++i) dmax = std::max(dmax, cc().contact_state(con[i]).compression);
    for (int i = 0; i < spec.unison; ++i)
      cc().set_contact_compression(con[i], cc().contact_state(con[i]).compression - dmax - gap);
    hammer.set_state(0, 0.0, speed);
  }

  /// One host step; with Audit its balance error (StringKey::process's measure).
  template <bool Audit>
  double step() {
    double e0 = 0.0;
    if constexpr (Audit) e0 = host.energy();
    host.template step<Audit>();
    if constexpr (Audit) {
      const double e1 = host.energy();
      const bdsm::ClusterAudit& au = host.last_audit();
      const double err = (e1 - e0) - (au.ext_work - au.dissipated + au.parametric_work);
      const double den =
          std::max({e0, e1, std::fabs(au.ext_work) + au.dissipated, au.gross_work, prev_gross, 1e-30});
      prev_gross = au.gross_work;
      return std::fabs(err) / den;
    }
    return 0.0;
  }

  /// Every state the step moves, for twins compared bit for bit: the strings' modes and boundaries,
  /// the board, the hammer and the contacts.
  [[nodiscard]] std::vector<double> snapshot() const {
    std::vector<double> x;
    for (int k = 0; k < strings(); ++k) {
      const bdsm::ModalBank<T>& b = str[k].bank();
      for (int n = 0; n < b.modes(); ++n) {
        x.push_back(static_cast<double>(b.position(n)));
        x.push_back(static_cast<double>(b.velocity(n)));
      }
    }
    if (spec.substeps > 0)
      for (int k = 0; k < group.strings(); ++k) {
        x.push_back(group.string(k).slow.u_b);
        x.push_back(group.string(k).slow.v_b);
      }
    x.push_back(board.position(0));
    x.push_back(board.velocity(0));
    x.push_back(hammer.position(0));
    x.push_back(hammer.velocity(0));
    return x;
  }
};

template <class T>
std::unique_ptr<Rig<T>> make_rig(const bdsm::StringKeySpec& s, bool hammer_on = true,
                                 bool warp_at_host = false, bool use_layout = false,
                                 bool pickup_ports = false) {
  return std::make_unique<Rig<T>>(s, hammer_on, warp_at_host, use_layout, pickup_ports);
}

bool same(const std::vector<double>& a, const std::vector<double>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

using Roots = std::vector<std::complex<double>>;

/// The continuous damped string M q'' + (C + c w w^T) q' + K q = 0, modal masses m (as test_dampers).
Roots continuous_roots(const std::vector<double>& m, double c, const std::vector<double>& w,
                       const std::vector<double>& cn, const std::vector<double>& kn) {
  const auto N = w.size();
  const auto n2 = 2 * N;
  std::vector<double> A(n2 * n2, 0.0);
  for (std::size_t n = 0; n < N; ++n) {
    A[n * n2 + N + n] = 1.0;
    A[(N + n) * n2 + n] = -kn[n] / m[n];
    for (std::size_t j = 0; j < N; ++j)
      A[(N + n) * n2 + N + j] = -(c * w[n] * w[j] + (n == j ? cn[n] : 0.0)) / m[n];
  }
  Roots s;
  REQUIRE(bdsmtest::eigenvalues(A, static_cast<int>(n2), s));
  return s;
}

struct Decay {
  int modes = 0;
  double t60_12 = 0.0;  // worst |T60 / T60_exact - 1| of partials 1-12
  double cents_12 = 0.0;
  double t60_all = 0.0;  // ... of every partial
  double cents_all = 0.0;
  double map_err = 0.0;  // worst |z - z_explicit|: the map's poles against K explicit sub-steps'
};

/// The damped decay of a sub-stepped string's host step: string 0 of a damped key (unison 1, no
/// hammer) on a near-rigid board, its host-step map from unit states through the group's own idle
/// path (the collapsed coupled map), its eigenvalues against the exact continuous damped string's
/// (the span weights, c_full) and against K explicit sub-steps' (the trapezoidal rule at tau on the
/// mapped modes plus the dashpot on the port's weights, z = z_tau^K). Each state is set relative to
/// the board at rest: a fast string's modes are held relative to its held flow vhat, which the
/// board's reset carries (Cluster::sync_boundaries), so a velocity v relative to the boundary at
/// rest is stored as v - c_n vhat.
Decay substep_decay(int note, int K, bool warp_at_host) {
  bdsm::StringKeySpec s = damped_spec(note, 1, K);
  s.board.mass_kg = 1.0e6;  // near-rigid: the boundary stays at rest within 1e-9 of the motion
  s.board.stiffness_n_m = 1.0e12;
  Rig<double> r(s, false, warp_at_host);
  const bdsm::StringPhysics sp = bdsm::StringKey<double>::polarized(s, 0, 0);
  const bdsm::DamperKeySpec& dk = s.damper;
  bdsm::ModalBank<double>& b = r.str[0].bank();
  const int N = b.modes();
  const auto Nu = static_cast<std::size_t>(N);
  const double T = 1.0 / kFs;
  const double tau = T / K;
  const double h = 0.5 * dk.width_m / sp.length_m;
  const bdsm::SpanSigns signs = bdsm::span_rms_signs(sp, dk.position, h);
  std::vector<double> m(Nu), w(Nu), c_exact(Nu), k_exact(Nu), c_map(Nu), k_map(Nu), w_port(Nu);
  for (std::size_t n = 0; n < Nu; ++n) {
    const int p = static_cast<int>(n) + 1;
    const bdsm::StringPartial part = bdsm::string_partial(sp, p);
    m[n] = part.mass_kg;
    w[n] = signs.of(p) * bdsm::span_rms_weight(part.wave, part.phase, dk.position, h);
    const double sig = part.decay_per_s;
    const double om = 2.0 * bdsmtest::kPi * part.freq_hz;
    c_exact[n] = 2.0 * m[n] * sig;
    k_exact[n] = m[n] * (om * om + sig * sig);
    bdsm::ModeCoeffs mc;  // the mapped mode at the sub-step rate, as the bank holds it
    REQUIRE(bdsm::design_resonant_mode(part.freq_hz, sig, m[n], K * kFs, mc) == bdsm::Status::ok);
    c_map[n] = mc.damping;
    k_map[n] = mc.stiffness;
    w_port[n] = b.weight(2, static_cast<int>(n));
  }
  const auto n2 = 2 * Nu;
  std::vector<double> A(n2 * n2);
  for (std::size_t j = 0; j < n2; ++j) {
    r.board.set_state(0, 0.0, 0.0);
    r.host.sync_boundaries();
    for (int k = 0; k < r.strings(); ++k) {
      const bdsm::SubstepString<double>& st = r.group.string(k);
      REQUIRE(st.fast == k);
      bdsm::ModalBank<double>& bk = r.str[k].bank();
      for (int n = 0; n < bk.modes(); ++n) {
        const auto nu = static_cast<std::size_t>(n);
        const double q = k == 0 && j == nu ? 1.0 : 0.0;
        const double v = k == 0 && j == Nu + nu ? 1.0 : 0.0;
        bk.set_state(n, q, bdsm::fmadd(-st.c[nu], st.vhat, v));
      }
    }
    r.host.step();
    REQUIRE(r.group.last_runs() == 0);  // the idle path
    for (std::size_t n = 0; n < Nu; ++n) {
      A[n * n2 + j] = b.position(static_cast<int>(n));
      A[(Nu + n) * n2 + j] = b.velocity(static_cast<int>(n));
    }
  }
  Roots z;
  REQUIRE(bdsmtest::eigenvalues(A, static_cast<int>(n2), z));
  Decay e;
  e.modes = N;
  for (const auto& s_tau : continuous_roots(m, r.c_full[0], w_port, c_map, k_map)) {
    const std::complex<double> zp = std::pow((1.0 + 0.5 * tau * s_tau) / (1.0 - 0.5 * tau * s_tau), K);
    double best = 1e9;
    for (const auto& zi : z) best = std::min(best, std::abs(zi - zp));
    e.map_err = std::max(e.map_err, best);
  }
  Roots s_impl;
  for (const auto& zi : z) s_impl.push_back(std::log(zi) / T);
  Roots upper;
  for (const auto& se : continuous_roots(m, r.c_full[0], w, c_exact, k_exact))
    if (se.imag() > 0.0) upper.push_back(se);
  std::sort(upper.begin(), upper.end(), [](auto a, auto c) { return a.imag() < c.imag(); });
  for (std::size_t i = 0; i < upper.size(); ++i) {
    const std::complex<double> se = upper[i];
    std::complex<double> best = s_impl[0];
    for (const auto& si : s_impl)
      if (std::abs(si - se) < std::abs(best - se)) best = si;
    const double t60 = std::fabs(se.real() / best.real() - 1.0);
    const double cents = std::fabs(bdsmtest::cents(best.imag(), se.imag()));
    e.t60_all = std::max(e.t60_all, t60);
    e.cents_all = std::max(e.cents_all, cents);
    if (i < 12) {
      e.t60_12 = std::max(e.t60_12, t60);
      e.cents_12 = std::max(e.cents_12, cents);
    }
  }
  return e;
}

}  // namespace

// ------------------------------------------------------------------ decay

// The damped decay of the collapsed coupled map (the host step of an idle damped string) against
// the exact damped string (test_dampers' [decay] measurement): the K-step map is the trapezoidal
// rule at tau = T / K, so with the warping compensation at tau (configure_damper on the fast bank:
// warp_compensate_port reads the bank's step) its errors fall as 1 / K^2 below the host rate's own
// gates there (partials 1-12 within 0.25% in T60, every partial within 3.5%, 3% on these keys, every
// pitch within a cent). Measured on the first placeholder strings, K = 2: 0.04%, 0.53%, 0.050 cent;
// K = 8: 0.0025%, 0.033%, 0.0031 cent. The map's poles are K explicit sub-steps' within 7.4e-12 (gate
// 1e-9; the trapezoidal rule's on the mapped modes plus the dashpot). The compensation taken at the
// host step T instead is wrong by tens of percent in the treble (C6 and F6 at K = 2: 40%;
// uncompensated, 27%).
TEST_CASE("Damped sub-stepping: the K-step map's damped decay against the exact damped string",
          "[substep][dampers][decay]") {
  for (int note : {43, 60, 72, 84, 89}) {
    for (int K : {2, 4, 8}) {
      const Decay e = substep_decay(note, K, false);
      const double k2 = static_cast<double>(K * K);
      INFO("note " << note << " K " << K << " (" << e.modes << " modes): T60 partials 1-12 "
                   << 100.0 * e.t60_12 << " %, all " << 100.0 * e.t60_all << " %; pitch " << e.cents_12
                   << " / " << e.cents_all << " cent; poles against explicit sub-steps " << e.map_err);
      CHECK(e.t60_12 < 0.0025 / k2);
      CHECK(e.t60_all < 0.03 / k2);
      CHECK(e.cents_all < 1.0 / k2);
      CHECK(e.map_err < 1e-9);
    }
  }
  for (int note : {84, 89}) {  // the counterexample: the compensation at the host step
    const Decay e = substep_decay(note, 2, true);
    INFO("note " << note << " K 2, compensated at T: T60 partials 1-12 " << 100.0 * e.t60_12 << " %");
    CHECK(e.t60_12 > 0.2);
  }
}

// ------------------------------------------------------------------ the "can close" bound

namespace {

/// The bound of Cluster::substep_can_close on contact c's compression rate over a step, at the
/// group's committed flows (its terms are public: the step's flow-independent part rate0, then per
/// string term the jump's, the constraint mode's and, while engaged, the dashpot's), with or
/// without the dashpot's term.
template <class T>
double rate_bound(const bdsm::SubstepGroup<T>& g, int c, bool dash_term) {
  const bdsm::SubstepContact& sc = g.run_contact(c);
  double rate = sc.rate0;
  for (int t = 0; t < sc.n_str; ++t) {
    const bdsm::SubstepString<T>& st = g.string(sc.str[t]);
    rate =
        bdsm::fmadd(sc.w_jump[t], std::fabs(st.vhat - st.vhat_prev), bdsm::fmadd(sc.c_psi[t], st.vhat, rate));
    if (dash_term && st.engaged) rate = bdsm::fmadd(sc.w_abs[t] * st.dterm, std::fabs(st.vhat), rate);
  }
  return rate;
}

}  // namespace

// The bound's dashpot term (cluster_substep.hpp): an engaged dashpot feeds the modes at most
// T c (psi_d vhat)^2 / 4 per host step, its power into them being -c fbar (fbar - psi_d vhat) <=
// c (psi_d vhat)^2 / 4. Checked on the idle path, where the collapsed map's energy change over a
// step is that of the K sub-steps (the jumped state's energy E_j to the end's E_K): E_K - E_j stays
// below T c (psi_d vhat)^2 / 4, with the board driven and the strings ringing or at rest, and reaches
// 99.7% of it. The predicate's term is that feed's, sqrt(T c / 2) |psi_d vhat| (at the host
// step T: taken at the sub-step it would be sqrt(K) smaller than the feed it bounds).
TEST_CASE("Damped sub-stepping: an engaged dashpot feeds the modes at most T c (psi_d vhat)^2 / 4",
          "[substep][dampers][predicate]") {
  int steps = 0;
  double worst = -1.0;  // the largest (E_K - E_j) / (T c (psi_d vhat)^2 / 4) seen
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4}) {
      for (int ring : {0, 1}) {
        bdsm::StringKeySpec s = damped_spec(note, 1, K);
        auto r = make_rig<double>(s, false);
        if (ring)  // the modes ringing (set directly; sync_boundaries takes them in)
          for (int k = 0; k < r->strings(); ++k)
            for (int n = 0; n < r->str[k].bank().modes(); ++n)
              r->str[k].bank().set_state(n, 1e-5 / (n + 1), 1e-2 * std::cos(n));
        r->host.sync_boundaries();
        const double T = 1.0 / kFs;
        for (int n = 0; n < 2400; ++n) {
          r->host.external_bank_effort(
              0, 0, 30.0 * std::sin(2.0 * bdsmtest::kPi * (60.0 + 400.0 * ring) * n / kFs));
          std::vector<std::vector<double>> q(6), v(6);
          for (int k = 0; k < r->strings(); ++k)
            for (int i = 0; i < r->str[k].bank().modes(); ++i) {
              q[static_cast<std::size_t>(k)].push_back(r->str[k].bank().position(i));
              v[static_cast<std::size_t>(k)].push_back(r->str[k].bank().velocity(i));
            }
          r->step<false>();
          REQUIRE(r->group.last_runs() == 0);
          for (int k = 0; k < r->group.strings(); ++k) {
            const bdsm::SubstepString<double>& st = r->group.string(k);
            const bdsm::ModalBank<double>& b = r->str[st.fast].bank();
            const double dv = st.vhat - st.vhat_prev;
            double ej = 0.0;
            for (int i = 0; i < b.modes(); ++i) {
              const auto iu = static_cast<std::size_t>(i);
              const double vj = v[static_cast<std::size_t>(st.fast)][iu] - st.c[iu] * dv;
              const double qi = q[static_cast<std::size_t>(st.fast)][iu];
              ej += 0.5 * (b.mass(i) * vj * vj + b.stiffness(i) * qi * qi);
            }
            const double feed = 0.25 * T * st.dash.c * st.psid * st.vhat * st.psid * st.vhat;
            const double gain = b.energy() - ej;
            CHECK(st.engaged);
            CHECK(gain <= feed + 1e-12 * std::max(ej, 1e-30));
            // The predicate's term (SubstepString::dterm) is this feed's, dterm |vhat| = sqrt(2 feed),
            // and with it sqrt(2 E) grows by at most dterm |vhat| over the step.
            CHECK(std::fabs(0.5 * st.dterm * st.dterm * st.vhat * st.vhat - feed) <= 1e-12 * feed);
            const double grow = std::sqrt(2.0 * b.energy()) - std::sqrt(2.0 * ej);
            CHECK(grow <= st.dterm * std::fabs(st.vhat) * (1.0 + 1e-9) + 1e-15 * std::sqrt(2.0 * ej));
            if (feed > 0.0) worst = std::max(worst, gain / feed);
            ++steps;
          }
        }
      }
    }
  }
  INFO(steps << " string steps; the largest gain over T c (psi_d vhat)^2 / 4: " << worst);
  CHECK(steps == 3 * 2 * 2 * 2400 * 2);
  CHECK(worst > 0.99);  // the feed is tight, and with it the predicate's term
}

// The bound itself, at every sub-step: in the explicit reference (every step a run, its sub-steps'
// compressions recorded) each open sub-step's mean compression rate stays below the bound of
// substep_can_close at the committed flows, with the board driven and the dampers engaged, the
// strings ringing or at rest. The bound is loose there (the modes' sqrt(2 E) term dominates): it
// holds without the dashpot's term too in these scenes, as in the prototype's 72 adversarial ones,
// but only the term makes it a bound (an engaged dashpot can drive modes at rest).
TEST_CASE("Damped sub-stepping: the can-close bound holds at every sub-step with a dashpot engaged",
          "[substep][dampers][predicate]") {
  long open_substeps = 0;
  long over = 0;
  long over_without = 0;
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4}) {
      for (double force : {1.0, 30.0}) {
        for (double fhz : {50.0, 2000.0}) {
          for (int ring : {0, 1}) {
            bdsm::StringKeySpec s = damped_spec(note, 1, K);
            auto r = make_rig<double>(s);
            r->group.set_explicit_reference(true);
            if (ring) {  // a note: lifted, struck, then the damper down
              REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
              r->strike(3.0);
              for (int n = 0; n < 1200; ++n) r->step<false>();
              (void)r->drv.set_engagement(0, 1.0);
            }
            for (int i = 0; i < s.unison; ++i) r->cc().set_contact_compression(r->con[i], -1e-3);
            r->hammer.set_state(0, r->hammer.position(0), 0.0);
            const double tau = 1.0 / (K * kFs);
            for (int n = 0; n < 2400; ++n) {
              r->host.external_bank_effort(0, 0, force * std::sin(2.0 * bdsmtest::kPi * fhz * n / kFs));
              r->step<false>();
              for (int c = 0; c < s.unison; ++c) {
                const bdsm::SubstepContact& sc = r->group.run_contact(c);
                const double with = rate_bound(r->group, c, true);
                const double without = rate_bound(r->group, c, false);
                for (int i = 0; i < K; ++i) {
                  if (sc.F[i] != 0.0) continue;
                  const double rate = (sc.d[i + 1] - sc.d[i]) / tau;
                  ++open_substeps;
                  over += rate > with + 1e-9 * std::fabs(with) + 1e-15 ? 1 : 0;
                  over_without += rate > without + 1e-9 * std::fabs(without) + 1e-15 ? 1 : 0;
                }
              }
            }
          }
        }
      }
    }
  }
  INFO(open_substeps << " open sub-steps: " << over << " above the bound, " << over_without
                     << " above it without the dashpot's term");
  CHECK(open_substeps > 100000);
  CHECK(over == 0);
}

// End to end: a hammer resting a tiny gap below damped strings at rest, the board driven at 1 or 30 N
// and 200 or 2000 Hz: the predicate runs the group whenever a contact can close, so no idle step ends
// with a closed contact (which would store the felt's potential with no work booked), and T3 holds.
TEST_CASE("Damped sub-stepping: no closure is missed with a dashpot engaged",
          "[substep][dampers][predicate]") {
  int scenes = 0;
  long active = 0;
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4}) {
      for (double gap : {1e-12, 1e-10, 1e-8}) {
        for (double force : {1.0, 30.0}) {
          for (double fhz : {200.0, 2000.0}) {
            auto r = make_rig<double>(damped_spec(note, 1, K));
            r->cc().set_contact_compression(r->con[0], -gap);
            r->hammer.set_state(0, r->hammer.position(0), 0.0);
            int missed = 0;
            double worst = 0.0;
            for (int n = 0; n < 960; ++n) {
              r->host.external_bank_effort(0, 0, force * std::sin(2.0 * bdsmtest::kPi * fhz * n / kFs));
              worst = std::max(worst, r->step<true>());
              const bool act = r->group.last_active();
              active += act ? 1 : 0;
              if (!act && r->cc().contact_state(r->con[0]).compression > 0.0) ++missed;
            }
            INFO("note " << note << " K " << K << " gap " << gap << " force " << force << " at " << fhz
                         << " Hz: " << missed << " idle steps closed, balance " << worst);
            CHECK(missed == 0);
            CHECK(worst < 1e-11);
            ++scenes;
          }
        }
      }
    }
  }
  INFO(scenes << " scenes, " << active << " active steps");
  CHECK(scenes == 72);
  CHECK(active > 0);
}

// A scene that needs the bound's dashpot term: strings at rest on a heavy free board moving at
// constant velocity toward the hammer (E = 0 and no jump: without the term the bound is the
// constraint mode's coeff psi_h vhat alone), the felt away from the hammer's span (0.2-0.87 L). The
// engaged dashpot resists the constraint motion at the felt and drives the modes at rest, which move
// the hammer point toward closure faster than the constraint mode alone: an idle step's compression
// change can exceed T times the bound without the term (by 0.05% to 0.95%). With the hammer placed between
// the two, the bound with the term finds the contact closable and the group runs; without the term
// (mutant M7) the idle step ends closed, the felt's potential stored with no work booked, which T3
// does not see (the verification measured end compressions of 2e-13 to 8e-12 m, balance 3e-16). Which
// places of the felt are such scenes hangs on the string, so the test keeps the ones it was found on
// (spruce_fixture.hpp).
TEST_CASE("Damped sub-stepping: a scene needs the can-close bound's dashpot term",
          "[substep][dampers][predicate]") {
  const double T = 1.0 / kFs;
  int scenes = 0;
  for (int note : {60, 84}) {
    for (double pos : {0.2, 0.3, 0.6, 0.7, 0.87}) {
      auto build = [note, pos] {
        bdsm::StringKeySpec s = damped_spec(note, 1, 2);
        const bdsm::StringKeySpec old = bdsmtest::old_piano_key(note, kFs);
        s.strings[0] = old.strings[0];
        s.hammer = old.hammer;
        s.damper.position = pos;
        s.board.mass_kg = 1e9;
        s.board.resistance_kg_s = 1e-9;
        s.board.stiffness_n_m = 1e-9;
        auto r = make_rig<double>(s);
        r->board.set_state(0, 0.0, -1e-3);
        r->host.sync_boundaries();
        return r;
      };
      // An idle step with the hammer far below: the true compression change, and T times the bound
      // without the term (the step's own: the flows are constant).
      auto dry = build();
      dry->cc().set_contact_compression(dry->con[0], -1e-3);
      (void)dry->step<false>();
      REQUIRE_FALSE(dry->group.last_active());
      const double dd = dry->cc().contact_state(dry->con[0]).compression + 1e-3;
      const double without = T * (1.0 + 1e-6) * std::max(rate_bound(dry->group, 0, false), 0.0);
      const double with = T * (1.0 + 1e-6) * std::max(rate_bound(dry->group, 0, true), 0.0);
      INFO("note " << note << " felt at " << pos << " L: change " << dd
                   << " m, T x the bound without the term " << without << " m, with it " << with << " m");
      CHECK(dd <= with);
      if (!(dd > without)) continue;
      ++scenes;
      auto r = build();
      r->cc().set_contact_compression(r->con[0], -0.5 * (dd + without));
      double worst = r->step<true>();
      CHECK(r->group.last_active());  // closable: the group ran
      CHECK(r->group.contact_substeps(0) > 0);
      for (int n = 0; n < 48; ++n) {
        worst = std::max(worst, r->step<true>());
        CHECK_FALSE((!r->group.last_active() && r->cc().contact_state(r->con[0]).compression > 0.0));
      }
      INFO("balance " << worst);
      CHECK(worst < 1e-11);
      CHECK(r->host.newton_failures() == 0);
    }
  }
  INFO(scenes << " scenes where the change exceeds the bound without the term");
  CHECK(scenes >= 3);  // C4 with the felt at 0.3 and 0.6 L, C6 at 0.3 L; the others stay below
}

// The audit's damper subtotal (ClusterAudit::damper_dissipated) on a sub-stepped key against the
// explicit fast-rate reference in lockstep (every step a run at the committed flow, the dashpot's
// T c fbar^2 booked as the fast cluster steps it): the idle map's tau c sum_j fbar_j^2, fbar_j =
// s_j (1 - g Y_dd) / 2, and a run's (the fast cluster's, plus the superposition's cross and response
// terms) agree with it step by step, within the lockstep's rounding.
TEST_CASE("Damped sub-stepping: the damper subtotal agrees with explicit sub-steps",
          "[substep][dampers][audit]") {
  double worst = 0.0;
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4}) {
      for (const Scene& sc : {kScenes[0], kScenes[1], kScenes[4]}) {
        Key<double> a = make_key<double>(damped_spec(note, 3, K));
        Key<double> r = make_key<double>(damped_spec(note, 3, K));
        r.key->substep_group().set_explicit_reference(true);
        double ea = 1.0;
        double er = 1.0;
        double peak = 0.0;
        double diff = 0.0;
        double diff_idle = 0.0;
        double total = 0.0;
        for (int n = 0; n < sc.length; ++n) {
          scene_step<double, true>(*a.key, sc, n, ea);
          scene_step<double, true>(*r.key, sc, n, er);
          const double da = a.key->cluster().last_audit().damper_dissipated;
          const double dr = r.key->cluster().last_audit().damper_dissipated;
          peak = std::max(peak, std::fabs(dr));
          diff = std::max(diff, std::fabs(da - dr));
          if (!a.key->cluster().substep_group(0).last_active())
            diff_idle = std::max(diff_idle, std::fabs(da - dr));
          total += dr;
        }
        INFO("note " << note << " K " << K << " scene " << sc.name << ": damper subtotal off by "
                     << diff / peak << " of the peak step's (idle steps " << diff_idle / peak << "); total "
                     << total << " J");
        CHECK(total > 0.0);
        CHECK(diff <= 1e-10 * peak);
        worst = std::max(worst, diff / peak);
      }
    }
  }
  INFO("worst " << worst);
  CHECK(worst > 0.0);
  // Runs whose solved flow moved away from the run's flow: the hammer resting 1e-10 m below the
  // strings, the board driven at 2 kHz, so that the contact is closable while it stays open and a
  // run is accepted at its first pass. The superposition then carries the dashpot's dissipation of
  // the flow's change: the cross term 2 dv tau c sum_j fbar_j rbd_j and the response's dv^2 tau c sum_j
  // rbd_j^2 (qd's dashpot part).
  double worst_moved = 0.0;
  long moved = 0;
  for (int note : {43, 60, 89}) {
    for (int K : {2, 4}) {
      auto a = make_rig<double>(damped_spec(note, 1, K));
      auto r = make_rig<double>(damped_spec(note, 1, K));
      r->group.set_explicit_reference(true);
      for (auto* x : {a.get(), r.get()}) {
        x->cc().set_contact_compression(x->con[0], -1e-10);
        x->hammer.set_state(0, x->hammer.position(0), 0.0);
      }
      double peak = 0.0;
      double diff = 0.0;
      for (int n = 0; n < 960; ++n) {
        const double f = 30.0 * std::sin(2.0 * bdsmtest::kPi * 2000.0 * n / kFs);
        a->host.external_bank_effort(0, 0, f);
        r->host.external_bank_effort(0, 0, f);
        (void)a->step<true>();
        (void)r->step<true>();
        const double da = a->host.last_audit().damper_dissipated;
        const double dr = r->host.last_audit().damper_dissipated;
        peak = std::max(peak, std::fabs(dr));
        diff = std::max(diff, std::fabs(da - dr));
        if (a->group.last_active()) {
          const bdsm::SubstepString<double>& st = a->group.string(0);
          if (std::fabs(st.vhat - st.vrun) > 1e-3 * std::fabs(st.vhat)) ++moved;
        }
      }
      INFO("note " << note << " K " << K << ", driven: damper subtotal off by " << diff / peak
                   << " of the peak step's");
      CHECK(diff <= 1e-10 * peak);
      worst_moved = std::max(worst_moved, diff / peak);
    }
  }
  INFO("worst " << worst_moved << "; " << moved << " run steps whose flow moved by more than 0.1%");
  CHECK(moved > 100);
}

// ------------------------------------------------------------------ the DamperDriver

// The DamperDriver on sub-stepped strings: its commit hook runs in the host cluster's update (a
// tick, or lift_now at a note-on sample), sets the fast string's c, and the commit takes it into
// the group: the fast cluster's view and committed record, the c-dependent tables and Z^(K) into
// the host row. After each commit every string's c is its engagement times c_full, the group's
// view follows it, and a lifted string's Z^(K) is the undamped key's, bit for bit (a damper port
// changes no mode: x_r is the per-mode formula's).
TEST_CASE("Damped sub-stepping: the DamperDriver commits through the host cluster, at ticks and at once",
          "[substep][dampers][driver]") {
  for (const int K : {1, 2, 4}) {
    auto r = make_rig<double>(damped_spec(60, 3, K));
    // The same strings without a damper port.
    auto u = make_rig<double>(damped_spec(60, 3, K));
    for (int k = 0; k < u->strings(); ++k) REQUIRE(u->str[k].set_dashpot_port(-1) == bdsm::Status::ok);
    REQUIRE(u->host.prepare() == bdsm::Status::ok);
    const bdsm::SubstepGroup<double>& gu = u->group;
    const int ns = r->strings();
    double z_engaged[6];
    for (int k = 0; k < ns; ++k) {
      CHECK(r->group.dashpot_engaged(k));
      CHECK(r->host.string_dashpot_engaged(r->outer[k]));
      z_engaged[k] = r->group.impedance(k);
      CHECK(z_engaged[k] != gu.impedance(k));
    }
    // A stage refused for a value, taken as a hook.
    CHECK(r->host.set_string_impedance(r->outer[0], 1.0) == bdsm::Status::invalid_argument);
    // The note-on lift at a sample off the tick grid: applied at once.
    for (int n = 0; n < 45; ++n) r->step<false>();
    const std::uint64_t c0 = r->group.commits();
    REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
    CHECK(r->host.last_host_update().sample == 45);
    CHECK(r->group.commits() == c0 + static_cast<std::uint64_t>(ns));
    for (int k = 0; k < ns; ++k) {
      CHECK(r->str[k].dashpot() == 0.0);
      CHECK_FALSE(r->group.dashpot_engaged(k));
      CHECK_FALSE(r->host.string_dashpot_engaged(r->outer[k]));
      CHECK(r->group.impedance(k) == gu.impedance(k));
    }
    r->strike(3.0);
    // A release ramp through the contact and after it, a frame per tick: c = e c_full at each tick.
    int ticks = 0;
    for (int n = 45; n < 2000; ++n) {
      if (n % bdsm::kControlPeriod == 0 && n >= 64) {
        const double e = smoothstep((n - 64) / (0.03 * kFs));
        (void)r->drv.set_engagement(0, e);
      }
      r->step<false>();
      if ((n + 1) % bdsm::kControlPeriod == 1 && n >= 64) {  // the tick just applied
        const double e = r->drv.engagement(0);
        for (int k = 0; k < ns; ++k) {
          CHECK(r->str[k].dashpot() == e * r->c_full[k]);
          CHECK(r->group.dashpot_engaged(k) == (e > 0.0));
        }
        ++ticks;
      }
    }
    CHECK(ticks > 50);
    for (int k = 0; k < ns; ++k) CHECK(r->group.impedance(k) == z_engaged[k]);  // back at c_full
    CHECK(r->drv.failed_commits() == 0);
    CHECK(r->drv.blocked_strings() == 0);
    CHECK(r->host.newton_failures() == 0);
  }
}

// A string that cannot take its c is blocked, as on a host-rate string (DamperDriver::takes_c reads
// the fast string): its dashpot port removed after add_string, or its bank no longer prepared. No
// host update is spent on it at the ticks; once it can take its c again (prepare()), the next frame
// stages it. Meanwhile the group steps its committed record (the port it had at prepare()).
TEST_CASE("Damped sub-stepping: the driver blocks a sub-stepped string that cannot take its c",
          "[substep][dampers][driver]") {
  auto r = make_rig<double>(damped_spec(60, 1, 2));
  REQUIRE(r->str[1].set_dashpot_port(-1) == bdsm::Status::ok);  // removed after add_string
  int updates = 0;
  for (int n = 0; n < 40 * bdsm::kControlPeriod; ++n) {
    if (n % bdsm::kControlPeriod == 0)
      (void)r->drv.set_engagement(0, 0.5 + 0.25 * ((n / bdsm::kControlPeriod) % 2));
    const std::int64_t before = r->host.last_host_update().sample;
    r->step<false>();
    updates += r->host.last_host_update().sample != before ? 1 : 0;
  }
  CHECK(r->drv.blocked(r->outer[1]));
  CHECK_FALSE(r->drv.blocked(r->outer[0]));
  CHECK(r->drv.blocked_strings() == 1);
  CHECK(updates == 40);                // string 0's change at each tick, string 1's never
  CHECK(r->group.dashpot_engaged(1));  // its committed record, until prepare()
  CHECK(r->str[0].dashpot() == r->drv.engagement(0) * r->c_full[0]);
  // The port back and the cluster prepared (its c is 0 now): the next change of the frame stages
  // it (the driver compares frames with the c it last applied: DamperDriver's open item).
  REQUIRE(r->str[1].set_dashpot_port(2) == bdsm::Status::ok);
  REQUIRE(r->host.prepare() == bdsm::Status::ok);
  CHECK_FALSE(r->group.dashpot_engaged(1));
  REQUIRE(r->drv.engagement(0) == 0.75);
  (void)r->drv.set_engagement(0, 0.5);
  for (int n = 0; n < bdsm::kControlPeriod; ++n) r->step<false>();
  CHECK_FALSE(r->drv.blocked(r->outer[1]));
  CHECK(r->str[1].dashpot() == 0.5 * r->c_full[1]);
  CHECK(r->group.dashpot_engaged(1));
  CHECK(r->drv.failed_commits() == 0);
}

// ------------------------------------------------------------------ one source for the step's dashpot

namespace {

/// Twins x and y over 600 steps of a struck, damped, sub-stepped key (C4, K = 2, unison 3: runs in
/// contact, then idle). At step 100 x changes string 1's dashpot outside the commit hook (the
/// change), y does not; both commit the same c for every string at step 200 (the driver's frame,
/// committed at the tick of step 224). Returns the steps at which x and y differ.
template <class T, class Change>
int twins(bool lifted_at_strike, double frame, Change change) {
  auto x = make_rig<T>(damped_spec(60, 3, 2));
  auto y = make_rig<T>(damped_spec(60, 3, 2));
  int differ = 0;
  for (int n = 0; n < 600; ++n) {
    if (n == 90) {
      for (auto* r : {x.get(), y.get()}) {
        if (lifted_at_strike) REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
        r->strike(4.0);
      }
    }
    if (n == 100) change(*x);
    if (n == 200)
      for (auto* r : {x.get(), y.get()}) (void)r->drv.set_engagement(0, frame);
    x->template step<false>();
    y->template step<false>();
    differ += same(x->snapshot(), y->snapshot()) ? 0 : 1;
  }
  CHECK(x->group.active_steps() > 20);
  CHECK(x->group.idle_steps() > 400);
  return differ;
}

/// Every field of a step's audit, for twins compared bit for bit.
std::vector<double> audit_of(const bdsm::ClusterAudit& a) {
  return {a.dissipated,
          a.ext_work,
          a.constraint_work,
          a.contact_dissipated,
          a.contact_actual_dissipated,
          a.contact_actual_dissipated_min,
          a.gross_work,
          a.prediction_error,
          a.high_band_dissipated,
          a.damper_dissipated,
          a.parametric_work};
}

struct TwinRun {
  int differ = 0;        // steps at which the twins' states or audits differ
  double balance = 0.0;  // x's worst T3 balance
};

/// Twins x and y over 600 audited steps of a struck, damped, sub-stepped key (unison 3, the strike
/// at step 90; lifted at the strike's sample or not). At step change_at x changes a dashpot outside
/// the commit hook (the change), y does not; at step commit_at both commit string 2 alone through
/// the host update service (stage_string_update, apply_host_updates: the driver's hook gives it the
/// c it already has). Returns the steps at which x and y differ, in their states or their audits,
/// and x's worst balance. use_layout: the strings in a StringLayout (Rig).
template <class T, class Change>
TwinRun twins_other_commit(int note, int K, bool lifted_at_strike, int change_at, int commit_at,
                           Change change, bool use_layout = false) {
  auto x = make_rig<T>(damped_spec(note, 3, K), true, false, use_layout);
  auto y = make_rig<T>(damped_spec(note, 3, K), true, false, use_layout);
  TwinRun out;
  for (int n = 0; n < 600; ++n) {
    if (n == 90) {
      for (auto* r : {x.get(), y.get()}) {
        if (lifted_at_strike) REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
        r->strike(4.0);
      }
    }
    if (n == change_at) change(*x);
    if (n == commit_at) {
      for (auto* r : {x.get(), y.get()}) {
        const double c = r->str[2].dashpot();
        REQUIRE(r->host.stage_string_update(r->outer[2]) == bdsm::Status::ok);
        REQUIRE(r->host.apply_host_updates() == bdsm::Status::ok);
        CHECK(r->host.last_host_update().strings == 1);
        CHECK(r->str[2].dashpot() == c);
      }
    }
    out.balance = std::max(out.balance, x->template step<true>());
    (void)y->template step<true>();
    const bool alike = same(x->snapshot(), y->snapshot()) &&
                       same(audit_of(x->host.last_audit()), audit_of(y->host.last_audit()));
    out.differ += alike ? 0 : 1;
  }
  CHECK(x->group.active_steps() > 20);
  CHECK(x->group.commits() == y->group.commits());
  return out;
}

}  // namespace

// A sub-stepped string's dashpot reaches the step only at the string's commit (or prepare()): the
// fast cluster runs its terms on the group's committed record, and the group's tables follow the
// same commits. A c set outside the commit hook (CBString::set_dashpot on the fast string, the
// misuse its doc warns of) changes neither the runs nor the idle map until then, bit for bit as a
// twin that never set it: an engagement, a lift, or a change of c while engaged (where the runs
// would otherwise step the new c against tables of the old one).
TEST_CASE("Damped sub-stepping: a dashpot changed outside the hook reaches the step at its commit",
          "[substep][dampers][one-source]") {
  // Lifted at the strike, engaged outside the hook during the contact; both engage by the frame.
  CHECK(twins<double>(true, 1.0, [](Rig<double>& r) {
          REQUIRE(r.str[1].set_dashpot(r.c_full[1]) == bdsm::Status::ok);
        }) == 0);
  CHECK(twins<float>(true, 1.0, [](Rig<float>& r) {
          REQUIRE(r.str[1].set_dashpot(r.c_full[1]) == bdsm::Status::ok);
        }) == 0);
  // Engaged through the strike, lifted outside the hook; both lift by the frame.
  CHECK(twins<double>(false, 0.0,
                      [](Rig<double>& r) { REQUIRE(r.str[1].set_dashpot(0.0) == bdsm::Status::ok); }) == 0);
  CHECK(twins<float>(false, 0.0,
                     [](Rig<float>& r) { REQUIRE(r.str[1].set_dashpot(0.0) == bdsm::Status::ok); }) == 0);
  // Engaged, changed to half outside the hook; the frame commits half for every string.
  CHECK(twins<double>(false, 0.5, [](Rig<double>& r) {
          REQUIRE(r.str[1].set_dashpot(0.5 * r.c_full[1]) == bdsm::Status::ok);
        }) == 0);
  CHECK(twins<float>(false, 0.5, [](Rig<float>& r) {
          REQUIRE(r.str[1].set_dashpot(0.5 * r.c_full[1]) == bdsm::Status::ok);
        }) == 0);
  // Moved outside prepare() (onto the pickup port, c reset to 0): the committed record keeps its
  // port and c until prepare(); the frame (1.0, no change) commits nothing.
  CHECK(twins<double>(false, 1.0, [](Rig<double>& r) {
          REQUIRE(r.str[1].set_dashpot_port(1) == bdsm::Status::ok);
        }) == 0);
}

// The commit of a value (update_string_impedances, A2's compatible form for strings whose constants
// changed) takes a sub-stepped string's dashpot as it then is, without running the hook: a c set
// outside the hook and committed that way runs as its twin's committed through the hook, bit for
// bit, from the commit on (string 1 alone: rigs with per-string targets).
TEST_CASE("Damped sub-stepping: a value commit takes a dashpot changed outside the hook",
          "[substep][dampers][one-source]") {
  for (const double c_scale : {0.5, 0.0}) {
    auto x = make_rig<double>(damped_spec(60, 3, 2));
    auto y = make_rig<double>(damped_spec(60, 3, 2));
    x->use_targets();
    y->use_targets();
    int differ = 0;
    for (int n = 0; n < 600; ++n) {
      if (n == 90) {
        x->strike(4.0);
        y->strike(4.0);
      }
      if (n == 100) {
        REQUIRE(x->str[1].set_dashpot(c_scale * x->c_full[1]) == bdsm::Status::ok);
        const int list[1] = {x->outer[1]};
        REQUIRE(x->host.update_string_impedances(list) == bdsm::Status::ok);
        CHECK(x->host.last_host_update().strings == 1);
        y->target[1] = c_scale * y->c_full[1];
        REQUIRE(y->host.stage_string_update(y->outer[1]) == bdsm::Status::ok);
        REQUIRE(y->host.apply_host_updates() == bdsm::Status::ok);
        CHECK(x->group.dashpot_engaged(1) == (c_scale > 0.0));
      }
      x->step<false>();
      y->step<false>();
      differ += same(x->snapshot(), y->snapshot()) ? 0 : 1;
    }
    INFO("c " << c_scale << " c_full: " << differ << " steps differ");
    CHECK(differ == 0);
    CHECK(x->str[1].dashpot() == c_scale * x->c_full[1]);
  }
}

// Another string's commit rebuilds its group's fast contact matrices (the strings' Y' at the hammer
// ports); a dashpot changed outside the hook must not reach them that way either. On a group's fast
// cluster every term that depends on a string's dashpot reads the group's committed record: the
// free terms, the effort and the audit (its DashSlot), the interior admittance Y' of the contact
// matrices and of a contact entry evaluated on demand (Yc), and G' of the fast string's reaction
// (which the audit's gross work reads). Twins over 600 audited steps: x changes string 0's c outside
// the hook, then both commit string 2 alone (its c unchanged); in contact (steps 93 and 95, the
// strike at 90) or before the strike (steps 60 and 70, the rebuilt matrices met at the contact).
// x's states and audits are y's bit for bit, and T3 holds. Before the fast cluster read the
// committed record there, x's contact ran the string's new Y' against the dashpot terms of its old
// c: 705 of 800 steps differed and T3 reached 1e-5 (C4 K = 2: 9.1e-6; G2 K = 2: 1.07e-5).
TEST_CASE("Damped sub-stepping: another string's commit does not take a dashpot changed outside the hook",
          "[substep][dampers][one-source]") {
  auto halve = [](auto& r) { REQUIRE(r.str[0].set_dashpot(0.5 * r.c_full[0]) == bdsm::Status::ok); };
  double worst = 0.0;
  for (int note : {43, 60, 84}) {
    for (int K : {2, 4}) {
      for (const int at : {93, 60}) {
        const TwinRun r = twins_other_commit<double>(note, K, false, at, at == 93 ? 95 : 70, halve);
        INFO("note " << note << " K " << K << ", the change at " << at << ": " << r.differ
                     << " steps differ, balance " << r.balance);
        CHECK(r.differ == 0);
        CHECK(r.balance < 1e-11);
        worst = std::max(worst, r.balance);
      }
    }
  }
  INFO("worst balance " << worst);
  CHECK(worst < 1e-11);
  // Lifted outside the hook, and engaged outside it after a lift at the strike (C4, K = 2).
  const TwinRun lift = twins_other_commit<double>(
      60, 2, false, 93, 95, [](Rig<double>& r) { REQUIRE(r.str[0].set_dashpot(0.0) == bdsm::Status::ok); });
  CHECK(lift.differ == 0);
  CHECK(lift.balance < 1e-11);
  const TwinRun engage = twins_other_commit<double>(60, 2, true, 93, 95, [](Rig<double>& r) {
    REQUIRE(r.str[0].set_dashpot(r.c_full[0]) == bdsm::Status::ok);
  });
  CHECK(engage.differ == 0);
  CHECK(engage.balance < 1e-11);
  // Float: bit for bit as well.
  CHECK(twins_other_commit<float>(60, 2, false, 93, 95, halve).differ == 0);
}

// The driver's blocked string in contact: string 0's port removed after add_string (blocked: the
// group runs the record it committed at prepare() on), frames alternating 0.5 and 0.75 commit the
// other five strings at every tick, each commit rebuilding the fast contact matrices, and a strike
// inside the window. The matrices take string 0's committed dashpot, as its terms do, so T3 holds
// in contact (before: 1.9e-5 at K = 2). C4, unison 3, K = 2 and 4.
TEST_CASE("Damped sub-stepping: a blocked string's committed dashpot holds in contact",
          "[substep][dampers][driver][one-source]") {
  for (int K : {2, 4}) {
    auto r = make_rig<double>(damped_spec(60, 3, K));
    REQUIRE(r->str[0].set_dashpot_port(-1) == bdsm::Status::ok);  // removed after add_string
    double worst = 0.0;
    for (int n = 0; n < 1200; ++n) {
      if (n % bdsm::kControlPeriod == 0)
        (void)r->drv.set_engagement(0, 0.5 + 0.25 * ((n / bdsm::kControlPeriod) % 2));
      if (n == 300) r->strike(4.0);
      worst = std::max(worst, r->step<true>());
    }
    INFO("K " << K << ": balance " << worst << ", " << r->group.active_steps() << " active steps, "
              << r->group.commits() << " commits");
    CHECK(r->drv.blocked(r->outer[0]));
    CHECK(r->drv.blocked_strings() == 1);
    CHECK(r->group.dashpot_engaged(0));  // its committed record, until prepare()
    CHECK(r->group.active_steps() > 20);
    CHECK(r->group.commits() > 100);
    CHECK(worst < 1e-11);
    CHECK(r->host.newton_failures() == 0);
  }
}

// A port moved outside prepare() and then engaged and committed there: the group's dashpot stays
// lifted until prepare() (the committed record keeps the port of prepare()), and so do the fast
// contact matrices and the fast string's reaction. x moves string 1's dashpot onto the pickup port
// and commits an engaged c there in contact; y commits c = 0 on the original port. Both run string
// 1 lifted, bit for bit in their states and audits, and T3 holds. (Before the fast cluster read the
// committed record, the rebuilt matrices took the moved dashpot's Y': PROGRESS's former open item.)
TEST_CASE("Damped sub-stepping: a dashpot moved outside prepare() and engaged runs lifted until prepare()",
          "[substep][dampers][one-source]") {
  auto x = make_rig<double>(damped_spec(60, 3, 2));
  auto y = make_rig<double>(damped_spec(60, 3, 2));
  x->use_targets();
  y->use_targets();
  int differ = 0;
  double worst = 0.0;
  for (int n = 0; n < 600; ++n) {
    if (n == 90) {
      x->strike(4.0);
      y->strike(4.0);
    }
    if (n == 93) {
      REQUIRE(x->str[1].set_dashpot_port(1) == bdsm::Status::ok);
      x->target[1] = 0.5 * x->c_full[1];  // its commit engages it on the moved port
      y->target[1] = 0.0;
      for (auto* r : {x.get(), y.get()}) {
        REQUIRE(r->host.stage_string_update(r->outer[1]) == bdsm::Status::ok);
        REQUIRE(r->host.apply_host_updates() == bdsm::Status::ok);
      }
      CHECK(x->str[1].dashpot_engaged());
      CHECK_FALSE(x->group.dashpot_engaged(1));
      CHECK_FALSE(y->group.dashpot_engaged(1));
    }
    worst = std::max(worst, x->step<true>());
    (void)y->step<true>();
    const bool alike = same(x->snapshot(), y->snapshot()) &&
                       same(audit_of(x->host.last_audit()), audit_of(y->host.last_audit()));
    differ += alike ? 0 : 1;
  }
  INFO(differ << " steps differ, balance " << worst);
  CHECK(differ == 0);
  CHECK(worst < 1e-11);
  CHECK(x->group.active_steps() > 20);
}

// The committed view's values: the fast cluster's admittance entries (Yc: with a solver port on each
// string's pickup port as well, the driving points at the hammer and pickup ports and the entry
// between them, Y0_ij - g Y0_di Y0_dj) and the fast strings' G' rows (their reactions') equal the
// strings' own, bit for bit, while every change of c goes through the hook: after prepare(), a lift
// and every commit of a ramp back (K = 1 and 2). A c set outside the hook leaves them on the committed
// record, also across another string's commit, until the string's own commit (here a value commit:
// update_string_impedances), which takes the string's.
TEST_CASE("Damped sub-stepping: the fast cluster's admittance and G' follow the committed record",
          "[substep][dampers][one-source]") {
  for (const int K : {1, 2}) {
    auto r = make_rig<double>(damped_spec(60, 3, K), true, false, false, true);
    int checked = 0;
    auto own = [&r, &checked](const char* when) {
      for (int k = 0; k < r->strings(); ++k) {
        INFO(when << ", string " << k);
        CHECK(r->fast.effective_admittance(r->sport[k], r->sport[k]) == r->str[k].Y(0, 0));
        CHECK(r->fast.effective_admittance(r->sport[k], r->pport[k]) == r->str[k].Y(0, 1));
        CHECK(r->fast.effective_admittance(r->pport[k], r->sport[k]) == r->str[k].Y(0, 1));
        CHECK(r->fast.effective_admittance(r->pport[k], r->pport[k]) == r->str[k].Y(1, 1));
        for (int t = 0; t < 3; ++t) CHECK(r->group.string(k).G[t] == r->str[k].G(t));
        ++checked;
      }
    };
    own("prepare()");
    REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
    own("lifted");
    for (int n = 0; n < 640; ++n) {
      if (n % bdsm::kControlPeriod == 0) (void)r->drv.set_engagement(0, smoothstep(n / 480.0));
      r->step<false>();
      if (n % bdsm::kControlPeriod == 0) own("a commit of the ramp");
    }
    REQUIRE(r->drv.engagement(0) == 1.0);
    CHECK(checked == 6 * (2 + 20));
    // Outside the hook: string 0 at half.
    const double y0 = r->str[0].Y(0, 0);
    const double y01 = r->str[0].Y(0, 1);
    double g0[3];
    for (int t = 0; t < 3; ++t) g0[t] = r->str[0].G(t);
    REQUIRE(r->str[0].set_dashpot(0.5 * r->c_full[0]) == bdsm::Status::ok);
    CHECK(r->str[0].Y(0, 0) != y0);
    CHECK(r->str[0].Y(0, 1) != y01);
    CHECK(r->fast.effective_admittance(r->sport[0], r->sport[0]) == y0);
    CHECK(r->fast.effective_admittance(r->sport[0], r->pport[0]) == y01);
    for (int t = 0; t < 3; ++t) CHECK(r->group.string(0).G[t] == g0[t]);
    REQUIRE(r->host.stage_string_update(r->outer[2]) == bdsm::Status::ok);  // another string's commit
    REQUIRE(r->host.apply_host_updates() == bdsm::Status::ok);
    CHECK(r->fast.effective_admittance(r->sport[0], r->sport[0]) == y0);
    CHECK(r->fast.effective_admittance(r->sport[0], r->pport[0]) == y01);
    for (int t = 0; t < 3; ++t) CHECK(r->group.string(0).G[t] == g0[t]);
    for (int n = 0; n < 64; ++n) r->step<false>();
    CHECK(r->fast.effective_admittance(r->sport[0], r->sport[0]) == y0);
    CHECK(r->fast.effective_admittance(r->sport[0], r->pport[0]) == y01);
    const int list[1] = {r->outer[0]};
    REQUIRE(r->host.update_string_impedances(list) == bdsm::Status::ok);  // its own commit
    own("string 0's value commit");
    CHECK(r->fast.effective_admittance(r->sport[0], r->sport[0]) != y0);
    CHECK(r->fast.effective_admittance(r->sport[0], r->pport[0]) != y01);
  }
}

// Fast strings stored in one StringLayout (consecutive segments with one port count: a cluster of
// them would form a string run, whose kernels read each string's own dashpot record): the fast
// cluster forms no run, its strings take the per-bank path on the group's committed records, and
// one source holds as above (the twins with a change outside the hook and another string's commit,
// bit for bit, T3 within 1e-11).
TEST_CASE("Damped sub-stepping: one source holds for fast strings in a StringLayout",
          "[substep][dampers][one-source]") {
  auto r = make_rig<double>(damped_spec(60, 3, 2), true, false, true);
  for (int k = 0; k < r->strings(); ++k) {
    CHECK(r->layout.holds(r->str[k]));
    CHECK(r->str[k].layout_segment() == k);
    CHECK(r->fast.string_run(k) == -1);
  }
  CHECK(r->fast.string_runs() == 0);
  const TwinRun t = twins_other_commit<double>(
      60, 2, false, 93, 95,
      [](Rig<double>& x) { REQUIRE(x.str[0].set_dashpot(0.5 * x.c_full[0]) == bdsm::Status::ok); }, true);
  INFO(t.differ << " steps differ, balance " << t.balance);
  CHECK(t.differ == 0);
  CHECK(t.balance < 1e-11);
}

// A group's fast cluster is its host's (Cluster::add_substep_group): the host's prepare() prepares it
// and the host's update service commits its strings. Its own prepare() and update service refuse
// (invalid_argument, changing nothing). Before, they ran the per-string path, which points a damped
// fast string's step back at the string's own dashpot record (sync_dashpot; prepare() also resets its
// G row to the string's own), while the group's audit, idle map and tables keep reading the committed
// record, which the fast cluster then no longer writes. Twins over 600 audited steps (the strike at
// 90): at step 93, in contact, x calls each entry point on its fast cluster (c unchanged, or string
// 0's c halved outside the hook first); at step 95 both commit string 2 through the host. Each call is
// refused, the fast cluster stays prepared, x's states and audits are y's bit for bit, and T3 holds.
TEST_CASE("Damped sub-stepping: a group's fast cluster refuses its own prepare() and host updates",
          "[substep][dampers][one-source]") {
  auto refused = [](bool halve) {
    return [halve](auto& r) {
      if (halve) REQUIRE(r.str[0].set_dashpot(0.5 * r.c_full[0]) == bdsm::Status::ok);
      const int f0 = r.group.string(0).fast;
      const int list[2] = {f0, r.group.string(1).fast};
      CHECK(r.fast.update_string_impedances(list) == bdsm::Status::invalid_argument);
      CHECK(r.fast.update_string_impedances({}) == bdsm::Status::invalid_argument);  // whatever the list
      CHECK(r.fast.set_string_impedance(f0, r.str[0].Z()) == bdsm::Status::invalid_argument);
      CHECK(r.fast.stage_string_update(f0) == bdsm::Status::invalid_argument);
      CHECK(r.fast.staged_strings() == 0);
      CHECK(r.fast.apply_host_updates() == bdsm::Status::ok);  // nothing staged: no commit
      CHECK(r.fast.prepare() == bdsm::Status::invalid_argument);
      CHECK(r.fast.prepared());
    };
  };
  double worst = 0.0;
  for (const int note : {43, 60}) {
    for (const int K : {2, 4}) {
      for (const bool halve : {false, true}) {
        const TwinRun t = twins_other_commit<double>(note, K, false, 93, 95, refused(halve));
        INFO("note " << note << " K " << K << (halve ? ", c halved outside the hook: " : ": ") << t.differ
                     << " steps differ, balance " << t.balance);
        CHECK(t.differ == 0);
        CHECK(t.balance < 1e-11);
        worst = std::max(worst, t.balance);
      }
    }
  }
  INFO("worst balance " << worst);
  CHECK(worst < 1e-11);
  CHECK(twins_other_commit<float>(60, 2, false, 93, 95, refused(true)).differ == 0);
  // The host's prepare() prepares the fast cluster again, which then refuses its own again.
  auto r = make_rig<double>(damped_spec(60, 3, 2));
  for (int n = 0; n < 100; ++n) r->step<false>();
  REQUIRE(r->host.prepare() == bdsm::Status::ok);
  CHECK(r->fast.prepared());
  CHECK(r->fast.prepare() == bdsm::Status::invalid_argument);
  CHECK(r->fast.prepared());
}

// The same through the public API: a sub-stepped StringKey's contact_cluster() is its fast cluster.
// Damped and undamped (C4, K = 2, unison 3; the strike at 90, the calls at 93, in contact): each call
// is refused, the key's states, output and audits are a twin key's bit for bit, and T3 holds. At the
// host rate contact_cluster() is the key's own cluster, which takes a value commit.
TEST_CASE("Damped sub-stepping: StringKey's contact_cluster() refuses its own prepare() and host updates",
          "[substep][dampers][one-source]") {
  auto snapshot = [](const bdsm::StringKey<double>& k, float out) {
    std::vector<double> x;
    for (int i = 0; i < k.spec().unison; ++i)
      for (int p = 0; p < 2; ++p) {
        const bdsm::ModalBank<double>& b = k.string(i, p).bank();
        for (int n = 0; n < b.modes(); ++n) {
          x.push_back(b.position(n));
          x.push_back(b.velocity(n));
        }
      }
    x.push_back(k.board().position(0));
    x.push_back(k.board().velocity(0));
    x.push_back(k.hammer().position(0));
    x.push_back(k.hammer().velocity(0));
    x.push_back(static_cast<double>(out));
    for (const double a : audit_of(k.cluster().last_audit())) x.push_back(a);
    return x;
  };
  for (const bool damped : {true, false}) {
    bdsm::StringKeySpec s = damped_spec(60, 3, 2);
    s.damper.has_damper = damped;
    Key<double> x = make_key<double>(s);
    Key<double> y = make_key<double>(s);
    int differ = 0;
    for (int n = 0; n < 600; ++n) {
      if (n == 90) {
        REQUIRE(x.key->strike_velocity(110.0));
        REQUIRE(y.key->strike_velocity(110.0));
      }
      if (n == 93) {
        bdsm::Cluster<double>& f = x.key->contact_cluster();
        const int list[2] = {0, 1};
        CHECK(f.update_string_impedances(list) == bdsm::Status::invalid_argument);
        CHECK(f.set_string_impedance(0, x.key->string(0, 0).Z()) == bdsm::Status::invalid_argument);
        CHECK(f.stage_string_update(0) == bdsm::Status::invalid_argument);
        CHECK(f.prepare() == bdsm::Status::invalid_argument);
        CHECK(f.prepared());
      }
      float ox = 0.0f;
      float oy = 0.0f;
      x.key->process<true>(&ox, 1);
      y.key->process<true>(&oy, 1);
      differ += same(snapshot(*x.key, ox), snapshot(*y.key, oy)) ? 0 : 1;
    }
    INFO((damped ? "damped" : "undamped")
         << ": " << differ << " steps differ, balance " << x.key->max_balance_error());
    CHECK(differ == 0);
    CHECK(x.key->max_balance_error() < 1e-11);
    CHECK(x.key->cluster().substep_group(0).active_steps() > 20);
  }
  Key<double> h = make_key<double>(damped_spec(60, 3, 0));
  const int list[2] = {0, 1};
  CHECK(h.key->contact_cluster().update_string_impedances(list) == bdsm::Status::ok);
  CHECK(h.key->cluster().last_host_update().strings == 2);
}

// A6 groups of layout strings (in blocks: the idle commit's fused pass on Blocked addressing, its
// loops through with_modes, and recompute_flows' column_dot, chunk-wise since P5b's question 9,
// decided on 2026-12-13) run the idle path bit for bit as groups of the same strings in an arena:
// damped keys (unison 3, four-port strings, 4-mode blocks) with no hammer, their dampers resting
// (the dashpot's fused pass) or lifted (the per-mode map), the strings ringing and the board
// driven, every state and every string's flows (recompute_flows after each idle commit, which
// the next steps of the idle path do not read) compared each step, in double and in float.
TEST_CASE("Damped sub-stepping: layout strings take the idle path bit for bit as arena strings",
          "[substep][dampers][layout]") {
  auto run = [](auto tag, int note, int K, bool lifted) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double")
         << ", note " << note << ", K " << K << (lifted ? ", lifted" : ", resting"));
    auto x = make_rig<T>(damped_spec(note, 3, K), false, false, false);
    auto y = make_rig<T>(damped_spec(note, 3, K), false, false, true);
    for (Rig<T>* r : {x.get(), y.get()}) {
      for (int k = 0; k < r->strings(); ++k) CHECK(r->layout.holds(r->str[k]) == (r == y.get()));
      if (lifted) REQUIRE(r->drv.lift_now(0) == bdsm::Status::ok);
      for (int k = 0; k < r->strings(); ++k)
        for (int n = 0; n < r->str[k].bank().modes(); ++n)
          r->str[k].bank().set_state(n, 1e-5 / (n + 1), 1e-2 * std::cos(n));
      r->host.sync_boundaries();
    }
    long differ = 0;
    for (int n = 0; n < 400; ++n) {
      for (Rig<T>* r : {x.get(), y.get()}) {
        r->host.external_bank_effort(0, 0, 30.0 * std::sin(2.0 * bdsmtest::kPi * 460.0 * n / kFs));
        r->template step<false>();
      }
      const auto state = [](const Rig<T>& r) {
        std::vector<double> out = r.snapshot();
        for (int k = 0; k < r.strings(); ++k)
          for (int p = 0; p < r.str[k].bank().ports(); ++p) {
            out.push_back(r.str[k].bank().flow_end(p));
            out.push_back(r.str[k].bank().flow_now(p));
          }
        return out;
      };
      differ += same(state(*x), state(*y)) ? 0 : 1;
    }
    INFO(differ << " of 400 steps differ");
    CHECK(differ == 0);
    CHECK(y->group.idle_steps() == 400);
    CHECK(y->group.active_steps() == 0);
  };
  for (int note : {43, 60, 89})
    for (int K : {2, 4})
      for (bool lifted : {false, true}) {
        run(double{}, note, K, lifted);
        run(float{}, note, K, lifted);
      }
}
