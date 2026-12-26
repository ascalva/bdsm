#pragma once
// -- Output / RealFft: eight signals at a time into their frequencies and back ------------------------------
// OBJECT:    RealFft<T>, the discrete Fourier transform of n real samples and its inverse, for kLanes = 8
//            signals side by side, and that of n/2 complex samples; n a power of two or three times one. The
//            tables of one length, ready to use.
// INVARIANT: inverse(forward(x)) is x to rounding; every signal's result is that of the plain algorithm on
//            that signal alone, bit for bit, whatever the other seven are, however wide the machine's vectors
//            and into however many pieces the work is cut; the transforms never allocate, lock or call the
//            system (BDSM_NONBLOCKING), and write only to what they are given.
// ENFORCED:  test: test_real_fft.cpp's "every bin is the direct sum's, to the bound that rounding obeys",
//            "there and back again", "a signal's result does not depend on its neighbours", "a vector's
//            width changes no bit" and "a transform in pieces gives the same bits"; static: BDSM_NONBLOCKING,
//            by -Werror=function-effects in the tests where the compiler has it.
// SEE:       ADR-0007 4.4 and 8 (what the microphones need it for, and why it is written here);
//            simd/simd.hpp (the vectors); fp.hpp (fmadd's rounding); C. Van Loan, Computational Frameworks
//            for the Fast Fourier Transform, 1.7 (Stockham's order).
//
// What it is for. A microphone's sound is the force on the bridges filtered by long responses. A filter of
// thousands of samples is cheap in the frequencies: transform a block of the input, multiply bin by bin,
// transform back. The microphones take in some 176 signals at once, so the transform works on eight of them
// side by side: number l of each group of eight belongs to signal l, its lane.
//
// The definition. For real samples x[t], t = 0 .. n - 1,
//
//   X[k] = sum_t x[t] e^(-2 pi i k t / n),   k = 0 .. n/2          forward()
//   x[t] = (1/n) sum_{k=0}^{n-1} X[k] e^(+2 pi i k t / n)          inverse(), with X[n - k] = conj X[k]
//
// The bins above n/2 are the conjugates of those below, because x is real, so nobody stores them.
//
// Half the work, because the samples are real. Take the even samples as real parts and the odd ones as
// imaginary parts of h = n/2 complex numbers, z[t] = x[2t] + i x[2t+1]. Their transform Z holds both halves,
// E of the even samples and O of the odd ones, which come apart by symmetry, and X follows:
//
//   E[k] = (Z[k] + conj Z[h-k]) / 2       O[k] = (Z[k] - conj Z[h-k]) / (2i)
//   X[k] = E[k] + u^k O[k]                X[h-k] = conj(E[k] - u^k O[k])          u = e^(-2 pi i / n)
//
// So one pass over k = 0 .. h/2 gives all bins. inverse() does the same steps backwards.
//
// The complex transform of h numbers. Its sum splits into four sums of a quarter of the length, and each of
// those again: log4(h) passes, h/4 small transforms of four numbers in each ("butterflies"). What is left
// when no four divides the length is a pass of threes, if h has a three in it, and one of pairs. In the pass
// where transforms of length m = 4 m' are left to do and s = h/m are interleaved, with w = e^(-2 pi i / m)
// and p = 0 .. m'-1, q = 0 .. s-1:
//
//   a_j = source[s (p + j m') + q],  j = 0 .. 3
//   target[s (4p)     + q] =           (a0 + a2) +   (a1 + a3)
//   target[s (4p + 1) + q] = w^p     ( (a0 - a2) - i (a1 - a3) )
//   target[s (4p + 2) + q] = w^(2p)  ( (a0 + a2) -   (a1 + a3) )
//   target[s (4p + 3) + q] = w^(3p)  ( (a0 - a2) + i (a1 - a3) )
//
// and in the pass of threes, m = 3 m', b = a1 + a2, d = (a1 - a2) sqrt(3)/2:
//
//   target[s (3p)     + q] =         a0 + b
//   target[s (3p + 1) + q] = w^p   ( a0 - b/2 - i d )
//   target[s (3p + 2) + q] = w^(2p)( a0 - b/2 + i d )
//
// This is Stockham's order. It goes to and fro between two arrays and needs no sorting of its input or
// output, which the usual form in one array does, at a jump to a far place for every number.
//
// Memory. Signals lie sample by sample, x[t * 8 + l]; spectra as two arrays, real and imaginary parts,
// re[k * 8 + l]. A transform needs work() numbers of scratch space from its caller, so one RealFft serves any
// number of threads at once, each with a scratch of its own.
//
// In pieces. A long transform takes a processor a tenth of a millisecond, and who shares a round of work
// among several threads wants shorter pieces. So a transform can be done step by step: each pass is a step,
// and so is what makes two halves of a spectrum or one spectrum of two halves. Within a step the small
// transforms don't touch each other: any stretch of them can be done by itself, in any order and on any
// thread, once all of the step before is done. What stands between two steps is in the scratch space.
//
// Bits. Within a lane it is all scalar arithmetic: sums, differences and products with fmadd as fp.hpp has
// it. The vectors only do several lanes at once, so their width changes nothing.
//
// Why threes too. The microphones' tables are made with transforms of some hundred numbers, thousands of them
// for each; with powers of two alone their lengths would have to be a third longer than they need be.
//
// Why not a library. DESIGN.md allows the core no dependency, the system's transform is Apple's alone, and
// its results may change with the system's version. Two hundred lines settle it.
//
// Not here: the filters themselves (mic_filters.hpp).

