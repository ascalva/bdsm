# ADR-0005: Modes driven away from their poles (the core ADR)

- Status: proposed on 2026-12-07. Nothing here is built. It changes the mode discretization,
  which CLAUDE.md protects ("Ask before changing ... the mode discretization") and DESIGN.md L71
  and L128 state, so it needs your approval of its own. ADR-0004 Q8, which you approved on
  2026-12-07, brings it into M3 ahead of the board's membrane on exactly those terms. Section 11
  lists what needs your answer (Q1-Q8), each with a recommendation and with whether it changes
  the protected discretization; approving the ADR accepts everything else. Under ADR-0003 2.1 it
  is neither a Level-0 nor a Level-1 change: it changes results by design, so each part lands on
  its own approval and its own tests, not through the accuracy gate (7.3).
- Date: 2026-12-07
- Scope: what a pole-matched mode gets wrong away from its poles; one exactness anchor per mode
  role (resonance, static, synthetic) and the static correction at a bank's ports (mode
  acceleration, projected to stay passive); their exactness and error bounds; which role each of
  the engine's modes takes (strings, board, longitudinal and in-plane modes, cavities, heavily
  damped elements); the engine's changes and their cost; tests by mobility; the migration; the
  text of DESIGN.md L71 and L128 and of ADR-0001 2.2-2.3.
- Why now:
  - ADR-0004 Q8 (approved 2026-12-07) computes the glue line with the board's membrane (in-plane)
    degrees of freedom in M3, and "brings the core ADR's static anchor into M3 first, for its own
    approval" (ADR-0004 1.3).
  - The physics roadmap (`artifacts/physics-roadmap/physics-roadmap.md`, revision 12) proposes
    this ADR: its section 6 ("A prerequisite in the numerical core: modes driven away from their
    poles"), 7.1's row 0005, 7.3's test row and its Q6.
  - ADR-0001 2.3 says that a mass correction restoring a mode's level "would need its own ADR",
    and PROGRESS.md open question 9 asks whether to "plan a mass-corrected design in an ADR".
- Source of truth: DESIGN.md (L71; "Numerical core contract", L114-137), ADR-0001 as accepted
  (2.1-2.4, 3.1-3.3), ADR-0002 5.4, ADR-0003 as accepted on 2026-12-07 (branch `adr/0003` at
  02493d1: 2.1's levels and accuracy gate, 7.3), ADR-0004 as you approved it on 2026-12-07, all
  ten questions (branch `adr/0004` at 7892a90: 3.3, 4.2, 4.5, 6.8, 6.9, risk 7, Q5, Q8, Q9, Q10),
  and PROGRESS.md at fbf823b (the dampers' warping compensation, confirmed 2026-12-06; open
  questions 9, 22 and 23).
- Base: branch `adr/0005` from `milestone/m3` at fbf823b. Every DESIGN.md, ADR-0001, ADR-0002,
  PROGRESS.md and code reference was checked against fbf823b. DESIGN.md L71 and L128 read the same
  on `adr/0003` and `adr/0004`.
- Evidence: in `artifacts/adr0005/` (gitignored, so local to the machine that ran it). Paths below
  are relative to it unless they start with `artifacts/`.
  - `theory/`: the derivations (`derivation.txt`, sections 1-9) and Python prototypes (`py/`,
    `out/p0_verify.txt` to `out/p7_plan_time.txt`, `INDEX.txt`). The prototypes reproduce the
    engine's own coefficients through `pmcore` to 3.4·10⁻¹⁶ (`theory/out/p0_verify.txt` 1).
  - `engine/`: the engine side (`INDEX.txt`, `code_map.txt`, `text_changes.txt`,
    `migration.txt`): a scratch implementation of the static anchor in a `git archive` of fbf823b
    (`export-anchor/`; `out/anchor_core.patch`, `out/anchor_tests.patch`), variants that switch
    on ADR-0004 Q9, Q10 and a stress test (`export-variants/`; `out/variants.txt`,
    `builds/*.ctest.log`), and four programs (`src/`; `out/factors.txt`, `out/schur.txt`,
    `out/cost.txt`, `out/static_correction.txt`).
  - From the physics roadmap: its strings study (`artifacts/physics-roadmap/strings/`,
    `convergence_dc.txt`, the nonlinear prototype with mass-corrected longitudinal modes) and
    `artifacts/physics-roadmap/roadmap/r1_sizing.txt` §5.

  Every number below is measured (where and how is stated), derived in the text or in the files
  named, or labelled an estimate. Nothing in the repository changed while the studies ran.
- Machine: the M2 Pro of PROGRESS.md, shared with other agents: 1-minute load 8-40 during the
  theory's runs and 9-31 during the engine's (each output file prints its load). Results in bits,
  tests, audits and closed forms do not depend on load. The few timings are minima of interleaved
  rounds; ADR-0003 P1's quiet machine confirms them.

**What changes in the protected discretization, if approved.** Today one rule sets every mode:
pole matching with the modal mass and plain weights (ADR-0001 2.2), with one exception, the
bilinear design for synthetic elements (ADR-0002 Q6). This ADR keeps pole matching, so every pole
stays exact, and adds three things:

1. a per-mode exactness anchor chosen by the mode's role: the resonance anchor (compensated
   weights; decided for the dampers, approved for the string-board junction by ADR-0004 Q9 and
   Q10) or the static anchor (a corrected mass; new);
2. the static correction at a bank's ports: ADR-0004 Q5's residual spring also carries the kept
   modes' static correction, projected to stay passive (new);
3. the bilinear design for heavily damped physical elements (new for them; today's design for
   synthetic elements).

None of these changes the port contract (`flow_free`, `Y0`, `apply`, `energy`), a junction, a
contact law or a kernel. Every anchor is a value set at plan time.

Notation: ADR-0001's and ADR-0004's. $T = 1/f_s$. For mode $n$, $x_n = \omega_nT/2$
($\pi f_n/f_s$ for a lightly damped mode; $\omega_n^2 = \omega_{dn}^2 + \sigma_n^2$) and
$k_n = m_n\omega_n^2$ its physical stiffness; $\Omega_n = (2/T)\tan x_n$ its mapped frequency
(lossless). For a drive at $\omega$, $u = \omega T/2$ and $\hat\omega = (2/T)\tan u$, the drive
frequency as the trapezoidal rule sees it. "Mobility" is the port contract's: step-mean flow per
step-mean effort, compared with the continuous mobility at the same true frequency
(`theory/derivation.txt`, its preamble). "Static compliance" is displacement per force at DC;
"conductance at resonance" is $\mathrm{Re}\,Y$ at the mode's peak. The anchors are **plain**
(today's), **resonance** and **static**; the port springs are **MA**, **MA-R** and **MA-R+** (3.6);
**hyb+** is the hybrid of section 10. "Qn" is question n of section 11; ADR-0004's are written
"ADR-0004 Qn".

---

## 1. Summary

### 1.1 What is decided

- **ADR-0004, approved on 2026-12-07, all ten questions.** Four bear on this ADR:
  - Q5: every board mode to 0.45 fs at every rate, plus the omitted modes' residual compliance as
    a trapezoidal spring on the ports (ADR-0004 3.3);
  - Q8: the glue line computed with the board's membrane in M3; it brings this ADR into M3
    first, for its own approval;
  - Q9: each string mode's boundary-coupling weight $M_{qb,n}$ times $x_n/\sin x_n$;
  - Q10: each board mode's port weights divided by $\cos x_n$ and its mic weights times
    $x_n/\sin x_n$ (acceleration) and divided by $\cos x_n$ (velocity), "on every table: the
    stand-in's, the bridge's coupled table and M10's FEM tables".
- **The dampers' warping compensation** (your confirmation of 2026-12-06; PROGRESS.md; DESIGN.md
  L213): the damper port's weights times $1/\cos x_n$ (`warp_compensate_port`,
  `core/include/pm/resonators/string_modes.hpp:155-171`).
- **Accuracy first** (your standing rule): the exact formulation is the default; where every
  option idealizes, this ADR names what each idealizes and recommends the most accurate; no choice
  is put as accuracy against cost. **Performance stays a priority** (PROGRESS open question 22):
  everything proposed here costs nothing at run time (5.6).
- **The audio path in double** (2026-12-07; PROGRESS open question 23).
- **ADR-0003, accepted on 2026-12-07:** Level 0 is bit-identical, Level 1 is the same equations
  rounded differently and lands only through the accuracy gate. A change of the discretization
  is neither (7.3).

### 1.2 What this ADR proposes

**The finding.** Pole matching fixes each mode's two poles. That leaves one free gain per mode,
and one gain makes the mode exact at one drive frequency, never two (3.2). Today's gain makes the
mode exact far above its resonance. Below it, its static stiffness is $(\tan x/x)^2$ too high
(×1.22 at 8 kHz, ×2.74 at 16 kHz and ×19.95 at the cap, 0.45 fs, at 48 kHz); at its resonance its
conductance, and the energy an impulse leaves in it, are $\cos^2x$ of the physical values (0.75,
0.25 and 0.024 at the same points) (`theory/out/p1_single_mode.txt` A; `engine/out/factors.txt`).

