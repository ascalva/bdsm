// Leg B's scene digest (ADR-0003 2.1's Level 0; the P3 plan, P3.1; read-tests.md 3.2): P5b's
// verification harness (artifacts/m3/p5b/verify-p5b-r1, vb5.cpp) promoted into scripts/level0 and
// run on T21's scene library (tests/cpp/t21). Compiled unchanged against a base tree and the working
// tree (run.sh builds it with CMakeLists.txt here, against each tree's core, the working tree's
// scene library for both), so it calls the public API of the tree before P3 only. It steps each
// scene serially, in double and in float, with IEEE subnormals and with flush-to-zero
// (DenormalGuard), audited on odd samples (step<true>, process<true>) and plain on even ones, so
// that both forms of the step run, and after every sample it hashes every value the public
// accessors of the scene's parts show: positions, velocities, flows, external efforts, energies,
// the banks', clusters' and FDN's audits, contact states, boundary records, the sub-stepped
// groups' records, outputs and telemetry, each as its raw bits. The audits only after an audited
// sample (after a plain one last_audit() is stale), and the outputs an audited sample alone
// writes likewise. Coefficients (the banks' and strings', the host elimination, the groups'
// per-mode tables) are hashed after the build, after every control tick and at the end. No
// accessor shows a bank's applied efforts (only its external ones): they show through the flows,
// the modes and the audits. A cluster's port, junction and string counts, which no accessor
// reports, come from describe().
//
// Three digests per run, as kernel_digest.hpp's: nan1 hashes every NaN as one value and every other
// bit (Level 0's comparison: a NaN equals a NaN, signed zeros differ); raw hashes every bit, so a
// difference in NaN bits alone shows apart; zero hashes every zero as +0 and every NaN as one value,
// so a difference in zero signs alone shows apart (a Level-1 step of signed zeros, PROGRESS.md P5b).
//
// The observed doubles, a digest of their own. An assembly's process() writes its outputs as float;
// on a tree whose process() takes an observer (P3.3 on) the scene also shows the doubles it hands
// the observer, the outputs before their cast (Parts::observed), and a cast hides a change in the
// doubles it rounds: round 1 of P3.3 changed BridgeKey's mic channels from g (p + y) to g p + g y
// (its mutant D5), which moved 3,729 of 9,600 doubles of a struck key and none of their floats, and
// this digest's values passed it. So every sample's observed doubles are hashed into a second set of
// the three digests, printed as the run's "observed" field, apart from the run's digest: a tree from
// before the observer shows none and prints no such field, so the two trees' digests still compare
// (digests.py compares the field where both records carry it).
//
//   scene_digest [--length quick|tsan|full] [--scene NAME] [--precision double|float]
//                [--fp ieee|ftz] [--seed N] [--trace hashes|values] [--list] [--self-test]
//
// prints one line per run (every scene, precision and mode the options leave):
//   SCENE <name> <length> <precision> <fp> samples=<n> events=<applied>/<scheduled>
//         digest=<values>:<nan1>:<raw>:<zero> [observed=<values>:<nan1>:<raw>:<zero>]
//         nans=<n> negz=<n> subn=<n>
// (observed: a scene that shows observed doubles) or "SCENE <name> <length> <precision> <fp>
// error=<what>". digests.py scenes runs it per configuration and writes the records digests.py
// compare reads. --trace, for one scene, precision and mode, also prints after every sample a line
// per quantity, "T <sample> <label> <nan1 of its values>", or with values a line per value, "V
// <sample> <label> <index> <bits>", so the first line where two trees differ names the sample, the
// quantity, the index and both values (digests.py localize; the observed doubles' lines under the
// label "observed", after the sample's other lines). Sample -1 is the state after the build, -2 the
// end. --self-test (ctest's scene_digest_self_test) checks the hashing of values (a one-ulp change,
// a zero's sign, a NaN's payload, a subnormal, under flush-to-zero too), changes injected mid-run
// through the public API (one ulp in a hammer's velocity, a damper lifted with -0 against +0, NaNs
// of two payloads: each shows at its sample, in the digests it should and no other), the observed
// doubles (wired_key shows its seven at every sample, and one ulp in one of them shows at its sample
// in the observed digest alone; a cluster scene shows none), and the library (every scene builds at
// every length, its TSan cut's events all apply, a one-key scene's cut catches the hammer before it
// restrikes, two runs give one digest and one observed digest); exit status 1 on any failure.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "bdsm/assemblies/bridge.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/high_band_tail.hpp"
#include "bdsm/assemblies/key_chord.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/scene.hpp"
#include "t21/scenes.hpp"

namespace level0 {

using bdsm::t21::Length;

// ---- the digest ------------------------------------------------------------------------------------

/// splitmix64's mixer over a running hash (vb5's).
inline std::uint64_t mix(std::uint64_t h, std::uint64_t x) noexcept {
  std::uint64_t z = h ^ (x + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2));
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

enum class Trace : std::uint8_t { none, hashes, values };

/// A value's bits and its class, read from the bits alone through a volatile: under flush-to-zero
/// a subnormal compares equal to 0, so no floating-point comparison may decide a zero or a
/// subnormal (kernel_digest.hpp's reason).
struct Bits {
  std::uint64_t raw = 0;   ///< every bit
  std::uint64_t nan1 = 0;  ///< a NaN as one value
  std::uint64_t zero = 0;  ///< a NaN as one value, a zero as +0
  bool nan = false;
  bool negative_zero = false;
  bool subnormal = false;
};

template <class F>
Bits bits_of(F x) noexcept {
  static_assert(std::is_same_v<F, double> || std::is_same_v<F, float>);
  using U = std::conditional_t<sizeof(F) == 8, std::uint64_t, std::uint32_t>;
  constexpr int kBits = 8 * sizeof(F);
  constexpr int kMantissa = sizeof(F) == 8 ? 52 : 23;
  constexpr U kExponent = sizeof(F) == 8 ? U{0x7ff} : U{0xff};
  constexpr std::uint64_t kQuiet = sizeof(F) == 8 ? 0x7ff8000000000000ULL : 0x7fc00000ULL;
  volatile U vb = std::bit_cast<U>(x);
  const U b = vb;
  const U exponent = static_cast<U>((b >> kMantissa) & kExponent);
  const U mantissa = static_cast<U>(b & ((U{1} << kMantissa) - 1));
  const U magnitude = static_cast<U>(b & ~(U{1} << (kBits - 1)));
  Bits r;
  r.raw = b;
  r.nan = exponent == kExponent && mantissa != 0;
  r.subnormal = exponent == 0 && mantissa != 0;
  r.negative_zero = magnitude == 0 && b != 0;
  r.nan1 = r.nan ? kQuiet : r.raw;
  r.zero = r.nan ? kQuiet : (magnitude == 0 ? 0 : r.raw);
  return r;
}

/// A run's three digests, its counts and its trace. Values go in under a label (the quantity:
/// "<path>.<name>", the path pushed by Scope); with a trace, every sample's labels and values print.
class Digest {
 public:
  explicit Digest(Trace trace = Trace::none) : trace_(trace) {}

  void add(double x) noexcept { add_bits(bits_of(x)); }
  void add(float x) noexcept { add_bits(bits_of(x)); }
  void add_int(long long i) noexcept {
    const auto u = static_cast<std::uint64_t>(i);
    add_bits(Bits{u, u, u, false, false, false});
  }
  void add_bool(bool b) noexcept { add_int(b ? 1 : 0); }

  /// The quantity the next values belong to (a literal or a string that outlives the call).
  void label(const char* name) {
    flush();
    if (trace_ != Trace::none) {
      label_ = path_;
      label_ += name;
    }
    index_ = 0;
    label_hash_ = 0x5555;
  }
  void push(const std::string& part) {
    flush();
    stack_.push_back(path_.size());
    path_ += part;
    path_ += '.';
  }
  void pop() {
    flush();
    path_.resize(stack_.back());
    stack_.pop_back();
  }
  /// Sample k's values begin (-1: the build's, -2: the end's) and end.
  void begin_sample(std::int64_t k) noexcept { sample_ = k; }
  void end_sample() { flush(); }

