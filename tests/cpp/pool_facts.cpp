// -- Tests / bdsm_pool_facts: the platform facts the pools rely on, printed as log lines for CI -------------
// OBJECT:    bdsm_pool_facts, a small tool that prints, one "key: value" line each, the facts about the
//            machine, the OS and the compiler that the P6 plan's choices assume ("Facts P6.1's first
//            CI run reads"): on macOS the core tiers, the virtual machine flag, the compiler's
//            function-effect support, the user-timebase mode, whether the counter registers can be
//            read and the offset between mach_absolute_time and the counter; on Linux the real-time
//            limits, RT group scheduling, the clock source, the CPU counts, the TSC's flags and
//            whether SCHED_FIFO is allowed. "--compiler" prints the compiler's facts only.
// INVARIANT: it prints facts and checks nothing: it exits 0 whatever it finds (1 only for an unknown
//            argument); every read that could fault (a counter register, the commpage, rdtsc) runs
//            in a forked child, so a fault ends only that child and is printed as the signal that
//            ended it; it changes no setting of the machine (the SCHED_FIFO try is made on a thread of
//            its own, which exits at once).
// ENFORCED:  test: ctest's pool_facts_smoke runs it in every C++ test run, the tsan preset's included
//            (it is in the tsan label), and passes on exit status 0; CI's pool jobs run it and keep
//            its output in their logs (.github/workflows/ci.yml, "Pool facts"), as does
//            scripts/ci_local.sh; review: a fact is printed, never acted on.
// SEE:       the P6 plan's "Is P6 ready for implementation?" (the facts listed per runner) and its
//            risks (the two clocks, the 3-vCPU VM, Linux real time); pools/include/bdsm/pools/
//            {topology,thread_class}.hpp (whose readings it prints).
//
// Why a tool. Several of P6's choices rest on facts about CI's virtual machines that no document
// states: whether a macos-15 guest reports performance levels, whether its timebase can be read from
// user space (if not, mach_absolute_time is a system call there and a direct counter read may fault),
// whether the runner's Xcode clang checks function effects, whether a Linux runner allows SCHED_FIFO
// and which clock source it runs. The plan reads them from the first CI run's logs and revisits any
// choice a log contradicts.
//
// The macOS commpage. macOS maps a page of kernel-maintained data into every process (the
// commpage), on Apple silicon at 0xFFFFFC000. mach_absolute_time reads two of its fields: the byte at
// +0x90 says how user space reads the timebase, and the 64-bit offset at +0x88 is added to the
// counter. Read from this Mac's libsystem_kernel (2026-12-20), the byte's values are:
//
//   mode   mach_absolute_time reads
//   0      nothing in user space: it traps into the kernel (XNU's USER_TIMEBASE_NONE)
//   1      CNTVCT_EL0 after an isb, plus the offset
//   2      CNTVCTSS_EL0 (the self-synchronizing counter), plus the offset
//   3      Apple's counter S3_4_C15_C10_6, plus the offset (this M2 Pro)
//
// The tool checks the page's signature ("commpage 64-bit") and its CPU count and cache line against
// sysctl before it trusts the layout, and reads the page in a forked child.
//
// The counter. P6.2's counter_now() is to read CNTVCT_EL0 directly on arm64 (rdtsc on x86-64 Linux),
// so the tool reads CNTVCT_EL0 and CNTFRQ_EL0 in forked children and prints mach_absolute_time minus
// the counter, which on this Mac equals the commpage's offset (2026-12-20).
//
// Not here: anything the pools do with these facts (pools/, the P6 plan); checks (the tests).

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <pthread.h>
#include <sched.h>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <thread>
#include <time.h>
#include <unistd.h>

#include "bdsm/config.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/topology.hpp"

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread/qos.h>
#include <sys/sysctl.h>
#endif

#if defined(__x86_64__)
#include <cpuid.h>
#include <x86intrin.h>
#endif

