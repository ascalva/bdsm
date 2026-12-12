#pragma once
// Cluster's sub-stepped path (ADR-0002 6.2-6.6; ADR-0001 section 1, "Sub-stepped components";
// the data and the slow equation in substep.hpp). Included at the end of cluster.hpp.
//
// Per host step (Cluster::step):
//   substep_begin   a fast bank changed through its setters since the group last looked (a state
//                   set directly: its edit count) gives the predicate's energy and the idle sums
//                   from its state now (substep_look); a group whose contact is live, can close
//                   within the step at the predicted flow vhat = 2 vhat_prev - vhat_prev2 (the bound
//                   below), or has a known effort this step runs its fast side at that flow and
//                   loads R0^(K) of that run; any other group loads the idle relation (contact
//                   forces zero, the collapsed map's beta-flow functional, 2 multiply-adds per mode).
//   host solve      free phase, host elimination, junctions and host-rate contacts (the one
//                   joint Newton over them, ADR-0001 5.4 unchanged).
//   substep_passes  at the solved flows: an idle group whose contact can close within the step
//                   starts running; a running group is accepted if every contact meets 5.4's
//                   joint tolerance at the superposed motion in every sub-step, else it runs
//                   again from the solved flow with its last forces as warm starts. After any
//                   run the host step is solved again with the runs' contact forces frozen in
//                   R0^(K): at most P_max = 4 runs per group and P_max host solves per step.
//   apply           the host and the host-rate strings; each sub-stepped string's reaction
//                   Z^(K) delta + R0^(K) loads its host row and its slow record advances.
//   substep_commit  vhat = the boundary's step-mean flow: an idle group jumps and maps each mode
//                   by A^K; a running group superposes the K-step response to vhat - vhat_run
//                   (2 multiply-adds per mode, one compression offset per contact).
//
// The "can close within the step" predicate (ADR-0002 6.6, open until this step): within a
// host step without contact force every mode's energy m v^2/2 + k q^2/2 is non-increasing, so a
// string's modal flow at port i is at most W_i (sqrt(2 E) + sqrt(sum m c^2) |vhat - vhat_prev|)
// in magnitude at every sub-step (Cauchy-Schwarz, then Minkowski for the jump), with E the modal
// energy at the last node; its constraint-mode part is psi_i vhat exactly and a rigid hammer's
// flow is constant. A contact whose compression bound d + T rate_bound stays below zero cannot
// close, and its force is exactly zero in every sub-step. The bound is evaluated at the step's
// start at the extrapolated flow (a group it finds closable runs before the first host solve) and
// at every host solve of the step, so a closure caused by another key's passes is not missed.
// An engaged dashpot can feed the modes: its power into them, -c fbar (fbar - psi_d vhat), is at
// most c (psi_d vhat)^2 / 4 (in the discrete energy identity as well), so over the step sqrt(2 E)
// grows by at most sqrt(T c / 2) |psi_d vhat|, which the bound adds per string term.
//
// A string with an engaged dashpot (substep.hpp) takes the same steps with its coupled tables: the
// idle relation adds the K dashpot efforts at the held flow (e_j, kappa_j and psi_d <e_d>); the
// idle commit maps each mode by A^K plus sum_j U_j e_j with the efforts at the solved flow, in one
// lane-parallel pass that also forms the next step's sums (fused_idle); a run steps the dashpot
// in the fast cluster explicitly (its view and committed record, which its admittance entries and
// the string's reaction read too), and the superposition and the audit take the coupled unit
// response.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace pm {

namespace substep_detail {

/// What one pass over an engaged group string's modes on the idle path returns (fused_idle).
struct IdleSums {
  double e2 = 0.0;   ///< sum_n m v^2 + k q^2 of the mapped state (twice its energy)
  double e2j = 0.0;  ///< ... of the jumped state (audited steps)
  double x = 0.0;    ///< sum_n fa_n v_n + fb_n q_n of the mapped state: the next idle relation's
  double dy[SubstepString<double>::kMaxPorts] = {};  ///< per interior port: sum_n w_n (q_K - q)
  double p[SubstepString<double>::kMaxSteps] = {};   ///< per j < K: Phi_j . x_K, the next step's p_j
};

/// One engaged group string's state and tables for fused_idle (spans of its SubstepString and
/// its fast bank; uq, uv, phq and phv hold K rows of n). q, v and w are the bank's block columns
/// (its base pointers, addressed by fused_idle's addressing: a StringLayout string's are in
/// blocks), mass and stiff contiguous.
template <class T>
struct IdleRow {
  std::size_t n = 0;
  T* q = nullptr;
  T* v = nullptr;
  const T* mass = nullptr;
  const T* stiff = nullptr;
  const T* w[SubstepString<T>::kMaxPorts] = {};
  const double *c = nullptr, *aqq = nullptr, *aqv = nullptr, *avq = nullptr, *avv = nullptr;
  const double *fa = nullptr, *fb = nullptr, *uq = nullptr, *uv = nullptr, *phq = nullptr, *phv = nullptr;
};

// Mode k's offset in a bank's block columns (q, v and the weights): k in an arena bank's, the
// columns' offsets in a StringLayout string's (in blocks of four or eight modes, so the four modes
// of a chunk from a multiple of four are consecutive).
PM_ALWAYS_INLINE std::size_t idle_at(kernels::Contig, std::size_t k) noexcept PM_NONBLOCKING { return k; }
PM_ALWAYS_INLINE std::size_t idle_at(const ModeOffsets& o, std::size_t k) noexcept PM_NONBLOCKING {
  return o(k);
}

// The per-mode work of fused_idle, mode k on lane l, at kb in the bank's block columns (q, v
// and w; k elsewhere): written once for the chunk loop and the tail, so that both do the same
// arithmetic.
#define PM_SUBSTEP_IDLE_MODE(k, kb, l)                                                           \
  {                                                                                              \
    const double q0 = static_cast<double>(q[kb]);                                                \
    const double vj = fmadd(-c[k], dv, static_cast<double>(v[kb])); /* the jump */               \
    double qk = fmadd(aqq[k], q0, aqv[k] * vj);                     /* A^K */                    \
    double vk = fmadd(avq[k], q0, avv[k] * vj);                                                  \
    for (int j = 0; j < kd; ++j) { /* + sum_j U_j e_j */                                         \
      qk = fmadd(uq[static_cast<std::size_t>(j) * N + (k)], ed[j], qk);                          \
      vk = fmadd(uv[static_cast<std::size_t>(j) * N + (k)], ed[j], vk);                          \
    }                                                                                            \
    const T q1 = static_cast<T>(qk);                                                             \
    const T v1 = static_cast<T>(vk);                                                             \
    q[kb] = q1;                                                                                  \
    v[kb] = v1;                                                                                  \
    const double qn = static_cast<double>(q1);                                                   \
    const double vn = static_cast<double>(v1);                                                   \
    const double m = static_cast<double>(mass[k]);                                               \
    const double kk = static_cast<double>(stiff[k]);                                             \
    ae[l] = fmadd(m * vn, vn, fmadd(kk * qn, qn, ae[l]));                                        \
    if constexpr (Audit) aej[l] = fmadd(m * vj, vj, fmadd(kk * q0, q0, aej[l]));                 \
    const double dq = qn - q0;                                                                   \
    for (int t = 0; t < P; ++t) ady[t][l] = fmadd(static_cast<double>(w[t][kb]), dq, ady[t][l]); \
    ax[l] = fmadd(fa[k], vn, fmadd(fb[k], qn, ax[l]));                                           \
    for (int j = 0; j < kd; ++j)                                                                 \
      ap[j][l] = fmadd(phq[static_cast<std::size_t>(j) * N + (k)], qn,                           \
                       fmadd(phv[static_cast<std::size_t>(j) * N + (k)], vn, ap[j][l]));         \
  }

// One pass over an engaged group string's modes on the idle path (Cluster::substep_idle_commit):
// per mode the jump, x_K = A^K x_jumped + sum_j U_j e_j in double, rounded to T once and stored;
// and from the stored state 2E (the predicate's), 2E of the jumped state (Audit), each interior
// port's displacement change, and the next step's idle sums: fa . v + fb . q and p_j = Phi_j . x.
// P interior ports and KD = K dashpot efforts (KD 0: K given at run time, at most kMaxSteps). Every
// sum runs on four lanes (mode 4i + l on lane l), the lanes added pairwise at the end, so that the
// loop vectorizes: the order of these sums is this pass's own (lifted and undamped strings keep
// the per-mode path's arithmetic, Level 0; this path is Level 1 against explicit sub-steps). Every
// array is a restrict-qualified parameter: with the pointers read from a struct, clang could not
// rule out that the stores into q and v alias the tables and left the loop scalar (G2's idle damped
// key 1.46 times slower per key-step). addr: the addressing of q, v and w (idle_at): a chunk's four
// modes are consecutive in a StringLayout string's blocks too, so blocked columns change no
// operation (and this pass has no form whose zero signs the compiler decides: mode_kernels.hpp).
template <class T, int P, int KD, bool Audit, class A>
PM_ALWAYS_INLINE void fused_idle(std::size_t N, int k_run, T* PM_RESTRICT q, T* PM_RESTRICT v,
                                 const T* PM_RESTRICT mass, const T* PM_RESTRICT stiff,
                                 const T* const* PM_RESTRICT wp, const double* PM_RESTRICT c,
                                 const double* PM_RESTRICT aqq, const double* PM_RESTRICT aqv,
                                 const double* PM_RESTRICT avq, const double* PM_RESTRICT avv,
                                 const double* PM_RESTRICT fa, const double* PM_RESTRICT fb,
                                 const double* PM_RESTRICT uq, const double* PM_RESTRICT uv,
                                 const double* PM_RESTRICT phq, const double* PM_RESTRICT phv, double dv,
                                 const double* PM_RESTRICT e, IdleSums& out,
                                 [[maybe_unused]] A addr) noexcept PM_NONBLOCKING {
  constexpr int L = 4;
  constexpr int KM = KD > 0 ? KD : SubstepString<T>::kMaxSteps;
  const int kd = KD > 0 ? KD : k_run;
  const T* PM_RESTRICT w[P];
  for (int t = 0; t < P; ++t) w[t] = wp[t];
  double ed[KM];
  for (int j = 0; j < kd; ++j) ed[j] = e[j];
  double ae[L] = {};
  double aej[L] = {};
  double ax[L] = {};
  double ady[P][L] = {};
  double ap[KM][L] = {};
  std::size_t i = 0;
  for (; i + L <= N; i += L) {
    const std::size_t ib = idle_at(addr, i);
    PM_LANES_AS_LOOP
    for (int l = 0; l < L; ++l) {
      const std::size_t k = i + static_cast<std::size_t>(l);
      const std::size_t kb = ib + static_cast<std::size_t>(l);
      PM_SUBSTEP_IDLE_MODE(k, kb, l)
    }
  }
  for (int l = 0; i < N; ++i, ++l) {
    const std::size_t kb = idle_at(addr, i);
    PM_SUBSTEP_IDLE_MODE(i, kb, l)
  }
  auto lanes = [](const double* a) noexcept PM_NONBLOCKING { return (a[0] + a[1]) + (a[2] + a[3]); };
  out.e2 = lanes(ae);
  out.e2j = lanes(aej);
  out.x = lanes(ax);
  for (int t = 0; t < P; ++t) out.dy[t] = lanes(ady[t]);
  for (int j = 0; j < kd; ++j) out.p[j] = lanes(ap[j]);
}
#undef PM_SUBSTEP_IDLE_MODE

// fused_idle on a group string's row (the call keeps the parameters restrict-qualified).
template <class T, int P, int KD, bool Audit, class A>
void fused_idle_row(const IdleRow<T>& r, int K, double dv, const double* e, IdleSums& out,
                    A addr) noexcept PM_NONBLOCKING {
  fused_idle<T, P, KD, Audit>(r.n, K, r.q, r.v, r.mass, r.stiff, r.w, r.c, r.aqq, r.aqv, r.avq, r.avv, r.fa,
                              r.fb, r.uq, r.uv, r.phq, r.phv, dv, e, out, addr);
}
// fused_idle for P interior ports and K sub-steps: K = 1-4 (the selection's damped keys: K = 2)
// with the efforts' loops unrolled, larger K at run time.
template <class T, int P, bool Audit, class A>
void fused_idle_k(int K, const IdleRow<T>& r, double dv, const double* e, IdleSums& out,
                  A addr) noexcept PM_NONBLOCKING {
  switch (K) {
    case 1:
      fused_idle_row<T, P, 1, Audit>(r, K, dv, e, out, addr);
      break;
    case 2:
      fused_idle_row<T, P, 2, Audit>(r, K, dv, e, out, addr);
      break;
    case 3:
      fused_idle_row<T, P, 3, Audit>(r, K, dv, e, out, addr);
      break;
    case 4:
      fused_idle_row<T, P, 4, Audit>(r, K, dv, e, out, addr);
      break;
    default:
      fused_idle_row<T, P, 0, Audit>(r, K, dv, e, out, addr);
      break;
  }
}

template <class T, bool Audit, class A = kernels::Contig>
void fused_idle_pk(int P, int K, const IdleRow<T>& r, double dv, const double* e, IdleSums& out,
                   A addr = A{}) noexcept PM_NONBLOCKING {
  switch (P) {
    case 1:
      fused_idle_k<T, 1, Audit>(K, r, dv, e, out, addr);
      break;
    case 2:
      fused_idle_k<T, 2, Audit>(K, r, dv, e, out, addr);
      break;
    case 3:
      fused_idle_k<T, 3, Audit>(K, r, dv, e, out, addr);
      break;
    default:
      fused_idle_k<T, 4, Audit>(K, r, dv, e, out, addr);
      break;
  }
}

}  // namespace substep_detail

