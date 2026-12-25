// The string kernels' range form (core/include/bdsm/resonators/mode_kernels.hpp, "The range form"):
// one string's pass split into mode-range units (the per-mode work over slots [m0, m1)) and
// port-range units (the sums of ports [a0, a1) over every slot), so that several threads may share a
// one- to four-port string's step.
//
// The property: every unit's results are the whole kernel's, bit for bit, signed zeros included (a
// NaN as a NaN), whatever the partition of the slots into whole-chunk ranges and of the ports into
// ranges. It matters because the parallel step must give the serial step's bits whatever the thread
// count (Level 0, ADR-0003 2.1); a range form that differed in one bit for one partition would make
// a render depend on how the plan cut its strings.
//
// The method. A few steps by the whole kernels (free_modes, apply_modes, step_modes) are the
// reference; then the same steps by the range form for each mode partition, its units run back to
// front (any order must do: the ranges are disjoint), and at every pass every port partition, each
// unit into rows of sentinels that it must fill at its own ports only. After every pass the range
// form's store is compared with the whole kernels' element by element (the state, dv, the
// coefficients, the padding and, on blocks with a gap, the gap), and its sums with theirs. No
// tolerance: bit for bit. The cases:
//   - every partition of short strings (up to eight chunks: 128 partitions; 1, 2, 4 and 8 port
//     partitions for one to four ports), and random partitions of long strings (37 chunks); and
//     empty ranges, which do nothing: one partition with empty mode ranges per variant, and an
//     empty port range at every port;
//   - on a layout segment's padded blocks (no tail) and on a bank's own modes, contiguous and
//     blocked, with the scalar tail; with and without each effort kind; the two-pass kernels for one
//     to four ports and the fused apply for one to three; IEEE subnormals and flush-to-zero; float
//     and double; non-finite efforts on a bank's own modes; constructed lanes of -0, so that the
//     whole kernels' sums are -0 on every sum path (the free sums, the two-pass and fused end flows,
//     the next free sums; padded segments with and without padding, banks with and without the
//     scalar tail), counted, where the multiply-add fuses; and lanes that flush-to-zero turns -0 from
//     a sum of two products, fused or not, so that under flush-to-zero the whole kernels' sums are -0
//     on every sum path on every target, those without fast FMA included (x86-64's SSE2 floor, and
//     clang's AVX2 builds on Linux: bdsm/fp.hpp), counted too (RangeValues);
//   - each range kernel against its width-1 instantiation, the scalar reference (the twins: NEON on
//     arm64; on x86-64 this file is also built at AVX2 and FMA as test_mode_ranges_avx2, as
//     test_simd.cpp is; and the scalar backend's build, where the backend's width is 1);
//   - a port-range unit that skips the padding is caught: on constructed lanes of -0 its end flows
//     and its free sums with a known effort are -0 where the padded kernels' are +0 (the P3 plan's
//     mutant M23), where the multiply-add fuses; and, under flush-to-zero, on lanes of -0 that a sum
//     of two products forms, on every target: the end flows (the apply's half of M23) and the free
//     sums with a known effort (the free pass's half).
// Mutants caught here, besides the builders' (artifacts/m3/p3/p3-5k/mutants/): from the range form's
// first adversarial round (artifacts/m3/p3/p3-5k/fix-r1/mutants/), a port-range unit that adds +0.0
// to its sums, turning a -0 into +0, on each sum path (its K4a to K4d), where the multiply-add fuses;
// and, since its second round (artifacts/m3/p3/p3-5k/fix-r2/mutants/), the four without fast FMA too
// (built on arm64 with fp.hpp's fast-FMA macros undefined: x86-64's SSE2-floor arithmetic), caught
// under flush-to-zero by the lanes that flush to -0 (K4a to K4c had survived there).
// Its own file, not test_simd.cpp's: the range form's instantiations (every port count, effort
// kind, addressing and width) doubled test_simd.cpp's compile time; apart, the two compile in
// parallel. They share kernel_fixtures.hpp; the partitions are range_partitions.hpp's, which
// test_string_ranges.cpp runs too.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/simd/simd.hpp"

#include "kernel_fixtures.hpp"
#include "range_partitions.hpp"

namespace {

namespace simd = bdsm::simd;
namespace kernels = bdsm::kernels;

}  // namespace

