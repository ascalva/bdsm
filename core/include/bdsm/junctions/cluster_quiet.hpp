#pragma once
// -- Junctions / Cluster's quiet keys: the short path of a sub-stepped key that nothing touches -------------
// OBJECT:    the definitions of Cluster's quiet path (ADR-0003 4.4, the serial path made smaller exactly),
//            included at the end of cluster.hpp: when a sub-stepped group is quiet and what ends it, the
//            certificate that shows its contacts cannot close, the tables' blocks its passes read, and its
//            host step: the relation, the check after each host solve, the commit.
// INVARIANT: a step with quiet groups gives the bits of a step that takes them all through the idle path
//            (cluster_substep.hpp), signed zeros included, in every state, force, flow, counter and audit
//            (Level 0, ADR-0003 2.1); a quiet group is one the predicate, evaluated on its exact energies,
//            finds unable to close at every host solve; whatever a quiet step leaves behind reads after it as
//            if it had not (a contact's rate: until a part is changed by hand, contact_state()); the
//            per-sample functions never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  test: test_live_set.cpp's random pianos, whose keys are of both kinds, on against off (every
//            recorded quantity bit for bit: strikes of ringing keys, dampers and pedals, retunes, efforts,
//            states and compressions set by hand, audited steps in between); test_quiet_keys.cpp's "quiet
//            keys: what a quiet step leaves behind reads right" (one key beside its double: everything a
//            client reads), "... a call between two steps leaves the last step's numbers", "... the
//            floating-point mode may change between two steps", "... a key is quiet only in the rounding mode
//            of its tables", "... what keeps a key from being quiet" and "... the certificate beside the
//            predicate, on a shaken row" (its own bound, too); T21's lockstep runs, whose reference has the
//            path off (the job path at 1 to 8 participants); debug builds: the exact predicate beside the
//            certificate at every host solve, which stops the program on a disagreement; the mutants M27a and
//            M27b (a certificate that forgets the jumps, a floor not looked at) and M28 (a relation formed
//            ahead stands over a damper's commit); static: BDSM_NONBLOCKING, by -Werror=function-effects in
//            the tests (clang 20+).
// SEE:       ADR-0002 6.6 (the idle path and the predicate); ADR-0003 4.4, 2.1; cluster_substep.hpp (the
//            groups' step, whose idle path this one repeats: the relation, the predicate, the commit);
//            cluster_live.hpp (the hammers' live set: the same sum of the rows' motion, the same constants,
//            the same testing aids); substep_quiet.hpp (the pass over the modes); substep.hpp (the model, the
//            string's record).
//
// A key of the upper half of the piano runs its hammer in sub-steps, but only while the hammer is at the
// strings. The rest of the time, which is nearly always, its strings move by a closed form, the idle path
// (cluster_substep.hpp): per host step their relation R0^(K) for the host, a look whether a contact could
// close, and the map of the modes. At 48 kHz a third to a half of the 88 keys are such keys
// (substep_table.hpp); with every hammer at rest their idle path was two thirds of the whole piano's time
// when there were 48 of them. A quiet key takes the same path with what it need not do left out:
//
//   left out                                  because
//   the look before the host's solve and      the certificate says that no contact can close, whatever the
//     after each one (the predicate)            rows do within its bounds
//   the energy the predicate reads            nobody reads it until the certificate ends
//   the flows of the strings' ports           nobody reads them; ModalBank forms one if asked (flow_end)
//   the contacts' rates                       likewise (contact_state)
//   reading a string's tables twice           its two planes have the same ones, and move in one pass
//
// Kept at every step: the strings' modes, held flows and boundaries, the relation, the damper's efforts, the
// hammer's position, the contacts' compressions and the clocks, each by the idle path's own arithmetic.
//
// The certificate (quiet_certify) is the live set's (cluster_live.hpp's "The certificate"), for a string held
// at a flow. Between two host steps the modes of a group string are held at the flow vhat, the boundary's
// mean over the step. Let y = sqrt(2 E) of its modes in that frame. In a host step y grows by three things at
// most:
//
//   the jump of the held flow   J |vhat - vhat_old|,   J = sqrt(sum_n m_n c_n^2)
//   the damper                  K D |vhat|,            D = 2 sqrt(tau / Y_dd) |psi_d|, whatever its c (the
//                                                      live set's term, once per sub-step)
//   rounding                    counted by kLiveMargin
//
// The held flow is w fbar_h, fbar_h the mean of the row's flows at the step's two ends, so that from one step
// to the next it changes by w (Delta_h + Delta_h,old) / 2; and the first jump after the certificate is
// |v_b - vhat| plus half a change, which is known. So the cluster's one sum live_motion_, which grows by the
// rows' greatest change and by kLiveFlowShare of their greatest speed, bounds every group string's y as it
// bounds every host-rate string's:
//
//   y <= y0 + J |v_b - vhat| + |w| max(J, K D / kLiveFlowShare) (what the sum has grown by).
//
// The predicate (substep_can_close) bounds a contact's rate at a flow u, once per host solve at the solved
// flow and once at the step's begin at the predicted one, 2 vhat - vhat_prev:
//
//   sum_t [ |coeff| W (y + J |u - vhat| + sqrt(T c / 2) |psi_d u|) + coeff psi u ]  + the hammer's flow.
//
// At a solved flow the jump and the damper are those of this step, which the sum counts beforehand. The
// predicted flow repeats the last jump and may be three times as large as a held one; so the certificate adds
// what that comes to for rows no faster than kQuietRowSpeed, which every host solve checks. (The predicate's
// damper term is smaller than K D for any real damper; a commit whose term is larger than the certificate
// allowed for ends it: SubstepString::drag.)
//
// A group is certified while that bound stays below keep / (2 T kLiveMargin), keep half the contact's gap,
// and its compression below -keep. The predicate asks whether d + T (1 + 1e-6) rate reaches 0; at -keep and
// that rate it stands at -0.6 keep. So it would say no each time, and leaving it out changes nothing. That it
// would say no, and not only that no contact closes, is what makes the path exact: a step that runs a group
// which its predicate finds closable has other bits than one that maps it.
//
// Hammers in flight need no rule of their own: a rigid body's flow is constant without force, the certificate
// counts it, and the floor under each contact is found crossed when the flight has used up half the gap. Then
// a new certificate, for half the gap left, takes over, until about a millimeter is left.
//
// What ends it, at a step's start (quiet_look):
//
//   event                                                   seen by
//   a host bank's state set directly                        its edit count (every group)
//   another floating-point mode                             the thread's control register (every group)
//   set_live_set() off or in shadow                         the setting (every group)
//   the group's set_explicit_reference(true)                its flag
//   a string's or a hammer's state set                      their banks' edit counts
//   a string's constants changed by hand                    CBString::prepared's mark, or the edit count
//   a compression set, an effort on a part of the key       the fast cluster's flags
//   an effort given on the host for one of its strings      the host's flag, and the string's row
//   a damper pressed harder than allowed for                SubstepGroup::quiet_wake_, set by its commit
//   a contact above its floor                               the same flag, set by the quiet commit
//   the sum past the certificate's end, or its last step    the numbers
//
// between two steps, a commit that retunes a string (substep_retune ends it there: the tables are new); and,
// within a step, a host solve whose rows would carry a certificate past its end (quiet_admit): the group then
// goes on as any other, from the predicate on. The table's last three ask for a certificate again at once;
// one is made per step, for the first that needs it, else for one that has come to rest, else for one whose
// certificate is half used up.
//
// What is left behind. A quiet commit marks the group (behind_), its banks and its fast cluster, so that
// every reader finds the right number: ModalBank's flows and the contacts' rates are formed when asked, and
// quiet_settle brings the stored ones up to date, with the predicate's energies, summed in the order the idle
// path sums them, before the group takes any other path. What a reader forms, it forms from the parts as they
// then are, in its own thread's floating-point mode. So a contact's rate is that of the string as it is now,
// where the idle path keeps the last step's until the next one, once the string has been changed by hand (its
// state, its boundary's, a weight, a lever psi), or by a commit hook that changes more than a dashpot, or
// moved by sync_boundaries() onto a host that was moved. And in another mode than that step's a number's last
// bits may differ, or a subnormal read as a zero and the other way round; so may the flows that set_weight()
// stores before it changes one. No step reads such a number.
//
// The tables' blocks (quiet_tables). Each string's tables once more, in the order the pass reads them
// (substep_quiet.hpp), after a head with the three rows its efforts take (QuietHead). Two strings of a group
// whose blocks would be equal bit for bit share them and move in one pass while their dampers agree: a
// string's two polarizations. A string takes the quiet pass if it has an interior port, its contacts sit on
// one of them, it hangs on a host row, K is at most kQuietMaxSteps, its modes are passive as stored
// (live_mode_passive), and every number of its tables is zero or of ordinary size (kQuietPlain); a group is
// quiet with all of its strings or not at all, and only if each of its rigid bodies has one port. Ordinary
// sizes, since the pass forms three of the tables' columns from their factors, and the certificate squares
// and divides: none of those products can then lose digits, or be flushed where the tables' was not, and no
// state that a certificate allows for can leave a double's range. The three columns must come out as the
// tables have them: each is formed and compared when the blocks are made, and a group is quiet only in the
// rounding mode they were made in (quiet_rounding_).
//
// Per host step (the numbers are step()'s):
//
//   3  live_begin      quiet_look      who is quiet: the events, one certificate, who is not (awake_)
//      substep_begin   quiet_relation  each quiet string's R0^(K), where no commit has formed it yet
//   7  substep_passes  quiet_admit     after each host solve: the rows' motion against the certificates
//   9  substep_commit  quiet_commit    the modes, the held flows, the hammer, the compressions, the clocks,
//                                        and the coming step's relations
//
// The three calls on the driver cost a few comparisons a group; the relations and commits are the groups' own
// (units of the job path). A commit has at hand everything the coming relation reads, and forms it (ahead_):
// a quiet group is visited once a step, and where all are, the job path opens no phase for their begins
// (group_begins_). An audited step takes the idle commit, whose sums it books, and a group stays quiet
// through it.
//
// Not here: the idle path, the predicate and the runs (cluster_substep.hpp); the sum of the rows' motion and
// its constants (cluster_live.hpp); a piano that sleeps, all of it at once (assemblies/piano.hpp).

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

