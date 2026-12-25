// ADR-0003 5.8 and 7.2 (P1 step P1.1a): the per-sample region checks of rt_probe.hpp. Each trips
// on its positive control on the thread and block that did it: a sched_yield, a first-touch page,
// a worker's allocation, a wake or park inside a region, a second one in a block, a park on the
// audio thread or a wake on a worker. Today's serial step (the ff chord on sub-stepped keys, the
// wired key) reports nothing from block one, per thread as T5 rules: no allocation or free, no
// system call, no wake or park, and no page fault in a fresh instance. The first instance a
// process runs also takes the faults of the step's code pages, executed there for the first time;
// they are reported, not judged (5.8 touches buffers and stacks, not code). Misuse is refused, or
// counts nothing, or (a thread that outlives its probe) aborts, alike on every platform.
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <sched.h>
#include <signal.h>
#include <string>
#include <sys/mman.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/rt/denormal.hpp"

#include "rt_probe.hpp"

namespace {
using bdsmtest::rt::Probe;
using bdsmtest::rt::ThreadCounts;
using bdsmtest::rt::WindowCounts;

#if defined(__linux__)
constexpr bool kPerThreadSyscalls = true;  // the seccomp supervisor's counts
#else
constexpr bool kPerThreadSyscalls = false;  // macOS: task-wide windows only
#endif

// The probe's own code runs once in this process before any measured region, so the first
// execution of its pages faults here.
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

void require_measuring(const Probe& probe) {
#if defined(__linux__)
  // Linux CI: the supervisor must run wherever the build's counts are exact (not under TSan).
  if (Probe::exact_syscalls()) REQUIRE(probe.supervisor_running());
#else
  (void)probe;
#endif
}

// System calls in regions: per thread (Linux) or task-wide over the windows (macOS).
long region_syscalls(const Probe& probe, int id) {
  const ThreadCounts c = probe.counts(id);
  if (c.syscalls >= 0) return c.syscalls;
  const WindowCounts w = probe.window();
  return w.measured ? w.syscalls : -1;
}
long region_faults(const Probe& probe, int id) {
  const ThreadCounts c = probe.counts(id);
  if (c.faults >= 0) return c.faults;
  const WindowCounts w = probe.window();
  return w.measured ? w.faults : -1;
}
long first_bad_block(const Probe& probe, int id) {
  const ThreadCounts c = probe.counts(id);
  if (c.syscalls >= 0 || c.faults >= 0) return c.first_bad_block;
  return probe.window().first_bad_block;
}
// Window sets (WindowCounts::call_blocks, fault_blocks): whether block b's window had one, and
// whether any window did. On macOS the counts are the task's, so another thread's call can land in
// any window, as on GitHub's runners; the checks judge a planted call by its own window, and a
// call that should not be there only if it recurs in the same window of every run.
bool window_had(const std::array<std::uint64_t, 4>& set, long b) {
  return b >= 0 && b < 256 && ((set[static_cast<std::size_t>(b / 64)] >> (b % 64)) & 1U) != 0;
}
bool any_window(const std::array<std::uint64_t, 4>& set) { return (set[0] | set[1] | set[2] | set[3]) != 0; }
}  // namespace

