#pragma once
// -- Tests / The coupled step a second time, in numbers of 32 digits ----------------------------------------
// OBJECT:    CoupledStep<R>, which takes the plan and the state of a Cluster over at any moment and goes on
//            from there, sample by sample, in the arithmetic of R: dd (dd.hpp) for the exact step, by which
//            the rounding of the engine and of every faster form of it is judged, or double.
// INVARIANT: it solves the equations of ADR-0001, ADR-0002 6 and ADR-0016 as they stand, with the numbers
//            that the plan's parts store taken as exact: the partials' coefficients, masses and weights, the
//            ends' constants, the levers, the dampers' strengths, the felts' laws. Whatever the engine
//            derives from them (impedances, the rows' matrix, powers of a small step) is made anew here, in
//            R. In dd its own error is some 1e-30 of the motion. It changes nothing in the cluster.
// ENFORCED:  test: test_gate.cpp's "The exact step is the engine's, but for rounding", "The exact step closes
//            its energy balance", "The exact step's own error", "The exact step follows hammers thrown in the
//            run" and "The exact step refuses what it cannot follow".
// SEE:       gate.hpp (who judges with it); cb_string.hpp, substep.hpp and contact.hpp (the equations,
//            derived); cluster.hpp (the step it repeats); ADR-0003 2.1 and 7.3 (what the reference must be);
//            ADR-0017 9 (LV1).
//
// Why a second step. The engine's step is right to the last digits of a double, and what is wrong after them
// comes from rounding, which every other order of the same sums does otherwise. Two forms of the step can
// therefore only be compared with a third one, that has more digits than both. This is it. It is slow and
// plain, and it is written from the equations and not from the engine's code, so it also tells whether the
// engine solves them.
//
// What it follows. One host body (the soundboard), the strings that hang on it, and the hammers that strike
// them through felts, at the host's rate or in K small steps a sample. Every damper and every struck point
// must keep its touches (ADR-0016), as all of the piano's do at 44.1 kHz and above. Anything else is refused
// (refusal()): junctions, a second host, a point without that property. Known efforts from outside are not
// repeated either. What only listens to the board (the network behind it, the case) is no part of the step.
//
// Dampers and hammers move when they are told to (set_dampers, strike): who decides it, the piano's control
// layer, is not repeated. A hammer at rest is left out with its felts, unless the step was told when it was
// made that it will be thrown.
//
// Deputies (hand_over). Another form of the step can stand in for this one's computation of a single key or
// string, while everything around it stays exact. Before the bridge it says how hard its strings pull, after
// the bridge it is told what their ends did. What the whole then has for an error is that one form's.
//
// One sample. T is the sample, tau = T / K a string's small step, h half of either.
//
//   1. Each string moves as if its end kept the speed v_b that it has now: K small steps, and in each one
//      first the pushes of its damper, which the string feels at one or two points (cb_string.hpp, "A pair"),
//      and of the felts on it, and then its partials (run). A partial n with the stored coefficients c_q,
//      delta and y0 does
//
//        dv = -c_q (q + h v) - delta v + y0 (sum of its pushes),   q <- q + h (v + (v + dv)),   v <- v + dv
//
//      What it pulls at the bridge with, the end's speed held, is
//
//        R0 = K_bb (u_b + T/2 v_b) + X / T - E
//
//      X the change of sum_n M_qb,n v_n over the sample, E the mean over the small steps of psi_ij e_ij, the
//      share of the pushes that the end carries.
//   2. The board (rows): with Delta the change of the rows' speeds in the sample, Z = sum w^2 Z_s and Y the
//      board's one-step admittance between the rows,
//
//        (I + Y Z) Delta = (what the board would do alone) - Y (sum w R0)
//
//      The matrix that solves this is made once, in R. Then each row is pushed by -(Z Delta + sum w R0), and
//      the board's partials take their step.
//   3. Each string takes up what its end did (take_up): D = w Delta times its answer to one unit of it, which
//      is made once too. That is all, because a point that keeps its touches does not feel D in the sample in
//      which it happens: the pushes of step 1 stand.
//
// The partials' speeds are counted from the end's: v_n here is the speed of partial n while its string's end
// moves with v_b. The engine counts those of a string with small steps from the mean speed of the last
// sample, vhat; the two differ by c_n (vhat - v_b), c_n = M_qb,n / m_n.
//
// The two forms of a string's answer to D. At the host's rate the end's acceleration D / T pushes partial n
// with -M_qb,n D / T through y0. With small steps the end jumps by D / 2 at the sample's start and by D / 2
// at its end, and each jump gives the partial -c_n D / 2. In exact arithmetic one small step gives the same.
// The plan's numbers are rounded, so the two differ in the sixteenth digit, and each kind of string gets its
// own.
//
// The felts. The compressions d_c of a hammer's felts end the small step at
//
//   d_c+ = d_c + h (rate_c + rate_c+) = x_c - h sum_q B_cq F_q,     F_c = Phi(d_c, d_c+)
//
// x_c the end without any force, B the admittance between the felts (the hammer's, and each string's own).
// The forces are found by Newton's method to the last digit of R; the engine stops at its own tolerance, and
// what that leaves counts as its error.
//
// The felt's law near equal ends. Its elastic part is the mean of k s^alpha between the compressions d and
// d+, (V(d+) - V(d)) / (d+ - d). With m their mean and e = (d+ - d) / (2 m) that is
//
//   k m^alpha sum_j C(alpha + 1, 2 j + 1) e^(2 j) / (alpha + 1),      C the binomial coefficient
//
// used for |e| < 1/50, where the quotient would lose digits; there it is summed until nothing more is added.
//
// The energy (balance()). With the losses of every partial, damper and felt at the motion that really took
// place, the energy at the end of a sample is the energy at its start less those losses. That is a property
// of the equations, and it fails at once when a term of them is wrong. It holds to some 1e-18 of the energy
// and no better, because the plan's numbers are rounded: a partial's stored mass and coefficients agree to
// 1e-16.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"

#include "exact/dd.hpp"

namespace bdsmtest::exact {

// ===========================================================================================================
// What the engine keeps to itself
// ===========================================================================================================
//
// The exact step needs a few of the cluster's private lists (which string hangs where, which felt touches
// what) and the coefficients of the board's high-band elements. The engine is not to change for a test, so
// they are read past the access rules in the one way the language leaves open: an explicit instantiation may
// name a private member. Read, never written.

/// Defines reveal(Tag), which returns the pointer to member that Tag stands for.
template <class Tag, auto Member>
struct Reveal {
  friend constexpr auto reveal(Tag /*which*/) noexcept { return Member; }
};
struct ClusterStrings {
  friend constexpr auto reveal(ClusterStrings) noexcept;
};
struct ClusterBanks {
  friend constexpr auto reveal(ClusterBanks) noexcept;
};
struct ClusterPorts {
  friend constexpr auto reveal(ClusterPorts) noexcept;
};
struct ClusterTerms {
  friend constexpr auto reveal(ClusterTerms) noexcept;
};
struct ClusterContacts {
  friend constexpr auto reveal(ClusterContacts) noexcept;
};
struct ClusterHosts {
  friend constexpr auto reveal(ClusterHosts) noexcept;
};
struct ClusterStringCount {
  friend constexpr auto reveal(ClusterStringCount) noexcept;
};
struct ClusterHostCount {
  friend constexpr auto reveal(ClusterHostCount) noexcept;
};
struct ClusterJunctionCount {
  friend constexpr auto reveal(ClusterJunctionCount) noexcept;
};
struct ElementCq {
  friend constexpr auto reveal(ElementCq) noexcept;
};
struct ElementDelta {
  friend constexpr auto reveal(ElementDelta) noexcept;
};
template struct Reveal<ClusterStrings, &bdsm::Cluster<double>::strings_>;
template struct Reveal<ClusterBanks, &bdsm::Cluster<double>::banks_>;
template struct Reveal<ClusterPorts, &bdsm::Cluster<double>::ports_>;
template struct Reveal<ClusterTerms, &bdsm::Cluster<double>::terms_>;
template struct Reveal<ClusterContacts, &bdsm::Cluster<double>::contacts_>;
template struct Reveal<ClusterHosts, &bdsm::Cluster<double>::hosts_>;
template struct Reveal<ClusterStringCount, &bdsm::Cluster<double>::n_strings_>;
template struct Reveal<ClusterHostCount, &bdsm::Cluster<double>::n_hosts_>;
template struct Reveal<ClusterJunctionCount, &bdsm::Cluster<double>::n_junctions_>;
template struct Reveal<ElementCq, &bdsm::ModalBank<double>::encq_>;
template struct Reveal<ElementDelta, &bdsm::ModalBank<double>::endk_>;

/// A container's index from an int that is not negative.
[[nodiscard]] constexpr std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

// ===========================================================================================================
// The felt's law
// ===========================================================================================================

/// A felt's law in the numbers of R (contact.hpp has it for the engine; the overview above, near equal ends).
template <class R>
struct Law {
  R k = 0.0;       ///< stiffness [N / m^alpha]
  R alpha = 2.5;   ///< exponent
  R lambda = 0.0;  ///< c / k, the loss per unit of the compression's speed [s/m]

