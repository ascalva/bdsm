#pragma once
// -- Junctions / Cluster's live set: a step's loops without the hammers that rest ---------------------------
// OBJECT:    the definitions of Cluster's live set (ADR-0003 4.4, items 1 and 2; its step P2), included at
//            the end of cluster.hpp: which keys (a hammer and its contacts) take part in a step, how a key
//            whose hammer rests leaves the step's loops and what brings it back, the certificate that shows
//            its contacts cannot close, and the short tail that keeps their compressions exact meanwhile.
// INVARIANT: a step over the live set gives the bits of a step over everything, signed zeros included, in
//            every state, force, flow, counter and audit (Level 0, ADR-0003 2.1); a contact outside it could
//            not close at any point of the solve, whatever forces the solver tried; its compression, rate
//            and start compression are the full step's at every sample; what is not computed for it is
//            listed below and reads as the last solve that posed it left it; the per-sample functions
//            never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_set.cpp's "live set: random scenes, on against off, double" and "live set: the
//            T21 library, on against off, double" (in lockstep, every recorded quantity bit for bit:
//            restrikes of ringing detuned keys, catches, impedance changes at ticks, efforts from outside,
//            direct edits), "live set: the floating-point mode may change between two steps", "live set: a
//            resting contact closed within one step is foreseen", "live set: random scenes, its bound beside
//            the full solve", "live set: the certificate bounds a string's motion" and "live set: what the
//            bound does not hold for gets no certificate"; T21's lockstep runs, whose reference has the set
//            off (the job path at 1 to 8 participants); debug builds: the exact test beside the bound at
//            every solve of every scene, which stops the program on a disagreement; the mutants M25a, M25b
//            and M25c (a contact that can close stays out: its gap's floor, the rows' motion or the solve's
//            forces not looked at) and M26 (an idle contact's compression frozen); static: BDSM_NONBLOCKING,
//            by -Werror=function-effects in the tests (clang 20+).
// SEE:       ADR-0003 4.4 (what may be skipped and what may not), 3.4 (why the compression is never frozen),
//            2.1 (Level 0), 7.4 (the tests); ADR-0002 6.6 (the sub-stepped keys' bound, which this one is
//            adapted from; cluster_substep.hpp's "can close within the step"); cb_string.hpp (the string in
//            its moving end's frame, the dashpot); cluster.hpp (the step, the declarations and the records);
//            cluster_job.hpp (the job path, which calls the same functions on its driver).
//
// Most of a piano's hammers rest most of the time. A step over every bank, solver port and contact spends
// more on 80 resting hammers than on eight that play: the hammers' passes over a mode that does not move,
// the flows of ports nothing presses, and, while a chord sounds, a contact solve whose every residual scans
// every contact twice over. All of that work has a known result. A hammer at rest with no effort on it ends
// a step where it began. A contact that is open and cannot close has the force +0, and a force of +0 adds
// nothing to a sum. So such a key can leave the loops without changing a bit, provided two things are known
// for certain: that its hammer rests, and that its contacts cannot close in this step.
//
// Words. A key here is a hammer, a bank of one mode and one port, with the contacts it has. A key is idle
// while it is outside the live set, and live otherwise; it leaves and returns whole.
//
// Which keys may leave (build_live_set, at prepare()). Those for which "cannot close" can be shown from the
// host rows' motion alone: the hammer is a bank of its own, hosting nothing; each of its contacts is between
// it and strings that no other contact touches, each string hung on a host row and stepped in a run of a
// StringLayout, or between it and a wall. No key may leave in a cluster with junctions, whose forces would
// reach the rows from outside the bound, or in a sub-stepped group's fast cluster, whose idle steps have a
// bound of their own. Everything else (a damper felt's contact, a hammer on an arena string) stays in the
// loops for good, and nothing changes for it. Nor does a key leave whose strings the bound does not hold for
// (live_measure, live_certify): modes that could gain energy, a string changed without its prepare().
//
// What a step does not compute for an idle key, and why the bits stay:
//
//   skipped                                  because
//   the hammer's free pass and apply         they end where they begin ("A hammer at rest")
//   its ports' start flows                   last step's end flows, which start_flows hands over
//   its ports' phi, and a_c and dd_free      they only decide whether the contact can close
//   the contact in the solver's loops        F = Phi = 0: no term of any sum
//   its ports' e_S, and their scatter        +0, as they were left
//   its Schur entries at a host update       evaluated if a loop asks for one, stored by live_return
//
// Kept at every step, by the idle tail (live_tails): the ports' end flows f_end_, the rate, the compression
// d+ = d + (T/2)(rate + rate+) and the start compression, in the arithmetic of the step's own tail. The
// force history, the force and the iterations are +0 and 0, and stay. ContactState's free_increment and
// half_T_b describe a problem the solver did not pose, and keep their last values (complete_idle_contacts
// fills them in for a test).
//
// Why the compression is not frozen (ADR-0003 3.4). A ringing string keeps moving under a hammer that
// rests, and the next strike throws the hammer from where the two then are. Frozen compressions moved the
// restrikes of ringing keys by up to 0.45 mm, and the board's sound after them by 7-10% of its peak.
//
// A hammer at rest. It is recognized by watching, not by its velocity: a step that ends with the hammer's
// coordinate, velocity and flow on the very bits it began with, with no effort on it, is a map's fixed
// point, and the next step would repeat it. So a caught hammer leaves from the second step after its catch,
// and one drifting at a speed too small to move its coordinate would do as well. (The map is the arithmetic's
// too: where subnormals are flushed, a creep may rest that would move without. So every key returns, and is
// looked at anew, when the thread's floating-point mode changes between two steps.)
//
// The certificate (live_certify). A contact's compression rate is sum_t coeff_t f_t over its ports, and it
// cannot close if its rate stays below what its gap allows. The hammer's flow is constant. A string's port
// has the flow
//
//   f_t = sum_n w_tn v_n + psi_t v_b,      v_b = w f_h,
//
// v_n the modes' velocities in the frame of the string's moving end, f_h its host row's flow and w its
// weight. In that frame let E = sum_n (m_n v_n^2 + k_n q_n^2) / 2 and y = sqrt(2 E); then
//
//   |sum_n w_tn v_n| <= W_t y,             W_t = sqrt(sum_n w_tn^2 / m_n)         (Cauchy-Schwarz).
//
// What can raise y in a step, with no effort on the string? Only its end. The step is linear in the state,
// in the end's velocity change delta = w Delta_h, which drives the modes through beta's weights M_qb,n, and,
// with a dashpot on port d, in the end's mean velocity vbar_b = w fbar_h, which drags the dashpot along. By
// the energy balance of each part alone:
//
//   the state     y+ <= y                               the modes and the dashpot only lose energy
//   delta         y+ <= J |delta|                       from rest, E+ <= |delta| J y+ / 2, with
//                                                       J = sqrt(sum_n M_qb,n^2 / m_n)
//   vbar_b        y+ <= 2 sqrt(T / Y_dd) |psi_d vbar_b| from rest, E+ <= T e fbar_d with fbar_d = Y_dd e / 2
//                                                       and |e| = c |psi_d vbar_b| / (1 + c Y_dd / 2), which
//                                                       is at most 2 |psi_d vbar_b| / Y_dd for any c >= 0
//
// so y+ <= y + J |w Delta_h| + D |w fbar_h|, D = 2 sqrt(T / Y_dd) |psi_d|, whatever the damper does: a pedal
// that moves c needs no new certificate. A pair's two points do not feel each other within a step
// (cb_string.hpp), so their two energies add, and D is the root of the sum of the two squares. (A6's bound
// has sqrt(T c / 2) for the last factor, which is smaller for a light damper and has to follow c.)
//
// One number for the rows. Rather than follow every string, the cluster keeps one sum over its steps,
//
//   live_motion_ += a + s (b + a / 2),     a = max_h |Delta_h|,  b = max_h |f_h| at the step's start,
//
// s = kLiveFlowShare, so that b + a / 2 >= |fbar_h|. A string's y then grows, since its certificate, by at
// most |w| max(J, D / s) times what the sum has grown by. (What the sum loses to rounding stays far below any
// certificate's span: kLiveLeastSpan, and live_restart_sum.) A contact of gap g = -d keeps `keep` = g / 2,
// and its certificate is the most the sum may grow by before its rate could reach keep / (2 T kLiveMargin):
//
//   sum_t |coeff_t| (W_t (y_t + |w| max(J, D / s) growth) + |psi_t w| kLiveRowSpeed)
//                                                   + |coeff_h f_h|  <=  keep / (2 T kLiveMargin),
//
// for rows no faster than kLiveRowSpeed, which every step checks. Below that rate a step moves the
// compression by at most 0.4 keep. The key goes live again once d rises above -keep (the tail looks at every
// step), so while it is idle every step starts with d <= -keep and can end at -0.6 keep at the closest: the
// contact stays open, with room for the bound's rounding and for a string whose stored coefficients are not
// quite those of its stored mass and stiffness (kLiveMargin; kLiveSteps bounds how long rounding may add up).
// A return that came a step late would still find the contact open, at -0.2 keep, which leaves P4 free to run
// the tails during the next sample (ADR-0003 4.4: "over two samples").
//
// So the whole set is watched by a few comparisons per step: live_motion_ against the least of the
// certificates' ends. Certificates cost a pass over the key's strings' modes; at most one is made per step,
// round robin, for a hammer that has come to rest or for a key whose certificate is half used up.
//
// Inside the solve. Two things move the rows in a step: their free motion, known after the host
// elimination, and the forces of the live contacts, which the solver is still looking for. Both are asked
// before they are used:
//
//   live_admit_motion    after each host elimination: a = max |delta0_|. A key whose certificate ends below
//                        it joins the solve. What is left for the forces is live_forces_ [N]: forces
//                        F press on the rows with at most sum_c push_c |F_c|, push_c = sum_t |coeff_t w G_t|
//                        (1 for a contact's port on a row itself), and move a row by at most the largest
//                        entry of M Y_H times that.
//   live_admit_forces    before each joint residual, for the forces it judges, and before the final
//                        telemetry: sum_c push_c |F_c| against live_forces_.
//   live_join            a key that must join in the middle of a solve gets what the loops would have made
//                        for it: its hammer's free pass, its ports' phi, its contacts' free increments, and
//                        zeros in the solver's rows, which is what every loop so far would have left there.
//
// So the solver takes the same path with the same bits as over every contact, trial forces included. On a
// piano's board no key joins in the middle of a solve (an ff chord of eight keys on the piano proxy presses
// at most 0.0006 of live_forces_); on a light one, a gram of board under a hammer, keys do, and the tests go
// there. A fallback (contact_fallback) judges the work of every contact, so every key joins first.
//
// What brings a key back at the next step's start (live_begin), besides its certificate's end:
//
//   event                                             seen by
//   the hammer thrown, caught, retuned, put to sleep  its bank's edit count
//   a string's state or boundary set, a retune, its   the layout's mark of an untouched string
//     dashpot's port moved                              (StringLayout::untouched, one scan per run)
//   set_contact_compression                           LiveKey::wake
//   a known effort on the hammer or a string          the pending flags, then the rows
//   a host bank's state set directly                  the bank's edit count (every key returns)
//   another floating-point mode                       the thread's control register (every key returns)
//   the gap at half of what it was                    the tail, LiveKey::wake
//
// A damper's c and a string's staged Z are no events: neither enters the bound.
//
// Whose parts. Between two steps a caller may change the parts in every way of the table, and the bits stay.
// What the table does not see is a part stepped by somebody else: a hammer's bank through its own free_pass()
// and apply(), a string through advance_boundary() or its layout's kernels, or the same parts under a second
// cluster that takes turns with this one. The live set then goes by a motion it was not told of; prepare()
// takes every key back and makes that right again. Nothing in the engine does so (the exact test below stops
// a debug build that does).
//
// Per step:
//
//   where in the step        function           what
//   after the host updates   live_begin         the events, one certificate, the lists
//   after delta0             live_admit_motion  the rows' free motion against the certificates
//   in the contact solve     live_admit_forces  the forces against what the certificates leave
//   after the contacts'      live_end           live_motion_, the idle tails, whether each live hammer rests
//     own tails
//
// The step calls them where it has a key or a sub-stepped group (live_admit_forces: an idle key); without
// either its lists stay over everything, as build_live_set leaves them.
//
// The lists (StepLists) hold the indices of the live set's banks, ports and contacts in increasing order, so
// that every sum over them keeps its order (ADR-0003 2.2); they are rebuilt when a key leaves or returns. An
// audited step goes over everything (its sums take a term, if a zero one, from every contact, and every
// bank writes its audit), and the set is kept up beside it.
//
// The exact test (live_check_open; ADR-0003 7.4's "Active lists"). In a debug build, or when a test asks,
// every solve also computes for every idle contact what the loops would have: its start rate, its free
// increment, and its end compression at the forces being judged. The bound is right if none of them could
// close and every start rate is the last end rate.
//
// Not here: the step, the solver and the records (cluster.hpp); the sub-stepped keys, whose own short path
// goes by the same sum of the rows' motion (cluster_quiet.hpp); idle tails run by the rows' owners (ADR-0003
// 4.3's S2, its step P4: live_tails takes a range of keys for it); strings that sleep one by one (ADR-0002
// 3.3 to 3.9: not built, a piano sleeps as a whole).

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/rt/denormal.hpp"

