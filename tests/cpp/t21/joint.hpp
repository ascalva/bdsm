#pragma once
// -- Tests / T21's joint scenes: several clusters in one job, each against its own serial twin -------------
// OBJECT:    Leg A for a job of several clusters (ADR-0003 5.2's amendment; the P3 plan, P3.5): the joint
//            scenes (which scenes of the library run in one job, how each stands in it and where in its run
//            each starts), the candidate that steps them all in one job of one executor (JointJob, on the
//            core's MultiClusterJob), and run_joint, which holds every member against its serial twin.
// INVARIANT: every sample of every member runs inside a joint job (a refused job, a fault, a member's clock
//            that did not advance by the job's samples: the candidate's error, never a silent pass); each
//            member's events fall at the samples its reference takes them; a member's records are filled by
//            the participant that steps it, compared at once, and read by the caller only after run()
//            returned (the outputs a trailing unit makes are filled and compared by the caller, after the
//            job); a candidate allocates nothing per sample.
// ENFORCED:  test: test_t21_joint.cpp (every joint scene at every P and policy, coverage asserted) and
//            test_t21_joint_mutants.cpp (scripts/mutants: M7, M8, M9, M22a and M22b must each fail a run).
// SEE:       driver.hpp (Lane, run_lanes), candidates.hpp (the policies, the events, the maps, the
//            observers of a job), scenes.hpp (the library); multi_cluster_job.hpp (the job);
//            read-tests.md 3.5 (gitignored: the two-cluster scenes as first asked for).
//
// A joint scene is a list of library scenes, each owning its cluster and everything it steps, so its members
// share nothing. One is stepped per sample by the caller (the first `sampled` member: the main cluster),
// others per sample by whichever participant claims their driver, others whole by one participant. Each
// member starts at a sample of its own run (JointMember's from): the ones before are stepped serially, on
// both twins, so that strikes, contacts and control ticks of the members fall at other samples of the job.
// (A job is cut at every member's tick, each on its own clock.)
//
// How it is compared. Every member is a lane of the run (driver.hpp's Lane): a reference of its own, stepped
// serially, whose records of the job are kept; and the joint candidate, whose lanes hand it their part of the
// job one by one, the last one's call running the job. In the job each member's hooks (or, for a member
// stepped whole, the unit around its serial step) fill and compare its records on whatever thread steps it;
// a wired key's outputs, which trail its cluster, participant 0 compares after the job (its after_job).
// Right after run() returns the caller reads each member's clock: had run() returned early, the read would
// find it short, and race with the member's driver under ThreadSanitizer.
//
// Not here: the matrix of runs (test_t21_joint.cpp); the refusals and the plan-time life of the job
// (test_multi_cluster.cpp).

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"

#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/scene.hpp"
#include "t21/scenes.hpp"

