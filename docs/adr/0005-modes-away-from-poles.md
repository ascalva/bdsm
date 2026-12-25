# ADR-0005: Modes driven away from their poles (the core ADR)

- Status: accepted (2026-12-07). Proposed on 2026-12-07, and revised the same day after a first
  review (21 issues, 5 major and 16 minor; all fixed, one of them in a different form than the
  review suggested, with evidence; 12.1), after a second (11 issues, 3 major and 8 minor, two of
  the major ones one finding; all fixed, one of them in a different form than suggested, with
  evidence; 12.2), after a third (9 minor issues, two pairs of them one finding each; all fixed,
  with new evidence where a figure changed; 12.3), after a fourth (9 minor issues; all fixed, one
  with a new closed-form check; 12.4), after a fifth (5 minor issues; all fixed, the derivation
  brought up to date with the third and fourth reviews' evidence; 12.5) and after a final check
  (three wording fixes, 9a63097). Then, on 2026-12-07, you approved it, "approve as recommended":
  every question, Q1-Q7, as recommended, which accepted the ADR and everything it does not ask
  (section 11; 1.3). Nothing here is built. It changes the mode discretization, which CLAUDE.md
  protects ("Ask before changing ... the mode discretization") and DESIGN.md L71 and L128 state,
  so it needed your approval of its own. ADR-0004 Q8, which you approved on 2026-12-07, brought it
  into M3 ahead of the board's membrane on exactly those terms. Section 11 lists the questions
  (Q1-Q7), each with its recommendation, with whether it changes the protected discretization and
  with which approved text it amends, and now with its answer; approving the ADR accepted
  everything else. At acceptance DESIGN.md took section 8's text (L71, L123, L128 and L523,
  ADR-0004's L223 and the test table's new row, T22), and ADR-0001, ADR-0002, ADR-0003 7.3,
  ADR-0004 and PROGRESS.md took its notes (8.6; 12.6). Under ADR-0003 2.1 it is neither a Level-0
  nor a Level-1 change: it changes results by design, so each part lands on its own approval and
  its own tests, not through the accuracy gate. That amends ADR-0003 7.3's rule for the golden
  digests and T20 (7.3, Q1). A check of the acceptance then found 6 issues (all minor), all fixed
  (12.7); among them, Q6's body reads "the T2x row" again, as asked, its answer naming the row T22.
  A second check found one more (minor): two sentences of the physics roadmap's section 6 that the
  acceptance had made wrong, fixed there (12.8). On 2026-12-23 ADR-0006 answered what Q5 had left
  open (section 11).
- Amended on 2026-12-23 by ADR-0013, ADR-0014 and ADR-0015: 4.1 (the role *together*, for tables
  whose modes overlap) and 7.5 (retunes and morphs); and by ADR-0009: 4.5 and Q3 (the strings'
  motion along).
- Date: 2026-12-07; accepted 2026-12-07; question 2's fallback taken 2026-12-23 (4.3)
- Scope: what a pole-matched mode gets wrong away from its poles; one exactness anchor per
  physical mode role (resonance, static), the bilinear design for the synthetic role, and the
  static correction at a bank's ports (mode acceleration, projected to stay passive); their
  exactness and error bounds, for one mode and for a bank; which role each of the engine's modes
  takes (strings, board, longitudinal and in-plane modes, cavities, heavily damped elements); the
  engine's changes and their cost; tests by mobility; the migration; the text of DESIGN.md L71,
  L123, L128 and L523, of ADR-0001 2.2-2.3 and of the other texts it amends (1.4).
- Why now:
  - ADR-0004 Q8 (approved 2026-12-07) computes the glue line with the board's membrane (in-plane)
    degrees of freedom in M3, and "brings the core ADR's static anchor into M3 first, for its own
    approval" (ADR-0004 1.3).
  - The physics roadmap (`artifacts/physics-roadmap/physics-roadmap.md`) proposed this ADR: its
    section 6 ("A prerequisite in the numerical core: modes driven away from their poles"), 7.1's
    row 0005, 7.3's test row and its Q6. This ADR was drafted from revision 12 (now
    `physics-roadmap_pre-accept.md`); revision 13 (2026-12-07; now
    `physics-roadmap_pre-adr0005.md`) records ADR-0004's approval and this draft, answers its own
    Q6 on the core ADR's timing (in M3) and changes no number; revision 14 (2026-12-07) records
    this ADR's acceptance, lets its 7.3 row for this ADR give way to section 6 and T22, and
    changes no measured figure.
  - ADR-0001 2.3 says that a mass correction restoring a mode's level "would need its own ADR".
    PROGRESS.md open question 9 asked whether to accept pole matching for the board and check
    future tables by mobility, or to "plan a mass-corrected design in an ADR"; your acceptance of
    ADR-0001 settled it on 2026-12-01 the first way (1.1). Q6 amends that, and ADR-0002 Q6(c)'s
    "for synthetic elements only" (accepted 2026-12-05), for heavily damped physical elements
    built from M6 on, which it defines as overdamped ones (two real poles; 4.7).
