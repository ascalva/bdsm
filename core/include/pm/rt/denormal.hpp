#pragma once
// Flush denormals to zero for the lifetime of the guard: MXCSR FTZ|DAZ on x86,
// FPCR.FZ on AArch64, FPSCR.FZ on 32-bit ARM (Cortex-M). Restores on exit.

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <xmmintrin.h>
#define PM_DENORMAL_X86 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#define PM_DENORMAL_AARCH64 1
#elif defined(__arm__) && defined(__ARM_FP)
#define PM_DENORMAL_ARM32 1
#endif

namespace pm {

class DenormalGuard {
 public:
  DenormalGuard() noexcept : saved_(read()) { write(saved_ | flush_bits()); }
  ~DenormalGuard() noexcept { write(saved_); }
  DenormalGuard(const DenormalGuard&) = delete;
  DenormalGuard& operator=(const DenormalGuard&) = delete;

  /// True if the current thread flushes denormals.
  static bool active() noexcept { return (read() & flush_bits()) == flush_bits() && flush_bits() != 0; }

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

  static std::uint64_t read() noexcept {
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

  static void write(std::uint64_t v) noexcept {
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

  std::uint64_t saved_;
};

}  // namespace pm