namespace bdsm::t21 {

// ===========================================================================================================
// The joint scenes
// ===========================================================================================================

/// How a member of a joint scene stands in the job.
enum class Role : std::uint8_t {
  sampled,  ///< stepped per sample (MultiClusterJob::add_cluster): the first such member is participant 0's,
            ///< another's driver whoever claims it runs; an assembly's trailing outputs in a unit of its own
  whole,    ///< stepped whole by one participant (add_whole): a sub-block unit
};

/// A member: a scene of the library, its role, and the sample of its own run at which the joint run starts.
struct JointMember {
  const char* scene;            ///< its name in the library
  Role role = Role::sampled;    ///< how it stands in the job
  std::int64_t from = 0;        ///< at the quick length, and at the full one unless full_from says
  std::int64_t tsan_from = 0;   ///< at the TSan cut, whose schedules are compressed
  std::int64_t full_from = -1;  ///< at the full length (-1: from), whose schedules may be stretched
  /// The start at `length`.
  [[nodiscard]] std::int64_t start(Length length) const noexcept {
    return length == Length::tsan ? tsan_from : length == Length::full && full_from >= 0 ? full_from : from;
  }
};

/// A joint scene: its name and its members, in the job's list order.
struct JointScene {
  const char* name;                  ///< what BDSM_T21_SCENE and joint_scene() call it
  std::vector<JointMember> members;  ///< the first `sampled` one is the main cluster
};

/// Every joint scene (the P3 plan, P3.5; read-tests.md 3.5):
///   key_beside_key     the scene ADR-0003 5.2 asks for, two clusters, one of them a sub-block unit: the
///                      wired key per sample, a string key on its own board stepped whole, struck at other
///                      times;
///   two_drivers        the same two, both per sample: the string key's driver is claimed;
///   four_clusters      four clusters, two per sample and two whole (one a scene with efforts inside jobs);
///   claim_order        a main cluster beside two claimable ones, wired keys each with a trailing output unit
///                      (the FDN and the mics): the claim order's scene (rules R8 to R8c). The main cluster
///                      is a long one (the typical scene with efforts inside jobs), so that workers come in
///                      time for both drivers;
///   piano_beside_keys  a main cluster of many units and phases (the typical scene, its board split) beside
///                      one with sub-stepped groups' phases besides its rows' and one retuned at its ticks:
///                      participants help every one of them;
///   chords_beside_key  three KeyChords, the main cluster (its strings units), a claimed one and one stepped
///                      whole, beside the wired key stepped whole, its FDN and mics in the unit: with the
///                      scenes above, every assembly in the job both ways.
[[nodiscard]] inline const std::vector<JointScene>& joint_scenes() {
  static const std::vector<JointScene> scenes = {
      {"key_beside_key", {{"wired_key", Role::sampled, 701, 200}, {"damped_key_60_k4", Role::whole}}},
      {"two_drivers", {{"wired_key", Role::sampled, 701, 200}, {"damped_key_60_k4", Role::sampled}}},
      {"four_clusters",
       {{"damped_key_84_k2", Role::sampled, 1003, 340},
        {"wired_key", Role::sampled, 1811, 170, 4111},
        {"damped_key_43_k2", Role::whole, 1130, 345},
        {"subnormal", Role::whole}}},
      {"claim_order",
       {{"typical_efforts", Role::sampled},
        {"wired_key", Role::sampled, 1701, 200},
        {"wired_key", Role::sampled, 2033, 170}}},
      {"piano_beside_keys",
       {{"typical_ranges", Role::sampled}, {"shared_keys", Role::sampled}, {"retune", Role::sampled}}},
      {"chords_beside_key",
       {{"chord_units", Role::sampled},
        {"top_chord_ff_2", Role::sampled, 1401, 600},
        {"top_chord_ff_2", Role::whole},
        {"wired_key", Role::whole, 701, 200}}},
  };
  return scenes;
}

/// The joint scene called `name`, or null.
[[nodiscard]] inline const JointScene* joint_scene(std::string_view name) {
  for (const JointScene& s : joint_scenes())
    if (name == s.name) return &s;
  return nullptr;
}

namespace detail {

/// An observer that sees nothing: a lead-in's.
template <class T>
struct Unseen final : Observer<T> {
  /// Nothing, before a sample and after it.
  void begin_sample(std::int64_t /*k*/, bool /*audited*/) noexcept override {}
  void end_sample(std::int64_t /*k*/, bool /*audited*/) noexcept override {}
};

}  // namespace detail

/// A scene's serial reference standing at sample `from`: the samples before stepped serially, one at a time,
/// every third audited. Both twins of a member start so, one kept as the reference, the other's scene taken
/// back for the joint job (ReferenceStepper::release). Null if the scene could not be built.
template <class T>
std::unique_ptr<ReferenceStepper<T>> stepped_to(const SceneEntry<T>& e, Length length, std::uint64_t seed,
                                                std::int64_t from) {
  auto s = std::make_unique<ReferenceStepper<T>>(e.build(length, seed));
  detail::Unseen<T> unseen;
  for (std::int64_t k = 0; k < from && s->error() == nullptr; ++k)
    if (!s->step_block(1, k % 3 == 1, unseen)) return nullptr;
  return s;
}

// ===========================================================================================================
// The candidate: every member in one job
// ===========================================================================================================

/// What a joint case covers beside JobCoverage's counts: on whose thread the claimed drivers and the whole
/// clusters ran, and the outputs that trailed.
struct JointCoverage {
  JobCoverage jobs;                     ///< the executor's and the jobs' counts
  std::int64_t drivers_on_caller = 0;   ///< claimed drivers' jobs that ran on the caller (late or absent
                                        ///< workers)
  std::int64_t drivers_on_workers = 0;  ///< ... and on a worker
  std::int64_t workers_drove_all = 0;   ///< jobs, with claimed drivers, whose every one ran on a worker
  std::int64_t wholes_on_caller = 0;    ///< whole clusters' jobs that ran on the caller
  std::int64_t wholes_on_workers = 0;   ///< ... and on a worker
  std::int64_t deferred_lanes = 0;      ///< members' jobs whose outputs trailed their cluster
  std::int64_t echoes = 0;              ///< jobs with a further trailing unit per sampled member (Echo),
                                        ///< each mixed once in the job
};

/// An executor of some type and the few things a joint candidate asks of it: made by joint_executor.
template <class T>
struct JointExecutor {
  std::shared_ptr<void> owner;                        ///< the executor, owned by its own type (a pool is
                                                      ///< never deleted through Executor)
  rt::Executor* ex = nullptr;                         ///< the same, as the interface
  std::function<Status(MultiClusterJob<T>&)> bind;    ///< binds a job to it, with its wait policy
  std::function<std::uint64_t()> jobs;                ///< jobs it has run (jobs_run)
  std::function<void(JobCoverage&, int)> add_counts;  ///< its workers' counts, once quiesced
  std::unique_ptr<bdsmtest::Watchdog> watchdog;       ///< a pool's, dumping it (null for the others)
};

/// The executor of `spec`'s policy and participants (with_executor), wrapped.
template <class T>
JointExecutor<T> joint_executor(const CandidateSpec& spec) {
  return with_executor<JointExecutor<T>>(
      spec, []<class Exec, class Wait>(std::unique_ptr<Exec> ex) -> JointExecutor<T> {
        JointExecutor<T> j;
        Exec* const e = ex.get();
        j.bind = [e](MultiClusterJob<T>& job) { return job.template bind_executor<Wait>(*e); };
        j.jobs = [e] { return jobs_run(*e); };
        j.add_counts = [e](JobCoverage& cov, int p) { add_pool_counts(*e, p, cov); };
        if constexpr (DumpsState<Exec>)
          j.watchdog =
              std::make_unique<bdsmtest::Watchdog>("T21 joint candidate", [e](std::FILE* f) { e->dump(f); });
        j.ex = e;
        j.owner = std::shared_ptr<Exec>(std::move(ex));
        return j;
      });
}

/// A trailing unit beside a member's own (MultiClusterJob::add_trailing; TrailingJobHooks): it echoes the
/// clock the member's driver captured before each sample. One that ran before the capture of its sample would
/// echo another job's, which after_job, on participant 0, sees (and ThreadSanitizer the race).
struct EchoTrail {
  std::int64_t seen[kMaxJob] = {};  ///< the driver's captures: the cluster's clock before each sample
  std::int64_t out[kMaxJob] = {};   ///< the unit's output
  std::int64_t clock = 0;           ///< the clock before the job (participant 0's, before run_job)
  std::int64_t jobs = 0;            ///< after_job calls
  bool wrong = false;               ///< some output was not its sample's
  /// Sample s's capture echoed, on the unit's participant.
  template <bool Audit>
  void trail(int s) noexcept BDSM_NONBLOCKING {
    out[s] = seen[s];
  }
  /// The job's echoes checked, on participant 0.
  template <bool Audit>
  void after_job(int samples) noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < samples; ++s) wrong = wrong || out[s] != clock + s;
    ++jobs;
  }
};