namespace bdsm {

// ===========================================================================================================
// Plan time: which keys may leave
// ===========================================================================================================

/// Whether bank b can be the hammer of a key that may leave: one mode, one port, no one-port element, off
/// every host row, and used once: not a string's bank, nor added twice. Plan time.
template <class T>
bool Cluster<T>::live_hammer_ok(int b) const noexcept {
  const ModalBank<T>* const bank = banks_[static_cast<std::size_t>(b)];
  if (bank->modes() != 1 || bank->ports() != 1 || bank->elements() != 0) return false;
  for (int o = 0; o < n_banks_; ++o)
    if (o != b && banks_[static_cast<std::size_t>(o)] == bank) return false;
  for (int s = 0; s < n_strings_; ++s) {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (ss.host == b || &ss.s->bank() == bank) return false;
  }
  return true;
}

/// Whether contact c can be a contact of a key that may leave: one term on a hammer (live_hammer_ok), the
/// others on strings stepped in a run and hung on a host row, which no other contact and no junction touches
/// (users) and which the cluster holds once. Plan time.
template <class T>
bool Cluster<T>::live_contact_ok(int c, std::span<const int> users) const noexcept {
  const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
  int hammers = 0;
  for (int t = 0; t < cs.count; ++t) {
    const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
    if (!std::isfinite(tm.coeff)) return false;
    const PortSlot& ps = ports_[static_cast<std::size_t>(tm.port)];
    if (ps.kind == 0) {
      if (++hammers > 1 || !live_hammer_ok(ps.owner)) return false;
      continue;
    }
    const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
    if (ss.run < 0 || ss.hidx < 0 || users[static_cast<std::size_t>(ps.owner)] != c) return false;
    for (int o = 0; o < n_strings_; ++o)
      if (o != ps.owner && strings_[static_cast<std::size_t>(o)].s == ss.s) return false;
  }
  return hammers == 1;
}

/// The keys the live set may leave out (the overview's "Which keys may leave"), every one of them live, with
/// their contacts and the contacts' terms; and the step's lists over everything. prepare() calls it after the
/// runs and the host rows, which it reads. Scratch: pend_list_ (nothing is staged then). Plan time,
/// allocation-free, O(strings^2 + banks (banks + strings)) at most.
template <class T>
void Cluster<T>::build_live_set() noexcept {
  // 1. Nobody has a key, and every loop goes over everything.
  n_live_keys_ = n_idle_keys_ = 0;
  live_cursor_ = 0;
  live_motion_ = live_last_ = live_speed_ = 0.0;
  live_mobility_ = -1.0;
  live_least_ = live_forces_ = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < every_.size(); ++i) every_[i] = static_cast<int>(i);
  for (int b = 0; b < n_banks_; ++b) key_of_bank_[static_cast<std::size_t>(b)] = -1;
  for (int p = 0; p < n_ports_; ++p) key_of_port_[static_cast<std::size_t>(p)] = -1;
  for (int c = 0; c < n_contacts_; ++c) key_of_contact_[static_cast<std::size_t>(c)] = -1;
  for (int r = 0; r < n_runs_; ++r) runs_[static_cast<std::size_t>(r)].keyed = 0;
  live_lists();
  lists_ = live_set_;
  if (n_junctions_ > 0 || committed_dash_ || owner_ != nullptr) return;
  // 2. Per string, the one contact on it.
  for (int s = 0; s < n_strings_; ++s) pend_list_[static_cast<std::size_t>(s)] = -1;
  for (int c = 0; c < n_contacts_; ++c) {
    const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    for (int t = 0; t < cs.count; ++t) {
      const PortSlot& ps =
          ports_[static_cast<std::size_t>(terms_[static_cast<std::size_t>(cs.first + t)].port)];
      if (ps.kind != 1) continue;
      int& user = pend_list_[static_cast<std::size_t>(ps.owner)];
      user = user == -1 || user == c ? c : -2;
    }
  }
  // 3. Per hammer, in bank order: its contacts, in contact order, if each of them can be a key's.
  int n_con = 0;
  int n_term = 0;
  for (int b = 0; b < n_banks_; ++b) {
    LiveKey key;
    key.hammer = banks_[static_cast<std::size_t>(b)];
    key.bank = b;
    key.first = n_con;
    int con = n_con;
    int term = n_term;
    bool ok = true;
    for (int c = 0; c < n_contacts_ && ok; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      bool on_it = false;
      for (int t = 0; t < cs.count; ++t) {
        const PortSlot& ps =
            ports_[static_cast<std::size_t>(terms_[static_cast<std::size_t>(cs.first + t)].port)];
        on_it = on_it || (ps.kind == 0 && ps.owner == b);
      }
      if (!on_it) continue;
      ok = live_contact_ok(c, pend_list_);
      if (!ok) break;
      live_contacts_[static_cast<std::size_t>(con++)] = LiveContact{c, term, cs.count, 0.0, 0.0};
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
        const PortSlot& ps = ports_[static_cast<std::size_t>(tm.port)];
        LiveTerm lt;
        lt.coeff = tm.coeff;
        lt.port = tm.port;
        if (ps.kind == 0) {
          lt.flow = &key.hammer->flow_end_[0];
        } else {
          const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
          lt.flow = &ss.s->bank_.flow_end_[static_cast<std::size_t>(ps.port)];
          lt.vb = &ss.bd->v_b;
          lt.psi = ss.s->psi(ps.port);
          lt.string = ps.owner;
        }
        live_reach_[static_cast<std::size_t>(term)] = LiveReach{};
        live_terms_[static_cast<std::size_t>(term++)] = lt;
      }
    }
    if (!ok || con == n_con) continue;
    // 4. The key, and its mark on its bank, contacts, ports and runs. A solver port on one of its parts that
    //    no contact uses stays in the loops.
    key.count = con - n_con;
    n_con = con;
    n_term = term;
    const int k = n_live_keys_++;
    live_keys_[static_cast<std::size_t>(k)] = key;
    key_of_bank_[static_cast<std::size_t>(b)] = k;
    for (int i = key.first; i < con; ++i) {
      const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
      key_of_contact_[static_cast<std::size_t>(lc.contact)] = k;
      for (int t = lc.first; t < lc.first + lc.count; ++t) {
        const LiveTerm& lt = live_terms_[static_cast<std::size_t>(t)];
        key_of_port_[static_cast<std::size_t>(lt.port)] = k;
        if (lt.string >= 0)
          ++runs_[static_cast<std::size_t>(strings_[static_cast<std::size_t>(lt.string)].run)].keyed;
      }
    }
  }
}

