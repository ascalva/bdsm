# Progress

Milestone entries: status, tests with their numbers, benchmarks, open questions, renders to
listen to. Newest first. Machine for all numbers: Apple M2 Pro, macOS 27, Apple clang 21,
48 kHz unless noted.

`main` holds M0-M2 and the fixes from four adversarial review rounds: PR #1, squash-merged
on 2026-12-01 as f66ec78, whose GitHub Actions run on `main` passed. M3 is in progress on
`milestone/m3`. Both are on the private GitHub repository `ascalva/pm-engine`.

---

## M3 Piano v0 — in progress

Branch `milestone/m3`, from `main` at f66ec78. DESIGN.md scope: 88 keys with unisons,
dampers and pedals, an explicit bridge on the analytic orthotropic board stand-in with the
strings coupled at their landing points, case noise, MIDI, the PM Piano plugin (VST3, AU,
Standalone, generic editor), the parallel cluster step, the SIMD layer (scalar and NEON), and
worker pools for the plugin and the renderer. Done when T9, T18 and the piano part of T19
pass, T21 passes, and the plugin is tested in Live (ADR-0003 9.4, Q2; ADR-0004, approved on
2026-12-07, whose section 12 amended DESIGN.md's M3 row the same day, Q1).

**Decisions from the M0-M2 review (2026-12-01).** ADR-0001 is accepted, and its section 10
records the answers.

| Question | Decision |
| --- | --- |
| ADR-0001 | Accepted as written, which settles questions 3-7, 9, 15 and 16 as implemented |
| 2, string sleep | ADR-0001 section 8's proposal. Each string and each host owns its sleep state; the group rule is the default policy, and independent sleep stays available so the two can be tested separately |
| 10, piano cost | The contiguous-mode layout with segmented reductions, benchmarked before the keyboard is built on it |
| 11 and ADR 9.5, horizontal polarization | A separate horizontal bridge degree of freedom per segment (a 32-row segment system), for accuracy |
| ADR 9.6, the board above the modal range | A passive resistance per segment at the plate impedance (about 400 kg/s), kept as a parameter for later tuning |
| 12, the top octave at 48 kHz | The most accurate option: keys whose contact is under-resolved run internally at a higher rate. It changes the port contract, so ADR-0002 designs it for approval first |
| 18, benchmark gate | The baseline comes from the M2 Pro and `scripts/ci_local.sh` enforces it; GitHub Actions only reports |
| 20, licenses | AGPL-3.0-or-later everywhere (`LICENSE`); JUCE under its AGPLv3 option |
| Plugin framework | JUCE 9.0.6 instead of DESIGN.md's JUCE 8 (released 2026-11-19, same dual license; JUCE 8 now gets security releases only). ADR-0002 8.1 amends DESIGN.md |

**Status: ADR-0005, the core ADR, accepted on 2026-12-07, and DESIGN.md amended with its
text** (its section 8: L71, L123, L128, L223 and L523, and the new T22; ADR-0001 to ADR-0004
took its notes; see its entry below), "approve as recommended": all seven questions as
recommended. **ADR-0004 approved on 2026-12-07, and DESIGN.md amended with its text** (its
section 12: L221-L223, L515, L537 and the M3 row; L224 already had it; see the entry below),
all ten questions as recommended; the glue line it puts in M3 no longer waits for the core
ADR: it follows ADR-0005 7.1, step 5 (the coupled table with the membrane, ADR-0004 Q10 and
ADR-0005 Q2 on it), once ADR-0004 Q5's residual spring and Q1's landing-point ports exist
(step 4). **ADR-0003 accepted on 2026-12-07, and DESIGN.md
amended with its text** (its 9.4, every row but the budget table's, whose text is still to be
written; the five precision rows and CLAUDE.md's "Audio path" text settled with your OK of
2026-12-07, the Cortex-M7's precision chosen when it is measured and L523 "float64 arrays"; see
its entry). ADR-0002
was accepted on 2026-12-05 (its section 11 has the answers; question 4
makes T9's damped half "at least 20 dB below the held-C3 run", amending DESIGN.md L568). Built and merged: the contiguous-mode layout, the control
layer, the engine facade and PM Piano, the floating-point rules, the board stand-in (I5),
the safety limiter (I8), the two-axis bridge with its high-band elements (A1), the
Python piano scenes (I4), the case bank with the action impactors (I7) and the high-band
FDN tail (I6), the control-rate host update service (A2), the dampers (A3; physical dampers
everywhere, decided 2026-12-06, made faster and cleaned up in fc9d172) and the wiring of the
stand-in and the FDN into the bridge (1b1c45e). Decided 2026-12-06: the board's full modal set up
to the top of the audio band replaces the high-band elements and the FDN (ADR-0002 question 6),
and multi-core and SIMD work comes forward from M11 (ADR-0003). ADR-0003's questions 1-11 were
answered on 2026-12-07, every Level 1 (rounding-order) change gated on measured accuracy, and
its question 12 the same day ("and i accept q12"), which accepted it. Decided 2026-12-07: the
whole audio path in double (open question 23; ADR-0003 carries its DESIGN.md text; the switch,
`m3/double`, merged as 80610cb, and its benchmark baseline in double waits for a quiet machine,
before P1). The board's own ADR-0004 was approved the same day ("approve adr-0004"), which
accepted it. A4 and A5 now follow ADR-0003's order of work (its 9.1: A4
after P3, A5 after A4 and P2); A6 (top-octave sub-stepping, `m3/substep`) is in its last
follow-up. Decided 2026-12-07: Windows is dropped (open question 24). GitHub CI was
green on every job at 0306050. From bd14aaf to ab035f8 only its two Windows jobs failed (open
question 24); three macOS jobs in those runs never started ("not acquired by Runner", GitHub's
macOS capacity). CI has had no Windows job since open question 24.

Answers that differ from ADR-0002's proposals: question 11 keeps one joint Newton over all
active contacts (ADR-0001 5.4 unchanged), for accuracy; question 8's 1 dB tolerance is a
parameter, so a tighter one later is a data change.

### ADR-0005 (accepted 2026-12-07): modes driven away from their poles

[docs/adr/0005-modes-away-from-poles.md](adr/0005-modes-away-from-poles.md): what a pole-matched
mode gets wrong away from its poles, and the rule that fixes it at no run-time cost. With the
modal mass and plain weights a mode's static stiffness is $(\tan x/x)^2$ times the physical one
and its conductance at resonance $\cos^2x$ times (×2.74 and 0.25 for a 16 kHz mode at 48 kHz).
Every mode keeps pole matching, so its poles stay exact, and takes the exactness anchor of its
role, a plan-time gain that leaves its poles bit for bit: resonance (port and mic-velocity
weights times `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$) at the ports that drive
modes at their resonances, or static (a corrected mass) for modes driven far below resonance
through an internal coupling. A bank's port spring also carries its kept modes' static
correction, projected to stay passive (MA-R+); synthetic elements and, from M6 on, overdamped
physical elements take the bilinear design; every table is tested by mobility. You approved it on
2026-12-07, "approve as recommended": all seven questions as recommended, which accepted it. Its
evidence is in `artifacts/adr0005/` (gitignored). Branch `adr/0005`, from `milestone/m3` at
fbf823b, with `milestone/m3` merged in at ac776bb (2ce746d); merged into `milestone/m3` as
dae1fd9 (on the merged tree: ctest 350/350, pytest 536 passed and 2 skipped).

- **What it decided:** the rule (Q1), with `warp_compensate_port`'s factor as the resonance
  anchor's, which ADR-0004 4.2 and Q10 write as its lossless limit, $1/\cos x_n$; the MA-R+
  spring on every board table, ADR-0004 Q5's spring carrying the kept modes' static correction,
  projected by an in-house plan-time eigensolver (Q2), with the hybrid as its fallback, which
  comes back to you with its numbers if the projection binds more on the coupled table than on
  the bare board; the static anchor for the strings' longitudinal modes from M8 (Q3), the
  nonlinear-core ADR weighing and measuring first the accurate route for the treble, sub-stepping
  them; for other banks driven below resonance, MA-R where its spring is positive semidefinite,
  else MA-R+, and the static anchor through an internal coupling (Q4); the resonance anchor at
  the hammer's contact port as a direction, the port plain until a check under the nonlinear
  contact (Q5); the bilinear design for overdamped physical elements built from M6 on, the M2
  lumped board keeping ADR-0001 2.3's design (Q6); tests by mobility and DESIGN.md's T22 (Q7).
- **What lands when** (its 7.1): in M3, first the machinery, bit-identical (the static anchor in
  the mass form, a per-mode role that defaults to plain, the `pmcore` bindings and the tests that
  need no spring), then, with or after ADR-0004 Q5's spring, the spring's static correction with
  its check and projection (off by default) and the eigensolver; ADR-0004 Q10, with the code's
  factor, and Q9, each in its own commit; Q2 on the stand-in's landing-point ports once ADR-0004
  Q5's spring and Q1's ports exist; then ADR-0004 Q8's coupled table with the membrane, Q10 and
  Q2 on it, which the glue line's work now follows. Later, each through its own ADR and tests:
  overdamped physical elements (M6-M7), cavity modes (M7, the air ADR), the longitudinal string
  modes and the plates' in-plane modes (M8, the nonlinear-core ADR), the hammer's port (the
  strings or hammer ADR), bores (M9) and the FEM tables (M10). Each activation is its own commit
  with `pm_bench` numbers before and after, and re-baselines T20 and, from ADR-0003's A8 on, the
  golden digests, alone in that commit (its 7.3). The code comments that state the rule change
  with the machinery.
- **DESIGN.md amended** in the acceptance commit with the ADR's section 8: L71 (the settled
  decision), L123 (a static-anchored mode's mass $m'_n$, computed at plan time), L128 (the
  discretization's first bullet, now seven lines: the warp in numbers, the two anchors and the
  ports each serves, the bilinear design's class, the spring, the default roles; every later line
  moved down by 6), L223 (the residual compliance plus the kept modes' static correction), L523
  (each mode's role stored in the `.pmt` table, one byte per mode; the arrays stay float64) and
  T22 (Mode anchors) after T21, at L587 now (751 lines).
- **Other ADRs amended** by notes, as its section 8 words them: ADR-0001 (the header, 2.2, 2.3
  twice, 3.2, 3.3, question 10 and section 10), ADR-0002 (1.2, 5.4), ADR-0003 7.3 (the golden
  digests and T20 also re-baselined by an approved change of the discretization, alone in its own
  commit) and ADR-0004 (3.3, 4.2, risk 7, Q5's, Q8's and Q10's answers and "Waiting for you"; its
  questions keep their text as asked). In this file ADR-0004's entry and open question 9 took its
  notes.
- **Reviews:** five rounds on 2026-12-07, 55 issues (8 major), every one fixed, then a final
  check's three wording fixes (its section 12; 9a63097).
- **The acceptance checked:** a check of the acceptance commit (968f1a1) raised six issues (all
  minor), all fixed (ADR-0005 12.7). The acceptance had put T22 into Q6's body, which as asked
  says "the T2x row", though the ADR says each question keeps its text as asked; it reads as you
  approved it again, and its answer names the row T22. ADR-0005 5.3 now calls the mass form
  approved with Q1; ADR-0001's header drops a comma ADR-0005 8.4's clause does not have; ADR-0004
  risk 7's note continues the risk's last paragraph, so the risk list renders as before; this
  file's ADR-0004 entry says that DESIGN.md L71 and L128 are amended; and two lines of the physics
  roadmap's revision 14 have the glue line follow ADR-0005 7.1, step 5. DESIGN.md is unchanged. A
  second check (of 12372f4) raised one more (minor), fixed (ADR-0005 12.8): in the roadmap's
  section 6, one sentence now says that the core ADR, not its static anchor, is needed before
  ADR-0004 Q8's in-plane modes, and another that ADR-0005 4.3 measured the tails' effect on low
  partials' pitch, where it said "unmeasured".
- Tests: `ctest --preset dev` 350/350, `uv run pytest` 536 passed and 2 skipped. Docs only, so no
  benchmark.

### ADR-0004 (accepted 2026-12-07): the full modal board

[docs/adr/0004-full-modal-board.md](adr/0004-full-modal-board.md): how the board's full modal
set up to 0.45 fs replaces the high-band elements and the FDN (your decision of 2026-12-06 on
ADR-0002 question 6). On the stand-in in M3: an explicit bridge with each string on its own
port pair at its landing point (468 host rows), Mindlin modes, every mode to 0.45 fs at every
rate with the omitted modes' residual compliance, near-field mic weights, the warping
compensation of the board's port and mic weights and of the strings' coupling weights, L0
first and the Level-1 forms one at a time through the accuracy gate, the old high band kept as
a test reference until the modal path passes its tests, the working set reported per scene,
and the glue line computed with the board's membrane. You approved it on 2026-12-07, "approve
adr-0004": all ten questions as recommended. Its evidence is in
`artifacts/m3-parallel/full-board/` (gitignored). Branch `adr/0004`, with `milestone/m3`
merged in at ab035f8; merged into `milestone/m3` as 4951334.

- **The precision decision** (open question 23) is recorded as decided: the ADR's costs,
  measured in float, scale by the precision report's and ADR-0003 section 3's factors until P1
  re-measures them in double; for double results the accuracy gate's reference is the
  double-double build, or compensated sums for a change that only re-associates sums (ADR-0003
  2.1).
- **DESIGN.md amended** in the acceptance commit with the ADR's section 12, on top of
  ADR-0003's text: L221 and L222 (each string on its own port pair; two host rows per string,
  updates split by rows), L223 (coupled to the strings at their landing points, Mindlin modes,
  the residual compliance, near-field and warp-compensated weights), L515 (the FEM board's
  Mindlin shells with their membrane), L537 (the working set reported, not a limit) and the M3
  row (L591: the explicit bridge, with ADR-0003's scope and T21 kept). L224 already named
  ADR-0004.
- **Waiting for you:** ADR-0005, the core ADR on modes driven away from their poles, drafted on
  `adr/0005`. The glue line's in-plane modes wait for its static anchor, which changes the
  protected mode discretization. **Amended by ADR-0005 Q2:** in ADR-0004's design the in-plane
  modes enter the coupled table, whose static part at the landing points ADR-0005 Q2's spring
  makes exact wherever its plan-time projection does not bind (the plan reports the residual); no
  mode of that table takes the static anchor (ADR-0005 4.4). With ADR-0005 accepted, the glue
  line's work follows ADR-0005 7.1: the coupled table with the membrane, generated with its
  complete flexibility, ADR-0004 Q10 and ADR-0005 Q2 on it (step 5), once ADR-0004 Q5's residual
  spring and ADR-0004 Q1's landing-point ports exist (step 4).
- **Not amended** (no approved text yet): DESIGN.md lines outside the ADR's text that still
  describe 16 segments or today's board, L157, L185, L197, L529 (300 board and case modes) and
  L653, and L71 and L128, which name the soundboard's high-band elements as the synthetic
  elements (ADR-0005 proposes new text for both; both amended since, on 2026-12-07, by
  ADR-0005: its entry above). ADR-0005's text moved the other five down: they are L163, L191,
  L203, L535 and L660 now.
- **The acceptance checked:** a check of the acceptance commit (6d13036) raised two issues
  (both minor), both fixed (ADR-0004 13.14). The acceptance had reworded the bodies of Q1, Q3,
  Q8 and Q10, though the ADR says each question keeps its text as asked; they read as you
  approved them again (7892a90), and the answers carry what the rewording said. Its record of
  the acceptance (13.13) now names risk 3 among the places it changed. DESIGN.md is unchanged:
  the approved text applied to ab035f8's gives the amended file exactly. A second check (of
  5e06274) raised three more (all minor), all fixed (ADR-0004 13.15): Q3's answer now points to
  its own costs, which come before it, where it said "below"; 13.14 now says DESIGN.md has 744
  lines, not 745; and section 12 and 13.13 now say that the physics roadmap's revision 13 also
  records the precision decision.
- Tests: `ctest --preset dev` 349/349, `uv run pytest` 535 passed and 2 skipped. Docs only, so
  no benchmark. On the merged tree (4951334, double since 80610cb): ctest 350/350, pytest 536
  passed and 2 skipped.

### ADR-0003 (accepted 2026-12-07): the parallel engine

[docs/adr/0003-parallel-engine.md](adr/0003-parallel-engine.md): what "exact" means across
thread counts and SIMD paths (Level 0, bit-identical, the default; a Level 1 change only with
your approval and through the accuracy gate), the row-partitioned parallel step and its job
protocol, the worker pools in the plugin and the renderer, the SIMD layer, budgets as a
deadline share plus a CPU total, the M3 order of work (A6 first, then P1-P6 beside A4-A9) and
the physics roadmap's 13 requirements on the executor. Questions 1-11 were answered on
2026-12-07 ("as long as we are not sacrificing accuracy I'm fine"), question 12 the same day
("and i accept q12"), which accepted the ADR, with the accuracy gate's measurement rule of its
2.1. Its evidence is in `artifacts/m3-parallel/` (gitignored). Branch `adr/0003`, with
`milestone/m3` merged in at fbf823b.

- **The precision decision** (open question 23) is recorded in the ADR: the gate's reference
  for double results is the double-double build, or compensated sums for a change that only
  re-associates sums (2.1, 7.3); 2.1's float rows apply only to the
  non-default float configuration and to any target that keeps float (the embedded build's
  precision is a per-target choice, the precision report's 6); its float-measured times scale
  by its section 3's factors until P1 re-measures them in double; the SIMD layer targets
  double first, and P5 writes the string kernels for double from the start. Its 9.4 gained
  rows for DESIGN.md's float lines, written after your answer to question 12 (below).
- **DESIGN.md amended** in the acceptance commit with the rows 9.4 held when you accepted it:
  L224 (the full board's design is in ADR-0004), L525 (determinism), L541 and L542 (the
  per-block wake and park), L544 (the SIMD layer), L545 (flush-to-zero on every thread running
  audio work), L546 (threading), L564 (T5), a new T21, L590 (M3), L598 (M11) and L642 (a
  ThreadSanitizer job) (line numbers as at bd14aaf).
- **Settled with your OK of 2026-12-07** (ADR-0003 9.4 and 13): "doubles could be nice for
  consistency, but I'm also ok with per target until measured, and float64 is a goos
  consistent format everywhere, I'll take your recommendations".
  - the five precision rows, written after your answer to question 12, so not part of the ADR
    you accepted. L77, L543, L633 and L724 restate your decision (L724 copies CLAUDE.md's
    rule) and stay as they went into DESIGN.md with the acceptance, L77 and L633 with one
    clause added. As first applied, those two named no exception for the embedded build, so
    they made the Cortex-M7 build double too, which your decision did not name (the precision
    report left that target's precision a per-target choice and did not measure it, its 6).
    Both now keep it a per-target choice: "the Cortex-M7 build's precision is chosen for that
    target when it is measured, double preferred for consistency". L523 (the `.pmt` tables'
    arrays) reads "float64 arrays": one format and one content hash per table in every build.
    (Line numbers as at bd14aaf: in DESIGN.md as amended, L633 is L634 and L723 is L724.)
  - **CLAUDE.md**'s "Audio path" line takes the text you approved with Q3 (ADR-0003 9.4), and
    so does DESIGN.md L723, the brief's copy of that rule: "no locks, syscalls, logging or
    I/O, except the one per-block worker wake on the audio thread and the workers' one park per
    block, of ADR-0003". Both now allow the per-block wake that DESIGN.md L541 allows.
- **Waiting for you** (ADR-0003 9.4 and 13): the L529-536 row's text. It gives the budgets'
  form (two numbers per scenario, values from step A8) but no text for the table, so it was
  not applied; until A8 the piano part of T19 reports against today's shares (ADR-0002 Q2(c)).
- **The acceptance checked:** a check of the acceptance commit (2cdbcc4) raised six issues
  (1 major, 5 minor), all fixed (ADR-0003 section 14): L523's text taken out of DESIGN.md
  again; the precision rows' wording marked as waiting for your OK; CLAUDE.md's "Audio path"
  line in ADR-0003 1.4 marked as yours to apply; L542's "adds" described exactly; the switch to
  double named as `m3/double`'s work, landing before P1, and no longer described as done; P5's
  added wait for A6 dropped, back to the order you approved (G3, alongside P3-P4).
- **The acceptance checked again:** a second check (of 02493d1) raised one issue (minor),
  fixed (ADR-0003 section 14). The acceptance had limited 2.1's float rows to the non-default
  float configuration, dropping what the ADR you accepted said since the joint review's fourth
  round: that the embedded build's precision is a per-target choice. That wording is back
  (2.1 and its Reference row, 6.2, risk 20, 15.2-15.3 item 8), L77's and L633's reach to the
  Cortex-M7 was put to you (settled above), and section 14's record of the acceptance names
  what the two checks found it did beyond your decision.
- **Next:** the switch to double on `m3/double` (the default build and presets in double, the
  float configuration kept compiling and tested as a non-default option, the benchmark baseline
  re-measured in double), landing before P1; A6's integration and review, then P1 (the
  exactness and measurement harness, in double) and P2 (ADR-0003 9.1). ADR-0004, the full
  modal board, stays in review with its own questions (approved since, on 2026-12-07: its
  entry above).
- Tests: `ctest --preset dev` 349/349, `uv run pytest` 535 passed and 2 skipped. Docs only, so
  no benchmark.

### ADR-0002 (accepted 2026-12-05): the M3 design

[docs/adr/0002-piano-assembly.md](adr/0002-piano-assembly.md): string sleep, the two-axis
bridge, high-band loading, top-octave sub-stepping, the benchmark gate, M3's scope against
DESIGN.md, the tests, and the questions in its section 10 (Q1-Q9 and Q11-Q13; Q10, the
plugin's identity, is settled as placeholders). It was assembled from verified designs and
then checked by two more reviewers (36 issues, all resolved). Its evidence is in
`artifacts/m3-design/` (gitignored). The main open decision is the budget (Q2): with the
strict sleep gate no string sleeps while anything sounds, so typical playing costs at
least all-awake, an estimated 88-99% of a core, against DESIGN.md's 70%.

### The audio path in double: the switch (open question 23) — merged as 80610cb

Branch `m3/double` from fbf823b: d79230c (the benchmarks on `pm::sample_t`), 41713ad (double
the default, `PM_FLOAT` the float configuration), 6ded160 (pmcore's float and double classes,
pmrender's precision), 30b5d43 (the measured ASan time and fallback shares, comments) and this
entry (0c49039); then the verification's findings on 0c49039: a79051e (T4's checks follow the
count, not the type), 8bb3aa1 (the tests that hard-coded float run in double too), 96f5187
(BM_ContactFallback's fallback shares, measured again) and this entry's update. Open question
23 decided the whole audio path in double. This branch touches neither DESIGN.md nor the ADRs:
ADR-0003, accepted and merged as ab035f8 with the OKs of 160c4df, carries DESIGN.md's precision
lines (L77, L523, L543, L634 and L726, which repeats CLAUDE.md's rule). Every core class was
already a template on its sample type, so the default build is now the double instantiation that
the old `double` preset built: no core code changed.

Merged into `milestone/m3` as 80610cb. Its code is c938620's, since `milestone/m3` had changed
only docs since fbf823b. On the merged tree: ctest (dev, double) 350/350; pytest 536 passed and
2 skipped; pmcore reports double.

- **Build** (41713ad). `pm::sample_t` is double unless the CMake option `PM_FLOAT` is ON
  (`core/include/pm/config.hpp`; the option defines `PM_FLOAT=1` on `pm_core`). `PM_DOUBLE` is
  gone. A tree configured before the switch keeps it in its cache, and CMake drops it there with
  a status line, so the main checkout's `build/dev` reconfigures as double; an old command line
  that passes `-DPM_DOUBLE=ON` builds double anyway (CMake warns that the variable is unused).
  Presets: `dev`, `release` and every other preset build double; the `double` preset is now
  `float` (`PM_FLOAT=ON`, benchmarks off as before). `pmcore.sample_type()` reports "double" by
  default. README says so.
- **CI** (41713ad). `.github/workflows/ci.yml`: `double-audits` became `float` (the float
  preset's ctest) and `python-double` became `python-float` (pmcore with `PM_FLOAT` in
  `build/venv-float`, checked to report "float", then `pytest -m "not slow"`); the `python` job
  now checks that the default pmcore reports "double". `scripts/ci_local.sh`: the jobs `float`
  and `python-float` replace `double` and `python-double`, in the default list too, and `python`
  makes the same check. Every other job builds the default, double.
- **Tests that assumed float** (41713ad, a79051e, 8bb3aa1).
  - test_rt's sample-type case accepted either type; it requires double at compile time now
    (float in the float configuration).
  - T4 gave its full count to float, "the float audio path", and a tenth to double. The full
    count (1000; 300 under ASan; 10 000 of each in fuzz-full, as before) now goes to the audio
    path's type and a tenth to the other: double 1000 and float 100 by default, the reverse in
    the float configuration. `PM_FUZZ_FLOAT_SCENES` joins `PM_FUZZ_DOUBLE_SCENES` as an
    override, and the float case is "T4 stability fuzz, float".
  - T4's checks followed the type, not the count (the verification's first two findings). The
    float case's `rejected < n / 5`, written for 1000 scenes, failed `0 < 0` for any
    `PM_FUZZ_SCENES` from 1 to 49 once float had the tenth (4 scenes or fewer); and the coverage
    checks (banks of more than 4 ports, the generic kernels; of more than 16, the wide banks;
    one-port elements) ran only in the float case, so under the asan preset's 300 scenes they
    ran nowhere: float had 30, and double, the audio path, never had them. Since a79051e both
    cases make the same checks (`check_t4`: at most a fifth of the topologies refused,
    `rejected <= n / 5`; the coverage checks from 50 scenes run up), and the ctest entry
    `T4_fuzz_quick` runs T4 with `PM_FUZZ_SCENES=10` (double 10 scenes, float 1), which failed at
    0c49039.
  - T1 ran double at 48 kHz only; it runs double at 44.1, 48 and 96 kHz, like float.
  - Tests that hard-coded float (8bb3aa1; the verification's third finding). 41713ad moved none
    of them off float (d79230c had moved the benchmarks), so they went on checking only the
    float configuration's type. The verification named five, and an audit of every float-only
    instantiation in tests/cpp found the rest. Each runs double now, beside float (T5's case
    noise on `pm::sample_t`, like every other T5 case): T5's case noise; the block-size
    invariance of BridgeKey (tested nowhere in double before), FdnTail (16 lines, and the 32-line
    case's blocks and seeds) and CaseNoise; the 50 ms sleep hold at 44.1, 48 and 96 kHz; the A0
    and C4 rendered-pitch bands of the board's flattening; the StringLayout's segment alignment
    (64 bytes in double), a string whose bank left its layout, and the asleep mask's frozen
    segment; a bank on caller storage, bit for bit with an arena bank; the FDN's input energy to
    the bit (16 and 32 lines), its determinism for a seed, its drive high-pass, its loss filters'
    per-pass attenuation and the 32-line network at three rates; the volume-velocity proxy's
    gain; a damper probe's control case. The random-scene comparison of the run kernels with the
    per-bank path gave float 120 scenes and double 40; like T4 and T1 it gives the audio path's
    type the 120. Float-only on purpose: the checks of float's own rounding, each beside a double
    twin (T1's and T4's float cases, the float key's combined audit, the float case bank's books,
    the float port contract), and type-independent ones (spec validation, mode counts, arena
    sizes and refusals, configure's design and refusals, sleep settings, the layout's capacity
    arithmetic).
  - No golden digests are committed (T20 is not built, and the suites compare runs with each
    other, never with stored digests or renders), so none was re-baselined. No tolerance needed
    a change: the old `double` preset already ran every test on `pm::sample_t` in double, and
    the tests 8bb3aa1 moved pass in double as written. (This entry said the old preset ran the
    whole suite in double; the tests that hard-coded float stayed float there.)
- **pmcore and pmrender** (6ded160). A double pmcore bound no float key, so a string_key
  scene's `"precision": "float"` rendered in double through `StringKey`. Every build now binds
  the float and the double classes, `StringKeyF`/`StringKeyD`, `BridgeKeyF`/`BridgeKeyD` and
  `CaseNoiseF`/`CaseNoiseD`; `StringKey`, `BridgeKey` and `CaseNoise` are second names of the
  audio path's (the D classes by default). pmrender maps "float" to `StringKeyF` and "double" to
  `StringKeyD`; a scene without a precision renders in pmcore's type, as before. The piano
  scene's precision defaults to "double" (it said "float"; `piano_scene.py` and both schema
  copies). The Python tests that ran "the audio path and double" (`KEYS`, the bridge-key loops,
  the strike-limit case) run float and double now, so the default pytest still covers float.
  New checks: the F, D and plain classes in either build, a scene's precision picking its key
  (float and double renders differ; the default equals the build's own type bit for bit), the
  piano's default.
- **Plugins**: no change. The engine facade's buffers are float, the hosts' format, so JUCE's
  float buffers pass through `processBlock` to `Engine::process` as they are. StubPiano computes
  in double (it always did) and rounds each output sample once, where it writes it; the limiter
  works on those samples in place, its curve in double. Nothing is converted, allocated or
  locked on the way; engine.hpp now says so, and an instrument on the core's banks (A5's piano)
  writes its `sample_t` mics into the same buffers the same way.
- **Benchmarks** (d79230c). The float-hard-coded benchmarks run on `pm::sample_t`: the study's
  `bench_sample_t.diff`, and what it did not cover or predates (bench_dampers' scene, changed in
  4f43a83; bench_host_updates; BM_FdnConfigure; BM_SimdDot). The `<double>` twins of BoardBank,
  CaseBank, CaseImpact, ModalBank and FdnTail went, since with double the default they timed
  `<pm::sample_t>` twice (124 benchmarks, from 131). Float stays explicit only at the host
  boundary: BM_EngineStub and BM_SafetyLimiter (the facade's float buffers) and the keys' and the
  case bank's float output buffers. check_counters.py follows the names. BM_ContactFallback
  takes the fallback on 1903 of each 2000-step episode in double (0.9515; Apple clang 21 and
  g++-16 on arm64, and x86_64 without FMA), and in float on 1899 (0.9495) on arm64 and 1491
  (0.7455) on x86_64 without FMA: all above the check's 0.5 (96f5187). This entry and 41713ad's
  message said 1.0 in float, and check_counters.py's note 1.0 and 0.996 without FMA: figures
  already stale at d79230c, the float default. compare.py no longer compares two files whose
  contexts name different sample types (pm_bench's `pm_sample_type`): the names say
  `pm::sample_t`, not the type.

**Benchmarks: float default against double default** (release preset; before d79230c, after
41713ad, the same 124 benchmarks; 8 interleaved rounds of the key ones at 1-minute load
6.8-13.7, other workflows running; real time min / median, and the after/before ratio within
each round, median [range]; `artifacts/m3-double/bench/`, with every benchmark over 4 rounds at
load 5.9-42.5)

| Benchmark | Float (before) | Double (after) | Ratio |
| --- | --- | --- | --- |
| BM_DamperTypical/0: the typical scene (88 keys, 468 strings with 18 300 modes, a 300-mode 32-row board), pedal up | 21.70 / 22.06 µs (the median: 106% of a core) | 45.77 / 47.22 µs (227%) | x2.14 [2.10-2.22] |
| BM_DamperTypical/2: the same, pedal down | 19.57 / 20.29 µs | 43.24 / 45.85 µs | x2.25 [2.13-2.32] |
| BM_DamperStrings/2: 460 strings, dashpots engaged | 19.37 / 20.31 µs | 38.83 / 40.48 µs | x1.97 [1.85-2.10] |
| BM_PianoScaleCluster/230/48 | 15.35 / 15.81 µs | 26.52 / 27.30 µs | x1.75 [1.67-1.91] |
| BM_PianoScaleTwoAxisWired/230/48/1 | 16.97 / 17.76 µs | 28.30 / 29.09 µs | x1.67 [1.57-1.79] |
| BM_StringKey/3/0 (one 48-sample block) | 20.92 / 21.52 µs | 39.33 / 40.32 µs | x1.88 [1.78-2.03] |
| BM_BridgeKey/0 (one 48-sample block) | 104.4 / 106.6 µs | 145.9 / 148.7 µs | x1.40 [1.36-1.49] |
| BM_ModalBank/96/2 | 49.5 / 50.6 ns | 82.3 / 85.1 ns | x1.69 [1.28-1.84] |
| BM_ModalBank/1024/2 | 409.6 / 422.8 ns | 744.1 / 769.3 ns | x1.83 [1.76-2.07] |
| BM_JunctionCluster/16/300/48 | 1.653 / 1.699 µs | 2.360 / 2.431 µs | x1.43 [1.39-1.52] |
| BM_CaseBank | 8.66 / 8.96 µs | 12.24 / 12.53 µs | x1.40 [1.35-1.57] |
| BM_FdnTail/48000/0/32 | 9.58 / 9.89 µs | 8.93 / 9.27 µs | x0.95 [0.85-1.00] |
| BM_ContactFallback | 25.12 / 25.63 µs | 24.92 / 25.72 µs | x1.01 [0.97-1.03] |
| Paths the switch leaves alone: EngineStub/88, SafetyLimiter/1, ControlBlock/256, HostUpdateRows/32/32/2 | | | x1.00 each [0.95-1.13] |

- The typical scene's x2.14 agrees with the precision study's plain recompile (x2.06-2.10 on its
  harness). Over every benchmark (4 rounds) the ratios agree with these within a few percent.
  The largest: the 3- and 4-port ModalBank kernels x3.5 and x3.8, and ModalBank/4096/2 x3.06.
  Faster in double: the 32-line FDN at 48 kHz (x0.68-0.95) and the high-band drive (x0.86). The
  string kernels written for double are what bring the typical scene to the study's
  x1.69-1.72; they are not in this branch.
- Float against double on the reference scenes (pmrender, `"precision"` set each way):
  string_key_a0, c4 and c7 differ by 5.1e-6, 6.2e-6 and 2.3e-6 of the peak, RMS -98, -102 and
  -98 dB relative to the signal.
- **Baseline: not committed.** No `bench/baseline.json` existed before this branch (open question
  18), and ADR-0002 7.2 has it made on a quiet machine with `--benchmark_repetitions=5`. This
  machine was not quiet (load 5.9-42.5 from other workflows), so the gate stays as it was:
  `scripts/ci_local.sh bench` compares nothing and passes with its warning. The numbers above
  are the reference until a quiet run makes the double baseline.

**Tests**

| Test | Result |
| --- | --- |
| T4, double (the audio path), 1000 scenes | 991 run (9 redundant rigid topologies rejected), 0 non-finite, 0 energy-bound violations, worst excess 7.8e-6 of the bound, per-step balance 8.7e-14 on converged steps, contact passivity -3.3e-16, 0 unconverged steps and 0 Newton failures in 17.5 M active contact steps; since a79051e the coverage checks too (banks up to 32 ports, 3212 one-port elements on 1284 banks): 10 assertions, 7 before |
| T4, float, 100 scenes | 0 rejected, 0 non-finite, 0 violations, worst excess 1.3e-5 of the bound, 2.1 M active contact steps, banks up to 32 ports |
| T4 at short counts (`PM_FUZZ_SCENES`; `T4_fuzz_quick` runs 10) | 1, 10, 20, 40, 49 and 50 pass (a79051e); at 0c49039 all but 50 failed the float case's `0 < 0`. At 300, the asan preset's count, the double case makes the coverage checks: 298 scenes, banks up to 32 ports, 924 one-port elements on 367 banks |
| The tests moved off float (8bb3aa1), double and float | pass as written, e.g. block-size invariance bit for bit: the key 46 assertions (23 before), FdnTail 56 (28), CaseNoise 42 (21), the 32-line case 8255 (4131); random scenes: double 120 scenes, 13 646 assertions (40, 4515 before) |
| T1 at 44.1 / 48 / 96 kHz | double: worst 3.3e-9 / 4.3e-9 / 6.7e-9 cent, T60 error 3.1e-9 / 1.4e-9 / 1.2e-8 %; float: 5.1e-4 / 3.5e-4 / 4.9e-4 cent, 0.046 / 0.027 / 0.062 % (0.1 cent, 1%) |
| ctest at d79230c (float default, the benchmarks moved) | 349/349 |
| pytest at 41713ad (double, with fbf823b's bindings and Python tests) | 534 passed |

Local CI, `scripts/ci_local.sh`'s commands with `-j 6` on every build and ctest, at 6ded160 (the
C++ of 41713ad; 30b5d43 changes comments only), other workflows running (load 5-15):

| Job | Result |
| --- | --- |
| apple (dev preset, double, -Werror) | pass: ctest 349/349 in 88 s, no warning |
| gcc (Homebrew gcc 16, -Werror) | pass: ctest 349/349 |
| asan (Homebrew clang 23, ASan + UBSan, Debug; T4 300 double and 30 float scenes) | pass: ctest 347/347 in 896 s, 837 of them in T4's double case |
| rtsan (Homebrew clang 23, RealtimeSanitizer, -Werror) | pass: ctest 347/347, T5 included (its case noise ran `CaseNoise<float>` until 8bb3aa1; `-Wfunction-effects` and the RTSan runtime covered `CaseNoise<double>` through test_case_noise) |
| float (the float preset) | pass: ctest 347/347 |
| python (default pmcore) | pass: sample type double; pytest 536 passed, 2 skipped (by design on Python 3.12); reference renders |
| python-float (pmcore with `PM_FLOAT`) | pass: sample type float; pytest 536 passed, 2 skipped |
| lint (clang-format, ruff, clang-tidy 23) | pass: the same 183 clang-tidy style warnings as at fbf823b (checks newer than CI's clang-tidy 18), 0 errors |
| universal (arm64 + x86_64, release, -Werror; x86_64 tests under Rosetta) | pass: ctest 349/349 (arm64); all 28 test binaries pass under Rosetta, where x86_64 has no FMA (T4 double: worst excess 5.6e-6 of the bound, per-step balance 3.0e-13); bench_counters passes on an x86_64 pm_bench too |
| bench | pass, comparing nothing (no baseline: above) |
| not run here | embedded-m7 (no arm-none-eabi-gcc), plugins and plugins-rtsan (no plugin file changed, and the plugin layer uses no `sample_t`), fuzz-full |

After the verification's fixes, at 96f5187 (the commands above, `-j 6`; another workflow's ASan
suite running beside them, load 12-42):

| Job | Result |
| --- | --- |
| apple (dev preset, -Werror) and float (the float preset), before each of a79051e, 8bb3aa1 and 96f5187 | pass: ctest 350/350 and 348/348 (`T4_fuzz_quick` is the new entry), no compiler warning |
| gcc (Homebrew gcc 16, -Werror, -Wshadow) | pass: ctest 350/350 |
| asan (Homebrew clang 23, ASan + UBSan, Debug) | pass: ctest 348/348 in 1265 s; T4's double case 298 scenes with the coverage checks (10 assertions, 7 before) in 1262 s under the load, `T4_fuzz_quick` 26 s, T5's case noise in double |
| rtsan (Homebrew clang 23, RealtimeSanitizer, -Werror) | pass: ctest 348/348, T5's case noise in double |
| universal (arm64 + x86_64, release, -Werror; x86_64 tests under Rosetta) | pass: ctest 350/350 (arm64); all 28 test binaries under Rosetta, without FMA, the moved tests' double halves included (T4 double: worst excess 5.6e-6 of the bound, per-step balance 3.0e-13) |
| python (default pmcore) | pass: pytest 536 passed, 2 skipped, before each commit (no Python or binding change) |
| lint | clang-format and ruff pass; clang-tidy not rerun (it reads core/src only, unchanged) |
| not run here | python-float (no Python or binding change), embedded-m7, plugins, plugins-rtsan, fuzz-full, as above |

**What is left**

- The string kernels written for double (explicit float64x2; the study's x1.69-1.72 on the
  typical scene instead of a plain recompile's x2.06-2.10), in ADR-0003's P5 (the SIMD layer,
  double first; its 9.1 puts P5 after G3, alongside P3-P4).
- The double benchmark baseline, on a quiet machine (above), before P1 (ADR-0003 13).
- GitHub Actions runs the switch from the push of 80610cb. `main` has no branch protection (the
  verification read GitHub's API), so the renamed jobs, `float` and `python-float`, replace no
  required check.
- The Cortex-M7 firmware smoke still instantiates `StringKey<float>` explicitly: the embedded
  target's precision is a per-target choice that the study left open (its section 6), not
  decided here. Its core builds with `sample_t` double now, which nothing in the firmware uses.
- A6 (`m3/substep`, in its final fixes) is not on this branch. Its float-tolerance options are
  moot for the default build (open question 23) and apply to the float configuration only. When
  it merges, its float-hard-coded benchmarks move to `pm::sample_t` and its tests run in double.
- From the verification of 0c49039, not defects and not settled here:
  - The hosted sanitizers job (ubuntu-24.04, x86-64 without FMA, Debug ASan) now spends its T4
    time on 300 double scenes: 837-929 s here under load, against about 8 minutes for the whole
    T4 when the 300 were float. Its 60-minute timeout probably holds; GitHub has not timed it.
  - windows-msvc had never compiled the double instantiations of the tests on `pm::sample_t`.
    Moot since open question 24: Windows went to the backlog, with the C4244 that had failed
    that job since bd14aaf. CI's linux-gcc uses g++-14 (g++-16 here).
  - The edge stays float: PM Piano offers hosts no double-precision processing (the facade's
    I/O is float), the keys and the case write float outputs, and pmrender rounds the double
    key's output to float32 before its float64 post-processing (`--hq` decimation): about
    -150 dB, far below float against double's -98 dB. Decided as open question 25: the outputs
    go double with A5, A7 and A9.
  - The double kernels' cliff: ModalBank<pm::sample_t>/96/3 and /96/4 cost x3.3-3.8 in double
    against x1.7 for /96/2 (the study's spilled partial sums), /4096/2 x3.0: the double kernels
    of ADR-0003's SIMD layer should look there first.
  - The fuzz trace helper (`PM_FUZZ_SEED`, hidden) still traces float unless `PM_FUZZ_DOUBLE`
    is set.

### Dampers: the decision's cleanup, and review round 4's findings (A3 follow-up) — merged as fc9d172

Branch `m3/dampers-cleanup` from d86da9d: 4f43a83 (the fallback and the hybrid out of the
benchmarks), f6bc718 (round 4's probes in the suite), 81eb38c (finding a: one source for the
step's dashpot), f0b77cc (finding b: the driver's blocked strings), 3008c1b (findings c and d: the
layout comparison reaches subnormals and a four-port layout), 352b5a2 (finding e: an asleep
segment's dashpot terms), 393d17b (the scaled scenes shortened to 600 steps, two comments), this
entry (bea088b), a626849 (the verification's finding: a value commit takes the dashpot too), this
entry's update (5ea0b2d), f3cfcb2 (the second verification's three surviving mutants killed),
0a80790 (the out-of-hook cases and the hook's one owner, documented exactly), this entry's second
update (0b60078), c222e49 (the third verification's test gap: the moved-and-engaged case checks
every dashpot term), 838a2c0 (what reads the record's port, and every update that takes a string's
live constants, documented), this entry's third update (6735369), 4545a9f (what that case leaves
unchecked: f0's psi_d on unattached strings), and this entry's fourth update. No case of round 4's
probes fails at d86da9d. The dashpot's arithmetic is unchanged: the round-3 verifier's digest
probe (every mode state, port flow and boundary of damped-string scenes, layout and per-bank
paths, float and double, flush-to-zero on and off) gives 192 of 192 strict digests equal to
d86da9d's at 81eb38c, and the verification's (the full piano scene driven by a `DamperDriver`, the
three storages, float and double, flush-to-zero on and off) 120 of 120 equal to d86da9d's and
bea088b's at a626849.

- **The decision's cleanup** (4f43a83). The per-mode-loss fallback and the per-register hybrid
  existed only in `bench/bench_dampers.cpp`, for the cost comparison: `LossFallback`, the scene's
  `dashpot_below` split, `BM_DamperTypical/1` and `/3`, `BM_DamperRelease/1` and `/2`. All removed;
  the scene's damped strings all take the dashpot and the `DamperDriver` owns the commit hook.
  `BM_DamperTypical/0` (pedal up) and `/2` (pedal down) and `BM_DamperRelease/0` keep their numbers
  and scenes, so the tables below stay comparable. Kept, because something else uses them: the
  per-mode loss in test_dampers' [decay] case, Q3's accuracy reference (the dashpot's T60 and pitch
  errors must stay below it on every key; computed from its formula, nothing built); the per-mode
  loss dampers of test_host_updates, test_host_updates_review, test_host_updates_rt and
  test_realtime, which are A2's stimuli for the commit path (modes redesigned in the hook), not the
  fallback; and the per-mode loss's warping factor that `warp_compensate_port`'s comment derives
  the compensation from.
- **Round 4's probes** (f6bc718): the verifier's probe file for 67c6fc9 passes at d86da9d in all
  four cases (no defect), and is in the suite as `test_dampers_review_r4` ([dampers][A3][probe]):
  three-port damped strings in a layout of port capacity 4 (the damper's Y0 row read with the
  segment's stride P), four-port damped strings in a run, a damper on interior port 0 ahead of the
  hammer port, and a per-bank string with four interior ports and a junction on port 3 (T3 over
  400 audited steps). Mutants M2 (stride ports()), M25 (the interior count one short) and M7
  (clear_interior not clearing slot 3) each fail it.
- **Finding (a), one source for the step's dashpot** (81eb38c). A run's free terms decided on the
  record's live c (`StringLayout::dashpot_terms` checked `dp.c > 0`; the per-bank path's
  `hybrid_free` read c too), while the effort and the audit followed the cluster's view synced at
  commits, so a c set outside the commit hook ran the free terms without the effort (a direct
  engagement corrected the hammer port's ftilde, which a junction there reads, with no effort to
  match) or the reverse. Now one int decides: `Cluster`'s `StringSlot::dash_port`, the dashpot's
  port while it is engaged and -1 otherwise, set only by `sync_dashpot` at `prepare()` and at each
  commit of the string (a hook's only, until a626849: below). The free terms (a run's, through
  `free_run`'s new `dash_of`; the per-bank path's, `CBString::hybrid_free_with`), the effort, the
  audit and the run's gate all read it, and the port comes from it, so a port removed outside a
  `prepare()` no longer sends the effort to `e_int[-1]` or the audit to `psi(-1)`. `free_run` reads
  no record's c or port; `CBString::dashpot_free` and `dashpot_effort` take the port from their
  caller; `Cluster::string_dashpot_engaged(s)` reports the view. Two shapes measured first and
  dropped: the terms in `free_run`'s per-segment callback (2-3% slower on `BM_DamperStrings/2`), and
  the port in a 24-byte `DashSlot` (it would move every array the cluster carves after it);
  `dash_port` uses `StringSlot`'s padding. Tests ([one-source]): a dashpot engaged outside the hook
  runs neither term until its commit, bit for bit as a twin that never set it, in arenas, in a
  layout with the runs off and in a run, float and double (d86da9d's behaviour, restored as mutants,
  fails it: 500 of 600 steps differ); one lifted and then unported outside the hook keeps both terms
  on the synced port, with zero terms and zero damper dissipation, until `prepare()`. The free terms
  or the effort reading the record instead (per bank, in a run) fail them.
- **Finding (b), commits that cannot succeed** (f0b77cc). The driver staged a damper's unsettled
  strings again with every frame, so a commit that could never succeed (no dashpot port, the port
  removed after `add_string`, a bank that is not prepared) cost a host update at every control
  tick: 41 commits, 40 of them failed, over 40 ticks of equal frames. Now such a string is blocked:
  not staged (it is checked again with each frame, O(1), and staged with the first frame after it
  can take its c), reported (`DamperDriver::blocked(string)`, `blocked_strings()`), and a commit
  that still fails at its tick (the string changed between frame and tick) is counted
  (`failed_commits()`) and not repeated. Tests ([driver]): the port removed: 1 commit (the other
  string's) over the 40 ticks, the last host update at the lift's tick, then the port back and the
  string committed; an unprepared bank: blocked for 30 ticks with no host update, lifted after its
  `prepare()`; a commit failing at its tick: counted once, not repeated over 20 ticks.
- **Finding (c), flush-to-zero that flushed nothing** (3008c1b). Measured: at the scene's own scale
  no subnormal arises in test_dampers_layout's 3200 steps, in float or double, and its arena strings
  under flush-to-zero equal their IEEE twin bit for bit, so the case compared nothing flush-to-zero
  changes (the old entry's "not even a sign of zero" held trivially). It cannot at that scale: from
  its states to float's subnormal range is about 640 dB, more than a second of decay at the table's
  strongest damper, against the 67 ms it runs. The comparison now also runs the scene scaled down
  (states and efforts times 1e-30 and 1e-39 in float, 1e-300 and 1e-309 in double; linear, so the
  same scene; its first 600 steps, with some 230 and 120 engagement changes, since subnormal
  arithmetic is slow on some x86 CPUs): with IEEE subnormals (new case, [subnormal]) subnormals are
  present at every step and the three storages agree bit for bit; under flush-to-zero an arena twin
  with IEEE subnormals steps beside them, and flush-to-zero changes the result from step 0 at every
  scaled scale while the storages agree up to the sign of a zero. The allowance is used: with
  subnormal starting states they differ only in a zero's sign on 1 step (float, 1e-39) and on all
  600 (double, 1e-309); the other scales agree bit for bit. A new case pins the allowance itself:
  +0.0 against -0.0 passes; a zero against a subnormal, two NaNs or a one-ulp change does not.
- **Finding (d), a layout whose ports() is not the strings' P** (f6bc718 and 3008c1b): round 4's
  probe case 1, and test_dampers_layout's comparison in a layout of port capacity 4, whose snapshot
  now includes each interior port's ftilde (the dashpot's correction there reaches this scene's step
  through no solver port). M2 fails both.
- **Finding (e), the asleep branch** (352b5a2): unreachable from a cluster until string sleep
  (A4), so a new case drives `free_run<3, false, true>` with an asleep mask: four damped strings in a
  layout (two dashpots engaged), two asleep, every boundary moving, against twins in arenas running
  `ModalBank::free_pass` and `CBString::hybrid_free`: R0, each ftilde, the free flows and the
  record's f0 and s equal bit for bit, and an asleep engaged string's s is not zero. M24 (the asleep
  branch without the dashpot terms) fails it; A4 only has to pass the mask.
- **The verification's finding: value commits** (a626849). Finding (a)'s view was synced only at a
  hook's commit (`if (has(kind, kStagedHook)) sync_dashpot(s)`), though its comments said at every
  commit. A commit staged as a value (`set_string_impedance`, or `update_string_impedances`, A2's
  compatible form for strings whose constants changed) takes the string's Z' into its record and
  host row and its G' and Y' into the solver blocks, but kept the view of the last `prepare()` or
  hook commit. A dashpot engaged outside the hook (`CBString::set_dashpot`) and committed that way
  stepped with neither term: the verifier's probe gives T3 2.44e-7 after the change, in arenas and
  in a run, against 4.22e-16 through the hook (pre-existing in kind: 3.21e-5 in arenas at
  d86da9d). A lifted one kept both terms, as exact zeros, with `string_dashpot_engaged` true. Now
  `commit_staged` syncs every committed string; the probe gives 4.22e-16 on the value paths
  (3.7e-16 lifting), and `set_dashpot` with no commit at all (the misuse its doc warns of) is
  unchanged. Tests ([one-source], two new cases in test_dampers_review_r4): a dashpot engaged
  (string 1) or lifted (string 0) outside the hook and committed at once as a value, by either
  form, runs as its twin committed through the hook, bit for bit over 600 steps, in arenas, a
  layout with the runs off and a run, float and double, its free terms and the view following the
  string from the commit (before the fix 500 of 600 steps differ and no free term runs for the
  engagement, and the lifted string's terms run all 600 steps); T3 over 300 audited steps of six
  strings on a board, two engaged and lifted that way by one `update_string_impedances` at step
  40: 6.5e-16 in arenas and in a run (5.2e-8 before). The `DamperDriver` commits through the hook
  and is unaffected.
- **The second verification's leftovers** (f3cfcb2, 0a80790). The verification of 5ea0b2d found the
  branch clean but for three surviving mutants that are not equivalent, and docs narrower than the
  code.
  - Tests (f3cfcb2: three new cases of test_dampers_review_r4 and one extended; the cluster cases
    in arenas, a layout with the runs off and a run, float and double). A blocked string whose
    damper returns to the c it last took has nothing pending and is no longer blocked: the driver
    clearing the block only for unsettled strings left `blocked(0)` true and `blocked_strings()` 1.
    A dashpot moved outside `prepare()` keeps its effort on the synced port: moved onto the hammer
    port (its spring-damper's solver port), off the string, or re-set on its own port, the three
    agree bit for bit over 400 steps, where an effort at the record's port (d86da9d's form) zeroes
    the spring-damper's effort and differs at all 300 steps after the move. A dashpot moved and
    engaged outside `prepare()` is audited on the synced port: the damper dissipation equals
    `CBString::dashpot_dissipation(record, T, flow_end(1))` bit for bit at all 43 audited steps,
    where the record's port's end flow differs at the 29 after the move. The unported case also
    runs in a layout with a guard string ahead of string 0, outside the cluster, its flows NaN, so
    an audit reading `flow_end(-1)` (the verifier's scenario) books a NaN. For a removed port the
    effort's mutant writes `e_int[-1]`, a slot no step reads (the last of the previous string's
    effort row, or of the last string's external-effort row): that form is equivalent in effect
    (the twin with the port removed differs at 0 of 300 steps), and only a moved port shows it.
  - Docs (0a80790): what reaches the step outside the commit hook. The view
    (`StringSlot::dash_port`) is the only thing that waits for a string's commit or `prepare()`; its
    comment called those "the points at which the cluster takes a string's new constants", true only
    within the contract (every change of c in the hook). The terms' coefficients are the record's at
    every step, the string's own step reads its live Z' and G', and the cluster reads its live
    constants wherever it recomputes something from them, committed or not: a host row at any
    member's commit (`row_impedance`) or at a rebuild of every block (`refresh_hosts()`, a row
    changing class, a host bank's table changed), the junction factor and the contact matrices when
    rebuilt, a contact entry evaluated on demand (`Yc`). The comments of `StringSlot::dash_port`,
    `CBString::set_dashpot` and `set_dashpot_port`, and `Cluster::apply_host_updates` and
    `refresh_hosts` say so now, and a test comment that had the cluster take a string's Z', G' and g
    at its next commit is corrected. And the commit hook has one owner: `set_string_commit_hook`
    replaces it, so a second client's hook installed after `DamperDriver::attach()`, or the hook
    cleared, voids the driver's bounds unnoticed. Its commits never run: each frame stages its
    changed strings again and each control tick spends a host update on them (40 of 40 ticks in the
    verifier's probe, `commits()`, `failed_commits()` and `blocked_strings()` all 0). The driver's
    and the cluster's docs now say that this is outside the driver's contract and that two clients
    need a dispatcher.
- **The third verification's findings** (c222e49, 838a2c0, 4545a9f). The verification of 0b60078
  found the branch clean (every CI job green, the three mutants killed) but for a test gap and two
  doc statements, all about uses outside the contract (a port moved outside `prepare()`, a c set
  outside the hook).
  - Tests (c222e49). The moved-and-engaged case, the only one in which the record's port (0) and
    the view's (1) differ while g > 0, checked the audit alone, against the record the step wrote,
    so the free terms and the effort could read the record's port and pass: the verifier's V2c
    (the cluster's effort sum skipping the record's port) and V4 (`CBString::dashpot_free` taking
    it) passed all 14 cases and the whole dev suite, and V2e (the same skip inside
    `CBString::dashpot_effort`) all 14 cases, though each differs from 0b60078 at every step after
    the move. The case now checks every step bit for bit from public values: the free terms on
    port 1 (f0 is port 1's start flow, s = f0 + ftilde_1, and ftilde_0 is corrected with Y0's row
    1) and the effort there, seen in string 0's reaction (`reaction_of` with the live Z', R0 and G',
    the spring-damper's effort e_0, and e_1 = -g (s - G_d delta + Y0(1, 0) e_0), written out rather
    than computed by `CBString::dashpot_effort`). The f0 and ftilde_0 checks go beyond the
    verifier's two. Each mutant below, applied alone to a sandbox copy of 0b60078 (the test object
    deleted, rebuilt and its hash checked), passes all 14 cases of 0b60078's file and its whole
    suite (347/347, benchmarks off), and fails the new case at 200 of 300 steps (every step after
    the move) in all six configurations (arenas, a layout with the runs off, a run; float, double),
    at the checks of the term it changes: the effort check for V2c, V2e and the effort's Y0 row
    taken at the record's port (V7); the s and ftilde_0 checks for V4; the f0 check for the bank's
    start flow taken there (V5), the ftilde_0 check for the free terms' Y0 row (V6).
    `SPLIT_effort_record_port` (killed by the moved case) now fails the effort check too;
    `V_SS_audit_record_port` and `V_DRV_block_after_settled` stay killed; `SPLIT_effort_record_c`
    passes both files (equivalent). Not covered: f0's constraint-mode part psi_d v_b is zero on
    these unattached strings, so psi_d taken at the record's port (V8) passes all 14 cases before
    and after c222e49, whose comments claimed the start flow whole; 4545a9f corrects them (open
    below).
  - Docs (838a2c0). `StringSlot::dash_port`'s comment said that no step reads the record's port;
    the string's live Y' does whenever g > 0 (`CBString::Y`), and a step reads it through `Yc`: an
    audited step's prediction error, a contact entry evaluated on demand, the contact freeze. A
    probe: string 1 engaged outside the hook, with no update, differs from its twin in the
    prediction error at 29 of the 29 audited steps after the change and in no mode state, end flow,
    R0 or audited dissipation. The comment now says that no dashpot term (the free terms, the
    effort, the audit's dissipation, the run's gate) reads the record's port, and that the string's
    live Y' does, like its other live constants. And `CBString::set_dashpot`'s doc and the open
    item below listed the updates that take a string's live constants too narrowly (another
    string's commit on its host row or block, `refresh_hosts()`): any update that refactors the
    junctions takes every string's live G' and Y', and a junction on a committed string's port
    refactors them, anywhere in the cluster. The verifier's probe, rerun (SplitRig: unattached
    strings, no host bank; the three storages, float and double): string 1 engaged outside the
    hook, then string 2 committed through its hook (its c unchanged; no host row or block updated,
    the junctions refactored), differs from the twin without the commit at 200 of 300 steps, every
    step after it; the commit alone changes none, and string 1's view stays lifted. The doc of
    `set_dashpot`, the comment of `StringSlot::dash_port` and the open item now list every path.
- **Mutants** (applied one at a time, with each test object rebuilt: building several targets in
  one call, as round 4's runner did, once relinked a test with the previous mutant's object, so its
  results were rechecked here): killed: M2, M7, M24, M25, the free terms or the effort reading the
  record (finding a), the driver without the block, with a block on the port alone, and without
  the failure count (finding b). Surviving, all equivalent: M18 (a run's engaged count that only
  rises: a gate left open, behind which each string decides), M16 (`kFused<P>` for P <= 2 only: the
  two-pass form of the same arithmetic) and M12 (`finish_init` not resetting the dashpot record:
  every record already starts as `CBDashpot{}`, from `Arena::alloc` or `reset_storage`; a test
  comment said the arena zeroes them, now corrected). The verification at 5ea0b2d left three more
  surviving, none equivalent, which f3cfcb2's cases kill (above): the driver clearing a block only
  for unsettled strings (`V_DRV_block_after_settled`), the effort at the record's port
  (`SPLIT_effort_record_port`) and the audit's end flow at the record's port
  (`V_SS_audit_record_port`). Each, applied alone with the test object deleted and rebuilt, fails
  only the cases aimed at it (the audit's two: the moved port's and the guarded unported one), and
  with the source restored and rebuilt all 14 cases pass. The verifier's `SPLIT_effort_record_c`
  (the effort skipped while the record's c is 0) survives them too, equivalent in effect: the
  effort it skips is a zero (g = 0), and only that zero's sign differs. The verification at
  0b60078 left three more surviving, none equivalent: the effort's sum skipping the record's port,
  in the cluster (V2c) or in its kernel (V2e), and `CBString::dashpot_free` taking it (V4).
  c222e49's checks kill them, and three variants of the same kind (V5-V7; above). V8 (f0's psi_d
  at the record's port) survives, equivalent on the unattached strings of the case (open below).
- **Tests** (at 393d17b): ctest 344/344 in the dev preset and 342/342 in the double preset; pytest
  535 passed and 2 skipped; the pinned clang-format is clean; clang-tidy (Homebrew LLVM, the lint
  job's command) reports nothing on the changed lines. With `scripts/ci_local.sh`'s settings on the
  12 damper, layout, cluster and host-update test executables: asan (address and undefined, Homebrew
  clang) and rtsan (Homebrew clang, `-DPM_WERROR=ON`) pass with no report, and GCC 16 builds the
  whole tree with `-DPM_WERROR=ON` and passes them. test_dampers_layout takes 2.0 s in the dev
  preset (0.4 s before) and 198 s under asan. At a626849: ctest 346/346 in the dev preset and
  344/344 in the double preset; asan and rtsan (the same settings) pass the whole suite, 344/344
  each, with no report; GCC 16 with `-DPM_WERROR=ON` builds and passes test_dampers_review_r4,
  test_dampers, test_cluster and test_host_updates; pytest 535 passed and 2 skipped; the pinned
  clang-format is clean. At 0a80790: ctest 349/349 in the dev preset and 347/347 in the double
  preset; asan and rtsan (the same settings) pass the 12 damper, layout, cluster and host-update
  test executables with no report (test_dampers_layout 207 s under asan); pytest 535 passed and 2
  skipped; the pinned clang-format is clean. At 838a2c0: ctest 349/349 in the dev preset and
  347/347 in the double preset; test_dampers_review_r4 builds with GCC 16 and with Homebrew clang's
  rtsan, both `-DPM_WERROR=ON`, and passes there and under asan (address and undefined) with no
  report; pytest 535 passed and 2 skipped; the pinned clang-format is clean. At 4545a9f (comments
  only): ctest 349/349 in the dev preset; pytest 535 passed and 2 skipped.
- **Benchmarks** (release, M2 Pro, 10 interleaved rounds of d86da9d and 393d17b, load 3.5-4.3;
  min / median, µs per sample, per event for `BM_DamperRelease`; each commit's own runs are in its
  message). A 48 kHz core is 20.83 µs: the typical scene now reads 21.56 / 22.03 (103.5% / 105.8%).

  | benchmark | d86da9d | 393d17b |
  | --- | --- | --- |
  | BM_DamperTypical/0 (pedal up, 308 dashpots engaged) | 21.99 / 22.58 | 21.56 / 22.03 |
  | BM_DamperTypical/2 (pedal down) | 19.76 / 20.04 | 19.87 / 20.15 |
  | BM_DamperStrings/0 (no damper port) | 15.83 / 16.01 | 15.82 / 16.05 |
  | BM_DamperStrings/1 (lifted) | 17.51 / 17.89 | 17.45 / 17.76 |
  | BM_DamperStrings/2 (engaged) | 19.67 / 20.18 | 19.70 / 20.19 |
  | BM_PianoScaleCluster<float>/230/48 | 15.34 / 15.59 | 15.34 / 15.69 |
  | BM_PianoScaleTwoAxis<float>/230/48/1500 | 15.79 / 16.12 | 15.79 / 16.11 |
  | BM_DamperRelease/0 (µs per pedal event) | 23.08 / 23.69 | 23.23 / 23.72 |

  The scenes are unchanged within the noise but the typical one, which read 1-2% faster in each of
  this branch's runs (81eb38c's and f0b77cc's messages have the others). The driver's check of a
  string before staging it costs a pedal event at most about 0.5 µs (f0b77cc's run; 0.15 µs at the
  minimum here), under 0.1% of a 32-sample tick.

  a626849 against bea088b (10 interleaved rounds, load 3.3-6.3, then 20 rounds of the commit paths
  alone, load 4.8-11.0; min / median, µs per update in the table): the scenes above and the hook
  commits are unchanged within the noise (`BM_DamperTypical/0` 21.35 / 24.00 → 21.41 / 22.05,
  `BM_DamperRelease/0` 23.13 / 24.16 → 22.91 / 23.47; all rows are in a626849's message). A value
  commit now reads the string's dashpot record, about 1.5-2 ns per string: nothing measurable on
  one string, 0.3-0.7 µs on a pedal event of 362 strings committed as values, about 0.1% of a
  32-sample tick.

  | benchmark | bea088b | a626849 | 20 rounds: bea088b | a626849 |
  | --- | --- | --- | --- | --- |
  | BM_HostUpdateCompat<float>/0 (one string, compatible form) | 0.788 / 0.808 | 0.786 / 0.803 | 0.773 / 0.833 | 0.785 / 0.827 |
  | BM_HostUpdateRows<float>/32/1/1 (one string, a value) | 0.201 / 0.214 | 0.198 / 0.212 | 0.205 / 0.225 | 0.204 / 0.229 |
  | BM_PedalLift<float>/0 (362 strings as values) | 7.10 / 7.62 | 7.43 / 7.98 | 6.93 / 7.43 | 7.55 / 8.02 |
  | BM_PedalLift<float>/1 (the same, 230 contacts) | 10.02 / 10.69 | 10.56 / 11.13 | 9.89 / 10.58 | 10.59 / 11.20 |
  | BM_PedalLiftCompat<float>/0 (362, compatible form) | 8.26 / 8.61 | 9.00 / 9.17 | 8.29 / 8.58 | 8.88 / 9.12 |
  | BM_StrikeMove<float>/0 (one hook commit) | 0.220 / 0.232 | 0.218 / 0.226 | | |
- **Open:**
  - The driver compares a frame with the c it last applied, not with the string's c: a dashpot
    reset outside the driver (`set_dashpot_port`, a re-init) while its damper is settled is noticed
    only at that damper's next change of engagement (finding b's recovery covers a blocked string,
    whose damper stays unsettled). A resync call, if wanted, is small.
  - `DamperDriver::add_string(damper, string, str, c)` trusts that `str` is the cluster's string
    `string`; a mismatch would make the hook for one string set another's dashpot, outside that
    string's commit: a c set outside the hook (the next item; finding a keeps its free terms and
    effort together, and their engagement waits for the string's own commit). The cluster has no
    accessor to check it with.
  - A c set outside the commit hook (`CBString::set_dashpot` on a string of a prepared cluster, the
    misuse its doc warns of) reaches the step in parts, not only at the string's commit. Whether
    the dashpot's terms run waits for the string's next commit, in any form, or `prepare()` (the
    view); nothing else does. At once, its own step takes its Z' and G', the terms their
    coefficients, and every effective admittance a step evaluates its Y' (an audited step's
    prediction error, a contact entry evaluated on demand). Any update that recomputes something
    from its constants, committing it or not, takes its current Z', G' and Y': one that recomputes
    its host row (a commit of any string on that row: `row_impedance` sums every member's current
    Z; `refresh_hosts()`; a rebuild of every block), refactors the junctions (a junction on a
    committed string's port or on a changed block, anywhere in the cluster, or `refresh_hosts()`:
    the junction factor and the contacts' W and K read every string's current G' and Y'), or
    refreshes a contact's entries. The second verification's probe (two strings on one host row,
    T3 over the 260 steps after the change, in arenas and in a run): an engagement followed by
    the other string's commit gives 3.68e-7, by `refresh_hosts()` 3.72e-7, by nothing 2.93e-8,
    against 4.65e-16 with the string itself committed, through the hook or as a value; a lift is
    consistent after the other string's commit or the refresh (4.12e-16, 4.62e-16: the view's
    terms run with zero coefficients), not without them (3.59e-7). The first verification's
    probe gave 2.44e-7 for an engagement and `refresh_hosts()`; the third's, a commit that shares
    no host row or block and refactors the junctions: 200 of 300 steps differ from the twin
    without it (above). The `DamperDriver` changes c only in its hook: unaffected. Syncing every
    string's view at each host update and refresh (O(strings) per update) would close the update
    paths, if wanted; a c set with no update at all stays inconsistent until the string's commit,
    as `set_dashpot`'s doc says.
  - The moved-and-engaged case runs on unattached strings (v_b = 0), so f0's constraint-mode part
    psi_d v_b is zero there and a psi_d taken at the record's port (V8) passes it. Only an attached
    string whose dashpot is moved and engaged outside `prepare()` and the hook (out of contract)
    would show it; its free terms (f0, s, ftilde) and its effort (with its delta from the testing
    aids `string_host_row` and `host_row`) could be checked there as in the case. Not added.
  - The commit hook has one owner. A second client's hook installed after `DamperDriver::attach()`
    (`Cluster::set_string_commit_hook` replaces it), or the hook cleared, voids the driver's bounds
    unnoticed: its commits never run, so each frame stages its changed strings again and each
    control tick spends a host update on them, for as long as frames come (the second
    verification's probe: 40 host updates over 40 ticks, with `commits()`, `failed_commits()` and
    `blocked_strings()` all 0). Outside the driver's contract, and documented so now (0a80790); M4's
    tension needs a dispatcher (above).
- **Renders:** none (no audio change).

### Dampers: the dashpot's cost, and round 3's two failing probes (A3 follow-up) — merged as cb5d1b6

Update at the merge: the user decided on 2026-12-06 (before this entry was merged) that the
physical dampers stay whatever they cost; the cost decision below is closed, the fallback and
hybrid numbers are kept only as the record of that comparison, and a follow-up removes their
benchmark code (done: 4f43a83, above). The verifier re-measured on a quieter machine: 21.69 /
21.98 µs per sample (104-106% of a 48 kHz core) for the typical scene.

Branch `m3/dampers-cost` from c478d06: e15d8e2 (the probes), 8bdf4f3 (the three-port kernel),
54adfc1 (the dashpot records), 137a054 (the effort rows' clearing), and this entry. Nothing is
switched: the dashpot stays the damper, as ADR-0002 Q3 was accepted; the fallback and the hybrid
existed in the benchmark only (removed by 4f43a83).

**The cost decision that came back to the user (Q3), now closed (see above).** Typical playing
(`BM_DamperTypical`: the real piano strings, 468 strings and 18 600 modes, pedal up, 8 keys held,
308 dashpots engaged, every string awake), µs per sample, min / median of 8 interleaved rounds
against c478d06 (load 5.0-8.2 from other jobs); a 48 kHz core is 20.83 µs:

| scene | c478d06 | now | now, share of a 48 kHz core (min / median) |
| --- | --- | --- | --- |
| dashpot | 36.86 / 37.55 | 22.09 / 22.73 | 106% / 109% |
| per-mode loss fallback | 18.82 / 18.90 | 18.29 / 18.68 | 88% / 90% |
| hybrid (dashpot below C4, per-mode loss from C4) | 31.55 / 32.32 | 20.37 / 21.08 | 98% / 101% |
| dashpot, every damper lifted (pedal down) | 33.38 / 34.43 | 19.93 / 20.51 | 96% / 98% |

The dashpot now costs 3.8 µs (21%) more than the fallback, down from 18.0 µs (96%): the fallback
fits a core with 12% to spare, the hybrid about fills it, the dashpot is 6% over (9% at the
median). None of these includes the bridge's high-band elements, the FDN tail, case noise or the
plugin, which the 70% budget (Q2) has to hold as well.

- **What the cost was.** Not mainly the second pass over the modes: clang unrolls the lane loop
  of a four-lane chunk (three or four ports) fully before its loop vectorizer runs, and its SLP
  vectorizer then rebuilt the chunk from two-lane pieces with lane shuffles (`free_run<3>` had no
  four-lane vector operation; the eight-lane loops of one or two ports were not affected). The
  same had made the fused three-port pass measure slower than two passes when the layout was built.
- **Built:**
  - Round 3's two probes, now in `test_dampers_review_r3` with two more cases (e15d8e2):
    `Cluster::update_string_impedances` staged each listed string's current Z as a value, so a
    damper hook pending for that string ended with its pre-hook Z beside its post-hook G' and Y'
    (T3 1.4e-11 to 1.5e-10 after the update at notes 21, 36, 48). A listed string with a hook
    pending is now staged as a hook again: its Z is read after the hook (T3 6e-16), and a value
    staged in between is dropped (the last request asks for the string's own Z). And
    `DamperDriver` stayed silent for every frame repeating the engagement of a staged change that
    the cluster dropped (`prepare()`, a failed update, staging refused while unprepared): a damper
    is now unsettled until each of its strings has taken its c (the hook sets applied = target),
    and an equal frame stages the others again (staging is idempotent).
  - A fused one-pass kernel for three-port strings (8bdf4f3): four-lane chunks keep their lane
    loop a loop under clang (`PM_LANES_AS_LOOP` in `mode_kernels.hpp`, a loop pragma; no effect on
    other compilers), so each operation is one four-lane vector, and `StringLayout::kFused<P>` is
    P <= 3. The eight-lane loops are left as they were (the hint would keep their partial sums in
    memory), so each kernel holds its chunk loop twice, identical but for the hint; the arithmetic
    stays written in the loops, because moving it into a helper or a lambda changed what clang
    made of the eight-lane loops. ModalBank's three- and four-port kernels (the per-bank path)
    vectorize the same way now.
  - The dashpot's per-string terms from contiguous records (54adfc1): `CBString` holds its
    `CBDashpot` by pointer, its own or its StringLayout segment's (`StringLayout::dash_`, carved
    last); `StringLayout::free_run<P, Full, Dash>` adds an engaged dashpot's free terms after the
    hybrid terms from the layout's rows (the same `CBString::dashpot_free` on the same values);
    `Cluster::run_apply` computes a run's dashpot efforts before its apply loop (each reads only its
    string's terms, the solver efforts and its delta, which no other string's apply changes), so a
    kernel no longer waits on its string's effort. An engaged dashpot's terms went from about 9 to
    about 4 ns per string per sample.
  - Found on the way, for every cluster (137a054): `apply_phase` cleared each string's interior
    efforts with a loop that clang compiled to a call of `bzero` per string (`memset` and `bzero`
    took 4% of a profile of the typical scene). `Cluster::clear_interior` writes the row's first
    four slots inline (one 32-byte store; slots past the string's interior ports are never read)
    and loops only past four: the dashpot scene reads 0.4 µs faster, the fallback 0.3 µs (18.55 →
    18.29).
- **Equivalence.** Same arithmetic, same lanes and order everywhere: a piano-scale check (the real
  strings in a layout on a two-axis board, dampers with hammer and damper ports, engagement
  changes at ticks and at note-on samples, hammer-port efforts; layout and per-bank paths, float
  and double, audited or not, flush-to-zero on and off) gives the same digest of every mode state,
  port flow and boundary at c478d06 as at 8bdf4f3, 54adfc1 and 137a054 (16 of 16 each). The
  two-port kernels compile to the instructions they had.
- **Tests** (at 137a054: ctest 300/300 in the dev preset, 298/298 in the double preset; pytest 530
  passed and 2 skipped; the asan preset (address and undefined) passes test_dampers_layout,
  test_dampers, test_dampers_rt, test_dampers_review_r3, test_string_layout, test_cluster and
  test_host_updates with no sanitizer report; the pinned clang-format is clean):
  - `test_dampers_layout` (new): 158 piano strings (every third key, unisons, both polarizations,
    24 modes; damped, damper-only and undamped strings in four runs) on a board, 592 engaged-to-
    lifted and 586 lifted-to-engaged changes at ticks and at note-on samples, every damper lifted
    for 800 samples (runs with no engaged dashpot), hammer efforts off the tick grid, audited steps
    between unaudited ones: strings in arenas, in a layout with the runs off, and in a layout with
    the runs on, bit-identical in every mode state, port flow, boundary state, R0 and audit sum over
    3200 steps, float and double; the same under flush-to-zero (no difference, not even a sign of
    zero; but nothing was flushed at that scale: round 4's finding (c), above, which scales the
    scene down to reach subnormals). A layout string's dashpot record lives in the layout,
    neighbouring records are adjacent, and an init resets it. Two mutants fail it (the engaged check
    skipping c <= 0.5; the efforts' pre-pass skipping a run's last string; the first also fails
    round 3's layout probe).
  - `test_dampers`: T3 across engagement changes (6.8e-16 over 15 360 audited steps, 244 tick
    updates, 3 lifts at note-on samples) and block-size invariance (blocks of 1, 7, 32, 128, 1024
    and a mixed split) now also on one layout run of MiniPiano's strings (damped, lifted, and 96
    without a damper, all three-port), bit-identical to the per-bank strings. T5 (`test_dampers_rt`)
    covers the layout run's new paths (0 allocations). The layout's own equivalence tests
    (`test_string_layout`: random and mixed scenes with one to four ports, non-finite efforts,
    asleep segments, flush-to-zero) now run the fused three-port pass and pass unchanged.
- **Benchmarks** (release, M2 Pro, interleaved rounds; min / median, µs per sample unless stated).
  Each step against the one before, 8 rounds each: c478d06 → 8bdf4f3 → 54adfc1 (load 4.3-9.4),
  and 54adfc1 → 137a054 with c478d06 again (load 5.0-8.2):

  | benchmark | c478d06 | three-port kernel | dashpot records | effort rows (now) |
  | --- | --- | --- | --- | --- |
  | BM_DamperTypical/0 (dashpot) | 36.56 / 37.44 | 24.17 / 25.00 | 22.56 / 23.32 | 22.09 / 22.73 |
  | BM_DamperTypical/1 (per-mode loss) | 18.82 / 19.14 | 18.62 / 19.17 | 18.54 / 18.93 | 18.29 / 18.68 |
  | BM_DamperTypical/2 (all lifted) | 33.39 / 34.06 | 20.42 / 20.78 | 20.35 / 20.71 | 19.93 / 20.51 |
  | BM_DamperTypical/3 (hybrid) | 31.59 / 32.09 | 21.74 / 22.44 | 20.94 / 21.40 | 20.37 / 21.08 |
  | BM_DamperStrings/0 (no damper port) | 15.79 / 15.96 | 15.74 / 15.99 | 16.13 / 16.59 | 16.12 / 16.39 |
  | BM_DamperStrings/1 (lifted) | 29.68 / 30.39 | 17.91 / 18.41 | 18.46 / 18.77 | 17.52 / 17.87 |
  | BM_DamperStrings/2 (engaged) | 33.51 / 34.44 | 22.49 / 22.88 | 20.29 / 20.39 | 19.72 / 20.44 |
  | BM_DamperRelease/0 (µs per event) | 22.51 / 23.08 | 22.23 / 23.04 | 23.09 / 23.46 | 23.18 / 23.63 |
  | BM_DamperRelease/1 (µs per event) | 131.1 / 133.7 | | 128.3 / 132.9 | 132.2 / 133.9 |
  | BM_DamperRelease/2 (µs per event) | 45.15 / 46.38 | | 45.39 / 46.92 | 45.79 / 46.31 |
  | BM_PianoScaleCluster<float>/230/48 | 15.44 / 15.83 | 15.50 / 15.74 | 15.74 / 16.11 | 15.46 / 15.77 |
  | BM_PianoScaleTwoAxis<float>/230/48/1500 | 15.82 / 16.14 | 15.84 / 16.08 | 16.15 / 16.32 | 15.98 / 16.24 |
  | BM_StringKey/1/0 (µs per 48 samples) | 9.42 / 9.55 | 8.98 / 9.27 | 9.25 / 9.40 | 9.07 / 9.22 |
  | BM_StringKey/3/0 (µs per 48 samples) | 23.18 / 23.45 | 21.60 / 22.02 | 21.75 / 21.96 | 21.10 / 21.81 |
  | BM_ModalBank<float>/96/3 (ns) | 74 / 76 | | 63 / 64 | 62 / 63 |

  In the last run c478d06 read 36.86 / 37.55 (dashpot), 18.82 / 18.90 (fallback), 33.38 / 34.43
  (pedal down), 31.55 / 32.32 (hybrid), 15.69 / 15.83 (PianoScaleCluster), 15.88 / 16.30
  (PianoScaleTwoAxis): the summary table above is that run. BM_ModalBank<float>/96/4 is unchanged
  (71 / 73 → 71 / 74 ns at the kernel commit). Between the kernel commit and the records, the runs
  without a dashpot read 1-2% slower although they compile to the same instructions: the 8bdf4f3
  build with only an unused block of the records' size carved at the same place in the layout
  reads the same (aligned builds, 10 rounds: BM_PianoScaleCluster 15.96 → 16.29 with the block,
  16.29 at 54adfc1; BM_PianoScaleTwoAxis 16.37 → 16.69, 16.72; BM_DamperStrings/0 16.26 → 16.62,
  16.66), so it is where the arena puts the cluster's arrays after the layout; the effort rows'
  clearing then won it back. A pedal event (BM_DamperRelease/0) costs about 0.6 µs (3%) more than
  at c478d06, 3.5% of a 32-sample tick.
- **Open:**
  - **The cost (your decision, Q3):** dashpot 22.1, per-mode loss 18.3, hybrid 20.4, pedal down
    19.9 µs per sample (min), against 20.8 for a 48 kHz core. What is left of the gap (3.8 µs),
    roughly, from `sample` profiles of the typical scene and the fallback's at 54adfc1: the damped
    strings' free pass +1.9 µs (the engaged dashpots' free terms and the three-port hybrid terms),
    the run's dashpot efforts 1.1 µs, the three-port kernels +0.6 µs (one more weight column and
    three more multiply-adds per mode, inherent to a port), the rest small.
  - Not done: running a lifted damper's string without its damper port (a two-port kernel with
    four lanes, switched at ticks). The dynamics would stay exact (c = 0 adds exact zeros; the u sum
    differs at most in the sign of a zero, which no nonzero result sees), but the damper port's
    flows would go stale in runs while lifted (the per-bank path keeps them, the equivalence tests
    read them), and the re-engaging tick would recompute them with a dot product in the kernel's
    lane order. Estimated gain: a lifted damped string would cost what a two-port string does,
    about 0.2 µs pedal up (46 lifted strings) and 1.5 µs pedal down (354).
- **Renders:** none (no audio changes: the digests are c478d06's).

### Dampers: cluster.hpp clang-format clean, whole file (A3 review fix) — merged as 1c1b5e9

- **Defect** (from the A3 verification): A3's new `RunSlot::engaged` in `cluster.hpp` moved the
  trailing-comment alignment of the unchanged line above it, `RunSlot::ports`: the pinned
  clang-format (the 23.1.5 wheel of pyproject's dev group, `AlignTrailingComments`) wants
  `int ports = 1;    //`. CI's lint step runs that wheel with `--dry-run --Werror` on every tracked
  C++ file, whole, so it failed on that line (`cluster.hpp:1004` at 9ac79ac). A3 had checked only
  the lines it changed; Homebrew clang-format 23.1.6 flags the same line. The step was red before
  A3 too: A2's merge (c133816) left 87 violations, 24 in `cluster.hpp` and 63 in four files A3
  does not touch (Open); at efb37e1, just before that merge, it was clean. At 9ac79ac it reports
  88. The CI status table (at 328099d, M0-M2) and the M3 status line (green at ae2c25d) predate A2.
- **Fix** (c9f37f6, `cluster.hpp`): the file formatted whole with the pinned wheel, which clears
  A3's line and A2's 24 (lines over 110 columns broken, trailing comments and two pointer tables
  aligned). Whitespace only: with spaces, tabs and newlines removed the file is byte-identical to
  9ac79ac's, and `bench/bench_dampers.cpp` compiled with the dev preset's flags (-O2 -g -DNDEBUG)
  against either header gives a byte-identical `__text` section.
- **Regression guard** (c9f37f6, `tests/python/test_clang_format.py`): pytest runs CI's check, the
  same wheel (`clang_format.get_executable`) with `--dry-run --Werror` on the files
  `git ls-files '*.cpp' '*.hpp'` lists, whole, in 0.7 s. It fails on any violation outside a table
  of A2's four files with their counts at c8cc3ba; a count may only fall, and a file that is clean
  must leave the table.
- **Tests:** the guard alone, at 9ac79ac, fails on `cluster.hpp` lines 517, 1004 (A3's), 1038, ...,
  3060 (25 violations). With the fix it passes; with only `RunSlot::ports`' old alignment put back
  it fails on line 1005 alone; a lowered count, a clean file left in the table and a listed file
  dropped from it each fail. dev ctest 273/273; pytest 530 passed and 2 skipped; double 271/271;
  rtsan (Homebrew clang 23.1.6, `-DPM_WERROR=ON`, no warning) 271/271; asan (Homebrew clang
  23.1.6, ASan + UBSan, T4 at 300 scenes) 271/271 in 725 s. ruff check and ruff format --check
  pass. CI's clang-format step now reports 63 violations, all in the table's four files.
- **Benchmarks:** none; no DSP change (the object code above is unchanged).
- **Open:**
  - CI's lint job stays red on A2's 63 violations: `test_host_updates.cpp` 34,
    `bench_host_updates.cpp` 12, `host_update.hpp` 11, `test_realtime.cpp` 6. Formatting them is
    whitespace only (`uv run --only-group dev clang-format -i` on the four, then delete the test's
    table); say if you want it on this branch. m3/wire edits `test_realtime.cpp` too;
    `git merge-file` merges its version with the formatted one without a conflict.
  - The guard runs CI's lint check in `uv run pytest`, which CLAUDE.md runs before every commit.
    Say if you would rather keep it in CI's lint job only (then delete the test).

### Dampers: the test harness under -Wfunction-effects (A3 review fix) — merged as 1c1b5e9

- **Defect** (from the A3 verification): `tests/cpp/test_dampers.cpp` did not compile with `-Werror`
  under clang 20 or later. Its `MiniPiano` is a `ControlSink`, so its callbacks run inside
  `ControlLayer::process` (PM_NONBLOCKING), but `render()` appended to two `std::vector`s (the
  board's output per sample, c per tick) and `on_throw()` to a third (`lift_times`, never read).
  `-Wfunction-effects` reported 6 diagnostics (`render` and `on_throw`, float and double, at
  `control_layer.hpp` lines 173, 201 and 438), so every `-Werror` build of the tests stopped at this
  file with `test_dampers_NOT_BUILT`: CI's rtsan job (clang 20, `-DPM_WERROR=ON`) and
  `scripts/ci_local.sh` rtsan and apple. A3's runs (dev, double, asan) had no `-Werror` and printed
  them as warnings. The core damper code was not at fault (test_dampers_rt passes under
  RealtimeSanitizer).
- **Fix** (6d97456, `test_dampers.cpp`): the three callbacks are PM_NONBLOCKING and write into
  `Trace`s, storage sized up front ($2^{18}$ samples, 5.46 s at 48 kHz, and one entry per tick) and
  written through a raw pointer, as `pmtest::Recorder` does; a write past the end sets a flag, and
  `play()` requires that none was set. `lift_times` is gone.
- **Regression guard** (6d97456, `tests/cpp/CMakeLists.txt`): every test in `tests/cpp` compiles with
  `-Werror=function-effects` where the compiler has the flag, whatever `PM_WERROR` says, so a plain
  dev build stops, as CI's rtsan job would, at a sink, hook or callback that a test hands to
  PM_NONBLOCKING code and that is not nonblocking. Nothing changes for the core, the benchmarks, the
  bindings or the plugin, nor for GCC, MSVC or clang before 20.
- **Tests:** with the guard alone, at fd40de0, `cmake --build --preset dev` fails on the 6 errors and
  `ctest --preset dev` reports `test_dampers_NOT_BUILT` (262 of 263 pass). With the fix: dev 273/273
  and pytest 529 passed and 2 skipped; rtsan (Homebrew clang 23, `-DPM_WERROR=ON`, a fresh tree)
  271/271; apple (the dev preset with `-DPM_WERROR=ON`, Apple clang 21, a fresh tree) 273/273; asan
  (Homebrew clang 23, ASan + UBSan, T4 at 300 scenes, a fresh tree) 271/271 in 760 s; double
  271/271. Each of these builds compiled all 22 test sources under the guard without a warning,
  and Homebrew GCC 16 compiles `test_dampers.cpp` at -O2 with the project's warnings and `-Werror`
  (a GCC tree gets no function-effects flag). test_dampers' numbers are unchanged: T3 at most
  $6.8\cdot10^{-16}$ over 15 360 steps (1440 follow checks), ramps 100.27, 54.94 and 30.27 ms, T9
  as in the entry below.
- **Benchmarks:** none; no DSP change.
- **Open:** the guard makes one warning an error in plain dev builds of the tests. Say if you would
  rather keep `-Wfunction-effects` under `PM_WERROR` only (then revert the guard, keep the fix).

### Dampers in the cluster (ADR-0002 step A3) — merged as 1c1b5e9

Merge notes. The three review rounds' probes joined the suite as `test_dampers_review_r1`
to `_r3` (0794a3c). Round 3's last two probes fail on the merged code and go to a follow-up
with the cost work: a value that `update_string_impedances` stages overrides a damper hook
pending for the same string, and `DamperDriver` does not re-stage a change that
`prepare()` dropped. Decided by the user on 2026-12-06: physical dampers on every damped key, whatever they cost
(accuracy and flexibility, no idealized assumption); the fallback comparison is dropped and the
work goes into making the dashpot faster. DESIGN.md's damper, tier and T9 text now say so. The warping
compensation stays on by default: the user confirmed it on 2026-12-06. CI: the lint job is clean again (70b1435) and the
rtsan jobs' clang-20 crash, from `extern template` in fdn_tail.hpp, is removed (21fd6de).

**The cost decision comes back to you (Q3).** The dashpot breaks the budget: on a typical-playing
scene of the real piano strings (18 600 modes, every string awake, pedal up, 8 keys held) it costs
36.1 µs per sample against 18.5 µs for the per-mode loss fallback on the same scene, +17.6 µs or
85% of a 48 kHz core (20.8 µs). Q3's estimate was +1.5 to +4.7 µs; the difference is the
layout's kernels: a damper port makes a string's third bank port, and a 3-port string runs the
two-pass form at about twice the 2-port fused kernel's cost per mode, engaged or not. The hybrid of
your Q3 answer (the dashpot below C4, the per-mode loss from C4 up) costs 31.0 µs. Nothing is
switched; the options are listed under Open.

- **Built:**
  - A generic dashpot on a resonator's interior port (`cb_string.hpp`, B15): $e_d = -c\bar f_d$,
    eliminated inside the string's hybrid relation with $g = \frac{c/2}{1 + cY_{dd}/2}$ (derived from
    ADR-0001 3.3; the derivation is in the header comment): $Z_s' = Z_s + gG_d^2$,
    $G_i' = G_i - gG_dY_{di}$, $Y_{ij}' = Y_{ij} - gY_{id}Y_{dj}$, $R_0' = R_0 - gG_d(f_d + \tilde f_d)$,
    $\tilde f_i' = \tilde f_i - gY_{id}(f_d + \tilde f_d)$, with $G_d' = 0$ (the dashpot's effort enters
    $\bar R$ only through the eliminated terms). `CBString::set_dashpot(c)` recomputes $Z'$, $G'$ in
    O(ports) without touching the bank; `CBString::Y(i, j)` is $Y'$. Skipped while $c = 0$. The
    Cluster reads $Y'$ in `Yc`, computes $e_d$ before each string's reaction (`dashpot_effort`),
    books $Tc\bar f_d^2$ as `ClusterAudit::damper_dissipated` (part of `dissipated`), refuses a solver
    port on a dashpot's port at `prepare()`, and dispatches each layout run on whether it holds an
    engaged dashpot, so runs without one read no dashpot state.
  - The damper wiring as data (`assemblies/dampers.hpp`, `src/dampers.cpp`): the placeholder table
    (`DamperKeySpec`, `default_piano_damper`: position 0.12 L at A0 to 0.14 L at F6, felt width
    0.015 m, damped $T_{60}$ 0.5 s at A0 to 0.1 s at F6, no damper from F#6), `damper_c_for_t60` (c
    such that partial 1's per-mode reading decays at $\ln 1000/T_{60}$, the review's formula with the
    span-averaged weight), `configure_damper` (span-averaged weights, `set_span_port` in
    `string_modes.hpp`, and the warping compensation below), and `DamperDriver`: damper d acts on a
    list of (string, $c_\text{full}$); a `ControlFrame`'s engagement e gives $c = e\,c_\text{full}$,
    staged per control tick through the host update service's commit hook (Tier B: the hook sets the
    dashpot, so $Z_s$, $G$ and $Y$ change together at the update); `lift_now` applies a note-on's
    lift at the note-on sample (B5). The driver compares each frame with its own state, not
    `ControlFrame::changed`, so a lift between two equal frames is undone. It owns the cluster's
    commit hook while attached.
  - **Warping compensation (a design addition for you to confirm).** The trapezoidal rule leaves a
    loss coupled through a port scaled by $1/(1 + (T\Omega/2)^2)$ at a partial's mapped frequency
    $\Omega$; the pole-matched modes undo this for their own loss, nothing undoes it for the
    dashpot's. With the plain span weights the table's upper treble partials decay up to 2.9 times
    too slowly (T60 errors up to 187% for partials 1-12 at C6, worse than the per-mode loss's 0.5%
    there). `configure_damper` therefore scales the damper port's weights by
    $\sqrt{1 + (T\Omega_n/2)^2}$ (`warp_compensate_port`, the per-mode loss fallback's
    $(1 + (T\Omega_n/2)^2)$ in weight form; `DamperKeySpec::compensate_warping`, default true). The
    port's flow is then no physical velocity; nothing else reads it. Passivity and the energy audit
    are unchanged (still $e_d = -c\bar f_d$ on a port).
  - Staging rules, settled (A2's open item): a staged hook is never dropped, and the request made
    last decides $Z$. A value staged after `stage_string_update` keeps the hook, which runs first,
    and replaces its $Z$; `stage_string_update` after a value drops the value; repeated hooks run
    once; repeated values keep the last (`Cluster::set_string_impedance`'s comment).
  - Small additions: `ModalBank::Y0_row` and `ModalBank::stiffness`; `span_averaged_weight`.
- **Tests** (`tests/cpp/test_dampers.cpp`, `test_dampers_rt.cpp`, `eig_util.hpp`; ctest 273/273 in
  the dev preset, 271/271 in the double preset (the same T9 preview in float and double); the asan
  preset (address and undefined) passes test_dampers, test_dampers_rt, test_cluster,
  test_host_updates, test_host_updates_review and test_string_layout; pytest 529 passed and 2
  skipped; clang-format and clang-tidy (Homebrew LLVM) clean on the lines A3 changed):
  - The elimination against a monolithic solve: a C3 string (hammer and damper ports) on a board
    row, a hammer joined to its hammer port by a spring-damper, a known effort on the hammer port
    each step; the reference steps the same components by one dense solve of the step's coupling
    (the string bank's map, the boundary equation of ADR-0001 3.2, the dashpot's law, the host row
    and the spring-damper's law: no hybrid relation, no elimination). At c = 0, $c_\text{full}$
    (1.40 kg/s) and $12c_\text{full}$, per bank and in a layout run: per step from the same state at
    most $8.1\cdot10^{-15}$ (relative), 600 free steps at most $1.04\cdot10^{-12}$, T3 at most
    $6.9\cdot10^{-16}$, prediction error below $10^{-12}$, damper dissipation $\ge 0$ every step.
  - Passivity: $Z' \ge Z$ and $0 \le g \le c/2$ over 1200 draws (keys A0-F6, positions 0.08-0.38 L,
    c from $10^{-3}$ to $10^4$ kg/s); c = 0 restores $Z$ bit for bit.
  - The table's damped decay against the exact complex eigenvalues of the damped string (the
    implementation's one-step map from unit states, its eigenvalues by an EISPACK-style QR; the
    continuous $M\ddot q + (C + c\,ww^\mathsf T)\dot q + Kq = 0$ by the same QR). The
    implementation's poles equal the trapezoidal rule's prediction on the pole-matched modes plus
    the dashpot to $1.4\cdot10^{-14}$. Errors against the exact damped string (worst of partials
    1-12; all partials):

    | note | c [kg/s] | c/Z0 | exact $T_{60,1}$ [s] | default damper: $T_{60}$, cent (1-12); $T_{60}$ (all) | plain span weights: $T_{60}$, cent; $T_{60}$ (all) | per-mode loss: $T_{60}$, cent |
    | --- | --- | --- | --- | --- | --- | --- |
    | 21 (A0) | 29.677 | 1.81 | 0.595 | 0.156%, 0.653; 0.676% | 0.387%, 1.012; 4.409% | 347.0%, 199.5 |
    | 24 (C1) | 22.275 | 1.62 | 0.534 | 0.142%, 0.594; 0.822% | 0.450%, 0.998; 6.740% | 238.3%, 189.1 |
    | 27 (D#1) | 16.652 | 1.44 | 0.483 | 0.189%, 0.543; 0.947% | 0.569%, 0.948; 10.236% | 155.5%, 167.8 |
    | 30 (F#1) | 12.390 | 1.28 | 0.439 | 0.212%, 0.418; 1.022% | 0.624%, 0.743; 15.165% | 92.6%, 130.1 |
    | 33 (A1) | 9.170 | 1.14 | 0.402 | 0.171%, 0.283; 1.087% | 0.621%, 0.506; 22.861% | 56.1%, 91.0 |
    | 36 (C2) | 6.743 | 1.02 | 0.369 | 0.133%, 0.214; 1.128% | 0.662%, 0.380; 35.254% | 36.8%, 63.0 |
    | 40 (E2) | 4.564 | 0.87 | 0.331 | 0.118%, 0.171; 1.047% | 0.803%, 0.299; 65.523% | 22.8%, 39.8 |
    | 43 (G2) | 1.692 | 0.78 | 0.306 | 0.129%, 0.151; 0.879% | 0.980%, 0.253; 132.099% | 16.2%, 31.3 |
    | 48 (C3) | 1.401 | 0.64 | 0.269 | 0.137%, 0.136; 0.884% | 1.471%, 0.234; 153.602% | 10.0%, 21.3 |
    | 52 (E3) | 1.209 | 0.55 | 0.243 | 0.141%, 0.121; 0.717% | 2.122%, 0.206; 126.039% | 6.8%, 15.6 |
    | 55 (G3) | 1.082 | 0.49 | 0.226 | 0.146%, 0.113; 0.640% | 2.865%, 0.199; 121.970% | 5.2%, 12.3 |
    | 60 (C4) | 0.897 | 0.41 | 0.200 | 0.160%, 0.108; 0.536% | 4.905%, 0.192; 149.592% | 3.3%, 8.3 |
    | 64 (E4) | 0.729 | 0.35 | 0.182 | 0.164%, 0.099; 0.402% | 7.835%, 0.178; 159.413% | 2.2%, 6.0 |
    | 67 (G4) | 0.623 | 0.31 | 0.169 | 0.159%, 0.089; 0.334% | 11.381%, 0.163; 117.436% | 1.6%, 4.7 |
    | 72 (C5) | 0.479 | 0.26 | 0.150 | 0.153%, 0.079; 0.237% | 22.397%, 0.191; 101.578% | 1.2%, 3.0 |
    | 76 (E5) | 0.401 | 0.22 | 0.136 | 0.146%, 0.073; 0.166% | 41.466%, 0.183; 169.471% | 0.9%, 2.1 |
    | 80 (G#5) | 0.336 | 0.19 | 0.124 | 0.127%, 0.066; 0.131% | 84.482%, 0.135; 98.334% | 0.7%, 1.5 |
    | 84 (C6) | 0.282 | 0.16 | 0.113 | 0.106%, 0.065; 0.106% | 187.259%, 0.123; 187.259% | 0.5%, 1.0 |
    | 89 (F6) | 0.224 | 0.14 | 0.100 | 0.058%, 0.052; 0.058% | 164.633%, 0.137; 164.633% | 0.3%, 0.6 |

    The default damper is within 0.21% in $T_{60}$ and 0.65 cent on partials 1-12 of every row and
    within 1.13% on every partial; the per-mode loss is off by up to 347% and 200 cents (A0), the
    numbers Q3 quotes (with span weights instead of point weights). The exact damped string's
    partial 1 does not decay at the table's $T_{60}$ in the bass (A0: 0.595 s for 0.5 s): c comes
    from the per-mode reading, as Q3's table defined it (Open).
  - Staging rules: hook then value (the hook runs, the value replaces its Z: A2 dropped the hook),
    value then hook, repeated hooks and values, hook-value-hook; a hook with its own Z as a later
    value keeps T3 at $<10^{-14}$ and books no parametric work.
  - The wiring with the `ControlLayer` on four keys (33, 48, 60, and 96 without a damper; strings
    with hammer and damper ports on a small board, felt contacts): over 15 360 audited steps of a
    scripted performance (strikes off the tick grid, releases at release velocities 0-127,
    half-pedal sweeps, the sostenuto, a restrike) T3 is at most $6.8\cdot10^{-16}$, every update books
    exactly 0 parametric work, each note-on lift lands at its note-on sample and leaves the stored
    energy bit for bit, after every tick each string's c is exactly engagement × $c_\text{full}$
    (1440 checks), and every tick update lands on a multiple of 32 of the absolute counter.
  - Block-size invariance: blocks of 1, 7, 32, 128, 1024 and a mixed split give bit-identical
    output (float build).
  - Release ramps (B11): release velocity 0, 64, 127 give 100.0, 54.5 and 30.0 ms; c per tick is
    $c_\text{full}\,\mathrm{smoothstep}((t - t_\text{off})/\text{ramp})$ within $7.9\cdot10^{-17}c_\text{full}$
    and the damper is fully down at the first tick past the ramp (100.27, 54.94, 30.27 ms).
  - Half-pedal and sostenuto: c = (1 − lift(p)) $c_\text{full}$ for CC64 0-127 (bite 0.5, width
    0.25); the mechanical sostenuto holds the key down at its press and not a later key, and with
    the sustain down at its press it catches every damper where `keys_down` catches only the key's.
  - T5 (`test_dampers_rt`): ticks, note-on lifts, ramps and pedals on a layout run and a per-bank
    string: 0 allocations.
  - T9 preview (two strings on the M2 lumped board: C3 held without a hammer or damped, C4 struck;
    the real T9 is A7's): held C3 −9.2 dB re C4 at velocities 112 and 127
    (held half: within 40 dB); with the table's C3 damper (T60 0.264 s, c = 1.40 kg/s) the damped
    C3 is 25.0 dB below the held run (criterion 20 dB: passes) but its partial 2 only 25.9 dB
    (criterion 30 dB: **misses by 4.1 dB**); with a 0.1 s damper 30.3 and 33.8 dB (both pass). Q4's
    thresholds are re-measured at A7 with this damper; this preview says the placeholder table's C3
    damper may be too weak for the partial-2 criterion, or the criterion too strict for it.
- **Benchmarks** (`bench/bench_dampers.cpp`, M2 Pro, Release, interleaved with c8cc3ba where the
  benchmark exists there; min / median of 15 repetitions, µs per sample unless stated):
  - The string kernel (`BM_DamperStrings`, 230 strings × 2 polarizations of 48 modes, one layout
    run, 16 rows): no damper port (2 ports, the fused kernel; the scene of c8cc3ba's
    `BM_PianoScaleCluster<float>/230/48`, 15.23 / 15.64 there) 15.53 / 15.98; a damper port with the
    dashpot lifted (3 ports, two-pass) 29.32 / 30.06; engaged 32.89 / 34.19. The damper port alone
    costs +89% (two passes over the modes instead of one); the engaged dashpot's per-string terms
    +3.6 µs more (about 7.8 ns per string).
  - Typical playing (`BM_DamperTypical`: the real piano strings, 468 strings and 18 600 modes, on a
    32-row, 300-mode board; pedal up, 8 keys held; every string awake): dashpot 36.10 / 37.26
    (308 dashpots engaged); per-mode loss 18.50 / 19.21; dashpot with every damper lifted 32.87 /
    34.25; hybrid (dashpot below C4) 30.95 / 31.89.
  - A pedal event on those strings (`BM_DamperRelease`, µs per event: 354 strings, 26 rows, a
    refactor every third event under the default 64-update rule): dashpot 22.16 / 22.49 (3.4% of a
    32-sample tick at 48 kHz); per-mode loss 127.1 / 130.6 (19%); hybrid 44.42 / 45.56.
  - Unchanged paths (before → after): `BM_PianoScaleCluster<float>/230/48` 15.23 / 15.64 → 15.24 /
    15.54; `BM_PianoScaleTwoAxis<float>/230/48/1500` 15.62 / 16.15 → 15.59 / 15.80;
    `BM_StringKey/1/0` 9.47 / 9.67 → 9.32 / 9.54 (µs per 48-sample block); `BM_PedalLift<float>/0`
    6.88 / 7.07 → 6.91 / 7.10 (µs per event). At the first commit `BM_StringKey/3/0` (per-bank
    strings) read 22.49 / 23.06 → 22.78 / 23.52.
- **Open:**
  - **The cost (your decision, Q3).** Measured: dashpot 36.1, per-mode loss 18.5, hybrid
    (dashpot below C4) 31.0, dashpot with every damper lifted 32.9 µs per sample. Options, none
    done: (a) the per-mode loss everywhere (no per-sample cost; the bass errors of the table above;
    each pedal event 127 µs instead of 22, since every damped string's modes are designed again
    and its bank re-prepared: about 20% of a 32-sample tick while a release ramps); (b) the hybrid;
    (c) cut the dashpot's cost: skip the damper port while its damper is lifted (the string runs the
    2-port fused kernel; saves about 14 µs per sample with the pedal down, nothing with it
    up), a fused one-pass 3-port kernel (the layout found two passes faster at 3-4 ports; worth
    another try with a specialised damper port), and the dashpot's per-string terms in the layout's
    records (about 7.8 ns per engaged string per sample now, scattered in the CBString objects).
    Sleep (A4) does not help while anything sounds (Q2's strict gate).
  - The warping compensation (above): confirmed by the user on 2026-12-06; it stays on by
    default.
  - c comes from the per-mode reading of partial 1 (Q3's table): the damped string's partial 1
    decays more slowly than the table's $T_{60}$ in the bass (0.595 s for 0.5 s at A0, 0.269 s for
    0.264 s at C3; exact from F6 down to about C4). Calibrating c on the exact eigenvalues is a table
    computation for M10.
  - Both polarizations of a key take the same c (placeholder); the piano builder (A5) wires them.
  - `lift_now` applies every staged change with the lift (between ticks nothing is staged in normal
    use). The driver owns the cluster's commit hook: M4's tension needs a dispatcher (the benchmark's
    `Scene::commit` is one).
- **Renders:** none; A7 renders the piano.

### Host update service: commits that change G but not Z (A2 review fixes) — merged as c133816

- **Defects** (from the A2 verification; one root cause):
  - A commit that changes a string's $G$ (and its interior $Y_0$) but not $Z_s$ left the junction
    coupling stale. The service marked a host block changed only when one of its rows' $Z_H$
    changed, and beyond that counted only the committed string's own ports as affected. But Yc's
    entries between a string's ports and every port of its block are
    $G_s w\,(\mathcal MY_H)\,w' G_{s'}$ (ADR-0001 3.5), so a new $G_s$ changes all of them. A moved
    strike point (DESIGN.md Tier B: the interior weights and $\psi$) does exactly this, through
    the commit hook or through `update_string_impedances`. With a junction on the block, the
    moved string's contacts kept stale $W_c$ and $K_c$, which the solve reads every sample: T3
    failed and the run left prepare()'s. A regression: at e9d7c69, `update_string_impedances`
    rebuilt the effective admittance, the junction factor and every contact matrix.
  - Without a junction, the same commit left the rows of the block's other contacts marked up to
    date, so `contact_b` returned a stale stored entry between an open contact on the moved
    string and an in-contact neighbour. The forces were unaffected (a contact's row is stored
    once it can close), but the open contact's reported `ContactState` (`free_increment`,
    `active`, documented to reproduce the force through `solve_contact`) differed from an eager
    refresh's.
- **Fix** (5a45260; `cluster.hpp`, `update_host_blocks`): a host block with a committed string is
  marked changed for the solver blocks whether or not a $Z_H$ changed. Every port of the block is
  then affected, which restores the invariant `refresh_solver_blocks` and `contact_b` rely on (now
  stated in their comments): both ports of an entry Yc(p, q) that changed are affected. A junction
  on the block refactors and $W$, $K$ are rebuilt; the block's contacts refresh their diagonals,
  the active ones their rows, and the other rows go stale. The dampers, the lift and tension
  change $Z_s$, so their blocks were marked anyway and their cost is unchanged. The cost falls on
  commits that change no $Z_H$: a strike-point move now refreshes what a damper move refreshes,
  and so does a commit that changes nothing (a damper staged to the state it has; 23 of the T3
  test's 48 updates).
- **Tests** (`tests/cpp/test_host_updates.cpp`, `[strike]`; ctest 212/212 in the dev preset,
  pytest 318 passed and 2 skipped; the double preset 210/210, rtsan 210/210 and asan 210/210
  with Homebrew LLVM, T4 at 300 scenes as the preset runs it):
  - "a moved strike point refreshes the solver blocks as prepare() does": strings 5 to
    $x = 0.5$, 0 to 0.21, 4 to 0.37 (with contacts) and 11 to 0.3 (none; on the junction's row),
    each through the hook and through `update_string_impedances`, with and without the plate's
    spring-damper on board row 5. $Z_s$ stays the same bit for bit and no row changes; then
    hammer $s/2$ strikes at 4 m/s, the moved string's contact closing first or last. At ba3b61e,
    with the junction: T3 $5.26\cdot10^{-8}$, $5.63\cdot10^{-11}$ and $2.41\cdot10^{-12}$, the run
    leaving prepare()'s at step 4, 10 and 10 (max $|\Delta F|$ $2.3\cdot10^{-4}$ N). Now all 16
    runs equal prepare()'s bit for bit over 4000 steps, T3 $\le 9.4\cdot10^{-16}$.
  - "the reported contact state after strike-point moves equals an eager refresh's": 13 random
    moves over 9000 steps with strikes in between, no junction, every field of `ContactState`
    against `refresh_contact_blocks` after each update: 1559 differing reports at ba3b61e (the
    first at step 46; the forces equal), 0 now; the Z-change control 0 at both.
  - The T3 test now expects the junction to refactor at every update (each commits a board
    string); 23 of its 48 updates change no row.
  - The verifier's adversarial tests (not committed) pass: `update_string_impedances` against
    prepare() T3 $7.56\cdot10^{-16}$ both, no differing step; its five G-only variants
    $\le 1.0\cdot10^{-15}$; reported-state differences 0; its host-table and layout-run checks
    unchanged.
- **Benchmarks** (`bench/bench_host_updates.cpp`, M2 Pro, Release; before = ba3b61e with the same
  benchmark file, interleaved, min / median of 10): the new `BM_StrikeMove<float>/contacts` moves
  one vertical string's strike point through the hook (the string's re-prepare timed), applied at
  once: with the contacts 0.72 / 0.75 → 2.82 / 2.84 µs (the 159 contacts on the board's block
  refresh their diagonals; before, only the moved string's did), without 0.217 / 0.225 → 0.216 /
  0.220 µs. Unchanged within noise: `BM_HostUpdateCompat<float>/1` 3.50 / 3.62 → 3.48 / 3.49 µs
  and `/0` 0.785 / 0.804 → 0.776 / 0.787 µs; `BM_PedalLift<float>/1` 9.70 / 10.10 → 9.73 /
  9.99 µs and `/0` 6.92 / 7.21 → 6.92 / 7.14 µs; `BM_PedalLiftCompat<float>/1` 10.79 / 11.03 →
  10.78 / 10.98 µs; `BM_HostUpdateRows<float>/32/1/1` 0.198 / 0.207 → 0.197 / 0.199 µs; per
  sample, `BM_StringKey/1/0` 9.56 / 9.80 → 9.50 / 9.88 µs.
- **Open:**
  - A commit that changes $G$ but no $Z_H$ could keep the diagonals of the block's other
    contacts: only their entries with the moved string's contacts change, so marking their rows
    stale would do (near the 0.72 µs measured before the fix, instead of 2.8 µs, per
    strike-point move at piano scale). Not done: the refresh runs once per update however many
    strings it commits (strike position is Tier B, so an automated offset moves every key at a
    tick), 2.8 µs is 0.4% of a 32-sample tick at 48 kHz, and one rule for every commit is
    simpler to verify.
  - `HostScale` in `bench_host_updates.cpp` registers a hammer port per contact, so its 318-port
    capacity holds 159 contacts, not the 230 its comment and the A2 entry below state; the A2
    numbers "with the contacts" are for 159 contacts.
- **Renders:** none. The per-sample arithmetic is unchanged; only commits that change $G$ but no
  $Z_H$, which no current client makes, behave differently.

### Host update service (ADR-0002 step A2) — merged as c133816

Merge notes: the second review round's tests joined the suite as `test_host_updates_review`
and `test_host_updates_rt` (41afa84). Open for step A3, from that round: a value staged for
a string after its hook, before the update, silently drops the hook (A3 settles the
semantics, since its dampers use both); `set_string_impedance` alone is not
energy-consistent (a +50% $Z_s$ breaks T3 at $6.45\cdot10^{-8}$), so dampers go through the
hook; and `BM_PedalLift` disables the 64-update refresh, while under the default rule a
30-row pedal event at $H = 32$ refactors the block every third event (about 38 µs).

- **Built** (`core/include/pm/junctions/cluster.hpp`, new `host_update.hpp`):
  - The service (3.7). `set_string_impedance(s, Z)` stages a new $Z_s$ (A3's dampers);
    `stage_string_update(s)` stages a change of the string's constants made by a commit hook
    at the update (`set_string_commit_hook`; the hook re-prepares the string, then $Z_s$ is
    read from it). Staged changes apply at the next control tick, the start of the first step
    whose `sample_time()` (a new absolute sample counter, `set_sample_time` aligns it with an
    engine's) is a multiple of `kControlPeriod`, or at once through `apply_host_updates()`
    (B5's lift at the note-on sample). An update commits the staged strings in string order,
    recomputes each touched row's $Z_H$ from its member list in string order (bit-identical
    to `build_hosts`' sum, so nothing drifts), and updates $\mathcal MY_H$ per changed row;
    $\mathcal M = I - (\mathcal MY_H)Z_H$ follows (it is never stored). `update_string_impedances`
    keeps its contract through the service; `last_host_update()` reports what an update did.
  - Paths (`host_update.hpp`): Sherman-Morrison per row; one Woodbury update through the
    $LDL^T$ factor of the capacitance matrix in row order (its pivots are the sequential
    denominators, so the same small-pivot test applies); the block refactor. Both incremental
    kernels end in one symmetric downdate on commuting products, so $\mathcal MY_H$ stays
    symmetric to the bit. Per-block update counts and minimum pivots. A block refactors when
    it would pass 64 updates or a denominator falls below $10^{-3}$; every block is built
    again when a row changes class or a host bank's table changed (as `refresh_hosts`).
  - Cost model (`host_update_costs`, fits to the timings below): rank-one
    $k(0.12n^2 + 17)$ ns, Woodbury $0.12n^2k + 0.22(nk^2 + k^3) + 60$ ns, refactor
    $1.25n^3 + 1000$ ns. **Measured crossover: none up to $k = n = 32$.** Woodbury's last pass
    does the $n^2k$ multiply-adds of $k$ Sherman-Morrison passes, which are vectorized on a
    block in L1, and adds $O(nk^2 + k^3)$; the refactor's $n^3$ stays above $n^2k$. So the
    choice is rank-one throughout; the other paths stay selectable (`set_host_update_method`,
    a testing aid) for larger blocks.
  - Member lists per host row (CSR, string order; `host_row_members`), built by `build_hosts`.
  - Solver blocks, refreshed once per update and incrementally. The effective admittance is
    no longer stored: `Yc` evaluates an entry from $\mathcal MY_H$ on demand with the old
    stored matrix's arithmetic (ADR-0001 3.5), which also drops $P^2$ doubles (0.8 MB at 318
    ports). Contact Schur rows carry a validity flag: an update refreshes the diagonals of the
    contacts whose entries changed and the rows of the active ones (in contact, or with a force
    at the last step); the other rows go stale, `contact_b` evaluates their entries on demand
    (the same numbers), and `solve_contacts` stores the row of a contact that can close. A
    junction on a changed row or string refactors the junctions and rebuilds $W$, $K$ only. No
    update is $O(P^2)$ or $O(C^2)$. `contact_increment` and `joint_residual` skip zero forces
    (the same numbers up to the sign of a zero sum), so stale rows of open contacts are not read.
  - Energy (3.6): with `Audit`, the commit's stored-energy change is booked as
    `ClusterAudit::parametric_work`, and $E(k+1) - E(k) = W_\text{ext} - D + W_p$. A change of
    $Z_s$ moves no stored-energy constant and touches no state, so it books exactly 0.
- **Tests** (`tests/cpp/test_host_updates.cpp`; ctest 210/210, pytest 318 passed and 2
  skipped; the double preset's cluster, bridge, contact, realtime and host tests pass):
  - 1001 row updates at $H = 32$ (increases and decreases, ticks of 1-6 strings) against a
    rebuild: $3.67\cdot10^{-15}$ relative (3.7: $2.3\cdot10^{-15}$); $Z_H$ equal to the
    rebuild's bit for bit. $10^4$ toggles without refresh: random strings
    $9.91\cdot10^{-15}$ (3.7: $\le 1.1\cdot10^{-14}$), one row toggled $10^4$ times
    $5.62\cdot10^{-14}$; smallest denominator 0.975.
  - Woodbury and the refactor against Sherman-Morrison, $k$ = 1-32 rows: $1.87\cdot10^{-16}$
    and $2.34\cdot10^{-15}$; staging order within an update changes nothing.
  - Refresh rules: the 65th update refactors and restarts the count; a tick whose $k$ rows
    would pass 64 refactors; $Z$ from $10^7$ to 3.8 kg/s gives a denominator of
    $5.6\cdot10^{-5}$ and a refactor; both refactors equal a rebuild bit for bit.
  - Member lists against a scan on two hosts with unattached, weight-0 and junction-only rows.
  - T3 over 12 000 steps with 48 tick updates of a per-mode loss damper (fixed mass and mapped
    stiffness: the fallback of Q3), note-on lifts applied at once, three hammers and a junction
    on a host row: worst $1.03\cdot10^{-15}$, every update booking exactly 0. $K_{bb}$ changes
    through the hook (as tension would) book $4.3\cdot10^{-7}$ J and keep T3 at
    $6.3\cdot10^{-16}$. The mutant, a lone $Z_s$ change of +50%: $6.45\cdot10^{-8}$.
  - The incremental contact refresh against an eager rebuild of every contact block, with and
    without a junction: identical bit for bit over 8000 steps (220 stale rows evaluated).
  - Block sizes 1, 7, 32, 128, 1024 and a random split: bit-identical; with the counter
    started at 1005, updates land at absolute multiples of 32 (the first at 1024).
  - T5 (`test_realtime.cpp`): every path, ticks inside `step()`, a lift at an event sample, a
    junction on a host row, a hammer in contact: 0 allocations.
- **Benchmarks** (`bench/bench_host_updates.cpp`, M2 Pro, Release; the piano-scale bridge:
  synthetic board, 16 or 32 rows, 230 strings, optionally 88 hammers with 230 contacts; before
  = e9d7c69 with the same benchmark file, interleaved, min / median):
  - One string through `update_string_impedances`: 156.7 / 162.6 µs → 3.47 / 3.67 µs with
    the contacts, 1.00 / 1.03 → 0.78 / 0.82 µs without (both include about 0.3 µs of
    PauseTiming). The sustain pedal lifting every damper (362 strings on 30 of the 32 rows;
    the top segment carries only damper-less keys): 166.5 /
    172.7 → 10.9 / 11.2 µs with the contacts, 13.1 / 13.5 → 8.26 / 8.34 µs without; through
    `set_string_impedance`: 9.68 µs and 6.96 µs (`BM_PedalLift`), 1.5% of a 48 kHz tick.
  - One update: kernel 46 ns at $H = 16$ and 137 ns at $H = 32$ (3.7: 72-78 and 263-271 ns);
    through the service 96 and 198 ns. $k$ = 2/4/8 rows at $H = 32$: rank-one 0.29/0.57/1.14
    µs, Woodbury 0.35/0.77/1.80 µs (3.7: 1.0/2.3/6.3); $k = 32$: 5.76, 18.5 µs; the refactor
    38.1 µs; `BM_HostRebuild32` 40.3 → 40.8 µs.
  - Per sample: `BM_StringKey/1/0` 9.70 → 9.58 µs, `/3/0` 22.5 → 22.3 µs,
    `BM_PianoScaleTwoAxis<float>/230/48/1500` 16.03 → 15.85 µs (unchanged within noise);
    `BM_ContactFallback<float>` 24.34 → 24.86 µs (+2%: the zero-force branches and the
    validity check in the fallback's dense loops).
- **Open:**
  - A3's dashpot changes $Z_s$, $G$ and the interior $Y$ together; it must stage its $g$ at the
    same update ($Z_s$ alone is not physical: the mutant above). The commit hook does this for
    a caller that owns the string; a damper inside the cluster can extend the staged record.
  - Parametric work is measured only by audited updates (a release tick skips the two energy
    evaluations per string); M4's tension needs its own release-build booking in $W_k$.
  - Every update refreshes the diagonal of each affected contact (230 contacts: about 3 µs of
    the 3.5 µs single-string update), because the solver reads every diagonal each sample
    (`half_T_b`). A5's active-contact solve can narrow this to the active set, and drop the
    per-sample loops over all contacts that the skip-zero branches only shorten.
  - The audit's prediction check now evaluates $P^2$ entries on demand per audited step
    (slower audits at piano scale; release steps never run it).
  - A4's sleeping sums ($S_h$, $K_h$, $R_h$, $Z_{\text{err},h}$, 3.6) can use the member lists.
  - A1's open items on `update_string_impedances` (the $O(P^2)$ rebuild per update and the
    row scan) are resolved here.
- **Renders:** none; no audible change (the per-sample arithmetic gives the same numbers, up
  to the sign of a zero sum, and the test above pins the contact refresh bit for bit).

### Review fixes on `m3/wire` (round 4, second pass): the tilt rule at MIDI 63 and 35 — merged as 1b1c45e

The verification of the round-4 fixes found the corrected tilt rule wrong on two keys of the
stand-in. Each finding got a test that failed first, then the fix. No engine code changed:
`board_frame.hpp`'s comment and `test_wire`'s pair analysis (so no benchmark).

- **Corrected: the aftersound is the slower mode** (MIDI 63; 86f8952). The round-4 rule took
  the aftersound to be the horizontal-like eigenvector $(-\varepsilon, 1)$ on every key. At 63
  ($\varepsilon = 0.915 + 0.388i$, $|\varepsilon| = 0.99$) the vertical-like mode is the slower,
  7.9 s against 4.2 s, although $\mathrm{Re}(Y_{vv} - Y_{hh}) > 0$. So the aftersound there is
  $(1, \varepsilon)$, excited by $\cos\theta - \varepsilon\sin\theta$, and its louder tilt is
  $-\mathrm{Re}\,\varepsilon$'s, which is $\rho$'s sign. Engine: −0.86 dB for $+0.05$ against
  $-0.05$ at 6.0-6.5 s, T60 8.0 s (pair −0.85 dB, 7.89 s). The +0.87 dB (F) in the round-4
  table is the faster mode's. The rule now covers any mode $(x, y)$ in $(v, h)$: it is louder for
  the tilt of the sign of $-\mathrm{Re}(x\bar y)$. For the aftersound that is
  $\mathrm{Re}\,\varepsilon_h$'s sign where the horizontal-like mode $(-\varepsilon_h, 1)$ is the
  slower, and $-\mathrm{Re}\,\varepsilon_v$'s where the vertical-like one $(1, \varepsilon_v)$ is.
- **Corrected: each mode at its own frequency** (MIDI 35; 3edf3bd). The pair analysis put $Y$ at
  $f_1$ for both modes (first order). At 35 board mode 5 sits at 62.36 Hz (3.92 /s), 0.62 Hz
  above $f_1$ = 61.735 Hz, so $Y$ changes fast near $f_1$. There the first-order
  $\mathrm{Re}\,\varepsilon = +0.0058$ gives +0.62 dB, but the engine's aftersound is −0.59 dB
  (−0.592, −0.591 and −0.591 dB at 6, 10 and 15.5 s), at T60 17.9 s (the horizontal-like
  mode's). That resolves the round-4 open item. At 63 the engine goes −0.860, −0.850 and
  −0.849 dB at the same times, T60 7.90 s. The pair's modes are the roots of
  $\det((\omega - \omega_n)I - i c\,Y(\omega)) = 0$, with $Y$ at each mode's own complex
  frequency ($c = (T/L)(1 + Bn^2)$, $\omega_n = 2\pi f_n + i\sigma_n$; `test_wire`'s `pair_modes`
  solves it by Newton from the first-order roots). The horizontal-like mode then sits 0.072 Hz
  below $f_1$ with $\varepsilon_h = -0.0052 - 0.0722i$, and the pair gives −0.59 dB. The change
  also moves 74: the vertical-like mode is the slower there, 2.18 s against 2.15 s (first
  order: 1.96 against 2.22), too close for a distinct aftersound. The review's two-pole fit
  of the engine found the same two modes (−0.52 dB at 2.18 s, +0.59 dB at 2.15 s).

  The 11 keys where the aftersound's louder tilt is against $\rho$'s sign (pair at its own
  frequencies; one string at $f_1$, $h_f = \pm0.05$; the aftersound and the gaps for $+0.05$
  against $-0.05$; engine: `test_wire` (T) or the hidden `[wire-tilt-88]` (M)). Against the
  round-4 list, 35 is in and 63 and 74 are out:

  | MIDI | $f_1$ [Hz] | $\rho$ | T60: aftersound (prompt) | its $\varepsilon_h$ | pair [dB] | engine [dB] | first order [dB] |
  | --- | --- | --- | --- | --- | --- | --- | --- |
  | 35 | 61.74 | +0.845 | 17.84 s (4.12 s) | −0.0052 − 0.0722i | −0.59 | −0.59 (T), −0.63 (M) | +0.62 |
  | 40 | 82.41 | −0.425 | 13.61 s (3.73 s) | +0.0179 + 0.0902i | +1.47 | +1.39 (T), +1.44 (M) | +0.59 |
  | 43 | 98.00 | −0.024 | 17.75 s (15.31 s) | +0.1849 + 0.0285i | +4.95 | +3.74 (M, window at 20 s) | +4.95 |
  | 64 | 329.63 | −0.391 | 4.82 s (3.28 s) | +0.1255 + 0.1431i | +3.06 | +3.08 (M) | +3.12 |
  | 75 | 622.25 | −0.026 | 3.00 s (1.13 s) | +0.1956 − 0.2312i | +1.92 | +1.92 (T), +1.93 (M) | +1.99 |
  | 78 | 739.99 | −0.153 | 1.20 s (1.09 s) | +0.3212 − 0.1820i | +2.16 | +0.31 (M, see below) | +1.98 |
  | 81 | 880.00 | +0.411 | 2.12 s (1.51 s) | −0.2013 + 0.5281i | −0.57 | −0.60 (T), −0.57 (M) | −0.45 |
  | 83 | 987.77 | +0.072 | 2.32 s (1.24 s) | −0.0177 + 0.0277i | −4.60 | −4.62 (T), −4.60 (M) | −3.70 |
  | 84 | 1046.50 | +0.200 | 1.75 s (1.08 s) | −0.0129 + 0.0840i | −1.19 | −1.23 (M) | −0.45 |
  | 104 | 3322.44 | +0.001 | 0.55 s (0.25 s) | −0.000015 − 0.00074i | −0.005 | −0.004 (M) | −0.005 |
  | 105 | 3520.00 | +0.003 | 0.51 s (0.23 s) | −0.0000066 − 0.00069i | −0.002 | −0.001 (M) | −0.002 |

  The aftersound is the horizontal-like mode on all 11. The first-order pair gives the
  aftersound's louder tilt right on every key but 35 and 74, though not its size: on these 11
  it is up to 0.9 dB off (40, 83).
- **Tests** (ctest 275/275 with `-DPM_WERROR=ON`, pytest 534 passed and 2 skipped; the asan,
  rtsan and double jobs 273/273 each, rtsan with `-Werror`; clang-format clean):
  - Written first, against the documented rule. MIDI 63 in the engine case failed (sign
    −1 == 1, and 1.71 dB from the pair against a 1.5 dB tolerance), and the rule's premise
    (the horizontal-like mode the slower) held on 87 of 88 keys. After the first fix, MIDI 35 in
    the engine case for the slower mode, predicted to first order, failed: sign −1 == 1
    (engine −0.59 dB, pair +0.62), 1.21 < 0.3.
  - "the aftersound's louder tilt is the slower mode's at its own frequency; rho's sign misses
    11 keys" (`[wire][frame][sign]`, all 88 keys, replacing round 4's "Re eps's" case):
    - `mobility_at`, `discrete_mobility`'s closed form at a complex frequency, matches it on
      the real axis to $< 10^{-12}$, and Newton converges on 88 keys to two distinct roots.
    - The gap is the closed form to 1.1e-14 dB. The louder tilt is $-\mathrm{Re}(x\bar y)$'s on
      88 keys, and the $\varepsilon$ form of the rule holds on 88.
    - The aftersound's level against the prompt moves its way on 88 keys. The prompt itself
      moves the same way at 39 and 62, by at most 0.059 dB (its eigenvector is not orthogonal
      at its own frequency).
    - The vertical-like mode is the slower at 63 and 74, and $\rho$'s sign misses exactly the
      11 keys above.
    - The first-order pair's rule is exact and its prompt quieter on all 88 keys, and its T60s
      are `pair_analysis`'s. It gets the aftersound's louder tilt wrong at 35 and 74 only, and
      $\mathrm{Re}\,\varepsilon$ changes sign between $f_1$ and the mode's own frequency at 35
      only.
    - To first order, $\mathrm{Re}\,\varepsilon$ and $\rho$ differ on the round-4 12 keys, and
      the reactive product leads on each.
  - "where rho's sign misses the engine's aftersound follows the pair at its own frequency"
    (round 4's "where rho's sign and Re eps's differ ..."): 40, 75, 81 and 83 within 0.25 dB
    (1.5 before; the first-order pair was 0.92 dB off at 83).
  - "the engine's aftersound is the pair's slower mode at its own frequency (MIDI 63 and 35)":
    −0.86 / −0.59 dB against −0.85 / −0.59 (within 0.1 dB), the late T60 within 5% of the
    slower mode's (8.02 and 8.00 s against 7.89; 17.87 and 17.90 against 17.84). At 63 the
    vertical-like mode is the slower in both forms. At 35 board mode 5 is 1.01 half-widths
    from $f_1$, $\mathrm{Re}\,\varepsilon$ changes sign, and the first order has the wrong
    sign. It takes 2.5 s in dev and 443 s under asan (the case before it 2.2 s and 383 s).
  - Hidden, "measurements: the aftersound's tilt on all 88 keys, the engine against the pair at
    its own frequency" (`./test_wire "[wire-tilt-88]"`, 99 s in dev). It runs every key as the
    engine cases do, with the window where the aftersound should lead the prompt by 45 dB
    (from 1 s to at most 20 s). 21, 22, 23 and 74 have no distinct aftersound (T60s within 5%).
    On the other 84 keys the engine's sign is the pair's on all 84, and within 0.25 dB on 76.
    The 8 others are 7 keys whose window stopped at 20 s with the prompt not yet down (24, 25,
    36, 43, 44, 54, 55) and 78, whose window at 9.4 s finds its horizontal string held by
    something slower than either mode (T60 3.55 s against the pair's 1.20 s). The review's
    two-pole fit of 78's engine gave +2.155 dB at 1.20 s, the pair's.
- **Benchmarks:** none. No code on the audio path changed.
- **Open:**
  - The C4 frame case ("the tilt's sign against the rocking's") and the hidden ADR-0002 4.4
    table still use the first-order pair, as 4.4 does (at C4 −6.10 dB against −6.08 at the
    modes' own frequencies; the engine −6.08).
  - On 21-23 and 74 the two modes decay within 5% of each other, so there is no single
    aftersound for a tilt to favor; their beat sets the late sound.
- **Renders:** unchanged (no engine change); the round-4 renders stand.

### Review fixes on `m3/wire` (round 4): the tilt rule, the output path's tests, `fdn_calibration`, the mics' level — merged as 1b1c45e

Four findings of the third review round. Each got a test that failed first (for the second,
the mutants that stand for its regressions), then the fix.

- **Corrected: the tilt rule** (`board_frame.hpp`; the wiring entry below said the same).
  **Corrected again in the second pass above:** the aftersound is the slower mode, which at
  MIDI 63 is the vertical-like one, and each mode is taken at its own frequency, which changes
  35 and 74. This bullet's table and counts are this round's first-order analysis with the
  horizontal-like mode as the aftersound; its engine numbers for 63 and 74 are the faster
  mode's.
  "A tilt of $\rho$'s sign makes the aftersound louder" came from the weak-coupling pair: the
  aftersound's eigenvector is $(-\varepsilon, 1)$ in $(v, h)$, the prompt's $(1, \varepsilon)$,
  and the push $d = (-\cos\theta, \sin\theta)$ excites the aftersound by
  $\sin\theta + \varepsilon\cos\theta$. But
  $\varepsilon = Y_{vh}/(\lambda_p - Y_{hh}) \approx Y_{vh}/(Y_{vv} - Y_{hh})$ is complex (the
  elements in $Y_{vv}$ and $Y_{hh}$), and
  $|\sin\theta + \varepsilon\cos\theta|^2 = \sin^2\theta + 2\,\mathrm{Re}\,\varepsilon\sin\theta\cos\theta + |\varepsilon|^2\cos^2\theta$:
  **the louder tilt is the one of $\mathrm{Re}\,\varepsilon$'s sign**, exactly in the pair
  model, and the prompt ($\cos\theta - \varepsilon\sin\theta$) is the quieter there, so the
  aftersound's level against the prompt moves the same way at every output. To first order
  $\mathrm{Re}\,\varepsilon$ has the sign of
  $\mathrm{Re}\,Y_{vh}\,\mathrm{Re}\,D + \mathrm{Im}\,Y_{vh}\,\mathrm{Im}\,D$
  ($D = Y_{vv} - Y_{hh}$): $\rho$'s ($\mathrm{Re}\,Y_{vh}$'s) only while the resistive product
  leads. On the stand-in $\mathrm{Re}\,D > 0$ at every key's $f_1$, and on 12 of 88 keys the
  reactive product is larger and of the other sign, so the tilt of $\rho$'s sign is the quieter
  one there (one string at its $f_1$, $h_f = \pm0.05$; "quieter by": the aftersound itself /
  its level against the prompt, pair analysis; engine: the aftersound for $+0.05$ against
  $-0.05$, measured by `test_wire` (T) or by a two-pole fit of the strings' first-mode
  amplitudes outside the suite (F)):

  | MIDI | $f_1$ [Hz] | $\rho$ | $\varepsilon$ | quieter by [dB] | engine [dB] |
  | --- | --- | --- | --- | --- | --- |
  | 40 | 82.41 | −0.425 | +0.0071 + 0.0906i | 0.59 / 0.60 | +1.39 (T) |
  | 43 | 98.00 | −0.024 | +0.1843 + 0.0303i | 4.95 / 5.12 | +4.95 (F) |
  | 63 | 311.13 | −0.710 | +0.9146 + 0.3881i | 0.85 / 1.68 | +0.87 (F) |
  | 64 | 329.63 | −0.391 | +0.1203 + 0.1397i | 3.12 / 3.23 | +3.04 (F; at 5-6 s +3.11) |
  | 74 | 587.33 | −0.053 | +0.4532 + 0.7318i | 0.56 / 0.97 | +0.60 (F) |
  | 75 | 622.25 | −0.026 | +0.1803 − 0.2212i | 1.99 / 2.16 | +1.92 (T) |
  | 78 | 739.99 | −0.153 | +0.3198 − 0.2132i | 1.98 / 2.27 | +2.11 (F) |
  | 81 | 880.00 | +0.411 | −0.1582 + 0.5435i | 0.45 / 0.59 | −0.60 (T) |
  | 83 | 987.77 | +0.072 | −0.0145 + 0.0285i | 3.70 / 3.72 | −4.62 (T) |
  | 84 | 1046.50 | +0.200 | −0.0044 + 0.0777i | 0.45 / 0.46 | −1.15 (F; late window −1.22) |
  | 104 | 3322.44 | +0.001 | −0.00001 − 0.0007i | 0.005 / 0.005 | ±0.01, unresolved |
  | 105 | 3520.00 | +0.003 | −0.00001 − 0.0007i | 0.002 / 0.002 | ±0.01, unresolved |

  The weak-coupling $\varepsilon$ gives the exact one's sign of $\mathrm{Re}\,\varepsilon$ on all
  88 keys, though not its size where the pair is strongly mixed (MIDI 63: $0.020 + 1.280i$
  against $0.915 + 0.388i$). ADR-0002 4.3's lumped pair reads the same way in this frame: there
  $\mathrm{Re}\,\varepsilon$ has $\rho$'s sign.
- **Tests for ten mutants that passed every test** (the review's list; rerun here on 6547a85:
  all ten survived). A key drives only its own segment's two elements ($k$ and $16 + k$, never
  one line pair), so the combined audit's input check could not see two elements per line; the
  stand-in's $\eta = 0.02$ and $f_N = 1500$ Hz are also `BoardHighBand`'s defaults. Each now
  fails a new test (mutation runs on an exported tree: each mutant built, the five test
  binaries run):

  | Mutant | Killed by | What fails |
  | --- | --- | --- |
  | `out_no_fdn` (mic 0 without its FDN part) | each mic's channel is its own radiation plus its own FDN tap | mic 0's residual 1.0 of its FDN part's energy (now 4.2e-15) |
  | `out_mic_swap` (mic 1 hears tap 0) | the same | mic 1's residual 0.15 of its part (now 2.9e-15) |
  | `two_per_line` (`frame_[channel / 2]`) | the network takes one element per line | channels $2m$, $2m + 1$ with opposite drives put in 0, not $2Tu^2$; the 32 channels reach the wrong taps |
  | `net_eta_x2`, `net_eta_default` | the network takes the board's $n$, $\eta$ and $f_N$ | $\eta$ 0.07 / 0.02 instead of 0.035: the target T60 0.5 / 1.75 times the board's |
  | `net_cutoff_x2`, `net_fn_default` | the same | $f_N$ 2400 / 1500 Hz instead of 1200 Hz |
  | `standin_fn_scaled` ($f_N$ × 0.9) | the stand-in's description (and the network's) | $f_N$ 1350 Hz with 24 bank modes above it |
  | `standin_volume_even` | the stand-in's description | volume weights off by 0.20 of the plate's area (now 1.8e-15) |
  | `matrix_loss_unbooked` | FdnTail 32 lines: the stored scale's shortfall is booked | over 100k lossless steps the energy falls 1.425e-5 of itself; booked 0 (now 1.419e-5) |

  The new tests also kill the fixes' own regressions: the mics through `output_gain` again
  (ff C4 +14.79 dBFS), the radiation skip without its priming (the recordings differ), the
  calibration's check removed.
- **Fixed: `fdn_calibration` is validated** (`high_band_tail.hpp`, `bridge_key.hpp`).
  `invalid_high_band_calibration` states what the level rule needs: `level_scale` in
  $[0, 10^6]$ (NaN is not; at 0 the network is silent at the mics and still runs in the audit)
  and `band_octaves` finite and $> 0$ with at least one of the board's modes in
  $[f_N 2^{-b}, f_N]$. An empty band leaves the rule without a reference (`high_band_mic_gain`
  is 0 there), so it is refused like the rest: `BridgeKey::invalid_field` names
  `"fdn_calibration"` wherever the network is built, `required_bytes` is 0 and `init`
  refuses; with the network off the calibration is unused, as before. `high_band_mic_gain`
  picks its band with the same test, its gains unchanged to the bit.
- **Fixed: the mics' level** (`bridge_key.hpp`, pmcore). The mics' pressure [Pa] went out
  through `StringKeySpec::output_gain` (4.0, M2's calibration for a board velocity in m/s): an
  ff C4 (velocity 127, unison 3) peaked at +14.88 dBFS, C4 unison 3 at velocity 90 at
  +8.6 dBFS. The mics output has its own placeholder gain, `BridgeKeySpec::mic_gain_per_pa` =
  `kBridgeKeyMicGainPerPa` = 0.36 full scale per pascal: the ff C4 now peaks at −6.04 dBFS (its
  peak pressure is 1.386 Pa, 32 ms after the strike). **Step A5 calibrates the output level**;
  0.36 is a placeholder until then. At ff every key alone stays below full scale (median
  −6.0 dBFS; the loudest F1 at −0.77, C7 −8.2); chords go over, which A5's calibration and the
  safety limiter (I8) are for. The volume-velocity proxy keeps `output_gain`, unchanged to the
  bit. `invalid_field` names `"mic_gain_per_pa"` beyond $10^6$ or NaN. pmcore:
  `BridgeKey(..., mic_gain_per_pa=0.36)` and the `mic_gain_per_pa` property.
- **The proxy skips `radiate()`** unless the call records the mics' radiation. `radiate()`
  carries the previous step's velocities, so after skipped samples
  `TwoAxisBridge::prime_radiation()` sets the carry `radiate()` would have held (the same sum
  over the same velocities, to the bit) before the first recorded step. The mics output is
  unchanged.
- **Tests** (ctest 274/274 with `-DPM_WERROR=ON`, pytest 534 passed and 2 skipped; the asan,
  rtsan and double jobs 272/272, gcc 274/274, rtsan and gcc with `-Werror`; clang-format and
  ruff clean, no new clang-tidy warning. The engine case below takes 2.6 s in dev and 381 s
  under asan):
  - "the louder aftersound's tilt is Re eps's, key by key on the stand-in; rho's sign misses
    12 keys" (`[wire][frame][sign]`, pair analysis, all 88 keys; replaced in the second pass
    above, as is the next case): the gap between the tilts is
    $10\log_{10}\frac{s^2 + 2\,\mathrm{Re}\,\varepsilon\,sc + |\varepsilon|^2c^2}{s^2 - 2\,\mathrm{Re}\,\varepsilon\,sc + |\varepsilon|^2c^2}$
    to 7.1e-15 dB; the louder tilt is $\mathrm{Re}\,\varepsilon$'s on 88 of 88 keys and the
    level against the prompt moves the same way; the weak-coupling $\varepsilon$ has the same
    sign of its real part everywhere; $\mathrm{Re}\,D > 0$ everywhere; $\rho$'s sign misses
    exactly the 12 keys above, on each of which the reactive product leads. Written first with
    the rule as documented ($\rho$'s sign), it failed: 76 of 88.
  - "where rho's sign and Re eps's differ the engine's aftersound follows Re eps": the engine
    (one string; the horizontal string's first-mode energy in a late window, as the C4 case
    measures it) on MIDI 40, 75, 81 and 83, two keys of each sign of $\rho$: the T rows above,
    each of $\mathrm{Re}\,\varepsilon$'s sign, within 1.5 dB of the pair (40: +1.39 against
    +0.59, 83: −4.62 against −3.70).
  - "an fdn_calibration the level rule cannot use is refused, naming it": `level_scale` −1,
    NaN, inf, 2e6; `band_octaves` 0, −1, NaN, inf, 1e-4 and 0.99 of the narrowest band that
    holds the top mode (1496.40 Hz: $b \ge 3.47\cdot10^{-3}$), float and double, mics and proxy.
    Before the fix 120 of its assertions failed (`invalid_field` named nothing,
    `required_bytes` 204 992 for the double key, `init` ok); now 170 pass, and `level_scale`
    0 and $10^6$, the narrowest band and a 20-octave one build with finite gains.
  - "the mics output: an ff C4 peaks at about −6 dBFS; the proxy keeps output_gain": before
    +14.88 dBFS, now −6.04 (float and double); the proxy is `output_gain` (4.0) times the
    volume velocity.
  - "the proxy skips radiate() unless the mics' radiation is recorded; the recording stays
    exact": a proxy key recording every other block against one recording every block and one
    never, bit for bit, outputs and recordings.
  - "each mic's channel is its own radiation plus its own FDN tap at the calibrated gain" (C7,
    where the network carries 34% of mic 0's energy): each FDN part is `fdn_gain(j)` times tap
    $j$ to the bit, each channel `mic_gain_per_pa` times its own mic's parts to 4.2e-15 /
    2.9e-15 of the part's energy; the two parts differ by 0.18 of their mean energy.
  - "the network takes one element per line": each of the 32 channels alone, on an empty
    network, reaches the mics through its own line's taps and puts in $T u^2$; the 16 pairs
    $(2m, 2m + 1)$ with opposite drives put in $2Tu^2$; all 32 channels together put in the
    frame's energy in lane order, float and double.
  - "the network takes the board's n, eta and f_N" (a stand-in with $\eta$ 0.035 and $f_N$
    1200 Hz): `network_params`, the key's network, its target T60 and each line's per-pass
    target carry the board's numbers to 1e-12; the realized loss filters within 2.0% of the
    board's per-pass loss; the drive's high-pass at 1200 Hz.
  - "the stand-in's description": $f_N$, $\eta$ and $n$ are the stand-in's; every bank mode at
    or below $f_N$, the highest 0.58 (0.24 at $f_N$ 1200 Hz) mean spacings below it; each
    volume weight is its unit $\sin x\sin y$ shape's integral by Gauss-Legendre quadrature to
    1.8e-15 of the plate's area (0 for an even half-wave count), on both stand-ins.
  - "FdnTail 32 lines: the stored scale's shortfall is booked; the lossless audit closes over
    100k steps" (`[fdn][fdn32]`): float, 412 passes: the energy fell 1.425e-5 of itself, the
    booked dissipation 1.419e-5, residual −5.8e-8; double: the sums agree to 3.0e-15.
  - Python `test_the_mics_output_has_its_own_gain`: −6.04 dBFS for `BridgeKey` and
    `BridgeKeyD`, each channel the gain times its mic's radiation plus its FDN part, twice the
    gain twice the output to the bit, the proxy `output_gain` times the volume, ValueError for
    NaN and ±2e6.
- **Benchmarks** (M2 Pro, release, medians of 6 interleaved rounds, 493930b → this fix; one
  iteration = 48 frames): `BM_BridgeKey<float>/1` (the proxy, new in 493930b) 117.34 →
  94.47 µs (−19.5%: `radiate()` no longer runs); `/0` (the mics) 106.54 → 106.20 µs;
  `BM_PianoScaleTwoAxisWired<float>/230/48/1` (no code on its path changed) 17.40 → 17.61 µs,
  within the ±0.5 µs between rounds; `BM_BoardRadiate<float>/0` 471.8 → 464.2 ns (3 rounds).
- **Open:**
  - The pair analysis is first order: where $\mathrm{Re}\,\varepsilon$ is small the engine can
    disagree with it. MIDI 35 ($\rho = +0.845$, $\mathrm{Re}\,\varepsilon = +0.006$): the pair
    gives +0.62 dB for $+0.05$ against $-0.05$, the engine's late window −0.9 dB (a two-pole fit
    +0.3 dB, with a 31% residual): unresolved. Resolved in the second pass above: the engine's
    −0.59 dB is steady from 6 to 16 s, and the pair with each mode at its own frequency gives
    −0.59 dB.
  - The mics' level is a placeholder until A5, with the per-mic delays and the output stage.
  - Of the earlier review's two `fdn_tail.hpp` mutants, the matrix loss's booking is killed
    above; the scale's rounding (no rounding down) is equivalent at 16 and 32 lines: the
    nearest float and double to $1/\sqrt{32}$ already have $32 s^2 \le 1$, so no test can see it.
- **Renders** (`artifacts/m3-wire/`, re-rendered at the engine's own level: float32 WAV, not
  normalized, stereo = mic 0 / mic 1; spectrogram PNG of mic 0; `numbers.txt` with each
  render's peak in dBFS; the previous renders were normalized to −3 dBFS): `c4_u3_ff`
  (velocity 127) −6.0 dBFS; at velocity 90 `c4_u1_mics` −14.5, `c4_u3_mics` −12.3,
  `c6_u1_high_band` −24.1, `c6_u1_no_high_band` −25.6, `c6_u3_high_band` −15.3,
  `c6_u3_no_high_band` −15.6, `c7_u1_high_band` −24.6, `c7_u1_no_high_band` −26.8 dBFS and
  `c7_u1_high_band_fdn_only` (the FDN's part of mic 0 at the output's gain) −35.6 dBFS. Their
  decays, the aftersound and the FDN's shares are the previous renders', to the printed digit.

### Review fix on `m3/wire`: the default key at 22.05 and 24 kHz, `invalid_field` against the network — merged as 1b1c45e

One confirmed defect in the wiring step below. `bridge_key_fdn_defaults()` asked for 32
lines at spread 0.5, which has no set of 32 distinct primes summing to the stand-in's
$n f_s$ below 25.4 kHz (nor at some rates up to 25.5 kHz), and `BridgeKey::invalid_field`
never asked the network. At 22.05 and 24 kHz ($n f_s$ = 3566 and 3881 samples) the default
spec passed `invalid_field`, `required_bytes` sized it and `init` returned `invalid_argument`
from `FdnTail::configure`, so pmcore raised RuntimeError instead of ValueError. The same held
for any `fdn_params` the network refuses (spread 0.95 at 48 kHz among them). It regressed on
this branch: at efb37e1 the key had no network. The tests below failed first, then the fix.

- **Fixed:**
  - **The network says what it refuses** (`fdn_tail.hpp`, `fdn_tail.cpp`):
    `FdnTail<T>::validate(p, fs)` runs `configure()`'s checks, its line-length search and
    `fit_loss`'s argument test on every line, without an arena or the fit. `configure()` runs
    the same function (`plan_network`), and `fit_loss` the same argument test, so they cannot
    drift. `HighBandTail<T>::validate(channels, fs, p)` adds `init()`'s count and capacity
    checks (one private function serves both).
  - **`invalid_field` asks it** (`bridge_key.hpp`): with the network on it names `"fdn"`
    wherever `HighBandTail::validate(ne, fs, network_params(spec, board))` refuses, so
    `required_bytes` is 0 and `init` refuses before touching anything. `network_params` gives
    `invalid_field` and `build` the same parameters.
  - **The default builds wherever a set exists** (`FdnTailParams::max_length_spread`; its
    default, 0, changes nothing): where `length_spread` has no set, the network takes the
    first spread of `length_spread` + k·0.01 (capped at the max) that has one, and
    `FdnTail::length_spread()` reports it. `bridge_key_fdn_defaults()` sets 0.9, the widest
    `line_lengths` takes. Where 0.5 has a set the network is the one before, to the bit (32,
    44.1, 48 and 96 kHz). On the stand-in 22.05 kHz takes 0.58 and 24 kHz 0.55. Over every
    total 2704-4119 (seeds 1-3) the widest spread taken is 0.75, and above the first spread
    with a set every wider one has one too.
  - **pmcore**: the ValueError for `"fdn"` gives $f_s$ and $n f_s$ and says `fdn=False`
    builds the key; `BridgeKey.fdn_length_spread` reports the spread.
  - `bridge_key_fdn_defaults()`'s comment said 0.5 covers every total above 4114 (a sweep in
    steps of 7). Checking every total from 2000 to 20000 shows 4119 still fails, so it now
    says 4119.
- **Tests** (ctest 264/264 with `-Werror`, pytest 533 passed and 2 skipped; the asan, rtsan
  and double jobs 262/262, gcc 264/264 with `-Werror`, python-double 533 passed and 2
  skipped; the T60 check below came after those runs and passed alone under each build):
  - "the default key builds at 22.05 and 24 kHz; invalid_field names fdn where init refuses
    it" (`[wire][fdn]`). As first written, with the API of fdc883e, 32 of its 191 assertions
    failed there: at 22.05 and 24 kHz `invalid_field` named nothing and `init` refused; at
    16 kHz and for six `fdn_params` the network refuses at 48 kHz (spread 0.95, 13 sections,
    fit tolerance 0, floor at Nyquist, fit band upside down, `fit_lo_hz` 1e-320) it named
    nothing and `init` refused. Now, float and double, `invalid_field` names nothing exactly
    when `required_bytes` > 0 and `init` builds. The default key builds at 22.05, 24, 32, 44.1,
    48 and 96 kHz, its 32 lines summing to $n f_s$ within 2 samples (3566, 3882, 5176, 7132,
    7764, 15 526), at spreads 0.58, 0.55 and 0.5 from 32 kHz, the lengths equal to
    `fdn::line_lengths` at those spreads. At 16 kHz and with the spread held at 0.5 at
    22.05 kHz it names `"fdn"`, `required_bytes` is 0 and `init` refuses; at 16 kHz the key
    builds with `fdn = false`. Each of the six parameters names `"fdn"`. At 22.05 kHz the
    double key sounds (peak 2.66), its network holds 6.2e-6 J after 0.15 s, and the combined
    audit closes to 1.27e-15.
  - "FdnTail max_length_spread: the first spread of the 0.01 grid that has a set"
    (`[fdn][fdn32]`): 32 lines at $n$ = 0.1617 and 22.05 kHz ($n f_s$ = 3565). Spread 0.5 has
    no set; 0.58 is the grid's first. With a max of 0.9 both sample types take it, with
    `line_lengths`' set (distinct, summing to 3565 within 2). With a max of 0.57, or none, the
    network is refused, by `configure` and `validate` alike. A max below `length_spread`
    tries `length_spread` alone. At 48 kHz a max of 0.9 changes nothing: the same lengths,
    sections, fit error, line gains and taps. Spreads outside [0, 0.9] (NaN, −0.01, 0.91,
    −0.1, 0.95) are refused, even where widening would find a set. The wider spread keeps
    the board's decay: at 22.05 kHz the fit takes 2 sections (error 2.4%, tolerance 5%), and
    the measured T60 is within −0.9% to +2.4% of $3\ln 10/(\pi\eta f)$ at 1.5, 2, 3, 4 and
    6 kHz (checked within 10%, as at 48 kHz).
  - "FdnTail::validate is configure()'s refusals, without an arena or the fit" (`[fdn]`):
    172 parameter sets (22 refusals and variants at 16, 22.05 and 48 kHz, in float and
    double, and 100 random sets around the limits). `validate` and `configure` agree on every
    set (31 accepted, 141 refused). `validate` also refuses the rates `init` refuses.
  - At 48 kHz the wiring's own numbers are those of the entry below, to the last printed
    digit: the FDN gains 2.280695 and 2.453294 Pa/$\sqrt{\text{W}}$, the network against the
    board per joule +0.006 and −0.028 dB, the stand-in C4 unison 3 at a smallest pivot of
    1.006 and T3 1.26e-15 / 1.03e-15 across the rank-one update.
  - Python `test_the_default_key_builds_at_22_and_24_khz_or_names_the_network`. Before the
    fix: RuntimeError (`BridgeKey.init: invalid_argument`) at 22.05 kHz. Now `BridgeKey` and
    `BridgeKeyD` build at 22.05, 24, 32 and 48 kHz (`fdn_length_spread` 0.58, 0.55, 0.5 and
    0.5) and sound, and their networks hold energy. At 16 kHz the key raises ValueError
    (`fdn is out of range ... n fs = 2588 samples; fdn=False builds the key without it`), and
    `fdn=False` builds and sounds.
- **Benchmarks** (M2 Pro, release, medians of 3 interleaved rounds, fdc883e → this fix): the
  audio path is untouched. `BM_FdnConfigure/48000` 13.81 → 13.69 ms;
  `BM_FdnTail<float>/48000/0/16` 3424 → 3431 ns and `/32` 9721 → 9714 ns per 128 frames;
  `BM_PianoScaleTwoAxisWired<float>/230/48/1` 17.43 → 17.41 µs; `BM_BoardRadiate<float>/0`
  467 → 466 ns. The check `invalid_field` adds costs 4-40 µs where 0.5 has a set (96, 48 kHz),
  0.18-0.25 ms where the spread widens (24, 22.05 kHz) and 0.8 ms at 16 kHz (41 spreads
  tried), against 12-128 ms for an `init`.
- **Open:**
  - No set of 32 distinct primes from 17 reaches a total below 2704 samples: the 32 primes
    from 17 to 163 sum to 2706. Two totals above that have no set either, 2713 and 2719. So
    the default key is refused (`"fdn"`) on the stand-in below about 16.72 kHz (16 kHz: 2588
    samples), and at about 16.78 and 16.81 kHz, and builds there only with `fdn = false`. A
    network at such rates needs lines shorter than `line_lengths`' 17 samples or fewer lines
    than elements (ADR 5.7's one line per element). That is a design choice for you.
  - A wider spread spreads the lines' first echoes wider (0.42-1.58 of the mean length at
    22.05 kHz, against 0.5-1.5). The open echo-density measure of the sparse first pass
    (below) applies here too.
- **Renders** (`artifacts/m3-wire-spread/`, stereo WAV = mic 0 / mic 1 at −3 dBFS peak,
  spectrogram PNG of mic 0, `numbers.txt`): the default key, one string, velocity 90, at
  22.05 kHz (where it did not build before), 24 kHz and 48 kHz (unchanged to the bit from
  32 kHz up). `c4_u1_22050`, `c4_u1_24000`, `c4_u1_48000`: partial 1 early T60 2.687, 2.687
  and 2.685 s, late (3-6 s) 12.00, 12.00 and 11.99 s. `c7_u1_22050`, `c7_u1_24000`,
  `c7_u1_48000`: partial 1 T60 0.505, 0.492 and 0.494 s, partial 2 0.385, 0.388 and 0.363 s.
  The FDN part's share of mic 0's energy is 2.7%, 2.7% and 2.2% for C4, and 30.4%, 11.9% and
  25.2% for C7. One string's narrow partials meet the network's overlapping modes (about
  6 Hz apart, about 40 Hz wide at 2 kHz) wherever each set of line lengths puts them, so that
  share moves by a few dB from one network to another.

### Review fixes on `m3/wire`: `fdn_gain` and the GIL, the mics on a board without mics, the output path's tests — merged as 1b1c45e

Three confirmed defects in the wiring step below. Each got a test that failed first (for the
third, on the mutants that stand for its regressions), then the fix.

- **Fixed:**
  - **`BridgeKey.fdn_gain` crashed Python** (`bindings/python/pmcore.cpp`): the property built
    its tuple inside `locked()`, which releases the GIL, so reading it segfaulted for
    `BridgeKey` and `BridgeKeyD` on either board. The locked lambda now returns a
    `std::pair<double, double>`; the tuple is built after, with the GIL held, and `locked()`
    says its functor must return plain C++ values.
  - **A board without mics rendered silence** (`BridgeKey::invalid_field`): on a description
    with `mics == 0` (the synthetic board) the default output, the two mics, heard nothing:
    both channels were exact zeros while the 32-line FDN ran. `invalid_field` now names
    `"output"` for the mics on such a board, so `required_bytes` is 0 and `init` refuses; the
    volume proxy still builds there. pmcore's ValueError says to pass `output="volume"`. The
    two tests that built a synthetic-board key with the default output read only the segment's
    velocities; they now ask for the proxy.
  - **No test pinned the output path's level**: seven mutants of `radiate()` and
    `high_band_mic_gain` passed every `[wire]` case. Above $f_N$ the board's own
    (mass-controlled) radiation is about as loud as the network, so the summed spectrum stays
    within the continuity test's 6 dB whatever the network's level. Three new `[wire][output]`
    cases and a two-sided check now pin it. No engine code changed for this one.
- **Tests** (ctest 261/261 with `-DPM_WERROR=ON`, pytest 532 passed and 2 skipped; the asan,
  rtsan and double jobs 259/259, gcc 261/261, rtsan and gcc with `-Werror`):
  - `test_fdn_gain_is_built_with_the_gil` reads the property in a child process. Before the
    fix the child died with SIGSEGV (−11). Now it gives (2.280695, 2.453294) Pa/$\sqrt{\text{W}}$
    against (2.28052, 2.45311) computed in Python from `board_standin()`'s weights with the
    board's $n$ ($n_\text{net}/n$ = 1.00015), their ratio to 1e-12, and (0, 0) on the
    synthetic board.
  - "a key heard through the mics needs a board with mics" (C++) and
    `test_a_board_without_mics_refuses_the_mics_output`: on the synthetic board and on the
    stand-in's description with its mics removed, `invalid_field` (float and double) names
    `"output"` (before: none), `required_bytes` is 0 (before: 169 984) and `init` refuses
    (before: ok); the volume proxy sounds (peaks 0.0273 and 0.0168); Python raises (before: it
    did not).
  - "radiate() is the far field of the step's mean acceleration and velocity":
    $p_j = \sum_n r_{a,jn}(v^+_n - v_n)f_s + r_{v,jn}(v^+_n + v_n)/2$ from modal velocities set
    by hand, over steps that carry and one after `reset_radiation()`: worst error 7.0e-16 of
    the terms' size.
  - "the FDN's gain at each mic is the level rule's ...": `fdn_gain(j)` and
    `high_band_mic_gain` equal $\sqrt{n_\text{net}\langle\varepsilon_j\rangle}$ computed in
    the test to 1e-12, with $n_\text{net}$ = total delay / $f_s$ within 1e-3 of the board's
    $n$; the float key's gains equal the double key's; `fdn_calibration` (level scale 0.5,
    one octave) reaches the key.
  - "a joule in the network sounds at each mic like a joule in the board's top
    third-octave": each of the band's 51 modes rings alone, and `radiate()`'s mean square per
    joule of the bank's energy is averaged over them; the key's own network, driven to a
    steady state by white noise high-passed at $f_N$, gives the mean square of $g_j$ times its
    tap $j$ per joule of its stored energy. They differ by +0.006 dB (mic 0) and −0.028 dB
    (mic 1), checked within 0.5 dB (gcc's random numbers: +0.063 and −0.040 dB).
  - The continuity test also checks, two-sided within 4 dB, the network's part just above
    $f_N$ against the board's part just below: −0.80 to −2.40 dB over its three drives and two
    mics (gcc: −0.95 to −2.84 dB).
  - Mutation check (an exported tree; each mutant built and each `[wire][output]` case run
    alone). Before these tests all seven survived `[wire]`:

    | Mutant | Killed by |
    | --- | --- |
    | `radiate()` without its carry (pressure $\propto f_s r_a v$) | radiate (error 0.23), per joule (−12.1 / −13.8 dB), continuity (−14.2 to −16.7 dB) |
    | the $r_v$ term's sign flipped | radiate (0.021) |
    | the $r_v$ term dropped | radiate (0.011), per joule (+3.6 / +1.8 dB) |
    | $g_j \times 2$ | gain, per joule (+6.0 dB), continuity (+3.6 to +5.2 dB) |
    | $g_j / 2$ | gain, per joule (−6.0 dB), continuity (−6.8 to −8.4 dB) |
    | $g_j$ without $n_\text{net}$ | gain, per joule (+7.9 dB), continuity (+5.5 to +7.1 dB) |
    | the band one octave wide | gain, per joule (−1.1 / −1.7 dB) |
- **Benchmarks:** none of the three is a DSP change (the bindings, a plan-time check, tests):
  `process()`, `radiate()` and the network are untouched, and no benchmark builds a
  `BridgeKey`.
- **Open:**
  - With one mic (the stand-in allows 1 to 4) the mics output's channel 1 stays silent;
    `process(out, n)` is the mono path. Refusing that, or putting mic 0 on both channels, is a
    choice for A5's output.
  - With `output = volume_velocity` the network still runs every sample: its energy is in the
    combined audit and the telemetry, not in the output.
  - Of the review's other surviving mutants, the network's $n \times 0.8$ in `BridgeKey` is now
    killed by the gain case ($n_\text{net}$ against $n$). Its $\eta \times 2$ and modal cutoff
    $\times 2$ still pass every `[wire][output]` case: they change the decay, not the level per
    joule. A check of the T60 the mics hear above $f_N$ would cover them. The two in
    `fdn_tail.hpp` (the scale's rounding, the matrix loss's booking) were not rerun.
- **Renders:** none; the sound did not change.

### Stand-in and FDN wired into the two-axis bridge (ADR-0002 steps I5 + I6 into A1) — merged as 1b1c45e

A key now runs on the board stand-in, its high band rings through one 32-line FDN, and it is
heard at two virtual mics.

- **Built:**
  - **One frame** (`core/include/pm/assemblies/board_frame.hpp`, stated once): $x$ along the
    strings, $y$ from A0 toward C8, $\hat z = \hat x\times\hat y$ away from the strings;
    vertical along $+\hat z$, horizontal along $\hat h_k = \hat z\times\hat s_k$; the cap at
    $\zeta = -\ell$ moves by $+\ell\nabla w$; the hammer pushes the string along
    $d = (-\cos\theta, +\sin\theta)$ in $(\hat z, \hat h_k)$, away from the board and toward
    $+\hat h_k$ for $h_f > 0$. The contact row becomes $\{(p_H, 1), (v, +\cos\theta), (h, -\sin\theta)\}$:
    A1's row pushed toward $+\hat z$, which on the stand-in meant striking toward the board,
    the same as flipping $h_f$. The stand-in's generator, the synthetic board (now $+\ell$,
    its $w$ along $+\hat z$) and the bridge take their signs from the header. On the synthetic
    board the physics is unchanged (C4: 3.48 s / 10.27 s / −33.2 dB, M2 windows 3.48 / 6.69 s,
    the same digits as at efb37e1; the dark-mode test's start state is written in coordinates,
    so its two-axis level moved from −7.9 to −12.8 dB, still far above −80 dB).
  - **The stand-in as the bridge's board** (`standin_board.hpp`, `StandinBoard`): views of its
    port and mic weights, copies of the modes, volume integrals and $\kappa_{hb}$.
    `BoardDescription` gains $\eta$, the key-to-segment map and the far-field mic weights.
  - **One source of $R$**: `high_band_resistance_kg_s(M, n)` = $4M/n$, used by the stand-in and
    `default_high_band`.
  - **One network**: `FdnTail` takes 16 or 32 lines (`FdnTailParams::lines`; Hadamard 32 with
    its scale rounded down so the stored matrix never gains energy, the shortfall booked as
    dissipation); `HighBandTail` (`high_band_tail.hpp`) is the bridge's drive sink, element
    $c$ on line $c$. **One high-pass**: the bridge's `HighBandDrive`; `FdnDriveHighpass` is
    gone (its tests and benchmark moved), and `FdnTail::drive_energy` sums with `fmadd` like it.
    32 lines need `length_spread` 0.5 (`bridge_key_fdn_defaults`): at 0.3 some totals (6326,
    the draft board at 48 kHz) have no set of 32 primes; at 0.5 every total above 4114 samples does.
  - **Combined audit** (`BridgeKey::process<true>`): the cluster books the elements' whole
    $Tu^2$ as dissipated; the network's input and coupling are outside work.
  - **Output**: `BridgeKey` hears the two mics (`BridgeKeyOutput::mics`, the default; the
    volume-velocity proxy stays as `volume_velocity`): `TwoAxisBridge::radiate` gives the
    board's far-field pressure from the step's mean modal acceleration and velocity, plus
    $g_j$ times the FDN's tap $j$. **Calibration rule** (`high_band_mic_gain`): in a steady
    diffuse state a unit-norm tap's mean square is $E/n_\text{net}$ ($n_\text{net}$ = total
    delay / $f_s$), and mode $n$ radiates $\varepsilon_{jn} = ((\omega_n r_{a,jn})^2 + r_{v,jn}^2)/m_n$
    per joule, so $g_j = \sqrt{n_\text{net}\langle\varepsilon_j\rangle}$ with the mean over the
    bank's modes in $[f_N 2^{-1/3}, f_N]$: 2.28 and 2.45 Pa/$\sqrt{\text{W}}$.
  - The stand-in is `BridgeKey`'s default board; `SyntheticBoard` stays where a test checks the
    draft's numbers. Python: `BridgeKey(spec, board="standin"|"synthetic", output="mics"|"volume", fdn=True)`.
- **Sign-dependent results on the stand-in, in this frame** (C4, one string, velocity 90; the
  engine fits the stages at 0.05-1 s and 10-15.5 s; the pair analysis is the weak-coupling
  2 × 2 model of `test_wire`: $Y$'s eigenvectors, the push $d$, the board's response). C4's
  segment has $\rho = -0.503$ at $f_1$ (modal part). $h_f = +0.05$ (default): prompt 2.70 s,
  aftersound 11.15 s, aftersound −33.1 dB at the volume velocity (pair: 2.54 s, 11.13 s,
  −33.4 dB), −27.1 dB at mic 0 (pair −27.1). $h_f = -0.05$, the tilt of $\rho$'s sign:
  −27.6 dB (pair −27.2), mic 0 −22.1 dB (pair −20.8). ADR 4.4: −33.5 dB, A1's engine −33.2 dB
  (draft geometry). The aftersound is louder for the tilt of the sign of $-\mathrm{Re}(x\bar y)$,
  $(x, y)$ its eigenvector (board_frame.hpp): $\mathrm{Re}\,\varepsilon$'s where it is the
  horizontal-like mode ($\sin\theta + \varepsilon\cos\theta$); at C4 that is $\rho$'s sign, but
  not on every key (corrected in the round-4 entries above: this entry first said $\rho$'s
  sign, which fails on 11 of 88 keys at 48 kHz); 4.3's lumped pair (+0.3: −66 dB, −0.3: −57 dB) reads the
  same once its $w$ (toward the cap) is turned into this frame.
- **ADR 4.4's 88-key table** (pair analysis; one string per key, both polarizations, rocking,
  the elements, detune 0). Checked on the draft geometry against 4.4's eigen-analysis:
  T60 ratio 0.83-25.43 (median 2.21) [0.67-10.23 (2.16)], 16 keys below 1.5 [18], level at its
  start −60.7 to +14.0 dB (median −29.8) [−60.1 to +14.6 (−28.7)], overtakes above −40 / −60 dB
  on 26 / 47 keys [27 / 43]; C4 3.20 s / 10.21 s / −34.3 dB [3.53 / 10.27 / −33.5]. On the
  stand-in, volume velocity: ratio 0.54-23.34 (median 2.22), 14 keys below 1.5; $h_f = +0.05$:
  −69.0 to +13.7 dB (median −32.1), 31 / 51 keys; $h_f = -0.05$: −81.7 to +15.4 dB (−33.6),
  27 / 44. At mic 0 ($+0.05$): −60.6 to +9.9 dB (−33.1), 29 / 49; mic 1: −62.0 to +11.2 dB
  (−32.6), 26 / 50. $\rho > 0$ at $f_1$ on 43 of 88 keys. Per-key rows: `[wire-measure]`.
- **ADR 5.5's in-band shares** on the stand-in (the engine's discrete mobilities, ±1/6 octave,
  70 keys with $f_1 < f_N$; vertical / horizontal): C4 2.7% / 22.2%, C6 52.0% / 45.5%, median
  2.6% / 18.5%, max 62.6% / 75.2% [I5's tables: 2.1 / 18.4, 54.4 / 35.8, 3.9 / 20.0, 59.7 / 76.7].
- **Tests** (ctest 257/257, pytest 530 passed and 2 skipped):
  - Frame: the stand-in's and the synthetic board's ports against the cap's motion by
    Kirchhoff kinematics (random modal states, central differences, Gauss-Legendre along the
    polylines; worst 7.8e-16 of 8.2e-6, and the sign); $h_f = \pm0.3, \pm0.05$ push the
    hammer-point velocities along $d$ ($\tan\theta$ to 1e-6), the strings' ends move with
    their ports; C4's aftersound for $+0.05$ against $-0.05$: engine −6.08 dB, pair −6.10 dB.
    Flipping the rocking's sign fails the first, the hammer's the other two.
  - $R$: the stand-in's $R_v$ (378.8987 kg/s) and $R_h$ (267.4 / 912.6) equal
    `default_high_band`'s to the bit at 44.1, 48 and 96 kHz.
  - FDN, 32 lines (`[fdn32]`; the 16-line tests unchanged): lengths for every total
    4200-20000 at spread 0.5; scale and taps; lossless drift −1.5e-13 (double), −2.85e-5
    (float: 825 passes × the stored scale's 3.4e-8 shortfall, booked); per-step balance within
    64 rounding units; input equal to the high-pass's energy to the bit; per-band decay within
    10%; block size and seed.
  - Combined T3 (double, 0.15 s): 1.6e-15 (C4 unison 3), 2.1e-15 (C7), 1.6e-15 (A1 unison 2);
    float C4 6.0e-8; the network's input equals `HighBandDrive::last_energy` every step; it
    takes 31% (C4), 90% (C7), 6% (A1) of the elements' absorbed energy, the coupling −1.2% to
    −7.7% of its input. Stand-in C4 unison 3: smallest pivot 1.006, $Y_H$ symmetric, T3
    1.3e-15 / 1.0e-15 before / after a rank-one update; 10 s lossless drift 1.6e-14.
  - Drive below $f_N/2$ at engine level: 25.3, 25.8, 26.8, 30.1 dB under the elements'
    dissipation (C2, C3, C4, C5; 9.3 item 4 asks 20).
  - Output: broadband force noise on the bridge, third-octaves either side of $f_N$: step
    −0.51 / −0.39 dB (mic 0 / 1, every vertical port), −0.53 / −0.81 dB (all 32 ports),
    −3.69 / −3.14 dB (C4's segment alone); gated at 6 dB.
  - ADR 9.2 on the stand-in: item 1 (Python, mics): C4 one string early 2.68 s, late 11.99 s
    (mic 0; mic 1 2.94 / 9.41 s), unison 3 at 3 s −48.6 dB; item 2: zero rocking bit-identical
    to a vertical-only bridge, the dark combination −296.2 dB on a shared row and −11.1 dB with
    two axes; item 3 above; item 4 unchanged. ADR 9.3 on the stand-in: items 1-2 board-free or
    I5's; item 3 above and the 10 s lossless run; item 4 above; item 5: treble T60s 1.01-1.10
    times the weak-coupling estimate, 7.2-16.8 times shorter than without the elements,
    monotone in $R$ (C7: 0.269 / 0.509 / 0.920 s at 0.5 / 1 / 2 R).
  - Block-size invariance (blocks 1-512, both mics, bit-identical); T5 for the wired key
    (strikes, process, audit, telemetry, drive capture).
- **Benchmarks** (M2 Pro, release, medians of 3 interleaved rounds; the machine was shared,
  ±0.5 µs between rounds), efb37e1 → `m3/wire`: `BM_PianoScaleTwoAxis<float>/230/48/1500`
  16.37 → 16.60 µs and `…HighBand` 16.43 → 16.74 µs (same code path); the wired system,
  `BM_PianoScaleTwoAxisWired<float>/230/48/1` (stand-in, 32 elements, the 32-line FDN, both
  mics) 17.84 µs, 85.6% of a 48 kHz core (`/0`, without the FDN and mics: 17.40 µs);
  `BM_FdnTail<float>/48000/0` 3421 → 3510 ns per 128 frames for 16 lines, 9845 ns for 32
  (76.9 ns per frame); `BM_BoardRadiate` 467 ns (two mics), 205 ns (the proxy).
- **Open:**
  - The mics have no propagation delay $r/c$ (7.4-7.5 ms, 2 samples apart): common to the
    board and the FDN, it changes no spectrum or decay; per-mic delays belong to A5's output.
  - The FDN's level is matched at $f_N$ only (one gain per mic); above it the spectrum
    follows the element's absorption and the network's decay, not the board's radiation
    efficiency, which the stand-in could give from its analytic modes above $f_N$ (a fitted
    tilt). One segment alone shows a −3 to −4 dB step (its own coupling's spread below $f_N$).
  - The pair analysis is first order: on the draft geometry its C4 prompt is 9% short of the
    eigen-analysis, and its largest T60 ratio (25 against 10) comes from keys whose
    horizontal-like mode barely couples at $f_1$.
  - Cost: the 32-line FDN costs 2.9 times the 16-line one, the radiation 2.3% of a core;
    neither is vectorized for it yet (A5). Splitting the radiation's sums did not help.
  - I6's sparse first pass is not measured: one line per element gives 32 first echoes, 3-8 ms
    after the drive, where 16 lines gave 16; a struck key's drive lasts the whole note, which
    smears them. An echo-density measure, and an allpass per line if it is audible, are left
    for listening.
  - ADR-0002's text still carries the draft's numbers (182 modes, 377 kg/s, 4.2's and 4.4's
    tables) and 5.7's "16 lines per axis"; amending it is yours. 9.2 item 2's M2 regression
    stays untested (A1's open item), and 9.2 item 5 is T9 itself (A7).
  - A1's PROGRESS quotes M2's windowed late T60 for C4 on the draft geometry as 5.67 s; the
    Python test prints 6.69 s at efb37e1 and on this branch.
- **Renders** (`artifacts/m3-wire/`, stereo WAV = mic 0 / mic 1 at −3 dBFS peak, spectrogram
  PNG of mic 0, `numbers.txt`): `c4_u1_mics` (early 2.68 s, late 11.99 s; aftersound 11.15 s at
  −25.9 dB), `c4_u3_mics` (−48.6 dB at 3 s); `c6_u1`, `c6_u3` and `c7_u1` with `_high_band` and
  `_no_high_band` (C6 one string, partial 1 at 1046 Hz 1.04 / 2.11 s, partial 2 0.85 / 6.20 s;
  C7 partial 1 0.494 / 4.78 s, partial 2 0.363 / 3.59 s; the FDN carries 8% (C6) and 34% (C7)
  of mic 0's energy); `c7_u1_high_band_fdn_only` (the FDN's part alone).

### Two-axis bridge and high-band element (ADR-0002 step A1) — merged as e06a798

- **Built:**
  - Host block in the Cluster (4.5): rows [strings | $Z = 0$]; Cholesky of
    $I + Z^{1/2} Y_{ss} Z^{1/2}$ with every pivot $\ge 1$ (`prepare()` refuses a non-passive
    host); one matrix-vector product per sample ($M = I - MY\,Z$; same algebra, new rounding,
    which the rewritten pin test holds); rank-one row updates at control rate, with a full
    rebuild every 64 updates or when a denominator drops below $10^{-3}$.
  - The two-axis bridge (`core/include/pm/assemblies/bridge.hpp`): `BoardDescription`, the
    general board interface that the stand-in, and the FEM tables at M10, fill; ports
    [$v$ | $h$] per segment; the signed hammer tilt `hammer_tilt_rad` (odd to the bit; M2
    bit-identical for $h \ge 0$). A placeholder `SyntheticBoard` (the draft's 182 modes)
    stands in until the board stand-in is wired in. At the merge the stand-in's own type was
    renamed `pm::BoardStandin`, since both branches had defined `pm::BoardDescription`.
  - The high band (5.2-5.6): Kelvin-Voigt elements as one-port elements in `ModalBank`
    (bilinear design; $R$, $k_c$, $m_c$ realized to $4.4\cdot10^{-16}$), $R_v = 4M/n$,
    $R_h = R_v/\kappa_{hb}$, $k_c = 2\pi f_N R$, $m_c$ sized at the warped 16 kHz. Their
    absorbed power is booked every step (`element_dissipated`, `high_band_dissipated`), and
    a drive high-passed at $f_N$ (fourth-order Butterworth) leaves through `FdnDriveSink`.
    Python: `BridgeKey`, `BridgeKeyD`.
- **Tests** (on the merge: ctest 202/202, pytest 318 passed and 2 skipped):
  - Algebra: block factor against LU $1.6\cdot10^{-16}$ / $2.2\cdot10^{-16}$; 1000 rank-one
    updates against a rebuild $2.5\cdot10^{-15}$ (9.2 asks $10^{-12}$); smallest pivot 1.002;
    zero rocking weights give a vertical output bit-identical to a vertical-only bridge over
    9600 steps.
  - Energy: T3 per step $1.2\cdot10^{-15}$ (C4 unison 3, double), $1.3\cdot10^{-15}$ (C4) and
    $2.0\cdot10^{-15}$ (C7) with the 32 elements; `high_band_dissipated` equals $T\sum u^2$ to
    the bit; T4 float 993 scenes with 0 violations (hosts up to 32 ports, 3195 elements),
    double 100 scenes at $3.9\cdot10^{-15}$.
  - Element and drive: $R\,\mathrm{Re}\,Y_E \ge 0.525$ over 1.5-16 kHz; discrete mobility
    equals the continuous one at the warped frequency to $4.0\cdot10^{-15}$; drive −3.01 dB at
    $f_N$ and at most −20 dB below $f_N/2$.
  - Double decay, C4, one string, velocity 90, board volume velocity: early $T_{60}$ 3.48 s,
    late 10.27 s, aftersound −33.2 dB, against 4.4's eigenvalues 3.53 s / 10.27 s / −33.5 dB.
    M2's windowed criterion holds by 3% (5.67 s against 5.5 s) because the two stages are
    0.31 Hz apart, so the separated stages are also measured. Unison 3: every polarization
    mode above −80 dB (−64.2 dB at 3 s). M2's dark combination on a shared row (−293.5 dB)
    reaches −7.9 dB with two axes.
  - Treble $T_{60}$ with the elements against the weak-coupling estimate: C7 partial 1
    0.506 s (0.504), C8 partial 1 0.185 s (0.181), worst ratio 1.10 (2 allowed); without the
    elements partials ring 8.6-13.6 times longer.
- **Benchmarks** (M2 Pro, min / median): `BM_PianoScaleTwoAxis<float>/230/48/1500` 16.05 /
  16.35 µs on the old host solve, 15.72 / 16.01 µs after (75.4% of a 48 kHz core), 16.10 /
  16.39 µs with the 32 elements and the drive; `BM_HostRank1` 1.00 µs per row change;
  `BM_HostRebuild32` 41.0 µs (4.5 measured 57-59 µs for LU); the elements alone 40-50 ns per
  sample; `BM_HighBandDrive<float>/32` 38.8 / 40.6 ns; `BM_JunctionPrepare<float>/300`
  2.452 / 2.491 -> 2.510 / 2.554 µs.
- **Open:**
  - Wire the board stand-in into `BoardDescription`, with its rocking sign and the hammer
    tilt in one frame, and the FDN tail as the drive sink; then rerun 4.3's and 4.4's
    sign-dependent results and the 88-key in-band shares (5.5).
  - 4.6's 48 ports with a 64-bit quiet mask are not done: `ModalBank::kMaxPorts` stays 32,
    enough while the rim rows wait for M10 (question 7).
  - 9.2 item 2's M2 regression (horizontal at $\sqrt{0.1}$ reproducing 2.300 / 13.164 s) is
    untested: `BoardDescription` takes only resonant modes.
  - `update_string_impedances` rebuilds the effective admittance after each update
    ($O(P^2)$ at piano scale); A2 makes it incremental before dampers use it every tick.
  - The drive high-pass order is this step's choice; the ADR fixes only $f_N$ and the
    20 dB rule. ADR 8.2's DESIGN.md text changes (L71, L224) are applied (2026-12-06).
  - A test aid's surviving mutant: `host_min_pivot` keeping only the last block's minimum;
    run the two-host case in both orders.
- **Renders** (`artifacts/m3-a1/`, WAV and spectrogram PNG): `c4_u1_rocking`,
  `c4_u1_no_rocking`, `c4_u3_rocking`; `c4_u1`, `c6_u3` and `c7_u1` with `_high_band` and
  `_no_high_band` (board volume velocity); `c6_u3_bridge_v` and `c7_u1_bridge_v` with and
  without the elements (bridge vertical velocity; C7 at 1 s: −58.2 dB with, −43.2 dB
  without); `c7_u1_fdn_drive` (the 32 drive channels summed).

### Board stand-in (ADR-0002 step I5) — merged as 684b938

The analytic orthotropic board (gaps B16-B18, B22; ADR-0002 4.2, 5.1, 5.3), generated in C++
at plan time with a Python reference. Every value is a placeholder until M10.

- **Code.** `core/include/pm/resonators/orthotropic_plate.hpp` (simply supported
  orthotropic plate: modes, exact line averages of the shapes and slopes, far-field factors,
  the general modal density) and `core/include/pm/assemblies/board_standin.hpp` (the board
  description: bridges and segments, 32 port weights, $R$ per segment and axis, two virtual
  mics, FDN inputs $n$, $\eta$, $f_N$; `init_board_bank` configures a `ModalBank`).
  `board_standin_generate` allocates nothing. Python: `tools/pmtools/fem/board_standin.py`
  (reference), `standin_tables.py` (the ADR's tables), `pmcore.board_standin`.
- **Tuning (B18).** The draft's 1.9 x 1.3 m plate had 182 modes below 1.5 kHz. Since
  $R = 4M/n$ does not depend on the area and $M = nR/4$, 200-300 modes at the ADR's
  $R \approx 380$ kg/s need a 13.6-20 kg board; the area was enlarged (2.1 x 1.45 m, ribs
  still $D_y$ x10, $\rho h$ x1.3) rather than the ribs softened (x3 would give 229 modes
  but $R$ = 277 kg/s). With the orthotropic Poisson denominator (1%) and a crown of
  $R_c$ = 20 m ($E_c = E_L$: +35.3 Hz in quadrature): **227 modes**, lowest 36.4 Hz (A0 is
  27.5 Hz; 9.1 Hz flat), $M$ = 15.3 kg, $n$ = 0.1617 /Hz, **$R$ = 378.9 kg/s**, 235 modes
  in 1.5-3 kHz against $nf_N$ = 242.6 (−3.1%), FDN total delay 7763 samples at 48 kHz.
- **Bridges (B16).** Landing points mapped onto the plate 0.15 m inside the rim (segment 0
  included); 6 bass segments (A0-F#2, 36 strings, 0.129 m each), 10 treble (198 strings,
  0.144 m), 3-33 strings per segment; $\kappa_{hb}$ 1.417 (bass), 0.415 (treble): $R_h$ 267
  and 913 kg/s.
- **Tests.** `test_board_standin` (11 cases): modes against the closed form, cap and order;
  the density integral against Gauss-Legendre and the isotropic limit; line averages,
  segment weights and far-field factors against quadrature to $10^{-12}$; the rocking
  weights against the cap's in-plane motion from Kirchhoff kinematics in the header's frame
  (central differences, cap at $\zeta = -\ell$; every mode of every segment, $10^{-7}$ of the
  port's scale); keys, strings and on-plate geometry; $\mathrm{Re}\,Y_H$ with the 5.3
  elements positive definite at 7 frequencies; a 32-port board bank driven at random closes
  its balance to $10^{-12}$; validation, with 425 layouts swept (5 bass/treble splits x every
  `first_treble_note`): each accepted one gives every segment a key; T5: no allocation in a
  regeneration. `test_board_standin.py` (11): C++ against Python (modes and $(i, j)$ exact,
  frequencies $10^{-14}$, weights and radiation $10^{-12}$ of their scale, $n$ and $R$
  $10^{-12}$); the reference's rocking weights against the same kinematics; C++ and Python
  reject the same layouts (63 of the 425 leave a segment without a key); mean point
  $\mathrm{Re}\,Y \cdot R$ = 1.00 (bridge region), 0.94 (whole plate); segment ports
  1.04-1.43x the M2 board's band mean (1.88e-3 s/kg, 100-1400 Hz); $\mathrm{Re}\,Y_H$ PSD at
  60 frequencies; radiation within 0.58 dB of a numerical Rayleigh integral at 60 m on every
  mode within 60 dB of the strongest; `pmcore.BoardStandinSpec.mics` edits in place and
  keeps its count.
- **Benchmarks** (M2 Pro, release): `BM_BoardStandinGenerate` 176 us (0.26 of a 32-sample
  control tick; 637 us before the separable trig factors), `BM_BoardStandinPlateModes`
  2.35 us, `BM_BoardBank` 1.43 us float / 1.99 us double per sample (227 modes, 32 ports
  driven: 6.8% of a 48 kHz core).
- **ADR-0002's unresolved tables, recomputed** (`artifacts/m3-board/standin_tables.out.txt`;
  old values in brackets). 4.2 $\kappa_h$ medians 0.019 / 0.052 / 0.111 / 0.224 / 0.388
  [0.039 / 0.053 / 0.120 / 0.215 / 0.416], median $|\rho|$ 0.20 / 0.13 / 0.071 / 0.050 /
  0.058 [0.44 / 0.21 / 0.24 / 0.095 / 0.072]; C4 $|Y_{vh}|/|Y_{vv}|$ 0.159 [0.098]. 5.2,
  in band / above: truncated 0.22 at 1.4-2 kHz [0.18]; parallel $R$ 0.51-0.54 / 0.01-0.48
  [0.50 / 0.01-0.46]; series $R$ 2.00-2.03 / 1.00-1.19 [1.86-1.97 / 0.86-1.05]; the
  draft's KV rule 1.05-1.15 / 0.52-0.98 [1.04-1.14 / 0.43-0.86]; the adopted element
  ($f_c = f_N$, $m_c$) 1.11-1.32 / 0.78-1.01. 5.3 medians, 354-1414 Hz: 0.87-0.95 with
  $f_c = f_N$ [0.83-0.90], 0.55-0.76 without [0.52-0.73], 0.76-0.81 at $\pi f_N/2$
  [0.72-0.78], 1.09-1.30 at $f_N/2$ [1.03-1.21]. 5.5: C4 2.1% / 18.4% [1.7 / 14.5], C6
  54.4% / 35.8% [38 / 47], median 3.9% / 20.0% [4.3 / 20.8], max 59.7% / 76.7% [56 / 77].
- **Fixed after review** (`a3f4a06`, `13c196f`, `e2d1a48`). (1) The rocking weights had the
  wrong sign for the header's frame: $\hat z = \hat x\times\hat y$ points down, away from the
  strings, so the cap sits at $\zeta = -\ell$ and moves by $+\ell\nabla w$; the generator
  and the reference used ADR 4.2's $-\ell$, whose $w$ points toward the cap. Now
  $+s_r\ell$; $\kappa_h$, $|\rho|$, passivity and the tables above do not change, only the
  per-segment signs of $\rho$ in the tables' output flip (artifact regenerated). ADR 4.2 now
  says which way its $w$ points. The comments now agree that the default mics ($z > 0$) are
  under the board. (2) `validate()` rejects a layout that leaves a segment without a key
  (`first_treble_note` 23 or 107 did: segments with `first_note` −1 and no strings, and an
  `IndexError` in the Python tables). (3) `pmcore.BoardStandinSpec.mics` returned copies of
  all 4 slots, so a read-modify-write turned 2 mics into 4 and `spec.mics[0].z_m = -2.5` was
  lost; it now returns views of the `mic_count` mics in use. (4) Commit `0cbec18`'s message
  quotes "pytest 309 passed + 2 skipped" and the `BM_BoardStandinGenerate` and
  `BM_BoardBank` timings, but its tree has neither `tests/python/test_board_standin.py`
  (added in `c344c6b`) nor `bench/bench_board.cpp` (`8190589`). At `0cbec18` pytest gives
  301 passed + 2 skipped (rerun on its exported tree), and the benchmark numbers belong to
  `8190589`. The message stays as it is: rewording it would change the SHAs from `0cbec18`
  on.
- **Open.** The ADR's text still carries the draft's numbers (tables above, 182 modes, 377
  kg/s, 0.417/1.424): amending it is yours. ADR 4.3's and 4.4's results that depend on the
  sign of $\rho$ against the hammer's tilt (the lumped $\rho = \pm0.3$ pair aside: the
  88-key table and C4's aftersound level) come from the draft's scripts, which use $-\ell$
  with A0 at small $y$ (`bridge-hb/eig_polarization.py`, `adr0002-final/a1`,
  `verify-energy/r2/b2`): the opposite sign in this frame. A1 should fix the tilt's sign in
  this frame and rerun them. The crown's membrane modulus ($E_L$) and the mic pair are
  placeholders; the pair sits under the board ($z > 0$), and $z < 0$ puts it over the board
  (for M3, without a lid, only the output polarity changes). At the mics' 2.56 m the
  far-field weights are off by a median 1.0-1.9 dB (worst 19 dB on weak modes) against the
  near-field Rayleigh integral. B17's transfer check: a segment's port and two of its keys'
  points first differ by 3 dB at a median 403 Hz (third-octave means). No renders yet (the
  board is not in a key).

### Safety limiter (ADR-0002 step I8) — merged as adb5b74

- **Built:** `pm::output::SafetyLimiter` (`core/include/pm/output/safety_limiter.hpp`;
  DESIGN.md L282-L283, ADR-0002 question 9 (a), spec map B22). `Engine::process()` runs it on
  both outputs once the instrument has rendered the block, so PM Piano and every render
  through the facade get it, and the plugin still does no DSP. At or below the knee
  (−1 dBFS) it is the identity, bit for bit: the sample is not written. Above it
  $y = \operatorname{sign}(x)\,(k + w\,u/\sqrt{1+u^2})$, $u = (|x|-k)/w$, $w = c - k$: the
  same value, slope and curvature as the identity at the knee, rising strictly towards the
  ceiling $c$ (0 dBFS). ±inf gives ±ceiling and NaN gives 0, so every output is finite and
  within the ceiling. No lookahead, no memory, no latency; the output still does not depend
  on the block split.
- **Stereo: unlinked.** DESIGN.md asks for transparency below −1 dBFS with no lookahead
  (L282-L283), and its outputs are stereo plus per-mic and per-drum outs (L237, L367). Only a
  curve per channel leaves every sample at or below the knee untouched whatever the other
  channel carries; a linked gain would change a quiet channel whenever the other went over.
  Linking keeps the image steady while a shared gain recovers after a peak; this curve holds
  no gain, so it changes only the over samples, and it serves any number of outputs without
  link groups.
- **Parameters:** knee and ceiling (`LimiterConfig`: −60 ≤ knee < ceiling ≤ 0 dBFS, defaults
  −1 and 0), set off the audio thread with `Engine::configure_limiter()`; `prepare()` keeps
  them. They are not host parameters. As with question 8's tolerance, narrowing the 1 dB
  between knee and ceiling later is a value change.
- **Reporting:** `Engine::limiter().stats()` since `prepare()` or `reset()`: samples over the
  knee, non-finite samples, and the peak of the samples over the knee (with none over, the
  output's peak is the input's).
- **Levels and distortion** (a coherent 1 kHz sine at 48 kHz through the header; THD over
  harmonics 2-23, aliases included). The float output departs from the input only above
  −0.991 dBFS and reaches the ceiling at +43.4 dBFS in.

  | Sine peak in (dBFS) | ≤ −1.0 | −0.9 | −0.5 | 0 | +1 | +3 | +6 | +12 |
  | --- | --- | --- | --- | --- | --- | --- | --- | --- |
  | Peak out (dBFS) | unchanged | −0.900 | −0.549 | −0.281 | −0.091 | −0.020 | −0.005 | −0.001 |
  | THD (dB) | −157 (float floor) | −97 | −54.5 | −38.4 | −26.1 | −17.6 | −12.8 | −9.0 |

- **Tests:** `test_safety_limiter` (6 cases, 1 s): the identity on every float from knee/2
  to the knee and on every 61st bit pattern below, both signs, through `limit()` and
  `process()`; monotonic, odd and never louder on all 68.9 M floats from the knee to 256;
  finite and within the ceiling on every 4099th bit pattern (4093 NaN payloads among them, no
  infinity) and on ±inf;
  just above the knee the deviation from the identity is $-h^3/(2w^2)$ (value, slope and
  curvature continuous), and the slope stays in (0, 1] with no kink up to +12 dBFS;
  statistics; bad configs refused, three other knees and ceilings hold. `test_engine`: the
  facade's outputs equal `limit()` of the rendered samples bit for bit (random blocks, in
  place, a null output), and the quiet channel stays untouched while the other is over;
  B24 with the limiter engaged (+12 dB and a 24-key ff chord: 13 772 of 96 000 samples over
  the knee, output peak −0.0006 dBFS) for blocks of 1, 7, 32, 128 and 1024, random splits and
  the in-place sidechain. `test_realtime`: T5, no allocation with the facade's limiter
  engaged and on inf and NaN. `ctest --preset dev` 173/173; pytest 301 passed, 2 skipped;
  GCC 16 with `-Werror` 173/173. ASan with UBSan (Debug), RealtimeSanitizer (Homebrew LLVM
  23, `-Werror`) and the PM_DOUBLE build pass `test_safety_limiter`, `test_engine` and T5.
- **Cost** (release, per 128-sample block): BM_SafetyLimiter (stereo, two 512-byte copies
  included) 34 ns with nothing over the knee, 367 ns for a +3 dBFS sine (56% over), 550 ns
  with every sample over. BM_EngineStub 0.732 / 5.68 / 42.70 µs before the limiter and
  0.749 / 5.80 / 42.64 µs with it (0 / 10 / 88 keys; the 0-key figure moves by about 0.1 µs
  with code placement alone). The first wiring cost about 0.1 µs more: a running peak kept
  the scan scalar, and its benchmark had let the compiler drop that peak. Fixed in 4a1116e.
- **Open:**
  - pmrender reaches the facade at step A7; until then its string-key renders stay
    unlimited float32, which analysis wants.
  - Neither PM Piano nor pmrender reports the statistics yet (A7, A9).
  - NaN becomes silence at the output only: a NaN inside the instrument stays until a reset
    or the energy monitor (DESIGN.md L281, not yet built).
  - The ceiling bounds sample peaks. Inter-sample peaks can pass 0 dBFS after
    reconstruction; a ceiling below 0 dBFS would leave a margin, as a value change.
  - Above the knee, an output can differ by one float step between targets with and without
    FMA (`pm::fmadd`); at and below the knee it is the input on every target.
- **Renders:** none. The stub's sines are not a piano; the ff chords of step A7 are the
  listening check.

### Case bank and action impactors (ADR-0002 step I7) — merged as bba6862

- **Built** (B20; DESIGN.md L227-L230 and L447; no rim coupling, question 7):
  - `core/include/pm/assemblies/case_bank.hpp`, `core/src/case_bank.cpp`: a placeholder case
    description generated at plan time (arena, no allocation), as the board stand-in's is. 64
    modes log-spaced over 80 Hz-4 kHz (83-3844 Hz after the seeded jitter, each inside its own
    log step), $\eta$ from 0.02 to 0.05 with $\log f$ (T60 1.31 s at 83 Hz to 11.5 ms at
    3.8 kHz), modal mass 60 kg; shapes along the keyboard $a_n\sqrt2\cos(\pi j_n y +
    \theta_n)$ with a beam-like order $j_n \approx 6\sqrt{f/f_\max}$ on 6 keybed ports, 3 rail
    ports (backcheck and rest rail) and the lyre port; mic radiation as compact baffled
    sources, $\rho_0 S_n D_{mn}/(2\pi r_m)$ on the modal acceleration, for the board
    stand-in's two default mics (2.99 and 2.82 m from the case's acoustic centre, under the
    keyboard). splitmix64 from a seed: renders are deterministic. `init_case_bank` adds one
    port per mic whose flow difference over a step is the mic's pressure.
  - `core/include/pm/assemblies/case_noise.hpp`, `CaseNoise<T>`: rigid impactors on
    Hunt-Crossley felts (`contact.hpp`'s law and scalar Newton) against a point of the case,
    two keybed or rail ports interpolated by the key's place, or the lyre:
    - key bottoming: key + wippen + finger at the key front, 60 g, at the hammer's throw speed
      over an action ratio of 5 (B20), on punching felt (2000 N at 1 mm, $\alpha$ 3,
      $\lambda$ 0.3 s/m);
    - hammer return: the caller's hammer mass and the speed StringKey's backcheck catches it at
      (today it books that energy as dissipated, `string_key.hpp:371-377`), on the rail felt
      (600 N at 1 mm, $\alpha$ 2.2, $\lambda$ 1.0 s/m);
    - pedals (three placeholders: 0.8, 0.3, 0.5 kg on 3000 N felt stops): press on the down
      stop, release on the up stop (the lyre row's sign flips).
    An impactor starts two samples of travel from its felt (as `StringKey::strike`) and is
    caught once the felt is open and it no longer approaches: its rebound energy is booked as
    dissipated (finger, backcheck, foot). Every value is a placeholder until M10.
  - Per step: the case's free pass, the impacts' free compression increments, the forces,
    the case's efforts, the impactors and compressions advanced with the actual flows (the
    cluster's scheme, ADR-0001 5.3-5.4). A lone contact takes the scalar Newton retried as the
    cluster retries one; several (a chord) take scalar updates for poor warm starts, a joint
    Newton with backtracking judged on the joint residual and the cluster's tolerance, then
    Gauss-Seidel sweeps if it stalls (each sweep is an exact coordinate step of a strictly
    convex dual, so the sweeps converge). An impact in flight joins the solve when the others'
    forces would close it. 24 slots; one more impact steals the oldest (its energy booked).
  - Interfaces for A5: `key_bottom(note, key_speed, offset)`, `hammer_return(note,
    hammer_mass, hammer_speed, offset)`, `pedal_impact(pedal, press, speed, offset)` with the
    engine's timing rules (an offset past the block takes effect at the next block's start,
    before its own events); `process(mics, n)` writes each mic's pressure [Pa] before the
    distance delay $r_m/c$, which A5 applies when it mixes the case into the board's mics;
    `CaseNoiseSpec::key_speed_for_hammer`. `string_key.hpp` is unchanged.
  - Sleep under the −110 dBFS output bound (B23): ModalBank's own sleep (hold 50 ms, quiet
    ports) with the energy `case_sleep_energy()`: in free decay
    $|a_n| \le (\Omega_n + 2\Sigma_n)\sqrt{2E_n/m_n}$ at every later step (the trapezoidal
    step's mean acceleration with the mapped $\Omega$, $\Sigma$), so with
    $g_{mn} = |r_{mn}|(\Omega_n + 2\Sigma_n)\sqrt{2/m_n}$ Cauchy-Schwarz bounds each mic by
    $\|g_m\|\sqrt E$. `output_scale_fs_per_pa` (placeholder 1 FS/Pa) is the largest gain the
    output path may apply; A5 sets it from its mic and case-level gains. Asleep with nothing
    in flight, `process()` writes zeros and nothing else (10.5 ns per 64 samples).
  - Bindings (`bindings/python/case_noise.cpp`): `pmcore.case_bank()`, `pmcore.CaseNoise` and
    `CaseNoiseD`. `tools/pmtools/render/case_demo.py` renders the listening scene below.
- **Tests:** `test_case_noise` (13 cases, 4151 assertions): the description (log steps,
  $\eta$, decay, orders, shape and radiation bounds), determinism, validation (a case per rule),
  sizing; `init_case_bank`'s weights, mic ports and symmetric $Y_0$; the sleep bound in free
  decay from worst-case states at $E_\text{sleep}$ (velocities aligned with mic 0, positions,
  alternating signs): every mic stays at or below −110 dBFS for 1 s (loudest −112.3, −111.0
  and −122.8 dBFS: the bound is nearly sharp for the aligned states; the test asks for 12 dB);
  invalid specs and events, the queue (offsets, order, overflow, reset); T3 over 32 scenes
  (keys at notes 21/60/108 × velocities 1/64/127, hammer returns 0.2-8 m/s, every pedal
  pressed and released, a 10-key chord at one sample, a spread chord, 8 keys with their hammer
  returns and a pedal): per-step balance below $10^{-9}$ (worst $5.2\times10^{-12}$, the
  mixed scene), zero solver failures, cumulative books injected = stored + booked out to
  $10^{-9}$, every felt's actual dissipation $\ge 0$, and the stored energy never above the
  energy injected so far (passivity); float banks to $10^{-5}$; louder thump at ff: peak
  force, radiated energy over 30 ms and peak pressure strictly rising over velocities 1-127
  (step 7), +22.2 dB of thump energy from velocity 20 to 120 (B20 asks $\ge 20$ dB), and
  hammer returns and pedals rising with speed; block-size invariance (blocks 1, 7, 32, 33,
  64, 480 and the audited path, bit-identical); sleep after an ff key bottom with every
  sample of the 50 ms before it below −110 dBFS, the discard at most $E_\text{sleep}$, the
  idle path, and an exact wake (the same output as a fresh case at the same tick phase);
  stealing with the books closed; and A5's hammer-return wiring done by hand on the M2 key:
  the energy its backcheck discards is exactly what `hammer_return` injects. T5 in
  `test_realtime` (a chord, its returns, pedals, steals, sleep and reset, audited and not).
  `tests/python/test_case_noise.py` (5). ctest 199/199, pytest 317 passed + 2 skipped. The
  case tests and the case T5 also pass under the asan preset (ASan + UBSan), under
  RealtimeSanitizer with Homebrew clang and `-Werror` (`-Wfunction-effects`; the CI rtsan
  job's setup), and with GCC 16 and `-Werror` (the gcc job's).
- **Benchmarks** (M2 Pro, release, median of 3; new, no existing benchmark touched):
  `BM_CaseBank<float>` 8.93 µs per 64 samples, 140 ns per sample, 0.67% of a core at 48 kHz
  while the case rings (64 modes, 12 ports; 12.6 µs with the first draft's 15 ports and
  per-sample slot scans), `<double>` 12.46 µs; `BM_CaseImpact<float>` 23.5 µs per ff key
  bottom over its 64 samples (flight, contact, rebound), `<double>` 26.9 µs;
  `BM_CaseChord<float>` 252 µs per 10-key chord (64 samples, joint solves); `BM_CaseIdle`
  10.5 ns per 64 samples.
- **Numbers** (each event alone, double; peak and energy over the first 30 ms of both mics;
  the case's share of the impact energy when the impactor is caught):

  | Event | Speed (m/s) | Peak force (N) | Contact (ms) | Peak (mPa) | Case share |
  | --- | --- | --- | --- | --- | --- |
  | Key C4, velocity 20 | 0.148 | 13.4 | 3.42 | 2.47 | 2.2% |
  | Key C4, velocity 80 | 0.478 | 74.8 | 1.94 | 13.3 | 2.9% |
  | Key C4, velocity 127 | 1.200 | 278.5 | 1.27 | 38.7 | 3.2% |
  | Six-key chord, velocity 100 | 0.708 | 763 (sum) | 1.62 | 112.7 | 14.2% |
  | Hammer return, 8 g | 0.5 / 3.0 | 14.4 / 172 | 1.15 / 0.79 | 1.7 / 21.2 | 0.36% / 0.30% |
  | Damper pedal press / release | 0.25 / 0.30 | 148 / 190 | 3.65 / 3.38 | 35.6 / 43.7 | 28% / 29% |
  | Una corda press | 0.15 | 106 | 5.08 | 17.7 | 15% |

  An ff key thump peaks at 38.7 mPa at the mics (−28.3 dBFS at the placeholder 1 FS/Pa).
  The case falls asleep 2.15 s after an ff key bottom; the loudest sample of its last 50 ms is
  −150 dBFS: the bound is sharp only when the energy sits where $g$ is large, and late in a
  decay it sits in the slow low modes while $\|g\|$ is set by the high ones, so in practice
  the case sleeps about 40 dB under the −110 dBFS it guarantees.
- **Renders:** `artifacts/m3-case/case_impacts.wav` (stereo, the two mics, normalised to −6
  dBFS: 4.45 FS/Pa), `case_impacts_mic0.png`, `case_impacts_mic1.png`, `case_impacts.json`
  (`uv run python -m pmtools.render.case_demo`): C4 key bottoms at velocities 20, 50, 80,
  110, 127; a six-key chord at velocity 100 with its hammers' returns 20 ms later; hammer
  returns at 0.5, 1.5 and 3 m/s; damper pedal press and release; una corda press and
  release. Books over the render: 0.436 J injected, 0.236 J in the felts, 0.170 J caught,
  0.030 J in the case's damping; asleep 2.2 s after the last event; zero solver failures
  (114 joint solves); the float build's worst per-step balance $1.1\times10^{-7}$. The
  thump's bandwidth grows with velocity (the felt's contact shortens from 3.4 to 1.3 ms),
  and the pedals' long contacts stay below about 1 kHz.
- **Open:**
  - Question 13 rested on a hammer-return contact between a sub-stepped hammer and the case
    (a multirate interface). This design hands the caught hammer's mass and speed to the case
    at the base rate, so no multirate contact is needed; A5 follows Q13 (no hammer return for
    sub-stepped keys) unless you want it for them too.
  - A5 books the backcheck's caught energy as moved into the case, not dissipated, in the
    piano's audit; it calls `key_bottom` at the throw (B20: note-on) and takes pedal speeds
    from the controller's rate.
  - Levels: the radiating area (0.05 m²) and the output scale are guesses. The case's level
    against the strings is set at A5/A7 by listening (B26's case level).
  - Cost: 0.67% of a core while the case rings, mostly the bank's flows on 10 contact ports
    that matter only during impacts. Options: fewer ports, or a ModalBank port mask (a
    change to the shared bank kernel, so not here). A per-mode bound at control rate
    ($\sum_n g_{mn}\sqrt{E_n}$, about 10 ns per sample) would sleep the case about 0.9 s
    sooner than the energy bound; the board (A5) would gain more from it.
  - DESIGN.md L597's M10 table list has no case table (spec map B20); adding one is a
    DESIGN.md change for you to decide.

### Case noise fix: an empty block's events (ADR-0002 step I7) — merged as bba6862

- **Defect** (found in review): `CaseNoise::process(mics, n)` returned at once for n <= 0,
  before the end-of-block carry-over that moves the events past a block to offset 0. A queued
  event kept its offset into the next block: `key_bottom(60, 1.0, 5)`, `process(0)`,
  `process(400)` sounded from sample 7 instead of 2, after that block's own offset-0 events
  instead of before them, so the output depended on whether the stream held an empty block.
  The header's timing rule (an offset >= n takes effect at the next block's start, before its
  own events) and engine.hpp (a block of n = 0 applies its events at `sample_time()`) both ask
  for the carry-over. The engine never renders an instrument with n = 0, so only a direct
  caller could hit it: A5 forwarding an empty block, or the Python binding.
- **Fix** (`case_noise.hpp`): n <= 0 moves every queued event to offset 0, in order, through
  the same `carry_over()` as the end of a block; a negative n counts as 0, as in
  `Engine::process`. The n > 0 path is unchanged, and so is `artifacts/m3-case/case_impacts.wav`
  (its renderer never passes an empty block).
- **Tests:** `test_case_noise` "a block of n = 0 applies its events at the next block's start,
  before its own": key A at offset 9, an empty block (n = 0, then n = −3), key B at offset 0,
  against A then B at offset 0 of one block, with 24 slots and with 1 slot (B steals A's slot,
  so the order at one sample is heard: A then B and B then A differ). Before the fix 4 of its
  26 assertions failed (the four output comparisons); after it all pass.
  `test_case_noise.py::test_empty_block_applies_its_events_at_the_next_block_start` (the
  review's reproduction, first sound at sample 2) failed before (796 of 800 samples differ)
  and passes after. The case T5 in `test_realtime` now also runs an empty block with an event
  queued. `test_case_noise` 14 cases, 4177 assertions; ctest 200/200, pytest 318 passed + 2
  skipped; the asan preset (ASan + UBSan) 198/198, with `test_realtime` rerun after the T5
  change; RealtimeSanitizer with Homebrew clang and `-Werror` 198/198; the double preset
  198/198; `test_case_noise` and `test_realtime` with GCC 16 and `-Werror`.
- **Benchmarks** (M2 Pro, release, interleaved A/B builds of `bench_case.cpp`, median of 5,
  before → after): `BM_CaseBank<float>` 8.917 → 8.920 µs, `<double>` 12.10 → 12.06 µs;
  `BM_CaseImpact<float>` 23.44 → 23.43 µs, `<double>` 27.06 → 26.50 µs;
  `BM_CaseChord<float>` 250.3 → 248.6 µs; `BM_CaseIdle` 10.30 → 10.51 ns. Within noise.
- **Open:** none. **Renders:** none new.

### High-band FDN tail (ADR-0002 step I6) — merged as ea4be35

The board's diffuse field above its modal bank as a standalone resonator (ADR-0002 5.5, 5.7,
8.3 B21; tests 9.3 item 4). The bridge's high-band elements feed it at step A1.

- **Code.** `pm::FdnTail<T>` and `pm::FdnDriveHighpass<T>`
  (`core/include/pm/resonators/fdn_tail.hpp`, `core/src/fdn_tail.cpp`). Sixteen delay lines,
  distinct primes around $nf_s/16$ whose sum is $nf_s$ to 2 samples (6326 at 48 kHz and
  12654 at 96 kHz for the stand-in), 16 x 16 Hadamard feedback scaled by 1/4, one drive per
  line, two orthogonal unit-norm microphone taps. Per line a gain and $K$ first-order shelf
  sections fitted (projected Levenberg-Marquardt) to the per-pass target
  $e^{-\pi\eta f m_i/f_s}$, i.e. $T_{60} = 3\ln 10/(\pi\eta f)$, over $2f_N/3$ to 16 kHz;
  below the band the floor (default $f_N/4$) caps every line at its floor target at every
  frequency, stored coefficients included. $K$ is the fewest sections meeting the 5%
  tolerance (a parameter), else the best count found (`fdn::choose_sections`): 5, 5 and 8
  for the stand-in at 44.1, 48 and 96 kHz (fit error 1.8%, 3.4%, 4.7%). The drive's
  high-pass is fourth-order Butterworth at $f_N$ (−24 dB at $f_N/2$). Per step
  $E^+ - E = T\|u\|^2 + 2T\,y\cdot u - D$ (`FdnAudit`); the input term equals
  `drive_energy`, which the bridge will book, bit for bit. Design off the audio thread,
  nothing allocated after `init`.
- **Review fixes** (three rounds). `line_lengths` refuses a set more than 2 samples off the
  total (2b438b7); `line_gain` stays finite at Nyquist (e72f659); the floor bounds every
  line at every frequency, each stored section passing at most 1 at DC (c15de48);
  `fit_loss`'s bounds never cross (a floor target below $e^{-50}$ gave `std::clamp` inverted
  bounds, which hardened libc++ aborts on), and a count search whose errors are all
  infinite still keeps a design (eta 1 with a 23 kHz floor gave NaN coefficients) (e5277fc);
  the count rule is `fdn::choose_sections`, tested on its own (e11e8c0); the stored
  sections' round-down is tested where $1 - p - b_0$ rounds (`fdn::store_shelf`, bf58302); a
  test helper no longer reads indeterminate ints (ac5563b). Third round: `fit_loss` keeps
  its bounds where no start has a finite cost (`w_floor` $= +\infty$ gave gain 1 against a
  cap of 0, and a loss factor below about $10^{-161}$ identity sections whose infinite
  storage weight made the energy and the audit NaN) (6bc5957); `configure` refuses a network
  whose loss fit `fit_loss` refuses (the least subnormal eta, a subnormal `fit_lo_hz`: NaN
  coefficients) (6a180fe, 2f3e865). The review's surviving mutants F5, F7, F8 and F11 now
  fail tests, and so do the third round's M1 to M6 and N1 (equal costs replace). M2 is not
  equivalent, as 2f3e865's message says: the model also makes a cost NaN (the corner weight
  overflows for a pole below $e^{-354.9}$ where $\tan^2(w_{lo}/2)$ has underflowed: $0\cdot\infty$),
  which only direct `fit_loss` calls reach; a fourth-round test pins both.
- **Tests.** `test_fdn_tail` (25 cases, plus the hidden `[fdn-measure]`): line lengths
  (distinct primes; ok only within 2 samples, 0 refused and 0 wrong over every 7th board
  total from 4000 to 20000 at 3 spreads and 4 seeds); the stand-in's delay, taps and
  refusals; per-pass attenuation within the tolerance + 0.1% at 201 band frequencies, at
  44.1, 48 and 96 kHz; the count rule on 13 error sequences, and 96 kHz, $n$ 0.1318,
  $\eta$ 0.01 meeting 5% (K 8, 1.82%; one stall used to leave it at K 6, 5.8%) with the
  stored network realizing the reported error to $10^{-4}$; no line above its floor
  target from DC to Nyquist (7 boards, float and double); stored sections pass at most 1
  at DC exactly (24 000 float sections where $q - b_0$ rounds in 3699, nearest would round
  up in 1847; 240 000 more over the fit's range); a DC load with one section loses all but
  $10^{-6}$ in 1 s; `line_gain` finite and non-increasing to Nyquist; `fit_loss` against
  the reference fits (2.7%, 5.0%, 2.9%) and with floor targets below $e^{-50}$ or a band at
  Nyquist; eta 1 with 5 and 23 kHz floors; `fit_loss` where no start has a finite cost
  (`w_floor` $+\infty$, $c\,w_{floor}$ overflowing, $c$ $1.7\cdot10^{-198}$, $1.7\cdot10^{-308}$
  and the least subnormal: bounds kept, `max_rel_error` infinite or at least the error at
  the band's edge); eta $10^{-12}$ to $10^{-310}$ (fit errors $4.2\cdot10^{4}$ to
  $2.3\cdot10^{303}$; passive, finite energy and audit, 4800 driven steps each balanced
  within 64 rounding units); the least subnormal eta and a subnormal `fit_lo_hz` refused,
  with $K$ searched or given; lossless conservation (drift over 200k steps
  $2.5\cdot10^{-16}$ double, $-8.5\cdot10^{-8}$ float); the per-step balance within 64
  rounding units; input energy bit-exact; the drive high-pass; per-band decay within 10%;
  block-size independence, bit for bit; seed determinism; coupling under 1% of the input
  for broadband noise. `test_realtime` `[fdn]`: T5, nothing allocated. `ctest --preset dev`
  189/189, pytest 301 passed (2 skipped); the asan (ASan and UBSan), rtsan and double jobs
  of `scripts/ci_local.sh` 187/187 each, gcc (g++-16, `-Werror`) 189/189; clang-tidy
  reports nothing on the lines changed in review.
- **Measured** (`[fdn-measure]`, 48 kHz). $T_{60}$ / target 1.028, 1.016, 1.021, 1.017,
  1.010, 0.990 at 1.5, 2, 3, 4, 6, 8 kHz; from about 10 kHz the decay is shorter than two
  passes and the energy fit reads short (0.78 at 12 kHz), where the per-pass test holds
  instead. Coupling over 2 s of high-passed noise −0.0001 of the input; tones on every line
  do not average out (+0.21, −0.16, +0.054, +0.002 at 1.7, 2.5, 4.1, 7.3 kHz). On 108 boards
  ($n$ 0.1056-0.1920, $\eta$ 0.01-0.03, 44.1/48/96 kHz, seeds 1-3): 6.81 sections on
  average, no line above its floor target, DC loss 1-2.1 times the floor's.
- **Benchmarks** (release, M2 Pro, median of 5 interleaved rounds). `BM_FdnTail<float>`
  26.5 ns/frame at 48 kHz (0.13% of a core, 5 sections), 18.2 without loss filters, 31.8 at
  96 kHz (8 sections, 0.31% of a core); `BM_FdnTail<double>` 38.0; `BM_FdnDriveHighpass`
  6.5 ns/frame (16 lanes); `BM_FdnConfigure` 13.8 ms at 48 kHz, 28.9 ms at 96 kHz.
- **Open.**
  - Nine of the 108 boards miss the 5% tolerance, all at 96 kHz ($n$ 0.1056 at $\eta$ 0.01;
    0.1664 and 0.1920 at 0.03, up to 13.9% with 12 sections): more sections or another
    section form, if T9 or listening asks for it.
  - A floor target below the smallest double (eta near 1, a floor near Nyquist) gives a
    line that passes nothing and an infinite `fit_error()`.
  - Small loss factors are fitted badly. The stand-in at 48 kHz misses 5% at eta 0.001
    (5.8%; 1.2% at 0.003) and is 72-86% off from $10^{-4}$ to $10^{-7}$: a section steps by
    at least 0.1 neper (its zero at least $e^{0.1}$ above its pole), more than the band's
    whole ramp there. Further down the error grows as $1/\eta$ (3.2 at $10^{-8}$), as even
    the most transparent section loses about $10^{-5}$ neper per pass at 16 kHz.
    `fit_error()` reports it and the network stays passive; DESIGN.md's range is 0.01-0.03.
  - A sanitizer job with `_LIBCPP_HARDENING_MODE_DEBUG` would have caught the inverted
    clamp; not added (a CI change, for review).
  - Renders: none yet; the tail sounds from step A1, when the bridge drives it.

### Contiguous-mode layout (question 10) — done, merged as d423ea6

`StringLayout<T>` (`core/include/pm/resonators/string_layout.hpp`) stores many
Craig-Bampton strings' modes in one struct-of-arrays store, each string a segment padded
to a multiple of 8 (segments start on 32-byte boundaries). The Cluster groups consecutive
strings with one port count into runs and advances them without per-bank calls: strings
with one or two ports take one fused pass per sample (this step's apply and the next
step's free increment, whose sums are reused unless the bank changed), three or four ports
take two passes. The host elimination runs column by column. No compiler contracts
floating-point operations on its own (`-ffp-contract=off` on every GCC-compatible compiler;
MSVC does not contract), and the multiply-adds that fuse are explicit (`pm::fmadd`,
`core/include/pm/fp.hpp`: fused where the target has fast FMA), so equal expressions round
equally wherever they are inlined, on every compiler.
`ModalBank::kMaxPorts` is 32 for the two-axis bridge.

- **Equivalence:** bit-identical to the per-bank path, except two cases found by the
  adversarial review, stated in the code and pinned by tests: in double, a host with 8 or
  more ports and nonzero host-port efforts rounds the elimination differently from
  9f54c5c (1 ulp; float output unchanged), and under flush-to-zero the paths agree up to
  the sign of zero.
- **Defect found and fixed:** a non-finite effort left a layout string's padding NaN, and
  the string never recovered after a reset; such steps now run on the segment's own modes
  (dca2997, test 5800b24).
- **Tests:** ctest 143/143 after merging with the control layer; the asan, rtsan, double,
  gcc, universal, python and python-double jobs passed on the branch; 9 of 9 mutants killed.
- **Not done:** the M2 key stays on per-bank strings (2-6 strings of 44 modes have no
  per-bank overhead to save; padding costs more). Sleep, the two-axis bridge and
  sub-stepped strings are anticipated in the layout but not built (ADR-0002 section 2 lists
  what they need from it).

Benchmarks (release, M2 Pro; independent A/B, 22 interleaved rounds per binary against
9f54c5c, load 3.8-7.3 from other jobs; min / median; % of one core at 48 kHz):

| Benchmark | Before | After |
| --- | --- | --- |
| BM_PianoScaleCluster<float>/230/48 | 35.39 / 36.36 us (169.9% / 174.5%) | 15.43 / 15.88 us (74.1% / 76.2%) |
| BM_PianoScaleCluster<float>/230/96 | 36.87 / 38.02 us | 16.01 / 16.50 us |
| BM_PianoScaleTwoAxisProxy<float>/230/48 (new, cost proxy) | — | 16.83 / 17.40 us (80.8% / 83.5%) |
| BM_JunctionCluster32Proxy<float>/32/300/48 (new, cost proxy) | 16 rows: 1.69 / 1.73 us | 3.51 / 3.58 us |
| BM_StringKey/1/0 and /3/0 (48 samples; min of each) | 10.57 and 25.24 us | 9.57 and 22.18 us (-9% and -12%) |
| BM_ModalBank<float>/16/2 (min) | 23.32 ns | 18.58 ns (-20%) |
| BM_JunctionPrepare<float>/300 (control rate) | 2.43 / 2.50 us | 2.49 / 2.56 us (+2.5% / +2.8%, cause not found) |

The piano-scale scene is the layout's best case: no external efforts, no hammers, dampers
or bridge-board junction solve. Strings and the two-axis bridge together come to about 94%
of a core (estimate, ADR-0002 section 2), so the 70% budget needs the decisions of
ADR-0002 Q2.

### Control layer — done, merged as 8dba018

`core/include/pm/control/`: a MIDI 1.0 decoder (note on and off with 14-bit release
velocity, the CC88 high-resolution velocity prefix, CC120/121/123, omni with a channel
mask), the touch, release and half-pedal curves, a data-driven pedal and damper map
(dampers up to F6, CC64 half-pedal, CC66 sostenuto, CC67 una corda latched at the throw),
and `ControlLayer`, which applies events at their sample and runs control ticks on the
absolute sample count, so its output does not depend on block sizes. The spec map's
proposals are the defaults, as data, pending ADR-0002. The touch curve equals the M2
velocity map bit for bit when no CC88 arrives. Verified adversarially: one defect (a
pre-roll of 1-31 samples could strike before the damper lifted) fixed in 479e06d; the
re-review was clean (11 of 11 mutants killed; asan, rtsan, gcc). Cost: BM_ControlBlock
1.07-4.04 us per 128-sample block (0.04-0.15% of a core). No renders change.

### Engine facade and PM Piano plugin — done, merged as cab701f

- **Engine facade** (`core/include/pm/engine/`, no JUCE): prepare, raw MIDI 1.0 and
  parameter changes queued with their sample offsets, process with an optional stereo
  sidechain, and a parameter table with stable IDs (version 1: 14 exposed, 6 reserved for
  M4; the list is spec map B26's proposal, pending ADR-0002). Control ticks run on the
  absolute sample count; output is bit-identical for any block split. Behind it a stub
  instrument (a quiet sine per held key) until the piano exists.
- **PM Piano** on JUCE 9.0.6: VST3, AU and Standalone with the generic editor, an optional
  sidechain bus (off by default), JSON state v1. Names, AU codes and bundle ID are
  placeholders in `plugin/identity.cmake`. The build never installs a plugin.
- **CI:** a `plugins` job on macOS (pluginval and auval on an AU installed on the runner),
  Linux and Windows, and `plugins-rtsan`; pluginval v1.0.4 pinned by SHA-256 for each OS.
  Locally: `ctest --preset plugins` 19/19 and pluginval at strictness 8 pass on the macOS
  VST3 (10 passes too). The AU, Linux and Windows legs run for the first time on GitHub.
- **Verified adversarially:** two defects fixed with tests (pluginval was skipped on Linux
  and Windows while the jobs passed; a save and reload changed parameter values), then a
  clean re-review.
- **Open:** the facade applies a MIDI offset at or past the block end after the block,
  while the control layer clamps it to the last sample; this is reconciled when the engine
  routes MIDI through the control layer. Bypass still renders the engine.
- **Cost:** BM_EngineStub 0.70 / 5.56 / 43.5 us per 128-sample block with 0 / 10 / 88 keys
  (the stub only).

### Floating-point rules: explicit fused multiply-adds — done, merged as 9447829

The layout's five bit-identity tests (non-finite, asleep segment, random scenes, mixed scene,
flush-to-zero) failed on GitHub's macos-15 runner (AppleClang 17, macos-universal, arm64) from
step 1, and passed with Apple clang 21, Homebrew clang 23 and GCC 16. Under clang's default
`-ffp-contract=on` a multiply-add in one expression becomes an `llvm.fmuladd` that the
optimizer may keep fused or split: the loop vectorizer turns an fmuladd reduction into a vector
product and an in-order sum, unfused, so one expression could round two ways in two callers.
Turning contraction off alone cost 21-27% (BM_PianoScaleCluster<float>/230/48 15.8 -> 19.2 us).

- **Fix:** `pm::fmadd` (`core/include/pm/fp.hpp`) is `std::fma` where `<cmath>` reports fast
  FMA for the type (`FP_FAST_FMAF`, `FP_FAST_FMA`: arm64, x86-64 built for FMA) and
  `a * b + c` elsewhere (x86-64 without FMA, MSVC). 153 multiply-adds in 14 core files use it,
  each where Apple clang 21 contracted (with contraction on, no `llvm.fmuladd` is left in the
  core's -O0 IR): the mode kernels 42, ModalBank 14, simd 2, the Cluster 44 (host elimination,
  junction and contact solves), CBString 13, the contact law 8, the dense solves 7, StringKey
  1, and 22 in coefficient design, string modes, tables, control curves and the stub piano.
  `pm_fp_rules` gives `-ffp-contract=off` to every GCC-compatible compiler (clang-cl through
  `/clang:`); MSVC's `/fp:precise` has not contracted since Visual Studio 2022.
- **Output against 98f9b10** (Apple clang 21, release): the audio of string_key_a0, _c4, _c7,
  _c4 `--hq` and _c4 with a MIDI file is bit-identical, and so is their telemetry except c4's
  bridge force (max |d| 9.3e-10, 6.3e-11 of its peak: a six-term sum the old optimizer had
  compiled partly unfused). The piano-scale cluster state after 24000 steps is bit-identical
  in float (layout, per-bank, two-axis proxy); in double it differs in the last bits (30032 of
  30188 values, at most 1.4e-17, 9.6e-15 of the peak), where 98f9b10's vectorizer had split
  reductions of the double instantiation (ModalBank's Y0 and port-displacement sums among
  them). GCC 16 (-O2) and Homebrew clang 23 (-O3) now give the Apple clang 21 state exactly,
  float and double; at 98f9b10 GCC 16 differed in every hash.
  No renders to listen to: the audio does not change.
- **Tests:** a new test checks the rules (`kFastFma` follows `FP_FAST_FMA*`, a test
  translation unit does not contract, fmadd fuses exactly where FMA is fast; float and
  double), and the host-elimination test takes its rounding from `kFastFma`. ctest 164/164;
  pytest 301 passed, 2 skipped; `scripts/ci_local.sh` gcc 164/164, asan 162/162, rtsan
  162/162, double 162/162, universal 164/164 and all 11 test binaries under Rosetta; Homebrew
  clang 23 release with -Werror 162/162 (without fuzz-full).
- **Confirmed:** GitHub's macos-15 run (AppleClang 17) passes since ae2c25d. ADR-0001's note
  on the freeze LCP (section 5.4) now reads "without FMA (x86-64 without `-mfma`, or MSVC)",
  as approved on 2026-12-05. On Linux, clang does not predefine
  `__FP_FAST_FMA*` for x86-64, so glibc leaves `FP_FAST_FMA` undefined and a clang build with
  `-mfma` would not fuse (no build uses `-mfma`).

Benchmarks (release, M2 Pro, 8 interleaved rounds at 0.5 s, load 2.0-2.6; median):

| Benchmark | 98f9b10 | m3/fma |
| --- | --- | --- |
| BM_PianoScaleCluster<float>/230/48 | 15.62 us | 15.72 us (+0.6%) |
| BM_PianoScaleClusterPerBank<float>/230/48 | 36.05 us | 36.10 us (+0.1%) |
| BM_PianoScaleTwoAxisProxy<float>/230/48 | 17.07 us | 17.15 us (+0.5%) |
| BM_ModalBank<float>/16/2 | 19.05 ns | 18.85 ns (-1.0%) |
| BM_ModalBank<float>/96/2 | 50.08 ns | 49.04 ns (-2.1%) |
| BM_JunctionCluster<float>/16/300/48 | 1679 ns | 1662 ns (-1.0%) |
| BM_ContactSolveWarm | 54.91 ns | 55.40 ns (+0.9%) |
| BM_StringKey/1/0 | 9844 ns | 9722 ns (-1.2%) |
| BM_StringKey/3/0 | 22.55 us | 22.82 us (+1.2%) |

Every difference is inside the rounds' spread (2-6%), and an earlier 12-round run at 1 s of
the same binaries put PianoScaleCluster, PianoScaleClusterPerBank, ModalBank/96/2 and
JunctionCluster within 0.2%. Over the whole suite (38 benchmarks, 3 rounds) the minima are
within 2.5%, and a 10-round rerun of the largest differences put them within 0.6%, except two:
BM_JunctionPrepare<float>/300 is faster, 2.53 -> 2.48 us (-2.0%), and BM_ControlBlock/0
slower, 1076 -> 1169 ns (+8.6%), though its code (the benchmark loop and
`ControlLayer::apply`) is the same instructions in both binaries; with 64-byte function and
loop alignment in both builds it is 1089 -> 1084 ns, so code placement.

**Next, after your review of ADR-0002:** the steps of its section 8.4: the two-axis
segment system, the host-block rebuild service, dampers, sleep, then the piano builder.

### Python side of the piano (ADR-0002 step I4) — merged as 85db871

Python only (`tools/pmtools`, `scenes/`, `tests/python`); nothing needs the engine's piano,
which steps A5 and A7 build and bind.

- **Scene versions.** `pm-scene/1` (silence, string_key) is frozen: its scenes validate and
  render as before. `pm-scene/2` adds the piano assembly, `control` events and a `channel`
  (0-15) on events. Control events need a piano; a piano's note events name their note and
  take no strike or `speed_mps` (a hammer speed has no MIDI message). The schema's `schema`
  property became an enum of the two versions, so `test_scene.py` checks that enum instead
  of a const: the one edit to an existing test.
- **Piano assembly** (`tools/pmtools/render/piano_scene.py`, `scenes/piano.json`): keys
  (unison `"table"` or 1-3, string and hammer overrides, per-key overrides keyed by note),
  touch, dampers (keys up to 89 damped by default, strength, release ramp), pedals (sustain
  with bite, width and smoothing; sostenuto with mode, catch lift and release velocity; una
  corda with felt factor; controllers other than 88 and 120-127), board (plate, bridges,
  air), mics (1-4), case and FDN (ADR-0002 B20 and B21 placeholders), sleep. Every block is
  optional. One table gives the schema fragment (a test holds the packaged schema to it,
  descriptions aside), the hand validation and `piano_config()`, which fills in every
  default and names the field of a cross-field error (segments over 16, margin, string
  direction, Poisson product, case ranges). The defaults are tested against the core's:
  `curves.hpp`, `control_spec.hpp`, `midi.hpp` and `piano_params.hpp` (read by regex) and
  `BoardStandinSpec` through pmcore.
- **MIDI on the render path** (B11, B24, B25). `read_midi` reports a note-on of velocity 0
  as a release at 64 (it reported 0) and drops the CC88 prefix that note-on consumed without
  effect, so its events decode as the file's own messages do. `scene_events` passes control
  changes and channels through and keeps events at one time in the given order (scene
  first, then file order); it sorted note-offs first, which moved a note-off past its CC88
  prefix. `keyboard.py` mirrors the control layer's decoder and key state for reports and
  tests: omni, notes outside 21-108 ignored and reported, restrikes, the first note-off
  releases, 14-bit (release) velocities with CC88, CC120/121/122, CC123-127 releasing at 64;
  `message()` gives the MIDI bytes the A7 renderer will push to the facade. string_key and
  silence scenes ignore control events (filtered before the length and warnings, skipped
  before the key advances). `pmrender` refuses a piano scene with exit 2 until A7.
- **T19 files** (`tools/pmtools/render/t19.py`; `python -m pmtools.render.t19 --out DIR`):
  integer ticks (1920/s) from a SplitMix64 stream, so a seed gives the same bytes anywhere.
  *typical* 239 notes in 29.7 s (8.0/s) over 36-84, velocities 40-90, held 0.1-0.5 s, CC64
  1.5 s down and 0.5 s up, release velocity 64; *dense* 190 ff notes (19.4/s) over 21-108
  held 50-200 ms plus 10-note ff chords at 1, 3, 5, 7 and 9 s, CC64 down throughout. No key
  is struck while down. Committed as `tests/python/data/t19_{typical,dense}.mid` (2260 and
  1964 bytes); the tests regenerate them byte for byte.
- **T9 helpers** (`tools/pmtools/analysis/t9.py`): key energy summed over strings at the
  sample 200 ms after C4's contact onset; held half within 40 dB; damped half as amended by
  question 4 (C3 at least 20 dB, its partial 2 at least 30 dB, below the held run's).
- **Checks.** String_key and silence renders at 75ee2b0 and now are bit-identical in audio,
  telemetry, length and stderr: a0, c4, c7, c4 and c4_midi with a MIDI file holding CCs,
  CC88, velocity-0 note-ons and a trailing CC, c4_midi `--hq`, silence. 13 of 13 mutants
  killed (the reader's 64 and prefix drop, the old sort, the string_key filter, prefix
  consumption by velocity 0, by notes out of range and by CC121, restrikes, releases of keys
  up, piano strikes, CC88 as a pedal, the margin check, velocity-0 notes counted as ignored).
- **Review fixes.** (1) This entry had replaced the M0-M2 review checklist's separator and
  heading; both are back, below it. (2) An override keyed `"60\n"` passed both validators
  (in Python's `re`, which python-jsonschema uses, `$` also matches before a final newline;
  in ECMA-262 it does not), and `piano_config`'s `int()` made it note 60, silently replacing
  the `"60"` override. The note-key pattern now ends `$(?!\n)`, the key's end in both
  dialects (node agrees: the 88 keys only); the hand check uses `re.fullmatch`; and
  `KeyMap.resolve` reads only keys the check accepts, so no two keys give one note. New
  tests: two bad scenes for both validators, the pattern against 1,529 texts, and 8 texts
  `int()` reads as 60, refused by both validators, `piano_config` and an unchecked `resolve`.
  Reverting the pattern fails 4 of them, reverting `resolve` 8.
- **Tests:** pytest 517 passed, 2 skipped (312 at 75ee2b0; new: test_piano_scene 143,
  test_scene_events 36, test_t9 18, test_t19 7, and test_scene's reference-scene check of
  `scenes/piano.json`); ctest 185/185 (no C++ change).
- **Benchmarks:** none: no DSP or core change.
- **Renders:** none: no piano to render yet.
- **Open questions:**
  1. The case and FDN blocks name ADR-0002's placeholders before steps I6 and I7 merge.
     Adding fields keeps pm-scene/2 scenes valid; renaming or removing one needs
     pm-scene/3 or a migration, so A5 should settle them.
  2. A piano scene cannot express T9's silent key-down (a damper lift without a throw);
     T9 runs through pmcore (9.6). A scene event for it would be new in A7.
  3. Events at one time now apply in the given order, as the facade applies a sample's
     events in push order. A file that puts a repeated note's note-on before the previous
     note-off at the same tick releases the new note at once, as a host sending the file in
     order would; whether Live reorders such pairs is a check for A9.
  4. `keyboard.py` repeats the C++ decoder's rules in Python. Once A7 binds the facade, a
     differential test on random streams should compare the two.
  5. A scripted CC88 pending when a MIDI file's velocity-0 note-on arrives on the same
     channel at the same time applies to that release (the reader has already turned the
     note-on into a note-off at 64). Only mixed scripted and file prefixes reach this case.
  6. `json.loads` keeps the last of two equal names in an object, so a scene file naming
     `"60"` twice under `overrides` (or any field twice, in either version) keeps the second
     without a word. `load_scene` could refuse repeated names (`object_pairs_hook`); not
     done here, as it changes pm-scene/1 too.

---

## M0-M2 review checklist — done (PR #1 merged on 2026-12-01)

1. Read [ADR-0001](adr/0001-numerical-core.md).
   - Read section 9 (23 questions) and the "amended during M1" notes.
   - Read the sections amended during and after the M2 review: 2.1, 2.3, 3.3, 3.4, 5.4, 7
     and 8, and questions 15 and 18-23. Section 5.4 states every contact-solver number with
     the tree and toolchain it was measured on.
   - M0's definition of done says "ADR-0001 merged". It is committed on this branch and
     waits for your approval.
2. Listen. Files are under `artifacts/m2/`; regenerate them with
   `uv run python -m pmtools.render.ladders --out artifacts/m2`.
   - `ladder_C4.wav`, `ladder_A0.wav`, `ladder_C7.wav`: velocities 10, 30, 50, 70, 90, 110
     and 127, one fresh key per take (no dampers yet), at raw levels.
   - `ladder_C4_normalized.wav`: the C4 ladder loudness-normalized to the same LUFS, so
     only timbre changes. Spectrograms: `spectrograms/C4_v010.png` ... `C4_v127.png` and
     `spectrograms/ladder_C4_normalized.png`.
   - `takes/<note>_v<vel>.wav`: every take on its own. `features.md` and `features.json`
     hold the numbers below for every take.
   - `artifacts/m2-pre-review/` has the same set rendered before the review fixes, for
     A/B listening. The audible change is pitch: each isolated string's first partial is
     now equal-tempered, so C7 drops by 10.4 cents. On the board the bass still sounds up
     to about 7 cents flat (open question 1).
3. Answer the open questions at the end of this file. Questions 1-7 and 18-19 came out of
   the M2 reviews.

---

## M2 review: four adversarial rounds and fixes — done, waiting for review

**Round 1: review.**
- Six reviewers each took one dimension of the M0-M2 code: modes, Craig-Bampton,
  junctions and contacts, real-time/portability/build, test validity, and assembly/Python.
- Two skeptics then checked every non-nit finding. One tried to reproduce it, the other
  to refute it.
- A completeness critic closed the review.
- Result: 50 findings. 34 confirmed, 10 disputed, 6 nits, plus 3 from the critic.
- Five agents fixed them in parallel, each in its own git worktree with disjoint files:
  the contact solver, sleep and Craig-Bampton, CI and build, Python tools, and the piano
  key and tables.
- Every fix has a test that fails before it, unless noted.

**Round 1: what changed**

| Area | Findings | Change | Evidence |
| --- | --- | --- | --- |
| Scalar contact solve | conf11, conf13, crit01 | Classifies the root's side of x = 0 before Newton, so a release from d0 > 0 no longer stalls in log x and reports convergence. Converges only on a finite step whose residual agrees with it. Takes the log-x step only when the felt's elastic slope dominates its damping. | Reviewer sampler: 29 457 false convergences in 709 744 solves -> 0. Overflow input: F = 0 with 0.47 J created -> the root. Damped felt (lambda 0.5-1.0) on keys 88-108: 16 failures -> 0. 120 000 random problems: 0 false convergences. |
| Multi-contact solve | conf12, disp03 | Convergence is judged on the joint residual with every contact's final force. A selective scalar pass is followed by a safeguarded joint Newton (LU of I + diag(Phi')(T/2)B, Armijo backtracking, projection onto F >= 0). The old solve stopped 8-sweep Gauss-Seidel with non-passive forces. | Two stiff walls on one light port: 2 237 and 47 997 failed steps, creating up to 173 E0 -> 0 failures, balance 1e-16. C4 unison-3 strike window 29% cheaper. |
| Energy audits | disp07, conf22 | Each contact's actual work F dd - dV is audited, so passivity is checked on every step, unconverged ones included. The T4 bound is now tol (E0 + W+) + 100 eps sum G. The old 1e-3 sum G let 100x energy growth pass. fuzz-full also runs the double criterion on all 10 000 scenes. | Reviewer cases: negative dampers score 24-567x the new bound, and every pole growth of 2% or more fails (up to 596x; a 1% growth passes, as tol = 1e-2 allows). Defect-free twins score at most 6.3e-4. |
| Validation | conf14, conf07, conf29 | Setters check and return Status. ContactLaw::valid() requires finite parameters. add_string rejects bad ports. StringKey::init validates every spec field and names the bad one. Python raises ValueError naming the field. | A negative damper or felt damping is refused (it used to gain energy). unison = 100000 gave SIGBUS -> ValueError. |
| Sleep | conf00/01/02/03/05/24, nits00 | In a cluster, sleep is refused for string banks, hosts with strings and banks with a rigid port; string sleep is M3 work (proposal in ADR 8). A sleeping bank wakes on any nonzero effort, so no effort is dropped. Per-port quiet thresholds use the corrected sqrt(2 E/(T Y0_pp)). Sleep comes after at least 50 ms of observed quiet. | Reviewer scenes that broke the audit by up to 4e-2 per step can no longer occur. Cluster sleep/wake test: worst per-step balance 6.3e-16. |
| Craig-Bampton | conf04/06/08/09/20, disp01/02 | prepare() requires a positive definite CB mass matrix. required_bytes is exact for bridge-only strings. Cluster::sync_boundaries() puts string ends on a host moved directly. New tests pin G against the constraint-mode series and check causality. | Indefinite mass matrix: NaN in 12.5 ms -> refused. The reviewers' sign and psi mutants now fail two tests. |
| Piano key | crit00, conf30, crit02 | A restrike moves the one rigid hammer and keeps the unison strings' offsets (it used to reset each contact). The table tunes each isolated string's stiff first partial to equal temperament. Keys whose fundamental is not below 0.45 fs are refused. | Restrike on ringing C4 unison 3: per-string impulses [4.43, 0.67, 5.05] -> [3.01, 2.50, 3.64] mN s, equal to a rigid-hammer reference. Worst isolated f1 error 16.4 cents (C8) -> 6e-13. |
| CI and build | conf15/16/17/19/21/23, disp04, nits04 | ccache only in jobs that install it; pipefail on every step. MSVC: _aligned_malloc and _CRT_SECURE_NO_WARNINGS. windows-msvc uses Ninja with the MSVC developer environment. -Wfunction-effects under clang. T5 covers the key's strike, process and telemetry. The piano-scale core-share counter is fixed. No PIC for embedded. | First Actions run: the 5 ccache jobs and windows-msvc failed exactly as predicted. |
| Python tools | conf10/18/25/26/27/28/31/32/33, disp06/08/09 | MIDI tempo sort. MIDI-length renders. Telemetry npz records fs. key.spec returns a copy. Per-key mutex. The double-precision build imports. Schema ships as package data, with hand validation when jsonschema is missing. T6 is checked against independently computed mu, f0, B. T8 runs on A0, C4, C7. | pytest 25 -> 134. |

Not changed:
- disp00, accepted and documented in ADR 2.3: pole matching keeps the poles of heavily
  damped physical modes exact but scales their impedance level. The M2 board's mobility is
  2.0-2.2% high to 1 kHz and 0.9% at 3 kHz.
- disp05, not a bug: the benchmark job has no baseline before the first CI run on a
  stable runner (open question 18).

**Round 2: verification of the round-1 fixes.**
- Seven verifiers re-ran the original failure scenarios against the merged tree and tried
  to break each fix. Five covered the areas; two were fresh-eyes hunters, one for
  integration and one for numerics. A critic closed the pass.
- Verdicts: 64 of 72 resolved, 7 partially, 1 not.
- New defects:
  - 1 critical: when the new joint contact solve ran out of evaluations, its single
    Gauss-Seidel fallback created energy until Inf. Stiff chains of very light bodies
    blew up where the old solver had not.
  - 4 major: the joint Newton cycled between live sets; unison-1 restrikes missed the
    tolerance; MSVC C4577 (predicted, but it did not fire on the real runner); and the
    critical defect's second case.
  - About 20 minor items: test gaps, the hold-tick int overflow, failed inits that looked
    initialized, scene validation holes, and docs.
- Five agents fixed them, again in parallel worktrees.

**Round 2: what changed**

| Area | Change | Evidence |
| --- | --- | --- |
| Multi-contact fallback | A failed multi-contact step takes the freeze force: an LCP over every contact (closed contacts do not compress, open ones do not penetrate), solved by Murty least-index pivoting, with glue-all past the pivot cap. Every contact's work is >= 0, converged or not. Live contacts stay live for the step; 16 joint evaluations instead of 8. | Verifier chains (72 configurations): 11 non-finite -> 0. walls_blowup: 1.36e9 J -> passive. 3000 random scenes: worst growth 1.1e11 -> 1.5e-5. Three parallel walls: 1980 failed steps -> 0. Freeze cost 125-250 ns. |
| Restrikes | Cold warm start at contact onset, plus one retry for a single contact. | Unison-1 restrike stress (3696 runs per rate): 101 failing runs at 22.05 kHz -> 0; 0 at 44.1, 48 and 96 kHz. New T3 restrike test. |
| Scalar solve | The F step confirms with one more evaluation when (1 + kappa) tol > 1. The no-work force is clamped into its bracket. The convergence predicate has a direct test, with per-family non-convergence ceilings. | A false convergence 6e-5 off the root is now an honest, passive failure. Every guard mutant fails a test. |
| T4 | Float impulse-step exemption capped at 100 FLT_EPSILON S. | A 2% external-work mutant used to pass float T4; it now fails with 735 violations. |
| Bank and topology | Hold ticks are capped before the int conversion, and set_sleep refuses holds above one hour. A failed init leaves banks and strings uninitialized. Tests pin the host rule, a failed re-prepare, set_state waking, per-port thresholds and m_n > 0. | UBSan clean at fs = 2e12. 66 of 66 mutants caught. |
| Piano key | Spec bounds: fs <= 1e7 Hz, hammer speeds <= 100 m/s, board mass >= 1e-6 kg, admittance factor <= 10, \|output_gain\| <= 1e6; strike() refuses throws above 100 m/s. Docs say the isolated string is tuned and the rendered key is not; a regression test pins the rendered pitch on the board. | Spec fuzz, non-finite renders per 3000 specs: 27 -> 0. Rendered A0 -6.65 cents at the pickup. |
| Python | Integers past the double range, and coupling fields other than the five real ones, are scene errors. Usage errors exit 2. A non-finite render exits 1 and writes nothing. Thread tests run under a watchdog. strike returns the core's bool. | pytest 134 -> 207, in float and in a PM_DOUBLE build. |
| CI and build | A python-double job; timeouts. compare.py reads aggregate-only files and never passes by comparing nothing (with its own test). MSVC: /wd4577 and no /EHsc override on the core. The C4459 fix in string_modes.hpp. The T5 telemetry check covers every sample of every block. | GitHub Actions on 3f9d5ee: 14 of 14 jobs green, windows-msvc included. |

**Round 3: verification of the round-2 fixes.**
- Three verifiers and a critic re-ran the failure scenarios on the merged tree (ee3eba7)
  and attacked the fixes: one for the contact freeze, one for the other round-2 fixes, and
  a fresh-eyes integration hunter.
- Verdicts: 45 of 54 resolved, 7 partially, 2 regressions. Both regressions are the same
  freeze lock-in, found twice.
- New defects:
  - 4 major:
    - The freeze LCP cycled in floating point up to its 2^C cap (150 ms in one step).
    - The freeze was not passive once its regularization was raised for junction
      amplification.
    - Under the lossless freeze, damped stiff chains locked into a period-2 orbit and never
      settled.
    - Unison-1 keys still failed T3 on dense restrikes and 50-100 m/s throws.
  - 5 minor:
    - A restrike during contact kept the old force history.
    - A spec with v_max 100 m/s could not strike at velocity 127.
    - A failed Cluster::init looked initialized.
    - A test's root check sat at the rounding floor.
    - No test caught energy-creating mutants of the freeze.
  - 5 nits: docstrings, the ADR's "2^C", a test that could not fail, and pmrender
    tracebacks.
- Two agents fixed them in parallel worktrees: the contact solver, and everything else.

**Round 3: what changed**

| Area | Change | Evidence |
| --- | --- | --- |
| Multi-contact fallback | A failed joint solve tries candidate forces in order: 8 Gauss-Seidel sweeps, then the freeze (per-row regularization, up to 3 projected refinements), then glue-all. The first candidate whose predicted work is >= -1e-12 of the step scale for every contact is applied. If none passes, the one whose worst contact does the least negative work is applied and counted as unverified. The sweeps come first, so the laws' damping still acts. | Worst failed-step work on the verifier's junction seeds: -0.17 -> -1.6e-11 of the step scale. Passivity fuzz (1000 scenes x 2000 steps), failed steps below -1e-6 of the scale: 70 -> 0. Damped chain (wall, 3 x 10 mg, wall): 23 999 failed steps in 1 s -> 1, and kinetic energy after 0.1 s goes from 1.2 mJ to 4e-33 J. 3000 random 2-4-contact scenes: 7384 -> 6 failed steps. |
| Bounded work | The freeze LCP stops on a repeated basis and has a budget of 2n^2 + 8 pivots (it was 2^min(n, 20)). The fallback's sweeps are capped at 8. ADR 5.4 states the per-sample bounds: 29 law evaluations for one contact, 139C + 16R + 448 for C >= 2. | Fuzz scene 481: worst step 42.4 -> 29.5 us. With 12 open contacts added: 143 ms -> 40.2 us. |
| Restrikes and throws | A missed single-contact solve continues for 12 more iterations, then restarts from its passive end. A restrike clears the contact's force history, so it starts cold. In the joint Newton, a contact clamped by its damping steps from the clamp boundary, as the scalar solve does. | The verifiers' restrike programs at 22.05-96 kHz, unison 1-3, float and double: 0 failing runs. Bursts of 3-5 strikes inside 1 ms: 467 of 10 560 failing runs -> 0. Throws of 6-100 m/s on lambda-1 felt (76 032 runs): 8 -> 0. New T3 cases cover bursts and fast throws. |
| Failure counting | A lone contact's step is judged by the joint residual, the rule that already applied with several contacts. | Rounding-limited release steps on damped felt no longer count as failures (open question 6). |
| Velocity map | speed_for_velocity returns exactly v_min at velocity 0 and v_max at 127, and clamps between them. | v_min 0.3, v_max 100: velocity 127 gave 100.00000000000001 m/s and was refused; it now gives 100 m/s. |
| Init failures | A failed Cluster::init or SpscQueue::init leaves nothing that looks usable. Arena::alloc refuses sizes whose byte count overflows. | Cluster: SIGSEGV -> refused. SpscQueue push after a failed re-init: SIGSEGV -> false. |
| Python tools | A MIDI variable-length quantity past 4 bytes, a scene nested too deeply, and an output pmrender cannot write are exit-2 usage errors, checked before rendering. A scene's speed_mps has maximum 100. | pmrender end-to-end matrix: 54 cases, 0 tracebacks. pytest 207 -> 238. |

Not changed, documented in ADR 5.4:
- A converged lone scalar solve can leave a joint residual above the tolerance, and that
  step is not counted. Round 3 put this at about 20 times the tolerance near kappa 1e6;
  round 4's verification measured up to 1.5e4 times at kappa 7.5e8. It takes milligram
  bodies on meganewton walls, and the work stays positive. The key never comes near it
  (worst 0.15 of the tolerance in 15 840 throws). Open question 6.
- Converged steps slightly below zero work. Per contact, which is what T4's double check
  measures, steps below -1e-9 of the scale went from 136 to 792 in the passivity fuzz.
  The floor itself predates round 3: scene 285 had -6.8e-7 before and -8.2e-7 after. It
  comes from the joint tolerance's rounding term under cancelling forces, and neither T4
  double nor fuzz-full reaches it.

**Round 4: verification of the round-3 fixes.**
- Four verifiers worked on the merged tree (a180f21): the contact solver, the piano path,
  the tools, and a PR-readiness reviewer. A skeptic re-ran each major finding, and a
  completeness critic closed the pass.
- Verdicts: 35 of 39 resolved, 3 partially, 1 not. The one not resolved is the claim that
  the key never enters the fallback, which fails at 11.025 kHz.
- The piano path held:
  - 815 808 T3 runs on the key: 88 keys, velocities 10/64/127, unison 1-3, 22.05-96 kHz,
    float and double, dense restrikes and 100 m/s throws.
  - 0 Newton failures, worst balance 8.9e-15. ee3eba7 fails thousands of the same runs.
  - The ladders re-render byte-identical to `artifacts/m2`.
- New defects: 3 major, 14 minor and 14 nits as filed. After the skeptics: 1 major, 16
  minor, 14 nits.
  - Major: round 3's fallback-passivity test passed only with Apple clang on arm64; gcc 16,
    clang 23 and x86_64 failed it. Round 3's LCP-cycling test had the same problem (rated
    minor). My local CI had caught both, and e0d0d72 fixed them before the findings
    arrived. The skeptic showed that the energy in scene 497 on x86_64 is real, not a
    measurement artifact. ADR 5.4 and open question 4 give the numbers.
  - The third filed major, the fallback's tolerance in gross-dominated scenes, was
    downgraded to minor: 9 of 5000 extreme passivity-fuzz scenes exceed T4's double bound,
    against 10 at ee3eba7, and no shipped path reaches it. After round 4: 7.
  - Minor: the key enters the fallback in rare runs at 11.025 kHz and at felt lambda >= 2.3
    s/m (8 of 80 000 and 23 of 40 000); untested retry and fallback branches; Cluster
    capacities that overflow 32-bit sizes; pmrender's cleanup could delete files it did not
    create; MIDI lengths past the end were accepted; two tests failed under Python 3.14;
    --midi dropped other notes silently; no junction benchmark; doc statements that held on
    one code generation only.
- Three agents fixed them in parallel worktrees: the contact solver and ADR, the Python
  tools, and benchmarks with CI.

**Round 4: what changed**

| Area | Change | Evidence |
| --- | --- | --- |
| Joint contact Newton (the key) | The clamp-boundary step applies only where the law's extension has a positive root. A trial whose merit rises above 1e3x (1e4x after the full step) quarters the step instead of halving it. Both constants were chosen over 12 variants. | T3 spec fuzz on the key, 1.64 M runs (13 classes: default and random hammers, felt lambda up to 10 s/m, 6-100 m/s, bursts and restrikes, 11.025-96 kHz, unison 1-3): failing runs ee3eba7 94 840, e0d0d72 140 (48 of which passed at ee3eba7), now 3, all of which also fail at ee3eba7. Key output at MIDI velocities is bit-identical. |
| Tests of the fallback and its bounds | The check is tested on gross-dominated fuzz steps. Law evaluations per sample are tested against 139C + 16R + 448 with a new counter, Cluster::contact_law_evaluations(). A forced 1x1 cycle tests the LCP's repeated-basis stop on every build. New T3 cases cover the note-98 burst at 11.025 kHz, felt lambda 6.5-7.4, and the 13-iteration restrike that needs the retry's continuation. | The verifiers' mutant lists: 54 of 59 caught (was 37 of 44 and 15 of 17). Survivors: budget_2n, unverified_last, m1_scalar_conv, resume_noconfirm, noproject (open question 4). The new tests pass on Apple clang, gcc 16, clang 23 (ASan) and x86_64; the law-evaluation counts are identical on all four. |
| Cluster capacities | Capacities whose storage a 32-bit size_t cannot count, and more than 32 767 banks or strings, are refused. | A 65 537-port cluster on a 32-bit target used to pass init and write 5.8 MB past its block in prepare(). |
| ADR-0001 | 5.4 and section 9 restated: per-contact numbers on four toolchains, scene 497's real energy on x86_64, the float-bank and converged-step floors, the lone-contact gap, the tolerance trade-off and the large-C timings, each scoped to what was measured. Q15: only clang-format is a pinned wheel. | Every number in the ADR names its tree and toolchain. |
| Tests that pass on one code generation only | The review-fuzz-scene passivity test adds each contact's rounding floor, 16 eps A (\|free_increment\| + \|half_T_b F\|)(\|F\| + \|F_el\| + \|Phi\|), where A is the row's amplification. The unregularized LCP-cycling check accepts -2 or a solution within 8 pivots. | Passes on Apple clang, gcc 16, clang 23 (ASan, RTSan) and x86_64; before, 4 of 11 local CI jobs failed. All 19 earlier contact mutants still fail test_contact. |
| pmrender outputs | Every output goes to a temporary file beside its destination, and all of them are moved into place only once all are written. A failure leaves no partial file and never removes a file this run did not create: a symlinked `--out` is followed and kept, and `/dev/null` is written in place. Two outputs that are one file, and `.pgf` spectrograms (they need TeX), are usage errors before the render. Spectrogram titles are plain text. | The verifier's output attacks: 0 tracebacks and no file lost, where a180f21 removed a symlink and a user file, left a 20 kB partial WAV and raised on `/dev/null`. 36 mutants caught. |
| MIDI and scenes | A meta, sysex or track length past its track or the file is a MidiError. write_midi refuses non-finite times. The deep-nesting tests use 1e6 levels; Python 3.14 parses 5e4. | pytest passes under Python 3.12 and 3.14 (3.14 failed 2 tests before). |
| `--midi` and one key | pmrender reports the notes a scene does not play on stderr; an M2 scene plays only `assembly.note`. `scenes/string_key_c4_midi.json` has no scripted strike, for MIDI renders. | A file with notes 62, 64, 67 used to render the scene's own strike silently. |
| Feature files | A loudness below the R128 gate is `null` in `features.json` (was `-Infinity`, not valid JSON). | `artifacts/m2` regenerated: 25 of 25 WAVs byte-identical; only C7 v10's loudness changed. |
| Benchmarks | BM_JunctionCluster (a 300-mode board joined to 4 bridge banks by 16 rigid or spring-damper rows), BM_JunctionPrepare, and BM_ContactFallback (8 walls on a 0.14 mg body at 96 kHz). bench_counters checks their counters and that the fallback benchmark keeps taking the fallback. | See the M2 benchmark table. |
| CI and build | Read-only token permissions. The five third-party actions are pinned by commit SHA, each checked against its tag. clang 20 for RTSan comes from apt.llvm.org's repository with a pinned key, not a script piped into `sudo bash`. The hash-pinned Catch2 and Google Benchmark always win over installed packages. `ci_local.sh --help`. | actionlint clean. The RTSan install was tested in an ubuntu:24.04 container. |

---

## M2 Contact and first string — done, waiting for review

**Built**

- `core/include/pm/junctions/contact.hpp`: Hunt-Crossley contact in discrete-gradient
  form, with no adhesion clamp. Contacts run inside the cluster solve (ADR-0001 5.4).
  - The scalar Newton classifies the root's side of x = 0.
  - Two step variables: F when soft, log of the end compression when the elastic slope
    dominates.
  - Residual-checked convergence, a bracket safeguard, a passive fallback, and an
    extrapolated warm start.
  - A joint Newton for several active contacts. When it fails, a checked fallback takes
    the first passive candidate among Gauss-Seidel sweeps, the freeze and glue-all.
- `core/include/pm/assemblies/string_key.hpp`: one key.
  - 1-3 unison stiff strings. Each has a vertical and a horizontal Craig-Bampton
    polarization on one bridge segment of a lumped board (one overdamped mode).
  - A rigid-body hammer with felt on both polarizations (direction tan θ = 0.05/0.95),
    and a backcheck.
  - Geometry-preserving restrikes.
  - Spec validation with physical bounds (StringKey::invalid_field).
  - Telemetry taps: force, compression, hammer velocity, Newton iterations, board
    velocity, bridge force, string pickup, energy, and the per-step audit.
- `core/src/piano_tables.cpp`: placeholder per-key defaults.
  - String scaling, with each isolated string's first partial equal-tempered
    (A4 = 440 Hz).
  - Wound bass from F#2 down.
  - Hammer mass 11 g to 4.5 g, felt exponent 2.2 to 3.5, felt force at 1 mm.
- `bindings/python`: `StringKey` (float) and `StringKeyD` (double), spec structs and
  `default_piano_key`. Calls on one key are serialized; spec errors raise ValueError.
- `tools/pmtools/analysis/features.py`:
  - contact intervals and duration
  - stiff-string partials
  - heterodyne phase-slope partial frequency, decay and amplitude
  - spectral centroid
  - EBU R128 loudness (pyloudnorm) and normalization
- `pmrender` renders `string_key` scenes (`scenes/string_key_{a0,c4,c7}.json`, and
  `string_key_c4_midi.json` without a scripted strike).
  - `--midi` extends the render to cover the file. An M2 scene plays one key; notes for
    other keys are reported on stderr.
  - `--telemetry out.npz` records its sample rate.
  - `--hq` renders at 2x internally with linear-phase decimation.
  - Exit 2 on a usage or scene error, exit 1 on a non-finite render. Outputs are written
    to temporary files and moved into place only once all are written.
- `tools/pmtools/render/ladders.py`: the listening renders below.

**Tests** (ctest 104/104; pytest 282 passed and 2 skipped on Python 3.12, 284 passed on 3.14)

| Test | Result | Pass condition |
| --- | --- | --- |
| T3 energy balance with contacts | M2 key: A0, C4, C7 x 1 and 3 unison strings x velocity 10, 64, 127: every per-sample error < 1e-9 (typically 2e-15), 0 Newton failures. Treble with damped felt (keys 88-108, velocity 64/100/127, lambda 0.1/0.5/1.0, unison 1 and 3): 0 failures, balance <= 1.2e-15. Restrikes and throws: bursts of 3 and 5 strikes inside 1 ms, 20 strikes 15 and 22 samples apart, single 50 and 100 m/s throws, throws at the speed cap on lambda-1 felt, the 13-iteration restrike, the note-98 burst at 11.025 kHz and felt lambda 6.5-7.4: 0 failures. These cases pass on Apple clang, gcc 16, clang 23 and x86_64. Outside ctest, a 1.64 M-run spec fuzz on the key leaves 3 failing runs (unison 3 with felt lambda 6.0 and 9.0 s/m at 22.05 kHz, and 0.81 s/m at 11.025 kHz), all of which also fail at ee3eba7 (94 840 failures there). pytest: one string on A0/C4/C7 x 3 velocities plus C4 unison 3; energy never rises after the contact | < 1e-9, zero non-convergences |
| T6 uncoupled string partials | worst 4.4e-5, 3.9e-5, 6.0e-5 cent (A0, C4, C7), against n f0 sqrt(1 + B n^2) with mu, f0 and B computed in the test from the physical inputs. The engine's own values agree to 1e-12. Every excited partial n <= 20 is checked; n = 8 and 16 sit on the strike node at L/8 | < 0.5 cent |
| T7 C4 contact time | 4.21, 4.08, 3.40, 3.27, 3.19, 3.08, 2.98 ms at velocity 10 ... 127 | 1.5-5 ms, strictly decreasing |
| T8 velocity timbre, single string | centroid ratio A0 2.06, C4 1.90 (551 -> 1048 Hz), C7 1.33 (1.3262, a 2.0% margin); all three asserted | >= 1.3 |
| Double decay | C4, one string, velocity 90: first stage T60 2.30 s, aftersound T60 13.2 s. With 3 strings, the ±1 cent unison beat (6.6 s period) dominates the fit windows | (diagnostic) |
| Hammer on a rigid wall | elastic felt: rebound speed equals impact speed to 1e-9. Damped felt: restitution between 0.5 and 1. Contact work is passive on every step | (unit) |
| Restrike geometry | a restrike of a ringing unison-3 key keeps the strings' offsets; per-string impulses match a rigid-hammer reference to 1e-9 | (unit) |
| Tuning | every default key's isolated first partial within 0.01 cent of equal temperament at 48 kHz (worst 6e-13). On the board, the rendered pitch is pinned as a regression guard: A0 -6.65/-7.42 cents and C4 -0.15/-0.51 cents (pickup/output). Every key builds at 22.05, 44.1, 48 and 96 kHz | (unit) |
| Board mobility (ADR 2.3) | the realized M2 board is 2.03-2.18% too mobile from 10 Hz to 1 kHz and 0.85% at 3 kHz; a damper-like element is 10.2-10.4x | (unit) |
| Spec bounds | the verifiers' NaN-rendering specs are refused; 88 keys x unison 1-3 validate from 22.05 to 768 kHz | (unit) |

**Contact aliasing (DESIGN.md risk table, "compare at M2")**: a 48 kHz render against a
96 kHz render decimated to 48 kHz, velocity 127.

| Note | Contact 1x / 2x | Band level difference 1x - 2x |
| --- | --- | --- |
| C4 | 2.979 / 2.969 ms | within +0.8/-0.6 dB from 250 Hz to 16 kHz |
| C7 | 1.083 / 1.094 ms | +2.3 dB at 2-4 kHz, +8.2 dB at 8-12 kHz, -5.5 dB at 12-16 kHz |

C4 is resolved at 48 kHz. The top octave is not: its ff contact lasts about 52 samples.

**Feature table of the ladders** (`artifacts/m2/features.md`)

| note | vel | v [m/s] | contact [ms] | F peak [N] | peak [dBFS] | LUFS | centroid [Hz] |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A0 | 10 | 0.61 | 3.08 | 7.3 | -25.9 | -48.1 | 274 |
| A0 | 127 | 6.00 | 1.92 | 109.7 | -4.4 | -28.3 | 637 |
| C4 | 10 | 0.61 | 4.21 | 4.2 | -35.6 | -50.8 | 512 |
| C4 | 70 | 1.97 | 3.27 | 14.9 | -23.6 | -40.1 | 778 |
| C4 | 127 | 6.00 | 2.98 | 47.9 | -13.9 | -30.6 | 1079 |
| C7 | 10 | 0.61 | 1.88 | 7.6 | -42.5 | gated (below the R128 gate; null in features.json) | 1032 |
| C7 | 127 | 6.00 | 1.08 | 110.3 | -17.6 | -39.0 | 2589 |

**Benchmarks** (release; medians of 5 interleaved A/B rounds against ee3eba7; dcd5a60 is the tree
before the reviews)

| Benchmark | 328099d | ee3eba7 | dcd5a60 | Share of one core at 48 kHz |
| --- | --- | --- | --- | --- |
| C4 key, 1 string (2 x 44 modes), hammer, board | 224 ns/sample | 220 | 244 | 1.1% |
| C4 key, 3 unison strings | 534 ns/sample | 534 | 602 | 2.6% |
| C4 key, 1 string capped at 40 modes (Cortex-M7 target size) | 218 ns/sample | 218 | 240 | 1.0% |
| Warm contact solve | 54.7 ns | 61.1 | 69.1 | |
| C4 unison-3 strike window (strike + 192 samples) | | 1316 ns/sample | 1872 | |
| Linear-junction cluster: 300-mode board, 4 bridge banks, 16 rigid rows | 1.69 us/sample | | | 8.1% |
| The same with tiny banks (16 + 4 x 4 modes) | 0.82 us/sample | | | 4.0% |
| Spring-damper change and re-prepare (control rate) | 2.5 us | | | |
| Multi-contact fallback: 8 walls on a 0.14 mg body at 96 kHz | 24.4 us/step | | | 2.3x the 96 kHz period |

- The 1-string key is +2.0% against ee3eba7, slower in all 5 rounds. The 3-string and
  40-mode keys are within noise (+0.6%, +0.7%).
- The strike window changed by +0.5% (fix agent) to +2.4% (verifier) in rounds 3-4. The
  piano verifier found the same +2% on the key's idle path, which runs no contact code, so
  it is layout, not solver work.
- The rigid and spring-damper versions of the junction cluster cost the same: 1.69 and
  1.70 us. The fallback benchmark takes the fallback on 95% of its steps.

--- | --- | --- |
| C4 key, 1 string (2 x 44 modes), hammer, board | 222 ns/sample (244) | 1.1% |
| C4 key, 3 unison strings | 535 ns/sample (602) | 2.6% |
| C4 key, 1 string capped at 40 modes (Cortex-M7 target size) | 216 ns/sample (240) | 1.0% |
| Warm contact solve | 62.2 ns (69.1) | |
| C4 unison-3 strike window (strike + 192 samples) | 1316 ns/sample (1872) | |
| Multi-contact freeze (3-4 stiff contacts) | 125-250 ns per failed step | |

---

## M1 Modal core — done

**Built**:
- `mode_design`: pole matching from eps_i = 1 - z_i for resonant, real-pole, physical and
  rigid-body modes.
- `ModalBank<T>`: struct-of-arrays arena memory, the decay-separated delta form, ports, Y0,
  flow_free, apply, energy, a per-step audit, fused vectorized kernels, and sleep and
  wake. Sleep has per-port quiet thresholds, wakes on any effort, and is locked inside
  clusters where it cannot stay exact.
- `CBString<T>`: Craig-Bampton fixed-interface modes plus the static constraint mode, the
  hybrid relation, and a positive-definiteness check.
- Stiff-string mode tables.
- `Cluster<T>`:
  - strings eliminated onto host ports through (I + Y Z)^-1, with boundary sync
  - effective solver-port admittance
  - rigid and spring-damper junctions solved by Cholesky
  - contacts with a joint Newton and a passive freeze fallback
- Dense linear-algebra helpers and the energy audit harness.

**Tests**

| Test | Result | Pass condition |
| --- | --- | --- |
| T1 modal bank accuracy | float32: worst 0.0005 cent and 0.062% T60 over 20 Hz to 0.45 fs, T60 0.05-60 s, at 44.1, 48 and 96 kHz. double: 4.5e-9 cent, 1.4e-9 % | 0.1 cent, 1% |
| T2 energy conservation | drift 1.2e-14 over 10 s (board host, 2 CB strings, rigid and spring junctions, lossless); per-step balance 1.9e-15 | 1e-7 |
| T4 stability fuzz | default ctest, float: 995 of 1000 scenes run (5 redundant rigid topologies rejected), 0 non-finite, 0 energy-bound violations, worst excess 2.2e-3 of the bound, 19.1 M active contact steps, 0 counted Newton failures (3 before round 3). Banks have up to 16 ports, scenes up to 3 contacts. Double, 100 scenes: worst 4.7e-8 of the bound, per-step balance 6.6e-15 on converged steps, contact passivity -2.5e-16, 0 unconverged steps (1 before). fuzz-full: see "CI status" | no NaN/Inf, energy bounded by input |
| T5 real-time safety | 0 allocations under an operator new hook in 20 000 cluster steps (contact, rigid junction, spring-damper), and over 1 s of the C4 unison-3 key (two strikes, process with every telemetry tap checked on every sample, audited process). RealtimeSanitizer clean on the same tests (rtsan preset; clang 20 in CI) | zero allocations, RTSan clean |
| Contact solver | 120 000 random problems over the fuzz law ranges against bisection: 0 false convergences, 5 482 (4.6%) not converged in 6 iterations; in the cluster a missed solve continues and restarts (round 3). Multi-contact scenes built to fail (stiff chains, walls on light bodies, a single stiff wall, the review's junction-amplified fuzz scenes): every failed step is counted, and its contacts' work is passive within the predicted motion's rounding (checked on Apple clang, gcc 16, clang 23 and x86_64). The freeze LCP on the review's cycling problem ends in 6 pivots | (unit) |
| Craig-Bampton check | an ideal string on a free mass (mu L / M = 0.5): the 7 lowest modes are within 1 cent of the roots of tan z = beta / z. G_i matches the analytic constraint-mode series to 1e-12. An interior impulse reaches the bridge no earlier than the wave travel time (precursor 0.9%). Refused: indefinite mass matrices, a negative or zero modal mass, and a negative K_bb. A re-prepare that fails leaves the cluster unprepared. A component whose init failed is refused by add_bank/add_string | (unit) |
| Port contract | 1-16 ports x 12 and 37 modes, float and double: flows match a double reference, f+ = flow_free + Y0 e, Y0 symmetric and PSD (Cholesky) | (unit) |
| Sleep and wake | at 48 kHz, sleeps at >= 50 ms and < 50 ms + 1 control period of observed quiet. A wake is bit-identical to an awake bank at rest, also a wake by set_state (the hammer throw). Each port has its own quiet threshold. Holds over one hour are refused, and the tick count is capped (UBSan clean at fs = 2e12). Cluster sleep and wake under the T3 audit: worst per-step balance 6.3e-16. Refused for string banks, hosts and rigid-port banks, each rule tested on its own. 66 of 66 mutants caught | (unit) |

**Benchmarks: modes per sample per core** (release, float, one bank, two ports; at ee3eba7)

| Bank | Time per sample | Modes per sample per core at 48 kHz |
| --- | --- | --- |
| 4096 modes | 1.78 us | ~47 900 |
| 1024 modes | 462 ns | ~46 200 |
| 96 modes | 57 ns | ~35 000 |
| 48 modes | 37 ns | ~27 300 |
| 16 modes | 24 ns | ~13 900 |
| 300 modes, 16 ports (board) | 715 ns | |
| double, 1024 modes | 752 ns | ~28 400 |

**Bridge cluster at piano scale** (DESIGN.md risk "benchmark at M1 and M3"):
- Setup: 230 strings x 2 polarizations (48-mode cap, 14 166 modes in all) on 16 segments
  of a 300-mode board, with no active contacts.
- Result: **35.9 us per sample, 172% of one core**, with every string awake.
- The modes alone would take about 6 us; the rest is per-bank call overhead across 460
  small banks. See open question 10.

---

## M0 Scaffold — done

- CMake presets `dev`, `release`, `double`, `asan`, `rtsan`, `macos-universal` and
  `embedded-m7`. The header check compiles with `-fno-exceptions -fno-rtti`.
  `-Wfunction-effects` checks PM_NONBLOCKING code under clang.
- `.github/workflows/ci.yml`:
  - lint: clang-format, ruff, clang-tidy
  - build-test matrix: macOS universal and x86_64, Windows MSVC (Ninja + cl), Linux clang
    and gcc
  - ASan/UBSan, RTSan (clang 20 from apt.llvm.org, -Werror), double audits
  - Cortex-M7 compile and size report
  - Python tests and reference renders, float and PM_DOUBLE
  - benchmarks (report-only on hosted runners) with counter and compare checks
  - nightly 10k fuzz
- uv environment on Python 3.12; scikit-build-core + pybind11 module `pmcore`. Catch2
  3.16.1 and Google Benchmark 1.10.0 come by FetchContent with pinned hashes.
- `pmrender scenes/silence.json --out artifacts/silence.wav` writes one second of stereo
  silence (tested).

---

## CI status

**Local** (`scripts/ci_local.sh`, each job in its own build tree, at 328099d):

| Job | Result |
| --- | --- |
| lint (clang-format, ruff, clang-tidy) | pass; clang-tidy 23 warns on checks newer than CI's clang-tidy 18 (style, 0 errors) |
| apple (dev preset, -Werror, -Wfunction-effects) | pass: ctest 104/104 |
| gcc (Homebrew gcc 16, -Werror) | pass: ctest 104/104 |
| asan (Homebrew clang 23, ASan + UBSan, Debug; T4 at 300 scenes) | pass: ctest 102/102 in 506 s |
| rtsan (Homebrew clang 23, RealtimeSanitizer, -Werror) | pass: ctest 102/102, T5 included |
| double (PM_DOUBLE=ON) | pass: ctest 102/102 |
| universal (arm64 + x86_64, -Werror; x86_64 tests under Rosetta) | pass: ctest 104/104 (arm64); all 7 test binaries pass under Rosetta, where x86_64 has no FMA |
| python (pytest, reference renders) | pass: pytest 282 passed, 2 skipped (the 2 skip by design on Python 3.12) |
| python-double (pmcore with PM_DOUBLE) | pass: sample type double, pytest 282 passed, 2 skipped |
| bench (release benchmarks, report only) | pass |
| fuzz-full (T4, 10 000 float and 10 000 double scenes) | pass in 726 s. Float: 9 902 scenes (98 rejected), 0 non-finite, 0 energy violations, worst excess 2.3e-2 of the bound, 182.5 M active contact steps, 19 counted Newton failures (71 before round 3, 756 before round 2). Double: 9 928 scenes, worst 1.2e-2 of the bound, per-step balance 6.9e-13 on converged steps, contact passivity -6.0e-16 on every step, 0 unconverged steps in 185.0 M (92 before round 3, 1 660 before round 2) |
| embedded-m7 | not run here (no arm-none-eabi-gcc); passes in GitHub Actions with the real toolchain |

The first local run of round 3's merge (a180f21) failed gcc, asan, rtsan and universal on
two contact tests that held only for Apple clang's rounding; e0d0d72 fixed them (see the
round-4 table).

**GitHub Actions**

| Run | Commit | Result |
| --- | --- | --- |
| 1 | 741f96d (before the fixes) | 8 passed, 6 failed: lint, python (both OSes), bench and embedded-m7 at configure ('ccache: not found', as conf15 predicted); windows-msvc (no Visual Studio 2022 on windows-2025) |
| 2 | de55400 | 12 of 13 passed. windows-msvc compiled the core and every test but one under MSVC 14.52, then failed on C4459: a local kPi in string_modes.hpp hid a test's global |
| 3 | 3f9d5ee | 14 of 14 passed, windows-msvc and the new python-double included (fuzz-full runs nightly only) |
| 4 | ad46daa (after rounds 3 and 4) | 14 of 14 passed in 11 min: the first real run of the round-3/4 code on Linux (gcc, clang), Windows MSVC and Intel macOS, of the SHA-pinned actions, and of the new clang 20 install for RTSan. fuzz-full runs nightly only, once ci.yml is on main |

---

## Open questions

ADR-0001 section 9 has 23. Questions 1-7 and 18-19 below came out of the M2 reviews;
8-17 are from M1-M2.

**Answered on 2026-12-01** (ADR-0001 section 10): accepting ADR-0001 as written settles 3-7,
9, 15 and 16 as implemented; 2, 10, 11, 12 and 18 are answered below; 14 was answered
before. Still open: 1 (M4), 8 and 13 (M10), 17 (hardware) and 19; 20 (new) is answered
below.

1. **Tuning (your requirement: flexible and configurable).** Tuning comes in M4 (DESIGN.md
   "Tuning"), and you asked that it be flexible and configurable:
   - Piano: an A4 reference; equal and non-equal temperaments in a chosen key; Scala
     .scl/.kbm for microtonal scales and keyboard maps; an MTS-ESP client; optional
     tune-by-partial for stretch.
   - Drums: per drum and per head, like tuning a real kit, with a target pitch for a
     chosen mode.

   The engine already tunes by solving for the tension that puts a chosen partial on a
   target frequency. That runs at control rate (Tier B, test T10), so any tuning source
   plugs in without engine changes.

   The open part is the default preset. M2 tunes each isolated string's first partial to
   exact equal temperament.
   - The old f0 tuning left the treble sharp, up to C8 +16.4 cents.
   - Exact first partials make treble octaves beat faster: C6-C7 goes from 3.7 to 12.3 Hz.
   - On the placeholder board the rendered bass is up to 7 cents flat (A0 -6.6 cents).

   Should M4's default tune the sounding key (compensating for the bridge) and stretch
   octaves by partial matching?
2. **Sleep scope (ADR 8).** M2 lets only plain banks with no strings and no rigid ports
   sleep, so audits stay exact. String sleep, which the piano budget needs, is an M3
   proposal written in ADR 8 for your decision:
   - a reduced boundary model while asleep
   - host blocks rebuilt at control rate
   - a host and its strings sleep only as a group
   - a look-ahead wake before a hammer closes
   - strings on a moving bridge stay awake, so sympathetic resonance is never cut
   - **Decided:** approved. Each string and each host owns its sleep state; the group rule
     is the default policy, and independent sleep stays available so the two can be tested
     as separate items.
3. **T4 bound on impulse steps (ADR 9.22).**
   - The problem: one fuzz scene with near-redundant rigid rows rounds to 1165 eps G on
     its impulse step, 11.6x the specified bound.
   - The current rule: each impulse step's residual is exempt, capped at tol times that
     step's scale in double, and at 100 FLT_EPSILON in float.
   - Confirm, or choose a larger constant (about 1e4 would pass today).
4. **Multi-contact fallback (ADR 5.4, 9.18, 9.20, 9.23).** When the joint Newton fails,
   the step takes the first candidate whose predicted work is >= -1e-12 of the step scale
   for every contact: up to 8 Gauss-Seidel sweeps, then the freeze, then glue-all. If none
   passes, the least negative one is taken and counted as unverified. DESIGN.md says "keep
   the last iterate" and "at most 6 iterations"; the joint solve allows 16 evaluations.
   The key took no fallback step in 79 200 default runs, and extreme specs that do take it
   stay within T4. The limits below are on the general C++ API, all measured:
   - Work is bounded: 29 law evaluations per sample for one contact, 139C + 16R + 448 for
     C >= 2, and 2n^2 + 8 freeze pivots. A step that always fails costs 2x the 96 kHz
     period at 8 contacts (BM_ContactFallback), and up to 24 and 42 periods at 32 and 64.
   - The check sees only the predicted motion. Where a junction cancels most of a row's
     admittance, the prediction keeps eps x the amplification of its size. In review
     scene 497 (amplification 3e8) checked freezes create real energy on x86_64, 5.6% of
     E0 over the run, while T4's bound holds. Float banks are further off: -0.11 of the
     step scale in one extreme scene.
   - On gross-dominated steps the -1e-12 tolerance can exceed T4's per-step allowance:
     7 of 5000 extreme passivity-fuzz scenes exceed T4's double bound (10 at ee3eba7).
     Bounding the gross part by T4's allowance removes 3 of the 7 but raises unverified
     steps 2.2x.
   - Recurring passive failures remain in undamped chains of light bodies. Since round 4
     one chain configuration locks into the freeze's period-2 orbit.
   - Five mutants survive the tests: budget_2n, unverified_last, m1_scalar_conv,
     resume_noconfirm and noproject. No natural scene separates the first two.

   Confirm the checked fallback, the 16 evaluations and these envelopes? The alternative is
   a log-x or semismooth joint Newton once an instrument needs more.
5. **Joint Newton constants (ADR 5.4).** Round 4 added two empirical rules, chosen over 12
   variants: the clamp-boundary step applies only where the law's extension has a positive
   root, and a merit rise above 1e3x (1e4x after the full step) quarters the step. They
   take the key's T3 spec fuzz from 140 failing runs to 3, with no regressions. Approve
   them?
6. **Counting a lone contact (ADR 5.4, 9.21).** A lone contact's step counts as converged
   when the joint residual meets the tolerance, as with several contacts. Rounding-limited
   release steps on damped felt therefore no longer count as failures.

   Separately, a converged lone scalar solve can miss the joint tolerance by up to 1.5e4x
   at kappa 7.5e8 (milligram bodies on meganewton walls), and newton_failures does not
   count it. The work stays positive, and the key reaches at most 0.15 of the tolerance.

   Accept both? The alternative checks the joint residual after converged lone solves
   where kappa > 1e6, which costs nothing on the key.
7. **Scalar-solve refinements beyond the review (ADR 9.21).** Measured on 120 000
   problems, non-convergence fell from 34% to 4.6%. OK to keep these?
   - a log-log slope gate on the log-x step
   - a Newton step from the clamp boundary
   - a secant cold start
   - a confirming evaluation at huge kappa
   - Keep the testing aids set_scalar_iteration_limit and set_freeze_pivot_limit? Only the
     capped scene kills the last-iterate mutant.
8. **T8 on the placeholder table.** C7 passes with a 2.0% margin (1.3262). The test strikes
   at sample 0, where the Welch window weights the attack near zero; with a 10 ms lead-in
   C7 measures 1.96. Untested keys fall below 1.3: 74 (1.296), 75, 76, and 88-93 (as low
   as 1.04 at key 91). Add a lead-in to T8 now, or wait for the M10 calibrated table?
9. **Heavily damped physical modes (ADR 2.3).** Pole matching keeps the poles exact but
   scales the impedance level by about tanh(x)/x. The M2 board is 2.0-2.2% too mobile to
   1 kHz (0.9% at 3 kHz); a damper-like element would be 10x off. Accept for the board and
   check future tables by mobility, or plan a mass-corrected design in an ADR?
   - **Amended by ADR-0005:** heavily damped physical elements with two real poles built from M6
     on take the bilinear design (ADR-0005 Q6); the M2 board keeps ADR-0001 2.3's design; every
     table is tested by mobility (ADR-0005 section 6). The mass-corrected design this question
     names is ADR-0005's static anchor, for modes driven far below resonance through an internal
     coupling, not for heavily damped elements.
10. **Piano-scale cost: 172% of a core against the 70% budget** (pedal down, every string
    awake). Per-bank overhead dominates.
    - Proposal for M3: the plan compiler lays out all strings' modes contiguously, and the
      per-sample kernels run segmented reductions over that one array. The 460 small banks
      become one stream; expect about 3x.
    - String sleep (question 2) covers typical playing.
    - The linear-junction solve is not free either: BM_JunctionCluster's 16 rows cost about
      1 us per sample even on tiny banks, about half of the bridge-sized cluster's 2.1 us
      (the 300-mode board alone takes 0.8 us).
    - **Decided:** the contiguous layout, built and benchmarked before the keyboard.
11. **Polarization detune (new parameter).** With identical frequencies, the combination of
    the two polarizations that does not move the bridge is an exact dark mode, so the
    aftersound never reaches the board.
    - A 0.3 cent offset of the horizontal polarization gives the two-stage decay, with T60
      2.30 s then 13.2 s on one C4 string.
    - It is `polarization_detune_cents`, default 0.3.
    - Keep it as a user control, or switch to a separate horizontal bridge degree of
      freedom (ADR 9.5)?
    - **Decided:** the separate horizontal bridge degree of freedom (ADR 9.5), for accuracy.
      ADR-0002 sets the detune's new default.
12. **Top-octave contact at 48 kHz.** The C7 ff contact (1.08 ms, about 52 samples) is
    under-resolved: high-partial levels move by up to 8 dB against a 96 kHz render. Run the
    top octave's keys at 2x internally (cheap, few modes), or accept it? HQ mode as
    specified covers offline bounces only.
    - **Decided:** the most accurate picture of reality: keys whose contact is under-resolved
      run internally at a higher rate. It changes the port contract, so ADR-0002 designs it
      for approval first.
13. **Placeholder physics.** String scaling, felt (alpha, force at 1 mm, damping), hammer
    masses and the lumped board are literature-scale guesses until M10. Consequences:
    - C4 contact time runs 4.2 -> 3.0 ms, where DESIGN.md expects about 4 -> 2 ms.
    - C7 is about 10 LU quieter than A0 at the same velocity.
    - A0's fundamental has a single decay (the board is stiffness-controlled at 27.5 Hz),
      and the board flattens the bass pitch (question 1).
    - Tension halves across the bass break (F#2 1036 N, G2 502 N).
14. **CI host.** Answered: GitHub, private repository for now. Your other projects use
    GitLab with semantic-release; say if this one should follow them later.
15. **Dependencies DESIGN.md implies but does not name.** Keep these?
    - Python: numpy, scipy, matplotlib (PNG spectrograms), jsonschema (scene validation;
      optional at runtime now), and the clang-format 23.1.5 wheel (pinned so formatting
      matches everywhere).
    - CI actions: hendrikmuhs/ccache-action, ilammy/msvc-dev-cmd, astral-sh/setup-uv. Every
      action is pinned by commit SHA with its tag in a comment, and the token is read-only.
    - CI's RTSan job installs clang 20 from apt.llvm.org's repository, trusting its key only
      after a pinned SHA-256 check.
16. **Newton non-convergence policy** (ADR 9.18, 9.19). A failed step takes a passive
    candidate, within the limits of question 4. T4 reports the count rather than failing
    on it: 0 of 19.1 M active contact steps in the default float run (3 before round 3), and
    19 of 182.5 M in fuzz-full (756 before round 2). T3 requires zero and gets zero.
17. **Embedded cycle budget.** The 40-mode key runs at 1.0% of an M2 Pro core. A 480 MHz
    Cortex-M7 has to be measured on hardware (DESIGN.md target: 50%).
18. **Benchmark gate (DESIGN.md T19).** CI only reports, because no bench/baseline.json is
    committed and PM_BENCH_STRICT is unset. Which machine should the baseline come from?
    And should strict mode run on a dedicated runner? Until then "CI flags regressions
    above 15%" is not met; changing that text needs an ADR. Note: bench_counters requires
    BM_ContactFallback to keep taking the fallback (fallback_share >= 0.5). A solver change
    that makes its scene converge would fail CI until a new failing scene is chosen.
    - **Decided:** the baseline comes from the M2 Pro and `scripts/ci_local.sh` enforces it;
      GitHub Actions only reports until a stable runner exists.
    - DESIGN.md's T19 (L578) and CI benchmark job (L642) carry ADR-0002 7.3's text (applied
      2026-12-06).
19. **Limits chosen during the fixes.** Confirm these:
    - strike speeds up to 100 m/s (faster throws are refused), \|output_gain\| up to 1e6,
      fs up to 1e7 Hz
    - sleep holds up to one hour
    - a non-finite render exits 1 and writes no files
    - a scene strike faster than 100 m/s is a scene error
    - the velocity map is exact at 0 and 127 and clamped between v_min and v_max inside;
      outside 0-127 it still extrapolates, so strike_velocity(1000) is refused
    - a Cluster refuses more than 32 767 banks or strings, and capacities whose storage
      size_t cannot count
    - pmrender: a symlinked output is followed and kept, a broken link anywhere in an
      output path is refused, two outputs that are one file (or differ only in case) are
      refused, `.pgf` spectrograms are refused, and dropped MIDI notes are a warning with
      exit 0
    - the MIDI writer refuses times that are not finite or past the 4-byte range
    - should hammer mass and felt force get magnitude bounds too?
20. **Licenses (new).** The project will be open source with no commercial plans, so JUCE
    fits best under its AGPLv3 option: every build that links JUCE (the plugins) is
    distributed under the AGPLv3 with its source. The JUCE-free core and tools can carry
    their own license: the AGPLv3 too, or a permissive one if the engine should be
    embeddable anywhere. Choose before the repository goes public.
    - **Decided:** the AGPLv3 everywhere (core, tools and plugins), as AGPL-3.0-or-later.
      The text is in LICENSE, from gnu.org (34 523 bytes).
21. **The engine as an instrument-physics toolkit (noted 2026-12-06; ADR later).** The core is
    generic under the piano (modal resonators, effort-flow ports, exact junction solves, energy
    audits), so it can become a general instrument-physics engine and simulation tool: the core
    in C++, instruments built and studied from Python. Missing today: a generic construction
    API in pmcore (resonators from geometry or mode tables, any coupling between ports,
    exciters, dampers and mics; validate, compile, run, inspect) and a graph format beyond the
    fixed scene types, which M4's plan compiler was meant to provide. The user asked to note it
    and write the ADR (a stated toolkit goal and the Python construction API) once the piano
    works, not before.
22. **The most accurate model and real time (decided 2026-12-06).** The physics roadmap
    (artifacts/physics-roadmap/, its question 8; under review) estimates that the most accurate
    body planned for M10 does not run in real time on the M2 Pro. That body is a
    finite-element board with ports at the strings' landing points, at about 39-78 µs per
    sample on 4 participants for the board alone, against a 20.8 µs period.
    - **Decided:** compute offline whatever does not change while playing, and simulate live
      whatever reacts to the player. Build the whole system first; once it is complete,
      measurements and listening show what to optimize and which parts are optional because
      they change the sound least, and those choices are made then, not before.
    - **Performance stays a priority** (the user, the same day). The live, reactive parts are
      built to run in real time. The optimization work (the parallel engine, SIMD, kernels,
      exact algebraic reductions) goes on alongside the physics; it is never deferred. The
      accurate model is not simplified to fit. A part that doesn't fit yet renders offline
      (pmrender) while that work continues.
    - In practice: the body's and the air's tables (finite elements, boundary elements, the
      radiation transfers to each mic) are computed offline. The strings, hammers, dampers,
      contacts and pedals run live, and so does the body's coupling at the bridge, because the
      strings feel the board as they play.

23. **The audio path's precision (decided 2026-12-07).** The precision study
    (`artifacts/precision/precision-report.md`) measured float against double on the same scenes.
    Float's differences are inaudible by a conservative masking model, at least 20.9 dB below its
    threshold (a model, not a listening test). They are measurable in four places, and double
    removes all four:
    - hammer forces on a still-ringing string, up to 1.1e-4 of the peak;
    - the per-step energy balance, 1e-8 to 1.1e-7 against T3's 1e-9, so only a double build
      can certify it;
    - a static energy floor in the bridge bookkeeping, 140-169 dB below a strike;
    - phase drift in long decays, up to 0.6 rad after 60 s.

    Double also removes A6's float noise floor in its sub-stepped contacts. No mixed scheme kept
    double's accuracy. Cost: 2.06-2.10 times float as a plain recompile, 1.69-1.72 times with the
    string kernels written for double (same bits); the typical scene goes from 44% to 68% of the
    period at 4 participants (S1 prototype, those kernels).
    - **Decided:** the whole audio path in double (the user, after choosing between that and
      double only for A6's sub-stepped keys). CLAUDE.md's rule changed with this entry. The
      DESIGN.md lines that say float (L77, L523, L543, L633, L724) change through ADR-0003. The
      switch: the default build and presets become double; the float configuration is kept
      compiling and tested as a non-default option. The benchmark baseline is re-measured in
      double, and the string kernels are written for double in ADR-0003's SIMD layer. A6's
      float-tolerance options are moot: in double its contacts converge with no failures.
    - **Decided (2026-12-07): the Cortex-M7 and the `.pmt` tables** (ADR-0003 9.4 and 13).
      The user: "doubles could be nice for consistency, but I'm also ok with per target until
      measured, and float64 is a goos consistent format everywhere, I'll take your
      recommendations". The Cortex-M7 build's precision is chosen for that target when it is
      measured (open question 17), double preferred for consistency; DESIGN.md L77 and L633
      say so. The `.pmt` mode tables store float64 arrays (L523): one format and one content
      hash per table in every build, the float configuration reading the same files, and no
      float32 values reaching the double path's coupling weights. The DESIGN.md lines named
      above carry ADR-0003 9.4's text as approved.
    - **Status:** ADR-0003 carries the DESIGN.md text (ab035f8, 160c4df), and the switch merged
      as 80610cb. Still to come: the benchmark baseline in double, on a quiet machine before P1,
      and the string kernels written for double (ADR-0003's P5). Open question 25 decided that
      the output buffers are part of the path (with A5, A7 and A9).

24. **Windows (decided 2026-12-07).** The user: "forget about windows builds, i will never be
    running this from windows (it can be in the backlog for maybe future work)".
    - **Decided:** Windows leaves the project's scope for the backlog. CI dropped its two
      Windows jobs, `build-test (windows-msvc)` and `plugins (windows)`, with this entry
      (`.github/workflows/ci.yml`; `scripts/ci_local.sh` never ran them). Both had failed in
      every hosted run since bd14aaf (bd14aaf, fbf823b and ab035f8): MSVC's C4244 under `/WX`
      at `tests/cpp/test_dampers_layout.cpp:240-241`, a double passed to the float
      instantiation's `T`, in a test from the dampers' cleanup (fc9d172). It stays unfixed, as
      asked. Ninja stopped there, so MSVC has never compiled the double instantiations of the
      tests on `pm::sample_t` either.
    - Kept as they are, untested: the MSVC branches in CMake and in the code, and
      `scripts/pluginval.sh`'s Windows download.
    - DESIGN.md names Windows in L588 (M0's CI matrix, as built), L599 (M11's "Windows real-time
      work queues") and L642 (the build and test matrix), and ADR-0003 plans Windows work: Q5's
      Windows default and its pool section (MMCSS, the real-time work queue, `avrt`), P6's
      Windows MMCSS, the Windows wake call and risk 8. The user, the same day: "also just drop
      windows, stop burning tokens on something that probably won't be built". So no ADR:
      L642 and L599 lost Windows directly, L588 stays (it records what M0 built), and ADR-0003's
      Windows items are dropped with the rest, its accepted text left as it was.
    - The backlog item, if Windows comes back: the two jobs as ci.yml had them at 80610cb, the
      C4244 above, a first MSVC build of the double instantiations, and ADR-0003's Windows
      items.

25. **The audio path's edge (decided 2026-12-07).** Since the switch (80610cb) the engine
    computes in double, but its outputs are float: the keys and the case write float buffers,
    pmcore returns float32 arrays, pmrender rounds a key's output to float32 before its float64
    `--hq` decimation, and the facade, the safety limiter and PM Piano's I/O are float (PM Piano
    offers hosts no double-precision processing). The difference is about -150 dB.
    - Proposal: the outputs are part of the path. The keys', the case's and the mics' outputs
      in double, pmcore's arrays float64, pmrender in float64 until it writes the file, the
      limiter in double; one rounding where the audio leaves the engine (a host's float buffer,
      or the file's sample format); and PM Piano accepts double buffers from hosts that offer
      them. It lands with the steps that build those parts: A5's piano writes double outputs
      from the start, A7 moves the keys' and the case's outputs with pmcore and pmrender, and
      A9 the facade and the plugin.
    - **Decided:** the proposal. The user: "I’ll go with a, your recommendation".

---

## What M3 needed from this review — answered on 2026-12-01

- Open questions 2 and 10-12, and ADR-0001 9.5 and 9.6: see "M3 Piano v0" at the top.

## What M4 needs (recorded now)

- The tuning system from open question 1:
  - temperaments with a chosen tonic, Scala .scl/.kbm, and MTS-ESP
  - per-instrument tuning for piano keys, unison strings and drum heads
  - tune-by-partial stretch, and compensation for the bridge's effect on pitch
  - all of it through the existing tension-for-target-partial solve at control rate
