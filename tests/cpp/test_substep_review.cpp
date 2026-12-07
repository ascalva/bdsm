// Review fixes of step A6 (ADR-0002 section 6): the reproductions of the confirmed defects, kept
// in the suite.
//   - Float runs are accepted by ADR-0001 5.4's joint tolerance (the rounding term in double, as
//     every host-rate contact meets it), at the motion the acceptance judged.
//   - A fast-thrown cluster on one segment has no Newton failure (ADR-0002 9.4's T3 row), also in
//     randomized runs.
//   - A step takes at most P_max host solves (ADR-0002 6.10's worst case), also when a contact
//     that is closable but not live starts the step; in float, where groups that start at a host
//     solve reach the cap, no rerun follows the P_max-th solve.
//   - The audit's least contact work is the least over every contact: the host-rate ones and
//     every group's, as a value and not only independent of the keys' order.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <random>

#include <catch2/catch_test_macros.hpp>

#include "pm/assemblies/key_chord.hpp"
#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/assemblies/substep_table.hpp"
#include "pm/rt/arena.hpp"

namespace {

template <class T>
struct Chord {
  std::unique_ptr<pm::HeapArena> arena;
  std::unique_ptr<pm::KeyChord<T>> chord;
};

template <class T>
Chord<T> make_chord(const pm::KeyChordSpec& cs) {
  Chord<T> c;
  c.arena = std::make_unique<pm::HeapArena>(pm::KeyChord<T>::required_bytes(cs));
  c.chord = std::make_unique<pm::KeyChord<T>>();
  REQUIRE(c.chord->init(*c.arena, cs) == pm::Status::ok);
  return c;
}

pm::KeyChordSpec chord_spec(std::initializer_list<int> notes, std::initializer_list<int> ks, int segment,
                            double fs = 48000.0) {
  pm::KeyChordSpec cs;
  cs.fs = fs;
  const int* k = ks.begin();
  for (const int note : notes) {
    const int i = cs.keys++;
    cs.key[i] = pm::default_piano_key(note, cs.fs);
    cs.key[i].substeps = *k++;
    cs.segment[i] = segment;
  }
  return cs;
}

// The six-key cluster of ADR-0002 9.4's T3 row ("50 and 100 m/s; chords and clusters on one
// segment"): the top keys C8, B7, A7, F#7, E7 and C#7 at K = 3, 5, 4, 2, 8 and 2 on segment 14 of
// the stand-in, felt lambda 1 s/m, thrown at 27-77 m/s with uneven unison onsets, in double.
struct ClusterRun {
  std::uint64_t failures = 0;
  int failing_steps = 0;  // steps in which some group's step counted as a Newton failure
  double balance = 0.0;
  int max_runs = 0;
  int max_solves = 0;
};

ClusterRun fast_cluster_run() {
  pm::KeyChordSpec cs;
  cs.fs = 48000.0;
  const int notes[6] = {108, 107, 105, 102, 100, 97};
  const int ks[6] = {3, 5, 4, 2, 8, 2};
  const double speed[6] = {40.664980554142304, 66.349367802663608, 77.361210924610091,
                           41.551921555603215, 27.409413970837171, 74.237830325085355};
  const double off[6][3] = {{0.0019412947718732726, 0.0017265436415226185, 0.0019730242988013854},
                            {0.00014096941751701945, 0.0015011065731560084, 0.00057941811989912931},
                            {0.0019135616412143243, 0.0018612432017880048, 0.00049857946379257669},
                            {0.00096319683769186318, 0.00084047936976314012, 0.000931649290385506},
                            {0.0013429302539966711, 0.00020959134323583002, 0.0016779103557899946},
                            {0.00029630422462774371, 0.0019553296704373602, 8.3564964733753172e-05}};
  cs.keys = 6;
  for (int k = 0; k < 6; ++k) {
    cs.key[k] = pm::default_piano_key(notes[k], cs.fs);
    cs.key[k].substeps = ks[k];
    cs.key[k].hammer.felt_lambda_s_m = 1.0;
    cs.segment[k] = 14;
  }
  Chord<double> c = make_chord<double>(cs);
  for (int k = 0; k < 6; ++k) {
    REQUIRE(cs.key[k].unison == 3);
    REQUIRE(c.chord->strike(k, speed[k]));
    for (int i = 0; i < 3; ++i) {  // uneven unison onsets: each string's gap widened
      const double d = c.chord->contact_cluster(k).contact_state(c.chord->contact_id(k, i)).compression;
      c.chord->contact_cluster(k).set_contact_compression(c.chord->contact_id(k, i), d - off[k][i]);
    }
  }
  ClusterRun r;
  float y = 0.0f;
  for (int n = 0; n < 400; ++n) {
    c.chord->process<true>(&y, 1);
    bool failed = false;
    for (int k = 0; k < 6; ++k) {
      r.max_runs = std::max(r.max_runs, c.chord->group(k).last_runs());
      failed = failed || c.chord->group(k).last_failed();
    }
    r.failing_steps += failed ? 1 : 0;
  }
  r.failures = c.chord->newton_failures();
  r.balance = c.chord->max_balance_error();
  r.max_solves = c.chord->cluster().substep_max_solves();
  return r;
}

// The laws of a step's runs at the motion the acceptance judged (the run's predicted motion
// superposed onto the latest host solve's vhat), against ADR-0001 5.4's joint tolerance: 1e-9 of
// the force (DESIGN.md) plus the rounding term 8 eps Phi' x_scale with eps of double, the
// tolerance every host-rate contact meets in every build. A step that misses it must count as a
// Newton failure (ADR-0002 6.5 item 6); those are counted apart.
struct Residuals {
  long steps = 0;      // active group steps not counted as Newton failures
  long misses = 0;     // ... whose laws miss 5.4's joint tolerance in some contact and sub-step
  long failed = 0;     // active group steps counted as Newton failures
  double worst = 0.0;  // the worst |F - Phi| / tolerance of the steps not counted
};

template <class T>
void judge(const pm::SubstepGroup<T>& g, Residuals& r) {
  if (!g.last_active()) return;
  if (g.last_failed()) {
    ++r.failed;
    return;
  }
  const pm::Cluster<T>& f = *g.fast();
  const double tau = 1.0 / f.fs();
  bool miss = false;
  for (int c = 0; c < f.contacts(); ++c) {
    const pm::SubstepContact& sc = g.run_contact(c);
    double off0 = 0.0;
    for (int i = 0; i < g.substeps(); ++i) {
      double off1 = 0.0;  // the superposition's compression offset after sub-step i
      for (int t = 0; t < sc.n_str; ++t) {
        const pm::SubstepString<T>& st = g.string(sc.str[t]);
        off1 = pm::fmadd(sc.coeff[t] * (st.vjudged - st.vrun), st.Y[sc.port[t]][i + 1], off1);
      }
      const double d0 = sc.xs[i] + off0;
      const double d1 = sc.xe[i] + off1;
      pm::ContactLaw::Eval ev;
      if (d0 > 0.0 || d1 > 0.0) ev = f.contact_law(c).eval(d0, d1, tau);
      const double x_scale = std::fabs(d0) + std::fabs(d1 - d0) + std::fabs(off0) + std::fabs(off1);
      const double tol = pm::fmadd(1e-9, std::fmax(std::fabs(sc.F[i]), pm::kContactTinyForce),
                                   8.0 * pm::kContactEps * ev.dphi * x_scale);
      const double res = std::fabs(sc.F[i] - ev.phi);
      if (!(res <= tol)) miss = true;
      r.worst = std::max(r.worst, res / tol);
      off0 = off1;
    }
  }
  ++r.steps;
  r.misses += miss ? 1 : 0;
}

// The suite's float chord (BM_TopChordFF's): the ten top keys at the selection table's K on one
// board, struck ff together every 24 ms while the strings ring, 30 times.
template <class T>
Residuals top_chord_residuals() {
  pm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = 10;
  for (int k = 0; k < cs.keys; ++k) {
    cs.key[k] = pm::default_piano_key(108 - k, cs.fs);
    const int K = pm::substep_count(108 - k, cs.fs);
    cs.key[k].substeps = K >= 2 ? K : 0;
  }
  Chord<T> c = make_chord<T>(cs);
  Residuals r;
  float y = 0.0f;
  for (int it = 0; it < 30; ++it) {
    for (int k = 0; k < cs.keys; ++k) REQUIRE(c.chord->strike_velocity(k, 127.0));
    for (int n = 0; n < 1152; ++n) {
      c.chord->process(&y, 1);
      for (int k = 0; k < cs.keys; ++k)
        if (cs.key[k].substeps > 0) judge(c.chord->group(k), r);
    }
  }
  return r;
}

// One key struck 20 times while it rings, from velocity 127 down by 5.
template <class T>
Residuals key_residuals(int note, int K) {
  pm::StringKeySpec s = pm::default_piano_key(note, 48000.0);
  s.substeps = K;
  pm::HeapArena arena(pm::StringKey<T>::required_bytes(s));
  auto key = std::make_unique<pm::StringKey<T>>();
  REQUIRE(key->init(arena, s) == pm::Status::ok);
  Residuals r;
  float y = 0.0f;
  for (int it = 0; it < 20; ++it) {
    REQUIRE(key->strike_velocity(127.0 - 5.0 * it));
    for (int n = 0; n < 1200; ++n) {
      key->process(&y, 1);
      judge(key->cluster().substep_group(0), r);
    }
  }
  return r;
}

}  // namespace