  [[nodiscard]] std::uint64_t values() const noexcept { return n_; }
  [[nodiscard]] std::uint64_t nan1() const noexcept { return nan1_; }
  [[nodiscard]] std::uint64_t raw() const noexcept { return raw_; }
  [[nodiscard]] std::uint64_t zero() const noexcept { return zero_; }
  [[nodiscard]] std::uint64_t nans() const noexcept { return nans_; }
  [[nodiscard]] std::uint64_t negative_zeros() const noexcept { return negz_; }
  [[nodiscard]] std::uint64_t subnormals() const noexcept { return subn_; }

 private:
  void add_bits(const Bits& b) noexcept {
    ++n_;
    raw_ = mix(raw_, b.raw);
    nan1_ = mix(nan1_, b.nan1);
    zero_ = mix(zero_, b.zero);
    nans_ += b.nan ? 1 : 0;
    negz_ += b.negative_zero ? 1 : 0;
    subn_ += b.subnormal ? 1 : 0;
    if (trace_ == Trace::none) return;
    if (trace_ == Trace::values)
      std::printf("V %lld %s %d %016llx\n", static_cast<long long>(sample_), label_.c_str(), index_,
                  static_cast<unsigned long long>(b.raw));
    label_hash_ = mix(label_hash_, b.nan1);
    ++index_;
    pending_ = true;
  }
  void flush() {
    if (trace_ == Trace::hashes && pending_)
      std::printf("T %lld %s %d %016llx\n", static_cast<long long>(sample_), label_.c_str(), index_,
                  static_cast<unsigned long long>(label_hash_));
    pending_ = false;
  }

  Trace trace_;
  std::uint64_t n_ = 0, nans_ = 0, negz_ = 0, subn_ = 0;
  std::uint64_t raw_ = 0x1111, nan1_ = 0x2222, zero_ = 0x3333;
  std::string path_;
  std::vector<std::size_t> stack_;
  std::string label_;
  std::uint64_t label_hash_ = 0x5555;
  int index_ = 0;
  bool pending_ = false;
  std::int64_t sample_ = -1;
};

/// Pushes "<name>" (or "<name><index>") onto the digest's path for its lifetime.
class Scope {
 public:
  Scope(Digest& d, const char* name, int index = -1) : d_(d) {
    std::string part(name);
    if (index >= 0) part += std::to_string(index);
    d_.push(part);
  }
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;
  ~Scope() { d_.pop(); }

 private:
  Digest& d_;
};

// ---- the parts' accessors ------------------------------------------------------------------------

/// What a cluster's public API does not count: its solver ports, junctions and strings, read from
/// describe()'s entries ("port<p>=...", "rigid[...]" or "spring[...]", "string<s>->...").
struct Shape {
  int ports = 0;
  int junctions = 0;
  int strings = 0;
};

template <class T>
Shape shape_of(const bdsm::Cluster<T>& c) {
  const std::string s = c.describe();
  Shape sh;
  std::size_t pos = 0;
  while (pos < s.size()) {
    std::size_t end = s.find("; ", pos);
    if (end == std::string::npos) end = s.size();
    const std::string_view e(s.data() + pos, end - pos);
    if (e.starts_with("string"))
      ++sh.strings;
    else if (e.starts_with("port"))
      ++sh.ports;
    else if (e.starts_with("rigid[") || e.starts_with("spring["))
      ++sh.junctions;
    pos = end + 2;
  }
  return sh;
}

/// What a sample's hashing needs to know: whether it was audited, whether it ends a control tick
/// (or is the build's or the end's: coefficients then too), and the clusters' shapes.
struct When {
  bool audited = false;
  bool coefficients = false;
};

class Hasher {
  /// R0^(K) of group string s at the last host step: SubstepGroup::relation where the tree has it (a quiet
  /// key's slow record may hold the coming step's), else the slow record's.
  template <class G>
  static double relation_of(const G& g, int s) {
    if constexpr (requires { g.relation(s); })
      return g.relation(s);
    else
      return g.string(s).slow.R0;
  }

 public:
  explicit Hasher(Digest& d) : d_(d) {}

  template <class T>
  void bank(const bdsm::ModalBank<T>& b, const When& w) {
    if (!b.initialized()) {
      d_.label("uninitialized");
      d_.add_int(0);
      return;
    }
    d_.label("state");
    d_.add_bool(b.asleep());
    d_.add_bool(b.prepared());
    d_.label("modes");
    for (int n = 0; n < b.modes(); ++n) {
      d_.add(b.position(n));
      d_.add(b.velocity(n));
    }
    d_.label("ports");
    for (int p = 0; p < b.ports(); ++p) {
      d_.add(b.flow_now(p));
      d_.add(b.flow_free(p));
      d_.add(b.flow_end(p));
      d_.add(b.external_effort(p));
      d_.add(b.port_displacement(p));
    }
    d_.label("energy");
    d_.add(b.energy());
    if (w.audited) {
      d_.label("audit");
      const bdsm::BankStepAudit& au = b.last_audit();
      d_.add(au.dissipated);
      d_.add(au.port_work);
      d_.add(au.ext_work);
      d_.add(au.gross_work);
      d_.add(au.discarded);
      d_.add(au.element_dissipated);
    }
    d_.label("elements");
    for (int e = 0; e < b.elements(); ++e) {
      d_.add(b.element_position(e));
      d_.add(b.element_velocity(e));
      d_.add(b.element_drive(e));
      d_.add(b.element_energy(e));
    }
    if (!w.coefficients) return;
    d_.label("coefficients");
    d_.add_int(b.modes());
    d_.add_int(b.ports());
    d_.add(b.fs());
    d_.add(b.step());
    d_.add_bool(b.sleep_enabled());
    d_.add_bool(b.sleep_locked());
    d_.add(b.sleep_energy());
    d_.add(b.sleep_hold());
    d_.add_int(b.sleep_hold_ticks());
    d_.label("mode_coefficients");
    for (int n = 0; n < b.modes(); ++n) {
      d_.add(b.y0(n));
      d_.add(b.c_q(n));
      d_.add(b.delta(n));
      d_.add(b.mass(n));
      d_.add(b.stiffness(n));
      for (int p = 0; p < b.ports(); ++p) d_.add(b.weight(p, n));
    }
    d_.label("port_coefficients");
    for (int p = 0; p < b.ports(); ++p) {
      d_.add(b.quiet_effort(p));
      for (int q = 0; q < b.ports(); ++q) d_.add(b.Y0(p, q));
    }
    d_.label("element_coefficients");
    for (int e = 0; e < b.elements(); ++e) {
      d_.add_int(b.element_port(e));
      d_.add(b.element_y0(e));
      d_.add(b.element_mass(e));
      d_.add(b.element_stiffness(e));
      d_.add(b.element_drive_gain(e));
    }
  }