namespace {

// ===========================================================================================================
// Printing
// ===========================================================================================================

/// One fact: "key: value".
void fact(const char* key, const std::string& value) { std::printf("%s: %s\n", key, value.c_str()); }
void fact(const char* key, long long value) { std::printf("%s: %lld\n", key, value); }
void fact_yes(const char* key, bool value) { fact(key, value ? "yes" : "no"); }

// ===========================================================================================================
// Reads in a forked child (a fault there ends only the child)
// ===========================================================================================================

/// What a probe child reads: up to 8 values.
struct ChildValues {
  std::uint64_t v[8] = {};
};

/// What came back from a probe child: its values, or how it ended.
struct ChildResult {
  bool ok = false;  ///< the child sent every value and exited 0
  int signal = 0;   ///< the signal that ended it, if one did
  ChildValues values;
};

/// Runs `probe` in a forked child, which writes its values to a pipe and exits; returns them, or the
/// signal that ended the child. Between fork and _exit the child runs only `probe` (register and
/// memory reads), write and _exit, which are async-signal-safe. (Unused on a system with no probe:
/// Linux off x86-64.)
[[maybe_unused]] ChildResult in_child(void (*probe)(ChildValues&)) {
  ChildResult result;
  int fds[2];
  if (pipe(fds) != 0) return result;
  std::fflush(stdout);  // nothing buffered is copied into the child
  const pid_t pid = fork();
  if (pid < 0) {
    close(fds[0]);
    close(fds[1]);
    return result;
  }
  if (pid == 0) {
    close(fds[0]);
    ChildValues values;
    probe(values);
    const ssize_t n = write(fds[1], &values, sizeof values);
    _exit(n == static_cast<ssize_t>(sizeof values) ? 0 : 1);
  }
  close(fds[1]);
  std::size_t got = 0;
  auto* bytes = reinterpret_cast<unsigned char*>(&result.values);
  while (got < sizeof result.values) {
    const ssize_t n = read(fds[0], bytes + got, sizeof result.values - got);
    if (n > 0) {
      got += static_cast<std::size_t>(n);
    } else if (n == 0 || errno != EINTR) {
      break;
    }
  }
  close(fds[0]);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFSIGNALED(status)) result.signal = WTERMSIG(status);
  result.ok = got == sizeof result.values && WIFEXITED(status) && WEXITSTATUS(status) == 0;
  return result;
}

/// A child's outcome as text: "readable", or the signal that ended it.
[[maybe_unused]] std::string child_outcome(const ChildResult& r) {
  if (r.ok) return "readable";
  if (r.signal != 0) return "faulted (signal " + std::to_string(r.signal) + ", " + strsignal(r.signal) + ")";
  return "no answer (the child failed)";
}

// ===========================================================================================================
// The compiler
// ===========================================================================================================

#define BDSM_FACTS_STR2(x) #x
#define BDSM_FACTS_STR(x) BDSM_FACTS_STR2(x)