// ===========================================================================================================
// Per sample: the step's lists
// ===========================================================================================================

/// The live set's banks, solver ports and contacts, each in increasing order, from which keys are idle. Per
/// sample when a key has left or returned; O(banks + ports + contacts).
template <class T>
void Cluster<T>::live_lists() noexcept BDSM_NONBLOCKING {
  const auto keep = [this](std::span<const int> key_of, int n,
                           std::span<int> list) noexcept BDSM_NONBLOCKING {
    std::size_t m = 0;
    for (int i = 0; i < n; ++i) {
      const int k = key_of[static_cast<std::size_t>(i)];
      if (k < 0 || !live_keys_[static_cast<std::size_t>(k)].idle) list[m++] = i;
    }
    return std::span<const int>(list.data(), m);
  };
  live_set_.banks = keep(key_of_bank_, n_banks_, live_banks_);
  live_set_.ports = keep(key_of_port_, n_ports_, live_ports_);
  live_set_.contacts = keep(key_of_contact_, n_contacts_, live_rows_);
}

// ===========================================================================================================
// Per sample: a key's certificate
// ===========================================================================================================

/// Whether a mode's energy can only fall by itself, which every bound of a string's motion rests on. Whatever
/// a mode's stored c_q and delta are, its step is the trapezoidal rule's for some mode (mode_design.hpp's
/// table), the one with
///
///   a = 1 - delta / 2 - c_q T / 4 = m / (T S),     stiffness / mass = c_q / (T a),     S = 1 / y0,
///
/// T the bank's step as its kernels take it (twice half_T_, which a float bank rounds), and that mode loses
/// energy if a > 0 and c_q, delta >= 0. It must be the mode whose energy the bank reports and whose answer to
/// a force y0 gives, each to kLiveShape, and its a must stand out from its type's rounding (kLeastA): then y
/// counts its energy to within a factor that kLiveMargin holds. (Rounding lets the energy of a mode next to
/// the Nyquist frequency grow. At 48 kHz in float y grew in kLiveSteps steps by 1% at the most 15 Hz below
/// it, where kLeastA draws the line, by 8% 5 Hz below it, and sixfold 1.6 Hz below it; in double the line is
/// less than a thousandth of a hertz away.) A mode set by hand to anything else never lets its key leave, nor
/// may a mode without a stiffness, nor numbers so small that a product of the test loses digits, or is
/// flushed. A NaN fails it. `step_s` is that T; the other arguments as the bank stores them, c_q and delta
/// with their own signs.
template <class T>
bool Cluster<T>::live_mode_passive(double mass, double k, double c_q, double delta, double y0,
                                   double step_s) noexcept BDSM_NONBLOCKING {
  constexpr double kLeastA = 8.0 * static_cast<double>(std::numeric_limits<T>::epsilon());
  const double a = 1.0 - 0.5 * delta - 0.25 * step_s * c_q;
  const double a_T = a * step_s;
  const double pull = c_q * mass;
  const auto near = [](double x, double ref) noexcept { return std::fabs(x - ref) <= kLiveShape * ref; };
  return mass > 0.0 && a >= kLeastA && c_q >= 0.0 && delta >= 0.0 && near(y0 * mass, a_T) &&
         pull >= std::numeric_limits<double>::min() && near(pull, k * a_T);
}