/// The observer a member's hooks call: the lane's, with the thread its job's first sample ran on, and the
/// echo's captures.
template <class T>
struct WhereObserver final : Observer<T> {
  Observer<T>* inner = nullptr;         ///< the lane's comparing observer
  const Cluster<T>* cluster = nullptr;  ///< the member's
  EchoTrail* echo = nullptr;            ///< its echo, or null
  std::int64_t first = 0;               ///< the job's first sample in the member's run
  std::thread::id ran_on;  ///< who stepped the job: its driver's write, read after run() returned
  /// Before sample k: the thread and the echo's capture noted, then the lane's.
  void begin_sample(std::int64_t k, bool audited) noexcept override {
    ran_on = std::this_thread::get_id();
    if (echo != nullptr) echo->seen[k - first] = cluster->sample_time();
    inner->begin_sample(k, audited);
  }
  /// Once sample k's step is done, and after it: the lane's.
  void stepped(std::int64_t k, bool audited) noexcept override { inner->stepped(k, audited); }
  void end_sample(std::int64_t k, bool audited) noexcept override { inner->end_sample(k, audited); }
};

/// A member stepped whole (bdsm::WholeJobUnit): its scene's serial step for the job's samples, or its
/// assembly's process() of all of them in one call, with its efforts applied before their samples and the
/// observer around each. It runs on whichever participant claims it.
template <class T>
struct WholeMember {
  Scene<T>* scene = nullptr;           ///< the member's scene
  AssemblyRef<T> assembly;             ///< the scene's, or none
  WhereObserver<T>* obs = nullptr;     ///< the member's observer
  JobSchedule<T>* schedule = nullptr;  ///< the member's event counts
  std::int64_t first = 0;              ///< the job's first sample in the scene's run
  CallBuffers buffers;                 ///< an assembly's call (Scene::begin_call, before the job)
  std::vector<Event> efforts;          ///< the job's external efforts, in order (room for the whole schedule)
  AssemblyJobObserver<T> adapter;      ///< an assembly's process() to the observer

