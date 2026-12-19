#pragma once
// Cluster: banks, Craig-Bampton strings attached to host ports, and junctions between
// solver ports, solved together every sample with no unit delay. ADR-0001 sections 3-6.
//
// Per step:
//   1. free passes; strings' hybrid terms (R0, ftilde)
//   2. host elimination with no junction efforts: Delta0 = M (f_free - f) - MY R0
//   3. solver-port free flows phi; linear junctions lambda0 = A^-1 (C phi - r)
//   4. contacts: a = C_C phi - W lambda0, Newton on F (M2), lambda = lambda0 - K F
//   5. efforts e_S = -C_L^T lambda - C_C^T F, host Delta, string deltas and reactions
//   6. apply everything; junction states advance with the actual flows
//
// Strings whose storage is a StringLayout's run through it: prepare() groups consecutive
// strings (in cluster order) that sit on consecutive segments of one layout with one port
// count into runs, and steps 1 and 6 advance a run with one segmented pass (free_run,
// apply_run) instead of one bank call per string. That is bit-identical to the per-bank path,
// which every other string takes, up to the sign of a zero sum (string_layout.hpp, "Zero
// signs").
//
// All solver math is double; banks run in T. Configuration and prepare() run off the
// audio thread (or at control rate); step() never allocates.
//
// Control rate (ADR-0002 3.7, step A2): a string's port impedance Z_s (dampers, the note-on
// lift, tension at M4) changes through the host update service. set_string_impedance and
// stage_string_update stage a change; it is applied at the next control tick, the start of the
// first step whose sample_time() is a multiple of kControlPeriod, or at once by
// apply_host_updates (B5's lift at the note-on sample). An update recomputes each touched row's
// Z_H from its member list in string order, updates M Y_H per changed row (host_update.hpp:
// Sherman-Morrison, Woodbury or a refactor, by a deterministic cost model), and refreshes the
// solver blocks once for every host block with a committed string, whether or not a Z_H changed
// (a committed string's G and interior Y0 enter Yc: a moved strike point changes them alone):
// the effective admittance is never stored (Yc evaluates an entry from M Y_H on demand,
// ADR-0001 3.5), and the contact Schur complement is refreshed for the diagonals and the active
// contacts' rows; any other entry is evaluated on demand until its contact can close, when its
// row is refreshed (contact_b).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#if !defined(PM_EMBEDDED)
#include <string>
#endif

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/junctions/contact.hpp"
#include "pm/junctions/host_update.hpp"
#include "pm/junctions/substep.hpp"
#include "pm/la/dense.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/string_layout.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

/// One entry of a junction's constraint row: coefficient on a solver port's flow.
struct Term {
  int port = 0;
  double coeff = 1.0;
};

enum class JunctionKind : std::uint8_t { rigid, spring_damper };

/// Energy bookkeeping for one step (filled by step<true>).
struct ClusterAudit {
  double dissipated = 0.0;       ///< banks, dampers, contacts, sleep discards
  double ext_work = 0.0;         ///< work done by external efforts
  double constraint_work = 0.0;  ///< power absorbed by rigid junctions (rounding level)
  /// Contact dissipation the laws book at the actual motion, sum of (Phi - F_el)(d+ - d):
  /// part of `dissipated`. It equals the actual dissipation only where every law is met, so
  /// the per-step balance also tests the contact solve's residual.
  double contact_dissipated = 0.0;
  /// Actual contact dissipation, sum over contacts of F (d+ - d) - (V(d+) - V(d)) with the
  /// applied force F: the passivity measure, valid whether or not the solve converged.
  double contact_actual_dissipated = 0.0;
  /// The smallest per-contact F (d+ - d) - (V(d+) - V(d)) of the step (0 without contacts):
  /// >= 0 up to the solve's residual for passive contacts. A sub-stepped group's contacts count
  /// once per sub-step, an idle group's with 0 (they stay open).
  double contact_actual_dissipated_min = 0.0;
  double gross_work = 0.0;  ///< sum over ports of T |e| |f|: normalizes the balance error
  /// max |f_end - (phi + Yeff e)| / max(|f_end|, |phi|) over solver ports: the solve's
  /// prediction against the banks' actual end-of-step flows (should be rounding level).
  double prediction_error = 0.0;
  /// The banks' one-port elements' part of `dissipated` (ADR-0002 5.5: D_hb, the bridge's
  /// high band): the sum over banks, in bank order, of BankStepAudit::element_dissipated, each
  /// T sum_i u_i^2 over that bank's element drives.
  double high_band_dissipated = 0.0;
  /// The strings' dashpots' part of `dissipated` (ADR-0002 Q3): the sum over strings with an
  /// engaged dashpot, in string order, of T c fbar_d^2 >= 0 (CBString::dashpot_dissipation).
  double damper_dissipated = 0.0;
  /// Stored energy a host update at the start of this step changed (ADR-0002 3.6): the sum over
  /// the strings it committed of their energy after minus before the commit, so that
  /// E(k+1) - E(k) = ext_work - dissipated + parametric_work. A change of Z_s alone (a damper, the
  /// note-on lift) moves no stored-energy constant and touches no state (q, q_dot, u_b, v_b): it
  /// books exactly 0. A commit hook that moves one (tension, K_bb) books its change here.
  double parametric_work = 0.0;
};

/// Per-contact telemetry for the last step, written from the final forces.
struct ContactState {
  double force = 0.0;        ///< step force F [N]
  double compression = 0.0;  ///< d at the end of the step [m]
  double rate = 0.0;         ///< compression rate at the end of the step [m/s]
  int iterations = 0;        ///< Newton iterations (law evaluations at iterates) this step
  /// In the final active set: F != 0 (only a contact glued by the freeze fallback can carry
  /// F < 0), or it could close this step.
  bool active = false;
  /// The cluster's contact solve met the tolerance this step (the joint residual with every
  /// contact's final force, or with one contact a converged scalar solve, whose result can
  /// miss that tolerance where kappa is 1e6 or more: by up to 1.5e4 times at kappa 7.5e8,
  /// milligram bodies pushed into meganewton walls; ADR-0001 5.4); true for a
  /// contact outside the active set. False on a step whose solve failed, where the forces
  /// are a fallback's: the passive scalar bracket end when one contact is live, otherwise a
  /// candidate whose passivity was checked (the Gauss-Seidel sweeps', the freeze's or the
  /// glue's; ADR-0001 5.4).
  bool converged = true;
  // The contact's scalar problem with the other contacts' final forces (diagnostics):
  // solve_contact(law, start_compression, free_increment, half_T_b, T, warm_start)
  // reproduces `force` when the solve converged.
  double start_compression = 0.0;
  double free_increment = 0.0;
  double half_T_b = 0.0;
  double warm_start = 0.0;  ///< the step's warm start (extrapolated from the last forces)
};

/// The bases lcp_least_index remembers to detect a cycle.
inline constexpr int kLcpRecentBases = 16;

/// A 64-bit key of index i for hashing a basis (the XOR of its members' keys): splitmix64.
[[nodiscard]] inline std::uint64_t lcp_basis_key(int i) noexcept PM_NONBLOCKING {
  std::uint64_t x = static_cast<std::uint64_t>(i) + 0x9E3779B97F4A7C15ULL;
  x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
  return x ^ (x >> 31U);
}

/// Murty's least-index principal pivoting for the linear complementarity problem
///   z >= 0,   w = q + M z >= 0,   z_i w_i = 0   (every i),
/// with M (n x n, row-major) symmetric positive definite: M0 + diag(reg), reg (n entries) a
/// regularization already on M's diagonal (nullptr: none). From the empty basis: solve the
/// basic block's equations w_B = 0 (Cholesky), then flip the least index i whose z_i (basic)
/// or w_i (not basic) is below -(tol size_i + zreg), with size_i the magnitude of row i's
/// terms and zreg = max over basic a of reg_a |z_a|: the regularization changes basic
/// equation a by reg_a z_a, so complementarity is not judged finer than that. In exact
/// arithmetic the method ends on a P-matrix after at most 2^n - 1 pivots and never revisits a
/// basis (Murty 1974). In floating point it can cycle: on a nearly singular basic block a
/// w_i of rounding size flips i in and the re-solve gives z_i < 0, which flips it out. So it
/// also stops when a basis repeats one of the last 16 (a 64-bit hash of each), and after
/// max_pivots. On return z holds the solution (zero off the basic set), basic[i] is 1 on the
/// basic set, idx[0..m) lists its indices in order, and L (scratch of n x n, leading
/// dimension m) holds the basic block's Cholesky factor; r is scratch of n. Returns the
/// number of pivots, or a negative value: -1 past max_pivots, -2 on a repeated basis, -3 if
/// a basic block does not factor. Allocation-free: O(n^3) per pivot.
inline int lcp_least_index(int n, const double* M, const double* reg, const double* q, double tol,
                           int max_pivots, double* z, int* basic, int* idx, int& m, double* L,
                           double* r) noexcept PM_NONBLOCKING {
  for (int i = 0; i < n; ++i) basic[i] = 0;
  std::uint64_t seen[kLcpRecentBases] = {};  // hashes of the last bases; seen[0] = 0, the empty basis
  int n_seen = 1;
  std::uint64_t hash = 0;
  int pivots = 0;
  for (;;) {
    m = 0;
    for (int i = 0; i < n; ++i) {
      z[i] = 0.0;
      if (basic[i] != 0) idx[m++] = i;
    }
    double zreg = 0.0;
    if (m > 0) {
      for (int a = 0; a < m; ++a) {
        for (int b = 0; b < m; ++b) L[a * m + b] = M[idx[a] * n + idx[b]];
        r[a] = -q[idx[a]];
      }
      if (!la::cholesky_factor(L, m)) return -3;
      la::cholesky_solve(L, m, r);
      for (int a = 0; a < m; ++a) {
        z[idx[a]] = r[a];
        if (reg != nullptr) zreg = std::fmax(zreg, reg[idx[a]] * std::fabs(r[a]));
      }
    }
    int violated = -1;
    for (int i = 0; i < n && violated < 0; ++i) {
      double w = q[i];
      double size = std::fabs(q[i]);
      for (int a = 0; a < m; ++a) {
        const double t = M[i * n + idx[a]] * z[idx[a]];
        w += t;
        size += std::fabs(t);
      }
      if ((basic[i] != 0 ? z[i] : w) < -fmadd(tol, size, zreg)) violated = i;
    }
    if (violated < 0) return pivots;
    if (++pivots > max_pivots) return -1;
    basic[violated] ^= 1;
    hash ^= lcp_basis_key(violated);
    const int last = n_seen < kLcpRecentBases ? n_seen : kLcpRecentBases;
    for (int k = 0; k < last; ++k)
      if (seen[k] == hash) return -2;
    seen[n_seen % kLcpRecentBases] = hash;
    ++n_seen;
  }
}

/// Tests' access to a cluster's per-sample quantities and to the states behind an assembly's
/// outputs (defined by tests only: P3's check records them bit for bit, tests/cpp/t21; ADR-0003
/// 7.3). Cluster, TwoAxisBridge, KeyChord, BridgeKey and StringKey befriend it.
struct ClusterTestAccess;

template <class T>
class Cluster {
 public:
  struct Capacity {
    int banks = 4;
    int strings = 4;
    int ports = 16;          ///< solver ports
    int junctions = 16;      ///< linear junctions
    int contacts = 4;        ///< Hunt-Crossley contacts
    int terms = 64;          ///< total constraint-row entries
    int host_ports = 16;     ///< total host ports across hosts
    int substep_groups = 0;  ///< sub-stepped components (add_substep_group, ADR-0002 6.2)
  };

  static constexpr int kMaxBankPorts = ModalBank<T>::kMaxPorts;

  static constexpr std::size_t max4(std::size_t a, std::size_t b, std::size_t c, std::size_t d) noexcept {
    const std::size_t ab = a > b ? a : b;
    const std::size_t cd = c > d ? c : d;
    return ab > cd ? ab : cd;
  }

  /// The most banks, and the most strings, a cluster takes: a solver port stores its owner's
  /// index in 16 bits (bank 32768 became owner -32768, and prepare() indexed banks_ with it).
  static constexpr int kMaxOwners = std::numeric_limits<std::int16_t>::max();

  /// Whether init takes capacity c on a target whose std::size_t holds at most size_max (a
  /// parameter so that a 64-bit host can check a 32-bit target's bound): every count
  /// non-negative, banks and strings at most kMaxOwners, and every element count of init's
  /// storage (products such as ports^2 doubles for the effective admittance), every byte
  /// count and their sum at most size_max. With a 32-bit size_t, 65536 ports wrapped to an
  /// empty block and 65537 to one of 1 MB, which prepare() then indexed as 2^32 doubles.
  static constexpr bool capacity_fits(
      const Capacity& c, std::size_t size_max = std::numeric_limits<std::size_t>::max()) noexcept {
    return storage_bytes(c, size_max).ok;
  }

  /// The arena bytes init needs for capacity c, or SIZE_MAX for a capacity it refuses
  /// (capacity_fits is false).
  static constexpr std::size_t required_bytes(const Capacity& c) noexcept {
    const ByteSum sum = storage_bytes(c, std::numeric_limits<std::size_t>::max());
    return sum.ok ? sum.total : std::numeric_limits<std::size_t>::max();
  }

