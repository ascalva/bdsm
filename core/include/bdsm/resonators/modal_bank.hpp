#pragma once
// -- Resonators / ModalBank: one vibrating body as a sum of damped modes, with ports ------------------------
// OBJECT:    one linear vibrating body (a string, a soundboard, a hammer's mass, a case) as N
//            independent damped modes in physical state (q, v), with P ports: the points where other
//            parts push on it (efforts e) and read its velocity (flows f).
// INVARIANT: the state is physical, (q, v) per mode, never filter memories; a step's end flows are
//            affine in its solved efforts, f+ = flow_free + Y0 e exactly (an identity of the update;
//            in floating point, to rounding), with Y0 symmetric positive semidefinite; the stored
//            energy balances every step, H+ - H = T sum_p e_p fbar_p - D with losses D >= 0 (in exact
//            arithmetic; in double, to 1e-12 of the step's energy scale); a sleeping bank drops no
//            effort; on a bank the range form's units accept (one to four ports, no one-port element,
//            sleep disabled, awake), a step made of the units, in any partition of the modes into
//            ranges on the kernels' chunks and of the ports (empty ranges included; the bounds: "The
//            range form") and in any order within each phase, leaves every value free_pass and apply
//            leave, bit for bit, signed zeros included (a NaN as a NaN); so does a plain step of a
//            bank on the generic path (more than four ports, its elements included; sleep disabled,
//            awake) made of the generic range form's units, in any partition of the modes and of the
//            ports into ranges ("The generic range form"); the per-sample functions never allocate,
//            lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  structural (the dynamic state is the q and v columns, the elements' included); test:
//            test_modal_bank.cpp's "port contract for 1 to 16 ports: flows match a reference,
//            f+ = flow_free + Y0 e, Y0 PSD", "a wide bank keeps the port contract: 33, 64 and 468 ports",
//            "bank energy balance is exact per step in double, 1 to 16 ports and 468", "a sleeping bank
//            wakes on any nonzero effort and integrates it exactly", and the storage and sleep cases named
//            below where each rule is; test_high_band.cpp's "one-port elements in a bank: Y0, flows,
//            displacement, the exact audit and sleep" (it checks f+ = flow_free + Y0 e to 1e-13);
//            test_simd.cpp: the kernels, bit for bit;
//            test_string_ranges.cpp: the range form's units against free_pass and apply, on an arena
//            string and on a layout string's bank, in every partition of short strings, partitions
//            with empty ranges and banks with no scalar tail included (test_mode_ranges.cpp: the
//            kernels' sums of -0 on every sum path); test_board_ranges.cpp: the generic range form's
//            units against free_pass and apply<false>, five to 32 ports, with and without elements,
//            every partition of short banks and random ones of long banks, the units reversed and rotated;
//            test_realtime.cpp's "T5 no allocation in bank, string and cluster processing"; static:
//            BDSM_NONBLOCKING, by -Werror=function-effects in the tests wherever the compiler has it
//            (clang 20+); and at run time CI's rtsan job (RealtimeSanitizer).
// SEE:       ADR-0001 1, 2, 8 (the port contract, the mode update, sleep); mode_design.hpp (the
//            coefficients); mode_kernels.hpp (the loops); mode_column.hpp (strided columns);
//            string_layout.hpp (many strings in one store); cluster.hpp (who calls it, and when).
//
// A modal bank is one linear vibrating body written as the sum of its normal modes. The body's
// displacement is sum_n phi_n(x) q_n(t): mode n has a fixed shape phi_n and a coordinate q_n that
// moves as a damped oscillator of its own. Other parts touch the body at ports. Port p carries an
// effort e_p (a force in N at a point port) and a flow f_p (the velocity there, in m/s), and
// e_p f_p is the power going into the body. The mode shape at the port, w_pn = phi_n(x_p), couples
// both ways: the effort drives mode n with the generalized force w_pn e_p, and the flow is the
// modes' velocities weighted by the same w_pn. The engine's strings, boards, hammers and case are
// ModalBanks: a hammer is one rigid-body mode with one port, and a Craig-Bampton string is a bank
// whose last port, beta, carries its bridge coupling (cb_string.hpp). A port may also be read-only:
// the case bank's mic ports (case_bank.hpp) weight the modes by their radiation, so that a step's
// (flow_end - flow_now) / T is a mic's pressure, and no effort ever acts on them.
//
// The model (ADR-0001 2.1). Each mode n obeys
//
//   m_n (q_n'' + 2 sigma_n q_n' + omega_n^2 q_n) = u_n,    u_n = sum_p w_pn e_p,    f_p = sum_n w_pn v_n
//
//   q_n, v_n  the mode's coordinate [m] and its velocity v_n = q_n' [m/s]
//   m_n       modal mass [kg]
//   sigma_n   decay rate [1/s]: free motion decays as exp(-sigma_n t), and T60 = 3 ln(10) / sigma_n
//   omega_n   natural angular frequency [rad/s]
//   w_pn      mode n's shape at port p: dimensionless at a point port; a mass, M_qb,n [kg], at a
//             string's beta port, whose effort is an acceleration [m/s^2] and whose flow,
//             sum_n M_qb,n v_n, a momentum [kg m/s] (cb_string.hpp)
//   e_p       effort at port p [N at a point port], one value per step: its mean over the step
//   u_n       generalized force on mode n [N]
//   f_p       flow at port p [m/s at a point port]
//
// The stored energy is H = sum_n (m_n / 2) (v_n^2 + omega_n^2 q_n^2) [J], and dH/dt =
// sum_p e_p f_p - sum_n 2 sigma_n m_n v_n^2: the power the ports put in, minus the damping's loss.
//
// The discrete update (ADR-0001 2.1, 2.2; mode_design.hpp). Time advances in steps of T = 1/fs, and
// h = T/2. A "+" marks the end of a step, no mark its start, and a bar the step mean:
// vbar = (v + v+) / 2, qbar = (q + q+) / 2. Each mode takes the trapezoidal rule, with mapped
// parameters (Sigma_n, Omega_n) in place of (sigma_n, omega_n) and the step's generalized force u:
//
//   q+ - q = T vbar,        (v+ - v) / T = -Omega^2 qbar - 2 Sigma vbar + u / m
//
// Solved for v+, these two are the delta form the code runs:
//
//   v+ = v - c_q (q + h v) - delta v + y0 u,        q+ = q + h (v + v+),        with
//
//   Delta = 1 + T Sigma + (T Omega / 2)^2
//   c_q   = T Omega^2 / Delta     position-to-velocity coupling [1/s]
//   delta = 2 T Sigma / Delta     the per-step decay, 1 - z1 z2 with z1, z2 the update's poles
//                                 (1 - r^2 for a resonant mode, r = exp(-sigma T))
//   y0    = T / (m Delta)         velocity change per unit generalized force [m/(N s)]
//
// Pole matching chooses (Sigma, Omega) so that the discrete poles z1, z2 sit exactly on the
// continuous ones' exp(s T). With no loss that is the familiar prewarp, Omega = (2/T) tan(omega T / 2)
// and Sigma = 0, and a rigid-body mode (the hammer's: z1 = z2 = 1) has Omega = Sigma = 0 (ADR-0001
// 2.2). The one-port elements' bilinear design keeps mass, damping and stiffness exact (up to
// rounding) and warps the poles instead (design_bilinear_mode, which the bridge uses for them:
// bridge.hpp). mode_design.hpp computes the coefficients in double (ModeCoeffs), and set_mode rounds
// each once to T. In the code's names, with h = half_T_ and the decay coefficients negated ("Why the
// decay coefficients are stored negated", below), one step is:
//
//   per-mode columns   q, v, ncq = -c_q, ndk = -delta, y0, and w_a for each port a
//   free pass          dv = fmadd(ncq, fmadd(h, v, q), ndk v)      = -c_q (q + h v) - delta v
//                      dv = fmadd(y0, sum_a w_a ext_a, dv)         only with a known effort
//   apply              d  = fmadd(y0, sum_a w_a e_a, dv)           only with a solved effort; else dv
//                      v+ = v + d,    q+ = fmadd(h, v + v+, q)
//   port rows          flow_now_a  = sum_n w_an v_n                the start-of-step flow f
//   (stored in         flow_free_a = flow_now_a + sum_n w_an dv_n  f+ if no solved effort acts
//   double)            flow_end_a  = sum_n w_an v+_n               the end-of-step flow f+
//
// flow_now is the last step's flow_end, copied. Each sum over the modes is formed in T, in lanes,
// and widened to double once whole (mode_kernels.hpp; simd::dot after a setter); flow_free's
// addition is in double. The fused kernels form each sum_a w_a e_a from +0 in port order; the
// generic path (more than four ports) folds the efforts in blocks of up to four ports with a
// nonzero effort, one fmadd into dv per block.
//
// The port contract (ADR-0001 1, 2.4). Within a step every port has one effort. The known external
// efforts ext (an injection, a test impulse: decided before the step) enter in the free pass; the
// solved efforts e (what the junctions and contacts push with) enter in apply. The update is linear
// in the efforts, so
//
//   f+ = flow_free + Y0 e,        Y0(p, q) = sum_n w_pn w_qn y0_n   (+ y0 of each one-port element
//                                                                    on port p, when q = p)
//
// holds exactly: it is an identity of the update, not an approximation, and in floating point it
// holds to rounding, below 1e-13 of |flow_free| + sum |Y0 e| in double as test_high_band.cpp's
// "one-port elements in a bank: Y0, flows, displacement, the exact audit and sleep" measures it. Y0
// is the admittance the bank presents within one step, driving point and transfer, in m/(N s)
// between point ports. It is symmetric, and positive semidefinite: a Gram matrix with weights
// y0_n >= 0 (> 0 for every designed mode), the discrete counterpart of a passive (positive-real)
// admittance. init zeroes it, and only prepare() recomputes it.
//
// Why the junction solver needs it. A Cluster joins banks through junctions (rigid joins, springs
// and dampers, the hammer's contact) and must find, within one sample, the efforts that satisfy
// every junction law at the end-of-step flows, which depend on those same efforts. Knowing flow_free
// and Y0 before the efforts, it writes each law in the efforts alone and solves the laws together: a
// linear solve for the linear junctions, Newton for the contacts (cluster.hpp), no unit delay. Y0
// positive semidefinite and D >= 0 make every bank passive, so any network of banks and passive
// junction laws is passive and cannot go unstable (ADR-0001 1). The flow power-conjugate to a step's
// effort is its step mean, fbar = (flow_now + flow_end) / 2, not f+: the bank reports flow_now too.
//
// One step, phase by phase (ADR-0001 6). A Cluster drives the phases for all its banks (Cluster::step,
// cluster.hpp); a bank stepped alone (the case noise's, case_noise.hpp; the tests) takes the same
// calls in the same order.
//
//   phase            function          reads                          writes
//   1 known efforts  (the caller)      injections, impulses           ext, handed to free_pass
//   2 free pass      free_pass(ext)    q, v, ext, the last flow_end   flow_now, dv, flow_free
//   3 solve          (the Cluster)     flow_now, flow_free, Y0        the solved efforts e
//   4 apply          apply<Audit>(e)   dv, e, ext, the flow rows      q, v, flow_end, the audit
//   control tick     control_tick()    energy(), the activity mark    sleep, the discarded energy
//
// control_tick runs after the apply of every kControlPeriod-th step (32 samples).
//
// Sleep and wake (ADR-0001 8). A bank at rest still costs its full step; sleep skips that work once
// the bank has been quiet long enough.
// - Going to sleep. With sleep enabled (set_sleep), apply marks the bank active when the net effort
//   ext + e on a port exceeds that port's quiet threshold. control_tick calls a tick quiet when the
//   energy is below the sleep energy E_sleep and the bank was not active since the last tick. On the
//   quiet tick that follows hold_ticks = ceil(t_hold fs / 32) consecutive quiet ticks, the bank
//   zeroes its state and sleeps, so it has been quiet for at least the hold time, and it returns the
//   energy it discarded (all of it), which the Cluster books as dissipation.
// - Asleep, free_pass and apply do no mode work and report zero flows; Y0 is kept. That is exactly a
//   bank at rest, so nothing the Cluster built or precomputed changes on sleep.
// - Waking. Any nonzero effort wakes the bank: a known one in free_pass, or a solved one in apply.
//   That step is computed exactly like a step of an awake bank at rest, so no effort is ever dropped
//   and the audit stays exact. set_state, set_element_state, set_sleep with energy_j <= 0 and
//   set_sleep_locked(true) wake it too.
// - The default quiet threshold of port p, e_wake,p = sqrt(2 E_sleep / (T Y0_pp)), is the effort
//   that puts at most E_sleep into p's driving point in one step from rest. Each port has its own (a
//   beta port's is an acceleration); set_quiet_effort overrides one.
// - A Cluster locks sleep on the banks whose sleep its audit cannot follow exactly: Craig-Bampton
//   string banks, hosts (the banks strings are attached to: Cluster::add_string's host_bank), and
//   banks with a rigid-junction port (Cluster::prepare()).
//
// Memory. The bank owns none: its columns are views of one of two stores, chosen at init.
// - init(Arena&, ...) carves every column, struct-of-arrays, from an arena, contiguous and zeroed;
//   required_bytes() is its exact size. An arena (rt/arena.hpp) is the one block of memory that a
//   plan, the instrument as built for the audio thread, carves all its parts from while it is built.
// - init(const Storage&, ...) binds spans the caller owns. StringLayout lays many strings' banks out
//   in one contiguous store this way (string_layout.hpp): each string's q, v, ndk, ncq, y0 and
//   weights in blocks of block_modes(ports) modes (8 for one or two ports, 4 for three or four),
//   block_stride elements apart, and its dv, mass, stiff and diss contiguous.
// The per-sample functions never allocate. Each per-mode column is a ModeColumn (mode_column.hpp),
// mode n at data()[(n / chunk) chunk_stride + n % chunk], a contiguous column being the case
// chunk_stride == chunk. Every per-mode access outside the mode kernels goes through that strided
// addressing (ADR-0003 6.3), and the kernels take the columns' base pointers with the blocks'
// addressing (mode_kernels.hpp: Contig on an arena bank, Blocked on a layout string's), so every
// function below works on a layout string's bank too; with_modes and with_mode_runs say which loops
// read its blocks how.
//
// One-port elements (ADR-0002 5.3, 5.5, 5.7). An arena bank may also hold a sparse list of
// synthetic modes, each with weight 1 on one port and 0 on every other: the bridge's high-band
// Kelvin-Voigt elements, which carry the mobility of the board modes above the bank's band
// (ADR-0002 5.1). An element is a mode like any other, advanced by the same delta-form update with
// its port's effort, so it adds its y0 to Y0(g, g), its velocity to port g's flows and its q to the
// port's displacement, its energy to energy() and its losses to the audit. Its losses are booked
// through its drive u = sqrt(c) vbar (c its realized damping [kg/s], vbar its step-mean velocity, in
// double): D = T u^2, so the audit's element_dissipated and whatever consumes the drives (the
// feedback delay network, FDN, that renders the high band's tail: fdn_drive.hpp, ADR-0002 5.5) see
// the same numbers to the bit. The list costs O(elements) per step instead of the dense kernels'
// O(elements x ports).
//
// Energy and the audit (ADR-0001 2.3, 7). The conserved quantity is the discrete system's energy,
// H = sum_n (1/2) (m_n v_n^2 + m_n Omega_n^2 q_n^2): the mapped stiffness m Omega^2 (stiff,
// ModeCoeffs::stiffness) stands where m omega^2 stood, and differs from it by O((omega T)^2) (a
// quasistatic mode has them equal, by its mass: mode_design.hpp, "The level is chosen after the poles").
// Multiplying the trapezoidal rule's velocity equation by T m vbar, and using q+ - q = T vbar, gives
// per mode (m/2) (v+^2 - v^2) + (m Omega^2 / 2) (q+^2 - q^2) = T u vbar - 2 Sigma m T vbar^2. Summed
// over the modes, with sum_n u_n vbar_n = sum_p (ext_p + e_p) fbar_p, that is, per step and in exact
// arithmetic,
//
//   H+ - H = T sum_p (ext_p + e_p) fbar_p - D,        D = sum_n diss_n vbar_n^2 >= 0,
//
// with fbar_p = (flow_now_p + flow_end_p) / 2 and diss_n = 2 Sigma_n m_n T (ModeCoeffs::damping times
// T). As stored, each coefficient is rounded to T on its own (set_mode), so the update realizes a
// mass, damping and stiffness that differ from mass, diss and stiff by T's rounding, and the balance
// holds to rounding: apply<true> books both sides in double (last_audit(): port_work and
// dissipated), and "bank energy balance is exact per step in double, 1 to 16 ports and 468" checks them to
// 1e-12 of max(H, H+, |port_work| + dissipated) at every step; in the BDSM_FLOAT build the residual is
// of float's rounding instead.
// gross_work, T sum_p (|ext_p| + |e_p|) max(|f_p|, |flow_free_p|, |f+_p|), is the scale rounding acts
// on: the rounding of a solve follows the efforts and flows it handles, not the stored energy, so a
// Cluster's per-step check normalizes by it.
//
// Change marks. Readers that keep work derived from a bank must know when it goes stale. StringLayout
// gives each string's bank a byte of marks (Storage::fresh), of two bits: kNextFree, that the next free
// pass its fused apply precomputed still holds, and kUntouched, that nobody has changed the string since its
// last apply through the layout, which a Cluster's live set reads for many strings in one short scan
// (cluster_live.hpp). Every bank function that changes the state, coefficients or weights clears both, as
// free_pass and apply do on every step (touch); a change of the string outside its modes (its boundary's
// state or constants, its constraint mode, its dashpot's port: CBString) clears kUntouched alone
// (note_change), since the precomputed sums, which are of the modes, still hold. A Cluster also keeps values
// derived from a bank's state or its coefficients (a sub-stepped group's sums and tables,
// cluster_substep.hpp; a resting hammer and the strings' bounds, cluster_live.hpp): it compares two change
// counts with the values it last saw, edits_ (every change made through the setters, prepare() or init, and
// the clear() of going to sleep; free_pass and apply count none) and coeffs_ (every change of the
// coefficients or weights).
//
// Why the state is physical (q, v), never filter memories (ADR-0001 2.1). Every question about the
// body is then a direct read or write: energy() is a function of (q, v); set_state throws a hammer
// by giving its mode a velocity; port_displacement() gives a string's boundary its host's motion;
// sleep's rest is q = v = 0; and a coefficient change keeps the state's meaning (set_element: the
// stored energy changes by element_energy() after minus before). Filter memories would put a
// conversion through the coefficients into each.
//
// Why the delta form, with the decay separated (mode_design.hpp; ADR-0001 2.1). The update adds a
// small increment to v instead of multiplying it by coefficients near 1, and it stores
// delta = 1 - r^2 instead of c_v = h c_q + delta. Its determinant is then exactly 1 - delta for any
// rounding of h and c_q, so a mode's decay depends on delta alone, a small number kept to full
// relative precision. With c_v stored, modes near Nyquist lose their decay in float32 (c_v is close
// to 2 there: a 2.4% T60 error at 20 kHz, ADR-0001 2.1). "T1 modal bank accuracy, float" (and
// ", double") holds every mode up to 0.45 fs within 0.1 cent and 1% of its T60.
//
// Why the decay coefficients are stored negated (ncq = -c_q and ndk = -delta, the elements' too;
// mode_kernels.hpp, "Signs"). Every kernel computes the free increment as fmadd(ncq, q + h v, ndk v),
// with no negation of a result for a compiler to fold. Written -(c_q (q + h v) + delta v), the sign
// of an exactly zero increment was the compiler's: it may compute a negated multiply-add as FNMADD,
// +0 where IEEE negation gives -0, and compilers did so in scalar loops but not in vector ones, so a
// build's zero signs followed which loops it vectorized. Negating an operand is exact, so every value
// is as before, and the sign of an exactly zero increment is the source's in every build. Only some
// zeros' signs changed: a Level-1 change (the same equations, rounded differently, where Level 0 is
// bit for bit: ADR-0003 2.1), approved on 2026-12-13 (ADR-0003 6.3). A mode or element whose
// coefficients are zero, set so or never set, holds -0 there; c_q(n) and delta(n) read them back as
// set. Tests: "the decay coefficients are stored negated and read back as set"; test_simd.cpp, "the
// sign of an exactly zero free increment follows its terms on every backend".
//
// Why the free pass folds the known efforts in. The solver's unknowns should be the junction efforts
// alone. An effort decided before the step (an injection, a test impulse, a string's external
// effort) is applied in the free pass, so flow_free already holds its response, and
// f+ = flow_free + Y0 e holds with e the solved efforts only (ADR-0001 1). A sleeping bank that such
// an effort wakes then runs the whole step from rest, as an awake bank would.
//
// Why one to four ports have their own kernels (free_loop, apply_loop). With the port count and
// whether an effort applies fixed at compile time, a kernel makes one pass over the modes per phase,
// keeps each lane's P partial flow sums in registers (mode_kernels.hpp), and skips the effort sums on
// a step without one. StringLayout's runs (a layout string has at most kMaxBlockPorts = 4 ports) call
// the same kernels, or, with one to three ports and no audit, kernels::step_modes, which evaluates
// the same expressions on the same values in one pass; so the two paths compute the same values
// (string_layout.hpp: bit for bit, up to the sign of a zero sum). Above four ports (a board: 32 in the
// simple one, 468 with a place for every string) the generic path makes separate passes instead, each with
// few partial sums: the increment, the efforts in blocks of four ports, the state update, and the flow sums
// in blocks of eight ports (kernels::dot_block, whose sixteen partial-sum vectors, in double on NEON, stay in
// its 32 registers).
//
// The range form: one step in units, for a string bank that participants share. The parallel step may
// split one string's step among participants (ADR-0003 15.3 item 4; mode_kernels.hpp, "The range form",
// which says why a flow sum cannot be cut and why every unit gives the whole kernel's bits). Each pass
// becomes mode-range units, the per-mode work over the modes [m0, m1), and port-range units, the flow
// sums of the ports [a0, a1) over every mode, with a completion count between the two kinds. A string
// bank with one to four ports takes them beside free_pass and apply, per step in this order (the
// units of a phase in any order, on any participants):
//
//   pass    unit                                 writes
//   free    free_modes_range(m0, m1, ext, nx)    dv over [m0, m1); the first unit (holding mode 0) touch()es
//           free_ports_range(a0, a1, ext, nx)    flow_now, ext_ and flow_free of the ports [a0, a1);
//                                                the caller's ext from nx on: +0
//           (the string's free terms: CBString::hybrid_free_with, one unit)
//   apply   keep_efforts(e)                      every port's solved effort, as apply(e) keeps it
//           apply_modes_range<Audit>(m0, m1)     q and v over [m0, m1); the first touch()es, or, audited,
//                                                runs the whole apply<true>
//           apply_ports_range<Audit>(a0, a1)     flow_end of the ports [a0, a1) (audited: nothing)
//
// Each unit decides its pass's variant (whether a known or a solved effort acts) as free_pass and
// apply do, from the doubles' != 0.0, alike in every unit, from values no unit of the pass writes:
// the caller's row at the ports [0, nx) in the free pass, the kept efforts in the apply. A string
// passes nx = its interior ports: its beta effort is zero, and the unit that holds beta zeroes beta's
// slot of the row, as Cluster::free_phase does before free_pass, while no unit reads the slot. The
// audited apply runs whole in its first unit: its dissipation is one chain over the modes in mode
// order. A pass's first unit is the one whose range holds mode 0 (m0 = 0 < m1): a range may be empty,
// and an empty one does nothing, [0, 0) included. What the units require, unchecked (the job plan
// checks it when it splits a string): one to four ports, no one-port element, sleep disabled and the
// bank awake (a Cluster's string banks: prepare() refuses sleep on them), and the kernels' bounds: a
// range that is not empty starts at a multiple of kernels::lanes_for<P>() and ends on one or at
// modes(), and an empty one (m0 = m1) may lie anywhere in [0, modes()]; 0 <= a0 <= a1 <= P.
//
// The generic range form: a step on the generic path in units (ADR-0003 4.3's L0 and its note of 2026-12-21,
// item (e); the P3 plan, P3.4 and P3.5). A bank on that path (more than four ports: a board, 32 ports on the
// simple two-axis bridge or 468 on the full one, its one-port elements included; a string with four interior
// ports or more, which has no elements) splits the same way for its cluster's job (cluster_job.hpp), into
// mode-range units over [m0, m1) and port-range units over the ports [a0, a1), a completion count between
// them, beside free_pass and apply:
//
//   pass    unit                                 writes
//   free    free_modes_generic(m0, m1, ext)      dv over [m0, m1); the unit holding mode 0 touch()es
//           free_ports_generic(a0, a1, ext)      flow_now, ext_ and flow_free of the ports [a0, a1); the
//                                                elements on them: their dv, their scatter onto flow_free
//   apply   a board: apply_ranges_begin(e), by   every port's solved effort; the quiet test
//           the driver
//           a string: keep_efforts(e), by the    every port's solved effort (its sleep is locked: no quiet
//           unit that folds its reaction         test)
//           apply_modes_generic(m0, m1)          q and v over [m0, m1); the unit holding mode 0 touch()es
//           apply_ports_generic(a0, a1)          flow_end of the ports [a0, a1); the elements on them:
//                                                their state, drives and scatter onto flow_end
//
// Why the bits are free_pass's and apply<false>'s (Level 0, ADR-0003 2.2). The generic path's per-mode
// passes (the increment, the efforts' term in blocks, the state update) give each mode a result of its
// own, so any partition of the modes gives each the same operations on the same values; each unit
// gathers the same effort blocks, from the caller's row (the free pass) or the kept efforts (the apply),
// which no unit of the pass writes. A port's flow sum is one chain over every mode in dot_block's lanes,
// which do not depend on the ports beside it, so it is whole in the one unit that holds the port, and
// nothing else writes the port's rows; its elements follow its sum in element order, as free_elements and
// apply_elements scatter them, and each element's update is its own. An element's known or solved effort
// term is decided from the whole row (whether any port's effort is nonzero), alike in every unit, since
// fmadd with a zero effort would turn an increment of -0 into +0. The audited apply has no range form: its
// dissipation is one chain over the modes in mode order, so an audited step runs apply<true> whole. What
// the units require, unchecked (a cluster's plan splits only host banks and strings, and prepare() locks the
// sleep of both): the generic path, contiguous columns (an arena bank; a bank in blocks has at most four
// ports), and the bank awake for good, its sleep locked or disabled (a sleeping bank's passes skip its
// modes; the quiet test still runs, in apply_ranges_begin); 0 <= m0 <= m1 <= modes(),
// 0 <= a0 <= a1 <= ports(), empty ranges allowed.
//
// Why with_modes picks the column access once per loop (mode_column.hpp). A choice per access,
// contiguous() ? data()[n] : c[n], is folded by the compiler into the strided form (measured: +7-11%
// on the sub-stepped keys' loops). So a loop over the modes is written once against the access it is
// given, and with_modes instantiates it twice: plain indexing on an arena bank, the strided form on a
// layout string's.
//
// Not here: how the coefficients are designed (mode_design.hpp: pole matching; the bilinear design of
// synthetic elements); the kernels' lanes, summation order and zero signs (mode_kernels.hpp); the
// junction solve, and which banks may sleep (cluster.hpp: Cluster::prepare() locks the others); a
// string's boundary and its beta port (cb_string.hpp); many strings' modes in one store, stepped in
// one pass per phase (string_layout.hpp); sub-stepping (cluster_substep.hpp); an output tap
// (assemblies read flows or states; the sleep bound on a bank's output contribution waits for the
// mic matrix, the weights by which virtual microphones hear each part's radiation: ADR-0001 8).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/fp.hpp"
#include "bdsm/resonators/mode_column.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/mode_kernels.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/simd/simd.hpp"