#include "bdsm/fp.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/junctions/substep_quiet.hpp"
#include "bdsm/rt/denormal.hpp"

namespace bdsm {

// ===========================================================================================================
// Plan time and commits: the tables' blocks
// ===========================================================================================================

/// The heads and blocks of group g's strings from their tables (the overview's "The tables' blocks"), which
/// strings are twins, and whether the group may be quiet (quiet_able_). Whatever certificate it had is void.
/// prepare(), and a retuning commit; O(N K) per string, no allocation (init() carved the memory).
template <class T>
void Cluster<T>::quiet_tables(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  namespace d = substep_detail;
  g.quiet_able_ = false;
  g.quiet_wake_ = true;
  g.quiet_rounding_ = rt::read_fp_control() & rt::kFpRounding;
  for (int k = 0; k < g.n_str_; ++k) {
    g.str_[k].quiet = nullptr;
    g.str_[k].twin = -1;
    g.str_[k].cport = 0;
  }
  if constexpr (std::is_same_v<T, double>) {
    const Cluster<T>& f = *g.fast_;
    const int K = g.K_;
    if (K > d::kQuietMaxSteps) return;
    for (int b = 0; b < f.n_banks_; ++b)
      if (f.banks_[static_cast<std::size_t>(b)]->ports() != 1) return;  // quiet_flow_ has one flow for each
    bool plain = true;  // no number of the tables lies near a double's ends (the overview)
    const auto check = [&plain](double x) noexcept {
      const double size = std::fabs(x);
      plain = plain && (size == 0.0 || (size >= 1.0 / kQuietPlain && size <= kQuietPlain));
      return x;
    };
    // A column the pass forms is the table's, bit for bit: a table made in another rounding mode may not be.
    const auto forms = [&plain](double x, double table) noexcept {
      plain = plain && std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(table);
    };
    // The contacts' rows: whose displacement each term is, in the row's order.
    for (int c = 0; c < g.n_con_; ++c) {
      const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
      if (cs.count > SubstepGroup<T>::kQuietTerms) return;
      int at = 0;  // the row's next string term
      for (int t = 0; t < cs.count; ++t) {
        const Term& tm = f.terms_[static_cast<std::size_t>(cs.first + t)];
        const PortSlot& ps = f.ports_[static_cast<std::size_t>(tm.port)];
        g.quiet_terms_[c][t] = {check(tm.coeff), ps.kind == 0 ? -1 - ps.owner : g.con_[c].str[at++]};
      }
      g.quiet_n_terms_[c] = cs.count;
    }
    std::size_t used = 0;
    for (int k = 0; k < g.n_str_; ++k) {
      SubstepString<T>& st = g.str_[k];
      const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
      // 1. The one port its contacts are on (port 0, whose sum nobody reads, for a string without any).
      int port = -1;
      for (int c = 0; c < g.n_con_; ++c)
        for (int t = 0; t < g.con_[c].n_str; ++t) {
          if (g.con_[c].str[t] != k) continue;
          if (port >= 0 && port != g.con_[c].port[t]) return;
          port = g.con_[c].port[t];
        }
      if (st.ports < 1 || !b.prepared_ || b.n_ != st.modes) return;  // or initialized again since its tables
      st.cport = port < 0 ? 0 : port;
      // 2. Its head and blocks at the end of those made so far, whole blocks, zero past its modes. M: its
      //    efforts, K for each of its dashpot's points.
      const bool dash = st.dport >= 0;
      const int M = dash ? st.efforts(K) : K;
      if (M > d::kQuietMaxSteps) return;
      const auto n = static_cast<std::size_t>(st.modes);
      const std::size_t size = QuietHead::kDoubles + d::quiet_doubles(n, M, dash);
      if (used + size > g.qblock_.size()) return;
      double* const mem = g.qblock_.data() + used;
      for (std::size_t i = 0; i < size; ++i) mem[i] = 0.0;
      for (int m = 0; dash && m < M; ++m) {
        mem[QuietHead::kPij + m] = check(st.pij[m]);
        mem[QuietHead::kKu + m] = check(st.ku[m]);
      }
      for (int r = 0; dash && r < 2 * st.points - 1; ++r)
        for (int m = 0; m + 1 < K; ++m)
          mem[QuietHead::kEll + r * (K - 1) + m] = check(st.ell[r * SubstepString<T>::kMaxSteps + m]);
      const double step_s = 2.0 * static_cast<double>(b.half_T_);  // as the bank's kernels take it
      check(b.half_T_);
      const std::size_t stride = d::quiet_stride(M, dash);
      const auto w = static_cast<std::size_t>(st.cport);
      for (std::size_t i = 0; i < n; ++i) {
        if (!live_mode_passive(check(b.mass_[i]), check(b.stiff_[i]), -b.ncq_[i], -b.ndk_[i], b.y0_[i],
                               step_s))
          return;
        const double mc = b.mass_[i] * st.c[i];  // substep_tables' m c_n, whose products fa and fb are
        forms(mc * check(st.avv[i] - 1.0), st.fa[i]);
        forms(mc * st.avq[i], st.fb[i]);
        if (const std::size_t last = static_cast<std::size_t>(M - 1) * n + i; dash)
          forms(st.uv[last] * b.half_T_, st.uq[last]);
        constexpr auto L = static_cast<std::size_t>(d::kIdleLanes);
        double* const x = mem + QuietHead::kDoubles + i / L * stride + i % L;
        const auto put = [x, &check](int col, double value) noexcept {
          x[static_cast<std::size_t>(col) * L] = check(value);
        };
        put(d::kQuietC, st.c[i]);
        put(d::kQuietAqq, st.aqq[i]);
        put(d::kQuietAqv, st.aqv[i]);
        put(d::kQuietAvq, st.avq[i]);
        put(d::kQuietAvv, st.avv[i]);
        put(d::kQuietMc, mc);
        put(d::kQuietW, b.w_[w][i]);
        for (int m = 0; dash && m < M; ++m) {
          const std::size_t r = static_cast<std::size_t>(m) * n + i;
          put(d::quiet_phq(m), st.phq[r]);
          put(d::quiet_phv(m), st.phv[r]);
          put(d::quiet_uv(M, m), st.uv[r]);
          if (m + 1 < M) put(d::quiet_uq(M, m), st.uq[r]);
        }
      }
      if (!plain) return;
      st.quiet = mem;
      // 3. A string before it with the same tables, bit for bit, that has no twin yet: one set serves both.
      for (int o = 0; o < k; ++o) {
        SubstepString<T>& other = g.str_[o];
        const ModalBank<T>& ob = f.strings_[static_cast<std::size_t>(other.fast)].s->bank_;
        if (other.twin >= 0 || other.modes != st.modes || (other.dport >= 0) != dash ||
            other.points != st.points)
          continue;
        if (ob.half_T_ != b.half_T_ || !ob.q_.same_addressing(b.q_)) continue;
        bool same = true;
        for (std::size_t i = 0; i < size && same; ++i)
          same = std::bit_cast<std::uint64_t>(other.quiet[i]) == std::bit_cast<std::uint64_t>(mem[i]);
        if (!same) continue;
        other.twin = k;
        st.twin = o;
        st.quiet = other.quiet;
        break;
      }
      if (st.twin < 0) used += Arena::bytes_for<double>(size) / sizeof(double);  // else it is the next one's
    }
    g.quiet_able_ = true;
  }
}

// ===========================================================================================================
// Per sample: the certificate
// ===========================================================================================================

/// A certificate for group g from its state at this step's start (the overview's "The certificate"): for each
/// contact the compression it must stay below (floor_), and how far live_motion_ may go. True if every
/// contact has room and the certificate is worth making (the live set's rules: kLiveWorth, kLiveLeastSpan,
/// and no renewal that ends sooner); else nothing changes. A NaN fails every comparison. Per sample, for at
/// most one group; one energy() per string.
template <class T>
bool Cluster<T>::quiet_certify(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  if ((rt::read_fp_control() & rt::kFpRounding) != g.quiet_rounding_) return false;  // no pass of its blocks
  // 1. Per string: y now and after the first jump; how much it may grow per unit of the sum; and the largest
  //    flow a begin may predict, with the jump it repeats, now, at the next step (which reaches back to the
  //    held flow of now) or later.
  double y[SubstepGroup<T>::kMaxStrings];
  double grow[SubstepGroup<T>::kMaxStrings];
  double flow[SubstepGroup<T>::kMaxStrings];
  double drag[SubstepGroup<T>::kMaxStrings];
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    const ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
    if (b.coeffs_ != st.coeffs || !f.strings_[static_cast<std::size_t>(st.fast)].s->prepared())
      return false;  // changed since the tables were made, or without its prepare()
    const StringSlot& ss = strings_[static_cast<std::size_t>(st.outer)];
    if (ss.hidx < 0) return false;  // on no row: nothing of the bound is about its flow
    const double w = std::fabs(ss.w);
    const double jump = std::sqrt(st.mc2);
    drag[k] = st.dterm;  // the predicate's own term, for a damper stiffer than any
    double pull = 0.0;   // K D: a pair's two add as their energies do (cluster_live.hpp's bound)
    for (int p = 0; p < st.points && st.dport >= 0; ++p) {
      if (!(st.ydd_at(p) > 0.0)) continue;
      const double one = 2.0 * g.K_ * std::sqrt(f.T_ / st.ydd_at(p)) * st.psidp[p];
      pull = pull > 0.0 ? std::sqrt(fmadd(pull, pull, one * one)) : one;
    }
    drag[k] = std::fmax(drag[k], pull);
    const double most = w * kQuietRowSpeed;  // of a held flow, and of its change
    const double first = std::fabs(st.slow.v_b - st.vhat);
    const double repeated = std::fmax(std::fmax(most, std::fabs(st.vhat - st.vhat_prev)), first + 0.5 * most);
    flow[k] = std::fmax(std::fmax(3.0 * most, std::fabs(2.0 * st.vhat - st.vhat_prev)),
                        2.0 * most + std::fabs(st.vhat));
    y[k] = std::sqrt(2.0 * b.energy()) + kLiveTiny + jump * (first + repeated) + drag[k] * flow[k];
    grow[k] = w * std::fmax(jump, drag[k] / kLiveFlowShare);
    if (!(y[k] <= kQuietPlain && grow[k] <= kQuietPlain)) return false;  // no state may overflow meanwhile
  }
  // 2. Per contact: the predicate's rate with that y, the hammer's flow in it, against what its gap allows.
  double least = std::numeric_limits<double>::infinity();
  double floor[SubstepGroup<T>::kMaxContacts];
  for (int c = 0; c < g.n_con_; ++c) {
    const ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
    const SubstepContact& sc = g.con_[c];
    const double gap = -cs.d;
    if (!(gap >= kLiveLeastGap && gap <= kLiveMostGap)) return false;
    const double keep = kLiveKeep * gap;
    double rate = 0.0;
    double gain = 0.0;
    for (int t = 0; t < cs.count; ++t) {
      const Term& tm = f.terms_[static_cast<std::size_t>(cs.first + t)];
      const PortSlot& ps = f.ports_[static_cast<std::size_t>(tm.port)];
      if (ps.kind == 0) rate += tm.coeff * f.banks_[static_cast<std::size_t>(ps.owner)]->flow_end(ps.port);
    }
    for (int t = 0; t < sc.n_str; ++t) {
      const int k = sc.str[t];
      rate += sc.w_abs[t] * y[k] + (std::fabs(sc.c_psi[t]) + sc.c_off[t]) * flow[k];
      gain += sc.w_abs[t] * grow[k];
    }
    const double room = keep / (2.0 * kLiveMargin * T_) - rate;
    if (!(room > 0.0) || !std::isfinite(gain)) return false;
    const double span = gain > 0.0 ? room / gain : std::numeric_limits<double>::infinity();
    if (!(span >= kLiveWorth * live_last_) || !(span >= kLiveLeastSpan)) return false;
    if (span < least) least = span;
    floor[c] = -keep;
  }
  // 3. A renewal that would end before the certificate it replaces, which has most of its steps to go.
  if (g.quiet_ && !g.quiet_wake_ && !(live_motion_ + least > g.motion_end_) &&
      live_steps_ + kLiveSteps / 2 < g.step_end_)
    return false;
  // 4. The group's.
  for (int c = 0; c < g.n_con_; ++c) g.floor_[c] = floor[c];
  for (int k = 0; k < g.n_str_; ++k) g.str_[k].drag = drag[k];
  for (int b = 0; b < f.n_banks_; ++b) g.bank_edits_[b] = f.banks_[static_cast<std::size_t>(b)]->edits_;
  g.motion_end_ = live_motion_ + least;
  g.motion_renew_ = live_motion_ + 0.5 * least;
  g.step_end_ = live_steps_ + kLiveSteps;
  g.quiet_wake_ = false;
  return true;
}