// ADR-0002 6.5 item 5 accepts a run only by ADR-0001 5.4's joint tolerance. In float the rounding
// term used to be built from float's epsilon, which accepted law residuals up to about 1e4 times
// 5.4's tolerance (|F - Phi| / F up to 1.3e-5) without counting a Newton failure. In float the
// solved flow moves by the runs' float rounding from run to run, so a contact can end its runs above
// 5.4's tolerance: that step counts as a Newton failure, which must stay rare (double: none).
TEST_CASE("Sub-stepping review: runs are accepted by ADR-0001 5.4's joint tolerance",
          "[substep][review][float]") {
  struct Case {
    const char* what;
    bool is_float;
    Residuals r;
  };
  const Case cases[] = {
      {"float chord of the top ten keys", true, top_chord_residuals<float>()},
      {"double chord of the top ten keys", false, top_chord_residuals<double>()},
      {"float C4 at K = 2", true, key_residuals<float>(60, 2)},
      {"float C7 at K = 2", true, key_residuals<float>(96, 2)},
      {"float C8 at K = 4", true, key_residuals<float>(108, 4)},
      {"double C8 at K = 4", false, key_residuals<double>(108, 4)},
  };
  for (const Case& c : cases) {
    INFO(c.what << ": " << c.r.misses << " of " << c.r.steps
                << " accepted contact steps miss 5.4's tolerance; worst residual / tolerance " << c.r.worst
                << "; " << c.r.failed << " counted as Newton failures");
    CHECK(c.r.steps > 100);
    CHECK(c.r.misses == 0);
    CHECK(c.r.worst <= 1.0);
    if (c.is_float)
      CHECK(c.r.failed * 1000 <= c.r.steps);
    else
      CHECK(c.r.failed == 0);
  }
}