  template <class T>
  void string(const bdsm::CBString<T>& s, const When& w) {
    if (!s.initialized()) {
      d_.label("uninitialized");
      d_.add_int(0);
      return;
    }
    {
      Scope b(d_, "bank");
      bank(s.bank(), w);
    }
    d_.label("boundary");
    d_.add(s.u_b());
    d_.add(s.v_b());
    d_.add(s.v_b_start());
    d_.add(s.R0());
    d_.add(s.Z());
    d_.add_int(s.layout_segment());
    d_.label("interior");
    for (int i = 0; i < s.interior_ports(); ++i) {
      d_.add(s.flow_now(i));
      d_.add(s.flow_end(i));
      d_.add(s.ftilde(i));
      d_.add(s.G(i));
    }
    d_.label("energy");
    d_.add(s.energy());
    d_.label("dashpot");
    d_.add_int(s.dashpot_port());
    d_.add(s.dashpot());
    d_.add(s.dashpot_gain());
    d_.add_bool(s.dashpot_engaged());
    const bdsm::CBDashpot& dp = s.dashpot_state();
    d_.add_int(dp.port);
    d_.add(dp.c);
    d_.add(dp.g);
    d_.add(dp.G_d);
    d_.add(dp.f0);
    d_.add(dp.s);
    if (!w.coefficients) return;
    d_.label("coefficients");
    d_.add_int(s.interior_ports());
    d_.add_int(s.beta_port());
    d_.add(s.residual_mass());
    d_.add(s.schur_mass());
    d_.add(s.boundary_mass());
    d_.add(s.boundary_stiffness());
    for (int i = 0; i < s.interior_ports(); ++i) {
      d_.add(s.psi(i));
      for (int j = 0; j < s.interior_ports(); ++j) d_.add(s.Y(i, j));
    }
  }

  template <class T>
  void cluster(const bdsm::Cluster<T>& c, const When& w) {
    const Shape sh = shape(c);
    d_.label("time");
    d_.add_int(c.sample_time());
    d_.add_bool(c.prepared());
    d_.add_bool(c.owned_by_host());
    d_.label("energy");
    d_.add(c.energy());
    if (w.audited) {
      d_.label("audit");
      const bdsm::ClusterAudit& au = c.last_audit();
      d_.add(au.dissipated);
      d_.add(au.ext_work);
      d_.add(au.constraint_work);
      d_.add(au.contact_dissipated);
      d_.add(au.contact_actual_dissipated);
      d_.add(au.contact_actual_dissipated_min);
      d_.add(au.gross_work);
      d_.add(au.prediction_error);
      d_.add(au.high_band_dissipated);
      d_.add(au.damper_dissipated);
      d_.add(au.parametric_work);
    }
    d_.label("contacts");
    // A tree with the live set (ADR-0003 4.4) poses no problem for a contact that cannot close: the two
    // fields that describe it filled in as a solve over every contact leaves them, so that the trees' digests
    // are of the same values. No step reads them.
    if constexpr (requires { const_cast<bdsm::Cluster<T>&>(c).complete_idle_contacts(); })
      const_cast<bdsm::Cluster<T>&>(c).complete_idle_contacts();
    for (int k = 0; k < c.contacts(); ++k) {
      const bdsm::ContactState& cs = c.contact_state(k);
      d_.add(cs.force);
      d_.add(cs.compression);
      d_.add(cs.rate);
      d_.add_int(cs.iterations);
      d_.add_bool(cs.active);
      d_.add_bool(cs.converged);
      d_.add(cs.start_compression);
      d_.add(cs.free_increment);
      d_.add(cs.half_T_b);
      d_.add(cs.warm_start);
      d_.add_bool(c.contact_row_fresh(k));
    }
    d_.label("counters");
    d_.add_int(static_cast<long long>(c.newton_failures()));
    d_.add_int(static_cast<long long>(c.newton_iterations()));
    d_.add_int(static_cast<long long>(c.contact_law_evaluations()));
    d_.add_int(static_cast<long long>(c.contact_fallback_sweeps()));
    d_.add_int(static_cast<long long>(c.contact_freezes()));
    d_.add_int(static_cast<long long>(c.contact_glues()));
    d_.add_int(static_cast<long long>(c.contact_unverified()));
    d_.add_int(c.substep_last_solves());
    d_.add_int(c.substep_max_solves());
    d_.add_int(c.staged_strings());
    d_.add_int(c.host_updates());
    d_.add(c.host_min_pivot());
    d_.label("host_update");
    const bdsm::HostUpdateReport& hu = c.last_host_update();
    d_.add_int(hu.sample);
    d_.add_int(hu.strings);
    d_.add_int(hu.rows);
    d_.add_int(hu.rank_one_rows);
    d_.add_int(hu.woodbury_rows);
    d_.add_int(hu.rebuilt_blocks);
    d_.add_bool(hu.topology_rebuild);
    d_.add_bool(hu.junctions_refactored);
    d_.add_int(hu.contact_rows);
    d_.add_int(hu.contact_diagonals);
    d_.add(hu.min_denominator);
    if (w.audited) d_.add(hu.parametric_work);
    d_.label("ports");
    for (int p = 0; p < sh.ports; ++p) d_.add(c.port_flow(p));
    d_.label("junctions");
    for (int j = 0; j < sh.junctions; ++j) {
      d_.add(c.junction_force(j));
      d_.add(c.junction_extension(j));
    }
    d_.label("strings");
    for (int s = 0; s < sh.strings; ++s) {
      d_.add(c.string_reaction(s));
      d_.add_bool(c.string_dashpot_engaged(s));
      d_.add_bool(c.substepped(s));
    }
    d_.label("host_rows");
    for (int a = 0; a < c.host_ports(); ++a) {
      const auto r = c.host_row(a);
      d_.add(r.rhs);
      d_.add(r.r0h);
      d_.add(r.ge);
      d_.add(r.delta0);
      d_.add(r.delta);
      d_.add(c.host_Z(a));
    }
    for (int g = 0; g < c.substep_groups(); ++g) {
      Scope sg(d_, "group", g);
      group(c.substep_group(g), w);
    }
    if (!w.coefficients) return;
    d_.label("shape");
    d_.add_int(sh.ports);
    d_.add_int(sh.junctions);
    d_.add_int(sh.strings);
    d_.add_int(c.contacts());
    d_.add_int(c.substep_groups());
    d_.add_int(c.host_ports());
    d_.add_int(c.string_runs());
    d_.add(c.fs());
    d_.label("string_rows");
    for (int s = 0; s < sh.strings; ++s) {
      d_.add_int(c.string_host_row(s));
      d_.add_int(c.string_run(s));
    }
    d_.label("elimination");
    for (int a = 0; a < c.host_ports(); ++a) {
      d_.add_int(c.host_bank_port(a));
      for (const int m : c.host_row_members(a)) d_.add_int(m);
      for (int b = 0; b < c.host_ports(); ++b) {
        d_.add(c.host_MY(a, b));
        d_.add(c.host_Y(a, b));
        d_.add(c.host_M(a, b));
      }
    }
    d_.label("contact_laws");
    for (int k = 0; k < c.contacts(); ++k) {
      const bdsm::ContactLaw& law = c.contact_law(k);
      d_.add(law.k);
      d_.add(law.alpha);
      d_.add(law.c);
    }
    d_.label("admittance");
    for (int p = 0; p < sh.ports; ++p)
      for (int q = 0; q < sh.ports; ++q) d_.add(c.effective_admittance(p, q));
  }