// ===========================================================================================================
// Per sample: who is quiet
// ===========================================================================================================

/// Whether nothing was done to group g's parts from outside since its last step: no state set on a string's
/// or a rigid body's bank, no constant of a string (a psi, a boundary mass or stiffness: CBString::settled_),
/// no compression set, no known effort waiting on one of them, and not the explicit reference. Per sample;
/// O(strings + bodies).
template <class T>
bool Cluster<T>::quiet_untouched(const SubstepGroup<T>& g) const noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  if (g.explicit_ || f.contact_set_ || f.bank_ext_pending_ || f.string_ext_pending_) return false;
  bool same = true;
  for (int k = 0; k < g.n_str_; ++k) {
    const SubstepString<T>& st = g.str_[k];
    const CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    same = same && str.bank_.edits_ == st.edits && str.settled_;
  }
  if (g.quiet_)  // the counts of the certificate
    for (int b = 0; b < f.n_banks_; ++b)
      same = same && f.banks_[static_cast<std::size_t>(b)]->edits_ == g.bank_edits_[b];
  if (same && string_ext_pending_)
    for (int k = 0; k < g.n_str_; ++k) {
      const double* const e = &str_ext_[static_cast<std::size_t>(g.str_[k].outer) * kMaxBankPorts];
      for (int t = 0; t < g.str_[k].ports; ++t) same = same && std::bit_cast<std::uint64_t>(e[t]) == 0;
    }
  return same;
}

