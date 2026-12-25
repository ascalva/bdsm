// The A6 group's idle passes over a group string's modes (core/include/bdsm/junctions/
// substep_idle.hpp; P5b's follow-up, docs/PROGRESS.md): fused_idle (an engaged dashpot's, written
// with the SIMD layer) and lifted_idle (a lifted string's).
//   - On blocks laid out as StringLayout's (four or eight modes per block, at the layout's stride
//     of 5 + P columns and at an odd one) against the same pass on contiguous columns, bit for bit
//     (a NaN compared as a NaN): every state and sum, on strings of every interior port count
//     (fused_idle 1-4, lifted_idle 0-4) and every mode count mod 8 (0 to 25 modes: whole and
//     partial chunks and blocks), K = 1-4 (the efforts' loops unrolled) and 6 (at run time),
//     audited or not, from random, signed-zero, subnormal and non-finite states and tables, with
//     IEEE subnormals and under flush-to-zero, in double and in float. A pass writes q and v of its
//     modes and no other element of the blocks.
//   - Against a frozen copy of the code they replaced (legacy_substep_idle.hpp, 947a227's), on
//     both addressings, bit for bit: Level 0 (ADR-0003 2.1).
//   - Each pass against its reference-type instantiation (Ref: simd::ref lanes), bit for bit.
//   - In the cluster: A6 groups whose strings are StringLayout segments (in blocks) against the same
//     groups of arena strings, every state, flow and audit bit for bit each host step, at every
//     interior port count a layout holds (0-3: blocks of eight modes for 0 and 1, of four for 2 and
//     3) and every mode count mod 8 (1 to 24 modes), the dashpot engaged (fused_idle) or lifted
//     (lifted_idle), from random states and from states all zeros of either sign or all zero or
//     subnormal (mapped for 12 steps with the board at rest, then driven).
//   - The narrowing the float pass stores through (simd::narrow) is checked against the scalar
//     reference in test_simd.cpp.

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep_idle.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "legacy_substep_idle.hpp"

namespace {

namespace sd = bdsm::substep_detail;
namespace legacy = bdsm::legacy_idle;
namespace kernels = bdsm::kernels;

constexpr int kMaxPorts = bdsm::SubstepString<double>::kMaxPorts;
static_assert(kMaxPorts == legacy::kMaxPorts && bdsm::SubstepString<double>::kMaxSteps == legacy::kMaxSteps);

template <class T>
using Bits = std::conditional_t<sizeof(T) == 8, std::uint64_t, std::uint32_t>;

/// The same bits, or both NaN (a NaN's sign and payload are outside the layer's contract, simd.hpp).
template <class T>
bool same(T a, T b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  return std::bit_cast<Bits<T>>(a) == std::bit_cast<Bits<T>>(b);
}
template <class T>
bool identical(T a, T b) {
  return std::bit_cast<Bits<T>>(a) == std::bit_cast<Bits<T>>(b);
}

/// What a case's values are drawn from.
enum class Kind {
  moderate,   // the idle path's range: random significands at moderate exponents
  zeros,      // states, the jump and many tables exact zeros of either sign
  subnormal,  // states and tables whose products underflow (subnormal or flushed results)
  specials,   // a few infinities and NaNs among moderate values
};

const char* name(Kind k) {
  switch (k) {
    case Kind::moderate:
      return "moderate";
    case Kind::zeros:
      return "zeros";
    case Kind::subnormal:
      return "subnormal";
    case Kind::specials:
      return "specials";
  }
  return "?";
}

class Gen {
 public:
  explicit Gen(std::uint64_t seed) : rng_(seed) {}
  double u() { return std::uniform_real_distribution<double>(-1.0, 1.0)(rng_); }
  bool coin(int one_in) { return rng_() % static_cast<std::uint64_t>(one_in) == 0; }
  double zero() { return coin(2) ? 0.0 : -0.0; }
  /// A value of the case's kind at scale s (s: the magnitude of a moderate value).
  double of(Kind kind, double s) {
    switch (kind) {
      case Kind::moderate:
        return s * u();
      case Kind::zeros:
        return coin(3) ? s * u() : zero();
      case Kind::subnormal:
        // zeros, tiny values (a float subnormal's range; squares that underflow in double; double
        // subnormals) and moderate ones, so that products, sums and T's rounding underflow
        switch (rng_() % 6) {
          case 0:
            return zero();
          case 1:
            return std::ldexp(u(), -130 - static_cast<int>(rng_() % 20));
          case 2:
            return std::ldexp(u(), -515 - static_cast<int>(rng_() % 40));
          case 3:
            return std::ldexp(u(), -1022 - static_cast<int>(rng_() % 52));
          default:
            return s * u();
        }
      case Kind::specials: {
        if (coin(1000)) return std::numeric_limits<double>::quiet_NaN();
        if (coin(1000))
          return coin(2) ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity();
        return s * u();
      }
    }
    return 0.0;
  }
  std::mt19937_64 rng_;
};

/// One string's state and tables, contiguous (the arena's form) and in blocks (StringLayout's): q,
/// v and the P weights at columns 0, 1 and 2 + t of blocks of `chunk` modes, `stride` elements
/// apart; every other element of the blocks a sentinel.
template <class T>
struct Case {
  std::size_t N = 0;
  int P = 0;
  int K = 0;
  std::size_t chunk = 4;
  std::size_t stride = 4;
  std::vector<T> q, v, mass, stiff;
  std::vector<T> w[kMaxPorts];
  std::vector<double> c, aqq, aqv, avq, avv, fa, fb, uq, uv, phq, phv, e;
  double dv = 0.0;
  std::vector<T> blocks;  // q, v and the weights in blocks

