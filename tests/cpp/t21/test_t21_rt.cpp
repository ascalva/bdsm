// T21 on the job path: the real-time checks, the elastic controls and the misuse list (the P3 plan,
// P3.3, "Tests"; ADR-0003 5.4, 5.8, 7.2 and 7.4; read-tests.md 3.8-3.10).
//
// The properties, and how each is shown:
//   - Real time, measured (the probe, rt_probe.hpp): the job path run from its first block, a fresh instance
//     and a first one, at P = 2 and min(4, the cores), SpinWait or the real-time pool's TimedSpin
//     (timed_policies.hpp) in jobs, on the typical scene's TSan cut, on the wired key (BridgeKey: a contact,
//     the catch, the FDN and the mics in the trailing output unit), on a split board (its ranges' phases) and
//     a chord (its groups' phases), on split strings and a chord's strings as units (their folds' and ranges'
//     phases), and on three assemblies in one job of several clusters (a claimed driver, a trailing unit, one
//     stepped whole): inside each participant's per-block region no allocation or free (every platform), no
//     system call (Linux, per thread; macOS, task-wide over participant 0's windows) and no page fault in the
//     fresh instance; per block at most one wake on the audio thread and one park per worker, both outside
//     the regions; every worker in every block and in jobs. Then the run's bits are its serial twin's
//     (records compared at the end).
//   - Real time, by RealtimeSanitizer: the same scenes' jobs from one nonblocking block function
//     (begin_block, the jobs, end_block), as the plugin's processBlock will call them, at P = 1, 2 and
//     4 under SpinWait or TimedSpin; in the rtsan build any blocking call on any participant aborts the test
//     (rtsan_pool_canary shows the workers' jobs are checked), and in every build the twin's bits.
//   - The elastic controls and the straggler (7.4's elastic row) on the typical scene's TSan cut under
//     the hooked spin policy: workers late, absent, stopped, delayed inside units, a perturbed claim
//     order, serialized beside the caller or entering only once the caller is done, and every worker
//     held as a straggler in every job: Leg A's lockstep against the serial step gives 0 differences,
//     no deadlock (the watchdog), and no straggler starts a unit of a job it was held in.
//   - The misuse list, the API tier (validation, one check): a full input log, a job across a tick,
//     binding twice and to another executor, a re-prepare, an init() and a destruction while bound
//     with every worker held as a straggler, a group's fast cluster, a topology that uses one part
//     twice, a host update that fails inside a job (the cluster unprepared from that sample on): each
//     refused as documented, changing nothing, or giving the serial twin's bits, the hooks included.
//
// The threaded cases are in the tsan label (RUN_SERIAL); a hang ends in the watchdog's report. The
// real-time cases run more blocks until every worker has entered a job, a count thread timing decides,
// so their kernel work does too: they carry [timing-dependent], which Leg B (scripts/level0/digests.py)
// reads to compare their exit status alone.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/multi_cluster_job.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

#include "cluster_job_fixture.hpp"
#include "coverage_loop.hpp"
#include "rt_probe.hpp"
#include "t21/candidates.hpp"
#include "t21/driver.hpp"
#include "t21/records.hpp"
#include "t21/scenes.hpp"
#include "test_pool.hpp"
#include "test_util.hpp"
#include "timed_policies.hpp"
#include "watchdog.hpp"