// prepare()'s checks of the groups, made before prepare() changes anything, so that a refusal leaves
// every group and fast cluster as they were (only reads here; prepare() leaves the cluster
// unprepared, as every refusal does). For each group:
//   - initialized (its init() may have failed since it was added), once in this cluster, on a fast
//     cluster no other group of this cluster uses, held by no other cluster, its fast cluster owned
//     by no other host;
//   - the fast cluster as add_substep_group describes it: initialized, no groups or junctions, at
//     most kMaxContacts contacts with at most kMaxTerms string terms each, at most kMaxBanks banks,
//     each a rigid body, its strings unattached with at most kMaxPorts interior ports, at K times
//     this cluster's rate, every part initialized (not_ready otherwise) and stepped once
//     (substep_shared); the group's tables with room for its strings' modes (init()'s total_modes
//     and dashpot_modes);
//   - this cluster's strings of the group exactly the group's list: one slot per group string, each
//     slot's entry the one its add_substep_string made (the entry made by this cluster, its host
//     index, record and fast string the slot's). A list rebuilt since this cluster attached its
//     strings (another cluster's add_substep_group or add_substep_string while the group was free,
//     whatever its order and string numbering, the group's init(), this cluster's strings attached
//     again after that) fails here.
template <class T>
Status Cluster<T>::substep_check() const noexcept {
  for (int gi = 0; gi < n_groups_; ++gi) {
    const SubstepGroup<T>* const gp = groups_[static_cast<std::size_t>(gi)];
    if (gp == nullptr || !gp->initialized()) return Status::invalid_argument;  // its init() failed since
    const SubstepGroup<T>& g = *gp;
    const Cluster<T>& f = *g.fast_;
    for (int gj = 0; gj < gi; ++gj) {
      const SubstepGroup<T>& o = *groups_[static_cast<std::size_t>(gj)];
      if (&o == &g || o.fast_ == g.fast_) return Status::invalid_argument;
    }
    if (g.holder_ != nullptr && g.holder_ != this) return Status::invalid_argument;  // another cluster's
    if (&f == this || !f.initialized_ || f.n_groups_ != 0) return Status::invalid_argument;
    if (f.owner_ != nullptr && f.owner_ != this) return Status::invalid_argument;  // another host's
    if (f.n_junctions_ != 0 || f.n_contacts_ > SubstepGroup<T>::kMaxContacts ||
        f.n_banks_ > SubstepGroup<T>::kMaxBanks || g.n_str_ != f.n_strings_ || g.n_str_ < 1)
      return Status::invalid_argument;
    if (!(std::fabs(f.fs_ - g.K_ * fs_) <= 1e-9 * f.fs_)) return Status::invalid_argument;
    for (int b = 0; b < f.n_banks_; ++b) {  // rigid bodies: their flow is constant without force
      const ModalBank<T>& bank = *f.banks_[static_cast<std::size_t>(b)];
      if (!bank.initialized()) return Status::not_ready;
      if (bank.modes() != 1 || bank.elements() != 0 || bank.cq_[0] != T(0) || bank.dk_[0] != T(0))
        return Status::invalid_argument;
      if (substep_shared(gi, b, &bank, nullptr)) return Status::invalid_argument;
    }
    const auto K = static_cast<std::size_t>(g.K_);
    std::size_t need = 0;  // the tables' doubles (block_) and the snapshot's (tblock_)
    std::size_t tneed = 0;
    for (int s = 0; s < f.n_strings_; ++s) {
      const StringSlot& fs = f.strings_[static_cast<std::size_t>(s)];
      if (!fs.s->initialized()) return Status::not_ready;
      if (fs.host >= 0 || fs.s->interior_ports() > SubstepString<T>::kMaxPorts ||
          substep_shared(gi, s, nullptr, fs.s))
        return Status::invalid_argument;
      const auto n = static_cast<std::size_t>(fs.s->bank().modes());
      need += n * (10 + K) + (fs.s->dashpot_port() >= 0 ? 4 * n * K : 0);
      tneed += 2 * n;
    }
    if (need > g.block_.size() || tneed > g.tblock_.size()) return Status::invalid_argument;
    for (int c = 0; c < f.n_contacts_; ++c) {
      const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
      int terms = 0;
      for (int t = 0; t < cs.count; ++t)
        terms +=
            f.ports_[static_cast<std::size_t>(f.terms_[static_cast<std::size_t>(cs.first + t)].port)].kind ==
            1;
      if (terms > SubstepContact::kMaxTerms) return Status::invalid_argument;
    }
    int slots = 0;  // this cluster's strings of the group: the group's list, slot for entry
    for (int s = 0; s < n_strings_; ++s) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.sub != gi) continue;
      ++slots;
      if (ss.sub_str < 0 || ss.sub_str >= g.n_str_) return Status::invalid_argument;
      const SubstepString<T>& st = g.str_[ss.sub_str];
      if (st.by != this || st.outer != s || ss.sbd != &st.slow || st.fast < 0 || st.fast >= f.n_strings_ ||
          ss.s != st.key || ss.s != f.strings_[static_cast<std::size_t>(st.fast)].s)
        return Status::invalid_argument;
    }
    if (slots != g.n_str_) return Status::invalid_argument;
  }
  return Status::ok;
}

// add_substep_string(): the entry at the end of group g's list for its fast string s, which the list
// does not hold, with s's held state (substep.hpp): the entry an earlier list of the group had for s
// (since the group's init(); past the list's end, where an emptied list leaves its entries), moved to
// the end. For a string the group has not had, an entry at rest, made of one no string had, else of one
// whose string the fast cluster no longer holds; nullptr, changing nothing, if every entry past the end
// is a string's the fast cluster holds (the list would need them all and s, more than kMaxStrings
// entries: it can never be prepared), so that no held state of a string the fast cluster holds is lost.
// A string is in the list once (add_substep_string), so each string has at most one entry. The entries
// swap whole; prepare() builds every field of an entry but the held state again.
template <class T>
SubstepString<T>* Cluster<T>::substep_entry(SubstepGroup<T>& g, const CBString<T>* s) noexcept {
  constexpr int kMax = SubstepGroup<T>::kMaxStrings;
  const Cluster<T>& f = *g.fast_;
  const int end = g.n_str_;
  int j = end;
  while (j < kMax && g.str_[j].key != s) ++j;
  if (j == kMax) {  // a string new to the group: at rest
    int unused = -1;
    int gone = -1;
    for (int k = end; k < kMax; ++k) {
      const CBString<T>* o = g.str_[k].key;
      if (o == nullptr) {
        if (unused < 0) unused = k;
        continue;
      }
      bool held = false;  // a string of the fast cluster, which may be attached again
      for (int i = 0; i < f.n_strings_ && !held; ++i) held = f.strings_[static_cast<std::size_t>(i)].s == o;
      if (!held && gone < 0) gone = k;
    }
    if (unused < 0 && gone < 0) return nullptr;
    j = unused >= 0 ? unused : gone;
    g.str_[j] = SubstepString<T>{};
  }
  if (j != end) std::swap(g.str_[j], g.str_[end]);
  return &g.str_[end];
}