/// The compiler's identity and what it offers the pools: function effects (-Wfunction-effects and
/// the nonblocking attribute), the sanitizers this build runs, the standard library.
void print_compiler() {
#if defined(__VERSION__)
  fact("compiler", __VERSION__);
#else
  fact("compiler", "unknown");
#endif
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wfunction-effects")
  fact_yes("compiler.has_warning(-Wfunction-effects)", true);
#else
  fact_yes("compiler.has_warning(-Wfunction-effects)", false);
#endif
#else
  fact("compiler.has_warning(-Wfunction-effects)", "no (no __has_warning: not clang)");
#endif
#if defined(__has_attribute)
#if __has_attribute(nonblocking)
  fact_yes("compiler.has_attribute(nonblocking)", true);
#else
  fact_yes("compiler.has_attribute(nonblocking)", false);
#endif
#endif
#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::nonblocking)
  fact_yes("compiler.has_cpp_attribute(clang::nonblocking)", true);
#else
  fact_yes("compiler.has_cpp_attribute(clang::nonblocking)", false);
#endif
#endif
  fact("compiler.BDSM_NONBLOCKING", "'" BDSM_FACTS_STR(BDSM_NONBLOCKING) "'");
  // Each sanitizer once: clang answers __has_feature and also defines GCC's __SANITIZE_* macros.
  bool address = false, thread = false, realtime = false;
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
  address = true;
#endif
#if __has_feature(thread_sanitizer)
  thread = true;
#endif
#if __has_feature(realtime_sanitizer)
  realtime = true;
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
  address = true;
#endif
#if defined(__SANITIZE_THREAD__)
  thread = true;
#endif
  std::string sanitizers;
  if (address) sanitizers += " address";
  if (thread) sanitizers += " thread";
  if (realtime) sanitizers += " realtime";
  fact("compiler.sanitizers", sanitizers.empty() ? "none" : sanitizers.substr(1));
#if defined(_LIBCPP_VERSION)
  fact("compiler.stdlib", "libc++ " + std::to_string(_LIBCPP_VERSION));
#elif defined(__GLIBCXX__)
  fact("compiler.stdlib", "libstdc++ " + std::to_string(__GLIBCXX__));
#endif
#if defined(__APPLE__)
  fact("compiler.macos_deployment_target", __MAC_OS_X_VERSION_MIN_REQUIRED);
  fact("compiler.macos_sdk", __MAC_OS_X_VERSION_MAX_ALLOWED);
#endif
}

// ===========================================================================================================
// Both systems: the pools' own readings
// ===========================================================================================================

/// What the pools' headers read here: the topology, and an interactive worker's class read back on it.
void print_pool_readings() {
  utsname u{};
  if (uname(&u) == 0) {
    fact("os", std::string(u.sysname) + " " + u.release + " " + u.machine);
  }
  const bdsm::pools::Topology t = bdsm::pools::read_topology();
  fact("topology.levels", t.levels);
  fact("topology.performance_cores", t.performance_cores);
  fact("topology.cluster_cores", t.cluster_cores);
  fact("topology.usable_cpus", t.usable_cpus);
  fact_yes("topology.from_sysctl", t.from_sysctl);
  fact("hardware_concurrency", static_cast<long long>(std::thread::hardware_concurrency()));

  struct Seen {
    bdsm::pools::OwnClass own;
    bool in_class = false;
  } seen;
  bdsm::pools::ThreadHandle thread{};
  const bdsm::Status s = bdsm::pools::create_thread(
      bdsm::pools::WorkerSetup{},
      [](void* arg) noexcept -> void* {
        auto& r = *static_cast<Seen*>(arg);
        r.own = bdsm::pools::read_own_class();
        r.in_class = bdsm::pools::own_class_is(bdsm::pools::ThreadClass::interactive);
        return nullptr;
      },
      &seen, thread);
  fact("thread_class.interactive.create", bdsm::to_string(s));
  if (s == bdsm::Status::ok) {
    bdsm::pools::join_thread(thread);
    fact_yes("thread_class.interactive.in_class", seen.in_class);
    char buf[160];
    std::snprintf(buf, sizeof buf, "qos 0x%x (relative %d), policy %d, priority %d, real time %s",
                  seen.own.qos, seen.own.qos_relative, seen.own.policy, seen.own.priority,
                  seen.own.realtime ? "yes" : "no");
    fact("thread_class.interactive.read_back", buf);
  }
}

#if defined(__APPLE__)
// ===========================================================================================================
// macOS
// ===========================================================================================================

/// An integer sysctl as text, or "missing".
std::string sysctl_text(const char* name) {
  long long v = 0;
  return bdsm::pools::sysctl_integer(name, v) ? std::to_string(v) : std::string("missing");
}
/// A string sysctl, or "missing".
std::string sysctl_string(const char* name) {
  char buf[256] = {};
  std::size_t size = sizeof buf - 1;
  if (sysctlbyname(name, buf, &size, nullptr, 0) != 0) return "missing";
  return std::string(buf);
}

