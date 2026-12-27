// -- Tests / Region probe, the implementation: each system's counters ---------------------------------------
// OBJECT:    what rt_probe.hpp declares: on macOS the task's counts of calls and faults, read before and
//            after a window; on Linux a filter that hands every system call of an attached thread to a
//            supervisor thread, and the thread's own count of faults; and the binary's one replaced operator
//            new and delete, which count allocations for T5 and for the probe.
// INVARIANT: Linux's supervisor makes only raw system calls (syscall()), which no sanitizer runtime in the CI
//            jobs that run it intercepts with a lock, and it neither allocates nor locks while a filtered
//            thread waits on it: else the thread and its judge would wait for each other.
// ENFORCED:  test: test_rt_probe.cpp (every kind of count, tripped on purpose).
// SEE:       rt_probe.hpp, which says what is counted, how, and what each count is worth.
#include "rt_probe.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <string>

#include "bdsm/config.hpp"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <pthread.h>  // pthread_main_np
#endif
#if defined(__linux__)
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

#if defined(__SANITIZE_ADDRESS__)
#define BDSM_PROBE_ASAN 1
#endif
#if defined(__SANITIZE_THREAD__)
#define BDSM_PROBE_TSAN 1
#endif
#if defined(__has_feature)
#if __has_feature(address_sanitizer) && !defined(BDSM_PROBE_ASAN)
#define BDSM_PROBE_ASAN 1
#endif
#if __has_feature(thread_sanitizer) && !defined(BDSM_PROBE_TSAN)
#define BDSM_PROBE_TSAN 1
#endif
// Linux links TSan's runtime statically, with its own operator new and delete in the same object
// as symbols it needs, so a replacement there is a duplicate definition: no hook, no allocation count.
#if defined(BDSM_PROBE_TSAN) && defined(__linux__)
#define BDSM_PROBE_NO_ALLOC_HOOK 1
#endif
#endif

namespace bdsmtest::rt {

thread_local bool g_watch = false;
std::atomic<long> g_allocs{0};

namespace detail {
struct Record {
  std::atomic<bool> used{false};   // reserved by attach() or spawn()
  std::atomic<bool> live{false};   // attached and not yet detached
  std::atomic<bool> alive{false};  // attached, and its thread has not exited (ExitMark clears it)
  int id = -1;
  bool attached = false;
  int attach_errno = 0;
  // The owner's block id while it is inside a region, else -1 (the supervisor reads it).
  std::atomic<long> region_block{-1};
  // Written by the owner only, read after it finished.
  long regions = 0, allocations = 0, frees = 0, faults = 0;
  long wakes = 0, parks = 0, wakes_in_region = 0, parks_in_region = 0, extra_wakes = 0, extra_parks = 0;
  long wake_block = LONG_MIN, wakes_this_block = 0, park_block = LONG_MIN, parks_this_block = 0;
  long first_bad_block = -1;
  // Linux: the thread id and its filter's listener, and the supervisor's counts.
  std::atomic<long> tid{0};
  std::atomic<int> listener{-1};
  std::atomic<long> syscalls{0}, syscalls_outside{0}, first_syscall_nr{-1}, first_syscall_block{-1};

