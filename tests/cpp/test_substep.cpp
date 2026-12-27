// Top-octave sub-stepping (ADR-0002 section 6, step A6): the scheme of 6.2-6.6 on the M2 key
// (StringKey with substeps = K), checked against ADR-0002 9.4: the K = 1 identity, the linear
// condensation, the per-step power balance (T3), passes, the idle path and block sizes.
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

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

bdsm::StringKeySpec top_key(int note, double fs, int unison, int substeps) {
  bdsm::StringKeySpec s = bdsm::default_piano_key(note, fs);
  s.unison = unison;
  s.substeps = substeps;
  return s;
}

// The board velocity of n samples after a strike at `velocity` (telemetry board_velocity in
// double through the audit's energy path: process<Audit> renders the same samples).
template <class T, bool Audit = false>
std::vector<float> render(bdsm::StringKey<T>& key, int n, double velocity, int block = 64) {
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
    const bdsm::StringKeySpec plain = top_key(note, 48000.0, 1, 0);
    const bdsm::StringKeySpec sub = top_key(note, 48000.0, 1, 1);
    Key<double> a = make_key<double>(plain);
    Key<double> b = make_key<double>(sub);
    const bdsm::SubstepGroup<double>& g = b.key->cluster().substep_group(0);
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
    REQUIRE(a.key->strike_velocity(127.0));
    REQUIRE(b.key->strike_velocity(127.0));
    double worst = 0.0;
    double pk = 0.0;
    float out = 0.0f;
    for (int n = 0; n < 4800; ++n) {  // the board's velocity in double, the output before its cast
      a.key->process(&out, 1);
      b.key->process(&out, 1);
      const double va = a.key->board().flow_end(0);
      pk = std::max(pk, std::fabs(va));
      worst = std::max(worst, std::fabs(va - b.key->board().flow_end(0)));
    }
    INFO("unison " << unison << " worst " << worst << " of peak " << pk);
    CHECK(worst <= 1e-12 * pk);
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
        const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
        INFO("note " << note << " unison " << unison << " K " << K << " balance "
                     << k.key->max_balance_error() << " runs " << g.runs() << " active steps "
                     << g.active_steps() << " max runs " << g.max_runs());
        CHECK(k.key->max_balance_error() < 1e-9);
        CHECK(k.key->newton_failures() == 0);
        CHECK(g.max_runs() <= bdsm::SubstepGroup<double>::kMaxPasses);
        CHECK(g.active_steps() > 10);
      }
    }
  }
}

