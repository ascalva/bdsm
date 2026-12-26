#pragma once
// -- Junctions / Cluster's sub-stepped path: the host step of keys that run K sub-steps per step ------------
// OBJECT:    the definitions of Cluster's sub-stepped path (ADR-0002 section 6, built as step A6),
//            included at the end of cluster.hpp: per host step, each sub-stepped group's relation on
//            its host rows, its runs of the fast side within the passes of host solves, and its
//            commit (the idle path's collapsed map, or a run superposed onto the solved flow) with
//            its energy audit; at plan time and at commits, prepare()'s checks and the tables.
// INVARIANT: a committed host step holds each group string's slow equation at the committed motion
//            (in double, to 1e-12 of the largest reaction) and books every change of the stored
//            energy: E+ - E = ext_work - dissipated + parametric_work per step, exactly in exact
//            arithmetic and in double well within T3's 1e-9 of the step's scale (the per-step
//            balance check, ADR-0001 7); no contact closes on the idle path (its bound errs toward
//            running); a step takes at most P_max runs per group, and P_max host solves plus at most
//            one per group first found closable at the P_max-th solve or later; it counts at most one
//            Newton failure; prepare() refuses, before it changes anything, a group whose fast side it
//            could not step (substep_check); the per-sample functions never allocate, lock or call the
//            system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_substep.cpp's "Sub-stepping: the T3 matrix", "Sub-stepping: the slow equation
//            holds at the committed motion" and "Sub-stepping: the idle path runs nothing";
//            test_substep_dampers.cpp's "Damped sub-stepping: T3 across engagement changes, in
//            contact and idle" and "Damped sub-stepping: no closure is missed with a dashpot
//            engaged"; test_substep_review.cpp's "Sub-stepping review: host solves per step at most
//            P_max", "Sub-stepping verification: a contact that a host solve's flow closes starts late
//            and closes", "Sub-stepping verification: one Newton failure per step across the passes'
//            host solves" and "Sub-stepping review: the audit's least contact work is the least over
//            every contact"; test_substep_contract.cpp (prepare()'s refusals, a state set directly,
//            sync_boundaries(), known efforts, retunes, the held state); property: test_fuzz.cpp's
//            "T4 stability fuzz with sub-stepped keys in double" and test_substep_fuzz.cpp's
//            configuration fuzz; test_realtime.cpp's "T5 and ADR-0002 6.10: sub-stepped steps
//            allocate nothing and keep the law-evaluation bound"; static: BDSM_NONBLOCKING, by
//            -Werror=function-effects in the tests wherever the compiler has it (clang 20+); and at
//            run time CI's rtsan job (RealtimeSanitizer).
// SEE:       ADR-0002 6.2-6.10 (the scheme, its energy, the hybrid relation, the passes, the idle
//            path); ADR-0001 1 ("Sub-stepped components"), 5.4 (the contact solve and its tolerance),
//            6 (the per-sample schedule), 7 (the energy audit); substep.hpp (the model, the data and
//            the formulas); substep_idle.hpp (the idle passes over the modes); cluster.hpp
//            (Cluster::step, which calls this path, and the declarations).
//
// This file is the how; substep.hpp is the what: the fast and slow sides, the held flow vhat and the
// node jump, the slow equation, the hybrid relation Rbar = Z^(K) delta + R0^(K), the dashpot's
// collapsed coupled map, the tables. Every function here is a Cluster member: the host cluster runs
// each group it holds, and reaches into the group's fast cluster, its banks and strings as their
// friend.
//
// One host step (Cluster::step: ADR-0001 6's schedule with ADR-0002 6.5's passes), numbered as
// step()'s phases are (cluster.hpp's phase table):
//
//   phase            function               what happens to a group
//   3 begin          substep_begin          take a state set directly and the known efforts
//                                           (substep_look); a live or closable contact, a known
//                                           effort or the explicit reference runs the fast side at
//                                           the extrapolated flow (substep_run), else the idle
//                                           relation (substep_idle_relation): R0^(K) either way
//   4-6 first solve  (Cluster::step)        free_phase adds w R0^(K) to the host row, in string
//                                           order; host_free_phase and solve_phase solve the host
//                                           (its elimination, junctions and host-rate contacts: one
//                                           joint Newton, ADR-0001 5.4 unchanged)
//   7 passes         substep_passes         at each solve's flow: an idle group the bound now finds
//                                           closable starts running; a running group is judged
//                                           (substep_accepted) and runs again if it misses; after
//                                           any run the host is solved again (phases 5 and 6)
//   8 apply          apply_phase            the host and its host-rate strings; each sub-stepped
//                                           string's reaction Z^(K) delta + R0^(K) loads its host
//                                           row, and its slow record advances
//   9 commit         substep_commit         at vhat = the boundary's step-mean flow: the idle map
//                                           (substep_idle_commit) or the last run superposed
//                                           (substep_active_commit), the audit; the held flows move
//
// Phases 3, 7 and 9 have a body per group (substep_begin_group, substep_judge and substep_run,
// substep_commit_group). The begin, the run and the commit read the host and write the group alone; the
// judge also counts its law evaluations in the host. What crosses the groups, the host's rows, solves and
// counts, and the audit's sums, stays with the phase, in group order. So a job (cluster_job.hpp) runs the
// groups' begins, runs and commits as units, on any participants, and keeps the rest, the judging
// included, on its driver.
//
// Quiet keys (cluster_quiet.hpp). Nearly all the time nothing touches a key's strings, and a certificate can
// say so for thousands of steps ahead. A group that has one is quiet: no pass asks the predicate about it,
// its commit is the idle one with what nobody reads left out, and forms the coming step's relation as well,
// so that its begin has nothing to do but after an event. The bits are the same. The functions below are the
// path of every other group, which the overview describes, and of an audited step.
//
// The "can close within the step" predicate (substep_can_close; ADR-0002 6.6 left its form to the
// implementation). The idle map is exact only while every contact's force is zero in every
// sub-step, and a closure it missed would store the felt's potential V(d) with no work booked; so
// the predicate errs toward running. A contact is live if d > 0 or it had a force last step.
// Otherwise it can close unless a bound on its compression rate over the whole step keeps
// d + T rate below zero. Without contact force each mode's energy is non-increasing within the step,
// so a string's modal flow at port i is at most
//
//   |sum_n w_in v_n| <= W_i (sqrt(2 E) + sqrt(sum_n m_n c_n^2) |vhat_new - vhat_old|)
//
// at every sub-step (Cauchy-Schwarz, then Minkowski for the jump), with E the modal energy at the
// last node (SubstepString::e_rel); the constraint mode's part is psi_i vhat exactly, and a rigid
// hammer's flow is constant. So a contact's rate is at most its hammer's term coeff v_h plus, per
// string term, |coeff| W_i (sqrt(2 E) + sqrt(sum m c^2) |dv|) + coeff psi_i vhat. An engaged
// dashpot can feed the modes: its power into them, -c fbar (fbar - psi_d vhat), is at most
// c (psi_d vhat)^2 / 4 (in the discrete energy identity as well), so over the step sqrt(2 E) grows by
// at most sqrt(T c / 2) |psi_d vhat|, which the bound adds per string term. The bound is evaluated at
// the step's start at the extrapolated flow (a group it finds closable runs before the first host
// solve) and again at every host solve, so a closure that another key's passes cause is not missed.
//
// Runs and passes (ADR-0002 6.5). A run is K steps of the fast cluster at tau with each string held
// at vrun (substep_run). The first run of a step snapshots the fast side's state; every later one
// restores it, so each run starts the host step afresh. The contacts are solved by ADR-0001 5.4 at
// step tau, unchanged (the scalar solve with its retries, the joint Newton, the checked fallback); a
// rerun starts each sub-step's solve at the previous run's force there. A run leaves R0^(K) with its
// contact forces frozen. The host is then solved again with every group's R0^(K) (its host-rate
// contacts solved again too), and each running group is judged at the new flow: every contact's law
// must hold, in every sub-step, at the run's predicted motion shifted by the superposition's offsets
// to that flow (substep_accepted). In double a run is accepted while a rerun can follow only at
// 1e-12 of each force, so that the rerun polishes the forces as 5.4's last Newton step does; a run
// no rerun can follow is judged by 5.4's 1e-9, and a miss there, or an inner solve that fell back,
// counts as a Newton failure (a run whose inner solve fell back is committed once vhat has converged
// to 1e-12, or when no rerun can follow). An engaged dashpot is stepped explicitly in a run, by the
// fast cluster on the group's committed record (its terms, its admittance entries and the string's
// reaction), and the superposition and the audit take the coupled unit response (substep.hpp,
// "A damper"). At most P_max = 4 runs per group and P_max host solves; a group first found closable
// at the last solve still runs, and the host is solved once more (substep_max_solves() reports it).
// The first run starts at the extrapolated flow 2 vhat - vhat_prev, not ADR-0002 6.5 item 1's
// predictor (the exact linear part plus the extrapolated contact remainder): that predictor is a
// later step, gated on its own accuracy check (the A6 review's decision 4, docs/PROGRESS.md).
//
// One pass (SubstepGroup::one_pass; ADR-0016). On strings whose contacts and dampers keep their touches (the
// piano's keys), what a contact point does in sub-step j is its free motion plus psi_ij vhat - S_ij (vhat -
// vhat_old), with the lever psi_ij = S_ij: so psi_ij vhat_old, whatever the new vhat is. The contacts' forces
// are then a function of the state at the step's start, and so is whether one can close. Such a group is
// asked once, at the begin, at the flows of the last step, which are the ones that count. It runs once, held
// at them too, so that no jump is taken. No snapshot is needed, since nothing is run again, and no law is
// evaluated after the solve: the run is accepted. The commit superposes the solved flow as for any run. (A
// quiet group that the solved flows end is asked at the pass, for the first time in the step: it may start
// there.)
//
// The commit (substep_commit). vhat is the boundary's step-mean flow as the host moved it,
// (v_b + v_b+) / 2: only there is the group's energy balance exact (substep.hpp, "Energy at host
// nodes").
// - An idle group (substep_idle_commit): each string's modes take the jump and A^K (with an engaged
//   dashpot its K efforts too, at vhat) in one pass (substep_idle.hpp), which with the dashpot also
//   forms the next step's idle sums; the rigid bodies move in closed form, q += T v; each contact's
//   compression moves by its ports' displacement changes, and its force stays zero.
// - A running group (substep_active_commit): its last run is superposed onto vhat, per mode
//   (q, v) += dv (rq, rv) with dv = vhat - vrun (2 multiply-adds), per contact the end compression
//   d_K + sum_t coeff_t dv Y_t(K) and the end rate plus sum_t coeff_t dv R_t. With the forces frozen
//   the K sub-steps are affine in vhat, so this is a rerun at vhat with those forces, to rounding
//   (2e-16 in state, ADR-0002 6.5), without running it.
//
// How a group books its energy (with Audit; ADR-0001 7). The cluster's balance per step is
// E+ - E = ext_work - dissipated + parametric_work, with E its energy(), which holds each held
// group's H_s (substep_energy). A group books every change of H_s that is not the boundary's work
// (T Rbar vbar_b, which the host's -T w Rbar fbar_h cancels):
// - Idle, a free string: with no effort the modes' energy falls by exactly their dissipation over
//   the K sub-steps (ADR-0001 2.3), so dissipated takes E_jumped - E_end from the pass's two
//   energies; the jump itself moves no H_s. With an engaged dashpot the modes' energy changes by
//   -D_modal - D_dash - tau psi_d vhat sum_j e_j, whose last term is work through the boundary (the
//   slow equation's -psi_d <e_d> carries it): dissipated takes (E_jumped - E_end) - tau psi_d vhat
//   sum_j e_j, and damper_dissipated the dashpot's part, tau c sum_j fbar_j^2. The rigid bodies and
//   the open contacts do no work (each contact books 0 as its least contact work).
// - Running: the superposed trajectory's modal dissipation, sum tau d (vbar_run + dv rbar)^2 =
//   drun + 2 dv cross + dv^2 qd (and the dashpot's likewise); the laws' dissipation
//   (Phi - F_el)(d1 - d0) and the actual contact work (F - F_el)(d1 - d0) per sub-step at the
//   committed motion; the known efforts' work (the run's, plus e dv Y_i(K)); and the run's gross
//   work, the scale of the balance check's rounding.
// Each term is exact in exact arithmetic (ADR-0001 2.3, ADR-0002 6.3), so the per-step residual is
// rounding: 6.3e-14 of the step's scale at worst over "Sub-stepping: the T3 matrix", as measured when
// sub-stepping was built (docs/PROGRESS.md, step A6).
//
// Plan time and commits. prepare() checks every group before it changes anything (substep_check),
// prepares each fast cluster and builds the tables in double (substep_prepare). A host update's
// commit of a sub-stepped string (Cluster::commit_staged) rebuilds the string's tables if a retune
// changed the constants they were built from (substep_retuned, substep_retune), takes its dashpot
// into the committed record (substep_dash_commit), and leaves the active path's tables to the next
// run (substep_response).
//
// Why the fast side is a Cluster of its own. ADR-0001 5.4's contact solve (scalar Newton, retries,
// joint Newton, checked fallback) then runs unchanged at step tau with the key's own Schur
// complement: none of it is written twice. The group only snapshots and restores the fast cluster's
// state around runs, overrides its warm starts on a rerun (warm_override_), loads the step's known
// efforts into each sub-step, and moves its clock on an idle step (its sample time by K, its
// control-tick phase modulo kControlPeriod), as K steps of its own would.
//
// Not here: the model and the formulas (substep.hpp); the idle passes' kernels (substep_idle.hpp); the short
// path of a quiet key and its certificate (cluster_quiet.hpp);
// the contact law and solve, the host elimination and the rest of the step (cluster.hpp,
// contact.hpp); the add_substep_group and add_substep_string rules (cluster.hpp).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "bdsm/junctions/substep_idle.hpp"