  void bad(long block) noexcept {
    if (first_bad_block < 0 || block < first_bad_block) first_bad_block = block;
  }
};
}  // namespace detail

namespace {
thread_local detail::Record* t_self = nullptr;
// Set at a thread's first attach: a thread attaches once in its life (rt_probe.hpp).
thread_local bool t_attached_before = false;

// Marks the participant's thread as exited: thread_local destructors run as the thread ends,
// before a join of it returns. After it the thread never touches its record again (its later
// operator new and delete calls, in other thread_local destructors, find no t_self).
struct ExitMark {
  detail::Record* rec = nullptr;
  ExitMark() = default;
  ExitMark(const ExitMark&) = delete;
  ExitMark& operator=(const ExitMark&) = delete;
  ~ExitMark() {
    if (rec == nullptr) return;
    t_self = nullptr;
    rec->live.store(false, std::memory_order_release);
    rec->alive.store(false, std::memory_order_release);
  }
};
thread_local ExitMark t_exit_mark;

bool on_main_thread() noexcept {
#if defined(__APPLE__)
  return pthread_main_np() != 0;
#elif defined(__linux__)
  return syscall(SYS_gettid) == static_cast<long>(getpid());
#else
  return false;
#endif
}

[[maybe_unused]] void count_new() noexcept {
  if (g_watch) g_allocs.fetch_add(1, std::memory_order_relaxed);
  if (detail::Record* r = t_self) {
    const long block = r->region_block.load(std::memory_order_relaxed);
    if (block >= 0) {
      ++r->allocations;
      r->bad(block);
    }
  }
}

[[maybe_unused]] void count_delete(const void* p) noexcept {
  if (p == nullptr) return;
  if (detail::Record* r = t_self) {
    const long block = r->region_block.load(std::memory_order_relaxed);
    if (block >= 0) {
      ++r->frees;
      r->bad(block);
    }
  }
}

// RealtimeSanitizer creates a thread's context (its internal allocator) at the thread's first
// nonblocking call: here, before the first region, not inside it.
BDSM_NOINLINE void enter_nonblocking_once() noexcept BDSM_NONBLOCKING {}

// 5.8: the stack a region will use is touched before the first region, as prepare() touches
// every worker stack.
[[gnu::noinline]] void touch_stack(std::size_t bytes) noexcept {
  if (bytes == 0) return;
  auto* p = static_cast<volatile unsigned char*>(__builtin_alloca(bytes));
  for (std::size_t i = 0; i < bytes; i += 4096) p[i] = 0;
  p[bytes - 1] = 0;
}

#if defined(__APPLE__)
struct TaskEvents {
  std::uint32_t syscalls = 0;
  std::uint32_t faults = 0;
  bool ok = false;
};
TaskEvents task_events() noexcept {
  task_events_info_data_t e{};
  mach_msg_type_number_t n = TASK_EVENTS_INFO_COUNT;
  TaskEvents t;
  if (task_info(mach_task_self(), TASK_EVENTS_INFO, reinterpret_cast<task_info_t>(&e), &n) != KERN_SUCCESS)
    return t;
  t.syscalls = static_cast<std::uint32_t>(e.syscalls_unix) + static_cast<std::uint32_t>(e.syscalls_mach);
  t.faults = static_cast<std::uint32_t>(e.faults);
  t.ok = true;
  return t;
}
#endif

#if defined(__linux__)
long thread_faults() noexcept {
  rusage ru{};
  if (getrusage(RUSAGE_THREAD, &ru) != 0) return 0;
  return ru.ru_minflt + ru.ru_majflt;
}

// Every system call of the calling thread goes to the listener returned (or -errno).
int install_filter() noexcept {
  if (prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) != 0) return -errno;
  sock_filter code[] = {BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_USER_NOTIF)};
  sock_fprog prog{};
  prog.len = 1;
  prog.filter = code;
  const long fd = syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_NEW_LISTENER, &prog);
  return fd >= 0 ? static_cast<int>(fd) : -errno;
}
#endif
}  // namespace

struct Probe::State {
  Options opt;
  detail::Record rec[kMaxParticipants];
  std::atomic<bool> stop{false};
  std::thread supervisor;
  bool supervising = false;
  std::atomic<long> unknown_syscalls{0};  // from a thread no record names
  std::vector<std::uint64_t> req, resp;   // the kernel's notification buffers, sized at start
#if defined(__APPLE__)
  TaskEvents w0;
#endif
  WindowCounts win;
};