// ADR-0002 9.4, T3: zero failures, balance below 1e-9 and at most P_max runs for "50 and 100 m/s;
// chords and clusters on one segment". The step that failed took five host solves: two groups
// still missed after P_max runs, because the cluster's first group to close started one solve late.
TEST_CASE("Sub-stepping review: a fast-thrown cluster on one segment (T3)", "[substep][review]") {
  const ClusterRun r = fast_cluster_run();
  INFO("failures " << r.failures << " in " << r.failing_steps << " steps, balance " << r.balance
                   << ", max runs " << r.max_runs << ", max host solves " << r.max_solves);
  CHECK(r.failures == 0);
  CHECK(r.balance < 1e-9);
  CHECK(r.max_runs <= pm::SubstepGroup<double>::kMaxPasses);
  CHECK(r.max_solves <= pm::SubstepGroup<double>::kMaxPasses);
}

// The six-key cluster of the test above, struck ten times per run with random speeds of 20-100 m/s
// and unison onsets spread over two host steps, in 8 runs of 4000 steps (48 and 96 kHz), in
// double: no Newton failure, at most P_max host solves per step and P_max runs per group, balance
// below 1e-9. At 6358b7c the same runs had 3 failing steps and 111 steps of P_max + 1 solves (a
// reduced form of the verification's 160,000-step sweep: 3 and 540 there, none and none now).
TEST_CASE("Sub-stepping review: randomized fast-thrown clusters on one segment", "[substep][review]") {
  std::mt19937 rng(11);
  const auto u = [&rng]() { return static_cast<double>(rng() >> 8) * 0x1.0p-24; };  // [0, 1), portable
  std::uint64_t failures = 0;
  int failing_steps = 0;
  int max_solves = 0;
  int over = 0;  // steps with more than P_max host solves
  int max_runs = 0;
  double balance = 0.0;
  for (int trial = 0; trial < 8; ++trial) {
    pm::KeyChordSpec cs;
    cs.fs = trial % 2 != 0 ? 96000.0 : 48000.0;
    const int notes[6] = {108, 107, 105, 102, 100, 97};
    const int ks[6] = {3, 5, 4, 2, 8, 2};
    cs.keys = 6;
    for (int k = 0; k < 6; ++k) {
      cs.key[k] = pm::default_piano_key(notes[k], cs.fs);
      cs.key[k].substeps = ks[k];
      cs.key[k].hammer.felt_lambda_s_m = 1.0;
      cs.segment[k] = 14;
    }
    pm::HeapArena arena(pm::KeyChord<double>::required_bytes(cs));
    auto chord = std::make_unique<pm::KeyChord<double>>();
    REQUIRE(chord->init(arena, cs) == pm::Status::ok);
    float y = 0.0f;
    for (int n = 0; n < 4000; ++n) {
      if (n % 400 == 0) {
        for (int k = 0; k < 6; ++k) {
          REQUIRE(chord->strike(k, 20.0 + 80.0 * u()));
          for (int i = 0; i < cs.key[k].unison; ++i) {
            const int id = chord->contact_id(k, i);
            const double d = chord->contact_cluster(k).contact_state(id).compression;
            chord->contact_cluster(k).set_contact_compression(id, d - 2.0 * u() * 50.0 / cs.fs);
          }
        }
      }
      const std::uint64_t f0 = chord->newton_failures();
      chord->process<true>(&y, 1);
      failing_steps += chord->newton_failures() != f0 ? 1 : 0;
      const int solves = chord->cluster().substep_last_solves();
      max_solves = std::max(max_solves, solves);
      over += solves > pm::SubstepGroup<double>::kMaxPasses ? 1 : 0;
      for (int k = 0; k < 6; ++k) max_runs = std::max(max_runs, chord->group(k).last_runs());
    }
    failures += chord->newton_failures();
    balance = std::max(balance, chord->max_balance_error());
  }
  INFO("failures " << failures << " in " << failing_steps << " steps, most host solves " << max_solves << " ("
                   << over << " steps over P_max), most runs " << max_runs << ", balance " << balance);
  CHECK(failures == 0);
  CHECK(max_solves <= pm::SubstepGroup<double>::kMaxPasses);
  CHECK(max_runs <= pm::SubstepGroup<double>::kMaxPasses);
  CHECK(balance < 1e-9);
}