- Source of truth: DESIGN.md (L71; "Numerical core contract", L114-137), ADR-0001 as accepted
  (2.1-2.4, 3.1-3.3, and section 10's decisions of 2026-12-01), ADR-0002 as accepted on
  2026-12-05 (1.2, 5.4 and Q6(c)), ADR-0003 as accepted on 2026-12-07 with your OK of the same
  day on its precision rows (160c4df, ac68fef; unchanged since): 2.1's levels, its accuracy gate
  and its float rows for any target that keeps float; 7.3's golden digests and T20; 13's record
  of your OK (DESIGN.md L77 and L634 with the Cortex-M7's clause, L523 "float64 arrays"). ADR-0004
  as accepted on 2026-12-07, all ten questions approved, merged into `milestone/m3` as 4951334, its
  file byte-identical to `adr/0004`'s 144e7c8, which holds the acceptance (6d13036) and its two
  checks (5e06274, 144e7c8): 3.3, 4.2, 4.5, 6.8, 6.9, risk 7, Q5, Q6, Q8, Q9, Q10, section 12,
  where each question keeps its text as asked with its answer added; and its DESIGN.md text,
  L221-L223 (with L515, L537 and the M3 row, L591). PROGRESS.md at fbf823b (the dampers' warping
  compensation, confirmed 2026-12-06; open questions 9, 18, 22 and 23) and at ac776bb (the double
  switch's entry, merged as 80610cb: the benchmark baseline in double still to come; ADR-0004's
  status and entry, from its acceptance).
- Base: branch `adr/0005` from `milestone/m3` at fbf823b, with `milestone/m3` merged in at ac776bb
  (2ce746d); the branch holds everything `milestone/m3` holds, plus this file. Every DESIGN.md, ADR,
  PROGRESS.md and code reference was checked against fbf823b and again on the merged branch. Since
  fbf823b `milestone/m3` gained ADR-0003's DESIGN.md text (ab035f8), your OK of 2026-12-07 on its
  precision rows (160c4df, ac68fef), the double switch (80610cb), ADR-0004 with its DESIGN.md text
  (4951334) and the Windows decision (ac776bb: L599 and L642). Every DESIGN.md line cited here reads
  the same on the merged branch except L221-L224, whose L221-L223 are now ADR-0004's text and whose
  L224 names ADR-0004 (8.5), and L523, which now reads "float64 arrays" (8.5). L77, L634 (L633 at
  fbf823b) and L724-726 changed too (the precision rows and CLAUDE.md's Audio path line; 7.4 cites
  L77), and from T21's row (L580) on every line moved down by one: L651 and L718 are L652 and L719.
  The other lines changed since fbf823b (L515, L525, L537, L541-L546, L564, L591, L599 and
  L642-L643) touch no line cited here. ADR-0001, ADR-0002 and every core file cited here are
  unchanged. In PROGRESS.md the open questions moved down by 356 lines (open question 9 at L3156,
  the 2026-12-01 answer at L3061-3062), and `tests/cpp/test_string_key.cpp:900-953` is L909-962.
  At acceptance this branch's DESIGN.md, ADR-0001 to ADR-0004 and PROGRESS.md took section 8's
  text (8.6); the line numbers cited here are those before it. In DESIGN.md L128 became seven
  lines, so L129-L580 are 6 higher since and the lines after T21's row 7 higher, below the new
  T22.
- Evidence: in `artifacts/adr0005/` (gitignored, so local to the machine that ran it). Paths below
  are relative to it unless they start with `artifacts/`.
  - `theory/`: the derivations (`derivation.txt`, sections 1-12) and Python prototypes (`py/`,
    `out/p0_verify.txt` to `out/p7_plan_time.txt`, `INDEX.txt`). The prototypes reproduce the
    engine's own coefficients through `bdsmcore` to 3.4·10⁻¹⁶ (`theory/out/p0_verify.txt` 1).
  - `engine/`: the engine side (`INDEX.txt`, `code_map.txt`, `text_changes.txt`,
    `migration.txt`): a scratch implementation of the static anchor in a `git archive` of fbf823b
    (`export-anchor/`; `out/anchor_core.patch`, `out/anchor_tests.patch`), variants that switch
    on ADR-0004 Q9, Q10 and a stress test (`export-variants/`; `out/variants.txt`,
    `builds/*.ctest.log`), and four programs (`src/`; `out/factors.txt`, `out/schur.txt`,
    `out/cost.txt`, `out/static_correction.txt`).
  - `review/`: the first review's re-measurements (`review/INDEX.txt`): single-mode checks
    (`review/out/r1_single_mode.txt`), the static anchor's bank bound on the landing points and
    the glue line (`r2_landing_bound.txt`, `r3_glueline_bound.txt`), the longitudinal force's
    two parts (`r4_longitudinal_ndyn.txt`) and the gate partials' board loss
    (`r5_gate_partials.txt`). `theory/derivation.txt` gained its section 10, the corrections,
    with a pointer at each corrected place.
  - `review2/`: the second review's re-measurements (`review2/INDEX.txt`): the resonance
    anchor's factor with loss, the bilinear design on physical elements and the static anchor's
    per-mode bound at loss factors to 1.5 (`review2/out/s1_single_mode.txt`); the longitudinal
    force on every key that keeps a component, A0-C6, with its prediction per key
    (`s2_longitudinal_keys_A.txt`, `_B.txt`); the components' transfers on every key
    (`s3_components.txt`). `theory/derivation.txt` gained its section 11, the second review's
    corrections, with a pointer at each corrected place.
  - `review3/`: the third review's re-measurements (`review3/INDEX.txt`): the longitudinal modes'
    residual strain on every key that keeps a component, the one-component keys' inertia error
    against the design rate, and the acceleration factor's damped and undamped arguments
    (`review3/out/t1_longitudinal_keys.txt`); the static anchor's bank bound at every transfer
    pair of the landing points and the glue line (`t2_transfer_bound.txt`).
  - `review4/`: the fourth review's check (`review4/INDEX.txt`): the $N_\text{dyn}$ test's
    reference for sub-stepped longitudinal modes, at the host's 4 fs and at 4 times the rate the
    modes are designed at, on the one-component keys and on every kept component
    (`review4/out/u1_substep_reference.txt`). `theory/derivation.txt` gained its section 12, the
    third and fourth reviews' corrections from `review3/` and `review4/`, with a pointer at each
    corrected place (added after the fifth review, 12.5).
  - From the physics roadmap: its strings study (`artifacts/physics-roadmap/strings/`,
    `convergence_dc.txt`, the nonlinear prototype with mass-corrected longitudinal modes) and
    `artifacts/physics-roadmap/roadmap/r1_sizing.txt` §5.

  Every number below is measured (where and how is stated), derived in the text or in the files
  named, or labelled an estimate. Nothing in the repository changed while the studies ran.
- Machine: the M2 Pro of PROGRESS.md, shared with other agents: 1-minute load 8-40 during the
  theory's runs, 9-31 during the engine's, 17-26 during the first review's, 3-5 during the second's,
  2-3 during the third's and 4 during the fourth's (each output file prints its load). Results in
  bits, tests, audits and closed forms do not depend on load. The few timings are minima of
  interleaved rounds; ADR-0003 P1's quiet machine confirms them.

**What changes in the protected discretization (approved 2026-12-07).** Today one rule sets every
mode: pole matching with the modal mass and plain weights (ADR-0001 2.2), with one exception, the
bilinear design for synthetic elements (ADR-0002 Q6). This ADR keeps pole matching, so every pole
stays exact, and adds three things:

1. a per-mode exactness anchor chosen by the mode's role, a gain that leaves every pole bit for
   bit: the resonance anchor (compensated weights; decided for the dampers' ports, approved for
   the string-board junction by ADR-0004 Q9 and Q10) or the static anchor (a corrected mass; new);
2. the static correction at a bank's ports: ADR-0004 Q5's residual spring also carries the kept
   modes' static correction, projected to stay passive (new; it amends ADR-0004 Q5);
3. the bilinear design for heavily damped physical elements built from M6 on, that is overdamped
   ones, with two real poles (new for them; today's design for synthetic elements, ADR-0002
   Q6(c)). It is not an anchor: it gives up exact poles for exact mass, damping and stiffness. The
   M2 lumped board keeps pole matching, as you accepted on 2026-12-01.

None of these changes the port contract (`flow_free`, `Y0`, `apply`, `energy`), a junction, a
contact law or a kernel. Every anchor is a value set at plan time.

Notation: ADR-0001's and ADR-0004's. $T = 1/f_s$. For mode $n$, $x_n = \omega_nT/2$, with
$\omega_n^2 = \omega_{dn}^2 + \sigma_n^2$ its undamped frequency, and $k_n = m_n\omega_n^2$ its
physical stiffness; $x_{dn} = \omega_{dn}T/2 = \pi f_{dn}/f_s$ is the damped frequency's, the
frequency a mode table stores, which ADR-0004 writes $x_n = \pi f_n/f_s$ and whose sine the pole
design computes as `sh` (`core/src/resonators/mode_design.cpp:42`); at loss factor $\eta$,
$x_n = x_{dn}(1 + \eta^2/8)$ to leading order. $\Omega_n$ is the mode's mapped frequency, the one
the pole design realizes, $\sqrt{\text{stiffness}/\text{mass}}$ of ADR-0001 2.2's prototype,
$(T\Omega_n/2)^2 = p/(4 - 2s + p)$; in the lossless limit $\Omega_n = (2/T)\tan x_n$. The anchors'
gains written in $\Omega_n$ hold with loss; written in $x_n$ ($1/\cos^2x_n$, $(\tan x_n/x_n)^2$)
they are those gains' lossless limits (3.3). ADR-0004's factor for weights read through an
acceleration is $x_{dn}/\sin x_{dn}$, used as ADR-0004 words it; it differs from $x_n/\sin x_n$ by
at most 3.9·10⁻⁵ at loss factor 0.02 (3.9·10⁻³ at 0.2), at the cap
(`review3/out/t1_longitudinal_keys.txt` C). For a drive at $\omega$, $u = \omega T/2$ and
$\hat\omega = (2/T)\tan u$, the drive frequency as the trapezoidal rule sees it. "Mobility" is the
port contract's: step-mean flow per step-mean effort, compared with the continuous mobility at the
same true frequency (`theory/derivation.txt`, its preamble). "Static compliance" is displacement per
force at DC; "conductance at resonance" (or peak conductance) is the peak of $\mathrm{Re}\,Y$, the
discrete mode's peak against the continuous mode's. "Exact" always says against what: the continuous
mode unless another reference is named. The anchors are **plain** (today's, the gain 1),
**resonance** and **static**: gains only; the **bilinear design** is the synthetic role's design,
not an anchor. The port springs are **MA**, **MA-R** and **MA-R+** (3.6); **hyb+** is the hybrid of
section 10. "Qn" is question n of section 11 (Q1-Q7); ADR-0004's are written "ADR-0004 Qn", or Q8,
Q9 and Q10 alone, which this ADR does not have. In a list of another ADR's parts ("ADR-0004 3.3
and Q5's answer"), a question is that ADR's.

---

## 1. Summary

### 1.1 What is decided

- **ADR-0004, accepted on 2026-12-07, all ten questions approved.** Six bear on this ADR:
  - ADR-0004 Q1: the explicit bridge, each string on its own port pair at its landing point (468
    host rows); today's 32 segment ports leave the board's path when it lands;
  - ADR-0004 Q5: every board mode to 0.45 fs at every rate, plus the omitted modes' residual
    compliance as a trapezoidal spring on the ports (ADR-0004 3.3; not built yet: `core/` has no
    residual compliance, at fbf823b or on the merged branch);
  - ADR-0004 Q6: the treble gate, C5, F#5, C6, C7 and C8, partials 1-3, each vertical-like mode
    within ±5% of its predicted board-loss term;
  - ADR-0004 Q8: the glue line computed with the board's membrane in M3; it brings this ADR into
    M3 first, for its own approval. ADR-0004's records say that its in-plane modes wait for this
    ADR's static anchor; in ADR-0004's design they need Q2's spring instead (4.4);
  - ADR-0004 Q9: each string mode's boundary-coupling weight $M_{qb,n}$ times
    $x_{dn}/\sin x_{dn}$ (ADR-0004's $x_n/\sin x_n$, $x_n = \pi f_n/f_s$);
  - ADR-0004 Q10: each board mode's port weights divided by $\cos x_{dn}$ and its mic weights times
    $x_{dn}/\sin x_{dn}$ (acceleration) and divided by $\cos x_{dn}$ (velocity), as ADR-0004 writes
    them with $x_n = \pi f_n/f_s$, "on every table: the stand-in's, the bridge's coupled table and
    M10's FEM tables". ADR-0004 4.2 writes the dampers' factor as `warp_compensate_port`'s
    $\sqrt{1 + (T\Omega_n/2)^2} = 1/\cos x_n$ and applies "the same rule" to the board; Q10 calls
    it "the same factor as `warp_compensate_port`". The equality holds only in the lossless limit:
    with loss the code's factor gives the peak ratio $\sigma T/\tanh\sigma T$ and $1/\cos x_{dn}$
    does not (3.3). Q1 amends ADR-0004 4.2 and Q10 to name the code's factor for the port and
    mic-velocity weights (1.4).
- **The dampers' warping compensation** (your confirmation of 2026-12-06; PROGRESS.md; DESIGN.md
  L213): the damper port's weights times $\sqrt{1 + (T\Omega_n/2)^2}$, $1/\cos x_n$ in the
  lossless limit (`warp_compensate_port`, `core/include/bdsm/resonators/string_modes.hpp:155-171`).
- **Heavily damped modes as ADR-0001 2.3 has them** (your acceptance of ADR-0001 on 2026-12-01, its
  section 10, L1532-1533: "heavily damped modes as in 2.3 (accepted for the board; later tables are
  checked by mobility)"). That settled PROGRESS.md open question 9 (L3156, L2800 at fbf823b; the
  answer of 2026-12-01 at L3061-3062, L2705-2706 at fbf823b: accepting ADR-0001 "settles 3-7, 9, 15
  and 16 as implemented"): the M2 lumped board keeps pole matching, 2.0-2.2% too mobile, and later
  tables are checked by mobility. Q6 amends its second half for heavily damped elements built from
  M6 on, the overdamped ones (4.7).
- **The bilinear design for synthetic elements only** (ADR-0002 Q6(c), accepted 2026-12-05):
  "for synthetic elements only, the bilinear design instead of pole matching ...; board, string
  and case modes keep pole matching" (ADR-0002 section 10, Q6(c), L1655-1661; its 5.4, L831-833,
  records it, "for synthetic, non-modal elements only (Q6(c))"; its 1.2, L74, keeps "heavily
  damped physical modes as in 2.3"). Q6 amends it for heavily damped physical elements built from
  M6 on.
- **Accuracy first** (your standing rule): the exact formulation is the default; where every
  option idealizes, this ADR names what each idealizes and recommends the most accurate; no choice
  is put as accuracy against cost. **Performance stays a priority** (PROGRESS open question 22):
  the anchors cost nothing at run time, and on the board the spring's new value costs nothing
  either, since ADR-0004 Q5 already adds the spring (5.6). A bank that gains a spring where it
  has none today (Q4: a membrane carried as its own bank, cavity modes kept to 0.45 fs) pays the
  spring's one or two $H\times H$ products per sample, as ADR-0004 6.9 gives them: 0.4-0.5 µs at
  32 rows, 27-53 µs single-threaded at 468 rows. At plan time the spring's projection costs about
  1-2 s per table and rate at 468 rows at 48 kHz with the engine's scalar code (an estimate, 5.4).
- **The audio path in double** (2026-12-07; PROGRESS open question 23).
- **ADR-0003, accepted on 2026-12-07:** Level 0 is bit-identical, Level 1 is the same equations
  rounded differently and lands only through the accuracy gate. A change of the discretization
  is neither (7.3). With your OK of the same day on its precision rows (ADR-0003 13, applied in
  160c4df): DESIGN.md L77 and L634 keep the Cortex-M7 build's precision a per-target choice until
  that target is measured, double preferred for consistency, and L523's mode tables store
  "float64 arrays".
- **Your approval** (2026-12-07): "approve as recommended", Q1-Q7 as recommended (1.3; section 11
  records each answer). With it everything 1.2 proposes is decided, and the hybrid stays Q2's
  fallback (11).

### 1.2 What this ADR proposes (approved 2026-12-07)

**The finding.** Pole matching fixes each mode's two poles. That leaves one free gain per mode,
and one gain makes the mode exact at one drive frequency, never two (3.2). Today's gain makes the
mode's mass line exact far above its resonance, relative to a trapezoidal mass (the ratio tends to
$u/\tan u$, the drive's own warp, which every trapezoidal element shares; 3.1). Below resonance its
static stiffness is $(\tan x/x)^2$ too high (×1.22 at 8 kHz, ×2.74 at 16 kHz and ×19.95 at the
cap, 0.45 fs, at 48 kHz); at its resonance its conductance, and the energy an impulse leaves in
it, are $\cos^2x$ of the physical values (0.75, 0.25 and 0.024 at the same points)
(`theory/out/p1_single_mode.txt` A; `engine/out/factors.txt`).

- **The rule (Q1).** Anchor each mode where its role drives it. Carry the static part exactly at
  the ports, through a Craig-Bampton constraint mode or a spring, and let the modes carry the
  resonance (`theory/derivation.txt` 7). Two anchors besides today's plain one, each one gain per
  mode that leaves every pole bit for bit:
  - **resonance** (the warping compensation: port and mic-velocity weights times
    $\sqrt{1 + (T\Omega_n/2)^2}$, `warp_compensate_port`'s factor, $1/\cos x_n$ in the lossless
    limit): the conductance, power and velocity at resonance exact in the lossless limit (with
    loss the peak ratio is $\sigma T/\tanh\sigma T$, 1 + 2.7·10⁻⁴ at the cap for loss factor 0.02;
    6.1); on the ports that drive modes at their resonances: the dampers' (decided), the strings'
    coupling to the bridge and the board's port and mic weights (approved, ADR-0004 Q9 and Q10;
    ADR-0004 writes this factor $1/\cos x_n$, its lossless limit, and Q1 amends that text to name
    the code's factor, 1.4);
  - **static** (a mass correction, $m' = m\omega_n^2/\Omega_n^2$): the static stiffness exact for
    any damping, and the physical stored energy at DC and at resonance; for modes driven far below
    resonance through an internal coupling (the strings' longitudinal modes).

  The synthetic role takes the bilinear design instead, which is not an anchor: it gives up
  exact poles (they are warped) for exact mass, damping and stiffness; for non-modal elements and,
  under Q6, heavily damped physical elements built from M6 on, those with two real poles
  (overdamped).
- **The board (Q2): the resonance anchor of ADR-0004 Q10 plus the MA-R+ spring.** ADR-0004 Q5's
  residual spring also carries the kept modes' static correction, projected onto its positive
  semidefinite part at plan time, so it stays passive; this amends ADR-0004 Q5. On the bare
  stand-in's 88 landing points, where this ADR measures ADR-0004 risk 7, it removes most of that
  error: C8's fundamental from −0.236 to −0.050 cent at 48 kHz, low partials within 0.006 cent,
  every partial within 0.072 cent, with the board's loss as Q10 alone gives it, within 0.8% of the
  continuous model at the partials (0.998-1.008 at 48 kHz, 0.993-1.008 at 44.1 kHz)
  (`theory/out/p4_bending_tails.txt` A). It is passive by construction and adds no run-time work
  on the board. In ADR-0004's design this spring, not the static anchor, is what ADR-0004 Q8
  needs in M3 (4.4).
- **The board's in-plane modes (ADR-0004 Q8).** ADR-0004 Q8's text expected the core ADR's static
  anchor for these modes, and ADR-0004's records say that its glue line waits for that anchor
  (1.4). In ADR-0004's design they need Q2's spring instead, not the static anchor: the membrane
  enters the generator's coupled table, so the in-plane modes' quasi-static hold on the bridge's
  foot is solved offline, in continuous time; the engine sees coupled modes at the landing points,
  resonance-anchored under ADR-0004 Q10, and Q2's spring makes their static compliance there
  exact wherever the projection does not bind. No mode of the coupled table takes the static
  anchor. If the membrane is ever carried as its own bank at the glue line, MA-R applies
  there: its spring is positive semidefinite on every glue-line port set tried, and it holds the
  composite fraction within 0.52% below 2 kHz at 48 kHz, the closest of the forms up to 4 kHz
  (`theory/out/p3_inplane.txt` D, `theory/out/p3b_psd.txt`; 4.4).
- **Longitudinal string modes (Q3): the static anchor.** Exact static residual tension where
  plain modes leave it 1.09-270 times too large at 48 kHz, over the 64 keys that keep a component
  (`review3/out/t1_longitudinal_keys.txt` A; p2's six keys in `theory/out/p2_longitudinal.txt` A).
  The bridge's along-string force $N(L)$ contains the Kirchhoff-Carrier term, which every run
  computes exactly from the transverse motion; the anchor sets the longitudinal modes' own part,
  $N_\text{dyn}$. What remains of its error is the inertia term, each component
  $(x_k/\tan x_k)^2$ of its value (4.7% low at C4's first), the passive limit with exact poles and
  an exact static term at the rate the components are designed at (3.7); it grows up the
  keyboard, where fewer components remain, nearer the cap. Complex error against a
  static-anchored reference at 4 fs (192 kHz) below 1 kHz at 48 kHz, one-way model, every key that
  keeps a component (A0-C6; from C#6 up none is below the cap): A0-G3 −54 to −24 dB; G#3-E4 −22 to
  −19 dB (C4 −22.2 dB, and −25.8 dB at 1-4 kHz: 8% and 5%); F4-C5 −16 to −8 dB; C#5-C6, one
  component each, −15 to −5 dB, that component's inertia ratio against the reference's, 18-57%
  (`review2/out/s2_longitudinal_keys_B.txt`; A0, C2 and C4 also in
  `review/out/r4_longitudinal_ndyn.txt`). So the test is set per key from the components (6.4).
  $N(L)$ hides this error: by 20 dB at C4 and 80 dB at C6 below 1 kHz (4.5). The accurate route for
  the treble is a higher design rate: longitudinal modes sub-stepped as ADR-0002 6.10's components
  (designed at $Kf_s$, the host's mode set) take C#5-C6's inertia error against the continuous
  components from 19-59% to 4.9-16% at $K = 2$ and 2.2-7.3% at $K = 3$ at 48 kHz (against the
  192 kHz reference, itself 1.2-4.1% off on these keys, from 18-57% to 3.7-13% and 1.0-3.3%; 4.5);
  Q3 gives the nonlinear-core ADR that route to weigh and measure first, and 6.4's test then takes
  its reference at 4 times the modes' design rate.
- **Other banks driven below resonance (Q4):** through ports, MA-R where its spring is positive
  semidefinite, else MA-R+; through an internal coupling, the static anchor. A bank that has no
  spring today gains one, with its run-time products (1.1).
- **The strings (Q5).** Their transverse modes take the resonance anchor at the dampers' ports
  (decided) and at the bridge coupling (approved). The hammer's contact port is plain today and
  gives each partial $\cos^2x$ of the energy it should (−1.25 dB at 8 kHz, −6 dB at 16 kHz at
  48 kHz; `theory/derivation.txt` 7.1): Q5 asked to approve the resonance anchor there as a
  direction, built after a check under the nonlinear contact, and you approved that direction on
  2026-12-07. Until then that port stays plain.
- **Heavily damped physical elements (Q6): the bilinear design.** The class is ADR-0001 2.3's:
  elements with a fast real pole, that is two real poles (overdamped, $c^2 > 4mk$). An element
  with an underdamped resonance, however damped, keeps pole matching with its role's anchor: the
  bilinear design would warp its frequency (−22 cents at 3 kHz and −59 at 5 kHz at 48 kHz),
  against T1 (4.7). A felt-like element of 2 g, 2000 kg/s and 2·10⁶ N/m is 10.4 times too mobile
  pole-matched at 48 kHz, and with the bilinear design 1.000 of the physical to 3 kHz and 0.999 at
  10 kHz (`theory/out/p1_single_mode.txt` G). This amends your decision of 2026-12-01 and ADR-0002
  Q6(c)'s "for synthetic elements only" for elements built from M6 on; the M2 lumped board keeps
  ADR-0001 2.3's design, as you accepted it then.
- **Tests by mobility (Q7)**, not only by poles: per mode, per bank against the continuous model
  with a closed-form bound for the static anchor (verified on grids, not proven), time stepping
  against the closed form, high-rate references anchored the same way and compared by complex
  error with thresholds set per key where the error is the passive limit's, T3 and a plan-time
  positive-semidefiniteness check (section 6).
- **Not a question:** the hybrid (the static anchor on the board's modes above the strings' cap),
  which would amend ADR-0004 Q10. It stays Q2's fallback: if the projection binds more on the
  coupled table than on the bare board, the numbers come back to you with it beside them (11).
- **Cost.** At run time the anchors cost nothing: the same kernels, the same bytes (measured: the
  board's step 0.996-0.998 of today's; `engine/out/cost.txt`). The board's spring is ADR-0004 Q5's,
  with the same products; a bank that gains a spring pays its one or two $H\times H$ products per
  sample (1.1). At plan time the static anchor's designs take +2.2 ns per mode (the bank build
  +0.4-0.5%); the MA-R+ spring at 468 rows took 29-39 ms with numpy's BLAS
  (`theory/out/p7_plan_time.txt`), a lower bound: with the engine's scalar code, about 1-2 s per
  table and rate at 48 kHz (an estimate from ADR-0004 6.8's 537 ms for $Y_H$; 5.4), paid again at
  every board morph step, which recomputes the spring (7.5).

### 1.3 Decisions for you (answered 2026-12-07)

You answered on 2026-12-07, "approve as recommended": every question approved as recommended.
Section 11 records each answer beside the question as asked. The hybrid was not a question: it
stays Q2's fallback (11).

| Q | What it asks | Changes the protected mode discretization? Amends approved text? | Recommendation | Answer (2026-12-07) |
| --- | --- | --- | --- | --- |
| Q1 | The rule: one exactness anchor (a gain) per physical mode role, the bilinear design for the synthetic role, the static part at the ports carried by a constraint mode or a spring; the resonance anchor's factor on port and mic-velocity weights is `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$; DESIGN.md L71, L123, L128 and L523, ADR-0001's notes and ADR-0002 5.4 as section 8 words them; the machinery lands in M3 as section 7 orders it, each activation re-baselining ADR-0003's golden digests and T20 in its own commit | Yes: this is the change. It amends ADR-0001 (accepted 2026-12-01), by notes on its header, 2.2, 2.3, 3.2, 3.3 and question 10 (8.4), and ADR-0002 5.4's anchors sentence (accepted 2026-12-05; 8.5). It amends ADR-0003 7.3 (accepted 2026-12-07): its digests and T20 change also through an approved discretization change, not only a gated Level-1 change. It amends ADR-0004 4.2 and Q10 (approved 2026-12-07), by notes: their written factor, $1/\cos x_n$ with $x_n = \pi f_n/f_s$, is the code's factor's lossless limit, and the code's factor is the one that holds with loss | Approve | Approved: the rule; the resonance anchor's factor `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, amending how ADR-0004 4.2 and Q10 write it; the amendments of ADR-0001, ADR-0002 5.4 and ADR-0003 7.3, applied at acceptance (8.6) |
| Q2 | Every board table (the stand-in's, ADR-0004's coupled table with the membrane, M10's FEM tables): ADR-0004 Q5's spring also carries the kept modes' static correction, projected to stay passive at plan time (MA-R+), with ADR-0004 Q10 as approved; the projection by an in-house plan-time eigensolver | Yes: the board's ports. It amends ADR-0004 Q5 (approved 2026-12-07): the spring's value, by notes on its 3.3 and Q5's answer, and the residual sentence ADR-0004 put in DESIGN.md L223; ADR-0004's records that Q8's in-plane modes wait for the static anchor: in its design they need this spring; and ADR-0002 5.4's anchors sentence (accepted 2026-12-05), its clause on the board's port spring (8.5) | Approve | Approved: the MA-R+ spring on every board table, amending ADR-0004 Q5; the projection by the in-house plan-time eigensolver; the hybrid stays its fallback |
| Q3 | The strings' longitudinal modes: the static anchor, when they are built (M8, the nonlinear-core ADR, which settles their boundary and any modes left plain, and weighs and measures sub-stepping them in the treble first) | Yes, from M8 | Approve | Approved: the static anchor for the strings' longitudinal modes from M8; the nonlinear-core ADR weighs and measures sub-stepping them in the treble first |
| Q4 | Other banks driven below resonance: MA-R where its spring is positive semidefinite, else MA-R+; the static anchor for internal couplings | Yes, as each is built | Approve | Approved |
| Q5 | The hammer's contact port: the resonance anchor, as a direction now, built only after a check under the nonlinear contact; until then it stays plain | Yes, when built | Approve the direction | The direction approved: the hammer's port stays plain until it is built, after a check under the nonlinear contact |
| Q6 | Heavily damped physical elements built from M6 on, those with two real poles (overdamped): the bilinear design; an underdamped resonance keeps pole matching; the M2 lumped board keeps ADR-0001 2.3's design | Yes, for those elements. It amends your decision of 2026-12-01 (ADR-0001 section 10, with sentences of a note on its 2.3) and ADR-0002 Q6(c) (accepted 2026-12-05: the bilinear design "for synthetic elements only") for later elements | Approve | Approved: the bilinear design for overdamped physical elements built from M6 on; the M2 lumped board keeps ADR-0001 2.3's design |
| Q7 | Tests by mobility and their DESIGN.md row, replacing the roadmap's 2 dB rms criterion | No (tests) | Approve | Approved: tests by mobility and the new DESIGN.md row, T22 |

### 1.4 What this ADR amends (applied at acceptance)

| Text | Amendment | Q | At acceptance (2026-12-07) |
| --- | --- | --- | --- |
| DESIGN.md L71 | The settled decision: anchors per role at plan time, the ports' static correction (exact where the projection does not bind), synthetic elements and heavily damped (overdamped) physical elements built from M6 on | Q1, Q2, Q6 | Applied |
| DESIGN.md L128 | The discretization's first bullet: the warp in numbers, the two anchors and the ports each serves, the synthetic role's design, the spring, the default role per table kind, tests by mobility | Q1-Q6 | Applied; seven lines since, L128-L134 |
| DESIGN.md L123 | A static-anchored mode runs with $m'_n$, computed at plan time; the table keeps $m_n$ | Q1 | Applied |
| DESIGN.md L523 | A `.bdsmt` table also stores each mode's role, one byte per mode; the arrays stay "float64 arrays", your choice of 2026-12-07 (ADR-0003 13; applied in 160c4df) | Q1 | Applied (L529 since) |
| DESIGN.md's test table | A new row after T21 (L580), the table's last row: ADR-0004's acceptance added no T row, so it takes the next number (T22) unless another accepted ADR numbers a row first | Q7 | Applied as T22 (L587 since) |
| ADR-0001 header, 2.2 (L161-163), 2.3 (L176-178, L194-198), 3.2 (L287), 3.3 (L337-340), section 10 (L1532-1533), question 10 (L1333-1335) | Appended paragraphs and sentences marked "Amended by ADR-0005" | Q1; Q6 for section 10's note, the header's mention of it and the second 2.3 note's sentences on heavily damped elements | Applied |
| ADR-0002 5.4 (L831-833) | "for synthetic, non-modal elements only (Q6(c))" gains "and, from M6 on, for heavily damped physical elements with two real poles (amended by ADR-0005 Q6)"; "Board, string and case modes keep pole matching" gains their anchors | Q1, Q2, Q6 | Applied |
| ADR-0002 1.2 (L74) | "heavily damped physical modes as in 2.3 (synthetic elements: Q6(c))" gains "(amended by ADR-0005 Q6: from M6 on, heavily damped physical elements with two real poles take the bilinear design)" | Q6 | Applied |
| ADR-0003 7.3 (L2198-2200 and L2227-2229) | The golden digests and T20 also change through an approved discretization change, alone in its own commit, accepted by its own tests, never together with a Level-1 change | Q1 | Applied |
| ADR-0004 4.2's factors for the board (L844-851) and Q10's answer (L3241-3242), by notes appended to them (Q10's text as asked stays, as ADR-0004 12 keeps every question's); 1.3's table (L294), Q10's proposal (L3211-3215) and 12's table (L2828) say what 4.2 says, so they keep their text and the two notes carry the amendment | The factor on port and mic-velocity weights is `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, $\Omega_n$ the pole design's mapped frequency; the written $1/\cos x_n$, $x_n = \pi f_n/f_s$, is its lossless limit. With loss the code's factor gives a peak conductance $\sigma T/\tanh\sigma T$ times the continuous one, and the written form misses that by more than the T22 row's 10⁻⁹ from 44-97 Hz up at loss factor 0.02 (3.3). The acceleration factor, ADR-0004's $x_n/\sin x_n$ ($x_{dn}/\sin x_{dn}$ here), stays as written | Q1 | Applied |
| ADR-0004 3.3 and Q5's answer, by notes appended to them (Q5's text as asked stays); DESIGN.md L223 as ADR-0004's acceptance applied it (on `milestone/m3` since 4951334) | The residual spring also carries the kept modes' static correction, projected; its form, run-time cost and place in the step are unchanged | Q2 | Applied |
| ADR-0004's records that Q8's in-plane modes, or its glue line, wait for the core ADR's static anchor or for this ADR's approval (the header, L32-34; the introduction, L167-169; 1.1, L221-223; 1.2, L249-253; 1.3's table, L292; 3.2, L634-635; Q8's row in 12's table, L2826; Q8's proposal, L3151-3157, and answer, L3170-3173; "Waiting for you", L3348-3350; 13.13's record of the acceptance, L3740-3743), and PROGRESS.md's record of the same in ADR-0004's entry ("Waiting for you", L99-101) | A note appended to Q8's answer, to ADR-0004's "Waiting for you" and to PROGRESS.md's: in ADR-0004's design the in-plane modes enter the coupled table, whose static part at the landing points Q2's spring makes exact wherever its plan-time projection does not bind (the plan reports the residual); no mode of that table takes the static anchor (4.4); with this ADR accepted, the glue line's work follows 7.1, step 5, once ADR-0004 Q5's residual spring and ADR-0004 Q1's landing-point ports exist (step 4). ADR-0004's other records keep their text, and its two notes carry the amendment. PROGRESS.md's status paragraph (L38-41), in which the glue line waits for this ADR's approval, is rewritten at acceptance (8.5) | Q2 | Applied: the three notes; PROGRESS.md's status paragraph rewritten |
| ADR-0004 risk 7 | A note appended: measured in ADR-0005 4.3 | — | Applied |
| PROGRESS.md open question 9 (settled 2026-12-01) | A note: heavily damped physical elements with two real poles built from M6 on take the bilinear design (Q6); the M2 board keeps ADR-0001 2.3's design; every table is tested by mobility (section 6, Q7's tests). The mass-corrected design the question names is this ADR's static anchor, for modes driven far below resonance through an internal coupling, not for heavily damped elements (Q1, as in ADR-0001 2.3's note, 8.4) | Q1, Q6, Q7 | Applied |
| The physics roadmap's 7.3 row for this ADR | Replaced by section 6 | Q7 | Replaced in the roadmap's revision 14 (gitignored) |
| Code comments that state the rule (`mode_design.hpp`, `modal_bank.hpp`, `warp_compensate_port` in `string_modes.hpp`) | With the machinery (8.5) | Q1 | Not yet: with the machinery (7.1, step 1) |

Section 8 gives the exact text, the roadmap's row apart: section 6 and its DESIGN.md row (6.6)
replace it. 8.6 records how each text was applied at acceptance.

---

## 2. Context

### 2.1 Why now

- **ADR-0004 Q8.** The membrane's in-plane modes hold the bridge's foot quasi-statically at low
  frequency, where a pole-matched mode is too stiff by $(\tan x/x)^2$ (×1.22 at 8 kHz and ×2.74 at
  16 kHz at 48 kHz). ADR-0004 therefore put this ADR before those modes enter a table, and left it
  to your approval of its own (ADR-0004 Q8).
- **The roadmap's section 6.** Which error matters depends on how a mode is driven: the
  conductance for modes driven at resonance, the static stiffness for modes driven below it. It
  named a research alternative, the static correction (mode acceleration), "better in principle;
  its passivity and exact energy balance in the port contract are not shown yet". Section 3.6
  shows both: the balance is exact for any spring, and passivity holds exactly when the spring is
  positive semidefinite, which a plan-time projection guarantees.
- **ADR-0001 2.3.** "A mass correction that restores the level, at the cost of moving the error
  into the mass-controlled band, would need its own ADR." This is that ADR (its static anchor).
- **ADR-0004 risk 7.** The compensated board's tails far below resonance, $(x/\sin x)^2$ too
  compliant, had an unmeasured effect on low partials' pitch. It is measured here (4.3).

### 2.2 What pole matching gets right and wrong

A pole-matched mode's poles are exact: its frequency and decay (ADR-0001 2.2; T1). Between and
beyond its poles it is the trapezoidal image of a warped prototype (3.1). With the modal mass and
plain weights (today), against the continuous mode (`theory/out/p1_single_mode.txt` A, closed forms,
lossless limit):

| Mode | Static compliance, $(x/\tan x)^2$: 44.1 / 48 / 96 kHz | Conductance at resonance and impulse energy, $\cos^2x$: 44.1 / 48 / 96 kHz |
| --- | --- | --- |
| 4 kHz | 0.946 / 0.955 / 0.989 | 0.921 / 0.933 / 0.983 |
| 8 kHz | 0.791 / 0.822 / 0.955 | 0.709 / 0.750 / 0.933 |
| 16 kHz | 0.275 / 0.366 / 0.822 | 0.175 / 0.250 / 0.750 |
| the cap, 0.45 fs | 0.050 at every rate | 0.024 at every rate |

- A mode at the cap sits at $x = 0.45\pi$ at every rate: its static stiffness is 20 times too
  large and its peak conductance 41 times too small whatever the rate (`theory/derivation.txt`
  2.3). The top of the band keeps its errors at every rate (`theory/derivation.txt` 9.1).
- Far above resonance the plain mode is right: its mass line is exact apart from the drive's own
  warp, $u/\tan u$, which every trapezoidal element shares (`theory/derivation.txt` 2.2, 1.3).
- With loss the picture holds; the dampers' fix and ADR-0004 Q9 and Q10 rest on the conductance
  row. ADR-0001 2.3's heavily damped modes are the same warp seen through a fast real pole: the M2
  lumped board 2.0-2.2% too mobile, a felt-like element about ten times (4.7).

### 2.3 What was run

- **Theory** (`theory/`): closed forms for one mode under each anchor, checked against the
  engine's coefficients (3.4·10⁻¹⁶), the update's state space (1.5·10⁻¹³), the engine's
  `discrete_mobility` formula (5.1·10⁻¹⁴) and time stepping (3.0·10⁻¹² of the peak)
  (`theory/out/p0_verify.txt` 1-3); the anchors and springs on three systems built from the
  engine's own data: the strings study's longitudinal modes (key table and model of
  `artifacts/physics-roadmap/strings/`), the stand-in's in-plane modes on the treble glue line, and
  the bare stand-in's bending modes at its 88 landing points (modes to 600 kHz); the energy
  balance per step; the plan time of the MA-R+ spring. Idealizations, stated where they act: the
  stand-in (Kirchhoff bending, smeared ribs; in-plane: shear-diaphragm edges, the board alone with
  the ribs' mass, the foot a line); weak coupling for the partials' pitch and loss; the
  longitudinal runs one-way; the bare board's landing points without the explicit bridge
  (`theory/INDEX.txt`).
- **Engine** (`engine/`): where the discretization lives (`engine/code_map.txt`); the static
  anchor and a per-mode role implemented in a scratch export, with 7 tests; the existing test
  suite under that machinery, under ADR-0004 Q9 and Q10, and under a stress test that anchors
  every mode statically; Craig-Bampton positivity over the 88 keys at 8-96 kHz; plan-time and
  run-time cost; whether the static correction can ride on ADR-0004 Q5's spring without a
  projection (`engine/INDEX.txt`, `engine/migration.txt`).
- **Review** (`review/`): the first review's checks, re-run on the theory's own models (copied,
  not imported, so their outputs stand): the resonance anchor's peak ratio with loss to 0.45 fs;
  the static anchor's per-mode ratio above and below the drive, lossless and lossy; the passive
  limit's two frames; the longitudinal components against their inertia limit; the static
  anchor's bank bound on all 88 landing points and the 20 glue-line elements; $N(L)$ against
  $N_\text{dyn}$ on the one-way runs; the gate partials' board loss (`review/INDEX.txt`).

---

## 3. Anchors: what one gain per mode can make exact

### 3.1 The mode against its prototype

Pole matching applies the trapezoidal rule to a mapped prototype
$\ddot q + 2\Sigma\dot q + \Omega^2q = u/m$ whose discrete poles land on
$e^{(-\sigma\pm i\omega_d)T}$ (ADR-0001 2.2). The discrete mobility is the prototype's continuous
mobility at the warped drive frequency $\hat\omega$ (`theory/derivation.txt` 1.2). For a lossless
mode the ratio of discrete to continuous mobility is real:

$$
R(u, x) = \frac{Y_d}{Y_c} = \frac{\tan u}{u}\,\frac{x^2 - u^2}{\tan^2x - \tan^2u}.
$$

Its limits (`theory/derivation.txt` 2.1-2.2):

- at the poles: exact, by construction;
- far below resonance ($u\to0$): $(x/\tan x)^2$, the static compliance, too stiff;
- at resonance ($u\to x$): $\cos^2x$, the peak conductance; the conductance's area, which is the
  energy a broadband effort or an impulse leaves in the mode, carries the same factor;
- far above resonance ($u \gg x$): $u/\tan u$, the drive's own warp, which an exact spring or mass
  discretized by the trapezoidal rule has too ($\tan u/u$ for a spring: 1.0014, 1.024, 1.103 and
  1.654 at 1, 4, 8 and 16 kHz at 48 kHz; `theory/out/p1_single_mode.txt` H).

$R$ falls monotonically in $u$ below resonance (`theory/out/p1_single_mode.txt` D: no violation on
a 400 × 4000 grid).

### 3.2 An anchor is one gain per mode

An anchor is one positive gain $g$ per mode on its admittance (on $w^2/m$). It can be written two
ways, which are one system (`theory/derivation.txt` 3.1; `engine/out/test_mode_anchor.txt`
[forms]: $Y_0$ equal to 5.8·10⁻¹⁷, flows to 7.9·10⁻¹⁵ of their peak, energy to 1.5·10⁻¹⁴ over
4800 steps):

- a mass, $m' = m/g$;
- or every weight of the mode times $\sqrt g$.

What it keeps:

- **The poles, bit for bit.** $c_q = p/T$ and $\delta = s - p$ (and $c_v$) depend on $s$ and $p$
  only; the mass enters only $y_0 = T(4 - 2s + p)/(4m)$ and the energy's coefficients (ADR-0001
  2.2). Through `bdsmcore.design_resonant_mode`, $c_q$ and $\delta$ came out bitwise equal in 1080 of
  1080 designs (`theory/out/p0_verify.txt` 5); in the engine's scratch implementation $c_q$,
  $\delta$, $c_v$ and the discrete polynomial were bit-identical over 964 designs per rate at 44.1,
  48 and 96 kHz (`engine/out/test_mode_anchor.txt` [design]).
- **Passivity.** $Y_0 = \sum g\,ww^\mathsf T y_0$ stays a Gram matrix with positive weights, and the
  stored energy uses $m' > 0$ (`theory/derivation.txt` 3.1).
- **T3's exact balance** (3.5).

**One gain, one exact frequency.** Exactness at DC needs $g = \Omega_n^2/\omega_n^2$,
$(\tan x_n/x_n)^2$ in the lossless limit; at resonance it needs $g = 1 + (T\Omega_n/2)^2$,
$1/\cos^2x_n$ in the lossless limit. They agree only at $x_n = 0$. So a mode carries one anchor, and
the choice is the mode's role (`theory/derivation.txt` 3.2; `engine/code_map.txt` 1).

### 3.3 The three anchors: plain, static, resonance

Every anchor keeps the poles bit for bit; each makes the mode's level exact at one place, in the
lossless limit (`theory/derivation.txt` 3.2; values at 48 kHz from `theory/out/p1_single_mode.txt`
A). Each gain is defined by the mapped frequency $\Omega$ the pole design realizes (notation);
its form in $x$ is its lossless limit. With loss the static anchor's static stiffness stays exact
(for any damping: $m'\Omega^2 = k$), and the resonance anchor's peak conductance is
$\sigma T/\tanh\sigma T$ times the continuous mode's, 1 + 2.7·10⁻⁴ at the cap for loss factor
0.02 at every rate (6.1; `review/out/r1_single_mode.txt` A):

| Anchor | Gain $g$ (lossless limit) | Written as | Level exact at | Static compliance | Peak conductance and impulse energy | Mass line far above resonance, against a trapezoidal mass |
| --- | --- | --- | --- | --- | --- | --- |
| plain (today) | 1 | modal mass, plain weights | far above resonance, relative to a trapezoidal mass | $(x/\tan x)^2$ | $\cos^2x$ | exact |
| static | $\Omega_n^2/\omega_n^2$ ($(\tan x/x)^2$) | mass $m' = m\omega_n^2/\Omega_n^2$ ($m(x/\tan x)^2$) | DC | 1 | $(\sin x/x)^2$ | $(\tan x/x)^2$ too mobile |
| resonance | $1 + (T\Omega_n/2)^2$ ($1/\cos^2x$) | weights $w\sqrt{1 + (T\Omega_n/2)^2}$ ($w/\cos x$) | resonance | $(x/\sin x)^2$ | 1 | $1/\cos^2x$ too mobile |

| At 48 kHz | 4 kHz | 8 kHz | 16 kHz | the cap |
| --- | --- | --- | --- | --- |
| static anchor: peak conductance | 0.977 | 0.912 | 0.684 | 0.488 |
| resonance anchor: static compliance | 1.023 | 1.097 | 1.462 | 2.049 |
| static anchor: mass line (too mobile by) | 1.048 | 1.216 | 2.736 | 19.95 |
| resonance anchor: mass line (too mobile by) | 1.072 | 1.333 | 4.000 | 40.86 |

- The resonance anchor is the warping compensation: `warp_compensate_port`'s factor
  $\sqrt{1 + (T\Omega_n/2)^2}$ on port weights and on a mic's velocity weights, with $\Omega_n$ the
  pole design's $\sqrt{\text{stiffness}/\text{mass}}$ (`string_modes.hpp:155-171`). It equals
  $1/\cos x_n$ only in the lossless limit, which is how ADR-0004 4.2 and Q10 write it, as the
  dampers' rule, with ADR-0004's $x_n = \pi f_n/f_s$ ($x_{dn}$ here). With loss the forms differ,
  and only the code's gives the peak ratio $\sigma T/\tanh\sigma T$ exactly: at 48 kHz and loss
  factor 0.02, $1/\cos^2(\omega_nT/2)$ is 1 + 2.5·10⁻⁹ of the code's gain at 1 kHz, 1 + 1.2·10⁻⁵
  at 8 kHz and 1 + 8.7·10⁻³ at the cap (1 + 1.2·10⁻³ at 8 kHz for loss factor 0.2), and ADR-0004's
  $1/\cos^2x_{dn}$ is 1 − 4.3·10⁻⁷, 1 − 1.8·10⁻⁵ and 1 + 7.8·10⁻³ of it. Weights divided by
  $\cos(\omega_nT/2)$ would make the peak ratio 1 + 8.9·10⁻³ at the cap, not 1 + 2.7·10⁻⁴, and
  miss 6.1's 10⁻⁹ from 0.7-0.8 kHz up at 44.1 and 48 kHz; weights divided by $\cos x_{dn}$, as
  ADR-0004 writes them, 1 + 8.0·10⁻³ at the cap, missing the 10⁻⁹ from 44-97 Hz up (30-193 Hz
  over loss factors 0.01-0.03) (`review2/out/s1_single_mode.txt` A,
  `review3/out/t1_longitudinal_keys.txt` D; the engine's factor from `bdsmcore` equals the library's
  exactly). So Q1 amends ADR-0004 4.2 and Q10 to name the code's factor (1.4, 8.5). A weight read
  through an acceleration (a string's coupling to its bridge, ADR-0004 Q9; a mic's acceleration
  term, ADR-0004 Q10) takes $x_{dn}/\sin x_{dn}$, as ADR-0004 words it (ADR-0004 4.2; notation).
- An example between the limits: an 8 kHz mode at 48 kHz driven at 12 kHz is −3.68 dB off plain,
  −1.98 dB static and −1.18 dB resonance-anchored (`theory/out/p1_single_mode.txt` B).

### 3.4 Between DC and the pole: error bounds

For one mode above the drive, $x > u$ (`theory/derivation.txt` 3.3;
`theory/out/p1_single_mode.txt` C-E):

- **Static anchor:** its ratio lies in $[(\sin u/u)^2, 1]$. Its error is bounded by
  $1 - (\sin u/u)^2$, which depends on the drive frequency alone; the mode sitting at the drive
  frequency reaches it, and modes further above do better. To leading order
  $\ln R_S = u^2(1/3 + \cot^2x - 1/x^2)$.
- **Resonance anchor:** its ratio lies in $[1, (x/\sin x)^2]$. Its error is set by the mode, not
  the drive, and persists down to DC: up to +105% for the modes near the cap.
- **Plain:** its ratio lies in $[\cos^2x, (x/\tan x)^2]$, also set by the mode: down to −95%.

Worst error over every mode above a drive frequency, % (`theory/out/p1_single_mode.txt` C; MA and
MA-R here are one mode with its static part made exact, 3.6):

| Drive | Static anchor's bound $1 - (\sin u/u)^2$: 44.1 / 48 / 96 kHz | At 48 kHz: plain / resonance / MA / MA-R |
| --- | --- | --- |
| 100 Hz | 0.002 / 0.001 / 0.000 | 95.0 / 104.9 / 0.004 / 0.001 |
| 1 kHz | 0.17 / 0.14 / 0.036 | 95.0 / 104.8 / 0.43 / 0.051 |
| 4 kHz | 2.7 / 2.3 / 0.57 | 95.0 / 102.9 / 6.7 / 0.82 |
| 8 kHz | 10.4 / 8.8 / 2.3 | 95.2 / 96.6 / 25.0 / 3.3 |
| 16 kHz | 36 / 32 / 8.8 | 96.0 / 65.4 / 75.0 / 12.9 |

So for a mode driven well below its resonance, the static anchor's error depends only on how high
the drive is; plain and resonance carry their mode's full static error at any drive.

**For a bank the single-mode bound does not carry over** (`review/out/r1_single_mode.txt` B,
`r2_landing_bound.txt`, `r3_glueline_bound.txt`; `review3/out/t2_transfer_bound.txt`;
`theory/derivation.txt` 10.1, and 12.3 for the entry form below, which supersedes 10.1's signed
spring term):

- *Modes below the drive.* Their static-anchored ratio lies in $[u/\tan u, (\sin u/u)^2]$, below
  the interval of the modes above the drive (it tends to $u/\tan u$ for modes far below the
  drive). So every kept mode's ratio lies in $[u/\tan u, 1]$ (lossless, checked on a grid of
  drives and modes to 0.45 fs).
- *Cancellation.* Contributions of modes below and above the drive have opposite signs, so the
  bank's total is smaller than the sum of its parts' moduli: $\sum|Y_{c,n}|/|\sum Y_{c,n}|$ is
  about 3-4 at the worst points on the landing points, up to 7-10 at C8. Per-mode errors then grow
  relative to the total.
- *Measured.* On p4's landing-point model the static form exceeds a relative bound of
  $1 - (\sin u/u)^2$ at the band's top plus the spring's drive warp in 845 of 2200 (point, band)
  pairs at 48 kHz (898 at 44.1 kHz, 442 at 96 kHz); for example C6 at 48 kHz, 3.26% against 2.85%
  in the 4 kHz band and 8.9% against 6.9% at 6.3 kHz, and C4, 13.9% against 11.0% at 8 kHz. On
  p3's glue line it does in 57 of 500 (element, band) pairs at 48 kHz, from the 250 Hz band up,
  the first that holds an in-plane mode (C4's 4 mm normal element 0.0201% against 0.0147%); at
  96 kHz also at 63-100 Hz on the 15 mm elements, where the modes' loss term below dominates.
- *What holds: a bound on the absolute error, mode by mode.* Lossless,
  $|Y_{d,n} - Y_{c,n}| \le (1 - u/\tan u)\,|Y_{c,n}|$. With loss the mode's dashpot adds a term
  first order in $u$: the static anchor's realized damping is $(x/\sin x)^2$ times the physical
  one (its mass is $m'$, its decay exact), so far below resonance its loss angle is too large. The
  per-mode bound becomes $1 - u/\tan u + \sigma T\,u\,(1/\sin^2x - 1/x^2)$: on a grid of modes to
  0.45 fs and drives at 44.1, 48 and 96 kHz (500 modes, 4000 drives and 2001 more around each
  resonance), for loss factors 10⁻⁴ to 1.5, the error stays at most 0.999999883 times it, at the
  grid's corner (the lowest mode under the highest drive, where the lossless part is tight), and
  further below 1 as the loss grows (0.99909 at 1.5); lossless, on a 1500 × 1500 grid, at most
  0.99999995 times $1 - u/\tan u$ (`review/out/r1_single_mode.txt` B,
  `review2/out/s1_single_mode.txt` C). Without the loss term it reaches 2.3-441 times the lossless
  bound far below a mode near the cap. The per-mode bound is a closed form verified on these grids,
  not proven (11, unresolved). Summed over a bank with a spring $C$, entry by entry: mode $n$
  contributes $w_{in}w_{jn}\,y_{c,n}$ to the entry $(i, j)$ of the mobility matrix, $y_{c,n}$ its
  mobility per unit weight, and the spring $C_{ij}$, which can be negative off the diagonal. By
  the triangle inequality and the spring's exact warp
  ($|i\hat\omega C_{ij} - i\omega C_{ij}| = (\tan u/u - 1)\,\omega\,|C_{ij}|$):

  $$
  |Y_{d,ij} - Y_{c,ij}| \le \sum_n \Big[1 - \frac{u}{\tan u} + \sigma_nT\,u\Big(\frac{1}{\sin^2x_n} - \frac{1}{x_n^2}\Big)\Big]\,|w_{in}w_{jn}|\,|y_{c,n}| + \Big(\frac{\tan u}{u} - 1\Big)\,\omega\,|C_{ij}|,
  $$

  at every frequency up to 0.45 fs and every port pair, against the kept modes' continuous
  mobilities plus $C$ as a continuous spring, wherever every mode's loss factor lies in the
  verified range. At a driving point $|w_{in}w_{jn}| = w_{in}^2$ and $|C_{ii}| = C_{ii}$. The worst
  ratio of the error to it is 0.867 at the 88 landing points as driving points (63 Hz-16 kHz,
  44.1-96 kHz) and 0.897 on their 3828 transfer pairs; 0.897 at the 20 glue-line elements and 0.924
  on their 190 pairs (`review3/out/t2_transfer_bound.txt`, whose driving points reproduce r2's and
  r3's). Against the full continuous models (every mode dynamically, driving points only) it is
  0.868 and 0.907 (`review/out/r2_landing_bound.txt`, `r3_glueline_bound.txt`). About half the
  transfer pairs have $C_{ij} < 0$; with $C_{ij}$ signed instead of $|C_{ij}|$ the bound fails a
  correct bank on 5 glue-line pairs at 44.1 kHz, by up to 1.99 times (t2). Without the loss term it
  fails on the glue line at 63 Hz: 1.80 times at 48 kHz and 3.13 at 96 kHz against the same modal
  model (1.96 at 96 kHz against the full one; r3).

### 3.5 Energy and T3

- **The balance stays exact.** ADR-0001 2.3's identity $H^+ - H = Tu\bar v - T\,2\Sigma m'\bar v^2$
  holds term by term with $m'$ in place of $m$; the weights enter only $u$ and the port flows. A
  trapezoidal spring with state $e_s$ stores $\tfrac12e_s^\mathsf TCe_s$ and balances exactly for any
  symmetric $C$ (`theory/derivation.txt` 6.1). Measured per step in double: 3·10⁻¹⁶ to 2.0·10⁻¹⁵ of
  the stored energy for every anchor, the MA and MA-R+ springs and a rigid two-bank junction, at
  44.1, 48 and 96 kHz (`theory/out/p0_verify.txt` 4, `theory/out/p5_energy.txt` 1); 1.2·10⁻¹⁵ on a
  mixed bank in the engine's scratch implementation (`engine/out/test_mode_anchor.txt` [energy]).
  T3 asks 10⁻⁹.
- **What the audited energy is.** The audit uses the discrete system's energy (ADR-0001 2.3). One
  mode's stored energy against the physical energy of the same situation
  (`theory/out/p5_energy.txt` 2; `theory/derivation.txt` 6.2):

  | Anchor | A static force held | Ringing freely, per sampled amplitude | A 16 kHz mode at 48 kHz |
  | --- | --- | --- | --- |
  | plain | $(x/\tan x)^2$ | $(\tan x/x)^2$ | 0.366 / 2.736 |
  | static | 1 | 1 | 1.000 / 1.000 |
  | resonance | $(x/\sin x)^2$ | $(\sin x/x)^2$ | 1.462 / 0.684 |

  The static anchor's potential energy uses the physical stiffness ($m'\Omega^2 = k$), so the
  audited energy of a mass-corrected mode is the physical energy at DC and at its resonance. Its
  error is kinetic, off resonance: far above its pole it stores $\tfrac12m'v^2$.
- **What the audit cannot see.** An indefinite spring balances exactly too: residual 6.7·10⁻¹⁶ of
  the largest $|H|$ while $H$ reached −1.0·10⁻⁶ J (`theory/out/p5_energy.txt` 3). T3 cannot detect
  a non-passive element, nor a wrong or doubled anchor, whose energy also balances
  (`engine/text_changes.txt` F, L651). So the spring's positive semidefiniteness is enforced at
  plan time (3.6), and anchors are tested by mobility (section 6).

### 3.6 The static correction at the ports (mode acceleration)

Keep the modes, with any gains $g_n$, and put on the ports one trapezoidal spring that carries the
exact static compliance minus the kept discrete modes' own (`theory/derivation.txt` 5.1):

$$
C_\text{spring} = C_\text{exact} - \sum_\text{kept}\frac{g_n\,w_nw_n^\mathsf T}{m_n\Omega_n^2}
= C_\text{res} + \sum_\text{kept}\Big(\frac1{k_n} - \frac{g_n}{m_n\Omega_n^2}\Big)w_nw_n^\mathsf T,
$$

with $C_\text{res} = \sum_\text{omitted} ww^\mathsf T/k$, ADR-0004 3.3's residual compliance
(ADR-0004 Q5).
This is the element ADR-0004 Q5 already adds; only its value changes, at plan time. The ports'
static compliance is then exact at every port pair, whatever the gains. This is the mode
acceleration method of structural dynamics in port form. Three forms:

- **MA** (plain modes): every kept term is $(1 - (x/\tan x)^2)/k > 0$, so the spring is positive
  semidefinite for any port set: passive, exact static compliance, peak conductance still
  $\cos^2x$.
- **MA-R** (resonance-anchored modes): exact poles, exact static compliance and exact peak
  conductance (in the lossless limit, 3.3) at once. Below resonance its dynamic term is
  $(x/\sin x)^2$ times the static anchor's, closer to the continuous one
  (`theory/out/p1_single_mode.txt` F), so it is the most accurate form below the pole for one
  mode (3.4's table). Its kept terms $(1 - (x/\sin x)^2)/k$ are negative: it is passive if and
  only if the whole spring is positive semidefinite.
- **MA-R+** (passive): MA-R's spring projected onto its positive semidefinite part (its negative
  eigenvalues set to zero). Passive by construction; exact wherever the projection does not bind;
  where it binds, the static compliance is exact except in the projected directions.

Whether the omitted modes cover the kept modes' overshoot depends on how much of the ports' static
compliance they hold (`theory/out/p3_inplane.txt` C, `theory/out/p3b_psd.txt`,
`theory/out/p4_bending_tails.txt` B):

| Ports | Omitted modes' share of the static compliance, 48 kHz | MA-R spring, smallest / largest eigenvalue (negative ones), 44.1 / 48 / 96 kHz | MA-R+ static compliance / exact |
| --- | --- | --- | --- |
| 10 in-plane elements on the glue line, C4-C8, 15 mm | 0.19 | +0.25 / +0.25 / +0.29 (none) | exact: no projection |
| the same, 4 mm | 0.32 | +0.28 / +0.28 / +0.29 (none) | exact: no projection |
| 132 in-plane ports: 66 treble keys' 15 mm elements, both directions, 14.5 mm apart | 0.19 | +0.023 / +0.046 / +0.052 (none) | exact: no projection |
| 128 in-plane ports: 64 consecutive 4 mm elements around C5, both directions | 0.32 | +0.067 / +0.073 / +0.079 (none) | exact: no projection |
| 88 bending landing points, bare stand-in, vertical | 0.001 | −0.56 (26) / −0.55 (27) / −0.32 (26) | 1.00000-1.00078 / 1.00000-1.00062 / 1.00000-1.00025 |

- On the landing points the kept modes near the cap have longer wavelengths than the omitted
  ones, so a smooth combination of neighbouring points sees their overshoot and hardly any omitted
  compliance (`theory/derivation.txt` 5.4). After the projection the worst direction's static
  error is 4.3·10⁻⁵, 3.8·10⁻⁵ and 1.1·10⁻⁵ of the exact compliance's largest eigenvalue at 44.1, 48
  and 96 kHz (`theory/out/p4_bending_tails.txt` B).
- The engine study's count of the same landing-point spring, without the power-law tail beyond
  600 kHz (which makes $C_\text{res}$ smaller), is 29, 30 and 36 negative eigenvalues of 88; on
  today's 32 segment ports, 16 of 32 at every rate (`engine/out/static_correction.txt`). Both
  studies agree: unprojected, the static correction under ADR-0004 Q10 is not passive on bending
  ports; on in-plane glue-line ports it is.
- With plain weights the same correction, $C_\text{res}$ plus the kept modes' deficit (MA), is
  positive definite on both port sets (`engine/out/static_correction.txt`).

### 3.7 What no passive form can do

Notation here: a passive section with the exact poles is
$Y = r_n\tilde s/(\tilde s^2 + \Omega^2) + C_\infty\tilde s$, with $r_n$ the mode's residue (one over
a mass, $g/m$) and $C_\infty$ a series compliance, both $\ge 0$ for passivity; $\tilde s$ is the
trapezoidal rule's frequency variable ($i\hat\omega$ on the unit circle).

- **Per mode, the static correction needs a negative spring.** Static exactness with the
  resonance gain, $r_n = 1/(m\cos^2x)$, needs $C_\infty = (1/k)(1 - (x/\sin x)^2) < 0$, a negative
  compliance, which no passive one-port has (Foster's reactance theorem). Over a bank the omitted
  modes must cover the kept modes' overshoot in every port direction (3.6)
  (`theory/derivation.txt` 5.3, which writes $k_n$ and $k_\infty$ for $r_n$ and $C_\infty$).
- **With exact poles and an exact static term, the low-frequency inertia cannot be exact too.**
  The exact static term fixes $r_n/\Omega^2 + C_\infty = 1/k$. Matching the continuous mode's
  inertia term as well needs a negative $C_\infty$ in either frame the engine reads
  (`review/out/r1_single_mode.txt` C; `theory/derivation.txt` 10.5):
  - in the displacement frame (step-mean displacement per step-mean force, the frame of a
    longitudinal mode's force on the bridge, $N_k$), $C_\infty = (1/k)(1 - \tan^2x/x^2) \approx
    -(2x^2/3)/k$;
  - in the mobility frame (step-mean flow per step-mean effort, the port contract's),
    $C_\infty = (1/k)(1 - \tan^2x/x^2 + \tan^2x/3) \approx -(x^2/3)/k$ (`theory/derivation.txt`
    5.6).

  In both frames the inertia term grows with $r_n$ and stays below the continuous one, so the best
  passive choice is $C_\infty = 0$, $r_n = \Omega^2/k$: the static anchor. Its inertia coefficient
  is $(x/\tan x)^2$ of the physical one in the displacement frame (4.7% low at C4's first
  longitudinal mode at 48 kHz) and $(x/\tan x)^2 + x^2/3$ in the mobility frame (2.3% low). That
  is the passive limit with exact poles and an exact static term. The bilinear design, exact in
  $k$ and $m$, warps the poles instead: C4's first longitudinal mode at 48 kHz moves from 4071 to
  3979 Hz, −40 cents (`theory/derivation.txt` 5.6).
- **Driven by the physical inertia instead** (accurate to $O(u^2)$ in the inertia term), mode
  acceleration's kinetic energy $\begin{bmatrix}m' & m\\ m & m\end{bmatrix}$ is indefinite
  ($m' < m$): not passive. It is shown for scale only (4.5; `theory/derivation.txt` 5.6).

---

## 4. The rule: an anchor per mode role

### 4.1 The roles

The rule (`theory/derivation.txt` 7): **anchor each mode where its role drives it; carry the static
part exactly at the ports, through a constraint mode (Craig-Bampton) or a spring, and let the modes
carry the resonance.**

| Modes | How they are driven | Anchor, or the synthetic role's design | Static part at the ports | Where decided |
| --- | --- | --- | --- | --- |
| The strings' transverse modes | at their resonances: hammer, bridge, dampers | resonance at the dampers' ports and at the bridge coupling; the hammer's contact port plain until Q5's check | exact through the Craig-Bampton constraint mode | dampers 2026-12-06; bridge coupling ADR-0004 Q9; hammer port Q5 (4.2) |
| Board modes: bending, and the coupled table's (bridge, membrane) | at resonance by the partials; below it by their tails | resonance on every port and mic weight (ADR-0004 Q10); since 2026-12-23 static at the ports above 16 kHz, where no partial is (4.3) | MA-R+ spring at the ports | Q2 (4.3, 4.4) |
| A bank driven below resonance through ports (a membrane carried as its own bank at the glue line) | below resonance | resonance with MA-R where its spring is positive semidefinite, else MA-R+; or static | a spring (new for such a bank) | Q4 (4.4, 4.6) |
| The strings' longitudinal modes; plates' in-plane modes in the nonlinear core | below resonance, through an internal (strain) coupling | static | none needed: the coupling is internal | Q3, Q4 (4.5, 4.6) |
| Cavity modes kept to 0.45 fs | below resonance by low board modes; at resonance in coupled body-cavity modes | resonance with MA-R+ | a spring, if the air ADR adds one | Q4; the air ADR applies it (4.6) |
| Synthetic elements: residual and MA springs, ADR-0002's high-band elements while they remain | — | bilinear design (not an anchor: poles warped) | exact by construction | ADR-0002 Q6; Q1 |
| Heavily damped physical elements built from M6 on: two real poles (overdamped, $c^2 > 4mk$) | broadband | bilinear design (not an anchor: poles warped) | exact | Q6 (4.7) |
| A physical element with an underdamped resonance, however damped | as its role says | pole matching with its role's anchor (the bilinear design would warp its frequency) | as its role says | Q6 (4.7) |
| The M2 lumped board | broadband (heavily damped) | plain pole matching (ADR-0001 2.3), 2.0-2.2% too mobile | — | accepted 2026-12-01 (ADR-0001 section 10); kept by Q6 |
| Hammers (rigid bodies) | — | none: $\Omega = \Sigma = 0$ is exact relative to a trapezoidal mass (its mobility carries the drive's own warp, $u/\tan u$: 0.907 at 8 kHz at 48 kHz) | — | — |
| Case modes and their contact ports | struck by the action's impactors | plain until M10's case table names their roles (today's case bank is a placeholder; its ports are not analysed here) | — | M10 |
| Bores (M9: fitted pole-residue pairs), and any table whose modes overlap | at resonance (reed) and quasi-statically | *together* (2026-12-23, ADR-0015 section 5): all levels, a resistance and an inertance are fitted once to the table, none negative; the poles stay bit for bit | exact: held in the fit | ADR-0015, your answer to its question 2 |

A mode carries one anchor. ADR-0004 Q10's factors apply to resonance-role modes; a static-role
mode keeps plain weights. A mode given both would be $1/\cos^2x$ too compliant statically and
$(\tan x/x)^2$ too conductive at resonance (`engine/migration.txt` 4).

### 4.2 The strings' transverse modes (Q5)

- **Resonance, at the ports decided or approved.** The dampers' ports carry it (decided
  2026-12-06); the bridge coupling carries it once ADR-0004 Q9 is built. The hammer's contact port,
  which also drives them at resonance, is Q5's: plain until its check (below).
- **Their static part at the bridge is already exact.** A Craig-Bampton string's constraint mode
  carries the static boundary response ($K_{bb} = T/L$, ADR-0001 3.1) and the fixed-interface modes
  are driven by the boundary's acceleration, so Q9's $x_{dn}/\sin x_{dn}$ on $M_{qb,n}$ leaves the
  string's static stiffness at the bridge exact (`theory/derivation.txt` 5.6). Craig-Bampton is the
  passive form of the static correction for a boundary.
- **The static anchor is not for these modes.** It would keep $(\sin x/x)^2$ of their conductance
  at resonance (0.684 at 16 kHz at 48 kHz), and it makes the strings' Craig-Bampton mass matrix
  indefinite on 10, 1 and 0 of 88 keys at 44.1, 48 and 96 kHz, 74 at 22.05 kHz
  (`engine/out/schur.txt`).
- **The hammer's contact port is plain today.** An impulsive force leaves each partial $\cos^2x$ of
  the energy it should: 0.996, 0.93, 0.75 and 0.25 at 1, 4, 8 and 16 kHz at 48 kHz, that is −0.02,
  −0.3, −1.25 and −6 dB per partial (`theory/derivation.txt` 7.1; `theory/out/p1_single_mode.txt`
  A). A force spectrum smooth across a partial's bandwidth, as a contact of a few milliseconds
  gives, delivers the same factor (the conductance's area, 3.1). With the dampers' ports and the
  bridge coupling (Q9) compensated and the hammer's port plain, the string carries different
  anchors at different ports: a partial rings, decays and loads the bridge as the continuous string
  does, but starts with $\cos^2x_n$ of its energy. (In general a transfer between two ports whose
  weights carry different factors $a_p$ and $a_q$ takes $a_pa_q$, exact at DC only if
  $a_pa_q = (\tan x/x)^2$ and at resonance only if $a_pa_q = 1/\cos^2x$: derived.) The resonance
  anchor at the hammer port restores the energy and makes the string single-role. But the contact is
  nonlinear, and its force and duration depend on the string's mobility at the contact, which the
  anchor changes. So Q5 asked to approve the direction now and to build it only after a check under
  the nonlinear contact (contact force and duration, T7, and the partials' levels against a
  converged reference with the same anchor), in the strings ADR or the hammer ADR; you approved
  that direction on 2026-12-07.

### 4.3 Board tables: the resonance anchor and the MA-R+ spring (Q2)

ADR-0004 Q10 (approved) gives each board mode its continuous conductance, power and velocity at
resonance, in the lossless limit (with the board's loss factor, within $\sigma T/\tanh\sigma T$,
1 + 2.7·10⁻⁴ at the cap; 6.1). Its price is in the tails far below resonance: each compensated
mode is $(x/\sin x)^2$ too compliant there (1.46 at 16 kHz, 2.05 at the cap, at 48 kHz). ADR-0004
left their effect on low partials' pitch unmeasured (its risk 7). Measured here on the bare
stand-in's 88 landing points (modes to 600 kHz, the omitted ones in the residual; weak coupling;
no explicit bridge), the pitch error of each partial against the continuous board, cents, 48 kHz
(`theory/out/p4_bending_tails.txt` A; `theory/derivation.txt` 7.3):

| Partial | plain | static | resonance (Q10) | MA-R+ (Q2) | hyb+ (Q2's fallback) |
| --- | --- | --- | --- | --- | --- |
| C2 n=1, 65 Hz | +0.023 | 0.000 | −0.015 | −0.000 | −0.000 |
| C4 n=1, 262 Hz | +0.032 | +0.001 | −0.019 | −0.000 | +0.000 |
| C6 n=1, 1.05 kHz | +0.092 | −0.001 | −0.060 | −0.019 | −0.009 |
| C7 n=1, 2.09 kHz | +0.174 | +0.002 | −0.107 | −0.038 | −0.017 |
| C8 n=1, 4.19 kHz | +0.502 | +0.046 | −0.236 | −0.050 | −0.013 |
| C8 n=3, 13.5 kHz | +0.122 | −0.135 | −0.356 | −0.069 | +0.020 |
| Every partial of the table, worst, 44.1 / 48 / 96 kHz | 0.556 / 0.502 / 0.224 | 0.197 / 0.135 / 0.014 | 0.420 / 0.356 / 0.142 | 0.101 / 0.072 / 0.021 | 0.032 / 0.037 / 0.027 |
| Board-loss term against the continuous, range over the table, 48 kHz | 0.262-1.000 | 0.689-1.000 | 0.998-1.008 | 0.998-1.008 | 0.927-1.003 |

(The worst rows and the loss ranges are over the table's 51 partials on eight keys, A0 and
C2-C8, computed from `theory/out/p4_bending_tails.json` A. The loss range at 44.1 kHz: plain
0.186-1.000, static 0.638-1.000, resonance and MA-R+ 0.993-1.008, hyb+ 0.912-1.003.)

- **Risk 7, measured.** The compensated tails lower the low partials (n ≤ 5, A0-C5) by a nearly
  constant 0.009-0.034 cent at 48 kHz (plain raises them by 0.015-0.060) and the treble by up to
  0.24-0.36 cent (0.26-0.42 at 44.1 kHz, 0.12-0.14 at 96 kHz) (`theory/derivation.txt` 7.3).
- **MA-R+ removes most of it.** At most 0.006 cent on those low partials and 0.072 cent anywhere at
  48 kHz (0.101 at 44.1 kHz, 0.021 at 96 kHz), with the board's loss as Q10 alone gives it,
  0.998-1.008 of the continuous model at 48 kHz (0.993-1.008 at 44.1 kHz). MA-R itself, not
  passive here, would leave 0.015, 0.012 and 0.002 cent; the projection costs the difference.
- **The static anchor** keeps the pitch within 0.135 cent but takes the treble's loss to the board
  down to 0.77 at C8's third partial, a partial ADR-0004 Q6's gate covers (±5%), and to 0.69-0.72
  at the strings' top kept partials (15.0-15.8 kHz on C3-C7), which that gate does not render (its
  keys are C5, F#5, C6, C7 and C8, partials 1-3; `review/out/r5_gate_partials.txt`). It also
  undoes Q10.
- **Where the projection binds, it costs mobility.** The driving-point mobility at four landing
  points against the continuous board, worst relative complex error per band group, %, 48 kHz
  (`theory/out/p4_bending_tails.json` C; worst over C4, C6, C7 and C8; each band's worst sits at
  a dip between modes):

  | Form | 63-250 Hz | 315-1000 Hz | 1.25-4 kHz | 5-8 kHz | 10-12.5 kHz | 16 kHz |
  | --- | --- | --- | --- | --- | --- | --- |
  | plain | 5.0 | 37 | 32 | 38 | 66 | 128 |
  | static | 0.011 | 0.19 | 3.3 | 14 | 47 | 97 |
  | resonance (Q10) | 3.2 | 23 | 22 | 30 | 66 | 91 |
  | MA-R (not passive here) | 0.0044 | 0.11 | 0.24 | 0.66 | 1.8 | 5.0 |
  | MA-R+ | 0.80 | 5.1 | 5.0 | 9.9 | 22 | 25 |
  | hyb+ | 0.37 | 1.6 | 2.2 | 3.8 | 6.7 | 46 |

  At C4, where the projection hardly binds, MA-R+ is within 0.08, 0.12, 0.31, 0.41, 0.62 and 2.6%;
  its larger values are at the treble's closely spaced points C6-C8. At 96 kHz MA-R+ stays within
  6.8% in every band at these points (the same file).
- **What this says.** Of the passive forms that keep ADR-0004 Q10 as approved, MA-R+ is the more
  accurate on every measure here: against Q10 alone it cuts the worst pitch error five times and
  the landing-point mobility error three to five times below 8 kHz (worst over the four points),
  with the same loss. Against the static anchor it trades a few percent of mid-band mobility at
  C6-C8 (and 0.02-0.04 cent of their low partials' pitch) for Q10's board loss, within 0.8% of the
  continuous model at the partials, and the conductance at every mode's resonance, which the
  treble's decay, ADR-0004 Q6's gate and the mics' level depend on. The measured trade-off with
  the hybrid (hyb+): hyb+ is closer in pitch (0.037 against 0.072 cent at 48 kHz) and in mid-band
  mobility on this board; MA-R+ with Q10 is closer in the board's loss at the strings' top kept
  partials, where hyb+ keeps 0.927 of it at 48 kHz and 0.912 at 44.1 kHz (C3's 15.75 kHz partial),
  and in the mics' level at resonance of the modes above 16 kHz (26% of them at 48 kHz), which
  hyb+ static-anchors. Those partials lie outside ADR-0004 Q6's gate; on the gate's partials that
  p4 computed (C5-C8, partials 1-3) hyb+ is 0.999-1.003 at 44.1 and 48 kHz, and its deficit at the
  top partials exceeds the gate's ±5% only as a yardstick (`review/out/r5_gate_partials.txt`). It
  would amend ADR-0004 Q10, so it stays Q2's fallback, not a proposal.
- **Untested on the explicit bridge's coupled table.** There the ports are the strings' landing
  points on the bridge, and the omitted modes' share of their static compliance is not known; the
  test needs the generator's complete static solve (ADR-0004 3.3). The plan-time check reports
  whether the projection binds, and how much, per table and rate (6.5). If it binds more than on
  the bare board (a static residual above the bare board's 0.078%), the numbers come back to you
  with the hybrid beside them (Q2).
- **Tested 2026-12-23: it binds more there, and the hybrid is taken** (approved by the owner,
  2026-12-23). On the bridge's table with all 468 rows 153 directions are refused at 48 kHz, and at
  rest the worst place gives 0.33% too much along the board's normal and 8-12% across, where the bare
  board had 0.078%. C8's third partial misses ADR-0004 Q6's gate: 12% too much loss, 0.114 cent.
  With the modes above 16 kHz static-anchored the gate passes on that plate, 1.000 to 1.046 and
  0.057 cent, and the worst place gives 0.25% too much along the normal, 4-8% across. Their level at
  the mics, counted against this form above, is no loss: the mic weights can make up for what the
  ports lack. Numbers and form: ADR-0004, question 10's amendment.
- **Today's segments.** On the 32 segment ports Q10's static excess is 0.02-2.75% of a port's
  static compliance and $C_\text{res}$ 0.01-8.9%; the MA-R spring is indefinite there too (16 of
  32), so MA-R+ applies (`engine/out/static_correction.txt`). The segments leave the board's path
  when ADR-0004 Q1's ports land.
- **Amended 2026-12-23: the live board.** There the spring's share above 10 kHz is carried by the give
  modes (ADR-0012 3.3).

### 4.4 The board's in-plane modes and ADR-0004 Q8

**In ADR-0004's design, Q2 is what ADR-0004 Q8 needs (derived).** ADR-0004 Q8 puts the membrane's
degrees of freedom into ADR-0004 Q1's generator. The generator solves the bridge, the plate's
bending and its membrane together, offline and in continuous time, and writes coupled modes with
their weights at the strings' landing points. So the in-plane modes' quasi-static hold on the
bridge's foot is in the coupled modes' frequencies and shapes, computed without the trapezoidal
rule. The engine sees only coupled modes at the landing points. ADR-0004 Q10 anchors every one of
them at resonance ("on every table: ... the bridge's coupled table"), and Q2's spring makes their
static compliance at the landing points exact wherever the projection does not bind. No mode of the
coupled table needs the static anchor, and Q10 stays as approved. (Giving the coupled table's
membrane-dominated modes the static role instead is section 10's alternative I.) Since 2026-12-23
those above 16 kHz have it, of either kind, for another reason (4.3).

**What the in-plane modes do at the glue line** (the stand-in's membrane: shear-diaphragm edges,
the board alone in-plane with the ribs' mass, the foot a line; `theory/out/p3_inplane.txt`):

- **Two regimes.** The bridge's bending wavenumber exceeds the board's in-plane shear wavenumber
  5.88, 3.97, 2.97 and 2.25 times at 0.1, 0.25, 0.5 and 1 kHz (partial composite, C5's direction):
  the membrane modes the bridge's wave matches lie far above the drive and hold the foot
  quasi-statically. At 2, 4, 8 and 16 kHz the ratio is 1.73, 1.37, 1.13 and 1.01: near resonance,
  with coincidence near 16 kHz (D).
- **Where the glue line's compliance comes from.** From modes far above the drive (more than twice
  it) and, increasingly, from modes above the cap: 19% of it at 100 Hz, 31% at 1 kHz, 49% at 4 kHz
  and 65% at 8 kHz at 48 kHz (C5's tangential 15 mm element; A).
- **Their count.** 3724, 4411 and 17 558 in-plane modes below 0.45 fs at 44.1, 48 and 96 kHz with
  the ribs' mass; ADR-0004 Q8's Weyl estimate of about 3400 at 48 kHz left that mass out, 1.3 times
  fewer (`theory/out/p3_inplane.txt`, header; `theory/derivation.txt` 9.2). The ribs' in-plane
  stiffness, left out of both, would lower the count again.

**If the membrane is carried as its own bank at the glue line** (the engine solving the glue line
per sample; not ADR-0004's design), its modes are driven below resonance through many closely
spaced ports, and the anchors differ sharply. Composite fraction $\chi$ against the continuous
model at 48 kHz (partial-composite wavenumber, C5's direction; `theory/out/p3_inplane.txt` D):

| | 0.1 kHz | 0.5 kHz | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 16 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- |
| $\chi$, continuous | 0.366 | 0.214 | 0.140 | 0.091 | 0.053 | 0.026 | 0.009 |
| plain | +1.5% | +5.9% | +9.4% | +16% | +29% | +58% | +205% |
| static | 0.00 | +0.05% | +0.23% | +0.93% | +3.7% | +15% | +87% |
| resonance | −0.94% | −3.4% | −4.9% | −7.0% | −8.4% | −2.8% | +41% |
| MA | 0.00 | +0.10% | +0.43% | +1.7% | +6.6% | +27% | +146% |
| MA-R | 0.00 | +0.03% | +0.12% | +0.52% | +2.2% | +9.6% | +55% |

- The finite stand-in's $\chi$ agrees with the bridge study's infinite-membrane estimate (0.42,
  0.22, 0.15, 0.10, 0.056, 0.027 and 0.0065 at the same frequencies; `theory/derivation.txt` 7.4).
- MA-R is the closest form in $\chi$ from 0.1 to 4 kHz (+0.0009% to +2.2%); at 8 and 16 kHz the
  resonance anchor is closer (−2.8% and +41% against +9.6% and +55%), where every form's error is
  large. Its spring is positive semidefinite on every glue-line port set tried (3.6): passive as
  it is. The static anchor is the per-mode fallback, under 1% in $\chi$ below 2 kHz
  (`theory/out/p3_inplane.json` D; `theory/derivation.txt` 10.4).
- The line elements' driving-point mobility, worst relative complex error over C4-C8 and both
  directions, % (`theory/out/p6_summary.txt` 1):

  | 15 mm elements, 48 kHz | 63-250 Hz | 315-1000 Hz | 1.25-4 kHz | 5-8 kHz | 10-12.5 kHz | 16 kHz |
  | --- | --- | --- | --- | --- | --- | --- |
  | plain | 27 | 104 | 44 | 35 | 56 | 107 |
  | resonance | 19 | 74 | 35 | 32 | 37 | 80 |
  | static | 0.014 | 0.17 | 2.3 | 7.8 | 29 | 83 |
  | MA-R | 0.015 | 0.082 | 0.58 | 3.3 | 12 | 36 |
  | MA-R, 96 kHz | 0.0076 | 0.044 | 0.10 | 0.30 | 0.72 | 1.5 |

  MA-R is the closest form from 315 Hz to 16 kHz at 44.1 and 48 kHz (from 1.25 kHz at 96 kHz). At
  63-250 Hz the static anchor matches or beats it, both under 0.02%: 0.014% against 0.015% at
  48 kHz and 0.0031% against 0.0076% at 96 kHz (0.0171% against 0.0157% at 44.1 kHz, where MA-R
  leads). On closely spaced ports the same holds: C5's element inside the 132-port set is within
  0.008, 0.038, 0.49 and 2.4% per band group to 8 kHz with MA-R at 48 kHz
  (`theory/out/p3b_psd.txt`).
- **A plain high-rate reference is no reference here.** The plain discretization's error barely
  falls with the rate: 17.7, 17.7 and 17.5% at 63-250 Hz at 44.1, 48 and 96 kHz on the 4 mm
  elements, while it agrees with a plain 192 kHz bank to 1.1-1.4%. The modes near the cap are 20
  times too stiff at every rate (`theory/derivation.txt` 9.4; `theory/out/p6_summary.txt` 1).

**For ADR-0004 Q8's generator (ADR-0004's work, not a question here).** (Since 2026-12-23 the solve
is that of the table's own basis, for the plate and the membrane alike: ADR-0004 3.3's correction.)
Its static solve needs the membrane's complete flexibility along the glue line, as ADR-0004 3.3
already requires of the plate:
on the stand-in's line foot, membrane modes above twice the 48 kHz cap (43.2 kHz) still hold 10%
(15 mm elements) to 24% (4 mm) of the glue line's static compliance; with a 28 mm foot, 1-4%
(`theory/out/p3_inplane.txt` C, the 96 kHz rows). The foot's model sets the residual's size; the
anchors were compared on the line foot only (`theory/derivation.txt` 9.2).

### 4.5 The strings' longitudinal modes (Q3)

**Cancellation amplifies the static error.** In the strings study's model each longitudinal
coordinate is forced by the transverse motion's strain and cancels all but $T_0/EA$ of it
statically (1/210 to 1/476 on the 64 keys that keep a component, A0-C6; 1/137 at C8, which keeps
none). An anchor whose static compliance ratio is $c$ leaves the residual strain
$[1 - (1 - T_0/EA)c]/(T_0/EA) \approx 1 + (EA/T_0)(1 - c)$ of the exact: the mode's stiffness error
is multiplied by about $EA/T_0$ (`theory/derivation.txt` 4.1, with 12.1 for the 64 keys). Static
residual strain against the exact, 48 kHz (`theory/out/p2_longitudinal.txt` A for the first four
rows; `review3/out/t1_longitudinal_keys.txt` A for the last, which reproduces p2's six keys to
1.4·10⁻¹⁵):

| Key, component, frequency | $EA/T_0$ | plain | static | resonance |
| --- | --- | --- | --- | --- |
| A0, k=1, 398 Hz | 210 | ×1.09 | ×1.00 | ×0.95 |
| C2, k=1, 988 Hz | 228 | ×1.63 | ×1.00 | ×0.68 |
| C3, k=1, 2.47 kHz | 358 | ×7.22 | ×1.00 | ×−2.14 |
| C4, k=1, 4.07 kHz | 242 | ×12.3 | ×1.00 | ×−4.79 |
| each key's top kept component, 8.3-16.0 kHz (the 64 keys A0-C6) | 210-476 | ×44 (C#5) to ×270 (G2) | ×1.00 | ×−23 (C#5) to ×−191 (A2) |

A negative value means the residual strain has the wrong sign: the resonance anchor over-relaxes
the source. Plain exceeds p2's largest value, ×201 at C3, on six keys (G2, G#2, A2, A#2, B2 and
C#3). At 44.1 kHz the last row's plain is ×52.0-310.8 and its resonance ×−27.5 to ×−236.6; at
96 kHz ×12.1-74.9 and ×−4.7 to ×−39.2, and plain is still ×3.85 at C4's k=1.

**The bridge's along-string force.** Statically the components cancel at a fixed end, so the
longitudinal modes' force is their inertia term. A plain mode adds a spurious static force that
dominates below 1 kHz; the static anchor removes it (`theory/derivation.txt` 4.2; its figures over
the 64 keys in 12.1). The force at the bridge is $N(L) = \Delta T + N_\text{dyn}$:
$\Delta T = (EA - T_0)s_0/2$ is the Kirchhoff-Carrier term, computed exactly from the transverse
motion, the same sample for sample in every run and every reference;
$N_\text{dyn} = \sum_k (-1)^kN_k$ is the longitudinal modes' own force, which the anchor sets.
$N(L)$'s complex error is therefore $N_\text{dyn}$'s diluted by $|N(L)|/|N_\text{dyn}|$: 0.8,
2.9, 14.8 and 20.1 dB below 1 kHz at A0, C2, C3 and C4, 0.9 dB at C5 and 80 dB at C6; 18.7 dB at
C4 in 1-4 kHz; above 4 kHz nothing below C#5, and up to 21 dB at C6 in 4-8 kHz
(`review/out/r4_longitudinal_ndyn.txt`; C3, C5 and C6 in
`review2/out/s2_longitudinal_keys_A.txt`, whose C4 rows reproduce r4's exactly). Time domain,
one-way (a struck linear string's motion as the source), 0.2 s, complex error against the same
anchor at 192 kHz, dB, 20-1000 Hz / 1-4 kHz, at 48 kHz, every key of p2's table
(`theory/out/p2_longitudinal.txt` C and `review/out/r4_longitudinal_ndyn.txt` for A0, C2 and C4;
`review2/out/s2_longitudinal_keys_A.txt` for C3, C5 and C6):

| Key | Quantity | plain | static | resonance |
| --- | --- | --- | --- | --- |
| A0 | $N(L)$ | −10.1 / −16.2 | −55.0 / −43.2 | −15.8 / −19.9 |
| A0 | $N_\text{dyn}$ | −9.3 / −16.2 | −54.2 / −43.2 | −15.0 / −19.9 |
| C2 | $N(L)$ | −2.7 / −3.5 | −47.3 / −37.7 | −8.1 / −7.0 |
| C2 | $N_\text{dyn}$ | +0.4 / −3.5 | −44.4 / −37.7 | −5.3 / −7.0 |
| C3 | $N(L)$ | +4.5 / −17.0 | −43.0 / −40.3 | +1.1 / −23.0 |
| C3 | $N_\text{dyn}$ | +20.4 / −11.2 | −28.2 / −34.6 | +14.1 / −17.4 |
| C4 | $N(L)$ | +3.1 / −15.1 | −42.3 / −44.5 | −1.4 / −20.8 |
| C4 | $N_\text{dyn}$ | +27.2 / +4.1 | −22.2 / −25.8 | +15.5 / −2.3 |
| C5 | $N(L)$ | +27.3 / −4.7 | −16.6 / −43.2 | +18.7 / −7.1 |
| C5 | $N_\text{dyn}$ | +27.7 / +21.9 | −15.7 / −14.9 | +18.9 / +18.5 |
| C6 | $N(L)$ | −38.5 / −13.7 | −84.9 / −44.0 | −41.5 / −17.1 |
| C6 | $N_\text{dyn}$ | +23.4 / +26.7 | −4.9 / −4.9 | +23.6 / +17.8 |

- **On every key.** The static anchor's $N_\text{dyn}$ against the static anchor at the high rate
  (4 fs; 2 fs at 96 kHz), complex error, dB, below 1 kHz / 1-4 kHz, every key that keeps a
  longitudinal component below the cap (A0-C6, 64 keys; from C#6 up none does)
  (`review2/out/s2_longitudinal_keys_B.txt`):

  | Keys | Components | 44.1 kHz | 48 kHz | 96 kHz |
  | --- | --- | --- | --- | --- |
  | A0-G3 | 40 down to 4 | −52.8 to −22.8 / −47.6 to −28.2 | −54.2 to −24.2 / −49.0 to −29.6 | −68.2 to −37.7 / −62.9 to −43.5 |
  | G#3-E4 | 4, 3 | −20.8 to −17.2 / −27.4 to −20.5 | −22.2 to −18.6 / −28.8 to −21.9 | −35.9 to −32.1 / −42.7 to −35.7 |
  | F4-C5 | 2 | −14.5 to −6.8 / −20.2 to −13.5 | −15.9 to −8.0 / −21.7 to −14.9 | −29.6 to −21.2 / −35.5 to −28.5 |
  | C#5-C6 | 1 | −13.4 to −3.6, both bands | −14.8 to −4.9, both bands | −28.6 to −18.0, both bands |

  Up the keyboard fewer components remain and they sit nearer the cap. On C#5-C6 the one
  component's inertia ratio is the error whatever the source: $(x/\tan x)^2$ at the rate over the
  reference's, 18% (C#5) to 57% (C6) at 48 kHz, 21-66% at 44.1 kHz, 3.7-13% at 96 kHz. On F4-B4
  the two components' contributions partly cancel below 1 kHz, so the error exceeds the first
  component's: B4 −8.0 dB (40%) with its components 15% and 55% off the reference. $N(L)$ hides
  these errors: at C6 it reads −84.9 dB below 1 kHz, at B4 −52.0 dB; over the keyboard the
  dilution is 0.8 (A0) to 80 dB (C6) below 1 kHz and up to 58 dB in 1-4 kHz. At C4 the anchored
  modes' own force is 5-8% off at 48 kHz (−22.2 and −25.8 dB), not the 0.6-0.8% that $N(L)$'s −42
  to −45 dB would suggest. The strings study's nonlinear runs (A0, C2, C4) agree in their own
  metric (the rms of dB differences of the bridge force): plain 9.8-18.2 dB off below 4 kHz,
  mass-corrected 0.4-1.9 dB (`artifacts/physics-roadmap/strings/convergence_dc.txt`).
- **The error is predicted per key.** Each component's discrete transfer is known in closed form,
  so carrying each component's inertia ratio, $\rho_k = (x_k/\tan x_k)^2$ at the rate over the
  same at the reference's rate, through the reference's own per-component forces predicts
  $N_\text{dyn}$'s error: $\sum_k(-1)^k(\rho_k - 1)\hat N_{k,\text{ref}}$ against
  $\hat N_{\text{dyn},\text{ref}}$ per band. Below 4 kHz the measured error is within 0.03 dB of
  this prediction on all 64 keys at 44.1, 48 and 96 kHz, and with each component's exact
  transfer ratio in place of $\rho_k$ the part left unexplained is below −70 dB of the reference's
  $N_\text{dyn}$ (`review2/out/s2_longitudinal_keys_B.txt`). 6.4's test uses it.
- **What remains is the inertia term, the passive limit (3.7).** With the static anchor each
  component's $N_k$ is $(x_k/\tan x_k)^2$ of its value to leading order (the displacement frame):
  4.7% low at C4's k=1, 18% at k=2 and 40% at k=3 at 48 kHz, 19-63% at each key's top component
  (A0-C6; each key's limits in `review2/out/s2_longitudinal_keys_B.txt`, `theory/derivation.txt`
  12.1). Over 20 Hz-16 kHz each component's worst error in $s_k \to N_k$ is 0.9999-1.0015 times
  its limit $1 - (x_k/\tan x_k)^2$ (627 components of the 64 keys, 44.1-96 kHz;
  `review2/out/s3_components.txt`; p2's six keys in `review/out/r1_single_mode.txt` D and
  `theory/out/p2_longitudinal.txt` B). Each key's $N_\text{dyn}$ error is its components' limits
  seen through the source (above). Above 4 kHz, where $N(L)$ and $N_\text{dyn}$ read alike below
  C#5, the static anchor's error is −19 to −27 dB at 4-8 kHz and −13 dB at 8-16 kHz on A0, C2 and
  C4, and the resonance anchor does better (−24 to −33 and −17 to −18 dB) (C). The non-passive form
  driven by the physical inertia would leave 0.002-0.63% per band at C4's k=1 and 0.04-13% at A0's
  top component (B), shown for scale only.
- **Only the design rate reduces it.** The limit is $(x_k/\tan x_k)^2$ at the rate a component is
  designed at, so it falls roughly as $1/K^2$ when the component is designed at $Kf_s$. ADR-0002
  6.10, accepted as its Q12, already provides that: a sub-stepped component's "modes are designed
  by 2.2 at $Kf_s$; its mode set is the host rate's", the route you chose for under-resolved keys
  ("Go with the most accurate picture of reality", ADR-0002 decision 6). With the same components
  kept (the cap binds at every rate), sub-stepped longitudinal modes take C#5-C6's inertia error,
  which 3.7 defines against the continuous component, from 19-59% to 4.9-16% at $K = 2$ and
  2.2-7.3% at $K = 3$ at a 48 kHz host (from 23-68% to 5.8-19% and 2.6-8.7% at 44.1 kHz); against
  the 192 kHz reference, from 18-57% to 3.7-12.6% and 1.0-3.3% (from 21-66% to 4.4-15.0% and
  1.2-4.0% against 176.4 kHz at 44.1 kHz) (`review3/out/t1_longitudinal_keys.txt` B). That
  reference is itself 1.2-4.1% off on these keys (1.5-4.9% at 176.4 kHz), so from $K = 3$ the
  figure against it falls below the reference's own error; at $K = 4$ the reference runs at the
  modes' own design rate and reads 0.0%, and beyond that it is coarser than the run. A sub-stepped
  key's test therefore takes its reference at 4 times the design rate (6.4;
  `review4/out/u1_substep_reference.txt`). At 48 kHz ADR-0002 6.7's measured selection already
  sub-steps A5, B5 and C6 at $K = 2$ for their hammer contact. Whether the longitudinal modes join
  a key's sub-stepped partition, at which $K$ and at what cost, is the nonlinear-core ADR's to
  weigh and measure first: it is the accurate route for the treble (Q3, risk 5).
- **References must use the same anchors.** Against the converged reference (32 fs, static), a
  static-anchored 192 kHz reference is within −46 to −78 dB in $N_\text{dyn}$ below 4 kHz on A0, C2
  and C4 (−61 to −79 dB in $N(L)$), −38 to −58 dB on C3 and C5, and −27.8 dB on C6, whose one
  component's inertia ratio at 192 kHz, 4%, is the reference's own error; a plain 192 kHz
  reference is +0.2 dB off in $N_\text{dyn}$ at C4 below 1 kHz, an error as large as the force
  itself (−20 dB in $N(L)$), and −23 to −26 dB at C2 (`review/out/r4_longitudinal_ndyn.txt`;
  `review2/out/s2_longitudinal_keys_A.txt`; C, the reference rows). 6.4's prediction is against
  the reference, so it includes the reference's own ratio.
- **Rate.** The cap min(16 kHz, 0.45 fs) binds at all three rates, so the same modes are kept at
  each (A).

**Craig-Bampton collides with the static anchor (for the nonlinear-core ADR).** If the
longitudinal modes hang on a Craig-Bampton along-string boundary (the nonlinear-core ADR's bridge
axis), the static anchor lightens the fixed-interface modes and the mass matrix's Schur complement
$S = M_{bb} - \sum M_{qb}^2/m'$ can go negative. `CBString::prepare()` would refuse 49, 17 and 0 of
88 keys at 44.1, 48 and 96 kHz with the strings' cap, and 66, 68 and 83 with every longitudinal
mode to 0.45 fs (`engine/out/schur.txt`). The options, for that ADR to decide and justify, each with
what it idealizes or leaves:

- a rigid along-string end (the roadmap's prototype; no collision). It idealizes the bridge's
  along-string compliance, which the roadmap's row 0009 plans to model (the along-string bridge
  axis);
- the static anchor on only the lowest K modes (the largest such K runs from 0 to 35-40 with the
  strings' cap and 31-67 with 0.45 fs). The remaining modes stay plain, with their static error
  amplified by $EA/T_0$ (210-476 on the keys that keep a component under the strings' cap; with
  every mode to 0.45 fs, 209-476 at 48 kHz and 151-476 at 96 kHz): the plain column of the
  residual-strain table above, up to ×270 at 48 kHz with the strings' cap and ×448 with every mode
  to 0.45 fs (`review3/out/t1_longitudinal_keys.txt` A); on keys where K is 0, every longitudinal
  mode;
- per-port anchors (static on the strain coupling, plain on the boundary; section 10's
  alternative G), exact at neither DC nor resonance on the transfer between those ports (4.2);
- a boundary mass correction, which moves an inertia error to the boundary
  (`engine/migration.txt` 4).

**Amended by ADR-0009 (2026-12-23).** That ADR has chosen, and it is the third option. A partial
along the string keeps its mass, and each of the two places where it is touched gets a factor of
its own: the static anchor's where the strain drives it, the resonance anchor's where it meets the
bridge. The end's own share of the energy then stays positive as long as the partial lies below
3/8 of the sample rate (ADR-0009, appendix, section 5). Kept are the partials below 12 kHz, and the
first one below 18.

### 4.6 Other banks driven below resonance (Q4)

- **Through ports: MA-R where its spring is positive semidefinite, else MA-R+.** This covers a
  membrane carried as its own bank at the glue line (4.4) and any bank driven quasi-statically
  through ports. The positive semidefiniteness check runs at plan time for every table, port set
  and rate. Such a bank has no spring today, and its truncation needs one anyway: on the glue line
  the omitted modes hold 19-32% of the static compliance at 48 kHz (3.6). The spring costs its one
  or two $H\times H$ products per sample, as ADR-0004 6.9 measured them for the board (0.4-0.5 µs
  at 32 rows, 27-53 µs single-threaded at 468 rows); the static correction changes only its
  value.
- **Through an internal coupling: the static anchor.** The strings' longitudinal modes (4.5), and
  by the same reasoning the plates' in-plane modes in the nonlinear core (cymbals and gongs, M8),
  which a quadratic strain drives below resonance. Not prototyped here; the nonlinear-core ADR's
  tests confirm it.
- **Cavity modes.** Below 1.5 kHz every anchor is within 1.5% at 44.1 kHz and above
  ($x \le 0.107$: static factor at most 1.0077, $\cos^2x$ at least 0.989, $(x/\sin x)^2$ at most
  1.0038), so the choice barely matters there; a closed cavity's uniform-pressure mode is a pure
  compliance, a synthetic element, exact in its compliance, while its mobility carries the drive's
  own warp, $\tan u/u$ (1.103 at 8 kHz at 48 kHz; `theory/derivation.txt` 1.3). Cavity modes kept
  to 0.45 fs, if the air ADR's two-way band goes there, are in the board's situation: resonance
  anchor and MA-R+ at their ports (`theory/derivation.txt` 7.5), with a spring the air ADR would
  add, at the cost above. ADR-0004 decided the residual compliance for the board only. Not
  prototyped; the air ADR applies the rule.

### 4.7 Synthetic and heavily damped physical elements (Q6)

ADR-0001 2.3 found that pole matching shifts a heavily damped physical mode's level at every
frequency, DC included, by about $x_f/\tanh x_f$ ($x_f$ = the fast pole's $|s_f|T/2$). Against the
continuous $ms^2 + cs + k$, $|Y/Y_\text{phys}|$ at 48 kHz at 10 Hz / 1 kHz / 3 kHz / 10 kHz / 0.45 fs
(`theory/out/p1_single_mode.txt` G):

| Element | pole matching (today) | static anchor | bilinear design |
| --- | --- | --- | --- |
| The M2 lumped board, 0.02 kg, 500 kg/s, 2·10⁵ N/m | 1.022 / 1.020 / 1.009 / 0.871 / 0.227 | 1.000 / 0.999 / 0.987 / 0.852 / 0.223 | 1.000 / 1.000 / 0.995 / 0.869 / 0.227 |
| A felt-like element, 2 g, 2000 kg/s, 2·10⁶ N/m | 10.41 / 10.39 / 10.21 / 8.27 / 1.64 | 1.000 / 0.998 / 0.981 / 0.795 / 0.158 | 1.000 / 1.000 / 1.000 / 0.999 / 0.863 |

- The bilinear design realizes $m$, $c$ and $k$ exactly and is the most accurate in band. It maps
  the fast pole to $z = -0.82$ for the felt-like element (a decaying alternation at $f_s/2$; for the
  M2 board $z = +0.59$). The fast pole, about a microsecond for the element, is beyond Nyquist
  either way; both designs idealize it.
- **Which elements (the class).** ADR-0001 2.3's: an element with a fast real pole, that is with
  two real poles (overdamped, $c^2 > 4mk$), as both elements above are. Its mobility is smooth, and
  the bilinear design's error in it is the drive's own warp, which every trapezoidal element
  shares, while pole matching adds $x_f/\tanh x_f$ at every frequency, DC included. The class needs
  no threshold on $x_f$: below $x_f = 0.17$ pole matching's level error is under 1% and the
  bilinear design's warp of both poles too (below). An element with an underdamped resonance,
  however damped, is not in the class: it keeps pole matching, with its role's anchor, because
  the bilinear design would warp that resonance, against T1's 0.1 cent: by −22 cents at 3 kHz and
  −59 cents at 5 kHz at 48 kHz when lightly damped (−26 and −70 at 44.1 kHz), −16 cents at 3 kHz
  at a damping ratio of 0.3 and +39 cents at 0.7, its decay off by 3.6% and 2.7%
  (`review2/out/s1_single_mode.txt` B1; 3.7's −40 cents at 4071 Hz is the same warp).
- **What T1 covers then.** The bilinear design turns a real pole $s$ into a decay rate
  $(2/T)\,\mathrm{atanh}\,x$, $x = |s|T/2$: $\mathrm{atanh}(x)/x$ of the physical, about
  $1 + x^2/3 = 1 + (sT)^2/12$, within T1's 1% up to $x = 0.17$ (1% at 0.1717; a time constant of
  about 3 samples). So T1's T60 covers such an element's slow pole (the felt-like element's to
  3.6·10⁻⁵ at 48 kHz, the M2 board's to 6·10⁻⁶); its fast pole beyond $x = 0.17$ is warped by
  design (the M2 board's by 2.3% at 48 kHz, were it built this way; the felt-like element's past
  $z = 0$), as pole matching instead shifts the level by $x_f/\tanh x_f$, past 1% from
  $x_f = 0.1734$ (`review2/out/s1_single_mode.txt` B2). T1's frequency criterion does not apply:
  the element has no resonance. The T22 row (6.6) states this.
- The static anchor makes the level exact at DC (1.000 at 10 Hz, 0.998-0.999 at 1 kHz and
  0.981-0.987 at 3 kHz for the two elements) and moves the error into the mass band (0.80 at 10 kHz
  for the felt-like element). In the engine's scratch implementation: the M2 board's mobility
  0.987-1.000 of the physical from 10 Hz to 3 kHz (pole matching 1.0085-1.0218), the damper-like
  element's 0.981-1.000 (pole matching 10.2-10.4 times), with masses 2.2% and 10.4 times the
  physical (`engine/out/test_mode_anchor.txt` [physical]).
- So Q6, approved on 2026-12-07, gives the bilinear design to heavily damped physical elements
  built from M6 on, those with two real poles (the preparations' damping and patches at M6, the
  hand's damping at M7, where overdamped). That amends your decision of 2026-12-01 (ADR-0001
  section 10: "accepted for the board; later tables are checked by mobility") for those later
  elements: they take the bilinear design rather than 2.3's pole matching checked by mobility;
  they are still tested by mobility (section 6). It also amends ADR-0002 Q6(c), accepted on
  2026-12-05, which approved the bilinear design "for synthetic elements only" and departed from
  ADR-0001 2.3 and DESIGN.md L71 "for synthetic, non-modal elements only" (ADR-0002 5.4,
  L831-833), keeping "heavily damped physical modes as in 2.3" (its 1.2, L74): the departure
  extends to these physical elements.
- The M2 lumped board keeps ADR-0001 2.3's design because you accepted it for that board on
  2026-12-01. It is a placeholder (ADR-0001 9 question 7), 2.0-2.2% too mobile to 1 kHz. Applying
  Q6's design to it instead is the alternative Q6 names; its pinned levels in
  `tests/cpp/test_string_key.cpp:900-953` (L909-962 on the merged branch) would change with it.

---

## 5. In the engine

### 5.1 Where the discretization lives

At fbf823b (`engine/code_map.txt` 2):

| Place | What it does | What an anchor changes there |
| --- | --- | --- |
| `core/src/resonators/mode_design.cpp:15-30`, `from_eps_sums` | the pole-matched map: $c_v$, $c_q$, $\delta$, $y_0$, mass, stiffness, damping | the static anchor's mass is set from the same $s$ and $p$ |
| `mode_design.hpp` / `.cpp`, `design_resonant_mode`, `design_physical_mode`, `design_bilinear_mode` | the designs | an anchored design beside each pole-matched one |
| `mode_kernels.hpp:78` `free_modes`, `:141` `apply_modes` | the per-sample kernels: they read $q$, $v$, $\delta$, $c_q$, $y_0$ and the weights | nothing: no kernel reads anything new |
| `modal_bank.hpp:554-567` `energy()`; `cb_string.hpp:175-197` `prepare()` | the only readers of mass and stiffness | nothing: they read the stored values, so the energy and the Schur check follow any anchor |
| `string_modes.hpp:120` (the beta weights), `:155-171` `warp_compensate_port`; `dampers.hpp:76-77` | the strings' coupling weights; the resonance anchor's code, used by the dampers | ADR-0004 Q9 at `:120` |
| `bridge.hpp:355-356` (mics), `:367` (designs), `:373-374` (port weights); `board_standin.hpp:214-232` | the board bank's build | ADR-0004 Q10 at `:355-356` and `:373-374`; a per-mode role read at `:367` |
| `bridge.hpp:388` | the high-band elements, bilinear | nothing (ADR-0004 Q6 removes them) |
| `case_bank.cpp:179`, `string_key.hpp:153, :198`, `bridge_key.hpp:458` | case modes, the M2 board, the hammers | nothing until their tables name a role |

### 5.2 What each anchor is in the engine: plan-time values

- **Resonance:** weights scaled at plan time, $\times\sqrt{1 + (T\Omega_n/2)^2}$ on port and
  mic-velocity weights, $\Omega_n = \sqrt{\text{stiffness}/\text{mass}}$ of the pole design, as
  `warp_compensate_port` computes it ($1/\cos x_n$ in the lossless limit only: with loss the
  peak ratio $\sigma T/\tanh\sigma T$ holds for this form, 3.3), and $\times x_{dn}/\sin x_{dn}$
  on weights read through an acceleration, as ADR-0004 words it ($x_n = \pi f_n/f_s$ there).
- **Static:** the mass becomes $m' = k/\Omega^2 = kT^2(4 - 2s + p)/(4p)$, with
  $k = m(\omega_d^2 + \sigma^2)$ and the pole design's own $s$ and $p$. Then $y_0 = c_q/k$, so the
  static compliance $y_0/c_q$ is exactly $1/k$, and the energy is $\tfrac12(m'v^2 + kq^2)$
  (`engine/code_map.txt` 1). In the scratch implementation the static stiffness is exact to
  5.0·10⁻¹⁶ relative, the pole design's equals $(\tan x/x)^2k$ to 4.1·10⁻¹⁵, and a held effort
  settles at the physical static deflection to 3.1·10⁻¹⁶ (pole-matched: 0.995 of it)
  (`engine/out/test_mode_anchor.txt` [design], [bank]).
- **The spring (Q2):** ADR-0004 Q5's spring takes the value of 3.6 at plan time (5.4).
- **Synthetic, and Q6's overdamped physical elements:** `design_bilinear_mode`, which exists
  (ADR-0002 5.4).
- **No new function.** Every factor comes from numbers the pole design already computes:
  $\sin x_{dn}$ is the design's own `sh` (`mode_design.cpp:42`), $\sqrt{1 + (T\Omega_n/2)^2}$ comes
  from $p$ and $4 - 2s + p$, $m'$ from $s$ and $p$. No new transcendental per mode at plan time or
  at control rate, so DESIGN.md L465's vectorized sin, cos and exp suffice for Tier B
  (`engine/code_map.txt` 1).
- **The table stores the role** (one byte per mode, rate-free like everything in a `.bdsmt` table;
  DESIGN.md L523 gains it, 8.5), never the factor, which is computed per rate at plan time and at
  each Tier B change of the mode's frequency (`engine/migration.txt` 1).

### 5.3 The static anchor in the mass form, not the weight form

The two forms are one system (3.2). The mass form, recommended (`engine/code_map.txt` 2;
`engine/out/cost.txt`), was approved with Q1 on 2026-12-07 (DESIGN.md L123; 7.1, step 1):

- it is O(N) at plan time; the weight form is an O(N·H) pass over every port row and mic row at
  every build and every morph step: 0.021 ms at 32 rows and 0.320 ms at 468 rows for 3433 modes,
  0.041 and 0.629 ms for 6866;
- the table's weights and the state $q$ keep the table's normalization, which M8's nonlinear
  couplings read; the mic weights need no factor. In the weight form $q$ leaves the table's
  normalization and every reader of $q$ must be rescaled.

### 5.4 The spring's static correction and its projection (Q2)

- **What the table holds.** The ports' complete static compliance $C_\text{exact}$, rate-free:
  ADR-0004 3.3's static solve with the complete plate (since 2026-12-23 that of the table's own
  basis, 3.3's correction; for the stand-in a closed-form sum over all its modes; at M10 the FEM's
  own static solve). At plan time, per rate, the spring is
  $C_\text{exact}$ minus the kept discrete modes' static compliance (3.6's first form), then
  projected. With plain or resonance-anchored modes this is ADR-0004 Q5's residual plus the kept
  modes' correction in one subtraction.
- **The projection.** One symmetric eigendecomposition of the $H\times H$ spring; negative
  eigenvalues set to zero; the smallest eigenvalue, the number projected and the static residual
  (the worst direction's error against $C_\text{exact}$'s largest eigenvalue, and the diagonal's
  ratio range) reported in the plan's log and checked by the tests (6.5). The spring then enters
  the step exactly as ADR-0004 Q5's does: its instantaneous part $(2/T)C$ joins $Y_H$ at plan time,
  one or two $H\times H$ products per sample (ADR-0004 6.9). On the board nothing changes at run
  time: the spring is ADR-0004 Q5's.
  **Corrected 2026-12-23** (with ADR-0012, approved by the owner that day), in ADR-0004 3.3:
  $(4/T)C$, and modes with a little loss in place of the spring.
  As built the board reports the number refused, the smallest eigenvalue and the worst place's error,
  each place against its own compliance: what one string feels (`bdsm::FullBoard::Report`).
- **Where it runs.** The core has no eigensolver. Two ways, both without a dependency:
  - in-house at plan time (recommended, and approved with Q2 on 2026-12-07): a symmetric
    tridiagonalization and implicit QL in double, deterministic on a platform. Tables stay
    rate-free, and a rate change is already a plan recompile (Tier C);
  - offline with the table, one spring per rate stored beside it. That breaks the rate-free table
    (DESIGN.md L523).
- **Plan time.** The Gram sum and the eigendecomposition at 468 rows with 3433-9265 modes took
  29-39 ms with numpy's BLAS on the loaded machine (`theory/out/p7_plan_time.txt`): a lower bound,
  since the core has no BLAS. The engine's scalar code builds $Y_H$, the same kind of Gram sum, in
  537 ms at 468 rows with 3433 modes (ADR-0004 6.8): 0.7-1.4·10⁹ multiply-adds per second,
  depending on whether it forms half the symmetric matrix or all of it. The spring's sum is one
  more with other per-mode scalars: about 0.5 s with 3433 modes and 1.4 s with Mindlin's 9265 at
  48 kHz (ADR-0004 Q2, approved). The eigendecomposition with eigenvectors is about $9H^3$ flops,
  about 0.46·10⁹ multiply-adds at 468 rows: 0.3-0.7 s at that rate. So about 1-2 s per table and
  rate at 48 kHz at 468 rows, and about 6 s with Mindlin's 34 763 modes at 96 kHz (estimates, from
  counts and $Y_H$'s rate; measured when the eigensolver is written, 7.1). The spring's sum and
  $Y_H$'s can share one pass over the weights. A board morph recomputes the spring and pays this
  at every morph step, beside the host matrix's refresh of about 0.7 s at 468 rows (ADR-0004 6.8;
  7.5).

### 5.5 Craig-Bampton components

`CBString::prepare()` checks $S = M_{bb} - \sum M_{qb,n}^2/m_n > 10^{-6}M_{bb}$ from the stored
weights and masses (`cb_string.hpp:95, :175-197`), so it judges every anchor with no new code. An
anchor that lightens a mode (static) or raises its coupling weight (resonance on $M_{qb}$) lowers
$S$. Over the 88 keys (`engine/out/schur.txt`):

| $S/M_{bb}$ | 44.1 kHz | 48 kHz | 96 kHz |
| --- | --- | --- | --- |
| plain (today) | 0.0063-0.1725 | 0.0063-0.1725 | 0.0063-0.1725 |
| ADR-0004 Q9 | 0.0050-0.1230, none refused | 0.0052-0.1313, none refused | 0.0060-0.1627, none refused |
| static anchor on the transverse modes, keys refused | 10 | 1 | 0 |
| static anchor on longitudinal modes on a Craig-Bampton boundary, strings' cap / 0.45 fs, keys refused | 49 / 66 | 17 / 68 | 0 / 83 |

- **Q9 at low rates.** At 22.05 kHz Q9 keeps $S/M_{bb} \ge 0.0032$; at 8 kHz it refuses 4 keys and
  at 11.025 kHz 2, where $x/\sin x$ reaches 1.43 on modes near 0.45 fs. Q9 as approved keeps
  prepare()'s check, so those keys are refused at those rates as a key whose fundamental is above
  0.45 fs is today; two existing tests use those rates (7.2).

### 5.6 Cost

| Item | Measured | Source |
| --- | --- | --- |
| Run time: the board bank's step at 32 ports, all modes static against pole | 28.74 against 28.85 µs (3433 modes, ratio 0.996); 58.03 against 58.14 µs (6866 modes, 0.998): equal within noise, as the identical kernels say | `engine/out/cost.txt` |
| Bytes in the audio path | none added: 1,165,632 and 2,318,784 B for the two banks, with or without anchors; the role is plan input | the same |
| Designs at plan time | 12.4 → 14.6 ns per mode (3433 modes), 13.5 → 15.9 ns (6866) | the same |
| Bank build (`TwoAxisBridge::init`: designs, weights, $Y_0$; 32 ports) | 2.405 → 2.416 ms (+0.5%) at 3433 modes; 4.826 → 4.845 ms (+0.4%) at 6866 | the same |
| The MA-R+ spring at 468 rows (Gram sum and eigendecomposition), at plan time and at each board morph step, which recomputes it | 29-39 ms with numpy's BLAS, a lower bound; in the engine about 1-2 s per table and rate at 48 kHz, about 6 s with Mindlin's count at 96 kHz (estimates, 5.4) | `theory/out/p7_plan_time.txt`; ADR-0004 6.8 |
| A spring on a bank that has none today (Q4: a membrane as its own bank; cavity modes kept to 0.45 fs, if the air ADR adds one) | one or two $H\times H$ products per sample: 0.4-0.5 µs at 32 rows, 27-53 µs single-threaded at 468 rows (the board's residual term, measured) | ADR-0004 6.9 |
| The resonance anchor | nothing at run time; 0.061-0.137 ms per build at 44.1-96 kHz | ADR-0004 6.8 |

Timings ran on the shared machine (load 20-31 for `engine/out/cost.txt`); the run-time equality
holds by construction, and the plan-time figures wait for ADR-0003 P1's quiet machine.

---

## 6. Tests

The roles are tested by mobility, not only by their poles (ADR-0001 2.3 and its section 10;
PROGRESS open question 9), because the audit cannot see a wrong anchor (3.5). Thresholds come from
`theory/derivation.txt` 8 and 9.5 as corrected in its sections 10-12 (12.3's entry form with
$|w_{in}w_{jn}|$ and $|C_{ij}|$ supersedes 10.1's signed spring term), and from `review/out/`,
`review2/out/`, `review3/out/` and `review4/out/`.

### 6.1 Per mode (closed form, double)

- Static anchor: $m'\Omega^2 = k$ to 10⁻¹² relative; $c_q$, $\delta$ and $c_v$ bitwise equal to the
  pole design's. Measured: 5.0·10⁻¹⁶ and bit-identical (`engine/out/test_mode_anchor.txt`).
- Resonance anchor, its weights scaled by $\sqrt{1 + (T\Omega_n/2)^2}$ with $\Omega_n$ the pole
  design's mapped frequency (3.3): the peak conductance, the discrete mode's peak of
  $\mathrm{Re}\,Y$ against the continuous mode's peak, equal to $\sigma T/\tanh\sigma T$ times the
  continuous one to 10⁻⁹ relative, for modes swept from 20 Hz to 0.45 fs at 44.1, 48 and 96 kHz
  (with loss factor 0.02 the lossless form $1/\cos x_n$ would miss it from 0.7-0.8 kHz up at 44.1
  and 48 kHz, by 8.7·10⁻³ at the cap, its peak ratio 1 + 8.9·10⁻³ against the target's
  1 + 2.7·10⁻⁴, and ADR-0004's $1/\cos x_{dn}$ from 44-97 Hz up at the three rates, by 7.8·10⁻³ at
  the cap, its peak ratio 1 + 8.0·10⁻³; `review2/out/s1_single_mode.txt` A,
  `review3/out/t1_longitudinal_keys.txt` D). The factor is $1 + (\sigma T)^2/3$ to leading order:
  below 10⁻¹⁰ at light damping, and 1 + 2.7·10⁻⁴ for a mode at the cap with loss factor 0.02 at
  every rate ($\sigma T$ = 0.028 there whatever the rate). It is exact: pole matching gives
  $e^{-2\sigma T} = (g - \Sigma T)/(g + \Sigma T)$ with $g = 1 + (T\Omega/2)^2$, so the anchored
  peak ratio $g\sigma/\Sigma$ is $\sigma T/\tanh\sigma T$ (measured to 1.1·10⁻¹⁴ over 400 modes per
  rate; `review/out/r1_single_mode.txt` A). The scratch test compared $\mathrm{Re}\,Y$ at the damped
  frequency over 1-19 kHz (5.8·10⁻⁴, 1.4·10⁻⁴ and 7.2·10⁻⁵ at 44.1, 48 and 96 kHz, reproduced); at
  the cap that measure is −1.6·10⁻³ at every rate, so it is not the test.
- Synthetic elements, and Q6's overdamped physical elements: resistance, stiffness and mass
  realized to 10⁻¹². For the physical ones T1's T60 holds on each real pole with $|s|T/2$ up to
  0.17 (the bilinear design keeps its decay to $\mathrm{atanh}(x)/x$, within 1% there); a faster
  pole is warped by design, and T1's frequency criterion does not apply, since the element has no
  resonance (4.7).

### 6.2 Per bank (closed form, against the continuous model)

`bdsm::discrete_mobility` over the anchored modes plus the spring, against the continuous mobility of
the same modal model: the kept modes' continuous mobilities plus the ports' residual compliance as
a continuous spring. That isolates the discretization's error; the truncation's is ADR-0004 Q5's.

- The static compliance at every port pair, where the design makes it exact: to 10⁻¹² for a bank
  whose modes are all static-anchored and for a bank whose port spring carries the static
  correction (MA, MA-R); for MA-R+ to the projection's reported residual where it binds. A bank
  whose ports are resonance-anchored or plain with no such spring is not statically exact by
  design, and its modes are tested by their per-mode closed forms (6.1; 3.3's table): the strings'
  damper ports (resonance, decided 2026-12-06; each mode $(x/\sin x)^2$ too compliant there), the
  hammer's contact port and the case bank (plain, $(x/\tan x)^2$), and the M2 lumped board (2.2%
  too mobile at 10 Hz, pinned in `tests/cpp/test_string_key.cpp`). A Craig-Bampton string's static
  part at its boundary is exact through its constraint mode (4.2).
- A static-anchored bank (with its spring $C$): every entry $(i, j)$ of its mobility matrix, driving
  points and transfers, within the closed-form bound of 3.4 at every frequency up to 0.45 fs,
  $\sum_n [1 - u/\tan u + \sigma_nT\,u\,(1/\sin^2x_n - 1/x_n^2)]\,|w_{in}w_{jn}|\,|y_{c,n}| + (\tan u/u - 1)\,\omega\,|C_{ij}|$
  (worst measured ratio 0.867 at the 88 landing points as driving points and 0.897 on their transfer
  pairs, 0.897 and 0.924 on the 20 glue-line elements; `review/out/r2_landing_bound.txt`,
  `r3_glueline_bound.txt`, `review3/out/t2_transfer_bound.txt`). $|C_{ij}|$, not $C_{ij}$: the
  signed form would fail a correct bank where $C_{ij} < 0$ (5 glue-line pairs at 44.1 kHz, 3.4). It
  is a bound on the absolute error, normalized by the moduli of the modes' contributions, so it
  holds where the bank's contributions cancel. It replaces the first draft's relative bound per band
  ($1 - (\sin u/u)^2$ at the band's top plus the spring's warp times its share), a single mode's
  bound that fails for a bank (3.4). Its per-mode basis is verified on grids, not proven (3.4), for
  loss factors from 0 to 1.5; the test assumes every mode's loss factor in that range. The banks it
  applies to are inside it: the board's material, 0.01-0.03 (DESIGN.md L223; 0.02 for the in-plane
  modes studied), and the longitudinal modes' $\sigma = 10$/s (a loss factor of 0.008 at A0's first
  component and less above). A table outside it is tested like the other forms below until the bound
  is proven. A failure is either an implementation error or a counterexample to the bound; either
  comes back to this ADR's rule.
- The longitudinal components, per component: each transfer $s_k \to N_k$ within 1.01 times its
  inertia limit, $|N_d/N_c - 1| \le 1.01\,(1 - (x_k/\tan x_k)^2)$, over 20 Hz-16 kHz (measured at
  most 1.0015 times the limit, 627 components of the 64 keys that keep one, A0-C6, at 44.1, 48 and
  96 kHz; `review2/out/s3_components.txt`, p2's six keys in `review/out/r1_single_mode.txt` D);
  each $s_k \to e_k$ within its measured value rounded up to one significant figure
  (`theory/out/p2_longitudinal.txt` B).
- Every other form (plain, the resonance anchor alone, MA, MA-R, MA-R+): per third-octave band,
  the worst relative complex error within the measured value rounded up to one significant
  figure, to about 8 kHz at 48 kHz: the glue line's (`theory/derivation.txt` 9.5,
  `theory/out/p6_summary.txt` 1) and the landing points' (`theory/out/p4_bending_tails.json` C).
  Those were measured against the full continuous models (every mode dynamically); the test's
  first run records them against the same modal model and rounds them up the same way. Above
  about 8 kHz at 48 kHz the drive's own warp and the modes near the cap dominate every form, so
  there the test asserts the form's own discrete prediction, not the continuous one.

### 6.3 Time stepping against the closed form

The engine's response at a port to a periodic random effort equals the closed-form discrete
mobility to 10⁻⁹ (measured 3.0·10⁻¹², `theory/out/p0_verify.txt` 2). This catches implementation
errors the closed form cannot.

### 6.4 High-rate references (only where no closed form exists)

The reference uses the same anchors (a plain 192 kHz reference is itself +0.2 dB off the converged
one in $N_\text{dyn}$ at C4 below 1 kHz, an error as large as the force; 4.5), and the comparison
is a complex error, not an rms of dB differences (6.7).

For the longitudinal modes on the nonlinear string (M8): $N_\text{dyn}$, the modes' own force at the
bridge ($N(L)$ without the Kirchhoff-Carrier term, which every run computes exactly), against a
static-anchored reference at 4 times the rate the longitudinal modes are designed at (2 times at a
96 kHz host), per key and per band below 4 kHz (20 Hz-1 kHz and 1-4 kHz), at 44.1, 48 and 96 kHz.
For modes designed at the host's rate that is 4 fs (2 fs at 96 kHz: 176.4, 192 and 192 kHz), as
measured; for modes sub-stepped at $K$ (ADR-0002 6.10's components, designed at $Kf_s$; risk 5) it
is $4Kf_s$ ($2Kf_s$). The reference's rate is an integer multiple of the host's, so the reference is
read at the host's own sample instants (every 4th or 2nd sample, every $4K$th or $2K$th when
sub-stepped), as measured; a 192 kHz reference at 44.1 kHz would need a resampled or spectral
comparison, which was not run. The host-rate reference, 4 fs (2 fs at 96 kHz), would not do for a
sub-stepped key: at $K = 4$ ($K = 2$ at 96 kHz) it runs at the modes' own design rate, so every
$\rho_k$ below is 1, $E_\text{pred}$ is $-\infty$ dB and the threshold fails any run that is not
bit-identical to the reference, which a nonlinear string's is not, its transverse source differing
between the two rates; for larger $K$ it is coarser than the run, every $\rho_k$ above 1. At 4 times
the design rate the reference stays finer at every $K$: on C#5-C6 at a 48 kHz host its own inertia
error is 1.2-4.1%, 0.31-1.04% and 0.14-0.46% at $K$ = 1, 2 and 3, and the run's error against it
18-57%, 4.6-15.4% and 2.1-6.9%, beside 19-59%, 4.9-16% and 2.2-7.3% against the continuous
components (`review4/out/u1_substep_reference.txt`). The threshold is set per key and band by that
key's components: the predicted error plus 1 dB. The prediction carries each component's inertia
ratio through the reference's own per-component forces,
$$
E_\text{pred} = 10\log_{10}\frac{\sum_\text{band}\big|\sum_k(-1)^k(\rho_k - 1)\,\hat N_{k,\text{ref}}\big|^2}{\sum_\text{band}\big|\hat N_{\text{dyn},\text{ref}}\big|^2},
\qquad \rho_k = \frac{(x_k/\tan x_k)^2\ \text{at the components' design rate}}{(x_k/\tan x_k)^2\ \text{at the reference's rate}},
$$

with $\hat N$ the Hann-windowed spectra of the comparison. On the one-way model, with the modes
designed at the host's rate, the measured error is within 0.03 dB of $E_\text{pred}$ below 4 kHz on
all 64 keys that keep a component (A0-C6) at all three rates
(`review2/out/s2_longitudinal_keys_B.txt`; 4.5); for a sub-stepped key the prediction is not
measured yet, and the nonlinear-core ADR measures it with the margin below. $E_\text{pred}$ runs
from −54 dB (A0) to −4.9 dB (C6) at 48 kHz below 1 kHz, so no fixed threshold fits: the first
revision's −20 dB would fail a correct string on 26 keys at 48 kHz (G#3-B3 and D#4-C6, by up to
15 dB at C6) and on 27 at 44.1 kHz (by up to 16.4 dB at C6), and the three keys it was set from (A0,
C2, C4) left that out. The per-component closed forms of 6.2 test each transfer; this test checks
that the nonlinear string delivers them. The 1 dB margin is for the nonlinear string, whose source,
the transverse motion, differs between the two rates where the one-way model's does not: the
nonlinear-core ADR measures that difference and confirms the margin per key or sets its own. $N(L)$
is reported beside it, never tested alone: it dilutes $N_\text{dyn}$'s error by up to 20 dB at C4
and 80 dB at C6 below 1 kHz (4.5). This replaces the roadmap's 7.3 criterion, 2 dB rms, which C2
misses at 2.34 dB beside a −37.7 dB complex error. The first draft's test, $N(L)$ within −30 dB,
would have accepted about 32% (below 1 kHz) and 27% (1-4 kHz) error in C4's $N_\text{dyn}$, and 57%
at C6 (`review2/out/s2_longitudinal_keys_A.txt`: C6's $N(L)$ −84.9 dB beside $N_\text{dyn}$'s
−4.9 dB).

The references themselves carry error: up to 1.3-2.6% at 16 kHz on the glue line at 192 kHz even
with the static anchor (`theory/out/p3_inplane.txt` B), and in C6's $N_\text{dyn}$ its one
component's inertia ratio, 4.1% at 192 kHz and 4.9% at 176.4 kHz (4.5;
`review3/out/t1_longitudinal_keys.txt` B), so tests of the top band use closed forms or a higher
rate, and $E_\text{pred}$ is taken against the reference, its own ratio included.

### 6.5 Energy and passivity

- T3's 10⁻⁹ balance with every anchor and spring (measured about 10⁻¹⁵, 3.5).
- Every spring's smallest eigenvalue at least zero at plan time, by the projection; the plan reports
  how many eigenvalues it projected and the static residual.
- $H \ge 0$ throughout every test run.
- Craig-Bampton components keep $S > 10^{-6}M_{bb}$ with their anchors (`prepare()`).

### 6.6 The DESIGN.md row: T22 (Q7)

A new row after T21 (L580), the table's last row on this branch. ADR-0004's acceptance added no T
row, so this one took the next number, T22, at acceptance (L587 since; 8.6):

> | T22 | Mode anchors | per table and rate: static-anchored modes' poles bit-identical to pole matching and their static compliance within 1e-12 of the physical one; resonance-anchored modes, their weights scaled by sqrt(1 + (T Omega_n / 2)^2) with Omega_n the pole design's mapped frequency, with a peak conductance sigma T / tanh(sigma T) times the continuous mode's peak within 1e-9, every mode to 0.45 fs; synthetic elements' and overdamped physical elements' resistance, stiffness and mass within 1e-12 (T1's T60 holds on such an element's real poles with abs(s) T / 2 up to 0.17; it has no resonance for T1's frequency); the static compliance within 1e-12 at every port pair of each bank whose modes are all static-anchored or whose port spring carries the static correction (to the projection's reported residual where it binds), while banks whose ports are resonance-anchored or plain with no such spring are tested by their per-mode closed forms; against the same modal model, every entry (i, j) of a static-anchored bank's mobility matrix, driving points and transfers, within its closed-form bound at every drive frequency up to 0.45 fs (u = omega T / 2 for a drive at angular frequency omega), sum over modes of (1 - u/tan u + sigma_n T u (1/sin^2 x_n - 1/x_n^2)) times abs(w_in w_jn) times the modulus of the mode's continuous mobility per unit weight, plus (tan u/u - 1) omega abs(C_ij) for its spring's compliance C (verified on grids for loss factors 0-1.5, not proven), and every other bank's mobility per third-octave band within its measured threshold, its own discrete prediction above about 8 kHz at 48 kHz; longitudinal components' transfers within 1.01 times their inertia limit 1 - (x_k/tan x_k)^2 (x_k = omega_k T / 2 with T one step at the rate the component is designed at: 1/fs, or 1/(K fs) when sub-stepped at K), and on the nonlinear string (M8), per key and band below 4 kHz, their force at the bridge without the Kirchhoff-Carrier term within 1 dB above its predicted complex error against a static-anchored reference at 4 times the components' design rate (2 times at a 96 kHz host), read at the host's sample instants, each component's inertia ratio (x_k/tan x_k)^2 at its design rate over the reference's carried through the reference's own per-component forces; time-stepped responses equal to the closed-form discrete mobility to 1e-9; every port spring positive semidefinite at plan time; Craig-Bampton components S > 1e-6 M_bb; T3 holds (ADR-0005) |

### 6.7 Metrics

An rms of dB differences is dominated by notches and spectral valleys: C2's along-string force reads
2.34 dB rms at a −37.7 dB complex error (`theory/out/p2_longitudinal.txt` C;
`theory/derivation.txt` 9.3). The tests use complex errors and transfer functions.

---

## 7. Migration

### 7.1 Order

ADR-0004 Q9 and Q10 land as you approved them, Q10 with the code's factor, as Q1 (approved
2026-12-07) has it: `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$ on port and mic-velocity
weights, the factor ADR-0004 4.2 names for the dampers and applies to the board, whose written
$1/\cos x_n$ is its lossless limit (3.3; Q1's note on ADR-0004 4.2 and Q10 says so, 1.4), and
$x_{dn}/\sin x_{dn}$ on the mics' acceleration weights. With this ADR's role machinery Q10 acts on
resonance-role modes, the default role of a board table. The order below is the one you approved
with Q1 and Q2 on 2026-12-07. Two of its steps need ADR-0004 work that does not exist in the
engine yet: ADR-0004 Q5's residual spring (`core/` has no residual compliance, at fbf823b or on
the merged branch) and ADR-0004 Q1's landing-point ports (today's bank has at most 32 ports,
`ModalBank::kMaxPorts`).

**What lands when, as approved (2026-12-07).** In M3, in this order: the machinery, bit-identical,
and with or after ADR-0004 Q5's spring the spring's static correction, its projection and the
in-house eigensolver, off by default (step 1); ADR-0004 Q10 and Q9, each in its own commit (steps
2 and 3); Q2 on the stand-in's landing-point ports, once ADR-0004 Q5's residual spring and Q1's
ports exist (step 4); and ADR-0004 Q8's coupled table with the membrane, Q10 and Q2 on it (step
5), which the glue line's work follows. After M3, each through its own ADR and tests (step 6):
overdamped physical elements as they come, from M6 (Q6); the cavity modes at M7, in the air ADR
(Q4); the strings' longitudinal modes (Q3) and the plates' in-plane modes (Q4) at M8, in the
nonlinear-core ADR, which weighs and measures first sub-stepping the treble's longitudinal modes;
the hammer's port in the strings or hammer ADR, after its check under the nonlinear contact (Q5);
bores at M9; the FEM tables at M10 (Q2). The code comments that state the rule change with the
machinery (8.5).

1. **The machinery, bit-identical (M3, now that this ADR is approved).** The static anchor in the
   mass form and a per-mode role (default: plain), the `bdsmcore` bindings, and the tests of section 6
   that need no spring. The engine study built these in a scratch export: +101/−3 lines (95 of them
   non-blank) in 4 core files and one test file of 7 cases (`engine/out/anchor_core.patch`,
   `engine/out/anchor_tests.patch`), with no kernel, `StringLayout`, `Cluster` or `CBString`
   change. With them the 347 existing double tests of fbf823b pass unchanged, 354 of 354 with the 7
   new ones, and so do they in float (the merged branch has 350 tests; the scratch machinery was
   not re-run on it); an empty or all-plain role list gives the board bank bit for bit
   (`engine/builds/v0-double.ctest.log`, `va-double.ctest.log`, `va-float.ctest.log`;
   `engine/out/test_mode_anchor.txt` [board]). Then, with or after ADR-0004 Q5's spring: the
   spring's static correction with its positive semidefiniteness check and projection (default:
   off), the plan-time eigensolver, and their tests. Those are not written yet; the theory study
   prototyped them in Python (`theory/py/anchors.py`, `p4_bending_tails.py`). The static anchor's
   part is small, lets the tests cover every role from the start, and keeps the membrane's
   separate-bank route open.
2. **ADR-0004 Q10** (approved), its own commit: on resonance-role modes, the default role of a
   board table's modes, the port and mic-velocity weights times `warp_compensate_port`'s
   $\sqrt{1 + (T\Omega_n/2)^2}$, not $1/\cos x_{dn}$, which misses 6.1's 10⁻⁹ from 44-97 Hz up
   at loss factor 0.02 (3.3), and the mics' acceleration weights times $x_{dn}/\sin x_{dn}$.
3. **ADR-0004 Q9** (approved), its own commit: the strings' beta weights.
4. **Q2**, its own commit, once ADR-0004 Q5's spring and ADR-0004 Q1's landing-point ports
   exist: the static correction on in the board's spring, on the stand-in's landing-point ports,
   where 4.3 measured it, with the partials' pitch before and after (risk 7's numbers in the
   engine). Not on today's 32 segments: MA-R is indefinite on 16 of them (4.3), and they leave the
   board's path when ADR-0004 Q1's ports land.
5. **ADR-0004 Q8's coupled table** with the membrane: generated with the complete membrane
   flexibility (4.4), Q10 and Q2 on it, the projection's report per rate.
6. **Later**, each through its own ADR and tests: the cavity modes (M7, the air ADR), the strings'
   longitudinal modes and the plates' in-plane modes (M8, the nonlinear-core ADR: Q3, Q4), the
   hammer's port (the strings or hammer ADR: Q5), overdamped physical elements as they come
   (M6-M7: Q6), bores (M9), the FEM tables (M10).

In code the role defaults to plain, so each activation is its own commit with its own before and
after numbers. In the tables, once activated, the approved anchor is the default (accuracy first),
and the plain form stays only as a test reference, as ADR-0004 Q6 keeps the old high band until the
modal path passes (`engine/migration.txt` 1).

**Benchmarks** (CLAUDE.md: before and after numbers in every DSP commit, a benchmark for every
resonator and junction). Step 1 changes core DSP code too, so it is benchmarked like the
activations. Its first commit adds, bench only, the cases its later commits need a "before" for: in
`bench_board`, the mode designs (pole-matched and static-anchored, per mode), the board bank's build
(`init_board_bank` and `TwoAxisBridge::init`: designs, weights, $Y_0$) with an all-plain and an
anchored role list, and the MA-R+ spring's plan-time build (Gram sum and projection) at 32 and 468
rows. No existing case times a design or a bank build today (`bench_board`'s are the stand-in's
generation and the bank's step). Then every DSP commit of step 1 (the static anchor's designs in
`mode_design.hpp`/`.cpp`; the role read in `TwoAxisBridge::init`, `bridge.hpp`, and
`board_standin.hpp`: +101/−3 lines, 95 non-blank, in the scratch build; then the spring's static
correction, its projection and the in-house eigensolver) and every activation commit (steps 2-5)
carries `bdsm_bench`'s numbers before and after: those cases and `BM_BoardBank` (the step). The run
time is unchanged by construction and was measured so in the scratch build (the board's step
0.996-0.998 of today's), and the bank build +0.4-0.5% (5.6): T19's 15% strict gate is not near
either. The baseline comparison (`scripts/ci_local.sh bench` with `BDSM_BENCH_STRICT=1`) starts once
the double baseline is committed as `bench/baseline.json`, on a quiet machine before ADR-0003's P1
(PROGRESS open questions 18 and 23; the double switch's entry, merged as 80610cb, left it for then:
no `bench/baseline.json` exists at fbf823b or on the merged branch, and the job compares nothing).
Until then the before-and-after numbers stand alone. The in-house eigensolver is timed in the engine
before step 4, on ADR-0003 P1's quiet machine with the other plan-time figures
(`engine/migration.txt` 2).

### 7.2 Existing tests that change

| Step | Existing tests that fail | Why | Source |
| --- | --- | --- | --- |
| 1, the machinery | none of 347 | bit-identical | `engine/builds/va-double.ctest.log` |
| 2, ADR-0004 Q10 | 4: `test_bridge` "with zero rocking weights the vertical output is bit-identical to a vertical-only bridge"; `test_wire` "radiate() is the far field of the step's mean acceleration and velocity", "the stand-in through the bridge: its ports move as the cap does by Kirchhoff kinematics", "the synthetic board follows the same frame" | references built from the plain weights; a compensated port's flow differs from the cap's physical velocity by 0.01-2.8% | `engine/builds/v-q10.ctest.log`, `engine/out/variants.txt`, `engine/migration.txt` 5 |
| 3, ADR-0004 Q9 | 4: `test_cluster` "Craig-Bampton boundary constants are passive and match the residual mass" and "Craig-Bampton coupling G matches the analytic constraint-mode series"; `test_string_key` "a key whose fundamental is not below 0.45 fs is rejected before anything is built" (8 kHz); `test_contact` "T3 on hammer specs at the edge of the envelope" (11.025 kHz) | the first two pin the plain coupling constants; the last two meet 5.5's refusals at 8 and 11.025 kHz | `engine/builds/v-q9.ctest.log` |
| Stress test, every mode static (not a proposal) | 24, in four groups: Craig-Bampton refusals; the Craig-Bampton constants and causality; the dampers' exact-eigenvalue test; pinned levels (the M2 board, the case bank, one host-update drift check at 1.1·10⁻¹³ against its 10⁻¹³) | shows that the role assignment keeps the migration small | `engine/builds/v-static_all.ctest.log`, `engine/out/variants.txt` |

The Python tests were not run on the variants (each needs its own `bdsmcore` build). Q9 and Q10
re-baseline the render-based tests when they land (`test_m2_string`, `test_m3_bridge`); T6's
uncoupled string cannot change (`engine/migration.txt` 2).

### 7.3 ADR-0003's levels, the gate, the digests and T21

- **An anchor is neither Level 0 nor Level 1.** Level 0 keeps every bit for a fixed plan; Level 1
  keeps the equations and rounds them differently, through the accuracy gate; ADR-0003 2.1
  excludes "anything that changes the physics". An activated anchor changes the plan's
  coefficients, the discretized equations, by design. It lands on its own approval (this ADR, or
  ADR-0004 Q9 and Q10), alone, with its before and after numbers, and is accepted by its tests
  (section 6), not by the gate: the gate's reference is the same equations in higher precision,
  which an anchor does not keep.
- **The machinery** (7.1, step 1) is bit-identical: no gate and no re-baseline.
- **T21 and the frozen reference** cannot see an anchor: it is plan data that the new step and the
  `ReferenceCluster` read alike.
- **Golden digests and T20: an amendment of ADR-0003 7.3 (Q1).** The digests exist from ADR-0003's
  A8 on, and ADR-0003 7.3 lets them change "only through an approved Level-1 change that has passed
  the accuracy gate"; it re-baselines T20 "once per approved Level-1 change, after its gate
  passes" (ADR-0003 at 160c4df, L2198-2200 and L2227-2229). An activation is neither: it is an
  approved change of the discretization. So this ADR adds a second route, which you approved with
  Q1 on 2026-12-07: an approved discretization change (this ADR's activations; ADR-0004 Q9 and Q10
  if they land after A8) re-baselines the digests and T20 once, alone in its own commit with its
  before and after numbers, accepted by its own tests (section 6), never together with a Level-1
  change, so the gate's comparisons stay clean (`engine/migration.txt` 2-3; the text is in 8.5).

### 7.4 The double audio path

Every anchor is computed in double at plan time already (`ModeCoeffs`), and the double audio path
stores it without a float rounding. Nothing needs extended precision: $m'$ is at least 0.050 $m$ (at
the cap) and $y_0$ at most 19.95 times the pole design's, far from subnormals. $\delta$ and $c_q$
are the pole design's bits, so T1's accuracy holds. Any float target, the non-default float
configuration or an embedded build that keeps float, rounds the anchored coefficients once, as it
rounds today's. The Cortex-M7 build's precision "is chosen for that target when it is measured,
double preferred for consistency" (DESIGN.md L77 and L634 at 160c4df, your OK of 2026-12-07;
ADR-0003 2.1's float rows and 13), so it may keep float until it is measured. That stays safe: $y_0$
is at most 19.95 times the pole design's and $m'$ at least 0.050 $m$, far from float's subnormals
and overflow, and $\delta$ and $c_q$ are the pole design's values before that one rounding
(`engine/migration.txt` 3).

### 7.5 Control-rate changes

**Amended 2026-12-23 by ADR-0013 and ADR-0014 (not built yet).** A live retune takes the
anchor at the hammer anew at each strike and leaves the weights at the bridge as the plan
has them (ADR-0013 6.2). A morph rebuilds nothing while the sound runs: it goes through
versions prepared in the background (ADR-0014 4.6), each with its spring and its projection
as described below.

The gains depend on $x_n$. A Tier B change of a mode's frequency (M4's retunes, a wood morph)
recomputes its anchor, about one design per mode (14.6 ns); a static-role mode's $m'$ moves with it,
and the change of stored energy is booked as parametric work (ADR-0002 3.6's rule). Q9's beta
weights move with tension; the host updates already stage $S$, $Z$ and $G$ changes with tension.

A board morph recomputes the spring and its projection at every morph step. DESIGN.md L225's
morph interpolates neighbouring tables, and ADR-0004 6.8 has each morph step interpolate every
per-mode value and rebuild the bank; the spring is then formed from that step's table, its
$C_\text{exact}$ interpolated like every other per-table value and its kept modes' static
compliance taken from the rebuilt designs, and projected. Its static compliance is then exact for
each step's table wherever the projection does not bind. That costs about 1-2 s per morph step at
468 rows at 48 kHz in the engine (an estimate, 5.4), beside the host matrix's refresh of about
0.7 s, so it runs as ADR-0004 6.8 requires of the morph's bank rebuild: spread over ticks or on a
worker, landing at a plan-fixed tick. Interpolating the neighbouring tables' projected springs
instead would be an idealization: a convex combination of positive semidefinite springs stays
positive semidefinite, but its static compliance is exact only at the tables (derived;
`engine/migration.txt` 1 for the per-mode part). It is not proposed. If a morph's timing ever
cannot take the recompute, that idealization comes back to you as one, with its error measured.

---

## 8. Text

The lines as they read on the merged branch (`milestone/m3` at ac776bb) before acceptance, each
checked there; they read the same at fbf823b except where 8.5 says (DESIGN.md L221-L223 and L523;
ADR-0003 and ADR-0004, merged since). Each was to change only if the questions named were
approved, a declined question dropping its clause. All seven were approved on 2026-12-07, so every
proposed text and note below was applied at acceptance as written (8.6).

### 8.1 DESIGN.md L71 (Q1, Q2, Q6)

Current:

> | Mode discretization | Bilinear transform with per-mode pole matching, so every port stays passive. Synthetic, non-modal elements (the soundboard's high-band elements) use the bilinear design without pole matching: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6) |

Proposed:

> | Mode discretization | Bilinear transform with per-mode pole matching, so every port stays passive and every mode's frequency and decay are exact. Each mode's level is set at plan time by an anchor, a gain that leaves its poles bit for bit, chosen by where its role drives it (ADR-0005): the ports that drive modes at their resonances (the dampers', the strings' coupling to the bridge, the board's ports) and the board's mics have their weights compensated for the frequency warping, the modes keeping their modal mass; modes driven far below resonance through an internal coupling take a corrected mass, with the exact static stiffness. A bank's port spring also carries its kept modes' static correction, projected to stay passive: the ports' static compliance is exact wherever the projection does not bind, and the plan reports the residual. Synthetic, non-modal elements (the port springs; ADR-0002's high-band elements while they remain), and heavily damped physical elements with two real poles built from M6 on, use the bilinear design without pole matching instead: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6; ADR-0005). The M2 lumped board keeps pole matching (ADR-0001 2.3) |

The current parenthesis, "(the soundboard's high-band elements)", goes stale when ADR-0004 Q6
removes them; the proposed one survives that. Q2's clause is the port spring's sentence; Q6's is
"and heavily damped physical elements with two real poles built from M6 on" with the M2 board's
sentence.

### 8.2 DESIGN.md L128 (Q1-Q6)

Current:

> - Trapezoidal (bilinear) rule per mode, with pole matching: choose the continuous parameters so the discrete poles land exactly on exp((-sigma\_n +/- i omega\_dn) T). Frequency and decay are exact. Synthetic, non-modal elements (the soundboard's high-band elements) are the one exception: they use the bilinear design without pole matching, so their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6).

Proposed:

> - Trapezoidal (bilinear) rule per mode, with pole matching: choose the continuous parameters so the discrete poles land exactly on exp((-sigma\_n +/- i omega\_dn) T). Frequency and decay are exact. Away from its poles a pole-matched mode is warped (x\_n = omega\_n T / 2): with its modal mass and plain weights its static stiffness is (tan x\_n / x\_n)^2 times the physical one and its conductance at resonance cos^2 x\_n times (in the lossless limit; x 2.74 and 0.25 for a 16 kHz mode at 48 kHz); far above resonance its mass line is exact only relative to a trapezoidal mass. The poles depend on neither the mass nor the weights, so each mode's level is set at plan time, at no run-time cost, by the exactness anchor of its role, a gain that leaves the poles bit for bit (ADR-0005):
>   - resonance, at the ports that drive modes at their resonances (the dampers' ports, decided 2026-12-06; the strings' coupling to the bridge and every board port and mic, ADR-0004 Q9 and Q10): the modal mass; each port weight and each mic velocity weight multiplied by sqrt(1 + (T Omega\_n / 2)^2), Omega\_n the mapped frequency the pole design realizes, sqrt(stiffness / mass) (1 / cos x\_n in the lossless limit); each weight read through an acceleration (a string's coupling to its bridge, a mic's acceleration term) multiplied by x\_dn / sin x\_dn, x\_dn = omega\_dn T / 2 = pi f\_dn / fs from the damped frequency f\_dn the table stores (ADR-0004's x\_n). Conductance, power and velocity at resonance are exact in the lossless limit; with loss the peak conductance is sigma\_n T / tanh(sigma\_n T) times the continuous one (1 + 2.7e-4 at 0.45 fs for loss factor 0.02). The hammer's contact port stays plain until the strings or hammer ADR checks this anchor there under the nonlinear contact (ADR-0005 Q5);
>   - static (modes driven far below resonance through an internal coupling: the strings' longitudinal modes, the plates' in-plane modes of the nonlinear core): the mass m'\_n = m\_n omega\_n^2 / Omega\_n^2 (Omega\_n the mapped frequency the pole design realizes, omega\_n^2 = omega\_dn^2 + sigma\_n^2). The poles stay exact, bit for bit, and the static stiffness is the physical one for any damping; the energy uses m'\_n and the physical stiffness.
>
>   Synthetic, non-modal elements, and heavily damped physical elements with two real poles (overdamped) built from M6 on, take the bilinear design without pole matching instead, which is not an anchor: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6; ADR-0005). For such a physical element T1 covers each real pole with abs(s) T / 2 up to 0.17, whose decay the bilinear design keeps within 1%. A physical element with an underdamped resonance, however damped, keeps pole matching with its role's anchor. The M2 lumped board keeps pole matching (ADR-0001 2.3).
>
>   A bank whose ports carry a spring (ADR-0004's residual compliance on the board's tables; a cavity bank where the air ADR adds one) puts into it the omitted modes' compliance plus the kept modes' static correction, the physical static compliance minus the discrete one, projected onto its positive semidefinite part at plan time so that it stays passive: the ports' static compliance is exact wherever the projection does not bind, and the plan reports the residual. A bank driven below resonance through ports carries its static part the same way. A Craig-Bampton component's static part at its boundary is exact through its constraint mode. A mode table names each mode's role. A board table that names none is resonance-anchored (ADR-0004 Q10); any other table that names none keeps the modal mass and plain weights. Tables are tested by mobility at their anchors, not only by their poles.

Each question's clause: Q2 the spring's static correction; Q3 the static bullet's longitudinal
modes; Q4 the plates' in-plane modes and the bank driven through ports; Q5 the hammer's sentence;
Q6 "and heavily damped physical elements with two real poles (overdamped) built from M6 on" with the
T1, underdamped-resonance and M2 board sentences.

### 8.3 DESIGN.md L123 and the test table (Q1, Q7)

- L123, current: "m\_n is the modal mass for the chosen shape normalization; the offline tools write
  it into every mode table." Proposed addition: "A static-anchored mode runs with
  m'\_n = m\_n omega\_n^2 / Omega\_n^2, computed at plan time; the table keeps m\_n (ADR-0005)."
- The test table: 6.6's row.

### 8.4 ADR-0001 (Q1, Q6)

Every note is Q1's except Q6's: section 10's note, the header's mention of it and the second 2.3
note's sentences on heavily damped elements. Q3 uses the static anchor these notes describe and
adds no sentence of its own.

- **Header (L3-7)**, add: "and amended by ADR-0005: 2.2, 2.3, section 10's decision on heavily
  damped modes, and sentences of 3.2, 3.3 and question 10".
- **2.2, after L161-163** ("... the poles themselves are exact."), append:

  > **Amended by ADR-0005.** The mass and the weights do not enter the poles: $c_q = p/T$,
  > $\delta = s - p$ and $c_v$ depend on $s$ and $p$ only; the mass enters only
  > $y_0 = T(4 - 2s + p)/(4m)$ and the energy's coefficients, and the weights only the port
  > quantities (2.4). So a mode's level is chosen after its poles, by its role's exactness anchor:
  > plain (the modal mass and plain weights, this section's design), resonance (the modal mass;
  > port weights multiplied by $\sqrt{1 + (T\Omega/2)^2}$, which is $1/\cos x$ in the lossless
  > limit, $x = \omega T/2$ with $\omega^2 = \omega_d^2 + \sigma^2$; weights read through an
  > acceleration multiplied by $x_d/\sin x_d$, $x_d = \omega_dT/2$, ADR-0004's
  > $x_n = \pi f_n/f_s$) or static (the mass $m' = m\omega^2/\Omega^2$). Each makes the mode
  > exact at one frequency only: far above resonance relative to a trapezoidal mass, the ratio
  > tending to $u/\tan u$ there ($u = \omega_\text{drive}T/2$; plain); at its peak in the lossless
  > limit, the peak ratio being $\sigma T/\tanh\sigma T$ with loss (resonance); or at DC, for any
  > damping (static). One mode cannot carry two: with $m'$ its conductance at resonance is
  > $(\sin x/x)^2$ of the continuous one, and with compensated weights its static compliance is
  > $(x/\sin x)^2$ of it. ADR-0005 assigns the anchors by the mode's role and adds the ports'
  > static correction.

- **2.3, after L176-178** ("... negligible for low modes."), append:

  > **Amended by ADR-0005.** With the static anchor the mass is $m' = k/\Omega^2$,
  > $k = m(\omega_d^2 + \sigma^2)$, computed from the same $s$ and $p$ as
  > $m' = kT^2(4 - 2s + p)/(4p)$. Then $m'\Omega^2 = k$, the discrete static compliance
  > $y_0/c_q$ is $1/k$, and the conserved quantity is $\tfrac12(m'v^2 + kq^2)$: the physical energy
  > under a static load and when ringing at the mode's resonance. The audits use it as stored, and
  > the balance above holds term by term with $m'$ in place of $m$. A port spring that carries the
  > kept modes' static correction (ADR-0005; ADR-0004's residual compliance) stores
  > $\tfrac12e_s^\mathsf TCe_s$ and balances exactly for any symmetric $C$, positive semidefinite or
  > not, so its passivity is checked at plan time, not by the audit.

- **2.3, after L194-198** ("... would need its own ADR."), append:

  > **Amended by ADR-0005**, which is that ADR. Its static anchor is this mass correction, given to
  > the modes a table names static: modes driven far below resonance through an internal
  > coupling. The M2 lumped board keeps this section's design, as accepted on 2026-12-01 (section
  > 10). Heavily damped physical elements built from M6 on, those with two real poles (a fast real
  > pole as above), take the bilinear design instead (ADR-0002 5.4's, for synthetic elements;
  > ADR-0005 Q6): mass, damping and stiffness exact, each real pole's decay rate
  > $\mathrm{atanh}(x)/x$ of the physical ($x = |s|T/2$; within 1% up to $x = 0.17$, so T1 covers
  > the slow pole), the fast pole frequency-warped; for the 2 g element above, 1.000 of the
  > physical mobility to 3 kHz and 0.999 at 10 kHz at 48 kHz, its fast pole at $z = -0.82$. An
  > element with an underdamped resonance, however damped, keeps pole matching with its role's
  > anchor. Every table is tested by mobility at its anchors.

- **3.2, L287**, current: "$H_s$ uses $k_n = m_n\Omega_n^2$ (mapped), consistent with the bank."
  Add: "(a static-anchored mode: $m'_n$ and the physical $k_n$; ADR-0005)".
- **3.3, L337-340**, after "... $K_{bb} \ge 0$ and $Z_s > 0$.", add: "An anchor that lightens a mode
  (static) or raises its coupling weight (resonance: ADR-0004 Q9's $x_n/\sin x_n$,
  $x_n = \pi f_n/f_s$) lowers $S$;
  prepare() judges the stored values, so it judges every anchor (ADR-0005)."
- **Question 10, L1333-1335**, current: "**Mapped energy.** Audits use $m\Omega^2$ (section 2.3)."
  Add: "(a static-anchored mode: $m'$ and the physical $k$; ADR-0005)".
- **Section 10, L1532-1533**, after "heavily damped modes as in 2.3 (accepted for the board; later
  tables are checked by mobility)", add: "(amended by ADR-0005 Q6: heavily damped physical
  elements with two real poles built from M6 on take the bilinear design, still checked by
  mobility; the board keeps 2.3's design)".

### 8.5 Elsewhere

- **DESIGN.md L523 (Q1)**, current on the merged branch (since 160c4df): "Mode tables: `.bdsmt` binary
  (magic, version, counts, physical units independent of sample rate; float64 arrays) with a JSON
  sidecar." Add: "Each mode's role (ADR-0005) is stored with its mode, one byte per mode, rate-free;
  the factor it selects is computed per rate at plan time." The role is plan data that changes
  results, so it sits in the content-hashed binary, not in the sidecar. The clause leaves the
  arrays' precision as it is: "float64 arrays", your choice of 2026-12-07 (ADR-0003 13, applied in
  ac68fef; at fbf823b the line read "float32 arrays").
- **ADR-0002 5.4, L831-833 (Q1, Q2, Q6)**, current: "The bilinear design departs from 2.3 and from
  DESIGN.md's "per-mode pole matching" (L71), for synthetic, non-modal elements only (Q6(c)).
  Board, string and case modes keep pole matching." Proposed: "The bilinear design departs from
  2.3 and from DESIGN.md's "per-mode pole matching" (L71), for synthetic, non-modal elements only
  (Q6(c)), and, from M6 on, for heavily damped physical elements with two real poles (amended by
  ADR-0005 Q6). Board, string and case modes keep pole matching, with ADR-0005's anchors: the
  strings' transverse modes the resonance anchor at the dampers' ports and at the bridge
  coupling, the board's modes at every port and mic (the dampers; ADR-0004 Q9 and Q10), the
  board's port spring the kept modes' static correction; case modes plain until M10's case table
  names their roles." Q6's clause is "and, from M6 on, ... ADR-0005 Q6)"; Q1's and Q2's the
  anchors' sentence.
- **ADR-0002 1.2, L74 (Q6)**, after "heavily damped physical modes as in 2.3 (synthetic elements:
  Q6(c))", add: "(amended by ADR-0005 Q6: from M6 on, heavily damped physical elements with two
  real poles take the bilinear design)".
- **ADR-0003 7.3 (Q1)**, as merged (unchanged since 160c4df). L2198-2200, after "they change only
  through an approved Level-1 change that has passed the accuracy gate (2.1)", add: "or through an
  approved change of the discretization (ADR-0005), landing alone in its own commit with its before
  and after numbers, accepted by its own tests, never together with a Level-1 change". L2227-2229,
  after "re-baselined once per approved Level-1 change, after its gate passes", add: "and once per
  approved change of the discretization (ADR-0005), in its own commit".
- **ADR-0004 (Q1, Q2)**, by notes appended where the text stands, as this ADR amends ADR-0001; no
  question's body is reworded, since ADR-0004 12 keeps each question's text as asked, with its
  answer added. As merged (4951334; the file is 144e7c8's):
  - after 4.2's list of the board's factors (L848-851) (Q1): "**Amended by ADR-0005 Q1.** The
    factor on port weights and on the mics' velocity weights is `warp_compensate_port`'s
    $\sqrt{1 + (T\Omega_n/2)^2}$, with $\Omega_n$ the pole design's mapped frequency,
    $\sqrt{\text{stiffness}/\text{mass}}$; $1/\cos x_n$, $x_n = \pi f_n/f_s$, is its lossless
    limit. With loss the code's factor gives each mode a peak conductance $\sigma T/\tanh\sigma T$
    times the continuous one (1 + 2.7·10⁻⁴ at the cap for loss factor 0.02), so the port flow,
    power and velocity below are the continuous ones at resonance within that factor;
    $1/\cos x_n$ misses it (ADR-0005 3.3). The acceleration weights' $x_n/\sin x_n$ is
    unchanged.";
  - after Q10's answer (L3241-3242) (Q1): "**Amended by ADR-0005 Q1:** the factor on port and
    mic-velocity weights is `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, of which
    $1/\cos x_n$ is the lossless limit (4.2's note)." 1.3's table (L294), Q10's proposal
    (L3211-3215) and 12's table (L2828) say what 4.2 says, so they keep their text and the two
    notes carry the amendment;
  - after 3.3's last paragraph: "**Amended by ADR-0005 Q2.** The residual spring also carries the
    kept modes' static correction: the ports' complete static compliance minus the kept discrete
    modes' own, projected onto its positive semidefinite part at plan time so that it stays passive
    (ADR-0005 3.6, 5.4). Its form, run-time cost and place in the step are unchanged.";
  - after Q5's answer (L3061-3062): "**Amended by ADR-0005 Q2:** the residual compliance also
    carries the kept modes' static correction, projected to stay passive (3.3's note).";
  - after Q8's answer (L3170-3173) and after "Waiting for you" (L3348-3350): "**Amended by
    ADR-0005 Q2:** in ADR-0004's design the in-plane modes enter the coupled table, whose static
    part at the landing points ADR-0005 Q2's spring makes exact wherever its plan-time projection
    does not bind (the plan reports the residual); no mode of that table takes the static anchor
    (ADR-0005 4.4). With ADR-0005 accepted, the glue line's work follows ADR-0005
    7.1: the coupled table with the membrane, generated with its complete flexibility, ADR-0004
    Q10 and ADR-0005 Q2 on it (step 5), once ADR-0004 Q5's residual spring and ADR-0004 Q1's
    landing-point ports exist (step 4)." The notes are applied at acceptance, so they say what
    holds from then on; until then the glue line waits for this ADR's approval, as ADR-0004's
    records say. The header (L32-34), the introduction (L167-169), 1.1 (L221-223), 1.2
    (L249-253), 1.3's table (L292), 3.2 (L634-635), 12's table (L2826), Q8's proposal
    (L3151-3157) and 13.13's record of the acceptance (L3740-3743) say what Q8's answer says, so
    they keep their text and the two notes carry the amendment;
  - after risk 7 (L2711-2722): "Measured in ADR-0005 4.3.";
  - DESIGN.md L223 as ADR-0004's acceptance applied it (6d13036; on `milestone/m3` since
    4951334): "The omitted modes' residual compliance is added at every rate" becomes "The omitted
    modes' residual compliance, plus the kept modes' static correction projected to stay passive
    (ADR-0005), is added at every rate".
- **PROGRESS.md's ADR-0004 entry (Q2)**: at acceptance its "Waiting for you" (L99-101: "The glue
  line's in-plane modes wait for its static anchor") gains the note on ADR-0004's Q8 answer above.
  The status paragraph (L38-41: the glue line "waits for the core ADR, ADR-0005, drafted on
  `adr/0005` for your approval") is true until then; the acceptance rewrites it with this ADR's
  answers, as ADR-0004's acceptance wrote it (6d13036), and the glue line then follows 7.1.
- **PROGRESS.md open question 9** (settled 2026-12-01) gains: "Amended by ADR-0005: heavily
  damped physical elements with two real poles built from M6 on take the bilinear design (ADR-0005
  Q6); the M2 board keeps ADR-0001 2.3's design; every table is tested by mobility (ADR-0005
  section 6). The mass-corrected design this question names is ADR-0005's static anchor, for
  modes driven far below resonance through an internal coupling, not for heavily damped
  elements." Q6's clause is the first sentence, which points to Q7's tests; Q1's the second, as
  in ADR-0001 2.3's note (8.4).
- **Code comments** that state the rule (with the machinery, step 1): `mode_design.hpp:27-29`
  ("modal mass m", "mapped stiffness m Omega^2 (energy uses this)") and `:52-60`
  (`design_bilinear_mode`: "Bilinear design for synthetic, non-modal elements (ADR-0002 5.4,
  Q6(c))", "Board, string and case modes keep pole matching", which gain the overdamped physical
  elements of Q6 and the anchors); `modal_bank.hpp:540, :552` ("Mapped stiffness", "Stored energy
  sum m/2 (v^2 + Omega^2 q^2)"); `string_modes.hpp:155-163` (`warp_compensate_port`: "The port's
  flow then is no physical velocity: use it for a loss element only", which the resonance anchor's
  general use contradicts; it becomes "The port's flow is then the mode's velocity scaled by
  sqrt(1 + (T Omega_n / 2)^2), 1/cos x_n in the lossless limit: exact at the mode's resonance in
  the lossless limit (its peak conductance sigma T / tanh(sigma T) of the continuous one with
  loss), (x_n/sin x_n)^2 too compliant far below it. Use it where the port drives the mode at
  resonance (ADR-0005's resonance anchor)") (`engine/text_changes.txt` F).
- **Unchanged, checked:** DESIGN.md L124 (physical state), L129 (positive-real ports: they hold for
  any $m' > 0$ and any weights), L130-137 ($y_0$, $Y_0$, the energy), L213 (the dampers'
  compensation, the resonance anchor's decided use), L465 (Tier B functions), L560-561 (T1, T2:
  T1 applies to pole-matched modes as written; for Q6's overdamped elements it covers each real
  pole with $|s|T/2$ up to 0.17, which the T22 row states, 4.7), L652 (L651 at fbf823b; the risk
  "a wrong y0 or constraint mode silently breaks energy balance": the audit cannot see a wrong
  anchor either; section 6 is the guard), L719 (L718 at fbf823b; CLAUDE.md's rule)
  (`engine/text_changes.txt` F). ADR-0004's DESIGN.md text, on `milestone/m3` since 4951334
  (L221-L223; L224 already read as it words it), names the resonance anchor's approved uses
  (L221's sentence for Q9; L223's "Port and mic weights are compensated for the bilinear rule's
  frequency warping" for Q10) without stating a factor, so it holds as it is under Q1, but for
  L223's residual sentence, which Q2 amends (above). ac776bb's L599 and L642 (Windows dropped)
  touch no line cited here.

### 8.6 Applied at acceptance (2026-12-07)

All seven questions were approved, so every clause of 8.1-8.5 was applied, in the acceptance
commit on `adr/0005` (after 9a63097, with `milestone/m3` at ac776bb merged in). Each target was
first checked against the text 8.1-8.5 quote as current or name as the place to follow; every one
read as quoted, and each text was applied as written (the places as they stand after the
acceptance's check, 12.7):

- DESIGN.md: L71 replaced (8.1); L128 replaced by 8.2's bullet, seven lines (L128-L134), so every
  later line moved down by 6; L123's sentence appended (8.3); in L223 "The omitted modes' residual
  compliance is added at every rate" replaced as 8.5 words it; L523's sentence added after "with a
  JSON sidecar.", "float64 arrays" kept (L529 since); 6.6's row added after T21 as T22 (L587
  since; DESIGN.md has 751 lines).
- ADR-0001 (8.4): the header's clause after "(merged to `main` in PR #1)"; the notes after 2.2's
  L161-163 and 2.3's L176-178 and L194-198, each a paragraph of its own; 3.2's parenthesis at the
  end of L287's sentence; 3.3's sentence after "$Z_s > 0$."; question 10's parenthesis after
  "(section 2.3)"; section 10's after "later tables are checked by mobility)".
- ADR-0002 (8.5): 1.2's parenthesis after "(synthetic elements: Q6(c))" (L74); 5.4's two sentences
  (L831-833) replaced.
- ADR-0003 7.3 (8.5): the clause after "the accuracy gate (2.1)" (L2200) and the one after "after
  its gate passes" (L2228), set off by a comma.
- ADR-0004 (8.5): the notes after 3.3's last paragraph, after 4.2's list of the board's factors
  and after "Waiting for you", each a paragraph of its own; after Q5's, Q8's and Q10's answers,
  each a bullet of its own beside the answer; risk 7's note appended to the risk's last sentence.
  No question's text changed.
- PROGRESS.md (8.5): the note on ADR-0004's Q8 answer appended to the ADR-0004 entry's "Waiting
  for you"; the status paragraph rewritten with this ADR's answers; open question 9's note, a
  bullet of its own; and this ADR's entry.
- Not at acceptance: the code comments of 8.5 change with the machinery (7.1, step 1). The physics
  roadmap's 7.3 row, which section 6 and T22 replace, is replaced in the roadmap's revision 14
  (gitignored).

---

## 9. Risks

1. **MA-R+ is untested on the explicit bridge's coupled table**, with or without the membrane. The
   bare board's landing points stand in. It needs the generator's complete static solve at the
   landing points, and the membrane needs its own reduction or a larger machine first (ADR-0004
   Q8). Mitigation: the plan-time report (6.5), the tests by mobility (section 6), the hybrid as Q2's
   fallback, brought back to you with the numbers if the projection binds more there.
2. **The projection binds on bending ports.** On the bare board's landing points it leaves up to
   0.072 cent of pitch error at 48 kHz and up to 5.1% of driving-point mobility error below 4 kHz at
   C6-C8, where MA-R would leave 0.012 cent and 0.24% (4.3). The projection here is the plain one
   (the nearest positive semidefinite spring); one weighted by the exact static compliance, or a
   passive completion that moves only the modes whose overshoot cannot be covered, may bind less.
   Neither is measured.
3. **The mics.** The spring corrects the ports, not the radiation: far below resonance a
   resonance-anchored mode still radiates its $(x/\sin x)^2$ static overshoot. Unmeasured; expected
   small, since stiffness-controlled tails radiate little.
4. **The hammer's port (Q5).** The nonlinear contact with anchored weights is unmeasured; the
   contact's force and duration depend on the string's mobility at the contact.
5. **The longitudinal modes' inertia error.** With the static anchor each component of the bridge's
   along-string force keeps $(x_k/\tan x_k)^2$ in its inertia term at the rate it is designed at,
   4.7% at C4's k=1 and 19-63% at each key's top component at 48 kHz. The modes' own force
   $N_\text{dyn}$ is then, against a static-anchored reference at 4 fs below 4 kHz, 5-8% off at C4
   at 48 kHz (against 192 kHz; 6-9% at 44.1 kHz, against 176.4 kHz), and more up the keyboard, where
   fewer components remain, nearer the cap: 8-12% on G#3-E4 below 1 kHz, 16-40% on F4-C5 (B4's two
   components partly cancel), and 18-57% on C#5-C6, one component each at its inertia ratio (21-66%
   at 44.1 kHz; 4.5). $N(L)$ hides it under the exact Kirchhoff-Carrier term, by up to 80 dB at C6.
   With exact poles and an exact static term that is the passive limit of a per-mode form at the
   design rate (3.7). The accurate route for the treble is a higher design rate: longitudinal modes
   sub-stepped as ADR-0002 6.10's components, designed at $Kf_s$ with the host's mode set, which
   take C#5-C6's inertia error against the continuous components from 19-59% to 4.9-16% at $K = 2$
   and 2.2-7.3% at $K = 3$ at a 48 kHz host (against the same reference, itself 1.2-4.1% off on
   these keys: 18-57%, 3.7-12.6% and 1.0-3.3%; 4.5; `review3/out/t1_longitudinal_keys.txt` B); 6.4's
   test then takes its reference at 4 times the design rate. The nonlinear-core ADR weighs and
   measures that route first, with its cost and its effect on the nonlinear string, and settles the
   Craig-Bampton collision (4.5). Bounding the error's audible effect instead (phantoms, precursor)
   is only the fallback: if that ADR does not take the accurate route, the bound comes back to you
   with its numbers.
6. **The top of the band.** Above about 8 kHz at 48 kHz every form keeps large errors on the glue
   line: in the 16 kHz band 36-61% with MA-R and 83-91% with the static anchor; at 96 kHz 1.5-4.8%
   and 8.2-10% (`theory/out/p6_summary.txt` 1). The causes are the drive's own warp and the modes
   near the cap; only higher rates reduce them.
7. **Every table, port set and rate needs the plan-time check.** The MA-R spring failed on the bare
   landing points and may fail elsewhere; MA-R+ handles that case, at 2's cost.
8. **An eigensolver in the core** (5.4): in-house code to write, test and keep deterministic, about
   1-2 s per table and rate at 468 rows at 48 kHz with the spring's Gram sum (an estimate).
9. **Control-rate changes** (7.5): every board morph step recomputes the spring and its projection,
   about 1-2 s at 468 rows at 48 kHz (an estimate), spread over ticks or on a worker as ADR-0004
   6.8 requires of the bank rebuild; a retuned static-role mode's parametric work. Neither is
   measured yet.
10. **Static-role modes near the cap carry up to 19.95 times the pole design's $y_0$.** In the
    stress test one rank-one host-update drift check moved from below 10⁻¹³ to 1.1·10⁻¹³. Measure the
    host system's conditioning on the first real static-role bank (`engine/migration.txt` 4).
11. **The audit cannot see a wrong or doubled anchor** (3.5). Only the tests by mobility guard it;
    they run on every table at every rate.
12. **The trapezoidal spring's pole at $z = -1$.** Nyquist content in the solved efforts can drive it
    resonantly; this belongs to ADR-0004 6.9's implementation, unchanged by its value
    (`theory/derivation.txt` 1.3).
    **Corrected 2026-12-23** (with ADR-0012, approved by the owner that day): it does ring
    (ADR-0012 3.6). Modes with a little loss take the spring's place, and the risk is gone
    (ADR-0004 3.3).
13. **The in-plane model's idealizations:** shear-diaphragm edges; the board alone in-plane (the
    ribs' in-plane area left out, their mass included); the foot a line, where a 28 mm foot cuts the
    residual's share of the glue line's static compliance from 0.20 to 0.06 (15 mm element, 48 kHz);
    the stand-in's geometry (`theory/derivation.txt` 9.2).
14. **Q9 at 8 and 11.025 kHz** refuses 4 and 2 keys (5.5); two existing tests change (7.2).
15. **Measured on a loaded machine.** The plan-time figures need ADR-0003 P1's quiet machine.

---

## 10. Alternatives

| | Alternative | Why not | Evidence |
| --- | --- | --- | --- |
| A | Plain pole matching everywhere (today) | Not a model but the discretization's error: static stiffness up to 20 times too large and conductance at resonance down to 0.024 at the cap; the longitudinal modes' residual tension ×1.09-270 (48 kHz, the 64 keys that keep a component), the glue line's composite fraction +9.4% at 1 kHz, the landing points' pitch up to +0.50 cent | 2.2, 4.3-4.5 |
| B | The static anchor everywhere | Resonance-driven modes keep $(\sin x/x)^2$ of their conductance (0.684 at 16 kHz at 48 kHz); the strings' Craig-Bampton mass matrix indefinite on 10, 1 and 0 of 88 keys at 44.1, 48 and 96 kHz and 74 at 22.05 kHz; 24 existing tests fail; it would undo ADR-0004 Q9 and Q10 | 4.2, 5.5, 7.2 |
| C | The resonance anchor everywhere, with ADR-0004 Q5's spring holding only the omitted modes | On the board, ADR-0004 as approved: risk 7's 0.36 cent at 48 kHz (0.42 at 44.1 kHz) stays. Modes driven below resonance carry their full $(x/\sin x)^2$ static error (up to 2.05): the longitudinal residual's sign flipped (×−2.1 at C3's first component, down to ×−191 at A2's top component, 48 kHz), the glue line's elements 19-74% off below 1 kHz | 4.3-4.5 |
| D | MA: plain modes with the static correction | Passive and statically exact, but keeps $\cos^2x$ at resonance, which ADR-0004 Q10 exists to remove; on the glue line less accurate than the static anchor alone (+0.43% against +0.23% in $\chi$ at 1 kHz, +6.6% against +3.7% at 4 kHz) | 3.6, 4.4 |
| E | MA-R unprojected everywhere; equivalently, the static correction riding on ADR-0004 Q5's spring under Q10 | Not passive where the spring is indefinite (26-27 of 88 eigenvalues negative on the bare landing points; 16 of 32 on the segments), and T3 cannot detect it | 3.5, 3.6 |
| F | The hybrid (hyb+): the resonance anchor below the strings' cap, the static anchor above, the spring projected | Closer in pitch (within 0.032-0.037 cent) and in mid-band mobility on the bare board; but it static-anchors the board's modes above the strings' cap (26% of them at 48 kHz), which amends ADR-0004 Q10 for them (their conductance at resonance and their mics' level), and the strings' top kept partials keep 0.927 of their board loss at 48 kHz (0.912 at 44.1 kHz), outside ADR-0004 Q6's gate, whose partials it keeps at 0.999-1.003. Kept as Q2's fallback, not a question | 4.3; `review/out/r5_gate_partials.txt` |
| G | Different anchors per (mode, port) | Passive ($Y_0$ stays a Gram matrix), but a transfer between two ports with different anchors is exact at neither DC nor resonance (derived, 4.2); a candidate only for the longitudinal modes' Craig-Bampton boundary, for the nonlinear-core ADR | 4.2, 4.5 |
| H | The static anchor in the weight form | The same system; an O(N·H) pass at every build and morph step (0.32 ms at 468 rows), and the state leaves the table's normalization (M8's nonlinear terms and the mics need rescaling) | 5.3 |
| I | The static role for the coupled table's membrane-dominated modes (ADR-0004 Q8 read as needing the static anchor in the table) | Carves an exception from ADR-0004 Q10's "every table"; those modes keep $(\sin x/x)^2$ at resonance; the rule that assigns roles to mixed coupled modes is open; it leaves the bending modes' static overshoot (risk 7) as it is. Q2 makes the static part at the ports exact wherever the projection does not bind, with Q10 kept | 4.3, 4.4; `engine/migration.txt` 4 |
| J | Mode acceleration driven by the physical inertia | Accurate to $O(u^2)$ in the inertia term, but its mass matrix is indefinite: not passive | 3.7, 4.5 |
| K | The bilinear design for every physical mode (exact $m$, $c$, $k$) | Warps every pole (C4's first longitudinal mode −40 cents at 48 kHz); the exact poles are ADR-0001 2.2's point and T1's | 3.7 |
| L | Pole matching for heavily damped (overdamped) physical elements built from M6 on, checked by mobility (the 2026-12-01 decision's second half, kept) | 10.4 times too mobile for the felt-like element at 48 kHz: the check by mobility would find that error, not remove it | 4.7 |
| M | The static anchor for heavily damped physical elements | Exact at DC only: for the felt-like element 0.998 at 1 kHz, 0.981 at 3 kHz, 0.80 at 10 kHz and 0.16 at 0.45 fs, where the bilinear design gives 1.000, 1.000, 0.999 and 0.86 | 4.7 |
| N | The roadmap's test: 2 dB rms against a 192 kHz reference | An rms of dB differences is dominated by notches: C2 misses it at 2.34 dB with a −37.7 dB complex error | 6.4, 6.7 |
| O | A fixed threshold for the longitudinal force's test (the first revision's −20 dB on $N_\text{dyn}$, set from A0, C2 and C4) | Over the keyboard the static anchor's error runs from −54 dB (A0) to −4.9 dB (C6) at 48 kHz below 1 kHz, the passive limit's: −20 dB fails a correct string on 26 keys at 48 kHz and 27 at 44.1 kHz, by up to 15-16 dB at C6. The per-key prediction tracks the measured error within 0.03 dB | 4.5, 6.4; `review2/out/s2_longitudinal_keys_B.txt` |
| P | Q6's class with a threshold on $x_f$ (pole matching for overdamped elements below it) | Below $x_f = 0.17$ both designs are within T1's 1% (pole matching's level, the bilinear design's decay); the bilinear design's error is the drive's own warp at any $x_f$, so a threshold would only make an element's design depend on the rate | 4.7; `review2/out/s1_single_mode.txt` B |
| R | Interpolating the neighbouring tables' projected springs during a board morph | An idealization: positive semidefinite, but its static compliance exact only at the tables. The recompute is the formulation (7.5); this comes back to you only if a morph's timing cannot take it | 7.5 |

---

## 11. Questions for you

Q1-Q7 were answered on 2026-12-07; the answers follow, and each question below keeps its text as
asked, with its answer added. Each needed a yes, a no or another choice; each proposal was the
recommendation. Everything not listed here was settled by approving this ADR. Not asked again,
because you had decided them: the resonance anchor at the dampers' ports (2026-12-06) and at the
string-board junction (ADR-0004 Q9 and Q10, 2026-12-07; Q1 amends only how ADR-0004 writes Q10's
factor); this ADR's timing, in M3 before the membrane (ADR-0004 Q8). Where a question amends text
you approved or accepted, it says so in its title.

**Your answer (2026-12-07).** "approve as recommended": every question approved as recommended,
and with them the ADR. Recorded as:

| Q | Answer (2026-12-07) |
| --- | --- |
| 1 | Approved: the rule; the resonance anchor's factor `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, amending how ADR-0004 4.2 and Q10 write it; the amendments of ADR-0001, ADR-0002 5.4 and ADR-0003 7.3 |
| 2 | Approved: the MA-R+ spring on every board table, amending ADR-0004 Q5; the in-house plan-time eigensolver; the hybrid stays its fallback |
| 3 | Approved: the static anchor for the strings' longitudinal modes from M8; the nonlinear-core ADR weighs and measures sub-stepping them in the treble first |
| 4 | Approved |
| 5 | The direction approved: the hammer's port stays plain until it is built, after a check under the nonlinear contact |
| 6 | Approved: the bilinear design for overdamped physical elements from M6 on; the M2 lumped board keeps ADR-0001 2.3's design |
| 7 | Approved: tests by mobility and the new DESIGN.md test row, T22 |

**Amended by ADR-0009 (2026-12-23), on Q3.** The strings' motion along makes one step a sample in
the treble too. You decided that there (its Q8): two steps would take the pull along between 4 and
8 kHz from 1.3 dB off to 0.8, and nothing below 4 kHz would change by more than 0.3 dB.

**Amended by ADR-0006 (2026-12-23), on Q5.** The check under the nonlinear contact is made, on
all 88 keys against 768 kHz: with the resonance anchor at the hammer's port the partials' levels
after a hard blow are off by 0.59 dB rms instead of 0.93, and the contact times by 0.13% instead
of 0.32%. You approved the anchor there; it comes with M4's strings, at the rate of the
contact's own steps (ADR-0006 7).

Not a question, so not answered: the hybrid (hyb+), which stays Q2's fallback (the unresolved list
below).

1. **The rule (changes the protected mode discretization; amends ADR-0001, accepted 2026-12-01,
   by notes on its header, 2.2, 2.3, 3.2, 3.3 and question 10; ADR-0002 5.4's anchors sentence,
   accepted 2026-12-05; ADR-0003 7.3, accepted 2026-12-07; and the factor ADR-0004 4.2 and Q10
   write, approved 2026-12-07).**
   - Proposal: one exactness anchor per physical mode role, a gain that keeps the poles bit for bit,
     as 4.1's table assigns them: resonance at the ports decided or approved for it (the dampers',
     the strings' coupling to the bridge, the board's port and mic weights; port and mic-velocity
     weights times `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, of which ADR-0004 4.2's
     and Q10's $1/\cos x_n$, $x_n = \pi f_n/f_s$, is the lossless limit, as notes appended to them
     say; acceleration-read weights times ADR-0004's $x_n/\sin x_n$ ($x_{dn}/\sin x_{dn}$ here),
     unchanged; 3.3, 8.5), static for modes driven below resonance through an internal coupling; the
     bilinear design for the synthetic role, which gives up exact poles; the static part at the
     ports carried by a Craig-Bampton constraint mode or a port spring; a mode table names each
     mode's role, a board table that names none taking the resonance anchor (ADR-0004 Q10);
     DESIGN.md L71, L123, L128 and L523, ADR-0001 (its notes on the header, 2.2, 2.3, 3.2, 3.3 and
     question 10) and ADR-0002 5.4's anchors sentence amended as section 8 words them; the machinery
     lands in M3, bit-identical, as 7.1 orders it; and ADR-0003 7.3 amended so that an approved
     change of the discretization also re-baselines the golden digests and T20, once, alone in its
     own commit, accepted by its own tests, never with a Level-1 change (7.3, 8.5).
   - Decision: approve (recommended), or say what to change.
   - Why it matters: pole matching's single gain makes a mode exact only far above its resonance,
     relative to a trapezoidal mass; below it a mode is up to 20 times too stiff and at resonance
     up to 41 times too little conductive (2.2). One gain per mode cannot fix both (3.2), so the
     gain must follow how the mode is driven. Every anchor keeps the poles bit for bit, passivity
     and T3's balance (3.2, 3.5). With loss only the code's factor gives the resonance anchor's
     peak conductance exactly ($\sigma T/\tanh\sigma T$ times the continuous one); the factor as
     ADR-0004 writes it misses that by more than 6.1's 10⁻⁹ from 44-97 Hz up at loss factor 0.02
     (3.3), so ADR-0004 Q10 lands with the code's factor (7.1). Without the digests' second route,
     ADR-0003 7.3 would let no approved anchor land after A8.
   - Its cost: nothing at run time for the anchors (5.6); +2.2 ns per mode at plan time for the
     static anchor's designs.
   - **Answer (2026-12-07):** approved ("approve as recommended"): the rule, the resonance
     anchor's factor on port and mic-velocity weights being `warp_compensate_port`'s
     $\sqrt{1 + (T\Omega_n/2)^2}$, which amends how ADR-0004 4.2 and Q10 write it. DESIGN.md L71,
     L123, L128 and L523, ADR-0001's notes, ADR-0002 5.4's anchors sentence and ADR-0003 7.3 took
     section 8's text at acceptance (8.6); the machinery lands in M3 as 7.1 orders it.

2. **Board tables: the MA-R+ spring (changes the protected discretization at the board's ports;
   amends ADR-0004 Q5, approved 2026-12-07, by notes on its 3.3 and Q5's answer, and the residual
   sentence ADR-0004 put in DESIGN.md L223; ADR-0004's records that Q8's in-plane modes wait for
   the static anchor; and ADR-0002 5.4's anchors sentence, accepted 2026-12-05).**
   - Proposal: on every board table (the stand-in's, ADR-0004's coupled table with the membrane,
     M10's FEM tables), ADR-0004 Q5's spring also carries the kept modes' static correction,
     projected onto its positive semidefinite part at plan time; ADR-0004 Q10 as approved; the
     projection by an in-house plan-time eigensolver (5.4), with its report per table and rate; if
     on the coupled table it binds more than on the bare board (a static residual above 0.078%), the
     numbers come back to you with the hybrid beside them; ADR-0004 (notes on 3.3, Q5's answer,
     Q8's answer and "Waiting for you"), DESIGN.md L223's residual sentence, ADR-0002 5.4's
     anchors sentence and PROGRESS.md's ADR-0004 entry amended as 8.5 words them.
   - Decision: approve (recommended); or the projection offline per rate (5.4); or say what to
     change.
   - Why it matters: in ADR-0004's design it is what Q8's in-plane modes need before the membrane
     enters the coupled table, not the static anchor that ADR-0004 Q8's text expected and its
     records name: the coupled modes stay resonance-anchored under ADR-0004 Q10, and this spring
     makes their static compliance at the landing points exact wherever the projection does not
     bind (4.4). It also removes most of ADR-0004 risk 7, measured here on the bare stand-in: C8's
     fundamental from −0.236 to −0.050 cent, low partials within 0.006 cent, every partial within
     0.072 cent at 48 kHz, with Q10's board loss, within 0.8% of the continuous model at the
     partials. It is passive by construction, and exact wherever the projection does not bind.
     Where it binds it costs some mid-band mobility at the treble's closely spaced points (4.3,
     risk 2).
   - Its cost: nothing at run time (the spring's form and products are ADR-0004 Q5's); at plan
     time, per table and rate, one Gram sum and one $H\times H$ eigendecomposition: about 1-2 s at
     468 rows at 48 kHz with the engine's scalar code (an estimate; numpy's BLAS took 29-39 ms, a
     lower bound), paid again at each board morph step, which recomputes the spring (5.4, 7.5).
   - **Answer (2026-12-07):** approved: the MA-R+ spring on every board table, which amends
     ADR-0004 Q5, its projection by an in-house plan-time eigensolver with its report per table
     and rate. The hybrid stays the fallback: if the projection binds more on the coupled table
     than on the bare board, the numbers come back to you with it beside them. ADR-0004's notes,
     DESIGN.md L223, ADR-0002 5.4's anchors sentence and PROGRESS.md took 8.5's text at acceptance
     (8.6).
   - **Amended 2026-12-23 (approved by the owner, 2026-12-23):** it binds more there, so the hybrid is
     taken: the board's modes above 16 kHz have the static anchor (4.3; ADR-0004, question 10's
     amendment). The spring and its projection stay as they are.

3. **The strings' longitudinal modes: the static anchor (changes the protected discretization, from
   M8).**
   - Proposal: the static anchor (mass correction) on the longitudinal string modes when the
     nonlinear-core ADR builds them; that ADR decides and justifies their boundary (the
     Craig-Bampton collision, 4.5) and any modes it leaves plain, and for the treble's inertia
     error weighs and measures first the accurate route, longitudinal modes sub-stepped as
     ADR-0002 6.10's components (designed at $Kf_s$, the host's mode set); a bound on the error's
     audible effect instead is the fallback, which comes back to you only if it does not take that
     route.
   - Decision: approve (recommended), or say what to change.
   - Why it matters: the modes cancel all but $T_0/EA$ of their source, so a stiffness error is
     amplified 210-476 times on the keys that keep a component: plain modes leave the residual
     tension ×1.09 to ×270 at 48 kHz, the resonance anchor flips its sign; the static anchor makes
     it exact. What it leaves is the inertia term, the passive limit of a per-mode form at the
     rate the modes are designed at (3.7), and that grows up the keyboard. The modes' own force at
     the bridge, $N_\text{dyn}$, against a static-anchored reference at 4 fs below 1 kHz at 48 kHz
     (192 kHz; one-way model, every key that keeps a component): A0-G3 −54 to −24 dB (A0 and C2
     −37.7 dB or better below 4 kHz); G#3-E4 −22 to −19 dB (C4 −22.2 dB, and −25.8 dB at 1-4 kHz,
     8% and 5%); F4-C5 −16 to −8 dB (B4 40%); C#5-C6 −15 to −5 dB, one component each at its
     inertia ratio, 18-57% (21-66% at 44.1 kHz, against 176.4 kHz). The whole force $N(L)$ hides
     this because it contains the Kirchhoff-Carrier term, which every run computes exactly: by
     20 dB at C4 and 80 dB at C6 (4.5). Only a higher design rate reduces the inertia error, which
     3.7 defines against the continuous component, and that is the accurate route for the treble
     (risk 5): on C#5-C6 the error is 19-59% at 48 kHz, and sub-stepped 4.9-16% at $K = 2$ and
     2.2-7.3% at $K = 3$ (23-68%, 5.8-19% and 2.6-8.7% at 44.1 kHz). The 192 kHz reference is itself
     1.2-4.1% off on these keys, so against it the same runs read 18-57%, 3.7-12.6% and 1.0-3.3%,
     the last below the reference's own error; a sub-stepped key's test therefore takes its
     reference at 4 times the design rate (6.4; 4.5).
   - Its cost: nothing at run time for the anchor; +2.2 ns per mode at plan time. Sub-stepping, if
     the nonlinear-core ADR takes it, runs those keys' longitudinal modes $K$ times per host sample
     while they sound; that ADR measures what it costs.
   - **Answer (2026-12-07):** approved: the static anchor on the strings' longitudinal modes when
     the nonlinear-core ADR builds them (M8). That ADR weighs and measures first the accurate
     route for the treble, sub-stepping them; a bound on the error's audible effect comes back to
     you only if it does not take that route.

4. **Other banks driven below resonance (changes the protected discretization, as each is built).**
   - Proposal: through ports, MA-R where its spring is positive semidefinite (checked at plan time
     for every table, port set and rate), else MA-R+; through an internal coupling, the static
     anchor; cavity modes kept to 0.45 fs, the resonance anchor with MA-R+ (4.6).
   - Decision: approve (recommended), or say what to change.
   - Why it matters: on the glue line's in-plane ports MA-R is the closest form in the composite
     fraction from 0.1 to 4 kHz (within 0.52% below 2 kHz at 48 kHz, where plain modes are 16% off
     and the resonance anchor alone 7%) and in the line elements' mobility from 315 Hz to 16 kHz
     (0.082% to 1 kHz, 0.58% to 4 kHz); below 315 Hz the static anchor matches it, both under
     0.02% (4.4). Its spring was positive semidefinite on every glue-line port set tried.
   - Its cost: the anchors nothing at run time. A bank that gains a spring where it has none today
     (a membrane as its own bank; cavity modes, if the air ADR adds one) pays its one or two
     $H\times H$ products per sample: 0.4-0.5 µs at 32 rows, 27-53 µs single-threaded at 468 rows
     (ADR-0004 6.9). Such a bank's truncation needs that spring anyway (4.6).
   - **Answer (2026-12-07):** approved, for each such bank as it is built.

5. **The hammer's contact port: the resonance anchor, as a direction (changes the protected
   discretization when built).**
   - Proposal: approve the direction now; build it only after a check under the nonlinear contact
     (contact force and duration, T7, the partials' levels against a converged reference with the
     same anchor), in the strings ADR or the hammer ADR. Until then the port stays plain; L128's
     text says so (8.2). The case bank's contact ports are not part of this question: the case
     bank is a placeholder until M10, and its roles wait for M10's case table (4.1).
   - Decision: approve the direction (recommended), or keep the hammer's port plain until that ADR
     (L128's hammer sentence drops).
   - Why it matters: plain, each partial receives $\cos^2x$ of the energy the hammer's force should
     give it: −1.25 dB at 8 kHz and −6 dB at 16 kHz at 48 kHz, more at 44.1 kHz. With the dampers and
     the bridge coupling compensated, the partials then ring, decay and load the bridge as the
     continuous string does, from a start that is too weak in the treble (4.2).
   - Its cost: nothing at run time.
   - **Answer (2026-12-07):** the direction approved: the resonance anchor at the hammer's contact
     port, built only after the check under the nonlinear contact, in the strings ADR or the
     hammer ADR. Until then the port stays plain, as DESIGN.md L128 says.

6. **Heavily damped physical elements: the bilinear design (changes the protected discretization
   for those elements; amends your decision of 2026-12-01, ADR-0001 section 10, with sentences of a
   note on its 2.3, and ADR-0002 Q6(c), accepted 2026-12-05).**
   - Proposal: the bilinear design for heavily damped physical elements built from M6 on (the
     preparations' and the hand's damping), still tested by mobility. The class is ADR-0001 2.3's
     fast real pole: elements with two real poles (overdamped, $c^2 > 4mk$). An element with an
     underdamped resonance, however damped, keeps pole matching with its role's anchor, since the
     bilinear design would warp its frequency against T1 (−22 cents at 3 kHz at 48 kHz). T1's T60
     then covers such an element's real poles with $|s|T/2$ up to 0.17 (its slow pole); its fast
     pole is warped by design, as the T2x row says (4.7). The M2 lumped board keeps ADR-0001 2.3's
     design, as you accepted it on 2026-12-01. Your decision then accepted 2.3's design for the
     board and checks later tables by mobility; this changes its second half for those later
     elements only, by notes on ADR-0001 section 10 and 2.3 (8.4). ADR-0002 Q6(c) approved the
     bilinear design "for synthetic elements only" (its 5.4 and 1.2 keep heavily damped physical
     modes as in ADR-0001 2.3); this extends it to those elements (8.5).
   - Decision: approve (recommended); or apply it to the M2 board too (its pinned levels in
     `tests/cpp/test_string_key.cpp:900-953`, L909-962 on the merged branch, change); or the static
     anchor for these elements; or keep the 2026-12-01 decision and ADR-0002 Q6(c) as they are (pole
     matching, checked by mobility).
   - Why it matters: pole matching makes a felt-like element 10.4 times too mobile at 48 kHz, an
     error the check by mobility would find but not remove; the bilinear design is 1.000 to 3 kHz
     and 0.999 at 10 kHz, the static anchor exact at DC but 0.981 at 3 kHz and 0.80 at 10 kHz
     (4.7).
   - Its cost: nothing at run time; the design exists (`design_bilinear_mode`).
   - **Answer (2026-12-07):** approved: the bilinear design for heavily damped physical elements
     built from M6 on, those with two real poles; an underdamped resonance keeps pole matching;
     the M2 lumped board keeps ADR-0001 2.3's design. ADR-0001's notes on section 10 and 2.3,
     ADR-0002 1.2 and 5.4 and PROGRESS.md open question 9 took their text at acceptance (8.6).
     The T2x row is T22 (6.6).

7. **Tests by mobility (does not change the discretization).**
   - Proposal: section 6's tests and DESIGN.md row: per mode, the resonance anchor's peak
     conductance $\sigma T/\tanh\sigma T$ times the continuous one up to 0.45 fs at every rate, with
     the code's factor $\sqrt{1 + (T\Omega_n/2)^2}$; per bank, the static compliance exact where the
     design makes it so (a port spring with the static correction, or static-role modes only; for
     MA-R+, to the projection's reported residual where it binds), the
     static anchor within its closed-form bound on the absolute error at every frequency and every
     port pair, driving points and transfers, with $|w_{in}w_{jn}|$ and $|C_{ij}|$ (3.4; verified on
     grids for loss factors 0-1.5, not proven), the other forms within measured thresholds; the
     longitudinal components within 1.01 times their inertia limit; on the nonlinear string,
     $N_\text{dyn}$ per key and band below 4 kHz within 1 dB above its predicted error against a
     static-anchored reference at 4 times the rate the longitudinal modes are designed at, 2 times
     at a 96 kHz host (4 fs, or $4Kf_s$ for modes sub-stepped at $K$; 2 fs and $2Kf_s$ at 96 kHz),
     each component's inertia ratio at its design rate carried through the reference's own
     per-component forces (no fixed threshold fits: −54 dB at A0 to −4.9 dB at C6 at 48 kHz below
     1 kHz), replacing the roadmap's 2 dB rms criterion; overdamped physical elements' $m$, $c$ and
     $k$ exact and T1 on their real poles up to $|s|T/2 = 0.17$; high-rate references anchored the
     same way and compared by complex error.
   - Decision: approve (recommended), or say what to change (a threshold, a band, the 1 dB
     margin).
   - Why it matters: the energy audit cannot see a wrong or doubled anchor (3.5); an rms of dB
     misreads notches (6.7); a plain high-rate reference is not converged (4.4, 4.5); a relative
     bound per band fails for a bank whose contributions cancel, and the bank bound with $C_{ij}$
     signed fails a correct bank on 5 glue-line transfer pairs at 44.1 kHz (3.4); $N(L)$ would hide
     a 32% error in C4's longitudinal force and 57% in C6's (6.4); a fixed threshold on
     $N_\text{dyn}$, the first revision's −20 dB, would fail a correct string on 26 keys at 48 kHz
     (6.4); and a reference at the host's 4 fs (2 fs at 96 kHz) would run at the design rate of
     modes sub-stepped at $K = 4$ ($K = 2$ at 96 kHz), every $\rho_k$ 1 and the prediction
     $-\infty$ dB, and for larger $K$ below it, so the reference follows the design rate (6.4).
   - Its cost: test time only.
   - **Answer (2026-12-07):** approved: section 6's tests by mobility and their DESIGN.md row,
     numbered T22 at acceptance, which replace the roadmap's 2 dB rms criterion.

**Unresolved, needing no decision from you** (each closed at the step named):

- MA-R+ on the explicit bridge's coupled table, with and without the membrane: its projection's
  report and its tests by mobility, when the generator's complete static solve exists (7.1 step 5).
  (Without the membrane: done 2026-12-23, 4.3.)
- The hybrid (hyb+), Q2's fallback: if the projection binds more on the coupled table than on the
  bare board (a static residual above 0.078%), the numbers come back to you with hyb+ beside them.
  It would amend ADR-0004 Q10 for the board's modes above the strings' cap, so it is not proposed
  now (4.3; section 10's row F). (Closed 2026-12-23: taken, 4.3.)
- A weighted projection, or a passive completion that moves only the uncoverable modes, measured
  against the plain projection where it binds (risk 2).
- The mics' radiation far below resonance under the resonance anchor (risk 3).
- The hammer's port under the nonlinear contact (Q5's check).
- The longitudinal modes' inertia error, above all in the treble, and their Craig-Bampton
  boundary (the nonlinear-core ADR). The accurate route, which that ADR weighs and measures first,
  is sub-stepped longitudinal modes, ADR-0002 6.10's components designed at $Kf_s$ with the host's
  mode set: C#5-C6's inertia error against the continuous components from 19-59% at 48 kHz to
  4.9-16% at $K = 2$ and 2.2-7.3% at $K = 3$ (against the 192 kHz reference, itself 1.2-4.1% off
  there, 18-57%, 3.7-12.6% and 1.0-3.3%; 4.5). A bound on the error's audible effect is the
  fallback, and comes back to you if that ADR does not take the route. With them, the 1 dB margin
  of 6.4's test on the nonlinear string, whose source differs between the two rates, and for a
  sub-stepped key the prediction against its reference at 4 times the design rate (the
  nonlinear-core ADR measures both per key).
- A proof of the static anchor's per-mode bound with loss (3.4): it is verified on grids, lossless
  and for loss factors 10⁻⁴ to 1.5, not proven. Until it is, a table with a mode outside that range
  is tested like the other forms (6.2).
- The plan-time eigensolver's own tests and timing in the engine (5.4), on ADR-0003 P1's quiet
  machine with the rest of the plan-time figures.
- A morph step's spring recompute (7.5): its timing on ADR-0004 6.8's schedule, measured with the
  eigensolver (7.1); with the output-path and air ADRs' morph design. Interpolating springs is an
  idealization that would come back to you only if that timing cannot be met (section 10's row
  R).
- The host system's conditioning with static-role modes near the cap (risk 10), on the first such
  bank.
- Roles still unassigned: case modes and their contact ports (M10's case table), bores (M9), the
  FEM tables' mixed physics (M10: coupled modes keep the resonance anchor and the spring, as on the
  stand-in).
- The other forms' thresholds against the same modal model, recorded by the tests' first run
  (6.2).
- The cavity modes (the air ADR applies 4.6) and the plates' in-plane modes (the nonlinear-core
  ADR) are not prototyped here.

**Closed at acceptance (2026-12-07):** the number 0005, the roadmap's provisional one (its 7.1),
is this ADR's, and the DESIGN.md row took the next number, T22 (6.6, 8.6).

---

## 12. Review record

### 12.1 Review 1 (2026-12-07)

21 issues: 5 major, 16 minor. Every one is fixed. One fix takes a different form than the review
suggested, with evidence: issue 1's bank bound needs each mode's loss term (the lossless form the
review proposed fails on the glue line). Issue 13 takes the first of its two options. New
evidence in `review/` (`review/INDEX.txt`); corrections to `theory/derivation.txt` in its section
10.

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | major | The static anchor's per-band bound is a single mode's; it fails for a bank (modes below the drive, cancellation) | Confirmed and reproduced (C6 and C4 at 48 kHz; C4n4, C4n15 at 250 Hz): exceeded in 845 of 2200 landing-point bands and 57 of 500 glue-line bands at 48 kHz. Replaced by a bound on the absolute error normalized by the modes' contributions. The review's lossless form fails with the board's loss (up to 1.80 at 48 kHz and 3.13 at 96 kHz on the glue line at 63 Hz), so each mode's loss term $\sigma T u(1/\sin^2x - 1/x^2)$ is added; with it the worst ratio is 0.867 (landing points) and 0.897 (glue line) | 3.4, 6.2, 6.6; derivation 8.2, 10.1; `review/out/r1`-`r3` |
| 2 | major | $N(L)$ contains the exact Kirchhoff-Carrier term, which dilutes the modes' own error by up to 20 dB at C4; the proposed test would accept about 30% | Confirmed (dilution 20.1 and 18.7 dB at C4). $N_\text{dyn}$ quoted beside $N(L)$; the per-component test uses the inertia limit (measured 0.9999-1.0015 times it); the time-domain test uses $N_\text{dyn}$ | 1.2, 4.5, 6.2, 6.4, Q3, Q7, risk 5; `review/out/r1` D, `r4` |
| 3 | minor | The resonance anchor's 0.1% tolerance came from a measure at the damped frequency, swept only to 19 kHz | Confirmed: −1.60·10⁻³ at the cap at every rate. Peak to peak the ratio is exactly $\sigma T/\tanh\sigma T$ (to 1.1·10⁻¹⁴), 1 + 2.7·10⁻⁴ at the cap; the test asserts that up to 0.45 fs | 3.3, 6.1, 6.6; `review/out/r1` A |
| 4 | minor | Three uses of "exact" without their reference | Each says against what: lossless limit (resonance anchor), within 0.8% (the board's loss), relative to a trapezoidal mass (plain) | Notation, 1.2, 3.3, 4.3, 8.2, 8.4, Q2 |
| 5 | minor | "Three anchors" counted the bilinear design, which is not a gain | "Anchor" means a gain only; the bilinear design is the synthetic role's design, which gives up exact poles | Notation, 1.2, 3.3, 4.1, 8.1, 8.2, Q1 |
| 6 | minor | "MA-R is the most accurate at every frequency" is false in $\chi$ at 8-16 kHz and in line mobility at 63-250 Hz | Says where MA-R leads and where not; Q4 rests on those bands | 4.4, Q4; derivation 10.4 |
| 7 | minor | 3.7 derived in the mobility frame but named the displacement frame's error; $k_n$, $k_\infty$ clashed with the notation | Both frames given (inertia coefficient $(x/\tan x)^2$, 4.7% low, and $(x/\tan x)^2 + x^2/3$, 2.3% low, at C4's k=1); residue $r_n$ and compliance $C_\infty$ | 3.7; derivation 10.5; `review/out/r1` C |
| 8 | major | L128's text made a board table that names no role plain, against ADR-0004 Q10 | A board table that names none is resonance-anchored; any other keeps plain | 8.2, Q1 |
| 9 | major | Q1 already approved the hammer's port, which Q5 asks; the case's contact ports had no evidence | Q1, 4.1, L71 and L128 list only the decided or approved ports; L128 gains a Q5 clause; the case's ports are out of Q5, their roles M10's | 1.2, 1.3, 4.1, 4.2, 8.1, 8.2, Q1, Q5 |
| 10 | major | The 2026-12-01 decision on heavily damped modes was not recorded; Q6's M2 clause rested on test churn | 1.1 records it; Q6 says it amends it for later elements; the M2 board keeps 2.3's design because you accepted it then; "every M2 render" dropped | Header, 1.1, 1.3, 1.4, 4.7, 8.4, 8.5, Q6 |
| 11 | minor | The digest rule amends accepted ADR-0003 7.3 without saying so | 1.4 row, 8.5 text, under Q1 | 1.3, 1.4, 7.3, 8.5, Q1 |
| 12 | minor | L71 overclaimed the static compliance and had no exception for the M2 board | L128's wording ("exact wherever the projection does not bind; the plan reports the residual"); the M2 board's sentence | 8.1 |
| 13 | minor | The hybrid question reopened ADR-0004 Q10; Q2's amendment of ADR-0004 Q5 was not marked | The hybrid is Q2's conditional fallback, not a question; Q2 marked as amending ADR-0004 Q5 | 1.2, 1.3, 4.3, 9, 10, 11 |
| 14 | minor | The case against the hybrid cited ADR-0004 Q6's ±5% gate on partials outside it | The deficit is at partials outside the gate (gate partials 0.999-1.003); the trade-off stated as measured | 4.3, 10 F; `review/out/r5` |
| 15 | minor | Q4's run-time cost was misstated: banks without a spring today gain one | The spring's $H\times H$ products per sample, from ADR-0004 6.9; L128's cavity example worded "where the air ADR adds one" | 1.1, 1.2, 4.6, 5.6, 8.2, Q4 |
| 16 | minor | The plan-time cost quoted was numpy's, not the engine's | The engine estimate, about 1-2 s per table and rate at 468 rows at 48 kHz, with numpy's as a lower bound and the per-morph-step cost | 1.1, 1.2, 5.4, 5.6, 7.5, Q2 |
| 17 | minor | The migration left out its dependencies and made ADR-0004 Q9 and Q10 look dependent on this ADR | ADR-0004 Q5's spring and ADR-0004 Q1's ports named as prerequisites; Q9 and Q10 land as approved whatever Q1's answer | 7.1 |
| 18 | minor | No benchmark plan | `bdsm_bench` before and after per activation; `bench_board`'s anchored build and the spring's plan-time build; the eigensolver timed before step 4 | 7.1 |
| 19 | minor | Missing amendments: ADR-0004's L223 text, DESIGN.md L523, `warp_compensate_port`'s comment; L221-224 misdescribed | All three added; L221-224 described as ADR-0004's approved text once applied | 1.4, 5.2, 8.5 |
| 20 | minor | ADR-0003 cited at a superseded commit; 7.4's float wording followed it | Cited at 969ae96; any float target, the embedded build included | Header, 7.3, 7.4 |
| 21 | minor | 4.5's Craig-Bampton options: an unlabelled idealization and options that contradicted Q3 | The rigid end labelled; the lowest-K option's plain modes and their amplified error stated; Q3 leaves the boundary and any plain modes to the nonlinear-core ADR | 4.5, Q3 |

The header also records what moved since the draft: the physics roadmap's revision 13 and
`milestone/m3` at ab035f8 (the DESIGN.md lines that moved). The base stays fbf823b.

### 12.2 Review 2 (2026-12-07)

11 issues: 3 major, 8 minor; issues 1 and 3 are one finding from two reviewers. Every one is
fixed. One fix takes a different form than suggested, with evidence: issue 8's class is defined
by its real poles, without a threshold on $x_f$; the value the review asked for, 0.17, marks where
T1 stops covering the fast pole, which is also where pole matching's level error passes 1%, so a
threshold would only make the design depend on the rate (4.7; section 10's row P). Issues 1 and 3
take the review's first option, a per-key threshold from the components' inertia ratios carried
through the source, measured on all 64 keys that keep a component; the review's own figures
reproduce exactly, and two of its summaries were incomplete: the treble between E4 and C5 is worse
than C#5 (B4 −8.0 dB at 48 kHz, its two components partly cancelling), and a fixed −20 dB fails
not only from E4 up but also on G#3-B3 and D#4 (26 keys at 48 kHz, 27 at 44.1 kHz), so "A0-C4"
would not have held either. New evidence in `review2/` (`review2/INDEX.txt`).

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | major | The $N_\text{dyn}$ test's −20 dB, set from A0, C2 and C4 only, fails on treble keys, where one or two components near the cap leave their inertia ratio as the error; 1.2, 4.5 and Q3 stated three-key ranges as general | Confirmed and extended to every key that keeps a component (A0-C6, 64 keys; C#6 up keep none): r4's functions copied unchanged, C4 reproduces r4's rows exactly, the review's E4-C6 figures reproduce. At 48 kHz below 1 kHz the error runs from −54 dB (A0) to −4.9 dB (C6); −20 dB fails 26 keys at 48 kHz and 27 at 44.1 kHz, by up to 15-16 dB. The test is now per key and band: the predicted error, each component's ratio $\rho_k$ carried through the reference's own per-component forces, plus 1 dB; the measured error is within 0.03 dB of the prediction on all 64 keys at 44.1, 48 and 96 kHz, the unexplained part below −70 dB. The numbers in 1.2, 4.5, Q3 and risk 5 now cover the keyboard, the three keys named where quoted | 1.2, 4.5, 6.4, 6.6, Q3, Q7, risk 5, 10 (row O); `review2/out/s2_longitudinal_keys_B.txt`, `s3_components.txt` |
| 2 | minor | The resonance anchor's $\sigma T/\tanh\sigma T$ holds for $g = 1 + (T\Omega/2)^2$ with the realized $\Omega$, but the text wrote the factor as $1/\cos x_n$, $x_n = \omega_nT/2$, which differs with loss | Confirmed: $1/\cos^2(\omega_nT/2)$ is 1 + 2.5·10⁻⁹ of $g$ at 1 kHz, 1 + 1.2·10⁻⁵ at 8 kHz and 1 + 8.7·10⁻³ at the cap (loss factor 0.02, 48 kHz; 1 + 1.2·10⁻³ at 8 kHz for 0.2); ADR-0004's $x_n = \pi f_n/f_s$ −1.8·10⁻⁵ and +7.8·10⁻³; peak ratio 1 + 8.9·10⁻³ at the cap with $\cos(\omega_nT/2)$. The factor is now $\sqrt{1 + (T\Omega_n/2)^2}$, $\Omega_n$ the pole design's $\sqrt{\text{stiffness}/\text{mass}}$ (the engine's `warp_compensate_port`, equal to the library's to the bit), $1/\cos x_n$ only in the lossless limit, for port and mic-velocity weights; the notation defines $\Omega_n$ so; the static gain is $\Omega^2/\omega^2$ likewise | Notation, 1.1, 1.2, 3.2, 3.3, 5.2, 6.1, 6.6, 8.2, 8.4, 8.5, Q1, Q7; `review2/out/s1_single_mode.txt` A |
| 3 | major | The same finding as 1, with C5 and C6's components and a request to run C3, C5 and C6 in r4 | As 1; r4's loop now also runs C3, C5 and C6 (three anchors, references against the converged one), so p2's six keys all have a time-domain figure, and 4.5's table has them. C6's static 192 kHz reference is itself 4% off (its one component's ratio at 192 kHz), which the prediction includes | 4.5, 6.4; `review2/out/s2_longitudinal_keys_A.txt` |
| 4 | major | The ADR did not record your OK of 2026-12-07 on ADR-0003's precision rows: it called L523's precision open and cited ADR-0003 at 969ae96 with stale line numbers | ADR-0003 cited as it stands on `milestone/m3` at 160c4df (ac68fef); L523 quoted as "float64 arrays", your choice of 2026-12-07 (ADR-0003 13), in 1.4 and 8.5; the header's paragraph names `milestone/m3` at c86c946 (nothing after 160c4df changed DESIGN.md or an ADR) and the lines that changed (L77, L224, L523, L634, L724-726, and every line from T21's row down); 7.3's lines are L2198-2200 and L2227-2229; 7.4 cites L77's Cortex-M7 clause ("double preferred for consistency"). Corrected in review 3 (12.3, issues 5 and 7): when this fix was committed `milestone/m3` was already at ac776bb, ADR-0004 and its DESIGN.md text merged as 4951334; the branch now holds it | Header, 1.1, 1.4, 7.3, 7.4, 8.5 |
| 5 | minor | Q6 amends ADR-0002 Q6(c) ("for synthetic elements only", accepted 2026-12-05) without saying so | Named in 1.1, 1.3, Q6's title and body; ADR-0002 5.4 (L831-833) gains a Q6 clause, and its 1.2 (L74) a note, with their text in 8.5 | Header, 1.1, 1.3, 1.4, 4.7, 8.5, Q6 |
| 6 | minor | ADR-0004's acceptance was not reflected: 8.5 rewrote Q5's body, which ADR-0004 12 keeps as asked; L223 was treated as not yet applied; ADR-0004's records say Q8's in-plane modes wait for the static anchor, which ADR-0005 does not give them | ADR-0004 is amended by appended notes, "Amended by ADR-0005 Q2", under 3.3, Q5's answer, Q8's answer, "Waiting for you" and risk 7, no question body reworded; L223 targeted as applied at 6d13036 on `adr/0004`; a 1.4 row lists ADR-0004's records on Q8 at 144e7c8; 1.2, 1.3 and Q2 say plainly that in ADR-0004's design those modes need Q2's spring, not the static anchor | Header, 1.1, 1.2, 1.3, 1.4, 8.5, Q2 |
| 7 | minor | The T22 row asserted every bank's static compliance exact at every port pair, which resonance-anchored or plain ports without a spring are not by design | The row and 6.2 now assert it only for banks with a port spring carrying the static correction or with only static-role modes (MA-R+ to its reported residual); the others, named (the dampers' ports, the hammer's port, the case bank, the M2 board), are tested by their per-mode closed forms | 6.2, 6.6 |
| 8 | minor | Q6's class had no criterion: a heavily damped but underdamped resonance would read as covered, and the bilinear design warps it against T1 | The class is ADR-0001 2.3's fast real pole: two real poles (overdamped). An underdamped resonance, however damped, keeps pole matching with its role's anchor (the bilinear design: −22 cents at 3 kHz and −59 at 5 kHz at 48 kHz lightly damped, −16 and +39 cents at 3 kHz for damping ratios 0.3 and 0.7). T1 covers such an element's real poles with $\lvert s\rvert T/2$ up to 0.17 (decay to $\mathrm{atanh}(x)/x$, 1% at 0.1717); its fast pole is warped by design, as pole matching shifts the level by $x_f/\tanh x_f$, past 1% from 0.1734. These elements join the T22 row's bilinear check. No threshold on $x_f$ (above) | 1.2, 1.3, 4.1, 4.7, 5.2, 6.1, 6.6, 8.1, 8.2, 8.4, 8.5, 10 (row P), Q6; `review2/out/s1_single_mode.txt` B |
| 9 | minor | 7.1's benchmarks covered only the activations, though step 1 changes core DSP code; the new `bench_board` cases were tied to no step; the baseline comparison does not exist yet | Step 1's first commit adds the cases (designs, bank build with plain and anchored roles, the spring's plan-time build at 32 and 468 rows), so every DSP commit of step 1 and every activation carries before-and-after numbers; the baseline comparison starts once the double baseline is committed as `bench/baseline.json` on a quiet machine before P1 (none at fbf823b or c86c946), and until then the numbers stand alone. The scratch patch is +101/−3 lines, 95 of them non-blank (the review's +95) | 7.1 |
| 10 | minor | The morph spring's interpolation was offered as an open option with no recommendation, though it is an idealization chosen only for cost | The recompute is the formulation: every morph step forms the spring from that step's interpolated table and projects it, spread over ticks or on a worker at a plan-fixed tick, as ADR-0004 6.8 has the bank rebuilt. Interpolating springs is labelled an idealization (exact only at the tables), not proposed, and would come back to you only if a morph's timing cannot take the recompute | 1.2, 5.4, 5.6, 7.5, risk 9, 10 (row R), Q2, unresolved |
| 11 | minor | The static anchor's bank bound was called analytic and asserted at every frequency, though its per-mode basis was checked on grids, not proven | Called a closed-form bound verified on grids, not proven; the grid extended to loss factors 10⁻⁴-1.5 (worst ratio 0.999999883, falling with the loss to 0.99909 at 1.5, always at the grid's corner); the bank form follows from it by the triangle inequality and the spring's exact warp; the test assumes loss factors 0-1.5 (the engine's tables are inside: the board 0.01-0.03, the longitudinal modes 0.008 or less) and tests a table outside it like the other forms; the proof is listed as unresolved | 3.4, 6.2, 6.6, Q7, unresolved; `review2/out/s1_single_mode.txt` C |

### 12.3 Review 3 (2026-12-07)

9 issues, all minor; issues 2 and 8 are one finding from two reviewers, as are issues 5 and 7.
Every one is fixed. Issues 1 and 4 take the review's second option (the 64 keys' ranges; the
entry form of the bank bound, checked on every transfer pair), issue 3 its first (the reference
as measured, 4 fs). Two of the review's statements were corrected with evidence: ADR-0004's
written factor misses 6.1's 10⁻⁹ from 44-97 Hz up at loss factor 0.02, not from about 1 kHz
(issue 2); and PROGRESS.md's "Waiting for you" line came with ADR-0004's acceptance (6d13036,
merged as 4951334), not with ce0916d (issue 7). `milestone/m3` at ac776bb is merged into the branch
as 2ce746d, with no conflict (ctest 350/350; pytest 536 passed, 2 skipped). New evidence in
`review3/` (`review3/INDEX.txt`).

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | 4.5's last residual-strain row gave p2's six keys' ranges as the 64 keys' (12.2-15.9 kHz, $EA/T_0$ 210-358, plain ×96-201, resonance ×−58 to ×−136), and 1.2, Q3 and section 10's rows A and C repeated them; "amplified 137-476 times" counted C8, which keeps no component | Confirmed by recomputing p2's formula on the whole key table (p2's six keys reproduce to 1.4·10⁻¹⁵). The 64 keys' top components lie at 8.3-16.0 kHz, $EA/T_0$ 210-476; plain leaves ×44 (C#5) to ×270 (G2), above p2's ×201 on G2, G#2, A2, A#2, B2 and C#3; the resonance anchor ×−23 (C#5) to ×−191 (A2). The 64-key ranges replace the six keys' in 4.5's row, 1.2 (×1.09-270), Q3 and rows A and C; the amplification is 210-476 for the modes that exist; the Craig-Bampton option's plain modes are 210-476 and up to ×270 with the strings' cap, 151-476 and up to ×448 with every mode to 0.45 fs | 1.2, 4.5, Q3, 10 (rows A, C); `review3/out/t1_longitudinal_keys.txt` A |
| 2 | minor | ADR-0004 4.2 and Q10 still write the board's factor as $1/\cos x_n$, $x_n = \pi f_n/f_s$, which misses $\sigma T/\tanh\sigma T$ with loss; no note amends them, and 7.1's step 2 names no factor | Confirmed (`review2/out/s1_single_mode.txt` A reproduced on a fine grid). ADR-0004's form misses the T22 row's 10⁻⁹ from 44-97 Hz up at loss factor 0.02 (30-193 Hz over 0.01-0.03; the cos($\omega_nT/2$) form from 0.6-2.3 kHz). With issue 8: Q1 amends ADR-0004 4.2 and Q10's answer by notes, "Amended by ADR-0005 Q1", naming the code's factor, $1/\cos x_n$ its lossless limit; a 1.4 row; Q1's title and 1.3's row; 3.3, 6.1 and 7.1 give where the written form fails; Q10 lands with the code's factor whatever Q1's answer, since ADR-0004 4.2 names `warp_compensate_port` as the factor | 1.1, 1.2, 1.3, 1.4, 3.3, 6.1, 7.1, 8.5, Q1; `review3/out/t1_longitudinal_keys.txt` D |
| 3 | minor | 6.4, the T22 row, 1.2, Q3 and risk 5 named a 192 kHz reference at 44.1 kHz, where every figure was measured against 4 fs, 176.4 kHz | Confirmed (`HI` = 4, 4 and 2 in p2, r4 and s2; s2 B prints 176.4 kHz). The reference is stated as measured: 4 fs (2 fs at 96 kHz), an integer multiple read at the run's own sample instants; $E_\text{pred}$ includes the reference's own ratio, so the rate changes no threshold, and a 192 kHz reference at 44.1 kHz would need a resampled or spectral comparison that was not run. C6's reference error is 4.1% at 192 kHz and 4.9% at 176.4 kHz. Extended in review 4 (12.4, issue 2): the reference is 4 times the rate the modes are designed at, so $4Kf_s$ for modes sub-stepped at $K$ | 1.2, 6.4, 6.6, Q3, Q7, risk 5; `review3/out/t1_longitudinal_keys.txt` B |
| 4 | minor | The bank bound's spring term, $(\tan u/u - 1)\,\omega C$, can fall below the true bound for a transfer entry with $C_{ij} < 0$; the evidence covered driving points only | Confirmed and measured. The entry form, $\sum_n b_n\,|w_{in}w_{jn}|\,|y_{c,n}| + (\tan u/u - 1)\,\omega\,|C_{ij}|$, checked on all 3828 transfer pairs of the 88 landing points and all 190 of the 20 glue-line elements at 44.1, 48 and 96 kHz: worst ratio 0.897 and 0.924 (the driving points reproduce 0.867 and 0.897). About half the pairs have $C_{ij} < 0$, and with $C_{ij}$ signed the bound fails a correct bank on 5 glue-line pairs at 44.1 kHz, up to 1.99 times | 3.4, 6.2, 6.6, Q7; `review3/out/t2_transfer_bound.txt` |
| 5 | minor | The header and 8.5 described `milestone/m3` at c86c946, though 4951334 (ADR-0004) and ac776bb had landed before the fix; open question 9 had moved to L3156; the fixer's merge questions were overtaken | Confirmed. `milestone/m3` at ac776bb is merged into the branch (2ce746d), which answers both merge questions, and the ADR describes it so: ADR-0004 as merged in 4951334 (its file 144e7c8's; DESIGN.md L221-L223, L515, L537 and L591), ac776bb's L599 and L642 touching no cited line, every cited line checked on the merged branch; open question 9 at L3156, its answer at L3061-3062 | Header, 1.1, 1.4, 4.7, 7.1, 8, 8.5, Q6 |
| 6 | minor | Four uses of "exact" or "1.000" without their reference or beyond the evidence; $\omega$, the drive's frequency, written for the mode's in the static gain | Confirmed. Rigid bodies: exact relative to a trapezoidal mass ($u/\tan u$, 0.907 at 8 kHz). The cavity's uniform-pressure mode: exact in compliance, its mobility carrying $\tan u/u$ (1.103 at 8 kHz). The static anchor on heavily damped elements: exact at DC (the felt-like element 0.998 at 1 kHz, 0.981 at 3 kHz), also in 4.7 and Q6. The felt-like element under the bilinear design: 1.000 to 3 kHz, 0.999 at 10 kHz, also in Q6. $\omega_n$ and $\Omega_n$ in 1.2, 3.2 and 3.3's table; ADR-0001 2.2's note defines its $\omega$ | 1.2, 3.2, 3.3, 4.1, 4.6, 4.7, 8.4, 10 (row M), Q6 |
| 7 | minor | As 5, with section 8's preamble and 12.2's row 4; PROGRESS.md's ADR-0004 entry says "The glue line's in-plane modes wait for its static anchor", which no amendment covered | As 5: "not yet on `milestone/m3`" dropped, L223 and ADR-0004's notes target `milestone/m3`, section 8's lines are the merged branch's, 12.2's row 4 carries a correction. PROGRESS.md's "Waiting for you" (L99-101; from ADR-0004's acceptance, 6d13036) joins 1.4's Q8-records row and 8.5 with ADR-0004's note; its status paragraph (L38-41) reads correctly as it is. Corrected in review 5 (12.5, issue 2): it reads correctly until acceptance, which rewrites it, and the note no longer says the glue line waits for an approval it is applied with | Header, 1.4, 8, 8.5, 12.2 |
| 8 | minor | As 2, with 1.1 leaving out ADR-0004's $x_n = \pi f_n/f_s$ and 7.1 landing Q10 "as ADR-0004 words it"; the acceleration factor had two arguments, ADR-0004's damped $\pi f_d/f_s$ (the code's `sh`) and the notation's undamped $\omega_nT/2$ | As 2. The acceleration factor takes one argument, ADR-0004's: $x_{dn} = \omega_{dn}T/2 = \pi f_{dn}/f_s$, defined in the notation and used in 1.1, 3.3, 4.2, 5.2, L128's resonance bullet and ADR-0001 2.2's note. It differs from $x_n/\sin x_n$ by at most 3.9·10⁻⁵ at loss factor 0.02 (3.9·10⁻³ at 0.2), at the cap | Notation, 1.1, 3.3, 4.2, 5.2, 7.1, 8.2, 8.4; `review3/out/t1_longitudinal_keys.txt` C |
| 9 | minor | Q3 and risk 5 left the treble's longitudinal error to an audibility bound and did not name the accurate remedy, sub-stepping, which ADR-0002 6.10 already provides | Confirmed: the limit is $(x/\tan x)^2$ at the design rate, and only that rate reduces it. Sub-stepped longitudinal modes, ADR-0002 6.10's components designed at $Kf_s$ with the host's mode set, are named as the accurate route for the nonlinear-core ADR to weigh and measure first: C#5-C6 from 18-57% to 3.7-12.6% at $K = 2$ and 1.0-3.3% at $K = 3$ against the same 192 kHz reference at 48 kHz (21-66%, 4.4-15.0% and 1.2-4.0% at 44.1 kHz). The audibility bound is the fallback, which comes back to you. Completed in review 4 (12.4, issue 1): the same runs against the continuous components, 19-59%, 4.9-16% and 2.2-7.3%, stand beside these, the reference being itself 1.2-4.1% off | 1.2, 1.3, 4.5, risk 5, Q3, unresolved; `review3/out/t1_longitudinal_keys.txt` B |

### 12.4 Review 4 (2026-12-07)

9 issues, all minor. Every one is fixed. Issue 2 takes the review's first option, the reference at
4 times the rate the longitudinal modes are designed at, with what was measured stated: for modes
designed at the host's rate that rule is 6.4's measured 4 fs, and for a sub-stepped key the
nonlinear-core ADR measures the prediction with the margin. A new closed-form check shows the
host-rate reference degenerate (every $\rho_k$ exactly 1) on all 627 kept components at $K = 4$
($K = 2$ at 96 kHz), and the design-rate reference finer than the run at every $K$. Issues 1, 3 and
7 take the review's first form, issue 4 both of its forms; issue 9 also names DESIGN.md L223's
residual sentence for Q2, the review's option. One change goes beyond the review: with ADR-0001
named in Q1's title, 1.4, 8.3 and 8.4 no longer list Q3 for ADR-0001's notes and DESIGN.md L123,
since Q3 adds no words to them (they describe the static anchor Q1 defines; Q6's sentences apart),
so no title misses them. New evidence in `review4/` (`review4/INDEX.txt`); the rest was checked
against `review/`, `review2/`, `review3/` and the merged branch.

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | Q3, risk 5, the unresolved list and 1.2 gave the sub-stepping figures only against the 4 fs reference, which at $K = 3$ is about as wrong as the run it checks, so they showed about half the physical error | Confirmed (`review3/out/t1_longitudinal_keys.txt` B: the 192 kHz reference is 1.2-4.1% off on C#5-C6; against it $K = 3$ reads 1.0-3.3%, against the continuous components 2.2-7.3%). Each place now gives the inertia error as 3.7 defines it, against the continuous components, 19-59%, 4.9-16% and 2.2-7.3% at $K$ = 1, 2 and 3 at 48 kHz (23-68%, 5.8-19% and 2.6-8.7% at 44.1 kHz in Q3 and 4.5), with the reference-relative figures beside them and the reference's own 1.2-4.1%; 4.5 adds that from $K = 3$ the reference-relative figure falls below the reference's own error | 1.2, 4.5, risk 5, Q3, unresolved; 12.3 row 9 |
| 2 | minor | 6.4, the T22 row and Q7 tied the $N_\text{dyn}$ test's reference to the host rate (4 fs, 2 fs at 96 kHz); for modes sub-stepped at $K = 4$ ($K = 2$ at 96 kHz) it runs at their design rate, $\rho_k = 1$ and $E_\text{pred} = -\infty$ dB; for larger $K$ it is coarser than the run | Confirmed and measured (`review4/out/u1_substep_reference.txt` B: every $\rho_k$ exactly 1 on all 627 kept components at $K = 4$ at 44.1 and 48 kHz and at $K = 2$ at 96 kHz, above 1 on all of them from $K = 5$, and $K = 3$ at 96 kHz). The reference is now 4 times the rate the longitudinal modes are designed at (2 times at a 96 kHz host), $4Kf_s$ when sub-stepped, read at the host's sample instants, with $\rho_k$ at the design rate; for unsub-stepped modes that is the measured 4 fs. It stays finer than the run at every $K$: at 48 kHz its own error on C#5-C6 is 1.2-4.1%, 0.31-1.04% and 0.14-0.46% at $K$ = 1, 2 and 3, the run's against it 18-57%, 4.6-15.4% and 2.1-6.9% (u1 A). The prediction for a sub-stepped key is the nonlinear-core ADR's to measure, with the margin | 1.2, 4.5, 6.4, 6.6, Q3, Q7, risk 5, unresolved; 12.3 row 3; `review4/out/u1_substep_reference.txt` |
| 3 | minor | 3.4 put the t2 citation right after 0.868 and 0.907, which t2 does not hold (they are `review/out/r2_landing_bound.txt` L330-331 and `r3_glueline_bound.txt` L49) | Confirmed. The full-model figures cite r2 and r3; t2's citation sits with the figures t2 holds (0.867 and 0.897 on the landing points, 0.897 and 0.924 on the glue line, the 5 signed-$C_{ij}$ pairs up to 1.99) | 3.4 |
| 4 | minor | 6.1 gave the two lossless forms' misses at the cap as 8.9·10⁻³ and 8.0·10⁻³, which are their peaks' deviations from the continuous peak, not from the target $\sigma T/\tanh\sigma T$ | Confirmed (`review2/out/s1_single_mode.txt` A, L17: text/g − 1 = +8.66·10⁻³, ADR-0004/g − 1 = +7.76·10⁻³). Now 8.7·10⁻³ and 7.8·10⁻³, with their peak ratios, 1 + 8.9·10⁻³ and 1 + 8.0·10⁻³, against the target's 1 + 2.7·10⁻⁴, as 3.3 gives them | 6.1 |
| 5 | minor | 8.5's note for ADR-0004's Q8 answer, its "Waiting for you" and PROGRESS.md said "this ADR's design" and "Q2's spring": inside ADR-0004 "Q2" is ADR-0004's own Q2 (Mindlin modes), and in PROGRESS.md both are ambiguous | Confirmed (ADR-0004 L2652, L2998, L3058 and L3106 use "Q2's" for its own Q2). The note now reads "in ADR-0004's design ... ADR-0005 Q2's spring", which reads the same in all three places | 8.5 |
| 6 | minor | The T22 row wrote the spring term as "(tan u/u - 1) w abs(C_ij)", w being DESIGN.md's letter for a weight, and never defined u | Confirmed (DESIGN.md L122 and L135: w\_pn the weights; omega spelled out at L128, L170 and L196; L393's u is a flow). Now "(tan u/u - 1) omega abs(C_ij)" for the spring's compliance C, with "u = omega T / 2 for a drive at angular frequency omega"; $x_k$ is defined too, at the rate the component is designed at | 6.6 |
| 7 | minor | 1.1 cited ADR-0002 5.4, L831-833, for words that are its section 10, Q6(c), L1655-1661 | Confirmed. Cited as section 10, Q6(c), L1655-1661, with 5.4's own words as its record of it | 1.1 |
| 8 | minor | ADR-0004 1.3's table (L294) and 12's table (L2828) write the factor as $1/\cos x_n$ too, and neither 8.5 nor 1.4 accounted for them, as 8.5 does for Q8's restatements | Confirmed (with Q10's proposal, L3211-3215, the only places besides 4.2 that state it). 8.5 and 1.4 now say that 1.3's table, Q10's proposal and 12's table say what 4.2 says, keep their text, and the two notes carry the amendment | 1.4, 8.5 |
| 9 | minor | Q1's and Q2's titles and 1.3 cells left out approved text they amend, against section 11's rule: ADR-0001's notes and ADR-0002 5.4's anchors sentence for Q1, that sentence for Q2 | Confirmed. Q1's title and 1.3 cell name ADR-0001 (accepted 2026-12-01: notes on its header, 2.2, 2.3, 3.2, 3.3 and question 10) and ADR-0002 5.4's anchors sentence (accepted 2026-12-05); Q2's name that sentence and the residual sentence ADR-0004 put in DESIGN.md L223, and its notes on ADR-0004 3.3 and Q5's answer ("a note" before); Q1's and Q2's proposals list the texts. 1.4's ADR-0001 and DESIGN.md L123 rows, 8.3 and 8.4 now give those texts to Q1, Q6's sentences apart, not to Q3, which adds no words to them; Q6's title and cell name its sentences of the 2.3 note | 1.3, 1.4, 8.3, 8.4, Q1, Q2, Q6 |

### 12.5 Review 5 (2026-12-07)

5 issues, all minor. Every one is fixed. Issue 1 takes the review's first option: the evidence is
brought up to date. `theory/derivation.txt` gains its section 12, with a pointer at each place it
corrects; besides the five places the review named (4.1, 4.2, 8.2, 8.4, 10.1) these are 4.3, 4.4,
7.1, 7.2, 8.1, 10.2, 11.1 and 11.2, out of step in the same ways: six-key figures given as general,
192 kHz for the 44.1 kHz reference, the treble's inertia error left to a bound, no reference for
sub-stepped modes, or the factors' arguments. Section 6's preamble reads "sections 10-12", not "10
and 12" as suggested, because section 11 corrected section 8 too. Issue 3's list also gains
ADR-0004 1.1 (L221-223) and 13.13 (L3740-3743), which 13.13 itself counts among the places that
name the core ADR the glue line waits for. Issue 2 takes the review's three changes, issues 4 and 5
their first options; issue 4's check of every other 1.4 row against section 8 found two more
paraphrases, now exact, and one row section 8 does not word. No new measurement: every figure added
is one of `review2/`, `review3/` or `review4/` (the top components' inertia limits as
`review2/out/s2_longitudinal_keys_B.txt` prints them per key: 19.2% (C#5) to 63.2% (G1) at 48 kHz,
22.6-72.3% at 44.1 kHz, 4.92-17.7% at 96 kHz).

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The fixes for review 3's issues 1 and 4 corrected the ADR but not `theory/derivation.txt`, which the ADR still cites there: its 4.1 and 4.2 gave p2's six keys' top-component figures as general (plain ×96-200, resonance −58 to −136, inertia 40-63%), its 10.1 the bank bound's signed spring term, and section 6's preamble took thresholds from 10's corrections and from `review3/out/`, two sources for that term | Confirmed: the file predates review 3's evidence and had no section 12. Section 12, "Corrections after reviews 3 and 4", gives the 64 keys' figures (top components 8.3-16.0 kHz, $EA/T_0$ 210-476, plain ×44-270, resonance ×−23 to ×−191, inertia 19-63% at 48 kHz; 12.1), the references at 4 fs (176.4 kHz at 44.1 kHz) and at $4Kf_s$ for sub-stepped components, sub-stepping being the treble's accurate route (12.2), the entry form with $\lvert w_{in}w_{jn}\rvert$ and $\lvert C_{ij}\rvert$ (0.897 and 0.924 on the transfer pairs; with $C_{ij}$ signed, 5 glue-line pairs fail at 44.1 kHz; 12.3), and the written factors' misses of 10⁻⁹ from 44-97 Hz up and the acceleration factor's argument (12.4). The INDEX files say so. In the ADR: "sections 1-12" and the evidence list's line for section 12; 3.4 and 4.5 cite 12 beside 10.1, 4.1 and 4.2; section 6's preamble reads "as corrected in its sections 10-12", 12.3's entry form superseding 10.1's signed term; the appendix | Header, 3.4, 4.5, 6, appendix; `theory/derivation.txt` 12 |
| 2 | minor | The note for ADR-0004's Q8 answer, its "Waiting for you" and PROGRESS.md ended "The glue line's work waits for ADR-0005's approval", and 1.4 described it so, though the notes are applied only on approval; 8.5 called PROGRESS.md's status paragraph correct as it is, which holds only until then | Confirmed. The note now says what holds once applied: with ADR-0005 accepted, the glue line's work follows ADR-0005 7.1, step 5, once ADR-0004 Q5's residual spring and ADR-0004 Q1's landing-point ports exist (step 4). 8.5 says the notes are applied at acceptance and that until then the glue line waits, as ADR-0004's records say; PROGRESS.md's status paragraph is true until acceptance, which rewrites it as ADR-0004's acceptance wrote it (6d13036); 1.4's row says the same, and 12.3's row 7 carries the correction | 1.4, 8.5, 12.3 |
| 3 | minor | The list of ADR-0004's records that Q8's in-plane modes wait for the core ADR's static anchor left out 1.3's table (L292) and Q8's proposal (L3151-3157) | Confirmed, and with them 1.1 (L221-223: "Q8's glue line also waits for ADR-0005") and 13.13's record of the acceptance (L3740-3743), which counts 1.1-1.3 among those places (its 4.2, L885-888, and the header's L59-62 name ADR-0005 without Q8's wait, so they stay out); L634-635 is named as 3.2, its section. 1.4's row and 8.5's list name all eleven | 1.4, 8.5 |
| 4 | minor | 1.4 says section 8 gives the exact text, but its row for open question 9 had a sentence on the mass correction that 8.5's note lacks, and its row for ADR-0002 5.4 quoted the new clause in other words than 8.5 | Confirmed. (a) 8.5's note gains the sentence: the mass-corrected design the question names is the static anchor, for modes driven far below resonance through an internal coupling, not for heavily damped elements; it is Q1's, as in ADR-0001 2.3's note (8.4), so 1.4's row reads Q1, Q6, Q7 and 8.5 names each sentence's question. (b) 1.4 quotes 8.5's clause word for word. The other rows checked against section 8: ADR-0002 1.2's now quotes 8.5's note, and ADR-0001's names the header's mention of section 10's note as Q6's, as 8.4 does; the roadmap's row, which section 8 does not word, is named as section 6's under 1.4's sentence on the exact text | 1.4, 8.5 |
| 5 | minor | 1.1 labelled ADR-0004's questions bare "Q1:", "Q5:", "Q6:" and "Q8:", against the notation, in a list whose "Q2's spring" and "Q1 amends" are this ADR's | Confirmed. Every bullet of the list is labelled "ADR-0004 Qn:", Q9 and Q10 too, so that "Q2's spring" and "Q1 amends" read as the notation defines them. The notation now lets Q8 stand alone, as Q9 and Q10 do, since this ADR has no Q8 (review 1 made its Q8, the hybrid, Q2's fallback), and says that a question in a list of another ADR's parts ("ADR-0004 3.3 and Q5's answer") is that ADR's, as 1.3, 1.4, 8.5 and Q2 already wrote them | Notation, 1.1 |

### 12.6 The acceptance (2026-12-07)

You approved the ADR on 2026-12-07, "approve as recommended": Q1-Q7 as recommended. In this file:
the status and the date; the header's notes on the roadmap's revision 14 and on the line numbers,
which are those before acceptance (Base); 1.1's approval; 1.2's heading and its Q5 bullet; 1.3's
answers, dated; 1.4's column of what was applied; the wording the answers settle in the paragraph
on the protected discretization, 4.2, 4.7, 5.4, 7.1 (what lands when, as approved), 7.3 and
section 8's introduction; 8.6; section 11's introduction, its table of answers and each answer
beside its question, whose text stays as asked; the unresolved list's item on the numbers, now
closed. The test row's number, T22, replaces the placeholder wherever the ADR names the row: 1.4,
4.7, 6.6, 8.5's unchanged lines and the review records. At acceptance it replaced the placeholder
in Q6's body too, though section 11 says each question keeps its text as asked; the acceptance's
check put that body back as asked, and Q6's answer now says the row is T22 (12.7). No figure
changed.

### 12.7 The acceptance checked (2026-12-07)

A check of the acceptance commit (968f1a1) against the ADR you approved (9a63097), against
DESIGN.md, ADR-0001 to ADR-0004 and PROGRESS.md at ac776bb, and against the physics roadmap raised
6 issues (all minor); all are fixed here. It confirmed the rest: DESIGN.md took section 8's text
word for word and nothing else (751 lines; checked again here); ADR-0001 to ADR-0004, rebuilt from
ac776bb with section 8's texts, give the acceptance's files, line breaks aside, but for two commas,
ADR-0001's header's (issue 4) and ADR-0003's in T20's clause, which 8.6 records; every row of 1.4
and every item of 8.1-8.5 is applied, the code comments waiting for the machinery (7.1, step 1) and
the roadmap's 7.3 row replaced in its revision 14; the answers as recorded match your decision; and
no figure changed. Nothing new was measured here, and the only numbers added are line numbers
(issue 2). DESIGN.md is unchanged here.

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The acceptance changed Q6's body: "as the T22 row says (4.7)", where the question as asked says "the T2x row". Section 11's introduction and 12.6 say each question keeps its text as asked, with its answer added (as ADR-0004's do since its check, ADR-0004 13.14), while 12.6 listed "Q6 (its only change)" among the places relabelled | Confirmed: section 11's bodies, compared with 9a63097's without their answers, differ only there. Q6's body reads "the T2x row" again; its answer adds "The T2x row is T22 (6.6)."; 12.6 drops Q6 from the places relabelled and records the relabel and its reversal. The other places relabelled (1.4, 4.7, 6.6, 8.5's unchanged lines, the review records) are no question's text and keep T22. The acceptance's commit message, which names Q6 among them, stays as written | 11 (Q6), 12.6 |
| 2 | minor | PROGRESS.md's ADR-0004 entry, under "Not amended (no approved text yet)", still said that DESIGN.md L71 and L128 "name the soundboard's high-band elements as the synthetic elements (ADR-0005 proposes new text for both)", though both carry this ADR's text since the acceptance: L128 no longer names them, and L71 names them only "while they remain". ADR-0004's acceptance met the same case in ADR-0003's entry with "(approved since, on 2026-12-07: its entry above)" (6d13036) | Confirmed. The parenthesis now ends "; both amended since, on 2026-12-07, by ADR-0005: its entry above". The bullet's other five lines were cited before this ADR's text moved them (its L529, "300 board and case modes", is the `.bdsmt` line now); a sentence gives them as they are now: L163, L191, L203, L535 and L660 | PROGRESS.md (ADR-0004's entry) |
| 3 | minor | ADR-0004 risk 7's note, "Measured in ADR-0005 4.3.", was a paragraph of its own inside the risk, after a blank line. Under CommonMark a list item holding two blocks separated by a blank line makes the whole list loose, so all 18 risks rendered with paragraph spacing; at ac776bb the list had no blank line inside it. 8.5 only adds the sentence after risk 7 | Confirmed. The note now ends the risk's last paragraph ("... is not examined. Measured in ADR-0005 4.3."), so the list has no blank line inside it again; 8.6 reads "risk 7's note appended to the risk's last sentence" | ADR-0004 risk 7; 8.6 |
| 4 | minor | ADR-0001's header read "(merged to `main` in PR #1), and amended by ADR-0005: ...", with a comma 8.4's clause does not have and 8.6 did not record. ADR-0003's comma, which 8.6 records, keeps T20's clause unambiguous; this one is not needed | Confirmed. The comma is gone: "(merged to `main` in PR #1) and amended by ADR-0005: 2.2, ...", as 8.4 words the clause | ADR-0001's header |
| 5 | minor | 5.3 still said "The mass form is recommended", though it is approved: Q1 approved DESIGN.md L123's text, which is the mass form, and 7.1's step 1 builds the static anchor in it. 5.4's parallel wording was updated at acceptance ("recommended, and approved with Q2 on 2026-12-07") | Confirmed. 5.3: "The mass form, recommended (`engine/code_map.txt` 2; `engine/out/cost.txt`), was approved with Q1 on 2026-12-07 (DESIGN.md L123; 7.1, step 1)" | 5.3 |
| 6 | minor | Two lines of the physics roadmap's revision 14 still had the glue line wait for the static anchor: 4.1's "ADR-0004 Q8 (approved; after the core ADR's static anchor, ADR-0005, 6)" and its Q8's item on what M3 builds meanwhile, "(its Q8, after the core ADR's static anchor, ADR-0005)". Revision 14's header, section 6, 7.2's item 1 and Q6's answer say, as 4.4 does, that in ADR-0004's design the in-plane modes need Q2's spring, not the static anchor | Confirmed. 4.1: "(approved; following ADR-0005 7.1, step 5: in ADR-0004's design the in-plane modes need ADR-0005 Q2's spring, not the static anchor, ADR-0005 4.4; 6)"; Q8: "(its Q8, following ADR-0005 7.1, step 5)"; revision 14's header names both changes. The roadmap stays at revision 14 (gitignored), and no number in it changed | The roadmap (its header, 4.1, Q8) |

Also brought in line: the header names this check, 8.6 names its places as they stand after it,
and the appendix's row for section 12 includes it. The physics roadmap's revision 14 reads this
ADR at 968f1a1; it quotes none of the text this check changed here, and every section and
question number it cites is the same, so this check's changes here needed none there; its only
changes there are issue 6's two lines and the note of them in revision 14's header. A second
check found two more sentences there, in its section 6, that the acceptance had made wrong (12.8).
PROGRESS.md's entry for this ADR records the check.

Tests at this revision: `ctest --preset dev` 350 of 350 passed, `uv run pytest` 536 passed and 2
skipped.

### 12.8 The acceptance checked again (2026-12-07)

A second check read the first check's fixes (12372f4) against the ADR you approved (9a63097),
against DESIGN.md, ADR-0001 to ADR-0004 and PROGRESS.md at ac776bb, and against the physics
roadmap. It raised one issue (minor), fixed here. It confirmed the rest: the first check's six
fixes are as it recommended; DESIGN.md, rebuilt from ac776bb with section 8's texts, is the file
here exactly (751 lines), unchanged since the acceptance; ADR-0001 to ADR-0004 differ from
ac776bb only by section 8's notes, word for word where 8.4 and 8.5 place them, ADR-0003's comma
apart (8.6); each question's body is 9a63097's with only its answer added; every row of 1.4 is
applied, the code comments waiting for the machinery (7.1, step 1) and the roadmap's 7.3 row
replaced in its revision 14; PROGRESS.md's moved line numbers are right; and no figure changed.
Nothing new was measured here, and no number changed. DESIGN.md is unchanged here.

| # | Severity | Finding | Resolution | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The paragraph of the physics roadmap's section 6 that its revision 14 edited still had two sentences from revision 13 that the acceptance made wrong. One said that ADR-0004 Q8's in-plane modes hold the bridge's foot quasi-statically at low frequency, "so the core ADR's static anchor is needed before them, in M3", in the paragraph whose last sentence says, as 4.4 does, that in ADR-0004's design the MA-R+ spring (Q2), not the static anchor, is what those modes need: the claim 12.7's issue 6 removed from the roadmap's 4.1 and Q8. The other listed among the core ADR's own questions the tails' effect on low partials' pitch, "(unmeasured; ADR-0004 risk 7)", which 4.3 measured, as the roadmap's own Q6 answer and ADR-0004 risk 7's note ("Measured in ADR-0005 4.3.") say. So 12.7 claimed too much: its row 6 named section 6 among the places that say what 4.4 says, and its closing paragraph said that apart from issue 6's two lines the roadmap holds as written | Confirmed. Section 6: "so the core ADR is needed before them, in M3", the last sentence saying what those modes need, and "(ADR-0004 risk 7; measured since in ADR-0005 4.3)"; revision 14's header names both sentences beside 4.1 and Q8. 12.7's closing paragraph now says what that check changed in the roadmap, and points here, where it said the roadmap holds as written; its row 6 stays as the check gave it, section 6's last sentence being the one that said so then. The roadmap stays at revision 14 (gitignored), and no number in it changed | The roadmap (its header, 6); 12.7 |

Also brought in line: the header names this check, and the appendix's row for section 12 includes
it. 8.6's places are as 12.7 left them. The physics roadmap's revision 14 reads this ADR at
968f1a1; it quotes none of the text this check changed here (the header's status, 12.7's closing
paragraph, this section and the appendix's row), and every section and question number it cites
is the same. PROGRESS.md's entry for this ADR records the check.

Tests at this revision: `ctest --preset dev` 350 of 350 passed, `uv run pytest` 536 passed and 2
skipped.

---

## Appendix: evidence by section

Paths relative to `artifacts/adr0005/` unless they start with `artifacts/`.

| Section | Files |
| --- | --- |
| 1, 2.2 | `theory/out/p1_single_mode.txt` A; `engine/out/factors.txt`; `theory/derivation.txt` 2; `review2/out/s2_longitudinal_keys_B.txt` and `review3/out/t1_longitudinal_keys.txt` A, B (1.2's longitudinal figures) |
| 2.3 | `theory/INDEX.txt`; `engine/INDEX.txt`; `theory/out/p0_verify.txt` |
| 3.1 | `theory/derivation.txt` 1-2; `theory/out/p0_verify.txt` 2-3; `theory/out/p1_single_mode.txt` D, H |
| 3.2 | `theory/derivation.txt` 3.1-3.2; `theory/out/p0_verify.txt` 5; `engine/out/test_mode_anchor.txt` [design], [forms]; `engine/code_map.txt` 1 |
| 3.3 | `theory/derivation.txt` 3.2, 10.3, 11.1, 12.4; `theory/out/p1_single_mode.txt` A, B; `review/out/r1_single_mode.txt` A; `review2/out/s1_single_mode.txt` A; `review3/out/t1_longitudinal_keys.txt` C, D |
| 3.4 | `theory/derivation.txt` 3.3, 10.1, 11.4, 12.3; `theory/out/p1_single_mode.txt` C-E; `review/out/r1_single_mode.txt` B, `r2_landing_bound.txt`, `r3_glueline_bound.txt`; `review2/out/s1_single_mode.txt` C; `review3/out/t2_transfer_bound.txt` |
| 3.5 | `theory/derivation.txt` 6; `theory/out/p0_verify.txt` 4; `theory/out/p5_energy.txt` 1-3; `engine/out/test_mode_anchor.txt` [energy] |
| 3.6 | `theory/derivation.txt` 5.1-5.5; `theory/out/p1_single_mode.txt` F; `theory/out/p3_inplane.txt` C; `theory/out/p3b_psd.txt`; `theory/out/p4_bending_tails.txt` B; `engine/out/static_correction.txt` |
| 3.7 | `theory/derivation.txt` 5.3, 5.6, 10.5; `review/out/r1_single_mode.txt` C |
| 4.1 | `theory/derivation.txt` 7; `engine/migration.txt` 4 |
| 4.2 | `theory/derivation.txt` 5.6, 7.1; `theory/out/p1_single_mode.txt` A; `engine/out/schur.txt` |
| 4.3 | `theory/out/p4_bending_tails.txt` A-C and `.json`; `theory/derivation.txt` 7.3; `engine/out/static_correction.txt`; `review/out/r5_gate_partials.txt` |
| 4.4 | `theory/out/p3_inplane.txt` A-D and `.json`; `theory/out/p3b_psd.txt`; `theory/out/p6_summary.txt` 1; `theory/derivation.txt` 7.4, 9.2, 9.4, 10.4 |
| 4.5 | `theory/out/p2_longitudinal.txt` A-C; `theory/out/p6_summary.txt` 2; `theory/derivation.txt` 4, 10.2, 11.2, 12.1, 12.2; `review/out/r4_longitudinal_ndyn.txt`, `r1_single_mode.txt` D; `review2/out/s2_longitudinal_keys_A.txt`, `_B.txt`, `s3_components.txt`; `review3/out/t1_longitudinal_keys.txt` A, B; `review4/out/u1_substep_reference.txt`; `artifacts/physics-roadmap/strings/convergence_dc.txt`; `engine/out/schur.txt`; `engine/migration.txt` 4; ADR-0002 6.2, 6.7, 6.10 |
| 4.6 | `theory/derivation.txt` 1.3, 7.5 |
| 4.7 | `theory/out/p1_single_mode.txt` G; `theory/derivation.txt` 7.7; `engine/out/test_mode_anchor.txt` [physical]; `review2/out/s1_single_mode.txt` B |
| 5.1-5.3 | `engine/code_map.txt`; `engine/out/anchor_core.patch`; `engine/out/test_mode_anchor.txt`; `engine/out/cost.txt` |
| 5.4 | `theory/derivation.txt` 5.7; `theory/out/p7_plan_time.txt`; ADR-0004 3.3, 6.8, 6.9 (the engine's estimate scales 6.8's $Y_H$ build) |
| 5.5 | `engine/out/schur.txt`; `engine/builds/v-q9.ctest.log` |
| 5.6 | `engine/out/cost.txt`; `theory/out/p7_plan_time.txt`; ADR-0004 6.8, 6.9 |
| 6 | `theory/derivation.txt` 8, 9.3, 9.5, 10-12; `theory/out/p0_verify.txt`; `theory/out/p2_longitudinal.txt` B, C; `theory/out/p3_inplane.txt` B; `theory/out/p6_summary.txt`; `engine/out/test_mode_anchor.txt`; `engine/migration.txt` 2; `review/out/r1`-`r4`; `review2/out/s1`-`s3`; `review3/out/t1`, `t2`; `review4/out/u1_substep_reference.txt` |
| 7 | `engine/migration.txt`; `engine/out/variants.txt`; `engine/builds/*.ctest.log`; `engine/out/anchor_core.patch`, `anchor_tests.patch`; `bench/bench_board.cpp` and PROGRESS.md on the merged branch (no `bench/baseline.json`) |
| 8 | `engine/text_changes.txt`; DESIGN.md, ADR-0001 to ADR-0004 and PROGRESS.md on the merged branch (`milestone/m3` at ac776bb, merged as 2ce746d; ADR-0004 as merged in 4951334, its file 144e7c8's) |
| 9 | the sections each risk names; `engine/migration.txt` 4; `theory/derivation.txt` 1.3, 9.2 |
| 10 | the sections each row names |
| 12 | `review/INDEX.txt`, `review2/INDEX.txt`, `review3/INDEX.txt`, `review4/INDEX.txt` and the files each row names; the reviews' issues, and the acceptance checks' (12.7, 12.8), as relayed by the workflow (no file) |