#include <bit>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm::output {

/// The transform of `size()` real samples of eight signals at once (the overview above). A plain object with
/// two tables in the arena that init() was given. init() at plan time; the transforms are const and real-time
/// safe, and may run on several threads at a time, each with its own work space.
///
/// W, the lanes that one vector holds, is there for the test that compares widths; leave it alone.
template <class T, int W = simd::chunk_width<T, 8>()>
class RealFft {
 public:
  static constexpr int kLanes = 8;       ///< signals that one call transforms
  static constexpr int kLeast = 8;       ///< the shortest transform, in samples
  static constexpr int kMost = 1 << 16;  ///< the longest

  // -- Plan time --------------------------------------------------------------------------------------------

  /// Whether a transform of n samples exists: a power of two, or three times one, from kLeast to kMost.
  [[nodiscard]] static constexpr bool possible(int n) noexcept {
    if (n < kLeast || n > kMost) return false;
    return std::has_single_bit(static_cast<unsigned>(n % 3 == 0 ? n / 3 : n));
  }
  /// The bytes of arena that init(arena, n) takes.
  [[nodiscard]] static constexpr std::size_t required_bytes(int n) noexcept {
    return Arena::bytes_for<T>(2 * static_cast<std::size_t>(n / 2)) +
           Arena::bytes_for<T>(2 * static_cast<std::size_t>(n / 4 + 1));
  }
  /// Makes the tables for n samples. invalid_argument if there is no such transform (possible()),
  /// out_of_memory if the arena is too small; then the object is as it was.
  Status init(Arena& arena, int n) noexcept {
    if (!possible(n)) return Status::invalid_argument;
    const auto turn = arena.alloc<T>(2 * static_cast<std::size_t>(n / 2));
    const auto part = arena.alloc<T>(2 * static_cast<std::size_t>(n / 4 + 1));
    if (arena.failed()) return Status::out_of_memory;
    fill(turn, n / 2);
    fill(part, n);
    turn_ = turn.data();
    part_ = part.data();
    n_ = n;
    passes_ = 0;
    for (int m = n / 2, s = 1; m > 1;) {
      const int radix = m % 4 == 0 ? 4 : m % 3 == 0 ? 3 : 2;
      m /= radix;
      pass_[passes_++] = {radix, m, s};
      s *= radix;
    }
    return Status::ok;
  }

  /// Samples in a transform; 0 before init().
  [[nodiscard]] int size() const noexcept { return n_; }
  /// Bins in a spectrum, n/2 + 1.
  [[nodiscard]] int bins() const noexcept { return n_ / 2 + 1; }
  /// How many numbers of scratch space forward() and inverse() need.
  [[nodiscard]] std::size_t work() const noexcept { return 2 * static_cast<std::size_t>(n_) * kLanes; }