namespace bdsm {

// The idle passes keep their own limits (substep_idle.hpp stands alone, for simd_guard.cpp): they
// must be a group string's.
static_assert(substep_detail::kIdleMaxPorts == SubstepString<double>::kMaxPorts &&
                  substep_detail::kIdleMaxSteps == SubstepString<double>::kMaxEfforts,
              "the idle passes' limits (substep_idle.hpp) are a group string's");

// ===========================================================================================================
// Plan time and commits: prepare()'s checks, the list's entries, the tables (not per sample)
// ===========================================================================================================

// -- prepare()'s checks, and an attach's entry --------------------------------------------------------------

/// prepare()'s checks of the groups, made before prepare() changes anything, so that a refusal
/// leaves every group and fast cluster as they were (it only reads; prepare() leaves the cluster
/// unprepared, as every refusal does). invalid_argument (not_ready for a fast bank or string that
/// is not initialized()) unless, for each group:
///   - it is initialized (its init() may have failed since it was added), in this cluster once, on
///     a fast cluster no other group of this cluster uses, and held by no other cluster;
///   - its fast cluster is not this cluster, is initialized, holds no groups and no junctions, and
///     no other host owns it;
///   - the fast cluster is as add_substep_group describes it: at most kMaxContacts contacts with at
///     most kMaxTerms string terms each, at most kMaxBanks banks, each a rigid body (one mode, no
///     one-port element, c_q = delta = 0) with at most kMaxBankPorts ports, its strings unattached
///     with at most kMaxPorts interior ports and as many as the group's list (at least one), at K
///     times this cluster's rate (to 1e-9 relative), every part initialized and stepped once
///     (substep_shared); the group's tables
///     have room for its strings' modes (init()'s total_modes and dashpot_modes);
///   - this cluster's strings of the group are exactly the group's list: one slot per group string,
///     each slot's entry the one its add_substep_string made (the entry made by this cluster, its
///     host index, record and fast string the slot's). A list rebuilt since this cluster attached
///     its strings (another cluster's add_substep_group or add_substep_string while the group was
///     free, whatever its order and string numbering, the group's init(), this cluster's strings
///     attached again after that) fails here.
/// Plan time, O(groups x (parts + strings)). Tests: test_substep_contract.cpp's "Sub-stepping
/// contract: prepare() refuses a list another cluster rebuilt", "... prepare() refuses two groups on
/// one fast cluster", "... prepare() refuses a group on a fast cluster another host holds", "...
/// prepare() refuses a list another cluster built in the same order" and "... a group whose init()
/// failed is refused, not dereferenced".
template <class T>
Status Cluster<T>::substep_check() const noexcept {
  for (int gi = 0; gi < n_groups_; ++gi) {
    // 1. The group itself: initialized, once, on a fast cluster of its own, not another's.
    const SubstepGroup<T>* const gp = groups_[static_cast<std::size_t>(gi)];
    if (gp == nullptr || !gp->initialized()) return Status::invalid_argument;  // its init() failed since
    const SubstepGroup<T>& g = *gp;
    const Cluster<T>& f = *g.fast_;
    for (int gj = 0; gj < gi; ++gj) {
      const SubstepGroup<T>& o = *groups_[static_cast<std::size_t>(gj)];
      if (&o == &g || o.fast_ == g.fast_) return Status::invalid_argument;
    }
    if (g.holder_ != nullptr && g.holder_ != this) return Status::invalid_argument;  // another cluster's
    // 2. Its fast cluster: a cluster of its own (not this one, no groups), another host's never;
    //    with only the parts add_substep_group allows, every fast string in the list, at K fs.
    if (&f == this || !f.initialized_ || f.n_groups_ != 0) return Status::invalid_argument;
    if (f.owner_ != nullptr && f.owner_ != this) return Status::invalid_argument;  // another host's
    if (f.n_junctions_ != 0 || f.n_contacts_ > SubstepGroup<T>::kMaxContacts ||
        f.n_banks_ > SubstepGroup<T>::kMaxBanks || g.n_str_ != f.n_strings_ || g.n_str_ < 1)
      return Status::invalid_argument;
    if (!(std::fabs(f.fs_ - g.K_ * fs_) <= 1e-9 * f.fs_)) return Status::invalid_argument;
    // 3. The banks: rigid bodies, each stepped once. Rigid, so that their flow is constant without
    //    force (the predicate's bound takes it so), the idle commit moves them in closed form
    //    (q += T v), and they dissipate exactly nothing.
    for (int b = 0; b < f.n_banks_; ++b) {  // rigid bodies: their flow is constant without force
      const ModalBank<T>& bank = *f.banks_[static_cast<std::size_t>(b)];
      if (!bank.initialized()) return Status::not_ready;
      if (bank.modes() != 1 || bank.elements() != 0 || bank.c_q(0) != 0.0 || bank.delta(0) != 0.0)
        return Status::invalid_argument;
      if (bank.ports() > kMaxBankPorts) return Status::invalid_argument;  // the group's rows (bank_ext_)
      if (substep_shared(gi, b, &bank, nullptr)) return Status::invalid_argument;
    }
    // 4. The strings: unattached, at most kMaxPorts interior ports, each stepped once; and room in
    //    the group's blocks for their tables (as substep_prepare carves them) and snapshots.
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
      need += n * (10 + K) + 4 * n * K * static_cast<std::size_t>(fs.s->dashpot_points());
      tneed += 2 * n;
    }
    if (need > g.block_.size() || tneed > g.tblock_.size()) return Status::invalid_argument;
    if (!f.parts_fit()) return Status::invalid_argument;  // a part initialized anew, with other ports
    // 5. The contacts: at most kMaxTerms string terms (ports of kind 1) each.
    for (int c = 0; c < f.n_contacts_; ++c) {
      const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
      int terms = 0;
      for (int t = 0; t < cs.count; ++t)
        terms +=
            f.ports_[static_cast<std::size_t>(f.terms_[static_cast<std::size_t>(cs.first + t)].port)].kind ==
            1;
      if (terms > SubstepContact::kMaxTerms) return Status::invalid_argument;
    }
    // 6. This cluster's slots of the group are the group's list, slot for entry, each entry made by
    //    this cluster's own attach of that slot's string.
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

/// add_substep_string(): the entry at the end of group g's list for its fast string s, which the
/// list does not hold, with s's held state (substep.hpp, the overview's list): the entry an earlier
/// list of the group had for s (since the group's init(); past the list's end, where an emptied list
/// leaves its entries), moved to the end. For a string the group has not had, an entry at rest, made
/// of one no string had, else of one whose string the fast cluster no longer holds; nullptr,
/// changing nothing, if every entry past the end is a string's the fast cluster holds (the list
/// would need them all and s, more than kMaxStrings entries: it can never be prepared), so that no
/// held state of a string the fast cluster holds is lost. A string is in the list once
/// (add_substep_string), so each string has at most one entry. The entries swap whole; the attach
/// sets the entry's identity, and prepare() builds every other field but the held state again.
/// Configuration time, O(kMaxStrings x fast strings). Tests: test_substep_contract.cpp's
/// "Sub-stepping contract: a string new to the group starts at rest in a released entry" and "...
/// an attach that needs the entry of a string the fast cluster holds is refused".
template <class T>
SubstepString<T>* Cluster<T>::substep_entry(SubstepGroup<T>& g, const CBString<T>* s) noexcept {
  constexpr int kMax = SubstepGroup<T>::kMaxStrings;
  const Cluster<T>& f = *g.fast_;
  const int end = g.n_str_;
  // 1. The string's own entry past the list's end, if the group has had it.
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
    // 2. Else an entry no string has had, then one whose string the fast cluster no longer holds,
    //    started at rest; none of either: refuse, changing nothing.
    if (unused < 0 && gone < 0) return nullptr;
    j = unused >= 0 ? unused : gone;
    g.str_[j] = SubstepString<T>{};
  }
  // 3. The entry to the list's end (whole: its held state travels with it).
  if (j != end) std::swap(g.str_[j], g.str_[end]);
  return &g.str_[end];
}

/// Whether fast bank or string i of group gi (one of the two given, the other nullptr) would be
/// stepped twice per step: as an earlier part of the same fast cluster (add_bank and add_string take
/// a part twice), as one of this cluster's own banks or host-rate strings, or as a part of an
/// earlier group's fast cluster. A string's own bank (CBString's bank(), which add_bank takes as any
/// bank) counts as the string, so a fast string whose bank is a bank of the host, of its own fast
/// cluster or of another group's, and a fast bank that is a string's, are refused too. A part
/// stepped twice per step moves twice per sub-step, outside the model and its audit: the
/// configuration fuzz found a fast string held twice, which broke the per-step balance, and a
/// verification probe a fast string's bank added as a host bank, which made the board diverge.
/// substep_check() calls it; O(parts of this cluster and the earlier groups). Tests:
/// test_substep_contract.cpp's "Sub-stepping contract: prepare() refuses a fast part stepped twice"
/// and "... prepare() refuses two groups that share a fast part".
template <class T>
bool Cluster<T>::substep_shared(int gi, int i, const ModalBank<T>* bank,
                                const CBString<T>* str) const noexcept {
  const Cluster<T>& f = *groups_[static_cast<std::size_t>(gi)]->fast_;
  const ModalBank<T>* const own = str != nullptr ? &str->bank_ : bank;  // the modes it steps
  // 1. An earlier part of its own fast cluster; for a bank, also any fast string's own bank.
  for (int k = 0; k < i; ++k)
    if ((bank != nullptr && f.banks_[static_cast<std::size_t>(k)] == bank) ||
        (str != nullptr && f.strings_[static_cast<std::size_t>(k)].s == str))
      return true;
  if (bank != nullptr)
    for (int s = 0; s < f.n_strings_; ++s)
      if (&f.strings_[static_cast<std::size_t>(s)].s->bank_ == bank) return true;
  // 2. This cluster's own banks and host-rate strings (a string's bank counts as the string).
  for (int b = 0; b < n_banks_; ++b)
    if (banks_[static_cast<std::size_t>(b)] == own) return true;
  for (int s = 0; s < n_strings_; ++s) {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (ss.sub < 0 && (ss.s == str || &ss.s->bank_ == own)) return true;
  }
  // 3. The parts of the earlier groups' fast clusters (a later group checks against this one).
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

// -- The tables: prepare()'s, and a retuning commit's -------------------------------------------------------

/// The groups' tables, after substep_check() (prepare()). Per group: prepare its fast cluster and
/// hold the group; read each contact's string terms; carve each string's tables from the group's
/// blocks, in string order, and build them (substep_tables; the dashpot's committed record, x_r and
/// Z^(K): substep_dash_commit; the active path's: substep_response); hold each fast record at its
/// string's held flow; and the predicate's constants (substep_bounds). What can still fail here: the
/// fast cluster's own prepare() (its strings': its status returned, the group and its fast cluster
/// released to the client), and a slow record no step can take, S <= 1e-6 M_bb or a Z^(K) that is
/// not positive and finite (unstable, the group held). The other refusals repeat checks
/// substep_check() made, so that no span passes its block. Plan time; O(N K) per string.
template <class T>
Status Cluster<T>::substep_prepare() noexcept {
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    Cluster<T>& f = *g.fast_;
    // 1. Prepare the fast cluster, released while it is prepared; then held.
    // The fast strings take the per-bank path: their dashpots' terms run on the group's committed
    // records (sync_dashpot_record), which a string run's kernels would not read. The fast cluster
    // reads those records for its admittance entries too (committed_dash_), from the end of its
    // prepare(): that builds its contact matrices from the strings' own records, which is what
    // substep_dash_commit below commits for each string, so they are the committed view's.
    quiet_take_back(g);
    if (f.rates_behind_) f.settle_released();  // what a quiet step left, from the parts as they are
    f.runs_enabled_ = false;
    f.committed_dash_ = false;
    f.owner_ = nullptr;  // until it is prepared: a failure here leaves it and the group to the client
    unhold_group(g);
    g.contacts_stale_ = false;
    if (Status st = f.prepare(); st != Status::ok) return st;
    f.committed_dash_ = true;
    f.owner_ = this;
    f.build_live_set();  // none of its own while it is held: the group has its bound (cluster_live.hpp)
    hold_group(g);
    // 2. Each contact's string terms: group string, interior port and coefficient (its bank terms,
    //    the hammer's, stay in the fast cluster's row).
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
    // 3. The tables, in double from the stored coefficients (ADR-0002 6.6), string by string.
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
      st.points = st.dport >= 0 ? str.dashpot_points() : 1;
      const auto nkq = nk * static_cast<std::size_t>(st.points);
      // More modes than init() was told, in all or on strings with a dashpot port (dashpot_modes):
      // substep_check() refused that already; the spans below must not pass the blocks.
      if (off + n * static_cast<std::size_t>(10 + K) + (st.dport >= 0 ? 4 * nkq : 0) > g.block_.size() ||
          toff + 2 * n > g.tblock_.size())
        return Status::invalid_argument;
      st.modes = N;
      st.ports = P;
      // The spans, in the order required_bytes counts them: ten per-mode columns, rho's K rows,
      // and with a dashpot port Phi's and U's 4 K rows for each point; the snapshot's q0 and v0 in T.
      std::span<double>* const per_mode[] = {&st.c,  &st.aqq, &st.aqv, &st.avq, &st.avv,
                                             &st.fa, &st.fb,  &st.rq,  &st.rv,  &st.vscr};
      for (std::span<double>* a : per_mode) {
        *a = g.block_.subspan(off, n);
        off += n;
      }
      st.rho = g.block_.subspan(off, nk);
      off += nk;
      st.phq = st.phv = st.uq = st.uv = {};
      if (st.dport >= 0) {  // the dashpot's idle tables: Phi and U, a row of N per effort each
        for (std::span<double>* a : {&st.phq, &st.phv, &st.uq, &st.uv}) {
          *a = g.block_.subspan(off, nkq);
          off += nkq;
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
      // The slow record must be passive and its relation solvable: S > 1e-6 M_bb (on the record's own
      // S, from the stored weights and masses, as CBString::prepare() judges its own) and Z^(K) > 0.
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
    // 4. The predicate's constants, the quiet path's blocks (and no certificate), and no step in flight.
    substep_bounds(g);
    quiet_tables(g);
    g.quiet_ = g.behind_ = g.ahead_ = false;
    g.retry_ = 0;
    g.runs_ = 0;
    g.active_ = g.snap_ = g.accepted_ = g.failed_ = g.fallback_ = false;
    g.ext_ = false;
  }
  return Status::ok;
}

/// Group string k's tables from its fast string's constants, in double (ADR-0002 6.6): per mode
/// c_n = M_qb,n / m_n, A_n^K and the idle functional (fa, fb); sum m c^2, x_r without the dashpot
/// (xr0) and W per interior port; the slow record's constants (T the host's step, M_bb and K_bb the
/// fast string's, S); with a dashpot port its c-independent tables (substep_dash_constants); and
/// what they were built from (the bank's coefficient count and psi; M_bb and K_bb are the slow
/// record's), which each commit checks (substep_retuned). Not x_r and Z^(K): the dashpot's commit
/// sets them (substep_dash_commit). Called by prepare(), and by a commit that retuned the string
/// (substep_retune), on the spans prepare() carved. O(N K): A_n^K by K products per mode.
template <class T>
void Cluster<T>::substep_tables(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING {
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
  // 1. Per mode, from the stored mass, beta weight (M_qb,n, port P) and coefficients at the fast
  //    bank's half step h = tau/2; the sums in mode order.
  for (std::size_t i = 0; i < n; ++i) {
    const double m = static_cast<double>(b.mass_[i]);
    const double cn = static_cast<double>(b.w_[static_cast<std::size_t>(P)][i]) / m;
    const ModeMap A = mode_step_map(b.c_q(static_cast<int>(i)), b.delta(static_cast<int>(i)), h);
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
  // 2. The predicate's W_i, the per-mode x_r, and the slow record's constants (at the host's T).
  for (int t = 0; t < P; ++t) st.W[t] = std::sqrt(w2[t]);
  st.mc2 = mc2;
  st.xr0 = xr;
  CBBoundary& sb = st.slow;
  sb.T = T_;
  sb.m_bb = str.bd_->m_bb;
  sb.k_bb = str.bd_->k_bb;
  sb.schur_mass = sb.m_bb - mc2;
  sb.residual_mass = sb.schur_mass;
  // 3. The levers: psi per port, and what it is in each sub-step (ADR-0016).
  st.shifts = false;
  for (int t = 0; t < SubstepString<T>::kMaxPorts; ++t) {
    st.psi[t] = t < P ? str.psi(t) : 0.0;
    st.psi_off[t] = 0.0;
    if (t >= P) continue;
    str.levers(t, K, st.psij[t]);
    for (int j = 0; j < K; ++j)
      st.psi_off[t] = std::fmax(st.psi_off[t], std::fabs(st.psij[t][j] - st.psi[t]));
    st.shifts = st.shifts || st.psi_off[t] > 0.0;
  }
  // 4. The dashpot's c-independent tables, and what the tables were built from (substep_retuned).
  if (st.dport >= 0) substep_dash_constants(g, k);
  st.coeffs = b.coeffs_;
}

/// The "can close" predicate's constants per string term of each contact (substep_can_close):
/// w_abs = |coeff| W_i, w_jump = |coeff| W_i sqrt(sum m c^2) of its string and port, c_psi = coeff psi_i,
/// and c_off = |coeff| max_j |psi_ij - psi_i|. And whether the group runs in one pass
/// (SubstepGroup::one_pass): every contact's string ports and every dashpot's port keep their touches, on
/// strings whose added partial was placed for K steps. prepare() and a retune; O(contacts x terms).
template <class T>
void Cluster<T>::substep_bounds(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  g.keeps_ = true;
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    const bool placed = f.strings_[static_cast<std::size_t>(st.fast)].s->added_steps() == g.K_;
    g.keeps_ = g.keeps_ && placed && (st.dport < 0 || st.dash_kept);
  }
  for (int c = 0; c < g.n_con_; ++c) {
    SubstepContact& sc = g.con_[c];
    for (int t = 0; t < sc.n_str; ++t) {
      const SubstepString<T>& st = g.str_[sc.str[t]];
      const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
      g.keeps_ = g.keeps_ && str.keeps(sc.port[t]);
      sc.w_abs[t] = std::fabs(sc.coeff[t]) * st.W[sc.port[t]];
      sc.w_jump[t] = sc.w_abs[t] * std::sqrt(st.mc2);
      sc.c_psi[t] = sc.coeff[t] * str.psi(sc.port[t]);
      sc.c_off[t] = std::fabs(sc.coeff[t]) * st.psi_off[sc.port[t]];
    }
  }
}

/// Whether group string k's constants differ from those its tables were built from (a commit's hook,
/// or a change before a value commit, that did more than set the dashpot's c: a retune): the bank's
/// coefficient count (its modes or weights), M_bb, K_bb or a psi. Exact comparisons: any change is
/// one. O(ports). Tests: test_substep_contract.cpp's "Sub-stepping contract: a retune at a commit is
/// the host-rate key's at K = 1" (M_bb or psi alone, each found only here).
template <class T>
bool Cluster<T>::substep_retuned(const SubstepGroup<T>& g, int k) const noexcept BDSM_NONBLOCKING {
  const SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s;
  if (str.bank_.coeffs_ != st.coeffs || str.bd_->m_bb != st.slow.m_bb || str.bd_->k_bb != st.slow.k_bb)
    return true;
  for (int t = 0; t < st.ports; ++t)
    if (str.psi(t) != st.psi[t]) return true;
  return false;
}

/// A commit that retuned group string k (substep_retuned): its tables from the new constants, exactly
/// as prepare() builds them (substep_tables), the predicate's constants and its energy at them; the
/// commit then takes the dashpot (substep_dash_commit: x_r, Z^(K), the active path's tables at the
/// next run). unstable for a string prepare() would refuse: its bank re-initialized (other mode or
/// port counts than the arena block was carved for) or left unprepared, or a mass matrix that is not
/// positive definite (S <= 1e-6 M_bb); the commit then fails as a failed update does (the cluster
/// unprepared). At a control tick, O(N K). Tests: test_substep_contract.cpp's "Sub-stepping
/// contract: a retune's tables are prepare()'s, through the hook or a value commit" and "... a
/// retuning hook that leaves the string unprepared fails the update".
template <class T>
Status Cluster<T>::substep_retune(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING {
  SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s;
  const ModalBank<T>& b = str.bank_;
  // 1. The spans were carved for the string's mode and port counts, and its Y0 must be current. The group is
  //    not quiet past here: its certificate and its blocks were of the old constants.
  if (!str.initialized() || b.n_ != st.modes || str.pi_ != st.ports || !b.prepared()) return Status::unstable;
  quiet_take_back(g);
  quiet_end(g);
  substep_tables(g, k);
  const CBBoundary& sb = st.slow;
  if (!(sb.schur_mass > CBString<T>::kSchurTolerance * sb.m_bb)) return Status::unstable;
  // 2. The predicate reads the new constants and the state's energy under them; the idle path's
  //    cached sums were the old tables'.
  substep_bounds(g);
  quiet_tables(g);
  st.e_rel = b.energy();
  st.cached = false;
  st.edits = b.edits_;
  return Status::ok;
}

// -- The dashpot's tables, and the active path's ------------------------------------------------------------

/// Group string k's dashpot tables that do not depend on c (substep.hpp, "A damper"): per mode
/// Phi_j = (A^T)^j a and U_j = A^(K-1-j) beta, with a_n = w_dn (A_vq, 1 + A_vv), beta_n = w_dn y0_n
/// (h, 1) and A the one-sub-step map; summed over the modes in order, ell_m = a . A^m beta,
/// pij_j = Phi_j . (0, -c) and kappa_j = (0, m c) . U_j; psi_d and Y0(d, d) of the fast bank, and its
/// G row without the dashpot, G0_i = Y_beta,i / tau - psi_i (the committed G' row starts from it). For a pair
/// all of it per point, the efforts in the order sub-step by sub-step, and ell for every two of its points.
/// substep_tables calls it (prepare(), and a retuning commit). O(N K): K applications of A per mode.
template <class T>
void Cluster<T>::substep_dash_constants(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
  const ModalBank<T>& b = str.bank_;
  const int K = g.K_;
  const int Q = st.points;
  constexpr int kPoints = SubstepString<T>::kMaxPoints;
  const auto n = static_cast<std::size_t>(st.modes);
  const auto h = static_cast<double>(b.half_T_);
  // 1. The port's constants, and the G row without the dashpot (str.bd_->T is tau: the fast record's). (A
  //    pair's points both keep their touches or neither does: CBString::turn_pair.)
  st.psid = str.psi(st.dport);
  st.dash_kept = str.keeps(st.dport);
  st.psidm = 0.0;
  for (double& x : st.psidp) x = 0.0;
  for (int j = 0; j < K; ++j) {
    double whole = 0.0;  // sqrt(sum_p psi_pj^2)
    for (int p = 0; p < Q; ++p) {
      const double psi = st.psij[st.dport + p][j];
      st.psidj[j * Q + p] = psi;
      st.psidp[p] = std::fmax(st.psidp[p], std::fabs(psi));
      whole = p == 0 ? std::fabs(psi) : std::sqrt(fmadd(whole, whole, psi * psi));
    }
    st.psidm = std::fmax(st.psidm, whole);
  }
  st.ydd = b.Y0(st.dport, st.dport);
  st.ydd2 = Q > 1 ? b.Y0(st.dport + 1, st.dport + 1) : 0.0;
  for (int t = 0; t < st.ports; ++t) st.G0[t] = b.Y0(st.ports, t) / str.bd_->T - str.psi(t);
  // 2. Per mode, Phi_j forward from a and A^j beta forward from beta, j = 0, ..., K - 1, both by the
  //    one-sub-step map; the per-string sums ell, pij and kappa add mode by mode, in mode order.
  for (double& x : st.ell) x = 0.0;
  for (int m = 0; m < SubstepString<T>::kMaxEfforts; ++m) st.pij[m] = st.ku[m] = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    const ModeMap A = mode_step_map(b.c_q(static_cast<int>(i)), b.delta(static_cast<int>(i)), h);
    const auto y0 = static_cast<double>(b.y0_[i]);
    const double mc = static_cast<double>(b.mass_[i]) * st.c[i];
    double aq[kPoints] = {}, av[kPoints] = {};  // a, per point
    double pq[kPoints] = {}, pv[kPoints] = {};  // Phi_j, from j = 0
    double bq[kPoints] = {}, bv[kPoints] = {};  // A^j beta, from j = 0
    for (int p = 0; p < Q; ++p) {
      const auto w = static_cast<double>(b.w_[static_cast<std::size_t>(st.dport + p)][i]);
      pq[p] = aq[p] = w * A.vq;
      pv[p] = av[p] = w * (1.0 + A.vv);
      bq[p] = w * y0 * h;
      bv[p] = w * y0;
    }
    for (int j = 0; j < K; ++j) {
      for (int p = 0; p < Q; ++p) {
        const int m = j * Q + p;
        const int l = (K - 1 - j) * Q + p;  // A^j beta is U_(K-1-j)
        const std::size_t r = static_cast<std::size_t>(m) * n + i;
        const std::size_t u = static_cast<std::size_t>(l) * n + i;
        st.phq[r] = pq[p];
        st.phv[r] = pv[p];
        st.uq[u] = bq[p];
        st.uv[u] = bv[p];
        st.pij[m] = fmadd(-st.c[i], pv[p], st.pij[m]);
        for (int q = p; q < Q; ++q) {  // the points p and q, the same both ways: w_p w_q times the mode's own
          double& ell = st.ell[(p + q) * SubstepString<T>::kMaxSteps + j];
          ell = fmadd(aq[p], bq[q], fmadd(av[p], bv[q], ell));
        }
        st.ku[l] = fmadd(mc, bv[p], st.ku[l]);
      }
      for (int p = 0; p < Q; ++p) {
        const double pq1 = fmadd(A.qq, pq[p], A.vq * pv[p]);  // A^T Phi_j
        const double pv1 = fmadd(A.qv, pq[p], A.vv * pv[p]);
        const double bq1 = fmadd(A.qq, bq[p], A.qv * bv[p]);  // A A^j beta
        const double bv1 = fmadd(A.vq, bq[p], A.vv * bv[p]);
        pq[p] = pq1;
        pv[p] = pv1;
        bq[p] = bq1;
        bv[p] = bv1;
      }
    }
  }
}

/// Group string k's dashpot as the step now takes it (prepare() and each commit of the string):
/// the committed record from the string's own (its port, c, g and G_d; a port moved since
/// prepare() leaves the dashpot lifted until the next prepare(), whose tables follow the port), the
/// fast cluster's view on it (sync_dashpot_record: its terms and admittance entries) and the
/// record's G' row (the fast string's reaction), and the tables that depend on c, O(K^2): the
/// unit response's efforts e_r,j = -g (2 psi_d + pij_j + sum_{i<j} ell_(j-1-i) e_r,i) and its mean
/// flows at d, fbar = s (1 - g Y_dd) / 2, x_r = x_r0 + sum_j (kappa_j - tau psi_d) e_r,j, the
/// predicate's term sqrt(T c / 2) |psi_d| and Z^(K) = S / T + K_bb T / 4 + x_r / (2 T) into the
/// slow record. Without an engaged dashpot x_r is the per-mode formula's and Z^(K) its value, bit
/// for bit. The active path's tables follow at the next run (stale), and the idle path's cached
/// sums are formed again by the next idle relation. Also counts the group's engaged strings (the
/// predicate's dashpot term). Real-time safe (a control tick's commit). Tests:
/// test_substep_dampers.cpp's "Damped sub-stepping: a dashpot changed outside the hook reaches the
/// step at its commit", "... the fast cluster's admittance and G' follow the committed record" and
/// "... a dashpot moved outside prepare() and engaged runs lifted until prepare()".
template <class T>
void Cluster<T>::substep_dash_commit(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  SubstepString<T>& st = g.str_[k];
  const CBDashpot& live = *f.strings_[static_cast<std::size_t>(st.fast)].s->dash_;
  // 1. The committed record: the string's c, g and G_d, while its port is the one the tables were
  //    built for; else all zero (lifted). Then the fast cluster's view on it.
  st.dash = CBDashpot{};
  st.dash.port = st.dport;
  st.dash.pair = st.points > 1;
  if (st.dport >= 0 && live.port == st.dport && live.pair == st.dash.pair) {
    st.dash.c = live.c;
    for (int p = 0; p < st.points; ++p) {
      st.dash.at(p).g = live.at(p).g;
      st.dash.at(p).G_d = live.at(p).G_d;
    }
  }
  f.sync_dashpot_record(st.fast, st.dash);
  st.engaged = f.strings_[static_cast<std::size_t>(st.fast)].dash_port >= 0;
  if (st.dport >= 0) {  // the record's G' row, in CBString::eliminate_dashpot's arithmetic
    StringSlot& fs = f.strings_[static_cast<std::size_t>(st.fast)];
    for (int t = 0; t < st.ports; ++t) st.G[t] = st.G0[t];
    for (int p = 0; p < st.points && st.engaged; ++p) {
      const double* yd = fs.s->bank_.Y0_row(st.dport + p);
      const double gG = st.dash.at(p).g * st.dash.at(p).G_d;
      for (int t = 0; t < st.ports; ++t) st.G[t] = fmadd(-gG, yd[t], st.G[t]);
    }
    for (int p = 0; p < st.points; ++p) st.G[st.dport + p] = 0.0;
    fs.G = st.G;
  }
  // 2. The tables built from the old c are void: the active path's wait for the next run. (So is a relation
  //    that a quiet commit formed ahead.)
  st.stale = true;
  st.cached = false;
  quiet_take_back(g);
  // 3. Engaged: the unit response's efforts (a unit change of vhat: the jump through pij, and 2 psi_dj
  //    in each s), their mean flows at d, and x_r with their part; the predicate's term. At a port that keeps
  //    its touches the two parts of s cancel (ADR-0016): the zero is written as one, so that the damper
  //    leaves Z^(K), and with it the host's matrix, as it is, bit for bit.
  double xr = st.xr0;
  st.dterm = 0.0;
  if (st.engaged) {
    const double tau = f.T_;
    if (st.dash_kept)
      for (int m = 0; m < st.efforts(g.K_); ++m) st.er[m] = st.rbd[m] = 0.0;
    else
      SubstepString<T>::dash_efforts(
          st.dash, g.K_, st.ell, SubstepString<T>::kMaxSteps, st.er,
          [&st](int m) noexcept BDSM_NONBLOCKING { return fmadd(2.0, st.psidj[m], st.pij[m]); },
          [&](int m, int p, double s) noexcept BDSM_NONBLOCKING {
            st.rbd[m] = 0.5 * s * fmadd(-st.dash.at(p).g, st.ydd_at(p), 1.0);  // fbar_d = s (1 - g Y_dd) / 2
            xr = fmadd(fmadd(-tau, st.psidj[m], st.ku[m]), st.er[m], xr);
          });
    st.dterm = std::sqrt(0.5 * T_ * st.dash.c) * st.psidm;
    if (st.dterm > st.drag) g.quiet_wake_ = true;  // more than its certificate, if it has one, allowed for
  }
  // 4. Z^(K) into the slow record, at the host's T; the group's count of engaged strings.
  st.xr = xr;
  CBBoundary& sb = st.slow;
  sb.Z = fmadd(0.25 * sb.k_bb, T_, fmadd(0.5, xr, sb.schur_mass) / T_);
  g.engaged_ = 0;
  for (int j = 0; j < g.n_str_; ++j) g.engaged_ += g.str_[j].engaged ? 1 : 0;
}

/// Group string k's active-path tables (prepare(), and the first run after a commit: stale): per
/// mode the K-step response to a unit change of vhat (rq, rv: from the jump's (0, -c_n)) and the
/// audit's weights rho, per interior port the displacement after each sub-step (Y) and the end flow
/// (R), both with the constraint mode's psi, and qd. With an engaged dashpot the coupled response,
/// its efforts e_r,j acting on every mode, and qd takes the dashpot's tau c sum_j rbd_j^2 too;
/// without one the per-mode response, in the undamped sub-stepping's arithmetic (step A6), bit for
/// bit. O(N K P).
template <class T>
void Cluster<T>::substep_response(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING {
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
  const int Q = eng ? st.points : 0;
  double qd = 0.0;
  for (int t = 0; t < SubstepString<T>::kMaxPorts; ++t) {
    st.R[t] = 0.0;
    for (double& y : st.Y[t]) y = 0.0;
  }
  for (std::size_t i = 0; i < n; ++i) {
    const ModeMap A = mode_step_map(b.c_q(static_cast<int>(i)), b.delta(static_cast<int>(i)), h);
    const auto dn = static_cast<double>(b.diss_[i]);  // tau times the mapped damping (the audit's)
    // The response to a unit jump, sub-step by sub-step: displacement at each interior port, the
    // audit's dissipation weights, and its state after K sub-steps.
    double wy[SubstepString<T>::kMaxPoints] = {};
    for (int p = 0; p < Q; ++p)
      wy[p] = static_cast<double>(b.w_[static_cast<std::size_t>(st.dport + p)][i]) *
              static_cast<double>(b.y0_[i]);
    double rq = 0.0;
    double rv = -st.c[i];
    for (int j = 1; j <= K; ++j) {
      double rq1 = 0.0;
      double rv1 = 0.0;
      if (eng) {  // the dashpot's efforts e_r of this sub-step kick every mode
        double u = wy[0] * st.er[(j - 1) * Q];
        for (int p = 1; p < Q; ++p) u = fmadd(wy[p], st.er[(j - 1) * Q + p], u);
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
  // The constraint mode: a unit change of vhat moves port t's flow by its lever, the last sub-step's at the
  // end, and its displacement by tau times the sum of the levers of the j sub-steps so far.
  for (int t = 0; t < P; ++t) {
    st.R[t] += st.psij[t][K - 1];
    double sum = 0.0;
    for (int j = 1; j <= K; ++j) {
      sum += st.psij[t][j - 1];
      st.Y[t][j] = fmadd(sum, tau, st.Y[t][j]);
    }
  }
  if (eng) {  // the dashpot's part of the response's dissipation
    const double tc = f.T_ * st.dash.c;
    for (int m = 0; m < K * Q; ++m) qd = fmadd(tc * st.rbd[m], st.rbd[m], qd);
  }
  st.qd = qd;
}

// -- A commit's parametric work -----------------------------------------------------------------------------

/// Group string k's part of substep_energy (its H_s, the same terms): Cluster::commit_staged takes it
/// before and after a commit of the string, and books the difference as the commit's parametric
/// work: 0 for a damper's c, which is no stored-energy constant; a retune's new masses, stiffnesses,
/// M_bb or K_bb move it. O(N).
template <class T>
double Cluster<T>::substep_string_energy(const SubstepGroup<T>& g, int k) const noexcept BDSM_NONBLOCKING {
  const SubstepString<T>& st = g.str_[k];
  const CBString<T>& str = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s;
  const CBBoundary& sb = st.slow;
  const double vh = st.vhat;
  const double e = str.bank_.energy() + vh * str.bank_.flow_end(str.pi_) + 0.5 * st.mc2 * vh * vh;
  return fmadd(0.5 * sb.schur_mass * sb.v_b, sb.v_b, fmadd(0.5 * sb.k_bb * sb.u_b, sb.u_b, e));
}

// ===========================================================================================================
// Between host steps, and at a step's start: held flows, a state set directly, known efforts
// ===========================================================================================================

/// sync_boundaries(): group string k's host-rate record moves by dvb [m/s] to its host's flow (a host
/// whose state was set directly), and the fast side's held flow with it (vhat, the predictor's
/// previous flow, the run's and the fast string's own record), so that v_n + c_n vhat, the modes'
/// velocity, moves by c_n dvb as a host-rate string's v_n + c_n v_b does: the modes are carried with
/// their boundary (ADR-0002 6.2's frame; at K = 1 the host-rate string's sync, to rounding). The
/// modes themselves, and so the energy the predicate reads and the idle sums, do not change. Nothing
/// moved (dvb 0): nothing changes, so a sync with nothing changed is no change of the step. The
/// caller moves the slow record itself. Real-time safe, O(1). Tests: test_substep_contract.cpp's
/// "Sub-stepping contract: sync_boundaries() with nothing changed changes nothing" and "...
/// sync_boundaries() after a host moved directly carries the fast modes".
template <class T>
void Cluster<T>::substep_carry(SubstepGroup<T>& g, int k, double dvb) noexcept BDSM_NONBLOCKING {
  quiet_take_back(g);  // the boundary may have moved by a rounding all the same
  if (dvb == 0.0) return;
  SubstepString<T>& st = g.str_[k];
  st.vhat += dvb;
  st.vhat_prev += dvb;
  st.vrun += dvb;
  CBBoundary& fb = *g.fast_->strings_[static_cast<std::size_t>(st.fast)].s->bd_;  // held at vhat
  fb.u_b = 0.0;
  fb.v_b = fb.v_b_now = st.vhat;
}

/// rest(): group g as prepare() leaves one that was never stepped, its constants kept: its fast cluster at
/// rest (its rigid bodies, its strings' modes and records, its contacts' forces), its strings' held flows,
/// slow records and sums, and what the last step left of runs, quiet spells and telemetry. The caller puts
/// the slow records on their hosts (sync_boundaries). Real-time safe, O(N P).
template <class T>
void Cluster<T>::substep_rest(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  // 1. No quiet spell: nothing of it is brought up to date, since nothing of it stays.
  g.quiet_ = g.behind_ = g.ahead_ = false;
  g.retry_ = 0;
  f.rest();
  // 2. The strings: the held flows, the slow record's state, no sum formed yet, and the bank's count as seen.
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    st.vhat = st.vhat_prev = st.vrun = st.vjudged = 0.0;
    st.slow.u_b = st.slow.v_b = st.slow.v_b_now = st.slow.R0 = st.r0_was = 0.0;
    st.cached = st.lanes = false;
    st.xnext = st.eacc = st.e_rel = 0.0;
    for (double& p : st.pj) p = 0.0;
    st.flowb0 = st.drun = st.cross = st.ddrun = st.dcross = 0.0;
    for (double& e : st.ext) e = 0.0;
    st.edits = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_.edits_;
  }
  // 3. The last step's runs, their warm starts and their telemetry.
  for (int c = 0; c < g.n_con_; ++c) {
    SubstepContact& sc = g.con_[c];
    for (double& x : sc.F) x = 0.0;
    for (double& x : sc.d) x = 0.0;
    for (double& x : sc.xs) x = 0.0;
    for (double& x : sc.xe) x = 0.0;
    sc.mean_force = sc.d0 = sc.F_prev = sc.F_prev2 = sc.rate0 = 0.0;
    sc.on_substeps = 0;
  }
  g.runs_ = 0;
  g.active_ = g.snap_ = g.accepted_ = g.failed_ = g.fallback_ = g.ext_ = false;
  for (auto& row : g.warm_)
    for (double& x : row) x = 0.0;
  for (auto& row : g.bank_ext_)
    for (double& x : row) x = 0.0;
  g.bank_diss_ = g.gross_ = g.extw_ = 0.0;
}

/// The start of a host step (substep_begin), per group: a fast bank changed through its setters since
/// the group last looked (ModalBank's edit count: set_state, clear(), a retune, prepare(); the
/// group's own steps, its runs' free_pass and apply and its in-place maps, change no count) takes its
/// state as it now is, the predicate's energy e_rel and the idle relation's sums from it (they would
/// otherwise run on the state before the change); and the known efforts given for the group's
/// strings and rigid bodies, which make the group run this step (substep_efforts). Per sample; O(N)
/// for a changed bank, else O(strings + bank ports). Tests: test_substep_contract.cpp's
/// "Sub-stepping contract: a fast bank's state set directly is the next step's state" and "... no
/// closure is missed after a state set directly".
template <class T>
void Cluster<T>::substep_look(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  // 1. A state set directly: the predicate's energy from it now, the idle sums to be formed again.
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    if (b.edits_ == st.edits) continue;
    st.edits = b.edits_;
    st.cached = false;
    st.e_rel = b.energy();
  }
  // 2. Known efforts, given through the host or to the fast cluster: the group's this step.
  g.ext_ = false;
  bool banks = false;  // a known effort on a rigid body of the fast cluster
  for (int bi = 0; bi < f.n_banks_ && !banks; ++bi) {
    const double* e = &f.bank_ext_[f.bank_row(bi)];
    for (int p = 0, np = f.banks_[static_cast<std::size_t>(bi)]->ports(); p < np; ++p)
      banks = banks || e[p] != 0.0;
  }
  f.bank_ext_pending_ = false;  // looked at (the quiet path goes by the flag)
  if (banks || string_ext_pending_ || f.string_ext_pending_) substep_efforts(g);
}

/// The known efforts for the group in this host step [N]: per group string the host's (this
/// cluster's row of it) plus its fast cluster's own, per rigid body the fast cluster's, taken out of
/// the fast cluster's rows (its own step would otherwise apply them in one sub-step of a run) into
/// the group's (SubstepString::ext, SubstepGroup::bank_ext_). With any nonzero, the group runs its
/// fast side this step (the idle map takes no effort) and each sub-step of each run takes them
/// (substep_load_efforts). The host's rows are cleared by its own step, as every string's. Per
/// sample, when an effort is pending. Tests: test_substep_contract.cpp's "Sub-stepping contract:
/// known efforts on a sub-stepped key are the host-rate key's at K = 1" and "... known efforts are
/// audited and agree with explicit sub-steps".
template <class T>
void Cluster<T>::substep_efforts(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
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
    double* x = &f.bank_ext_[f.bank_row(bi)];
    for (int p = 0, np = f.banks_[static_cast<std::size_t>(bi)]->ports(); p < np; ++p) {
      g.bank_ext_[bi][p] = x[p];
      x[p] = 0.0;
      any = any || g.bank_ext_[bi][p] != 0.0;
    }
  }
  g.ext_ = any;
}

/// The group's known efforts into its fast cluster for its next sub-step (each of a run's K: the
/// fast cluster's step applies them and clears its rows, as for any step), so that an effort acts
/// in every sub-step of the host step, as a host-rate string's acts over its step. Per sample.
template <class T>
void Cluster<T>::substep_load_efforts(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    double* x = &f.str_ext_[static_cast<std::size_t>(st.fast) * kMaxBankPorts];
    for (int t = 0; t < st.ports; ++t) x[t] = st.ext[t];
  }
  f.string_ext_pending_ = true;
  for (int bi = 0; bi < f.n_banks_; ++bi) {
    double* x = &f.bank_ext_[f.bank_row(bi)];
    for (int p = 0, np = f.banks_[static_cast<std::size_t>(bi)]->ports(); p < np; ++p)
      x[p] = g.bank_ext_[bi][p];
  }
}

// ===========================================================================================================
// Audits and reporting: the group's stored energy (any time)
// ===========================================================================================================

/// The group's stored energy at the host node [J], H_s (ADR-0002 6.2; substep.hpp, "Energy at host
/// nodes"): per string sum_n (m (v + c vhat)^2 + k q^2) / 2 + S v_b^2 / 2 + K_bb u_b^2 / 2, then the
/// rigid bodies' energies and the contacts' potentials V(d). The cluster's energy() adds it for
/// each group it holds, so its balance sees the group. O(N) per string.
template <class T>
double Cluster<T>::substep_energy(const SubstepGroup<T>& g) const noexcept {
  // H_s at the host node (ADR-0002 6.2): sum_n (m (v + c vhat)^2 + k q^2) / 2 + S v_b^2 / 2 +
  // K_bb u_b^2 / 2 per string, with sum_n m (v + c vhat)^2 / 2 = sum_n m v^2 / 2 + vhat X +
  // (sum m c^2) vhat^2 / 2; then the rigid bodies and the contacts' potentials. X, the beta flow
  // sum_n M_qb,n v_n, is the bank's end flow at the beta port: no loop over the modes beyond the
  // bank's own energy().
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

// ===========================================================================================================
// Per sample: the relations, the predicate, the runs and the passes (no allocation, BDSM_NONBLOCKING)
// ===========================================================================================================

// -- The host relation R0^(K) -------------------------------------------------------------------------------

/// R0^(K) into string st's slow record (substep.hpp, "The hybrid relation"): K_bb (u_b + T/2 v_b) +
/// x / T - e + (x_r / T)(v_b - vref), for a run or the idle relation whose beta-flow change was x
/// [kg m/s] and sum_i psi_i <e_i> e [N], held at vref [m/s]. The last term carries the relation from
/// the flow it was formed at to v_b; the host adds Z^(K) delta, which holds the rest of the change to
/// vhat = v_b + delta / 2. Per sample, O(1).
template <class T>
void Cluster<T>::substep_set_r0(SubstepString<T>& st, double x, double e,
                                double vref) const noexcept BDSM_NONBLOCKING {
  CBBoundary& sb = st.slow;
  sb.R0 = fmadd(sb.k_bb, fmadd(0.5 * T_, sb.v_b, sb.u_b), fmadd(st.xr / T_, sb.v_b - vref, x / T_ - e));
}

/// The idle relation of each string of group g (no contact live or closable, no known effort): its
/// R0^(K) with the contact forces zero. X is the beta-flow change of the K sub-steps held at the last
/// step's flow st.vhat, from the state at the last node with no jump (the jump to the new flow is
/// x_r's, in the relation). Without an engaged dashpot X = sum_n fa_n v_n + fb_n q_n (2 multiply-adds
/// per mode, in mode order; a quiet commit's pass forms it beside its map) and E = 0. With an engaged dashpot
/// the K efforts of those sub-steps,
/// e_j = -g (2 psi_d vhat + p_j + sum_{i<j} ell_(j-1-i) e_i), add kappa_j e_j to X, and E =
/// psi_d <e_d>; the state's sums (fa . v + fb . q and the p_j) are the last idle commit's (cached),
/// else formed here in one pass over the modes. Per sample; O(N) (O(N K) without the cache), and
/// O(K^2) for the efforts.
template <class T>
void Cluster<T>::substep_idle_relation(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  const int K = g.K_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    const auto n = static_cast<std::size_t>(st.modes);
    if (!st.engaged) {
      if (st.cached) {  // a quiet commit's pass formed it
        substep_set_r0(st, st.xnext, 0.0, st.vhat);
        continue;
      }
      double x = 0.0;  // the beta-flow change of the K free sub-steps held at st.vhat (no jump)
      b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
        for (std::size_t i = 0; i < n; ++i)
          x = fmadd(st.fa[i], static_cast<double>(m(b.v_, i)),
                    fmadd(st.fb[i], static_cast<double>(m(b.q_, i)), x));
      });
      substep_set_r0(st, x, 0.0, st.vhat);
      continue;
    }
    // An engaged dashpot (substep.hpp): the sums of the state at the node, fa . v + fb . q and the
    // projections p_j = Phi_j . x (the last idle commit's pass formed them, else here), then the K
    // efforts of the sub-steps held at st.vhat, their part of the beta-flow change (kappa_j e_j)
    // and psi_d <e_d>.
    double x = st.xnext;
    if (!st.cached) {
      x = 0.0;
      b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
        for (std::size_t i = 0; i < n; ++i)
          x = fmadd(st.fa[i], static_cast<double>(m(b.v_, i)),
                    fmadd(st.fb[i], static_cast<double>(m(b.q_, i)), x));
        for (int j = 0; j < st.efforts(K); ++j) {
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
    double e[SubstepString<T>::kMaxEfforts];
    double work = 0.0;  // sum_j psi_dj e_j, over a pair's points too
    SubstepString<T>::dash_efforts(
        st.dash, K, st.ell, SubstepString<T>::kMaxSteps, e,
        [&](int m) noexcept BDSM_NONBLOCKING { return fmadd(2.0 * st.psidj[m], vref, st.pj[m]); },
        [&](int m, int, double) noexcept BDSM_NONBLOCKING {
          x = fmadd(st.ku[m], e[m], x);
          work = fmadd(st.psidj[m], e[m], work);
        });
    substep_set_r0(st, x, work / K, vref);
  }
}

/// Each string's held flow as the latest host solve implies it, into v (one per group string):
/// vhat = v_b + w Delta_h / 2, with Delta_h the solve's velocity change of the string's host row
/// (delta_, by host_deltas()) and w the attachment weight; v_b on an unattached string. Per sample,
/// O(strings).
template <class T>
void Cluster<T>::substep_flows(const SubstepGroup<T>& g, double* v) const noexcept BDSM_NONBLOCKING {
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    const StringSlot& ss = strings_[static_cast<std::size_t>(st.outer)];
    v[k] = ss.hidx >= 0 ? fmadd(0.5 * ss.w, delta_[static_cast<std::size_t>(ss.hidx)], st.slow.v_b)
                        : st.slow.v_b;
  }
}

// -- The predicate: can a contact close within the step? ----------------------------------------------------

/// The part of each contact's rate bound that holds for the whole step whatever the held flow
/// (SubstepContact::rate0) [m/s]: the rigid bodies' terms coeff v (their flows are constant without
/// force) and w_abs sqrt(2 E) per string term (E the string's e_rel). Once per step, at its start
/// (substep_begin), so each host solve's evaluation adds only the flow's terms. O(contacts x terms).
template <class T>
void Cluster<T>::substep_bound_base(SubstepGroup<T>& g) const noexcept BDSM_NONBLOCKING {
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

/// Whether some contact of group g may close within the step at the held flows v (one per group
/// string; the overview's predicate). True for a live contact (d > 0, or a force last step), and for
/// one whose compression bound d + T (1 + 1e-6) max(rate, 0) reaches 0, with rate the step's bound:
/// rate0 plus, per string term, w_jump |v - vhat| + c_psi v + c_off |v|, and w_abs dterm |v| for a string
/// whose dashpot runs. False: every contact's force is exactly zero in every sub-step, and the idle map is
/// exact. The 1e-6 margin covers the bound's own rounding. Per sample, O(contacts x terms). Tests:
/// test_substep_dampers.cpp's "Damped sub-stepping: the can-close bound holds at every sub-step with a
/// dashpot engaged" and "... a scene needs the can-close bound's dashpot term"; test_substep_contract.cpp's
/// "Sub-stepping contract: the predicate's dashpot term with mixed engagement".
template <class T>
bool Cluster<T>::substep_can_close(const SubstepGroup<T>& g,
                                   const double* v) const noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  const bool dash = g.engaged_ > 0;
  for (int c = 0; c < g.n_con_; ++c) {
    const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    // Live: in contact now, or it pressed during the last step.
    if (cs.d > 0.0 || cs.F_prev != 0.0) return true;
    const SubstepContact& sc = g.con_[c];
    double rate = sc.rate0;  // an upper bound of the compression rate over the step
    for (int t = 0; t < sc.n_str; ++t) {
      const int k = sc.str[t];
      const SubstepString<T>& st = g.str_[k];
      rate = fmadd(sc.w_jump[t], std::fabs(v[k] - st.vhat), fmadd(sc.c_psi[t], v[k], rate));
      // A sub-step's lever may be larger than psi, which is the mean of them.
      rate = fmadd(sc.c_off[t], std::fabs(v[k]), rate);
      // An engaged dashpot's work into the modes (the overview): sqrt(T c / 2) |psi_d vhat|.
      if (dash && st.engaged) rate = fmadd(sc.w_abs[t] * st.dterm, std::fabs(v[k]), rate);
    }
    // The compression over the step is at most d + T max(rate, 0); at 0 it may close.
    if (fmadd(T_ * (1.0 + 1e-6), std::fmax(rate, 0.0), cs.d) >= 0.0) return true;
  }
  return false;
}

// -- A run: its acceptance, the snapshot, the run itself ----------------------------------------------------

/// Whether group g's last run is accepted at the latest host solve's flows v (ADR-0002 6.5 item 5):
/// every contact's law holds, in every sub-step, at the motion the run's solve predicted (xs, xe)
/// shifted by the superposition's offsets to v, off_j = sum_t coeff_t (v - vrun) Y_t(j):
/// |F - Phi(d0, d1)| <= rel_tol max(|F|, F_tiny) + 8 eps Phi' (|d0| + |d1 - d0| + |off0| + |off1|),
/// ADR-0001 5.4's form with its rounding term (eps of double). rel_tol is kSubstepRelTol (1e-12) in
/// double while a rerun can follow, else 5.4's kContactRelTol (1e-9); final_run says none can (P_max
/// runs, or the last host solve). After an inner solve that missed or fell back (fallback_) the run is
/// accepted once v has converged to its flow, to 1e-12 relative (ADR-0002 6.5 item 6: a Newton
/// failure, committed where its passivity check holds at the committed motion). Counts its law
/// evaluations. Per sample; O(contacts x K x terms). Tests: test_substep_review.cpp's "Sub-stepping
/// review: runs are accepted by ADR-0001 5.4's joint tolerance" and "Sub-stepping verification: a
/// fallback step is committed once vhat has converged".
template <class T>
bool Cluster<T>::substep_accepted(const SubstepGroup<T>& g, const double* v,
                                  bool final_run) const noexcept BDSM_NONBLOCKING {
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

/// The fast side's state at the step's start, taken before its first run: each string's modes (q0,
/// v0, in T: bit for bit), each rigid body's (q, v), each contact's compression and force history,
/// and the fast cluster's Newton-failure count, sample time and control-tick phase. A rerun restores
/// it (substep_restore), so that every run starts the host step from the same state and its
/// failures and clock count from the same values. Per sample, O(N).
template <class T>
void Cluster<T>::substep_snapshot(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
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

/// Put the snapshot back (substep_snapshot), before a rerun: the strings' modes and the rigid bodies'
/// state (each bank's flows recomputed from it, and a StringLayout's precomputed free pass voided:
/// touch()), each contact's compression and force history, and the fast cluster's Newton-failure
/// count, sample time and control-tick phase. The values return bit for bit (the rigid bodies'
/// through double, which holds T exactly). Per sample, O(N).
template <class T>
void Cluster<T>::substep_restore(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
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

/// One run of the fast side over the host step, held at vrun[k] [m/s] for group string k (ADR-0002
/// 6.5 item 2): the snapshot (first run) or its restore, the jump, K steps of the fast cluster (its
/// contacts by 5.4 at step tau; a rerun's warm starts are the previous run's forces), and R0^(K) of
/// the run with its contact forces frozen. Records per contact the force in each sub-step, the node
/// compressions and the solve's predicted motion (the acceptance's), and with Audit the run's
/// dissipation, cross terms, gross work and known efforts' work (the active commit's). Per sample;
/// O(K x the fast cluster's step). Tests: test_substep_review.cpp's "Sub-stepping verification: a
/// run that starts the step starts at the extrapolated flow" and "... a rerun starts its contact
/// solves at the previous run's forces".
template <class T>
template <bool Audit>
void Cluster<T>::substep_run(SubstepGroup<T>& g, const double* vrun) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  // 1. Every run starts from the step's start: snapshot it once, restore it for a rerun. (A group that runs
  //    in one pass has no rerun.)
  if (g.one_pass()) {
    g.fast_failures0_ = f.newton_failures_;
  } else if (!g.snap_) {
    substep_snapshot(g);
    g.snap_ = true;
  } else {
    substep_restore(g);
  }
  // 2. Per string: the jump from the last step's flow to vrun (in double, rounded to T), the fast
  //    record held at vrun, X_jumped, and the run's sums from zero. The cached idle sums are void
  //    (the run moves the modes).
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
      b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
        for (std::size_t i = 0; i < static_cast<std::size_t>(st.modes); ++i)
          m(b.v_, i) = static_cast<T>(fmadd(-st.c[i], dv, static_cast<double>(m(b.v_, i))));
      });
      b.touch();
      b.recompute_flows();
    }
    // The fast record held at vrun: the fast string's interior flows take psi_i vrun, its beta port
    // no effort (unattached: delta 0). Its u_b is unused (the slow record holds the boundary's).
    CBBoundary& fb = *str.bd_;
    fb.u_b = 0.0;
    fb.v_b = fb.v_b_now = vrun[k];
    st.flowb0 = b.flow_end(str.pi_);
    st.eacc = 0.0;
    st.drun = 0.0;
    st.cross = 0.0;
  }
  // 3. The contacts' start compressions, and the run's audit sums from zero.
  for (int c = 0; c < g.n_con_; ++c) g.con_[c].d[0] = f.contacts_[static_cast<std::size_t>(c)].d;
  g.bank_diss_ = 0.0;
  g.gross_ = 0.0;
  g.extw_ = 0.0;
  // 4. The K sub-steps: the fast cluster's own step, with the step's known efforts and, on a rerun,
  //    the previous run's forces as warm starts; after each, what the acceptance, R0^(K) and the
  //    audit need.
  double warm[SubstepGroup<T>::kMaxContacts] = {};
  for (int i = 0; i < K; ++i) {
    if (g.ext_) substep_load_efforts(g);  // the host step's known efforts, in every sub-step
    // This sub-step's levers (ADR-0016), which the fast strings' own step reads as psi.
    for (int k = 0; k < g.n_str_; ++k)
      if (const SubstepString<T>& st = g.str_[k]; st.shifts)
        for (int t = 0; t < st.ports; ++t)
          f.strings_[static_cast<std::size_t>(st.fast)].s->psi_[static_cast<std::size_t>(t)] = st.psij[t][i];
    if constexpr (Audit) {
      for (int k = 0; k < g.n_str_; ++k) {
        SubstepString<T>& st = g.str_[k];
        const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
        b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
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
    // Each contact's force and node compression, and the motion its solve predicted (in double):
    // xe = d + dd_free - (tau / 2) b F, its end compression as ContactState records the solve.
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
      // Audited: the run's modal dissipation, and the cross term sum_n rho_n,i vbar_n,i of this
      // sub-step (vbar from the velocities before it, vscr, and after it).
      if constexpr (Audit) {
        const ModalBank<T>& b = str.bank_;
        st.drun += b.last_audit().dissipated;
        const auto n = static_cast<std::size_t>(st.modes);
        const double* rho = &st.rho[static_cast<std::size_t>(i) * n];
        double x = st.cross;
        b.with_modes([&](auto mm) noexcept BDSM_NONBLOCKING {
          for (std::size_t m = 0; m < n; ++m)
            x = fmadd(rho[m], 0.5 * (st.vscr[m] + static_cast<double>(mm(b.v_, m))), x);
        });
        st.cross = x;
        for (int p = 0; p < st.points && st.engaged; ++p) {
          // The dashpot's T c fbar^2 as the fast cluster books it, point by point, and its cross term.
          const double fbar = 0.5 * (st.dash.at(p).f0 + str.flow_end(st.dport + p));
          const double tc = f.T_ * st.dash.c;
          st.ddrun = fmadd(tc * fbar, fbar, st.ddrun);
          st.dcross = fmadd(tc * fbar, st.rbd[i * st.points + p], st.dcross);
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
  for (int k = 0; k < g.n_str_; ++k)  // the levers' means again, as the strings were given them
    if (const SubstepString<T>& st = g.str_[k]; st.shifts)
      for (int t = 0; t < st.ports; ++t)
        f.strings_[static_cast<std::size_t>(st.fast)].s->psi_[static_cast<std::size_t>(t)] = st.psi[t];
  // 5. The next rerun's warm starts; whether this run's inner solve missed or fell back (the
  //    restore reset the count, so only this run's count); and each string's R0^(K) with this run's
  //    forces frozen: X = X_end - X_jumped, E = eacc / K, held at vrun.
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

// -- The step's phases: begin, and the passes ---------------------------------------------------------------

/// Phase 3 of a host step (step()'s numbering), before the free phase (phase 4): per group, a state set
/// directly and the known efforts (substep_look), then R0^(K) into each slow record. A group whose
/// contact is live, or can close within the step at the predicted flow, runs at once at that flow, so
/// that its P_max runs fit in P_max host solves (ADR-0002 6.10); the host solve then checks it. So does
/// a group with a known effort (the idle map takes none) and the explicit reference. Any other group
/// loads the idle relation; the predicate is evaluated again at every host solve, where a group it finds
/// closable starts with the solves that are left. The predicted flow is the extrapolation
/// 2 vhat - vhat_prev of the last two steps' held flows; for a group that runs in one pass it is the last
/// step's, the only one its contacts feel. Per sample. Test: test_substep_review.cpp's
/// "Sub-stepping review: host solves per step at most P_max".
template <class T>
template <bool Audit>
void Cluster<T>::substep_begin() noexcept BDSM_NONBLOCKING {
  for (int gi = 0; gi < n_groups_; ++gi) substep_begin_group<Audit>(*groups_[static_cast<std::size_t>(gi)]);
}

/// Phase 3 for group g alone (substep_begin says what it does). It reads this cluster's effort rows of
/// the group's strings, which nothing writes in this phase, and writes only the group's own state: its
/// fast cluster's, its strings' tables and host-rate records (R0^(K)). So the groups' order is free, and a
/// job runs each group's on any participant (cluster_job.hpp's G0).
template <class T>
template <bool Audit>
void Cluster<T>::substep_begin_group(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  if (g.quiet_ && g.ahead_ && !string_ext_pending_) return;  // its last commit left nothing to do
  g.runs_ = 0;
  g.active_ = g.snap_ = g.accepted_ = g.failed_ = g.fallback_ = false;
  if (g.quiet_) {  // nothing happened to it, and it cannot close (cluster_quiet.hpp)
    g.ext_ = false;
    if (string_ext_pending_) substep_efforts(g);  // none is its own: its rows of them to 0, as substep_look
    if (!g.ahead_) quiet_relation(g);
    return;
  }
  substep_look(g);  // a state set directly since the last step; the known efforts (ext_)
  double v[SubstepGroup<T>::kMaxStrings];  // the extrapolated flow 2 vhat - vhat_prev, or vhat (one pass)
  for (int k = 0; k < g.n_str_; ++k)
    v[k] = g.one_pass() ? g.str_[k].vhat : fmadd(2.0, g.str_[k].vhat, -g.str_[k].vhat_prev);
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

/// R0H, the host rows' summed free reactions w R0, again from every string's record in string order
/// (as the free phase sums them), after runs changed their groups' R0^(K): the next host solve's
/// right-hand side. Per sample, O(strings).
template <class T>
void Cluster<T>::recompute_r0h() noexcept BDSM_NONBLOCKING {
  for (int a = 0; a < n_hport_; ++a) R0H_[static_cast<std::size_t>(a)] = 0.0;
  for (int s = 0; s < n_strings_; ++s) add_free_reaction(strings_[static_cast<std::size_t>(s)]);
}

/// Phase 7, after the first solve (phases 4-6): the passes (ADR-0002 6.5), at most P_max host solves in all
/// (6.10). A run may follow a solve only while solves are left, so every group is judged at the last
/// solve by 5.4's tolerance and a group that started late has as many runs as solves were left. A
/// contact first found closable at the last solve still runs, and the host is solved once more
/// (P_max + 1 solves): leaving it idle would store its potential with no work booked. It needs the
/// solved flow at the last solve to cross the predicate's bound, which the earlier solves' flows did
/// not; substep_max_solves() reports it. failures0 is the host's Newton-failure count before the
/// step's first solve: each re-solve starts from it, so only the last solve's failures count. Per
/// sample. Tests: test_substep_review.cpp's "Sub-stepping verification: a contact that a host solve's
/// flow closes starts late and closes" and "... one Newton failure per step across the passes' host
/// solves"; test_cluster_job.cpp's "the job path gives the serial step's bits where a group starts at the
/// last host solve or later" (steps of P_max + 1 and P_max + 2 solves).
template <class T>
template <bool Audit>
void Cluster<T>::substep_passes(std::uint64_t failures0) noexcept BDSM_NONBLOCKING {
  int solves = 1;
  double v[SubstepGroup<T>::kMaxStrings];
  // Each pass: the latest solve's flows; every group judged or started there; the host solved again
  // if any group ran.
  for (;;) {
    host_deltas();  // the solved host motion: vhat = v_b + delta / 2 per sub-stepped string
    quiet_admit();  // the quiet groups stay idle, or join the others here
    const bool last_solve = solves >= SubstepGroup<T>::kMaxPasses;
    bool ran = false;
    for (int i = 0; i < n_awake_; ++i) {
      SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(awake_[static_cast<std::size_t>(i)])];
      substep_flows(g, v);
      if (substep_judge(g, v, last_solve)) {
        substep_run<Audit>(g, v);
        ran = true;
      }
    }
    if (!ran) break;
    substep_resolve(failures0);
    ++solves;
  }
  substep_passes_end(solves);
}

/// One pass's decision for group g at the latest host solve's flows v (substep_flows): true when it
/// must run from them. An idle group starts if a contact can close there (the predicate, evaluated at
/// every solve). A running one is judged there: accepted_ says whether its last run holds, and if it does
/// not, the group runs again, unless no rerun can follow: at the P_max-th solve or later (last_solve), or
/// after P_max runs of its own. A group that runs in one pass is not judged: its run holds at every flow; and
/// an idle one is asked at the last step's flows, as its begin did (it can start here only if it was quiet
/// then). A decision reads and writes its own group alone, and counts the judgment's law evaluations in this
/// cluster: so a pass's decisions may all come before its runs, for the same decisions and counts, as a job
/// makes them (cluster_job.hpp's job_judge). Per sample.
template <class T>
bool Cluster<T>::substep_judge(SubstepGroup<T>& g, const double* v,
                               bool last_solve) noexcept BDSM_NONBLOCKING {
  // An idle group: the predicate at this solve's flow; closable, it starts here.
  if (!g.active_) {
    double last[SubstepGroup<T>::kMaxStrings];
    if (g.one_pass()) {  // the flows that its contacts feel in this step
      for (int k = 0; k < g.n_str_; ++k) last[k] = g.str_[k].vhat;
      v = last;
    }
    if (!substep_can_close(g, v)) return false;
    g.active_ = true;
    return true;
  }
  // A running group: judged at this flow; missed with a rerun left, it runs again from it.
  for (int k = 0; k < g.n_str_; ++k) g.str_[k].vjudged = v[k];
  if (g.one_pass()) {  // the flow does not reach its contacts
    g.accepted_ = true;
    return false;
  }
  const bool final_run = last_solve || g.runs_ >= SubstepGroup<T>::kMaxPasses;  // no rerun can follow
  g.accepted_ = substep_accepted(g, v, final_run);
  return !g.accepted_ && !final_run;
}

/// The host step again after a pass's runs, with their contact forces frozen in R0^(K): the rows'
/// free reactions summed again, the host elimination and the solve, from the failure count before the
/// step's first solve (failures0), so that only the last solve's outcome counts for the host-rate
/// contacts. Per sample.
template <class T>
void Cluster<T>::substep_resolve(std::uint64_t failures0) noexcept BDSM_NONBLOCKING {
  recompute_r0h();
  newton_failures_ = failures0;
  host_free_phase();
  solve_phase();
}

/// The passes are over after `solves` host solves: the last one's host deltas stand for the apply
/// phase, and the counts of solves are kept (substep_last_solves, substep_max_solves). Per sample.
template <class T>
void Cluster<T>::substep_passes_end(int solves) noexcept BDSM_NONBLOCKING {
  deltas_fresh_ = true;  // apply_phase uses the last solve's deltas as host_deltas formed them
  last_solves_ = solves;
  if (solves > max_solves_) max_solves_ = solves;
}

// ===========================================================================================================
// Per sample: the commit and its audit (no allocation, BDSM_NONBLOCKING)
// ===========================================================================================================

/// The idle commit of group g at the held flows v (the boundary's step-mean flows): its K sub-steps
/// in closed form (ADR-0002 6.6; the overview's "The commit"). Per string: the jump to v and A^K in
/// one pass over the modes (substep_idle.hpp: fused_idle with an engaged dashpot, its K efforts at
/// v first; lifted_idle otherwise), the flows from the new state, the predicate's energy, and each
/// interior port's displacement change (the modes' plus the constraint mode's psi T vhat). The
/// rigid bodies move in closed form, q += T v. Each contact's compression moves by its terms'
/// displacement changes, its rate becomes the end flows', and its force stays zero (a zero shifts
/// into its force history). The fast cluster's clock moves by K steps. Audited (the overview's "How
/// a group books its energy"), into the group's books: the modes' and the dashpot's dissipation, the
/// damper subtotal, and 0 as the open contacts' least work. Per sample; O(N (P + K)). Tests:
/// test_substep.cpp's "Sub-stepping: the collapsed map keeps T1's decay and T6's partials, in double
/// and float32" (each mode's decay rate within 1% and its frequency within 0.1 cent of its design);
/// test_substep_dampers.cpp's "Damped sub-stepping: the collapsed coupled map agrees with explicit
/// sub-steps".
template <class T>
template <bool Audit>
void Cluster<T>::substep_idle_commit(SubstepGroup<T>& g, const double* v,
                                     [[maybe_unused]] SubstepBooks& books) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  const int K = g.K_;
  double dy[SubstepGroup<T>::kMaxStrings][SubstepString<T>::kMaxPorts] = {};
  [[maybe_unused]] double diss = 0.0;
  [[maybe_unused]] double damper = 0.0;
  // 1. The strings: the jump of dv = v - vhat (the new held flow less the last one) and the map.
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    const double dv = v[k] - st.vhat;
    // The pass reads the bank's block columns from their base pointers (ModeColumn::data()):
    // contiguous on an arena bank, in blocks on a StringLayout string's (its ModeOffsets).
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
    if (st.engaged) {
      // An engaged dashpot (substep.hpp): its K efforts at the solved flow, the projections moved
      // by the jump (p_j + dv pij_j); then one pass over the modes (fused_idle). Its dissipation
      // tau c sum_j fbar_j^2, fbar_j = s_j (1 - g Y_dd) / 2.
      double ed[SubstepString<T>::kMaxEfforts];
      double work = 0.0;  // sum_j psi_dj e_j, over a pair's points too
      [[maybe_unused]] double dd = 0.0;
      const int efforts = st.efforts(K);
      SubstepString<T>::dash_efforts(
          st.dash, K, st.ell, SubstepString<T>::kMaxSteps, ed,
          [&](int m) noexcept BDSM_NONBLOCKING {
            return fmadd(2.0 * st.psidj[m], v[k], fmadd(dv, st.pij[m], st.pj[m]));
          },
          [&](int m, [[maybe_unused]] int p, [[maybe_unused]] double s) noexcept BDSM_NONBLOCKING {
            work = fmadd(st.psidj[m], ed[m], work);
            if constexpr (Audit) {
              const double fbar = 0.5 * s * fmadd(-st.dash.at(p).g, st.ydd_at(p), 1.0);
              dd = fmadd(f.T_ * st.dash.c * fbar, fbar, dd);
            }
          });
      row.fa = st.fa.data();
      row.fb = st.fb.data();
      row.uq = st.uq.data();
      row.uv = st.uv.data();
      row.phq = st.phq.data();
      row.phv = st.phv.data();
      substep_detail::IdleSums sums;
      if (b.contiguous_) [[likely]]
        substep_detail::fused_idle_pk<T, Audit>(st.ports, efforts, row, dv, ed, sums);
      else
        substep_detail::fused_idle_pk<T, Audit>(st.ports, efforts, row, dv, ed, sums, b.q_.offsets());
      b.touch();
      b.recompute_flows();
      st.e_rel = 0.5 * sums.e2;
      if constexpr (Audit) {
        // The modes' energy change is -D_modal - D_dash - tau vhat sum_j psi_dj e_j: the last term is
        // work through the boundary, which the slow equation's mean of psi_dj e_j carries.
        diss += fmadd(-f.T_ * v[k], work, 0.5 * (sums.e2j - sums.e2));
        damper += dd;
      }
      for (int t = 0; t < st.ports; ++t) dy[k][t] = fmadd(str.psi(t), T_ * v[k], sums.dy[t]);
      // The step's sum over sub-steps of psi_d e_d (telemetry, as a run's eacc), and the next idle
      // relation's sums (substep_idle_relation).
      st.eacc = work;
      st.xnext = sums.x;
      for (int m = 0; m < efforts; ++m) st.pj[m] = sums.p[m];
      st.cached = st.lanes = true;
      continue;
    }
    // A lifted or undamped string: the per-mode map, its sums in mode order (lifted_idle). It caches
    // no sums: the undamped idle relation forms its own each step (2 multiply-adds per mode).
    substep_detail::LiftedSums sums;
    if (b.contiguous_) [[likely]]
      substep_detail::lifted_idle_p<T, Audit>(st.ports, row, dv, sums);
    else
      substep_detail::lifted_idle_p<T, Audit>(st.ports, row, dv, sums, b.q_.offsets());
    b.touch();
    b.recompute_flows();
    st.cached = st.lanes = false;
    st.e_rel = 0.5 * sums.e2;
    // Free modes dissipate exactly their energy decrease (ADR-0001 2.3: an identity of the update
    // with no effort, in exact arithmetic; here between the jumped state, in double, and the stored
    // mapped one).
    if constexpr (Audit) diss += 0.5 * (sums.e2j - sums.e2);
    for (int t = 0; t < st.ports; ++t) dy[k][t] = fmadd(str.psi(t), T_ * v[k], sums.dy[t]);
  }
  // 2. The rigid bodies' K free sub-steps in closed form (substep_check checked c_q = delta = 0):
  //    the velocity holds, so the flows do too, and q moves by T v; nothing is dissipated.
  for (int bi = 0; bi < f.n_banks_; ++bi) {
    ModalBank<T>& bank = *f.banks_[static_cast<std::size_t>(bi)];
    bank.q_[0] = static_cast<T>(fmadd(T_, static_cast<double>(bank.v_[0]), static_cast<double>(bank.q_[0])));
    bank.touch();
  }
  // 3. The contacts, open throughout: the compression moves by the row's displacement changes (a
  //    rigid body's coeff T v, a string port's dy), the rate is the row's end flows, the force zero.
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
  // 4. The fast cluster's clock, as K steps of its own would move it.
  f.sample_time_ += K;
  f.tick_ = (f.tick_ + K) % kControlPeriod;
  // 5. The books: the dissipation and the damper subtotal; open contacts do no work.
  if constexpr (Audit) {
    books.dissipated = diss;
    books.damper = damper;
    books.contacts = g.n_con_ > 0;  // its contacts stay open: each does no work
    books.contact_min = 0.0;
  }
}

/// The active commit of group g: its last run superposed onto the held flows v (ADR-0002 6.5 item 4;
/// the overview's "The commit"). Per string, with dv = v - vrun: (q, v) += dv (rq, rv) per mode (2
/// multiply-adds in double, rounded to T; none at dv = 0, where the run is the committed motion),
/// the flows from the new state and the predicate's energy. Per contact: the end compression
/// d_K + sum_t coeff_t dv Y_t(K), the end rate (the run's last sub-step's plus sum_t coeff_t dv R_t, with the
/// string's own psi_i for that sub-step's lever), and the step's telemetry (mean force, sub-steps in
/// contact). Audited (the overview's "How a group books its energy"), into the group's books: the superposed
/// trajectory's modal and dashpot dissipation (the run's, the cross term and the unit response's), the laws'
/// dissipation and the actual contact work at the committed motion with their least, the known efforts' work
/// and the run's gross work. Per sample; O(N + contacts x K x terms). Tests: test_substep_review.cpp's
/// "Sub-stepping verification: a contact's committed rate is the committed motion's", "... the audit's gross
/// work covers a running group's ports" and "Sub-stepping review: the audit's least contact work is over
/// every group".
template <class T>
template <bool Audit>
void Cluster<T>::substep_active_commit(SubstepGroup<T>& g, const double* v,
                                       [[maybe_unused]] SubstepBooks& books) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  const int K = g.K_;
  double dv[SubstepGroup<T>::kMaxStrings];
  [[maybe_unused]] double diss = 0.0;
  [[maybe_unused]] double damper = 0.0;
  // 1. The strings: the superposition, and the trajectory's dissipation,
  //    sum tau d (vbar_run + dv rbar)^2 = drun + 2 dv cross + dv^2 qd.
  for (int k = 0; k < g.n_str_; ++k) {  // the K-step response to vhat - vhat_run (ADR-0002 6.5 item 4)
    SubstepString<T>& st = g.str_[k];
    ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    dv[k] = v[k] - st.vrun;
    if (dv[k] != 0.0) {
      b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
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
        for (int m = 0; m < st.efforts(K); ++m) qdd = fmadd(tc * st.rbd[m], st.rbd[m], qdd);
        diss += fmadd(2.0 * dv[k], st.dcross, st.ddrun);
        damper += fmadd(2.0 * dv[k], st.dcross, fmadd(dv[k] * dv[k], qdd, st.ddrun));
      }
    }
  }
  // 2. The contacts: the committed compression and rate, the telemetry, and audited the laws at the
  //    committed motion, sub-step by sub-step (the run's node compressions plus the offsets).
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
      const int p = sc.port[t];
      off = fmadd(sc.coeff[t] * dv[sc.str[t]], st.Y[p][K], off);
      roff = fmadd(sc.coeff[t] * dv[sc.str[t]], st.R[p], roff);
      // The run's rate is with the lever of its last sub-step; the rate that the state has at the step's end,
      // and that the idle and the quiet paths and contact_state() form from it, is with psi.
      if (st.shifts) roff = fmadd(sc.coeff[t] * v[sc.str[t]], st.psi[p] - st.psij[p][K - 1], roff);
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
        // The law's dissipation (Phi - F_el) dd, and the actual work (F - F_el) dd with the run's
        // force (F dd - dV, the discrete gradient): equal where the law holds, >= 0 for a passive one.
        cdiss = fmadd(ev.phi - ev.fe, d1 - d0, cdiss);
        const double w = (sc.F[i] - ev.fe) * (d1 - d0);
        cact += w;
        cmin = (c == 0 && i == 0) ? w : min_num(cmin, w);  // min_num: two zeros' sign by the source (fp.hpp)
        off0 = off1;
      }
    }
  }
  // 3. The books.
  if constexpr (Audit) {
    books.ran = true;
    if (g.ext_) {  // the known efforts' work: the run's, and the superposition's e dv Y_i(K)
      double w = g.extw_;
      for (int k = 0; k < g.n_str_; ++k) {
        const SubstepString<T>& st = g.str_[k];
        for (int t = 0; t < st.ports; ++t) w = fmadd(st.ext[t] * dv[k], st.Y[t][K], w);
      }
      books.ext = true;
      books.ext_work = w;
    }
    books.dissipated = diss + g.bank_diss_ + cdiss;
    books.damper = damper;
    books.contact_dissipated = cdiss;
    books.contact_actual = cact;
    books.contacts = true;
    books.contact_min = cmin;
    books.gross = g.gross_;
  }
}