  /// Carve the cluster from the arena: a new, empty cluster (no components, nothing
  /// prepared, every counter at zero). The sample rate fs_hz must be finite and positive and
  /// every capacity non-negative, and the capacity one the cluster can hold (capacity_fits:
  /// at most kMaxOwners banks and strings, and storage whose size std::size_t can count).
  ///
  /// The cluster is initialized() only once init has returned ok. Every failure
  /// (invalid_argument, returned before the arena is touched, or out_of_memory) leaves it
  /// uninitialized, also when an earlier init had succeeded: zero capacity and no
  /// components. add_bank, add_string, the port, junction and contact calls then return
  /// -1, prepare() returns not_ready, and step() does nothing.
  ///
  /// A host cluster's init() first releases the fast clusters of its sub-stepped groups
  /// (add_substep_group): from then on they and the groups take configuration calls again. It finds
  /// the groups it holds through the groups themselves and reads nothing of the arena of its
  /// previous init, so the caller may free that arena, or reuse it after Arena::reset(), before this
  /// init(), and a key may carve its other parts before it calls its host cluster's init()
  /// (StringKey, BridgeKey and KeyChord do). On a group's fast cluster, until its host's init()
  /// releases it, init() returns invalid_argument and changes nothing (the host keeps stepping the
  /// group).
  Status init(Arena& arena, const Capacity& cap, double fs_hz) noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host's
    release_groups();
    reset_uninitialized();
    if (!(fs_hz > 0.0) || !std::isfinite(fs_hz) || !capacity_fits(cap)) return Status::invalid_argument;
    fs_ = fs_hz;
    T_ = 1.0 / fs_hz;
    const auto P = static_cast<std::size_t>(cap.ports);
    const auto J = static_cast<std::size_t>(cap.junctions);
    const auto C = static_cast<std::size_t>(cap.contacts);
    const auto H = static_cast<std::size_t>(cap.host_ports);
    const auto B = static_cast<std::size_t>(cap.banks);
    const auto S = static_cast<std::size_t>(cap.strings);
    const auto mx = max4(P, J, C, H);
    banks_ = arena.alloc<ModalBank<T>*>(B);
    strings_ = arena.alloc<StringSlot>(S);
    dslots_ = arena.alloc<DashSlot>(S);
    runs_ = arena.alloc<RunSlot>(S);
    ports_ = arena.alloc<PortSlot>(P);
    junctions_ = arena.alloc<JunctionSlot>(J);
    contacts_ = arena.alloc<ContactSlot>(C);
    terms_ = arena.alloc<Term>(static_cast<std::size_t>(cap.terms));
    hosts_ = arena.alloc<HostSlot>(B);
    host_port_list_ = arena.alloc<int>(H);
    bank_ext_ = arena.alloc<double>(B * kMaxBankPorts);
    bank_eff_ = arena.alloc<double>(B * kMaxBankPorts);
    str_ext_ = arena.alloc<double>(S * kMaxBankPorts);
    str_eff_ = arena.alloc<double>(S * kMaxBankPorts);
    A_ = arena.alloc<double>(J * J);
    W_ = arena.alloc<double>(C * J);
    K_ = arena.alloc<double>(C * J);
    Bc_ = arena.alloc<double>(C * C);
    YH_ = arena.alloc<double>(H * H);
    MY_ = arena.alloc<double>(H * H);
    ZH_ = arena.alloc<double>(H);
    hu_ = arena.alloc<double>(H);
    rhs_h_ = arena.alloc<double>(H);
    R0H_ = arena.alloc<double>(H);
    delta0_ = arena.alloc<double>(H);
    delta_ = arena.alloc<double>(H);
    ge_ = arena.alloc<double>(H);
    phi_ = arena.alloc<double>(P);
    f_start_ = arena.alloc<double>(P);
    f_end_ = arena.alloc<double>(P);
    e_S_ = arena.alloc<double>(P);
    lambda_ = arena.alloc<double>(J);
    rhs_j_ = arena.alloc<double>(J);
    frel_ = arena.alloc<double>(J);
    F_ = arena.alloc<double>(C);
    a_c_ = arena.alloc<double>(C);
    ddf_ = arena.alloc<double>(C);
    cscr_ = arena.alloc<double>(C);
    cg_ = arena.alloc<double>(C);
    cg2_ = arena.alloc<double>(C);
    cdphi_ = arena.alloc<double>(C);
    cdphi2_ = arena.alloc<double>(C);
    cstep_ = arena.alloc<double>(C);
    cjac_ = arena.alloc<double>(C * C);
    cidx_ = arena.alloc<int>(C);
    cpiv_ = arena.alloc<int>(C);
    clive_ = arena.alloc<int>(C);
    fz_M_ = arena.alloc<double>(C * C);
    fz_s_ = arena.alloc<double>(C);
    fz_q_ = arena.alloc<double>(C);
    fz_z_ = arena.alloc<double>(C);
    fz_reg_ = arena.alloc<double>(C);
    fb_best_ = arena.alloc<double>(C);
    fz_basic_ = arena.alloc<int>(C);
    fz_rigid_ = arena.alloc<int>(C);
    fb_eff_ = arena.alloc<double>(P);
    gport_ = arena.alloc<int>(P);
    scratch_ = arena.alloc<double>(mx * mx);
    iscratch_ = arena.alloc<int>(mx);
    // Host update service: member lists, staged changes, touched rows, Woodbury scratch, contact
    // row validity.
    hmem_ = arena.alloc<int>(S);
    hfirst_ = arena.alloc<int>(H + 1);
    pend_z_ = arena.alloc<double>(S);
    pend_kind_ = arena.alloc<std::uint8_t>(S);
    pend_list_ = arena.alloc<int>(S);
    row_dirty_ = arena.alloc<std::uint8_t>(H);
    wb_ = arena.alloc<double>(5 * H * H + 4 * H);
    wrow_ = arena.alloc<int>(H);
    cvalid_ = arena.alloc<std::uint8_t>(C);
    groups_ = arena.alloc<SubstepGroup<T>*>(static_cast<std::size_t>(cap.substep_groups));
    if (arena.failed()) {
      reset_uninitialized();
      return Status::out_of_memory;
    }
    cap_ = cap;  // initialized from here on
    initialized_ = true;
    return Status::ok;
  }

  /// init has succeeded (and no later init has failed).
  [[nodiscard]] bool initialized() const noexcept { return initialized_; }

  // ---------------------------------------------------------------- topology

  /// Add a plain or host bank. Returns its index, or -1 if full, null, or not
  /// initialized() (never initialized, or its init failed).
  int add_bank(ModalBank<T>* bank) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster (add_substep_group)
    if (n_banks_ >= cap_.banks || bank == nullptr || !bank->initialized()) return -1;
    banks_[static_cast<std::size_t>(n_banks_)] = bank;
    prepared_ = false;
    return n_banks_++;
  }

  /// Attach a Craig-Bampton string to (host_bank, host_port) with a finite weight w;
  /// host_bank -1 leaves its boundary fixed and ignores host_port. Returns the string
  /// index, or -1 if full, if the string is null or not initialized() (never initialized,
  /// or its init failed), or if an argument is out of range.
  int add_string(CBString<T>* s, int host_bank = -1, int host_port = 0, double weight = 1.0) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster (add_substep_group)
    if (n_strings_ >= cap_.strings || s == nullptr || !s->initialized()) return -1;
    if (host_bank < -1 || host_bank >= n_banks_ || !std::isfinite(weight)) return -1;
    if (host_bank >= 0 &&
        (host_port < 0 || host_port >= banks_[static_cast<std::size_t>(host_bank)]->ports()))
      return -1;
    strings_[static_cast<std::size_t>(n_strings_)] =
        StringSlot{s, host_bank, host_bank >= 0 ? host_port : 0, weight, -1};
    prepared_ = false;
    return n_strings_++;
  }

  /// Solver port on a bank port. Returns its id, or -1.
  int bank_port(int bank, int port) noexcept { return add_port(0, bank, port); }
  /// Solver port on a string's interior port. Returns its id, or -1.
  int string_port(int string, int interior_port) noexcept { return add_port(1, string, interior_port); }

  int add_rigid(std::span<const Term> terms) noexcept {
    return add_junction(JunctionKind::rigid, terms, 0.0, 0.0);
  }
  /// Spring-damper junction: finite stiffness >= 0 and damping >= 0, not both zero.
  /// Returns its index, or -1.
  int add_spring_damper(std::span<const Term> terms, double stiffness_n_m, double damping_kg_s) noexcept {
    if (!spring_damper_ok(stiffness_n_m, damping_kg_s)) return -1;
    return add_junction(JunctionKind::spring_damper, terms, stiffness_n_m, damping_kg_s);
  }

  /// Hunt-Crossley contact on a constraint row (relative flow = compression rate). Returns
  /// its index, or -1 for any failure: a full table, a bad term, or a law that is not
  /// valid(). Callers that must tell a bad law from a full table check law.valid() first.
  int add_contact(std::span<const Term> terms, const ContactLaw& law) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster (add_substep_group)
    if (n_contacts_ >= cap_.contacts || !law.valid()) return -1;
    const int first = push_terms(terms);
    if (first < 0) return -1;
    contacts_[static_cast<std::size_t>(n_contacts_)] =
        ContactSlot{law, first, static_cast<int>(terms.size()), 0.0, 0.0, 0.0, ContactState{}};
    prepared_ = false;
    return n_contacts_++;
  }

  /// Register a sub-stepped component (ADR-0002 6.2-6.6; ADR-0001 section 1, "Sub-stepped
  /// components"; substep.hpp): g's fast cluster advances in K sub-steps per step of this cluster,
  /// whose host rows see each of its strings (add_substep_string) through the hybrid relation
  /// Z^(K), R0^(K). The fast cluster must run at K times this cluster's rate and hold only the
  /// group's rigid bodies (at most SubstepGroup::kMaxBanks one-mode banks with zero stiffness and
  /// damping: a hammer), its strings, unattached (a damper on one, a dashpot port, is stepped
  /// exactly: substep.hpp), and its contacts (at most kMaxContacts); no junctions; each part once,
  /// and none that this cluster steps otherwise (its own banks and strings, another group's
  /// fast parts). prepare()
  /// checks that and prepares the fast cluster, whose strings then take the per-bank path (no
  /// string runs: their dashpot terms, their admittance entries and their reactions read the
  /// group's committed records, which take a string's dashpot at its commits). A string's damper
  /// changes through this cluster's host update service, as any string's: stage_string_update,
  /// whose commit hook sets the fast string's c (a DamperDriver's), and the commit takes it; a
  /// hook that changes the string's other constants (a retune: its modes, weights, psi, M_bb or
  /// K_bb, the string re-prepared as every hook leaves it) is taken too, the group's tables of the
  /// string rebuilt at the commit exactly as prepare() builds them (stage_string_update).
  /// From this cluster's prepare() (once it has prepared the fast cluster) until this cluster's
  /// init(), the fast cluster and the group are this cluster's: this cluster's prepare() prepares
  /// the fast cluster, its step steps it, and its host update service commits the fast strings (by
  /// this cluster's string index). Every configuration call on the fast cluster refuses, changing
  /// nothing: its init() and prepare() (invalid_argument), set_string_runs and set_spring_damper
  /// (invalid_argument), add_bank, add_string, the port, junction and contact calls and the
  /// sub-stepping calls (-1), and its update service (set_string_impedance, stage_string_update,
  /// update_string_impedances: invalid_argument); so does the group's init(). Run there, they would
  /// leave the fast cluster unprepared or re-carved while this cluster keeps stepping the group, or
  /// point a fast string's step back at the string's own dashpot record (prepare() its G row and
  /// boundary as well), which the group's tables, idle map and audit do not follow. Its control-rate
  /// calls that leave it prepared take effect (set_contact_law, set_contact_compression,
  /// set_sample_time, refresh_hosts, refresh_contact_blocks, the testing aids' limits), and so do
  /// its known efforts (external_bank_effort, external_string_effort: every sub-step of the next
  /// host step, as an effort given here for the group's string). This cluster's init() releases
  /// the fast cluster (and the group): reconfigure them then, and prepare() the cluster that
  /// holds them. A group that another cluster holds is refused here and by add_substep_string (-1,
  /// changing nothing: that cluster keeps stepping it), and its fast cluster by this cluster's
  /// prepare() (invalid_argument), for a group this cluster added before the other took it; this
  /// cluster's sync_boundaries() leaves alone the strings it attached to such a group (and to any
  /// group it does not hold), whose records are the holder's, and so does energy(). A group already
  /// this cluster's (added since its init(), held or not) is refused here too (-1, changing
  /// nothing): its string list is the one this cluster built. This
  /// cluster's init() releases only the groups it holds: a group its failed prepare() gave back (the
  /// fast cluster's own prepare() refused), which another cluster then took, stays that cluster's.
  /// A group no cluster holds takes another cluster's add_substep_group (which empties its string
  /// list) and add_substep_string, and its own init() (which may fail: the group is then not
  /// initialized), so a cluster that attached its strings before may hold a list that is no longer
  /// the group's. prepare() checks every group before it changes anything, and refuses
  /// (invalid_argument; not_ready for a fast bank or string that is not initialized) with every
  /// group and fast cluster as they were (and this cluster unprepared, as any refused prepare()
  /// leaves it): a group not initialized; a group on a fast cluster another group of this cluster
  /// uses; and this cluster's strings of a group that are not exactly the group's list, one slot per
  /// group string, each the entry its own add_substep_string made (SubstepString::by: a list another
  /// cluster rebuilt since, in any order, or the group's init() did; then init() this cluster, or
  /// add the group to another, and attach the strings again). Past the checks, the fast cluster's own
  /// prepare() may still refuse (its status returned; the group given back to the client, the fast
  /// cluster unprepared with its string runs off), or a Z^(K) not positive and finite (unstable; the
  /// group held). A string's held state (its held flow and host-rate record) is the string's
  /// (substep.hpp): a string attached again takes its own, in any order, and the prepare() that
  /// takes the group steps on from it, as from a host-rate string's record. g,
  /// its fast cluster and their components must outlive this cluster's use of them: its steps,
  /// prepare() and its init(), which releases the groups it holds through the groups' own memory (a
  /// list there, SubstepGroup::next_held_), reading nothing of its previous arena.
  /// Returns the group's index, or -1 if full, null, not initialized, held by another cluster or
  /// already this cluster's.
  int add_substep_group(SubstepGroup<T>* g) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster
    if (n_groups_ >= cap_.substep_groups || g == nullptr || !g->initialized()) return -1;
    if (g->holder_ != nullptr && g->holder_ != this) return -1;  // another cluster's
    for (int i = 0; i < n_groups_; ++i)  // already this cluster's (a group it holds is one of them)
      if (groups_[static_cast<std::size_t>(i)] == g) return -1;
    groups_[static_cast<std::size_t>(n_groups_)] = g;
    g->n_str_ = 0;
    prepared_ = false;
    return n_groups_++;
  }
  /// Attach string `fast_string` of group `group`'s fast cluster to (host_bank, host_port) with a
  /// finite weight w, as add_string attaches a string: a sub-stepped string, whose boundary state
  /// lives at this cluster's rate and whose modes live in the fast cluster. Every string of the
  /// fast cluster must be attached once, host_bank >= 0. Its modes are held relative to its held
  /// flow (the fast string's own boundary record's v_b; substep.hpp): a state set on its bank
  /// directly is that state at the next step, with no sync_boundaries() (which carries the held
  /// flow with the host). The string's held state (held flow, predictor and host-rate record) is
  /// the string's (substep.hpp): attached again (after another cluster's or this cluster's
  /// add_substep_group emptied the list), it takes the entry the group had for it, whatever its
  /// place in the list was and whichever cluster attached it then, so that a host built again steps
  /// on from it; a string the group has not had since its init() starts at rest. The entry is this
  /// cluster's (SubstepString::by): only this cluster's prepare() takes a list holding it.
  /// Returns this cluster's string index of it, or -1 (full, a bad index or argument, the group not
  /// initialized (its init() failed since this cluster added it) or held by another cluster, the
  /// group holds kMaxStrings strings, the list holds the string already, under this index or
  /// another (a fast cluster that holds the string twice, or numbered its strings anew since), or the
  /// string is new to the group and every entry past the list's end is another string's the fast
  /// cluster holds: the list would need them all, more than kMaxStrings entries, so it can never be
  /// prepared), changing nothing.
  int add_substep_string(int group, int fast_string, int host_bank, int host_port,
                         double weight = 1.0) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster
    if (group < 0 || group >= n_groups_ || n_strings_ >= cap_.strings) return -1;
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(group)];
    if (!g.initialized()) return -1;                           // its init() failed since: no fast cluster
    if (g.holder_ != nullptr && g.holder_ != this) return -1;  // another cluster's
    Cluster<T>& f = *g.fast_;
    if (g.n_str_ >= SubstepGroup<T>::kMaxStrings || fast_string < 0 || fast_string >= f.n_strings_) return -1;
    if (host_bank < 0 || host_bank >= n_banks_ || !std::isfinite(weight)) return -1;
    if (host_port < 0 || host_port >= banks_[static_cast<std::size_t>(host_bank)]->ports()) return -1;
    CBString<T>* const s = f.strings_[static_cast<std::size_t>(fast_string)].s;
    for (int k = 0; k < g.n_str_; ++k)  // a fast index once, and a string once under any index
      if (g.str_[k].fast == fast_string || g.str_[k].key == s) return -1;
    // The string's own entry (its held state) at the list's end; none where it would cost the held
    // state of a string the fast cluster holds.
    SubstepString<T>* const e = substep_entry(g, s);
    if (e == nullptr) return -1;
    SubstepString<T>& st = *e;
    ++g.n_str_;
    st.by = this;
    st.key = s;
    st.fast = fast_string;
    st.outer = n_strings_;
    StringSlot ss{s, host_bank, host_port, weight, -1};
    ss.sub = group;
    ss.sub_str = g.n_str_ - 1;
    ss.sbd = &st.slow;
    strings_[static_cast<std::size_t>(n_strings_)] = ss;
    prepared_ = false;
    return n_strings_++;
  }

  /// Change a spring-damper's parameters (control rate). Call prepare() afterwards.
  /// invalid_argument, with nothing changed, if j is not a spring-damper or the parameters
  /// are ones add_spring_damper refuses.
  Status set_spring_damper(int j, double stiffness_n_m, double damping_kg_s) noexcept {
    if (owner_ != nullptr || j < 0 || j >= n_junctions_) return Status::invalid_argument;
    JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
    if (js.kind != JunctionKind::spring_damper || !spring_damper_ok(stiffness_n_m, damping_kg_s))
      return Status::invalid_argument;
    js.k = stiffness_n_m;
    js.c = damping_kg_s;
    prepared_ = false;
    return Status::ok;
  }
  /// Change a contact's law (control rate, no re-prepare needed). invalid_argument, with
  /// nothing changed, for a bad index or a law that is not valid().
  Status set_contact_law(int c, const ContactLaw& law) noexcept PM_NONBLOCKING {
    if (c < 0 || c >= n_contacts_ || !law.valid()) return Status::invalid_argument;
    contacts_[static_cast<std::size_t>(c)].law = law;
    return Status::ok;
  }
  /// Set a contact's compression state d_m [m] (for example to place a hammer at rest, or to
  /// throw it again). A moved contact starts a new contact: its force history (the warm
  /// start's extrapolation) is cleared, so its next closing step starts cold, as at onset.
  /// Ignores a bad index.
  void set_contact_compression(int c, double d_m) noexcept PM_NONBLOCKING {
    if (c < 0 || c >= n_contacts_) return;
    ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    cs.d = d_m;
    cs.F_prev = 0.0;
    cs.F_prev2 = 0.0;
    cs.state.compression = d_m;
  }

  /// Recompute every control-rate matrix: host inverses and member lists, junction
  /// factorization, contact Schur complement (the effective admittance is evaluated on demand,
  /// Yc), and drop staged host updates. Then put every string's boundary
  /// on its host port (sync_boundaries). Allocation-free. Until it succeeds, step() does
  /// nothing: a prepare() that fails leaves the cluster unprepared even if an earlier one
  /// succeeded. Returns Status::not_ready if the cluster is not initialized(), or if a
  /// bank or string is no longer initialized() (re-initialized after it was added, and
  /// that init failed). Re-initializing a component is a change the cluster does not see:
  /// call prepare() before the next step. On a sub-stepped group's fast cluster it returns
  /// Status::invalid_argument and changes nothing, prepared() included: the host cluster's
  /// prepare() prepares it (add_substep_group). A host cluster's prepare() first checks its
  /// sub-stepped groups, before it changes anything (substep_check): invalid_argument, with every
  /// group and fast cluster as they were (the cluster unprepared, as after every refusal), for a
  /// group not initialized, held by another cluster or on a fast cluster another host cluster holds
  /// or another of its groups uses, a fast cluster add_substep_group does not describe, or a string
  /// list of a group that is not exactly the group's, each entry made by this cluster's own attach
  /// (add_substep_group); not_ready for a fast bank or string not initialized().
  ///
  /// Sleep rule (ADR-0001 section 8): a bank may sleep only if it hosts no string and
  /// has no rigid-junction port; Craig-Bampton string banks never sleep. prepare()
  /// returns Status::invalid_argument if a bank outside the rule has sleep enabled, and
  /// locks sleep on every bank outside it (ModalBank::set_sleep then refuses).
  Status prepare() noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host prepares it
    prepared_ = false;
    if (!initialized_) return Status::not_ready;
    for (int b = 0; b < n_banks_; ++b)
      if (!banks_[static_cast<std::size_t>(b)]->initialized()) return Status::not_ready;
    for (int s = 0; s < n_strings_; ++s)
      if (!strings_[static_cast<std::size_t>(s)].s->initialized()) return Status::not_ready;
    if (Status st = substep_check(); st != Status::ok) return st;  // the groups, before anything changes
    if (Status st = build_sleep_locks(); st != Status::ok) return st;
    for (int b = 0; b < n_banks_; ++b) {
      ModalBank<T>* bank = banks_[static_cast<std::size_t>(b)];
      if (!bank->prepared()) bank->prepare();
    }
    for (int s = 0; s < n_strings_; ++s) {
      if (strings_[static_cast<std::size_t>(s)].sub >= 0) continue;  // its group's fast cluster prepares it
      if (Status st = strings_[static_cast<std::size_t>(s)].s->prepare(); st != Status::ok) return st;
    }
    for (int p = 0; p < n_ports_; ++p) {  // a dashpot's port is eliminated inside its string
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      if (ps.kind == 1 && strings_[static_cast<std::size_t>(ps.owner)].s->dashpot_port() == ps.port)
        return Status::invalid_argument;
    }
    clear_staged();  // every string's Z now comes from its own prepare()
    if (Status st = substep_prepare(); st != Status::ok) return st;  // the groups' tables and Z^(K)
    if (Status st = build_hosts(); st != Status::ok) return st;
    build_gross_ports();
    if (Status st = factor_junctions(); st != Status::ok) return st;
    build_contact_matrices();
    build_runs();
    sync_boundaries();
    prepared_ = true;
    return Status::ok;
  }

  // ---------------------------------------------------------------- host updates (ADR-0002 3.7)

  /// Updates (changed rows) a host block takes between full builds of its factor (ADR-0002 3.7:
  /// a full refresh every 64 updates); a change that would pass them refactors the block.
  static constexpr int kHostRefreshUpdates = 64;
  /// Smallest denominator 1 + dZ (M Y_H)_hh (or Woodbury pivot, the same number) an update
  /// takes; below it the block is refactored. It is >= 1 for an increase of Z, and >= Z'/Z for a
  /// decrease to Z' (since 0 <= (M Y_H)_hh <= 1/Z_h on a loaded row).
  static constexpr double kHostMinDenominator = 1e-3;

  /// The commit hook of stage_string_update (set_string_commit_hook): at the host update it runs
  /// for each string staged with stage_string_update, in string order, before the string's Z is
  /// read. It changes the string's constants (modes, boundary constants) and re-prepares it
  /// (CBString::prepare); it must not allocate, and must not call the cluster (which is
  /// mid-update: staging would refuse).
  using StringCommitFn = void (*)(void* ctx, int string) noexcept PM_NONBLOCKING;

  /// Stage a new port impedance Z_s = z_kg_s (finite, > 0) for string s: at the next host update
  /// (the next control tick, or apply_host_updates) it becomes the Z of the string's step
  /// relation (its boundary record) and enters its host row. The caller makes the string's other
  /// step constants match z at that same update (A3's dashpot changes Z_s with G and the
  /// interior Y; a lone Z_s change would act as a boundary mass T dZ, which T3 sees); the update
  /// takes the string's dashpot as it then is (string_dashpot_engaged), as every commit does. Z_s
  /// is no stored-energy constant: the change does no parametric work (audit parametric_work).
  /// Staging rules for one string before an update (ADR-0002 step A3 settled them): the request
  /// made last decides Z, and a staged hook is never dropped. A value staged again replaces the
  /// value; a value staged after stage_string_update keeps the hook, which runs first at the
  /// update, and then z replaces the Z the hook left; stage_string_update after a value drops
  /// the value (Z then comes from the string after its hook). not_ready unless prepared();
  /// invalid_argument, staging nothing, for a bad index or z, for a sub-stepped string
  /// (add_substep_string), whose Z is its group's Z^(K): stage_string_update or
  /// update_string_impedances commit it, and on a sub-stepped group's fast cluster, whose strings
  /// its host commits (add_substep_group). Real-time safe, O(1).
  Status set_string_impedance(int s, double z_kg_s) noexcept PM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host commits
    if (s < 0 || s >= n_strings_ || !(z_kg_s > 0.0) || !std::isfinite(z_kg_s) ||
        strings_[static_cast<std::size_t>(s)].sub >= 0)  // a sub-stepped string's Z is its group's
      return Status::invalid_argument;
    stage(s, kStagedValue);
    pend_z_[static_cast<std::size_t>(s)] = z_kg_s;
    return Status::ok;
  }

  /// Stage a change of string s's constants: at the next host update the commit hook runs for s
  /// (without a hook, nothing does), then its Z is read from the string. The stored-energy change
  /// the hook makes is the update's parametric work (0 for a loss-only change such as a damper's;
  /// tension moves it). Staged again before the update, the hook still runs once; staged after
  /// set_string_impedance, it drops that value (set_string_impedance's staging rules). A
  /// sub-stepped string (add_substep_string) takes it too: its commit takes the dashpot into the
  /// fast cluster's step and recomputes the group's c-dependent tables and Z^(K), which enters its
  /// host row as any string's Z does (substep.hpp). A hook that changes more than c (a retune:
  /// the fast string's modes or weights, its psi, M_bb or K_bb; the string re-prepared, as every
  /// hook leaves it) is found at the commit, against the constants the group's tables of the
  /// string were built from, and those tables are rebuilt from the new constants exactly as
  /// prepare() builds them (the K-step maps, the idle functional, x_r, the dashpot's tables, the
  /// predicate's constants; O(N K) once), so the step runs the retuned string as a prepare() after
  /// the hook would; a value commit (update_string_impedances) of a string retuned outside the hook
  /// does the same. The commit fails instead, as a failed update does (the cluster unprepared until
  /// prepare()), for a string whose bank is left unprepared or re-initialized (other mode or port
  /// counts: unstable), or whose new constants prepare() would refuse. A dashpot port moved outside
  /// prepare() stays lifted until prepare() (substep_dash_commit). not_ready unless prepared();
  /// invalid_argument, staging nothing, for a bad index and on a sub-stepped group's fast cluster,
  /// whose strings its host commits (add_substep_group). Real-time safe, O(1).
  Status stage_string_update(int s) noexcept PM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host commits
    if (s < 0 || s >= n_strings_) return Status::invalid_argument;
    stage(s, kStagedHook);
    return Status::ok;
  }

  /// The commit hook of stage_string_update and its context (nullptr: none). Not reset by init.
  /// One per cluster: a call replaces the hook, and the commits of the client that installed the
  /// one before stop running, unnoticed (a DamperDriver's attach() installs its own and relies on
  /// keeping it). Two clients need a dispatcher.
  void set_string_commit_hook(StringCommitFn fn, void* ctx) noexcept {
    commit_fn_ = fn;
    commit_ctx_ = ctx;
  }

  /// Strings staged and not yet committed.
  [[nodiscard]] int staged_strings() const noexcept { return n_pend_; }

  /// The host update service (ADR-0002 3.7), at once: every staged string is committed in string
  /// order (the hook, then its Z into its boundary record); each touched host row recomputes Z_H
  /// from its member list in string order; each host block with changed rows updates M Y_H by
  /// host_update_method's path (k Sherman-Morrison updates, one Woodbury update or a refactor),
  /// refactoring instead when the block would pass kHostRefreshUpdates updates or a denominator
  /// falls below kHostMinDenominator (and building every block when a row changes class or a host
  /// bank's table changed, as refresh_hosts does); M = I - (M Y_H) Z_H follows. Then, once: a
  /// junction on a changed block (one with a committed string: its G and interior Y0 may have
  /// changed with or without its Z, and they enter its entries with every port of the block) or
  /// on a committed string refactors the junctions and rebuilds the contacts' W and K
  /// (O(contacts x junctions)); the contacts whose Schur entries changed refresh their diagonal,
  /// and the active ones (in contact, or with a force at the last step) their row; every other
  /// entry is evaluated on demand until its contact can close (contact_b). Nothing O(ports^2) or
  /// O(contacts^2) runs (refresh_solver_blocks). Each commit also takes the string's dashpot into
  /// the step as the string now has it (string_dashpot_engaged), a value's as well as a hook's. A
  /// string the update does not commit keeps its dashpot view, though a host row the update
  /// recomputes reads every member's current Z and a refactor every string's current G and Y
  /// (StringSlot::dash_port; a group's fast cluster reads its committed records' instead).
  /// step() calls it at each control tick with strings staged; call it yourself for a change at
  /// an event sample (B5: the note-on lift). With Audit, the commit's stored-energy change is
  /// measured (last_host_update().parametric_work). Returns ok (also with nothing staged);
  /// not_ready unless prepared(), keeping the staged strings; unstable for a hook that leaves a
  /// string's Z not finite and positive, or for a refused refactor; the status of a failed
  /// junction factor. A failure leaves the cluster unprepared, as a failed prepare() does.
  /// Allocation-free.
  template <bool Audit = false>
  Status apply_host_updates() noexcept PM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (n_pend_ == 0) return Status::ok;
    HostUpdateReport rep;
    rep.sample = sample_time_;
    prepared_ = false;  // until the update completes
    if (Status st = commit_staged<Audit>(rep); st != Status::ok) {
      last_host_update_ = rep;
      return st;
    }
    bool rebuild_all = false;
    if (Status st = update_host_blocks(rep, rebuild_all); st != Status::ok) {
      clear_committed();
      last_host_update_ = rep;
      return st;
    }
    Status st = refresh_solver_blocks(rep, rebuild_all);
    clear_committed();
    last_host_update_ = rep;
    if (st != Status::ok) return st;
    prepared_ = true;
    return Status::ok;
  }

  /// Control rate (compatible form): the listed strings were re-prepared (CBString::prepare)
  /// after a change of their constants; stage each one's current Z (set_string_impedance) and
  /// apply every staged change now (apply_host_updates). A listed string with a hook pending
  /// (stage_string_update) is staged as a hook again instead: its hook runs first at the update
  /// and its Z is then read from the string, so Z stays the one its hook's constants give (a
  /// value staged here would be its Z from before the hook, beside the G and Y the hook set: a
  /// boundary mass that T3 sees). Either way the string's own Z decides, and a value staged for
  /// it earlier is dropped. A sub-stepped string (add_substep_string) without a hook pending is
  /// committed as a value would be, its hook not run: the commit takes its dashpot as it then is
  /// and its Z^(K) from the group's tables (stage_string_update; set_string_impedance refuses
  /// it). Returns not_ready unless prepared(), invalid_argument (changing nothing) for an index
  /// out of range and on a sub-stepped group's fast cluster, whose strings its host commits
  /// (add_substep_group), otherwise as apply_host_updates.
  Status update_string_impedances(std::span<const int> strings) noexcept PM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host commits
    for (const int s : strings)
      if (s < 0 || s >= n_strings_) return Status::invalid_argument;
    for (const int s : strings) {
      if (has(pend_kind_[static_cast<std::size_t>(s)], kStagedHook)) {
        stage(s, kStagedHook);  // the hook's own Z, after it runs (drops a value staged after it)
        continue;
      }
      if (strings_[static_cast<std::size_t>(s)].sub >= 0) {  // its Z is Z^(K): committed without a value
        stage(s, kStagedValue);
        continue;
      }
      if (Status st = set_string_impedance(s, strings_[static_cast<std::size_t>(s)].s->Z()); st != Status::ok)
        return st;
    }
    return apply_host_updates();
  }

  /// Control rate: rebuild every host block from scratch (ADR-0002 3.7's full refresh): Z_H
  /// from the strings' current Z, Y_H from the host banks' current Y0 (a host bank whose modes
  /// or weights changed is prepared first, as prepare() does), M Y_H by the block factor; then
  /// the junction factor and the contact matrices. Strings are not re-prepared, no boundary
  /// moves, and staged strings stay staged. No string is committed, so no dashpot view changes
  /// (StringSlot::dash_port): the strings' current Z, G and Y enter the blocks, but a dashpot
  /// engaged or lifted outside the commit hook still waits for the string's own commit
  /// (update_string_impedances) or prepare(). The service does this itself after a host bank's
  /// table changed. Returns not_ready unless prepared(); a failure leaves the cluster
  /// unprepared. Allocation-free.
  Status refresh_hosts() noexcept {
    if (!prepared_) return Status::not_ready;
    prepared_ = false;
    for (int h = 0; h < n_hosts_; ++h) {
      ModalBank<T>* bank = banks_[static_cast<std::size_t>(hosts_[static_cast<std::size_t>(h)].bank)];
      if (!bank->prepared()) bank->prepare();
    }
    if (Status st = build_hosts(); st != Status::ok) return st;
    if (Status st = factor_junctions(); st != Status::ok) return st;
    build_contact_matrices();
    prepared_ = true;
    return Status::ok;
  }

  /// Testing aid: refactor a host block after `updates` updates instead of kHostRefreshUpdates
  /// (a value <= 0 restores it), to measure the drift of long update runs.
  void set_host_refresh_updates(int updates) noexcept {
    host_refresh_ = updates > 0 ? updates : kHostRefreshUpdates;
  }
  /// Testing aid: store every contact block from the current M Y_H, as prepare() does (the eager
  /// refresh the service's incremental one is compared with). Requires prepared().
  void refresh_contact_blocks() noexcept {
    if (prepared_) build_contact_matrices();
  }
  /// Testing aid: force the path of every host update (automatic: the cost model's choice).
  /// A path's own refresh rules still apply (64 updates, small denominators, class changes).
  void set_host_update_method(HostUpdateMethod m) noexcept { forced_method_ = m; }
  /// What the last host update did.
  [[nodiscard]] const HostUpdateReport& last_host_update() const noexcept { return last_host_update_; }
  /// Absolute sample index of the next step: steps since init(), or since set_sample_time.
  /// Control ticks fall where it is a multiple of kControlPeriod.
  [[nodiscard]] std::int64_t sample_time() const noexcept { return sample_time_; }
  /// Align the cluster's sample counter with an engine's absolute count (its next step's
  /// index), so that host updates land on the engine's control ticks.
  void set_sample_time(std::int64_t t) noexcept { sample_time_ = t; }

  /// Testing aid: with false, the next prepare() forms no string run, so every string takes
  /// the per-bank path, also one whose storage is a StringLayout's (default true). Both paths
  /// are bit-identical up to the sign of a zero sum (string_layout.hpp, "Zero signs"); tests
  /// compare them.
  /// Takes effect at the next prepare(), so the cluster is unprepared until then. On a group's
  /// fast cluster (add_substep_group: it forms no string run) invalid_argument, changing nothing.
  Status set_string_runs(bool enabled) noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;
    runs_enabled_ = enabled;
    prepared_ = false;
    return Status::ok;
  }
  /// String runs formed by the last prepare(), and the run of string s (-1: the per-bank path).
  [[nodiscard]] int string_runs() const noexcept { return n_runs_; }
  [[nodiscard]] int string_run(int s) const noexcept { return strings_[static_cast<std::size_t>(s)].run; }
  /// Whether the step runs string s's dashpot (its free terms, its effort and its audit alike):
  /// its engagement as of the last prepare() or host update that committed the string (through
  /// its hook or as a value). A change of c made outside the commit hook (CBString::set_dashpot)
  /// shows here at the string's next commit, update_string_impedances' included. For a
  /// sub-stepped string, its group's view (SubstepGroup::dashpot_engaged), which its fast
  /// cluster's follows.
  [[nodiscard]] bool string_dashpot_engaged(int s) const noexcept {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (ss.sub >= 0) return groups_[static_cast<std::size_t>(ss.sub)]->str_[ss.sub_str].engaged;
    return ss.dash_port >= 0;
  }

  /// Put every string's boundary on its host port: v_b = w f_h and u_b = w x_h, the host
  /// port's velocity and displacement times the attachment weight (ADR-0001 3.4 needs
  /// v_b = w f_h at all times; each step keeps it, this establishes it). An unattached
  /// string gets a fixed boundary at rest. prepare() calls it. Call it yourself after
  /// changing a host bank's state directly (ModalBank::set_state or clear on a host):
  /// otherwise the next step snaps each boundary onto the host's motion, and the energy
  /// of that snap appears in no audit. A sub-stepped string's host-rate record (add_substep_string)
  /// is put on its host the same way, and its fast side's held flow moves by the change of the
  /// record's v_b (substep_carry), so that its modes are carried with the boundary as a host-rate
  /// string's are (v_n + c_n vhat, their velocity, moves by c_n dv_b: at K = 1 the host-rate
  /// string's sync) and a call with nothing changed changes nothing. Only a group this cluster holds
  /// (from its prepare() until its init(): add_substep_group) is moved so: a group another cluster
  /// holds, or one no cluster holds (whose string list another cluster or the group's init() may
  /// have rebuilt since this cluster attached its strings), is left alone, and the prepare() that
  /// takes a group puts its strings' records on the host. A state set directly on a fast string's
  /// bank (relative to the string's held flow, its own boundary record's v_b) needs no call: the
  /// next step takes it (substep_begin). Real-time safe, O(host modes) per string.
  void sync_boundaries() noexcept PM_NONBLOCKING {
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.sub >= 0) {  // its host-rate record; the group's fast side follows its change
        SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(ss.sub)];
        if (g.holder_ != this) continue;  // not this cluster's group (now): its records are not ours
        const ModalBank<T>& host = *banks_[static_cast<std::size_t>(ss.host)];
        const double vb = ss.w * host.flow_end(ss.host_port);
        substep_carry(g, ss.sub_str, vb - ss.sbd->v_b);
        ss.sbd->u_b = ss.w * host.port_displacement(ss.host_port);
        ss.sbd->v_b = ss.sbd->v_b_now = vb;
      } else if (ss.host >= 0) {
        const ModalBank<T>& host = *banks_[static_cast<std::size_t>(ss.host)];
        ss.s->set_boundary_state(ss.w * host.port_displacement(ss.host_port),
                                 ss.w * host.flow_end(ss.host_port));
      } else {
        ss.s->set_boundary_state(0.0, 0.0);
      }
    }
  }

  // ---------------------------------------------------------------- per sample

  /// Known effort for the next step on a bank port (summed if called twice). On a sub-stepped
  /// group's fast cluster (its rigid bodies: add_substep_group) it acts in every sub-step of the
  /// host's next step, as external_string_effort's does.
  void external_bank_effort(int bank, int port, double e) noexcept PM_NONBLOCKING {
    bank_ext_[static_cast<std::size_t>(bank) * kMaxBankPorts + static_cast<std::size_t>(port)] += e;
  }
  /// Known effort for the next step on a string's interior port (summed if called twice). A
  /// sub-stepped string (add_substep_string's index here, or the string's own on its group's fast
  /// cluster) takes it in every sub-step of this cluster's next step (its host's, on a fast
  /// cluster), as a host-rate string takes it over its step: its group runs its fast side that
  /// step (the idle map takes no effort), the slow equation's sum_i psi_i <e_i> holds it, and the
  /// audit books its work (ext_work).
  void external_string_effort(int string, int port, double e) noexcept PM_NONBLOCKING {
    str_ext_[static_cast<std::size_t>(string) * kMaxBankPorts + static_cast<std::size_t>(port)] += e;
    string_ext_pending_ = true;
  }

  /// One sample. Does nothing (with Audit, leaves an all-zero audit) unless prepare()
  /// has succeeded since the last configuration change. A step whose sample_time() is a
  /// multiple of kControlPeriod first applies the staged host updates (apply_host_updates; with
  /// Audit, the audit books their parametric work); if that fails, the cluster is unprepared and
  /// the step does nothing. Every step advances sample_time().
  template <bool Audit = false>
  void step() noexcept PM_NONBLOCKING {
    if (prepared_ && n_pend_ > 0 && sample_time_ % kControlPeriod == 0) {
      (void)apply_host_updates<Audit>();  // reports this step's sample_time()
      if constexpr (Audit) audit_.parametric_work = last_host_update_.parametric_work;
    } else if constexpr (Audit) {
      audit_.parametric_work = 0.0;
    }
    ++sample_time_;
    if (!prepared_) {
      if constexpr (Audit) audit_ = ClusterAudit{};
      return;
    }
    if (n_groups_ > 0)
      substep_begin<Audit>();  // the groups' relations (and first runs) into their slow records
    free_phase<Audit>();
    host_free_phase();
    const std::uint64_t failures0 = newton_failures_;
    solve_phase();
    if (n_groups_ > 0)
      substep_passes<Audit>(failures0);  // passes while a group's contact is live or can close
    apply_phase<Audit>();
    if (n_groups_ > 0) substep_commit<Audit>(failures0);  // idle maps or superposition onto the solved flow
    if (++tick_ >= kControlPeriod) {
      tick_ = 0;
      // Sleep decisions. A bank that falls asleep zeroes its state and reports its whole
      // energy; under prepare()'s sleep rule that is everything sleep removes from the
      // cluster, so the audit stays exact. String banks are locked and never sleep.
      double discarded = 0.0;
      for (int b = 0; b < n_banks_; ++b) discarded += banks_[static_cast<std::size_t>(b)]->control_tick();
      for (int s = 0; s < n_strings_; ++s)
        if (strings_[static_cast<std::size_t>(s)].sub < 0)  // a group's banks never sleep
          discarded += strings_[static_cast<std::size_t>(s)].s->bank().control_tick();
      if constexpr (Audit) audit_.dissipated += discarded;
    }
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] bool prepared() const noexcept { return prepared_; }
  [[nodiscard]] double fs() const noexcept { return fs_; }
  [[nodiscard]] const ClusterAudit& last_audit() const noexcept { return audit_; }
  [[nodiscard]] int contacts() const noexcept { return n_contacts_; }
  [[nodiscard]] const ContactState& contact_state(int c) const noexcept {
    return contacts_[static_cast<std::size_t>(c)].state;
  }
  [[nodiscard]] const ContactLaw& contact_law(int c) const noexcept {
    return contacts_[static_cast<std::size_t>(c)].law;
  }
  [[nodiscard]] std::uint64_t newton_failures() const noexcept { return newton_failures_; }
  /// Sub-stepped components (add_substep_group): their count and each group, for telemetry.
  [[nodiscard]] int substep_groups() const noexcept { return n_groups_; }
  /// Whether this cluster is a sub-stepped group's fast cluster that its host holds (from the
  /// host's prepare() until the host's init(): add_substep_group), so that its configuration calls
  /// refuse.
  [[nodiscard]] bool owned_by_host() const noexcept { return owner_ != nullptr; }
  [[nodiscard]] const SubstepGroup<T>& substep_group(int g) const noexcept {
    return *groups_[static_cast<std::size_t>(g)];
  }
  /// Host solves the last step took (1 without passes; ADR-0002 6.5) and the most of any step: at
  /// most P_max (6.10), one more only if a contact is first found closable at the last solve.
  [[nodiscard]] int substep_last_solves() const noexcept { return last_solves_; }
  [[nodiscard]] int substep_max_solves() const noexcept { return max_solves_; }
  /// String s is a sub-stepped string (add_substep_string).
  [[nodiscard]] bool substepped(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)].sub >= 0;
  }
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept { return newton_iterations_; }
  /// Contact-law evaluations (force, elastic or potential) the contact solve has made since
  /// init, a diagnostic of its worst case per sample (ADR-0001 5.4): at most 29 in a step with
  /// one contact, and 139 C + 16 R + 448 with C >= 2 contacts, R of them held by rigid junctions.
  [[nodiscard]] std::uint64_t contact_law_evaluations() const noexcept { return law_evaluations_; }
  /// Steps whose multi-contact solve failed (each also counts in newton_failures), by the
  /// fallback force they took (ADR-0001 5.4): the Gauss-Seidel sweeps' forces, the freeze
  /// force, the glue force, all passive within the fallback's check; and, if no candidate
  /// passed the check, the one whose worst contact did the least negative work
  /// (unverified). A failed step with one live contact takes its passive scalar bracket end
  /// and counts in none of these.
  [[nodiscard]] std::uint64_t contact_fallback_sweeps() const noexcept { return contact_sweeps_; }
  [[nodiscard]] std::uint64_t contact_freezes() const noexcept { return contact_freezes_; }
  [[nodiscard]] std::uint64_t contact_glues() const noexcept { return contact_glues_; }
  [[nodiscard]] std::uint64_t contact_unverified() const noexcept { return contact_unverified_; }
  /// Testing aid: cap the freeze's principal pivots at `pivots` instead of 2 n^2 + 8 over its
  /// n free contacts (a negative value restores that). With 0, every freeze that needs a
  /// pivot fails and the glue follows.
  void set_freeze_pivot_limit(int pivots) noexcept { freeze_pivot_limit_ = pivots; }
  /// Testing aid: cap every scalar contact solve, and each stage of its retry, at
  /// `iterations` iterations (a value <= 0 restores kScalarIterations and
  /// kRetryIterations). A small cap makes single-contact steps miss and take the passive
  /// bracket end, which with the retries only rare physical scenes reach (milligram bodies
  /// bouncing on walls of meganewtons at 1 mm).
  void set_scalar_iteration_limit(int iterations) noexcept { scalar_iteration_limit_ = iterations; }
  [[nodiscard]] double junction_force(int j) const noexcept { return lambda_[static_cast<std::size_t>(j)]; }
  [[nodiscard]] double junction_extension(int j) const noexcept {
    return junctions_[static_cast<std::size_t>(j)].x;
  }
  /// Solver-port flow at the end of the last step.
  [[nodiscard]] double port_flow(int p) const noexcept { return f_end_[static_cast<std::size_t>(p)]; }
  /// Effective instantaneous admittance between two solver ports (after string elimination),
  /// evaluated from M Y_H on demand (Yc). On a sub-stepped group's fast cluster a string's dashpot
  /// enters it as the group's committed record holds it (string_y).
  [[nodiscard]] double effective_admittance(int p, int q) const noexcept { return Yc(p, q); }
  /// Force the host exerted on string s's boundary during the last step (R-bar, step
  /// mean); the string pushed back with -R-bar, so the host port received -w R-bar. For
  /// an unattached string it is the force from the fixed support.
  [[nodiscard]] double string_reaction(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)].reaction;
  }

  /// Testing aid: the host elimination (ADR-0001 3.4, ADR-0002 4.5) in the host-port index
  /// space, 0 .. host_ports() - 1, where each host bank's rows are a block of consecutive
  /// indices: first the rows that carry strings (host_Z > 0), then those with Z = 0, each in
  /// bank-port order (host_bank_port). host_MY(a, b) is M Y_H, host_Y(a, b) Y_H and host_Z(a)
  /// Z_H from the last prepare() or host update (zero across hosts); host_M(a, b) is
  /// M = (I + Y_H Z_H)^-1 = I - (M Y_H) Z_H, which the cluster never stores; host_row(a) the
  /// last step's vectors at index a. Tests pin the elimination's arithmetic with them
  /// (column_update).
  struct HostRow {
    double rhs = 0.0;     ///< f_free - f at the host port
    double r0h = 0.0;     ///< R0H: the free reactions w R0 of the strings on it, summed
    double ge = 0.0;      ///< solver-port efforts on it (junction, or w G e through a string)
    double delta0 = 0.0;  ///< (M rhs - MY R0H) at this index
    double delta = 0.0;   ///< (delta0 + MY ge) at this index
  };
  [[nodiscard]] int host_ports() const noexcept { return n_hport_; }
  [[nodiscard]] double host_M(int a, int b) const noexcept {
    return fmadd(-MY_[hh(a, b)], ZH_[static_cast<std::size_t>(b)], a == b ? 1.0 : 0.0);
  }
  [[nodiscard]] double host_MY(int a, int b) const noexcept { return MY_[hh(a, b)]; }
  [[nodiscard]] double host_Y(int a, int b) const noexcept { return YH_[hh(a, b)]; }
  [[nodiscard]] double host_Z(int a) const noexcept { return ZH_[static_cast<std::size_t>(a)]; }
  [[nodiscard]] int host_bank_port(int a) const noexcept {
    return host_port_list_[static_cast<std::size_t>(a)];
  }
  /// Host row of string s (-1: unattached), after prepare().
  [[nodiscard]] int string_host_row(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)].hidx;
  }
  /// Smallest pivot of the loaded blocks' Cholesky factors S = L L^T at their last full build
  /// (prepare(), refresh_hosts(), or a refactor by the host update service); 1 with no loaded
  /// rows. S >= I, so it is >= 1 up to rounding (ADR-0002 4.5). A build the pivot check refused
  /// reports the smallest pivot it reached (below 1); 0 before the first build and after one
  /// that failed otherwise (no factor).
  [[nodiscard]] double host_min_pivot() const noexcept { return host_min_pivot_; }
  /// Incremental host updates (changed rows) since each block's last full build, summed over
  /// the host blocks.
  [[nodiscard]] int host_updates() const noexcept {
    int n = 0;
    for (int h = 0; h < n_hosts_; ++h) n += hosts_[static_cast<std::size_t>(h)].updates;
    return n;
  }
  /// The strings on host row a, in string order (its member list, built by prepare()).
  [[nodiscard]] std::span<const int> host_row_members(int a) const noexcept {
    const auto f = static_cast<std::size_t>(hfirst_[static_cast<std::size_t>(a)]);
    const auto l = static_cast<std::size_t>(hfirst_[static_cast<std::size_t>(a) + 1]);
    return std::span<const int>(hmem_.data() + f, l - f);
  }
  /// Whether contact c's Schur row is stored up to date (testing aid; contact_b evaluates a
  /// stale entry on demand).
  [[nodiscard]] bool contact_row_fresh(int c) const noexcept {
    return (cvalid_[static_cast<std::size_t>(c)] & kRowValid) != 0;
  }
  [[nodiscard]] HostRow host_row(int a) const noexcept {
    const auto i = static_cast<std::size_t>(a);
    return {rhs_h_[i], R0H_[i], ge_[i], delta0_[i], delta_[i]};
  }