/// Whether group g may become quiet at this step's start, given a certificate: its last step was idle and
/// left every contact as an idle step would leave it again, but for its compression, its rate and its clock:
/// open, with a force and a force history of +0. Per sample.
template <class T>
bool Cluster<T>::quiet_ready(const SubstepGroup<T>& g) const noexcept BDSM_NONBLOCKING {
  if (!g.quiet_able_ || g.active_ || g.failed_ || g.fallback_) return false;
  const Cluster<T>& f = *g.fast_;
  // By its bits: neither -0 nor a subnormal, which a thread that flushes them reads as zero.
  const auto plus_zero = [](double x) noexcept { return std::bit_cast<std::uint64_t>(x) == 0; };
  for (int c = 0; c < g.n_con_; ++c) {
    const auto cu = static_cast<std::size_t>(c);
    const ContactSlot& cs = f.contacts_[cu];
    if (!(cs.d < 0.0) || cs.state.active || !cs.state.converged || cs.state.iterations != 0) return false;
    if (!plus_zero(cs.F_prev) || !plus_zero(cs.F_prev2) || !plus_zero(cs.state.force) || !plus_zero(f.F_[cu]))
      return false;
    if (!plus_zero(g.con_[c].mean_force) || g.con_[c].on_substeps != 0) return false;
  }
  return true;
}