  template <class T>
  void group(const bdsm::SubstepGroup<T>& g, const When& w) {
    d_.label("state");
    d_.add_bool(g.initialized());
    if (!g.initialized()) return;
    d_.add_int(g.substeps());
    d_.add_int(g.strings());
    d_.add_int(g.last_runs());
    d_.add_bool(g.last_active());
    d_.add_bool(g.last_failed());
    d_.add_int(static_cast<long long>(g.runs()));
    d_.add_int(g.max_runs());
    d_.add_int(static_cast<long long>(g.commits()));
    d_.add_bool(g.explicit_reference());
    // The group's own bounds (add_substep_group refuses more), so that a scene can never make the
    // digest read past its arrays.
    const int K = std::min(g.substeps(), bdsm::SubstepString<T>::kMaxSteps);
    for (int s = 0; s < g.strings() && s < bdsm::SubstepGroup<T>::kMaxStrings; ++s) {
      Scope ss(d_, "string", s);
      d_.label("held");
      d_.add(g.impedance(s));
      d_.add(g.gamma(s));
      d_.add_bool(g.dashpot_engaged(s));
      const bdsm::SubstepString<T>& st = g.string(s);
      d_.add_int(st.fast);
      d_.add_int(st.outer);
      d_.add_int(st.modes);
      d_.add_int(st.ports);
      d_.add_int(st.dport);
      d_.add_bool(st.engaged);
      d_.add_bool(st.stale);
      d_.add_bool(st.cached && st.engaged);  // without a running dashpot a quiet key keeps the sums, too
      d_.add(st.vhat);
      d_.add(st.vhat_prev);
      d_.add(st.vrun);
      d_.add(st.vjudged);
      d_.add(st.e_rel);
      d_.add(st.flowb0);
      d_.add(st.eacc);
      d_.add(st.cached && st.engaged ? st.xnext : 0.0);
      d_.add_int(static_cast<long long>(st.edits));
      d_.add_int(static_cast<long long>(st.coeffs));
      d_.label("slow");
      d_.add(st.slow.T);
      d_.add(st.slow.m_bb);
      d_.add(st.slow.k_bb);
      d_.add(st.slow.schur_mass);
      d_.add(st.slow.residual_mass);
      d_.add(st.slow.Z);
      d_.add(relation_of(g, s));
      d_.add(st.slow.u_b);
      d_.add(st.slow.v_b);
      d_.add(st.slow.v_b_now);
      d_.label("relation");
      d_.add(st.mc2);
      d_.add(st.xr);
      d_.add(st.psid);
      d_.add(st.ydd);
      d_.add(st.xr0);
      d_.add(st.dterm);
      for (int i = 0; i < bdsm::SubstepString<T>::kMaxPorts; ++i) {
        d_.add(st.W[i]);
        d_.add(st.R[i]);
        d_.add(st.G[i]);
        d_.add(st.G0[i]);
        d_.add(st.psi[i]);
        d_.add(st.ext[i]);
        for (int j = 0; j <= K; ++j) d_.add(st.Y[i][j]);
      }
      for (int j = 0; j < K; ++j) {
        d_.add(st.ell[j]);
        d_.add(st.pij[j]);
        d_.add(st.ku[j]);
        d_.add(st.er[j]);
        d_.add(st.rbd[j]);
        d_.add(st.pj[j]);
      }
      d_.label("dash");
      d_.add_int(st.dash.port);
      d_.add(st.dash.c);
      d_.add(st.dash.g);
      d_.add(st.dash.G_d);
      d_.add(st.dash.f0);
      d_.add(st.dash.s);
      d_.label("snapshot");
      span(st.q0);
      span(st.v0);
      if (w.audited) {
        d_.label("audit");
        d_.add(st.qd);
        d_.add(st.drun);
        d_.add(st.cross);
        d_.add(st.ddrun);
        d_.add(st.dcross);
        span(st.rho);
        span(st.vscr);
      }
      if (w.coefficients) {
        d_.label("tables");
        for (const std::span<double>* t : {&st.c, &st.aqq, &st.aqv, &st.avq, &st.avv, &st.fa, &st.fb, &st.rq,
                                           &st.rv, &st.phq, &st.phv, &st.uq, &st.uv})
          span(*t);
      }
    }
    const bdsm::Cluster<T>* fast = g.fast();
    const int contacts = fast != nullptr ? fast->contacts() : 0;
    for (int c = 0; c < contacts && c < bdsm::SubstepGroup<T>::kMaxContacts; ++c) {
      Scope sc(d_, "contact", c);
      d_.label("run");
      d_.add(g.mean_force(c));
      d_.add_int(g.contact_substeps(c));
      const bdsm::SubstepContact& rc = g.run_contact(c);
      for (int j = 0; j < K; ++j) {
        d_.add(rc.F[j]);
        d_.add(rc.xs[j]);
        d_.add(rc.xe[j]);
      }
      for (int j = 0; j <= K; ++j) d_.add(rc.d[j]);
      d_.add(rc.mean_force);
      d_.add_int(rc.on_substeps);
      d_.add(rc.d0);
      d_.add(rc.F_prev);
      d_.add(rc.F_prev2);
      d_.add(g.last_active() ? rc.rate0 : 0.0);  // the predicate's, which a quiet key does not ask
      d_.add_int(rc.n_str);
      for (int t = 0; t < rc.n_str && t < bdsm::SubstepContact::kMaxTerms; ++t) {
        d_.add_int(rc.str[t]);
        d_.add_int(rc.port[t]);
        d_.add(rc.coeff[t]);
        d_.add(rc.w_abs[t]);
        d_.add(rc.w_jump[t]);
        d_.add(rc.c_psi[t]);
      }
    }
  }

  template <class T>
  void bridge(const bdsm::TwoAxisBridge<T>& br, const When& w) {
    d_.label("state");
    d_.add_bool(br.ready());
    if (!br.ready()) return;
    {
      Scope b(d_, "board");
      bank(br.board(), w);
    }
    d_.label("volume");
    d_.add_bool(br.volume_velocity_available());
    if (br.volume_velocity_available()) d_.add(br.volume_velocity());
    d_.label("drive");
    d_.add(br.drive().last_energy());
    if (!w.coefficients) return;
    d_.label("coefficients");
    d_.add_int(br.segments());
    d_.add_int(br.mics());
    d_.add(br.band_edge_hz());
    d_.add(br.modal_density_per_hz());
    d_.add(br.loss_factor());
    d_.add_int(br.drive().channels());
    d_.add(br.drive().cutoff_hz());
    for (int e = 0; e < br.high_band_elements(); ++e) {
      const bdsm::HighBandElement& el = br.high_band_element(e);
      d_.add_int(el.segment);
      d_.add(el.resistance_kg_s);
      d_.add(el.stiffness_n_m);
      d_.add(el.mass_kg);
      d_.add_int(br.element_port(el));
    }
  }

  template <class T>
  void tail(const bdsm::HighBandTail<T>& t, const When& w) {
    d_.label("state");
    d_.add_bool(t.ready());
    if (!t.ready()) return;
    d_.add(t.energy());
    for (int m = 0; m < bdsm::fdn::kMics; ++m) d_.add(t.out(m));
    if (w.audited) {
      d_.label("audit");
      const bdsm::FdnAudit& au = t.last_audit();
      d_.add(au.input);
      d_.add(au.coupling);
      d_.add(au.dissipated);
      d_.add(au.gross);
    }
    if (!w.coefficients) return;
    d_.label("coefficients");
    const bdsm::FdnTail<T>& net = t.network();
    d_.add_int(t.drive_channels());
    d_.add_int(net.lines());
    d_.add(net.feedback_scale());
    d_.add(net.feedback_loss());
    d_.add_int(net.total_delay());
    d_.add_int(net.sections());
    d_.add(net.fit_error());
    d_.add(net.length_spread());
    for (int i = 0; i < net.lines(); ++i) {
      d_.add_int(net.line_length(i));
      for (int m = 0; m < bdsm::fdn::kMics; ++m) d_.add(net.mic_tap(m, i));
    }
  }

  template <class T>
  void damper(const bdsm::DamperDriver<T>& dd, int strings) {
    d_.label("dampers");
    d_.add_int(dd.dampers());
    for (int k = 0; k < dd.dampers(); ++k) d_.add(dd.engagement(k));
    d_.add_int(dd.blocked_strings());
    d_.add_int(static_cast<long long>(dd.commits()));
    d_.add_int(static_cast<long long>(dd.failed_commits()));
    for (int s = 0; s < strings; ++s) {
      d_.add(dd.full(s));
      d_.add(dd.applied(s));
      d_.add_bool(dd.blocked(s));
    }
  }