/// The constants of the bound for one string term (LiveReach): W_t of its port, the growth
/// max(J, D / kLiveFlowShare) of its string's y per unit of |w| times the rows' motion (the overview's "The
/// certificate"), and the most that a mode, a port's flow or a dashpot's force may be per unit of y. Also
/// whether the bound holds for the string: every mode passive (live_mode_passive), its bank made for the
/// cluster's rate, and no number so small that a product of the bound loses digits, or is flushed.
///
/// The type's smallest numbers. A step whose terms are subnormal, or flushed, misses a mode's update by up to
/// about the least normal number N in q, whatever the state's size, and by c_q N in v: together about
/// sqrt(m + k) N in y, as sqrt(m) c_q <= sqrt(k); and it misses the flow of a dashpot's port by N per mode,
/// whose force moves y by 2 sqrt(T / Y_dd) times as much. `dust` counts four times that for kLiveSteps steps:
/// some 1e-28 for a piano's string in float. It matters to a string whose weights make such motion loud, and
/// to no other.
///
/// Per certificate, after the string's bank was edited or the floating-point mode changed; O(modes).
template <class T>
void Cluster<T>::live_measure(const LiveTerm& term, LiveReach& reach) const noexcept BDSM_NONBLOCKING {
  const StringSlot& ss = strings_[static_cast<std::size_t>(term.string)];
  const ModalBank<T>& b = ss.s->bank_;
  const auto port = static_cast<std::size_t>(ports_[static_cast<std::size_t>(term.port)].port);
  const auto beta = static_cast<std::size_t>(ss.s->pi_);
  reach = LiveReach{};
  reach.known = true;
  reach.edits = b.edits_;
  reach.dash = ss.s->dash_->port;
  // 1. The modes: the sums w^2 / m of the contact's port, of beta and of the dashpot's points, none of whose
  //    terms, nor the weights' squares, may be too small to count; the least mass or stiffness, and the sum
  //    of them all; the coefficients.
  constexpr double kNormal = std::numeric_limits<double>::min();
  constexpr double kDust =
      4.0 * static_cast<double>(kLiveSteps) * static_cast<double>(std::numeric_limits<T>::min());
  double sum[4] = {0.0, 0.0, 0.0, 0.0};
  const int points = ss.s->dashpot_points();
  const std::size_t first = points > 0 ? static_cast<std::size_t>(reach.dash) : beta;
  const std::size_t row[4] = {port, beta, first, first + 1};
  const int rows = points > 1 ? 4 : 3;
  const double step = 2.0 * static_cast<double>(b.half_T_);
  double least = std::numeric_limits<double>::infinity();
  double whole = 0.0;
  bool passive = b.prepared_ && b.T_ == T_;
  b.with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
    for (std::size_t n = 0; n < static_cast<std::size_t>(b.n_); ++n) {
      const auto mass = static_cast<double>(m(b.mass_, n));
      for (int i = 0; i < rows; ++i) {
        const auto w = static_cast<double>(m(b.w_[row[i]], n));
        const double w2 = w * w;
        const double x = w2 / mass;
        passive = passive && (w == 0.0 || (w2 >= kNormal && x >= kNormal));
        sum[i] += x;
      }
      const auto k = static_cast<double>(m(b.stiff_, n));
      passive = passive &&
                live_mode_passive(mass, k, -static_cast<double>(m(b.ncq_, n)),
                                  -static_cast<double>(m(b.ndk_, n)), static_cast<double>(m(b.y0_, n)), step);
      least = std::fmin(least, std::fmin(mass, k));
      whole += mass + k;
    }
  });
  reach.flow = std::sqrt(sum[0]);
  // 2. The most a mode's v or q, or a port's flow, is per unit of y; what the smallest numbers may add to y.
  reach.most = std::fmax(1.0 / std::sqrt(least),
                         std::sqrt(std::fmax(std::fmax(sum[0], sum[3]), std::fmax(sum[1], sum[2]))));
  reach.dust = kDust * std::sqrt(whole);
  // 3. The growth: beta's J, and with a dashpot port 2 sqrt(T / Y_dd) |psi_d| over the share that the row's
  //    speed has in the sum (none for a port that moves no mode). The dashpot's force is at most 2 / Y_dd
  //    times its port's flow W_d y; the row's motion drives less of it than what that motion adds to y does,
  //    since Y_dd <= T W_d^2.
  double grow = std::sqrt(sum[1]);
  if (reach.dash >= 0) reach.psi_d = ss.s->psi(reach.dash);
  double drag = 0.0;  // D, over the points so far
  for (int p = 0; p < points; ++p) {
    if (!(sum[2 + p] > 0.0)) continue;
    const int d = reach.dash + p;
    const double y_dd = b.Y0(d, d);
    passive = passive && y_dd >= kNormal;
    const double one = 2.0 * std::sqrt(T_ / y_dd) * std::fabs(ss.s->psi(d));
    drag = drag > 0.0 ? std::sqrt(fmadd(drag, drag, one * one)) : one;
    grow = std::fmax(grow, drag / kLiveFlowShare);
    reach.most = std::fmax(reach.most, 2.0 * std::sqrt(sum[2 + p]) / y_dd);
    reach.dust += kDust * static_cast<double>(b.n_) * std::sqrt(T_ / y_dd);
  }
  reach.grow = grow;
  reach.passive = passive && std::isfinite(reach.flow) && std::isfinite(grow);
}