/// The commpage's base on Apple silicon, and the offsets read (the overview).
constexpr std::uintptr_t kCommpage = 0x0000000FFFFFC000ULL;

/// Child: the commpage's signature, version, CPU counts, cache line, timebase offset and mode bytes.
void probe_commpage(ChildValues& out) {
  const auto byte = [](std::uintptr_t offset) {
    return static_cast<std::uint64_t>(*reinterpret_cast<const volatile std::uint8_t*>(kCommpage + offset));
  };
  for (std::uintptr_t i = 0; i < 16; ++i) out.v[i / 8] |= byte(i) << (8 * (i % 8));
  out.v[2] = byte(0x1E) | (byte(0x1F) << 8);  // the version, 16 bits
  out.v[3] = byte(0x22) | (byte(0x34) << 8) | (byte(0x35) << 16) | (byte(0x36) << 24) | (byte(0x26) << 32) |
             (byte(0x27) << 40);  // CPUs configured, active, physical, logical; the cache line, 16 bits
  out.v[4] = *reinterpret_cast<const volatile std::uint64_t*>(kCommpage + 0x88);  // the timebase offset
  out.v[5] = byte(0x90);                                                          // the user-timebase mode
  out.v[6] = byte(0x91);  // an always-on hardware clock for mach_continuous_time
}

#if defined(__aarch64__)
/// Child: CNTFRQ_EL0, the counter's frequency. (Separate asm statements: ';' starts a comment in
/// Apple's arm64 assembler.)
void probe_cntfrq(ChildValues& out) {
  std::uint64_t f = 0;
  __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(f));
  out.v[0] = f;
}
/// The timebase ticks in 20 ms, set from mach_timebase_info before the child is forked.
std::uint64_t g_timebase_20ms = 480000;  // 20 ms at a 24 MHz timebase, until print_macos sets it

/// Child: CNTVCT_EL0 between two mach_absolute_time reads, and the same over a 20 ms busy loop (the
/// counter's rate against the timebase).
void probe_cntvct(ChildValues& out) {
  const auto cntvct = [] {
    std::uint64_t v = 0;
    __asm__ __volatile__("isb" ::: "memory");
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v));
    return v;
  };
  out.v[0] = mach_absolute_time();
  out.v[1] = cntvct();
  out.v[2] = mach_absolute_time();
  const std::uint64_t m0 = mach_absolute_time();
  const std::uint64_t c0 = cntvct();
  std::uint64_t m1 = m0;
  while (m1 - m0 < g_timebase_20ms) m1 = mach_absolute_time();
  out.v[3] = cntvct() - c0;
  out.v[4] = m1 - m0;
}
#endif