namespace {

/// Where a range test's columns are and how its units address them (mode_kernels.hpp,
/// "Addressing"): a layout segment's padded blocks, the stride known at compile time and no tail
/// (StringLayout's runs); a bank's own modes on contiguous columns (an arena string); and a layout
/// string's own bank, in blocks with the stride given at run time, here with a gap that no unit may
/// touch; the last two with the scalar tail.
enum class Shape { padded, bank, bank_blocked };

template <class T, int P, Shape S>
struct ShapeOf;

template <class T, int P>
struct ShapeOf<T, P, Shape::padded> {
  static constexpr std::size_t kL = static_cast<std::size_t>(kernels::lanes_for<P>());
  static constexpr std::size_t kStride = kL * (5 + P);
  using Store = BlockedModes<T, P>;
  using Addr = kernels::Blocked<kStride>;
  static constexpr bool kTail = false;
  static Store make(const Modes<T>& m) { return Store(m, kStride); }
  static Addr addr() { return Addr{}; }
  /// The slots a pass runs over: the modes, padded with inert slots to whole chunks.
  static std::size_t slots(std::size_t n) { return pieces_of(n, kL) * kL; }
  static const char* name() { return "padded blocks"; }
};

template <class T, int P>
struct ShapeOf<T, P, Shape::bank> {
  using Store = Modes<T>;
  using Addr = kernels::Contig;
  static constexpr bool kTail = true;
  static Store make(const Modes<T>& m) { return m; }
  static Addr addr() { return Addr{}; }
  static std::size_t slots(std::size_t n) { return n; }
  static const char* name() { return "bank, contiguous"; }
};

template <class T, int P>
struct ShapeOf<T, P, Shape::bank_blocked> {
  static constexpr std::size_t kL = static_cast<std::size_t>(kernels::lanes_for<P>());
  static constexpr std::size_t kStride = kL * (5 + P) + kL;  // a gap of one chunk after each block
  using Store = BlockedModes<T, P>;
  using Addr = kernels::Blocked<>;
  static constexpr bool kTail = true;
  static Store make(const Modes<T>& m) { return Store(m, kStride); }
  static Addr addr() { return Addr{kStride}; }
  static std::size_t slots(std::size_t n) { return n; }
  static const char* name() { return "bank, blocked"; }
};

/// A store's column pointers, as the kernels take them.
template <class T>
struct Cols {
  T* q;
  T* v;
  T* dv;
  const T* ndk;
  const T* ncq;
  const T* y0;
  const T* dsp;
  const T* const* w;
};

template <class T>
Cols<T> cols(Modes<T>& m) {
  return {m.q.data(),   m.v.data(),  m.dv.data(),  m.ndk.data(),
          m.ncq.data(), m.y0.data(), m.dsp.data(), m.weights()};
}
template <class T, int P>
Cols<T> cols(BlockedModes<T, P>& b) {
  return {b.col(0), b.col(1), b.dv.data(), b.col(2), b.col(3), b.col(4), b.dsp.data(), b.weights()};
}

/// The first element where two stores differ (every column, the padding, a gap; dv), or empty. Out
/// of line, as every helper the many variants share: this file's compile time.
template <class T>
BDSM_NOINLINE std::string store_difference(const Modes<T>& a, const Modes<T>& b, Compare how) {
  const std::vector<T> Modes<T>::* columns[] = {&Modes<T>::q,   &Modes<T>::v,  &Modes<T>::dv, &Modes<T>::ndk,
                                                &Modes<T>::ncq, &Modes<T>::y0, &Modes<T>::dsp};
  const char* names[] = {"q", "v", "dv", "ndk", "ncq", "y0", "dsp"};
  for (int c = 0; c < 7; ++c)
    for (std::size_t k = 0; k < (a.*columns[c]).size(); ++k)
      if (!matches((a.*columns[c])[k], (b.*columns[c])[k], how))
        return std::string(names[c]) + "[" + std::to_string(k) + "]";
  for (int p = 0; p < 4; ++p)
    for (std::size_t k = 0; k < a.w[p].size(); ++k)
      if (!matches(a.w[p][k], b.w[p][k], how)) return "w" + std::to_string(p) + "[" + std::to_string(k) + "]";
  return {};
}
template <class T, int P>
BDSM_NOINLINE std::string store_difference(const BlockedModes<T, P>& a, const BlockedModes<T, P>& b,
                                           Compare how) {
  for (std::size_t k = 0; k < a.blocks.size(); ++k)
    if (!matches(a.blocks[k], b.blocks[k], how)) return "blocks[" + std::to_string(k) + "]";
  for (std::size_t k = 0; k < a.dv.size(); ++k)
    if (!matches(a.dv[k], b.dv[k], how)) return "dv[" + std::to_string(k) + "]";
  return {};
}

constexpr double kRowSentinel = -4321.5;

/// The first entry where a port-range unit's rows (out, and out2 when expect2 is not null) differ
/// from the whole kernel's sums at its ports [a0, a1), or hold anything but the sentinel at the other
/// ports; empty if none.
BDSM_NOINLINE std::string row_difference(const double* out, const double* out2, const double* expect,
                                         const double* expect2, int P, int a0, int a1, Compare how) {
  for (int a = 0; a < P; ++a) {
    const bool mine = a >= a0 && a < a1;
    if (mine && !matches(out[a], expect[a], how)) return "out[" + std::to_string(a) + "]";
    if (mine && expect2 != nullptr && !matches(out2[a], expect2[a], how))
      return "out_next[" + std::to_string(a) + "]";
    if (!mine && (!same(out[a], kRowSentinel) || !same(out2[a], kRowSentinel)))
      return "out[" + std::to_string(a) + "], written outside the unit's ports";
  }
  return {};
}

/// What a failing check names: the variant, the partition, the width, the step, the pass and, for a
/// port-range unit, its ports.
struct RangeWhere {
  const char* type = "";
  int ports = 0;
  bool fused = false;
  bool has_x = false;
  bool has_e = false;
  const char* shape = "";
  std::size_t n = 0;
  const char* lanes = "";  // the constructed lanes of -0 (RangeValues), or empty for specials
  bool nonfinite = false;
  const std::vector<Span>* ranges = nullptr;
  int width = 0;
  int step = 0;
  const char* pass = "";
  int a0 = -1;  // a port-range unit's first port, or -1
  int a1 = -1;
};

BDSM_NOINLINE std::string describe(const RangeWhere& w) {
  std::string r;
  if (w.ranges != nullptr)
    for (const Span& x : *w.ranges) r += "[" + std::to_string(x.begin) + "," + std::to_string(x.end) + ")";
  std::string out = std::string(w.type) + " P=" + std::to_string(w.ports) +
                    (w.fused ? " fused" : " two-pass") + " HasX=" + std::to_string(w.has_x) +
                    " HasE=" + std::to_string(w.has_e) + " " + w.shape + " n=" + std::to_string(w.n) +
                    (*w.lanes != 0 ? std::string(" (") + w.lanes + ")" : std::string()) +
                    (w.nonfinite ? " (non-finite)" : "") + " mode ranges " + r +
                    " W=" + std::to_string(w.width) + " step " + std::to_string(w.step) + " " + w.pass;
  if (w.a0 >= 0) out += " ports [" + std::to_string(w.a0) + ", " + std::to_string(w.a1) + ")";
  return out;
}

/// The comparisons of the range tests: every check against the whole kernels, bit for bit; those
/// that differ, in value or only in a zero's sign (a NaN as a NaN), with the first of each.
struct RangeTally {
  long checks = 0;
  long differences = 0;
  long sign_only = 0;
  long partitions = 0;        // mode partitions run, each over every step
  long port_units = 0;        // port-range units checked
  long twins = 0;             // mode partitions also run at width 1
  long variants = 0;          // variants run (check_range_variant)
  long empty_partitions = 0;  // partitions with empty ranges, one per variant
  /// The whole kernels' sums of -0 on the constructed lanes, per sum path: [tail][kind], tail 1 where
  /// the sum ends in the scalar tail (a bank whose n is not a multiple of L), kind 0 the free sums,
  /// 1 the two-pass end flows, 2 the fused end flows, 3 the fused next free sums. A range form that
  /// turned a -0 into +0 on one path (a sum plus +0.0, say) differs from the whole kernels only where
  /// that path's sum is -0, so every path must hold some (check_range_set).
  long negative[2][4] = {};
  /// The same on the lanes that flush-to-zero turns -0 (RangeValues::flushed_end and flushed_free):
  /// under flush-to-zero every path must hold some on every target, fused or not (check_range_set).
  long flushed[2][4] = {};
  std::string first;
  std::string first_sign;
  /// One check: diff(how) names where it differs, or is empty.
  template <class Diff>
  void note(const RangeWhere& where, Diff&& diff) {
    ++checks;
    const std::string bits = diff(Compare::bits);
    if (bits.empty()) return;
    const std::string values = diff(Compare::values);
    if (!values.empty()) {
      ++differences;
      if (first.empty()) first = describe(where) + ": " + values;
    } else {
      ++sign_only;
      if (first_sign.empty()) first_sign = describe(where) + ": " + bits;
    }
  }
};

constexpr int kRangeSteps = 4;

/// The values of a range test. specials: Modes' moderate values with subnormal and signed-zero
/// states (Modes(n, gen, true)) and random efforts. The next two construct lanes of -0 (the kernels'
/// "Padding"; string_layout.hpp, "Zero signs"): every mode with q = +0, c_q = 0 (ncq = -0), y0 = 1
/// and every weight tiny (tiny a normal number whose square, times four, is below half the smallest
/// subnormal), the known efforts -1 and the solved ones +1. The increments and velocities are then
/// small multiples of tiny, exact, and with a fused multiply-add every product of a weight and one of
/// them rounds to a zero of its sign (flush-to-zero flushes it alike):
///   negative_zeros  v = -tiny and no decay (ndk = -0). The free increment is +0, and -P tiny with
///                   the known efforts, which the solved ones cancel exactly: v+ stays -tiny, or
///                   -(P + 1) tiny with the known efforts alone. So the lanes of the end flows and of
///                   the free sums with a known effort are -0 until an inert slot adds its +0 product
///                   (the case "a port-range unit sums the padding: ..." below works it through).
///   negative_free   v = +tiny and decay 1/2 (ndk = -1/2). The free increment is -tiny / 2, so the
///                   free sums without a known effort are -0, padded too (an inert slot adds +0 x -0
///                   to them). v+ is tiny / 2 or (P + 1/2) tiny, and the next increment -v+ / 2, so
///                   the fused apply's next free sums are -0, padded or not; with the known efforts
///                   alone v+ = -(P - 1/2) tiny, and the end flows' lanes are -0.
/// Between them the whole kernels' sums are -0 on every sum path (the free sums, the two-pass and the
/// fused end flows, the next free sums; with the scalar tail and without: check_range_set counts
/// them), so a range form that turned one of those -0 into +0 differs. Unfused (x86-64 without FMA)
/// each of their products rounds to a zero first and a lane that starts at +0 stays +0: none of
/// their sums is -0, with IEEE subnormals or under flush-to-zero.
///
/// The last two make lanes that flush-to-zero turns -0 from a sum of two products, whether the
/// multiply-add fuses or not (min is T's smallest normal number): every mode with q = +0, c_q = 0
/// (ncq = -0), decay 1/2 (ndk = -1/2, so the free increment is -v / 2 and v+ = v / 2, exactly) and
/// y0 = 1; the modes of chunk 0 and chunk 1 (of the kernels' L) with every weight 1, the later ones
/// with every weight +0; zero efforts. On the sums each names below, each lane adds two exact
/// normal products whose sum is a negative subnormal, which flush-to-zero flushes to -0, fused or
/// not, and then the later modes' +0 times a negative value, -0:
///   flushed_end     v = 3 min, -3.5 min, then -3 min: the end flows (two-pass and fused; v+ =
///                   1.5 min, -1.75 min, -1.5 min), whose lanes an inert slot's +0 x +0 turns +0
///                   (check_flushed_lanes works it through);
///   flushed_free    v = -12 min, 12.5 min, then 12 min: the free sums (increments 6 min, -6.25 min,
///                   -6 min), padded too without a known effort (an inert slot adds +0 x -0), and the
///                   fused apply's next free sums (next increments -v+ / 2: 3 min, -3.125 min, -3 min).
/// So under flush-to-zero the whole kernels' sums are -0 on every sum path, with the scalar tail and
/// without, on every target, x86-64's SSE2 floor included (check_range_set counts them apart from
/// the constructed lanes'). With IEEE subnormals these sums are subnormal, not zero.
enum class RangeValues { specials, negative_zeros, negative_free, flushed_end, flushed_free };

/// Whether a construction is one whose lanes flush-to-zero turns -0 (RangeValues).
bool flushed_kind(RangeValues kind) {
  return kind == RangeValues::flushed_end || kind == RangeValues::flushed_free;
}

/// The efforts of one step: x the known (external) efforts, e the solved ones; a kernel reads the
/// first P of each.
template <class T>
struct Efforts {
  T x[4];
  T e[4];
};

/// A tiny normal number whose square, times four, is below half the smallest subnormal.
template <class T>
T range_tiny() {
  using L = std::numeric_limits<T>;
  return std::ldexp(T(1), (L::min_exponent - L::digits) / 2 - 3);
}

/// A range test's starting bank and its steps' efforts, for n modes in chunks of L (the kernels'
/// chunk, lanes_for<P>(), which the flushed constructions follow). nonfinite: an infinite solved
/// effort at step 2 and a NaN known effort at step 3, as a bank's own modes can meet them.
template <class T>
struct RangeCase {
  Modes<T> modes;
  std::vector<Efforts<T>> efforts;