// Fast bank or string i of group gi (one of the two given) stepped twice per step: an earlier part of
// the same fast cluster (add_bank and add_string take a part twice), one of this cluster's own banks
// or host-rate strings, or a part of an earlier group's fast cluster; a string's own bank (CBString's
// bank(), which add_bank takes as any bank) counts as the string, so a fast string whose bank is a
// bank of the host, of its own fast cluster or of another group's, and a fast bank that is a string's,
// are refused too (the verification of da70bfd, its probe h14: a fast string's bank added as a host
// bank was taken, and the board diverged).
template <class T>
bool Cluster<T>::substep_shared(int gi, int i, const ModalBank<T>* bank,
                                const CBString<T>* str) const noexcept {
  const Cluster<T>& f = *groups_[static_cast<std::size_t>(gi)]->fast_;
  const ModalBank<T>* const own = str != nullptr ? &str->bank_ : bank;  // the modes it steps
  for (int k = 0; k < i; ++k)
    if ((bank != nullptr && f.banks_[static_cast<std::size_t>(k)] == bank) ||
        (str != nullptr && f.strings_[static_cast<std::size_t>(k)].s == str))
      return true;
  if (bank != nullptr)
    for (int s = 0; s < f.n_strings_; ++s)
      if (&f.strings_[static_cast<std::size_t>(s)].s->bank_ == bank) return true;
  for (int b = 0; b < n_banks_; ++b)
    if (banks_[static_cast<std::size_t>(b)] == own) return true;
  for (int s = 0; s < n_strings_; ++s) {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (ss.sub < 0 && (ss.s == str || &ss.s->bank_ == own)) return true;
  }
  for (int gj = 0; gj < gi; ++gj) {
    const Cluster<T>& o = *groups_[static_cast<std::size_t>(gj)]->fast_;
    for (int b = 0; b < o.n_banks_; ++b)
      if (o.banks_[static_cast<std::size_t>(b)] == own) return true;
    for (int s = 0; s < o.n_strings_; ++s) {
      const CBString<T>* os = o.strings_[static_cast<std::size_t>(s)].s;
      if (os == str || &os->bank_ == own) return true;
    }
  }
  return false;
}

// The groups' tables, after substep_check() (prepare()): what can still fail here is the fast
// cluster's own prepare() (its strings', which release the group and its fast cluster to the client)
// and a Z^(K) that is not positive and finite (unstable, the group held).
template <class T>
Status Cluster<T>::substep_prepare() noexcept {
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    Cluster<T>& f = *g.fast_;
    // The fast strings take the per-bank path: their dashpots' terms run on the group's committed
    // records (sync_dashpot_record), which a string run's kernels would not read. The fast cluster
    // reads those records for its admittance entries too (committed_dash_), from the end of its
    // prepare(): that builds its contact matrices from the strings' own records, which is what
    // substep_dash_commit below commits for each string, so they are the committed view's.
    f.runs_enabled_ = false;
    f.committed_dash_ = false;
    f.owner_ = nullptr;  // until it is prepared: a failure here leaves it and the group to the client
    unhold_group(g);
    g.contacts_stale_ = false;
    if (Status st = f.prepare(); st != Status::ok) return st;
    f.committed_dash_ = true;
    f.owner_ = this;
    hold_group(g);
    g.n_con_ = f.n_contacts_;
    for (int c = 0; c < g.n_con_; ++c) {
      SubstepContact& sc = g.con_[c];
      sc.n_str = 0;
      const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = f.terms_[static_cast<std::size_t>(cs.first + t)];
        const PortSlot& ps = f.ports_[static_cast<std::size_t>(tm.port)];
        if (ps.kind != 1) continue;
        int k = 0;
        while (k < g.n_str_ && g.str_[k].fast != ps.owner) ++k;
        if (k == g.n_str_ || sc.n_str >= SubstepContact::kMaxTerms) return Status::invalid_argument;
        sc.str[sc.n_str] = k;
        sc.port[sc.n_str] = ps.port;
        sc.coeff[sc.n_str] = tm.coeff;
        ++sc.n_str;
      }
    }
    // The tables, in double from the stored coefficients (ADR-0002 6.6).
    const int K = g.K_;
    std::size_t off = 0;
    std::size_t toff = 0;
    for (int k = 0; k < g.n_str_; ++k) {
      SubstepString<T>& st = g.str_[k];
      const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
      const ModalBank<T>& b = str.bank_;
      const int N = b.n_;
      const int P = str.pi_;
      const auto n = static_cast<std::size_t>(N);
      const auto nk = n * static_cast<std::size_t>(K);
      st.dport = str.dashpot_port();
      // More modes than init() was told, in all or on strings with a dashpot port (dashpot_modes):
      // substep_check() refused that already; the spans below must not pass the blocks.
      if (off + n * static_cast<std::size_t>(10 + K) + (st.dport >= 0 ? 4 * nk : 0) > g.block_.size() ||
          toff + 2 * n > g.tblock_.size())
        return Status::invalid_argument;
      st.modes = N;
      st.ports = P;
      std::span<double>* const per_mode[] = {&st.c,  &st.aqq, &st.aqv, &st.avq, &st.avv,
                                             &st.fa, &st.fb,  &st.rq,  &st.rv,  &st.vscr};
      for (std::span<double>* a : per_mode) {
        *a = g.block_.subspan(off, n);
        off += n;
      }
      st.rho = g.block_.subspan(off, nk);
      off += nk;
      st.phq = st.phv = st.uq = st.uv = {};
      if (st.dport >= 0) {  // the dashpot's idle tables: Phi_j and U_j, K rows of N each
        for (std::span<double>* a : {&st.phq, &st.phv, &st.uq, &st.uv}) {
          *a = g.block_.subspan(off, nk);
          off += nk;
        }
      }
      st.q0 = g.tblock_.subspan(toff, n);
      st.v0 = g.tblock_.subspan(toff + n, n);
      toff += 2 * n;
      substep_tables(g, k);
      // The fast cluster's view of the dashpot on the committed record, x_r and Z^(K) = S / T +
      // K_bb T / 4 + x_r / (2 T) >= S / T (ADR-0002 6.4), and the active path's tables.
      substep_dash_commit(g, k);
      substep_response(g, k);
      const CBBoundary& sb = st.slow;
      if (!(sb.schur_mass > CBString<T>::kSchurTolerance * sb.m_bb) || !(sb.Z > 0.0) || !std::isfinite(sb.Z))
        return Status::unstable;
      // The group's view of the string's state from here on: the predicate's energy, the idle sums
      // to form (dash_commit), the bank's edit count, and the fast record held at vhat (the fast
      // cluster's prepare() put it at rest; the host's sync_boundaries carries vhat with the host).
      st.e_rel = b.energy();
      st.edits = b.edits_;
      CBBoundary& fb = *str.bd_;
      fb.u_b = 0.0;
      fb.v_b = fb.v_b_now = st.vhat;
    }
    substep_bounds(g);
    g.runs_ = 0;
    g.active_ = g.snap_ = g.accepted_ = g.failed_ = g.fallback_ = false;
    g.ext_ = false;
  }
  return Status::ok;
}

// Group string k's tables from its fast string's constants, in double (ADR-0002 6.6): per mode c_n,
// A_n^K and the idle functional (fa, fb); sum m c^2, x_r without the dashpot and W per interior
// port; the slow record's constants; with a dashpot port its c-independent tables
// (substep_dash_constants); and what they were built from (the bank's coefficient count and psi;
// M_bb and K_bb are the slow record's), which each commit checks (substep_retuned). prepare(), and a
// commit that retuned the string (substep_retune) on the spans prepare() carved.
template <class T>
void Cluster<T>::substep_tables(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
  const ModalBank<T>& b = str.bank_;
  const int K = g.K_;
  const int P = st.ports;
  const auto n = static_cast<std::size_t>(st.modes);
  const double h = static_cast<double>(b.half_T_);
  double mc2 = 0.0;
  double xr = 0.0;
  double w2[SubstepString<T>::kMaxPorts] = {};
  for (std::size_t i = 0; i < n; ++i) {
    const double m = static_cast<double>(b.mass_[i]);
    const double cn = static_cast<double>(b.w_[static_cast<std::size_t>(P)][i]) / m;
    const ModeMap A = mode_step_map(static_cast<double>(b.cq_[i]), static_cast<double>(b.dk_[i]), h);
    const ModeMap AK = mode_map_power(A, K);
    st.c[i] = cn;
    st.aqq[i] = AK.qq;
    st.aqv[i] = AK.qv;
    st.avq[i] = AK.vq;
    st.avv[i] = AK.vv;
    st.fa[i] = m * cn * (AK.vv - 1.0);
    st.fb[i] = m * cn * AK.vq;
    mc2 = fmadd(m * cn, cn, mc2);
    xr = fmadd(m * cn * cn, 1.0 - AK.vv, xr);
    for (int t = 0; t < P; ++t) {
      const double w = static_cast<double>(b.w_[static_cast<std::size_t>(t)][i]);
      w2[t] = fmadd(w, w / m, w2[t]);
    }
  }
  for (int t = 0; t < P; ++t) st.W[t] = std::sqrt(w2[t]);
  st.mc2 = mc2;
  st.xr0 = xr;
  CBBoundary& sb = st.slow;
  sb.T = T_;
  sb.m_bb = str.bd_->m_bb;
  sb.k_bb = str.bd_->k_bb;
  sb.schur_mass = sb.m_bb - mc2;
  sb.residual_mass = sb.schur_mass;
  if (st.dport >= 0) substep_dash_constants(g, k);
  st.coeffs = b.coeffs_;
  for (int t = 0; t < SubstepString<T>::kMaxPorts; ++t) st.psi[t] = t < P ? str.psi(t) : 0.0;
}

// The "can close" predicate's constants per string term of each contact (substep_can_close): |coeff|
// W_i and |coeff| W_i sqrt(sum m c^2) of its string and port, and coeff psi_i.
template <class T>
void Cluster<T>::substep_bounds(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  for (int c = 0; c < g.n_con_; ++c) {
    SubstepContact& sc = g.con_[c];
    for (int t = 0; t < sc.n_str; ++t) {
      const SubstepString<T>& st = g.str_[sc.str[t]];
      sc.w_abs[t] = std::fabs(sc.coeff[t]) * st.W[sc.port[t]];
      sc.w_jump[t] = sc.w_abs[t] * std::sqrt(st.mc2);
      sc.c_psi[t] = sc.coeff[t] * f.strings_[static_cast<std::size_t>(st.fast)].s->psi(sc.port[t]);
    }
  }
}