  Law() = default;
  explicit Law(const bdsm::ContactLaw& l) : k(l.k), alpha(l.alpha), lambda(R(l.c) / R(l.k)) {}

  /// The stored energy at compression d [J].
  [[nodiscard]] R potential(R d) const {
    const R p = alpha + R(1.0);
    return d > R(0.0) ? k * power(d, p) / p : R(0.0);
  }

  /// The elastic force of a step from d0 to d1 [N], the mean of k [s]+^alpha between them; `series` says how
  /// near the two must be for the sum over e (tests move it).
  [[nodiscard]] R elastic(R d0, R d1, double series = 0.02) const {
    const R zero = 0.0, one = 1.0, two = 2.0;
    if (d0 <= zero && d1 <= zero) return zero;
    const R p = alpha + one;
    if (d0 > zero && d1 > zero) {
      const R m = (d0 + d1) / two;
      const R e = (d1 - d0) / (two * m);
      if (magnitude(e) < R(series)) {
        // The terms C(p, 2 j + 1) e^(2 j) / p, each from the one before.
        const R e2 = e * e;
        R term = one, sum = one;
        for (int j = 0; j < 40 && std::fabs(value(term)) > 1e-36; ++j) {
          const double i = 2.0 * j;
          term = term * e2 * (p - R(i + 1.0)) * (p - R(i + 2.0)) / R((i + 2.0) * (i + 3.0));
          sum += term;
        }
        return k * power(m, alpha) * sum;
      }
    }
    return (potential(d1) - potential(d0)) / (d1 - d0);
  }

  /// The force of a step of tau seconds from d0 to d1 [N], and how fast it grows with d1 [N/m] (which only
  /// Newton's method reads, so it needs no digits of its own).
  struct Push {
    R force = 0.0;
    R slope = 0.0;
  };
  [[nodiscard]] Push push(R d0, R d1, R tau) const {
    const R zero = 0.0, one = 1.0;
    const R fe = elastic(d0, d1);
    const R factor = one + lambda * (d1 - d0) / tau;
    if (!(factor > zero) || !(fe > zero)) return {};  // open, or coming apart too fast: no pull
    const R edge = d1 > zero ? k * power(d1, alpha) : zero;
    const double gap = value(d1 - d0);
    const bool near = std::fabs(gap) < 1e-6 * (std::fabs(value(d0)) + std::fabs(value(d1)));
    const R dfe = near ? edge * alpha / (R(2.0) * d1) : (edge - fe) / (d1 - d0);
    return {fe * factor, dfe * factor + fe * lambda / tau};
  }
};

// ===========================================================================================================
// The step
// ===========================================================================================================

/// In which order the sums run: as the plan lists the partials and strings, or from the last to the first.
/// The result differs by the rounding of R alone, which is how that rounding is measured.
enum class Order {
  as_listed,  ///< the plan's own
  reversed,   ///< the last first
};

/// Which felt of a cluster: contact `contact` of the cluster itself, or of its sub-stepped group `group`.
struct FeltId {
  int group = -1;  ///< the group, or -1 for a felt at the host's rate
  int contact = 0;
  friend bool operator==(const FeltId&, const FeltId&) = default;
};

/// A hammer thrown at its strings, as Piano::throw_hammer does it.
struct Throw {
  std::vector<FeltId> felts;  ///< the hammer's, in the order of its unison strings
  double speed_mps = 0.0;     ///< its speed from now on [m/s]
  int first = 0;              ///< the first of the strings that it is to strike (1: una corda misses one)
  bdsm::ContactLaw law;       ///< the felt that it meets them with
};

/// Another computation in the place of an island's (CoupledStep::hand_over): the strings and the hammer of
/// one key, or a string alone. Everything around it stays as it is, so what the whole then differs by from
/// the exact step is the deputy's error alone. In every sample run() comes first, then moved().
class Deputy {
 public:
  Deputy() = default;
  Deputy(const Deputy&) = delete;
  Deputy& operator=(const Deputy&) = delete;
  virtual ~Deputy() = default;

  /// One sample with the strings' ends at the speeds that they have. pulls[i]: what string i pulls its end
  /// with beside the end's own spring, X / T - E of the overview above [N]; forces[c]: felt c's mean force
  /// [N]. Both in the island's order.
  virtual void run(std::span<double> pulls, std::span<double> forces) = 0;
  /// The strings' ends have changed their speeds by moves[i] in that sample [m/s].
  virtual void moved(std::span<const double> moves) = 0;
  /// The dampers' strengths from the next sample on [kg/s], in the order of the strings.
  virtual void set_dampers(std::span<const double> strengths) = 0;
  /// The hammer is thrown before the next sample.
  virtual void strike(const Throw& t) = 0;
  /// Partial n of string i, by the bank's order: its place [m] and its speed as seen from the string's end.
  [[nodiscard]] virtual std::array<double, 2> partial(int i, int n) const = 0;
  /// The hammer's speed [m/s].
  [[nodiscard]] virtual double hammer() const = 0;
};

/// The coupled step, in the numbers of R (the overview). It is made from a cluster between two steps and owns
/// all that it computes with; the cluster may go on, or be gone. Not for a real-time thread.
template <class R>
class CoupledStep {
 public:
  /// Most small steps a sample, as the engine's groups have it.
  static constexpr int kMaxSteps = bdsm::SubstepGroup<double>::kMaxSubsteps;
  /// A felt whose compression lies below this is out of its strings' reach: a hammer that is held, or a
  /// string that una corda misses, stands a metre away (Piano::kAwayM). Its hammer and it are left out. [m]
  static constexpr double kReach = -0.5;
  /// By how much such a felt has been moved away (Piano::kAwayM). [m]
  static constexpr double kAway = 1.0;

  // =========================================================================================================
  // Taking over
  // =========================================================================================================

  /// Take plan and state over from c, prepared and between two steps. What it cannot follow, refusal() says.
  /// `resting`: felts out of reach that strike() will throw all the same.
  explicit CoupledStep(const bdsm::Cluster<double>& c, Order order = Order::as_listed,
                       std::vector<FeltId> resting = {})
      : order_(order), resting_(std::move(resting)) {
    T_ = R(1.0) / R(c.fs());
    if (!c.prepared())
      refusal_ = "the cluster is not prepared";
    else if (c.*reveal(ClusterHostCount{}) != 1)
      refusal_ = "it follows one host body, no more and no less";
    else if (c.*reveal(ClusterJunctionCount{}) != 0)
      refusal_ = "it knows no junctions";
    if (!refusal_.empty()) return;
    take_board(c);
    take_wires(c);
    if (!refusal_.empty()) return;
    take_felts(c);
    if (!refusal_.empty()) return;
    set_dampers(damper_strengths(c));
    solve_rows();
  }

  /// Why this cluster cannot be followed; empty if it can. step() must not be called otherwise.
  [[nodiscard]] const std::string& refusal() const { return refusal_; }

  /// Every damper's strength in c's last step [kg/s], string by string; 0 where none rests on the string.
  [[nodiscard]] static std::vector<double> damper_strengths(const bdsm::Cluster<double>& c) {
    std::vector<double> out;
    const auto& strings = c.*reveal(ClusterStrings{});
    for (int s = 0; s < c.*reveal(ClusterStringCount{}); ++s) {
      const auto& slot = strings[at(s)];
      if (slot.sub >= 0) {
        const auto& st = c.substep_group(slot.sub).string(slot.sub_str);
        out.push_back(st.engaged ? st.dash.c : 0.0);
      } else {
        out.push_back(c.string_dashpot_engaged(s) ? slot.s->dashpot() : 0.0);
      }
    }
    return out;
  }

  /// The dampers' strengths from the next step on [kg/s], as damper_strengths gives them.
  void set_dampers(std::span<const double> c) {
    for (Wire& s : wires_) {
      const R strength = c[at(s.id)];
      for (int k = 0; k < s.felt_points; ++k) {
        Port& d = s.ports[at(k)];
        s.g[at(k)] = strength / R(2.0) / (R(1.0) + strength * d.y / R(2.0));
        d.active = value(s.g[at(k)]) != 0.0;
      }
    }
    for (Island& i : islands_) {
      admittance(i);
      if (i.deputy == nullptr) continue;
      std::vector<double> mine;
      for (const int w : i.wires) mine.push_back(c[at(wires_[at(w)].id)]);
      i.deputy->set_dampers(mine);
    }
  }