  // -- Per block, on the audio thread -----------------------------------------------------------------------

  /// x[t * 8 + l], t = 0 .. n - 1, into re and im [k * 8 + l], k = 0 .. n/2. `work` is room for work()
  /// numbers. The four ranges do not overlap. Real-time safe.
  void forward(const T* BDSM_RESTRICT x, T* BDSM_RESTRICT re, T* BDSM_RESTRICT im,
               T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    forward(x, Spectrum<Packed>{re, im, {}, bins()}, work);
  }
  /// The inverse: re and im [k * 8 + l], k = 0 .. n/2, into x[t * 8 + l], scaled by 1/n. The imaginary parts
  /// of the bins 0 and n/2 belong to no real signal and count as 0 only if they are. `work` as in forward();
  /// no overlap. Real-time safe.
  void inverse(const T* BDSM_RESTRICT re, const T* BDSM_RESTRICT im, T* BDSM_RESTRICT x,
               T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < inverse_steps(); ++i) inverse_step(i, 0, inverse_things(i), re, im, x, work);
  }

  // -- The same in pieces (the overview) --------------------------------------------------------------------

  /// Where a spectrum goes: the eight real parts of bin k to re[where(k) + l], its imaginary ones to
  /// im[where(k) + l]. Only the first `bins` bins are written.
  template <class Where>
  struct Spectrum {
    T *re, *im;   ///< where(k) counts from here
    Where where;  ///< std::ptrdiff_t(int k): another place for each bin
    int bins;     ///< 1 to n/2 + 1
  };
  /// `where` for bins that lie side by side.
  struct Packed {
    /// Bin k is the k-th group of eight.
    BDSM_ALWAYS_INLINE constexpr std::ptrdiff_t operator()(int k) const noexcept BDSM_NONBLOCKING {
      return at(k);
    }
  };

  /// forward() into any place.
  template <class Where>
  void forward(const T* BDSM_RESTRICT x, const Spectrum<Where>& to,
               T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < forward_steps(); ++i) forward_step(i, 0, forward_things(i, to.bins), x, to, work);
  }
  /// How many steps forward() has.
  [[nodiscard]] int forward_steps() const noexcept BDSM_NONBLOCKING { return passes_ + 1; }
  /// Of how many things step i consists, if only the first `bins` bins are wanted.
  [[nodiscard]] int forward_things(int i, int bins) const noexcept BDSM_NONBLOCKING {
    const int pairs = n_ / 4 + 1;  // of a bin and its mirror image
    return i < passes_ ? cuts(i) : bins < pairs ? bins : pairs;
  }
  /// The things first .. last - 1 of step i. x, `to` and `work` are the same in all of a transform's steps,
  /// and nobody else touches `work` in between.
  template <class Where>
  void forward_step(int i, int first, int last, const T* BDSM_RESTRICT x, const Spectrum<Where>& to,
                    T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    // The even samples are real parts, the odd ones imaginary parts: the first pass reads x with a step of
    // two.
    if (i < passes_)
      pass(i, first, last, x, x + kLanes, 2, work);
    else
      apart(first, last, half(passes_ - 1, work), to);
  }

  /// How many steps inverse() has.
  [[nodiscard]] int inverse_steps() const noexcept BDSM_NONBLOCKING { return passes_ + 2; }
  /// Of how many things step i consists.
  [[nodiscard]] int inverse_things(int i) const noexcept BDSM_NONBLOCKING {
    if (i == 0) return n_ / 4 + 1;
    return i <= passes_ ? cuts(i - 1) : n_ / 2;
  }
  /// The things first .. last - 1 of step i, as in forward_step(). x is written in the first step and in the
  /// last, and read in the second.
  void inverse_step(int i, int first, int last, const T* BDSM_RESTRICT re, const T* BDSM_RESTRICT im,
                    T* BDSM_RESTRICT x, T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    if (i == 0) return together(first, last, re, im, x);
    if (i <= passes_) return pass(i - 1, first, last, x, x + kLanes, 2, work);
    // The conjugate of what the passes give, back into the samples' order.
    const Pair z = half(passes_ - 1, work);
    for (int t = first; t < last; ++t)
      for (int l = 0; l < kLanes; l += W) {
        store(x + 2 * at(t) + l, V::load(z.re + at(t) + l));
        store(x + 2 * at(t) + kLanes + l, neg(V::load(z.im + at(t) + l)));
      }
  }

  /// The transform of h = size() / 2 complex samples of eight signals, re and im [t * 8 + l], in place: bin k
  /// = 0 .. h - 1 at [k * 8 + l], the frequencies above h/2 being those below zero. `work` as in forward();
  /// no overlap. Real-time safe.
  void complex(T* BDSM_RESTRICT re, T* BDSM_RESTRICT im,
               T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < passes_; ++i) pass(i, 0, cuts(i), re, im, 1, work);
    const Pair z = half(passes_ - 1, work);
    const std::ptrdiff_t numbers = at(n_ / 2);
    for (std::ptrdiff_t i = 0; i < numbers; i += W)
      store(re + i, V::load(z.re + i)), store(im + i, V::load(z.im + i));
  }

 private:
  using V = simd::vec<T, W>;

  /// Where a complex array lies: its real and its imaginary parts.
  struct Pair {
    T *re, *im;
  };
  /// One pass of the overview.
  struct Pass {
    int radix;  ///< how many numbers its small transforms have: 4, 3 or 2
    int turns;  ///< m', how many different turns there are
    int apart;  ///< s, how many small transforms have the same one
  };
  /// Which small transforms of a pass: turns p .. p_end - 1, and of each turn numbers q .. q_end - 1.
  struct Some {
    int p, p_end, q, q_end;
  };
  static constexpr int kMostPasses = 8;  ///< h = 32768 = 4^7 * 2

  /// The place of complex number k in an array of them, lane 0.
  static constexpr std::ptrdiff_t at(int k) noexcept { return static_cast<std::ptrdiff_t>(k) * kLanes; }

  /// The real part of (a + i b)(c + i s).
  BDSM_ALWAYS_INLINE static V real(V a, V b, V c, V s) noexcept BDSM_NONBLOCKING {
    return fmadd(neg(b), s, mul(a, c));
  }
  /// Its imaginary part.
  BDSM_ALWAYS_INLINE static V imag(V a, V b, V c, V s) noexcept BDSM_NONBLOCKING {
    return fmadd(b, c, mul(a, s));
  }

  /// w[k] = e^(-2 pi i k / m) as cosine and sine, for as many k as there is room. The angle is folded into
  /// the first eighth of the circle, where both functions are most exact, so that the numbers that ought to
  /// be 0, 1 or equal in size are.
  static void fill(std::span<T> w, int m) noexcept {
    const double unit =
        6.28318530717958647693 / (8.0 * m);  // [rad]: eight of them from one entry to the next
    for (std::size_t i = 0; 2 * i < w.size(); ++i) {
      const int angle = 8 * static_cast<int>(i);  // in units; m of them are an eighth
      const int q = angle / m;                    // the eighth that it lies in, 0 .. 7
      const int fold = q % 2 == 0 ? angle - q * m : (q + 1) * m - angle;  // from the nearest quarter's edge
      const double c0 = std::cos(unit * fold), s0 = std::sin(unit * fold);
      const bool swap = q % 4 == 1 || q % 4 == 2;
      double c = swap ? s0 : c0, s = swap ? c0 : s0;
      if (q >= 2 && q < 6) c = -c;
      if (q >= 4) s = -s;
      w[2 * i] = static_cast<T>(c);
      w[2 * i + 1] = static_cast<T>(-s);
    }
  }

  // -- The passes -------------------------------------------------------------------------------------------

  /// Into how many pieces pass i can be cut: along its turns, or along the small transforms with one turn,
  /// whichever are more.
  [[nodiscard]] int cuts(int i) const noexcept BDSM_NONBLOCKING {
    return pass_[i].turns > pass_[i].apart ? pass_[i].turns : pass_[i].apart;
  }
  /// The half of `work` that pass i writes. They take turns.
  [[nodiscard]] Pair half(int i, T* work) const noexcept BDSM_NONBLOCKING {
    T* const first = work + (i % 2 == 0 ? 0 : at(n_));
    return {first, first + at(n_ / 2)};
  }

  /// The pieces first .. last - 1 of pass i. The first pass reads the h = n/2 numbers at zr and zi, `step`
  /// places apart (in units of eight lanes), every other one what the pass before it has written, one place
  /// apart.
  void pass(int i, int first, int last, const T* zr, const T* zi, int step,
            T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    if (i > 0) {
      const Pair from = half(i - 1, work);
      zr = from.re, zi = from.im, step = 1;
    }
    const Pair to = half(i, work);
    const Pass& its = pass_[i];
    const Some some =
        its.turns > its.apart ? Some{first, last, 0, its.apart} : Some{0, its.turns, first, last};
    if (its.radix == 4) return fours(zr, zi, step, to, its.turns, its.apart, some);
    if (its.radix == 3) return threes(zr, zi, step, to, its.turns, its.apart, some);
    twos(zr, zi, step, to, its.apart, some);
  }

  /// The two halves of a real signal's spectrum apart, and the bins from them, k and h - k together, for k =
  /// first .. last - 1, at most h/2. The mirror image h - k is left out where nobody wants it.
  template <class Where>
  void apart(int first, int last, const Pair& z, const Spectrum<Where>& to) const noexcept BDSM_NONBLOCKING {
    const int alone = n_ / 2 - to.bins + 1;  // the first k whose mirror image is wanted
    const int border = alone < first ? first : alone < last ? alone : last;
    bins_from_halves<false>(first, border, z.re, z.im, to.re, to.im, to.where);
    bins_from_halves<true>(border, last, z.re, z.im, to.re, to.im, to.where);
  }
  /// apart() for a stretch of k where the mirror images are wanted (Both), or for one where they are not.
  template <bool Both, class Where>
  BDSM_ALWAYS_INLINE void bins_from_halves(int first, int last, const T* BDSM_RESTRICT from_re,
                                           const T* BDSM_RESTRICT from_im, T* BDSM_RESTRICT to_re,
                                           T* BDSM_RESTRICT to_im,
                                           Where where) const noexcept BDSM_NONBLOCKING {
    const int h = n_ / 2;
    const V half = V::broadcast(T(0.5));
    for (int k = first; k < last; ++k) {
      const int j = h - k;
      const std::ptrdiff_t here = at(k), there = at(j == h ? 0 : j);  // Z[h] is Z[0]
      const std::ptrdiff_t its = where(k), image = Both ? where(j) : 0;
      const V c = V::broadcast(part_[2 * k]), s = V::broadcast(part_[2 * k + 1]);
      for (int l = 0; l < kLanes; l += W) {
        const V ar = V::load(from_re + here + l), ai = V::load(from_im + here + l),
                br = V::load(from_re + there + l), bi = V::load(from_im + there + l);
        const V er = mul(add(ar, br), half), ei = mul(sub(ai, bi), half);  // E[k]
        const V pr = mul(add(ai, bi), half), pi = mul(sub(br, ar), half);  // O[k]
        const V tr = real(pr, pi, c, s), ti = imag(pr, pi, c, s);          // u^k O[k]
        store(to_re + its + l, add(er, tr));
        store(to_im + its + l, add(ei, ti));
        if constexpr (Both) {
          store(to_re + image + l, sub(er, tr));
          store(to_im + image + l, sub(ti, ei));
        }
      }
    }
  }

  /// apart() backwards: Z[k] = E[k] + i O[k], for k and h - k together. The passes only know e^(-...), and
  /// the inverse of a transform is the conjugate of the transform of the conjugate, so conj Z goes into x, at
  /// the places from which the first pass reads.
  void together(int first, int last, const T* BDSM_RESTRICT re, const T* BDSM_RESTRICT im,
                T* BDSM_RESTRICT x) const noexcept BDSM_NONBLOCKING {
    const int h = n_ / 2;
    T *const zr = x, *const zi = x + kLanes;
    const V half = V::broadcast(T(0.5) / static_cast<T>(h));
    for (int k = first; k < last; ++k) {
      const int j = h - k;
      const V c = V::broadcast(part_[2 * k]), s = V::broadcast(-part_[2 * k + 1]);  // conj u^k
      for (int l = 0; l < kLanes; l += W) {
        const V ar = V::load(re + at(k) + l), ai = V::load(im + at(k) + l), br = V::load(re + at(j) + l),
                bi = V::load(im + at(j) + l);
        const V er = mul(add(ar, br), half), ei = mul(sub(ai, bi), half);  // E[k] / h
        const V tr = mul(sub(ar, br), half), ti = mul(add(ai, bi), half);  // u^k O[k] / h
        const V pr = real(tr, ti, c, s), pi = imag(tr, ti, c, s);          // O[k] / h
        if (j < h) {
          store(zr + 2 * at(j) + l, add(er, pi));
          store(zi + 2 * at(j) + l, sub(ei, pr));
        }
        store(zr + 2 * at(k) + l, sub(er, pi));
        store(zi + 2 * at(k) + l, neg(add(ei, pr)));
      }
    }
  }

  /// Some small transforms of four numbers in a pass with `quarter` = m' groups that have a turn of their
  /// own, s in each.
  void fours(const T* BDSM_RESTRICT zr, const T* BDSM_RESTRICT zi, int step, Pair to, int quarter, int s,
             Some some) const noexcept BDSM_NONBLOCKING {
    const std::ptrdiff_t next = at(step), far = next * s * quarter, out = at(s);
    for (int p = some.p; p < some.p_end; ++p) {
      // w^p, w^2p, w^3p: w is e^(-2 pi i s / h), so they stand at s p, 2 s p and 3 s p of the table
      const T *t1 = turn_ + 2 * static_cast<std::ptrdiff_t>(s) * p,
              *t2 = turn_ + 4 * static_cast<std::ptrdiff_t>(s) * p,
              *t3 = turn_ + 6 * static_cast<std::ptrdiff_t>(s) * p;
      const V c1 = V::broadcast(t1[0]), s1 = V::broadcast(t1[1]), c2 = V::broadcast(t2[0]),
              s2 = V::broadcast(t2[1]), c3 = V::broadcast(t3[0]), s3 = V::broadcast(t3[1]);
      const T *ar = zr + next * (s * p + some.q), *ai = zi + next * (s * p + some.q);
      T *BDSM_RESTRICT br = to.re + 4 * out * p + at(some.q),
                       *BDSM_RESTRICT bi = to.im + 4 * out * p + at(some.q);
      for (int q = some.q; q < some.q_end; ++q, ar += next, ai += next, br += kLanes, bi += kLanes)
        for (int l = 0; l < kLanes; l += W) {
          const V a0r = V::load(ar + l), a1r = V::load(ar + far + l), a2r = V::load(ar + 2 * far + l),
                  a3r = V::load(ar + 3 * far + l);
          const V a0i = V::load(ai + l), a1i = V::load(ai + far + l), a2i = V::load(ai + 2 * far + l),
                  a3i = V::load(ai + 3 * far + l);
          const V er = add(a0r, a2r), ei = add(a0i, a2i), fr = sub(a0r, a2r), fi = sub(a0i, a2i);
          const V gr = add(a1r, a3r), gi = add(a1i, a3i), ur = sub(a1i, a3i),
                  ui = sub(a3r, a1r);  // u = -i (a1 - a3)
          store(br + l, add(er, gr));
          store(bi + l, add(ei, gi));
          const V xr = add(fr, ur), xi = add(fi, ui), yr = sub(er, gr), yi = sub(ei, gi), vr = sub(fr, ur),
                  vi = sub(fi, ui);
          if (p == 0) {  // no turn: the last pass has nothing but these
            store(br + out + l, xr), store(bi + out + l, xi);
            store(br + 2 * out + l, yr), store(bi + 2 * out + l, yi);
            store(br + 3 * out + l, vr), store(bi + 3 * out + l, vi);
          } else {
            store(br + out + l, real(xr, xi, c1, s1)), store(bi + out + l, imag(xr, xi, c1, s1));
            store(br + 2 * out + l, real(yr, yi, c2, s2)), store(bi + 2 * out + l, imag(yr, yi, c2, s2));
            store(br + 3 * out + l, real(vr, vi, c3, s3)), store(bi + 3 * out + l, imag(vr, vi, c3, s3));
          }
        }
    }
  }

  /// The same with threes, when h has a three in it: `third` = m' groups with a turn of their own, s in each.
  void threes(const T* BDSM_RESTRICT zr, const T* BDSM_RESTRICT zi, int step, Pair to, int third, int s,
              Some some) const noexcept BDSM_NONBLOCKING {
    const std::ptrdiff_t next = at(step), far = next * s * third, out = at(s);
    const V half = V::broadcast(T(0.5)), root = V::broadcast(T(0.86602540378443864676));  // sqrt(3) / 2
    for (int p = some.p; p < some.p_end; ++p) {
      const T *t1 = turn_ + 2 * static_cast<std::ptrdiff_t>(s) * p,
              *t2 = t1 + 2 * static_cast<std::ptrdiff_t>(s) * p;
      const V c1 = V::broadcast(t1[0]), s1 = V::broadcast(t1[1]), c2 = V::broadcast(t2[0]),
              s2 = V::broadcast(t2[1]);
      const T *ar = zr + next * (s * p + some.q), *ai = zi + next * (s * p + some.q);
      T *br = to.re + 3 * out * p + at(some.q), *bi = to.im + 3 * out * p + at(some.q);
      for (int q = some.q; q < some.q_end; ++q, ar += next, ai += next, br += kLanes, bi += kLanes)
        for (int l = 0; l < kLanes; l += W) {
          const V a0r = V::load(ar + l), a1r = V::load(ar + far + l), a2r = V::load(ar + 2 * far + l);
          const V a0i = V::load(ai + l), a1i = V::load(ai + far + l), a2i = V::load(ai + 2 * far + l);
          const V tr = add(a1r, a2r), ti = add(a1i, a2i);
          const V dr = mul(sub(a1r, a2r), root), di = mul(sub(a1i, a2i), root);
          const V er = fmadd(neg(half), tr, a0r), ei = fmadd(neg(half), ti, a0i);
          store(br + l, add(a0r, tr)), store(bi + l, add(a0i, ti));
          const V xr = add(er, di), xi = sub(ei, dr), yr = sub(er, di), yi = add(ei, dr);
          store(br + out + l, real(xr, xi, c1, s1)), store(bi + out + l, imag(xr, xi, c1, s1));
          store(br + 2 * out + l, real(yr, yi, c2, s2)), store(bi + 2 * out + l, imag(yr, yi, c2, s2));
        }
    }
  }

  /// The same with the pairs that are left when h is twice a power of four, or six times one.
  static void twos(const T* BDSM_RESTRICT zr, const T* BDSM_RESTRICT zi, int step, Pair to, int s,
                   Some some) noexcept BDSM_NONBLOCKING {
    const std::ptrdiff_t next = at(step), far = next * s, out = at(s);
    for (int q = some.q; q < some.q_end; ++q)
      for (int l = 0; l < kLanes; l += W) {
        const std::ptrdiff_t a = next * q + l, b = at(q) + l;
        const V ar = V::load(zr + a), ai = V::load(zi + a), cr = V::load(zr + far + a),
                ci = V::load(zi + far + a);
        store(to.re + b, add(ar, cr)), store(to.im + b, add(ai, ci));
        store(to.re + out + b, sub(ar, cr)), store(to.im + out + b, sub(ai, ci));
      }
  }

  int n_ = 0;                    ///< samples in a transform
  int passes_ = 0;               ///< of the complex transform of n/2 numbers
  Pass pass_[kMostPasses] = {};  ///< the first passes_ count
  const T* turn_ = nullptr;      ///< [h][2]: e^(-2 pi i k / h), cosine and sine, for the passes
  const T* part_ = nullptr;      ///< [h/2 + 1][2]: e^(-2 pi i k / n), for the halves of a real signal
};

}  // namespace bdsm::output
