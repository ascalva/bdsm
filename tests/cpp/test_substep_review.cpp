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
// And the verification's test gaps, each a mutant the suite let survive (from the verifiers'
// probes):
//   - Every contact compression follows the hammer and string geometry through the idle path,
//     the runs and the superposition (the idle path's boundary term, the hammer's position).
//   - A step whose inner solve fell back is committed once vhat has converged (ADR-0002 6.5 item 6).
//   - A step counts one Newton failure however many host solves its passes take.
//   - A group whose contact first becomes closable at a host solve starts there, and its contact
//     really closes in that step (the late start).
// And the early survivors of A6's fix round 2 that a test can see (the A6 review, 2026-12-08):
//   - The audit's gross work covers a running group's ports (the balance's scale).
//   - A run that starts the step starts at the extrapolated flow 2 vhat(n-1) - vhat(n-2).
//   - A rerun starts its contact solves at the previous run's forces (6.5 item 5's warm starts).
//   - A contact's committed rate (ContactState::rate) is the committed motion's.
// The step reviewed here is the one that solves a touch together with the bridge, in several runs where it
// has to: the keys' strings carry no added partial (StringKeySpec::added_partial, ADR-0016), but for the
// cases on what a contact books, which are run on both.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <random>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/rt/arena.hpp"

namespace {

template <class T>
struct Chord {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::KeyChord<T>> chord;
};

template <class T>
Chord<T> make_chord(bdsm::KeyChordSpec cs) {
  for (int k = 0; k < cs.keys; ++k) cs.key[k].added_partial = false;
  Chord<T> c;
  c.arena = std::make_unique<bdsm::HeapArena>(bdsm::KeyChord<T>::required_bytes(cs));
  c.chord = std::make_unique<bdsm::KeyChord<T>>();
  REQUIRE(c.chord->init(*c.arena, cs) == bdsm::Status::ok);
  return c;
}

bdsm::KeyChordSpec chord_spec(std::initializer_list<int> notes, std::initializer_list<int> ks, int segment,
                              double fs = 48000.0) {
  bdsm::KeyChordSpec cs;
  cs.fs = fs;
  const int* k = ks.begin();
  for (const int note : notes) {
    const int i = cs.keys++;
    cs.key[i] = bdsm::default_piano_key(note, cs.fs);
    cs.key[i].substeps = *k++;
    cs.segment[i] = segment;
  }
  return cs;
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

/// |F - Phi| over its tolerance, the worst of the last step's contacts and sub-steps, whether the step was
/// accepted or counted as a Newton failure.
template <class T>
double worst_residual(const bdsm::SubstepGroup<T>& g) {
  const bdsm::Cluster<T>& f = *g.fast();
  const double tau = 1.0 / f.fs();
  double worst = 0.0;
  for (int c = 0; c < f.contacts(); ++c) {
    const bdsm::SubstepContact& sc = g.run_contact(c);
    double off0 = 0.0;
    for (int i = 0; i < g.substeps(); ++i) {
      double off1 = 0.0;  // the superposition's compression offset after sub-step i
      for (int t = 0; t < sc.n_str; ++t) {
        const bdsm::SubstepString<T>& st = g.string(sc.str[t]);
        off1 = bdsm::fmadd(sc.coeff[t] * (st.vjudged - st.vrun), st.Y[sc.port[t]][i + 1], off1);
      }
      const double d0 = sc.xs[i] + off0;
      const double d1 = sc.xe[i] + off1;
      bdsm::ContactLaw::Eval ev;
      if (d0 > 0.0 || d1 > 0.0) ev = f.contact_law(c).eval(d0, d1, tau);
      const double x_scale = std::fabs(d0) + std::fabs(d1 - d0) + std::fabs(off0) + std::fabs(off1);
      const double tol = bdsm::fmadd(1e-9, std::fmax(std::fabs(sc.F[i]), bdsm::kContactTinyForce),
                                     8.0 * bdsm::kContactEps * ev.dphi * x_scale);
      worst = std::max(worst, std::fabs(sc.F[i] - ev.phi) / tol);
      off0 = off1;
    }
  }
  return worst;
}

template <class T>
void judge(const bdsm::SubstepGroup<T>& g, Residuals& r) {
  if (!g.last_active()) return;
  if (g.last_failed()) {
    ++r.failed;
    return;
  }
  const double worst = worst_residual(g);
  ++r.steps;
  r.misses += worst <= 1.0 ? 0 : 1;
  r.worst = std::max(r.worst, worst);
}

// The six-key cluster of ADR-0002 9.4's T3 row ("50 and 100 m/s; chords and clusters on one
// segment"): the top keys C8, B7, A7, F#7, E7 and C#7 at K = 3, 5, 4, 2, 8 and 2 on segment 14 of
// the stand-in, felt lambda 1 s/m, thrown at 27-77 m/s with uneven unison onsets, in double.
struct ClusterRun {
  std::uint64_t failures = 0;
  int failing_steps = 0;    // steps in which some group's step counted as a Newton failure
  double worst_miss = 0.0;  // the largest residual of such a step over its tolerance
  double balance = 0.0;
  int max_runs = 0;
  int max_solves = 0;
};

ClusterRun fast_cluster_run() {
  bdsm::KeyChordSpec cs;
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
    cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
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
      if (c.chord->group(k).last_failed()) {
        failed = true;
        r.worst_miss = std::max(r.worst_miss, worst_residual(c.chord->group(k)));
      }
    }
    r.failing_steps += failed ? 1 : 0;
  }
  r.failures = c.chord->newton_failures();
  r.balance = c.chord->max_balance_error();
  r.max_solves = c.chord->cluster().substep_max_solves();
  return r;
}