/// Phase 9, after apply_phase (phase 8): each group's commit. vhat is the boundary's step-mean flow as
/// the host moved it, (vb0 + v_b) / 2 per string (substep.hpp, "Energy at host nodes": the balance is
/// exact only there). A running group commits its last run superposed onto it (with the explicit
/// reference, a last run made at it, so no superposition), an idle group its idle map. The held flows
/// then move to it (vhat_prev takes the old vhat), and each fast record is held there. A group that
/// missed (failed_) or fell back counts one Newton failure of the cluster for the step, unless the
/// host's own last solve already counted one: failures0 is the count before the step's first solve.
/// Per sample.
template <class T>
template <bool Audit>
void Cluster<T>::substep_commit(std::uint64_t failures0) noexcept BDSM_NONBLOCKING {
  bool failed = false;
  bool booked = n_contacts_ > 0;  // apply_phase booked the host-rate contacts' least work
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepBooks books;
    substep_commit_group<Audit>(*groups_[static_cast<std::size_t>(gi)], books);
    if constexpr (Audit) substep_book(books, booked);
    failed = failed || books.failed;
  }
  if (failed && newton_failures_ == failures0) ++newton_failures_;  // once per step
}

/// Phase 9 for group g alone (substep_commit says what it does), its audit terms and whether it failed
/// into `books` (freshly made: zeros). It reads this cluster's boundaries of the group's strings, which
/// nothing writes in this phase, and writes only the group's own state and its fast cluster's. So the
/// groups' order is free, and a job runs each group's on any participant (cluster_job.hpp's G6); what
/// crosses groups, the audit's sums and the step's one failure, is the caller's, in group order.
template <class T>
template <bool Audit>
void Cluster<T>::substep_commit_group(SubstepGroup<T>& g, SubstepBooks& books) noexcept BDSM_NONBLOCKING {
  if constexpr (!Audit) {
    if (g.quiet_) {
      quiet_commit(g);
      quiet_floors(g);
      ++g.idle_steps_;
      return;
    }
  }
  Cluster<T>& f = *g.fast_;
  double v[SubstepGroup<T>::kMaxStrings];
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
    substep_active_commit<Audit>(g, v, books);
    g.failed_ = !g.accepted_;
    ++g.active_steps_;
    if (g.runs_ > g.max_runs_) g.max_runs_ = g.runs_;
    if (g.failed_ || g.fallback_) {
      ++g.failures_;
      books.failed = true;
    }
  } else {
    substep_idle_commit<Audit>(g, v, books);
    ++g.idle_steps_;
  }
  // The new held flows: the modes are held relative to v from here on.
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    st.vhat_prev = st.vhat;
    st.vhat = v[k];
    CBBoundary& fb = *f.strings_[static_cast<std::size_t>(st.fast)].s->bd_;
    fb.u_b = 0.0;
    fb.v_b = fb.v_b_now = v[k];
  }
  if (g.quiet_) {  // an audited step of a quiet group, by the idle commit: nothing is left behind, or ahead
    f.rates_behind_ = g.behind_ = g.ahead_ = false;
    quiet_floors(g);
  }
}

/// One group's books into the step's audit (audited steps), in group order: each field one chain over the
/// groups, as the host's own terms stand in it. A field a group has no term for is left alone, since
/// adding a +0 would turn a sum of -0 into +0. The least contact work is over every contact of the
/// step, the host-rate ones (apply_phase) and each group's; booked says whether it already holds one
/// (min_num: two zeros' sign by the source, as the host's, fp.hpp). Per sample.
template <class T>
void Cluster<T>::substep_book(const SubstepBooks& books, bool& booked) noexcept BDSM_NONBLOCKING {
  if (books.ext) audit_.ext_work += books.ext_work;
  audit_.dissipated += books.dissipated;
  audit_.damper_dissipated += books.damper;
  if (books.ran) {
    audit_.contact_dissipated += books.contact_dissipated;
    audit_.contact_actual_dissipated += books.contact_actual;
    audit_.gross_work += books.gross;
  }
  if (books.contacts) {
    audit_.contact_actual_dissipated_min =
        booked ? min_num(audit_.contact_actual_dissipated_min, books.contact_min) : books.contact_min;
    booked = true;
  }
}

}  // namespace bdsm