namespace {

using bdsm::Status;
using bdsm::rt::SpinWait;
using bdsm::t21::CandidateSpec;
using bdsm::t21::JobCoverage;
using bdsm::t21::Length;
using bdsm::t21::Policy;
using bdsm::t21::RunConfig;
using bdsm::t21::RunReport;
using bdsm::t21::Scene;
using bdsm::t21::SceneEntry;
using bdsm::t21::Segmentation;
using bdsmtest::pool::Controls;
using bdsmtest::pool::PoolTimedSpin;
using bdsmtest::pool::TestPool;
using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;
using bdsmtest::rt::WindowCounts;

/// AddressSanitizer's Debug build (the asan preset): the elastic and RealtimeSanitizer cases run fewer
/// participant counts and blocks there. ctest runs every threaded case alone (RUN_SERIAL), and in that
/// build they took 261 s (elastic) and 131 s (RealtimeSanitizer's, whose check is the rtsan build's)
/// of the asan job here (2026-12-20); the plain, rtsan and tsan builds run them in full.
constexpr bool kAddressSanitizer =
#if defined(__SANITIZE_ADDRESS__)
    true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    true;
#else
    false;
#endif
#else
    false;
#endif

/// The jobs' wait policy, named: the plan's pure spin, or the real-time pool's (SpinWait with participant 0's
/// waits timed).
template <class Wait>
constexpr const char* wait_name() noexcept {
  return std::is_same_v<Wait, SpinWait> ? "SpinWait" : "TimedSpin";
}

/// The library's scene called `name` (the test fails if there is none).
template <class T>
const SceneEntry<T>& entry(std::string_view name) {
  for (const SceneEntry<T>& e : bdsm::t21::library<T>())
    if (name == e.name) return e;
  FAIL("no scene " << name);
  return bdsm::t21::library<T>().front();
}

/// The records of a and b (every state and per-sample vector T21 records) as of sample k, compared
/// on bit patterns: empty when equal, else the first difference named in full.
template <class T>
std::string compare_now(const Scene<T>& a, const Scene<T>& b, std::int64_t k, bool audited) {
  const bdsm::t21::Recorder<T> ra(a.parts());
  const bdsm::t21::Recorder<T> rb(b.parts());
  if (!ra.same_layouts(rb)) return "the records' layouts differ";
  std::vector<std::uint64_t> sa(ra.slot_words(), 0);
  std::vector<std::uint64_t> sb(rb.slot_words(), 0);
  ra.fill_begin(sa, k, audited);  // a slot holds a sample's begin and end: both, as an observer fills it
  ra.fill_end(sa, k, audited);
  rb.fill_begin(sb, k, audited);
  rb.fill_end(sb, k, audited);
  bdsm::t21::Comparison c;
  bdsm::t21::compare_slot(ra, sa, sb, c);
  if (c.structure_errors > 0) return std::string("records that do not line up: ") + c.structure;
  if (c.differing_words > 0) return bdsm::t21::describe(c.first);
  return {};
}

/// An assembly scene's observer of a process() call that only shows each sample where Parts reads it,
/// its doubles too (scenes.hpp's ShowSample, through the scene's virtual show()).
template <class T>
struct ShowVirtual {
  Scene<T>* scene = nullptr;  ///< the scene whose call this observes
  /// Nothing at a sample's begin: the records are read once, at the end of the run.
  void begin_sample(int /*k*/, bool /*audited*/) noexcept BDSM_NONBLOCKING {}
  BDSM_POOLS_ESCAPE_BEGIN
  /// Sample k of the call shown where Parts reads it, with y, its doubles (Scene::show is virtual,
  /// hence the escape; it copies into the scene's own buffers, no allocation).
  void end_sample(int k, bool audited, std::span<const double> y) noexcept BDSM_NONBLOCKING {
    scene->show(k, audited, y);
  }
  BDSM_POOLS_ESCAPE_END
};

/// n samples of an assembly scene by one process() call, each shown where Parts reads it.
template <class T, bool Audit>
void scene_process(Scene<T>& s, int n) noexcept BDSM_NONBLOCKING {
  // The scene's seams are virtual (unannotated): the escape, as the candidates' hooks have it. None
  // allocates or blocks; RealtimeSanitizer still checks what they call.
  BDSM_POOLS_ESCAPE_BEGIN
  const bdsm::t21::AssemblyRef<T> a = s.assembly();
  const bdsm::t21::CallBuffers b = s.begin_call();
  ShowVirtual<T> obs{&s};
  if (a.chord != nullptr)
    a.chord->template process<Audit>(b.out0, n, &obs);
  else if (a.string_key != nullptr)
    a.string_key->template process<Audit>(b.out0, n, b.key_telemetry, &obs);
  else if (a.bridge_key != nullptr)
    a.bridge_key->template process<Audit>(b.out0, b.out1, n, b.bridge_telemetry, &obs);
  BDSM_POOLS_ESCAPE_END
}

/// One job of a scene's: n samples through its bound cluster (a cluster scene; its hooks: none, so a
/// scene with work of its own after its cluster's step does not fit) or its assembly's process() call
/// (an assembly scene), with at most p participants. Nonblocking: the real-time checks call it inside
/// regions and from the nonblocking block function.
template <class T, bool Audit>
Status scene_job(Scene<T>& s, int n, int p) noexcept BDSM_NONBLOCKING {
  BDSM_POOLS_ESCAPE_BEGIN  // the scene's virtual seams (scene_process)
      if (bdsm::Cluster<T>* c = s.stepped_cluster(); c != nullptr) return c->template run_job<Audit>(n, p);
  const bdsm::t21::AssemblyRef<T> a = s.assembly();
  const auto through = [&s, n, p](auto& key) noexcept {
    if (key.set_job_participants(p) != Status::ok) return Status::invalid_argument;
    scene_process<T, Audit>(s, n);
    return key.last_job_status();
  };
  if (a.chord != nullptr) return through(*a.chord);
  if (a.string_key != nullptr) return through(*a.string_key);
  return a.bridge_key != nullptr ? through(*a.bridge_key) : Status::invalid_argument;
  BDSM_POOLS_ESCAPE_END
}

/// The cluster whose clock bounds a scene's jobs: a cluster scene's, or its assembly's.
template <class T>
const bdsm::Cluster<T>* clock_of(Scene<T>& s) {
  if (const bdsm::Cluster<T>* c = s.stepped_cluster(); c != nullptr) return c;
  const bdsm::t21::AssemblyRef<T> a = s.assembly();
  if (a.bridge_key != nullptr) return &std::as_const(*a.bridge_key).cluster();
  if (a.chord != nullptr) return &std::as_const(*a.chord).cluster();
  return a.string_key != nullptr ? &std::as_const(*a.string_key).cluster() : nullptr;
}

/// The serial twin's sample: the scene's step().
template <class T>
void twin_step(Scene<T>& s, bool audit) {
  s.step(audit);
}

/// Binds a scene's cluster (a cluster scene, no hooks) or its assembly to executor ex with Wait.
template <class T, class Wait>
Status bind_scene(Scene<T>& s, bdsm::rt::Executor& ex) {
  if (bdsm::Cluster<T>* c = s.stepped_cluster(); c != nullptr) return c->template bind_executor<Wait>(ex);
  const bdsm::t21::AssemblyRef<T> a = s.assembly();
  if (a.chord != nullptr) return a.chord->template bind_executor<Wait>(ex);
  if (a.string_key != nullptr) return a.string_key->template bind_executor<Wait>(ex);
  return a.bridge_key != nullptr ? a.bridge_key->template bind_executor<Wait>(ex) : Status::invalid_argument;
}

/// What a real-time check steps: a scene of the library through its own jobs (scene_job), or several, each an
/// assembly's, as one job of several clusters (bdsm::MultiClusterJob), all but the last per sample, the last
/// stepped whole. Built at the TSan cut's length; an unbound one is the serial twin (step()).
template <class T>
class Subject {
 public:
  /// The scenes `names`, joined by '+' ("wired_key", "chord_units+wired_key+damped_key_84_k4").
  explicit Subject(std::string_view names) {
    for (std::size_t at = 0; at < names.size();) {
      const std::size_t end = std::min(names.find('+', at), names.size());
      members_.push_back(std::make_unique<Member>());
      members_.back()->scene = entry<T>(names.substr(at, end - at)).build(Length::tsan, 1);
      REQUIRE(members_.back()->scene != nullptr);
      members_.back()->show.scene = members_.back()->scene.get();
      at = end + 1;
    }
  }
  /// Bound to ex with Wait: the one scene's cluster or assembly, or the job of all of them.
  template <class Wait>
  Status bind(bdsm::rt::Executor& ex) {
    if (members_.size() == 1) return bind_scene<T, Wait>(scene(0), ex);
    typename bdsm::MultiClusterJob<T>::Capacity cap;
    cap.max_participants = ex.max_participants();
    cap.whole = 1;
    for (std::size_t i = 0; i < members_.size(); ++i) {
      cap.objects += bdsm::BridgeKey<T>::kJobObjects;  // the most an assembly declares
      if (!whole(i)) cap.add(clock_of(scene(i))->capacity());
    }
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::MultiClusterJob<T>::required_bytes(cap));
    if (const Status st = job_.init(*arena_, cap); st != Status::ok) return st;
    for (std::size_t i = 0; i < members_.size(); ++i) {
      const auto list = [this, i](auto& key) {
        return whole(i) ? key.join_whole(job_, members_[i].get()) : key.join(job_) >= 0;
      };
      const bdsm::t21::AssemblyRef<T> a = scene(i).assembly();
      if (!(a.chord != nullptr        ? list(*a.chord)
            : a.string_key != nullptr ? list(*a.string_key)
                                      : a.bridge_key != nullptr && list(*a.bridge_key)))
        return Status::invalid_argument;
    }
    if (const Status st = job_.prepare(); st != Status::ok) return st;
    return job_.template bind_executor<Wait>(ex);
  }
  /// Every scene's events at sample 0, applied.
  void start() {
    for (const auto& m : members_)
      for (const bdsm::t21::Event& ev : m->scene->events())
        if (ev.sample == 0) REQUIRE(m->scene->apply(ev));
  }
  /// The longest next job: to the next control tick of any cluster whose clock bounds one. Allocates nothing.
  [[nodiscard]] int to_tick() const noexcept {
    int n = bdsm::kControlPeriod;
    for (std::size_t i = 0; i < members_.size(); ++i)
      if (!whole(i)) n = std::min(n, bdsm::samples_to_tick(clock_of(scene(i))->sample_time()));
    return n;
  }
  /// One job of n samples with at most p participants.
  template <bool Audit>
  Status job(int n, int p) noexcept BDSM_NONBLOCKING {
    BDSM_POOLS_ESCAPE_BEGIN  // the scenes' virtual seams (scene_process)
        if (members_.size() == 1) return scene_job<T, Audit>(scene(0), n, p);
    for (std::size_t i = 0; i < members_.size(); ++i) {
      if (whole(i)) continue;
      ShowVirtual<T>* const show = &members_[i]->show;
      const bdsm::t21::AssemblyRef<T> a = scene(i).assembly();
      const bdsm::t21::CallBuffers b = scene(i).begin_call();
      if (a.chord != nullptr)
        a.chord->open_job(b.out0, show);
      else if (a.string_key != nullptr)
        a.string_key->open_job(b.out0, b.key_telemetry, show);
      else
        a.bridge_key->open_job(b.out0, b.out1, b.bridge_telemetry, show);
    }
    return job_.template run_job<Audit>(n, p);
    BDSM_POOLS_ESCAPE_END
  }
  /// A sample of every scene's serial step.
  void step(bool audit) {
    for (const auto& m : members_) twin_step(*m->scene, audit);
  }
  /// The first difference from `twin` as of sample k, in any scene (compare_now): empty when equal.
  [[nodiscard]] std::string difference(const Subject& twin, std::int64_t k, bool audited) const {
    for (std::size_t i = 0; i < members_.size(); ++i)
      if (std::string d = compare_now(twin.scene(i), scene(i), k, audited); !d.empty()) return d;
    return {};
  }

