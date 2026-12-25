#pragma once
// Verification only (scripts/level0, ADR-0003 2.1's Level 0): scripts/level0/make_patch.py adds
// this header as bdsm/rt/kernel_digest.hpp, with a hook at each string-kernel call site. With
// BDSM_KERNEL_DIGEST defined, every string-kernel pass (StringLayout's segments: their modes alone,
// and whether their padding is inert; ModalBank's fused passes and its generic ones, a board's)
// hashes the state and flows it wrote: FNV-1a over their bits (each product's high half folded
// into its low half: word() below), then a finalizer, the state
// columns read through their accessors mode by mode, so a block layout hashes the values a
// contiguous one does, in the same order. The process adds the passes' hashes (mod 2^64, so the
// digest does not depend on the order of the passes, which Catch2 shuffles across the test cases
// of one process, and on threads in any order), and writes "<passes> <sum> <raw sum> <zero sum>"
// to the file BDSM_KERNEL_DIGEST_FILE names when it exits. The four accumulators are atomics, added
// to with relaxed fetch_add: a sum mod 2^64 is the same in any order, so a test whose passes run
// on several threads (P3's executor, ADR-0003 5) gets the digest a serial run gets, and the hook
// adds no data race for ThreadSanitizer to report. Two builds whose kernels make the same
// arithmetic give the same digest for every test. The sum counts a NaN as one value whatever its
// sign and payload; the raw sum hashes every bit, a NaN's sign and payload included (no source
// form pins them: simd.hpp's "Bits"), so digests.py can tell a difference in NaN bits alone from
// any other. Signed zeros count as different in both; the zero sum hashes every zero as +0 and
// every NaN as one value, so it tells a difference in zero signs alone from one in value (a
// Level-1 step of signed zeros, docs/PROGRESS.md, P5b). Without BDSM_KERNEL_DIGEST the macro is
// empty and this header adds nothing.

#if defined(BDSM_KERNEL_DIGEST)

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

#include "bdsm/config.hpp"

namespace bdsm::kernel_digest {

inline std::atomic<std::uint64_t> g_sum{0};
inline std::atomic<std::uint64_t> g_raw{0};
inline std::atomic<std::uint64_t> g_zero{0};
inline std::atomic<std::uint64_t> g_passes{0};
static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "the hook runs inside nonblocking kernels");

/// One word into h: FNV-1a's step, then the high half folded into the low half. FNV-1a alone
/// carries a difference only toward the high bits, so one in the sign bit alone stayed there and
/// two in one pass cancelled: two zeros whose signs alone differ, or x and -x with a zero, hashed
/// alike (found in P3.1). The fold sends it down, and the next word's product spreads it.
inline void word(std::uint64_t& h, std::uint64_t x) noexcept BDSM_NONBLOCKING {
  h = (h ^ x) * 0x100000001b3ull;
  h ^= h >> 32;
}

/// Hashes c[first], ..., c[first + n - 1] (a pointer, or a ModeColumn) into h with every NaN
/// as one value, into raw with every bit, and into zero with every NaN as one value and every
/// zero as +0.
template <class C>
inline void values(std::uint64_t& h, std::uint64_t& raw, std::uint64_t& zero, const C& c, std::size_t first,
                   std::size_t n) noexcept BDSM_NONBLOCKING {
  if constexpr (std::is_pointer_v<C>) {
    if (c == nullptr) return;
  }
  using T = std::remove_cvref_t<decltype(c[0])>;
  for (std::size_t i = 0; i < n; ++i) {
    const T x = c[first + i];
    std::uint64_t bits = 0;
    if constexpr (sizeof(T) == 8) {
      bits = std::bit_cast<std::uint64_t>(x);
    } else {
      bits = std::bit_cast<std::uint32_t>(x);
    }
    word(h, x != x ? 0x7ff8000000000000ull : bits);
    word(raw, bits);
    // A zero told by its bits, read back through a volatile so that the compiler cannot turn the
    // test into x == 0, which under flush-to-zero holds for a subnormal too.
    volatile std::uint64_t vbits = bits;
    const std::uint64_t magnitude = vbits << (sizeof(T) == 8 ? 1 : 33);
    word(zero, x != x ? 0x7ff8000000000000ull : magnitude == 0 ? 0 : bits);
  }
}

