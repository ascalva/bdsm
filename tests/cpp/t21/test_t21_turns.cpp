// -- Tests / The cluster's jobs in chosen orders -----------------------------------------------------------
// OBJECT:    the cluster's job path (cluster_job.hpp) under the turns pool (turns.hpp), where a job's
//            participants run one at a time in an order that somebody chose: small clusters in every order
//            that takes the turn a few times, T21's scenes in orders drawn from seeds (ADR-0003 7.4,
//            "Deterministic interleaving"; the P1 plan, P1.4).
// INVARIANT: every order gives the serial step's bits: each state and audit of a small cluster after its job,
//            each record of a scene's every sample, at 2 to 8 participants on any number of cores.
// ENFORCED:  this file is the check; its own teeth are the mutants that reorder something (scripts/mutants,
//            the rows NAME_turns), and that a small cluster's job moves what it is compared by.
// SEE:       turns.hpp (where the turn can go to another, and what this cannot find); test_turns.cpp (the
//            protocol alone, and the pool's own checks); test_t21.cpp (Leg A on threads that run at once);
//            cluster_job_fixture.hpp (the small clusters).
//
// Why both ways. A mistake in who may read what, and when, shows only in some orders. On threads that run at
// once those may be too rare to meet, or need more cores than CI's machines have. Here a small cluster's job
// goes through every order with up to two turns taken, which is what a missing wait needs to show (turns.hpp,
// EveryOrder), or with one, where there are too many. T21's scenes, whose jobs are far too long for that, run
// in orders that a seed draws, in which workers come late, or not at all, or hold a claimed unit until
// everybody else has finished; they have every phase and shape of unit, where a small cluster has a few.
//
// What a small cluster's job is compared by: everything that a step changes, as snapshot() reads it, after a
// job of one or two samples, the second of them with the hammer on its strings. The job begins in the middle
// of the motion: from rest, almost every state would be 0 before it and after it, whatever the order. A
// sample's intermediates are not looked at here; the scenes' records hold them.
//
// Sizes: BDSM_TURNS_FULL=1 takes a second turn in three more of the small clusters' jobs (the nightly);
// BDSM_T21_SEEDS seeds a scene (1; 8 in the nightly), BDSM_T21_SCENE one scene alone, BDSM_T21_SIZE its
// length (the TSan cut unless it is set).

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cluster_job_fixture.hpp"
#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/joint.hpp"
#include "t21/random_scene.hpp"
#include "t21/run_check.hpp"
#include "t21/scenes.hpp"
#include "test_pool.hpp"
#include "turns.hpp"

namespace {

using bdsm::Status;
using bdsm::t21::Audits;
using bdsm::t21::CandidateSpec;
using bdsm::t21::JobCoverage;
using bdsm::t21::kSanitized;
using bdsm::t21::Length;
using bdsm::t21::Policy;
using bdsm::t21::RandomScene;
using bdsm::t21::RandomSpec;
using bdsm::t21::Recorder;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::Scene;
using bdsm::t21::SceneEntry;
using bdsm::t21::Segmentation;
using bdsmtest::turns::EveryOrder;
using bdsmtest::turns::TurnPool;
using bdsmtest::turns::TurnWait;

// ===========================================================================================================
// Small clusters in every order
// ===========================================================================================================

/// The samples a small cluster has stepped before the job that is looked at: from its strike on, so that by
/// then every bank and string moves.
constexpr int kMoving = 3;

/// A cluster a moment before the job that is looked at, built anew for every order.
template <class T>
class Moment {
 public:
  Moment() = default;
  Moment(const Moment&) = delete;
  Moment& operator=(const Moment&) = delete;
  virtual ~Moment() = default;
  [[nodiscard]] virtual bdsm::Cluster<T>& cluster() = 0;
  /// Everything that a step changes, as it stands.
  [[nodiscard]] virtual std::vector<double> state() = 0;
};

/// cluster_job_fixture.hpp's hand-built cluster, struck once more, so slowly that the hammer meets its
/// strings in the job's second sample. Its plan has every unit but the sub-stepped groups': rows, strings on
/// no row, the board's mode and port ranges, a string that is a unit and one that is split, and a trailing
/// output unit.
template <class T>
class PlanMoment final : public Moment<T> {
 public:
  explicit PlanMoment(int bound) {
    scene_.set_split(2, 2);
    scene_.set_forms({{.string = 0, .unit = true}, {.string = 12, .mode_ranges = 2, .port_ranges = 1}});
    scene_.set_trailing(true);
    scene_.build(bound, true, 0, true);  // struck
    for (int i = 0; i < kMoving; ++i) scene_.cl().template step<false>();
    scene_.strike(0.7);
  }
  [[nodiscard]] bdsm::Cluster<T>& cluster() override { return scene_.cl(); }
  [[nodiscard]] std::vector<double> state() override { return scene_.snapshot(); }