  RangeCase(std::size_t n, std::size_t L, std::uint64_t seed, RangeValues kind, bool nonfinite)
      : modes([&] {
          Values<T> gen(seed);
          return Modes<T>(n, gen, kind == RangeValues::specials);
        }()),
        efforts(kRangeSteps) {
    Values<T> gen(seed + 7919);
    // The constructed lanes of -0 take known efforts -1 and solved ones +1; the flushed ones none, so
    // that their lanes stay sums of two products (RangeValues).
    const bool flushed = flushed_kind(kind);
    for (Efforts<T>& ef : efforts)
      for (int a = 0; a < 4; ++a) {
        ef.x[a] = kind == RangeValues::specials ? gen.in(T(-1), T(1)) : flushed ? T(0) : T(-1);
        ef.e[a] = kind == RangeValues::specials ? gen.in(T(-1), T(1)) : flushed ? T(0) : T(1);
      }
    if (nonfinite) {
      efforts[2].e[0] = std::numeric_limits<T>::infinity();
      efforts[3].x[0] = std::numeric_limits<T>::quiet_NaN();
    }
    if (kind == RangeValues::negative_zeros || kind == RangeValues::negative_free) {
      const bool decay = kind == RangeValues::negative_free;
      for (std::size_t k = 0; k < n; ++k) {
        modes.q[k] = T(0);
        modes.v[k] = decay ? range_tiny<T>() : -range_tiny<T>();
        modes.ndk[k] = decay ? T(-0.5) : -T(0);
        modes.ncq[k] = -T(0);
        modes.y0[k] = T(1);
        for (auto& wa : modes.w) wa[k] = range_tiny<T>();
      }
    }
    if (flushed) {
      // v by chunk (0, 1, later), in units of min (RangeValues); each product with min is exact.
      const T min = std::numeric_limits<T>::min();
      const T end_v[3] = {T(3), T(-3.5), T(-3)};
      const T free_v[3] = {T(-12), T(12.5), T(12)};
      const T* const vs = kind == RangeValues::flushed_end ? end_v : free_v;
      for (std::size_t k = 0; k < n; ++k) {
        const std::size_t chunk = std::min<std::size_t>(k / L, 2);
        modes.q[k] = T(0);
        modes.v[k] = vs[chunk] * min;
        modes.ndk[k] = T(-0.5);
        modes.ncq[k] = -T(0);
        modes.y0[k] = T(1);
        for (auto& wa : modes.w) wa[k] = chunk < 2 ? T(1) : T(0);
      }
    }
  }
};

/// The whole kernels' run of one variant: the store after each pass (two-pass: the free pass and the
/// apply; fused: the apply) and each pass's sums.
template <class Store>
struct WholeTrace {
  std::vector<Store> after_free;
  std::vector<Store> after_apply;
  std::array<double, 4> free_sums[kRangeSteps] = {};
  std::array<double, 4> end_sums[kRangeSteps] = {};
  std::array<double, 4> next_sums[kRangeSteps] = {};
};

// The kernels behind out-of-line calls, so that each instantiation compiles once, not once per
// variant that inlines it (the port-range units do not depend on the effort kinds).
template <class T, int P, bool HasE, bool Tail, int W, class A>
BDSM_NOINLINE void free_whole(std::size_t N, const Cols<T>& c, const T* e, T h, double* out, A addr) {
  kernels::free_modes<T, P, HasE, Tail, W, A>(N, c.dv, c.q, c.v, c.ndk, c.ncq, c.y0, c.w, e, h, out, addr);
}
template <class T, int P, bool HasE, bool Tail, int W, class A>
BDSM_NOINLINE void apply_whole(std::size_t N, const Cols<T>& c, const T* e, T h, double* out, A addr) {
  kernels::apply_modes<T, P, HasE, false, Tail, W, A>(N, c.q, c.v, c.dv, c.y0, c.dsp, c.w, e, h, out, addr);
}
template <class T, int P, bool HasX, bool HasE, bool Tail, int W, class A>
BDSM_NOINLINE void step_whole(std::size_t N, const Cols<T>& c, const T* x, const T* e, T h, double* out_end,
                              double* out_next, A addr) {
  kernels::step_modes<T, P, HasX, HasE, Tail, W, A>(N, c.q, c.v, c.ndk, c.ncq, c.y0, c.w, x, e, h, out_end,
                                                    out_next, addr);
}
template <class T, int P, bool HasE, bool Tail, int W, class A>
BDSM_NOINLINE void free_modes_unit(const Span& r, const Cols<T>& c, const T* e, T h, A addr) {
  kernels::free_mode_range<T, P, HasE, Tail, W, A>(r.begin, r.end, c.dv, c.q, c.v, c.ndk, c.ncq, c.y0, c.w, e,
                                                   h, addr);
}
template <class T, int P, bool HasE, bool Tail, int W, class A>
BDSM_NOINLINE void apply_modes_unit(const Span& r, const Cols<T>& c, const T* e, T h, A addr) {
  kernels::apply_mode_range<T, P, HasE, Tail, W, A>(r.begin, r.end, c.q, c.v, c.dv, c.y0, c.w, e, h, addr);
}
template <class T, int P, bool HasX, bool HasE, bool Tail, int W, class A>
BDSM_NOINLINE void step_modes_unit(const Span& r, const Cols<T>& c, const T* x, const T* e, T h, A addr) {
  kernels::step_mode_range<T, P, HasX, HasE, Tail, W, A>(r.begin, r.end, c.q, c.v, c.ndk, c.ncq, c.y0, c.w, x,
                                                         e, h, addr);
}

/// The three kinds of port-range unit.
enum class PortPass { free, apply, fused };

/// One port-range unit of the given pass: the ports [a0, a1) into out (and the fused apply's next
/// free sums into out2).
template <class T, int P, PortPass K, bool Tail, int W, class A>
BDSM_NOINLINE void port_unit(std::size_t N, int a0, int a1, const Cols<T>& c, T h, double* out, double* out2,
                             A addr) {
  if constexpr (K == PortPass::free) {
    kernels::free_port_range<T, P, Tail, W, A>(N, a0, a1, c.dv, c.w, out, addr);
  } else if constexpr (K == PortPass::apply) {
    kernels::apply_port_range<T, P, Tail, W, A>(N, a0, a1, c.v, c.w, out, addr);
  } else {
    kernels::step_port_range<T, P, Tail, W, A>(N, a0, a1, c.q, c.v, c.ndk, c.ncq, c.w, h, out, out2, addr);
  }
}

/// Every port partition of one pass: each unit run on its own into rows of sentinels, which it must
/// fill at its own ports with the whole kernel's bits and leave alone elsewhere.
template <class T, int P, PortPass K, bool Tail, int W, class A>
BDSM_NOINLINE void check_port_units(std::size_t N, const Cols<T>& c, T h, A addr, const double* expect,
                                    const double* expect2, RangeWhere where, RangeTally& t) {
  for (std::uint64_t mask = 0; mask < (std::uint64_t{1} << (P - 1)); ++mask) {
    for (const Span& r : partition(static_cast<std::size_t>(P), 1, mask)) {
      double out[P];
      double out2[P];
      for (int a = 0; a < P; ++a) out[a] = out2[a] = kRowSentinel;
      where.a0 = static_cast<int>(r.begin);
      where.a1 = static_cast<int>(r.end);
      port_unit<T, P, K, Tail, W>(N, where.a0, where.a1, c, h, out, out2, addr);
      ++t.port_units;
      t.note(where, [&](Compare how) {
        return row_difference(out, out2, expect, expect2, P, where.a0, where.a1, how);
      });
    }
  }
  // An empty port range [a, a), at every a: it writes nothing (the section "The range form").
  for (int a = 0; a <= P; ++a) {
    double out[P];
    double out2[P];
    for (int b = 0; b < P; ++b) out[b] = out2[b] = kRowSentinel;
    where.a0 = where.a1 = a;
    port_unit<T, P, K, Tail, W>(N, a, a, c, h, out, out2, addr);
    ++t.port_units;
    t.note(where, [&](Compare how) { return row_difference(out, out2, expect, expect2, P, a, a, how); });
  }
}

/// One mode partition of one variant, at width W: kRangeSteps steps by the range form from the
/// starting store, each pass's mode-range units back to front, then every port partition of its
/// sums; after every pass the store and the sums against the whole kernels' (the trace).
template <class T, int P, bool Fused, bool HasX, bool HasE, bool Tail, int W, class A, class Store>
BDSM_NOINLINE void run_partition(Store st, std::size_t N, const std::vector<Span>& ranges,
                                 const std::vector<Efforts<T>>& ef, A addr, const WholeTrace<Store>& whole,
                                 RangeWhere where, RangeTally& t) {
  const T h = T(0.5);
  where.width = W;
  for (int s = 0; s < kRangeSteps; ++s) {
    const auto su = static_cast<std::size_t>(s);
    const Cols<T> c = cols(st);
    where.step = s;
    if constexpr (Fused) {
      for (auto r = ranges.rbegin(); r != ranges.rend(); ++r)
        step_modes_unit<T, P, HasX, HasE, Tail, W>(*r, c, ef[su].x, ef[su].e, h, addr);
      where.pass = "fused apply, mode ranges";
      t.note(where, [&](Compare how) { return store_difference(whole.after_apply[su], st, how); });
      where.pass = "fused apply, port ranges";
      check_port_units<T, P, PortPass::fused, Tail, W>(N, c, h, addr, whole.end_sums[s].data(),
                                                       whole.next_sums[s].data(), where, t);
    } else {
      for (auto r = ranges.rbegin(); r != ranges.rend(); ++r)
        free_modes_unit<T, P, HasX, Tail, W>(*r, c, ef[su].x, h, addr);
      where.pass = "free, mode ranges";
      t.note(where, [&](Compare how) { return store_difference(whole.after_free[su], st, how); });
      where.pass = "free, port ranges";
      check_port_units<T, P, PortPass::free, Tail, W>(N, c, h, addr, whole.free_sums[s].data(), nullptr,
                                                      where, t);
      for (auto r = ranges.rbegin(); r != ranges.rend(); ++r)
        apply_modes_unit<T, P, HasE, Tail, W>(*r, c, ef[su].e, h, addr);
      where.pass = "apply, mode ranges";
      t.note(where, [&](Compare how) { return store_difference(whole.after_apply[su], st, how); });
      where.pass = "apply, port ranges";
      check_port_units<T, P, PortPass::apply, Tail, W>(N, c, h, addr, whole.end_sums[s].data(), nullptr,
                                                       where, t);
    }
  }
}

/// One variant: a P-port string of n modes in shape S, two-pass (the free pass with the known
/// efforts when HasX, the apply with the solved ones when HasE) or fused (the apply with HasX and
/// HasE), kRangeSteps steps by the whole kernels at the backend's width (the reference), then by the
/// range form for every mode partition in masks; with twin, each partition again at width 1.
template <class T, int P, bool Fused, bool HasX, bool HasE, Shape S>
BDSM_NOINLINE void check_range_variant(std::size_t n, std::uint64_t seed, RangeValues kind, bool nonfinite,
                                       const std::vector<std::uint64_t>& masks, bool twin, RangeTally& t) {
  using Sh = ShapeOf<T, P, S>;
  using Store = typename Sh::Store;
  using A = typename Sh::Addr;
  constexpr bool Tail = Sh::kTail;
  constexpr int W = kernels::kWidthFor<T, P>;
  constexpr auto L = static_cast<std::size_t>(kernels::lanes_for<P>());
  const RangeCase<T> rc(n, L, seed, kind, nonfinite);
  const std::size_t N = Sh::slots(n);
  ++t.variants;
  const A addr = Sh::addr();
  const T h = T(0.5);
  // 1. The whole kernels' run: the reference.
  WholeTrace<Store> whole;
  Store st = Sh::make(rc.modes);
  const Store start = st;
  for (int s = 0; s < kRangeSteps; ++s) {
    const Cols<T> c = cols(st);
    const Efforts<T>& ef = rc.efforts[static_cast<std::size_t>(s)];
    if constexpr (Fused) {
      step_whole<T, P, HasX, HasE, Tail, W>(N, c, ef.x, ef.e, h, whole.end_sums[s].data(),
                                            whole.next_sums[s].data(), addr);
    } else {
      free_whole<T, P, HasX, Tail, W>(N, c, ef.x, h, whole.free_sums[s].data(), addr);
      whole.after_free.push_back(st);
      apply_whole<T, P, HasE, Tail, W>(N, c, ef.e, h, whole.end_sums[s].data(), addr);
    }
    whole.after_apply.push_back(st);
  }
  // The whole kernels' sums of -0 on the constructed lanes, per sum path (RangeTally::negative), and
  // on the flushed ones apart (RangeTally::flushed).
  if (kind != RangeValues::specials) {
    const int tail = Tail && N % L != 0 ? 1 : 0;
    long (&count)[2][4] = flushed_kind(kind) ? t.flushed : t.negative;
    const auto negative = [](double x) { return x == 0.0 && std::signbit(x) ? 1 : 0; };
    for (int s = 0; s < kRangeSteps; ++s)
      for (int a = 0; a < P; ++a) {
        if constexpr (Fused) {
          count[tail][2] += negative(whole.end_sums[s][a]);
          count[tail][3] += negative(whole.next_sums[s][a]);
        } else {
          count[tail][0] += negative(whole.free_sums[s][a]);
          count[tail][1] += negative(whole.end_sums[s][a]);
        }
      }
  }
  // 2. The range form, for each mode partition (and at width 1 with twin).
  RangeWhere where;
  where.type = type_name<T>();
  where.ports = P;
  where.fused = Fused;
  where.has_x = HasX;
  where.has_e = HasE;
  where.shape = Sh::name();
  where.n = n;
  where.lanes = kind == RangeValues::negative_zeros  ? "lanes of -0"
                : kind == RangeValues::negative_free ? "free and next lanes of -0"
                : kind == RangeValues::flushed_end   ? "end lanes that flush to -0"
                : kind == RangeValues::flushed_free  ? "free and next lanes that flush to -0"
                                                     : "";
  where.nonfinite = nonfinite;
  for (const std::uint64_t mask : masks) {
    const std::vector<Span> ranges = partition(N, L, mask);
    where.ranges = &ranges;
    ++t.partitions;
    run_partition<T, P, Fused, HasX, HasE, Tail, W>(start, N, ranges, rc.efforts, addr, whole, where, t);
    if (twin) {
      ++t.twins;
      run_partition<T, P, Fused, HasX, HasE, Tail, 1>(start, N, ranges, rc.efforts, addr, whole, where, t);
    }
  }
  // And one partition with empty ranges, which do nothing (the section "The range form"): first, after
  // the first chunk and at the end (where a bank's n need not be a multiple of L).
  const std::size_t one = std::min(L, N);
  const std::vector<Span> empties = {{0, 0}, {0, one}, {one, one}, {one, N}, {N, N}};
  where.ranges = &empties;
  ++t.empty_partitions;
  run_partition<T, P, Fused, HasX, HasE, Tail, W>(start, N, empties, rc.efforts, addr, whole, where, t);
}

/// Every variant of one shape for P ports: the two-pass kernels with and without each effort kind,
/// and for one to three ports the fused step with and without each.
template <class T, int P, Shape S>
void check_range_shape(std::size_t n, const std::vector<std::uint64_t>& masks, std::uint64_t seed,
                       RangeValues kind, bool nonfinite, bool twin, RangeTally& t) {
  check_range_variant<T, P, false, false, false, S>(n, seed + 1, kind, nonfinite, masks, twin, t);
  check_range_variant<T, P, false, false, true, S>(n, seed + 2, kind, nonfinite, masks, twin, t);
  check_range_variant<T, P, false, true, false, S>(n, seed + 3, kind, nonfinite, masks, twin, t);
  check_range_variant<T, P, false, true, true, S>(n, seed + 4, kind, nonfinite, masks, twin, t);
  if constexpr (P <= 3) {
    check_range_variant<T, P, true, false, false, S>(n, seed + 5, kind, nonfinite, masks, twin, t);
    check_range_variant<T, P, true, false, true, S>(n, seed + 6, kind, nonfinite, masks, twin, t);
    check_range_variant<T, P, true, true, false, S>(n, seed + 7, kind, nonfinite, masks, twin, t);
    check_range_variant<T, P, true, true, true, S>(n, seed + 8, kind, nonfinite, masks, twin, t);
  }
}

/// The variants a test case runs.
enum class RangeSet { every, random, twins };

/// Every shape and variant for P ports in one set:
///   every:  every partition of short strings: padded segments of 8 chunks (128 partitions; 3 slots
///           of padding), of 3 chunks and of 2 chunks with no padding; banks (contiguous and
///           blocked) of 7 chunks and a tail (128), of a tail alone, of 2 chunks and a tail and of 3
///           chunks; the same banks of 3 chunks and a tail with non-finite efforts (8); padded
///           segments of 8 chunks of constructed lanes of -0 (128); and the four constructions of
///           lanes of -0 (RangeValues: two where the multiply-add fuses, two that flush-to-zero
///           forms fused or not) on 5 chunks (16 each), with the padding and without it on a padded
///           segment, with the scalar tail and without it on each bank shape, so that every sum path
///           has sums of -0;
///   random: random partitions of long strings, 37 chunks (padded, 3 slots of padding; banks with a
///           tail of 5 mod L): 12 random partitions, the whole range and one range per chunk;
///   twins:  every partition of 5 chunks (padded, with both constructions of lanes of -0 too) and of
///           4 chunks and a tail (banks), each also at width 1;
/// and in each set, per variant, one partition with empty ranges (check_range_variant).
template <class T, int P>
void check_range_ports(RangeSet set, RangeTally& t) {
  constexpr auto L = static_cast<std::size_t>(kernels::lanes_for<P>());
  const auto every = [&](std::size_t slots) { return every_mask(pieces_of(slots, L)); };
  const std::uint64_t seed = 9000 + 100 * static_cast<std::uint64_t>(P);
  switch (set) {
    case RangeSet::every:
      for (const std::size_t n : {8 * L - 3, 3 * L - 1, 2 * L})
        check_range_shape<T, P, Shape::padded>(n, every(n), seed + n, RangeValues::specials, false, false, t);
      for (const std::size_t n : {7 * L + 3, L - 2, 2 * L + 1, 3 * L}) {
        check_range_shape<T, P, Shape::bank>(n, every(n), seed + n, RangeValues::specials, false, false, t);
        check_range_shape<T, P, Shape::bank_blocked>(n, every(n), seed + n, RangeValues::specials, false,
                                                     false, t);
      }
      check_range_shape<T, P, Shape::bank>(3 * L + 2, every(3 * L + 2), seed + 7, RangeValues::specials, true,
                                           false, t);
      check_range_shape<T, P, Shape::bank_blocked>(3 * L + 2, every(3 * L + 2), seed + 7,
                                                   RangeValues::specials, true, false, t);
      check_range_shape<T, P, Shape::padded>(8 * L - 3, every(8 * L - 3), seed + 11,
                                             RangeValues::negative_zeros, false, false, t);
      for (const RangeValues kind : {RangeValues::negative_zeros, RangeValues::negative_free,
                                     RangeValues::flushed_end, RangeValues::flushed_free}) {
        for (const std::size_t n : {5 * L - 3, 5 * L})
          check_range_shape<T, P, Shape::padded>(n, every(n), seed + 41 + n, kind, false, false, t);
        for (const std::size_t n : {4 * L + 3, 5 * L}) {
          check_range_shape<T, P, Shape::bank>(n, every(n), seed + 51 + n, kind, false, false, t);
          check_range_shape<T, P, Shape::bank_blocked>(n, every(n), seed + 61 + n, kind, false, false, t);
        }
      }
      break;
    case RangeSet::random: {
      const std::size_t padded = 37 * L - 3;
      const std::size_t bank = 37 * L + 5 % L;
      check_range_shape<T, P, Shape::padded>(padded, random_masks(pieces_of(padded, L), 12, seed + 1),
                                             seed + 21, RangeValues::specials, false, false, t);
      check_range_shape<T, P, Shape::bank>(bank, random_masks(pieces_of(bank, L), 12, seed + 2), seed + 22,
                                           RangeValues::specials, false, false, t);
      check_range_shape<T, P, Shape::bank_blocked>(bank, random_masks(pieces_of(bank, L), 12, seed + 3),
                                                   seed + 23, RangeValues::specials, false, false, t);
      break;
    }
    case RangeSet::twins:
      check_range_shape<T, P, Shape::padded>(5 * L - 1, every(5 * L - 1), seed + 31, RangeValues::specials,
                                             false, true, t);
      check_range_shape<T, P, Shape::bank>(4 * L + 3, every(4 * L + 3), seed + 32, RangeValues::specials,
                                           false, true, t);
      check_range_shape<T, P, Shape::bank_blocked>(4 * L + 1, every(4 * L + 1), seed + 33,
                                                   RangeValues::specials, false, true, t);
      check_range_shape<T, P, Shape::padded>(5 * L - 1, every(5 * L - 1), seed + 34,
                                             RangeValues::negative_zeros, false, true, t);
      check_range_shape<T, P, Shape::padded>(5 * L - 1, every(5 * L - 1), seed + 35,
                                             RangeValues::negative_free, false, true, t);
      break;
  }
}

/// One set for one type: every port count, every check bit for bit, and the set's partition count.
template <class T>
void check_range_set(RangeSet set, const char* section) {
  RangeTally t;
  check_range_ports<T, 1>(set, t);
  check_range_ports<T, 2>(set, t);
  check_range_ports<T, 3>(set, t);
  check_range_ports<T, 4>(set, t);
  INFO(type_name<T>() << ", " << section << ": " << t.partitions << " mode partitions (" << t.twins
                      << " also at width 1), " << t.port_units << " port-range units, " << t.checks
                      << " checks; " << t.differences << " differ in value"
                      << (t.first.empty() ? std::string() : " (first: " + t.first + ")") << ", "
                      << t.sign_only << " only in the sign of a zero"
                      << (t.first_sign.empty() ? std::string() : " (first: " + t.first_sign + ")")
                      << "; the whole kernels' sums of -0, no tail / tail: free " << t.negative[0][0] << " / "
                      << t.negative[1][0] << ", end " << t.negative[0][1] << " / " << t.negative[1][1]
                      << ", fused end " << t.negative[0][2] << " / " << t.negative[1][2] << ", next "
                      << t.negative[0][3] << " / " << t.negative[1][3]
                      << "; on the lanes that flush to -0: free " << t.flushed[0][0] << " / "
                      << t.flushed[1][0] << ", end " << t.flushed[0][1] << " / " << t.flushed[1][1]
                      << ", fused end " << t.flushed[0][2] << " / " << t.flushed[1][2] << ", next "
                      << t.flushed[0][3] << " / " << t.flushed[1][3]);
  CHECK(t.checks > 0);
  CHECK(t.differences == 0);
  CHECK(t.sign_only == 0);
  // Coverage, so that a loop that ran nothing cannot pass. 28 variants per type: 8 for each of one
  // to three ports, 4 for four. every: per variant 134 padded partitions, 137 per bank shape, 8 per
  // bank shape with non-finite efforts, 128 constructed, and 6 shapes of 16 for each of the four
  // constructions; random: 14 per shape; twins: 16 per shape and 16 for each of the first two
  // constructions, every one also at width 1.
  if (set == RangeSet::every) CHECK(t.partitions == (134 + 2 * 137 + 2 * 8 + 128 + 4 * 6 * 16) * 28);
  if (set == RangeSet::random) CHECK(t.partitions == 3 * 14 * 28);
  if (set == RangeSet::twins) CHECK((t.partitions == 5 * 16 * 28 && t.twins == t.partitions));
  // One partition with empty ranges per variant run.
  CHECK((t.variants > 0 && t.empty_partitions == t.variants));
  // Every sum path, with the scalar tail and without, has whole-kernel sums of -0 on the constructed
  // lanes where the multiply-add fuses, and none where it does not; and on the flushed lanes under
  // flush-to-zero, fused or not, and none with IEEE subnormals, where their sums are subnormal
  // (RangeValues). So a sum path that lost a -0 is caught on every target, under flush-to-zero.
  if (set == RangeSet::every) {
    const bool flush = bdsm::DenormalGuard::active();
    for (int tail = 0; tail < 2; ++tail)
      for (int kind = 0; kind < 4; ++kind) {
        CHECK((bdsm::kFastFma<T> ? t.negative[tail][kind] > 0 : t.negative[tail][kind] == 0));
        CHECK((flush ? t.flushed[tail][kind] > 0 : t.flushed[tail][kind] == 0));
      }
  }
}

}  // namespace

