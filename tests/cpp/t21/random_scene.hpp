#pragma once
// -- Tests / T4's random scenes as T21 scenes --------------------------------------------------------------
// OBJECT:    RandomScene, one of T4's random clusters (t4_scenes.hpp) behind T21's scene interface
//            (scene.hpp), so that Leg A's driver steps it serially as the reference and through jobs as the
//            candidate; and RandomCoverage, what the scenes built held and reached.
// INVARIANT: a seed gives one scene and one schedule, whatever the job path is asked for: T4's draws, its
//            impulses and its keys' events, each before the step T4 gives it, in T4's order within a step,
//            and after them known efforts of the scene's own; a known effort is an inside-job event (staged
//            for its sample), everything else comes between jobs.
// ENFORCED:  test: test_t21_random.cpp (the reference and the candidate, built apart with and without the
//            job path's asks, hold the same schedule: run_lockstep compares it, and their records).
// SEE:       t4_scenes.hpp (what is drawn), test_fuzz.cpp (T4 on the same scenes, serially: energy and
//            passivity), candidates.hpp (stage_effort), ADR-0003 7.3 ("T3 and T4 under the parallel
//            executor").
//
// Why T4's scenes. T21's library holds the piano's shapes; the job path has branches none of them takes
// (test_t21.cpp's header lists them): junctions on ports that strings share, strings on no row, two split
// boards in one plan, and, among the nightly's scenes, host solves that miss their tolerance. T4 draws
// clusters of 1-4 small banks with whatever stands on them, so a few hundred scenes meet every combination
// of the parts, and each is small enough to step thousands of samples of. T4 gives a scene about ten known
// efforts a second; the job path's input log is worth more, so a scene here has one on a random port about
// every 64 samples besides, small beside T4's.

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/junctions/substep.hpp"

#include "t21/records.hpp"
#include "t21/scene.hpp"
#include "t21/scenes.hpp"
#include "t4_scenes.hpp"

namespace bdsm::t21 {

/// What random scenes held (counted as each is built) and reached (counted after each of their steps, added
/// as each is destroyed), summed over a case: the case asserts from it that its scenes met the job path's
/// branches.
struct RandomCoverage {
  int scenes = 0;                      ///< scenes built
  int refused = 0;                     ///< seeds whose topology prepare() refused (redundant rigid rows)
  int junctions = 0;                   ///< linear junctions, rigid and spring-damper
  int contacts = 0;                    ///< host contacts
  int off_row_pieces = 0;              ///< pieces of the plan's units on no row: strings on no bank
  int elements = 0;                    ///< one-port elements on the random banks
  int split_banks = 0;                 ///< banks the plan cut into ranges
  int plans_with_two_split_banks = 0;  ///< scenes with two or more of them
  int unit_strings = 0;                ///< strings that are units of their own
  int split_strings = 0;               ///< strings the plan cut into ranges
  int keys = 0;                        ///< sub-stepped keys
  int damped_keys = 0;                 ///< of them, with a damper
  std::int64_t contact_steps = 0;      ///< closed host contacts, summed over the steps
  std::int64_t group_runs = 0;         ///< running keys, summed over the steps
  std::int64_t unit_run_steps = 0;     ///< steps whose running keys ran as units of a job: two or more ran
  std::int64_t failed_steps = 0;       ///< steps with a host contact or a key that missed its tolerance
  std::int64_t many_solve_steps = 0;   ///< steps with more host solves than a pass each (over P_max)
  int max_solves = 0;                  ///< the most host solves of a step