// ADR-0002 6.10: "The new worst case per host sample, in a cluster where a sub-stepped component
// runs passes, becomes P_max host solves". A contact that is closable but not live when the step
// starts used to start running only after the step's first host solve, so its P_max runs took
// P_max + 1 solves. C8 (MIDI 108) at 96 kHz, one string, K = 3, felt with lambda = 1 s/m, four
// 100 m/s throws (ADR-0002 9.4's T3 range) with the onset at four phases of a host step.
TEST_CASE("Sub-stepping review: host solves per step at most P_max", "[substep][review]") {
  pm::StringKeySpec s = pm::default_piano_key(108, 96000.0);
  s.unison = 1;
  s.substeps = 3;
  s.hammer.felt_lambda_s_m = 1.0;
  pm::HeapArena arena(pm::StringKey<double>::required_bytes(s));
  auto key = std::make_unique<pm::StringKey<double>>();
  REQUIRE(key->init(arena, s) == pm::Status::ok);
  float y = 0.0f;
  int worst = 0;
  int worst_runs = 0;
  for (int ph = 0; ph < 4; ++ph) {  // four throws, the onset at 0, 1/4, 1/2, 3/4 of a host step
    REQUIRE(key->strike(100.0));
    key->contact_cluster().set_contact_compression(key->contact_id(0), -(2.0 + 0.25 * ph) * 100.0 / 96000.0);
    for (int n = 0; n < 480; ++n) {
      key->process(&y, 1);
      worst = std::max(worst, key->cluster().substep_last_solves());
      worst_runs = std::max(worst_runs, key->cluster().substep_group(0).last_runs());
    }
  }
  INFO("most host solves in one step " << worst << ", most runs " << worst_runs << ", failures "
                                       << key->newton_failures());
  CHECK(worst <= pm::SubstepGroup<double>::kMaxPasses);
  CHECK(worst_runs <= pm::SubstepGroup<double>::kMaxPasses);
  CHECK(key->newton_failures() == 0);
}