  template <class T>
  void chord(const bdsm::KeyChord<T>& ch, const When& w) {
    d_.label("state");
    d_.add_bool(ch.ready());
    if (!ch.ready()) return;
    d_.add(ch.energy());
    d_.add_int(static_cast<long long>(ch.newton_failures()));
    if (w.audited) {
      d_.label("balance");
      d_.add(ch.max_balance_error());
    }
    {
      Scope sc(d_, "cluster");
      cluster(ch.cluster(), w);
    }
    {
      Scope sb(d_, "bridge");
      bridge(ch.bridge(), w);
    }
    for (int k = 0; k < ch.spec().keys; ++k) {
      Scope sk(d_, "key", k);
      d_.label("ids");
      d_.add_int(ch.segment(k));
      for (int i = 0; i < ch.spec().key[k].unison; ++i) d_.add_int(ch.contact_id(k, i));
      if (ch.spec().key[k].substeps > 0) {
        Scope sf(d_, "fast");
        cluster(ch.contact_cluster(k), w);
      }
    }
  }

  template <class T>
  void bridge_key(bdsm::BridgeKey<T>& key, const When& w) {
    d_.label("state");
    d_.add_bool(key.ready());
    if (!key.ready()) return;
    d_.add(key.energy());
    d_.add(key.fdn_energy());
    d_.add_int(key.segment());
    if (w.audited) {
      d_.label("balance");
      d_.add(key.max_balance_error());
    }
    {
      Scope sc(d_, "cluster");
      cluster(std::as_const(key).cluster(), w);
    }
    if (key.spec().key.substeps > 0) {
      Scope sf(d_, "fast");
      cluster(std::as_const(key).contact_cluster(), w);
    }
    {
      Scope sb(d_, "bridge");
      bridge(std::as_const(key).bridge(), w);
    }
    {
      Scope sh(d_, "hammer");
      bank(std::as_const(key.hammer()), w);
    }
    {
      Scope st(d_, "tail");
      tail(std::as_const(key).tail(), w);
    }
    d_.label("ids");
    for (int m = 0; m < bdsm::fdn::kMics; ++m) d_.add(key.fdn_gain(m));
    for (int u = 0; u < key.spec().key.unison; ++u) {
      d_.add_int(key.contact_id(u));
      for (int p = 0; p < 2; ++p) {
        Scope ss(d_, "string", 2 * u + p);
        string(std::as_const(key.string(u, p)), w);
      }
    }
  }

  template <class T>
  void string_key(bdsm::StringKey<T>& key, const When& w) {
    d_.label("state");
    d_.add_bool(key.ready());
    if (!key.ready()) return;
    d_.add(key.energy());
    d_.add_int(static_cast<long long>(key.newton_failures()));
    d_.add_int(static_cast<long long>(key.newton_iterations()));
    if (w.audited) {
      d_.label("balance");
      d_.add(key.max_balance_error());
    }
    {
      Scope sc(d_, "cluster");
      cluster(key.cluster(), w);
    }
    if (key.spec().substeps > 0) {
      Scope sf(d_, "fast");
      cluster(std::as_const(key).contact_cluster(), w);
    }
    {
      Scope sh(d_, "hammer");
      bank(key.hammer(), w);
    }
    {
      Scope sb(d_, "board");
      bank(key.board(), w);
    }
    {
      Scope sd(d_, "damper");
      damper(std::as_const(key).damper(), 2 * key.spec().unison);
    }
    d_.label("ids");
    for (int u = 0; u < key.spec().unison; ++u) {
      d_.add_int(key.contact_id(u));
      d_.add_int(key.string_modes(u));
      for (int p = 0; p < 2; ++p) {
        Scope ss(d_, "string", 2 * u + p);
        string(key.string(u, p), w);
      }
    }
  }

  template <class T>
  void parts(const bdsm::t21::Parts<T>& p, const When& w) {
    for (std::size_t i = 0; i < p.clusters.size(); ++i) {
      Scope s(d_, "cluster", static_cast<int>(i));
      cluster(*p.clusters[i], w);
    }
    for (std::size_t i = 0; i < p.banks.size(); ++i) {
      Scope s(d_, "bank", static_cast<int>(i));
      bank(*p.banks[i], w);
    }
    for (std::size_t i = 0; i < p.strings.size(); ++i) {
      Scope s(d_, "string", static_cast<int>(i));
      string(*p.strings[i], w);
    }
    for (std::size_t i = 0; i < p.chords.size(); ++i) {
      Scope s(d_, "chord", static_cast<int>(i));
      chord(*p.chords[i], w);
    }
    for (std::size_t i = 0; i < p.bridge_keys.size(); ++i) {
      Scope s(d_, "bridge_key", static_cast<int>(i));
      bridge_key(*p.bridge_keys[i], w);
    }
    for (std::size_t i = 0; i < p.string_keys.size(); ++i) {
      Scope s(d_, "string_key", static_cast<int>(i));
      string_key(*p.string_keys[i], w);
    }
    for (std::size_t i = 0; i < p.bridges.size(); ++i) {
      Scope s(d_, "bridge", static_cast<int>(i));
      bridge(*p.bridges[i], w);
    }
    for (std::size_t i = 0; i < p.tails.size(); ++i) {
      Scope s(d_, "tail", static_cast<int>(i));
      tail(*p.tails[i], w);
    }
    for (std::size_t i = 0; i < p.dampers.size(); ++i) {
      Scope s(d_, "dampers", static_cast<int>(i));
      damper(*p.dampers[i].driver, p.dampers[i].strings);
    }
    d_.label("outputs");
    for (const std::span<const float> o : p.float_outputs)
      for (const float x : o) d_.add(x);
    for (const std::span<const double> o : p.double_outputs)
      for (const double x : o) d_.add(x);
    if (w.audited) {
      d_.label("audit_outputs");
      for (const std::span<const double> o : p.audit_outputs)
        for (const double x : o) d_.add(x);
    }
  }

 private:
  template <class F>
  void span(std::span<F> s) {
    for (const F x : s) d_.add(x);
  }
  template <class T>
  Shape shape(const bdsm::Cluster<T>& c) {
    const auto it = shapes_.find(&c);
    if (it != shapes_.end()) return it->second;
    const Shape sh = shape_of(c);
    shapes_.emplace(&c, sh);
    return sh;
  }