TEST_CASE("P1.1a region probe: empty regions count nothing", "[rt][T5][P1.1a]") {
  warm_probe();
  // Where the counts are the task's (macOS), up to three runs, judging only windows that had a
  // call or fault in every run: a miscalibrated baseline recurs, another thread's call does not.
  std::array<std::uint64_t, 4> calls{};
  std::array<std::uint64_t, 4> faults{};
  for (int run = 0; run < 3; ++run) {
    Probe probe;
    require_measuring(probe);
    REQUIRE(probe.spawn(0, [&probe] {
      for (long b = 0; b < 64; ++b) {
        Probe::note_wake(b);  // one wake per block, outside the region: allowed on the audio thread
        probe.begin_window();
        {
          Probe::Region region(b);
        }
        probe.end_window(b);
      }
    }));
    probe.join_all();
    const ThreadCounts c = probe.counts(0);
    INFO(probe.describe(0));
    REQUIRE(c.attached);
    CHECK(c.regions == 64);
    CHECK(c.wakes == 64);
    if (Probe::counts_allocations()) CHECK(c.allocations == 0);
    if (Probe::counts_allocations()) CHECK(c.frees == 0);
    CHECK(c.extra_wakes == 0);
    CHECK(c.wakes_in_region == 0);
    if (Probe::exact_syscalls() && Probe::exact_faults()) CHECK(c.clean());
    if (!Probe::task_wide_counts()) {
      if (Probe::exact_syscalls() && probe.measures_syscalls()) CHECK(region_syscalls(probe, 0) == 0);
      if (Probe::exact_faults() && probe.measures_faults()) CHECK(region_faults(probe, 0) == 0);
      break;
    }
    const WindowCounts w = probe.window();
    for (std::size_t i = 0; i < calls.size(); ++i) {
      calls[i] = run == 0 ? w.call_blocks[i] : (calls[i] & w.call_blocks[i]);
      faults[i] = run == 0 ? w.fault_blocks[i] : (faults[i] & w.fault_blocks[i]);
    }
    if (!any_window(calls) && !any_window(faults)) break;
  }
  if (Probe::task_wide_counts() && Probe::exact_syscalls()) CHECK_FALSE(any_window(calls));
  if (Probe::task_wide_counts() && Probe::exact_faults()) CHECK_FALSE(any_window(faults));
}

TEST_CASE("P1.1a region probe: a sched_yield in a region is a system call in that block", "[rt][T5][P1.1a]") {
  warm_probe();
  Probe probe;
  require_measuring(probe);
  REQUIRE(probe.spawn(0, [&probe] {
    for (long b = 0; b < 8; ++b) {
      probe.begin_window();
      {
        Probe::Region region(b);
        if (b == 5) sched_yield();
      }
      probe.end_window(b);
    }
  }));
  probe.join_all();
  INFO(probe.describe(0));
  REQUIRE(probe.counts(0).attached);
  if (!probe.measures_syscalls()) {
    WARN("system calls are not measured in this build (Linux under TSan, or no counters)");
    return;
  }
  CHECK(region_syscalls(probe, 0) >= 1);
  if (Probe::exact_syscalls() && Probe::task_wide_counts()) {
    CHECK(window_had(probe.window().call_blocks, 5));  // another thread's call may add to the count
  } else if (Probe::exact_syscalls()) {
    CHECK(region_syscalls(probe, 0) == 1);
    CHECK(first_bad_block(probe, 0) == 5);
  }
#if defined(__linux__)
  CHECK(probe.counts(0).first_syscall_nr == SYS_sched_yield);
#endif
}

TEST_CASE("P1.1a region probe: a first-touch page in a region is a page fault in that block",
          "[rt][T5][P1.1a]") {
  warm_probe();
  const long page = sysconf(_SC_PAGESIZE);
  REQUIRE(page > 0);
  void* fresh = mmap(nullptr, static_cast<std::size_t>(4 * page), PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANON, -1, 0);
  REQUIRE(fresh != MAP_FAILED);
  Probe probe;
  require_measuring(probe);
  REQUIRE(probe.spawn(0, [&probe, fresh, page] {
    for (long b = 0; b < 8; ++b) {
      probe.begin_window();
      {
        Probe::Region region(b);
        if (b == 3) static_cast<volatile unsigned char*>(fresh)[2 * page] = 1;
      }
      probe.end_window(b);
    }
  }));
  probe.join_all();
  munmap(fresh, static_cast<std::size_t>(4 * page));
  INFO(probe.describe(0));
  REQUIRE(probe.counts(0).attached);
  REQUIRE(probe.measures_faults());
  CHECK(region_faults(probe, 0) >= 1);
  if (Probe::exact_faults() && Probe::task_wide_counts()) {
    CHECK(window_had(probe.window().fault_blocks, 3));  // another thread's fault may add to the count
  } else if (Probe::exact_faults()) {
    CHECK(region_faults(probe, 0) == 1);
    CHECK(first_bad_block(probe, 0) == 3);
  }
}