// ClusterAudit::contact_actual_dissipated_min is the least per-sub-step contact work of the step
// over every contact. With two sub-stepped keys and no host-rate contact it must not depend on the
// order the keys were added in: key 1 struck while key 0 is in contact, so in some steps one group
// has open sub-steps (work 0) while the other is in contact throughout (work > 0).
TEST_CASE("Sub-stepping review: the audit's least contact work is over every group", "[substep][review]") {
  const pm::KeyChordSpec xs = chord_spec({100, 96}, {3, 2}, -1);
  const pm::KeyChordSpec ys = chord_spec({96, 100}, {2, 3}, -1);
  Chord<double> x = make_chord<double>(xs);
  Chord<double> y = make_chord<double>(ys);
  float out = 0.0f;
  double worst = 0.0;
  int both = 0;
  for (int n = 0; n < 600; ++n) {
    if (n == 0) {
      REQUIRE(x.chord->strike_velocity(0, 127.0));  // note 100 first
      REQUIRE(y.chord->strike_velocity(1, 127.0));
    }
    if (n == 12) {
      REQUIRE(x.chord->strike_velocity(1, 127.0));  // then note 96, inside 100's contact
      REQUIRE(y.chord->strike_velocity(0, 127.0));
    }
    x.chord->process<true>(&out, 1);
    y.chord->process<true>(&out, 1);
    if (!(x.chord->group(0).last_active() && x.chord->group(1).last_active())) continue;
    ++both;
    const double a = x.chord->cluster().last_audit().contact_actual_dissipated_min;
    const double b = y.chord->cluster().last_audit().contact_actual_dissipated_min;
    const double scale = std::max({std::fabs(a), std::fabs(b), 1e-300});
    worst = std::max(worst, std::fabs(a - b) / scale);
  }
  INFO(both << " steps with both groups running; worst relative difference of the least work " << worst);
  REQUIRE(both > 0);
  CHECK(worst <= 1e-6);
}

