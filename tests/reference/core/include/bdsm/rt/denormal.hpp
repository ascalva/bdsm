#pragma once
// -- Runtime / DenormalGuard: flush-to-zero on this thread, and the control state a job carries -------------
// OBJECT:    the calling thread's floating-point control register (MXCSR on x86, FPCR on AArch64,
//            FPSCR on 32-bit ARM) read and written as a 64-bit value; the copy of it a job carries
//            from its caller to its workers (fp_control_copy); and DenormalGuard, which makes the
//            thread that creates it flush denormals to zero for the guard's lifetime.
// INVARIANT: read_fp_control and write_fp_control touch the calling thread's register only, and a
//            value read and written back reads back the same; fp_control_copy() is the register
//            without its status flags (x86's six sticky exception flags, and the Cortex-M's condition
//            and exception flags; none on AArch64); a DenormalGuard sets the flush bits while it lives and
//            restores the register it read when it ends; where the build knows no register, all of it does
//            nothing.
// ENFORCED:  test: test_rt.cpp's "denormal guard flushes subnormal results", "the floating-point
//            control register round-trips, and FTZ is set and restored through it" and "a job's copy
//            of the control state keeps the control bits and drops the status flags";
//            test_protocol.cpp's "R9: workers run the caller's floating-point control and restore
//            their own"; test_pool.cpp's "fp_control: the caller under DenormalGuard, units in the
//            subnormal range, the twin's bits; without the copy they differ"; static: test_rt.cpp's
//            fp_control_round_trip, a nonblocking function compiled under -Werror=function-effects,
//            calls both register functions, as the job code's nonblocking functions do.
// SEE:       DESIGN.md "Rules" (flush denormals on every thread that runs audio work); ADR-0003 2.4
//            item 3 and 5.2 item 7 (the copy and restore); job.hpp (enter_fp and leave_fp, the rule
//            R9).
//
// Subnormal numbers lie below the smallest normal one (2^-126 in float, 2^-1022 in double). A
// decaying mode passes through them on its way to zero, and arithmetic on them can take a slow path
// (microcode assists on x86). So every thread that runs audio work flushes them to zero (DESIGN.md
// "Rules"): the plugin's processBlock, bdsmcore's renders and the benchmarks run under a
// DenormalGuard.
//
// The flush bits. x86: MXCSR's FTZ (bit 15) flushes subnormal results to zero and DAZ (bit 6)
// reads subnormal inputs as zero. AArch64: FPCR.FZ (bit 24). 32-bit ARM (the Cortex-M7): FPSCR.FZ
// (bit 24). Each register belongs to one thread.
//
// Why a job carries the caller's control state. A DenormalGuard covers only the thread that creates
// it, and a job's workers are other threads (a host pool's, under CLAP's thread pool, among them).
// Results that pass near the subnormal range then depend on which thread computed them: without the
// copy the state differed by up to 2.2e-36 (ADR-0003 2.4 item 3), and with the copy defeated 299 of
// 300 jobs of the subnormal test differed from their serial twin (PROGRESS.md, P3.2). So the caller
// reads fp_control_copy() into each job (executor.hpp, Job::fp_control), and each worker loads it at
// its first claim and restores its own register when it leaves the job; participant 0, the caller,
// does neither (job.hpp, enter_fp and leave_fp: the rule R9).
//
// Why the status flags are left out of the copy. MXCSR holds, beside its control bits, six sticky
// flags that record exceptions (invalid, denormal, divide by zero, overflow, underflow, inexact:
// bits 0-5). They are the caller's history, not its control state: the copy leaves them out, and a
// worker compares its own register with the copy without them. FPCR holds control bits only
// (AArch64 keeps the flags in FPSR). The Cortex-M's FPSCR holds flags too, the last comparison's
// among them: a job there has one participant (ADR-0003 5.7), so no copy leaves the caller's
// thread, but a Cluster compares the copies of two steps to see whether the thread's mode changed
// (cluster_live.hpp).
//
// Not here: when a worker loads and restores the copy (job.hpp, enter_fp and leave_fp).

#include <cstdint>

// The build's register, chosen once: BDSM_DENORMAL_X86 (MXCSR, through <xmmintrin.h>),
// BDSM_DENORMAL_AARCH64 (FPCR) or BDSM_DENORMAL_ARM32 (FPSCR, where the target has an FPU,
// __ARM_FP); none of them where the build knows no register. Tests read them too.
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <xmmintrin.h>
#define BDSM_DENORMAL_X86 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#define BDSM_DENORMAL_AARCH64 1
#elif defined(__arm__) && defined(__ARM_FP)
#define BDSM_DENORMAL_ARM32 1
#endif