/// Group g is quiet no longer: what its quiet steps left behind is brought up to date, and it goes on as any
/// other from this step on. The sums that the idle path forms at a step's begin (a string's without a running
/// dashpot) are left to that begin: a commit between two steps may end the spell, and the next step run in
/// another floating-point mode. Per sample, on an event.
template <class T>
void Cluster<T>::quiet_end(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  quiet_settle(g);
  for (int k = 0; g.quiet_ && k < g.n_str_; ++k)
    if (!g.str_[k].engaged) g.str_[k].cached = false;
  g.quiet_ = g.ahead_ = false;
}

/// The thread's floating-point mode is another than at the last step (live_fp_mode_): what the quiet groups'
/// steps left behind is brought up to date in the mode they ran in, as the idle path had it. The sums that
/// the idle path forms at a step's begin (a string's without a running dashpot) are left to that begin, in
/// the new mode. No group stays quiet past this step's look. Per sample, on an event; O(modes of the quiet
/// groups).
template <class T>
void Cluster<T>::quiet_new_mode() noexcept BDSM_NONBLOCKING {
  const std::uint64_t mode = rt::read_fp_control();
  rt::write_fp_control(live_fp_mode_);
  for (int gi = 0; gi < n_groups_; ++gi) quiet_settle(*groups_[static_cast<std::size_t>(gi)]);
  rt::write_fp_control(mode);
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    for (int k = 0; g.quiet_ && k < g.n_str_; ++k)
      if (!g.str_[k].engaged) g.str_[k].cached = false;
  }
}

/// The groups at a step's start (the overview's "What ends it"): each quiet one stays, or needs a certificate
/// again, or is quiet no longer; and which one group gets a certificate at this step (quiet_renew, after the
/// sum of the rows' motion may have started again), here chosen. `all_back`: a host bank was changed
/// directly, or the floating-point mode (or the path is off). Per sample, on the driver; O(groups x their
/// parts).
template <class T>
void Cluster<T>::quiet_look(bool all_back) noexcept BDSM_NONBLOCKING {
  const double soon = live_motion_ + 2.0 * live_last_;
  int must = -1;            // the first quiet group whose certificate ends here
  int ready[2] = {-1, -1};  // the first at rest without one, from the cursor on and before it
  int due[2] = {-1, -1};    // the first whose certificate is half used up
  n_quiet_ = 0;
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    const std::size_t side = gi >= quiet_cursor_ ? 0 : 1;
    const bool touched = all_back || !quiet_untouched(g);
    g.fast_->contact_set_ = false;  // looked at
    if (!g.quiet_) {
      if (ready[side] < 0 && !touched && live_steps_ >= g.retry_ && quiet_ready(g)) ready[side] = gi;
      continue;
    }
    if (touched) {
      quiet_end(g);
      continue;
    }
    if (g.quiet_wake_ || live_steps_ > g.step_end_ || !(soon <= g.motion_end_)) {
      if (must >= 0 || !g.quiet_able_) {  // one certificate a step: this group waits for the next
        quiet_end(g);
        continue;
      }
      must = gi;
    } else if (due[side] < 0 && live_steps_ >= g.retry_ &&
               (live_motion_ >= g.motion_renew_ || live_steps_ + kLiveSteps / 2 >= g.step_end_)) {
      due[side] = gi;
    }
    ++n_quiet_;
  }
  const int at_rest = ready[0] >= 0 ? ready[0] : ready[1];
  const int half_used = due[0] >= 0 ? due[0] : due[1];
  quiet_next_ = must >= 0 ? must : at_rest >= 0 ? at_rest : half_used;
}