namespace {
#if defined(__linux__)
void note_syscall(Probe::State& s, long tid, int nr) noexcept {
  for (detail::Record& r : s.rec) {
    if (r.tid.load(std::memory_order_acquire) != tid) continue;
    const long block = r.region_block.load(std::memory_order_seq_cst);
    if (block < 0) {
      r.syscalls_outside.fetch_add(1, std::memory_order_relaxed);
    } else if (r.syscalls.fetch_add(1, std::memory_order_relaxed) == 0) {
      r.first_syscall_nr.store(nr, std::memory_order_relaxed);
      r.first_syscall_block.store(block, std::memory_order_relaxed);
    }
    return;
  }
  s.unknown_syscalls.fetch_add(1, std::memory_order_relaxed);
}

void serve(Probe::State& s, int fd) noexcept {
  void* req_mem = s.req.data();
  std::memset(req_mem, 0, s.req.size() * sizeof(std::uint64_t));
  auto* req = static_cast<seccomp_notif*>(req_mem);
  if (syscall(SYS_ioctl, fd, SECCOMP_IOCTL_NOTIF_RECV, req) != 0) return;  // the caller went away
  note_syscall(s, static_cast<long>(req->pid), req->data.nr);
  void* resp_mem = s.resp.data();
  std::memset(resp_mem, 0, s.resp.size() * sizeof(std::uint64_t));
  auto* resp = static_cast<seccomp_notif_resp*>(resp_mem);
  resp->id = req->id;
  resp->flags = static_cast<std::uint32_t>(SECCOMP_USER_NOTIF_FLAG_CONTINUE);
  syscall(SYS_ioctl, fd, SECCOMP_IOCTL_NOTIF_SEND, resp);  // ENOENT if the caller went away
}

// Serves every attached thread's listener until stop() and every listener has hung up (the kernel
// releases a filter when the last thread using it exits), or until 5 s after stop(). ~Probe
// aborts if a listener is still open then: a thread still filtered (one a participant created)
// would get ENOSYS from every system call once the listener closed, exit included, and spin
// forever in glibc's exit loop.
void supervise(Probe::State& s) noexcept {
  using Clock = std::chrono::steady_clock;
  Clock::time_point give_up{};
  bool stopping = false;
  for (;;) {
    pollfd fds[kMaxParticipants] = {};
    int who[kMaxParticipants] = {};
    nfds_t n = 0;
    for (int i = 0; i < kMaxParticipants; ++i) {
      const int fd = s.rec[i].listener.load(std::memory_order_acquire);
      if (fd < 0) continue;
      fds[n].fd = fd;
      fds[n].events = POLLIN;
      fds[n].revents = 0;
      who[n] = i;
      ++n;
    }
    if (s.stop.load(std::memory_order_acquire)) {
      if (n == 0) return;
      if (!stopping) {
        stopping = true;
        give_up = Clock::now() + std::chrono::seconds(5);
      } else if (Clock::now() > give_up) {
        return;
      }
    }
    timespec wait{};
    wait.tv_nsec = 2'000'000;  // a new listener or stop() is seen within 2 ms
    if (syscall(SYS_ppoll, fds, n, &wait, nullptr, std::size_t{0}) <= 0) continue;
    for (nfds_t k = 0; k < n; ++k) {
      if ((fds[k].revents & POLLIN) != 0) {
        serve(s, fds[k].fd);
      } else if ((fds[k].revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
        s.rec[who[k]].listener.store(-1, std::memory_order_release);
        syscall(SYS_close, fds[k].fd);
      }
    }
  }
}
#endif
}  // namespace

Probe::Probe(Options options) : s_(std::make_unique<State>()) {
  s_->opt = options;
#if defined(BDSM_PROBE_TSAN)
  s_->opt.seccomp = false;
#endif
#if defined(__linux__)
  seccomp_notif_sizes sizes{};
  if (s_->opt.seccomp && syscall(SYS_seccomp, SECCOMP_GET_NOTIF_SIZES, 0L, &sizes) == 0) {
    const std::size_t req = std::max<std::size_t>(sizes.seccomp_notif, sizeof(seccomp_notif));
    const std::size_t resp = std::max<std::size_t>(sizes.seccomp_notif_resp, sizeof(seccomp_notif_resp));
    s_->req.assign((req + 7) / 8, 0);
    s_->resp.assign((resp + 7) / 8, 0);
    s_->supervising = true;
    s_->supervisor = std::thread([st = s_.get()] { supervise(*st); });
  }
#endif
#if defined(__APPLE__)
  // The baseline: what an empty window counts (the second read's own trap).
  long sys = LONG_MAX, faults = LONG_MAX;
  for (int i = 0; i < 8; ++i) {
    const TaskEvents a = task_events();
    const TaskEvents b = task_events();
    if (!a.ok || !b.ok) break;
    sys = std::min(sys, static_cast<long>(b.syscalls - a.syscalls));
    faults = std::min(faults, static_cast<long>(b.faults - a.faults));
  }
  if (sys != LONG_MAX) {
    s_->win.measured = true;
    s_->win.baseline_syscalls = sys;
    s_->win.baseline_faults = faults;
  }
#endif
}

Probe::~Probe() {
  join_all();
  // rt_probe.hpp: every attached thread has exited by now. On Linux one that has not would fail
  // every system call once the supervisor stops, exit included, and could never be joined; on
  // every platform its hook could write into the freed records. Each is named, then the probe
  // aborts: every platform fails where Linux would hang.
  bool not_exited = false;
  for (const detail::Record& r : s_->rec) {
    if (!r.alive.load(std::memory_order_acquire)) continue;
    std::fprintf(stderr,
                 "rt_probe: participant %d's thread has not exited when its probe ends (%s); an "
                 "attached thread exits, joined by its owner, before its probe ends (rt_probe.hpp)\n",
                 r.id, r.live.load(std::memory_order_acquire) ? "still attached" : "detached");
    not_exited = true;
  }
  if (not_exited) std::abort();
  s_->stop.store(true, std::memory_order_release);
  if (s_->supervisor.joinable()) s_->supervisor.join();
#if defined(__linux__)
  // The participants have exited, so a filter still in use 5 s after stop() is held by a thread
  // or process one of them created: closing its listener would leave that thread failing every
  // system call, exit included.
  bool in_use = false;
  for (const detail::Record& r : s_->rec) {
    if (r.listener.load(std::memory_order_acquire) < 0) continue;
    std::fprintf(stderr,
                 "rt_probe: participant %d's filter is still in use 5 s after its probe stopped: a "
                 "thread or process it created has not exited (rt_probe.hpp)\n",
                 r.id);
    in_use = true;
  }
  if (in_use) std::abort();
#endif
}

bool Probe::attach(int id, std::size_t stack_bytes) {
  if (id < 0 || id >= kMaxParticipants) return false;
  if (s_->rec[id].used.exchange(true)) return false;  // one thread per participant
  return attach_reserved(id, stack_bytes);
}

bool Probe::attach_reserved(int id, std::size_t stack_bytes) {
  detail::Record& r = s_->rec[id];
  r.id = id;
  // rt_probe.hpp's rules, refused alike on every platform: never the main thread, which cannot
  // exit before the probe ends, and once in a thread's life (on Linux a thread keeps its filter
  // until it exits, and a second filter with a listener is refused).
  if (on_main_thread()) {
    r.attach_errno = EPERM;
    return false;
  }
  if (t_attached_before) {
    r.attach_errno = EBUSY;
    return false;
  }
  touch_stack(stack_bytes);
  enter_nonblocking_once();
#if defined(__linux__)
  r.tid.store(syscall(SYS_gettid), std::memory_order_release);
  if (s_->supervising) {
    const int fd = install_filter();
    if (fd < 0) {
      r.attach_errno = -fd;  // EBUSY on a thread an attached thread created: it has the filter
      return false;
    }
    r.listener.store(fd, std::memory_order_release);
  }
#endif
  r.attached = true;
  r.live.store(true, std::memory_order_release);
  r.alive.store(true, std::memory_order_release);
  t_attached_before = true;
  t_self = &r;
  t_exit_mark.rec = &r;  // its destructor clears `alive` when this thread exits
  return true;
}

void Probe::detach() noexcept {
  if (t_self != nullptr) t_self->live.store(false, std::memory_order_release);
  t_self = nullptr;
}

bool Probe::spawn(int id, std::function<void()> fn) {
  // From a thread that has attached the new thread would inherit its Linux filter: refused on
  // every platform, before anything is reserved.
  if (t_attached_before) return false;
  if (id < 0 || id >= kMaxParticipants || s_->rec[id].used.exchange(true)) return false;
  threads_.emplace_back([this, id, f = std::move(fn)] {
    if (attach_reserved(id, kStackTouchBytes)) f();
    detach();
  });
  return true;
}

void Probe::join_all() {
  for (std::thread& t : threads_) t.join();
  threads_.clear();
}

Probe::Region::Region(long block) noexcept : rec_(t_self), block_(block) {
  if (rec_ == nullptr) return;
  if (block < 0 || rec_->region_block.load(std::memory_order_relaxed) >= 0) {
    rec_ = nullptr;  // a nested region is part of the one around it; block ids are >= 0
    return;
  }
#if defined(__linux__)
  faults0_ = thread_faults();  // before the region opens, so the supervisor files it outside
#endif
  ++rec_->regions;
  rec_->region_block.store(block, std::memory_order_seq_cst);
}

Probe::Region::~Region() {
  if (rec_ == nullptr) return;
  rec_->region_block.store(-1, std::memory_order_seq_cst);
#if defined(__linux__)
  const long f = thread_faults() - faults0_;
  if (f > 0) {
    rec_->faults += f;
    rec_->bad(block_);
  }
#endif
}

void Probe::begin_window() noexcept {
#if defined(__APPLE__)
  s_->w0 = task_events();
#endif
}

void Probe::end_window([[maybe_unused]] long block) noexcept {
#if defined(__APPLE__)
  const TaskEvents b = task_events();
  WindowCounts& w = s_->win;
  if (!w.measured || !s_->w0.ok || !b.ok) return;
  ++w.windows;
  const long sys = static_cast<long>(b.syscalls - s_->w0.syscalls) - w.baseline_syscalls;
  const long faults = static_cast<long>(b.faults - s_->w0.faults) - w.baseline_faults;
  if (sys > 0) w.syscalls += sys;
  if (faults > 0) w.faults += faults;
  if ((sys > 0 || faults > 0) && w.first_bad_block < 0) w.first_bad_block = block;
  if (block >= 0 && block < 256) {
    const std::uint64_t bit = std::uint64_t{1} << (block % 64);
    if (sys > 0) w.call_blocks[static_cast<std::size_t>(block / 64)] |= bit;
    if (faults > 0) w.fault_blocks[static_cast<std::size_t>(block / 64)] |= bit;
  }
  s_->w0.ok = false;
#endif
}

void Probe::note_wake(long block) noexcept {
  detail::Record* r = t_self;
  if (r == nullptr) return;
  ++r->wakes;
  if (r->region_block.load(std::memory_order_relaxed) >= 0) {
    ++r->wakes_in_region;
    r->bad(block);
  }
  if (block != r->wake_block) {
    r->wake_block = block;
    r->wakes_this_block = 0;
  }
  if (++r->wakes_this_block > (r->id == 0 ? 1 : 0)) {  // the audio thread wakes, once per block
    ++r->extra_wakes;
    r->bad(block);
  }
}

void Probe::note_park(long block) noexcept {
  detail::Record* r = t_self;
  if (r == nullptr) return;
  ++r->parks;
  if (r->region_block.load(std::memory_order_relaxed) >= 0) {
    ++r->parks_in_region;
    r->bad(block);
  }
  if (block != r->park_block) {
    r->park_block = block;
    r->parks_this_block = 0;
  }
  if (++r->parks_this_block > (r->id == 0 ? 0 : 1)) {  // a worker parks, once per block
    ++r->extra_parks;
    r->bad(block);
  }
}

ThreadCounts Probe::counts(int id) const {
  ThreadCounts c;
  if (id < 0 || id >= kMaxParticipants) return c;
  const detail::Record& r = s_->rec[id];
  c.attached = r.attached;
  c.attach_errno = r.attach_errno;
  c.regions = r.regions;
  c.allocations = r.allocations;
  c.frees = r.frees;
  c.wakes = r.wakes;
  c.parks = r.parks;
  c.wakes_in_region = r.wakes_in_region;
  c.parks_in_region = r.parks_in_region;
  c.extra_wakes = r.extra_wakes;
  c.extra_parks = r.extra_parks;
  c.first_bad_block = r.first_bad_block;
#if defined(__linux__)
  c.faults = r.faults;
  if (s_->supervising) {
    c.syscalls = r.syscalls.load();
    c.syscalls_outside = r.syscalls_outside.load();
    c.first_syscall_nr = r.first_syscall_nr.load();
    const long sb = r.first_syscall_block.load();
    if (sb >= 0 && (c.first_bad_block < 0 || sb < c.first_bad_block)) c.first_bad_block = sb;
  }
#endif
  return c;
}

WindowCounts Probe::window() const { return s_->win; }

bool Probe::supervisor_running() const noexcept { return s_->supervising; }

bool Probe::measures_syscalls() const noexcept {
#if defined(__linux__)
  return s_->supervising;
#else
  return s_->win.measured;
#endif
}

bool Probe::measures_faults() const noexcept {
#if defined(__linux__)
  return true;
#else
  return s_->win.measured;
#endif
}

bool Probe::exact_syscalls() noexcept {
#if defined(BDSM_PROBE_TSAN)
  return false;
#else
  return true;
#endif
}

bool Probe::exact_faults() noexcept {
#if defined(BDSM_PROBE_TSAN) || defined(BDSM_PROBE_ASAN)
  return false;
#else
  return true;
#endif
}

bool Probe::counts_allocations() noexcept {
#if defined(BDSM_PROBE_NO_ALLOC_HOOK)
  return false;
#else
  return true;
#endif
}

bool Probe::task_wide_counts() noexcept {
#if defined(__APPLE__)
  return true;
#else
  return false;
#endif
}

std::string Probe::describe(int id) const {
  const ThreadCounts c = counts(id);
  const WindowCounts& w = s_->win;
  char text[512];
  std::snprintf(text, sizeof text,
                "participant %d (%s): attached %d (errno %d), %ld regions; in regions: %ld allocations, "
                "%ld frees, %ld system calls (first nr %ld; %ld outside), %ld page faults; wakes %ld (%ld in "
                "a region, %ld over one per block), parks %ld (%ld in a region, %ld over one per block); "
                "first block with any: %ld; windows: %ld, %ld system calls, %ld faults, first block %ld "
                "(baseline %ld calls, %ld faults; measured %d)",
                id, id == 0 ? "audio" : "worker", c.attached ? 1 : 0, c.attach_errno, c.regions,
                c.allocations, c.frees, c.syscalls, c.first_syscall_nr, c.syscalls_outside, c.faults, c.wakes,
                c.wakes_in_region, c.extra_wakes, c.parks, c.parks_in_region, c.extra_parks,
                c.first_bad_block, w.windows, w.syscalls, w.faults, w.first_bad_block, w.baseline_syscalls,
                w.baseline_faults, w.measured ? 1 : 0);
  return text;
}

std::uint64_t pages_moved() {
  std::ifstream books("/proc/vmstat");  // a name and a number a line
  std::string name;
  std::uint64_t n = 0, sum = 0;
  while (books >> name >> n) {
    if (name == "pgmigrate_success" || name == "pgsteal_anon" || name == "pgsteal_file") sum += n;
  }
  return sum;
}

}  // namespace bdsmtest::rt