 private:
  /// A scene, its observer, and, for the last of several, the unit that steps it whole (bdsm::WholeJobUnit).
  struct Member {
    std::unique_ptr<Scene<T>> scene;  ///< the scene
    ShowVirtual<T> show;              ///< what a joined assembly's hooks call
    /// The job's samples by the assembly's process().
    template <bool Audit>
    void run(int samples) noexcept BDSM_NONBLOCKING {
      scene_process<T, Audit>(*scene, samples);
    }
    /// Nothing to mix.
    template <bool Audit>
    void after_job(int /*samples*/) noexcept BDSM_NONBLOCKING {}
  };
  /// Scene i, and whether the job of several steps it whole: its last.
  [[nodiscard]] Scene<T>& scene(std::size_t i) const noexcept BDSM_NONBLOCKING { return *members_[i]->scene; }
  [[nodiscard]] bool whole(std::size_t i) const noexcept BDSM_NONBLOCKING {
    return members_.size() > 1 && i + 1 == members_.size();
  }

  std::vector<std::unique_ptr<Member>> members_;  ///< the scenes, in list order
  std::unique_ptr<bdsm::HeapArena> arena_;        ///< the job's memory
  bdsm::MultiClusterJob<T> job_;                  ///< the job of several; empty for one scene
};

// ===========================================================================================================
// The probe
// ===========================================================================================================

/// The probe's own code, run once in this process before any measured region (the faults of its first
/// execution are its own).
void warm_probe() {
  Probe probe;
  REQUIRE(probe.spawn(0, [&probe] {
    for (long b = 0; b < 4; ++b) {
      Probe::note_wake(b);
      probe.begin_window();
      {
        Probe::Region region(b);
      }
      probe.end_window(b);
    }
  }));
  probe.join_all();
}

/// Whether a block set (WindowCounts::call_blocks or fault_blocks: bit b % 64 of word b / 64) has a block.
bool any_window(const std::array<std::uint64_t, 4>& set) { return (set[0] | set[1] | set[2] | set[3]) != 0; }

/// One instance's counts, read once its threads have exited.
struct RtRun {
  std::vector<ThreadCounts> threads;   ///< per participant: its regions' counts (the probe's)
  std::vector<std::string> text;       ///< per participant: the probe's description of its counts
  WindowCounts window;                 ///< participant 0's macOS windows: the task's calls and faults
  std::vector<std::uint64_t> entered;  ///< jobs worker w entered (0 for participant 0)
  int blocks = 0;                      ///< blocks run
  int refused = 0;                     ///< begin_block calls or jobs refused (0 expected)
  int late = 0;      ///< blocks where a worker had not joined after 5 s (the window opened anyway)
  std::string twin;  ///< the first difference from the serial twin at the end (empty: none)
};

constexpr int kRtBlocks = 48;       ///< blocks per instance, as test_pool.cpp's real-time check
constexpr int kRtMostBlocks = 200;  ///< more blocks, until every worker has entered a job
constexpr int kRtJobsPerBlock = 3;  ///< jobs per block, each within its control tick

/// One instance of the pool, the probe and the scene at P participants, built here (off the
/// participants' threads, as prepare() builds them) and run from its block one (test_pool.cpp's
/// run_rt_instance, with the Subject's jobs for the synthetic job's). Participant 0, a probe thread,
/// opens each block, waits until every worker has joined it, then opens a macOS window and its region
/// around the block's jobs (each of a drawn length within its tick, audited or plain), closes both
/// and ends the block. The scene's events at sample 0 are applied before block one; the scene runs
/// past its length (no event falls there). Then its serial twin takes the same samples and the
/// records are compared. Wait is the jobs' policy.
template <class T, class Wait>
RtRun run_rt_instance(const char* scene, int p) {
  RtRun out;
  Probe probe;
#if defined(__linux__)
  if (Probe::exact_syscalls()) REQUIRE(probe.supervisor_running());
#endif
  std::vector<int> lengths;
  std::vector<char> audits;
  lengths.reserve(static_cast<std::size_t>(kRtJobsPerBlock * kRtMostBlocks));  // no allocation in a region
  audits.reserve(lengths.capacity());
  // Written once here, so that no page of theirs is first touched in a region (a page fault there,
  // which Linux counts per thread).
  lengths.assign(lengths.capacity(), 0);
  lengths.clear();
  audits.assign(audits.capacity(), 0);
  audits.clear();
  Subject<T> twin(scene);
  {
    TestPool<Wait> pool({p - 1, Controls{}, &probe});  // after the probe; joined before it ends
    for (int w = 1; w < p; ++w) REQUIRE(pool.attached(w));
    Subject<T> s(scene);  // after the pool: its clusters quiesce it
    REQUIRE(s.template bind<Wait>(pool) == Status::ok);
    s.start();
    std::atomic<int> refused{0};
    int blocks = 0;
    int late = 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));  // the workers park before block one
    REQUIRE(probe.spawn(0, [&] {
      bdsmtest::pool::Rng rng;
      rng.state = 0x7215EED0U + static_cast<std::uint64_t>(p);
      auto entered_all = [&] {
        for (int w = 1; w < p; ++w)
          if (pool.counts(w).jobs.load(std::memory_order_relaxed) == 0) return false;
        return true;
      };
      auto joined_all = [&](int b) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        for (int w = 1; w < p; ++w)
          while (pool.blocks_joined(w) < static_cast<std::uint64_t>(b) + 1) {
            if (std::chrono::steady_clock::now() > until) return false;
            bdsm::rt::cpu_relax();
          }
        return true;
      };
      for (int b = 0; b < kRtBlocks || (b < kRtMostBlocks && !entered_all()); ++b) {
        if (pool.begin_block(static_cast<std::uint64_t>(b), p) != Status::ok) refused.fetch_add(1);
        if (!joined_all(b)) ++late;
        probe.begin_window();  // after begin_block's wake, every worker in the block
        {
          Probe::Region region(b);
          for (int j = 0; j < kRtJobsPerBlock; ++j) {
            const int n = 1 + static_cast<int>(rng.below(static_cast<std::uint32_t>(s.to_tick())));
            const bool audit = (rng.next() & 1U) != 0;
            const Status st = audit ? s.template job<true>(n, p) : s.template job<false>(n, p);
            if (st != Status::ok) refused.fetch_add(1);
            lengths.push_back(n);  // reserved: no allocation
            audits.push_back(audit ? 1 : 0);
          }
        }
        probe.end_window(b);  // before end_block
        pool.end_block();
        blocks = b + 1;
      }
    }));
    probe.join_all();
    out.blocks = blocks;
    out.refused = refused.load();
    out.late = late;
    for (int q = 0; q < p; ++q) out.entered.push_back(q == 0 ? 0 : pool.counts(q).jobs.load());
    // The serial twin: the same events, the same samples, each audited as its job was.
    twin.start();
    std::int64_t k = 0;
    for (std::size_t j = 0; j < lengths.size(); ++j)
      for (int i = 0; i < lengths[j]; ++i, ++k) twin.step(audits[j] != 0);
    out.twin = s.difference(twin, k - 1, !audits.empty() && audits.back() != 0);
  }  // the scenes, then the pool: quiesced, and its workers joined, before the probe ends
  for (int q = 0; q < p; ++q) {
    out.threads.push_back(probe.counts(q));
    out.text.push_back(probe.describe(q));
  }
  out.window = probe.window();
  return out;
}