  /// Throw a hammer before the next step: its strings' heights at the felts stay as they are, the nearest of
  /// those that it is to strike two samples of travel away.
  void strike(const Throw& t) {
    for (Island& i : islands_) {
      if (i.felts.empty() || std::find(t.felts.begin(), t.felts.end(), i.felts[0].id) == t.felts.end())
        continue;
      R nearest = i.felts[at(t.first)].d;
      for (std::size_t f = at(t.first); f < i.felts.size(); ++f)
        if (nearest < i.felts[f].d) nearest = i.felts[f].d;
      const R gap = R(2.0) * R(t.speed_mps) * T_;
      for (std::size_t f = 0; f < i.felts.size(); ++f) {
        i.felts[f].d = i.felts[f].d - nearest - gap;
        i.felts[f].missed = f < at(t.first);
        i.felts[f].law = Law<R>(t.law);
        i.felts[f].force = 0.0;
      }
      for (Body& b : i.bodies)
        for (R& v : b.modes.v) v = t.speed_mps;
      if (i.deputy != nullptr) i.deputy->strike(t);
    }
  }

  /// Hear the board through these weights: mic j's pressure is sum_n now[j][n] v_n+ - before[j][n] v_n over
  /// the board's partials (TwoAxisBridge::radiate), rows of as many entries as the board has partials.
  void listen(std::span<const double> now, std::span<const double> before, int mics) {
    mics_ = mics;
    now_.assign(now.begin(), now.end());
    before_.assign(before.begin(), before.end());
    sound_.assign(at(mics), R(0.0));
  }

  // =========================================================================================================
  // One sample
  // =========================================================================================================

  /// One sample of the whole piano (the overview's three parts).
  void step() {
    for (R& p : pull_) p = 0.0;
    for (Island& i : islands_) run(i);
    for (const Wire& s : wires_) pull_[at(s.row)] += s.w * s.r0;
    move_board();
    for (Island& i : islands_) {
      std::vector<double> moves;
      for (const int w : i.wires) {
        Wire& s = wires_[at(w)];
        const R change = s.w * change_[at(s.row)];
        take_up(s, change, i.deputy == nullptr);
        moves.push_back(value(change));
      }
      if (i.deputy != nullptr) i.deputy->moved(moves);
    }
  }

  /// What balance() found of one sample.
  struct Balance {
    double error = 0.0;  ///< energy after, less energy before, plus the losses, over the larger energy
    double mismatch =
        0.0;  ///< the largest difference between the strings' motion in one go (the end moving as
              ///< it did) and in the two parts of step(), over the largest speed of a partial
  };

  /// step(), with its energy accounted for: every string goes the sample once more, now with its end moving
  /// as it really did, for the losses belong to that motion.
  Balance balance() {
    const R before = energy();
    std::vector<Wire> start = wires_;
    const Modes board = board_;
    lost_ = 0.0;
    step();
    R lost = lost_;  // the felts'
    for (int n = 0; n < board.size(); ++n)
      lost += T_ * loss_of(board, n) * squared((board.v[at(n)] + board_.v[at(n)]) / R(2.0));
    for (const Island& i : islands_)
      for (const Body& b : i.bodies) lost += b.lost;
    Balance out;
    double fastest = 0.0, off = 0.0;
    for (std::size_t i = 0; i < wires_.size(); ++i) {
      Wire& s = start[i];
      for (std::size_t p = 0; p < s.ports.size(); ++p) s.ports[p].push = wires_[i].ports[p].push;
      s.vb = wires_[i].vb;
      lost += replay(s, s.w * change_[at(s.row)]);
      for (int n = 0; n < s.modes.size(); ++n) {
        off = std::max(off, std::fabs(value(s.modes.v[at(n)] - wires_[i].modes.v[at(n)])));
        fastest = std::max(fastest, std::fabs(value(s.modes.v[at(n)])));
      }
    }
    const R after = energy();
    out.error = std::fabs(value(after - before + lost)) / std::max({value(after), value(before), 1e-300});
    out.mismatch = off / std::max(fastest, 1e-300);
    return out;
  }

  // =========================================================================================================
  // What it can be asked
  // =========================================================================================================

  /// The rows of the bridge, and the speed of each at the end of the last step [m/s].
  [[nodiscard]] int rows() const { return rows_; }
  [[nodiscard]] R row(int r) const { return speed_[at(r)]; }
  /// What mic j heard in the last step [Pa] (listen()).
  [[nodiscard]] R sound(int j) const { return sound_[at(j)]; }
  /// The felts within reach when it took over, and the mean force of each in the last step [N].
  [[nodiscard]] const std::vector<FeltId>& felts() const { return felt_ids_; }
  [[nodiscard]] R force(int i) const {
    const Felt& f = islands_[at(felt_at_[at(i)][0])].felts[at(felt_at_[at(i)][1])];
    return f.mean;
  }
  /// The largest miss of a felt's equation so far, |F - Phi| over the largest force of its hammer.
  [[nodiscard]] double felt_miss() const { return miss_; }

  /// How often so far a felt pushed a string in a small step in which its damper lay on it (a key that is let
  /// go while its hammer is still near): what a test asks to know that it has met the case.
  [[nodiscard]] long meetings() const { return meetings_; }

  /// The stored energy: board, strings with their ends, hammers and felts [J].
  [[nodiscard]] R energy() const {
    R e = 0.0;
    for (int n = 0; n < board_.size(); ++n) e += energy_of(board_, n, board_.v[at(n)]);
    for (const Wire& s : wires_) {
      const R vb = s.w * speed_[at(s.row)];
      for (int n = 0; n < s.modes.size(); ++n) e += energy_of(s.modes, n, s.modes.v[at(n)] + s.c[at(n)] * vb);
      e += (s.slack * vb * vb + s.k_bb * s.u * s.u) / R(2.0);
    }
    for (const Island& i : islands_) {
      for (const Body& b : i.bodies)
        for (int n = 0; n < b.modes.size(); ++n) e += energy_of(b.modes, n, b.modes.v[at(n)]);
      for (const Felt& f : i.felts)
        if (!f.missed) e += f.law.potential(f.d);
    }
    return e;
  }

  /// Every number of the state, and what to multiply it with so that its square is an energy [J]: the board's
  /// partials, each string's partials and its end's place, the hammers' speeds. In the plan's order.
  struct State {
    std::vector<dd> x;
    std::vector<double> scale;
  };
  [[nodiscard]] State state() const {
    State out;
    put(out, board_);
    for (int id = 0; id < static_cast<int>(wires_.size()); ++id) {
      const Wire& s = wires_[at(place_[at(id)])];
      put(out, s.modes);
      out.x.push_back(dd(s.u));
      out.scale.push_back(std::sqrt(0.5 * value(s.k_bb)));
    }
    for (const Island& i : islands_)
      for (const Body& b : i.bodies)
        for (int n = 0; n < b.modes.size(); ++n) {
          out.x.push_back(dd(b.modes.v[at(n)]));
          out.scale.push_back(std::sqrt(0.5 * value(b.modes.mass[at(n)])));
        }
    return out;
  }
  /// The same numbers as they stand in c, the cluster it was made from or one with the same plan. A hammer
  /// that c has caught meanwhile gives a NaN: there is nothing to compare.
  [[nodiscard]] State state_of(const bdsm::Cluster<double>& c) const {
    CoupledStep other(c, Unprepared{});
    State out;
    put(out, other.board_);
    for (int id = 0; id < static_cast<int>(wires_.size()); ++id) {
      const Wire& s = other.wires_[at(id)];
      put(out, s.modes);
      out.x.push_back(dd(s.u));
      out.scale.push_back(std::sqrt(0.5 * value(s.k_bb)));
    }
    for (const Island& i : islands_)
      for (const Body& b : i.bodies) {
        const bdsm::Cluster<double>& home = i.group < 0 ? c : *c.substep_group(i.group).fast();
        const bdsm::ModalBank<double>& bank = *(home.*reveal(ClusterBanks{}))[at(b.id)];
        bool held = true;
        for (const Felt& f : i.felts)
          held = held && (home.*reveal(ClusterContacts{}))[at(f.id.contact)].d < kReach;
        for (int n = 0; n < b.modes.size(); ++n) {
          out.x.push_back(held ? dd(std::numeric_limits<double>::quiet_NaN()) : dd(bank.velocity(n)));
          out.scale.push_back(std::sqrt(0.5 * bank.mass(n)));
        }
      }
    return out;
  }