/// The one certificate of this step (quiet_look chose the group), then the groups that are not quiet, in
/// group order (awake_), the least of the quiet ones' ends, and how many groups have something to do at their
/// begin (substep_begin_group). Per sample, on the driver.
template <class T>
void Cluster<T>::quiet_renew() noexcept BDSM_NONBLOCKING {
  if (quiet_next_ >= 0) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(quiet_next_)];
    quiet_cursor_ = quiet_next_ + 1 < n_groups_ ? quiet_next_ + 1 : 0;
    const bool certified = quiet_certify(g);
    if (!certified) g.retry_ = live_steps_ + kLiveRetry;
    if (certified && !g.quiet_) {
      g.quiet_ = true;
      quiet_arm(g);
      ++n_quiet_;
    } else if (!certified && g.quiet_ &&
               (g.quiet_wake_ || live_steps_ > g.step_end_ ||
                !(live_motion_ + 2.0 * live_last_ <= g.motion_end_))) {
      quiet_end(g);
      --n_quiet_;
    }
  }
  n_awake_ = group_begins_ = 0;
  quiet_least_ = std::numeric_limits<double>::infinity();
  for (int gi = 0; gi < n_groups_; ++gi) {
    const SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    if (!g.quiet_)
      awake_[static_cast<std::size_t>(n_awake_++)] = gi;
    else if (g.motion_end_ < quiet_least_)
      quiet_least_ = g.motion_end_;
    if (!g.quiet_ || !g.ahead_ || string_ext_pending_) ++group_begins_;
  }
  if (live_check_ != LiveCheck::off) quiet_check(true);
}

/// After a host solve's deltas are known (host_deltas): the quiet groups stay so if the rows' motion of this
/// step leaves their certificates standing. One it does not joins the others (awake_, in group order) with
/// what they had from their begin: the predicate's part that no flow changes. Then the exact predicate beside
/// the certificates, where it is asked for. Per host solve, on the driver; O(host rows), O(groups) on an
/// event.
template <class T>
void Cluster<T>::quiet_admit() noexcept BDSM_NONBLOCKING {
  if (n_quiet_ == 0) return;
  double change = 0.0;
  double sum = live_speed_;
  for (int a = 0; a < n_hport_; ++a) {
    const double d = std::fabs(delta_[static_cast<std::size_t>(a)]);
    change = d > change ? d : change;
    sum += d;  // a NaN, which a maximum lets pass
  }
  const bool within = std::isfinite(sum) && live_speed_ + change <= kQuietRowSpeed;
  const double motion = live_motion_ + live_step_motion(change, live_speed_);
  if (!within || !(motion <= quiet_least_)) {
    n_awake_ = 0;
    quiet_least_ = std::numeric_limits<double>::infinity();
    for (int gi = 0; gi < n_groups_; ++gi) {
      SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
      if (g.quiet_ && within && motion <= g.motion_end_) {
        if (g.motion_end_ < quiet_least_) quiet_least_ = g.motion_end_;
        continue;
      }
      if (g.quiet_) {
        quiet_end(g);
        substep_bound_base(g);
        --n_quiet_;
      }
      awake_[static_cast<std::size_t>(n_awake_++)] = gi;
    }
  }
  if (live_check_ != LiveCheck::off) quiet_check(false);
}

/// The exact predicate beside every certificate (set_live_check), at the latest host solve's flows or, at a
/// step's begin, at the predicted ones: a quiet group it finds able to close is counted, and stops a debug
/// build. O(modes of the quiet groups).
template <class T>
void Cluster<T>::quiet_check(bool predicted) noexcept BDSM_NONBLOCKING {
  double v[SubstepGroup<T>::kMaxStrings];
  for (int gi = 0; gi < n_groups_; ++gi) {
    SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
    if (!g.quiet_) continue;
    quiet_settle(g);
    substep_bound_base(g);
    if (predicted)
      for (int k = 0; k < g.n_str_; ++k) v[k] = fmadd(2.0, g.str_[k].vhat, -g.str_[k].vhat_prev);
    else
      substep_flows(g, v);
    if (!substep_can_close(g, v)) continue;
    ++live_disagreements_;
#if !defined(BDSM_EMBEDDED)
    if (live_check_ == LiveCheck::trap) __builtin_trap();
#endif
  }
}

// ===========================================================================================================
// Per sample: a quiet group's own step
// ===========================================================================================================

/// The K efforts of a quiet string's dashpot (a pair's 2 K) at the held flow v [m/s] into e, and sum_j psi_dj
/// e_j: e_j = -g (2 psi_dj v + s_j + sum_{i<j} ell_(j-1-i) e_i), where s_j is the state's projection (with
/// the jump's part at a commit) and psi_dj the port's lever in sub-step j. In the arithmetic of the idle path
/// (SubstepString::dash_efforts; substep_idle_relation, substep_idle_commit). O(K^2).
template <class T>
template <class Projection>
double Cluster<T>::quiet_efforts(const SubstepString<T>& st, const double* head, int K, double v,
                                 Projection&& projection, double* e) noexcept BDSM_NONBLOCKING {
  double work = 0.0;
  SubstepString<T>::dash_efforts(
      st.dash, K, head + QuietHead::kEll, K - 1, e,
      [&](int m) noexcept BDSM_NONBLOCKING { return fmadd(2.0 * st.psidj[m], v, projection(m)); },
      [&](int m, int, double) noexcept BDSM_NONBLOCKING { work = fmadd(st.psidj[m], e[m], work); });
  return work;
}