  // The scene's and the observer's members are virtual and unannotated: the escape for these bodies, as
  // candidates.hpp's hooks. They allocate nothing.
  BDSM_POOLS_ESCAPE_BEGIN
  /// The job's samples.
  template <bool Audit>
  void run(int samples) noexcept BDSM_NONBLOCKING {
    if (assembly.bridge_key != nullptr) {
      assembly.bridge_key->template process<Audit>(buffers.out0, buffers.out1, samples,
                                                   buffers.bridge_telemetry, &adapter);
    } else if (assembly.chord != nullptr) {
      assembly.chord->template process<Audit>(buffers.out0, samples, &adapter);
    } else if (assembly.string_key != nullptr) {
      assembly.string_key->template process<Audit>(buffers.out0, samples, buffers.key_telemetry, &adapter);
    } else {
      std::size_t next = 0;
      for (int s = 0; s < samples; ++s) {
        for (; next < efforts.size() && efforts[next].sample == first + s; ++next)
          schedule->count(efforts[next], scene->apply(efforts[next]));
        obs->begin_sample(first + s, Audit);
        scene->step(Audit);
        obs->end_sample(first + s, Audit);
      }
    }
  }
  /// Nothing to mix: every output is compared where it is made.
  template <bool Audit>
  void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
  BDSM_POOLS_ESCAPE_END
};

/// A joint scene stepped as one job of several clusters on one executor (the file comment): the scenes, the
/// job, and per member what its hooks or its unit read. run_joint makes it and holds each member's lane
/// (JointLane) against its reference. Not copyable.
template <class T>
class JointJob {
 public:
  /// The scenes (standing at `from`, one per member), listed in the job and bound to the executor of `spec`;
  /// a refusal is error().
  JointJob(const JointScene& joint, std::vector<std::unique_ptr<Scene<T>>> scenes,
           std::vector<std::int64_t> from, const CandidateSpec& spec, JointCoverage* coverage)
      : ex_(joint_executor<T>(spec)),
        spec_(spec),
        coverage_(coverage),
        rng_(spec.seed * 0x2545F4914F6CDD1DULL + 77),
        members_(scenes.size()) {
    p_ = ex_.ex->max_participants();
    // 1. The members, and the job's room for them.
    typename MultiClusterJob<T>::Capacity cap;
    cap.max_participants = p_;
    for (std::size_t i = 0; i < members_.size(); ++i) {
      Member& m = members_[i];
      m.role = joint.members[i].role;
      m.k = from[i];
      m.scene = std::move(scenes[i]);
      if (m.scene == nullptr) {
        error_ = "a member's scene could not be built";
        return;
      }
      m.assembly = m.scene->assembly();
      m.cluster = cluster_of(m);
      m.clusters = top_clusters(m.scene->parts());
      m.schedule.start(m.scene.get(), m.k);
      for (const TwoAxisBridge<T>* b : m.scene->parts().bridges) m.holds.push_back(b);
      for (const HighBandTail<T>* t : m.scene->parts().tails) m.holds.push_back(t);
      cap.objects += static_cast<int>(m.holds.size()) + BridgeKey<T>::kJobObjects;  // the most any takes
      if (m.role == Role::whole)
        ++cap.whole;
      else
        cap.add(m.cluster->capacity());
      if (m.role == Role::sampled && spec_.echo != Echo::none) {
        ++cap.trailing;
        m.where.echo = &m.echo;
      }
      m.where.cluster = m.cluster;
      m.adapter.scene = m.scene.get();
      m.adapter.obs = &m.where;
      m.hooks.scene = m.scene.get();
      m.hooks.obs = &m.where;
      m.unit.scene = m.scene.get();
      m.unit.assembly = m.assembly;
      m.unit.obs = &m.where;
      m.unit.schedule = &m.schedule;
      m.unit.efforts.reserve(m.scene->events().size());
      m.unit.adapter = m.adapter;
    }
    // 2. The job: every member listed by its role, prepared, bound.
    arena_ = std::make_unique<HeapArena>(MultiClusterJob<T>::required_bytes(cap));
    if (job_.init(*arena_, cap) != Status::ok) {
      error_ = "the job of several clusters could not be made";
      return;
    }
    if (spec_.echo == Echo::first && !list_echoes()) return;
    for (Member& m : members_)
      if (!list(m)) {
        error_ = "a member was refused";
        return;
      }
    if (spec_.echo == Echo::behind && !list_echoes()) return;
    if (job_.prepare() != Status::ok || ex_.bind(job_) != Status::ok) {
      error_ = "the job of several clusters was refused";
      return;
    }
    for (Member& m : members_)
      if (m.index >= 0) m.maps.room_for(m.cluster->job_plan(), p_);
    cov_.jobs.threaded_runs = threaded(spec_.policy) && p_ >= 2 ? 1 : 0;
  }
  /// Quiesces the executor (the job's end), then adds the run's coverage into the case's.
  ~JointJob() {
    job_.unbind_executor();
    ex_.add_counts(cov_.jobs, p_);
    if (cov_.jobs.threaded_runs > 0 && cov_.jobs.worker_jobs > 0) cov_.jobs.threaded_runs_with_workers = 1;
    if (coverage_ == nullptr) return;
    coverage_->jobs.add(cov_.jobs);
    coverage_->drivers_on_caller += cov_.drivers_on_caller;
    coverage_->drivers_on_workers += cov_.drivers_on_workers;
    coverage_->workers_drove_all += cov_.workers_drove_all;
    coverage_->wholes_on_caller += cov_.wholes_on_caller;
    coverage_->wholes_on_workers += cov_.wholes_on_workers;
    coverage_->deferred_lanes += cov_.deferred_lanes;
    coverage_->echoes += cov_.echoes;
  }
  JointJob(const JointJob&) = delete;
  JointJob& operator=(const JointJob&) = delete;