/// The macOS facts (the plan's list for macos-15).
void print_macos() {
  for (const char* key :
       {"hw.model", "kern.osproductversion", "kern.osversion", "machdep.cpu.brand_string"}) {
    fact(key, sysctl_string(key));
  }
  for (const char* key : {"hw.ncpu", "hw.activecpu", "hw.physicalcpu", "hw.logicalcpu", "hw.cachelinesize",
                          "kern.hv_vmm_present", "hw.nperflevels"}) {
    fact(key, sysctl_text(key));
  }
  long long levels = 0;
  if (bdsm::pools::sysctl_integer("hw.nperflevels", levels)) {
    for (long long i = 0; i < levels && i < 8; ++i) {
      const std::string prefix = "hw.perflevel" + std::to_string(i) + ".";
      for (const char* field : {"physicalcpu", "logicalcpu", "cpusperl2", "cpusperl3", "l2cachesize"}) {
        const std::string key = prefix + field;
        fact(key.c_str(), sysctl_text(key.c_str()));
      }
      const std::string name = prefix + "name";
      fact(name.c_str(), sysctl_string(name.c_str()));  // printed only: the pools never read a tier's name
    }
  }
  mach_timebase_info_data_t tb{};
  mach_timebase_info(&tb);
  fact("mach_timebase_info", std::to_string(tb.numer) + "/" + std::to_string(tb.denom));
  fact(
      "qos_class_main", "0x" + [] {
        char b[16];
        std::snprintf(b, sizeof b, "%x", static_cast<unsigned>(qos_class_main()));
        return std::string(b);
      }());

  // The commpage, read in a child, its layout checked against sysctl before its mode byte is trusted.
  const ChildResult page = in_child(&probe_commpage);
  fact("commpage.read", child_outcome(page));
  if (page.ok) {
    char signature[17] = {};
    std::memcpy(signature, page.values.v, 16);
    const std::uint64_t counts = page.values.v[3];
    long long ncpu = 0, line = 0;
    const bool have =
        bdsm::pools::sysctl_integer("hw.ncpu", ncpu) && bdsm::pools::sysctl_integer("hw.cachelinesize", line);
    const bool layout = std::strncmp(signature, "commpage 64-bit", 15) == 0 && have &&
                        static_cast<long long>(counts & 0xFF) == ncpu &&
                        static_cast<long long>((counts >> 32) & 0xFFFF) == line;
    fact("commpage.signature", std::string("'") + signature + "'");
    fact("commpage.version", static_cast<long long>(page.values.v[2]));
    fact("commpage.layout_matches_sysctl",
         layout ? "yes (CPU count and cache line)" : "NO: the bytes below are unverified");
    const std::uint64_t mode = page.values.v[5];
    const char* what = mode == 0   ? "kernel trap (USER_TIMEBASE_NONE): mach_absolute_time is a system call"
                       : mode == 1 ? "CNTVCT_EL0 after isb, plus the offset"
                       : mode == 2 ? "CNTVCTSS_EL0, plus the offset"
                       : mode == 3 ? "Apple's counter S3_4_C15_C10_6, plus the offset"
                                   : "unknown";
    fact("commpage.user_timebase", std::to_string(mode) + " (" + what + ")");
    fact("commpage.timebase_offset", static_cast<long long>(page.values.v[4]));
    fact("commpage.continuous_hwclock", static_cast<long long>(page.values.v[6]));
  }

#if defined(__aarch64__)
  // The counter registers, each in a child of its own.
  if (tb.numer != 0) g_timebase_20ms = 20000000ULL * tb.denom / tb.numer;
  const ChildResult frq = in_child(&probe_cntfrq);
  fact("counter.cntfrq_el0",
       child_outcome(frq) + (frq.ok ? ", " + std::to_string(frq.values.v[0]) + " Hz" : ""));
  const ChildResult vct = in_child(&probe_cntvct);
  fact("counter.cntvct_el0", child_outcome(vct));
  if (vct.ok) {
    const std::uint64_t m = vct.values.v[0] / 2 + vct.values.v[2] / 2;
    fact("counter.mach_absolute_time_minus_cntvct", static_cast<long long>(m - vct.values.v[1]));
    char rate[96];
    std::snprintf(rate, sizeof rate, "%.6f counter ticks per timebase tick over 20 ms",
                  static_cast<double>(vct.values.v[3]) / static_cast<double>(vct.values.v[4]));
    fact("counter.rate_against_timebase", rate);
  }
#endif

  // mach_absolute_time's cost per call: a few ns when user space reads the timebase, far more when
  // every call traps.
  const std::uint64_t t0 = mach_absolute_time();
  std::uint64_t sink = 0;
  for (int i = 0; i < 100000; ++i) sink += mach_absolute_time();
  const std::uint64_t t1 = mach_absolute_time();
  const double ns = static_cast<double>(t1 - t0) * tb.numer / tb.denom / 100000.0;
  char cost[64];
  std::snprintf(cost, sizeof cost, "%.1f ns per call (100,000 calls)", ns);
  fact("mach_absolute_time.cost", sink != 0 ? cost : "unmeasured");
}
#endif  // __APPLE__