 private:
  bdsmtest::plan::PlanScene<T> scene_;
};

/// Two boards, both split, the hammer struck again: on a string of each from the job's first sample on.
template <class T>
class PairMoment final : public Moment<T> {
 public:
  explicit PairMoment(int bound) {
    pair_.build(bound, {2, 2}, {2, 3});  // struck
    for (int i = 0; i < kMoving; ++i) pair_.cl().template step<false>();
    pair_.strike(2.5);
  }
  [[nodiscard]] bdsm::Cluster<T>& cluster() override { return pair_.cl(); }
  [[nodiscard]] std::vector<double> state() override {
    std::vector<double> x;
    const auto bank = [&x](const bdsm::ModalBank<T>& b) {
      for (int n = 0; n < b.modes(); ++n) x.insert(x.end(), {b.position(n), b.velocity(n)});
      for (int p = 0; p < b.ports(); ++p)
        x.insert(x.end(), {b.flow_now(p), b.flow_free(p), b.flow_end(p), b.external_effort(p)});
    };
    for (const auto& b : pair_.banks) bank(b->bank);
    for (const auto& s : pair_.strings) {
      bank(s->bank());
      x.insert(x.end(), {s->u_b(), s->v_b(), s->R0()});
    }
    const bdsm::Cluster<T>& c = pair_.cl();
    for (int k = 0; k < c.contacts(); ++k)
      x.insert(x.end(), {c.contact_state(k).force, c.contact_state(k).compression});
    const bdsm::ClusterAudit& a = c.last_audit();
    x.insert(x.end(),
             {c.energy(), a.dissipated, a.ext_work, a.constraint_work, a.gross_work, a.prediction_error});
    return x;
  }