  /// No worker is inside the job on return.
  void quiesce() noexcept { job_.quiesce(); }
  /// Why the candidate stopped, or null.
  [[nodiscard]] const char* error() const noexcept { return error_; }
  /// Its executor's policy, by name, and participants.
  [[nodiscard]] const char* policy() const noexcept { return policy_name(spec_.policy); }
  [[nodiscard]] int participants() const noexcept { return p_; }
  /// Member i's scene, and the next sample of its run.
  [[nodiscard]] const Scene<T>& scene(std::size_t i) const noexcept { return *members_[i].scene; }
  [[nodiscard]] std::int64_t position(std::size_t i) const noexcept { return members_[i].k; }
  /// Member i's events taken and refused so far.
  [[nodiscard]] const EventCounts& taken(std::size_t i) const noexcept {
    return members_[i].schedule.taken();
  }
  [[nodiscard]] const EventCounts& refused(std::size_t i) const noexcept {
    return members_[i].schedule.refused();
  }
  /// Member i's outputs come after the job (a wired key per sample: its trailing output unit).
  [[nodiscard]] bool deferred(std::size_t i) const noexcept {
    const BridgeKey<T>* const key = members_[i].assembly.bridge_key;
    return key != nullptr && members_[i].role == Role::sampled && key->outputs_deferred();
  }
  /// The longest job member i allows from here: to its scene's end or its own clusters' next tick.
  [[nodiscard]] int max_job(std::size_t i) const noexcept {
    if (error_ != nullptr) return 0;
    const Member& m = members_[i];
    std::int64_t n = std::min<std::int64_t>(kMaxJob, m.scene->samples() - m.k);
    for (const Cluster<T>* c : m.clusters) n = std::min<std::int64_t>(n, samples_to_tick(c->sample_time()));
    return static_cast<int>(std::max<std::int64_t>(n, 0));
  }
  /// The executor's block, opened by the run's first lane for all.
  void begin_block() noexcept {
    if (error_ == nullptr && ex_.ex->begin_block(++block_, p_) != Status::ok)
      error_ = "begin_block was refused";
  }
  /// That block closed.
  void end_block() noexcept { ex_.ex->end_block(); }

  /// Member i's part of the next job: n samples, Audit audit, its records compared by obs. The members come
  /// in order; the last one's call runs the job. False: the candidate has stopped (error()).
  [[nodiscard]] bool open(std::size_t i, int n, bool audit, Observer<T>& obs) noexcept {
    if (error_ != nullptr || i != armed_ || n < 1 || n > max_job(i))
      return fail("a member's part was refused");
    Member& m = members_[i];
    m.where.inner = &obs;
    ++armed_;
    if (!open_member(m, n)) return false;
    if (armed_ < members_.size()) return true;
    armed_ = 0;
    return audit ? run<true>(n) : run<false>(n);
  }