/// A certificate for key `key` from the state at this step's start (the overview's "The certificate"): for
/// each of its contacts the compression to stay below (LiveContact::floor), and for the key how far
/// live_motion_ may go (motion_end), past which it is worth renewing (motion_renew), and until which step.
/// True if every contact has room, the last step's motion would leave the certificate standing for kLiveWorth
/// steps, and it is better than the one it renews; else nothing of the key changes. Every comparison is
/// written so that a NaN fails it. Per sample, at most once per step; one energy() per string port, O(modes
/// of the key's strings).
template <class T>
bool Cluster<T>::live_certify(LiveKey& key) noexcept BDSM_NONBLOCKING {
  double least = std::numeric_limits<double>::infinity();
  for (int i = key.first; i < key.first + key.count; ++i) {
    LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
    // 1. The gap's half that the contact keeps, and the rate it may have.
    const double gap = -contacts_[static_cast<std::size_t>(lc.contact)].d;
    if (!(gap >= kLiveLeastGap && gap <= kLiveMostGap)) return false;
    const double keep = kLiveKeep * gap;
    double rate = 0.0;  // the most its rate can be now, at the rows' greatest speed [m/s]
    double gain = 0.0;  // and by how much more per unit of the rows' motion [1]
    for (int t = lc.first; t < lc.first + lc.count; ++t) {
      LiveTerm& lt = live_terms_[static_cast<std::size_t>(t)];
      const double coeff = std::fabs(lt.coeff);
      if (lt.string < 0) {  // the hammer's flow is constant
        rate += coeff * std::fabs(*lt.flow);
        continue;
      }
      const StringSlot& ss = strings_[static_cast<std::size_t>(lt.string)];
      LiveReach& reach = live_reach_[static_cast<std::size_t>(t)];
      const ModalBank<T>& bank = ss.s->bank_;
      const int dash = ss.s->dash_->port;
      if (!ss.s->prepared()) return false;  // changed without the prepare() that asks for: it may gain energy
      if (!reach.known || reach.edits != bank.edits_ || reach.dash != dash ||
          (dash >= 0 && reach.psi_d != ss.s->psi(dash)))
        live_measure(lt, reach);
      if (!reach.passive) return false;
      const double w = std::fabs(ss.w);
      lt.psi = ss.s->psi(ports_[static_cast<std::size_t>(lt.port)].port);
      const double y = std::sqrt(2.0 * bank.energy()) + kLiveTiny + reach.dust;
      // No mode, port flow or dashpot force may leave its type's range on the way, whose NaN the rows need
      // not show: at most the string's whole y in one, after as much of the rows' motion as a certificate's
      // steps can bring, with room for the terms of a step.
      const double most = y + reach.grow * w * (static_cast<double>(kLiveSteps) * 2.0 * kLiveRowSpeed);
      if (!(4.0 * most * reach.most <= static_cast<double>(std::numeric_limits<T>::max()))) return false;
      rate += coeff * (reach.flow * y + std::fabs(lt.psi) * w * kLiveRowSpeed);
      gain += coeff * reach.flow * reach.grow * w;
    }
    // 2. How far the rows may move before the rate could reach keep / (2 T kLiveMargin).
    const double room = keep / (2.0 * kLiveMargin * T_) - rate;
    if (!(room > 0.0) || !std::isfinite(gain)) return false;
    const double span = gain > 0.0 ? room / gain : std::numeric_limits<double>::infinity();
    if (!(span >= kLiveWorth * live_last_) || !(span >= kLiveLeastSpan)) return false;
    if (span < least) least = span;
    lc.next = -keep;
  }
  // 3. A renewal that would end before the certificate it replaces, which has most of its steps to go.
  if (key.idle && !(live_motion_ + least > key.motion_end) && live_steps_ + kLiveSteps / 2 < key.step_end)
    return false;
  // 4. Every contact has one: the key's.
  for (int i = key.first; i < key.first + key.count; ++i) {
    LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
    lc.floor = lc.next;
  }
  key.motion_end = live_motion_ + least;
  key.motion_renew = live_motion_ + 0.5 * least;
  key.step_end = live_steps_ + kLiveSteps;
  return true;
}

// ===========================================================================================================
// Per sample: leaving and returning
// ===========================================================================================================

/// Whether every string under key `key`'s contacts is as its last apply left it (StringLayout::untouched).
/// Per sample, only where some string of a run was touched.
template <class T>
bool Cluster<T>::live_strings_untouched(const LiveKey& key) const noexcept BDSM_NONBLOCKING {
  for (int i = key.first; i < key.first + key.count; ++i) {
    const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
    for (int t = lc.first; t < lc.first + lc.count; ++t) {
      const int s = live_terms_[static_cast<std::size_t>(t)].string;
      if (s < 0) continue;
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (!runs_[static_cast<std::size_t>(ss.run)].layout->untouched(segment_of(ss, s), 1)) return false;
    }
  }
  return true;
}

/// Whether a known effort for the coming step is on key `key`'s hammer or on any interior port of its strings
/// (external_bank_effort, external_string_effort). Per sample, only where an effort waits somewhere.
template <class T>
bool Cluster<T>::live_effort_waits(const LiveKey& key) const noexcept BDSM_NONBLOCKING {
  // By its bits: a thread that flushes subnormals reads one as zero, and the bank records its effort.
  const auto some = [](double e) noexcept { return std::bit_cast<std::uint64_t>(e) != 0; };
  if (some(bank_ext_[bank_row(key.bank)])) return true;
  if (!string_ext_pending_) return false;
  for (int i = key.first; i < key.first + key.count; ++i) {
    const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
    for (int t = lc.first; t < lc.first + lc.count; ++t) {
      const int s = live_terms_[static_cast<std::size_t>(t)].string;
      if (s < 0) continue;
      const double* const e = &str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts];
      for (int a = 0; a < strings_[static_cast<std::size_t>(s)].pi; ++a)
        if (some(e[a])) return true;
    }
  }
  return false;
}

/// Whether live key `key` may leave at this step's start, given a certificate: its hammer rests (`still`, and
/// no sleep that could end it: a sleeping bank skips its passes itself), and the last step left every contact
/// open with a force, a force history and a warm start of +0 and no iterations, so that nothing of it is due
/// to change. Per sample.
template <class T>
bool Cluster<T>::live_ready(const LiveKey& key) const noexcept BDSM_NONBLOCKING {
  if (!key.still || key.hammer->sleep_enabled()) return false;
  // By its bits: neither -0 nor a subnormal, which a thread that flushes them reads as zero.
  const auto plus_zero = [](double x) noexcept { return std::bit_cast<std::uint64_t>(x) == 0; };
  for (int i = key.first; i < key.first + key.count; ++i) {
    const auto c = static_cast<std::size_t>(live_contacts_[static_cast<std::size_t>(i)].contact);
    const ContactSlot& cs = contacts_[c];
    if (!(cs.d < 0.0) || cs.state.active || !cs.state.converged || cs.state.iterations != 0) return false;
    if (!plus_zero(F_[c]) || !plus_zero(cs.F_prev) || !plus_zero(cs.F_prev2) || !plus_zero(cs.state.force) ||
        !plus_zero(cs.state.warm_start))
      return false;
  }
  return true;
}

/// Key `key` leaves the live set, certified, at a step's start. Its hammer's flow goes into both flow vectors
/// (they change places every step, start_flows, and no loop writes it again), its ports' efforts to +0, where
/// the last step left them. The caller rebuilds the lists. Per sample.
template <class T>
void Cluster<T>::live_leave(LiveKey& key) noexcept BDSM_NONBLOCKING {
  key.idle = true;
  ++n_idle_keys_;
  bank_eff_[bank_row(key.bank)] = 0.0;
  for (int i = key.first; i < key.first + key.count; ++i) {
    const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
    for (int t = lc.first; t < lc.first + lc.count; ++t) {
      const LiveTerm& lt = live_terms_[static_cast<std::size_t>(t)];
      const auto p = static_cast<std::size_t>(lt.port);
      e_S_[p] = 0.0;
      if (lt.string < 0) f_start_[p] = f_end_[p] = *lt.flow;
    }
  }
}