  bdsm::ModeOffsets offsets() const {
    unsigned shift = 0;
    while ((std::size_t{1} << (shift + 1)) <= chunk) ++shift;
    return {stride - chunk, shift};
  }
  T* column(std::size_t col) { return blocks.data() + col * chunk; }
  static T sentinel(std::size_t i) {
    // a quiet NaN with a payload that names the element: a pass that wrote it changes its bits
    if constexpr (sizeof(T) == 8)
      return std::bit_cast<T>(std::uint64_t{0x7ff8000000000000} | (std::uint64_t{0xabc} << 32) | i);
    else
      return std::bit_cast<T>(std::uint32_t{0x7fc00000} | static_cast<std::uint32_t>(i & 0xffff));
  }

  void make(Gen& g, Kind kind, std::size_t n, int ports, int steps, std::size_t ch, std::size_t extra) {
    N = n;
    P = ports;
    K = steps;
    chunk = ch;
    stride = ch * static_cast<std::size_t>(5 + (P > 0 ? P : 1)) + extra;  // StringLayout's: 5 + P columns
    const bool fl = sizeof(T) == 4;
    const auto st = [&](double s) { return static_cast<T>(g.of(kind, s)); };
    const auto tb = [&](double s) { return g.of(kind, s); };
    q.resize(N);
    v.resize(N);
    mass.resize(N);
    stiff.resize(N);
    for (std::size_t i = 0; i < N; ++i) {
      q[i] = st(1e-5);
      v[i] = st(1e-2);
      mass[i] = static_cast<T>(kind == Kind::subnormal ? std::ldexp(std::fabs(g.u()), fl ? -100 : -500)
                                                       : 1e-3 * (1.5 + g.u()));
      stiff[i] = static_cast<T>(kind == Kind::subnormal ? std::ldexp(std::fabs(g.u()), fl ? -90 : -480)
                                                        : 1e3 * (1.5 + g.u()));
    }
    for (int t = 0; t < kMaxPorts; ++t) {
      w[t].assign(N, T(0));
      if (t < P)
        for (std::size_t i = 0; i < N; ++i) w[t][i] = st(1.0);
    }
    for (std::vector<double>* a : {&c, &aqq, &aqv, &avq, &avv, &fa, &fb}) {
      a->resize(N);
      for (double& x : *a) x = tb(1.0);
    }
    const std::size_t nk = N * static_cast<std::size_t>(K);
    for (std::vector<double>* a : {&uq, &uv, &phq, &phv}) {
      a->resize(nk);
      for (double& x : *a) x = tb(1e-3);
    }
    e.resize(static_cast<std::size_t>(K));
    for (double& x : e) x = g.of(kind == Kind::subnormal ? Kind::zeros : kind, 10.0);
    dv = kind == Kind::zeros ? (g.coin(2) ? g.zero() : 1e-3 * g.u()) : g.of(kind, 1e-3);
    // The blocks: enough for N modes (and at least one block), every element a sentinel, then q,
    // v and the weights at their modes.
    const std::size_t nb = N / chunk + 1;
    blocks.resize(nb * stride + chunk);
    for (std::size_t i = 0; i < blocks.size(); ++i) blocks[i] = sentinel(i);
    const bdsm::ModeOffsets o = offsets();
    for (std::size_t i = 0; i < N; ++i) {
      column(0)[o(i)] = q[i];
      column(1)[o(i)] = v[i];
      for (int t = 0; t < P; ++t) column(2 + static_cast<std::size_t>(t))[o(i)] = w[t][i];
    }
  }
};

/// A pass's outputs: q and v (mode order, as stored) and its sums.
template <class T>
struct Out {
  std::vector<T> q, v;
  double e2 = 0.0, e2j = 0.0, x = 0.0;
  double dy[kMaxPorts] = {};
  double p[bdsm::SubstepString<double>::kMaxSteps] = {};
};

/// The first difference between two passes' outputs (a NaN as a NaN), or "".
template <class T>
std::string compare(const Out<T>& a, const Out<T>& b, int P, int K, bool engaged) {
  std::ostringstream s;
  for (std::size_t i = 0; i < a.q.size(); ++i) {
    if (!same(a.q[i], b.q[i])) s << "q[" << i << "] " << a.q[i] << " vs " << b.q[i] << "; ";
    if (!same(a.v[i], b.v[i])) s << "v[" << i << "] " << a.v[i] << " vs " << b.v[i] << "; ";
  }
  if (!same(a.e2, b.e2)) s << "e2 " << a.e2 << " vs " << b.e2 << "; ";
  if (!same(a.e2j, b.e2j)) s << "e2j " << a.e2j << " vs " << b.e2j << "; ";
  for (int t = 0; t < P; ++t)
    if (!same(a.dy[t], b.dy[t])) s << "dy[" << t << "] " << a.dy[t] << " vs " << b.dy[t] << "; ";
  if (engaged) {
    if (!same(a.x, b.x)) s << "x " << a.x << " vs " << b.x << "; ";
    for (int j = 0; j < K; ++j)
      if (!same(a.p[j], b.p[j])) s << "p[" << j << "] " << a.p[j] << " vs " << b.p[j] << "; ";
  }
  return s.str();
}

template <class T>
sd::IdleRow<T> row_of(Case<T>& cs, bool blocked, std::vector<T>& q, std::vector<T>& v) {
  sd::IdleRow<T> r;
  r.n = cs.N;
  if (blocked) {
    r.q = cs.column(0);
    r.v = cs.column(1);
    for (int t = 0; t < cs.P; ++t) r.w[t] = cs.column(2 + static_cast<std::size_t>(t));
  } else {
    r.q = q.data();
    r.v = v.data();
    for (int t = 0; t < cs.P; ++t) r.w[t] = cs.w[t].data();
  }
  r.mass = cs.mass.data();
  r.stiff = cs.stiff.data();
  r.c = cs.c.data();
  r.aqq = cs.aqq.data();
  r.aqv = cs.aqv.data();
  r.avq = cs.avq.data();
  r.avv = cs.avv.data();
  r.fa = cs.fa.data();
  r.fb = cs.fb.data();
  r.uq = cs.uq.data();
  r.uv = cs.uv.data();
  r.phq = cs.phq.data();
  r.phv = cs.phv.data();
  return r;
}

enum class Pass { native, legacy, ref };

// fused_idle's reference-type instantiation, dispatched as fused_idle_pk dispatches the native one.
template <class T, int P, int KD, bool Audit, class A>
void ref_row(const sd::IdleRow<T>& r, int K, double dv, const double* e, sd::IdleSums& out, A addr) {
  sd::fused_idle<T, P, KD, Audit, A, true>(r.n, K, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq,
                                           r.avv, r.fa, r.fb, r.uq, r.uv, r.phq, r.phv, dv, e, out, addr);
}
template <class T, int P, bool Audit, class A>
void ref_k(int K, const sd::IdleRow<T>& r, double dv, const double* e, sd::IdleSums& out, A addr) {
  switch (K) {
    case 1:
      return ref_row<T, P, 1, Audit>(r, K, dv, e, out, addr);
    case 2:
      return ref_row<T, P, 2, Audit>(r, K, dv, e, out, addr);
    case 3:
      return ref_row<T, P, 3, Audit>(r, K, dv, e, out, addr);
    case 4:
      return ref_row<T, P, 4, Audit>(r, K, dv, e, out, addr);
    default:
      return ref_row<T, P, 0, Audit>(r, K, dv, e, out, addr);
  }
}
template <class T, bool Audit, class A>
void ref_pk(int P, int K, const sd::IdleRow<T>& r, double dv, const double* e, sd::IdleSums& out, A addr) {
  switch (P) {
    case 1:
      return ref_k<T, 1, Audit>(K, r, dv, e, out, addr);
    case 2:
      return ref_k<T, 2, Audit>(K, r, dv, e, out, addr);
    case 3:
      return ref_k<T, 3, Audit>(K, r, dv, e, out, addr);
    default:
      return ref_k<T, 4, Audit>(K, r, dv, e, out, addr);
  }
}

// lifted_idle's reference-type instantiation, dispatched as lifted_idle_p dispatches the native one.
template <class T, int P, bool Audit, class A>
void ref_lifted_row(const sd::IdleRow<T>& r, double dv, sd::LiftedSums& out, A addr) {
  sd::lifted_idle<T, P, Audit, A, true>(r.n, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv,
                                        dv, out, addr);
}
template <class T, bool Audit, class A>
void ref_lifted_p(int P, const sd::IdleRow<T>& r, double dv, sd::LiftedSums& out, A addr) {
  switch (P) {
    case 0:
      return ref_lifted_row<T, 0, Audit>(r, dv, out, addr);
    case 1:
      return ref_lifted_row<T, 1, Audit>(r, dv, out, addr);
    case 2:
      return ref_lifted_row<T, 2, Audit>(r, dv, out, addr);
    case 3:
      return ref_lifted_row<T, 3, Audit>(r, dv, out, addr);
    default:
      return ref_lifted_row<T, 4, Audit>(r, dv, out, addr);
  }
}

// The frozen copy, dispatched alike.
template <class T, int P, int KD, bool Audit, class A>
void legacy_row(const sd::IdleRow<T>& r, int K, double dv, const double* e, legacy::IdleSums& out, A addr) {
  legacy::fused_idle<T, P, KD, Audit>(r.n, K, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv,
                                      r.fa, r.fb, r.uq, r.uv, r.phq, r.phv, dv, e, out, addr);
}
template <class T, int P, bool Audit, class A>
void legacy_k(int K, const sd::IdleRow<T>& r, double dv, const double* e, legacy::IdleSums& out, A addr) {
  switch (K) {
    case 1:
      return legacy_row<T, P, 1, Audit>(r, K, dv, e, out, addr);
    case 2:
      return legacy_row<T, P, 2, Audit>(r, K, dv, e, out, addr);
    case 3:
      return legacy_row<T, P, 3, Audit>(r, K, dv, e, out, addr);
    case 4:
      return legacy_row<T, P, 4, Audit>(r, K, dv, e, out, addr);
    default:
      return legacy_row<T, P, 0, Audit>(r, K, dv, e, out, addr);
  }
}
template <class T, bool Audit, class A>
void legacy_pk(int P, int K, const sd::IdleRow<T>& r, double dv, const double* e, legacy::IdleSums& out,
               A addr) {
  switch (P) {
    case 1:
      return legacy_k<T, 1, Audit>(K, r, dv, e, out, addr);
    case 2:
      return legacy_k<T, 2, Audit>(K, r, dv, e, out, addr);
    case 3:
      return legacy_k<T, 3, Audit>(K, r, dv, e, out, addr);
    default:
      return legacy_k<T, 4, Audit>(K, r, dv, e, out, addr);
  }
}

/// Runs one pass on a fresh copy of the case (contiguous or in blocks) and returns its outputs;
/// `untouched` counts the block elements outside q's and v's modes that changed.
template <class T, bool Audit>
Out<T> run(Case<T> cs, bool engaged, bool blocked, Pass pass, long& untouched) {
  std::vector<T> q = cs.q;
  std::vector<T> v = cs.v;
  const std::vector<T> before = cs.blocks;
  const sd::IdleRow<T> r = row_of(cs, blocked, q, v);
  Out<T> out;
  const auto go = [&](auto addr) {
    if (engaged) {
      if (pass == Pass::legacy) {
        legacy::IdleSums s;
        legacy_pk<T, Audit>(cs.P, cs.K, r, cs.dv, cs.e.data(), s, addr);
        out.e2 = s.e2;
        out.e2j = s.e2j;
        out.x = s.x;
        for (int t = 0; t < cs.P; ++t) out.dy[t] = s.dy[t];
        for (int j = 0; j < cs.K; ++j) out.p[j] = s.p[j];
      } else {
        sd::IdleSums s;
        if (pass == Pass::ref)
          ref_pk<T, Audit>(cs.P, cs.K, r, cs.dv, cs.e.data(), s, addr);
        else
          sd::fused_idle_pk<T, Audit>(cs.P, cs.K, r, cs.dv, cs.e.data(), s, addr);
        out.e2 = s.e2;
        out.e2j = s.e2j;
        out.x = s.x;
        for (int t = 0; t < cs.P; ++t) out.dy[t] = s.dy[t];
        for (int j = 0; j < cs.K; ++j) out.p[j] = s.p[j];
      }
    } else {
      if (pass == Pass::legacy) {
        legacy::LiftedSums s;
        legacy::lifted<T, Audit>(cs.N, cs.P, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv,
                                 cs.dv, s, addr);
        out.e2 = s.e2;
        out.e2j = s.e2j;
        for (int t = 0; t < cs.P; ++t) out.dy[t] = s.dy[t];
      } else {
        sd::LiftedSums s;
        if (pass == Pass::ref)
          ref_lifted_p<T, Audit>(cs.P, r, cs.dv, s, addr);
        else
          sd::lifted_idle_p<T, Audit>(cs.P, r, cs.dv, s, addr);
        out.e2 = s.e2;
        out.e2j = s.e2j;
        for (int t = 0; t < cs.P; ++t) out.dy[t] = s.dy[t];
      }
    }
  };
  if (blocked)
    go(cs.offsets());
  else
    go(kernels::Contig{});
  out.q.resize(cs.N);
  out.v.resize(cs.N);
  const bdsm::ModeOffsets o = cs.offsets();
  std::vector<char> mode_element(cs.blocks.size(), 0);
  for (std::size_t i = 0; i < cs.N; ++i) {
    const std::size_t iq = o(i);
    const std::size_t iv = cs.chunk + o(i);
    out.q[i] = blocked ? cs.blocks[iq] : q[i];
    out.v[i] = blocked ? cs.blocks[iv] : v[i];
    mode_element[iq] = mode_element[iv] = 1;
  }
  for (std::size_t i = 0; i < cs.blocks.size(); ++i)
    if (mode_element[i] == 0 && !identical(cs.blocks[i], before[i])) ++untouched;
  return out;
}

struct Tally {
  long cases = 0;
  long blocked = 0;   // blocked against contiguous
  long legacy = 0;    // against the frozen copy (both addressings)
  long ref = 0;       // against the pass's Ref instantiation
  long written = 0;   // block elements outside the modes' q and v that a pass changed
  long nan_out = 0;   // cases whose outputs hold a NaN (the specials)
  long sub_out = 0;   // ... a subnormal (the subnormal kind, IEEE)
  long neg_zero = 0;  // ... a -0 (the zeros kind)
  std::string first;
};

template <class T, bool Audit>
void check_case(Case<T>& cs, bool engaged, Tally& t) {
  long written = 0;
  const Out<T> c = run<T, Audit>(cs, engaged, false, Pass::native, written);
  const Out<T> b = run<T, Audit>(cs, engaged, true, Pass::native, written);
  const Out<T> lc = run<T, Audit>(cs, engaged, false, Pass::legacy, written);
  const Out<T> lb = run<T, Audit>(cs, engaged, true, Pass::legacy, written);
  ++t.cases;
  t.written += written;
  bool nan = false, sub = false, neg = false;
  const auto look = [&](auto x) {
    nan = nan || std::isnan(x);
    sub = sub || std::fpclassify(x) == FP_SUBNORMAL;
    neg = neg || (x == 0 && std::signbit(x));
  };
  for (std::size_t i = 0; i < c.q.size(); ++i) {
    look(c.q[i]);
    look(c.v[i]);
  }
  for (const double x : {c.e2, c.e2j, c.x}) look(x);
  for (int k = 0; k < cs.P; ++k) look(c.dy[k]);
  for (int j = 0; j < cs.K; ++j) look(c.p[j]);
  t.nan_out += nan ? 1 : 0;
  t.sub_out += sub ? 1 : 0;
  t.neg_zero += neg ? 1 : 0;
  const auto note = [&](long& count, const std::string& what, const std::string& diff) {
    if (diff.empty()) return;
    ++count;
    if (t.first.empty()) {
      std::ostringstream s;
      s << what << " (" << (engaged ? "fused_idle" : "lifted_idle") << ", N " << cs.N << ", P " << cs.P
        << ", K " << cs.K << ", chunk " << cs.chunk << ", stride " << cs.stride << (Audit ? ", audited" : "")
        << "): " << diff;
      t.first = s.str();
    }
  };
  note(t.blocked, "blocked vs contiguous", compare(b, c, cs.P, cs.K, engaged));
  note(t.legacy, "frozen copy, contiguous", compare(lc, c, cs.P, cs.K, engaged));
  note(t.legacy, "frozen copy, blocked", compare(lb, b, cs.P, cs.K, engaged));
  const Out<T> rc = run<T, Audit>(cs, engaged, false, Pass::ref, written);
  const Out<T> rb = run<T, Audit>(cs, engaged, true, Pass::ref, written);
  note(t.ref, "Ref, contiguous", compare(rc, c, cs.P, cs.K, engaged));
  note(t.ref, "Ref, blocked", compare(rb, b, cs.P, cs.K, engaged));
}

template <class T>
Tally check_all(bool engaged, Kind kind, std::uint64_t seed) {
  Gen g(seed);
  Tally t;
  Case<T> cs;
  const int p0 = engaged ? 1 : 0;
  for (int P = p0; P <= kMaxPorts; ++P)
    for (const int K : {1, 2, 3, 4, 6})
      for (std::size_t N = 0; N <= 25; ++N)
        for (const std::size_t chunk : {std::size_t{4}, std::size_t{8}})
          for (const std::size_t extra : {std::size_t{0}, std::size_t{3}}) {
            cs.make(g, kind, N, P, K, chunk, extra);
            check_case<T, false>(cs, engaged, t);
            check_case<T, true>(cs, engaged, t);
          }
  return t;
}

template <class T>
void check_type(bool ftz) {
  for (const bool engaged : {true, false})
    for (const Kind kind : {Kind::moderate, Kind::zeros, Kind::subnormal, Kind::specials}) {
      const std::uint64_t seed =
          1000u * static_cast<std::uint64_t>(kind) + (engaged ? 7u : 3u) + (ftz ? 500u : 0u);
      const Tally t = check_all<T>(engaged, kind, seed);
      INFO((sizeof(T) == 8 ? "double" : "float")
           << (ftz ? ", flush-to-zero" : ", IEEE subnormals") << ", "
           << (engaged ? "fused_idle" : "lifted_idle") << ", " << name(kind) << ": " << t.cases
           << " cases (with a NaN output " << t.nan_out << ", a subnormal " << t.sub_out << ", a -0 "
           << t.neg_zero << "); blocked " << t.blocked << ", frozen copy " << t.legacy << ", Ref " << t.ref
           << " differ; " << t.written << " block elements written outside the modes; first: " << t.first);
      CHECK(t.cases == 2L * (kMaxPorts + 1 - (engaged ? 1 : 0)) * 5 * 26 * 2 * 2);
      CHECK(t.blocked == 0);
      CHECK(t.legacy == 0);
      CHECK(t.ref == 0);
      CHECK(t.written == 0);
      // what each kind is for occurs: NaN outputs, subnormal ones (IEEE), zeros of both signs
      if (kind == Kind::specials) CHECK(t.nan_out > 0);
      if (kind == Kind::specials) CHECK(t.nan_out < t.cases / 2);
      if (kind == Kind::subnormal && !ftz) CHECK(t.sub_out > t.cases / 4);
      if (kind == Kind::zeros) CHECK(t.neg_zero > t.cases / 4);
    }
}

}  // namespace

