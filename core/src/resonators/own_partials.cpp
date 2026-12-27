// -- Resonators / own partials: how they are found, with 32 digits ------------------------------------------
// OBJECT:    OwnPartials::build: all partials that a string has together with a resting felt, their planes in
//            the free partials' state, and what a sample does to each; make_own_table: from these the table
//            that block_kernels.hpp runs.
// INVARIANT: every number that leaves this file is worked out in la::Dd and rounded to double once, but for
//            a bound on the energy, which needs no more than a double; what is left over of the partials' sum
//            and product, held against the string's own, is below 1e-24 of them; the planes make up every
//            free partial once, to 1e-20; nothing is allocated.
// ENFORCED:  test: test_own_partials.cpp (against the string's own step in 32 digits, partials that the felt
//            does not touch among them); structural (all_there() is the last word of the search, and build()
//            adds the planes up).
// SEE:       own_partials.hpp (the equations, the method, and what the coordinates mean); block_maps.hpp (a
//            partial's step and its columns); ADR-0017 A.2.
//
// In this order:
//
//   1. the free partials per unit of mass: stiffness S_n = k_n / m_n, loss R_n = r_n / m_n, and 1 / m_n; and
//      which of them the felt does not touch
//   2. the pairs: s^2 - sigma s + pi for each own partial (search), first in double, then in la::Dd; and the
//      real roots paired anew by the kind of their motion (pair_real_roots)
//   3. by rising angle, because the slow ones go by differences
//   4. pair by pair the shape of the motion, its two vectors, and all that a sample needs to know of them
//   5. whether the planes make up the whole string; and how much energy a state in each of them can stand for
//
// 1. comes from the bank's own numbers: a small step of 2 h seconds has c_q = 2 h S / D, delta = 2 h R / D
// and y0 = 2 h / (m D) with D = 1 + h R + h^2 S, so 1 / D = 1 - (h c_q + delta) / 2 gives all three back.
//
// Partials that the felt does not touch. If it lies in a node of partial n, w_n = 0, then n swings on as if
// there were no felt. It is an own partial as it stands, its plane is its own place and speed, and nobody has
// to look for it: it has no term in B(s). So it takes no part in the search, nor in anybody else's motion.
// One whose weight is below 1e-20 of the largest is taken for such a partial: what the felt hears of it is
// lost in the last digit of any sum in double.
//
// B(s) with one term kept apart. Where s is close to the pole of free partial l, the term of l in B(s) is as
// good as infinite, and an own partial of a string whose felt lies near a node of l is very close indeed. So
// that term is kept apart. With B~ all others and w = w_l,
//
//   det B  = det B~ + (s / Q_l) w' adj(B~) w
//   B e = 0  has the solution  e = -s adj(B~) w,  and then partial l moves by u_l = det B~
//
// in both of which nothing is small beside its parts. (Put e into B~ e + (s / Q_l) w (w' e) = 0 and use u_l =
// w' e / Q_l.) Which one that is, is asked at every root anew: the one of which B(s) would lose the most
// digits. Q_l(s) is a sum of three parts, and what it has lost is their size over its own; and the term goes
// by |w_l|^2 / Q_l(s) once more. (The nearest pole is not good enough. A partial that only creeps is near
// none, and if the felt hardly touches the one that happens to be nearest, then e and u_l are both next to
// nothing, and what is left of them is rounding.)
//
// Real roots. Under a felt so strong that several partials only creep back, four or more roots are real, and
// any two of them make a quadratic: the search ends with some pairing or other. But a plane needs J to be
// above 0 on one of its motions and below 0 on the other (own_partials.hpp, "Place and speed again"). For a
// creeping motion u e^(s t), J is the sum of (k - m s^2) u^2: above 0 for a slow one, which a stiffness holds
// back, below 0 for a fast one, which only its mass keeps going. So the roots are sorted by that, and each of
// the one kind takes its nearest of the other.
//
// The vectors of a plane. The motion of a pair with the roots a +- g is u(s) at the two roots. Their half sum
// c0 and their half difference over g, c1, are real for a conjugate pair as well as for two real roots, and
// stay apart where the two roots meet. The speeds go with the places by v = s u. So with g^2 = sigma^2 / 4 -
// pi, negative for a pair that swings, the equations' own rate of change maps
//
//   c0 -> a c0 + g^2 c1,     c1 -> c0 + a c1          and the speeds of c0 and c1 are the places of these two
//
// Of all bases in which J is diag(1, -1) (own_partials.hpp, "Place and speed again") the one is taken whose
// vectors are also at right angles as the energy measures them: both vectors are then as short as they can
// be.
//
// All of the string, and once. Right roots do not make right motions, and one plane that is taken for another
// would go unnoticed so far. But the planes of all own partials together are the whole state, and by J that
// is a sum: with M = diag(k, -m) and D = diag(1, -1) for every plane, U' M U = D says U D U' M = 1, whose
// diagonal is
//
//   sum_k k_n (U_k1,q^2 - U_k2,q^2) = 1,     sum_k m_n (U_k2,v^2 - U_k1,v^2) = 1
//
// for every free partial n. A plane that is missing or stands there twice breaks it.

#include "bdsm/resonators/own_partials.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>

#include "bdsm/la/dd.hpp"

#include "block_maps.hpp"

