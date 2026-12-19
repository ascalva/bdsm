#pragma once
// The floating-point control register: MXCSR on x86, FPCR on AArch64, FPSCR on 32-bit ARM
// (Cortex-M). read_fp_control() and write_fp_control() read and write it on the calling thread;
// fp_control_copy() is the state a job carries from its caller to its workers (ADR-0003 5.2
// item 7, 2.4 item 3). DenormalGuard flushes denormals to zero for its lifetime (MXCSR FTZ|DAZ,
// FPCR.FZ, FPSCR.FZ) through them and restores the register on exit.

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <xmmintrin.h>
#define PM_DENORMAL_X86 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#define PM_DENORMAL_AARCH64 1
#elif defined(__arm__) && defined(__ARM_FP)
#define PM_DENORMAL_ARM32 1
#endif

namespace pm::rt {

/// The calling thread's floating-point control register: MXCSR on x86, FPCR on AArch64, FPSCR
/// on 32-bit ARM; 0 where the build knows none. Its status bits included: the copy a job carries
/// to another thread is fp_control_copy().
[[nodiscard]] inline std::uint64_t read_fp_control() noexcept {
#if defined(PM_DENORMAL_X86)
  return _mm_getcsr();
#elif defined(PM_DENORMAL_AARCH64) && defined(_MSC_VER)
  return 0;  // MSVC/ARM64 is not a target
#elif defined(PM_DENORMAL_AARCH64)
  std::uint64_t v = 0;
  __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
  return v;
#elif defined(PM_DENORMAL_ARM32)
  std::uint32_t v = 0;
  __asm__ __volatile__("vmrs %0, fpscr" : "=r"(v));
  return v;
#else
  return 0;
#endif
}

/// Writes v to the calling thread's floating-point control register (read_fp_control's); does
/// nothing where the build knows none.
inline void write_fp_control(std::uint64_t v) noexcept {
#if defined(PM_DENORMAL_X86)
  _mm_setcsr(static_cast<unsigned int>(v));
#elif defined(PM_DENORMAL_AARCH64) && defined(_MSC_VER)
  (void)v;
#elif defined(PM_DENORMAL_AARCH64)
  __asm__ __volatile__("msr fpcr, %0" : : "r"(v));
#elif defined(PM_DENORMAL_ARM32)
  const auto w = static_cast<std::uint32_t>(v);
  __asm__ __volatile__("vmsr fpscr, %0" : : "r"(w));
#else
  (void)v;
#endif
}

/// The register's status bits, which a copy for another thread leaves out: on x86 MXCSR's six
/// sticky exception flags (IE, DE, ZE, OE, UE and PE, bits 0-5). None elsewhere: FPCR holds
/// control bits only (AArch64 keeps the flags in FPSR), and on the Cortex-M, whose FPSCR holds
/// flags, a job has one participant (ADR-0003 5.7), so no copy leaves the caller's thread.
#if defined(PM_DENORMAL_X86)
inline constexpr std::uint64_t kFpStatusFlags = 0x3F;
#else
inline constexpr std::uint64_t kFpStatusFlags = 0;
#endif

/// The calling thread's control state as a job carries it to its workers: read_fp_control()
/// without the status flags (kFpStatusFlags). A worker loads it at its first claim and restores
/// its own register at the job's exit; participant 0, the caller, does neither (ADR-0003 5.2
/// item 7).
[[nodiscard]] inline std::uint64_t fp_control_copy() noexcept { return read_fp_control() & ~kFpStatusFlags; }

}  // namespace pm::rt

namespace pm {

class DenormalGuard {
 public:
  DenormalGuard() noexcept : saved_(rt::read_fp_control()) { rt::write_fp_control(saved_ | flush_bits()); }
  ~DenormalGuard() noexcept { rt::write_fp_control(saved_); }
  DenormalGuard(const DenormalGuard&) = delete;
  DenormalGuard& operator=(const DenormalGuard&) = delete;

  /// True if the current thread flushes denormals.
  static bool active() noexcept {
    return (rt::read_fp_control() & flush_bits()) == flush_bits() && flush_bits() != 0;
  }

 private:
  static std::uint64_t flush_bits() noexcept {
#if defined(PM_DENORMAL_X86)
    return 0x8040u;  // FTZ (bit 15) | DAZ (bit 6)
#elif defined(PM_DENORMAL_AARCH64) || defined(PM_DENORMAL_ARM32)
    return std::uint64_t{1} << 24;  // FZ
#else
    return 0;
#endif
  }

  std::uint64_t saved_;
};

}  // namespace pm