namespace bdsm {

// ===========================================================================================================
// The audit of one step
// ===========================================================================================================

/// Per-step energy bookkeeping of one bank (filled by apply<true>), in joules, double. With H the
/// stored energy (energy()) before the step and H+ after it, the update's exact discrete balance
/// (ADR-0001 2.3) holds to rounding:
///
///   H+ - H = port_work - dissipated
///
/// and gross_work is the scale rounding acts on, by which a check normalizes the residual
/// (ADR-0001 7). Below, e_p is port p's whole effort (its known ext_p plus its solved one), fbar_p =
/// (flow_now_p + flow_end_p) / 2 its step-mean flow, vbar a mode's step-mean velocity, and damping
/// ModeCoeffs::damping, 2 Sigma m [kg/s]. apply<true> overwrites the whole record every step (all zero
/// on a step the bank sleeps through), apply<false> leaves it, and control_tick writes `discarded`
/// after the apply. A Cluster sums its banks' records into its ClusterAudit (cluster.hpp,
/// apply_phase); StringLayout's audited runs write a layout string's (ModalBank::step_audit).
struct BankStepAudit {
  double dissipated = 0.0;  ///< T * sum damping * vbar^2 over modes, plus element_dissipated
  double port_work = 0.0;   ///< T * sum_p e_p * fbar_p, all efforts (external + solved)
  double ext_work = 0.0;    ///< the external-effort part of port_work
  /// T * sum_p |e_p| * max|f_p|, plus T |e_g| max(|v|, |v_free|, |v+|) per one-port element:
  /// the scale rounding acts on. Here |e_p| (and |e_g|) is |ext| + |eff| on that port, and max|f_p|
  /// the largest of |flow_now_p|, |flow_free_p| and |flow_end_p|.
  double gross_work = 0.0;
  double discarded = 0.0;  ///< energy zeroed by going to sleep this step
  /// The one-port elements' part of `dissipated`: T * sum_i u_i^2 over the element drives
  /// u_i = sqrt(c_i) vbar_i, summed in element order as s = fmadd(u_i, u_i, s), then times T.
  double element_dissipated = 0.0;
};

// ===========================================================================================================
// ModalBank
// ===========================================================================================================

// ModalBank's two friends, declared so that it can name them (its private section says what each
// does with the access).
template <class T>
class StringLayout;
template <class T>
class Cluster;

/// One vibrating body as N damped modes with P ports. The model, the update and the port contract
/// are the overview at the top of this file.
///
/// T is the type of the per-mode columns (sample_t: double, or float in the BDSM_FLOAT build). The port
/// rows and Y0 are stored in double (each flow's sum over the modes formed in T, then widened), and
/// the energy and the audit are computed in double. Life cycle: init (from an arena, or on caller
/// storage); set_mode and set_weight for every mode, set_element for each one-port element, then
/// prepare(); then per sample free_pass and apply, with control_tick after every kControlPeriod-th
/// apply. The bank owns no memory: its columns are views of the arena or of the caller's storage,
/// which must outlive it. It has no synchronization: one thread at a time calls it (the thread that
/// builds the plan; then the audio thread, which steps it and may reconfigure it at control rate, or the
/// participant that runs its unit in a job of its cluster), but for the range units of a split bank, a
/// board's or a string's, which several participants run at once, each on a range of its own.
template <class T>
class ModalBank {
 public:
  // =========================================================================================================
  // Construction and plan time: sizes, storage, init
  // =========================================================================================================

  /// Most ports of a bank on caller storage, and the most that a cluster takes in a string or a sub-stepped
  /// key; and the most whose weight columns the bank itself has room for (w_). 32 are the 16 segments of a
  /// simple soundboard's bridges, each moving vertically and horizontally.
  static constexpr int kMaxPorts = 32;
  /// Most ports of a bank from an arena. A bank with more than kMaxPorts is wide: a soundboard that has a
  /// place of its own for each of the piano's 236 strings has 472 (ADR-0004), and would have 708 with a third
  /// direction there. A wide bank keeps the views of its weight columns and its override marks in the arena
  /// (w_, quiet_override_); all else is the same for every bank.
  static constexpr int kMaxArenaPorts = 1024;

  /// An uninitialized bank (initialized() is false: no modes, no ports, no storage) until init.
  ModalBank() noexcept = default;
  /// Not copyable: a copy would be a second view of the same columns (the bank owns no memory).
  ModalBank(const ModalBank&) = delete;
  ModalBank& operator=(const ModalBank&) = delete;

  /// Most one-port elements an arena bank takes.
  static constexpr int kMaxElements = 256;

  /// Bytes init(Arena&, modes, ports, elements) carves from an arena, each allocation rounded up to
  /// Arena::kAlign as Arena::bytes_for counts it. elements <= 0 counts as none. Plan time; it
  /// allocates nothing itself. Exact: "ModalBank::required_bytes is exactly what init uses" checks
  /// it to the byte, for banks without elements.
  static std::size_t required_bytes(int modes, int ports, int elements = 0) noexcept {
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    const auto e = static_cast<std::size_t>(elements > 0 ? elements : 0);
    // Nine mode columns (q, v, dv, ndk, ncq, y0, mass, stiff, diss) and one weight column per port
    // in T; Y0 and six port rows (flow_now, flow_free, flow_end, ext, eff, quiet) in double; per
    // element eight T arrays (eq, ev, edv, endk, encq, ey0, emass, estiff), two double ones (egain,
    // eu) and its port (int).
    std::size_t b = 9 * Arena::bytes_for<T>(n) + p * Arena::bytes_for<T>(n) +
                    Arena::bytes_for<double>(p * p) + 6 * Arena::bytes_for<double>(p);
    // A wide bank: a view per weight column, and the override marks.
    if (ports > kMaxPorts)
      b += Arena::bytes_for<ModeColumn<T>>(p) + Arena::bytes_for<std::uint32_t>(override_words(p));
    if (e > 0) b += 8 * Arena::bytes_for<T>(e) + 2 * Arena::bytes_for<double>(e) + Arena::bytes_for<int>(e);
    return b;
  }

  /// Ports a bank whose columns are stored in blocks takes at most (Storage::block_stride): the
  /// fused kernels' range (mode_kernels.hpp); the generic path past it reads contiguous columns.
  static constexpr int kMaxBlockPorts = 4;
  /// Modes per block of a bank with `ports` ports (1 to kMaxBlockPorts) in blocks: the fused
  /// kernels' chunk (kernels::lanes_for), so that a block is a chunk and the kernels' scalar tail
  /// lies in one block.
  static constexpr std::size_t block_modes(int ports) noexcept { return ports <= 2 ? 8 : 4; }

  /// The change marks a StringLayout keeps for a string (Storage::fresh, the overview's "Change marks"):
  /// the next free pass that its fused apply precomputed still holds.
  static constexpr std::uint8_t kNextFree = 1;
  /// Nobody has changed the string's motion since its last apply through the layout's kernels: its modes'
  /// state and coefficients, its weights, its boundary's state and constants, its constraint mode and its
  /// dashpot's port are what that step left. (Its impedance to its host, a damper's c included, is nothing of
  /// the kind.)
  static constexpr std::uint8_t kUntouched = 2;

  /// Storage a caller provides for init(const Storage&, ...) instead of an arena. With
  /// block_stride 0 (the default) every mode span is contiguous. Otherwise the block columns q, v,
  /// ndk, ncq, y0 and w[a] (for every port a) hold their modes in chunks of block_modes(ports),
  /// block_stride elements apart (mode_column.hpp), each span covering ModeColumn<T>::extent(modes,
  /// block_stride, block_modes(ports)) elements at least, and the bank has at most
  /// kMaxBlockPorts ports (StringLayout carves one per string from its blocks, ADR-0003 6.3).
  /// dv, mass, stiff and diss are contiguous, at least `modes` elements each; Y0 holds at least
  /// ports^2 and each port span at least `ports`. The bank uses those elements and never touches
  /// the others (a block's other columns, its padding).
  /// `fresh` (nullable): a byte of change marks (kNextFree, kUntouched), which the bank clears
  /// whenever its state, coefficients or weights change through any of its own functions, and on
  /// every step (free_pass and apply: touch()); StringLayout, which owns it, sets them.
  /// The spans must outlive the bank. Tests: "a bank on caller storage runs bit for bit as an arena
  /// bank; short storage is refused"; "a bank on caller storage in blocks runs bit for bit as an
  /// arena bank; bad blocks are refused".
  struct Storage {
    /// The nine mode columns, as the bank's columns of the same names (its data members below).
    std::span<T> q, v, dv, ndk, ncq, y0, mass, stiff, diss;  // ndk, ncq: -delta, -c_q
    /// w[a]: port a's weight column, for a < ports.
    std::span<T> w[kMaxPorts];
    /// Y0 (ports^2, row-major) and the six port rows, as the bank's.
    std::span<double> Y0, flow_now, flow_free, flow_end, ext, eff, quiet;
    /// The change marks described above (nullable).
    std::uint8_t* fresh = nullptr;
    /// 0: every mode span contiguous; else the blocks' stride, in elements.
    std::size_t block_stride = 0;
  };