 private:
  bdsmtest::plan::BoardPair<T> pair_;
};

/// One of T4's random clusters with sub-stepped keys (random_scene.hpp), stepped serially to a sample in
/// which two of them run at once, so that their groups are units of the job.
template <class T>
class KeysMoment final : public Moment<T> {
 public:
  KeysMoment(std::uint64_t seed, std::int64_t at, int bound) {
    RandomSpec spec;
    spec.seed = seed;
    spec.samples = kSamples;
    spec.keys = true;
    spec.asks.participants = bound;
    spec.asks.forms = true;
    scene_ = RandomScene<T>::build(spec, nullptr);
    if (scene_ == nullptr) return;
    const std::span<const bdsm::t21::Event> events = scene_->events();
    std::size_t next = 0;
    for (std::int64_t k = 0; k <= at; ++k) {
      for (; next < events.size() && events[next].sample == k; ++next) (void)scene_->apply(events[next]);
      if (k < at) scene_->step(false);
    }
  }
  /// The first scene from `seed` on, and the first sample of it, in which two keys run at once and the clock
  /// is not at the end of a control period; the job starts there.
  static std::pair<std::uint64_t, std::int64_t> find(std::uint64_t seed) {
    for (;; ++seed) {
      RandomSpec spec;
      spec.seed = seed;
      spec.samples = kSamples;
      spec.keys = true;
      const std::unique_ptr<Scene<T>> s = RandomScene<T>::build(spec, nullptr);
      if (s == nullptr) continue;
      const std::span<const bdsm::t21::Event> events = s->events();
      std::size_t next = 0;
      for (std::int64_t k = 0; k < kSamples; ++k) {
        for (; next < events.size() && events[next].sample == k; ++next) (void)s->apply(events[next]);
        s->step(false);
        bdsm::Cluster<T>& c = *s->stepped_cluster();
        int running = 0;
        for (int g = 0; g < c.substep_groups(); ++g) running += c.substep_group(g).last_active() ? 1 : 0;
        const std::int64_t in_period = c.sample_time() % bdsm::kControlPeriod;
        if (running >= 2 && in_period != 0 && in_period < bdsm::kControlPeriod - 2) return {seed, k};
      }
    }
  }
  [[nodiscard]] bool built() const noexcept { return scene_ != nullptr; }
  [[nodiscard]] bdsm::Cluster<T>& cluster() override { return *scene_->stepped_cluster(); }
  /// The records' states of the scene's every part (records.hpp), as hashes.
  [[nodiscard]] std::vector<double> state() override {
    Recorder<T> recorder(scene_->parts());
    std::vector<std::uint64_t> words(recorder.final_words());
    REQUIRE(recorder.hash_final(words));
    std::vector<double> x;
    for (const std::uint64_t w : words) x.push_back(std::bit_cast<double>(w));
    return x;
  }