  // =========================================================================================================
  // Deputies
  // =========================================================================================================

  /// What is solved together before the bridge, and by what: its strings by their numbers in the cluster, its
  /// felts.
  struct IslandId {
    int group = -1;
    std::vector<int> strings;
    std::vector<FeltId> felts;
  };
  [[nodiscard]] std::vector<IslandId> islands() const {
    std::vector<IslandId> out;
    for (const Island& i : islands_) {
      IslandId& one = out.emplace_back();
      one.group = i.group;
      for (const int w : i.wires) one.strings.push_back(wires_[at(w)].id);
      for (const Felt& f : i.felts) one.felts.push_back(f.id);
    }
    return out;
  }
  /// From the next step on `deputy` computes island i (as islands() lists them), from the state that this one
  /// has now. It must outlive this step.
  void hand_over(int i, Deputy& deputy) { islands_[at(i)].deputy = &deputy; }
  /// Take the state back from the deputies, for state() and energy().
  void recall() {
    for (Island& i : islands_) {
      if (i.deputy == nullptr) continue;
      for (std::size_t w = 0; w < i.wires.size(); ++w) {
        Modes& m = wires_[at(i.wires[w])].modes;
        for (int n = 0; n < m.size(); ++n) {
          const auto x = i.deputy->partial(static_cast<int>(w), m.from[at(n)]);
          m.q[at(n)] = x[0];
          m.v[at(n)] = x[1];
        }
      }
      for (Body& b : i.bodies)
        for (R& v : b.modes.v) v = i.deputy->hammer();
    }
  }

  // =========================================================================================================
  // Errors put in on purpose
  // =========================================================================================================
  //
  // A gate that lets everything through would look just like one that works. So the tests hand it steps with
  // an error of known size (test_gate.cpp).

  /// Keep only `bits` of the 53 bits of every string partial's c_q, the square of its pitch.
  void coarsen_pitches(int bits) {
    for (Wire& s : wires_)
      for (R& c : s.modes.cq) {
        int e = 0;
        const double m = std::frexp(value(c), &e);
        c = std::ldexp(std::nearbyint(std::ldexp(m, bits)), e - bits);
      }
  }
  /// Make every felt stiffer by the factor 1 + by.
  void stiffen_felts(double by) {
    for (Island& i : islands_)
      for (Felt& f : i.felts) f.law.k = f.law.k * (R(1.0) + R(by));
  }

 private:
  // =========================================================================================================
  // The parts
  // =========================================================================================================

  /// Partials: their numbers from the plan and their state (the overview's step 1).
  struct Modes {
    std::vector<R> cq, delta, y0, mass;  ///< c_q [1/s], delta, y0 [m/(N s)], m [kg]
    std::vector<R> q, v;                 ///< place [m] and speed [m/s]
    std::vector<R> dv;                   ///< scratch: what the speed gains in this step without pushes
    std::vector<int> from;               ///< which partial of the bank each one is
    [[nodiscard]] int size() const { return static_cast<int>(q.size()); }
  };
  /// A point of a string or a hammer where something pushes.
  struct Port {
    int id = 0;                        ///< the owner's port number
    std::vector<R> w;                  ///< its weight for each partial
    std::array<R, kMaxSteps> lever{};  ///< psi_ij: how much of the end's speed it shares in small step j
    R y = 0.0;                         ///< its own one-step admittance [m/(N s)]
    R base = 0.0;               ///< sum_n M_qb,n y0_n w_n: what a push of 1 N adds to X in a small step [s]
    bool active = true;         ///< something acts here: a felt, or a damper that rests on the string
    R start = 0.0, gain = 0.0;  ///< its speed at the small step's start, and what it gains without pushes
    std::array<R, kMaxSteps> push{};  ///< the push on it in each small step [N]
  };
  /// One string in one direction of motion.
  struct Wire {
    int id = 0;                 ///< its number in the cluster
    int row = 0;                ///< the row of the bridge that it hangs on
    int steps = 1;              ///< K
    bool sub = false;           ///< it belongs to a sub-stepped group (the overview's two forms)
    R w = 1.0;                  ///< its end moves with w times the row
    R h = 0.0;                  ///< half a small step [s]
    R k_bb = 0.0, slack = 0.0;  ///< the end's stiffness [N/m]; S, the mass that the partials leave there [kg]
    R z = 0.0;                  ///< Z, its impedance at the bridge [kg/s]
    R u = 0.0;                  ///< the end's place [m]
    R vb = 0.0;                 ///< the end's speed at the start of this sample [m/s]
    R r0 = 0.0;                 ///< the pull with the end's speed held [N]
    Modes modes;
    std::vector<R> beta, c;   ///< M_qb,n [kg] and c_n = M_qb,n / m_n
    std::vector<R> aq, av;    ///< the partials' answer to a change of the end's speed by 1 m/s in the sample
    std::vector<Port> ports;  ///< the points in use: first the damper's, then the felts'
    int felt_points = 0;      ///< how many of them are the damper's: 0, 1, or 2 for a pair
    std::array<R, 2> g{};  ///< (c/2) / (1 + c Y_dd / 2) at each, the damper's strength as the step takes it

    /// The damper lies on the string.
    [[nodiscard]] bool damped() const { return felt_points > 0 && value(g[0]) != 0.0; }
  };
  /// A hammer: a rigid body, or any body with partials that stands on nothing.
  struct Body {
    int id = 0;  ///< its bank's number in its cluster
    Modes modes;
    std::vector<Port> ports;
    R lost = 0.0;  ///< what its partials lost in this sample [J]
  };
  /// One felt's row: what it touches, with which sign, and its state.
  struct Felt {
    struct Term {
      bool body = false;  ///< on a hammer, else on a string
      int owner = 0;      ///< which of the island's
      int port = 0;       ///< which of the owner's ports in use
      R coeff = 1.0;      ///< the compression grows with coeff times the port's speed
    };
    FeltId id;
    Law<R> law;
    std::vector<Term> terms;
    R d = 0.0;            ///< the compression [m]
    R force = 0.0;        ///< the force of the last small step [N]
    R mean = 0.0;         ///< its mean over the sample [N]
    bool missed = false;  ///< the hammer passes this string by (una corda)
  };
  /// What must be solved together before the bridge: a string alone with its damper, or the strings of one
  /// hammer with it and its felts.
  struct Island {
    int group = -1;  ///< the sub-stepped group it is, or -1
    int steps = 1;
    std::vector<int> wires;  ///< places in wires_
    std::vector<Body> bodies;
    std::vector<Felt> felts;
    std::vector<R> b;          ///< B, felts by felts [m/(N s)]
    Deputy* deputy = nullptr;  ///< who computes it, if not this step
  };
  /// For state_of: the board and the strings with their state, nothing prepared.
  struct Unprepared {};

  CoupledStep(const bdsm::Cluster<double>& c, Unprepared /*tag*/) {
    T_ = R(1.0) / R(c.fs());
    take_board(c);
    take_wires(c);
  }

  [[nodiscard]] static R squared(R x) { return x * x; }
  /// The damping of partial n [kg/s] and its energy at speed v [J], from the numbers that the step uses: with
  /// y0 = 1 / (m/T + c/2 + k h/2) the plan has c_q = y0 k and delta = y0 c.
  [[nodiscard]] static R loss_of(const Modes& m, int n) { return m.delta[at(n)] / m.y0[at(n)]; }
  [[nodiscard]] static R energy_of(const Modes& m, int n, R v) {
    return (m.mass[at(n)] * v * v + m.cq[at(n)] / m.y0[at(n)] * m.q[at(n)] * m.q[at(n)]) / R(2.0);
  }

  // =========================================================================================================
  // Taking over: the parts
  // =========================================================================================================

  /// The partials of a bank with their state.
  [[nodiscard]] Modes modes_of(const bdsm::ModalBank<double>& bank) const {
    Modes m;
    for (int i = 0; i < bank.modes(); ++i) {
      const int n = order_ == Order::reversed ? bank.modes() - 1 - i : i;
      m.cq.push_back(bank.c_q(n));
      m.delta.push_back(bank.delta(n));
      m.y0.push_back(bank.y0(n));
      m.mass.push_back(bank.mass(n));
      m.q.push_back(bank.position(n));
      m.v.push_back(bank.velocity(n));
      m.from.push_back(n);
    }
    m.dv.assign(m.q.size(), R(0.0));
    return m;
  }
  /// Port `id` of a bank as a point of its partials m.
  [[nodiscard]] static Port port_of(const bdsm::ModalBank<double>& bank, const Modes& m, int id) {
    Port p;
    p.id = id;
    for (int n = 0; n < m.size(); ++n) {
      p.w.push_back(bank.weight(id, m.from[at(n)]));
      p.y += p.w.back() * p.w.back() * m.y0[at(n)];
    }
    return p;
  }