  Digest& d_;
  std::map<const void*, Shape> shapes_;
};

// ---- a run ----------------------------------------------------------------------------------------

/// One run's outcome: whether the scene built and ran (else the error), its samples and events (all
/// scheduled, and those applied), its digests, and the digests of its observed doubles when the
/// scene shows any (observing: an assembly scene on a tree whose process() takes an observer).
struct Result {
  bool ok = false;
  std::string error;
  std::int64_t samples = 0;
  std::size_t events = 0;
  std::size_t applied = 0;
  Digest digest;
  bool observing = false;  ///< the scene shows observed doubles (Parts::observed not empty)
  Digest observed;         ///< their digests (values, nan1, raw, zero), when observing
};

/// The self-test's hold on a run: before the step of sample `at`, `inject` changes the scene's
/// state (through its parts' non-const accessors), and after that step, before its hashing, `after`
/// changes what the scene shows (either may be null); after every sample the run's digests so far go
/// into nan1, raw and zero, and its observed digest's nan1 into observed (index k: sample k).
template <class T>
struct Probe {
  std::int64_t at = -1;
  void (*inject)(const bdsm::t21::Parts<T>&) = nullptr;
  std::vector<std::uint64_t> nan1, raw, zero;
  std::vector<std::uint64_t> observed;
  void (*after)(const bdsm::t21::Parts<T>&) = nullptr;
};

/// The observed doubles the scene shows after a sample (Parts::observed: an assembly's outputs before
/// their cast, on a tree whose process() takes an observer) into d, under the label "observed", in
/// Parts' order.
template <class T>
void hash_observed(Digest& d, const bdsm::t21::Parts<T>& p) {
  d.label("observed");
  for (const std::span<const double> o : p.observed)
    for (const double x : o) d.add(x);
}

/// Builds scene `e` at `length` and steps it serially (FTZ: under a DenormalGuard, the build not),
/// hashing every sample. Odd samples are audited.
template <class T>
Result run(const bdsm::t21::SceneEntry<T>& e, Length length, std::uint64_t seed, bool ftz, Trace trace,
           Probe<T>* probe = nullptr) {
  Result r;
  r.digest = Digest(trace);
  std::unique_ptr<bdsm::t21::Scene<T>> scene = e.build(length, seed);
  if (!scene) {
    r.error = "build";
    return r;
  }
  if (std::strcmp(scene->name(), e.name) != 0) {
    r.error = "name";
    return r;
  }
  const std::span<const bdsm::t21::Event> events = scene->events();
  for (std::size_t i = 1; i < events.size(); ++i)
    if (events[i].sample < events[i - 1].sample) {
      r.error = "events_out_of_order";
      return r;
    }
  for (const bdsm::t21::Event& ev : events)
    if (ev.sample < 0 || ev.sample >= scene->samples()) {
      r.error = "event_outside";
      return r;
    }
  Hasher h(r.digest);
  // The observed doubles go into their own digest, after the sample's other values (the file
  // comment): a tree without them prints the same run digest as one with them.
  r.observing = !scene->parts().observed.empty();
  r.observed = Digest(trace);
  const auto observe = [&r, &scene](std::int64_t k) {
    if (!r.observing) return;
    r.observed.begin_sample(k);
    hash_observed(r.observed, scene->parts());
    r.observed.end_sample();
  };
  std::unique_ptr<bdsm::DenormalGuard> guard;
  if (ftz) guard = std::make_unique<bdsm::DenormalGuard>();
  r.digest.begin_sample(-1);
  h.parts(scene->parts(), When{false, true});
  r.digest.end_sample();
  observe(-1);
  std::size_t next = 0;
  for (std::int64_t k = 0; k < scene->samples(); ++k) {
    r.digest.begin_sample(k);
    for (; next < events.size() && events[next].sample == k; ++next)
      r.applied += scene->apply(events[next]) ? 1 : 0;
    if (probe != nullptr && probe->at == k && probe->inject != nullptr) probe->inject(scene->parts());
    const bool audited = k % 2 == 1;
    scene->step(audited);
    if (probe != nullptr && probe->at == k && probe->after != nullptr) probe->after(scene->parts());
    h.parts(scene->parts(), When{audited, (k + 1) % bdsm::kControlPeriod == 0});
    r.digest.end_sample();
    observe(k);
    if (probe != nullptr) {
      probe->nan1.push_back(r.digest.nan1());
      probe->raw.push_back(r.digest.raw());
      probe->zero.push_back(r.digest.zero());
      probe->observed.push_back(r.observed.nan1());
    }
  }
  r.digest.begin_sample(-2);
  h.parts(scene->parts(), When{false, true});
  r.digest.end_sample();
  observe(-2);
  r.samples = scene->samples();
  r.events = events.size();
  r.ok = true;
  return r;
}

void print(const char* name, Length length, const char* precision, bool ftz, const Result& r) {
  std::printf("SCENE %s %s %s %s ", name, bdsm::t21::length_name(length), precision, ftz ? "ftz" : "ieee");
  if (!r.ok) {
    std::printf("error=%s\n", r.error.c_str());
  } else {
    const Digest& d = r.digest;
    std::printf("samples=%lld events=%zu/%zu digest=%llu:%016llx:%016llx:%016llx ",
                static_cast<long long>(r.samples), r.applied, r.events,
                static_cast<unsigned long long>(d.values()), static_cast<unsigned long long>(d.nan1()),
                static_cast<unsigned long long>(d.raw()), static_cast<unsigned long long>(d.zero()));
    if (r.observing) {
      const Digest& o = r.observed;
      std::printf("observed=%llu:%016llx:%016llx:%016llx ", static_cast<unsigned long long>(o.values()),
                  static_cast<unsigned long long>(o.nan1()), static_cast<unsigned long long>(o.raw()),
                  static_cast<unsigned long long>(o.zero()));
    }
    std::printf("nans=%llu negz=%llu subn=%llu\n", static_cast<unsigned long long>(d.nans()),
                static_cast<unsigned long long>(d.negative_zeros()),
                static_cast<unsigned long long>(d.subnormals()));
  }
  std::fflush(stdout);
}

// ---- the self-test --------------------------------------------------------------------------------

int g_failures = 0;

void check(bool ok, const char* what) {
  if (!ok) {
    ++g_failures;
    std::printf("SELF-TEST FAILED: %s\n", what);
  }
}

/// The digest of a few values, one of them replaced by x.
template <class F>
Digest digest_with(F x) {
  Digest d;
  d.label("v");
  d.add(F(1.5));
  d.add(x);
  d.add(F(-2.25));
  return d;
}

template <class F>
void self_test_values(const char* tn) {
  using U = std::conditional_t<sizeof(F) == 8, std::uint64_t, std::uint32_t>;
  const F one = F(0.1);
  const F next = std::nextafter(one, F(1));
  const Digest a = digest_with(one), a2 = digest_with(one), b = digest_with(next);
  std::string what = std::string(tn) + ": the same values give the same digests";
  check(a.nan1() == a2.nan1() && a.raw() == a2.raw() && a.zero() == a2.zero(), what.c_str());
  what = std::string(tn) + ": a one-ulp change changes every digest";
  check(a.nan1() != b.nan1() && a.raw() != b.raw() && a.zero() != b.zero(), what.c_str());
  const Digest pz = digest_with(F(0)), nz = digest_with(-F(0));
  what = std::string(tn) + ": a zero's sign changes nan1 and raw, not zero";
  check(pz.nan1() != nz.nan1() && pz.raw() != nz.raw() && pz.zero() == nz.zero(), what.c_str());
  what = std::string(tn) + ": a negative zero is counted";
  check(nz.negative_zeros() == 1 && pz.negative_zeros() == 0, what.c_str());
  const F q = std::numeric_limits<F>::quiet_NaN();
  const F payload = std::bit_cast<F>(static_cast<U>(std::bit_cast<U>(q) | U{1}));
  const F negative = -q;
  const Digest n0 = digest_with(q), n1 = digest_with(payload), n2 = digest_with(negative);
  what = std::string(tn) + ": a NaN's payload or sign changes raw alone";
  check(n0.nan1() == n1.nan1() && n0.zero() == n1.zero() && n0.raw() != n1.raw(), what.c_str());
  check(n0.nan1() == n2.nan1() && n0.zero() == n2.zero() && n0.raw() != n2.raw(), what.c_str());
  what = std::string(tn) + ": a NaN is counted, and differs from every number";
  check(n0.nans() == 1 && n0.nan1() != a.nan1() && n0.nan1() != pz.nan1(), what.c_str());
  const F sub = std::numeric_limits<F>::denorm_min();
  const Digest s = digest_with(sub);
  what = std::string(tn) + ": a subnormal is counted and differs from a zero, also under flush-to-zero";
  check(s.subnormals() == 1 && s.nan1() != pz.nan1() && s.zero() != pz.zero(), what.c_str());
  {
    bdsm::DenormalGuard guard;
    const Digest sf = digest_with(sub), zf = digest_with(F(0)), nzf = digest_with(-F(0));
    check(sf.subnormals() == 1 && sf.nan1() == s.nan1() && sf.zero() == s.zero(), what.c_str());
    what = std::string(tn) + ": under flush-to-zero a zero's sign still tells";
    check(zf.zero() == nzf.zero() && zf.nan1() != nzf.nan1() && nzf.negative_zeros() == 1, what.c_str());
  }
  // Order counts: the same values in another order give another digest.
  Digest o1, o2;
  o1.label("v");
  o2.label("v");
  o1.add(F(1));
  o1.add(F(2));
  o2.add(F(2));
  o2.add(F(1));
  what = std::string(tn) + ": the order of the values counts";
  check(o1.nan1() != o2.nan1(), what.c_str());
}

template <class T>
void self_test_library(const char* tn) {
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>()) {
    const Result a = run(e, Length::tsan, 1, false, Trace::none);
    std::string what = std::string(tn) + " " + e.name + ": builds and runs (" + a.error + ")";
    check(a.ok, what.c_str());
    if (!a.ok) continue;
    // (typical and wired schedule none: their steady ringing is the scene)
    what = std::string(tn) + " " + e.name + ": every event of the TSan cut applies";
    check(a.applied == a.events, what.c_str());
    const Result b = run(e, Length::tsan, 1, false, Trace::none);
    what = std::string(tn) + " " + e.name + ": two runs give one digest";
    check(b.ok && a.digest.nan1() == b.digest.nan1() && a.digest.raw() == b.digest.raw() &&
              a.digest.values() == b.digest.values(),
          what.c_str());
    what = std::string(tn) + " " + e.name + ": two runs give one observed digest";
    check(b.ok && a.observing == b.observing && a.observed.nan1() == b.observed.nan1() &&
              a.observed.raw() == b.observed.raw() && a.observed.values() == b.observed.values(),
          what.c_str());
    for (const Length l : {Length::quick, Length::full}) {
      const std::unique_ptr<bdsm::t21::Scene<T>> s = e.build(l, 1);
      what = std::string(tn) + " " + e.name + ": the " + bdsm::t21::length_name(l) + " length builds";
      check(s != nullptr && s->samples() > a.samples && s->events().size() >= a.events, what.c_str());
    }
  }
}

