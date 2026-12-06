// Top-octave sub-stepping (ADR-0002 section 6, step A6): the scheme of 6.2-6.6 on the M2 key
// (StringKey with substeps = K), checked against ADR-0002 9.4: the K = 1 identity, the linear
// condensation, the per-step power balance (T3), passes, the idle path and block sizes.
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/rt/arena.hpp"

namespace {

template <class T>
struct Key {
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::StringKey<T>> key;
};

template <class T>
Key<T> make_key(const pm::StringKeySpec& spec) {
  Key<T> k;
  k.arena = std::make_unique<pm::HeapArena>(pm::StringKey<T>::required_bytes(spec));
  k.key = std::make_unique<pm::StringKey<T>>();
  REQUIRE(k.key->init(*k.arena, spec) == pm::Status::ok);
  return k;
}

pm::StringKeySpec top_key(int note, double fs, int unison, int substeps) {
  pm::StringKeySpec s = pm::default_piano_key(note, fs);
  s.unison = unison;
  s.substeps = substeps;
  return s;
}

// The board velocity of n samples after a strike at `velocity` (telemetry board_velocity in
// double through the audit's energy path: process<Audit> renders the same samples).
template <class T, bool Audit = false>
std::vector<float> render(pm::StringKey<T>& key, int n, double velocity, int block = 64) {
  std::vector<float> out(static_cast<std::size_t>(n));
  REQUIRE(key.strike_velocity(velocity));
  for (int k = 0; k < n; k += block) key.template process<Audit>(out.data() + k, std::min(block, n - k));
  return out;
}

double peak(const std::vector<float>& x) {
  double p = 0.0;
  for (float v : x) p = std::max(p, std::fabs(static_cast<double>(v)));
  return p;
}

}  // namespace

TEST_CASE("Sub-stepping: Z^(1) is ADR-0001's string impedance", "[substep][identity]") {
  for (int note : {84, 96, 108}) {
    const pm::StringKeySpec plain = top_key(note, 48000.0, 1, 0);
    const pm::StringKeySpec sub = top_key(note, 48000.0, 1, 1);
    Key<double> a = make_key<double>(plain);
    Key<double> b = make_key<double>(sub);
    const pm::SubstepGroup<double>& g = b.key->cluster().substep_group(0);
    for (int s = 0; s < 2; ++s) {
      const double z0 = a.key->string(0, s).Z();
      INFO("note " << note << " polarization " << s << " Z " << z0 << " Z^(1) " << g.impedance(s));
      CHECK(std::fabs(g.impedance(s) - z0) <= 1e-12 * z0);
    }
  }
}

TEST_CASE("Sub-stepping: K = 1 renders ADR-0001's step", "[substep][identity]") {
  for (int unison : {1, 3}) {
    Key<double> a = make_key<double>(top_key(96, 48000.0, unison, 0));
    Key<double> b = make_key<double>(top_key(96, 48000.0, unison, 1));
    const std::vector<float> ya = render(*a.key, 4800, 127.0);
    const std::vector<float> yb = render(*b.key, 4800, 127.0);
    double worst = 0.0;
    for (std::size_t k = 0; k < ya.size(); ++k)
      worst = std::max(worst, std::fabs(static_cast<double>(ya[k]) - static_cast<double>(yb[k])));
    INFO("unison " << unison << " worst " << worst << " of peak " << peak(ya));
    CHECK(worst <= 1e-12 * peak(ya) + 1e-7 * peak(ya));  // float output: the cast's rounding
    CHECK(a.key->newton_failures() == 0);
    CHECK(b.key->newton_failures() == 0);
  }
}

TEST_CASE("Sub-stepping: per-step power balance, passes and failures (T3)", "[substep][energy]") {
  for (int note : {84, 96, 108}) {
    for (int unison : {1, 3}) {
      for (int K : {2, 4, 8}) {
        Key<double> k = make_key<double>(top_key(note, 48000.0, unison, K));
        (void)render<double, true>(*k.key, 2400, 127.0);
        const pm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
        INFO("note " << note << " unison " << unison << " K " << K << " balance "
                     << k.key->max_balance_error() << " runs " << g.runs() << " active steps "
                     << g.active_steps() << " max runs " << g.max_runs());
        CHECK(k.key->max_balance_error() < 1e-9);
        CHECK(k.key->newton_failures() == 0);
        CHECK(g.max_runs() <= pm::SubstepGroup<double>::kMaxPasses);
        CHECK(g.active_steps() > 10);
      }
    }
  }
}