/// The probe's check of one Subject (the case's claim): at P = 2 and min(4, the cores), a first instance
/// and a fresh one (run_rt_instance), each participant's region counts, the wakes and parks per block,
/// every worker in every block and in jobs, the serial twin's bits; on macOS the windows' calls and
/// faults judged by P1.1a's recurrence rule (up to two fresh instances more). Wait is the jobs' policy.
template <class T, class Wait>
void probe_check(const char* scene) {
  const int top = std::min(4, bdsmtest::pool::max_spin_p());
  if (top < 2) SKIP("one core: no worker can run beside the caller");
  warm_probe();
  std::vector<int> ps{2};
  if (top > 2) ps.push_back(top);
  for (const int p : ps) {
    INFO(scene << ", P = " << p << ", " << wait_name<Wait>());
    const RtRun first = run_rt_instance<T, Wait>(scene, p);
    const RtRun fresh = run_rt_instance<T, Wait>(scene, p);
    // macOS counts task-wide over participant 0's windows: as test_pool.cpp's check, up to two more
    // fresh instances, judging only blocks whose window had a call or a fault in every fresh one.
    bool calls_recur = true;
    bool faults_recur = true;
    if (Probe::task_wide_counts()) {
      std::array<std::uint64_t, 4> calls = fresh.window.call_blocks;
      std::array<std::uint64_t, 4> faults = fresh.window.fault_blocks;
      for (int again = 0; again < 2 && (any_window(calls) || any_window(faults)); ++again) {
        const RtRun rerun = run_rt_instance<T, Wait>(scene, p);
        for (std::size_t i = 0; i < calls.size(); ++i) {
          calls[i] &= rerun.window.call_blocks[i];
          faults[i] &= rerun.window.fault_blocks[i];
        }
      }
      calls_recur = any_window(calls);
      faults_recur = any_window(faults);
    }
    for (const RtRun* run : {&first, &fresh}) {
      const bool is_fresh = run == &fresh;
      std::string t;
      for (int q = 0; q < p; ++q) {
        const ThreadCounts& c = run->threads[static_cast<std::size_t>(q)];
        t += " [" + std::to_string(q) + ": regions " + std::to_string(c.regions) + ", entered " +
             std::to_string(run->entered[static_cast<std::size_t>(q)]) + ", wakes " +
             std::to_string(c.wakes) + ", parks " + std::to_string(c.parks) + ", allocations " +
             std::to_string(c.allocations) + ", system calls " + std::to_string(c.syscalls) + ", faults " +
             std::to_string(c.faults) + "]";
      }
      std::printf(
          "[t21-rt] probe %s, %s, P = %d, %s instance: %d blocks,%s; windows %ld, %ld system calls, %ld "
          "faults (first in block %ld; recurring: calls %s, faults %s)\n",
          scene, wait_name<Wait>(), p, is_fresh ? "a fresh" : "the first", run->blocks, t.c_str(),
          run->window.windows, run->window.syscalls, run->window.faults, run->window.first_bad_block,
          calls_recur ? "yes" : "no", faults_recur ? "yes" : "no");
      INFO((is_fresh ? "a fresh instance" : "the first instance") << ", " << run->blocks << " blocks");
      CHECK(run->refused == 0);
      CHECK(run->late == 0);
      INFO("the serial twin: " << run->twin);
      CHECK(run->twin.empty());
      for (int q = 0; q < p; ++q) {
        const auto i = static_cast<std::size_t>(q);
        const ThreadCounts& c = run->threads[i];
        INFO(run->text[i]);
        CHECK(c.attached);
        if (Probe::counts_allocations()) CHECK((c.allocations == 0 && c.frees == 0));
        CHECK(c.wakes_in_region == 0);
        CHECK(c.parks_in_region == 0);
        CHECK(c.extra_wakes == 0);
        CHECK(c.extra_parks == 0);
        CHECK(c.regions == run->blocks);
        if (q == 0) {
          CHECK(c.parks == 0);
          CHECK(c.wakes >= 1);
        } else {
          CHECK(c.wakes == 0);
          CHECK(c.parks > 0);
          CHECK(run->entered[i] > 0);
        }
        if (Probe::exact_syscalls() && c.syscalls >= 0) CHECK(c.syscalls == 0);
        if (is_fresh && Probe::exact_faults() && c.faults >= 0) CHECK(c.faults == 0);
      }
    }
    if (Probe::task_wide_counts() && fresh.window.measured) {
      if (Probe::exact_syscalls() && calls_recur) CHECK(fresh.window.syscalls == 0);
      if (Probe::exact_faults() && faults_recur) CHECK(fresh.window.faults == 0);
    }
  }
}

}  // namespace

// Claim: the job path is real-time safe as measured, from its first block (the file comment's first
// item), on the typical scene's TSan cut (472 strings on 32 rows: the rows' units on every
// participant) and the wired key (a BridgeKey through its jobs: its hooks' catch on participant 0, its
// FDN and mics in the trailing output unit, on any), at P = 2 and min(4, the cores), and its bits are its
// serial twin's. Method: the probe, as test_pool.cpp's real-time check (48 blocks of 3 jobs, more until
// every worker entered a job: [timing-dependent]; Leg B saw 21,012,224 and 16,934,400 kernel passes in
// two runs, round 1 of P3.3), double.
TEST_CASE(
    "t21 real time: the probe from block one on the typical cut and the wired key, P = 2 and min(4, "
    "the cores)",
    "[t21][rt][probe][tsan][timing-dependent]") {
  probe_check<double, SpinWait>("typical");
  probe_check<double, PoolTimedSpin>("typical");
  probe_check<double, PoolTimedSpin>("wired_key");
}