#if defined(__linux__)
// ===========================================================================================================
// Linux
// ===========================================================================================================

/// The text of a small file, its first line only, or "unreadable".
std::string first_line(const char* path) {
  std::ifstream in(path);
  std::string line;
  if (!in || !std::getline(in, line)) return "unreadable";
  return line;
}

/// A limit as text: "unlimited" or its number.
std::string limit_text(rlim_t v) {
  return v == RLIM_INFINITY ? "unlimited" : std::to_string(static_cast<unsigned long long>(v));
}

/// The kernel's line for a config option in /boot/config-<release>, or why there is none.
std::string kernel_config(const std::string& release, const char* option) {
  const std::string path = "/boot/config-" + release;
  std::ifstream in(path);
  if (!in) return "unknown (" + path + " unreadable)";
  const std::string set = std::string(option) + "=";
  const std::string unset = std::string("# ") + option + " is not set";
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind(set, 0) == 0 || line == unset) return line;
  }
  return "absent from " + path;
}

/// Whether each word appears among the first CPU's flags in /proc/cpuinfo.
std::string cpu_flags(std::initializer_list<const char*> words) {
  std::ifstream in("/proc/cpuinfo");
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("flags", 0) != 0) continue;
    std::istringstream tokens(line.substr(line.find(':') + 1));
    std::string flags = " ";
    for (std::string t; tokens >> t;) flags += t + " ";
    std::string out;
    for (const char* w : words) {
      out += std::string(out.empty() ? "" : ", ") + w + " " +
             (flags.find(std::string(" ") + w + " ") != std::string::npos ? "yes" : "no");
    }
    return out;
  }
  return "no flags line in /proc/cpuinfo";
}

#if defined(__x86_64__)
/// Child: rdtsc, and its count over 20 ms of CLOCK_MONOTONIC (the TSC's rate).
void probe_rdtsc(ChildValues& out) {
  timespec a{}, b{};
  clock_gettime(CLOCK_MONOTONIC, &a);
  const std::uint64_t t0 = __rdtsc();
  long long ns = 0;
  do {
    clock_gettime(CLOCK_MONOTONIC, &b);
    ns = (b.tv_sec - a.tv_sec) * 1000000000LL + (b.tv_nsec - a.tv_nsec);
  } while (ns < 20000000LL);
  out.v[0] = __rdtsc() - t0;
  out.v[1] = static_cast<std::uint64_t>(ns);
}
#endif