// The slow equation at the committed motion, every host step, idle or in contact (ADR-0002 6.2):
//   Rbar = S delta / T + K_bb (u_b + T/2 v_b + T/4 delta) + (X_end - X_jumped) / T - sum_i psi_i <e_i>
// with X the beta-port flow of the fast modes, X_jumped = X_prev_end - (sum m c^2)(vhat - vhat_prev)
// and <e_i> the run's mean contact efforts. The host saw Rbar = Z^(K) delta + R0^(K) (its reaction):
// the identity holds only if the collapsed map, the runs, the jump and the superposition move the
// modes as the relation the host solved with says (the linear condensation of ADR-0002 9.4 and the
// superposition's consistency).
TEST_CASE("Sub-stepping: the slow equation holds at the committed motion", "[substep][condensation]") {
  for (int K : {1, 2, 3, 5, 8}) {
    Key<double> k = make_key<double>(top_key(96, 48000.0, 3, K));
    const pm::Cluster<double>& cl = k.key->cluster();
    const pm::SubstepGroup<double>& g = cl.substep_group(0);
    const double T = 1.0 / 48000.0;
    const int ns = g.strings();
    std::vector<double> x_prev(static_cast<std::size_t>(ns)), u0(static_cast<std::size_t>(ns)),
        v0(static_cast<std::size_t>(ns));
    auto beta_flow = [&](int s) {
      const pm::CBString<double>& str = k.key->string(s / 2, s % 2);
      return str.bank().flow_end(str.beta_port());
    };
    for (int s = 0; s < ns; ++s) x_prev[static_cast<std::size_t>(s)] = beta_flow(s);
    REQUIRE(k.key->strike_velocity(127.0));
    double worst_idle = 0.0;
    double worst_contact = 0.0;
    double scale = 0.0;
    float out = 0.0f;
    for (int n = 0; n < 4000; ++n) {
      for (int s = 0; s < ns; ++s) {
        u0[static_cast<std::size_t>(s)] = g.string(s).slow.u_b;
        v0[static_cast<std::size_t>(s)] = g.string(s).slow.v_b;
      }
      k.key->process(&out, 1);
      for (int s = 0; s < ns; ++s) {
        const pm::SubstepString<double>& st = g.string(s);
        const pm::CBBoundary& sb = st.slow;
        const auto su = static_cast<std::size_t>(s);
        const double delta = sb.v_b - v0[su];
        const double x_end = beta_flow(s);
        const double x_jumped = x_prev[su] - st.mc2 * (st.vhat - st.vhat_prev);
        const double e = g.last_active() ? st.eacc / K : 0.0;
        const double rbar = sb.schur_mass * delta / T +
                            sb.k_bb * (u0[su] + 0.5 * T * v0[su] + 0.25 * T * delta) +
                            (x_end - x_jumped) / T - e;
        const double r = cl.string_reaction(st.outer);
        scale = std::max(scale, std::fabs(r));
        (g.last_active() ? worst_contact : worst_idle) =
            std::max(g.last_active() ? worst_contact : worst_idle, std::fabs(rbar - r));
        x_prev[su] = x_end;
      }
    }
    INFO("K " << K << " idle " << worst_idle << " contact " << worst_contact << " N of " << scale << " N");
    CHECK(worst_idle <= 1e-12 * scale);
    CHECK(worst_contact <= 1e-12 * scale);
    CHECK(g.active_steps() > 10);
    CHECK(g.idle_steps() > 1000);
  }
}

// The idle path (ADR-0002 6.6): no fast-side run and one host solve per step while no contact can
// close within the step, before the strike and once the backcheck has caught the hammer.
TEST_CASE("Sub-stepping: the idle path runs nothing", "[substep][idle]") {
  Key<float> k = make_key<float>(top_key(96, 48000.0, 3, 4));
  const pm::Cluster<float>& cl = k.key->cluster();
  const pm::SubstepGroup<float>& g = cl.substep_group(0);
  std::vector<float> out(9600);
  k.key->process(out.data(), 2400);
  CHECK(g.runs() == 0);
  CHECK(g.idle_steps() == 2400);
  CHECK(cl.substep_max_solves() == 1);
  REQUIRE(k.key->strike_velocity(127.0));
  k.key->process(out.data(), 2400);  // the contact (about 1 ms) and the hammer's return
  const std::uint64_t runs = g.runs();
  const std::uint64_t active = g.active_steps();
  CHECK(runs > 0);
  CHECK(active < 200);
  k.key->process(out.data(), 9600);  // caught by the backcheck: idle again
  CHECK(g.runs() == runs);
  CHECK(g.active_steps() == active);
  CHECK(cl.substep_last_solves() == 1);
  CHECK(k.key->newton_failures() == 0);
}

// Output independent of how the host splits blocks (ADR-0002 B24), with restrikes at block
// boundaries and inside blocks.
TEST_CASE("Sub-stepping: block-size invariance", "[substep][block]") {
  const pm::StringKeySpec spec = top_key(100, 44100.0, 2, 3);
  std::vector<std::vector<float>> outs;
  for (int block : {1, 13, 64, 512}) {
    Key<float> k = make_key<float>(spec);
    std::vector<float> y(6000);
    int n = 0;
    while (n < 6000) {
      if (n == 0 || n == 1500 || n == 3000) REQUIRE(k.key->strike_velocity(n == 1500 ? 60.0 : 127.0));
      int len = std::min(block, 6000 - n);
      for (int at : {1500, 3000})  // strike at exactly these samples whatever the block
        if (n < at && n + len > at) len = at - n;
      k.key->process(y.data() + n, len);
      n += len;
    }
    outs.push_back(std::move(y));
  }
  for (std::size_t i = 1; i < outs.size(); ++i) CHECK(outs[i] == outs[0]);
}