/// splitmix64's finalizer, so that sums of nearby hashes stay apart.
inline std::uint64_t finalize(std::uint64_t h) noexcept BDSM_NONBLOCKING {
  h ^= h >> 31;
  h *= 0xbf58476d1ce4e5b9ull;
  h ^= h >> 27;
  return h;
}

/// q, v and dv: pointers or ModeColumns, read at [first, last).
template <class Q, class V, class D>
inline void fold(int site, std::size_t first, std::size_t last, const Q& q, const V& v, const D& dv,
                 const double* r1, int n1, const double* r2, int n2, const double* r3,
                 int n3) noexcept BDSM_NONBLOCKING {
  std::uint64_t h = 0xcbf29ce484222325ull;
  word(h, static_cast<std::uint64_t>(site));
  word(h, static_cast<std::uint64_t>(last - first));
  std::uint64_t raw = h;
  std::uint64_t zero = h;
  values(h, raw, zero, q, first, last - first);
  values(h, raw, zero, v, first, last - first);
  values(h, raw, zero, dv, first, last - first);
  values(h, raw, zero, r1, 0, static_cast<std::size_t>(n1));
  values(h, raw, zero, r2, 0, static_cast<std::size_t>(n2));
  values(h, raw, zero, r3, 0, static_cast<std::size_t>(n3));
  g_sum.fetch_add(finalize(h), std::memory_order_relaxed);
  g_raw.fetch_add(finalize(raw), std::memory_order_relaxed);
  g_zero.fetch_add(finalize(zero), std::memory_order_relaxed);
  g_passes.fetch_add(1, std::memory_order_relaxed);
}

/// A segment's padding [first, last): one fold (site 7) of whether every q and v there is +0 (1 if
/// so, 0 if not), so that layouts padded to different lengths compare (sites 1 and 2 hash the
/// segment's modes alone).
template <class Q, class V>
inline void inert(std::size_t first, std::size_t last, const Q& q, const V& v) noexcept BDSM_NONBLOCKING {
  double ok = 1.0;
  for (std::size_t k = first; k < last; ++k)
    if (std::bit_cast<std::uint64_t>(static_cast<double>(q[k])) != 0 ||
        std::bit_cast<std::uint64_t>(static_cast<double>(v[k])) != 0)
      ok = 0.0;
  const double* const none = nullptr;
  fold(7, 0, 0, none, none, none, &ok, 1, nullptr, 0, nullptr, 0);
}
struct Writer {
  ~Writer() {
    const char* path = std::getenv("BDSM_KERNEL_DIGEST_FILE");
    if (path == nullptr) return;
    if (std::FILE* f = std::fopen(path, "w")) {
      // At exit every thread that ran a pass has been joined: relaxed loads see every addition.
      std::fprintf(f, "%llu %016llx %016llx %016llx\n",
                   static_cast<unsigned long long>(g_passes.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(g_sum.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(g_raw.load(std::memory_order_relaxed)),
                   static_cast<unsigned long long>(g_zero.load(std::memory_order_relaxed)));
      std::fclose(f);
    }
  }
};
inline Writer g_writer;

}  // namespace bdsm::kernel_digest

#define BDSM_KERNEL_DIGEST_FOLD(...) ::bdsm::kernel_digest::fold(__VA_ARGS__)
#define BDSM_KERNEL_DIGEST_INERT(...) ::bdsm::kernel_digest::inert(__VA_ARGS__)
#else
#define BDSM_KERNEL_DIGEST_FOLD(...) ((void)0)
#define BDSM_KERNEL_DIGEST_INERT(...) ((void)0)
#endif
