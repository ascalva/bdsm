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
// All solver math is double; banks run in T. Configuration and prepare() run off the
// audio thread (or at control rate); step() never allocates.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#if !defined(PM_EMBEDDED)
#include <string>
#endif

#include "pm/config.hpp"
#include "pm/junctions/contact.hpp"
#include "pm/la/dense.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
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
  /// >= 0 up to the solve's residual for passive contacts.
  double contact_actual_dissipated_min = 0.0;
  double gross_work = 0.0;  ///< sum over ports of T |e| |f|: normalizes the balance error
  /// max |f_end - (phi + Yeff e)| / max(|f_end|, |phi|) over solver ports: the solve's
  /// prediction against the banks' actual end-of-step flows (should be rounding level).
  double prediction_error = 0.0;
};

/// Per-contact telemetry for the last step, written from the final forces.
struct ContactState {
  double force = 0.0;        ///< step force F [N]
  double compression = 0.0;  ///< d at the end of the step [m]
  double rate = 0.0;         ///< compression rate at the end of the step [m/s]
  int iterations = 0;        ///< Newton iterations (law evaluations at iterates) this step
  bool active = false;       ///< in the final active set: F > 0, or it could close this step
  /// The cluster's contact solve met the tolerance this step (the joint residual with every
  /// contact's final force); true for a contact outside the active set.
  bool converged = true;
  // The contact's scalar problem with the other contacts' final forces (diagnostics):
  // solve_contact(law, start_compression, free_increment, half_T_b, T, warm_start)
  // reproduces `force` when the solve converged.
  double start_compression = 0.0;
  double free_increment = 0.0;
  double half_T_b = 0.0;
  double warm_start = 0.0;  ///< the step's warm start (extrapolated from the last forces)
};

template <class T>
class Cluster {
 public:
  struct Capacity {
    int banks = 4;
    int strings = 4;
    int ports = 16;       ///< solver ports
    int junctions = 16;   ///< linear junctions
    int contacts = 4;     ///< Hunt-Crossley contacts
    int terms = 64;       ///< total constraint-row entries
    int host_ports = 16;  ///< total host ports across hosts
  };

  static constexpr int kMaxBankPorts = ModalBank<T>::kMaxPorts;

  static constexpr std::size_t max4(std::size_t a, std::size_t b, std::size_t c, std::size_t d) noexcept {
    const std::size_t ab = a > b ? a : b;
    const std::size_t cd = c > d ? c : d;
    return ab > cd ? ab : cd;
  }

  static std::size_t required_bytes(const Capacity& c) noexcept {
    const auto P = static_cast<std::size_t>(c.ports);
    const auto J = static_cast<std::size_t>(c.junctions);
    const auto C = static_cast<std::size_t>(c.contacts);
    const auto H = static_cast<std::size_t>(c.host_ports);
    const auto B = static_cast<std::size_t>(c.banks);
    const auto S = static_cast<std::size_t>(c.strings);
    const auto mx = max4(P, J, C, H);
    std::size_t bytes = Arena::bytes_for<ModalBank<T>*>(B) + Arena::bytes_for<StringSlot>(S) +
                        Arena::bytes_for<PortSlot>(P) + Arena::bytes_for<JunctionSlot>(J) +
                        Arena::bytes_for<ContactSlot>(C) +
                        Arena::bytes_for<Term>(static_cast<std::size_t>(c.terms)) +
                        Arena::bytes_for<HostSlot>(B) + Arena::bytes_for<int>(H) +
                        Arena::bytes_for<double>(B * kMaxBankPorts) * 2 +  // bank ext, bank efforts
                        Arena::bytes_for<double>(S * kMaxBankPorts) * 2;   // string ext, string efforts
    bytes += Arena::bytes_for<double>(P * P);                              // Yeff
    bytes += Arena::bytes_for<double>(J * J);                              // A (factored)
    bytes += Arena::bytes_for<double>(C * J) * 2;                          // W, K
    bytes += Arena::bytes_for<double>(C * C);                              // B
    bytes += Arena::bytes_for<double>(H * H) * 3;                          // Y_H, M, MY blocks
    bytes += Arena::bytes_for<double>(H) * 6;                              // Z_H, rhs, R0H, Delta0, Delta, ge
    bytes += Arena::bytes_for<double>(P) * 4;                              // phi, f_start, f_end, e_S
    bytes += Arena::bytes_for<double>(J) * 3;                              // lambda, rhs, frel
    bytes += Arena::bytes_for<double>(C) * 4;                              // F, a, dd_free, scratch
    bytes += Arena::bytes_for<double>(mx * mx) + Arena::bytes_for<int>(mx);  // prepare scratch

    // Joint contact Newton: residuals and slopes (two sets), step, Jacobian, live set, pivots.
    bytes += Arena::bytes_for<double>(C) * 5 + Arena::bytes_for<double>(C * C) + Arena::bytes_for<int>(C) * 2;
    return bytes;
  }

  Status init(Arena& arena, const Capacity& cap, double fs) noexcept {
    cap_ = cap;
    fs_ = fs;
    T_ = 1.0 / fs;
    const auto P = static_cast<std::size_t>(cap.ports);
    const auto J = static_cast<std::size_t>(cap.junctions);
    const auto C = static_cast<std::size_t>(cap.contacts);
    const auto H = static_cast<std::size_t>(cap.host_ports);
    const auto B = static_cast<std::size_t>(cap.banks);
    const auto S = static_cast<std::size_t>(cap.strings);
    const auto mx = max4(P, J, C, H);
    banks_ = arena.alloc<ModalBank<T>*>(B);
    strings_ = arena.alloc<StringSlot>(S);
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
    Yeff_ = arena.alloc<double>(P * P);
    A_ = arena.alloc<double>(J * J);
    W_ = arena.alloc<double>(C * J);
    K_ = arena.alloc<double>(C * J);
    Bc_ = arena.alloc<double>(C * C);
    YH_ = arena.alloc<double>(H * H);
    M_ = arena.alloc<double>(H * H);
    MY_ = arena.alloc<double>(H * H);
    ZH_ = arena.alloc<double>(H);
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
    scratch_ = arena.alloc<double>(mx * mx);
    iscratch_ = arena.alloc<int>(mx);
    if (arena.failed()) return Status::out_of_memory;
    return Status::ok;
  }