namespace {

// Host solves per step against the runs that needed them (ADR-0002 6.10). A run follows a host
// solve only while solves are left (the solve cap), but a group's first run may follow the
// P_max-th solve or a later one (a contact first found closable there), and such a group runs
// once. So every solve past the P_max-th follows the first run of a different group that runs
// once: solves - P_max <= the groups with one run, in every step and whatever the rounding.
struct SolveCap {
  long steps = 0;
  long capped = 0;    // steps whose P_max-th solve left a group with runs to spare unaccepted
  long breaches = 0;  // steps with more solves past the P_max-th than groups with one run
  long over = 0;      // steps with more than P_max solves
  int max_solves = 0;
  int max_runs = 0;
};

template <class T>
void tally_solves(const pm::KeyChord<T>& chord, SolveCap& s) {
  constexpr int kMaxPasses = pm::SubstepGroup<T>::kMaxPasses;
  const int solves = chord.cluster().substep_last_solves();
  int once = 0;
  bool capped = false;
  for (int k = 0; k < chord.spec().keys; ++k) {
    if (chord.spec().key[k].substeps == 0) continue;
    const pm::SubstepGroup<T>& g = chord.group(k);
    s.max_runs = std::max(s.max_runs, g.last_runs());
    if (!g.last_active()) continue;
    once += g.last_runs() == 1 ? 1 : 0;
    // Judged unaccepted at the P_max-th solve with runs left: only the cap stops its next run.
    capped = capped || (solves == kMaxPasses && g.last_runs() < kMaxPasses && g.last_failed());
  }
  ++s.steps;
  s.capped += capped ? 1 : 0;
  s.breaches += solves - kMaxPasses > once ? 1 : 0;
  s.over += solves > kMaxPasses ? 1 : 0;
  s.max_solves = std::max(s.max_solves, solves);
}

// The randomized six-key cluster of the double test above (seed 11), in T.
template <class T>
SolveCap six_key_throws() {
  std::mt19937 rng(11);
  const auto u = [&rng]() { return static_cast<double>(rng() >> 8) * 0x1.0p-24; };
  SolveCap s;
  for (int trial = 0; trial < 8; ++trial) {
    pm::KeyChordSpec cs =
        chord_spec({108, 107, 105, 102, 100, 97}, {3, 5, 4, 2, 8, 2}, 14, trial % 2 != 0 ? 96000.0 : 48000.0);
    for (int k = 0; k < cs.keys; ++k) cs.key[k].hammer.felt_lambda_s_m = 1.0;
    Chord<T> c = make_chord<T>(cs);
    float y = 0.0f;
    for (int n = 0; n < 4000; ++n) {
      if (n % 400 == 0) {
        for (int k = 0; k < cs.keys; ++k) {
          REQUIRE(c.chord->strike(k, 20.0 + 80.0 * u()));
          for (int i = 0; i < cs.key[k].unison; ++i) {
            const int id = c.chord->contact_id(k, i);
            const double d = c.chord->contact_cluster(k).contact_state(id).compression;
            c.chord->contact_cluster(k).set_contact_compression(id, d - 2.0 * u() * 50.0 / cs.fs);
          }
        }
      }
      c.chord->process(&y, 1);
      tally_solves(*c.chord, s);
    }
  }
  return s;
}

// Six sub-stepped keys and two at the host rate on segment 14 (felt lambda 1 s/m), 48 and 96 kHz:
// every 7 steps a random key is thrown at 1-61 m/s or its contacts' compressions are set at random
// (a restrike in contact or a sudden release), so that the solved flow departs from the
// extrapolated one and groups start at a host solve.
template <class T>
SolveCap restrikes_and_releases() {
  std::mt19937 rng(3);
  const auto u = [&rng]() { return static_cast<double>(rng() >> 8) * 0x1.0p-24; };
  SolveCap s;
  for (int trial = 0; trial < 8; ++trial) {
    pm::KeyChordSpec cs = chord_spec({108, 107, 105, 102, 100, 97, 93, 91}, {3, 5, 4, 2, 8, 2, 0, 0}, 14,
                                     trial % 2 != 0 ? 96000.0 : 48000.0);
    for (int k = 0; k < cs.keys; ++k) cs.key[k].hammer.felt_lambda_s_m = 1.0;
    Chord<T> c = make_chord<T>(cs);
    float y = 0.0f;
    for (int n = 0; n < 4000; ++n) {
      if (n % 7 == 0) {
        const int k = static_cast<int>(u() * 8.0) % 8;
        if (u() < 0.5) {
          REQUIRE(c.chord->strike(k, 1.0 + 60.0 * u()));
        } else {
          for (int i = 0; i < cs.key[k].unison; ++i)
            c.chord->contact_cluster(k).set_contact_compression(c.chord->contact_id(k, i),
                                                                (u() - 0.7) * 2e-4);
        }
      }
      c.chord->process(&y, 1);
      tally_solves(*c.chord, s);
    }
  }
  return s;
}

void check_solve_cap(const SolveCap& s) {
  INFO(s.steps << " steps, " << s.capped << " held at the cap, " << s.breaches
               << " with more solves past P_max than groups run once; most solves " << s.max_solves << " ("
               << s.over << " steps over P_max), most runs " << s.max_runs);
  CHECK(s.capped > 0);  // the case the cap decides occurs
  CHECK(s.breaches == 0);
  CHECK(s.max_runs <= pm::SubstepGroup<float>::kMaxPasses);
}

}  // namespace