// The suite's float chord (BM_TopChordFF's): the ten top keys at the selection table's K on one
// board, struck ff together every 24 ms while the strings ring, 30 times.
template <class T>
Residuals top_chord_residuals() {
  bdsm::KeyChordSpec cs;
  cs.fs = 48000.0;
  cs.keys = 10;
  for (int k = 0; k < cs.keys; ++k) {
    cs.key[k] = bdsm::default_piano_key(108 - k, cs.fs);
    const int K = bdsm::substep_count(108 - k, cs.fs);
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
  bdsm::StringKeySpec s = bdsm::default_piano_key(note, 48000.0);
  s.substeps = K;
  s.added_partial = false;
  bdsm::HeapArena arena(bdsm::StringKey<T>::required_bytes(s));
  auto key = std::make_unique<bdsm::StringKey<T>>();
  REQUIRE(key->init(arena, s) == bdsm::Status::ok);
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
// term used to be built from float's epsilon, which accepted law residuals far above 5.4's
// tolerance without counting a Newton failure. In this test's float scenes at 6358b7c: up to 1.3e4
// times it at forces above 1e-6 N (|F - Phi| / F up to 1.3e-5) and 1e6 times at a C4 contact onset
// of 2e-11 N (|F - Phi| / F 1e-3); in fast-thrown clusters, up to 1.5e8 times (0.48 N; PROGRESS.md,
// the A6 verification fixes' round 3). In float the solved flow moves by the runs' float rounding
// from run to run, so a contact can end its runs above 5.4's tolerance: that step counts as a Newton
// failure, which must stay rare (double: none; float: 56 of the chord's 6065 with the treble's hard felts
// of 2026-12-24, at most one in 50 asked).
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
      CHECK(c.r.failed * 50 <= c.r.steps);
    else
      CHECK(c.r.failed == 0);
  }
}

// ADR-0002 9.4, T3: balance below 1e-9 and at most P_max runs for "50 and 100 m/s; chords and clusters on
// one segment", and next to no step that misses the last pass's 1e-9 of the force. The step that failed
// once took five host solves: two groups still missed after P_max runs, because the cluster's first group to
// close started one solve late. With the strings' ends at their level (bridge_end_level, 2026-12-23) the
// passes converge a little more slowly, and one of this scene's 400 steps missed, by 1.8 times, until the
// strike points of the same day. With those none does.
TEST_CASE("Sub-stepping review: a fast-thrown cluster on one segment (T3)", "[substep][review]") {
  const ClusterRun r = fast_cluster_run();
  INFO("failures " << r.failures << " in " << r.failing_steps << " steps, by up to " << r.worst_miss
                   << " times the tolerance, balance " << r.balance << ", max runs " << r.max_runs
                   << ", max host solves " << r.max_solves);
  CHECK(r.failures <= 1);
  CHECK(r.worst_miss <= 10.0);
  CHECK(r.balance < 1e-9);
  CHECK(r.max_runs <= bdsm::SubstepGroup<double>::kMaxPasses);
  CHECK(r.max_solves <= bdsm::SubstepGroup<double>::kMaxPasses);
}

// The six-key cluster of the test above, struck ten times per run with random speeds of 20-100 m/s
// and unison onsets spread over two host steps, in 8 runs of 4000 steps (48 and 96 kHz), in
// double: at most P_max host solves per step and P_max runs per group, balance below 1e-9, and at most one
// step in 10,000 that misses the last pass's 1e-9 of the force, none by ten times. (Over 160,000 steps, 40
// runs, none misses on today's data. With the strings' ends at their level, 2026-12-23, and the hammers still
// at 1/8 of every string 5 did, by up to 5.8 times, all in the top key, so the bounds leave room for the next
// table. A fifth pass would have caught them all. Blows of 1 to 7 m/s, what a hand can make, never needed it:
// in 60,000 steps of ten keys and of six on one segment every one was within 1e-12 after four.) At 6358b7c
// the same runs had 3 failing steps and 111 steps of P_max + 1 solves.
TEST_CASE("Sub-stepping review: randomized fast-thrown clusters on one segment", "[substep][review]") {
  std::mt19937 rng(11);
  const auto u = [&rng]() { return static_cast<double>(rng() >> 8) * 0x1.0p-24; };  // [0, 1), portable
  std::uint64_t failures = 0;
  int failing_steps = 0;
  int max_solves = 0;
  int over = 0;  // steps with more than P_max host solves
  int max_runs = 0;
  double balance = 0.0;
  double worst_miss = 0.0;  // the largest residual of a failing step over its tolerance
  for (int trial = 0; trial < 8; ++trial) {
    bdsm::KeyChordSpec cs;
    cs.fs = trial % 2 != 0 ? 96000.0 : 48000.0;
    const int notes[6] = {108, 107, 105, 102, 100, 97};
    const int ks[6] = {3, 5, 4, 2, 8, 2};
    cs.keys = 6;
    for (int k = 0; k < 6; ++k) {
      cs.key[k] = bdsm::default_piano_key(notes[k], cs.fs);
      cs.key[k].substeps = ks[k];
      cs.key[k].added_partial = false;
      cs.key[k].hammer.felt_lambda_s_m = 1.0;
      cs.segment[k] = 14;
    }
    bdsm::HeapArena arena(bdsm::KeyChord<double>::required_bytes(cs));
    auto chord = std::make_unique<bdsm::KeyChord<double>>();
    REQUIRE(chord->init(arena, cs) == bdsm::Status::ok);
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
      over += solves > bdsm::SubstepGroup<double>::kMaxPasses ? 1 : 0;
      for (int k = 0; k < 6; ++k) {
        const bdsm::SubstepGroup<double>& g = chord->group(k);
        max_runs = std::max(max_runs, g.last_runs());
        if (g.last_active() && g.last_failed()) worst_miss = std::max(worst_miss, worst_residual(g));
      }
    }
    failures += chord->newton_failures();
    balance = std::max(balance, chord->max_balance_error());
  }
  INFO("failures " << failures << " in " << failing_steps << " steps, by up to " << worst_miss
                   << " times the tolerance, most host solves " << max_solves << " (" << over
                   << " steps over P_max), most runs " << max_runs << ", balance " << balance);
  CHECK(failing_steps <= 3);
  CHECK(worst_miss <= 10.0);
  CHECK(max_solves <= bdsm::SubstepGroup<double>::kMaxPasses);
  CHECK(max_runs <= bdsm::SubstepGroup<double>::kMaxPasses);
  CHECK(balance < 1e-9);
}