/// Key `key` is live again: its hammer is looked at anew (it must be seen resting through a whole step before
/// it can leave once more), and the Schur entries its contacts missed while they were out are stored: their
/// diagonals (refresh_solver_blocks), and their places in the rows stored meanwhile (kColumnSkipped). The
/// caller rebuilds the lists. Per sample.
template <class T>
void Cluster<T>::live_return(LiveKey& key) noexcept BDSM_NONBLOCKING {
  key.idle = false;
  key.wake = false;
  key.still = false;
  key.edits = key.hammer->edits_;
  key.q = key.hammer->q_[0];
  key.v = key.hammer->v_[0];
  key.f = key.hammer->flow_end_[0];
  --n_idle_keys_;
  for (int i = key.first; i < key.first + key.count; ++i) {
    const int c = live_contacts_[static_cast<std::size_t>(i)].contact;
    std::uint8_t& valid = cvalid_[static_cast<std::size_t>(c)];
    if ((valid & kColumnSkipped) != 0) {
      for (int r = 0; r < n_contacts_; ++r)
        if (r != c && (cvalid_[static_cast<std::size_t>(r)] & kRowValid) != 0) store_contact_pair(r, c);
      valid = static_cast<std::uint8_t>(valid & ~unsigned{kColumnSkipped});
      --n_skipped_columns_;
    }
    if ((valid & (unsigned{kRowValid} | kDiagValid)) == 0) refresh_contact_diag(c);
  }
}

/// The idle keys whose certificate ends below `motion` (or every one) join the solve in progress, with what
/// the loops would have made for them so far: the hammer's free pass (which repeats its last one), the free
/// flows of its ports, its contacts' free end rates and increments, no warm start (they could not close), and
/// zeros where the solver's loops would have left zeros (the residuals and slopes, the trial forces, the
/// live-once flags). In a step whose loops go over everything they have been there all along, and only the
/// set changes. Per sample, inside the solve.
template <class T>
void Cluster<T>::live_join(double motion, bool every) noexcept BDSM_NONBLOCKING {
  const bool in_loops = lists_.contacts.data() == every_.data();
  bool joined = false;
  live_least_ = std::numeric_limits<double>::infinity();
  for (int k = 0; k < n_live_keys_; ++k) {
    LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    if (!key.idle) continue;
    if (!every && motion <= key.motion_end) {
      if (key.motion_end < live_least_) live_least_ = key.motion_end;
      continue;
    }
    live_return(key);
    ++live_recalls_;
    joined = true;
    if (in_loops) continue;
    key.hammer->free_pass(&bank_ext_[bank_row(key.bank)]);
    for (int i = key.first; i < key.first + key.count; ++i) {
      const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
      for (int t = lc.first; t < lc.first + lc.count; ++t) {
        const int p = live_terms_[static_cast<std::size_t>(t)].port;
        phi_[static_cast<std::size_t>(p)] = free_flow(p);
      }
      const auto cu = static_cast<std::size_t>(lc.contact);
      ContactSlot& cs = contacts_[cu];
      const double a = row_dot(cs.first, cs.count, phi_);
      const double rate0 = row_dot(cs.first, cs.count, f_start_);
      a_c_[cu] = a;
      ddf_[cu] = 0.5 * T_ * (rate0 + a);
      F_[cu] = cscr_[cu] = 0.0;
      cg_[cu] = cg2_[cu] = cdphi_[cu] = cdphi2_[cu] = 0.0;
      clive_[cu] = 0;
      cs.state.iterations = 0;
      cs.state.warm_start = 0.0;
    }
  }
  if (!joined) return;
  live_lists();
  if (!in_loops) lists_ = live_set_;
}

// ===========================================================================================================
// Per sample: the step's four calls
// ===========================================================================================================

/// Whether the state of some host bank was set directly since the last step (its edit count; a rebuild of the
/// host blocks looks like one too): the strings' boundaries may then disagree with their rows, which the
/// bound does not allow for. Per sample, O(host banks).
template <class T>
bool Cluster<T>::live_hosts_edited() noexcept BDSM_NONBLOCKING {
  bool edited = false;
  for (int h = 0; h < n_hosts_; ++h) {
    HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
    const std::uint32_t edits = banks_[static_cast<std::size_t>(hs.bank)]->edits_;
    edited = edited || edits != hs.edits;
    hs.edits = edits;
  }
  return edited;
}

/// live_motion_ from 0 again, and every idle key's and quiet group's certificate measured from there (each
/// end rounded once: by 2^-53 of itself, against spans of at least kLiveLeastSpan). Per sample, once in a
/// great many; O(keys + groups).
template <class T>
void Cluster<T>::live_restart_sum() noexcept BDSM_NONBLOCKING {
  for (int k = 0; k < n_live_keys_; ++k) {
    LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    if (!key.idle) continue;
    key.motion_end -= live_motion_;
    key.motion_renew -= live_motion_;
  }
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    if (!g.quiet_) continue;
    g.motion_end_ -= live_motion_;
    g.motion_renew_ -= live_motion_;
  }
  live_least_ -= live_motion_;
  live_motion_ = 0.0;
}