TEST_CASE("Idle passes: blocked columns give the contiguous bits, and the frozen copy's",
          "[substep][idle][layout]") {
  SECTION("IEEE subnormals") {
    check_type<double>(false);
    check_type<float>(false);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_type<double>(true);
    check_type<float>(true);
  }
}

// The zeros the passes write: from a state of signed zeros with a zero jump, each mode's mapped
// state is the sum of signed zero products, and its sign follows IEEE (+0 unless every term is
// -0): checked against the frozen copy above; here two cases pinned by hand, so that a pass that
// computes them in another order (or folds a negation) fails with a readable message.
TEST_CASE("Idle passes: zero states map to the zeros IEEE gives", "[substep][idle]") {
  // One mode, P = 1, K = 1, contiguous: q = -0, v = -0, dv = +0, c = 1: vj = fmadd(-1, +0, -0) =
  // -0 + -0 = -0; qk = fmadd(aqq, -0, aqv * -0) with aqq = aqv = 1: -0; uq e = 0 * 0: fmadd(+0, +0,
  // -0) = +0 (a sum of +0 and -0); so q stores +0.
  for (const bool lifted : {false, true}) {
    double q[1] = {-0.0}, v[1] = {-0.0}, mass[1] = {1.0}, stiff[1] = {1.0}, w0[1] = {1.0};
    const double c[1] = {1.0}, aqq[1] = {1.0}, aqv[1] = {1.0}, avq[1] = {1.0}, avv[1] = {1.0};
    const double fa[1] = {1.0}, fb[1] = {1.0}, uq[1] = {0.0}, uv[1] = {0.0}, phq[1] = {1.0}, phv[1] = {1.0};
    const double e[1] = {0.0};
    sd::IdleRow<double> r;
    r.n = 1;
    r.q = q;
    r.v = v;
    r.mass = mass;
    r.stiff = stiff;
    r.w[0] = w0;
    r.c = c;
    r.aqq = aqq;
    r.aqv = aqv;
    r.avq = avq;
    r.avv = avv;
    r.fa = fa;
    r.fb = fb;
    r.uq = uq;
    r.uv = uv;
    r.phq = phq;
    r.phv = phv;
    if (lifted) {
      sd::LiftedSums s;
      sd::lifted_idle_p<double, true>(1, r, 0.0, s);
      // no effort term: q = fmadd(1, -0, 1 * -0) = -0 + -0 = -0
      CHECK(identical(q[0], -0.0));
      CHECK(identical(v[0], -0.0));
      CHECK(identical(s.dy[0], 0.0));  // fmadd(1, (-0) - (-0) = +0, +0) = +0
    } else {
      sd::IdleSums s;
      sd::fused_idle_pk<double, true>(1, 1, r, 0.0, e, s);
      CHECK(identical(q[0], 0.0));  // + uq e = fmadd(+0, +0, -0) = +0
      CHECK(identical(v[0], 0.0));
      CHECK(identical(s.e2, 0.0));
    }
  }
}