  /// Carve the bank from the arena. Also resets every sleep setting and state (sleep
  /// disabled, unlocked, awake), so a re-initialized bank starts fresh. The sample rate
  /// fs_hz must be finite and positive.
  ///
  /// The bank is initialized() only once init has returned ok. Every failure
  /// (invalid_argument, returned before the arena is touched, or out_of_memory) leaves it
  /// uninitialized, also when an earlier init had succeeded: no modes, no ports, no
  /// storage. set_sleep and set_quiet_effort then return not_ready, Cluster::add_bank
  /// refuses the bank, a Cluster that already holds it returns not_ready from its next
  /// prepare(), prepare() does nothing, and free_pass, apply and control_tick touch no
  /// memory.
  ///
  /// `elements` (0 to kMaxElements) one-port elements follow the modes (set_element); each
  /// starts as a unit mass on port 0 with no spring, no damping, no y0 and no state, which
  /// adds nothing to any flow or to Y0 until set_element configures it.
  ///
  /// Every mode starts as a unit mass with zero coefficients (finish_init) and every weight as 0:
  /// call set_mode, set_weight and prepare() before the first step. Plan time. Tests: "a failed
  /// init leaves the bank uninitialized"; "sleep settings: init resets them, bad arguments and a lock
  /// are refused".
  Status init(Arena& arena, int modes, int ports, double fs_hz, int elements = 0) noexcept {
    // 1. Start from the uninitialized state, so that every failure below leaves the bank in it.
    reset_uninitialized();
    // 2. Refuse bad arguments before the arena is touched.
    if (!init_args_ok(modes, ports, fs_hz, kMaxArenaPorts) || elements < 0 || elements > kMaxElements)
      return Status::invalid_argument;
    // 3. The sample rate, the step and the default hold.
    set_rate(fs_hz);
    // 4. Carve the element arrays, then the mode columns (an arena bank's are contiguous), then Y0
    //    and the port rows. The arena hands each out zeroed.
    if (elements > 0) {
      const auto e = static_cast<std::size_t>(elements);
      eq_ = arena.alloc<T>(e);
      ev_ = arena.alloc<T>(e);
      edv_ = arena.alloc<T>(e);
      endk_ = arena.alloc<T>(e);
      encq_ = arena.alloc<T>(e);
      ey0_ = arena.alloc<T>(e);
      emass_ = arena.alloc<T>(e);
      estiff_ = arena.alloc<T>(e);
      egain_ = arena.alloc<double>(e);
      eu_ = arena.alloc<double>(e);
      eport_ = arena.alloc<int>(e);
    }
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    ModeColumn<T>* const columns[] = {&q_, &v_, &dv_, &ndk_, &ncq_, &y0_, &mass_, &stiff_, &diss_};
    for (ModeColumn<T>* c : columns) *c = ModeColumn<T>(arena.alloc<T>(n));
    if (ports > kMaxPorts) {
      const std::span<ModeColumn<T>> views = arena.alloc<ModeColumn<T>>(p);
      const std::span<std::uint32_t> marks = arena.alloc<std::uint32_t>(override_words(p));
      // No room: step 5's failure, now, since the columns below are written through the views.
      if (arena.failed()) {
        reset_uninitialized();
        return Status::out_of_memory;
      }
      w_ = views.data();
      quiet_override_ = marks.data();
    }
    for (std::size_t i = 0; i < p; ++i) w_[i] = ModeColumn<T>(arena.alloc<T>(n));
    contiguous_ = true;
    Y0_ = arena.alloc<double>(p * p);
    flow_now_ = arena.alloc<double>(p);
    flow_free_ = arena.alloc<double>(p);
    flow_end_ = arena.alloc<double>(p);
    ext_ = arena.alloc<double>(p);
    eff_ = arena.alloc<double>(p);
    quiet_ = arena.alloc<double>(p);
    // 5. An arena too small fails an allocation (an empty span; failed() stays set): forget the
    //    partial carving, so that nothing writes through an empty span (with no ports and no modes,
    //    the step functions touch no memory and set_sleep refuses, as the doc above says).
    if (arena.failed()) {
      reset_uninitialized();
      return Status::out_of_memory;
    }
    // 6. The elements start inert: unit masses whose zero coefficients are stored negated, -0
    //    ("Why the decay coefficients are stored negated"), on port 0 with y0 0.
    ne_ = elements;
    for (T& m : emass_) m = T(1);
    for (T& x : endk_) x = -T(0);  // the negation of zero coefficients
    for (T& x : encq_) x = -T(0);
    // 7. The modes' defaults and the sizes: initialized() from here on.
    finish_init(modes, ports);
    return Status::ok;
  }

  /// Bind the bank to caller-provided storage (Storage) and initialize it there: the same
  /// bank as init(Arena&, ...) gives, with every array zeroed, the modal masses 1 and the negated
  /// coefficient columns -0, so it runs bit for bit as an arena bank. Fails with invalid_argument,
  /// touching nothing, for the arguments init(Arena&, ...) refuses, for a span shorter than Storage
  /// asks for, and, in blocks (block_stride != 0), for more than kMaxBlockPorts ports, a
  /// block_stride below the chunk (block_modes(ports)), a gap (block_stride minus the chunk) above
  /// ModeColumn::kMaxGap, or an extent of `modes` modes that overflows std::size_t; every failure
  /// leaves the bank uninitialized.
  ///
  /// No one-port elements here (elements() is 0): they are an arena bank's. Plan time.
  Status init(const Storage& s, int modes, int ports, double fs_hz) noexcept {
    // 1. Start uninitialized; refuse what init(Arena&, ...) refuses.
    reset_uninitialized();
    if (!init_args_ok(modes, ports, fs_hz, kMaxPorts)) return Status::invalid_argument;
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    // 2. In blocks: at most kMaxBlockPorts ports, a block of a chunk at least, and a gap a column
    //    takes (ModeColumn::kMaxGap), with n modes' extent within std::size_t (the last test).
    //    Unblocked, the stride is the chunk: every column contiguous.
    const bool blocked = s.block_stride != 0;
    const std::size_t chunk = blocked ? block_modes(ports) : kModeChunk;
    const std::size_t bs = blocked ? s.block_stride : chunk;
    if (blocked && (ports > kMaxBlockPorts || bs < chunk || bs - chunk > ModeColumn<T>::kMaxGap ||
                    (n - 1) / chunk > (std::numeric_limits<std::size_t>::max() - chunk) / bs))
      return Status::invalid_argument;
    // 3. Every span long enough, before anything is written: a block column to its n modes' extent
    //    (ModeColumn::extent), a contiguous one to n, each port row to P, Y0 to P^2.
    const std::size_t extent = ModeColumn<T>::extent(n, bs, chunk);
    const std::span<T> mode_spans[] = {s.q, s.v, s.dv, s.ndk, s.ncq, s.y0, s.mass, s.stiff, s.diss};
    constexpr bool kBlockColumn[] = {true, true, false, true, true, true, false, false, false};
    for (std::size_t c = 0; c < std::size(mode_spans); ++c)
      if (mode_spans[c].size() < (kBlockColumn[c] ? extent : n)) return Status::invalid_argument;
    for (std::size_t a = 0; a < p; ++a)
      if (s.w[a].size() < extent) return Status::invalid_argument;
    const std::span<double> port_spans[] = {s.flow_now, s.flow_free, s.flow_end, s.ext, s.eff, s.quiet};
    for (const std::span<double>& r : port_spans)
      if (r.size() < p) return Status::invalid_argument;
    if (s.Y0.size() < p * p) return Status::invalid_argument;
    // 4. The rate; the block columns with the blocks' stride and chunk, the others contiguous over
    //    their first n elements; and whether every column is contiguous (contiguous_: with_modes'
    //    plain indexing and the kernels' Contig addressing).
    set_rate(fs_hz);
    ModeColumn<T>* const columns[] = {&q_, &v_, &dv_, &ndk_, &ncq_, &y0_, &mass_, &stiff_, &diss_};
    for (std::size_t c = 0; c < std::size(columns); ++c)
      *columns[c] = kBlockColumn[c] ? ModeColumn<T>(mode_spans[c].data(), bs, chunk)
                                    : ModeColumn<T>(mode_spans[c].first(n));
    for (std::size_t a = 0; a < p; ++a) w_[a] = ModeColumn<T>(s.w[a].data(), bs, chunk);
    contiguous_ = true;
    for (const ModeColumn<T>* c : columns) contiguous_ = contiguous_ && c->contiguous();
    for (std::size_t a = 0; a < p; ++a) contiguous_ = contiguous_ && w_[a].contiguous();
    // 5. The port rows: the first P elements of each span, P^2 of Y0's.
    Y0_ = s.Y0.first(p * p);
    flow_now_ = s.flow_now.first(p);
    flow_free_ = s.flow_free.first(p);
    flow_end_ = s.flow_end.first(p);
    ext_ = s.ext.first(p);
    eff_ = s.eff.first(p);
    quiet_ = s.quiet.first(p);
    // 6. What an arena hands out zeroed. Only the bank's own elements, through the addressing: a
    //    block's other columns and its padding stay as they were (the blocked test's
    //    gaps_poisoned()).
    for (ModeColumn<T>* c : columns)
      for (std::size_t i = 0; i < n; ++i) (*c)[i] = T(0);
    for (std::size_t a = 0; a < p; ++a)
      for (std::size_t i = 0; i < n; ++i) w_[a][i] = T(0);
    std::span<double>* const doubles_used[] = {&Y0_,  &flow_now_, &flow_free_, &flow_end_,
                                               &ext_, &eff_,      &quiet_};
    for (std::span<double>* r : doubles_used)
      for (double& x : *r) x = 0.0;
    // 7. The layout's marks: a free pass it precomputed for this storage no longer holds.
    fresh_ = s.fresh;
    touch();
    // 8. The modes' defaults (unit masses, -0 coefficients) and the sizes: initialized() from here.
    finish_init(modes, ports);
    return Status::ok;
  }

  /// init() has succeeded: the bank has its modes, ports and storage.
  [[nodiscard]] bool initialized() const noexcept { return p_ > 0; }

  // =========================================================================================================
  // Configuration: modes, weights, one-port elements, prepare()
  // =========================================================================================================
  // Plan time, or between steps at control rate (a Cluster's commit hook may retune a string's bank
  // when it applies a staged string update at a control tick: cluster.hpp, stage_string_update).
  // None of it allocates; none of it is a per-sample function.

  /// Set mode n's coefficients (from mode_design). Call prepare() afterwards.
  ///
  /// Each coefficient is rounded once to T. c_q and delta are stored negated (ncq, ndk), and the
  /// damping as diss = damping T [kg], so that the audit's dissipation is sum_n diss_n vbar_n^2 [J];
  /// c.c_v is not used (the decay-separated form needs only c_q and delta). The state (q, v) is
  /// kept. n in [0, modes()), not checked. Counts a coefficient change (coeffs_) and an edit.
  void set_mode(int n, const ModeCoeffs& c) noexcept {
    const auto i = static_cast<std::size_t>(n);
    // Rounded to T first, then negated: the negation is exact, so c_q(n) and delta(n) read back the
    // rounded coefficients bit for bit, and zero coefficients are stored as -0.
    ndk_[i] = -static_cast<T>(c.delta);
    ncq_[i] = -static_cast<T>(c.c_q);
    y0_[i] = static_cast<T>(c.y0);
    mass_[i] = static_cast<T>(c.mass);
    stiff_[i] = static_cast<T>(c.stiffness);
    diss_[i] = static_cast<T>(c.damping * T_);
    prepared_ = false;
    ++coeffs_;
    edit();
  }

  /// Mode shape of mode n at port p (dimensionless for points; kg for Craig-Bampton beta ports).
  /// Rounded once to T. Call prepare() afterwards (Y0 and the cached flows depend on it). Indices
  /// not checked. Counts a coefficient change (coeffs_) and an edit.
  void set_weight(int port, int n, double w) noexcept {
    // The stored flows stay the last step's until prepare(). A quiet key's are still to be formed: with the
    // weights that step had.
    if (flows_behind_) [[unlikely]]
      recompute_flows();
    w_[static_cast<std::size_t>(port)][static_cast<std::size_t>(n)] = static_cast<T>(w);
    prepared_ = false;
    ++coeffs_;
    edit();
  }

  /// Configure one-port element i (0 <= i < elements()) on `port` with coefficients c (for
  /// the bridge's high band, design_bilinear_mode). Its state (q, v) is kept: a change of mass
  /// or stiffness changes its stored energy by element_energy() after minus before, which a
  /// caller books as parametric work (ADR-0002 5.5). Call prepare() afterwards (Y0 changes),
  /// and on a host (a bank strings are attached to) Cluster::refresh_hosts() before the next
  /// step. invalid_argument, changing nothing, for a bad index or port, a mass that is not
  /// positive and finite, or a negative damping, stiffness or y0 (or a non-finite one). Counts a
  /// coefficient change and an edit. Test: "one-port elements in a bank: Y0, flows, displacement,
  /// the exact audit and sleep".
  Status set_element(int i, int port, const ModeCoeffs& c) noexcept {
    // 1. Refuse, changing nothing. Each bound is written !(x > 0) or !(x >= 0), so NaN fails too.
    if (i < 0 || i >= ne_ || port < 0 || port >= p_) return Status::invalid_argument;
    if (!(c.mass > 0.0) || !std::isfinite(c.mass) || !(c.damping >= 0.0) || !std::isfinite(c.damping) ||
        !(c.stiffness >= 0.0) || !std::isfinite(c.stiffness) || !(c.y0 >= 0.0) || !std::isfinite(c.y0))
      return Status::invalid_argument;
    // 2. Store as set_mode does (rounded to T, the decay coefficients negated). The damping c enters
    //    only as the drive gain sqrt(c) [sqrt(kg/s)], in double: the audit books T u^2 with
    //    u = sqrt(c) vbar, which is T c vbar^2 in exact arithmetic.
    const auto k = static_cast<std::size_t>(i);
    eport_[k] = port;
    endk_[k] = -static_cast<T>(c.delta);
    encq_[k] = -static_cast<T>(c.c_q);
    ey0_[k] = static_cast<T>(c.y0);
    emass_[k] = static_cast<T>(c.mass);
    estiff_[k] = static_cast<T>(c.stiffness);
    egain_[k] = std::sqrt(c.damping);
    prepared_ = false;
    ++coeffs_;
    edit();
    return Status::ok;
  }

  /// Recompute Y0 and the cached start-of-step flows after configuration changes. Does
  /// nothing on a bank that is not initialized() (prepared() stays false).
  ///
  /// Also the default quiet thresholds, which follow Y0's diagonal. Y0 is summed in double, in mode
  /// order; cost O(P^2 N). Counts an edit (and so voids a layout's precomputed free pass).
  void prepare() noexcept {
    if (!initialized()) return;
    edit();
    const auto P = static_cast<std::size_t>(p_);
    const auto N = static_cast<std::size_t>(n_);
    // 1. Y0(a, b) = sum_n w_an w_bn y0_n over the upper triangle, mirrored, so that Y0 is symmetric
    //    bit for bit ("port contract for 1 to 16 ports: flows match a reference, f+ = flow_free +
    //    Y0 e, Y0 PSD" checks Y0(p, q) == Y0(q, p)).
    for (std::size_t a = 0; a < P; ++a) {
      for (std::size_t b = a; b < P; ++b) {
        double s = 0.0;  // in mode order, run by run (with_mode_runs)
        with_mode_runs(N, [&](auto m, std::size_t i0, std::size_t i1) noexcept {
          for (std::size_t i = i0; i < i1; ++i)
            s = fmadd(static_cast<double>(m(w_[a], i)) * static_cast<double>(m(w_[b], i)),
                      static_cast<double>(m(y0_, i)), s);
        });
        Y0_[a * P + b] = s;
        Y0_[b * P + a] = s;
      }
    }
    // 2. One-port elements: Y0(g, g) += y0_E, in element order after the dense sum.
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto g = static_cast<std::size_t>(eport_[k]);
      Y0_[g * P + g] += static_cast<double>(ey0_[k]);
    }
    // 3. The cached flows from the current state, which a weight change moves.
    recompute_flows();
    // 4. The default quiet thresholds, sqrt(2 E_sleep / (T Y0_pp)), from the new diagonal.
    update_quiet_thresholds();
    prepared_ = true;
  }

  // =========================================================================================================
  // Sleep and wake: the settings (ADR-0001 section 8)
  // =========================================================================================================

  static constexpr double kDefaultHoldS = 0.05;  ///< the default hold [s]; DESIGN.md: quiet for 50 ms
  /// Longest hold set_sleep accepts: one hour. Below 19 MHz its tick count stays under
  /// kMaxHoldTicks, so every accepted hold is counted exactly at any audio rate.
  static constexpr double kMaxHoldS = 3600.0;
  /// Largest hold in control ticks, INT_MAX - 1, so the quiet-tick count (at most one
  /// more) never overflows. The tick count is capped here before it is converted to int;
  /// the default 50 ms hold reaches the cap only at a sample rate above 1.37e12 Hz.
  static constexpr int kMaxHoldTicks = std::numeric_limits<int>::max() - 1;