/// The live set for the step that starts, after the host updates and the known efforts, before anything
/// reads the parts (the overview's table of events), and which sub-stepped groups are quiet in it. At most
/// one certificate is made (and one for a group): for the next key, round robin, that is ready to leave, else
/// for the next whose certificate is half used up. Then the step's lists: the live set, or everything for an
/// audited step or in `shadow`. Per sample, step() phase 3 and the job path's X0; O(keys + strings under
/// them), a few cache lines beside the hammers'.
template <class T>
template <bool Audit>
void Cluster<T>::live_begin() noexcept BDSM_NONBLOCKING {
  ++live_steps_;
  // 1. What may have happened to the keys' parts since the last step. In another floating-point mode nothing
  //    seen in the last one holds: a hammer that rested may creep, a string's constants may round otherwise.
  //    The sub-stepped groups look at theirs (cluster_quiet.hpp).
  const std::uint64_t fp_mode = rt::fp_control_copy();
  const bool mode_changed = fp_mode != live_fp_mode_;
  if (mode_changed) {
    if (n_quiet_ > 0) quiet_new_mode();
    live_fp_mode_ = fp_mode;
    for (LiveReach& reach : live_reach_) reach.known = false;
  }
  const bool changed_all = live_hosts_edited() || mode_changed;
  const bool all_back = changed_all || live_mode_ == LiveSet::off;
  if (n_groups_ > 0) quiet_look(changed_all || live_mode_ != LiveSet::on);
  bool touched = false;
  for (int r = 0; r < n_runs_; ++r) {
    const RunSlot& rs = runs_[static_cast<std::size_t>(r)];
    if (rs.keyed > 0 && !rs.layout->untouched(rs.first_segment, rs.count)) touched = true;
  }
  const bool efforts = bank_ext_pending_ || string_ext_pending_;
  // 2. Every key: an idle one stays or returns, a live one may be ready to leave. A certificate that two more
  //    steps like the last would use up ends here rather than in the middle of a solve.
  const double soon = live_motion_ + 2.0 * live_last_;
  bool changed = false;
  int ready[2] = {-1, -1};  // the first key ready to leave, from the cursor on and before it
  int due[2] = {-1, -1};    // the first whose certificate is worth renewing
  live_least_ = std::numeric_limits<double>::infinity();
  for (int k = 0; k < n_live_keys_; ++k) {
    LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    const bool edited = key.hammer->edits_ != key.edits;
    const bool parts_changed = all_back || key.wake || edited || (touched && !live_strings_untouched(key)) ||
                               (efforts && live_effort_waits(key));
    const std::size_t side = k >= live_cursor_ ? 0 : 1;
    if (key.idle) {
      if (parts_changed || live_steps_ > key.step_end || !(soon <= key.motion_end)) {
        live_return(key);
        changed = true;
        continue;
      }
      if (key.motion_end < live_least_) live_least_ = key.motion_end;
      if (due[side] < 0 && live_steps_ >= key.retry &&
          (live_motion_ >= key.motion_renew || live_steps_ + kLiveSteps / 2 >= key.step_end))
        due[side] = k;
      continue;
    }
    key.wake = false;
    if (mode_changed) key.still = false;  // seen resting only after a step in this mode
    if (edited) {                         // thrown or caught: likewise after a step from here
      key.edits = key.hammer->edits_;
      key.q = key.hammer->q_[0];
      key.v = key.hammer->v_[0];
      key.f = key.hammer->flow_end_[0];
      key.still = false;
    }
    if (ready[side] < 0 && !parts_changed && live_steps_ >= key.retry && live_ready(key)) ready[side] = k;
  }
  // 3. One certificate, and one for a sub-stepped group. The sum starts again when nobody measures by it, or,
  //    with every end moved along, when it has grown so large that it would lose small motions.
  if (n_idle_keys_ == 0 && n_quiet_ == 0) live_motion_ = 0.0;
  if (live_motion_ > kLiveSumMost) live_restart_sum();
  if (n_groups_ > 0) quiet_renew();
  const int first_ready = ready[0] >= 0 ? ready[0] : ready[1];
  const int chosen = first_ready >= 0 ? first_ready : due[0] >= 0 ? due[0] : due[1];
  if (chosen >= 0) {
    LiveKey& key = live_keys_[static_cast<std::size_t>(chosen)];
    live_cursor_ = chosen + 1 < n_live_keys_ ? chosen + 1 : 0;
    if (!live_certify(key)) {
      key.retry = live_steps_ + kLiveRetry;
    } else {
      if (key.motion_end < live_least_) live_least_ = key.motion_end;
      if (!key.idle) {
        live_leave(key);
        changed = true;
      }
    }
  }
  // 4. The lists. An audited step goes over everything: its sums take a term from every bank and contact.
  if (changed) live_lists();
  if (Audit || live_mode_ == LiveSet::shadow || n_idle_keys_ == 0) {
    lists_ = StepLists{every_.first(static_cast<std::size_t>(n_banks_)),
                       every_.first(static_cast<std::size_t>(n_ports_)),
                       every_.first(static_cast<std::size_t>(n_contacts_))};
  } else {
    lists_ = live_set_;
  }
}

/// After a host elimination (host_free_phase, at every solve of the step): the rows' free changes delta0_ and
/// start speeds against the idle keys' certificates. Keys whose certificate they pass join the solve, every
/// key if a row is faster than kLiveRowSpeed or a motion is not a number; then live_forces_, the most the
/// contacts' forces may press on the rows in this solve before the next key would have to. Per sample,
/// O(host rows + keys); O(rows^2) after M Y_H changed.
template <class T>
void Cluster<T>::live_admit_motion() noexcept BDSM_NONBLOCKING {
  // 1. The rows' greatest speed at the step's start (also for live_end), and their greatest free change. The
  //    plain sum catches what a maximum lets pass: a NaN.
  double speed = 0.0;
  double change = 0.0;
  double sum = 0.0;
  for (int h = 0; h < n_hosts_; ++h) {
    const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
    const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(hs.bank)];
    for (int i = hs.first; i < hs.first + hs.count; ++i) {
      const double f = std::fabs(bank.flow_now(host_port_list_[static_cast<std::size_t>(i)]));
      const double d = std::fabs(delta0_[static_cast<std::size_t>(i)]);
      speed = f > speed ? f : speed;
      change = d > change ? d : change;
      sum += f + d;
    }
  }
  live_speed_ = speed;
  if (n_idle_keys_ == 0) return;
  // 2. The keys that this motion alone would carry past their certificates.
  const bool within = std::isfinite(sum) && speed + change <= kLiveRowSpeed;
  const double motion = live_motion_ + live_step_motion(change, speed);
  if (!within || !(motion <= live_least_)) live_join(motion, !within);
  if (n_idle_keys_ == 0) return;
  // 3. What is left for the forces: a push of 1 N on one row moves no row by more than the largest entry of
  //    M Y_H, and a row's change x adds x (1 + kLiveFlowShare / 2) to the motion.
  if (live_mobility_ < 0.0) {
    live_mobility_ = 0.0;
    for (int a = 0; a < n_hport_; ++a)
      for (int b = 0; b < n_hport_; ++b) {
        const double m = std::fabs(MY_[hh(a, b)]);
        live_mobility_ = m > live_mobility_ ? m : live_mobility_;
      }
  }
  const double by_motion = (live_least_ - motion) / (1.0 + 0.5 * kLiveFlowShare);
  const double by_speed = kLiveRowSpeed - speed - change;
  const double row = by_motion < by_speed ? by_motion : by_speed;
  live_forces_ = live_mobility_ > 0.0 ? row / live_mobility_ : std::numeric_limits<double>::infinity();
}

/// Before the solver judges the forces F (one per contact): what they press on the host rows at most, against
/// live_forces_. Past it every key joins the solve, before the judgement (the overview's "Inside the solve").
/// Then the exact test, where it is asked for. Per sample, inside the contact solve; O(live contacts x
/// terms).
template <class T>
void Cluster<T>::live_admit_forces(std::span<const double> F) noexcept BDSM_NONBLOCKING {
  double push = 0.0;
  for (const int c : live_set_.contacts) {
    const double f = std::fabs(F[static_cast<std::size_t>(c)]);
    if (f == 0.0) continue;
    const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    double reach = 0.0;
    for (int t = 0; t < cs.count; ++t) {
      const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
      const PortSlot& ps = ports_[static_cast<std::size_t>(tm.port)];
      if (ps.kind == 0) {
        if (ps.hidx >= 0) reach += std::fabs(tm.coeff);
      } else {
        const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
        if (ss.hidx >= 0) reach += std::fabs(tm.coeff * ss.w * ss.s->G(ps.port));
      }
    }
    push += reach * f;
  }
  if (!(push <= live_forces_)) live_join_all();
  if (live_check_ != LiveCheck::off) live_check_open(F);
}

