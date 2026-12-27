#pragma once
// -- Junctions / Cluster: banks, strings, junctions and contacts, solved together each sample ---------------
// OBJECT:    one coupled system of an instrument, advanced one sample at a time: modal banks
//            (ModalBank), Craig-Bampton strings (CBString) hung on ports of host banks, linear
//            junctions (rigid joins, spring-dampers) and Hunt-Crossley contacts between solver ports,
//            and sub-stepped groups (a key run at K times the rate) on host rows. Each step solves every
//            junction force and contact force from the flows of that same step, then moves every part.
// INVARIANT: no unit delay inside a cluster: the efforts a step applies are solved from that step's
//            free flows and admittances; after every step an attached string's boundary velocity is
//            its host port's end flow times its weight, v_b = w f_h, exactly (an assignment); the
//            stored energy balances every step, E+ - E = ext_work - dissipated + parametric_work, to
//            rounding and the contact solve's residual (T3, the per-step balance test: within 1e-9 of
//            the step's scale in double), with constraint_work at rounding level; on a converged step
//            every contact's actual work F dd - (V(d+) - V(d)) is non-negative up to the solve's
//            tolerance and rounding; a failed solve takes a fallback chosen by its predicted work (one
//            live contact: its scalar solve's passive force; several: a candidate whose every contact
//            does at least -1e-12 of the step's scale, or, if none passes, the one whose worst contact
//            does the least negative work, counted by contact_unverified()), and its actual work per
//            contact stays above -1e-9 of the step's scale over the stability fuzz's scenes (T4), not
//            everywhere (ADR-0001 5.4 records extreme scenes below it, and what escapes the check); the
//            host blocks M Y_H are symmetric to the bit; step() never allocates, locks or calls the
//            system (BDSM_NONBLOCKING); a step that leaves the hammers at rest out of its loops (the live
//            set) gives the bits of one over every part; a job (run_job) of n samples gives the bits of n
//            steps at every participant count, and a cluster bound to an executor steps no part twice.
// ENFORCED:  structural (the efforts a step solves are the ones its apply hands the parts; the boundary
//            is assigned w f_h after every apply; the host blocks' entries are computed in symmetric
//            pairs); test: test_cluster.cpp's "rigid junction makes two oscillators one", "spring
//            junction between two masses oscillates at the warped frequency", "T2 lossless network
//            conserves energy over 10 s", "damper junction dissipates exactly what the audit reports",
//            "sync_boundaries puts string boundaries on a host moved directly", "T3 balance holds
//            through sleep and wake in a cluster" and "the host elimination adds each row's terms in
//            the documented order and rounding"; test_contact.cpp's "T3 energy balance with contacts on
//            the M2 key" and "review fuzz scenes: every multi-contact fallback stays passive
//            (contact-freeze D1, D3)"; test_host_updates.cpp's "host updates agree with a full rebuild
//            after long random sequences" (M Y_H symmetric to the bit) and "T3 holds across host
//            updates; a damper or a lift does no parametric work"; test_substep.cpp's "Sub-stepping:
//            the T3 matrix"; test_realtime.cpp's "T5 no allocation in bank, string and cluster
//            processing"; test_live_set.cpp's "live set: random scenes, on against off, double" and "live
//            set: the T21 library, on against off, double"; test_cluster_plan.cpp's "a job gives the serial
//            step's bits at every participant count and audit pattern" and "a bound cluster refuses a
//            topology that uses a part twice; the serial step keeps accepting it"; test_cluster_job.cpp's
//            "the job path gives the serial step's bits on PlanScene, serial executors", "the job path gives
//            the serial step's bits with sub-stepped keys, serial executors" and "the job path gives the
//            serial step's bits with the test pool's threads"; test_wide_board.cpp's "wide board: 234
//            places, 468 strings, and an energy balance that closes" and "wide board: every bank meets its
//            own efforts only" (a bank with more ports than ModalBank::kMaxPorts); property:
//            test_fuzz.cpp's "T4 stability fuzz, double with per-step balance and contact passivity";
//            static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it
//            (clang 20+); and at run time CI's rtsan job (RealtimeSanitizer).
// SEE:       ADR-0001 1, 3-8 (the port contract, the string's hybrid relation and its elimination,
//            junctions, contacts, the schedule, audits, sleep); ADR-0002 3.6, 3.7 (parametric work,
//            host updates), 4.5 (the host blocks), 6 (sub-stepping); ADR-0003 4.4 (the live set), 7.3 (the
//            reference a threaded step must match); modal_bank.hpp (the port contract); cb_string.hpp (the
//            hybrid relation, the dashpot); contact.hpp (the law, the scalar solve); host_update.hpp (the
//            update kernels); substep.hpp and cluster_substep.hpp (sub-stepped groups); cluster_live.hpp (the
//            live set); string_layout.hpp (string runs); la/dense.hpp (the factorizations).
//
// A cluster is one coupled system of an instrument: the parts that push on each other so directly
// that their forces must be found within the sample. A piano key's hammer, the strings it strikes
// and the bridge they stand on form one. Its parts, which it points to and does not own:
//
//   banks      ModalBank (modal_bank.hpp): a body as damped modes with ports: a board, a plate, a
//              hammer (one rigid-body mode). A bank that strings stand on is a host.
//   strings    CBString (cb_string.hpp): a Craig-Bampton string, its fixed-end modes plus one
//              constraint mode at its bridge end, hung on a host port with a weight w (add_string).
//   solver     the ports a junction or a contact acts on: a bank port (bank_port) or a string's
//   ports      interior port (string_port), such as a hammer's port or a damper felt's.
//   junctions  linear laws on a weighted sum of solver-port flows: rigid joins and spring-dampers.
//   contacts   Hunt-Crossley laws (contact.hpp) on such a sum: a felt hammer on a string, a wall.
//   groups     sub-stepped groups (add_substep_group): a key whose contact the host rate resolves
//              poorly, run at K times the rate in a fast cluster of its own, seen here on host rows.
//
// StringKey, BridgeKey and KeyChord build theirs (assemblies/; TwoAxisBridge attaches a key's strings
// to the board bank of a cluster it is given), and DamperDriver drives the dampers through the host
// update service (dampers.hpp).
//
// No unit delay. Every part's end-of-step port flows are affine in the efforts it receives during
// the step (the port contract: f+ = flow_free + Y0 e, modal_bank.hpp). So every coupling law can be
// written in the efforts alone, and the cluster solves them all together within the sample: a
// linear solve for the junctions, Newton for the contacts, nested. Every bank is passive and every
// law dissipates a non-negative energy, so the coupled system is passive and cannot go unstable
// (ADR-0001 1). That argument needs every law met at the step's own flows, which a law lagged by one
// sample is not (DESIGN.md's rule: no unit delays inside a cluster; of the winds' loops it adds that a
// unit delay shifts the pitch and the oscillation threshold).
//
// The model (ADR-0001 1, 3-5). At a point port an effort e is a force [N] and a flow f a velocity
// [m/s]; e f is the power into a part [W]. A step is T = 1/fs [s]; a "+" marks its end, no mark its
// start, and a bar the step mean (fbar = (f + f+) / 2). Over one step:
//
//   bank        f+ = flow_free + Y0 e                            per bank port (modal_bank.hpp)
//   string      Rbar = Z delta + R0 + sum_i G_i e_i              at the bridge end (cb_string.hpp)
//               f_i+ = ftilde_i + sum_j Y_ij e_j - G_i delta     at interior port i
//   attachment  v_b = w f_h,  delta = w Delta_h,  and the host port takes the effort -w Rbar
//   junction    f_rel = C_j f;  rigid: f_rel+ = 0;  spring-damper: lambda = k x + g (f_rel + f_rel+)
//   contact     F = Phi(d, d+),  d+ = d + (T/2) (rate + rate+),  rate = C_c f
//
//   Y0, Y_ij    a bank's and a string's one-step admittance [m/(N s)]: symmetric, PSD
//   delta       the string's boundary velocity change over the step, v_b+ - v_b [m/s]
//   Rbar        the step-mean force the host exerts on the string's end [N]; the string pushes back
//   Z, R0       the string's boundary impedance [kg/s], > 0, and its free reaction [N]: the reaction
//               with no solved effort and delta = 0 (the known efforts folded in)
//   G_i         the part of an interior effort that reaches the boundary within the step [1]
//   ftilde_i    the end flow at interior port i with no solved effort and delta = 0 [m/s]
//   w, h        the attachment weight [1] and the host port; Delta_h = f_h+ - f_h [m/s]. StringKey hangs
//               both polarizations on one board port, the horizontal with w = sqrt(0.1) by default
//               (ADR-0001 5.2); the two-axis bridge gives each its own port, w = 1 (ADR-0002 4.3)
//   C_j, C_c    a junction's or a contact's constraint row: coefficients on solver-port flows (Term)
//   lambda      a junction's force [N]; its port efforts are e = -C_j^T lambda
//   k, c, x     a spring-damper's stiffness [N/m], damping [kg/s] and extension [m], x+ = x + T fbar_rel;
//               g = k T / 4 + c / 2 [kg/s]
//   F, d, Phi   a contact's force [N], compression [m] and discrete-gradient law (contact.hpp); its
//               port efforts are e = -C_c^T F
//
// The effort solve, step by step in the code's names (ADR-0001 3.4, 3.5, 4, 5.4).
//
// 1. Free terms (free_phase). Every bank's free pass, its known efforts (bank_ext_) folded in, and
//    every string's, with its hybrid terms R0 and ftilde. Each host row sums its strings' free
//    reactions, R0H_ = sum_s w_s R0_s, and f_start_ holds every solver port's start-of-step flow.
//
// 2. The host elimination (host_free_phase; ADR-0001 3.4). A host bank's rows are its ports that
//    carry strings or solver ports. On them Y_H (YH_) is the host's Y0 and Z_H (ZH_, diagonal) =
//    sum_s w_s^2 Z_s [kg/s]. Since every string on a row moves with it, the host flow equation
//
//      (I + Y_H Z_H) Delta = rhs_h_ + Y_H (ge - R0H_),    rhs_h_ = flow_free - flow_now
//
//    is linear in Delta, ge being the solver efforts that reach each row (step 7). With
//    M = (I + Y_H Z_H)^-1 [1], prepare() stores MY_ = M Y_H [m/(N s)], never M itself:
//    M = I - MY Z_H. With no solver effort the rows move by
//
//      delta0_ = M rhs_h_ - MY R0H_ = rhs_h_ - MY (Z_H rhs_h_ + R0H_),
//
//    and the free solver-port flows phi_ follow: flow_now + delta0_ at a bank port on a host row,
//    flow_free at another bank port, ftilde - G w delta0_ (of its row) at a string's port.
//
// 3. The effective admittance (Yc; ADR-0001 3.5). After the elimination the solver ports' end flows
//    are affine in their efforts e_S_: f_S+ = phi + Yc e_S. Yc(p, q) is MY between two host-row bank
//    ports (0 across two hosts), the bank's Y0 between two ports of one bank that hosts no string,
//    Y_ij + G_i w MY w' G'_j between string ports (Y_ij within one string only, the MY term only
//    when both are attached), -G w MY between an attached string's port and a host-row bank port,
//    and 0 otherwise.
//
// 4. Linear junctions (solve_phase; ADR-0001 4). A junction is C_j f+ - S_jj lambda_j = r_j, with
//    S_jj = 1/g and r_j = -(k x / g + frel_j) for a spring-damper (frel_ = C_j f_start_) and
//    S_jj = r_j = 0 for a rigid join. With f+ = phi + Yc e and e = -C^T lambda,
//
//      A lambda0 = C_L phi - r,    A = C_L Yc C_L^T + S
//
//    (A_, symmetric positive definite, its Cholesky factor built by prepare(); rhs_j_ -> lambda_).
//    lambda0 is the junctions' force with every contact force zero.
//
// 5. Contacts (solve_contacts; ADR-0001 5.4). With the junctions eliminated too, lambda =
//    lambda0 - K F, and the contacts' end compression rates are affine in their forces F_:
//
//      rate+ = C_C f+ = a - B F,    a_c_ = C_C phi - W lambda0,    W_ = C_C Yc C_L^T,
//      K_ = A^-1 C_L Yc C_C^T [1],    Bc_ = B = C_C Yc C_C^T - W K   (a Schur complement: PSD)
//
//    and with the trapezoidal compression d+ - d = ddf_ - (T/2) B F, ddf_ = (T/2) (rate0 + a),
//    rate0 = C_C f_start_. Each contact obeys F_c = Phi_c(d_c, d_c + ddf_c - (T/2) (B F)_c). One
//    contact: a safeguarded scalar Newton (solve_contact). Several: scalar solves for the contacts
//    whose warm start is poor, then a joint Newton on the live ones, judged on the joint residual
//    G_c = F_c - Phi_c with every contact's final force, and a fallback checked on its predicted work
//    if it fails. Where every string keeps the touches of its hammer (ADR-0016; CBString::keeps), as on the
//    piano, B has nothing but zeros between the contacts of two hammers: a string's port reaches the host
//    only through its G, and G is zero there. Then each hammer's contacts are solved by themselves, a system
//    of three at most, one hammer after the other (find_solos, solve_coupled_contacts).
//
// 6. Efforts. lambda_ = lambda0 - K F, and e_S_ = -C_L^T lambda - C_C^T F at the solver ports.
//
// 7. Host deltas (host_deltas). The solver efforts load the host rows, ge_ = e_S at a host-row bank
//    port and -w G e_S at an attached string's port, and delta_ = delta0_ + MY ge_. A string's delta
//    is w delta_ (of its row) and its reaction Rbar = Z delta + R0 + sum_i G_i e_i loads its host
//    port with -w Rbar (string_reaction_step). Given its solver efforts and those reactions, the
//    host bank ends the step at flow_now + delta_, to rounding (the audit's prediction_error).
//
// One step, phase by phase (step(); ADR-0001 6). The phases' numbers are step()'s own comments.
//
//   phase function             reads                          writes
//   1     apply_host_updates   the staged strings             Z_H, M Y_H, A, W, K, B; parametric work
//   2     (the clock)          sample_time_                   sample_time_ + 1
//   3     live_begin,          what changed since last step   the loops' lists (the live set)
//         substep_begin        held flows, fast states        the slow records' R0^(K)
//   4     free_phase           states, bank_ext_, str_ext_    free flows, R0, ftilde, R0H_, f_start_
//   5     host_free_phase      rhs_h_, R0H_, MY_, ZH_         delta0_, phi_
//   6     solve_phase          phi_, f_start_, A_, W_, K_, B  lambda_, F_, e_S_
//   7     substep_passes       the solved host flows          runs; phases 5 and 6 again
//   8     apply_phase          e_S_, delta_                   states, f_end_, x, d, audit_
//   9     substep_commit       the boundaries' mean flows     fast states, audit_, quiet groups' R0^(K)
//   10    control_tick         the banks' energies            sleep, the discards into audit_
//
// Phase 1 runs at a control tick with strings staged; an unprepared cluster stops after phase 2;
// substep_begin and phases 7 and 9 run only with sub-stepped groups, and phase 10 after every 32nd prepared
// step.
// The parts' own docs (modal_bank.hpp, cb_string.hpp) number ADR-0001 6's four phases instead (1 the
// known efforts, given before step(); 2 the free pass; 3 the solve; 4 the apply): step()'s phases 4,
// 5-6 and 8 are their 2, 3 and 4. cluster_substep.hpp numbers its functions as step() does.
//
// Strings on hosts (ADR-0001 3.4). A string keeps v_b = w f_h at all times. prepare() and
// sync_boundaries() put each boundary on its host (v_b = w f_h, u_b = w x_h, x_h the port's
// displacement), and every step moves it to its host's actual end flow, w flow_end, rather than to
// v_b + delta, so that the string's copy of the boundary state cannot drift from the host by
// rounding. After setting a host's state directly (ModalBank::set_state, clear) call
// sync_boundaries(), or the next step snaps each boundary onto the host's motion with energy that
// no audit reports. Across the attachment the host gains -T w Rbar fbar_h and the string
// T Rbar vbar_b = T Rbar w fbar_h: they cancel, so the attachment is lossless by construction. An
// unattached string (host_bank -1) keeps a fixed boundary at rest, or on a group's fast cluster the
// held flow its group gives it.
//
// The host blocks (build_hosts; ADR-0002 4.5). Each host's rows are ordered [rows that carry strings,
// Z_H > 0 | rows with Z_H = 0 (junction ports, strings of weight 0)], each part in bank-port order.
// Then I + Y_H Z_H is block lower triangular, and only the loaded block s needs a factor:
// S = I + Z_s^1/2 Y_ss Z_s^1/2 = L L^T. S >= I, so every pivot is >= 1, and a pivot below 1 (past
// rounding) means Y_H is not positive semidefinite: prepare() refuses it. On a two-axis bridge whose
// board numbers its ports [v_0 .. v_15 | h_0 .. h_15] the loaded part is [v | h]: its leading factor
// is the vertical system's own, and with zero rocking weights the system splits exactly.
//
// String runs (string_layout.hpp). prepare() groups consecutive strings (in cluster order) that sit
// on consecutive segments of one StringLayout with one port count into runs, and the free and apply
// phases advance a run with one segmented pass (free_run, apply_run) instead of one bank call per
// string. That is bit-identical to the per-bank path, which every other string takes, up to the
// sign of a zero sum (string_layout.hpp, "Zero signs"). set_string_runs(false) forms none.
//
// Dampers (cb_string.hpp's dashpot; ADR-0002 Q3, the physical dampers; step A3). A string's damper
// is a dashpot on one interior port, eliminated inside its hybrid relation (its Z', G' and Y'). The
// step runs its terms (the free terms, the effort, the dissipation) as one view says,
// StringSlot::dash_port: the dashpot's port as of the string's last prepare() or commit, so that a
// change of c made outside the commit hook cannot run one term without the others. A damper changes
// in the commit hook of stage_string_update. A dashpot's port is no solver port: prepare() refuses
// one there.
//
// Sub-stepped groups (ADR-0002 6; ADR-0001 1, "Sub-stepped components"; the top-octave keys, step
// A6). A key whose contact the host rate under-resolves runs its hammer, its strings' modes and its
// contacts in a fast cluster of its own at K fs, while each string's boundary stays at the host
// rate on this cluster's host row, through a host-rate record (SubstepString::slow) that the host
// sees as Rbar = Z^(K) delta + R0^(K). The step adds three phases (the table above): substep_begin
// loads each group's relation, idle or from a run at the predicted flow; substep_passes runs a group
// again from the solved flow until it is accepted, solving the host again after each round of runs
// (at most P_max = 4 host solves, and one more for each group first found able to close at the last
// of them or later); substep_commit maps an idle group's modes, or superposes a running group's state
// onto the solved flow. From this cluster's prepare() until its init() (or a prepare() that fails because
// the fast cluster's own refuses) a group and its fast cluster are this cluster's (SubstepGroup::holder_,
// owner_), and their configuration calls refuse.
// cluster_substep.hpp defines those functions; substep.hpp holds the data and the slow equation. A group that
// nothing touches, whose contacts provably cannot close, is quiet: it takes a shorter path through the same
// phases, with the same bits (cluster_quiet.hpp).
//
// The live set (ADR-0003 4.4, its step P2; cluster_live.hpp). Most of a piano's hammers rest most of the
// time, and a step over all of them spends more on the 80 that rest than on the eight that play. So the
// step's loops over banks, solver ports and contacts go over lists (StepLists): everything, or the live
// set, from which a hammer at rest is missing, with its contacts and their ports, for as long as a bound
// shows that none of the contacts can close. Its bank then ends each step where it began, its forces are +0,
// and its contacts' compressions stay exact through a short tail (live_tails), because the strings under
// them go on moving. The bits are those of loops over everything, signed zeros included. A hammer leaves the
// set and comes back by itself, at a step's start or in the middle of a solve; set_live_set(off) keeps every
// one in it. The one thing a caller can see is a contact's telemetry: free_increment and half_T_b belong to
// a problem that is not posed while the contact is outside the set. (A caller that steps the cluster's parts
// itself sees more: cluster_live.hpp's "Whose parts".)
//
// Sleep (ADR-0001 8). A sleeping bank is exactly a bank at rest: zero flows, Y0 kept, so nothing the
// cluster built changes. That holds only if nothing else in the cluster stores a term that depends
// on the bank's state, so a bank may sleep only if it hosts no string and has no rigid-junction
// port, and a string's bank never sleeps. prepare() refuses (invalid_argument) a bank outside that
// rule with sleep enabled, and locks sleep on every bank outside it. A bank that falls asleep zeroes
// its state and reports its whole energy, which the step books as dissipation, so the audit stays
// exact.
//
// Host updates (ADR-0002 3.7; the host update service, step A2). A string's port impedance Z_s
// changes at control rate (a damper, the note-on lift of ADR-0002 8.3, tension once milestone M4's
// control layer moves it): set_string_impedance and stage_string_update stage a change; the next
// control tick applies it (the start of the first step whose sample_time() is a multiple of
// kControlPeriod), or apply_host_updates at once (the note-on lift, at the note-on sample). An update
// recomputes each touched row's Z_H from its member list in string order and updates M Y_H per changed
// row (host_update.hpp: Sherman-Morrison, Woodbury or a refactor, by a deterministic cost model). Then,
// once per update, it refreshes the solver blocks of every host block with a committed string, whether
// or not a Z_H changed: a committed string's G and interior Y0 enter Yc (a moved strike point changes
// them alone). A junction on an affected port refactors A and rebuilds W and K. Of the contacts' Schur
// entries, the affected contacts' diagonals and the active ones' rows are refreshed; any other entry
// is evaluated on demand until its contact can close, when its row is stored (contact_b). The
// effective admittance itself is never stored (Yc evaluates an entry from M Y_H on demand: ADR-0001
// 3.5), so nothing O(ports^2) runs.
//
// Two clocks. sample_time() counts every step() call, from init() or set_sample_time(), and host
// updates land where it is a multiple of kControlPeriod, so a cluster aligned with an engine's
// absolute count updates on the engine's control ticks whatever the block size. The sleep decisions
// count the prepared steps since init() instead (tick_), which set_sample_time() does not move: after
// the apply of every kControlPeriod-th (32nd) of them.
//
// Known efforts. external_bank_effort and external_string_effort add a known effort (an injection, a
// test impulse) for the next step. The free phase folds it into the free pass, so that the solve's
// unknowns are the junction and contact efforts alone; the audit books its work in ext_work, a
// string's with its constraint mode's share T sum_i e_i psi_i vbar_b; the apply phase clears it.
//
// Energy and the audit (ADR-0001 7; T3, the per-step balance test). energy() is the stored energy of
// every part: banks, strings with their boundary terms, the groups this cluster holds, springs and
// contacts' potentials. step<true>() fills last_audit() (ClusterAudit), and per step
//
//   E+ - E = ext_work - dissipated + parametric_work
//
// holds to rounding and the contact solve's residual. T3 asks for 1e-9 of the step's scale in double,
// the scale being max(E, E+, |ext_work| + dissipated, this step's and the last step's gross_work):
// gross_work is the scale rounding acts on (a solve's rounding follows the efforts and flows it
// handles, not the stored energy). Rigid junctions do constraint_work, kept out of the balance: the
// work of projecting away the last step's rounding residual, which must stay at rounding level. A
// contact's dissipation is booked by its law at the actual motion, (Phi - F_el) (d+ - d), which is
// the actual F (d+ - d) - (V(d+) - V(d)) only where the law is met, so the balance also tests the
// solve; the actual one is reported apart, the passivity measure, valid converged or not.
//
// Memory and threads. init() carves every array the cluster uses from one arena (rt/arena.hpp),
// sized by its Capacity, the job path's memory included (below): required_bytes() is the exact size,
// and capacity_fits() says whether a capacity can be counted at all. The cluster owns no part: its
// banks, strings, groups and their fast clusters must outlive its use of them. Configuration (add_*,
// prepare()) runs off the audio thread or at control rate and allocates nothing; step() and the
// per-sample functions never allocate, lock or call the system (BDSM_NONBLOCKING). There is no
// synchronization: one thread at a time calls a cluster, and only a job (below) shares the work of
// its samples out. The step is serial: the threaded step must match it bit for bit (ADR-0003 7.3).
//
// The job path (ADR-0003 4, 5; the P3 plan, P3.3-P3.5; job_plan.hpp, cluster_job.hpp). A cluster can run
// its samples as jobs on an executor whose participants (the audio thread, participant 0, and up to
// Capacity::max_participants - 1 workers) share each sample's per-string passes out by host row. Its
// capacity sizes everything that needs at init(): the plan's records, the job protocol's words, each
// participant's scratch and the input log (a cluster keeps no arena after init()). Every successful
// prepare() builds the plan (a unit per host row, its strings as pieces in string order, a unit per
// piece of the strings on no row, a unit per host bank's free pass or, for a board set_bank_ranges
// asked to split, units over ranges of its modes and ports, a unit per sub-stepped group; for a row
// set_string_units or set_string_ranges asked to, a unit per string or units over a string's own ranges;
// and each table's preferred owners per participant cap) and the protocol's words in that memory.
// bind_executor() binds one executor (off the audio thread), and run_job<Audit>() runs up to one control
// period's samples on it (the audio thread). Each sample runs ADR-0003 4.3's schedule S1: the solver
// and every reduction across rows or groups stay serial on participant 0, between the phases of units
// (the rows' free terms, applies and boundary advance; a split board's or string's ranges; the sub-stepped
// groups' begin, runs and commit), and the bound hooks run where an assembly's process() runs its per-sample
// work around step() (cluster_job.hpp's table). Work that only reads a finished sample, an assembly's
// outputs, can trail the driver on another participant (Capacity::trailing_units, ADR-0003 4.9;
// job_plan.hpp's "The trailing output unit"). The known efforts of a job's later samples are
// staged with their sample (stage_bank_effort and the rest), and the job adds them at that sample through the
// per-step calls. A job gives the bits of as many step() calls. A bound cluster's prepare(), init() and
// destructor, and its assembly's init() and destructor, quiesce the executor first, so that no worker is
// inside a job function while the plan, the words or the memory change (the assemblies' specs take the bound:
// StringKeySpec::max_participants, KeyChordSpec's); and a bound cluster refuses a topology that uses one part
// twice, which two units would step at once (the serial step of an unbound cluster keeps accepting it,
// unchanged). Several clusters that share nothing can run in one job of one executor (multi_cluster_job.hpp's
// MultiClusterJob): each then takes that job's executor instead of its own, and quiesces it where it would
// quiesce its own.
//
// Tests' seam (ADR-0003 7.3; the parallel step's check, P3). ClusterTestAccess, declared below and
// defined by tests only (tests/cpp/t21/records.hpp), is a friend of Cluster (and of TwoAxisBridge,
// KeyChord, BridgeKey and StringKey): T21's lockstep check (the thread-count invariance test)
// records a cluster's per-sample vectors (R0H_, rhs_h_, delta0_, delta_, ge_, phi_, f_start_, f_end_,
// e_S_, lambda_, the contacts' states and more) bit for bit. It adds nothing to the audio path.
//
// Why the host products go column by column (host_free_phase, host_deltas). M Y_H is symmetric to the
// bit, so its row j is its column j, and a product MY c is a sum of columns MY_:j c_j, every row an
// independent accumulator (column_update). A column whose c_j is zero would add exactly zero (up to
// the sign of a zero row), so host_deltas skips it: a step whose solver efforts reach no host row
// costs no product, and one with a struck key's string on the bridge only its rows' columns. Each
// term is one bdsm::fmadd, rounded alike vectorized or not, so a row's result does not depend on which
// rows a compiler vectorizes ("the host elimination adds each row's terms in the documented order
// and rounding").
//
// Why rigid junctions constrain the end-of-step flow (ADR-0001 4). The mean-flow form,
// f_rel + f_rel+ = 0, is exactly energy-neutral but lets any violation ring at Nyquist; C f+ = 0
// projects it away every step. Its work, lambda times the last step's rounding residual, is that
// rounding: the audit's constraint_work. A rigid join between parts already moving apart dissipates
// the mismatch in one step (an inelastic join).
//
// Why a failed contact solve takes a checked fallback (ADR-0001 5.4). Contacts are judged on the joint
// residual with every contact's final force, never one at a time: a scalar solve is passive only
// against the other forces as they stand, and Gauss-Seidel sweeps judged that way let two stiff
// lossless walls on a 10 mg port create 170 times their starting energy. When the joint Newton fails,
// its forces are not known to be passive. Candidates replace them (Gauss-Seidel sweeps, the freeze, the
// glue), each taken only if no contact's predicted work is below -1e-12 of the step's scale
// (passivity_margin); if none passes, the one whose worst contact does the least negative work
// (contact_unverified() counts those steps). The step counts as a Newton failure whichever it takes.
// The check judges the motion the solver predicts: where junctions amplify that prediction's rounding,
// with float banks, or where the gross work dwarfs the stored energy, the actual work can fall below it
// (kPassiveTol; ADR-0001 5.4).
// Not here: a bank's update and its port contract (modal_bank.hpp); a string's hybrid relation and
// its dashpot's elimination (cb_string.hpp); the contact law and its scalar Newton (contact.hpp); the
// host-block update kernels and their cost model (host_update.hpp); the sub-stepped path
// (cluster_substep.hpp, included at the end of this file) and its data (substep.hpp); which hammers the live
// set leaves out, and why their contacts cannot close (cluster_live.hpp, included there too); the string run
// kernels (string_layout.hpp); the dense factorizations (la/dense.hpp); when a piano may sleep, which it
// does as a whole, from rest() (assemblies/piano.hpp; sleep string by string, ADR-0002 3.3 to 3.9, is not
// built, and string banks never sleep here); the job path's binding, entry and driver
// (cluster_job.hpp, included at the end of this file) and its plan (job_plan.hpp); what each assembly
// builds into its cluster (assemblies/).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#if !defined(BDSM_EMBEDDED)
#include <string>
#endif

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/junctions/contact.hpp"
#include "bdsm/junctions/host_update.hpp"
#include "bdsm/junctions/job_plan.hpp"
#include "bdsm/junctions/substep.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/string_layout.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/job.hpp"