// ADR-0002 6.10's worst case per host sample, P_max host solves, rests on the solve cap of e492d81:
// a run follows a host solve only while solves are left. Float is where the cap decides: there a
// group can still miss 5.4's tolerance at the P_max-th solve with runs to spare (it started at a
// host solve, or the later solves moved its flow), and without the cap it ran again and the host
// was solved once or twice more. The suite's other solve counts are in double, or of throws where
// every group runs from the step's start, and none sees the cap removed. These float runs do:
// without it (final_run = runs >= P_max) 54 and 78 steps took more than P_max solves, at most 6, and
// 45 and 37 breach the bound above (with the last solve at P_max + 1 instead: 45 and 36); with it,
// the cap holds 69 and 75 steps and none breaches the bound (none takes more than P_max solves).
TEST_CASE("Sub-stepping review: the solve cap in float, randomized clusters", "[substep][review][float]") {
  check_solve_cap(six_key_throws<float>());
}

TEST_CASE("Sub-stepping review: the solve cap in float, restrikes and releases", "[substep][review][float]") {
  check_solve_cap(restrikes_and_releases<float>());
}

namespace {

// The least per-sub-step contact work F (d1 - d0) - (V(d1) - V(d0)) of a group's last step at the
// committed motion (its last run superposed onto the committed vhat), as substep_active_commit
// books it; an idle group's contacts stay open and count 0.
double group_least_work(const pm::SubstepGroup<double>& g) {
  if (!g.last_active()) return 0.0;
  const pm::Cluster<double>& f = *g.fast();
  const double tau = 1.0 / f.fs();
  double least = 0.0;
  bool first = true;
  for (int c = 0; c < f.contacts(); ++c) {
    const pm::SubstepContact& sc = g.run_contact(c);
    double off0 = 0.0;
    for (int i = 0; i < g.substeps(); ++i) {
      double off1 = 0.0;
      for (int t = 0; t < sc.n_str; ++t) {
        const pm::SubstepString<double>& st = g.string(sc.str[t]);
        off1 = pm::fmadd(sc.coeff[t] * (st.vhat - st.vrun), st.Y[sc.port[t]][i + 1], off1);
      }
      const double d0 = sc.d[i] + off0;
      const double d1 = sc.d[i + 1] + off1;
      pm::ContactLaw::Eval ev;
      if (d0 > 0.0 || d1 > 0.0) ev = f.contact_law(c).eval(d0, d1, tau);
      const double w = (sc.F[i] - ev.fe) * (d1 - d0);
      least = first ? w : std::fmin(least, w);
      first = false;
      off0 = off1;
    }
  }
  return least;
}

struct LeastWork {
  int running = 0;        // steps with a running group
  int groups_differ = 0;  // two running groups' least work differ, the lower the step's least
  int idle_decides = 0;   // an idle group's 0 is the least: every other contact's least is positive
  int host_decides = 0;   // the host-rate contacts' least is below every group's
  double worst = 0.0;     // the worst |audit - least| / scale
};

// Keys 0-2 sub-stepped and struck at steps 0, 12, 20 and 400 (key 1 again); a fourth key, if any,
// at the host rate and struck at step 30. Each step's ClusterAudit::contact_actual_dissipated_min
// against the least recomputed over the host-rate contacts (from their states before and after
// the step, as apply_phase books them) and every group's sub-steps.
LeastWork least_work_run(const pm::KeyChordSpec& cs) {
  constexpr double kInf = std::numeric_limits<double>::infinity();
  Chord<double> c = make_chord<double>(cs);
  const pm::Cluster<double>& host = c.chord->cluster();
  const int unison = cs.keys > 3 ? cs.key[3].unison : 0;
  REQUIRE(host.contacts() == unison);  // the host-rate key's contacts are the host's
  LeastWork r;
  float y = 0.0f;
  for (int n = 0; n < 900; ++n) {
    if (n == 0) REQUIRE(c.chord->strike_velocity(0, 127.0));
    if (n == 12) REQUIRE(c.chord->strike_velocity(1, 127.0));
    if (n == 20) REQUIRE(c.chord->strike_velocity(2, 90.0));
    if (n == 30 && unison > 0) REQUIRE(c.chord->strike_velocity(3, 110.0));
    if (n == 400) REQUIRE(c.chord->strike_velocity(1, 60.0));
    double d_prev[pm::KeyChord<double>::kMaxUnison] = {};
    for (int i = 0; i < unison; ++i) d_prev[i] = host.contact_state(c.chord->contact_id(3, i)).compression;
    c.chord->process<true>(&y, 1);
    double host_least = kInf;
    for (int i = 0; i < unison; ++i) {
      const int id = c.chord->contact_id(3, i);
      const pm::ContactState s = host.contact_state(id);
      const double d0 = d_prev[i];
      const double d1 = s.compression;
      const pm::ContactLaw::Eval ev = host.contact_law(id).eval(d0, d1, 1.0 / host.fs());
      host_least = std::fmin(host_least, (s.force - ev.fe) * (d1 - d0));
    }
    double groups = kInf;  // the least over the groups
    double run_lo = kInf;  // ... over the running groups
    double run_hi = -kInf;
    bool idle = false;
    double scale = host_least < kInf ? std::fabs(host_least) : 0.0;
    for (int k = 0; k < 3; ++k) {
      const pm::SubstepGroup<double>& g = c.chord->group(k);
      const double w = group_least_work(g);
      groups = std::fmin(groups, w);
      scale = std::fmax(scale, std::fabs(w));
      if (g.last_active()) {
        run_lo = std::fmin(run_lo, w);
        run_hi = std::fmax(run_hi, w);
      } else {
        idle = true;
      }
    }
    const double least = std::fmin(host_least, groups);
    const double others = std::fmin(host_least, run_lo);  // every contact's least but the idle groups'
    r.running += run_lo < kInf ? 1 : 0;
    r.groups_differ += run_lo < run_hi && run_lo == least ? 1 : 0;
    r.idle_decides += idle && others < kInf && others > 0.0 ? 1 : 0;
    r.host_decides += host_least < groups ? 1 : 0;
    const double got = host.last_audit().contact_actual_dissipated_min;
    r.worst = std::fmax(r.worst, std::fabs(got - least) / std::fmax(scale, 1e-300));
  }
  return r;
}

}  // namespace