namespace {

constexpr double kFs = 48000.0;

/// An A6 group of two strings (one unison's polarizations) with P interior ports (the damper's the
/// last) and N modes each, sub-stepped K times on a one-mode board, no hammer (every step idle):
/// the strings carved from an arena or from one StringLayout (blocks). BM_SubstepIdleLayout's
/// group (bench/bench_substep.cpp) at any port and mode count.
template <class T>
struct LayoutGroup {
  static constexpr int kStrings = 2;
  bdsm::StringKeySpec spec;
  std::unique_ptr<bdsm::HeapArena> arena;
  std::unique_ptr<bdsm::HeapArena> sarena;
  bdsm::ModalBank<T> board;
  bdsm::StringLayout<T> layout;
  bdsm::CBString<T> str[kStrings];
  bdsm::Cluster<T> host;
  bdsm::Cluster<T> fast;
  bdsm::SubstepGroup<T> group;

  LayoutGroup(int P, int N, int K, bool engaged, bool use_layout) {
    spec = bdsm::default_piano_key(60, kFs);
    spec.substeps = K;
    spec.damper = bdsm::default_piano_damper(60);
    const int total = kStrings * N;
    typename bdsm::Cluster<T>::Capacity hc;
    hc.banks = 1;
    hc.strings = kStrings;
    hc.ports = 0;
    hc.junctions = 0;
    hc.contacts = 0;
    hc.terms = 0;
    hc.host_ports = 1;
    hc.substep_groups = 1;
    typename bdsm::Cluster<T>::Capacity fc;
    fc.banks = 1;
    fc.strings = kStrings;
    fc.ports = 1;
    fc.junctions = 0;
    fc.contacts = 0;
    fc.terms = 0;
    fc.host_ports = 0;
    std::size_t bytes = bdsm::ModalBank<T>::required_bytes(1, 1) + 2 * bdsm::Cluster<T>::required_bytes(hc) +
                        bdsm::Cluster<T>::required_bytes(fc) +
                        bdsm::SubstepGroup<T>::required_bytes(total, K, total) + 32 * bdsm::Arena::kAlign;
    for (int k = 0; k < kStrings; ++k) bytes += bdsm::CBString<T>::required_bytes(N, P);
    arena = std::make_unique<bdsm::HeapArena>(bytes);
    bdsm::ModeCoeffs bc;
    REQUIRE(board.init(*arena, 1, 1, kFs) == bdsm::Status::ok);
    REQUIRE(bdsm::design_physical_mode(spec.board.mass_kg, spec.board.resistance_kg_s,
                                       spec.board.stiffness_n_m, kFs, bc) == bdsm::Status::ok);
    board.set_mode(0, bc);
    board.set_weight(0, 0, 1.0);
    board.prepare();
    if (use_layout) {
      const typename bdsm::StringLayout<T>::Capacity lc{kStrings, total, P + 1};
      sarena = std::make_unique<bdsm::HeapArena>(bdsm::StringLayout<T>::required_bytes(lc));
      REQUIRE(layout.init(*sarena, lc) == bdsm::Status::ok);
    }
    // the interior ports: the strike point, the pickup, the damper (the last), as many as P
    const double all[3] = {spec.hammer.strike_position, spec.pickup_position, spec.damper.position};
    double pos[3] = {};
    for (int t = 0; t < P; ++t) pos[t] = all[3 - P + t];
    for (int k = 0; k < kStrings; ++k) {
      const bdsm::StringPhysics sp = bdsm::StringKey<T>::polarized(spec, 0, k);
      if (use_layout)
        REQUIRE(str[k].init(layout, N, P, K * kFs) == bdsm::Status::ok);
      else
        REQUIRE(str[k].init(*arena, N, P, K * kFs) == bdsm::Status::ok);
      REQUIRE(bdsm::configure_cb_string(
                  str[k], sp, std::span<const double>(pos, static_cast<std::size_t>(P))) == bdsm::Status::ok);
      if (P > 0) {
        const double c_full =
            bdsm::damper_c_for_t60(sp, spec.damper.position, spec.damper.width_m, spec.damper.t60_s);
        REQUIRE(bdsm::configure_damper(str[k], sp, P - 1, spec.damper, c_full) == bdsm::Status::ok);
        if (!engaged) REQUIRE(str[k].set_dashpot(0.0) == bdsm::Status::ok);
      }
      CHECK(layout.holds(str[k]) == use_layout);
    }
    REQUIRE(host.init(*arena, hc, kFs) == bdsm::Status::ok);
    REQUIRE(host.add_bank(&board) == 0);
    REQUIRE(fast.init(*arena, fc, K * kFs) == bdsm::Status::ok);
    REQUIRE(group.init(*arena, &fast, K, total, total) == bdsm::Status::ok);
    const int gi = host.add_substep_group(&group);
    REQUIRE(gi >= 0);
    for (int k = 0; k < kStrings; ++k)
      REQUIRE(host.add_substep_string(gi, fast.add_string(&str[k]), 0, 0, k == 0 ? 1.0 : 0.5) >= 0);
    REQUIRE(host.prepare() == bdsm::Status::ok);
  }