// Whether group string k's constants differ from those its tables were built from (a commit's hook,
// or a change before a value commit, that did more than set the dashpot's c: a retune). O(ports).
template <class T>
bool Cluster<T>::substep_retuned(const SubstepGroup<T>& g, int k) const noexcept PM_NONBLOCKING {
  const SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s;
  if (str.bank_.coeffs_ != st.coeffs || str.bd_->m_bb != st.slow.m_bb || str.bd_->k_bb != st.slow.k_bb)
    return true;
  for (int t = 0; t < st.ports; ++t)
    if (str.psi(t) != st.psi[t]) return true;
  return false;
}

// A commit that retuned group string k (substep_retuned): its tables from the new constants, exactly
// as prepare() builds them (substep_tables), the predicate's constants and its energy at them; the
// commit then takes the dashpot (substep_dash_commit: x_r, Z^(K), the active path's tables at the
// next run). unstable for a string prepare() would refuse: its bank re-initialized (other mode or
// port counts than the arena block was carved for) or left unprepared, or a mass matrix that is not
// positive definite.
template <class T>
Status Cluster<T>::substep_retune(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING {
  SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s;
  const ModalBank<T>& b = str.bank_;
  if (!str.initialized() || b.n_ != st.modes || str.pi_ != st.ports || !b.prepared()) return Status::unstable;
  substep_tables(g, k);
  const CBBoundary& sb = st.slow;
  if (!(sb.schur_mass > CBString<T>::kSchurTolerance * sb.m_bb)) return Status::unstable;
  substep_bounds(g);
  st.e_rel = b.energy();
  st.cached = false;
  st.edits = b.edits_;
  return Status::ok;
}

// Group string k's dashpot tables that do not depend on c (prepare(); substep.hpp): per mode
// Phi_j = (A^T)^j a and U_j = A^(K-1-j) beta, with a_n = w_dn (A_vq, 1 + A_vv), beta_n = w_dn y0_n
// (h, 1) and A the one-sub-step map; summed over the modes in order, ell_m = a . A^m beta,
// pij_j = Phi_j . (0, -c) and kappa_j = (0, m c) . U_j; psi_d and Y0(d, d) of the fast bank, and its
// G row without the dashpot, G0_i = Y_beta,i / tau - psi_i (the committed G' row starts from it).
template <class T>
void Cluster<T>::substep_dash_constants(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
  const ModalBank<T>& b = str.bank_;
  const int K = g.K_;
  const auto du = static_cast<std::size_t>(st.dport);
  const auto n = static_cast<std::size_t>(st.modes);
  const auto h = static_cast<double>(b.half_T_);
  st.psid = str.psi(st.dport);
  st.ydd = b.Y0(st.dport, st.dport);
  for (int t = 0; t < st.ports; ++t) st.G0[t] = b.Y0(st.ports, t) / str.bd_->T - str.psi(t);
  for (int j = 0; j < SubstepString<T>::kMaxSteps; ++j) st.ell[j] = st.pij[j] = st.ku[j] = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    const ModeMap A = mode_step_map(static_cast<double>(b.cq_[i]), static_cast<double>(b.dk_[i]), h);
    const auto w = static_cast<double>(b.w_[du][i]);
    const auto y0 = static_cast<double>(b.y0_[i]);
    const double mc = static_cast<double>(b.mass_[i]) * st.c[i];
    const double aq = w * A.vq;
    const double av = w * (1.0 + A.vv);
    double pq = aq;  // Phi_j, from j = 0
    double pv = av;
    double bq = w * y0 * h;  // A^j beta, from j = 0
    double bv = w * y0;
    for (int j = 0; j < K; ++j) {
      const std::size_t r = static_cast<std::size_t>(j) * n + i;
      const std::size_t u = static_cast<std::size_t>(K - 1 - j) * n + i;  // A^j beta is U_(K-1-j)
      st.phq[r] = pq;
      st.phv[r] = pv;
      st.uq[u] = bq;
      st.uv[u] = bv;
      st.pij[j] = fmadd(-st.c[i], pv, st.pij[j]);
      st.ell[j] = fmadd(aq, bq, fmadd(av, bv, st.ell[j]));
      st.ku[K - 1 - j] = fmadd(mc, bv, st.ku[K - 1 - j]);
      const double pq1 = fmadd(A.qq, pq, A.vq * pv);  // A^T Phi_j
      const double pv1 = fmadd(A.qv, pq, A.vv * pv);
      const double bq1 = fmadd(A.qq, bq, A.qv * bv);  // A A^j beta
      const double bv1 = fmadd(A.vq, bq, A.vv * bv);
      pq = pq1;
      pv = pv1;
      bq = bq1;
      bv = bv1;
    }
  }
}

// Group string k's dashpot as the step now takes it (prepare() and each commit of the string):
// the committed record from the string's own (its port, c, g and G_d; a port moved since
// prepare() leaves the dashpot lifted until the next prepare(), whose tables follow the port), the
// fast cluster's view on it (sync_dashpot_record: its terms and admittance entries) and the
// record's G' row (the fast string's reaction), and the tables that depend on c, O(K^2): the
// unit response's efforts e_r,j = -g (2 psi_d + pij_j + sum_{i<j} ell_(j-1-i) e_r,i) and its mean
// flows at d, fbar = s (1 - g Y_dd) / 2, x_r = x_r0 + sum_j (kappa_j - tau psi_d) e_r,j, the
// predicate's term sqrt(T c / 2) |psi_d| and Z^(K) = S / T + K_bb T / 4 + x_r / (2 T) into the
// slow record. Without an engaged dashpot x_r is the per-mode formula's and Z^(K) its value, bit
// for bit. The active path's tables follow at the next run (stale), and the idle path's cached
// sums are recomputed.
template <class T>
void Cluster<T>::substep_dash_commit(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  SubstepString<T>& st = g.str_[k];
  const CBDashpot& live = *f.strings_[static_cast<std::size_t>(st.fast)].s->dash_;
  st.dash = CBDashpot{};
  st.dash.port = st.dport;
  if (st.dport >= 0 && live.port == st.dport) {
    st.dash.c = live.c;
    st.dash.g = live.g;
    st.dash.G_d = live.G_d;
  }
  f.sync_dashpot_record(st.fast, st.dash);
  st.engaged = f.strings_[static_cast<std::size_t>(st.fast)].dash_port >= 0;
  if (st.dport >= 0) {  // the record's G' row, in CBString::eliminate_dashpot's arithmetic
    StringSlot& fs = f.strings_[static_cast<std::size_t>(st.fast)];
    const double* yd = fs.s->bank_.Y0_row(st.dport);
    const double gG = st.dash.g * st.dash.G_d;
    for (int t = 0; t < st.ports; ++t) st.G[t] = st.engaged ? fmadd(-gG, yd[t], st.G0[t]) : st.G0[t];
    st.G[st.dport] = 0.0;
    fs.G = st.G;
  }
  st.stale = true;
  st.cached = false;
  double xr = st.xr0;
  st.dterm = 0.0;
  if (st.engaged) {
    const double gg = st.dash.g;
    const double fl = fmadd(-gg, st.ydd, 1.0);  // fbar_d = s (1 - g Y_dd) / 2
    const double tau = f.T_;
    for (int j = 0; j < g.K_; ++j) {
      double s = fmadd(2.0, st.psid, st.pij[j]);
      for (int i = 0; i < j; ++i) s = fmadd(st.ell[j - 1 - i], st.er[i], s);
      st.er[j] = -gg * s;
      st.rbd[j] = 0.5 * s * fl;
      xr = fmadd(fmadd(-tau, st.psid, st.ku[j]), st.er[j], xr);
    }
    st.dterm = std::sqrt(0.5 * T_ * st.dash.c) * std::fabs(st.psid);
  }
  st.xr = xr;
  CBBoundary& sb = st.slow;
  sb.Z = fmadd(0.25 * sb.k_bb, T_, fmadd(0.5, xr, sb.schur_mass) / T_);
  g.engaged_ = 0;
  for (int j = 0; j < g.n_str_; ++j) g.engaged_ += g.str_[j].engaged ? 1 : 0;
}

// Group string k's active-path tables (prepare(), and the first run after a commit: stale): per
// mode the K-step response to a unit jump (rq, rv) and the audit's weights rho, per interior port
// the displacement after each sub-step (Y) and the end flow (R), and qd. With an engaged dashpot
// the coupled response, its efforts e_r,j acting on every mode, and qd takes the dashpot's tau c
// sum_j rbd_j^2 too; without one the per-mode response, in A6's arithmetic, bit for bit.
template <class T>
void Cluster<T>::substep_response(SubstepGroup<T>& g, int k) noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  SubstepString<T>& st = g.str_[k];
  st.stale = false;
  const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
  const ModalBank<T>& b = str.bank_;
  const int K = g.K_;
  const int P = st.ports;
  const auto n = static_cast<std::size_t>(st.modes);
  const double tau = b.T_;
  const auto h = static_cast<double>(b.half_T_);
  const bool eng = st.engaged;
  const auto du = static_cast<std::size_t>(eng ? st.dport : 0);
  double qd = 0.0;
  for (int t = 0; t < SubstepString<T>::kMaxPorts; ++t) {
    st.R[t] = 0.0;
    for (double& y : st.Y[t]) y = 0.0;
  }
  for (std::size_t i = 0; i < n; ++i) {
    const ModeMap A = mode_step_map(static_cast<double>(b.cq_[i]), static_cast<double>(b.dk_[i]), h);
    const auto dn = static_cast<double>(b.diss_[i]);  // tau times the mapped damping (the audit's)
    // The response to a unit jump, sub-step by sub-step: displacement at each interior port, the
    // audit's dissipation weights, and its state after K sub-steps.
    const double wy = eng ? static_cast<double>(b.w_[du][i]) * static_cast<double>(b.y0_[i]) : 0.0;
    double rq = 0.0;
    double rv = -st.c[i];
    for (int j = 1; j <= K; ++j) {
      double rq1 = 0.0;
      double rv1 = 0.0;
      if (eng) {  // the dashpot's effort e_r of this sub-step kicks every mode
        const double u = wy * st.er[j - 1];
        rq1 = fmadd(h, u, fmadd(A.qq, rq, A.qv * rv));
        rv1 = fmadd(A.vq, rq, fmadd(A.vv, rv, u));
      } else {
        rq1 = fmadd(A.qq, rq, A.qv * rv);
        rv1 = fmadd(A.vq, rq, A.vv * rv);
      }
      const double rbar = 0.5 * (rv + rv1);
      st.rho[static_cast<std::size_t>(j - 1) * n + i] = dn * rbar;
      qd = fmadd(dn * rbar, rbar, qd);
      rq = rq1;
      rv = rv1;
      for (int t = 0; t < P; ++t)
        st.Y[t][j] = fmadd(static_cast<double>(b.w_[static_cast<std::size_t>(t)][i]), rq, st.Y[t][j]);
    }
    st.rq[i] = rq;
    st.rv[i] = rv;
    for (int t = 0; t < P; ++t)
      st.R[t] = fmadd(static_cast<double>(b.w_[static_cast<std::size_t>(t)][i]), rv, st.R[t]);
  }
  for (int t = 0; t < P; ++t) {
    st.R[t] += str.psi(t);
    for (int j = 1; j <= K; ++j) st.Y[t][j] = fmadd(str.psi(t), tau * j, st.Y[t][j]);
  }
  if (eng) {  // the dashpot's part of the response's dissipation
    const double tc = f.T_ * st.dash.c;
    for (int j = 0; j < K; ++j) qd = fmadd(tc * st.rbd[j], st.rbd[j], qd);
  }
  st.qd = qd;
}