// Restrikes during contact and bursts (ADR-0002 9.4, T3): balance, no failures, passes <= P_max.
TEST_CASE("Sub-stepping: restrikes in contact and bursts", "[substep][energy]") {
  for (int unison : {1, 2, 3}) {
    for (int K : {2, 5}) {
      Key<double> k = make_key<double>(top_key(91, 96000.0, unison, K));
      std::vector<float> y(4800);
      REQUIRE(k.key->strike_velocity(127.0));
      int n = 0;
      for (int at : {30, 37, 44, 900, 1400}) {  // a burst inside the contact, then restrikes
        k.key->process<true>(y.data() + n, at - n);
        n = at;
        REQUIRE(k.key->strike(at < 100 ? 50.0 : 100.0));
      }
      k.key->process<true>(y.data() + n, 4800 - n);
      const pm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
      INFO("unison " << unison << " K " << K << " balance " << k.key->max_balance_error() << " max runs "
                     << g.max_runs());
      CHECK(k.key->max_balance_error() < 1e-9);
      CHECK(k.key->newton_failures() == 0);
      CHECK(g.max_runs() <= pm::SubstepGroup<double>::kMaxPasses);
    }
  }
}

// Fallback (ADR-0002 9.4): with the fast cluster's scalar solves capped (a testing aid) the steps
// whose inner solve falls back are counted, the contacts do no negative work beyond rounding and
// the stored energy never rises.
TEST_CASE("Sub-stepping: a capped inner solve is counted and stays passive", "[substep][fallback]") {
  Key<double> k = make_key<double>(top_key(96, 48000.0, 1, 4));  // one contact: the scalar solve alone
  k.key->contact_cluster().set_scalar_iteration_limit(1);
  REQUIRE(k.key->strike_velocity(127.0));
  float y = 0.0f;
  double e_prev = k.key->energy();
  double rise = 0.0;
  double worst_work = 0.0;
  for (int n = 0; n < 1200; ++n) {
    k.key->process<true>(&y, 1);
    const pm::ClusterAudit& au = k.key->cluster().last_audit();
    const double e = k.key->energy();
    rise = std::max(rise, (e - e_prev) / std::max(e_prev, 1e-30));
    worst_work = std::min(worst_work, au.contact_actual_dissipated_min / std::max(e_prev, 1e-30));
    e_prev = e;
  }
  const pm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
  INFO("failures " << k.key->newton_failures() << " group " << g.failures() << " rise " << rise << " work "
                   << worst_work);
  CHECK(k.key->newton_failures() > 0);
  CHECK(g.failures() == k.key->newton_failures());
  CHECK(worst_work >= -1e-12);
  CHECK(rise <= 1e-12);
}

// The contact pulse against the same key at the single rate K fs (ADR-0002 9.4): the force at each
// host node (the last sub-step's) within 1e-4 of the peak.
TEST_CASE("Sub-stepping: the contact pulse matches the single rate at K fs", "[substep][pulse]") {
  for (int K : {2, 4}) {
    pm::StringKeySpec fast = top_key(96, 48000.0 * K, 1, 0);
    pm::StringKeySpec sub = top_key(96, 48000.0, 1, K);
    // The same strings (the host rate's mode set) and the same throw gap in time.
    for (auto& s : fast.strings) s.max_freq_hz = sub.strings[0].max_freq_hz;
    Key<double> a = make_key<double>(fast);
    Key<double> b = make_key<double>(sub);
    REQUIRE(a.key->strike(6.0));
    REQUIRE(b.key->strike(6.0));
    a.key->contact_cluster().set_contact_compression(a.key->contact_id(0),
                                                     -2.0 * 6.0 / 48000.0);  // the host's gap

    std::vector<float> fa(static_cast<std::size_t>(240 * K)), fb(240);
    std::vector<float> ya(fa.size()), yb(fb.size());
    pm::KeyTelemetry ta;
    ta.force = fa.data();
    pm::KeyTelemetry tb;
    tb.force = fb.data();
    a.key->process(ya.data(), static_cast<int>(fa.size()), &ta);
    b.key->process(yb.data(), static_cast<int>(fb.size()), &tb);
    double pk = 0.0;
    double worst = 0.0;
    for (std::size_t n = 0; n < fb.size(); ++n) {
      pk = std::max(pk, static_cast<double>(fb[n]));
      worst = std::max(worst, std::fabs(static_cast<double>(fb[n]) - static_cast<double>(fa[n * K + K - 1])));
    }
    INFO("K " << K << " peak " << pk << " worst " << worst);
    CHECK(pk > 50.0);
    CHECK(worst <= 1e-4 * pk);
  }
}