/// Where a quiet step finds group g's parts: the pointers it follows and psi at the contacts' port, taken
/// once when the group becomes quiet. A call that moves one of them (a string's or a body's init(), set_psi)
/// ends the group's quiet before its next step reads it (quiet_untouched). Per sample, on an event;
/// O(strings).
template <class T>
void Cluster<T>::quiet_arm(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  Cluster<T>& f = *g.fast_;
  for (int k = 0; k < g.n_str_; ++k) {
    SubstepString<T>& st = g.str_[k];
    CBString<T>& str = *f.strings_[static_cast<std::size_t>(st.fast)].s;
    st.fast_q = str.bank_.q_.data();
    st.fast_v = str.bank_.v_.data();
    st.fast_h = static_cast<double>(str.bank_.half_T_);
    st.fast_bd = str.bd_;
    st.cpsi = str.psi(st.cport);
  }
  for (int b = 0; b < f.n_banks_; ++b) {
    g.body_q_[b] = f.banks_[static_cast<std::size_t>(b)]->q_.data();
    g.body_v_[b] = f.banks_[static_cast<std::size_t>(b)]->v_.data();
  }
}

/// String st's idle relation for the coming host step into its slow record: substep_idle_relation's, from the
/// sums the last pass left (cached). It reads the boundary as the host's apply left it and the committed
/// dashpot. Per sample, for a quiet group; O(K^2).
template <class T>
void Cluster<T>::quiet_string_relation(SubstepString<T>& st, int K) const noexcept BDSM_NONBLOCKING {
  if (!st.engaged) {
    substep_set_r0(st, st.xnext, 0.0, st.vhat);
    return;
  }
  const double* const head = st.quiet;
  double e[substep_detail::kQuietMaxSteps];
  const double work =
      quiet_efforts(st, head, K, st.vhat, [&st](int j) noexcept BDSM_NONBLOCKING { return st.pj[j]; }, e);
  double x = st.xnext;
  for (int m = 0; m < st.efforts(K); ++m) x = fmadd(head[QuietHead::kKu + m], e[m], x);
  substep_set_r0(st, x, work / K, st.vhat);
}

/// The begin of a quiet group's step, where its last commit has not formed the relations ahead (ahead_): the
/// first quiet step of a spell, and after a damper's commit or a synchronization. The sums are the last
/// pass's, or, void since a damper's commit, substep_idle_relation's own. Per sample, on an event; the
/// group's own unit.
template <class T>
void Cluster<T>::quiet_relation(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  bool cached = true;
  for (int k = 0; k < g.n_str_; ++k) cached = cached && g.str_[k].cached;
  if (!cached) {
    substep_idle_relation(g);
    return;
  }
  for (int k = 0; k < g.n_str_; ++k) quiet_string_relation(g.str_[k], g.K_);
}

/// The commit of a quiet group: its strings at the held flows the host's step gave them (each with its twin
/// in one pass), the coming step's relations, its rigid bodies in closed form, its contacts' compressions,
/// its clocks. Everything else an idle commit writes is what the last one wrote (quiet_ready), or is left
/// behind (the overview). (Whether a contact has come above its floor, its caller asks: quiet_floors.) Per
/// sample; the group's own unit; O(N K).
template <class T>
void Cluster<T>::quiet_commit(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  if constexpr (std::is_same_v<T, double>) {
    namespace d = substep_detail;
    Cluster<T>& f = *g.fast_;
    const int K = g.K_;
    if (!g.behind_) quiet_leave_behind(g);
    // 1. The strings: the new held flow and its jump, the dashpot's efforts, the pass, the new sums, and from
    //    them the relation the coming step begins with, while all it reads is at hand.
    double moved[SubstepGroup<T>::kMaxStrings];  // the contact port's displacement change over the step [m]
    for (int k = 0; k < g.n_str_; ++k) {
      SubstepString<T>& first = g.str_[k];
      const bool paired = first.twin >= 0 && g.str_[first.twin].engaged == first.engaged;
      if (paired && first.twin < k) continue;  // moved with it
      const int who[2] = {k, paired ? first.twin : k};
      const int strings = paired ? 2 : 1;
      const bool engaged = first.engaged;
      const double* const head = first.quiet;
      d::QuietRow row;
      row.n = static_cast<std::size_t>(first.modes);
      const int efforts = first.dport >= 0 ? first.efforts(K) : K;
      row.stride = d::quiet_stride(efforts, first.dport >= 0);
      row.blocks = first.quiet + QuietHead::kDoubles;
      row.h = first.fast_h;
      double flow[2];
      double work[2] = {};  // sum_j psi_dj e_j per string
      for (int s = 0; s < strings; ++s) {
        const SubstepString<T>& st = g.str_[who[s]];
        row.q[s] = st.fast_q;
        row.v[s] = st.fast_v;
        flow[s] = 0.5 * (strings_[static_cast<std::size_t>(st.outer)].vb0 + st.slow.v_b);
        const double dv = flow[s] - st.vhat;
        row.dv[s] = dv;
        if (engaged)
          work[s] = quiet_efforts(
              st, head, K, flow[s],
              [&](int j) noexcept BDSM_NONBLOCKING { return fmadd(dv, head[QuietHead::kPij + j], st.pj[j]); },
              row.e[s]);
      }
      d::QuietSums sums[2];
      const ModalBank<T>& bank = f.strings_[static_cast<std::size_t>(first.fast)].s->bank_;
      if (bank.contiguous_) [[likely]]
        d::quiet_idle_k(strings, engaged ? efforts : 0, row, sums);
      else
        d::quiet_idle_k(strings, engaged ? efforts : 0, row, sums, bank.q_.offsets());
      for (int s = 0; s < strings; ++s) {
        SubstepString<T>& st = g.str_[who[s]];
        moved[who[s]] = fmadd(st.cpsi, T_ * flow[s], sums[s].dy);
        st.xnext = sums[s].x;
        st.cached = true;
        st.lanes = engaged;
        if (engaged) {
          st.eacc = work[s];
          for (int m = 0; m < efforts; ++m) st.pj[m] = sums[s].p[m];
        }
        st.vhat_prev = st.vhat;
        st.vhat = flow[s];
        CBBoundary& fb = *st.fast_bd;  // the fast string's own record, held at vhat
        fb.u_b = 0.0;
        fb.v_b = fb.v_b_now = flow[s];
        st.r0_was = st.slow.R0;
        quiet_string_relation(st, K);
      }
    }
    g.ahead_ = true;
    // 2. The rigid bodies' free sub-steps: q moves by T v.
    double body[SubstepGroup<T>::kMaxBanks] = {};  // how far each goes: its flow is constant [m]
    for (int b = 0; b < f.n_banks_; ++b) {
      g.body_q_[b][0] = fmadd(T_, g.body_v_[b][0], g.body_q_[b][0]);
      body[b] = T_ * f.quiet_flow_[b];
    }
    // 3. The contacts' compressions, their terms in the row's order.
    for (int c = 0; c < g.n_con_; ++c) {
      double dd = 0.0;
      for (int t = 0; t < g.quiet_n_terms_[c]; ++t) {
        const auto& term = g.quiet_terms_[c][t];
        dd = fmadd(term.coeff, term.from >= 0 ? moved[term.from] : body[-1 - term.from], dd);
      }
      ContactSlot& cs = f.contacts_[static_cast<std::size_t>(c)];
      cs.d += dd;
      cs.state.compression = cs.d;
    }
    f.rates_behind_ = true;
    // 4. The fast cluster's clock, as K steps of its own would move it.
    f.sample_time_ += K;
    f.tick_ = (f.tick_ + K) % kControlPeriod;
  }
}