// Injections into wired_key's hammer mid-run, through BridgeKey's public hammer(): the digest must
// first differ at the injected sample, in the digests the change shows in.

/// The first sample where two runs' digests differ (-1: none).
inline std::int64_t first_difference(const std::vector<std::uint64_t>& a,
                                     const std::vector<std::uint64_t>& b) {
  const std::size_t n = a.size() < b.size() ? a.size() : b.size();
  for (std::size_t k = 0; k < n; ++k)
    if (a[k] != b[k]) return static_cast<std::int64_t>(k);
  return a.size() == b.size() ? -1 : static_cast<std::int64_t>(n);
}

/// The hammer of a scene's one key (a BridgeKey's or a StringKey's), through its public accessor;
/// nullptr for a scene without one key.
template <class T>
bdsm::ModalBank<T>* hammer_of(const bdsm::t21::Parts<T>& p) {
  if (p.bridge_keys.size() == 1 && p.string_keys.empty()) return &p.bridge_keys.front()->hammer();
  // StringKey's hammer() is const only: its bank is the scene's own object.
  if (p.string_keys.size() == 1 && p.bridge_keys.empty())
    return const_cast<bdsm::ModalBank<T>*>(&std::as_const(*p.string_keys.front()).hammer());
  return nullptr;
}

/// v one ulp up in T (a float state rounds a double's ulp away).
template <class T>
double one_ulp_up(double v) {
  if constexpr (std::is_same_v<T, float>)
    return static_cast<double>(std::nextafter(static_cast<float>(v), std::numeric_limits<float>::infinity()));
  else
    return std::nextafter(v, std::numeric_limits<double>::infinity());
}

template <class T>
void inject_ulp(const bdsm::t21::Parts<T>& p) {
  if (bdsm::ModalBank<T>* h = hammer_of(p)) h->set_state(0, h->position(0), one_ulp_up<T>(h->velocity(0)));
}

/// The damper of a damped key's scene lifted with +0 or -0: the sign stays in the driver's
/// engagement and the strings' dashpot coefficients (CBString::set_dashpot takes -0), while every
/// value stays the same (a hammer's state would not do: its step adds +0 to an injected -0).
template <class T, bool Negative>
void inject_lift(const bdsm::t21::Parts<T>& p) {
  (void)p.string_keys.front()->damper().set_engagement(0, Negative ? -0.0 : 0.0);
}

/// One ulp up in the first observed double the scene shows (after a sample's step, before its
/// hashing): a change in the doubles alone, every float output and every state as they were. The
/// doubles are the scene's own array behind Parts' read-only view.
template <class T>
void inject_observed_ulp(const bdsm::t21::Parts<T>& p) {
  if (p.observed.empty() || p.observed.front().empty()) return;
  auto* y = const_cast<double*>(p.observed.front().data());
  y[0] = std::nextafter(y[0], std::numeric_limits<double>::infinity());
}

/// A quiet NaN with payload bit b (29 or more: a double's payload a float keeps).
template <class T, int B>
void inject_nan(const bdsm::t21::Parts<T>& p) {
  if (bdsm::ModalBank<T>* h = hammer_of(p))
    h->set_state(0, h->position(0), std::bit_cast<double>(0x7ff8000000000000ULL | (std::uint64_t{1} << B)));
}

/// The first sample after which the hammer of a one-key scene's TSan cut rests at +0 and +0
/// (caught), and the sample of the cut's first strike after sample 0 (-1 for either if none).
template <class T>
std::pair<std::int64_t, std::int64_t> catch_and_restrike(const bdsm::t21::SceneEntry<T>& e) {
  std::unique_ptr<bdsm::t21::Scene<T>> s = e.build(Length::tsan, 1);
  if (!s || hammer_of(s->parts()) == nullptr) return {-1, -1};
  std::int64_t restrike = -1;
  for (const bdsm::t21::Event& ev : s->events())
    if (ev.kind == bdsm::t21::EventKind::strike && ev.sample > 0 && restrike < 0) restrike = ev.sample;
  std::size_t next = 0;
  const std::span<const bdsm::t21::Event> ev = s->events();
  for (std::int64_t k = 0; k < s->samples(); ++k) {
    for (; next < ev.size() && ev[next].sample == k; ++next) (void)s->apply(ev[next]);
    s->step(k % 2 == 1);
    const bdsm::ModalBank<T>* h = hammer_of(s->parts());
    if (h != nullptr && k > 0 && std::bit_cast<std::uint64_t>(h->position(0)) == 0 &&
        std::bit_cast<std::uint64_t>(h->velocity(0)) == 0)
      return {k, restrike};
  }
  return {-1, restrike};
}