  /// o's counts added to these.
  void add(const RandomCoverage& o) noexcept {
    scenes += o.scenes;
    refused += o.refused;
    junctions += o.junctions;
    contacts += o.contacts;
    off_row_pieces += o.off_row_pieces;
    elements += o.elements;
    split_banks += o.split_banks;
    plans_with_two_split_banks += o.plans_with_two_split_banks;
    unit_strings += o.unit_strings;
    split_strings += o.split_strings;
    keys += o.keys;
    damped_keys += o.damped_keys;
    contact_steps += o.contact_steps;
    group_runs += o.group_runs;
    unit_run_steps += o.unit_run_steps;
    failed_steps += o.failed_steps;
    many_solve_steps += o.many_solve_steps;
    max_solves = std::max(max_solves, o.max_solves);
  }
};

/// How a random scene is built: T4's seed and rate, its length, whether it has sub-stepped keys, and what
/// its cluster's jobs may use (JobAsks; a reference asks for nothing).
struct RandomSpec {
  std::uint64_t seed = 1;      ///< T4's seed
  double fs = 48000.0;         ///< the host rate [Hz]
  std::int64_t samples = 0;    ///< host steps: the impulses and strikes fall within them
  bool keys = false;           ///< with one to three sub-stepped piano keys
  bdsmtest::t4::JobAsks asks;  ///< the participant bound, and the plan's optional forms
};

/// One of T4's random clusters as a T21 scene: step() is the cluster's step and then the counts of what the
/// step reached; the events are T4's (the file comment).
template <class T>
class RandomScene final : public Scene<T> {
 public:
  /// The scene of `spec`, or nullptr if prepare() refused its topology; its coverage added to *coverage
  /// (nullable) as it is destroyed.
  static std::unique_ptr<Scene<T>> build(const RandomSpec& spec, RandomCoverage* coverage) {
    auto s = std::unique_ptr<RandomScene>(new RandomScene());
    const double seconds = static_cast<double>(spec.samples) / spec.fs;
    if (!bdsmtest::t4::build_scene(s->t4_, spec.seed, spec.fs, seconds, spec.keys, spec.asks)) return nullptr;
    s->coverage_ = coverage;
    s->name_ = spec.keys ? "t4_keys" : "t4";
    s->samples_ = spec.samples;
    s->seed_ = spec.seed;
    s->schedule();
    s->count_parts();
    Parts<T>& p = s->parts_;
    p.clusters = {&s->t4_.oc->cluster};
    for (const auto& b : s->t4_.banks) p.banks.push_back(&b->bank);
    for (const auto& b : s->t4_.bridges) p.banks.push_back(&b->bank);
    for (const auto& str : s->t4_.strings) p.strings.push_back(&str->str);
    for (const auto& k : s->t4_.keys) {
      p.banks.push_back(&k->hammer);
      p.hammers.push_back(&k->hammer);
      p.key_hammers.push_back(&k->hammer);
      for (int i = 0; i < k->strings(); ++i) p.strings.push_back(&k->str[i]);
    }
    if (s->t4_.driver != nullptr)
      p.dampers = {DamperPart<T>{s->t4_.driver.get(), ClusterTestAccess::strings(s->t4_.oc->cluster)}};
    return s;
  }
  ~RandomScene() override {
    if (coverage_ != nullptr) coverage_->add(cov_);
  }