// ADR-0002 6.10: "The new worst case per host sample, in a cluster where a sub-stepped component
// runs passes, becomes P_max host solves". A contact that is closable but not live when the step
// starts used to start running only after the step's first host solve, so its P_max runs took
// P_max + 1 solves. C8 (MIDI 108) at 96 kHz, one string, K = 3, felt with lambda = 1 s/m, four
// 100 m/s throws (ADR-0002 9.4's T3 range) with the onset at four phases of a host step.
TEST_CASE("Sub-stepping review: host solves per step at most P_max", "[substep][review]") {
  bdsm::StringKeySpec s = bdsm::default_piano_key(108, 96000.0);
  s.unison = 1;
  s.substeps = 3;
  s.hammer.felt_lambda_s_m = 1.0;
  bdsm::HeapArena arena(bdsm::StringKey<double>::required_bytes(s));
  auto key = std::make_unique<bdsm::StringKey<double>>();
  REQUIRE(key->init(arena, s) == bdsm::Status::ok);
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
  CHECK(worst <= bdsm::SubstepGroup<double>::kMaxPasses);
  CHECK(worst_runs <= bdsm::SubstepGroup<double>::kMaxPasses);
  CHECK(key->newton_failures() == 0);
}

// ClusterAudit::contact_actual_dissipated_min is the least per-sub-step contact work of the step
// over every contact. With two sub-stepped keys and no host-rate contact it must not depend on the
// order the keys were added in: key 1 struck while key 0 is in contact, so in some steps one group
// has open sub-steps (work 0) while the other is in contact throughout (work > 0).
TEST_CASE("Sub-stepping review: the audit's least contact work is over every group", "[substep][review]") {
  const bdsm::KeyChordSpec xs = chord_spec({100, 96}, {3, 2}, -1);
  const bdsm::KeyChordSpec ys = chord_spec({96, 100}, {2, 3}, -1);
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
void tally_solves(const bdsm::KeyChord<T>& chord, SolveCap& s) {
  constexpr int kMaxPasses = bdsm::SubstepGroup<T>::kMaxPasses;
  const int solves = chord.cluster().substep_last_solves();
  int once = 0;
  bool capped = false;
  for (int k = 0; k < chord.spec().keys; ++k) {
    if (chord.spec().key[k].substeps == 0) continue;
    const bdsm::SubstepGroup<T>& g = chord.group(k);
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
    bdsm::KeyChordSpec cs =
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
    bdsm::KeyChordSpec cs = chord_spec({108, 107, 105, 102, 100, 97, 93, 91}, {3, 5, 4, 2, 8, 2, 0, 0}, 14,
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
  CHECK(s.max_runs <= bdsm::SubstepGroup<float>::kMaxPasses);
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
double group_least_work(const bdsm::SubstepGroup<double>& g) {
  if (!g.last_active()) return 0.0;
  const bdsm::Cluster<double>& f = *g.fast();
  const double tau = 1.0 / f.fs();
  double least = 0.0;
  bool first = true;
  for (int c = 0; c < f.contacts(); ++c) {
    const bdsm::SubstepContact& sc = g.run_contact(c);
    double off0 = 0.0;
    for (int i = 0; i < g.substeps(); ++i) {
      double off1 = 0.0;
      for (int t = 0; t < sc.n_str; ++t) {
        const bdsm::SubstepString<double>& st = g.string(sc.str[t]);
        off1 = bdsm::fmadd(sc.coeff[t] * (st.vhat - st.vrun), st.Y[sc.port[t]][i + 1], off1);
      }
      const double d0 = sc.d[i] + off0;
      const double d1 = sc.d[i + 1] + off1;
      bdsm::ContactLaw::Eval ev;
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
LeastWork least_work_run(const bdsm::KeyChordSpec& cs) {
  constexpr double kInf = std::numeric_limits<double>::infinity();
  Chord<double> c = make_chord<double>(cs);
  const bdsm::Cluster<double>& host = c.chord->cluster();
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
    double d_prev[bdsm::KeyChord<double>::kMaxUnison] = {};
    for (int i = 0; i < unison; ++i) d_prev[i] = host.contact_state(c.chord->contact_id(3, i)).compression;
    c.chord->process<true>(&y, 1);
    double host_least = kInf;
    for (int i = 0; i < unison; ++i) {
      const int id = c.chord->contact_id(3, i);
      const bdsm::ContactState s = host.contact_state(id);
      const double d0 = d_prev[i];
      const double d1 = s.compression;
      const bdsm::ContactLaw::Eval ev = host.contact_law(id).eval(d0, d1, 1.0 / host.fs());
      host_least = std::fmin(host_least, (s.force - ev.fe) * (d1 - d0));
    }
    double groups = kInf;  // the least over the groups
    double run_lo = kInf;  // ... over the running groups
    double run_hi = -kInf;
    bool idle = false;
    double scale = host_least < kInf ? std::fabs(host_least) : 0.0;
    for (int k = 0; k < 3; ++k) {
      const bdsm::SubstepGroup<double>& g = c.chord->group(k);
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

// ---- The verification's test gaps: mutants of cluster_substep.hpp the suite let survive.

namespace {

template <class T>
struct Key {
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::StringKey<T>> key;
};

template <class T>
Key<T> make_key(int note, double fs, int unison, int substeps, bool added = false) {
  bdsm::StringKeySpec s = bdsm::default_piano_key(note, fs);
  s.unison = unison;
  s.substeps = substeps;
  s.added_partial = added;
  Key<T> k;
  k.arena = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<T>::required_bytes(s));
  k.key = std::make_unique<bdsm::StringKey<T>>();
  REQUIRE(k.key->init(*k.arena, s) == bdsm::Status::ok);
  return k;
}

// Contact c's compression from the geometry: the hammer's port displacement (row coefficient 1)
// plus, per string term, coeff (sum_n w_n q_n + psi u_b), u_b the string's host-rate boundary
// displacement (the slow record's).
template <class T>
double geometric_compression(const bdsm::StringKey<T>& key, int c) {
  const bdsm::SubstepGroup<T>& g = key.cluster().substep_group(0);
  const bdsm::SubstepContact& sc = g.run_contact(c);
  double d = key.hammer().port_displacement(0);
  for (int t = 0; t < sc.n_str; ++t) {
    const bdsm::SubstepString<T>& st = g.string(sc.str[t]);
    const bdsm::CBString<T>& s = key.string(st.fast / 2, st.fast % 2);
    d += sc.coeff[t] * (s.bank().port_displacement(sc.port[t]) + s.psi(sc.port[t]) * st.slow.u_b);
  }
  return d;
}

}  // namespace

// A contact's compression is carried as a state of its own (Cluster's ContactSlot::d), advanced by
// increments: the fast solve's in a run, the K-step response's offset in the superposition, and in
// the idle path the hammer's T v plus each string port's displacement change, its modes' and its
// boundary's psi T vhat. Those increments must add up to the geometry they stand for: the hammer's
// position against the strings' port displacements with their boundary's u_b. In double, every
// host step of strikes, a restrike in contact and the strings ringing after the hammer is caught
// (the idle path), at K = 2, 3, 5 and 8, 48 and 96 kHz, unison 1 and 3, without the added partial and
// with it (whose levers move the compression by psi's share over the step, not in each sub-step): the
// drift from the
// geometry stays within 1e-12 of the largest compression, from each strike to the catch. The idle
// path without psi T vhat drifted by the boundary's motion, and the idle map or a rerun's restore
// that moves the hammer wrongly by its velocity; no other test sees the hammer's position, which
// no force depends on (the contact carries its own compression).
TEST_CASE("Sub-stepping verification: contact compressions follow the hammer and string geometry",
          "[substep][review][verify]") {
  double worst = 0.0;
  long checked = 0;
  long idle_checked = 0;
  long rerun_checked = 0;
  for (int note : {96, 108}) {
    for (int unison : {1, 3}) {
      for (int K : {2, 3, 5, 8, -2, -3, -5, -8}) {  // -K: K sub-steps, with the added partial
        for (double fs : {48000.0, 96000.0}) {
          Key<double> k = make_key<double>(note, fs, unison, std::abs(K), K < 0);
          const bdsm::Cluster<double>& fc = k.key->contact_cluster();
          const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
          double off[bdsm::StringKeySpec::kMaxUnison] = {};
          bool based = false;
          double scale = 1e-3;
          float y = 0.0f;
          for (int n = 0; n < 2400; ++n) {
            const bool strike = n == 0 || n == 1200 || n == 1210;  // the third inside the second's contact
            if (strike) {
              REQUIRE(k.key->strike_velocity(n == 1210 ? 40.0 : 127.0));
              based = false;  // strike() moves the compression: a new baseline
            }
            const double hq0 = k.key->hammer().position(0);
            const double hv0 = k.key->hammer().velocity(0);
            if (!based) {
              for (int c = 0; c < unison; ++c)
                off[c] =
                    fc.contact_state(k.key->contact_id(c)).compression - geometric_compression(*k.key, c);
              based = true;
            }
            k.key->process(&y, 1);
            if (k.key->hammer().position(0) == 0.0 && k.key->hammer().velocity(0) == 0.0 &&
                (hq0 != 0.0 || hv0 != 0.0)) {
              based = false;  // the backcheck caught the hammer and reset its position: a new baseline
              continue;
            }
            for (int c = 0; c < unison; ++c) {
              const double d = fc.contact_state(k.key->contact_id(c)).compression;
              scale = std::max(scale, std::fabs(d));
              worst = std::max(worst, std::fabs(d - geometric_compression(*k.key, c) - off[c]) / scale);
              ++checked;
              idle_checked += g.last_active() ? 0 : 1;
              rerun_checked += g.last_runs() > 1 ? 1 : 0;
            }
          }
        }
      }
    }
  }
  INFO(checked << " contact steps (" << idle_checked << " idle, " << rerun_checked
               << " with reruns); worst drift from the geometry / largest compression " << worst);
  CHECK(idle_checked > 10000);
  CHECK(rerun_checked > 1000);
  CHECK(worst <= 1e-12);
}

// ADR-0002 6.5 item 6: a step whose inner solve fell back counts as a Newton failure and "is
// committed once vhat has converged to 1e-12 relative ... or after P_max passes". With the fast
// cluster's scalar solves capped at one iteration (a testing aid), C7 at K = 4: some failing steps
// are committed before their P_max-th run, each with its last run held at the solved flow to 1e-12.
// With the fallback ignored, every failing step ran P_max times.
TEST_CASE("Sub-stepping verification: a fallback step is committed once vhat has converged",
          "[substep][review][verify]") {
  Key<double> k = make_key<double>(96, 48000.0, 1, 4);
  k.key->contact_cluster().set_scalar_iteration_limit(1);
  REQUIRE(k.key->strike_velocity(127.0));
  const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
  float y = 0.0f;
  long failing = 0;
  long early = 0;
  double worst_dv = 0.0;
  for (int n = 0; n < 1200; ++n) {
    k.key->process(&y, 1);
    if (!(g.last_active() && g.last_failed())) continue;
    ++failing;
    if (g.last_runs() >= bdsm::SubstepGroup<double>::kMaxPasses) continue;
    ++early;  // committed before P_max runs: only a converged vhat allows it
    for (int s = 0; s < g.strings(); ++s) {
      const bdsm::SubstepString<double>& st = g.string(s);
      const double scale = std::max(std::fabs(st.vjudged), std::fabs(st.vrun));
      worst_dv = std::max(worst_dv, std::fabs(st.vjudged - st.vrun) / std::max(scale, 1e-300));
    }
  }
  INFO(failing << " failing steps, " << early << " committed before P_max runs; worst |vhat - vrun| / |vhat| "
               << worst_dv);
  REQUIRE(failing > 0);
  CHECK(early > 0);
  CHECK(worst_dv <= 1e-12);
  CHECK(g.failures() == k.key->newton_failures());
}

// A step counts one Newton failure however many host solves its passes take: only the last solve's
// outcome counts for the host-rate contacts (substep_passes resets the count before each re-solve).
// A host-rate key's lone contact with its scalar solve capped at one iteration (a testing aid)
// misses in every solve, on the segment of a sub-stepped key whose passes re-solve the host.
TEST_CASE("Sub-stepping verification: one Newton failure per step across the passes' host solves",
          "[substep][review][verify]") {
  bdsm::KeyChordSpec cs = chord_spec({96, 91}, {4, 0}, 14);
  for (int k = 0; k < cs.keys; ++k) cs.key[k].unison = 1;
  Chord<double> c = make_chord<double>(cs);
  c.chord->cluster().set_scalar_iteration_limit(1);
  std::uint64_t worst = 0;
  int failing_with_passes = 0;
  float y = 0.0f;
  for (int it = 0; it < 10; ++it) {
    REQUIRE(c.chord->strike_velocity(0, 127.0));
    REQUIRE(c.chord->strike_velocity(1, 127.0));
    for (int n = 0; n < 400; ++n) {
      const std::uint64_t f0 = c.chord->newton_failures();
      c.chord->process(&y, 1);
      const std::uint64_t d = c.chord->newton_failures() - f0;
      worst = std::max(worst, d);
      if (d > 0 && c.chord->cluster().substep_last_solves() > 1) ++failing_with_passes;
    }
  }
  INFO("most failures counted in one step " << worst << "; failing steps with several host solves "
                                            << failing_with_passes);
  CHECK(failing_with_passes > 0);
  CHECK(worst == 1);
}

namespace {

// Whether group g's contact c could close within the step as the step's start judged it
// (Cluster::substep_can_close at the extrapolated flow 2 vhat - vhat_prev): live (d > 0 or a force),
// or its compression bound d + T rate stays at or above zero, with rate the step's flow-independent
// part (SubstepContact::rate0, set at the step's start) plus, per string term, w_jump |v - vhat| +
// c_psi v. d0, f0, vhat and vhat_prev are as they were before the step; call it after the step.
template <class T>
bool closable_at_start(const bdsm::SubstepGroup<T>& g, int c, double T_s, double d0, double f0,
                       const double* vhat, const double* vhat_prev) {
  if (d0 > 0.0 || f0 != 0.0) return true;
  const bdsm::SubstepContact& sc = g.run_contact(c);
  double rate = sc.rate0;
  for (int t = 0; t < sc.n_str; ++t) {
    const int k = sc.str[t];
    const double v = bdsm::fmadd(2.0, vhat[k], -vhat_prev[k]);
    rate = bdsm::fmadd(sc.w_jump[t], std::fabs(v - vhat[k]), bdsm::fmadd(sc.c_psi[t], v, rate));
  }
  return bdsm::fmadd(T_s * (1.0 + 1e-6), std::fmax(rate, 0.0), d0) >= 0.0;
}

}  // namespace

// The late start (ADR-0002 6.6, Cluster::substep_passes): a group whose contact cannot close at the
// step's extrapolated flow but can at a host solve's flow starts running at that solve; left idle,
// its contact would close with no force and store its potential with no work booked. Here the
// board's solved flow departs from the extrapolated one at another key's contact onset: key A's
// hammer rests (1e-12 m/s) at a gap of 1e-12 to 1e-10 m under its strings, which rest too; key B on
// the same segment, at the host rate or sub-stepped, is thrown at 6-100 m/s (48 and 96 kHz). While
// the board is still, A's bound at the extrapolated flow is its gap and A is idle at the step's
// start; at B's contact onset the board moves A's strings by more than the gap within the step (the
// port's motion from the solved flow, about kappa T delta v), A starts at a host solve and its
// contact closes. Each such late start must run with contact force, and no idle step may end with
// a closed contact. With late starts disabled, A stayed idle in those steps and ended them closed.
TEST_CASE("Sub-stepping verification: a contact that a host solve's flow closes starts late and closes",
          "[substep][review][verify]") {
  struct Case {
    double fs;
    int note_a, k_a, note_b, k_b;
    double speed_b;
  };
  const Case cases[] = {{48000.0, 96, 2, 91, 0, 100.0},  {48000.0, 96, 4, 91, 3, 30.0},
                        {48000.0, 100, 2, 97, 0, 100.0}, {48000.0, 100, 2, 97, 3, 100.0},
                        {48000.0, 100, 2, 103, 0, 6.0},  {48000.0, 100, 2, 103, 3, 6.0},
                        {96000.0, 108, 4, 103, 3, 30.0}, {96000.0, 108, 4, 97, 0, 100.0}};
  long late = 0;
  long late_closing = 0;
  long idle_closed = 0;
  double balance = 0.0;
  for (const Case& cse : cases) {
    for (double gap : {1e-12, 1e-11, 1e-10}) {
      bdsm::KeyChordSpec cs = chord_spec({cse.note_a, cse.note_b}, {cse.k_a, cse.k_b}, 14, cse.fs);
      cs.key[0].unison = 1;
      Chord<double> c = make_chord<double>(cs);
      bdsm::KeyChord<double>& ch = *c.chord;
      bdsm::Cluster<double>& fa = ch.contact_cluster(0);
      const int id = ch.contact_id(0, 0);
      REQUIRE(ch.strike(0, 1e-12));          // A's hammer nearly at rest...
      fa.set_contact_compression(id, -gap);  // ... at the gap
      REQUIRE(ch.strike(1, cse.speed_b));
      const bdsm::SubstepGroup<double>& g = ch.group(0);
      float y = 0.0f;
      for (int n = 0; n < 60; ++n) {
        double vhat[bdsm::SubstepGroup<double>::kMaxStrings];
        double vhat_prev[bdsm::SubstepGroup<double>::kMaxStrings];
        for (int s = 0; s < g.strings(); ++s) {
          vhat[s] = g.string(s).vhat;
          vhat_prev[s] = g.string(s).vhat_prev;
        }
        const double d0 = fa.contact_state(id).compression;
        const double f0 = fa.contact_state(id).force;
        ch.process<true>(&y, 1);
        if (g.last_active() && !closable_at_start(g, 0, 1.0 / cse.fs, d0, f0, vhat, vhat_prev)) {
          ++late;
          late_closing += g.contact_substeps(0) > 0 ? 1 : 0;
        }
        if (!g.last_active() && fa.contact_state(id).compression > 0.0) ++idle_closed;
      }
      balance = std::max(balance, ch.max_balance_error());
      CHECK(ch.newton_failures() == 0);
    }
  }
  INFO(late << " late starts, " << late_closing << " of them with contact force; " << idle_closed
            << " idle steps ended with a closed contact; balance " << balance);
  CHECK(late_closing >= 12);
  CHECK(idle_closed == 0);
  CHECK(balance < 1e-9);
}

// The audit's gross work (ClusterAudit::gross_work, the sum over the step's ports of T |e| |f|)
// is the scale of every balance check's rounding (ADR-0001 section 7; T4's bound, the keys'
// balance). A sub-stepped group's ports are ports of the host step too: the cluster books its runs'
// gross work (the committed run's sub-steps). Its hammer's port takes the contact forces, so in
// every step the gross work is at least the hammer's change of energy, the work those forces did
// (|sum tau F vbar| <= sum tau |F| max |v| for a rigid body). C7 and C8, unison 1 and 3, at the
// host rate (the hammer a host bank) and at K = 1, 2, 4, 8, struck at velocity 127, again, and once
// more at 40 inside that contact, in double. Without the runs' gross work a sub-stepped contact
// step's gross work was the host's alone (the bridge's ports), far below the hammer's work.
TEST_CASE("Sub-stepping verification: the audit's gross work covers a running group's ports",
          "[substep][review][verify]") {
  long contact_steps = 0;
  long substepped_contact_steps = 0;
  double worst = 0.0;  // the largest |hammer's change of energy| / gross work of a step
  for (int note : {96, 108}) {
    for (int unison : {1, 3}) {
      for (int K : {0, 1, 2, 4, 8}) {
        Key<double> k = make_key<double>(note, 48000.0, unison, K);
        float y = 0.0f;
        for (int n = 0; n < 1200; ++n) {
          if (n == 0 || n == 600 || n == 606) REQUIRE(k.key->strike_velocity(n == 606 ? 40.0 : 127.0));
          const double q0 = k.key->hammer().position(0);
          const double v0 = k.key->hammer().velocity(0);
          const double e0 = k.key->hammer().energy();
          k.key->process<true>(&y, 1);
          const double q1 = k.key->hammer().position(0);
          const double v1 = k.key->hammer().velocity(0);
          if (q1 == 0.0 && v1 == 0.0 && (q0 != 0.0 || v0 != 0.0)) continue;  // the backcheck's catch
          const double dh = std::fabs(k.key->hammer().energy() - e0);
          if (dh == 0.0) continue;  // the hammer took no force
          ++contact_steps;
          substepped_contact_steps += K > 0 ? 1 : 0;
          worst = std::max(worst, dh / k.key->cluster().last_audit().gross_work);
        }
      }
    }
  }
  INFO(contact_steps << " steps with contact force on the hammer (" << substepped_contact_steps
                     << " sub-stepped); the largest hammer work / gross work " << worst);
  CHECK(substepped_contact_steps > 500);  // 797 with the felts of 2026-12-24
  CHECK(contact_steps > substepped_contact_steps);
  CHECK(worst <= 1.0 + 1e-12);
}

// A group that runs from the step's start (a live or closable contact, or a known effort) runs at
// the extrapolated flow 2 vhat(n-1) - vhat(n-2) of each string (as built; ADR-0002 6.5 item 1's
// predictor comes later, as its own gated step: the A6 review, decision 4); a host solve then
// judges it. Known efforts on a fast string make the group run in every step without a contact
// (the idle map takes none), so its first run is accepted at once and its flow is the one the step
// started from: C4, C7 and C8, unison 1 and 3, K = 1, 2, 3 and 8, ringing on the board after a
// strike, a small effort on the pickup port of one fast string per step, in double. The first
// run's flow equals the extrapolation to the bit. Started at the last step's flow instead, the
// first run was off by the board's change of flow, and the step took more runs in contact.
TEST_CASE("Sub-stepping verification: a run that starts the step starts at the extrapolated flow",
          "[substep][review][verify]") {
  long checked = 0;
  long moved = 0;  // steps whose extrapolation differs from the last step's flow
  long wrong = 0;
  for (int note : {60, 96, 108}) {
    for (int unison : {1, 3}) {
      for (int K : {1, 2, 3, 8}) {
        Key<double> k = make_key<double>(note, 48000.0, unison, K);
        bdsm::Cluster<double>& fc = k.key->contact_cluster();
        const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
        REQUIRE(k.key->strike_velocity(127.0));
        float y = 0.0f;
        for (int n = 0; n < 1600; ++n) {
          const bool effort = n >= 1200;  // the hammer is long caught: the strings ring
          double ext[bdsm::SubstepGroup<double>::kMaxStrings];
          for (int s = 0; s < g.strings(); ++s)
            ext[s] = bdsm::fmadd(2.0, g.string(s).vhat, -g.string(s).vhat_prev);
          if (effort) fc.external_string_effort(n % g.strings(), 1, 1e-3);
          k.key->process(&y, 1);
          if (!effort) continue;
          REQUIRE(g.last_active());
          if (g.last_runs() != 1) continue;
          for (int s = 0; s < g.strings(); ++s) {
            ++checked;
            moved += ext[s] != g.string(s).vhat_prev ? 1 : 0;
            wrong += g.string(s).vrun != ext[s] ? 1 : 0;
          }
        }
        CHECK(k.key->newton_failures() == 0);
      }
    }
  }
  INFO(checked << " first runs checked (" << moved << " with a moving extrapolation), " << wrong
               << " not at the extrapolated flow");
  CHECK(checked > 10000);
  CHECK(moved > checked / 2);
  CHECK(wrong == 0);
}

namespace {

// The scenes of the rerun and telemetry tests below: C7, A7 and C8, unison 1 and 3, K = 1, 2, 4
// and 8, 48 and 96 kHz, an ff strike, another ff strike after the hammer is caught and one at
// velocity 40 inside that contact, 2400 host steps each, in double; f(key, group, fast cluster,
// caught) after every step (caught: the backcheck reset the hammer in that step). The strings carry the
// added partial if `added` says so.
template <class F>
void rerun_scenes(bool added, F&& f) {
  for (int note : {96, 105, 108}) {
    for (int K : {1, 2, 4, 8}) {
      for (int unison : {1, 3}) {
        for (double fs : {48000.0, 96000.0}) {
          Key<double> k = make_key<double>(note, fs, unison, K, added);
          const bdsm::SubstepGroup<double>& g = k.key->cluster().substep_group(0);
          const bdsm::Cluster<double>& fc = k.key->contact_cluster();
          float y = 0.0f;
          for (int n = 0; n < 2400; ++n) {
            if (n == 0 || n == 1200 || n == 1210) REQUIRE(k.key->strike_velocity(n == 1210 ? 40.0 : 127.0));
            const double hq0 = k.key->hammer().position(0);
            const double hv0 = k.key->hammer().velocity(0);
            k.key->process(&y, 1);
            const bool caught = k.key->hammer().position(0) == 0.0 && k.key->hammer().velocity(0) == 0.0 &&
                                (hq0 != 0.0 || hv0 != 0.0);
            f(*k.key, g, fc, caught);
          }
          CHECK(k.key->newton_failures() == 0);
        }
      }
    }
  }
}

}  // namespace

// ADR-0002 6.5 item 5: a rerun starts "with warm starts", each sub-step's contact solve at the
// previous run's force there, which the small change of the held flow between runs leaves close to
// the new root. In double every run but the last is accepted only at 1e-12 (the A6 review, decision
// 3), so contact steps often rerun. Over the steps with a rerun, each contact in contact at the last
// sub-step took 0.51 Newton iterations there on average (most converge at the warm start).
// Started from the extrapolation of the run's own earlier sub-steps instead (the first run's
// start), the same took 3.1, and the fast clusters evaluated their laws 54% more often.
TEST_CASE("Sub-stepping verification: a rerun starts its contact solves at the previous run's forces",
          "[substep][review][verify]") {
  long rerun_steps = 0;
  long contacts = 0;
  long iterations = 0;
  rerun_scenes(false, [&](const bdsm::StringKey<double>& key, const bdsm::SubstepGroup<double>& g,
                          const bdsm::Cluster<double>& fc, bool) {
    if (!g.last_active() || g.last_runs() < 2) return;
    ++rerun_steps;
    for (int c = 0; c < key.spec().unison; ++c) {
      const bdsm::ContactState& cs = fc.contact_state(key.contact_id(c));
      if (cs.force <= 0.0) continue;
      ++contacts;
      iterations += cs.iterations;
    }
  });
  const double mean = static_cast<double>(iterations) / static_cast<double>(std::max(contacts, 1L));
  INFO(rerun_steps << " steps with a rerun; their contacts' last sub-step took " << mean
                   << " Newton iterations on average over " << contacts);
  CHECK(rerun_steps > 2000);  // 3200 with the felts of 2026-12-24, whose contacts are short
  CHECK(contacts > 3500);     // 5624
  CHECK(mean <= 1.5);
}

// ContactState::rate is the contact's compression rate at the end of the step (Cluster's
// telemetry). A sub-stepped contact's: the idle path computes it from the end flows; a run's commit
// superposes the K-step response onto the solved flow, and with it the rate's change per unit of
// held flow (SubstepString::R: the modes' response and each port's psi). After every step the rate
// equals the end-of-step compression rate of the committed motion, the hammer's port flow plus, per
// string term, coeff (psi vhat + the modes' port flow), to 1e-12 of the sum of those terms'
// magnitudes (measured 7.7e-15), except in a step whose backcheck catches the hammer (its states
// set after the step). Without psi in R the committed rate was off by coeff psi (vhat - vrun), up to
// 4.3e-3 of that sum. On strings with the added partial too: a run ends with its last sub-step's lever in the
// rate, and the commit puts psi there (without that, off by up to 4.7e-2).
TEST_CASE("Sub-stepping verification: a contact's committed rate is the committed motion's",
          "[substep][review][verify]") {
  const bool added = GENERATE(false, true);
  INFO("added partial " << added);
  long checked = 0;
  long run_steps = 0;
  double worst = 0.0;
  rerun_scenes(added, [&](const bdsm::StringKey<double>& key, const bdsm::SubstepGroup<double>& g,
                          const bdsm::Cluster<double>& fc, bool caught) {
    if (caught) return;
    run_steps += g.last_active() ? 1 : 0;
    for (int c = 0; c < key.spec().unison; ++c) {
      const bdsm::SubstepContact& sc = g.run_contact(c);
      double rate = key.hammer().flow_end(0);  // the hammer's row coefficient is 1
      double scale = std::fabs(rate);
      for (int t = 0; t < sc.n_str; ++t) {
        const bdsm::SubstepString<double>& st = g.string(sc.str[t]);
        const bdsm::CBString<double>& s = key.string(st.fast / 2, st.fast % 2);
        const double held = s.psi(sc.port[t]) * st.vhat;
        const double modes = s.bank().flow_end(sc.port[t]);
        rate = bdsm::fmadd(sc.coeff[t], held + modes, rate);
        scale += std::fabs(sc.coeff[t]) * (std::fabs(held) + std::fabs(modes));
      }
      ++checked;
      worst = std::max(worst,
                       std::fabs(fc.contact_state(key.contact_id(c)).rate - rate) / std::max(scale, 1e-300));
    }
  });
  INFO(checked << " contact-steps (" << run_steps
               << " steps with runs); the worst |rate - committed rate| / scale " << worst);
  CHECK(run_steps > 2500);  // 4273 with the felts of 2026-12-24
  CHECK(worst <= 1e-12);
}