/// The Linux facts (the plan's list for ubuntu-24.04).
void print_linux() {
  utsname u{};
  const std::string release = uname(&u) == 0 ? std::string(u.release) : std::string();
  rlimit r{};
  if (getrlimit(RLIMIT_RTPRIO, &r) == 0)
    fact("rlimit.rtprio (ulimit -r)", limit_text(r.rlim_cur) + " (hard " + limit_text(r.rlim_max) + ")");
  if (getrlimit(RLIMIT_RTTIME, &r) == 0)
    fact("rlimit.rttime_us", limit_text(r.rlim_cur) + " (hard " + limit_text(r.rlim_max) + ")");
  fact("kernel.CONFIG_RT_GROUP_SCHED", kernel_config(release, "CONFIG_RT_GROUP_SCHED"));
  fact("kernel.sched_rt_runtime_us", first_line("/proc/sys/kernel/sched_rt_runtime_us"));
  fact("kernel.sched_rt_period_us", first_line("/proc/sys/kernel/sched_rt_period_us"));
  fact("clocksource.current", first_line("/sys/devices/system/clocksource/clocksource0/current_clocksource"));
  fact("clocksource.available",
       first_line("/sys/devices/system/clocksource/clocksource0/available_clocksource"));
  fact("cpus.online (nproc's count without affinity)", static_cast<long long>(sysconf(_SC_NPROCESSORS_ONLN)));
  fact("cpus.configured", static_cast<long long>(sysconf(_SC_NPROCESSORS_CONF)));
  cpu_set_t set;
  CPU_ZERO(&set);
  fact("cpus.affinity",
       sched_getaffinity(0, sizeof set, &set) == 0 ? std::to_string(CPU_COUNT(&set)) : "unreadable");
  fact("cpuinfo.flags",
       cpu_flags({"constant_tsc", "nonstop_tsc", "tsc_known_freq", "tsc_reliable", "hypervisor"}));
#if defined(__x86_64__)
  unsigned a = 0, b = 0, c = 0, d = 0;
  if (__get_cpuid(0x80000007U, &a, &b, &c, &d) != 0) {
    fact_yes("cpuid.invariant_tsc (0x80000007 EDX bit 8)", ((d >> 8) & 1U) != 0);
  } else {
    fact("cpuid.invariant_tsc (0x80000007 EDX bit 8)", "leaf not offered");
  }
  if (__get_cpuid(1U, &a, &b, &c, &d) != 0) {
    const bool hv = ((c >> 31) & 1U) != 0;
    fact_yes("cpuid.hypervisor (1 ECX bit 31)", hv);
    if (hv) {
      __cpuid(0x40000000U, a, b, c, d);
      char vendor[13] = {};
      std::memcpy(vendor, &b, 4);
      std::memcpy(vendor + 4, &c, 4);
      std::memcpy(vendor + 8, &d, 4);
      fact("cpuid.hypervisor_vendor", std::string("'") + vendor + "'");
    }
  }
  const ChildResult tsc = in_child(&probe_rdtsc);
  fact("counter.rdtsc", child_outcome(tsc));
  if (tsc.ok && tsc.values.v[1] > 0) {
    char rate[64];
    std::snprintf(rate, sizeof rate, "%.3f MHz against CLOCK_MONOTONIC over 20 ms",
                  static_cast<double>(tsc.values.v[0]) * 1000.0 / static_cast<double>(tsc.values.v[1]));
    fact("counter.rdtsc_rate", rate);
  }
#endif
  // clock_gettime's cost per call: tens of ns through the vDSO, far more as a system call.
  timespec ts{}, t0{}, t1{};
  clock_gettime(CLOCK_MONOTONIC, &t0);
  long long sink = 0;
  for (int i = 0; i < 100000; ++i) {
    clock_gettime(CLOCK_MONOTONIC, &ts);
    sink += ts.tv_nsec;
  }
  clock_gettime(CLOCK_MONOTONIC, &t1);
  const double ns =
      (static_cast<double>(t1.tv_sec - t0.tv_sec) * 1e9 + static_cast<double>(t1.tv_nsec - t0.tv_nsec)) /
      100000.0;
  char cost[64];
  std::snprintf(cost, sizeof cost, "%.1f ns per call (100,000 calls)", ns);
  fact("clock_gettime.cost", sink != 0 ? cost : "unmeasured");

  // SCHED_FIFO at priority 1 on a thread of its own (P6.2's EPERM path): allowed or not here.
  int error = -1;
  std::thread probe([&error] {
    sched_param param{};
    param.sched_priority = 1;
    error = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
  });
  probe.join();
  fact("sched_fifo.priority_1",
       error == 0 ? std::string("allowed") : "refused: " + std::string(std::strerror(error)));
}
#endif  // __linux__

}  // namespace

int main(int argc, char** argv) {
  const bool compiler_only = argc > 1 && std::strcmp(argv[1], "--compiler") == 0;
  if (argc > 1 && !compiler_only) {
    std::fprintf(stderr, "usage: bdsm_pool_facts [--compiler]\n");
    return 1;
  }
  std::printf(
      "bdsm_pool_facts: the platform facts the pools rely on (the P6 plan, P6.1); facts, not checks\n");
  print_compiler();
  if (compiler_only) return 0;
  print_pool_readings();
#if defined(__APPLE__)
  print_macos();
#elif defined(__linux__)
  print_linux();
#endif
  std::fflush(stdout);
  return 0;
}