// Claim: on short strings (up to eight chunks) the range form gives the whole kernels' every state, dv
// and sum, bit for bit, in every partition of the slots and of the ports, and every sum path, with
// the scalar tail and without, has whole-kernel sums of -0 that a unit could lose: on the constructed
// lanes where the multiply-add fuses, on the lanes that flush to -0 under flush-to-zero on every
// target. Method: check_range_set's every set (check_range_ports lists its shapes and values): the
// whole kernels' steps, then the units' in each partition, compared after every pass, and the -0
// sums counted per path. Bit for bit: no tolerance.
TEST_CASE("the range form gives the whole kernels' bits in every partition of a short string",
          "[simd][kernels][ranges]") {
  INFO("backend " << simd::to_string(simd::kBackend));
  SECTION("IEEE subnormals") {
    check_range_set<double>(RangeSet::every, "IEEE subnormals");
    check_range_set<float>(RangeSet::every, "IEEE subnormals");
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_range_set<double>(RangeSet::every, "flush-to-zero");
    check_range_set<float>(RangeSet::every, "flush-to-zero");
  }
}

// Claim: the same on long strings (37 chunks), whose partitions are too many to run them all. Method:
// check_range_set's random set, 12 random partitions with the whole range and one range per chunk, on
// each shape. Bit for bit: no tolerance.
TEST_CASE("the range form gives the whole kernels' bits in random partitions of long strings",
          "[simd][kernels][ranges]") {
  INFO("backend " << simd::to_string(simd::kBackend));
  SECTION("IEEE subnormals") {
    check_range_set<double>(RangeSet::random, "IEEE subnormals");
    check_range_set<float>(RangeSet::random, "IEEE subnormals");
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_range_set<double>(RangeSet::random, "flush-to-zero");
    check_range_set<float>(RangeSet::random, "flush-to-zero");
  }
}