template <class T>
void self_test_injections(const char* tn) {
  // Every one-key scene's TSan cut catches the hammer before it restrikes (the cut holds every
  // event kind of its scene).
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>()) {
    const auto [caught, restrike] = catch_and_restrike(e);
    if (caught < 0 && restrike < 0) continue;  // not a one-key scene
    const std::string what = std::string(tn) + " " + e.name + ": the TSan cut catches the hammer (at " +
                             std::to_string(caught) + ") before its restrike (at " +
                             std::to_string(restrike) + ")";
    check(caught > 0 && restrike > caught, what.c_str());
  }

  const bdsm::t21::SceneEntry<T>* entry = nullptr;
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>())
    if (std::strcmp(e.name, "wired_key") == 0) entry = &e;
  std::string what = std::string(tn) + ": wired_key is in the library";
  check(entry != nullptr, what.c_str());
  if (entry == nullptr) return;
  Probe<T> base;
  (void)run(*entry, Length::tsan, 1, false, Trace::none, &base);
  Probe<T> base2;
  (void)run(*entry, Length::tsan, 1, false, Trace::none, &base2);
  what = std::string(tn) + ": a probed run is deterministic";
  check(!base.nan1.empty() && first_difference(base.nan1, base2.nan1) < 0 &&
            first_difference(base.raw, base2.raw) < 0,
        what.c_str());

  // The observed doubles: wired_key (a BridgeKey, whose process() takes an observer on this tree)
  // shows its seven after every sample, the build's and the end's included, and one ulp in one of
  // them, after sample 24's step, shows in the observed digest from that sample on and in no other
  // digest: a change in the doubles alone, which no float output shows (the check D5 needed). A
  // cluster scene shows none, and prints no observed digest.
  {
    const Result plain = run(*entry, Length::tsan, 1, false, Trace::none);
    what = std::string(tn) + ": wired_key's observed doubles are hashed, 7 per sample (" +
           std::to_string(plain.observed.values()) + ")";
    check(plain.observing && plain.observed.values() == 7 * static_cast<std::uint64_t>(plain.samples + 2),
          what.c_str());
    Probe<T> doubles{24, nullptr, {}, {}, {}, {}, &inject_observed_ulp<T>};
    (void)run(*entry, Length::tsan, 1, false, Trace::none, &doubles);
    what = std::string(tn) +
           ": one ulp in an observed double shows at its sample in the observed digest alone (" +
           std::to_string(first_difference(base.observed, doubles.observed)) + ", the digest " +
           std::to_string(first_difference(base.nan1, doubles.nan1)) + ")";
    check(first_difference(base.observed, doubles.observed) == 24 &&
              first_difference(base.nan1, doubles.nan1) < 0 && first_difference(base.raw, doubles.raw) < 0 &&
              first_difference(base.zero, doubles.zero) < 0,
          what.c_str());
    const bdsm::t21::SceneEntry<T>* typical = nullptr;
    for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>())
      if (std::strcmp(e.name, "typical") == 0) typical = &e;
    what = std::string(tn) + ": a cluster scene (typical) shows no observed doubles";
    check(typical != nullptr && !run(*typical, Length::tsan, 1, false, Trace::none).observing, what.c_str());
  }

  // One ulp in the hammer's velocity while it is in contact: every digest from that sample on.
  Probe<T> ulp{24, &inject_ulp<T>, {}, {}, {}, {}, nullptr};
  (void)run(*entry, Length::tsan, 1, false, Trace::none, &ulp);
  what = std::string(tn) + ": a one-ulp change mid-run shows at its sample in every digest";
  check(first_difference(base.nan1, ulp.nan1) == 24 && first_difference(base.raw, ulp.raw) == 24 &&
            first_difference(base.zero, ulp.zero) == 24,
        what.c_str());

  // A NaN's payload: two runs with NaNs of different payloads agree in nan1 everywhere, and their
  // raw digests part at the injected sample.
  Probe<T> nan_a{200, &inject_nan<T, 29>, {}, {}, {}, {}, nullptr};
  Probe<T> nan_b{200, &inject_nan<T, 30>, {}, {}, {}, {}, nullptr};
  const Result ra = run(*entry, Length::tsan, 1, false, Trace::none, &nan_a);
  (void)run(*entry, Length::tsan, 1, false, Trace::none, &nan_b);
  what = std::string(tn) + ": NaNs injected mid-run show at their sample against the plain run";
  check(first_difference(base.nan1, nan_a.nan1) == 200 && ra.digest.nans() > 0, what.c_str());
  what = std::string(tn) + ": a NaN's payload alone changes raw from its sample on, never nan1 or zero";
  check(first_difference(nan_a.nan1, nan_b.nan1) < 0 && first_difference(nan_a.zero, nan_b.zero) < 0 &&
            first_difference(nan_a.raw, nan_b.raw) == 200,
        what.c_str());

  // A zero's sign mid-run: damped_key_60_k2's damper, resting at sample 300 of the TSan cut (the ramp
  // ends at 288), lifted with +0 in one run and -0 in the other. nan1 and raw part at that sample;
  // the zero digest never does.
  const bdsm::t21::SceneEntry<T>* damped = nullptr;
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>())
    if (std::strcmp(e.name, "damped_key_60_k2") == 0) damped = &e;
  what = std::string(tn) + ": damped_key_60_k2 is in the library";
  check(damped != nullptr, what.c_str());
  if (damped == nullptr) return;
  Probe<T> plus{300, &inject_lift<T, false>, {}, {}, {}, {}, nullptr};
  Probe<T> minus{300, &inject_lift<T, true>, {}, {}, {}, {}, nullptr};
  (void)run(*damped, Length::tsan, 1, false, Trace::none, &plus);
  (void)run(*damped, Length::tsan, 1, false, Trace::none, &minus);
  what = std::string(tn) +
         ": a zero's sign flipped mid-run shows at its sample in nan1 and raw, never in zero (nan1 " +
         std::to_string(first_difference(plus.nan1, minus.nan1)) + ", raw " +
         std::to_string(first_difference(plus.raw, minus.raw)) + ", zero " +
         std::to_string(first_difference(plus.zero, minus.zero)) + ")";
  check(first_difference(plus.nan1, minus.nan1) == 300 && first_difference(plus.raw, minus.raw) == 300 &&
            first_difference(plus.zero, minus.zero) < 0,
        what.c_str());
}

int self_test() {
  self_test_values<double>("double");
  self_test_values<float>("float");
  self_test_injections<double>("double");
  self_test_injections<float>("float");
  // A cluster's shape from describe(): an empty one, then the library's.
  bdsm::Cluster<double> empty;
  const Shape none = shape_of(empty);
  check(none.ports == 0 && none.junctions == 0 && none.strings == 0, "an empty cluster has no ports");
  self_test_library<double>("double");
  self_test_library<float>("float");
  std::printf("self-test: %d failures\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}

// ---- main -----------------------------------------------------------------------------------------

struct Options {
  Length length = Length::quick;
  std::string scene;
  std::string precision;
  std::string fp;
  std::uint64_t seed = 1;
  Trace trace = Trace::none;
  bool list = false;
  bool self_test = false;
};

int usage() {
  std::fprintf(
      stderr,
      "usage: scene_digest [--length quick|tsan|full] [--scene NAME] [--precision double|float]\n"
      "                    [--fp ieee|ftz] [--seed N] [--trace hashes|values] [--list] [--self-test]\n");
  return 2;
}

template <class T>
int run_all(const Options& o, const char* precision, int& matched) {
  int failed = 0;
  for (const bdsm::t21::SceneEntry<T>& e : bdsm::t21::library<T>()) {
    if (!o.scene.empty() && o.scene != e.name) continue;
    for (const bool ftz : {false, true}) {
      if (!o.fp.empty() && o.fp != (ftz ? "ftz" : "ieee")) continue;
      ++matched;
      const Result r = run(e, o.length, o.seed, ftz, o.trace);
      print(e.name, o.length, precision, ftz, r);
      failed += r.ok ? 0 : 1;
    }
  }
  return failed;
}

}  // namespace level0

int main(int argc, char** argv) {
  using namespace level0;
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string_view a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--length" && more) {
      if (!bdsm::t21::parse_length(argv[++i], o.length)) return usage();
    } else if (a == "--scene" && more) {
      o.scene = argv[++i];
    } else if (a == "--precision" && more) {
      o.precision = argv[++i];
      if (o.precision != "double" && o.precision != "float") return usage();
    } else if (a == "--fp" && more) {
      o.fp = argv[++i];
      if (o.fp != "ieee" && o.fp != "ftz") return usage();
    } else if (a == "--seed" && more) {
      o.seed = std::strtoull(argv[++i], nullptr, 0);
    } else if (a == "--trace" && more) {
      const std::string_view t = argv[++i];
      if (t == "hashes")
        o.trace = Trace::hashes;
      else if (t == "values")
        o.trace = Trace::values;
      else
        return usage();
    } else if (a == "--list") {
      o.list = true;
    } else if (a == "--self-test") {
      o.self_test = true;
    } else {
      return usage();
    }
  }
  if (o.self_test) return self_test();
  if (o.list) {
    for (const auto& e : bdsm::t21::library<double>()) std::printf("%s\n", e.name);
    return 0;
  }
  if (o.trace != Trace::none && (o.scene.empty() || o.precision.empty() || o.fp.empty())) {
    std::fprintf(stderr, "scene_digest: --trace needs --scene, --precision and --fp\n");
    return 2;
  }
  int matched = 0;
  int failed = 0;
  if (o.precision.empty() || o.precision == "double") failed += run_all<double>(o, "double", matched);
  if (o.precision.empty() || o.precision == "float") failed += run_all<float>(o, "float", matched);
  if (matched == 0) {
    std::fprintf(stderr, "scene_digest: no scene named '%s'\n", o.scene.c_str());
    return 2;
  }
  return failed == 0 ? 0 : 1;
}