  /// Every mode's state, every string's flows, the board's state and the last audit's sums.
  std::vector<double> snapshot() const {
    std::vector<double> out;
    for (const bdsm::CBString<T>& s : str) {
      const bdsm::ModalBank<T>& b = s.bank();
      for (int n = 0; n < b.modes(); ++n) {
        out.push_back(b.position(n));
        out.push_back(b.velocity(n));
      }
      for (int p = 0; p < b.ports(); ++p) {
        out.push_back(b.flow_end(p));
        out.push_back(b.flow_now(p));
      }
    }
    out.push_back(board.position(0));
    out.push_back(board.velocity(0));
    const bdsm::ClusterAudit& a = host.last_audit();
    out.push_back(a.dissipated);
    out.push_back(a.damper_dissipated);
    return out;
  }
};

struct GroupTally {
  long configs = 0;
  long steps = 0;
  long differ = 0;  // steps whose snapshots differ (a NaN as a NaN)
  long not_idle = 0;
  long neg_zero = 0;   // configurations whose states held a -0 at some step
  long subnormal = 0;  // ... a subnormal
  std::string first;
};

template <class T>
void check_groups(Kind kind, std::uint64_t seed, GroupTally& t) {
  Gen g(seed);
  constexpr int kSteps = 24;
  for (int P = 0; P <= 3; ++P)
    for (const bool engaged : {true, false}) {
      if (P == 0 && engaged) continue;  // no damper port
      for (int N = 1; N <= 24; ++N)
        for (const int K : {2, 5}) {
          LayoutGroup<T> a(P, N, K, engaged, false);
          LayoutGroup<T> b(P, N, K, engaged, true);
          // the same states in both: random; every one a zero of either sign; or every one zero or
          // subnormal in T (no larger value: the whole group stays at those magnitudes)
          const auto state = [&](double s) {
            if (kind == Kind::zeros) return g.zero();
            if (kind == Kind::subnormal) {
              if (g.coin(4)) return g.zero();
              const int e = sizeof(T) == 8 ? 1023 : 127;  // T's subnormals: below 2^(1 - e)
              return std::ldexp(g.u(), 1 - e - static_cast<int>(g.rng_() % 20));
            }
            return g.of(kind, s);
          };
          for (int k = 0; k < LayoutGroup<T>::kStrings; ++k)
            for (int n = 0; n < N; ++n) {
              const double q = state(1e-5);
              const double v = state(1e-2);
              a.str[k].bank().set_state(n, q, v);
              b.str[k].bank().set_state(n, q, v);
            }
          a.host.sync_boundaries();
          b.host.sync_boundaries();
          bool neg = false, sub = false;
          for (int step = 0; step < kSteps; ++step) {
            // the board driven, from the start for random states, after 12 steps for the others (so
            // that zero, subnormal and tiny states are mapped first, then left by the drive)
            const double f = kind != Kind::moderate && step < 12 ? 0.0 : 30.0 * std::sin(0.37 * step);
            for (LayoutGroup<T>* r : {&a, &b}) {
              r->host.external_bank_effort(0, 0, f);
              if (step % 2 == 0)
                r->host.template step<false>();
              else
                r->host.template step<true>();
            }
            const std::vector<double> x = a.snapshot();
            const std::vector<double> y = b.snapshot();
            ++t.steps;
            bool ok = x.size() == y.size();
            for (std::size_t i = 0; ok && i < x.size(); ++i) ok = same(x[i], y[i]);
            for (const double z : x) {  // a state's subnormal is T's (a float's, widened, is normal)
              neg = neg || (z == 0 && std::signbit(z));
              sub = sub || std::fpclassify(static_cast<T>(z)) == FP_SUBNORMAL;
            }
            if (!ok) {
              ++t.differ;
              if (t.first.empty()) {
                std::ostringstream s;
                s << "P " << P << (engaged ? " engaged" : " lifted") << ", N " << N << ", K " << K
                  << ", step " << step;
                for (std::size_t i = 0; i < x.size() && i < y.size(); ++i)
                  if (!same(x[i], y[i])) {
                    s << ": element " << i << " " << x[i] << " vs " << y[i];
                    break;
                  }
                t.first = s.str();
              }
            }
          }
          ++t.configs;
          t.neg_zero += neg ? 1 : 0;
          t.subnormal += sub ? 1 : 0;
          if (a.group.idle_steps() != kSteps || b.group.idle_steps() != kSteps) ++t.not_idle;
        }
    }
}

template <class T>
void check_group_type(bool ftz) {
  for (const Kind kind : {Kind::moderate, Kind::zeros, Kind::subnormal}) {
    GroupTally t;
    check_groups<T>(kind, 77 + 10u * static_cast<std::uint64_t>(kind) + (ftz ? 5u : 0u), t);
    INFO((sizeof(T) == 8 ? "double" : "float")
         << (ftz ? ", flush-to-zero" : ", IEEE subnormals") << ", " << name(kind) << ": " << t.configs
         << " configurations, " << t.steps << " steps; " << t.differ << " differ, " << t.not_idle
         << " not idle; with a -0 " << t.neg_zero << ", a subnormal " << t.subnormal
         << "; first: " << t.first);
    CHECK(t.configs == 7L * 24 * 2);
    CHECK(t.differ == 0);
    CHECK(t.not_idle == 0);
    if (kind == Kind::zeros) CHECK(t.neg_zero > t.configs / 4);
    if (kind == Kind::subnormal && !ftz) CHECK(t.subnormal > t.configs / 4);
  }
}

}  // namespace

TEST_CASE("Idle passes: A6 groups of StringLayout segments step as arena strings, bit for bit",
          "[substep][idle][layout]") {
  SECTION("IEEE subnormals") {
    check_group_type<double>(false);
    check_group_type<float>(false);
  }
  SECTION("flush-to-zero") {
    bdsm::DenormalGuard guard;
    check_group_type<double>(true);
    check_group_type<float>(true);
  }
}