// Claim: the same where P3.4's phases open: typical_ranges (the typical cut's board split 4 x 4: its mode
// ranges in R1 and B4a, its port ranges in R1b and B4b) and top_chord_ff_5 (a KeyChord of five
// sub-stepped keys: the groups' begins, runs and commits as units). Method: the same probe, double.
TEST_CASE("t21 real time: the probe from block one on a split board and a chord, P = 2 and min(4, the cores)",
          "[t21][rt][probe][tsan][timing-dependent]") {
  probe_check<double, SpinWait>("typical_ranges");
  probe_check<double, PoolTimedSpin>("top_chord_ff_5");
}

// Claim: the same where P3.5's phases open, and in a job of several clusters: typical_split (the typical
// cut's strings split: their ranges in R1, R1b, R4s and R5, their rows' folds), chord_units (a KeyChord's
// strings as units); and that chord, the wired key and a damped key in one job, the chord driven by the
// caller, the wired key's driver and its trailing output unit claimed, the damped key stepped whole on one
// participant. Method: the same probe, double.
TEST_CASE(
    "t21 real time: the probe from block one on split strings, strings as units and a job of several "
    "clusters, P = 2 and min(4, the cores)",
    "[t21][rt][probe][tsan][timing-dependent]") {
  probe_check<double, PoolTimedSpin>("typical_split");
  probe_check<double, SpinWait>("chord_units");
  probe_check<double, PoolTimedSpin>("chord_units+wired_key+damped_key_84_k4");
}

namespace {

// ===========================================================================================================
// RealtimeSanitizer
// ===========================================================================================================

#if defined(__has_feature)
#if __has_feature(realtime_sanitizer)
#define BDSMTEST_T21_RTSAN 1
#endif
#endif
#if defined(BDSMTEST_T21_RTSAN)
constexpr bool kRtsan = true;
#else
constexpr bool kRtsan = false;
#endif

/// The plugin's call shape for a block: one nonblocking function that opens the block, runs its jobs
/// and ends it, as processBlock will (test_pool.cpp's BlockCall, with the Subject's jobs).
template <class T>
struct SceneBlock {
  bdsm::rt::Executor* executor = nullptr;  ///< the pool, bound to the subject
  Subject<T>* subject = nullptr;           ///< whose jobs the block runs
  const int* lengths = nullptr;            ///< each job's samples (within its tick)
  const char* audits = nullptr;            ///< each job's Audit (1: audited)
  int jobs = 0;                            ///< jobs in the block
  int participants = 1;                    ///< P, the block's and every job's
};
/// One block as the plugin will run it, from one nonblocking function: begin_block, the jobs, end_block.
/// Returns the first refusal (ok if none).
template <class T>
Status scene_block(const SceneBlock<T>& b, std::uint64_t id) noexcept BDSM_NONBLOCKING {
  const Status s = b.executor->begin_block(id, b.participants);
  if (s != Status::ok) return s;
  Status r = Status::ok;
  for (int j = 0; j < b.jobs && r == Status::ok; ++j)
    r = b.audits[j] != 0 ? b.subject->template job<true>(b.lengths[j], b.participants)
                         : b.subject->template job<false>(b.lengths[j], b.participants);
  b.executor->end_block();
  return r;
}

/// RealtimeSanitizer's check of one Subject (the case's claim): at P = 1, 2 and 4 (at most the cores),
/// BDSM_P3_JOBS blocks (120 by default; 24 under AddressSanitizer) of 1-4 jobs from scene_block, more
/// until every worker has entered a job; the serial twin steps the same samples, and the records are
/// compared at the end. Wait is the jobs' policy.
template <class T, class Wait>
void rtsan_check(const char* scene) {
  std::vector<int> ps;
  for (const int p : {1, 2, 4})
    if (p <= bdsmtest::pool::max_spin_p()) ps.push_back(p);
  const int blocks = bdsmtest::pool::env_int("BDSM_P3_JOBS", kAddressSanitizer ? 24 : 120);
  for (const int p : ps) {
    INFO(scene << ", P = " << p << ", " << wait_name<Wait>());
    TestPool<Wait> pool({p - 1});
    Subject<T> s(scene);
    Subject<T> twin(scene);
    REQUIRE(s.template bind<Wait>(pool) == Status::ok);
    s.start();
    twin.start();
    std::mt19937 rng(static_cast<unsigned>(91 + p));
    std::array<int, 4> lengths{};
    std::array<char, 4> audits{};
    std::int64_t k = 0;
    int b = 0;
    auto workers_ran = [&] {
      for (int w = 1; w < p; ++w)
        if (pool.counts(w).jobs.load() == 0) return false;
      return true;
    };
    {
      bdsmtest::Watchdog wd("T21's RealtimeSanitizer check", [&pool](std::FILE* f) { pool.dump(f); });
      const bdsmtest::CoverageLoop loop(blocks);
      for (; loop.more(b, workers_ran); ++b) {
        // The block's jobs, planned outside the block function: each within the samples left in its tick.
        const int jobs = 1 + static_cast<int>(rng() % 4U);
        int left = s.to_tick();
        for (int j = 0; j < jobs; ++j) {
          lengths[static_cast<std::size_t>(j)] = 1 + static_cast<int>(rng() % static_cast<unsigned>(left));
          audits[static_cast<std::size_t>(j)] = static_cast<char>(rng() & 1U);
          left -= lengths[static_cast<std::size_t>(j)];
          if (left == 0) left = bdsm::kControlPeriod;
        }
        const SceneBlock<T> call{&pool, &s, lengths.data(), audits.data(), jobs, p};
        REQUIRE(scene_block(call, static_cast<std::uint64_t>(b)) == Status::ok);
        for (int j = 0; j < jobs; ++j)
          for (int i = 0; i < lengths[static_cast<std::size_t>(j)]; ++i, ++k)
            twin.step(audits[static_cast<std::size_t>(j)] != 0);
        wd.tick();
      }
      const std::string diff = s.difference(twin, k - 1, false);  // the states (a plain sample's walk)
      INFO("the serial twin: " << diff);
      CHECK(diff.empty());
    }
    pool.quiesce();
    for (int w = 1; w < p; ++w) {
      INFO("worker " << w);
      CHECK(pool.counts(w).jobs.load() > 0);
    }
    // The workers' jobs entered: neither policy has unit hooks, so the pool counts no units here (the
    // hooked policies' runs count them: the Leg A and elastic cases).
    std::printf("[t21-rt] RealtimeSanitizer %s, %s, %s, P = %d: %d blocks, %lld samples, worker jobs %llu\n",
                kRtsan ? "on" : "off", scene, wait_name<Wait>(), p, b, static_cast<long long>(k),
                static_cast<unsigned long long>(pool.workers_sum(&bdsmtest::pool::Counts::jobs)));
  }
}

}  // namespace

// Claim: from a nonblocking block function (begin_block, the jobs, end_block), the job path makes no
// blocking call on any participant (RealtimeSanitizer, in the rtsan build: any such call aborts the
// test; the pool's canary shows the workers' jobs are checked) at P = 1, 2 and 4, on the typical cut under
// SpinWait and under the real-time pool's TimedSpin and on the wired key under the latter, and its bits are
// the serial twin's. Method: test_pool.cpp's
// RealtimeSanitizer check with the scenes' jobs (BDSM_P3_JOBS blocks, 120 by default and 24 under
// AddressSanitizer, of 1-4 jobs; more until every worker entered a job: [timing-dependent]).
TEST_CASE(
    "t21 real time: RealtimeSanitizer, the typical cut and the wired key from a nonblocking block "
    "function, P = 1, 2 and 4",
    "[t21][rt][rtsan][tsan][timing-dependent]") {
  rtsan_check<double, SpinWait>("typical");
  rtsan_check<double, PoolTimedSpin>("typical");
  rtsan_check<double, PoolTimedSpin>("wired_key");
}

