#pragma once
// -- Output / RealFft: eight signals at a time into their frequencies and back ------------------------------
// OBJECT:    RealFft<T>, the discrete Fourier transform of n real samples and its inverse, for kLanes = 8
//            signals side by side, and that of n/2 complex samples; n a power of two or three times one. The
//            tables of one length, ready to use.
// INVARIANT: inverse(forward(x)) is x to rounding; every signal's result is that of the plain algorithm on
//            that signal alone, bit for bit, whatever the other seven are and however wide the machine's
//            vectors; the operations run in one fixed order; the transforms never allocate, lock or call the
//            system (BDSM_NONBLOCKING), and write only to what they are given.
// ENFORCED:  test: test_real_fft.cpp's "every bin is the direct sum's, to the bound that rounding obeys",
//            "there and back again", "a signal's result does not depend on its neighbours" and "a vector's
//            width changes no bit"; static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests where
//            the compiler has it.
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
    // 1. The even samples as real parts, the odd ones as imaginary parts: the first pass reads x with a
    //    step of two.
    const Pair z = passes(x, x + kLanes, 2, work);
    // 2. The two halves apart, and the bins from them, k and h - k together.
    const int h = n_ / 2;
    const V half = V::broadcast(T(0.5));
    for (int k = 0; k <= h / 2; ++k) {
      const int j = h - k;
      const T *zr = z.re + at(k), *zi = z.im + at(k);
      const T *yr = z.re + at(j == h ? 0 : j), *yi = z.im + at(j == h ? 0 : j);  // Z[h] is Z[0]
      const V c = V::broadcast(part_[2 * k]), s = V::broadcast(part_[2 * k + 1]);
      for (int l = 0; l < kLanes; l += W) {
        const V ar = V::load(zr + l), ai = V::load(zi + l), br = V::load(yr + l), bi = V::load(yi + l);
        const V er = mul(add(ar, br), half), ei = mul(sub(ai, bi), half);  // E[k]
        const V pr = mul(add(ai, bi), half), pi = mul(sub(br, ar), half);  // O[k]
        const V tr = real(pr, pi, c, s), ti = imag(pr, pi, c, s);          // u^k O[k]
        store(re + at(k) + l, add(er, tr));
        store(im + at(k) + l, add(ei, ti));
        store(re + at(j) + l, sub(er, tr));
        store(im + at(j) + l, sub(ti, ei));
      }
    }
  }

  /// The inverse: re and im [k * 8 + l], k = 0 .. n/2, into x[t * 8 + l], scaled by 1/n. The imaginary parts
  /// of the bins 0 and n/2 belong to no real signal and count as 0 only if they are. `work` as in forward();
  /// no overlap. Real-time safe.
  void inverse(const T* BDSM_RESTRICT re, const T* BDSM_RESTRICT im, T* BDSM_RESTRICT x,
               T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    const int h = n_ / 2;
    // 1. forward()'s second step backwards: Z[k] = E[k] + i O[k]. The passes below only know e^(-...), and
    //    the inverse of a transform is the conjugate of the transform of the conjugate, so conj Z goes in.
    T *zr = x, *zi = x + kLanes;  // into x itself, in the places from which the first pass reads
    const V half = V::broadcast(T(0.5) / static_cast<T>(h));
    for (int k = 0; k <= h / 2; ++k) {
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
    // 2. The complex transform, and its conjugate back into the samples' order.
    const Pair z = passes(x, x + kLanes, 2, work);
    for (int t = 0; t < h; ++t)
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
    const Pair z = passes(re, im, 1, work);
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

  /// The complex transform of h = n/2 numbers that lie at zr and zi, `step` places apart (in units of eight
  /// lanes), by the passes of the overview. Returns where in `work` the result lies, one place apart.
  Pair passes(const T* zr, const T* zi, int step, T* BDSM_RESTRICT work) const noexcept BDSM_NONBLOCKING {
    const int h = n_ / 2;
    Pair to{work, work + at(h)}, other{work + 2 * at(h), work + 3 * at(h)};
    int m = h, s = 1;
    while (m > 1) {
      if (m % 4 == 0) {
        fours(zr, zi, step, to, m / 4, s);
        m /= 4, s *= 4;
      } else if (m % 3 == 0) {
        threes(zr, zi, step, to, m / 3, s);  // m is 3 or 6
        m /= 3, s *= 3;
      } else {
        twos(zr, zi, step, to, s);  // only pairs are left: m is 2
        m /= 2, s *= 2;
      }
      zr = to.re, zi = to.im, step = 1;
      const Pair done = to;
      to = other, other = done;
    }
    return other;
  }

  /// One pass of small transforms of four numbers: `quarter` = m' groups with a turn of their own, s in each.
  void fours(const T* BDSM_RESTRICT zr, const T* BDSM_RESTRICT zi, int step, Pair to, int quarter,
             int s) const noexcept BDSM_NONBLOCKING {
    const std::ptrdiff_t next = at(step), far = next * s * quarter, out = at(s);
    for (int p = 0; p < quarter; ++p) {
      // w^p, w^2p, w^3p: w is e^(-2 pi i s / h), so they stand at s p, 2 s p and 3 s p of the table
      const T *t1 = turn_ + 2 * static_cast<std::ptrdiff_t>(s) * p,
              *t2 = turn_ + 4 * static_cast<std::ptrdiff_t>(s) * p,
              *t3 = turn_ + 6 * static_cast<std::ptrdiff_t>(s) * p;
      const V c1 = V::broadcast(t1[0]), s1 = V::broadcast(t1[1]), c2 = V::broadcast(t2[0]),
              s2 = V::broadcast(t2[1]), c3 = V::broadcast(t3[0]), s3 = V::broadcast(t3[1]);
      const T *ar = zr + next * s * p, *ai = zi + next * s * p;
      T *BDSM_RESTRICT br = to.re + 4 * out * p, *BDSM_RESTRICT bi = to.im + 4 * out * p;
      for (int q = 0; q < s; ++q, ar += next, ai += next, br += kLanes, bi += kLanes)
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

  /// The pass of threes, when h has a three in it: `third` = m' groups with a turn of their own, s in each.
  void threes(const T* BDSM_RESTRICT zr, const T* BDSM_RESTRICT zi, int step, Pair to, int third,
              int s) const noexcept BDSM_NONBLOCKING {
    const std::ptrdiff_t next = at(step), far = next * s * third, out = at(s);
    const V half = V::broadcast(T(0.5)), root = V::broadcast(T(0.86602540378443864676));  // sqrt(3) / 2
    for (int p = 0; p < third; ++p) {
      const T *t1 = turn_ + 2 * static_cast<std::ptrdiff_t>(s) * p,
              *t2 = t1 + 2 * static_cast<std::ptrdiff_t>(s) * p;
      const V c1 = V::broadcast(t1[0]), s1 = V::broadcast(t1[1]), c2 = V::broadcast(t2[0]),
              s2 = V::broadcast(t2[1]);
      const T *ar = zr + next * s * p, *ai = zi + next * s * p;
      T *br = to.re + 3 * out * p, *bi = to.im + 3 * out * p;
      for (int q = 0; q < s; ++q, ar += next, ai += next, br += kLanes, bi += kLanes)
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

  /// The pass of pairs that is left when h is twice a power of four, or six times one.
  static void twos(const T* BDSM_RESTRICT zr, const T* BDSM_RESTRICT zi, int step, Pair to,
                   int s) noexcept BDSM_NONBLOCKING {
    const std::ptrdiff_t next = at(step), far = next * s, out = at(s);
    for (int q = 0; q < s; ++q)
      for (int l = 0; l < kLanes; l += W) {
        const std::ptrdiff_t a = next * q + l, b = at(q) + l;
        const V ar = V::load(zr + a), ai = V::load(zi + a), cr = V::load(zr + far + a),
                ci = V::load(zi + far + a);
        store(to.re + b, add(ar, cr)), store(to.im + b, add(ai, ci));
        store(to.re + out + b, sub(ar, cr)), store(to.im + out + b, sub(ai, ci));
      }
  }

  int n_ = 0;                ///< samples in a transform
  const T* turn_ = nullptr;  ///< [h][2]: e^(-2 pi i k / h), cosine and sine, for the passes
  const T* part_ = nullptr;  ///< [h/2 + 1][2]: e^(-2 pi i k / n), for the halves of a real signal
};

}  // namespace bdsm::output