  /// Enable sleep (ADR-0001 section 8). The bank zeroes its state and sleeps once it has
  /// been observed quiet for at least hold_s: its energy below energy_j at every control
  /// tick of that span, and every port effort at or below the port's quiet threshold at
  /// every step of it. The hold is counted in control ticks at the bank's own fs,
  /// ceil(hold_s fs / kControlPeriod), capped at kMaxHoldTicks. energy_j <= 0 disables
  /// sleep (the default after init) and wakes a sleeping bank.
  /// Returns not_ready unless initialized(), invalid_argument for a non-finite energy_j or
  /// a hold_s outside [0, kMaxHoldS] (NaN included), and invalid_argument when sleep is
  /// locked and energy_j > 0: Cluster::prepare() locks it on banks whose sleep the
  /// cluster's energy audit cannot follow exactly (Craig-Bampton string banks, the banks strings
  /// are attached to, banks with a rigid-junction port). A refused call changes nothing.
  /// energy_j is E_sleep [J], hold_s the hold [s]. Tests: "sleep only after at least 50 ms of
  /// observed quiet, within one control period"; "sleep settings: init resets them, bad arguments
  /// and a lock are refused"; "sleep hold: long holds are refused and the tick count never
  /// overflows".
  Status set_sleep(double energy_j, double hold_s = kDefaultHoldS) noexcept {
    if (!initialized()) return Status::not_ready;
    // Refuse first. The hold's bounds are written !(x >= 0) and !(x <= max), so a NaN fails them.
    if (!std::isfinite(energy_j) || !(hold_s >= 0.0) || !(hold_s <= kMaxHoldS))
      return Status::invalid_argument;
    const bool enable = energy_j > 0.0;
    if (enable && sleep_locked_) return Status::invalid_argument;
    sleep_energy_ = enable ? energy_j : 0.0;
    hold_s_ = hold_s;
    hold_ticks_ = hold_ticks_for(hold_s);
    // A new setting starts a new hold: no quiet tick counted, no effort marked.
    quiet_ticks_ = 0;
    active_ = false;
    if (!enable) asleep_ = false;  // a sleeping bank is at rest: waking it changes nothing
    // The default thresholds scale with sqrt(E_sleep).
    update_quiet_thresholds();
    return Status::ok;
  }

  /// Override port p's quiet threshold (in the port's effort unit; ADR-0001 section 8's
  /// e_wake,p). The default, sqrt(2 E_sleep / (T Y0_pp)), is the effort that puts at most
  /// E_sleep into the port's driving point in one step from rest. A negative threshold
  /// restores the default. Returns not_ready unless initialized(), invalid_argument for a
  /// bad port or a NaN threshold. An override survives set_sleep and prepare(). Test: "per-port
  /// quiet thresholds: default value, one-step energy, effect on the hold".
  Status set_quiet_effort(int port, double threshold) noexcept {
    if (!initialized()) return Status::not_ready;
    if (port < 0 || port >= p_ || std::isnan(threshold)) return Status::invalid_argument;
    // The port's bit among the override marks. A negative threshold clears it, and the update below
    // restores the default.
    const auto a = static_cast<std::size_t>(port);
    std::uint32_t& marks = quiet_override_[a / 32];
    const std::uint32_t bit = std::uint32_t{1} << (a % 32);
    if (threshold < 0.0) {
      marks &= ~bit;
    } else {
      marks |= bit;
      quiet_[a] = threshold;
    }
    update_quiet_thresholds();
    return Status::ok;
  }

  /// Lock (or unlock) sleep. A locked bank never sleeps, and set_sleep() refuses to
  /// enable it. Cluster::prepare() sets the lock from the cluster's topology; other
  /// callers should not need it. Locking a sleeping bank wakes it (its state is zero).
  void set_sleep_locked(bool locked) noexcept {
    sleep_locked_ = locked;
    // Locking wakes a sleeping bank, which changes nothing (its state is zero), and drops the
    // quiet count: a locked bank counts no ticks, so its hold starts afresh once unlocked.
    if (locked) {
      asleep_ = false;
      quiet_ticks_ = 0;
    }
  }

  /// Sleep is enabled: sleep_energy() > 0 (set_sleep).
  [[nodiscard]] bool sleep_enabled() const noexcept { return sleep_energy_ > 0.0; }
  /// Sleep is locked (set_sleep_locked; Cluster::prepare() sets the lock).
  [[nodiscard]] bool sleep_locked() const noexcept { return sleep_locked_; }
  /// E_sleep [J], the energy a quiet tick stays below (0 while sleep is disabled).
  [[nodiscard]] double sleep_energy() const noexcept { return sleep_energy_; }
  /// The hold as set [s] (kDefaultHoldS after init).
  [[nodiscard]] double sleep_hold() const noexcept { return hold_s_; }
  /// The hold in control periods, ceil(hold_s fs / kControlPeriod) capped at kMaxHoldTicks:
  /// the bank sleeps on the quiet tick that follows this many consecutive quiet ticks.
  [[nodiscard]] int sleep_hold_ticks() const noexcept { return hold_ticks_; }
  /// Effective quiet threshold of port p. A port on the default is infinite while sleep
  /// is disabled or its Y0_pp is zero (it cannot move the bank).
  [[nodiscard]] double quiet_effort(int port) const noexcept {
    return quiet_[static_cast<std::size_t>(port)];
  }

  // =========================================================================================================
  // Per sample: the audio path (no allocation, no locks, BDSM_NONBLOCKING)
  // =========================================================================================================

  /// Phase 2: free response. ext (nullable, one per port) are known efforts for this
  /// step (injections, test impulses); they are folded into flow_free. A sleeping bank
  /// wakes on any nonzero ext and runs the step from rest.
  ///
  /// Writes flow_now (the last flow_end: this step's start flow), dv (the free increment, with the
  /// known efforts' term) and flow_free = flow_now + sum_n w_an dv_n, and keeps ext for apply's quiet
  /// test and the audit. Cost per mode on the fused kernels: the increment (two multiply-adds and a
  /// multiply) and P multiply-adds for the flow sums, plus P + 1 with a known effort. On a bank that
  /// is not initialized() it touches no memory.
  void free_pass(const double* ext) noexcept BDSM_NONBLOCKING {
    // A free pass a StringLayout precomputed for this bank is void: this one computes its own. (And the flows
    // a quiet key left behind are formed first: Cluster::quiet_leave_behind.)
    touch();
    if (flows_behind_) [[unlikely]]
      recompute_flows();
    const auto P = static_cast<std::size_t>(p_);
    bool has_ext = false;
    // 1. The start-of-step flow is the last step's end flow, exactly. Keep the known efforts, and
    //    note whether any is nonzero (it selects the kernel, and it wakes a sleeping bank).
    for (std::size_t a = 0; a < P; ++a) {
      flow_now_[a] = flow_end_[a];
      const double x = ext != nullptr ? ext[a] : 0.0;
      ext_[a] = x;
      has_ext = has_ext || x != 0.0;
    }
    // 2. Asleep with no known effort: the step of a bank at rest, whose free flows are zero, so no
    //    mode work. With one: wake, and run the step from the zero state.
    if (asleep_) {
      if (!has_ext) {
        for (std::size_t a = 0; a < P; ++a) flow_free_[a] = 0.0;
        return;
      }
      wake();  // state, dv and flows are zero: the step runs from rest
    }
    // 3. The free increment and its flow sums: the fused kernels for one to four ports, the port
    //    count and whether an effort is folded in fixed at compile time; the generic passes for more.
    switch (p_) {
      case 1:
        has_ext ? free_loop<1, true>() : free_loop<1, false>();
        break;
      case 2:
        has_ext ? free_loop<2, true>() : free_loop<2, false>();
        break;
      case 3:
        has_ext ? free_loop<3, true>() : free_loop<3, false>();
        break;
      case 4:
        has_ext ? free_loop<4, true>() : free_loop<4, false>();
        break;
      default:
        free_generic(has_ext);
        break;
    }
    // 4. The one-port elements, after the dense modes, onto their ports' flow_free.
    if (ne_ > 0) free_elements(has_ext);
  }

  /// Phase 4: apply the solved efforts (nullable, one per port) and advance the state.
  /// A sleeping bank wakes on any nonzero effort and integrates it from rest (its free
  /// pass then had no external effort, so its flow_free of zero was exact).
  ///
  /// e are the efforts the junction solve found [N at a point port]. Advances every mode,
  /// v+ = v + dv + y0 sum_a w_a e_a and q+ = q + h (v + v+), and writes flow_end = sum_n w_an v+_n,
  /// which is flow_free + Y0 e to rounding. Reads this step's dv: call it after free_pass. Audit, a
  /// compile-time choice, also fills last_audit(): with one to four ports through
  /// kernels::apply_modes_audited, the one out-of-line copy StringLayout's audited runs call too
  /// (mode_kernels.hpp); with more, through update_kernel<true> (the generic path). With sleep
  /// enabled, it marks the bank active when a port's net effort exceeds its quiet threshold.
  template <bool Audit = false>
  void apply(const double* e) noexcept BDSM_NONBLOCKING {
    // A free pass a StringLayout precomputed for this bank is void: the state moves now.
    touch();
    const auto P = static_cast<std::size_t>(p_);
    bool has_e = false;
    // 1. Keep the solved efforts, and note whether any is nonzero.
    for (std::size_t a = 0; a < P; ++a) {
      const double x = e != nullptr ? e[a] : 0.0;
      eff_[a] = x;
      has_e = has_e || x != 0.0;
    }
    // 2. Asleep with no effort: nothing moves (an all-zero audit). With one: wake, and integrate it
    //    from the zero state, as an awake bank at rest would.
    if (asleep_) {
      if (!has_e) {
        if constexpr (Audit) audit_ = BankStepAudit{};
        return;
      }
      wake();
    }
    // 3. The state update and the end flows, dispatched as in free_pass.
    [[maybe_unused]] double diss = 0.0;  // read only by the audit
    switch (p_) {
      case 1:
        diss = has_e ? apply_loop<1, true, Audit>() : apply_loop<1, false, Audit>();
        break;
      case 2:
        diss = has_e ? apply_loop<2, true, Audit>() : apply_loop<2, false, Audit>();
        break;
      case 3:
        diss = has_e ? apply_loop<3, true, Audit>() : apply_loop<3, false, Audit>();
        break;
      case 4:
        diss = has_e ? apply_loop<4, true, Audit>() : apply_loop<4, false, Audit>();
        break;
      default:
        diss = apply_generic<Audit>(has_e);
        break;
    }
    // 4. The one-port elements, after the dense modes, onto their ports' flow_end.
    [[maybe_unused]] ElementAudit ea;  // read only by the audit
    if (ne_ > 0) ea = apply_elements<Audit>(has_e);
    // 5. Quiet test, once per step and outside the mode loops: the net effort on each port
    //    against that port's threshold.
    if (sleep_energy_ > 0.0)
      for (std::size_t a = 0; a < P; ++a) active_ = active_ || std::fabs(ext_[a] + eff_[a]) > quiet_[a];
    // 6. The audit: the port rows and the modes' dissipation (step_audit), then the elements' part,
    //    added to the totals and kept apart as element_dissipated.
    if constexpr (Audit) {
      audit_ = step_audit(p_, T_, ext_.data(), eff_.data(), flow_now_.data(), flow_free_.data(),
                          flow_end_.data(), diss);
      audit_.dissipated += ea.dissipated;
      audit_.element_dissipated = ea.dissipated;
      audit_.gross_work += ea.gross;
    }
  }

  /// A step's audit from its port rows (ports entries each) and its dissipation sum diss (in
  /// T sum damping vbar^2 units already, as the apply kernels return it): what apply<true>
  /// records. StringLayout's run kernels use it too.
  ///
  /// step_s is the step T [s]. Per port, in port order, one multiply-add each:
  /// port_work += T (ext + eff) fbar, ext_work += T ext fbar and
  /// gross_work += T (|ext| + |eff|) max(|flow_now|, |flow_free|, |flow_end|), with
  /// fbar = (flow_now + flow_end) / 2. Static, so that StringLayout's runs, which keep a layout
  /// string's rows themselves, book the bits the bank's own apply<true> books.
  [[nodiscard]] static BankStepAudit step_audit(int ports, double step_s, const double* ext,
                                                const double* eff, const double* flow_now,
                                                const double* flow_free, const double* flow_end,
                                                double diss) noexcept BDSM_NONBLOCKING {
    BankStepAudit au;
    au.dissipated = diss;
    for (std::size_t a = 0; a < static_cast<std::size_t>(ports); ++a) {
      // The step mean: the flow that is power-conjugate to the step's effort (ADR-0001 1).
      const double fbar = 0.5 * (flow_now[a] + flow_end[a]);
      au.port_work = fmadd(step_s * (ext[a] + eff[a]), fbar, au.port_work);
      au.ext_work = fmadd(step_s * ext[a], fbar, au.ext_work);
      const double fmax =
          std::fmax(std::fabs(flow_now[a]), std::fmax(std::fabs(flow_free[a]), std::fabs(flow_end[a])));
      au.gross_work = fmadd(step_s * (std::fabs(ext[a]) + std::fabs(eff[a])), fmax, au.gross_work);
    }
    return au;
  }

  // -- The range form: one step in units, for a string bank that participants share -------------------------
  // The overview's "The range form" says what the units are for, the order a step takes them in and why
  // their results are free_pass's and apply's bits. Each is one unit of one pass; the caller runs a pass's
  // mode-range units, then (after a completion count) its port-range units. P is ports(), one to four.