 private:
  static constexpr std::int64_t kSamples = 600;
  std::unique_ptr<Scene<T>> scene_;
};

/// Hooks with a trailing output unit: cluster_job_fixture.hpp's TrailLog, which counts its calls and those
/// out of their order, and here those too that come before the driver has ended their sample. (TrailLog
/// cannot look at that: where threads run at once, the driver counts on meanwhile.)
struct Trailing : bdsmtest::plan::TrailLog {
  template <bool Audit>
  void trail(int sample) noexcept BDSM_NONBLOCKING {
    misplaced += ends > sample ? 0 : 1;
    bdsmtest::plan::TrailLog::template trail<Audit>(sample);
  }
};

/// A job of `samples` samples from `build`'s moment, audited or not, in every order that takes the turn at
/// most `most_taken` times: each must leave the serial step's state. That state must have moved in at least a
/// sixth of its words (from rest it was one in 75, and every order looked right). The orders gone through.
template <class T, class Hooks>
std::uint64_t every_order(const char* what, const std::function<std::unique_ptr<Moment<T>>()>& build,
                          int samples, bool audit, int participants, int most_taken) {
  std::vector<double> want;
  {
    const std::unique_ptr<Moment<T>> serial = build();
    const std::vector<double> before = serial->state();
    for (int i = 0; i < samples; ++i) {
      if (audit)
        serial->cluster().template step<true>();
      else
        serial->cluster().template step<false>();
    }
    want = serial->state();
    REQUIRE(want.size() == before.size());
    std::size_t changed = 0;
    for (std::size_t i = 0; i < want.size(); ++i)
      changed += std::bit_cast<std::uint64_t>(want[i]) != std::bit_cast<std::uint64_t>(before[i]) ? 1 : 0;
    INFO(what << ": the job changes " << changed << " of " << want.size() << " words");
    CHECK(6 * changed > want.size());
  }
  EveryOrder order(most_taken);
  TurnPool pool(participants, order);
  std::uint64_t wrong = 0;
  do {
    Hooks hooks;
    const std::unique_ptr<Moment<T>> m = build();
    bdsm::Cluster<T>& c = m->cluster();
    REQUIRE(c.template bind_executor<TurnWait, Hooks>(pool, &hooks) == Status::ok);
    REQUIRE(pool.begin_block(1, participants) == Status::ok);
    const Status ran = audit ? c.template run_job<true>(samples, participants)
                             : c.template run_job<false>(samples, participants);
    pool.end_block();
    REQUIRE(ran == Status::ok);
    REQUIRE(c.last_job_fault() == Status::ok);
    wrong += bdsmtest::plan::same_bits(m->state(), want) ? 0 : 1;
    if constexpr (std::is_same_v<Hooks, Trailing>)
      wrong += hooks.misplaced == 0 && hooks.trails == samples && hooks.jobs == 1 ? 0 : 1;
    // The cluster's end quiesces the pool: whoever is still in the job leaves it, touching nothing.
  } while (order.next());
  INFO(what << ", " << participants << " participants, at most " << most_taken << " taken");
  CHECK(wrong == 0);
  CHECK_FALSE(order.broken());
  CHECK(pool.straggler_units() == 0);
  std::uint64_t by_workers = 0;
  for (int p = 1; p < participants; ++p) by_workers += pool.units(p);
  CHECK(by_workers > 0);
  std::printf(
      "[t21-turns] every order: %s, %s, %d samples%s, P = %d, at most %d taken: %llu orders, %llu units on "
      "workers\n",
      what, bdsm::t21::precision_name<T>(), samples, audit ? " audited" : "", participants, most_taken,
      static_cast<unsigned long long>(order.orders()), static_cast<unsigned long long>(by_workers));
  return order.orders();
}

/// Two turns, which a missing wait needs to show: one under a sanitizer, where a run takes longer.
constexpr int kTwo = kSanitized ? 1 : 2;
/// One turn, where two make some ten thousand orders of a longer job: two in the nightly.
int one() { return bdsmtest::pool::env_int("BDSM_TURNS_FULL", 0) != 0 ? kTwo : 1; }

// Claim: the small clusters are what the cases below say: the hammer of the first flies free in the job's
// first sample and is on its strings in the second; the pair's is on its strings in the first. Method: the
// serial step.
TEST_CASE("t21 turns: the hammer meets its strings inside the job", "[t21][turns][every]") {
  const auto closed = [](bdsm::Cluster<double>& c) {
    int n = 0;
    for (int k = 0; k < c.contacts(); ++k) n += c.contact_state(k).active ? 1 : 0;
    return n;
  };
  PlanMoment<double> plan(4);
  plan.cluster().step<false>();
  CHECK(closed(plan.cluster()) == 0);
  plan.cluster().step<false>();
  CHECK(closed(plan.cluster()) > 0);
  PairMoment<double> pair(4);
  pair.cluster().step<false>();
  CHECK(closed(pair.cluster()) > 0);
}

// Claim: a cluster's job leaves the serial step's bits in every order that takes the turn a few times from
// somebody who could have kept it: whatever moment a worker comes at, whichever unit is the last of its
// phase, whoever stays away. Method: each order from the same state, built anew, in the middle of the motion;
// two participants with two turns taken, three with one. The clusters have between them every kind of unit;
// the hammer meets its strings inside the job. Exact bits.
TEST_CASE("t21 turns: a small cluster's job in every order, rows and ranges and forms",
          "[t21][turns][every]") {
  const auto both = []<class T>(T) {
    const std::function<std::unique_ptr<Moment<T>>()> plan = [] {
      return std::make_unique<PlanMoment<T>>(4);
    };
    every_order<T, Trailing>("every kind of unit", plan, 1, false, 2, kTwo);
    every_order<T, Trailing>("every kind of unit", plan, 2, true, 2, one());
    every_order<T, Trailing>("every kind of unit", plan, 1, true, 3, 1);
  };
  both(0.0);
  both(0.0F);
}
TEST_CASE("t21 turns: a small cluster's job in every order, two split boards", "[t21][turns][every]") {
  const std::function<std::unique_ptr<Moment<double>>()> pair = [] {
    return std::make_unique<PairMoment<double>>(4);
  };
  every_order<double, bdsm::NoJobHooks>("two split boards", pair, 1, false, 2, kTwo);
  every_order<double, bdsm::NoJobHooks>("two split boards", pair, 1, true, 3, one());
}
TEST_CASE("t21 turns: a small cluster's job in every order, two sub-stepped keys", "[t21][turns][every]") {
  const std::pair<std::uint64_t, std::int64_t> found = KeysMoment<double>::find(0x6a0d0000ULL);
  const std::function<std::unique_ptr<Moment<double>>()> keys = [&found] {
    auto m = std::make_unique<KeysMoment<double>>(found.first, found.second, 4);
    REQUIRE(m->built());
    return m;
  };
  std::printf("[t21-turns] the keys: seed %llu, sample %lld\n", static_cast<unsigned long long>(found.first),
              static_cast<long long>(found.second));
  every_order<double, bdsm::NoJobHooks>("two keys that run", keys, 1, false, 2, one());
  every_order<double, bdsm::NoJobHooks>("two keys that run", keys, 1, true, 3, 1);
}

// ===========================================================================================================
// T21's scenes in drawn orders
// ===========================================================================================================

/// The sizes of the drawn runs: the TSan cut and one seed a scene, unless the environment says otherwise. The
/// one scene that it may ask for is in the library or is one of several clusters.
bdsm::t21::Sizes drawn_sizes() {
  bdsm::t21::Sizes z = bdsm::t21::sizes_from_env(kSanitized, false);
  if (std::getenv("BDSM_T21_SIZE") == nullptr) z.length = Length::tsan;
  if (std::getenv("BDSM_T21_SEEDS") == nullptr) z.seeds = 1;
  INFO(z.error);
  REQUIRE(z.error.empty());
  const auto is_it = [&z](const auto& scene) { return z.scene == scene.name; };
  INFO("BDSM_T21_SCENE=" << z.scene << " names no scene of the library and no joint one");
  REQUIRE((z.scene.empty() || std::ranges::any_of(bdsm::t21::library<double>(), is_it) ||
           std::ranges::any_of(bdsm::t21::joint_scenes(), is_it)));
  return z;
}
/// Run r's candidate, of 2, 3, 4, 6 or 8 participants by turns, and its configuration, under flush-to-zero
/// and IEEE by turns.
template <class T>
std::pair<CandidateSpec, RunConfig> drawn_run(std::uint64_t r, std::uint64_t seed, Length length) {
  constexpr int kCounts[] = {2, 3, 4, 6, 8};
  CandidateSpec c;
  c.policy = Policy::turns;
  c.participants = kCounts[r % 5];
  c.seed = seed * 131 + r;
  RunConfig cfg;
  cfg.length = length;
  cfg.precision = bdsm::t21::precision_name<T>();
  cfg.seed = seed;
  cfg.ftz = (r / 5 + r) % 2 == 0;
  cfg.segmentation = Segmentation{0, true};
  cfg.audits = Audits::drawn;
  return {c, cfg};
}

/// The library's scenes with index i % 2 == part through the turns pool, against the serial step.
template <class T>
void drawn_orders(std::size_t part) {
  const bdsm::t21::Sizes z = drawn_sizes();
  const std::span<const SceneEntry<T>> lib = bdsm::t21::library<T>();
  JobCoverage cov;
  int runs = 0;
  for (std::size_t i = 0; i < lib.size(); ++i) {
    if (z.scene.empty() ? i % 2 != part : (z.scene != lib[i].name || part != 0)) continue;
    for (std::uint64_t seed = 1; seed <= static_cast<std::uint64_t>(z.seeds); ++seed) {
      const std::uint64_t r = i / 2 + seed + (std::is_same_v<T, float> ? 2 : 0);
      auto [c, cfg] = drawn_run<T>(r, seed, z.length);
      cfg.scene = lib[i].name;
      bdsm::t21::check_run("t21-turns", bdsm::t21::run_lockstep<T>(
                                            bdsm::t21::reference_of(lib[i], z.length, seed),
                                            bdsm::t21::candidate_of(lib[i], z.length, seed, c, &cov), cfg));
      ++runs;
    }
  }
  CHECK((runs > 0 || !z.scene.empty()));
  CHECK(cov.straggler_units == 0);
  if (runs >= 5) {
    CHECK(cov.worker_units > 0);
    CHECK(cov.straggles > 0);
    CHECK(cov.audited_jobs > 0);
    CHECK(cov.audited_jobs < cov.jobs);
  }
  std::printf(
      "[t21-turns] drawn orders, part %zu, %s: %d runs, %lld jobs, %lld samples, %lld units on workers, %lld "
      "workers inside at a job's end\n",
      part, bdsm::t21::precision_name<T>(), runs, static_cast<long long>(cov.jobs),
      static_cast<long long>(cov.samples), static_cast<long long>(cov.worker_units),
      static_cast<long long>(cov.straggles));
}

// Claim: T21's scenes give the serial step's bits, every record of every sample, in orders drawn from seeds,
// at 2 to 8 participants whatever the machine has. Method: Leg A's lockstep (driver.hpp) with the turns pool.
TEST_CASE("t21 turns: every scene in drawn orders, part 1 of 2, double", "[t21][turns][drawn]") {
  drawn_orders<double>(0);
}
TEST_CASE("t21 turns: every scene in drawn orders, part 2 of 2, double", "[t21][turns][drawn]") {
  drawn_orders<double>(1);
}
TEST_CASE("t21 turns: every scene in drawn orders, part 1 of 2, float", "[t21][turns][drawn]") {
  drawn_orders<float>(0);
}
TEST_CASE("t21 turns: every scene in drawn orders, part 2 of 2, float", "[t21][turns][drawn]") {
  drawn_orders<float>(1);
}

/// The scenes of several clusters in one job (joint.hpp) through the turns pool, two seeds each, with a
/// further trailing unit in every third run.
template <class T>
void joint_orders() {
  const bdsm::t21::Sizes z = drawn_sizes();
  bdsm::t21::JointCoverage cov;
  int runs = 0;
  std::uint64_t r = std::is_same_v<T, float> ? 2 : 0;
  for (const bdsm::t21::JointScene& scene : bdsm::t21::joint_scenes()) {
    if (!z.scene.empty() && z.scene != scene.name) continue;
    for (std::uint64_t seed = 1; seed <= 2 * static_cast<std::uint64_t>(z.seeds); ++seed, ++r) {
      auto [c, cfg] = drawn_run<T>(r, seed, z.length);
      c.echo = r % 3 == 0 ? bdsm::t21::Echo::behind : bdsm::t21::Echo::none;
      const bdsm::t21::JointReport report = bdsm::t21::run_joint<T>(scene, cfg.length, seed, c, cfg, &cov);
      INFO(scene.name << ": " << report.summary());
      for (const RunReport& l : report.lanes) bdsm::t21::check_run("t21-turns", l);
      CHECK(report.ok);
      ++runs;
    }
  }
  CHECK((runs > 0 || !z.scene.empty()));
  CHECK(cov.jobs.straggler_units == 0);
  if (z.scene.empty()) {  // claimed drivers and whole clusters, on the caller and on workers
    CHECK(cov.drivers_on_caller > 0);
    CHECK(cov.drivers_on_workers > 0);
    CHECK(cov.wholes_on_caller > 0);
    CHECK(cov.wholes_on_workers > 0);
    CHECK(cov.echoes > 0);
  }
  std::printf(
      "[t21-turns] drawn orders, several clusters in a job, %s: %d runs, %lld jobs, %lld units on "
      "workers\n",
      bdsm::t21::precision_name<T>(), runs, static_cast<long long>(cov.jobs.jobs),
      static_cast<long long>(cov.jobs.worker_units));
}

// Claim: the same for jobs of several clusters, whose drivers and trailing units any participant may claim.
// Method: run_joint on every joint scene. Exact bits.
TEST_CASE("t21 turns: several clusters in one job in drawn orders, double", "[t21][turns][drawn][joint]") {
  joint_orders<double>();
}
TEST_CASE("t21 turns: several clusters in one job in drawn orders, float", "[t21][turns][drawn][joint]") {
  joint_orders<float>();
}

}  // namespace