#if !defined(BDSM_PROBE_NO_ALLOC_HOOK)
// T5's hook: the test binary's only replaceable allocation functions. Every form counts, so
// over-aligned blocks (the arenas' path) and nothrow ones are seen too.
namespace {
void* allocate(std::size_t n) {
  bdsmtest::rt::count_new();
  if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
  throw std::bad_alloc();
}
void* allocate(std::size_t n, const std::nothrow_t&) noexcept {
  bdsmtest::rt::count_new();
  return std::malloc(n == 0 ? 1 : n);
}
void* allocate(std::size_t n, std::align_val_t al, const std::nothrow_t&) noexcept {
  bdsmtest::rt::count_new();
  const std::size_t a = std::max(static_cast<std::size_t>(al), sizeof(void*));
  void* p = nullptr;
  return posix_memalign(&p, a, n == 0 ? a : n) == 0 ? p : nullptr;
}
void* allocate(std::size_t n, std::align_val_t al) {
  if (void* p = allocate(n, al, std::nothrow)) return p;
  throw std::bad_alloc();
}
void release(void* p) noexcept {
  bdsmtest::rt::count_delete(p);
  std::free(p);  // posix_memalign's blocks too
}
}  // namespace

void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void* operator new(std::size_t n, const std::nothrow_t& t) noexcept { return allocate(n, t); }
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept { return allocate(n, t); }
void* operator new(std::size_t n, std::align_val_t al) { return allocate(n, al); }
void* operator new[](std::size_t n, std::align_val_t al) { return allocate(n, al); }
void* operator new(std::size_t n, std::align_val_t al, const std::nothrow_t& t) noexcept {
  return allocate(n, al, t);
}
void* operator new[](std::size_t n, std::align_val_t al, const std::nothrow_t& t) noexcept {
  return allocate(n, al, t);
}
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { release(p); }
#endif  // !BDSM_PROBE_NO_ALLOC_HOOK