TEST_CASE("P1.1a region probe: a worker's allocation in its region counts on the worker only",
          "[rt][T5][P1.1a]") {
  warm_probe();
  static void* volatile sink = nullptr;  // a direct operator new call cannot be elided
  Probe probe;
  require_measuring(probe);
  REQUIRE(probe.spawn(0, [] {
    for (long b = 0; b < 8; ++b) {
      Probe::Region region(b);
    }
  }));
  REQUIRE(probe.spawn(1, [] {
    for (long b = 0; b < 8; ++b) {
      Probe::Region region(b);
      if (b == 2) {
        sink = ::operator new(64);
        ::operator delete(sink);
      }
      // Linux, per thread: the worker's system call, not the audio thread's.
      if (kPerThreadSyscalls && b == 6) sched_yield();
    }
  }));
  probe.join_all();
  const ThreadCounts audio = probe.counts(0);
  const ThreadCounts worker = probe.counts(1);
  INFO(probe.describe(0));
  INFO(probe.describe(1));
  REQUIRE(audio.attached);
  REQUIRE(worker.attached);
  if (Probe::counts_allocations()) CHECK(audio.allocations == 0);
  if (Probe::counts_allocations()) CHECK(audio.frees == 0);
  if (Probe::counts_allocations()) CHECK(worker.allocations == 1);
  if (Probe::counts_allocations()) CHECK(worker.frees == 1);
  if (Probe::counts_allocations()) {  // the worker's first bad block is its allocation's
    CHECK(worker.first_bad_block == 2);
    CHECK(!worker.clean());
  }
#if defined(__linux__)
  if (probe.measures_syscalls() && Probe::exact_syscalls()) {
    CHECK(audio.syscalls == 0);
    CHECK(worker.syscalls >= 1);  // the yield, and whatever the first allocation of a thread asks for
  }
#endif
}

TEST_CASE("P1.1a region probe: misuse is refused or counts nothing", "[rt][T5][P1.1a]") {
  static void* volatile worker_sink = nullptr;  // one per thread: the two run at once
  static void* volatile main_sink = nullptr;
  Probe probe;
  CHECK_FALSE(probe.spawn(-1, [] {}));
  CHECK_FALSE(probe.spawn(bdsmtest::rt::kMaxParticipants, [] {}));
  bool second_attach = true;
  bool spawned_inside = true;
  bool attached_again = true;
  REQUIRE(probe.spawn(2, [&probe, &second_attach, &spawned_inside, &attached_again] {
    second_attach = probe.attach(3);         // a thread attaches once
    spawned_inside = probe.spawn(5, [] {});  // on Linux the new thread would inherit the filter
    {
      Probe::Region outer(0);
      {
        Probe::Region inner(1);  // part of block 0's region
      }
      worker_sink = ::operator new(8);  // still inside block 0's region
      ::operator delete(worker_sink);
    }
    Probe::detach();
    attached_again = probe.attach(6);  // once in a thread's life, detached or not
  }));
  CHECK_FALSE(probe.spawn(2, [] {}));  // one thread per participant
  {
    Probe::Region region(0);  // this thread is not attached: nothing is counted for it
    Probe::note_wake(0);
    Probe::note_park(0);
    main_sink = ::operator new(8);
    ::operator delete(main_sink);
  }
  CHECK_FALSE(probe.attach(4));  // never the main thread: it cannot exit before the probe ends
  probe.join_all();
  const ThreadCounts c = probe.counts(2);
  INFO(probe.describe(2));
  CHECK_FALSE(second_attach);
  CHECK_FALSE(spawned_inside);
  CHECK_FALSE(attached_again);
  CHECK(c.attached);
  CHECK(c.regions == 1);
  if (Probe::counts_allocations()) CHECK(c.allocations == 1);
  if (Probe::counts_allocations()) CHECK(c.frees == 1);
  if (Probe::counts_allocations()) CHECK(c.first_bad_block == 0);  // the allocation's block
  CHECK_FALSE(probe.counts(3).attached);
  CHECK(probe.counts(3).regions == 0);
  CHECK(probe.counts(3).attach_errno == EBUSY);
  CHECK_FALSE(probe.counts(4).attached);
  CHECK(probe.counts(4).attach_errno == EPERM);
  CHECK_FALSE(probe.counts(6).attached);
  CHECK(probe.counts(6).attach_errno == EBUSY);
  CHECK_FALSE(probe.counts(-1).attached);
  CHECK(probe.counts(0).wakes == 0);
  CHECK(probe.counts(0).parks == 0);
  // The refused spawn reserved nothing: participant 5 is still free.
  CHECK_FALSE(probe.counts(5).attached);
  REQUIRE(probe.spawn(5, [] {}));
  probe.join_all();
  CHECK(probe.counts(5).attached);
}