/// The exact can-close test beside the bound (set_live_check): for every idle contact, what solve_contacts
/// and joint_residual would compute for it at the forces F. It agrees with the bound if the contact is open
/// at the step's start, with no force and with F, and if its start rate is the last end rate, bit for bit
/// (the tail takes one for the other). A disagreement is counted, and stops a debug build. Not in a release
/// build's step; O(idle contacts x (terms + live contacts)).
template <class T>
void Cluster<T>::live_check_open(std::span<const double> F) noexcept BDSM_NONBLOCKING {
  if (n_idle_keys_ == 0) return;
  for (int k = 0; k < n_live_keys_; ++k) {
    const LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    if (!key.idle) continue;
    for (int i = key.first; i < key.first + key.count; ++i) {
      const int c = live_contacts_[static_cast<std::size_t>(i)].contact;
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      double a = 0.0;
      double rate0 = 0.0;
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
        a = fmadd(tm.coeff, free_flow(tm.port), a);
        rate0 = fmadd(tm.coeff, start_flow(tm.port), rate0);
      }
      const double free_end = cs.d + 0.5 * T_ * (rate0 + a);
      double end = free_end;
      for (const int d : live_set_.contacts) {
        const double Fd = F[static_cast<std::size_t>(d)];
        if (Fd != 0.0) end -= 0.5 * T_ * contact_b_eval(c, d) * Fd;
      }
      const bool open = cs.d <= 0.0 && free_end <= 0.0 && end <= 0.0;
      const bool same_rate = rate0 == cs.state.rate && std::signbit(rate0) == std::signbit(cs.state.rate);
      if (open && same_rate) continue;
      ++live_disagreements_;
#if !defined(BDSM_EMBEDDED)
      if (live_check_ == LiveCheck::trap) __builtin_trap();
#endif
    }
  }
}

/// The idle keys among [k0, k1): each of their contacts' ports' end flows, its rate and its compression
/// advanced, in the arithmetic of the step's own tail (apply_phase's steps 7 and 9): the start rate is the
/// last end rate, the force and its history stay +0. A key one of whose contacts is above its floor returns
/// at the next step's start. In a step whose loops go over everything they have done this, and only the
/// floors are looked at. Per sample, after every boundary has advanced; writes nothing of another key's, so
/// ranges of keys may run anywhere (P4).
template <class T>
void Cluster<T>::live_tails(int k0, int k1) noexcept BDSM_NONBLOCKING {
  const bool in_loops = lists_.contacts.data() == every_.data();
  for (int k = k0; k < k1; ++k) {
    LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    if (!key.idle) continue;
    bool open = true;
    for (int i = key.first; i < key.first + key.count; ++i) {
      const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
      ContactSlot& cs = contacts_[static_cast<std::size_t>(lc.contact)];
      if (!in_loops) {
        // row_dot over f_end_, its terms in their order, each flow made as end_flow makes it.
        double rate1 = 0.0;
        for (int t = lc.first; t < lc.first + lc.count; ++t) {
          const LiveTerm& lt = live_terms_[static_cast<std::size_t>(t)];
          double f = *lt.flow;  // the hammer's: constant, and in f_end_ since the key left
          if (lt.vb != nullptr) {
            f = fmadd(lt.psi, *lt.vb, f);
            f_end_[static_cast<std::size_t>(lt.port)] = f;
          }
          rate1 = fmadd(lt.coeff, f, rate1);
        }
        const double dd = 0.5 * T_ * (cs.state.rate + rate1);
        cs.state.start_compression = cs.d;
        cs.d += dd;
        cs.state.compression = cs.d;
        cs.state.rate = rate1;
      }
      open = open && cs.d <= lc.floor;
    }
    if (!open) key.wake = true;
  }
}

/// The end of a step's contact work: the rows' motion of this step added to live_motion_ (from the changes
/// delta_ the strings were given), the idle keys' tails, and whether each live key's hammer ended the step on
/// the bits it began with, with no effort on it. Per sample, apply_phase's step 9 and the job path's X6;
/// O(host rows + keys + idle contacts x terms).
template <class T>
void Cluster<T>::live_end() noexcept BDSM_NONBLOCKING {
  double change = 0.0;
  for (int a = 0; a < n_hport_; ++a) {
    const double d = std::fabs(delta_[static_cast<std::size_t>(a)]);
    change = d > change ? d : change;
  }
  live_last_ = live_step_motion(change, live_speed_);
  live_motion_ += live_last_;
  if (n_idle_keys_ > 0) live_tails(0, n_live_keys_);
  // The same bits: a rest for as long as the floating-point mode stays (live_begin looks).
  const auto same = [](auto x, auto y) noexcept {
    using U = std::conditional_t<sizeof(x) == 8, std::uint64_t, std::uint32_t>;
    static_assert(sizeof(U) == sizeof(x) && sizeof(x) == sizeof(y));
    return std::bit_cast<U>(x) == std::bit_cast<U>(y);
  };
  for (int k = 0; k < n_live_keys_; ++k) {
    LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    if (key.idle) continue;
    const ModalBank<T>& h = *key.hammer;
    key.still = same(h.q_[0], key.q) && same(h.v_[0], key.v) && same(h.flow_end_[0], key.f) &&
                same(static_cast<double>(h.ext_[0]), 0.0) && same(static_cast<double>(h.eff_[0]), 0.0);
    key.q = h.q_[0];
    key.v = h.v_[0];
    key.f = h.flow_end_[0];
  }
}

// ===========================================================================================================
// A testing aid
// ===========================================================================================================

template <class T>
void Cluster<T>::complete_idle_contacts() noexcept BDSM_NONBLOCKING {
  // The quiet groups' part: their energies, flows and rates, in the floating-point mode of the step that left
  // them (they stay quiet).
  if (n_quiet_ > 0 && rt::fp_control_copy() != live_fp_mode_) quiet_new_mode();
  for (int gi = 0; gi < n_groups_; ++gi) quiet_settle(*groups_[static_cast<std::size_t>(gi)]);
  // The step's terms are all still there: ftilde, delta0_ and the hammers' free flows (free_flow), the start
  // flows, the forces. In the order solve_contacts makes them.
  if (n_idle_keys_ == 0) return;
  for (int k = 0; k < n_live_keys_; ++k) {
    const LiveKey& key = live_keys_[static_cast<std::size_t>(k)];
    if (!key.idle) continue;
    for (int i = key.first; i < key.first + key.count; ++i) {
      const LiveContact& lc = live_contacts_[static_cast<std::size_t>(i)];
      const auto cu = static_cast<std::size_t>(lc.contact);
      ContactSlot& cs = contacts_[cu];
      for (int t = lc.first; t < lc.first + lc.count; ++t) {
        const int p = live_terms_[static_cast<std::size_t>(t)].port;
        phi_[static_cast<std::size_t>(p)] = free_flow(p);
      }
      a_c_[cu] = row_dot(cs.first, cs.count, phi_);
      ddf_[cu] = 0.5 * T_ * (row_dot(cs.first, cs.count, f_start_) + a_c_[cu]);
      double ddf = ddf_[cu];
      for (const int d : live_set_.contacts) {
        const double Fd = F_[static_cast<std::size_t>(d)];
        if (Fd != 0.0) ddf = fmadd(-(0.5 * T_ * contact_b_eval(lc.contact, d)), Fd, ddf);
      }
      cs.state.free_increment = ddf;
      cs.state.half_T_b = 0.5 * T_ * contact_b_eval(lc.contact, lc.contact);
    }
  }
}

}  // namespace bdsm