// Group string k's part of substep_energy: a commit's parametric work (0 for a damper's c).
template <class T>
double Cluster<T>::substep_string_energy(const SubstepGroup<T>& g, int k) const noexcept PM_NONBLOCKING {
  const SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s;
  const CBBoundary& sb = st.slow;
  const double vh = st.vhat;
  const double e = str.bank_.energy() + vh * str.bank_.flow_end(str.pi_) + 0.5 * st.mc2 * vh * vh;
  return fmadd(0.5 * sb.schur_mass * sb.v_b, sb.v_b, fmadd(0.5 * sb.k_bb * sb.u_b, sb.u_b, e));
}

// sync_boundaries(): group string k's host-rate record moves by dvb to its host's flow (a host whose
// state was set directly), and the fast side's held flow with it (vhat, the predictor's previous
// flow, the run's and the fast string's own record), so that v_n + c_n vhat, the modes' velocity,
// moves by c_n dvb as a host-rate string's v_n + c_n v_b does: the modes are carried with their
// boundary (ADR-0002 6.2's frame; at K = 1 the host-rate string's sync, to rounding). The modes
// themselves, and so the energy the predicate reads and the idle sums, do not change. Nothing moved
// (dvb 0): nothing changes, so a sync with nothing changed is no change of the step.
template <class T>
void Cluster<T>::substep_carry(SubstepGroup<T>& g, int k, double dvb) noexcept PM_NONBLOCKING {
  if (dvb == 0.0) return;
  SubstepString<T>& st = g.str_[k];
  st.vhat += dvb;
  st.vhat_prev += dvb;
  st.vrun += dvb;
  CBBoundary& fb = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s->bd_;  // held at vhat
  fb.u_b = 0.0;
  fb.v_b = fb.v_b_now = st.vhat;
}

// The start of a host step (substep_begin), per group: a fast bank changed through its setters since
// the group last looked (ModalBank's edit count: set_state, clear(), a retune, prepare(); the
// group's own steps, its runs' free_pass and apply and its in-place maps, change no count) takes its
// state as it now is, the predicate's energy e_rel and the idle relation's sums from it (they would
// otherwise run on the state before the change); and the known efforts given for the group's
// strings and rigid bodies, which make the group run this step (substep_efforts).
template <class T>
void Cluster<T>::substep_look(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    if (b.edits_ == st.edits) continue;
    st.edits = b.edits_;
    st.cached = false;
    st.e_rel = b.energy();
  }
  g.ext_ = false;
  bool banks = false;  // a known effort on a rigid body of the fast cluster
  for (int bi = 0; bi < f.n_banks_ && !banks; ++bi) {
    const double* e = &f.bank_ext_[static_cast<std::size_t>(bi) * kMaxBankPorts];
    for (int p = 0, np = f.banks_[static_cast<std::size_t>(bi)]->ports(); p < np; ++p)
      banks = banks || e[p] != 0.0;
  }
  if (banks || string_ext_pending_ || f.string_ext_pending_) substep_efforts(g);
}

// The known efforts for the group in this host step: per group string the host's (this cluster's
// row of it) plus its fast cluster's own, per rigid body the fast cluster's, taken out of the fast
// cluster's rows (its own step would otherwise apply them in one sub-step of a run) into the
// group's (SubstepString::ext, SubstepGroup::bank_ext_). With any nonzero, the group runs its fast
// side this step (the idle map takes no effort) and each sub-step of each run takes them
// (substep_load_efforts). The host's rows are cleared by its own step, as every string's.
template <class T>
void Cluster<T>::substep_efforts(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  bool any = false;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const double* h = &str_ext_[static_cast<std::size_t>(st.outer) * kMaxBankPorts];
    double* x = &f.str_ext_[static_cast<std::size_t>(st.fast) * kMaxBankPorts];
    for (int t = 0; t < st.ports; ++t) {
      st.ext[t] = (string_ext_pending_ ? h[t] : 0.0) + x[t];
      x[t] = 0.0;
      any = any || st.ext[t] != 0.0;
    }
  }
  f.string_ext_pending_ = false;  // every string of the fast cluster is the group's
  for (int bi = 0; bi < f.n_banks_; ++bi) {
    double* x = &f.bank_ext_[static_cast<std::size_t>(bi) * kMaxBankPorts];
    for (int p = 0, np = f.banks_[static_cast<std::size_t>(bi)]->ports(); p < np; ++p) {
      g.bank_ext_[bi][p] = x[p];
      x[p] = 0.0;
      any = any || g.bank_ext_[bi][p] != 0.0;
    }
  }
  g.ext_ = any;
}

// The group's known efforts into its fast cluster for its next sub-step (each of a run's K: the
// fast cluster's step applies them and clears its rows, as for any step).
template <class T>
void Cluster<T>::substep_load_efforts(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    double* x = &f.str_ext_[static_cast<std::size_t>(st.fast) * kMaxBankPorts];
    for (int t = 0; t < st.ports; ++t) x[t] = st.ext[t];
  }
  f.string_ext_pending_ = true;
  for (int bi = 0; bi < f.n_banks_; ++bi) {
    double* x = &f.bank_ext_[static_cast<std::size_t>(bi) * kMaxBankPorts];
    for (int p = 0, np = f.banks_[static_cast<std::size_t>(bi)]->ports(); p < np; ++p)
      x[p] = g.bank_ext_[bi][p];
  }
}

template <class T>
double Cluster<T>::substep_energy(const SubstepGroup<T>& g) const noexcept {
  // H_s at the host node (ADR-0002 6.2): sum_n (m (v + c vhat)^2 + k q^2) / 2 + S v_b^2 / 2 +
  // K_bb u_b^2 / 2 per string, with sum_n m (v + c vhat)^2 / 2 = sum_n m v^2 / 2 + vhat X +
  // (sum m c^2) vhat^2 / 2; then the rigid bodies and the contacts' potentials.
  const Cluster<T>& f = *g.fast_;
  double e = 0.0;
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    const CBBoundary& sb = st.slow;
    const double vh = st.vhat;
    e += str.bank_.energy() + vh * str.bank_.flow_end(str.pi_) + 0.5 * st.mc2 * vh * vh;
    e = fmadd(0.5 * sb.schur_mass * sb.v_b, sb.v_b, fmadd(0.5 * sb.k_bb * sb.u_b, sb.u_b, e));
  }
  for (int b = 0; b < f.n_banks_; ++b) e += f.banks_[static_cast<std::size_t>(b)]->energy();
  for (int c = 0; c < f.n_contacts_; ++c) {
    const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    e += cs.law.potential(cs.d);
  }
  return e;
}

// R0^(K) = K_bb (u_b + T/2 v_b) + x / T - e + (x_r / T)(v_b - vref) (substep.hpp).
template <class T>
void Cluster<T>::substep_set_r0(SubstepString<T>& st, double x, double e,
                                double vref) const noexcept PM_NONBLOCKING {
  CBBoundary& sb = st.slow;
  sb.R0 = fmadd(sb.k_bb, fmadd(0.5 * T_, sb.v_b, sb.u_b), fmadd(st.xr / T_, sb.v_b - vref, x / T_ - e));
}

template <class T>
void Cluster<T>::substep_idle_relation(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  const int K = g.K_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    const auto n = static_cast<std::size_t>(st.modes);
    if (!st.engaged) {
      double x = 0.0;  // the beta-flow change of the K free sub-steps held at vhat_prev (no jump)
      b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
        for (std::size_t i = 0; i < n; ++i)
          x = fmadd(st.fa[i], static_cast<double>(m(b.v_, i)),
                    fmadd(st.fb[i], static_cast<double>(m(b.q_, i)), x));
      });
      substep_set_r0(st, x, 0.0, st.vhat);
      continue;
    }
    // An engaged dashpot (substep.hpp): the sums of the state at the node, fa . v + fb . q and the
    // projections p_j = Phi_j . x (the last idle commit's pass formed them, else here), then the K
    // efforts of the sub-steps held at vhat_prev, their part of the beta-flow change (kappa_j e_j)
    // and psi_d <e_d>.
    double x = st.xnext;
    if (!st.cached) {
      x = 0.0;
      b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
        for (std::size_t i = 0; i < n; ++i)
          x = fmadd(st.fa[i], static_cast<double>(m(b.v_, i)),
                    fmadd(st.fb[i], static_cast<double>(m(b.q_, i)), x));
        for (int j = 0; j < K; ++j) {
          const double* pq = &st.phq[static_cast<std::size_t>(j) * n];
          const double* pv = &st.phv[static_cast<std::size_t>(j) * n];
          double p = 0.0;
          for (std::size_t i = 0; i < n; ++i)
            p = fmadd(pq[i], static_cast<double>(m(b.q_, i)),
                      fmadd(pv[i], static_cast<double>(m(b.v_, i)), p));
          st.pj[j] = p;
        }
      });
    }
    const double vref = st.vhat;
    double e[SubstepString<T>::kMaxSteps];
    double esum = 0.0;
    for (int j = 0; j < K; ++j) {
      double s = fmadd(2.0 * st.psid, vref, st.pj[j]);
      for (int i = 0; i < j; ++i) s = fmadd(st.ell[j - 1 - i], e[i], s);
      e[j] = -st.dash.g * s;
      x = fmadd(st.ku[j], e[j], x);
      esum += e[j];
    }
    substep_set_r0(st, x, st.psid * esum / K, vref);
  }
}