namespace bdsm {

// ===========================================================================================================
// What the step reports: the rows, the audit and a contact's telemetry
// ===========================================================================================================

/// One entry of a junction's or a contact's constraint row: a coefficient on a solver port's flow.
/// A row's relative flow is f_rel = sum_t coeff_t f_port(t) (a contact's: its compression rate), and
/// its force lambda (a contact's F) pushes on each of its ports with e_port(t) = -coeff_t lambda.
/// add_rigid, add_spring_damper and add_contact copy their rows into the cluster (push_terms), and
/// refuse a port that is not yet a solver port.
struct Term {
  int port = 0;        ///< the solver port (Cluster::bank_port, Cluster::string_port)
  double coeff = 1.0;  ///< its coefficient [1]: 1 and -1 join two ports' flows
};

/// The two linear junction laws (ADR-0001 4) on a row's relative flow f_rel: `rigid`, f_rel+ = 0 at
/// the end of every step; `spring_damper`, a spring k [N/m] and a damper c [kg/s] in parallel, its
/// force lambda = k x + g (f_rel + f_rel+) with x its extension [m] and g = k T / 4 + c / 2.
enum class JunctionKind : std::uint8_t { rigid, spring_damper };

/// Energy bookkeeping of one step, in joules, double (ADR-0001 7): filled by step<true>, read through
/// Cluster::last_audit(). With E the stored energy (Cluster::energy()) before the step and E+ after it,
///
///   E+ - E = ext_work - dissipated + parametric_work
///
/// holds to rounding and to the contact solve's residual (T3, the per-step balance test: within 1e-9
/// of the step's scale in double, max(E, E+, |ext_work| + dissipated, this step's and the last step's
/// gross_work)). constraint_work stays out of the balance, at rounding level. The other fields are
/// parts of `dissipated` (contact_dissipated, high_band_dissipated, damper_dissipated), the balance's
/// scale (gross_work), or measures of the solve (contact_actual_dissipated and its minimum,
/// prediction_error). step<true> writes every field on every step (all zero on a step of an
/// unprepared cluster), a sub-stepped group's commit adds its own parts (cluster_substep.hpp), and the
/// sleep tick adds the sleep discards to `dissipated`; step<false> leaves the record as it was.
struct ClusterAudit {
  double dissipated = 0.0;       ///< banks, dashpots, spring-dampers, contacts, groups, sleep discards
  double ext_work = 0.0;         ///< the known efforts' work, their constraint-mode share included
  double constraint_work = 0.0;  ///< the rigid joins' work, T sum lambda fbar_rel: rounding level
  /// Contact dissipation the laws book at the actual motion, the sum of (Phi - F_el)(d+ - d): part of
  /// `dissipated`. It equals the actual dissipation only where every law is met, so the per-step balance
  /// also tests the contact solve's residual.
  double contact_dissipated = 0.0;
  /// Actual contact dissipation, the sum over contacts of F (d+ - d) - (V(d+) - V(d)) with the applied
  /// force F: the passivity measure, valid whether or not the solve converged. Not part of `dissipated`.
  double contact_actual_dissipated = 0.0;
  /// The smallest per-contact F (d+ - d) - (V(d+) - V(d)) of the step (0 without contacts): >= 0 up to
  /// the solve's residual for passive contacts. A sub-stepped group's contacts count once per sub-step,
  /// an idle group's with 0 (they stay open).
  double contact_actual_dissipated_min = 0.0;
  /// The scale rounding acts on: T sum (|ext| + |eff|) max(|flow_now|, |flow_free|, |flow_end|) over every
  /// bank port (BankStepAudit::gross_work, the strings' banks included), plus T |Rbar| max(|v_b|, |v_b+|)
  /// per string, plus a group's. A solve's rounding follows the efforts and flows it handles, not the
  /// stored energy, so the balance is normalized by it.
  double gross_work = 0.0;
  /// max |f_end - (phi + Yc e_S)| / max(|f_end|, |phi|) over the solver ports: the solve's prediction
  /// against the parts' actual end-of-step flows (rounding level).
  double prediction_error = 0.0;
  /// The banks' one-port elements' part of `dissipated` (ADR-0002 5.5: D_hb, the bridge's
  /// high band): the sum over banks, in bank order, of BankStepAudit::element_dissipated, each
  /// T sum_i u_i^2 over that bank's element drives.
  double high_band_dissipated = 0.0;
  /// The strings' dashpots' part of `dissipated` (ADR-0002 Q3, the physical dampers): the sum, in string
  /// order, over the strings whose step runs their dashpot (StringSlot::dash_port), of T c fbar_d^2 >= 0
  /// (CBString::dashpot_dissipation), plus a sub-stepped group's.
  double damper_dissipated = 0.0;
  /// Stored energy that the host update at the start of this step changed (step()'s control tick;
  /// ADR-0002 3.6): the sum over the strings it committed of their energy after minus before the commit,
  /// so that E+ - E = ext_work - dissipated + parametric_work. A change of Z_s alone (a damper, the note-on
  /// lift) moves no stored-energy constant and touches no state (q, v, u_b, v_b): it books exactly 0. A
  /// commit hook that moves one (tension, K_bb) books its change here. An update made by calling
  /// apply_host_updates() between steps is not booked here (last_host_update() reports it).
  double parametric_work = 0.0;
};

/// One contact's telemetry for the last step, written from the final forces: by solve_contacts (the
/// solve's outcome and the contact's scalar problem) and by apply_phase (force, compression and rate);
/// set_contact_compression writes `compression` too. Read through Cluster::contact_state(c).
struct ContactState {
  double force = 0.0;        ///< step force F [N]
  double compression = 0.0;  ///< d at the end of the step [m]
  double rate = 0.0;         ///< compression rate at the end of the step [m/s]
  int iterations = 0;        ///< Newton iterations (law evaluations at iterates) this step
  /// In the final active set: F != 0 (only a contact the fallback's glue holds can carry F < 0), or it is
  /// compressed at the step's start or could close in it (d > 0 or d + dd_free > 0, dd_free with the other
  /// contacts' final forces).
  bool active = false;
  /// The cluster's contact solve met the tolerance this step: the joint residual with every contact's
  /// final force, or with one contact a converged scalar solve, whose result can miss that tolerance
  /// where kappa is 1e6 or more (by up to 1.5e4 times at kappa 7.5e8: milligram bodies pushed into
  /// meganewton walls; ADR-0001 5.4). True for a contact outside the active set. False on a step whose
  /// solve failed, where the forces are a fallback's: the scalar solve's passive force when one contact
  /// is live (its bracket's passive end, or the no-work force inside it: contact.hpp); otherwise a
  /// candidate the fallback's check passed (the Gauss-Seidel sweeps', the freeze's or the glue's), or,
  /// if none passed, the one whose worst contact did the least negative work (ADR-0001 5.4).
  bool converged = true;
  // The contact's scalar problem given the other contacts' final forces (diagnostics):
  // solve_contact(law, start_compression, free_increment, half_T_b, T, warm_start) reproduces `force`
  // when the solve converged. The solver poses none for a contact outside the live set, one that cannot
  // close while its key's hammer rests (Cluster::contact_live): free_increment and half_T_b are then the
  // last posed problem's, and every other field is this step's.
  double start_compression = 0.0;  ///< d at the step's start [m]
  double free_increment = 0.0;     ///< dd_free with the other contacts' final forces [m]
  double half_T_b = 0.0;           ///< (T/2) B_cc [m/N]: compression per unit of its own force
  double warm_start = 0.0;         ///< the warm start [N]: the last forces extrapolated, or a rerun's
};

// ===========================================================================================================
// The freeze's LCP solver (ADR-0001 5.4, the fallback of a failed multi-contact solve)
// ===========================================================================================================

/// The bases lcp_least_index remembers (a 64-bit hash of each) to detect a cycle.
inline constexpr int kLcpRecentBases = 16;

/// A 64-bit key of index i for hashing a basis (the XOR of its members' keys): splitmix64.
[[nodiscard]] inline std::uint64_t lcp_basis_key(int i) noexcept BDSM_NONBLOCKING {
  std::uint64_t x = static_cast<std::uint64_t>(i) + 0x9E3779B97F4A7C15ULL;
  x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
  return x ^ (x >> 31U);
}

/// Murty's least-index principal pivoting for the linear complementarity problem (LCP)
///
///   z >= 0,   w = q + M z >= 0,   z_i w_i = 0   (every i),
///
/// with M (n x n, row-major) symmetric positive definite: M0 + diag(reg), reg (n entries) a
/// regularization already on M's diagonal (nullptr: none). The contact fallback's freeze solves one
/// (Cluster::freeze_lcp).
///
/// From the empty basis: solve the basic block's equations w_B = 0 (Cholesky), then flip the least
/// index i whose z_i (basic) or w_i (not basic) is below -(tol size_i + zreg), with size_i the magnitude
/// of row i's terms and zreg = max over basic a of reg_a |z_a|: the regularization changes basic
/// equation a by reg_a z_a, so complementarity is not judged finer than that. In exact arithmetic the
/// method ends on a P-matrix after at most 2^n - 1 pivots and never revisits a basis (Murty 1974). In
/// floating point it can cycle: on a nearly singular basic block a w_i of rounding size flips i in and
/// the re-solve gives z_i < 0, which flips it out. So it also stops when a basis repeats one of the
/// last kLcpRecentBases (16: a 64-bit hash of each), and after max_pivots.
///
/// On success z holds the solution (zero off the basic set), basic[i] is 1 on the basic set, idx[0..m)
/// lists its indices in order, and L (scratch of n x n, leading dimension m) holds the basic block's
/// Cholesky factor; r is scratch of n. Returns the number of pivots, or a negative value, with no
/// solution in z: -1 past max_pivots, -2 on a repeated basis, -3 if a basic block does not factor.
/// Allocation-free: O(n^3) per pivot. Tests: "freeze LCP: random small problems match the enumeration
/// of every basis"; "freeze LCP: the cycling problem of review fuzz scene 481 ends within its budget
/// (contact-freeze D0)".
inline int lcp_least_index(int n, const double* M, const double* reg, const double* q, double tol,
                           int max_pivots, double* z, int* basic, int* idx, int& m, double* L,
                           double* r) noexcept BDSM_NONBLOCKING {
  for (int i = 0; i < n; ++i) basic[i] = 0;
  std::uint64_t seen[kLcpRecentBases] = {};  // hashes of the last bases; seen[0] = 0, the empty basis
  int n_seen = 1;
  std::uint64_t hash = 0;
  int pivots = 0;
  for (;;) {
    // 1. The basic set, in index order, and z zeroed off it.
    m = 0;
    for (int i = 0; i < n; ++i) {
      z[i] = 0.0;
      if (basic[i] != 0) idx[m++] = i;
    }
    // 2. Solve the basic block's equations w_B = 0, M_BB z_B = -q_B (Cholesky), and take zreg, the
    //    regularization's largest change to a basic equation.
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
    // 3. The least index that violates complementarity beyond its row's rounding: a basic z_i < 0 or a
    //    nonbasic w_i < 0.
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
    // 4. None: the solution. Otherwise flip it, and stop past the budget or on a basis among the last
    //    kLcpRecentBases (its hash: the XOR of its members' keys).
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

// ===========================================================================================================
// Cluster
// ===========================================================================================================

/// Tests' access to a cluster's per-sample quantities and to the states behind an assembly's outputs:
/// declared here, defined by tests only (tests/cpp/t21/records.hpp), where T21's lockstep check (the
/// parallel step's thread-count invariance test, P3) records them bit for bit (ADR-0003 7.3).
/// Cluster, TwoAxisBridge, KeyChord, BridgeKey and StringKey befriend it; it changes nothing in the
/// audio path.
struct ClusterTestAccess;

template <class T>
class MultiClusterJob;  // several clusters in one job (multi_cluster_job.hpp)

/// One coupled system: banks, strings on host ports, junctions and contacts between solver ports, and
/// sub-stepped groups, solved together every sample with no unit delay. The model, the solve and the
/// phases of a step are the overview at the top of this file.
///
/// T is the type of the banks' per-mode columns (sample_t: double, or float in the BDSM_FLOAT build);
/// every solver quantity is double. Life cycle: init (from an arena); add_bank, add_string, the port,
/// junction, contact and sub-stepping calls; prepare(); then per sample the known efforts and step(),
/// with host updates staged at control rate (prepare() again after any topology change). The cluster
/// owns no part: its banks, strings, groups and their fast clusters must outlive its use of them, and
/// so must the arena its arrays were carved from. It has no synchronization: one thread at a time
/// calls it (the thread that builds the plan; then the audio thread, which steps it and may update it
/// at control rate, or, of a sub-stepped group's fast cluster, the participant that runs the group's unit
/// in a job of its host); a job (run_job, on a bound executor) shares a sample's work out to the
/// executor's participants through the job protocol, the caller running the serial steps. In a job of
/// several clusters (MultiClusterJob), read whichever participant claimed the cluster for the audio thread.
template <class T>
class Cluster {
 public:
  // =========================================================================================================
  // Construction and plan time: capacity, storage, init
  // =========================================================================================================

  /// The most of each kind of part a cluster holds: init carves its arrays for these counts
  /// (required_bytes), and each add_* call refuses past its count (-1). Every count >= 0 (but input_log's
  /// -1); banks and strings at most kMaxOwners, wide_ports at most kMaxWidePorts; the job path's limits with
  /// its fields, and capacity_fits checks them all.
  struct Capacity {
    int banks = 4;           ///< banks (add_bank)
    int strings = 4;         ///< strings (add_string, add_substep_string)
    int ports = 16;          ///< solver ports (bank_port, string_port)
    int junctions = 16;      ///< linear junctions
    int contacts = 4;        ///< Hunt-Crossley contacts
    int terms = 64;          ///< constraint-row entries over every junction and contact
    int host_ports = 16;     ///< host rows over every host (prepare(): build_hosts)
    int substep_groups = 0;  ///< sub-stepped components (add_substep_group, ADR-0002 6.2)
    /// Ports of the wide banks, all of them together: those with more than kMaxBankPorts ports each, such as
    /// a soundboard with a place for every string. 0: add_bank refuses a wide bank.
    int wide_ports = 0;
    // The job path (job_plan.hpp, cluster_job.hpp; ADR-0003 4, 5): what init() carves for it. A
    // cluster keeps no arena after init(), so everything its job will need is sized here.
    /// The most participants a job of this cluster may run with: bind_executor refuses an executor
    /// with more. 1: the caller alone (the serial executor); 0: no job path, and nothing carved for
    /// it. At most rt::JobPlan::kMaxParticipants (64), a sanity limit, not a compile-time cap.
    int max_participants = 1;
    /// The input log's entries: the known efforts one job may stage for its samples (JobInput). -1
    /// (the default): (banks + strings + substep_groups SubstepGroup::kMaxBanks) kControlPeriod, an
    /// effort on every bank and string row, and on every group's rigid bodies, at every sample of a
    /// job of the most samples.
    int input_log = -1;
    /// Room in the job's plan for range units: the most mode ranges, over every bank and every string split
    /// into them (set_bank_ranges: a board's passes cut into units, ADR-0003 4.3's L0; set_string_ranges;
    /// job_plan.hpp's "A split bank" and "A split string"), and the most port ranges. Each unit of
    /// mode-range room reserves a claim word and preference-map entries in the free and the modes tables,
    /// each of port-range room in the ports and the free-ports tables, and each of both in the tables of the
    /// strings' ranges where string_units gives them room. 0 (the default): nothing can be split; each host
    /// bank's free pass is one unit, and each string is in its row's. No table of the plan may pass
    /// rt::JobPlan::kMaxEntries units (2^20): host_ports + strings + mode_ranges, substep_groups,
    /// port_ranges (with host_ports + strings added, where string_units is not 0) and string_units +
    /// mode_ranges each at most that.
    int mode_ranges = 0;
    int port_ranges = 0;  ///< as mode_ranges, for port ranges
    /// Room in the job's plan for strings that are units of their own or split (set_string_units,
    /// set_string_ranges; job_plan.hpp's "The strings form"): every host-rate string of a host row with one
    /// such string, and each such string on no row that is split. 0 (the default): every row stays in the
    /// row form, one unit with its strings. prepare() refuses a plan that needs more.
    int string_units = 0;
    /// Trailing output units in the job's plan, 0 (the default) or 1 (ADR-0003 4.9; job_plan.hpp's "The
    /// trailing output unit"): with one, the job runs the bound hooks' trail behind the driver
    /// (TrailingJobHooks); an assembly whose hooks have one asks for it here.
    int trailing_units = 0;
    /// Doubles of scratch per participant, each participant's on 128-byte granules of its own (one
    /// granule by default).
    int participant_scratch = 16;
  };

  /// The ports for which every bank and every string has room in the effort rows (bank_ext_, bank_eff_,
  /// str_ext_, str_eff_): a string's most (ModalBank::kMaxPorts), and a bank's unless it is a wide one, with
  /// a row of its own length (Capacity::wide_ports, bank_row).
  static constexpr int kMaxBankPorts = ModalBank<T>::kMaxPorts;

  /// The most that Capacity::wide_ports takes, a sanity limit: more than a thousand such soundboards.
  static constexpr int kMaxWidePorts = 1 << 20;
  /// Slots of bank_ext_, and of bank_eff_, for capacity c (counts >= 0 and at most their limits).
  static constexpr std::size_t bank_slots(const Capacity& c) noexcept {
    return static_cast<std::size_t>(c.banks) * kMaxBankPorts + static_cast<std::size_t>(c.wide_ports);
  }
  /// The ports that one bank of a cluster of capacity c can have, at most.
  static constexpr std::size_t most_bank_ports(const Capacity& c) noexcept {
    if (c.banks == 0) return 0;
    return static_cast<std::size_t>(c.wide_ports > kMaxBankPorts ? c.wide_ports : kMaxBankPorts);
  }

  /// The largest of four sizes (init sizes its scratch by the largest count).
  static constexpr std::size_t max4(std::size_t a, std::size_t b, std::size_t c, std::size_t d) noexcept {
    const std::size_t ab = a > b ? a : b;
    const std::size_t cd = c > d ? c : d;
    return ab > cd ? ab : cd;
  }

  /// The most banks, and the most strings, a cluster takes: a solver port stores its owner's index in
  /// 16 bits (PortSlot::owner; bank 32768 became owner -32768, and prepare() indexed banks_ with it).
  static constexpr int kMaxOwners = std::numeric_limits<std::int16_t>::max();

  /// Whether init takes capacity c on a target whose std::size_t holds at most size_max (a parameter, so
  /// that a 64-bit host can check a 32-bit target's bound): every count non-negative (input_log at least
  /// -1, its default), banks and strings at most kMaxOwners, wide_ports at most kMaxWidePorts,
  /// max_participants at most
  /// rt::JobPlan::kMaxParticipants, trailing_units at most 1, with a participant bound the plan's tables at
  /// most rt::JobPlan::kMaxEntries units each (Capacity::mode_ranges), and every element count of init's
  /// storage (products such as the scratch's max(ports, junctions, contacts, host_ports)^2 doubles, or the
  /// Woodbury scratch's 5 host_ports^2 + 4 host_ports), every byte count and their sum at most size_max.
  /// Before this check, on a 32-bit size_t, 65536 ports wrapped a ports^2 block (the effective admittance,
  /// stored until the host update service, step A2) to an empty block, and 65537 to one of 1 MB, which
  /// prepare() then indexed as 2^32 doubles.
  /// Test: "Cluster capacities that its storage cannot count are refused (tools D0)".
  static constexpr bool capacity_fits(
      const Capacity& c, std::size_t size_max = std::numeric_limits<std::size_t>::max()) noexcept {
    return storage_bytes(c, size_max).ok;
  }

  /// The arena bytes init needs for capacity c, each allocation rounded up as Arena::bytes_for counts
  /// it, or SIZE_MAX for a capacity it refuses (capacity_fits is false). Every test's OwnedCluster
  /// (test_util.hpp) carves its cluster from an arena of exactly this size.
  static constexpr std::size_t required_bytes(const Capacity& c) noexcept {
    const ByteSum sum = storage_bytes(c, std::numeric_limits<std::size_t>::max());
    return sum.ok ? sum.total : std::numeric_limits<std::size_t>::max();
  }

  /// The most the job's plan of a cluster of capacity c can take, as the job protocol counts it: what a job
  /// of several clusters sums over its members to size its own (MultiClusterJob::Capacity::add). c is one
  /// capacity_fits takes.
  static constexpr rt::JobPlan::Shape job_shape(const Capacity& c) noexcept {
    return ClusterPlan::job_shape(plan_sizes(c));
  }

  /// A cluster in a job of several clusters leaves it before it goes: the job's executor quiesced, the job
  /// dissolved (MultiClusterJob::dissolve). Its own job's plan quiesces its own executor after that (job_).
  /// Off the audio thread, where either is bound.
  ~Cluster() { leave_multi_job(); }
  Cluster() = default;
  /// Neither copyable nor movable: groups, assemblies, jobs and their participants hold its address.
  Cluster(const Cluster&) = delete;
  Cluster& operator=(const Cluster&) = delete;

  /// Carve the cluster from the arena: a new, empty cluster (no components, nothing prepared, every
  /// counter at zero; the testing aids' settings and the commit hook stay as set). The sample rate fs_hz
  /// must be finite and positive, and the capacity one the cluster can hold (capacity_fits lists the
  /// limits). Plan time.
  ///
  /// The cluster is initialized() only once init has returned ok. Every failure (invalid_argument,
  /// returned before the arena is touched, or out_of_memory) leaves it uninitialized, also when an
  /// earlier init had succeeded: zero capacity and no components. add_bank, add_string, the port,
  /// junction, contact and sub-stepping calls then return -1, prepare() returns not_ready, and step()
  /// only advances sample_time().
  ///
  /// A host cluster's init() first releases the fast clusters of its sub-stepped groups
  /// (add_substep_group): from then on they and the groups take configuration calls again. It finds the
  /// groups it holds through the groups themselves and reads nothing of the arena of its previous init,
  /// so the caller may free that arena, or reuse it after Arena::reset(), before this init(), and a key
  /// may carve its other parts before it calls its host cluster's init() (StringKey, BridgeKey and
  /// KeyChord do); of a bound cluster only after its quiesce(), since a worker late to leave the last job
  /// may still read the claim words there (cluster_job.hpp's "Who quiesces"; the keys call
  /// unbind_executor() first). On a group's fast cluster that its host holds (add_substep_group's
  /// "Holding."), init() returns invalid_argument and changes nothing (the host keeps stepping the group).
  /// Tests: "a failed Cluster::init leaves the cluster uninitialized"; "Sub-stepping contract: a key
  /// initialized again reads nothing of its previous arena".
  ///
  /// The job path (cluster_job.hpp). init() first quiesces a bound executor and forgets the binding
  /// (the job's memory is carved again from the new capacity: bind again after it), reading nothing of
  /// the previous arena either; with Capacity::max_participants >= 1 it then builds the empty cluster's
  /// plan, so that an executor can be bound before the first prepare(). In a job of several clusters it
  /// leaves that job, which is dissolved (MultiClusterJob). Off the audio thread when bound or in such a job
  /// (the quiesce blocks). Test: test_cluster_plan.cpp's "who quiesces: init(), prepare() and the destructor
  /// of a bound cluster".
  Status init(Arena& arena, const Capacity& cap, double fs_hz) noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host's
    // 0. A bound cluster: its executor quiesced (no worker inside a job function while the memory is
    //    carved again), then the job's plan and binding forgotten without reading the previous arena,
    //    which the caller may have freed or reset (cluster_job.hpp's "Who quiesces"); the same for a job of
    //    several clusters it is in.
    leave_multi_job();
    job_.reset();
    forget_hooks();
    // 1. Give back the groups this cluster holds, through the groups' own list (release_groups), then
    //    start from the uninitialized state, so that every failure below leaves the cluster in it.
    release_groups();
    reset_uninitialized();
    // 2. Refuse bad arguments before the arena is touched.
    if (!(fs_hz > 0.0) || !std::isfinite(fs_hz) || !capacity_fits(cap)) return Status::invalid_argument;
    // 3. The rate, and every array in storage_bytes' order (required_bytes counts exactly these).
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
    bank_row_ = arena.alloc<int>(B);
    bank_room_ = arena.alloc<int>(B);
    bank_ext_ = arena.alloc<double>(bank_slots(cap));
    bank_eff_ = arena.alloc<double>(bank_slots(cap));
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
    solo_ = arena.alloc<int>(C);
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
    bport_z_ = arena.alloc<double>(most_bank_ports(cap));
    bport_row_ = arena.alloc<int>(most_bank_ports(cap));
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
    // The live set (cluster_live.hpp): the step's lists, whose key each part is, the keys, their contacts
    // and the contacts' terms.
    every_ = arena.alloc<int>(max4(B, P, C, 0));
    live_banks_ = arena.alloc<int>(B);
    live_ports_ = arena.alloc<int>(P);
    live_rows_ = arena.alloc<int>(C);
    key_of_bank_ = arena.alloc<int>(B);
    key_of_port_ = arena.alloc<int>(P);
    key_of_contact_ = arena.alloc<int>(C);
    live_keys_ = arena.alloc<LiveKey>(B < C ? B : C);
    live_contacts_ = arena.alloc<LiveContact>(C);
    live_terms_ = arena.alloc<LiveTerm>(static_cast<std::size_t>(cap.terms));
    live_reach_ = arena.alloc<LiveReach>(static_cast<std::size_t>(cap.terms));
    awake_ = arena.alloc<int>(static_cast<std::size_t>(cap.substep_groups));  // the groups that are not quiet
    // The job path's memory, last (job_plan.hpp: the plan's records, the job plan's block, the
    // participants' scratch, the input log): prepare() builds the plan in it.
    if (cap.max_participants > 0) plan_.carve(arena, plan_sizes(cap));
    // 4. An arena too small fails an allocation (an empty span; failed() stays set): forget the partial
    //    carving, so that nothing writes through an empty span.
    if (arena.failed()) {
      reset_uninitialized();
      return Status::out_of_memory;
    }
    cap_ = cap;  // 5. Initialized from here on: every add_* now counts against cap_
    // 6. With a participant bound, the job's plan of the empty cluster (no unit), so that an executor
    //    can be bound before the first prepare(): its jobs then step the unprepared cluster.
    if (cap.max_participants > 0) {
      if (Status st = build_job_plan(); st != Status::ok) {
        job_.reset();
        reset_uninitialized();
        return st;  // never: the empty plan fits any carving
      }
    }
    initialized_ = true;
    return Status::ok;
  }

  /// init has succeeded (and no later init has failed): the capacity and the arrays are in place.
  [[nodiscard]] bool initialized() const noexcept { return initialized_; }

  // =========================================================================================================
  // Configuration: the parts, their control-rate parameters, prepare()
  // =========================================================================================================
  // Plan time, or between steps at control rate. Every add_* call leaves the cluster unprepared:
  // call prepare() before the next step. None of them allocates; none is a per-sample function.

  // -- Parts: banks, strings, solver ports, junctions, contacts ---------------------------------------------

  /// Add a plain or host bank (a host once a string hangs on it). Returns its index, or -1 if full (a wide
  /// bank: with more ports than Capacity::wide_ports has left), null, or not initialized() (never
  /// initialized, or its init failed), and on a group's fast cluster.
  /// Nothing here refuses a bank already added, or a string's own bank: the serial step would advance
  /// it twice, and an unbound cluster's prepare() checks only the groups' fast parts (substep_shared);
  /// a bound cluster's prepare() and bind_executor refuse such a topology (one part, one use: the
  /// overview's "The job path").
  int add_bank(ModalBank<T>* bank) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster (add_substep_group)
    if (n_banks_ >= cap_.banks || bank == nullptr || !bank->initialized()) return -1;
    // Its effort rows: kMaxBankPorts slots, bank after bank, and behind them the wide banks', as they come.
    int row = n_banks_ * kMaxBankPorts, room = kMaxBankPorts;
    if (bank->ports() > kMaxBankPorts) {
      if (bank->ports() > cap_.wide_ports - n_wide_ports_) return -1;
      row = cap_.banks * kMaxBankPorts + n_wide_ports_;
      room = bank->ports();
      n_wide_ports_ += room;
    }
    bank_row_[static_cast<std::size_t>(n_banks_)] = row;
    bank_room_[static_cast<std::size_t>(n_banks_)] = room;
    banks_[static_cast<std::size_t>(n_banks_)] = bank;
    prepared_ = false;
    return n_banks_++;
  }

  /// Attach a Craig-Bampton string to (host_bank, host_port) with a finite weight w: its boundary then
  /// moves with the host port, v_b = w f_h, and the port takes the effort -w Rbar (ADR-0001 3.4; StringKey
  /// hangs a horizontal polarization on its vertical's port, w = sqrt(0.1) by default: ADR-0001 5.2).
  /// host_bank -1 leaves its boundary fixed and ignores host_port; a host must be added (add_bank) before
  /// its strings. Returns the string index,
  /// or -1 if full, if the string is null or not initialized() (never initialized, or its init failed),
  /// if an argument is out of range (host_bank outside [-1, banks), host_port outside the host's ports, w
  /// not finite), and on a group's fast cluster. Test: "add_string validates its arguments and step()
  /// does nothing until prepare()".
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

  /// A solver port on a bank's port: junctions and contacts can then act on it. Several solver ports may
  /// share one bank port (their efforts add up). Returns its id, or -1 (full, a bad bank or port, a
  /// group's fast cluster).
  int bank_port(int bank, int port) noexcept { return add_port(0, bank, port); }
  /// A solver port on a string's interior port (not beta: the bridge end is the host's). A dashpot's
  /// port is refused at prepare(), not here. Returns its id, or -1 (full, a bad string or port, a group's
  /// fast cluster).
  int string_port(int string, int interior_port) noexcept { return add_port(1, string, interior_port); }

  /// A rigid junction on a constraint row: C f+ = 0 at the end of every step (ADR-0001 4). Returns its
  /// index, or -1: a full table, an empty row, more terms than the capacity has left, a term whose port is
  /// not a solver port yet, a group's fast cluster. A redundant rigid set (rows that Yc makes linearly
  /// dependent) fails prepare() instead (invalid_argument: A does not factor). Test: "redundant rigid
  /// constraints are rejected at prepare".
  int add_rigid(std::span<const Term> terms) noexcept {
    return add_junction(JunctionKind::rigid, terms, 0.0, 0.0);
  }
  /// A spring-damper junction on a constraint row: finite stiffness >= 0 [N/m] and damping >= 0 [kg/s],
  /// not both zero; its extension x starts at 0 (ADR-0001 4). Returns its index, or -1 for those
  /// parameters or any failure of add_rigid's.
  int add_spring_damper(std::span<const Term> terms, double stiffness_n_m, double damping_kg_s) noexcept {
    if (!spring_damper_ok(stiffness_n_m, damping_kg_s)) return -1;
    return add_junction(JunctionKind::spring_damper, terms, stiffness_n_m, damping_kg_s);
  }

  /// A Hunt-Crossley contact on a constraint row, whose relative flow is the compression rate; its
  /// compression d starts at 0 (set_contact_compression places it). Returns its index, or -1 for any
  /// failure: a full table, a bad term, a law that is not valid(), a group's fast cluster. Callers that
  /// must tell a bad law from a full table check law.valid() first.
  int add_contact(std::span<const Term> terms, const ContactLaw& law) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster (add_substep_group)
    if (n_contacts_ >= cap_.contacts || !law.valid()) return -1;
    const int first = push_terms(terms);
    if (first < 0) return -1;
    contacts_[static_cast<std::size_t>(n_contacts_)] =
        ContactSlot{law, first, static_cast<int>(terms.size()), 0.0, 0.0, 0.0, ContactState{}};
    key_of_contact_[static_cast<std::size_t>(n_contacts_)] = -1;  // prepare() finds its key (build_live_set)
    prepared_ = false;
    return n_contacts_++;
  }

  // -- Sub-stepped groups (ADR-0002 6; the top-octave keys, step A6) ----------------------------------------

  /// Register a sub-stepped group g (ADR-0002 6.2-6.6; ADR-0001 1, "Sub-stepped components";
  /// substep.hpp): its fast cluster advances in K sub-steps per step of this cluster, whose host rows see
  /// each of its strings (add_substep_string) through the hybrid relation Z^(K), R0^(K). Returns the
  /// group's index, or -1, changing nothing, if full, null, not initialized, held by another cluster or
  /// already this cluster's (added since its init(), held or not: its string list is the one this
  /// cluster built). Otherwise it empties the group's string list: attach its strings next.
  ///
  /// The fast cluster runs at K times this cluster's rate and holds only the group's rigid bodies (at
  /// most SubstepGroup::kMaxBanks one-mode banks with zero stiffness and damping: a hammer), its strings,
  /// unattached (a damper on one, a dashpot port, is stepped exactly: substep.hpp), and its contacts (at
  /// most kMaxContacts); no junctions; each part once, and none that this cluster steps otherwise (its
  /// own banks and strings, another group's fast parts). prepare() checks that and prepares the fast
  /// cluster, whose strings then take the per-bank path (no string runs: their dashpot terms, their
  /// admittance entries and their reactions read the group's committed records, which take a string's
  /// dashpot at its commits).
  ///
  /// Dampers and retunes. A string's damper changes through this cluster's host update service, as any
  /// string's: stage_string_update, whose commit hook sets the fast string's c (a DamperDriver's), and
  /// the commit takes it. A hook that changes the string's other constants (a retune: its modes, weights,
  /// psi, M_bb or K_bb, the string re-prepared as every hook leaves it) is taken too, the group's tables
  /// of the string rebuilt at the commit exactly as prepare() builds them (stage_string_update).
  ///
  /// Holding. From this cluster's prepare() (once it has prepared the fast cluster) until this cluster's
  /// init(), or until a later prepare() that fails because the fast cluster's own refuses, the fast cluster
  /// and the group are this cluster's: this cluster's prepare() prepares the fast cluster, its step steps
  /// it, and its host update service commits the fast strings (by this cluster's string index). Meanwhile
  /// every configuration call on the fast cluster refuses, changing nothing: its init() and prepare()
  /// (invalid_argument), set_string_runs and set_spring_damper (invalid_argument), add_bank, add_string,
  /// the port, junction and contact calls and the sub-stepping calls (-1), and its update service
  /// (set_string_impedance, stage_string_update, update_string_impedances: invalid_argument); so does the
  /// group's init(). Run there, they would leave the fast cluster unprepared or re-carved while this
  /// cluster keeps stepping the group, or point a fast string's step back at the string's own dashpot
  /// record (prepare() its G row and boundary as well), which the group's tables, idle map and audit do
  /// not follow. The fast cluster's control-rate calls that leave it prepared take effect (set_contact_law,
  /// set_contact_compression, set_sample_time, refresh_hosts, refresh_contact_blocks, the testing aids'
  /// limits), and so do its known efforts (external_bank_effort, external_string_effort: every sub-step of
  /// the next host step, as an effort given here for the group's string). This cluster's init(), or such a
  /// prepare(), releases the fast cluster (and the group): reconfigure them then, and prepare() the cluster
  /// that holds them.
  ///
  /// Groups of other clusters. A group that another cluster holds is refused here and by
  /// add_substep_string (-1, changing nothing: that cluster keeps stepping it), and its fast cluster by
  /// this cluster's prepare() (invalid_argument), for a group this cluster added before the other took
  /// it; this cluster's sync_boundaries() leaves alone the strings it attached to such a group (and to
  /// any group it does not hold), whose records are the holder's, and so does energy(). This cluster's
  /// init() releases only the groups it holds: a group its failed prepare() gave back (the fast cluster's
  /// own prepare() refused), which another cluster then took, stays that cluster's. A group no cluster
  /// holds takes another cluster's add_substep_group (which empties its string list) and
  /// add_substep_string, and its own init() (which may fail: the group is then not initialized), so a
  /// cluster that attached its strings before may hold a list that is no longer the group's.
  ///
  /// prepare()'s checks. prepare() checks every group before it changes anything, and refuses
  /// (invalid_argument; not_ready for a fast bank or string that is not initialized) with every group and
  /// fast cluster as they were (and this cluster unprepared, as any refused prepare() leaves it): a group
  /// not initialized; a group on a fast cluster another group of this cluster uses; and this cluster's
  /// strings of a group that are not exactly the group's list, one slot per group string, each the entry
  /// its own add_substep_string made (SubstepString::by: a list another cluster rebuilt since, in any
  /// order, its own included, or the group's init() did; then init() this cluster, or add the group to
  /// another, and attach the strings again). Past the checks, the fast cluster's own prepare() may still
  /// refuse (its status returned; the group given back to the client, the fast cluster unprepared with
  /// its string runs off), or a Z^(K) not positive and finite (unstable; the group held).
  ///
  /// Held state and lifetime. A string's held state (its held flow and host-rate record) is the string's
  /// (substep.hpp): a string attached again takes its own, in any order, and the prepare() that takes the
  /// group steps on from it, as from a host-rate string's record. g, its fast cluster and their
  /// components must outlive this cluster's use of them: its steps, prepare() and its init(), which
  /// releases the groups it holds through the groups' own memory (a list there, SubstepGroup::next_held_),
  /// reading nothing of its previous arena. Tests: "Sub-stepping contract: a group's fast cluster refuses
  /// its configuration calls"; "Sub-stepping contract: a held group refuses another cluster's calls";
  /// "Sub-stepping contract: a cluster adds a group once".
  int add_substep_group(SubstepGroup<T>* g) noexcept {
    if (owner_ != nullptr) return -1;  // a group's fast cluster
    if (n_groups_ >= cap_.substep_groups || g == nullptr || !g->initialized()) return -1;
    if (g->holder_ != nullptr && g->holder_ != this) return -1;  // another cluster's
    for (int i = 0; i < n_groups_; ++i)  // already this cluster's (a group it holds is one of them)
      if (groups_[static_cast<std::size_t>(i)] == g) return -1;
    groups_[static_cast<std::size_t>(n_groups_)] = g;
    quiet_take_back(*g);  // a relation formed ahead is that of the strings listed so far
    g->n_str_ = 0;
    prepared_ = false;
    return n_groups_++;
  }
  /// Attach string `fast_string` of group `group`'s fast cluster to (host_bank, host_port) with a finite
  /// weight w, as add_string attaches a string: a sub-stepped string, whose boundary state lives at this
  /// cluster's rate and whose modes live in the fast cluster. Every string of the fast cluster must be
  /// attached once, host_bank >= 0. Returns this cluster's string index of it, or -1, changing nothing:
  /// full; a bad index or argument; the group not initialized (its init() failed since this cluster added
  /// it) or held by another cluster; the group holds kMaxStrings strings; the list holds the string
  /// already, under this index or another (a fast cluster that holds the string twice, or numbered its
  /// strings anew since); or the string is new to the group and every entry past the list's end is
  /// another string's the fast cluster holds (the list would need them all, more than kMaxStrings
  /// entries, so it could never be prepared).
  ///
  /// Its modes are held relative to its held flow (the fast string's own boundary record's v_b;
  /// substep.hpp): a state set on its bank directly (or by the string's init(): at rest), while the group
  /// is held or free, is that state at the next step, with no sync_boundaries() (which carries the held
  /// flow with the host). The string's held state (held flow, predictor and host-rate record) is the
  /// string's (substep.hpp): attached again (after another cluster's or this cluster's add_substep_group
  /// emptied the list), it takes the entry the group had for it, whatever its place in the list was and
  /// whichever cluster attached it then, so that a host built again steps on from it; a string the group
  /// has not had since its init() starts at rest. The entry is this cluster's (SubstepString::by): only
  /// this cluster's prepare() takes a list holding it. Tests:
  /// "Sub-stepping contract: a string new to the group starts at rest in a released entry";
  /// "Sub-stepping contract: an attach of a string the list holds under another index is refused".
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
    // The slot points at the entry's host-rate record (sbd); prepare() makes it the string's boundary
    // record (StringSlot::bd), which the host rows read as any string's.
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

  // -- Control-rate parameters ------------------------------------------------------------------------------

  /// Change a spring-damper's stiffness [N/m] and damping [kg/s]; its extension x is kept. Control rate.
  /// It changes A's diagonal (1/g), so the cluster is unprepared until prepare(): step() does nothing
  /// meanwhile. invalid_argument, with nothing changed, if j is not a spring-damper, for parameters
  /// add_spring_damper refuses, and on a group's fast cluster. Test: "control-rate setters validate like
  /// add_spring_damper and add_contact".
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
  /// Change a contact's law (control rate, real-time safe; no prepare() needed: the solve's matrices do
  /// not depend on the law). invalid_argument, with nothing changed, for a bad index or a law that is not
  /// valid().
  Status set_contact_law(int c, const ContactLaw& law) noexcept BDSM_NONBLOCKING {
    if (c < 0 || c >= n_contacts_ || !law.valid()) return Status::invalid_argument;
    contacts_[static_cast<std::size_t>(c)].law = law;
    return Status::ok;
  }
  /// Set a contact's compression state d_m [m] (to place a hammer at rest, or to throw it again). A moved
  /// contact starts a new contact: its force history (the warm start's extrapolation) is cleared, so its
  /// next closing step starts cold, as at onset. Ignores a bad index. Real-time safe. Test:
  /// "set_contact_compression starts a new contact: the next warm start is cold".
  void set_contact_compression(int c, double d_m) noexcept BDSM_NONBLOCKING {
    if (c < 0 || c >= n_contacts_) return;
    ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    cs.d = d_m;
    cs.F_prev = 0.0;
    cs.F_prev2 = 0.0;
    cs.state.compression = d_m;
    // Its key, if it is outside the live set, comes back into it: what showed that it cannot close was of the
    // old compression (cluster_live.hpp's "What brings a key back").
    if (const int k = key_of_contact_[static_cast<std::size_t>(c)]; k >= 0)
      live_keys_[static_cast<std::size_t>(k)].wake = true;
    contact_set_ = true;  // likewise a quiet key's, on its fast cluster (quiet_untouched)
  }

  // -- prepare() --------------------------------------------------------------------------------------------

