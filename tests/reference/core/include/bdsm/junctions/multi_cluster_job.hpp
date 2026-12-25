#pragma once
// -- Junctions / MultiClusterJob: several solver clusters in one job of one executor ------------------------
// OBJECT:    one job plan (rt::JobPlan) over several solver clusters that share nothing (a piano beside a
//            drum; keys on boards of their own): clusters stepped sample by sample, each by its own
//            schedule S1 (cluster_job.hpp), the first driven by the caller and every other by whichever
//            participant claims its driver; clusters stepped whole by one participant; and units that
//            trail a cluster's samples; with the memory the plan is built in, its binding to an
//            executor, and the run of up to one control period's samples of all of them.
// INVARIANT: a job gives each per-sample cluster the bits of as many calls of its step<Audit>() with its
//            hooks around each, and each whole unit and trailing unit the bits of its own serial calls,
//            at every participant count and arrival order (Level 0, ADR-0003 2.1); no two clusters of a
//            built job hold one object; every driver stands before its cluster's trailing units; no
//            job crosses a control tick of a per-sample cluster; no worker is inside the job while a
//            member's plan, memory or parts change (a member's prepare() and init(), and its
//            destruction, quiesce the job's executor first, and the job runs again only once it is
//            prepared again); the job functions are nonblocking (BDSM_NONBLOCKING) and allocate nothing.
// ENFORCED:  structural (each cluster runs the functions of its own job, unchanged, on its own state; the
//            sub-block units' outputs are mixed by participant 0, in plan order); a refusal at plan time:
//            add_* (a bound cluster and one in another job, R12), prepare() (shared objects, the participant
//            bounds) and rt::JobPlan::init (the claim order, R8c); test: test_multi_cluster.cpp (the
//            refusals, one case per kind of shared object; the capacity's bytes; who quiesces; each member's
//            bits and the mix's order; the misuse fuzz) and tests/cpp/t21/test_t21_joint.cpp (the
//            assemblies' clusters side by side, every record against a serial twin's, at P = 1 to 8); the
//            mutants M7, M8, M9, M22a and M22b on those scenes (scripts/mutants); the Cortex-M7's compile
//            and symbol check (tests/embedded/firmware_multi.cpp); static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests (clang 20+). That a whole unit steps its own cluster
//            alone, and that a cluster's owner declares what it holds beside the cluster, are conventions:
//            nothing can check them.
// SEE:       ADR-0003 5.2 (its amendment of 2026-12-14: several solver clusters in one job; its protocol
//            note's follow-up A: the claim order), 4.9 (trailing units); rt/job.hpp (the protocol, the
//            sub-block units, R8-R8c); cluster_job.hpp (a cluster's driver and units); job_plan.hpp (a
//            cluster's plan and its spec, TrailingJobHooks); the P3 plan, P3.5.
//
// Why one job for several clusters. An engine may advance several coupled systems in one block: a piano,
// and beside it a drum with an air cavity and a head of its own. Each is a solver cluster (cluster.hpp), and
// two clusters that share nothing can run at the same time. Two jobs one after the other would leave the
// second waiting for the first's serial steps, and two executors would fight over the cores; so ADR-0003
// 5.2's amendment puts them in one job of one pool, whose participants help wherever there is work.
//
// Who runs what. Every cluster of the job is listed as one of two kinds, and units can trail either kind of
// driver:
//
//   listed as     its work is                                   run by
//   add_cluster   the first: the main cluster's driver, its      participant 0, the caller (the audio thread)
//                 schedule S1 over the job's samples
//                 any other: its driver, one sub-block unit      whichever participant claims it, once
//                 every one's phase units (rows, strings,        its driver's participant, any other that
//                 ranges, groups)                                holds no unit that waits (R8a), and one that
//                                                                trails the cluster, while it waits
//                 its hooks' trailing unit, if its capacity      a participant that holds nothing, once the
//                 has one                                        cluster's driver is claimed (R8b)
//   add_whole     the cluster's whole job, one plain unit: its   whichever participant claims it, once
//                 serial step() per sample, or its assembly's
//                 process()
//   add_trailing  a further unit that trails a per-sample        as a hooks' trailing unit
//                 cluster's samples
//
// A participant drives at most one cluster at a time, and helps no other while it does: a driver waits for
// its own phases' counts, so letting it wait on another cluster too could leave two participants each waiting
// for the other. Which cluster gains from which kind is a choice the owner makes (a cluster too small to
// share is cheaper whole: it opens no phase); work shared across clusters, such as a kit's air, is the later
// couplings' decision (milestones M7 and M9).
//
// Plan order. The sub-block units stand in the order they were added (each claimable driver, its hooks'
// trailing unit right after it), and the main cluster's hooks' trailing unit last: a worker that comes free
// takes a driver or a whole cluster before it settles behind the main one. The protocol demands that every
// driver stand before the units that trail it (R8c: an order in which one participant can run them all), and
// prepare() refuses a list that breaks it. Participant 0 mixes the units' outputs in this order too, after
// the last unit is done: whole units and trailing units may name a function for it (after_job), so a sum of
// several outputs is one chain whoever ran them.
//
// Why no two clusters may share an object. Two clusters of one job run at once. A bank, a string, a string
// layout (its segments' rows lie side by side in one store), a sub-stepped group, its fast cluster or a part
// of it, a bridge or an output tail in two of them would be read and written by two participants, and no
// phase count orders their steps against each other. prepare() compares every object each cluster holds with
// every other's, by address: what a cluster can name itself (its banks, strings, layouts, groups, their fast
// clusters' parts, its job hooks and its commit hook's context, the units added for it), and what its owner
// declares beside it when it lists it (an assembly's bridge and output tail). Two clusters in one arena are
// no conflict: a cluster keeps no arena after its init(), and each object is its own.
//
// The life of a job, everything but run_job off the audio thread:
//
//   when             call                              what it does
//   plan time        init(arena, capacity)             the records and the plan's block carved; no member
//                    add_cluster, add_whole, ...       the clusters listed; each becomes a member
//                    prepare()                         the list checked; every member's plan put into one
//                    bind_executor<Wait>(ex)           the executor its jobs run on
//   audio, a block   run_job<Audit>(n, P)              n samples of every cluster, at most P participants
//   plan time        a member's prepare()              the job's executor quiesced; the job must be
//                                                      prepared again (its plan holds the member's units)
//                    a member's init(), destruction,   quiesced, and the job dissolved: every member let
//                    unbind_executor(); dissolve()     go, nothing listed
//
// A member runs in this job alone: it takes no executor of its own (Cluster::bind_executor refuses, which is
// also what keeps rule R12 for a cluster stepped whole: no job inside a job), and its own run_job refuses.
// Between two jobs its owner may still step it serially, strike it, update its host and, where the job steps
// it per sample, stage its inputs, as between a single cluster's jobs. A cluster stepped whole takes no
// staged input (the staging calls refuse): its unit adds its known efforts itself, before each step. A
// per-sample cluster's hooks run on the participant that drives it, which for every one but the first may be
// a worker; what they need of the audio thread belongs in after_job, which runs on participant 0 at the job's
// end.
//
// Its memory. init() carves the list's records, the spec's arrays and the block rt::JobPlan takes, for the
// most its capacity allows: the sum of what the per-sample clusters' plans can take (Capacity::add, from
// each cluster's own capacity) and the units beside them. Everything a cluster's units use stays in the
// cluster.
//
// Not here: a cluster's driver, phases and units (cluster_job.hpp); the protocol (rt/job.hpp); which clusters
// an engine lists and how it splits a block into jobs (the facade's, P6); couplings between clusters
// (milestones M7 and M9).

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm {

/// The work of a cluster stepped whole in a job of several (MultiClusterJob::add_whole):
///   template <bool Audit> void run(int samples)        the cluster's serial steps for the job's samples and
///       whatever goes with them (an assembly's process()), on whichever participant claimed the unit;
///   template <bool Audit> void after_job(int samples)  on participant 0, once every unit of the job is
///       done, in plan order: the unit's output mixed into the job's (nothing to mix: empty);
/// both noexcept and nonblocking (BDSM_NONBLOCKING).
template <class Unit>
concept WholeJobUnit = requires(Unit& u, int samples) {
  { u.template run<true>(samples) } noexcept;
  { u.template run<false>(samples) } noexcept;
  { u.template after_job<true>(samples) } noexcept;
  { u.template after_job<false>(samples) } noexcept;
};

/// Several solver clusters in one job (the file comment). Life cycle: init (from an arena); add_cluster,
/// add_whole, add_trailing; prepare(); bind_executor; then run_job on the audio thread, inside the
/// executor's block, once per sub-block. It owns no cluster, hooks, unit or arena: each must outlive its
/// membership (dissolve(), the job's or the cluster's destruction). No synchronization of its own: one
/// thread at a time calls it, never while run_job runs. T is the clusters' (Cluster).
template <class T>
class MultiClusterJob {
 public:
  // =========================================================================================================
  // Construction and plan time: capacity, storage, init
  // =========================================================================================================

  /// The most a job may list, and the participant bound: init carves its records and the plan's block for
  /// these counts. Every count >= 0, max_participants 1 .. rt::JobPlan::kMaxParticipants, each count and
  /// the clusters' units together at most rt::JobPlan::kMaxEntries.
  struct Capacity {
    int max_participants = 1;  ///< the most participants a job may run with (an executor's maximum at most)
    int whole = 0;             ///< clusters stepped whole (add_whole)
    int trailing = 0;          ///< trailing units beside the clusters' hooks' own (add_trailing)
    int objects = 0;           ///< objects declared beside the clusters (add_cluster's and add_whole's holds)
    int clusters = 0;          ///< per-sample clusters (add_cluster): add() counts them
    rt::JobPlan::Shape plan{};  ///< the most the per-sample clusters' plans take together (add())

    /// Room for one more per-sample cluster, of capacity `c` (Cluster::capacity()), whose participant bound
    /// must be this job's at least (prepare() refuses it otherwise). Returns this capacity.
    constexpr Capacity& add(const typename Cluster<T>::Capacity& c) noexcept {
      const rt::JobPlan::Shape s = Cluster<T>::job_shape(c);
      ++clusters;
      plan.clusters += s.clusters;
      plan.tables += s.tables;
      plan.units += s.units;
      plan.phases += s.phases;
      plan.subblocks += s.subblocks;
      if (s.max_table_units > plan.max_table_units) plan.max_table_units = s.max_table_units;
      return *this;
    }
  };

  /// Whether init takes capacity `c`: at least one per-sample cluster, and Capacity's limits.
  static constexpr bool capacity_fits(const Capacity& c) noexcept {
    constexpr auto kMost = static_cast<int>(rt::JobPlan::kMaxEntries);
    return c.max_participants >= 1 && c.max_participants <= rt::JobPlan::kMaxParticipants &&
           c.clusters >= 1 && c.clusters <= kMost && c.whole >= 0 && c.whole <= kMost && c.trailing >= 0 &&
           c.trailing <= kMost && c.objects >= 0 && c.objects <= kMost &&
           c.plan.units <= rt::JobPlan::kMaxEntries && c.plan.tables <= rt::JobPlan::kMaxEntries &&
           c.plan.phases <= rt::JobPlan::kMaxEntries && c.plan.subblocks <= rt::JobPlan::kMaxEntries &&
           c.plan.max_table_units <= rt::JobPlan::kMaxEntries;
  }

  /// The arena bytes init needs for capacity `c`, its padding included; SIZE_MAX for one it refuses.
  static constexpr std::size_t required_bytes(const Capacity& c) noexcept {
    if (!capacity_fits(c)) return std::numeric_limits<std::size_t>::max();
    const Counts n = counts(c);
    return Arena::bytes_for<Cluster<T>*>(n.members) + Arena::bytes_for<Unit>(n.units) +
           Arena::bytes_for<Object>(n.objects) + Arena::bytes_for<rt::ClusterSpec>(n.clusters) +
           Arena::bytes_for<rt::SubBlockSpec>(n.subblocks) + Arena::bytes_for<PlanGranule>(n.granules);
  }

  MultiClusterJob() noexcept = default;
  /// Neither copyable nor movable: its members and its job's participants hold its address.
  MultiClusterJob(const MultiClusterJob&) = delete;
  MultiClusterJob& operator=(const MultiClusterJob&) = delete;
  /// Quiesces the bound executor and lets every member go. The executor and the members must outlive it or
  /// have left before. Off the audio thread.
  ~MultiClusterJob() { dissolve(); }

  /// Carve an empty job for capacity `cap`: nothing listed, no executor. A job initialized before is
  /// dissolved first (its executor quiesced, its members let go) and its binding forgotten. init() reads
  /// nothing of the arena it was carved from, which may be gone, but of a bound job only after its quiesce():
  /// until then a worker late to leave the last job may read it. invalid_argument, before the arena is
  /// touched, for a capacity that capacity_fits refuses; out_of_memory for an arena too small: the job is
  /// then uninitialized. Plan time.
  Status init(Arena& arena, const Capacity& cap) noexcept {
    // 1. Let the members go (through their own list), then forget the plan and the views of the last arena.
    dissolve();
    job_.reset();
    forget();
    if (!capacity_fits(cap)) return Status::invalid_argument;
    // 2. The list's records, the spec's arrays, the plan's block (required_bytes counts exactly these).
    const Counts n = counts(cap);
    members_ = arena.alloc<Cluster<T>*>(n.members);
    units_ = arena.alloc<Unit>(n.units);
    objects_ = arena.alloc<Object>(n.objects);
    cluster_specs_ = arena.alloc<rt::ClusterSpec>(n.clusters);
    subblock_specs_ = arena.alloc<rt::SubBlockSpec>(n.subblocks);
    block_ = arena.alloc<PlanGranule>(n.granules);
    if (arena.failed()) {
      forget();
      return Status::out_of_memory;
    }
    cap_ = cap;
    initialized_ = true;
    return Status::ok;
  }
  /// init has succeeded (and no later one failed).
  [[nodiscard]] bool initialized() const noexcept { return initialized_; }

  // =========================================================================================================
  // Plan time: the clusters and units of the job
  // =========================================================================================================
  // Off the audio thread, never while run_job runs. Each call leaves the job unprepared: prepare() before the
  // next run_job. A refused call changes nothing.

  /// List cluster `c` as stepped per sample, with `hooks` around each of its samples (NoJobHooks by default:
  /// none), as Cluster::bind_executor takes them: its job hooks, and with a trail (TrailingJobHooks) its
  /// trailing output unit. The first one listed is the main cluster, driven by participant 0; another's
  /// driver is a sub-block unit at its place in the plan order, its hooks' trailing unit right after it.
  /// `holds` names the objects its samples work on beside the parts the cluster can name itself (an
  /// assembly's bridge and output tail), so that prepare() refuses another member that holds one too.
  /// Returns its index in this job, 0 upwards (set_preference, add_trailing), or -1: the job not
  /// initialized() or full (Capacity::clusters, objects), a cluster not initialized(), bound to an executor
  /// of its own, already in a job of several clusters, or a sub-stepped group's fast cluster; null hooks of a
  /// type of their own, or hooks with a trail on a cluster without a trailing unit
  /// (Cluster::Capacity::trailing_units 0) or listed as a unit before; a null object. The cluster is this
  /// job's member from then on. O(units + holds).
  template <class Hooks = NoJobHooks>
  int add_cluster(Cluster<T>& c, Hooks* hooks = nullptr, std::span<const void* const> holds = {}) noexcept {
    static_assert(TrailsAsDocumented<Hooks>,
                  "hooks that name a trail or an after_job have trail<Audit>(int) and after_job<Audit>(int), "
                  "both noexcept");
    if (n_clusters_ >= cap_.clusters || !takes(c) || !room_for(holds)) return -1;
    if constexpr (!std::is_same_v<Hooks, NoJobHooks>) {
      if (hooks == nullptr) return -1;
    }
    if constexpr (TrailingJobHooks<Hooks>) {
      if (c.cap_.trailing_units == 0) return -1;  // their trail would never run
      if (lists(hooks)) return -1;                // a unit already: two units of one object
    }
    // The main cluster has no unit of its own; any other's driver takes its place in the plan order.
    if (n_clusters_ > 0) {
      Unit driver;
      driver.kind = rt::SubBlockKind::driver;
      driver.cluster = static_cast<std::uint32_t>(n_clusters_);
      driver.of = &c;
      units_[static_cast<std::size_t>(n_units_++)] = driver;
    }
    c.set_hooks(hooks);
    members_[static_cast<std::size_t>(n_clusters_)] = &c;
    take(c, holds);
    return n_clusters_++;
  }

  /// List cluster `c` as stepped whole: one plain sub-block unit, `unit`'s run<Audit> for the job's samples
  /// (WholeJobUnit: the serial process() of the assembly that owns the cluster, say) and its after_job on
  /// participant 0. The unit must step no cluster but `c`, and `c` must run no jobs of its own, since the
  /// unit runs inside this one's (rule R12): refused bound. No log of staged inputs is read for it: the
  /// staging calls refuse while it is a member so (what was staged before stays for its own later jobs).
  /// `holds` as add_cluster's. False: the job not initialized() or full (Capacity::whole, objects), a null
  /// unit, a unit listed before, a null object, or a cluster add_cluster would refuse. O(units + holds).
  template <WholeJobUnit Whole>
  bool add_whole(Cluster<T>& c, Whole* unit, std::span<const void* const> holds = {}) noexcept {
    if (unit == nullptr) return false;
    Unit u;
    u.kind = rt::SubBlockKind::plain;
    u.of = &c;
    u.object = static_cast<void*>(unit);
    u.work = &call_run<Whole, false>;
    u.work_audited = &call_run<Whole, true>;
    u.after = &call_after<Whole, false>;
    u.after_audited = &call_after<Whole, true>;
    return list_whole(c, u, holds);
  }
  /// The same with nothing beside the cluster: its step<Audit>() for each of the job's samples.
  bool add_whole(Cluster<T>& c) noexcept {
    Unit u;
    u.kind = rt::SubBlockKind::plain;
    u.of = &c;
    u.work = &step_whole<false>;
    u.work_audited = &step_whole<true>;
    return list_whole(c, u, {});
  }

  /// List a further unit that trails cluster `cluster`'s samples (an index add_cluster returned, or will: its
  /// driver must be listed first, which prepare() checks): `unit`'s trail<Audit>(sample) for each sample, in
  /// order, on whichever participant claims it, once the driver has ended the sample (at_sample_end), and
  /// its after_job on participant 0 (TrailingJobHooks' two members and contract: it reads what the cluster's
  /// hooks captured, never the cluster). False: the job not initialized() or full, an index outside the
  /// capacity, a null unit, or one listed before, as a unit or as a member's hooks with a trail (a unit
  /// already). Hooks without one, the driver's side of an output path, may be part of the object that trails
  /// their cluster. O(units + clusters).
  template <class Trail>
    requires TrailingJobHooks<Trail>
  bool add_trailing(int cluster, Trail* unit) noexcept {
    if (n_trailing_ >= cap_.trailing || cluster < 0 || cluster >= cap_.clusters || unit == nullptr ||
        lists(unit))
      return false;
    for (int i = 0; i < n_clusters_; ++i)
      if (member(i)->job_trail_ != nullptr && member(i)->job_hooks_ == static_cast<const void*>(unit))
        return false;
    Unit u;
    u.kind = rt::SubBlockKind::trailing;
    u.cluster = static_cast<std::uint32_t>(cluster);
    u.object = static_cast<void*>(unit);
    u.work = &call_trail<Trail, false>;
    u.work_audited = &call_trail<Trail, true>;
    u.after = &call_after<Trail, false>;
    u.after_audited = &call_after<Trail, true>;
    units_[static_cast<std::size_t>(n_units_++)] = u;
    ++n_trailing_;
    built_ = false;
    return true;
  }

  /// Let every member go and forget what is listed, after the bound executor's quiesce(): the job is empty,
  /// its capacity and its binding kept. A member's init(), destruction and unbind_executor() do so. Off the
  /// audio thread (it blocks while the executor quiesces).
  void dissolve() noexcept {
    job_.quiesce();
    while (joined_ != nullptr) {
      Cluster<T>& c = *joined_;
      joined_ = c.multi_next_;
      c.multi_job_ = nullptr;
      c.multi_next_ = nullptr;
      c.forget_hooks();
    }
    n_clusters_ = n_whole_ = n_trailing_ = n_units_ = n_objects_ = 0;
    built_ = false;
  }

  /// Build the job from what is listed: check it, then every per-sample cluster's plan as its last prepare()
  /// built it (its tables, phases and trailing unit) into one plan of the job protocol, with each table's
  /// preferred owners per participant cap. The bound executor is quiesced first. Again after any member's
  /// prepare(), which changes its units. An unprepared member's samples do what they do in its own jobs (the
  /// clock and the hooks alone). The objects checked are those the members hold now: a commit hook set later
  /// (Cluster::set_string_commit_hook) is checked at the next prepare(). Plan time, off the audio thread:
  /// O(objects^2) for the shared ones.
  ///
  /// Returns: not_ready if not initialized() or without a per-sample cluster; invalid_argument for a member
  /// that another cluster has taken since it was listed, as a sub-stepped group's fast cluster (its host
  /// steps it: add_cluster refuses one taken before), for a per-sample cluster whose participant bound
  /// (Cluster::Capacity::max_participants) is below this job's or which steps one part twice
  /// (Cluster::bind_executor's rule), for an object two members hold (the file comment), and for a trailing
  /// unit listed before its cluster's driver or without one; out_of_memory where the members' plans pass the
  /// capacity's. The job then runs nothing until a prepare() succeeds; the list stays.
  Status prepare() noexcept {
    // 1. No worker inside the job while its plan is built again; nothing runs until it is whole.
    job_.quiesce();
    built_ = false;
    if (n_clusters_ == 0) return Status::not_ready;
    // 2. Each member on its own: none that a host cluster has taken since it was listed (its host steps it),
    //    and each per-sample one's bound and parts.
    for (int a = 0; a < listed(); ++a) {
      const Cluster<T>* const c = listed_cluster(a);
      if (c == nullptr || c->owned_by_host()) return Status::invalid_argument;  // never null: a < listed()
    }
    for (int i = 0; i < n_clusters_; ++i)
      if (member(i)->cap_.max_participants < cap_.max_participants || member(i)->uses_a_part_twice())
        return Status::invalid_argument;
    // 3. Each pair of them: no object in both.
    for (int a = 0; a < listed(); ++a)
      for (int b = a + 1; b < listed(); ++b)
        if (share(*listed_cluster(a), *listed_cluster(b))) return Status::invalid_argument;
    // 4. The spec: the clusters in order; the units in plan order, each claimable cluster's own trailing unit
    //    behind its driver; the main cluster's last.
    std::size_t blocks = 0;
    const auto put = [this, &blocks](const rt::SubBlockSpec& s) noexcept {
      if (blocks < subblock_specs_.size()) subblock_specs_[blocks] = s;
      ++blocks;
    };
    for (int i = 0; i < n_clusters_; ++i)
      cluster_specs_[static_cast<std::size_t>(i)] = member(i)->job_spec(cap_.max_participants).clusters[0];
    for (int u = 0; u < n_units_; ++u) {
      Unit& x = unit(u);
      x.job = this;
      switch (x.kind) {
        case rt::SubBlockKind::driver:
          put({rt::SubBlockKind::driver, x.cluster, nullptr, nullptr, nullptr, nullptr});
          own_trailing(static_cast<int>(x.cluster), put);
          break;
        case rt::SubBlockKind::plain:
          put({rt::SubBlockKind::plain, 0, &run_unit, nullptr, &x, &mix_unit});
          break;
        case rt::SubBlockKind::trailing:
          put({rt::SubBlockKind::trailing, x.cluster, nullptr, &trail_unit, &x, &mix_unit});
          break;
      }
    }
    own_trailing(0, put);
    if (blocks > subblock_specs_.size()) return Status::out_of_memory;  // members with more than planned for
    // 5. The protocol's plan, carved again from the start of the block (its words zeroed, the binding kept);
    //    it checks the claim order (R8c) and refuses what passes the block.
    SubArena block(std::as_writable_bytes(block_));
    const rt::JobSpec spec{cap_.max_participants, cluster_specs_.first(static_cast<std::size_t>(n_clusters_)),
                           subblock_specs_.first(blocks)};
    if (const Status st = job_.init(block, spec); st != Status::ok) return st;
    // 6. Each cluster's preferred owners, as in its own job.
    for (int i = 0; i < n_clusters_; ++i)
      if (const Status st =
              member(i)->job_preferences(job_, static_cast<std::uint32_t>(i), cap_.max_participants);
          st != Status::ok)
        return st;  // never: LPT makes a permutation in shares
    built_ = true;
    return Status::ok;
  }
  /// The job is built (prepare() since the last change of its list or of a member's plan): run_job may run.
  [[nodiscard]] bool prepared() const noexcept { return built_; }

  /// Bind `executor`: the job's jobs run on it with wait policy Wait (the executor's own, as
  /// Cluster::bind_executor's). It quiesces the executor bound before and zeroes the protocol's words. Off
  /// the audio thread. not_ready unless prepared(); invalid_argument for an executor of more participants
  /// than Capacity::max_participants, or SerialSync on more than one. The executor must outlive the binding
  /// (unbind_executor, init(), or the job's destruction).
  template <rt::WaitPolicy Wait>
  Status bind_executor(rt::Executor& executor) noexcept {
    if (!built_) return Status::not_ready;
    if (executor.max_participants() > cap_.max_participants) return Status::invalid_argument;
    return job_.template bind<Wait>(executor);
  }
  /// Forget the bound executor after its quiesce(): run_job refuses until the next binding. The list and the
  /// plan stay. Off the audio thread.
  void unbind_executor() noexcept { job_.unbind(); }
  /// The bound executor's quiesce(): no worker is inside the job on return. Off the audio thread.
  void quiesce() noexcept { job_.quiesce(); }
  /// An executor is bound.
  [[nodiscard]] bool executor_bound() const noexcept { return job_.bound(); }
  /// Capacity::max_participants.
  [[nodiscard]] int participant_bound() const noexcept { return cap_.max_participants; }

  // =========================================================================================================
  // Per job: the audio path (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================

  /// One job: `samples` samples of every cluster listed, on the bound executor with at most `participants`
  /// participants, the caller participant 0 (the audio thread, inside the executor's block): each per-sample
  /// cluster as its own run_job<Audit> would run them, its staged inputs added at their samples and consumed;
  /// each whole unit and trailing unit once. All of them audited, or all plain. Returns once every unit is
  /// done and mixed.
  ///
  /// Refused, running nothing and keeping every staged input: not_ready unless prepared() and bound, from
  /// inside one of its own jobs, and for what the executor refuses (a call outside a block); invalid_argument
  /// for samples < 1 or more than some per-sample cluster has left before its next control tick (each on its
  /// own clock: a job crosses no cluster's tick), for an input staged at a sample the job does not reach, and
  /// for participants outside 1 .. the bound and the executor's maximum. Real-time safe; O(clusters) beside
  /// the job.
  template <bool Audit = false>
  Status run_job(int samples, int participants) noexcept BDSM_NONBLOCKING {
    // 1. The refusals that need the members, before anything is written that a running job reads.
    if (!built_ || !job_.bound() || running_) return Status::not_ready;
    for (int i = 0; i < n_clusters_; ++i) {
      const Cluster<T>& c = *member(i);
      if (samples > c.samples_to_tick()) return Status::invalid_argument;
      const std::span<const JobInput> staged = c.plan_.inputs();
      if (!staged.empty() && static_cast<int>(staged.back().sample) >= samples)
        return Status::invalid_argument;
    }
    // 2. What the drivers and units read after their claims: the job's Audit, each input log's start.
    audit_ = Audit;
    for (int i = 0; i < n_clusters_; ++i) member(i)->job_opens(Audit);
    running_ = true;
    // 3. The job, on the main cluster's clock (rule R10, checked above for every other).
    const Status st = job_.run(samples, participants, static_cast<std::uint64_t>(member(0)->sample_time_));
    running_ = false;
    for (int i = 0; i < n_clusters_; ++i) member(i)->job_closes(st == Status::ok);
    return st;
  }
  /// The last job's fault: invalid_argument if a cluster's driver broke the plan's bounds (never, for plans
  /// prepare() built), else ok.
  [[nodiscard]] Status last_fault() const noexcept { return job_.last_fault(); }
  /// Replace the preferred owners of per-sample cluster `cluster`'s table `t` for jobs of cap `cap`, as
  /// Cluster::set_job_preference does in the cluster's own jobs. invalid_argument, changing nothing, unless
  /// prepared(), for an index of no such cluster and for what rt::JobPlan::set_preference refuses. A
  /// prepare() sets every map to LPT's again. Between jobs; real-time safe.
  Status set_preference(int cluster, JobTable t, int cap, std::span<const std::uint32_t> order,
                        std::span<const std::uint32_t> starts) noexcept BDSM_NONBLOCKING {
    if (!built_ || cluster < 0) return Status::invalid_argument;
    return job_.set_preference(static_cast<std::uint32_t>(cluster), static_cast<std::uint32_t>(t), cap, order,
                               starts);
  }
  /// Entry i of that map (rt::JobPlan::preference); ~0 out of range or unprepared.
  [[nodiscard]] std::uint32_t preference(int cluster, JobTable t, int cap, std::uint32_t i) const noexcept {
    if (!built_ || cluster < 0) return ~std::uint32_t{0};
    return job_.preference(static_cast<std::uint32_t>(cluster), static_cast<std::uint32_t>(t), cap, i);
  }

  // =========================================================================================================
  // Queries
  // =========================================================================================================

  /// Per-sample clusters listed.
  [[nodiscard]] int clusters() const noexcept { return n_clusters_; }
  /// Clusters stepped whole listed.
  [[nodiscard]] int wholes() const noexcept { return n_whole_; }

 private:
  // =========================================================================================================
  // Internals
  // =========================================================================================================

  friend class Cluster<T>;  // a member's prepare() (member_prepares)

  // -- The records ------------------------------------------------------------------------------------------

  /// A unit's work and its mix: run<Audit>(samples), trail<Audit>(sample), after_job<Audit>(samples).
  using WorkFn = void (*)(void* object, int n) noexcept BDSM_NONBLOCKING;
  /// One sub-block unit in plan order: a claimable cluster's driver, a cluster stepped whole, or a trailing
  /// unit beside the clusters' own. The functions are members, one per Audit, not an array of two: Apple
  /// clang 17 drops the nonblocking attribute from an array's elements (Cluster::job_drive_'s note).
  struct Unit {
    MultiClusterJob* job = nullptr;                   ///< its job (prepare()), for the job's Audit
    rt::SubBlockKind kind = rt::SubBlockKind::plain;  ///< driver, plain (stepped whole) or trailing
    std::uint32_t cluster = 0;                        ///< driver and trailing: the cluster's index
    Cluster<T>* of = nullptr;                         ///< driver and plain: the cluster; trailing: null
    void* object = nullptr;                           ///< the caller's unit; null for a bare cluster's steps
    WorkFn work = nullptr;                            ///< run<false> or trail<false> (a driver: none)
    WorkFn work_audited = nullptr;                    ///< run<true> or trail<true>
    WorkFn after = nullptr;                           ///< after_job<false>, or none
    WorkFn after_audited = nullptr;                   ///< after_job<true>, or none
  };
  /// An object a member's owner declared (add_cluster's and add_whole's holds).
  struct Object {
    const void* object = nullptr;    ///< its address
    const Cluster<T>* of = nullptr;  ///< the member that works on it
  };

  /// The lengths of init's arrays for a capacity (required_bytes counts the same).
  struct Counts {
    std::size_t members = 0;    ///< per-sample clusters
    std::size_t units = 0;      ///< the units listed: claimable drivers, whole clusters, trailing units
    std::size_t objects = 0;    ///< declared objects
    std::size_t clusters = 0;   ///< cluster specs
    std::size_t subblocks = 0;  ///< sub-block specs: the units, and the clusters' own trailing units
    std::size_t granules = 0;   ///< granules of the plan's block
  };
  /// The lengths for capacity `c`, one that capacity_fits takes.
  static constexpr Counts counts(const Capacity& c) noexcept {
    Counts n;
    n.members = n.clusters = static_cast<std::size_t>(c.clusters);
    n.units = n.clusters - 1 + static_cast<std::size_t>(c.whole) + static_cast<std::size_t>(c.trailing);
    n.objects = static_cast<std::size_t>(c.objects);
    n.subblocks = n.units + c.plan.subblocks;
    rt::JobPlan::Shape s = c.plan;
    s.clusters = n.clusters;
    s.subblocks = n.subblocks;
    s.max_participants = c.max_participants;
    n.granules = (rt::JobPlan::required_bytes(s) + sizeof(PlanGranule) - 1) / sizeof(PlanGranule);
    return n;
  }

  // -- Membership -------------------------------------------------------------------------------------------

  /// Whether a cluster may join: this job initialized; the cluster initialized, of no other job, bound to no
  /// executor, and not a sub-stepped group's fast one, which its host steps.
  [[nodiscard]] bool takes(const Cluster<T>& c) const noexcept {
    return initialized_ && c.initialized() && c.multi_job_ == nullptr && !c.executor_bound() &&
           !c.owned_by_host();
  }
  /// Whether `holds` can be declared: no null object, and room for every one.
  [[nodiscard]] bool room_for(std::span<const void* const> holds) const noexcept {
    for (const void* const p : holds)
      if (p == nullptr) return false;
    return holds.size() <= static_cast<std::size_t>(cap_.objects - n_objects_);
  }
  /// `c` a member from now on, in the members' list (joined_), and the objects it holds; the job unprepared.
  void take(Cluster<T>& c, std::span<const void* const> holds) noexcept {
    c.multi_job_ = this;
    c.multi_next_ = joined_;
    joined_ = &c;
    for (const void* const p : holds) objects_[static_cast<std::size_t>(n_objects_++)] = Object{p, &c};
    built_ = false;
  }
  /// add_whole's checks and record.
  bool list_whole(Cluster<T>& c, const Unit& u, std::span<const void* const> holds) noexcept {
    if (n_whole_ >= cap_.whole || !takes(c) || (u.object != nullptr && lists(u.object)) || !room_for(holds))
      return false;
    units_[static_cast<std::size_t>(n_units_++)] = u;
    ++n_whole_;
    take(c, holds);
    return true;
  }
  /// Whether a unit of object `object` is listed: two units of one object would run at once.
  [[nodiscard]] bool lists(const void* object) const noexcept {
    for (int u = 0; u < n_units_; ++u)
      if (units_[static_cast<std::size_t>(u)].object == object) return true;
    return false;
  }
  /// A member's prepare(): no worker inside the job while the member's plan changes, and none until this job
  /// is prepared again.
  void member_prepares() noexcept {
    job_.quiesce();
    built_ = false;
  }

  /// Per-sample cluster i, and listed unit u.
  [[nodiscard]] Cluster<T>* member(int i) const noexcept BDSM_NONBLOCKING {
    return members_[static_cast<std::size_t>(i)];
  }
  [[nodiscard]] Unit& unit(int u) const noexcept BDSM_NONBLOCKING {
    return units_[static_cast<std::size_t>(u)];
  }
  /// Every cluster of the job, the per-sample ones first, then those stepped whole: how many, and the a-th.
  [[nodiscard]] int listed() const noexcept { return n_clusters_ + n_whole_; }
  [[nodiscard]] const Cluster<T>* listed_cluster(int a) const noexcept {
    if (a < n_clusters_) return member(a);
    int w = a - n_clusters_;
    for (int u = 0; u < n_units_; ++u)
      if (unit(u).kind == rt::SubBlockKind::plain && w-- == 0) return unit(u).of;
    return nullptr;  // never: a < listed()
  }

  // -- Shared objects (prepare()'s check) -------------------------------------------------------------------

  /// Whether test(p) holds for the address p of some part of cluster c: c itself, its banks, its strings,
  /// their banks and their layouts, its groups and, of each, the fast cluster with its own parts.
  template <class Test>
  static bool any_part(const Cluster<T>& c, const Test& test) noexcept {
    if (test(&c)) return true;
    for (int b = 0; b < c.n_banks_; ++b)
      if (test(c.banks_[static_cast<std::size_t>(b)])) return true;
    for (int s = 0; s < c.n_strings_; ++s) {
      CBString<T>* const str = c.strings_[static_cast<std::size_t>(s)].s;
      if (test(str) || test(&str->bank()) || (str->layout() != nullptr && test(str->layout()))) return true;
    }
    for (int g = 0; g < c.n_groups_; ++g) {
      const SubstepGroup<T>* const group = c.groups_[static_cast<std::size_t>(g)];
      if (test(group) || (group->fast() != nullptr && any_part(*group->fast(), test))) return true;
    }
    return false;
  }
  /// The member a listed unit works for: a whole unit's cluster; a trailing unit's, null while none is listed
  /// at its index.
  [[nodiscard]] const Cluster<T>* owner(const Unit& u) const noexcept {
    if (u.kind != rt::SubBlockKind::trailing) return u.of;
    return u.cluster < static_cast<std::uint32_t>(n_clusters_) ? member(static_cast<int>(u.cluster))
                                                               : nullptr;
  }
  /// The same over everything member c works on in this job: its parts, its job hooks, its commit hook's
  /// context (called by its driver at a tick), the units listed for it, the objects declared beside it.
  template <class Test>
  bool any_object(const Cluster<T>& c, const Test& test) const noexcept {
    if (any_part(c, test)) return true;
    if (c.job_hooks_ != nullptr && test(c.job_hooks_)) return true;
    if (c.commit_ctx_ != nullptr && test(c.commit_ctx_)) return true;
    for (int u = 0; u < n_units_; ++u)
      if (unit(u).object != nullptr && owner(unit(u)) == &c && test(unit(u).object)) return true;
    for (int o = 0; o < n_objects_; ++o) {
      const Object& x = objects_[static_cast<std::size_t>(o)];
      if (x.of == &c && test(x.object)) return true;
    }
    return false;
  }
  /// Whether members a and b hold one object.
  [[nodiscard]] bool share(const Cluster<T>& a, const Cluster<T>& b) const noexcept {
    return any_object(a, [this, &b](const void* p) noexcept {
      return any_object(b, [p](const void* q) noexcept { return p == q; });
    });
  }

  // -- The sub-block units' functions (rt/job.hpp's, with a Unit as their context) --------------------------

  /// Cluster i's own trailing unit, if its capacity has one: its spec, for this job's index.
  template <class Put>
  void own_trailing(int i, Put&& put) noexcept {
    for (rt::SubBlockSpec s : member(i)->job_spec(cap_.max_participants).subblocks) {
      s.cluster = static_cast<std::uint32_t>(i);
      put(s);
    }
  }
  /// A cluster stepped whole: its work for the job's samples (rt::SubBlockFn). The Audit is participant 0's,
  /// written before the job was published, read after the claim (rules R1 and R7).
  static void run_unit(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    const Unit& u = *static_cast<Unit*>(ctx);
    void* const object = u.object != nullptr ? u.object : static_cast<void*>(u.of);
    const WorkFn work = u.job->audit_ ? u.work_audited : u.work;
    work(object, samples);
  }
  /// A trailing unit's sample (rt::TrailFn).
  static void trail_unit(void* ctx, int sample, int /*participant*/) noexcept BDSM_NONBLOCKING {
    const Unit& u = *static_cast<Unit*>(ctx);
    const WorkFn work = u.job->audit_ ? u.work_audited : u.work;
    work(u.object, sample);
  }
  /// Participant 0's mix of a unit's output (rt::SubBlockFn), in plan order; none for a bare cluster.
  static void mix_unit(void* ctx, int samples, int /*participant*/) noexcept BDSM_NONBLOCKING {
    const Unit& u = *static_cast<Unit*>(ctx);
    const WorkFn after = u.job->audit_ ? u.after_audited : u.after;
    if (after != nullptr) after(u.object, samples);
  }
  /// The caller's units' members behind one function type.
  template <class Whole, bool Audit>
  static void call_run(void* unit, int samples) noexcept BDSM_NONBLOCKING {
    static_cast<Whole*>(unit)->template run<Audit>(samples);
  }
  template <class Trail, bool Audit>
  static void call_trail(void* unit, int sample) noexcept BDSM_NONBLOCKING {
    static_cast<Trail*>(unit)->template trail<Audit>(sample);
  }
  template <class Any, bool Audit>
  static void call_after(void* unit, int samples) noexcept BDSM_NONBLOCKING {
    static_cast<Any*>(unit)->template after_job<Audit>(samples);
  }
  /// add_whole(c)'s work: c's serial step for each sample.
  template <bool Audit>
  static void step_whole(void* cluster, int samples) noexcept BDSM_NONBLOCKING {
    Cluster<T>& c = *static_cast<Cluster<T>*>(cluster);
    for (int s = 0; s < samples; ++s) c.template step<Audit>();
  }

  // -- State ------------------------------------------------------------------------------------------------

  /// Every view of the arena and every count dropped: the uninitialized state.
  void forget() noexcept {
    initialized_ = false;
    built_ = false;
    cap_ = Capacity{};
    n_clusters_ = n_whole_ = n_trailing_ = n_units_ = n_objects_ = 0;
    members_ = {};
    units_ = {};
    objects_ = {};
    cluster_specs_ = {};
    subblock_specs_ = {};
    block_ = {};
  }

  /// Every member, listed through Cluster::multi_next_: in the clusters' own memory, so that init() lets
  /// them go without reading the arena of the init before.
  Cluster<T>* joined_ = nullptr;
  std::span<Cluster<T>*> members_;              ///< the per-sample clusters, the main one first
  std::span<Unit> units_;                       ///< the sub-block units listed, in plan order
  std::span<Object> objects_;                   ///< the objects declared
  std::span<rt::ClusterSpec> cluster_specs_;    ///< prepare(): each member's cluster spec
  std::span<rt::SubBlockSpec> subblock_specs_;  ///< prepare(): the sub-block units' specs
  std::span<PlanGranule> block_;                ///< the block rt::JobPlan carves its records and words from
  Capacity cap_{};                              ///< init's
  int n_clusters_ = 0;                          ///< per-sample clusters listed
  int n_whole_ = 0;                             ///< clusters stepped whole listed
  int n_trailing_ = 0;                          ///< trailing units listed (add_trailing)
  int n_units_ = 0;                             ///< units_ in use
  int n_objects_ = 0;                           ///< objects_ in use
  bool initialized_ = false;                    ///< init has succeeded
  bool built_ = false;                          ///< prepare() has succeeded since the last change
  bool audit_ = false;                          ///< the running job's Audit, read by its units
  bool running_ = false;                        ///< run_job is inside the executor's run
  /// The job protocol's plan of every cluster, built in block_ and bound to the executor. Declared last, so
  /// that it goes first: its destructor quiesces the executor before anything else of the job goes.
  rt::JobPlan job_;
};

}  // namespace bdsm