namespace bdsm::rt {

// ===========================================================================================================
// The calling thread's control register
// ===========================================================================================================
// Each function reads or writes one register of the calling thread, with no system call: the job
// code calls them from its nonblocking functions.

/// The calling thread's floating-point control register: MXCSR on x86, FPCR on AArch64, FPSCR
/// on 32-bit ARM; 0 where the build knows none. Its status bits included: the copy a job carries
/// to another thread is fp_control_copy().
[[nodiscard]] inline std::uint64_t read_fp_control() noexcept {
#if defined(BDSM_DENORMAL_X86)
  return _mm_getcsr();
#elif defined(BDSM_DENORMAL_AARCH64) && defined(_MSC_VER)
  return 0;  // MSVC/ARM64 is not a target
#elif defined(BDSM_DENORMAL_AARCH64)
  std::uint64_t v = 0;
  __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
  return v;
#elif defined(BDSM_DENORMAL_ARM32)
  std::uint32_t v = 0;
  __asm__ __volatile__("vmrs %0, fpscr" : "=r"(v));
  return v;
#else
  return 0;
#endif
}

/// Writes v to the calling thread's floating-point control register (read_fp_control's); does
/// nothing where the build knows none. MXCSR and FPSCR are 32 bits: their write takes v's low 32.
inline void write_fp_control(std::uint64_t v) noexcept {
#if defined(BDSM_DENORMAL_X86)
  _mm_setcsr(static_cast<unsigned int>(v));
#elif defined(BDSM_DENORMAL_AARCH64) && defined(_MSC_VER)
  (void)v;
#elif defined(BDSM_DENORMAL_AARCH64)
  __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#elif defined(BDSM_DENORMAL_ARM32)
  const auto w = static_cast<std::uint32_t>(v);
  __asm__ __volatile__("vmsr fpscr, %0" : : "r"(w));
#else
  (void)v;
#endif
}

// ===========================================================================================================
// The control state a job carries to its workers
// ===========================================================================================================

/// The register's status bits, which a copy leaves out: on x86 MXCSR's six sticky exception flags
/// (IE, DE, ZE, OE, UE and PE, bits 0-5); on the Cortex-M FPSCR's condition flags (N, Z, C, V and QC,
/// bits 27-31) and sticky exception flags (IOC, DZC, OFC, UFC and IXC, bits 0-4, and IDC, bit 7).
/// None on AArch64, whose FPCR holds control bits only (the flags are in FPSR).
#if defined(BDSM_DENORMAL_X86)
inline constexpr std::uint64_t kFpStatusFlags = 0x3F;
#elif defined(BDSM_DENORMAL_ARM32)
inline constexpr std::uint64_t kFpStatusFlags = 0xF800009F;
#else
inline constexpr std::uint64_t kFpStatusFlags = 0;
#endif

/// The calling thread's control state as a job carries it to its workers: read_fp_control()
/// without the status flags (kFpStatusFlags). A worker loads it at its first claim and restores
/// its own register at the job's exit; participant 0, the caller, does neither (ADR-0003 5.2
/// item 7). JobPlan::run reads it on the caller for every job (Job::fp_control).
[[nodiscard]] inline std::uint64_t fp_control_copy() noexcept { return read_fp_control() & ~kFpStatusFlags; }

/// The register's rounding mode: bits 13-14 of MXCSR, 22-23 of FPCR and FPSCR. Tables that a step takes only
/// in the mode they were made in keep it (cluster_quiet.hpp).
#if defined(BDSM_DENORMAL_X86)
inline constexpr std::uint64_t kFpRounding = 0x6000;
#else
inline constexpr std::uint64_t kFpRounding = 0xC00000;
#endif

}  // namespace bdsm::rt

namespace bdsm {

// ===========================================================================================================
// DenormalGuard
// ===========================================================================================================

/// Flush-to-zero on the calling thread for the guard's lifetime (the overview's flush bits). A
/// stack object around a block of audio work: the plugin's processBlock, bdsmcore's renders, the
/// benchmarks. It covers only the thread that creates it; a job carries the state to its workers
/// (fp_control_copy). Not copyable: two guards restoring one register would restore it twice.
class DenormalGuard {
 public:
  /// Reads the calling thread's register and writes it back with the flush bits set.
  DenormalGuard() noexcept : saved_(rt::read_fp_control()) { rt::write_fp_control(saved_ | flush_bits()); }
  /// Writes back the register as the constructor read it (on x86, with its sticky flags as they
  /// were then: flags raised inside the guard's scope are dropped).
  ~DenormalGuard() noexcept { rt::write_fp_control(saved_); }
  DenormalGuard(const DenormalGuard&) = delete;
  DenormalGuard& operator=(const DenormalGuard&) = delete;

  /// True if the current thread flushes denormals: every flush bit set in its register. False where
  /// the build knows no register (no flush bits).
  static bool active() noexcept {
    return (rt::read_fp_control() & flush_bits()) == flush_bits() && flush_bits() != 0;
  }

 private:
  /// The register's flush bits (the overview): x86 FTZ and DAZ, ARM's FZ; 0 where none is known.
  static std::uint64_t flush_bits() noexcept {
#if defined(BDSM_DENORMAL_X86)
    return 0x8040u;  // FTZ (bit 15) | DAZ (bit 6)
#elif defined(BDSM_DENORMAL_AARCH64) || defined(BDSM_DENORMAL_ARM32)
    return std::uint64_t{1} << 24;  // FZ
#else
    return 0;
#endif
  }

  std::uint64_t saved_;  ///< the register as the constructor read it, status bits included
};

}  // namespace bdsm
