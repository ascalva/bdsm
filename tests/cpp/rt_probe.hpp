#pragma once
// The per-sample region probe (ADR-0003 5.8 and 7.2; P1 step P1.1a). Per thread, nothing inside
// a per-sample region: no allocation or free, no system call, no page fault; per block id, at
// most one wake on the audio thread and at most one park on each worker, both outside the region.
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
//   wakes and parks     note_wake() and note_park(), the test-only shim a pool calls (P3) with the
//                       block id: per thread and per block id, on every platform.
//
// Participant 0 is the audio thread (one wake per block allowed, no park); participants 1 and up
// are workers (one park per block allowed, no wake). attach() also touches the thread's stack, as
// 5.8 has prepare() touch every worker stack. Every attached thread exits before its probe ends,
// on every platform (attach() says why). Read counts() and window() only after the threads have
// finished (join_all(), or the pool's own join). Under ThreadSanitizer the supervisor is off
// (TSan's runtime takes locks around its own system calls, which the instrumented supervisor can
// need too), and sanitizer runtimes map shadow memory on first use, so their page faults and
// TSan's system calls in a region are their own: exact_syscalls() and exact_faults() say which
// builds count only the code under test.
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
/// shares the total). The region counts below are the per-thread form of the same hook.
extern thread_local bool g_watch;
extern std::atomic<long> g_allocs;

inline constexpr int kMaxParticipants = 16;
namespace detail {
struct Record;
}
inline constexpr std::size_t kStackTouchBytes = 256 * 1024;

/// One participant's counts inside its regions (a snapshot).
struct ThreadCounts {
  bool attached = false;
  int attach_errno = 0;  ///< why attach() refused the thread (attach() lists them), else 0
  long regions = 0;
  long allocations = 0;
  long frees = 0;
  long syscalls = -1;  ///< per thread where measured (Linux with the supervisor), else -1
  long syscalls_outside = -1;
  long first_syscall_nr = -1;  ///< the first system call's number inside a region (Linux)
  long faults = -1;            ///< per thread where measured (Linux), else -1
  long wakes = 0, parks = 0;
  long wakes_in_region = 0, parks_in_region = 0;
  long extra_wakes = 0, extra_parks = 0;  ///< beyond the role's one per block id
  long first_bad_block = -1;              ///< the first block id with any of the above
  /// Nothing counted inside a region and nothing over the shim's limits.
  [[nodiscard]] bool clean() const noexcept {
    return allocations == 0 && frees == 0 && syscalls <= 0 && faults <= 0 && wakes_in_region == 0 &&
           parks_in_region == 0 && extra_wakes == 0 && extra_parks == 0;
  }
};

/// The task-wide counts over the windows (macOS), less each window's calibrated baseline.
struct WindowCounts {
  bool measured = false;  ///< macOS only
  long windows = 0;
  long syscalls = 0;
  long faults = 0;
  long first_bad_block = -1;
  long baseline_syscalls = 0;  ///< the reads' own trap: one mach call on macOS 27
  long baseline_faults = 0;
  /// The blocks whose window had a system call (call_blocks) or a fault (fault_blocks) beyond the
  /// baseline: bit b % 64 of word b / 64, for blocks 0 to 255. Task-wide counts can take another
  /// thread's call in any window; a call on the measured path recurs in the same block of every
  /// instance of the same scene, so a test compares these sets across instances.
  std::array<std::uint64_t, 4> call_blocks{};
  std::array<std::uint64_t, 4> fault_blocks{};
};

class Probe {
 public:
  struct Options {
    bool seccomp = true;  ///< Linux: the recording supervisor (forced off under TSan)
  };
  Probe() : Probe(Options{}) {}
  explicit Probe(Options options);
  ~Probe();  // joins spawned threads, checks that every attached thread exited, stops the supervisor
  Probe(const Probe&) = delete;
  Probe& operator=(const Probe&) = delete;

  /// On the participant's own thread, before its first region: registers the calling thread as
  /// participant `id`, touches `stack_bytes` of its stack and, on Linux with the supervisor,
  /// installs the thread's filter. False, and nothing counted, for an id out of range or taken;
  /// also false, with counts(id).attach_errno, on the main thread (EPERM: it cannot exit before
  /// the probe ends), on a thread that attached before (EBUSY) and for a Linux filter refused.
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
  void join_all();

  /// The per-sample region of block `block` (>= 0) on the calling, attached thread; on another
  /// thread, or inside a region already open, it does nothing.
  class Region {
   public:
    explicit Region(long block) noexcept;
    ~Region();
    Region(const Region&) = delete;
    Region& operator=(const Region&) = delete;

   private:
    detail::Record* rec_;
    [[maybe_unused]] long block_;        // Linux: the block a fault is filed against
    [[maybe_unused]] long faults0_ = 0;  // Linux: the thread's faults when the region opened
  };

  /// macOS: task counters over a window in which no worker can park; one thread opens and
  /// closes it (elsewhere both do nothing).
  void begin_window() noexcept;
  void end_window(long block) noexcept;

  /// The shim (5.8): the calling thread's wake or park for block `block`.
  static void note_wake(long block) noexcept;
  static void note_park(long block) noexcept;

  [[nodiscard]] ThreadCounts counts(int id) const;
  [[nodiscard]] WindowCounts window() const;
  [[nodiscard]] bool supervisor_running() const noexcept;
  [[nodiscard]] std::string describe(int id) const;

  /// System calls are measured per thread (Linux with the supervisor) or per window (macOS).
  [[nodiscard]] bool measures_syscalls() const noexcept;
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

  struct State;

 private:
  bool attach_reserved(int id, std::size_t stack_bytes);
  std::unique_ptr<State> s_;
  std::vector<std::thread> threads_;
};

}  // namespace bdsmtest::rt