template <class T>
void Cluster<T>::substep_flows(const SubstepGroup<T>& g, double* v) const noexcept PM_NONBLOCKING {
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    const StringSlot& ss = strings_[static_cast<std::size_t>(st.outer)];
    v[k] = ss.hidx >= 0 ? fmadd(0.5 * ss.w, delta_[static_cast<std::size_t>(ss.hidx)], st.slow.v_b)
                        : st.slow.v_b;
  }
}

// The part of each contact's rate bound that holds for the whole step whatever the held flow: the
// rigid bodies' flows (constant without force) and |coeff| W_i sqrt(2 E) per string term.
template <class T>
void Cluster<T>::substep_bound_base(SubstepGroup<T>& g) const noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  double s2e[SubstepGroup<T>::kMaxStrings];
  for (int k = 0; k < g.n_str_; ++k) s2e[k] = std::sqrt(2.0 * g.str_[k].e_rel);
  for (int c = 0; c < g.n_con_; ++c) {
    SubstepContact& sc = g.con_[c];
    const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    double rate = 0.0;
    for (int t = 0; t < cs.count; ++t) {
      const Term& tm = f.terms_[static_cast<std::size_t>(cs.first + t)];
      const PortSlot& ps = f.ports_[static_cast<std::size_t>(tm.port)];
      if (ps.kind == 0)
        rate = fmadd(tm.coeff, f.banks_[static_cast<std::size_t>(ps.owner)]->flow_end(ps.port), rate);
    }
    for (int t = 0; t < sc.n_str; ++t) rate = fmadd(sc.w_abs[t], s2e[sc.str[t]], rate);
    sc.rate0 = rate;
  }
}

template <class T>
bool Cluster<T>::substep_can_close(const SubstepGroup<T>& g, const double* v) const noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  const bool dash = g.engaged_ > 0;
  for (int c = 0; c < g.n_con_; ++c) {
    const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    if (cs.d > 0.0 || cs.F_prev != 0.0) return true;
    const SubstepContact& sc = g.con_[c];
    double rate = sc.rate0;  // an upper bound of the compression rate over the step
    for (int t = 0; t < sc.n_str; ++t) {
      const int k = sc.str[t];
      const SubstepString<T>& st = g.str_[k];
      rate = fmadd(sc.w_jump[t], std::fabs(v[k] - st.vhat), fmadd(sc.c_psi[t], v[k], rate));
      // An engaged dashpot's work into the modes (header comment): sqrt(T c / 2) |psi_d vhat|.
      if (dash && st.engaged) rate = fmadd(sc.w_abs[t] * st.dterm, std::fabs(v[k]), rate);
    }
    if (fmadd(T_ * (1.0 + 1e-6), std::fmax(rate, 0.0), cs.d) >= 0.0) return true;
  }
  return false;
}

template <class T>
bool Cluster<T>::substep_accepted(const SubstepGroup<T>& g, const double* v,
                                  bool final_run) const noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  double dv[SubstepGroup<T>::kMaxStrings];
  for (int k = 0; k < g.n_str_; ++k) dv[k] = v[k] - g.str_[k].vrun;
  if (g.fallback_) {  // committed once vhat has converged (ADR-0002 6.5 item 6): a Newton failure
    for (int k = 0; k < g.n_str_; ++k)
      if (!(std::fabs(dv[k]) <= 1e-12 * std::fmax(std::fabs(v[k]), std::fabs(g.str_[k].vrun)))) return false;
    return true;
  }
  // While a rerun can follow, the superposed laws must hold to kSubstepRelTol (a rerun from the
  // solved flow then polishes the forces, as 5.4's last Newton step does); the final run is judged
  // by 5.4's joint tolerance, whose miss is the Newton failure of ADR-0002 6.5 item 6. The rounding
  // term is 5.4's, with eps of double, in every build: the motion judged is the fast solve's
  // prediction (xs, xe) superposed in double, as a host-rate contact's is. In float each run's
  // state rounds differently, so the solved flow moves at that level from run to run and the
  // superposition does not shrink below it: there every run is judged by 5.4's tolerance, and a
  // contact that stays above it after its runs counts as a Newton failure (rare; PROGRESS.md).
  constexpr bool exact = static_cast<double>(std::numeric_limits<T>::epsilon()) <= kContactEps;
  const double rel_tol = exact && !final_run ? kSubstepRelTol : kContactRelTol;
  for (int c = 0; c < g.n_con_; ++c) {
    const SubstepContact& sc = g.con_[c];
    const ContactLaw& law = f.contacts_[static_cast<std::size_t>(c)].law;
    double off0 = 0.0;
    for (int i = 0; i < g.K_; ++i) {
      double off1 = 0.0;
      for (int t = 0; t < sc.n_str; ++t)
        off1 = fmadd(sc.coeff[t] * dv[sc.str[t]], g.str_[sc.str[t]].Y[sc.port[t]][i + 1], off1);
      const double d0 = sc.xs[i] + off0;  // the solve's predicted motion, superposed
      const double d1 = sc.xe[i] + off1;
      ContactLaw::Eval ev;
      if (d0 > 0.0 || d1 > 0.0) {
        ev = law.eval(d0, d1, f.T_);
        ++law_evaluations_;
      }
      const double F = sc.F[i];
      const double tol = fmadd(rel_tol, std::fmax(std::fabs(F), kContactTinyForce),
                               8.0 * kContactEps * ev.dphi *
                                   (std::fabs(d0) + std::fabs(d1 - d0) + std::fabs(off0) + std::fabs(off1)));
      if (!(std::fabs(F - ev.phi) <= tol)) return false;
      off0 = off1;
    }
  }
  return true;
}

template <class T>
void Cluster<T>::substep_snapshot(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
      for (std::size_t i = 0; i < static_cast<std::size_t>(st.modes); ++i) {
        st.q0[i] = m(b.q_, i);
        st.v0[i] = m(b.v_, i);
      }
    });
  }
  for (int b = 0; b < f.n_banks_; ++b) {
    g.bank_q0_[b] = static_cast<double>(f.banks_[static_cast<std::size_t>(b)]->q_[0]);
    g.bank_v0_[b] = static_cast<double>(f.banks_[static_cast<std::size_t>(b)]->v_[0]);
  }
  for (int c = 0; c < g.n_con_; ++c) {
    const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    g.con_[c].d0 = cs.d;
    g.con_[c].F_prev = cs.F_prev;
    g.con_[c].F_prev2 = cs.F_prev2;
  }
  g.fast_failures0_ = f.newton_failures_;
  g.fast_time0_ = f.sample_time_;
  g.fast_tick0_ = f.tick_;
}

template <class T>
void Cluster<T>::substep_restore(SubstepGroup<T>& g) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
      for (std::size_t i = 0; i < static_cast<std::size_t>(st.modes); ++i) {
        m(b.q_, i) = st.q0[i];
        m(b.v_, i) = st.v0[i];
      }
    });
    b.touch();
    b.recompute_flows();
  }
  for (int b = 0; b < f.n_banks_; ++b) {
    ModalBank<T>& bank = *f.banks_[static_cast<std::size_t>(b)];
    bank.q_[0] = static_cast<T>(g.bank_q0_[b]);
    bank.v_[0] = static_cast<T>(g.bank_v0_[b]);
    bank.touch();
    bank.recompute_flows();
  }
  for (int c = 0; c < g.n_con_; ++c) {
    ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    cs.d = g.con_[c].d0;
    cs.F_prev = g.con_[c].F_prev;
    cs.F_prev2 = g.con_[c].F_prev2;
  }
  f.newton_failures_ = g.fast_failures0_;
  f.sample_time_ = g.fast_time0_;
  f.tick_ = g.fast_tick0_;
}

// One run of the fast side over the host step, held at vrun[k] for group string k (ADR-0002
// 6.5 item 2): the snapshot (first run) or its restore, the jump, K steps of the fast cluster
// (its contacts by 5.4 at step tau; a rerun's warm starts are the previous run's forces), and
// R0^(K) of the run with its contact forces frozen.
template <class T>
template <bool Audit>
void Cluster<T>::substep_run(SubstepGroup<T>& g, const double* vrun) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  if (!g.snap_) {
    substep_snapshot(g);
    g.snap_ = true;
  } else {
    substep_restore(g);
  }
  const int K = g.K_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    if (st.stale) substep_response(g, k);  // after a commit, at its first run
    st.cached = false;
    st.ddrun = 0.0;
    st.dcross = 0.0;
    CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    ModalBank<T>& b = str.bank_;
    st.vrun = vrun[k];
    const double dv = vrun[k] - st.vhat;  // the jump keeps v_n + c_n vhat continuous
    if (dv != 0.0) {
      b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
        for (std::size_t i = 0; i < static_cast<std::size_t>(st.modes); ++i)
          m(b.v_, i) = static_cast<T>(fmadd(-st.c[i], dv, static_cast<double>(m(b.v_, i))));
      });
      b.touch();
      b.recompute_flows();
    }
    CBBoundary& fb = *str.bd_;
    fb.u_b = 0.0;
    fb.v_b = fb.v_b_now = vrun[k];
    st.flowb0 = b.flow_end(str.pi_);
    st.eacc = 0.0;
    st.drun = 0.0;
    st.cross = 0.0;
  }
  for (int c = 0; c < g.n_con_; ++c) g.con_[c].d[0] = f.contacts_[static_cast<std::size_t>(c)].d;
  g.bank_diss_ = 0.0;
  g.gross_ = 0.0;
  g.extw_ = 0.0;
  double warm[SubstepGroup<T>::kMaxContacts] = {};
  for (int i = 0; i < K; ++i) {
    if (g.ext_) substep_load_efforts(g);  // the host step's known efforts, in every sub-step
    if constexpr (Audit) {
      for (int k = 0; k < g.n_str_; ++k) {
        SubstepString<T>& st = g.str_[k];
        const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
        b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
          for (std::size_t n = 0; n < static_cast<std::size_t>(st.modes); ++n)
            st.vscr[n] = static_cast<double>(m(b.v_, n));
        });
      }
    }
    if (g.runs_ > 0) {
      for (int c = 0; c < g.n_con_; ++c) warm[c] = g.warm_[i][c];
      f.warm_override_ = warm;
    }
    f.template step<Audit>();
    f.warm_override_ = nullptr;
    for (int c = 0; c < g.n_con_; ++c) {
      const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
      const double F = f.F_[static_cast<std::size_t>(c)];
      g.con_[c].F[i] = F;
      g.con_[c].d[i + 1] = cs.d;
      g.con_[c].xs[i] = cs.state.start_compression;
      g.con_[c].xe[i] = fmadd(-cs.state.half_T_b, F, cs.state.start_compression + cs.state.free_increment);
    }
    for (int k = 0; k < g.n_str_; ++k) {  // sum_i psi_i e_i of this sub-step (the solved efforts)
      SubstepString<T>& st = g.str_[k];
      const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
      const double* e = &f.str_eff_[static_cast<std::size_t>(st.fast) * kMaxBankPorts];
      double a = 0.0;
      for (int t = 0; t < st.ports; ++t) a = fmadd(str.psi(t), e[t], a);
      if (g.ext_)  // and the known ones: interior efforts of the string as well
        for (int t = 0; t < st.ports; ++t) a = fmadd(str.psi(t), st.ext[t], a);
      st.eacc += a;
      if constexpr (Audit) {
        const ModalBank<T>& b = str.bank_;
        st.drun += b.last_audit().dissipated;
        const auto n = static_cast<std::size_t>(st.modes);
        const double* rho = &st.rho[static_cast<std::size_t>(i) * n];
        double x = st.cross;
        b.with_modes([&](auto mm) noexcept PM_NONBLOCKING {
          for (std::size_t m = 0; m < n; ++m)
            x = fmadd(rho[m], 0.5 * (st.vscr[m] + static_cast<double>(mm(b.v_, m))), x);
        });
        st.cross = x;
        if (st.engaged) {  // the dashpot's T c fbar^2 as the fast cluster books it, and its cross term
          const double fbar = 0.5 * (st.dash.f0 + str.flow_end(st.dport));
          const double tc = f.T_ * st.dash.c;
          st.ddrun = fmadd(tc * fbar, fbar, st.ddrun);
          st.dcross = fmadd(tc * fbar, st.rbd[i], st.dcross);
        }
      }
    }
    if constexpr (Audit) {
      for (int b = 0; b < f.n_banks_; ++b)
        g.bank_diss_ += f.banks_[static_cast<std::size_t>(b)]->last_audit().dissipated;
      g.gross_ += f.audit_.gross_work;
      if (g.ext_) g.extw_ += f.audit_.ext_work;  // the known efforts' work at the run's motion
    }
  }
  for (int i = 0; i < K; ++i)
    for (int c = 0; c < g.n_con_; ++c) g.warm_[i][c] = g.con_[c].F[i];
  g.fallback_ = f.newton_failures_ != g.fast_failures0_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    substep_set_r0(st, str.bank_.flow_end(str.pi_) - st.flowb0, st.eacc / K, st.vrun);
  }
  ++g.runs_;
  ++g.total_runs_;
}