  /// The host body: its partials, with each one-port element as one more that only its own port sees, and the
  /// rows' weights.
  void take_board(const bdsm::Cluster<double>& c) {
    const auto& host = (c.*reveal(ClusterHosts{}))[0];
    const bdsm::ModalBank<double>& bank = *(c.*reveal(ClusterBanks{}))[at(host.bank)];
    board_ = modes_of(bank);
    partials_ = board_.size();
    for (int i = 0; i < bank.elements(); ++i) {
      board_.cq.push_back(-R((bank.*reveal(ElementCq{}))[at(i)]));
      board_.delta.push_back(-R((bank.*reveal(ElementDelta{}))[at(i)]));
      board_.y0.push_back(bank.element_y0(i));
      board_.mass.push_back(bank.element_mass(i));
      board_.q.push_back(bank.element_position(i));
      board_.v.push_back(bank.element_velocity(i));
      board_.dv.push_back(0.0);
      board_.from.push_back(partials_ + i);
    }
    rows_ = c.host_ports();
    const std::size_t modes = at(board_.size());
    shape_.assign(at(rows_) * modes, R(0.0));
    for (int r = 0; r < rows_; ++r) {
      const int port = c.host_bank_port(r);
      R* const w = shape_.data() + at(r) * modes;
      for (int n = 0; n < partials_; ++n) w[n] = bank.weight(port, board_.from[at(n)]);
      for (int i = 0; i < bank.elements(); ++i)
        if (bank.element_port(i) == port) w[partials_ + i] = 1.0;
    }
    speed_.assign(at(rows_), R(0.0));
    change_ = pull_ = z_ = alone_ = push_ = speed_;
    for (int r = 0; r < rows_; ++r) speed_[at(r)] = along(r, board_.v);
  }

  /// sum_n shape(r, n) x_n: what row r sees of the board's partials.
  [[nodiscard]] R along(int r, const std::vector<R>& x) const {
    const R* const w = shape_.data() + at(r) * x.size();
    R sum = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n) sum += w[n] * x[n];
    return sum;
  }

  /// Every string: its constants, its state with the speeds counted from the end's, and its answer to a
  /// change of the end's speed.
  void take_wires(const bdsm::Cluster<double>& c) {
    const auto& strings = c.*reveal(ClusterStrings{});
    const int count = c.*reveal(ClusterStringCount{});
    place_.assign(at(count), 0);
    for (int i = 0; i < count; ++i) {
      const int id = order_ == Order::reversed ? count - 1 - i : i;
      const auto& slot = strings[at(id)];
      const bdsm::CBString<double>& string = *slot.s;
      const bdsm::ModalBank<double>& bank = string.bank();
      if (slot.hidx < 0) {
        refusal_ = "string " + std::to_string(id) + " hangs on nothing";
        return;
      }
      Wire s;
      s.id = id;
      s.row = slot.hidx;
      s.w = slot.w;
      s.sub = slot.sub >= 0;
      s.steps = s.sub ? c.substep_group(slot.sub).substeps() : 1;
      s.h = T_ / R(2.0 * s.steps);
      s.k_bb = string.boundary_stiffness();
      s.u = slot.bd->u_b;
      s.vb = s.w * speed_[at(s.row)];
      s.modes = modes_of(bank);
      // The speeds: the engine's are counted from vhat with small steps, from the end's speed without.
      const R shift = s.sub ? R(c.substep_group(slot.sub).string(slot.sub_str).vhat) - s.vb : R(0.0);
      s.slack = string.boundary_mass();
      R carried = 0.0, through = 0.0;
      for (int n = 0; n < s.modes.size(); ++n) {
        const R beta = bank.weight(string.beta_port(), s.modes.from[at(n)]);
        s.beta.push_back(beta);
        s.c.push_back(beta / s.modes.mass[at(n)]);
        s.modes.v[at(n)] += s.c.back() * shift;
        s.slack -= beta * s.c.back();
        carried += beta * beta * s.modes.y0[at(n)];
      }
      // Its answer to a change of the end's speed by one unit, and Z, by how much its pull changes with it:
      // the mass that the end has to take along, over T, and the spring that it stretches. With small steps
      // that mass is S and what the partials' speeds, first turned back by half the jump, add in the sample.
      for (int n = 0; n < s.modes.size(); ++n) {
        if (s.sub) {
          R q = 0.0, v = -s.c[at(n)] / R(2.0);
          for (int j = 0; j < s.steps; ++j) advance(s.modes, n, s.h, R(0.0), q, v);
          through += s.beta[at(n)] * (v + s.c[at(n)] / R(2.0));  // the partials' part of X
          s.aq.push_back(q);
          s.av.push_back(v - s.c[at(n)] / R(2.0));
        } else {
          s.av.push_back(-s.modes.y0[at(n)] * s.beta[at(n)] / T_);
          s.aq.push_back(s.h * s.av.back());
        }
      }
      const R mass = s.sub ? s.slack + through : R(string.boundary_mass()) - carried / T_;
      s.z = mass / T_ + s.k_bb * T_ / R(4.0);
      // The points in use: the damper's here, the felts' with take_felts.
      s.felt_points = string.dashpot_points();
      for (int k = 0; k < s.felt_points; ++k)
        s.ports.push_back(point_of(string, s, string.dashpot_port() + k));
      place_[at(id)] = static_cast<int>(wires_.size());
      wires_.push_back(std::move(s));
    }
  }
  /// Interior port `id` of a string, with its lever in each small step; refuses one that does not keep its
  /// touches.
  [[nodiscard]] Port point_of(const bdsm::CBString<double>& string, const Wire& s, int id) {
    if (!string.keeps(id))
      refusal_ = "port " + std::to_string(id) + " of string " + std::to_string(s.id) +
                 " does not keep its touches (ADR-0016)";
    Port p = port_of(string.bank(), s.modes, id);
    std::array<double, kMaxSteps> lever{};
    string.levers(id, s.steps, lever.data());
    for (int j = 0; j < s.steps; ++j) p.lever[at(j)] = lever[at(j)];
    for (int n = 0; n < s.modes.size(); ++n) p.base += s.beta[at(n)] * s.modes.y0[at(n)] * p.w[at(n)];
    return p;
  }