// Claim: each range kernel at the backend's width gives its width-1 instantiation's bits, the scalar
// reference (at AVX2's widths in test_mode_ranges_avx2), so a backend changes no bit of the range
// form. Method: check_range_set's twins set, every partition of short strings run at both widths, each
// against the whole kernels. Bit for bit: no tolerance.
TEST_CASE("the range kernels equal their width-1 instantiation, bit for bit", "[simd][kernels][ranges]") {
  constexpr int wd1 = kernels::kWidthFor<double, 1>, wd3 = kernels::kWidthFor<double, 3>;
  constexpr int wf1 = kernels::kWidthFor<float, 1>, wf3 = kernels::kWidthFor<float, 3>;
  INFO("backend " << simd::to_string(simd::kBackend) << ", widths double " << wd1 << "/" << wd3 << ", float "
                  << wf1 << "/" << wf3);
#if defined(BDSM_TEST_SIMD_EXPECT_AVX2)
  // test_mode_ranges_avx2: the twins at AVX2's widths (four doubles, eight floats).
  STATIC_REQUIRE(simd::kBackend == simd::Backend::avx2);
#endif
  SECTION("IEEE subnormals") {
    check_range_set<double>(RangeSet::twins, "IEEE subnormals");
    check_range_set<float>(RangeSet::twins, "IEEE subnormals");
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_range_set<double>(RangeSet::twins, "flush-to-zero");
    check_range_set<float>(RangeSet::twins, "flush-to-zero");
  }
}