 private:
  /// A member: its scene, its place in the job, and what the job calls for it.
  struct Member {
    std::unique_ptr<Scene<T>> scene;          ///< its twin of the scene
    Role role = Role::sampled;                ///< how it stands in the job
    AssemblyRef<T> assembly;                  ///< the scene's, or none
    Cluster<T>* cluster = nullptr;            ///< the cluster the job steps
    std::vector<const Cluster<T>*> clusters;  ///< whose ticks bound a job
    std::vector<const void*> holds;           ///< a cluster scene's bridges and tails, declared to the job
    int index = -1;                           ///< its index among the job's per-sample clusters
    std::int64_t k = 0;                       ///< the next sample of its scene
    JobSchedule<T> schedule;                  ///< its events
    MapDraws maps;                            ///< its preferred owners' draws
    WhereObserver<T> where;                   ///< its lane's observer, and who ran it
    SceneJobHooks<T> hooks;                   ///< per sample, a cluster scene
    AssemblyJobObserver<T> adapter;           ///< per sample, an assembly scene
    EchoTrail echo;                           ///< its further trailing unit, where the run has them
    WholeMember<T> unit;                      ///< stepped whole
  };

  /// The candidate stopped, for the first reason given. False.
  bool fail(const char* why) noexcept {
    if (error_ == nullptr) error_ = why;
    return false;
  }
  /// The cluster a member's job steps. StringKey shows its cluster const only: the job is told of it by the
  /// key itself (join), and the candidate only sets its preferred owners, which change no bit.
  static Cluster<T>* cluster_of(Member& m) {
    if (m.scene->stepped_cluster() != nullptr) return m.scene->stepped_cluster();
    if (m.assembly.bridge_key != nullptr) return &m.assembly.bridge_key->cluster();
    if (m.assembly.chord != nullptr) return &m.assembly.chord->cluster();
    return const_cast<Cluster<T>*>(&std::as_const(*m.assembly.string_key).cluster());
  }
  /// The member in the job by its role: a cluster scene through the job itself, an assembly through its own
  /// calls.
  bool list(Member& m) {
    const std::span<const void* const> holds(m.holds);
    if (m.role == Role::whole) {
      if (m.assembly.bridge_key != nullptr) return m.assembly.bridge_key->join_whole(job_, &m.unit);
      if (m.assembly.chord != nullptr) return m.assembly.chord->join_whole(job_, &m.unit);
      if (m.assembly.string_key != nullptr) return m.assembly.string_key->join_whole(job_, &m.unit);
      return job_.add_whole(*m.cluster, &m.unit, holds);
    }
    if (m.assembly.bridge_key != nullptr)
      m.index = m.assembly.bridge_key->join(job_);
    else if (m.assembly.chord != nullptr)
      m.index = m.assembly.chord->join(job_);
    else if (m.assembly.string_key != nullptr)
      m.index = m.assembly.string_key->join(job_);
    else
      m.index = job_.add_cluster(*m.cluster, &m.hooks, holds);
    return m.index >= 0;
  }
  /// An echo behind every member stepped per sample, each member's index the place it has or will have.
  bool list_echoes() {
    int index = 0;
    for (Member& m : members_)
      if (m.role == Role::sampled && !job_.add_trailing(index++, &m.echo)) return fail("an echo was refused");
    return true;
  }
  /// The member's events of the job, and where its samples and records start.
  bool open_member(Member& m, int n) noexcept {
    m.unit.efforts.clear();
    const auto effort = [this, &m](const Event& e, int offset) noexcept {
      if (m.role == Role::whole) {
        m.unit.efforts.push_back(e);  // the unit applies it before its sample, and counts it
        return;
      }
      const bool took =
          m.scene->stepped_cluster() != nullptr && stage_effort(*m.scene, *m.cluster, e, offset, error_);
      cov_.jobs.staged += took ? 1 : 0;
      m.schedule.count(e, took);
    };
    if (!m.schedule.open(m.k, n, error_, effort)) return false;
    m.hooks.first = m.adapter.first = m.unit.first = m.unit.adapter.first = m.where.first = m.k;
    m.echo.clock = m.cluster->sample_time();
    if (m.scene->stepped_cluster() != nullptr) return true;
    const CallBuffers b = m.scene->begin_call();
    m.unit.buffers = b;
    if (m.role == Role::whole) return true;
    if (m.assembly.bridge_key != nullptr)
      m.assembly.bridge_key->open_job(b.out0, b.out1, b.bridge_telemetry, &m.adapter);
    else if (m.assembly.chord != nullptr)
      m.assembly.chord->open_job(b.out0, &m.adapter);
    else
      m.assembly.string_key->open_job(b.out0, b.key_telemetry, &m.adapter);
    return true;
  }
  /// The job of n samples of every member, checked: it ran as one job, no driver faulted, every member's
  /// clock moved by n (read here, right after run() returned: the file comment), no input is left.
  template <bool Audit>
  bool run(int n) noexcept {
    for (Member& m : members_)
      if (spec_.redraw_maps && m.index >= 0 && m.cluster->sample_time() % kControlPeriod == 0 &&
          rng_() % 3 == 0 && !redraw_maps(m))
        return false;
    const int cap = 1 + static_cast<int>(rng_() % static_cast<std::uint64_t>(p_));
    const std::uint64_t before = ex_.jobs();
    std::int64_t clocks = 0;
    for (const Member& m : members_) clocks += m.cluster->sample_time();
    const Status st = job_.template run_job<Audit>(n, cap);
    for (const Member& m : members_) clocks -= m.cluster->sample_time();
    if (st != Status::ok) return fail("a joint job was refused");
    if (clocks != -static_cast<std::int64_t>(n) * static_cast<std::int64_t>(members_.size()))
      return fail("a member's clock did not move by the job's samples: run() returned early");
    if (ex_.jobs() != before + 1) return fail("the samples did not run as one job");
    if (job_.last_fault() != Status::ok) return fail("a joint job faulted");
    const std::thread::id caller = std::this_thread::get_id();
    const std::int64_t drove[2] = {cov_.drivers_on_caller, cov_.drivers_on_workers};
    for (std::size_t i = 0; i < members_.size(); ++i) {
      Member& m = members_[i];
      if (m.cluster->staged_inputs() != 0) return fail("a joint job left inputs staged");
      if (m.echo.wrong) return fail("a trailing unit ran before its driver's captures");
      if (m.where.echo != nullptr && m.echo.jobs != cov_.jobs.jobs + 1)
        return fail("a further trailing unit was not mixed once in the job");
      const bool here = m.where.ran_on == caller;
      if (m.role == Role::whole)
        ++(here ? cov_.wholes_on_caller : cov_.wholes_on_workers);
      else if (m.index > 0)
        ++(here ? cov_.drivers_on_caller : cov_.drivers_on_workers);
      else if (!here)
        return fail("the main cluster's driver ran on a worker");
      cov_.deferred_lanes += deferred(i) ? 1 : 0;
      m.k += n;
    }
    if (cov_.drivers_on_caller == drove[0] && cov_.drivers_on_workers > drove[1]) ++cov_.workers_drove_all;
    if (ex_.watchdog != nullptr) ex_.watchdog->tick();
    ++cov_.jobs.jobs;
    cov_.echoes += spec_.echo != Echo::none ? 1 : 0;
    cov_.jobs.samples += n;
    cov_.jobs.audited_jobs += Audit ? 1 : 0;
    cov_.jobs.caps |= 1U << static_cast<unsigned>(cap - 1);
    return true;
  }
  /// New preferred owners for every table of a per-sample member, for every cap.
  bool redraw_maps(Member& m) noexcept {
    const char* const why =
        m.maps.draw(m.cluster->job_plan(), p_, rng_,
                    [this, &m](JobTable table, int cap, std::span<const std::uint32_t> order,
                               std::span<const std::uint32_t> starts) noexcept {
                      return job_.set_preference(m.index, table, cap, order, starts);
                    });
    if (why != nullptr) return fail(why);
    ++cov_.jobs.maps_redrawn;
    return true;
  }