  /// The felts within reach, each with its strings and its hammer in one island, and every other string in an
  /// island of its own.
  void take_felts(const bdsm::Cluster<double>& c) {
    std::vector<int> island(wires_.size(), -1);  // by place in wires_
    take_felts_of(c, -1, 1, island);
    for (int g = 0; g < c.substep_groups(); ++g)
      take_felts_of(*c.substep_group(g).fast(), g, c.substep_group(g).substeps(), island,
                    &c.substep_group(g));
    for (std::size_t i = 0; i < wires_.size(); ++i)
      if (island[i] < 0) {
        Island one;
        one.steps = wires_[i].steps;
        one.wires.push_back(static_cast<int>(i));
        islands_.push_back(std::move(one));
      }
    for (std::size_t i = 0; i < islands_.size(); ++i)
      for (std::size_t f = 0; f < islands_[i].felts.size(); ++f) {
        felt_ids_.push_back(islands_[i].felts[f].id);
        felt_at_.push_back({static_cast<int>(i), static_cast<int>(f)});
      }
  }
  /// The felts of one cluster: c itself (group -1), or the fast cluster of a group.
  void take_felts_of(const bdsm::Cluster<double>& c, int group, int steps, std::vector<int>& island,
                     const bdsm::SubstepGroup<double>* g = nullptr) {
    const auto& ports = c.*reveal(ClusterPorts{});
    const auto& terms = c.*reveal(ClusterTerms{});
    const auto& banks = c.*reveal(ClusterBanks{});
    const std::size_t first = islands_.size();
    for (int k = 0; k < c.contacts(); ++k) {
      const auto& slot = (c.*reveal(ClusterContacts{}))[at(k)];
      if (slot.d < kReach && std::find(resting_.begin(), resting_.end(), FeltId{group, k}) == resting_.end())
        continue;
      // 1. The island: that of a string or a hammer which an earlier felt has brought, or a new one.
      std::size_t home = islands_.size();
      for (int t = 0; t < slot.count; ++t) {
        const auto& p = ports[at(terms[at(slot.first + t)].port)];
        for (std::size_t i = first; i < islands_.size(); ++i) {
          if (p.kind == 0) {
            for (const Body& b : islands_[i].bodies)
              if (b.id == p.owner) home = i;
          } else if (island[at(wire_of(p.owner, g))] == static_cast<int>(i)) {
            home = i;
          }
        }
      }
      if (home == islands_.size()) {
        islands_.emplace_back();
        islands_.back().group = group;
        islands_.back().steps = steps;
      }
      Island& is = islands_[home];
      // 2. The felt, and what its row names.
      Felt felt;
      felt.id = {group, k};
      felt.law = Law<R>(slot.law);
      felt.d = slot.d < kReach ? R(slot.d) + R(kAway) : R(slot.d);
      felt.force = slot.F_prev;
      for (int t = 0; t < slot.count; ++t) {
        const auto& term = terms[at(slot.first + t)];
        const auto& p = ports[at(term.port)];
        typename Felt::Term out;
        out.coeff = term.coeff;
        if (p.kind == 0) {
          if (group < 0 && p.owner == (c.*reveal(ClusterHosts{}))[0].bank)
            refusal_ = "a felt acts on the host itself";
          out.body = true;
          std::size_t b = 0;
          while (b < is.bodies.size() && is.bodies[b].id != p.owner) ++b;
          if (b == is.bodies.size()) {
            is.bodies.emplace_back();
            is.bodies.back().id = p.owner;
            is.bodies.back().modes = modes_of(*banks[at(p.owner)]);
          }
          Body& body = is.bodies[b];
          std::size_t q = 0;
          while (q < body.ports.size() && body.ports[q].id != p.port) ++q;
          if (q == body.ports.size()) body.ports.push_back(port_of(*banks[at(p.owner)], body.modes, p.port));
          out.owner = static_cast<int>(b);
          out.port = static_cast<int>(q);
        } else {
          const int w = wire_of(p.owner, g);
          Wire& s = wires_[at(w)];
          std::size_t i = 0;
          while (i < is.wires.size() && is.wires[i] != w) ++i;
          if (i == is.wires.size()) {
            is.wires.push_back(w);
            island[at(w)] = static_cast<int>(home);
          }
          std::size_t q = 0;
          while (q < s.ports.size() && s.ports[q].id != p.port) ++q;
          if (q == s.ports.size())
            s.ports.push_back(point_of(*(c.*reveal(ClusterStrings{}))[at(p.owner)].s, s, p.port));
          out.owner = static_cast<int>(i);
          out.port = static_cast<int>(q);
        }
        felt.terms.push_back(out);
      }
      is.felts.push_back(std::move(felt));
    }
  }
  /// The place in wires_ of string `owner` of a cluster: of the host itself, or of group g's fast cluster.
  [[nodiscard]] int wire_of(int owner, const bdsm::SubstepGroup<double>* g) const {
    if (g != nullptr)
      for (int k = 0; k < g->strings(); ++k)
        if (g->string(k).fast == owner) return place_[at(g->string(k).outer)];
    return place_[at(owner)];
  }

  // =========================================================================================================
  // Taking over: what is made once
  // =========================================================================================================

  /// Z of every row, and the matrix (I + Y Z)^-1 Y by Gauss's elimination with the largest pivot.
  void solve_rows() {
    const std::size_t n = at(rows_);
    for (R& z : z_) z = 0.0;
    for (const Wire& s : wires_) z_[at(s.row)] += s.w * s.w * s.z;
    std::vector<R> y(n * n, R(0.0)), a(n * n, R(0.0));
    const std::size_t modes = at(board_.size());
    for (std::size_t r = 0; r < n; ++r)
      for (std::size_t p = 0; p < n; ++p) {
        R sum = 0.0;
        for (std::size_t m = 0; m < modes; ++m)
          sum += shape_[r * modes + m] * shape_[p * modes + m] * board_.y0[m];
        y[r * n + p] = sum;
      }
    for (std::size_t r = 0; r < n; ++r)
      for (std::size_t p = 0; p < n; ++p) a[r * n + p] = y[r * n + p] * z_[p] + R(r == p ? 1.0 : 0.0);
    for (std::size_t col = 0; col < n; ++col) {
      std::size_t best = col;
      for (std::size_t r = col + 1; r < n; ++r)
        if (magnitude(a[r * n + col]) > magnitude(a[best * n + col])) best = r;
      for (std::size_t p = 0; p < n; ++p) {
        std::swap(a[col * n + p], a[best * n + p]);
        std::swap(y[col * n + p], y[best * n + p]);
      }
      const R pivot = R(1.0) / a[col * n + col];
      for (std::size_t p = 0; p < n; ++p) {
        a[col * n + p] *= pivot;
        y[col * n + p] *= pivot;
      }
      for (std::size_t r = 0; r < n; ++r) {
        if (r == col) continue;
        const R f = a[r * n + col];
        if (value(f) == 0.0) continue;
        for (std::size_t p = 0; p < n; ++p) {
          a[r * n + p] -= f * a[col * n + p];
          y[r * n + p] -= f * y[col * n + p];
        }
      }
    }
    solve_ = std::move(y);
  }

  /// B of an island: how fast felt c opens per newton of felt q, with the dampers' strengths of now.
  void admittance(Island& is) {
    const std::size_t n = is.felts.size();
    is.b.assign(n * n, R(0.0));
    for (std::size_t c = 0; c < n; ++c)
      for (std::size_t q = 0; q < n; ++q)
        for (const auto& s : is.felts[c].terms)
          for (const auto& t : is.felts[q].terms) {
            if (s.body != t.body || s.owner != t.owner) continue;
            R y = 0.0;
            if (s.body) {
              const Body& b = is.bodies[at(s.owner)];
              y = between(b.modes, b.ports[at(s.port)], b.ports[at(t.port)]);
            } else {
              const Wire& w = wires_[at(is.wires[at(s.owner)])];
              y = between(w.modes, w.ports[at(s.port)], w.ports[at(t.port)]);
              // The damper gives way under the felt's push as well.
              for (int k = 0; k < w.felt_points && w.damped(); ++k) {
                const Port& d = w.ports[at(k)];
                y -= w.g[at(k)] * between(w.modes, w.ports[at(s.port)], d) *
                     between(w.modes, d, w.ports[at(t.port)]);
              }
            }
            is.b[c * n + q] += s.coeff * t.coeff * y;
          }
  }
  /// The one-step admittance between two points of the same partials [m/(N s)].
  [[nodiscard]] static R between(const Modes& m, const Port& a, const Port& b) {
    R sum = 0.0;
    for (int n = 0; n < m.size(); ++n) sum += a.w[at(n)] * b.w[at(n)] * m.y0[at(n)];
    return sum;
  }

  // =========================================================================================================
  // One sample: the strings and hammers
  // =========================================================================================================

  /// One small step of partial n from (q, v) with the push already times y0.
  static void advance(const Modes& m, int n, R h, R pushed, R& q, R& v) {
    const R dv = pushed - (m.cq[at(n)] * (q + h * v) + m.delta[at(n)] * v);
    const R next = v + dv;
    q += h * (v + next);
    v = next;
  }
  /// What the partials' speeds gain in a small step without pushes, and each point's speed: at the start and
  /// its gain, the end moving with vb.
  static void look(Modes& m, std::vector<Port>& ports, R h, int j, R vb) {
    for (int n = 0; n < m.size(); ++n)
      m.dv[at(n)] = -(m.cq[at(n)] * (m.q[at(n)] + h * m.v[at(n)]) + m.delta[at(n)] * m.v[at(n)]);
    for (Port& p : ports) {
      p.push[at(j)] = p.gain = p.start = 0.0;
      if (!p.active) continue;
      p.start = p.lever[at(j)] * vb;
      for (int n = 0; n < m.size(); ++n) {
        p.start += p.w[at(n)] * m.v[at(n)];
        p.gain += p.w[at(n)] * m.dv[at(n)];
      }
    }
  }
  /// The partials' step, with the pushes of small step j on the points.
  static void move(Modes& m, const std::vector<Port>& ports, R h, int j) {
    for (const Port& p : ports) {
      const R e = p.push[at(j)];
      if (value(e) == 0.0) continue;
      for (int n = 0; n < m.size(); ++n) m.dv[at(n)] += m.y0[at(n)] * p.w[at(n)] * e;
    }
    for (int n = 0; n < m.size(); ++n) {
      const R next = m.v[at(n)] + m.dv[at(n)];
      m.q[at(n)] += h * (m.v[at(n)] + next);
      m.v[at(n)] = next;
    }
  }