  [[nodiscard]] const char* name() const noexcept override { return name_; }
  /// A strike of key a with the drawn gaps of T4's event b; a damper lifted at once or lowered from the next
  /// tick on; an effort for the next step.
  bool apply(const Event& e) noexcept override {
    Cluster<T>& cl = t4_.oc->cluster;
    switch (e.kind) {
      case EventKind::strike:
        bdsmtest::t4::strike_key(key(e.a), e.value, t4_.key_events[static_cast<std::size_t>(e.b)].off,
                                 cl.fs());
        return true;
      case EventKind::damper_lift:
        return t4_.driver->lift_now(key(e.a).damper) == Status::ok;
      case EventKind::damper:
        (void)t4_.driver->set_engagement(key(e.a).damper, e.value);
        return true;
      case EventKind::bank_effort:
        cl.external_bank_effort(e.a, e.b, e.value);
        return true;
      case EventKind::string_effort:
        cl.external_string_effort(e.a, e.b, e.value);
        return true;
      case EventKind::fast_bank_effort:
        key(fast_group(e.a)).fast.external_bank_effort(fast_index(e.a), e.b, e.value);
        return true;
      case EventKind::fast_string_effort:
        key(fast_group(e.a)).fast.external_string_effort(fast_index(e.a), e.b, e.value);
        return true;
      default:
        return false;
    }
  }
  /// T4's efforts all name rows its cluster has.
  [[nodiscard]] bool takes_effort(const Event& e) const noexcept override {
    return e.kind == EventKind::bank_effort || e.kind == EventKind::string_effort ||
           e.kind == EventKind::fast_bank_effort || e.kind == EventKind::fast_string_effort;
  }
  void step(bool audit) noexcept override {
    if (audit)
      t4_.oc->cluster.template step<true>();
    else
      t4_.oc->cluster.template step<false>();
    after_step(audit);
  }
  [[nodiscard]] Cluster<T>* stepped_cluster() noexcept override { return &t4_.oc->cluster; }
  /// What the step reached (RandomCoverage's counts over steps); it changes nothing of the scene.
  void after_step(bool /*audit*/) noexcept override {
    const Cluster<T>& cl = t4_.oc->cluster;
    bool failed = false;
    for (int c = 0; c < cl.contacts(); ++c) {
      const ContactState& st = cl.contact_state(c);
      cov_.contact_steps += st.active ? 1 : 0;
      failed = failed || !st.converged;
    }
    for (const auto& k : t4_.keys) {
      cov_.group_runs += k->group.last_active() ? 1 : 0;
      failed = failed || k->group.last_failed();
    }
    cov_.failed_steps += failed ? 1 : 0;
    if (t4_.keys.empty()) return;
    cov_.unit_run_steps += ClusterTestAccess::job_run_phases(cl) > 0 ? 1 : 0;
    const int solves = cl.substep_last_solves();
    cov_.max_solves = std::max(cov_.max_solves, solves);
    cov_.many_solve_steps += solves > SubstepGroup<T>::kMaxPasses ? 1 : 0;
  }

 private:
  RandomScene() = default;
  [[nodiscard]] bdsmtest::t4::FuzzKey<T>& key(int i) noexcept {
    return *t4_.keys[static_cast<std::size_t>(i)];
  }