namespace bdsm {

namespace {

using la::Dd;
using la::Dd2x2;

// ===========================================================================================================
// Arithmetic in double and in la::Dd alike
// ===========================================================================================================

/// x in the arithmetic of the round: the double nearest to it, or x itself.
template <class T>
T as(Dd x) noexcept {
  if constexpr (std::is_same_v<T, double>)
    return x.hi;
  else
    return x;
}
/// The leading double of x, to compare by.
double leading(double x) noexcept { return x; }
double leading(Dd x) noexcept { return x.hi; }
/// The square root in the arithmetic of the round.
double root(double x) noexcept { return std::sqrt(x); }
Dd root(Dd x) noexcept { return la::sqrt(x); }

/// A complex number.
template <class T>
struct Complex {
  T re = 0.0;  ///< its real part
  T im = 0.0;  ///< its imaginary part
};
/// a + b.
template <class T>
Complex<T> operator+(Complex<T> a, Complex<T> b) noexcept {
  return {a.re + b.re, a.im + b.im};
}
/// a - b.
template <class T>
Complex<T> operator-(Complex<T> a, Complex<T> b) noexcept {
  return {a.re - b.re, a.im - b.im};
}
/// a b.
template <class T>
Complex<T> operator*(Complex<T> a, Complex<T> b) noexcept {
  return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}
/// a b, a real.
template <class T>
Complex<T> operator*(T a, Complex<T> b) noexcept {
  return {a * b.re, a * b.im};
}
/// 1 / a.
template <class T>
Complex<T> inverse(Complex<T> a) noexcept {
  const T q = T(1.0) / (a.re * a.re + a.im * a.im);
  return {a.re * q, -(a.im * q)};
}

// ===========================================================================================================
// The string under its felt
// ===========================================================================================================

/// The free partials per unit of mass, the felt, and the pairs as they are known: rows of N numbers of
/// build()'s scratch. Until build() sorts them, pair n stands where free partial n does.
struct Damped {
  std::span<Dd> S, R, per_mass;    ///< k_n / m_n [1/s^2], r_n / m_n [1/s], 1 / m_n [1/kg]
  std::array<std::span<Dd>, 2> w;  ///< the points' weights
  std::span<Dd> sigma, pi;         ///< the pairs s^2 - sigma s + pi
  Dd near = 0.0;                   ///< 1 / c, both diagonal entries of B at s = infinity
  Dd off = 0.0;                    ///< its entry off the diagonal (see set_felt)
  /// N.
  [[nodiscard]] std::size_t partials() const noexcept { return S.size(); }
  /// What the felt hears of free partial n, |w_n|^2 / m_n [1/kg], to compare by.
  [[nodiscard]] double heard(std::size_t n) const noexcept {
    return (w[0][n].hi * w[0][n].hi + w[1][n].hi * w[1][n].hi) * per_mass[n].hi;
  }
  /// The felt touches free partial n (this file's overview, "Partials that the felt does not touch").
  [[nodiscard]] bool touched(std::size_t n) const noexcept { return w[0][n].hi != 0.0 || w[1][n].hi != 0.0; }
  /// Takes the weights off all partials that the felt does not touch, or next to nothing.
  void let_go() noexcept {
    double most = 0.0;
    for (std::size_t n = 0; n < partials(); ++n) most = std::fmax(most, heard(n));
    for (std::size_t n = 0; n < partials(); ++n)
      if (!(heard(n) > 1e-40 * most)) w[0][n] = w[1][n] = 0.0;
  }

  /// The felt's strength c. (B stands for the step's own equation, 1 / c + the mean speeds that a pull of 1 N
  /// gives the points. The engine finds each point's pull as if the other did not feel it in the same small
  /// step. The string's prepare() has turned the two points so that this is true to rounding, y12 = 0; what
  /// is left of it is not in the engine's step, and is taken out here.)
  void set_felt(double c, Dd y12) noexcept {
    near = Dd(1.0) / Dd(c);
    off = -(Dd(0.5) * y12);
  }
  /// det B at s = infinity.
  [[nodiscard]] Dd det_far() const noexcept { return near * near - off * off; }
};

/// The 2 x 2 symmetric matrix B(s) or a part of it.
template <class T>
struct Felt2x2 {
  Complex<T> b11, b12, b22;  ///< its entries