  /// An island's sample with its strings' ends at the speeds they have, and their pulls R0 (the overview's
  /// step 1).
  void run(Island& is) {
    const R h = T_ / R(2.0 * is.steps);
    for (int i : is.wires) {
      Wire& s = wires_[at(i)];
      s.vb = s.w * speed_[at(s.row)];
      s.r0 = s.k_bb * (s.u + T_ / R(2.0) * s.vb);
    }
    for (Body& b : is.bodies) b.lost = 0.0;
    for (Felt& f : is.felts) f.mean = 0.0;
    if (is.deputy != nullptr) {
      std::vector<double> pulls(is.wires.size()), forces(is.felts.size());
      is.deputy->run(pulls, forces);
      for (std::size_t i = 0; i < pulls.size(); ++i) wires_[at(is.wires[i])].r0 += R(pulls[i]);
      for (std::size_t f = 0; f < forces.size(); ++f) is.felts[f].mean = forces[f];
      return;
    }
    for (int j = 0; j < is.steps; ++j) {
      for (int i : is.wires) look(wires_[at(i)].modes, wires_[at(i)].ports, h, j, wires_[at(i)].vb);
      for (Body& b : is.bodies) look(b.modes, b.ports, h, j, R(0.0));
      if (!is.felts.empty()) press(is, h, j);
      for (int i : is.wires) {
        Wire& s = wires_[at(i)];
        // The damper: e = -g (its speed at the start + at the end without it), the felts' pushes included.
        // Its two points do not feel each other within a small step: the string's prepare() turned them so.
        for (int k = 0; k < s.felt_points && s.damped(); ++k) {
          Port& d = s.ports[at(k)];
          R twice = d.start + d.start + d.gain;
          for (std::size_t f = at(s.felt_points); f < s.ports.size(); ++f) {
            const Port& p = s.ports[f];
            if (value(p.push[at(j)]) == 0.0) continue;
            twice += between(s.modes, d, p) * p.push[at(j)];
            if (k == 0) ++meetings_;
          }
          d.push[at(j)] = -(s.g[at(k)] * twice);
        }
        // What the pull gets of this small step. A push at the host's rate hands the end nothing in the
        // sample (its G is zero by ADR-0016); with small steps, what the partials pass on less the levers'
        // share.
        R x = 0.0;
        for (int n = 0; n < s.modes.size(); ++n) x += s.beta[at(n)] * s.modes.dv[at(n)];
        if (s.sub)
          for (const Port& p : s.ports) {
            x += p.push[at(j)] * p.base;
            s.r0 -= p.lever[at(j)] * p.push[at(j)] / R(static_cast<double>(s.steps));
          }
        s.r0 += x / T_;
        move(s.modes, s.ports, h, j);
      }
      for (Body& b : is.bodies) {
        const std::vector<R> v = b.modes.v;
        move(b.modes, b.ports, h, j);
        for (int n = 0; n < b.modes.size(); ++n)
          b.lost += R(2.0) * h * loss_of(b.modes, n) * squared((v[at(n)] + b.modes.v[at(n)]) / R(2.0));
      }
    }
  }

  /// The felts of an island in small step j: their forces, their compressions at its end, the pushes.
  void press(Island& is, R h, int j) {
    const std::size_t n = is.felts.size();
    std::vector<R> x(n), f(n);
    for (std::size_t c = 0; c < n; ++c) {
      const Felt& felt = is.felts[c];
      R way = 0.0;  // start plus end speed of the compression, no felt pushing
      for (const auto& t : felt.terms) {
        const Port& p = port(is, t);
        R twice = p.start + p.start + p.gain;
        if (!t.body) {
          const Wire& w = wires_[at(is.wires[at(t.owner)])];
          for (int k = 0; k < w.felt_points && w.damped(); ++k) {
            const Port& d = w.ports[at(k)];
            twice -= w.g[at(k)] * between(w.modes, p, d) * (d.start + d.start + d.gain);
          }
        }
        way += t.coeff * twice;
      }
      x[c] = felt.d + h * way;
      f[c] = felt.missed ? R(0.0) : felt.force;
    }
    solve_felts(is, x, h, f);
    for (std::size_t c = 0; c < n; ++c) {
      Felt& felt = is.felts[c];
      R d = x[c];
      for (std::size_t q = 0; q < n; ++q) d -= h * is.b[c * n + q] * f[q];
      if (!felt.missed) lost_ += f[c] * (d - felt.d) - (felt.law.potential(d) - felt.law.potential(felt.d));
      felt.d = d;
      felt.force = f[c];
      felt.mean += f[c] / R(static_cast<double>(is.steps));
      for (const auto& t : felt.terms) port(is, t).push[at(j)] -= t.coeff * f[c];
    }
  }
  /// The port that a felt's term names.
  [[nodiscard]] Port& port(Island& is, const typename Felt::Term& t) {
    return t.body ? is.bodies[at(t.owner)].ports[at(t.port)]
                  : wires_[at(is.wires[at(t.owner)])].ports[at(t.port)];
  }

  /// The forces f with f_c = Phi_c(d_c, x_c - h sum_q B_cq f_q), from the last ones: Newton's method on all
  /// of them, its step halved while that does not bring the equations closer. Should it not arrive (a felt
  /// that is just let go), it starts again from forces found one after the other by bisection, in doubles.
  void solve_felts(const Island& is, const std::vector<R>& x, R h, std::vector<R>& f) {
    const std::size_t n = is.felts.size();
    const R tau = h + h;
    bool open = true;
    for (std::size_t c = 0; c < n; ++c)
      open = open && (is.felts[c].missed || (is.felts[c].d <= R(0.0) && x[c] <= R(0.0)));
    if (open) {
      for (R& one : f) one = 0.0;
      return;
    }
    // The last step of Newton's method is the error of the forces before it; after it the error is of the
    // size of its square.
    constexpr double fine = std::is_same_v<R, double> ? 1e-13 : 1e-24;
    if (!newton(is, x, h, tau, fine, f)) {
      bisect(is, x, value(h), f);
      (void)newton(is, x, h, tau, fine, f);  // what it leaves is measured below
    }
    double scale = 0.0, off = 0.0;
    const std::vector<R> miss = misses(is, x, h, tau, f, nullptr);
    for (std::size_t c = 0; c < n; ++c) {
      scale = std::max(scale, std::fabs(value(f[c])));
      off = std::max(off, std::fabs(value(miss[c])));
    }
    if (scale > 0.0) miss_ = std::max(miss_, off / scale);
  }
  /// f_c - Phi_c at the forces f, and each law's slope.
  [[nodiscard]] std::vector<R> misses(const Island& is, const std::vector<R>& x, R h, R tau,
                                      const std::vector<R>& f, std::vector<R>* slopes) const {
    const std::size_t n = is.felts.size();
    std::vector<R> out(n);
    for (std::size_t c = 0; c < n; ++c) {
      R d = x[c];
      for (std::size_t q = 0; q < n; ++q) d -= h * is.b[c * n + q] * f[q];
      using Push = typename Law<R>::Push;
      const Push push = is.felts[c].missed ? Push{} : is.felts[c].law.push(is.felts[c].d, d, tau);
      out[c] = f[c] - push.force;
      if (slopes != nullptr) (*slopes)[c] = push.slope;
    }
    return out;
  }
  /// Newton's method from f; whether it arrived at `fine` of the largest force.
  [[nodiscard]] bool newton(const Island& is, const std::vector<R>& x, R h, R tau, double fine,
                            std::vector<R>& f) const {
    const std::size_t n = is.felts.size();
    const auto size = [](const std::vector<R>& v) {
      double m = 0.0;
      for (const R& one : v) m = std::max(m, std::fabs(value(one)));
      return m;
    };
    std::vector<R> slope(n), miss = misses(is, x, h, tau, f, &slope);
    for (int round = 0; round < 40; ++round) {
      // (I + diag(slope) h B) step = -miss
      std::vector<R> a(n * n), step(n);
      for (std::size_t c = 0; c < n; ++c) {
        step[c] = -miss[c];
        for (std::size_t q = 0; q < n; ++q)
          a[c * n + q] = slope[c] * h * is.b[c * n + q] + R(c == q ? 1.0 : 0.0);
      }
      for (std::size_t c = 0; c < n; ++c)
        for (std::size_t r = 0; r < n; ++r) {  // the matrix has a dominant diagonal part: no pivoting
          if (r == c) continue;
          const R k = a[r * n + c] / a[c * n + c];
          for (std::size_t q = 0; q < n; ++q) a[r * n + q] -= k * a[c * n + q];
          step[r] -= k * step[c];
        }
      for (std::size_t c = 0; c < n; ++c) step[c] = step[c] / a[c * n + c];
      const double was = size(miss);
      std::vector<R> next(n);
      for (int halving = 0; halving < 30; ++halving) {
        for (std::size_t c = 0; c < n; ++c) {
          next[c] = f[c] + step[c];
          if (next[c] < R(0.0)) next[c] = 0.0;
        }
        miss = misses(is, x, h, tau, next, &slope);
        if (size(miss) < was || size(step) <= fine * size(next)) break;
        for (R& one : step) one = one / R(2.0);
      }
      f = next;
      if (size(miss) == 0.0 || size(step) <= fine * size(f)) return size(miss) <= 1e3 * fine * size(f);
    }
    return false;
  }
  /// A start for Newton's method: the felts one after the other, each force by bisection, until none moves.
  void bisect(const Island& is, const std::vector<R>& x, double h, std::vector<R>& f) const {
    const std::size_t n = is.felts.size();
    std::vector<double> now(n, 0.0);
    for (int sweep = 0; sweep < 200; ++sweep) {
      double moved = 0.0, largest = 0.0;
      for (std::size_t c = 0; c < n; ++c) {
        if (is.felts[c].missed) continue;
        Law<double> law;
        law.k = value(is.felts[c].law.k);
        law.alpha = value(is.felts[c].law.alpha);
        law.lambda = value(is.felts[c].law.lambda);
        const double d = value(is.felts[c].d);
        double free = value(x[c]);
        for (std::size_t q = 0; q < n; ++q)
          if (q != c) free -= h * value(is.b[c * n + q]) * now[q];
        const double own = h * value(is.b[c * n + c]);
        double lo = 0.0, hi = law.push(d, free, 2.0 * h).force;
        for (int i = 0; i < 60 && hi > lo; ++i) {
          const double mid = 0.5 * (lo + hi);
          (mid < law.push(d, free - own * mid, 2.0 * h).force ? lo : hi) = mid;
        }
        const double next = 0.5 * (lo + hi);
        moved = std::max(moved, std::fabs(next - now[c]));
        largest = std::max(largest, next);
        now[c] = next;
      }
      if (moved <= 1e-13 * largest) break;
    }
    for (std::size_t c = 0; c < n; ++c) f[c] = now[c];
  }