namespace {
// A misuse that must abort runs in a child process, which turns SIGABRT into exit status
// kAborted (so no crash report is written); the parent reads its stderr and how it ended.
constexpr int kAborted = 86;
constexpr int kNotAttached = 87;

struct ChildEnd {
  bool exited = false;
  int code = -1;
  bool signaled = false;
  int term_signal = 0;
  std::string err;
};

ChildEnd run_in_child(void (*body)()) {
  int fds[2] = {-1, -1};
  REQUIRE(pipe(fds) == 0);
  std::fflush(stdout);
  std::fflush(stderr);
  const pid_t pid = fork();
  if (pid == 0) {  // the child: no Catch2 here
    close(fds[0]);
    dup2(fds[1], STDERR_FILENO);
    close(fds[1]);
    struct sigaction sa{};
    sa.sa_handler = [](int) { _exit(kAborted); };
    sigemptyset(&sa.sa_mask);
    sigaction(SIGABRT, &sa, nullptr);
    body();
    _exit(0);  // the body returned: nothing aborted
  }
  close(fds[1]);
  ChildEnd end;
  if (pid < 0) {
    close(fds[0]);
    FAIL("fork failed");
    return end;
  }
  char buf[512];
  for (;;) {
    const ssize_t n = read(fds[0], buf, sizeof buf);
    if (n > 0) {
      end.err.append(buf, static_cast<std::size_t>(n));
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  close(fds[0]);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) FAIL("waitpid failed");
  }
  end.exited = WIFEXITED(status);
  end.code = end.exited ? WEXITSTATUS(status) : -1;
  end.signaled = WIFSIGNALED(status);
  end.term_signal = end.signaled ? WTERMSIG(status) : 0;
  return end;
}

// P3's trap: a worker attaches, runs its region and detaches, and is still parked when its probe
// ends, as with `Pool pool(3); Probe probe;` (the pool outlives the probe). On Linux the worker
// could never exit afterwards (its filter, answered by nobody, fails exit too); ~Probe aborts first.
void worker_outlives_probe() {
  std::atomic<int> stage{0};  // 1: the worker has detached; it then waits for a 2 that never comes
  std::thread worker;         // declared before the probe, so it outlives it
  {
    Probe probe;
    worker = std::thread([&probe, &stage] {
      if (!probe.attach(1)) _exit(kNotAttached);
      {
        Probe::Region region(0);
      }
      Probe::detach();
      stage.store(1);
      while (stage.load() != 2) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    while (stage.load() != 1) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }  // ~Probe: participant 1 has not exited
  _exit(0);  // only if ~Probe let it outlive the probe (the worker is never joined)
}
}  // namespace

TEST_CASE("P1.1a region probe: a thread that outlives its probe aborts ~Probe on every platform",
          "[rt][T5][P1.1a]") {
  const ChildEnd end = run_in_child(worker_outlives_probe);
  INFO("the child's stderr: " << end.err);
  INFO("exited " << end.exited << " with " << end.code << ", signaled " << end.signaled << " by "
                 << end.term_signal << " (" << kNotAttached << ": the worker could not attach)");
  CHECK(end.exited);
  CHECK(end.code == kAborted);
  CHECK(end.err.find("rt_probe: participant 1's thread has not exited when its probe ends (detached)") !=
        std::string::npos);
}

TEST_CASE("P1.1a region probe: the wake and park shim, per thread and per block id", "[rt][T5][P1.1a]") {
  Probe probe;
  REQUIRE(probe.spawn(0, [] {
    for (long b = 0; b < 6; ++b) {
      if (b != 4) Probe::note_wake(b);  // one wake per block, outside the region
      if (b == 2) Probe::note_wake(b);  // a second wake in block 2
      Probe::Region region(b);
      if (b == 3) Probe::note_wake(b);  // a wake inside block 3's region, and its second
    }
    Probe::note_park(5);  // the audio thread never parks
  }));
  REQUIRE(probe.spawn(1, [] {
    for (long b = 0; b < 6; ++b) {
      {
        Probe::Region region(b);
        if (b == 1) Probe::note_park(b);  // a park inside block 1's region
      }
      if (b != 1) Probe::note_park(b);  // one park per block, after the region
      if (b == 4) Probe::note_park(b);  // a second park in block 4
    }
    Probe::note_wake(6);  // workers never wake
  }));
  probe.join_all();
  const ThreadCounts audio = probe.counts(0);
  const ThreadCounts worker = probe.counts(1);
  INFO(probe.describe(0));
  INFO(probe.describe(1));
  CHECK(audio.wakes == 7);
  CHECK(audio.wakes_in_region == 1);
  CHECK(audio.extra_wakes == 2);
  CHECK(audio.parks == 1);
  CHECK(audio.extra_parks == 1);
  // The first bad block is the shim's only where faults are exact: under TSan (Linux counts per
  // thread) the runtime's own shadow-memory faults can come first, in block 0.
  if (Probe::exact_faults()) CHECK(audio.first_bad_block == 2);
  CHECK(worker.parks == 7);
  CHECK(worker.parks_in_region == 1);
  CHECK(worker.extra_parks == 1);
  CHECK(worker.wakes == 1);
  CHECK(worker.extra_wakes == 1);
  if (Probe::exact_faults()) CHECK(worker.first_bad_block == 1);
  if (Probe::counts_allocations()) CHECK(audio.allocations == 0);
  if (Probe::counts_allocations()) CHECK(worker.allocations == 0);
}

namespace {
using S = bdsm::sample_t;

// The ff chord of the top octave on sub-stepped keys (A6; BM_TopChordFF's chord with the
// selection table's K): five keys struck at block 0 and again at block 24 (restrikes of ringing
// strings), audited and unaudited blocks alternating.
struct ChordScene {
  static constexpr int kKeys = 5;
  static constexpr int kBlock = 128;
  bdsm::KeyChordSpec cs;
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::KeyChord<S>> chord;
  float out[kBlock] = {};
  bool ok = false;

  ChordScene() {
    cs.fs = 48000.0;
    cs.keys = kKeys;
    for (int k = 0; k < kKeys; ++k) {
      cs.key[k] = bdsm::default_piano_key(108 - k, cs.fs);
      cs.key[k].substeps = bdsm::substep_count(108 - k, cs.fs);
      if (cs.key[k].substeps < 2) cs.key[k].substeps = 0;
    }
    arena = std::make_unique<bdsm::HeapArena>(bdsm::KeyChord<S>::required_bytes(cs));
    chord = std::make_unique<bdsm::KeyChord<S>>();
    ok = chord->init(*arena, cs) == bdsm::Status::ok;
  }
  void block(int b) {
    if (b == 0 || b == 24)
      for (int k = 0; k < kKeys; ++k) chord->strike_velocity(k, 127.0);
    if (b % 2 == 0)
      chord->process<false>(out, kBlock);
    else
      chord->process<true>(out, kBlock);
  }
  [[nodiscard]] bool exercised() const {
    std::uint64_t runs = 0;
    for (int k = 0; k < kKeys; ++k)
      if (cs.key[k].substeps > 0) runs += chord->group(k).runs();
    return runs > 0;
  }
};

// The wired two-axis key (stand-in, 32 high-band elements, FDN, mics, audit), as T5's.
struct WiredScene {
  static constexpr int kBlock = 64;
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::BridgeKey<S>> key;
  bdsm::FdnDriveBuffer buf;
  std::vector<float> l, r, rad0, fdn1, vol;
  std::vector<double> bal, energy;
  bdsm::BridgeKeyTelemetry tel;
  bool ok = false;
  bool struck = true;

  WiredScene() : l(kBlock), r(kBlock), rad0(kBlock), fdn1(kBlock), vol(kBlock), bal(kBlock), energy(kBlock) {
    const bdsm::BridgeKeySpec spec = bdsm::default_bridge_key(60, 48000.0);
    arena = std::make_unique<bdsm::HeapArena>(bdsm::BridgeKey<S>::required_bytes(spec) +
                                              bdsm::FdnDriveBuffer::required_bytes(32, 64));
    key = std::make_unique<bdsm::BridgeKey<S>>();
    ok = key->init(*arena, spec) == bdsm::Status::ok && key->tail().ready() &&
         buf.init(*arena, 32, 64) == bdsm::Status::ok;
    tel.drive = &buf;
    tel.radiation[0] = rad0.data();
    tel.fdn[1] = fdn1.data();
    tel.volume = vol.data();
    tel.balance_error = bal.data();
    tel.fdn_energy = energy.data();
  }
  void block(int b) {
    if (b == 0) struck = key->strike_velocity(100.0);
    if (b == 20) struck = struck && key->strike_velocity(60.0);
    buf.rewind();
    if (b % 3 == 0)
      key->process<true>(l.data(), r.data(), kBlock, &tel);
    else
      key->process(l.data(), r.data(), kBlock, b % 2 == 0 ? &tel : nullptr);
  }
  [[nodiscard]] bool exercised() const { return struck && key->fdn_energy() > 0.0; }
};

struct SceneRun {
  ThreadCounts thread;
  long syscalls = -1;  // in regions: per thread (Linux) or over the windows (macOS)
  long faults = -1;
  long first_bad_block = -1;
  std::array<std::uint64_t, 4> call_blocks{};  // macOS: the windows with a call, by block
  std::array<std::uint64_t, 4> fault_blocks{};
  std::string text;
};

// One instance of the scene, built here (off the participant's thread, as prepare() is), run on
// participant 0 from its block one, each block's work in a region and, on macOS, a window.
template <class Scene>
SceneRun run_scene(Scene& scene, int blocks) {
  REQUIRE(scene.ok);
  Probe probe;
  require_measuring(probe);
  REQUIRE(probe.spawn(0, [&probe, &scene, blocks] {
    bdsm::DenormalGuard guard;
    for (int b = 0; b < blocks; ++b) {
      probe.begin_window();
      {
        Probe::Region region(b);
        scene.block(b);
      }
      probe.end_window(b);
    }
  }));
  probe.join_all();
  SceneRun run;
  run.thread = probe.counts(0);
  run.syscalls = region_syscalls(probe, 0);
  run.faults = region_faults(probe, 0);
  run.first_bad_block = first_bad_block(probe, 0);
  run.call_blocks = probe.window().call_blocks;
  run.fault_blocks = probe.window().fault_blocks;
  run.text = probe.describe(0);
  REQUIRE(run.thread.attached);
  CHECK(run.thread.regions == blocks);
  CHECK(scene.exercised());
  return run;
}

// The first instance in the process, then a fresh one: both from their block one.
template <class Scene>
void check_serial_step(const char* name, int blocks) {
  warm_probe();
  auto first_scene = std::make_unique<Scene>();
  const SceneRun first = run_scene(*first_scene, blocks);
  auto fresh_scene = std::make_unique<Scene>();
  SceneRun fresh = run_scene(*fresh_scene, blocks);
  // macOS counts system calls and faults task-wide (rt_probe.hpp), so another thread of the process
  // can land in a window, as on a busy CI runner: one call in one of 40 windows of a fresh instance
  // (PR #3), and on GitHub's Intel macOS runner one call in each of three fresh instances (PR #5
  // and #6, where the same code had passed). A call or fault on the audio path is the same code on
  // the same inputs, so it recurs in the same block of every fresh instance; another thread's lands
  // where its timing puts it. So there the check runs up to three fresh instances and judges calls
  // and faults only if some block had one in every instance. The first instance cannot be
  // repeated: on macOS its count is reported, and Linux's per-thread count judges it exactly.
  const auto any = [](const std::array<std::uint64_t, 4>& set) {
    return (set[0] | set[1] | set[2] | set[3]) != 0;
  };
  bool calls_recur = true;  // Linux: every count is the thread's own
  bool faults_recur = true;
  if (Probe::task_wide_counts()) {
    std::array<std::uint64_t, 4> calls = fresh.call_blocks;
    std::array<std::uint64_t, 4> faults = fresh.fault_blocks;
    for (int again = 0; again < 2 && (any(calls) || any(faults)); ++again) {
      auto scene = std::make_unique<Scene>();
      const SceneRun rerun = run_scene(*scene, blocks);
      for (std::size_t i = 0; i < calls.size(); ++i) {
        calls[i] &= rerun.call_blocks[i];
        faults[i] &= rerun.fault_blocks[i];
      }
    }
    calls_recur = any(calls);
    faults_recur = any(faults);
  }
  std::printf(
      "[P1.1a] %s, %d blocks from block one: the first instance in the process %ld system calls, %ld page "
      "faults (pages the process had not used: the step's code and tables; the first in block %ld, -1 for "
      "none); a fresh instance %ld system calls, %ld page faults (in a block of every fresh instance: calls "
      "%s, faults %s); allocations %ld and %ld, frees %ld and %ld, wakes and parks %ld and %ld\n",
      name, blocks, first.syscalls, first.faults, first.first_bad_block, fresh.syscalls, fresh.faults,
      calls_recur ? "yes" : "no", faults_recur ? "yes" : "no", first.thread.allocations,
      fresh.thread.allocations, first.thread.frees, fresh.thread.frees,
      first.thread.wakes + first.thread.parks, fresh.thread.wakes + fresh.thread.parks);
  for (const SceneRun* run : std::initializer_list<const SceneRun*>{&first, &fresh}) {
    INFO(run->text);
    if (Probe::counts_allocations()) CHECK(run->thread.allocations == 0);
    if (Probe::counts_allocations()) CHECK(run->thread.frees == 0);
    CHECK(run->thread.wakes == 0);
    CHECK(run->thread.parks == 0);
    const bool judged = !(run == &first && Probe::task_wide_counts());
    const bool recurs = run != &fresh || calls_recur;
    if (Probe::exact_syscalls() && judged && recurs && run->syscalls >= 0) CHECK(run->syscalls == 0);
  }
  INFO(fresh.text);
  if (Probe::exact_faults() && faults_recur && fresh.faults >= 0) CHECK(fresh.faults == 0);
}
}  // namespace

TEST_CASE("P1.1a today's serial step from block one: the ff chord on sub-stepped keys", "[rt][T5][P1.1a]") {
  check_serial_step<ChordScene>("ff chord, five top keys sub-stepped", 48);
}

TEST_CASE("P1.1a today's serial step from block one: the wired key", "[rt][T5][P1.1a]") {
  check_serial_step<WiredScene>("wired key (MIDI 60)", 40);
}