// A group whose contact is live, or can close within the step at the predicted flow, runs at once
// at that flow, so that its P_max runs fit in P_max host solves (ADR-0002 6.10); the host solve then
// checks it. Any other group loads the idle relation; the predicate is evaluated again at every
// host solve, where a group it finds closable starts with the solves that are left.
template <class T>
template <bool Audit>
void Cluster<T>::substep_begin() noexcept PM_NONBLOCKING {
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    g.runs_ = 0;
    g.active_ = g.snap_ = g.accepted_ = g.failed_ = g.fallback_ = false;
    substep_look(g);  // a state set directly since the last step; the known efforts (ext_)
    double v[SubstepGroup<T>::kMaxStrings];  // the extrapolated flow 2 vhat_prev - vhat_prev2
    for (int k = 0; k < g.n_str_; ++k) v[k] = fmadd(2.0, g.str_[k].vhat, -g.str_[k].vhat_prev);
    substep_bound_base(g);
    // A live contact, one that can close, a known effort (the idle map takes none) and the
    // reference run the fast side.
    if (g.explicit_ || g.ext_ || substep_can_close(g, v)) {
      g.active_ = true;
      substep_run<Audit>(g, v);
    } else {
      substep_idle_relation(g);
    }
  }
}

template <class T>
void Cluster<T>::recompute_r0h() noexcept PM_NONBLOCKING {
  for (int a = 0; a < n_hport_; ++a) R0H_[static_cast<std::size_t>(a)] = 0.0;
  for (int s = 0; s < n_strings_; ++s) add_free_reaction(strings_[static_cast<std::size_t>(s)]);
}

// The passes (ADR-0002 6.5), at most P_max host solves in all (6.10): a run may follow a solve only
// while solves are left, so every group is judged at the last solve by 5.4's tolerance and a group
// that started late has as many runs as solves were left. A contact first found closable at the
// last solve still runs, and the host is solved once more (P_max + 1 solves): leaving it idle would
// store its potential with no work booked. It needs the solved flow at the last solve to cross the
// predicate's bound, which the earlier solves' flows did not; substep_max_solves() reports it.
template <class T>
template <bool Audit>
void Cluster<T>::substep_passes(std::uint64_t failures0) noexcept PM_NONBLOCKING {
  constexpr int kMaxPasses = SubstepGroup<T>::kMaxPasses;
  int solves = 1;
  double v[SubstepGroup<T>::kMaxStrings];
  for (;;) {
    host_deltas();  // the solved host motion: vhat = v_b + delta / 2 per sub-stepped string
    const bool last_solve = solves >= kMaxPasses;
    bool ran = false;
    for (int gi = 0; gi < n_groups_; ++gi) {
      SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
      substep_flows(g, v);
      if (!g.active_) {
        if (substep_can_close(g, v)) {
          g.active_ = true;
          substep_run<Audit>(g, v);
          ran = true;
        }
        continue;
      }
      for (int k = 0; k < g.n_str_; ++k) g.str_[k].vjudged = v[k];
      const bool final_run = last_solve || g.runs_ >= kMaxPasses;  // no rerun can follow
      if (substep_accepted(g, v, final_run)) {
        g.accepted_ = true;
      } else {
        g.accepted_ = false;
        if (!final_run) {
          substep_run<Audit>(g, v);
          ran = true;
        }
      }
    }
    if (!ran) break;
    // The host step again, with the runs' contact forces frozen in R0^(K); only the last solve's
    // outcome counts for the host-rate contacts.
    recompute_r0h();
    newton_failures_ = failures0;
    host_free_phase();
    solve_phase();
    ++solves;
  }
  deltas_fresh_ = true;  // apply_phase uses the last solve's deltas as formed above
  last_solves_ = solves;
  if (solves > max_solves_) max_solves_ = solves;
}