  // =========================================================================================================
  // One sample: the board, and what it hands back
  // =========================================================================================================

  /// The overview's step 2; the rows' speeds and what they changed by; the mics.
  void move_board() {
    const std::size_t n = at(rows_), modes = at(board_.size());
    const R h = T_ / R(2.0);
    for (int m = 0; m < board_.size(); ++m)
      board_.dv[at(m)] = -(board_.cq[at(m)] * (board_.q[at(m)] + h * board_.v[at(m)]) +
                           board_.delta[at(m)] * board_.v[at(m)]);
    for (int r = 0; r < rows_; ++r) alone_[at(r)] = along(r, board_.dv);
    // Delta = alone - (I + Y Z)^-1 Y (Z alone + pull): the same solution, without the inverse itself.
    for (std::size_t r = 0; r < n; ++r) push_[r] = z_[r] * alone_[r] + pull_[r];
    for (std::size_t r = 0; r < n; ++r) {
      R sum = 0.0;
      for (std::size_t p = 0; p < n; ++p) sum += solve_[r * n + p] * push_[p];
      change_[r] = alone_[r] - sum;
    }
    for (std::size_t r = 0; r < n; ++r) push_[r] = -(z_[r] * change_[r] + pull_[r]);
    for (R& s : sound_) s = 0.0;
    for (std::size_t m = 0; m < modes; ++m) {
      R e = 0.0;
      for (std::size_t r = 0; r < n; ++r) e += shape_[r * modes + m] * push_[r];
      const R next = board_.v[m] + (board_.dv[m] + board_.y0[m] * e);
      if (m < at(partials_))
        for (int j = 0; j < mics_; ++j) {
          const std::size_t w = at(j) * at(partials_) + at(board_.from[m]);
          sound_[at(j)] += R(now_[w]) * next - R(before_[w]) * board_.v[m];
        }
      board_.q[m] += h * (board_.v[m] + next);
      board_.v[m] = next;
    }
    // The strings follow the rows as the board's partials now have them.
    for (int r = 0; r < rows_; ++r) {
      const R now = along(r, board_.v);
      change_[at(r)] = now - speed_[at(r)];
      speed_[at(r)] = now;
    }
  }

  /// A string whose end's speed changed by D in the sample (the overview's step 3); its partials with it, but
  /// for a deputy's.
  void take_up(Wire& s, R D, bool partials = true) {
    for (int n = 0; partials && n < s.modes.size(); ++n) {
      s.modes.q[at(n)] += D * s.aq[at(n)];
      s.modes.v[at(n)] += D * s.av[at(n)];
    }
    s.u += T_ * (s.vb + D / R(2.0));
  }

  /// For balance(): the sample of string s once more in one go, its end's speed changing by D, with the
  /// pushes that s.ports hold. Returns what its partials and its damper lose [J].
  [[nodiscard]] R replay(Wire& s, R D) const {
    const R half = D / R(2.0), tau = R(2.0) * s.h;
    R lost = 0.0;
    if (s.sub)
      for (int n = 0; n < s.modes.size(); ++n) s.modes.v[at(n)] -= half * s.c[at(n)];
    for (int j = 0; j < s.steps; ++j) {
      std::array<R, 2> felt{};  // the mean speed at each of the damper's points
      for (int k = 0; k < s.felt_points; ++k) felt[at(k)] = s.ports[at(k)].lever[at(j)] * (s.vb + half);
      for (int n = 0; n < s.modes.size(); ++n) {
        R e = s.sub ? R(0.0) : -(s.beta[at(n)] * D / T_);
        for (const Port& p : s.ports) e += p.w[at(n)] * p.push[at(j)];
        const R v = s.modes.v[at(n)];
        advance(s.modes, n, s.h, s.modes.y0[at(n)] * e, s.modes.q[at(n)], s.modes.v[at(n)]);
        const R mean = (v + s.modes.v[at(n)]) / R(2.0);
        lost += tau * loss_of(s.modes, n) * mean * mean;
        for (int k = 0; k < s.felt_points; ++k) felt[at(k)] += s.ports[at(k)].w[at(n)] * mean;
      }
      for (int k = 0; k < s.felt_points; ++k) lost -= tau * s.ports[at(k)].push[at(j)] * felt[at(k)];
    }
    if (s.sub)
      for (int n = 0; n < s.modes.size(); ++n) s.modes.v[at(n)] -= half * s.c[at(n)];
    return lost;
  }

  /// The partials m as state() lists them: place and speed, in the bank's order.
  static void put(State& out, const Modes& m) {
    const std::size_t first = out.x.size();
    out.x.resize(first + 2 * m.q.size());
    out.scale.resize(out.x.size());
    for (int n = 0; n < m.size(); ++n) {
      const std::size_t i = first + 2 * at(m.from[at(n)]);
      out.x[i] = dd(m.q[at(n)]);
      out.scale[i] = std::sqrt(0.5 * value(m.cq[at(n)] / m.y0[at(n)]));
      out.x[i + 1] = dd(m.v[at(n)]);
      out.scale[i + 1] = std::sqrt(0.5 * value(m.mass[at(n)]));
    }
  }

  // =========================================================================================================
  // The data
  // =========================================================================================================

  Order order_ = Order::as_listed;           ///< the order of the sums
  std::vector<FeltId> resting_;              ///< felts out of reach that it follows all the same
  std::string refusal_;                      ///< refusal()
  R T_ = 0.0;                                ///< the sample [s]
  Modes board_;                              ///< the host body's partials, then its elements
  int partials_ = 0;                         ///< how many of them are partials
  int rows_ = 0;                             ///< the rows of the bridge
  std::vector<R> shape_;                     ///< rows by partials: each row's weights
  std::vector<R> speed_, change_;            ///< per row: its speed [m/s], and what the last sample added
  std::vector<R> pull_, z_;                  ///< per row: its strings' R0 [N] and Z [kg/s], added up
  std::vector<R> alone_, push_;              ///< per row: scratch of move_board
  std::vector<R> solve_;                     ///< (I + Y Z)^-1 Y, rows by rows [m/(N s)]
  std::vector<Wire> wires_;                  ///< the strings, in the order of the sums
  std::vector<int> place_;                   ///< a string's place in wires_, by its number in the cluster
  std::vector<Island> islands_;              ///< what is solved together before the bridge
  std::vector<FeltId> felt_ids_;             ///< felts()
  std::vector<std::array<int, 2>> felt_at_;  ///< and where each is: island, place in it
  int mics_ = 0;                             ///< listen()
  std::vector<double> now_, before_;         ///< its weights, mic by mic
  std::vector<R> sound_;                     ///< per mic, the last sample [Pa]
  R lost_ = 0.0;                             ///< what the felts lost, for balance() [J]
  double miss_ = 0.0;                        ///< felt_miss()
  long meetings_ = 0;                        ///< meetings()
};

}  // namespace bdsmtest::exact