  JointExecutor<T> ex_;      ///< first, so it goes last: the job and the members quiesce it as they go
  CandidateSpec spec_;       ///< the policy, P, the seed, the maps' redraw, the elastic options
  JointCoverage* coverage_;  ///< the case's coverage, which the destructor adds to (nullable)
  JointCoverage cov_;        ///< this run's
  std::mt19937_64 rng_;      ///< the candidate's draws: each job's cap, the maps
  std::vector<Member> members_;
  std::unique_ptr<HeapArena> arena_;  ///< the job's records and plan
  MultiClusterJob<T> job_;            ///< after the members: it lets them go before they go
  int p_ = 1;                         ///< P: the executor's participants, and the job's bound
  std::uint64_t block_ = 0;           ///< the executor's last block id
  std::size_t armed_ = 0;             ///< members whose part of the next job is open
  const char* error_ = nullptr;       ///< why the candidate stopped (null: it has not)
};

/// Member i of a joint candidate as a lane's stepper (driver.hpp's Stepper): step_block opens its part of the
/// job, the last member's runs it. The lanes own the candidate together.
template <class T>
class JointLane final : public Stepper<T> {
 public:
  /// Member i of `joint`.
  JointLane(std::shared_ptr<JointJob<T>> joint, std::size_t i) : joint_(std::move(joint)), i_(i) {}
  // The Stepper's members (driver.hpp), each the candidate's for member i; the block's two run once, for the
  // first member.
  [[nodiscard]] const char* policy() const noexcept override { return joint_->policy(); }
  [[nodiscard]] int participants() const noexcept override { return joint_->participants(); }
  [[nodiscard]] const Scene<T>& scene() const noexcept override { return joint_->scene(i_); }
  [[nodiscard]] const char* error() const noexcept override { return joint_->error(); }
  [[nodiscard]] bool defers_outputs() const noexcept override { return joint_->deferred(i_); }
  [[nodiscard]] std::int64_t position() const noexcept override { return joint_->position(i_); }
  [[nodiscard]] int max_job() const noexcept override { return joint_->max_job(i_); }
  void begin_block(int /*samples*/) noexcept override {
    if (i_ == 0) joint_->begin_block();
  }
  [[nodiscard]] bool step_block(int n, bool audit, Observer<T>& obs) noexcept override {
    return joint_->open(i_, n, audit, obs);
  }
  void end_block() noexcept override {
    if (i_ == 0) joint_->end_block();
  }
  [[nodiscard]] const EventCounts& taken() const noexcept override { return joint_->taken(i_); }
  [[nodiscard]] const EventCounts& refused() const noexcept override { return joint_->refused(i_); }