  // ---------------------------------------------------------------- topology

  /// Add a plain or host bank. Returns its index, or -1 if full, null, or not
  /// initialized() (never initialized, or its init failed).
  int add_bank(ModalBank<T>* bank) noexcept {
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
    if (n_contacts_ >= cap_.contacts || !law.valid()) return -1;
    const int first = push_terms(terms);
    if (first < 0) return -1;
    contacts_[static_cast<std::size_t>(n_contacts_)] =
        ContactSlot{law, first, static_cast<int>(terms.size()), 0.0, 0.0, 0.0, ContactState{}};
    prepared_ = false;
    return n_contacts_++;
  }

  /// Change a spring-damper's parameters (control rate). Call prepare() afterwards.
  /// invalid_argument, with nothing changed, if j is not a spring-damper or the parameters
  /// are ones add_spring_damper refuses.
  Status set_spring_damper(int j, double stiffness_n_m, double damping_kg_s) noexcept {
    if (j < 0 || j >= n_junctions_) return Status::invalid_argument;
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
  /// Set a contact's compression state (for example to place a hammer at rest). Ignores a
  /// bad index.
  void set_contact_compression(int c, double d) noexcept PM_NONBLOCKING {
    if (c < 0 || c >= n_contacts_) return;
    contacts_[static_cast<std::size_t>(c)].d = d;
    contacts_[static_cast<std::size_t>(c)].state.compression = d;
  }

  /// Recompute every control-rate matrix: host inverses, effective admittance,
  /// junction factorization, contact Schur complement. Then put every string's boundary
  /// on its host port (sync_boundaries). Allocation-free. Until it succeeds, step() does
  /// nothing: a prepare() that fails leaves the cluster unprepared even if an earlier one
  /// succeeded. Returns Status::not_ready if a bank or string is no longer initialized()
  /// (re-initialized after it was added, and that init failed). Re-initializing a
  /// component is a change the cluster does not see: call prepare() before the next step.
  ///
  /// Sleep rule (ADR-0001 section 8): a bank may sleep only if it hosts no string and
  /// has no rigid-junction port; Craig-Bampton string banks never sleep. prepare()
  /// returns Status::invalid_argument if a bank outside the rule has sleep enabled, and
  /// locks sleep on every bank outside it (ModalBank::set_sleep then refuses).
  Status prepare() noexcept {
    prepared_ = false;
    for (int b = 0; b < n_banks_; ++b)
      if (!banks_[static_cast<std::size_t>(b)]->initialized()) return Status::not_ready;
    for (int s = 0; s < n_strings_; ++s)
      if (!strings_[static_cast<std::size_t>(s)].s->initialized()) return Status::not_ready;
    if (Status st = build_sleep_locks(); st != Status::ok) return st;
    for (int b = 0; b < n_banks_; ++b) {
      ModalBank<T>* bank = banks_[static_cast<std::size_t>(b)];
      if (!bank->prepared()) bank->prepare();
    }
    for (int s = 0; s < n_strings_; ++s) {
      if (Status st = strings_[static_cast<std::size_t>(s)].s->prepare(); st != Status::ok) return st;
    }
    if (Status st = build_hosts(); st != Status::ok) return st;
    build_effective_admittance();
    if (Status st = factor_junctions(); st != Status::ok) return st;
    build_contact_matrices();
    sync_boundaries();
    prepared_ = true;
    return Status::ok;
  }

  /// Put every string's boundary on its host port: v_b = w f_h and u_b = w x_h, the host
  /// port's velocity and displacement times the attachment weight (ADR-0001 3.4 needs
  /// v_b = w f_h at all times; each step keeps it, this establishes it). An unattached
  /// string gets a fixed boundary at rest. prepare() calls it. Call it yourself after
  /// changing a host bank's state directly (ModalBank::set_state or clear on a host):
  /// otherwise the next step snaps each boundary onto the host's motion, and the energy
  /// of that snap appears in no audit. Real-time safe, O(host modes) per string.
  void sync_boundaries() noexcept PM_NONBLOCKING {
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.host >= 0) {
        const ModalBank<T>& host = *banks_[static_cast<std::size_t>(ss.host)];
        ss.s->set_boundary_state(ss.w * host.port_displacement(ss.host_port),
                                 ss.w * host.flow_end(ss.host_port));
      } else {
        ss.s->set_boundary_state(0.0, 0.0);
      }
    }
  }

  // ---------------------------------------------------------------- per sample

  /// Known effort for the next step on a bank port (summed if called twice).
  void external_bank_effort(int bank, int port, double e) noexcept PM_NONBLOCKING {
    bank_ext_[static_cast<std::size_t>(bank) * kMaxBankPorts + static_cast<std::size_t>(port)] += e;
  }
  /// Known effort for the next step on a string's interior port.
  void external_string_effort(int string, int port, double e) noexcept PM_NONBLOCKING {
    str_ext_[static_cast<std::size_t>(string) * kMaxBankPorts + static_cast<std::size_t>(port)] += e;
  }

  /// One sample. Does nothing (with Audit, leaves an all-zero audit) unless prepare()
  /// has succeeded since the last configuration change.
  template <bool Audit = false>
  void step() noexcept PM_NONBLOCKING {
    if (!prepared_) {
      if constexpr (Audit) audit_ = ClusterAudit{};
      return;
    }
    free_phase();
    host_free_phase();
    solve_phase();
    apply_phase<Audit>();
    if (++tick_ >= kControlPeriod) {
      tick_ = 0;
      // Sleep decisions. A bank that falls asleep zeroes its state and reports its whole
      // energy; under prepare()'s sleep rule that is everything sleep removes from the
      // cluster, so the audit stays exact. String banks are locked and never sleep.
      double discarded = 0.0;
      for (int b = 0; b < n_banks_; ++b) discarded += banks_[static_cast<std::size_t>(b)]->control_tick();
      for (int s = 0; s < n_strings_; ++s)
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
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept { return newton_iterations_; }
  [[nodiscard]] double junction_force(int j) const noexcept { return lambda_[static_cast<std::size_t>(j)]; }
  [[nodiscard]] double junction_extension(int j) const noexcept {
    return junctions_[static_cast<std::size_t>(j)].x;
  }
  /// Solver-port flow at the end of the last step.
  [[nodiscard]] double port_flow(int p) const noexcept { return f_end_[static_cast<std::size_t>(p)]; }
  /// Effective instantaneous admittance between two solver ports (after string elimination).
  [[nodiscard]] double effective_admittance(int p, int q) const noexcept {
    return Yeff_[static_cast<std::size_t>(p) * static_cast<std::size_t>(cap_.ports) +
                 static_cast<std::size_t>(q)];
  }
  /// Force the host exerted on string s's boundary during the last step (R-bar, step
  /// mean); the string pushed back with -R-bar, so the host port received -w R-bar. For
  /// an unattached string it is the force from the fixed support.
  [[nodiscard]] double string_reaction(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)].reaction;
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

  /// Total stored energy: banks, strings (with boundary terms), springs, contacts.
  [[nodiscard]] double energy() const noexcept {
    double e = 0.0;
    for (int b = 0; b < n_banks_; ++b) e += banks_[static_cast<std::size_t>(b)]->energy();
    for (int s = 0; s < n_strings_; ++s) e += strings_[static_cast<std::size_t>(s)].s->energy();
    for (int j = 0; j < n_junctions_; ++j) {
      const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      if (js.kind == JunctionKind::spring_damper) e += 0.5 * js.k * js.x * js.x;
    }
    for (int c = 0; c < n_contacts_; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      e += cs.law.potential(cs.d);
    }
    return e;
  }

 private:
  struct StringSlot {
    CBString<T>* s = nullptr;
    int host = -1;
    int host_port = 0;
    double w = 1.0;
    int hidx = -1;  // index into host_port_list_ (global), -1 if unattached
    double reaction = 0.0;
    double vb0 = 0.0;  // boundary velocity at the start of the step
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
  };

  int add_port(std::uint8_t kind, int owner, int port) noexcept {
    if (n_ports_ >= cap_.ports) return -1;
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
    if (n_junctions_ >= cap_.junctions) return -1;
    const int first = push_terms(terms);
    if (first < 0) return -1;
    junctions_[static_cast<std::size_t>(n_junctions_)] =
        JunctionSlot{kind, first, static_cast<int>(terms.size()), k, c, 0.0, 0.0};
    prepared_ = false;
    return n_junctions_++;
  }

  [[nodiscard]] double& Y(int p, int q) noexcept {
    return Yeff_[static_cast<std::size_t>(p) * static_cast<std::size_t>(cap_.ports) +
                 static_cast<std::size_t>(q)];
  }
  [[nodiscard]] double Yc(int p, int q) const noexcept {
    return Yeff_[static_cast<std::size_t>(p) * static_cast<std::size_t>(cap_.ports) +
                 static_cast<std::size_t>(q)];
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

  Status build_hosts() noexcept {
    n_hosts_ = 0;
    int used = 0;
    for (int s = 0; s < n_strings_; ++s) strings_[static_cast<std::size_t>(s)].hidx = -1;
    for (int p = 0; p < n_ports_; ++p) ports_[static_cast<std::size_t>(p)].hidx = -1;
    for (int b = 0; b < n_banks_; ++b) {
      bool has_strings = false;
      for (int s = 0; s < n_strings_; ++s)
        has_strings = has_strings || strings_[static_cast<std::size_t>(s)].host == b;
      if (!has_strings) continue;
      HostSlot hs{b, used, 0};
      auto add_hport = [&](int bank_port) -> int {
        for (int i = 0; i < hs.count; ++i)
          if (host_port_list_[static_cast<std::size_t>(hs.first + i)] == bank_port) return hs.first + i;
        if (used >= cap_.host_ports) return -1;
        host_port_list_[static_cast<std::size_t>(used)] = bank_port;
        ++hs.count;
        return used++;
      };
      for (int s = 0; s < n_strings_; ++s) {
        StringSlot& ss = strings_[static_cast<std::size_t>(s)];
        if (ss.host != b) continue;
        ss.hidx = add_hport(ss.host_port);
        if (ss.hidx < 0) return Status::out_of_memory;
      }
      for (int p = 0; p < n_ports_; ++p) {
        PortSlot& ps = ports_[static_cast<std::size_t>(p)];
        if (ps.kind != 0 || ps.owner != b) continue;
        ps.hidx = add_hport(ps.port);
        if (ps.hidx < 0) return Status::out_of_memory;
      }
      hosts_[static_cast<std::size_t>(n_hosts_++)] = hs;
    }
    n_hport_ = used;
    // Per host: Y_H, Z_H, M = (I + Y_H Z_H)^-1 and MY = M Y_H. Blocks live in the
    // global host-port index space; cross-host entries stay zero.
    for (int a = 0; a < n_hport_; ++a) {
      ZH_[static_cast<std::size_t>(a)] = 0.0;
      for (int b2 = 0; b2 < n_hport_; ++b2) {
        YH_[hh(a, b2)] = 0.0;
        M_[hh(a, b2)] = 0.0;
        MY_[hh(a, b2)] = 0.0;
      }
    }
    for (int s = 0; s < n_strings_; ++s) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.hidx >= 0) ZH_[static_cast<std::size_t>(ss.hidx)] += ss.w * ss.w * ss.s->Z();
    }
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(hs.bank)];
      const int n = hs.count;
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
          YH_[hh(hs.first + i, hs.first + j)] =
              bank.Y0(host_port_list_[static_cast<std::size_t>(hs.first + i)],
                      host_port_list_[static_cast<std::size_t>(hs.first + j)]);
      // LU of (I + Y Z), then solve for M (identity columns) and MY.
      double* a = scratch_.data();
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
          a[i * n + j] = (i == j ? 1.0 : 0.0) +
                         YH_[hh(hs.first + i, hs.first + j)] * ZH_[static_cast<std::size_t>(hs.first + j)];
      if (!la::lu_factor(a, n, iscratch_.data())) return Status::unstable;
      for (int col = 0; col < n; ++col) {
        double* x = rhs_h_.data();
        for (int i = 0; i < n; ++i) x[i] = (i == col) ? 1.0 : 0.0;
        la::lu_solve(a, iscratch_.data(), n, x);
        for (int i = 0; i < n; ++i) M_[hh(hs.first + i, hs.first + col)] = x[i];
        for (int i = 0; i < n; ++i) x[i] = YH_[hh(hs.first + i, hs.first + col)];
        la::lu_solve(a, iscratch_.data(), n, x);
        for (int i = 0; i < n; ++i) MY_[hh(hs.first + i, hs.first + col)] = x[i];
      }
      // Symmetrize MY against rounding (it is symmetric in exact arithmetic).
      for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
          const double avg =
              0.5 * (MY_[hh(hs.first + i, hs.first + j)] + MY_[hh(hs.first + j, hs.first + i)]);
          MY_[hh(hs.first + i, hs.first + j)] = avg;
          MY_[hh(hs.first + j, hs.first + i)] = avg;
        }
    }
    return Status::ok;
  }

  // Effective admittance among solver ports (ADR-0001 section 3.5).
  void build_effective_admittance() noexcept {
    for (int p = 0; p < n_ports_; ++p)
      for (int q = 0; q < n_ports_; ++q) Y(p, q) = 0.0;
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& a = ports_[static_cast<std::size_t>(p)];
      for (int q = p; q < n_ports_; ++q) {
        const PortSlot& b = ports_[static_cast<std::size_t>(q)];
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
          if (a.owner == b.owner) y = sa.s->bank().Y0(a.port, b.port);
          if (sa.hidx >= 0 && sb.hidx >= 0)
            y += sa.s->G(a.port) * sa.w * MY_[hh(sa.hidx, sb.hidx)] * sb.w * sb.s->G(b.port);
        } else {
          const PortSlot& sp = a.kind == 1 ? a : b;  // string port
          const PortSlot& bp = a.kind == 1 ? b : a;  // bank port
          const StringSlot& ss = strings_[static_cast<std::size_t>(sp.owner)];
          if (ss.hidx >= 0 && bp.hidx >= 0) y = -ss.s->G(sp.port) * ss.w * MY_[hh(ss.hidx, bp.hidx)];
        }
        Y(p, q) = y;
        Y(q, p) = y;
      }
    }
  }

  [[nodiscard]] double row_dot(int first, int count,
                               std::span<const double> v) const noexcept PM_NONBLOCKING {
    double s = 0.0;
    for (int t = 0; t < count; ++t) {
      const Term& tm = terms_[static_cast<std::size_t>(first) + static_cast<std::size_t>(t)];
      s += tm.coeff * v[static_cast<std::size_t>(tm.port)];
    }
    return s;
  }

  // C_a Yeff C_b^T for two constraint rows.
  [[nodiscard]] double row_y_row(int fa, int ca, int fb, int cb) const noexcept {
    double s = 0.0;
    for (int i = 0; i < ca; ++i) {
      const Term& ti = terms_[static_cast<std::size_t>(fa) + static_cast<std::size_t>(i)];
      for (int j = 0; j < cb; ++j) {
        const Term& tj = terms_[static_cast<std::size_t>(fb) + static_cast<std::size_t>(j)];
        s += ti.coeff * Yc(ti.port, tj.port) * tj.coeff;
      }
    }
    return s;
  }

  Status factor_junctions() noexcept {
    const int J = n_junctions_;
    for (int j = 0; j < J; ++j) {
      JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      js.g = js.kind == JunctionKind::spring_damper ? 0.25 * js.k * T_ + 0.5 * js.c : 0.0;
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

  void build_contact_matrices() noexcept {
    const int J = n_junctions_;
    const int C = n_contacts_;
    // W = C_C Y C_L^T (C x J); K = A^-1 C_L Y C_C^T (J x C, stored row-major as C x J transposed).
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
    // B = C_C Y C_C^T - W K
    for (int c = 0; c < C; ++c) {
      const ContactSlot& ci = contacts_[static_cast<std::size_t>(c)];
      for (int d = 0; d < C; ++d) {
        const ContactSlot& cd = contacts_[static_cast<std::size_t>(d)];
        double b = row_y_row(ci.first, ci.count, cd.first, cd.count);
        for (int j = 0; j < J; ++j)
          b -= W_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] *
               K_[static_cast<std::size_t>(d) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)];
        Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(C) + static_cast<std::size_t>(d)] = b;
      }
    }
  }

  // ---- step phases

  void free_phase() noexcept PM_NONBLOCKING {
    for (int b = 0; b < n_banks_; ++b)
      banks_[static_cast<std::size_t>(b)]->free_pass(&bank_ext_[static_cast<std::size_t>(b) * kMaxBankPorts]);
    for (int s = 0; s < n_strings_; ++s) {
      CBString<T>* str = strings_[static_cast<std::size_t>(s)].s;
      // ext efforts only on interior ports; the beta slot stays zero.
      double* ext = &str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts];
      ext[str->beta_port()] = 0.0;
      str->bank().free_pass(ext);
      str->hybrid_free();
    }
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      f_start_[static_cast<std::size_t>(p)] =
          ps.kind == 0 ? banks_[static_cast<std::size_t>(ps.owner)]->flow_now(ps.port)
                       : strings_[static_cast<std::size_t>(ps.owner)].s->flow_now(ps.port);
    }
  }

  void host_free_phase() noexcept PM_NONBLOCKING {
    for (int g = 0; g < n_hport_; ++g) {
      R0H_[static_cast<std::size_t>(g)] = 0.0;
    }
    for (int s = 0; s < n_strings_; ++s) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.hidx >= 0) R0H_[static_cast<std::size_t>(ss.hidx)] += ss.w * ss.s->R0();
    }
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(hs.bank)];
      for (int i = 0; i < hs.count; ++i) {
        const int port = host_port_list_[static_cast<std::size_t>(hs.first + i)];
        rhs_h_[static_cast<std::size_t>(hs.first + i)] = bank.flow_free(port) - bank.flow_now(port);
      }
      for (int i = 0; i < hs.count; ++i) {
        double d = 0.0;
        for (int j = 0; j < hs.count; ++j) {
          d += M_[hh(hs.first + i, hs.first + j)] * rhs_h_[static_cast<std::size_t>(hs.first + j)];
          d -= MY_[hh(hs.first + i, hs.first + j)] * R0H_[static_cast<std::size_t>(hs.first + j)];
        }
        delta0_[static_cast<std::size_t>(hs.first + i)] = d;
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
        if (ss.hidx >= 0) phi -= ss.s->G(ps.port) * ss.w * delta0_[static_cast<std::size_t>(ss.hidx)];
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
        lam -= K_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] *
               F_[static_cast<std::size_t>(c)];
      lambda_[static_cast<std::size_t>(j)] = lam;
      for (int t = 0; t < js.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(js.first + t)];
        e_S_[static_cast<std::size_t>(tm.port)] -= tm.coeff * lam;
      }
    }
    for (int c = 0; c < n_contacts_; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      const double F = F_[static_cast<std::size_t>(c)];
      if (F == 0.0) continue;
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
        e_S_[static_cast<std::size_t>(tm.port)] -= tm.coeff * F;
      }
    }
  }

  // ---- Hunt-Crossley contacts (ADR-0001 section 5.4)
  //
  // Every contact satisfies F_c = Phi_c(d_c, x_c(F)) with x(F) = d + dd_free - (T/2) B F:
  // a contact that is open and cannot close has F_c = 0 = Phi_c exactly. One contact: the
  // safeguarded scalar Newton with its passive fallback. Several: scalar solves
  // (Gauss-Seidel updates) for the contacts whose warm start is poor, then a joint
  // safeguarded Newton on the live contacts, judged on the joint residual
  // G_c = F_c - Phi_c(x_c(F)) with every contact's final force.

  static constexpr double kContactRelTol = 1e-9;   ///< DESIGN.md: relative tolerance 1e-9
  static constexpr double kContactWarmTol = 1e-3;  ///< warm-start residual that asks for a scalar solve
  static constexpr int kJointEvaluations = 8;      ///< joint residual evaluations (trial points)

  static bool spring_damper_ok(double stiffness_n_m, double damping_kg_s) noexcept {
    return std::isfinite(stiffness_n_m) && std::isfinite(damping_kg_s) && stiffness_n_m >= 0.0 &&
           damping_kg_s >= 0.0 && stiffness_n_m + damping_kg_s > 0.0;
  }

  [[nodiscard]] double contact_b(int c, int d) const noexcept PM_NONBLOCKING {
    return Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(n_contacts_) +
               static_cast<std::size_t>(d)];
  }

  /// Free compression increment of contact c with every other contact's force in F held.
  [[nodiscard]] double contact_increment(int c, std::span<const double> F) const noexcept PM_NONBLOCKING {
    double ddf = ddf_[static_cast<std::size_t>(c)];
    for (int d = 0; d < n_contacts_; ++d)
      if (d != c) ddf -= 0.5 * T_ * contact_b(c, d) * F[static_cast<std::size_t>(d)];
    return ddf;
  }

  /// One Gauss-Seidel update: the scalar solve of contact c with the other forces held.
  /// Leaves the scalar solve's flag in state.converged (the step's outcome replaces it).
  void contact_update(int c) noexcept PM_NONBLOCKING {
    ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    const double ddf = contact_increment(c, F_);
    double& F = F_[static_cast<std::size_t>(c)];
    if (cs.d <= 0.0 && cs.d + ddf <= 0.0) {  // open and cannot close: F = 0 exactly
      F = 0.0;
      cs.state.converged = true;
      return;
    }
    const ContactSolve sol = solve_contact(cs.law, cs.d, ddf, 0.5 * T_ * contact_b(c, c), T_, F);
    cs.state.converged = sol.converged;
    cs.state.iterations += sol.iterations;
    newton_iterations_ += static_cast<std::uint64_t>(sol.iterations);
    F = sol.force;
  }

  struct JointResidual {
    double merit = 0.0;  ///< sum of G_c^2
    int live = 0;        ///< contacts with F > 0 or Phi > 0
    int last_live = -1;  ///< one of them
    bool ok = true;      ///< every |G_c| within tolerance
  };

  /// G_c = F_c - Phi_c(x_c(F)) and Phi_c' for every contact. The tolerance is rel_tol F_c,
  /// plus the rounding of x_c times Phi_c' (it matters only for a tiny force sharing ports
  /// with large ones).
  JointResidual joint_residual(std::span<const double> F, std::span<double> G,
                               std::span<double> dphi) const noexcept PM_NONBLOCKING {
    constexpr double kEps = 2.220446049250313e-16;
    JointResidual jr;
    for (int c = 0; c < n_contacts_; ++c) {
      const auto cu = static_cast<std::size_t>(c);
      const ContactSlot& cs = contacts_[cu];
      double x = cs.d + ddf_[cu];
      double x_scale = std::fabs(cs.d) + std::fabs(ddf_[cu]);
      for (int d = 0; d < n_contacts_; ++d) {
        const double dx = 0.5 * T_ * contact_b(c, d) * F[static_cast<std::size_t>(d)];
        x -= dx;
        x_scale += std::fabs(dx);
      }
      double phi = 0.0;
      double dp = 0.0;
      if (cs.d > 0.0 || x > 0.0) cs.law.force(cs.d, x, T_, phi, dp);
      const double g = F[cu] - phi;
      G[cu] = g;
      dphi[cu] = dp;
      if (F[cu] > 0.0 || phi > 0.0) {
        ++jr.live;
        jr.last_live = c;
      }
      jr.merit += g * g;
      const double tol =
          kContactRelTol * std::fmax(std::fabs(F[cu]), kContactTinyForce) + 8.0 * kEps * dp * x_scale;
      if (!(std::fabs(g) <= tol)) jr.ok = false;
    }
    return jr;
  }

  /// The joint Newton step on the live contacts (F > 0 or Phi > 0) at F_, from cg_ and
  /// cdphi_: (I + diag(Phi') (T/2) B_AA) step = -G_A, which is nonsingular because B is
  /// PSD; LU with partial pivoting. Live indices go to cidx_, the step to cstep_. Returns
  /// the number of live contacts, or -1 if the step is not finite.
  int joint_step() noexcept PM_NONBLOCKING {
    int m = 0;
    for (int c = 0; c < n_contacts_; ++c)
      if (F_[static_cast<std::size_t>(c)] > 0.0 || cg_[static_cast<std::size_t>(c)] < 0.0)
        cidx_[static_cast<std::size_t>(m++)] = c;
    if (m == 0) return 0;
    const auto mu = static_cast<std::size_t>(m);
    for (std::size_t i = 0; i < mu; ++i) {
      const int ci = cidx_[i];
      const double s = 0.5 * T_ * cdphi_[static_cast<std::size_t>(ci)];
      for (std::size_t j = 0; j < mu; ++j)
        cjac_[i * mu + j] = (i == j ? 1.0 : 0.0) + s * contact_b(ci, cidx_[j]);
      cstep_[i] = -cg_[static_cast<std::size_t>(ci)];
    }
    if (!la::lu_factor(cjac_.data(), m, cpiv_.data())) return -1;
    la::lu_solve(cjac_.data(), cpiv_.data(), m, cstep_.data());
    for (std::size_t i = 0; i < mu; ++i)
      if (!std::isfinite(cstep_[i])) return -1;
    return m;
  }

  /// Joint safeguarded Newton from F_, with jr, cg_ and cdphi_ at F_: Armijo backtracking
  /// on the sum of squared residuals with projection onto F >= 0; a Gauss-Seidel sweep when
  /// the line search fails; the scalar solve (its safeguards and passive fallback) when one
  /// contact is live. Once the joint residual meets the tolerance, one more Newton step
  /// from that evaluated point polishes the forces (as the scalar solve's last step does),
  /// so the residual left in the energy balance is second order. If the evaluations run
  /// out, a last Gauss-Seidel sweep leaves every force inside its scalar bracket (each
  /// passive against the others' forces as they stood), and the step is not converged.
  bool joint_newton(JointResidual jr) noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    int evals = 0;
    for (;;) {
      if (jr.ok) {
        const int m = joint_step();
        for (int i = 0; i < m; ++i) {  // polish (none if the step failed: m = -1)
          const auto ci = static_cast<std::size_t>(cidx_[static_cast<std::size_t>(i)]);
          F_[ci] = std::fmax(0.0, F_[ci] + cstep_[static_cast<std::size_t>(i)]);
        }
        return true;
      }
      if (evals >= kJointEvaluations) {
        for (int c = 0; c < C; ++c) contact_update(c);
        return false;
      }
      const int m = joint_step();
      if (m == 0) return true;
      if (m == 1) {
        const int c1 = cidx_[0];
        contact_update(c1);
        ++evals;
        const bool scalar_ok = contacts_[static_cast<std::size_t>(c1)].state.converged;
        jr = joint_residual(F_, cg_, cdphi_);
        if (jr.live == 1 && jr.last_live == c1) return scalar_ok;  // the scalar problem is exact
        continue;
      }
      bool accepted = false;
      if (m > 1) {
        const auto mu = static_cast<std::size_t>(m);
        double t = 1.0;
        while (evals < kJointEvaluations) {
          ++evals;
          for (int c = 0; c < C; ++c) cscr_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
          for (std::size_t i = 0; i < mu; ++i) {
            const auto ci = static_cast<std::size_t>(cidx_[i]);
            cscr_[ci] = std::fmax(0.0, F_[ci] + t * cstep_[i]);
            ++contacts_[ci].state.iterations;
          }
          newton_iterations_ += static_cast<std::uint64_t>(m);
          const JointResidual trial = joint_residual(cscr_, cg2_, cdphi2_);
          if (trial.ok || trial.merit <= (1.0 - 2e-4 * t) * jr.merit) {
            for (int c = 0; c < C; ++c) F_[static_cast<std::size_t>(c)] = cscr_[static_cast<std::size_t>(c)];
            std::swap(cg_, cg2_);
            std::swap(cdphi_, cdphi2_);
            jr = trial;
            accepted = true;
            break;
          }
          t *= 0.5;
        }
      }
      if (!accepted) {
        // No descent along the Newton direction (or a singular step): a Gauss-Seidel sweep
        // still descends on the problem's convex complementary energy.
        ++evals;
        for (int c = 0; c < C; ++c) contact_update(c);
        jr = joint_residual(F_, cg_, cdphi_);
      }
    }
  }

  /// Several contacts. The joint residual at the warm start picks the contacts whose warm
  /// start is poor (onset, release, a clamp: |G| > kContactWarmTol of the force), and those
  /// get a Gauss-Seidel update, a scalar solve with the other forces held, whose bracket,
  /// root-side test and log-x variable put them in the right region; F-space joint Newton
  /// would crawl there. Then the joint Newton, judged on the joint residual. True if that
  /// met the tolerance (or the single live contact's scalar solve converged).
  bool solve_coupled_contacts() noexcept PM_NONBLOCKING {
    const int C = n_contacts_;
    JointResidual jr = joint_residual(F_, cg_, cdphi_);
    if (!jr.ok) {
      bool updated = false;
      for (int c = 0; c < C; ++c) {
        // cg_ is from the warm start: after an earlier update it is a hint, not exact.
        const auto cu = static_cast<std::size_t>(c);
        const double scale =
            std::fmax(std::fmax(std::fabs(F_[cu]), std::fabs(F_[cu] - cg_[cu])), kContactTinyForce);
        if (!(std::fabs(cg_[cu]) > kContactWarmTol * scale)) continue;
        contact_update(c);
        updated = true;
      }
      if (updated) jr = joint_residual(F_, cg_, cdphi_);
    }
    return joint_newton(jr);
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
        a -= W_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] *
             lambda_[static_cast<std::size_t>(j)];
      a_c_[static_cast<std::size_t>(c)] = a;
      const double rate0 = row_dot(cs.first, cs.count, f_start_);
      ddf_[static_cast<std::size_t>(c)] = 0.5 * T_ * (rate0 + a);  // free compression increment
      cs.state.iterations = 0;
      // Warm start: linear extrapolation of the last two forces (solve_contact clips it
      // into the bracket), or the last force when the contact just opened or closed.
      const double extrap = (cs.F_prev > 0.0 && cs.F_prev2 > 0.0) ? 2.0 * cs.F_prev - cs.F_prev2 : cs.F_prev;
      const bool can_close = cs.d > 0.0 || cs.d + ddf_[static_cast<std::size_t>(c)] > 0.0;
      any_can_close = any_can_close || can_close;
      F_[static_cast<std::size_t>(c)] = can_close ? std::fmax(extrap, 0.0) : 0.0;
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
      contact_update(0);
      converged = contacts_[0].state.converged;
    } else {
      converged = solve_coupled_contacts();
    }
    if (!converged) ++newton_failures_;  // once per step
    // State from the final forces: the active set, the step's outcome, and each contact's
    // scalar problem given the others' final forces.
    for (int c = 0; c < C; ++c) {
      ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      const double ddf = contact_increment(c, F_);
      cs.state.active = F_[static_cast<std::size_t>(c)] > 0.0 || cs.d > 0.0 || cs.d + ddf > 0.0;
      cs.state.converged = cs.state.active ? converged : true;
      cs.state.start_compression = cs.d;
      cs.state.free_increment = ddf;
      cs.state.half_T_b = 0.5 * T_ * contact_b(c, c);
    }
  }

  template <bool Audit>
  void apply_phase() noexcept PM_NONBLOCKING {
    // Host deltas with the solved efforts.
    for (int g = 0; g < n_hport_; ++g) ge_[static_cast<std::size_t>(g)] = 0.0;
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const double e = e_S_[static_cast<std::size_t>(p)];
      if (e == 0.0) continue;
      if (ps.kind == 0 && ps.hidx >= 0) {
        ge_[static_cast<std::size_t>(ps.hidx)] += e;  // junction effort at a host port
      } else if (ps.kind == 1) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
        if (ss.hidx >= 0) ge_[static_cast<std::size_t>(ss.hidx)] -= ss.w * ss.s->G(ps.port) * e;
      }
    }
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      for (int i = 0; i < hs.count; ++i) {
        double d = delta0_[static_cast<std::size_t>(hs.first + i)];
        for (int j = 0; j < hs.count; ++j)
          d += MY_[hh(hs.first + i, hs.first + j)] * ge_[static_cast<std::size_t>(hs.first + j)];
        delta_[static_cast<std::size_t>(hs.first + i)] = d;
      }
    }
    // Per-bank effort buffers start with solver-port efforts at bank ports.
    // Clear only the slots each component uses.
    for (int b = 0; b < n_banks_; ++b) {
      double* e = &bank_eff_[static_cast<std::size_t>(b) * kMaxBankPorts];
      for (int k = 0, n = banks_[static_cast<std::size_t>(b)]->ports(); k < n; ++k) e[k] = 0.0;
    }
    for (int s = 0; s < n_strings_; ++s) {
      double* e = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
      for (int k = 0, n = strings_[static_cast<std::size_t>(s)].s->interior_ports(); k < n; ++k) e[k] = 0.0;
    }
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const double e = e_S_[static_cast<std::size_t>(p)];
      if (ps.kind == 0)
        bank_eff_[static_cast<std::size_t>(ps.owner) * kMaxBankPorts + static_cast<std::size_t>(ps.port)] +=
            e;
      else
        str_eff_[static_cast<std::size_t>(ps.owner) * kMaxBankPorts + static_cast<std::size_t>(ps.port)] += e;
    }
    // Strings: delta, reaction, apply; their reactions load the hosts. Attachment is
    // decided by hidx (set by prepare), for the reaction and the boundary sync alike.
    // Read only by step<true> (maybe_unused: MSVC may flag them in step<false>, C4189).
    [[maybe_unused]] double ext_work = 0.0;
    [[maybe_unused]] double dissipated = 0.0;
    [[maybe_unused]] double gross = 0.0;
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      const double delta = ss.hidx >= 0 ? ss.w * delta_[static_cast<std::size_t>(ss.hidx)] : 0.0;
      const double* e_int = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
      ss.reaction = ss.s->reaction(e_int, delta);
      if (ss.hidx >= 0)
        bank_eff_[static_cast<std::size_t>(ss.host) * kMaxBankPorts +
                  static_cast<std::size_t>(ss.host_port)] -= ss.w * ss.reaction;
      ss.vb0 = ss.s->v_b();
      ss.s->template apply_modes<Audit>(e_int, delta);
      if constexpr (Audit) {
        const BankStepAudit& au = ss.s->bank().last_audit();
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
      }
    }
    // Boundaries follow the hosts' actual end-of-step port velocities (no drift between
    // a string's copy of v_b and its host).
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      const double vb1 =
          ss.hidx >= 0 ? ss.w * banks_[static_cast<std::size_t>(ss.host)]->flow_end(ss.host_port) : 0.0;
      ss.s->advance_boundary(vb1);
      if constexpr (Audit) {
        gross += T_ * std::fabs(ss.reaction) * std::fmax(std::fabs(ss.vb0), std::fabs(vb1));
        // External work at interior ports includes the constraint-mode motion psi * vbar_b.
        double ext_psi = 0.0;
        for (int i = 0; i < ss.s->interior_ports(); ++i)
          ext_psi += ss.s->bank().external_effort(i) * ss.s->psi(i);
        ext_work += T_ * ext_psi * 0.5 * (ss.vb0 + vb1);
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
        for (int q = 0; q < n_ports_; ++q) pred += Yc(p, q) * e_S_[static_cast<std::size_t>(q)];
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
        js.x += T_ * fbar;
        if constexpr (Audit) dissipated += T_ * js.c * fbar * fbar;
      } else if constexpr (Audit) {
        constraint_work += T_ * lambda_[static_cast<std::size_t>(j)] * fbar;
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
        contact_diss += (ev.phi - ev.fe) * (d1 - cs.d);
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
    for (int s = 0; s < n_strings_; ++s) {
      double* e = &str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts];
      for (int k = 0, n = strings_[static_cast<std::size_t>(s)].s->interior_ports(); k < n; ++k) e[k] = 0.0;
    }
    if constexpr (Audit) {
      audit_.dissipated = dissipated + contact_diss;
      audit_.contact_dissipated = contact_diss;
      audit_.contact_actual_dissipated = contact_actual;
      audit_.contact_actual_dissipated_min = contact_actual_min;
      audit_.ext_work = ext_work;
      audit_.constraint_work = constraint_work;
      audit_.gross_work = gross;
    }
  }

  Capacity cap_;
  double fs_ = 48000.0;
  double T_ = 1.0 / 48000.0;
  int n_banks_ = 0, n_strings_ = 0, n_ports_ = 0, n_junctions_ = 0, n_contacts_ = 0, n_terms_ = 0;
  int n_hosts_ = 0, n_hport_ = 0;
  int tick_ = 0;
  bool prepared_ = false;
  std::uint64_t newton_failures_ = 0;
  std::uint64_t newton_iterations_ = 0;
  ClusterAudit audit_;

  std::span<ModalBank<T>*> banks_;
  std::span<StringSlot> strings_;
  std::span<PortSlot> ports_;
  std::span<JunctionSlot> junctions_;
  std::span<ContactSlot> contacts_;
  std::span<Term> terms_;
  std::span<HostSlot> hosts_;
  std::span<int> host_port_list_;
  std::span<double> bank_ext_, bank_eff_, str_ext_, str_eff_;
  std::span<double> Yeff_, A_, W_, K_, Bc_, YH_, M_, MY_;
  std::span<double> ZH_, rhs_h_, R0H_, delta0_, delta_, ge_;
  std::span<double> phi_, f_start_, f_end_, e_S_;
  std::span<double> lambda_, rhs_j_, frel_;
  std::span<double> F_, a_c_, ddf_, cscr_;
  // Joint contact Newton: residuals and slopes (current, trial), step, Jacobian, live set, pivots.
  std::span<double> cg_, cg2_, cdphi_, cdphi2_, cstep_, cjac_;
  std::span<int> cidx_, cpiv_;
  std::span<double> scratch_;
  std::span<int> iscratch_;
};

}  // namespace pm