// ADR-0002 9.4's T3 matrix on the M2 key: C6-C8, unison 1-3, velocities 10, 64 and 127, felt
// lambda 0.1 and 1 s/m, K = 2, 5 and 8, at 44.1 and 96 kHz, the onset at four phases of the host
// step (the throw's gap of two host samples plus 0, 1/4, 1/2 or 3/4 of one): per-step balance
// below 1e-9, no failure, at most P_max runs.
TEST_CASE("Sub-stepping: the T3 matrix", "[substep][energy][T3]") {
  double worst = 0.0;
  int max_runs = 0;
  int configs = 0;
  for (double fs : {44100.0, 96000.0})
    for (int note : {84, 96, 108})
      for (int unison : {1, 2, 3})
        for (double velocity : {10.0, 64.0, 127.0})
          for (double lambda : {0.1, 1.0})
            for (int K : {2, 5, 8}) {
              bdsm::StringKeySpec spec = top_key(note, fs, unison, K);
              spec.hammer.felt_lambda_s_m = lambda;
              Key<double> k = make_key<double>(spec);
              REQUIRE(k.key->strike_velocity(velocity));
              const double v = spec.hammer.speed_for_velocity(velocity);
              const double phase = 0.25 * (configs % 4);
              for (int i = 0; i < unison; ++i)  // the onset moved within the host step
                k.key->contact_cluster().set_contact_compression(k.key->contact_id(i),
                                                                 -(2.0 + phase) * v / fs);
              std::vector<float> y(static_cast<std::size_t>(fs / 50));
              k.key->process<true>(y.data(), static_cast<int>(y.size()));
              const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
              INFO("fs " << fs << " note " << note << " unison " << unison << " velocity " << velocity
                         << " lambda " << lambda << " K " << K << " balance " << k.key->max_balance_error());
              CHECK(k.key->max_balance_error() < 1e-9);
              CHECK(k.key->newton_failures() == 0);
              CHECK(g.max_runs() <= bdsm::SubstepGroup<double>::kMaxPasses);
              CHECK(g.active_steps() > 0);
              worst = std::max(worst, k.key->max_balance_error());
              max_runs = std::max(max_runs, g.max_runs());
              ++configs;
            }
  INFO(configs << " configurations: worst balance " << worst << ", at most " << max_runs << " runs");
  CHECK(configs == 324);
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
    const bdsm::Cluster<double>& cl = k.key->cluster();
    const bdsm::SubstepGroup<double>& g = cl.substep_group(0);
    const double T = 1.0 / 48000.0;
    const int ns = g.strings();
    std::vector<double> x_prev(static_cast<std::size_t>(ns)), u0(static_cast<std::size_t>(ns)),
        v0(static_cast<std::size_t>(ns));
    auto beta_flow = [&](int s) {
      const bdsm::CBString<double>& str = k.key->string(s / 2, s % 2);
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
        const bdsm::SubstepString<double>& st = g.string(s);
        const bdsm::CBBoundary& sb = st.slow;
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
  const auto run = [](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    Key<T> k = make_key<T>(top_key(96, 48000.0, 3, 4));
    const bdsm::Cluster<T>& cl = k.key->cluster();
    const bdsm::SubstepGroup<T>& g = cl.substep_group(0);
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
  };
  run(double{});
  run(float{});
}

// The collapsed map (ADR-0002 9.4 "Collapsed map": T1 and T6 in float32, T60 within 1%, partials
// equal to the host-rate string's), in double, the audio path, and in float32. Idle, a sub-stepped
// string advances each mode by A_n^K (computed in double from the sub-rate coefficients, stored in
// double, applied to the state of the key's sample type). One string of G2, C4, C7 and C8 at
// 48 kHz, K = 2, 4 and 8, on a near-rigid board (each mode decays alone), against the same key at
// the host rate, from 0.1 s after an ff strike: per mode, the decay rate from its energy over two
// 50 ms windows 0.5 s apart, and for the first 20 partials the frequency from the unwrapped phase of
// (sqrt(k) q, sqrt(m) v) over 0.55 s. T1: each decay rate within 1% of the design's
// (string_mode_decay) and of the host-rate string's, and each frequency within 0.1 cent of the
// design's (string_mode_freq; T6 asks 0.5 cent of n f0 sqrt(1 + B n^2)); "equal to the host-rate
// string's": within 0.002 cent (1.2e-6, a few float roundings). Measured over 339 modes and 135
// partials: in double decay rates within 6.6e-6, frequencies within 0.001 cent of the design and
// 1.2e-5 cent of the host rate's; in float 4.4e-5, 0.001 cent and 8.4e-5 cent. (ADR-0002 6.6's
// 0.28% is A_n^K stored in float32, on a 100 Hz mode with a 30 s T60, the reason it is stored in
// double. This test's 1% gate would pass float32 storage too: the K = 1 identity and the slow
// equation guard the storage rule, failing at 3.7e-7 of the peak and 2.2e-7 N with A_n^K rounded to
// float32.)
TEST_CASE("Sub-stepping: the collapsed map keeps T1's decay and T6's partials, in double and float32",
          "[substep][idle][T1][T6]") {
  static constexpr int kWindow = 2400;
  static constexpr int kGap = 24000;
  static constexpr int kTracked = 20;  // T6: partials n <= 20
  struct Worst {
    double decay = 0.0;  // |sigma / sigma_design - 1| and |sigma / sigma_host - 1|
    double cents = 0.0;  // |cents| against the design
    double equal = 0.0;  // |cents| against the host-rate string
    int modes = 0;
    int partials = 0;
  };
  const auto run = [](auto tag) {
    using T = decltype(tag);
    Worst w;
    for (int note : {43, 60, 96, 108}) {
      for (int K : {2, 4, 8}) {
        const double fs = 48000.0;
        bdsm::StringKeySpec host = top_key(note, fs, 1, 0);
        host.board.mass_kg = 1.0e6;  // near-rigid: each mode decays alone
        host.board.stiffness_n_m = 1.0e12;
        bdsm::StringKeySpec sub = host;
        sub.substeps = K;
        Key<T> a = make_key<T>(host);
        Key<T> b = make_key<T>(sub);
        REQUIRE(a.key->strike_velocity(100.0));
        REQUIRE(b.key->strike_velocity(100.0));
        std::vector<float> y(4800);
        a.key->process(y.data(), 4800);  // the contact and the hammer's return
        b.key->process(y.data(), 4800);
        REQUIRE(b.key->cluster().substep_group(0).last_runs() == 0);  // idle: the collapsed map
        const bdsm::ModalBank<T>* banks[2] = {&a.key->string(0, 0).bank(), &b.key->string(0, 0).bank()};
        const int N = banks[0]->modes();
        REQUIRE(banks[1]->modes() == N);
        const int tracked = std::min(N, kTracked);
        const auto u = static_cast<std::size_t>(N);
        std::vector<double> e1[2] = {std::vector<double>(u), std::vector<double>(u)};
        std::vector<double> e2[2] = {std::vector<double>(u), std::vector<double>(u)};
        std::vector<double> phase[2] = {std::vector<double>(u), std::vector<double>(u)};
        std::vector<double> turned[2] = {std::vector<double>(u), std::vector<double>(u)};
        const auto phase_of = [](const bdsm::ModalBank<T>& bk, int i) {
          return std::atan2(std::sqrt(bk.mass(i)) * bk.velocity(i),
                            std::sqrt(bk.stiffness(i)) * bk.position(i));
        };
        for (int side = 0; side < 2; ++side)
          for (int i = 0; i < tracked; ++i)
            phase[side][static_cast<std::size_t>(i)] = phase_of(*banks[side], i);
        for (int n = 0; n < kGap + kWindow; ++n) {
          float out = 0.0f;
          a.key->process(&out, 1);
          b.key->process(&out, 1);
          for (int side = 0; side < 2; ++side) {
            const bdsm::ModalBank<T>& bk = *banks[side];
            for (int i = 0; i < N; ++i) {
              const auto iu = static_cast<std::size_t>(i);
              const double v = bk.velocity(i);
              const double q = bk.position(i);
              const double e = 0.5 * (bk.mass(i) * v * v + bk.stiffness(i) * q * q);
              if (n < kWindow) e1[side][iu] += e;
              if (n >= kGap) e2[side][iu] += e;
              if (i >= tracked) continue;
              const double p = phase_of(bk, i);
              double dp = p - phase[side][iu];  // below pi a step: every mode is under fs / 2
              if (dp > std::numbers::pi) dp -= 2.0 * std::numbers::pi;
              if (dp < -std::numbers::pi) dp += 2.0 * std::numbers::pi;
              phase[side][iu] = p;
              turned[side][iu] += dp;
            }
          }
        }
        const bdsm::StringPhysics sp = bdsm::StringKey<T>::polarized(host, 0, 0);
        double e_max = 0.0;
        for (int i = 0; i < N; ++i) e_max = std::max(e_max, e1[0][static_cast<std::size_t>(i)]);
        for (int i = 0; i < N; ++i) {
          const auto iu = static_cast<std::size_t>(i);
          // Modes with a node at the strike point take almost no energy: too little to measure.
          if (!(e1[0][iu] > 1e-10 * e_max && e1[1][iu] > 1e-10 * e_max)) continue;
          const double sigma_host = std::log(e1[0][iu] / e2[0][iu]) * fs / (2.0 * kGap);
          const double sigma_sub = std::log(e1[1][iu] / e2[1][iu]) * fs / (2.0 * kGap);
          const double sigma_design = bdsm::string_mode_decay(sp, i + 1);
          w.decay = std::max(
              {w.decay, std::fabs(sigma_sub / sigma_design - 1.0), std::fabs(sigma_sub / sigma_host - 1.0)});
          ++w.modes;
          if (i >= tracked) continue;
          const double span = (kGap + kWindow) / fs;
          const double f_host = std::fabs(turned[0][iu]) / (2.0 * std::numbers::pi * span);
          const double f_sub = std::fabs(turned[1][iu]) / (2.0 * std::numbers::pi * span);
          w.cents =
              std::max(w.cents, std::fabs(1200.0 * std::log2(f_sub / bdsm::string_mode_freq(sp, i + 1))));
          w.equal = std::max(w.equal, std::fabs(1200.0 * std::log2(f_sub / f_host)));
          ++w.partials;
        }
      }
    }
    return w;
  };
  const auto check = [](const char* type, const Worst& w, double equal_cents) {
    INFO(type << ": " << w.modes << " modes, " << w.partials << " partials: worst decay-rate error "
              << w.decay << ", worst " << w.cents << " cents from the design, " << w.equal
              << " cents from the host-rate string");
    CHECK(w.modes > 300);
    CHECK(w.partials > 120);
    CHECK(w.decay <= 0.01);
    CHECK(w.cents <= 0.1);
    CHECK(w.equal <= equal_cents);
  };
  check("double", run(double{}), 0.002);
  check("float", run(float{}), 0.002);
}

// Output independent of how the host splits blocks (ADR-0002 B24), with restrikes at block
// boundaries and inside blocks.
TEST_CASE("Sub-stepping: block-size invariance", "[substep][block]") {
  const bdsm::StringKeySpec spec = top_key(100, 44100.0, 2, 3);
  const auto run = [&spec](auto tag) {
    using T = decltype(tag);
    INFO((sizeof(T) == 4 ? "float" : "double"));
    std::vector<std::vector<float>> outs;
    for (int block : {1, 13, 64, 512}) {
      Key<T> k = make_key<T>(spec);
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
  };
  run(double{});
  run(float{});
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
      const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
      INFO("unison " << unison << " K " << K << " balance " << k.key->max_balance_error() << " max runs "
                     << g.max_runs());
      CHECK(k.key->max_balance_error() < 1e-9);
      CHECK(k.key->newton_failures() == 0);
      CHECK(g.max_runs() <= bdsm::SubstepGroup<double>::kMaxPasses);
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
    const bdsm::ClusterAudit& au = k.key->cluster().last_audit();
    const double e = k.key->energy();
    rise = std::max(rise, (e - e_prev) / std::max(e_prev, 1e-30));
    worst_work = std::min(worst_work, au.contact_actual_dissipated_min / std::max(e_prev, 1e-30));
    e_prev = e;
  }
  const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
  INFO("failures " << k.key->newton_failures() << " group " << g.failures() << " rise " << rise << " work "
                   << worst_work);
  CHECK(k.key->newton_failures() > 0);
  CHECK(g.failures() == k.key->newton_failures());
  CHECK(worst_work >= -1e-12);
  CHECK(rise <= 1e-12);
}

// The contact pulse against the same key at the single rate K fs (ADR-0002 9.4): the step-mean
// force of each host step (the telemetry of a sub-stepped key) against the mean of the K samples
// of the single-rate key within 1e-4 of the peak, and the contact's duration to a sub-step (6.8:
// K = 2 reproduces the 96 kHz contact; PROGRESS "Contact aliasing": 1.094 ms). The strings carry no added
// partial: it lies where the bridge's rate allows (ADR-0016), 20 kHz here and 23 kHz at 96 kHz, and with it
// the two forces differ by 0.8% (K = 2) and 1.1% (K = 4) of the peak: checked within 1.5%.
TEST_CASE("Sub-stepping: the contact pulse matches the single rate at K fs", "[substep][pulse]") {
  for (int K : {2, 4, -2, -4}) {  // -K: K sub-steps, with the added partial
    const bool added = K < 0;
    K = std::abs(K);
    bdsm::StringKeySpec fast = top_key(96, 48000.0 * K, 1, 0);
    bdsm::StringKeySpec sub = top_key(96, 48000.0, 1, K);
    fast.added_partial = sub.added_partial = added;
    fast.hammer.width_m = sub.hammer.width_m = 0.0;  // M2's point contact
    Key<double> a = make_key<double>(fast);
    Key<double> b = make_key<double>(sub);
    REQUIRE(a.key->strike(6.0));
    REQUIRE(b.key->strike(6.0));
    a.key->contact_cluster().set_contact_compression(a.key->contact_id(0),
                                                     -2.0 * 6.0 / 48000.0);  // the host's gap
    std::vector<float> fa(static_cast<std::size_t>(240 * K)), fb(240);
    std::vector<float> ya(fa.size()), yb(fb.size());
    bdsm::KeyTelemetry ta;
    ta.force = fa.data();
    a.key->process(ya.data(), static_cast<int>(fa.size()), &ta);
    const bdsm::SubstepGroup<double>& g = b.key->cluster().substep_group(0);
    bdsm::KeyTelemetry tb;
    int on_substeps = 0;
    for (std::size_t n = 0; n < fb.size(); ++n) {
      tb.force = fb.data() + n;
      b.key->process(yb.data() + n, 1, &tb);
      on_substeps += g.contact_substeps(0);
    }
    int on_samples = 0;
    for (float f : fa) on_samples += f != 0.0f ? 1 : 0;
    double pk = 0.0;
    double worst = 0.0;
    for (std::size_t n = 0; n < fb.size(); ++n) {
      double mean = 0.0;
      for (int j = 0; j < K; ++j)
        mean += static_cast<double>(fa[n * static_cast<std::size_t>(K) + static_cast<std::size_t>(j)]);
      mean /= K;
      pk = std::max(pk, static_cast<double>(fb[n]));
      worst = std::max(worst, std::fabs(static_cast<double>(fb[n]) - mean));
    }
    INFO("K " << K << " added partial " << added << " peak " << pk << " worst " << worst << " contact "
              << on_substeps << " sub-steps against " << on_samples << " samples at K fs");
    CHECK(pk > 50.0);
    CHECK(worst <= (added ? 1.5e-2 : 1e-4) * pk);
    CHECK(std::abs(on_substeps - on_samples) <= 1);
  }
}

// The selection table's rule (ADR-0002 6.7, 9.4 "Selection"): for every piano, at every table rate and
// tolerance, each key's K is the least whose stored e(K) is within e_tol (or K_max), and the rule's edges.
TEST_CASE("Sub-stepping: the selection rule over the measured table", "[substep][selection]") {
  const auto model = GENERATE(bdsm::PianoModel::grand_211, bdsm::PianoModel::grand_274);
  CAPTURE(static_cast<int>(model));
  for (int r = 0; r < bdsm::kSubstepTableRates; ++r) {
    const double fs = bdsm::kSubstepTableRatesHz[r];
    for (double tol : {0.25, 0.5, 1.0, 2.0}) {
      for (int note = 21; note <= 108; ++note) {
        const int K = bdsm::substep_count(note, fs, tol, bdsm::kSubstepTableKMax, model);
        REQUIRE(K >= 1);
        REQUIRE(K <= bdsm::kSubstepTableKMax);
        const double e1 = bdsm::substep_error_db(note, fs, 1, model);
        REQUIRE(!std::isnan(e1));  // every key is measured at K = 1
        const double e = bdsm::substep_error_db(note, fs, K, model);
        if (std::isnan(e)) {  // e(1) alone: below the floor
          CHECK(e1 <= bdsm::kSubstepTableFloorDb);
          CHECK(K == (e1 <= tol ? 1 : bdsm::kSubstepTableKMax));
          continue;
        }
        if (K < bdsm::kSubstepTableKMax) CHECK(e <= tol);
        for (int k = 1; k < K; ++k) CHECK(bdsm::substep_error_db(note, fs, k, model) > tol);
      }
    }
  }
  // At 48 kHz and 1 dB the top keys are sub-stepped (ADR-0002 6.7: A7 needed K = 5; with ADR-0016's added
  // partial and the felts of 2026-12-24 it needs 2).
  CHECK(bdsm::substep_count(105, 48000.0) >= 2);
  CHECK(bdsm::substep_count(108, 48000.0) >= 2);
  // Outside the table: the nearest rate's sub-step rate is kept.
  CHECK(bdsm::substep_count(105, 24000.0) >= bdsm::substep_count(105, 48000.0));
  CHECK(bdsm::substep_count(105, 192000.0) <= bdsm::substep_count(105, 96000.0));
  CHECK(bdsm::substep_count(20, 48000.0) == 1);
  CHECK(std::isnan(bdsm::substep_error_db(105, 22050.0, 1)));

  int e1_alone = 0;
  for (int note = 21; note <= 108; ++note) {
    // The nearest rate by ratio: from 66.5 kHz that is 88.2, though 48 lies nearer by difference.
    const double steps = bdsm::substep_count(note, 88200.0) * 88200.0 / 66500.0;
    CHECK(bdsm::substep_count(note, 66500.0) == static_cast<int>(std::ceil(steps)));
    // A rate that misses the table's by a rounding does not ask for one step more.
    for (double fs : bdsm::kSubstepTableRatesHz)
      CHECK(bdsm::substep_count(note, fs * (1.0 - 1e-12)) == bdsm::substep_count(note, fs));
    // Where e(1) alone is stored, nobody knows what a tolerance below it needs: all the steps there are.
    const double e1 = bdsm::substep_error_db(note, 48000.0, 1);
    if (!std::isnan(bdsm::substep_error_db(note, 48000.0, 2)) || !(e1 > 0.0)) continue;
    ++e1_alone;
    CHECK(bdsm::substep_count(note, 48000.0, 0.5 * e1) == bdsm::kSubstepTableKMax);
    CHECK(bdsm::substep_count(note, 48000.0, 0.5 * e1, 5) == 5);
  }
  CHECK(e1_alone > 0);

  // k_max outside 1 to 8, and sample rates that are none.
  CHECK(bdsm::substep_count(105, 48000.0, 1.0, 0) == 1);
  CHECK(bdsm::substep_count(105, 48000.0, 1.0, -3) == 1);
  CHECK(bdsm::substep_count(105, 8000.0, 1.0, 100) == bdsm::kSubstepTableKMax);
  CHECK(bdsm::substep_count(105, 0.0) == 1);
  CHECK(bdsm::substep_count(105, std::numeric_limits<double>::quiet_NaN()) == 1);
  CHECK(bdsm::substep_table_rate(48000.0 * (1.0 + 1e-12)) == 1);
  CHECK(bdsm::substep_table_rate(48000.0 * (1.0 + 1e-6)) == -1);
  // A number that is no piano counts as the first one.
  constexpr bdsm::PianoModel kNoPiano{200};
  CHECK(bdsm::substep_error_db(105, 48000.0, 1, kNoPiano) == bdsm::substep_error_db(105, 48000.0, 1));
  CHECK(bdsm::substep_count(105, 48000.0, 1.0, bdsm::kSubstepTableKMax, kNoPiano) ==
        bdsm::substep_count(105, 48000.0));
  CHECK(bdsm::tuned_substep_count(105, 48000.0, 130.0, kNoPiano) ==
        bdsm::tuned_substep_count(105, 48000.0, 130.0));
}

// The table by pitch (ADR-0013 6.2): for every piano, at its own pitches its digits, between two the largest
// of the four around, and at a key's usual pitch what the errors say, at every rate.
TEST_CASE("Sub-stepping: strings that are tuned away", "[substep][selection]") {
  const auto model = GENERATE(bdsm::PianoModel::grand_211, bdsm::PianoModel::grand_274);
  CAPTURE(static_cast<int>(model));
  constexpr int kPitches = bdsm::kSubstepTablePitches;
  for (int r = 0; r < bdsm::kSubstepTableRates; ++r) {
    const double fs = bdsm::kSubstepTableRatesHz[r];
    for (int note = 21; note <= 108; ++note) {
      const char* digits = bdsm::kSubstepsByPitch[static_cast<int>(model)][r][note - 21];
      const auto steps = [&](double cents) { return bdsm::tuned_substep_count(note, fs, cents, model); };
      CHECK(steps(0.0) ==
            bdsm::substep_count(note, fs, bdsm::kSubstepDefaultTolDb, bdsm::kSubstepTableKMax, model));
      for (int p = 0; p < kPitches; ++p) {
        const int k = digits[p] - '0';
        REQUIRE(k >= 1);
        REQUIRE(k <= bdsm::kSubstepTableKMax);
        const double cents = -1500.0 + 50.0 * p;
        CHECK(steps(cents) == k);
        CHECK(steps(cents + 1e-9) == k);  // a rounding off the table's pitch is still that pitch
        CHECK(steps(cents - 1e-9) == k);
        if (p + 1 < kPitches) {
          int most = std::max(k, digits[p + 1] - '0');
          if (p > 0) most = std::max(most, digits[p - 1] - '0');
          if (p + 2 < kPitches) most = std::max(most, digits[p + 2] - '0');
          CHECK(steps(cents + 0.1) == most);
          CHECK(steps(cents + 49.9) == most);
        }
      }
      CHECK(digits[kPitches] == '\0');
      CHECK(steps(-9000.0) == digits[0] - '0');  // beyond the ends: the last pitch's
      CHECK(steps(9000.0) == digits[kPitches - 1] - '0');
      CHECK(steps(std::numeric_limits<double>::quiet_NaN()) == bdsm::kSubstepTableKMax);
      // Twice the rate and more keeps the steps per second.
      CHECK(bdsm::tuned_substep_count(note, 192000.0, 100.0, model) ==
            (bdsm::tuned_substep_count(note, 96000.0, 100.0, model) + 1) / 2);
    }
  }
  // Notes that are no keys. (At the last rate a look past C8 would leave the tables: the sanitizers' job.)
  for (double fs : bdsm::kSubstepTableRatesHz) {
    for (int note : {20, 109}) {
      CHECK(bdsm::tuned_substep_count(note, fs, 0.0, model) == 1);
      CHECK(bdsm::substep_count(note, fs, bdsm::kSubstepDefaultTolDb, bdsm::kSubstepTableKMax, model) == 1);
    }
  }
  CHECK(bdsm::tuned_substep_count(60, 0.0, 0.0) == 1);
}

// The M3 key on the two-axis bridge (stand-in board, high-band elements, FDN): sub-stepped at
// K = 3 its combined balance (cluster and FDN) holds per step, with no failures, at 44.1-96 kHz.
TEST_CASE("Sub-stepping: the two-axis bridge key", "[substep][bridge]") {
  for (double fs : {44100.0, 96000.0}) {
    bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(100, fs);
    spec.key.substeps = 3;
    bdsm::HeapArena arena(bdsm::BridgeKey<double>::required_bytes(spec));
    auto key = std::make_unique<bdsm::BridgeKey<double>>();
    REQUIRE(key->init(arena, spec) == bdsm::Status::ok);
    REQUIRE(key->strike_velocity(127.0));
    std::vector<float> y(static_cast<std::size_t>(fs / 20));
    key->process<true>(y.data(), static_cast<int>(y.size()));
    const bdsm::SubstepGroup<double>& g = key->cluster().substep_group(0);
    INFO("fs " << fs << " balance " << key->max_balance_error() << " runs " << g.runs() << " max runs "
               << g.max_runs());
    CHECK(key->max_balance_error() < 1e-9);
    CHECK(key->newton_failures() == 0);
    CHECK(g.active_steps() > 10);
    CHECK(peak(y) > 0.0);
  }
}

// Chords and clusters on one segment, host-rate keys in contact on the same segment, the
// 32-row coupled host (ADR-0002 9.4, T3): every key struck ff at once, then restruck in contact.
TEST_CASE("Sub-stepping: chords on one two-axis bridge", "[substep][chord]") {
  struct Case {
    int notes[6];
    int substeps[6];
    int segment;  // -1: each key on its own segment
  };
  const Case cases[] = {
      {{96, 100, 103, 108, 0, 0}, {3, 3, 3, 4, 0, 0}, -1},   // a top-octave chord on its segments
      {{96, 97, 98, 99, 100, 101}, {2, 3, 4, 5, 6, 8}, 14},  // a cluster on one segment, K = 2-8
      {{84, 91, 96, 103, 0, 0}, {0, 0, 3, 4, 0, 0}, 13},     // host-rate keys in contact on the same segment
  };
  for (const Case& c : cases) {
    bdsm::KeyChordSpec cs;
    cs.fs = 48000.0;
    while (cs.keys < 6 && c.notes[cs.keys] != 0) {
      const int k = cs.keys++;
      cs.key[k] = bdsm::default_piano_key(c.notes[k], cs.fs);
      cs.key[k].substeps = c.substeps[k];
      cs.segment[k] = c.segment;
    }
    auto chord = std::make_unique<bdsm::KeyChord<double>>();
    bdsm::HeapArena arena(bdsm::KeyChord<double>::required_bytes(cs));
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
    for (int k = 0; k < cs.keys; ++k) REQUIRE(chord->strike_velocity(k, 127.0));
    std::vector<float> y(2400);
    chord->process<true>(y.data(), 30);
    for (int k = 0; k < cs.keys; ++k) REQUIRE(chord->strike(k, 50.0));  // restruck in contact
    chord->process<true>(y.data() + 30, 2370);
    int max_runs = 0;
    for (int k = 0; k < cs.keys; ++k)
      if (cs.key[k].substeps > 0) max_runs = std::max(max_runs, chord->group(k).max_runs());
    INFO("keys " << cs.keys << " segment " << c.segment << " balance " << chord->max_balance_error()
                 << " max runs " << max_runs << " max solves " << chord->cluster().substep_max_solves());
    CHECK(chord->max_balance_error() < 1e-9);
    CHECK(chord->newton_failures() == 0);
    CHECK(max_runs <= bdsm::SubstepGroup<double>::kMaxPasses);
    CHECK(max_runs >= 1);
  }
}

// BM_TopChordFF's chord: the ten top keys at the selection table's K on one board, struck ff
// together every 24 ms while the strings ring, 30 times, in double (the audio path) and in float.
// The passes are judged by ADR-0001 5.4's tolerance in both. In double every contact step meets it:
// no Newton failure. In float rounding moves the solved flow from run to run (each run's float state
// rounds differently), so a contact can end its runs above it; that step counts as a Newton failure,
// at most one in 50 contact steps (38 of 6121 measured with the treble's hard felts of 2026-12-24,
// ADR-0011's curve; one in 1000 held with the ten times softer ones before, whose forces the same
// rounding moves less). The runs and host solves stay within P_max, and the runs per
// contact step on average below 3.5 in double and 3 in float (measured: 3.12 and 2.56 over the 6121
// contact steps): in double a run before the last is accepted only at 1e-12 relative, a rerun from
// the solved flow polishing the forces as 5.4's last Newton step does, while in float every run is
// judged by 5.4's 1e-9 (Cluster::substep_accepted).
TEST_CASE("Sub-stepping: a chord of the top keys, restruck while ringing", "[substep][chord]") {
  const auto run = [](auto tag) {
    using T = decltype(tag);
    bdsm::KeyChordSpec cs;
    cs.fs = 48000.0;
    cs.keys = 10;
    for (int k = 0; k < cs.keys; ++k) {
      cs.key[k] = bdsm::default_piano_key(108 - k, cs.fs);
      const int K = bdsm::substep_count(108 - k, cs.fs);
      cs.key[k].substeps = K >= 2 ? K : 0;
    }
    auto chord = std::make_unique<bdsm::KeyChord<T>>();
    bdsm::HeapArena arena(bdsm::KeyChord<T>::required_bytes(cs));
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
    std::vector<float> y(1152);
    for (int it = 0; it < 30; ++it) {
      for (int k = 0; k < cs.keys; ++k) REQUIRE(chord->strike_velocity(k, 127.0));
      chord->process(y.data(), 1152);
    }
    std::uint64_t runs = 0;
    std::uint64_t steps = 0;
    int max_runs = 0;
    for (int k = 0; k < cs.keys; ++k) {
      runs += chord->group(k).runs();
      steps += chord->group(k).active_steps();
      max_runs = std::max(max_runs, chord->group(k).max_runs());
    }
    INFO((sizeof(T) == 4 ? "float" : "double")
         << ": runs " << runs << " in " << steps << " active steps, max " << max_runs << " solves "
         << chord->cluster().substep_max_solves() << ", newton failures " << chord->newton_failures());
    if constexpr (sizeof(T) == 4) {
      CHECK(chord->newton_failures() * 50 <= steps);
      CHECK(runs < 3 * steps);
    } else {
      CHECK(chord->newton_failures() == 0);
      CHECK(2 * runs < 7 * steps);
    }
    CHECK(max_runs <= bdsm::SubstepGroup<T>::kMaxPasses);
    CHECK(chord->cluster().substep_max_solves() <= bdsm::SubstepGroup<T>::kMaxPasses);
  };
  run(double{});
  run(float{});
}