namespace {

/// Whether x is +0 (s false) or -0 (s true).
bool zero_of_sign(double x, bool s) { return x == 0.0 && std::signbit(x) == s; }

/// The constructed lanes of -0 (RangeValues::negative_zeros) on a padded segment of n = 2 L + L / 2
/// modes, whose last chunk is half padding, one step with both effort kinds. Worked through: every
/// own mode's free increment is +0 (no decay, q = +0), the known efforts make dv = -P tiny, so each
/// product w dv = -P tiny^2 is below half the smallest subnormal and a fused multiply-add rounds it to
/// -0 (flush-to-zero flushes it to -0 too); the solved efforts cancel dv exactly (+0), so v+ = -tiny
/// and every w v+ is -0 as well. So every lane of the free sums and of the end flows is -0 over the
/// own modes, and the inert slots, whose products are +0 x +0, turn the lanes they fall on +0: the
/// whole padded kernels' sums are +0. Then, for each port: the range form's port-range units over
/// every slot give the whole kernels' +0, bit for bit; the same units over the own modes alone (n
/// slots, with the scalar tail: a unit that skips the padding, the P3 plan's mutant M23) give -0
/// where the multiply-add is fused, so these lanes catch that mutant. Unfused (x86-64 without FMA)
/// each of these products rounds to -0 on its own, with IEEE subnormals or under flush-to-zero, and a
/// lane of +0 stays +0: no lane of -0 forms, and the skipping unit gives +0 too (check_flushed_lanes
/// below makes lanes of -0 that flush-to-zero forms unfused as well). The fused apply's next free sums
/// are +0 either way (the next increment is +0).
template <class T, int P>
void check_padding_lanes(RangeTally& t, long& sums, long& shown) {
  using Sh = ShapeOf<T, P, Shape::padded>;
  using A = typename Sh::Addr;
  constexpr int W = kernels::kWidthFor<T, P>;
  constexpr std::size_t L = Sh::kL;
  const std::size_t n = 2 * L + L / 2;
  const std::size_t N = Sh::slots(n);
  const RangeCase<T> rc(n, L, 4242 + P, RangeValues::negative_zeros, false);
  const Efforts<T>& ef = rc.efforts[0];
  const T h = T(0.5);
  const A addr{};
  RangeWhere where;
  where.type = type_name<T>();
  where.ports = P;
  where.has_x = true;
  where.has_e = true;
  where.shape = Sh::name();
  where.n = n;
  where.lanes = "lanes of -0";
  where.width = W;
  const Span all{0, N};
  // Each port: the whole kernel's padded sum is +0, the range form's equals it, and the sum that
  // skips the padding is -0 where the multiply-add is fused (+0 otherwise).
  const auto judge = [&](const char* pass, const double* whole, const double* range, const double* skip) {
    where.pass = pass;
    for (int a = 0; a < P; ++a) {
      where.a0 = a;
      where.a1 = a + 1;
      t.note(where, [&](Compare how) {
        if (!zero_of_sign(whole[a], false)) return std::string("the padded sum is not +0");
        if (!matches(range[a], whole[a], how)) return std::string("the range form's sum");
        if (!zero_of_sign(skip[a], bdsm::kFastFma<T>)) return std::string("the sum without the padding");
        return std::string();
      });
      ++sums;
      if (zero_of_sign(skip[a], true) && zero_of_sign(whole[a], false)) ++shown;
    }
  };
  {  // The free pass with the known efforts, then the two-pass apply with the solved ones.
    typename Sh::Store whole = Sh::make(rc.modes);
    typename Sh::Store range = whole;
    const Cols<T> cw = cols(whole);
    const Cols<T> cr = cols(range);
    double free_w[P], end_w[P], free_r[P], end_r[P], free_s[P], end_s[P];
    free_whole<T, P, true, false, W>(N, cw, ef.x, h, free_w, addr);
    apply_whole<T, P, true, false, W>(N, cw, ef.e, h, end_w, addr);
    free_modes_unit<T, P, true, false, W>(all, cr, ef.x, h, addr);
    port_unit<T, P, PortPass::free, false, W>(N, 0, P, cr, h, free_r, nullptr, addr);
    port_unit<T, P, PortPass::free, true, W>(n, 0, P, cr, h, free_s, nullptr, addr);
    apply_modes_unit<T, P, true, false, W>(all, cr, ef.e, h, addr);
    port_unit<T, P, PortPass::apply, false, W>(N, 0, P, cr, h, end_r, nullptr, addr);
    port_unit<T, P, PortPass::apply, true, W>(n, 0, P, cr, h, end_s, nullptr, addr);
    where.fused = false;
    judge("free sums with a known effort", free_w, free_r, free_s);
    judge("end flows", end_w, end_r, end_s);
  }
  if constexpr (P <= 3) {  // The fused apply with both effort kinds.
    typename Sh::Store whole = Sh::make(rc.modes);
    typename Sh::Store range = whole;
    const Cols<T> cw = cols(whole);
    const Cols<T> cr = cols(range);
    double end_w[P], next_w[P], end_r[P], next_r[P], end_s[P], next_s[P];
    step_whole<T, P, true, true, false, W>(N, cw, ef.x, ef.e, h, end_w, next_w, addr);
    step_modes_unit<T, P, true, true, false, W>(all, cr, ef.x, ef.e, h, addr);
    port_unit<T, P, PortPass::fused, false, W>(N, 0, P, cr, h, end_r, next_r, addr);
    port_unit<T, P, PortPass::fused, true, W>(n, 0, P, cr, h, end_s, next_s, addr);
    where.fused = true;
    judge("fused apply's end flows", end_w, end_r, end_s);
    where.pass = "fused apply's next free sums";
    for (int a = 0; a < P; ++a) {
      where.a0 = a;
      where.a1 = a + 1;
      t.note(where, [&](Compare how) {
        if (!zero_of_sign(next_w[a], false) || !zero_of_sign(next_s[a], false)) return std::string("not +0");
        return matches(next_r[a], next_w[a], how) ? std::string() : std::string("the range form's sum");
      });
    }
  }
}

template <class T>
void check_padding_lanes_all() {
  RangeTally t;
  long sums = 0;
  long shown = 0;
  check_padding_lanes<T, 1>(t, sums, shown);
  check_padding_lanes<T, 2>(t, sums, shown);
  check_padding_lanes<T, 3>(t, sums, shown);
  check_padding_lanes<T, 4>(t, sums, shown);
  INFO(type_name<T>() << ": " << t.checks << " checks, " << t.differences << " differ in value"
                      << (t.first.empty() ? std::string() : " (first: " + t.first + ")") << ", "
                      << t.sign_only << " only in the sign of a zero"
                      << (t.first_sign.empty() ? std::string() : " (first: " + t.first_sign + ")") << "; "
                      << sums << " padded sums of +0, " << shown << " of them -0 without the padding");
  CHECK(t.checks > 0);
  CHECK(t.differences == 0);
  CHECK(t.sign_only == 0);
  // 2 sums per port for the two passes (4 port counts: 20) and 1 per port for the fused apply (one
  // to three ports: 6); all of them show the padding's +0 where the multiply-add is fused.
  CHECK(sums == 26);
  CHECK(shown == (bdsm::kFastFma<T> ? 26 : 0));
}

/// Lanes of -0 that flush-to-zero forms whether the multiply-add fuses or not (RangeValues'
/// flushed_end and flushed_free), on a padded segment of n = 2 L + L / 2 modes whose last chunk is
/// half padding, one step with zero efforts (min below is T's smallest normal number). Every mode has
/// q = +0, c_q = 0 and decay 1/2 (ncq = -0, ndk = -1/2), so its free increment is -v / 2 and v+ =
/// v / 2, exactly, in the two-pass apply and the fused one. Worked through:
///   - the end flows (flushed_end; the apply's half of the P3 plan's mutant M23): chunk 0 holds v =
///     3 min and every weight 1, chunk 1 v = -3.5 min and every weight 1, chunk 2 v = -3 min and every
///     weight +0. Each lane of the end flows adds w v+ = 1.5 min, then -1.75 min: both products exact
///     and normal, their exact sum -0.25 min subnormal, which flush-to-zero flushes to -0 whether the
///     multiply-add fused or rounded its product first (an unfused build's sum of two rounded
///     products: the route a single tiny product cannot take). Then chunk 2 adds +0 x (-1.5 min) =
///     -0, and an inert slot +0 x +0 = +0;
///   - the free sums with a known effort (flushed_free; the free pass's half of M23): chunk 0 holds
///     v = -12 min, chunk 1 v = 12.5 min, chunk 2 v = 12 min, the weights as above, so the increments
///     are 6 min, -6.25 min and -6 min, and each lane adds 6 min, then -6.25 min, flushed to -0, then
///     +0 x (-6 min) = -0. The kernels' variant with the known efforts' term (HasX), with zero
///     efforts: an own mode's increment is unchanged (y0 times an effort sum of +0, added to a
///     nonzero increment), and an inert slot's is fmadd(+0, +0, -0) = +0 whatever the efforts (its
///     weights, so its effort sum, are +0), so it adds +0 x +0, as with a nonzero effort.
/// Under flush-to-zero the own modes' lanes are all -0 and those that meet an inert slot +0, so the
/// padded sums are +0 and a unit that skipped the padding would give -0 on every target, x86-64's
/// SSE2 floor included. With IEEE subnormals the lanes hold -0.25 min and the padding changes no bit.
/// The two-pass free sums of flushed_end (-1.5 min + 1.75 min, flushed to +0) and its next free sums
/// show nothing (nor would flushed_free's next free sums: an inert slot adds +0 x -0 to them); the
/// range form must give their bits too.
template <class T, int P>
void check_flushed_lanes(RangeTally& t, long& sums, long& shown) {
  using Sh = ShapeOf<T, P, Shape::padded>;
  using A = typename Sh::Addr;
  constexpr int W = kernels::kWidthFor<T, P>;
  constexpr std::size_t L = Sh::kL;
  const std::size_t n = 2 * L + L / 2;
  const std::size_t N = Sh::slots(n);
  const bool flush = bdsm::DenormalGuard::active();
  const RangeCase<T> ends(n, L, 4343 + P, RangeValues::flushed_end, false);
  const RangeCase<T> frees(n, L, 4353 + P, RangeValues::flushed_free, false);
  const T none[4] = {};
  const T h = T(0.5);
  const A addr{};
  RangeWhere where;
  where.type = type_name<T>();
  where.ports = P;
  where.shape = Sh::name();
  where.n = n;
  where.width = W;
  const Span all{0, N};
  // Each port: the range form's sum equals the whole kernel's; flushing, the padded sum is +0 and the
  // sum that skips the padding -0; else both are the same nonzero sum.
  const auto judge = [&](const char* pass, const double* whole, const double* range, const double* skip) {
    where.pass = pass;
    for (int a = 0; a < P; ++a) {
      where.a0 = a;
      where.a1 = a + 1;
      t.note(where, [&](Compare how) {
        if (!matches(range[a], whole[a], how)) return std::string("the range form's sum");
        if (flush && !zero_of_sign(whole[a], false)) return std::string("the padded sum is not +0");
        if (flush && !zero_of_sign(skip[a], true))
          return std::string("the sum without the padding is not -0");
        if (!flush && (whole[a] == 0.0 || !matches(skip[a], whole[a], how)))
          return std::string("with IEEE subnormals: a zero sum, or one the padding changed");
        return std::string();
      });
      ++sums;
      if (zero_of_sign(skip[a], true) && zero_of_sign(whole[a], false)) ++shown;
    }
  };
  const auto same_sums = [&](const char* pass, const double* whole, const double* range) {
    where.pass = pass;
    for (int a = 0; a < P; ++a) {
      where.a0 = a;
      where.a1 = a + 1;
      t.note(where, [&](Compare how) {
        return matches(range[a], whole[a], how) ? std::string() : std::string("the range form's sum");
      });
    }
  };
  where.lanes = "end lanes that flush to -0";
  {  // The end flows: the free pass and the two-pass apply, no effort.
    typename Sh::Store whole = Sh::make(ends.modes);
    typename Sh::Store range = whole;
    const Cols<T> cw = cols(whole);
    const Cols<T> cr = cols(range);
    double free_w[P], end_w[P], free_r[P], end_r[P], end_s[P];
    free_whole<T, P, false, false, W>(N, cw, none, h, free_w, addr);
    apply_whole<T, P, false, false, W>(N, cw, none, h, end_w, addr);
    free_modes_unit<T, P, false, false, W>(all, cr, none, h, addr);
    port_unit<T, P, PortPass::free, false, W>(N, 0, P, cr, h, free_r, nullptr, addr);
    apply_modes_unit<T, P, false, false, W>(all, cr, none, h, addr);
    port_unit<T, P, PortPass::apply, false, W>(N, 0, P, cr, h, end_r, nullptr, addr);
    port_unit<T, P, PortPass::apply, true, W>(n, 0, P, cr, h, end_s, nullptr, addr);
    where.fused = false;
    same_sums("free sums", free_w, free_r);
    judge("end flows", end_w, end_r, end_s);
  }
  if constexpr (P <= 3) {  // The end flows: the fused apply, no effort.
    typename Sh::Store whole = Sh::make(ends.modes);
    typename Sh::Store range = whole;
    const Cols<T> cw = cols(whole);
    const Cols<T> cr = cols(range);
    double end_w[P], next_w[P], end_r[P], next_r[P], end_s[P], next_s[P];
    step_whole<T, P, false, false, false, W>(N, cw, none, none, h, end_w, next_w, addr);
    step_modes_unit<T, P, false, false, false, W>(all, cr, none, none, h, addr);
    port_unit<T, P, PortPass::fused, false, W>(N, 0, P, cr, h, end_r, next_r, addr);
    port_unit<T, P, PortPass::fused, true, W>(n, 0, P, cr, h, end_s, next_s, addr);
    where.fused = true;
    judge("fused apply's end flows", end_w, end_r, end_s);
    same_sums("fused apply's next free sums", next_w, next_r);
  }
  where.lanes = "free lanes that flush to -0";
  {  // The free sums with a known effort: the free pass with the efforts' term, zero efforts.
    typename Sh::Store whole = Sh::make(frees.modes);
    typename Sh::Store range = whole;
    const Cols<T> cw = cols(whole);
    const Cols<T> cr = cols(range);
    const T* const x = frees.efforts[0].x;
    double free_w[P], free_r[P], free_s[P];
    free_whole<T, P, true, false, W>(N, cw, x, h, free_w, addr);
    free_modes_unit<T, P, true, false, W>(all, cr, x, h, addr);
    port_unit<T, P, PortPass::free, false, W>(N, 0, P, cr, h, free_r, nullptr, addr);
    port_unit<T, P, PortPass::free, true, W>(n, 0, P, cr, h, free_s, nullptr, addr);
    where.fused = false;
    where.has_x = true;
    judge("free sums with a known effort", free_w, free_r, free_s);
    where.has_x = false;
  }
}

template <class T>
void check_flushed_lanes_all() {
  RangeTally t;
  long sums = 0;
  long shown = 0;
  check_flushed_lanes<T, 1>(t, sums, shown);
  check_flushed_lanes<T, 2>(t, sums, shown);
  check_flushed_lanes<T, 3>(t, sums, shown);
  check_flushed_lanes<T, 4>(t, sums, shown);
  const bool flush = bdsm::DenormalGuard::active();
  INFO(type_name<T>() << (flush ? ", flushing" : ", IEEE subnormals") << ": " << t.checks << " checks, "
                      << t.differences << " differ in value"
                      << (t.first.empty() ? std::string() : " (first: " + t.first + ")") << ", "
                      << t.sign_only << " only in the sign of a zero"
                      << (t.first_sign.empty() ? std::string() : " (first: " + t.first_sign + ")") << "; "
                      << sums << " end flows and free sums with a known effort, " << shown
                      << " of them +0 padded and -0 without the padding");
  CHECK(t.checks > 0);
  CHECK(t.differences == 0);
  CHECK(t.sign_only == 0);
  // One end flow per port, two-pass (4 port counts: 10) and fused (one to three ports: 6), and one
  // free sum with a known effort per port (10); flushing, all of them show the padding's +0 on every
  // target, fused or not.
  CHECK(sums == 26);
  CHECK(shown == (flush ? 26 : 0));
}

}  // namespace

// Claim: a port-range unit sums a padded segment's inert slots, as the run kernels do, and a unit that
// skipped them would be seen: its sums would be -0 where the padded ones are +0 (the P3 plan's M23).
// Method: check_padding_lanes (constructed lanes of -0, shown where the multiply-add fuses) and
// check_flushed_lanes (lanes that flush to -0: the end flows and the free sums with a known effort,
// shown under flush-to-zero on every target), each comparing the whole kernels' padded sums, the range
// form's, and the range form's over the own modes alone. Bit for bit: no tolerance.
TEST_CASE("a port-range unit sums the padding: constructed lanes of -0 show the inert slots' +0",
          "[simd][kernels][ranges][padding]") {
  INFO("backend " << simd::to_string(simd::kBackend) << "; fast FMA: float "
                  << bdsm::kFastFma<float> << ", double " << bdsm::kFastFma<double>);
  SECTION("IEEE subnormals") {
    check_padding_lanes_all<double>();
    check_padding_lanes_all<float>();
    check_flushed_lanes_all<double>();
    check_flushed_lanes_all<float>();
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_padding_lanes_all<double>();
    check_padding_lanes_all<float>();
    check_flushed_lanes_all<double>();
    check_flushed_lanes_all<float>();
  }
}