template <class T>
template <bool Audit>
void Cluster<T>::substep_idle_commit(SubstepGroup<T>& g, const double* v,
                                     [[maybe_unused]] bool& booked) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  const int K = g.K_;
  double dy[SubstepGroup<T>::kMaxStrings][SubstepString<T>::kMaxPorts] = {};
  [[maybe_unused]] double diss = 0.0;
  [[maybe_unused]] double damper = 0.0;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    const double dv = v[k] - st.vhat;
    if (st.engaged) {
      // An engaged dashpot (substep.hpp): its K efforts at the solved flow, the projections moved
      // by the jump (p_j + dv pij_j); then one pass over the modes (fused_idle). Its dissipation
      // tau c sum_j fbar_j^2, fbar_j = s_j (1 - g Y_dd) / 2.
      double ed[SubstepString<T>::kMaxSteps];
      double esum = 0.0;
      [[maybe_unused]] double dd = 0.0;
      const double gg = st.dash.g;
      const double fl = fmadd(-gg, st.ydd, 1.0);
      const double tc = f.T_ * st.dash.c;
      for (int j = 0; j < K; ++j) {
        double s = fmadd(2.0 * st.psid, v[k], fmadd(dv, st.pij[j], st.pj[j]));
        for (int i = 0; i < j; ++i) s = fmadd(st.ell[j - 1 - i], ed[i], s);
        ed[j] = -gg * s;
        esum += ed[j];
        if constexpr (Audit) {
          const double fbar = 0.5 * s * fl;
          dd = fmadd(tc * fbar, fbar, dd);
        }
      }
      // fused_idle reads the bank's block columns from their base pointers (ModeColumn::data()):
      // contiguous on an arena bank, in blocks on a StringLayout string's (Blocked addressing).
      substep_detail::IdleRow<T> row;
      row.n = static_cast<std::size_t>(st.modes);
      row.q = b.q_.data();
      row.v = b.v_.data();
      row.mass = b.mass_.data();
      row.stiff = b.stiff_.data();
      for (int t = 0; t < st.ports; ++t) row.w[t] = b.w_[static_cast<std::size_t>(t)].data();
      row.c = st.c.data();
      row.aqq = st.aqq.data();
      row.aqv = st.aqv.data();
      row.avq = st.avq.data();
      row.avv = st.avv.data();
      row.fa = st.fa.data();
      row.fb = st.fb.data();
      row.uq = st.uq.data();
      row.uv = st.uv.data();
      row.phq = st.phq.data();
      row.phv = st.phv.data();
      substep_detail::IdleSums sums;
      if (b.contiguous_) [[likely]]
        substep_detail::fused_idle_pk<T, Audit>(st.ports, K, row, dv, ed, sums);
      else
        substep_detail::fused_idle_pk<T, Audit>(st.ports, K, row, dv, ed, sums, b.q_.offsets());
      b.touch();
      b.recompute_flows();
      st.e_rel = 0.5 * sums.e2;
      if constexpr (Audit) {
        // The modes' energy change is -D_modal - D_dash - tau psi_d vhat sum_j e_j: the last term is
        // work through the boundary, which the slow equation's -psi_d <e_d> carries.
        diss += fmadd(-f.T_ * st.psid * v[k], esum, 0.5 * (sums.e2j - sums.e2));
        damper += dd;
      }
      for (int t = 0; t < st.ports; ++t) dy[k][t] = fmadd(str.psi(t), T_ * v[k], sums.dy[t]);
      // The step's sum over sub-steps of psi_d e_d (telemetry, as a run's eacc), and the next idle
      // relation's sums (substep_idle_relation).
      st.eacc = st.psid * esum;
      st.xnext = sums.x;
      for (int j = 0; j < K; ++j) st.pj[j] = sums.p[j];
      st.cached = true;
      continue;
    }
    double e = 0.0;
    [[maybe_unused]] double ej = 0.0;
    b.with_modes([&](auto mm) noexcept PM_NONBLOCKING {
      for (std::size_t i = 0; i < static_cast<std::size_t>(st.modes); ++i) {
        const double q = static_cast<double>(mm(b.q_, i));
        const double vj = fmadd(-st.c[i], dv, static_cast<double>(mm(b.v_, i)));  // the jump
        const T q1 = static_cast<T>(fmadd(st.aqq[i], q, st.aqv[i] * vj));         // A^K
        const T v1 = static_cast<T>(fmadd(st.avq[i], q, st.avv[i] * vj));
        mm(b.q_, i) = q1;
        mm(b.v_, i) = v1;
        const double m = static_cast<double>(mm(b.mass_, i));
        const double kk = static_cast<double>(mm(b.stiff_, i));
        const double qn = static_cast<double>(q1);
        const double vn = static_cast<double>(v1);
        e = fmadd(m * vn, vn, fmadd(kk * qn, qn, e));
        if constexpr (Audit) ej = fmadd(m * vj, vj, fmadd(kk * q, q, ej));
        const double dq = qn - q;
        for (int t = 0; t < st.ports; ++t)
          dy[k][t] = fmadd(static_cast<double>(mm(b.w_[static_cast<std::size_t>(t)], i)), dq, dy[k][t]);
      }
    });
    b.touch();
    b.recompute_flows();
    st.e_rel = 0.5 * e;
    // Free modes dissipate exactly their energy decrease (ADR-0001 2.3).
    if constexpr (Audit) diss += 0.5 * (ej - e);
    for (int t = 0; t < st.ports; ++t) dy[k][t] = fmadd(str.psi(t), T_ * v[k], dy[k][t]);
  }
  // The rigid bodies' K free sub-steps in closed form (substep_prepare checked c_q = delta = 0):
  // the velocity holds, so the flows do too, and q moves by T v; nothing is dissipated.
  for (int bi = 0; bi < f.n_banks_; ++bi) {
    ModalBank<T>& bank = *f.banks_[static_cast<std::size_t>(bi)];
    bank.q_[0] = static_cast<T>(fmadd(T_, static_cast<double>(bank.v_[0]), static_cast<double>(bank.q_[0])));
    bank.touch();
  }
  for (int c = 0; c < g.n_con_; ++c) {
    ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    double dd = 0.0;
    double rate1 = 0.0;
    for (int t = 0; t < cs.count; ++t) {
      const Term& tm = f.terms_[static_cast<std::size_t>(cs.first + t)];
      const PortSlot& ps = f.ports_[static_cast<std::size_t>(tm.port)];
      if (ps.kind == 0) {
        const double vb = f.banks_[static_cast<std::size_t>(ps.owner)]->flow_end(ps.port);
        dd = fmadd(tm.coeff, T_ * vb, dd);
        rate1 = fmadd(tm.coeff, vb, rate1);
        continue;
      }
      int k = 0;
      while (g.str_[k].fast != ps.owner) ++k;
      const CBString<T>& str = *f.strings_[static_cast<std::size_t>(ps.owner)].s;
      dd = fmadd(tm.coeff, dy[k][ps.port], dd);
      rate1 = fmadd(tm.coeff, fmadd(str.psi(ps.port), v[k], str.bank_.flow_end(ps.port)), rate1);
    }
    cs.d += dd;
    cs.F_prev2 = cs.F_prev;
    cs.F_prev = 0.0;
    f.F_[static_cast<std::size_t>(c)] = 0.0;
    g.con_[c].mean_force = 0.0;
    g.con_[c].on_substeps = 0;
    cs.state.force = 0.0;
    cs.state.compression = cs.d;
    cs.state.rate = rate1;
    cs.state.iterations = 0;
    cs.state.active = false;
    cs.state.converged = true;
  }
  f.sample_time_ += K;
  f.tick_ = (f.tick_ + K) % kControlPeriod;
  if constexpr (Audit) {
    audit_.dissipated += diss;
    audit_.damper_dissipated += damper;
    if (g.n_con_ > 0) {  // its contacts stay open: each does no work
      audit_.contact_actual_dissipated_min =
          booked ? std::fmin(audit_.contact_actual_dissipated_min, 0.0) : 0.0;
      booked = true;
    }
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::substep_active_commit(SubstepGroup<T>& g, const double* v,
                                       [[maybe_unused]] bool& booked) noexcept PM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  const int K = g.K_;
  double dv[SubstepGroup<T>::kMaxStrings];
  [[maybe_unused]] double diss = 0.0;
  [[maybe_unused]] double damper = 0.0;
  for (int k = 0; k < g.n_str_; ++k) {  // the K-step response to vhat - vhat_run (ADR-0002 6.5 item 4)
    SubstepString<T>& st = g.str_[k];
    ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    dv[k] = v[k] - st.vrun;
    if (dv[k] != 0.0) {
      b.with_modes([&](auto m) noexcept PM_NONBLOCKING {
        for (std::size_t i = 0; i < static_cast<std::size_t>(st.modes); ++i) {
          m(b.q_, i) = static_cast<T>(fmadd(dv[k], st.rq[i], static_cast<double>(m(b.q_, i))));
          m(b.v_, i) = static_cast<T>(fmadd(dv[k], st.rv[i], static_cast<double>(m(b.v_, i))));
        }
      });
      b.touch();
      b.recompute_flows();
    }
    st.e_rel = b.energy();
    // The superposed trajectory's modal dissipation: the run's, the cross term and the response's.
    if constexpr (Audit) {
      diss += st.drun + fmadd(2.0 * dv[k], st.cross, dv[k] * dv[k] * st.qd);
      if (st.engaged) {  // an engaged dashpot's: the run's and its cross term (qd holds the response's)
        const double tc = f.T_ * st.dash.c;
        double qdd = 0.0;
        for (int j = 0; j < K; ++j) qdd = fmadd(tc * st.rbd[j], st.rbd[j], qdd);
        diss += fmadd(2.0 * dv[k], st.dcross, st.ddrun);
        damper += fmadd(2.0 * dv[k], st.dcross, fmadd(dv[k] * dv[k], qdd, st.ddrun));
      }
    }
  }
  [[maybe_unused]] double cdiss = 0.0;
  [[maybe_unused]] double cact = 0.0;
  [[maybe_unused]] double cmin = 0.0;
  for (int c = 0; c < g.n_con_; ++c) {
    const SubstepContact& sc = g.con_[c];
    ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    double off = 0.0;
    double roff = 0.0;
    for (int t = 0; t < sc.n_str; ++t) {
      const SubstepString<T>& st = g.str_[sc.str[t]];
      off = fmadd(sc.coeff[t] * dv[sc.str[t]], st.Y[sc.port[t]][K], off);
      roff = fmadd(sc.coeff[t] * dv[sc.str[t]], st.R[sc.port[t]], roff);
    }
    cs.d = sc.d[K] + off;
    cs.state.compression = cs.d;
    cs.state.rate += roff;
    double fsum = 0.0;
    int on = 0;
    for (int i = 0; i < K; ++i) {
      fsum += sc.F[i];
      on += sc.F[i] != 0.0 ? 1 : 0;
    }
    g.con_[c].mean_force = fsum / K;
    g.con_[c].on_substeps = on;
    if constexpr (Audit) {  // the laws at the committed motion
      double off0 = 0.0;
      for (int i = 0; i < K; ++i) {
        double off1 = 0.0;
        for (int t = 0; t < sc.n_str; ++t)
          off1 = fmadd(sc.coeff[t] * dv[sc.str[t]], g.str_[sc.str[t]].Y[sc.port[t]][i + 1], off1);
        const double d0 = sc.d[i] + off0;
        const double d1 = sc.d[i + 1] + off1;
        ContactLaw::Eval ev;
        if (d0 > 0.0 || d1 > 0.0) ev = cs.law.eval(d0, d1, f.T_);
        cdiss = fmadd(ev.phi - ev.fe, d1 - d0, cdiss);
        const double w = (sc.F[i] - ev.fe) * (d1 - d0);
        cact += w;
        cmin = (c == 0 && i == 0) ? w : std::fmin(cmin, w);
        off0 = off1;
      }
    }
  }
  if constexpr (Audit) {
    if (g.ext_) {  // the known efforts' work: the run's, and the superposition's e dv Y_i(K)
      double w = g.extw_;
      for (int k = 0; k < g.n_str_; ++k) {
        const SubstepString<T>& st = g.str_[k];
        for (int t = 0; t < st.ports; ++t) w = fmadd(st.ext[t] * dv[k], st.Y[t][K], w);
      }
      audit_.ext_work += w;
    }
    audit_.dissipated += diss + g.bank_diss_ + cdiss;
    audit_.damper_dissipated += damper;
    audit_.contact_dissipated += cdiss;
    audit_.contact_actual_dissipated += cact;
    // The least over every contact of the step: the host-rate ones (apply_phase) and each group's.
    audit_.contact_actual_dissipated_min =
        booked ? std::fmin(audit_.contact_actual_dissipated_min, cmin) : cmin;
    booked = true;
    audit_.gross_work += g.gross_;
  }
}

template <class T>
template <bool Audit>
void Cluster<T>::substep_commit(std::uint64_t failures0) noexcept PM_NONBLOCKING {
  bool failed = false;
  bool booked = n_contacts_ > 0;  // apply_phase booked the host-rate contacts' least work
  double v[SubstepGroup<T>::kMaxStrings];
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    Cluster<T>& f = *g.fast_;
    for (int k = 0; k < g.n_str_; ++k) {  // the boundary's step-mean flow, as the host moved it
      const SubstepString<T>& st = g.str_[k];
      v[k] = 0.5 * (strings_[static_cast<std::size_t>(st.outer)].vb0 + st.slow.v_b);
    }
    if (g.active_) {
      if (g.explicit_) {  // the reference (testing aid): a run from the solved flow, no superposition
        const int runs = g.runs_;
        substep_run<Audit>(g, v);
        g.runs_ = runs;
      }
      substep_active_commit<Audit>(g, v, booked);
      g.failed_ = !g.accepted_;
      ++g.active_steps_;
      if (g.runs_ > g.max_runs_) g.max_runs_ = g.runs_;
      if (g.failed_ || g.fallback_) {
        ++g.failures_;
        failed = true;
      }
    } else {
      substep_idle_commit<Audit>(g, v, booked);
      ++g.idle_steps_;
    }
    for (int k = 0; k < g.n_str_; ++k) {
      SubstepString<T>& st = g.str_[k];
      st.vhat_prev = st.vhat;
      st.vhat = v[k];
      CBBoundary& fb = *f.strings_[static_cast<std::size_t>(st.fast)].s->bd_;
      fb.u_b = 0.0;
      fb.v_b = fb.v_b_now = v[k];
    }
  }
  if (failed && newton_failures_ == failures0) ++newton_failures_;  // once per step
}

}  // namespace pm