  /// As it is for s = infinity.
  explicit Felt2x2(const Damped& d) noexcept
      : b11{as<T>(d.near), T(0.0)}, b12{as<T>(d.off), T(0.0)}, b22{as<T>(d.near), T(0.0)} {}
  /// Adds free partial n's term, f = s / (s^2 + R s + S).
  void add(const Damped& d, std::size_t n, Complex<T> f) noexcept {
    const T w1 = as<T>(d.w[0][n]), w2 = as<T>(d.w[1][n]), y = as<T>(d.per_mass[n]);
    const Complex<T> one = (y * w1) * f, two = (y * w2) * f;
    b11 = b11 + w1 * one;
    b12 = b12 + w2 * one;
    b22 = b22 + w2 * two;
  }
  /// Its determinant.
  [[nodiscard]] Complex<T> det() const noexcept { return b11 * b22 - b12 * b12; }
  /// adj(B) w for free partial n's weights w.
  [[nodiscard]] std::array<Complex<T>, 2> adjugate_on(const Damped& d, std::size_t n) const noexcept {
    const T w1 = as<T>(d.w[0][n]), w2 = as<T>(d.w[1][n]);
    return {w1 * b22 - w2 * b12, w2 * b11 - w1 * b12};
  }
};

// ===========================================================================================================
// The search for the pairs
// ===========================================================================================================

/// phi_k(s) of own_partials.hpp: the polynomial of all own partials over the quadratics of all pairs but k.
/// (Those of a partial that the felt does not touch are the same above and below: they are left out.)
template <class T>
Complex<T> alone(const Damped& d, std::size_t k, Complex<T> s) noexcept {
  const std::size_t N = d.partials();
  const Complex<T> s2 = s * s;
  Felt2x2<T> B(d);  // without partial k's term
  // The free quadratics over the own ones, pair by pair, so that nothing grows out of range: numerator and
  // denominator are kept apart to save the divisions.
  Complex<T> free{T(1.0), T(0.0)}, own = free;
  for (std::size_t n = 0; n < N; ++n) {
    if (n == k || !d.touched(n)) continue;
    const T R = as<T>(d.R[n]), S = as<T>(d.S[n]), sigma = as<T>(d.sigma[n]), pi = as<T>(d.pi[n]);
    const Complex<T> q{s2.re + R * s.re + S, s2.im + R * s.im};
    B.add(d, n, s * inverse(q));
    free = free * q;
    own = own * Complex<T>{s2.re - sigma * s.re + pi, s2.im - sigma * s.im};
    const double size = std::fabs(leading(free.re)) + std::fabs(leading(free.im));
    if (size > 0x1p300) free = T(0x1p-300) * free, own = T(0x1p-300) * own;
  }
  // det B times partial k's own quadratic, whose pole is so gone.
  const Complex<T> q{s2.re + as<T>(d.R[k]) * s.re + as<T>(d.S[k]), s2.im + as<T>(d.R[k]) * s.im};
  const auto a = B.adjugate_on(d, k);
  const Complex<T> felt = as<T>(d.w[0][k]) * a[0] + as<T>(d.w[1][k]) * a[1];
  const Complex<T> top = B.det() * q + as<T>(d.per_mass[k]) * (s * felt);
  return (T(1.0) / as<T>(d.det_far())) * (top * (free * inverse(own)));
}

/// One round: every pair is improved with the newest of the others, but for those of the partials that the
/// felt does not touch, which stay the free string's. The largest change, over the pair's frequency; infinite
/// if one is not a number.
template <class T>
double improve(Damped& d) noexcept {
  double most = 0.0;
  bool finite = true;
  for (std::size_t k = 0; k < d.partials(); ++k) {
    if (!d.touched(k)) continue;
    const T a = T(0.5) * as<T>(d.sigma[k]);
    const T g2 = a * a - as<T>(d.pi[k]);
    // phi at the two roots a +- g gives two equations for what sigma and pi lack.
    T more_sigma, more_pi;
    if (leading(g2) < 0.0) {
      const Complex<T> s{a, root(-g2)};
      const Complex<T> f = alone<T>(d, k, s);
      more_sigma = -(f.im / s.im);
      more_pi = f.re + more_sigma * a;
    } else {
      // Two roots that meet are held a little apart: only their difference is divided by.
      const double least = 0x1p-30 * std::fabs(leading(a));
      const T g = leading(root(g2)) > least ? root(g2) : T(least);
      const T upper = alone<T>(d, k, {a + g, T(0.0)}).re, lower = alone<T>(d, k, {a - g, T(0.0)}).re;
      more_sigma = -((upper - lower) / (T(2.0) * g));
      more_pi = upper + more_sigma * (a + g);
    }
    const double frequency = std::sqrt(std::fabs(d.pi[k].hi));
    const double change = std::fmax(std::fabs(leading(more_sigma)) / frequency,
                                    std::fabs(leading(more_pi)) / (frequency * frequency));
    most = std::fmax(most, change);
    finite = finite && std::isfinite(leading(more_sigma) + leading(more_pi)) && std::isfinite(change);
    d.sigma[k] += Dd(more_sigma);
    d.pi[k] += Dd(more_pi);
  }
  return finite ? most : std::numeric_limits<double>::infinity();
}

/// Rounds in double until nothing moves by more than 1e-9: true if that takes no more than some dozens. A
/// felt under which it does settle needs a dozen.
bool settle(Damped& d, int& rounds) noexcept {
  for (int i = 0; i < 40; ++i) {
    ++rounds;
    const double change = improve<double>(d);
    if (change < 1e-9) return true;
    if (!(change < 1e9)) return false;
  }
  return false;
}

/// The pairs under a felt of strength c, from the free string's: straight away, or by way of weaker felts.
/// saved: two rows to work with.
bool search(Damped& d, double c, Dd y12, std::array<std::span<Dd>, 2> saved, int& rounds) noexcept {
  const auto copy = [](std::span<const Dd> from, std::span<Dd> to) noexcept {
    std::copy(from.begin(), from.end(), to.begin());
  };
  for (std::size_t n = 0; n < d.partials(); ++n) d.sigma[n] = -d.R[n], d.pi[n] = d.S[n];
  copy(d.sigma, saved[0]), copy(d.pi, saved[1]);
  double known = 0.0, next = c;
  for (int tries = 0; tries < 60; ++tries) {
    d.set_felt(next, y12);
    if (settle(d, rounds)) {
      if (next == c) return true;
      copy(d.sigma, saved[0]), copy(d.pi, saved[1]);
      known = next, next = c;
    } else {
      copy(saved[0], d.sigma), copy(saved[1], d.pi);
      next = 0.5 * (known + next);
    }
  }
  return false;
}

/// Whether these are all own partials, each once: the sum and the product of all roots of P(s), which its two
/// highest coefficients and its lowest one say.
bool all_there(const Damped& d) noexcept {
  Dd sum = 0.0, all = 0.0, product = 1.0;
  const Dd far = d.det_far();
  for (std::size_t n = 0; n < d.partials(); ++n) {
    const Dd w1 = d.w[0][n], w2 = d.w[1][n];
    // -sum R_n, less what the felt adds at once: tr(adj(B) sum w w' / m) / det B at s = infinity.
    const Dd felt = (w1 * w1 + w2 * w2) * d.near - Dd(2.0) * w1 * w2 * d.off;
    sum += d.sigma[n] + d.R[n] + d.per_mass[n] * felt / far;
    all += d.R[n] + d.per_mass[n] * felt / far;
    product = product * (d.pi[n] / d.S[n]);  // at s = 0 no felt pulls: the product is the free string's
  }
  return std::fabs(sum.hi) <= 1e-24 * std::fabs(all.hi) && std::fabs((product - Dd(1.0)).hi) <= 1e-24;
}

// ===========================================================================================================
// The planes
// ===========================================================================================================

/// The free partial whose term in B(s) is kept apart at the root s, one that the felt touches: this file's
/// overview, "B(s) with one term kept apart".
std::size_t kept_apart(const Damped& d, Complex<Dd> s) noexcept {
  const Complex<Dd> s2 = s * s;
  const double size2 = s.re.hi * s.re.hi + s.im.hi * s.im.hi, size = std::sqrt(size2);
  std::size_t best = 0;
  double least = std::numeric_limits<double>::infinity();
  for (std::size_t n = 0; n < d.partials(); ++n) {
    if (!d.touched(n)) continue;
    const double re = (s2.re + d.R[n] * s.re + d.S[n]).hi, im = (s2.im + d.R[n] * s.im).hi;
    const double kept = (re * re + im * im) / (d.heard(n) * (size2 + d.R[n].hi * size + d.S[n].hi));
    if (kept < least) best = n, least = kept;
  }
  return best;
}
/// The motion u(s) of the free partials' places in an own partial with the root s, into re and im: a multiple
/// of it that nothing small has been divided out of (this file's overview). work: two rows.
void motion(const Damped& d, Complex<Dd> s, std::span<Dd> re, std::span<Dd> im,
            std::array<std::span<Dd>, 2> work) noexcept {
  const std::size_t l = kept_apart(d, s);
  const Complex<Dd> s2 = s * s;
  Felt2x2<Dd> B(d);
  for (std::size_t n = 0; n < d.partials(); ++n) {
    if (n == l || !d.touched(n)) continue;
    const Complex<Dd> q = inverse(Complex<Dd>{s2.re + d.R[n] * s.re + d.S[n], s2.im + d.R[n] * s.im});
    work[0][n] = q.re, work[1][n] = q.im;
    B.add(d, n, s * q);
  }
  const auto a = B.adjugate_on(d, l);
  const Complex<Dd> e1 = Dd(-1.0) * (s * a[0]), e2 = Dd(-1.0) * (s * a[1]);  // the pulls
  const Complex<Dd> at_l = B.det();
  for (std::size_t n = 0; n < d.partials(); ++n) {
    Complex<Dd> u;  // 0 where the felt does not touch
    if (n == l)
      u = at_l;
    else if (d.touched(n))
      u = d.per_mass[n] * ((d.w[0][n] * e1 + d.w[1][n] * e2) * Complex<Dd>{work[0][n], work[1][n]});
    re[n] = u.re, im[n] = u.im;
  }
}

/// Pairs the real roots anew where more than one pair has such (this file's overview, "Real roots"). The
/// nearest two of different kinds go first: two roots that have just parted have nearly the same motion, and
/// only together do they make a sound plane. (A partial that the felt does not touch keeps its own two.)
/// k, m: how J counts places and speeds. rows: 4 to work with, beside motion()'s work. False if the kinds do
/// not come out even.
bool pair_real_roots(Damped& d, std::span<const Dd> k, std::span<const Dd> m,
                     std::array<std::span<Dd>, 4> rows, std::array<std::span<Dd>, 2> work) noexcept {
  const auto real = [&d](std::size_t i) noexcept {
    const Dd a = Dd(0.5) * d.sigma[i];
    return d.touched(i) && !((a * a - d.pi[i]).hi < 0.0);
  };
  std::size_t pairs = 0, count[2] = {0, 0};
  for (std::size_t i = 0; i < d.partials(); ++i) pairs += real(i) ? 1 : 0;
  if (pairs < 2) return true;
  // 1. The roots by their kinds. (The smaller of two is the product over the larger: no digits are lost.)
  for (std::size_t i = 0; i < d.partials(); ++i) {
    if (!real(i)) continue;
    const Dd a = Dd(0.5) * d.sigma[i], far = a - la::sqrt(a * a - d.pi[i]);
    for (const Dd s : {far, d.pi[i] / far}) {
      motion(d, {s, 0.0}, rows[0], rows[1], work);
      Dd J = 0.0;
      for (std::size_t n = 0; n < d.partials(); ++n) J += (k[n] - m[n] * s * s) * rows[0][n] * rows[0][n];
      const std::size_t kind = J.hi > 0.0 ? 0 : 1;
      if (count[kind] == pairs) return false;
      rows[2 + kind][count[kind]++] = s;
    }
  }
  // 2. The nearest two, by how many times the one is the other, then the nearest two of the rest, and so on.
  for (std::size_t i = 0; i < d.partials(); ++i) {
    if (!real(i)) continue;
    std::size_t p = 0, q = 0;
    double least = std::numeric_limits<double>::infinity();
    for (std::size_t x = 0; x < count[0]; ++x)
      for (std::size_t y = 0; y < count[1]; ++y) {
        const double ratio = rows[2][x].hi / rows[3][y].hi, apart = std::fmax(ratio, 1.0 / ratio);
        if (apart < least) least = apart, p = x, q = y;
      }
    d.sigma[i] = rows[2][p] + rows[3][q], d.pi[i] = rows[2][p] * rows[3][q];
    rows[2][p] = rows[2][--count[0]], rows[3][q] = rows[3][--count[1]];
  }
  return true;
}

/// Two columns of numbers (a, b) that make new vectors of two old ones: c0 a + c1 b.
struct Mix {
  Dd a, b;  ///< the shares of c0 and c1
};
/// The two mixes of c0 and c1 that make J diag(1, -1) and are at right angles in the energy; growth: the
/// larger of the two vectors' energies. j and e: J and the energy between c0 and c1 (11, 12, 22). False if J
/// has not one sign of each kind on the plane, which is so where two own partials are mixed up or coincide.
bool standard(const std::array<Dd, 3>& j, const std::array<Dd, 3>& e, std::array<Mix, 2>& out,
              double& growth) noexcept {
  // 1. In double: J x = lambda E x, a quadratic for lambda with one root of each sign.
  const double qa = e[0].hi * e[2].hi - e[1].hi * e[1].hi;
  const double qb = j[0].hi * e[2].hi + j[2].hi * e[0].hi - 2.0 * j[1].hi * e[1].hi;
  const double qc = j[0].hi * j[2].hi - j[1].hi * j[1].hi;
  if (!(qa > 0.0) || !(qc < 0.0)) return false;
  const double q = 0.5 * (qb + std::copysign(std::sqrt(qb * qb - 4.0 * qa * qc), qb));
  double lambda[2] = {q / qa, qc / q};
  if (lambda[0] < 0.0) std::swap(lambda[0], lambda[1]);
  growth = std::fmax(1.0 / lambda[0], -1.0 / lambda[1]);
  for (std::size_t i = 0; i < 2; ++i) {
    const double r1 = j[0].hi - lambda[i] * e[0].hi, r2 = j[1].hi - lambda[i] * e[1].hi;
    const double r3 = j[2].hi - lambda[i] * e[2].hi;
    out[i] = std::fabs(r1) * e[2].hi > std::fabs(r3) * e[0].hi ? Mix{-r2, r1} : Mix{-r3, r2};
  }
  // 2. With 32 digits: J(x1, x1) = 1, J(x1, x2) = 0, J(x2, x2) = -1. (The right angle needs only a double's.)
  const auto J = [&j](const Mix& x, const Mix& y) noexcept {
    return j[0] * x.a * y.a + j[1] * (x.a * y.b + x.b * y.a) + j[2] * x.b * y.b;
  };
  const auto scale = [](Mix& x, Dd by) noexcept { x.a = x.a * by, x.b = x.b * by; };
  scale(out[0], Dd(1.0) / la::sqrt(J(out[0], out[0])));
  const Dd along = J(out[0], out[1]);
  out[1].a = out[1].a - along * out[0].a, out[1].b = out[1].b - along * out[0].b;
  scale(out[1], Dd(1.0) / la::sqrt(-J(out[1], out[1])));
  return std::isfinite(out[0].a.hi + out[0].b.hi + out[1].a.hi + out[1].b.hi);
}

/// A pair of numbers, a row or a column of a plane.
struct Two {
  Dd one, two;  ///< by the plane's first vector and by its second
};
/// a x.
Two operator*(const Dd2x2& a, const Two& x) noexcept {
  return {a.qq * x.one + a.qv * x.two, a.vq * x.one + a.vv * x.two};
}
/// a^-1.
Dd2x2 inverse(const Dd2x2& a) noexcept {
  const Dd det = a.qq * a.vv - a.qv * a.vq;
  Dd2x2 r;
  r.qq = a.vv / det, r.qv = -(a.qv / det), r.vq = -(a.vq / det), r.vv = a.qq / det;
  return r;
}

}  // namespace

// ===========================================================================================================
// OwnPartials
// ===========================================================================================================

/// Declared in own_partials.hpp: every number that build() reads, but for the weight of the row, which it
/// does not.
bool OwnPartials::same(const TouchSource& a, const TouchSource& b) noexcept {
  const auto equal = [](std::span<const double> x, std::span<const double> y) noexcept {
    return std::equal(x.begin(), x.end(), y.begin(), y.end());
  };
  if (a.partials == nullptr || b.partials == nullptr || a.places != b.places) return false;
  const BlockSource &s = *a.partials, &t = *b.partials;
  bool all = s.steps == t.steps && s.half == t.half && s.sample == t.sample && equal(s.c_q, t.c_q) &&
             equal(s.delta, t.delta) && equal(s.y0, t.y0) && equal(s.mass, t.mass) && equal(s.end, t.end);
  for (std::size_t p = 0; p < static_cast<std::size_t>(a.places); ++p)
    all = all && equal(a.weight[p], b.weight[p]) && a.lever[p] == b.lever[p];
  return all;
}

/// Declared in own_partials.hpp. The five parts of this file's overview, one after the other.
Status OwnPartials::build(const TouchSource& string, double c, std::span<la::Dd> scratch) noexcept {
  built_ = false;
  rounds_ = 0;
  const auto N = static_cast<std::size_t>(partials_);
  if (partials_ == 0 || string.partials == nullptr || string.partials->mass.size() != N ||
      string.places < 1 || string.places > 2 || !(c > 0.0) || !std::isfinite(c) ||
      scratch.size() < kScratchRows * N || string.partials->steps < 1 ||
      string.partials->steps > kMaxTouchSteps)
    return Status::invalid_argument;
  const BlockSource& s = *string.partials;
  const int K = s.steps, P = string.places;
  const auto at = [](int i) noexcept { return static_cast<std::size_t>(i); };
  std::size_t taken = 0;
  const auto row = [&]() noexcept { return scratch.subspan(N * taken++, N); };

  // 1. The free partials per unit of mass, and how J and the energy count them.
  Damped d;
  for (std::span<Dd>* x : {&d.S, &d.R, &d.per_mass, &d.w[0], &d.w[1], &d.sigma, &d.pi}) *x = row();
  const std::span<Dd> k = row(), m = row(), after = row();
  const Dd h = s.half, one = 1.0;
  Dd y12 = 0.0;
  for (std::size_t n = 0; n < N; ++n) {
    const Dd c_q = s.c_q[n], delta = s.delta[n], y0 = s.y0[n];
    const Dd per_D = one - Dd(0.5) * (h * c_q + delta);
    const Dd step = Dd(2.0) * h * per_D;
    d.S[n] = c_q / step, d.R[n] = delta / step, d.per_mass[n] = y0 / step;
    d.w[0][n] = string.weight[0][n], d.w[1][n] = P == 2 ? Dd(string.weight[1][n]) : Dd(0.0);
    k[n] = c_q / y0, m[n] = step / y0;
    after[n] = Dd(2.0) - h * c_q - delta;  // the speeds at a small step's two edges, per speed at its start
    y12 += y0 * d.w[0][n] * d.w[1][n];
  }
  d.let_go();

  // 2. The pairs: in double, then twice more with 32 digits (each time the error is squared).
  const std::array<std::span<Dd>, 2> work{row(), row()};
  if (!search(d, c, y12, work, rounds_)) return Status::unstable;
  double change = 1.0;
  for (int i = 0; i < 6 && !(change < 1e-16); ++i) change = improve<Dd>(d);
  if (!(change < 1e-16) || !all_there(d)) return Status::unstable;
  const std::array<std::span<Dd>, 2> u_q{row(), row()}, u_v{row(), row()};
  if (!pair_real_roots(d, k, m, {u_q[0], u_q[1], u_v[0], u_v[1]}, work)) return Status::unstable;

  // 3. By rising angle: |1 - z|^2 over a small step, z = (1 + h s) / (1 - h s), grows with it. They are
  //    nearly in this order already. `alone` goes with them: 1 + n for the pair of a free partial n that the
  //    felt does not touch, 0 for the others.
  const std::span<Dd> angle = row(), alone = row();
  for (std::size_t i = 0; i < N; ++i) {
    const Dd size = h * h * d.pi[i];
    angle[i] = size / (one - h * d.sigma[i] + size);
    alone[i] = d.touched(i) ? 0.0 : static_cast<double>(i + 1);
    for (std::size_t l = i; l > 0 && angle[l].hi < angle[l - 1].hi; --l) {
      std::swap(angle[l], angle[l - 1]), std::swap(alone[l], alone[l - 1]);
      std::swap(d.sigma[l], d.sigma[l - 1]), std::swap(d.pi[l], d.pi[l - 1]);
    }
  }

  // What a move of the string's end by 1 m/s leaves in the free partials' state (block_tables.hpp's b), and
  // the bend xi.
  const std::span<Dd> kick_q = row(), kick_v = row(), bend_q = row(), bend_v = row();
  const Dd T = s.sample;
  for (std::size_t n = 0; n < N; ++n) {
    if (K == 1) {
      kick_v[n] = -(Dd(s.end[n]) * Dd(s.y0[n]) / T);
      kick_q[n] = kick_v[n] * h;
    } else {
      const Dd2x2 A = la::power(la::small_step(s.c_q[n], s.delta[n], s.half), K);
      const Dd half_share = Dd(0.5) * Dd(s.end[n]) / Dd(s.mass[n]);
      kick_q[n] = -(half_share * A.qv), kick_v[n] = -(half_share * (one + A.vv));
    }
    bend_q[n] = bend_v[n] = 0.0;
  }
  // The felt: g_p = (c / 2) / (1 + c Y_pp / 2), and per point and small step what it pulls at a lever's
  // steady speed.
  std::array<Dd, 2> gain{};
  for (int p = 0; p < P; ++p) {
    Dd give = 0.0;
    for (std::size_t n = 0; n < N; ++n) give += Dd(s.y0[n]) * d.w[at(p)][n] * d.w[at(p)][n];
    gain[at(p)] = Dd(0.5) * Dd(c) / (one + Dd(0.5) * Dd(c) * give);
  }
  const auto lever = [&](int p, int j) noexcept { return Dd(string.lever[at(p)][at(j)]); };
  const Dd per_step = one / Dd(static_cast<double>(K));

  // 4. The planes, one own partial after the other.
  //    In u_q and u_v stand first the places and speeds of c0 and c1, and then those of U_1 and U_2. In
  //    whole_q and whole_v adds up what the planes make of each free partial's place and speed.
  const std::span<Dd> whole_q = row(), whole_v = row();
  std::fill(whole_q.begin(), whole_q.end(), Dd(0.0)), std::fill(whole_v.begin(), whole_v.end(), Dd(0.0));
  std::array<std::array<Dd, kMaxTouchSteps>, 2> heard{};  // of the settled motion, per point and small step
  drag_ = 0.0;
  growth_ = 1.0;
  const int chunks = (partials_ + kBlockLanes - 1) / kBlockLanes;
  std::fill(planes_.begin(), planes_.end(), 0.0);
  for (int i = 0; i < partials_; ++i) {
    // 4a. The motion at both roots a +- g, and from it c0 and c1. (Of real roots the imaginary parts are 0
    //     and are not kept.)
    const Dd a = Dd(0.5) * d.sigma[at(i)], g2 = a * a - d.pi[at(i)];
    const bool swings = g2.hi < 0.0;
    const Dd g = la::sqrt(swings ? -g2 : g2);
    if (alone[at(i)].hi > 0.0) {  // one free partial and no other, at both roots
      for (std::size_t n = 0; n < N; ++n) u_q[0][n] = u_q[1][n] = 0.0;
      u_q[0][static_cast<std::size_t>(alone[at(i)].hi) - 1] = one;
    } else if (swings) {
      motion(d, {a, g}, u_q[0], u_q[1], work);
      for (std::size_t n = 0; n < N; ++n) u_q[1][n] = u_q[1][n] / g;
    } else {
      if (!(g.hi > 0.0)) return Status::unstable;  // to the last of 32 digits one root: never seen
      motion(d, {a + g, 0.0}, u_q[0], u_v[0], work);
      motion(d, {a - g, 0.0}, u_q[1], u_v[1], work);
      for (std::size_t n = 0; n < N; ++n) {
        const Dd upper = u_q[0][n], lower = u_q[1][n];
        u_q[0][n] = Dd(0.5) * (upper + lower), u_q[1][n] = Dd(0.5) * (upper - lower) / g;
      }
    }
    // Their speeds, and what J and the energy say of them.
    std::array<Dd, 3> j{}, e{};
    for (std::size_t n = 0; n < N; ++n) {
      const Dd q0 = u_q[0][n], q1 = u_q[1][n], v0 = a * q0 + g2 * q1, v1 = q0 + a * q1;
      u_v[0][n] = v0, u_v[1][n] = v1;
      const Dd kq0 = k[n] * q0, kq1 = k[n] * q1, mv0 = m[n] * v0, mv1 = m[n] * v1;
      const std::array<Dd, 3> place{kq0 * q0, kq0 * q1, kq1 * q1}, speed{mv0 * v0, mv0 * v1, mv1 * v1};
      for (std::size_t x = 0; x < 3; ++x) j[x] += place[x] - speed[x], e[x] += place[x] + speed[x];
    }

    // 4b. The plane's two vectors, and the small step in it: from its rate of change, by the midpoint rule.
    std::array<Mix, 2> mix;
    double growth = 0.0;
    if (!standard(j, e, mix, growth) || !(growth < kMostGrowth)) return Status::unstable;
    growth_ = std::fmax(growth_, growth);
    Dd2x2 basis, rate;
    const auto set_basis = [&]() noexcept {
      basis.qq = mix[0].a, basis.vq = mix[0].b, basis.qv = mix[1].a, basis.vv = mix[1].b;
      Dd2x2 raw;
      raw.qq = raw.vv = a, raw.qv = one, raw.vq = g2;
      rate = inverse(basis) * raw * basis;
    };
    set_basis();
    // A speed that is positive takes the place up: the second vector's sign is free.
    if (rate.qv.hi < 0.0) mix[1].a = -mix[1].a, mix[1].b = -mix[1].b, set_basis();
    Dd2x2 forth, back;
    forth.qq = one + h * rate.qq, forth.qv = h * rate.qv, forth.vq = h * rate.vq,
    forth.vv = one + h * rate.vv;
    back.qq = one - h * rate.qq, back.qv = -(h * rate.qv), back.vq = -(h * rate.vq),
    back.vv = one - h * rate.vv;
    const Dd2x2 step = inverse(back) * forth;

    // 4c. What the points hear of the plane, its share of the string's momentum, and what the end's move
    //     leaves in it. And its share of every free partial.
    std::array<Two, 2> hears{};  // a_p' U, a_p what point p hears of the free partials' state
    Two momentum{}, own_kick{}, own_push{};
    for (std::size_t n = 0; n < N; ++n) {
      const Dd q0 = u_q[0][n], q1 = u_q[1][n], v0 = u_v[0][n], v1 = u_v[1][n];
      const Two q{q0 * mix[0].a + q1 * mix[0].b, q0 * mix[1].a + q1 * mix[1].b};
      const Two v{v0 * mix[0].a + v1 * mix[0].b, v0 * mix[1].a + v1 * mix[1].b};
      u_q[0][n] = q.one, u_q[1][n] = q.two, u_v[0][n] = v.one, u_v[1][n] = v.two;
      const Dd c_q = s.c_q[n];
      const Two both{after[n] * v.one - c_q * q.one,
                     after[n] * v.two - c_q * q.two};  // the speeds at both edges
      for (int p = 0; p < P; ++p) {
        hears[at(p)].one += d.w[at(p)][n] * both.one;
        hears[at(p)].two += d.w[at(p)][n] * both.two;
      }
      const Dd M = s.end[n];
      momentum.one += M * v.one, momentum.two += M * v.two;
      // At one small step a sample the push is the momentum's change in it without the felt's pull, which
      // reaches the row one sample later.
      own_push.one += M * (both.one - Dd(2.0) * v.one), own_push.two += M * (both.two - Dd(2.0) * v.two);
      own_kick.one += k[n] * q.one * kick_q[n] - m[n] * v.one * kick_v[n];
      own_kick.two += m[n] * v.two * kick_v[n] - k[n] * q.two * kick_q[n];
      whole_q[n] += k[n] * (q.one * q.one - q.two * q.two);
      whole_v[n] += m[n] * (v.two * v.two - v.one * v.one);
    }

    // 4d. The sample. A pull of 1 N at point p leaves -h diag(1, -1) (a_p' U)' in the plane, since J b_p = -h
    //     a_p.
    const auto left = [&](int p) noexcept { return Two{-(h * hears[at(p)].one), h * hears[at(p)].two}; };
    OwnPartial& own = own_[at(i)];
    own.map = la::power(step, K);
    Two steady{};  // what the pull at a steady speed of the end leaves in y over the sample
    for (int j_step = 0; j_step < K; ++j_step) {
      Two x = step * steady;
      for (int p = 0; p < P; ++p) {
        const Dd pull = -(Dd(2.0) * gain[at(p)] * lever(p, j_step));
        x.one += pull * left(p).one, x.two += pull * left(p).two;
      }
      steady = x;
    }
    // The bend's part in this plane: y = A y + steady.
    Dd2x2 less;
    less.qq = one - own.map.qq, less.qv = -own.map.qv, less.vq = -own.map.vq, less.vv = one - own.map.vv;
    const Two bend = inverse(less) * steady;
    own.by_q = own_kick.one - bend.one, own.by_v = own_kick.two - bend.two;
    if (K == 1) {
      own.push_q = own_push.one / T, own.push_v = own_push.two / T;
      drag_ += own.push_q * bend.one + own.push_v * bend.two;
    } else {
      // The momentum's change over the sample, and the part of the felt's pull that the end carries at once.
      Dd2x2 gone = own.map;
      gone.qq = gone.qq - one, gone.vv = gone.vv - one;
      Two push{(momentum.one * gone.qq + momentum.two * gone.vq) / T,
               (momentum.one * gone.qv + momentum.two * gone.vv) / T};
      Dd2x2 so_far;  // the map of the small steps before j
      Two settled = bend;
      for (int j_step = 0; j_step < K; ++j_step) {
        for (int p = 0; p < P; ++p) {
          const Dd share = per_step * lever(p, j_step) * gain[at(p)];
          const Two& x = hears[at(p)];
          push.one += share * (x.one * so_far.qq + x.two * so_far.vq);
          push.two += share * (x.one * so_far.qv + x.two * so_far.vv);
          heard[at(p)][at(j_step)] += x.one * settled.one + x.two * settled.two;
        }
        so_far = step * so_far;
        settled = step * settled;
        for (int p = 0; p < P; ++p) {
          const Dd pull = -(Dd(2.0) * gain[at(p)] * lever(p, j_step));
          settled.one += pull * left(p).one, settled.two += pull * left(p).two;
        }
      }
      own.push_q = push.one, own.push_v = push.two;
    }

    // 4e. The table of the planes, rounded; and the bend.
    for (int chunk = 0; chunk < chunks; ++chunk) {
      double* const out = planes_.data() + cell(chunk, i);
      for (int lane = 0; lane < kBlockLanes && chunk * kBlockLanes + lane < partials_; ++lane) {
        const std::size_t n = at(chunk * kBlockLanes + lane);
        out[lane] = u_q[0][n].hi, out[kBlockLanes + lane] = u_q[1][n].hi;
        out[2 * kBlockLanes + lane] = u_v[0][n].hi, out[3 * kBlockLanes + lane] = u_v[1][n].hi;
        bend_q[n] += u_q[0][n] * bend.one + u_q[1][n] * bend.two;
        bend_v[n] += u_v[0][n] * bend.one + u_v[1][n] * bend.two;
      }
    }
    // What it has of the free partial of its own number stands by itself as well.
    const std::size_t n = at(i);
    const auto last = [](Dd one_of, Dd other) noexcept {
      return Last{one_of.hi, other.hi, one_of.lo, other.lo};
    };
    same_[n].to_free = {last(u_q[0][n], u_q[1][n]), last(u_v[1][n], u_v[0][n])};
    same_[n].to_own = {last(k[n] * u_q[0][n], m[n] * u_v[0][n]), last(m[n] * u_v[1][n], k[n] * u_q[1][n])};
  }
  // The drag of small steps: the end carries its share of the settled pulls.
  if (K > 1)
    for (int p = 0; p < P; ++p)
      for (int j = 0; j < K; ++j)
        drag_ += per_step * lever(p, j) * gain[at(p)] * (heard[at(p)][at(j)] + Dd(2.0) * lever(p, j));

  // 5. All of the string, and once.
  for (std::size_t n = 0; n < N; ++n)
    if (!(std::fabs((whole_q[n] - one).hi) < 1e-20) || !(std::fabs((whole_v[n] - one).hi) < 1e-20))
      return Status::unstable;

  std::fill(stiffness_.begin(), stiffness_.end(), 0.0), std::fill(mass_.begin(), mass_.end(), 0.0);
  std::fill(bend_q_.begin(), bend_q_.end(), 0.0), std::fill(bend_v_.begin(), bend_v_.end(), 0.0);
  bend_energy_ = 0.0;
  for (std::size_t n = 0; n < N; ++n) {
    stiffness_[n] = k[n].hi, mass_[n] = m[n].hi, bend_q_[n] = bend_q[n].hi, bend_v_[n] = bend_v[n].hi;
    bend_energy_ += 0.5 * (k[n] * bend_q[n] * bend_q[n] + m[n] * bend_v[n] * bend_v[n]).hi;
  }
  weigh_planes(work);
  // From here on the table is for the sums of all others: the partial of the same number is taken last.
  for (int i = 0; i < partials_; ++i)
    for (int x = 0; x < 4; ++x)
      planes_[cell(i / kBlockLanes, i) + at(x * kBlockLanes + i % kBlockLanes)] = 0.0;
  strength_ = c;
  built_ = true;
  return Status::ok;
}

/// Declared in own_partials.hpp. The energies of the vectors, G = U' |M| U with |M| = diag(k, m), take the
/// speeds alone: |M| = M + 2 diag(0, m), and U' M U = D. Whatever y is, 2 |y_i y_j| <= y_i^2 + y_j^2, so
///
///   y' G y <= sum_i y_i^2 sum_j |G_ij|
///
/// and the larger of a plane's two sums serves for both. In double: the rounding does not matter to a bound.
void OwnPartials::weigh_planes(std::array<std::span<Dd>, 2> sums) noexcept {
  constexpr int L = kBlockLanes;
  const auto at = [](int i) noexcept { return static_cast<std::size_t>(i); };
  const int chunks = (partials_ + L - 1) / L;
  for (std::span<Dd> row : sums) std::fill(row.begin(), row.end(), Dd(0.0));
  for (int i = 0; i < partials_; ++i)
    for (int j = i; j < partials_; ++j) {
      // Both vectors of plane i with both of plane j, eight free partials at a time.
      double part[4][L] = {};
      for (int c = 0; c < chunks; ++c) {
        const double* const a = planes_.data() + cell(c, i) + 2 * L;
        const double* const b = planes_.data() + cell(c, j) + 2 * L;
        const double* const m = mass_.data() + c * L;
        for (int l = 0; l < L; ++l) {
          const double one = 2.0 * m[l] * a[l], two = 2.0 * m[l] * a[L + l];
          part[0][l] += one * b[l], part[1][l] += one * b[L + l];
          part[2][l] += two * b[l], part[3][l] += two * b[L + l];
        }
      }
      std::array<double, 4> g{};
      for (std::size_t x = 0; x < 4; ++x) {
        for (int l = 0; l < L; ++l) g[x] += part[x][l];
        if (i == j && x == 0) g[x] += 1.0;
        if (i == j && x == 3) g[x] -= 1.0;
        g[x] = std::fabs(g[x]);
      }
      sums[0][at(i)] += Dd(g[0] + g[1]), sums[1][at(i)] += Dd(g[2] + g[3]);
      if (i != j) sums[0][at(j)] += Dd(g[0] + g[2]), sums[1][at(j)] += Dd(g[1] + g[3]);
    }
  for (int i = 0; i < partials_; ++i) most_[at(i)] = std::fmax(sums[0][at(i)].hi, sums[1][at(i)].hi);
}

// ===========================================================================================================
// The table of a string in blocks
// ===========================================================================================================

/// Declared in own_partials.hpp. The own partials go into the table as free ones do (put_partial).
template <int B>
int make_own_table(const OwnPartials& shape, double w, std::span<double> table,
                   std::span<double, B> answers) noexcept {
  // Which chunks go by differences: all up to the last one that holds a slow partial.
  int slow = 0;
  for (int i = 0; i < shape.partials(); ++i)
    if (la::by_difference(shape.own(i).map).hi < kSlowAngle * kSlowAngle) slow = i / kBlockLanes + 1;
  std::array<Dd, static_cast<std::size_t>(B)> sums{};
  const Dd share = w;
  for (int i = 0; i < shape.partials(); ++i) {
    const OwnPartial& own = shape.own(i);
    put_partial(table, static_cast<std::size_t>(i), i / kBlockLanes < slow, own.map, share * own.by_q,
                share * own.by_v, share * own.push_q, share * own.push_v, sums);
  }
  // From the sample after a move on the row goes faster, and drags the string along.
  const Dd drag = share * share * shape.drag();
  answers[0] = 0.0;
  for (std::size_t r = 1; r < static_cast<std::size_t>(B); ++r) answers[r] = (sums[r] + drag).hi;
  return slow;
}

template int make_own_table<8>(const OwnPartials&, double, std::span<double>, std::span<double, 8>) noexcept;
template int make_own_table<16>(const OwnPartials&, double, std::span<double>,
                                std::span<double, 16>) noexcept;
template int make_own_table<32>(const OwnPartials&, double, std::span<double>,
                                std::span<double, 32>) noexcept;

}  // namespace bdsm