/// Whether a contact of quiet group g has come above its floor: the next step then looks for a certificate
/// for the gap that is left. After every commit of a quiet group. O(contacts).
template <class T>
void Cluster<T>::quiet_floors(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  const Cluster<T>& f = *g.fast_;
  for (int c = 0; c < g.n_con_; ++c)
    if (!(f.contacts_[static_cast<std::size_t>(c)].d <= g.floor_[c])) g.quiet_wake_ = true;
}

// ===========================================================================================================
// What quiet steps leave behind
// ===========================================================================================================

/// The first quiet commit after a settling: the strings' stored flows are of an earlier step from here on
/// (their banks form one when asked), and a layout's marks of them are void, as after any step of a bank.
template <class T>
void Cluster<T>::quiet_leave_behind(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  g.behind_ = true;
  for (int k = 0; k < g.n_str_; ++k) {
    ModalBank<T>& b = g.fast_->strings_[static_cast<std::size_t>(g.str_[k].fast)].s->bank_;
    b.flows_behind_ = true;
    b.touch();
  }
  Cluster<T>& f = *g.fast_;
  for (int bi = 0; bi < f.n_banks_; ++bi) {
    ModalBank<T>& bank = *f.banks_[static_cast<std::size_t>(bi)];
    bank.touch();
    f.quiet_flow_[bi] = bank.flow_end(0);  // for the contacts' rates (end_rate): a body thrown later moves it
  }
}

/// What group g's quiet steps left behind, brought up to date: the predicate's energies, summed as the last
/// idle commit would have (SubstepString::lanes), the strings' stored flows and the contacts' rates. The
/// group may stay quiet: its next commit leaves them behind again. Per sample, on an event; O(N P).
template <class T>
void Cluster<T>::quiet_settle(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
  if constexpr (std::is_same_v<T, double>) {
    if (!g.behind_) return;
    g.behind_ = false;
    Cluster<T>& f = *g.fast_;
    f.store_rates();
    for (int k = 0; k < g.n_str_; ++k) {
      SubstepString<T>& st = g.str_[k];
      ModalBank<T>& b = f.strings_[static_cast<std::size_t>(st.fast)].s->bank_;
      if (b.n_ != st.modes) continue;  // initialized again since: no state of its tables' modes is left
      const auto n = static_cast<std::size_t>(st.modes);
      const double e2 = b.contiguous_
                            ? substep_detail::quiet_energy2(st.lanes, n, b.q_.data(), b.v_.data(),
                                                            b.mass_.data(), b.stiff_.data())
                            : substep_detail::quiet_energy2(st.lanes, n, b.q_.data(), b.v_.data(),
                                                            b.mass_.data(), b.stiff_.data(), b.q_.offsets());
      st.e_rel = 0.5 * e2;
      if (b.flows_behind_) b.recompute_flows();  // else stored already, by a call that changed the string
    }
  }
}

/// On a fast cluster behind a quiet step: every contact's rate, as contact_state() would form it. Per sample,
/// on an event; O(contacts x strings' modes).
template <class T>
void Cluster<T>::store_rates() noexcept BDSM_NONBLOCKING {
  for (int c = 0; c < n_contacts_; ++c)
    if (end_rate_at_hand(c)) contacts_[static_cast<std::size_t>(c)].state.rate = end_rate(c);
  rates_behind_ = false;
}

/// A fast cluster at its own step, or at its next host's prepare(), after its last host gave it back behind a
/// quiet step (init(), which touches no part: release_groups): its contacts' rates and its strings' flows
/// from the parts as they are. Not per sample.
template <class T>
void Cluster<T>::settle_released() noexcept BDSM_NONBLOCKING {
  store_rates();
  for (int s = 0; s < n_strings_; ++s) {
    ModalBank<T>& b = strings_[static_cast<std::size_t>(s)].s->bank_;
    if (b.flows_behind_) b.recompute_flows();
  }
}

}  // namespace bdsm