// ClusterAudit::contact_actual_dissipated_min is the least per-sub-step contact work of the step
// over every contact: the host-rate ones and every group's, an idle group's open contacts counting
// 0. The order test above cannot see a booking that both orders share: the groups' largest least
// work in place of their least, an idle group left out, or the first group overwriting the
// host-rate contacts' least; each can hide a contact's negative work. Here the value itself is
// recomputed, with E7, C7 and G7 sub-stepped (K = 3, 2 and 4) and G6 at the host rate, and without
// G6; in some step the least comes from each of those sources.
TEST_CASE("Sub-stepping review: the audit's least contact work is the least over every contact",
          "[substep][review]") {
  const LeastWork a = least_work_run(chord_spec({100, 96, 103, 91}, {3, 2, 4, 0}, -1));
  const LeastWork b = least_work_run(chord_spec({100, 96, 103}, {3, 2, 4}, -1));
  for (const LeastWork* r : {&a, &b}) {
    INFO((r == &a ? "with G6 at the host rate: " : "sub-stepped keys only: ")
         << r->running << " steps with a running group; the least from a running group below another "
         << r->groups_differ << ", from an idle group " << r->idle_decides << ", from the host-rate contacts "
         << r->host_decides << "; worst |audit - least| / scale " << r->worst);
    CHECK(r->running > 0);
    CHECK(r->worst <= 1e-9);
  }
  CHECK(a.groups_differ > 0);
  CHECK(a.idle_decides > 0);
  CHECK(a.host_decides > 0);
  CHECK(b.groups_differ > 0);
}