// Claim: the same where P3.4's phases open, and for the other two assemblies: a split board
// (typical_ranges, 4 x 4), a KeyChord's groups as units (top_chord_ff_5) and a StringKey with its one
// group on the driver and its damper (damped_key_84_k4). Method: the same check.
TEST_CASE(
    "t21 real time: RealtimeSanitizer, a split board, a chord and a damped key from a nonblocking block "
    "function, P = 1, 2 and 4",
    "[t21][rt][rtsan][tsan][timing-dependent]") {
  rtsan_check<double, SpinWait>("typical_ranges");
  rtsan_check<double, PoolTimedSpin>("top_chord_ff_5");
  rtsan_check<double, PoolTimedSpin>("damped_key_84_k4");
}

// Claim: the same where P3.5's phases open, and for a job of several clusters: split strings (typical_split),
// a KeyChord's strings as units (chord_units), and that chord, the wired key and a damped key in one job, the
// last stepped whole. Method: the same check.
TEST_CASE(
    "t21 real time: RealtimeSanitizer, split strings, strings as units and a job of several clusters from a "
    "nonblocking block function, P = 1, 2 and 4",
    "[t21][rt][rtsan][tsan][timing-dependent]") {
  rtsan_check<double, PoolTimedSpin>("typical_split");
  rtsan_check<double, SpinWait>("chord_units");
  rtsan_check<double, PoolTimedSpin>("chord_units+wired_key+damped_key_84_k4");
}

namespace {

// ===========================================================================================================
// The elastic controls and the straggler
// ===========================================================================================================

/// The elastic check (the case's claim): on the typical cut, each variant (every control; the workers
/// serialized; the caller first; every worker a straggler) at P = 2 .. the cores (2 and the cores under
/// AddressSanitizer), Leg A's lockstep;
/// then the coverage over all runs: workers ran units, stragglers were held and started none after a
/// hold, workers entered late and sat jobs out.
template <class T>
void elastic_check() {
  const int top = bdsmtest::pool::max_spin_p();
  if (top < 2) SKIP("one core: no worker to run beside the caller");
  const SceneEntry<T>& e = entry<T>("typical");
  JobCoverage cov;
  int runs = 0;
  struct Variant {
    bdsmtest::pool::Serialize serialize;
    double straggle;  // < 0: all_controls'
    const char* name;
  };
  const Variant variants[] = {{bdsmtest::pool::Serialize::none, -1.0, "every control"},
                              {bdsmtest::pool::Serialize::workers, -1.0, "serialized workers"},
                              {bdsmtest::pool::Serialize::caller_first, -1.0, "the caller first"},
                              {bdsmtest::pool::Serialize::none, 1.0, "every worker a straggler"}};
  for (const Variant& v : variants)
    for (int p = 2; p <= top; p = kAddressSanitizer && p < top ? top : p + 1) {  // ASan: 2 and the top
      CandidateSpec c;
      c.policy = runs % 2 == 0 ? Policy::elastic : Policy::elastic_timed;
      c.participants = p;
      c.seed = 4000U + static_cast<std::uint64_t>(p) * 17 + static_cast<std::uint64_t>(runs);
      c.serialize = v.serialize;
      c.straggle = v.straggle;
      RunConfig cfg;
      cfg.scene = e.name;
      cfg.length = Length::tsan;
      cfg.precision = std::is_same_v<T, float> ? "float" : "double";
      cfg.seed = static_cast<std::uint64_t>(runs) + 1;
      cfg.ftz = p % 2 == 1;
      cfg.segmentation = Segmentation{0, true};
      const RunReport r =
          bdsm::t21::run_lockstep<T>(bdsm::t21::reference_of(e, Length::tsan, 1),
                                     bdsm::t21::candidate_of(e, Length::tsan, 1, c, &cov), cfg);
      std::printf("[t21-rt] elastic (%s): %s\n", v.name, r.summary().c_str());
      INFO(v.name << ": " << r.summary());
      CHECK(r.ok);
      ++runs;
    }
  std::printf(
      "[t21-rt] elastic, %d runs: worker jobs %lld, worker units %lld, straggler holds %lld (units "
      "after one %lld), late entries %lld, jobs sat out %lld\n",
      runs, static_cast<long long>(cov.worker_jobs), static_cast<long long>(cov.worker_units),
      static_cast<long long>(cov.straggles), static_cast<long long>(cov.straggler_units),
      static_cast<long long>(cov.lates), static_cast<long long>(cov.skips));
  CHECK(cov.straggles > 0);
  CHECK(cov.straggler_units == 0);  // a straggler claims nothing of the job it was held in
  CHECK(cov.lates > 0);
  CHECK(cov.skips > 0);
  CHECK(cov.worker_units > 0);
}

}  // namespace

// Claim: the elastic controls and the straggler (7.4's elastic row) change no bit: on the typical scene's
// TSan cut, under the hooked spin policy and TimedSpin with the hooks, in turn, with every seeded control on
// (late, absent, stopped and delayed workers, a perturbed claim order, stragglers), with the workers
// serialized beside the caller, with the workers entering only once the caller is done (they find each job
// closed), and with every worker held as a straggler in every job, at P = 2 .. max_spin_p: Leg A's lockstep
// gives 0 differences, no hang (the watchdog), and no straggler starts a unit of a job it was held in.
// Method: run_lockstep, jobs and blocks drawn, double.
TEST_CASE("t21 elastic: the seeded controls and the straggler on the typical cut, the serial step's bits",
          "[t21][elastic][tsan]") {
  elastic_check<double>();
}

namespace {

// ===========================================================================================================
// Misuse
// ===========================================================================================================

/// A host update's commit hook that fails it: the string's boundary mass far below Y_bb / T (Z < 0,
/// test_host_updates_review.cpp's failing hook), so apply_host_updates leaves the cluster unprepared.
template <class T>
struct FailingHook {
  bdsm::Cluster<T>* cluster = nullptr;  ///< the cluster whose updates it fails
  int commits = 0;                      ///< the updates it failed
  /// The commit hook (Cluster::set_string_commit_hook's signature): string s's boundary made
  /// impossible, so the update that called it fails.
  static void commit(void* ctx, int s) noexcept BDSM_NONBLOCKING {
    auto* self = static_cast<FailingHook*>(ctx);
    ++self->commits;
    // The cluster's own string, by its accessor (the scene's strings are the cluster's).
    bdsm::CBString<T>& st =
        const_cast<bdsm::CBString<T>&>(*bdsm::ClusterTestAccess::string(*self->cluster, s));
    st.set_boundary(1e-9 * st.boundary_mass(), st.boundary_stiffness());
    (void)st.prepare();
  }
};

/// A scene whose cluster's first host update fails (the retune scene with its commit hook replaced by
/// FailingHook and string 0 staged): from that tick on, the cluster is unprepared.
template <class T>
bdsm::t21::SceneFactory<T> failing_retune(std::vector<std::unique_ptr<FailingHook<T>>>& hooks) {
  return [&hooks]() -> std::unique_ptr<Scene<T>> {
    std::unique_ptr<Scene<T>> s = entry<T>("retune").build(Length::tsan, 1);
    if (s == nullptr) return nullptr;
    bdsm::Cluster<T>& c = *s->stepped_cluster();
    hooks.push_back(std::make_unique<FailingHook<T>>());
    hooks.back()->cluster = &c;
    c.set_string_commit_hook(&FailingHook<T>::commit, hooks.back().get());
    if (c.stage_string_update(0) != Status::ok) return nullptr;
    return s;
  };
}

}  // namespace