  /// The free pass's per-mode work over the modes [m0, m1), a mode-range unit: each mode's free
  /// increment, with the known efforts' term when one is nonzero, stored to dv, as free_pass's kernel
  /// stores it (kernels::free_mode_range on this bank's columns, the scalar tail in the last range). ext
  /// (nullable: none) is the caller's row of known efforts, read at the ports [0, nx) only; the others'
  /// efforts are zero (a string passes nx = its interior ports: its beta effort is zero). Every unit of
  /// the pass decides the variant alike, from those values, which no unit of the pass writes. The first
  /// unit, the one whose range holds mode 0 (m0 = 0 < m1), voids a free pass that a StringLayout
  /// precomputed, as free_pass does (touch). m0 <= m1; a range that is not empty starts at a multiple
  /// of kernels::lanes_for<P>() and ends on one or at modes(), unchecked; an empty range does nothing,
  /// wherever it lies. Per sample, phase 2; real-time safe.
  /// Test: test_string_ranges.cpp.
  template <int P>
  void free_modes_range(int m0, int m1, const double* ext, int nx) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxBlockPorts, "the fused kernels take one to four ports");
    // 1. The marks' one writer in this pass, the unit holding mode 0 (an empty range [0, 0) is not
    //    it: the touch is the pass's, once); no unit of a per-bank pass reads them.
    if (m0 == 0 && m1 > 0) touch();
    // 2. The known efforts as free_pass keeps them, rounded to T, and the variant from the doubles.
    T e[P];
    const bool has_ext = range_known_efforts<P>(ext, nx, e);
    // 3. The increments of the unit's modes, with the columns' addressing.
    with_addressing([&](auto addr) noexcept {
      const T* wp[P];
      for (int a = 0; a < P; ++a) wp[a] = w_[static_cast<std::size_t>(a)].data();
      const auto i0 = static_cast<std::size_t>(m0);
      const auto i1 = static_cast<std::size_t>(m1);
      if (has_ext)
        kernels::free_mode_range<T, P, true>(i0, i1, dv_.data(), q_.data(), v_.data(), ndk_.data(),
                                             ncq_.data(), y0_.data(), wp, e, half_T_, addr);
      else
        kernels::free_mode_range<T, P, false>(i0, i1, dv_.data(), q_.data(), v_.data(), ndk_.data(),
                                              ncq_.data(), y0_.data(), wp, e, half_T_, addr);
    });
  }

  /// The free pass's flow sums of the ports [a0, a1), a port-range unit: each port's sum over every mode
  /// of the dv that the mode-range units stored (kernels::free_port_range), then its rows as free_pass
  /// writes them: flow_now = the last flow_end, exactly; its known effort kept (a -0 kept); flow_free =
  /// flow_now + the sum, in double. ext and nx as in free_modes_range; a port from nx on takes a zero
  /// effort, and the unit that holds it writes +0 to its slot of ext, as a Cluster zeroes a string's beta
  /// slot before free_pass (Cluster::free_phase), while no unit reads that slot. Writes nothing of
  /// another port's. 0 <= a0 <= a1 <= P, unchecked (an empty range does nothing). Per sample, phase 2,
  /// after the free pass's mode-range units; real-time safe.
  template <int P>
  void free_ports_range(int a0, int a1, double* ext, int nx) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxBlockPorts, "the fused kernels take one to four ports");
    // 1. The unit's sums, each port's over every mode as free_pass's kernel forms it.
    double out[P] = {};
    with_addressing([&](auto addr) noexcept {
      const T* wp[P];
      for (int a = 0; a < P; ++a) wp[a] = w_[static_cast<std::size_t>(a)].data();
      kernels::free_port_range<T, P>(static_cast<std::size_t>(n_), a0, a1, dv_.data(), wp, out, addr);
    });
    // 2. The unit's rows, in free_pass's expressions. Unsigned indices: with nx = 0 (a one-port string)
    //    the read of ext is then dead code, where with int indices GCC's -Warray-bounds sees that it
    //    could only read below the row (it cannot know a0 >= 0).
    const auto known = static_cast<std::size_t>(nx);
    for (auto k = static_cast<std::size_t>(a0); k < static_cast<std::size_t>(a1); ++k) {
      const double x = (ext != nullptr && k < known) ? ext[k] : 0.0;
      flow_now_[k] = flow_end_[k];
      ext_[k] = x;
      flow_free_[k] = flow_now_[k] + out[k];
      if (ext != nullptr && k >= known) ext[k] = 0.0;
    }
  }

  /// The apply's first step alone: keep the solved efforts e (nullable: all zero; one per port) for the
  /// apply's units, which read them (apply_modes_range and apply_ports_range; on the generic path
  /// apply_modes_generic and apply_ports_generic), as apply(e) keeps them. One call per step, before the
  /// apply's units (a string's: CBString::keep_efforts, by the unit that folds its reaction; a board's
  /// driver calls apply_ranges_begin instead). Per sample, phase 4; real-time safe.
  void keep_efforts(const double* e) noexcept BDSM_NONBLOCKING {
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) eff_[a] = e != nullptr ? e[a] : 0.0;
  }

  /// The apply's per-mode work over the modes [m0, m1), a mode-range unit: with the kept efforts (the
  /// solved efforts' term when one is nonzero, the variant decided alike by every unit) it advances q
  /// and v of the unit's modes from this step's dv, as apply's kernel does (kernels::apply_mode_range).
  /// The first unit, the one whose range holds mode 0 (m0 = 0 < m1), touch()es, as apply does (an
  /// empty range does nothing). Audited, the apply runs whole in the first unit, today's call:
  /// apply<true> on the kept efforts (the modes, flow_end and the audit), since the dissipation is one
  /// chain over the modes in mode order; the other units do nothing. Bounds as in free_modes_range.
  /// Per sample, phase 4, after keep_efforts; real-time safe.
  template <int P, bool Audit = false>
  void apply_modes_range(int m0, int m1) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxBlockPorts, "the fused kernels take one to four ports");
    if constexpr (Audit) {
      // apply<true> keeps the kept efforts again (the same values) and runs today's audited apply, in
      // the unit holding mode 0 alone (an empty range [0, 0) would run it a second time).
      if (m0 == 0 && m1 > 0) apply<true>(eff_.data());
    } else {
      // 1. The marks' one writer in this pass, the unit holding mode 0.
      if (m0 == 0 && m1 > 0) touch();
      // 2. The kept efforts, rounded to T, and the variant from the doubles, as apply decides it.
      T e[P];
      bool has_e = false;
      for (int a = 0; a < P; ++a) {
        const double x = eff_[static_cast<std::size_t>(a)];
        e[a] = static_cast<T>(x);
        has_e = has_e || x != 0.0;
      }
      // 3. The update of the unit's modes, with the columns' addressing.
      with_addressing([&](auto addr) noexcept {
        const T* wp[P];
        for (int a = 0; a < P; ++a) wp[a] = w_[static_cast<std::size_t>(a)].data();
        const auto i0 = static_cast<std::size_t>(m0);
        const auto i1 = static_cast<std::size_t>(m1);
        if (has_e)
          kernels::apply_mode_range<T, P, true>(i0, i1, q_.data(), v_.data(), dv_.data(), y0_.data(), wp, e,
                                                half_T_, addr);
        else
          kernels::apply_mode_range<T, P, false>(i0, i1, q_.data(), v_.data(), dv_.data(), y0_.data(), wp, e,
                                                 half_T_, addr);
      });
    }
  }

  /// The apply's end flows of the ports [a0, a1), a port-range unit: each port's sum of the v+ that the
  /// mode-range units stored, over every mode (kernels::apply_port_range), into flow_end, as apply
  /// writes it. Audited it does nothing: the first mode-range unit ran the whole apply. Writes nothing
  /// of another port's; 0 <= a0 <= a1 <= P, unchecked (an empty range does nothing). Per sample, phase
  /// 4, after the apply's mode-range units; real-time safe.
  template <int P, bool Audit = false>
  void apply_ports_range(int a0, int a1) noexcept BDSM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxBlockPorts, "the fused kernels take one to four ports");
    if constexpr (!Audit) {
      double out[P] = {};
      with_addressing([&](auto addr) noexcept {
        const T* wp[P];
        for (int a = 0; a < P; ++a) wp[a] = w_[static_cast<std::size_t>(a)].data();
        kernels::apply_port_range<T, P>(static_cast<std::size_t>(n_), a0, a1, v_.data(), wp, out, addr);
      });
      for (int a = a0; a < a1; ++a) flow_end_[static_cast<std::size_t>(a)] = out[a];
    }
  }

  // -- The generic range form: a step on the generic path in units (ADR-0003 4.3's L0) ----------------------
  // The overview's "The generic range form" says what the units are for and why their results are
  // free_pass's and apply<false>'s bits. Each is one unit of one pass of a bank on the generic path (more
  // than four ports: a board, its one-port elements included, or a string); the caller runs a pass's
  // mode-range units, then, after a completion count, its port-range units. Job-only code: the serial step
  // keeps free_pass and apply (the P3 plan's question 3), so each unit copies the generic path's statements
  // over its range, with the same kernels.

  /// The free pass's per-mode work over the modes [m0, m1), a mode-range unit: each mode's free increment
  /// (increment_kernel) and the known efforts' term in blocks of up to four ports with a nonzero effort
  /// (free_generic's add_efforts_blocked), stored to dv. ext (nullable: none) is the caller's row of known
  /// efforts, one per port, which no unit of the pass writes: the values free_pass keeps as ext_, so every
  /// unit gathers the same blocks. The unit holding mode 0 (m0 = 0 < m1) voids a precomputed free pass, as
  /// free_pass does (touch). 0 <= m0 <= m1 <= modes(), unchecked; an empty range does nothing. Requires
  /// the generic path, contiguous columns and the bank awake for good, its sleep locked or disabled (the
  /// overview). Per sample, phase 2; real-time safe. Test: test_board_ranges.cpp.
  void free_modes_generic(int m0, int m1, const double* ext) noexcept BDSM_NONBLOCKING {
    // 1. The marks' one writer in this pass: the unit holding mode 0.
    if (m0 == 0 && m1 > 0) touch();
    if (m1 <= m0) return;
    // 2. The increments of the unit's modes, then the efforts' term (none gathered if every effort is
    //    zero: free_generic's has_ext adds nothing more).
    const auto i0 = static_cast<std::size_t>(m0);
    const auto n = static_cast<std::size_t>(m1 - m0);
    increment_kernel(n, dv_.data() + i0, q_.data() + i0, v_.data() + i0, ndk_.data() + i0, ncq_.data() + i0,
                     half_T_);
    if (ext != nullptr) add_efforts_range(ext, i0, n);
  }

  /// The free pass's port work for the ports [a0, a1), a port-range unit: each port's rows as free_pass
  /// writes them (flow_now = the last flow_end, exactly; its known effort kept in ext_, a -0 kept), its
  /// sum over every mode of the dv the mode-range units stored (dot_block's lanes, as multi_dot sums it:
  /// a port's sum does not depend on its block), flow_free = the sum, then += flow_now (free_generic's
  /// order); then the one-port elements on these ports in element order, as free_elements runs each: its
  /// increment, its port's known effort when any port's is nonzero (whether one is, from the caller's
  /// whole row, decided alike by every unit: an element's fmadd with a zero effort would turn an increment
  /// of -0 into +0), and its scatter onto its port's flow_free. Writes nothing of another port's or of
  /// another port's elements. ext as in free_modes_generic; 0 <= a0 <= a1 <= ports(), unchecked (an empty
  /// range does nothing). Per sample, phase 2, after the pass's mode-range units; real-time safe.
  void free_ports_generic(int a0, int a1, const double* ext) noexcept BDSM_NONBLOCKING {
    if (a1 <= a0) return;
    // 1. Whether any known effort is nonzero, over every port, as free_pass decides it.
    bool has_ext = false;
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      const double x = ext != nullptr ? ext[a] : 0.0;
      has_ext = has_ext || x != 0.0;
    }
    // 2. The unit's rows: the start flow is the last end flow, exactly; the known effort kept.
    const auto b0 = static_cast<std::size_t>(a0);
    const auto b1 = static_cast<std::size_t>(a1);
    for (std::size_t a = b0; a < b1; ++a) {
      flow_now_[a] = flow_end_[a];
      ext_[a] = ext != nullptr ? ext[a] : 0.0;
    }
    // 3. Each port's sum over every mode, then the start flow added, in free_generic's order.
    dot_ports(dv_.data(), a0, a1, flow_free_.data());
    for (std::size_t a = b0; a < b1; ++a) flow_free_[a] += flow_now_[a];
    // 4. The elements on these ports, in element order: increment, known effort, scatter.
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto g = static_cast<std::size_t>(eport_[k]);
      if (g < b0 || g >= b1) continue;
      edv_[k] = fmadd(encq_[k], fmadd(half_T_, ev_[k], eq_[k]), endk_[k] * ev_[k]);
      if (has_ext) edv_[k] = fmadd(ey0_[k], static_cast<T>(ext_[g]), edv_[k]);
      flow_free_[g] += static_cast<double>(edv_[k]);
    }
  }

  /// The apply's work that no unit can share, before its units: keep the solved efforts e (nullable: all
  /// zero; one per port) for them, as apply(e) keeps them, and the quiet test, which apply makes after
  /// its modes from the kept efforts alone (a sleep the units require disabled makes it nothing). One
  /// call per step, on the driver, before the mode-range units of a board's apply (a string's take
  /// keep_efforts). Per sample, phase 4; real-time safe.
  void apply_ranges_begin(const double* e) noexcept BDSM_NONBLOCKING {
    const auto P = static_cast<std::size_t>(p_);
    for (std::size_t a = 0; a < P; ++a) eff_[a] = e != nullptr ? e[a] : 0.0;
    if (sleep_energy_ > 0.0)
      for (std::size_t a = 0; a < P; ++a) active_ = active_ || std::fabs(ext_[a] + eff_[a]) > quiet_[a];
  }

  /// The apply's per-mode work over the modes [m0, m1), a mode-range unit: the kept efforts' term into
  /// dv in blocks (apply_generic's add_efforts_blocked; none gathered when every effort is zero), then the
  /// state update (update_kernel without the audit). The unit holding mode 0 touch()es, as apply does.
  /// Plain steps only: the audited apply runs whole (apply<true>), since its dissipation is one chain in
  /// mode order. Bounds and requirements as free_modes_generic's. Per sample, phase 4, after
  /// apply_ranges_begin or keep_efforts; real-time safe.
  void apply_modes_generic(int m0, int m1) noexcept BDSM_NONBLOCKING {
    if (m0 == 0 && m1 > 0) touch();
    if (m1 <= m0) return;
    const auto i0 = static_cast<std::size_t>(m0);
    const auto n = static_cast<std::size_t>(m1 - m0);
    add_efforts_range(eff_.data(), i0, n);
    (void)update_kernel<false>(n, q_.data() + i0, v_.data() + i0, dv_.data() + i0, diss_.data() + i0,
                               half_T_);
  }

  /// The apply's port work for the ports [a0, a1), a port-range unit: each port's end flow, the sum over
  /// every mode of the v+ the mode-range units stored (as multi_dot sums it), then the one-port elements on
  /// these ports in element order, as apply_elements runs each: its port's solved effort when any is
  /// nonzero (decided alike by every unit, from the kept efforts), its update, its drive u = sqrt(c) vbar,
  /// and its end velocity onto its port's flow_end. Plain steps only (apply_modes_generic). Bounds as
  /// free_ports_generic's. Per sample, phase 4, after the apply's mode-range units; real-time safe.
  void apply_ports_generic(int a0, int a1) noexcept BDSM_NONBLOCKING {
    if (a1 <= a0) return;
    bool has_e = false;
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) has_e = has_e || eff_[a] != 0.0;
    dot_ports(v_.data(), a0, a1, flow_end_.data());
    const auto b0 = static_cast<std::size_t>(a0);
    const auto b1 = static_cast<std::size_t>(a1);
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto g = static_cast<std::size_t>(eport_[k]);
      if (g < b0 || g >= b1) continue;
      if (has_e) edv_[k] = fmadd(ey0_[k], static_cast<T>(eff_[g]), edv_[k]);
      const T v0 = ev_[k];
      const T v1 = v0 + edv_[k];
      eq_[k] = fmadd(half_T_, v0 + v1, eq_[k]);
      ev_[k] = v1;
      eu_[k] = egain_[k] * (0.5 * (static_cast<double>(v0) + static_cast<double>(v1)));
      flow_end_[g] += static_cast<double>(ev_[k]);
    }
  }

  // -- Control rate: the sleep decision ---------------------------------------------------------------------

  /// Control-rate housekeeping, after the apply of every kControlPeriod-th step: the sleep
  /// decision. A tick is quiet if the energy is below the sleep energy now and no port
  /// effort exceeded its quiet threshold since the previous tick. The bank sleeps on the
  /// quiet tick that follows hold_ticks consecutive quiet ticks, so the energy has been
  /// observed below the threshold over at least hold_ticks control periods (>= hold_s)
  /// and the efforts over one period more. Returns the energy discarded (the bank's whole
  /// energy, also left in last_audit().discarded) if the bank went to sleep, else 0.
  ///
  /// The caller books the discard as dissipation (Cluster::step adds it to its audit). Cost: one
  /// energy() while sleep is enabled and the bank awake and unlocked, O(N + elements).
  double control_tick() noexcept BDSM_NONBLOCKING {
    // 1. Take the activity mark of the period that ends here; the next period starts clean.
    const bool was_active = active_;
    active_ = false;
    // 2. Nothing to decide while asleep, locked, or with sleep disabled.
    if (asleep_ || sleep_locked_ || !(sleep_energy_ > 0.0)) return 0.0;
    // 3. A loud tick restarts the count: an effort above its threshold since the last tick, or the
    //    energy at or above E_sleep (written !(e < E), so a NaN energy is loud too).
    const double e = energy();
    if (was_active || !(e < sleep_energy_)) {
      quiet_ticks_ = 0;
      return 0.0;
    }
    // 4. Count the quiet tick; sleep on the one that follows hold_ticks of them.
    if (++quiet_ticks_ <= hold_ticks_) return 0.0;
    // 5. Sleep: the state is zeroed, and all of the energy it held is the discard.
    go_to_sleep();
    audit_.discarded = e;
    return e;
  }

  // =========================================================================================================
  // Audits and reporting: queries (any time; indices not checked)
  // =========================================================================================================

  /// N, the mode count (0 while uninitialized).
  [[nodiscard]] int modes() const noexcept { return n_; }
  /// P, the port count (0 while uninitialized).
  [[nodiscard]] int ports() const noexcept { return p_; }
  /// The sample rate fs [Hz] the bank steps at (init sets it).
  [[nodiscard]] double fs() const noexcept { return fs_; }
  /// The step T = 1/fs [s].
  [[nodiscard]] double step() const noexcept { return T_; }
  /// prepare() has run since the last change of coefficients or weights.
  [[nodiscard]] bool prepared() const noexcept { return prepared_; }
  /// How often the coefficients or weights have changed (set_mode, set_weight, set_element, init; modulo
  /// 2^32, never reset): what was derived from them holds while this stands still, whoever has called
  /// prepare().
  [[nodiscard]] std::uint32_t coefficient_edits() const noexcept { return coeffs_; }
  /// The bank sleeps: its state is zero and it does no mode work until an effort wakes it.
  [[nodiscard]] bool asleep() const noexcept { return asleep_; }

  /// Port p's start-of-step flow f [m/s at a point port]: the last step's flow_end, which free_pass
  /// copies, or the state's after a setter (recompute_flows).
  [[nodiscard]] double flow_now(int p) const noexcept BDSM_NONBLOCKING {
    return flows_behind_ ? modal_flow(p) : flow_now_[static_cast<std::size_t>(p)];
  }
  /// Port p's end-of-step flow if no solved effort acts: this step's free pass, known efforts in.
  [[nodiscard]] double flow_free(int p) const noexcept { return flow_free_[static_cast<std::size_t>(p)]; }
  /// Port p's end-of-step flow f+ (the last apply).
  [[nodiscard]] double flow_end(int p) const noexcept BDSM_NONBLOCKING {
    return flows_behind_ ? modal_flow(p) : flow_end_[static_cast<std::size_t>(p)];
  }
  /// Port p's known external effort this step (free_pass's ext).
  [[nodiscard]] double external_effort(int p) const noexcept { return ext_[static_cast<std::size_t>(p)]; }
  /// Port p's solved effort of the last apply (apply's e, or keep_efforts').
  [[nodiscard]] double solved_effort(int p) const noexcept { return eff_[static_cast<std::size_t>(p)]; }
  /// Y0(p, q) [m/(N s) between point ports]: port p's end-of-step flow per unit solved effort at
  /// port q, the port contract's admittance. Symmetric, positive semidefinite; prepare() sets it.
  [[nodiscard]] double Y0(int p, int q) const noexcept {
    return Y0_[static_cast<std::size_t>(p) * static_cast<std::size_t>(p_) + static_cast<std::size_t>(q)];
  }
  /// Row p of Y0 (ports() entries): Y0_row(p)[q] == Y0(p, q).
  [[nodiscard]] const double* Y0_row(int p) const noexcept {
    return Y0_.data() + static_cast<std::size_t>(p) * static_cast<std::size_t>(p_);
  }
  /// w_pn, mode n's weight at port p, as stored (rounded to T).
  [[nodiscard]] double weight(int p, int n) const noexcept {
    return static_cast<double>(w_[static_cast<std::size_t>(p)][static_cast<std::size_t>(n)]);
  }
  /// Mode n's y0 [m/(N s)], as stored.
  [[nodiscard]] double y0(int n) const noexcept {
    return static_cast<double>(y0_[static_cast<std::size_t>(n)]);
  }
  /// Mode n's free increment dv [m/s] as the last free pass stored it (apply reads it), widened from T.
  [[nodiscard]] double free_increment(int n) const noexcept {
    return static_cast<double>(dv_[static_cast<std::size_t>(n)]);
  }
  /// Mode n's c_q and delta as set (ModeCoeffs, rounded to T): the stored negations, negated.
  /// A mode never set (its columns -0) reads +0, as set_mode with zeros gives.
  [[nodiscard]] double c_q(int n) const noexcept {
    return -static_cast<double>(ncq_[static_cast<std::size_t>(n)]);
  }
  /// Mode n's delta as set (see c_q).
  [[nodiscard]] double delta(int n) const noexcept {
    return -static_cast<double>(ndk_[static_cast<std::size_t>(n)]);
  }
  /// Mode n's modal mass m [kg], as stored (1 for a mode never set; a quasistatic mode's is its design's
  /// k / Omega^2, not the mass of its shape: mode_design.hpp's ModeRole).
  [[nodiscard]] double mass(int n) const noexcept {
    return static_cast<double>(mass_[static_cast<std::size_t>(n)]);
  }
  /// Mapped stiffness m Omega^2 of mode n [N/m] (ModeCoeffs::stiffness, as stored; the physical one, k, for a
  /// quasistatic mode).
  [[nodiscard]] double stiffness(int n) const noexcept {
    return static_cast<double>(stiff_[static_cast<std::size_t>(n)]);
  }
  // Whole port rows (ports() entries each): flow_now, flow_free, flow_end and the external
  // efforts of the current step.
  /// Every port's flow_now, as of the last step. Ask again after each step: a span kept over one may hold an
  /// earlier step's flows (a sub-stepped key's quiet step stores none: cluster_quiet.hpp).
  [[nodiscard]] std::span<const double> flow_now_row() const noexcept BDSM_NONBLOCKING {
    if (flows_behind_) [[unlikely]]
      store_flows();
    return flow_now_;
  }
  /// Every port's flow_free.
  [[nodiscard]] std::span<const double> flow_free_row() const noexcept { return flow_free_; }
  /// Every port's flow_end, as of the last step (flow_now_row says how long the span is good).
  [[nodiscard]] std::span<const double> flow_end_row() const noexcept BDSM_NONBLOCKING {
    if (flows_behind_) [[unlikely]]
      store_flows();
    return flow_end_;
  }
  /// Every port's known external effort.
  [[nodiscard]] std::span<const double> external_effort_row() const noexcept { return ext_; }
  /// The last audited step's record (apply<true>; control_tick adds a sleep discard after it).
  [[nodiscard]] const BankStepAudit& last_audit() const noexcept { return audit_; }

  /// Stored energy sum m/2 (v^2 + Omega^2 q^2), accumulated in double; the one-port elements'
  /// (element_energy) included, after the modes.
  ///
  /// In joules, with the stored mass and mapped stiffness (stiff = m Omega^2: the discrete system's
  /// conserved quantity, ADR-0001 2.3). O(N + elements); the strided form on a layout string's bank
  /// is out of line.
  [[nodiscard]] double energy() const noexcept BDSM_NONBLOCKING {
    if (!contiguous_) [[unlikely]]
      return energy_any();
    return energy_modes(ContiguousModes{});
  }

  // =========================================================================================================
  // One-port elements: queries and state (ADR-0002 5.3, 5.5)
  // =========================================================================================================

  /// Elements in use: init(Arena&)'s `elements` (0 on caller storage).
  [[nodiscard]] int elements() const noexcept { return ne_; }
  /// The port element i sits on (0 until set_element).
  [[nodiscard]] int element_port(int i) const noexcept { return eport_[static_cast<std::size_t>(i)]; }
  /// Element i's coordinate q_E [m] (it adds to its port's displacement).
  [[nodiscard]] double element_position(int i) const noexcept {
    return static_cast<double>(eq_[static_cast<std::size_t>(i)]);
  }
  /// Element i's velocity v_E [m/s] (it adds to its port's flows).
  [[nodiscard]] double element_velocity(int i) const noexcept {
    return static_cast<double>(ev_[static_cast<std::size_t>(i)]);
  }
  /// Element i's y0 [m/(N s)] (it adds to Y0 on its port's diagonal).
  [[nodiscard]] double element_y0(int i) const noexcept {
    return static_cast<double>(ey0_[static_cast<std::size_t>(i)]);
  }
  /// Element i's mass [kg] (1 until set_element).
  [[nodiscard]] double element_mass(int i) const noexcept {
    return static_cast<double>(emass_[static_cast<std::size_t>(i)]);
  }
  /// Element i's stiffness [N/m] (ModeCoeffs::stiffness, as stored).
  [[nodiscard]] double element_stiffness(int i) const noexcept {
    return static_cast<double>(estiff_[static_cast<std::size_t>(i)]);
  }
  /// sqrt(c) of element i's realized damping c [sqrt(kg/s)]: its drive per unit step-mean
  /// velocity.
  [[nodiscard]] double element_drive_gain(int i) const noexcept {
    return egain_[static_cast<std::size_t>(i)];
  }
  /// Stored energy of element i, (m v^2 + k q^2) / 2 [J]: the term energy() adds for it, in double.
  [[nodiscard]] double element_energy(int i) const noexcept {
    const auto k = static_cast<std::size_t>(i);
    const auto vk = static_cast<double>(ev_[k]);
    const auto qk = static_cast<double>(eq_[k]);
    return 0.5 * fmadd(static_cast<double>(emass_[k]) * vk, vk, static_cast<double>(estiff_[k]) * qk * qk);
  }
  /// Element i's drive of the last apply, u = sqrt(c) vbar [sqrt(W)] with vbar = (v + v+) / 2
  /// in double: T u^2 is the energy it absorbed in that step (0 while the bank sleeps).
  [[nodiscard]] double element_drive(int i) const noexcept { return eu_[static_cast<std::size_t>(i)]; }
  /// Every element's drive of the last apply (elements() entries): the bridge pushes it, each
  /// sample, into the drive of the high band's tail, its FDN (bridge.hpp, drive_fdn; fdn_drive.hpp).
  [[nodiscard]] std::span<const double> element_drive_row() const noexcept { return eu_; }
  /// Set one element's state and the cached port flows; wakes a sleeping bank (as set_state).
  /// Rounded to T; counts an edit. Real-time safe, O(N P + elements) for the flows.
  void set_element_state(int i, double q, double v) noexcept BDSM_NONBLOCKING {
    eq_[static_cast<std::size_t>(i)] = static_cast<T>(q);
    ev_[static_cast<std::size_t>(i)] = static_cast<T>(v);
    asleep_ = false;
    edit();
    recompute_flows();
  }

  /// The same for every element at once, element i at place q(i) with speed v(i) (set_states()).
  template <class Q, class V>
  void set_element_states(Q&& q, V&& v) noexcept BDSM_NONBLOCKING {
    for (int i = 0; i < ne_; ++i) {
      eq_[static_cast<std::size_t>(i)] = static_cast<T>(q(i));
      ev_[static_cast<std::size_t>(i)] = static_cast<T>(v(i));
    }
    asleep_ = false;
    edit();
    recompute_flows();
  }

  // =========================================================================================================
  // Mode state: per-mode reads and writes, loops over the modes
  // =========================================================================================================

  /// Mode n's coordinate q [m], through the column's addressing.
  [[nodiscard]] double position(int n) const noexcept {
    return static_cast<double>(q_[static_cast<std::size_t>(n)]);
  }
  /// Mode n's velocity v [m/s], through the column's addressing.
  [[nodiscard]] double velocity(int n) const noexcept {
    return static_cast<double>(v_[static_cast<std::size_t>(n)]);
  }
  /// position(n) and velocity(n) read with the access a with_modes loop was given.
  template <class M>
  [[nodiscard]] double position(int n, M m) const noexcept BDSM_NONBLOCKING {
    return static_cast<double>(m(q_, static_cast<std::size_t>(n)));
  }
  /// velocity(n) with the access m (see position(n, m)).
  template <class M>
  [[nodiscard]] double velocity(int n, M m) const noexcept BDSM_NONBLOCKING {
    return static_cast<double>(m(v_, static_cast<std::size_t>(n)));
  }

  /// f(ContiguousModes{}) when every mode column is contiguous (an arena bank), else
  /// f(AnyModes{}) (a StringLayout string's, in blocks: mode_column.hpp): a loop over the modes
  /// written once with the access it is given compiles to plain array indexing on a contiguous
  /// bank, as it did before the columns could be strided, and stays right on a strided one. Both
  /// calls are inlined (flatten): a loop left in its lambda out of line, or a lambda handed to an
  /// out-of-line strided form, makes the captured locals live in memory, which the column stores
  /// may alias (measured: +5-17% on the idle sub-stepped key's and the board's loops).
  ///
  /// On a layout string's bank, every per-mode read outside the mode kernels, but for the
  /// chunk-wise sums with_mode_runs lists, goes mode by mode through the addressing: among them
  /// energy() and port_displacement() here (AnyModes), CBString::prepare()'s coupled mass (through
  /// mass(n) and weight(b, n)), and the sub-stepped groups' other sums in cluster_substep.hpp
  /// (through this function).
  template <class F>
  [[gnu::flatten]] BDSM_ALWAYS_INLINE decltype(auto) with_modes(F&& f) const noexcept BDSM_NONBLOCKING {
    if (contiguous_) [[likely]]
      return f(ContiguousModes{});
    return f(AnyModes{});
  }

  /// The blocked form of with_modes, over modes [0, N) (N <= modes()): f(m, i0, i1) for each run
  /// of modes [i0, i1), in mode order, whose modes lie at consecutive elements of every column:
  /// [0, N) once with ContiguousModes on a contiguous bank; on a StringLayout string's, in blocks,
  /// each block's modes (block_modes(ports()), the last block's fewer) with RunModes
  /// (mode_column.hpp), which finds a column's run once where AnyModes finds every mode's block. A
  /// loop over [i0, i1) that reads mode n as m(column, n) visits the modes in the order of
  /// with_modes' loop over [0, N), so it makes the same operations on the same values (Level 0,
  /// bit for bit: ADR-0003 2.1); written so, a loop over a bank's modes in blocks no longer
  /// computes each mode's block. Decided on 2026-12-13, to win back a 20% slowdown of moving a
  /// string's strike point on layout strings (the benchmark BM_StrikeMove/0; docs/PROGRESS.md).
  ///
  /// Three kinds of sums over a layout string's modes, outside the mode kernels, read its blocks
  /// chunk-wise, in the contiguous forms' order: prepare()'s Y0, run by run (through this
  /// function); recompute_flows' dots, lane vector by lane vector (column_dot, mode_column.hpp);
  /// and the passes of the sub-stepped keys' idle commit (substep_idle.hpp).
  template <class F>
  [[gnu::flatten]] BDSM_ALWAYS_INLINE void with_mode_runs(std::size_t N,
                                                          F&& f) const noexcept BDSM_NONBLOCKING {
    if (contiguous_) [[likely]] {
      f(ContiguousModes{}, std::size_t{0}, N);
      return;
    }
    // A layout string's blocks hold block_modes(ports) modes, 8 or 4, which q's chunk tells; each
    // size has its own instantiation, so that a whole block's run length is a compile-time constant.
    if (q_.chunk() == block_modes(1))
      block_runs<block_modes(1)>(f, N);
    else
      block_runs<block_modes(kMaxBlockPorts)>(f, N);
  }

  /// Displacement at port p, sum_n w_pn q_n plus the q of the one-port elements on p,
  /// accumulated in double (the flow's integral: [m] for a point port).
  /// Cluster::sync_boundaries() reads it from host ports.
  /// The modes' sum is one fmadd per mode in mode order, then the elements' q in element order;
  /// O(N + elements).
  [[nodiscard]] double port_displacement(int p) const noexcept BDSM_NONBLOCKING {
    const ModeColumn<T>& w = w_[static_cast<std::size_t>(p)];
    double x = 0.0;
    with_modes([&](auto m) noexcept BDSM_NONBLOCKING {
      for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i)
        x = fmadd(static_cast<double>(m(w, i)), static_cast<double>(m(q_, i)), x);
    });
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k)
      if (eport_[k] == p) x += static_cast<double>(eq_[k]);
    return x;
  }

  /// Set one mode's state and the cached port flows; wakes a sleeping bank. Real-time
  /// safe (no allocation, O(N P)): StringKey calls it between two steps to throw and to
  /// catch the hammer. On a host, a bank that Craig-Bampton strings are attached to
  /// (Cluster::add_string's host_bank), call Cluster::sync_boundaries() afterwards, or the next
  /// step snaps the strings' boundaries to the new host motion with energy no audit reports. The
  /// bank of a sub-stepped string (Cluster::add_substep_string) needs no call: its group takes
  /// the state at the next host step, relative to the string's held flow (edits_).
  void set_state(int n, double q, double v) noexcept BDSM_NONBLOCKING {
    q_[static_cast<std::size_t>(n)] = static_cast<T>(q);
    v_[static_cast<std::size_t>(n)] = static_cast<T>(v);
    // Awake: a sleeping bank given a state must move. Left asleep, a hammer thrown with set_state
    // never moved ("set_state wakes a sleeping bank, which then moves like an awake one"). The edit
    // tells the readers of the change marks; the cached flows follow the new state.
    asleep_ = false;
    edit();
    recompute_flows();
  }

  /// set_state() for every mode at once, mode n at place q(n) with speed v(n): the port flows are formed once
  /// and not again for each mode. Real-time safe, O(N P).
  template <class Q, class V>
  void set_states(Q&& q, V&& v) noexcept BDSM_NONBLOCKING {
    for (int n = 0; n < n_; ++n) {
      q_[static_cast<std::size_t>(n)] = static_cast<T>(q(n));
      v_[static_cast<std::size_t>(n)] = static_cast<T>(v(n));
    }
    asleep_ = false;
    edit();
    recompute_flows();
  }

  /// Zero every mode and element (and the cached flows and element drives). On a host (a bank
  /// strings are attached to), follow it with Cluster::sync_boundaries() (see set_state). Counts an
  /// edit; a sleeping bank stays asleep. Real-time safe, O(N + P + elements): the flows of nothing are 0,
  /// to the bit what recompute_flows() would add up over all ports, which on a board under the strings of a
  /// piano takes half a millisecond (a piano falls asleep between two samples).
  void clear() noexcept BDSM_NONBLOCKING {
    // dv too: apply reads it when an effort wakes the bank after a free pass that slept, and a bank
    // at rest has no free increment.
    for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i) q_[i] = v_[i] = dv_[i] = T(0);
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      eq_[k] = ev_[k] = edv_[k] = T(0);
      eu_[k] = 0.0;
    }
    edit();
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) flow_end_[a] = flow_now_[a] = 0.0;
    flows_behind_ = false;
  }

  /// Mark a change of a layout string that its modes do not hold: its boundary's state, its constraint
  /// mode or its dashpot's port (CBString's setters call it). It clears kUntouched and keeps kNextFree: the
  /// precomputed free sums are of the modes, which have not changed. Counts no edit; nothing on a bank with
  /// no marks (an arena's). Real-time safe.
  void note_change() noexcept BDSM_NONBLOCKING {
    if (fresh_ != nullptr) *fresh_ = static_cast<std::uint8_t>(*fresh_ & ~unsigned{kUntouched});
  }

 private:
  // =========================================================================================================
  // Internals
  // =========================================================================================================

  // -- Friends ----------------------------------------------------------------------------------------------
  // StringLayout's run kernels write a string bank's audit and wake it, as apply() does, and read
  // its fresh_ pointer to check that a string still sits in the layout.
  template <class U>
  friend class StringLayout;
  // A Cluster's sub-stepped path (ADR-0002 6.6) maps, jumps, snapshots and superposes the state of
  // its groups' banks in place (cluster_substep.hpp), then recomputes their flows; it reads their
  // columns and change counts (edits_, coeffs_) directly as well, and its live set (cluster_live.hpp) a
  // hammer's state and count and a string bank's coefficients.
  template <class U>
  friend class Cluster;

  // -- Fused kernels (mode_kernels.hpp): one pass over the modes for up to four ports -----------------------
  // On contiguous columns (an arena bank) inline; on a StringLayout string's blocks (its own
  // bank: the per-bank path, direct calls) out of line, the kernels with the block stride.

  /// The free pass over the modes for P = 1 to 4 ports; HasE: fold the known efforts ext in.
  /// free_loop_at on contiguous columns, or free_loop_blocked on a layout string's bank.
  template <int P, bool HasE>
  void free_loop() noexcept BDSM_NONBLOCKING {
    if (!contiguous_) [[unlikely]] {
      free_loop_blocked<P, HasE>();
      return;
    }
    free_loop_at<P, HasE>(kernels::Contig{});
  }
  /// free_loop on block columns: the kernels' Blocked addressing with q's chunk stride, which every
  /// block column shares. Out of line, so that free_loop holds the contiguous kernel and a call.
  template <int P, bool HasE>
  BDSM_NOINLINE void free_loop_blocked() noexcept BDSM_NONBLOCKING {
    free_loop_at<P, HasE>(kernels::Blocked<>{q_.chunk_stride()});
  }
  /// The fused free pass with the addressing addr: kernels::free_modes writes dv and the P sums
  /// sum_n w_an dv_n, from which flow_free = flow_now + sum, in double. The known efforts enter
  /// rounded to T.
  template <int P, bool HasE, class A>
  BDSM_ALWAYS_INLINE void free_loop_at(A addr) noexcept BDSM_NONBLOCKING {
    const T* wp[P];
    T e[P];
    double out[P];
    for (int a = 0; a < P; ++a) {
      wp[a] = w_[static_cast<std::size_t>(a)].data();
      e[a] = static_cast<T>(ext_[static_cast<std::size_t>(a)]);
    }
    kernels::free_modes<T, P, HasE>(static_cast<std::size_t>(n_), dv_.data(), q_.data(), v_.data(),
                                    ndk_.data(), ncq_.data(), y0_.data(), wp, e, half_T_, out, addr);
    for (int a = 0; a < P; ++a)
      flow_free_[static_cast<std::size_t>(a)] = flow_now_[static_cast<std::size_t>(a)] + out[a];
  }

  /// The apply pass over the modes for P = 1 to 4 ports; HasE: a solved effort applies; Audit: the
  /// audited kernel. Returns the dissipation sum sum_n diss_n vbar_n^2 [J] (Audit only, else 0).
  template <int P, bool HasE, bool Audit>
  double apply_loop() noexcept BDSM_NONBLOCKING {
    if (!contiguous_) [[unlikely]]
      return apply_loop_blocked<P, HasE, Audit>();
    return apply_loop_at<P, HasE, Audit>(kernels::Contig{});
  }
  /// apply_loop on block columns, out of line (as free_loop_blocked).
  template <int P, bool HasE, bool Audit>
  BDSM_NOINLINE double apply_loop_blocked() noexcept BDSM_NONBLOCKING {
    return apply_loop_at<P, HasE, Audit>(kernels::Blocked<>{q_.chunk_stride()});
  }
  /// The fused apply with the addressing addr: the kernel advances q and v and gives flow_end =
  /// sum_n w_an v+_n; the solved efforts enter rounded to T. Audited, it is the one out-of-line copy,
  /// kernels::apply_modes_audited, that StringLayout's audited runs call too, so that both run the
  /// same machine code and book the same dissipation bits (mode_kernels.hpp).
  template <int P, bool HasE, bool Audit, class A>
  BDSM_ALWAYS_INLINE double apply_loop_at(A addr) noexcept BDSM_NONBLOCKING {
    const T* wp[P];
    T e[P];
    double out[P];
    for (int a = 0; a < P; ++a) {
      wp[a] = w_[static_cast<std::size_t>(a)].data();
      e[a] = static_cast<T>(eff_[static_cast<std::size_t>(a)]);
    }
    const auto n = static_cast<std::size_t>(n_);
    double diss = 0.0;
    if constexpr (Audit)
      diss = kernels::apply_modes_audited<T, P, HasE>(n, q_.data(), v_.data(), dv_.data(), y0_.data(),
                                                      diss_.data(), wp, e, half_T_, out, addr);
    else
      kernels::apply_modes<T, P, HasE, false>(n, q_.data(), v_.data(), dv_.data(), y0_.data(), diss_.data(),
                                              wp, e, half_T_, out, addr);
    for (int a = 0; a < P; ++a) flow_end_[static_cast<std::size_t>(a)] = out[a];
    return diss;
  }

  // -- The range form's helpers (free_modes_range and the other units) --------------------------------------

  /// f(addr) with the kernels' addressing of this bank's columns: Contig on an arena bank; Blocked with
  /// q's chunk stride, which every block column shares, on a layout string's bank. Both inline: a range
  /// unit runs a few times per pass, so its size matters less than free_loop's.
  template <class F>
  BDSM_ALWAYS_INLINE void with_addressing(F&& f) const noexcept BDSM_NONBLOCKING {
    if (contiguous_) [[likely]]
      f(kernels::Contig{});
    else
      f(kernels::Blocked<>{q_.chunk_stride()});
  }

  /// The known efforts a free pass's unit applies: ext[a] for a < nx (ext nullable: none), +0 for the
  /// others, each rounded to T into e; returns whether any is nonzero, as free_pass decides it, on the
  /// doubles (x != 0.0: a -0 counts as zero, and a nonzero double that T rounds to zero as nonzero).
  template <int P>
  static bool range_known_efforts(const double* ext, int nx, T (&e)[P]) noexcept BDSM_NONBLOCKING {
    bool has_ext = false;
    for (int a = 0; a < P; ++a) {
      const double x = (ext != nullptr && a < nx) ? ext[a] : 0.0;
      e[a] = static_cast<T>(x);
      has_ext = has_ext || x != 0.0;
    }
    return has_ext;
  }

  // -- Generic path (more than four ports, e.g. a 16-segment board) -----------------------------------------
  // Contiguous columns only: a bank in blocks has at most kMaxBlockPorts ports (init(Storage)).
  // Vectorized passes: one for the free increment, one per block of four effort ports,
  // one for the state update, one per block of eight flow ports (kernels::dot_block).

  /// The free increment from the negated columns (mode_kernels.hpp, "Signs"), per mode:
  /// dv = fmadd(ncq, fmadd(h, v, q), ndk v), the fused kernels' expression.
  static void increment_kernel(std::size_t N, T* BDSM_RESTRICT dv, const T* BDSM_RESTRICT q,
                               const T* BDSM_RESTRICT v, const T* BDSM_RESTRICT ndk,
                               const T* BDSM_RESTRICT ncq, T h) noexcept BDSM_NONBLOCKING {
    for (std::size_t i = 0; i < N; ++i) dv[i] = fmadd(ncq[i], fmadd(h, v[i], q[i]), ndk[i] * v[i]);
  }

  /// Add one block's effort term to dv, B = 1 to 4 ports (weight columns wp, efforts ep): per mode,
  /// u = sum_b w_b e_b from +0 in block order, then dv = fmadd(y0, u, dv).
  template <int B>
  static void effort_block_kernel(std::size_t N, T* BDSM_RESTRICT dv, const T* BDSM_RESTRICT y0,
                                  const T* const* BDSM_RESTRICT wp,
                                  const T* BDSM_RESTRICT ep) noexcept BDSM_NONBLOCKING {
    const T* BDSM_RESTRICT w[B];
    T e[B];
    for (int b = 0; b < B; ++b) {
      w[b] = wp[b];
      e[b] = ep[b];
    }
    for (std::size_t i = 0; i < N; ++i) {
      T u = T(0);
      for (int b = 0; b < B; ++b) u = fmadd(w[b][i], e[b], u);
      dv[i] = fmadd(y0[i], u, dv[i]);
    }
  }

  /// The state update, per mode: v+ = v + dv, q+ = fmadd(h, v + v+, q). With Audit, returns
  /// sum_n dsp_n vbar_n^2 (dsp: the diss column) in double, one multiply-add per mode in mode order:
  /// the dissipation [J].
  template <bool Audit>
  static double update_kernel(std::size_t N, T* BDSM_RESTRICT q, T* BDSM_RESTRICT v,
                              const T* BDSM_RESTRICT dv, [[maybe_unused]] const T* BDSM_RESTRICT dsp,
                              T h) noexcept BDSM_NONBLOCKING {
    double diss = 0.0;
    for (std::size_t i = 0; i < N; ++i) {
      const T v0 = v[i];
      const T v1 = v0 + dv[i];
      q[i] = fmadd(h, v0 + v1, q[i]);
      v[i] = v1;
      if constexpr (Audit) {
        const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
        diss = fmadd(static_cast<double>(dsp[i]) * vb, vb, diss);
      }
    }
    return diss;
  }

  /// A block of B ports' flow sums (kernels::dot_block: each port's four lanes, the same sums
  /// whatever the block). out[b] = sum_n w_b[n] x[n].
  template <int B>
  static void dot_block_kernel(std::size_t N, const T* const* BDSM_RESTRICT wp, const T* BDSM_RESTRICT x,
                               double* BDSM_RESTRICT out) noexcept BDSM_NONBLOCKING {
    kernels::dot_block<T, B>(N, wp, x, out);
  }

  /// Add the efforts e (one per port; ext or eff) to dv: the ports with a nonzero effort, in port
  /// order, gathered in blocks of up to four (effort_block_kernel). A zero effort is skipped.
  void add_efforts_blocked(const double* e) noexcept BDSM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[4];
    T eb[4];
    int count = 0;
    // Run the block gathered so far, 1 to 4 ports: the switch gives each size its own B.
    auto flush = [&]() noexcept BDSM_NONBLOCKING {
      switch (count) {
        case 1:
          effort_block_kernel<1>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 2:
          effort_block_kernel<2>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 3:
          effort_block_kernel<3>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 4:
          effort_block_kernel<4>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        default:
          break;
      }
      count = 0;
    };
    for (int a = 0; a < p_; ++a) {
      if (e[a] == 0.0) continue;
      wp[count] = w_[static_cast<std::size_t>(a)].data();
      eb[count] = static_cast<T>(e[a]);
      if (++count == 4) flush();
    }
    flush();
  }

  /// The flow sums of every port, in blocks of kernels::kDotBlockPorts (eight) ports and one block
  /// of the rest: out[a] = sum_n w_an x_n, with x the free increments dv or the velocities v+. A
  /// port's sum does not depend on its block, so the blocking changes no bit (test_simd.cpp, "the
  /// board's dot blocks equal the four-port blocks they replaced, bit for bit").
  void multi_dot(const T* BDSM_RESTRICT x, double* out) const noexcept BDSM_NONBLOCKING {
    constexpr int kBlock = kernels::kDotBlockPorts;
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[kBlock];
    int a0 = 0;
    for (; a0 + kBlock <= p_; a0 += kBlock) {
      for (int b = 0; b < kBlock; ++b) wp[b] = w_[static_cast<std::size_t>(a0 + b)].data();
      dot_block_kernel<kBlock>(N, wp, x, out + a0);
    }
    // The rest, 0 to 7 ports: the switch gives each size its own B.
    const int rem = p_ - a0;
    for (int b = 0; b < rem; ++b) wp[b] = w_[static_cast<std::size_t>(a0 + b)].data();
    switch (rem) {
      case 1:
        dot_block_kernel<1>(N, wp, x, out + a0);
        break;
      case 2:
        dot_block_kernel<2>(N, wp, x, out + a0);
        break;
      case 3:
        dot_block_kernel<3>(N, wp, x, out + a0);
        break;
      case 4:
        dot_block_kernel<4>(N, wp, x, out + a0);
        break;
      case 5:
        dot_block_kernel<5>(N, wp, x, out + a0);
        break;
      case 6:
        dot_block_kernel<6>(N, wp, x, out + a0);
        break;
      case 7:
        dot_block_kernel<7>(N, wp, x, out + a0);
        break;
      default:
        break;
    }
  }

  /// add_efforts_blocked over the modes [i0, i0 + n) alone, for the generic range form's mode-range units
  /// (free_modes_generic, apply_modes_generic): the same blocks, gathered from e in port order, each
  /// block's per-mode u = sum_b w_b e_b from +0 and dv = fmadd(y0, u, dv) over the unit's modes. A copy of
  /// add_efforts_blocked's statements with the columns offset by i0 (job-only code: the serial step's
  /// function is unchanged); each mode's result is its own, so the unit's modes get the whole pass's bits.
  void add_efforts_range(const double* e, std::size_t i0, std::size_t n) noexcept BDSM_NONBLOCKING {
    T* dv = dv_.data() + i0;
    const T* y0 = y0_.data() + i0;
    const T* wp[4];
    T eb[4];
    int count = 0;
    // Run the block gathered so far, 1 to 4 ports: the switch gives each size its own B.
    auto flush = [&]() noexcept BDSM_NONBLOCKING {
      switch (count) {
        case 1:
          effort_block_kernel<1>(n, dv, y0, wp, eb);
          break;
        case 2:
          effort_block_kernel<2>(n, dv, y0, wp, eb);
          break;
        case 3:
          effort_block_kernel<3>(n, dv, y0, wp, eb);
          break;
        case 4:
          effort_block_kernel<4>(n, dv, y0, wp, eb);
          break;
        default:
          break;
      }
      count = 0;
    };
    for (int a = 0; a < p_; ++a) {
      if (e[a] == 0.0) continue;
      wp[count] = w_[static_cast<std::size_t>(a)].data() + i0;
      eb[count] = static_cast<T>(e[a]);
      if (++count == 4) flush();
    }
    flush();
  }

  /// multi_dot over the ports [a0, a1) alone, for the generic range form's port-range units: out[a] =
  /// sum_n w_an x_n over every mode, in blocks of kernels::kDotBlockPorts from a0 and one block of the
  /// rest. A port's sum does not depend on its block (kernels::dot_block), so each port gets multi_dot's
  /// bits whatever range holds it.
  void dot_ports(const T* BDSM_RESTRICT x, int a0, int a1, double* out) const noexcept BDSM_NONBLOCKING {
    constexpr int kBlock = kernels::kDotBlockPorts;
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[kBlock];
    int a = a0;
    for (; a + kBlock <= a1; a += kBlock) {
      for (int b = 0; b < kBlock; ++b) wp[b] = w_[static_cast<std::size_t>(a + b)].data();
      dot_block_kernel<kBlock>(N, wp, x, out + a);
    }
    // The rest, 0 to 7 ports: the switch gives each size its own B.
    const int rem = a1 - a;
    for (int b = 0; b < rem; ++b) wp[b] = w_[static_cast<std::size_t>(a + b)].data();
    switch (rem) {
      case 1:
        dot_block_kernel<1>(N, wp, x, out + a);
        break;
      case 2:
        dot_block_kernel<2>(N, wp, x, out + a);
        break;
      case 3:
        dot_block_kernel<3>(N, wp, x, out + a);
        break;
      case 4:
        dot_block_kernel<4>(N, wp, x, out + a);
        break;
      case 5:
        dot_block_kernel<5>(N, wp, x, out + a);
        break;
      case 6:
        dot_block_kernel<6>(N, wp, x, out + a);
        break;
      case 7:
        dot_block_kernel<7>(N, wp, x, out + a);
        break;
      default:
        break;
    }
  }

  /// The free pass on the generic path: the increment, the known efforts' term, then
  /// flow_free = flow_now + sum_n w_an dv_n.
  void free_generic(bool has_ext) noexcept BDSM_NONBLOCKING {
    increment_kernel(static_cast<std::size_t>(n_), dv_.data(), q_.data(), v_.data(), ndk_.data(), ncq_.data(),
                     half_T_);
    if (has_ext) add_efforts_blocked(ext_.data());
    multi_dot(dv_.data(), flow_free_.data());
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) flow_free_[a] += flow_now_[a];
  }

  /// The apply on the generic path: the solved efforts' term added into dv in place, the state
  /// update, then flow_end = sum_n w_an v+_n. Returns the dissipation sum (Audit only, else 0).
  template <bool Audit>
  double apply_generic(bool has_e) noexcept BDSM_NONBLOCKING {
    if (has_e) add_efforts_blocked(eff_.data());
    const double diss = update_kernel<Audit>(static_cast<std::size_t>(n_), q_.data(), v_.data(), dv_.data(),
                                             diss_.data(), half_T_);
    multi_dot(v_.data(), flow_end_.data());
    return diss;
  }

  /// dv += y0 (w_a e_a) per port with a nonzero effort, port by port, unfused. Nothing calls it, and
  /// nothing has since it came in with the first milestones, M0 to M2 (commit 5c1006a): the generic
  /// path folds the efforts in blocks (add_efforts_blocked), the fused kernels in their own pass.
  void add_efforts(const double* e) noexcept BDSM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    T* BDSM_RESTRICT dv = dv_.data();
    const T* BDSM_RESTRICT y0 = y0_.data();
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      if (e[a] == 0.0) continue;
      const T ea = static_cast<T>(e[a]);
      const T* BDSM_RESTRICT w = w_[a].data();
      for (std::size_t i = 0; i < N; ++i) dv[i] += y0[i] * (w[i] * ea);
    }
  }

  // -- One-port elements: the sparse list after the dense modes (ADR-0002 5.7) ------------------------------

  /// The elements' part of a step's audit (apply_elements<true>), in joules, double.
  struct ElementAudit {
    double dissipated = 0.0;  ///< T sum u^2
    double gross = 0.0;       ///< T sum (|ext_g| + |eff_g|) max(|v|, |v_free|, |v+|)
  };

  /// Free increment of every element (the dense modes' increment_kernel with weight 1 on its
  /// port, the known effort on that port folded in as for such a mode, dv = fmadd(y0, ext_g, dv)),
  /// added to its port's flow_free. A pass over the states (vectorizable), then the gather and the
  /// scatter by port, each in element order.
  void free_elements(bool has_ext) noexcept BDSM_NONBLOCKING {
    const auto E = static_cast<std::size_t>(ne_);
    T* BDSM_RESTRICT dv = edv_.data();
    const T* BDSM_RESTRICT q = eq_.data();
    const T* BDSM_RESTRICT v = ev_.data();
    const T* BDSM_RESTRICT ndk = endk_.data();
    const T* BDSM_RESTRICT ncq = encq_.data();
    // 1. The increment from the negated coefficients, the expression of increment_kernel.
    for (std::size_t k = 0; k < E; ++k) dv[k] = fmadd(ncq[k], fmadd(half_T_, v[k], q[k]), ndk[k] * v[k]);
    // 2. The gather: each element's port's known effort, times its y0.
    if (has_ext)
      for (std::size_t k = 0; k < E; ++k)
        dv[k] = fmadd(ey0_[k], static_cast<T>(ext_[static_cast<std::size_t>(eport_[k])]), dv[k]);
    // 3. The scatter: each increment onto its port's free flow, after the modes' sums.
    for (std::size_t k = 0; k < E; ++k)
      flow_free_[static_cast<std::size_t>(eport_[k])] += static_cast<double>(dv[k]);
  }

  /// Apply the port efforts to every element, advance it (update_kernel's form), write its drive
  /// u = sqrt(c) vbar and add its end velocity to its port's flow_end: the gather, a pass over
  /// the states (vectorizable), then the scatter, each in element order. Audit: also the elements'
  /// gross work and dissipation (ElementAudit).
  template <bool Audit>
  ElementAudit apply_elements(bool has_e) noexcept BDSM_NONBLOCKING {
    const auto E = static_cast<std::size_t>(ne_);
    ElementAudit au;
    if constexpr (Audit) {
      // T (|ext_g| + |eff_g|) max(|v|, |v_free|, |v+|), with v_free = v + the free increment.
      // Before the state moves: v1 is the expression the update below computes, so the same bits.
      for (std::size_t k = 0; k < E; ++k) {
        const auto g = static_cast<std::size_t>(eport_[k]);
        const T vf = ev_[k] + edv_[k];
        const T v1 = has_e ? ev_[k] + fmadd(ey0_[k], static_cast<T>(eff_[g]), edv_[k]) : vf;
        const double vmax =
            std::fmax(std::fabs(static_cast<double>(ev_[k])),
                      std::fmax(std::fabs(static_cast<double>(vf)), std::fabs(static_cast<double>(v1))));
        au.gross = fmadd(T_ * (std::fabs(ext_[g]) + std::fabs(eff_[g])), vmax, au.gross);
      }
    }
    // 1. The gather: each element's port's solved effort, times its y0, into dv in place.
    T* BDSM_RESTRICT dv = edv_.data();
    if (has_e)
      for (std::size_t k = 0; k < E; ++k)
        dv[k] = fmadd(ey0_[k], static_cast<T>(eff_[static_cast<std::size_t>(eport_[k])]), dv[k]);
    // 2. The trapezoidal update, and the drive u = sqrt(c) vbar with vbar in double.
    T* BDSM_RESTRICT q = eq_.data();
    T* BDSM_RESTRICT v = ev_.data();
    double* BDSM_RESTRICT u = eu_.data();
    const double* BDSM_RESTRICT gain = egain_.data();
    for (std::size_t k = 0; k < E; ++k) {
      const T v0 = v[k];
      const T v1 = v0 + dv[k];
      q[k] = fmadd(half_T_, v0 + v1, q[k]);
      v[k] = v1;
      u[k] = gain[k] * (0.5 * (static_cast<double>(v0) + static_cast<double>(v1)));
    }
    // 3. The scatter: each end velocity onto its port's flow_end, after the modes' sums.
    for (std::size_t k = 0; k < E; ++k)
      flow_end_[static_cast<std::size_t>(eport_[k])] += static_cast<double>(v[k]);
    // 4. D = T sum_k u_k^2, the sum s = fmadd(u, u, s) in element order: the raw drives the FDN's
    //    drive takes (before its high-pass), squared, so the audit and the FDN see the same numbers
    //    to the bit (ADR-0002 5.5).
    if constexpr (Audit) {
      double s = 0.0;
      for (std::size_t k = 0; k < E; ++k) s = fmadd(u[k], u[k], s);
      au.dissipated = T_ * s;
    }
    return au;
  }

  // -- Strided columns (with_modes): the loops' AnyModes forms, out of line; the cached flows ---------------

  /// energy() with the access m: per mode fmadd(m v, v, (k q) q), added in mode order, then each
  /// element's term in element order, then halved; all in double [J].
  template <class M>
  BDSM_ALWAYS_INLINE double energy_modes(M m) const noexcept BDSM_NONBLOCKING {
    double e = 0.0;
    for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i) {
      const auto vi = static_cast<double>(m(v_, i));
      const auto qi = static_cast<double>(m(q_, i));
      e += fmadd(static_cast<double>(m(mass_, i)) * vi, vi, static_cast<double>(m(stiff_, i)) * qi * qi);
    }
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto vk = static_cast<double>(ev_[k]);
      const auto qk = static_cast<double>(eq_[k]);
      e += fmadd(static_cast<double>(emass_[k]) * vk, vk, static_cast<double>(estiff_[k]) * qk * qk);
    }
    return 0.5 * e;
  }
  /// energy() on strided columns (a layout string's bank): its [[unlikely]] branch, out of line.
  BDSM_NOINLINE double energy_any() const noexcept BDSM_NONBLOCKING { return energy_modes(AnyModes{}); }

  /// with_mode_runs in blocks of L modes: each whole block as a run whose length the compiler
  /// knows (its loop unrolled), then the last block's modes, if fewer.
  template <std::size_t L, class F>
  BDSM_ALWAYS_INLINE void block_runs(F& f, std::size_t N) const noexcept BDSM_NONBLOCKING {
    std::size_t i0 = 0;
    for (; N - i0 >= L; i0 += L) f(RunModes{i0}, i0, i0 + L);
    if (i0 < N) f(RunModes{i0}, i0, N);
  }

  /// recompute_flows on strided columns: column_dot (chunk-wise), simd::dot's lanes and bits, a NaN
  /// compared as a NaN (mode_column.hpp).
  BDSM_NOINLINE void recompute_flows_any() noexcept BDSM_NONBLOCKING {
    for (int a = 0; a < p_; ++a) {
      const auto au = static_cast<std::size_t>(a);
      const auto f = static_cast<double>(column_dot(w_[au], v_, static_cast<std::size_t>(n_)));
      flow_end_[au] = f;
      flow_now_[au] = f;
    }
    recompute_element_flows();
  }
  /// After the modes' sums: each element's velocity onto its port's flow_end, in element order, and
  /// that port's flow_now set equal to it.
  void recompute_element_flows() noexcept BDSM_NONBLOCKING {
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto g = static_cast<std::size_t>(eport_[k]);
      flow_end_[g] += static_cast<double>(ev_[k]);
      flow_now_[g] = flow_end_[g];
    }
  }

  /// The flows sum_n w_an v_n (simd::dot; recompute_flows_any on strided columns).
  /// Sets flow_end and flow_now from the state, the elements' included, after a setter changed it
  /// (set_state, set_element_state, clear, prepare): the cached flows then match the state between
  /// steps, and the next free pass starts from them.
  void recompute_flows() noexcept BDSM_NONBLOCKING {
    flows_behind_ = false;
    if (!contiguous_) [[unlikely]] {
      recompute_flows_any();
      return;
    }
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      const double f = static_cast<double>(simd::dot(w_[a].data(), v_.data(), static_cast<std::size_t>(n_)));
      flow_end_[a] = f;
      flow_now_[a] = f;
    }
    recompute_element_flows();
  }

  /// Port p's flow of the state as it is, as recompute_flows would store it: what flow_now and flow_end give
  /// while the stored ones are behind (flows_behind_: a string of a quiet key, whose bank has no elements).
  /// O(N).
  [[nodiscard]] BDSM_NOINLINE double modal_flow(int p) const noexcept BDSM_NONBLOCKING {
    const auto a = static_cast<std::size_t>(p);
    const auto n = static_cast<std::size_t>(n_);
    return static_cast<double>(contiguous_ ? simd::dot(w_[a].data(), v_.data(), n)
                                           : column_dot(w_[a], v_, n));
  }
  /// Every port's flow into the stored rows, which stay behind: the next quiet step moves the state again
  /// (flow_now_row, flow_end_row).
  BDSM_NOINLINE void store_flows() const noexcept BDSM_NONBLOCKING {
    for (int p = 0; p < p_; ++p)
      flow_end_[static_cast<std::size_t>(p)] = flow_now_[static_cast<std::size_t>(p)] = modal_flow(p);
  }

  // -- Change marks (the overview's "Change marks") ---------------------------------------------------------

  /// Clear both marks (Storage::fresh): a StringLayout's precomputed free pass for this bank is void, and
  /// the string is no longer as its last apply left it.
  void touch() noexcept BDSM_NONBLOCKING {
    if (fresh_ != nullptr) *fresh_ = 0;
  }
  /// A change made through one of the bank's setters (state, coefficients, weights) or prepare():
  /// touch() and count it (edits_). init counts its own in reset_uninitialized (and init(Storage)
  /// touches); the step functions (free_pass, apply) only touch().
  void edit() noexcept BDSM_NONBLOCKING {
    ++edits_;
    touch();
  }

  // -- Init helpers -----------------------------------------------------------------------------------------

  /// The arguments both inits require: at least one mode, 1 to most_ports ports, fs finite and > 0.
  static bool init_args_ok(int modes, int ports, double fs_hz, int most_ports) noexcept {
    return modes >= 1 && ports >= 1 && ports <= most_ports && fs_hz > 0.0 && std::isfinite(fs_hz);
  }

  /// Words of 32 override marks that p ports need.
  static constexpr std::size_t override_words(std::size_t p) noexcept { return (p + 31) / 32; }

  /// The sample rate and what depends on it; init sets it before carving storage.
  /// T in double; h = T/2 computed in double and rounded once to T; the default hold's tick count at
  /// this rate.
  void set_rate(double fs_hz) noexcept {
    fs_ = fs_hz;
    T_ = 1.0 / fs_hz;
    half_T_ = static_cast<T>(0.5 * T_);
    hold_ticks_ = hold_ticks_for(kDefaultHoldS);
  }

  /// The last step of both inits, once the storage is in place (and zeroed).
  /// Every mode becomes a unit mass with zero coefficients, stored negated as -0, until set_mode;
  /// the default thresholds follow (infinite: Y0 is still zero).
  void finish_init(int modes, int ports) noexcept {
    n_ = modes;  // initialized from here on
    p_ = ports;
    for (int i = 0; i < modes; ++i) {
      const auto k = static_cast<std::size_t>(i);
      mass_[k] = T(1);
      ndk_[k] = -T(0);  // the negation of zero coefficients
      ncq_[k] = -T(0);
    }
    update_quiet_thresholds();
  }

  // -- Sleep helpers, and the uninitialized state -----------------------------------------------------------

  /// ceil(hold_s fs / kControlPeriod), computed in double and capped at kMaxHoldTicks
  /// before the conversion: a larger count (a long hold at a high fs, or any hold at an
  /// absurd one) is not representable as int, and converting it is undefined behaviour
  /// (x86-64 yields INT_MIN, which made the bank sleep at its first quiet tick).
  [[nodiscard]] int hold_ticks_for(double hold_s) const noexcept {
    const double ticks = std::ceil(hold_s * fs_ / static_cast<double>(kControlPeriod));
    if (!(ticks < static_cast<double>(kMaxHoldTicks))) return kMaxHoldTicks;  // also inf and NaN
    // A zero hold is 0 ticks: the bank sleeps at its first quiet tick.
    return ticks > 0.0 ? static_cast<int>(ticks) : 0;
  }

  /// The uninitialized state (init's starting point and its failure result): no modes,
  /// no ports, no storage, not prepared, sleep disabled, unlocked and awake.
  void reset_uninitialized() noexcept {
    n_ = 0;
    p_ = 0;
    prepared_ = false;
    ModeColumn<T>* const mode_arrays[] = {&q_, &v_, &dv_, &ndk_, &ncq_, &y0_, &mass_, &stiff_, &diss_};
    for (ModeColumn<T>* s : mode_arrays) *s = {};
    for (ModeColumn<T>& w : w_here_) w = {};
    w_ = w_here_;
    contiguous_ = true;
    std::span<double>* const port_arrays[] = {&Y0_,  &flow_now_, &flow_free_, &flow_end_,
                                              &ext_, &eff_,      &quiet_};
    for (std::span<double>* s : port_arrays) *s = {};
    ne_ = 0;
    std::span<T>* const element_arrays[] = {&eq_, &ev_, &edv_, &endk_, &encq_, &ey0_, &emass_, &estiff_};
    for (std::span<T>* s : element_arrays) *s = {};
    egain_ = {};
    eu_ = {};
    eport_ = {};
    audit_ = BankStepAudit{};
    fresh_ = nullptr;
    flows_behind_ = false;
    ++edits_;  // a new bank: neither count restarts, so no value taken before an init recurs
    ++coeffs_;
    quiet_override_here_ = 0;
    quiet_override_ = &quiet_override_here_;
    asleep_ = false;
    sleep_locked_ = false;
    active_ = false;
    sleep_energy_ = 0.0;
    hold_s_ = kDefaultHoldS;
    hold_ticks_ = hold_ticks_for(kDefaultHoldS);
    quiet_ticks_ = 0;
  }

  /// Default quiet thresholds sqrt(2 E_sleep / (T Y0_pp)) on every port not overridden.
  /// Infinite, so never exceeded, while sleep is disabled or Y0_pp is zero (the port cannot move
  /// the bank). One step of effort e from rest stores at most T Y0_pp e^2 / 2 (ADR-0001 8), so this
  /// threshold puts at most E_sleep into the driving point.
  void update_quiet_thresholds() noexcept {
    const auto P = static_cast<std::size_t>(p_);
    for (std::size_t a = 0; a < P; ++a) {
      if ((quiet_override_[a / 32] >> (a % 32)) & 1u) continue;
      const double ypp = Y0_[a * P + a];
      quiet_[a] = sleep_energy_ > 0.0 && ypp > 0.0 ? std::sqrt(2.0 * sleep_energy_ / (T_ * ypp))
                                                   : std::numeric_limits<double>::infinity();
    }
  }

  /// Clear the asleep mark and restart the quiet count. The state is already zero (go_to_sleep
  /// cleared it), so the step that follows runs from rest. StringLayout's runs wake a layout
  /// string's bank so.
  void wake() noexcept BDSM_NONBLOCKING {
    asleep_ = false;
    quiet_ticks_ = 0;
  }

  /// Zero every mode and element (clear(): the flows and drives too, an edit counted), then mark
  /// the bank asleep and restart the counts. control_tick has read the energy first: the discard.
  void go_to_sleep() noexcept BDSM_NONBLOCKING {
    clear();
    asleep_ = true;
    quiet_ticks_ = 0;
    active_ = false;
  }

  // =========================================================================================================
  // State and storage: the data members
  // =========================================================================================================

  // -- Size and rate ----------------------------------------------------------------------------------------
  /// N, the mode count (0 while uninitialized).
  int n_ = 0;
  /// P, the port count: 0 while uninitialized (initialized() tests it), else 1 to kMaxPorts, or up to
  /// kMaxArenaPorts for a bank from an arena.
  int p_ = 0;
  double fs_ = 48000.0;          ///< the sample rate fs [Hz], from init (48 kHz before)
  double T_ = 1.0 / 48000.0;     ///< the step T = 1/fs [s], in double
  T half_T_ = T(0.5 / 48000.0);  ///< h = T/2, rounded to T: the kernels' half step

  // -- Per-mode columns and port rows -----------------------------------------------------------------------
  // Per-mode columns (ndk = -delta, ncq = -c_q): contiguous in an arena bank; in a StringLayout
  // string's, q, v, ndk, ncq, y0 and the weights are strided by its blocks (Storage::block_stride),
  // the rest contiguous.
  /// Entry n is mode n's:
  ///   q_, v_   the state: coordinate q [m] and velocity v [m/s]
  ///   dv_      this step's free increment (free_pass writes it, apply reads it; the generic path's
  ///            apply adds the solved efforts' term into it)
  ///   ndk_     -delta (dimensionless), and ncq_ -c_q [1/s]: negated (the overview says why)
  ///   y0_      y0 [m/(N s)]
  ///   mass_    modal mass m [kg] (1 until set_mode)
  ///   stiff_   mapped stiffness m Omega^2 [N/m], the energy's
  ///   diss_    damping times the step, 2 Sigma m T [kg], the audit's dissipation per vbar^2
  ModeColumn<T> q_, v_, dv_, ndk_, ncq_, y0_, mass_, stiff_, diss_;
  /// w_[p][n] = w_pn, mode n's weight at port p, for p < P: the views in the bank itself (w_here_), or a wide
  /// bank's in its arena.
  ModeColumn<T>* w_ = w_here_;
  ModeColumn<T> w_here_[kMaxPorts];  ///< room for the views of up to kMaxPorts columns
  /// Y0, P x P row-major (Y0_[p P + q] = Y0(p, q)), and the port rows, P entries each: flow_now_
  /// (the start-of-step flow), flow_free_ (f+ with no solved effort), flow_end_ (f+), ext_ (this
  /// step's known efforts, free_pass) and eff_ (its solved efforts, apply).
  std::span<double> Y0_, flow_now_, flow_free_, flow_end_, ext_, eff_;

  // -- One-port elements (ADR-0002 5.3): state, coefficients, drive gain sqrt(c), last drive, port ----------
  /// Elements in use, 0 to kMaxElements (0 on caller storage).
  int ne_ = 0;
  std::uint32_t coeffs_ = 0;  ///< the coefficient change count (edits_, below)
  /// Entry k is element k's, as the modes' columns: eq_, ev_ its state q_E [m] and v_E [m/s]; edv_
  /// its free increment; endk_, encq_ its -delta and -c_q; ey0_ its y0; emass_ its mass [kg] (1
  /// until set_element); estiff_ its stiffness [N/m].
  std::span<T> eq_, ev_, edv_, endk_, encq_, ey0_, emass_, estiff_;
  /// egain_[k] = sqrt(c_k), its drive gain [sqrt(kg/s)]; eu_[k], its drive u of the last apply
  /// [sqrt(W)].
  std::span<double> egain_, eu_;
  /// eport_[k], the port element k sits on.
  std::span<int> eport_;

  // -- The audit and the change marks -----------------------------------------------------------------------
  BankStepAudit audit_;            ///< the last audited step's record (last_audit())
  std::uint8_t* fresh_ = nullptr;  ///< Storage::fresh: the marks, cleared on every change (touch)
  /// A quiet key moved the modes without forming the ports' flows (cluster_quiet.hpp): flow_now_ and
  /// flow_end_ are of an earlier step, and the getters form a flow when asked. recompute_flows ends it.
  bool flows_behind_ = false;
  bool prepared_ = false;  ///< prepare() has run since the last configuration change
  /// Change counts, never reset (an init counts as a change of both), so that a reader can tell
  /// whether the bank was changed from outside its steps since it last looked (Cluster's
  /// sub-stepped groups: cluster_substep.hpp): edits_, every change through the bank's setters
  /// (set_state, set_element_state, clear() and so go_to_sleep(), set_mode, set_weight,
  /// set_element, prepare(), init()), not its step functions (free_pass and apply, which the
  /// per-sample path calls, change no count); coeffs_, every change of the coefficients or weights
  /// (set_mode, set_weight, set_element). Unsigned, so they wrap: a reader compares for equality
  /// between two looks, which 2^32 changes would have to separate. (In the padding after prepared_
  /// and after ne_: the bank's size and layout stay.)
  std::uint32_t edits_ = 0;

  // -- Sleep and wake (ADR-0001 section 8) ------------------------------------------------------------------
  std::span<double> quiet_;  ///< per-port quiet thresholds
  /// Bit p % 32 of word p / 32: port p's threshold was set explicitly. The bank's own word, or a wide
  /// bank's in its arena.
  std::uint32_t* quiet_override_ = &quiet_override_here_;
  std::uint32_t quiet_override_here_ = 0;  ///< the marks of up to 32 ports
  bool asleep_ = false;                    ///< asleep: state zero, no mode work until an effort wakes it
  bool sleep_locked_ = false;              ///< never sleeps (set_sleep_locked; Cluster::prepare())
  bool active_ = false;                    ///< a port effort exceeded its quiet threshold since the last tick
  /// Every mode column is contiguous (with_modes, and the kernels' addressing: else the block
  /// columns share q_'s chunk stride); set by init. (In the padding after active_.)
  bool contiguous_ = true;
  double sleep_energy_ = 0.0;      ///< E_sleep [J]; 0 while sleep is disabled
  double hold_s_ = kDefaultHoldS;  ///< the hold as set [s]
  /// The hold in control ticks: set by init from the bank's fs (75 is 50 ms at 48 kHz), and by
  /// set_sleep.
  int hold_ticks_ = 75;
  int quiet_ticks_ = 0;  ///< consecutive quiet ticks counted so far
};

}  // namespace bdsm