#if !defined(PM_EMBEDDED)
  /// Human-readable topology (debugging only; allocates).
  [[nodiscard]] std::string describe() const {
    std::string out;
    for (int s = 0; s < n_strings_; ++s) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      out += "string" + std::to_string(s) + "->host" + std::to_string(ss.host) + ":" +
             std::to_string(ss.host_port) + " w=" + std::to_string(ss.w) + "; ";
    }
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      out += "port" + std::to_string(p) + "=" + (ps.kind == 0 ? "bank" : "string") +
             std::to_string(ps.owner) + "." + std::to_string(ps.port) + (ps.hidx >= 0 ? "(host)" : "") + "; ";
    }
    for (int j = 0; j < n_junctions_; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      out += std::string(js.kind == JunctionKind::rigid ? "rigid" : "spring") + "[";
      for (int t = 0; t < js.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(js.first + t)];
        out += std::to_string(tm.coeff) + "*p" + std::to_string(tm.port) + " ";
      }
      out += "k=" + std::to_string(js.k) + " c=" + std::to_string(js.c) + "]; ";
    }
    return out;
  }
#endif

  /// Total stored energy: banks, strings (with boundary terms), springs, contacts, and the
  /// sub-stepped groups this cluster holds (add_substep_group: all of them once it is prepared).
  [[nodiscard]] double energy() const noexcept {
    double e = 0.0;
    for (int b = 0; b < n_banks_; ++b) e += banks_[static_cast<std::size_t>(b)]->energy();
    for (int s = 0; s < n_strings_; ++s)
      if (strings_[static_cast<std::size_t>(s)].sub < 0)
        e += strings_[static_cast<std::size_t>(s)].s->energy();
    for (int g = 0; g < n_groups_; ++g) {  // the groups it holds: another's records are not this cluster's
      const SubstepGroup<T>& sg = *groups_[static_cast<std::size_t>(g)];
      if (sg.holder_ == this) e += substep_energy(sg);
    }
    for (int j = 0; j < n_junctions_; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      if (js.kind == JunctionKind::spring_damper) e = fmadd(0.5 * js.k * js.x, js.x, e);
    }
    for (int c = 0; c < n_contacts_; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      e += cs.law.potential(cs.d);
    }
    return e;
  }

 private:
  friend struct ClusterTestAccess;

  // A sum of arena byte counts that stops (ok false) once a count, a product of counts, a
  // byte count or the sum would pass max.
  struct ByteSum {
    std::size_t limit = 0;
    std::size_t total = 0;
    bool ok = true;
    // `times` blocks of a * b objects of U, each rounded up to the arena's alignment.
    template <class U>
    constexpr void add(std::size_t a, std::size_t b = 1, std::size_t times = 1) noexcept {
      if (!ok || (b != 0 && a > limit / b) || a * b > (limit - (Arena::kAlign - 1)) / sizeof(U)) {
        ok = false;
        return;
      }
      const std::size_t block = Arena::bytes_for<U>(a * b);
      if (block != 0 && times > (limit - total) / block) {
        ok = false;
        return;
      }
      total += times * block;
    }
  };

  // Everything init carves for capacity c, in its order, counted against size_max.
  static constexpr ByteSum storage_bytes(const Capacity& c, std::size_t size_max) noexcept {
    ByteSum s{size_max, 0, size_max >= Arena::kAlign};
    if (c.banks < 0 || c.strings < 0 || c.ports < 0 || c.junctions < 0 || c.contacts < 0 || c.terms < 0 ||
        c.host_ports < 0 || c.substep_groups < 0 || c.banks > kMaxOwners || c.strings > kMaxOwners) {
      s.ok = false;
      return s;
    }
    const auto P = static_cast<std::size_t>(c.ports);
    const auto J = static_cast<std::size_t>(c.junctions);
    const auto C = static_cast<std::size_t>(c.contacts);
    const auto H = static_cast<std::size_t>(c.host_ports);
    const auto B = static_cast<std::size_t>(c.banks);
    const auto S = static_cast<std::size_t>(c.strings);
    const auto mx = max4(P, J, C, H);
    const auto bp = static_cast<std::size_t>(kMaxBankPorts);
    s.template add<ModalBank<T>*>(B);
    s.template add<StringSlot>(S);
    s.template add<DashSlot>(S);
    s.template add<RunSlot>(S);  // at most one run per string
    s.template add<PortSlot>(P);
    s.template add<JunctionSlot>(J);
    s.template add<ContactSlot>(C);
    s.template add<Term>(static_cast<std::size_t>(c.terms));
    s.template add<HostSlot>(B);
    s.template add<int>(H);
    s.template add<double>(B, bp, 2);  // bank ext, bank efforts
    s.template add<double>(S, bp, 2);  // string ext, string efforts
    s.template add<double>(J, J);      // A (factored)
    s.template add<double>(C, J, 2);   // W, K
    s.template add<double>(C, C);      // B
    s.template add<double>(H, H, 2);   // Y_H, MY blocks
    s.template add<double>(H, 1, 7);   // Z_H, host scratch, rhs, R0H, Delta0, Delta, ge
    s.template add<double>(P, 1, 4);   // phi, f_start, f_end, e_S
    s.template add<double>(J, 1, 3);   // lambda, rhs, frel
    s.template add<double>(C, 1, 4);   // F, a, dd_free, scratch
    // Joint contact Newton: residuals and slopes (two sets), step, Jacobian, live set, pivots,
    // and the flags of contacts live once this step.
    s.template add<double>(C, 1, 5);
    s.template add<double>(C, C);
    s.template add<int>(C, 1, 3);
    // Freeze fallback: the scaled LCP matrix; scales, scaled gaps, scaled forces, row
    // regularizations, the best candidate; basic and rigid-row flags; candidate efforts and
    // the gross-work port map.
    s.template add<double>(C, C);
    s.template add<double>(C, 1, 5);
    s.template add<int>(C, 1, 2);
    s.template add<double>(P);
    s.template add<int>(P);
    s.template add<double>(mx, mx);  // prepare scratch
    s.template add<int>(mx);
    // Host update service: members and row offsets, staged Z, kind and list, touched rows, Woodbury
    // scratch (U, V, G, L, h; c, neg, dz, rows), contact row validity.
    s.template add<int>(S);
    s.template add<int>(H + 1);
    s.template add<double>(S);
    s.template add<std::uint8_t>(S);
    s.template add<int>(S);
    s.template add<std::uint8_t>(H);
    if (H > 0 && H > (size_max / 8 - 4) / (5 * H)) {  // 5 H^2 + 4 H must not wrap
      s.ok = false;
      return s;
    }
    s.template add<double>(5 * H * H + 4 * H);
    s.template add<int>(H);
    s.template add<std::uint8_t>(C);
    s.template add<SubstepGroup<T>*>(static_cast<std::size_t>(c.substep_groups));
    return s;
  }

  struct StringSlot {
    CBString<T>* s = nullptr;
    int host = -1;
    int host_port = 0;
    double w = 1.0;
    int hidx = -1;  // index into host_port_list_ (global), -1 if unattached
    // The port of the string's dashpot as the step sees it, -1 for none: the step's one source
    // for whether the dashpot's terms run and where (its free terms, a run's and the per-bank
    // path's, its effort, the audit's dissipation, and the run's gate RunSlot::engaged); no
    // dashpot term reads the record's port. The string's live Y' does (CBString::Y, through Yc),
    // like its other live constants (below). The port while the dashpot is engaged (CBString:
    // c > 0), else -1; set only by prepare() and by each host update that commits the string,
    // through its hook or as a value (sync_dashpot, with the DashSlot). An engagement or a port
    // changed outside the commit hook (CBString::set_dashpot asks for the hook) reaches the terms
    // only at the string's next commit or prepare(), the free terms, the effort and the audit at
    // once: they cannot disagree. Nothing else of the string waits for that: the terms'
    // coefficients (g, G_d, c) are the record's at every step, the step reads the string's live
    // Z' and G' (its reaction, its solver efforts' load on its host row), and the cluster reads
    // its live constants wherever it computes something from them, committed or not: Z' in a host
    // row (row_impedance sums every member's, at a commit of any string on the row; build_hosts,
    // at refresh_hosts() or any rebuild of every block), G' and Y' in an entry of the effective
    // admittance (Yc): the junction factor and the contacts' W and K, refactored at any update
    // with a junction on a committed string's port or on a changed block (one holding a committed
    // string), anywhere in the cluster, and at refresh_hosts() or a rebuild; the contacts' Schur
    // entries, refreshed with them or for a contact on such a port; a contact entry evaluated on
    // demand within a step (contact_b, the contact freeze); an audited step's prediction error.
    // A sub-stepped group's fast cluster is the exception (committed_dash_): there dash_port and
    // the DashSlot come from the group's committed record (sync_dashpot_record), and so do the
    // string's Y' in Yc (string_y) and its G' (the G row below: the record's), so that nothing of
    // its step reads the string's own dashpot until the string's commit or prepare() (the host
    // cluster's: the fast cluster's own refuse); its Z' enters nothing (the fast strings are
    // unattached: delta = 0).
    // (In the slot's padding after hidx: no array moves.)
    int dash_port = -1;
    double reaction = 0.0;
    double vb0 = 0.0;  // boundary velocity at the start of the step
    int run = -1;      // its run (runs_), or -1: the per-bank path (set by prepare)
    int pi = 0;        // interior ports (set by prepare)
    // The string's boundary record and G row (set by prepare; valid until the string is
    // re-initialized, which needs a prepare() anyway). On a group's fast cluster, a string with a
    // dashpot port reads the G row of the group's committed record (SubstepString::G, set by
    // substep_dash_commit).
    CBBoundary* bd = nullptr;
    const double* G = nullptr;
    // A sub-stepped string (add_substep_string): its group, its index among the group's strings,
    // and its host-rate record (bd points there after prepare); its modes are stepped by the
    // group's fast cluster, never here. (sub_str in the padding after sub: no array moves.)
    int sub = -1;
    int sub_str = -1;
    CBBoundary* sbd = nullptr;
  };
  // The dashpot the step runs on a string, while its StringSlot::dash_port >= 0 (dslots_, by
  // string; apart from StringSlot so that the step of a run without an engaged dashpot reads none
  // of it): the dashpot's record, which supplies its coefficients (g, G_d, c, as Z' and G' come
  // from the string, except on a group's fast cluster: StringSlot::dash_port) and holds the step's
  // terms, and the bank's Y0 row of its port. Set with dash_port (sync_dashpot, or on a fast
  // cluster sync_dashpot_record).
  struct DashSlot {
    CBDashpot* dash = nullptr;
    const double* yd = nullptr;
  };
  /// Consecutive strings on consecutive segments of one StringLayout, with one port count.
  struct RunSlot {
    StringLayout<T>* layout = nullptr;
    int first_string = 0;
    int count = 0;
    int first_segment = 0;
    int ports = 1;    // interior ports + beta, 1..StringLayout::kMaxPorts
    int engaged = 0;  // its strings whose step runs their dashpot (dash_port >= 0; sync_dashpot)
  };
  struct PortSlot {
    std::uint8_t kind = 0;  // 0 bank, 1 string
    std::int16_t owner = 0;
    std::int16_t port = 0;
    int hidx = -1;  // bank port on a host: global host-port index
  };
  struct JunctionSlot {
    JunctionKind kind = JunctionKind::rigid;
    int first = 0;
    int count = 0;
    double k = 0.0;
    double c = 0.0;
    double g = 0.0;  // kT/4 + c/2
    double x = 0.0;  // relative displacement (spring-damper state)
  };
  struct ContactSlot {
    ContactLaw law;
    int first = 0;
    int count = 0;
    double d = 0.0;        // compression at the start of the step
    double F_prev = 0.0;   // force of the previous step
    double F_prev2 = 0.0;  // force two steps ago (linear extrapolation of the warm start)
    ContactState state;
  };
  struct HostSlot {
    int bank = -1;
    int first = 0;  // into host_port_list_ (bank port numbers); global host-port index = first + local
    int count = 0;
    // Rows [first, first + loaded) carry strings (Z_H > 0), the rest none (Z_H = 0: junction
    // ports, or strings of weight 0); each part in bank-port order (build_hosts).
    int loaded = 0;
    int updates = 0;         // incremental updates (changed rows) since its factor was built
    double min_pivot = 1.0;  // smallest pivot of its factor (1: no loaded rows)
    // Yc's entries among the block's solver ports may have changed at the current host update
    // (apply_host_updates): a string on one of its rows was committed (its G and interior Y0,
    // which may change with its Z or alone, enter every entry between its ports and the
    // block's), whether or not M Y_H changed; or every block was built.
    bool changed = false;
  };
  // Staged host updates (pend_kind_), flags: the commit hook is pending (stage_string_update;
  // staging a value later keeps it), Z comes from the staged value (set_string_impedance was
  // the last request; stage_string_update clears it); or committed at the current update.
  static constexpr std::uint8_t kStagedValue = 1;
  static constexpr std::uint8_t kStagedHook = 2;
  static constexpr std::uint8_t kStagedBoth = 3;  // kStagedHook and kStagedValue
  static constexpr std::uint8_t kCommitted = 4;
  // Contact Schur validity (cvalid_): the whole row and column are stored up to date; the
  // diagonal is.
  static constexpr std::uint8_t kRowValid = 1;
  static constexpr std::uint8_t kDiagValid = 2;

  int add_port(std::uint8_t kind, int owner, int port) noexcept {
    if (owner_ != nullptr || n_ports_ >= cap_.ports) return -1;  // owner_: a group's fast cluster
    if (kind == 0) {
      if (owner < 0 || owner >= n_banks_ || port < 0 ||
          port >= banks_[static_cast<std::size_t>(owner)]->ports())
        return -1;
    } else {
      if (owner < 0 || owner >= n_strings_ || port < 0 ||
          port >= strings_[static_cast<std::size_t>(owner)].s->interior_ports())
        return -1;
    }
    ports_[static_cast<std::size_t>(n_ports_)] =
        PortSlot{kind, static_cast<std::int16_t>(owner), static_cast<std::int16_t>(port), -1};
    prepared_ = false;
    return n_ports_++;
  }

  int push_terms(std::span<const Term> terms) noexcept {
    if (terms.empty() || n_terms_ + static_cast<int>(terms.size()) > cap_.terms) return -1;
    for (const Term& t : terms)
      if (t.port < 0 || t.port >= n_ports_) return -1;
    const int first = n_terms_;
    for (const Term& t : terms) terms_[static_cast<std::size_t>(n_terms_++)] = t;
    return first;
  }

  int add_junction(JunctionKind kind, std::span<const Term> terms, double k, double c) noexcept {
    if (owner_ != nullptr || n_junctions_ >= cap_.junctions) return -1;  // owner_: a group's fast cluster
    const int first = push_terms(terms);
    if (first < 0) return -1;
    junctions_[static_cast<std::size_t>(n_junctions_)] =
        JunctionSlot{kind, first, static_cast<int>(terms.size()), k, c, 0.0, 0.0};
    prepared_ = false;
    return n_junctions_++;
  }

  // Effective admittance among solver ports (ADR-0001 3.5), evaluated on demand from M Y_H, the
  // host rows and the strings' G: O(1) per entry and never stored, so a host update leaves
  // nothing O(ports^2) to rebuild. Entry (p, q) is computed as entry (min, max), with the
  // arithmetic the stored matrix of M2-A1 used, so it is symmetric to the bit. Always inlined: its
  // callers sum it in double loops (row_y_row), and out of line (it grew past clang's inlining
  // threshold with string_y) a host update's contact refresh cost 8-24% more.
  [[nodiscard]] PM_ALWAYS_INLINE double Yc(int p, int q) const noexcept PM_NONBLOCKING {
    const PortSlot& a = ports_[static_cast<std::size_t>(p < q ? p : q)];
    const PortSlot& b = ports_[static_cast<std::size_t>(p < q ? q : p)];
    double y = 0.0;
    if (a.kind == 0 && b.kind == 0) {
      if (a.hidx >= 0 && b.hidx >= 0) {
        y = MY_[hh(a.hidx, b.hidx)];
      } else if (a.owner == b.owner) {
        y = banks_[static_cast<std::size_t>(a.owner)]->Y0(a.port, b.port);
      }
    } else if (a.kind == 1 && b.kind == 1) {
      const StringSlot& sa = strings_[static_cast<std::size_t>(a.owner)];
      const StringSlot& sb = strings_[static_cast<std::size_t>(b.owner)];
      if (a.owner == b.owner) y = string_y(a.owner, a.port, b.port);  // the dashpot's Y' when engaged
      if (sa.hidx >= 0 && sb.hidx >= 0)
        y = fmadd(sa.s->G(a.port) * sa.w * MY_[hh(sa.hidx, sb.hidx)] * sb.w, sb.s->G(b.port), y);
    } else {
      const PortSlot& sp = a.kind == 1 ? a : b;  // string port
      const PortSlot& bp = a.kind == 1 ? b : a;  // bank port
      const StringSlot& ss = strings_[static_cast<std::size_t>(sp.owner)];
      if (ss.hidx >= 0 && bp.hidx >= 0) y = -ss.s->G(sp.port) * ss.w * MY_[hh(ss.hidx, bp.hidx)];
    }
    return y;
  }
  // String s's interior admittance between its interior ports i and j (no dashpot port) as Yc
  // takes it: the string's live Y' (CBString::Y: its own record's g while engaged), except on a
  // sub-stepped group's fast cluster (committed_dash_), whose every dashpot term reads the group's
  // committed record: there Y0_ij - g Y0_di Y0_dj with the DashSlot's record and Y0 row while
  // dash_port names the port, else Y0_ij. Y0 is symmetric to the bit and both forms round alike,
  // so the two agree to the bit while the record holds the string's own port and g.
  [[nodiscard]] PM_ALWAYS_INLINE double string_y(int s, int i, int j) const noexcept PM_NONBLOCKING {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (!committed_dash_) return ss.s->Y(i, j);
    const double y = ss.s->bank().Y0(i, j);
    if (ss.dash_port < 0) return y;
    const DashSlot& ds = dslots_[static_cast<std::size_t>(s)];
    return fmadd(-ds.dash->g * ds.yd[i], ds.yd[j], y);
  }
  [[nodiscard]] std::size_t hh(int a, int b) const noexcept {
    return static_cast<std::size_t>(a) * static_cast<std::size_t>(cap_.host_ports) +
           static_cast<std::size_t>(b);
  }

  // M2 sleep rule (ADR-0001 section 8). A sleeping bank is exactly a bank at rest only if
  // nothing else in the cluster stores a term that depends on its state: a host's
  // strings keep v_b = w f_h and the coupling v_b sum M_qb v_n, a rigid junction
  // assumes C f = 0 at the start of the step, and a string's own bank carries the
  // Craig-Bampton boundary terms. Spring-dampers and contacts keep their own state.
  [[nodiscard]] bool sleep_allowed(int b) const noexcept {
    for (int s = 0; s < n_strings_; ++s)
      if (strings_[static_cast<std::size_t>(s)].host == b) return false;
    for (int j = 0; j < n_junctions_; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      if (js.kind != JunctionKind::rigid) continue;
      for (int t = 0; t < js.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(js.first + t)];
        const PortSlot& ps = ports_[static_cast<std::size_t>(tm.port)];
        if (ps.kind == 0 && ps.owner == b) return false;
      }
    }
    return true;
  }

  // Refuse a topology in which a bank outside the rule has sleep enabled; otherwise lock
  // sleep on every bank outside it (string banks last: a string bank also added as a
  // plain bank stays locked).
  Status build_sleep_locks() noexcept {
    for (int b = 0; b < n_banks_; ++b)
      if (!sleep_allowed(b) && banks_[static_cast<std::size_t>(b)]->sleep_enabled())
        return Status::invalid_argument;
    for (int s = 0; s < n_strings_; ++s)
      if (strings_[static_cast<std::size_t>(s)].s->bank().sleep_enabled()) return Status::invalid_argument;
    for (int b = 0; b < n_banks_; ++b)
      banks_[static_cast<std::size_t>(b)]->set_sleep_locked(!sleep_allowed(b));
    for (int s = 0; s < n_strings_; ++s)
      strings_[static_cast<std::size_t>(s)].s->bank().set_sleep_locked(true);
    return Status::ok;
  }

  // Host blocks (ADR-0001 3.4; ADR-0002 4.5). A host bank's rows are the bank ports that carry
  // strings or solver ports, ordered [loaded rows (Z_H > 0) | rows with Z_H = 0 (junction ports,
  // strings of weight 0)], each part in bank-port order. On a two-axis bridge whose board numbers
  // its ports [v_0 .. v_15 | h_0 .. h_15] the loaded part is [v | h], so its leading factor is the
  // vertical system's own, and with zero rocking weights the system splits exactly. With the
  // Z = 0 rows last, I + Y_H Z_H is block lower triangular and only the loaded block s is factored:
  //   S = I + Z_s^1/2 Y_ss Z_s^1/2 = L L^T (Cholesky). S >= I, so every pivot is >= 1: a pivot
  //     below 1 (past rounding) means Y_H is not positive semidefinite, and prepare() refuses it;
  //   (M Y_H)_sc = Z_s^-1/2 S^-1 Z_s^1/2 Y_sc for every column c (triangular solves, column by
  //     column; the closed form Z^-1/2 (I - S^-1) Z^-1/2 would subtract nearly equal terms);
  //   (M Y_H)_zs = (M Y_H)_sz^T and (M Y_H)_zz = Y_zz - Y_zs Z_s (M Y_H)_sz.
  // M itself is never formed: M = I - (M Y_H) Z_H (from M (I + Y_H Z_H) = I), which is how the
  // per-sample elimination uses it (host_free_phase) and how host_M reports it.
  static constexpr double kHostPivotSlack = 1e-12;  // relative to the largest diagonal of S

  Status build_hosts() noexcept PM_NONBLOCKING {
    n_hosts_ = 0;
    host_min_pivot_ = 0.0;  // no factor until the build succeeds (or a refused pivot: factor_host)
    int used = 0;
    for (int s = 0; s < n_strings_; ++s) strings_[static_cast<std::size_t>(s)].hidx = -1;
    for (int p = 0; p < n_ports_; ++p) ports_[static_cast<std::size_t>(p)].hidx = -1;
    for (int b = 0; b < n_banks_; ++b) {
      bool has_strings = false;
      for (int s = 0; s < n_strings_; ++s)
        has_strings = has_strings || strings_[static_cast<std::size_t>(s)].host == b;
      if (!has_strings) continue;
      // Per bank port: in use, its Z_H (w^2 Z summed in string order) and its row.
      bool in_use[kMaxBankPorts] = {};
      double z[kMaxBankPorts] = {};
      int row[kMaxBankPorts];
      for (int s = 0; s < n_strings_; ++s) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
        if (ss.host != b) continue;
        const auto q = static_cast<std::size_t>(ss.host_port);
        in_use[q] = true;
        z[q] = fmadd(ss.w * ss.w, slot_z(ss), z[q]);
      }
      for (int p = 0; p < n_ports_; ++p) {
        const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
        if (ps.kind == 0 && ps.owner == b) in_use[static_cast<std::size_t>(ps.port)] = true;
      }
      HostSlot hs{b, used, 0, 0};
      const int nb = banks_[static_cast<std::size_t>(b)]->ports();
      for (int pass = 0; pass < 2; ++pass) {  // loaded rows, then rows with Z = 0
        for (int q = 0; q < nb; ++q) {
          const auto qi = static_cast<std::size_t>(q);
          if (!in_use[qi] || (z[qi] > 0.0) != (pass == 0)) continue;
          if (used >= cap_.host_ports) return Status::out_of_memory;
          host_port_list_[static_cast<std::size_t>(used)] = q;
          ZH_[static_cast<std::size_t>(used)] = z[qi];
          row[qi] = used++;
          ++hs.count;
          if (pass == 0) ++hs.loaded;
        }
      }
      for (int s = 0; s < n_strings_; ++s) {
        StringSlot& ss = strings_[static_cast<std::size_t>(s)];
        if (ss.host == b) ss.hidx = row[static_cast<std::size_t>(ss.host_port)];
      }
      for (int p = 0; p < n_ports_; ++p) {
        PortSlot& ps = ports_[static_cast<std::size_t>(p)];
        if (ps.kind == 0 && ps.owner == b) ps.hidx = row[static_cast<std::size_t>(ps.port)];
      }
      hosts_[static_cast<std::size_t>(n_hosts_++)] = hs;
    }
    n_hport_ = used;
    build_members();
    for (int a = 0; a < n_hport_; ++a)
      for (int b2 = 0; b2 < n_hport_; ++b2) {
        YH_[hh(a, b2)] = 0.0;
        MY_[hh(a, b2)] = 0.0;
      }
    double min_pivot = std::numeric_limits<double>::infinity();  // over every loaded block
    int loaded = 0;
    for (int h = 0; h < n_hosts_; ++h) {
      HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(hs.bank)];
      const int f = hs.first;
      for (int i = 0; i < hs.count; ++i)
        for (int j = 0; j < hs.count; ++j)
          YH_[hh(f + i, f + j)] = bank.Y0(host_port_list_[static_cast<std::size_t>(f + i)],
                                          host_port_list_[static_cast<std::size_t>(f + j)]);
      if (Status st = factor_host(hs, min_pivot); st != Status::ok) return st;
      loaded += hs.loaded;
    }
    host_min_pivot_ = loaded > 0 ? min_pivot : 1.0;  // 1: no loaded rows (S is empty, M = I)
    return Status::ok;
  }

  // One host block's M Y_H from its Y_H and Z_H (see build_hosts); min_pivot takes the smallest
  // pivot of its factor. Scratch: scratch_ (the factor), hu_ (Z^1/2 of the loaded rows), rhs_h_
  // (one column).
  Status factor_host(HostSlot& hs, double& min_pivot) noexcept PM_NONBLOCKING {
    const int f = hs.first;
    const int n = hs.count;
    const int ns = hs.loaded;
    hs.updates = 0;
    hs.min_pivot = 1.0;
    if (ns > 0) {
      double* zr = hu_.data() + f;
      for (int i = 0; i < ns; ++i) zr[i] = std::sqrt(ZH_[static_cast<std::size_t>(f + i)]);
      double* L = scratch_.data();
      double max_diag = 1.0;
      for (int i = 0; i < ns; ++i)
        for (int j = 0; j < ns; ++j) {
          const double sij = fmadd(zr[i] * YH_[hh(f + i, f + j)], zr[j], i == j ? 1.0 : 0.0);
          L[i * ns + j] = sij;
          if (i == j) max_diag = std::fmax(max_diag, sij);
        }
      if (!la::cholesky_factor(L, ns)) {  // a pivot at or below its floor: no factor
        hs.min_pivot = 0.0;
        return Status::unstable;
      }
      double block_min = std::numeric_limits<double>::infinity();
      for (int j = 0; j < ns; ++j) block_min = std::fmin(block_min, L[j * ns + j] * L[j * ns + j]);
      min_pivot = std::fmin(min_pivot, block_min);
      hs.min_pivot = block_min;
      if (!(block_min >= 1.0 - kHostPivotSlack * max_diag)) {  // Y_H not PSD
        host_min_pivot_ = min_pivot;
        return Status::unstable;
      }
      double* x = rhs_h_.data();
      for (int c = 0; c < n; ++c) {
        for (int i = 0; i < ns; ++i) x[i] = zr[i] * YH_[hh(f + i, f + c)];
        la::cholesky_solve(L, ns, x);
        for (int i = 0; i < ns; ++i) MY_[hh(f + i, f + c)] = x[i] / zr[i];
      }
      // Symmetrize the loaded block against rounding (it is symmetric in exact arithmetic).
      for (int i = 0; i < ns; ++i)
        for (int j = i + 1; j < ns; ++j) {
          const double avg = 0.5 * (MY_[hh(f + i, f + j)] + MY_[hh(f + j, f + i)]);
          MY_[hh(f + i, f + j)] = avg;
          MY_[hh(f + j, f + i)] = avg;
        }
      for (int r = ns; r < n; ++r)
        for (int j = 0; j < ns; ++j) MY_[hh(f + r, f + j)] = MY_[hh(f + j, f + r)];
    }
    // (M Y_H)_zz = Y_zz - Y_zs Z_s (M Y_H)_sz (= Y_zz with no loaded rows: M = I).
    for (int r = ns; r < n; ++r)
      for (int q = ns; q < n; ++q) {
        double acc = YH_[hh(f + r, f + q)];
        for (int k = 0; k < ns; ++k)
          acc = fmadd(-(YH_[hh(f + r, f + k)] * ZH_[static_cast<std::size_t>(f + k)]), MY_[hh(f + k, f + q)],
                      acc);
        MY_[hh(f + r, f + q)] = acc;
      }
    for (int r = ns; r < n; ++r)
      for (int q = r + 1; q < n; ++q) {
        const double avg = 0.5 * (MY_[hh(f + r, f + q)] + MY_[hh(f + q, f + r)]);
        MY_[hh(f + r, f + q)] = avg;
        MY_[hh(f + q, f + r)] = avg;
      }
    return Status::ok;
  }

  // ---- host update service (ADR-0002 3.7, step A2)

  // Staged strings are listed in request order (pend_list_) and marked (pend_kind_).
  // A value keeps a pending hook and becomes the Z source; a hook makes the string's own Z the
  // source again (the hook-then-value semantics, ADR-0002 step A3).
  void stage(int s, std::uint8_t kind) noexcept PM_NONBLOCKING {
    std::uint8_t& k = pend_kind_[static_cast<std::size_t>(s)];
    if (k == 0) pend_list_[static_cast<std::size_t>(n_pend_++)] = s;
    k = kind == kStagedValue ? (has(k, kStagedHook) ? kStagedBoth : kStagedValue) : kStagedHook;
  }
  // Whether staging flags k hold flag f.
  static constexpr bool has(std::uint8_t k, std::uint8_t f) noexcept {
    return (static_cast<unsigned>(k) & static_cast<unsigned>(f)) != 0U;
  }
  // Drop every staged change (prepare(): each string's Z then comes from its own constants).
  void clear_staged() noexcept {
    for (int s = 0; s < n_strings_; ++s) pend_kind_[static_cast<std::size_t>(s)] = 0;
    n_pend_ = 0;
    n_committed_ = 0;
  }
  // The end of an update: forget which strings it committed.
  void clear_committed() noexcept PM_NONBLOCKING {
    for (int i = 0; i < n_committed_; ++i) {
      std::uint8_t& k = pend_kind_[static_cast<std::size_t>(pend_list_[static_cast<std::size_t>(i)])];
      if (k == kCommitted) k = 0;
    }
    n_committed_ = 0;
  }
  // Put the staged list in string order: an insertion sort for a few strings (a note-on lift),
  // else the marks read in string order (a pedal event touching most strings).
  static constexpr int kSortedStaging = 32;
  void order_staged() noexcept PM_NONBLOCKING {
    int* const list = pend_list_.data();
    const int n = n_pend_;
    if (n <= kSortedStaging) {
      for (int i = 1; i < n; ++i) {
        const int v = list[i];
        int j = i;
        for (; j > 0 && list[j - 1] > v; --j) list[j] = list[j - 1];
        list[j] = v;
      }
      return;
    }
    int m = 0;
    for (int s = 0; s < n_strings_ && m < n; ++s) {
      const std::uint8_t k = pend_kind_[static_cast<std::size_t>(s)];
      if (k != 0 && k != kCommitted) list[m++] = s;
    }
  }

  // Member lists: the strings of each host row in string order (a counting sort on hidx), so a
  // row's Z_H is summed without scanning every string. Scratch: wrow_.
  void build_members() noexcept PM_NONBLOCKING {
    for (int a = 0; a <= n_hport_; ++a) hfirst_[static_cast<std::size_t>(a)] = 0;
    for (int s = 0; s < n_strings_; ++s) {
      const int a = strings_[static_cast<std::size_t>(s)].hidx;
      if (a >= 0) ++hfirst_[static_cast<std::size_t>(a) + 1];
    }
    for (int a = 0; a < n_hport_; ++a)
      hfirst_[static_cast<std::size_t>(a) + 1] += hfirst_[static_cast<std::size_t>(a)];
    int* next = wrow_.data();
    for (int a = 0; a < n_hport_; ++a) next[a] = hfirst_[static_cast<std::size_t>(a)];
    for (int s = 0; s < n_strings_; ++s) {
      const int a = strings_[static_cast<std::size_t>(s)].hidx;
      if (a >= 0) hmem_[static_cast<std::size_t>(next[a]++)] = s;
    }
  }

  // Z_H of row a from its member list, in string order: the sum build_hosts forms, bit for bit.
  [[nodiscard]] double row_impedance(int a) const noexcept PM_NONBLOCKING {
    double z = 0.0;
    const int last = hfirst_[static_cast<std::size_t>(a) + 1];
    for (int m = hfirst_[static_cast<std::size_t>(a)]; m < last; ++m) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(hmem_[static_cast<std::size_t>(m)])];
      z = fmadd(ss.w * ss.w, slot_z(ss), z);
    }
    return z;
  }

  // Commit the staged strings in string order: the hook (stage_string_update), then Z into the
  // string's boundary record (which its step relation and its run read) and its dashpot into the
  // step's view (sync_dashpot, at every commit); mark their rows. A sub-stepped string's commit
  // first rebuilds its group's tables of it if its constants changed (a retune: substep_retuned,
  // substep_retune), then takes its dashpot into its group (substep_dash_commit: the fast cluster's
  // view and the committed record, the c-dependent tables, Z^(K) into its host-rate record); each
  // group with a committed string rebuilds its fast cluster's contact matrices once, after the
  // commits (the record's Y' at the hammer port changed with c, the bank's Y0 with a retune; every
  // string's entries are its committed record's, so a c set outside the hook on another string does
  // not enter them). With Audit, the stored-energy change of the commit (zero unless a hook moved a
  // stored-energy constant, as a retune does: Z enters no stored energy).
  template <bool Audit>
  Status commit_staged(HostUpdateReport& rep) noexcept PM_NONBLOCKING {
    for (int a = 0; a < n_hport_; ++a) row_dirty_[static_cast<std::size_t>(a)] = 0;
    double work = 0.0;
    order_staged();
    const int n = n_pend_;
    n_pend_ = 0;
    for (int i = 0; i < n; ++i) {
      const int s = pend_list_[static_cast<std::size_t>(i)];
      std::uint8_t& kind = pend_kind_[static_cast<std::size_t>(s)];
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.sub >= 0) {  // its hook, then its group's tables and Z^(K); no value (set_string_impedance)
        SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(ss.sub)];
        [[maybe_unused]] double g0 = 0.0;
        if constexpr (Audit) g0 = substep_string_energy(g, ss.sub_str);
        if (has(kind, kStagedHook) && commit_fn_ != nullptr) commit_fn_(commit_ctx_, s);
        // A retune (the hook, or a change before a value commit, moved more than c): the string's
        // tables from its new constants, as prepare() builds them (stage_string_update).
        Status rt = Status::ok;
        if (substep_retuned(g, ss.sub_str)) rt = substep_retune(g, ss.sub_str);
        substep_dash_commit(g, ss.sub_str);
        g.contacts_stale_ = true;
        ++g.commits_;
        kind = kCommitted;
        n_committed_ = i + 1;
        const double z = ss.sbd->Z;
        if (rt != Status::ok || !(z > 0.0) || !std::isfinite(z)) {  // drop the rest: unprepared
          for (int r = i + 1; r < n; ++r)
            pend_kind_[static_cast<std::size_t>(pend_list_[static_cast<std::size_t>(r)])] = 0;
          return Status::unstable;
        }
        if constexpr (Audit) work += substep_string_energy(g, ss.sub_str) - g0;
        if (ss.hidx >= 0) row_dirty_[static_cast<std::size_t>(ss.hidx)] = 1;
        ++rep.strings;
        continue;
      }
      [[maybe_unused]] double e0 = 0.0;
      if constexpr (Audit) e0 = ss.s->energy();
      // The hook is never dropped (it runs whenever one was staged); Z is the value staged last
      // when the last request was set_string_impedance, else the string's Z after its hook.
      if (has(kind, kStagedHook) && commit_fn_ != nullptr) commit_fn_(commit_ctx_, s);
      const double z = has(kind, kStagedValue) ? pend_z_[static_cast<std::size_t>(s)] : ss.s->Z();
      // The dashpot as the string now has it, at every commit: the hook may have engaged or
      // lifted it, and a value commits a string whose c may have changed outside the hook
      // (update_string_impedances: the commit takes its Z', G' and Y', so its dashpot too).
      sync_dashpot(s);
      kind = kCommitted;
      n_committed_ = i + 1;
      if (!(z > 0.0) || !std::isfinite(z)) {  // drop the rest; the cluster is unprepared
        for (int r = i + 1; r < n; ++r)
          pend_kind_[static_cast<std::size_t>(pend_list_[static_cast<std::size_t>(r)])] = 0;
        return Status::unstable;
      }
      ss.s->bd_->Z = z;
      if constexpr (Audit) work += ss.s->energy() - e0;
      if (ss.hidx >= 0) row_dirty_[static_cast<std::size_t>(ss.hidx)] = 1;
      ++rep.strings;
    }
    rep.parametric_work = work;
    for (int gi = 0; gi < n_groups_; ++gi) {  // once per group and update: its strings' Y' changed
      SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
      if (!g.contacts_stale_) continue;
      g.contacts_stale_ = false;
      g.fast_->build_contact_matrices();
    }
    return Status::ok;
  }

  // The host blocks after a commit. Per block: the rows whose Z_H (from the member lists)
  // changed, in increasing row order, take host_update_method's path, or a refactor when the
  // block would pass host_refresh_ updates or a denominator falls below kHostMinDenominator.
  // Every block is built (build_hosts) instead when a row changes class or a host bank's table
  // changed (rebuild_all). A block with a committed string is marked changed for the solver
  // blocks even where no Z_H changed (HostSlot::changed). Scratch: wb_ and wrow_.
  Status update_host_blocks(HostUpdateReport& rep, bool& rebuild_all) noexcept PM_NONBLOCKING {
    const auto H = static_cast<std::size_t>(cap_.host_ports);
    double* const U = wb_.data();
    double* const V = U + H * H;
    double* const G = V + H * H;
    double* const L = G + H * H;
    double* const hv = L + H * H;
    double* const cc = hv + H * H;
    double* const neg = cc + H;
    double* const dz = neg + H;
    double* const zn = dz + H;
    for (int h = 0; h < n_hosts_; ++h) {
      HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      hs.changed = false;
      if (!banks_[static_cast<std::size_t>(hs.bank)]->prepared()) rebuild_all = true;
    }
    for (int a = 0; a < n_hport_; ++a) {
      if (row_dirty_[static_cast<std::size_t>(a)] == 0) continue;
      const double z = row_impedance(a);
      const double z0 = ZH_[static_cast<std::size_t>(a)];
      if (z == z0) continue;
      ++rep.rows;
      if ((z > 0.0) != (z0 > 0.0)) rebuild_all = true;  // a row changes class: reorder the block
    }
    if (rebuild_all) {
      for (int h = 0; h < n_hosts_; ++h) {
        ModalBank<T>* bank = banks_[static_cast<std::size_t>(hosts_[static_cast<std::size_t>(h)].bank)];
        if (!bank->prepared()) bank->prepare();
      }
      rep.topology_rebuild = true;
      if (Status st = build_hosts(); st != Status::ok) return st;
      for (int h = 0; h < n_hosts_; ++h) hosts_[static_cast<std::size_t>(h)].changed = true;
      rep.rebuilt_blocks = n_hosts_;
      return Status::ok;
    }
    const int ld = cap_.host_ports;
    for (int h = 0; h < n_hosts_; ++h) {
      HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      const int f = hs.first;
      const int n = hs.count;
      int k = 0;
      bool committed = false;  // a string on one of the block's rows was committed
      for (int i = 0; i < n; ++i) {
        const int a = f + i;
        if (row_dirty_[static_cast<std::size_t>(a)] == 0) continue;
        committed = true;
        const double z = row_impedance(a);
        const double z0 = ZH_[static_cast<std::size_t>(a)];
        if (z == z0) continue;
        wrow_[static_cast<std::size_t>(k)] = i;
        dz[k] = z - z0;
        zn[k] = z;
        ++k;
      }
      // A committed string may change the solver entries even where M Y_H stays: Yc's entries
      // between its ports and every port of the block carry its G (and its own, its interior
      // Y0), which a commit may change without Z_s (a moved strike point). So the junction
      // factor, W, K and the block's contact Schur entries refresh as for a changed M Y_H.
      hs.changed = committed;
      if (k == 0) continue;
      HostUpdateMethod m =
          forced_method_ != HostUpdateMethod::automatic ? forced_method_ : host_update_method(n, k);
      if (hs.updates + k > host_refresh_) m = HostUpdateMethod::rebuild;
      double* const blk = MY_.data() + hh(f, f);
      bool done = false;
      if (m == HostUpdateMethod::rank_one) {
        done = true;
        for (int t = 0; t < k && done; ++t) {
          double den = 1.0;
          done = host_rank_one_update(blk, ld, n, wrow_[static_cast<std::size_t>(t)], dz[t],
                                      kHostMinDenominator, V, den);
          rep.min_denominator = std::fmin(rep.min_denominator, den);
        }
        if (done) rep.rank_one_rows += k;
      } else if (m == HostUpdateMethod::woodbury) {
        double pivot = 1.0;
        done = host_woodbury_update(blk, ld, n, wrow_.data(), dz, k, kHostMinDenominator, U, V, G, L, hv, cc,
                                    neg, pivot);
        rep.min_denominator = std::fmin(rep.min_denominator, pivot);
        if (done) rep.woodbury_rows += k;
      }
      for (int t = 0; t < k; ++t)
        ZH_[static_cast<std::size_t>(f + wrow_[static_cast<std::size_t>(t)])] = zn[t];
      if (done) {
        hs.updates += k;
        continue;
      }
      // The refresh: this block's factor from Y_H and the new Z_H (a failed incremental path
      // may have half-updated M Y_H; the factor overwrites it).
      double block_min = std::numeric_limits<double>::infinity();
      const Status st = factor_host(hs, block_min);
      ++rep.rebuilt_blocks;
      update_min_pivot();
      if (st != Status::ok) return st;
    }
    return Status::ok;
  }

  // host_min_pivot_ from the blocks' own minima (1 with no loaded rows).
  void update_min_pivot() noexcept PM_NONBLOCKING {
    double m = std::numeric_limits<double>::infinity();
    int loaded = 0;
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      if (hs.loaded == 0) continue;
      m = std::fmin(m, hs.min_pivot);
      ++loaded;
    }
    host_min_pivot_ = loaded > 0 ? m : 1.0;
  }

  // Whether host row a's block changed at the current update (HostSlot::changed).
  [[nodiscard]] bool row_changed(int a) const noexcept PM_NONBLOCKING {
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      if (a >= hs.first && a < hs.first + hs.count) return hs.changed;
    }
    return false;
  }
  // Whether solver port p's effective admittance entries may have changed at the current
  // update: a host row of a changed block, or an interior port of a committed string or of a
  // string on a changed block (Yc reads M Y_H and the strings' G and Y0). An entry Yc(p, q) that
  // changed has both p and q affected: M Y_H changes only within a block, which is then changed;
  // a committed string's G and Y0 enter only its entries with its block's ports (the block is
  // then changed too) or, unattached, its entries with its own ports.
  [[nodiscard]] bool port_affected(int p) const noexcept PM_NONBLOCKING {
    const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
    if (ps.kind == 0) return ps.hidx >= 0 && row_changed(ps.hidx);
    if (pend_kind_[static_cast<std::size_t>(ps.owner)] == kCommitted) return true;
    const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
    return ss.hidx >= 0 && row_changed(ss.hidx);
  }

  // The solver blocks after a host update, once. A junction on an affected port (or a full
  // build) refactors the junctions and rebuilds W and K (O(contacts x junctions)); every
  // contact's Schur entries then changed (through W K). Otherwise A, W and K keep their values:
  // an entry of A or W that changed would hold a changed Yc(p, q) with q a junction port, which
  // would be affected (port_affected: both ends of a changed entry are), and K follows A and W. Then
  // only the affected contacts' Schur entries changed, and an entry B(c, d) only if c and d are
  // both affected, so a contact that is not keeps its whole row up to date (contact_b reads it
  // for the entries it shares with a stale row). Of the affected contacts, the diagonals are
  // refreshed, the active contacts' rows as well (in contact, a force at the last step, or
  // active then), and the other rows are marked stale: contact_b evaluates their entries on
  // demand until solve_contacts stores the row of a contact that can close. No step depends on
  // which entries are stored: a stored entry and an evaluated one are the same number. Nothing
  // here is O(contacts^2) unless every contact is active.
  Status refresh_solver_blocks(HostUpdateReport& rep, bool rebuild_all) noexcept PM_NONBLOCKING {
    bool junctions = false;
    for (int j = 0; j < n_junctions_ && !junctions; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      for (int t = 0; t < js.count && !junctions; ++t)
        junctions = rebuild_all || port_affected(terms_[static_cast<std::size_t>(js.first + t)].port);
    }
    if (junctions) {
      rep.junctions_refactored = true;
      if (Status st = factor_junctions(); st != Status::ok) return st;
      build_contact_wk();
    }
    for (int c = 0; c < n_contacts_; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      bool affected = junctions || rebuild_all;
      for (int t = 0; t < cs.count && !affected; ++t)
        affected = port_affected(terms_[static_cast<std::size_t>(cs.first + t)].port);
      if (!affected) continue;
      if (cs.state.active || cs.F_prev != 0.0 || cs.d > 0.0) {
        refresh_contact_row(c);
        ++rep.contact_rows;
      } else {
        std::uint8_t& v = cvalid_[static_cast<std::size_t>(c)];
        if ((v & kRowValid) != 0) ++n_stale_rows_;
        v = 0;
        refresh_contact_diag(c);
      }
      ++rep.contact_diagonals;
    }
    return Status::ok;
  }

  // Contact Schur entry B(c, d) = C_c Yeff C_d^T - sum_j W_cj K_dj, the arithmetic
  // build_contact_matrices uses for entry (c, d).
  [[nodiscard]] double contact_b_eval(int c, int d) const noexcept PM_NONBLOCKING {
    const ContactSlot& ci = contacts_[static_cast<std::size_t>(c)];
    const ContactSlot& cd = contacts_[static_cast<std::size_t>(d)];
    const auto J = static_cast<std::size_t>(n_junctions_);
    double b = row_y_row(ci.first, ci.count, cd.first, cd.count);
    for (std::size_t j = 0; j < J; ++j)
      b = fmadd(-W_[static_cast<std::size_t>(c) * J + j], K_[static_cast<std::size_t>(d) * J + j], b);
    return b;
  }
  // Store contact c's row and column of B up to date.
  void refresh_contact_row(int c) noexcept PM_NONBLOCKING {
    const auto C = static_cast<std::size_t>(n_contacts_);
    const auto cu = static_cast<std::size_t>(c);
    for (int d = 0; d < n_contacts_; ++d) {
      const auto du = static_cast<std::size_t>(d);
      Bc_[cu * C + du] = contact_b_eval(c, d);
      if (d != c) Bc_[du * C + cu] = contact_b_eval(d, c);
    }
    if ((cvalid_[cu] & kRowValid) == 0) --n_stale_rows_;
    cvalid_[cu] = kRowValid | kDiagValid;
  }
  void refresh_contact_diag(int c) noexcept PM_NONBLOCKING {
    const auto cu = static_cast<std::size_t>(c);
    Bc_[cu * static_cast<std::size_t>(n_contacts_) + cu] = contact_b_eval(c, c);
    cvalid_[cu] = static_cast<std::uint8_t>(cvalid_[cu] | kDiagValid);
  }

  // String runs: maximal ranges of consecutive strings (in cluster order) whose storage is a
  // range of consecutive segments of one StringLayout with one port count. A run is advanced
  // by the layout's run kernels; every other string by its own bank (the per-bank path). With
  // set_string_runs(false) no run forms.
  void build_runs() noexcept {
    n_runs_ = 0;
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      ss.run = -1;
      dslots_[static_cast<std::size_t>(s)] = DashSlot{};
      if (ss.sub >= 0) {  // no interior solver ports here: its reaction is Z^(K) delta + R0^(K)
        ss.pi = 0;
        ss.bd = ss.sbd;
        ss.G = nullptr;
        continue;
      }
      ss.pi = ss.s->interior_ports();
      ss.bd = ss.s->bd_;
      ss.G = ss.s->G_.data();
      ss.dash_port = -1;  // the runs' counts start at 0: sync_dashpot below
      dslots_[static_cast<std::size_t>(s)] = DashSlot{};
      StringLayout<T>* layout = ss.s->layout();
      const int ports = ss.pi + 1;
      if (!runs_enabled_ || layout == nullptr || ports > StringLayout<T>::kMaxPorts || !layout->holds(*ss.s))
        continue;
      const int seg = ss.s->layout_segment();
      if (n_runs_ > 0) {
        RunSlot& r = runs_[static_cast<std::size_t>(n_runs_ - 1)];
        if (r.layout == layout && r.ports == ports && r.first_string + r.count == s &&
            r.first_segment + r.count == seg) {
          ++r.count;
          ss.run = n_runs_ - 1;
          continue;
        }
      }
      runs_[static_cast<std::size_t>(n_runs_)] = RunSlot{layout, s, 1, seg, ports};
      ss.run = n_runs_++;
    }
    for (int s = 0; s < n_strings_; ++s)
      if (strings_[static_cast<std::size_t>(s)].sub < 0) sync_dashpot(s);
  }

  // The fallback's gross-work lower bound counts the bank ports whose effort is the solver's
  // alone: a solver port on a bank port that is not a host port. Several solver ports on one
  // bank port add up at the first of them.
  void build_gross_ports() noexcept {
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      int rep = -1;
      if (ps.kind == 0 && ps.hidx < 0) {
        rep = p;
        for (int q = 0; q < p && rep == p; ++q) {
          const PortSlot& qs = ports_[static_cast<std::size_t>(q)];
          if (qs.kind == 0 && qs.owner == ps.owner && qs.port == ps.port) rep = q;
        }
      }
      gport_[static_cast<std::size_t>(p)] = rep;
    }
  }

  [[nodiscard]] double row_dot(int first, int count,
                               std::span<const double> v) const noexcept PM_NONBLOCKING {
    double s = 0.0;
    for (int t = 0; t < count; ++t) {
      const Term& tm = terms_[static_cast<std::size_t>(first) + static_cast<std::size_t>(t)];
      s = fmadd(tm.coeff, v[static_cast<std::size_t>(tm.port)], s);
    }
    return s;
  }

  // C_a Yeff C_b^T for two constraint rows.
  [[nodiscard]] double row_y_row(int fa, int ca, int fb, int cb) const noexcept PM_NONBLOCKING {
    double s = 0.0;
    for (int i = 0; i < ca; ++i) {
      const Term& ti = terms_[static_cast<std::size_t>(fa) + static_cast<std::size_t>(i)];
      for (int j = 0; j < cb; ++j) {
        const Term& tj = terms_[static_cast<std::size_t>(fb) + static_cast<std::size_t>(j)];
        s = fmadd(ti.coeff * Yc(ti.port, tj.port), tj.coeff, s);
      }
    }
    return s;
  }

  Status factor_junctions() noexcept PM_NONBLOCKING {
    const int J = n_junctions_;
    for (int j = 0; j < J; ++j) {
      JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      js.g = js.kind == JunctionKind::spring_damper ? fmadd(0.25 * js.k, T_, 0.5 * js.c) : 0.0;
    }
    for (int i = 0; i < J; ++i) {
      const JunctionSlot& ji = junctions_[static_cast<std::size_t>(i)];
      for (int j = 0; j < J; ++j) {
        const JunctionSlot& jj = junctions_[static_cast<std::size_t>(j)];
        double v = row_y_row(ji.first, ji.count, jj.first, jj.count);
        if (i == j && ji.kind == JunctionKind::spring_damper) v += 1.0 / ji.g;
        A_[static_cast<std::size_t>(i) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] = v;
      }
    }
    if (J > 0 && !la::cholesky_factor(A_.data(), J)) return Status::invalid_argument;  // redundant rigid set
    return Status::ok;
  }

  void build_contact_matrices() noexcept PM_NONBLOCKING {
    const int J = n_junctions_;
    const int C = n_contacts_;
    build_contact_wk();
    // B = C_C Y C_C^T - W K
    for (int c = 0; c < C; ++c) {
      const ContactSlot& ci = contacts_[static_cast<std::size_t>(c)];
      for (int d = 0; d < C; ++d) {
        const ContactSlot& cd = contacts_[static_cast<std::size_t>(d)];
        double b = row_y_row(ci.first, ci.count, cd.first, cd.count);
        for (int j = 0; j < J; ++j)
          b = fmadd(
              -W_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)],
              K_[static_cast<std::size_t>(d) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)], b);
        Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(C) + static_cast<std::size_t>(d)] = b;
      }
    }
    for (int c = 0; c < C; ++c) cvalid_[static_cast<std::size_t>(c)] = kRowValid | kDiagValid;
    n_stale_rows_ = 0;
  }

  // W = C_C Y C_L^T (C x J); K = A^-1 C_L Y C_C^T (J x C, stored row-major as C x J transposed):
  // O(C J) entries, each O(terms^2), and one solve with the junction factor per contact.
  void build_contact_wk() noexcept PM_NONBLOCKING {
    const int J = n_junctions_;
    const int C = n_contacts_;
    for (int c = 0; c < C; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      double* col = rhs_j_.data();
      for (int j = 0; j < J; ++j) {
        const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
        const double w = row_y_row(cs.first, cs.count, js.first, js.count);
        W_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] = w;
        col[j] = w;  // C_L Y C_C^T column c (symmetric Yeff)
      }
      if (J > 0) la::cholesky_solve(A_.data(), J, col);
      for (int j = 0; j < J; ++j)
        K_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] = col[j];
    }
  }

  // ---- step phases

  // One column of a host block's matrix-vector products: d[i] += a[i] r for every row i.
  // Restrict-qualified so the rows vectorize. Each statement is one multiply-add, pm::fmadd (pm/fp.hpp):
  // rounded once where the target has fast FMA (arm64, or x86-64 built for FMA), as a rounded product and
  // then a rounded sum where it does not, on every compiler. The vector and the scalar forms of a statement
  // round alike, so a row's result does not depend on which rows the compiler vectorizes.
  static void column_update(int n, double* PM_RESTRICT d, const double* PM_RESTRICT a,
                            double r) noexcept PM_NONBLOCKING {
    for (int i = 0; i < n; ++i) d[i] = fmadd(a[i], r, d[i]);
  }

  // String s's dashpot as the step sees it (StringSlot::dash_port and the DashSlot), and its
  // run's count of strings whose step runs their dashpot.
  void sync_dashpot(int s) noexcept PM_NONBLOCKING {
    StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const int d = ss.s->dashpot_engaged() ? ss.s->dash_->port : -1;
    if (ss.run >= 0 && (d >= 0) != (ss.dash_port >= 0))
      runs_[static_cast<std::size_t>(ss.run)].engaged += d >= 0 ? 1 : -1;
    ss.dash_port = d;
    dslots_[static_cast<std::size_t>(s)] =
        d >= 0 ? DashSlot{ss.s->dash_, ss.s->bank().Y0_row(d)} : DashSlot{};
  }
  // On a sub-stepped group's fast cluster (substep_dash_commit): string s's dashpot as the step
  // sees it from rec, the group's committed record of it, instead of the string's own: dash_port
  // is rec's port while rec's c > 0, and the DashSlot points at rec, so that the step's terms (the
  // free terms, a per-bank path's; the effort; the audit) take the coefficients rec holds, which
  // change only at the string's commits and prepare(), as do the string's admittance entries
  // (string_y reads the DashSlot) and its reaction's G' row (substep_dash_commit). The fast
  // cluster forms no string runs (substep_prepare), whose kernels would read the string's record.
  void sync_dashpot_record(int s, CBDashpot& rec) noexcept PM_NONBLOCKING {
    StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const int d = rec.port >= 0 && rec.c > 0.0 ? rec.port : -1;
    ss.dash_port = d;
    dslots_[static_cast<std::size_t>(s)] = d >= 0 ? DashSlot{&rec, ss.s->bank().Y0_row(d)} : DashSlot{};
  }

  // A string's free reaction loads its host port: R0H += w R0, in string order.
  void add_free_reaction(const StringSlot& ss) noexcept PM_NONBLOCKING {
    if (ss.hidx >= 0)
      R0H_[static_cast<std::size_t>(ss.hidx)] =
          fmadd(ss.w, ss.bd->R0, R0H_[static_cast<std::size_t>(ss.hidx)]);
  }

  // Zero the first n slots of a string's interior effort row (str_eff_, str_ext_). Up to four, as
  // four plain stores: written as a loop of n stores it compiled to a call of memset per string,
  // about 1 us per sample on the piano's 468 strings. The slots from n on are never read (each row
  // has kMaxBankPorts >= 4 slots; a string's efforts are read for its interior ports only).
  static void clear_interior(double* e, int n) noexcept PM_NONBLOCKING {
    static_assert(kMaxBankPorts >= 4, "rows of at least four slots");
    e[0] = 0.0;
    e[1] = 0.0;
    e[2] = 0.0;
    e[3] = 0.0;
    for (int k = 4; k < n; ++k) e[k] = 0.0;  // more than three interior ports: per-bank strings only
  }

  // String s's boundary velocity change this step (the host's, times the attachment weight).
  double string_delta(const StringSlot& ss) const noexcept PM_NONBLOCKING {
    return ss.hidx >= 0 ? ss.w * delta_[static_cast<std::size_t>(ss.hidx)] : 0.0;
  }
  // String s's engaged dashpot's effort into its interior efforts, before its reaction (the
  // eliminated port: G' is 0 there, so the reaction takes it through Z', R0' and G' alone). It
  // reads the string's own terms, the solver efforts and delta, which no other string's apply
  // changes, so a run computes it for all its strings first (run_apply).
  void dashpot_effort(int s, const StringSlot& ss, double delta) noexcept PM_NONBLOCKING {
    const int d = ss.dash_port;
    if (d < 0) return;
    const DashSlot& ds = dslots_[static_cast<std::size_t>(s)];
    double* e_int = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
    e_int[d] = CBString<T>::dashpot_effort(*ds.dash, d, ss.pi, ds.yd, e_int, delta);
  }

  // A string's part of the apply phase before its modes move: its boundary velocity change,
  // its reaction (which loads the host port) and its start-of-step boundary velocity. Returns
  // the change delta.
  // With Dash (a string that may have an engaged dashpot), the dashpot's effort first.
  template <bool Dash = true>
  double string_reaction_step(int s) noexcept PM_NONBLOCKING {
    StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const double delta = string_delta(ss);
    double* e_int = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
    if constexpr (Dash) dashpot_effort(s, ss, delta);
    ss.reaction = CBString<T>::reaction_of(*ss.bd, ss.pi, ss.G, e_int, delta);  // = ss.s->reaction(...)
    if (ss.hidx >= 0) {
      double& eff = bank_eff_[static_cast<std::size_t>(ss.host) * kMaxBankPorts +
                              static_cast<std::size_t>(ss.host_port)];
      eff = fmadd(-ss.w, ss.reaction, eff);
    }
    ss.vb0 = ss.bd->v_b;
    return delta;
  }

  // A run's passes, dispatched on its port count. An audited step runs the full free pass
  // (its apply reads dv); otherwise the layout takes what the last apply precomputed. Each
  // string's R0 loads its host right after its free pass (with its dashpot's free terms while its
  // dash_port names one: free_run's dash_of, and the layout adds the terms from its contiguous
  // records; the effort follows the same dash_port, run_apply), and its reaction is computed
  // right before its modes move: the per-bank path's order.
  template <bool Audit>
  void run_free(const RunSlot& r) noexcept PM_NONBLOCKING {
    // Without a pending string effort every interior row of str_ext_ is zero: pass none.
    const double* ext =
        string_ext_pending_ ? &str_ext_[static_cast<std::size_t>(r.first_string) * kMaxBankPorts] : nullptr;
    const StringSlot* const slots = &strings_[static_cast<std::size_t>(r.first_string)];
    auto done = [this, slots](int i, const CBBoundary&) noexcept PM_NONBLOCKING {
      add_free_reaction(slots[i]);
    };
    auto dash_of = [slots](int i) noexcept PM_NONBLOCKING { return slots[i].dash_port; };
    if (r.engaged > 0)
      run_free_with<Audit, true>(r, ext, done, dash_of);
    else
      run_free_with<Audit, false>(r, ext, done, dash_of);
  }
  template <bool Audit, bool Dash, class Done, class DashOf>
  void run_free_with(const RunSlot& r, const double* ext, Done& done,
                     DashOf& dash_of) noexcept PM_NONBLOCKING {
    constexpr auto stride = static_cast<std::size_t>(kMaxBankPorts);
    switch (r.ports) {
      case 1:
        r.layout->template free_run<1, Audit>(r.first_segment, r.count, ext, stride, nullptr, done);
        break;
      case 2:
        r.layout->template free_run<2, Audit, Dash>(r.first_segment, r.count, ext, stride, nullptr, done,
                                                    dash_of);
        break;
      case 3:
        r.layout->template free_run<3, Audit, Dash>(r.first_segment, r.count, ext, stride, nullptr, done,
                                                    dash_of);
        break;
      default:
        r.layout->template free_run<4, Audit, Dash>(r.first_segment, r.count, ext, stride, nullptr, done,
                                                    dash_of);
        break;
    }
  }

  template <bool Audit>
  void run_apply(const RunSlot& r) noexcept PM_NONBLOCKING {
    const int s0 = r.first_string;
    // The engaged dashpots' efforts of the whole run first (dashpot_effort says why that is the
    // same), so that each string's kernel starts on efforts at hand instead of waiting on them.
    if (r.engaged > 0)
      for (int s = s0; s < s0 + r.count; ++s) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
        if (ss.dash_port >= 0) dashpot_effort(s, ss, string_delta(ss));
      }
    run_apply_with<Audit>(
        r, [this, s0](int i) noexcept PM_NONBLOCKING { return string_reaction_step<false>(s0 + i); });
  }
  template <bool Audit, class Delta>
  void run_apply_with(const RunSlot& r, Delta&& delta_of) noexcept PM_NONBLOCKING {
    const double* eff = &str_eff_[static_cast<std::size_t>(r.first_string) * kMaxBankPorts];
    constexpr auto stride = static_cast<std::size_t>(kMaxBankPorts);
    switch (r.ports) {
      case 1:
        r.layout->template apply_run<1, Audit>(r.first_segment, r.count, eff, stride, delta_of, nullptr);
        break;
      case 2:
        r.layout->template apply_run<2, Audit>(r.first_segment, r.count, eff, stride, delta_of, nullptr);
        break;
      case 3:
        r.layout->template apply_run<3, Audit>(r.first_segment, r.count, eff, stride, delta_of, nullptr);
        break;
      default:
        r.layout->template apply_run<4, Audit>(r.first_segment, r.count, eff, stride, delta_of, nullptr);
        break;
    }
  }

  template <bool Audit>
  void free_phase() noexcept PM_NONBLOCKING {
    for (int b = 0; b < n_banks_; ++b)
      banks_[static_cast<std::size_t>(b)]->free_pass(&bank_ext_[static_cast<std::size_t>(b) * kMaxBankPorts]);
    for (int g = 0; g < n_hport_; ++g) R0H_[static_cast<std::size_t>(g)] = 0.0;
    for (int s = 0; s < n_strings_;) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.run >= 0) {  // a run starts here (runs cover consecutive strings)
        const RunSlot& r = runs_[static_cast<std::size_t>(ss.run)];
        run_free<Audit>(r);
        s += r.count;
        continue;
      }
      if (ss.sub >= 0) {  // R0^(K), set by substep_begin, loads the host in string order
        add_free_reaction(ss);
        ++s;
        continue;
      }
      CBString<T>* str = ss.s;
      // ext efforts only on interior ports; the beta slot stays zero.
      double* ext = &str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts];
      ext[str->beta_port()] = 0.0;
      str->bank().free_pass(ext);
      // The dashpot's free terms as its effort's: dash_port, on its DashSlot's record.
      str->hybrid_free_with(ss.dash_port,
                            ss.dash_port >= 0 ? dslots_[static_cast<std::size_t>(s)].dash : nullptr);
      add_free_reaction(ss);
      ++s;
    }
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      f_start_[static_cast<std::size_t>(p)] =
          ps.kind == 0 ? banks_[static_cast<std::size_t>(ps.owner)]->flow_now(ps.port)
                       : strings_[static_cast<std::size_t>(ps.owner)].s->flow_now(ps.port);
    }
  }

  void host_free_phase() noexcept PM_NONBLOCKING {
    // R0H, the strings' free reactions on their host ports, was summed in string order by
    // free_phase.
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(hs.bank)];
      for (int i = 0; i < hs.count; ++i) {
        const int port = host_port_list_[static_cast<std::size_t>(hs.first + i)];
        rhs_h_[static_cast<std::size_t>(hs.first + i)] = bank.flow_free(port) - bank.flow_now(port);
      }
      // delta0 = M (f_free - f) - MY R0H with M = I - MY Z_H (build_hosts):
      //   delta0 = rhs - MY c,   c_j = Z_j rhs_j + R0H_j,
      // one product with MY instead of two. c_j is zero off the loaded rows (Z_j = 0, and the
      // strings there have weight 0), so only the loaded columns j < loaded enter. Column by
      // column, the rows independent accumulators (MY is symmetric to the bit, so its row j is
      // its column j): row i starts at rhs_i and, for j = 0, 1, ..., loaded - 1, subtracts
      // MY_ij c_j, c_j = fmadd(Z_j, rhs_j, R0H_j); each one multiply-add as column_update
      // says. tests/cpp/test_cluster.cpp pins this against a reference sum. It is the arithmetic
      // of a scalar row-by-row loop, not necessarily that of a compiled one: a compiler may
      // vectorize a row's sum as an ordered reduction that rounds the products separately
      // (see apply_phase).
      const auto f = static_cast<std::size_t>(hs.first);
      double* const d = delta0_.data() + hs.first;
      for (int i = 0; i < hs.count; ++i) d[i] = rhs_h_[f + static_cast<std::size_t>(i)];
      for (int j = 0; j < hs.loaded; ++j) {
        const auto g = f + static_cast<std::size_t>(j);
        column_update(hs.count, d, &MY_[hh(hs.first + j, hs.first)], -fmadd(ZH_[g], rhs_h_[g], R0H_[g]));
      }
    }
    // Free solver-port flows.
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      double phi = 0.0;
      if (ps.kind == 0) {
        const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(ps.owner)];
        phi = ps.hidx >= 0 ? bank.flow_now(ps.port) + delta0_[static_cast<std::size_t>(ps.hidx)]
                           : bank.flow_free(ps.port);
      } else {
        const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
        phi = ss.s->ftilde(ps.port);
        if (ss.hidx >= 0)
          phi = fmadd(-(ss.s->G(ps.port) * ss.w), delta0_[static_cast<std::size_t>(ss.hidx)], phi);
      }
      phi_[static_cast<std::size_t>(p)] = phi;
    }
  }

  void solve_phase() noexcept PM_NONBLOCKING {
    const int J = n_junctions_;
    // Linear junctions with contact forces zero: lambda0 = A^-1 (C phi - r).
    for (int j = 0; j < J; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      const double cphi = row_dot(js.first, js.count, phi_);
      const double frel = row_dot(js.first, js.count, f_start_);
      frel_[static_cast<std::size_t>(j)] = frel;
      const double r = js.kind == JunctionKind::spring_damper ? -(js.k * js.x / js.g + frel) : 0.0;
      rhs_j_[static_cast<std::size_t>(j)] = cphi - r;
    }
    if (J > 0) la::cholesky_solve(A_.data(), J, rhs_j_.data());
    for (int j = 0; j < J; ++j) lambda_[static_cast<std::size_t>(j)] = rhs_j_[static_cast<std::size_t>(j)];

    solve_contacts();

    // Solver-port efforts.
    for (int p = 0; p < n_ports_; ++p) e_S_[static_cast<std::size_t>(p)] = 0.0;
    for (int j = 0; j < J; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      double lam = lambda_[static_cast<std::size_t>(j)];
      for (int c = 0; c < n_contacts_; ++c)
        lam = fmadd(
            -K_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)],
            F_[static_cast<std::size_t>(c)], lam);
      lambda_[static_cast<std::size_t>(j)] = lam;
      for (int t = 0; t < js.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(js.first + t)];
        e_S_[static_cast<std::size_t>(tm.port)] =
            fmadd(-tm.coeff, lam, e_S_[static_cast<std::size_t>(tm.port)]);
      }
    }
    for (int c = 0; c < n_contacts_; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      const double F = F_[static_cast<std::size_t>(c)];
      if (F == 0.0) continue;
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
        e_S_[static_cast<std::size_t>(tm.port)] =
            fmadd(-tm.coeff, F, e_S_[static_cast<std::size_t>(tm.port)]);
      }
    }
  }

  // ---- Hunt-Crossley contacts (ADR-0001 section 5.4)
  //
  // Every contact satisfies F_c = Phi_c(d_c, x_c(F)) with x(F) = d + dd_free - (T/2) B F:
  // a contact that is open and cannot close has F_c = 0 = Phi_c exactly. One contact: the
  // safeguarded scalar Newton with its passive fallback, retried when it misses
  // (contact_update_retried). Several: scalar solves (Gauss-Seidel updates) for the contacts
  // whose warm start is poor, then a joint safeguarded Newton on the live contacts, judged on
  // the joint residual G_c = F_c - Phi_c(x_c(F)) with every contact's final force. If that
  // fails: with one live contact its scalar bracket end, otherwise a fallback force whose
  // passivity is checked (contact_fallback).

  static constexpr double kContactRelTol = 1e-9;   ///< DESIGN.md: relative tolerance 1e-9
  static constexpr double kContactWarmTol = 1e-3;  ///< warm-start residual that asks for a scalar solve
  /// A sub-stepped group's run is accepted before its last run only if its superposed laws hold
  /// to this relative tolerance (cluster_substep.hpp, substep_accepted): a run accepted at 5.4's
  /// 1e-9 leaves force errors up to 1e-9 that a rerun from the solved flow polishes away (K = 1
  /// then renders ADR-0001's step to 1e-12, ADR-0002 9.4); the last run is judged at 1e-9.
  static constexpr double kSubstepRelTol = 1e-12;
  /// Iterations of a scalar solve (DESIGN.md: at most 6).
  static constexpr int kScalarIterations = 6;
  /// Further iterations for a missed scalar solve of a lone contact, which continues from
  /// its bracket and next iterate (contact_update_retried). The M2 key needs up to 13 in all,
  /// 7 of them here (a re-contact at the 100 m/s cap on lambda = 1 s/m felt; with 6, 42 of
  /// 8 448 restrikes during contact at 22.05 kHz failed), and keys with felt exponents of 4-7
  /// up to 16-24, with the restart. Only a missed step pays for them.
  static constexpr int kRetryIterations = 12;
  /// Joint residual evaluations (trial points) before the step counts as failed and takes
  /// the fallback. 8 cut off joint Newtons one step short of quadratic convergence (three
  /// walls on a 10 mg port: 4 799 failed steps in 1 s, 0 with 16), and the freeze then
  /// replaced a nearly exact force split with a very different one. Only failing steps pay
  /// for the larger budget: a converged step stops at its first acceptable evaluation.
  static constexpr int kJointEvaluations = 16;
  /// The joint Newton's backtracking cuts the step length by 4 instead of 2 after a trial point
  /// whose merit is above this many times the current one, or 10 times this after the full
  /// Newton step (joint_newton).
  static constexpr double kMeritJump = 1e3;
  /// The fallback's Gauss-Seidel sweeps at most (contact_fallback); each is checked, and the
  /// first that passes is taken. Damped stiff chains of 1 mg bodies need up to 8 (with 4, six
  /// such chains stayed locked in the freeze's period-2 orbit; 16 found no more).
  static constexpr int kFallbackSweeps = 8;
  /// The fallback's passivity check: a candidate passes if no contact's predicted work is
  /// below -kPassiveTol of the step's energy scale (passivity_margin), 1000 times tighter
  /// than T4's per-contact double check of -1e-9 of the audit's step scale, which bounds that
  /// scale. It judges the motion the solver predicts, in double: the prediction's rounding
  /// (amplified by junctions), float banks, and steps whose gross work dwarfs the stored
  /// energy escape it (ADR-0001 5.4, with what each did in the passivity fuzz).
  static constexpr double kPassiveTol = 1e-12;
  /// The freeze's and the glue's refinement steps at most (freeze_refine).
  static constexpr int kFreezeRefinements = 3;
  /// -kNoMargin: the margin of a candidate whose predicted work is not finite.
  static constexpr double kNoMargin = std::numeric_limits<double>::infinity();
  /// Freeze fallback: regularization of the unit-diagonal (scaled) LCP matrix, E_cc = reg_c
  /// B_cc with reg_c = 1e-12 unless the row's amplification asks for more (freeze_setup).
  /// Floor: la::cholesky_factor refuses pivots below 1e-13 of the diagonal, and with B
  /// singular the smallest pivot is about reg. Before refinement a closed contact compresses
  /// by (T/2) E_cc F, and its work is off by up to reg (T/2) B_cc F F_el, about 2 reg
  /// ((a + 1) kappa / a)^1/2 of the step's energy scale; the refinement takes it out where
  /// the basic block is well conditioned, and the passivity check catches the rest.
  static constexpr double kFreezeReg = 1e-12;
  /// Freeze fallback: complementarity tolerance, relative to each row's magnitudes (plus the
  /// regularization's own scale, lcp_least_index).
  static constexpr double kFreezeTol = 1e-12;
  /// A contact whose B_cc is below this fraction of its row's own admittance C_c Y C_c^T is
  /// held by rigid junctions: its force cannot move it, and the freeze leaves it its law.
  static constexpr double kFreezeRigid = 1e-9;

  static bool spring_damper_ok(double stiffness_n_m, double damping_kg_s) noexcept {
    return std::isfinite(stiffness_n_m) && std::isfinite(damping_kg_s) && stiffness_n_m >= 0.0 &&
           damping_kg_s >= 0.0 && stiffness_n_m + damping_kg_s > 0.0;
  }

  // B(c, d): the stored entry while it is up to date (contact c's or d's row is, or c's
  // diagonal), else evaluated on demand (refresh_solver_blocks): the same number either way.
  [[nodiscard]] double contact_b(int c, int d) const noexcept PM_NONBLOCKING {
    if (n_stale_rows_ == 0)
      return Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(n_contacts_) +
                 static_cast<std::size_t>(d)];
    const std::uint8_t vc = cvalid_[static_cast<std::size_t>(c)];
    const bool stored = c == d ? vc != 0 : ((vc | cvalid_[static_cast<std::size_t>(d)]) & kRowValid) != 0;
    return stored ? Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(n_contacts_) +
                        static_cast<std::size_t>(d)]
                  : contact_b_eval(c, d);
  }

  /// Free compression increment of contact c with every other contact's force in F held.
  [[nodiscard]] double contact_increment(int c, std::span<const double> F) const noexcept PM_NONBLOCKING {
    double ddf = ddf_[static_cast<std::size_t>(c)];
    // A zero force adds nothing (up to the sign of a zero sum), and its entry is not read: the
    // contacts that cannot close cost nothing here.
    for (int d = 0; d < n_contacts_; ++d) {
      const double Fd = F[static_cast<std::size_t>(d)];
      if (d != c && Fd != 0.0) ddf = fmadd(-(0.5 * T_ * contact_b(c, d)), Fd, ddf);
    }
    return ddf;
  }

  [[nodiscard]] int iteration_cap(int max_iter) const noexcept PM_NONBLOCKING {
    return scalar_iteration_limit_ > 0 && scalar_iteration_limit_ < max_iter ? scalar_iteration_limit_
                                                                             : max_iter;
  }

  /// One Gauss-Seidel update: the scalar solve of contact c with the other forces held, in
  /// at most max_iter iterations. Leaves the scalar solve's flag in state.converged (the
  /// step's outcome replaces it). A missed solve writes where it stopped into *resume, when
  /// given. Returns whether the solve converged.
  bool contact_update(int c, int max_iter = kScalarIterations,
                      ContactResume* resume = nullptr) noexcept PM_NONBLOCKING {
    ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    const double ddf = contact_increment(c, F_);
    double& F = F_[static_cast<std::size_t>(c)];
    if (cs.d <= 0.0 && cs.d + ddf <= 0.0) {  // open and cannot close: F = 0 exactly
      F = 0.0;
      cs.state.converged = true;
      return true;
    }
    const ContactSolve sol = solve_contact(cs.law, cs.d, ddf, 0.5 * T_ * contact_b(c, c), T_, F,
                                           iteration_cap(max_iter), kContactRelTol, resume);
    cs.state.converged = sol.converged;
    cs.state.iterations += sol.iterations;
    newton_iterations_ += static_cast<std::uint64_t>(sol.iterations);
    law_evaluations_ += static_cast<std::uint64_t>(sol.evaluations);
    F = sol.force;
    return sol.converged;
  }

  /// Continue contact c's missed scalar solve from where it stopped (`from`; the other
  /// forces unchanged since) for at most max_iter more iterations.
  void contact_resume(int c, const ContactResume& from, int max_iter) noexcept PM_NONBLOCKING {
    ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    const ContactSolve sol =
        solve_contact_resume(cs.law, cs.d, contact_increment(c, F_), 0.5 * T_ * contact_b(c, c), T_, from,
                             iteration_cap(max_iter), kContactRelTol);
    const int added = sol.iterations - from.iterations;
    cs.state.converged = sol.converged;
    cs.state.iterations += added;
    newton_iterations_ += static_cast<std::uint64_t>(added);
    law_evaluations_ += static_cast<std::uint64_t>(sol.evaluations);
    F_[static_cast<std::size_t>(c)] = sol.force;
  }

  /// The scalar solve of contact c with the other forces held, retried when it misses: it
  /// continues from its bracket and next iterate for kRetryIterations more, and if that
  /// misses too, a fresh solve starts from the passive bracket end (kScalarIterations).
  /// The continuation is for a fast closure, which converges only linearly from the secant
  /// start (7-12 iterations in all for 50-100 m/s throws on the M2 key at 11-22 kHz, 13 for a
  /// re-contact at the 100 m/s cap on lambda = 1 s/m felt; kRetryIterations); the
  /// fresh start is for a contact that releases within about 1e-11 m of x = 0 at the end of
  /// the step, where Newton steps leave the bracket and the iterates bisect toward a root
  /// that lies within rounding of the passive bracket end. Leaves the outcome in
  /// state.converged. A converged first solve costs nothing more.
  void contact_update_retried(int c) noexcept PM_NONBLOCKING {
    ContactResume where;
    if (contact_update(c, kScalarIterations, &where)) return;
    contact_resume(c, where, kRetryIterations);
    if (!contacts_[static_cast<std::size_t>(c)].state.converged) contact_update(c);
  }

  struct JointResidual {
    double merit = 0.0;  ///< sum of G_c^2
    int live = 0;        ///< contacts with F > 0 or Phi > 0
    int last_live = -1;  ///< one of them
    bool ok = true;      ///< every |G_c| within tolerance
  };

  /// G_c = F_c - Phi_c(x_c(F)) and Phi_c' for every contact: what the Newton step solves with
  /// (joint_step). The tolerance is rel_tol F_c, plus the rounding of x_c times Phi_c' (it
  /// matters only for a tiny force sharing ports with large ones); the merit and the
  /// tolerance use G and Phi' as defined. One exception for the step: a contact clamped by its
  /// damping (Phi = 0 where F_el > 0) whose force misses its tolerance gets the law's linear
  /// extension past the clamp boundary x_cl = d - T k / c, the residual F_c - F_el (c/k) / T
  /// (x_c - x_cl) and the slope F_el (c/k) / T: with Phi' = 0 the step sent its force to zero
  /// (ADR-0001 5.4). It does so only where that extension's root, with the other forces held,
  /// is a positive force: where the damping factor is positive at x0 = x_c + (T/2) B_cc F_c,
  /// the contact's end compression without its own force. Elsewhere the scalar root is F_c = 0
  /// (Phi clamped there too), and Phi' = 0 steps right to it; the extension's step went far
  /// below zero, the projection cut it off there, and the other contacts moved as if it had not
  /// (a force of 1e-17 N that the LU's rounding left beside two of 3.8 N: they overshot by 1.3%
  /// and the line search used up the evaluations).
  JointResidual joint_residual(std::span<const double> F, std::span<double> G,
                               std::span<double> dphi) const noexcept PM_NONBLOCKING {
    JointResidual jr;
    for (int c = 0; c < n_contacts_; ++c) {
      const auto cu = static_cast<std::size_t>(c);
      const ContactSlot& cs = contacts_[cu];
      double x = cs.d + ddf_[cu];
      double x_scale = std::fabs(cs.d) + std::fabs(ddf_[cu]);
      for (int d = 0; d < n_contacts_; ++d) {
        const double Fd = F[static_cast<std::size_t>(d)];
        if (Fd == 0.0) continue;  // adds nothing (up to the sign of a zero x); entry not read
        const double dx = 0.5 * T_ * contact_b(c, d) * Fd;
        x -= dx;
        x_scale += std::fabs(dx);
      }
      ContactLaw::Eval ev;
      if (cs.d > 0.0 || x > 0.0) {
        ev = cs.law.eval(cs.d, x, T_);
        ++law_evaluations_;
      }
      const double g = F[cu] - ev.phi;
      G[cu] = g;
      dphi[cu] = ev.dphi;
      if (F[cu] > 0.0 || ev.phi > 0.0) {
        ++jr.live;
        jr.last_live = c;
      }
      jr.merit = fmadd(g, g, jr.merit);
      const double tol = fmadd(kContactRelTol, std::fmax(std::fabs(F[cu]), kContactTinyForce),
                               8.0 * kContactEps * ev.dphi * x_scale);
      if (!(std::fabs(g) <= tol)) {
        jr.ok = false;
        const double lam = cs.law.c / cs.law.k;
        if (ev.phi == 0.0 && ev.fe > 0.0 && cs.law.c > 0.0 &&
            1.0 + lam * (fmadd(0.5 * T_ * contact_b(c, c), F[cu], x) - cs.d) / T_ > 0.0) {
          // Clamped by its damping (the factor 1 + (c/k)(x - d)/T <= 0) by its own force: the
          // step uses the linear extension F_el (c/k) / T (x - x_cl) = F_el times the factor, as
          // the scalar solve's step from the clamp boundary does.
          G[cu] = fmadd(-ev.fe, 1.0 + lam * (x - cs.d) / T_, F[cu]);
          dphi[cu] = ev.fe * lam / T_;
        }
      }
    }
    return jr;
  }

  /// The joint Newton step on the live contacts at F_, from cg_ and cdphi_ (joint_residual's,
  /// with the clamp boundary's for a contact clamped by its damping):
  /// (I + diag(Phi') (T/2) B_AA) step = -G_A, which is nonsingular because B is PSD and
  /// Phi' >= 0; LU with partial pivoting. A contact is live if F > 0 or Phi > 0 here, or if
  /// it was live at an earlier evaluation of this step (clive_): a contact at its activation
  /// boundary would otherwise leave and rejoin the set from one evaluation to the next. Live
  /// indices go to cidx_, the step to cstep_. Returns the number of live contacts, or -1 if
  /// the step is not finite.
  int joint_step() noexcept PM_NONBLOCKING {
    int m = 0;
    for (int c = 0; c < n_contacts_; ++c) {
      const auto cu = static_cast<std::size_t>(c);
      if (F_[cu] > 0.0 || cg_[cu] < 0.0) clive_[cu] = 1;
      if (clive_[cu] != 0) cidx_[static_cast<std::size_t>(m++)] = c;
    }
    if (m == 0) return 0;
    const auto mu = static_cast<std::size_t>(m);
    for (std::size_t i = 0; i < mu; ++i) {
      const int ci = cidx_[i];
      const double s = 0.5 * T_ * cdphi_[static_cast<std::size_t>(ci)];
      for (std::size_t j = 0; j < mu; ++j)
        cjac_[i * mu + j] = fmadd(s, contact_b(ci, cidx_[j]), i == j ? 1.0 : 0.0);
      cstep_[i] = -cg_[static_cast<std::size_t>(ci)];
    }
    if (!la::lu_factor(cjac_.data(), m, cpiv_.data())) return -1;
    la::lu_solve(cjac_.data(), cpiv_.data(), m, cstep_.data());
    for (std::size_t i = 0; i < mu; ++i)
      if (!std::isfinite(cstep_[i])) return -1;
    return m;
  }

  /// What the joint Newton leaves in F_.
  enum class JointOutcome : std::uint8_t {
    converged,  ///< the joint residual met the tolerance (forces polished, unless one was live)
    passive,    ///< one live contact whose scalar solve missed, and so does the joint residual:
                ///< its passive bracket end stands
    failed,     ///< evaluations exhausted, a Newton step not finite, or a scalar root the joint
                ///< residual does not confirm
  };

  /// One more Newton step from forces that met the joint tolerance, from that evaluated
  /// point (cg_, cdphi_ at F_), as the scalar solve's last step does, so the residual left
  /// in the energy balance is second order. None if the step is not finite.
  void joint_polish() noexcept PM_NONBLOCKING {
    const int m = joint_step();
    for (int i = 0; i < m; ++i) {
      const auto ci = static_cast<std::size_t>(cidx_[static_cast<std::size_t>(i)]);
      F_[ci] = std::fmax(0.0, F_[ci] + cstep_[static_cast<std::size_t>(i)]);
    }
  }

  /// Joint safeguarded Newton from F_, with jr, cg_ and cdphi_ at F_: Armijo backtracking
  /// on the sum of squared residuals with projection onto F >= 0, at most kJointEvaluations
  /// trial points. A rejected trial point halves the step length, or quarters it if its merit
  /// is above kMeritJump times the current one (10 kMeritJump after the full step): at
  /// simultaneous fast onsets of unison contacts the gate leaves the first ones carrying nearly
  /// the whole load, released once all forces act, and the Newton accepted t = 1/8 three times
  /// in a row, at 4 evaluations each. The scalar solve (retried, with its passive fallback)
  /// when one contact is live. Once the joint
  /// residual meets the tolerance the forces are polished (joint_polish). With one live contact
  /// the scalar problem is the joint one, and the joint residual decides: converged if it meets
  /// the tolerance (also at a missed scalar solve's passive end, as with one contact);
  /// otherwise passive if the scalar solve missed (its bracket end is passive, and every other
  /// contact has F = Phi = 0, so does no work), and failed if the scalar solve claims a root
  /// that the joint residual does not confirm. Failed also when the evaluations run out or a
  /// Newton step is not finite: the forces are then not passive, and the caller replaces them
  /// (contact_fallback).
  JointOutcome joint_newton(JointResidual jr) noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    int evals = 0;
    for (;;) {
      if (jr.ok) {
        joint_polish();
        return JointOutcome::converged;
      }
      if (evals >= kJointEvaluations) return JointOutcome::failed;
      const int m = joint_step();
      // No live contact means every G is 0 and jr.ok; it is not only if G is not finite. A
      // Newton step that is not finite (m = -1) ends the Newton: the fallback's Gauss-Seidel
      // sweeps, bounded on their own, take over (a sweep here, counted as one evaluation,
      // let one step run 16 sweeps of up to 9 C law evaluations each).
      if (m <= 0) return JointOutcome::failed;
      if (m == 1) {
        // One live contact: the scalar problem, solved and retried as with one contact.
        const int c1 = cidx_[0];
        contact_update_retried(c1);
        ++evals;
        const bool scalar_ok = contacts_[static_cast<std::size_t>(c1)].state.converged;
        jr = joint_residual(F_, cg_, cdphi_);
        if (jr.live == 1 && jr.last_live == c1) {
          if (jr.ok) return JointOutcome::converged;  // also a missed solve's passive end within it
          return scalar_ok ? JointOutcome::failed : JointOutcome::passive;
        }
        continue;
      }
      const auto mu = static_cast<std::size_t>(m);
      double t = 1.0;
      bool accepted = false;
      while (!accepted && evals < kJointEvaluations) {
        ++evals;
        for (int c = 0; c < C; ++c) cscr_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
        for (std::size_t i = 0; i < mu; ++i) {
          const auto ci = static_cast<std::size_t>(cidx_[i]);
          cscr_[ci] = std::fmax(0.0, fmadd(t, cstep_[i], F_[ci]));
          ++contacts_[ci].state.iterations;
        }
        newton_iterations_ += static_cast<std::uint64_t>(m);
        const JointResidual trial = joint_residual(cscr_, cg2_, cdphi2_);
        if (trial.ok || trial.merit <= fmadd(-2e-4, t, 1.0) * jr.merit) {
          for (int c = 0; c < C; ++c) F_[static_cast<std::size_t>(c)] = cscr_[static_cast<std::size_t>(c)];
          std::swap(cg_, cg2_);
          std::swap(cdphi_, cdphi2_);
          jr = trial;
          accepted = true;
        }
        // A trial far worse than the current point went past a kink of a law: a contact the
        // linear model holds at Phi = 0 (released, or clamped by its damping) ends deep in
        // compression, where the merit grows like a high power of t, and halving spends
        // evaluations on points nearly as bad (ADR-0001 5.4). After the full step the bar is
        // 10 times higher: a full step that overshoots 1e3-1e4-fold is mostly halved into an
        // accepted point (93 of 124 times on two walls on a 16 mg body).
        const double jump = t < 1.0 ? kMeritJump : 10.0 * kMeritJump;
        t *= trial.merit > jump * jr.merit ? 0.25 : 0.5;
      }
      if (!accepted) return JointOutcome::failed;  // the line search used up the evaluations
    }
  }

  // ---- Fallback for a failed multi-contact solve (ADR-0001 5.4)
  //
  // When the joint Newton fails, the forces it leaves are not passive. Candidates replace
  // them, each checked by predicting every contact's work w_c = F_c dd_c - (V(d_c + dd_c) -
  // V(d_c)) at the motion the forces cause, dd = dd_free - (T/2) B F (passivity_margin):
  //   1. Gauss-Seidel sweeps from the Newton's forces, at most kFallbackSweeps: each
  //      contact's scalar solve with the others held, in turn. If the sweeps meet the joint
  //      tolerance the step converged after all. Otherwise their forces are taken if every
  //      contact is passive within kPassiveTol: they keep the laws' damping, so damped stiff
  //      chains settle (the freeze, which dissipates nothing, locked them into a period-2
  //      orbit of the trapezoidal rule).
  //   2. The freeze (freeze_lcp): every closed contact held, every open one stopped at x = 0.
  //   3. The glue (freeze_glue): every contact held, dd = 0, whatever the sign of its force.
  //   4. If no candidate passes, the one whose worst contact does the least negative work.
  // The step counts as failed whichever it takes.
  //
  // The freeze solves the linear complementarity problem over all contacts
  //   F >= 0,   w = (g - dd_free) + (T/2)(B + E) F >= 0,   F . w = 0,
  // with g_c = max(0, -d_c) (an open contact's gap; 0 for a closed one) and E a diagonal
  // regularization. With dd = dd_free - (T/2) B F, a contact with F > 0 ends the step at
  // dd = g + (T/2) E F: a closed one stops compressing, an open one stops at x = 0; one with
  // F = 0 has dd <= g: it releases, or stays open. So every contact's actual work
  // F dd - (V(d+) - V(d)) is >= 0, up to (T/2) E F (F - F_el) on a closed one, which the
  // refinement removes. B can be singular (unison strings on one hammer, walls on one port):
  // E makes the matrix positive definite. The LCP runs on the unit-diagonal scaling
  // M = S (T/2)(B + E) S with S = diag((T/2) B_cc)^-1/2 and E_cc = reg_c B_cc, reg_c =
  // kFreezeReg, raised for a row where junctions cancel most of its own admittance
  // C_c Y C_c^T and so amplify B's rounding. A contact held by rigid junctions (B_cc below
  // 1e-9 of its row's own admittance: no force moves it, and a freeze force for it would be
  // unbounded) is left out and keeps its law: a scalar solve with the others' frozen forces,
  // passive on its own, which moves another contact d by at most (B_cc B_dd)^1/2 (T/2) F_c
  // (B is PSD).

  /// The smallest predicted work of a contact under the forces in F_, over the step's energy
  /// scale S: min_c w_c / S, with w_c = (F_c - F_el(d_c, d_c + dd_c)) dd_c = F_c dd_c -
  /// (V(d_c + dd_c) - V(d_c)) (discrete gradient) and dd = dd_free - (T/2) B F. S is a lower
  /// bound of the audit's step scale: the contacts' stored energy before (v_start) and after,
  /// and the gross work at the bank ports whose effort is the solver's alone
  /// (gross_lower_bound). -inf if anything is not finite.
  [[nodiscard]] double passivity_margin(double v_start) noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    const double h = 0.5 * T_;
    double w_min = 0.0;
    double v_end = 0.0;
    bool finite = true;
    for (int c = 0; c < C; ++c) {
      const auto cu = static_cast<std::size_t>(c);
      const ContactSlot& cs = contacts_[cu];
      const double dd = fmadd(-(h * contact_b(c, c)), F_[cu], contact_increment(c, F_));
      const double d1 = cs.d + dd;
      double fe = 0.0;
      double dfe = 0.0;
      cs.law.elastic(cs.d, d1, fe, dfe);
      const double w = (F_[cu] - fe) * dd;
      finite = finite && std::isfinite(w);
      w_min = c == 0 ? w : std::fmin(w_min, w);
      v_end += cs.law.potential(d1);
    }
    law_evaluations_ += 2U * static_cast<std::uint64_t>(C);  // elastic and potential per contact
    const double scale = std::fmax(std::fmax(v_start, v_end), gross_lower_bound());
    if (!finite || !std::isfinite(scale)) return -kNoMargin;
    if (!(scale > 0.0)) return w_min >= 0.0 ? 0.0 : -kNoMargin;
    return w_min / scale;
  }

  /// A lower bound of the audit's gross work T sum |e| max(|f_now|, |f_free|, |f_end|) for
  /// the forces in F_: the solver efforts e = -C_L^T lambda - C_C^T F, lambda = lambda0 - K F,
  /// summed at each bank port that is not a host port (whose effort is the solver's alone),
  /// times max(|f_now|, |f_free|) there.
  [[nodiscard]] double gross_lower_bound() noexcept PM_NONBLOCKING {
    const int P = n_ports_;
    const int J = n_junctions_;
    const int C = n_contacts_;
    for (int p = 0; p < P; ++p) fb_eff_[static_cast<std::size_t>(p)] = 0.0;
    for (int j = 0; j < J; ++j) {
      double lam = lambda_[static_cast<std::size_t>(j)];  // lambda0 during the contact solve
      for (int c = 0; c < C; ++c)
        lam = fmadd(
            -K_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)],
            F_[static_cast<std::size_t>(c)], lam);
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      for (int t = 0; t < js.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(js.first + t)];
        fb_eff_[static_cast<std::size_t>(tm.port)] =
            fmadd(-tm.coeff, lam, fb_eff_[static_cast<std::size_t>(tm.port)]);
      }
    }
    for (int c = 0; c < C; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
        fb_eff_[static_cast<std::size_t>(tm.port)] =
            fmadd(-tm.coeff, F_[static_cast<std::size_t>(c)], fb_eff_[static_cast<std::size_t>(tm.port)]);
      }
    }
    for (int p = 0; p < P; ++p) {
      const int r = gport_[static_cast<std::size_t>(p)];
      if (r >= 0 && r != p) fb_eff_[static_cast<std::size_t>(r)] += fb_eff_[static_cast<std::size_t>(p)];
    }
    double g = 0.0;
    for (int p = 0; p < P; ++p) {
      const auto pu = static_cast<std::size_t>(p);
      if (gport_[pu] == p)
        g = fmadd(T_ * std::fabs(fb_eff_[pu]), std::fmax(std::fabs(f_start_[pu]), std::fabs(phi_[pu])), g);
    }
    return g;
  }

  /// The scaled freeze matrix M = S (T/2)(B + E) S over the n free contacts in cidx_, into
  /// fz_M_ (leading dimension n): a unit diagonal plus each row's regularization fz_reg_.
  void freeze_matrix(int n) noexcept PM_NONBLOCKING {
    const double h = 0.5 * T_;
    const auto nu = static_cast<std::size_t>(n);
    for (std::size_t i = 0; i < nu; ++i) {
      const int ci = cidx_[i];
      const double si = fz_s_[static_cast<std::size_t>(ci)];
      for (std::size_t j = 0; j < nu; ++j) {
        const int cj = cidx_[j];
        fz_M_[i * nu + j] =
            i == j ? 1.0 + fz_reg_[i] : si * h * contact_b(ci, cj) * fz_s_[static_cast<std::size_t>(cj)];
      }
    }
  }

  /// The freeze's and the glue's setup, with every force in F_ zeroed: scales, scaled gaps,
  /// regularization and rigid rows (the free contacts' indices go to cidx_), and the scaled
  /// matrix (fz_M_), which must factor (positive definite; checked in cjac_). Each free row's
  /// regularization is kFreezeReg, or 16 n eps times its amplification C_c Y C_c^T / B_cc where
  /// that is larger: the rounding of B, a few eps of the rows' own admittances, is scaled up
  /// by it, and a row with reg_c >= n eps amp_c covers its share (Gershgorin on the scaled
  /// rounding). If the matrix does not factor, every reg goes up by 1e3, at most 3 times.
  /// Returns the number n of free contacts, or -1 if it never factors (B not positive
  /// semidefinite even to 1e-3 of its scaled diagonal: only from non-finite state).
  int freeze_setup() noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    const double h = 0.5 * T_;
    int n = 0;
    for (int c = 0; c < C; ++c) {
      const auto cu = static_cast<std::size_t>(c);
      const ContactSlot& cs = contacts_[cu];
      const double b = contact_b(c, c);
      const double y = row_y_row(cs.first, cs.count, cs.first, cs.count);
      F_[cu] = 0.0;
      fz_rigid_[cu] = b > kFreezeRigid * y ? 0 : 1;
      if (fz_rigid_[cu] != 0) continue;
      const auto i = static_cast<std::size_t>(n++);
      fz_s_[cu] = 1.0 / std::sqrt(h * b);
      fz_q_[i] = fz_s_[cu] * (std::fmax(0.0, -cs.d) - ddf_[cu]);
      fz_reg_[i] = y / b;  // the amplification, for now
      cidx_[i] = c;
    }
    const auto nu = static_cast<std::size_t>(n);
    for (std::size_t i = 0; i < nu; ++i)
      fz_reg_[i] = std::fmax(kFreezeReg, 16.0 * static_cast<double>(n) * kContactEps * fz_reg_[i]);
    for (int attempt = 0; attempt < 4; ++attempt) {
      freeze_matrix(n);
      for (std::size_t i = 0; i < nu * nu; ++i) cjac_[i] = fz_M_[i];
      if (la::cholesky_factor(cjac_.data(), n)) return n;
      for (std::size_t i = 0; i < nu; ++i) fz_reg_[i] *= 1e3;
    }
    return -1;
  }

  /// Iterative refinement of the scaled forces fz_z_ on the positions idx[0..m) toward the
  /// unregularized equations (M - E') z = rhs on them (E' = diag(fz_reg_)), with the
  /// regularized block's Cholesky factor in cjac_ (leading dimension m): at most
  /// kFreezeRefinements steps, ending early once a step changes no force by more than eps of
  /// the largest. The regularized solve leaves equation a off by reg_a z_a: a closed contact
  /// compressing by (T/2) E F, possibly with F below F_el. Each step multiplies that by about
  /// reg over the block's eigenvalue in that direction (reg^2 after one where the block is
  /// well conditioned); a singular block's null-space part, which B annihilates (it moves
  /// nothing), does not shrink. With project, every force is projected onto z >= 0 after
  /// each step, and the next step corrects the others for one that stopped at zero (the
  /// freeze); without, forces keep any sign (the glue). A step that is not finite is not
  /// taken.
  void freeze_refine(int n, int m, const int* idx, std::span<const double> rhs,
                     bool project) noexcept PM_NONBLOCKING {
    const auto nu = static_cast<std::size_t>(n);
    const auto mu = static_cast<std::size_t>(m);
    for (int it = 0; it < kFreezeRefinements; ++it) {
      for (std::size_t a = 0; a < mu; ++a) {
        const auto ia = static_cast<std::size_t>(idx[a]);
        double rho = fmadd(fz_reg_[ia], fz_z_[ia], rhs[ia]);
        for (std::size_t b = 0; b < mu; ++b) {
          const auto ib = static_cast<std::size_t>(idx[b]);
          rho = fmadd(-fz_M_[ia * nu + ib], fz_z_[ib], rho);
        }
        cstep_[a] = rho;
      }
      la::cholesky_solve(cjac_.data(), m, cstep_.data());
      bool finite = true;
      for (std::size_t a = 0; a < mu; ++a) finite = finite && std::isfinite(cstep_[a]);
      if (!finite) return;
      double change = 0.0;
      double largest = 0.0;
      for (std::size_t a = 0; a < mu; ++a) {
        const auto ia = static_cast<std::size_t>(idx[a]);
        const double z = fz_z_[ia] + cstep_[a];
        const double z_new = project ? std::fmax(0.0, z) : z;
        change = std::fmax(change, std::fabs(z_new - fz_z_[ia]));
        largest = std::fmax(largest, std::fabs(z_new));
        fz_z_[ia] = z_new;
      }
      if (change <= kContactEps * largest) return;
    }
  }

  /// Every rigid row (freeze_setup) keeps its law: a scalar solve with the others' forces.
  void freeze_rigid_rows() noexcept PM_NONBLOCKING {
    for (int c = 0; c < n_contacts_; ++c)
      if (fz_rigid_[static_cast<std::size_t>(c)] != 0) contact_update(c);
  }

  /// The freeze force into F_, after freeze_setup (n free contacts): the regularized LCP by
  /// lcp_least_index, at most 2 n^2 + 8 pivots (or set_freeze_pivot_limit's), then the
  /// refinement on the basic set with projection, and the rigid rows' laws. False, with F_
  /// unspecified, if the LCP fails: the pivot budget runs out, a basis repeats (a cycle that
  /// only rounding makes), or a basic block does not factor. Leaves lcp_least_index's result
  /// (the pivots, or the reason it failed) in `pivots`.
  bool freeze_lcp(int n, int& pivots) noexcept PM_NONBLOCKING {
    const auto nu = static_cast<std::size_t>(n);
    const int budget = freeze_pivot_limit_ >= 0 ? freeze_pivot_limit_ : 2 * n * n + 8;
    int m = 0;
    pivots = n == 0 ? 0
                    : lcp_least_index(n, fz_M_.data(), fz_reg_.data(), fz_q_.data(), kFreezeTol, budget,
                                      fz_z_.data(), fz_basic_.data(), cpiv_.data(), m, cjac_.data(),
                                      cstep_.data());
    if (pivots < 0) return false;
    for (std::size_t i = 0; i < nu; ++i) cg2_[i] = -fz_q_[i];  // the basic equations' right-hand side
    if (m > 0) freeze_refine(n, m, cpiv_.data(), cg2_, true);
    for (std::size_t i = 0; i < nu; ++i) {
      const auto cu = static_cast<std::size_t>(cidx_[i]);
      F_[cu] = std::fmax(0.0, fz_s_[cu] * fz_z_[i]);
    }
    freeze_rigid_rows();
    return true;
  }

  /// The glue force into F_, after freeze_setup (n free contacts): (T/2)(B + E) F = dd_free
  /// on the free contacts, so every dd is about 0 and every contact's work about 0 whatever
  /// the sign of F (a glued contact may pull), refined without projection; the rigid rows
  /// keep their laws.
  void freeze_glue(int n) noexcept PM_NONBLOCKING {
    const auto nu = static_cast<std::size_t>(n);
    for (int c = 0; c < n_contacts_; ++c) F_[static_cast<std::size_t>(c)] = 0.0;
    for (std::size_t i = 0; i < nu * nu; ++i) cjac_[i] = fz_M_[i];
    (void)la::cholesky_factor(cjac_.data(), n);  // freeze_setup factored this matrix
    for (std::size_t i = 0; i < nu; ++i) {
      const auto cu = static_cast<std::size_t>(cidx_[i]);
      cpiv_[i] = static_cast<int>(i);
      cg2_[i] = fz_s_[cu] * ddf_[cu];
      fz_z_[i] = cg2_[i];
    }
    if (n > 0) {
      la::cholesky_solve(cjac_.data(), n, fz_z_.data());
      freeze_refine(n, n, cpiv_.data(), cg2_, false);
    }
    for (std::size_t i = 0; i < nu; ++i) {
      const auto cu = static_cast<std::size_t>(cidx_[i]);
      F_[cu] = fz_s_[cu] * fz_z_[i];
    }
    freeze_rigid_rows();
  }

  /// Keep the forces in F_ as the best candidate so far if their margin beats `best`.
  void fallback_keep(double margin, double& best) noexcept PM_NONBLOCKING {
    if (!(margin > best)) return;
    best = margin;
    for (int c = 0; c < n_contacts_; ++c)
      fb_best_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
  }

  /// A failed joint solve's forces: the candidates above, in order. Returns true if the
  /// Gauss-Seidel sweeps met the joint tolerance after all (the step converged).
  bool contact_fallback() noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    double v_start = 0.0;  // the contacts' stored energy before the step
    for (int c = 0; c < C; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      v_start += cs.law.potential(cs.d);
    }
    law_evaluations_ += static_cast<std::uint64_t>(C);
    double best = -kNoMargin;
    for (int s = 0; s < kFallbackSweeps; ++s) {
      for (int c = 0; c < C; ++c) contact_update(c);
      const JointResidual jr = joint_residual(F_, cg_, cdphi_);
      if (jr.ok) {
        joint_polish();
        return true;
      }
      const double margin = passivity_margin(v_start);
      if (margin >= -kPassiveTol) {
        ++contact_sweeps_;
        return false;
      }
      fallback_keep(margin, best);
    }
    if (!(best > -kNoMargin))  // a candidate even if no margin was finite: the sweeps' forces
      for (int c = 0; c < C; ++c) fb_best_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
    const int n = freeze_setup();
    if (n >= 0) {
      int pivots = 0;
      if (freeze_lcp(n, pivots)) {
        const double margin = passivity_margin(v_start);
        if (margin >= -kPassiveTol) {
          ++contact_freezes_;
          return false;
        }
        fallback_keep(margin, best);
      }
      freeze_glue(n);
      const double margin = passivity_margin(v_start);
      if (margin >= -kPassiveTol) {
        ++contact_glues_;
        return false;
      }
      fallback_keep(margin, best);
    }
    for (int c = 0; c < C; ++c) F_[static_cast<std::size_t>(c)] = fb_best_[static_cast<std::size_t>(c)];
    ++contact_unverified_;
    return false;
  }

  /// Several contacts. The joint residual at the warm start picks the contacts whose warm
  /// start is poor (onset, release, a clamp: |G| > kContactWarmTol of the force), and those
  /// get a scalar solve with the other forces held (retried), whose bracket, root-side test
  /// and log-x variable put them in the right region; F-space joint Newton would crawl
  /// there. Then the joint Newton, judged on the joint residual. True if that, or the
  /// fallback's sweeps, met the tolerance. Otherwise the forces are passive: the single live
  /// contact's bracket end, or a fallback candidate (contact_fallback).
  bool solve_coupled_contacts() noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    for (int c = 0; c < C; ++c) clive_[static_cast<std::size_t>(c)] = 0;
    JointResidual jr = joint_residual(F_, cg_, cdphi_);
    if (!jr.ok) {
      bool updated = false;
      for (int c = 0; c < C; ++c) {
        // cg_ is from the warm start: after an earlier update it is a hint, not exact.
        const auto cu = static_cast<std::size_t>(c);
        const double scale =
            std::fmax(std::fmax(std::fabs(F_[cu]), std::fabs(F_[cu] - cg_[cu])), kContactTinyForce);
        if (!(std::fabs(cg_[cu]) > kContactWarmTol * scale)) continue;
        contact_update_retried(c);
        updated = true;
      }
      if (updated) jr = joint_residual(F_, cg_, cdphi_);
    }
    const JointOutcome outcome = joint_newton(jr);
    if (outcome == JointOutcome::converged) return true;
    if (outcome == JointOutcome::passive) return false;
    return contact_fallback();
  }

  void solve_contacts() noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    const int J = n_junctions_;
    if (C == 0) return;
    bool any_can_close = false;
    for (int c = 0; c < C; ++c) {
      ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      double a = row_dot(cs.first, cs.count, phi_);
      for (int j = 0; j < J; ++j)
        a = fmadd(
            -W_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)],
            lambda_[static_cast<std::size_t>(j)], a);
      a_c_[static_cast<std::size_t>(c)] = a;
      const double rate0 = row_dot(cs.first, cs.count, f_start_);
      ddf_[static_cast<std::size_t>(c)] = 0.5 * T_ * (rate0 + a);  // free compression increment
      cs.state.iterations = 0;
      // Warm start: linear extrapolation of the last two forces (solve_contact clips it
      // into the bracket). Cold (zero) at onset, when the last force is the first of this
      // contact (F_prev2 = 0): after a restrike or a fast re-contact the root is 10-25 times
      // that small onset force, and from a cold start solve_contact takes its secant start
      // from the classified bracket instead. set_contact_compression clears the history, so
      // a restrike during contact also starts cold.
      const double extrap = (cs.F_prev > 0.0 && cs.F_prev2 > 0.0) ? fmadd(2.0, cs.F_prev, -cs.F_prev2) : 0.0;
      const bool can_close = cs.d > 0.0 || cs.d + ddf_[static_cast<std::size_t>(c)] > 0.0;
      any_can_close = any_can_close || can_close;
      // A contact that can close gets its Schur row stored (stale since a host update).
      if (can_close && (cvalid_[static_cast<std::size_t>(c)] & kRowValid) == 0) refresh_contact_row(c);
      // A group's rerun starts from its previous run's force at this sub-step (ADR-0002 6.5).
      const double warm = (warm_override_ != nullptr && warm_override_[c] > 0.0) ? warm_override_[c] : extrap;
      F_[static_cast<std::size_t>(c)] = can_close ? std::fmax(warm, 0.0) : 0.0;
      cs.state.warm_start = F_[static_cast<std::size_t>(c)];
    }
    if (!any_can_close) {  // every contact open with every force zero: F = 0 is exact
      for (int c = 0; c < C; ++c) {
        ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
        cs.state.active = false;
        cs.state.converged = true;
        cs.state.start_compression = cs.d;
        cs.state.free_increment = ddf_[static_cast<std::size_t>(c)];
        cs.state.half_T_b = 0.5 * T_ * contact_b(c, c);
      }
      return;
    }
    bool converged = true;
    if (C == 1) {
      contact_update_retried(0);
      // Judged as with several contacts, by the joint residual: a missed scalar solve whose
      // passive end meets that tolerance converged after all. The scalar step test has no
      // rounding term, and near the damping clamp the residual's rounding, Phi' times an ulp
      // of x, exceeds 1e-9 F (a fast release whose force decays through the floor).
      converged = contacts_[0].state.converged || joint_residual(F_, cg_, cdphi_).ok;
    } else {
      converged = solve_coupled_contacts();
    }
    if (!converged) ++newton_failures_;  // once per step
    // State from the final forces: the active set, the step's outcome, and each contact's
    // scalar problem given the others' final forces. (Only a glued contact can carry a
    // negative force; it counts as active, open or not.)
    for (int c = 0; c < C; ++c) {
      ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      const double ddf = contact_increment(c, F_);
      cs.state.active = F_[static_cast<std::size_t>(c)] != 0.0 || cs.d > 0.0 || cs.d + ddf > 0.0;
      cs.state.converged = cs.state.active ? converged : true;
      cs.state.start_compression = cs.d;
      cs.state.free_increment = ddf;
      cs.state.half_T_b = 0.5 * T_ * contact_b(c, c);
    }
  }

  // The host deltas of the solved efforts: delta = delta0 + M Y_H ge (apply_phase; the
  // sub-stepped path reads them after each host solve, substep_passes).
  void host_deltas() noexcept PM_NONBLOCKING {
    for (int g = 0; g < n_hport_; ++g) ge_[static_cast<std::size_t>(g)] = 0.0;
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const double e = e_S_[static_cast<std::size_t>(p)];
      if (e == 0.0) continue;
      if (ps.kind == 0 && ps.hidx >= 0) {
        ge_[static_cast<std::size_t>(ps.hidx)] += e;  // junction effort at a host port
      } else if (ps.kind == 1) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
        if (ss.hidx >= 0)
          ge_[static_cast<std::size_t>(ss.hidx)] =
              fmadd(-(ss.w * ss.s->G(ps.port)), e, ge_[static_cast<std::size_t>(ss.hidx)]);
      }
    }
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      // delta = delta0 + MY ge, column by column as in host_free_phase: row i starts at
      // delta0_i and adds d += MY_ij ge_j for the j = 0, 1, ... with ge_j != 0 (MY is
      // symmetric to the bit). A zero column would add exactly zero (up to the sign of a zero
      // row), so a step whose solver efforts reach no host row costs no product, and one with a
      // struck key's string on the bridge only its rows' columns (ADR-0002 4.5). Not
      // bit-identical to 9f54c5c, whose row loop clang vectorized for a host with 8 or more
      // ports (VF 2, interleave 4) as an in-order reduction with the products rounded
      // separately, where this form fuses each term: with nonzero ge, rows of delta differ in
      // the last bit (Cluster<double> shows it; in the float renders compared, the cast of the
      // efforts to float hid it).
      double* const d = delta_.data() + hs.first;
      for (int i = 0; i < hs.count; ++i) d[i] = delta0_[static_cast<std::size_t>(hs.first + i)];
      for (int j = 0; j < hs.count; ++j) {
        const double g = ge_[static_cast<std::size_t>(hs.first + j)];
        if (g != 0.0) column_update(hs.count, d, &MY_[hh(hs.first + j, hs.first)], g);
      }
    }
  }

  template <bool Audit>
  void apply_phase() noexcept PM_NONBLOCKING {
    // Host deltas with the solved efforts (already formed by substep_passes after its last solve).
    if (!deltas_fresh_) host_deltas();
    deltas_fresh_ = false;
    // Per-bank effort buffers start with solver-port efforts at bank ports.
    // Clear only the slots each component uses.
    for (int b = 0; b < n_banks_; ++b) {
      double* e = &bank_eff_[static_cast<std::size_t>(b) * kMaxBankPorts];
      for (int k = 0, n = banks_[static_cast<std::size_t>(b)]->ports(); k < n; ++k) e[k] = 0.0;
    }
    for (int s = 0; s < n_strings_; ++s)
      clear_interior(&str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts],
                     strings_[static_cast<std::size_t>(s)].pi);
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const double e = e_S_[static_cast<std::size_t>(p)];
      if (ps.kind == 0)
        bank_eff_[static_cast<std::size_t>(ps.owner) * kMaxBankPorts + static_cast<std::size_t>(ps.port)] +=
            e;
      else
        str_eff_[static_cast<std::size_t>(ps.owner) * kMaxBankPorts + static_cast<std::size_t>(ps.port)] += e;
    }
    // Strings, in order: delta, reaction, apply; their reactions load the hosts. Attachment is
    // decided by hidx (set by prepare), for the reaction and the boundary sync alike. A run
    // does the same for each of its strings (run_apply).
    // Read only by step<true> (maybe_unused: MSVC may flag them in step<false>, C4189).
    [[maybe_unused]] double ext_work = 0.0;
    [[maybe_unused]] double dissipated = 0.0;
    [[maybe_unused]] double gross = 0.0;
    [[maybe_unused]] double high_band = 0.0;
    [[maybe_unused]] double damper = 0.0;
    for (int s = 0; s < n_strings_;) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.run >= 0) {  // a run starts here
        const RunSlot& r = runs_[static_cast<std::size_t>(ss.run)];
        run_apply<Audit>(r);
        s += r.count;
        continue;
      }
      if (ss.sub >= 0) {  // its reaction loads the host; its group moves its modes (substep_commit)
        (void)string_reaction_step<false>(s);
        ++s;
        continue;
      }
      const double delta = string_reaction_step(s);
      ss.s->template apply_modes<Audit>(&str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts], delta);
      ++s;
    }
    if constexpr (Audit) {
      for (int s = 0; s < n_strings_; ++s) {  // in string order, as the per-bank path adds them
        if (strings_[static_cast<std::size_t>(s)].sub >= 0) continue;  // substep_commit audits its group
        const BankStepAudit& au = strings_[static_cast<std::size_t>(s)].s->bank().last_audit();
        dissipated += au.dissipated;
        ext_work += au.ext_work;
        gross += au.gross_work;
      }
    }
    for (int b = 0; b < n_banks_; ++b) {
      ModalBank<T>* bank = banks_[static_cast<std::size_t>(b)];
      bank->template apply<Audit>(&bank_eff_[static_cast<std::size_t>(b) * kMaxBankPorts]);
      if constexpr (Audit) {
        dissipated += bank->last_audit().dissipated;
        ext_work += bank->last_audit().ext_work;
        gross += bank->last_audit().gross_work;
        high_band += bank->last_audit().element_dissipated;
      }
    }
    // Boundaries follow the hosts' actual end-of-step port velocities (no drift between
    // a string's copy of v_b and its host).
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      // An unattached string keeps its boundary velocity: 0 unless a group holds it at its step's
      // mean flow (the fast side of a sub-stepped string, ADR-0002 6.2).
      const double vb1 = ss.hidx >= 0
                             ? ss.w * banks_[static_cast<std::size_t>(ss.host)]->flow_end(ss.host_port)
                             : ss.bd->v_b;
      CBString<T>::advance(*ss.bd, vb1);  // = ss.s->advance_boundary(vb1)
      if constexpr (Audit) {
        if (ss.dash_port >= 0) {  // the dashpot's T c fbar_d^2, its end flow with psi_d v_b+
          const double dd = CBString<T>::dashpot_dissipation(*dslots_[static_cast<std::size_t>(s)].dash, T_,
                                                             ss.s->flow_end(ss.dash_port));
          dissipated += dd;
          damper += dd;
        }
        gross = fmadd(T_ * std::fabs(ss.reaction), std::fmax(std::fabs(ss.vb0), std::fabs(vb1)), gross);
        // External work at interior ports includes the constraint-mode motion psi * vbar_b.
        double ext_psi = 0.0;
        for (int i = 0; i < ss.pi; ++i)
          ext_psi = fmadd(ss.s->bank().external_effort(i), ss.s->psi(i), ext_psi);
        ext_work = fmadd(T_ * ext_psi * 0.5, ss.vb0 + vb1, ext_work);
      }
    }
    // Actual end-of-step solver-port flows; junction and contact states advance with them.
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      f_end_[static_cast<std::size_t>(p)] =
          ps.kind == 0 ? banks_[static_cast<std::size_t>(ps.owner)]->flow_end(ps.port)
                       : strings_[static_cast<std::size_t>(ps.owner)].s->flow_end(ps.port);
    }
    if constexpr (Audit) {
      double worst = 0.0;
      for (int p = 0; p < n_ports_; ++p) {
        double pred = phi_[static_cast<std::size_t>(p)];
        for (int q = 0; q < n_ports_; ++q) pred = fmadd(Yc(p, q), e_S_[static_cast<std::size_t>(q)], pred);
        const double actual = f_end_[static_cast<std::size_t>(p)];
        const double scale = std::fmax(std::fabs(actual), std::fabs(phi_[static_cast<std::size_t>(p)]));
        if (scale > 0.0) worst = std::fmax(worst, std::fabs(actual - pred) / scale);
      }
      audit_.prediction_error = worst;
    }
    [[maybe_unused]] double constraint_work = 0.0;  // step<true> only
    for (int j = 0; j < n_junctions_; ++j) {
      JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      const double frel1 = row_dot(js.first, js.count, f_end_);
      const double fbar = 0.5 * (frel_[static_cast<std::size_t>(j)] + frel1);
      if (js.kind == JunctionKind::spring_damper) {
        js.x = fmadd(T_, fbar, js.x);
        if constexpr (Audit) dissipated = fmadd(T_ * js.c * fbar, fbar, dissipated);
      } else if constexpr (Audit) {
        constraint_work = fmadd(T_ * lambda_[static_cast<std::size_t>(j)], fbar, constraint_work);
      }
    }
    // Used only by step<true> (maybe_unused: MSVC may flag them in step<false>, C4189).
    [[maybe_unused]] double contact_diss = 0.0;
    [[maybe_unused]] double contact_actual = 0.0;
    [[maybe_unused]] double contact_actual_min = 0.0;
    for (int c = 0; c < n_contacts_; ++c) {
      ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      const double rate0 = row_dot(cs.first, cs.count, f_start_);
      const double rate1 = row_dot(cs.first, cs.count, f_end_);
      const double dd = 0.5 * T_ * (rate0 + rate1);
      const double F = F_[static_cast<std::size_t>(c)];
      if constexpr (Audit) {
        // The law's dissipation at the actual motion, and the actual one with the applied
        // force: F dd - (V(d+) - V(d)) = (F - F_el) dd (discrete gradient).
        const double d1 = cs.d + dd;
        const ContactLaw::Eval ev = cs.law.eval(cs.d, d1, T_);
        contact_diss = fmadd(ev.phi - ev.fe, d1 - cs.d, contact_diss);
        const double w = (F - ev.fe) * (d1 - cs.d);
        contact_actual += w;
        contact_actual_min = c == 0 ? w : std::fmin(contact_actual_min, w);
      }
      cs.d += dd;
      cs.F_prev2 = cs.F_prev;
      cs.F_prev = F;
      cs.state.force = F;
      cs.state.compression = cs.d;
      cs.state.rate = rate1;
    }
    for (int b = 0; b < n_banks_; ++b) {
      double* e = &bank_ext_[static_cast<std::size_t>(b) * kMaxBankPorts];
      for (int k = 0, n = banks_[static_cast<std::size_t>(b)]->ports(); k < n; ++k) e[k] = 0.0;
    }
    if (string_ext_pending_) {
      for (int s = 0; s < n_strings_; ++s)
        clear_interior(&str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts],
                       strings_[static_cast<std::size_t>(s)].pi);
      string_ext_pending_ = false;
    }
    if constexpr (Audit) {
      audit_.dissipated = dissipated + contact_diss;
      audit_.contact_dissipated = contact_diss;
      audit_.contact_actual_dissipated = contact_actual;
      audit_.contact_actual_dissipated_min = contact_actual_min;
      audit_.ext_work = ext_work;
      audit_.constraint_work = constraint_work;
      audit_.gross_work = gross;
      audit_.high_band_dissipated = high_band;
      audit_.damper_dissipated = damper;
    }
  }

  /// The uninitialized state (init's starting point and its failure result): zero
  /// capacity, no components, no storage, nothing prepared, every counter at zero.
  void reset_uninitialized() noexcept {
    initialized_ = false;
    prepared_ = false;
    cap_ = Capacity{0, 0, 0, 0, 0, 0, 0};
    n_banks_ = n_strings_ = n_ports_ = n_junctions_ = n_contacts_ = n_terms_ = 0;
    n_hosts_ = n_hport_ = 0;
    host_min_pivot_ = 0.0;
    n_pend_ = 0;
    n_committed_ = 0;
    n_stale_rows_ = 0;
    sample_time_ = 0;
    last_host_update_ = HostUpdateReport{};
    n_runs_ = 0;
    n_groups_ = 0;
    last_solves_ = max_solves_ = 0;
    warm_override_ = nullptr;
    deltas_fresh_ = false;
    groups_ = {};
    string_ext_pending_ = false;
    committed_dash_ = false;
    owner_ = nullptr;
    tick_ = 0;
    newton_failures_ = newton_iterations_ = 0;
    contact_sweeps_ = contact_freezes_ = contact_glues_ = contact_unverified_ = 0;
    law_evaluations_ = 0;
    audit_ = ClusterAudit{};
    banks_ = {};
    strings_ = {};
    dslots_ = {};
    runs_ = {};
    ports_ = {};
    junctions_ = {};
    contacts_ = {};
    terms_ = {};
    hosts_ = {};
    host_port_list_ = {};
    std::span<double>* const doubles[] = {
        &bank_ext_, &bank_eff_, &str_ext_, &str_eff_, &pend_z_,  &A_,      &W_,       &K_,     &Bc_,
        &hu_,       &YH_,       &MY_,      &ZH_,      &rhs_h_,   &R0H_,    &delta0_,  &delta_, &ge_,
        &phi_,      &f_start_,  &f_end_,   &e_S_,     &lambda_,  &rhs_j_,  &frel_,    &F_,     &a_c_,
        &ddf_,      &cscr_,     &cg_,      &cg2_,     &cdphi_,   &cdphi2_, &cstep_,   &cjac_,  &fz_M_,
        &fz_s_,     &fz_q_,     &fz_z_,    &fz_reg_,  &fb_best_, &fb_eff_, &scratch_, &wb_};
    for (std::span<double>* s : doubles) *s = {};
    std::span<int>* const ints[] = {&cidx_,     &cpiv_, &clive_,  &fz_basic_, &fz_rigid_, &gport_,
                                    &iscratch_, &hmem_, &hfirst_, &wrow_,     &pend_list_};
    for (std::span<int>* s : ints) *s = {};
    std::span<std::uint8_t>* const bytes[] = {&pend_kind_, &row_dirty_, &cvalid_};
    for (std::span<std::uint8_t>* s : bytes) *s = {};
  }

  Capacity cap_{0, 0, 0, 0, 0, 0, 0};  // zero until init succeeds: every add_* refuses
  double fs_ = 48000.0;
  double T_ = 1.0 / 48000.0;
  int n_banks_ = 0, n_strings_ = 0, n_ports_ = 0, n_junctions_ = 0, n_contacts_ = 0, n_terms_ = 0;
  int n_hosts_ = 0, n_hport_ = 0;
  int host_refresh_ = kHostRefreshUpdates;  // set_host_refresh_updates (a testing aid: not reset by init)
  // Host update service: staged strings, the absolute sample counter, the last update, the
  // forced path (a testing aid) and the commit hook (neither reset by init).
  int n_pend_ = 0;        // staged strings (pend_list_[0, n_pend_))
  int n_committed_ = 0;   // strings the current update committed (pend_list_[0, n_committed_))
  int n_stale_rows_ = 0;  // contacts whose stored Schur row is stale (contact_b's fast path at 0)
  std::int64_t sample_time_ = 0;
  HostUpdateReport last_host_update_;
  HostUpdateMethod forced_method_ = HostUpdateMethod::automatic;
  StringCommitFn commit_fn_ = nullptr;
  void* commit_ctx_ = nullptr;
  double host_min_pivot_ = 0.0;  // smallest Cholesky pivot of the last full build (host_min_pivot)
  int n_runs_ = 0;
  int tick_ = 0;
  bool initialized_ = false;
  bool prepared_ = false;
  bool runs_enabled_ = true;         // set_string_runs (a testing aid: not reset by init)
  bool string_ext_pending_ = false;  // external_string_effort since the last step
  // A sub-stepped group's fast cluster (set by the host cluster's substep_prepare; the host's init()
  // clears it, release_groups): its strings' dashpots are the group's committed records
  // (sync_dashpot_record), which its admittance entries (string_y) and its strings' reactions
  // (StringSlot::G) read too.
  bool committed_dash_ = false;
  // The host cluster that holds this one as a group's fast cluster, from the host's prepare() (once
  // it has prepared it) until the host's init() (release_groups), with committed_dash_: every
  // configuration call and the update service refuse meanwhile (add_substep_group), so the host's
  // step never meets it unprepared and no step checks it.
  const Cluster* owner_ = nullptr;
  // The groups this cluster holds (SubstepGroup::holder_, set with their fast clusters' owner_),
  // listed through SubstepGroup::next_held_: in object memory, so that init() releases them
  // without reading the arena of the previous init (release_groups).
  SubstepGroup<T>* held_groups_ = nullptr;
  std::uint64_t newton_failures_ = 0;
  std::uint64_t newton_iterations_ = 0;
  std::uint64_t contact_sweeps_ = 0;
  std::uint64_t contact_freezes_ = 0;
  std::uint64_t contact_glues_ = 0;
  std::uint64_t contact_unverified_ = 0;
  // contact_law_evaluations(); mutable for joint_residual, which is const otherwise
  mutable std::uint64_t law_evaluations_ = 0;
  int freeze_pivot_limit_ = -1;     // < 0: 2 n^2 + 8 (set_freeze_pivot_limit)
  int scalar_iteration_limit_ = 0;  // <= 0: none (set_scalar_iteration_limit)
  ClusterAudit audit_;

  std::span<ModalBank<T>*> banks_;
  std::span<StringSlot> strings_;
  std::span<DashSlot> dslots_;
  std::span<RunSlot> runs_;
  std::span<PortSlot> ports_;
  std::span<JunctionSlot> junctions_;
  std::span<ContactSlot> contacts_;
  std::span<Term> terms_;
  std::span<HostSlot> hosts_;
  std::span<int> host_port_list_;
  std::span<double> bank_ext_, bank_eff_, str_ext_, str_eff_;
  std::span<double> A_, W_, K_, Bc_, YH_, MY_;
  // Host blocks: Z_H per row, scratch of one row (build_hosts, the rank-one updates), and the
  // per-sample vectors.
  std::span<double> ZH_, hu_, rhs_h_, R0H_, delta0_, delta_, ge_;
  std::span<double> phi_, f_start_, f_end_, e_S_;
  std::span<double> lambda_, rhs_j_, frel_;
  std::span<double> F_, a_c_, ddf_, cscr_;
  // Joint contact Newton: residuals and slopes (current, trial), step, Jacobian, live set,
  // pivots, and the contacts live once this step.
  std::span<double> cg_, cg2_, cdphi_, cdphi2_, cstep_, cjac_;
  std::span<int> cidx_, cpiv_, clive_;
  // Freeze fallback: the scaled LCP matrix M; per contact the scale s; per free contact (in
  // cidx_ order) the scaled gap q, force z and regularization, and the basic flag; per contact
  // the rigid flag and the best candidate's force; per solver port a candidate's effort and the
  // representative of its bank port for the gross work (-1: not counted).
  std::span<double> fz_M_, fz_s_, fz_q_, fz_z_, fz_reg_, fb_best_, fb_eff_;
  std::span<int> fz_basic_, fz_rigid_, gport_;
  std::span<double> scratch_;
  std::span<int> iscratch_;
  // Host update service: the strings of each host row in string order (hmem_, rows at
  // [hfirst_[a], hfirst_[a + 1])); per string the staged Z and kind; per row the touched flag;
  // the Woodbury scratch (U, V, G, L, h: H^2 each; c, neg, dZ, new Z: H each) and its rows; per
  // contact the validity of its stored Schur row and diagonal.
  std::span<int> hmem_, hfirst_, wrow_, pend_list_;
  std::span<double> pend_z_, wb_;
  std::span<std::uint8_t> pend_kind_, row_dirty_, cvalid_;

  // ---- sub-stepped components (ADR-0002 6.2-6.7; cluster_substep.hpp defines these)
  std::span<SubstepGroup<T>*> groups_;
  int n_groups_ = 0;
  int last_solves_ = 0;  // host solves of the last step
  int max_solves_ = 0;
  // A fast cluster's warm starts for the contacts of its next step (a group's rerun), or nullptr.
  const double* warm_override_ = nullptr;
  bool deltas_fresh_ = false;  // delta_ holds the last solve's host deltas (substep_passes)

  [[nodiscard]] double slot_z(const StringSlot& ss) const noexcept PM_NONBLOCKING {
    return ss.sub >= 0 ? ss.sbd->Z : ss.s->Z();
  }
  // init(): the groups this cluster holds and their fast clusters (owner_) take configuration calls
  // again. Walks the list of held groups (held_groups_) through the groups, which must still exist,
  // as at every step; nothing of the arena of the previous init (groups_), which may be gone or
  // already carved again by then.
  void release_groups() noexcept {
    while (held_groups_ != nullptr) {
      SubstepGroup<T>& g = *held_groups_;
      held_groups_ = g.next_held_;
      g.next_held_ = nullptr;
      g.holder_ = nullptr;
      Cluster<T>* f = g.fast_;
      if (f == nullptr || f->owner_ != this) continue;
      f->owner_ = nullptr;
      f->committed_dash_ = false;
    }
  }
  // substep_prepare(): group g held (put on the list), or no longer held by this cluster (taken off
  // it, if it is there).
  void hold_group(SubstepGroup<T>& g) noexcept {
    g.holder_ = this;
    g.next_held_ = held_groups_;
    held_groups_ = &g;
  }
  void unhold_group(SubstepGroup<T>& g) noexcept {
    if (g.holder_ != this) return;
    SubstepGroup<T>** p = &held_groups_;
    while (*p != nullptr && *p != &g) p = &(*p)->next_held_;
    if (*p != nullptr) *p = g.next_held_;
    g.next_held_ = nullptr;
    g.holder_ = nullptr;
  }
  [[nodiscard]] Status substep_check() const noexcept;
  [[nodiscard]] SubstepString<T>* substep_entry(SubstepGroup<T>& g, const CBString<T>* s) noexcept;
  [[nodiscard]] bool substep_shared(int gi, int i, const ModalBank<T>* bank,
                                    const CBString<T>* str) const noexcept;
  Status substep_prepare() noexcept;
  // A group string's dashpot (substep.hpp): the tables that do not depend on c (prepare()), those
  // that do and the fast cluster's view (prepare() and each commit), the active path's tables (at
  // the first run after either), and the string's stored energy (a commit's parametric work).
  void substep_dash_constants(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING;
  void substep_dash_commit(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING;
  void substep_response(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING;
  [[nodiscard]] double substep_string_energy(const SubstepGroup<T>& g, int k) const noexcept PM_NONBLOCKING;
  // A group string's tables from the string's constants (prepare(), and a commit that retuned it),
  // the predicate's constants of the group's contacts, whether a commit's hook changed the
  // constants the tables were built from, and the rebuild then.
  void substep_tables(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING;
  void substep_bounds(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  [[nodiscard]] bool substep_retuned(const SubstepGroup<T>& g, int k) const noexcept PM_NONBLOCKING;
  Status substep_retune(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING;
  // sync_boundaries(): group string k's fast side follows its record's change of v_b.
  void substep_carry(SubstepGroup<T>& g, int k, double dvb) noexcept PM_NONBLOCKING;
  // The step's start: a state set directly on a fast bank (its edit count), and the known efforts
  // for the group (the host's on its strings, the fast cluster's own), which a run loads into each
  // sub-step.
  void substep_look(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  void substep_efforts(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  void substep_load_efforts(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  [[nodiscard]] double substep_energy(const SubstepGroup<T>& g) const noexcept;
  template <bool Audit>
  void substep_begin() noexcept PM_NONBLOCKING;
  template <bool Audit>
  void substep_passes(std::uint64_t failures0) noexcept PM_NONBLOCKING;
  template <bool Audit>
  void substep_commit(std::uint64_t failures0) noexcept PM_NONBLOCKING;
  template <bool Audit>
  void substep_run(SubstepGroup<T>& g, const double* vrun) noexcept PM_NONBLOCKING;
  void substep_idle_relation(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  void substep_set_r0(SubstepString<T>& st, double x, double e, double vref) const noexcept PM_NONBLOCKING;
  void substep_flows(const SubstepGroup<T>& g, double* v) const noexcept PM_NONBLOCKING;
  void substep_bound_base(SubstepGroup<T>& g) const noexcept PM_NONBLOCKING;
  [[nodiscard]] bool substep_can_close(const SubstepGroup<T>& g,
                                       const double* v) const noexcept PM_NONBLOCKING;
  // final_run: no rerun can follow (P_max runs, or the last host solve).
  [[nodiscard]] bool substep_accepted(const SubstepGroup<T>& g, const double* v,
                                      bool final_run) const noexcept PM_NONBLOCKING;
  void substep_snapshot(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  void substep_restore(SubstepGroup<T>& g) noexcept PM_NONBLOCKING;
  // booked: the audit's least contact work already holds a contact of this step (substep_commit).
  template <bool Audit>
  void substep_idle_commit(SubstepGroup<T>& g, const double* v, bool& booked) noexcept PM_NONBLOCKING;
  template <bool Audit>
  void substep_active_commit(SubstepGroup<T>& g, const double* v, bool& booked) noexcept PM_NONBLOCKING;
  void recompute_r0h() noexcept PM_NONBLOCKING;
};

}  // namespace pm

#include "pm/junctions/cluster_substep.hpp"  // IWYU pragma: keep