// Claim: the misuse list (the file comment) is refused as documented, changing nothing, or gives the
// serial twin's bits. Method: twins of the typical scene (one stepped serially, one through jobs)
// compared by records after each step; the shared keys' fast clusters; a two-bank cluster with its
// board added twice; the retune scene with a failing host update in run_lockstep against its serial
// twin at P = 1 and through the test pool. Exact bits.
TEST_CASE(
    "t21 misuse: the input log, ticks, binding, re-prepare, init and destruction with stragglers, "
    "fast clusters, a part twice, a failing host update",
    "[t21][misuse][tsan]") {
  using T = double;
  using Cl = bdsm::Cluster<T>;
  const SceneEntry<T>& typical = entry<T>("typical");
  bdsm::rt::SerialExecutor serial;
  TestPool<bdsm::rt::SpinWait> pool_a({1});
  TestPool<bdsm::rt::SpinWait> pool_b({2});
  std::unique_ptr<Scene<T>> ref = typical.build(Length::tsan, 1);
  std::unique_ptr<Scene<T>> cand = typical.build(Length::tsan, 1);
  REQUIRE((ref != nullptr && cand != nullptr));
  Cl& rc = *ref->stepped_cluster();
  Cl& cc = *cand->stepped_cluster();
  std::uint64_t block = 0;
  const auto job = [&](bdsm::rt::Executor& ex, int n, int cap, bool audit) {
    REQUIRE(ex.begin_block(++block, ex.max_participants()) == Status::ok);
    const Status st = audit ? cc.template run_job<true>(n, cap) : cc.template run_job<false>(n, cap);
    ex.end_block();
    return st;
  };
  const auto serial_steps = [&](int n, bool audit) {
    for (int i = 0; i < n; ++i) ref->step(audit);
  };
  const auto same = [&](bool audit) {
    const std::string d = compare_now(*ref, *cand, rc.sample_time(), audit);
    INFO("the twins differ: " << d);
    CHECK(d.empty());
    CHECK(rc.sample_time() == cc.sample_time());
  };

  // 1. A full input log: Capacity::input_log entries (the default, (banks + strings) x 32), one more
  //    refused (out_of_memory, nothing staged); the job then adds every one at its sample, as the
  //    per-step calls add them before each step.
  REQUIRE(cc.template bind_executor<bdsm::rt::SerialSync>(serial) == Status::ok);
  REQUIRE(cc.sample_time() % bdsm::kControlPeriod == 0);
  const auto cap = static_cast<int>(cc.input_log_capacity());
  REQUIRE(cap >= bdsm::kControlPeriod);
  const int per = cap / bdsm::kControlPeriod;
  for (int s = 0; s < bdsm::kControlPeriod; ++s)
    for (int j = 0; j < per; ++j)
      REQUIRE(cc.stage_bank_effort(s, 0, (s + j) % 32, 1e-4 * (j + 1)) == Status::ok);
  for (int s = 0; s < cap - per * bdsm::kControlPeriod; ++s)
    REQUIRE(cc.stage_bank_effort(bdsm::kControlPeriod - 1, 0, s % 32, -2e-4) == Status::ok);
  CHECK(cc.staged_inputs() == static_cast<std::size_t>(cap));
  CHECK(cc.stage_bank_effort(bdsm::kControlPeriod - 1, 0, 0, 1.0) == Status::out_of_memory);
  CHECK(cc.staged_inputs() == static_cast<std::size_t>(cap));
  // 2. A job across a tick: refused (invalid_argument), nothing run, the log kept.
  const std::int64_t t0 = cc.sample_time();
  CHECK(job(serial, bdsm::kControlPeriod + 1, 1, false) == Status::invalid_argument);
  CHECK(cc.sample_time() == t0);
  CHECK(cc.staged_inputs() == static_cast<std::size_t>(cap));
  for (int s = 0; s < bdsm::kControlPeriod; ++s) {
    for (int j = 0; j < per; ++j) rc.external_bank_effort(0, (s + j) % 32, 1e-4 * (j + 1));
    if (s == bdsm::kControlPeriod - 1)
      for (int x = 0; x < cap - per * bdsm::kControlPeriod; ++x) rc.external_bank_effort(0, x % 32, -2e-4);
    ref->step(true);
  }
  REQUIRE(job(serial, bdsm::kControlPeriod, 1, true) == Status::ok);
  CHECK(cc.staged_inputs() == 0);
  same(true);

  // 3. Binding twice: the same executor again, then another (pool_a: 2 participants), then a third
  //    (pool_b: 3); each job after it gives the twin's bits.
  REQUIRE(cc.template bind_executor<bdsm::rt::SerialSync>(serial) == Status::ok);
  REQUIRE(job(serial, 7, 1, false) == Status::ok);
  serial_steps(7, false);
  same(false);
  REQUIRE(cc.template bind_executor<bdsm::rt::SpinWait>(pool_a) == Status::ok);
  REQUIRE(job(pool_a, 9, 2, true) == Status::ok);
  serial_steps(9, true);
  same(true);
  REQUIRE(cc.template bind_executor<bdsm::rt::SpinWait>(pool_b) == Status::ok);
  REQUIRE(job(pool_b, 16, 3, false) == Status::ok);
  serial_steps(16, false);
  same(false);
  // A job above the executor's participants, or above the bound, is refused (invalid_argument).
  CHECK(job(pool_b, 4, 4, false) == Status::invalid_argument);

  // 4. A re-prepare of the bound cluster (it quiesces, rebuilds the plan and the protocol's words): the
  //    twin prepared again too, and the jobs after it give its bits.
  CHECK_FALSE(pool_b.quiesced());
  REQUIRE(cc.prepare() == Status::ok);
  CHECK(pool_b.quiesced());
  REQUIRE(rc.prepare() == Status::ok);
  CHECK(cc.executor_bound());
  REQUIRE(job(pool_b, bdsm::samples_to_tick(cc.sample_time()), 3, true) == Status::ok);
  serial_steps(static_cast<int>(cc.sample_time() - rc.sample_time()), true);
  same(true);

  // 5. A group's fast cluster (shared_keys' hosts' groups): binding, a job and staging refused
  //    (invalid_argument), nothing bound.
  {
    std::unique_ptr<Scene<T>> sk = entry<T>("shared_keys").build(Length::tsan, 1);
    REQUIRE(sk != nullptr);
    int fast = 0;
    for (const Cl* c : sk->parts().clusters) {
      if (!c->owned_by_host()) continue;
      Cl& f = const_cast<Cl&>(*c);  // the scene holds its clusters itself; Parts shows them const
      CHECK(f.template bind_executor<bdsm::rt::SerialSync>(serial) == Status::invalid_argument);
      CHECK_FALSE(f.executor_bound());
      CHECK(f.stage_bank_effort(0, 0, 0, 1.0) == Status::invalid_argument);
      REQUIRE(serial.begin_block(++block, 1) == Status::ok);
      CHECK(f.template run_job<false>(1, 1) == Status::invalid_argument);
      serial.end_block();
      ++fast;
    }
    CHECK(fast == 4);
  }

  // 6. One part twice (the board added twice): bind_executor refuses it (invalid_argument, nothing
  //    bound) while the serial step accepts it; bound first, a re-prepare after the duplicate refuses it
  //    and leaves the cluster unprepared, its jobs moving the clock alone.
  {
    const double fs = 48000.0;
    bdsmtest::OwnedBank<T> board(4, 2, fs);
    bdsmtest::plan::fill_bank(board.bank, 60.0, 10.0, 0.3, fs, 0.1);
    typename Cl::Capacity dc{.banks = 2, .strings = 0, .ports = 0, .host_ports = 0};
    dc.max_participants = 2;
    bdsmtest::OwnedCluster<T> twice(dc, fs);
    REQUIRE(twice.cluster.add_bank(&board.bank) == 0);
    REQUIRE(twice.cluster.add_bank(&board.bank) == 1);
    CHECK(twice.cluster.prepare() == Status::ok);
    twice.cluster.template step<true>();
    CHECK(twice.cluster.template bind_executor<bdsm::rt::SerialSync>(serial) == Status::invalid_argument);
    CHECK_FALSE(twice.cluster.executor_bound());
    bdsmtest::OwnedCluster<T> later(dc, fs);
    REQUIRE(later.cluster.add_bank(&board.bank) == 0);
    REQUIRE(later.cluster.prepare() == Status::ok);
    REQUIRE(later.cluster.template bind_executor<bdsm::rt::SerialSync>(serial) == Status::ok);
    REQUIRE(later.cluster.add_bank(&board.bank) == 1);
    CHECK(later.cluster.prepare() == Status::invalid_argument);
    CHECK_FALSE(later.cluster.prepared());
    const double q0 = board.bank.position(0);
    const std::int64_t lt0 = later.cluster.sample_time();
    REQUIRE(serial.begin_block(++block, 1) == Status::ok);
    CHECK(later.cluster.template run_job<false>(3, 1) == Status::ok);
    serial.end_block();
    CHECK(later.cluster.sample_time() == lt0 + 3);
    CHECK(board.bank.position(0) == q0);
  }

  // 7. An init() and a destruction while bound, every worker held as a straggler (held at its first
  //    claim attempt of every job until the next job is published, or quiesce retires it): init()
  //    quiesces and forgets the binding, the destructor quiesces; no straggler starts a unit after its
  //    hold, nothing hangs or races (ThreadSanitizer).
  {
    using W = bdsmtest::pool::HookedSpinWait;
    Controls c;
    c.seed = 7;
    c.straggle = 1.0;
    TestPool<W> held({3, c});
    bdsmtest::Watchdog wd("T21 misuse: stragglers", [&held](std::FILE* f) { held.dump(f); });
    {
      // The memory init() carves again, declared first: it outlives the scene whose cluster it holds.
      typename Cl::Capacity small{.banks = 1, .strings = 0, .ports = 0, .host_ports = 0};
      small.max_participants = 4;
      bdsm::HeapArena arena(Cl::required_bytes(small));
      std::unique_ptr<Scene<T>> a = typical.build(Length::tsan, 1);
      REQUIRE(a != nullptr);
      Cl& ac = *a->stepped_cluster();
      REQUIRE(ac.template bind_executor<W>(held) == Status::ok);
      for (int j = 0; j < 4; ++j) {
        REQUIRE(held.begin_block(++block, 4) == Status::ok);
        REQUIRE(ac.template run_job<true>(bdsm::samples_to_tick(ac.sample_time()), 4) == Status::ok);
        held.end_block();
        wd.tick();
      }
      // init() on fresh memory, the workers still held in the last job.
      CHECK(ac.init(arena, small, 48000.0) == Status::ok);
      CHECK_FALSE(ac.executor_bound());
      // Bound again (no topology: the job moves the clock), then destroyed with the workers held.
      REQUIRE(ac.template bind_executor<W>(held) == Status::ok);
      REQUIRE(held.begin_block(++block, 4) == Status::ok);
      REQUIRE(ac.template run_job<false>(5, 4) == Status::ok);
      held.end_block();
      std::unique_ptr<Scene<T>> b = typical.build(Length::tsan, 1);
      REQUIRE(b != nullptr);
      REQUIRE(b->stepped_cluster()->template bind_executor<W>(held) == Status::ok);
      REQUIRE(held.begin_block(++block, 4) == Status::ok);
      REQUIRE(b->stepped_cluster()->template run_job<true>(7, 4) == Status::ok);
      held.end_block();
      b.reset();  // its cluster's destructor quiesces the pool, the workers held in its last job
      wd.tick();
      ac.unbind_executor();
    }  // a's cluster goes before the arena it was carved from
    held.quiesce();
    CHECK(held.workers_sum(&bdsmtest::pool::Counts::straggles) > 0);
    CHECK(held.workers_sum(&bdsmtest::pool::Counts::straggler_units) == 0);
  }

  // 8. A host update that fails inside a job (the retune scene's first tick): the cluster unprepared
  //    from that sample on, each sample then doing what step() does there with the hooks around it
  //    (the observer at every sample), so the lockstep against the serial twin, which fails the same
  //    update, gives 0 differences; through the serial executor and the test pool.
  {
    std::vector<std::unique_ptr<FailingHook<T>>> hooks;
    for (const Policy pol : {Policy::serial_sync, Policy::spin}) {
      CandidateSpec c;
      c.policy = pol;
      c.participants = pol == Policy::spin ? std::min(3, bdsmtest::pool::max_spin_p()) : 1;
      RunConfig cfg;
      cfg.scene = "retune";
      cfg.length = Length::tsan;
      cfg.precision = "double";
      cfg.seed = 1;
      cfg.segmentation = Segmentation{0, true};
      JobCoverage cov;
      const bdsm::t21::SceneFactory<T> build = failing_retune<T>(hooks);
      const RunReport r = bdsm::t21::run_lockstep<T>(
          [&build]() -> std::unique_ptr<bdsm::t21::Stepper<T>> {
            return std::make_unique<bdsm::t21::ReferenceStepper<T>>(build());
          },
          bdsm::t21::candidate_of<T>(build, c, &cov), cfg);
      std::printf("[t21-rt] misuse, a failing host update: %s\n", r.summary().c_str());
      INFO(r.summary());
      CHECK(r.ok);
      CHECK(cov.jobs > 0);
    }
    // Every scene built (a reference and a candidate per run) had its update fail at its first tick.
    CHECK(hooks.size() == 4);
    for (const auto& h : hooks) CHECK(h->commits > 0);
  }
}