 private:
  std::shared_ptr<JointJob<T>> joint_;  ///< the candidate, shared by its lanes
  std::size_t i_;                       ///< the member
};

// ===========================================================================================================
// A run
// ===========================================================================================================

/// A joint run's outcome: every member's report, and why it failed.
struct JointReport {
  bool ok = false;               ///< no member failed and the candidate did not stop
  std::string failure;           ///< the candidate's error, or else the member's that failed (empty when ok)
  std::vector<RunReport> lanes;  ///< a report per member, in the scene's order (none: the job was refused)

  /// The failure, if any, then every lane's line.
  [[nodiscard]] std::string summary() const {
    std::string s = ok ? "" : "FAILED: " + failure;
    for (const RunReport& r : lanes) s += (s.empty() ? "" : "\n") + r.summary();
    return s;
  }
};

/// Runs joint scene `joint` at a length and seed: each member's reference beside the joint candidate of
/// `spec` (the file comment), over the samples the shortest member has from its start, the jobs cut and the
/// audits drawn by `config` (its scene name becomes "<joint>.<i>:<member>").
template <class T>
JointReport run_joint(const JointScene& joint, Length length, std::uint64_t seed, const CandidateSpec& spec,
                      const RunConfig& config, JointCoverage* coverage) {
  JointReport out;
  const std::span<const SceneEntry<T>> lib = library<T>();
  std::vector<std::unique_ptr<ReferenceStepper<T>>> references;
  std::vector<std::unique_ptr<Scene<T>>> scenes;
  std::vector<std::int64_t> from;
  for (const JointMember& m : joint.members) {
    const auto e = std::find_if(lib.begin(), lib.end(),
                                [&m](const SceneEntry<T>& x) { return std::string_view(x.name) == m.scene; });
    if (e == lib.end()) {
      out.failure = std::string(joint.name) + ": no scene " + m.scene + " in the library";
      return out;
    }
    from.push_back(m.start(length));
    references.push_back(stepped_to(*e, length, seed, from.back()));
    std::unique_ptr<ReferenceStepper<T>> twin = stepped_to(*e, length, seed, from.back());
    scenes.push_back(twin != nullptr ? twin->release() : nullptr);
  }
  const auto candidate = std::make_shared<JointJob<T>>(joint, std::move(scenes), from, spec, coverage);
  const auto stopped = [&] {
    if (candidate->error() != nullptr) out.failure = candidate->error();
    return candidate->error() != nullptr;
  };
  if (stopped()) return out;
  std::vector<std::unique_ptr<Lane<T>>> lanes;
  for (std::size_t i = 0; i < references.size(); ++i) {
    RunConfig cfg = config;
    cfg.scene = std::string(joint.name) + "." + std::to_string(i) + ":" + joint.members[i].scene;
    cfg.threaded_from = from[i];
    lanes.push_back(std::make_unique<Lane<T>>(cfg, std::move(references[i]),
                                              std::make_unique<JointLane<T>>(candidate, i)));
  }
  out.lanes = run_lanes<T>(lanes, config);
  // A job that returned early may have left a worker inside a member, whose hooks write into its lane: out
  // of it before the lanes go.
  candidate->quiesce();
  // What made the run stop: the candidate's error, else the lane that failed by itself, not those it stopped.
  (void)stopped();
  for (const bool stopped_too : {false, true})
    for (const RunReport& r : out.lanes)
      if (!r.ok && out.failure.empty() &&
          (stopped_too || r.failure.find(": the run stopped at sample ") == std::string::npos))
        out.failure = r.failure;
  out.ok = !out.lanes.empty() && out.failure.empty();
  return out;
}

}  // namespace bdsm::t21