- **The rule (Q1).** Anchor each mode where its role drives it. Carry the static part exactly at
  the ports, through a Craig-Bampton constraint mode or a spring, and let the modes carry the
  resonance (`theory/derivation.txt` 7). Three anchors, each one gain per mode, each keeping
  every pole bit for bit:
  - **resonance** (the warping compensation): exact conductance, power and velocity at
    resonance; for modes driven at their resonances (the strings' transverse modes, the board);
  - **static** (a mass correction, $m' = m\omega^2/\Omega^2$): exact static stiffness, and the
    physical stored energy at DC and at resonance; for modes driven far below resonance through
    an internal coupling (the strings' longitudinal modes);
  - **synthetic** (the bilinear design): exact mass, damping and stiffness, poles warped; for
    non-modal elements and, under Q6, heavily damped physical elements.
- **The board (Q2): the resonance anchor of ADR-0004 Q10 plus the MA-R+ spring.** ADR-0004 Q5's
  residual spring also carries the kept modes' static correction, projected onto its positive
  semidefinite part at plan time, so it stays passive. On the bare stand-in's 88 landing points,
  where this ADR measures ADR-0004 risk 7, it removes most of that error: C8's fundamental from
  −0.236 to −0.050 cent at 48 kHz, low partials within 0.006 cent, every partial within 0.072 cent,
  the board's loss exact as with Q10 alone (`theory/out/p4_bending_tails.txt` A). It is passive by
  construction and adds no run-time work. This is what ADR-0004 Q8 needs in M3 (4.4).
- **The board's in-plane modes (ADR-0004 Q8).** In ADR-0004's design the membrane enters the
  generator's coupled table, so the in-plane modes' quasi-static hold on the bridge's foot is
  solved offline, in continuous time; the engine sees coupled modes at the landing points, which
  Q2 covers. If the membrane is ever carried as its own bank at the glue line, MA-R applies
  there: its spring is positive semidefinite on every glue-line port set tried, and it holds the
  composite fraction within 0.52% below 2 kHz at 48 kHz (`theory/out/p3_inplane.txt` D,
  `theory/out/p3b_psd.txt`).
- **Longitudinal string modes (Q3): the static anchor.** Exact static residual tension where
  plain modes leave it 1.09-201 times too large; the bridge's along-string force within −38 to
  −55 dB complex error of a 192 kHz reference below 4 kHz at 48 kHz
  (`theory/out/p2_longitudinal.txt` A, C). What remains, the inertia term's $(x/\tan x)^2$, is the
  passive limit with exact poles (3.7).
- **Other banks driven below resonance (Q4):** through ports, MA-R where its spring is positive
  semidefinite, else MA-R+; through an internal coupling, the static anchor.
- **The strings (Q5).** Their transverse modes take the resonance anchor at every port that drives
  them at resonance (decided for the dampers, approved for the bridge coupling). The hammer's
  contact port is plain today and gives each partial $\cos^2x$ of the energy it should (−1.25 dB
  at 8 kHz, −6 dB at 16 kHz at 48 kHz; `theory/derivation.txt` 7.1): Q5 asks to approve the
  resonance anchor there as a direction, built after a check under the nonlinear contact.
- **Heavily damped physical elements (Q6): the bilinear design.** A felt-like element of 2 g,
  2000 kg/s and 2·10⁶ N/m is 10.4 times too mobile pole-matched at 48 kHz and 1.000 of the
  physical up to 10 kHz with the bilinear design (`theory/out/p1_single_mode.txt` G).
- **Tests by mobility (Q7)**, not only by poles: per mode, per bank against the continuous model,
  time stepping against the closed form, high-rate references anchored the same way and compared
  by complex error, T3 and a plan-time positive-semidefiniteness check (section 6).
- **Not now (Q8):** the hybrid, which would amend ADR-0004 Q10 for the board's modes above the
  strings' cap.
- **Cost.** Nothing at run time, for any anchor or spring: the same kernels, the same bytes
  (measured: the board's step 0.996-0.998 of today's; `engine/out/cost.txt`). Plan time: the
  static anchor's designs take +2.2 ns per mode (the bank build +0.4-0.5%); the MA-R+ spring at
  468 rows took 29-39 ms with numpy's BLAS (`theory/out/p7_plan_time.txt`).

### 1.3 Decisions for you

| Q | What it asks | Changes the protected mode discretization? | Recommendation |
| --- | --- | --- | --- |
| Q1 | The rule: one exactness anchor per mode role, the static part at the ports carried by a constraint mode or a spring; DESIGN.md L71 and L128 and ADR-0001 2.2-2.3 as section 8 words them; the machinery lands in M3 as section 7 orders it | Yes: this is the change | Approve |
| Q2 | Every board table (the stand-in's, ADR-0004's coupled table with the membrane, M10's FEM tables): ADR-0004 Q5's spring also carries the kept modes' static correction, projected to stay passive at plan time (MA-R+), with ADR-0004 Q10 as approved; the projection by an in-house plan-time eigensolver | Yes: the board's ports | Approve |
| Q3 | The strings' longitudinal modes: the static anchor, when they are built (M8, the nonlinear-core ADR) | Yes, from M8 | Approve |
| Q4 | Other banks driven below resonance: MA-R where its spring is positive semidefinite, else MA-R+; the static anchor for internal couplings | Yes, as each is built | Approve |
| Q5 | The hammer's contact port: the resonance anchor, as a direction now, built only after a check under the nonlinear contact | Yes, when built | Approve the direction |
| Q6 | Heavily damped physical elements: the bilinear design; the M2 lumped board keeps today's design | Yes, for those elements | Approve |
| Q7 | Tests by mobility and their DESIGN.md row, replacing the roadmap's 2 dB rms criterion | No (tests) | Approve |
| Q8 | The hybrid: the static anchor on the board's modes above the strings' cap | It would amend ADR-0004 Q10 | Not now |

### 1.4 What this ADR amends, if approved

| Text | Amendment | Q |
| --- | --- | --- |
| DESIGN.md L71 | The settled decision: anchors per role at plan time, the ports' static correction, synthetic and heavily damped elements | Q1, Q2, Q6 |
| DESIGN.md L128 | The discretization's first bullet: the warp in numbers, the three roles, the spring, tests by mobility | Q1-Q4, Q6 |
| DESIGN.md L123 | A static-anchored mode runs with $m'_n$, computed at plan time; the table keeps $m_n$ | Q1, Q3 |
| DESIGN.md's test table | A new row after T21 and ADR-0004's tests | Q7 |
| ADR-0001 header, 2.2 (L161-163), 2.3 (L176-178, L194-198), 3.2 (L287), 3.3 (L337-340), question 10 (L1333-1335) | Appended paragraphs and sentences marked "Amended by ADR-0005" | Q1, Q3, Q6 |
| ADR-0002 5.4 (L833) | "Board, string and case modes keep pole matching" gains their anchors | Q1, Q2 |
| ADR-0004 3.3 and Q5 | The residual spring also carries the kept modes' static correction, projected; its form, run-time cost and place in the step are unchanged | Q2 |
| ADR-0004 risk 7 | Measured here (4.3) | — |
| PROGRESS.md open question 9 | Answered: tables are checked by mobility, and the mass-corrected design is this ADR's static anchor | Q1, Q6, Q7 |
| The physics roadmap's 7.3 row for this ADR | Replaced by section 6 | Q7 |

Section 8 gives the exact text.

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
  run-time cost; whether the static correction can ride on Q5's spring without a projection
  (`engine/INDEX.txt`, `engine/migration.txt`).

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
  2.2). Through `pmcore.design_resonant_mode`, $c_q$ and $\delta$ came out bitwise equal in 1080 of
  1080 designs (`theory/out/p0_verify.txt` 5); in the engine's scratch implementation $c_q$,
  $\delta$, $c_v$ and the discrete polynomial were bit-identical over 964 designs per rate at 44.1,
  48 and 96 kHz (`engine/out/test_mode_anchor.txt` [design]).
- **Passivity.** $Y_0 = \sum g\,ww^\mathsf T y_0$ stays a Gram matrix with positive weights, and the
  stored energy uses $m' > 0$ (`theory/derivation.txt` 3.1).
- **T3's exact balance** (3.5).

**One gain, one exact frequency.** Exactness at DC needs $g = (\tan x/x)^2$; at resonance it needs
$g = 1/\cos^2x$. They agree only at $x = 0$. So a mode carries one anchor, and the choice is the
mode's role (`theory/derivation.txt` 3.2; `engine/code_map.txt` 1).

### 3.3 The three anchors

Every anchor keeps the poles exact; each makes the mode's level exact at one place
(`theory/derivation.txt` 3.2; values at 48 kHz from `theory/out/p1_single_mode.txt` A):

| Anchor | Gain $g$ | Written as | Level exact at | Static compliance | Peak conductance and impulse energy | Mass line far above resonance |
| --- | --- | --- | --- | --- | --- | --- |
| plain (today) | 1 | modal mass, plain weights | far above resonance | $(x/\tan x)^2$ | $\cos^2x$ | exact |
| static | $(\tan x/x)^2$ | mass $m' = m(x/\tan x)^2 = m\omega^2/\Omega^2$ | DC | 1 | $(\sin x/x)^2$ | $(\tan x/x)^2$ too mobile |
| resonance | $1/\cos^2x$ | weights $w/\cos x$ | resonance | $(x/\sin x)^2$ | 1 | $1/\cos^2x$ too mobile |

| At 48 kHz | 4 kHz | 8 kHz | 16 kHz | the cap |
| --- | --- | --- | --- | --- |
| static anchor: peak conductance | 0.977 | 0.912 | 0.684 | 0.488 |
| resonance anchor: static compliance | 1.023 | 1.097 | 1.462 | 2.049 |
| static anchor: mass line (too mobile by) | 1.048 | 1.216 | 2.736 | 19.95 |
| resonance anchor: mass line (too mobile by) | 1.072 | 1.333 | 4.000 | 40.86 |

- The resonance anchor is the warping compensation: `warp_compensate_port`'s factor
  $\sqrt{1 + (T\Omega_n/2)^2} = 1/\cos x_n$ on port weights; a weight read through an acceleration
  (a string's coupling to its bridge, ADR-0004 Q9; a mic's acceleration term, ADR-0004 Q10) takes
  $x_n/\sin x_n$, and a mic's velocity weight $1/\cos x_n$ (ADR-0004 4.2).
- An example between the limits: an 8 kHz mode at 48 kHz driven at 12 kHz is −3.68 dB off plain,
  −1.98 dB static and −1.18 dB resonance-anchored (`theory/out/p1_single_mode.txt` B).

### 3.4 Between DC and the pole: error bounds

For every mode above the drive, $x > u$ (`theory/derivation.txt` 3.3;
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

with $C_\text{res} = \sum_\text{omitted} ww^\mathsf T/k$, ADR-0004 3.3's residual compliance (Q5).
This is the element ADR-0004 Q5 already adds; only its value changes, at plan time. The ports'
static compliance is then exact at every port pair, whatever the gains. This is the mode
acceleration method of structural dynamics in port form. Three forms:

- **MA** (plain modes): every kept term is $(1 - (x/\tan x)^2)/k > 0$, so the spring is positive
  semidefinite for any port set: passive, exact static compliance, peak conductance still
  $\cos^2x$.
- **MA-R** (resonance-anchored modes): exact poles, exact static compliance and exact peak
  conductance at once. Below resonance its dynamic term is $(x/\sin x)^2$ times the static
  anchor's, closer to the continuous one (`theory/out/p1_single_mode.txt` F), so it is the most
  accurate form below the pole (3.4's table). Its kept terms $(1 - (x/\sin x)^2)/k$ are negative:
  it is passive if and only if the whole spring is positive semidefinite.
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

- **Per mode, the static correction needs a negative spring.** In the prototype frame a lossless
  mode with its own series spring has $Y(s) = k_ns/(s^2 + \Omega^2) + k_\infty s$. Static exactness
  with the resonance gain needs $k_\infty = (1/k)(1 - (x/\sin x)^2) < 0$, a negative compliance,
  which no passive one-port has (Foster's reactance theorem). Over a bank the omitted modes must
  cover the kept modes' overshoot in every port direction (3.6) (`theory/derivation.txt` 5.3).
- **With exact poles, the static term and the low-frequency inertia cannot both be exact.** A
  passive section with the exact poles is $Y = k_n\tilde s/(\tilde s^2 + \Omega^2) + k_\infty\tilde s$
  with $k_n, k_\infty \ge 0$. Matching the continuous mode's static term $1/k$ and its
  low-frequency inertia term needs $k_\infty = -(x^2/3)/k + O(x^4) < 0$. So the static anchor's
  inertia error, $(x/\tan x)^2$ in the term that carries a longitudinal mode's force on the bridge,
  is the passive limit with exact poles (`theory/derivation.txt` 5.6). The bilinear design, exact
  in $k$ and $m$, warps the poles instead: C4's first longitudinal mode at 48 kHz moves from 4071
  to 3979 Hz, −40 cents (the same section).
- **Driven by the physical inertia instead** (accurate to $O(u^2)$ in the inertia term), mode
  acceleration's kinetic energy $\begin{bmatrix}m' & m\\ m & m\end{bmatrix}$ is indefinite
  ($m' < m$): not passive. It is shown for scale only (4.5; `theory/derivation.txt` 5.6).

---

## 4. The rule: an anchor per mode role

### 4.1 The roles

The rule (`theory/derivation.txt` 7): **anchor each mode where its role drives it; carry the static
part exactly at the ports, through a constraint mode (Craig-Bampton) or a spring, and let the modes
carry the resonance.**

| Modes | How they are driven | Anchor | Static part at the ports | Where decided |
| --- | --- | --- | --- | --- |
| The strings' transverse modes | at their resonances: hammer, bridge, dampers | resonance at every port that drives them at resonance | exact through the Craig-Bampton constraint mode | dampers 2026-12-06; bridge coupling ADR-0004 Q9; hammer port Q5 (4.2) |
| Board modes: bending, and the coupled table's (bridge, membrane) | at resonance by the partials; below it by their tails | resonance (ADR-0004 Q10) | MA-R+ spring at the ports | Q2 (4.3, 4.4) |
| A bank driven below resonance through ports (a membrane carried as its own bank at the glue line) | below resonance | resonance with MA-R where its spring is positive semidefinite, else MA-R+; or static | the spring | Q4 (4.4, 4.6) |
| The strings' longitudinal modes; plates' in-plane modes in the nonlinear core | below resonance, through an internal (strain) coupling | static | none needed: the coupling is internal | Q3, Q4 (4.5, 4.6) |
| Cavity modes kept to 0.45 fs | below resonance by low board modes; at resonance in coupled body-cavity modes | resonance with MA-R+ | the spring | Q4; the air ADR applies it (4.6) |
| Synthetic elements: residual and MA springs, ADR-0002's high-band elements while they remain | — | bilinear design | exact by construction | ADR-0002 Q6; Q1 |
| Heavily damped physical elements | broadband | bilinear design | exact | Q6 (4.7) |
| Hammers (rigid bodies) | — | none: $\Omega = \Sigma = 0$ is exact | — | — |
| Case modes; the M2 lumped board | — | plain until their table names a role | — | case contact ports with Q5; the M2 board with Q6 |
| Bores (M9: fitted pole-residue pairs) | at resonance (reed) and quasi-statically | open | — | M9's ADR, with this rule |

A mode carries one anchor. ADR-0004 Q10's factors apply to resonance-role modes; a static-role
mode keeps plain weights. A mode given both would be $1/\cos^2x$ too compliant statically and
$(\tan x/x)^2$ too conductive at resonance (`engine/migration.txt` 4).

### 4.2 The strings' transverse modes (Q5)

- **Resonance, at every port that drives them at resonance.** The dampers' ports carry it
  (decided 2026-12-06); the bridge coupling carries it once ADR-0004 Q9 is built.
- **Their static part at the bridge is already exact.** A Craig-Bampton string's constraint mode
  carries the static boundary response ($K_{bb} = T/L$, ADR-0001 3.1) and the fixed-interface
  modes are driven by the boundary's acceleration, so Q9's $x_n/\sin x_n$ on $M_{qb,n}$ leaves the
  string's static stiffness at the bridge exact (`theory/derivation.txt` 5.6). Craig-Bampton is
  the passive form of the static correction for a boundary.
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
  anchor changes. So Q5 asks to approve the direction now and to build it only after a check under
  the nonlinear contact (contact force and duration, T7, and the partials' levels against a
  converged reference with the same anchor), in the strings ADR or the hammer ADR.

### 4.3 Board tables: the resonance anchor and the MA-R+ spring (Q2)

ADR-0004 Q10 (approved) gives each board mode its continuous conductance, power and velocity at
resonance. Its price is in the tails far below resonance: each compensated mode is $(x/\sin x)^2$
too compliant there (1.46 at 16 kHz, 2.05 at the cap, at 48 kHz). ADR-0004 left their effect on low
partials' pitch unmeasured (its risk 7). Measured here on the bare stand-in's 88 landing points
(modes to 600 kHz, the omitted ones in the residual; weak coupling; no explicit bridge), the pitch
error of each partial against the continuous board, cents, 48 kHz (`theory/out/p4_bending_tails.txt`
A; `theory/derivation.txt` 7.3):

| Partial | plain | static | resonance (Q10) | MA-R+ (Q2) | hyb+ (Q8) |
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
  48 kHz (0.101 at 44.1 kHz, 0.021 at 96 kHz), with the board's loss as exact as Q10 alone gives
  it. MA-R itself, not passive here, would leave 0.015, 0.012 and 0.002 cent; the projection costs
  the difference.
- **The static anchor** keeps the pitch within 0.135 cent but takes the treble's loss to the board
  down to 0.77 at C8's third partial and to 0.69-0.72 at the strings' top kept partials (15.0-15.8
  kHz on C3-C7), where ADR-0004 Q6's gate asks ±5%. It also undoes Q10.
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
  C6-C8 (and 0.02-0.04 cent of their low partials' pitch) for the board's exact loss and
  conductance at every mode's resonance, which the treble's decay, ADR-0004 Q6's gate and the
  mics' level depend on. The hybrid (hyb+) is closer in pitch and mid-band mobility on this board,
  but loses up to 7% of the board's loss at the strings' top partials at 48 kHz (9% at 44.1 kHz),
  more than ADR-0004 Q6's gate allows, and amends ADR-0004 Q10 (Q8).
- **Untested on the explicit bridge's coupled table.** There the ports are the strings' landing
  points on the bridge, and the omitted modes' share of their static compliance is not known; the
  test needs the generator's complete static solve (ADR-0004 3.3). The plan-time check reports
  whether the projection binds, and how much, per table and rate (6.5). If it binds more than on
  the bare board (a static residual above the bare board's 0.078%), the numbers come back to you
  with the hybrid beside them (Q8).
- **Today's segments.** On the 32 segment ports Q10's static excess is 0.02-2.75% of a port's
  static compliance and $C_\text{res}$ 0.01-8.9%; the MA-R spring is indefinite there too (16 of
  32), so MA-R+ applies (`engine/out/static_correction.txt`). The segments leave the board's path
  when ADR-0004 Q1's ports land.

### 4.4 The board's in-plane modes and ADR-0004 Q8

**In ADR-0004's design, Q2 is what Q8 needs (derived).** Q8 puts the membrane's degrees of freedom
into Q1's generator. The generator solves the bridge, the plate's bending and its membrane
together, offline and in continuous time, and writes coupled modes with their weights at the
strings' landing points. So the in-plane modes' quasi-static hold on the bridge's foot is in the
coupled modes' frequencies and shapes, computed without the trapezoidal rule. The engine sees only
coupled modes at the landing points. ADR-0004 Q10 anchors every one of them at resonance ("on every
table: ... the bridge's coupled table"), and Q2's spring makes their static compliance at the
landing points exact wherever the projection does not bind. No mode of the coupled table needs the
static anchor, and Q10 stays as approved. (Giving the coupled table's membrane-dominated modes the
static role instead is section 10's alternative I.)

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
- MA-R is the most accurate at every frequency, and its spring is positive semidefinite on every
  glue-line port set tried (3.6): passive as it is. The static anchor is the per-mode fallback,
  under 1% in $\chi$ below 2 kHz.
- The line elements' driving-point mobility, worst relative complex error over C4-C8 and both
  directions, % (`theory/out/p6_summary.txt` 1):

  | 15 mm elements, 48 kHz | 63-250 Hz | 315-1000 Hz | 1.25-4 kHz | 5-8 kHz | 10-12.5 kHz | 16 kHz |
  | --- | --- | --- | --- | --- | --- | --- |
  | plain | 27 | 104 | 44 | 35 | 56 | 107 |
  | resonance | 19 | 74 | 35 | 32 | 37 | 80 |
  | static | 0.014 | 0.17 | 2.3 | 7.8 | 29 | 83 |
  | MA-R | 0.015 | 0.082 | 0.58 | 3.3 | 12 | 36 |
  | MA-R, 96 kHz | 0.0076 | 0.044 | 0.10 | 0.30 | 0.72 | 1.5 |

  On closely spaced ports the same holds: C5's element inside the 132-port set is within 0.008,
  0.038, 0.49 and 2.4% per band group to 8 kHz with MA-R at 48 kHz (`theory/out/p3b_psd.txt`).
- **A plain high-rate reference is no reference here.** The plain discretization's error barely
  falls with the rate: 17.7, 17.7 and 17.5% at 63-250 Hz at 44.1, 48 and 96 kHz on the 4 mm
  elements, while it agrees with a plain 192 kHz bank to 1.1-1.4%. The modes near the cap are 20
  times too stiff at every rate (`theory/derivation.txt` 9.4; `theory/out/p6_summary.txt` 1).

**For Q8's generator (ADR-0004's work, not a question here).** Its static solve needs the membrane's
complete flexibility along the glue line, as ADR-0004 3.3 already requires of the plate: on the
stand-in's line foot, membrane modes above twice the 48 kHz cap (43.2 kHz) still hold 10% (15 mm
elements) to 24% (4 mm) of the glue line's static compliance; with a 28 mm foot, 1-4%
(`theory/out/p3_inplane.txt` C, the 96 kHz rows). The foot's model sets the residual's size; the
anchors were compared on the line foot only (`theory/derivation.txt` 9.2).

### 4.5 The strings' longitudinal modes (Q3)

**Cancellation amplifies the static error.** In the strings study's model each longitudinal
coordinate is forced by the transverse motion's strain and cancels all but $T_0/EA$ of it
statically (1/137 to 1/476 over the key table). An anchor whose static compliance ratio is $c$
leaves the residual strain $[1 - (1 - T_0/EA)c]/(T_0/EA) \approx 1 + (EA/T_0)(1 - c)$ of the exact:
the mode's stiffness error is multiplied by about $EA/T_0$ (`theory/derivation.txt` 4.1). Static
residual strain against the exact, 48 kHz (`theory/out/p2_longitudinal.txt` A):

| Key, component, frequency | $EA/T_0$ | plain | static | resonance |
| --- | --- | --- | --- | --- |
| A0, k=1, 398 Hz | 210 | ×1.09 | ×1.00 | ×0.95 |
| C2, k=1, 988 Hz | 228 | ×1.63 | ×1.00 | ×0.68 |
| C3, k=1, 2.47 kHz | 358 | ×7.22 | ×1.00 | ×−2.14 |
| C4, k=1, 4.07 kHz | 242 | ×12.3 | ×1.00 | ×−4.79 |
| each key's top kept component, 12.2-15.9 kHz (A0-C6) | 210-358 | ×96-201 | ×1.00 | ×−58 to ×−136 |

A negative value means the residual strain has the wrong sign: the resonance anchor over-relaxes
the source. At 96 kHz plain is still ×3.85 at C4's k=1.

**The bridge's along-string force.** Statically the components cancel at a fixed end, so the force
$N(L)$ is the inertia term. A plain mode adds a spurious static force that dominates below 1 kHz;
the static anchor removes it (`theory/derivation.txt` 4.2). Time domain, one-way (a struck linear
string's motion as the source), 0.2 s, complex error of $N(L)$ against the same anchor at 192 kHz,
dB, 20-1000 Hz / 1-4 kHz, at 48 kHz (`theory/out/p2_longitudinal.txt` C):

| Key | plain | static | resonance |
| --- | --- | --- | --- |
| A0 | −10.1 / −16.2 | −55.0 / −43.2 | −15.8 / −19.9 |
| C2 | −2.7 / −3.5 | −47.3 / −37.7 | −8.1 / −7.0 |
| C4 | +3.1 / −15.1 | −42.3 / −44.5 | −1.4 / −20.8 |

- The static anchor: −36 to −54 dB at 44.1 kHz and −52 to −69 dB at 96 kHz in the same bands
  (the same file). The strings study's nonlinear runs agree: plain 9.8-18.2 dB rms off below
  4 kHz, mass-corrected 0.4-1.9 dB (`artifacts/physics-roadmap/strings/convergence_dc.txt`).
- **What remains is the inertia term, the passive limit (3.7).** With the static anchor $N_k$ is
  $(x/\tan x)^2$ of its value to leading order: 4.7% low at C4's k=1 at 48 kHz, 40-63% at each
  key's top component (`theory/out/p2_longitudinal.txt` B). Above 4 kHz it shows: the static
  anchor's $N(L)$ error is −19 to −27 dB at 4-8 kHz and −13 dB at 8-16 kHz, where the resonance
  anchor does better (−24 to −33 and −17 to −18 dB) (C). The non-passive form driven by the physical
  inertia would leave 0.002-0.63% per band at C4's k=1 and 0.04-13% at A0's top component (B),
  shown for scale only.
- **References must use the same anchors.** A static-anchored 192 kHz reference is within −61 to
  −79 dB of the converged one (32 fs); a plain 192 kHz reference is as far as −20 dB from it (C4,
  below 1 kHz) and −26 dB (C2, both bands) (C, the reference rows).
- **Rate.** The cap min(16 kHz, 0.45 fs) binds at all three rates, so the same modes are kept at
  each (A).

**Craig-Bampton collides with the static anchor (for the nonlinear-core ADR).** If the
longitudinal modes hang on a Craig-Bampton along-string boundary (the nonlinear-core ADR's bridge
axis), the static anchor lightens the fixed-interface modes and the mass matrix's Schur complement
$S = M_{bb} - \sum M_{qb}^2/m'$ can go negative. `CBString::prepare()` would refuse 49, 17 and 0 of
88 keys at 44.1, 48 and 96 kHz with the strings' cap, and 66, 68 and 83 with every longitudinal
mode to 0.45 fs (`engine/out/schur.txt`). The choices, for that ADR: a rigid along-string end (the
roadmap's prototype; no collision); anchoring only the lowest K modes (the largest such K runs from
0 to 35-40 with the strings' cap and 31-67 with 0.45 fs); per-port anchors (static on the strain
coupling, plain on the boundary; section 10's alternative G); or a boundary mass correction, which
moves an inertia error to the boundary (`engine/migration.txt` 4).

### 4.6 Other banks driven below resonance (Q4)

- **Through ports: MA-R where its spring is positive semidefinite, else MA-R+.** This covers a
  membrane carried as its own bank at the glue line (4.4) and any bank driven quasi-statically
  through ports. The positive semidefiniteness check runs at plan time for every table, port set
  and rate.
- **Through an internal coupling: the static anchor.** The strings' longitudinal modes (4.5), and
  by the same reasoning the plates' in-plane modes in the nonlinear core (cymbals and gongs, M8),
  which a quadratic strain drives below resonance. Not prototyped here; the nonlinear-core ADR's
  tests confirm it.
- **Cavity modes.** Below 1.5 kHz every anchor is within 1.5% at 44.1 kHz and above
  ($x \le 0.107$: static factor at most 1.0077, $\cos^2x$ at least 0.989, $(x/\sin x)^2$ at most
  1.0038), so the choice barely matters there; a closed cavity's uniform-pressure mode is a pure
  compliance, a synthetic element, exact. Cavity modes kept to 0.45 fs, if the air ADR's two-way
  band goes there, are in the board's situation: resonance anchor and MA-R+ at their ports
  (`theory/derivation.txt` 7.5). Not prototyped; the air ADR applies the rule.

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
- The static anchor restores the level below the corner and moves the error into the mass band
  (0.80 at 10 kHz). In the engine's scratch implementation: the M2 board's mobility 0.987-1.000 of
  the physical from 10 Hz to 3 kHz (pole matching 1.0085-1.0218), the damper-like element's
  0.981-1.000 (pole matching 10.2-10.4 times), with masses 2.2% and 10.4 times the physical
  (`engine/out/test_mode_anchor.txt` [physical]).
- So Q6 proposes the bilinear design for heavily damped physical elements (the preparations'
  damping and patches at M6, the hand's damping at M7). The M2 lumped board is a placeholder
  (ADR-0001 9 question 7) that the M2 tests pin (`tests/cpp/test_string_key.cpp:900-953`); a new
  design would change those figures and every M2 render and buy no accuracy about a real board, so
  it keeps today's design unless you want the rule there too.

---

## 5. In the engine

### 5.1 Where the discretization lives

At fbf823b (`engine/code_map.txt` 2):

| Place | What it does | What an anchor changes there |
| --- | --- | --- |
| `core/src/mode_design.cpp:15-30`, `from_eps_sums` | the pole-matched map: $c_v$, $c_q$, $\delta$, $y_0$, mass, stiffness, damping | the static anchor's mass is set from the same $s$ and $p$ |
| `mode_design.hpp` / `.cpp`, `design_resonant_mode`, `design_physical_mode`, `design_bilinear_mode` | the designs | an anchored design beside each pole-matched one |
| `mode_kernels.hpp:78` `free_modes`, `:141` `apply_modes` | the per-sample kernels: they read $q$, $v$, $\delta$, $c_q$, $y_0$ and the weights | nothing: no kernel reads anything new |
| `modal_bank.hpp:554-567` `energy()`; `cb_string.hpp:175-197` `prepare()` | the only readers of mass and stiffness | nothing: they read the stored values, so the energy and the Schur check follow any anchor |
| `string_modes.hpp:120` (the beta weights), `:155-171` `warp_compensate_port`; `dampers.hpp:76-77` | the strings' coupling weights; the resonance anchor's code, used by the dampers | ADR-0004 Q9 at `:120` |
| `bridge.hpp:355-356` (mics), `:367` (designs), `:373-374` (port weights); `board_standin.hpp:214-232` | the board bank's build | ADR-0004 Q10 at `:355-356` and `:373-374`; a per-mode role read at `:367` |
| `bridge.hpp:388` | the high-band elements, bilinear | nothing (ADR-0004 Q6 removes them) |
| `case_bank.cpp:179`, `string_key.hpp:153, :198`, `bridge_key.hpp:458` | case modes, the M2 board, the hammers | nothing until their tables name a role |

### 5.2 What each anchor is in the engine: plan-time values

- **Resonance:** weights scaled at plan time, $\times1/\cos x_n = \sqrt{1 + (T\Omega_n/2)^2}$ on port
  and mic-velocity weights, $\times x_n/\sin x_n$ on weights read through an acceleration.
- **Static:** the mass becomes $m' = k/\Omega^2 = kT^2(4 - 2s + p)/(4p)$, with
  $k = m(\omega_d^2 + \sigma^2)$ and the pole design's own $s$ and $p$. Then $y_0 = c_q/k$, so the
  static compliance $y_0/c_q$ is exactly $1/k$, and the energy is $\tfrac12(m'v^2 + kq^2)$
  (`engine/code_map.txt` 1). In the scratch implementation the static stiffness is exact to
  5.0·10⁻¹⁶ relative, the pole design's equals $(\tan x/x)^2k$ to 4.1·10⁻¹⁵, and a held effort
  settles at the physical static deflection to 3.1·10⁻¹⁶ (pole-matched: 0.995 of it)
  (`engine/out/test_mode_anchor.txt` [design], [bank]).
- **The spring (Q2):** ADR-0004 Q5's spring takes the value of 3.6 at plan time (5.4).
- **Synthetic:** `design_bilinear_mode`, which exists (ADR-0002 5.4).
- **No new function.** Every factor comes from numbers the pole design already computes: $\sin x$
  is the design's own `sh` (`mode_design.cpp:42`), $1/\cos x$ comes from $p$ and $4 - 2s + p$, $m'$
  from $s$ and $p$. No new transcendental per mode at plan time or at control rate, so DESIGN.md
  L465's vectorized sin, cos and exp suffice for Tier B (`engine/code_map.txt` 1).
- **The table stores the role** (one byte per mode, rate-free like everything in a `.pmt` table,
  DESIGN.md L523), never the factor, which is computed per rate at plan time and at each Tier B
  change of the mode's frequency (`engine/migration.txt` 1).

### 5.3 The static anchor in the mass form, not the weight form

The two forms are one system (3.2). The mass form is recommended (`engine/code_map.txt` 2;
`engine/out/cost.txt`):

- it is O(N) at plan time; the weight form is an O(N·H) pass over every port row and mic row at
  every build and every morph step: 0.021 ms at 32 rows and 0.320 ms at 468 rows for 3433 modes,
  0.041 and 0.629 ms for 6866;
- the table's weights and the state $q$ keep the table's normalization, which M8's nonlinear
  couplings read; the mic weights need no factor. In the weight form $q$ leaves the table's
  normalization and every reader of $q$ must be rescaled.

### 5.4 The spring's static correction and its projection (Q2)

- **What the table holds.** The ports' complete static compliance $C_\text{exact}$, rate-free:
  ADR-0004 3.3's static solve with the complete plate (for the stand-in a closed-form sum over all
  its modes; at M10 the FEM's own static solve). At plan time, per rate, the spring is
  $C_\text{exact}$ minus the kept discrete modes' static compliance (3.6's first form), then
  projected. With plain or resonance-anchored modes this is ADR-0004 Q5's residual plus the kept
  modes' correction in one subtraction.
- **The projection.** One symmetric eigendecomposition of the $H\times H$ spring; negative
  eigenvalues set to zero; the smallest eigenvalue, the number projected and the static residual
  (the worst direction's error against $C_\text{exact}$'s largest eigenvalue, and the diagonal's
  ratio range) reported in the plan's log and checked by the tests (6.5). The spring then enters
  the step exactly as ADR-0004 Q5's does: its instantaneous part $(2/T)C$ joins $Y_H$ at plan time,
  one or two $H\times H$ products per sample (ADR-0004 6.9). Nothing changes at run time.
- **Where it runs.** The core has no eigensolver. Two ways, both without a dependency:
  - in-house at plan time (recommended): a symmetric tridiagonalization and implicit QL in double,
    deterministic on a platform. Tables stay rate-free, and a rate change is already a plan
    recompile (Tier C);
  - offline with the table, one spring per rate stored beside it. That breaks the rate-free table
    (DESIGN.md L523).
- **Plan time.** The Gram sum and the eigendecomposition at 468 rows with 3433-9265 modes took
  29-39 ms with numpy's BLAS on the loaded machine (`theory/out/p7_plan_time.txt`). The engine's
  scalar code builds $Y_H$, the same kind of Gram sum, in 537 ms at 468 rows (ADR-0004 6.8); the
  spring's sum is one more with other per-mode scalars, so expect about as much with the same code,
  plus the eigendecomposition (an estimate). Both can share one pass over the weights.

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
| The MA-R+ spring at 468 rows (Gram sum and eigendecomposition) | 29-39 ms with numpy's BLAS; the engine's own code not measured (5.4) | `theory/out/p7_plan_time.txt` |
| The resonance anchor | nothing at run time; 0.061-0.137 ms per build at 44.1-96 kHz | ADR-0004 6.8 |

Timings ran on the shared machine (load 20-31 for `engine/out/cost.txt`); the run-time equality
holds by construction, and the plan-time figures wait for ADR-0003 P1's quiet machine.

---

## 6. Tests

The roles are tested by mobility, not only by their poles (ADR-0001 2.3; PROGRESS open question 9),
because the audit cannot see a wrong anchor (3.5). Thresholds come from `theory/derivation.txt`
8 and 9.5.

### 6.1 Per mode (closed form, double)

- Static anchor: $m'\Omega^2 = k$ to 10⁻¹² relative; $c_q$, $\delta$ and $c_v$ bitwise equal to the
  pole design's. Measured: 5.0·10⁻¹⁶ and bit-identical (`engine/out/test_mode_anchor.txt`).
- Resonance anchor: the conductance at resonance equal to the continuous mode's within 10⁻⁶ at
  light damping (measured 1.1·10⁻⁹ at $\sigma$ = 0.5 /s; `theory/out/p1_single_mode.txt` A) and
  within 0.1% at the board's loss factor 0.02 (measured 5.8·10⁻⁴, 1.4·10⁻⁴ and 7.2·10⁻⁵ at 44.1, 48
  and 96 kHz; `engine/out/test_mode_anchor.txt` [resonance]).
- Synthetic: resistance, stiffness and mass realized to 10⁻¹².

### 6.2 Per bank (closed form, against the continuous model)

`pm::discrete_mobility` over the anchored modes plus the spring, against the continuous mobility of
the same modal model with its complete static compliance:

- the static compliance at every port pair exact: to 10⁻¹² for the static anchor and MA; for
  MA-R+ to the projection's reported residual;
- per third-octave band, the worst relative complex error within its role's bound. For the static
  anchor the bound is analytic: $1 - (\sin u/u)^2$ at the band's top for the modes above the band
  (3.4), plus the spring's drive warp $\tan u/u - 1$ times its share. Elsewhere the threshold is
  the measured value rounded up to one significant figure: the glue line's
  (`theory/derivation.txt` 9.5, `theory/out/p6_summary.txt` 1), the landing points'
  (`theory/out/p4_bending_tails.json` C) and the longitudinal components'
  (`theory/out/p2_longitudinal.txt` B). Above about 8 kHz at 48 kHz the drive's own warp and the
  modes near the cap dominate every form, so there the test asserts the form's own discrete
  prediction, not the continuous one.

### 6.3 Time stepping against the closed form

The engine's response at a port to a periodic random effort equals the closed-form discrete
mobility to 10⁻⁹ (measured 3.0·10⁻¹², `theory/out/p0_verify.txt` 2). This catches implementation
errors the closed form cannot.

### 6.4 High-rate references (only where no closed form exists)

The reference uses the same anchors (a plain 192 kHz reference is itself as far as −20 to −26 dB
from the converged one, 4.5), and the comparison is a complex error, not an rms of dB differences
(6.7). For the longitudinal modes: $N(L)$ within −30 dB complex error of a static-anchored 192 kHz
reference below 4 kHz at 44.1 and 48 kHz (measured −36 to −55 dB; `theory/out/p2_longitudinal.txt`
C). This replaces the roadmap's 7.3 criterion, 2 dB rms, which C2 misses at 2.34 dB beside a
−37.7 dB complex error.
The 192 kHz references themselves carry up to 1.3-2.6% error at 16 kHz on the glue line even with
the static anchor (`theory/out/p3_inplane.txt` B), so tests of the top band use closed forms or a
higher rate.

### 6.5 Energy and passivity

- T3's 10⁻⁹ balance with every anchor and spring (measured about 10⁻¹⁵, 3.5).
- Every spring's smallest eigenvalue at least zero at plan time, by the projection; the plan reports
  how many eigenvalues it projected and the static residual.
- $H \ge 0$ throughout every test run.
- Craig-Bampton components keep $S > 10^{-6}M_{bb}$ with their anchors (`prepare()`).

### 6.6 The DESIGN.md row (Q7)

A new row, numbered at acceptance after ADR-0003's T21 and ADR-0004's tests:

> | T2x | Mode anchors | per table and rate: static-anchored modes' poles bit-identical to pole matching and their static compliance within 1e-12 of the physical one; resonance-anchored modes' conductance at resonance within 1e-6 of the continuous mode's at light damping and 0.1% at loss factor 0.02; synthetic elements' resistance, stiffness and mass within 1e-12; each bank's static compliance exact at every port pair (to the projection's reported residual where it binds), its mobility per third-octave band within its role's bound against the continuous model, and its time-stepped response equal to its closed-form discrete mobility to 1e-9; every port spring positive semidefinite at plan time; Craig-Bampton components S > 1e-6 M_bb; T3 holds (ADR-0005) |

### 6.7 Metrics

An rms of dB differences is dominated by notches and spectral valleys: C2's along-string force reads
2.34 dB rms at a −37.7 dB complex error (`theory/out/p2_longitudinal.txt` C;
`theory/derivation.txt` 9.3). The tests use complex errors and transfer functions.

---

## 7. Migration

### 7.1 Order

1. **The machinery, bit-identical (M3, with this ADR's approval).** The static anchor in the mass
   form and a per-mode role (default: plain), the spring's static correction with its positive
   semidefiniteness check and projection (default: off), the plan-time eigensolver, the `pmcore`
   bindings, and the tests of section 6. The engine study built the first two in a scratch
   export: +101/−3 lines in 4 core files and one test file of 7 cases
   (`engine/out/anchor_core.patch`, `engine/out/anchor_tests.patch`), with no kernel,
   `StringLayout`, `Cluster` or `CBString` change. With them the 347 existing double tests pass
   unchanged, 354 of 354 with the 7 new ones, and so do they in float; an empty or all-plain role
   list gives the board bank bit for bit (`engine/builds/v0-double.ctest.log`,
   `va-double.ctest.log`, `va-float.ctest.log`; `engine/out/test_mode_anchor.txt` [board]). The
   spring's correction, its projection and the eigensolver are not written yet; the theory study
   prototyped them in Python (`theory/py/anchors.py`, `p4_bending_tails.py`). The static anchor's
   part is small, lets the tests cover every role from the start, and keeps the membrane's
   separate-bank route open for Q8.
2. **ADR-0004 Q10** (approved), its own commit: the board's port and mic weights on
   resonance-role modes, the default role of a board table's modes.
3. **ADR-0004 Q9** (approved), its own commit: the strings' beta weights.
4. **Q2**, its own commit: the static correction on in the board's spring, on the stand-in, with
   the partials' pitch before and after (risk 7's numbers in the engine).
5. **ADR-0004 Q8's coupled table** with the membrane: generated with the complete membrane
   flexibility (4.4), Q10 and Q2 on it, the projection's report per rate.
6. **Later**, each through its own ADR and tests: the cavity modes (M7, the air ADR), the strings'
   longitudinal modes and the plates' in-plane modes (M8, the nonlinear-core ADR: Q3, Q4), the
   hammer's port (the strings or hammer ADR: Q5), heavily damped elements as they come (M6-M7:
   Q6), bores (M9), the FEM tables (M10).

In code the role defaults to plain, so each activation is its own commit with its own before and
after numbers. In the tables, once activated, the approved anchor is the default (accuracy first),
and the plain form stays only as a test reference, as ADR-0004 Q6 keeps the old high band until the
modal path passes (`engine/migration.txt` 1).

### 7.2 Existing tests that change

| Step | Existing tests that fail | Why | Source |
| --- | --- | --- | --- |
| 1, the machinery | none of 347 | bit-identical | `engine/builds/va-double.ctest.log` |
| 2, ADR-0004 Q10 | 4: `test_bridge` "with zero rocking weights the vertical output is bit-identical to a vertical-only bridge"; `test_wire` "radiate() is the far field of the step's mean acceleration and velocity", "the stand-in through the bridge: its ports move as the cap does by Kirchhoff kinematics", "the synthetic board follows the same frame" | references built from the plain weights; a compensated port's flow differs from the cap's physical velocity by 0.01-2.8% | `engine/builds/v-q10.ctest.log`, `engine/out/variants.txt`, `engine/migration.txt` 5 |
| 3, ADR-0004 Q9 | 4: `test_cluster` "Craig-Bampton boundary constants are passive and match the residual mass" and "Craig-Bampton coupling G matches the analytic constraint-mode series"; `test_string_key` "a key whose fundamental is not below 0.45 fs is rejected before anything is built" (8 kHz); `test_contact` "T3 on hammer specs at the edge of the envelope" (11.025 kHz) | the first two pin the plain coupling constants; the last two meet 5.5's refusals at 8 and 11.025 kHz | `engine/builds/v-q9.ctest.log` |
| Stress test, every mode static (not a proposal) | 24, in four groups: Craig-Bampton refusals; the Craig-Bampton constants and causality; the dampers' exact-eigenvalue test; pinned levels (the M2 board, the case bank, one host-update drift check at 1.1·10⁻¹³ against its 10⁻¹³) | shows that the role assignment keeps the migration small | `engine/builds/v-static_all.ctest.log`, `engine/out/variants.txt` |

The Python tests were not run on the variants (each needs its own `pmcore` build). Q9 and Q10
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
- **Golden digests** exist from ADR-0003's A8 on. An activation after A8 re-baselines them once, in
  its own commit, never together with a Level-1 change, so the gate's comparisons stay clean; T20
  likewise once it exists (`engine/migration.txt` 2-3).

### 7.4 The double audio path

Every anchor is computed in double at plan time already (`ModeCoeffs`), and the double audio path
stores it without a float rounding. Nothing needs extended precision: $m'$ is at least 0.050 $m$ (at
the cap) and $y_0$ at most 19.95 times the pole design's, far from subnormals. $\delta$ and $c_q$
are the pole design's bits, so T1's accuracy holds. The float build, a non-default option, rounds
the anchored coefficients once, as it rounds today's (`engine/migration.txt` 3).

### 7.5 Control-rate changes

The gains depend on $x_n$. A Tier B change of a mode's frequency (M4's retunes, a wood morph)
recomputes its anchor, about one design per mode (14.6 ns); a static-role mode's $m'$ moves with it,
and the change of stored energy is booked as parametric work (ADR-0002 3.6's rule). Q9's beta
weights move with tension; the host updates already stage $S$, $Z$ and $G$ changes with tension. A
board morph must recompute the spring and its projection (a plan-fixed tick, spread over ticks or
on a worker, as ADR-0004 6.8 requires of the morph's bank rebuild) or interpolate the neighbouring
tables' springs; a convex combination of positive semidefinite springs stays positive semidefinite,
but its static compliance is exact only at the tables (derived; `engine/migration.txt` 1 for the
per-mode part).

---

## 8. Text

The lines at fbf823b. Each changes only if the questions named are approved; a declined question
drops its clause.

### 8.1 DESIGN.md L71 (Q1, Q2, Q6)

Current:

> | Mode discretization | Bilinear transform with per-mode pole matching, so every port stays passive. Synthetic, non-modal elements (the soundboard's high-band elements) use the bilinear design without pole matching: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6) |

Proposed:

> | Mode discretization | Bilinear transform with per-mode pole matching, so every port stays passive and every mode's frequency and decay are exact. Each mode is anchored at plan time where its role drives it (ADR-0005): modes driven at resonance keep their modal mass, with port and mic weights compensated for the frequency warping; a bank's port spring also carries its kept modes' static correction, projected to stay passive, so the ports' static compliance is exact; modes driven far below resonance through an internal coupling take a corrected mass, with the same poles and the exact static stiffness. Synthetic, non-modal elements (the port springs; ADR-0002's high-band elements while they remain) and heavily damped physical elements use the bilinear design without pole matching: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6; ADR-0005) |

The current parenthesis, "(the soundboard's high-band elements)", goes stale when ADR-0004 Q6
removes them; the proposed one survives that.

### 8.2 DESIGN.md L128 (Q1-Q4, Q6)

Current:

> - Trapezoidal (bilinear) rule per mode, with pole matching: choose the continuous parameters so the discrete poles land exactly on exp((-sigma\_n +/- i omega\_dn) T). Frequency and decay are exact. Synthetic, non-modal elements (the soundboard's high-band elements) are the one exception: they use the bilinear design without pole matching, so their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6).

Proposed:

> - Trapezoidal (bilinear) rule per mode, with pole matching: choose the continuous parameters so the discrete poles land exactly on exp((-sigma\_n +/- i omega\_dn) T). Frequency and decay are exact. Away from its poles a pole-matched mode is warped (x\_n = omega\_n T / 2): with its modal mass and plain weights its static stiffness is (tan x\_n / x\_n)^2 times the physical one and its conductance at resonance cos^2 x\_n times (x 2.74 and 0.25 for a 16 kHz mode at 48 kHz). The poles depend on neither the mass nor the weights, so each mode's level is set at plan time, at no run-time cost, by the exactness anchor of its role (ADR-0005):
>   - resonance (modes driven at their resonances: the strings' transverse modes, the board's modes): the modal mass; each port weight divided by cos x\_n, each weight read through an acceleration (a string's coupling to its bridge, a mic's acceleration term) multiplied by x\_n / sin x\_n, each mic velocity weight divided by cos x\_n. Conductance, power and velocity at resonance are exact (the dampers' ports, decided 2026-12-06; the string-board junction, ADR-0004 Q9 and Q10);
>   - static (modes driven far below resonance through an internal coupling: the strings' longitudinal modes, the plates' in-plane modes of the nonlinear core): the mass m'\_n = m\_n omega\_n^2 / Omega\_n^2 (Omega\_n the mapped frequency, omega\_n^2 = omega\_dn^2 + sigma\_n^2). The poles stay exact, bit for bit, and the static stiffness is the physical one; the energy uses m'\_n and the physical stiffness;
>   - synthetic (non-modal elements, and heavily damped physical elements): the bilinear design without pole matching, so their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6; ADR-0005).
>
>   A bank whose ports carry a spring (ADR-0004's residual compliance: the board's tables; cavity modes kept to 0.45 fs) puts into it the omitted modes' compliance plus the kept modes' static correction, the physical static compliance minus the discrete one, projected onto its positive semidefinite part at plan time so that it stays passive: the ports' static compliance is exact wherever the projection does not bind. A bank driven below resonance through ports carries its static part the same way. A Craig-Bampton component's static part at its boundary is exact through its constraint mode. A mode table names each mode's role; a table that names none keeps the modal mass and plain weights. Tables are tested by mobility at their anchors, not only by their poles.

### 8.3 DESIGN.md L123 and the test table (Q1, Q3, Q7)

- L123, current: "m\_n is the modal mass for the chosen shape normalization; the offline tools write
  it into every mode table." Proposed addition: "A static-anchored mode runs with
  m'\_n = m\_n omega\_n^2 / Omega\_n^2, computed at plan time; the table keeps m\_n (ADR-0005)."
- The test table: 6.6's row.

### 8.4 ADR-0001 (Q1, Q3, Q6)

- **Header (L3-7)**, add: "and amended by ADR-0005: 2.2, 2.3, and sentences of 3.2, 3.3 and
  question 10".
- **2.2, after L161-163** ("... the poles themselves are exact."), append:

  > **Amended by ADR-0005.** The mass and the weights do not enter the poles: $c_q = p/T$,
  > $\delta = s - p$ and $c_v$ depend on $s$ and $p$ only; the mass enters only
  > $y_0 = T(4 - 2s + p)/(4m)$ and the energy's coefficients, and the weights only the port
  > quantities (2.4). So a mode's level is chosen after its poles, by its role's exactness anchor:
  > plain (the modal mass and plain weights, this section's design), resonance (the modal mass;
  > port weights divided by $\cos x$, weights read through an acceleration multiplied by
  > $x/\sin x$; $x = \omega T/2$) or static (the mass $m' = m\omega^2/\Omega^2$). Each makes the mode
  > exact at one frequency only: far above resonance (plain), at its pole (resonance) or at DC
  > (static). One mode cannot carry two: with $m'$ its conductance at resonance is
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
  > coupling. Heavily damped physical elements take the bilinear design instead (ADR-0002 5.4's,
  > for synthetic elements): mass, damping and stiffness exact, the fast pole frequency-warped;
  > for the 2 g element above, 1.000 of the physical mobility up to 10 kHz at 48 kHz, its fast pole
  > at $z = -0.82$. The M2 lumped board, a placeholder pinned by the M2 tests, keeps this section's
  > design. Every table is tested by mobility at its anchors.

- **3.2, L287**, current: "$H_s$ uses $k_n = m_n\Omega_n^2$ (mapped), consistent with the bank."
  Add: "(a static-anchored mode: $m'_n$ and the physical $k_n$; ADR-0005)".
- **3.3, L337-340**, after "... $K_{bb} \ge 0$ and $Z_s > 0$.", add: "An anchor that lightens a mode
  (static) or raises its coupling weight (resonance: ADR-0004 Q9's $x_n/\sin x_n$) lowers $S$;
  prepare() judges the stored values, so it judges every anchor (ADR-0005)."
- **Question 10, L1333-1335**, current: "**Mapped energy.** Audits use $m\Omega^2$ (section 2.3)."
  Add: "(a static-anchored mode: $m'$ and the physical $k$; ADR-0005)".

### 8.5 Elsewhere

- **ADR-0002 5.4, L833**, current: "Board, string and case modes keep pole matching." Proposed:
  "Board, string and case modes keep pole matching, with ADR-0005's anchors: the board's and the
  strings' transverse modes the resonance anchor (the dampers; ADR-0004 Q9 and Q10), the board's
  port spring the kept modes' static correction; case modes plain until their table names a role."
- **ADR-0004 3.3 and Q5**: "the omitted modes' static residual compliance" becomes "the omitted
  modes' static residual compliance plus the kept modes' static correction, projected to stay
  passive (ADR-0005 Q2)"; ADR-0004 risk 7 gains "measured in ADR-0005 4.3".
- **PROGRESS.md open question 9**: answered by Q1, Q6 and Q7.
- **Code comments** that state the rule (with the machinery, step 1): `mode_design.hpp:27-29`
  ("modal mass m", "mapped stiffness m Omega^2 (energy uses this)") and `:52-60`
  (`design_bilinear_mode`: "Board, string and case modes keep pole matching");
  `modal_bank.hpp:540, :552` ("Mapped stiffness", "Stored energy sum m/2 (v^2 + Omega^2 q^2)")
  (`engine/text_changes.txt` F).
- **Unchanged, checked:** DESIGN.md L124 (physical state), L129 (positive-real ports: they hold for
  any $m' > 0$ and any weights), L130-137 ($y_0$, $Y_0$, the energy), L213 and L221-224 (the
  resonance anchor's decided and approved uses), L465 (Tier B functions), L560-561 (T1, T2), L651
  (the risk "a wrong y0 or constraint mode silently breaks energy balance": the audit cannot see a
  wrong anchor either; section 6 is the guard), L718 (CLAUDE.md's rule) (`engine/text_changes.txt`
  F).

---

## 9. Risks

1. **MA-R+ is untested on the explicit bridge's coupled table**, with or without the membrane. The
   bare board's landing points stand in. It needs the generator's complete static solve at the
   landing points, and the membrane needs its own reduction or a larger machine first (ADR-0004
   Q8). Mitigation: the plan-time report (6.5), the tests by mobility (section 6), the hybrid as the
   fallback (Q8).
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
5. **The longitudinal modes' inertia error.** With the static anchor the bridge's along-string force
   keeps $(x/\tan x)^2$ in its inertia term, 4.7% at C4's k=1 and 40-63% at the top components;
   with exact poles that is the passive limit (3.7). The nonlinear-core ADR must bound its audible
   effect (phantoms, precursor) or find a passive constraint-mode form, and settle the
   Craig-Bampton collision (4.5).
6. **The top of the band.** Above about 8 kHz at 48 kHz every form keeps large errors on the glue
   line: in the 16 kHz band 36-61% with MA-R and 83-91% with the static anchor; at 96 kHz 1.5-4.8%
   and 8.2-10% (`theory/out/p6_summary.txt` 1). The causes are the drive's own warp and the modes
   near the cap; only higher rates reduce them.
7. **Every table, port set and rate needs the plan-time check.** The MA-R spring failed on the bare
   landing points and may fail elsewhere; MA-R+ handles that case, at 2's cost.
8. **An eigensolver in the core** (5.4): in-house code to write, test and keep deterministic.
9. **Control-rate changes** (7.5): a morph's spring recomputed per step, or interpolated and then
   exact only at the tables; a retuned static-role mode's parametric work. Not studied.
10. **Static-role modes near the cap carry up to 19.95 times the pole design's $y_0$.** In the
    stress test one rank-one host-update drift check moved from below 10⁻¹³ to 1.1·10⁻¹³. Measure the
    host system's conditioning on the first real static-role bank (`engine/migration.txt` 4).
11. **The audit cannot see a wrong or doubled anchor** (3.5). Only the tests by mobility guard it;
    they run on every table at every rate.
12. **The trapezoidal spring's pole at $z = -1$.** Nyquist content in the solved efforts can drive it
    resonantly; this belongs to ADR-0004 6.9's implementation, unchanged by its value
    (`theory/derivation.txt` 1.3).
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
| A | Plain pole matching everywhere (today) | Not a model but the discretization's error: static stiffness up to 20 times too large and conductance at resonance down to 0.024 at the cap; the longitudinal modes' residual tension ×1.09-201, the glue line's composite fraction +9.4% at 1 kHz, the landing points' pitch up to +0.50 cent | 2.2, 4.3-4.5 |
| B | The static anchor everywhere | Resonance-driven modes keep $(\sin x/x)^2$ of their conductance (0.684 at 16 kHz at 48 kHz); the strings' Craig-Bampton mass matrix indefinite on 10, 1 and 0 of 88 keys at 44.1, 48 and 96 kHz and 74 at 22.05 kHz; 24 existing tests fail; it would undo ADR-0004 Q9 and Q10 | 4.2, 5.5, 7.2 |
| C | The resonance anchor everywhere, with ADR-0004 Q5's spring holding only the omitted modes | On the board, ADR-0004 as approved: risk 7's 0.36 cent at 48 kHz (0.42 at 44.1 kHz) stays. Modes driven below resonance carry their full $(x/\sin x)^2$ static error (up to 2.05): the longitudinal residual's sign flipped (×−2.1 to ×−136), the glue line's elements 19-74% off below 1 kHz | 4.3-4.5 |
| D | MA: plain modes with the static correction | Passive and statically exact, but keeps $\cos^2x$ at resonance, which ADR-0004 Q10 exists to remove; on the glue line less accurate than the static anchor alone (+0.43% against +0.23% in $\chi$ at 1 kHz, +6.6% against +3.7% at 4 kHz) | 3.6, 4.4 |
| E | MA-R unprojected everywhere; equivalently, the static correction riding on ADR-0004 Q5's spring under Q10 | Not passive where the spring is indefinite (26-27 of 88 eigenvalues negative on the bare landing points; 16 of 32 on the segments), and T3 cannot detect it | 3.5, 3.6 |
| F | The hybrid (hyb+): the resonance anchor below the strings' cap, the static anchor above, the spring projected | Pitch within 0.032-0.037 cent, but partials just below 16 kHz lose up to 7% of their board loss at 48 kHz (9% at 44.1 kHz) and it amends ADR-0004 Q10 for 26% of the board's modes; kept as the fallback | 4.3, Q8 |
| G | Different anchors per (mode, port) | Passive ($Y_0$ stays a Gram matrix), but a transfer between two ports with different anchors is exact at neither DC nor resonance (derived, 4.2); a candidate only for the longitudinal modes' Craig-Bampton boundary, for the nonlinear-core ADR | 4.2, 4.5 |
| H | The static anchor in the weight form | The same system; an O(N·H) pass at every build and morph step (0.32 ms at 468 rows), and the state leaves the table's normalization (M8's nonlinear terms and the mics need rescaling) | 5.3 |
| I | The static role for the coupled table's membrane-dominated modes (Q8 read as needing the static anchor in the table) | Carves an exception from ADR-0004 Q10's "every table"; those modes keep $(\sin x/x)^2$ at resonance; the rule that assigns roles to mixed coupled modes is open; it leaves the bending modes' static overshoot (risk 7) as it is. Q2 makes the static part exact at the ports with Q10 kept | 4.3, 4.4; `engine/migration.txt` 4 |
| J | Mode acceleration driven by the physical inertia | Accurate to $O(u^2)$ in the inertia term, but its mass matrix is indefinite: not passive | 3.7, 4.5 |
| K | The bilinear design for every physical mode (exact $m$, $c$, $k$) | Warps every pole (C4's first longitudinal mode −40 cents at 48 kHz); the exact poles are ADR-0001 2.2's point and T1's | 3.7 |
| L | Pole matching for heavily damped physical elements (today, ADR-0001 2.3) | 10.4 times too mobile for the felt-like element at 48 kHz | 4.7 |
| M | The static anchor for heavily damped physical elements | Exact below the corner, but 0.80 at 10 kHz and 0.16 at 0.45 fs for the felt-like element, where the bilinear design gives 0.999 and 0.86 | 4.7 |
| N | The roadmap's test: 2 dB rms against a 192 kHz reference | An rms of dB differences is dominated by notches: C2 misses it at 2.34 dB with a −37.7 dB complex error | 6.4, 6.7 |

---

## 11. Questions for you

Each needs a yes, a no or another choice; each proposal is the recommendation. Everything not
listed here is settled by approving this ADR. Not asked again, because you have decided them: the
resonance anchor at the dampers' ports (2026-12-06) and at the string-board junction (ADR-0004 Q9
and Q10, 2026-12-07); this ADR's timing, in M3 before the membrane (ADR-0004 Q8).

1. **The rule (changes the protected mode discretization).**
   - Proposal: one exactness anchor per mode role, as 4.1's table assigns them; the static part at
     the ports carried by a Craig-Bampton constraint mode or a port spring; a mode table names each
     mode's role; DESIGN.md L71, L123 and L128, ADR-0001 2.2-2.3 and ADR-0002 5.4 amended as
     section 8 words them; the machinery lands in M3, bit-identical, as 7.1 orders it.
   - Decision: approve (recommended), or say what to change.
   - Why it matters: pole matching's single rule is exact only far above each mode's resonance;
     below it a mode is up to 20 times too stiff and at resonance up to 41 times too little
     conductive (2.2). One gain per mode cannot fix both (3.2), so the gain must follow how the mode
     is driven. Every anchor keeps the poles bit for bit, passivity and T3's balance (3.2, 3.5).
   - Its cost: nothing at run time (5.6).

2. **Board tables: the MA-R+ spring (changes the protected discretization at the board's ports).**
   - Proposal: on every board table (the stand-in's, ADR-0004's coupled table with the membrane,
     M10's FEM tables), ADR-0004 Q5's spring also carries the kept modes' static correction,
     projected onto its positive semidefinite part at plan time; ADR-0004 Q10 as approved; the
     projection by an in-house plan-time eigensolver (5.4), with its report per table and rate; if
     on the coupled table it binds more than on the bare board (a static residual above 0.078%), the
     numbers come back to you with the hybrid beside them.
   - Decision: approve (recommended); or the projection offline per rate (5.4); or say what to
     change.
   - Why it matters: it is what ADR-0004 Q8 needs before the membrane enters the coupled table
     (4.4), and it removes most of ADR-0004 risk 7, measured here on the bare stand-in: C8's
     fundamental from −0.236 to −0.050 cent, low partials within 0.006 cent, every partial within
     0.072 cent at 48 kHz, the board's loss exact. It is passive by construction, and exact
     wherever the projection does not bind. Where it binds it costs some mid-band mobility at the
     treble's closely spaced points (4.3, risk 2).
   - Its cost: nothing at run time (the spring's form and products are Q5's); at plan time one
     Gram sum and one $H\times H$ eigendecomposition (29-39 ms at 468 rows with numpy's BLAS).

3. **The strings' longitudinal modes: the static anchor (changes the protected discretization, from
   M8).**
   - Proposal: the static anchor (mass correction) on every longitudinal string mode when the
     nonlinear-core ADR builds them; that ADR settles its Craig-Bampton boundary (4.5) and bounds
     the inertia error.
   - Decision: approve (recommended), or say what to change.
   - Why it matters: the modes cancel all but $T_0/EA$ of their source, so a stiffness error is
     amplified 137-476 times: plain modes leave the residual tension ×1.09 to ×201, the resonance
     anchor flips its sign; the static anchor makes it exact and holds the bridge's along-string
     force within −38 to −55 dB complex error of a 192 kHz reference below 4 kHz at 48 kHz (4.5).
   - Its cost: nothing at run time; +2.2 ns per mode at plan time.

4. **Other banks driven below resonance (changes the protected discretization, as each is built).**
   - Proposal: through ports, MA-R where its spring is positive semidefinite (checked at plan time
     for every table, port set and rate), else MA-R+; through an internal coupling, the static
     anchor; cavity modes kept to 0.45 fs, the resonance anchor with MA-R+ (4.6).
   - Decision: approve (recommended), or say what to change.
   - Why it matters: on the glue line's in-plane ports MA-R holds the composite fraction within
     0.52% below 2 kHz at 48 kHz, where plain modes are 16% off and the resonance anchor alone
     7% (4.4); its spring was positive semidefinite on every glue-line port set tried.
   - Its cost: nothing at run time.

5. **The hammer's contact port: the resonance anchor, as a direction (changes the protected
   discretization when built).**
   - Proposal: approve the direction now; build it only after a check under the nonlinear contact
     (contact force and duration, T7, the partials' levels against a converged reference with the
     same anchor), in the strings ADR or the hammer ADR; the case's contact ports with it.
   - Decision: approve the direction (recommended), or keep the hammer's port plain until that ADR.
   - Why it matters: plain, each partial receives $\cos^2x$ of the energy the hammer's force should
     give it: −1.25 dB at 8 kHz and −6 dB at 16 kHz at 48 kHz, more at 44.1 kHz. With the dampers and
     the bridge coupling compensated, the partials then ring, decay and load the bridge as the
     continuous string does, from a start that is too weak in the treble (4.2).
   - Its cost: nothing at run time.

6. **Heavily damped physical elements: the bilinear design (changes the protected discretization
   for those elements).**
   - Proposal: the bilinear design for heavily damped physical elements (the preparations' and the
     hand's damping, from M6); the M2 lumped board keeps ADR-0001 2.3's design.
   - Decision: approve (recommended); or apply it to the M2 board too, which changes
     `test_string_key`'s pinned figures and every M2 render; or the static anchor for these
     elements.
   - Why it matters: pole matching makes a felt-like element 10.4 times too mobile at 48 kHz; the
     bilinear design is 1.000 up to 10 kHz, the static anchor 1.000 below the corner but 0.80 at
     10 kHz (4.7).
   - Its cost: nothing at run time; the design exists (`design_bilinear_mode`).

7. **Tests by mobility (does not change the discretization).**
   - Proposal: section 6's tests and DESIGN.md row, with the high-rate references anchored the same
     way and compared by complex error; the roadmap's 2 dB rms criterion is replaced by $N(L)$
     within −30 dB complex error below 4 kHz.
   - Decision: approve (recommended), or say what to change (a threshold, a band).
   - Why it matters: the energy audit cannot see a wrong or doubled anchor (3.5); an rms of dB
     misreads notches (6.7); a plain high-rate reference is not converged (4.4, 4.5).
   - Its cost: test time only.

8. **The hybrid (would amend ADR-0004 Q10).**
   - Proposal: not now; it stays the fallback if the projection binds noticeably on the coupled
     table (Q2).
   - Decision: agree (recommended), or take the hybrid now.
   - Why it matters: on the bare stand-in it is closer in pitch (0.037 against 0.072 cent at
     48 kHz) and in mid-band mobility, but partials just below 16 kHz lose up to 7% of their board
     loss (9% at 44.1 kHz), beyond ADR-0004 Q6's ±5% gate, and the board's modes above 16 kHz
     (26% of them at 48 kHz) lose Q10's compensation, at resonance and at the mics (4.3).
   - Its cost: nothing at run time.

**Unresolved, needing no decision from you** (each closed at the step named):

- MA-R+ on the explicit bridge's coupled table, with and without the membrane: its projection's
  report and its tests by mobility, when the generator's complete static solve exists (7.1 step 5).
- A weighted projection, or a passive completion that moves only the uncoverable modes, measured
  against the plain projection where it binds (risk 2).
- The mics' radiation far below resonance under the resonance anchor (risk 3).
- The hammer's port under the nonlinear contact (Q5's check).
- The longitudinal modes' inertia error and their Craig-Bampton boundary (the nonlinear-core ADR).
- The plan-time eigensolver's own tests and timing in the engine (5.4), on ADR-0003 P1's quiet
  machine with the rest of the plan-time figures.
- A morph's spring: recomputed at plan-fixed ticks or interpolated (7.5); with the output-path and
  air ADRs' morph design.
- The host system's conditioning with static-role modes near the cap (risk 10), on the first such
  bank.
- Roles still unassigned: case modes (with Q5), bores (M9), the FEM tables' mixed physics (M10:
  coupled modes keep the resonance anchor and the spring, as on the stand-in).
- The cavity modes (the air ADR applies 4.6) and the plates' in-plane modes (the nonlinear-core
  ADR) are not prototyped here.
- The number 0005 is the roadmap's provisional one (its 7.1); the DESIGN.md row takes its number at
  acceptance (6.6).

---

## Appendix: evidence by section

Paths relative to `artifacts/adr0005/` unless they start with `artifacts/`.

| Section | Files |
| --- | --- |
| 1, 2.2 | `theory/out/p1_single_mode.txt` A; `engine/out/factors.txt`; `theory/derivation.txt` 2 |
| 2.3 | `theory/INDEX.txt`; `engine/INDEX.txt`; `theory/out/p0_verify.txt` |
| 3.1 | `theory/derivation.txt` 1-2; `theory/out/p0_verify.txt` 2-3; `theory/out/p1_single_mode.txt` D, H |
| 3.2 | `theory/derivation.txt` 3.1-3.2; `theory/out/p0_verify.txt` 5; `engine/out/test_mode_anchor.txt` [design], [forms]; `engine/code_map.txt` 1 |
| 3.3 | `theory/derivation.txt` 3.2; `theory/out/p1_single_mode.txt` A, B |
| 3.4 | `theory/derivation.txt` 3.3; `theory/out/p1_single_mode.txt` C-E |
| 3.5 | `theory/derivation.txt` 6; `theory/out/p0_verify.txt` 4; `theory/out/p5_energy.txt` 1-3; `engine/out/test_mode_anchor.txt` [energy] |
| 3.6 | `theory/derivation.txt` 5.1-5.5; `theory/out/p1_single_mode.txt` F; `theory/out/p3_inplane.txt` C; `theory/out/p3b_psd.txt`; `theory/out/p4_bending_tails.txt` B; `engine/out/static_correction.txt` |
| 3.7 | `theory/derivation.txt` 5.3, 5.6 |
| 4.1 | `theory/derivation.txt` 7; `engine/migration.txt` 4 |
| 4.2 | `theory/derivation.txt` 5.6, 7.1; `theory/out/p1_single_mode.txt` A; `engine/out/schur.txt` |
| 4.3 | `theory/out/p4_bending_tails.txt` A-C and `.json`; `theory/derivation.txt` 7.3; `engine/out/static_correction.txt` |
| 4.4 | `theory/out/p3_inplane.txt` A-D; `theory/out/p3b_psd.txt`; `theory/out/p6_summary.txt` 1; `theory/derivation.txt` 7.4, 9.2, 9.4 |
| 4.5 | `theory/out/p2_longitudinal.txt` A-C; `theory/out/p6_summary.txt` 2; `theory/derivation.txt` 4; `artifacts/physics-roadmap/strings/convergence_dc.txt`; `engine/out/schur.txt`; `engine/migration.txt` 4 |
| 4.6 | `theory/derivation.txt` 7.5 |
| 4.7 | `theory/out/p1_single_mode.txt` G; `theory/derivation.txt` 7.7; `engine/out/test_mode_anchor.txt` [physical] |
| 5.1-5.3 | `engine/code_map.txt`; `engine/out/anchor_core.patch`; `engine/out/test_mode_anchor.txt`; `engine/out/cost.txt` |
| 5.4 | `theory/derivation.txt` 5.7; `theory/out/p7_plan_time.txt`; ADR-0004 3.3, 6.8, 6.9 |
| 5.5 | `engine/out/schur.txt`; `engine/builds/v-q9.ctest.log` |
| 5.6 | `engine/out/cost.txt`; `theory/out/p7_plan_time.txt`; ADR-0004 6.8 |
| 6 | `theory/derivation.txt` 8, 9.3, 9.5; `theory/out/p0_verify.txt`; `theory/out/p2_longitudinal.txt` B, C; `theory/out/p3_inplane.txt` B; `theory/out/p6_summary.txt`; `engine/out/test_mode_anchor.txt`; `engine/migration.txt` 2 |
| 7 | `engine/migration.txt`; `engine/out/variants.txt`; `engine/builds/*.ctest.log`; `engine/out/anchor_core.patch`, `anchor_tests.patch` |
| 8 | `engine/text_changes.txt` |
| 9 | the sections each risk names; `engine/migration.txt` 4; `theory/derivation.txt` 1.3, 9.2 |
| 10 | the sections each row names |
