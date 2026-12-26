#pragma once
// -- Tests / Region probe: what a thread asks of the system while it computes samples -----------------------
// OBJECT:    Probe, the check of the audio path's rules on running threads. It counts, for each thread that
//            takes part and inside its regions (the parts of the blocks in which it computes samples), the
//            allocations, frees, system calls and page faults; and per block, the wakes and parks of a thread
//            pool. With it, the allocation watch of T5, the test that the audio path never allocates
//            (g_watch, g_allocs): both are fed by one replaced operator new.
// INVARIANT: every count is one thread's own, and the lowest block at fault is kept with it, except macOS's
//            system calls and page faults, which are the whole process's over a window; a count that this
//            build cannot make is marked so (-1, measured = false, or counts_allocations() false); every
//            attached thread has exited before its probe is gone.
// ENFORCED:  test: test_rt_probe.cpp, where each kind of count is tripped on purpose (a sched_yield, a first
//            touch of a page, a worker's allocation, a second wake or park) and must be found on the thread,
//            and in the block, that did it, while empty regions count nothing; at run time, ~Probe, which
//            aborts if an attached thread has not exited ("a thread that outlives its probe aborts ~Probe on
//            every platform").
// SEE:       ADR-0003 5.8 (the rules) and 7.2 (how they are checked); rt_probe.cpp (the implementation);
//            test_pool.hpp and realtime_pool_fixture.hpp (pools whose workers attach here);
//            test_rt_probe.cpp's check_serial_step (how a test judges macOS's counts).
//
// The rules. The audio thread and its workers must finish a block before its deadline, so nothing in their
// per-sample code may wait for the operating system. Per thread, nothing inside a per-sample region: no
// allocation or free, no system call, no page fault (the first touch of a page enters the kernel too). Per
// block id, at most one wake on the audio thread (it wakes the workers that sleep between blocks) and at most
// one park on each worker (it goes to sleep), both outside the region. A thread that breaks a rule usually
// still computes the right samples, so no comparison of results shows it. The probe does.
//
// How each is seen:
//   allocations, frees  every platform, per thread: T5's replaceable operator new and delete
//                       (rt_probe.cpp, the only definitions in a test binary that links the probe)
//                       count on the calling thread while it is inside a region.
//   system calls        Linux: attach() installs a seccomp filter on the thread that hands each of
//                       its system calls to a recording supervisor thread, which notes it against
//                       the thread's region and block id and lets it run
//                       (SECCOMP_USER_NOTIF_FLAG_CONTINUE): per thread. macOS: the task's event
//                       counters (syscalls_unix + syscalls_mach) over a window in which no worker
//                       can park, less the reads' own trap (calibrated): per window, task-wide.
//   page faults         Linux: getrusage(RUSAGE_THREAD), minor plus major, over each region: per
//                       thread. macOS: task_events_info.faults over the same windows.
//   wakes and parks     note_wake() and note_park(), the test-only shim a pool calls with the
//                       block id: per thread and per block id, on every platform.
//
// Participant 0 is the audio thread (one wake per block allowed, no park); participants 1 and up are workers
// (one park per block allowed, no wake).
//
// A run, in order:
//   the test       makes the Probe: Linux starts the supervisor, macOS calibrates the windows
//   each thread    attach(id), once: registered, its stack touched as 5.8 has prepare() touch every worker
//                  stack, and on Linux its filter installed
//   each thread    per block, a Region around the per-sample work; the pool notes its wakes and parks outside
//   one thread     macOS: begin_window() and end_window(block) around the same work
//   the owner      ends the threads and joins them (join_all(), or the pool's own join)
//   the test       reads counts(id) and window(), only now: the counts are plain numbers that each thread
//                  wrote for itself, and the join is what makes them readable
//   the test       ends the Probe: every attached thread has exited by then, on every platform (attach() says
//                  why)
//
// Judging macOS's counts. They are the whole process's, so another thread's system call can land in any
// window. A call that the measured code makes comes from the same code on the same inputs, so it is there
// again in the same block of every fresh instance of the scene; another thread's lands where its timing puts
// it. So the tests keep the set of blocks with a call (WindowCounts::call_blocks), run up to three fresh
// instances, and judge a call only if some block had one in all of them.
//
// Sanitizer builds. Under ThreadSanitizer the supervisor is off (its runtime takes locks around its own
// system calls, which the instrumented supervisor can need too). Sanitizer runtimes map shadow memory on
// first use, so their page faults, and ThreadSanitizer's system calls, in a region are their own:
// exact_syscalls() and exact_faults() say which builds count only the code under test.
//
// Linux's own page faults. The kernel moves pages of memory from place to place to make room for large ones,
// and takes pages back when memory runs short. The next use of such a page faults, in whatever thread that
// is, though the thread did nothing wrong. On 26 December 2026 BDSM Piano's blocks were run again and again
// on GitHub's machine, and the kernel's books read before and after each instance. Of the 110 instances in
// which it had moved nothing none had a fault. Of 124 in which it had, with the page cache full, 9 had some;
// and of 48 with the kernel told to compact its memory all the time, 27. So a test that finds a fault asks
// pages_moved() whether it may have been the kernel's, and looks at another instance if so
// (realtime_pool_fixture.hpp's run_rt_instances).
//
// The tests' names carry the label P1.1a, the step of ADR-0003's plan that built the probe.
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace bdsmtest::rt {

/// T5's watch: a thread that sets g_watch counts its allocations into g_allocs (every thread
/// shares the total; frees are not counted there). The region counts below are the per-thread form of the
/// same hook. A test that wants no probe sets g_watch around the code under test and checks that g_allocs
/// has not moved (it never moves where counts_allocations() is false).
extern thread_local bool g_watch;
extern std::atomic<long> g_allocs;  ///< allocations made by watching threads, since the test last cleared it

inline constexpr int kMaxParticipants = 16;  ///< the participants one probe can record: ids 0 to 15
namespace detail {
/// One participant's counts and the state of its thread, as rt_probe.cpp keeps them.
struct Record;
}  // namespace detail
/// The stack that attach() touches unless told otherwise [bytes]: 256 KiB.
inline constexpr std::size_t kStackTouchBytes = 256 * 1024;

// ===========================================================================================================
// What is read after the threads have finished
// ===========================================================================================================

/// One participant's counts inside its regions (a snapshot).
struct ThreadCounts {
  bool attached = false;       ///< a thread attached as this participant
  int attach_errno = 0;        ///< why attach() refused the thread (attach() lists them), else 0
  long regions = 0;            ///< regions opened (one inside another counts once)
  long allocations = 0;        ///< operator new calls in regions
  long frees = 0;              ///< operator delete calls in regions, of a pointer that is not null
  long syscalls = -1;          ///< per thread where measured (Linux with the supervisor), else -1
  long syscalls_outside = -1;  ///< the same thread's system calls outside its regions, else -1
  long first_syscall_nr = -1;  ///< the first system call's number inside a region (Linux)
  long faults = -1;            ///< per thread where measured (Linux), else -1
  /// The pool's wakes and parks that this thread noted.
  long wakes = 0, parks = 0;
  /// Of them, those noted with its region open: none is allowed.
  long wakes_in_region = 0, parks_in_region = 0;
  long extra_wakes = 0, extra_parks = 0;  ///< beyond the role's limits per block id (note_wake())
  long first_bad_block = -1;              ///< the lowest block id with any of the above against the rules
  /// Nothing counted inside a region and nothing over the shim's limits. A count that was not made (-1)
  /// passes: a test that needs it asks measures_syscalls() and measures_faults() first.
  [[nodiscard]] bool clean() const noexcept {
    return allocations == 0 && frees == 0 && syscalls <= 0 && faults <= 0 && wakes_in_region == 0 &&
           parks_in_region == 0 && extra_wakes == 0 && extra_parks == 0;
  }
};

/// How many pages of memory Linux has moved or taken back since it started, by its own books (/proc/vmstat):
/// the overview says why a test wants to know. 0 on a system that keeps no such books. It reads a file, so
/// not in a region.
[[nodiscard]] std::uint64_t pages_moved();

/// The task-wide counts over the windows (macOS), less each window's calibrated baseline.
struct WindowCounts {
  bool measured = false;       ///< macOS only
  long windows = 0;            ///< windows closed
  long syscalls = 0;           ///< system calls in them, the whole process's
  long faults = 0;             ///< page faults in them, the whole process's
  long first_bad_block = -1;   ///< the block of the first window that had either
  long baseline_syscalls = 0;  ///< the reads' own trap: one mach call on macOS 27
  long baseline_faults = 0;    ///< the reads' own page faults
  /// The blocks whose window had a system call (call_blocks) or a fault (fault_blocks) beyond the
  /// baseline: bit b % 64 of word b / 64, for blocks 0 to 255. Task-wide counts can take another
  /// thread's call in any window; a call on the measured path recurs in the same block of every
  /// instance of the same scene, so a test compares these sets across instances.
  std::array<std::uint64_t, 4> call_blocks{};
  std::array<std::uint64_t, 4> fault_blocks{};  ///< the same set for page faults
};

// ===========================================================================================================
// The probe
// ===========================================================================================================

/// One measured run: the records of up to kMaxParticipants threads, the Linux supervisor that takes their
/// system calls, and macOS's windows. The test owns it and declares it before the pool whose workers attach.
/// Each participant calls attach(), detach(), Region and the shim on its own thread, and one thread
/// (participant 0's in the tests) opens and closes the windows; everything else is the owner's.
class Probe {
 public:
  /// What a probe measures with.
  struct Options {
    bool seccomp = true;  ///< Linux: the recording supervisor (forced off under TSan)
  };
  /// A probe with the default options.
  Probe() : Probe(Options{}) {}
  /// Starts measuring: on Linux the supervisor's thread, if the kernel offers its interface (without it
  /// system calls are not counted: supervisor_running()); on macOS the windows' baseline, the least that
  /// eight empty windows counted.
  explicit Probe(Options options);
  /// Joins spawned threads, checks that every attached thread exited (it names those that have not and
  /// aborts), stops the supervisor.
  ~Probe();
  Probe(const Probe&) = delete;
  Probe& operator=(const Probe&) = delete;

  // -- The threads: attaching, detaching, joining -----------------------------------------------------------

  /// On the participant's own thread, before its first region: registers the calling thread as
  /// participant `id`, touches `stack_bytes` of its stack and, on Linux with the supervisor,
  /// installs the thread's filter. False, and nothing counted, for an id out of range or taken;
  /// also false, with counts(id).attach_errno, on the main thread (EPERM: it cannot exit before
  /// the probe ends), on a thread that attached before (EBUSY) and for a Linux filter refused.
  /// These last three use the id up: it stays taken.
  ///
  /// Every attached thread exits before its probe ends (its owner joins it first): ~Probe names
  /// each participant whose thread has not and aborts, on every platform. Detaching is not
  /// enough: on Linux the filter stays on the thread until it exits, and once the probe is gone
  /// nothing answers it, so every system call the thread makes fails with ENOSYS, exit included
  /// (glibc retries exit forever: the thread can never be joined). Hence a thread attaches once
  /// in its life, to one probe (Linux refuses a second filter with a listener: EBUSY). And on
  /// Linux a thread that an attached thread creates inherits the filter: its system calls come to
  /// this probe (counted under no participant), it cannot attach (EBUSY), and it too exits before
  /// the probe ends (~Probe aborts if a filter is still in use 5 s after it stops the
  /// supervisor). So a pool whose workers attach is declared after its probe, and is joined
  /// before the probe ends.
  bool attach(int id, std::size_t stack_bytes = kStackTouchBytes);
  /// The calling thread stops counting. It stays under attach()'s rules: it exits before the
  /// probe ends (on Linux its filter stays until then).
  static void detach() noexcept;
  /// Runs fn on a new thread attached as participant `id`, detached when fn returns and joined by
  /// join_all() or ~Probe (fn is skipped if the attach fails: counts(id).attached says). False,
  /// and no thread, for an id out of range or taken, or on a thread that has attached (on Linux
  /// the new thread would inherit its filter). Call it, and join_all(), on the owner's thread.
  bool spawn(int id, std::function<void()> fn);
  /// Waits for every thread that spawn() made. Their counts may be read after it.
  void join_all();

  // -- While the threads run: regions, windows, wakes and parks ---------------------------------------------

  /// The per-sample region of block `block` (>= 0) on the calling, attached thread; on another
  /// thread, or inside a region already open, it does nothing. Open from its construction to its
  /// destruction. On Linux each end reads the thread's fault count, a system call made outside the region.
  class Region {
   public:
    /// Opens the region: from here on the thread's allocations, system calls and faults count.
    explicit Region(long block) noexcept;
    /// Closes it, and files its page faults (Linux) against its block.
    ~Region();
    Region(const Region&) = delete;
    Region& operator=(const Region&) = delete;

   private:
    detail::Record* rec_;                ///< the thread's record, or null for a region that does nothing
    [[maybe_unused]] long block_;        ///< Linux: the block a fault is filed against
    [[maybe_unused]] long faults0_ = 0;  ///< Linux: the thread's faults when the region opened
  };

  /// macOS: task counters over a window in which no worker can park; one thread opens and
  /// closes it (elsewhere both do nothing).
  void begin_window() noexcept;
  /// Closes the window and files what it counted, less the baseline, against block `block`.
  void end_window(long block) noexcept;

  /// The shim (5.8): the calling thread's wake or park for block `block`. Participant 0 may wake once per
  /// block id and never park; a worker may park once per block id and never wake. What goes beyond that is
  /// counted as extra, and one noted with the region open as in the region. On a thread that is not attached
  /// both do nothing.
  static void note_wake(long block) noexcept;
  static void note_park(long block) noexcept;

  // -- After the threads have finished: the counts ----------------------------------------------------------

  /// Participant `id`'s counts; the defaults for an id out of range. For one never used, `attached` is false
  /// and every count that this build makes is 0.
  [[nodiscard]] ThreadCounts counts(int id) const;
  /// The windows' counts (macOS; elsewhere measured is false).
  [[nodiscard]] WindowCounts window() const;
  /// Linux: the recording supervisor runs, so system calls are counted per thread.
  [[nodiscard]] bool supervisor_running() const noexcept;
  /// Participant `id`'s counts and the windows' as one line of text, for a test's message.
  [[nodiscard]] std::string describe(int id) const;

  // -- What this build and system can count -----------------------------------------------------------------

  /// System calls are measured per thread (Linux with the supervisor) or per window (macOS).
  [[nodiscard]] bool measures_syscalls() const noexcept;
  /// Page faults are measured per thread (Linux) or per window (macOS).
  [[nodiscard]] bool measures_faults() const noexcept;
  /// The build counts only the code under test: no TSan runtime making its own system calls on
  /// the thread, no ASan or TSan runtime touching shadow memory for the first time in a region.
  static bool exact_syscalls() noexcept;
  static bool exact_faults() noexcept;
  /// True where system calls and faults are counted task-wide over windows (macOS), so another
  /// thread of the process can land in a window; false where they are counted per thread (Linux).
  static bool task_wide_counts() noexcept;
  /// False where T5's allocation hook cannot be linked (TSan's static runtime on Linux): there the
  /// allocation and free counts stay zero and are not judged.
  static bool counts_allocations() noexcept;

  /// The probe's own data (rt_probe.cpp): the records, the supervisor, the windows. Public only so that the
  /// supervisor's functions there can take it.
  struct State;

 private:
  /// attach()'s work, on the participant's thread, once its id is reserved: refuses the main thread and a
  /// second attach, touches the stack, installs the filter (Linux), and starts the thread's counts.
  bool attach_reserved(int id, std::size_t stack_bytes);
  std::unique_ptr<State> s_;          ///< the probe's data
  std::vector<std::thread> threads_;  ///< spawn()'s threads, until join_all()
};

}  // namespace bdsmtest::rt