  /// Build everything the step reads from the topology and the parts' constants: the sleep locks, each
  /// bank's and string's prepare(), the sub-stepped groups' tables and Z^(K), the host blocks (member
  /// lists, Z_H, M Y_H), the gross-work port map, the junction factor A, the contact matrices (W, K and
  /// the Schur complement B; the effective admittance is evaluated on demand, Yc), the string runs and
  /// each string's dashpot view. It drops the staged host updates (every string's Z then comes from its
  /// own prepare()), and puts every string's boundary on its host port (sync_boundaries).
  /// Allocation-free; plan time, or at control rate after a topology change.
  ///
  /// Until it succeeds step() only advances its clock: a prepare() that fails leaves the cluster
  /// unprepared even if an earlier one succeeded. Re-initializing a component is a change the cluster
  /// does not see: call prepare() before the next step. Returns:
  /// - not_ready if the cluster is not initialized(), or a bank or string is no longer initialized()
  ///   (re-initialized after it was added, and that init failed);
  /// - invalid_argument for a part re-initialized with other ports that no longer fits what the cluster made
  ///   for it (parts_fit), before anything changes: a bank with more ports than its effort rows have room for
  ///   (add it to a cluster made anew), a string's bank whose ports are not the string's own, or a string or
  ///   a solver port left on a port that is gone;
  /// - invalid_argument on a sub-stepped group's fast cluster, changing nothing, prepared() included: the
  ///   host cluster's prepare() prepares it (add_substep_group);
  /// - from the groups' check (substep_check), made before it changes anything: invalid_argument, with
  ///   every group and fast cluster as they were, for a group not initialized, held by another cluster or
  ///   on a fast cluster another host cluster holds or another of its groups uses, a fast cluster
  ///   add_substep_group does not describe, or a string list of a group that is not exactly the group's,
  ///   each entry made by this cluster's own attach (add_substep_group); not_ready for a fast bank or
  ///   string not initialized();
  /// - invalid_argument for a bank outside the sleep rule with sleep enabled (below), or a solver port on
  ///   a string's dashpot port;
  /// - invalid_argument on a cluster whose jobs share its parts out (bound to an executor, bind_executor, or
  ///   stepped per sample in a job of several clusters, MultiClusterJob) and whose topology uses one part
  ///   twice: a bank added twice, a string added twice, or a string's bank also added as a plain bank,
  ///   by address (one part, one use: the overview's "The job path"), before anything changes; an unbound
  ///   cluster's prepare() accepts it, and its serial step advances that part twice, as it always has;
  /// - the first failure of the builds: a string's prepare() (unstable, CBString::prepare), a group's (its
  ///   fast cluster's prepare(), or unstable for a Z^(K) not positive and finite), a host block (unstable
  ///   for a Y_H not positive semidefinite, out_of_memory for more host rows than Capacity::host_ports),
  ///   the junction factor (invalid_argument for a redundant rigid set), the job's plan (out_of_memory where
  ///   the strings asked to be units or split need more than Capacity::string_units).
  ///
  /// Sleep rule (ADR-0001 8): a bank may sleep only if it hosts no string and has no rigid-junction port;
  /// Craig-Bampton string banks never sleep. prepare() returns invalid_argument if a bank outside the rule
  /// has sleep enabled, and locks sleep on every bank outside it (ModalBank::set_sleep then refuses).
  /// Tests: "a failed re-prepare leaves the cluster unprepared, and step() does nothing"; "sleep is
  /// refused on string banks, hosts and banks with a rigid port".
  ///
  /// The job path (cluster_job.hpp). A bound cluster's prepare() first quiesces its executor (off the
  /// audio thread, then: it blocks), and every successful prepare() with a participant bound rebuilds
  /// the job's plan last (job_plan.hpp: its units, pieces and preferred owners, the protocol's words
  /// zeroed); the serial step reads none of it. In a job of several clusters it quiesces that job's
  /// executor, and the job runs again only once it is prepared again itself (MultiClusterJob::prepare). A
  /// failed prepare() leaves the plan of the last successful one (an empty one, where the plan's own build
  /// failed), which no job opens while the cluster is unprepared. Tests: test_cluster_plan.cpp's
  /// "a bound cluster refuses a topology that uses a part twice; the serial step keeps accepting it"
  /// and "a re-prepare rebuilds the plan after a topology change".
  Status prepare() noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host prepares it
    // 0. A bound cluster: its executor quiesced first, so that no worker is inside a job function while
    //    the plan and the protocol's words are rebuilt (cluster_job.hpp's "Who quiesces"). Unbound:
    //    nothing. A job of several clusters it is in: quiesced alike, and stale from here.
    job_.quiesce();
    if (multi_job_ != nullptr) multi_job_->member_prepares();
    // 1. Unprepared from here: every failure below leaves the cluster so.
    prepared_ = false;
    if (!initialized_) return Status::not_ready;
    // 2. Every part still initialized (an init since it was added may have failed).
    for (int b = 0; b < n_banks_; ++b)
      if (!banks_[static_cast<std::size_t>(b)]->initialized()) return Status::not_ready;
    for (int s = 0; s < n_strings_; ++s)
      if (!strings_[static_cast<std::size_t>(s)].s->initialized()) return Status::not_ready;
    //    And each still of a size that its rows and the parts on it were made for.
    if (!parts_fit()) return Status::invalid_argument;
    //    A cluster with a driver, bound or in a job of several clusters, steps no part twice
    //    (cluster_job.hpp's "One part, one use"): refused here, before anything changes. The serial step of
    //    any other accepts it, as it always has.
    if (job_drive_ != nullptr && uses_a_part_twice()) return Status::invalid_argument;
    // 3. The groups' checks, which change nothing, then the sleep rule's refusals and locks.
    if (Status st = substep_check(); st != Status::ok) return st;  // the groups, before anything changes
    if (Status st = build_sleep_locks(); st != Status::ok) return st;
    //    What quiet keys' steps left behind comes up to date while the parts are as those steps left them,
    //    and in the floating-point mode of those steps (cluster_quiet.hpp); in a fast cluster that its host
    //    gave back, here by itself.
    if (n_quiet_ > 0 && rt::fp_control_copy() != live_fp_mode_) quiet_new_mode();
    if (rates_behind_) settle_released();
    // 4. The parts' own constants: each bank's Y0 where its coefficients changed, each host-rate string's
    //    boundary constants (a sub-stepped string's group prepares it below).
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
      if (ps.kind == 1 && strings_[static_cast<std::size_t>(ps.owner)].s->dashpot_at(ps.port))
        return Status::invalid_argument;
    }
    // 5. The cluster's own tables, each after what it reads: the groups (their Z^(K) enter Z_H), the host
    //    blocks, the gross-work port map (it needs the host rows), the junction factor (A reads M Y_H
    //    through Yc), which contacts are one hammer's, the contact matrices (W, K and B read A's factor),
    //    the runs with each string's dashpot view; the boundaries onto their hosts; last, the keys the live
    //    set may leave out.
    clear_staged();  // every string's Z now comes from its own prepare()
    if (Status st = substep_prepare(); st != Status::ok) return st;  // the groups' tables and Z^(K)
    if (Status st = build_hosts(); st != Status::ok) return st;
    build_gross_ports();
    if (Status st = factor_junctions(); st != Status::ok) return st;
    find_solos();
    build_contact_matrices();
    build_runs();
    sync_boundaries();
    build_live_set();  // every key back in the live set (cluster_live.hpp)
    // 6. The job's plan, last, from the runs and the host rows (job_plan.hpp): the serial step reads
    //    none of it.
    if (cap_.max_participants > 0)
      if (Status st = build_job_plan(); st != Status::ok) return st;
    prepared_ = true;
    return Status::ok;
  }

  // =========================================================================================================
  // Control rate: the host update service (ADR-0002 3.7; step A2) and the boundaries
  // =========================================================================================================
  // A string's Z_s, and with a commit hook any of its constants, changes at control rate: staged, then
  // committed at the next control tick (step()) or at once (apply_host_updates). The overview's "Host
  // updates" says what an update refreshes, and why the effective admittance is never stored.

  /// Updates (changed rows) a host block takes between full builds of its factor (ADR-0002 3.7: a full
  /// refresh every 64 updates, against the drift of long update runs); a change that would pass them
  /// refactors the block. Meant for the simple board's 32 rows. On a board with a place for every string a
  /// pedal moves more than 64 rows in one tick, so every such tick refactors, some ten times the work of the
  /// updates; neither fits a tick there, and ADR-0004 6.10's way of sharing the tick among the participants
  /// is to bring its own rule.
  static constexpr int kHostRefreshUpdates = 64;
  /// Smallest denominator 1 + dZ (M Y_H)_hh (or Woodbury pivot, the same number) an update
  /// takes; below it the block is refactored. It is >= 1 for an increase of Z, and >= Z'/Z for a
  /// decrease to Z' (since 0 <= (M Y_H)_hh <= 1/Z_h on a loaded row).
  static constexpr double kHostMinDenominator = 1e-3;

  /// The commit hook of stage_string_update (set_string_commit_hook): at the host update it runs for each
  /// string staged with stage_string_update, in string order, before the string's Z is read. It changes
  /// the string's constants (its dashpot's c, modes, boundary constants) and re-prepares it
  /// (CBString::prepare); it must not allocate, and must not call the cluster (which is mid-update:
  /// staging would refuse). ctx is the context set with it; `string` is this cluster's string index.
  using StringCommitFn = void (*)(void* ctx, int string) noexcept BDSM_NONBLOCKING;

  /// Stage a new port impedance Z_s = z_kg_s [kg/s] (finite, > 0) for string s: at the next host update
  /// (the next control tick, or apply_host_updates) it becomes the Z of the string's step relation (its
  /// boundary record) and enters its host row. The caller makes the string's other step constants match
  /// z at that same update (a dashpot changes Z_s together with G and the interior Y; a lone Z_s change
  /// would act as a boundary mass T dZ, which the per-step balance, T3, sees); the update takes the
  /// string's dashpot as it then is (string_dashpot_engaged), as every commit does. Z_s is no
  /// stored-energy constant: the change does no parametric work (audit parametric_work).
  ///
  /// Staging rules for one string before an update (settled with the dampers, ADR-0002 step A3): the
  /// request made last decides Z, and a staged hook is never dropped. A value staged again replaces the
  /// value; a value staged after stage_string_update keeps the hook, which runs first at the update, and
  /// then z replaces the Z the hook left; stage_string_update after a value drops the value (Z then comes
  /// from the string after its hook). Test: "staging rules: a hook is never dropped, and the last request
  /// decides Z".
  ///
  /// not_ready unless prepared(); invalid_argument, staging nothing, for a bad index or z, for a
  /// sub-stepped string (add_substep_string), whose Z is its group's Z^(K) (stage_string_update or
  /// update_string_impedances commit it), and on a sub-stepped group's fast cluster, whose strings its
  /// host commits (add_substep_group). Real-time safe, O(1).
  Status set_string_impedance(int s, double z_kg_s) noexcept BDSM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host commits
    if (s < 0 || s >= n_strings_ || !(z_kg_s > 0.0) || !std::isfinite(z_kg_s) ||
        strings_[static_cast<std::size_t>(s)].sub >= 0)  // a sub-stepped string's Z is its group's
      return Status::invalid_argument;
    stage(s, kStagedValue);
    pend_z_[static_cast<std::size_t>(s)] = z_kg_s;
    return Status::ok;
  }

  /// Stage a change of string s's constants: at the next host update the commit hook runs for s (without
  /// a hook, nothing does), then its Z is read from the string. The stored-energy change the hook makes is
  /// the update's parametric work (0 for a loss-only change such as a damper's; tension moves it). Staged
  /// again before the update, the hook still runs once; staged after set_string_impedance, it drops that
  /// value (set_string_impedance's staging rules).
  ///
  /// A sub-stepped string (add_substep_string) takes it too: its commit takes the dashpot into the fast
  /// cluster's step and recomputes the group's c-dependent tables and Z^(K), which enters its host row as
  /// any string's Z does (substep.hpp). A hook that changes more than c (a retune: the fast string's
  /// modes or weights, its psi, M_bb or K_bb; the string re-prepared, as every hook leaves it) is found
  /// at the commit, against the constants the group's tables of the string were built from, and those
  /// tables are rebuilt from the new constants exactly as prepare() builds them (the K-step maps, the idle
  /// functional, x_r, the dashpot's tables, the predicate's constants; O(N K) once), so the step runs the
  /// retuned string as a prepare() after the hook would; a value commit (update_string_impedances) of a
  /// string retuned outside the hook does the same. The commit fails instead, as a failed update does
  /// (the cluster unprepared until prepare()), for a string whose bank is left unprepared or
  /// re-initialized (other mode or port counts: unstable), or whose new constants prepare() would refuse.
  /// A dashpot port moved outside prepare() stays lifted until prepare() (substep_dash_commit).
  ///
  /// not_ready unless prepared(); invalid_argument, staging nothing, for a bad index and on a sub-stepped
  /// group's fast cluster, whose strings its host commits (add_substep_group). Real-time safe, O(1).
  /// Test: "Sub-stepping contract: a retune's tables are prepare()'s, through the hook or a value
  /// commit".
  Status stage_string_update(int s) noexcept BDSM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (owner_ != nullptr) return Status::invalid_argument;  // a group's fast cluster: its host commits
    if (s < 0 || s >= n_strings_) return Status::invalid_argument;
    stage(s, kStagedHook);
    return Status::ok;
  }

  /// The commit hook of stage_string_update and its context (nullptr: none). Not reset by init. One per
  /// cluster: a call replaces the hook, and the commits of the client that installed the one before stop
  /// running, unnoticed (a DamperDriver's attach() installs its own and relies on keeping it). Two clients
  /// need a dispatcher.
  void set_string_commit_hook(StringCommitFn fn, void* ctx) noexcept {
    commit_fn_ = fn;
    commit_ctx_ = ctx;
  }

  /// Strings staged and not yet committed (the next update commits them).
  [[nodiscard]] int staged_strings() const noexcept { return n_pend_; }

  /// The host update service (ADR-0002 3.7), at once:
  /// 1. every staged string is committed in string order (its hook, then its Z into its boundary record,
  ///    and its dashpot into the step's view: commit_staged);
  /// 2. each touched host row recomputes Z_H from its member list in string order, and each host block
  ///    with changed rows updates M Y_H by host_update_method's path (k Sherman-Morrison updates, one
  ///    Woodbury update or a refactor), refactoring instead when the block would pass
  ///    kHostRefreshUpdates updates or a denominator falls below kHostMinDenominator (and building every
  ///    block when a row changes class or a host bank's table changed, as refresh_hosts does);
  ///    M = I - (M Y_H) Z_H follows (update_host_blocks);
  /// 3. then, once: a junction on a changed block (one with a committed string: its G and interior Y0 may
  ///    have changed with or without its Z, and they enter its entries with every port of the block) or
  ///    on a committed string refactors the junctions and rebuilds the contacts' W and K
  ///    (O(contacts x junctions)); the contacts whose Schur entries changed refresh their diagonal, and
  ///    the active ones (in contact, or with a force at the last step) their row; every other entry is
  ///    evaluated on demand until its contact can close (contact_b). Nothing O(ports^2) or
  ///    O(contacts^2) runs (refresh_solver_blocks).
  /// Each commit takes the string's dashpot into the step as the string now has it
  /// (string_dashpot_engaged), a value's as well as a hook's. A string the update does not commit keeps
  /// its dashpot view, though a host row the update recomputes reads every member's current Z and a
  /// refactor every string's current G and Y (StringSlot::dash_port; a group's fast cluster reads its
  /// committed records' instead).
  ///
  /// step() calls it at each control tick with strings staged; call it yourself for a change at an event
  /// sample (the note-on lift of the dampers, ADR-0002 8.3). With Audit, the commit's stored-energy
  /// change is measured (last_host_update().parametric_work). Returns ok (also with nothing staged);
  /// not_ready unless prepared(), keeping the staged strings; unstable for a hook that leaves a string's
  /// Z not finite and positive, or for a refused refactor; the status of a failed junction factor. A
  /// failure leaves the cluster unprepared, as a failed prepare() does. Allocation-free. Tests: "host
  /// updates agree with a full rebuild after long random sequences"; "the incremental contact refresh
  /// equals an eager one, bit for bit"; "Host updates review: a failed update and the recovery".
  template <bool Audit = false>
  Status apply_host_updates() noexcept BDSM_NONBLOCKING {
    if (!prepared_) return Status::not_ready;
    if (n_pend_ == 0) return Status::ok;
    // What the quiet keys' steps left behind is brought up to date in the floating-point mode of those steps,
    // before a commit does it in another (cluster_quiet.hpp).
    if (n_quiet_ > 0 && rt::fp_control_copy() != live_fp_mode_) [[unlikely]]
      quiet_new_mode();
    // The report records sample_time() (the step it precedes) and what each part did
    // (last_host_update()), also how far a failed update got.
    HostUpdateReport rep;
    rep.sample = sample_time_;
    prepared_ = false;  // until the update completes
    // 1. Commit the staged strings: their hooks, their Z, their dashpots (commit_staged).
    if (Status st = commit_staged<Audit>(rep); st != Status::ok) {
      last_host_update_ = rep;
      return st;
    }
    // 2. The host blocks: an update or a refactor per changed block, or every block rebuilt.
    bool rebuild_all = false;
    if (Status st = update_host_blocks(rep, rebuild_all); st != Status::ok) {
      clear_committed();
      last_host_update_ = rep;
      return st;
    }
    // 3. The solver blocks, once; whether every contact still stays with its hammer; then forget which
    //    strings this update committed.
    Status st = refresh_solver_blocks(rep, rebuild_all);
    judge_solos();
    clear_committed();
    last_host_update_ = rep;
    if (st != Status::ok) return st;
    prepared_ = true;
    return Status::ok;
  }

  /// Control rate (the compatible form): the listed strings were re-prepared (CBString::prepare) after a
  /// change of their constants; stage each one's current Z (set_string_impedance) and apply every staged
  /// change now (apply_host_updates). A listed string with a hook pending (stage_string_update) is staged
  /// as a hook again instead: its hook runs first at the update and its Z is then read from the string,
  /// so Z stays the one its hook's constants give (a value staged here would be its Z from before the
  /// hook, beside the G and Y the hook set: a boundary mass that the per-step balance, T3, sees). Either
  /// way the string's own Z decides, and a value staged for it earlier is dropped. A sub-stepped string
  /// (add_substep_string) without a hook pending is committed as a value would be, its hook not run: the
  /// commit takes its dashpot as it then is and its Z^(K) from the group's tables (stage_string_update;
  /// set_string_impedance refuses it). Returns not_ready unless prepared(), invalid_argument (changing
  /// nothing) for an index out of range and on a sub-stepped group's fast cluster, whose strings its host
  /// commits (add_substep_group), otherwise as apply_host_updates.
  Status update_string_impedances(std::span<const int> strings) noexcept BDSM_NONBLOCKING {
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

  /// Control rate: rebuild every host block from scratch (ADR-0002 3.7's full refresh): Z_H from the
  /// strings' current Z, Y_H from the host banks' current Y0 (a host bank whose modes or weights changed
  /// is prepared first, as prepare() does), M Y_H by the block factor; then the junction factor and the
  /// contact matrices. Strings are not re-prepared, no boundary moves, and staged strings stay staged. No
  /// string is committed, so no dashpot view changes (StringSlot::dash_port): the strings' current Z, G
  /// and Y enter the blocks, but a dashpot engaged or lifted outside the commit hook still waits for the
  /// string's own commit (update_string_impedances) or prepare(). The service does this itself after a
  /// host bank's table changed. Returns not_ready unless prepared(), and invalid_argument for a part that no
  /// longer fits (prepare()'s list); a failure leaves the cluster unprepared. Allocation-free.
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

  // -- Testing aids, the report and the clock ---------------------------------------------------------------

  /// Testing aid: refactor a host block after `updates` updates instead of kHostRefreshUpdates (a value
  /// <= 0 restores it), to measure the drift of long update runs. Not reset by init.
  void set_host_refresh_updates(int updates) noexcept {
    host_refresh_ = updates > 0 ? updates : kHostRefreshUpdates;
  }
  /// Testing aid: store every contact block from the current M Y_H, as prepare() does (the eager refresh
  /// the service's incremental one is compared with). Does nothing unless prepared().
  void refresh_contact_blocks() noexcept {
    if (prepared_) build_contact_matrices();
  }
  /// Testing aid: force the path of every host update (automatic: the cost model's choice). A path's own
  /// refresh rules still apply (64 updates, small denominators, class changes). Not reset by init.
  void set_host_update_method(HostUpdateMethod m) noexcept { forced_method_ = m; }
  /// What the last host update did (apply_host_updates, or a tick's).
  [[nodiscard]] const HostUpdateReport& last_host_update() const noexcept { return last_host_update_; }
  /// Absolute sample index of the next step: steps since init(), or since set_sample_time (every step()
  /// call counts, prepared or not). Host updates land where it is a multiple of kControlPeriod.
  [[nodiscard]] std::int64_t sample_time() const noexcept { return sample_time_; }
  /// Align the cluster's sample counter with an engine's absolute count (its next step's index), so that
  /// host updates land on the engine's control ticks. The sleep decisions' count (tick_) does not move.
  /// Test: "host updates land on ticks of the absolute sample counter, whatever the block size".
  void set_sample_time(std::int64_t t) noexcept { sample_time_ = t; }

  // -- String runs and dashpots -----------------------------------------------------------------------------

  /// Testing aid: with false, the next prepare() forms no string run, so every string takes the per-bank
  /// path, also one whose storage is a StringLayout's (default true). Both paths are bit-identical up to
  /// the sign of a zero sum (string_layout.hpp, "Zero signs"); tests compare them. Takes effect at the
  /// next prepare(), so the cluster is unprepared until then. Not reset by init. On a group's fast
  /// cluster (add_substep_group: it forms no string run) invalid_argument, changing nothing.
  Status set_string_runs(bool enabled) noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;
    runs_enabled_ = enabled;
    prepared_ = false;
    return Status::ok;
  }
  /// String runs formed by the last prepare().
  [[nodiscard]] int string_runs() const noexcept { return n_runs_; }
  /// The run of string s (an index into the runs), or -1: the per-bank path.
  [[nodiscard]] int string_run(int s) const noexcept { return strings_[static_cast<std::size_t>(s)].run; }
  /// Whether the step runs string s's dashpot (its free terms, its effort and its audit alike): its
  /// engagement as of the last prepare() or host update that committed the string (through its hook or
  /// as a value). A change of c made outside the commit hook (CBString::set_dashpot) shows here at the
  /// string's next commit, update_string_impedances' included. For a sub-stepped string, its group's view
  /// (SubstepGroup::dashpot_engaged), which its fast cluster's follows. Test: "Dampers review: a dashpot
  /// engaged outside the commit hook runs neither term until its commit".
  [[nodiscard]] bool string_dashpot_engaged(int s) const noexcept {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (ss.sub >= 0) return groups_[static_cast<std::size_t>(ss.sub)]->str_[ss.sub_str].engaged;
    return ss.dash_port >= 0;
  }

  // -- Boundaries -------------------------------------------------------------------------------------------

  /// Put every string's boundary on its host port: v_b = w f_h and u_b = w x_h, the host port's velocity
  /// (flow_end) and displacement (ModalBank::port_displacement) times the attachment weight (ADR-0001 3.4
  /// needs v_b = w f_h at all times; each step keeps it, this establishes it). An unattached string gets
  /// a fixed boundary at rest. prepare() calls it. Call it yourself after changing a host bank's state
  /// directly (ModalBank::set_state or clear on a host): otherwise the next step snaps each boundary onto
  /// the host's motion, and the energy of that snap appears in no audit.
  ///
  /// A sub-stepped string's host-rate record (add_substep_string) is put on its host the same way, and
  /// its fast side's held flow moves by the change of the record's v_b (substep_carry), so that its modes
  /// are carried with the boundary as a host-rate string's are (v_n + c_n vhat, their velocity, moves by
  /// c_n dv_b: at K = 1 the host-rate string's sync) and a call with nothing changed changes nothing. Only
  /// a group this cluster holds (add_substep_group's "Holding.") is moved so: a group another cluster
  /// holds, or one no cluster holds (whose string list another cluster or the group's init() may have
  /// rebuilt since this cluster attached its strings), is left alone, and the prepare() that takes a group
  /// puts its strings' records on the host. A state set directly on a fast string's bank (relative to the
  /// string's held flow, its own boundary record's v_b) needs no call: the next step takes it
  /// (substep_begin). Real-time safe, O(host modes) per string. Tests:
  /// "sync_boundaries puts string boundaries on a host moved directly"; "Sub-stepping contract:
  /// sync_boundaries() with nothing changed changes nothing".
  void sync_boundaries() noexcept BDSM_NONBLOCKING {
    for (int s = 0; s < n_strings_; ++s) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (!puts_boundary(ss)) continue;
      if (ss.host < 0) {
        put_boundary(ss, 0.0, 0.0);
        continue;
      }
      const ModalBank<T>& host = *banks_[static_cast<std::size_t>(ss.host)];
      put_boundary(ss, host.port_displacement(ss.host_port), host.flow_end(ss.host_port));
    }
  }

  // -- Rest -------------------------------------------------------------------------------------------------

  /// Everything still, at once: from here the cluster steps, bit for bit, as one with the constants this one
  /// now has that was never moved. The constants are kept to the bit, the host blocks among them: where a
  /// damper or a tension has updated one in place, that update's rounding stays, and refresh_hosts() builds
  /// the block again (Piano::reset() does).
  ///
  /// Set to rest: every bank's modes and elements, every string's modes and boundary, the held flows of the
  /// sub-stepped strings (which outlast a clear of their banks) and what their groups keep of their last
  /// steps, the springs' extensions, the contacts' forces with their histories, and the known efforts given
  /// for the next step. Kept: the constants, the clocks (sample_time()), the counters, and the contacts'
  /// compressions, which are distances the caller has to set (set_contact_compression): one left positive
  /// presses again. Nothing is booked: a caller that keeps books takes energy() first. Only the groups this
  /// cluster holds are stilled (sync_boundaries' rule). For a state that may go unheard, or one that must not
  /// be carried on: a piano that falls asleep, is reset, or holds a number that is not finite. Real-time
  /// safe, O(modes + ports + strings): it writes zeros and adds nothing up. Test: test_cluster_rest.cpp.
  void rest() noexcept BDSM_NONBLOCKING {
    // 1. The banks; the groups with their fast clusters' own banks, strings and contacts.
    for (int b = 0; b < n_banks_; ++b) banks_[static_cast<std::size_t>(b)]->clear();
    for (int g = 0; g < n_groups_; ++g)
      if (groups_[static_cast<std::size_t>(g)]->holder_ == this)
        substep_rest(*groups_[static_cast<std::size_t>(g)]);
    // 2. The host-rate strings' modes, then every boundary onto its host as sync_boundaries() does it. That
    //    would ask each host where its ports are, a sum over the modes for every string: 2.7 ms on the live
    //    board (2026-12-27), of a buffer's 5.3. But the hosts stand still, at 0.
    for (int s = 0; s < n_strings_; ++s)
      if (const StringSlot& ss = strings_[static_cast<std::size_t>(s)]; ss.sub < 0) ss.s->bank_.clear();
    for (int s = 0; s < n_strings_; ++s)
      if (const StringSlot& ss = strings_[static_cast<std::size_t>(s)]; puts_boundary(ss))
        put_boundary(ss, 0.0, 0.0);
    // 3. The springs and the contacts; and nothing waits for the next step.
    for (int j = 0; j < n_junctions_; ++j) junctions_[static_cast<std::size_t>(j)].x = 0.0;
    for (int c = 0; c < n_contacts_; ++c) {
      ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      cs.F_prev = cs.F_prev2 = 0.0;
      cs.state = ContactState{};
      cs.state.compression = cs.d;
      F_[static_cast<std::size_t>(c)] = 0.0;
    }
    for (double& e : bank_ext_) e = 0.0;
    for (double& e : str_ext_) e = 0.0;
    bank_ext_pending_ = string_ext_pending_ = false;
    rates_behind_ = false;
  }

  // =========================================================================================================
  // Per sample: the audio path (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================

  /// Known effort e [N at a point port] for the next step on a bank port (summed if called twice): the
  /// free phase folds it into the bank's free pass, the audit books its work (ext_work), and the apply
  /// phase clears it. On a sub-stepped group's fast cluster (its rigid bodies: add_substep_group) it acts
  /// in every sub-step of the host's next step, as external_string_effort's does. Indices are not checked
  /// (0 <= port < the bank's ports(); a bank initialized anew with more ports needs a prepare() first).
  void external_bank_effort(int bank, int port, double e) noexcept BDSM_NONBLOCKING {
    bank_ext_[bank_row(bank) + static_cast<std::size_t>(port)] += e;
    bank_ext_pending_ = true;  // the live set looks whether it is on a resting hammer
  }
  /// Known effort e for the next step on a string's interior port (summed if called twice), folded into
  /// the string's free pass; its work, the constraint mode's share T e psi_i vbar_b included, is booked in
  /// ext_work. A sub-stepped string (add_substep_string's index here, or the string's own on its group's
  /// fast cluster) takes it in every sub-step of this cluster's next step (its host's, on a fast cluster),
  /// as a host-rate string takes it over its step: its group runs its fast side that step (the idle map
  /// takes no effort), the slow equation's sum_i psi_i <e_i> holds it, and the audit books its work
  /// (ext_work). Indices are not checked (0 <= port < the string's interior ports).
  void external_string_effort(int string, int port, double e) noexcept BDSM_NONBLOCKING {
    str_ext_[static_cast<std::size_t>(string) * kMaxBankPorts + static_cast<std::size_t>(port)] += e;
    string_ext_pending_ = true;
  }

  /// One sample: the phases of the overview's table, in its order. Does nothing but advance
  /// sample_time() (with Audit, leaves an all-zero audit) unless prepare() has succeeded since the last
  /// configuration change. A step whose sample_time() is a multiple of kControlPeriod first applies the
  /// staged host updates (apply_host_updates; with Audit, the audit books their parametric work); if that
  /// fails, the cluster is unprepared and the step does nothing more. Every step advances sample_time().
  /// Real-time safe: no allocation, lock or system call (BDSM_NONBLOCKING). Its cost is the phases': the
  /// banks' and strings' passes over their modes, the host products, and the contact solve while a
  /// contact can close.
  template <bool Audit = false>
  void step() noexcept BDSM_NONBLOCKING {
    // 1. A control tick of the host update service: commit the staged strings before anything reads
    //    their Z (ADR-0002 3.7). Only a tick's update is this step's parametric work.
    if (prepared_ && n_pend_ > 0 && sample_time_ % kControlPeriod == 0) {
      (void)apply_host_updates<Audit>();  // reports this step's sample_time()
      if constexpr (Audit) audit_.parametric_work = last_host_update_.parametric_work;
    } else if constexpr (Audit) {
      audit_.parametric_work = 0.0;
    }
    // 2. The clock counts every call, so host updates land on the same absolute samples whatever the
    //    caller's block size; an unprepared cluster stops here.
    ++sample_time_;
    if (!prepared_) {
      if constexpr (Audit) audit_ = ClusterAudit{};
      return;
    }
    // 3. The live set for this sample: which banks, solver ports and contacts the loops below go through
    //    (cluster_live.hpp). Then the sub-stepped groups: each group's slow record must hold its R0^(K)
    //    before the free phase sums the host rows' free reactions.
    if (rates_behind_) [[unlikely]]
      settle_released();
    if (watches_rows()) live_begin<Audit>();
    if (group_begins_ > 0)
      substep_begin<Audit>();  // the groups' relations (and first runs) into their slow records
    // 4-6. The free phase, the host elimination and the effort solve (the overview's steps 1-6).
    //      failures0, the failure count at the step's start: the passes' host solves and the groups'
    //      commit count one Newton failure per step at most ("Sub-stepping verification: one Newton
    //      failure per step across the passes' host solves").
    free_phase<Audit>();
    host_free_phase();
    const std::uint64_t failures0 = newton_failures_;
    solve_phase();
    // 7. Passes: a group whose contact is live or can close runs again from the solved flow, and the host
    //    is solved again (phases 5 and 6) with the runs' contact forces frozen.
    if (n_groups_ > 0)
      substep_passes<Audit>(failures0);  // passes while a group's contact is live or can close
    // 8-9. Apply every part with the solved efforts; then the groups commit onto the boundaries' solved
    //      step-mean flows.
    apply_phase<Audit>();
    if (n_groups_ > 0) substep_commit<Audit>(failures0);  // idle maps or superposition onto the solved flow
    // 10. Every kControlPeriod-th prepared step: the sleep decisions (ModalBank::control_tick), after
    //     every part has moved.
    if (++tick_ >= kControlPeriod) {
      tick_ = 0;
      // Sleep decisions. A bank that falls asleep zeroes its state and reports its whole
      // energy; under prepare()'s sleep rule that is everything sleep removes from the
      // cluster, so the audit stays exact. String banks are locked and never sleep.
      double discarded = 0.0;
      for (int b = 0; b < n_banks_; ++b) discarded += banks_[static_cast<std::size_t>(b)]->control_tick();
      for (int s = 0; s < n_strings_; ++s)
        if (strings_[static_cast<std::size_t>(s)].sub < 0)  // a group string's bank is its fast cluster's
          discarded += strings_[static_cast<std::size_t>(s)].s->bank().control_tick();
      if constexpr (Audit) audit_.dissipated += discarded;
    }
  }

  // =========================================================================================================
  // The job path: an executor bound, jobs run on it (cluster_job.hpp defines these; ADR-0003 4, 5)
  // =========================================================================================================
  // Off the audio thread: bind_executor, unbind_executor, quiesce. On the audio thread, inside the
  // executor's block: run_job; between jobs (at a tick, say): set_job_preference. The overview's "The
  // job path" says what a job is and who quiesces.

  /// Bind `executor`: this cluster's jobs (run_job) run on it with wait policy Wait (the executor's own:
  /// a pool exports `using Wait`; SerialSync needs an executor of one participant) and call `hooks`
  /// (NoJobHooks, job_plan.hpp, by default: none) around each sample. It quiesces the executor bound
  /// before, zeroes the protocol's claim, release and captured words (a new executor's generations start
  /// again), and stores the job function for Wait and the driver for both values of Audit. Off the
  /// audio thread (it blocks while the previous executor quiesces); never while run_job runs.
  ///
  /// Refused, changing nothing: invalid_argument on a sub-stepped group's fast cluster (its host steps
  /// it), for an executor whose max_participants() exceeds Capacity::max_participants (every executor
  /// when it is 0), for a hooks type given no hooks (null), for hooks with a trailing output unit
  /// (TrailingJobHooks) on a cluster without one (Capacity::trailing_units 0: their outputs would never
  /// be made), for a topology that uses one part twice (the overview's "The job path"), for a cluster in a
  /// job of several clusters, which has that job's executor (MultiClusterJob), and for
  /// SerialSync on an executor of more than one participant; not_ready if the cluster is not
  /// initialized(), or (debug builds) if a worker of the executor bound before is still inside a job
  /// function after its quiesce(). Hooks that name a trailing output unit's member and do not have both as
  /// TrailingJobHooks asks do not compile (TrailsAsDocumented). Binding again (the same executor or another)
  /// is allowed. init() unbinds: bind again after it. The executor and the hooks must outlive the binding
  /// (unbind_executor, init(), or the cluster's destruction). Tests: test_cluster_plan.cpp's "bind_executor
  /// refuses as documented, changing nothing" and the binding fuzz ("binding fuzz: refusals as documented,
  /// otherwise the serial twin's bits", with threads too).
  template <rt::WaitPolicy Wait, class Hooks = NoJobHooks>
  Status bind_executor(rt::Executor& executor, Hooks* hooks = nullptr) noexcept;
  /// Forget the bound executor after its quiesce() (run_job then refuses, not_ready); nothing when
  /// unbound. A cluster in a job of several clusters leaves it instead, and the job is dissolved
  /// (MultiClusterJob::dissolve). Off the audio thread. The plan stays built.
  void unbind_executor() noexcept;
  /// The bound executor's quiesce(): on return no worker of it is inside a job function; nothing when
  /// unbound. In a job of several clusters, that job's executor's. Blocking, off the audio thread, never
  /// while run_job runs. Whoever frees, resets or carves again an arena a bound cluster was carved from calls
  /// it first.
  void quiesce() noexcept {
    job_.quiesce();
    if (multi_job_ != nullptr) multi_job_->quiesce();
  }
  /// An executor is bound (bind_executor, since the last init(), unbind_executor or failed binding).
  [[nodiscard]] bool executor_bound() const noexcept { return job_.bound(); }
  /// An executor is bound with `hooks` as its hooks (bind_executor's argument; null for NoJobHooks): an
  /// assembly runs its process() through jobs only when its own hooks are the bound ones, since a job
  /// with other hooks would skip the assembly's per-sample work (assembly_process.hpp).
  [[nodiscard]] bool executor_bound_with(const void* hooks) const noexcept {
    return job_.bound() && job_hooks_ == hooks;
  }
  /// The cluster is a member of a job of several clusters (MultiClusterJob::add_cluster, add_whole).
  [[nodiscard]] bool in_multi_cluster_job() const noexcept { return multi_job_ != nullptr; }
  /// It is stepped per sample in one, with `hooks` as its hooks (add_cluster's argument): an assembly checks
  /// that its own are the ones the job calls (BridgeKey::joined).
  [[nodiscard]] bool joined_with(const void* hooks) const noexcept {
    return multi_job_ != nullptr && job_drive_ != nullptr && job_hooks_ == hooks;
  }
  /// The capacity the last successful init() carved (zeros when not initialized()).
  [[nodiscard]] const Capacity& capacity() const noexcept { return cap_; }
  /// Samples left before the cluster's next control tick, 1 .. kControlPeriod: the most one of its jobs may
  /// run (sample_time() may be negative: 2^64 is a multiple of kControlPeriod, so the unsigned clock keeps
  /// its place in the period).
  [[nodiscard]] int samples_to_tick() const noexcept BDSM_NONBLOCKING {
    return kControlPeriod - static_cast<int>(static_cast<std::uint64_t>(sample_time_) % kControlPeriod);
  }
  /// Capacity::max_participants: the most participants a job of this cluster may run with.
  [[nodiscard]] int participant_bound() const noexcept { return cap_.max_participants; }

  /// One job: `samples` samples, as many calls of step<Audit>() with the bound hooks around each, run on
  /// the bound executor with at most `participants` participants; the caller is participant 0 and runs
  /// the serial steps (the audio thread, inside the executor's block), every participant claims units
  /// (cluster_job.hpp's schedule). Before each sample's step the job adds that sample's
  /// staged inputs (stage_bank_effort and the rest), as the per-step calls made before step() would;
  /// the log is empty once the job has run. Returns when the samples are done. A job's samples are all
  /// audited or all plain: split a run where Audit changes.
  ///
  /// Refused, running nothing and keeping the staged inputs: invalid_argument on a sub-stepped group's
  /// fast cluster, for samples < 1 or more than are left before the next control tick (sample_time() a
  /// multiple of kControlPeriod: a job never crosses one), for an input staged at a sample the job does
  /// not reach (sample >= samples), and for participants outside 1 .. min(the bound, the executor's
  /// maximum); not_ready when unbound (a cluster in a job of several clusters is: MultiClusterJob::run_job
  /// runs it), from inside one of its own jobs (a hook), and whatever the executor refuses (a call outside a
  /// block). On an unprepared cluster each sample does what step()
  /// does there (only the clock, the inputs into their rows and, with Audit, a zeroed audit) with the
  /// hooks around it. Real-time safe (BDSM_NONBLOCKING). Tests: test_cluster_plan.cpp's "a job gives the
  /// serial step's bits at every participant count and audit pattern"; test_cluster_job.cpp.
  template <bool Audit = false>
  Status run_job(int samples, int participants) noexcept BDSM_NONBLOCKING;
  /// The last job's fault: invalid_argument if its driver broke the plan's bounds (rt::JobPlan's
  /// last_fault: never, for a plan prepare() built), else ok.
  [[nodiscard]] Status last_job_fault() const noexcept { return job_.last_fault(); }
  /// The job's plan as the last successful prepare() built it (job_plan.hpp): its rows, units, pieces,
  /// the banks' roles and ranges, and the cost estimates. Read off the audio thread, or between jobs.
  [[nodiscard]] const ClusterPlan& job_plan() const noexcept { return plan_; }
  /// Entry i of table t's preference map for jobs of cap `cap`: the order in which participants try
  /// its units, participant p's own first (rt::JobPlan::preference); ~0 out of range or with no plan.
  [[nodiscard]] std::uint32_t job_preference(JobTable t, int cap, std::uint32_t i) const noexcept {
    return job_.preference(0, static_cast<std::uint32_t>(t), cap, i);
  }
  /// Replace table t's preferred owners for jobs of cap `cap` (LPT on new cost estimates, when sleep
  /// or dampers change them): `order` a permutation of the table's units, participant p's share
  /// order[starts[p], starts[p + 1]). Changes no bit, only who tries which unit first. Between jobs
  /// (at any tick): real-time safe, O(units + cap). invalid_argument, changing nothing, for a cap
  /// outside 1 .. the bound, a unit missing or repeated, shares out of order, or no plan
  /// (rt::JobPlan::set_preference). A re-prepare() resets every map to LPT's.
  Status set_job_preference(JobTable t, int cap, std::span<const std::uint32_t> order,
                            std::span<const std::uint32_t> starts) noexcept BDSM_NONBLOCKING {
    return job_.set_preference(0, static_cast<std::uint32_t>(t), cap, order, starts);
  }
  /// Ask for bank `bank`'s passes, in this cluster's jobs, to be split into `mode_ranges` mode ranges and
  /// `port_ranges` port ranges (job_plan.hpp's "A split bank"; ADR-0003 4.3's L0): units that participants
  /// share, where a whole bank's free pass is one unit and its apply runs on the driver. 1 and 1 (every
  /// bank's after init()): not split. The split takes effect at the next prepare(), which builds the
  /// plan; until then jobs run the plan they had, and the serial step reads none of it (its bits are
  /// the same, split or not, Level 0). prepare() splits only a host bank on ModalBank's generic path (more
  /// than four ports: a board), into min(mode_ranges, its modes) and min(port_ranges, its ports) ranges
  /// cut evenly; any other bank keeps its place (job_plan().bank(b).role says which it took). An audited
  /// job runs a split bank's apply whole on the driver. Plan time; kept until the next init().
  ///
  /// Refused, changing nothing: invalid_argument on a sub-stepped group's fast cluster (its host's job
  /// steps it), for a bank index out of range or a count below 1; not_ready if the cluster is not
  /// initialized(); out_of_memory when the splits asked of every bank and string would pass the capacity's
  /// room (each split part's mode ranges summed against Capacity::mode_ranges, its port ranges against
  /// Capacity::port_ranges; a capacity with no job path, max_participants 0, has none). Tests:
  /// test_cluster_plan.cpp's "set_bank_ranges refuses as documented, changing nothing" and "a split
  /// board's ranges partition its modes and ports, the asked split clamped".
  Status set_bank_ranges(int bank, int mode_ranges, int port_ranges) noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;
    if (!initialized_) return Status::not_ready;
    if (bank < 0 || bank >= n_banks_ || mode_ranges < 1 || port_ranges < 1) return Status::invalid_argument;
    return plan_.ask_ranges(bank, mode_ranges, port_ranges) ? Status::ok : Status::out_of_memory;
  }
  /// Ask for string `string`, in this cluster's jobs, to be a unit of its own (`unit` true) or no longer
  /// (false, every string's after init()): its host row then takes the strings form (job_plan.hpp's "The
  /// strings form"; ADR-0003 15.4), a unit per host-rate string of the row for the passes over its modes
  /// and two that fold the row's sums, for an instrument whose rows are long. A row is in that form while any
  /// of its strings asks it. A string on no row is then a unit of its own instead of joining its neighbours'.
  /// It takes effect at the next prepare(), as set_bank_ranges does, and changes no bit (Level 0). Plan time;
  /// kept until the next init().
  ///
  /// Refused, changing nothing: invalid_argument on a sub-stepped group's fast cluster (its host's job
  /// steps it), for a string index out of range and for a sub-stepped string (its group moves its modes);
  /// not_ready if the cluster is not initialized(); out_of_memory for a capacity with no room for any
  /// (Capacity::string_units 0, or no job path). How many the asked rows make is prepare()'s to say, which
  /// then returns out_of_memory. Tests: test_cluster_plan.cpp's "set_string_units and set_string_ranges
  /// refuse as documented, changing nothing" and "strings as units: a row in the strings form, its folds,
  /// its strings' units".
  Status set_string_units(int string, bool unit) noexcept {
    if (const Status st = splittable_string(string); st != Status::ok) return st;
    return plan_.ask_string_unit(string, unit) ? Status::ok : Status::out_of_memory;
  }
  /// Ask for string `string`'s passes, in this cluster's jobs, to be split into `mode_ranges` mode ranges
  /// and `port_ranges` port ranges (job_plan.hpp's "A split string"; ADR-0003 4.3's note of 2026-12-21, item
  /// (e)): units that participants share, for a string of hundreds of modes. 1 and 1 (every string's after
  /// init()): not split. A split string's row is in the strings form (set_string_units). prepare() cuts the
  /// ranges evenly, the mode ranges between whole blocks of the string's kernels, at most as many as it has
  /// blocks (its modes, with more than four bank ports) and ports; a string whose bank holds one-port
  /// elements stays whole, a unit of its own (job_plan().string(s).role says what each string is). An audited
  /// job runs a split string's modal pass whole in one unit. It changes no bit (Level 0). Plan time; kept
  /// until the next init().
  ///
  /// Refused, changing nothing: as set_string_units refuses, also for a count below 1; out_of_memory also
  /// when the splits asked of every bank and string would pass the capacity's room (set_bank_ranges). Tests:
  /// test_cluster_plan.cpp's "set_string_units and set_string_ranges refuse as documented, changing nothing"
  /// and "a split string's ranges partition its slots on whole blocks and its ports, the asked split
  /// clamped".
  Status set_string_ranges(int string, int mode_ranges, int port_ranges) noexcept {
    if (const Status st = splittable_string(string); st != Status::ok) return st;
    if (mode_ranges < 1 || port_ranges < 1) return Status::invalid_argument;
    return plan_.ask_string_ranges(string, mode_ranges, port_ranges) ? Status::ok : Status::out_of_memory;
  }
  /// The input log's capacity (Capacity::input_log, or its default): the known efforts one job may stage.
  [[nodiscard]] std::size_t input_log_capacity() const noexcept { return plan_.log_capacity(); }

  // -- The job's inputs: known efforts staged for its samples -----------------------------------------------
  // A job runs up to a control period's samples in one call, so the known efforts of its later samples cannot
  // be added before each sample's step as the per-step calls (external_bank_effort, external_string_effort)
  // are. They are staged here, each with the job's sample it acts in, into the input log (job_plan.hpp's
  // JobInput; Capacity::input_log entries), and the job's driver adds each at its sample, before the sample's
  // step, with the per-step call itself (ADR-0003 4.8): so the efforts sum as the per-step calls sum them, in
  // the order they were staged, and a -0.0 or a NaN lands as it does today. The efforts on a sub-stepped
  // group's fast cluster (a hammer's bank, a group string's interior port: the stability fuzz, test_fuzz.cpp,
  // puts per-sample efforts there) are staged through its host, since the host steps the fast cluster inside
  // its own step: the driver adds them to the fast cluster's rows before the groups begin, as a caller's
  // per-step calls on the fast cluster land before the host's step(). Inputs are staged in sample order (a
  // sample before the last staged one is refused), between jobs, on the audio thread; run_job consumes them.
  // Per-step calls made before run_job still act at the job's first sample, before its staged inputs. step()
  // reads and clears nothing of the log. An effort is dropped if by its sample its row is gone (a bank or a
  // string initialized again with fewer ports since it was staged, a group's fast cluster with fewer parts),
  // or its group is no longer this cluster's (a prepare() that failed gave it back to its client), whatever
  // rows the group's fast cluster has.
  //
  // Each staging call refuses, staging nothing: invalid_argument on a sub-stepped group's fast cluster
  // (its host stages for it) and on a cluster that a job of several steps whole (MultiClusterJob::add_whole:
  // no driver reads its log), for a sample outside 0 .. kControlPeriod - 1 or before the last staged
  // input's, and for an index out of range (a bank, its port below the bank's ports() and within the room
  // of its row, which a bank initialized anew may have outgrown; a string, its port below the string's
  // interior ports; a group); not_ready from inside a job (a hook: the running
  // job reads the log), and for a fast target, a group this cluster does not hold (add_substep_group's
  // "Holding."); out_of_memory when the log is full (or carved empty: Capacity::max_participants 0).
  // Real-time safe, O(1). Tests: test_cluster_job.cpp; on a cluster stepped whole, test_multi_cluster.cpp.

  /// Stage known effort e [N at a point port] on bank `bank`'s port `port` for sample `sample` of the
  /// next job: there it is added as external_bank_effort(bank, port, e) adds it (the section comment).
  Status stage_bank_effort(int sample, int bank, int port, double e) noexcept BDSM_NONBLOCKING;
  /// Stage known effort e on string `string`'s interior port `port` for sample `sample` of the next job:
  /// there it is added as external_string_effort(string, port, e) adds it (the section comment).
  Status stage_string_effort(int sample, int string, int port, double e) noexcept BDSM_NONBLOCKING;
  /// Stage known effort e on bank `bank`'s port `port` of group `group`'s fast cluster (its own bank
  /// index), for sample `sample` of the next job: added there as the fast cluster's
  /// external_bank_effort adds it, so it acts in every sub-step of that host step.
  Status stage_fast_bank_effort(int group, int sample, int bank, int port,
                                double e) noexcept BDSM_NONBLOCKING;
  /// Stage known effort e on string `string`'s interior port `port` of group `group`'s fast cluster (its
  /// own string index), for sample `sample` of the next job: added there as the fast cluster's
  /// external_string_effort adds it.
  Status stage_fast_string_effort(int group, int sample, int string, int port,
                                  double e) noexcept BDSM_NONBLOCKING;
  /// Inputs staged for the next job.
  [[nodiscard]] std::size_t staged_inputs() const noexcept { return plan_.inputs().size(); }
  /// Withdraw every staged input. not_ready from inside a job (a hook), else ok.
  Status drop_staged_inputs() noexcept BDSM_NONBLOCKING {
    if (job_running_) return Status::not_ready;
    plan_.clear_inputs();
    return Status::ok;
  }

  // =========================================================================================================
  // Audits and reporting: queries (any time; indices not checked)
  // =========================================================================================================

  // -- The step's state, the audit and the contacts ---------------------------------------------------------

  /// prepare() has succeeded since the last configuration change, and no host update failed since.
  [[nodiscard]] bool prepared() const noexcept { return prepared_; }
  /// The sample rate fs [Hz] init set; the step is T = 1/fs.
  [[nodiscard]] double fs() const noexcept { return fs_; }
  /// The last audited step's record (step<true>; ClusterAudit says what each field holds).
  [[nodiscard]] const ClusterAudit& last_audit() const noexcept { return audit_; }
  /// Contacts added (add_contact).
  [[nodiscard]] int contacts() const noexcept { return n_contacts_; }
  /// Contact c's telemetry of the last step (ContactState).
  ///
  /// On a sub-stepped key's fast cluster after a quiet step (cluster_quiet.hpp) the rate is formed here, from
  /// the strings as they are now. So ask again after each step (a reference kept from an earlier one holds
  /// that one's rate), and before a string is changed or moved by hand: after it the rate is that of the
  /// string as it then is (cluster_quiet.hpp, "What is left behind", lists what changes it). A string must
  /// not be gone; one that was initialized again without memory, or without the contact's port, leaves the
  /// rate of an earlier step. (It writes what it forms: like every call here, from one thread at a time.)
  [[nodiscard]] const ContactState& contact_state(int c) const noexcept BDSM_NONBLOCKING {
    ContactState& state = contacts_[static_cast<std::size_t>(c)].state;
    if (rates_behind_ && end_rate_at_hand(c)) [[unlikely]]
      state.rate = end_rate(c);
    return state;
  }
  /// Contact c's law (add_contact, set_contact_law).
  [[nodiscard]] const ContactLaw& contact_law(int c) const noexcept {
    return contacts_[static_cast<std::size_t>(c)].law;
  }
  /// Steps whose contact solve failed since init, at most one per step (ADR-0001 5.4): the joint residual
  /// missed its tolerance and the forces are a fallback's, or a sub-stepped group still missed after its
  /// passes or its fast solve fell back. The per-step balance test (T3) requires zero.
  [[nodiscard]] std::uint64_t newton_failures() const noexcept { return newton_failures_; }
  /// Sub-stepped groups added since init (add_substep_group), for telemetry.
  [[nodiscard]] int substep_groups() const noexcept { return n_groups_; }
  /// Whether this cluster is a sub-stepped group's fast cluster that its host holds (from the host's
  /// prepare() until its init(), or a prepare() that fails because this cluster's own refuses:
  /// add_substep_group), so that its configuration calls refuse.
  [[nodiscard]] bool owned_by_host() const noexcept { return owner_ != nullptr; }
  /// Group g, for telemetry (its counters, runs and records: substep.hpp).
  [[nodiscard]] const SubstepGroup<T>& substep_group(int g) const noexcept {
    return *groups_[static_cast<std::size_t>(g)];
  }
  /// Host solves the last step took: 1 without passes, 0 in a cluster without groups (ADR-0002 6.5).
  /// At most P_max = 4, plus one for each group first found able to close at the 4th solve or a later
  /// one (ADR-0002 6.10; ADR-0001 1, as amended). Test: "Sub-stepping review: host solves per step at
  /// most P_max".
  [[nodiscard]] int substep_last_solves() const noexcept { return last_solves_; }
  /// The most host solves any step has taken since init (substep_last_solves).
  [[nodiscard]] int substep_max_solves() const noexcept { return max_solves_; }
  /// String s is a sub-stepped string (add_substep_string).
  [[nodiscard]] bool substepped(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)].sub >= 0;
  }
  /// Newton iterations of the contact solve since init, scalar and joint: a diagnostic.
  [[nodiscard]] std::uint64_t newton_iterations() const noexcept { return newton_iterations_; }
  /// Contact-law evaluations (force, elastic or potential) the contact solve has made since init, a
  /// diagnostic of its worst case per sample (ADR-0001 5.4): at most 29 in a step with one contact, and
  /// 139 C + 16 R + 448 with C >= 2 contacts, R of them held by rigid junctions. Test: "the contact
  /// solve's law evaluations per sample stay within their bound".
  [[nodiscard]] std::uint64_t contact_law_evaluations() const noexcept { return law_evaluations_; }
  /// Steps whose multi-contact solve failed (each also counts in newton_failures), by the fallback force
  /// they took (ADR-0001 5.4): contact_fallback_sweeps, the Gauss-Seidel sweeps' forces;
  /// contact_freezes, the freeze force; contact_glues, the glue force (all three passive within the
  /// fallback's check); contact_unverified, the candidate whose worst contact did the least negative
  /// work, when no candidate passed the check. A failed step with one live contact takes its scalar
  /// solve's passive force and counts in none of these.
  [[nodiscard]] std::uint64_t contact_fallback_sweeps() const noexcept { return contact_sweeps_; }
  /// contact_freezes: the steps that took the freeze force (above).
  [[nodiscard]] std::uint64_t contact_freezes() const noexcept { return contact_freezes_; }
  /// contact_glues: the steps that took the glue force (above).
  [[nodiscard]] std::uint64_t contact_glues() const noexcept { return contact_glues_; }
  /// contact_unverified: the steps that took the unverified candidate (above).
  [[nodiscard]] std::uint64_t contact_unverified() const noexcept { return contact_unverified_; }
  /// Testing aid: cap the freeze's principal pivots at `pivots` instead of 2 n^2 + 8 over its n free
  /// contacts (a negative value restores that). With 0, every freeze that needs a pivot fails and the
  /// glue follows. Not reset by init.
  void set_freeze_pivot_limit(int pivots) noexcept { freeze_pivot_limit_ = pivots; }
  /// Testing aid: cap every scalar contact solve, and each stage of its retry, at `iterations` iterations
  /// (a value <= 0 restores kScalarIterations and kRetryIterations). A small cap makes single-contact
  /// steps miss and take the scalar solve's passive force, which with the retries only rare physical
  /// scenes reach (milligram bodies bouncing on walls of meganewtons at 1 mm). Not reset by init.
  void set_scalar_iteration_limit(int iterations) noexcept { scalar_iteration_limit_ = iterations; }

  // -- The live set (ADR-0003 4.4; cluster_live.hpp) --------------------------------------------------------

  /// How the step uses its live set (set_live_set). Every choice gives the same bits (Level 0), as long as
  /// nobody else steps the cluster's parts (cluster_live.hpp's "Whose parts").
  enum class LiveSet : std::uint8_t {
    off,     ///< no key ever leaves it: the loops go over every bank, port and contact; and no sub-stepped
             ///< group is quiet
    on,      ///< the loops go over the live set alone, and the groups that can be are quiet (the default)
    shadow,  ///< the set is kept as with `on`, but the loops go over everything: its bound against the full
             ///< solve (no group is quiet)
  };
  /// The exact can-close test beside the live set's bound, and beside the quiet groups' certificates
  /// (set_live_check).
  enum class LiveCheck : std::uint8_t {
    off,    ///< not run
    count,  ///< run at every solve and every joint residual; a disagreement is counted (live_disagreements)
    trap,   ///< as count, then the program stops: what a debug build does by default
  };
  /// Testing aid: whether contacts that provably cannot close leave the step's loops. Takes effect at the
  /// next step. Not reset by init. Real-time safe. Test: test_live_set.cpp ("on" against "off", bit for bit).
  void set_live_set(LiveSet m) noexcept BDSM_NONBLOCKING { live_mode_ = m; }
  /// Testing aid: whether every solve also runs the exact can-close test on every contact outside the live
  /// set (ADR-0003 7.4's "Active lists"). By default `trap` in a debug build (NDEBUG not defined) and `off`
  /// otherwise. Not reset by init. Real-time safe but for the trap.
  void set_live_check(LiveCheck c) noexcept BDSM_NONBLOCKING { live_check_ = c; }
  /// Whether contact c is in the live set. False: it cannot close, and its key's hammer rests; then its
  /// telemetry's free_increment and half_T_b are of the last step that posed its scalar problem, an older
  /// one. (So they are just after a prepare() too, which takes every contact back but computes nothing.)
  [[nodiscard]] bool contact_live(int c) const noexcept {
    const int k = key_of_contact_[static_cast<std::size_t>(c)];
    return k < 0 || !live_keys_[static_cast<std::size_t>(k)].idle;
  }
  /// The keys the live set may leave out when their hammers rest, as the last prepare() found them: hammers
  /// of one mode off the host rows, whose every contact is on strings of its own or on a wall
  /// (cluster_live.hpp's "Which keys may leave").
  [[nodiscard]] int live_set_keys() const noexcept { return n_live_keys_; }
  /// Of those, the keys outside the live set now.
  [[nodiscard]] int idle_keys() const noexcept { return n_idle_keys_; }
  /// Keys that came back into the live set since init because of a step's own motion or forces (the rows
  /// moved further than their certificate allowed), in the middle of a solve or before it: telemetry.
  [[nodiscard]] std::uint64_t live_recalls() const noexcept { return live_recalls_; }
  /// Contacts outside the live set that the exact test found able to close, or whose start rate was not the
  /// last end rate, and quiet groups that the predicate did, since init (set_live_check): 0, or a bound is
  /// wrong.
  [[nodiscard]] std::uint64_t live_disagreements() const noexcept { return live_disagreements_; }
  /// Testing aid, between a step and the next: fills in what the last solve did not compute for the contacts
  /// outside the live set (their ports' phi, and free_increment and half_T_b of their telemetry) as the loops
  /// over every contact leave it, from the terms the step still holds; and what the quiet groups' steps left
  /// behind (quiet_settle). So a comparison with a step that has no live set needs no exceptions. Changes
  /// nothing a step reads.
  void complete_idle_contacts() noexcept BDSM_NONBLOCKING;

  // -- Junctions, solver ports and strings ------------------------------------------------------------------

  /// Junction j's force lambda of the last step [N]: its ports took e = -coeff lambda.
  [[nodiscard]] double junction_force(int j) const noexcept { return lambda_[static_cast<std::size_t>(j)]; }
  /// A spring-damper's extension x [m] after the last step (0 for a rigid join).
  [[nodiscard]] double junction_extension(int j) const noexcept {
    return junctions_[static_cast<std::size_t>(j)].x;
  }
  /// Solver port p's flow at the end of the last step [m/s at a point port] (f_end_).
  [[nodiscard]] double port_flow(int p) const noexcept { return f_end_[static_cast<std::size_t>(p)]; }
  /// Effective instantaneous admittance between two solver ports (after the strings' elimination), the
  /// end-flow change of p per unit effort at q [m/(N s) between point ports], evaluated from M Y_H on
  /// demand (Yc), O(1). On a sub-stepped group's fast cluster a string's dashpot enters it as the group's
  /// committed record holds it (string_y).
  [[nodiscard]] double effective_admittance(int p, int q) const noexcept { return Yc(p, q); }
  /// Force the host exerted on string s's boundary during the last step (Rbar, the step mean [N]); the
  /// string pushed back with -Rbar, so the host port received -w Rbar. For an unattached string it is
  /// the force from the fixed support.
  [[nodiscard]] double string_reaction(int s) const noexcept {
    return strings_[static_cast<std::size_t>(s)].reaction;
  }

  // -- The host elimination, for tests ----------------------------------------------------------------------
  // Testing aids: the host elimination (ADR-0001 3.4, ADR-0002 4.5) in the host-row index space,
  // 0 .. host_ports() - 1, where each host bank's rows are a block of consecutive indices: first the
  // rows that carry strings (host_Z > 0), then those with Z = 0, each in bank-port order
  // (host_bank_port). host_MY(a, b) is M Y_H, host_Y(a, b) Y_H and host_Z(a) Z_H from the last prepare()
  // or host update (zero across hosts); host_M(a, b) is M = (I + Y_H Z_H)^-1 = I - (M Y_H) Z_H, which the
  // cluster never stores; host_row(a) the last step's vectors at index a. Tests pin the elimination's
  // arithmetic with them (column_update; "the host elimination adds each row's terms in the documented
  // order and rounding").

  /// The last step's elimination vectors at one host row (host_row).
  struct HostRow {
    double rhs = 0.0;     ///< f_free - f at the host port [m/s]
    double r0h = 0.0;     ///< R0H: the free reactions w R0 of the strings on it, summed [N]
    double ge = 0.0;      ///< solver efforts on it (a port's own, or -w G e through a string) [N]
    double delta0 = 0.0;  ///< (M rhs - MY R0H) at this row [m/s]
    double delta = 0.0;   ///< (delta0 + MY ge) at this row: its velocity change [m/s]
  };
  /// Host rows over every host, from the last prepare() or rebuild.
  [[nodiscard]] int host_ports() const noexcept { return n_hport_; }
  /// M(a, b) = (I + Y_H Z_H)^-1, formed on demand from the stored M Y_H [1].
  [[nodiscard]] double host_M(int a, int b) const noexcept {
    return fmadd(-MY_[hh(a, b)], ZH_[static_cast<std::size_t>(b)], a == b ? 1.0 : 0.0);
  }
  /// (M Y_H)(a, b) [m/(N s)]: symmetric to the bit, zero across hosts.
  [[nodiscard]] double host_MY(int a, int b) const noexcept { return MY_[hh(a, b)]; }
  /// Y_H(a, b), the host bank's Y0 between the rows' bank ports [m/(N s)].
  [[nodiscard]] double host_Y(int a, int b) const noexcept { return YH_[hh(a, b)]; }
  /// Z_H(a) = sum over the row's strings of w^2 Z [kg/s] (0 on a row with no loaded string).
  [[nodiscard]] double host_Z(int a) const noexcept { return ZH_[static_cast<std::size_t>(a)]; }
  /// The bank port of host row a.
  [[nodiscard]] int host_bank_port(int a) const noexcept {
    return host_port_list_[static_cast<std::size_t>(a)];
  }
  /// All of the effort that port `port` of bank `bank` took in the last step [N]: known ones, contacts',
  /// junctions' and strings'.
  [[nodiscard]] double port_effort(int bank, int port) const noexcept BDSM_NONBLOCKING {
    return bank_eff_[bank_row(bank) + static_cast<std::size_t>(port)];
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
  /// the host blocks. 0: every block is to the bit what refresh_hosts() would build, unless a host bank's
  /// table has changed since.
  [[nodiscard]] int host_updates() const noexcept BDSM_NONBLOCKING {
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
  /// The last step's vectors at host row a (HostRow).
  [[nodiscard]] HostRow host_row(int a) const noexcept {
    const auto i = static_cast<std::size_t>(a);
    return {rhs_h_[i], R0H_[i], ge_[i], delta0_[i], delta_[i]};
  }

#if !defined(BDSM_EMBEDDED)
  /// Human-readable topology (debugging only; allocates; not in BDSM_EMBEDDED builds).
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

  // -- Energy -----------------------------------------------------------------------------------------------

  /// Total stored energy [J], summed in double: banks, strings (with their boundary terms), the
  /// sub-stepped groups this cluster holds (add_substep_group: all of them once it is prepared; H_s at the
  /// host node, ADR-0002 6.2), springs (k x^2 / 2) and contacts (their potentials V(d)). Each step changes
  /// it by ext_work - dissipated + parametric_work (ClusterAudit). O(modes); not part of the step.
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
  // =========================================================================================================
  // Internals: the storage size, the slots and their flags
  // =========================================================================================================

  // ClusterTestAccess reads the per-sample vectors and the slots for the records of T21, the
  // thread-count invariance test (ADR-0003 7.3).
  friend struct ClusterTestAccess;
  // A job of several clusters runs its members' drivers and units (multi_cluster_job.hpp).
  friend class MultiClusterJob<T>;
  // The same strings and bridge in blocks of samples (cluster_blocks.hpp): it takes the state over at a
  // block's edge and gives it back.
  template <class U, class Body, int B>
  friend class ClusterBlocks;

  // -- Storage size (capacity_fits, required_bytes) ---------------------------------------------------------

  /// A sum of arena byte counts that stops (ok false) once a count, a product of counts, a byte count or
  /// the sum would pass limit (constexpr: capacity_fits and required_bytes run at compile time too).
  struct ByteSum {
    std::size_t limit = 0;  ///< the largest byte count the target's std::size_t holds
    std::size_t total = 0;  ///< the bytes counted so far
    bool ok = true;         ///< nothing has passed limit
    /// `times` blocks of a * b objects of U, each rounded up to the arena's alignment (Arena::bytes_for),
    /// refusing a product or a sum that would pass limit.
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

  /// Everything init carves for capacity c, in its order, counted against size_max: the counts' checks,
  /// then one add per allocation of init (keep the two in step: required_bytes is exact).
  static constexpr ByteSum storage_bytes(const Capacity& c, std::size_t size_max) noexcept {
    ByteSum s{size_max, 0, size_max >= Arena::kAlign};
    if (c.banks < 0 || c.strings < 0 || c.ports < 0 || c.junctions < 0 || c.contacts < 0 || c.terms < 0 ||
        c.host_ports < 0 || c.substep_groups < 0 || c.wide_ports < 0 || c.banks > kMaxOwners ||
        c.strings > kMaxOwners || c.wide_ports > kMaxWidePorts) {
      s.ok = false;
      return s;
    }
    // The job path's counts: the participant bound within the protocol's sanity limit, the others
    // non-negative (the log's -1 its default); with a bound, every table's units within the protocol's
    // per-table limit (rt::JobPlan::validate refuses more), which also bounds the job plan's bytes well
    // inside std::size_t.
    if (c.max_participants < 0 || c.max_participants > rt::JobPlan::kMaxParticipants || c.input_log < -1 ||
        c.mode_ranges < 0 || c.port_ranges < 0 || c.string_units < 0 || c.trailing_units < 0 ||
        c.trailing_units > 1 || c.participant_scratch < 0 ||
        (c.max_participants > 0 && ClusterPlan::max_table_units(plan_sizes(c)) > rt::JobPlan::kMaxEntries)) {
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
    s.template add<int>(B, 1, 2);                 // where each bank's rows start, and their room
    s.template add<double>(bank_slots(c), 1, 2);  // bank ext, bank efforts
    s.template add<double>(S, bp, 2);             // string ext, string efforts
    s.template add<double>(J, J);                 // A (factored)
    s.template add<double>(C, J, 2);              // W, K
    s.template add<double>(C, C);                 // B
    s.template add<double>(H, H, 2);              // Y_H, MY blocks
    s.template add<double>(H, 1, 7);              // Z_H, host scratch, rhs, R0H, Delta0, Delta, ge
    s.template add<double>(P, 1, 4);              // phi, f_start, f_end, e_S
    s.template add<double>(J, 1, 3);              // lambda, rhs, frel
    s.template add<double>(C, 1, 4);              // F, a, dd_free, scratch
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
    s.template add<double>(most_bank_ports(c));  // build_hosts: a bank's ports, their Z and their rows
    s.template add<int>(most_bank_ports(c));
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
    // The live set: the identity list and the lists of banks, ports and contacts, the key of each, the keys,
    // their contacts, the contacts' terms and what the bound reads of them.
    s.template add<int>(max4(B, P, C, 0));
    s.template add<int>(B);
    s.template add<int>(P);
    s.template add<int>(C);  // solo_
    s.template add<int>(C);
    s.template add<int>(B);
    s.template add<int>(P);
    s.template add<int>(C);
    s.template add<LiveKey>(B < C ? B : C);
    s.template add<LiveContact>(C);
    s.template add<LiveTerm>(static_cast<std::size_t>(c.terms));
    s.template add<LiveReach>(static_cast<std::size_t>(c.terms));
    s.template add<int>(static_cast<std::size_t>(c.substep_groups));
    // The job path (job_plan.hpp): the plan's records, the job plan's block, the participants'
    // scratch and the input log; nothing without a participant bound.
    if (c.max_participants > 0) ClusterPlan::count(s, plan_sizes(c));
    return s;
  }

  /// The counts the job's memory is carved for (ClusterPlan::Sizes), from capacity c, whose job-path
  /// fields are valid (storage_bytes checks them first): a row unit per host row and per string; a
  /// piece per string; a place per bank, per string and per group; the ranges' and the string units' room;
  /// the input log's default when it is -1.
  static constexpr ClusterPlan::Sizes plan_sizes(const Capacity& c) noexcept {
    ClusterPlan::Sizes z;
    const auto B = static_cast<std::size_t>(c.banks);
    const auto S = static_cast<std::size_t>(c.strings);
    const auto G = static_cast<std::size_t>(c.substep_groups);
    z.participants = static_cast<std::size_t>(c.max_participants);
    z.rows = static_cast<std::size_t>(c.host_ports);
    z.strings = S;
    z.banks = B;
    z.parts = B + S;
    z.units = static_cast<std::size_t>(c.host_ports) + S;
    z.mode_ranges = static_cast<std::size_t>(c.mode_ranges);
    z.port_ranges = static_cast<std::size_t>(c.port_ranges);
    z.string_units = static_cast<std::size_t>(c.string_units);
    z.trailing = static_cast<std::size_t>(c.trailing_units);
    z.groups = G;
    z.scratch = static_cast<std::size_t>(c.participant_scratch);
    z.log = c.input_log >= 0
                ? static_cast<std::size_t>(c.input_log)
                : (B + S + G * static_cast<std::size_t>(SubstepGroup<T>::kMaxBanks)) * kControlPeriod;
    return z;
  }

  // -- The slots: one per string, run, solver port, junction, contact and host ------------------------------

  /// One string the cluster steps: the CBString, its attachment, and what prepare() and the step keep at
  /// hand for it. A host-rate string's modes are its own bank's (or its StringLayout segment's); a
  /// sub-stepped string's live in its group's fast cluster, and its slot holds the host-rate record.
  struct StringSlot {
    CBString<T>* s = nullptr;  ///< the string (not owned)
    int host = -1;             ///< its host bank's index, -1: unattached (fixed boundary)
    int host_port = 0;         ///< the host bank's port it hangs on (0 when unattached)
    double w = 1.0;            ///< the attachment weight w [1]: v_b = w f_h
    int hidx = -1;             ///< its host row, an index into host_port_list_, -1 if unattached
    /// The port of the string's dashpot as the step sees it: the port while the dashpot is engaged
    /// (CBString: c > 0), else -1. Set only by prepare() and by each host update that commits the string,
    /// through its hook or as a value (sync_dashpot, with the DashSlot).
    ///
    /// It is the step's one source for whether the dashpot's terms run and where: its free terms (a run's
    /// and the per-bank path's), its effort, the audit's dissipation, and the run's gate RunSlot::engaged.
    /// No dashpot term reads the record's port. So an engagement or a port changed outside the commit hook
    /// (CBString::set_dashpot asks for the hook) reaches the terms only at the string's next commit or
    /// prepare(), the free terms, the effort and the audit at once: they cannot disagree.
    ///
    /// Nothing else of the string waits for that; the cluster reads its live constants wherever it computes
    /// something from them, committed or not:
    /// - the terms' coefficients (g, G_d, c) are the record's at every step;
    /// - the step reads the string's live Z' and G' (its reaction, its solver efforts' load on its host
    ///   row);
    /// - Z' enters a host row whenever the row is summed: row_impedance sums every member's, at a commit of
    ///   any string on the row; build_hosts, at refresh_hosts() or any rebuild of every block;
    /// - G' and Y' (CBString::Y, through Yc) enter the effective admittance: the junction factor and the
    ///   contacts' W and K, refactored at any update with a junction on a committed string's port or on a
    ///   changed block (one holding a committed string), anywhere in the cluster, and at refresh_hosts() or
    ///   a rebuild; the contacts' Schur entries, refreshed with them or for a contact on such a port; a
    ///   contact entry evaluated on demand within a step (contact_b, the contact freeze, a key that comes
    ///   back into the live set); an audited step's prediction error.
    ///
    /// A sub-stepped group's fast cluster is the exception (committed_dash_): there dash_port and the
    /// DashSlot come from the group's committed record (sync_dashpot_record), and so do the string's Y' in
    /// Yc (string_y) and its G' (the G row below: the record's), so that nothing of its step reads the
    /// string's own dashpot until the string's commit or prepare() (the host cluster's: the fast cluster's
    /// own refuse); its Z' enters nothing (the fast strings are unattached: delta = 0). (In the slot's
    /// padding after hidx: no array moves.)
    int dash_port = -1;
    double reaction = 0.0;  ///< its reaction of the last step, Rbar [N] (string_reaction)
    double vb0 = 0.0;       ///< boundary velocity v_b at the start of the step [m/s]
    int run = -1;           ///< its run (runs_), or -1: the per-bank path (set by prepare)
    int pi = 0;             ///< interior ports (set by prepare; 0 for a sub-stepped string)
    /// The string's boundary record and G row, at hand for the per-sample loops (set by prepare; valid until
    /// the string is re-initialized, which needs a prepare() anyway). On a group's fast cluster, a string
    /// with a dashpot port reads the G row of the group's committed record (SubstepString::G, set by
    /// substep_dash_commit). A sub-stepped string's bd is its host-rate record and its G is null (no
    /// interior solver port here).
    CBBoundary* bd = nullptr;   ///< its boundary record (CBBoundary)
    const double* G = nullptr;  ///< its G row, G_i per interior port
    /// A sub-stepped string (add_substep_string): its group, its index among the group's strings, and its
    /// host-rate record (bd points there after prepare); its modes are stepped by the group's fast cluster,
    /// never here. (sub_str in the padding after sub: no array moves.) sub is -1 for a host-rate string.
    int sub = -1;               ///< its group's index, -1: a host-rate string
    int sub_str = -1;           ///< its index among the group's strings
    CBBoundary* sbd = nullptr;  ///< its host-rate record (SubstepString::slow)
  };
  /// The dashpot the step runs on a string, while its StringSlot::dash_port >= 0 (dslots_, by string;
  /// apart from StringSlot so that the step of a run without an engaged dashpot reads none of it): the
  /// dashpot's record, which supplies its coefficients (g, G_d, c, as Z' and G' come from the string, but
  /// on a group's fast cluster: StringSlot::dash_port) and holds the step's terms, and the bank's Y0 row
  /// of its port. Set with dash_port (sync_dashpot, or on a fast cluster sync_dashpot_record).
  struct DashSlot {
    CBDashpot* dash = nullptr;  ///< the record: the string's own, or a group's committed one
    const double* yd =
        nullptr;  ///< the bank's Y0 row d (Y0(d, j) for every port j; a pair's next row after it)
  };
  /// Consecutive strings (in cluster order) on consecutive segments of one StringLayout, with one port
  /// count: the free and apply phases advance them with one segmented pass (run_free, run_apply).
  struct RunSlot {
    StringLayout<T>* layout = nullptr;  ///< the layout (not owned)
    int first_string = 0;               ///< its first string's index
    int count = 0;                      ///< strings in the run
    int first_segment = 0;              ///< the first string's segment in the layout
    int ports = 1;                      ///< interior ports + beta, 1..StringLayout::kMaxPorts
    int engaged = 0;                    ///< its strings with dash_port >= 0 (sync_dashpot keeps it)
    int keyed = 0;  ///< its strings under a key the live set may leave out (build_live_set)
  };
  /// One solver port: a bank's port (kind 0) or a string's interior port (kind 1). Its owner's index is
  /// 16 bits wide (kMaxOwners).
  struct PortSlot {
    std::uint8_t kind = 0;   ///< 0 bank, 1 string
    std::int16_t owner = 0;  ///< the bank's or the string's index
    std::int16_t port = 0;   ///< the owner's port (a string's interior port)
    int hidx = -1;           ///< a bank port on a host: its host row, else -1
  };
  /// One linear junction (ADR-0001 4): its law, its row and its state.
  struct JunctionSlot {
    JunctionKind kind = JunctionKind::rigid;  ///< rigid or spring_damper
    int first = 0;                            ///< its row's first term in terms_
    int count = 0;                            ///< its row's terms
    double k = 0.0;                           ///< stiffness k [N/m] (0 for a rigid join)
    double c = 0.0;                           ///< damping c [kg/s] (0 for a rigid join)
    double g = 0.0;                           ///< g = k T / 4 + c / 2 [kg/s] (factor_junctions; 0 rigid)
    double x = 0.0;                           ///< relative displacement, the extension x [m]: its state
  };
  /// One Hunt-Crossley contact (ADR-0001 5.3-5.4): its law, its row and its state.
  struct ContactSlot {
    ContactLaw law;        ///< the law (contact.hpp)
    int first = 0;         ///< its row's first term in terms_
    int count = 0;         ///< its row's terms
    double d = 0.0;        ///< compression d [m] at the start of the step
    double F_prev = 0.0;   ///< force of the previous step [N]
    double F_prev2 = 0.0;  ///< force two steps ago [N] (the warm start's extrapolation)
    ContactState state;    ///< its telemetry of the last step
  };
  /// One host bank's block of host rows (build_hosts): its rows' place in the host-row index space, how
  /// many carry strings, and its factor's update count and smallest pivot.
  struct HostSlot {
    int bank = -1;  ///< the host bank's index
    int first = 0;  ///< its first host row; host_port_list_[first + i] is row i's bank port
    int count = 0;  ///< its rows
    /// Rows [first, first + loaded) carry strings (Z_H > 0), the rest none (Z_H = 0: junction ports, or
    /// strings of weight 0); each part in bank-port order (build_hosts).
    int loaded = 0;
    int updates = 0;         ///< incremental updates (changed rows) since its factor was built
    double min_pivot = 1.0;  ///< smallest pivot of its factor (1: no loaded rows)
    /// Yc's entries among the block's solver ports may have changed at the current host update
    /// (apply_host_updates): a string on one of its rows was committed (its G and interior Y0, which may
    /// change with its Z or alone, enter every entry between its ports and the block's), whether or not
    /// M Y_H changed; or every block was built.
    bool changed = false;
    /// The bank's edit count (ModalBank's edits_) when the live set last looked: another count means its
    /// state was set directly.
    std::uint32_t edits = 0;
  };

  // -- The slots of the live set (cluster_live.hpp) ---------------------------------------------------------

  /// What a step's loops go through: indices of banks, solver ports and contacts, each in increasing order
  /// (the order every sum over them takes).
  struct StepLists {
    std::span<const int> banks;     ///< the banks whose passes run
    std::span<const int> ports;     ///< the solver ports whose flows and efforts the solve needs
    std::span<const int> contacts;  ///< the contacts the solve is over
  };
  /// One term of a contact of a key, as its idle tail reads it: where the port's modal flow and its string's
  /// boundary velocity are. (A hammer's term: no boundary, its flow constant.)
  struct LiveTerm {
    const double* flow = nullptr;  ///< the port's modal end flow, in its bank's flow_end_ [m/s]
    const double* vb = nullptr;    ///< its string's boundary velocity v_b [m/s]; null: the hammer's port
    double psi = 0.0;              ///< a string port's constraint mode psi [1]
    double coeff = 0.0;            ///< the term's coefficient [1]
    int port = 0;                  ///< the solver port
    int string = -1;               ///< its string's index, -1: the hammer's port
  };
  /// What the bound reads of the same term, for a string's port; kept until the string's bank is edited or
  /// the floating-point mode changes.
  struct LiveReach {
    double flow = 0.0;   ///< W, the port's modal flow per unit of sqrt(2 E) [kg^-1/2]
    double grow = 0.0;   ///< growth of sqrt(2 E) per unit of the boundary's motion [kg^1/2]
    double most = 0.0;   ///< no mode's |v| or |q|, port flow or dashpot force is larger per sqrt(2 E) (SI)
    double dust = 0.0;   ///< what the type's smallest numbers may add to sqrt(2 E) in kLiveSteps [sqrt(J)]
    double psi_d = 0.0;  ///< the dashpot port's psi the growth was computed with
    std::uint32_t edits = 0;  ///< the string bank's edit count it was computed at
    int dash = -1;            ///< the string's dashpot port then (-1: none)
    bool known = false;       ///< computed since prepare(), in the present floating-point mode
    bool passive = false;     ///< the bank's coefficients are such that its energy cannot grow by itself
  };
  /// One contact of a key, outside the solver's loops while the key is idle.
  struct LiveContact {
    int contact = 0;     ///< its index in contacts_
    int first = 0;       ///< its first term in live_terms_ (and live_reach_)
    int count = 0;       ///< its terms, its row's in the row's order
    double floor = 0.0;  ///< while idle, the compression above which its key goes live again [m], < 0
    double next = 0.0;   ///< the floor of the certificate being tried (live_certify)
  };
  /// A key the live set may leave out: a hammer (a bank of one mode and one port) and its contacts.
  struct LiveKey {
    ModalBank<T>* hammer = nullptr;  ///< the hammer (not owned)
    int bank = 0;                    ///< its index in banks_
    int first = 0;                   ///< its first contact in live_contacts_
    int count = 0;                   ///< its contacts
    bool idle = false;               ///< outside the live set
    bool wake = false;               ///< an event asks for it back at the next step's start
    bool still = false;              ///< the last step left the hammer as it found it, with no effort on it
    std::uint32_t edits = 0;         ///< the hammer's edit count at the last look
    T q{};                           ///< a live key's hammer at the last look: its coordinate,
    T v{};                           ///< its velocity
    double f = 0.0;                  ///< and its port's end flow
    double motion_end = 0.0;     ///< its certificate holds while live_motion_ stays at or below this [m/s]
    double motion_renew = 0.0;   ///< past this it is worth renewing [m/s]
    std::uint64_t step_end = 0;  ///< the last step it holds for (live_steps_)
    std::uint64_t retry = 0;     ///< no certificate is tried before this step
  };

  // -- Flags ------------------------------------------------------------------------------------------------
  // Staged host updates: pend_kind_ holds per string 0 (nothing staged) or these flags. The commit hook
  // pending and the staged value combine; the last request decides where Z comes from (stage).
  /// Z comes from the staged value: set_string_impedance was the last request.
  static constexpr std::uint8_t kStagedValue = 1;
  /// The commit hook is pending (stage_string_update; staging a value later keeps it).
  static constexpr std::uint8_t kStagedHook = 2;
  static constexpr std::uint8_t kStagedBoth = 3;  ///< kStagedHook and kStagedValue: a hook, then a value
  /// Committed at the current update (cleared when it ends: clear_committed).
  static constexpr std::uint8_t kCommitted = 4;

  // Contact Schur validity (cvalid_, per contact): which of its stored entries of B are up to date.
  /// The contact's whole row and column of B are stored up to date.
  static constexpr std::uint8_t kRowValid = 1;
  /// The contact's diagonal entry of B is stored up to date.
  static constexpr std::uint8_t kDiagValid = 2;
  /// The contact is outside the live set, and some other contact's row was stored without its entry
  /// (refresh_contact_row): contact_b evaluates such an entry, and live_return stores the missing ones when
  /// its key comes back.
  static constexpr std::uint8_t kColumnSkipped = 4;

  // =========================================================================================================
  // Plan time: the parts' rows, the effective admittance, sleep locks, host blocks
  // =========================================================================================================

  // -- Adding solver ports, rows and junctions --------------------------------------------------------------

  /// bank_port (kind 0) and string_port (kind 1): a new solver port on the owner's port, or -1 (full, a
  /// bad owner or port, a group's fast cluster). Leaves the cluster unprepared.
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

  /// Copy a constraint row into terms_; returns its first term's index, or -1, copying nothing, for an
  /// empty row, one past the capacity, or a term whose port is not a solver port yet.
  int push_terms(std::span<const Term> terms) noexcept {
    if (terms.empty() || n_terms_ + static_cast<int>(terms.size()) > cap_.terms) return -1;
    for (const Term& t : terms)
      if (t.port < 0 || t.port >= n_ports_) return -1;
    const int first = n_terms_;
    for (const Term& t : terms) terms_[static_cast<std::size_t>(n_terms_++)] = t;
    return first;
  }

  /// A junction of the given kind on a row (add_rigid, add_spring_damper validate k and c); -1 on a group's
  /// fast cluster, a full table or a refused row. Its extension starts at 0; prepare() factors A.
  int add_junction(JunctionKind kind, std::span<const Term> terms, double k, double c) noexcept {
    if (owner_ != nullptr || n_junctions_ >= cap_.junctions) return -1;  // owner_: a group's fast cluster
    const int first = push_terms(terms);
    if (first < 0) return -1;
    junctions_[static_cast<std::size_t>(n_junctions_)] =
        JunctionSlot{kind, first, static_cast<int>(terms.size()), k, c, 0.0, 0.0};
    prepared_ = false;
    return n_junctions_++;
  }

  // -- The effective admittance (ADR-0001 3.5) --------------------------------------------------------------

  /// Effective admittance Yc(p, q) among solver ports [m/(N s) between point ports]: the end-flow change
  /// at p per unit effort at q once the strings are eliminated on their host rows (the overview's step
  /// 3), evaluated on demand from M Y_H, the host rows and the strings' G: O(1) per entry and never
  /// stored, so that a host update leaves nothing O(ports^2) to rebuild. Entry (p, q) is computed as entry
  /// (min, max), with the arithmetic of the stored matrix it replaced (the host update service, step A2),
  /// so it is symmetric to the bit. Always inlined: its callers sum it in double loops (row_y_row), and
  /// out of line (it grew past clang's inlining threshold with string_y) a host update's contact refresh
  /// cost 8-24% more.
  [[nodiscard]] BDSM_ALWAYS_INLINE double Yc(int p, int q) const noexcept BDSM_NONBLOCKING {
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
  /// String s's interior admittance between its interior ports i and j (no dashpot port) as Yc takes it:
  /// the string's live Y' (CBString::Y: its own record's g while engaged), except on a sub-stepped
  /// group's fast cluster (committed_dash_), whose every dashpot term reads the group's committed record:
  /// there Y0_ij - g Y0_di Y0_dj, per point, with the DashSlot's record and Y0 row while dash_port names the
  /// port, else Y0_ij. Y0 is symmetric to the bit and both forms round alike, so the two agree to the bit
  /// while the record holds the string's own port and g.
  [[nodiscard]] BDSM_ALWAYS_INLINE double string_y(int s, int i, int j) const noexcept BDSM_NONBLOCKING {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    if (!committed_dash_) return ss.s->Y(i, j);
    double y = ss.s->bank().Y0(i, j);
    if (ss.dash_port < 0) return y;
    const DashSlot& ds = dslots_[static_cast<std::size_t>(s)];
    const double* yd = ds.yd;
    for (int p = 0; p < ds.dash->points(); ++p, yd += ss.pi + 1)
      y = fmadd(-ds.dash->at(p).g * yd[i], yd[j], y);
    return y;
  }
  /// Whether every part is still of a size that the cluster was put together for. A client may initialize a
  /// bank or a string again after it was added, with other ports, and what reads or writes by port here (the
  /// effort rows, build_hosts' scratch, the strings' own passes) would then run past an end: a bank's ports
  /// must fit the room of its row; a string's bank must have one port for each of the string's interior ones
  /// and beta's; and the port on which a string or a solver port stands must still be there.
  [[nodiscard]] bool parts_fit() const noexcept BDSM_NONBLOCKING {
    for (int b = 0; b < n_banks_; ++b)
      if (banks_[static_cast<std::size_t>(b)]->ports() > bank_room_[static_cast<std::size_t>(b)])
        return false;
    for (int s = 0; s < n_strings_; ++s) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      if (ss.s->bank().ports() != ss.s->interior_ports() + 1) return false;
      if (ss.host >= 0 && ss.host_port >= banks_[static_cast<std::size_t>(ss.host)]->ports()) return false;
    }
    for (int p = 0; p < n_ports_; ++p) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const auto owner = static_cast<std::size_t>(ps.owner);
      if (ps.port >= (ps.kind == 0 ? banks_[owner]->ports() : strings_[owner].s->interior_ports()))
        return false;
    }
    return true;
  }
  /// Where bank b's row starts in bank_ext_ and in bank_eff_ (add_bank).
  [[nodiscard]] std::size_t bank_row(int b) const noexcept BDSM_NONBLOCKING {
    return static_cast<std::size_t>(bank_row_[static_cast<std::size_t>(b)]);
  }
  /// The index of entry (a, b) of a host-row matrix (YH_, MY_): row-major, leading dimension
  /// Capacity::host_ports.
  [[nodiscard]] std::size_t hh(int a, int b) const noexcept {
    return static_cast<std::size_t>(a) * static_cast<std::size_t>(cap_.host_ports) +
           static_cast<std::size_t>(b);
  }

  // -- Sleep locks (ADR-0001 8) -----------------------------------------------------------------------------

  /// The cluster's sleep rule (ADR-0001 8, settled in the second milestone's review): whether bank b may
  /// sleep. A sleeping bank is exactly a bank at rest only if nothing else in the cluster stores a term
  /// that depends on its state: a host's strings keep v_b = w f_h and the coupling v_b sum M_qb v_n, a
  /// rigid junction assumes C f = 0 at the start of the step, and a string's own bank carries the
  /// Craig-Bampton boundary terms. Spring-dampers and contacts keep their own state. So b may sleep only
  /// if it hosts no string and has no rigid-junction port (a string's own bank is locked apart:
  /// build_sleep_locks).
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

  /// prepare()'s sleep step: refuse (invalid_argument) a topology in which a bank outside the rule, or a
  /// string's bank, has sleep enabled; otherwise lock sleep on every bank outside it (string banks last: a
  /// string bank also added as a plain bank stays locked). Test: "sleep is refused on a host with no rigid
  /// port, as in the M2 key".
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

  // -- Host blocks (ADR-0001 3.4; ADR-0002 4.5) -------------------------------------------------------------

  // A host bank's rows are the bank ports that carry strings or solver ports, ordered [loaded rows
  // (Z_H > 0) | rows with Z_H = 0 (junction ports, strings of weight 0)], each part in bank-port order.
  // On a two-axis bridge whose board numbers its ports [v_0 .. v_15 | h_0 .. h_15] the loaded part is
  // [v | h], so its leading factor is the vertical system's own, and with zero rocking weights the system
  // splits exactly. With the Z = 0 rows last, I + Y_H Z_H is block lower triangular and only the loaded
  // block s is factored:
  //   S = I + Z_s^1/2 Y_ss Z_s^1/2 = L L^T (Cholesky). S >= I, so every pivot is >= 1: a pivot below 1
  //     (past rounding: kHostPivotSlack) means Y_H is not positive semidefinite, and prepare() refuses it;
  //   (M Y_H)_sc = Z_s^-1/2 S^-1 Z_s^1/2 Y_sc for every column c (triangular solves, column by column;
  //     the closed form Z^-1/2 (I - S^-1) Z^-1/2 would subtract nearly equal terms);
  //   (M Y_H)_zs = (M Y_H)_sz^T and (M Y_H)_zz = Y_zz - Y_zs Z_s (M Y_H)_sz.
  // M itself is never formed: M = I - (M Y_H) Z_H (from M (I + Y_H Z_H) = I), which is how the
  // per-sample elimination uses it (host_free_phase) and how host_M reports it.
  static constexpr double kHostPivotSlack = 1e-12;  ///< relative to the largest diagonal of S

  /// Build every host block from the strings' current Z and the host banks' current Y0: the rows of each
  /// bank that hosts a string, in [loaded | Z = 0] order (host_port_list_, ZH_, the slots' hidx), the
  /// member lists, Y_H and each block's M Y_H (factor_host); host_min_pivot_ from the factors. prepare(),
  /// refresh_hosts(), and a host update that changes a row's class or finds a host bank's table changed
  /// (update_host_blocks) call it. invalid_argument, before anything changes, for a part that no longer fits
  /// (parts_fit: the last two callers come here without a prepare()); out_of_memory for more rows than
  /// Capacity::host_ports; unstable for a block whose factor fails or whose pivot check refuses.
  /// Allocation-free, O(rows^3) per block.
  Status build_hosts() noexcept BDSM_NONBLOCKING {
    if (!parts_fit()) return Status::invalid_argument;
    n_hosts_ = 0;
    host_min_pivot_ = 0.0;  // no factor until the build succeeds (or a refused pivot: factor_host)
    int used = 0;
    for (int s = 0; s < n_strings_; ++s) strings_[static_cast<std::size_t>(s)].hidx = -1;
    for (int p = 0; p < n_ports_; ++p) ports_[static_cast<std::size_t>(p)].hidx = -1;
    // 1. Per host bank (a bank with a string on it), its rows: loaded ones first.
    for (int b = 0; b < n_banks_; ++b) {
      bool has_strings = false;
      for (int s = 0; s < n_strings_; ++s)
        has_strings = has_strings || strings_[static_cast<std::size_t>(s)].host == b;
      if (!has_strings) continue;
      // Per bank port: its Z_H (w^2 Z summed in string order), and its row, which is kUnused until a string
      // or a solver port on it makes it kUsed, and then numbered below.
      constexpr int kUnused = -1, kUsed = -2;
      const int nb = banks_[static_cast<std::size_t>(b)]->ports();
      const std::span<double> z = bport_z_.first(static_cast<std::size_t>(nb));
      const std::span<int> row = bport_row_.first(static_cast<std::size_t>(nb));
      for (double& x : z) x = 0.0;
      for (int& r : row) r = kUnused;
      for (int s = 0; s < n_strings_; ++s) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
        if (ss.host != b) continue;
        const auto q = static_cast<std::size_t>(ss.host_port);
        row[q] = kUsed;
        z[q] = fmadd(ss.w * ss.w, slot_z(ss), z[q]);
      }
      for (int p = 0; p < n_ports_; ++p) {
        const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
        if (ps.kind == 0 && ps.owner == b) row[static_cast<std::size_t>(ps.port)] = kUsed;
      }
      HostSlot hs{b, used, 0, 0};
      for (int pass = 0; pass < 2; ++pass) {  // loaded rows, then rows with Z = 0
        for (int q = 0; q < nb; ++q) {
          const auto qi = static_cast<std::size_t>(q);
          if (row[qi] != kUsed || (z[qi] > 0.0) != (pass == 0)) continue;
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
    // 2. The member lists, then Y_H and M Y_H block by block, zero across hosts.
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
    live_mobility_ = -1.0;                           // M Y_H is new: its largest entry is to be found again
    return Status::ok;
  }

  /// One host block's M Y_H from its Y_H and Z_H (see the group's comment); min_pivot takes the smallest
  /// pivot of its factor, and the block keeps its own (HostSlot::min_pivot) and restarts its update
  /// count. unstable, with no factor, if S does not factor or a pivot is below 1 (Y_H not positive
  /// semidefinite). Scratch: scratch_ (the factor), hu_ (Z^1/2 of the loaded rows), rhs_h_ (one column).
  /// O(n^3) for a block of n rows.
  Status factor_host(HostSlot& hs, double& min_pivot) noexcept BDSM_NONBLOCKING {
    const int f = hs.first;
    const int n = hs.count;
    const int ns = hs.loaded;
    hs.updates = 0;
    hs.min_pivot = 1.0;
    if (ns > 0) {
      // 1. S = I + Z_s^1/2 Y_ss Z_s^1/2 over the loaded rows, and its Cholesky factor.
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
      // 2. The smallest pivot, against S >= I.
      double block_min = std::numeric_limits<double>::infinity();
      for (int j = 0; j < ns; ++j) block_min = std::fmin(block_min, L[j * ns + j] * L[j * ns + j]);
      min_pivot = std::fmin(min_pivot, block_min);
      hs.min_pivot = block_min;
      if (!(block_min >= 1.0 - kHostPivotSlack * max_diag)) {  // Y_H not PSD
        host_min_pivot_ = min_pivot;
        return Status::unstable;
      }
      // 3. (M Y_H)_sc = Z_s^-1/2 S^-1 Z_s^1/2 Y_sc, column by column, for every column c of the block.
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
      // 4. The Z = 0 rows' columns of the loaded block, by symmetry.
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

  // =========================================================================================================
  // Control rate: the host update service's internals (ADR-0002 3.7; step A2)
  // =========================================================================================================
  // Staging marks strings; apply_host_updates commits them (commit_staged), updates the host blocks
  // (update_host_blocks) and refreshes the solver blocks once (refresh_solver_blocks). All of it is
  // allocation-free and BDSM_NONBLOCKING, so a control tick can run it inside step().

  // -- Staging ----------------------------------------------------------------------------------------------

  /// Stage string s: list it in request order (pend_list_) unless it is staged already, and mark it
  /// (pend_kind_). A value keeps a pending hook and becomes the Z source; a hook makes the string's own
  /// Z the source again (the hook-then-value semantics settled with the dampers, ADR-0002 step A3).
  void stage(int s, std::uint8_t kind) noexcept BDSM_NONBLOCKING {
    std::uint8_t& k = pend_kind_[static_cast<std::size_t>(s)];
    if (k == 0) pend_list_[static_cast<std::size_t>(n_pend_++)] = s;
    k = kind == kStagedValue ? (has(k, kStagedHook) ? kStagedBoth : kStagedValue) : kStagedHook;
  }
  /// Whether staging flags k hold flag f.
  static constexpr bool has(std::uint8_t k, std::uint8_t f) noexcept {
    return (static_cast<unsigned>(k) & static_cast<unsigned>(f)) != 0U;
  }
  /// Drop every staged change (prepare(): each string's Z then comes from its own constants).
  void clear_staged() noexcept {
    for (int s = 0; s < n_strings_; ++s) pend_kind_[static_cast<std::size_t>(s)] = 0;
    n_pend_ = 0;
    n_committed_ = 0;
  }
  /// The end of an update: forget which strings it committed (their marks back to 0).
  void clear_committed() noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n_committed_; ++i) {
      std::uint8_t& k = pend_kind_[static_cast<std::size_t>(pend_list_[static_cast<std::size_t>(i)])];
      if (k == kCommitted) k = 0;
    }
    n_committed_ = 0;
  }
  /// Staged strings that order_staged sorts by insertion (a few strings: a note-on lift); with more (a
  /// pedal event touching most strings) it reads the marks in string order instead.
  static constexpr int kSortedStaging = 32;
  /// Put the staged list in string order, so that hooks run and rows sum in one fixed order whatever the
  /// order of the requests: O(n^2) for n <= kSortedStaging, else O(strings).
  void order_staged() noexcept BDSM_NONBLOCKING {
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
    // Many strings: the list again from the marks, in string order (the staged ones only).
    int m = 0;
    for (int s = 0; s < n_strings_ && m < n; ++s) {
      const std::uint8_t k = pend_kind_[static_cast<std::size_t>(s)];
      if (k != 0 && k != kCommitted) list[m++] = s;
    }
  }

  // -- Member lists and commits -----------------------------------------------------------------------------

  /// Member lists: the strings of each host row in string order (a counting sort on hidx: hmem_, row a's
  /// at [hfirst_[a], hfirst_[a + 1])), so that a row's Z_H is summed without scanning every string.
  /// Scratch: wrow_. build_hosts calls it.
  void build_members() noexcept BDSM_NONBLOCKING {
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

  /// Z_H of row a from its member list, in string order: the sum build_hosts forms, bit for bit (test:
  /// "host row member lists equal a scan in string order").
  [[nodiscard]] double row_impedance(int a) const noexcept BDSM_NONBLOCKING {
    double z = 0.0;
    const int last = hfirst_[static_cast<std::size_t>(a) + 1];
    for (int m = hfirst_[static_cast<std::size_t>(a)]; m < last; ++m) {
      const StringSlot& ss = strings_[static_cast<std::size_t>(hmem_[static_cast<std::size_t>(m)])];
      z = fmadd(ss.w * ss.w, slot_z(ss), z);
    }
    return z;
  }

  /// Commit the staged strings in string order: the hook (stage_string_update), then Z into the string's
  /// boundary record (which its step relation and its run read) and its dashpot into the step's view
  /// (sync_dashpot, at every commit); mark their rows (row_dirty_). A sub-stepped string's commit first
  /// rebuilds its group's tables of it if its constants changed (a retune: substep_retuned,
  /// substep_retune), then takes its dashpot into its group (substep_dash_commit: the fast cluster's view
  /// and the committed record, the c-dependent tables, Z^(K) into its host-rate record); each group with
  /// a committed string rebuilds its fast cluster's contact matrices once, after the commits (the
  /// record's Y' at the hammer port changed with c, the bank's Y0 with a retune; every string's entries
  /// are its committed record's, so a c set outside the hook on another string does not enter them).
  /// With Audit, the stored-energy change of the commit (zero unless a hook moved a stored-energy
  /// constant, as a retune does: Z enters no stored energy). unstable, dropping the strings not yet
  /// committed, for a Z not positive and finite or a failed retune.
  template <bool Audit>
  Status commit_staged(HostUpdateReport& rep) noexcept BDSM_NONBLOCKING {
    // 1. No row touched yet; the staged list in string order.
    for (int a = 0; a < n_hport_; ++a) row_dirty_[static_cast<std::size_t>(a)] = 0;
    double work = 0.0;
    order_staged();
    const int n = n_pend_;
    n_pend_ = 0;
    // 2. Each staged string, in string order. A failure drops the rest: the update fails, and the
    //    cluster stays unprepared until prepare().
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
      // A host-rate string: its hook, its Z, its dashpot view, its row marked.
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
    // 3. The update's parametric work; then each group whose strings were committed rebuilds its fast
    //    cluster's contact matrices, once.
    rep.parametric_work = work;
    for (int gi = 0; gi < n_groups_; ++gi) {  // once per group and update: its strings' Y' changed
      SubstepGroup<T>& g = *groups_[static_cast<std::size_t>(gi)];
      if (!g.contacts_stale_) continue;
      g.contacts_stale_ = false;
      g.fast_->build_contact_matrices();
    }
    return Status::ok;
  }

  // -- Host blocks after a commit ---------------------------------------------------------------------------

  /// The host blocks after a commit. Per block: the rows whose Z_H (from the member lists) changed, in
  /// increasing row order, take host_update_method's path, or a refactor when the block would pass
  /// host_refresh_ updates or a denominator falls below kHostMinDenominator. Every block is built
  /// (build_hosts) instead when a row changes class or a host bank's table changed (rebuild_all). A
  /// block with a committed string is marked changed for the solver blocks even where no Z_H changed
  /// (HostSlot::changed). Scratch: wb_ (U, V, G, L, h: H^2 each; c, neg, dZ, the new Z: H each) and
  /// wrow_. Returns a failed refactor's or build's status (unstable).
  Status update_host_blocks(HostUpdateReport& rep, bool& rebuild_all) noexcept BDSM_NONBLOCKING {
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
    // 1. A host bank whose table changed (it is unprepared) forces a full build.
    for (int h = 0; h < n_hosts_; ++h) {
      HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      hs.changed = false;
      if (!banks_[static_cast<std::size_t>(hs.bank)]->prepared()) rebuild_all = true;
    }
    // 2. Count the rows whose Z_H changes; one that changes class (loaded or Z = 0) reorders its block,
    //    so every block is built.
    for (int a = 0; a < n_hport_; ++a) {
      if (row_dirty_[static_cast<std::size_t>(a)] == 0) continue;
      const double z = row_impedance(a);
      const double z0 = ZH_[static_cast<std::size_t>(a)];
      if (z == z0) continue;
      ++rep.rows;
      if ((z > 0.0) != (z0 > 0.0)) rebuild_all = true;  // a row changes class: reorder the block
    }
    // 3. A full build: every block, every block changed.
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
    // 4. Otherwise per block: its changed rows by the chosen path, or a refactor past the update budget,
    //    below the smallest denominator, or after a failed incremental path.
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
      live_mobility_ = -1.0;  // this block's M Y_H changes: its largest entry is to be found again
      // The path: forced (a testing aid) or the cost model's; a refactor once past the budget.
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
      // Z_H takes its new values whichever path ran (a refactor below reads them).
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

  /// host_min_pivot_ from the blocks' own minima (1 with no loaded rows).
  void update_min_pivot() noexcept BDSM_NONBLOCKING {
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

  /// Whether host row a's block changed at the current update (HostSlot::changed).
  [[nodiscard]] bool row_changed(int a) const noexcept BDSM_NONBLOCKING {
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      if (a >= hs.first && a < hs.first + hs.count) return hs.changed;
    }
    return false;
  }
  /// Whether solver port p's effective admittance entries may have changed at the current update: a host
  /// row of a changed block, or an interior port of a committed string or of a string on a changed block
  /// (Yc reads M Y_H and the strings' G and Y0). An entry Yc(p, q) that changed has both p and q affected:
  /// M Y_H changes only within a block, which is then changed; a committed string's G and Y0 enter only
  /// its entries with its block's ports (the block is then changed too) or, unattached, its entries with
  /// its own ports.
  [[nodiscard]] bool port_affected(int p) const noexcept BDSM_NONBLOCKING {
    const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
    if (ps.kind == 0) return ps.hidx >= 0 && row_changed(ps.hidx);
    if (pend_kind_[static_cast<std::size_t>(ps.owner)] == kCommitted) return true;
    const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
    return ss.hidx >= 0 && row_changed(ss.hidx);
  }

  // -- Solver blocks after a commit -------------------------------------------------------------------------

  /// The solver blocks after a host update, once. A junction on an affected port (or a full build)
  /// refactors the junctions and rebuilds W and K (O(contacts x junctions)); every contact's Schur entries
  /// then changed (through W K). Otherwise A, W and K keep their values: an entry of A or W that changed
  /// would hold a changed Yc(p, q) with q a junction port, which would be affected (port_affected: both
  /// ends of a changed entry are), and K follows A and W. Then only the affected contacts' Schur entries
  /// changed, and an entry B(c, d) only if c and d are both affected, so a contact that is not keeps its
  /// whole row up to date (contact_b reads it for the entries it shares with a stale row). Of the
  /// affected contacts, the diagonals are refreshed, the active contacts' rows as well (in contact, a
  /// force at the last step, or active then), and the other rows are marked stale: contact_b evaluates
  /// their entries on demand until solve_contacts stores the row of a contact that can close. No step
  /// depends on which entries are stored: a stored entry and an evaluated one are the same number, as long as
  /// a string's admittance changes at its commits alone (a dashpot's c set outside the hook reaches the two
  /// at different times: CBString::set_dashpot). A contact outside the live set (cluster_live.hpp) gets no
  /// entry computed, its diagonal included: contact_b evaluates one that a step over every contact asks for
  /// (an audited one), and its key's return stores them. Nothing here is O(contacts^2) unless every contact
  /// is active. Test: "the incremental contact refresh equals an eager one, bit for bit".
  Status refresh_solver_blocks(HostUpdateReport& rep, bool rebuild_all) noexcept BDSM_NONBLOCKING {
    // 1. A junction on an affected port (or a full build): A, W and K again, and every contact affected.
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
    // 2. Each affected contact: an active one's row stored now, another's diagonal, its row left stale.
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
        v = static_cast<std::uint8_t>(v & kColumnSkipped);
        if (contact_live(c)) refresh_contact_diag(c);
      }
      ++rep.contact_diagonals;
    }
    return Status::ok;
  }

  /// Contact Schur entry B(c, d) = C_c Yc C_d^T - sum_j W_cj K_dj [m/(N s)], with the arithmetic
  /// build_contact_matrices uses for entry (c, d), so a stored entry and an evaluated one are equal.
  [[nodiscard]] double contact_b_eval(int c, int d) const noexcept BDSM_NONBLOCKING {
    const ContactSlot& ci = contacts_[static_cast<std::size_t>(c)];
    const ContactSlot& cd = contacts_[static_cast<std::size_t>(d)];
    const auto J = static_cast<std::size_t>(n_junctions_);
    double b = row_y_row(ci.first, ci.count, cd.first, cd.count);
    for (std::size_t j = 0; j < J; ++j)
      b = fmadd(-W_[static_cast<std::size_t>(c) * J + j], K_[static_cast<std::size_t>(d) * J + j], b);
    return b;
  }
  /// Store contact c's row and column of B up to date: its entries with the live set's contacts, which are
  /// all that a loop reads. The contacts outside it are marked, so that their entries with c are evaluated if
  /// one is asked for, and stored when their key comes back (kColumnSkipped, live_return).
  void refresh_contact_row(int c) noexcept BDSM_NONBLOCKING {
    const auto cu = static_cast<std::size_t>(c);
    store_contact_pair(c, c);
    for (const int d : live_set_.contacts)
      if (d != c) store_contact_pair(c, d);
    if (n_idle_keys_ > 0)
      for (int d = 0; d < n_contacts_; ++d)
        if (d != c && !contact_live(d)) skip_contact_column(d);
    if ((cvalid_[cu] & kRowValid) == 0) --n_stale_rows_;
    cvalid_[cu] = static_cast<std::uint8_t>((cvalid_[cu] & kColumnSkipped) | kRowValid | kDiagValid);
  }
  /// Store the entries B(c, d) and B(d, c) up to date.
  void store_contact_pair(int c, int d) noexcept BDSM_NONBLOCKING {
    const auto C = static_cast<std::size_t>(n_contacts_);
    const auto cu = static_cast<std::size_t>(c);
    const auto du = static_cast<std::size_t>(d);
    Bc_[cu * C + du] = contact_b_eval(c, d);
    if (d != c) Bc_[du * C + cu] = contact_b_eval(d, c);
  }
  /// Mark that some stored row lacks its entry with contact d (kColumnSkipped).
  void skip_contact_column(int d) noexcept BDSM_NONBLOCKING {
    std::uint8_t& v = cvalid_[static_cast<std::size_t>(d)];
    if ((v & kColumnSkipped) == 0) ++n_skipped_columns_;
    v = static_cast<std::uint8_t>(v | kColumnSkipped);
  }
  /// Store contact c's diagonal entry of B up to date (its row may stay stale).
  void refresh_contact_diag(int c) noexcept BDSM_NONBLOCKING {
    const auto cu = static_cast<std::size_t>(c);
    Bc_[cu * static_cast<std::size_t>(n_contacts_) + cu] = contact_b_eval(c, c);
    cvalid_[cu] = static_cast<std::uint8_t>(cvalid_[cu] | kDiagValid);
  }

  // =========================================================================================================
  // Plan time: string runs, the gross-work port map, the junction factor, the contact matrices
  // =========================================================================================================

  /// String runs: maximal ranges of consecutive strings (in cluster order) whose storage is a range of
  /// consecutive segments of one StringLayout with one port count. A run is advanced by the layout's run
  /// kernels; every other string by its own bank (the per-bank path). With set_string_runs(false) no run
  /// forms. Also sets each slot's per-step pointers (pi, bd, G; a sub-stepped string's from its host-rate
  /// record) and each host-rate string's dashpot view (sync_dashpot). prepare() calls it.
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
      // A run takes a string whose storage is still its layout's segment (holds), with at most
      // StringLayout::kMaxPorts ports.
      StringLayout<T>* layout = ss.s->layout();
      const int ports = ss.pi + 1;
      if (!runs_enabled_ || layout == nullptr || ports > StringLayout<T>::kMaxPorts || !layout->holds(*ss.s))
        continue;
      const int seg = ss.s->layout_segment();
      // The next string on the next segment with the same port count extends the last run.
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
    // The dashpot views, once every run's count of engaged strings starts at 0; a group's strings take
    // theirs from their committed records (substep_dash_commit).
    for (int s = 0; s < n_strings_; ++s)
      if (strings_[static_cast<std::size_t>(s)].sub < 0) sync_dashpot(s);
  }

  /// The fallback's gross-work lower bound (gross_lower_bound) counts the bank ports whose effort is the
  /// solver's alone: a solver port on a bank port that is not a host row. Several solver ports on one
  /// bank port add up at the first of them: gport_[p] is that first port, or -1 for a port not counted.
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

  /// C_a v for a constraint row (its first term and count): sum_t coeff_t v[port_t], in term order.
  [[nodiscard]] double row_dot(int first, int count,
                               std::span<const double> v) const noexcept BDSM_NONBLOCKING {
    double s = 0.0;
    for (int t = 0; t < count; ++t) {
      const Term& tm = terms_[static_cast<std::size_t>(first) + static_cast<std::size_t>(t)];
      s = fmadd(tm.coeff, v[static_cast<std::size_t>(tm.port)], s);
    }
    return s;
  }

  /// C_a Yc C_b^T for two constraint rows (first term and count each) [m/(N s)]: one fmadd per pair of
  /// terms, in term order.
  [[nodiscard]] double row_y_row(int fa, int ca, int fb, int cb) const noexcept BDSM_NONBLOCKING {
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

  /// The junction factor (ADR-0001 4): g per spring-damper, A = C_L Yc C_L^T + S (S_jj = 1/g on a
  /// spring-damper's diagonal), factored in place (Cholesky, A_). invalid_argument for a redundant rigid
  /// set: A is then singular. O(J^2 terms^2 + J^3).
  Status factor_junctions() noexcept BDSM_NONBLOCKING {
    const int J = n_junctions_;
    // 1. g = k T / 4 + c / 2 per spring-damper (0 for a rigid join).
    for (int j = 0; j < J; ++j) {
      JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
      js.g = js.kind == JunctionKind::spring_damper ? fmadd(0.25 * js.k, T_, 0.5 * js.c) : 0.0;
    }
    // 2. A = C_L Yc C_L^T + S.
    for (int i = 0; i < J; ++i) {
      const JunctionSlot& ji = junctions_[static_cast<std::size_t>(i)];
      for (int j = 0; j < J; ++j) {
        const JunctionSlot& jj = junctions_[static_cast<std::size_t>(j)];
        double v = row_y_row(ji.first, ji.count, jj.first, jj.count);
        if (i == j && ji.kind == JunctionKind::spring_damper) v += 1.0 / ji.g;
        A_[static_cast<std::size_t>(i) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] = v;
      }
    }
    // 3. Cholesky in place: a pivot at or below 1e-13 of A's largest diagonal (la::cholesky_factor) means
    //    rows that Yc makes linearly dependent, a redundant rigid set.
    if (J > 0 && !la::cholesky_factor(A_.data(), J)) return Status::invalid_argument;  // redundant rigid set
    return Status::ok;
  }

  /// Every contact matrix from the current junction factor: W and K (build_contact_wk), then the whole
  /// Schur complement B = C_C Yc C_C^T - W K (Bc_), every row and diagonal valid. prepare(), refresh_hosts()
  /// and refresh_contact_blocks() call it; O(C^2 terms^2 + C^2 J).
  void build_contact_matrices() noexcept BDSM_NONBLOCKING {
    const int J = n_junctions_;
    const int C = n_contacts_;
    build_contact_wk();
    // B = C_C Yc C_C^T - W K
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
    judge_solos();
    for (int c = 0; c < C; ++c) cvalid_[static_cast<std::size_t>(c)] = kRowValid | kDiagValid;
    n_stale_rows_ = 0;
    n_skipped_columns_ = 0;
  }

  /// solo_: which contacts belong together since their rows share a body, a hammer or a string: per contact
  /// the first of them. -1 for contacts that no solve may take by themselves: in a cluster with junctions,
  /// with a row on a host's port, or where a hammer's contacts do not follow one another. (Whether the
  /// strings keep the touches is judge_solos' question.) prepare(); O(C^2 terms^2).
  void find_solos() noexcept {
    const auto port_of = [this](const ContactSlot& cs, int i) noexcept -> const PortSlot& {
      return ports_[static_cast<std::size_t>(terms_[static_cast<std::size_t>(cs.first + i)].port)];
    };
    const auto share_a_body = [&](const ContactSlot& a, const ContactSlot& b) noexcept {
      for (int i = 0; i < a.count; ++i)
        for (int j = 0; j < b.count; ++j)
          if (port_of(a, i).kind == port_of(b, j).kind && port_of(a, i).owner == port_of(b, j).owner)
            return true;
      return false;
    };
    for (int c = 0; c < n_contacts_; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      // 1. The first contact that shares a body with this one; all between them have to be of the same
      //    hammer.
      int first = c;
      for (int d = c - 1; d >= 0; --d)
        if (share_a_body(cs, contacts_[static_cast<std::size_t>(d)])) first = d;
      solo_[static_cast<std::size_t>(c)] = c;
      const int root = solo_[static_cast<std::size_t>(first)];
      bool apart = n_junctions_ == 0 && root >= 0;
      for (int i = 0; i < cs.count; ++i)
        apart = apart && (port_of(cs, i).kind == 1 || port_of(cs, i).hidx < 0);
      for (int d = first; d < c; ++d) apart = apart && solo_[static_cast<std::size_t>(d)] == root;
      if (apart) {
        solo_[static_cast<std::size_t>(c)] = root;
        continue;
      }
      // 2. Not so: neither this contact nor any that belongs to one in between can be taken by itself.
      for (int d = first; d <= c; ++d) {
        const int r = solo_[static_cast<std::size_t>(d)];
        for (int e = 0; r >= 0 && e <= c; ++e)
          if (solo_[static_cast<std::size_t>(e)] == r) solo_[static_cast<std::size_t>(e)] = -1;
      }
    }
  }
  /// Whether what contact c does in this sample stays with its hammer and its strings: it is one of a
  /// hammer's (solo_), and each of its strings hangs on no host here, or has G = 0 at the contact's port. B
  /// then has a zero at c and every contact of another hammer.
  [[nodiscard]] bool stays_put(int c) const noexcept BDSM_NONBLOCKING {
    if (solo_[static_cast<std::size_t>(c)] < 0) return false;
    const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    for (int i = 0; i < cs.count; ++i) {
      const PortSlot& p =
          ports_[static_cast<std::size_t>(terms_[static_cast<std::size_t>(cs.first + i)].port)];
      if (p.kind != 1) continue;
      const StringSlot& ss = strings_[static_cast<std::size_t>(p.owner)];
      if (ss.hidx >= 0 && ss.s->G(p.port) != 0.0) return false;
    }
    return true;
  }

  /// solo_all_: whether every contact stays with its hammer, those outside the live set too, so that the
  /// answer does not depend on who is in it. A string's G changes at a commit only: prepare(), every update
  /// of the hosts and the refreshes ask again. O(contacts x terms).
  void judge_solos() noexcept BDSM_NONBLOCKING {
    solo_all_ = true;
    for (int c = 0; c < n_contacts_ && solo_all_; ++c) solo_all_ = stays_put(c);
  }

  /// W = C_C Yc C_L^T (C x J); K = A^-1 C_L Yc C_C^T (J x C, stored row-major as C x J transposed):
  /// O(C J) entries, each O(terms^2), and one solve with the junction factor per contact.
  void build_contact_wk() noexcept BDSM_NONBLOCKING {
    const int J = n_junctions_;
    const int C = n_contacts_;
    for (int c = 0; c < C; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      double* col = rhs_j_.data();
      for (int j = 0; j < J; ++j) {
        const JunctionSlot& js = junctions_[static_cast<std::size_t>(j)];
        const double w = row_y_row(cs.first, cs.count, js.first, js.count);
        W_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] = w;
        col[j] = w;  // C_L Yc C_C^T column c (Yc is symmetric)
      }
      if (J > 0) la::cholesky_solve(A_.data(), J, col);
      for (int j = 0; j < J; ++j)
        K_[static_cast<std::size_t>(c) * static_cast<std::size_t>(J) + static_cast<std::size_t>(j)] = col[j];
    }
  }

  // =========================================================================================================
  // Per sample: the step's phases (BDSM_NONBLOCKING)
  // =========================================================================================================

  // -- Helpers: a column update, the dashpot views, a string's terms ----------------------------------------

  /// One column of a host block's matrix-vector products: d[i] += a[i] r for every row i.
  /// Restrict-qualified so the rows vectorize. Each statement is one multiply-add, bdsm::fmadd (bdsm/fp.hpp):
  /// rounded once where the target has fast FMA (arm64, or x86-64 built for FMA), as a rounded product and
  /// then a rounded sum where it does not, on every compiler. The vector and the scalar forms of a
  /// statement round alike, so a row's result does not depend on which rows the compiler vectorizes
  /// ("the host elimination adds each row's terms in the documented order and rounding").
  static void column_update(int n, double* BDSM_RESTRICT d, const double* BDSM_RESTRICT a,
                            double r) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < n; ++i) d[i] = fmadd(a[i], r, d[i]);
  }

  /// String s's dashpot as the step sees it (StringSlot::dash_port and the DashSlot), and its run's count
  /// of strings whose step runs their dashpot. Not per sample: prepare() (build_runs) and each commit of
  /// the string (commit_staged) call it.
  void sync_dashpot(int s) noexcept BDSM_NONBLOCKING {
    StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const int d = ss.s->dashpot_engaged() ? ss.s->dash_->port : -1;
    if (ss.run >= 0 && (d >= 0) != (ss.dash_port >= 0))
      runs_[static_cast<std::size_t>(ss.run)].engaged += d >= 0 ? 1 : -1;
    ss.dash_port = d;
    dslots_[static_cast<std::size_t>(s)] =
        d >= 0 ? DashSlot{ss.s->dash_, ss.s->bank().Y0_row(d)} : DashSlot{};
  }
  /// On a sub-stepped group's fast cluster (substep_dash_commit): string s's dashpot as the step sees it
  /// from rec, the group's committed record of it, instead of the string's own: dash_port is rec's port
  /// while rec's c > 0, and the DashSlot points at rec, so that the step's terms (the free terms, a
  /// per-bank path's; the effort; the audit) take the coefficients rec holds, which change only at the
  /// string's commits and prepare(), as do the string's admittance entries (string_y reads the DashSlot)
  /// and its reaction's G' row (substep_dash_commit). The fast cluster forms no string runs
  /// (substep_prepare), whose kernels would read the string's record.
  void sync_dashpot_record(int s, CBDashpot& rec) noexcept BDSM_NONBLOCKING {
    StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const int d = rec.port >= 0 && rec.c > 0.0 ? rec.port : -1;
    ss.dash_port = d;
    dslots_[static_cast<std::size_t>(s)] = d >= 0 ? DashSlot{&rec, ss.s->bank().Y0_row(d)} : DashSlot{};
  }

  /// A string's free reaction loads its host row: R0H += w R0, in string order.
  void add_free_reaction(const StringSlot& ss) noexcept BDSM_NONBLOCKING {
    if (ss.hidx >= 0)
      R0H_[static_cast<std::size_t>(ss.hidx)] =
          fmadd(ss.w, ss.bd->R0, R0H_[static_cast<std::size_t>(ss.hidx)]);
  }

  /// Zero the first n slots of a string's interior effort row (str_eff_, str_ext_). Up to four, as four
  /// plain stores: written as a loop of n stores it compiled to a call of memset per string, about 1 us
  /// per sample on the piano's 468 strings. The slots from n on are never read (each row has
  /// kMaxBankPorts >= 4 slots; a string's efforts are read for its interior ports only).
  static void clear_interior(double* e, int n) noexcept BDSM_NONBLOCKING {
    static_assert(kMaxBankPorts >= 4, "rows of at least four slots");
    e[0] = 0.0;
    e[1] = 0.0;
    e[2] = 0.0;
    e[3] = 0.0;
    for (int k = 4; k < n; ++k) e[k] = 0.0;  // past four interior ports: per-bank strings only
  }

  /// String s's boundary velocity change this step, delta = w delta_ of its host row [m/s] (0 unattached).
  double string_delta(const StringSlot& ss) const noexcept BDSM_NONBLOCKING {
    return ss.hidx >= 0 ? ss.w * delta_[static_cast<std::size_t>(ss.hidx)] : 0.0;
  }
  /// String s's engaged dashpot's effort into its interior efforts, before its reaction (the eliminated
  /// port: G' is 0 there, so the reaction takes it through Z', R0' and G' alone). It reads the string's
  /// own terms, the solver efforts and delta, which no other string's apply changes, so a run computes it
  /// for all its strings first (run_apply). Nothing while dash_port is -1.
  void dashpot_effort(int s, const StringSlot& ss, double delta) noexcept BDSM_NONBLOCKING {
    const int d = ss.dash_port;
    if (d < 0) return;
    const DashSlot& ds = dslots_[static_cast<std::size_t>(s)];
    double* e_int = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
    CBString<T>::dashpot_effort(*ds.dash, d, ss.pi, ds.yd, e_int, delta);
  }

  /// A string's part of the apply phase before its modes move: its boundary velocity change, its reaction
  /// Rbar = Z delta + R0 + sum_i G_i e_i (which loads its host port with -w Rbar) and its start-of-step
  /// boundary velocity (vb0). Returns the change delta. With Dash (a string that may have an engaged
  /// dashpot), the dashpot's effort first.
  template <bool Dash = true>
  double string_reaction_step(int s) noexcept BDSM_NONBLOCKING {
    StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const double delta = string_delta(ss);
    double* e_int = &str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts];
    if constexpr (Dash) dashpot_effort(s, ss, delta);
    ss.reaction = CBString<T>::reaction_of(*ss.bd, ss.pi, ss.G, e_int, delta);  // = ss.s->reaction(...)
    // The host port's effort: the solver's, then every string's -w Rbar in string order (bank_eff_).
    if (ss.hidx >= 0) {
      double& eff = bank_eff_[bank_row(ss.host) + static_cast<std::size_t>(ss.host_port)];
      eff = fmadd(-ss.w, ss.reaction, eff);
    }
    ss.vb0 = ss.bd->v_b;
    return delta;
  }

  // -- String runs ------------------------------------------------------------------------------------------

  /// A run's free pass, dispatched on its port count. An audited step runs the full free pass (its apply
  /// reads dv); otherwise the layout takes what the last apply precomputed. Each string's R0 loads its host
  /// right after its free pass (with its dashpot's free terms while its dash_port names one: free_run's
  /// dash_of, and the layout adds the terms from its contiguous records; the effort follows the same
  /// dash_port, run_apply), and its reaction is computed right before its modes move: the per-bank path's
  /// order.
  template <bool Audit>
  void run_free(const RunSlot& r) noexcept BDSM_NONBLOCKING {
    // Without a pending string effort every interior row of str_ext_ is zero: pass none.
    const double* ext =
        string_ext_pending_ ? &str_ext_[static_cast<std::size_t>(r.first_string) * kMaxBankPorts] : nullptr;
    const StringSlot* const slots = &strings_[static_cast<std::size_t>(r.first_string)];
    auto done = [this, slots](int i, const CBBoundary&) noexcept BDSM_NONBLOCKING {
      add_free_reaction(slots[i]);
    };
    auto dash_of = [slots](int i) noexcept BDSM_NONBLOCKING { return slots[i].dash_port; };
    if (r.engaged > 0)
      run_free_with<Audit, true>(r, ext, done, dash_of);
    else
      run_free_with<Audit, false>(r, ext, done, dash_of);
  }
  /// run_free's dispatch on the run's port count, 1 to 4 (the layout's fused kernels; one port has no
  /// interior port, so no dashpot); Dash: some string of the run runs its dashpot.
  template <bool Audit, bool Dash, class Done, class DashOf>
  void run_free_with(const RunSlot& r, const double* ext, Done& done,
                     DashOf& dash_of) noexcept BDSM_NONBLOCKING {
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

  /// A run's apply: the engaged dashpots' efforts, then the layout's segmented pass, which calls each
  /// string's reaction (string_reaction_step) right before its modes move. The boundaries are advanced
  /// after the banks' apply (apply_phase), as on the per-bank path.
  template <bool Audit>
  void run_apply(const RunSlot& r) noexcept BDSM_NONBLOCKING {
    const int s0 = r.first_string;
    // The engaged dashpots' efforts of the whole run first (dashpot_effort says why that is the
    // same), so that each string's kernel starts on efforts at hand instead of waiting on them.
    if (r.engaged > 0)
      for (int s = s0; s < s0 + r.count; ++s) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
        if (ss.dash_port >= 0) dashpot_effort(s, ss, string_delta(ss));
      }
    run_apply_with<Audit>(
        r, [this, s0](int i) noexcept BDSM_NONBLOCKING { return string_reaction_step<false>(s0 + i); });
  }
  /// run_apply's dispatch on the run's port count, 1 to 4.
  template <bool Audit, class Delta>
  void run_apply_with(const RunSlot& r, Delta&& delta_of) noexcept BDSM_NONBLOCKING {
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

  // -- Phases 4-6: the free terms, the host elimination, the effort solve -----------------------------------

  /// Phase 4, the free terms (the overview's step 1): every bank's free pass with its known efforts; then
  /// every string's in string order (a run's in one segmented pass; a sub-stepped string's R0^(K), set
  /// by substep_begin), each string's free reaction added to its host row as soon as it is known
  /// (R0H_, in string order on every path); then each solver port's start-of-step flow (f_start_).
  template <bool Audit>
  void free_phase() noexcept BDSM_NONBLOCKING {
    // 1. The banks' free passes, their known efforts folded in (not a resting hammer's outside the live set:
    //    the pass would write again what its rows hold).
    for (const int b : lists_.banks) banks_[static_cast<std::size_t>(b)]->free_pass(&bank_ext_[bank_row(b)]);
    // 2. The strings' free passes and hybrid terms, in string order, each loading its host row.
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
    // 3. Every solver port's start-of-step flow.
    start_flows();
  }

  /// Every solver port's start-of-step flow into f_start_, a string port's with its constraint mode
  /// (free_phase's step 3 and the job path's X2: after the free passes, which move flow_now to the last end
  /// flow). The last step's end flows are the start: the two vectors change places, which gives every port
  /// its flow, bit for bit, unless its part was changed between the steps; the ports of the loops read their
  /// parts, and a part outside the live set was not changed (ADR-0003 4.4, "The start flows reused").
  /// f_end_ holds nothing until the apply writes it.
  void start_flows() noexcept BDSM_NONBLOCKING {
    std::swap(f_start_, f_end_);
    for (const int p : lists_.ports) f_start_[static_cast<std::size_t>(p)] = start_flow(p);
  }
  /// Solver port p's start-of-step flow, from its part.
  [[nodiscard]] double start_flow(int p) const noexcept BDSM_NONBLOCKING {
    const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
    return ps.kind == 0 ? banks_[static_cast<std::size_t>(ps.owner)]->flow_now(ps.port)
                        : strings_[static_cast<std::size_t>(ps.owner)].s->flow_now(ps.port);
  }

  /// Phase 5, the host elimination (the overview's step 2): per host row the free velocity change
  /// rhs_h_ = flow_free - flow_now and delta0_ = rhs - MY (Z_H rhs + R0H), the rows' velocity change with
  /// no solver effort; then the free solver-port flows phi_ (e_S = 0). O(rows x loaded rows) per host
  /// block, plus the solver ports.
  void host_free_phase() noexcept BDSM_NONBLOCKING {
    // 1. The rows' free velocity change. R0H, the strings' free reactions on their host rows, was summed
    //    in string order by free_phase.
    for (int h = 0; h < n_hosts_; ++h) {
      const HostSlot& hs = hosts_[static_cast<std::size_t>(h)];
      const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(hs.bank)];
      for (int i = 0; i < hs.count; ++i) {
        const int port = host_port_list_[static_cast<std::size_t>(hs.first + i)];
        rhs_h_[static_cast<std::size_t>(hs.first + i)] = bank.flow_free(port) - bank.flow_now(port);
      }
      // 2. delta0 = M (f_free - f) - MY R0H with M = I - MY Z_H (build_hosts):
      //      delta0 = rhs - MY c,   c_j = Z_j rhs_j + R0H_j,
      //    one product with MY instead of two. c_j is zero off the loaded rows (Z_j = 0, and the strings
      //    there have weight 0), so only the loaded columns j < loaded enter. Column by column, the rows
      //    independent accumulators (MY is symmetric to the bit, so its row j is its column j): row i
      //    starts at rhs_i and, for j = 0, 1, ..., loaded - 1, subtracts MY_ij c_j, c_j = fmadd(Z_j, rhs_j,
      //    R0H_j); each one multiply-add as column_update says. test_cluster.cpp's "the host elimination adds
      //    each row's terms in the documented order and rounding" pins this against a reference sum. It is
      //    the arithmetic of a scalar row-by-row loop, not necessarily that of a compiled one: a compiler may
      //    vectorize a row's sum as an ordered reduction that rounds the products separately (see
      //    host_deltas).
      const auto f = static_cast<std::size_t>(hs.first);
      double* const d = delta0_.data() + hs.first;
      for (int i = 0; i < hs.count; ++i) d[i] = rhs_h_[f + static_cast<std::size_t>(i)];
      for (int j = 0; j < hs.loaded; ++j) {
        const auto g = f + static_cast<std::size_t>(j);
        column_update(hs.count, d, &MY_[hh(hs.first + j, hs.first)], -fmadd(ZH_[g], rhs_h_[g], R0H_[g]));
      }
    }
    // 3. The rows' free motion is known: the keys outside the live set stay there only if it leaves none of
    //    their contacts able to close (cluster_live.hpp); one that must come back joins the loops here.
    if (watches_rows()) live_admit_motion();
    // 4. The free solver-port flows phi of the loops' ports. A port outside the live set has none: its
    //    contact's force is zero whatever its phi.
    for (const int p : lists_.ports) phi_[static_cast<std::size_t>(p)] = free_flow(p);
  }

  /// Solver port p's free end flow phi, after the host elimination: flow_now + delta0 at a bank port on a
  /// host row, flow_free at another bank port, ftilde - G w delta0 at an attached string's port (ftilde
  /// unattached).
  [[nodiscard]] double free_flow(int p) const noexcept BDSM_NONBLOCKING {
    const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
    if (ps.kind == 0) {
      const ModalBank<T>& bank = *banks_[static_cast<std::size_t>(ps.owner)];
      return ps.hidx >= 0 ? bank.flow_now(ps.port) + delta0_[static_cast<std::size_t>(ps.hidx)]
                          : bank.flow_free(ps.port);
    }
    const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
    const double phi = ss.s->ftilde(ps.port);
    return ss.hidx >= 0 ? fmadd(-(ss.s->G(ps.port) * ss.w), delta0_[static_cast<std::size_t>(ss.hidx)], phi)
                        : phi;
  }

  /// Phase 6, the effort solve (the overview's steps 4-6): the linear junctions' lambda0 with every
  /// contact force zero, the contact forces (solve_contacts), then lambda = lambda0 - K F and the
  /// solver-port efforts e_S = -C_L^T lambda - C_C^T F. Reads phi_ and f_start_; writes frel_, lambda_,
  /// F_, the contacts' telemetry and e_S_. O(J^2 + C J + terms) when no contact can close; with one, the
  /// contact solve's iterations.
  void solve_phase() noexcept BDSM_NONBLOCKING {
    const int J = n_junctions_;
    // 1. Linear junctions with contact forces zero: A lambda0 = C phi - r, r = -(k x / g + frel) for a
    //    spring-damper and 0 for a rigid join (frel_ = C f_start, kept for the junctions' update).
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

    // 2. The contact forces F_, with the junctions eliminated (the overview's step 5).
    solve_contacts();

    // 3. Solver-port efforts: lambda = lambda0 - K F per junction, then e_S = -C_L^T lambda - C_C^T F
    //    (a contact with F = 0 adds nothing; a port outside the live set keeps its +0).
    for (const int p : lists_.ports) e_S_[static_cast<std::size_t>(p)] = 0.0;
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
    for (const int c : lists_.contacts) {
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

  // =========================================================================================================
  // Per sample: the contact solve (ADR-0001 5.4)
  // =========================================================================================================
  // Every contact satisfies F_c = Phi_c(d_c, x_c(F)) with x(F) = d + dd_free - (T/2) B F: a contact that
  // is open and cannot close has F_c = 0 = Phi_c exactly. One contact: the safeguarded scalar Newton
  // with its passive fallback, retried when it misses (contact_update_retried). Several: scalar solves
  // (Gauss-Seidel updates) for the contacts whose warm start is poor, then a joint safeguarded Newton on
  // the live contacts, judged on the joint residual G_c = F_c - Phi_c(x_c(F)) with every contact's final
  // force. If that fails: with one live contact its scalar solve's passive force, otherwise a fallback
  // force checked on its predicted work (contact_fallback). The overview's "Why a failed contact solve
  // takes a checked fallback" says why.

  // -- Tolerances and budgets -------------------------------------------------------------------------------

  static constexpr double kContactRelTol = 1e-9;   ///< DESIGN.md: relative tolerance 1e-9
  static constexpr double kContactWarmTol = 1e-3;  ///< warm-start residual that asks for a scalar solve
  /// A sub-stepped group's run is accepted before its last run only if its superposed laws hold to this
  /// relative tolerance (cluster_substep.hpp, substep_accepted): a run accepted at 5.4's 1e-9 leaves force
  /// errors up to 1e-9 that a rerun from the solved flow polishes away (K = 1 then renders ADR-0001's step
  /// to 1e-12, ADR-0002 9.4); the last run is judged at 1e-9.
  static constexpr double kSubstepRelTol = 1e-12;
  /// Iterations of a scalar solve (DESIGN.md: at most 6).
  static constexpr int kScalarIterations = 6;
  /// Further iterations for a missed scalar solve of a lone contact, which continues from its bracket and
  /// next iterate (contact_update_retried). StringKey, the one-key piano of the second milestone, needs up
  /// to 13 in all, 7 of them here (a re-contact at the 100 m/s cap on lambda = 1 s/m felt; with 6, 42 of
  /// 8 448 restrikes during contact at 22.05 kHz failed), and keys with felt exponents of 4-7 up to 16-24,
  /// with the restart. Only a missed step pays for them.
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
  /// The fallback's passivity check: a candidate passes if no contact's predicted work is below
  /// -kPassiveTol of the step's energy scale (passivity_margin), 1000 times tighter than the stability
  /// fuzz's (T4's) per-contact double check of -1e-9 of the audit's step scale, which bounds that scale.
  /// It judges the motion the solver predicts, in double: the prediction's rounding (amplified by
  /// junctions), float banks, and steps whose gross work dwarfs the stored energy escape it (ADR-0001
  /// 5.4, with what each did in the passivity fuzz).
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
  /// A contact whose B_cc is below this fraction of its row's own admittance C_c Yc C_c^T is held by rigid
  /// junctions: its force cannot move it, and the freeze leaves it its law.
  static constexpr double kFreezeRigid = 1e-9;

  // -- Scalar solves ----------------------------------------------------------------------------------------

  /// Finite stiffness >= 0 [N/m] and damping >= 0 [kg/s], not both zero: what add_spring_damper and
  /// set_spring_damper take.
  static bool spring_damper_ok(double stiffness_n_m, double damping_kg_s) noexcept {
    return std::isfinite(stiffness_n_m) && std::isfinite(damping_kg_s) && stiffness_n_m >= 0.0 &&
           damping_kg_s >= 0.0 && stiffness_n_m + damping_kg_s > 0.0;
  }

  /// B(c, d) [m/(N s)]: the stored entry while it is up to date (contact c's or d's row is, or c's
  /// diagonal, and neither's column was left out of a row), else evaluated on demand
  /// (refresh_solver_blocks): the same number either way. With no stale row (n_stale_rows_ 0) and none left
  /// out (n_skipped_columns_ 0) every stored entry is read directly, inline: the solver's loops ask for it.
  [[nodiscard]] BDSM_ALWAYS_INLINE double contact_b(int c, int d) const noexcept BDSM_NONBLOCKING {
    if ((n_stale_rows_ | n_skipped_columns_) == 0) [[likely]]
      return Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(n_contacts_) +
                 static_cast<std::size_t>(d)];
    return contact_b_checked(c, d);
  }
  /// contact_b with some row stale or some entry left out.
  [[nodiscard]] BDSM_NOINLINE double contact_b_checked(int c, int d) const noexcept BDSM_NONBLOCKING {
    const unsigned vc = cvalid_[static_cast<std::size_t>(c)];
    const unsigned vd = cvalid_[static_cast<std::size_t>(d)];
    const bool stored = c == d ? (vc & (unsigned{kRowValid} | kDiagValid)) != 0
                               : ((vc | vd) & kRowValid) != 0 && ((vc | vd) & kColumnSkipped) == 0;
    return stored ? Bc_[static_cast<std::size_t>(c) * static_cast<std::size_t>(n_contacts_) +
                        static_cast<std::size_t>(d)]
                  : contact_b_eval(c, d);
  }

  /// Free compression increment of contact c with every other contact's force in F held:
  /// dd_free_c - (T/2) sum_{d != c} B_cd F_d [m].
  [[nodiscard]] double contact_increment(int c, std::span<const double> F) const noexcept BDSM_NONBLOCKING {
    double ddf = ddf_[static_cast<std::size_t>(c)];
    // A zero force adds nothing (up to the sign of a zero sum), and its entry is not read: the
    // contacts that cannot close cost nothing here, and those outside the live set are not looked at.
    for (const int d : lists_.contacts) {
      const double Fd = F[static_cast<std::size_t>(d)];
      if (d != c && Fd != 0.0) ddf = fmadd(-(0.5 * T_ * contact_b(c, d)), Fd, ddf);
    }
    return ddf;
  }

  /// max_iter, or the testing aid's smaller cap (set_scalar_iteration_limit).
  [[nodiscard]] int iteration_cap(int max_iter) const noexcept BDSM_NONBLOCKING {
    return scalar_iteration_limit_ > 0 && scalar_iteration_limit_ < max_iter ? scalar_iteration_limit_
                                                                             : max_iter;
  }

  /// One Gauss-Seidel update: the scalar solve of contact c with the other forces held, in
  /// at most max_iter iterations. Leaves the scalar solve's flag in state.converged (the
  /// step's outcome replaces it). A missed solve writes where it stopped into *resume, when
  /// given. Returns whether the solve converged.
  bool contact_update(int c, int max_iter = kScalarIterations,
                      ContactResume* resume = nullptr) noexcept BDSM_NONBLOCKING {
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
  void contact_resume(int c, const ContactResume& from, int max_iter) noexcept BDSM_NONBLOCKING {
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

  /// The scalar solve of contact c with the other forces held, retried when it misses: it continues from
  /// its bracket and next iterate for kRetryIterations more, and if that misses too, a fresh solve starts
  /// from the passive force it returned (kScalarIterations). The continuation is for a fast closure, which
  /// converges only linearly from the secant start (7-12 iterations in all for 50-100 m/s throws on
  /// StringKey, the second milestone's key, at 11-22 kHz, 13 for a re-contact at the 100 m/s cap on
  /// lambda = 1 s/m felt; kRetryIterations); the fresh start is for a contact that releases within about
  /// 1e-11 m of x = 0 at the end of the step, where Newton steps leave the bracket and the iterates bisect
  /// toward a root that lies within rounding of the passive bracket end. Leaves the outcome in
  /// state.converged. A converged first solve costs nothing more.
  void contact_update_retried(int c) noexcept BDSM_NONBLOCKING {
    ContactResume where;
    if (contact_update(c, kScalarIterations, &where)) return;
    contact_resume(c, where, kRetryIterations);
    if (!contacts_[static_cast<std::size_t>(c)].state.converged) contact_update(c);
  }

  // -- The joint Newton (several contacts) ------------------------------------------------------------------

  /// The joint residual at a set of forces (joint_residual): the merit sum_c G_c^2, the live contacts, and
  /// whether every contact meets its tolerance.
  struct JointResidual {
    double merit = 0.0;  ///< sum of G_c^2
    int live = 0;        ///< contacts with F > 0 or Phi > 0
    int last_live = -1;  ///< one of them
    bool ok = true;      ///< every |G_c| within tolerance
  };

  /// G_c = F_c - Phi_c(x_c(F)) and Phi_c' for every contact of the live set (a contact outside it has
  /// F_c = Phi_c = Phi_c' = 0, so it adds nothing to the merit and meets every tolerance; live_admit_forces
  /// shows it for these forces first): what the Newton step solves with (joint_step). The tolerance is
  /// rel_tol F_c, plus the rounding of x_c times Phi_c' (it matters only for a tiny force sharing ports with
  /// large ones); the merit and the tolerance use G and Phi' as defined. One exception for the step: a
  /// contact clamped by its damping (Phi = 0 where F_el > 0) whose force misses its tolerance gets the law's
  /// linear extension past the clamp boundary x_cl = d - T k / c, the residual F_c - F_el (c/k) / T (x_c -
  /// x_cl) and the slope F_el (c/k) / T: with Phi' = 0 the step sent its force to zero (ADR-0001 5.4). It
  /// does so only where that extension's root, with the other forces held, is a positive force: where the
  /// damping factor is positive at x0 = x_c + (T/2) B_cc F_c, the contact's end compression without its own
  /// force. Elsewhere the scalar root is F_c = 0 (Phi clamped there too), and Phi' = 0 steps right to it; the
  /// extension's step went far below zero, the projection cut it off there, and the other contacts moved as
  /// if it had not (a force of 1e-17 N that the LU's rounding left beside two of 3.8 N: they overshot by 1.3%
  /// and the line search used up the evaluations).
  JointResidual joint_residual(std::span<const double> F, std::span<double> G,
                               std::span<double> dphi) const noexcept BDSM_NONBLOCKING {
    JointResidual jr;
    for (const int c : lists_.contacts) {
      const auto cu = static_cast<std::size_t>(c);
      const ContactSlot& cs = contacts_[cu];
      // x_c, the end compression with every force in F, and x_scale, the size of the terms it sums (the
      // scale of its rounding).
      double x = cs.d + ddf_[cu];
      double x_scale = std::fabs(cs.d) + std::fabs(ddf_[cu]);
      for (const int d : lists_.contacts) {
        const double Fd = F[static_cast<std::size_t>(d)];
        if (Fd == 0.0) continue;  // adds nothing (up to the sign of a zero x); entry not read
        const double dx = 0.5 * T_ * contact_b(c, d) * Fd;
        x -= dx;
        x_scale += std::fabs(dx);
      }
      // Open at both ends (d <= 0, x <= 0): Phi = Phi' = 0 exactly, with no law evaluation.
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
      // The tolerance: 1e-9 of the force, plus 8 eps of x's scale times Phi' (x's rounding seen as force).
      // Written !(|G| <= tol), so that a NaN residual misses.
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

  /// joint_residual at the forces F (F_ or cscr_), once they leave every contact outside the live set unable
  /// to close (live_admit_forces); a key they do not leave so joins the solve first, with zeros in F, G and
  /// dphi, as in the loops over every contact. (The forces of a hammer solved by itself reach nobody else's
  /// strings; solve_contacts asks for all of them together at the end.)
  JointResidual joint_residual_at(std::span<const double> F, std::span<double> G,
                                  std::span<double> dphi) noexcept BDSM_NONBLOCKING {
    if (n_idle_keys_ > 0 && !solo_solve_) live_admit_forces(F);
    return joint_residual(F, G, dphi);
  }

  /// The joint Newton step on the live contacts at F_, from cg_ and cdphi_ (joint_residual's,
  /// with the clamp boundary's for a contact clamped by its damping):
  /// (I + diag(Phi') (T/2) B_AA) step = -G_A, which is nonsingular because B is PSD and
  /// Phi' >= 0; LU with partial pivoting. A contact is live if F > 0 or Phi > 0 here, or if
  /// it was live at an earlier evaluation of this step (clive_): a contact at its activation
  /// boundary would otherwise leave and rejoin the set from one evaluation to the next. Live
  /// indices go to cidx_, the step to cstep_. Returns the number of live contacts, or -1 if
  /// the step is not finite.
  int joint_step() noexcept BDSM_NONBLOCKING {
    // 1. The live set: F > 0, or a residual that asks for force (G < 0: Phi > F, or a clamped contact's
    //    extension), or live at an earlier evaluation of this step (clive_).
    int m = 0;
    for (const int c : lists_.contacts) {
      const auto cu = static_cast<std::size_t>(c);
      if (F_[cu] > 0.0 || cg_[cu] < 0.0) clive_[cu] = 1;
      if (clive_[cu] != 0) cidx_[static_cast<std::size_t>(m++)] = c;
    }
    if (m == 0) return 0;
    // 2. (I + diag(Phi') (T/2) B_AA) step = -G_A, by LU with partial pivoting.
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
                ///< its passive force stands
    failed,     ///< evaluations exhausted, a Newton step not finite, or a scalar root the joint
                ///< residual does not confirm
  };

  /// One more Newton step from forces that met the joint tolerance, from that evaluated
  /// point (cg_, cdphi_ at F_), as the scalar solve's last step does, so the residual left
  /// in the energy balance is second order. None if the step is not finite.
  void joint_polish() noexcept BDSM_NONBLOCKING {
    // The step, projected onto F >= 0 as every Newton step is.
    const int m = joint_step();
    for (int i = 0; i < m; ++i) {
      const auto ci = static_cast<std::size_t>(cidx_[static_cast<std::size_t>(i)]);
      F_[ci] = std::fmax(0.0, F_[ci] + cstep_[static_cast<std::size_t>(i)]);
    }
  }

  /// Joint safeguarded Newton from F_, with jr, cg_ and cdphi_ at F_: Armijo backtracking on the sum of
  /// squared residuals with projection onto F >= 0, at most kJointEvaluations trial points. A rejected
  /// trial point halves the step length, or quarters it if its merit is above kMeritJump times the
  /// current one (10 kMeritJump after the full step): at simultaneous fast onsets of unison contacts the
  /// gate leaves the first ones carrying nearly the whole load, released once all forces act, and the
  /// Newton accepted t = 1/8 three times in a row, at 4 evaluations each. The scalar solve (retried, with
  /// its passive fallback) when one contact is live. Once the joint residual meets the tolerance the
  /// forces are polished (joint_polish).
  ///
  /// With one live contact the scalar problem is the joint one, and the joint residual decides: converged
  /// if it meets the tolerance (also at a missed scalar solve's passive force, as with one contact);
  /// otherwise passive if the scalar solve missed (its force is passive, and every other contact has
  /// F = Phi = 0, so does no work), and failed if the scalar solve claims a root that the joint residual
  /// does not confirm. Failed also when the evaluations run out or a Newton step is not finite: the forces
  /// are then not passive, and the caller replaces them (contact_fallback).
  JointOutcome joint_newton(JointResidual jr) noexcept BDSM_NONBLOCKING {
    int evals = 0;
    for (;;) {
      // 1. Met: polish once (as the scalar solve's last step), converged.
      if (jr.ok) {
        joint_polish();
        return JointOutcome::converged;
      }
      // 2. Out of evaluations: failed (the fallback follows).
      if (evals >= kJointEvaluations) return JointOutcome::failed;
      const int m = joint_step();
      // No live contact means every G is 0 and jr.ok; it is not only if G is not finite. A
      // Newton step that is not finite (m = -1) ends the Newton: the fallback's Gauss-Seidel
      // sweeps, bounded on their own, take over (a sweep here, counted as one evaluation,
      // let one step run 16 sweeps of up to 9 C law evaluations each).
      if (m <= 0) return JointOutcome::failed;
      if (m == 1) {
        // 3. One live contact: the scalar problem, solved and retried as with one contact.
        const int c1 = cidx_[0];
        contact_update_retried(c1);
        ++evals;
        const bool scalar_ok = contacts_[static_cast<std::size_t>(c1)].state.converged;
        jr = joint_residual_at(F_, cg_, cdphi_);
        if (jr.live == 1 && jr.last_live == c1) {
          if (jr.ok) return JointOutcome::converged;  // also a missed solve's passive force within it
          return scalar_ok ? JointOutcome::failed : JointOutcome::passive;
        }
        continue;
      }
      // 4. Several: a backtracking line search along the projected Newton step, each trial point one
      //    evaluation of the joint residual.
      const auto mu = static_cast<std::size_t>(m);
      double t = 1.0;
      bool accepted = false;
      while (!accepted && evals < kJointEvaluations) {
        ++evals;
        for (const int c : lists_.contacts)
          cscr_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
        for (std::size_t i = 0; i < mu; ++i) {
          const auto ci = static_cast<std::size_t>(cidx_[i]);
          cscr_[ci] = std::fmax(0.0, fmadd(t, cstep_[i], F_[ci]));
          ++contacts_[ci].state.iterations;
        }
        newton_iterations_ += static_cast<std::uint64_t>(m);
        const JointResidual trial = joint_residual_at(cscr_, cg2_, cdphi2_);
        if (trial.ok || trial.merit <= fmadd(-2e-4, t, 1.0) * jr.merit) {
          for (const int c : lists_.contacts)
            F_[static_cast<std::size_t>(c)] = cscr_[static_cast<std::size_t>(c)];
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

  // -- The fallback for a failed multi-contact solve (ADR-0001 5.4) -----------------------------------------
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
  [[nodiscard]] double passivity_margin(double v_start) noexcept BDSM_NONBLOCKING {
    const int C = n_contacts_;
    const double h = 0.5 * T_;
    double w_min = 0.0;
    double v_end = 0.0;
    bool finite = true;
    // Each contact's predicted motion dd = dd_free - (T/2) B F and work (F - F_el) dd (discrete gradient:
    // F_el dd = V(d + dd) - V(d)), and the contacts' stored energy after it.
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
    // The scale (the doc above); a non-finite work or scale gives no margin, and a zero scale a margin of 0
    // or none by the work's sign.
    const double scale = std::fmax(std::fmax(v_start, v_end), gross_lower_bound());
    if (!finite || !std::isfinite(scale)) return -kNoMargin;
    if (!(scale > 0.0)) return w_min >= 0.0 ? 0.0 : -kNoMargin;
    return w_min / scale;
  }

  /// A lower bound of the audit's gross work T sum |e| max(|f_now|, |f_free|, |f_end|) for
  /// the forces in F_: the solver efforts e = -C_L^T lambda - C_C^T F, lambda = lambda0 - K F,
  /// summed at each bank port that is not a host port (whose effort is the solver's alone),
  /// times max(|f_now|, |f_free|) there.
  [[nodiscard]] double gross_lower_bound() noexcept BDSM_NONBLOCKING {
    const int P = n_ports_;
    const int J = n_junctions_;
    const int C = n_contacts_;
    // The candidate's solver efforts, e = -C_L^T (lambda0 - K F) - C_C^T F, then each bank port's sum at its
    // first solver port (gport_), then T |e| max(|f_now|, |f_free|) over the counted ports.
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
  void freeze_matrix(int n) noexcept BDSM_NONBLOCKING {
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
  int freeze_setup() noexcept BDSM_NONBLOCKING {
    const int C = n_contacts_;
    const double h = 0.5 * T_;
    int n = 0;
    // 1. Per contact: its force zeroed; a rigid row (B_cc below kFreezeRigid of its own admittance) left
    //    out; a free one's scale s = ((T/2) B_cc)^-1/2, scaled gap q = s (max(0, -d) - dd_free) and, for
    //    now, its amplification C_c Yc C_c^T / B_cc.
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
    // 2. Each free row's regularization, then the scaled matrix, factored, raising reg if it does not.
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
                     bool project) noexcept BDSM_NONBLOCKING {
    const auto nu = static_cast<std::size_t>(n);
    const auto mu = static_cast<std::size_t>(m);
    for (int it = 0; it < kFreezeRefinements; ++it) {
      // The residual of the unregularized basic equations, rhs + E' z - M z (M holds E' on its diagonal),
      // solved with the regularized factor for the step.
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
      // The forces, projected or not; stop once no force changed by more than eps of the largest.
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
  void freeze_rigid_rows() noexcept BDSM_NONBLOCKING {
    for (int c = 0; c < n_contacts_; ++c)
      if (fz_rigid_[static_cast<std::size_t>(c)] != 0) contact_update(c);
  }

  /// The freeze force into F_, after freeze_setup (n free contacts): the regularized LCP by
  /// lcp_least_index, at most 2 n^2 + 8 pivots (or set_freeze_pivot_limit's), then the
  /// refinement on the basic set with projection, and the rigid rows' laws. False, with F_
  /// unspecified, if the LCP fails: the pivot budget runs out, a basis repeats (a cycle that
  /// only rounding makes), or a basic block does not factor. Leaves lcp_least_index's result
  /// (the pivots, or the reason it failed) in `pivots`.
  bool freeze_lcp(int n, int& pivots) noexcept BDSM_NONBLOCKING {
    const auto nu = static_cast<std::size_t>(n);
    // The pivot budget: 2 n^2 + 8, or the testing aid's (set_freeze_pivot_limit). L of the basic block
    // lands in cjac_, its indices in cpiv_.
    const int budget = freeze_pivot_limit_ >= 0 ? freeze_pivot_limit_ : 2 * n * n + 8;
    int m = 0;
    pivots = n == 0 ? 0
                    : lcp_least_index(n, fz_M_.data(), fz_reg_.data(), fz_q_.data(), kFreezeTol, budget,
                                      fz_z_.data(), fz_basic_.data(), cpiv_.data(), m, cjac_.data(),
                                      cstep_.data());
    if (pivots < 0) return false;
    for (std::size_t i = 0; i < nu; ++i) cg2_[i] = -fz_q_[i];  // the basic equations' right-hand side
    if (m > 0) freeze_refine(n, m, cpiv_.data(), cg2_, true);
    // The scaled forces back to forces, F = s z, every one >= 0.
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
  void freeze_glue(int n) noexcept BDSM_NONBLOCKING {
    const auto nu = static_cast<std::size_t>(n);
    for (int c = 0; c < n_contacts_; ++c) F_[static_cast<std::size_t>(c)] = 0.0;
    for (std::size_t i = 0; i < nu * nu; ++i) cjac_[i] = fz_M_[i];
    (void)la::cholesky_factor(cjac_.data(), n);  // freeze_setup factored this matrix
    // The right-hand side s dd_free of the free contacts, solved, then refined without projection.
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
  void fallback_keep(double margin, double& best) noexcept BDSM_NONBLOCKING {
    if (!(margin > best)) return;
    best = margin;
    for (int c = 0; c < n_contacts_; ++c)
      fb_best_[static_cast<std::size_t>(c)] = F_[static_cast<std::size_t>(c)];
  }

  /// A failed joint solve's forces: the candidates above, in order. Returns true if the
  /// Gauss-Seidel sweeps met the joint tolerance after all (the step converged). Every contact takes part, so
  /// every key joins the solve first (live_join_all): the predicted works and the freeze are over all of
  /// them.
  bool contact_fallback() noexcept BDSM_NONBLOCKING {
    const int C = n_contacts_;
    live_join_all();
    double v_start = 0.0;  // the contacts' stored energy before the step
    for (int c = 0; c < C; ++c) {
      const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      v_start += cs.law.potential(cs.d);
    }
    law_evaluations_ += static_cast<std::uint64_t>(C);
    double best = -kNoMargin;
    // 1. Up to kFallbackSweeps Gauss-Seidel sweeps, each checked: converged after all, taken if passive,
    //    else kept as the best candidate so far.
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
    // 2. The freeze, then the glue, each checked; with neither passing (or the matrix never factoring),
    //    the best candidate, unverified.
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

  /// Several contacts: each hammer's by themselves if all of them stay with theirs (solo_all_: the overview's
  /// step 5), else all together (a touch close to a string's end is among them). A hammer that cannot close
  /// has the forces 0, which it was given as its warm start. True if every solve met the tolerance, or the
  /// fallback's sweeps did. Otherwise the forces are a fallback's: a single live contact's passive scalar
  /// force, or, once one solve has failed, a candidate for all contacts chosen by its predicted work
  /// (contact_fallback), passive within the check when one passes it. Test: test_local_touch.cpp's "each
  /// hammer is solved by itself".
  bool solve_coupled_contacts() noexcept BDSM_NONBLOCKING {
    const std::span<const int> all = lists_.contacts;
    for (const int c : all) clive_[static_cast<std::size_t>(c)] = 0;
    JointOutcome worst = JointOutcome::converged;
    if (!solo_all_) {
      worst = solve_together();
    } else {
      solo_solve_ = true;
      for (std::size_t i = 0, end = 0; i < all.size(); i = end) {
        // The contacts all[i] .. all[end - 1] of one hammer.
        bool can_close = false;
        for (end = i; end < all.size() &&
                      solo_[static_cast<std::size_t>(all[end])] == solo_[static_cast<std::size_t>(all[i])];
             ++end) {
          const auto cu = static_cast<std::size_t>(all[end]);
          can_close = can_close || contacts_[cu].d > 0.0 || contacts_[cu].d + ddf_[cu] > 0.0;
        }
        if (!can_close) continue;
        lists_.contacts = all.subspan(i, end - i);
        worst = std::max(worst, solve_together());
      }
      lists_.contacts = all;
      solo_solve_ = false;
    }
    if (worst == JointOutcome::failed) return contact_fallback();
    return worst == JointOutcome::converged;
  }

  /// The contacts of lists_ as one system. The joint residual at the warm start picks the contacts whose warm
  /// start is poor (onset, release, a clamp: |G| > kContactWarmTol of the force), and those
  /// get a scalar solve with the other forces held (retried), whose bracket, root-side test
  /// and log-x variable put them in the right region; F-space joint Newton would crawl
  /// there. Then the joint Newton, judged on the joint residual.
  JointOutcome solve_together() noexcept BDSM_NONBLOCKING {
    // 1. The gate: at the warm start, a scalar solve (retried) for each contact whose residual is above
    //    kContactWarmTol of its force or Phi (onset, release, a clamp).
    JointResidual jr = joint_residual_at(F_, cg_, cdphi_);
    if (!jr.ok) {
      bool updated = false;
      for (const int c : lists_.contacts) {
        // cg_ is from the warm start: after an earlier update it is a hint, not exact.
        const auto cu = static_cast<std::size_t>(c);
        const double scale =
            std::fmax(std::fmax(std::fabs(F_[cu]), std::fabs(F_[cu] - cg_[cu])), kContactTinyForce);
        if (!(std::fabs(cg_[cu]) > kContactWarmTol * scale)) continue;
        contact_update_retried(c);
        updated = true;
      }
      if (updated) jr = joint_residual_at(F_, cg_, cdphi_);
    }
    // 2. The joint Newton.
    return joint_newton(jr);
  }

  /// The contact forces F_ of the step (ADR-0001 5.4; the overview's step 5), after the junctions' lambda0:
  /// per contact a = C_C phi - W lambda0 (a_c_) and dd_free = (T/2)(C_C f_start + a) (ddf_), a warm start,
  /// and whether it can close; if none can, F = 0 exactly and nothing is solved. Else the scalar solve (one
  /// contact) or solve_coupled_contacts (several), judged by the joint residual; a failed step counts
  /// once in newton_failures. Last, each contact's telemetry from the final forces. Nothing but the setup
  /// runs unless a contact can close. Every loop is over the live set: a contact outside it cannot close, its
  /// force is +0 and its telemetry stays as live_leave and the idle tail keep it (cluster_live.hpp).
  void solve_contacts() noexcept BDSM_NONBLOCKING {
    const int C = n_contacts_;
    const int J = n_junctions_;
    if (C == 0) return;
    bool any_can_close = false;
    // 1. Per contact: its free end rate a and free increment dd_free with the junctions eliminated, a warm
    //    start, and whether it can close (closed now, or closing with no force).
    for (const int c : lists_.contacts) {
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
      if (live_check_ != LiveCheck::off) live_check_open(F_);
      for (const int c : lists_.contacts) {
        ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
        cs.state.active = false;
        cs.state.converged = true;
        cs.state.start_compression = cs.d;
        cs.state.free_increment = ddf_[static_cast<std::size_t>(c)];
        cs.state.half_T_b = 0.5 * T_ * contact_b(c, c);
      }
      return;
    }
    // 2. The solve: the scalar one for a lone contact, the coupled one for several.
    bool converged = true;
    if (C == 1) {
      contact_update_retried(0);
      // Judged as with several contacts, by the joint residual: a missed scalar solve whose
      // passive force meets that tolerance converged after all. The scalar step test has no
      // rounding term, and near the damping clamp the residual's rounding, Phi' times an ulp
      // of x, exceeds 1e-9 F (a fast release whose force decays through the floor).
      converged = contacts_[0].state.converged || joint_residual_at(F_, cg_, cdphi_).ok;
    } else {
      converged = solve_coupled_contacts();
    }
    if (!converged) ++newton_failures_;  // once per step
    // 3. State from the final forces: the active set, the step's outcome, and each contact's scalar problem
    //    given the others' final forces. (Only a glued contact can carry a negative force; it counts as
    //    active, open or not.) The final forces may differ from the last ones judged (the polish), so the
    //    keys outside the live set are asked once more.
    if (n_idle_keys_ > 0) live_admit_forces(F_);
    for (const int c : lists_.contacts) {
      ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
      const double ddf = contact_increment(c, F_);
      cs.state.active = F_[static_cast<std::size_t>(c)] != 0.0 || cs.d > 0.0 || cs.d + ddf > 0.0;
      cs.state.converged = cs.state.active ? converged : true;
      cs.state.start_compression = cs.d;
      cs.state.free_increment = ddf;
      cs.state.half_T_b = 0.5 * T_ * contact_b(c, c);
    }
  }

  // =========================================================================================================
  // Per sample: the host deltas and the apply phase
  // =========================================================================================================

  /// The host deltas of the solved efforts (the overview's step 7): ge = e_S at a host-row bank port and
  /// -w G e_S at an attached string's port, then delta = delta0 + M Y_H ge per host block (apply_phase;
  /// the sub-stepped path reads them after each host solve, substep_passes).
  void host_deltas() noexcept BDSM_NONBLOCKING {
    // 1. The solver efforts that reach each host row (none from a port outside the live set: its e_S is +0).
    for (int g = 0; g < n_hport_; ++g) ge_[static_cast<std::size_t>(g)] = 0.0;
    for (const int p : lists_.ports) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const double e = e_S_[static_cast<std::size_t>(p)];
      if (e == 0.0) continue;
      if (ps.kind == 0 && ps.hidx >= 0) {
        ge_[static_cast<std::size_t>(ps.hidx)] += e;  // a junction's or a contact's effort at a host port
      } else if (ps.kind == 1) {
        const StringSlot& ss = strings_[static_cast<std::size_t>(ps.owner)];
        if (ss.hidx >= 0)
          ge_[static_cast<std::size_t>(ss.hidx)] =
              fmadd(-(ss.w * ss.s->G(ps.port)), e, ge_[static_cast<std::size_t>(ss.hidx)]);
      }
    }
    // 2. delta = delta0 + MY ge, block by block.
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

  /// The apply's effort rows (apply_phase's step 2; the job path's X3): every row cleared, only the slots its
  /// part uses, then e_S added at its port in port order (several solver ports may share a slot), so that a
  /// row's board effort, onto which the strings' reactions are chained next, starts from the scattered e_S. A
  /// bank or a port outside the live set keeps its +0.
  void scatter_efforts() noexcept BDSM_NONBLOCKING {
    for (const int b : lists_.banks) {
      double* e = &bank_eff_[bank_row(b)];
      for (int k = 0, n = banks_[static_cast<std::size_t>(b)]->ports(); k < n; ++k) e[k] = 0.0;
    }
    for (int s = 0; s < n_strings_; ++s)
      clear_interior(&str_eff_[static_cast<std::size_t>(s) * kMaxBankPorts],
                     strings_[static_cast<std::size_t>(s)].pi);
    for (const int p : lists_.ports) {
      const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
      const double e = e_S_[static_cast<std::size_t>(p)];
      if (ps.kind == 0)
        bank_eff_[bank_row(ps.owner) + static_cast<std::size_t>(ps.port)] += e;
      else
        str_eff_[static_cast<std::size_t>(ps.owner) * kMaxBankPorts + static_cast<std::size_t>(ps.port)] += e;
    }
  }
  /// Solver port p's actual end-of-step flow, from its part (a string port's with its advanced v_b).
  [[nodiscard]] double end_flow(int p) const noexcept BDSM_NONBLOCKING {
    const PortSlot& ps = ports_[static_cast<std::size_t>(p)];
    return ps.kind == 0 ? banks_[static_cast<std::size_t>(ps.owner)]->flow_end(ps.port)
                        : strings_[static_cast<std::size_t>(ps.owner)].s->flow_end(ps.port);
  }
  /// The known efforts are spent: their rows cleared for the next step (apply_phase's step 10; the job path's
  /// X6). A bank outside the live set has none: an effort brings its key back at the step's start.
  void clear_known_efforts() noexcept BDSM_NONBLOCKING {
    for (const int b : lists_.banks) {
      double* e = &bank_ext_[bank_row(b)];
      for (int k = 0, n = banks_[static_cast<std::size_t>(b)]->ports(); k < n; ++k) e[k] = 0.0;
    }
    bank_ext_pending_ = false;
    if (string_ext_pending_) {
      for (int s = 0; s < n_strings_; ++s)
        clear_interior(&str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts],
                       strings_[static_cast<std::size_t>(s)].pi);
      string_ext_pending_ = false;
    }
  }

  /// String s's audited boundary terms of the step just applied, added to the step's sums in this order:
  /// its engaged dashpot's dissipation T c fbar_d^2 (into dissipated and damper), its gross work T |Rbar|
  /// max(|v_b|, |v_b+|) (into gross, one multiply-add), and the external work of its interior ports'
  /// known efforts through the constraint mode, T (sum_i e_i psi_i) vbar_b (into ext_work, one
  /// multiply-add; the modes' share is in the bank's own audit). Everything comes from the string's
  /// stored state once its boundary has advanced (CBString::advance): its reaction Rbar and start
  /// velocity vb0 (string_reaction_step), the advanced v_b+ (the boundary record's v_b, exactly the
  /// vb1 the advance assigned), the dashpot port's end flow (CBString::flow_end, which reads that v_b+),
  /// and the bank's stored known efforts. So it gives the same bits right after the string's advance
  /// (apply_phase's step 6) or after every string's, as a fold over the strings in string order (the
  /// job path's audited fold, the P3 plan's F5): the sums are chains, and their order is the audit's
  /// (ADR-0003 2.2). Per sample, audited steps only; O(interior ports).
  void boundary_audit(int s, double& dissipated, double& damper, double& gross,
                      double& ext_work) const noexcept BDSM_NONBLOCKING {
    const StringSlot& ss = strings_[static_cast<std::size_t>(s)];
    const double vb1 = ss.bd->v_b;  // v_b+, as the advance assigned it
    if (ss.dash_port >= 0) {        // the dashpot's T c fbar_d^2, its end flow with psi_d v_b+
      const CBDashpot& dash = *dslots_[static_cast<std::size_t>(s)].dash;
      const double other = dash.pair ? ss.s->flow_end(ss.dash_port + 1) : 0.0;
      const double dd = CBString<T>::dashpot_dissipation(dash, T_, ss.s->flow_end(ss.dash_port), other);
      dissipated += dd;
      damper += dd;
    }
    gross = fmadd(T_ * std::fabs(ss.reaction), std::fmax(std::fabs(ss.vb0), std::fabs(vb1)), gross);
    // External work at interior ports includes the constraint-mode motion psi * vbar_b.
    double ext_psi = 0.0;
    for (int i = 0; i < ss.pi; ++i) ext_psi = fmadd(ss.s->bank().external_effort(i), ss.s->psi(i), ext_psi);
    ext_work = fmadd(T_ * ext_psi * 0.5, ss.vb0 + vb1, ext_work);
  }

  /// Phase 8, the apply: every part moves with the solved efforts. Per string in string order: its delta,
  /// its dashpot's effort, its reaction (loading its host port) and its modes; then every bank, host
  /// banks included, with its efforts; then every boundary onto its host's actual end flow, the
  /// solver-port end flows, the junctions' extensions and the contacts' compressions, which advance with
  /// the actual flows; the known efforts cleared; and, with Audit, the step's audit (ClusterAudit).
  template <bool Audit>
  void apply_phase() noexcept BDSM_NONBLOCKING {
    // 1. Host deltas with the solved efforts (already formed by substep_passes after its last solve).
    if (!deltas_fresh_) host_deltas();
    deltas_fresh_ = false;
    // 2. The effort rows start with the solver-port efforts at their ports.
    scatter_efforts();
    // 3. Strings, in order: delta, reaction, apply; their reactions load the hosts. Attachment is decided
    //    by hidx (set by prepare), for the reaction and the boundary sync alike. A run does the same for
    //    each of its strings (run_apply). The audit's sums below are read only by step<true>
    //    (maybe_unused: step<false> never reads them, which compilers may flag; MSVC's C4189).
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
    // 4. The strings' banks' audits (a sub-stepped string's group books its own at its commit).
    if constexpr (Audit) {
      for (int s = 0; s < n_strings_; ++s) {  // in string order, as the per-bank path adds them
        if (strings_[static_cast<std::size_t>(s)].sub >= 0) continue;  // substep_commit audits its group
        const BankStepAudit& au = strings_[static_cast<std::size_t>(s)].s->bank().last_audit();
        dissipated += au.dissipated;
        ext_work += au.ext_work;
        gross += au.gross_work;
      }
    }
    // 5. Every bank, in bank order: a host's efforts now hold every string's -w Rbar, so its end flow is
    //    flow_now + delta to rounding. (A resting hammer outside the live set would end where it is.)
    for (const int b : lists_.banks) {
      ModalBank<T>* bank = banks_[static_cast<std::size_t>(b)];
      bank->template apply<Audit>(&bank_eff_[bank_row(b)]);
      if constexpr (Audit) {
        dissipated += bank->last_audit().dissipated;
        ext_work += bank->last_audit().ext_work;
        gross += bank->last_audit().gross_work;
        high_band += bank->last_audit().element_dissipated;
      }
    }
    // 6. Boundaries follow the hosts' actual end-of-step port velocities (no drift between a string's copy
    //    of v_b and its host).
    for (int s = 0; s < n_strings_; ++s) {
      StringSlot& ss = strings_[static_cast<std::size_t>(s)];
      // An unattached string keeps its boundary velocity: 0 unless a group holds it at its step's
      // mean flow (the fast side of a sub-stepped string, ADR-0002 6.2).
      const double vb1 = ss.hidx >= 0
                             ? ss.w * banks_[static_cast<std::size_t>(ss.host)]->flow_end(ss.host_port)
                             : ss.bd->v_b;
      CBString<T>::advance(*ss.bd, vb1);  // = ss.s->advance_boundary(vb1)
      // Its audited boundary terms, from the state just advanced (boundary_audit: the job path's too).
      if constexpr (Audit) boundary_audit(s, dissipated, damper, gross, ext_work);
    }
    // 7. Actual end-of-step solver-port flows; junction and contact states advance with them. (Outside the
    //    live set, a contact's idle tail reads its ports' flows, step 9.)
    for (const int p : lists_.ports) f_end_[static_cast<std::size_t>(p)] = end_flow(p);
    // The solve's prediction against the actual end flows, phi + Yc e_S against f_end (rounding level).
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
    // 8. Junctions: a spring-damper's extension x+ = x + T fbar_rel and its damper's T c fbar^2; a rigid
    //    join's work, T lambda fbar_rel, the audit's constraint_work.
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
    // 9. Contacts: the compression advances with the actual flows, d+ = d + (T/2)(rate + rate+), keeping
    //    it consistent with the banks bit for bit; the force history moves on. Read only by step<true>
    //    (maybe_unused: step<false> never reads them, which compilers may flag; MSVC's C4189).
    [[maybe_unused]] double contact_diss = 0.0;
    [[maybe_unused]] double contact_actual = 0.0;
    [[maybe_unused]] double contact_actual_min = 0.0;
    for (const int c : lists_.contacts) {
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
        // min_num, not std::fmin: two zeros' sign by the source, so the job path's copy agrees (fp.hpp).
        contact_actual_min = c == 0 ? w : min_num(contact_actual_min, w);
      }
      cs.d += dd;
      cs.F_prev2 = cs.F_prev;
      cs.F_prev = F;
      cs.state.force = F;
      cs.state.compression = cs.d;
      cs.state.rate = rate1;
    }
    //    The contacts outside the live set, and what the next sample's set rests on (cluster_live.hpp).
    if (watches_rows()) live_end();
    // 10. The known efforts are spent: clear them for the next step.
    clear_known_efforts();
    // 11. The audit, the laws' contact dissipation counted in `dissipated`.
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

  // =========================================================================================================
  // Internals: the uninitialized state
  // =========================================================================================================

  /// Zero of everything, an uninitialized cluster's capacity (every add_* then refuses).
  static constexpr Capacity no_capacity() noexcept {
    static_assert(sizeof(Capacity) == 16 * sizeof(int), "a new field of Capacity needs its zero here");
    return Capacity{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  }
  /// The uninitialized state (init's starting point and its failure result): zero capacity, no
  /// components, no storage, nothing prepared, every counter at zero. Not reset: the testing aids'
  /// settings (host_refresh_, forced_method_, runs_enabled_, freeze_pivot_limit_,
  /// scalar_iteration_limit_, live_mode_, live_check_), the commit hook, and the list of held groups
  /// (release_groups empties it).
  void reset_uninitialized() noexcept {
    initialized_ = false;
    prepared_ = false;
    cap_ = no_capacity();
    plan_.forget();
    n_banks_ = n_strings_ = n_ports_ = n_junctions_ = n_contacts_ = n_terms_ = 0;
    n_wide_ports_ = 0;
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
    bank_ext_pending_ = false;
    n_skipped_columns_ = 0;
    n_live_keys_ = n_idle_keys_ = 0;
    live_cursor_ = 0;
    live_motion_ = live_last_ = live_speed_ = 0.0;
    live_mobility_ = -1.0;
    live_least_ = live_forces_ = std::numeric_limits<double>::infinity();
    live_steps_ = live_recalls_ = live_disagreements_ = 0;
    lists_ = live_set_ = StepLists{};
    live_keys_ = {};
    live_contacts_ = {};
    live_terms_ = {};
    live_reach_ = {};
    n_quiet_ = n_awake_ = quiet_cursor_ = group_begins_ = 0;
    quiet_next_ = -1;
    quiet_least_ = std::numeric_limits<double>::infinity();
    rates_behind_ = contact_set_ = false;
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
        &fz_s_,     &fz_q_,     &fz_z_,    &fz_reg_,  &fb_best_, &fb_eff_, &scratch_, &wb_,    &bport_z_};
    for (std::span<double>* s : doubles) *s = {};
    std::span<int>* const ints[] = {
        &cidx_,       &cpiv_,       &clive_,     &fz_basic_,    &fz_rigid_,    &gport_,
        &iscratch_,   &hmem_,       &hfirst_,    &wrow_,        &pend_list_,   &every_,
        &live_banks_, &live_ports_, &live_rows_, &key_of_bank_, &key_of_port_, &key_of_contact_,
        &bank_row_,   &bank_room_,  &bport_row_, &awake_,       &solo_};
    for (std::span<int>* s : ints) *s = {};
    std::span<std::uint8_t>* const bytes[] = {&pend_kind_, &row_dirty_, &cvalid_};
    for (std::span<std::uint8_t>* s : bytes) *s = {};
  }

  // =========================================================================================================
  // State and storage: the data members
  // =========================================================================================================

  // -- Capacity, rate and counts ----------------------------------------------------------------------------
  Capacity cap_ = no_capacity();  ///< zero until init succeeds: every add_* refuses
  double fs_ = 48000.0;           ///< the sample rate fs [Hz], from init (48 kHz before)
  double T_ = 1.0 / 48000.0;      ///< the step T = 1/fs [s]
  /// Parts added: banks, strings, solver ports, junctions, contacts, and constraint-row entries
  /// (terms_[0, n_terms_)).
  int n_banks_ = 0, n_strings_ = 0, n_ports_ = 0, n_junctions_ = 0, n_contacts_ = 0, n_terms_ = 0;
  int n_wide_ports_ = 0;  ///< ports of the wide banks added (Capacity::wide_ports)
  /// Host banks and host rows (build_hosts: prepare(), refresh_hosts(), a rebuild).
  int n_hosts_ = 0, n_hport_ = 0;
  int host_refresh_ = kHostRefreshUpdates;  ///< set_host_refresh_updates (a testing aid: not reset by init)

  // -- The host update service ------------------------------------------------------------------------------
  // Staged strings, the absolute sample counter, the last update, the forced path (a testing aid) and
  // the commit hook (neither reset by init).
  int n_pend_ = 0;        ///< staged strings (pend_list_[0, n_pend_))
  int n_committed_ = 0;   ///< strings the current update committed (pend_list_[0, n_committed_))
  int n_stale_rows_ = 0;  ///< contacts whose stored Schur row is stale (contact_b's fast path at 0)
  /// Contacts outside the live set that some stored row lacks an entry of (kColumnSkipped; the same fast
  /// path).
  int n_skipped_columns_ = 0;
  /// The absolute index of the next step (sample_time()): host updates land on its multiples of 32.
  std::int64_t sample_time_ = 0;
  /// What the last host update did (last_host_update()).
  HostUpdateReport last_host_update_;
  /// The forced update path (set_host_update_method; automatic: the cost model's).
  HostUpdateMethod forced_method_ = HostUpdateMethod::automatic;
  StringCommitFn commit_fn_ = nullptr;  ///< the commit hook (set_string_commit_hook; nullptr: none)
  void* commit_ctx_ = nullptr;          ///< the hook's context
  double host_min_pivot_ = 0.0;         ///< smallest Cholesky pivot of the last full build (host_min_pivot)

  // -- Runs, the sleep tick and the flags -------------------------------------------------------------------
  /// String runs formed by the last prepare().
  int n_runs_ = 0;
  /// Prepared steps since the last sleep tick (step(): 0 .. kControlPeriod - 1).
  int tick_ = 0;
  /// init has succeeded.
  bool initialized_ = false;
  /// prepare() has succeeded since the last change: step() runs.
  bool prepared_ = false;
  bool runs_enabled_ = true;         ///< set_string_runs (a testing aid: not reset by init)
  bool string_ext_pending_ = false;  ///< external_string_effort since the last step (rows to clear)
  bool bank_ext_pending_ = false;    ///< external_bank_effort since the last step (live_begin looks where)
  /// A sub-stepped group's fast cluster, while its host holds it (with owner_: set by the host's
  /// substep_prepare, cleared with it): its strings' dashpots are the group's committed records
  /// (sync_dashpot_record), which its admittance entries (string_y) and its strings' reactions
  /// (StringSlot::G) read too.
  bool committed_dash_ = false;
  /// The host cluster that holds this one as a group's fast cluster, from the host's prepare() (once it
  /// has prepared it) until the host's init() (release_groups), or until a prepare() of the host that this
  /// cluster's own prepare() fails (substep_prepare): every configuration call and the update service
  /// refuse meanwhile (add_substep_group's "Holding."), so the host's step never meets it unprepared and no
  /// step checks it.
  const Cluster* owner_ = nullptr;
  /// The groups this cluster holds (SubstepGroup::holder_, set with their fast clusters' owner_), listed
  /// through SubstepGroup::next_held_: in object memory, so that init() releases them without reading the
  /// arena of the previous init (release_groups).
  SubstepGroup<T>* held_groups_ = nullptr;

  // -- The contact solve's counters, limits and the audit ---------------------------------------------------
  std::uint64_t newton_failures_ = 0;     ///< newton_failures()
  std::uint64_t newton_iterations_ = 0;   ///< newton_iterations()
  std::uint64_t contact_sweeps_ = 0;      ///< contact_fallback_sweeps()
  std::uint64_t contact_freezes_ = 0;     ///< contact_freezes()
  std::uint64_t contact_glues_ = 0;       ///< contact_glues()
  std::uint64_t contact_unverified_ = 0;  ///< contact_unverified()
  /// contact_law_evaluations(); mutable for joint_residual, which is const otherwise.
  mutable std::uint64_t law_evaluations_ = 0;
  int freeze_pivot_limit_ = -1;     ///< < 0: 2 n^2 + 8 (set_freeze_pivot_limit; not reset by init)
  int scalar_iteration_limit_ = 0;  ///< <= 0: none (set_scalar_iteration_limit; not reset by init)
  ClusterAudit audit_;              ///< the last audited step's record (last_audit())

  // -- Arena arrays: the parts and their slots --------------------------------------------------------------
  // Every span below is carved by init from its arena (sizes from the Capacity), in storage_bytes'
  // order, and points nowhere while the cluster is uninitialized.
  std::span<ModalBank<T>*> banks_;     ///< the banks (not owned), in add order
  std::span<StringSlot> strings_;      ///< one slot per string
  std::span<DashSlot> dslots_;         ///< per string: the dashpot the step runs
  std::span<RunSlot> runs_;            ///< the string runs, at most one per string
  std::span<PortSlot> ports_;          ///< the solver ports
  std::span<JunctionSlot> junctions_;  ///< the linear junctions
  std::span<ContactSlot> contacts_;    ///< the contacts
  std::span<Term> terms_;              ///< every constraint row's terms, row after row
  std::span<HostSlot> hosts_;          ///< the host blocks, one per host bank
  std::span<int> host_port_list_;      ///< per host row its bank port

  // -- Arena arrays: per-sample vectors and the solver blocks -----------------------------------------------
  /// The effort rows, kMaxBankPorts slots per string or bank, a wide bank's as many as it has ports: the
  /// known efforts of the next step (bank_ext_, str_ext_: interior ports) and the efforts the apply hands
  /// each part (bank_eff_, str_eff_).
  std::span<double> bank_ext_, bank_eff_, str_ext_, str_eff_;
  std::span<int> bank_row_;   ///< per bank: where its row starts in bank_ext_ and in bank_eff_ (bank_row)
  std::span<int> bank_room_;  ///< per bank: the slots of that row, kMaxBankPorts or a wide bank's ports
  /// The solver blocks: A_ (J x J, A's Cholesky factor in place), W_ (C x J), K_ (C x J: K transposed),
  /// Bc_ (C x C, the Schur complement B), and per host block Y_H (YH_) and M Y_H (MY_), H x H row-major
  /// with leading dimension host_ports (hh).
  std::span<double> A_, W_, K_, Bc_, YH_, MY_;
  /// Per host row: Z_H (ZH_); factor_host's Z^1/2 of the loaded rows (hu_); and the per-sample vectors
  /// rhs_h_ (flow_free - flow_now), R0H_ (the strings' free reactions), delta0_ (the free elimination),
  /// delta_ (with the solver efforts) and ge_ (the solver efforts on the row).
  std::span<double> ZH_, hu_, rhs_h_, R0H_, delta0_, delta_, ge_;
  /// Per solver port: phi_ (the free end flow), f_start_ (the start flow), f_end_ (the actual end flow) and
  /// e_S_ (the solved effort).
  std::span<double> phi_, f_start_, f_end_, e_S_;
  /// Per junction: lambda_ (lambda0 during the contact solve, then the force), rhs_j_ (C phi - r, then
  /// scratch of the contact matrices) and frel_ (the start relative flow, C f_start).
  std::span<double> lambda_, rhs_j_, frel_;
  /// Per contact: F_ (the force), a_c_ (a, the free end rate with the junctions; kept, read by nothing),
  /// ddf_ (dd_free) and cscr_ (the line search's trial forces).
  std::span<double> F_, a_c_, ddf_, cscr_;
  /// Joint contact Newton: residuals and slopes (current cg_, cdphi_; trial cg2_, cdphi2_), the step
  /// (cstep_) and its matrix (cjac_, C x C), per contact; the live set (cidx_), the pivots (cpiv_) and the
  /// contacts live once this step (clive_).
  std::span<double> cg_, cg2_, cdphi_, cdphi2_, cstep_, cjac_;
  /// The live set's indices, the LU pivots (and the LCP's basic indices), the live-once flags.
  std::span<int> cidx_, cpiv_, clive_;
  std::span<int> solo_;      ///< per contact the first one of its hammer, or -1 (find_solos)
  bool solo_all_ = false;    ///< every contact of the cluster stays with its hammer (judge_solos)
  bool solo_solve_ = false;  ///< the solve in progress is of one hammer's contacts, whose strings keep them
  /// Freeze fallback: the scaled LCP matrix M; per contact the scale s; per free contact (in cidx_ order)
  /// the scaled gap q, force z and regularization; per contact the best candidate's force; per solver port
  /// a candidate's effort (fb_eff_).
  std::span<double> fz_M_, fz_s_, fz_q_, fz_z_, fz_reg_, fb_best_, fb_eff_;
  /// Per free contact the LCP's basic flag; per contact the rigid flag; per solver port the
  /// representative of its bank port for the gross work (-1: not counted).
  std::span<int> fz_basic_, fz_rigid_, gport_;
  std::span<double> scratch_;  ///< factor_host's Cholesky factor (sized max(P, J, C, H)^2)
  std::span<int> iscratch_;    ///< carved and counted by required_bytes, read by nothing
  std::span<double> bport_z_;  ///< build_hosts: per port of the bank at hand, its Z_H
  std::span<int> bport_row_;   ///< build_hosts: per port of the bank at hand, its host row, or none yet
  /// Host update service: the strings of each host row in string order (hmem_, row a's at
  /// [hfirst_[a], hfirst_[a + 1])); per string the staged list (pend_list_), Z and kind; per row the
  /// touched flag; the Woodbury scratch (wb_: U, V, G, L, h, H^2 each; c, neg, dZ, the new Z, H each) and
  /// its rows (wrow_); per contact the validity of its stored Schur row and diagonal (cvalid_).
  std::span<int> hmem_, hfirst_, wrow_, pend_list_;
  /// Per string the staged Z (pend_z_); the Woodbury scratch (wb_).
  std::span<double> pend_z_, wb_;
  /// Per string the staging kind, per row the touched flag, per contact the Schur validity.
  std::span<std::uint8_t> pend_kind_, row_dirty_, cvalid_;

  // =========================================================================================================
  // Sub-stepped components (ADR-0002 6.2-6.7; cluster_substep.hpp defines the functions)
  // =========================================================================================================
  std::span<SubstepGroup<T>*> groups_;  ///< the groups added since init (not owned)
  int n_groups_ = 0;                    ///< groups added (add_substep_group)
  int last_solves_ = 0;                 ///< host solves of the last step (substep_last_solves)
  int max_solves_ = 0;                  ///< the most host solves of any step (substep_max_solves)
  /// A fast cluster's warm starts for the contacts of its next step (a group's rerun), or nullptr: set by
  /// its host around each sub-step of a rerun (substep_run), read by solve_contacts.
  const double* warm_override_ = nullptr;
  bool deltas_fresh_ = false;  ///< delta_ holds the last solve's host deltas (substep_passes)

  // =========================================================================================================
  // The live set (ADR-0003 4.4; cluster_live.hpp defines the functions)
  // =========================================================================================================

  /// What this step's loops go through: live_set_, or everything (an audited step, `shadow`, no key left
  /// out).
  StepLists lists_;
  /// The live set: every bank, solver port and contact but those of the idle keys.
  StepLists live_set_;
  /// The identity 0, 1, 2, ... (every_), and the memory of live_set_'s three lists.
  std::span<int> every_, live_banks_, live_ports_, live_rows_;
  /// Per bank, solver port and contact, its key in live_keys_, or -1: always in the live set.
  std::span<int> key_of_bank_, key_of_port_, key_of_contact_;
  std::span<LiveKey> live_keys_;          ///< the keys the set may leave out, in bank order
  std::span<LiveContact> live_contacts_;  ///< their contacts, key by key, in contact order
  std::span<LiveTerm> live_terms_;        ///< those contacts' terms
  std::span<LiveReach> live_reach_;       ///< what the bound reads of each term
  int n_live_keys_ = 0;                   ///< keys in live_keys_
  int n_idle_keys_ = 0;                   ///< of them, the idle ones
  int live_cursor_ = 0;                   ///< the key the next search for a certificate starts at
  LiveSet live_mode_ = LiveSet::on;       ///< set_live_set (a testing aid: not reset by init)
#if defined(NDEBUG)
  LiveCheck live_check_ = LiveCheck::off;  ///< set_live_check (a testing aid: not reset by init)
#else
  LiveCheck live_check_ = LiveCheck::trap;  ///< set_live_check (a testing aid: not reset by init)
#endif
  /// The rows' motion so far, the sum the certificates are measured in [m/s] (live_step_motion per step), and
  /// the last step's part of it. The sum starts again at 0 whenever no key is idle and no group quiet, and
  /// past kLiveSumMost.
  double live_motion_ = 0.0, live_last_ = 0.0;
  /// The thread's floating-point mode at the last step (rt::fp_control_copy): what was seen of the keys holds
  /// in it alone.
  std::uint64_t live_fp_mode_ = 0;
  double live_speed_ = 0.0;      ///< the fastest host row at this step's start [m/s] (live_admit_motion)
  double live_mobility_ = -1.0;  ///< the largest |M Y_H| entry [m/(N s)], -1 until found again
  /// At most the least LiveKey::motion_end over the idle keys (infinite without one).
  double live_least_ = std::numeric_limits<double>::infinity();
  /// The most the contacts' forces may press on the host rows in this solve [N] before an idle key must join
  /// it (live_admit_motion sets it, live_admit_forces compares).
  double live_forces_ = std::numeric_limits<double>::infinity();
  std::uint64_t live_steps_ = 0;          ///< prepared steps counted since init (LiveKey::step_end, retry)
  std::uint64_t live_recalls_ = 0;        ///< live_recalls()
  std::uint64_t live_disagreements_ = 0;  ///< live_disagreements()

  // The quiet keys (cluster_quiet.hpp defines the functions).
  std::span<int> awake_;  ///< the groups that are not quiet at this step, in group order: [0, n_awake_)
  int n_awake_ = 0;       ///< see awake_
  int n_quiet_ = 0;       ///< the groups that are
  int quiet_cursor_ = 0;  ///< the group the next search for a certificate starts at
  int quiet_next_ = -1;   ///< the group that gets one at this step, -1: none (quiet_look, for quiet_renew)
  int group_begins_ = 0;  ///< the groups whose begin has something to do at this step (quiet_renew)
  /// At most the least motion_end_ of the quiet groups (infinite without one).
  double quiet_least_ = std::numeric_limits<double>::infinity();
  /// On a sub-stepped group's fast cluster: the last commit was a quiet one, which formed neither its
  /// contacts' rates nor its strings' flows (quiet_settle, contact_state).
  bool rates_behind_ = false;
  /// There, its rigid bodies' flows (each on its one port, by bank), which no quiet step changes [m/s].
  double quiet_flow_[SubstepGroup<T>::kMaxBanks] = {};
  /// On a fast cluster: a compression was set since its host last looked (set_contact_compression).
  bool contact_set_ = false;

  // =========================================================================================================
  // The job path (job_plan.hpp, cluster_job.hpp; ADR-0003 4, 5)
  // =========================================================================================================

  /// A job's driver for one value of Audit and the bound hooks (cluster_job.hpp): the sample's stage
  /// `stage`, returning the next phase kind or rt::kSampleEnd, as rt::DriverStepFn does.
  using JobDriveFn = int (*)(Cluster& c, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING;
  /// Where a job's driver is in its sample: the serial work its next stage starts with (cluster_job.hpp's
  /// table). The phases a sample opens depend on the plan (no unit, nothing split, no row in the strings
  /// form, fewer than two groups), on the job's Audit and on the groups' passes, so each stage leaves the
  /// next one's step here rather than counting stages.
  enum class JobStep : std::uint8_t {
    start,        ///< H0, X0; then the groups' begin: G0, or on the driver
    rows,         ///< R0H zeroed; then R1
    free_ports,   ///< R1b: the split banks' and strings' port ranges of their free passes
    free_folds,   ///< R1c: the folds of the rows in the strings form
    solve,        ///< X2; then the groups' passes, or on to X3
    pass,         ///< a pass's decisions; then its runs (a phase, or on the driver), or on to X3
    resolve,      ///< the host solved again after a pass's runs; then the next pass
    scatter,      ///< X3; then R3
    strings,      ///< R4s: the modal passes of the strings that are units or split
    banks,        ///< B4's driver part; then B4a (a plain job with a split bank) or on to R5
    apply_ports,  ///< B4b: the split banks' port ranges of their applies
    advance,      ///< R5
    finish,       ///< F, X6; then the groups' commit: G6, or on the driver
    tick,         ///< the commits' books folded, X7
    end,          ///< H7: the hooks after the sample, which ends it
  };
  /// The plan: its records and the job's memory, carved at init() (Capacity's job-path fields), built
  /// at every successful prepare().
  ClusterPlan plan_;
  // The driver per Audit as two members, not an array of two: Apple clang 17 (LLVM 19, macOS 15's
  // Xcode) drops the nonblocking attribute from an array's elements in a class template, and
  // -Wfunction-effects then rejects every store into the array and every read out of it.
  JobDriveFn job_drive_ = nullptr;  ///< the driver of a job without audits (Audit false), set by binding
  JobDriveFn job_drive_audited_ = nullptr;  ///< the driver of an audited job (Audit true), set by binding
  void* job_hooks_ = nullptr;               ///< the bound hooks (bind_executor), or null
  /// The bound hooks' trailing output unit (TrailingJobHooks), as the driver above: a member per Audit.
  /// job_trail_ runs a sample's trail, job_after_ the job's after_job; null when the hooks have none.
  using JobTrailFn = void (*)(void* hooks, int n) noexcept BDSM_NONBLOCKING;
  JobTrailFn job_trail_ = nullptr;          ///< trail<false>, set by binding
  JobTrailFn job_trail_audited_ = nullptr;  ///< trail<true>
  JobTrailFn job_after_ = nullptr;          ///< after_job<false>
  JobTrailFn job_after_audited_ = nullptr;  ///< after_job<true>
  bool job_audit_ = false;                  ///< the running job's Audit, read by every participant
  /// run_job (or MultiClusterJob's) is inside the executor's run: a nested run_job or staging call (from a
  /// hook) is refused.
  bool job_running_ = false;
  /// The job of several clusters this one is a member of (MultiClusterJob), or null; and the next member in
  /// that job's list (MultiClusterJob::joined_), null at its end and out of a job.
  MultiClusterJob<T>* multi_job_ = nullptr;
  Cluster* multi_next_ = nullptr;
  /// The running sample's next step (JobStep): written by each stage of the driver for the next, read
  /// by the driver alone.
  JobStep job_at_ = JobStep::start;
  /// The running sample's Newton-failure count before its first solve (X2), which A6's passes and its
  /// commit read (step()'s failures0); written and read by the driver alone.
  std::uint64_t job_failures0_ = 0;
  int job_solves_ = 0;      ///< host solves of the running sample so far (the passes'; the driver's)
  int job_run_phases_ = 0;  ///< group_run phases the running sample has opened (at most kJobRunPhases)
  /// The next staged input the running job adds (the driver's cursor into the input log).
  std::size_t job_input_next_ = 0;
  /// The job protocol's plan, built in plan_'s block at every prepare() and bound to the executor
  /// (bind_executor). Declared last, so that it is destroyed first: its destructor quiesces the bound
  /// executor before anything else of the cluster goes.
  rt::JobPlan job_;

  // -- Helpers: a slot's Z and boundary, holding groups -----------------------------------------------------

  /// A string slot's Z for its host row: the string's own, or a sub-stepped string's Z^(K) from its
  /// host-rate record (build_hosts, row_impedance).
  [[nodiscard]] double slot_z(const StringSlot& ss) const noexcept BDSM_NONBLOCKING {
    return ss.sub >= 0 ? ss.sbd->Z : ss.s->Z();
  }
  /// Whether this cluster puts the string's boundary on its host: not that of a string whose group another
  /// cluster holds, or none (sync_boundaries).
  [[nodiscard]] bool puts_boundary(const StringSlot& ss) const noexcept BDSM_NONBLOCKING {
    return ss.sub < 0 || groups_[static_cast<std::size_t>(ss.sub)]->holder_ == this;
  }
  /// The string's boundary, or a sub-stepped one's host-rate record, onto a host whose port is at the place x
  /// [m] and has the speed f [m/s]: 0 and 0 for a string without a host. The group's fast side follows its
  /// record.
  void put_boundary(const StringSlot& ss, double x, double f) noexcept BDSM_NONBLOCKING {
    if (ss.sub < 0) {
      ss.s->set_boundary_state(ss.w * x, ss.w * f);
      return;
    }
    const double vb = ss.w * f;
    substep_carry(*groups_[static_cast<std::size_t>(ss.sub)], ss.sub_str, vb - ss.sbd->v_b);
    ss.sbd->u_b = ss.w * x;
    ss.sbd->v_b = ss.sbd->v_b_now = vb;
  }
  /// init(): the groups this cluster holds and their fast clusters (owner_) take configuration calls
  /// again. Walks the list of held groups (held_groups_) through the groups, which must still exist, as
  /// at every step; nothing of the arena of the previous init (groups_), which may be gone or already
  /// carved again by then.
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
  /// substep_prepare(): group g held (put on the list), or no longer held by this cluster (taken off it,
  /// if it is there).
  void hold_group(SubstepGroup<T>& g) noexcept {
    g.holder_ = this;
    g.next_held_ = held_groups_;
    held_groups_ = &g;
  }
  /// Group g no longer held by this cluster: off the list, its holder cleared.
  void unhold_group(SubstepGroup<T>& g) noexcept {
    if (g.holder_ != this) return;
    SubstepGroup<T>** p = &held_groups_;
    while (*p != nullptr && *p != &g) p = &(*p)->next_held_;
    if (*p != nullptr) *p = g.next_held_;
    g.next_held_ = nullptr;
    g.holder_ = nullptr;
  }

  // -- Declarations (cluster_substep.hpp) -------------------------------------------------------------------

  /// prepare()'s checks of the groups, before anything changes (it only reads): each group and its fast
  /// cluster as add_substep_group describes them, and this cluster's strings of it exactly its list.
  [[nodiscard]] Status substep_check() const noexcept;
  /// add_substep_string's entry for fast string s at the end of group g's list, with s's held state; or
  /// nullptr when every entry past the end is a string's the fast cluster holds.
  [[nodiscard]] SubstepString<T>* substep_entry(SubstepGroup<T>& g, const CBString<T>* s) noexcept;
  /// Whether fast bank or string i of group gi would be stepped twice per step: already in its fast
  /// cluster, one of this cluster's own parts, or an earlier group's (a string's bank counts as the string).
  [[nodiscard]] bool substep_shared(int gi, int i, const ModalBank<T>* bank,
                                    const CBString<T>* str) const noexcept;
  /// prepare()'s builds for the groups, after substep_check: each fast cluster prepared and held, the
  /// contacts' string terms, every string's tables, its dashpot view and Z^(K), the predicate's constants.
  Status substep_prepare() noexcept;
  // A group string's dashpot (substep.hpp): the tables that do not depend on c (prepare()), those that
  // do and the fast cluster's view (prepare() and each commit), the active path's tables (at the first
  // run after either), and the string's stored energy (a commit's parametric work).
  /// Group string k's dashpot tables that do not depend on c (prepare()).
  void substep_dash_constants(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING;
  /// Group string k's dashpot as the step now takes it (prepare() and each commit): the committed record,
  /// the fast cluster's view, the c-dependent tables, x_r and Z^(K) into the slow record.
  void substep_dash_commit(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING;
  /// Group string k's active-path tables (prepare(), and the first run after a commit).
  void substep_response(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING;
  /// Group string k's part of substep_energy: a commit's parametric work.
  [[nodiscard]] double substep_string_energy(const SubstepGroup<T>& g, int k) const noexcept BDSM_NONBLOCKING;
  // A group string's tables from the string's constants (prepare(), and a commit that retuned it), the
  // predicate's constants of the group's contacts, whether a commit's hook changed the constants the
  // tables were built from, and the rebuild then.
  /// Group string k's tables from its fast string's constants, in double (ADR-0002 6.6).
  void substep_tables(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING;
  /// The "can close" predicate's constants per string term of each contact of group g.
  void substep_bounds(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// Whether group string k's constants differ from those its tables were built from (a retune).
  [[nodiscard]] bool substep_retuned(const SubstepGroup<T>& g, int k) const noexcept BDSM_NONBLOCKING;
  /// A retuned group string's tables rebuilt as prepare() builds them; unstable if refused.
  Status substep_retune(SubstepGroup<T>& g, int k) noexcept BDSM_NONBLOCKING;
  /// sync_boundaries(): group string k's fast side follows its record's change of v_b.
  void substep_carry(SubstepGroup<T>& g, int k, double dvb) noexcept BDSM_NONBLOCKING;
  /// A held group at rest (rest()).
  void substep_rest(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  // The step's start: a state set directly on a fast bank (its edit count), and the known efforts for the
  // group (the host's on its strings, the fast cluster's own), which a run loads into each sub-step.
  /// A fast bank changed through its setters since the group last looked: its state taken now.
  void substep_look(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// The known efforts for group g this host step, taken out of the rows into the group's.
  void substep_efforts(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// The group's known efforts into its fast cluster's rows for its next sub-step.
  void substep_load_efforts(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// H_s at the host node of each group string, plus the rigid bodies and the contacts' potentials.
  [[nodiscard]] double substep_energy(const SubstepGroup<T>& g) const noexcept;
  // The step's phases, each with one group's body (and one pass's parts) as functions of their own: a
  // group's body writes that group alone. step() runs the groups in order; a job runs them as units.
  /// Phase 3: each group's relation for this step, idle or from a run at the predicted flow.
  template <bool Audit>
  void substep_begin() noexcept BDSM_NONBLOCKING;
  /// Phase 3 for one group.
  template <bool Audit>
  void substep_begin_group(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// Phase 7: the passes, at most P_max host solves (plus one per group found closable late).
  template <bool Audit>
  void substep_passes(std::uint64_t failures0) noexcept BDSM_NONBLOCKING;
  /// One pass's decision for one group at the latest solve's flows v: whether it must run from them.
  [[nodiscard]] bool substep_judge(SubstepGroup<T>& g, const double* v,
                                   bool last_solve) noexcept BDSM_NONBLOCKING;
  /// The host solved again after a pass's runs, from the failure count failures0.
  void substep_resolve(std::uint64_t failures0) noexcept BDSM_NONBLOCKING;
  /// The end of the passes: the last solve's deltas stand, the counts of solves are kept.
  void substep_passes_end(int solves) noexcept BDSM_NONBLOCKING;
  /// Phase 9: each group's commit onto its boundaries' solved step-mean flows; one failure per step.
  template <bool Audit>
  void substep_commit(std::uint64_t failures0) noexcept BDSM_NONBLOCKING;
  /// Phase 9 for one group: its state committed, its audit terms and its failure into `books`.
  template <bool Audit>
  void substep_commit_group(SubstepGroup<T>& g, SubstepBooks& books) noexcept BDSM_NONBLOCKING;
  /// One group's books added to the step's audit, in group order (booked: its least contact work
  /// already holds a contact of the step).
  void substep_book(const SubstepBooks& books, bool& booked) noexcept BDSM_NONBLOCKING;
  /// One run: the group's K sub-steps of its fast cluster at the held flows vrun (the jump first), from
  /// the step's snapshot; its R0^(K) into the slow records.
  template <bool Audit>
  void substep_run(SubstepGroup<T>& g, const double* vrun) noexcept BDSM_NONBLOCKING;
  /// An idle group's relation: R0^(K) from the collapsed map, every contact force zero.
  void substep_idle_relation(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// A slow record's R0^(K) from a beta-flow change x, a mean effort term e and a held flow vref.
  void substep_set_r0(SubstepString<T>& st, double x, double e, double vref) const noexcept BDSM_NONBLOCKING;
  /// Each group string's held flow at the current host solve, vhat = v_b + w delta / 2.
  void substep_flows(const SubstepGroup<T>& g, double* v) const noexcept BDSM_NONBLOCKING;
  /// The part of each contact's rate bound that holds whatever the held flow.
  void substep_bound_base(SubstepGroup<T>& g) const noexcept BDSM_NONBLOCKING;
  /// The conservative "can close within the step" predicate at held flows v.
  [[nodiscard]] bool substep_can_close(const SubstepGroup<T>& g,
                                       const double* v) const noexcept BDSM_NONBLOCKING;
  /// Whether a run's superposed motion at flows v meets the joint tolerance in every sub-step; final_run:
  /// no rerun can follow (P_max runs, or the last host solve).
  [[nodiscard]] bool substep_accepted(const SubstepGroup<T>& g, const double* v,
                                      bool final_run) const noexcept BDSM_NONBLOCKING;
  /// The fast state at the step's start, taken before the first run of the step.
  void substep_snapshot(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// The fast state put back to the step's start before each rerun.
  void substep_restore(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// An idle group's commit onto the solved flow v: the jump and the K-step map; its audit terms into
  /// `books`.
  template <bool Audit>
  void substep_idle_commit(SubstepGroup<T>& g, const double* v,
                           SubstepBooks& books) noexcept BDSM_NONBLOCKING;
  /// A running group's commit: its state superposed onto the solved flow v (books as above).
  template <bool Audit>
  void substep_active_commit(SubstepGroup<T>& g, const double* v,
                             SubstepBooks& books) noexcept BDSM_NONBLOCKING;
  /// R0H_ again from every string's free reaction: before each of the passes' host solves, after the runs
  /// moved their R0^(K).
  void recompute_r0h() noexcept BDSM_NONBLOCKING;

  // -- Declarations (cluster_quiet.hpp) ---------------------------------------------------------------------

  /// Whether the step follows its host rows' motion: for the keys the live set may leave out, or for the
  /// sub-stepped groups that may be quiet.
  [[nodiscard]] bool watches_rows() const noexcept BDSM_NONBLOCKING {
    return (n_live_keys_ | n_groups_) != 0;
  }
  /// The blocks of group g's strings, its twins, its contacts' rows, and whether it may be quiet.
  void quiet_tables(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// Where a quiet step of group g finds its parts' states and records.
  void quiet_arm(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// A certificate for group g from its state now: true, and its bounds set, if its contacts can stay open
  /// for a while.
  bool quiet_certify(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// Whether nobody changed group g's parts, or gave them an effort, since its last step.
  [[nodiscard]] bool quiet_untouched(const SubstepGroup<T>& g) const noexcept BDSM_NONBLOCKING;
  /// Whether group g may become quiet, its certificate apart.
  [[nodiscard]] bool quiet_ready(const SubstepGroup<T>& g) const noexcept BDSM_NONBLOCKING;
  /// Group g quiet no longer.
  void quiet_end(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// Who stays quiet at this step's start, and who gets the step's certificate ...
  void quiet_look(bool all_back) noexcept BDSM_NONBLOCKING;
  /// ... and that certificate, then awake_.
  void quiet_renew() noexcept BDSM_NONBLOCKING;
  /// What the quiet groups' steps left behind, before a step in another floating-point mode.
  void quiet_new_mode() noexcept BDSM_NONBLOCKING;
  /// After a host solve: the quiet groups against the rows' motion.
  void quiet_admit() noexcept BDSM_NONBLOCKING;
  /// The exact predicate beside every certificate (set_live_check).
  void quiet_check(bool predicted) noexcept BDSM_NONBLOCKING;
  /// A quiet string's K dashpot efforts at held flow v into e; their sum.
  template <class Projection>
  static double quiet_efforts(const SubstepString<T>& st, const double* head, int K, double v,
                              Projection&& projection, double* e) noexcept BDSM_NONBLOCKING;
  /// A quiet string's relation R0^(K) for the coming step, from the sums its last pass left.
  void quiet_string_relation(SubstepString<T>& st, int K) const noexcept BDSM_NONBLOCKING;
  /// A quiet group's begin (where its last commit did not see to it), commit, and look at its floors.
  void quiet_relation(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  void quiet_commit(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  void quiet_floors(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// What its quiet steps leave behind: marked, and brought up to date.
  void quiet_leave_behind(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  void quiet_settle(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING;
  /// The relations its last commit formed ahead are void: the slow records hold the last host step's again
  /// (SubstepGroup::relation).
  void quiet_take_back(SubstepGroup<T>& g) noexcept BDSM_NONBLOCKING {
    if (!g.ahead_) return;
    g.ahead_ = false;
    for (int k = 0; k < g.n_str_; ++k) g.str_[k].slow.R0 = g.str_[k].r0_was;
  }
  /// A fast cluster behind a quiet step: its contacts' rates, stored again.
  void store_rates() noexcept BDSM_NONBLOCKING;
  /// A fast cluster whose host gave it back after a quiet step, at its own first step: its contacts' rates
  /// and its strings' flows, from the parts.
  void settle_released() noexcept BDSM_NONBLOCKING;
  /// On a fast cluster behind a quiet step: contact c's rate at that step's end [m/s], in the arithmetic of
  /// the idle commit: a rigid body's flow as it was then (quiet_flow_), whatever was done to the body since;
  /// a string's formed from its modes, weights and boundary as they are, which is that step's until one of
  /// them is changed by hand.
  [[nodiscard]] double end_rate(int c) const noexcept BDSM_NONBLOCKING {
    const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    double rate = 0.0;
    for (int t = 0; t < cs.count; ++t) {
      const Term& tm = terms_[static_cast<std::size_t>(cs.first + t)];
      const PortSlot& ps = ports_[static_cast<std::size_t>(tm.port)];
      rate = fmadd(tm.coeff, ps.kind == 0 ? quiet_flow_[ps.owner] : end_flow(tm.port), rate);
    }
    return rate;
  }
  /// Whether contact c's strings still have what end_rate reads: none is without memory, or without the port,
  /// after an init() of its own.
  [[nodiscard]] bool end_rate_at_hand(int c) const noexcept BDSM_NONBLOCKING {
    const ContactSlot& cs = contacts_[static_cast<std::size_t>(c)];
    for (int t = 0; t < cs.count; ++t) {
      const PortSlot& ps =
          ports_[static_cast<std::size_t>(terms_[static_cast<std::size_t>(cs.first + t)].port)];
      if (ps.kind == 0) continue;
      const CBString<T>& s = *strings_[static_cast<std::size_t>(ps.owner)].s;
      if (!s.initialized() || ps.port >= s.interior_ports()) return false;
    }
    return true;
  }

  // -- Declarations (cluster_live.hpp) ----------------------------------------------------------------------

  /// prepare()'s last table but the job's: the keys the live set may leave out, all of them in it.
  void build_live_set() noexcept;
  /// Whether bank b can be such a key's hammer.
  [[nodiscard]] bool live_hammer_ok(int b) const noexcept;
  /// Whether contact c can be a contact of such a key; users[s] is the one contact on string s, -1 for none
  /// and -2 for several or a junction.
  [[nodiscard]] bool live_contact_ok(int c, std::span<const int> users) const noexcept;
  /// live_set_'s three lists again, from which keys are idle.
  void live_lists() noexcept BDSM_NONBLOCKING;
  /// The set for the step that starts: events, one certificate, the lists.
  template <bool Audit>
  void live_begin() noexcept BDSM_NONBLOCKING;
  /// Whether some host bank's state was set directly since the last step.
  [[nodiscard]] bool live_hosts_edited() noexcept BDSM_NONBLOCKING;
  /// Whether every string of key k is as its last apply left it.
  [[nodiscard]] bool live_strings_untouched(const LiveKey& key) const noexcept BDSM_NONBLOCKING;
  /// Whether a known effort waits on key k's hammer or strings.
  [[nodiscard]] bool live_effort_waits(const LiveKey& key) const noexcept BDSM_NONBLOCKING;
  /// Whether live key k may leave the set at this step's start, its certificate apart.
  [[nodiscard]] bool live_ready(const LiveKey& key) const noexcept BDSM_NONBLOCKING;
  /// A certificate for key k from its strings' energies now: true, and the key's bounds set, if its contacts
  /// can stay open for a while.
  bool live_certify(LiveKey& key) noexcept BDSM_NONBLOCKING;
  /// The constants of a string term's bound, from the string's modes.
  void live_measure(const LiveTerm& term, LiveReach& reach) const noexcept BDSM_NONBLOCKING;
  /// Whether a mode's stored update can only lose energy, and is the one whose energy its stored mass and
  /// stiffness give (live_measure's doc; the quiet keys ask it too).
  [[nodiscard]] static bool live_mode_passive(double mass, double k, double c_q, double delta, double y0,
                                              double step_s) noexcept BDSM_NONBLOCKING;
  /// Key k out of the live set (certified) ...
  void live_leave(LiveKey& key) noexcept BDSM_NONBLOCKING;
  /// ... and back into it.
  void live_return(LiveKey& key) noexcept BDSM_NONBLOCKING;
  /// A solve in progress takes in the idle keys whose certificate ends below `motion`, or every one.
  void live_join(double motion, bool every) noexcept BDSM_NONBLOCKING;
  /// Every idle key joins the solve.
  void live_join_all() noexcept BDSM_NONBLOCKING {
    if (n_idle_keys_ > 0) live_join(0.0, true);
  }
  /// One step's part of live_motion_ for rows that move by at most `change` from at most `speed`.
  [[nodiscard]] static double live_step_motion(double change, double speed) noexcept BDSM_NONBLOCKING {
    return change + kLiveFlowShare * (speed + 0.5 * change);
  }
  /// live_motion_ from 0 again, the idle keys' certificates with it.
  void live_restart_sum() noexcept BDSM_NONBLOCKING;
  /// After a host elimination: the idle keys against the rows' motion with no solver effort.
  void live_admit_motion() noexcept BDSM_NONBLOCKING;
  /// Before the solver judges the forces F: the idle keys against what those add to it.
  void live_admit_forces(std::span<const double> F) noexcept BDSM_NONBLOCKING;
  /// The exact can-close test of every idle contact at the forces F (set_live_check).
  void live_check_open(std::span<const double> F) noexcept BDSM_NONBLOCKING;
  /// The end of a step's contact work: the rows' motion counted, the idle keys' tails, the live hammers
  /// looked at.
  void live_end() noexcept BDSM_NONBLOCKING;
  /// The tails of the idle keys among [k0, k1): their contacts' compressions advanced.
  void live_tails(int k0, int k1) noexcept BDSM_NONBLOCKING;

  // The live set's constants (cluster_live.hpp's "The certificate").
  /// The part of its gap a certified contact keeps: past it, its key goes live again.
  static constexpr double kLiveKeep = 0.5;
  /// Every certified rate is kept this many times below what the gap allows: the bound's rounding, what
  /// rounding adds to a string's energy over kLiveSteps steps, and kLiveShape.
  static constexpr double kLiveMargin = 1.25;
  /// How far, relatively, a mode's stored coefficients may be from its stored mass and stiffness
  /// (live_measure).
  static constexpr double kLiveShape = 0.05;
  /// A contact nearer than this to closing [m] is never certified: a nanometer is worth no certificate. Nor
  /// is one farther than kLiveMostGap [m], as a gap of infinity is (set_contact_compression takes one): the
  /// solver judges those.
  static constexpr double kLiveLeastGap = 1e-9;
  static constexpr double kLiveMostGap = 1e3;
  /// Added to sqrt(2 E) [sqrt(J)]: an energy too small for a double reads as 0.
  static constexpr double kLiveTiny = 1e-150;
  /// The least the rows may move under a certificate [m/s], and where live_motion_ starts again. The sum
  /// loses at most 2^-53 of itself per step, 2^-28 m/s over kLiveSteps steps, 1/256 of the least span.
  static constexpr double kLiveLeastSpan = 0x1p-20;
  static constexpr double kLiveSumMost = 1024.0;
  /// The speed of a host row that every certificate allows for [m/s]; a faster row brings every key back.
  static constexpr double kLiveRowSpeed = 4.0;
  /// The same for the quiet keys (cluster_quiet.hpp), whose begin looks further ahead: a piano's bridge stays
  /// below a tenth of it.
  static constexpr double kQuietRowSpeed = 1.0;
  /// The numbers of a quiet string's tables, and the bounds of its motion, lie between this and its inverse
  /// in size, or are zero: no product of two, and no square, comes near a double's ends.
  static constexpr double kQuietPlain = 1e100;
  /// The weight of a row's speed beside its change in live_motion_ (what an engaged dashpot feeds a string).
  static constexpr double kLiveFlowShare = 0.125;
  /// The most steps a certificate holds for (0.68 s at 48 kHz).
  static constexpr std::uint64_t kLiveSteps = std::uint64_t{1} << 15U;
  /// A certificate that the last step's motion would use up in this many steps is refused ...
  static constexpr double kLiveWorth = 32.0;
  /// ... and one refused is not tried again for this many.
  static constexpr std::uint64_t kLiveRetry = 64;

  // -- Declarations (cluster_job.hpp) -----------------------------------------------------------------------

  /// Whether set_string_units and set_string_ranges take string `string`: not on a held fast cluster, nor on
  /// an uninitialized one, the index in range, the string host-rate (their docs' refusals, in this order).
  [[nodiscard]] Status splittable_string(int string) const noexcept {
    if (owner_ != nullptr) return Status::invalid_argument;
    if (!initialized_) return Status::not_ready;
    if (string < 0 || string >= n_strings_ || strings_[static_cast<std::size_t>(string)].sub >= 0)
      return Status::invalid_argument;
    return Status::ok;
  }
  /// One part used twice: a bank twice, a string twice, or a string's bank also a plain bank (by
  /// address: the plan's scratch, sorted). Plan time, O((banks + strings) log), no allocation.
  [[nodiscard]] bool uses_a_part_twice() noexcept;
  /// The job's plan from the built slots (prepare(), and init()'s empty plan): what the plan needs to know
  /// of each string, bank and group, then job_init(). out_of_memory when the strings asked to be units or
  /// split need more room than the capacity gives them.
  Status build_job_plan() noexcept;
  /// The protocol's plan carved again in the plan's block from the plan's spec, and every table's
  /// preferred owners for every cap (LPT).
  Status job_init() noexcept;
  /// This cluster's plan as the protocol's spec for jobs of at most `participants` (job_init's, and a job of
  /// several clusters'): one cluster with this cluster's driver and units, and its trailing unit. The arrays
  /// are the plan's scratch, good until the next call.
  rt::JobSpec job_spec(int participants) noexcept;
  /// Every table's preferred owners (LPT) for every cap 1 .. `participants`, into cluster `index`'s maps of
  /// `job`, a plan built from job_spec().
  Status job_preferences(rt::JobPlan& job, std::uint32_t index, int participants) noexcept;
  /// The driver for both values of Audit, `hooks` and their trailing unit's functions, as its jobs call them
  /// (bind_executor and MultiClusterJob::add_cluster, which check them).
  template <class Hooks>
  void set_hooks(Hooks* hooks) noexcept;
  /// Those members cleared: no driver, no hooks, no trailing unit's functions.
  void forget_hooks() noexcept;
  /// Out of the job of several clusters it is in, which is dissolved after its executor's quiesce(); nothing
  /// otherwise.
  void leave_multi_job() noexcept {
    if (multi_job_ != nullptr) multi_job_->dissolve();
  }
  /// Before a job's executor publishes it, on the caller: what the driver and the units read after their
  /// claims (the job's Audit, the input log's start), and the mark that refuses calls from its hooks.
  void job_opens(bool audit) noexcept BDSM_NONBLOCKING {
    job_audit_ = audit;
    job_input_next_ = 0;
    job_running_ = true;
  }
  /// After it, on the caller: a job that ran has added every staged input at its sample, or dropped it there
  /// (replay_input); a refused one ran nothing and keeps them.
  void job_closes(bool ran) noexcept BDSM_NONBLOCKING {
    job_running_ = false;
    if (ran) plan_.clear_inputs();
  }
  /// The protocol's driver step (rt::DriverStepFn) for this cluster: the bound driver of the job's Audit.
  static int job_step(void* ctx, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING;
  /// The trailing output unit (rt::TrailFn): the bound hooks' trail of the job's Audit for its sample
  /// `sample`; nothing when they have none.
  static void job_trail(void* ctx, int sample, int participant) noexcept BDSM_NONBLOCKING;
  /// The unit's end on participant 0 (rt::SubBlockFn, its mix): the hooks' after_job of the job's Audit.
  static void job_mix(void* ctx, int samples, int participant) noexcept BDSM_NONBLOCKING;
  /// JobTrailFn for hooks of type Hooks: hooks->trail<Audit>(sample), and hooks->after_job<Audit>(samples).
  template <class Hooks, bool Audit>
  static void hooks_trail(void* hooks, int sample) noexcept BDSM_NONBLOCKING;
  template <class Hooks, bool Audit>
  static void hooks_after(void* hooks, int samples) noexcept BDSM_NONBLOCKING;
  /// The driver of a job with hooks Hooks and audit Audit: sample `sample`'s stage `stage`.
  template <class Hooks, bool Audit>
  static int job_drive(Cluster& c, int sample, int stage, int participant) noexcept BDSM_NONBLOCKING;
  /// A unit of phase K (rt::UnitFn): unit `unit` of the plan, on participant `participant`.
  template <JobPhase K>
  static void job_unit(void* ctx, std::uint32_t unit, int participant) noexcept BDSM_NONBLOCKING;
  // The driver's serial stages and the units' work (cluster_job.hpp's table).
  /// X0: the host updates at a tick, the clock, the sample's staged inputs; unprepared, a zeroed audit.
  template <bool Audit>
  void job_start(int sample) noexcept BDSM_NONBLOCKING;
  /// X2: the other banks' free passes, the start flows, the host elimination, the first solve.
  void job_solve() noexcept BDSM_NONBLOCKING;
  /// One pass of the groups at the latest solve: every group's decision in group order, its run marked
  /// in its place; the groups marked.
  int job_judge() noexcept BDSM_NONBLOCKING;
  /// X3: the host deltas, the effort rows cleared, the solver efforts scattered.
  void job_scatter() noexcept BDSM_NONBLOCKING;
  /// B4's driver part, in bank order: every bank's apply, but in a plain job a split bank's
  /// apply_ranges_begin, whose ranges B4a and B4b run.
  template <bool Audit>
  void job_banks() noexcept BDSM_NONBLOCKING;
  /// The audited folds (F3, B4's, F5) and X6 (the end flows, the junctions, the contacts' tails, the
  /// clears, the audit).
  template <bool Audit>
  void job_finish() noexcept BDSM_NONBLOCKING;
  /// The groups' commits folded in group order: their books into the audit, one failure per step.
  template <bool Audit>
  void job_fold_groups() noexcept BDSM_NONBLOCKING;
  /// X7: the sleep tick.
  template <bool Audit>
  void job_tick() noexcept BDSM_NONBLOCKING;
  /// The driver, before R1: beta's slot of the known efforts' row of every split string on the generic path
  /// zeroed, as free_phase zeroes it, since each of its mode ranges reads the whole row.
  void clear_split_betas() noexcept BDSM_NONBLOCKING;
  /// R1's unit u, by what its task names: a row's or rowless unit's free terms (row_free), a whole host
  /// bank's free pass or a split bank's mode range of it, a string's free pass and hybrid terms, or a split
  /// string's mode range of its free pass.
  template <bool Audit>
  void unit_free(int u) noexcept BDSM_NONBLOCKING;
  /// Row unit u in the row form: its strings' free terms, in string order, and its row's R0H chain.
  template <bool Audit>
  void row_free(int u) noexcept BDSM_NONBLOCKING;
  /// R1b's unit u: a port range of a split bank's, or of a split string's, free pass.
  template <bool Audit>
  void unit_free_ports(int u) noexcept BDSM_NONBLOCKING;
  /// R1c's unit u: a row in the strings form: its split strings' hybrid terms and its row's R0H chain.
  void unit_free_folds(int u) noexcept BDSM_NONBLOCKING;
  /// B4a's unit u: a split bank's mode range u of its apply (a plain job's).
  void unit_apply_modes(int u) noexcept BDSM_NONBLOCKING;
  /// B4b's unit u: a split bank's port range u of its apply (a plain job's).
  void unit_apply_ports(int u) noexcept BDSM_NONBLOCKING;
  /// G0's unit u: group u's begin.
  template <bool Audit>
  void unit_group_begin(int u) noexcept BDSM_NONBLOCKING;
  /// A pass's unit u: group u's run at the latest solve's flows if the pass marked it, else nothing.
  template <bool Audit>
  void unit_group_run(int u) noexcept BDSM_NONBLOCKING;
  /// G6's unit u: group u's commit, its books into its place.
  template <bool Audit>
  void unit_group_commit(int u) noexcept BDSM_NONBLOCKING;
  /// R3's unit u, a row unit: its strings' dashpot efforts and reactions and, in the row form, their modal
  /// passes; in the strings form, its split strings' efforts rows for R4s's units.
  template <bool Audit>
  void unit_apply(int u) noexcept BDSM_NONBLOCKING;
  /// R4s's unit u: a string's modal pass, or a split string's mode range of it (audited: the whole pass, by
  /// its first range's unit).
  template <bool Audit>
  void unit_apply_strings(int u) noexcept BDSM_NONBLOCKING;
  /// R5's unit u: a row unit's strings' boundaries advanced onto their hosts, or a split string's port range
  /// of its modal pass (audited: nothing, R4s's first unit made it).
  template <bool Audit>
  void unit_advance(int u) noexcept BDSM_NONBLOCKING;
  // What those units run of the strings: a run's or a per-bank string's free terms (R1), and the six parts of
  // a split string's step, each in the range form of the path the string takes (string_layout.hpp's, or
  // modal_bank.hpp's fused or generic one).
  /// The free passes and hybrid terms of run slot r's strings, chaining nothing (run_free without its R0H).
  template <bool Audit>
  void run_terms(const RunSlot& r) noexcept BDSM_NONBLOCKING;
  /// A per-bank string's free pass, with its known efforts, and its hybrid terms (free_phase's step 2).
  void string_terms(int s) noexcept BDSM_NONBLOCKING;
  /// R1: the free pass of a split string's mode range r.
  template <bool Audit>
  void split_free_modes(const PlanRange& r) noexcept BDSM_NONBLOCKING;
  /// R1b: the free pass of a split string's port range r.
  template <bool Audit>
  void split_free_ports(const PlanRange& r) noexcept BDSM_NONBLOCKING;
  /// R1c: split string s's hybrid terms.
  void split_free_terms(int s) noexcept BDSM_NONBLOCKING;
  /// R3: split string s's efforts, kept for its apply's units; delta is its boundary's velocity change.
  void split_keep_efforts(int s, double delta) noexcept BDSM_NONBLOCKING;
  /// R4s: the modal pass of a split string's mode range r.
  template <bool Audit>
  void split_apply_modes(const PlanRange& r) noexcept BDSM_NONBLOCKING;
  /// R5: the modal pass of a split string's port range r.
  template <bool Audit>
  void split_apply_ports(const PlanRange& r) noexcept BDSM_NONBLOCKING;
  /// Calls f with a constant P, a string bank's ports, 1 to 4 (std::integral_constant, so that f fixes its
  /// kernels' port count at compile time; `ports` past 4 is the generic path's, and never comes here).
  template <class F>
  static void with_ports(int ports, F&& f) noexcept BDSM_NONBLOCKING;
  /// Run string s's segment in its run's layout.
  [[nodiscard]] int segment_of(const StringSlot& ss, int s) const noexcept BDSM_NONBLOCKING {
    const RunSlot& r = runs_[static_cast<std::size_t>(ss.run)];
    return r.first_segment + (s - r.first_string);
  }
  /// The known efforts' row of string s as a run's kernels take it (run_free): none while no string has one.
  [[nodiscard]] const double* run_efforts(int s) const noexcept BDSM_NONBLOCKING {
    return string_ext_pending_ ? &str_ext_[static_cast<std::size_t>(s) * kMaxBankPorts] : nullptr;
  }
  /// The slot of `count` strings of run `run` alone from string `first` on (a sub-range of its segments): a
  /// run piece's, or one string's.
  [[nodiscard]] RunSlot sub_run(int run, int first, int count) const noexcept BDSM_NONBLOCKING;
  /// Whether this cluster has bank `bank` with port `port`, and string `string` with interior port `port`: a
  /// staged input's target (the staging calls' check, and the replay's: on a fast cluster too).
  [[nodiscard]] bool has_bank_row(int bank, int port) const noexcept BDSM_NONBLOCKING;
  [[nodiscard]] bool has_string_row(int string, int port) const noexcept BDSM_NONBLOCKING;
  /// One staging call's common part, after the target's checks: the cluster's, the sample's (in.sample
  /// set from it), the order's and the room's, then the input into the log.
  Status stage_input(int sample, JobInput in) noexcept BDSM_NONBLOCKING;
  /// One staged input added to its row by the per-step call it names, or dropped where its row is gone or its
  /// group given back since it was staged (the job's inputs' section comment).
  void replay_input(const JobInput& in) noexcept BDSM_NONBLOCKING;
};

}  // namespace bdsm

#include "bdsm/junctions/cluster_job.hpp"        // IWYU pragma: keep
#include "bdsm/junctions/cluster_live.hpp"       // IWYU pragma: keep
#include "bdsm/junctions/cluster_quiet.hpp"      // IWYU pragma: keep
#include "bdsm/junctions/cluster_substep.hpp"    // IWYU pragma: keep
#include "bdsm/junctions/multi_cluster_job.hpp"  // IWYU pragma: keep