  /// T4's events and impulses as T21's: the keys' events before the impulses within a step, as T4 applies
  /// them.
  void schedule() {
    using bdsmtest::t4::KeyEvent;
    std::vector<Event>& ev = this->events_;
    for (std::size_t i = 0; i < t4_.key_events.size(); ++i) {
      const KeyEvent& e = t4_.key_events[i];
      switch (e.kind) {
        case KeyEvent::strike:
          ev.push_back({e.step, EventKind::strike, e.key, static_cast<int>(i), e.value});
          break;
        case KeyEvent::lift:
          ev.push_back({e.step, EventKind::damper_lift, e.key, 0, 0.0});
          break;
        case KeyEvent::engage:
          ev.push_back({e.step, EventKind::damper, e.key, 0, e.value});
          break;
        case KeyEvent::fast_string_effort:
          ev.push_back({e.step, EventKind::fast_string_effort, fast_part(e.key, e.string), e.port, e.value});
          break;
        case KeyEvent::hammer_effort:
          ev.push_back({e.step, EventKind::fast_bank_effort, fast_part(e.key, 0), 0, e.value});
          break;
        case KeyEvent::host_string_effort:
          ev.push_back({e.step, EventKind::string_effort, key(e.key).outer[e.string], e.port, e.value});
          break;
      }
    }
    for (const auto& in : t4_.inputs)
      ev.push_back({in.step, in.to_string ? EventKind::string_effort : EventKind::bank_effort, in.owner,
                    in.port, in.effort});
    more_efforts();
    std::erase_if(ev, [this](const Event& e) { return e.sample >= this->samples_; });  // T4 never meets them
    sort_events(ev);
  }
  /// A known effort of up to 10 mN every 16 to 111 samples: on a random bank's port, a host-rate string's or,
  /// with keys, a key's hammer or one of its strings, on the host's row or the fast cluster's.
  void more_efforts() {
    Draw d(seed_ ^ 0xA0761D6478BD642FULL);
    const auto below = [&d](std::size_t n) {
      return static_cast<int>(d.below(static_cast<std::uint64_t>(n)));
    };
    for (std::int64_t t = 16 + below(64); t < this->samples_; t += 16 + below(96)) {
      const double e = 1e-2 * d.sign() * (1 + below(100)) / 100.0;
      const int what = below(t4_.keys.empty() ? 2 : 5);
      if (what == 1 && !t4_.strings.empty()) {
        const int s = below(t4_.strings.size());
        const int ports = t4_.strings[static_cast<std::size_t>(s)]->str.interior_ports();
        this->events_.push_back({t, EventKind::string_effort, s, below(static_cast<std::size_t>(ports)), e});
      } else if (what >= 2) {
        const int k = below(t4_.keys.size());
        const int s = below(static_cast<std::size_t>(key(k).strings()));
        const int port = below(static_cast<std::size_t>(key(k).str[s].interior_ports()));
        if (what == 2)
          this->events_.push_back({t, EventKind::fast_bank_effort, fast_part(k, 0), 0, e});
        else if (what == 3)
          this->events_.push_back({t, EventKind::fast_string_effort, fast_part(k, s), port, e});
        else
          this->events_.push_back({t, EventKind::string_effort, key(k).outer[s], port, e});
      } else {
        const int b = below(t4_.banks.size());
        const int ports = t4_.banks[static_cast<std::size_t>(b)]->bank.ports();
        this->events_.push_back({t, EventKind::bank_effort, b, below(static_cast<std::size_t>(ports)), e});
      }
    }
  }
  /// What the scene holds, from T4's parts and the cluster's plan.
  void count_parts() {
    const Cluster<T>& cl = t4_.oc->cluster;
    cov_.scenes = 1;
    cov_.junctions = ClusterTestAccess::junctions(cl);
    cov_.contacts = cl.contacts();
    for (const auto& b : t4_.banks) cov_.elements += b->bank.elements();
    cov_.keys = static_cast<int>(t4_.keys.size());
    for (const auto& k : t4_.keys) cov_.damped_keys += k->damped ? 1 : 0;
    // The plan's units past the rows' hold the strings on no row; the roles say what the asks became.
    const ClusterPlan& plan = cl.job_plan();
    for (int u = plan.rows(); u < plan.units(); ++u) cov_.off_row_pieces += plan.unit(u).pieces;
    int split = 0;
    for (std::size_t b = 0; b < t4_.banks.size() + t4_.bridges.size(); ++b)
      split += plan.bank(static_cast<int>(b)).role == BankRole::split ? 1 : 0;
    cov_.split_banks = split;
    cov_.plans_with_two_split_banks = split >= 2 ? 1 : 0;
    for (std::size_t i = 0; i < t4_.strings.size(); ++i) {
      const StringRole role = plan.string(static_cast<int>(i)).role;
      cov_.unit_strings += role == StringRole::unit ? 1 : 0;
      cov_.split_strings += role == StringRole::split ? 1 : 0;
    }
  }

  const char* name_ = "t4";             ///< "t4", or "t4_keys"
  std::uint64_t seed_ = 0;              ///< T4's seed
  bdsmtest::t4::Scene<T> t4_;           ///< the cluster, its parts and T4's schedule
  RandomCoverage cov_;                  ///< this scene's counts
  RandomCoverage* coverage_ = nullptr;  ///< the case's, which the destructor adds to (nullable)
};

}  // namespace bdsm::t21
