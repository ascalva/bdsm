# Progress

Milestone entries: status, tests with their numbers, benchmarks, open questions, renders to
listen to. Newest first. Machine for all numbers: Apple M2 Pro, macOS 27, Apple clang 21,
48 kHz unless noted.

`main` holds M0-M2 and the fixes from four adversarial review rounds: PR #1, squash-merged
on 2026-12-01 as f66ec78, whose GitHub Actions run on `main` passed. M3 is in progress. Its work
collected on `milestone/m3` until 2026-12-19, when you had it merged into `main` (PR #8, merge
commit 4def224); since then each sub-step is a short-lived branch from `main`, merged once CI is
green (your words: "i don't like long living feature branches"). The repository,
`ascalva/pm-engine` on GitHub, is public since 2026-12-05.

---

## M3 Piano v0 — in progress

Branch `milestone/m3`, from `main` at f66ec78, until it merged into `main` on 2026-12-19 (PR #8);
since then, short-lived branches from `main`. DESIGN.md scope: 88 keys with unisons,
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

**Status: ADR-0005, the core ADR, accepted on 2026-12-07, and DESIGN.md amended with its text** (its
section 8: L71, L123, L128, L223 and L523, and the new T22; ADR-0001 to ADR-0004 took its notes; see
its entry below), "approve as recommended": all seven questions as recommended. **ADR-0004 approved
on 2026-12-07, and DESIGN.md amended with its text** (its section 12: L221-L223, L515, L537 and the
M3 row; L224 already had it; see the entry below), all ten questions as recommended; the glue line
it puts in M3 no longer waits for the core ADR: it follows ADR-0005 7.1, step 5 (the coupled table
with the membrane, ADR-0004 Q10 and ADR-0005 Q2 on it), once ADR-0004 Q5's residual spring and Q1's
landing-point ports exist (step 4). **ADR-0003 accepted on 2026-12-07, and DESIGN.md amended with
its text** (its 9.4, every row but the budget table's, whose text is still to be written; the five
precision rows and CLAUDE.md's "Audio path" text settled with your OK of 2026-12-07, the Cortex-M7's
precision chosen when it is measured and L523 "float64 arrays"; see its entry). ADR-0002 was
accepted on 2026-12-05 (its section 11 has the answers; question 4 makes T9's damped half "at least
20 dB below the held-C3 run", amending DESIGN.md L568). Built and merged: the contiguous-mode
layout, the control layer, the engine facade and PM Piano, the floating-point rules, the board
stand-in (I5), the safety limiter (I8), the two-axis bridge with its high-band elements (A1), the
Python piano scenes (I4), the case bank with the action impactors (I7) and the high-band FDN tail
(I6), the control-rate host update service (A2), the dampers (A3; physical dampers everywhere,
decided 2026-12-06, made faster and cleaned up in fc9d172) and the wiring of the stand-in and the
FDN into the bridge (1b1c45e). Decided 2026-12-06: the board's full modal set up to the top of the
audio band replaces the high-band elements and the FDN (ADR-0002 question 6), and multi-core and
SIMD work comes forward from M11 (ADR-0003). ADR-0003's questions 1-11 were answered on 2026-12-07,
every Level 1 (rounding-order) change gated on measured accuracy, and its question 12 the same day
("and i accept q12"), which accepted it. Decided 2026-12-07: the whole audio path in double (open
question 23; ADR-0003 carries its DESIGN.md text; the switch, `m3/double`, merged as 80610cb, and
its benchmark baseline in double committed on 2026-12-11). The board's own ADR-0004 was
approved the same day ("approve adr-0004"), which accepted it. A4 and A5 now follow ADR-0003's order
of work (its 9.1: A4 after P3, A5 after A4 and P2); A6 (top-octave sub-stepping, `m3/substep`) was
reviewed on 2026-12-08 ("install llvm again, all twelve approved, continue": every decision of the
review brief as recommended; its entry below): the approved ADR-0001 and ADR-0002 texts are in, the
four checks before the merge are done, and it merged into `milestone/m3` on 2026-12-11 as 5e552aa
(PR #2; GitHub CI's first run on A6: every job that ran passed, Linux clang-18 and g++-14, clang-20
rtsan, clang-tidy 18 included, and the two macOS arm64 jobs never started, GitHub's capacity).
ADR-0003's P1 has begun: P1.1a and P1.1b on their branches (artifacts/m3/p1/P1-plan.md). P5a, the
SIMD layer and the string kernels written for double (the engine's first step, open question 26),
merged into `milestone/m3` as 190be64 (PR #4; its entry below). P5b, the rest of ADR-0003 6.3
(the block layout with its strided per-string accessors, four-slot padding, the negated columns, the
board's eight-port dot blocks), merged as b3aa86e (PR #5; its entry below), after your
decisions of 2026-12-13 (its Level-1 step of signed zeros approved) and your approval of
ADR-0003's wording on 2026-12-14. P5b's follow-up (`m3/p5-idle`, its entry below) brings the A6
idle path on layout strings back below P5a's time at Level 0, with explicit kernels; its
verification's round 1 found no defect in the code: back for review. P3 has begun (question
29): P3.1, the check's harness (Leg B's tools, T21's scene library of 27 scenes, the records and
the lockstep driver), merged into `main` as aaa1f50 (PR #9; its entry below); P3.2, the executor
and the job protocol on synthetic jobs, merged as 90fec46 (PR #10; its entry below). The code
documentation standard after mind palace (`docs/CODE-DOCS.md`, PR #11) and the explicit test
tolerances (PR #12) are on `main` too, and the core files P3.3 builds on are documented to the
standard (its entry below). P3.3, P3.5's range kernels and P6's plan run in parallel from here
(your OK of 2026-12-20). P6's plan is decided (open question 30, 2026-12-20: every question as
recommended but 11's sessions, which run with Spotlight left on), and its ADR-0003 note is in:
5.2's P6 note, with DESIGN.md L547, L570 (T5) and L731 and CLAUDE.md's "Audio path" line as
approved. P6.0 sets macOS 11.0 as every target's deployment target, merged as 5a48ae3 (PR #16;
its entry below), and a second note (5.6 and risk 17 on that target, 7.5's conditions for P3's own
session) merged as 663ea87 (PR #17). P3.5's range kernels (their entry below) merged as 86f4814
(PR #18), after three adversarial rounds: the first found three defects in the code and three in
the write-up, the second one in the code (the tests) and two in the write-up, the third two in the
code (the tests) and two in the write-up (one a nit), all fixed on the branch. P6.1, the block pool
and the non-real-time pool on synthetic jobs (its entry below), merged as a14b247 (PR #20) after its
one check and CI's first run, which failed three of the pool's cases on CI's runners, none by a bit
(the rest rule on Linux, then stated, exact since P6.2; a race on the 3-vCPU macOS runner). P6.2, the
real-time pool on synthetic jobs (its entry below), merged as a991f3b (PR #23). P6.3, that pool's
workgroups on macOS, its own and the host's (its entry below), merged as 33628ff (PR #28). P6.4, the engine's
facade on an executor, with StubPiano's keys as its first job (its entry below), on `m3/p6-4` (PR #31). P3.3, the cluster's
job path on rows with the assemblies through jobs and T21's Leg A (its entry below), merged as
224bb9d (PR #19) after five fixes on its PR for CI (Apple clang 17's function effects, GCC's sign
of a zero, T21's coverage on small runners, the ASan build's memory, and a bound in P6.1's fork
case); its adversarial round 1 found no defect in the job
path and two in the checks (Leg B blind to the assemblies' outputs in double, and its exit status
spoiled by timing-dependent tests), fixed with its write-up defects in one batch. Round 2 found
none in the job path either, and four in the checks (two job paths no test took, the assemblies'
early unbind unchecked, a coverage check that failed under Leg B's load), fixed with its write-up
defects in one batch too. Round 3 found none in the job path either, and two in the checks
(several solver ports on one bank port, and a bound assembly's calls with new buffers, which no
check took), fixed with its write-up defects in one batch too. P3.4, the board's passes
in mode and port ranges, the sub-stepped groups as units of the job and the outputs trailing the cluster
(its entry below), is built on `m3/p3-4` (PR #27). A6 took the dampers'
cleanup (merge 325591e) and steps a physical damper on a sub-stepped key exactly (the collapsed
coupled map). Its first verification's defect (another
string's commit took a c set outside the hook into the fast contact matrices) is fixed and the five
mutants it left alive are killed; its second's (a commit or prepare() made on the fast cluster
itself pointed a damped string's step back at its own dashpot record) is fixed by refusing them
there, and the test gap it found is closed; its third's (a state set directly on a fast string's
bank left the damped idle path on its cached sums) is fixed, the four A6 gaps it listed
(sync_boundaries(), known efforts, configuration calls on a held fast cluster, retunes at a commit)
are fixed exactly, and its test gaps are closed; its fourth's (a key initialized again read its
host's previous arena, and another cluster's add_ calls changed a held group) are fixed and its test
gap (two retune kinds) is closed; its fifth's (another cluster's sync_boundaries() moved a held
group's records) is fixed and its two test gaps are closed; its sixth's (prepare() took string lists
no longer its cluster's, and crashed on a group whose init() failed) is fixed, with a configuration
fuzz; its seventh's (a list another cluster built with the same numbering, and a host built again
that jumped) is fixed, its fuzz's K = 1 item explained and settled, and its test gaps closed; its
eighth's (an attach of a string its list already held, and an attach that overwrote the entry of a
string the fast cluster still held) are fixed, and its fuzz checks every sequence. `m3/substep` is
up to date with `milestone/m3` at 49fbec3 (its first entry below): A6 runs in double by default, its
benchmarks on `pm::sample_t` and its tests that hard-coded float in double and float; rtsan had not
run on that merge (no Homebrew LLVM then; with it reinstalled, 444/444 in the review's checks).
Decided 2026-12-07: Windows is dropped (open question 24). GitHub CI was green on every job at
0306050. From bd14aaf to ab035f8 only its two Windows jobs failed (open question 24); three macOS
jobs in those runs never started ("not acquired by Runner", GitHub's macOS capacity). CI has had no
Windows job since open question 24.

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
- **Question 6 amended on 2026-12-22 (your decision): the simplified board stays for live
  playing.** You: "yes we can keep the simplified version", and on the wording, the same day:
  "yes to all except 1" (item 1 was P6.5's thread setting). The board with ADR-0002's 16 bridge
  segments, its high-band elements and the FDN is not removed when the modal path passes its
  tests: it stays in the plugin for live playing until the full board, or another board you
  approve, runs live. The full board stays the reference, and offline renders use it by default.
  The approved text is the last point of the ADR's question 6; its header, 1.2, 1.3, 4.6,
  sections 8 and 11 and section 12's table point there. DESIGN.md's approved sentence ends L230.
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

### P6.4: the engine facade on an executor, and StubPiano's keys as a job (ADR-0003 5.2, 5.5; P6's plan) — on `m3/p6-4` (PR #31)

P6's fifth sub-step (the plan, `artifacts/m3/p6/P6-plan.md`, its P6.4), from c859f4d, with the ring's fallback
(93622df, PR #30) merged in. The API tier for the facade, bit for bit for the stub's job. One check: two reviewers,
one per commit, their findings fixed in one batch. A real instrument's threads come with the plug-in (P6.5, on the
stub) and with A9 (on the piano).

The commits:
- 223d439: the facade; cc256f6: StubPiano's job, with its tests, two mutants, the benchmark and CI; and this entry.

**What** (`core/include/pm/engine/`, `core/src/`):
- *The facade takes an executor.* `prepare(rate, max_block, &executor)`; with none, as before, everything runs on the
  calling thread. Each `process()` is one block on it, opened before the block's events and closed before the limiter,
  which shares nothing. A block with nothing to share opens none, so it wakes nobody.
- *How many participants a block gets.* The front end sets a ceiling, below which the instrument's own prediction
  decides (`Count::at_most`, threads on demand), or a number that every block has, light ones too (`Count::exactly`).
  The plan had the ceiling alone; a count the user sets, and the validators' test mode, need the second.
- *StubPiano's job.* Its 88 keys are 22 units of four neighbours, which any participant may play. A unit writes each
  key's envelope and sine into rows of its own, and the audio thread folds the rows into the sum in key order, with
  the serial render's own multiply-add. The serial render stays beside it: as the reference, and as what plays if a
  job is refused.
- *The stub's prediction* is one participant at any rate below 710 kHz (4 ns per key and sample against a quarter of
  the period), a placeholder until A8 calibrates one for the piano.

**Level 0** (M2 Pro, dev; double and float):
- The job has the serial render's bits on the real-time pool and on the offline one, at every P from 1 to 8, for every
  block size from 1 to 4,096 between them, with a new choice of participants before every block. In one run a pool
  plays 1,047,552 samples at each P; from P = 2 up, 204 to 336 of its 512 blocks were shared, and its workers played
  132,000 to 356,000 units (caller and workers together, about 22 per 32 samples).
- *Outputs alone would not show it.* The stub's sum is a double and its output a float, so a sum taken in another
  order gives the same output nearly always. The tests therefore compare what the rounding drops: a second render of
  the same score with the first one's output, negated, on the sidechain (an audio engineer's null test). On a million
  samples of a busy score:

  | the keys folded in another order | sums that differ | outputs that differ | samples of the null test |
  | --- | --- | --- | --- |
  | two neighbouring keys swapped | 1.3% | none | 0.4% |
  | two units swapped | 10.9% | none | 3.6% |
  | every unit, reversed | 70.7% | none | 23.5% |

- Leg B (T21's references against the parent commit) on both commits: no bit differs, in 809 and 814 tests (double and
  float), 124 scene runs and 17 renders each

**The real-time evidence:**
- *The probe* over the facade's blocks, from block one of a fresh instance at P = 2 and 4: no allocation on any
  thread, no system call and no page fault inside a block, at most one wake per block and one park per worker outside
  it. In three runs the workers played 4,755 to 5,264 of the 11,330 units at P = 2, and 8,004 to 8,188 at P = 4.
- *Sanitizers:* no report from RealtimeSanitizer (3 runs of the new file, one each of `test_engine` and
  `test_realtime`), ThreadSanitizer (3 runs of the new file) or AddressSanitizer with UBSan (both engine files),
  Homebrew clang 23.
- *The mutants:* W13 (the units mixed in the order they finished) fails the identity cases, and only through the null
  test; W14 (a block never closed) fails the case that counts the wakes. The controls, the same cases on the real
  sources, pass.

**The check's findings** (2026-12-22; `artifacts/m3/p6/p6-4/check/`): no defect in the code. Between them the two
reviewers planted 114 wrong versions and 35 survived: 17 of those showed holes in the tests, now closed and each wrong
version that mattered planted again and caught; the others change neither an output nor a documented rule. The holes
that mattered most: a job refused in the middle of a stream; an executor of more than 8 participants, for which the
job's memory was never tried; pools that come and go, a case that passed with no job at all; and a choice of
participants that a prepare() could have lost. One build defect in a test (GCC 16) and some thirty statements that
were false in some build or unclear, corrected.

**Report-only numbers** (M2 Pro, release, ten interleaved rounds under the lock, load 5.5-8.2; ns per 128-sample
block, the median of 30 runs with their minimum in parentheses; `artifacts/m3/p6/p6-4/logs/ab.log`):

| `BM_EngineStub` (no executor) | c859f4d | the facade | with the job's code |
| --- | --- | --- | --- |
| no key | 750 (726) | 751 (734) | 756 (749) |
| 10 keys | 5,842 (5,681) | 5,848 (5,681) | 5,865 (5,670) |
| 88 keys | 43,297 (41,991) | 43,351 (42,438) | 43,389 (42,482) |

| the job on one participant | serial render | no protocol word | the threaded protocol |
| --- | --- | --- | --- |
| no key | 754 (747) | 2,037 (1,989) | 2,077 (2,055) |
| 10 keys | 5,876 (5,770) | 7,062 (6,933) | 7,358 (7,204) |
| 88 keys | 43,226 (42,408) | 43,582 (42,963) | 44,242 (42,902) |

- So without an executor the facade and the job's code cost nothing that can be seen (0.1-0.7% at the medians). Played
  by one thread, the job costs 1.3 us a block without a key, six jobs of 22 units to go through, and 0.8% at 88 keys;
  the threaded protocol adds 0.04 to 0.7 us.

**Tests** (M2 Pro, each heavy run under the lock): ctest 827 of 827 in 235 s (16 of them new; one case is skipped in
this build), pytest 688 passed and 2 skipped. `test_engine` has 30 cases and 13,422 assertions, `test_engine_jobs` 7
cases and 131,685. The first commit's own tree: ctest 816 of 816, pytest 684 passed and 2 skipped. With the ring's
fallback merged in, as pushed: ctest 828 of 828, pytest 688 passed and 2 skipped. GCC 16, upstream clang 23, the float
build and the Cortex-M7 compile the changed files without a warning.

**CI found two things** (PR #31), neither in the code. The lint job read the patched copies of two core files that W13
and W14 are made of; its pattern now begins at the checkout's root. And a case asked for 48 wakes in 48 blocks, which the
pool does not promise. On Linux a worker that comes too late for a block looks for news for 4 us before it sleeps again,
and a block that begins just then needs no wake. The GCC job had 47. The case now asks for 24, the least the rules allow;
with Linux's look given to this Mac's pool, and a random pause before each block, 60 runs had 42 to 48.

**Departures from the plan's text**, for review:
- *`Count::exactly`* (above), and a hook the plan did not name, `has_jobs()`: false, the default, keeps an instrument
  without jobs from ever opening a block.
- *Under an exact count the instrument is not asked*, so its prediction is not counted either. The plan wanted threads
  on demand "still counted" in the validators' test mode; P6.5's report cannot have that number.
- *The probe's case* is in the new `test_engine_jobs.cpp`, with the pools, not in `test_realtime.cpp`, whose
  allocation check of the facade stays as it was.

**Open questions and what to watch:**
- *An exact count above the instrument's units* gives participants with nothing to do: the caller's business.
- *P3.5 adds a second kind of job* (a control tick's) to `rt/executor.hpp`. The stub's stays a step's.
- Renders: none (the stub sounds as before, bit for bit).

### P6.3: macOS workgroups: the private interval, the host's ring and each worker's membership (ADR-0003 5.6, 5.8; P6's plan) — merged as 33628ff (PR #28)

P6's fourth sub-step (the plan, `artifacts/m3/p6/P6-plan.md`, its P6.3), from 4b84e11 with `main` merged in at
0cc7d17 (PR #26). The API tier: validation written with the code, a random life on a pretend libdispatch and
one check, a workflow of three agents, its findings fixed in one batch. No core file changes and there is no
JUCE. The new code is a target of its own, `pm::pools_workgroups`, which links AudioToolbox; pmcore links no
framework, and a test reads that from its load commands.

The commits:
- 3ddb780: the seam in the pool; e307906: the workgroups, their tests and the mutants; 1dc61d5: the bench;
- 59a1a62: the check's findings (below), and a test fault that CI's first run found;
- d531c1e: the second round's four corrections, comments only; and this entry.

**What** (`pools/`, header-only, macOS):
- *The seam* in `block_pool.hpp`: `WorkerGroups`, a runtime pointer (`set_groups`), null by default. Each worker
  calls it at its start, around every block it wakes for, and last at its stop, never inside its region.
- *`work_interval.hpp`:* `PrivateInterval`, a workgroup interval of the pool's own, for a VST3 plug-in, whose
  host cannot pass its workgroup on. Every worker joins it. One of them, the driver, starts it as it enters a
  block, with the block's own times, and finishes it as it leaves. The driver is the lowest-numbered worker
  whose join worked, chosen once in `start()`. After 8 failed blocks in a row every worker leaves until the
  next prepare.
- *`workgroup_ring.hpp`:* `WorkgroupRing`, 16 slots through which the audio thread hands the host's workgroups to
  the workers (AU and Standalone). The audio thread only takes references. The message thread drops them, once
  no worker is in the slot or about to be. The same workgroup again is no change, null sends the workers back to
  the private interval, and so does a ring that is full or changed a 9th time within a second, until the next
  prepare. (As merged in PR #28, such a ring took them out of any workgroup: "After the merge", below.)
- *`membership.hpp`:* `Membership`, the seam's implementation. Each worker is in one workgroup at most and moves
  as it wakes, before its region opens. It starts in the private interval, for every format (your decision on
  question 10). The blocks the interval did not cover are counted, by why, for P6.5's report.

**What the system does** (this M2 Pro with macOS 27; CI's virtual machine with macOS 15 where it is named):
- *Any thread may join,* real time or not, on both systems. ADR-0003 5.6 and the plan expect `EINVAL` for a
  thread without a time constraint. The code keeps the rule: only workers whose class call succeeded join.
- *`os_workgroup_max_parallel_threads`* gives 8 for our interval and for the default output device's workgroup
  alike, as the plan inferred (3 on CI's 3 vCPUs).
- *Either clock may be ahead.* Here the duration counter is 46.8 days behind `mach_absolute_time`; the plan had
  it ahead after a sleep. A start stamped with it would be accepted, its deadline long past.
- *`AudioWorkIntervalCreate`* takes 70-125 ms the first time in a process and a few microseconds after that: the
  first `prepare` pays it, on the message thread.
- *What ends the process,* each tried in a process of its own: a start or a finish by a thread that is not a
  member; a leave with no join behind it, on another thread, twice, or with another workgroup's token; the last
  release of a started interval; the exit of a thread that is a member. The code asks its own mark of membership
  before every such call.

**Where the workers run** (three workers, blocks of 128 samples, 300 us of work each, a quiet machine; report-only,
`artifacts/m3/p6/p6-3/placement/`). A private interval helps only while it is driven:

| the workers are in | runs on efficiency cores | the last worker is in the block after (a run's mean), us |
| --- | --- | --- |
| no workgroup | 7 of 10 | 18.7-22.0 in those runs, 10.7-16.7 in the others |
| the private interval, not driven | 10 of 10 | 19.4-23.0 |
| the private interval, driven in every block | 0 of 10 | 10.2-17.3 |
| the caller's own workgroup (an AU's case) | 0 of 10 | 8.7-17.5 |

- *An idle stretch cools the interval down.* When the patch is quiet, blocks run on the caller alone and the
  driver sleeps. After up to 80 ms of that nothing changes. After 100 ms or more the workers' next block starts on
  the efficiency cores, and at times the one after it: the last worker is in after 31-42 us instead of 9-16, and
  works at a fraction of the speed. That is the first loud block after a silence.
- *One block at P = 2 in every 80 ms prevents it* (0 of 8 runs cooled down, over idle stretches of 1 s): the
  driver wakes and drives the interval. This is for P6.5's Auto mode.
- The first block after the pool's start begins on the efficiency cores too.

**Departures from the plan's text**, for review:
- *The join before the time constraint* is reported, not checked, since the system lets it.
- *A finish follows every failed start,* not only when the interval is known to be open. With nothing open it fails
  with `EINVAL`, as it should, and is not counted.
- *An interval that nothing could finish is abandoned.* If the driver's last finish fails, and its second try as
  it leaves fails too, releasing the interval would end the process. It is let go and counted.
- *The ring keeps the host's current workgroup across a prepare,* because the system calls the observer only when
  the render context changes.
- *W15 under RealtimeSanitizer* runs on the ring alone: with workers running jobs, libdispatch ends the mutant's
  process first, at a worker's leave.
- *That pmcore loads no framework* is read from the module's file, not from a running process: uv's Python loads
  AudioToolbox itself.

**The check's findings** (2026-12-22, on 1dc61d5: two reviewers, one of the code and one of its evidence, then one
verifier who re-ran what could be run): ten, all confirmed, fixed in one batch (59a1a62):
- *Code:*
  - A1, the one serious defect. `EINVAL` from a finish was taken to mean that the interval was closed. It can also be
    the kernel's refusal, after which libdispatch still counts the interval as started, so the pool's next release
    would have ended the host's process. The reviewer provoked it by hand; nobody has seen it in normal use. Now only a
    finish that returned 0 closes the interval, and one that nothing could finish is abandoned whatever the error. The
    pretend libdispatch refuses with both errors now, and the old code fails three cases on it.
  - A2: if the driver could not come back from the host's workgroup, or no worker could join at the start, the others
    could sit in an interval that nobody drives, uncounted. Such an interval is given up until the next prepare.
  - The verifier's own: a start that the kernel refuses returns -1 with its reason in `errno`. The reason is counted.
- *Tests:*
  - B1: the teardown case wanted the interval open still at the stop, which a caller without a core for 50 ms breaks (1
    of 30 runs here with every core busy). B2: the platform case could hang if its worker came 2 s late.
- *Write-up:* A3, the escape marks' second use (calls that do not block but carry no annotation); B3, which cases have
  no watchdog; B4, a number of blocks in a report; B5, that only a Mac runs the ring under ThreadSanitizer; B6, which of
  the fakes' calls lock.

**The second round** (one reviewer of the fixes, one verifier, since A1 was a code defect): no code defect. Four
statements said too much, and are corrected:
- `membership.hpp` had it that no worker stays in an interval that nobody can drive. One case is left, which it names
  now (the open questions, below).
- `work_interval.hpp` had it that a block admits the driver before any other worker, and that a driver refused by the
  caller's class is out until the next prepare. Neither always holds.
- `tests/cpp/CMakeLists.txt` had it that every threaded case but the probe's has a watchdog. The case on the
  platform's rules runs no pool, and has none.

**CI's runs** (PR #28):
- *Run 1, at 3d0467f* (before the check's fixes): green on Linux (745/745 with clang and with GCC, rtsan 744/744, tsan
  115/115, float 743/743) and in `macos-pools`, whose log answered the questions about macOS 15 above. Build-test
  macos-arm64 got no runner the first time. Run again, it failed one case: the probe's, by one page fault. The fault
  was the test's method, not the pool: it compared the first instance in the process, which takes the faults of code
  run for the first time, with one other. It now judges its windows as the pool's own case does, by the helper both
  share (`run_rt_instances`).
- *Run 2, at 59a1a62:* green in every job that ran: build-test 745/745 with clang and with GCC and 759/759 on macOS,
  rtsan 744/744, tsan 115/115, float 743/743, `macos-pools` (the new file 175,326 assertions in 27 cases) and one of
  the sanitizers' shards (370/370). `plugins (macos)` got no runner, and the other shard was still running at the next
  push.

**After the merge** (`m3/p6-3-fallback`): your two decisions on ADR-0003, both approved on 2026-12-22 ("i approve
both"). They are the last two bullets of 5.2's P6 note.
- *A ring that gives up sends the workers back to the private interval,* no longer out of any workgroup. Its word
  now says what it says after a null, so the word's third state is gone and `Membership`'s code did not change. The
  driver starts the interval in the next block.
- *Which threads may join:* the note says what was measured. The code joined only real-time workers already.
- *Where the workers run* (report-only, real workgroups: the workers in the caller's, as in an AU, and the ring
  giving up at block 300 of 900; 10 runs each way, at a load of 7 to 10). No worker was on an efficiency core with the
  old headers or the new, before the ring gave up or after, so this run does not show the gain: P6.3 measured it on a
  quiet machine (efficiency cores in 7 runs of 10 in no workgroup, in none in the interval). It shows the cost, the
  driver's call: the last worker is in 9.1 us after the block's start (8.8-9.3) instead of 7.6 (7.5-7.8). The pools'
  measurement night takes both again.
- *Tests:* the cases of a ring that gave up now want the interval, driven in every block, on the pretend libdispatch
  and on real workgroups. One is new: a host that changes workgroups before every block. All of them fail on the
  headers as merged in PR #28. The random lives had never met a ring that gave up; now their 24 seeds fill it 101
  times and hurry it 108 times, and break no rule.
- *The one check* (one reviewer): no code defect. One test was too weak: every block of the new case ran within the
  second in which the rate rule alone holds, so a ring that opened again by itself would have passed. It now runs past
  that second and fails on such a ring. Four wording points, corrected (`artifacts/m3/p6/p6-3/check/fallback.md`, with
  the six wrong versions of the code that were tried: each fails a case).
- *Numbers* (M2 Pro, dev): `test_workgroups` has 28 cases and 241,669 assertions, ten runs of ten. ctest 812 of 812;
  pytest 684 passed, 2 skipped. The changed cases 50 times each at P up to 8, 3 and 2, and at 8 and 3 beside twelve
  busy loops: no failure in 1,275 runs (at P up to 2 one case is skipped: it needs three participants). Three runs each
  under RealtimeSanitizer, ThreadSanitizer and AddressSanitizer: no report. The mutants W11, W12, W15 and W16 fail their
  cases, W15 also under RealtimeSanitizer (a `free` on the audio thread), and the controls pass.
- *CI's nightly run* has a concurrency group of its own now. It shared `main`'s with the pushes, so P6.3's merge stopped
  the night of 2026-12-22 during fuzz-full, which has not finished on `main` since 86f4814. Its budget goes from 150 to
  350 minutes until P3.6 splits the job: T21's two pool cases have not finished on a hosted runner yet, and by estimate
  need 150 there on their own (`ci.yml` has the numbers).

**Level 0** (dev, M2 Pro). The serial twin's bits at every P from 1 to 8 with the membership moving under the jobs:
400 blocks at each P, the ring moved before one block in three (a workgroup, a null, the same again), a tenth of
the joins and a twentieth of the starts and finishes made to fail, the workers resting every 5 ms. In ten
runs at P = 3 to 8 the workers were in one workgroup together in 142-361 of the 400 blocks, and in different ones in
45-179.
- *A random life* on the pretend libdispatch, which checks every call against the rules that end the process: 24
  seeds at P = 4, 884 starts of the pool, 874 stops (410 inside a block), 12,094 deliveries, calls failing at
  random. No rule broken, no reference left over but the 11-17 intervals a run that nothing could finish.
- *The ring at full speed* on real workgroups (P = 4): the audio thread delivers, three workers follow and the
  message thread reclaims all at once, up to 1,500 deliveries in 3,000 blocks.

**The real-time evidence:**
- *The probe,* from block one in a fresh instance at P = 2 and 4 (2 and 3 on CI), the workers in the private
  interval: 48 blocks, no system call and no page fault in participant 0's windows, no allocation or free in a
  region, one park per worker and block; and exactly the calls ADR-0003 5.8 names, all outside the regions: a join
  and a leave per worker, a start and a finish per block, from the driver.
- *RealtimeSanitizer* (Homebrew clang here and in `macos-pools`): no report in any case, real workgroups delivered,
  replaced and withdrawn while jobs run included, where the ring's reference is the last. The mutant W15, which
  releases the replaced workgroup on the audio thread, is reported there: libdispatch's `free`.
- *ThreadSanitizer:* no report in either real-time pool file, the ring at full speed included. The new
  one ran 3 times (27 cases, 70,958 assertions).

**The mutants** (`scripts/mutants/run.sh`; table in `artifacts/m3/p6/p6-3/mutants.md`): 60 rows, 55
caught and 5 that pass as they should (M1 to M3 where the change cannot show; M18 and M19, whose code both paths call).
The 12 controls pass. P6.3's own four, all on the pretend libdispatch:
- W11, a failed join taken for one that worked, so that a worker outside the interval would drive it;
- W12, a slot reclaimed while a worker is in it;
- W15, the replaced workgroup released on the audio thread (RealtimeSanitizer reports its `free` too, in a case of its
  own, `mutant_W15_free`);
- W16, the interval's start stamped with the duration counter.

**Report-only numbers** (`pm_workgroup_bench`, the release build at 59a1a62; 7 rounds under the lock, the 1-minute load
5.0-6.0 at the rounds' starts; `artifacts/m3/p6/p6-3/logs/bench.log`), medians in us with the 99th percentile in
parentheses:
- *The calls alone,* on a real-time thread:

  | call | just awake | again at once |
  | --- | --- | --- |
  | join | 1.7 (8.4) | 0.9 (2.7) |
  | start | 3.4 (8.5) | 2.8 (8.1) |
  | finish | 2.5 (6.5) | 2.3 (6.2) |
  | leave | 0.8 (2.8) | 0.8 (2.5) |

- *In blocks of 128 samples,* paced as a host's, the caller real time and in an interval of its own:

  | the workers are in | workers | `begin_block` | the last worker in, from the block's start | the driver's start | its finish |
  | --- | --- | --- | --- | --- | --- |
  | no workgroup | 1 | 2.2 (6.1) | 18.0 (24.4) | | |
  | no workgroup | 3 | 4.3 (13.6) | 22.5 (32.2) | | |
  | the private interval | 1 | 0.7 (5.2) | 9.3 (17.3) | 1.5 (4.4) | 5.6 (10.1) |
  | the private interval | 3 | 1.3 (8.5) | 10.8 (19.7) | 1.9 (6.0) | 8.0 (12.0) |
  | the caller's own workgroup | 1 | 0.7 (5.0) | 7.0 (13.8) | | |
  | the caller's own workgroup | 3 | 1.3 (7.5) | 8.8 (15.7) | | |

- So a workgroup about halves the time until the workers are in the block, and makes the caller's wake cheaper. The
  driver pays 1.5-1.9 us before it can take its first unit; its finish comes after its last, on its own thread.

**Tests** (M2 Pro, each heavy run under the lock):
- At 59a1a62, dev: ctest 759/759 in 166 s, pytest 676 passed and 2 skipped in 65 s, no warning. The new file,
  `test_workgroups`, has 27 cases and 240,700 assertions. The same counts again at d531c1e.
- The new file repeated: at P up to 8, 3 and 2 on an idle machine (30 runs each), and up to 8 and 3 with 12 busy loops
  (25 each). 0 of the 140 runs fail; before the check's fixes 1 of 30 busy ones did (B1).
- RealtimeSanitizer and ThreadSanitizer (Homebrew clang 23, with `-Werror`), and ASan with UBSan: 3 runs each of the
  new file, no report. `test_realtime_pool` passes under the first two.
- An emulated Linux, where only the seam compiles: its case with the real-time class refused, then granted, 0 of 3 runs
  fail each.

**Open questions and what to watch:**
- *The two questions on ADR-0003,* where the workers go once the ring gives up and which threads may join, are
  decided: "i approve both" (2026-12-22; "After the merge", above).
- *The private interval cools down after 100 ms without a parallel block* (above). P6.5's Auto mode should give the
  driver a block in every 80 ms while the workers are in the interval, or accept a first loud block on efficiency
  cores; P6.7 should measure it with real jobs, and A9 in Live, before Q6(a) is settled.
- *What P6.5 owes these headers:* the stamps in every block `wants_stamps()` asks for; `reclaim()` about twice a
  second from the message thread; `prepare()` before each `start()`; JUCE's traits for the ring, whose join does not
  say whether it worked (PL3).
- *An interval whose driver the blocks do not admit* stays undriven while other workers are in it. Two failures of
  one worker's call alone lead there, neither ever seen: the caller's class refused for the driver, until a later
  class call matches it; or a failed join at the start of a worker numbered below the driver, which comes into the
  interval later and works alone in blocks too small for both. `missed` counts it; P6.5's report should show it. The
  second could be closed in code by keeping that worker out, at the price of the driven interval in every full block.
- *Real hosts are untested:* no plug-in links this yet (P6.5), and A9 is the test in Live.
- Renders: none (P6.3 adds no sound).

### P6.2: the real-time pool, the timed spin and the block's records, on synthetic jobs (ADR-0003 5.2, 5.4-5.6, 5.8; P6's plan) — merged as a991f3b (PR #23)

P6's third sub-step (the plan, `artifacts/m3/p6/P6-plan.md`, its P6.2), from 299d4e5 with `main` merged
in at 328b571 (PR #22) and at 053772b (PR #24). The API tier: validation written with the code, the
lifecycle fuzz on the real-time pool and one check, a workflow of three agents, its findings fixed in
one batch. It includes your decision of 2026-12-21: the rest rule is exact on Linux. No core file
changes.

The commits:
- 700512e: the pool, `timed_spin.hpp`, `participation.hpp`, the real-time class in `thread_class.hpp`,
  the tests and the mutants W7-W10b;
- fff6b9c: P6.1's two Linux reports are checks again;
- 167d7c1: four defects found on re-reading the pool, before the check (below);
- 8d34f0d: P3.2's protocol mutants under `TimedSpin`; 59c214c: the bench; f5a294f: CI's two steps;
- 26bb4ca: the poll before a Linux worker's park, after CI's first run (below); 36701b5: the priority
  test's control;
- 6afd9a9: the check's findings (below); 2eec747 and d52292d: test faults found by CI's fourth and fifth
  runs and by rehearsing its runners here;
- 7266937: the priority test's control in sanitizer builds; e5ed9a7: two faults of the bench (below);
- c13ac25: the tests' run-on loops bounded by time, after CI's eighth run (below); and this entry.

**What** (`pools/`, header-only, `pm::pools`):
- *`timed_spin.hpp`:* `counter_now()` (arm64's CNTVCT_EL0; an invariant TSC on x86-64, its rate
  measured once per process over 10 ms; a spin count where neither is usable, reported) and
  `TimedSpin`: SpinWait's spin, with participant 0's waits on claimed units timed once they outlast 64
  checks. Per block it keeps the longest wait at a sample-scope site, the wait in excess of the job's
  own busy time at the job-scope site, and the total (reported only). The sites are a `switch` with no
  default, so a new wait site fails the build until it is classified.
- *`thread_class.hpp`, the real-time half.* macOS: each worker declares a pending time constraint as it
  starts, and `apply_caller_class` gives every worker the caller's own values through its port, clamped
  (constraint at least 50 us; computation in [max(constraint / 2, 50 us), min(constraint, 50 ms)]).
  Linux: `SCHED_FIFO` at priority 1 at creation, then the caller's policy and priority through the
  handles; the pool's participants at most the usable CPUs less one.
- *`block_pool.hpp`:* `RealtimePool<Wait>` (a static_assert: the policy is real time); no worker
  admitted while the class is pending; a worker whose class call fails left out, one participant fewer,
  counted; a class that cannot be matched at all reported (`class_unmatched`); `ProcessBudget`, one
  count of the process's real-time workers, reserved in `begin_block` and returned in `end_block`; the
  block's stamps, each worker's join and participant 0's waits in `BlockStats`; the in-block loop
  declared nonblocking, its spin cap (50 ms) read from the counter.
- *`participation.hpp`:* `StallDetector` and `AdaptiveCap`, the front end's decisions after each block
  (the plan's provisional values, question 11(b)).
- *The rest rule on Linux* (your decision of 2026-12-21). The block word's park is the futex itself,
  after a 4 us poll of the pool's own: a park blocked only if it lasted `rest_min` (10 us) and
  `FUTEX_WAIT` returned 0, so the kernel put the worker to sleep. The other way you left open, the
  kernel's switch count, is a system call per block that ADR-0003 5.8 does not allow. No contract
  changes; the wake is the same one escape, a raw `FUTEX_WAKE`.
- *CI:* a step that raises the Linux runner's real-time limit and runs the class cases and the fuzz
  under `SCHED_FIFO` (your OK of 2026-12-20, question 8(b)), and the job `macos-pools`: the real-time
  pool, its rules and the platform parts under RealtimeSanitizer on macOS, with
  `-Werror=function-effects`.

**Departures from the plan's text**, for review:
- *Both backoffs count test blocks*, blocks with at least the participants of the one that fired (or
  lowered the cap) last, not every block after a restore or a step up (the check's finding A1, below).
- *The adaptive cap's wait* counts blocks of one as well as evidence blocks. As the plan words it ("256
  evidence blocks later"), a cap of 1 would never rise again: a block at P = 1 is no evidence.
- *A class that no worker matches* at `apply_caller_class` leaves the workers asleep until the owner's
  `stop()`, not stopped there: the caller's blocks may be running (the first defect below).
- *W7* is a build that must fail, run by ctest, in place of a `try_compile`. *W8* is caught on Linux
  only: RealtimeSanitizer does not intercept macOS's `__ulock_wake`.
- *Names:* `ProcessBudget` lives in `block_pool.hpp`; `RealtimePool` is an alias with a checked policy.

**Four defects found on re-reading the pool** (167d7c1, before the check), each with a test:
- `apply_caller_class` stopped the workers when every class call failed. It may run while the caller's
  blocks do, and `stop()` writes the caller's own state. Now no worker is ready and they sleep until the
  owner's `stop()`.
- With a worker failed, `begin_block` admitted a higher-numbered one in its place, which no job of that
  cap has a share for: it spun for nothing and held one of the budget's workers.
- A difference of two counter reads could wrap where a thread moves to a core whose counter runs behind
  (a virtual machine's TSC): a stall that never was.
- A pool destroyed inside a block kept its grant from the budget.

**CI's runs** (PR #23, 2026-12-21), each with its cause; none was a wrong bit or a sanitizer's report:
- *Run 1, at fff6b9c.* Every Linux branch compiled at once (clang 18 and 20, GCC 14, Apple clang 17). It
  found a defect of the Linux park in performance: the raw futex sleeps at once, where the standard
  library first polls the word, so in back-to-back blocks the workers slept in the microsecond between
  two blocks. Under ThreadSanitizer 99% of the workers' blocks were a context switch, and
  `begin_block`'s median was 5.5 us. The 4 us poll, before a worker counts itself as a sleeper, fixes
  it: such a block costs `begin_block` no system call.
- *Run 2, at f5a294f:* `macos-pools` passed. In build-test macos-arm64 a 20 us block was stretched past
  the late threshold on the 3-vCPU runner; the case now judges the blocks that stayed short.
- *Run 3, at 36701b5.* On Linux the exact rule holds by the kernel's own count: P6.1's two rest cases
  pass as checks, under ThreadSanitizer too (tsan 113/113, build-test 740/740 with clang and with GCC).
  Two cases assumed a core for the test's own thread on the 3-vCPU macOS runner: the held wait's (now
  without a margin in time) and P6.1's "the parking pool's second wake" (now at most the cores'
  participants).
- *Run 4, at 6afd9a9* (the check's fixes): three faults of its new tests, none of the pool's. The
  class-failure case asked for more real-time workers than Linux's new limit allows; the fuzz's count of
  failed class calls missed those of a pool of one worker, whose start they refuse; the M22b case under
  `TimedSpin` expected a timed wait that need not come. Before the next push the runners were rehearsed
  on this Mac, which found one more (the adaptive case could miss its hold): the tests at P up to 8, 4,
  3 and 2, repeated, also with every core busy, and an emulated Linux (4 usable CPUs, the real-time
  class refused, then granted; the park's return as the futex's).
- *Run 5, at 2eec747:* two cases on the runners again, neither a fault of the pool's. Under
  ThreadSanitizer the spin-count fallback's bound was too tight (a sanitizer slows a wait's checks more
  than the measured spin), and on the 3-vCPU macOS runner a P6.1 case ended before each worker had read
  both kinds of block. Both now wait, within a bound, for what they check (d52292d). The rest passed:
  build-test 744/744 with clang and with GCC, float 742/742, rtsan 743/743, the `SCHED_FIFO` step (5
  cases, 31,639 assertions), `macos-pools` (21 cases, 54,469 assertions) and the sanitizers' first
  shard; the second was cancelled by the next push.
- *Run 6, at d52292d:* green in every job. Build-test 744/744 with clang and with GCC and 730/730 on
  macOS, tsan 114/114, rtsan 743/743, float 742/742, the sanitizers' shards 370/370 each, the
  `SCHED_FIFO` step (5 cases, 31,645 assertions) and `macos-pools` (21 cases, 54,433 assertions).
- *Run 7, at 4076157* (7266937 and e5ed9a7, with `main` at 053772b): green in every job that finished; the
  next push stopped rtsan and the sanitizers' two shards.
- *Run 8, at 539ba4b* (this entry's first version, docs only): one P6.1 case failed on the 3-vCPU macOS
  runner, "the caller on a different thread every block". Neither worker ran a unit in its 360 blocks; the
  whole case took 0.36 s. A count of blocks had been too short a bound there twice before (P3.3's fork case
  and run 5's facts case), so every loop of the two pool files that runs on until a worker has taken part is
  now bounded by time (c13ac25). The cases also require every worker ready first, so that a repeat would
  tell a starved worker from one the pool left out. The failure could not be made here, with up to 28
  threads spinning at the workers' own class.
- *Run 9, at c646e2f:* green, all 18 checks (GitHub had no runner for one macOS job, run again). Merged.

**After the merge** (`m3/p6-2-second-wake`): one more P6.1 case, from main's CI at 328b571 (the float job on 4
vCPUs). "The parking pool's second wake", its spin pool's part: 1 worker of 3 arrived in the first job,
after its 10 s limit.
- The cause: that part ran with a 2 ms spin cap. A caller that loses its core for 2 ms between
  `begin_block` and `run()` finds its workers gone (they joined, found no job for the cap and parked early),
  and a spin pool never wakes them in that block. The offline pool's part had the same fault in PR #20's
  first run.
- The fix: 100 ms (x `kSlow`) there too. Shown both ways, at P = 4: with the caller paused 5 ms before the
  first job, the case fails 3 of 3 runs with the old cap and 0 of 3 with the new; with 14 and 28 threads
  spinning at the workers' own class it failed 5 of 50 runs before (0 to 2 of the 3 workers came; on CI, 1)
  and fails 0 of 50 now.
- Two comments of the core's and one of `pools/`' that P6.1 and P6.2 made stale are corrected (which pools
  implement the executor's interface, who runs each wait policy); no code changes there
  (`scripts/docs_check.py`), and the M patches still apply.
- Tests: ctest 730/730 (168 s), pytest 667 passed and 2 skipped (dev, M2 Pro).

**The check's findings** (2026-12-21, on 36701b5's tree but for a few lines of its tests: two reviewers,
one of the pool and one of its evidence, then one verifier who re-ran what could be run): 17 findings,
all confirmed, none a wrong bit, a race or a hang. Fixed in one batch (6afd9a9), so no second round:
- *Code:*
  - A1: both backoffs counted every evidence block after a restore or a step up. Threads on demand run
    light blocks below the cap, which say nothing of whether the cap that failed holds now. In a
    simulated load of 100 light blocks for every 20 heavy ones, a worker that always stalls at P = 4
    fired the detector 1,670 times in a million blocks, and one always absent there lowered the cap
    2,778 times. Counting test blocks only: 68 and 66, as with heavy blocks alone (69 and 67).
  - A4: 4,096 clean blocks reset the adaptive cap's wait with a step still down, so the step after it
    came too soon. It resets at the ceiling only.
  - A2: on Linux a real-time caller whose policy carries `SCHED_RESET_ON_FORK` read as an ordinary
    thread, and the pool would never have run. rtkit, through which desktop audio threads get real time,
    asks for that flag. It is masked where the policy is read.
  - A3: on Linux the pool took participants up to the usable CPUs; the plan's cap is one fewer (PL7).
  - B13: after a `stop()` inside a block, its statistics showed the workers that had joined it as
    absent.
  - B4: the mutant table had a row for W8, whose target exists only in a Linux rtsan build, so the table
    could never pass. The row is gone (W8 is ctest's `mutant_W8_wake`).
- *Tests that showed less than they said:*
  - B1: the identity case ran nearly every block at one participant, without a rest or a budget
    exclusion. The rules now choose every third block's cap, and the case checks that each condition
    happened at every P above 1.
  - B2: on Linux without the real-time limit the lifecycle fuzz never had a worker. It now falls back to
    interactive workers and checks that workers start, fail, are admitted and join; the `SCHED_FIFO`
    step runs it with FIFO workers.
  - B3: the budget case never compared what three pools held at once with the total. B5: the class
    failures needed 4 cores, which no macOS runner has; they run at 3 participants too. B6: neither rule
    was tested at the 64th block and the 65th. B10: the held wait's lower bounds were margins in time.
    B11: nothing showed that a wait was timed in the mutants' runs under `TimedSpin`.
- *Write-up:* B7, what a wake costs on Linux (always a system call); B8, how the adaptive case holds its
  worker; B9, four sentences; B12, a cost "per timed wait" in the bench that was none.

**Level 0** (dev, M2 Pro). The serial twin's bits at every P from 1 to 8 under
`RealtimePool<TimedSpin>`: 400 blocks at each P, 1-3 jobs a block, the caps random, worker 2's class
failed throughout, the class pending for the first 30 blocks. From the blocks' own statistics, at each P
above 1:
- all the block's workers together in 66-184 blocks; a worker resting in 62-213, absent in 36-57, left
  out by the budget in 24-52;
- the cap lowered by the rules in 84-110 (6-10 stall firings, 3-14 steps down, 2-4 up).

The lifecycle fuzz on the real-time pool (3 seeds of 2,000 steps, P up to 4): 84 starts (63 with
workers), 68 class calls made to fail, 442 blocks (37 admitted a worker, 34 were joined by one), 163
jobs, the caller's class applied 67 times. Every refusal is the documented one, nothing hangs, and the
bits are the twin's.

**The real-time evidence:**
- *The probe,* from block one in a fresh instance at P = 2 and 4 (2 and 3 on macos-15): nothing in a
  region (no allocation, free or page fault; on Linux no system call), at most one wake on the audio
  thread and one park per worker and block.
- *RealtimeSanitizer* around a nonblocking block function at P = 1, 2 and 4 (3 on CI's macOS runner),
  the workers' in-block loop included: no report, here, in CI's Linux rtsan job and in `macos-pools`.
- *Priority* (macOS, P = 3, back-to-back 1,024-sample blocks): every worker stays at 97 for 60 s (2,813
  blocks, 927 rests; the release build) and in each 10 s run of the dev build (469 blocks, 152-154
  rests). The control, the rest rule off for 4 s: a worker falls to priority 0. Under ThreadSanitizer
  the control shows nothing (there the workers sleep between blocks on their own, 6-8 times a second),
  so in sanitizer builds it is reported, not checked.
- *Blocks of a few microseconds,* P6.1's open question (P = 3, 5 s each, a scratch program): the workers
  stayed at 97 in 500, 8, 5, 3 and 1 us blocks. The rests that blocked fell from 49 per worker to 6-8 at
  1 us, with about 38,000 tried again there; the workers joined at least 97% of the blocks. So there is
  no demotion, by a thin margin at 1 us; threads on demand would run such blocks at P = 1.

**The mutants** (`scripts/mutants/run.sh`, its rows for P3.2's protocol and the pools; table in
`artifacts/m3/p6/p6-2/mutants.md`): 39 rows, every one caught, and the 8 controls pass.
- P3.2's protocol: 14 rows under `SpinWait` and 12 under `TimedSpin` (all but M6b and M22a's serial row,
  which have no wait policy).
- P6.1's W1-W6b: 10 rows. P6.2's: W9 (a worker whose class failed, admitted), W10 and W10b (the clamp
  without its ceiling, and without its floor).
- W7 and W8 are ctest's: W7 does not compile (`mutant_W7_compile`, in every ctest run) and
  RealtimeSanitizer stops W8 (`mutant_W8_wake`, CI's Linux rtsan job).

**Report-only numbers** (`pm_pool_bench`, the release build at e5ed9a7; 7 interleaved rounds under the
lock, the 1-minute load 3.8-4.9 at the rounds' starts; `artifacts/m3/p6/p6-2/logs/ev2-bench.log`):
- *A wait's cost* on one thread, medians in ns, with minima in parentheses:

  | checks before it is met | `SpinWait` | `TimedSpin`, 16 lazy checks | 64 | 256 |
  | --- | --- | --- | --- | --- |
  | 8 | 72 (69) | 69 (67) | 73 (69) | 72 (69) |
  | 100 | 889 (865) | 939 (882) | 907 (881) | 867 (863) |
  | 1,000 | 8,710 (8,694) | 8,735 (8,672) | 8,852 (8,699) | 9,095 (8,685) |

  So a wait shorter than the lazy checks costs what `SpinWait`'s does, and timing one adds about 16 ns
  (the minima at 100 checks).
- *The synthetic job* (a block of one 32-sample job, back to back; 16 pools per policy and round, the
  policies in turn): a pool's median block in us, the median over the pools, with the lowest in
  parentheses:

  | workers | `SpinWait` | `TimedSpin`, 16 lazy checks | 64 | 256 | timed waits per block (64) |
  | --- | --- | --- | --- | --- | --- |
  | 1 | 41.6 (39.9) | 38.9 (37.1) | 38.9 (37.0) | 38.9 (36.9) | 0.01 |
  | 2 | 37.5 (34.3) | 35.2 (33.8) | 35.5 (33.4) | 35.5 (33.6) | 0.16 |
  | 3 | 40.0 (39.3) | 39.3 (38.6) | 39.4 (38.8) | 39.4 (38.7) | 0.86 |

  `TimedSpin` costs no more than `SpinWait` here at any setting, so 64 stands. It is even 1.5-6.5%
  faster; the cause is not looked into.
- *Paced blocks* (idle time between them, the caller real time as in a host), medians in us at 1, 2 and
  3 workers:

  | period, samples | `begin_block`, which wakes | the last worker in the job |
  | --- | --- | --- |
  | 32 | 0.9, 1.0, 1.3 | 6.8, 7.5, 8.1 |
  | 64 | 1.0, 1.3, 1.7 | 7.5, 9.0, 9.8 |
  | 128 | 3.4, 4.1, 5.3 | 15.6, 16.0, 20.0 |
  | 256 | 4.5, 5.7, 7.5 | 18.9, 21.2, 24.6 |
  | 512 | 6.1, 7.6, 8.9 | 21.4, 23.7, 26.3 |
  | 1,024 | 7.6, 9.2, 10.9 | 24.3, 26.2, 29.0 |

  Every block woke its workers, and a wake takes longer after a longer idle time.
- *Two faults of the bench,* seen in its first full run, each traced with a scratch program and fixed:
  - One pool per policy and round compared where the system put the threads, not the policies. With
    three workers a block takes 33-34 us with every thread in one cluster of performance cores and
    114-120 us across both, and a pool keeps its placement. That run had `TimedSpin` 20 us faster than
    `SpinWait`.
  - The paced blocks' caller was an ordinary thread, and a real-time worker it woke could take its core.
    With three workers at 512 samples it changed core in three blocks of four, and `begin_block`'s
    median was 59-68 us, against 9 us from a real-time caller, which never moved.
- *P6.1's pools* in the same run stay near its numbers: waking 3 and 7 parked workers takes 2.3 and 7.3
  us (2.2 and 7.4 there), and a back-to-back `begin_block` 0.04-0.29 us.

**Tests** (M2 Pro, each heavy run under the lock):
- At c13ac25, dev: ctest 730/730 in 162 s, pytest 667 passed and 2 skipped in 64 s, no warning; with 14
  threads spinning at the workers' own class and P up to 3 and 4, `test_block_pool` 0 of 4 runs fail and
  `test_realtime_pool` 0 of 6.
- At d52292d, dev, rehearsing CI's runners: `test_realtime_pool` at P up to 4 and 3 on a quiet machine,
  and at P up to 8, 4 and 3 with 12 busy loops, 0 of 15 runs fail; `test_block_pool` with the loops, 0
  of 2.
- The pools' six test binaries and the bench's smoke run, in each build with `-Werror` and no warning,
  at d52292d's tests: release (`test_realtime_pool` 84,490 assertions, `test_block_pool` 243,493);
  RealtimeSanitizer (Homebrew clang 23), no report; ThreadSanitizer (the same clang, P up to 8), 0
  reports, with one failure, the priority case's control. After 7266937 `test_realtime_pool` passes
  there too.
- ASan with UBSan and GCC ran in CI only, on Linux.

**Open questions and what to watch:**
- *ADR-0003 5.3* names `std::atomic<uint32_t>::wait` for the park between blocks. On Linux it is now the
  futex itself, after a 4 us poll. You approved one line for it on 2026-12-21 ("i approve adding it"),
  now the last bullet of 5.2's P6 note: "On Linux the block word's park and wake are the futex calls
  (`FUTEX_WAIT`, `FUTEX_WAKE`), after a 4 us poll of the word, so that a rest counts as blocking only if
  the worker slept."
- *The rules' values are provisional* (question 11(b)): the detector's share and hold, the adaptive
  cap's thresholds, the 64 lazy checks, the 50 ms spin cap. P6.7's session and A9 re-tune them.
- *The poll could spare macOS a call too.* There a worker counts itself as a sleeper before libc++
  polls, so `begin_block` calls `notify_all` in nearly every back-to-back block (no system call follows:
  nobody is in the wait). Polling first, as on Linux, would spare it. Not done: P6.1's numbers stand.
- *Linux real time is tested by CI alone* (no Linux machine here): the `SCHED_FIFO` step at P = 2 and 3
  on 4 vCPUs. A workstation with a real-time limit has not run it.
- *A budget exclusion or a failed class still wakes the worker*: the wake is one broadcast on the block
  word, so a worker left out wakes, reads the facts and parks again. P6.1's design; P6.5 should start
  only the workers its ceiling can use.
- *Where the threads run matters more than the wait policy.* With three interactive workers a block took
  3.4 times as long across the two performance clusters as within one, and more than half of the pools
  ran across both (ADR-0003 3.7 found the same of four threads without a workgroup). ADR-0003 5.5's cap
  of one cluster bounds how many threads there are, not where they run: P6.3's workgroup is to keep them
  together, and P6.7 should record each number's placement.
- *`TimedSpin` in T21* (the cluster's scenes on the real-time pool) is P6.6's.
- Renders: none (P6.2 adds no sound).

### The field guide: the engine explained as a textbook, `docs/field-guide/` (2026-12-21) — on `docs/field-guide`

Your request of 2026-12-21: a LaTeX companion document "that goes through the design and theory in a
technical way [...] from the core physics engine, to the parallel work, to the implementation of the
different instruments and uses", in language that "sounds like a human written technical text book".

- **What it is.** `docs/field-guide/field-guide.pdf`, 419 pages: 14 chapters in four parts (the
  physical model, the piano, the parallel engine, uses and instruments), a glossary and a map of the
  repository. It describes `main` at 328b571 and says so. Each chapter tells what is built and what is
  only designed, gives the alternatives and why they were rejected, and ends with "Notes and
  sources", which lead from its statements to DESIGN.md, the ADRs, this log and the commits. Build:
  `latexmk -pdf field-guide.tex` in that folder (TeX Live 2026); the PDF is in the repository, LaTeX's
  working files are ignored.
- **How it was checked.** Nine writers drafted it from the sources. Nine others compared every
  chapter with its sources and reported 227 points (54 wrong, 67 misleading, 4 without a source, 102
  small); each held when it was looked at again, and all are corrected. Nine editors then rewrote the
  draft in the voice of a textbook, and eight readers compared the new text with the checked draft and
  the sources: 145 more corrections, 95 of them for statements the rewriting had bent. A script
  compared the labels, equations, numbers, tables, listings and figures of the versions, the records
  of the 36 references were looked up online, and all 50 figures were looked at on the page. No
  benchmark or test was run for it: its numbers are this log's, the ADRs' and
  `bench/baseline.json`'s, or worked out from them where its notes say so.
- **It is a snapshot.** P3.4 and P6.2, in progress today, will date parts of its chapters 6, 9, 10 and
  11. The proposal is to bring it up to date at the end of M3 rather than with every sub-step.
- **README.md**: links the guide, no longer names the removed `macos-universal` preset or a Windows
  job of CI, and lists `pools/` and `docs/`.
- **Mistakes it found in the repository's own texts.** About 60 small ones, in comments, this log,
  DESIGN.md and the ADRs; none changes a result. Two are corrected here in this log's M2 entry (a
  leftover piece of an old benchmark table; "no adhesion clamp"). The rest are listed with their
  evidence in `artifacts/m3/cleanup/repo-text-errors.md` (gitignored) for the cleanup PR. Those in ADR
  and DESIGN.md text need your approval; the ones that state something false are: ADR-0001 2.3 (the
  lumped board's realized values hold at 48 kHz only), 5.4 (unison strings on one hammer are no
  example of a singular B), section 7 (T4's bound means $H^{k+1}$; the default counts of scenes are 1000
  double and 100 float) and question 8 (the damped and undamped frequencies differ by up to 0.0026
  cent, not by less than $10^{-6}$ cent; still far below T1's 0.1); ADR-0002 3.3 (the range of $R_s$ is
  the eight anchor keys'), 5.5 (the FDN sees the drive after the high-pass), 5.7 (the FDN as built has
  32 lines) and 6.6-6.11 (an idle sub-stepped C7 costs 7-8% more than at the host rate, not the same);
  ADR-0003 section 12 (2.8-31 µs is per fork-join, not per wake; "at most 5%" for explicit SIMD holds
  for the float kernels); DESIGN.md L230 (the board's modes overlap from about 310 Hz with the
  stand-in's values, not 1.5 kHz) and L535 (300 board and case modes; the case bank is not coupled).

### CI: the ASan job on two runners (2026-12-21; your decision of that day, open question 30) — merged as 299d4e5 (PR #21)

CI's `sanitizers` job (Debug ASan on ubuntu-24.04: 4 vCPUs, 16 GB) ran every test on one runner and
had outgrown its limit. ctest keeps about seven tests running at once there, so its time is the
tests' whole work over that. It took 40 minutes on a fast runner (P3.1) and 79 on a slow one (P6.1's
PR, its tests a median 1.9 times as long). Main's run at a14b247 was cancelled at the 90-minute limit
with 555 of 613 tests done: its cache had been evicted (the repository's 10 GB of caches is full), so
its build took 12.6 minutes. P3.3's PR passed in 89 minutes only under the 120-minute limit it set.

- **The change** (`.github/workflows/ci.yml` only; no code or test changes). The job is a matrix of
  two shards, `sanitizers (1/2)` and `sanitizers (2/2)`. Each builds the ASan tree and runs every
  other test of the preset's list from the k-th (`ctest -I k,,2`), one test per vCPU
  (`-j $(nproc)`) instead of the preset's eight. Its test step first checks the shard's count against
  the whole list's and fails on a mismatch, so a change in `-I` or in the list cannot drop tests
  silently. Shard 1 alone saves the ccache cache and prints the pool facts. The limit is 90 minutes
  again.
- **Why one test per vCPU:** the longest test, T4's double fuzz with per-step balance (36-69 minutes
  beside seven others), then has a vCPU of its own. At eight, the simulation puts its shard 10-12
  minutes later on the slowest runner (3-6 if the 4 vCPUs are two cores' hyperthreads, which the logs
  cannot tell).
- **Expected** (simulated from the job's logs: each test's processor demand from its time and the
  number of tests beside it, a model that replays the one-runner runs to within a minute): 46 and 41
  minutes of ctest from P3.3's run, where one runner took 85; the longer shard 23-46 minutes in the
  five runs before P3.3, where one runner took 40-79. A shard's time is then about its longest tests',
  with its RUN_SERIAL tests run alone after them (4-6 minutes).
- **The check:** an independent review found no defect. The shards run every test once: `-I` counts
  positions in the filtered list, both runners discover it in the same order (Catch2's tests by name),
  and no test has a fixture, a dependency, a PROCESSORS count or another test's output to read. The
  cache's `save` input takes the expression at the pinned action, nothing depends on the job's name,
  and actionlint passes. A second agent's own model agreed with the estimate to within a minute.
  Their wording points are fixed in the job's comment.
- **To watch:** the split goes by position, so as tests are added the heaviest can drift into one
  shard: at worst about 68 minutes of ctest on the slowest runner seen, about 81 with a cold build,
  still under the limit. A split balanced by measured weights (`ctest --tests-from-file` from a short
  list) would cap that near 45 minutes, but it gains only 1-2 minutes today, so it waits until a
  shard's ctest passes about 60 minutes.
- **CI's first run** (PR #21, at 997efb6, 2026-12-21), against one runner's 89.5 minutes on PR #19
  (ctest 85.4, a warm cache):

  | shard | job | build | ctest | its longest test |
  | --- | --- | --- | --- | --- |
  | 1 | 65.5 min | 13.3 min (cache 62% hits) | 51.5 min | T4's double fuzz, 41.9 min (3.7 to 45.6) |
  | 2 | 55.6 min | | 42.4 min | 16.0 min |

  - Shard 2 came in as simulated (41). Shard 1 came in 5.5 minutes over (46): T4 took 41.9 minutes
    on its vCPU, where the model gave it 34.4 of demand, which fits the check's suspicion that the 4
    vCPUs are two cores' hyperthreads (or a slower runner). Both shards ended 24 minutes or more
    under the limit, shard 1 with a cache from before P3.3.
  - Shard 1 failed one check, not in a bit: T21's library pool case in float drew no straggler hold
    under ASan (`CHECK(cov.straggles > 0)`), a coverage check flaky under the sanitizers' cut. It is
    fixed in P3.3's test (its entry's "CI on PR #21"); the split did not cause it, since the case
    runs alone on its runner either way (RUN_SERIAL).

### P6.1: the block pool, the shared mechanics and the non-real-time pool, on synthetic jobs (ADR-0003 5.2-5.4, 5.7, 5.8; P6's plan) — merged as a14b247 (PR #20)

P6's second sub-step (the plan, `artifacts/m3/p6/P6-plan.md`, its P6.1; open question 30 decided it),
on `m3/p6-1` from 5a48ae3, built by four builders in turn. The API tier: validation written with the
code, a fuzz test (the lifecycle fuzz) and one check, whose findings are fixed in one batch; no
adversarial loop. The one check ran at c30f697 (2026-12-21); its findings and their fixes are below.
The commits:
- 37afb15: two comment lines in `executor.hpp`'s `run()` doc, "an executor publishes exactly the cap
  `run` is given" (G1): the one core change, comments only (`docs_check` OK, so no Leg B), with
  `M6b.patch`'s hunk header moved from line 376 to 378 (its content unchanged);
- f602899: `escape.hpp`, the escapes' marks moved out of `park_wait.hpp` byte for byte;
- b21e787, a671fb7, 3e4a14e: `topology.hpp`, `fork_guard.hpp` and `thread_class.hpp`, with
  `test_pool_platform.cpp`;
- 64fc16b: `pm_pool_facts` and the "Pool facts" step in CI's pool jobs and `ci_local.sh`;
- b23a489, 71f696c, 6377a56: fixes from builder 1's own review;
- 16f698d: `block_pool.hpp` (`BlockPool<Wait, Holds>`, `OfflinePool`), its header check and the first
  four cases; 053b7bb: comments;
- 9f4e5ab: a defect the tests found in the pool, fixed (below, for review);
- 1415781: `test_block_pool.cpp`'s 22 cases on both pools, with `block_pool_fixture.hpp`;
- a0086c0 and ef93b02: the mutants W1-W6 as checked patches; 65c168c: `pm_pool_bench`; e2d3bf0:
  CI's notes;
- c30f697: this entry, before the check;
- the check's findings, fixed in one batch (below): 7d00ba5 (the write-up, comments only), afea784
  (the rest rule's `rest_min`), 9f75574 (the facts' slots at the seq's wrap), 979e867 (ci.yml's rtsan
  note), and this entry's update.

Each commit's message has its details and numbers. Evidence is in the worktree's
`artifacts/m3/p6/p6-1/` (gitignored): each builder's `notes-builder<n>.md`, `logs/` (each locked run's
wait, run time and 1-minute load beside its output), `mutants.md` and `bench/`. Since 5a48ae3 the core
differs only by 37afb15's two comment lines; P6.1 adds no job arithmetic. In all +7,666 lines in 28
files before this entry (the plan: about 6,500); +7,902 in the same 28 files with the check's fixes.

**What** (`pools/`, header-only, `pm::pools`; the plan's interface names where it has them):
- *`block_pool.hpp`:* `BlockPool<Wait, Holds>`, an `rt::Executor` with the test pool's mechanics and
  none of its controls, and `OfflinePool = BlockPool<ParkWait<UnitCount>>`.
  - The block word `(seq << 2) | (rejoin << 1) | open` (seq 1 .. 2^30 - 2, never 0; the largest even,
    so that the facts' two slots alternate across the wrap) and a sleeper count.
    `begin_block` writes the block's facts into the slot of the block before last (id, base
    generation, participants, workers admitted, kind, `set_block_timing`'s stamps), stores the word,
    passes a hold point, fences, and calls `notify_all` (the escape, under `RealtimeOff`) only if the
    sleeper count is not 0. A block at P = 1, and every block of a dead pool, changes no word.
  - In a block a worker reads the facts with the two-slot check, joins if admitted, and takes every
    job published while its block is open whose cap includes it; it checks the word again after
    reading a job, so a worker never takes a later block's job.
  - The rest rule (question 4(i)): `rest_after` 100 ms; a park counts as blocking if it lasted 10 us,
    longer than the library's poll before its wait sleeps (100 us until the check: below); time inside
    a job function counts as not blocking.
  - `OfflinePool`: interactive workers only, a 2 ms spin between jobs, then an early park, from which
    `run()` wakes them once per block (the rejoin bit: a second named escape, never instantiated in a
    real-time pool). `UnitCount` counts each participant's units.
  - Also: `quiesce`'s announce-then-floor handshake; `start` and `stop`; the fork epoch (a dead pool
    runs jobs on the caller alone, never wakes, returns from `quiesce` at once and forgets its
    threads); `PoolObserver`; the `Holds` hold points; per-participant records tagged with the block's
    seq (`last_block()`); `BlockKind::step` and the point reserved for the second protocol class;
    128-byte granules; up to 64 participants.
- *`thread_class.hpp`*, the interactive half: user-interactive QoS at creation on macOS, an explicit
  `SCHED_OTHER` on Linux; `check_setup`, `create_thread`, the class read back on the worker, the stack
  touch, `ScopedInteractiveQos`. *`topology.hpp`*: the tiers by index, each key with its fallback;
  Linux's affinity count. *`fork_guard.hpp`*: `pthread_atfork` once; the child only increments an
  epoch. *`escape.hpp`*.
- *Tools:* `pm_pool_facts` (the platform facts P6 reads from CI's logs) and `pm_pool_bench` (the
  report-only numbers below), each with a smoke run in ctest.
- *Departures from the plan's interface*, for code review: `install_fork_guard()` returns a `Status`;
  `WorkerSetup` has no `period_s` yet (P6.2's); the pool's constructor takes a `PoolTiming` (spin cap,
  `rest_after`, `rest_min`), so tests can force or hold off rests; `BlockStats` has no start or join
  stamps and no `WaitClock` (P6.1 has no nonblocking clock: P6.2's counter adds them); P6.2's members
  are not built (`apply_caller_class`, `set_budget`, `ready_workers`, the `class_*` checks, the
  real-time pool), and a worker whose class does not read back is only reported; added beyond the
  sketch: `BlockInfo`, `WorkerPhase`, `WorkerCounts`, `ParticipantRecord`, the `block_word` helpers.

**The defect the tests found** (9f4e5ab, for review). A parking pool's `run()` made its once-per-block
rejoin wake whenever any worker was in an early park, and that count also held workers still asleep
in an early park from the block before (the next `begin_block` wakes them, but they may not have run
when that block's first `run()` looks). So the block's one rejoin wake could be spent on them, and
the workers that parked early later in the block slept through the rest of it: the same bits, the
participation lost. A full run under load showed it (the rejoin case's rounds 1-2 had no worker in
the second job). Each worker now tags its early park with its block's seq, and `run()` wakes only if
a tag is the open block's (at most one relaxed load per worker, until the block's rejoin is made).
The rejoin case now holds workers across the block boundary, so the old form fails it every time
(R1 below).

**Level 0** (the synthetic job against its serial twin after every job; builders 2 and 3's runs, dev):

| Check | Result |
| --- | --- |
| Identity, `BlockPool<SpinWait>` at P = 1 to the cores (8 here), `OfflinePool` at 1-8 and at the cores + 2 | the twin's bits, with blocks at random P (a fifth at P = 1), random caps per job, every seventh block from a nonblocking block function, early parks with second wakes, forced rests and the pool stopped; every worker ran units at P up to the cores (coverage asserted; above them it is not, and workers ran 53-58% of the units at P = 14 in builder 3's asan, rtsan and g++-16 runs and three dev runs at ef93b02). A longer run, 20,000 jobs per configuration (about 8,700 blocks): the bits at P = 1-8 (spin) and 1-14 (offline) |
| Dead pools | in the fork children: `quiesce` at once, 8 blocks at P on the caller alone with the twin's bits and no wake, `start` refused, `stop` forgets the threads; the parent's pool unaffected |
| G1 | every participant's `JobCall` carries the cap given, at every cap, on both pools (3 rounds), and a cap above its block's |
| `misuse_fuzz`, `nested_run_check`, `wrap_check`, R12 | on both pools: refusals as documented, the twin's bits |
| The lifecycle fuzz | 3 seeds x 2,000 steps per pool (600 under TSan): no crash, no hang, refusals as documented, the twin's bits; 150 starts, 474 jobs, 236 nested runs, 293 runs with misuse from inside a job. 1,000 start-stop cycles per pool, 0.17-0.22 ms each |

**The pool's other checks** (`test_block_pool.cpp`; builder 3's numbers, dev):
- *The fence pairing*, bounded by the hold points (TSan models no fence): D6b's order (the worker held
  before it counts itself, the caller between its store and its read: the worker joins), the worker's
  half (one wake, then the join), D6a's case (no wake while both workers are held before they count
  themselves, one when both are parked, none at P = 1 or on a stopped pool).
- *The rest rule, back to back*, 3 s per pool: each worker's longest processor time between two parks
  that blocked 99.9-106.7 ms (100-135 ms under TSan; the bound 250 ms), about 29 rests per worker; on
  Linux the voluntary switches too. With 2 ms of idle time between blocks no worker rests.
- *Per block id:* at most one park per worker and one wake on the spin pool, two of each on the parking
  pool, none in a region or a block of one, the observer's count equal to the pool's own.
- *The rejoin:* a worker parked early runs a later job of its block (the parking pool); the spin pool's
  sit the block out.
- *`quiesce()` with a straggler* (`ParkWait<StragglerHooks>`): a retired job is never entered.
- *The caller handed over* between threads (a ring of three, then a fresh thread per block); *forks*
  from a quiet pool, with a worker held inside `fn` and with a block open; *the statistics' sequence*;
  *the block's facts and kind*; *no allocation after `start`* on any thread (T5's hook).

**The mutants** (a0086c0, ef93b02; patches of `block_pool.hpp` in `scripts/mutants`, each built from
`test_block_pool.cpp` and run against the case tagged with its number; `scripts/mutants/run.sh`'s table,
2026-12-21, in `artifacts/m3/p6/p6-1/mutants.md`). Every mutant is caught in each build it runs in:

| Mutant | Form | Caught (build) |
| --- | --- | --- |
| W1 | `begin_block`'s wake without the sleeper check (D6a) | D6a's case: a wake in the block where nobody slept (dev, tsan) |
| W2 | the sleepers read before the word's store, the hold point between the two (D6b) | D6b's order: the worker parked on the old word and slept through the block (dev, tsan) |
| W3a | `quiesce()` raises no floor | the straggler case: the floor never reached the later job (dev) |
| W3b | `take()` reads no floor | the straggler case: the straggler entered the job `quiesce()` retired (dev) |
| W4 | no rest | the rest case: no park that blocked in 3 s (2,236 parks noted), 2,999 ms of processor time without one (dev) |
| W5 | a cap one smaller published than `run()` was given (G1) | the G1 case: the cap's last worker never arrived (dev) |
| W6a | a dead pool's `quiesce()` waits | the forks: the child killed at its 30 s limit (dev) |
| W6b | a dead pool's `stop()` runs a live one's (the word moved, a wake, the joins) | the forks: the child's code 22, `stop()` moved the word (dev) |

P3's M5-M22b in the same run are caught as at P3.2 (M5 by TSan, 518 reports), and the controls (the
real headers' checks) pass in both builds. Two throwaway mutants of the pool's own lines are caught
too, not kept as patches: 9f4e5ab reversed (R1: the rejoin case, no worker in the second job) and
`end_block` without its seq check (S1: the statistics' sequence, the late worker counted).

**Report-only numbers** (`pm_pool_bench`, the release build at e2d3bf0; 7 interleaved rounds under the
lock, the 1-minute load 6.96-7.58 at the rounds' starts; `artifacts/m3/p6/p6-1/bench/summary.md`).
Medians, with minima in parentheses, in microseconds, for W = 1, 3 and 7 workers:

| | `BlockPool<SpinWait>` | `OfflinePool` |
| --- | --- | --- |
| `start(W)` | 43.5, 64.0, 105.0 (25.3, 47.5, 79.1) | 47.8, 69.3, 99.3 (31.8, 52.0, 75.0) |
| `stop()`, every worker parked | 13.2, 22.1, 57.5 (7.1, 16.8, 44.7) | 14.8, 26.9, 58.9 (8.6, 14.8, 43.3) |
| `begin_block` waking every worker (all parked) | 0.71, 2.21, 7.38 (0.42, 0.92, 4.54) | 0.67, 1.33, 7.17 (0.50, 0.96, 4.42) |
| the last worker in the block's job, from `begin_block`'s start | 6.3, 11.0, 18.3 (2.0, 7.3, 13.0) | 6.2, 8.6, 18.5 (2.5, 4.7, 13.0) |
| `run()` until `fn` with the rejoin wake (every worker parked early; 0.04 without a wake) | | 0.83, 1.67, 8.02 (0.54, 1.13, 4.79) |
| the last worker in the rejoined job, from `run()`'s call | | 4.7, 9.5, 19.2 (2.8, 7.3, 14.1) |
| back to back: `begin_block` with its `notify_all`, made in 98.7-99.6% of blocks | 0.04, 0.08, 0.29 | 0.04, 0.08, 0.29 |
| back to back: rests per second per worker, none retried | 9.50, 9.50, 9.50 (9.50, 9.50, 9.50) | 9.50, 9.50, 9.50 (9.50, 9.50, 9.43) |

The wake's cost on the caller grows with the waiters it wakes; the workers then take 6-19 us to enter
the job. Back to back, 19 rests per worker in each 2 s (one per `rest_after` and its 500 us block), every
one blocking, 0.475% of the workers' blocks. Nothing was left untimed: every worker parked in time and
entered every job.

**Facts measured here** (`pm_pool_facts` and builder 1's checks; M2 Pro, macOS 27.0.1): 2 tiers, 8
performance cores in clusters of 4, 12 CPUs, from sysctl; the commpage's user-timebase mode 3 (Apple's
counter `S3_4_C15_C10_6`); `cntvct_el0` and `cntfrq_el0` readable (24 MHz), and `mach_absolute_time`
minus `cntvct_el0` equals the commpage's offset; a time-constrained thread reads QoS 0 and is refused a
QoS (EPERM), as one given a raw priority is (read-platform 1.7's open question); a worker's first touch
of 256 KB of stack faults 16 pages, a later use 0; `;` starts a comment in Apple's arm64 assembler.

**The check's findings** (one independent check at c30f697, the API tier's, 2026-12-21: dev and repeats
in random order, TSan at P = 1-8 and RealtimeSanitizer on the pools, the W rows of the mutant table,
negative controls of `-Werror=function-effects`, lifecycle sequences beyond the fuzz, and two scratch
programs on the rest rule; `artifacts/m3/p6/p6-1/check/`, `notes-check.md`). Fixed in one batch, each
code finding with a test that fails first (`fix/`, `logs/fix-*`):
- *Code.*
  - (1) The rest rule lost every other block in back-to-back blocks shorter than `rest_min`, then
    100 us. A rest parks on the open block's word, which `end_block` closes without a wake, so it
    sleeps until the next `begin_block` wakes it; such a sleep, shorter than 100 us, counted as not
    blocking, the rest was retried at the next block's end, and the rule's clock never advanced. In
    20 us blocks 43-45% of the workers' blocks were sat out, and each retried rest was a real wake:
    the process's context switches came to 43.5-45.2% of the workers' blocks, and `begin_block`'s
    median to 2.0-2.1 us. `rest_min` is now 10 us, past the library's poll (libc++ polls 4 us before
    `__ulock_wait`): rested 0.017-0.018%, no retry, context switches 0.15-0.29%, the workers in
    99.95-99.98% of their blocks, `begin_block`'s median 0.28 us (afea784; the new case "the rest rule,
    back to back in blocks shorter than 100 us", which also fails under W4: no rest). Over block
    lengths of 3-500 us (afea784's message): from 8 us up nearly every rest blocks; in 3 us blocks a
    rest cannot block (the library's poll outlasts the block) and the retries sit out 3-4% of the
    workers' blocks, 45% before; at 150 and 500 us nothing changed. A `rest_min` of 0 is no fix: every
    park that waited would count, and back-to-back workers would never rest.
  - (2) The facts' two slots at the seq's wrap. `kMaxSeq` was 2^30 - 1, odd, so blocks 2^30 - 1 and 1
    shared a slot, and a worker still reading the older block's facts as block 1 began could keep a
    mix of the two (its re-check compares seqs, and saw the older block's closed word). Latent in
    P6.1 (that block has ended, so nothing runs on the torn facts), but P6.3's driver will read the
    interval's stamps there; once every 2^30 blocks, 8-16 days at 48 kHz in 32-64-sample blocks.
    `kMaxSeq` is now 2^30 - 2, `block_word::slot()` names the slot for both writer and reader, a
    static_assert pins the alternation (it rejects 2^30 - 1), and a case checks the encoding around the
    wrap (9f75574).
- *Write-up* (7d00ba5, 979e867): `block_pool_fixture.hpp`'s header block and three group banners,
  reflowed by clang-format, restored; `begin_block` "wakes" whenever a worker has counted itself as a
  sleeper, so `BlockStats::wakes` counts `notify_all` calls (a system call only with a worker in its
  wait); ENFORCED's rest bound is 2 x `rest_after` + 50 ms of processor time, a margin; a pool is dead
  in a forked child only once `install_fork_guard()` has run (never in the plugin); ci.yml's rtsan note:
  every call of `begin_block`, `run` and `end_block` is a real-time context there, so a blocking call
  outside the two escapes is reported; `pools/header_check.cpp` has its header block.
- *Held, nothing to fix:* 9f4e5ab (each worker's tag, and only the open block's counts; at most a stale
  relaxed read in one `run()`, which the job code absorbs and the next `run()` retries); the
  interface's departures; the mechanics against the plan and ADR-0003 5.2-5.4, 5.7, 5.8 and P6's note;
  the escapes (negative controls: a yield or `notify_all` planted in `begin_block`, `end_block` or `run`
  fails to compile, as does the rejoin enabled in a spin pool or `quiesce()`/`stop()` from a job).

**Tests** at ef93b02:
- ctest (dev) 594/594 in 94 s (560 at 5a48ae3): `test_pool_platform` 10 cases, `test_block_pool` 22,
  `pool_facts_smoke`, `pool_bench_smoke`. Every new case has a `TIMEOUT`; the threaded ones are in the
  tsan label and `RUN_SERIAL`, and each that spins runs under the watchdog. pytest 628 passed, 2
  skipped (612 before: `test_mutants.py`'s 16 new cases, two per W patch).
- `scripts/ci_local.sh`, one job at a time, each under the shared lock, at e2d3bf0 (ef93b02 changes only
  the table's script), all PASS:
  - apple (dev, -Werror) 594/594 in 90 s;
  - release (-Werror, a full build with no warning) 594/594 in 94 s;
  - asan (Debug ASan+UBSan, LLVM 23) 591/591 in 1,358 s, 0 reports; the block pool's 22 cases 23 s;
  - tsan (LLVM 23, -Werror, P = 1-8) 71/71 in 591 s, 0 reports; the block pool's cases and the two
    tools' smoke runs 28 s;
  - rtsan (LLVM 23, -Werror) 593/593 in 195 s, the canary reported;
  - gcc (g++-16, -Werror) 594/594 in 96 s, no compiler warning (the linker's 54, one per executable,
    that Homebrew's libstdc++ is built for macOS 27, as at P6.0);
  - lint: clang-format (the pinned wheel) and ruff clean; clang-tidy (LLVM 23) on the core's sources,
    228 findings, as many as at P6.0, none in `executor.hpp` or `pools/`.
  The one case that runs only in Debug builds skips outside them by design (every job but asan), and
  tsan also skips the `ParkWait` case above the cores, by design too.

**Tests** after the check's fixes, at 979e867 (this entry's update changes docs only), each heavy run
under the lock:
- ctest (dev) 596/596 in 94 s, no warning (two new cases in `test_block_pool`, 24 now); pytest 628
  passed, 2 skipped. clang-format clean over the tree.
- The block pool's cases elsewhere, at 9f75574: TSan (LLVM 23, -Werror, P = 1-8) `test_block_pool` 24
  cases (155,532 assertions: the spin pool's identity at P = 1-8, `OfflinePool`'s at 2 and 4),
  `test_pool_platform`, `test_park_wait` and the two tools' smoke runs, 0 reports; RealtimeSanitizer
  (LLVM 23, -Werror) `test_block_pool` (229,582 assertions) and `test_pool_platform`, no report; the
  rest cases and the slot case under ASan+UBSan (Debug, LLVM 23) three times and under g++-16 with
  libstdc++, all passing. The short blocks' case in every build: at most 0.018% of the workers' blocks
  sat out to rest, no retry, context switches at most 0.52%.
- The W rows of the mutant table (`fix/run_w.sh`, the check's W-only copy of `scripts/mutants/run.sh`;
  `fix/mutants-w-table.md`), the patches regenerated with every edit of `block_pool.hpp` (their lines
  unchanged): every mutant caught as before, the controls passing in dev (61,859 assertions) and tsan
  (56,284).
- Not re-run: release, float and the whole asan, tsan, rtsan and gcc jobs (the fixes change one
  constant, one helper and comments in `block_pool.hpp`, and add two cases).

**CI's first run** (PR #20, at f1339b8 with `main` merged in, 2026-12-21). Every Linux branch and
macOS 15's AppleClang 17 compiled; three of the pool's cases failed on CI's runners, none by a bit:
- *The rest rule on Linux* (build-test linux-clang and linux-gcc, tsan, rtsan and float: "the rest
  rule, back to back"). The pool's own measure held: in the linux-clang job each worker's longest
  processor time between parks that blocked was 100.3-100.5 ms. The kernel's did not: there worker 2 of
  the spin pool ran 385 ms of processor time without a voluntary context switch (21 switches in 3 s),
  against the bound's 250 ms.
  - The cause: libstdc++'s wait polls with pauses and then sched_yield calls before it sleeps. A yield
    can let other threads run for 10 us while this one never sleeps, so the park counts as blocking
    and restarts the rule's clock without a sleep. The pool's notes had libstdc++'s poll at "a few
    microseconds", which CI's 4-vCPU runners (Azure VMs) disprove.
  - In 20 us blocks (the float job's "back to back in blocks shorter than 100 us"), two of the spin
    pool's three workers never rested at all: their parks between blocks counted as blocking.
  - Fixed as a statement, not in the pool: `block_pool.hpp`'s overview ("On Linux") and kRestMinS now
    say the rule holds on Linux by the pool's measure, not always by the kernel's. On Linux the two
    cases count the voluntary switches (some), report their longest gap instead of holding it to the
    bound, and report a worker with no rest instead of failing it. No fail-safe waits on Linux; a
    real-time pool there must know when its workers sleep, which is P6.2's (open questions).
- *"The parking pool's second wake" on the 3-vCPU macOS runner* (build-test macos-arm64): the offline
  pool at P = 4 on 3 vCPUs. After job 2 the test arms the hold points, and the workers must reach them
  in the next early park. But the offline pool's 2 ms spin cap ran out before the caller armed them, so
  a worker parked before its hold: 2 parks noted where 1 was expected, then 2 wakes where 1 was. The
  holds sit in the park's loop, which the rejoin's wake also passes, so they cannot be armed before job
  2. The case now gives that pool a 100 ms spin cap (x kSlow): the window to arm them in.
- The W patches are regenerated (`make_w_patches.py`) for `block_pool.hpp`'s moved lines.
- The Linux-only branches of the two rest cases were compile-checked here, as a copy with their
  conditions forced on, under the test's own compile command (`-fsyntax-only`). Their results wait for
  the next CI run.

**Main's CI at 224bb9d** (P3.3's merge, 2026-12-21). The macOS job failed one check of the short
blocks' rest case: on the 3-vCPU runner at P = 3, `OfflinePool`'s worker 2 took no rest in 2 s of
20 us blocks (62,067 joins, no rest, no retry), where the case required one per worker. Its other
checks held, and the spin pool's workers rested.
- The cause: the pool's threads filled the cores there, and its workers were absent from 24% of the
  blocks. A worker that loses its core often enough parks for rest_min, which counts as blocking, so
  the rule never had to make worker 2 rest: the case on Linux, for another reason.
- The fix (`test_block_pool.cpp`, `check_rest_short`): a worker with no rest is reported, not failed,
  wherever P fills the cores (`p >= cores()`), as on Linux; elsewhere it still fails. The mutant W4
  (no rest) is the back-to-back case's, unchanged.
- Checks: the case with `cores()` capped at 3 (a temporary edit) takes the new path and passes, its
  workers resting 17-18 times each here; dev build, 0 warnings; ctest 693 tests (692 passed, 1
  skipped), 142 s; pytest 659 passed, 2 skipped. P6.2's exact rule (whether a worker slept) bears on
  this case too: a park that only lost its core is no sleep, so there the rule would make the worker
  rest.

**Open questions and what to watch:**
- *Linux: when does a worker sleep?* (CI's first run, above). With libstdc++'s wait, a park of
  `rest_min` may only have yielded, so the rest rule bounds the processor time between such parks, not
  between sleeps. P6.2's Linux path should decide how a real-time worker knows it slept:
  - a park on the futex itself, whose return says whether it slept (ThreadSanitizer would need
    annotations);
  - or the kernel's switch count, a system call the per-block rule forbids on the audio path.
  - *Decided 2026-12-21:* P6.2 makes the rule exact on Linux, not P6.1 (open question 30's "Your
    answers after P6.1's CI"); until then the Linux tests report what P6.2 will check. *Done in P6.2:*
    the first way, a park on the futex itself, after a 4 us poll; it needed no annotations.
- *9f4e5ab* (above): the check found it correct; review still welcome.
- *Back-to-back blocks of a few microseconds* (the check's first finding, above): a rest cannot block
  where the library's poll (4 us in libc++) outlasts what is left of the block, so there the workers
  sleep only by chance, and the retries sit out 3-4% of their blocks (3 us measured). Harmless to the
  offline pool, but a real-time worker on macOS would then risk the fail-safe's demotion after about a
  second: P6.2's real-time pool should decide what a worker does there (threads on demand would keep
  such light blocks at P = 1). *P6.2 measured it* (its entry, "Blocks of a few
  microseconds"): they stay at 97, by a thin margin at 1 us.
- *`rest_min` rests on the library's poll:* 10 us is above libc++'s 4 us. libstdc++'s pauses and
  yields can outlast it on Linux (CI's first run, above), so there a rest that never slept can count as
  blocking. Nothing measures the poll: the facts tool could, but that is not built. With g++-16's
  libstdc++ on this Mac the short blocks' case passes. *Since P6.2* the pool polls for 4 us itself on
  Linux, and a rest counts only if the futex put the worker to sleep; on macOS `rest_min` still rests
  on libc++'s poll.
- *The plan's P6.1 text* gives 100 us for a park that counts as blocking; the code now has 10 us (the
  check's first finding). ADR-0003 5.2's P6 note, item (i), names no such value and stays as it is;
  the plan file (`artifacts/m3/p6/P6-plan.md`, gitignored) was not edited from this branch.
- *The interface's departures* (above, "What"), for code review, the names too.
- *Never compiled here:* every Linux branch (`sched_getaffinity`, `SCHED_OTHER` set explicitly,
  `getrusage(RUSAGE_THREAD)` and the rest case's voluntary-switch checks, the short blocks' case's
  `getrusage(RUSAGE_SELF)` (`process_switches`), `pthread_getattr_np`, cpuid and rdtsc, the `/proc`
  reads, a fork with worker threads), and macos-15's default AppleClang 17: CI's first run was their
  first compile, and all compiled (above). On Linux W6b's join should hang (the child killed), not
  return.
- *W4 on macOS* is caught by the processor time between parks that blocked and by the spin pool's rest
  count; the plan's voluntary-switch check runs on Linux only, and its macOS priority test is P6.2's.
  *W6b on macOS* cannot hang (joining a parent's thread in the child returns at once): the child's check
  that `stop()` left the block word alone catches it.
- *A wake is a `notify_all` call, not always a system call.* In back-to-back blocks `begin_block` finds
  the sleeper count above 0 in 98.7-99.6% of blocks (a worker that has just left a block has counted
  itself, and then finds the next one open without waiting), so it calls `notify_all`. With no thread in
  the wait the library makes no system call: 0.04-0.29 us against 0.7-7.4 us for a real wake. The pool's
  `wakes` and the observer's note_wake count the calls; P6.2's records and stall detector should know it.
- *The 3-vCPU macOS runner*: CI's first run failed one case there, "the parking pool's second wake"
  (above), P3.3's PR one more, the fork case, whose count of blocks after a fork is now a time bound
  (P3.3's "CI at 5279a3f"), and main's run at 224bb9d the short blocks' rest case (above). The spin
  cases run at P <= 3 there, G1 runs `OfflinePool` at 8 (a 10 s deadline per cap), and every bound is
  a margin (`kSlow` x5 under sanitizers and in debug).
- *The rest rule meets tests that hold workers:* a worker held in `fn` for 100 ms rests at its next
  block, so the hold and fork cases raise `rest_after`.
- *`M6b.patch`* moved with 37afb15's comment: if P3.3 or P3.5 edits `executor.hpp` above its line, it
  needs the same refresh at the rebase (`test_mutants.py` fails until then). The W patches move with
  any edit to `block_pool.hpp` above their lines (`artifacts/m3/p6/p6-1/make_w_patches.py` regenerates
  them).
- *Not added:* the lifecycle fuzz at full length in the nightly fuzz-full job (the plan's CI table has
  it for P6 as a whole; `PM_P6_FUZZ_SEEDS` and `PM_P6_FUZZ_STEPS` set its length); R1 and S1 as patches
  (the plan's W numbers from W7 on are P6.2's and later).
- *The facts step's first CI logs* (PR #20's first run) answer the plan's "Facts P6.1's first CI run
  reads", for P6.2 to read before it fixes the counter and the Linux FIFO path. Among them:
  - Linux: libstdc++ (with clang 18 too), 4 vCPUs on Azure VMs, `sched_rt_runtime_us` 950,000 of
    1,000,000, SCHED_FIFO refused without privileges, the TSC invariant at 2.6 GHz, and clock_gettime
    at 24 ns;
  - macOS: a 3-vCPU M1 VM, libc++, AppleClang 17 with `-Wfunction-effects`, and the interactive class
    reading back QoS 0x21.
- The test pool keeps its own copy of the mechanics until after P3.6 (the plan).
- Renders: none (P6.1 adds no sound).

### P6.0: the macOS deployment target, macOS 11 (ADR-0003 5.6; P6's plan) — merged as 5a48ae3 (PR #16)

P6's first sub-step, its own PR as the plan asks (`artifacts/m3/p6/P6-plan.md`, P6.0). macOS 11 is
the minimum (ADR-0003 5.6; your answer to its question 6(b), 2026-12-07): the pools' parking
(libc++'s atomic wait) and P6.3's workgroups need it. No file set a target, so every compiler here
built for its SDK's macOS 27 (`minos 27.0` from Apple clang 21, Homebrew clang 23 and GCC 16
alike), and a call to an API newer than macOS 11 went unnoticed. 6e50893:
- `CMakeLists.txt`: `CMAKE_OSX_DEPLOYMENT_TARGET` 11.0, set before `project()` as a cache entry, so
  that the core, the tests, the benchmarks, pmcore and the plugins build alike. A `-D` value is
  kept; an empty one, which CMake left in every tree configured before, is replaced, so an existing
  build tree takes 11.0 at its next configure (and rebuilds everything once).
- `pyproject.toml`: the same value as a scikit-build-core define, so that pmcore's wheel is tagged
  `macosx_11_0_arm64` (scikit-build-core reads the target from its defines or the environment,
  never from `CMakeLists.txt`; the wheel was tagged `macosx_27_0_arm64`).
- No preset, CI job or script set a target, so none changed. Linux and the Cortex-M7 build ignore
  the variable. JUCE 9.0.6 supports macOS 10.11 and later.

The commit message has the details and numbers; the logs, JSON and tables are in the worktree's
`artifacts/m3/p6/p6-0/` (gitignored).

| Check | Result |
| --- | --- |
| `scripts/ci_local.sh`'s default jobs, and embedded, plugins and plugins-rtsan, with `PM_CMAKE_ARGS=-DPM_WERROR=ON` | No availability error, and 0 compiler warnings on macOS. ctest: apple (dev) 560/560, release 560/560, float 558/558, rtsan 559/559, gcc 560/560 (in each, one test skips by design outside Debug), asan 557/557, tsan 41/41 (two skip by design). lint: clang-format and ruff clean; clang-tidy 23's 228 style findings are the base's, line for line. python: pytest 612 passed, 2 skipped (no test is marked slow: the whole suite), the reference renders; python-float: sample type float, 612 passed, 2 skipped. plugins: 19/19 plugin-layer tests, pluginval at strictness 8 on the VST3 passed; plugins-rtsan (Homebrew clang 23 for C and C++): 19/19. embedded in CI's form, without -Werror (with it, the base and this tree stop on the same 9 errors): its 33 GCC warnings, the three ELFs' text, data and bss and the `nm` checks are the base's |
| The binaries | `minos 11.0` (sdk 27.0): the tests, `pm_bench`, pmcore (both precisions), the VST3, the AU and the Standalone. The core's 14 release objects equal the base's byte for byte but one byte each, LC_BUILD_VERSION's minos (27 to 11). Outside the core, libc++'s headers instantiate the iostream classes and `bad_function_call`'s vtable in the binary (the system's libc++ has them from macOS 12.3 and 15.4: `pm_bench` +7.1 KB), and the linker writes classic dyld info where it wrote chained fixups |
| Leg B (`scripts/level0/run.sh eaa8e8e`; the base's trees `minos 27.0`, the work tree's 11.0) | tests: 558 in common in double and in float, 0 digests differ, the base against itself 0; 2,045,620,445 (double) and 2,036,707,815 (float) kernel passes in each tree. One status differs, in float: `mutant_M6a_straggler`, the planted protocol defect that must fail, ended in its watchdog (status 3) in the base and in its failed REQUIRE (Catch2's 42) in the work tree; it ends either way in both trees (160 runs: 42 in 6 of 80 base runs, 8 of 80 work runs). Scenes (quick): 108 runs per tree, 14,675,589,760 values, 0 differ both ways. Renders: 17, 0 differ |
| A/B (read-tests.md 5.1, report-only): `BM_EngineStub` /0, /10, /88 and `BM_DamperTypical` /0, /2, 10 interleaved rounds of 3 x 0.5 s, release, double | head/base, min 0.991-1.006 (geomean 0.996), median 0.997-1.005 (geomean 1.003); the 1-minute load 4.72-7.34 over the 20 runs (median 5.40), each round's in the commit message. The whole suite once per binary: 215 compared with `bench/baseline.json`, none above +15%; its five largest single-run differences, in 6 interleaved rounds: min 0.987-1.015, median 0.983-1.003 |

Left as they are, for review:
- The local gcc job (Homebrew GCC 16) links Homebrew's `libstdc++.6.dylib`, built for macOS 27, so
  `ld` warns once per executable (50) that it builds for 11.0 against a newer library. The
  binaries run here, and the job stands in for Linux's GCC, which ignores the target.
- No CI step checks the macOS binaries' `minos`; one would catch a later preset or flag that
  overrides the target. Not added: P6.0 changes only the build files.

### P3.1: the check's harness: Leg B's tools, T21's scene library, the records and the lockstep driver (ADR-0003 7.3, 7.4; P3's plan) — merged into `main` as aaa1f50 (PR #9)

Branch `m3/p3` from `milestone/m3` at 2de9fec, built by three builders in turn (the plan,
`artifacts/m3/p3/P3-plan.md`, its P3.1; question 29 decided it):
- Leg B's tools and the core seams: a5f88f8, 3143cd5, 5fbeaf9, 5fb2c87, 0a68b55, 6d5ee8b;
- the scene library: 356d877, 2856523, c560a01, 1c74f7d, 53c2fed;
- the records and the driver: 79b8cfd, be02319, 49be53c;
- the independent check's finding, fixed: c5b41b1 (every bank's modes in every sample's records;
  "The check's finding", below).

Each commit's message has its details and numbers. Evidence is in `artifacts/m3/p3/p3-1/`
(gitignored): `notes-builder1.md`, `notes-builder2.md`, `b2/` (the facts, probes, Leg B, the
benchmark A/B), `b3/` (the driver's runs), `level0/` and `logs/`; the check's in `check/`, the fix's
in `fix1/`. P3.1 changes nothing in the audio path: its one change to `core/` is a friend
declaration in five classes.

**What:**
- *The core seams* (a5f88f8): `friend struct ClusterTestAccess;` in `Cluster` (declared before it,
  as `SubstepTestAccess` is), `TwoAxisBridge`, `KeyChord`, `BridgeKey` and `StringKey`. The struct
  is defined once, in `tests/cpp/t21/records.hpp`.
- *Leg B's tools* (`scripts/level0`):
  - `kernel_digest.hpp`'s four sums are `std::atomic<uint64_t>` with relaxed `fetch_add`, and the
    patch was regenerated with `make_patch.py`. In a scratch program of 8 threads × 1,000 folds,
    the old header lost 3,883 of 8,000 passes and drew 4 TSan races; the new one gives the serial
    digest. `test_kernel_digest` (tsan label) keeps the check.
  - A defect, found on the way and fixed (5fbeaf9). The hook's `word()` was FNV-1a alone, which
    leaves a difference in a value's sign bit in bit 63, so two such differences in one kernel
    pass cancelled. It now folds the high half down (`h ^= h >> 32`). A test fails 5 of its checks
    on the old `word()`.
    - So P5a's and P5b's kernel digests could miss an even number of sign-only differences in one
      pass. `test_simd` checks the kernels' signs bit for bit, so P5b's signed-zero findings stand.
    - Kernel digests saved before 5fbeaf9 do not compare with later ones. `run.sh` builds both
      trees with the working tree's header, so its comparisons are unaffected.
  - `scene_digest.cpp`, the public-API scene digest in the form of P5b's harness, compiled
    unchanged against both trees.
    - It steps every scene serially, in double and float, IEEE and FTZ, with `step<true>` on odd
      samples. After every sample it hashes every accessor value as raw bits into three digests
      (nan1, raw and zero), and the audits only after an audited sample.
    - `--trace` gives per-sample hashes or values; `--self-test` is ctest's
      `scene_digest_self_test`.
    - `run.sh` builds it against each tree; `digests.py` gains `scenes` and `localize`;
      `LEVEL0_TESTS`, `LEVEL0_SCENES` and `LEVEL0_SCENE_LENGTH` select the parts.
- *T21's scene library* (`tests/cpp/t21/`: `scene.hpp`, `scenes.hpp`, `builders.hpp`, `proxy.hpp`,
  `census.hpp`). There are 27 scenes, each a template on T, using only 2de9fec's public API:
  - `wired_key`;
  - `top_chord_ff_{2,5,10}`;
  - `damped_key_{43,60,84,89}_k{2,4}`;
  - `typical`, `typical_rows`, `typical_pedal`, `typical_efforts`, `typical_nonfinite`;
  - `wired`, `wired_rows`;
  - `proxy_8`, `proxy_8_detuned`, `proxy_8_efforts`, `proxy_88_chord`, `proxy_88_top` (the review's
    `piano_proxy.inc`, ported);
  - `shared_keys` (four damped sub-stepped keys on one host: A5's shape);
  - `retune` (a commit hook that books parametric work);
  - `subnormal`.

  Each scene has a quick, a TSan and a full length, each with its own schedule drawn from
  mt19937_64's raw output. Every TSan cut holds every event kind of its scene and every phenomenon
  of its quick run, and restrikes only caught hammers. The typical and wired builders moved out of
  `bench/` (356d877). `census.hpp` counts a schedule's events and a run's phenomena.
- *The records* (`t21/records.hpp`):
  - What they hold per sample: every cluster's step vectors through `ClusterTestAccess` (R0H,
    rhs_h, delta0, Delta, ge and Z_H per host row; phi, f_start, f_end and e_S per solver port;
    lambda, frel and x per junction; F, d, F_prev and F_prev2 with every `ContactState` field per
    contact). Also its effort rows and external rows, string slots, host blocks, pending lists,
    clock, tick, counters and last host update, and A6's per-group records.
  - Every bank's modes (q and v, in T's own bits), a string's, a hammer's and any board's, with its
    port flows, efforts, displacements and elements; every string's boundary, interior and dashpot
    records; A6's groups' snapshots (q0, v0).
  - The assemblies' states behind their outputs (catch flags, the balance's carried gross work, the
    mics' radiation carry, a `StringKey`'s dashpot targets), the FDN tails' outputs and energy, the
    dampers' tables, and the scene's outputs.
  - On audited samples, every audit, and T3's energies before the sample (after its events) and
    after it.
  - At the end, every state again, hashed per quantity. The last sample's records hold the same
    states, so the hashes add what a stepper changes after its last sample (in its `end_block`).
  - How they are kept: a `RecordPlan` lists each object once, named by the first path that reaches
    it. One walker serves three sinks: `LayoutSink` names the quantities and allocates once;
    `FillSink` and `HashSink` allocate nothing and check every quantity's kind and count against
    the layout. What the accessors compute on access (energies, port displacements, the volume
    velocity) comes after every state, so a sample's first difference is a state where one
    differs.
  - How they compare: on bit patterns. Equal bits pass, two NaNs of other bits are listed apart,
    anything else fails, and the first difference keeps its sample, part, quantity, index and both
    words.
- *The driver* (`t21/driver.hpp`):
  - `Stepper` is the one interface references and candidates implement. `step_block(n)` is one job
    of 1-32 samples that never crosses a host-update tick of any top-level cluster (by the
    cluster's own `sample_time()`), with the seed's events and an observer around every sample.
    `ReferenceStepper` is the serial step; P3.3-P3.5's candidates and P1.2's `ReferenceCluster`
    join through the same interface.
  - `run_lockstep` advances job by job. The reference steps first, into a `LockstepBuffer` of 32
    record slots allocated once; the candidate follows, and its observer compares each sample as it
    goes.
  - Segmentation: blocks of 1, 7, 32, 128 or 1024 samples, or drawn; jobs of the longest length
    allowed, or drawn. Events other than the external efforts fall between jobs. Audits are drawn
    per job (or plain, audited, alternate).
  - The events of the threaded part are counted and asserted kind by kind. The final states are
    compared again by hash.
  - A failure names scene, length, precision, FTZ or IEEE, P, policy, seed, segmentation and
    audits, then the sample, quantity, index and both values in hex.
  - Sizes come from `PM_T21_SIZE`, `PM_T21_MAX_P`, `PM_T21_SEEDS` and `PM_T21_SCENE`. A value that
    does not parse is an error the test reports.

**Level 0** (nothing in the audio path changes, so this shows the harness, not a change):

| Check | Result |
| --- | --- |
| Leg B, `run.sh 2de9fec` at 0a68b55 (Apple clang 21 -O2, 18 min) | tests: 478 in common, 0 differ in double and in float, 0 in NaN bits or zero signs alone, the base against itself 0; 766,231,900 kernel passes in the base. Scenes (quick, the 12 scenes then): 48 runs per tree, 808,323,896 values, 0 differ both ways. Renders: 17, 0 differ |
| Leg B, scenes only, all 27 scenes, against 2de9fec (builder 2) | the TSan cut and quick: 108 runs per tree, 14.7 G values hashed at quick, 0 differ base against itself and base against the branch |
| Leg B's own mutant (2de9fec's `Cluster::energy()` summing strings before banks) | all 48 scene runs differ; `localize` names sample 2, `string_key0.fast.energy[0]`, …5129 against …5128 |
| Leg A, the reference driven twice (`test_t21_reference`, default ctest) | 216 runs (27 scenes, double and float, 2 seeds of which the second under flush-to-zero, the quick length and the TSan cut): 488,576 samples and 15.9 G recorded words compared (7.6 G before every mode was recorded every sample), 0 differ, not even in NaN bits; final states 0 differ |
| Leg A at full length (`PM_T21_SIZE=full PM_T21_SEEDS=2`, by hand) | 216 runs (full and TSan cut), 0 differ per sample and at the end; 2.69 M samples in the full runs, 82.9 G words; 170 s at 4 ctest jobs (158 s before every mode was recorded), the longest run `proxy_88_chord` in double, 29 s |
| Leg A, injected changes (wired_key's and damped_key_60_k2's cuts, double and float) | one ulp in `f_end[0]` after sample 100's step: caught at 100 as `bridge_key0.cluster.f_end[0]`, that sample only. A contact force's zero sign at 380: caught at 380, that sample only. One ulp in the hammer's velocity before sample 24's step: caught at 24 (in double first in `phi[0]`; in float already in T3's energy before the step), then 488 samples, and 115 (double) and 119 (float) final states. A caught hammer's velocity set to -0 at 380: caught at 380, that sample only (the next step adds +0). A damper lifted with -0 against +0 at 300: caught at 300. NaNs of payload bits 29 and 30 in the hammer's velocity at 200 and in `f_end[0]` at 250: listed apart (312 samples and 3 final states, then 1 sample), and the runs pass. A group's snapshot one ulp up at 300, and after the last step (671): caught there (and the latter in the final hashes too). A mode changed in a candidate's last `end_block`: every sample agrees, the final hashes fail the run |
| Leg A, a mode changed in place (the check's finding, fixed in c5b41b1; double and float) | One ulp in q, written in place after sample 100's step (no `set_state`, so nothing else recorded differs at 100), plain audits. Before the fix, in double: wired_key's string 0 mode 9, typical's mode 6 and damped_key_60_k2's mode 10 passed; wired_key's 20 and 43 were first reported at 110 (`f_end[1]`) and 248 (`phi[1]`); typical's board mode 5 at 101. Now each is caught at 100 and named, as `bridge_key0.cluster.string0.bank.q[9]` say. The check's scan, every mode of string 0 of wired_key (44), typical (96) and damped_key_60_k2 (44) and of typical's board (300), plain and drawn audits: 1,936 runs, each caught at 100 and named as the mode (before, in double and plain: 16, 38 and 15 never reported, 11, 7 and 6 later). Under flush-to-zero: a zero mode state's sign flipped (subnormal, all 6 zeros at 100), and a float mode set to a subnormal of bits 3 against 5, which a step reads as 0, both caught at 100, the latter only because a mode is read in T's own bits (read through the double accessor, it passes: FPCR.FZ flushes the conversion) |

**The check's finding** (the independent check of 2e5ba6a, 2026-12-19; fixed in c5b41b1). Leg A
recorded a bank's modes every sample only for the hammers and the boards behind outputs (a bridge's
or a `StringKey`'s: not typical's, `retune`'s or `subnormal`'s board, plain banks of their scenes).
Every other bank's modes were in the final hashes alone, and a run with full records started only
when a final hash differed. So a change mid-run confined to a string's modes, or to such a board's,
could pass Leg A, or be first reported samples later in another quantity (the table above). The
plan compared the final per-mode states through hashes to keep the records small; but the lockstep
buffer holds 32 samples, and every mode every sample costs x1.07 the time (x0.94-1.25 per run, the records
1.0-2.7 times the words). Copying a mode's word costs about 0.35 ns; hashing a word as `HashSink`
does (mix64), the check's other option, about 5.8 ns. So:
- every sample's records hold every bank's modes, read in T's own bits (through the double
  accessor, flush-to-zero flushed a float subnormal to 0), and the groups' snapshots;
- what the accessors compute on access comes after every state, so a sample's first difference is
  the state where one differs, mode and all;
- the run with full records is gone. The final hashes stay, and catch a change after the last
  sample's records.

**The proxy's facts, re-checked** (builder 2: the review's driver ported, the same mt19937_64
draws; `b2/facts/`). All 24 configurations equal the review's records:
- 1,702 contact samples detuned and 1,648 undetuned, at most 23 live contacts;
- Newton iterations 98,937 and 97,180, and the same job counts.

The library's own scenes agree: full `proxy_8` 1,648, `proxy_8_detuned` and `proxy_88_chord` 1,702;
quick 318 and 319. `test_t21_scenes` checks these numbers.

**Tests** (ctest 480/480 at 2de9fec; pytest 556 passed, 2 skipped):
- `test_kernel_digest` (2 cases, tsan label), `scene_digest_self_test` (level0).
- `test_t21_scenes` (12 cases): every scene builds at every length in double and float; each TSan
  cut's event kinds and phenomena against its quick run; and the scenes' facts (the proxy's, the
  pedal's host updates, the retune's parametric work and balance, the NaN run, the subnormals, the
  row-ordered strings, the shared host's runs).
- `test_t21_reference` (12 cases):
  - the comparator on bit patterns (one ulp, a zero's sign, NaN payloads, a NaN against a number,
    in f64, f32 and integer words; the checked sinks; the hashes);
  - a slot's parts compare in record order, and headers that do not line up are refused;
  - filling, comparing and hashing allocate nothing (T5's hook, four scenes);
  - the reference twice, four cases that ctest runs in parallel;
  - the injections, double and float: in recorded quantities; in states (the hammer's, a damper's,
    a group's snapshot); in modes written in place (strings' and a board's, a zero's sign and a
    subnormal under flush-to-zero). Each is caught at its sample;
  - the driver's rules: the buffer, jobs and ticks (`retune`'s clock starts at 1: a first job of
    31), a stepper that skips a sample or miscounts its events, scenes or schedules that differ,
    a change after the last sample's records (the final hashes), a threaded part from sample 100,
    and the sizes' parsing.
- `test_level0.py`: 13 cases became 18.
- Now (c5b41b1): ctest (dev) 507/507 in 66 s (the four determinism cases take 30-33 s each, in
  parallel; 27-30 s before every mode was recorded every sample); pytest 561 passed, 2 skipped; 0
  warnings.
- GCC 16 -Werror and the float preset build every new target clean and pass (again at c5b41b1).
  Debug ASan+UBSan passes with no report (again at c5b41b1).

**Benchmarks:** nothing in the step changed. The one move that touched benchmark code, the bench
builders' (356d877), was measured before and after, interleaved, 10 repetitions: minima x0.998-1.006,
medians x0.992-1.012, the typical scene 32.67 → 32.68 us, every counter identical. That A/B left out
the families whose builder the move changed too: `bench_core`'s `PianoScale::physics` now returns
`t21::scale_physics`, which builds `BM_PianoScaleCluster` (/230/48, /230/96),
`BM_PianoScaleClusterPerBank`, `BM_PianoScaleTwoAxisProxy` (/48, /96), `BM_PianoScaleTwoAxis`
(/1500, /2300, /96/1500) and `BM_PianoScaleTwoAxisHighBand`. The independent check measured them
with the dampers' and `BM_PianoScaleTwoAxisWired`, 18 benchmarks, 2de9fec against 2e5ba6a (Release,
3 interleaved rounds of 5 repetitions of 0.3 s; `check/bench/ab_summary.txt`):
- every structural counter identical (modes, board_modes, engaged, runs, strings, rows;
  `refactor_share` is a timing ratio, 0.333 in both);
- minima x0.995-1.010, medians x0.998-1.024; for example `BM_PianoScaleCluster/230/48` 21.81 → 21.98
  us and `BM_DamperTypical/0` 32.48 → 32.59 us.

c5b41b1 changes tests only.

**Open questions and what to watch:**
- *The CI asan job's time grows.* Under Debug ASan+UBSan, locally:
  - `scene_digest_self_test`: 7.5 min;
  - `test_t21_scenes`: 3.1 min of CPU;
  - `test_t21_reference`: 6.6 min single-threaded, at the TSan cuts with one seed (a sanitizer's
    default); 5.3 min before c5b41b1, which records every mode every sample and adds 21 runs.
  
  If the job's wall time matters, the digest's determinism pass could skip under sanitizers.
- *The FDN's lines are not recorded.* `FdnTail` is not among the five befriended classes, so the
  records hold the network's outputs and its stored energy (a sum over every line slot and section
  store), not its lines. P3.4's trailing units may want `friend struct ClusterTestAccess;` in
  `FdnTail` (and `HighBandDrive`), a core change the plan does not list. Your call.
- *A6's private step state is not recorded:* the fast banks' snapshot, the warm starts and the
  last run's audit terms. The groups' public accessors cover the plan's list (runs, host solves,
  the held flows, the slow records), and the fast clusters' internals go through
  `ClusterTestAccess`. `SubstepTestAccess` stays defined in `test_substep_fuzz.cpp` alone, so no
  test binary gets two definitions.
- *For P3.3:*
  - `Scene::step()` bundles each scene's per-sample tail with its cluster step; the job path needs
    the tail as a per-sample hook.
  - The observer reads accessors that compute (`energy()`, the volume velocity), so it must run
    under the job's FP mode and stays out of `[[clang::nonblocking]]` checks until P3.3 decides.
  - Filling a record costs about 1.5 ns a word (a mode's word 0.35 ns), twice a sample, for the
    reference and the candidate. The 88-hammer proxy's record is 71,338 words (571 KB) a sample and
    its buffer 18.3 MB, so P3.3's matrix (P = 1-8, three policies, seeds) will need subsets for the
    default ctest.
  - `PM_T21_MAX_P` parses, but nothing uses it until P3.2.
- *Numbers the plan and `read-tests.md` will take:*
  - The pedal ramp updates 26 rows (308 strings), not 30 of 32.
  - Some TSan cuts are longer than 3.4's table, so that each restrikes after its last catch:
    the damped keys 672 samples, `proxy_8*` and `proxy_88_chord` 512, `shared_keys` 864,
    `wired_key` 512 with the restrike at 400.
- *Every mode every sample* (c5b41b1, the check's finding, above): this departs from the plan's
  design, which compared the final per-mode states through hashes and localized a difference by a
  run with full records. `top_chord_ff_*`'s catches (KeyChord's private hammers) show in Leg A's
  records too.
- *Read through a double accessor:* an element's state (T) and the other float states the
  accessors convert. Under flush-to-zero a float subnormal there reads as 0; the modes and the
  snapshots are read in T's own bits. No scene puts a subnormal in an element.
- *P1.2's `ReferenceCluster`* (the check's forward risk): it joins through `Stepper`, but the
  records read `Cluster<T>` through `ClusterTestAccess` and `Parts<T>`. It can share this harness
  only if it shows the same `Cluster<T>` objects, or if `RecordPlan` becomes generic over the
  cluster type.
- Renders: none (P3.1 adds no sound).

### Documentation pass 1: the core files P3.3 builds on, to `docs/CODE-DOCS.md` — merged as eaa8e8e (PR #14)

Your request of 2026-12-19: "i expect code docs like in mind palace, so that i can read through and
clearly understand what happens in the code". The standard and its sample (`modal_bank.hpp`) merged
as PR #11. This pass documents the 27 code files under the cluster, the strings and P3's protocol,
comments only, before P3.3 changes them:
- `junctions/`: `cluster.hpp` (3,694 to 4,561 lines), `cluster_substep.hpp`, `substep_idle.hpp`,
  `substep.hpp`, `contact.hpp`, `host_update.hpp`;
- `resonators/`: `cb_string.hpp`, `string_modes.hpp` and `.cpp`, `mode_design.hpp` and `.cpp`,
  `orthotropic_plate.hpp` and `.cpp`, `string_layout.hpp`, `mode_kernels.hpp`, `mode_column.hpp`,
  `fdn_tail.hpp` and `.cpp`;
- `rt/` and `pools/`: `job.hpp`, `executor.hpp`, `sync.hpp`, `arena.hpp`, `denormal.hpp`,
  `spsc_queue.hpp`, `park_wait.hpp`; and `config.hpp`, `fp.hpp`.

Each file has the header block (OBJECT, INVARIANT, ENFORCED with real test names, SEE), an
overview that teaches the model and its math in the code's names, banners, a doc on every type,
member and function, and numbered why-comments in the step functions. Six writers worked on
disjoint files; two independent reviewers checked every statement against the code, the tests and
the ADRs and read each file as a newcomer (0 code changes found; 34 write-up findings, all fixed in
one batch). The writers corrected 75 stale or false statements of the old comments (each listed in
the workflow's report). The nine protocol mutant patches (`scripts/mutants/*.patch`) were
re-anchored to the documented headers' line numbers; each still applies (`apply_patch.py
--check`).

Evidence: `scripts/docs_check.py --base main` gives OK for all 27 code files (the nine patches
excluded as OTHER); clang-format is clean; the build has 0 warnings; ctest and pytest pass (numbers
in the commit messages).

**Code observations for a later cleanup** (code changes, so not in this pass):
- `cluster.hpp`: `iscratch_` is carved and counted but never read; `a_c_` is written every step
  but never read; `scratch_` is sized max(P, J, C, H)^2 though only `factor_host`'s H x H block
  uses it; `add_bank` and `add_string` refuse no duplicate (P3.3's plan refuses them for a bound
  cluster); `external_bank_effort` and `external_string_effort` check no index.
- `cluster_substep.hpp`: `substep_active_commit` books cmin = 0 for a group with no contacts;
  `substep_check` does not refuse a sleep-enabled fast rigid body; `SubstepGroup::required_bytes`
  accepts `total_modes = 0`, which `init` refuses.
- `mode_design.cpp`: the `design_*` functions accept an infinite fs or mass; `d4` cancels near
  z = -1 (relative error 1.4e-12 at 0.499 fs, measured). `plate_far_field_1d` does not check
  m >= 1. `host_update_method`'s Woodbury and rebuild branches are reachable only by forcing.
- `rt/`: `SpscQueue`'s indices are aligned to 64, not `kSharingGranule` (128: false sharing on
  Apple silicon), and it has no concurrent test; `config.hpp`'s `real_t` is unused.
- Dead helpers: `fdn::fwht16`, `kernels::reduce_lanes`, `ModalBank::add_efforts`;
  `PM_LANES_AS_LOOP` is defined in a core header for a test's use. `FdnTail::validate` can return
  ok where `capacity_for` returns 0 (n fs from 1e8); `line_lengths` uses a literal for
  `kMaxLengthSpread`.
- Tests: `SpinHarness` and the test pool's order sections run `SpinWait` at 4 participants on any
  core count (CI's macOS runners have 3), a possible source of flakes.
- Docs outside this pass, for the next one: `case_noise.hpp`, `high_band_tail.hpp` and
  `fdn_drive.hpp` keep three stale phrases; ADR-0003 2.6 still says `fp.hpp` describes the
  single-precision FPU.

### P3.2: the executor and the job protocol, on synthetic jobs (ADR-0003 5.1-5.4, 5.7, 5.8; P3's plan) — merged into `main` as 90fec46 (PR #10)

On `m3/p3` after P3.1, built by five builders in turn (the plan, `artifacts/m3/p3/P3-plan.md`, its
P3.2; question 29 and follow-ups A-C decided it). The API tier: validation written with the code, a
fuzz test, and one check, with TSan and the mutants, whose findings are fixed in one batch; no
adversarial loop, since no physics runs on the protocol yet (P3.3-P3.5's rounds exercise it under
physics). The commits:
- b5df28c: ADR-0003 5.2's protocol note (question 1, follow-up A, question 2's placement of
  `ParkWait`), docs only;
- 8478d7b: `read_fp_control()` and `write_fp_control()` lifted out of `DenormalGuard`;
- 5c83335: the arena's 128-byte path and `kSharingGranule`;
- 486b79b: the executor interface, `JobSlots`, the claim tickets and the wait policies;
- 5ceede4: the job plan (drivers, phases, sub-block and trailing units, the three scopes);
- 55f1638: two hangs in the job plan, fixed (found by the test pool);
- 7117a62: `ParkWait`, in `pools/`;
- 9bfb30c: the test pool, the hooked spin policy and the synthetic job's threaded checks;
- 25a2b28: the real-time checks (the probe and RealtimeSanitizer);
- 7eafc38: the protocol mutants as checked patches, M6a in the tsan label as an expected failure;
- 9fb2b76: the M7's job smoke and its symbol check;
- 86f601c: CI and `scripts/ci_local.sh`;
- 15f25cb: this entry.

Then its one check, an independent agent at 15f25cb, and its findings fixed in one batch (below,
"The check's findings"):
- d7fd2fe: a `TIMEOUT` for every protocol test; the watchdog around test_protocol's spinning cases;
- 3ab8b42: `JobPlan::run` refuses a call from inside one of its jobs before it writes anything (R12);
  `JobPlanTestAccess`;
- 8d17abf: the completion counts across their 2^32 wrap;
- 8fa732d: a used plan bound to a fresh executor;
- 61174c3: test_rt's heap-arena check on a heap with frees in between;
- 19d5ef8: `ci_local.sh embedded` finds the Arm GNU Toolchain in `~/opt`;
- b8e3b6f: ADR-0003's protocol note, two wordings (docs only).

Each commit's message has its details and numbers. Evidence is in `artifacts/m3/p3/p3-2/`
(gitignored): each builder's `notes-agent<n>.md`, `logs/`, Leg B's runs (`legb-fp/`, `legb-arena/`,
`legb-fix/`), the arena's A/B (`ab-arena/`) and `mutants.md`; the check's `check/` and
`notes-check.md`; the fixes' `fix/` (Leg B's `legb-r12/`, the planted defects' specs and builds) and
`notes-fix.md`. Four commits change existing lines of core code: 8478d7b, an extraction; 5c83335,
which moves memory; 55f1638 and 3ab8b42, job code no core source calls. Each ran Leg B against its
parent: 0 digests differ (55f1638's one status difference, a flake of a coverage check, is in the
table below). Today's `step()` and everything it calls are unchanged.

**What:**
- *The interface* (`core/include/pm/rt/executor.hpp`, the note's names where it has them):
  `JobKind`, `JobCall` (context, the policy's state, generation, `fp_control`, participant, cap,
  kind), `JobFn` (nonblocking), `Job`; `Executor` (`max_participants`, `begin_block(block_id, P)`,
  `end_block`, `run(job, P)`, `quiesce`; a protected non-virtual destructor). `BlockGate` holds the
  refusals every executor makes. `SerialExecutor`: P = 1, `fn` on the caller, no atomic. `JobSlots`:
  the descriptor's two slots and their sequence lock (a release fence and relaxed stores, then the
  generation released; an acquire load, relaxed loads, an acquire fence, the generation re-checked),
  the one implementation every pool shares.
- *The words and policies* (`sync.hpp`): 64-bit tickets, generation(44) | instance(14) | kind(6),
  kind 62 the sub-block scope and 63 `end`; `TicketWord` and `CountWord`, one per 128-byte granule;
  `try_claim` succeeds only over an older ticket; `advance`, the owner's release store; `Progress`
  (the parking policies' word and sleeper count); the switch points (`Switch`, `SwitchPoint`,
  `ClaimAdvice`); the `WaitPolicy` concept; `SpinWait` and `SerialSync`.
- *The job plan* (`job.hpp`): `JobPlan::init(arena, spec)` checks the spec (R8c's claim order among
  its refusals) and carves exactly `required_bytes`; `bind<Wait>`, `set_preference` (LPT maps,
  relaxed atomics), `run(samples, P, sample_time)`, `last_fault`. Drivers are step functions; the
  main cluster's is participant 0's, the others are claimable sub-block units; three claim scopes
  (phase instance, sample, sub-block); release, captured and per-(cluster, participant) count words;
  trailing units; the end-of-job rule; R9's `fp_control` on workers. Each rule R1-R12 is named where
  the code keeps it; `run` refuses a call from inside one of the plan's own jobs (R12) before it
  writes anything (3ab8b42). `JobPlanTestAccess`, declared and befriended for tests only (as
  `ClusterTestAccess` is), seeds and reads the counts and prints the protocol's words.
- *`ParkWait`* (`pools/include/pm/pools/park_wait.hpp`, the header-only target `pm::pools`): spins,
  then parks on the progress word under the sleeper count, both relaxed, the lost wake ruled out by
  seq_cst fences; its park and wake are its two named escapes; `kRealtime` false.
- *The test pool* (`tests/cpp/test_pool.hpp`): `TestPool<Wait>`, workers parked on a 32-bit block
  word between blocks, woken by `begin_block` (nonblocking, the pool's one escape, with the fence
  pairing), one probe region per block; `quiesce`; the seeded controls (skip, late, serialized,
  caller first, delays, stops, shuffles, the straggler); per-participant counts and records;
  `HookedSpinWait` and `HookedParkWait`. The watchdog (`tests/cpp/watchdog.hpp`, d7fd2fe) guards the
  pool's checks and every spinning case of test_protocol.
- *Departures from the plan's interface*, for code review: `begin_block` and `run` return `Status`
  (the sketch has `void`); `max_participants` is nonblocking (`run` calls it); the policies gain
  `unit_boundary`, `SwitchPoint` and `ClaimAdvice`; drivers are step functions (P3.3 must write the
  cluster's step this way); sub-block units have an optional `mix`; a driver step that breaks the
  plan's bounds is reported by `last_fault()` and runs that phase alone; `bind` and `init` quiesce
  the executor themselves, and debug builds then refuse a rebinding while a worker is inside `fn`.

**Level 0** (no physics runs on the protocol yet: synthetic jobs whose units compute in floating
point with fixed folds, three per-sample clusters, one driven by participant 0 and two by claimed
drivers, each with a trailing unit, a plain sub-block unit, a pass count the data decide and all
three scopes, each job against its serial twin, `SerialSync` on a `SerialExecutor`, as `run()`
returns):

| Check | Result |
| --- | --- |
| Leg B, 8478d7b against b5df28c (the `fp_control` lift, 20 min) | tests: 505 in common, 0 differ in double and in float, 0 in NaN bits or zero signs alone, the base against itself 0; 2,045,620,445 (double) and 2,036,707,815 (float) kernel passes. Scenes (quick): 108 runs per tree, 14,675,589,760 values, 0 differ both ways. Renders: 17, 0 differ. `DenormalGuard`'s machine code is identical at -O2 and -O3 (Apple clang 21 arm64 and x86_64, LLVM 23, GCC 16) |
| Leg B, 5c83335 against 8478d7b (the arena's 128-byte path) | tests: 507 in common, 0 differ in double and float; scenes 108 runs, 14,675,589,760 values, 0 differ; renders 17, 0 differ |
| Leg B, 3ab8b42 against d7fd2fe (R12's refusal in `JobPlan::run`, 20 min) | tests: 550 in common, 0 differ in double and in float, 0 in NaN bits or zero signs alone, the base against itself 0; 2,045,620,445 (double) and 2,036,707,815 (float) kernel passes in each tree; the 3 added tests pass. Scenes (quick): 108 runs, 0 differ both ways. Renders: 17, 0 differ |
| Leg B, 55f1638 against 5ceede4 (the two hangs) | tests: 529 in common in double, 0 differ; in float 0 digests differ, one status: R9's coverage check under Leg B's parallel load (`digests.py` ignores `RUN_SERIAL`), a flake reproduced on the base (8 of 40 runs under 8 copies) and on the work build (12 of 40), made robust in 9bfb30c; the work tree's float tests re-run: 0 differ. Scenes 108, renders 17: 0 differ |
| The synthetic job, `SpinWait` in the test pool (dev) | the twin's bits at P = 1-8, 400 jobs per P, every worker claiming units: workers ran 13-53% of units at P = 2-8 |
| The same under TSan, P = 1-8 (`ci_local.sh tsan`) | 0 reports; workers ran 24-36% of units at P = 2-8 |
| `ParkWait` in the test pool | the twin's bits at every P (plain), at P = 2 and 4 under TSan, 0 reports; with delays, about 93,000-96,000 parks inside jobs. No lost wake above the cores (P = 13 and 26, the seeded controls): 40,462 parks, 43 straggler holds |
| The elastic controls and the straggler (the hooked spin policy, P = 2-8, three serializations) | the twin's bits, no deadlock: 116 straggler holds and 0 straggler units, 262 stops, 142,377 claims passed over, 422 jobs skipped, 1,435 late entries, 78 jobs retired by quiesce |
| The straggler at every job and worker (`straggle = 1.0`, P = 2-4; test_mutants `[M6]`) | participant 0 runs each job alone; the stragglers start no unit; the twin's bits |
| The claim order (R8-R8c) | at P = 1 (`SerialExecutor`, and the pool with `SerialSync` and `SpinWait`), with every worker dropped, serialized and caller first: no hang, every trailing unit its twin's; the builder refuses a trailing unit before its driver |
| R9, `fp_control` (the caller under `DenormalGuard`, units in the subnormal range) | 0 jobs differ; with the copy defeated, 299 of 300 differ |
| R12 through the plan (a call to `run()` from a driver's step, mid-job) | refused (not_ready) before anything is written: the twin's bits and its `last_fault()`, a fault recorded before the call kept; at P = 1 (`SerialExecutor` with `SerialSync` and with `SpinWait`), with `SpinHarness` and in the test pool at P = 2 (once a worker's sub-block count is not zero). Before the fix: the fault erased and the digest off at P = 1, a hang at P = 2. The misuse fuzz makes such a call in every second job it runs, in every executor |
| The counts across their 2^32 wrap (seeded 16 and 8 below it) | the twin's bits at P = 1 (`SerialExecutor`, `SpinWait`), with `SpinHarness` at P = 2 and 4, and in the test pool at P = 1-8; every participant's counts crossed the wrap within the planned 40-60 jobs. The drivers' wait in 64 bits (the check's D3) and participant 0's (D3b) each end in the watchdog's report |
| A used plan bound to a fresh executor (generations from 1 again) | the twin's bits through `SerialExecutor` (20 jobs, then 20) and from one `SpinHarness` of 4 to another (40, then 40); a bind without the words' zeroing (D16) hangs at the fresh executor's first job, the watchdog's report |
| `JobSlots` | the positive control: 1,000 reads held between their field loads over two publishes, each torn, each rejected (the build without the re-check accepts all 1,000); 400,000 publishes at full rate against 3 readers (40,000 under TSan), no torn tuple accepted, 0 TSan reports |

**The real-time checks** (25a2b28; `test_pool.cpp`, every build):
- *The probe* from block one, at P = 2 and min(4, the cores) (2 and 4 here, 2 and 3 on macos-arm64's
  3 vCPUs): a first instance and a fresh one, each a new probe, pool and job built off the
  participants' threads, 48 blocks of 3 jobs with every block at P. `SpinWait` in jobs, parking
  between blocks. Participant 0, a probe thread, opens each block, then a macOS window and its
  region around the block's jobs. Per thread: no allocation, free or page fault in a region (the
  fresh instance for faults; on Linux no system call, per thread, in both). Per block id: at most
  one wake on the audio thread and one park per worker, outside regions. The macOS windows open
  after `begin_block`'s wake, once every worker has joined the block, and close before `end_block`;
  P1.1a's rule judges a window's call or fault only if it recurs in its block in up to three fresh
  instances.
  - Here (dev, macOS): every worker in every block's region (48 of 48), 0 allocations and frees, 0
    wakes or parks in regions or over one per block, the twin's bits; the fresh instances' windows 0
    system calls and 0 faults; the first instance's 0-2 faults in block 0 at P = 2 (the job code's
    first execution: reported, not judged). Participant 0 woke the parked workers in 1-6 of 48
    blocks at P = 2 and 22-28 at P = 4 (7 in the check's run: a measured range, not a bound). 20
  runs, and 40 more under 8 copies at once: 0 failures.
  - The windows open only once every worker has joined the block: a test's wait, outside the windows
    and regions. Without it, the first run here (load 6.6) failed: a worker woken late after block 0
    parked in block 1's window, in each of three fresh instances, so the recurrence rule judged it.
    A worker in a block parks only after `end_block`, so no worker parks in a window.
  - The same in rtsan, tsan, asan and gcc16 builds (the counts each build measures).
- *RealtimeSanitizer at P = 1, 2 and 4 with `SpinWait`*: the job runs from one nonblocking block
  function (`begin_block`, the block's jobs, `end_block`), as the plugin's will; RealtimeSanitizer
  checks all it calls and every job function a worker runs. 120 blocks per P (rtsan build, LLVM 23):
  0 reports, the twin's bits; workers ran 46,280 of 117,218 units at P = 2 and 76,163 of 127,419 at
  P = 4. `rtsan_pool_canary` (in rtsan builds) passes only if a worker's allocation inside a job
  function is reported: it is.

**The protocol mutants** (7eafc38; each a checked patch, `scripts/mutants/`; the table in
`artifacts/m3/p3/p3-2/mutants.md`, from `scripts/mutants/run.sh`). Every mutant is caught, in each
build it runs in, under `SpinWait`, the hooked spin policy or `SerialSync`, never `ParkWait`:

| Mutant | Form | Caught (build) |
| --- | --- | --- |
| M5 | a count stored relaxed | TSan, 550 reports (tsan; a plain build gives identical bits) |
| M6a | a claim without its generation: `try_claim` takes any other ticket, a newer job's too | the watchdog (dev: a stale count past its target); TSan, 5 reports, and the straggler's unit (tsan) |
| M6b | `JobSlots`' re-check removed | torn tuples accepted: all 1,000 held reads, and 8, 1 and 2 by the stress test's readers (dev) |
| M7 | counts shared across clusters | the watchdog (dev and tsan) |
| M8 | a sub-block claim per sample of the main cluster | the watchdog (dev and tsan) |
| M9 | `run()` returning before the sub-block units finish | Leg A (dev); TSan, 12 reports, and Leg A (tsan) |
| M14 | a barrier that counts participants (the job ends once each of the cap's workers has left `fn`) | the watchdog, every worker dropped (dev) |
| M22a | a trailing unit claimable before its driver (R8b removed, R8c unchecked, plan order) | Leg A under `SerialSync` at P = 1; the watchdog under `SpinWait`, every worker dropped (dev) |
| M22b | a driver that claims another cluster's trailing unit while it waits | the watchdog, the drivers steered onto two workers at P = 3 (dev) |

The real headers' checks pass in both builds (the controls). M6a runs in the tsan label as an
expected failure (`mutant_M6a_straggler`, WILL_FAIL, its watchdog at 5 s): it fails on every run.

**The M7** (9fb2b76): `tests/embedded/firmware_job.cpp` runs a synthetic job (two per-sample
clusters, one driven by a claimed driver, a trailing unit, a plain unit, the three scopes and a
data-dependent pass count) through `SerialExecutor` with `SerialSync` on a static arena.
`check_symbols.cmake` runs after each firmware link (the toolchain's nm): no pthread, `std::thread`,
atomic-wait or 64-bit atomic library symbol. The Arm GNU Toolchain 14.3.Rel1 (GCC 14.3.1) is on this
Mac, unpacked in `~/opt` but not on the path, which the builders missed (9fb2b76's and 86f601c's
messages say there is none). The check built the M7 with it, and `ci_local.sh embedded` now finds it
(19d5ef8): the three ELFs link and each passes the nm check, `pm_firmware_job.elf` 67 symbols (text
8,484, data 2,516, bss 16,644), `pm_firmware_control.elf` 75, `pm_firmware_smoke.elf` 255. A scratch
file with a `std::atomic<uint64_t>` fails the M7 link (undefined `__atomic_compare_exchange_8`,
`__atomic_load_8`, `__atomic_store_8`), and the nm check names all three in its object (the check's
control). CI's embedded-m7 job, Ubuntu's GCC 13.2, is still to come. On the host:
- the host builds the same file with `PM_EMBEDDED` for it alone (`embedded_job_host`, every build)
  and runs it: 256 jobs, each the bits of its units run directly in `SerialSync`'s order;
- its symbols pass the M7's check (33 in dev, 32 with GCC 16); `test_pool`'s binary, which uses
  threads and atomic waits, fails it;
- its LLVM IR (`-DPM_EMBEDDED=1 -O2`): 0 64-bit atomic operations, 3 32-bit (the preference maps),
  no fence.

**Tests** at 86f601c:
- ctest (dev) 552/552 in 76 s, 0 warnings (507 in 64 s at P3.2's start); pytest 582 passed, 2
  skipped (561 before: `test_mutants.py`, 21 cases, checks every mutant's patch against the tree).
- New: `test_rt` 6 cases (`[fp]` 2, `[arena]` 4); `test_executor` 7; `test_protocol` 12 (the
  rebinding case runs in Debug only); `test_park_wait` 2; `test_pool` 9, and the RealtimeSanitizer
  canary in rtsan builds; `test_mutants` 6; `mutant_M6a_straggler` (WILL_FAIL); `embedded_job_host`
  and `embedded_job_host_symbols`. Every threaded case is in the tsan label, `RUN_SERIAL`, with a
  `TIMEOUT`.
- `scripts/ci_local.sh gcc asan rtsan tsan float release`, one job at a time (47 min, all PASS): gcc
  (g++-16, -Werror) 552/552 in 84 s; asan (Debug ASan+UBSan) 549/549 in 1,282 s, 0 reports; rtsan
  (LLVM 23, -Werror) 551/551 in 178 s (the Debug-only case skipped); tsan (LLVM 23, -Werror, P =
  1-8) 36/36 in 556 s (two skipped by design), 0 reports; float 550/550 in 75 s; release (-Werror)
  552/552 in 80 s. `ci_local.sh embedded`: SKIP then, since it looked only on the path (the
  toolchain is in `~/opt`: "The M7" above).
- clang-format (the pinned wheel) and ruff clean; clang-tidy found nothing new in the new core
  headers (builders 3 and 4).

**Tests** after the check's fixes, at 19d5ef8 (b8e3b6f and this entry change docs only):
- ctest (dev) 560/560 in 77 s, 0 warnings (8 tests more: test_protocol 18 cases, test_pool 11); pytest
  582 passed, 2 skipped. Every test of the protocol's executables (test_executor, test_protocol,
  test_park_wait, test_pool, test_mutants, the mutant M6a) and of the M7's host smoke has a
  `TIMEOUT` (`ctest --show-only`: 0 without one); test_rt's six P3.2 cases (the arenas,
  `fp_control`) run no threads and have none, as test_rt's other cases.
- `scripts/ci_local.sh lint apple gcc float release rtsan asan tsan`, one job at a time (37 min, all
  PASS, 0 warnings in every build): apple (dev, -Werror) 560/560 in 83 s; gcc (g++-16, -Werror)
  560/560 in 79 s; float 558/558 in 76 s; release (-Werror) 560/560 in 71 s; rtsan (LLVM 23,
  -Werror) 559/559 in 174 s (the Debug-only case skipped), the canary reported; asan (Debug
  ASan+UBSan) 557/557 in 1,042 s, 0 reports; tsan (LLVM 23, -Werror, P = 1-8) 41/41 in 553 s (two
  skipped by design), 0 reports: the new threaded cases at P = 1-8, every participant's count across
  the wrap within the planned 60 jobs. lint: clang-format and ruff clean, clang-tidy's 228 warnings
  as before, none in executor.hpp, sync.hpp or job.hpp. `ci_local.sh embedded`: PASS (above).
- The mutant table (`scripts/mutants/run.sh`, the six job.hpp patches' headers moved to the new
  lines; 2 min 7 s, exit 0): every mutant caught as before (M5 by TSan, 525 reports; M6a by the
  watchdog, and by TSan, 5 reports, and the straggler's unit; M6b by the torn reads accepted; M7, M8,
  M14 and M22b by the watchdog; M9 by Leg A and TSan, 7 reports; M22a by Leg A and the watchdog); the
  controls pass in dev and tsan.

**Benchmarks:** the arena's 128-byte path (5c83335) moves every cluster's memory, so it was measured
before and after (report-only, the machine not quiet): 8 interleaved rounds, 23 benchmarks × 3
repetitions × 0.5 s, load 3.15-5.47. Minima x0.994-1.007 (geomean 1.000), medians x0.989-1.008
(geomean 0.999); for example `BM_DamperTypical/0` 32.556 → 32.520 us (minimum), `TopChordFF/10/1`
3,892 → 3,887 us, `PianoScaleCluster/230/48` 21.918 → 21.967 us. The two binaries' machine code
differs only in 114 `mov w1, #64` → `#128` (the alignment `HeapArena` gives operator new and
delete). In a fresh process, with nothing freed in between, macOS's allocator put each of 6,000
blocks asked at 64 bytes (256 B to 4 MB) on 128 as well; on a heap with frees in between it puts
about half the blocks of 64, 320 and 448 B at 64 mod 128 (the check: 100, 99 and 100 of 200), every
other size on 128. The benchmarks' arenas are large, so on this Mac the A/B is a null result. The
whole suite once per binary against `bench/baseline.json`: 215 compared, median +0.9% for both, none
above +15%. No other commit changes the step's code (3ab8b42 changes job code, which no core source,
benchmark or binding calls).

**The check's findings** (one independent check at 15f25cb, the API tier's: the CI-equivalent jobs,
TSan at P = 1-8, the mutant table, 16 planted defects, Leg B and the A/B re-run; `check/`,
`notes-check.md`). Fixed in one batch, each code finding with a test that fails first (`fix/`):
- *Code.* (1) A nested `JobPlan::run`, which the executor refused (R12), had already rewritten the
  running job: its length, its faults and, threaded, its sub-block baseline, so a fault was erased,
  units ran 1 sample of 8, and at P = 2 participant 0 hung. The plan now refuses the call before it
  writes (3ab8b42). (2) No test took a count across 2^32, so a comparison without the modulo passed:
  the wrap tests (8d17abf). (3) `bind`'s zeroing for a fresh executor was never exercised: the
  fresh-executor tests (8fa732d). (4) test_protocol's hangs had no watchdog and, outside the tsan
  label, no `TIMEOUT`: both now (d7fd2fe), and its planted D10 and D8 end in the watchdog's report
  (in 10 s with `PM_P3_WATCHDOG_S=10`; 60 s by default, 300 s under TSan).
- *Write-up.* (1) This Mac has the Arm GNU Toolchain: the M7 compile and nm check run here (above).
  (2) The allocator claim was wider than measured: narrowed (Benchmarks), and test_rt's check
  tightened. (3) ADR-0003's protocol note: a "(below)" that pointed nowhere is dropped, and the park
  and its wake are named as the non-real-time policies' two escapes, in 2(a), 5.8 and 7.2
  (b8e3b6f).
- Everything else the check re-ran held: R1-R12 by reading, the CI-equivalent jobs, Leg B of
  5c83335 (0 differ) and its A/B (a null result), the mutant table.

**Open questions and what to watch:**
- *The interface's departures* (above, "What"), for code review, the names too.
- *55f1638's fixes to job code* want review. Its second (a worker's sum of the protocol's words
  taken before `refresh_holds`) has no deterministic test: no switch point falls between the two
  statements. Its evidence is the debugger's state of the hang, the argument, and the Debug ASan
  reruns (1 hang in 20 with the first fix only, 0 in 40 with both). Nobody has re-run 55f1638's Leg
  B end to end after its float status difference (above).
- *Leg B runs tests in parallel* (`digests.py` ignores `RUN_SERIAL`), so a threaded check of the
  form "the workers did something" must run more jobs until it holds, as the test pool's checks and
  test_protocol's two do; a new one must too.
- *The real-time check's windows open once every worker has joined the block* (a test's wait,
  outside windows and regions), not right after `begin_block`'s wake as the plan has it: a worker
  woken late parks after the block before inside the next block's window, which counts the task's
  calls (above).
- *Linux runs the real-time check's per-thread counts for the first time in CI*: system calls (the
  seccomp supervisor) and page faults in the workers' regions. The test pool's spin cap reads
  `steady_clock` every 1,024 spins in a region; that is the vDSO's on Linux, no system call, unless
  a runner's clock source has none.
- *The mutants' forms* where the plan's words needed a choice (M6a, M6b, M14, M22a's order, M22b's
  steering): `mutants.md`. M5 is caught only under TSan (a plain build gives identical bits); M7 and
  M8 hang before TSan reports anything. M6a's expected failure costs 5 s of every ctest run outside
  TSan (a hang that its watchdog ends); under TSan it fails in about a second.
- *The M7*: compiled and checked here with GCC 14.3.1 (above); CI's embedded-m7 job (Ubuntu's GCC
  13.2) is its first run there. If that newlib's libstdc++ brings a pthread or atomic symbol into an
  ELF, the check names it and fails the build. The build warns `-Wcast-align` at `arena.hpp:71` for
  the job plan's types, the old cast every arena type warns about (the preset has no `-Werror`).
- *Not run here:* CI's Linux jobs (libstdc++'s atomic wait, which TSan instruments, under ParkWait's
  TSan runs; the probe's seccomp supervisor; the x86-64 branch of the `fp_control` test), the
  linux-gcc job's g++-14 (GCC 16 here: `-Wnull-dereference`'s reports differ between versions),
  clang 18's TSan and clang 20's RealtimeSanitizer, and the 3-vCPU macOS runner (`SpinWait` at P <=
  3).
- *The arena's heap alignment on this Mac* moves nothing the benchmarks allocate (large blocks), so
  its A/B is a null result here. Small blocks can land off 128 on a heap with frees in between
  (above), and test_rt's check now makes and frees its arenas in turn (61174c3): a HeapArena asking
  for 64 has 30 of its 1,280 arenas off 128 here (3 of 3 runs), caught; glibc's allocator is not run
  here.
- *ADR-0003 7.4's "Elastic participation" row* still says a late worker "joins at the next sample
  barrier", item 4's rule, which 5.2's note keeps for S2 only; under S1's per-phase claims a late
  worker can join at a phase. The tests assert identical results, not where a late worker joins.
  5.8 and 7.2 said RealtimeSanitizer runs "with a parking pool", read as parking between blocks, as
  here. All three aligned with decisions 1(f) and 2(a) on 2026-12-19, with your OK ("yes, correct
  and move on to the next phase of implementation"); 5.2's protocol note records it.
- *R12 through the plan* (3ab8b42): the plan's flag is the caller's, a plain bool, as each executor's
  own R12 flag is; a call to `run()` from a worker's unit breaks R11 as well and is not detected.
  `bind` and `init` are not nonblocking, so job code cannot call them under `-Werror=function-effects`;
  nothing refuses them at run time.
- *The check's planted defects that no test catches* (its report, (c)): D4 (`end` released one
  capture early), an equivalent mutant, since trailing units wait for their capture, not for `end`;
  D5 and D12 (`ParkWait`'s first signaler fence, `JobSlots`' publish fence), fences that TSan does
  not model, for review only; D6a (`begin_block` waking without the sleeper check), since no test
  asserts that it wakes only when a worker sleeps; D6b (the sleeper count read before the block word
  advances), its race window too small to hit. D1, D9 and D14 are caught only under TSan, D2 only by
  the elastic test's watchdog.
- *The test budget:* dev ctest went from 507 tests in 64 s at the start of P3.2 to 552 in 76-81 s
  (`test_pool` about 8 s of it, serially, and M6a's 5 s), and 560 in 77 s after the check's fixes.
- Renders: none (P3.2 adds no sound).

### P3.3: the cluster's S1 job on rows; hooks, inputs and audits; the assemblies through jobs (ADR-0003 4.2, 4.3, 4.8, 7.1; P3's plan) — merged as 224bb9d (PR #19)

On `m3/p3-3`, cut from `main` at f53a70a, built by four builders in turn (the plan,
`artifacts/m3/p3/P3-plan.md`, its P3.3; question 29 decided it, its question 3 how it is checked:
today's `step()` stays the reference, and the job path is new code beside it). The tiers:
adversarial for identity and the mutants (at most three rounds), API for binding, the input log, the
hooks and the plans. The commits:
- the plan, its memory and binding (builder 1): 8cb1ff7 (`JobPlan`'s shape, `unbind`, `reset`;
  `SubArena`), 9256e23 (the plan and the job's memory carved at `init()`, built at `prepare()`;
  `bind_executor`), 1744b1c (the assemblies' participant bound; their `init()` and destructors
  quiesce), 68eaba4 (the binding fuzz, with threads and stragglers; two fixes the sanitizers found);
- the job path (builder 2): 0ddd3b2 (`boundary_audit` extracted, for the job's F5), bf18c6a
  (schedule S1: row units, the driver's serial stages, staged inputs, hooks), 42c6f64 (its benchmark
  at P = 1);
- the assemblies through jobs (builder 3): 3626c20, da97baa and 178a588 (`KeyChord`'s, `StringKey`'s
  and `BridgeKey`'s per-sample work as functions, `process()` handing an observer its doubles),
  06640ca (`process()` through the cluster's jobs, the per-sample work in hooks), 748fca7 (the M7's
  smoke through the job path), 7d7e9e3 (the assemblies' benchmark at P = 1), 9f1750b (a host update
  failing inside a job);
- the check (builder 4): 42de8c8 (T21's scenes get the job path's seams), 8551054 (T21's Leg A),
  bad374a (the probe, RealtimeSanitizer, the elastic controls and the misuse list on T21's scenes),
  0cd9e7f (P3.3's twelve mutants), 9294cfc (T21's threaded cases sized for ASan's Debug build, after
  `ci_local.sh asan` failed their coverage check), dd4b4e2 (CI), and this entry;
- round 1's fixes (one batch, below): e0f1ccc (the unprepared case shows the audit's zeroing),
  9c45f9b (Leg B: timing-dependent tests by exit status, expected failures as failed or passed),
  a977e4e (Leg B's scene digest hashes the assemblies' observed doubles), 92a2c32 (T21's two
  real-time cases timing-dependent too) and 73deb97 (this entry's update);
- round 2's fixes (one batch, below): a5a3372 (`PlanScene`'s spring-damper on a row of strings),
  43f64d8 (the chord lockstep with a host Newton failure while the groups run), 73d0735 (the
  assemblies' early unbind and a failed `init()` checked), c65e865 (the straggler case bounded by
  time), 30b6a1e (`digests.py ctest` runs the `RUN_SERIAL` tests alone) and 3e4f6cb (this entry's
  update);
- round 3's fixes (one batch, below): 189c153 (`PlanScene`'s three plate junctions on three
  solver ports of one bank port), 4352108 (the assemblies' job lockstep hands each call new
  buffers, telemetry and an observer), 3ee0142 (the hooks case notes the sleep tick's count),
  2ca58f4 (the assemblies' quiesce case claims what its count shows) and this entry's update.

Each commit's message has its details and numbers. Evidence is in `artifacts/m3/p3/p3-3/`
(gitignored): each builder's `notes-builder<n>.md`; builder 1's `logs/`, Leg B's `legb-c1` to
`legb-c5` and the carving's A/B `ab-carve/`; builder 2's `b2/` and builder 3's `b3/` (per commit a
shared clone, its `summary.log`, Leg B and the sanitizers, the A/B sessions); builder 4's `b4/`
(logs, the scene library's identity `scene-id/`, the mutants' Leg B `legb-M18/` and `legb-M19/`) and
`mutants.md`. Ten commits change existing lines of core code (8cb1ff7, 9256e23, 1744b1c, 68eaba4,
0ddd3b2, bf18c6a, 3626c20, da97baa, 178a588, 06640ca); each ran Leg B against its parent (below).
The serial path (`Cluster::step()` and the assemblies' serial `process()`) and everything it calls
are unchanged but for the plan's two extractions, `boundary_audit` (0ddd3b2) and the assemblies'
per-sample functions (3626c20, da97baa, 178a588), each its own commit with 0 scene and render
differences in Leg B. For `boundary_audit` that is the proof: the scene digest hashes the audits on
its audited samples, and M18 changes 106 of 108 runs. For the assemblies' outputs in double it was
not (round 1): Leg B's scene digest saw them only through their float casts until a977e4e, and the
base of each of the three commits had no observer to show them. Round 2 showed them: it gave
f53a70a's three `process()` functions a read-only observer (`check-r2/scripts/instr-f53a70a.patch`),
each double the base's own expression on the base's own locals (`spec_.output_gain * v`,
`spec_.output_gain * vb`, `spec_.mic_gain_per_pa * (p[i] + y[i])` or the proxy, p, y, the
volume velocity), and Leg B's scene digest of that base against the head: 108 runs, 0 differ, 48
observed digests compared, 0 differ. So 3626c20, da97baa, 178a588 and 06640ca keep the base's
output doubles on all 12 assembly scenes, both precisions and FP modes. `KeyChord`'s per-sample
balance error Leg B sees only through its running maximum (`max_balance_error()`).

**What:**
- *The plan and its memory* (`core/include/pm/junctions/job_plan.hpp`, new; 9256e23). `Capacity`
  gains the job path's fields: `max_participants` (the participant bound, 0-64, 1 by default; 0
  carves nothing), `input_log` (-1: (banks + strings + groups x `SubstepGroup::kMaxBanks`) x 32
  entries), `mode_ranges` and `port_ranges` (room for P3.4's and P3.5's ranges, 0 by default) and
  `participant_scratch` (16 doubles). `ClusterPlan` is carved at `init()` after every other array
  (`required_bytes` counts it exactly) and rebuilt at every `prepare()`: a unit per host row holding
  its strings as pieces in string order (run sub-ranges, per-bank strings, sub-stepped strings), a
  unit per piece of the strings on no row, a unit per host bank in the free phase (bf18c6a), cost
  estimates per phase, and LPT's preferred owners per (phase, cap), replaceable at a tick
  (`set_job_preference`). `rt::JobPlan` is built in the carved block (`SubArena`, `JobPlan::Shape`,
  8cb1ff7).
- *Binding* (`junctions/cluster_job.hpp`, new). `bind_executor<Wait, Hooks>(executor, hooks)`
  refuses an executor above the bound, a group's fast cluster, and a topology that uses one part
  twice (a bank twice, a string twice, a string's bank as a plain bank: by pointer; the unbound
  serial step still accepts them); `unbind_executor`, `quiesce`. Who quiesces: a bound cluster's
  `prepare()`, `init()` (which also forgets the binding, reading nothing of its old arena) and
  destructor; the assemblies' `init()` (which unbinds) and destructors.
- *The job* (`run_job<Audit>(n, P)`, bf18c6a): ADR-0003 4.3's schedule S1, per sample:

  ```
  stage  serial part (participant 0)                          then the row phase (units)
  0      H0 at_sample_begin; X0 the tick's host updates,      R1: a row's strings' free terms in
         ++clock, the sample's staged inputs; A6's begin;     string order, its R0H chain in a
         R0H zeroed                                           local from +0 stored once; rowless
                                                              units; a unit per host bank
  1      X2 the other banks' free passes, f_start,            R3: run_apply on the piece's
         host_free_phase, the solve; A6's passes; X3          sub-range, the reaction onto the
         host_deltas, the rows cleared, e_S scattered         row, the modes' apply
  2      B4 every bank's apply                                R5: the boundary advance
  3      the audited folds in apply_phase's order (the strings' bank audits, the banks',
         boundary_audit per string: F3, F5), X6 apply_phase's steps 7-11, A6's commit, X7 the
         tick; H7 after_tail, at_sample_end
  ```

  The functions `step()` calls are called unchanged; the statements between them that the job needs
  are copied with their arithmetic (job-only code, which Leg A sees at every P where T21's scenes
  go, with the exceptions Level 0 names, below). Three phases per
  sample, as builder 1 sized them. A cluster with no unit runs every stage in stage 0; an unprepared
  one (a failed host update at a tick inside a job) does what `step()` does there, the hooks around
  each sample.
- *Staged inputs* (bf18c6a): `stage_bank_effort`, `stage_string_effort` and, through the host, a
  group's fast cluster's; samples 0-31 of the next job, non-decreasing, replayed by a cursor in X0
  through the per-step calls; `run_job` refuses an input beyond its samples, and empties the log
  once run; a call from a hook into `run_job` or the staging is refused before it writes.
- *Hooks*: `at_sample_begin<Audit>(k)`, `after_tail<Audit>(k)` and `at_sample_end<Audit>(k)`, all
  nonblocking, on participant 0.
- *The assemblies through jobs* (3626c20 to 06640ca). The per-sample work of `KeyChord`, `StringKey`
  and `BridgeKey` became functions (`sample_energy`, the catch, `end_sample`: the outputs in double,
  the balance, the telemetry), which the serial `process()` and the job's hooks both call;
  `process<Audit>(..., Observer*)` hands an observer each sample's outputs in double before their
  cast (`BridgeKey`: 7 doubles, both channels, each mic's radiation and FDN part, the volume
  velocity), which T21's records now compare, and Leg B's scene digest from a977e4e on (round 1). Bound (`bind_executor<Wait>`, `set_job_participants`,
  `last_job_status`), `process()` splits its samples at the ticks into jobs
  (`assembly_process.hpp`'s `run_jobs`); a refused job makes it step the rest serially, with the
  same bits and the status kept.
- *The M7* (748fca7): `firmware_smoke.cpp`'s key runs through the job path on a `SerialExecutor`
  with `SerialSync` (2,000 jobs per run).
- *The check* (42de8c8 to 0cd9e7f): T21's candidates (`tests/cpp/t21/candidates.hpp`) step every
  scene of the library through the job path for run_lockstep against the serial step; the scenes'
  seams (42de8c8); the Leg A cases (`t21/test_t21.cpp`), the real-time, elastic and misuse cases
  (`t21/test_t21_rt.cpp`), the mutants' checks (`t21/test_t21_mutants.cpp`) and twelve patches.
- *Departures from the plan's interface*, for code review: the input log's default reads "rows x
  kControlPeriod" as the effort rows its entries name (every bank, string and group's rigid body:
  354 KB for the 460-string piano-scale cluster), not host rows (32 x 32); the free phase's table
  holds the host banks' units after the rows; the staged inputs must come in non-decreasing sample
  order, so that the driver replays them with a cursor; the assemblies' `init()` unbinds rather than
  only quiescing; `process()` runs through jobs only when the bound hooks are the assembly's own
  (`Cluster::executor_bound_with`).

**Level 0.** Leg A (`t21/test_t21.cpp`) compares the job path with today's serial step on every
scene of T21's library, every sample and at the end; Leg B (`scripts/level0/run.sh`) compares each
commit that changes a core line with its parent, through the public API from before P3 (which never
runs job code). Leg A sees a change to job-only code at every P on the paths T21's scenes take, but
for what each `process()` call hands a bound assembly: T21's assembly candidates hand every call
the same call buffers and the same observer, so hooks that kept a former call's pass Leg A (round
3's F18a and F18c); test_assembly_process.cpp's job lockstep shows that since 4352108, its calls
each writing somewhere new with an observer of their own or none. Leg B sees a change in code both
paths call (the plan's question 3), the assemblies' outputs in double only from a977e4e on (above).
Six of the job path's configurations no scene of T21's library takes (rounds 1 to 3): staged inputs
on a sub-stepped key's rows or its fast cluster (typical_efforts and proxy_8_efforts have no
groups); a solver port on a host bank, and one on a row that carries strings, whose reactions chain
onto the scattered e_S; several solver ports on one bank port, whose efforts X3 adds into the row
in port order (every scene and assembly registers one solver port per bank port); a host solve's
Newton failure in a sample whose sub-stepped groups solve the host again (where the job's copy of
`step()`'s failure count is read); and an unprepared sample. A change there shows in the smoke
tests, not in Leg A's matrix: test_cluster_job.cpp (the `KeyChord`'s fast inputs, and the chord
built failing since 43f64d8; `PlanScene`'s junction ports on host rows, one on the row of strings
0, 1 and 3 since a5a3372, and the three junctions on three solver ports of the plate's one port
since 189c153; the unprepared case), test_cluster_plan.cpp (`PlanScene`'s lockstep cases),
test_assembly_process.cpp and test_t21_rt.cpp's misuse case. Round 1's mutants D4 (inputs
replayed after A6's begin), D18 (host banks' free passes after `f_start_`), D8 (an unprepared
sample without its hooks) and D10 (its audit not zeroed) pass T21's Leg A (serial executors,
quick, both precisions, 108 runs each; D4 and D18 the pool's cases too) and are caught there; so
are round 2's E1 (a row's reactions chained from +0, e_S added last) and E3 (the failure count
copied after the first solve), which passed every check before a5a3372 and 43f64d8, and round 3's
F1 (X3's scatter in reverse port order), F18a and F18c (`StringKey`'s and `KeyChord`'s hooks keeping
the first call's buffers), which passed every check before 189c153 and 4352108.

| Check | Result |
| --- | --- |
| Leg B, 8cb1ff7 against f53a70a (`JobPlan`'s shape, 21 min) | tests: 558 in common, 0 differ in double and in float, 0 in NaN bits or zero signs alone; scenes (quick) 108, 0 differ; renders 17, 0 differ. The base against itself: one status, `mutant_M6a_straggler`'s (an expected failure whose hang ends in one of two checks: exit 3 or 42) |
| Leg B, 9256e23 against its parent (the plan's carving) | tests: 561 in common, 0 differ in double and float, the 22 added pass; scenes 108, 0 differ; renders 17, 0 differ |
| Leg B, 1744b1c against its parent (the assemblies' bound) | tests: 583 in common, 581 the same in both builds; the other two, the re-prepare case this commit changed (a string struck at 0.29 of its length instead of 0.31), give the base's digests with 0.31 put back; scenes 108, renders 17: 0 differ |
| Leg B, 68eaba4 against 1744b1c (the binding fuzz; `lpt`'s cost row) | tests: 587 in common, 0 differ; scenes 108, renders 17: 0 differ |
| Leg B, 0ddd3b2 against 68eaba4 (`boundary_audit` extracted) | scenes 108, 0 differ (the scene digest audits every odd sample, so the extracted terms run there); renders 17, 0 differ; tests 593 in common, the only differences the timing-dependent threaded tests (below), which differ base against base too |
| Leg B, bf18c6a against its parent (the job path) | scenes 108, renders 17: 0 differ; tests 593 in common, 14 added pass; the non-threaded binding fuzz (about 153,000 kernel passes, now through S1's units at caps 1-8) keeps the base's digest; only the timing-dependent threaded tests differ |
| Leg B, 3626c20, da97baa, 178a588 (the assemblies' extractions) and 06640ca (`process()` through jobs), each against its parent | tests 607, 609, 611 and 613 in common, double and float: only the timing-dependent threaded tests differ; scenes 108, renders 17: 0 differ (the outputs in double through their float casts alone: above); the 2, 2, 2 and 6 added pass |
| T21's scene library before and after 42de8c8 (Leg B's scene digest, the same core) | 108 scene runs each, 0 differ; the new library on f53a70a's core (no bound, no observer) compiles and gives the same 108 digests |
| Leg A, the serial executors (`SerialSync` and `SpinWait` at P = 1; an executor of P whose workers never come, P = 2-8), quick, 2 seeds | every scene of the library, both precisions, the three policies in turn: per precision 54 runs, 84,736 jobs (42,464 audited), 215,424 samples, 7,631 efforts staged, the maps redrawn 2,242 times; 0 differences per sample and at the end; 8 cases of 13-17 s in ctest, in parallel with the suite |
| Leg A, the test pool's threads (dev), quick | one run per scene (P = 1-8 and the five policies in turn; its seed and precision drawn from its index): double 14 runs, float 13; every cap 1-8; every threaded run with a worker in a job (the check asks for half of them: 9294cfc); 720,762 and 598,368 units run by workers, 380 and 144 straggler holds with 0 units after one, 2,944 and 1,262 late entries, 809 and 315 jobs sat out, about 41,000 and 40,000 parks inside jobs; 0 differences; 14 and 15 s |
| Leg A under ThreadSanitizer, the TSan cuts | every scene's cut at every P of 1-4 (`PM_P3_MAX_P=4`, CI's) under `SpinWait` and the hooked spin policy, each scene in one precision: 56 runs in double and 52 in float, 81 threaded runs each with a worker in a job, 178,035 worker units; 0 differences, 0 reports, 340 s. At P = 1-8 (`ci_local.sh tsan`): the double case 374 s and the float 319 s, 0 reports |
| The job path on `PlanScene` and a `KeyChord`'s sub-stepped keys (`test_cluster_job.cpp`; since round 2 a junction on a row of strings, and the chord built failing too; since round 3 the plate's three junctions on three solver ports of its one port) | the serial step's bits, compared by T21's records after every job of random length, cap and Audit, through the serial executors and the test pool at P = 2-8 (every seeded control); under TSan 5,482-25,518 worker units per P and scene, 0 reports |
| The assemblies through jobs (`test_assembly_process.cpp`) | the serial `process()`'s bits (records, outputs, telemetry and the observed doubles) for calls of 1-97 samples across ticks, a cap per call (since round 3 each call writing somewhere new, with one of two observers or none); the test pool at P = 2-8: 1,976-15,092 worker units per P, 0 TSan reports |

The timing-dependent threaded tests are "binding fuzz with threads: ..." and "prepare, init and
destruction of a bound cluster with every worker held as a straggler" (their work, and so their
kernel-pass digests, depend on when the stragglers are released) and `mutant_M6a_straggler`'s exit
status: Leg B's determinism check listed them in every run from 68eaba4 to d5ef8cb, base against
base included, and run.sh exited 1. T21's two real-time cases (the probe's and RealtimeSanitizer's)
are timing-dependent too: they run more blocks until every worker has entered a job (the probe's
21,012,224, 21,252,096 and 16,969,216 kernel passes in three runs of one build), which no Leg B saw
before round 1, since none had a base with them. Since 9c45f9b and 92a2c32 (round 1) these four
cases (six ctest tests: test_cluster_plan's two in both precisions) carry the timing-dependent
label (their Catch2 tag), digests.py compares their exit status alone
and an expected failure's as failed or passed, and run.sh's exit status reads Leg B's 0
differences again (below). Round 2's whole Leg B (73deb97 against f53a70a) still exited 1: besides
the scene digest's self-test, which a977e4e changed on purpose, the straggler case failed its own
coverage check in both digest builds, since `digests.py ctest` ran it beside seven other tests (it
ignored `RUN_SERIAL`) and 200 jobs passed with no worker held. Since c65e865 the case waits for a hold up to 30 s a round,
and since 30b6a1e `digests.py ctest` runs the `RUN_SERIAL` tests alone after the others, as ctest
does (round 2's section below).

**The real-time checks** (bad374a; `t21/test_t21_rt.cpp`, every build):
- *The probe* from block one, at P = 2 and min(4, the cores), on the typical cut and the wired key
  (`BridgeKey::process()` through jobs: the FDN, the mics and the catch in its hooks): test_pool's
  check (P3.2) on the job path, a first instance and a fresh one, 48 blocks of 3 jobs. Here (dev,
  macOS): every participant in all 48 blocks' regions, every worker in 144 jobs; 0 allocations and
  frees in regions; at most one wake per block on participant 0 (it woke parked workers in 1-45 of
  48 blocks) and one park per worker; the fresh instances' windows 0 system calls and 0 faults; the
  first instances' 13 faults (the typical cut, P = 2) and 1 (the wired key) in block 0, the job
  code's first execution (reported, not judged); the twin's bits. The same under TSan (0 reports).
- *RealtimeSanitizer at P = 1, 2 and 4 with `SpinWait`*, each block from one nonblocking function
  (`begin_block`, the jobs, `end_block`), as the plugin's will call it. In the rtsan build (LLVM 23,
  -Werror): 120 blocks per P on both scenes, 2,356-2,685 samples, the workers in 305 jobs at P = 2
  and 936 at P = 4, no report, the twin's bits. `SpinWait` has no unit hooks, so these checks count
  the jobs workers entered, not their units; the hooked spin policy's runs (Leg A, elastic) show
  workers running units under the same protocol.
- *The elastic controls and the straggler* on the typical cut under the hooked spin policy, P = 2 to
  the cores: every control, the workers serialized, the caller first, and every worker held as a
  straggler in every job. 28 runs (the four variants at P = 2-8): 0 differences, no deadlock; the
  workers in 871 jobs and 6,536 units, 412 straggler holds and 0 units after one, 169 late entries,
  29 jobs sat out. Under TSan at P = 2-4: 12 runs, 0 reports.
- *Misuse* (the API tier): a full input log, a job across a tick, binding twice and to other
  executors, a re-prepare, `init()` and a destruction while bound with every worker held as a
  straggler, a group's fast cluster, a board added twice, a host update failing inside a job: each
  refused as documented and changing nothing, or the serial twin's bits, the hooks included. The
  plan's other two topologies that use a part twice (a string twice, a string's bank as a plain
  bank) are test_cluster_plan.cpp's "one part, one use"; an unprepared cluster's jobs,
  test_cluster_job.cpp's; an assembly whose host update fails inside a job,
  test_assembly_process.cpp's (9f1750b).

**The mutants** (0cd9e7f; each a checked patch, `scripts/mutants/`; the table in
`artifacts/m3/p3/p3-3/mutants.md`, from `scripts/mutants/run.sh`, and the Leg B runs of M18 and
M19). Every mutant is caught where the plan expects it, at its first divergent sample and quantity:

| Mutant | Form | Caught (build) |
| --- | --- | --- |
| M1 | R0H summed in per-participant partials (the free phase's units the plan's pieces) | Leg A at P = 2 and 4 on typical and typical_rows (typical: sample 1, `cluster0.R0H[3]`, one ulp); P = 1 passes (dev) |
| M2 | the audited boundary terms (F5) folded in arrival order | Leg A on typical_rows' audited samples at P = 2 and 4 (sample 0, `audit.dissipated[0]`); P = 1 passes (dev) |
| M3 | workers without the caller's floating-point control (R9's copy removed) | Leg A on the subnormal scene, the caller under flush-to-zero, at P = 2 and 4 (sample 10, `R0H[1]`); an IEEE caller passes (dev) |
| M4 | a missing join after the free phase | TSan, 654 reports, and Leg A (tsan); Leg A with delays inside units under the hooked spin policy (dev) |
| M11 | a cluster scratch array shared by the participants' units | TSan, 52 reports, and Leg A (tsan); Leg A (dev) |
| M12a | the catch between X6 and A6's commit | Leg A at P = 1 on both sub-stepped keys' scenes (top_chord_ff_2: sample 113, the caught hammer's `q`); the retune scene passes (dev) |
| M12b | `at_sample_begin` after X0's host updates | Leg A at P = 1 on the retune scene's two tick samples only (sample 31's begin, `energy_before`); the keys pass (dev) |
| M13 | a staged input added a sample late | Leg A at P = 1 (typical_efforts: sample 0, `R0H[29]`) (dev) |
| M15 | a plan-fixed split of a row's R0H chain | Leg A at P = 1, 2 and 4 (sample 0, `R0H[2]`, one ulp) (dev) |
| M16 | the audited boundary fold in reverse string order | Leg A at P = 1, 2 and 4 (sample 9, `audit.dissipated[0]`) (dev) |
| M18 | `boundary_audit`'s gross fmadd split (code both paths call) | passes Leg A (15 runs, P = 1, 2 and 4); Leg B: 106 of 108 scene runs differ (damped_key_43_k2: sample 121, `audit[6]`, one ulp) |
| M19 | `string_reaction_step`'s fmadd onto the row effort split (both paths) | passes Leg A (15 runs); Leg B: 36 of 108 differ, the damped keys and the retune scene, whose strings' weights are not 1 (sample 59, a fast string's mode, one ulp) |

The real headers' checks pass in dev and tsan (the controls), and P3.2's mutants are caught as in
its table (`scripts/mutants/run.sh`, 489 s, exit 0). Leg B ran on the scene digests alone (the patch
applied in a shared clone; 117 and 121 s); M15 and M16 change job-only code, so Leg B, which never
runs it, was not run on them (its test digests would fail on T21's test, Leg A's result).

**The M7** (748fca7): `ci_local.sh embedded` (Arm GNU Toolchain 14.3.1, in `~/opt`) links the three
ELFs; `pm_firmware_smoke.elf` passes the nm check with 404 symbols (312 before), none of pthread,
`std::thread`, atomic wait or a 64-bit atomic; text 822,428 bytes (571,060 before: +251,368, the
cluster's job path instantiated for float with `SerialSync`, both Audits), data 25,804, bss 66,268.
The smoke built for the host exits 0 after 2,000 jobs. At 9294cfc `ci_local.sh embedded` passes
again: the three ELFs link, and `pm_firmware_smoke.elf` passes the nm check with the same 404
symbols and text.

**Tests** at 9294cfc (dd4b4e2 and this entry change no code):
- ctest (dev) 649/649 in 124 s, 0 warnings (623 in 87 s at builder 3's head; 42de8c8 to 0cd9e7f add
  26: test_t21's 10, test_t21_rt's 4 and test_t21_mutants' 12); pytest 636 passed, 2 skipped (612
  before: test_mutants.py checks the twelve new patches).
- T21's quick check in the default ctest (the plan's question 6, about 60 s): the serial executors'
  8 cases take 13-17 s each, in parallel with the suite; the pool's 2 cases 14-15 s each, the
  real-time cases 13 s and the mutants' checks about 5 s, each alone (RUN_SERIAL). The suite went
  from 87 to 125 s of wall time with 42de8c8 to 0cd9e7f.
- `scripts/ci_local.sh gcc asan rtsan tsan float release embedded`, one job at a time under the
  shared lock (the machine loaded by another workflow's builds, load1 5-11): gcc (g++-16, -Werror)
  at 0cd9e7f 649/649 in 138 s (9294cfc changes only test code sized for sanitizers and a coverage
  bound, which can only pass more); asan at 0cd9e7f 644 of 646, the two pool cases' coverage check
  (fixed in 9294cfc). At 9294cfc: asan (Debug ASan+UBSan) 646/646 in 1,487 s, the eight threaded
  mutants' checks skipped by design, 0 reports; rtsan (LLVM 23, -Werror) 648 in 410 s (the
  Debug-only case skipped), 0 reports; tsan (LLVM 23, -Werror, P = 1-8) 63/63 in 1,522 s (two
  skipped by design), 0 reports, T21's cases 917 s of it; float 647/647 in 128 s; release (-Werror)
  649/649 in 133 s; embedded (Arm GNU Toolchain 14.3.1) PASS. 0 warnings in every build.
- clang-format (the pinned wheel) and ruff clean.

**Benchmarks** (report-only, the machine not quiet; release, double, interleaved rounds, each
commit's message has its rounds and load):
- *The A/B of every commit that changes the step's code or moves its memory*, against its parent,
  read-tests.md 5.1's list: 9256e23 (the carving moves every cluster's memory) minima x0.989-1.023
  (geomean 1.001), medians x0.987-1.024, with one benchmark outside noise (below); 0ddd3b2 minima
  x0.990-1.003, medians x0.974-1.003; bf18c6a (`sizeof(Cluster)` 2,192 -> 2,224 bytes) minima
  x0.986-1.009 (geomean 0.997), medians x0.961-1.015; the assemblies' three extractions and 06640ca,
  on the assemblies' benchmarks and two cluster controls, minima x0.989-1.013 (geomeans
  0.999-1.003). For example `BM_DamperTypical/0` 32.647 -> 32.554 us (9256e23), `BM_BridgeKey/0`
  121.917 -> 122.853 us (178a588), `TopChordFF/10/1` 3,882.7 -> 3,897.9 us (3626c20), minima. The
  suite against `bench/baseline.json` at each: 215 compared, none above +15%.
- *The one outside noise*: `BM_PianoScaleTwoAxisWired/230/48/1`, +2.1% to +2.5% in every round of
  four sessions after 9256e23 (23.9-24.1 -> 24.4-24.8 us). Probed: the same commit with a bound of 0
  by default (the same code layout) has the base's time, as has the base with its arena grown by the
  carving's size, touched or not; with an input log of 0 entries it stays slow. So it follows the
  job plan built in the carved memory, which the step never reads; the cause is not found.
- *One the A/B of 06640ca did not run* (round 2): `BM_DampedSubsteppedKey/84/4/3`, a damper commit
  on the six strings of a sub-stepped key (MIDI 84, K = 4: `set_engagement` staged, `lift_now`
  committing it), at control rate. Builder 3's A/B of the assemblies' commits ran a reduced list
  with `/84/4/1` in its place. Round 2's cumulative A/B (f53a70a against 73deb97; release, double;
  6 interleaved rounds, load1 3.2-6.9; read-tests 5.1's 23 rows) has it at 327 -> 341 ns (x1.042
  minima, x1.057 medians), slower in every round, the other 22 rows x0.990-1.032 (geomean 1.004).
  A bisect (f53a70a's binary, builder 3's and the head's, 6 rotated rounds) puts the step at
  06640ca: 326-330 ns before it, 344.8 ns at 06640ca (x1.052 minimum, x1.063 median), 343.0 at the
  head. About +17 ns per damper commit, report-only. The cause is not isolated: 06640ca adds
  `StringKey`'s job members after all the others and changes its `process()`, which this
  benchmark's mode never calls.
- *The job path at P = 1 against the serial step* (the plan: they must agree within noise, an excess
  reported with its cause before the merge). It does not agree:
  - clusters (42c6f64; strings ordered by host row, as A5 is to emit them): the typical scene x1.025
    (`SerialSync`) and x1.041 (`SpinWait`), the wired piano-scale cluster x1.030 and x1.056
    (minima). With the strings in the scenes' source order (a row's strings scattered through the
    run, so each row phase makes one kernel call per string, about 460 instead of one per run)
    x1.34-1.44, as read-schedule 5 foresaw;
  - assemblies (7d7e9e3): `StringKey` x1.090 / x1.171, `BridgeKey` x1.067 / x1.105, the chord x1.021
    / x1.029. An attribution probe puts most of it in the cluster's job path itself, S1's fixed cost
    per sample at one participant (four driver stages and three phases, each an indirect call, an
    indirect call per unit, a loop per piece): 38-42 ns a sample of the `StringKey`'s 40-44, 104-110
    of the `BridgeKey`'s 151-170, more of a key's 0.5-2.5 us sample than of a piano-scale cluster's
    20-30 us. `SpinWait`'s tickets, claims and counts add 40-100 ns a sample; the `BridgeKey`'s
    hooks 45-60 ns more, cause not isolated.
- 42de8c8 to dd4b4e2 change no step code and move no benchmark's memory (the scenes' participant
  bound stays 1 in the benchmarks' builders): no A/B.

**Adversarial round 1** (check-r1, at d5ef8cb, 2026-12-20; its notes `notes-check-r1.md`, its logs,
patches and Leg B records `check-r1/`). It found no defect in the job path's behaviour or exactness:
every serial statement the job copies matches `step()`'s (the folds' order, the X6 tail, the commit,
the tick), and its re-runs gave this entry's numbers: Leg A through the serial executors (per
precision 54 runs, 84,736 jobs, 215,424 samples, 0 differences) and the pool at P = 1-8 (0
differences), TSan at P = 1-8 (T21's pool cases, 216 runs, 0 reports; test_t21_rt and the mutants'
checks, 0 reports), the probe, RealtimeSanitizer, the mutant table (31 rows, every mutant caught
where expected, every control passing), the Cortex-M7 (PASS, 404 symbols, text 822,428 bytes) and
Leg B of the head against f53a70a (tests 558 in common, 0 digest differences; scenes 108 and renders
17, 0 differ). Its own mutants of job-only code (D1-D4, D6-D8, D10, D11, D16 and D18, the table in
its notes) are each caught somewhere; D5, in code both paths call, survived (the first finding). Its
findings, two code defects in the checks and three in the write-up, are fixed in one batch (the
fixer's notes `notes-fix-r1.md`; logs `logs/fixr1-*` and `fix-r1/`):

| Finding | Fix | Shown |
| --- | --- | --- |
| Code: Leg B cannot see the assemblies' outputs in double. Its mutant D5 (`BridgeKey`'s mic channels as g p + g y, not g (p + y)) changes 3,729 of 9,600 doubles of a struck key and 0 floats, and passed the scene digest (108 runs, 0 differ) | a977e4e: the scene digest hashes `Parts::observed` (the doubles `process()` hands its observer) as a digest of its own, `observed=`, where the tree's `process()` takes an observer (T21's `takes_observer`); digests.py compares it where both records carry it, lists it where one does, and fails a working tree that lost it | D5 against a977e4e: 4 of 108 scene runs differ (wired_key, both precisions and FP modes), the run digests equal and the observed ones not; localized to sample 3's `observed[0]` in double (one ulp) and sample 2's `observed[1]` in float (two); exit 1. The 108 run digests unchanged by the new scene digest (against round 1's records of d5ef8cb). Scenes against f53a70a (no observer: the library compiles there): 0 differ, 48 observed digests in the working tree only, exit 0; against d5ef8cb: 48 compared, 0 differ |
| Code: Leg B's determinism check fails on noise, so run.sh exited 1 on every run whose base had the timing-dependent tests (the threaded binding fuzz: 146,332 or 248,648 kernel passes; M6a's exit status 42 or 3) | 9c45f9b: a Catch2 tag, [timing-dependent], becomes the test's ctest label (ADD_TAGS_AS_LABELS); digests.py compares a labelled test's exit status alone, an expected failure's (WILL_FAIL) as failed or passed, and run.sh's determinism check takes the labels from the working tree's records. 92a2c32: T21's probe and RealtimeSanitizer cases tagged too (the whole Leg B of a977e4e found the probe's work timing-dependent: the first with a base that has it) | The whole Leg B of 92a2c32 against a977e4e, a base with every timing-dependent test (T21's two unlabelled there): tests 647 in common per precision, 0 differences in the base's determinism check and against the working tree, 6 compared by exit status alone (the probe's kernel passes 16,969,216 and 16,934,400 in the base's two double runs); scenes 108 (48 observed digests compared) and renders 17, 0 differ; exit 0 |
| Write-up: "each its own commit with 0 scene and render differences" offered as the proof of both extractions | The extraction paragraph above: proof for `boundary_audit`; review for the assemblies' outputs in double | - |
| Write-up: test_cluster_job.cpp's unprepared case cannot fail without the audit's zeroing (D10, `audit_ = ClusterAudit{}` removed from `job_start`, passes it) | e0f1ccc: the twins step audited up to the failing tick, the audit required non-zero there | D10 now fails the case in both precisions at job 0 (`last_audit().dissipated` 1.573e-5 J where `step()` leaves 0, and the records differ); the real header passes it (576 assertions) |
| Write-up: "Leg A sees every change to job-only code at every P" | Level 0 above and test_t21.cpp's header name the three configurations no scene of T21's library takes, and the tests that carry them | - |

**Re-run for the fixes** (one heavy command at a time under the shared lock, the machine loaded by
P3.5's workflow, load1 3-18):
- ctest (dev) and pytest before each commit: 649/649 each time (one skip by design), 124-135 s;
  pytest 636, 639, 642 and 642 passed (2 skipped).
- The whole Leg B of a977e4e against d5ef8cb (19:47-20:18): tests 647 in common per precision. The
  base against itself: 0 differences but the probe case's (both precisions), the four labelled
  tests compared by exit status. The base against the working tree: 4 differences per precision,
  the probe case's and the two test changes' (the unprepared case in both precisions, and the scene
  digest's self-test), which d5ef8cb's sources, built in the working tree's digest build, reproduce
  to the bit (72468 2dd49b9bf456f21c and 72468 bee7f10ee95c0b84; 32895944 e2a3bb0c5332aab5;
  `fix-r1/legb-explain/`). Scenes 108, 0 differ, 48 observed digests compared; renders 17, 0 differ.
  Exit 1, on the probe case, which 92a2c32 labels.
- The whole Leg B of 92a2c32 against a977e4e (21:40-22:11), a base with every timing-dependent
  test, T21's two unlabelled there: tests 647 in common per precision, 0 differences, the base
  against itself and against the working tree, 6 tests compared by exit status alone each time (the
  probe's kernel passes 16,969,216 and 16,934,400 in the base's two double runs); scenes 108, 0
  differ, 48 observed digests compared; renders 17, 0 differ. Exit 0: run.sh's status reads Leg B's
  0 differences.
- ThreadSanitizer at P = 1-8 (Homebrew LLVM, -Werror, 21:21-21:40): T21's pool cases, 216 runs
  (112 in double, 104 in float; 189 threaded, each with a worker in a job; 708,110 worker units), 0
  differences; test_t21_rt (the probe, RealtimeSanitizer's case, the elastic controls at P = 2-8,
  misuse), test_t21_mutants' threaded checks, test_cluster_plan's four threaded cases,
  test_cluster_job's threaded case and its unprepared case, test_assembly_process's threaded case:
  all pass, 0 reports. The tsan preset lists its 63 tests, the six timing-dependent ones among them.
- The scene digest built with GCC 16: 0 warnings.
- No A/B: the fixes change no step code and move no memory. The mutant table was not run again: no
  mutant's form changed (D5 and D10 are round 1's patches, run against the fixes as above).

**Adversarial round 2** (check-r2, at 73deb97, 2026-12-20; its notes `notes-check-r2.md`, its logs,
patches, probes and Leg B records `check-r2/`). The core was unchanged since round 1. It found no
defect in the job path's behaviour or exactness, and its re-runs gave this entry's numbers again:
dev with 0 warnings and ctest passing; Leg A's pool at P = 1-8 (double 14 runs and 729,591 worker
units, float 13 and 602,581), 0 differences; TSan at P = 1-8 (T21's pool cases 216 runs and 705,881
worker units, 0 differences; test_t21_rt, the mutants' checks and the job tests' threaded cases), 0
reports; the probe; RealtimeSanitizer at P = 1, 2 and 4; the mutant table, 31 rows, exit 0. New
evidence: the extractions' doubles (above). Of its own mutants (E1-E12, the table in its notes) E2,
E4, E8, E9b and E10 are caught; E5 and E12 are equivalent while the cluster is prepared (no row
changes class), E6 always (the job plan's init quiesces before the words change); E9 changes bits
only at a catch sample (Leg B saw none); and E1, E3, E7 and E7b survived every check with a real
effect, each shown by a probe of its own. Its findings, four code defects in the checks and two in the
write-up, are fixed in one batch (the fixer's notes `notes-fix-r2.md`; logs `logs/fixr2-*` and
`fix-r2/`):

| Finding | Fix | Shown |
| --- | --- | --- |
| Code: no check stepped a row whose scattered e_S is non-zero and whose strings chain onto it (`PlanScene`'s junctions sat on rows with no string). E1 (a row's reactions chained from +0, e_S added after them) passed every check; its probe had 149 of 150 jobs differ in double | a5a3372: `PlanScene`'s third junction, a spring-damper from the plate to board p0 (the row of strings 0, 1 and 3); the lockstep requires it loaded at the start of more than half the jobs (every job but the first) | E1 passes 73deb97's test_cluster_job (12 non-threaded cases); a5a3372's fails 8 of 12 (`PlanScene`'s lockstep, the hooks, the staged inputs, the unprepared case; both precisions: the lockstep in float at sample 1, `cluster0.bank_row.effort[0]`, in double at sample 6, `cluster0.delta[5]`), and 7 of test_cluster_plan's 28 |
| Code: no check took a host Newton failure in a sample with sub-stepped groups, where the job's copy of `step()`'s failure count (`job_failures0_`) is read. E3 (the copy taken after the first solve) passed every check; its probe had 299 of 300 calls differ | 43f64d8: the chord lockstep builds the chord failing too (key 84 with one string, the host's scalar solve capped at one iteration), through the serial executors and the pool; it requires a sample whose host failed and was solved again for a pass (149 host failures, 96 such samples) | E3 passes 73deb97's test_cluster_job; 43f64d8's chord case fails in both precisions at its first job (sample 4: `counter.newton_failures` 3 in the reference, 6 in the job) |
| Code: nothing checked the assemblies' early unbind in `init()`. E7 (`StringKey`'s removed) and E7b (`BridgeKey`'s and `KeyChord`'s) passed every check, each leaving a binding after a failed `init()`; the quiesce case only counted calls, which the cluster's own `init()` makes after the parts are carved | 73d0735: `LoneExecutor` records a watched arena's used bytes at each quiesce; the quiesce case requires `init()`'s first quiesce with 0 bytes used, for `StringKey` and both overloads of the other two; the binding case requires no binding after an `init()` into 256 bytes (out_of_memory), each assembly and overload | Both pass 73deb97's tests; against 73d0735's, E7 fails both cases at `StringKey` (its first quiesce with 20,224 or 34,048 bytes carved; still bound after the failed `init()`), E7b at `BridgeKey`'s stand-in overload (203,008-286,400 bytes) and `KeyChord`'s two; `BridgeKey`'s description overload, whose unbind E7b keeps, passes |
| Code: test_cluster_plan's straggler case failed at random under load (200 jobs with no worker held), and `digests.py ctest` ran it beside seven other tests: the round's whole Leg B exited 1 on it | c65e865: the case waits for a hold up to 30 s a round (a round with none still fails); 30b6a1e: `digests.py ctest` runs the `RUN_SERIAL` tests alone after the parallel batch, as ctest does | 16 copies at once, 3 rounds each, the binaries interleaved: the old loop failed 4, 3 and 5 of 16 copies ("3 > 3"), the new 0 of 16 (up to 445 jobs before a hold); test_level0.py's new case failed on the old digests.py (the serial test overlapping another) and passes; Leg B's test digests at 30b6a1e (below): six runs, the case passing in each, exit 0 |
| Write-up: the list of job paths no T21 scene takes was incomplete, and for a solver port on a host bank the smoke tests did not show E1 | Level 0 above and test_t21.cpp's header (a5a3372, 43f64d8) name five paths and the tests that show each; E1 and E3 are caught there now | - |
| Write-up: the benchmarks omitted `BM_DampedSubsteppedKey/84/4/3`, beyond noise since 06640ca, whose A/B ran a reduced list | Benchmarks and the open questions report it (+17 ns per damper commit, report-only, cause not isolated), and this round's two readings of `BM_PianoScaleTwoAxisWired/230/48/1` | - |

**Re-run for round 2's fixes** (one heavy command at a time under the shared lock, the machine
loaded by P3.5's workflow, load1 3-15):
- ctest (dev) and pytest before each commit: 649/649 each time (one skip by design), 120-128 s, 0
  warnings; pytest 642, 642, 642, 642, 643 and 643 passed (2 skipped).
- E1, E3, E7 and E7b built into the dev test binaries against the tests before and after each fix,
  the headers untouched (`fix-r2/mutbuild.sh`: check-r2's patches applied to a scratch copy by
  `scripts/mutants/apply_patch.py`, first on the include path): the table above.
- ThreadSanitizer at P = 1-8 (Homebrew LLVM 23, -Werror, 0 warnings; 01:00-01:03): test_cluster_job,
  test_cluster_plan and test_assembly_process whole, every case: all pass, 0 reports. The job
  path's threaded case (`PlanScene`, the chord and the failing chord) had 7,599-36,524 worker units
  per P and precision, and the failing chord's host failed in a sample its groups' passes solved
  again at every P; the straggler case needed 1 job before each hold; the threaded binding fuzz 2-6
  straggler holds per seed.
- Leg B's test digests of the working tree at 30b6a1e against 30b6a1e (`scripts/level0/run.sh` with
  `LEVEL0_SCENES=0 LEVEL0_RENDERS=0`, -j 8, 01:06-01:35: no core line changed, and the scene and
  render digests run no test; the round's digests.py): 647 tests per precision in each of the six
  runs, the 50 `RUN_SERIAL` ones alone after the batch (94-95 s of each run's 915-927 test
  seconds); the base against itself and against the working tree 0 differences in both precisions,
  6 tests compared by exit status alone; the straggler case passed in all six runs; exit 0
  (`fix-r2/legb-null-30b6a1e.log`, records in `fix-r2/legb-null-30b6a1e-out/`).
- No A/B: the fixes change no step code and move no memory. T21 and the mutant table were not run
  again: no T21 code and no mutant's form changed (test_t21.cpp's header is a comment).

**Adversarial round 3** (check-r3, at 3e4f6cb, 2026-12-21; its notes `notes-check-r3.md`, its logs,
scripts, patches, probes, Leg B records and A/B files `check-r3/`). The core was unchanged since
round 1 (`git diff d5ef8cb 3e4f6cb -- core pools` is empty). It found no defect in the job path's
behaviour or exactness: S1 as built matches ADR-0003 4.3 with the plan's two departures, X6 matches
`apply_phase`'s steps 7-11 statement for statement, and the assemblies' serial loops differ from
f53a70a's only by the extractions and 06640ca's bound branch. Its re-runs gave this entry's numbers
again (the machine shared with P3.5's and P6.1's workflows, load1 2.6-12):
- dev, 0 warnings; ctest 649/649 in 134.7 s; pytest 643 passed. GCC 16 (-Werror), the float
  preset (-Werror) and ASan+UBSan on the three suites round 2 changed: 0 warnings, all pass, 0 ASan
  reports.
- Leg A through the test pool (dev, P = 1-8): double 14 runs and 713,767 worker units, float 13 and
  594,186, 0 differences. TSan (LLVM 23, -Werror, P = 1-8): T21's pool cases 216 runs (189 threaded,
  each with a worker in a job; 706,566 worker units), 0 differences; test_t21_rt, the mutants'
  checks and the three job suites whole pass; 0 reports.
- The mutant table (31 rows, exit 0), RealtimeSanitizer (the typical cut and the wired key at P =
  1, 2 and 4, 120 blocks each, no report) and the probe (every participant in all 48 regions,
  workers in 144 jobs, 0 allocations, at most one wake per block, the windows' 0 system calls,
  faults only in a first instance's block 0: 14 and 1).
- Leg B per commit, the head's scene digest built against each of the 13 trees from f53a70a and
  against round 2's instrumented f53a70a: every commit against its parent 108 runs, 0 differ, the
  observed doubles compared where both sides have them (12, 44, 48, 48), 0 differ; 3626c20,
  da97baa, 178a588, 06640ca and 3e4f6cb against the instrumented base (12, 44, 48, 48 and 48
  observed digests), 0 differ. The whole Leg B of 3e4f6cb against f53a70a: tests 558 in common per
  precision, the base against itself 0 differences, against the working tree only
  `scene_digest_self_test` (a977e4e's intended change, the digest round 2 recorded), the 89 added
  tests passing; scenes 108 and renders 17, 0 differ; exit 1 on the self-test alone, as round 2's.
- Benchmarks (report-only, release, double, 6 interleaved rounds, load1 2.6-9.0): the cumulative A/B
  against f53a70a on read-tests 5.1's 23 rows, minima x0.988-1.040 (geomean 1.004), medians
  x0.986-1.050; `BM_DampedSubsteppedKey/84/4/3` 327 -> 340 ns (x1.040 minima, x1.050 medians) and
  `BM_PianoScaleTwoAxisWired/230/48/1` 23.921 -> 24.357 us (x1.018, x1.038), each slower in all six
  rounds (the open questions). The job path at P = 1 against `step()` (minima, `SerialSync` /
  `SpinWait`): row order typical x1.024 / x1.040 and wired x1.030 / x1.057, source order x1.354 /
  x1.373 and x1.423 / x1.439, `StringKey` x1.073 / x1.161, `BridgeKey` x1.073 / x1.107, the chord
  x1.025 / x1.028: the readings above, within a point or two.

Of its own mutants (F1-F18c, the table in its notes) F4, F5, F9 and F11 are caught; F18b
(`BridgeKey`'s hooks keeping the first call's `Call`) only by a crash of test_assembly_process (a
dangling stack telemetry); F2 (the tick after the hooks) only by T21's tick counter; F12 (the
assemblies' destructors without their quiesce) survives with no effect; and F1, F18a and F18c
survived every check with a real effect, each shown by a probe (`check-r3/dmut/probes/`). Its
findings, two code defects in the checks and three in the write-up, are fixed in one batch (the
fixer's notes `notes-fix-r3.md`; logs `logs/fixr3-*` and `fix-r3/`):

| Finding | Fix | Shown |
| --- | --- | --- |
| Code: no check put several solver ports on one bank port, where X3 adds the solve's efforts into the row in port order (with three non-zero ones the order is the sum's rounding). F1 (the scatter from the last port to the first) passed every check; its probe (`PlanScene`'s spring-dampers each on a solver port of their own on the plate) failed 8 of 12 cases | 189c153: `PlanScene`'s rigid junction keeps its plate port, the two spring-dampers each take a `bank_port(2, 0)` of their own (three solver ports on the plate's one port); the lockstep requires all three loaded at the start of more than half the jobs (every job but the first) | F1 passes 3e4f6cb's test_cluster_job (12 non-threaded cases, 110,530 assertions; the threaded case at P = 2-8) and test_cluster_plan (28 non-threaded cases); 189c153's test_cluster_job fails 8 of 12 (the PlanScene lockstep, the staged inputs, the hooks, the unprepared case, both precisions; sample 3: in double `cluster0.f_end[4]`, 3 ulps, in float the plate's row `cluster0.bank_row.effort[8]`, 4 ulps) and the threaded case, its test_cluster_plan 5 of 28 |
| Code: no check gave a bound assembly new buffers on a later call (every check reused its call buffers and observer), so F18a (`StringKey`'s hooks keeping the first call's out, telemetry and observer) and F18c (`KeyChord`'s keeping the first out) passed every check; their probe (calls of 48 into out + k) had 2,400 of 2,400 outputs differ | 4352108: the job lockstep writes each call from its first sample of buffers as long as the run (the telemetry offset alike, from one of two structs in turn), hands on one of each twin's two observers or none in turn, gives an observed fifth call no output buffer and every seventh no telemetry, and compares every sample written so far and that an observer not handed on saw nothing | Against 3e4f6cb's test (152,178 assertions; threaded 21,836) F18a and F18c pass and F18b crashes (exit 139); against 4352108's, F18a fails at the `StringKey`'s second call (sample 11: the observer not handed on saw it), F18c at the chord's (sample 85: the outputs), F18b four cases by their bits and no crash, each in both precisions; F18a and F18c fail the threaded case too |
| Write-up: test_cluster_job's hooks case claimed the hooks run after the tick, and noted only the clock and the energy; F2 (the tick after the hooks) passed it | 3ee0142: the hooks note the sleep tick's count (`ClusterTestAccess::tick`), compared with the reference's before and after each step; the claim leaves the sub-stepped keys' commit to T21's Leg A, which catches M12a | F2 passes 4352108's test_cluster_job (110,542 assertions) and fails 3ee0142's hooks case in both precisions (after_tail at sample 0 sees the count 0, the reference 1) |
| Write-up: test_cluster_plan's assemblies' quiesce case claimed their destructors quiesce "before anything of them goes", shown by a count the cluster's own job plan raises too (F12 passed, with no effect) | 2ca58f4, comments only: their destruction quiesces the executor; the count cannot show the order, and by rt/job.hpp's rule R1 no straggler reads an assembly's members, so no test here could | `scripts/docs_check.py --staged`: OK |
| Write-up: Level 0 and test_t21.cpp's header said Leg A sees job-only changes on the paths T21's scenes take, which F18a and F18c (on such a path) belie, and the uncovered paths lacked F1's | Level 0 above and test_t21.cpp's header (189c153, 4352108): the call buffers' exception and six paths no scene takes | - |

**Re-run for round 3's fixes** (one heavy command at a time under the shared lock, the machine
shared with the other workflows, load1 3.6-9.2):
- ctest (dev) and pytest before each commit: 649/649 each time (one skip by design), 124-125 s, 0
  warnings; pytest 643 passed (2 skipped) each time.
- F1, F2 and F18a-c built into the dev test binaries against the tests before and after each fix,
  the headers untouched (`fix-r3/mutbuild.sh`: check-r3's patches applied to a scratch copy by
  `scripts/mutants/apply_patch.py`, first on the include path): the table above. Like round 2's E1,
  E3, E7 and E7b, they are not in `scripts/mutants/`; their runs are `fix-r3/mut/`.
- ThreadSanitizer at P = 1-8 (Homebrew LLVM 23, -Werror, 0 warnings; 04:56-04:59): test_cluster_job
  (178,616 assertions), test_cluster_plan (52,826) and test_assembly_process (206,072) whole: all
  pass, 0 reports. The job path's threaded case had 7,809-36,950 worker units per P and precision,
  the assemblies' 2,415-15,457.
- GCC 16 (-Werror), the float preset and ASan+UBSan (Debug), the three suites built and run whole
  (05:00-05:08): 0 warnings, all pass, 0 ASan or UBSan reports.
- Not run again: Leg B (no core line changed: `git diff 3e4f6cb HEAD -- core pools` is empty), T21
  beyond ctest's quick check (no T21 code changed: test_t21.cpp's header is a comment), the mutant
  table (no mutant's form changed) and the A/B (no step code or memory moved).

**CI's first run** (PR #19, at 3ef3453 with `main` merged in, 2026-12-21). It failed in three ways,
all fixed in one commit:
- *macOS 15's Xcode did not compile the job path* (Apple clang 17, LLVM 19: build-test macos-arm64,
  plugins macos, python macos-15). `-Wfunction-effects` rejected `ClusterPlan::spec`'s `fns[k]`:
  "attribute 'nonblocking' should not be added via type conversion".
  - The cause: LLVM 19 drops the attribute from the elements of an array of nonblocking function
    pointers reached through a reference or a decayed pointer, and from a class template's member
    array.
  - Reproduced on Compiler Explorer with minimal copies of both forms: clang 19.1.0 fails, and
    20.1.0, 21.1.0 and Apple clang 21 here accept them.
  - The fix: `spec` takes `std::span<const rt::UnitFn, kJobPhases>`, and the cluster's driver per
    Audit is two members, `job_drive_` and `job_drive_audited_`, instead of an array of two.
- *GCC on x86-64 gave one audit value another sign of zero* (GCC 14, build-test linux-gcc: 20 tests,
  and T21's serial executors on proxy_8, its variants and wired_key).
  - The value is the audit's least contact work, `contact_actual_dissipated_min`: -0 from step() and
    +0 from the job path's tail, or the reverse, in scenes with two or more host contacts. T21 found
    94 samples of 4,800 differing, one value each; every other value matched.
  - Both paths compute the same `std::fmin(least, w)`. std::fmin leaves the sign of two zeros to the
    implementation, and GCC calls glibc's fmin there, which picks between two zeros by their order.
    Why GCC handed the two copies their operands differently is not confirmed: a minimal copy on
    Compiler Explorer keeps the source's order.
  - The fix: `pm::min_num` (`fp.hpp`) decides the sign in the source. It returns -0 if either value
    is -0 (IEEE 754-2019's minimumNumber, AArch64's FMINNM), else std::fmin. It is symmetric, so no
    reordering of its operands changes a bit, and arm64's results are std::fmin's.
  - It replaces std::fmin at the least contact work's five sites: step(), the job path's tail, and
    A6's three. `test_simd.cpp`'s new case checks it on every pair of signed zeros, ones, subnormals,
    infinities and a NaN, in both orders, in float and double.
- *T21's pool case failed its coverage checks on CI's 4-vCPU runners* (linux-clang, linux-gcc,
  float, rtsan). Every bit matched.
  - Its elastic draws come at P = 7, 6 and 5, above the cores, where a spinning policy runs
    ParkWait. So no run had a straggler or a late entry.
  - The fix: the first elastic draw (r = 2) runs at the cores. Every P of 1-8 still runs (P = 7 also
    at r = 10).
- *The sanitizers job* did not fail a test: its runner was shut down during the build (exit 143).
  - It happened again at 3bf44dc, 4.5 minutes in. Both times ninja was compiling the test files,
    eight at once (the asan build preset's jobs).
  - Under ASan P3.3's largest tests take 2.0-3.3 GiB each to compile (measured here with LLVM 23:
    `test_t21.cpp` 3.33 GiB, `test_cluster_job.cpp` 2.92, `test_assembly_process.cpp` 2.72,
    `test_cluster_plan.cpp` 2.53). So eight at once can pass the runner's 16 GB, and a runner out of
    memory is shut down.
  - The fix: CI's sanitizers job now builds with four jobs (`cmake --build --preset asan -j 4`), as
    fast on its 4 vCPUs. Local builds keep the preset's eight.

**Checks for the fixes**:
- The mutant patches M1, M2, M11, M12a and M15 are regenerated for the moved lines
  (`apply_patch.py` takes no offset). Only their hunks' line numbers changed, plus M1's one `}` now as
  context; each gives the same mutated files.
- dev build, 0 warnings. ctest 657 tests (656 passed, 1 skipped: the debug-only test), 132 s. pytest
  643 passed, 2 skipped.
- T21's two pool cases with `cores()` capped at 4 and at 3 (a temporary edit of `test_pool.hpp`, not
  committed) pass:

  | cap | straggler holds (double / float) | late entries (double / float) |
  | --- | --- | --- |
  | 4 | 32 / 14 | 359 / 105 |
  | 3 | 17 / 4 | 235 / 73 |

- Leg B against 3ef3453 (scenes, quick; no test digests or renders): 108 common keys, 0 differ, 0 in
  zero signs only; the 48 observed doubles all compared. So min_num changes no bit on arm64, audits
  included (the scenes are audited on odd samples).
- Benchmarks before and after (release, double, BM_Job*, 6 interleaved rounds, load1 4-9, the
  machine not quiet): minima x0.972-1.026 (geomean 1.000), medians x0.973-1.034 (geomean 1.003).
  For example `BM_JobTypical/0/0` went from 32.699 to 32.778 us and `BM_JobBridgeKey/0` from
  122.125 to 122.066 us (minima). The audit's minimum runs only in audited steps.

**CI at 5279a3f** (PR #19, with P6.1 merged in, 2026-12-21). One job failed, build-test macos-arm64,
in one check of P6.1's fork case (`test_block_pool.cpp`): on `BlockPool<SpinWait>` at P = 3, after the
fork with a worker held inside fn, not every worker joined one of the 400 blocks that followed. Every
job's bits matched the twin's and every child's checks passed.
- The cause: the bound was a count of blocks, run back to back. At P = 3 on the 3-vCPU runner the
  caller and its two workers want every core, so a worker off its core (woken from a park, or
  preempted) can wait out a scheduler's time slice while the caller runs the blocks alone. The case
  ran alone in ctest (RUN_SERIAL); the whole case, its 400 blocks, both pools and six forks, took
  0.14 s.
- Reproduced here at P = 3 (`PM_P3_MAX_P=3`) with copies of the case run at once on the 12 cores:
  the count failed 42 of 850 runs (6, 8, 8 and 12 copies), in all three forks and both pools.
- The fix: after a fork the parent runs at least twenty blocks, and then more until every worker has
  joined one or `kJoinBoundS` (2 s, x `kSlow`) has passed, as the file's other join bounds do. A
  failure now prints the blocks run and each worker's joins since the fork. Under the same load: 0
  failures in 700 runs (8, 8 and 12 copies).
- Checks: dev build, 0 warnings; ctest 693 tests (692 passed, 1 skipped), 141 s; pytest 659 passed, 2
  skipped. No mutant patch moved (the W patches are of `block_pool.hpp`).

**CI on PR #21** (the ASan job split across two runners, after P3.3 merged; 2026-12-21). Shard 1
failed one check of T21's library pool case, in float under ASan: `CHECK(cov.straggles > 0)`, no
straggler hold in the case. Every run's bits matched.
- The cause: under a sanitizer the runs are the TSan cut, and on CI's 4 vCPUs the case's one elastic
  run is at P = 4 (its first elastic draw, at the cores; the others run ParkWait above them), a scene
  of 20-odd jobs. Its three workers make about 26 first claims there, and at all_controls' 3% per
  worker and job none straggles about one time in two (0.97^26). Locally the same run is at P = 7,
  with more chances, so it had not failed here. The single runner's run on PR #19 passed by chance.
- Reproduced here under ASan with `cores()` capped at 4 (a temporary edit of `test_pool.hpp`, not
  committed): 1, 1 and 0 holds in three float runs, the third failing the check; double 10.
- The fix (`test_t21.cpp`, `pool_candidate`): under a sanitizer the elastic run's workers straggle
  at half their jobs (`CandidateSpec::straggle` 0.5), the other half under the other controls. The
  same capped runs: 13, 11 and 17 holds in float (none only if all 26 draws miss, 2^-26), 186 in
  double; workers still ran about 36,500 units in the float case, as before. Builds without a
  sanitizer keep all_controls' 3% at the quick length, where their elastic runs are long.
- Checks: dev build, 0 warnings; ctest 693 tests (692 passed, 1 skipped), 145 s; pytest 659 passed, 2
  skipped.

**Open questions and what to watch:**
- *Signs of zero from std::fmin and std::fmax elsewhere* (CI's first run, above). The contact
  forces' clamps `std::fmax(0.0, x)` can see x = -0, at six sites in `cluster.hpp`: the solve, the
  freeze and the warm start. CI's GCC run showed no difference there, but the sign of their zero is
  the compiler's to pick. If one shows, a max_num (+0 above -0) beside min_num fixes it the same way.
  The other fmin and fmax calls in the cluster's step take values that cannot be zeros of both signs,
  or only feed a comparison.
- *The job path at P = 1 is 2-17% slower than the serial step* (above): beyond noise, against the
  plan's "within noise". After P1.2 the job is the serial step, so this wants a look then: fewer
  indirect calls per sample, or a fused P = 1 path. Row order matters most (x1.34-1.44 without it):
  until A5 emits it, a scene's strings should be added by host row.
- *`BM_PianoScaleTwoAxisWired/230/48/1`'s +2.1-2.5%* after the carving (9256e23): cause not found;
  to be measured again in the quiet session P3's threaded cost needs. Round 1's session, with
  builder 1's own binaries interleaved, measured x1.003 (minima) and x0.999 (medians); round 2's
  A/B session x1.028 (minima; 23.808 -> 24.477 us, f53a70a against 73deb97) but its bisect session
  x1.000-1.004 for all seven binaries, the head's included: not reproducible across sessions. Round
  3's A/B session (f53a70a against 3e4f6cb) x1.018 (minima; 23.921 -> 24.357 us) and x1.038
  (medians), slower in all six rounds.
- *`BM_DampedSubsteppedKey/84/4/3`'s +17 ns per damper commit* since 06640ca (Benchmarks, round
  2), report-only, cause not isolated: in the quiet session, run 06640ca's A/B on the plan's full
  list (read-tests 5.1's 23 rows), which builder 3's reduced list missed. Round 3's A/B session
  read it again: 327 -> 340 ns (x1.040 minima, x1.050 medians), slower in all six rounds.
- *The assemblies' extractions' doubles* (3626c20, da97baa, 178a588): no Leg B could compare them,
  since each base had no observer; round 2 showed them with an instrumented base (above). From
  a977e4e on, every Leg B whose base has an assembly's observer compares its doubles. `KeyChord`'s
  per-sample balance error stays visible to Leg B only through its running maximum; exposing it
  would want a core accessor or a place among the observed doubles.
- *Six of the job path's configurations are outside T21's library, and its candidates never vary
  what a call hands an assembly* (Level 0, above): a scene with efforts staged on a sub-stepped key
  (or its fast cluster), one with a junction port on a host bank (one on a row of strings among
  them, and several on one bank port), and one whose host solve fails while sub-stepped groups run
  would bring them into Leg A, and an unprepared sample with them; P3.4 (A6's group units) and
  P3.6 (T21 at the exit) are where they would land. Until then the smoke tests carry them,
  `PlanScene` and the failing chord since round 2, the plate's three solver ports since round 3.
  T21's assembly candidates could hand their calls new buffers and observers as
  test_assembly_process.cpp's job lockstep does since round 3 (its scenes' `begin_call()` returns
  one set of call buffers).
- *D5 as a mutant of the table*: check-r1's D5 (`check-r1/dmut/D5.patch`) is the third mutant of
  code both paths call, beside M18 and M19, and the one Leg B's observed digest exists for; it is
  not in `scripts/mutants/` (its Leg B run is round 1's evidence, `fix-r1/legb-d5-vs-a977e4e.log`).
  Neither are rounds 2 and 3's mutants of the checks (E1, E3, E7, E7b; F1, F2, F18a-c): their runs
  against the tests before and after each fix are `fix-r2/mut/` and `fix-r3/mut/`.
- *A refused job's fallback and the staged inputs* (round 1's API observation, not a defect): when
  a refused job makes an assembly's `process()` step the rest serially, inputs staged through
  `KeyChord::cluster()` stay in the cluster's log and a later job replays them.
- *The input log's default* (above, "Departures"): 354 KB for the piano-scale cluster. If the plan
  meant host rows, it is 32 x 32 entries.
- *LPT's cost estimates are guesses* (a string costs modes + 16 in R1 though a fused string's plain
  free pass does no mode work; a host bank modes x (ports + 1)): unmeasured until P3.6 and P4.
- *The M7's text grew by 251 KB* with the job path instantiated (both Audits). A size budget for the
  M7 may want the job path only where it is used, or one Audit.
- *T21's threaded cases are smaller under AddressSanitizer* (9294cfc): the pool's cases run each
  scene in one precision, the elastic case P = 2 and the top, RealtimeSanitizer's case 24 blocks,
  and the mutants' threaded checks skip; and the pool's coverage asks for a worker in a job in half
  the threaded runs (ASan's Debug build had 21 of 23 on a loaded machine), not in every one.
- *T21's TSan cuts run each scene in one precision* (alternating with its index), at every P, to
  keep the tsan job's time: the races are the same code's in both. At P <= 4 here T21's three
  tsan-label binaries take 340, 100 and 68 s; CI's whole tsan job took 5.6 minutes on `main`'s last
  run (2026-12-20), of its 60.
- *T21's full length* (fuzz-full, `T21_leg_a_full_*`): at one seed its ten cases took 668 s here
  (release; the serial executors' eight about 540 s), so about 90 minutes of work with 8 seeds.
  fuzz-full now runs them as ten tests, four at once (the serial executors' cases beside T4, the
  pool's two alone), with a budget of 150 minutes (the job took 40 on `main`); not run with 8 seeds
  here.
- *M18 and M19's Leg B* ran on the scene digests alone (M18 106 of 108 runs differ, M19 36 of 108);
  the plan expects M19 in the kernel digest too (the board's modes), not run here.
- *Not run here:* CI's Linux jobs (the probe's per-thread system calls and faults on the job path,
  clang 18's TSan, clang 20's RealtimeSanitizer, libstdc++), the 3-vCPU macOS runner (the probe at P
  = 2 and 3), and the M7's Ubuntu GCC 13.2. CI's first run (above) ran the Linux jobs: tsan and
  embedded-m7 passed, and the others failed only as above. The 3-vCPU macOS runner did not get past
  the build there (fixed above), so its tests wait for the next run.
- *The probe's first instance* faulted in block 0 (the job code's first execution): reported, not
  judged, as in P3.2.
- Renders: none (P3.3 adds no sound).

### P3.4: the board's L0 units, A6's group units, the trailing output unit (ADR-0003 4.3, 4.6, 4.9; P3's plan) — on `m3/p3-4` (PR #27)

On `m3/p3-4`, cut from `main` at 299d4e5 and with `main` up to 33628ff merged since, P6.2 and P6.3 in it
(the plan, `artifacts/m3/p3/P3-plan.md`, its P3.4; question 29 decided it, its question 3 how it is
checked, its question 4 the ADR note this step carries). Tier: adversarial, at most three rounds. The
commits, each with its details and numbers in its message:
- 5c69d62: ADR-0003 4.3's schedule note (question 4 and follow-up B, as you approved them on 2026-12-18
  and 2026-12-19), with pointers from 2.2, 4.6, 4.8, 7.1, 9.2 and 15.4;
- 892946d: `ModalBank`'s generic range form, a board's step in units;
- 8c3c640: the cluster's job splits a board's passes into mode and port ranges;
- 892738b: T21's scenes with a split board, and a large board;
- 4bd8f0d: A6's begin, passes and commit as per-group bodies (an extraction);
- 0a1a36c: A6's groups as units of the job;
- f19613d: the output path on given rows (an extraction);
- 2de0621: the trailing output unit;
- ff0bb57: the mutants M10, M17, M20 and M21, and the job tests' scenes for paths nothing took;
- 1ec1760: round 1's fixes (below), the assemblies' `board_ranges` among them;
- ea2142e: round 2's fixes (below);
- 07dfe59: round 3's fixes (below);
- f2ca87c: const hooks and observers in round 3's name lookup, and a test's row, as CI's compilers asked;
- this entry.

**What:**
- *The board's ranges* (4.3's L0). `ModalBank`'s generic path (more than four ports) gains its passes over
  mode ranges and port ranges (`free_modes_generic`, `free_ports_generic`, `apply_ranges_begin`,
  `apply_modes_generic`, `apply_ports_generic`); the serial passes are untouched.
  `Cluster::set_bank_ranges(bank, m, p)` asks for a host bank's split, which the next `prepare()` cuts
  into min(m, modes) mode ranges and min(p, ports) port ranges; by default no board is split, and
  `KeyChord`'s and `BridgeKey`'s specs may ask for a split (`board_ranges`, 1 x 1 by default). A split
  bank opens three phases more per plain sample: its mode ranges join R1, then R1b (its ports' free
  flows); in B4 the driver keeps the solved efforts, then B4a (modes) and B4b (ports). An audited job runs
  the apply whole, since its dissipation is one chain in mode order.
- *A6's groups as units* (4.6, the note's item (a)). `substep_begin`, the passes and `substep_commit`
  became per-group bodies, which `step()` still calls in order; a commit writes its audit terms into the
  group's own `SubstepBooks`, added in group order. In a job, G0 runs the begins, a phase per pass the
  marked groups' runs (the decisions before it, serial on the driver, in group order), G6 the commits,
  whose books the driver folds: one Newton failure a sample at most.
- *The trailing output unit* (4.9). `Capacity::trailing_units` puts a unit of the protocol's trailing kind
  in a cluster's plan; hooks with `trail(sample)` run it, and participant 0 calls their
  `after_job(samples)` once the job's last trail is done. A `BridgeKey` whose participant bound is above 1
  uses it: at each sample's end the driver copies what the outputs read (the board's mode velocities, the
  elements' drives, the volume velocity, the audit) into a ring of one job's samples; the unit runs the
  FDN's drive and step, the mics and the casts on the copies, in sample order, behind the driver;
  participant 0 makes the combined balance after the job. No latency: the call returns when both are done.
  An observer may have `stepped(k, audited)`, once a sample's step and catch are done; where the outputs
  trail, its `end_sample` follows the whole job.
- *The plan* (`job_plan.hpp`): the phase kinds (nine, `JobPhase`) apart from the unit tables (six,
  `JobTable`), a preference map per table and cap, a role per bank, a place per group. The job's driver is
  a step machine (`JobStep`), since the phases a sample opens (three with strings alone, twelve at most)
  depend on the plan, the job's Audit and the passes.
- *T21*: four scenes at the library's end, `typical_ranges` (4 x 4, with `typical_efforts`' inputs),
  `wired_ranges` (5 x 7, port ranges holding several elements), `large_bank` (3,433 modes, 32 ports, split
  8x8, 3x5, 32x1 or 1x32 by the seed) and `shared_keys_ranges` (3 x 5, beside four sub-stepped groups:
  A5's shape). Its records know when a quantity can be read (`Part`): where the outputs trail, the state
  is compared as each sample steps, the outputs per sample after the job, and what trails (what the
  records hold of the FDN and the high-pass, their outputs, audits and energies; the mics' carry; the
  balance's running values) at each job's last sample.
- *Four defects older than this step*, which the rounds found (below): a `BridgeKey` initialized again
  without its FDN stepped the last one; an effort staged for a sub-stepped group outlived the group's
  release; a capacity's scratch wrapped on a 32-bit `std::size_t`; an assembly that is not `ready()` still
  used what its last `init()` had left.
- *Departures from the plan's text, and from ADR-0003's*, for code review: the ranges' count is asked per
  bank (`set_bank_ranges`), `Capacity` giving the room only (the plan: a `Capacity` field); the groups'
  phases open for two groups or more, a pass's for two marked ones and four times a sample at most, and
  one group alone runs on the driver by the same calls (the plan: every group a unit of every pass, "an
  unmarked one completes at once", and the schedule note's (a) and (b) with it); a `BridgeKey`'s outputs
  trail only at a bound above 1, where another participant can run them; the driver, not the board's
  phase-1 items, copies the mode velocities, into a ring of one job, not one block (4.9's text). The
  schedule note says `min_num` where the approved text said `fmin`: PR #19 replaced it in the code.

**Level 0.** Leg A (`t21/test_t21.cpp`) steps every scene of the library through the job path in lockstep
with today's serial step; Leg B (`scripts/level0/run.sh`) compares each commit that changes a core line
with its parent. The serial path's own lines change in the two extractions (4bd8f0d, f19613d); 2de0621
adds the observer's `stepped` to the three `process()` loops (nothing without an observer), and ea2142e a
`ready()` check at the head of `KeyChord::process()`.

| Check | Result |
| --- | --- |
| Leg B's scenes, the head's library on both cores: 8c3c640 against 5c69d62 (892946d in it), then 4bd8f0d, 0a1a36c, f19613d, 2de0621 and 1ec1760, ea2142e and 07dfe59 (the rounds' fixes) each against its parent | each 120 scene runs (30 scenes, both precisions, IEEE and flush-to-zero; from round 1's fixes on 124, 31 scenes): 0 differ, 0 in NaN bits or zero signs; 48 observed doubles' digests compared, 0 differ |
| Leg B whole (tests, scenes, renders), b58e890 (the branch with P6.2 merged, before round 3's fixes) against `main` at a991f3b (P6.2 in it) | scenes 124, 0 differ, 48 observed doubles' digests equal; renders 17, 0 differ; tests 726 in common per precision, 695 the same and 31 different, each a test this branch extends (T21's library, with four more scenes, and what steps it; the locksteps of the jobs and the assemblies, with more scenes and keys; the binding cases; the scene digests' self-test), and one case renamed, so run.sh exits 1; the branch's 54 others pass, 6 compared by exit status alone; the base against itself 0 differences |
| Leg A, the serial executors (`SerialSync` and `SpinWait` at P = 1; an executor of P whose workers never come, P = 2-8), quick, 2 seeds | per precision 62 runs, 91,750 jobs (46,000 audited, 5,427 with their outputs trailing), 243,584 samples, 10,862 efforts staged, the maps redrawn 2,568 times: 0 differences, no job faulted |
| Leg A, the test pool's threads at P = 1-8 (dev), quick | double 16 runs, float 15, every cap, every threaded run with a worker in a job: 965,237 and 671,357 units run by workers, 386 and 150 straggler holds with 0 units after one, 2,862 and 1,174 late entries: 0 differences |
| The wired key's outputs trailing its cluster, every P (dev) | 14 runs and 24,220 jobs per precision, every job's outputs trailing: 0 differences |
| Leg A and the job tests under ThreadSanitizer at P = 1-8 (`ci_local.sh tsan`) | at 9ad96e5: 130 tests in 32 minutes, exit 0, no warning, no report: Leg A's 248 threaded runs (every scene's cut at every P), 36,723 jobs, 985,437 units run by workers; the wired key's 28; the job and assembly tests' threaded cases: 0 differences |
| `ModalBank`'s range form against its whole passes (`test_board_ranges.cpp`) | every partition of short banks, random ones of long banks (5 to 32 ports, 7 to 227 modes, without elements and with up to four on a port), the units in reversed and rotated order, signed zeros, subnormals, 1e39, NaN and infinite efforts, an audited step between plain ones: 2,144 runs in each precision and FP mode, 0 differences |
| The job path on the job tests' own scenes (`test_cluster_job.cpp`: `PlanScene` whole, split and with a trailing unit, two boards split at once; the chord with and without missed solves and the eight keys at the solve cap, their board whole and split; groups that start at the last host solve or after it) | the serial step's bits, compared by T21's records after every job, through the serial executors and, but for the last, the test pool at P = 2-8 with every seeded control, where every phase kind ran exactly the units the plan gives it (the runs' phases, which a sample's passes open, within bounds) |
| The assemblies through jobs (`test_assembly_process.cpp`: the chord, two `StringKey`s, five `BridgeKey`s, one with a host update failing inside a job; the chord's and the wired key's board whole and split; a `BridgeKey` initialized six times on one arena, each time by another spec) | the serial `process()`'s bits (records, outputs, telemetry, the observed doubles), the outputs trailing and, at a bound of 1, not; no job faulted |
| Real time (`test_t21_rt.cpp`): the probe at P = 2 and 4, now also on a split board and a chord; RealtimeSanitizer at P = 1, 2 and 4 on those and a damped key too | no allocation in any region and no system call in any window; page faults only in a scene's first instance in a process (its code read in), none in a fresh one; no RealtimeSanitizer report; the serial twins' bits |

No scene of T21's library takes every path of the job: test_t21.cpp's header lists the paths none takes
(junctions, strings on no row, failed solves, the cap on host solves, two boards split at once, a split
board beside groups that run in two passes or more of a sample, and others) with the smaller test that
takes each. Mutants of my own (38 of the new job code, before the first round) showed four of them; the
round's reviewers, whose coverage and mutants are in its paragraph below, the rest. Of my 38, 36 are
caught now, three of them only since the round (two, which I had called equivalent wrongly; and one that
sends runs to the driver with the same bits, which the count of the units each phase ran shows), and 2 are
equivalent: a range pass that does not void a layout's precomputed free pass, which no board has; the
groups' places not cleared at a `prepare()`.

**The mutants** (`scripts/mutants/run.sh`, at 9ad96e5: 16 minutes, exit 0; the table in
`artifacts/m3/p3/p3-4/mutants.md`, gitignored). P3.4's four:

| Mutant | Form | Caught (build) |
| --- | --- | --- |
| M10 | a pass's runs folded into R0H in the order their units finished, not in key order | Leg A at P = 2 on top_chord_ff_5 (sample 2, `R0H[1]`, two ulps); P = 1 passes (dev) |
| M17 | a port's chain split across the modes: the port-range units sum two halves apart | Leg A at P = 1 on typical_ranges (sample 1, `rhs_h[25]`) (dev) |
| M20 | a split board's port ranges started before its mode ranges are counted (no join after B4a) | TSan, 43 reports, and Leg A (tsan); Leg A at P = 2 with delays inside units under the hooked spin policy (typical_ranges, sample 10, `bank0.flow_end[0]`) (dev) |
| M21 | the trailing output unit reads the live board, not its sample's capture | Leg A at P = 1 on the wired key (sample 0, the outputs) (dev); TSan and Leg A at P = 2 (tsan) |

M1, M2, M12a and M12b were written again for the driver's steps, and six more moved with the lines; every
mutant of P3.2, P3.3, P6.1 and P6.2 is caught as before and every control passes.

**The sanitizers and the builds** (`scripts/ci_local.sh`, one job at a time under the shared lock, the
machine shared with P6.2's session): tsan at 9ad96e5 (above); at 1ec1760, round 1's fixes, lint, release
(739 tests), rtsan (738), float (737), gcc (GCC 16, 739), embedded, python and python-float (667 passed, 2
skipped): every job exit 0, no warning and no report. ASan with UBSan ran in CI (below) and on the rounds'
probes.

**CI** (PR #27). Its first run (b58e890) stopped at GCC 14, which took `[1]` of a copied vector in
`test_board_ranges.cpp` for a null access; its second (9ad96e5) there again, `at()` not helping, and at
Clang 20, which warns of a `const` base class: round 3's name lookup had one for a `const` observer or
`const` hooks. Both are fixed in f2ca87c, whose run is green (GCC 14 and Clang 18 on Linux, float, tsan at
P = 1-4, ASan with UBSan in two shards, rtsan, the plugins with GCC 14 and under rtsan, the Cortex-M7's
build and its `nm` check, the Python tests, lint, bench) but for its four macOS jobs, which GitHub gave no
runner in 15 minutes. At 0f41fd0, this entry's commit, all 18 are green, two of the macOS jobs on a
re-run.

**Tests** at f2ca87c: ctest (dev) 782/782 in 211 s (one skip by design; 52 tests more than `main`), 0
warnings; pytest 675 passed, 2 skipped. The suite's new time is T21's: with the four new scenes,
large_bank above all, the serial executors' eight cases take 16-23 s each (13-17 s before) and the
harness's four "driven twice" cases 38-43 s (32-36 s); the wired key's two threaded cases take 7 s each.

**Benchmarks** (report-only, the machine not quiet: load1 3-10, P6.2's session beside; release, double, 6
interleaved rounds, each commit against its parent, minima; each commit's message has its rows):
- the serial step and the job path at one participant, unchanged within noise by every commit but one:
  892946d (37 rows) and 8c3c640 (21 rows, -2.1% to +2.5%), 4bd8f0d (104 rows x0.959-1.033, geomean 1.000),
  0a1a36c (58 rows x0.987-1.041, geomean 1.004), f19613d (10 rows x0.985-1.025), 2de0621 (46 rows
  x0.963-1.035, geomean 0.997);
- round 1's fixes (1ec1760, no step code but the staged efforts' check; round 3's change none): 39 rows
  -3.9% to +4.4% in 4 rounds, the five furthest within 0.3% in 10 more; round 2's (ea2142e): 39 rows -1.7%
  to +3.4% in 4 rounds, seven of them, the furthest included, -0.3% to +1.5% in 10 more;
- the one: `BM_JobChord/2`, ten sub-stepped keys under `SpinWait` at one participant, 1,057 -> 1,100 us a
  block of 128 (+4.1%; medians +3.2%) with 0a1a36c: the groups' phases, a claim and a count a unit with
  nobody to share them. Under `SerialSync` 1,048 -> 1,056 us;
- the cost of a cut on one thread, which runs every unit: `BM_BoardBankRanges` (227 modes, 32 ports) 1,723
  ns in one range each, 1,912 in 4 x 4, 2,371 in 8 x 8; `BM_JobWiredRanges` 33.1 us unsplit, 33.8 at 2 x
  2, 34.5 at 8 x 8, 40.8 at 32 x 32 (`SerialSync`);
- `BM_JobBridgeKeyTrailing`, the wired key's outputs after the job's samples on one participant: 126.4 us
  a block of 48 (`SerialSync`), 135.1 (`SpinWait`), against 138.0 and 136.8 with the outputs after each
  sample: the copies cost less there than the outputs' place between the samples.

**Adversarial round 1** (a workflow of six reviewers on the branch at f4ae146, 2026-12-21: the ranges, the
groups, the trailing unit, memory and real time, the checks themselves, the write-up; their reviews in
`artifacts/m3/p3/p3-4/r1/`, gitignored). *No defect in the code this step adds.* What it ran beyond this
entry's checks:
- the ranges: 48,000 random banks in each of five builds (Apple clang and GCC 16 at -O2 and -O3, the
  scalar backend), 672,000 steps each, and 43,200 random jobs of clusters with several split banks, serial
  and on threads, 0 differences; 1,920 more under ThreadSanitizer, no race;
- the groups: every load and store of every unit logged and every pair of units of a phase compared byte
  by byte (302,400 begins, 139,992 runs, 302,400 commits), no two units on one byte; the serial step on
  `main`'s core and on the branch's over 72,000 samples of the branches Leg B's scenes do not take, 144
  digests equal;
- the trailing unit: a random `BridgeKey` (its spec, bounds 1-8, calls, telemetry, observers, resets,
  rebindings) against the serial `process()`, per precision 409,019 samples through serial executors and
  54,179 on threads, 0 differences; 420 more calls under ThreadSanitizer, no race;
- memory: `required_bytes` exact for 16,128 capacities per precision; a cluster fuzz against a model of
  its statuses and plan (55,730 jobs, 39,396 splits asked), also under AddressSanitizer with a poisoned
  gap after every allocation and under ThreadSanitizer, no report; 8,952 refused calls, each changing
  nothing (82 refused bindings but the scratch of their check); P3.4's job code linked for the Cortex-M7,
  no forbidden symbol.

Its 66 findings (19 in code, 23 in the write-up, 24 nits) all held; I checked each as I fixed it, and
stopped the workflow before its separate verifiers to leave the shared lock to the checks. The 19 are 16
distinct ones: three defects of core code from before this step, two of tests, and eleven gaps in the
checks. 34 of the reviewers' mutants had passed every check: 7 change nothing, and the other 27 are caught
now. Fixed in one batch, 1ec1760:

| Finding (code) | Fix | Shown |
| --- | --- | --- |
| A `BridgeKey` initialized again without its FDN or its high-band elements kept the last `init()`'s FDN, and `process()` stepped it in memory carved again or freed (since step I6, on `main` too): a hang, a segmentation fault; and it said it had a stand-in, and a high-pass, it no longer had | `build()` drops the FDN (`HighBandTail::drop`), the `init()` on a given board the stand-in, `TwoAxisBridge::init()` the high-pass | test_assembly_process.cpp's "a BridgeKey initialized again runs by its new spec alone": six specs on one arena, each against a fresh key; without any one of the three it fails |
| A known effort staged on a sub-stepped group's fast cluster was replayed without another look, though a `prepare()` that failed may have given the group back since and its client initialized the fast cluster smaller: a write past its rows (P3.3's) | `replay_input` looks for the row again, and drops the effort where the group is no longer held or the row is gone | "a staged effort whose fast row is gone by its sample is dropped", both ways, the fast cluster's arena compared byte by byte; it fails without either half of the check |
| On a 32-bit `std::size_t` a capacity of 2^29 doubles of scratch or more per participant was accepted, its bytes wrapped to a few granules (P3.3's; the Cortex-M7 alone) | `scratch_granules` counts in doubles per granule | a `static_assert` in the M7's smoke image, which the old count fails to compile |
| A test's hook read a `thread_local` inside a job, whose first use on a macOS thread allocates: the rtsan job failed (my own run saw it too) | it compares thread ids | the rtsan job (above) |
| Leg A failed falsely when `PM_T21_SCENE` named any scene but the wired key and there were 3 seeds or more | the check runs on the whole library only | `PM_T21_SCENE=typical PM_T21_SEEDS=3` passes |
| Eleven gaps in the checks: a split board beside groups (up to twelve phases a sample); whether the new phases open at all; a job's fault, asked of the assemblies; samples of more than P_max host solves; an element at v = -0; several elements on one port in the free pass; the protocol's block filled to its last unit; a job between a split asked and its `prepare()`; the captured words after a rebinding; participant bounds of 2 and 3; the balance's carry into an audited job | the cases and scenes named in this entry; `KeyChordSpec` and `BridgeKeySpec` take `board_ranges`, so that a split board beside groups runs through the assemblies too | each reviewer's mutant caught by the test meant for it |

The write-up's findings and the nits are fixed in the same batch: false or stale sentences in comments,
the ADR note and this entry; hooks with half a trailing unit, and an observer whose `stepped` may throw,
refused at compile time; a capacity's limits in its docs; the real-time checks on a split board and a
chord.

**Adversarial round 2** (three reviewers on round 1's batch, 1ec1760, and a verifier, 2026-12-21: the
core, the tests, the write-up; `artifacts/m3/p3/p3-4/r2/`, gitignored). What it ran beyond this entry's
checks:
- one assembly initialized again and again, its spec, board, bound, split and outputs drawn, each time
  against a fresh one: 1,773 `init()`s and 8,846 `process()` calls (545,788 samples; 5,965 calls through
  jobs, 1,678 of them with their outputs trailing, 2,264 on a split board), also under AddressSanitizer,
  UBSan and ThreadSanitizer: no difference in an output, the telemetry, an observer's value or a record;
- the ranges' room counted to the byte (29,539 checks), twelve orders of staging efforts and losing their
  group against a serial twin, 4,000 extreme capacities through the Cortex-M7's compiler: no failure;
- the job, plan, assembly and range tests with GCC 16, with the scalar backend's unfused multiply-adds,
  and with both; the threaded cases of the job, plan and assembly tests beside sixteen busy processes; the
  tests' environment variables at their ends; 28 new mutants, of which 7 had passed every check: one
  changes nothing, the others are caught now.

Its 36 findings: 9 in code, 16 nits, 11 in the write-up. The verifier reproduced the nine: one defect that
all three reviewers had found, two more, three it called nits, and one true only of the first draft of a
fix. Fixed in one batch, ea2142e:

| Finding | Fix | Shown |
| --- | --- | --- |
| Round 1's fix was incomplete: the FDN a `BridgeKey` had dropped still stood on its old store, which `tail().energy()` read and `tail().clear()` wrote | `FdnTail::drop()` forgets the store, `StandinBoard::drop()` the board | "a BridgeKey initialized again runs by its new spec alone" asks both; it fails without either |
| That fix's first form, not committed, dropped the stand-in before `init()` had read the board, which may be that stand-in's own `description()`: the key landed on segment 0 | the stand-in goes once the key is built | "a BridgeKey initialized again on its own stand-in's description stands where it stood" |
| A `KeyChord` that is not `ready()` stepped what its last `init()` had left, or crashed where there was none; the three assemblies' `energy()` and `fdn_energy()` read the last arena after a failed `init()` (older than this step, on `main` too) | silence, and 0; an `init()` refused before it builds anything changes nothing, one whose spec is refused on the stand-in's generated board leaves the assembly idle and unbound | "an init() that fails leaves an assembly idle, a refused one leaves it as it was", each overload |
| A gap in the checks: a job that knew the last host solve only at the P_max-th itself, not after it | `LateTwin`'s thrown keys let go at random, one of them missing there with runs to spare | the reviewer's mutant, caught |
| Nits: no check that a worker, not only the caller, ran units of each of this step's phases | the workers' units counted by phase kind | the reviewer's mutant, caught |
| Nits, false failures of P3.3's threaded tests: T21's pool cases where the largest P is 1 or a multiple of 3, the job tests above 8 participants | P steps by 1 where the largest is a multiple of 3, and at P = 1 no worker is asked for; the job tests' cases stop at 8, the bound their clusters are built with | `PM_T21_MAX_P` at 1 to 7, 10 and 13, the wired key's cases at 3 (at 1 they skip: no worker), the job tests with `PM_P3_MAX_P` at 2 and 9, the assemblies' at 9: all pass |

The rest in the same batch: hooks and observers that name an optional member in any form but the
documented one do not compile (how far that check can see: round 3's table, below); an `init()` forgets
the last binding's cap and refusal; an effort staged on one of the host's own rows that is gone by its
sample is dropped too; three more cases in the tests above; sentences.

**Adversarial round 3**, the last (two reviewers on round 2's batch, ea2142e, 2026-12-21: the code with
its tests, the write-up; `artifacts/m3/p3/p3-4/r3/`, gitignored). What it ran beyond this entry's checks:
- every allocation of an `init()` made to fail in turn, for ten configurations of the three assemblies, in
  the middle of a bound run, the last arena freed, reset or gone with the assembly, under AddressSanitizer
  and UBSan: 16,922 failed `init()`s, 1,651,468 checks, no failure and no report;
- hooks and observers of twenty valid shapes and five wrong ones through Apple clang, LLVM's clang and GCC
  16 with the project's warnings;
- the late starts' search with GCC 16 and with unfused multiply-adds, and the check on the workers' share
  on the efficiency cores alone beside busy processes, also under ThreadSanitizer: no false failure;
- seven new mutants of its own: five passed every check, and are caught now.

Its 19 findings: 4 in code, 5 in the write-up, 10 nits. Two of the four are defects of round 2's batch,
two are gaps in the checks; I reproduced each. No round follows (three is the most), so I tested the fixes
further myself: seventeen mutants of the changed lines, the reviewer's five among them, all caught; the
shapes again and seven more; and round 2's fuzz of assemblies initialized again and again, which now keeps
a stand-in's description and uses it again: 774 `init()`s of a `BridgeKey`, 59 on a kept description and
26 more that ran out of memory on one, a third of it under AddressSanitizer, no difference from a fresh
key but the two numbers of its last design that a dropped network keeps, as documented. Fixed in one
batch, 07dfe59:

| Finding | Fix | Shown |
| --- | --- | --- |
| `StandinBoard::drop()`, as round 2 left it, cleared the note map, which lies in the board object and which a `description()` taken before it still views: a `BridgeKey` initialized twice on one copy of its own stand-in's description, as after an `init()` that ran out of memory, returned ok and stood on segment 0 (right on `main`; nothing in the repository does it) | it forgets its views of the arena alone; `segment_of_note()` of a board not `ready()` is -1 | "a BridgeKey initialized again on its own stand-in's description stands where it stood", which now uses it twice |
| Round 2's lookup of the optional members' names derives a class from the user's, which refused hooks and observers with a private or final virtual destructor and unions, and drew `-Wnon-virtual-dtor`, an error in CI, for an interface with virtual functions (all fine on `main`; none in the repository) | it derives from no union, no final class and none with a virtual destructor, where only a member that can be called as documented is seen; the derived class's own destructor is protected and never defined | static checks on twelve valid shapes, which do not all compile with ea2142e's core |
| A gap in the checks: a job that knew the last host solve at the P_max-th and the next one, not at the one after | `LateTwin`'s wild schedule starts a second late key, so that its samples take six solves (in 14 of 60 seeds; the test tries 48) | the reviewer's mutant, caught |
| A gap in the checks: an `init()` that fails after its cluster is built and leaves the assembly `ready()` | "an init() that fails leaves an assembly idle, ..." fails it at five sizes of arena, to one byte short of enough, and on a sub-stepped, damped `StringKey` too | the reviewer's mutant in each assembly, caught |

The write-up's findings, sentences on when a group is held, when a staged effort is dropped and what an
`init()` leaves, are corrected in place. The nits: a stand-in that `validate()` takes but that holds no
mode is refused before a sounding key is unbound; T21's pool cases run every policy at any largest P on
two cores or more (at 5, 7, 10, 13 and 14 the hooked spin policy never ran on three cores or two: with 3
faked cores they pass now at 5, 7 and 8, with 2 at 5 and 8); three documented refusals and a dropped
network's `capacity()` have a check; the phases of runs are counted over every sample, not the jobs' last.

**Slips in commit messages** stay, since the branch is not rebased: 892738b's "room for the largest
partition" (each scene has its own split's); 892946d's "the other 28" (27); 8c3c640's "two clamped" (one);
in 1ec1760's, "at cf5fb03" (a snapshot of f4ae146 with this entry's draft, on no branch), "the 26
reviewers' mutants" (27, one of them caught only since round 2), "three or four elements on a port" (five
on one) and "initialized again six times" (six `init()`s); in ea2142e's, "a refused init() leaves the
assembly as it was" (one refused before it builds anything) and "all fixed here" (but for ci.yml's times
and a sentence on `Capacity`, which came with 07dfe59); in f2ca87c's, "eight files of ... shapes"
(eleven).

**Open questions and what to watch:**
- *Speed is P4's.* Nothing here measures a threaded job: the placement (the runs per key, the board
  overlapped with the strings, a participant kept for the outputs, G6 merged into R5) and a default split
  are P4's, on P3's own session (7.5).
- *The capture's cost.* The driver copies the board's mode velocities at each sample's end: 27 KB a sample
  on the full board in double, into a ring of 32 samples (905 KB; the stand-in's 227 modes: 82 KB). It
  frees the mics' 8.3 us (4.9), but it is on the critical path; B4a's units could copy their own ranges.
- *Shared cache lines.* The trailing unit writes the bridge's high-pass, the mics' carry and the tail's
  members, beside members the driver and the board's units read each sample. A line or two a sample may
  move between cores; P4 measures it.
- *T21's library and the paths it does not take* (above): P3.6 (T21 at the exit) is where scenes for them
  would land.
- Renders: none (P3.4 adds no sound).

### P3.5's range kernels: the fused kernels' range form, below the cluster (question 4(e); P3's plan, P3.5) — merged as 86f4814 (PR #18)

Branch `m3/p3-5-kernels` from `main` at f53a70a, built by two builders in turn (the plan,
`artifacts/m3/p3/P3-plan.md`, its P3.5, "Builds: the fused kernels' range form"; question 4(e),
decided on 2026-12-18; follow-up C, approved on 2026-12-19: these kernels come to you as their own
PR at the start of P3.5, since they need nothing from P3.1-P3.4 and are checked against the whole
kernels alone). The adversarial tier for the range form, at most three rounds: round 1, at 7174bd7,
found three code defects and three in the write-up, fixed in one batch ("Round 1" below); round 2,
at d7248b5, one code defect (in the tests) and two in the write-up, fixed in one batch ("Round 2"
below); round 3, at 4198b47, two code defects (both in the tests) and two in the write-up, one of
them a nit, fixed in one batch ("Round 3" below). The commits:
- the kernels (builder 1): 80e7169 (the range form in `mode_kernels.hpp`, its tests and twins, the
  guard), e2f149f (`BM_RangeKernels`, report only);
- the string-level forms (builder 2): f816d43 (StringLayout's segment units, with the decisions and
  the rows), 828f357 (ModalBank's range units and `CBString::keep_efforts`), b117363
  (`BM_StringRanges`, report only), 27931e5 (`test_string_ranges`' partitions: every mode partition
  and every port partition, four of the first crossed with all of the second), and this entry;
- round 1's fixes: 694854f (the tests: whole-kernel sums of -0 on every sum path, and lanes of -0
  that flush-to-zero forms unfused, at the kernel level), 737c72c (`simd_guard`: scalar budgets for
  the per-bank range units), 056973d (a pass's first unit is the one whose range holds slot 0, so an
  empty range runs nothing; the bounds admit empty ranges; the labels glossed), 724be70 (the string
  level's lanes that flush-to-zero forms unfused) and this entry's update;
- round 2's fixes: 7c728db (the kernel tests: lanes that flush-to-zero turns -0 on every sum path,
  fused or not, and the free pass's half of M23's witness), 8bbe50c (the string level's: the end,
  next and free lanes that flush to -0, and both halves of the witness), 4471081 (the INVARIANTs of
  `modal_bank.hpp` and `string_layout.hpp` scoped to what the units accept: comments only) and
  this entry's update;
- round 3's fixes: 59cd8b5 (the layout units on rows wider than the split string's ports), 99ada6a
  (efforts finite as doubles and infinite in float, in steps that are not audited), c2526a7
  (`range_args` registers each one-port arg set once), 01a275c (`string_layout.hpp`'s INVARIANT and
  ENFORCED name the layouts and efforts the tests check: comments only) and this entry's update.

Each commit's message has its details and numbers. Evidence is in `artifacts/m3/p3/p3-5k/`
(gitignored): `notes-builder1.md` and `notes-builder2.md`; builder 1's `logs/`, `ab/`, `legb/` and
`mutants/`; builder 2's `logs-b2/`, `ab-b2/` (each core commit's A/B), `legb-c1/`, `legb-c2/` and
`mutants-b2/`; round 1's `notes-check-r1.md` and `check-r1/`; its fixes' `notes-fix-r1.md`,
`fix-r1/` (the mutants, the guard's plants, the x86-64 compile-only check, the A/B and Leg B of
056973d) and `logs/fix-r1/`; round 2's `notes-check-r2.md` and `check-r2/` (its unfused emulation,
constructions, fuzz and mutants); its fixes' `notes-fix-r2.md` and `fix-r2/` (the mutants rerun,
the builds on every configuration, the x86-64 compile check, the logs, Leg B of 4471081); round
3's `notes-check-r3.md` and `check-r3/` (its overflow scenario, stride-4 rigs, fuzz, mutants and
the guard on x86-64); its fixes' `notes-fix-r3.md` and `fix-r3/` (the mutants against the file
before and after each fix, the builds on every configuration, the x86-64 compile check, the logs,
Leg B of 01a275c). The
messages of f816d43 and 828f357 were rewritten after their checks to carry their numbers (the
trees unchanged), so the logs name them 142fde2 and 3ded866. Round 1's
056973d and 724be70 were first committed as 45d6007 and d2bae94; the bounds' docs of
`modal_bank.hpp` and `mode_kernels.hpp` were then amended into the first (comments only:
`docs_check.py` finds the same code) before its Leg B, and its message was rewritten after its
checks to carry their numbers (the tree unchanged), so the logs name the two commits 45d6007 and
d2bae94 (`c3-*`, `c3b-*`), then 8bbc378 and 3beabb9 (`c3p-*`, `c3bp-*`, `ab-c3/`, `legb-c3`). No
core source calls the range form yet: P3.5 proper's cluster units will, after P3.4. The whole
kernels' code does not change, nor do `free_run`, `apply_run`, `free_pass` and `apply`: every A/B
below found the whole kernels' instructions unchanged, the binaries byte-identical but for
056973d's, where only the range units and `BM_StringRanges` differ. Builder 2's A/B head builds had
kept the base's `bench_core.cpp.o` (checked out in the same second as that object was written;
make's timestamps are whole seconds); rebuilt in round 1's fixes with the changed files touched
after each checkout, f816d43's and 828f357's binaries are byte-identical to their bases'
(`fix-r1/ab-b2-recheck/`).

**What:**
- *The kernels' range form* (`mode_kernels.hpp`, "The range form"; 80e7169): a pass split into
  mode-range units (`free_mode_range`, `apply_mode_range`, `step_mode_range`: the per-mode work over
  the slots [m0, m1), no sum) and port-range units (`free_port_range`, `apply_port_range`,
  `step_port_range`: the sums of the ports [a0, a1) over every slot, each port whole, the padding
  included), with the whole kernels' template parameters (T, P, the effort kinds, Tail, W, the
  addressing `Contig` or `Blocked`). `step_mode_range` takes no dv, so the P3 plan's mutant M24
  cannot be written with it.
- *StringLayout's segment units* (`string_layout.hpp`, "The range form"; f816d43): a layout string's
  step in a run as `segment_free_modes`, `segment_free_ports`, `segment_free_terms` (the hybrid
  terms and an engaged dashpot's: a fold unit's), `segment_apply_efforts` (the efforts row: a fold
  unit's), `segment_apply_modes` and `segment_apply_ports`. Every unit makes its pass's decision
  alike, from values no unit of the pass writes: the variant from the double efforts' `!= 0.0`, then
  rounded to T; the precomputed handshake (`kFused && !Full && !has_ext && fresh_`); and the
  whole-segment cases, run by the first mode-range unit (the one whose range holds slot 0; an empty
  range does nothing, since round 1) while the pass's other units do nothing: an audited apply
  (`apply_run`'s audited body) and an effort not finite in T (`free_own_modes`, `apply_own_modes` or
  `step_own_modes`, with the rows, `next_free_` and the fresh byte). The fused apply's first
  port-range unit (the one holding port 0) sets the fresh byte, its one writer there; four ports
  keep their two passes, and the byte 0.
- *ModalBank's range units* (`modal_bank.hpp`, "The range form"; 828f357): a string bank stepped per
  bank (an arena string, contiguous; a layout string off the runs, blocked) as `free_modes_range`,
  `free_ports_range`, `keep_efforts`, `apply_modes_range` and `apply_ports_range`, on its own modes
  with the scalar tail. The first mode-range unit of each pass (the one whose range holds mode 0)
  calls `touch()`. The caller's row of known efforts is read at the ports [0, nx) only (a string
  passes its interior ports: beta's effort is zero), and the unit that holds beta zeroes beta's
  slot, as `Cluster::free_phase` does before `free_pass`. An audited apply runs whole in the first
  unit (`apply<true>` on the kept efforts).
  `CBString::keep_efforts` keeps `apply_modes`' efforts, beta's -delta / T included.
- *Queries for the tests*: `StringLayout::segment_dv`, `segment_next_free`, `segment_fresh`;
  `ModalBank::solved_effort`, `free_increment`.
- *Tests*: `test_mode_ranges.cpp` (the kernels) and `test_string_ranges.cpp` (the string-level
  forms), each also built at AVX2 and FMA on x86-64 (`_avx2`); the partitions they share in
  `range_partitions.hpp`, the kernel fixtures in `kernel_fixtures.hpp`. `simd_guard`: 644 checks
  (from 384), the range kernels' minima, 32 twins and, since round 1, a scalar budget on every range
  entry.
- *Benchmarks*: `BM_RangeKernels` (the kernels) and `BM_StringRanges` (the string-level forms),
  report only (below).

**Level 0** (every unit against the whole step, bit for bit, signed zeros included, a NaN as a NaN;
IEEE subnormals and flush-to-zero, float and double, one to four ports):

| Check | Result |
| --- | --- |
| The kernels, every partition of short strings (`test_mode_ranges`) | per type and section 26,208 mode partitions (up to 8 pieces: 128) x every port partition (1,760,992 port-range units, an empty one at every port among them; 1,932,416 checks), with a partition with empty mode ranges per variant, on padded blocks and a bank's own modes, contiguous and blocked, with and without each effort kind, non-finite efforts, two constructions of lanes of -0 whose whole-kernel sums are -0 on every sum path where the multiply-add fuses (no tail / the tail: free sums 800 / 480, two-pass end flows 480 / 320 or in float with IEEE subnormals 468 / 312, fused end flows 288 / 192, next free sums 288 / 144), and, since round 2 (7c728db), two of lanes that flush-to-zero turns -0 from a sum of two products, whose whole-kernel sums under flush-to-zero are -0 on every sum path, fused or not (free sums 420 / 240, two-pass end flows 480 / 320, fused end flows 288 / 192, next free sums 192 / 96, natively and on the unfused emulation alike; none with IEEE subnormals): 0 differences; random partitions of 37-chunk strings: 1,176, 0; the width-1 twins: 2,240 partitions, 0. Before round 2: 20,832 partitions (1,392,160 port-range units, 1,527,680 checks), and unfused no -0 sum on any path; before round 1: 15,456 partitions (671,232 port-range units), 1,176 and 1,792, with no -0 sum on three of the four paths |
| The string-level forms, every partition (`test_string_ranges`) | per type and section 3,336 runs on three rigs (a layout segment, the same string per bank, an arena string): every mode partition (128) and every port partition (1, 2, 4, 8), four mode partitions crossed with every port partition and the others with one in turn, through a 23-step scenario (the precomputed pass and its handshake, a touch in between, audited steps, NaN and infinite efforts, an audited step with a solved effort of 1e39, a reset, efforts of 1e-50 that float rounds to zero: every decision but the whole-segment bodies that only the test of the efforts in T takes, since step 17's 1e39 runs whole because it is audited, until round 3) and a 5-step one on constructed lanes of -0, each pass's whole state compared: 93,408 checks, 0 differences (the full cross, before 27931e5: 11,520 runs, 322,560 checks, 0); random partitions of 37-chunk strings: 162 runs, 7,452 checks, 0. Since round 1 (694854f, 056973d, 724be70), with partitions with empty ranges on every rig (an empty first range before the whole range and before one range per piece, empty ranges inside and at the end, each with every port partition; empty port ranges first and last), the constructed lanes on 8 whole chunks with no padding (33 end flows of -0 on the run path, fused) and lanes that flush-to-zero forms: 4,296 runs, 106,806 checks, 0 differences; random, 321 runs, 14,766 checks, 0. Since round 2 (8bbe50c), with the lanes that flush to -0 on 8 whole chunks too, on the next free sums and on the free sums with a known effort: 5,299 runs, 109,690 checks, 0 differences; the reference's values of -0 under flush-to-zero, natively and unfused alike: 21 end flows on the run path, 84 per bank, 24 next free sums, 15 free flows and 3 padded free flows of beta made +0 (none with IEEE subnormals); random unchanged. Since round 3 (59cd8b5, 99ada6a), with a layout whose rows are wider than the split string's ports (one to three ports, capacity four: port rows of stride 4, interior rows of stride 3, a four-port string before the split one and a one-port string after it; the designed modes and the constructed lanes of -0, every mode partition) and a 31-step scenario (steps 23-28: efforts of 1e39, finite as doubles and infinite in float, in steps that are not audited, each after a reset: known, solved and beta's, positive and negative; then a reset and two steps): 6,153 runs, 169,666 checks, 0 differences; 34 end flows of -0 on the run path, fused (the wider layout's audited step adds one: an audited apply sums the own modes); in float the reference ran whole, only because it tests the efforts in T, 10 free passes (with one/two/three/four ports 0/4/4/2) and 32 applies (4/12/12/4), in double none; random, 321 runs, 19,902 checks, 0 (in float 6 and 18 such passes) |
| The padding's +0 (M23's witness) | kernels: 26 of 26 padded sums +0 where the own modes give -0 (NEON); string level: 10 of 10 end flows. Since round 1, lanes that flush-to-zero forms from two products, fused or not: under flush-to-zero, per type, the padded end flows +0 and the own modes' -0, 16 of 16 at the kernel level and 10 of 10 at the string level (the apply's half of M23); since round 2 also the free sums with a known effort (the free pass's half): 26 of 26 at the kernel level, 13 of 13 at the string level (beta's free flow, two to four ports); with IEEE subnormals the same sums equal and nonzero |
| Mutants | the kernels: 12 of 12 caught; the string level: 17 of 17, M23 (a port-range unit skipping the padding: free and apply) and M24 (a fused apply's mode-range unit reading dv) among them. Round 1's (`fix-r1/mutants/`): a port-range sum plus +0.0 on each sum path, K4a-d, caught (K4a-c since 694854f, by `test_mode_ranges`: 9,216, 9,216 and 64,576-65,536 sign-only differences per type and section in its every set; K4b-d by `test_string_ranges` too); M23 in the apply's port-range units shows 321 more sign-only differences per type under flush-to-zero since 724be70 (4,850 against 4,529 with IEEE subnormals); the first unit taken as m0 == 0 in the layout's apply (E1) and in the bank's audited apply (E2), and the whole body run by the last unit (round 1's S10), caught since 056973d (822, 1,744 and 411 differences per type and section in the every set); the same in the free pass's non-finite body (E3) and every port unit setting the fresh byte (S2) survive: serially they write the same values again, a race only threads show. Round 2's (`check-r2/`; rerun in `fix-r2/mutants/`): on an arm64 build made unfused (fp.hpp's fast-FMA macros undefined: x86-64's SSE2-floor arithmetic), K4a, K4b, K4c and M23 in the free pass survived both files; since 7c728db and 8bbe50c the four K4 mutants are caught by both files and M23 in either pass by `test_string_ranges`, unfused under flush-to-zero (`test_string_ranges`, per type: K4a 354, K4b 195, K4c 1,350, K4d 1,018, M23 in the apply 339, in the free pass 188 sign-only differences) and natively (K4a 92 / 446 with IEEE subnormals / under flush-to-zero, K4b 439 / 634, K4c 2,306 / 3,656, K4d 10,010 / 11,028, M23 in the apply 4,529 / 4,868, in the free pass 952 / 1,140). Round 3's (`check-r3/`; rerun against the file before and after each fix in `fix-r3/mutants/`): a unit that indexed the layout's rows by the segment's P, not their stride (R1 `segment_free_ports`, R2 `segment_apply_ports`, R3 `segment_apply_efforts`, R4 `segment_free_terms`' port rows, R5 `apply_whole`'s, R6 `segment_free_terms`' interior rows by P - 1), survived both files; since 59cd8b5 the six are caught by the layout with wider rows (every set, per type and section: R1 23,912, R2 23,058, R3 16,366 and 6,692 sign-only, R4 23,296 in double and 22,988 in float, R5 18,473 and 18,165, R6 16,464 differences of 133,602 checks); the decisions' test of the efforts' finiteness on the doubles, not in T (F1 `free_path`, F2 the fused `apply_whole`, F3 the four-port one), survived; since 99ada6a the three are caught in float (every set per section 5,264, 10,682 and 2,002 differences of 169,666 checks; random 952, 781 and 528 of 19,902; double none, as it must). All nine natively and on the unfused emulation. The round's F6, F7 and F7b (the apply's variant from the efforts rounded to T) and C2 (`segment_free_ports` without its return on the own-modes path) are equivalent mutants (`notes-check-r3.md`) |
| Round 1's guard (`simd_guard`; `fix-r1/guard_plants.sh`) | native: 644 of 644 with Apple clang 21 at -O2 and -O3 and with GCC 16 at -O2. Planted at width 1 (a scalar main loop), Apple clang 21 (-O2 and -O3): `free_port_range`'s per-bank entries fail, 24 of 40 (clang's SLP pass rebuilds the other 16, their counts the native ones), `free_mode_range`'s 32 of 32 and `apply_mode_range`'s 32 of 32 (2 and 10 before the budgets); `apply_port_range`'s plant is re-vectorized whole. GCC 16 (-O2) re-vectorizes most of them; those it leaves scalar fail (per-bank: 8 of 40 of each port-range kind, 3 of 32 of each mode-range kind, and the twins of all 16 blocked ones). x86-64, compile-only (Apple clang 21 and clang 23; SSE2, and AVX2 with FMA; -O2 and -O3): the 144 per-bank range entries within their budgets, the closest 4 instructions under |
| Round 1's empty first range (`test_string_ranges`) | the partitions with empty ranges on the code before 056973d: every set 3,975 runs, 2,566 of 105,522 checks differ per type and section (the first at the first audited step, in the partition [0, 0), [0, 64)); random set 321 runs, 2,410 of 14,766; after it: 0 |
| Leg B, 80e7169 against f53a70a | tests: 558 in common, 0 differ in double and in float; scenes 108, 0; renders 17, 0 |
| Leg B, f816d43 against e2f149f (22 min) | tests: 562 in common, 0 digests differ in double and in float, the base against itself 0, the 3 added tests pass in both; scenes (quick) 108, 0 differ both ways; renders 17, 0. The one entry listed as differing is `mutant_M6a_straggler`'s exit status (3 in the base, 42 here), the protocol mutant that is an expected failure, with no digest and none of the changed files in its sources: rerun four times from each tree's build it gave 3, 3, 42, 3 (base) and 3, 3, 3, 3 |
| Leg B, 828f357 against f816d43 | tests: 565 in common; the 562 this commit leaves alone: 0 digests differ in double and in float; the two `test_string_ranges` cases it extends differ, as they must (its per-bank rigs and the step of 1e-50 add whole-step passes: 63,360 to 203,520 and 5,440 to 14,720), and M6a's exit status again; scenes 108, 0 differ; renders 17, 0 |
| Leg B, 056973d against 737c72c (round 1) | tests: 565 in common, 563 with the same digests in double and in float, the base against itself 0; the two `test_string_ranges` cases it extends differ, as they must (its partitions with empty ranges add kernel passes to their digests: 62,736 to 68,672 and 8,384 to 13,472); both trees fail the same two entries (M6a's expected failure, the debug-only test); scenes (quick) 108, 0 differ; renders 17, 0 (23 min) |
| Leg B, 4471081 against 8bbe50c (round 2: comments only) | tests: 565 in common, 0 digests differ in double and in float, the base against itself 0; both trees fail the same two entries (M6a's expected failure, the debug-only test); scenes (quick) 108, 0 differ; renders 17, 0 (22 min). `docs_check.py` finds the same code in both changed headers |
| Leg B, 01a275c against c2526a7 (round 3: comments only) | tests: 565 in common, 0 digests differ in double and in float (the two range cases' digests equal: every set 86,080 kernel passes, random 14,496), the base against itself 0; both trees fail the same two entries (M6a's expected failure, the debug-only test); scenes (quick) 108, 0 differ; renders 17, 0 (23 min). `docs_check.py` finds the same code in the changed header |
| A/B (the whole kernels' 16 benchmarks; release, double) | 80e7169: binaries byte-identical, ratios min 0.993-1.007, median 0.980-1.011; f816d43: binaries byte-identical, ratios min 0.991-1.004, median 0.972-1.028 (load 3.0-4.2); 828f357: binaries byte-identical, ratios min 0.993-1.005, median 0.983-1.028 (load 2.6-3.8). 4 interleaved rounds each, 3 repetitions of 0.3 s; the noise floor |
| A/B, 056973d against 737c72c (round 1; the whole kernels' 16 benchmarks and `BM_StringRanges`) | the 14 objects of `libpm_core.a` byte-identical; in `pm_bench` only `BM_StringRanges`' four instantiations and the layout's `segment_apply_ports` and `segment_apply_modes` differ in their instructions. 3 interleaved rounds in one hold of the lock, 3 repetitions of 0.3 s: the 16 whole-kernel benchmarks' ratios min 0.986-1.002, median 0.959-1.047; the 22 `BM_StringRanges` min 0.994-1.011, median 0.961-1.060 (load 4.5-11.4); the noise floor. A first A/B read `pm_bench` byte-identical: its head build kept the base's `bench_core.cpp.o` (checked out in the same second as that object was written; make's timestamps are whole seconds). These builds touch the changed files two seconds after each checkout; builder 2's A/B binaries, rebuilt so, are byte-identical (`fix-r1/ab-b2-recheck/`) |

**Tests:** before each commit, the dev preset's ctest (567 tests: 566 passed, 1 skipped, the
debug-only test) and `uv run pytest` (612 passed, 2 skipped). On this tree's code,
`scripts/ci_local.sh`, each job under the shared lock: gcc (GCC 16, `-Werror`): 567 tests, all
passed (it first stopped on `BM_StringRanges`' one-port instantiation, `-Warray-bounds` in
`ModalBank::free_ports_range`, fixed by the rows' unsigned indices in 828f357); release (`-Werror`):
567, all passed; float: 565, all passed; asan (ASan and UBSan, Debug): 564, all passed; embedded:
the three firmware ELFs build, and the nm check finds no pthread, `std::thread`, atomic wait or
64-bit atomic in any; lint: clang-format clean, clang-tidy warnings only (Homebrew LLVM's
`modernize-use-integer-sign-comparison` on two new loops of the idiom it flags on 13 existing ones).
The scalar backend (`PM_SIMD_LEVEL=scalar`): `test_string_ranges` and `test_mode_ranges` pass.
x86-64: both compile clean at SSE2 and at AVX2 with FMA (`-Werror`), not run here.
`test_string_ranges` takes 1.3 s in the dev build and 74 s under ASan and UBSan; `test_mode_ranges`
0.4 s and 27 s. Round 1's fixes: before each commit the same (ctest 567: 566 passed, 1 skipped;
pytest 612 passed, 2 skipped); on the final code `scripts/ci_local.sh`: gcc (GCC 16, `-Werror`) 567
tests, release (`-Werror`) 567, float 565 and asan (ASan and UBSan, Debug) 564, all passed;
embedded: the three firmware ELFs build, and the nm check finds no pthread, `std::thread`, atomic
wait or 64-bit atomic in any; lint: clang-format clean, clang-tidy warnings only, none on round 1's
lines. The scalar backend: both range tests pass. `test_string_ranges` now takes 1.8 s in the dev
build and 101 s under ASan and UBSan; `test_mode_ranges` 0.6 s and 36 s. Round 2's fixes: before
each commit the same (ctest 567: 566 passed, 1 skipped; pytest 612 passed, 2 skipped); both range
tests pass natively (Apple clang 21), on the unfused emulation, with GCC 16 fused and unfused and on
the scalar backend, and compile clean for x86-64 (SSE2, and AVX2 with FMA; `-Werror`); on the final
code `scripts/ci_local.sh`, in one hold of the lock after 4471081's Leg B: gcc (GCC 16, `-Werror`)
567 tests, release (`-Werror`) 567, float 565 and asan (ASan and UBSan, Debug) 564, all passed;
lint: clang-format clean, clang-tidy's same 242 warnings as in round 1's run, check by check (it
reads the core, whose code round 2 does not change); embedded not rerun (round 2 changes two core
headers' comments only). `test_string_ranges` now takes 1.9 s in the dev build and 105 s under ASan
and UBSan (its three cases 74, 30 and 0.1 s, at a load of 6-11); `test_mode_ranges` 0.7 s and 42 s.
Round 3's fixes: before each commit the same (ctest 567: 566 passed, 1 skipped; pytest 612 passed, 2
skipped); `test_string_ranges` passes natively (Apple clang 21), on the unfused emulation, with GCC
16 fused and unfused and on the scalar backend, and compiles clean for x86-64 (SSE2, and AVX2 with
FMA; `-Werror`); on the final code `scripts/ci_local.sh`, in one hold of the lock (01a275c's Leg
B in another): gcc (GCC 16, `-Werror`) 567 tests, release (`-Werror`) 567, float 565 and asan (ASan and
UBSan, Debug) 564, all passed; lint: clang-format clean, clang-tidy's same 242 warnings as in rounds
1 and 2, file by file and check by check; embedded not rerun (round 3 changes one core header's
comments only). `test_string_ranges` now takes 2.5 s in the dev build and 157 s under ASan and UBSan
(its three cases 117, 40 and 0.06 s, at a load of 6-9); `test_mode_ranges` is unchanged.

**Benchmarks** (report only; release, double, Apple clang 21, M2 Pro, the machine shared with P3.3's
workflow; the split run one unit after another on one core, against the whole step): the whole
step's time and each split's ratio to it (min real time over 3 repetitions of 0.2 s, the one-port
rows over 6: until round 3's c2526a7 `range_args` registered each one-port arg set twice, under one
name, so `logs-b2/bench-ranges.json` holds 6 runs of each; load 4.0-6.6); every port in one unit ;
one unit per port:

```
BM_StringRanges: P form       whole ns | R = 1, 2, 4 mode ranges: ratio with Q = 1 ; Q = P
  1 padded         69.1 | 1.06 | 1.12 | 1.26
  2 padded         81.0 | 1.10 ; 1.45 | 1.16 ; 1.50 | 1.31 ; 1.63
  3 padded         87.4 | 1.16 ; 1.75 | 1.23 ; 1.79 | 1.36 ; 1.93
  4 padded        108.6 | 1.38 ; 2.32 | 1.46 ; 2.36 | 1.63 ; 2.48
  1 own modes      71.2 | 1.36 | 1.49 | 1.75
  2 own modes      87.0 | 1.60 ; 1.66 | 1.69 ; 1.80 | 2.01 ; 2.15
  3 own modes     104.0 | 1.49 ; 2.29 | 1.54 ; 2.35 | 1.68 ; 2.50
  4 own modes     124.6 | 1.34 ; 2.27 | 1.39 ; 2.31 | 1.56 ; 2.43
BM_RangeKernels: P form       whole ns | R = 1, 2, 4 mode ranges: ratio with Q = 1 ; Q = P
  1 padded         43.1 | 1.17 | 1.22 | 1.32
  2 padded         49.7 | 1.19 ; 1.29 | 1.25 ; 1.35 | 1.38 ; 1.54
  3 padded         67.8 | 1.04 ; 1.38 | 1.06 ; 1.39 | 1.14 ; 1.44
  4 padded         72.9 | 1.38 ; 1.68 | 1.48 ; 1.74 | 1.70 ; 2.11
  1 own modes      58.5 | 1.41 | 1.49 | 1.67
  2 own modes      73.7 | 1.36 ; 1.51 | 1.42 ; 1.57 | 1.66 ; 1.81
  3 own modes      86.2 | 1.43 ; 2.15 | 1.46 ; 2.14 | 1.77 ; 2.43
  4 own modes     104.9 | 1.37 ; 2.18 | 1.39 ; 2.22 | 1.58 ; 2.45
```

On one core the string-level split costs 6-101% with every port in one unit and 45-150% with one
unit per port (the kernels alone, this run: 4-77% and 29-145%): each port-range unit reads every
slot again, each unit decides its pass and is a call, and on own modes each pass ends in a scalar
tail.

**Open questions and points for review:**
- *Nothing checks a partition or a split string's eligibility* (the kernels', the segment units' and
  the per-bank units' preconditions). A mode range whose bound is off a chunk of `lanes_for<P>()`
  breaks the step on blocked columns, a layout segment's (its units) and a layout string's own bank
  (its per-bank units): a unit addresses each chunk from the start of the block that holds the
  chunk's first slot, so it reads the state of slots outside its range and, in the apply, writes q
  and v there (a race once threaded), stores in its own slots of dv the increments of other slots,
  and leaves slots of its range unstepped; a range that ends inside a chunk without the scalar tail
  (a padded segment) skips its last slots too. On contiguous columns (an arena string's bank) an
  off-chunk bound gives the whole kernel's bits: a slot's work does not depend on its lane. Round 2
  measured it (`check-r2/logs/r2_offchunk.log`): 45-46 of 46 checks differ on the padded segment and
  on the blocked bank, 0 on the contiguous one. Ranges that do not cover the slots (a layout
  segment's padded length, a bank's `modes()`), or ports that a port partition leaves out, go
  unstepped. P3.5 proper's job plan must refuse all of these when it is built, with a string bank
  that has one-port elements, sleep enabled or more than four ports, and a sub-stepped string.
  Empty ranges, mode or port, are allowed since round 1 (056973d): they do nothing, wherever they
  lie, and a pass's first unit is the one whose range holds slot 0.
- *The API beyond the plan's list, for code review* (the plan settles names there): the string-wide
  helpers a fold unit calls (`StringLayout::segment_free_terms`, `segment_apply_efforts`;
  `CBString::keep_efforts` and `ModalBank::keep_efforts`); the per-bank units' `nx`, which states
  beta's handling at the bank (the caller's row read at the ports [0, nx), the slots from nx on
  zeroed by the unit that holds them); and the test queries (`segment_dv`, `segment_next_free`,
  `segment_fresh`, `solved_effort`, `free_increment`).
- *Where the whole-segment cases write.* An audited or non-finite apply runs whole in the first
  mode-range unit, so its end flows, next free sums, fresh byte and audit are written in the
  mode-range phase (R4s), not the port-range phase (R5). The plan's reader, X6, reads `flow_end`
  after C_5; P3.5 proper's phases must keep every reader of those rows after C_5.
- *What a serial test cannot see.* A whole-segment body run by every mode-range unit writes the same
  values several times (idempotent serially, a race when threaded), and the per-bank apply's
  `touch()` is unobservable when the free pass's has already cleared the byte: P3.5 proper's TSan
  runs see the first. Round 1's mutants E3 (the free pass's non-finite body by any unit with
  m0 = 0) and S2 (every port unit setting the fresh byte) survive the serial tests for that reason.
- *Where M23 shows* (corrected in rounds 1 and 2): the constructed lanes of -0 need fast FMA
  (unfused, each tiny product rounds to -0 on its own, and +0 plus -0 is +0, with IEEE subnormals
  or under flush-to-zero); under flush-to-zero, though, two products whose exact sum is a negative
  subnormal form a lane of -0 fused or not. Lanes built so show the padding's +0 on any target,
  x86-64's SSE2 floor included, under flush-to-zero only, in both halves of M23: the apply's
  port-range units by the end flows (`check_flushed_lanes` in `test_mode_ranges`, 694854f;
  `Config::flushed_lanes` in `test_string_ranges`, 724be70), the free pass's by the free sums with a
  known effort (`check_flushed_lanes`' free sums, 7c728db; beta's free flow on
  `Config::flushed_known`, 8bbe50c). Before round 2 only the end flows were built so, and M23 in the
  free pass survived unfused. With IEEE subnormals and no fast FMA no lane of -0 forms (and no sum
  is -0, so a lost -0 cannot occur there), and with one port, where a string has no known effort, a
  free unit that skipped the padding gives the run's bits.
- *x86-64 was compile-checked only* (SSE2 and AVX2+FMA, `-Werror`): CI's Linux jobs are the first to
  run `test_string_ranges` and `test_mode_ranges` there, and their `_avx2` builds. The same for the
  guard's scalar budgets of round 1 (737c72c): checked here natively with Apple clang 21 (-O2, -O3)
  and GCC 16 (-O2), and on x86-64 objects built here with Apple clang 21 and clang 23 (the closest
  entry 4 instructions under its budget); CI's compilers (macOS 15's Apple clang, clang 18 and 20,
  GCC 14) run them first.
- *The guard's twins at AVX2 with FMA* (round 3's note; it predates the range form): built for
  x86-64 at AVX2 with FMA (Apple clang 21, -O2 and -O3), where the multiply-add fuses and a pair of
  twins should compile alike, 4 of the 32 range twins differ (`free_mode_range`'s blocked bank
  against the contiguous one: one port, double 23 vector instructions against 39 and float 24
  against 34, and both types with four ports), and 27 of the 80 older twins (the whole kernels' and
  idle's). No CI job builds the guard at `PM_SIMD_LEVEL=avx2` with a toolchain that fuses (Linux
  clang does not, and Intel Macs are dropped), so no check runs there; GCC on x86-64 was not
  checked. Left for you: whether the guard should require its twins at AVX2.
- *The tests' files* (builder 1's point): `test_mode_ranges.cpp` and `test_string_ranges.cpp`, not
  `test_simd.cpp` as the plan's Files list says (inlined there, the range form's instantiations made
  `test_simd.cpp` compile in 198 s against 65 s).
- *The port-range units have no exact twins in `simd_guard`* (builder 1's point): GCC 16 and clang
  vary a few scalar tail instructions between their blocked and contiguous forms; their minimum
  vector counts and, since round 1, their scalar budgets guard them (the minima alone passed a
  scalar main loop in the per-bank units).
- *The whole kernels' per-bank guard entries have no scalar budget* (found in round 1's fixes; it
  predates the range form): planted at width 1 (Apple clang 21, -O2), the float per-bank entries of
  `free_modes` and `apply_modes` kept about half their vector instructions, enough for their minima,
  with 4-12 times their scalar ones, and passed (16 of 32 per-bank `free` entries, 12 of 32
  `apply`). The range form's units have budgets now (`tail_sums_budget`, `tail_modes_budget`); the
  same for `free_modes` and `apply_modes` is a small follow-up, left for you since it changes the
  guard of kernels this PR does not touch.
- *The kernel tests' h = 0.5* (round 1's note): a power of two, so h v is exact there, and a mutant
  that fixed h to 0.5 in the next increment (round 1's K13) is caught by `test_string_ranges` (a
  real h) and not by `test_mode_ranges`.
- *The fused apply's port-range units hold a chunk's vectors in one pass* (builder 1's point), not
  `step_modes`' register-bounded passes: no spill on NEON; at x86-64's SSE2 floor (16 registers) the
  two-port double sums may spill, speed only, unmeasured.
- *Leg B counts an expected failure's exit status*: `mutant_M6a_straggler` returned 3 or 42 from run
  to run (its failure path is timing's), which `digests.py compare` lists as a difference and which
  makes `run.sh` exit 1; comparing an expected failure as failed, whatever its code, would remove
  the noise. Left for you (tooling, not this PR).
- *What a split costs on one core* (above): its units take 1.06-2.50 times the string's whole step
  when they run one after another; a split pays only when its units run on several participants,
  which P3.5 proper's cluster units measure.

**Round 1** (adversarial, at 7174bd7, 2026-12-20; `notes-check-r1.md`, `check-r1/`): three code
defects and three in the write-up, fixed in one batch, a failing test first for each code defect
(`notes-fix-r1.md`, `fix-r1/`, `logs/fix-r1/`):
- *An empty first mode range made two units "first"* (code): the first unit was tested as m0 == 0,
  while every documented bound admits [0, 0) (builder 1's `range_bounds` gives one first when a
  string has fewer chunks than ranges), so in {[0, 0), [0, L), [L, slots)} the audited apply ran
  twice (12-19 of 26 checks differed in round 1's scenario), and the fused non-finite apply too.
  Fixed in 056973d: the first unit is the one whose range holds slot 0 (m0 = 0 < m1), the fresh
  byte's writer the port-range unit holding port 0 (a0 = 0 < a1); an empty range, mode or port,
  does nothing wherever it lies, as the three headers' bounds now say. The new partitions with
  empty ranges failed on the code before it (2,566 of 105,522 checks per type and section; 2,410 of
  14,766 in the random set) and pass after it.
- *Three of the four sum paths never gave a whole-kernel -0 in the tests* (code): a port-range unit
  that added +0.0 to its next free sums, its fused end flows or its sums with no tail passed both
  test files (K4a, K4b, K4c). Fixed in 694854f: a second construction of lanes of -0 (q = +0,
  v = +tiny, ndk = -1/2, ncq = -0, x = -1) beside the first, on padded segments with and without
  padding and on banks with and without the tail; every sum path's whole-kernel sums of -0 counted,
  and required where the multiply-add fuses; at the string level the constructed lanes on 8 whole
  chunks with no padding. K4a-c are caught.
- *`simd_guard` passed a scalar main loop in the per-bank port-range units* (code): their entries
  had no scalar budget. Fixed in 737c72c: `tail_sums_budget` on the per-bank port-range entries and
  `tail_modes_budget` on the per-bank mode-range ones, whose plants at width 1 passed as well
  (`free_mode_range` 30 of 32 per-bank entries, `apply_mode_range` 22 of 32); the plants now fail
  (the table above).
- *"Without fast FMA no lane of -0 forms"* (write-up): false under flush-to-zero, where two products
  whose exact sum is a negative subnormal give -0, fused or not. Corrected in this entry, in
  `test_string_ranges.cpp` and in builder 2's notes; such lanes are built at the kernel level
  (694854f) and the string level (724be70), so M23 in the apply shows under flush-to-zero on every
  target (in the free pass only since round 2: below).
- *Coverage claims beyond the tests* (write-up): `simd_guard.cpp`'s "fails both" and "their minima
  guard them" (737c72c), and the range form's ENFORCED lines on "signed zeros included", which now
  name what checks the zero signs (694854f, 056973d).
- *Plan labels unglossed in the core docs* (write-up): `mode_kernels.hpp`'s "L0" and
  `string_layout.hpp`'s "P3's question 4(e)", glossed in 056973d.
- The batch's checks: before each commit (ctest 567: 566 passed, 1 skipped; pytest 612 passed, 2
  skipped); 056973d's Leg B and A/B (the table); on the final code, `scripts/ci_local.sh`: gcc (GCC
  16, `-Werror`) 567 tests, release (`-Werror`) 567, float 565 and asan (ASan and UBSan, Debug) 564,
  all passed; embedded: the three firmware ELFs build, and the nm check finds no pthread,
  `std::thread`, atomic wait or 64-bit atomic in any; lint: clang-format clean, clang-tidy warnings
  only, none on round 1's lines.

**Round 2** (adversarial, at d7248b5, 2026-12-20; `notes-check-r2.md`, `check-r2/`): one code
defect (in the tests) and two in the write-up, fixed in one batch, the code defect's tests failing
on its mutants first (`notes-fix-r2.md`, `fix-r2/`):
- *Without fast FMA the tests checked no -0 on three sum paths and missed M23 in the free pass*
  (code: tests). The round built both test files unfused on arm64 (`<cmath>`, then fp.hpp's
  fast-FMA macros undefined: kFastFma false, SSE2's arithmetic on NEON's widths; libpm_core holds no
  kernel, bank or layout symbol). The constructed lanes of -0 need a fused multiply-add, and round
  1's lanes that flush to -0 reached only the end flows of a padded segment's own modes, so K4a,
  K4b, K4c and M23 in the free pass survived both files there, in both sections: the arithmetic of
  x86-64's SSE2 floor (CI's linux-clang, linux-gcc, float and sanitizer jobs) and of clang's AVX2
  builds on Linux. Fixed in 7c728db and 8bbe50c: at the kernel level two constructions whose lanes
  flush-to-zero turns -0 from a sum of two exact normal products, fused or not (`flushed_end`,
  `flushed_free`), their whole-kernel sums of -0 counted per sum path and required under
  flush-to-zero on every target, and `check_flushed_lanes`' free sums with a known effort; at the
  string level the round's three constructions: the end lanes on 8 whole chunks too, the next lanes
  (`Config::flushed_next`), and the free lanes with a known effort and beta's flow_now -0
  (`Config::flushed_known`), here in groups of eight modes, so that set_state's dot and the kernels'
  lanes both flush, for two to four ports (the round's reached flow_now -0 with two ports only);
  their reference values of -0 counted and required under flush-to-zero. On the emulation every K4
  mutant is now caught by both files, and M23 in either pass by `test_string_ranges` (the table);
  the real code passes natively, unfused, with GCC 16 fused and unfused, and on the scalar backend.
- *"The lanes that flush to -0 catch M23 on every target" held for the apply only* (write-up):
  `test_string_ranges.cpp`'s header and `check_flushed_witness`, `test_mode_ranges.cpp`'s header,
  this entry's "Where M23 shows" and round 1's bullet. Made true by the fix, and each statement now
  names the construction that shows each half (the end flows: the apply; beta's free flow with a
  known effort: the free pass); with one port no known effort exists, and a free unit that skipped
  the padding gives the run's bits.
- *Contract statements that claimed more or less than the code* (write-up): `modal_bank.hpp`'s
  INVARIANT claimed the units' bits for every one- to four-port bank; it now names the banks the
  units accept (no one-port element, sleep disabled, awake) and partitions on the kernels' chunks,
  and `string_layout.hpp`'s, which claimed any partition, partitions on whole blocks (4471081,
  comments only: `docs_check.py` finds the same code). The open question above now says what an
  off-chunk range does on each form. A comment with the claim and the method above each of the
  seven range test cases (`docs/CODE-DOCS.md`, section 6), in 7c728db and 8bbe50c.
- The round's other checks found nothing more: a fuzz of random scenarios, partitions, unit orders
  and paths (17,760 steps and 35,520 checks per type and section, on NEON, the scalar backend, the
  emulation and GCC 16: 0 differences), its own mutants (another tree for the next sums, a free flow
  plus +0.0 on the layout and per bank, a port unit ignoring the audit: caught; the fresh byte
  written by the unit holding the last port and the touch by the unit holding the last mode
  survive, equivalents with one writer each), the guard's budgets and round 1's A/B table.
- The batch's checks: before each commit ctest (dev; 567: 566 passed, 1 skipped) and pytest (612
  passed, 2 skipped); the two range tests natively, on the unfused emulation, with GCC 16 fused and
  unfused and on the scalar backend, and compiled for x86-64 at SSE2 and at AVX2 with FMA
  (`-Werror`); 4471081's Leg B (the table); on the final code `scripts/ci_local.sh`'s gcc, release,
  float, asan and lint jobs, all passed (the tests paragraph).

**Round 3** (adversarial, at 4198b47, 2026-12-20; `notes-check-r3.md`, `check-r3/`): two code
defects, both in the tests, and two in the write-up, one of them a nit, fixed in one batch, each
code defect's test failing on its mutants first (`notes-fix-r3.md`, `fix-r3/`):
- *No rig had port rows wider than the split string's ports* (code: tests). Every layout in
  `test_string_ranges.cpp` had capacity ports P, so its rows had stride P (`pw_` = P, `iw_` = P -
  1), while real layouts are wider (`Capacity::ports` defaults to `kMaxPorts`; T21's damped strings
  put two-port strings beside three-port ones). Six mutants that index the rows by the segment's P
  passed (R1-R6, the Mutants row); in a real scene such a unit would read and write another
  segment's rows. Fixed in 59cd8b5: `Form::layout_wide`, the split string (one to three ports) in a
  layout of capacity four between a four-port string and a one-port one, with the designed modes and
  the constructed lanes of -0, every mode partition; the snapshot takes each string's own ports. The
  stride-P rigs stay (a row written past P lands in the next segment's there).
- *The test of the efforts in T never decided a step* (code: tests). The one effort finite as a
  double and infinite in float (1e39) was in step 17, audited: its apply ran whole because of the
  audit, and its free pass had no 1e39; every other non-finite effort is non-finite as a double
  too. So decisions that tested the doubles passed (F1-F3, the Mutants row); such a unit runs the
  split kernels with an infinite effort over the padding, which keeps the NaN through
  `ModalBank::clear()`, so the string's flows stay NaN after a reset (`check-r3/logs/r3_persist.*`).
  Fixed in 99ada6a: steps 23-28 (the Level 0 row), each after a reset; the reference's whole passes
  that only the test in T takes counted per port count, required in float (free passes with two to
  four ports, applies with one to four) and absent in double.
- *Coverage claims the two gaps made untrue* (write-up): `test_string_ranges.cpp`'s header ("and,
  audited, 1e39 ..., so the whole-segment bodies run", "23 steps that take every decision a pass
  makes", and "a non-finite or audited step split" among its caught mutants, which held for NaN and
  infinite efforts only), this entry's Level 0 row ("every decision: ... 1e39 efforts"),
  `string_layout.hpp`'s INVARIANT and ENFORCED (the units' bits for a segment of any layout,
  credited to a file whose rows were all P wide) and the rig comment ("the row stride is P"), which
  gave the choice without its limit. Corrected with the fixes (59cd8b5, 99ada6a, 01a275c and this
  entry): each names the steps where only the test in T decides (23-28, step 17 whole because it is
  audited) and the rig whose rows are wider than the ports.
- *`BM_StringRanges` and `BM_RangeKernels` registered every one-port arg set twice* (write-up, a
  nit): `range_args` looped Q over {1, P}, which is {1, 1} with one port, so the 16 one-port names
  ran twice (6 runs each in `logs-b2/bench-ranges.json`) and their rows in the table above are
  minima over 6 runs, not 3. Fixed in c2526a7: Q = P is registered only with two or more ports (100
  range benchmarks, from 116 with 16 doubled); the benchmark paragraph says so. The table's numbers
  are otherwise right (the round recomputed them from the JSON).
- The round's other checks found nothing more: its overflow scenario and the whole file at
  capacity four on the real code (NEON, the scalar backend, the unfused emulation, GCC 16, ASan and
  UBSan: 0 differences); round 2's fuzz with 400 new seeds on stride-P and stride-4 rigs (177,600
  steps and 355,200 checks per type and section, 0 differences); the guard compiled for x86-64
  (Apple clang 21; SSE2 and AVX2 with FMA; -O2 and -O3): all 228 range entries within their minima
  and budgets (its note on the twins at AVX2 is an open point below); the benchmark table against
  its JSON; every core hunk since f53a70a an addition or a comment, with no other core caller of the
  range form; the new core docs true to the code. Its equivalent mutants: F6, F7 and F7b (an effort
  term with efforts that round to +-0 can only turn an increment of -0 into +0, which occurs only
  with v = +0, so v+ is +0 either way) and C2 (with a non-finite known effort every own-mode sum is
  non-finite, and the padded sum differs only in zero signs).
- The batch's checks: before each commit ctest (dev; 567: 566 passed, 1 skipped) and pytest (612
  passed, 2 skipped); `test_string_ranges` natively, on the unfused emulation, with GCC 16 fused and
  unfused and on the scalar backend, and compiled for x86-64 at SSE2 and at AVX2 with FMA
  (`-Werror`); round 3's nine mutants against the file before and after each fix, natively, and
  against the final file on the unfused emulation; `pm_bench`'s list of range benchmarks before and
  after c2526a7; 01a275c's Leg B (the table); on the final code `scripts/ci_local.sh`'s gcc,
  release, float, asan and lint jobs, all passed (the tests paragraph).

Renders: none (the range form adds no sound).

### P5b's follow-up: the A6 idle path on layout strings, explicit kernels (ADR-0003 6.2, 6.3) — merged as 38ca162 (PR #7)

Branch `m3/p5-idle` from `milestone/m3` at 947a227: 0f8f2a4 (`simd::narrow`), 07e8125 (the
kernels), bf4159c (`lifted_idle`'s map on the layer, after the local CI's rtsan job); the commits'
messages have the details (their "nothing else moved" is corrected under Benchmarks below). P5b
left one regression ("Decision 3 on this branch" in its entry): the A6 group's idle host step on
layout strings, `BM_SubstepIdleLayout/1/x`, x1.04 with the dampers lifted and x1.14 resting against
P5a (e1d1bd1). Only the tests build layout strings in A6 groups today; A5's piano builder may.
Evidence in `artifacts/m3/p5-idle/` (`notes.md`, `asm/`, `profile/`, `level0/`, `bench/`, `logs/`,
`tools/`; the verification's round 1 in `verify-r1/`).

**Why** (Apple clang 21 -O3; -O2 the same counts):
- `fused_idle`, the engaged dashpot's pass, was scalar code written for the vectorizer. In both
  addressings its four-lane loop compiled to a two-iteration loop at two lanes whose partial sums
  were stored and reloaded every chunk. On blocked columns the chunk loop also computed its offset
  and reloaded spilled pointers (175 instructions per four modes against 160), and the tail stayed
  scalar where the contiguous one was vectorized: 26 vector floating-point instructions against 49
  in `fused_idle_row<double, 3, 2>` (builder 2 counted 22 and 43), 37 against 71 in float.
- The lifted commit's loop (`with_modes`) read each weight of a layout string through its
  `ModeColumn` (the column's fields and address per mode and port), and in both forms accumulated
  the port sums in memory.
- Sampled (`sample`), the shares of the step stayed e1d1bd1's (resting: the pass 59%, the flows
  21%; lifted: the commit's loop 61.5% against 58.8%), of a step 14% and 4% longer.

**What**:
- `simd::narrow` (0f8f2a4): two vectors' double lanes rounded to float, `widen_lo` and `widen_hi`'s
  inverse, on NEON, x86 (SSE2, AVX2) and the reference, so that a kernel in double stores the
  float configuration's states through the layer.
- `core/include/pm/junctions/substep_idle.hpp`, the idle commit's passes, out of
  `cluster_substep.hpp`. `fused_idle` is written with the SIMD layer: a chunk's four lanes are two
  vectors of two doubles, the partial sums stay in registers, the efforts' loops are unrolled where
  K is known (K <= 4; GCC 16 had kept three or four as a loop); each lane makes the scalar code's
  operations in its order, T's rounding through `simd::narrow`, the lanes combined by
  `simd::reduce_tree`, and the tail is one scalar loop on base pointers moved to its chunk, the same
  in both addressings. Its chunk loop: 98 instructions on contiguous columns and 109 on blocks,
  from 160 and 175. `lifted_idle` (bf4159c): the same map on the layer, with the products its sums
  take, and the sums as scalar chains in mode order taken lane by lane (their order is the per-mode
  path's); the chunk's offset found once, the sums in registers, out of line per port count.
  07e8125 had left its map to the vectorizer, which LLVM 23 vectorized one way on contiguous
  columns and another on blocks in one float form (the rtsan job's `simd_guard`: 14 vector and 74
  scalar instructions against 34 and 48). `substep_idle_commit` calls both with `kernels::Contig`
  on an arena bank and with a layout string's `ModeOffsets`.
- Tried and dropped: the block size at compile time for the blocked forms (the chunk loop grew to
  132 instructions, no gain).

**Level 0** (ADR-0003 2.1, a NaN compared as a NaN, no `LEVEL0_ZERO_SIGNS`; `scripts/level0/run.sh
947a227` from this branch, the code tree bf4159c's; `level0/<run>/`; 07e8125's tree gave the same,
`level0/07e8125-*`):

| Build | Result |
| --- | --- |
| Apple clang 21 -O2 (RelWithDebInfo), with the renders | 475 tests in common identical in every bit in double and in float: 0 differ in value, 0 in NaN bits alone, 0 in zero signs alone, every test passing in both trees; 765 844 828 kernel passes hashed in double and 756 932 198 in float in each tree; the base against itself identical; the 3 new cases added and passing; the 17 render records identical in every bit |
| Apple clang 21 -O3 (Release) | the same: 475 identical in every bit in double and in float, the same pass counts |
| LLVM clang 23.1.7 -O2 | the same: 475 identical in every bit in double and in float, the same pass counts |

A first run (`level0/first-*`) differed in one record alone, in every build: `simd_guard`'s, which
gained the digest hook's empty record ("0 passes") because `substep_idle.hpp` then included
`substep.hpp` and with it the hooked `modal_bank.hpp`. The header now keeps its own limits
(`cluster_substep.hpp` checks them against `SubstepString`'s) and includes only the kernels'
headers; the release build's idle passes, commit and relation were instruction for instruction
what they had been (64 functions, double and float), so the 5-round benchmarks below stand.

**Tests**:
- `test_substep_idle` (new; 3 cases, 154 028 assertions): (1) the passes on blocks laid out as
  StringLayout's (4 and 8 modes per block, the layout's stride and an odd one) against contiguous
  columns, against a frozen copy of 947a227's code (`legacy_substep_idle.hpp`) on both
  addressings, and against their reference-type instantiations, bit for bit: P = 1-4
  (`fused_idle`) and 0-4 (`lifted_idle`), N = 0-25 (every N mod 8), K = 1-4 and 6, audited or not,
  from random, signed-zero, subnormal and non-finite values, IEEE and flush-to-zero, double and
  float: 149 760 cases, 0 differ, no block element outside the modes' q and v written; (2) two zero
  states by hand; (3) A6 groups of StringLayout segments against arena strings in the cluster,
  every state, flow and audit each host step: interior ports 0-3 (8-mode blocks for 0 and 1, 4-mode
  for 2 and 3), N = 1-24, engaged and lifted, K = 2 and 5, from random, all-zero (either sign) and
  all-subnormal states, IEEE and flush-to-zero, double and float: 4 032 configurations, 96 768
  steps, 0 differ, every step idle.
- `test_simd`: `narrow` against the reference on every native double type, IEEE and flush-to-zero.
- `simd_guard`: 384 checks (200 before), 0 failed, under Apple clang 21, GCC 16 and LLVM 23 (the
  rtsan build): `fused_idle` at P = 1-4, K = 1-4 and run-time K, K = 2 audited, contiguous and
  blocked (twins), with its minimum vector instructions per chunk; `lifted_idle` at P = 0-4,
  audited or not, with its minimum on both forms and no twin (its chains are scalar code, which
  the compiler may vectorize in part, alike or not in its two forms). The checker counts NEON's
  narrowing conversions as it counts the widening ones.
- Mutants, each build forced (make compares whole seconds here): 19 of the kernels each fail
  `test_substep_idle`, 5 at the cluster's call sites and chunk offsets its cluster case
  (`tools/mutants.py`, `mutants_cluster.py`).
- ctest (dev) 480/480 and pytest 556 passed, 2 skipped, before each commit (0f8f2a4's on a tree
  with 07e8125's changes too); clang -fsyntax-only -Werror for x86-64 (SSE2, AVX2 + FMA), the
  scalar backend and float; `test_substep_idle` and `test_simd` pass on the scalar backend.

**Verification** (the policy of 2026-12-08: adversarial checks of the numerics on used paths, at
most three rounds, another only for a defect in the code). The builder's own checks came first: the
frozen-copy comparisons, the cluster case, the mutants, Level 0 in three builds, and a reading of
every lane's operations against the frozen copy (operand order, a negation folded into FMLS or
VFNMADD, the rounding through `narrow`, the tree). No defect in a value; two findings in the code,
each fixed and checked again: the first Level-0 run's record (above: a header's includes), and the
first local CI's rtsan job, whose `simd_guard` found 07e8125's `lifted_idle` compiled one way on
contiguous columns and another on blocks by LLVM 23 (its map left to the vectorizer; bf4159c puts
it on the layer). Round 1, an independent verifier at 83c315a (bf4159c's code; `verify-r1/`),
found no defect in the code:
- Level 0 by its own harness (`verify-r1/l0h/`): A6 groups of StringLayout strings and of arena
  strings with 1-4 bank ports (no interior port; the hammer, the damper, or both; the two and a
  pickup), four interior ports on arena strings, K = 1-6 and 16, 1-35 modes per string and the
  physical counts of the 43, 60, 84 and 89 keys, the dampers resting and lifted with their
  transitions, restrikes, from signed-zero, subnormal, moderate, ringing and non-finite states,
  audited and plain steps, 600 host steps each; per configuration a digest of every bit of every
  mode's q and v, every port's flows, each bank's energy, every group string's step record, the
  contacts, the audit and the host energy at every host step (a NaN hashed as one value). Built
  from 947a227 and from this branch with Apple clang 21 -O2 and -O3, LLVM clang 23 -O2 and GCC 16
  -O2, and run in double and float with IEEE subnormals, with flush-to-zero, and with
  flush-to-zero set after subnormal states were stored: 24 combinations of 9 260 configurations
  each, 0 differ. Its first version (8 360 configurations) caught each of five mutants of the
  kernels (another reduction tree, the lifted energy chain reordered, the jump unfused, a partial
  sum started at -0, the lifted tail's offset contiguous on blocks): 37 to 7 960 configurations
  differ.
- The asan job (LLVM 23, ASan + UBSan, Debug): 477/477, no report. The dev preset's ctest 480/480;
  pytest 556 passed, 2 skipped.
- `simd_guard` 384/384 under Apple clang 21 -O2 (dev) and -O3 (release), LLVM clang 23 -O2 and GCC
  16 -O2 (`test_simd` and `test_substep_idle` passing in the last three), and sensitive to a
  scalarized kernel: `fused_idle` and `lifted_idle` instantiated on the reference type fail 21
  checks, 184 with auto-vectorization off, where the kernels as committed pass all 384.
- The benchmarks reproduced, and the whole suite measured at the final code (below).
- Its write-up findings, fixed together afterwards: the benchmarks' "nothing else moved", which
  rested on 103 rows measured at 07e8125 (below); a comment in `test_substep_contract.cpp` that still
  placed `fused_idle` in `cluster_substep.hpp`; and this paragraph, which said no separate verifier
  had run.

**Benchmarks** (release, Apple clang 21; minima, and the per-round ratio's median [range]; load
from other work on the machine too). Which code each row was measured at: the builder measured 25
idle rows at bf4159c's code (the table and the first two items below) and 103 rows of 13 families at
07e8125's (the third); the verification's round 1 measured the whole suite at the final code (the
fourth). The idle rows of the final code: 6 interleaved rounds of eight builds, 947a227, e1d1bd1
with `BM_SubstepIdleLayout` applied, 07e8125 and bf4159c, each in double and float, load 2.7-4.0
(`bench/focus3-table.txt`):

| Benchmark (µs per block) | 947a227 | e1d1bd1 | After | After / 947a227 | After / e1d1bd1 |
| --- | --- | --- | --- | --- | --- |
| `BM_SubstepIdleLayout/1/0`, layout, lifted | 86.58 | 83.08 | 63.85 | x0.732 [0.703-0.746] | x0.765 [0.751-0.802] |
| `BM_SubstepIdleLayout/1/1`, layout, resting | 52.96 | 46.55 | 39.19 | x0.746 [0.715-0.767] | x0.837 [0.820-0.874] |
| the same two, float | 86.14, 54.35 | 83.16, 48.37 | 67.23, 43.49 | x0.784, x0.799 | x0.806, x0.895 |
| `/0/0` and `/0/1`, arena, lifted and resting | 83.16, 47.40 | 83.45, 46.94 | 62.14, 35.22 | x0.750, x0.743 | x0.750, x0.756 |
| the same two, float | 83.40, 48.52 | 83.43, 47.54 | 65.46, 39.06 | x0.789, x0.808 | x0.786, x0.821 |

- The damped sub-stepped keys (arena strings) against 947a227: idle, dampers resting
  (`DampedSubsteppedKey/note/K/0`) x0.768-0.908, float x0.805-0.973; lifted (`/1`) x0.746-0.860,
  float x0.776-0.874; the undamped C7 key's idle block (`SubsteppedKey/K/0`) x0.950-0.971, float
  x0.919-0.925.
- bf4159c against 07e8125: double level (the lifted rows x0.985-1.010); float x1.045-1.061 on the
  43 and 60 keys' lifted blocks and `BM_SubstepIdleLayout/x/0`, level on the others (question 4).
- At 07e8125's code only, against 947a227 and e1d1bd1 (5 interleaved rounds of six builds, 103
  rows of 13 families, load 2.8-5.9; `bench/table.txt`): the strike windows
  (`DampedSubsteppedKey/.../2`) x0.959-0.996; the lift and engaged commits (`/3`, `/4`), which run
  no changed function, x0.972-1.025, and x0.976-1.016 in a focused A/B of 10 rounds
  (`bench/focus-table.txt`), every range across 1; `ModalBank` x0.978-1.014, the layout runs
  x0.989-0.998, `StringKey` x0.972-1.005, `DamperStrings` x0.969-0.994, `DamperTypical/0` x0.981
  and `/2` x0.977, the pedal, the release, `StrikeMove` and `JunctionPrepare` x0.961-0.998; float
  rows at x1.014-1.026 in code this branch does not change are level in a focused A/B of 8 rounds
  (x0.996-1.012, `bench/focus2-table.txt`). The "nothing else moved" this entry first gave here,
  and the commit messages' (07e8125's and 83c315a's, left as they are), rested on these rows alone:
  `BM_TopChordFF`, whose sub-stepped top keys are undamped and run `lifted_idle` (the pass bf4159c
  rewrote), and the other families (`BridgeKey`, `EngineStub`, `JunctionCluster`, `HostUpdate*`,
  `HostKernel*`, `PianoScaleTwoAxis*`, `Board*`, `Case*`, `FdnTail` and others) were not measured.
  The next item replaces that claim.
- The whole suite at the final code (the verification's round 1: 83c315a's tree, which is
  bf4159c's code, against 947a227, double and float, each round's best of 2 or 3 repetitions;
  `verify-r1/bench/`):
  - `BM_SubstepIdleLayout` again (`A`, 7 rounds of six builds with e1d1bd1's, load 4.0-4.8):
    layout lifted x0.740 of 947a227 and x0.771 of e1d1bd1, resting x0.748 and x0.834; float x0.777
    and x0.807, x0.801 and x0.897; the arena rows x0.744-0.748, float x0.787-0.796, of 947a227.
  - The sub-stepped families (`B`: `DampedSubsteppedKey` and `SubsteppedKey`, 72 rows, 5 rounds,
    load 2.5-4.3), sub-stepped (K >= 1): the damped keys' idle blocks x0.732-0.919, float
    x0.771-0.970; the C7 key's (`SubsteppedKey/K/0`) x0.934-0.959, float x0.921-0.949; the strike
    windows (`/2`, and the C7 key's `SubsteppedKey/K/1`) x0.965-1.021, float x0.960-1.021; the lift
    and engaged commits (`/3`, `/4`) x0.971-1.021, float x0.983-1.036; at the host rate (K = 0),
    every mode, x0.966-1.026, float x0.978-1.033. Three rows had all five rounds above 1
    (`DampedSubsteppedKey/43/0/0` and `/43/4/4` in double, `/60/0/4` in float); in an 8-round A/B
    run with this correction (`F`, each in both types, load 4.3-5.2) they are level: medians
    x0.997-1.004, the three x0.999-1.003, every range across 1.
  - Every other row (`C`: the 139 rows outside the idle and sub-stepped families, 4 rounds, load
    2.5-3.8): medians x0.967-1.036 in double and x0.969-1.038 in float, the median of medians
    x0.999 and x1.001; `BM_TopChordFF` x0.988-1.017 and x0.993-1.008. Twelve rows had all four
    rounds above 1 (five in double, seven in float). In 8-round A/Bs they are level, every range
    across 1: eight of them in the round's `D` (with four more of the highest medians, its twelve
    rows in both types: medians x0.986-1.020, the eight x0.996-1.008; load 2.5-3.3), and the four
    `D` left out in `E`, run with this correction (`HostKernelWoodbury/32/32` in double;
    `PianoScaleCluster/230/48`, `JunctionCluster32Proxy/0/300/48` and `PedalLiftCompat/0` in float;
    each in both types: medians x0.996-1.000, the four x0.996-0.999; load 4.0-5.2).

**Local CI** (`scripts/ci_local.sh -j 6 asan rtsan tsan float gcc lint release`, at bf4159c, each job
in its own build tree, 2 393 s; `ci-final/`). The first run, at 07e8125, passed every job but rtsan
(`ci-first/`: the `simd_guard` finding above).

| Job | Result |
| --- | --- |
| asan (LLVM 23, ASan + UBSan, Debug; T4 at 300 scenes) | pass: ctest 477/477 in 1 054 s, no sanitizer report |
| rtsan (LLVM 23, RealtimeSanitizer, -Werror with -Wfunction-effects) | pass: ctest 478/478, 0 warnings; `simd_guard` 384/384 |
| tsan (LLVM 23, the tsan label) | pass: 11/11 in 536 s |
| float (the float preset, PM_FLOAT) | pass: ctest 478/478; `simd_guard` 384/384 |
| gcc (GCC 16, -Werror) | pass: ctest 480/480, 0 warnings; `simd_guard` 384/384 |
| lint (clang-format, ruff, clang-tidy 23) | pass; clang-tidy's 71 unique warnings, P5b's set (the five of the moved idle code now in `substep_idle.hpp`) |
| release (the release preset, -Werror; Apple clang 21 -O3) | pass: ctest 480/480, 0 warnings; `simd_guard` 384/384 |
| not run here | apple (the dev preset's ctest before every commit), python and python-float (pytest before every commit; the reference renders in the Level-0 run), bench (the measurements above), embedded-m7, fuzz-full, plugins, plugins-rtsan |

**GitHub CI** (PR #7, 2026-12-14): `python-float` failed in `apt-get update` on the runner image's packages.microsoft.com source (403, "no longer signed"), as `embedded-m7` had on PR #3 and #6. Every `apt-get update` in `.github/workflows/ci.yml` now deletes that source first; nothing here installs from it.

**Questions**
1. ADR-0003 6.2 lists the layer's operations ("load, store, broadcast, add, sub, mul, neg, fmadd,
   widen, bit-clear and a fixed reduction tree"); `narrow` is new. Proposed: add it to the list.
   **Decided 2026-12-14** (your answer: "yes"): added to 6.2's list.
2. On layout strings the resting step still takes x1.11 of the arena's (39.19 against 35.22 µs;
   947a227: 52.96 against 47.40, x1.12): the blocked chunk loop (109 instructions against 98) and
   the blocks' other columns in the cache. Both are well below P5a. Left.
3. Not done, a possible next step: the lifted idle relation (`substep_idle_relation`) runs a second
   chain over the modes each step (fa . v + fb . q, about a quarter of the lifted step); the idle
   commit could form it as the engaged path does (`xnext`), the same operations in the same order.
   It changes A6's cached sums and their invalidation, which eight verification rounds covered.
4. In float, `lifted_idle`'s chains: the compiler's SLP vectorizer packs the energy chain with a
   port chain into one vector (an insert and an extract on the loop-carried chain each chunk), x1.05
   on the bigger keys' lifted blocks against 07e8125, where the map was the vectorizer's. Making
   the chains explicit vectors (the two energy chains as a pair, the port chains across ports) would
   fix it; it needs lane zips in the layer. Proposed: a later step, with the layer's operations of
   question 1.

### P5b: the block layout, its strided accessors, four-slot padding, the negated columns, the board's eight-port dot blocks (ADR-0003 P5, 6.3) — merged as b3aa86e (PR #5)

Branch `m3/p5b` from `m3/p5a` at e1d1bd1 (P5a, merged into `milestone/m3` as 190be64, PR #4),
PR #5. It is P5's second half: the rest of ADR-0003 6.3, with the strided per-string accessors 6.3
says its layouts need. Fourteen commits built its Level-0 part: 38bcb68 (the accessors) with
c647f23 (their tests), 9caa24d (the block layout), 2f0f5c1 (the board's dot blocks), c2de75c (a
benchmark of struck strings) and 14b6e60 (P5a's question 8), eb7320f (four-slot padding);
`scripts/level0` for the new call sites (394f0b9, 4d177eb, 2157e71, 4b14897); the guard (6aa1aac,
8ea75e3); a test fix (51fac48). That part held Level 0 (2.1, a NaN compared as a NaN) against
e1d1bd1 in every build checked: Apple clang 21 at -O2 and -O3, LLVM clang 23 at -O2 and x86-64 at
the SSE2 floor under Rosetta, in double and in float, with IEEE subnormals and under flush-to-zero
(the evidence below). Three forms of 6.3 change the sign of some exact zeros against e1d1bd1, never
a value, so they were built apart, on `m3/p5b-neg` (PR #6): the negated columns ($-d_k$, $-c_q$),
four-slot padding without the dropped chunk's zeros, and 4-mode blocks for one and two ports. On
2026-12-13 you approved the first two as Level-1 changes of signed zeros only, merged here
(fc5f69d), and dropped the third (952ddc5). 6.3's first two rows are amended to what is built:
blocks of the kernels' own chunk (8 modes for one- and two-port segments, 4 for three and four),
and every segment padded to its kernels' chunk, four-port segments included.

**Your decisions (2026-12-13)** on the review brief's four decisions: "every decision/recommendation
looks good except 2, can you elaborate on that one?" and, after the explanation of the second,
"let's go with (a)". They decide all thirteen questions below, and the work they asked for has
landed: decision 3's in 50adb12, decision 4's (question 7) in 0c8ff15 and 00164f3 ("Decision 3
on this branch" and "Question 7 on this branch" below).

| Decision | Questions | Landed |
| --- | --- | --- |
| 1. The negated columns (1582418) and four-slot padding without the dropped chunk's zero (9bbcddb), approved as Level-1 changes of signed zeros only: every value unchanged | 4, 6, 11, 12 | `m3/p5b-neg` merged (fc5f69d), with `scripts/level0`'s zero sum (0d86ea2, d945e10) and 30760be's comments and tests; ADR-0003 2.1, and 6.3's heading and second and third rows, in the approved wording with the additions listed below (8dbe0ab) |
| 2. Option (a): one- and two-port segments keep their 8-mode blocks, and 6.3's first two rows are amended: each kernel chunk of a segment (4 or 8 modes) as one block, and each segment padded to its kernels' chunk, four-port segments included | 1, 2, 13 | 4d7034c, which came with the merge, reverted (952ddc5); 6.3's first two rows (8dbe0ab) |
| 3. `BM_StrikeMove/0`'s 20% fixed now, as a Level-0 step: a chunk-wise `column_dot` and a blocked form of `ModalBank::with_modes` (each chunk's modes are contiguous, so a chunk of 8 is one of `simd::dot`'s lane vectors and two chunks of 4 make one: the same lanes and order) | 9 | 69ccc64 (`BM_SubstepIdleLayout`, the A6 group's idle step on layout strings) and 50adb12 (the chunk-wise `column_dot`; `ModalBank::with_mode_runs`, the blocked form, with `prepare()`'s Y0 sums through it): Level 0 against 1ff8298; `BM_StrikeMove/0` x0.84 against 1ff8298's code, x0.997-1.012 against e1d1bd1 (float x1.036-1.046) |
| 4. The rest as proposed: 14b6e60 kept (3); the C++ round trip stands in for the bindings' (5); `scripts/level0`'s blind spots fixed and the digest-patch generators moved into it, before P3 (7); the 1-3% on the arena path accepted (8); eight-port dot blocks on every backend (10, option (a)) | 3, 5, 7, 8, 10 | 3, 5, 8 and 10 change nothing; 7: 0c8ff15 (`digests.py`: an added test that fails fails the comparison; a test name two binaries register keeps a record per binary) and 00164f3 (`make_patch.py`, the one generator of `kernel_digest.patch`; its `--check` runs first in `run.sh` and in pytest) |

**Decisions 1 and 2 on this branch** (`artifacts/m3/p5b/decisions/`: `logs/`, `level0/`, `bench/`
and `tools/`):

- The merge (fc5f69d) has 830b552's tree, so the approved step's subsection below holds for it.
  The revert (952ddc5) brings the code back to 9bbcddb's: `core/` differs from 9bbcddb in comments
  alone (30760be's and ea9032e's, and the revert's, which cite the approval and the amended rows).
  One test needed more than the revert: 30760be's "with IEEE subnormals a padded run turns an end
  flow of -0 from underflowed products +0" used 4d7034c's `chunk_slots`, which `block_modes`
  replaces, the same 8 or 4. The guard twins every blocked kernel with the scalar tail again, 32
  twins in 200 checks (4d7034c had twinned only the three- and four-port ones, whose tails alone
  then lay in one block).

Level 0 at the revert's code (`scripts/level0/run.sh` from this worktree, the head's tree against
each base: every ctest test but `fuzz-full` in its own process, in double and in float, with IEEE
subnormals and the suite's flush-to-zero sections, each test's exit status and kernel-pass digests,
a NaN compared as a NaN, the base run twice; the renders under `DenormalGuard`; `level0/<run>/`):

| Against | Build | Result |
| --- | --- | --- |
| 830b552, `m3/p5b-neg`'s head (4-mode blocks) | Apple clang 21 -O2 (RelWithDebInfo), with the renders | 473 tests identical in every bit in double and in float: 0 differ in value, 0 in NaN bits alone, 0 in zero signs alone, every test passing in both trees; 765 806 428 kernel passes hashed in double and 756 893 798 in float, as many in each tree; the base against itself identical; the 17 render records identical in every bit |
| 830b552 | Apple clang 21 -O3 (Release) | the same: 473 tests identical in every bit in double and in float, the same pass counts |
| 830b552 | LLVM clang 23.1.7 -O2 | the same: 473 tests identical in every bit in double and in float |
| 9eff653, `m3/p5b` before the merge (`LEVEL0_ZERO_SIGNS=1`) | Apple clang 21 -O2, with the renders | 467 tests in common: every value identical (0 differ); 62 differ in zero signs alone in double and 62 in float, and 1 in NaN bits alone in each (`test_string_layout`'s non-finite case), the candidate's counts; every test passing in both trees; the base against itself identical; the 17 render records identical in every bit. Exit 1 only because 3 tests were renamed (their old names are unmatched); 3 more are new |
| 9eff653 (`LEVEL0_ZERO_SIGNS=1`) | Apple clang 21 -O3 | the same counts: 0 differ, 62 and 62 in zero signs alone, 1 and 1 in NaN bits alone |

- Tests at the head's code (952ddc5): ctest (dev) 475/475 and pytest 551 passed, 2 skipped,
  before each commit; `simd_guard` 200/200, its 32 twins equal. The three changed test binaries,
  `test_simd`, `test_string_layout` and `test_modal_bank`, also pass in the float configuration,
  under GCC 16 (-Werror, no warning; `simd_guard` 200/200 there too), in the rtsan job's build
  (LLVM 23, RealtimeSanitizer, -Wfunction-effects with -Werror: no warning, no report;
  `simd_guard` 200/200) and in the asan job's build (LLVM 23, ASan and UBSan, Debug: no report).
  The Level-0 runs above ran every test in double and in float, each test's exit status compared.
- Benchmarks (release preset; 5 interleaved rounds of six builds, 9eff653, the merge fc5f69d and
  the revert, each in double and in the float configuration, the order rotating; 1-minute load
  3.2-11.0, median 5.0; `bench/table.txt`; the revert's message has the details). The revert
  against the merge's 4-mode blocks: the layout runs of one- and two-port strings x0.973-1.004 in
  double (PianoScaleCluster/230/96 x0.973 [0.968-0.984], lower in every round) and x0.941-0.984
  in float, the reverse of 4d7034c's own measurement; a layout string's own bank level (x1.003,
  float x1.007). Code that is the same in both builds moved by up to 4% in double (StringKey/1/0
  x1.033, DamperStrings/3 x1.042), the floor of these rounds; a focused A/B of the revert alone (8
  rounds on a quieter machine, load 2.2-3.9; `bench/focus-table.txt`) puts that code level
  (StringKey/1/0 x1.001, DamperStrings/3 x1.002, DamperTypical/0 x1.002) and the layout runs of
  one- and two-port strings at x0.980-0.996 in double (PianoScaleCluster/230/96 x0.980
  [0.953-0.990]) and x0.951-0.975 in float. The head against 9eff653, the approved step and the
  revert together (the 5 rounds): DamperTypical/0 33.09 to 32.45 µs, x0.980 [0.969-1.019] (float
  x0.975), /2 x0.986; the layout runs x0.975-1.009; PianoScaleClusterPerBank/230/48 x1.033
  [0.989-1.038] at the median and x1.003 at the minima; the arena banks and the generic path
  x0.989-0.998; DamperStrings x0.980-1.008.
- ADR-0003 (8dbe0ab): the approved wording (the approved step's subsection, "ADR-0003's
  wording") in 2.1, 6.3's heading and 6.3's first three rows, and after 6.3's table a note with
  your words and what the amendment records (the three rows as built, option (a), Level 1 by 2.1,
  every value unchanged). The ADR departs from the drafted text in these points, which you
  approved on 2026-12-14 ("yes, i approve the wording"; 8dbe0ab's message names the first alone):
  - four-slot padding named beside the negated columns in 2.1 and in 6.3's heading, since
    decision 1 approves both as Level 1 and the drafted second row says the padding is
    bit-identical up to the sign of zero; as drafted, 2.1 would still have counted it Level 0;
  - 2.1's parenthesis ends ": 6.3" ("(Level 1, approved on 2026-12-13: 6.3)");
  - "(Level 1, approved on 2026-12-13)" after the second row's status (decision 1), as after the
    third's;
  - the second row's Change cell is decision 2's wording with the row's slot counts ("Pad each
    segment to its kernels' chunk, four-port segments included: three and four ports to 4 slots
    instead of 8");
  - the Measured cells cite P5b's in-place numbers: the second row's "about −1% on three-port
    strings, and level without the inert chunk's zero (P5b)", where the draft had "level" (the −1%
    is four-slot padding's share with eb7320f: "Benchmarks" of the Level-0 part below); the third
    row's "x0.95-1.01 (P5b)", the draft's number with its source;
  - the first row's status keeps its "(`across_bench`, `aosoa_bench`)", which the drafted status
    omits, and adds "P5b's digests" to it;
  - the zeros are typeset as math ($+0$, $-0$), as the third row's Change cell writes $-d_k$.

  With that approval, 1.3's table (row 14) and 9.1's P5 row now say the same: 6.3's changes are
  Level 0 except the negated columns and four-slot padding, which are Level 1 (signed zeros
  only, approved on 2026-12-13).
- DESIGN.md: unchanged. Nothing in it contradicts the amendments: it names no block size, no
  padding, no column's sign and no zero's sign, and L531's bit-identical renders are those of one
  platform for any thread count and block size.

**Decision 3 on this branch** (`artifacts/m3/p5b/decisions/d3/`: `notes.md`, `profile/`, `logs/`,
`mutants/`, `level0/`, `bench/` and `tools/`):

- 69ccc64 adds `BM_SubstepIdleLayout/layout/engaged` (`bench/bench_substep.cpp`), the A6 group's
  idle host step (one 48-sample block) of the M2 key of MIDI 60, six four-port strings sub-stepped
  K = 2 with no hammer, its strings carved from an arena (layout 0) or from one StringLayout (1),
  the dampers lifted (0) or resting (1): no benchmark had measured a layout string in an A6 group.
  Against e1d1bd1, where a layout string's columns were contiguous, 69ccc64's layout rows were
  x1.308 (lifted) and x1.594 (resting), its arena rows level: question 9's strided
  `recompute_flows()` at the host rate (sampled: `column_dot` 30% and 43% of the time).
- 50adb12, the fix. `column_dot` reads chunk-wise: on the columns a bank holds (contiguous, or in
  chunks of 4 or 8 modes) a lane vector's eight modes are two runs of four consecutive elements at
  fixed offsets, read as the SIMD layer's vectors (`simd::chunk_width<T, 4>()` lanes each) from
  offsets moved by a constant. That is `simd::dot`'s vector loop: the same modes on the same lanes,
  one multiply-add each in mode order, the lanes combined by `simd::reduce_tree`. The tail
  continues the lanes from the same two runs; columns in other chunks read mode by mode, in
  `simd::dot`'s scalar order. It is inlined into `recompute_flows_any()`.
  `ModalBank::with_mode_runs(N, f)`, `with_modes`' blocked form, calls f(m, i0, i1) for each run
  of modes in mode order: [0, N) once on a contiguous bank (the loop as before, its code
  unchanged), each block's modes on a layout string's (`RunModes`: each column's run found once;
  whole blocks with their length known at compile time). `prepare()`'s Y0 sums go through it. The
  same operations in the same order: Level 0 by construction, and checked below.
- Left as they were, measured: the idle commit's per-mode loop on lifted strings keeps
  `with_modes` (through `with_mode_runs` it made the arena idle path about 10% slower in a quick
  check: five inlined copies of the loop in `substep_idle_commit`); `fused_idle`'s Blocked reads,
  already chunk-wise; `CBString::prepare()`'s loop through `mass(n)` and `weight(b, n)`.
- Where the update's time goes (`sample`, `profile/`), double: at e1d1bd1 `ModalBank::prepare()`
  25.3%, `recompute_flows()` 8.4%; at 1ff8298 `prepare()` 27.6%, `column_dot` 15.2% out of line;
  at 50adb12 `prepare()` 24.7%, `recompute_flows_any()` 8.6%, the rest in e1d1bd1's proportions.
  In float what is left above e1d1bd1 (about 10 ns, sampled at 50adb12) is spread thin:
  `CBString::prepare()`'s loop through `mass(n)` and `weight(b, n)` (per-mode addressing, not a
  `with_modes` loop) +4 ns, `prepare()` +3, the benchmark hook's `set_weight` calls +2 and
  `recompute_flows_any()` +2. Not addressed here: a point for review.

Level 0 at 50adb12's code (`scripts/level0/run.sh 1ff8298` from this worktree, builder 1's head
as the base: every bit, a NaN compared as a NaN, no `LEVEL0_ZERO_SIGNS`; `d3/level0/<run>/`, the
three runs on one code tree):

| Build | Result |
| --- | --- |
| Apple clang 21 -O2 (RelWithDebInfo), with the renders | 473 tests in common identical in every bit in double and in float: 0 differ in value, 0 in NaN bits alone, 0 in zero signs alone, every test passing in both trees; 765 806 428 kernel passes hashed in double and 756 893 798 in float in each tree's 473 (the new A6 case adds 38 400); the base against itself identical; the 17 render records identical in every bit. The two new cases are listed as added |
| Apple clang 21 -O3 (Release) | the same: 473 identical in every bit in double and in float, the same pass counts |
| LLVM clang 23.1.7 -O2 | the same: 473 identical in every bit in double and in float, the same pass counts |

- Tests (50adb12): `test_mode_column` checks `column_dot` against `simd::dot` on every pair of 15
  shapes (chunks of 1-16 modes at several strides: the chunk-wise loop and the mode-by-mode one,
  a and b in different shapes), 0-41 modes, special values, IEEE and flush-to-zero, float and
  double, and `RunModes` at every mode's element. A new `test_string_layout` case compares
  segments of 1-4 ports and 1-24 modes (every mode count mod 8) with arena strings from special
  values in the weights, $y_0$ and the states: Y0 and the flows after `prepare()` and after a
  `set_state` bit for bit (a NaN as a NaN), and `with_mode_runs` over every first m modes against
  `with_modes` and the arena bank's single run, in runs that start a block and lie in it (576
  configurations per section). A new `test_substep_dampers` case runs A6 groups of layout strings
  against arena strings on the idle path (MIDI 43, 60 and 89; K = 2 and 4; dampers resting and
  lifted; the board driven), states and flows bit for bit each step, in float and double. Four
  mutants (lanes 0-3 and 4-7 swapped, the tail's second run read from the first, the lanes
  combined in another order, the blocks' runs reversed) each fail a new test. ctest (dev)
  477/477 and pytest 551 passed, 2 skipped, before each commit; the changed test binaries also
  pass in the float configuration, under GCC 16 (-Werror, no warning), in the rtsan build (LLVM
  23, RealtimeSanitizer, -Wfunction-effects with -Werror; `test_realtime` too) and under ASan +
  UBSan (Debug). clang-format clean; clang-tidy 23 gives builder 1's 71 unique warnings.
- Benchmarks (release, Apple clang 21; interleaved rounds of six builds, e1d1bd1 with the new
  benchmark applied, 69ccc64 and 50adb12, each in double and in the float configuration, the
  order rotating; each round's best of 3 repetitions; `d3/bench/`):

  | Benchmark | e1d1bd1 | 69ccc64 | 50adb12 | 50adb12 / 69ccc64 | 50adb12 / e1d1bd1 |
  | --- | --- | --- | --- | --- | --- |
  | `BM_StrikeMove/0` (µs), 8 focused rounds | 0.2287 | 0.2748 | 0.2295 | x0.840 [0.792-0.889] | x0.997 [0.948-1.067] |
  | the same, float | 0.2339 | 0.2770 | 0.2420 | x0.876 [0.832-0.925] | x1.036 [0.989-1.095] |
  | `BM_StrikeMove/0` (µs), 5 rounds | 0.2276 | 0.2754 | 0.2295 | x0.838 [0.796-0.844] | x1.012 [1.002-1.020] |
  | the same, float | 0.2323 | 0.2774 | 0.2422 | x0.879 [0.848-0.914] | x1.046 [1.033-1.081] |
  | `BM_StrikeMove/1` (µs), 5 rounds | 3.102 | 3.171 | 3.119 | x0.983 [0.975-1.030] | x1.004 [0.958-1.047] |
  | `BM_SubstepIdleLayout/1/0`, layout lifted (µs per block) | 82.39 | 107.9 | 85.74 | x0.798 [0.780-0.812] | x1.039 [1.021-1.089] |
  | `BM_SubstepIdleLayout/1/1`, layout resting | 46.42 | 74.74 | 52.90 | x0.711 [0.705-0.753] | x1.137 [1.125-1.196] |
  | the same two, float | 83.30, 47.97 | 109.7, 77.48 | 86.45, 54.55 | x0.790, x0.704 | x1.040, x1.137 |

  The table's 5 rounds: 47 benchmarks, 1-minute load 2.6-4.3 (median 3.1); the focused 8: load
  3.5-7.4 (median 4.1). The values are the minima over the rounds, the ratios the median [range]
  of the per-round ratios. Nothing else moved against 69ccc64 in the 5 rounds: the arena rows of
  `BM_SubstepIdleLayout` x0.996-1.004; question 8's arena path `DampedSubsteppedKey/43/2/0`
  x1.008, `/60/2/0` x0.998, `ModalBank/48/2` x0.996, the sub-stepped keys x0.992-1.009 and the
  arena banks x0.980-1.004 in double; the layout runs, `StringKey`, the dampers and the host
  updates x0.983-1.007. The lift commits `/43/2/3` and `/60/2/3`, at x1.011 and x1.027 there
  (float x0.995 and x1.033), run none of the changed functions; a focused A/B of 10 rounds (load
  2.7-8.5) puts them and the engaged commits at x0.993-1.025, each range across 1, and
  `ModalBank/48/2` and `/96/4` at x0.991-1.002. The layout rows that remain above e1d1bd1 are the
  A6 idle path's: `fused_idle` on Blocked addressing compiles to about half the vector
  instructions of its contiguous form (22 against 43 in `fused_idle_row<double, 3, 2>`), and the
  idle commit's lifted loop keeps `with_modes`. Only the tests build layout strings in A6 groups
  today; not addressed here: a point for review.

**Question 7 on this branch** (0c8ff15 and 00164f3; `artifacts/m3/p5b/decisions/q7/`: `logs/`,
`level0/` and `tools/`). Tooling only: no engine change, so no benchmark.

- 0c8ff15: `digests.py`'s two blind spots.
  - `compare --allow-added` lets a key that only the working tree has pass only if its record
    shows no failure. An added test that exits non-zero (a skip too, since the test did not run)
    or an added scene that raised now fails the run, listed as "(added, failing: exit status 1)".
    Before, only the build lines ("N tests, M failed") showed it.
  - `ctest` records a test under its name, and a name that more than one binary registers as
    "<name> [<binary>]" for each. On x86, `test_simd` and `test_simd_avx2` register the same
    names, and one binary's records used to replace the other's. A clash that remains (one name
    from two binaries with the same file name) stops the run with no file written. No name repeats
    on Apple silicon, so every key there is as before.
  - `run.sh` now fails when the base's two runs differ (that comparison printed but never set the
    exit status), and stops when `digests.py ctest` fails.
- 00164f3: `make_patch.py`, one entry point that makes `kernel_digest.patch` for a tree's call
  sites.
  - It replaces the three layered generators in P5b's artifacts (`b2/digest/make_patch.py`,
    `b3/digest/add_generic_hooks.py`, `b3/digest/layout_real_modes.py`) and the negated-columns
    step's hand edits (the zero sum, two lines of context).
  - Each hook goes between the code that must come before it and the code that must come after
    it, found exactly once at the start of a line. Otherwise the script names the hook and writes
    nothing.
  - The hook header is now tracked as `scripts/level0/kernel_digest.hpp`. It is clang-format clean
    (one function body on three lines) and its opening comment is reworded: whitespace and
    comments change, the code does not.
  - The patch has no timestamps (the new file comes from `/dev/null`), so the same tree gives the
    same file.
  - `make_patch.py --check` applies the patch with no fuzz, as `run.sh` does, and compares the
    three files with the generator's. `run.sh` runs it first and stops on a stale patch; pytest
    runs it on the tree.
- The committed patch, reproduced.
  - Given the committed header, `make_patch.py` on c204201 (the tree that patch was made from)
    gives the committed patch byte for byte, except its `---` and `+++` lines.
  - The regenerated patch (00164f3) has the same 58 hunk lines, at line numbers moved by 1 to 40
    (by the six commits since c204201 that changed the two files, 1582418 to 50adb12), and the
    header's new comment and format.
  - Both patches apply with no fuzz to c204201, 9eff653, 830b552, fc5f69d, 952ddc5, 1ff8298,
    69ccc64, 50adb12 and 1f94b6e. On each they give the same two hooked headers byte for byte and
    the same `kernel_digest.hpp` code. Neither applies to e1d1bd1, which takes the contiguous patch,
    unchanged (`logs/patch-equiv.txt`).
- Tests: `test_level0.py` has 13 cases. Each of the 5 new ones failed before the fix
  (`logs/pytest-level0-before.log`):
  - an added test that exits 1, 4 or -11, or an added scene that raised, fails the comparison;
  - `digests.py ctest`, run on a stand-in for ctest, keeps a record per binary for a name that
    `test_simd` and `test_simd_avx2` both register;
  - it refuses one name from two binaries with the same file name;
  - the committed patch is the generator's on this tree;
  - the generator gives the same file twice and stops at a call site found 0 or 2 times, and
    `--check` fails a patch that no longer applies with no fuzz or that writes another hook.
- Level 0, the check of this tooling (`run.sh 1f94b6e` from this worktree; Apple clang 21 -O2,
  with the renders; `level0/1f9-o2/`):
  - the digest patch was checked first, and both trees took it;
  - 475 tests are identical in every bit in double and in float: 0 differ, 0 in NaN bits or zero
    signs alone (`--nan-bits` too), with 765 844 828 and 756 932 198 kernel passes in each tree;
  - the base against itself is identical, every test passes in both trees, and the 17 render
    records are identical;
  - the working tree's records also equal builder 2's records of the same code in every bit
    (50adb12's, made with the previous scripts and patch: `d3/level0/1ff-o2/`;
    `logs/records-vs-builder2.txt`).

**The hand-back (2026-12-13)**, at 00164f3's code. Before each of builder 3's commits: ctest (dev)
477/477 and pytest 554, then 556 passed, 2 skipped (551 before question 7's five cases). The
local CI, run once (`scripts/ci_local.sh -j 6 asan rtsan tsan float gcc lint release`, each job in
its own build tree, 2 326 s; `build/ci-*.log`, `q7/logs/ci-local.txt`): every job passed the
first time, so nothing needed fixing.

| Job | Result |
| --- | --- |
| asan (LLVM 23, ASan + UBSan, Debug; T4 at 300 scenes) | pass: ctest 474/474 in 1 014 s, no sanitizer report |
| rtsan (LLVM 23, RealtimeSanitizer, -Werror with -Wfunction-effects) | pass: ctest 475/475, 0 warnings |
| tsan (LLVM 23, the tsan label) | pass: 11/11 in 543 s (T4_fuzz_tsan 529 s; the planted race as its expected failure) |
| float (the float preset, PM_FLOAT) | pass: ctest 475/475 |
| gcc (GCC 16, -Werror) | pass: ctest 477/477, 0 warnings |
| lint (clang-format, ruff, clang-tidy 23) | pass; clang-tidy's 71 unique warnings (checks newer than CI's clang-tidy 18, none an error) are builder 2's set after 50adb12 (`d3/logs/lint-tidy2.log`) |
| release (the release preset, -Werror; Apple clang 21 -O3) | pass: ctest 477/477, 0 warnings |
| not run here | apple (the dev preset's ctest before every commit), python and python-float (pytest before every commit; the reference renders in the Level-0 run), bench (decision 3's measurements), embedded-m7, fuzz-full, plugins, plugins-rtsan |

**Write-up fixes after the hand-back's review (2026-12-13)**, one batch, comments and this entry
only: no code line changed (every changed line in `core/` and `tests/` is a whole-line comment,
and `core/` has no `__LINE__`, `__COUNTER__` or `source_location`), so no benchmark;
`artifacts/m3/p5b/decisions/writeup/`.
- `modal_bank.hpp`'s header said the sums over a layout string's modes outside the kernels read
  its blocks chunk-wise. Two do, `prepare()`'s Y0 (`with_mode_runs`) and `recompute_flows`' dots
  (`column_dot`); it now says so, and names others that read mode by mode through the addressing:
  `energy()`, `port_displacement()`, `CBString::prepare()`'s coupled mass and the A6 group's sums
  (some of them in "Left as they were", "Decision 3 on this branch" above).
- `column_dot`'s comments (`mode_column.hpp`, twice, and `recompute_flows_any()`'s) said it gives
  `simd::dot`'s bits; they now add "a NaN compared as a NaN", as `simd.hpp`'s "Bits" and
  `test_mode_column` have it. On the verifier's NaN-rich probe
  (`decisions/verify-r1/harness/nanprobe.cpp`, Apple clang 21 -O2) the raw bits differ in 81 661 of
  200 000 calls in double and 83 698 in float, and in none with a NaN compared as a NaN; in none
  either when every NaN input has one sign, or when the only NaNs are those the sums make from
  infinities: where NaNs of both signs meet, which survives depends on operand order.
- `test_simd.cpp` cited the candidate subsection by its old name twice; it now cites ADR-0003
  6.3's third row and this entry.
- Every departure of the ADR from the drafted wording is now listed, in both places ("Decisions 1
  and 2 on this branch" above, the approved step's "ADR-0003's wording" below), where one was.
- Builds before and after. Release (Apple clang 21 -O3): of the 193 objects and 38 executables all
  but `test_simd`'s object and executable are byte-identical, and those differ only in the line
  numbers below `test_simd.cpp`'s longer comment: 75a17f4's file, and the new one with a `#line`
  restoring the old numbering, compiled with the build's command under the same name, both give the
  previous object byte for byte. In the dev and float presets (Apple clang 21 -O2 -g), a tree of the
  dev preset with LLVM 23 (-O2 -g) and the rtsan job's (LLVM 23), every object's and executable's
  code (`__TEXT,__text`) is unchanged but `test_simd`'s; in the first three the renumbered copy
  gives its previous code, and it and 75a17f4's file, compiled alike, differ only in their debug
  sections (which move the zero-fill section's address). ctest (dev) 477/477, pytest 556 passed, 2
  skipped; clang-format (the lint job's 23.1.5) clean; `make_patch.py --check` passes.

**What is built**

- **The strided per-string accessors** (6.3: both block layouts break "a layout string is a
  `ModalBank` view", `CBString::init(StringLayout&)`). `ModeColumn<T>`
  (`core/include/pm/resonators/mode_column.hpp`) is a column pointer with its chunk addressing, 16
  bytes like the `std::span` it replaces: mode n at `data()[n + (n / chunk) gap]`, a chunk of 4 or 8
  modes, the gap 0 for an arena bank's contiguous column. Every per-mode access of a bank's columns
  in ModalBank, `cluster_substep.hpp` and `bridge.hpp` goes through it, and `data()` is left to the
  kernels; `column_dot` is `simd::dot` read through it (its lanes, multiply-adds and tree;
  chunk-wise since 50adb12, decision 3: each lane vector as two runs of four, the SIMD layer's
  vectors). So energy, `set_state`, the per-mode accessors, telemetry and the per-bank Cluster
  path work on a layout string as on an arena string. A hot loop chooses its access once (`ModalBank::with_modes`,
  both forms inlined): the plain strided address cost 6-17% on the idle sub-stepped key and the
  board's volume velocity, and clang folded a per-access branch back into it; `energy()` and
  `recompute_flows()` keep the contiguous code inline and call strided forms out of line. Since
  50adb12 `prepare()`'s Y0 sums run block by block through `with_mode_runs`, `with_modes`' blocked
  form (decision 3).
- **The block layout** (9caa24d). StringLayout stores the columns the fused step reads (q, v, the
  decay columns, ndk = $-d_k$ and ncq = $-c_q$ since 1582418, $y_0$ and the P weights) in blocks:
  each chunk of L = `block_modes(P)` modes, the fused kernels' chunk (8 for one or two ports, 4 for
  three or four), is one block of L (5 + P) elements, q[L] v[L] ndk[L] ncq[L] y0[L] w_0[L] ... (48,
  56, 32 and 36 elements: 384, 448, 256 and 288 bytes in double), a segment's blocks consecutive
  from a 64-byte boundary, so a run reads one memory stream.
  dv, mass, stiffness and dissipation, which the fused step does not read, stay contiguous at the
  segment's slots. The kernels (`mode_kernels.hpp`) take an addressing policy: `Contig` (arena
  banks: the code as before), `Blocked<S>` (the runs: the stride known at compile time) and
  `Blocked<>{S}` (a layout string's own bank: the stride at run time, out of line); only loads and
  stores change. A bank's tail (fewer than L modes) lies in its last block, and the blocked kernels
  run the contiguous tail's own loop on base pointers moved there, so the compiler vectorizes the
  two alike. `ModalBank::Storage` carries the block stride (0: contiguous; a blocked bank has at
  most four ports), and A6's idle pass (`fused_idle`) reads a layout fast string's blocks through
  the bank's `ModeOffsets`.
- **Four-slot padding** (eb7320f; plain since 9bbcddb). A segment is padded to its kernels' chunk:
  4 slots for three or four ports (8 before), 8 for one or two, and the runs' sums are those of the
  segment so padded. eb7320f had kept the sums of 8-slot padding: where a three- or four-port
  segment's slots are an odd multiple of four, the padded kernels took the missing inert chunk's
  exact zero (`dropped`, +0 from `inert_chunk_zero`) and added it to every lane of the sums that
  chunk's +0 products reach (the free sums with an effort, the end flows) after the last chunk,
  before the lane tree. 9bbcddb, approved with the negated columns (decision 1), removed that
  mechanism: a lane sum of -0 now keeps its sign where eight-slot padding's inert chunk made it +0
  (Level 1, signed zeros only; the approved step's subsection below).
- **The board's dot blocks at eight ports** (2f0f5c1; 6.2: an 8-port block had compiled to scalar
  code, 3x slower). `kernels::dot_block<T, B>` through the layer, and `ModalBank::multi_dot` (the
  generic path, more than four ports: the board's flows) in blocks of eight ports and one of the
  rest. Each port keeps its four lanes as before (lane l takes modes l, l + 4, ...; the last N mod 4
  modes on lanes 0, 1, ... in a scalar tail; the tree ((a0 + a1) + (a2 + a3))), so every sum and its
  order is e1d1bd1's; `effort_block_kernel` keeps its blocks of four, since eight would reorder its
  sums. e1d1bd1's blocks are frozen in `tests/cpp/legacy_dot_block.hpp`. A port's four double
  lanes are two vectors at 128 bits, so an eight-port block holds 16 partial-sum vectors: NEON's 32
  registers keep them, but at x86-64's SSE2 floor, 16 registers in all, the eight-port double block
  spills three per 4-mode chunk (question 10); float's, the blocks of one to seven ports and AVX2's
  do not.
- **P5a's question 8, the spill** (14b6e60). With the block layout (one block pointer for seven
  column pointers) Apple clang 21 no longer spills in `StringLayout<double>::apply_run<2>`; LLVM
  clang 23 at -O2 still did. `step_pass_vectors` now takes the effort kinds and in double keeps a
  pass's partial sums and effort broadcasts within 10 vectors (`kStepPassLiveDouble`): only the
  two-port double step with both effort kinds changes, to one-vector passes. A pass holds whole
  lanes, so the bits are the one pass's. `BM_DamperStrings/3` (c2de75c) drives every string's hammer
  port at every step, the case that runs this step.
- **`scripts/level0`** (P5a's question 7). `kernel_digest.patch` hooks the block layout's call sites
  and hashes q and v through `ModeColumn`s, mode by mode; e1d1bd1's patch is kept as
  `kernel_digest.contiguous.patch`, and `run.sh` applies to each tree the first patch that applies
  with no fuzz, so both trees hash the same values in the same order. Both patches now also hash
  ModalBank's generic passes (a board's), of a layout segment its own modes only (the trees pad
  differently) and whether its padding is inert. `run.sh` takes the build type, more CMake arguments
  and whether to render from the environment (`LEVEL0_BUILD_TYPE`, `LEVEL0_CMAKE_ARGS`,
  `LEVEL0_RENDERS`). Since 0d86ea2 and d945e10 every test digest also carries a sum that hashes each
  zero as +0, the zero told by its bits, and `LEVEL0_ZERO_SIGNS=1` passes the tests and renders
  whose zero signs alone differ: the check for a Level-1 step of signed zeros. Since question 7
  (0c8ff15, 00164f3) a test the working tree adds that fails fails the comparison, a test name two
  binaries register keeps a record per binary, and `make_patch.py` makes `kernel_digest.patch`
  for the current call sites; `run.sh` first checks the patch against them
  (`make_patch.py --check`).
- **The guard** (`simd_guard`): 200 checks, P5a's 76 kernels and 124 new: the same 76 on blocks
  (the runs' fixed stride, a layout string's bank's run-time stride), the 16 dot blocks (one to
  eight ports, double and float), and 32 twins: each blocked kernel with the scalar tail holds
  exactly its contiguous twin's floating-point instruction counts (6aa1aac: at -O3 and on x86 clang
  schedules the padded kernels' two forms apart, with the same bits, so they are not twinned),
  required where the twins' type fuses its multiply-add (2b14441, below). 51fac48 had 216 checks:
  9bbcddb removed the 16 padded kernels that took the dropped chunk's zero at run time. Every new
  kernel on the audio path is in it; as in P5a, the out-of-line audited apply and the steps with
  non-finite efforts are not.

**Three forms that were not Level 0, and your decisions** (each changes the sign of exact zeros
only, never a value; built apart on `m3/p5b-neg` as one Level-1 step of signed zeros, with digests
before and after: the approved step's subsection below)

| Form | What changes against e1d1bd1, in the reference build | Evidence | Decided on 2026-12-13 |
| --- | --- | --- | --- |
| 6.3's negated columns ($-d_k$, $-c_q$) | `fmadd(-c_q, x, -δv)` gives +0 where today's vector loops negate an exactly zero free increment to -0 (P5a's first finding) | P5a's first finding; they came to you as their own step (question 4) | approved as Level 1, signed zeros only (decision 1): 1582418, merged in fc5f69d |
| 4-mode blocks for one- and two-port segments (6.3's first row as worded) | clang vectorizes part of the bank kernels' scalar tail (Apple clang 21 -O2, `ModalBank::free_loop<P, false>`), so an exactly zero free increment is stored -0 in its vector iterations and +0 in its scalar ones; a tail split over two 4-mode blocks ran wholly scalar, +0 where e1d1bd1 has -0, on a layout string's own bank | `test_simd [blocks]` on the 4-mode draft: 32, 48 and 4 sign-only runs; `artifacts/m3/p5b/b2/blocks4-wip.patch`, `notes-builder2.md` | dropped (decision 2, option (a)): with the negated columns the form changes no bit (4d7034c), but it slowed the runs of one- and two-port strings; reverted (952ddc5) |
| Plain four-slot padding (6.3's second row, without the dropped zero) | each inert slot adds +0 x +0 to the end flows (and to the free sums under an effort), which turns a lane of -0 into +0; without the chunk a -0 stays | the padding harness (`artifacts/m3/p5b/b3/pad/`): 192 of 2 433 segment-steps with end flows -0 where e1d1bd1 has +0, all under flush-to-zero, three and four ports, n = 4 mod 8, double and float alike; `test_simd [padding]` also with IEEE subnormals, products below the subnormals (135 runs) | approved as Level 1, signed zeros only (decision 1): 9bbcddb, merged in fc5f69d |

**Level 0: the evidence** (of the Level-0 part, at 51fac48; the head's is in "Your decisions"
above. `scripts/level0/run.sh e1d1bd1`: every ctest test (459 in common; `fuzz-full` left out, as
the presets do) in its own process, built with the digest hook in double and in the float
configuration, each test's exit status and the digest of every kernel pass it makes (StringLayout's
runs, ModalBank's fused and generic passes: q, v and dv mode by mode, the flows), the base run
twice; then pmcore without the hook and every reference scene rendered. Every check
compares a NaN as a NaN and every other bit exactly, signed zeros included, and counts NaN-bit-only
differences apart. IEEE subnormals and flush-to-zero both: the suite's flush-to-zero sections
(`test_string_layout`, `test_simd`, `test_dampers_layout` and others) and the renders, which pmcore
runs under `DenormalGuard`. This entry's runs are in `artifacts/m3/p5b/b4/level0/`, the builders' in
`b2/level0/` and `b3/level0/`, the harnesses in `b3/pad/`.)

| Build | At | Result |
| --- | --- | --- |
| Apple clang 21 at -O2 (RelWithDebInfo: the dev and RelWithDebInfo presets), the reference | 51fac48 | 459 tests identical in double and in float, 0 differing in NaN bits alone; 253 of them run string kernels or board passes: 761 413 804 kernel passes hashed in double and 752 501 174 in float, as many in each tree; e1d1bd1 against itself identical; the 11 added tests pass |
| The renders (pmcore Release, under flush-to-zero) | 51fac48 | 17 records identical: 12 renders (`string_key` A0, C4 and C7 and C4 with T19's typical and dense MIDI files, in double and float; silence with both files) and `piano.json`'s four "cannot render a piano yet" |
| Apple clang 21 at -O3 (Release: the release preset, pmcore) | 51fac48 | the same: 459 identical in double and float, 0 in NaN bits alone, the same pass counts |
| LLVM clang 23.1.7 at -O2 (the rtsan job's compiler) | eb7320f (builder 3; the later commits change tests and the guard only) | 459 identical in double and float, 0 in NaN bits alone |
| x86-64 at the SSE2 floor (Apple clang 21, `CMAKE_OSX_ARCHITECTURES=x86_64`, tests under Rosetta) | 51fac48 (builder 3); dd2816f (the verification) | 459 with every value identical, double and float; one test differs in raw NaN bits (`test_string_layout`'s "a non-finite effort leaves no trace in a layout string's padding", since 9caa24d: which NaN survives an addition follows the operand order the compiler picks, P5a's second finding), Level 0 by 2.1's NaN note. Scenes built to reach NaNs show far more of it: in the verification's harness (below), 718 of its 1 200 StringLayout scenes with an infinite effort half-way (and 1e300 seven steps on) differ in raw NaN bits alone, at -O2 and at -O3 alike: 577 of 600 in float, 141 of 600 in double, on the per-bank path (366) and the runs (352), with IEEE subnormals and under flush-to-zero. Each is identical with a NaN as one value, and the arm64 builds differ in none of them (GCC 16, not a reference build: 145, in float). Level 0 by the same note |
| Kernels, directly | 51fac48 | blocked against contiguous kernels (`test_simd [blocks]`; the contiguous ones are e1d1bd1's code, held to its frozen kernels by P5a's case), the dot blocks against e1d1bd1's frozen ones (`[dot]`), a run one chunk short with the zero against the full padding (`[padding]`): every bit on Apple clang 21 at -O2 and -O3 and LLVM 23 at -O2, and at clang -O0 (the asan job) |
| The padding harness (`b3/pad/pad_ab.cpp`, built against each tree) | eb7320f | segments of one to four ports at every mode count mod 8, subnormal products, all four effort kinds, IEEE and flush-to-zero, double and float: eb7320f against e1d1bd1, all 2 433 segment-steps identical on Apple clang 21 at -O3, LLVM 23 at -O2 and x86-64 SSE2 |

Outside the reference builds, at 51fac48: under GCC 16 at -O2 (the gcc job's build) the blocked
kernels differ from the contiguous ones in a zero's sign in 4 of 17 382 double runs of one of
`test_simd [blocks]`'s value sets, values equal (counted and warned: GCC is not an exact-sign
build), the kind of change P5a's question 2 (a) accepted for that build; at clang -O0 none. With
the negated columns no run differs in any build: `test_simd` is exact in every build since 1582418.

**Benchmarks** of the Level-0 part (release preset; 7 interleaved rounds of four builds, e1d1bd1
and the Level-0 part's head, each in double and in the float configuration, the order rotating;
1-minute load 2.3-5.7, median 3.2; real time min / median of each round's best of 3 repetitions,
and the after/before ratio within each round, median [range]; `artifacts/m3/p5b/b4/bench/`; each
commit's own before and after are in its message; the approved step's are in its subsection, the
head's against 9eff653 in "Your decisions")

| Benchmark | Double before | Double after | Double after/before | Float after/before |
| --- | --- | --- | --- | --- |
| BM_DamperTypical/0, the typical scene (88 keys, 468 strings) | 33.68 / 33.79 µs | 33.03 / 33.28 µs | x0.985 [0.980-0.994] | x0.982 [0.960-0.990] |
| BM_DamperTypical/2, pedal down | 31.67 / 31.86 µs | 31.15 / 31.45 µs | x0.983 [0.943-1.017] | x1.001 [0.969-1.042] |
| BM_DamperStrings/0, /1, /2 (the dampers' three-port strings) | 23.78, 26.25, 28.75 µs (min) | 22.68, 24.26, 26.53 µs | x0.953, x0.925, x0.919 | x0.949, x0.946, x0.951 |
| BM_DamperStrings/3, struck strings (new, c2de75c) | 39.86 µs (builder 3's 5 rounds, the benchmark built at e1d1bd1) | 36.18 / 36.49 µs | x0.906 (builder 3's) | float 23.78 µs after |
| BM_PianoScaleCluster/230/48, /230/96 (the layout runs) | 23.38, 24.52 µs | 22.20, 23.17 µs | x0.952, x0.944 | x0.956, x0.950 |
| BM_PianoScaleTwoAxis/230/48/1500, /230/48/2300, /230/96/1500 | 24.00, 25.22, 25.28 µs | 22.79, 24.31, 23.91 µs | x0.952, x0.949, x0.950 | x0.940, x0.917, x0.928 |
| BM_PianoScaleTwoAxisProxy/230/48, /96; Wired/230/48/0, /1 | 25.26, 26.45; 24.60, 25.63 µs | 24.05, 25.07; 23.91, 24.73 µs | x0.952, x0.950; x0.944, x0.963 | x0.978, x0.912; x0.933, x0.976 |
| BM_PianoScaleClusterPerBank/230/48 (a layout string's own bank, out of line) | 46.67 µs | 46.96 µs | x1.009 [0.981-1.030] | x0.990 [0.957-1.034] |
| BM_JunctionCluster/16/300/48, /0/300/48, /8/300/48; /16/16/4, /0/16/4 | 2084, 2083, 2087; 795, 806 ns | 2018, 2024, 2018; 788, 795 ns | x0.967, x0.974, x0.962; x0.992, x0.969 | x0.852, x0.864, x0.848; x0.986, x0.980 |
| BM_StringKey/1/0, /1/40, /3/0 (one 48-sample block; arena strings) | 10.13, 9.85, 24.64 µs | 10.09, 9.81, 24.61 µs | x1.004, x1.012, x0.968 | x0.997, x1.007, x1.007 |
| BM_BridgeKey/0, /1 | 125.7, 112.7 µs | 120.7, 108.0 µs | x0.960, x0.961 | x0.872, x0.862 |
| BM_ModalBank/96/1, /2, /3, /4 (arena banks: e1d1bd1's kernels, one branch per call) | 62.89, 75.98, 96.09, 111.4 ns | 63.09, 75.82, 95.91, 111.2 ns | x1.005, x1.005, x1.002, x1.002 | x1.001, x1.001, x0.999, x0.997 |
| BM_ModalBank/16/2, /48/2, /1024/2, /4096/2 | 20.35, 40.78, 730.3, 4919 ns | 20.43, 41.22, 733.7, 4948 ns | x1.001, x1.025 [0.996-1.111], x1.004, x1.004 | x1.009, x1.007, x1.000, x0.994 |
| BM_ModalBank/300/16 (the generic path: the dot blocks) | 881.7 ns | 808.9 ns | x0.915 [0.902-0.962] | x0.642 [0.624-0.651] |
| The board: BoardBank, BoardElements/0, /1 | 1908, 1525, 1585 ns | 1759, 1428, 1487 ns | x0.928, x0.935, x0.945 | x0.814, x0.832, x0.836 |
| BoardRadiate/0, /1 (no dot block) | 454.2, 191.5 ns | 449.4, 191.6 ns | x0.986, x0.998 | x1.003, x1.003 |
| The chords: TopChordFF n = 0, 1, 2, 3 (both cases) | | | x0.921-0.989 | x0.835-0.968 |
| TopChordFF n = 5, 8, 10 (both cases); CaseChord | | | x0.990-0.997; x1.001 | x0.949-0.997; x0.995 |
| SubsteppedKey (all 12); DampedSubsteppedKey/43/2/0, /60/0/1, /60/2/2, /89/4/2 | | | x0.992-1.012; x1.008, x0.996, x0.995, x0.998 | x0.993-1.008; x1.018, x1.000, x1.000, x0.992 |
| SimdDot/64, /1024 (code unchanged: the noise floor) | | | x0.996, x1.001 | x1.002, x0.998 |

- A focused A/B (10 rounds, double, base and head alternating, load 3.1-9.1;
  `bench/focus-table.txt`): the small arena banks x0.999-1.009 (ModalBank/48/2 x1.009
  [0.996-1.044], 40.49 to 41.06 ns at the minimum), DampedSubsteppedKey/43/2/0 x1.011 [1.003-1.034]
  (94.65 to 95.52 µs), /60/2/2 x1.001, ModalBank/300/16 x0.916 [0.884-0.920], SimdDot level
  (question 8).
- The whole suite against `bench/baseline.json` (f5390db, before P5a; `compare.py --threshold 0.15`
  on `--benchmark_repetitions=5 --benchmark_min_time=0.2s`, load 3.2-4.0; `bench/compare.txt`): 210
  compared, one above 15%, `BM_StrikeMove/0` +24.9% (question 9); 51 faster by more than 5%
  (ModalBank/96/3 -52.0% and /96/4 -51.0%, the damped keys' idle passes at the host rate up to
  -41.2%, StringKey/3/0 -38.6%: mostly P5a's), 152 within 5%, and six more slower by 5-10%
  (HostKernelWoodbury/16/2 +9.7%, DampedSubsteppedKey/84/2/3, /60/4/3, /84/4/3 +6.1-6.6%, /60/2/0
  +5.8%, EngineStub/88 +5.2%), which an 8-round A/B against e1d1bd1 (load 2.3-2.8; `bench/slower/`)
  puts at x0.999-1.004 (HostKernelWoodbury, EngineStub, HostUpdateRows/32/16/1) and x1.015-1.032
  (the damped keys' lift commits and idle pass, question 8).
- With the Level-0 part the double typical scene took 33.0 µs of the 20.8 µs period on one core
  (159%), against 33.7 µs (162%) at e1d1bd1. The layout's runs gain 4-8% (the three-port damper
  scenes up to 8%, of which four-slot padding about 1%), the board's dot blocks 5-7% in double and
  16-19% in float
  (float's four-port blocks had been bound by the multiply-add latency), the generic 16-port bank
  8.5% and 36%; the arena paths are level within about 1%.

**Tests** (of the Level-0 part, at 51fac48; the approved step changed `test_simd`,
`test_string_layout` and `test_modal_bank`: its subsection below; the head's runs are in "Your
decisions")

| Test | Result |
| --- | --- |
| `test_mode_column` (new, 2 cases) | the addressing at chunks of 4 and 8 and strides 4-56, double and float: each mode on its own element, nothing else touched; `column_dot` against `simd::dot` bit for bit on strided copies holding signed zeros, subnormals, infinities and NaN (a NaN as a NaN), IEEE and flush-to-zero: 2 400 runs per type and mode, 0 differ |
| `test_simd [blocks]` (new) | every kernel, port count, effort combination and tail length on blocks at the layout's stride and with a gap, against the contiguous kernels (which P5a's case holds to e1d1bd1's frozen kernels): 17 382 runs per type and value set (IEEE; signed zeros and subnormals in the state; that under flush-to-zero), 0 differ in value, 0 in sign on the exact-sign builds; gaps and coefficient columns untouched |
| `test_simd [dot]` (new) | `dot_block<T, B>`, B = 1-8, at the backend's width and at width 1, against e1d1bd1's frozen four-port blocks (`legacy_dot_block.hpp`) and each port alone; N = 0-27, 37, 48, 95-97; four value sets (moderate, special, every product underflowing, non-finite), IEEE and flush-to-zero: 3 168 runs per type and set, 0 differ, signed zeros included (580 sums of -0 per set where `fmadd` fuses) |
| `test_simd [padding]` (new) | every padded kernel with 4-mode chunks (three and four ports: free pass, apply, fused step) run one chunk short with the zero, against the run over the inert chunk, sums and state bit for bit: 1 980 runs per type and value set, 0 differ; without the zero they differ (135 runs with IEEE subnormals, products below the subnormals; 8 and 135 under flush-to-zero), so the case can fail |
| `test_string_layout` (5 new cases; the segments case rewritten) | [accessors] (3): the mixed scene in three storages (arena strings, runs, the per-bank path on the layout), double and float: every per-mode accessor bit for bit after configuration and every 97 steps to step 6 500; T3 audited every step, the three storages' balance records bit for bit (worst per-step error 1.1e-15 in double, T3's limit 1e-9; 8.6e-8 in float, the bound 1e-6); the state round trip (read and written back unchanged; written values read back exactly and 2 000 steps bit for bit; zeros of both signs and subnormals: the per-bank path bit for bit, the runs up to zero signs, question 6). [blocks]: a layout string's own bank against an arena bank at every tail length for one to four ports, from (+0, -0) states with other zero signs, small values and subnormals, IEEE and flush-to-zero, double and float: 2 304 steps per section, 0 differ. [padding]: under flush-to-zero a padded segment's end flows are never -0 and an unpadded one's are where `fmadd` fuses (672 checks fail without the zero). The segments case: 64-byte blocks, consecutive, inert padding in every block column, 4-slot padding, mixed port counts |
| `test_modal_bank [blocks]` (new) | a bank on blocked caller storage against an arena bank, bit for bit over 600 steps, audited steps included; the gaps stay poisoned; too many ports, a bad stride, a gap too large and a short span refused |
| `simd_guard` | 216/216 at Apple clang 21 -O2 (dev) and -O3 (release, release-float), LLVM 23 -O2 (the rtsan job), GCC 16 (the gcc job) and x86-64 SSE2; the universal job checks both slices, 432/432 (x86_64 at SSE2, arm64) |
| ctest (dev) | 472/472 (461 at e1d1bd1, + the 11 new cases), before every commit |
| pytest | 548 passed, 2 skipped (as at e1d1bd1), before every commit |
| GCC 16 (`test_simd`, not an exact-sign build) | every value; in one of [blocks]' three value sets 4 of 17 382 double runs differ only in a zero's sign (counted and warned; P5a's question 2 (a)'s kind) |

**Local CI** (`scripts/ci_local.sh -j 6 asan rtsan tsan float gcc lint universal` at 51fac48, the
Level-0 part's code, each job in its own build tree; logs in `build/ci-*.log`; every job passed
the first time, so nothing needed fixing)

| Job | Result |
| --- | --- |
| asan (LLVM 23, ASan + UBSan, Debug; T4 at 300 scenes) | pass: ctest 469/469 in 1 072 s, no sanitizer report; `test_simd`'s new cases at -O0 with no sign-only run |
| rtsan (LLVM 23, RealtimeSanitizer, -Werror with -Wfunction-effects) | pass: ctest 470/470, 0 warnings; `test_simd` every sign and `simd_guard` 216/216 at LLVM 23 -O2 |
| tsan (LLVM 23, the tsan label) | pass: 11/11 in 568 s (T4_fuzz_tsan 553 s; the planted race as its expected failure) |
| float (the float preset, PM_FLOAT) | pass: ctest 470/470 |
| gcc (GCC 16, -Werror) | pass: ctest 472/472, 0 warnings |
| lint (clang-format, ruff, clang-tidy 23) | pass; clang-tidy's 71 warnings (checks newer than CI's clang-tidy 18; none is an error) are e1d1bd1's, file by file and check by check (the same command run at e1d1bd1) |
| universal (arm64 + x86_64, Release, -Werror; every test binary again under Rosetta) | pass: ctest 479/479 (arm64), `simd_guard` 432/432 (216 per slice, x86_64 at SSE2 and arm64), all 37 test binaries under Rosetta (`test_simd` at SSE2, `test_simd_avx2` at AVX2 with FMA) |
| not run here | apple (the dev preset's ctest before every commit), python and python-float (pytest before every commit), bench (the measurements above), embedded-m7, fuzz-full, plugins, plugins-rtsan |

**GitHub CI** (PR #5, 2026-12-13). Two test fixes, no engine change:

- `simd_guard`'s twins (2b14441). Every x86-64 build at the SSE2 floor failed them by an
  instruction or two: clang 18 and 20, and CI's AppleClang. The twins are now required only where
  the twins' type fuses its multiply-add. Only there could a compiler fold the increment's
  negation and make a zero's sign depend on its vectorization; elsewhere a difference is a note.
  With the negated columns no negation is left to fold, and the twins guard the blocked tail's
  speed (`check_simd_guard.py`).
- P1.1a's macOS probe check. The wired key took one system call in each of three fresh instances
  on GitHub's Intel macOS runner, on code that had passed there the run before. macOS counts
  task-wide, and the probe's main thread joins the participant while it runs.
  - The check now judges a call or fault only if it recurs in the same block of every fresh
    instance; the probe records each window's block.
  - Checked locally: an in-process thread making a system call every 37 ms is not judged, and a
    call planted at block 7 of every instance fails.
  - The probe's own controls got the same rule after GitHub's Apple silicon runner counted two
    calls for one planted `sched_yield` (2026-12-14). On macOS, a planted call or fault is judged
    by its own window, not by the total. The empty-regions control runs up to three times and fails
    only on a window with a call or fault in every run. Linux's exact per-thread checks are
    unchanged.

**The verification of 2026-12-12** (at dd2816f; `artifacts/m3/p5b/verify-p5b-r1/`, its README: its
own harness, independent of `scripts/level0`, built unchanged against e1d1bd1 and dd2816f, hashing
every value an accessor shows after every step, as raw bits and with a NaN as one value: positions,
velocities, flows, efforts, port displacements, energies, the bank and cluster audits, contacts,
Y0, the weights, y0, mass, stiffness, the quiet thresholds, the boundary records and the outputs;
double and float, with IEEE subnormals and under `DenormalGuard`. Its scenes: T4 on new seeds,
with and without sub-stepped keys; A6 StringKeys at K = 0-8 with damper lifts, ramps and half
pedal; random StringLayout scenes, segments of one to four ports at every mode count mod 8, runs on
and off, audited or not, with non-finite efforts, (+0, -0) and subnormal states, `set_state` round
trips and retunes through the commit hook; direct ModalBank passes, arena banks of one to four
ports, a layout string's own bank at every tail length 1-41 and the generic path at 5-32 ports; the
run kernels called directly with lane sums that underflow or flush to -0; the typical scene with
pedal events; A6 groups of layout strings) confirmed Level 0. Apple clang 21 at -O2: 64 819 scenes,
at -O3 33 388, LLVM 23 at -O2 33 388, identical in raw bits; x86-64 at the SSE2 floor under
Rosetta, 23 681 at -O2 and 23 041 at -O3, identical with a NaN as one value (its NaN bits: the x86
row above). The renders (pmcore Release, under `DenormalGuard`; double and float): 48 `string_key`
renders, twelve keys with A6's top octave at K = 1-8 and two new MIDI files, 624 audio and
telemetry digests, and 32 `BridgeKey` runs (the two-axis board's 32-port generic path, the volume
velocity, the mics, the high band, the FDN), 1 264 digests, all identical. Its mutants were caught:
plain four-slot padding in 38 scenes (three- and four-port segments under flush-to-zero, zero signs
only, as the table of left-out forms says) and a layout bank's tail kept scalar in 408 (zero signs
only). The disassembly agrees with the reasons for leaving those forms out: e1d1bd1's
`ModalBank::free_loop` vectorizes its tail two-wide with a scalar remainder, as `free_loop_blocked`
does with the same floating-point instruction counts for one to four ports; with x = +0 and v =
-0, -(fma(c_q, x, d_k v)) is -0 and fma(-c_q, x, -d_k v) is +0. Every per-bank accessor on layout
strings, KeyTelemetry and the BridgeKey telemetry match e1d1bd1; the state round trip is exact in
all 9 600 layout lines of both trees, (+0, -0) states included; T3's records are identical; pmcore
exposes no ModalBank, CBString, StringLayout or `set_state` (question 5). On arm64 the run kernels'
inner mode loops (`apply_run<1-4>`, `free_run<3, 4>`, double and float) are vector with no
vector or floating-point stack access, LLVM 23's spill in `apply_run<2>` is gone, and
`dot_block_kernel<8>` makes 16 `fmla.2d` per chunk, with no stack access. The benchmarks
reproduced (7 rounds in double at load 2.6-4.5, 5 in float; `bench/`): BoardBank x0.925,
BridgeKey/0 x0.944, DamperStrings/0-2 x0.906-0.941, PianoScaleCluster/230/48 and /96 x0.937 and
x0.942, ModalBank/300/16 x0.918, DamperTypical/2 x0.973; in float ModalBank/300/16 x0.642,
BoardBank x0.812, BridgeKey/0 x0.875; DamperTypical/0 x1.002 [0.960-1.018] (minima 33.65 to 33.24
µs; the table's x0.985 lies in that range), StrikeMove/0 x1.213 (question 9), and the small arena
bank and the damped key of question 8. Its ctest (472/472; float 470/470), pytest (548 passed, 2
skipped), `simd_guard` (216/216) and asan job (469/469, no report) passed. No defect. Two things
this entry had not said, now in it: how widely x86's NaN bits differ (the x86 row above), and the
eight-port double dot block's spill at the SSE2 floor (the dot blocks above and question 10;
`mode_kernels.hpp`'s comment on the block says it too, a comment only).

**Questions** (all decided on 2026-12-13: "Your decisions" above)

1. **Blocks of the kernels' chunk, not of four modes, for one and two ports.** 6.3's first row
   stores each 4-mode chunk as one block. One- and two-port segments are stored in 8-mode blocks,
   the fused kernels' own chunk (three and four ports: 4-mode blocks, as 6.3 says): one memory
   stream still, and Level 0, where 4-mode blocks change zero signs on a layout string's own bank
   (left out, above). 4-mode and 8-mode blocks were not timed against each other, since the 4-mode
   form is not Level 0. Proposed: confirm, and amend 6.3's row to "each kernel chunk of a segment
   as one block", its status cell with the numbers below. **Decided** (decision 2, option (a)):
   confirmed; the 4-mode form, measured on `m3/p5b-neg` (question 13), changed no bit there but was
   slower, and is dropped. 6.3's first row reads "each kernel chunk of a segment (4 or 8 modes) as
   one block" (8dbe0ab).
2. **Four-slot padding for four-port segments too, keeping the dropped chunk's zeros.** 6.3's
   second row names three-port runs; four-port segments have the same 4-mode chunk and are padded
   the same way (no string has four ports today; `test_simd [padding]`, `test_string_layout
   [padding]` and the harness cover them). The rule is now "a segment is padded to its kernels'
   chunk", and `kSegmentAlign` (8) is the padding the sums are defined by. The dropped zero costs P
   x J vector adds per pass on every three- or four-port segment (6 in double at three ports),
   without a branch, and the gain below includes them. Proposed: confirm, and amend 6.3's row.
   **Decided** (decision 2): confirmed, and with decision 1 (question 12) without the dropped
   chunk's zeros, so the adds are gone (9bbcddb). 6.3's second row now pads "each segment to its
   kernels' chunk, four-port segments included" (8dbe0ab).
3. **The one-vector passes of P5a's question 8 (14b6e60).** Under Apple clang 21, the shipped
   toolchain, the block layout had already removed the spill and the change is level
   (`BM_DamperStrings/3` x1.004 [0.969-1.037], 5 rounds of the commit's before and after); under
   LLVM clang 23 at -O2 it removes the spill and gains 3.7% (`BM_DamperStrings/3`, x0.963
   [0.943-0.974], 5 rounds). Kept: it is Level 0, it helps a reference build, and it leaves register
   headroom (two vectors per pass hold 12 live vectors and the temporaries). Proposed: keep it;
   dropping 14b6e60 alone undoes it, and c2de75c's benchmark stands on its own. **Decided**
   (decision 4): kept.
4. **The negated columns, and the two forms left out with them, as one Level-1 step of signed
   zeros.** P5a's question 2 proposed (b) with P5b's negated columns; they change the reference
   build's zero signs, values unchanged, so they are not on `m3/p5b` and come to you on their own
   branch with digests before and after, the 4-mode blocks and plain padding with them if you want
   those. For that step: dropping a chunk is exact here because an inert chunk's free increment is
   -0 without an effort and +0 with one; if the negated columns make the first +0, the dropped zero
   must reach the free sums without an effort, and the next free sums, too (`test_simd [padding]`
   and the padding harness show it). **Decided** (decision 1): the negated columns approved as
   Level 1, signed zeros only, with plain four-slot padding (question 12), which drops the zero;
   the 4-mode blocks dropped (question 13). Merged in fc5f69d.
5. **The bindings' state round trip** (6.3's list). pmcore exposes keys (`StringKey`, `BridgeKey`,
   `KeyChord`), whose strings are arena strings, and no per-mode state, so no binding reaches a
   layout string. A C++ round trip through the same accessors stands in (`test_string_layout
   [accessors]`). Exposing layout strings or mode state to Python would be new API, for the toolkit
   ADR. Proposed: leave it there. **Decided** (decision 4): the C++ round trip stands in.
6. **A negative zero written by `set_state`** (the same at e1d1bd1). From such a state the run path
   and the per-bank path differ in the sign of an exactly zero free increment, values equal (the
   padded chunk negates; the bank's scalar tail folds the negation): one zero sign per step on the
   mixed scene. `string_layout.hpp`'s bit-identity paragraph now says so, and no longer claims that
   a lane started at +0 never becomes -0 (a fused product too small for a subnormal rounds to -0).
   Proposed: leave it; `set_state` writing +0 for -0 would be a Level-1 change of zero signs.
   **Decided** (decision 1): with the negated columns the two paths agree from such states (0 of
   1 000 round-trip steps differ, double and float; the approved step's subsection), and
   `set_state` is unchanged.
7. **`scripts/level0`'s blind spots** (since P5a). `digests.py compare` does not check the exit
   status of the tests the working tree adds (the build lines "N tests, M failed" do), and on x86
   `test_simd` and `test_simd_avx2` register the same test names, so one binary's record replaces
   the other's. The digest patches are generated by three scripts kept in `artifacts/m3/p5b/`
   (`b2/digest/make_patch.py`, then `b3/digest/add_generic_hooks.py`, then
   `b3/digest/layout_real_modes.py`), so a change to a hooked call site needs all three, in that
   order. Proposed: fix both in `digests.py`, and move the generators into `scripts/level0`, before
   P3 changes the call sites. **Decided** (decision 4): as proposed, before P3. **Landed**:
   0c8ff15 and 00164f3 ("Question 7 on this branch").
8. **About 1-3% on A6's damped sub-stepped key and the small arena banks.** The arena path runs
   e1d1bd1's kernels, with one predictable branch per bank call (contiguous or blocked) and the
   accessors' choice once per loop. `BM_DampedSubsteppedKey/43/2/0` (idle, dampers engaged) is x1.011
   [1.003-1.034] in the focused 10-round A/B (x1.018 [1.006-1.045] in float, 7 rounds), its lift
   commits (mode 3: one host update re-preparing the key's six strings) x1.020-1.032 and /60/2/0
   x1.015 in an 8-round A/B, `BM_ModalBank/48/2` x1.009 [0.996-1.044]; the other sub-stepped keys
   and arena banks are level (x0.99-1.01), and the earlier
   builders' float figures (the typical scene x1.006-1.010, `BoardRadiate/1` x1.013) did not recur
   (x0.982, x1.001 and x1.003 here). The verification's 7 rounds (load 2.6-4.5): `BM_ModalBank/48/2`
   x1.031 [0.959-1.041] (minima 40.7 to 41.1 ns; x1.012 in float), `BM_DampedSubsteppedKey/43/2/0`
   x1.012 [1.006-1.042]. Proposed: accept it; look again if P3's profile of the fast clusters points
   there. **Decided** (decision 4): accepted.
9. **`BM_StrikeMove/0`, a strike point moved through the commit hook, is 20% slower** (the only
   benchmark above `compare.py`'s 15%: +24.9% against the baseline; against e1d1bd1, 8 rounds, 0.227
   to 0.275 µs per update, x1.204 [1.188-1.218]; `/1`, with contacts, x1.022; the verification's 7
   rounds: x1.213 [1.168-1.278] and x1.043 [0.955-1.075]). Its strings are
   StringLayout strings, now on blocks, so the hook's re-prepare takes the strided paths: the Y0
   sums of `ModalBank::prepare()` in `with_modes`' general form, and `recompute_flows()`'s strided
   form, `column_dot` out of line, which reads each mode through the accessor (sampled: `column_dot`
   16% of the time, where e1d1bd1's `recompute_flows()`, its `simd::dot` inline, took 8%, and
   `prepare()` 29% against 24%: together about the 48 ns). It is one update at the control rate, not
   the per-sample path; the same strided `recompute_flows()` also runs at the host rate for a layout
   string in an A6 group (`substep_idle_commit`), which only the tests build today and no benchmark
   measures. Proposed: a chunk-wise `column_dot` and a blocked form of `with_modes` (each chunk's
   modes are contiguous, so a chunk of 8 is one of `simd::dot`'s lane vectors, and two chunks of 4
   make one), the same lanes and order and so Level 0, as its own small step with numbers before and
   after. **Decided** (decision 3): fix it now, as proposed, as a Level-0 step. **Landed**:
   50adb12, with 69ccc64's benchmark of the A6 idle step ("Decision 3 on this branch"): Level 0
   against 1ff8298; x0.84 against 1ff8298's code, x0.997-1.012 against e1d1bd1 (float
   x1.036-1.046).
10. **The eight-port double dot block spills at x86-64's SSE2 floor** (the verification's finding;
    `artifacts/m3/p5b/sse2-dot/`). A port's four double lanes are two SSE2 vectors, so the block's
    16 partial sums take all 16 XMM registers: Apple clang 21, at -O2 and -O3, passes three of them
    through the stack each 4-mode chunk (a store and a reload each) and moves others with ten
    register copies, 71 instructions per chunk of eight ports, where the four-port block takes 31
    per chunk of four and no stack access. Float's eight-port block, the blocks of one to seven
    ports and AVX2's (a port's four doubles in one f64x4: eight `vfmadd231pd` per chunk) do not
    spill; the three-port run loops spill at the SSE2 floor in e1d1bd1 as here. Not measured: this
    Mac runs x86 code under Rosetta only. llvm-mca (LLVM 23) estimates, per chunk of eight ports:
    two four-port blocks 16.0 cycles on every core, bound by SSE2's separate multiplies and adds;
    the eight-port block the same 16.0 on Ice Lake, but 19.0 on cores that allocate four
    instructions a cycle (Haswell, Broadwell, Skylake to Cascade Lake; llvm-mca's Skylake model
    assumes six and gives 16.0), where its spills and copies bound it: up to about 19% more time in
    the double board's flow sums on most Intel Macs (the spills' store forwarding not modelled). At
    AVX2 the eight-port block estimates 5.0-5.5 cycles against 8.0-10.0 for two four-port blocks. ADR-0003's Q9 (a), approved, makes
    x86-64-v3 (AVX2 and FMA) the floor of shipped x86 builds, a Level-1 step still to come; until
    it lands, the universal build's x86 slice is SSE2. Options: (a) eight ports on every backend, as
    now; (b) the block by the register budget, four ports for double at SSE2 and eight elsewhere,
    Level 0 by construction (a port's sums are its own whatever the block; `test_simd [dot]` checks
    B = 1-8 at the backend's width) and arm64's code unchanged; (c) measure on an Intel Mac first.
    Proposed: (a), since the shipped floor will be AVX2, where the eight-port block fits and is
    estimated faster; (b) if an SSE2 build is to ship before Q9 (a) lands. Since open question 27
    (2026-12-13) no Mac runs x86-64 code, so the Intel Mac estimate is moot. At the SSE2 floor
    only Linux builds remain. **Decided** (decision 4): (a), eight-port dot blocks on every
    backend.

**The negated columns and plain four-slot padding (Level 1, signed zeros only), approved on
2026-12-13** (built on `m3/p5b-neg` from `m3/p5b` at c204201, PR #6, and merged here as fc5f69d;
evidence in `artifacts/m3/p5b/neg/`, `notes.md` first, and the verifications' folders, copied from
that worktree). Three code commits answered P5a's question 2 (b) and this entry's question 4, each
its own decision: 1582418 (the negated columns) and 9bbcddb (the table of forms' third row),
approved (decision 1), and 4d7034c (its second row), measured and dropped (decision 2; reverted
in 952ddc5). `scripts/level0` gained a sum that hashes every zero as +0 (0d86ea2, d945e10). In
every build checked every value stays bit for bit `m3/p5b`'s, a NaN compared as a NaN; only the
signs of exact zeros change, which ADR-0003 2.1 counts as Level 1.

- **The negated columns** (1582418; 6.3's third row). ModalBank stores ncq = -c_q and ndk =
  -delta, and so do the one-port elements; a zero coefficient (an unset mode, StringLayout's
  padding) is stored as -0. Every kernel computes the free increment as fmadd(ncq, q + h v, ndk
  v), with no result negated: `mode_kernels.hpp`'s increment (vectors and scalar tails), the
  generic path's `increment_kernel` (a board's) and `free_elements` (the bridge's high band).
  Negating an operand is exact, so every value is the same. Before, the sign of an exactly zero
  increment (zero terms of opposite signs, or an exact cancellation) was the compiler's: -0 where
  the loop kept the negation (the layer's vectors, the loops clang vectorized; every loop at the
  SSE2 floor and under GCC -O0), +0 where the compiler folded it into FNMADD (scalar code under
  clang, and under GCC from -O1). Now it is +0 in every build and every loop. Three
  consequences:
  - `test_simd` holds every kernel, at the backend's width and at width 1, to a frozen copy of the
    scalar kernels with the negated columns (`negated_mode_kernels.hpp`), bit for bit, in every
    build: `PM_TEST_EXACT_SIGNS` and its CMake detection are gone. Against the legacy kernels it
    requires every value and counts the runs that differ in a zero's sign alone.
  - The run path and the per-bank path agree bit for bit from states with negative zeros
    (question 6): the round trip's 1 000 sign differences in 1 000 steps, double and float, are
    gone (0 of 1 000), and the test now requires that. Under flush-to-zero, `test_string_layout`'s
    scenes had 603 steps whose zero signs differed between the paths; now none. A lane sum of -0
    (a fused product that underflows with IEEE subnormals, or a result flushed under
    flush-to-zero) still turns +0 where the run path's padding adds an inert slot's +0, as at
    `m3/p5b`: from q = +0 and v = -copysign(denorm_min, w_beta), a padded string's beta end flow
    is -0 per bank and +0 in its run (`test_string_layout`, "with IEEE subnormals a padded run
    turns an end flow of -0 from underflowed products +0").
  - An inert slot's increment stays -0 without an effort (fmadd(-0, +0, -0 x +0)), so the dropped
    chunk's zero works as before (question 4).
- **Four-slot padding without the dropped chunk's zero** (9bbcddb; the table's third row). A run's
  sums become those of its segment padded to the kernels' chunk. A lane of -0 (an underflowed
  product, or a flushed one under flush-to-zero) stays -0 where eight-slot padding's inert chunk
  turned it +0. Removed: `take_dropped`, the kernels' `dropped` argument, `inert_chunk_zero` and
  the guard's 16 kernels with the zero (200 checks). It changes no test digest in the reference
  build; `test_simd [padding]` counts 135 of 1 980 runs per type that differ in a zero's sign
  alone with products below the subnormals, 8 with flushed ones. It costs and gains nothing
  measurable.
- **Four-mode blocks for every port count** (4d7034c; the table's second row, 6.3's first row as
  worded). A one- or two-port chunk of eight modes becomes two blocks. No vector crosses a block
  (AVX2's eight floats of such a chunk become two vectors of four), and a tail that spans two
  blocks takes each mode's offset. With the negated columns it changes no bit, not even a zero's
  sign. It is slower, though: x1.02-1.04 in double and x1.04-1.06 in float on the layout runs of
  one- and two-port strings. The standalone kernels compile to the same instructions, so the cost
  lies in the code inlined into the runs; it was not isolated. This is the measurement question 1
  lacked; on it you dropped the form (decision 2, option (a)), and 952ddc5 reverts it ("Your
  decisions" above has the revert's before and after).

**Values and zero signs, per build** (`artifacts/m3/p5b/neg/tools/l0_tree.sh`, `l0_matrix.sh`; records
in `level0/<build>/`). Each tree is exported, `scripts/level0`'s hook applied, the suite built in
double and in float and every ctest test run in its own process. Each test's kernel passes are
hashed three ways: every bit; a NaN as one value; and a NaN as one value with every zero as +0,
the zero told by its bits (d945e10: under flush-to-zero x == 0 holds for a subnormal too). The
table compares `m3/p5b` with the branch's code head (4d7034c) over the 467 tests both have (3
renamed, 4 added); in the reference builds 4d7034c changes no bit, so there the counts are this
branch's head's too ("Your decisions" above). Over the tests all three trees share, the negated
columns alone give the same counts in every build: the padding and the blocks change no test
digest, but for one test's NaN bits under GCC 16. The suite's flush-to-zero sections and its IEEE
ones run in every build.

| Build | Tests | Zero signs alone (double; float) | NaN bits alone | Values or exit codes | `test_simd` at the head: verdict; runs differing from the legacy kernels in a zero's sign alone (`m3/p5b`'s) |
| --- | --- | --- | --- | --- | --- |
| Apple clang 21 -O2 (RelWithDebInfo: dev), the reference | 467 | 62; 62 | 1; 1 | none | passes; 228, 226, 360, 372 (`m3/p5b`: passes; none) |
| Apple clang 21 -O3 (Release) | 467 | 62; 62 | 1; 1 | none | passes; 228, 226, 360, 372 (`m3/p5b`: passes; none) |
| LLVM clang 23.1.7 -O2 | 467 | 62; 62 | 1; 1 | none | passes; 228, 226, 360, 372 (`m3/p5b`: passes; none) |
| GCC 16 -O2 | 467 | 51; 51 | 1; 1 | none | passes; 118, 126, 180, 180 (`m3/p5b`: passes; 216, 222, 360, 384, 4) |
| GCC 16 -O3 | 467 | 62; 62 | 1; 1 | none | passes; 228, 238, 360, 372 (`m3/p5b`: passes; none) |
| Apple clang 21 -O0 (Debug) | 466 | 163; 163 | 1; 1 | none | passes; 240, 384 (`m3/p5b`: passes; 480, 744) |
| Apple clang 21 -O1 | 467 | 51; 50 | 1; 1 | none | passes; 12, 12 (`m3/p5b`: passes; 226, 226, 348, 360) |
| Apple clang 21 -Os (MinSizeRel) | 467 | 51; 50 | 1; 1 | none | passes; 60, 58, 96, 96 (`m3/p5b`: passes; 216, 216, 360, 384) |
| x86-64 at the SSE2 floor (Apple clang 21 -O2, Rosetta) | 467 | 165; 166 | 1; 1 | none | passes; 216, 216, 724, 736 (`m3/p5b`: passes; none) |

`test_simd`'s four counts are its kernel runs with special values, of 9 462 each: double and
float with IEEE subnormals, then both under flush-to-zero (GCC -O2's fifth, at `m3/p5b`: blocked
against contiguous kernels; at -O0 the pair is float's at the head and double's at `m3/p5b`, the
other precision's runs agreeing in every sign). Its exact comparison, against the negated kernels at the backend's
width and at width 1, passes in every build. `scripts/level0/run.sh` itself, run once on the
reference build with the renders (`LEVEL0_ZERO_SIGNS=1`, `level0/runsh/`), agrees: 62 tests in
zero signs alone and 1 in NaN bits alone per precision, the 17 render records identical. It exits
1 only because the three renamed tests are missing under their old names.

**Every build now gives the reference build's zero signs** (the head's digests of each build
against Apple clang 21 -O2's, every bit; `tools/l0_summary.py --cross`). -O3 and LLVM 23 -O2 are
identical in all 471 tests, in double and in float, and so they were at `m3/p5b` but for LLVM 23's
2 tests in zero signs and 1 in NaN bits. -O1 and -Os are identical in 470; at `m3/p5b` 30
(double) and 29 (float) more differed in zero signs. The one test left, the tail test above, differs
in its own input in both trees: it sets a float subnormal with `set_state` under flush-to-zero,
which the -O1 build stores as the subnormal (5 x the smallest float) and the -O2 build flushes to
+0 at run time (traced pass by pass, `notes.md`; -Os differs in the same test), so it is a value
in the test's input, not a sign the kernels make. GCC 16 -O2 and -O3 are identical in 470, the
last differing in NaN bits alone (`test_string_layout`'s non-finite case); at `m3/p5b` 35 more
differed in zero signs. At -O0, 39 tests (double) and 34 (float) differ from -O2 in value, at
`m3/p5b` and at the head alike (not examined here; the suite's Debug build, without `simd_guard`,
has 466 tests in common); of the rest none differs in zero signs, where at `m3/p5b` 129 and 134
did. Across compilers the suite's inputs differ (libstdc++'s random distributions), so GCC is
compared with itself; the kernels' agreement across every build is `test_simd`'s, exact against
the same frozen kernels in each.

**Renders and scenes.** pmcore (Release, under `DenormalGuard`) renders every reference scene alike
at `m3/p5b` and at each of the three commits: 17 records (12 renders, `piano.json`'s four "cannot
render a piano yet" and pmcore's own), the output and every telemetry array, identical in every
bit. The verification harness of 2026-12-12 (above), compiled unchanged against
each tree but for its value digest, which now tells a zero by its bits, ran at Apple clang 21
-O2 (`verify/digests2/`). Of 43 699 scenes (T4, StringKeys, layout scenes, banks, the typical
scene, rigs) and 19 200 padding scenes, none differs in value. Each commit's share:

| Commit | Scenes differing in zero signs alone (43 699; 19 200 padding) | NaN bits alone | Negative zeros hashed |
| --- | --- | --- | --- |
| The negated columns, against `m3/p5b` | 7 017; 5 346 | 1 515 (the layout scenes with a non-finite effort) | 32.2 M to 27.8 M; 207 925 to 179 471 |
| The padding, against the negated columns | 1; 37 | 0 | 27.8 M (+300); 179 471 to 179 817 |
| The blocks, against the padding | 0; 0 (identical in every bit) | 0 | unchanged |

The typical scene is identical in every bit at every commit. The changed signs concentrate in
the bank and layout scenes, whose states hold zeros of both signs and subnormals, and in the
sub-stepped keys: 57 of the 62 tests that change in the reference build are A6's.

**Verification** (the policy of 2026-12-08; `verify/`). One round, no defect. Eight mutants, each
caught: vectors negating the result again (`test_simd`, `test_string_layout`); +0 in the padding's
or an unset mode's negated columns (`test_string_layout`, `test_modal_bank`); `c_q()` returning
the stored negation (`test_modal_bank`, the sub-stepping tests); the generic increment and the
elements' negated (`test_modal_bank`, `test_board_standin`, `test_high_band`); a blocked vector's
offset in its block, and a two-block tail taken as one (`test_simd`, `test_string_layout`). The
asan job's build (LLVM 23, ASan and UBSan, Debug) ran the eleven affected test binaries at
4d7034c: all pass, no report.

**The verification of 2026-12-13** (round 1, at 1af71dd; `artifacts/m3/p5b/verify-neg-r1/`, its
notes.md): its own harness (11 080 scenes per build, double and float, IEEE and flush-to-zero) on
nine builds, `m3/p5b` against this branch: no value differs anywhere; the zero-sign counts, the
benchmarks and the hot loops' code reproduce. No code defect; two wording defects, fixed here
(`artifacts/m3/p5b/fix-neg-r1/`), each with a test that failed on the old claim first:
- The run and per-bank paths can differ in a zero's sign with IEEE subnormals too, but only from a
  lane sum of -0 to which the run's padding adds an inert slot (above, the negated columns' second
  consequence; question 11; `string_layout.hpp`'s "Zero signs", which replaces its
  "Flush-to-zero"; `mode_kernels.hpp`'s opening; `cluster.hpp`). `test_string_layout` pins it:
  where the multiply-add is fused, 16 of 40 cases differ in the zero's sign (double and float,
  one to four ports, every padded segment with a whole chunk); at the SSE2 floor (unfused) none.
  At `m3/p5b` the same scenes differ in 20 of 40 where fused (none at the SSE2 floor): also the
  three- and four-port segments of one whole chunk, whose sums it takes padded to eight slots (the
  dropped chunk's zero; 9bbcddb's bullet). The verification's probe (one to three ports, 9 to 17
  modes) differs alike in both trees.
- A mode at rest (q = v = +0) gives an increment of -0, not +0: the proposed text for 6.3's third
  row now limits +0 to zero terms of opposite signs and exact cancellations. `test_simd` pins the
  five kinds of exact zero (at rest, inert, opposite signs, both -0, a cancellation) on the backend
  and at width 1, and the legacy kernels' -0 at rest.

Its minor point, that 5 of the 17 render records are not renders, is now in "Renders and scenes".
Runs: ctest (dev) 475/475; pytest 551 passed, 2 skipped; both tests pass in float, under GCC 16
and at x86-64's SSE2 floor (Rosetta); `test_simd` also at AVX2 (`test_simd_avx2`, Rosetta). The
asan job (`scripts/ci_local.sh -j 6 asan`): 471/472, the failure UBSan's report on the new
`test_simd` case, whose null effort pointer the legacy kernels read; with a zero array instead,
both changed binaries pass under ASan and UBSan, no report. `core/` changes comments only: in the
dev build every binary but the two tests keeps its machine code byte for byte (`otool -t`).

**Round 2** (at 30760be; `artifacts/m3/p5b/verify-neg-r2/`, its notes.md): 204 000 scene
comparisons of its own on seven builds, 84 pmcore renders and `scripts/level0/run.sh`: no value
differs, the head's zero signs are the same on Apple clang 21 -O2 and -O3 and LLVM 23, no hot
loop gains a spill on Apple clang, the benchmarks reproduce. No code defect; two wording defects
in the two paragraphs above, fixed in text alone (`artifacts/m3/p5b/fix-neg-r2/`): the first
bullet gave the head's pattern as `m3/p5b`'s (the new case, transplanted to c204201, fails there
in exactly the four extra cases, 10 of 20 per type, fused), and the runs gave
`test_string_layout` an AVX2 run it has no target for. It passes in a build at
`PM_SIMD_LEVEL=avx2` (x86-64, Rosetta: 83 477 assertions, the new case's 16 of 40 included), as
`test_simd` does (485). Not measured: round 2's loop tables show vector loops' stack traffic
moving both ways from `m3/p5b` at x86-64's SSE2 floor (17 functions up, 55 down) and under GCC 16
(18 up, 36 down), which bears on questions 11 to 13.

**Round 3 was not run** (2026-12-13). Rounds 1 and 2 found no defect in the code, only in this entry's claims and in comments (fixed in 30760be and d4ad7ca); by the verification policy only a code defect starts another round. Instead, the questions and this subsection's summary were read once more against the builder's and the verifiers' reports before the pull request.

**Local CI** (`scripts/ci_local.sh -j 6 asan rtsan tsan float gcc lint universal`, at the code
head with d945e10; `logs/ci-*.log`): every job passes. asan 470/470 in 1 117 s, no report; rtsan
471/471, no warning (-Wfunction-effects, -Werror); tsan 11/11; float 471/471; gcc 473/473, no
warning; lint passes, clang-tidy 23's notes 73 (P5b's 71 and two on 4d7034c's new comparisons,
modernize-use-integer-sign-comparison, of which the tree holds 12 more); universal 480/480 and
every test binary again under Rosetta, `test_simd_avx2`'s exact comparison included.

**Benchmarks** (release; 5 interleaved rounds per comparison, 1-minute load 2.4-7.0; each commit's
message gives its table). The negated columns against `m3/p5b`: x0.95-1.01 on the layout runs,
the three-port damper strings and the typical scene (DamperTypical/0 x0.994, /2 x0.984;
PianoScaleCluster/230/48 x0.987; ModalBank/300/16, the generic path, x0.971), within the rounds'
spread for many. The padding: level (x0.98-1.01). The four-mode blocks: above.

**ADR-0003's wording, approved on 2026-12-13** (applied in 8dbe0ab, with a note after 6.3's table
that gives your words and what the amendment records). The ADR departs from the drafted text in:
four-slot padding named in 2.1 and 6.3's heading (decision 1 approved it as Level 1 and the second
row's status says so); ": 6.3" at the end of 2.1's parenthesis; "(Level 1, approved on 2026-12-13)"
after the second row's status (decision 1); the second row's Change cell in decision 2's wording;
P5b's in-place numbers in the Measured cells (the second row's about −1% on three-port strings, with
eb7320f, and level without the inert chunk's zero, where the draft had "level"; the third row's
x0.95-1.01, the draft's, marked "(P5b)"); in the first row's status, "(`across_bench`,
`aosoa_bench`)" kept and "P5b's digests" added; the zeros typeset as math. Each is listed in
"Decisions 1 and 2 on this branch" above. The text as drafted:
- 2.1, first paragraph: "and the SIMD changes of 6.3 are Level 0" becomes "and the SIMD changes of
  6.3 are Level 0, but for the negated columns, which are bit-identical up to the sign of zero
  (Level 1, approved on 2026-12-13)".
- 6.3's heading: "Bit-identical changes (Level 0)" becomes "Bit-identical changes (Level 0; the
  negated columns up to the sign of zero)".
- 6.3's third row: status "bit-identical" becomes "bit-identical up to the sign of zero: an exactly
  zero free increment whose two terms are zeros of opposite signs, or cancel exactly, is +0 in
  every build, where kernels that negate a result gave -0 in their vector loops (a mode at rest
  still gives -0, as before) (Level 1, approved on 2026-12-13)"; measured in place, in double,
  x0.95-1.01.
- With 9bbcddb, the second row: status "counted, not run" becomes "bit-identical up to the sign of
  zero: a lane sum of -0 keeps its sign where eight-slot padding's inert chunk made it +0"; level.
- Without 4d7034c (decision 2), the first row: "each kernel chunk of a segment (4 or 8 modes) as one
  block", as question 1 proposes; status "bit-identical; 4-mode blocks for one and two ports
  measured x1.02-1.06 slower (P5b's candidate)".

**Questions** (decided on 2026-12-13)
11. **The negated columns (1582418).** Proposed: approve as a Level-1 change of signed zeros: every
    value unchanged, every zero's sign then the source's in every build, `test_simd` exact in
    every build, and the run and per-bank paths in agreement from states with negative zeros
    (questions 4 and 6; where a lane sum is -0 the run path's padding still makes it +0, IEEE or
    flush-to-zero, as at `m3/p5b`). **Decided** (decision 1): approved; merged in fc5f69d.
12. **Four-slot padding without the dropped zero (9bbcddb).** Proposed: approve. It removes a
    mechanism that existed only to keep eight-slot padding's zero signs, and costs nothing.
    **Decided** (decision 1): approved; merged in fc5f69d.
13. **Four-mode blocks (4d7034c).** Proposed: drop it (a revert) and amend 6.3's first row as
    question 1 proposes, since it is slower and changes no bit. **Decided** (decision 2, option
    (a)): dropped, reverted in 952ddc5; 6.3's first row amended as question 1 proposed (8dbe0ab).

Renders to listen to: none new (every render identical in every bit at each step).

### P5a: the SIMD layer and the string kernels written for double (ADR-0003 P5) — merged as 190be64 (PR #4)

Branch `m3/p5a` from `milestone/m3` at aa0e92b (the double baseline), the engine's first step by
open question 26: 4b1877f (the layer), 4bd70d7 (the string kernels written with it), 12dee48
(`scripts/level0`, the digest check), 141d50b (the verification's third round: universal builds'
flags, the sign of an exact zero stated), 97b4be3 (clang-tidy 23's notes), this entry, and the
fixes of the three verifications of 2026-12-12 (below). ADR-0003 6.2 designs the layer, and its 9.1,
amended on 2026-12-11, puts P5 first. This is P5's first half: the layer, and the string kernels
the audio path runs, written for double and run through the same code in float. 6.3's layout and
kernel changes (a 4-mode chunk stored as one block, padding to 4, the negated columns, the board's
8-port dot blocks) and the strided per-string accessors they need are P5b. Level 0 (ADR-0003 2.1)
holds, a NaN compared as a NaN, in the reference toolchain's builds (every shipped binary) and in
most others: every digest below is the same before and after, so there was nothing to re-baseline
(no golden digests exist). Two kinds of sign bit escape it, both accepted by you on 2026-12-12
(question 2, (a) and (c)): in unshipped builds, arm64 GCC at -O1 and -O2 (the gcc job's), clang at
-O0 (the asan job's) and clang at -O1 and -Os (no preset's or job's), exact zeros change sign,
values unchanged, in whole scenes; and in every optimized build, the reference toolchain's
included, the NaNs a scene holds after a non-finite effort change their sign bit in most such
scenes, every finite value and every zero's sign unchanged (the two findings below, from the
verifications).

- **The layer** (`core/include/pm/simd/simd.hpp`, 6.2). Types: `simd::ref<T, W>`, the scalar
  reference (W lanes in an array, every operation lane by lane in T; the Cortex-M7's backend and
  `PM_SIMD_LEVEL=scalar`'s); NEON `f64x2`, `f32x4`; x86-64 `f64x2`, `f32x4` (SSE2, x86-64's floor;
  question 1) and, built for AVX2, `f64x4`, `f32x8`. `vec<T, W>` is the native type where the
  backend has one, else the reference. Operations: load, store, broadcast, zero, add, sub, mul,
  neg, fmadd, bit_clear, abs, widen_lo, widen_hi and reduce_tree, the fixed pairwise tree over the
  lanes in lane order, ((x0 + x1) + (x2 + x3)) + ((x4 + x5) + (x6 + x7)), which each backend makes
  with its pairwise adds. `fmadd` is `pm::fmadd`'s rule from its one constant `kFastFma<T>`: the
  fused instruction where it holds, a rounded product and a rounded sum where it does not; the
  reference's `fmadd` is `pm::fmadd`. One level per build (2.5): the CMake cache variable
  `PM_SIMD_LEVEL`, PUBLIC on `pm_core`: `native` (the default: NEON on arm64, SSE2 on x86-64,
  scalar elsewhere), `scalar`, or `avx2` (`-mavx2 -mfma` on the build's x86-64 targets, the x86_64
  slice of a universal build; with no x86-64 target the level stops at configure,
  `cmake/PmSimdLevel.cmake`). No runtime dispatch.
- **The string kernels** (`core/include/pm/resonators/mode_kernels.hpp`): `free_modes`,
  `apply_modes` (and its out-of-line audited form) and `step_modes`, written once with the layer.
  A chunk of L lanes (8 for one or two ports, 4 above, as before) is L / W vectors of the backend's
  width W (NEON: 2 doubles or 4 floats; AVX2: 4 or 8; scalar: 1), lane l in lane l % W of vector
  l / W, so every lane accumulates the modes it did and the tree adds the lanes as before. The
  scalar tail runs the same per-mode functions on the one-lane reference. The padded fused step
  takes a chunk's vectors in passes of at most two vectors and eight partial-sum vectors
  (`step_pass_vectors`; on NEON, double's 4, 4 and 2 vectors at one, two and three ports in passes
  of 2, 2 and 1, float in one pass). Inlined into StringLayout's runs, whole double chunks ran out
  of registers in every effort-carrying variant, the variants of moving strings (8, 16 and 12
  partial-sum vectors with the efforts' terms: 6-24 stack accesses per chunk); the passes took the
  typical scene from 37.7 to 33.8 µs and the one-port piano-scale proxy from 26.8 to 23.5 µs
  (interleaved A/B, `artifacts/p5a/bench/split*`). With them every loop keeps its vectors in
  registers but one, found by the verification: inlined into `StringLayout<double>::apply_run<2>`,
  the two-port step with both effort kinds (`step_modes<double, 2, true, true>`, an undamped string
  during hammer contact) stores and reloads three vectors per four modes in both of its passes
  (a partial sum and two broadcasts; Release and RelWithDebInfo alike; the out-of-line guard kernel
  has none; `artifacts/p5a/verify-r1/asm/`). It costs time only, and only then (question 8). A
  lane's sum takes the same modes in the same order in any pass and the passes hold whole subtrees
  of the tree, so every bit is the one pass's. Every caller is unchanged: StringLayout's runs (the fused
  step, the free pass, the four-port apply, the non-finite own-modes paths) and ModalBank's
  per-bank passes (hammers, strings outside a layout, A6's fast-cluster banks, case banks: every
  bank of up to four ports). The dampers' strings run the three-port fused step. A6's idle pass
  (`fused_idle`) and the board's generic path (more than four ports) are not these kernels and are
  unchanged (the board's dot blocks are 6.3's, P5b).
- **The guard** (6.2, "a benchmark or an instruction-count check guards every one"):
  `tests/cpp/simd_guard.cpp` holds the 76 kernels the audio path runs, out of line under fixed
  names (double and float: the fused step for one to three ports in each effort combination, the
  padded free pass for one to four ports, the padded four-port apply, ModalBank's free and apply
  passes for one to four ports). `tests/cpp/check_simd_guard.py`, the ctest `simd_guard`, counts
  each one's vector and scalar floating-point instructions in the executable (objdump and nm, by
  address) against minima from the kernel's structure (per vector, the operations no exact
  transformation removes) and, for the padded kernels, a scalar maximum (the final trees). A kernel
  turned scalar fails both. Registered in optimized builds where CMake finds objdump and nm and
  python3 is on the path; a universal binary is checked slice by slice (the x86_64 slice under
  `arch`, reported as not checked where it cannot run). 76/76 on NEON and on x86-64 AVX2.
- **AVX2** (6.2: "written and checked bit-identical to scalar in CI's x86 jobs"): on x86-64,
  `test_simd.cpp` also builds as `test_simd_avx2` at `-mavx2 -mfma` (header-only, no core object
  linked), so every x86 CI job (macos-x86_64, linux-clang, linux-gcc; locally the universal job's
  x86_64 slice under Rosetta, which runs AVX2 and FMA though its CPUID does not advertise them)
  checks the AVX2 backend against the scalar reference and the frozen scalar kernels, whatever
  the build's level. CI does not build the whole suite at `PM_SIMD_LEVEL=avx2` (question 4).

**Level 0: the evidence** (`scripts/level0/`: `kernel_digest.patch` adds a hook at the kernels'
call sites in StringLayout and ModalBank, which read the same at aa0e92b and now; `digests.py` runs
and compares; `run.sh BASE WORKDIR` does both trees; outputs in `artifacts/p5a/level0/`, and with
the raw sums in `artifacts/p5a/level0-nan/`). Every check compares a NaN as a NaN and every other
bit exactly, signed zeros included; the second finding below says why a NaN's own bits are not
held.

| Check | Scope | Result |
| --- | --- | --- |
| Every test scene | `run.sh aa0e92b`: every ctest test (444; `fuzz-full` left out, as the presets do) in its own process, built with the hook (each kernel pass's written state and flows hashed, a NaN as one value, signed zeros apart; since the second verification also every bit, the raw sum), in double and in the float configuration (`PM_FLOAT`) | double: 236 tests run string kernels, 506 205 444 passes, all 444 digests identical; float: 506 888 962 passes, all 444 identical; aa0e92b against itself identical (deterministic). Run again with the raw sums (`level0-nan/`): the same, and in raw bits one test differs, in its NaNs only, in double and in float (`test_string_layout`'s non-finite case; the second finding below) |
| Every render scene | `run.sh`'s renders: pmcore without the hook (Release), every scene in `scenes/` in double and float, the MIDI scenes with T19's typical and dense files; SHA-256 of the output and of every telemetry array | 16 renders identical (string_key A0, C4 and C7, the last an A6 sub-stepped key; C4 with both MIDI files; silence); `piano.json` raises the same "cannot render a piano yet" in both |
| Kernels against the frozen scalar kernels | `test_simd`: each kernel against `tests/cpp/legacy_mode_kernels.hpp` (aa0e92b's kernels, namespace renamed) and against its own width-1 instantiation: every port count, effort combination, tail (N 0-27, 37, 48, 95-97; padded 0-6 and 12 chunks) and pass count, audited and not, 6 steps each, on random state, then subnormal and signed-zero state, then the same under flush-to-zero | 18 924 runs per type and setting, 0 differ (Apple clang 21 -O2 and -O3; AVX2 with FMA under Rosetta) |
| AVX2 against scalar, every test scene | x86-64 under Rosetta, the macOS SDK fusing (`kFastFma` true): the whole suite with the hook at `PM_SIMD_LEVEL=avx2` against the same source at `scalar` with `-mavx2 -mfma` | 449 tests each in double and float (505 341 346 and 506 025 072 passes): every digest and exit status identical |
| Mutants | changes to the layer and the kernels: each tree reordered (f64x2, f32x4), an unfused multiply-add, a tail lane shifted, negation as 0 - x, the passes' lanes interleaved | all six fail `test_simd` (a seventh was equivalent: `a + b + (c + d)` is the same tree) |

**A finding: the sign of an exactly zero increment depends on the build** (`artifacts/p5a/probes/`;
the verification's evidence in `artifacts/p5a/verify-r1/`). The scalar kernels write each free
increment as `-fmadd(c_q, q+h*v, δ*v)`. When the multiply-add's exact result is zero from terms of
opposite signs (a +0 product and a -0 addend, or an exact cancellation; decayed modes with
subnormal or signed-zero state), IEEE negation gives -0, while the negated multiply-add
`fmadd(-c_q, q+h*v, -δ*v)` (FNMADD) gives +0. Compilers compute the first as the second in scalar
code: clang at every optimization level (its instruction selection), GCC 16 from -O1
(`negfma_table.txt`). The kernels' vector loops keep the IEEE negation: in both trees' Release
`StringLayout<double>::apply_run<3>` the vector loops negate with `fneg.2d` after the `fmla` (a
probe with constant operands shows clang folding vector code too, so this is how these loops
compile, not a rule). So a build's zero signs follow which loops it vectorizes, at aa0e92b as now,
and the two trees agree exactly where they vectorize and fold alike:

| Build | aa0e92b against `m3/p5a` (a NaN as a NaN) |
| --- | --- |
| Apple clang 21 at -O2 and -O3 (RelWithDebInfo, Release: every shipped binary, pmcore) | identical (every digest above, and the verifications'): aa0e92b's loops were vectorized where the layer writes vectors, and the scalar tails fold in both |
| LLVM clang 23 at -O2 (the rtsan job) | identical (the second verification's digests); `test_simd`: every bit, no run differs in sign |
| GCC 16 at -O3 | identical (the verification's digests); `test_simd`: no run differs in sign |
| GCC 16 at -O0 | `test_simd`: no run differs in sign, double and float (GCC negates IEEE in scalar and vector code); no scene digests |
| x86-64 at the SSE2 floor (nothing fuses); the scalar backend against NEON | identical (the verification's digests) |
| arm64 GCC 16 at -O2 (the gcc job's RelWithDebInfo) and -O1 | exact zeros change sign, values identical (at -O2 in whole scenes, below; at -O1 in `test_simd`): aa0e92b's four-lane (three- and four-port) loops stayed scalar and folded (+0) where the layer's vectors negate (-0) |
| clang at -O0 (Apple clang 21 and LLVM 23; the asan job's Debug build) | the same: aa0e92b's scalar code folds, the layer's vectors do not |
| clang at -O1 and -Os (Apple clang 21; LLVM 23 at -O1; MinSizeRel is -Os; no preset or job builds them) | the same, values identical (the third verification): aa0e92b's scalar kernels are not vectorized where the layer's are. In whole scenes (Apple clang 21) 215 of 1 222 at -O1 and 152 at -Os, direct ModalBank passes, ordinary struck A6 StringKeys (note 105, K = 5, unison 3: 786 against 792 negative zeros) and StringLayout runs from zero states among them, where none of 9 304 differ at -O2 and -O3; `test_simd`'s sign-only runs of 18 924 (double and float with IEEE subnormals, then both under flush-to-zero): -O1 226, 226, 348 and 360 (LLVM 23 the same), -Os 216, 216, 360 and 384 |

In whole scenes (the verification's own harness against aa0e92b, GCC 16 at -O2: digests of every
mode's q and v, the port flows, the energies and the outputs after every step, signed zeros and NaN
payloads as raw bits): T4 with sub-stepped keys and natural dynamics, 1 of 100 scenes in double
(seed 0x5ac5e03e: 14 226 against 14 232 negative zeros hashed), 1 of 100 in float (0xf1bb5045) and 1
of 30 under flush-to-zero (0x5ad5e019); ModalBank's passes driven directly, 12 of 4 320 runs (11
three-port, 1 four-port). In every one the digest that hashes each zero as +0 is identical, and so
are T4's value summaries; reruns reproduce both trees' digests. The second verification's harness
(below; signed zeros as raw bits) found them far more often: at GCC 16 -O2 647 of 3 147 digests,
ordinary scenes among them (A6 StringKey runs with no injected state: 20-52 of 112 per group), at
clang -O0 446 of 3 052 (`verify-r2/digests/cmp-gcc2.txt`, `cmp-o0.txt`). At the kernel level
`test_simd` counts the same, on its special inputs: 216-396 of 18 924 runs at GCC 16 -O2, 226-360 at
-O1, 480 and 744 in double at LLVM 23 -O0 (the asan preset), 226-360 at clang -O1 and 216-384 at
clang -Os (the table), none at GCC 16 -O0 and -O3 (`verify-r1/test_simd-gcc/`). No source form
restores aa0e92b's GCC -O2 signs without changing GCC -O3's and clang's: they followed GCC's choice
of which loops to vectorize. ADR-0003 2.1 counts a -0 where today has +0 as a failure, and its 2.6
makes the compiler and the flags part of the platform, so merging P5a is a Level-1 change of signed
zeros on those builds, which you approved on 2026-12-12: question 2 (a). `test_simd` requires every bit where
nothing fuses (x86-64 without FMA) and where the build is one shown to vectorize and fold both
kernels alike: clang at -O2 and -O3 (Apple clang 21, LLVM clang 23) in Release and RelWithDebInfo.
No macro tells clang's -O1 from -O2, so `tests/cpp/CMakeLists.txt` defines `PM_TEST_EXACT_SIGNS` for
those configurations alone (the last -O option of their flags -O2 or -O3, AppleClang 21 or Clang 23
or later), and the test excludes -Os and -Oz itself. Elsewhere it requires every value, counting the
runs that differ only in such a sign and warning. For LLVM 23 the agreement is shown at the test's
and the engine's call sites, not in every caller (the third verification's standalone caller of both
kernel sets at -O2: 15 of 26 400 double runs differ in a zero's sign). The layout and per-bank
suites stay exact under GCC (test_string_layout 66 709 assertions).

**A second finding: a NaN's sign bit follows the code around it, in every optimized build** (the
second verification of 2026-12-12, `artifacts/p5a/verify-r2/`; reproduced by `scripts/level0`'s
raw sums, below). After a non-finite effort, the NaNs a scene holds (mode positions and
velocities, port flows, bank states) differ in their sign bit between aa0e92b and this branch: the
default NaN 0x7ff8000000000000 against 0xfff8000000000000, in both directions, on StringLayout's
run path and on the per-bank path, in double and in float, with IEEE subnormals and under
flush-to-zero. Every finite value and every zero's sign stays identical (the digests that hash a
NaN as one value are equal), and the verification's isolated kernel probes show no difference: no
source form decides it. LLVM's semantics leave the sign of an arithmetic NaN result unspecified,
and whether a negation is folded into the multiply-add (FNMADD, FMLS) or kept as an FNEG follows
the code around it (`simd.hpp`'s "Bits"). Scenes with one +inf string effort half-way whose NaN
bits differ, of those run (`verify-r2/digests/cmp-*.txt`; seed 0x6b2d4000, for one, with the
effort at step 1500, differs from step 1501: `dump2-base.txt`, `dump2-head.txt`):

| Build | NaN bits differ |
| --- | --- |
| Apple clang 21 at -O3 (Release; the double and the float configuration alike) and at -O2 | 524 of 640 |
| LLVM clang 23 at -O2 | 526 of 640 |
| GCC 16 at -O3; at -O2 | 519 of 640; 153 of 240 |
| x86-64 at the SSE2 floor (Rosetta) | 67 of 240 |
| clang at -O0 | none of 240 |

(The scalar backend against NEON, both this branch: none of 640.) `scripts/level0` saw none of
it: its hook hashed a NaN as one value. It now hashes every pass twice, a NaN as one value and
every bit (the raw sum), and `digests.py compare` lists the tests whose NaN bits alone differ apart
from every other difference (`--nan-bits` fails on them; `tests/python/test_level0.py`, whose four
cases failed against the comparison before). Run again against aa0e92b (Apple clang 21,
RelWithDebInfo; `artifacts/p5a/level0-nan/`), it finds the change in the suite too: of the 444
test digests, every one is identical with a NaN as one value, and one differs in its NaN bits, in
double and in float alike: `test_string_layout`'s non-finite case ("a non-finite effort leaves no
trace in a layout string's padding"), the only test whose kernel passes write a NaN other than
double's 0x7ff8000000000000 (its two sums differ in both trees; every other test's are equal). No
golden digest exists yet, so nothing breaks. But ADR-0003 2.1 says bit-identical and its hashes
compare bits, while no source form holds a NaN's sign bit, so a NaN can only be compared as a NaN,
as every Level 0 check here does (`test_string_layout`'s `same_bits_or_nan`, `test_simd`'s
`same`, `scripts/level0`): decided on 2026-12-12 as question 2 (c), now a note in ADR-0003 2.1.

**Benchmarks** (release preset; 7 interleaved rounds of four builds, aa0e92b and `m3/p5a`, each
in double and in the float configuration, the order rotating; 1-minute load 2.6-5.9, 26 of the 28
runs below 4.2; real time min / median, and the after/before ratio within each round, median
[range]; `artifacts/p5a/bench/`)

| Benchmark | Double before | Double after | Double after/before | Float after/before |
| --- | --- | --- | --- | --- |
| BM_DamperTypical/0, the typical scene (88 keys, 468 strings, 18 300 modes) | 45.40 / 45.62 µs | 33.77 / 33.92 µs | x0.744 [0.709-0.780] | x1.015 [0.959-1.042] |
| The same against float before (ADR-0003 6.2 expected about x1.69-1.70) | x2.09 [2.01-2.20] | x1.56 [1.49-1.63] | | |
| BM_DamperTypical/2, pedal down | 43.46 / 44.48 µs | 31.89 / 32.55 µs | x0.745 [0.714-0.770] | x1.002 [0.954-1.042] |
| BM_DamperStrings/0, /1, /2 | 26.44, 36.29, 38.88 µs (min) | 23.80, 26.36, 28.90 µs | x0.915, x0.746, x0.744 | x0.979, x1.033, x1.034 |
| BM_StringKey/1/0, /1/40, /3/0 (one 48-sample block) | 15.07, 14.22, 39.08 µs | 10.12, 9.85, 24.44 µs | x0.685, x0.691, x0.628 | x0.985, x0.938, x0.955 |
| BM_BridgeKey/0, /1 | 140.4, 128.1 µs | 128.7, 114.3 µs | x0.887, x0.895 | x0.966, x1.013 |
| BM_PianoScaleCluster/230/48, /230/96 | 26.17, 27.72 µs | 23.45, 24.85 µs | x0.899, x0.912 | x1.033, x1.002 |
| BM_PianoScaleTwoAxisWired/230/48/1 | 28.47 µs | 25.98 µs | x0.901 | x1.014 |
| BM_JunctionCluster/16/300/48 | 2.322 µs | 2.092 µs | x0.899 | x1.014 |
| BM_ModalBank/96/1, /96/2, /96/3, /96/4 | 0.068, 0.082, 0.210, 0.229 µs | 0.063, 0.076, 0.096, 0.112 µs | x0.925, x0.935, x0.454, x0.488 | x0.967, x0.962, x0.978, x0.975 |
| BM_ModalBank/16/2, /48/2, /1024/2, /4096/2, /300/16 (the last the generic path) | | | x0.800, x0.850, x0.987, x0.988, x1.011 | x0.878, x0.928, x1.020, x0.992, x0.995 |
| BM_DampedSubsteppedKey/60/2/2 (others x0.98-1.01) | 1210.8 µs | 997.0 µs | x0.829 | x0.972 |
| The board: BoardBank, BoardElements/0, /1, BoardRadiate/0, /1 (code unchanged) | | | x0.967, x0.993, x1.003, x1.034, x1.026 | x0.97-1.02 |
| The chords: TopChordFF n = 0-10 both cases; CaseChord (unchanged but their strings) | | | x0.966-1.014; x0.983 | x0.983-1.009; x0.986 |

- The whole suite against `bench/baseline.json` (`compare.py`, `--benchmark_repetitions=5`,
  `--benchmark_min_time=0.2s`, load 2.7-3.3): 210 compared, none above the 15% threshold, 47
  faster by more than 5% (BM_ModalBank/96/3 -53.9%, the damped sub-stepped keys' strike windows
  up to -42.6%, BM_StringKey/3/0 -36.9%, BM_DamperTypical/2 -27.4%), 162 within 5%, the largest
  increase +5.3% (BM_HostKernelRank1/16, code unchanged).
- The float configuration is level, and faster where its string kernels dominate: median ratios
  0.88-1.04, the lowest the small banks (ModalBank/16/2 x0.878, /48/2 x0.928) and the string keys
  (StringKey/1/40 x0.938, /3/0 x0.955). Seven ranges lie wholly below 1 (those four,
  StringKey/1/0, ModalBank/96/3, DampedSubsteppedKey/60/2/2), one above (BridgeKey/1, x1.013
  [1.005-1.035]), the rest span 1. A focused 10-round run of the typical scene gave x1.001
  [0.984-1.050]. The verification's runs (5 rounds, 3 repetitions, minimum times) gave
  StringKey/3/0 x0.938 [0.920-0.951] and ModalBank/96/4 x0.943 [0.925-0.947], everything else
  0.94-1.02, and reproduced the double figures within noise.
- The double typical scene now takes 33.8 µs of the 20.8 µs period on one core (162%), against
  45.4 µs (218%) before; ADR-0003's estimates scale from it (its section 3 gave the float times).

**Tests**

| Test | Result |
| --- | --- |
| `test_simd` (new, 4 cases) | the backend is the build's level (NEON: widths 2 and 4; the pass counts); every native operation against the reference on 20 000 argument sets per type and width, IEEE and flush-to-zero: 0 differences (load/store, broadcast, zero, add, sub, mul, neg, fmadd, bit_clear, abs, widen, the tree over 1, 2 and 4 vectors); fmadd fused exactly where `kFastFma` says (a probe whose two roundings differ), the fused and unfused forms each checked; the tree's order on 4, 8 and 16 lanes of each type that a sequential, a reversed and a strided sum add differently; the kernels: 18 924 runs per type and setting, 0 differ (every sign where `PM_TEST_EXACT_SIGNS` holds: the dev, float, rtsan and universal builds, 119 assertions in dev; elsewhere every value, the sign-only runs counted: at -O1 and -Os, 113 assertions and four warnings) |
| `test_simd_avx2` (x86-64) | the universal job's x86_64 slice under Rosetta: backend avx2 with FMA, the same checks, 18 924 kernel runs per type and setting, 0 differ in value or sign |
| `simd_guard` (new) | 76/76 kernels on NEON (Apple clang 21 at -O2; LLVM 23 under rtsan) and on x86-64 AVX2 (Rosetta); the universal job checks both slices, 152/152 (x86_64 at SSE2, arm64 NEON) |
| `simd_level_flags` (new, `cmake -P tests/cpp/check_simd_level.cmake`) | `pm_avx2_flags` on nine configurations: no x86-64 target (an arm64 Mac with no architectures set, its arm64 slice only, Linux aarch64, the Cortex-M7) gives no flags, so `PM_SIMD_LEVEL=avx2` stops at configure; x86-64 only (an Intel Mac, an arm64 Mac's x86_64 slice, Linux x86_64) the plain flags; a universal build option groups for its x86_64 slice. Against the old rule it failed three. Configured for real: avx2 on this Mac stops at configure (it compiled -mavx2 for arm64 before); avx2 with `CMAKE_OSX_ARCHITECTURES` x86_64 and with arm64;x86_64, and the native universal build's `test_simd_avx2`, get the flags they had |
| ctest (dev) | 452/452 (446 at aa0e92b, + `test_simd`'s 4 cases, `simd_guard` and `simd_level_flags`) |
| pytest | 548 passed, 2 skipped (543 at aa0e92b, + `test_level0.py`'s 5 cases) |
| `test_level0.py` (new) | `scripts/level0/digests.py compare`: a difference in the raw sum alone is listed as NaN bits only and passes, and fails with `--nan-bits`; a difference of a sum or an exit status fails; identical records pass every bit; a digest written without a raw sum compares its sum; a key in one file only fails, a key the second file adds passing only with `--allow-added` (run.sh's base against the working tree), both listed. The first four failed against the comparison before the second verification's fix, the fifth against f66f04e's |
| The whole suite at x86-64 AVX2 with FMA (Rosetta, `PM_SIMD_LEVEL=avx2`) | 442/449: the 7 failures (test_bridge 4, test_wire 2, test_high_band 1; 11 assertions: `invalid_board_field` reports `w_vertical`, `segment_of_note`, refused inits) are aa0e92b's too, built the same way, and the AVX2 and scalar backends' alike (question 3) |
| ASan + UBSan (LLVM 23, the asan preset) on test_simd, test_string_layout, test_dampers_layout, test_modal_bank, test_cluster, test_substep | pass, no sanitizer report (the verification round's sanitizer job) |

**Local CI** (`scripts/ci_local.sh asan rtsan float gcc lint universal`, at 12dee48 and again at
cabf52a, each job in its own build tree; `tsan` and `-j` are not at this base, question 6; logs in
`build/ci-*.log`)

| Job | Result |
| --- | --- |
| asan (Homebrew LLVM 23, ASan + UBSan, Debug; T4 at 300 scenes) | pass: ctest 448/448 in 937 s; test_simd value for value at -O0, its sign-only runs counted |
| asan again, with the verification fixes of 2026-12-12 | pass: ctest 449/449 in 895 s (448 and `simd_level_flags`), no sanitizer report |
| asan again, with the second verification's fixes (comments, `scripts/level0`, `test_level0.py`) | pass: ctest 449/449 in 977 s, no sanitizer report (`artifacts/p5a/level0-nan/ci-asan.log`) |
| rtsan (Homebrew LLVM 23, RealtimeSanitizer, -Werror with -Wfunction-effects) | pass: ctest 449/449; test_simd every bit at -O2 (LLVM 23 shown to vectorize and fold both kernels alike); simd_guard |
| float (the float preset, PM_FLOAT) | pass: ctest 449/449 |
| gcc (Homebrew GCC 16, -Werror) | pass: ctest 451/451; test_simd value for value |
| lint (clang-format, ruff, clang-tidy 23) | pass at 12dee48, 141d50b and 97b4be3 (97b4be3 removes the five notes clang-tidy 23 gave the new headers) |
| universal (arm64 + x86_64, Release, -Werror; every test binary again under Rosetta) | failed at 12dee48: CMake de-duplicated test_simd_avx2's repeated `-Xarch_x86_64` (fixed in 141d50b); pass at 141d50b: ctest 455/455 (arm64), all 35 test binaries under Rosetta (x86_64: test_simd at SSE2 without FMA, every bit; test_simd_avx2 at AVX2 with FMA, every bit), simd_guard 152/152 |
| all six again at cabf52a, with the third verification's fixes (0faa181's gate; 1ba08e8, after it, changes a comment only) | pass. asan: ctest 449/449 in 895 s, no sanitizer report; test_simd at -O0 counted, 480 and 744 sign-only runs in double. rtsan: 450/450; test_simd every sign (`PM_TEST_EXACT_SIGNS`: LLVM 23 at -O2); simd_guard. float: 450/450, test_simd every sign. gcc: 452/452; test_simd counted (216, 228, 360 and 396). lint: clang-format, ruff, clang-tidy 23 (no note on the P5a headers). universal: ctest 456/456 and all 35 test binaries under Rosetta (test_simd and test_simd_avx2 at -O3, every sign) |
| not run here | tsan (P1.1a's), apple (the dev preset's ctest ran before every commit: 449/449 at 4b1877f, then 451/451, 452/452 at cabf52a), python and python-float (pytest before every commit: 543 passed, 2 skipped, 548 at cabf52a; the renders' digests above), bench (the measurements above), embedded-m7 (no arm-none-eabi-gcc; the scalar backend compiles with GCC 16 and Apple clang), plugins, fuzz-full |

**Verification** (the policy of 2026-12-08: physics and numerics on used paths, adversarial
rounds, at most three, stopping at a round with no defect). Round 1 found: the scalar backend
did not compile (the native types' `fmadd` named a `detail::fused` that only the native backends
declared; the reference now has its own); the double kernels spilled in place in every
effort-carrying variant (the passes); a digest that depended on Catch2's shuffled test order (the
sum of per-pass hashes). Round 2 found the signed-zero dependence above (test_simd failed under
the asan preset and under GCC): the test now states it and counts it, the question goes to you.
Round 3 (the full local CI and a reading of the changes against it) found: the universal build
failing on CMake's de-duplication of `-Xarch_x86_64` (option groups in 141d50b); and test_simd
requiring exact signs from any optimizing clang, which CI's older AppleClang (macos-15) and
clang-18 were not shown to give (now only where nothing fuses and on Apple clang 21 and LLVM
clang 23; the rtsan job confirmed LLVM 23 at -O2). Both fixed and checked (universal and lint
again, ctest and pytest); the policy's three rounds end here, the last with defects found and
fixed rather than none.

**The verification of 2026-12-12** (its own whole-engine digests against aa0e92b, 3.36 M checks of
the layer per configuration, the hot kernels' assembly, five interleaved benchmark rounds;
`artifacts/p5a/verify-r1/`) confirmed Level 0 in Apple clang 21's builds, double and float, with
IEEE subnormals and under flush-to-zero (T4 on new seeds: 990 and 992 scenes, 100 each with
sub-stepped keys, 655 under flush-to-zero; 1 134 A6 StringKeys per configuration; 52 StringLayout
scenes; 4 320 direct ModalBank passes; 53 render digests each), on x86-64 at the SSE2 floor, at GCC
16 -O3 and for the scalar backend. It found: the signed zeros of GCC -O2 and clang -O0 in whole
scenes (the defect: this entry claimed agreement value for value at the kernel level only and
deferred question 2; now scoped above, and question 2 is a decision before the merge); the one
variant that still spills (question 8); the float benchmarks' sentence (corrected above); the
mechanism as this entry and the kernels' comments told it, clang folding vector code alike (it does
not in these loops; corrected here, in `mode_kernels.hpp` and in `test_simd.cpp`); and
`PM_SIMD_LEVEL=avx2` on an arm64 Mac without `CMAKE_OSX_ARCHITECTURES`, or on Linux aarch64, which
configured and then failed to compile on `-mavx2`. Fixed: `cmake/PmSimdLevel.cmake` finds the
build's x86-64 targets, an Apple build's `CMAKE_OSX_ARCHITECTURES` or else
`CMAKE_SYSTEM_PROCESSOR`, for the core's level and for `test_simd_avx2` alike, so the level stops
at configure there; the new ctest `simd_level_flags` (`cmake -P`) checks nine configurations, three
of which failed against the old rule.

**The second verification of 2026-12-12** (at f1d8d87; `artifacts/p5a/verify-r2/`: its own harness,
independent of `scripts/level0` and of the first, hashing every state after every step, signed zeros
as raw bits, 6 350 digests per Apple clang build: T4 on new seeds, with and without sub-stepped
keys; random StringLayout and per-bank scenes, some with injected signed-zero, subnormal and tiny
states, some with an infinite effort; 1 344 A6 StringKey runs; 96 damped StringLayout runs; each
with IEEE subnormals and under flush-to-zero; and 136 pmcore renders, 1 434 arrays) confirmed Level
0 for every finite value and every zero's sign in Apple clang 21's -O3 and -O2 builds, double and
float, and in every render; LLVM 23 at -O2 and GCC 16 at -O3 likewise; x86-64 at the SSE2 floor 2
985 of 3 052 digests identical, the rest NaN bits only; the scalar backend against NEON 6 350 of 6
350, NaN bits included. Its one defect: the NaN sign bits (the second finding above), which this
entry counted as Level 0 in the reference builds from digests that hashed a NaN as one value
(`scripts/level0`'s) or met no NaN (the first verification's). Fixed as documentation, since no
source form pins them: the finding and the scope above; `simd.hpp`'s "Bits", `mode_kernels.hpp` and
`test_simd.cpp`'s comparison now say a NaN's sign bit, not only its payload, is the compiler's
(comments only); `scripts/level0` counts them with its raw sums; question 2 asked you (decided:
(c)). It also
checked, finding nothing to change: the layer, 115.7 M checks per build against `pm::fmadd`, the
rule written out and its own pairwise tree, 0 failures (NEON with Apple clang 21 at -O0, -O2 and
-O3, GCC 16 and LLVM 23 at -O2; the scalar backend; x86-64 at SSE2 and at AVX2 with FMA, under
Rosetta); the hot loops' assembly (`apply_run<3>` all-vector in double and float; question 8's spill
confirmed); the benchmarks, five interleaved rounds within noise of the table above (DamperTypical/0
x0.745 [0.717-0.749]), where the float BridgeKey/1's range above 1 did not reproduce (x0.984
[0.965-0.993]); and f1d8d87's own claims (comment-only changes in `mode_kernels.hpp` and
`test_simd.cpp`; `PM_SIMD_LEVEL=avx2` stops at configure on this Mac and builds `pm_core` with
`-mavx2 -mfma` for x86_64).

**The third verification of 2026-12-12** (at f66f04e; `artifacts/p5a/verify-r3/` in its worktree
`chk_p5a_r3`: a third harness, independent of `scripts/level0` and of the first two, hashing the
whole state after every step as raw bits, with a NaN as one value, and as values only; 9 304 digests
per Apple clang build pair) confirmed Level 0, a NaN compared as a NaN, at Apple clang 21 -O2 and
-O3 and in the float configuration: T4 on new seeds with and without sub-stepped keys, with IEEE
subnormals and under flush-to-zero; 882 A6 StringKeys at K = 1-8 with the damper's lifts, ramps,
restrikes and half-pedal at 44.1, 48 and 96 kHz; 1 040 random StringLayout scenes, 380 from
signed-zero and subnormal states, and 450 more with runs of every port count; the typical scene with
pedal events; 6 720 direct ModalBank passes. All identical but 33 of the 50 scenes with an infinite
effort, in NaN bits only (the second finding). Also identical: LLVM 23 at -O2 (6 048 digests);
x86-64 under Rosetta, but for NaN bits (SSE2 2 097 and AVX2 with FMA 2 094 of 2 104); 64 pmcore
renders on variations the level-0 script did not use (44.1 and 96 kHz, the hq path, substeps 2, 3
and 6, unison 3 detuned, five new MIDI files, silence; double and float). Clang -O0, its positive
control, differed in zero signs only in 144 of 1 222. The layer probe (fmadd against `pm::fmadd`
where fused and unfused differ, the tree against a hand-written one) found nothing on any backend or
compiler; the assembly and the benchmarks matched this entry (DamperTypical/0 x0.730 [0.705-0.749];
question 8's spill). Its defect: clang at -O1 and -Os change exact zeros' signs (the table above),
which `test_simd` did not allow in any optimized Apple clang 21 or LLVM 23 build and which this
entry and question 2 left out (no preset, job or shipped binary is built so). Fixed in 0faa181, the
test's gate (`PM_TEST_EXACT_SIGNS`) and the comments ("clang at -O2 and -O3"); checked in the dev
preset (every sign) and in `test_simd` builds at -O1 (Apple clang 21 and LLVM 23) and at -Os, which
pass with their sign-only runs counted, and fail at -O1 as the review saw with the definition
forced. It noted that LLVM 23's agreement at -O2 belongs to the call sites (now said in the gate's
comment, and in `mode_kernels.hpp`'s in 1ba08e8). Its nit: `digests.py compare` passed when a test
was missing from one file; fixed in cabf52a (`test_level0.py`'s fifth case failed before).

**Open questions**

1. **x86-64's floor: SSE2 types.** ADR-0003 6.2 names the scalar, NEON and AVX2 backends. P5a
   also gives a baseline x86-64 build the 128-bit SSE2 types (the AVX2 build has them anyway,
   VEX-encoded, for its four-float chunks), so that the x86 kernels stay vector code, as the
   vectorizer's loops were, in CI's x86 jobs and in an x86 build of today's floor. The other
   reading of 6.2, the scalar backend at x86-64's floor, would leave that build to the compiler's
   vectorizer. Both are bit-identical. Proposed: keep SSE2.
2. **Two kinds of sign bit the source does not decide (decided 2026-12-12: (a) and (c)).** ADR-0003 2.1 needs your approval for each Level-1 change; its bit-identity names
   signed zeros and says nothing of NaN.
   - **The sign of an exactly zero increment** (the first finding above). Merging P5a changes
     the sign of exact zeros, values unchanged, on arm64 GCC builds at -O1 and -O2, clang builds
     at -O0, and clang at -O1 and -Os (Apple clang 21; LLVM 23 at -O1). In whole scenes: at GCC
     16 -O2 647 of the second verification's 3 147 digests, ordinary scenes among them; at clang
     -O0 446 of 3 052; at Apple clang 21 -O1 and -Os 215 and 152 of the third's 1 222, ordinary
     struck A6 StringKeys among them (`test_simd`'s sign-only runs of 18 924 at clang -O1: 226,
     226, 348 and 360, LLVM 23 the same; at -Os: 216, 216, 360 and 384). The gcc job builds GCC
     at -O2 and the asan job clang at -O0; no preset or job builds the others (GCC at -O1, clang
     at -O1 and -Os; MinSizeRel is -Os), and no shipped binary is one of them. The options:
     - (a) Approve P5a as a Level-1 change of signed zeros only, on those builds (GCC at -O1 and
       -O2; clang at -O0, -O1 and -Os). There are no golden digests to re-baseline, and the gate
       passes trivially (equal values). Each build's signs stay its own, as before P5a: the
       layer's vectors negate as IEEE does, and each compiler folds the scalar tails or not.
     - (b) Make the sign source-determined now: negate the operands instead of the result,
       `fmadd(-c_q, q + h v, -(δ v))`, in vectors and tails alike, so that no negated result is
       left for a compiler to fold: such a zero is +0 in every build, and `test_simd` could
       require every bit in every build (to be shown on each, as for this entry). It changes the
       reference build's signed zeros once, where its vector loops negate (values unchanged): a
       Level-1 change of signed zeros in every build, the shipped ones included, with digests
       and benchmarks before and after.

     ADR-0003 6.3's negated columns ($-d_k$, $-c_q$, P5b) compute (b)'s form, so against today's
     vector loops they are bit-identical only up to these zeros' signs (6.3 lists them as
     bit-identical): P5b meets the same question in the reference build. Proposed: (a) for this
     merge, and (b) with P5b's negated columns, as one Level-1 step of signed zeros with its
     digests before and after.
   - **A NaN's sign bit** (the second finding above). After a non-finite effort, most such
     scenes' NaNs change sign bit in every optimized build, the reference toolchain's included
     (524 of 640 scenes at Apple clang 21 -O3); nothing else changes, and no source form pins it,
     so no change of code near these kernels can promise it, P5b's and P3's included. The options:
     - (c) Approve "a NaN compared as a NaN" as part of 2.1's bit-identity: two NaNs are equal
       whatever their bits, and every other value is compared bit for bit, signed zeros included
       (a note in ADR-0003 2.1, for your approval). Every check here does so already:
       `test_string_layout`'s `same_bits_or_nan`, `test_simd`, and `scripts/level0`, which lists
       the tests whose NaN bits alone differ apart.
     - (d) Leave 2.1's text as it is and canonicalize NaN in the digest standard: the golden
       digests, when they come, hash every NaN as one value, as `scripts/level0`'s first sum does.

     The two compare alike; (c) states the rule where the standard is defined. Holding every
     NaN bit would leave P5a, and likely P5b and P3, failing Level 0 on non-finite scenes with
     nothing in the source to change. Proposed: (c).

   **Decided 2026-12-12.** Your words: "yes, i accept (a) and (c)". (a): P5a merges as a Level-1
   change of signed zeros only, on the builds above (arm64 GCC at -O1 and -O2; clang at -O0, -O1
   and -Os), every value identical; the reference toolchain's builds are Level 0. (c): a NaN is
   compared as a NaN, every other value bit for bit, signed zeros included; the note is in
   ADR-0003 2.1 ("NaN"). The proposal's second half, (b) with P5b's negated columns, was not in
   the question you answered: the negated columns change the reference build's zero signs too
   (values unchanged), so they come to you as their own Level-1 step of signed zeros, with
   digests before and after. You approved them on 2026-12-13, with plain four-slot padding (P5b's
   decision 1).
3. **The whole suite at x86-64 with FMA: 7 tests fail, the same at aa0e92b.** The synthetic
   board's and the stand-in's description checks under x86's fused rounding and libm (not the
   strings'). ADR-0003 Q9's step (x86-64-v3 as the shipped floor) will meet them. Proposed: look
   at them in that step, or before it as their own fix.
4. **CI at the AVX2 level.** CI checks the AVX2 backend against the scalar reference in every x86
   job (`test_simd_avx2`), which is 6.2's requirement; no job builds the whole suite at
   `PM_SIMD_LEVEL=avx2`, because with FMA it changes x86 results (Q9's Level-1 step) and fails
   item 3's tests. Locally the whole suite at that level gave the scalar backend's digests.
5. **The guard's tools.** The instruction-count guard runs objdump and nm through python3 under
   ctest; Debug builds and machines without them skip it with a configure message. A benchmark
   guard (per-kernel benchmarks under `compare.py`) is the alternative.
6. **Local CI's `tsan` job and `-j`** are P1.1a's (`m3/p1-1a`, not merged), so the run above has
   no `tsan` job. P5a adds no thread.
7. **`scripts/level0`** is kept for P5b and P3; its patch targets StringLayout's and ModalBank's
   call sites as they read now, so P5b, which changes them, updates the patch. Its comparison
   counts the tests whose NaN bits alone differ apart, and fails on them only with `--nan-bits`
   (question 2); it fails on a test or scene that one file lacks, but for the tests a working
   tree adds, which `run.sh` lists and allows (`--allow-added`).
8. **The one variant that still spills** (the verification's): inlined into
   `StringLayout<double>::apply_run<2>`, the two-port step with both effort kinds keeps three
   vectors on the stack, three accesses per four modes. It runs only for undamped strings during
   hammer contact, and costs time only. Proposed: leave it to P5b, which rewrites these kernels for
   the block layout (a pass of one vector for that variant is the likely fix, measured there),
   rather than another kernel change now.

Renders to listen to: none new (bit-identical).

### P1.1a: the per-sample region's checks per thread, the wake shim, ThreadSanitizer, the M7's FMA macros (ADR-0003 P1) — merged as 07938b4 (PR #3)

ADR-0003 9.1's P1 (the exactness and measurement harness) begins with its sub-step P1.1a, as the
P1 plan (`artifacts/m3/p1/P1-plan.md`, main checkout) words it, with 5.8's and 7.2's numbers.
`m3/p1-1a` is cut from `m3/substep` at 241b062 (A6 final, reviewed). Tests, build presets, CI,
scripts and one comment in fp.hpp: no audio-path code changes, so every build's output is
241b062's bit for bit (Level 0) and no benchmark applies. No protected contract changes; no
dependency (seccomp, task_info and getrusage are the operating systems'). Windows: nothing.
Commits: c045e19 (ci_local.sh's -j), d186519 (the probe and T5's hook), 922be83 (ThreadSanitizer),
fee0edc (the M7's macros and fp.hpp's comment); after the review (2026-12-11), its three findings
fixed in one batch: 0832823 (the lifetime rule), 24e19c9 (the embedded step's list) and the
plugin test's comment with this entry (below).

- **The region probe** (tests/cpp/rt_probe.hpp, rt_probe.cpp; a test-only object library).
  Per thread, nothing inside a per-sample region (`Probe::Region region(block)` on a participant
  that attached): no allocation or free, no system call, no page fault; per block id, at most one
  wake on the audio thread (participant 0) and one park on each worker, both outside the region.
  - Allocations and frees: T5's operator new hook, now one hook for every test binary that links
    the probe (all twenty replaceable forms), counting on the calling thread while it is inside a
    region. test_realtime.cpp, test_dampers_rt.cpp and test_host_updates_rt.cpp drop their three
    copies and keep their `g_watch`/`g_allocs` watch through it; the two smaller copies did not
    count over-aligned allocations, which it does (their tests still count 0). The plugin layer's
    T5 test (tests/plugin/test_plugin_realtime.cpp) keeps its own copy of the `g_watch` watch,
    counting on the watching thread only, without the probe's regions; its comment named
    test_realtime.cpp's hook, now gone, and says so since the review (P6 links the probe once the
    plugin has workers).
  - System calls: on Linux, `attach()` installs a seccomp filter on the thread that hands each of
    its system calls to a recording supervisor thread (`SECCOMP_RET_USER_NOTIF`, answered with
    `SECCOMP_USER_NOTIF_FLAG_CONTINUE`), which files it against the thread's region and block id:
    per thread. The supervisor makes only raw `syscall()`s and neither allocates nor locks while a
    filtered thread waits on it. On macOS, `task_events_info`'s `syscalls_unix` + `syscalls_mach`
    over windows in which no worker can park (`begin_window()`, `end_window(block)`), less the
    reads' own trap, calibrated at start: 1 mach call and 0 faults on each of 8 empty windows.
  - Page faults: `getrusage(RUSAGE_THREAD)` (minor + major) over each region on Linux, per
    thread; `task_events_info.faults` over the windows on macOS.
  - Wakes and parks: the shim `note_wake(block)` and `note_park(block)`, which the pools call from
    P3 (5.8's "test-only shim per block id"), per thread on every platform.
  - `attach()` touches 256 KB of the thread's stack (5.8: worker stacks are touched at
    `prepare()`) and creates RealtimeSanitizer's thread context before the first region (RTSan
    allocates it at a thread's first nonblocking call). Misuse is refused or counts nothing: an
    id out of range or taken, a region inside a region (part of the outer one), a region on a
    thread not attached.
  - **An attached thread exits before its probe ends**, on every platform (the review's first
    finding). Detaching is not enough: on Linux a thread keeps its filter until it exits, and
    once the probe has closed the listener every system call it makes fails with ENOSYS, exit
    included, so glibc's exit loop spins and the thread can never be joined. P3's
    `Pool pool(3); Probe probe;` would have hung Linux CI and passed on macOS. Now a thread-local
    guard that `attach()` sets marks the thread exited as it ends, and `~Probe` names each
    participant whose thread has not exited and aborts, so macOS fails where Linux would hang; on
    Linux a filter still in use 5 s after the supervisor stops (a thread a participant created
    inherits it) aborts too, where it was closed silently. The refusals Linux makes are made on
    every platform: `attach()` on the main thread (EPERM: it cannot exit before the probe ends)
    and a second `attach()` in a thread's life, detached or not (EBUSY: Linux refuses a second
    filter with a listener); `spawn()` from an attached thread is refused (its thread would
    inherit the filter). rt_probe.hpp states the rule: a pool whose workers attach is declared
    after its probe and joined before it ends.
  - Under ThreadSanitizer the supervisor is off (TSan's runtime takes locks around its own system
    calls, which the instrumented supervisor can need while a filtered thread holds them). ASan
    and TSan touch shadow memory for the first time inside regions, and TSan makes system calls
    of its own (macOS under TSan: 1-2 stray unix calls in some windows), so a count of 0 is judged
    only where the runtime adds none: `exact_syscalls()` (not TSan), `exact_faults()` (neither
    ASan nor TSan). The positive controls are judged in every build.

- **Positive controls** (tests/cpp/test_rt_probe.cpp, 9 test cases; numbers from the dev preset
  on macOS, the same under ASan and RTSan). Each check trips on the thread and block that did it:
  a `sched_yield` in block 5's region, 1 system call in block 5 (the `swtch_pri` mach trap; on
  Linux `SYS_sched_yield`, the first number recorded); a first-touch page in block 3's region, 1
  page fault in block 3; a worker's `operator new` and `delete` in its block 2 region, 1
  allocation and 1 free on participant 1 and 0 on the audio thread running beside it (on Linux
  the worker's `sched_yield` too: counted on the worker, 0 on the audio thread); the shim, the
  audio thread's second wake in block 2 and its wake inside block 3's region (7 wakes, 1 in a
  region, 2 over one per block) and its park (1, over: the audio thread never parks), a worker's
  park inside block 1's region and second park in block 4 (7 parks, 1 in a region, 1 over) and
  its wake (over). 64 empty regions with one wake each count nothing. A worker that attaches,
  runs a region, detaches and is still running when its probe ends (in a forked child, which
  turns SIGABRT into an exit status): `~Probe` names participant 1 ("detached") and aborts, in
  the dev, GCC 16 and TSan builds; with that abort removed (a scratch mutant) the child exits 0
  and the test fails.

- **Today's serial step from block one (question 6).** The ff chord on sub-stepped keys
  (BM_TopChordFF's five top keys at the selection table's K, struck at blocks 0 and 24, audited and
  plain blocks alternating, 48 blocks of 128) and the wired key (BridgeKey at MIDI 60 with its
  telemetry and FDN drive buffer, 40 blocks of 64), each built off the participant's thread as
  `prepare()` is, each block's work in a region: 0 allocations, 0 frees, 0 system calls and no wake
  or park from block one, in the first instance a process runs and in a fresh one after it. Page
  faults: a fresh instance takes 0 from block one in every build whose runtime adds none (dev,
  float, GCC 16, ASan, RTSan), so every buffer is touched before its first block (`Arena::alloc`
  value-initializes what it hands out; the assemblies are zero-initialized) and question 6's core
  edit is not needed. Under TSan its runtime's own appear (0 and 6 faults, 6 and 3 system calls in
  the fresh instances), not judged there. The first instance in a process takes faults from block 0
  on: 11 (chord) and 9 (wired key) in the dev build, 9 and 9 in float, 7 and 6 with GCC 16, 11 and
  11 under RTSan, 51 and 51 under Debug ASan: pages of the step's code and tables that the process
  runs for the first time, which a second instance does not take again. The count follows the
  binary's layout: with each scene alone in its process, the review read 11 and 12 on 1c268e2's dev
  build, and after the review's fixes 9 and 9 (3 runs each); a scene run after the other in one
  process takes 0. 5.8 touches buffers and stacks, not code (open question 1). Their cost is within
  the block's noise: block one of the ff chord took 2.15-2.40 ms in a process's first instance
  against 2.16-2.27 ms in a fresh one (3 runs of a variant without audited blocks, 7 faults).

- **ThreadSanitizer**: the `tsan` preset (`PM_SANITIZE=thread`, RelWithDebInfo, its test preset
  running only the `tsan` label), `scripts/ci_local.sh tsan` (Homebrew LLVM 23.1.7, -Werror; in
  the default list) and a CI job `tsan` (clang 18 on ubuntu-24.04, -Werror) that prints
  `vm.mmap_rnd_bits` and lowers it to 28 when higher, as TSan's shadow layout needs. The label:
  the probe's 9 test cases (threaded), the planted race (tests/cpp/tsan_planted_race.cpp: two
  threads write one int; ctest passes it only on TSan's "data race" report, with
  `abort_on_error=0` because macOS's sanitizers abort after a report, which ctest counts as a
  failure whatever was printed) and `T4_fuzz_tsan`, T4 with 300 scenes as under ASan (534 s here
  and 542 s in the final run, at load 3.6-8). P1.2 and P1.4 add T21-quick at up to 4
  participants.

- **The M7's fusing macros**: tests/embedded/firmware_smoke.cpp prints at compile time
  (`#pragma message`, a note in GCC) whether `<cmath>` defines `FP_FAST_FMA` and `FP_FAST_FMAF` and
  whether GCC predefines `__FP_FAST_FMA` and `__FP_FAST_FMAF`, and the embedded-m7 job lists the
  four lines from its build log, once each: GCC prints each message as a note and then echoes its
  source line, so the step matches only the notes (the review's second finding: 8 lines, 4 ending in
  `")`; with GCC 16's output the step now prints exactly 4, and it fails if the log has none).
  fp.hpp's comment no longer describes the single-precision fpv5-sp-d16 as the M7: the preset builds
  for fpv5-d16, a double-precision FPU whose fused multiply-add takes both precisions, and the
  macros in that log decide each precision. There is no arm-none-eabi-gcc here, so the values come
  from GitHub's first run (open question 2).

- **scripts/ci_local.sh**: the `tsan` job, and `-j N` (or `--jobs N`) for every build and ctest
  run (default 8, the presets'), so the suites run at -j 6 as the verification policy asks.

- **Linux**: the supervisor compiles only on Linux, and nothing here has its headers. It was
  checked against stub UAPI headers that mirror linux/seccomp.h and linux/filter.h (clang 23 and
  GCC 16, -O0 and -O2, the project's warnings: clean); GitHub's Linux jobs (linux-clang,
  linux-gcc, sanitizers, rtsan, float, tsan) are its first real build and run, as the plan says
  ("seccomp and the embedded log only on GitHub").

- **Tests** (Apple clang 21 unless named, macOS 27, M2 Pro): on each commit's tree
  `ctest --preset dev` 454/454 (446 before; + 8 probe test cases; 66-69 s) and `uv run pytest` 543
  passed and 2 skipped; while building, the affected tests (`P1.1a`, `T5`) under ASan 25/25 and
  RTSan 25/25 (Homebrew clang 23.1.7). Once, on the final tree (fee0edc's),
  `scripts/ci_local.sh -j 6 asan rtsan tsan float gcc lint`: all six PASS in 36 min at load 7-11
  with other workflows running: asan 452/452, rtsan 452/452 (-Werror), tsan 10/10 (556 s, 542 s of
  it T4_fuzz_tsan; the planted race flagged), float 452/452, gcc 454/454 (Homebrew GCC 16, -Werror),
  lint (clang-format, ruff, clang-tidy). Not run here: the Linux jobs and embedded-m7 (open
  questions 2 and 3). The review's fixes (2026-12-11), on their tree: `ctest --preset dev` 455/455
  (65 s) and `uv run pytest` 543 passed and 2 skipped; the affected tests in the dev build:
  test_rt_probe 9/9 (128 assertions), test_realtime 15/15 (373), test_dampers_rt 1/1 (51),
  test_host_updates_rt 1/1 (372); test_rt_probe 9/9 with GCC 16, also with macOS's `MallocScribble`
  (the exit guard reads no freed thread-local memory under GCC's emulated TLS); the `tsan` label
  without T4_fuzz_tsan, 10/10 (Homebrew clang 23.1.7); the Linux branches of rt_probe.cpp and
  test_rt_probe.cpp compile clean against the stub UAPI headers (clang 23 and GCC 16, -O0 and -O2,
  the project's warnings, -Werror); actionlint clean. The full suites were not rerun for this batch
  (the verification policy runs them once, before the merge).
- **Benchmarks**: none; no audio-path change (fp.hpp: a comment).
- **Open questions**:
  1. **Code pages in a process's first blocks.** A process's first instance of the step takes
     page faults on the step's code and tables (9-11 in the ff chord's block 0), on the audio
     thread, at the first note that runs each path; a fresh instance after it takes none. 5.8
     prescribes touching buffers and stacks at `prepare()`, not code. Recommended: P6's
     `prepare(…, Executor*)` (with the pools) reads one byte per page of the plugin's code and
     constant data, so no first-run fault lands in a block, and the test then counts from the
     first instance; alternative: accept them (once per process, cost within the block's noise)
     and keep counting from a fresh instance, as now.
  2. **The M7's macros**: read the four lines in the embedded-m7 job's log of the first push.
     If `FP_FAST_FMA` and `FP_FAST_FMAF` are both defined, fp.hpp's comment can say that both
     precisions fuse on the M7; if not, which does not (the M7 then runs fmadd unfused there).
  3. **Linux's first run**: the seccomp supervisor and the `tsan` job have not run yet (GitHub's
     Linux jobs, after a push); a failure there is the first evidence about them, the lifetime
     rule's Linux side included (a filter still in use after the probe stops).
  4. **macOS counts system calls and faults task-wide**: P3 must open its windows where no
     worker can park (5.8), as the serial step's regions are now; per thread they are counted
     only on Linux.
- **Renders**: none (no audio change).
- **Next**: your order of 2026-12-11, the engine first: P5 (the SIMD layer, the kernels written
  for double), then P3 with its own serial-against-parallel bit-identity checks; P1.1b (the dd
  type) is parked until the accuracy gate's work, and P1.2-P1.4 come between engine steps, all
  before A5 runs on the parallel engine.

### A6 review (2026-12-08): your twelve answers, the approved texts and the four checks before the merge — merged as 5e552aa

You reviewed A6 through the brief `artifacts/m3/a6-review/A6-review.md` (main checkout; its section 5
lists twelve decisions with recommendations) and answered on 2026-12-08: "install llvm again, all
twelve approved, continue". Every decision is approved as recommended:

| # | Decision | Your answer (as recommended) | Where |
| --- | --- | --- | --- |
| 1 | Merge A6 into `milestone/m3`? | After four checks that leave the model untouched: RealtimeSanitizer, 9.4's T4 fuzz with sub-stepped keys, the nine surviving early mutants killed or shown equivalent, a re-render in double; 9.4's other gaps accepted (sleep tests at A4, T19 dense at A8, the frozen-force rerun covered by the slow equation and the balance). Homebrew LLVM reinstalled here for rtsan | the checks below; the merge is next |
| 2 | ADR-0002 text for dampers on sub-stepped keys | Approved, its three departures included | ADR-0002 6.4, 6.6, 6.8 |
| 3 | The stricter contact acceptance in double | Kept: 1e-12 of each force while another run can follow, 5.4's 1e-9 on the last | ADR-0002 6.5 item 5; ADR-0001 section 1's note |
| 4 | 6.5's predictor for each sample's first run | Built later, as its own gated Level-1 step after P1 (the accuracy gate first); if it saves nothing, 6.5's text changes instead | later step |
| 5 | A fifth host solve in rare samples | Accepted: "P_max host solves (passes), plus at most one per sub-stepped key first found closable at the P_max-th solve or a later one"; such a sample is judged by 5.4's tolerance, not counted as a failure | ADR-0002 6.10; ADR-0001 section 1 (in place, marked by its note) |
| 6 | e_tol | 1 dB stays; the final tolerance is chosen at A5 on the full board's table | A5 |
| 7 | The fused pass for lifted and undamped sub-stepped strings | Moved later: one gated Level-1 change after P1 (one re-baseline of the digests, benchmarks before and after) | later step |
| 8 | The frame of a state set directly on a sub-stepped string | Kept as documented now, decided at A4 with the sleep tests' numbers | A4 |
| 9 | Sync rounding | Accepted (3.6e-14 of the peak, as a host-rate key's sync) | closed |
| 10 | Part sharing outside the groups | Left documented | closed |
| 11 | Round 8's four edge items | Accepted as documented limits; widen the fuzz's K = 1 tolerance (test only) if a long run trips it | closed |
| 12 | Two optional extras | Neither now; the group's damper tables into the key's memory looked at in A5 if memory shows up | closed (b: A5) |

This round changes texts, tests and docs only: no core file changes, so every build's output is
e2bf362's bit for bit (Level 0). No protected contract changes; no dependency.

- **Texts** (decisions 2, 3 and 5; ADR-0002 marks its amendments in place, ADR-0001 by a note, as
  each did before; ADR-0001's one changed sentence is amended in place and marked by that note):
  - ADR-0002 status line: amended on 2026-12-08 by your A6 review, 6.4, 6.5, 6.6, 6.8 and 6.10.
  - ADR-0002 6.4: with an engaged dashpot, Gamma (x_r = -T Gamma) is the coupled K-step response to
    a unit change of vhat, the jump and the dashpot's K efforts: x_r = X' - T E',
    X' = sum_n m_n c_n (c_n + r_K,v,n), E' = psi_d <de_d/dvhat>; the per-mode formula is the case
    without a dashpot.
  - ADR-0002 6.5 item 5: in double a pass is accepted while another can follow only at 1e-12 of
    each force (plus the rounding term), the last by 5.4's 1e-9, with the numbers that chose it
    (K = 1 at 2.6e-10 and the balance at 1.9e-9 under the letter; 2e-13 and 6.3e-14 so built; about
    10% more passes on single keys, 22-36% in chords and clusters); float judges every pass by 5.4's.
  - ADR-0002 6.6: a new item, the engaged dashpot's idle path, the collapsed coupled map
    (x_K = A^K x + sum_j U_j e_j, e_j = -g (2 psi_d vhat + p_j + sum_{i<j} ell_(j-1-i) e_i), with
    a, beta, g, Phi_j, U_j and ell_m defined), its tables' costs (prepare; O(K^2) per change of c;
    O(N K) at the first run after it) and the predicate's term sum_t |coeff_t| W_t sqrt(T c / 2)
    |psi_d vhat|.
  - ADR-0002 6.8 (Dampers): 30 damped sub-stepped keys, G2 to F6, all at K = 2, in place of "A5,
    B5, C6, E6 and F6"; the collapsed coupled map of 6.6, the N x N map in factored form, in place
    of "an N x N macro map ... or explicit sub-steps"; runs step the dashpot in the fast cluster;
    commits through A2's host-update service; and the three departures (the value commit without
    the hook, no base copies of A6's tables, a port moved outside prepare() lifted until
    prepare()), the replaced words quoted in the amendment's note.
  - ADR-0002 6.10: the quoted text and the worst case read "P_max host solves (passes), plus at
    most one per sub-stepped key first found closable at the P_max-th solve or a later one"; the
    worst case counts 5.4's bound per host-rate contact once per host solve, in place of "P_max
    times" (open item 2 below); a note on how such a sample is judged and reported.
  - ADR-0001 status line and section 1: the sentence that bounds the passes amended in place
    (it read "up to P_max = 4 passes"), so ADR-0002 6.10 quotes section 1 word for word and line
    for line, as at e2bf362; a note after "Sub-stepped components" with decision 3's acceptance,
    marking that sentence.
  - The texts' check (2026-12-08, on d12344c: no physics defect) found three wording points,
    fixed here: ADR-0001 had kept the old sentence with a note to read it as the new one, so
    6.10's quote no longer matched it; 6.10's note said the host is solved once more "for every
    key so found", which reads as one solve per key (one extra solve serves all keys first found
    closable at a solve; a key first found closable at that extra solve adds one more,
    `substep_passes`); and the host-rate contacts' count (open item 2).
  - DESIGN.md states none of these points: its nearest line, L170's contact Newton (tolerance
    1e-9, a non-convergence counted), stays true (the last pass is judged by 1e-9, a miss still
    counts), so DESIGN.md is unchanged.
- **T4 with sub-stepped keys** (ADR-0002 9.4's missing T4 row; `test_fuzz.cpp`, two cases tagged
  `[fuzz][T4][substep]`). T4's random hosts, drawn exactly as T4's plain scenes (its two cases print
  the same statistics as before), each with one to three piano keys at K = 1-8 (notes C2-C8 from
  the table, unison 1-3, felt lambda 0.1-1 s/m, half of those up to F6 with the table's damper),
  each key on a physical bridge (mass 5 g-1 kg, 50-5000 kg/s, 1e4-1e7 N/m; shared by two keys at
  times) that up to two junctions join to T4's random banks (at most one of them rigid: it holds
  the bridge's mode, so it is never redundant); one to four throws per key at
  0.3-100 m/s with uneven unison onsets, a quarter of them followed by a restrike 1-150 samples
  later (often in contact); dampers lifted at a strike or resting, released by ramps, held at
  half-pedal values, lifted off the tick grid; known efforts on fast strings, hammers and the
  host's sub-stepped strings; half a second each at 44.1, 48 or 96 kHz. A strike's change of
  stored energy (states set directly) is input. Checks, double: T4's (no non-finite value, the
  energy bound, no negative dissipation, contact states), the per-step balance below 1e-9 on every
  step, every contact's passivity, no unconverged step, no Newton failure, at most P_max runs; and
  that the fuzz reached what it claims (five or more K, damped and undamped keys, engaged
  dashpots and commits, contacts closing or opening inside a host step, strikes in contact, known
  efforts). Float: the same but its failures reported (ADR-0002 6.5 in float). Counts: a tenth of
  T4's (100 double and 10 float by default, 1000 each in fuzz-full, 30 and 3 at the asan preset's
  300, 1 in T4_fuzz_quick). A topology prepare() refuses gives way to the next seed, so the count
  runs, with T4's allowance of refusals (a fifth; one in a short run): libc++ and libstdc++ draw
  different scenes from one seed (the standard distributions differ), and the first CI pass below
  found T4_fuzz_quick's single double scene refused under g++-16 (T4's own random rows pinned a
  port twice).
  - Default count (dev, 14 s): 100 scenes (1 refused topology given way), 192 keys (77 damped,
    every K from 1 to 8), 611 strikes (73 in contact), 775 known efforts, 5.59 million key-steps
    (69,507 with runs, 1959 with a contact closing or opening inside the step, 1.55 million with a
    dashpot engaged), 24,134 dashpot commits: balance at most 7.7e-14, least contact work -2.3e-16
    of the step's scale, no unconverged step, no Newton failure, at most 4 runs and 4 host solves.
    Float, 10 scenes: within the bound, 2 Newton failures (reported). The gcc build (g++-16,
    libstdc++'s scenes): 100 double scenes (3 refused given way), balance 7.3e-14, no failure.
  - 1000 scenes in double (dev, 142 s): 9 refused given way, balance at most 1.3e-12, least contact
    work -3.2e-16, no unconverged step, no Newton failure, at most 4 runs and 4 host solves over
    730,088 running key-steps; 1000 in float (132 s): the bound holds (worst 1.4e-5 of it), 262
    Newton failures in 694,905 running key-steps (reported).
  - Under ASan and UBSan (the asan preset's build, Homebrew clang 23.1.7, PM_FUZZ_SCENES=300): 30
    double scenes (balance 1.3e-14, no failure) and 3 float, every check passing, no sanitizer
    report (134 s).
  - Found on the way (a limit, not a defect; for you): the first version put the keys' strings
    straight on T4's random banks (modal masses down to 0.1 g, undamped): in 1000 double scenes 59
    of 714,897 running key-steps ended after P_max = 4 runs over 5.4's tolerance (1.03-15 times it
    in the traced ones, each with its held flow vhat converged to the printed digits but the bridge
    moving at 0.26 to 60 m/s; a piano's bridge moves at mm/s). They are the pass loop's slow
    convergence: a build with P_max = 8 (a probe) took at most 6 runs and 6 host solves on all of
    them, with no failure. On a bridge of 50 kg/s or more, joined to the same random banks, none in
    1000 scenes. The scenes kept the bridge; the limit is listed below. One host-rate random contact
    of those scenes, at a force of 5.8e-11 N, needed one Newton iteration more than its cap (T4's
    plain double case reports such steps); it did not recur with the bridges.
- **The nine early survivors** (A6's fix round 2, from its fourth verification), run against the
  full suite (440 ctest entries) in a scratch copy, one rebuild per mutant, and with a probe (C7,
  A7 and C8, K = 1, 2, 4, 8, unison 1 and 3, 48 and 96 kHz, strikes and a restrike in contact):

| Mutant | What it changes | Result |
| --- | --- | --- |
| S03: the can-close bound without its psi vhat term | the predicate | killed by the suite since the dampers' fixes (3 cases: the scenes on a free board moving toward a resting hammer, which need the term) |
| S16: a rerun's warm start ignored | 6.5 item 5's warm starts | killed by the new "a rerun starts its contact solves at the previous run's forces": the reruns' last sub-steps take 3.08 Newton iterations on average against 0.81 (bound 1.5); 54% more law evaluations |
| S19: the end-rate response R without psi | ContactState::rate after a run's commit | killed by the new "a contact's committed rate is the committed motion's": off by 4.3e-3 of its terms' scale against 7.7e-15 (bound 1e-12); the telemetry only, the output bit for bit |
| S34: the first run at the last step's flow | the first run's flow | killed by the new "a run that starts the step starts at the extrapolated flow": 38,400 of 38,400 first runs off it (known efforts make each step run once, so the first run is the committed one) |
| S43: the runs' gross work not booked | ClusterAudit::gross_work | killed by the new "the audit's gross work covers a running group's ports": the hammer's work reaches 6.0e9 times the gross work, against at most 0.998 (it can never exceed 1) |
| S01: the bound's 1e-6 margin dropped | the predicate | equivalent to rounding: the margin covers the bound's own rounding; where the two differ the bound already shows no closure, so the original runs the fast side with zero forces where the mutant takes the idle map, two exact computations of the same step. Probe: 48 of 16,204 runs fewer, the output bit for bit |
| S05: the live check without F_prev | the predicate | equivalent to rounding: a contact open at the step's start (d <= 0) is judged by the bound whatever its last force; where the bound shows no closure every sub-step's force is zero, so the run and the idle map compute the same step. Probe: 23 runs fewer, the output within 5.0e-14 of the peak |
| S40: a rerun's restore skips F_prev | a rerun's warm start | equivalent to the contact solve's tolerance: F_prev feeds only the extrapolated warm start of a rerun's first sub-step where the previous run had no force there (the override is used otherwise); the solve converges to the same root from either start. Probe: 0.2% more law evaluations, 2 runs more, the output within 8.0e-14 of the peak |
| S44: the fast banks' dissipation not booked | the audit | equivalent: prepare() takes only rigid bodies on the fast side (substep_check: no stiffness, no damping), whose dissipation sum is exactly 0, so the dropped term is +0.0 in every configuration prepare() accepts. Probe: everything bit for bit |

  So no early survivor is left unexplained: five killed, four equivalent with their reasons.
- **Renders** (decision 1's fourth check; the main checkout's `artifacts/m3/a6-final/`, its
  README lists every file): the brief's section 7 scenes from this head in double, the same scene
  definitions, spectrograms beside each WAV, band errors by tools/analysis (Welch bands
  250 Hz-16 kHz within 40 dB of the reference's loudest; the first 0.5 s, the table's measure, and
  the whole file):
  - The M3 key (BridgeKey, stand-in board, stereo, 2 s) ff against K = 16: C7 host 2.106 dB, K = 2
    0.574; A7 host 10.580, K = 4 0.795; C8 host 7.503, K = 4 0.658 (each the stored table's value
    to the third decimal; the whole files within 0.001 dB of these).
  - M2's C7 (one string, point hammer, 1 s) against its 192 kHz render: the host rate 9.933 dB,
    K = 2 2.309, K = 4 0.704 (the whole files 9.942, 2.315, 0.708).
  - The damped set (StringKey with the table's damper; lifted, ff, released at 0.6 s with a 54 ms
    ramp, struck at 80 with the damper resting; one gain for all): C4 at K = 2 against its explicit
    reference 3.0e-11 of the peak and 0.000 dB in every band (the float renders of 2026-12-07:
    1.6e-6); K = 2 against the host rate 0.16 dB (G2), 0.89 dB (C4), 1.00 dB (C6) in the worst band
    (the contact's resolution); the level 350 ms after the release starts against 20 ms after, host
    and K = 2: G2 -48.19 / -47.96 dB, C4 -18.83 / -18.65, C6 -32.47 / -31.83 (as the brief's). No
    Newton failure, balance at most 4.8e-15, the audited render equal to the plain one bit for bit.
- **RealtimeSanitizer** (decision 1's first check): the rtsan job with the reinstalled Homebrew
  LLVM (clang 23.1.7: `-fsanitize=realtime`, -Werror with `-Wfunction-effects`, every object built
  again with it), 444/444 in 175 s, no report: the first run since round 6, and the first on the
  double default (test_realtime's sub-stepped T5 cases in double included).
- **Tests** (Apple clang 21 unless named; `scripts/ci_local.sh`'s commands with -j 6, on the final
  tree): ctest dev (double) 446/446 in 65 s; the float preset 444/444; `UV_OFFLINE=1 uv run
  pytest -q` 543 passed and 2 skipped; lint PASS (the pinned clang-format clean over every tracked
  C++ file, ruff clean; clang-tidy 23.1.7 no error, and 228 warnings in core files this round does
  not touch, from checks new to that version: CI's clang-tidy 18 is the gate); gcc (g++-16,
  -Werror) 446/446; rtsan 444/444; asan (Homebrew clang 23.1.7, ASan and UBSan, Debug) 444/444
  in 1041 s (T4 at 300 scenes, with sub-stepped keys 30 and 3), no sanitizer report. No compiler
  warning in any build. The first pass of the same commands failed gcc's
  T4_fuzz_quick (its one keyed double scene refused under libstdc++, above); after the fix every
  job passed. New: the two T4 cases and the four [verify] cases (6 ctest entries).
- **Benchmarks:** none: no core or benchmark code changed (Level 0 above).
- **Later steps** (from the answers): after P1's accuracy gate, 6.5's predictor (decision 4) and
  the fused pass for lifted and undamped sub-stepped strings (decision 7), each its own gated
  Level-1 change with benchmarks before and after; at A4, the frame of a state set directly
  (decision 8); at A5, e_tol's final value on the full board's table (decision 6) and, if memory
  shows up, the group's damper tables in the key's memory (decision 12 b).
- **Closed by the answers:** the ADR-0002 text amendment and the dampers' three departures
  (decision 2), the stricter acceptance (3), the P_max + 1 solve and whether it counts as a
  failure (5), the selection's size (6), sync rounding (9), part sharing and a client's step() of
  a held fast cluster (10), round 8's edge items (11), a host destroyed without init() and the
  group's size (12); 9.4's T4 row is built and its other gaps accepted (1); the early survivors
  are closed (above). Each entry below marks the items it listed.
- **Open:**
  1. **The pass loop on hosts far more mobile than a bridge (for you).** Above: on random banks
     whose port moves at 0.26-60 m/s, P_max = 4 runs leave about one key-step in 12,000 over 5.4's
     tolerance (counted, passive); six runs would close them. No piano scene comes near (the
     bridge's 50 kg/s or more, the board's mm/s). Decision 4's predictor may shorten the loop;
     measure it on these scenes when it is built. Otherwise a documented limit of the design's
     P_max.
  2. (Closed by the texts' check above: 6.10 now reads "that bound per host-rate contact once per
     host solve" and "ADR-0001 §6 then repeats its step 3 per host solve"; these words follow
     from decision 5 rather than quote it, so say if you want others.) ADR-0002 6.10's worst
     case still counts the host-rate contacts' law evaluations as "P_max times that bound": with
     decision 5 they are solved once per host solve, so a sample with the extra solve takes one
     bound more per such solve. Left as written (the approved text changed the solves only); say
     if it should read "once per host solve".
  3. A backcheck's catch (StringKey sets the hammer at rest after the step) leaves that step's
     ContactState::rate as the step computed it, with the hammer's last velocity; the next step's
     is fresh. Host-rate keys alike, and nothing reads the rate: documented here, not changed.
  4. GitHub CI has not run on A6 (no remote branch holds it): the push of `milestone/m3` with the
     merge runs it first (its Linux clang-18 and g++-14 builds, clang-20 rtsan, clang-tidy 18).
  5. No double benchmark baseline yet (it waits for a quiet machine, before P1).
- **Listen:** `artifacts/m3/a6-final/` in the main checkout (README.md there): `substep/` with
  `c7_ff_bridge_48k_{host,k2,k16}`, `a7_ff_bridge_48k_{host,k4,k16}`,
  `c8_ff_bridge_48k_{host,k4,k16}`, `c7_ff_m2_48k_k{1,2,4}` and `c7_ff_m2_192k_reference`;
  `substep-dampers/` with `{g2,c4,c6}_{host,k2}` and `c4_k2_ref`. They replace the worktree's
  float renders of 2026-12-06 and 2026-12-07 for listening.

### A6 up to date with `milestone/m3` at 49fbec3: the double default — merged as 5e552aa

`m3/substep` at d4b90f2 took `milestone/m3` at 49fbec3 in this merge: the whole audio path in
double (open question 23; the switch 80610cb, with its test conversions 8bb3aa1 and benchmark
conversions d79230c), CI without Windows (05af404, ac776bb; open question 24), the outputs'
decision (open question 25), and ADR-0003, ADR-0004 and ADR-0005 accepted with DESIGN.md and
ADR-0001 to ADR-0004 amended. The merge brings no algorithm into the core: its core changes are
`config.hpp` (`sample_t` double unless `PM_FLOAT`), the `PM_FLOAT` define in core/CMakeLists.txt
and comments in engine.hpp and version.hpp, so each type's step is A6's as it was (Level 0 below),
and the default build now runs A6 in double. Then the switch's rules on
A6's own additions, as the switch's entry asked ("its float-hard-coded benchmarks move to
`pm::sample_t` and its tests run in double"). No protected contract changes: the port and junction
contract, the mode discretization, the contact laws and the plugin targets are untouched; no
dependency.

- **Conflicts**: PROGRESS.md alone. The status paragraph keeps `milestone/m3`'s text, its A6
  sentence carrying A6's state (through the eighth verification's fixes) and this merge; the
  entry lists kept both sides, A6's entries above the switch's. Merged without a conflict and
  checked by meaning: ci.yml and ci_local.sh (A6's fuzz-full line beside the renamed `float` and
  `python-float` jobs, no Windows job), tests/cpp/CMakeLists.txt (A6's five test executables and
  `substep_config_fuzz_full` after `T4_fuzz_quick`), core/CMakeLists.txt (A6's two table sources
  beside the `PM_FLOAT` define), pmcore.cpp (A6's spec fields and `substep_count` /
  `substep_error_db` beside the F and D classes), engine.py and both schema copies (`substeps`
  beside the precision default "double"), ADR-0001 (A6's section 1 paragraph beside ADR-0005's
  notes), test_realtime.cpp and test_string_key.cpp (A6's cases beside 8bb3aa1's conversions).
- **Benchmarks on `pm::sample_t`** (bench_substep.cpp): BM_SubsteppedKey, BM_TopChordFF and
  BM_DampedSubsteppedKey build `StringKey<pm::sample_t>` and `KeyChord<pm::sample_t>`; float stays
  in the keys' output buffers, the host's format, as d79230c left it. Their names never carried a
  type, so check_counters.py (which checks none of them) and compare.py need nothing; the comments
  drop `<float>`. bench_dampers' scene is d79230c's (`pm::sample_t`).
- **Tests that hard-coded float** (tests/cpp/test_substep.cpp; an audit of every float
  instantiation in A6's five test files): four ran the audio path in float only. Each runs double
  and float now, as 8bb3aa1 did: the idle path (no run while no contact can close, the counts
  unchanged after the hammer is caught); the block-size invariance (blocks of 1, 13, 64 and 512
  bit for bit, in each type); the collapsed map's T1 and T6 (renamed "... in double and float32":
  over 339 modes and 135 partials, double's decay rates within 6.6e-6 of the design's and the host
  rate's, its partials within 0.001 cent of the design and 1.2e-5 cent of the host-rate string;
  float's 4.4e-5, 0.001 and 8.4e-5, the gates unchanged); and the top-ten chord restruck while
  ringing (renamed from "a float chord ..."): in double no Newton failure (now required) and 3.28
  runs per contact step (bound 3.5), in float 1 failure in 8519 contact steps (at most one in 1000,
  as before) and 2.61 (bound 3, as before). Double takes more runs by design: before the last run
  it accepts only at 1e-12 relative, a rerun polishing the forces as 5.4's last Newton step does,
  while float judges every run by 5.4's 1e-9 (`substep_accepted`). Float-only on purpose, each
  beside a double twin: the float rounding checks (the collapsed map in float against explicit
  sub-steps, the one-source twins `twins<float>` and `twins_other_commit<float>`, 5.4's acceptance
  with its float cases, the solve cap in float, where the cap decides). Every other A6 test ran
  double already (explicitly) or `pm::sample_t` (T5's). test_realtime's law-evaluation bound now
  says what double does: its scenes reach the solve cap there too (4748 of 19,520 steps with P_max
  host solves, 9692 group steps with P_max runs; no Newton failure), and in float 3385 and 5436,
  with 383 Newton failures in the clusters.
- **The selection table in double**: it was measured with the float default.
  Re-measured whole in double (MIDI 21-108 at the four rates, K = 1-8, by the generator's own
  measurement; 116 s; `artifacts/m3/substep/merge-49fbec3/table_double.json`): every stored e(K)
  within 0.00053 dB (C8 at 44.1 kHz, e(1)), no row over the
  test's 0.01 dB, and the same K at every key and rate for e_tol 0.25, 0.5, 1 and 2 dB. So the
  table stays as it is. test_the_table_is_current now runs on the double pmcore (its docstring
  said "a pmcore built with PM_DOUBLE").
- **Float-tolerance options**: round 2's A, B and C (above) are moot in the default build (open
  question 23): in double the chords and clusters of the suite and of test_realtime meet 5.4's
  tolerance with no Newton failure (only the three tests that cap the inner solve on purpose, a
  testing aid, count them). The float configuration keeps B, as built.
- **Tests** (Apple clang 21 unless named; `scripts/ci_local.sh` with -j 6): ctest dev (double)
  440/440 in 61 s (440/440 on the merge before A6's conversions too); the float preset
  (`ci_local.sh float`) 438/438; `UV_OFFLINE=1 uv run pytest -q` 543 passed and 2 skipped, pmcore
  reporting double (A6's seven Python tests pass on it); `ci_local.sh` asan PASS (438/438 in
  912 s, T4 at 300 scenes; Apple clang 21 with ASan and UBSan, Debug, through
  `LLVM_PREFIX=/usr`: Homebrew's LLVM is no longer installed here, so the job's Homebrew clang was
  not available), float PASS, gcc PASS (g++-16, -Werror, 440/440). rtsan FAIL at configure: it
  needs Homebrew's clang, and Apple clang 21 has no `-fsanitize=realtime`; so RealtimeSanitizer
  did not run on this merge (open, below).
  `-Wfunction-effects` ran in every Apple clang build (an error in the tests). No warning in the
  dev, float, asan and gcc builds; the pinned clang-format (23.1.5) is clean over every tracked C++
  file, and ruff's check and format over tools, tests/python and bench.
- **Fuzz** (the configuration fuzz under ASan, the asan job's build, 4 processes): 40,000
  sequences (seeds 140,000,001-140,040,000) and 20,000 with the fast clusters numbered anew
  (150,000,001-150,020,000): 7.16 million calls accepted and 1.64 million refused, prepare()
  452,355 times taken and 317,829 refused (151,895 lists not the host's own), 1.09 million
  attaches checked (79,897 carrying a held state; 15,724 refused as the list held the string, 3,477
  for want of room; 607 held states forgotten for room), 192,344 twins over 5.59 million host
  steps, 157,630 host-rate keys (worst 1.0e-12), T3 at most 2.7e-13, no failure and no sanitizer
  report; the regression seeds pass (`artifacts/m3/substep/merge-49fbec3/fuzz/`). The fuzz
  instantiates double explicitly, so it runs the same code as before the merge.
- **Level 0**: probes built outside CMake (`-O2 -ffp-contract=off`, Apple clang 21) against d4b90f2
  and this merge print the same digests for 176 StringKey configurations (80 undamped: G2, C4, C6,
  C7 and C8; 96 with the table's dampers: G2, C4, C6 and F6; K = 0, 1, 2 and 4, unison 1 and 3,
  two or three scenes; each rendered in float and in double: outputs, energies, audits, balance,
  failures and states), 18 KeyChord configurations and the chord initialized again on its reset
  arena: bit for bit, and the same as 63c51c1's.
- **Listen**: no new renders. Each type renders bit for bit as before (Level 0); the default
  build's output is now double's, which open question 23's study measured against float.
- **Open**: (Closed by your A6 review, 2026-12-08: rtsan ran in its checks, and its decisions
  settled A6's open items; the entry above.) RealtimeSanitizer has not run on this merge (above):
  `scripts/ci_local.sh rtsan` needs Homebrew's LLVM back, or GitHub's rtsan job once the branch is
  pushed. A6's open items (round 8's and the ADR-0002 text amendment) stand. The worst block in
  double (below).

**Benchmarks: the pre-merge float default against this merge's double default** (release
preset, Apple clang 21, M2 Pro; d4b90f2's float build against this merge's, the same 92
benchmarks: A6's three families and the damper benchmarks; 6 interleaved rounds, alternating
which build runs first, 0.2 s per benchmark, at 1-minute load 2.5-7.7 with other workflows
running; real time min / median, and the double/float ratio within each round, median [range];
`artifacts/m3/substep/merge-49fbec3/bench/`). The algorithms are unchanged (Level 0): these are
the default type's cost.

| Benchmark | Float (d4b90f2) | Double (this merge) | Ratio |
| --- | --- | --- | --- |
| BM_SubsteppedKey/K/0, idle C7 (µs per 48 samples): the host rate | 16.1 / 16.2 | 16.3 / 16.4 | x1.02 [0.97-1.07] |
| ... K = 1, 2, 3, 4, 8 (the collapsed map) | 18.1-18.4 / 18.4-19.0 | 17.5-17.7 / 17.8-18.4 | x0.95-0.97 |
| BM_SubsteppedKey/K/1, the ff strike window (µs per 192 samples, min): the host rate, K = 1, 2, 3, 4, 8 | 110.4, 170.6, 237.0, 309.0, 363.6, 521.4 | 110.5, 169.7, 252.8, 335.0, 405.6, 603.4 | x1.01, 1.02, 1.06, 1.08, 1.10, 1.15 |
| BM_TopChordFF/n/1, the strike block at the selection's K (mean, µs, min): n = 0 (idle), 1, 2, 3, 5, 8, 10 | 205.0, 441.9, 791.0, 1131, 1774, 2729, 3458 | 237.9, 517.3, 904.1, 1284, 2134, 3155, 4045 | x1.17, 1.18, 1.16, 1.13, 1.21, 1.16, 1.17 |
| ... n = 10 (medians): block_share; the slowest block (wall); block_runs_max; failures per run | 1.31; 3895 µs; 753; 2 | 1.53; 4544 µs; 934; 0 | |
| BM_TopChordFF/n/0, every key at the host rate (µs, min): n = 1, 10 | 247.6, 1496 | 286.5, 1599 | x1.15, 1.08 |
| BM_DampedSubsteppedKey, idle (modes 0 and 1, dampers engaged and lifted), sub-stepped (K = 2, 4; G2, C4, C6, F6) | | | x0.91-1.08 |
| ... the same keys idle at the host rate (K = 0) | | | x1.16-2.20 (G2 the most) |
| ... the strike window with the dampers resting (mode 2): K = 0; K = 2, 4 | | | x1.11-1.66; x1.02-1.50 |
| ... a lift's and an engaged commit (modes 3, 4: 182-417 ns) | | | x0.99-1.03 |
| BM_DamperStrings/0, 1, 2 (µs per sample) | 15.5 / 15.7, 17.2 / 17.8, 19.6 / 20.5 | 26.5 / 27.3, 36.6 / 37.1, 39.0 / 39.3 | x1.71, 2.12, 1.94 |
| BM_DamperTypical/0, 2 (pedal up, down) | 21.4 / 22.5, 19.7 / 20.3 | 45.3 / 45.5, 43.2 / 44.4 | x2.04, 2.20 |
| BM_DamperRelease/0 (one pedal event) | 23.3 / 23.5 | 23.5 / 24.2 | x1.03 |

- A6's own maps cost what they did, since they already worked in double: the collapsed map
  (idle C7 x0.95-0.97), the damped sub-stepped keys idle (x0.91-1.08) and the commits
  (x0.99-1.03). What grows is the per-sample work on the strings, the contacts and the board:
  C7's strike window x1.02-1.15 (more with K), the damped strike windows x1.02-1.66, the idle
  chord on the stand-in x1.17, and the host-rate damped keys x1.16-2.20 with the damper
  benchmarks x1.7-2.2 (the switch measured x1.97-2.25 on these).
- The worst block (ten top keys struck ff together; 2.667 ms at 48 kHz): its mean goes from
  3.46 to 4.05 ms, 131% to 153% of a core, its slowest block from 3.9 to 4.5 ms. Double runs the
  fast sides 24% more in its busiest block (934 runs against 753), as the chord test counts
  (3.28 runs per contact step against 2.61), with no Newton failure (float: 2 per run at n = 2
  and 10, 3 at n = 3). ADR-0003's parallel step and double kernels decide this block's budget; a
  better first run (6.5 item 1's predictor, an earlier A6 item) would save runs, more in double.

### A6 and the dampers on sub-stepped keys, verification fixes, round 8: a list holds a string once, and no attach takes a held string's entry — merged as 5e552aa

The eighth verification, of b6956ca and 74ae2c4, confirmed two defects in add_substep_string's
choice of an entry. Each accepted an attach that no prepare() could take, and each left a stale or
lost held state that a later, valid list then stepped from: (E1) an attach of a string the list
already held under another fast index (a fast cluster holding the string twice, or numbered anew
by its init()) was accepted, and its fresh copy, left past the list's end beside the string's own
entry, could be taken by the string's next attach (probe h23: a host built again took a valid list
and its board departed from a twin's by 9.7e-7 to 7.6e-6 of its peak, the strings by 2.4e-6 to
5.9e-5; at K = 1 the identity with the host-rate key broke by 1.1e-6); (E2) an attach of a string
new to the group, when every entry past the list's end was a string's the fast cluster still held,
overwrote the end's entry and lost that string's held state for good (h24: 9.9e-7 to 3.9e-6 of
the board's peak, the strings 2.4e-6 to 4.6e-6). The fuzz's held-state model had skipped exactly
these two classes; without that exemption 1,575 of 1,000,000 sequences failed, every one of them
one of the two. This round fixes both as proposed and makes the fuzz check every sequence. No
protected contract changes: the port and junction contract, the mode discretization, the contact
laws and the plugin targets are untouched; no dependency. The step is untouched (configuration
code only), so in-contract output is bit for bit 74ae2c4's (Level 0 below): no new renders. The
work is e6a1d6b (the fixes, the tests, the fuzz, the documentation) and this entry.

- **E1: a list holds a string once** (add_substep_string, substep.hpp). An attach of a fast string
  the list holds already, under any index (SubstepString::key, the CBString), is refused (-1,
  changing nothing), as one of a fast index the list holds was before. A list holding a string twice
  was never prepared (substep_shared refuses a fast cluster that holds a string twice, substep_check
  a renumbered entry), so nothing valid is lost, and each string now has one entry: the lookup past
  the list's end is unambiguous. New test `an attach of a string the list holds under another index
  is refused` (h23; C6, unison 1, K = 1, 2 and 4, damped and not, the fast cluster holding v twice
  or numbered anew after the first attach, v and h attached again in either order: 24
  configurations): the attach is refused and changes no entry, prepare() refuses, and after the
  board's init() and a valid list each entry holds its own string's held state bit for bit; the
  board steps 2000 bit for bit as a twin's that made the same calls but that attach, and as an
  untouched twin's to 8.5e-16 of its peak (tested at 1e-14; undamped and at K = 1 bit for bit), the
  strings' modal velocities to 7.6e-14 (1e-12; damped at K = 4, the rounding of the prepare() that
  builds the fast side's tables again), T3 2.9e-16 at worst. Against 74ae2c4's core all 24 fail (96
  assertions): the attach returned 1, and with h attached first v took the copy and the board
  differed from the twin's at all 2000 steps. `prepare() refuses a fast part stepped twice`, case 0:
  the attach of the string's second index now expects -1 (its prepare() still refuses).
- **E2: no attach takes the entry of a string the fast cluster holds** (substep_entry, substep.hpp).
  A string new to the group takes an entry no string had, else one whose string the fast cluster no
  longer holds (that held state forgotten, as documented), else the attach is refused: the list
  would need those strings and the new one, more than kMaxStrings entries, so it can never be
  prepared. substep_entry returns nullptr there before it changes anything. New test `an attach that
  needs the entry of a string the fast cluster holds is refused` (h24; the fast cluster built again
  with v, h and five strings of no rig, W1 .. W4 attached, then W5: 12 configurations): W5's
  attach is refused, changing nothing, and the rest as in E1's test, with the same numbers. Against
  74ae2c4's core all 12 fail (60 assertions): W5's attach took v's entry, and v stepped from rest.
  The verification's probes h23 and h24, built against this tree, give X = Y bit for bit in all 144
  of their configurations (C4, C5, C6 and C7, K = 1, 2 and 4, damped and not, both orders, every
  route), Y within 3.8e-15 of Z.
- **The fuzz checks every sequence** (tests/cpp/test_substep_fuzz.cpp). The held-state model has no
  exemption now (it skipped a group once a list had held a string twice or the group had had more
  than kMaxStrings strings). A model of the strings each group keeps an entry for predicts both
  refusals and names the string whose held state an attach forgets; after every accepted attach the
  group's entries must be exactly those strings, each once. A host as a group's fast cluster is
  modelled too (its slots' strings; before, its attaches were not checked). New case `fast
  clusters numbered anew` (100 sequences per ctest): each fast cluster's strings are added in a
  random order at three of ten builds, which the verification added to its copy. The regression
  seeds gain the verification's sequences: 71271166 and 71064138 (E1, a fast cluster holding a
  string twice), 71000116, 71000119 and 71000634 (E2), and with fast clusters numbered anew 73054073
  and 73070571 (E1); on 74ae2c4's core each fails at its attach (calls 81, 77, 37, 66, 90, 79, 83).
- **Mutants** (each half of the fix undone alone, on an export of this tree; the two contract cases
  and the three fuzz cases): no key check (E1 back) fails the h23 case (96 assertions), 3 of its 4
  regression seeds, and 6 of the 150 stock and 6 of the 100 renumbered sequences; the end's entry
  taken again (E2 back) fails the h24 case (60), its 3 regression seeds, and 8 and 4 sequences.
- **Tests**: ctest dev 439/439 (436, the 2 contract cases and the renumbered fuzz case); the double
  preset 437/437; `UV_OFFLINE=1 uv run pytest -q` 542 passed, 2 skipped. test_substep_contract
  128,317 assertions in 34 cases; test_substep, test_substep_dampers and test_substep_review
  unchanged and passing. Level 0: the digests of 176 StringKey configurations (undamped and damped,
  K = 0, 1, 2, 4), 18 chord configurations and the chord initialized again are bit for bit
  74ae2c4's, and the verification's earlier probes h12, h13, h21, h22 and h25 (34 runs) print the
  same on 74ae2c4's core and this one. The pinned clang-format (23.1.5) is clean; the dev, double
  and asan builds have no warning, nor g++-16's with -Werror (the substep tests, which pass).
- **Fuzz**: dev, 2,000,000 sequences (seeds 100,000,001-102,000,000, 10 processes): 238.6 million
  configuration calls accepted and 54.6 million refused, prepare() 15.1 million times taken and 10.6
  million refused (5.09 million lists not the host's own, every one refused), 36.4 million attaches
  checked (2.72 million carrying a held state; 502,681 refused as the list held the string, 113,729
  for want of room; 20,184 held states forgotten for room, each one checked), 6.43 million twins
  (500,149 of lists attached again after steps) over 187 million host steps, 5.26 million host-rate
  keys over 148 million (worst 9.0e-12), T3 at most 3.1e-13, no failure.
  With the fast clusters numbered anew, 500,000 sequences (seeds 110,000,001-110,500,000): 59.8
  million calls accepted and 13.6 million refused, prepare() 3.73 million times taken and 2.69
  million refused (1.29 million not the host's own), 9.12 million attaches checked (643,500
  carrying; 129,302 and 28,654 refused; 4,971 forgotten), 1.59 million twins over 46.3 million host
  steps, 1.31 million host-rate keys (worst 2.6e-12), T3 at most 2.6e-13, no failure.
  Under asan (address and undefined; Apple clang 21, the preset's Debug build, as Homebrew's LLVM is
  not installed here), 200,000 sequences (seeds 120,000,001-120,200,000) and 100,000 with the fast
  clusters numbered anew (130,000,001-130,100,000), 10 processes: 35.8 million calls accepted and
  8.19 million refused, prepare() 2.26 million times taken and 1.60 million refused (767,426 not the
  host's own), 5.46 million attaches checked (403,120 carrying; 76,391 and 16,851 refused; 2,932
  forgotten), 962,199 twins over 27.9 million host steps, 788,438 host-rate keys (worst 3.4e-12), T3
  at most 1.9e-13, no failure and no sanitizer report; the five substep test binaries pass under it
  too. The fuzz-full test (20,000 sequences of each case, release) passes.
- **Benchmarks** (release, Apple clang 21, M2 Pro; 74ae2c4 -> this change, both built alike; 5
  interleaved rounds, 0.2 s per benchmark; min / median). The step's code is unchanged; only
  add_substep_string and substep_entry change. BM_SubsteppedKey idle, ns per 48 samples: host rate
  16144/16513 -> 16236/16673, K = 1 18306/18942 -> 18299/19071, K = 2 18272/18703 -> 18330/18487,
  K = 4 18378/18963 -> 18329/19021, K = 8 18317/19060 -> 18573/19046; its strike window (min): host
  rate 110203 -> 110153, K = 2 238551 -> 237191, K = 4 367680 -> 367784, K = 8 524773 -> 531797.
  BM_TopChordFF, 1, 3, 5, 10 keys (min, us per block): 248, 405, 615, 1486 -> 248, 405, 615, 1491.
  BM_DampedSubsteppedKey at K = 2, dampers down (G2, C4, C6, F6; min, ns): 89712, 49967, 26027,
  25264 -> 89917, 50511, 25989, 25332. Over the 46 benchmarks the minimums move -2.3% to +1.4%
  (geometric mean -0.15%).
- **Plausible items, not taken** (for your decision): (1) the fuzz's K = 1 check reached 8.79e-12 of
  its 10 um/s floor in the verification's 4 million sequences (9.0e-12 in this round's runs),
  against its 1e-11 tolerance, and the worst grows with the count; (2) another cluster may take a
  held group's fast string as a host-rate string (h26: both step it, T3 4.7e-6), the general
  part-sharing question left open since round 6; (3) the held state lives in the group, not the
  string: a ringing string moved to another group on its fast cluster, or attached after the group's
  init(), starts at rest relative to that group's held flow (h25); (4) the documented forgetting of
  a held state when a new string needs room while the fast cluster lacks the old one; (5) the keys
  are CBString addresses, which a string built at a destroyed one's address inherits. (Settled by
  your A6 review, 2026-12-08: (1), (3), (4) and (5) are documented limits, decision 11, (1)'s
  tolerance widened, test only, if a long run trips it; (2) stays documented, decision 10.)
- Your open decisions are unchanged: the Level 1 frame of a direct state change, and sync rounding;
  from round 6, a cluster taking one bank or string twice, and a client's step() of a held fast
  cluster. (Settled by your A6 review, 2026-12-08: the frame at A4, decision 8; sync rounding
  accepted, decision 9; the other two stay documented, decision 10.)

Commands: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`; the same with
the `double` preset; `uv run pytest`; `build/dev/tests/cpp/test_substep_contract "[list]"`;
`build/dev/tests/cpp/test_substep_fuzz "*regression seeds"`; `PM_SUBSTEP_FUZZ_SEQUENCES=20000
build/asan/tests/cpp/test_substep_fuzz` (a failure prints its seed; `PM_SUBSTEP_FUZZ_SEED=<seed>
PM_SUBSTEP_FUZZ_SEQUENCES=1 PM_SUBSTEP_FUZZ_TRACE=1` reruns it, in the case `*numbered anew` for a
renumbered sequence).

### A6 and the dampers on sub-stepped keys, verification fixes, round 7: an entry knows its cluster, a string keeps its held state — merged as 5e552aa

The seventh verification, of 5d99371 and da70bfd, confirmed two defects in the entries of a shared
group's string list: (D1) prepare() took a list another cluster had built with its own attaches
whenever that cluster's numbering matched (the same fast strings attached in the same order on a
board cluster laid out alike: its probe h13, modes 1, 2 and 4; the stock fuzz found 11 such sequences
in 1.32 million, through the stale carry's rounding); (D2) round 6's fresh-attach rule made a host
built again with nothing physical changed jump (its init(), the same parts attached again,
prepare(): h22, 1.07e-4 of the board's peak, the strings 3.1e-4), which broke the K = 1 identity with
the host-rate key, which stays continuous. It also listed the fuzz's own K = 1 check failing 4 of
1,000,000 sequences by 1.0e-11 to 3.8e-11, two surviving mutants of round 6's checks (N10, N13), a
fast string's own bank taken as a host bank (h14), and an inexact sentence about refusals. This
round fixes both defects as proposed, explains and settles the K = 1 item, closes the two test
gaps, refuses the string's bank, and fixes the sentence. No protected contract changes: the port
and junction contract, the mode discretization, the contact laws and the plugin targets are
untouched; no dependency. In-contract output is bit for bit da70bfd's (Level 0 below): no new
renders. The work is b6956ca (the fixes, the tests, the fuzz, the documentation) and this entry.

- **D1: an entry knows the cluster that made it** (SubstepString::by, set by add_substep_string).
  substep_check refuses a slot whose entry another cluster made, besides the host index, record and
  fast string it compared before, which another cluster's attaches reproduce. New test `prepare()
  refuses a list another cluster built in the same order` (h13 modes 1, 2 and 4; C6, unison 3,
  K = 2, damped and not): a's prepare() refuses, changing nothing; a's init() and its strings
  attached again, a renders bit for bit as a twin that went through the same calls without a's, with
  T3. Against da70bfd's core all six configurations fail (prepare() returned ok).
- **D2: a string's held state is the string's** (substep.hpp, add_substep_string): its held flow,
  the predictor's previous flow and its host-rate record (vhat, vhat_prev, vrun, the slow record's
  u_b and v_b) follow the fast string, not its place in the list. An emptied list leaves its entries
  past the list's end; an attach takes the entry the group had for that string (SubstepString::key,
  the CBString), moved whole to the list's end, in any order and whichever cluster attaches it;
  prepare() builds every other field again, as before. A string the group has not had since its
  init() starts at rest, in an entry no string had, else one whose string the fast cluster no longer
  holds; the group's init() forgets every held state. This replaces round 6's fresh rule; its cause
  (63c51c1 kept an entry's state by position, so a list attached in another order took another
  string's held flow) is gone either way. A string's own state changed meanwhile (set on its bank,
  or its init() again) is that state relative to its held flow, as one set while the group is held.
  New test `a host built again while its key rings steps on as before` (C6, unison 2, damped and not,
  K = 1, 2 and 4, struck at step 10, the host built again at step 300 with the strings in the same or
  the reverse order, against an untouched twin over 3000 steps): the board within 9.7e-16 of its
  peak (tested at 1e-14), the strings' modal velocities within 9.7e-15 (1e-13), T3 6.2e-16 at worst,
  as the host-rate key built again (4.3e-16 and 3.3e-15); the K = 1 key against the host-rate key,
  both built again, 8.2e-14 of the peak (1e-12). Against da70bfd's core: the board 1.2e-4 to 2.2e-4,
  the strings 3.2e-4 to 1.3e-3, the identity 1.2e-4 to 2.1e-4 (16 checks fail). New test `a string
  new to the group starts at rest in a released entry` (the fast cluster built again with a new
  string in place of one: the five others keep their held states bit for bit, the new one starts at
  rest in the entry the removed string left, T3 over 300 steps).
- **The fuzz checks both** (tests/cpp/test_substep_fuzz.cpp). A model of every list names, entry by
  entry, the host whose attach made it: prepare() of a list that is not exactly the host's own
  attaches must refuse (the verification's X1 model, made strict). A model of the held states,
  recorded when a list is emptied, checks every attach: the string's own held state, or rest for a
  string new to the group (while the group has had at most kMaxStrings strings and no list held one
  twice). Twins built fresh take the group's held states (pm::SubstepTestAccess, a friend the fuzz
  defines); the host-rate K = 1 twin is built only where every held flow is on its record (vhat =
  v_b, so that its strings at rest are the host-rate key's). New test case `the regression seeds`
  runs 15 sequences in every ctest: the 11 takeovers (2063329, 2210993, 2244995, 2371159, 2541753,
  2598785, 2751436, 2797815, 2815854, 2840932, 3118476), which fail on da70bfd's stock fuzz and core,
  and the 4 K = 1 sequences below.
- **The fuzz's K = 1 check** (plausible item 1): K = 1 renders ADR-0001's step to the contact solves'
  agreement, not to rounding (the solve's 1e-9 and the sub-step acceptance's 1e-12: kContactRelTol,
  kSubstepRelTol). The four sequences (2061582, 2703577, 2775910, 2947766) compare at a contact's
  onset, in windows of 10 to 19 steps, where the board has hardly moved (0.5 to 3.2 um/s): the
  contact forces (3 to 10 N) agree to 8.5e-14 to 6.7e-13 of their peaks and move the board by 1.7e-17
  to 3.8e-17 m/s, 1.0e-11 to 3.8e-11 of the 1 um/s floor. It is not input rounding: a one-ulp change
  of the hammer's speed moves the host-rate key's board by at most 1.2e-18 m/s there. The board's
  floor is 10 um/s now (the compressions' stays 1 um): over seeds 2,000,001-3,000,000 the worst is
  3.8e-12 of it (3.8e-11 with 1 um/s, 9.9e-13 with 100 um/s; the largest board departure in those
  sequences, 3.0e-14 m/s, is 7.6e-13 of its 4.0e-2 m/s peak).
- **Test gaps** (plausible item 2): new tests `prepare() refuses a group on a fast cluster another
  host holds` (h19; mutant N10 removed that refusal: a took b's fast cluster) and `prepare() refuses
  two groups that share a fast part` (h20: z's fast cluster built again on x's hammer or with x's
  string 0; N13 removed the loop over the other groups' parts, which fuzz-full missed too). Both pass
  on da70bfd's core and kill their mutants.
- **A string's bank is the string** (plausible item 3, h14 mode 1: a fast string's bank() added as a
  host bank was taken, and the board diverged to 8e15 of its peak, T3 0.72). substep_shared compares
  the modes each part steps: a fast string's bank against the host's banks and the other groups' fast
  banks, a fast rigid body against every string's bank (its fast cluster's, the host-rate strings',
  the other groups'). `prepare() refuses a fast part stepped twice` gains the case, which fails on
  da70bfd's core. On a plain host-rate cluster (a string's bank added beside the string) it is the old
  general duplicate, left for your decision with add_bank and add_string taking a part twice.
- **Refusals, worded exactly** (plausible item 4): substep_check's refusals leave every group and fast
  cluster as they were and the cluster unprepared, as every refused prepare(); past the checks, the
  fast cluster's own prepare() may still refuse (the group given back to the client, the fast cluster
  unprepared with its string runs off), or a Z^(K) not positive (unstable, the group held).
  add_substep_group, add_substep_string, prepare(), SubstepGroup::init() and substep.hpp say so.
- **Mutants** (each alone on a copy of the tree; the contract's `[list]` cases and the fuzz's ctest
  run): all 9 killed. This round's: no `by` check (killed by both), attaches always fresh (both), no
  move of the carried entry (both), a new string's entry taken from the list's end (the fuzz), a new
  string's entry not cleared (the released-entry test), the host's banks compared with the fast part
  and not its bank (the stepped-twice test); the verification's N1, N10 and N13 (the contract tests).
- **Tests**: ctest dev 436/436 (430, the 5 new contract cases and the regression seeds); the double
  preset 434/434; `UV_OFFLINE=1 uv run pytest -q` 542 passed, 2 skipped. test_substep_contract
  121,397 assertions in 32 cases (118,972 in 27 at da70bfd), test_substep_fuzz 2
  cases; test_substep, test_substep_dampers and test_substep_review unchanged and passing. Level 0:
  the digests of 176 StringKey configurations (undamped and damped, K = 0, 1, 2, 4), 18 chord
  configurations and the chord initialized again are bit for bit da70bfd's (and so 63c51c1's,
  137df91's and f300111's). The pinned clang-format (23.1.5) is clean; the dev, double and asan builds
  have no warning.
- **Fuzz**: dev, 1,000,000 sequences (seeds 3,000,001-4,000,000, 8 processes): 119.4 million
  configuration calls accepted and 27.3 million refused, prepare() 7.55 million times taken and 5.30
  million refused (2.55 million lists not the host's own, every one refused), 17.3 million attaches
  checked (1.35 million carrying a held state), 3.21 million twins (251,322 of lists attached again
  after steps) over 93.4 million host steps, 2.63 million host-rate keys over 73.8 million (worst
  3.4e-12), T3 at most 3.1e-13, no failure. Seeds 2,000,001-3,000,000 before the last two core edits:
  only the four K = 1 sequences failed, at the old floor. asan (address and undefined; Apple clang 21, the
  preset's Debug build, as Homebrew's LLVM is no longer installed here), 180,000 sequences (seeds
  4,000,001-4,180,000, 9 processes) and the regression seeds in each: 21.5 million calls accepted and
  4.9 million refused, prepare() 1.36 million times taken and 0.95 million refused (459,178 lists not
  the host's own), 3.11 million attaches checked (240,899 carrying), 578,282 twins (44,955 of lists
  attached again) over 16.9 million host steps, 472,714 host-rate keys (worst 3.3e-12), T3 at most
  1.8e-13, no failure and no sanitizer report; the contract's `[list]` cases under asan pass too.
- **Benchmarks** (release, Apple clang 21, M2 Pro; da70bfd -> this change, each built alike from an
  export; 5 interleaved rounds, 0.2 s per benchmark; min / median). SubstepString grows by two
  pointers after every field a step reads; the step's code is unchanged. BM_SubsteppedKey idle, ns
  per 48 samples: host rate 16154/16692 -> 16115/16616, K = 1 18339/18806 -> 18296/18475, K = 2
  18346/18495 -> 18591/18810, K = 4 18434/18916 -> 18168/18598, K = 8 18354/18414 -> 18333/18628; its
  strike window: host rate 110488 -> 110282, K = 2 239470 -> 236946, K = 4 368465 -> 368372, K = 8
  524492 -> 527344 (min). BM_TopChordFF, 1, 3, 5, 10 keys (min, ns per block): 248504, 406108,
  621243, 1493636 -> 249217, 405560, 617064, 1493643. BM_DampedSubsteppedKey at K = 2, a 48-sample block with
  the dampers down (G2, C4, C6, F6; min): 90337, 50101, 25876, 25240 -> 89744, 50188, 25985, 25447.
  Over the 86 benchmarks the minimums move -4.4% to +5.4% (geometric mean -0.01%): the sub-stepped
  steps -1.4% to +1.3%; the extremes are the 330 ns six-string commits (modes 3 and 4), whose rounds
  spread by 3% in both builds (load 2.6-4.2).
- Your open decisions are unchanged: the Level 1 frame of a direct state change, and sync rounding;
  from round 6, a cluster taking one bank or string twice, and a client's step() of a held fast
  cluster.

Commands: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`; the same with
the `double` preset; `uv run pytest`; `build/dev/tests/cpp/test_substep_contract "[list]"`;
`build/dev/tests/cpp/test_substep_fuzz "*regression seeds"`;
`PM_SUBSTEP_FUZZ_SEQUENCES=20000 build/asan/tests/cpp/test_substep_fuzz` (a failure prints its
seed; `PM_SUBSTEP_FUZZ_SEED=<seed> PM_SUBSTEP_FUZZ_SEQUENCES=1 PM_SUBSTEP_FUZZ_TRACE=1` reruns it).

### A6 and the dampers on sub-stepped keys, verification fixes, round 6: the string lists of shared groups, and a configuration fuzz — merged as 5e552aa

The sixth verification, of 3a6eceb and 63c51c1, confirmed the two defects round 5 had left open,
with public calls (its probe h12, modes 0-8): (H1) prepare() took string lists that were no longer
its cluster's, or held twice, and stepped wrong physics (modes 1, 4, 5, 6 and 7: 2988 or 2989 of
3000 board steps differed from a twin, by 2.1e-2 to 1.13 of the board's peak); (H2) a group whose
init() failed after a cluster added it crashed prepare() and add_substep_string (modes 2 and 3:
SEGV at the null fast cluster). Its mutants M7 (prepare()'s sync moved before the groups are taken)
and M8 (no sync in prepare()) survived every test. This round fixes both defects as the
verification proposed, pins the order, and closes the class with a fuzz of configuration
sequences, which found one more defect of it (a part stepped twice), fixed here too. No protected
contract changes: the port and junction contract, the mode discretization, the contact laws and
the plugin targets are untouched; no dependency. The step is untouched, so in-contract output is
bit for bit 63c51c1's (the Level 0 digests below): no new renders, no benchmarks. The work is
5d99371 (the fixes, the tests, the fuzz, the documentation) and this entry.

- **H1 and H2: prepare() checks every group before it changes anything** (Cluster::substep_check,
  at the start of prepare(), before the sleep locks, the components' prepare() and the groups'
  tables; only reads, so a refusal leaves every group, fast cluster and cluster as they were). For
  each group: initialized (H2); once in the cluster, on a fast cluster no other of its groups uses
  (mode 7); held by no other cluster and its fast cluster owned by no other host; the fast cluster
  as add_substep_group describes it (the checks substep_prepare made partway, after it had released
  the group and changed the fast cluster, moved up: rigid bodies, unattached strings, the contacts'
  string terms, the tables' room, every part initialized: not_ready otherwise); and the cluster's
  strings of the group exactly the group's list, one slot per group string, each slot the entry its
  add_substep_string made (the entry's host index, record and fast string the slot's). A list
  another cluster rebuilt while the group was free (modes 1 and 5), or one the group's init()
  emptied before the cluster attached its strings again (mode 4), fails it: invalid_argument.
  Before, a refused prepare() could also leave groups released or fast clusters changed (the fuzz
  below found 16 such calls against 63c51c1's code).
- **add_substep_group refuses a group already the cluster's** (-1, held or not: mode 6, where the
  holder's second add emptied the list of the group it was stepping, and mode 5, a second add by
  another cluster), **and add_substep_string a group that is not initialized** (-1: mode 3).
  energy() counts only the groups the cluster holds (all of them once it is prepared, so T3 is
  unchanged): it read a group whose init() had failed (the same null fast cluster) and counted a
  group another cluster holds. SubstepGroup::holder() reports the holding cluster.
- **A string list attached again starts afresh** (found while designing the fuzz; without the
  change the fuzz fails 411 of 3,000 sequences, the records and held flows of a list attached again
  not a fresh build's). add_substep_string kept the entry's held flow, predictor and host-rate record from the list
  before, whose string at that entry may be another: a group that stepped under one host, released
  by that host's init() and attached again by a host in another order, took each string's modes
  relative to another string's held flow. Each attach now starts its entry as a new group's (held
  flow and record at rest); the prepare() that takes the group puts the records on the host and
  carries the held flows with them. A holder's own prepare() again keeps them, as before.
- **A part stepped twice** (found by the fuzz: T3 2.9e-7 at seed 17086, a fast cluster holding one
  string twice). A cluster's add_string and add_bank take a part twice (tools D0 adds one bank
  32,767 times on purpose), and a host's own bank or string may be a fast part too; prepare() took
  them and the group stepped the part twice per step. substep_check refuses a fast bank or string
  that an earlier part of the same fast cluster, the host itself or another of its groups' fast
  clusters also holds (substep_shared). New test `prepare() refuses a fast part stepped twice`
  (C6, unison 2, K = 2, damped and not: the string twice in the fast cluster, a fast string that is
  also a host-rate string of the host, the hammer that is also a bank of the host; with each part
  once the host prepares). With the check removed it fails 24 assertions.
- **The order inside prepare()** (new test `prepare() puts the records of the groups it takes on
  the host`, h12 mode 8): a board cluster's bank moves (1e-6 m, 0.1 m/s) at its first prepare();
  right after it every group string's record is on the bank exactly (u_b = w u, v_b = w v) and its
  held flow is v_b, and a twin prepared at rest and then moved with sync_boundaries() is the same
  bit for bit and renders so, with T3. M7 and M8 each fail it (the records stay at rest).
- **One test per h12 mode** (test_substep_contract, `[list]`: C6, unison 3, K = 2, damped and not;
  a rig's host released its group with its init(), a board cluster attaches the fast strings 0-5
  with weights 1/(1+k)). Mode 1 `prepare() refuses a list another cluster rebuilt`: the refusal
  changes nothing, and the other cluster, whose list it is, prepares and renders as its own twin
  (1500 steps, struck, bit for bit, T3 < 1e-11); modes 2 and 3 `a group whose init() failed is
  refused, not dereferenced`: prepare() refuses, add_substep_string refuses, energy() and
  sync_boundaries() leave it alone; initialized again, the group is attached anew (after the
  cluster's init() where it had strings) and renders as the twin; mode 4 `prepare() refuses strings
  attached again after the group's init()`; mode 5 `a cluster adds a group once`; mode 6 `the
  holder's add_substep_group of its group refuses` (the holder stays prepared and renders as the
  twin); mode 7 `prepare() refuses two groups on one fast cluster`. Each refused configuration,
  fixed (the cluster's init() and its strings attached once, or the cluster whose list it is), renders
  bit for bit as a twin built fresh. Against 63c51c1's code the five refusal tests fail and the init()
  test crashes (SIGSEGV). `a held group refuses another cluster's calls` now ends with the holder's
  own add_substep_group refused (the group keeps its list, both keys render on bit for bit), where
  it had asserted the old behaviour.
- **The fuzz** (new tests/cpp/test_substep_fuzz.cpp; the discovered test runs 150 sequences,
  PM_SUBSTEP_FUZZ_SEQUENCES and PM_SUBSTEP_FUZZ_SEED set the count and first seed, and fuzz-full's
  `substep_config_fuzz_full` runs 20,000). Each sequence: two or three host clusters (two lumped
  boards, a host-rate string) and one to three sets (a StringKey fast side: rigid hammer, unison 1-3,
  felt contacts, C6 to E7, dampers or not, K = 1, 2 or 4) with their groups, then 90 random calls:
  cluster and group init() (failing ones too: a bad capacity, a null fast cluster, another set's
  fast cluster or a host as the fast cluster, another K, too few modes), add_substep_group,
  add_substep_string, the other add_ calls (a fast cluster's spare soft bank, a spare string twice
  or attached, a junction, a group of its own, a contact), set_string_runs, prepare(),
  sync_boundaries() of hosts and of fast clusters, stage_string_update and
  update_string_impedances (a hook that sets the string's damper), a fast cluster's own calls,
  states set directly on fast banks, boards and contacts, strikes, known efforts, energy(), and a
  group that stepped taken by a host initialized again; steps between. Invariants: no crash or
  sanitizer report; each call returns ok or a documented refusal, and the refusals the rules name;
  a refused call changes nothing (the configuration after it, and a mirror world given only the
  accepted calls, bit for bit after every call and step); a configuration built without
  interference prepares as a twin built fresh from it, and every configuration prepare() takes
  prepares fresh (the twin replays the host's, its groups' and its fast clusters' accepted calls on
  new objects); the host renders bit for bit as that twin whenever the twin can start from the same
  state (states copied; lists attached since their group last stepped or carried a held flow,
  contacts set since they last stepped, banks set, cleared or carved since they last stepped), at
  K = 1 with the fast strings at rest also as the host-rate key to 1e-11 of the boards' and the
  compressions' peaks (at least 1 um/s and 1 um), and T3 < 1e-11 at every step. Long runs: dev,
  30,000 sequences (seeds 1-30,000, 35 s): 2.7 million random calls (3.58 million configuration calls
  accepted and 0.82 million refused), prepare() 226,096 times taken and 158,541 refused, 96,305
  twins (7,555 of lists attached again after their groups stepped) over 2.80 million host steps,
  80,002 host-rate keys over 2.26 million (worst 4.1e-12), T3 at most 1.5e-13, no failure; asan
  (address and undefined), 30,000 sequences in three processes (seeds 100,001-118,000 on the tree
  before two cosmetic edits of the fuzz's own report, 8 min; seeds 200,001-212,000 on the final
  tree, 5 min): 95,867 twins (7,449 of lists attached again) over 2.79 million host steps, 79,489
  host-rate keys (worst 3.9e-12), T3 at most 1.1e-13, no failure and no sanitizer report. Against
  63c51c1's core (with only
  holder() added), of 200 single-sequence seeds 16 crash and 161 fail (prepare() taking lists a fresh
  build refuses, refused prepare() calls that changed holders, hosts departing from their twins, and
  the holder's second add the new rule refuses), 23 pass.
- **The sharing rules are kept, not tightened**: a free group may be added by several clusters, and
  the one whose list it is may prepare it; the checks run at configuration time only (prepare() and
  the add_ calls), and the fuzz found no route past them. Documented at add_substep_group, add_substep_string,
  prepare(), energy(), SubstepGroup::init() and in substep.hpp.
- **Tests**: ctest dev 430/430 (421, the 8 new contract cases and the fuzz's); the CI jobs
  (scripts/ci_local.sh, -j 6) lint, asan 428/428, rtsan 428/428, double 428/428 (the double
  preset's ctest) and gcc 430/430 pass, with no sanitizer report;
  `UV_OFFLINE=1 uv run pytest -q` 542 passed, 2 skipped. test_substep_contract 118,972 assertions in
  27 cases (116,703 in 19 before); test_substep_dampers 655,140, test_substep 9,212,
  test_substep_review 4,358 (unchanged). Level 0: the digests of 176 StringKey configurations
  (undamped and damped, K = 0, 1, 2, 4) and 18 chord configurations are bit for bit 63c51c1's and
  f300111's; h12 on the fixed tree: modes 1, 2, 4, 5 and 7 refused, mode 3's add_substep_string -1,
  modes 0, 6 and 8 render bit for bit as the twin. The pinned clang-format (23.1.5) is clean.
- **Benchmarks**: none run. The step path is unchanged: the checks run in prepare() and the add_
  calls; energy() (a query, which only the audited process calls) compares one pointer per group.
- **Not fixed, outside the sub-step groups (for your decision)**: a cluster takes one bank or string
  twice (add_bank, add_string; where the part is a sub-step group's, prepare() now refuses it), and
  nothing keeps one component out of two clusters; a client's step() of a held fast cluster steps it
  outside its host (a guard would touch the step path).
- Your open decisions are unchanged: the Level 1 frame of a direct state change, and sync rounding.

Commands: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`; the same with
the `double` preset; `uv run pytest`; `build/dev/tests/cpp/test_substep_contract "[list]"`;
`PM_SUBSTEP_FUZZ_SEQUENCES=20000 build/asan/tests/cpp/test_substep_fuzz` (a failure prints its
seed; `PM_SUBSTEP_FUZZ_SEED=<seed> PM_SUBSTEP_FUZZ_SEQUENCES=1 PM_SUBSTEP_FUZZ_TRACE=1` reruns it).

### A6 and the dampers on sub-stepped keys, verification fixes, round 5: sync_boundaries() on a group the cluster does not hold — merged as 5e552aa

The fifth verification, of bc1d4f0 and 137df91 (asan, rtsan, double and gcc passed; 15 mutants of
its own, 12 killed, 3 survived), confirmed one defect and found two test gaps (X3 and X5; the third
survivor, X10, is equivalent unless two groups share one fast cluster, which nothing supports). This
round fixes the defect, on one route more than the verification's, and closes both gaps. No protected contract
changes: the port and junction contract, the mode discretization and the contact laws are
untouched; no dependency. The step is untouched (the change is in sync_boundaries(), which
prepare() and clients call between steps), so in-contract output is bit for bit 137df91's: no new
renders, no benchmarks. The work is 3a6eceb (the fix, the tests, the documentation) and this entry.

- **Defect: another cluster's sync_boundaries() changed a held group** (round 4's fix covered only
  the add_ calls; the verification's probe gives the same output at 1fbc4fa). For each sub-stepped
  string, sync_boundaries() put the group's host-rate record of it (SubstepString::slow) on this
  cluster's host and moved the group's held flow by the record's change (substep_carry), without
  asking whether this cluster held the group. A cluster that added a group and attached a string
  while the group was free keeps that slot after another cluster takes the group and rebuilds its
  string list, and so does a host whose failed prepare() gave the group back; their sync put the
  holder's record on their own host and moved the holder's held flow. Measured before the fix with
  the extended test (`a held group refuses another cluster's calls`: the other cluster, on its own
  1-mode bank at rest, also attaches the fast cluster's string 0 while the group is free, and calls
  sync_boundaries() at step 93, in contact): 507 of 507 later steps differ from the twin in all four
  cases (G2 and F6, damped and not), while T3 stays at 1.5e-15 to 8.4e-13, so only the twin sees it.
- **A third route, found while fixing: a free group initialized again.** The group's init() clears
  its string list (each entry's fast string -1); the sync of a cluster that had attached a string
  before then moved the cleared first record and carried it through the fast cluster's strings at
  index -1: SIGSEGV in the dev build (new test `sync_boundaries() leaves alone a group this cluster
  does not hold`: the rig's host initialized again releases the group, another cluster on its own
  1-mode bank attaches string 0, the group is initialized again, the bank is set moving at 0.1 m/s,
  and the other cluster syncs). The verification's proposed guard (skip a group another cluster
  holds) leaves this route open: with it the new test crashes the same way.
- **The fix: only its holder moves a group's records.** sync_boundaries() skips a sub-stepped string
  whose group this cluster does not hold (SubstepGroup::holder_ != this): a group another cluster
  holds, or one no cluster holds, whose list another cluster or the group's init() may have rebuilt
  since this cluster attached its strings. Nothing is lost: a group's records matter only while a
  cluster steps it, and the prepare() that takes a group holds it before its own sync
  (substep_prepare, then sync_boundaries()). Every call site in the code and the tests syncs groups
  its cluster holds, so their results are bit for bit unchanged. Documented at sync_boundaries(),
  at add_substep_group's refusals and in substep.hpp. After the fix: 0 of 507 steps differ, T3
  unchanged; the group initialized again keeps the records its init() left, and the other
  cluster's prepare() refuses it (invalid_argument, as before).
- **Test gap X3 closed: the unlink of a held group with others behind it** (new test `a host's
  init() releases every group after failed prepare() calls`). One cluster holds three rigs' groups
  (C7, E7 and G#7 at K = 2, one unison string each; their hosts' init() released them, the strings
  on the first rig's board). The middle rig's fast string 0 made unstable (K_bb = -1) fails the
  cluster's prepare() twice; the second failure takes group 0 off the head of the held list with
  group 2 behind it. With the string restored, the cluster's init() releases all three, and another
  cluster takes them and steps them, struck, with T3 < 1e-11. The X3 mutant (the unlink truncates
  the list there) leaves group 2 held: the test fails.
- **Test gap X5 closed: the holder's own add_substep_string.** In `a held group refuses another
  cluster's calls`, after the holder's own add_substep_group empties the list, the holder's own
  add_substep_string attaches a string (a spare rig's host now has room for one more). The X5 mutant
  (refuse whenever the group is held) fails it.
- **The rig**: it adds its group to its host after the fast cluster's first two strings
  (Rig::add_group), so that a pre_host can attach one while the group is free (Shape::pre_string).
  Each cluster's own sequence of calls is unchanged, and so is every other test's result.
- **Mutants**, each alone on the fixed tree, test_substep_contract's `[owned]` cases rebuilt and
  run: no guard (the code before): the held-group test fails (507 steps differ in each of the 4
  cases, run alone) and the new sync test crashes; the verification's guard (holder_ != nullptr &&
  holder_ != this): the new sync test crashes; X3: the new release test fails (2 assertions); X5:
  the held-group test fails (8 assertions). 4 of 4 killed. (A crash ends a Catch2 run, so the
  no-guard case's held-group failure was taken from a run of that test alone.)
- **Tests**: ctest dev 421/421 (419 and the 2 new cases), ctest double 419/419 (417 and the 2 new),
  `uv run pytest` 542 passed, 2 skipped. The four sub-stepping binaries: test_substep_contract
  116,703 assertions in 19 cases (116,558 in 17 before: the 2 new cases' 45 and 88, and 12 more in
  the held-group test), test_substep_dampers 655,140, test_substep 9,212, test_substep_review 4,358
  (unchanged). In the asan preset (address and undefined) the `[owned]` cases pass with no report.
  The pinned clang-format (23.1.5) is clean on the three changed files.
- **Benchmarks**: none run. No step-path code changed: sync_boundaries() runs from prepare() and
  from a client between steps; the step, the commits and the update service are untouched.
- **Found while fixing, not fixed (each changes what a call accepts; for your decision)**, both
  shown with public calls on the fixed tree (a probe in the session's scratchpad, built with ASan
  and UBSan):
  1. prepare() takes a free group whose string list another cluster rebuilt. Cluster A attaches a
     free group's two strings (weights 1.0 and 0.5); cluster B adds the group and attaches them in
     the other order, unprepared. A's prepare() returns ok and holds the group with B's list (the
     group's string 0 is fast string 1, which A attached as its string 1), so A steps the strings
     under each other's weights; with B's string indices beyond A's own, A's step would read past
     its strings. A possible fix: substep_prepare checks that the list is this cluster's (each
     entry's outer string is this cluster's slot for that entry), invalid_argument otherwise.
  2. A group whose init() failed after a cluster added it (its fast cluster null): the cluster's
     prepare() and add_substep_string dereference the null fast cluster (SEGV at
     cluster_substep.hpp:218 and cluster.hpp:493). prepare() returns not_ready for a bank or string
     no longer initialized(); a group could take the same check, and add_substep_string return -1.
- Your open decisions are unchanged: the Level 1 frame of a direct state change, and sync rounding.

Commands: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`; the same with
the `double` preset; `uv run pytest`; `build/dev/tests/cpp/test_substep_contract "[owned]"` and
`build/asan/tests/cpp/test_substep_contract "[owned]"`.

### A6 and the dampers on sub-stepped keys, verification fixes, round 4: a key initialized again, another cluster's calls on a held group, two retune kinds — merged as 5e552aa

The fourth verification of the dampers on sub-stepped keys, of 6d1c01b and 1fbc4fa (asan, rtsan,
double and gcc passed; 47 mutants of its own, 36 killed, 8 equivalent, 3 test gaps), confirmed two
defects and one test gap. This round fixes both defects and closes the gap. No protected contract
changes: the port and junction contract, the mode discretization and the contact laws are
untouched; no dependency. In-contract output is bit for bit 1fbc4fa's (Level 0 below), so there are
no new renders. The work is bc1d4f0 (the fixes, the tests, the documentation) and this entry.

- **Defect 1: a key initialized again read its host's previous arena** (new in 6d1c01b). A host
  cluster's init() released the groups it held (release_groups) by walking groups_, a span carved
  from the arena of its previous init, and wrote through each pointer it found there. The
  assemblies carve their other parts before the host's init() (StringKey and BridgeKey the board,
  the hammer and the strings; KeyChord the board), so a key initialized again read freed or reused
  memory. Measured before the fix with the new test (`test_substep_contract`: StringKey C6 at
  unison 3, a chord of C8, G#7 and E7, and BridgeKey E7, all at K = 2; each initialized, struck and
  run 200 samples, then initialized again):
  - on a new arena after the first was freed: in the asan preset, heap-use-after-free at
    cluster.hpp:3526 (release_groups, from Cluster::init via StringKey::init, KeyChord::init and
    BridgeKey's build) for all three keys; the dev build happened to pass (the old list still in the
    freed memory);
  - on a new arena after the first was zeroed (any build): the stale group slot read as null, the
    group stayed held, so the fast cluster's init() refused and each key's init() returned
    invalid_argument;
  - on its arena after Arena::reset(), StringKey E7 at unison 1 then F#1 at unison 3 (the larger
    strings take the old host's memory): SIGSEGV in the dev build; in the asan preset UBSan's
    misaligned member access at cluster.hpp:3528 (a write through a garbage pointer).
- **The fix: the held groups are listed in their own memory.** SubstepGroup's held flag is now its
  holder (the Cluster that holds it) and a link, next_held_; a cluster keeps the head of the list of
  the groups it holds (held_groups_, in object memory). substep_prepare puts a group on the list
  when it takes the fast cluster (hold_group) and takes it off before the fast cluster's own
  prepare() (unhold_group: a failure leaves both to the client, as before); init() walks the list
  (release_groups) and reads nothing of its previous arena. The groups and fast clusters must still
  outlive the host's use of them (documented at add_substep_group, as before). After the fix every
  case above initializes and renders bit for bit as the same key initialized once on a fresh arena:
  T3 1.2e-15 (C6), 3.2e-15 (F#1 after E7 on the reset arena), 3.6e-15 (the chord), 1.3e-14
  (BridgeKey). The walk also cleared the held flag of every group in groups_, a group another
  cluster had taken since included: a group that a failed prepare() gave back (the fast cluster's
  own prepare() refused, unstable) and that another cluster then held became free again at the first
  host's init(), so its init() re-carved it under the cluster stepping it (the new test: 1fbc4fa's
  group took the init, and the other cluster stepped the emptied group). A host now releases only the
  groups on its list. The round 3 entry's "still rebuilds" is corrected there.
- **Defect 2: another cluster's add_ calls changed a held group** (gap c was incomplete).
  add_substep_group set a group's string count to 0 and add_substep_string rewrote its first string
  without looking at its holder; only that cluster's prepare() refused, after the damage. Measured
  before the fix with the new test (a second cluster added the group before the rig's host took it,
  then calls add_substep_group, add_substep_string and prepare() at step 93, in contact; G2 and F6,
  damped and not): add_substep_group returned 1 and add_substep_string 0 (the group then held 1 of
  its 6 strings), prepare() invalid_argument; 507 of 600 steps differed from a twin and T3 reached
  0.030 to 0.073. Now both calls refuse a group another cluster holds (-1, nothing changed) and
  prepare() still refuses it: 0 of 600 steps differ, T3 at most 2.2e-15. The holder's own
  add_substep_group of its group is its to make (it empties the group's string list and leaves the
  holder unprepared); another cluster's add_substep_string still refuses the group then (before: it
  wrote the first string).
- **Test gap: retunes of M_bb alone and of the last port's psi alone.** Both kinds are added to the
  tables test (bit for bit as prepare(), which now compares the slow record's M_bb too) and to the
  K = 1 test (the last port's psi with the dampers down, so that the felt's dashpot acts there):
  K = 1 against the host rate within 2.2e-13 of the board's peak for all three kinds, T3 below
  1e-11. Without the check of M_bb (the review's V21) the K = 1 key departs by up to 1.2e-3 of the
  peak (G2 at unison 3, retuned in contact) and the tables differ; without the last port's psi
  (V23), by up to 3.0e-3 (damped G2 at unison 3) and the tables differ, damped and undamped.
- **Tests** (`test_substep_contract`: 17 cases, 116,558 assertions; three cases new, two extended;
  "before" is 1fbc4fa with the new tests):

  | Test | Result |
  | --- | --- |
  | A key initialized again (StringKey C6 at unison 3, a chord of C8, G#7 and E7, BridgeKey E7; K = 2): on a new arena after the first was freed, or after it was zeroed; StringKey E7 at unison 1, then F#1 at unison 3 on its arena after Arena::reset() | init() ok; the render (struck at velocity 100, 2400 samples) bit for bit the key's initialized once on a fresh arena; T3 1.2e-15 to 1.3e-14 (before: freed, heap-use-after-free in the asan preset; zeroed, init() invalid_argument; reset, SIGSEGV) |
  | Another cluster's add_substep_group, add_substep_string and prepare() on a held group, at step 93 in contact (G2, F6; damped and not); then the holder's own add_substep_group, and the other's add_substep_string on the emptied group | -1, -1, invalid_argument; 0 of 600 steps differ from a twin, T3 at most 2.2e-15; the emptied group keeps no string (before: 1 and 0, the group left with 1 of its 6 strings, 507 steps differing, T3 0.030 to 0.073; the emptied group took the other cluster's string) |
  | A host's init() and a group it no longer holds: the rig's host fails its prepare() (a fast string's K_bb negative), another cluster on the rig's board takes the group and holds it, the rig's host is initialized again (C4, F6; K = 2; undamped) | the group stays the other cluster's: its init() refuses, nothing carved; the other cluster steps it on, struck, T3 9.0e-16 and 9.9e-16, the group active 101 and 48 steps (before: the group's init() re-carved it, and the other cluster's steps ran nothing) |
  | A retune of M_bb alone (1% more) and of the last port's psi alone, through the hook: the tables as prepare()'s (C4, K = 2, damped and not), and K = 1 against the host rate (G2, C4, F6; unison 1, 3; in contact and ringing; damped and not) | the tables bit for bit (M_bb now compared too); K = 1 within 2.2e-13 of the board's peak, T3 below 1e-11 (the review's V21 and V23: see the mutants) |
- **Mutants** (each alone on this tree, the four sub-stepping test binaries rebuilt and run): 14, of
  which 13 killed and 1 equivalent.
  - The review's survivors: V21 (M_bb not compared) by the K = 1 test (up to 1.2e-3 of the board's
    peak) and the tables test; V23 (the last port's psi not compared) by the tables test and, with
    the dampers down, the K = 1 test (up to 3.0e-3); V38 (another host's prepare() takes a held
    fast cluster) by the two-host test.
  - The new code: add_substep_group (W1) or add_substep_string (W2) taking another cluster's held
    group, by the two-host test; release_groups releasing nothing (W3), keeping the group held (W4)
    or the fast cluster (W5), or walking groups_ as before (W6: SIGSEGV in the re-init test);
    unhold_group not unlinking the group (W7) and prepare() not releasing it before the fast
    cluster's own prepare() (W8), by the test of a group the host no longer holds (both survived the
    other tests: W7's list keeps every held group reachable while each prepare() runs to its end);
    prepare() not holding the group (W9) and the group's init() taken while held (W10), by round 3's
    refusal tests. Equivalent: unhold_group without its holder check (W11): it runs only after
    prepare()'s check that the fast cluster is free or this cluster's, and a held group's holder is
    its fast cluster's owner.
- **Level 0** (1fbc4fa against this tree, built alike, compared byte for byte): the verification's
  176 StringKey digests (undamped and DamperDriver-driven damped keys at the host rate and K = 1, 2,
  4, float and double) and its KeyChord probe (9 undamped digests; its damped chords are refused by
  design): identical.
- **Benchmarks** (release, Apple clang 21, M2 Pro; 1fbc4fa against this tree, each built alike in
  its own tree; 5 interleaved rounds, the order alternating, 0.2 s per benchmark, the 1-minute load
  2.9-5.1 before every run; min / median of the rounds):

  | Benchmark | 1fbc4fa | This commit |
  | --- | --- | --- |
  | BM_SubsteppedKey idle (/K/0, µs per 48-sample block): host rate; K = 1, 2, 4, 8 | 16.13 / 16.83; 18.17 / 18.86, 18.34 / 18.43, 18.36 / 18.98, 18.31 / 18.64 | 16.11 / 16.15; 18.35 / 18.43, 18.53 / 19.08, 18.21 / 18.62, 18.32 / 18.52 |
  | ... its strike window (/K/1, µs per 192 samples): host rate; K = 2, 4, 8 | 110.6 / 111.3; 238.7 / 249.5, 367.2 / 380.1, 521.8 / 526.5 | 110.1 / 114.3; 238.9 / 239.6, 369.1 / 374.9, 525.0 / 544.2 |
  | A key's commit of its 6 strings at K = 2 (BM_DampedSubsteppedKey/note/2/3, a lift; /2/4, engaged; ns): G2, C4, C6, F6 | lift 325.6 / 340.9, 326.9 / 330.5, 328.3 / 333.7, 327.9 / 335.4; engaged 367.1 / 375.7, 368.7 / 374.1, 367.4 / 374.0, 368.9 / 378.9 | lift 324.7 / 333.4, 327.9 / 334.8, 328.3 / 341.3, 334.8 / 340.0; engaged 367.5 / 368.4, 379.7 / 385.5, 367.4 / 380.3, 372.6 / 377.3 |
  | ... at K = 4 (/4/3, /4/4) | lift 325.2 / 335.9, 326.4 / 340.6, 326.9 / 338.3, 327.4 / 337.7; engaged 402.5 / 419.8, 402.2 / 423.2, 402.1 / 407.3, 401.8 / 416.3 | lift 326.3 / 336.3, 326.5 / 340.8, 328.4 / 330.9, 326.5 / 339.3; engaged 400.1 / 402.6, 400.5 / 402.7, 399.9 / 403.5, 401.5 / 417.9 |
  | ... at the host rate (/0/3, /0/4) | lift 182.3 / 189.2, 183.0 / 186.8, 182.8 / 183.9, 182.9 / 188.7; engaged 221.1 / 222.2, 220.4 / 222.8, 221.9 / 227.1, 221.2 / 232.5 | lift 185.0 / 185.3, 184.4 / 189.4, 186.9 / 190.0, 183.1 / 185.8; engaged 224.1 / 234.8, 226.8 / 231.4, 225.3 / 227.5, 222.0 / 224.6 |
  | Damped key at K = 2, ns per key-step, idle down (/2/0), lifted (/2/1), strike window (/2/2): G2; C4 | 1861 / 1939, 3415 / 3463, 5072 / 5163; 1043 / 1048, 1813 / 1857, 4714 / 4719 | 1878 / 1914, 3393 / 3460, 5073 / 5260; 1052 / 1088, 1782 / 1803, 4719 / 4919 |
  | ... at K = 4 (/4/0, /4/1, /4/2) | 3000 / 3134, 3405 / 3443, 7942 / 8143; 1539 / 1605, 1793 / 1851, 7043 / 7126 | 2996 / 3043, 3397 / 3449, 7939 / 7997; 1538 / 1582, 1794 / 1810, 7040 / 7327 |
  | BM_TopChordFF at the selection's K (/n/1, µs per block): 1, 3, 5, 10 keys; 10 keys at the host rate (/10/0) | 445.4 / 448.5, 1121.0 / 1154.9, 1788.2 / 1799.0, 3481.9 / 3510.2; 1474.1 / 1503.2 | 446.5 / 452.6, 1121.4 / 1127.4, 1767.1 / 1784.2, 3467.1 / 3470.4; 1503.3 / 1506.0 |
  | BM_DamperStrings/0, /1, /2; BM_DamperTypical/0, /2; BM_DamperRelease/0 (µs) | 15.43 / 15.78, 17.45 / 17.61, 20.12 / 20.57; 21.62 / 22.07, 19.68 / 19.96; 23.34 / 23.36 | 15.93 / 16.19, 17.57 / 18.30, 20.02 / 20.39; 21.67 / 22.52, 19.76 / 20.53; 23.44 / 24.36 |

  This commit changes no step path (Level 0 above; SubstepGroup loses a bool and gains two pointers
  at its end). Over the 92 benchmarks of these families, the 40 sub-stepped steps (idle, lifted,
  strike windows, the chord) move by -1.7% to +2.7% in their minimums (geometric mean +0.2%) and
  -3.9% to +4.2% in their medians; the 16 sub-stepped commits by -0.6% to +3.0% (+0.3%) and -4.8%
  to +3.0%; the 30 host-rate benchmarks and the 6 damper benchmarks, whose code it leaves alone, by
  -0.5% to +3.3% and -4.0% to +5.6%: the noise of these rounds.
- **Commands** (on bc1d4f0): ctest 419/419 in the dev preset and 417/417 in the double preset
  (1fbc4fa's 416 and 414 and the three new cases); pytest 542 passed and 2 skipped (`UV_OFFLINE=1 uv
  run pytest -q`, the extension rebuilt from this tree); the four sub-stepping test binaries in the
  asan preset (address and undefined, Homebrew clang 23.1.6; no sanitizer report) and with GCC 16.2
  (`-DPM_WERROR=ON`, no warning), and test_substep_contract in the rtsan preset (`-DPM_WERROR=ON`,
  no warning); clang-format clean on the changed files, and clang-tidy on the headers' translation
  unit flags none of the changed lines. Not run: the full asan, rtsan and gcc suites, the apple,
  universal and python-double jobs, GitHub CI.
- **Open:**
  1. (Decided at A4 by your A6 review, 2026-12-08, decision 8.) The frame of a state set directly on
     a fast string (round 3's open item 2) stands: your Level 1 decision. The verification measured
     it again: after set_state the K = 1 key departs from the host-rate key by 3.4e-5, 6.5e-6 and
     8.2e-6 of the peak (G2, C4, C6), after clear() by 3.6e-4, 7.1e-5 and 1.4e-4; at K = 2 the
     default path matches the explicit reference to about 1e-14.
  2. (Accepted by your A6 review, 2026-12-08, decision 9.) Round 3's "sync_boundaries() with nothing
     changed changes nothing" holds for the group's held state (vhat, vhat_prev, e_rel, the cached
     sums), not for the output bit for bit: the sync puts u_b back on w x_h, which differs from the
     step's integrated u_b by rounding. The verification measured, with a sync before every step, at
     most 3.6e-14 of the peak in double and 5e-6 in float, as the host-rate key's own sync moves it
     (2.2e-14 and 4e-6).
  3. A host prepare() that fails after it has taken the fast cluster (its rigid-body, Schur or Z
     checks) leaves the fast cluster and the group held until the host's init(), as documented; one
     whose fast cluster's own prepare() fails gives both back (tested above).
  4. (Kept as documented by your A6 review, 2026-12-08, decision 12: no release call now.) Round 3's
     open item 4 stands: a host destroyed without an init() leaves its groups held; the list in the
     groups' memory changes nothing there.

### A6 and the dampers on sub-stepped keys, verification fixes, round 3: a state set directly, sync_boundaries(), known efforts, the held fast cluster, retunes at a commit — merged as 5e552aa

The third verification of the dampers on sub-stepped keys, of 3a28d3b and f300111 (all four CI
jobs passed), confirmed one defect and listed A6 gaps and test gaps. This round fixes the defect,
fixes the four A6 gaps exactly instead of documenting them, and closes the test gaps. No protected
contract changes: the port and junction contract, the mode discretization and the contact laws are
untouched; no dependency. In-contract output is bit for bit f300111's (Level 0 below), so there are
no new renders. The work is 6d1c01b (the fixes, `test_substep_contract`, the documentation) and this
entry.

- **The defect** (confirmed; reproduced by the new tests before the fix). The damped idle path caches
  the next step's sums (fa . v + fb . q and the projections p_j, formed by the fused pass), and the
  group refreshed them, and A6's predicate energy e_rel, only at its own commits and at
  sync_boundaries(). A state set directly on a fast string's bank between host steps
  (ModalBank::set_state, clear(), and so a future go_to_sleep()) left the next step on the sums of
  the state before the change. Measured before the fix (`test_substep_contract`, lockstep with the
  explicit fast-rate reference, the same change made to both at step 1200, dampers down, ringing):
  - set_state of one mode: the board 4.5e-3 (G2), 4.7e-3 (C4) and 6.1e-4 (F6) of its peak from the
    reference, the strings' states up to 2.4e-3, T3 up to 1.9e-6;
  - clear() of a string: the board 2.6e-2, 8.8e-2 and 0.20 of its peak, T3 up to 2.6e-5;
  - the stale e_rel (pre-existing in A6, damped or not): a hammer resting 1e-9 m below strings at
    rest, one mode given a velocity toward it: in every scene (C4, C7; damped and undamped) an idle
    step ended with the contact closed, the felt's potential stored with no work booked (T3 up to
    2.4e-8; the damped C7 key's board 6.2e-2 of its peak from the reference).
- **The fix: the bank counts its changes.** ModalBank keeps two counts that never reset: edits_,
  every change made through its setters (set_state, set_element_state, clear() and so
  go_to_sleep(), set_mode, set_weight, set_element, prepare(); an init counts as one), and coeffs_,
  every set_mode, set_weight and set_element (an init counts as one too). Its step functions
  (free_pass, apply), and so the group's runs and its in-place maps, change neither. Both sit in
  existing padding: sizeof(ModalBank) stays 1080 bytes and no member moves. The group records the
  bank's edit count at prepare() and at a retune's rebuild; at each step's start
  (Cluster::substep_look) a bank whose count moved gives e_rel from its state (energy()), the cached
  sums are dropped (the idle relation forms them from the state) and the count is recorded. The
  verifier's patch (a group's byte as the bank's Storage::fresh) works for an arena bank, but a
  StringLayout bank's fresh byte is the layout's (whether its precomputed free pass holds), which
  the idle commit would then set, and a group that goes before its bank would leave the bank
  writing through a dangling pointer at every touch(); a count needs no registration, and its
  second count serves the retune check below. Counting setter changes rather than every touch()
  (this round's first version) keeps the group's own steps from moving the count, so nothing has
  to be recorded after each run or commit. Cost: one increment per setter call and one compare per
  group string per step (benchmarks below).
- **What a direct change means on a sub-stepped string (documented: substep.hpp,
  Cluster::add_substep_string, sync_boundaries).** A fast string's modes are held relative to its
  held flow vhat, which is its own boundary record's v_b: v_n + c_n vhat is the modes' velocity
  (ADR-0002 6.2). set_state on its bank sets the state in that frame, and the next step takes it with
  no sync. A host-rate string's modes are relative to its boundary's v_b, which differs from vhat by
  half the last step's boundary change, so the same set_state on a K = 1 key and on the host-rate
  key is not the same physical state (the verifier's direct2 probe: the two keys then part by
  6.5e-6 to 3.4e-5 of the board's peak). Making it the same would mean storing the fast modes in the
  host-rate frame between steps, an extra jump of every mode per host step and a Level 1 change of
  the step: not made (open item 2).
- **Gap a: sync_boundaries() on a sub-stepped key.** It set the held flow vhat (and vhat_prev, vrun)
  to the boundary's end velocity v_b without moving the modes, a change of H_s no audit booked, and
  re-read e_rel and dropped the cached sums whether or not anything had changed. Now it puts each
  slow record on its host as for any string (v_b = w f_h, u_b = w x_h) and moves the held flows, and
  the fast string's own record, by the record's change of v_b (Cluster::substep_carry): the modes are
  carried with their boundary as a host-rate string's are (v_n + c_n vhat moves by c_n dv_b), and a
  sync with nothing changed changes nothing of the fast side (dv_b is 0 bit for bit: the step leaves
  v_b = w f_h, which the sync reads alike). Like every string's, u_b is re-derived from the host's
  displacement, a rounding-level move of the integrated u_b (2.2e-14 relative on a host-rate C4,
  4.9e-15 on its K = 2 key). prepare() keeps the held flows (its sync carries them) and puts each fast
  record at vhat; at a key's first prepare() the carry from rest gives vhat = v_b, as before. Measured
  before: a sync with nothing changed (in contact and ringing) moved the K = 1 key off the host-rate
  key by 5.4e-5 to 2.1e-4 of the board's peak (G2, C4, damped or not; C7 1.5e-4), and a sync after the
  board's state was set directly by 2.1e-4 (G2) and 9.2e-6 (C4).
- **Gap b: known efforts on a sub-stepped string.** external_string_effort through the host (its
  index of the string) was dropped (the group never read it), and on the fast cluster acted in the
  first sub-step of the next run, outside the slow equation and the audit. Now both act in every
  sub-step of the next host step, as on a host-rate string over its step (Cluster::substep_efforts):
  at the step's start the group takes the host's row of each of its strings plus the fast cluster's
  own row (consumed there), and the fast cluster's efforts on its rigid bodies (external_bank_effort
  on the hammer, which had the same fault); with any nonzero the group runs its fast side that step
  (the idle map takes no effort), each sub-step of each run reloads them, the slow equation's sum
  takes psi_i e_i of them, and the audit books their work, the runs' (the fast cluster's ext_work)
  plus the superposition's e dv Y_i(K). Measured before: the K = 1 key with the same efforts as the
  host-rate key 2.6e-3 to 9.0e-3 of the board's peak; at K = 2 and 4 no step ran for an effort, T3
  1.1e-3 (G2) and the reference 5.7e-4 of the board's peak.
- **Gap c: a configuration call on a held fast cluster.** Any add_ call, set_string_runs or init()
  on a group's fast cluster left it unprepared (or re-carved, for init()) while the host kept
  stepping the group: its runs did nothing while the idle map ran on, and after an init() the idle
  commit indexed contacts the new storage no longer held. Now, from the host's prepare() until the
  host's init(), the fast cluster and the group are the host's (Cluster::owner_, set with
  committed_dash_; SubstepGroup::held_): add_bank, add_string, bank_port, string_port, add_rigid,
  add_spring_damper, add_contact, add_substep_group and add_substep_string return -1,
  set_string_runs (it returns a Status now) and set_spring_damper invalid_argument, init()
  invalid_argument changing nothing, and so does the group's init(); prepare() and the update service
  refused already. The host's init() releases them (Cluster::release_groups), so a key's init(),
  which initializes its host before its fast cluster (StringKey, BridgeKey, KeyChord), still
  rebuilds (corrected in round 4 above: that release read the group list from the host's previous
  arena, which the key's parts, carved before the host, may have freed or reused; a key initialized
  again on a freed, zeroed or reset arena failed or read freed memory); a fast cluster whose own
  prepare() fails under the host's is released as well, and a host's prepare() refuses a fast
  cluster another host holds. The host's step checks nothing;
  Cluster::owned_by_host() reports the state. The host's init() reads its groups to release them, so
  they must outlive it, as they must outlive its steps (documented at add_substep_group). Measured
  before (the calls at step 93, in contact, on a fast cluster with room for each part): 507 of 600
  steps differed from a twin and T3 reached 9.6e-8 to 3.3e-5; the fast cluster's init() returned ok,
  re-carving it under the stepping host.
- **Gap d: a hook that changes more than c.** stage_string_update took a sub-stepped string with any
  hook, and a retune (the fast string's modes, weights, psi, M_bb or K_bb) committed the new Z^(K)
  from prepare()-time tables while the fast cluster ran the new modes. Now the commit compares the
  string's constants with those its tables were built from (the bank's coefficient count, psi of
  each interior port, the slow record's M_bb and K_bb; O(ports)) and on a difference **rebuilds**
  the string's tables exactly as prepare() builds them (Cluster::substep_retune: the same code,
  substep_tables, which prepare() now calls; the predicate's constants; e_rel at the new constants),
  before the commit takes the dashpot (x_r, Z^(K), the host row through A2's service, the fast
  contact matrices); a value commit (update_string_impedances) of a string retuned outside the hook
  does the same, and the commit's parametric work books the change of stored energy. ADR-0002 6.6
  asks for the tables at control rate on tension changes, so rebuilding is the design's choice; the
  update fails instead (unstable, the cluster unprepared until prepare(), as any failed update) for a
  string left unprepared by its hook, re-initialized (other mode or port counts than prepare()
  carved for) or whose new constants prepare() refuses. A dashpot port moved outside prepare() keeps
  its rule (lifted until prepare()). Documented at stage_string_update, add_substep_group and in
  substep.hpp. Measured before: a K = 1 key retuned by 1% of tension at a commit left the host-rate
  key retuned alike by 0.16 to 0.60 of the board's peak, and T3 reached 1.1e-9.
- **The decay test** (test_substep_dampers) set each unit state and reset the board, relying on the
  old sync's reset of the held flow; it now sets the states relative to the board at rest (v - c_n
  vhat, the frame above). Its numbers are unchanged: T60 and pitch to every printed digit, the poles
  against explicit sub-steps 7.36e-12 (7.36e-12 before).
- **Tests** (`test_substep_contract`, new: 14 cases, 76,744 assertions; "before" is f300111 with
  these tests, the new API calls (owned_by_host, set_string_runs' status) left out there):

| Test | Result |
| --- | --- |
| A fast bank's state set directly (lockstep with the explicit reference, the change at 1200 with the dampers down; G2, C4, F6; K = 2, 4; unison 3; set_state and clear(); damped and undamped: 24 configurations) | the board within 7.7e-13 of its peak, the states 8.0e-13, T3 2.5e-15 (before, damped: up to 0.20, 2.4e-3, 2.6e-5) |
| No closure missed after a direct change (a hammer 1e-9 m below strings at rest, a mode set toward it; C4, C7; damped and not) | no idle step closed in 8 scenes, the reference within 3.6e-15, T3 1.4e-15 (before: every scene one closed idle step, T3 up to 2.4e-8) |
| sync_boundaries() with nothing changed (K = 1 against the host rate, synced in contact and ringing; G2, C4, C7; unison 1, 3; damped and not) | within 2.2e-13 of the board's peak after the syncs (3.9e-13 before them); a K = 2 key's held flows, e_rel and cached sums unchanged, its fast records at vhat (before: 5.4e-5 to 2.1e-4) |
| sync_boundaries() after the board was moved directly (K = 1 against the host rate; T3 at K = 1, 2, 4, in contact and ringing) | 1.4e-13 (G2), 2.0e-14 (C4); T3 2.7e-15 (before: 2.1e-4, 9.2e-6) |
| Known efforts, K = 1 against the host rate (string efforts through the host and the fast cluster, on the hammer, pickup and felt ports, in contact and ringing, a push of the hammer; G2, C4, F6; unison 1, 3; damped and not) | within 2.2e-13 of the board's peak, the compressions 7.1e-15 (before: 2.6e-3 to 9.0e-3) |
| Known efforts at K = 2, 4 (T3, the explicit reference, the two entry points) | T3 2.5e-15 with the efforts' work booked; the reference 4.1e-13 (board), 1.5e-13 (states); all 100 effort steps ran; the host's and the fast cluster's entry points bit for bit (before: T3 1.1e-3, no effort step ran) |
| A held fast cluster's configuration calls (twins, the calls at 93 in contact, the fast cluster with room for each part; G2, C4; K = 2, 4) | each refused, the fast cluster still prepared, 0 of 600 steps differ, T3 1.4e-15 (before: 507 steps differed, T3 up to 3.3e-5) |
| init() of a held fast cluster and group; the host's init() releases them; the former fast cluster on its own (a damped host-rate key built on it and on a fresh Cluster, struck, a damper commit through its own update service) | both refused, nothing carved, the twin bit for bit; released; the former fast cluster bit for bit as the fresh one over 1500 audited steps, T3 8.4e-16 (before: its init() returned ok and 207 steps differed) |
| A retune at a commit, K = 1 against the host rate (1% tension at a tick, in contact and ringing; G2, C4, F6; unison 1, 3; damped and not) | within 2.2e-13 of the board's peak, T3 1.7e-14 with the parametric work (before: 0.16 to 0.60, T3 1.1e-9) |
| A retune's tables against prepare()'s (K = 2; the tension, the modes alone, K_bb alone, the hammer's port moved, psi alone, the hammer port's weights alone; damped and not) | every table, Z^(K), the predicate's constants and e_rel bit for bit; prepare() keeps the held flows; the value commit bit for bit as the hook's over 600 audited steps; the reference retuned alike at K = 2, 4: 7.0e-14 (board), 1.8e-13 (states) (before: every kind left the old tables; the reference 0.18 of the board's peak, T3 4.9e-10) |
| A hook that leaves the string unprepared | the update unstable, the cluster unprepared; prepare() recovers, T3 within 1e-11 after |
| The fused idle pass at P = 1, 2, 4 interior ports, the dashpot on each, the hammer on another or none (K = 2, 5; 46 shapes; lockstep with the reference) | within 4.0e-13; T3 2.3e-15; kills N16b and N16c |
| The predicate's dashpot term with the horizontal string lifted and committed last (the scene that needs the term; C4, C6; five felt positions) | in 8 scenes an idle step's change exceeds T times the bound without the term; the group runs, no idle step closes; kills N6 |
| StringKey::invalid_field's damper cases (felt position 0, 1, -0.1, NaN; width negative, inf, NaN; T60 0, -1, NaN, inf; the span over either end) and the assemblies without one | each "damper", required_bytes 0, init() invalid_argument with nothing carved; with has_damper false the fields are not read; KeyChord and BridgeKey: "damper" |

- **Mutants** (each alone on this commit's tree, the three test objects rebuilt; test_substep_contract,
  test_substep_dampers and test_substep run): 43, of which 38 killed and 5 equivalent.
  - The verification's survivors: N16b and N16c (the fused pass's P = 2 dispatched as P = 1, P = 4 as
    P = 3) by the ports test (the last port's displacement change dropped: the board 2.9e-7 and the
    states 7.4e-8 of their peaks from the reference); N6 (the engaged count from the last commit
    alone) by the mixed-engagement scene; N24 (init() keeps committed_dash_) is equivalent now (open
    item 3).
  - The direct change, on the edit count: the step's start keeping e_rel (D1) or the cached sums
    (D2), set_state (D3a), clear() (D3b) or edit() itself (D3d) not counting, prepare() leaving e_rel
    to the step's start (D4) or the fast record off vhat (D5): killed. Equivalent: prepare() not
    counting (D3c; ModalBank::prepare() changes no state and no coefficient, it forms Y0 and the
    port flows from them, so the group has nothing to re-read: its count is a conservative one), and
    set_element_state not counting (D6; a CBString's bank has no one-port elements, CBString::init
    gives it none, so the call never reaches a fast string); free_pass counting as an edit (P1, a
    run's step functions moving the count) is equivalent too: free_pass runs only inside a run, whose
    start drops the cached sums and whose commit sets e_rel to energy() of the state it leaves, so
    the extra look recomputes the same e_rel (the Level 0 digests below, damped keys included, are
    bit for bit with P1 applied), a cost of one energy() per string after a run.
  - The coefficient count: set_mode keeping it (C1) is killed; set_weight keeping it (C2) survived
    the first pass, every retune kind of the tables test that moved weights moving psi with them,
    which the check sees, and is killed by a sixth kind, the hammer port's weights alone. set_element
    keeping it (C3) is equivalent, as D6 (no elements on a string's bank).
  - The sync: the carry leaving vhat_prev (S1) or vhat (S2), the old reset of vhat to the boundary
    (S3).
  - The efforts: an effort that does not make the group run (E1), efforts in the first sub-step only
    (E2), the slow equation without them (E3), their work without the superposition's (E4) or the
    runs' (E5), an effort on the hammer not seen (E6).
  - The held fast cluster: each refusal removed alone (add_bank, add_string, the port calls, the
    junction calls, add_contact, add_substep_group, set_string_runs, init(), the group's init()), the
    host's init() releasing nothing, the release keeping the group held (11). The refusal test's fast
    cluster has room for one more of each part: without it (the first pass) add_bank's and
    add_contact's refusals were masked by a full table and survived. add_substep_string's and
    set_spring_damper's refusals cannot be reached (a held fast cluster has no group and no junction).
  - The retune: the check ignoring the modes (R1), K_bb (R2) or psi (R3), the rebuild without the
    predicate's constants (R4) or without e_rel (R5), a rebuild of an unprepared string (R6). The
    tables test retunes one constant at a time for these (a tension retune alone moves the modes and
    K_bb together, so R1 and R2 would each hide behind the other).
- **Level 0** (f300111 against this commit, built alike, compared byte for byte): the verification's
  176 StringKey digests (undamped G2, C4, C6, C7, C8 and DamperDriver-driven damped G2, C4, C6, F6;
  unison 1, 3; the host rate and K = 1, 2, 4; strikes, restrikes in contact and ringing, lifts on
  and off the tick grid, ramps, half pedal; audited and unaudited samples; float and double) and 9
  KeyChord digests (the top keys at the selection's K and at K = 2 and 4, 1, 3 and 5 keys, unison 1
  and 3, ff strikes, restrikes in contact and ringing, audited blocks; float and double): identical.
- **Benchmarks** (release, Apple clang 21, M2 Pro; f300111 against this commit, each built alike in
  its own tree; 6 interleaved rounds, the order alternating, 0.2 s per benchmark, the 1-minute load
  2.6-3.5 before every run; min / median of the rounds):

  | Benchmark | f300111 | This commit |
  | --- | --- | --- |
  | BM_SubsteppedKey idle (/K/0, µs per 48-sample block): host rate; K = 1, 2, 4, 8 | 16.29 / 16.69; 18.20 / 18.50, 18.26 / 18.65, 18.27 / 18.80, 18.15 / 18.28 | 16.20 / 16.25; 18.51 / 19.03, 18.46 / 18.90, 18.34 / 18.46, 18.61 / 19.03 |
  | ... its strike window (/K/1, µs per 192 samples): host rate; K = 2, 4, 8 | 110.9 / 115.2; 237.8 / 242.2, 365.7 / 370.1, 524.2 / 535.8 | 110.6 / 113.5; 235.6 / 239.1, 369.6 / 381.5, 526.8 / 542.7 |
  | A key's commit of its 6 strings at K = 2 (BM_DampedSubsteppedKey/note/2/3, a lift; /2/4, engaged; ns): G2, C4, C6, F6 | lift 312.9 / 315.3, 312.8 / 320.3, 313.2 / 326.4, 314.4 / 317.1; engaged 349.9 / 357.1, 352.8 / 361.4, 350.3 / 358.2, 352.4 / 361.5 | lift 335.1 / 338.7, 326.9 / 339.9, 326.5 / 329.4, 327.2 / 327.6; engaged 378.3 / 384.8, 369.2 / 372.4, 369.0 / 371.1, 367.2 / 370.2 |
  | ... at K = 4 (/4/3, /4/4) | lift 312.4 / 318.1, 313.4 / 326.7, 313.6 / 317.3, 313.6 / 320.4; engaged 383.9 / 385.6, 384.7 / 397.3, 383.1 / 395.3, 381.4 / 392.4 | lift 325.4 / 331.2, 335.4 / 339.9, 339.4 / 341.0, 327.0 / 333.9; engaged 405.9 / 416.0, 407.3 / 418.5, 402.9 / 412.9, 401.7 / 404.1 |
  | ... at the host rate (/0/3, /0/4) | lift 184.7 / 188.2, 185.6 / 191.0, 184.7 / 186.6, 185.4 / 188.9; engaged 219.4 / 228.2, 221.1 / 224.7, 222.6 / 226.2, 222.2 / 225.6 | lift 188.0 / 190.4, 182.0 / 187.9, 183.1 / 184.0, 185.3 / 189.6; engaged 221.9 / 225.4, 222.2 / 222.6, 223.9 / 226.3, 225.6 / 230.1 |
  | Damped key at K = 2, ns per key-step, idle down (/2/0), lifted (/2/1), strike window (/2/2): G2; C4 | 1853 / 1925, 3392 / 3413, 5042 / 5246; 1050 / 1083, 1786 / 1819, 4691 / 4865 | 1865 / 1934, 3413 / 3456, 5050 / 5180; 1044 / 1046, 1840 / 1856, 4696 / 4715 |
  | ... at K = 4 (/4/0, /4/1, /4/2) | 2949 / 3059, 3388 / 3411, 7977 / 8027; 1549 / 1589, 1787 / 1824, 6999 / 7324 | 3053 / 3132, 3393 / 3417, 8047 / 8328; 1554 / 1608, 1820 / 1849, 7034 / 7053 |
  | BM_TopChordFF at the selection's K (/n/1, µs per block): 1, 3, 5, 10 keys; 10 keys at the host rate (/10/0) | 444.6 / 448.0, 1118 / 1146, 1758 / 1777, 3413 / 3485; 1477 / 1508 | 444.7 / 448.7, 1153 / 1161, 1778 / 1802, 3466 / 3525; 1508 / 1522 |
  | BM_DamperStrings/0, /1, /2; BM_DamperTypical/0, /2; BM_DamperRelease/0 (µs) | 15.51 / 15.87, 17.22 / 17.82, 19.78 / 20.09; 21.75 / 22.36, 19.77 / 20.33; 23.30 / 23.96 | 15.44 / 15.87, 17.15 / 17.23, 19.58 / 20.09; 21.60 / 22.27, 19.78 / 20.40; 23.24 / 23.36 |

  Over the 92 benchmarks of these families: the 30 host-rate ones, whose code this commit leaves
  alone, move by -1.9% to +2.7% in their minimums and -2.8% to +3.8% in their medians, the noise of
  these rounds; the 40 sub-stepped step paths (idle, lifted, strike windows, the chord) by -1.2% to
  +3.5% and -3.7% to +4.1% (geometric means +0.7% and +0.3%), the step's start adding a compare per
  group string and a test of the effort flags (substep_look; the idle C7 key's minimums +1.5 to +9.6
  ns per host step); the 16 sub-stepped commits by +4.1% to +8.2% and +0.9% to +7.9% (13 to 28 ns per
  6-string commit: the retune check, O(ports) per committed string, at control rate); the 6 damper
  benchmarks by -1.0% to +0.1% and -3.3% to +0.4%.
- **Commands** (on 6d1c01b): ctest 416/416 in the dev preset and 414/414 in the double preset; pytest
  542 passed and 2 skipped (`UV_OFFLINE=1 uv run pytest -q`, the extension rebuilt from this tree);
  the four CI jobs' full suites through `scripts/ci_local.sh asan rtsan double gcc` at -j 6 (21
  minutes, the mutants running beside them): asan (address and undefined, Homebrew clang 23.1.6)
  414/414, rtsan (Homebrew clang, `-DPM_WERROR=ON`, every target built) 414/414, double 414/414, GCC
  16.2 (`-DPM_WERROR=ON`, every target built, no warning) 416/416 with the two bench tests (the
  fuzz-full label excluded, as the script does). The tables test's sixth retune kind came after the
  asan job had built its tests, so asan ran again on this tree alone: 414/414 (12 minutes). The pinned clang-format
  23.1.5 is clean on the changed files; clang-tidy (Homebrew LLVM, the lint job's all-headers unit)
  finds 48 warnings in core/include, as at f300111, and the 3 on changed lines are f300111's
  modernize-use-auto notes on the table-building lines moved from prepare() into substep_tables.
- **Open:**
  1. (The undamped idle path: a gated step after P1 by your A6 review, 2026-12-08, decision 7; the
     host-rate dashpot stays documented.) The previous entry's open item 2 stands: A6's undamped
     idle path (your Level 1 decision), and a dashpot changed outside the hook on a host-rate string
     reaching its cluster in parts.
     SubstepGroup grows from 14,880 to 15,832 bytes (the efforts' rows, 512 bytes of them for the
     fast rigid bodies' ports; per string 72, its efforts, psi and the edit and coefficient counts),
     Cluster from 1,496 to 1,504 (the owner pointer); ModalBank stays 1,080. Its open item 1 (a configuration change of a fast cluster) is closed
     above.
  2. (Decided at A4 by your A6 review, 2026-12-08, decision 8.) The frame of a fast string's modes
     (above): set_state on a fast bank sets the state relative to
     the held flow, so the same call on a K = 1 key and on the host-rate key gives states that differ
     by c_n (v_b - vhat). Documented; making the call mean the host-rate frame is a Level 1 change of
     the step. Your call whether it is wanted.
  3. The verification's N24 (init() keeps committed_dash_) is equivalent now: init() refuses while
     the host holds the fast cluster, and the host's release clears the flag before any init() can
     run. The test of a former fast cluster kills the mutants that matter now (no release, the
     release keeping the group held, init() taken while held).
  4. A fast cluster is held from its host's prepare() until the host's init(), which reads the
     groups to release them. A host destroyed without an init() leaves its fast cluster held, so
     that cluster's own init() refuses from then on; the assemblies (StringKey, BridgeKey, KeyChord)
     hold both and go together. A Cluster destructor that released its groups would read groups
     that may already be gone (members are destroyed in reverse order), so none was added; a public
     release call would cover the standalone case if you want one.

### Dampers on sub-stepped keys, verification fixes, round 2: a group's fast cluster refuses its own prepare() and host updates — merged as 5e552aa

The verification of 190e727 and 37ba868 (all four CI jobs passed; Level 0 against ecac3f4 held
over 176 configurations; 13 of its 17 new mutants killed, of the 4 survivors one a test gap and
three equivalent) confirmed one defect and listed one plausible item. This round fixes the defect
and takes the item. No protected contract changes: the port and junction contract, the mode
discretization and the contact laws are untouched; no dependency; the step's code is unchanged and
in-contract output is bit for bit the previous commit's (Level 0 below), so there are no new
renders. The work is 3a28d3b (the fix, its tests and the documentation) and this entry.

- **The defect** (confirmed; reproduced by the new tests before the fix). A group's fast cluster
  ran its own control-rate entry points on the ordinary per-string path. Its host update service
  (set_string_impedance, stage_string_update with apply_host_updates, update_string_impedances)
  commits a string through sync_dashpot, and its prepare() through build_runs, which also resets
  the string's G row to its own (and sync_boundaries the fast boundaries). Either points a damped
  fast string's step back at the string's own dashpot record, while the group's run audit (the
  record's f0 and c), idle map, tables and Z^(K) keep reading the committed record, which the fast
  cluster then no longer writes: one source and T3 break. The calls are public
  (StringKey::contact_cluster(), BridgeKey::contact_cluster() and KeyChord::contact_cluster(k)
  return the fast cluster, and a client that builds one holds it), each returned ok, and nothing in
  the tree makes them. Measured before the fix with this commit's tests (twins over 600 audited
  steps, the strike at step 90, the calls at 93 in contact, string 2 committed through the host at
  95):
  - every entry point called, c unchanged: 153 steps differed and T3 reached 7.3e-3 (G2, K = 2 and
    4), 96 steps and 4.6e-3 (C4);
  - string 0's c halved outside the hook first: 507 steps, T3 5.0e-3 (G2) and 3.1e-3 (C4);
  - through StringKey::contact_cluster() (C4, K = 2, unison 3): 96 steps, T3 7.0e-3 (the
    verification: 2.3e-3 from update_string_impedances alone, 7.0e-3 from prepare() alone);
  - an undamped sub-stepped key: harmless, bit for bit as its twin. The defect came with 48ba0f9.
- **The fix: a group's fast cluster is its host's.** From the host's prepare(), once it has
  prepared the fast cluster (Cluster::committed_dash_, which init() clears), until the fast
  cluster's init():
  - its prepare() returns invalid_argument before it clears prepared(), so the fast cluster stays
    prepared and the host keeps stepping it. The host's substep_prepare clears the flag before its
    own call, so the host's prepare() still prepares it, and sets it again after;
  - its set_string_impedance, stage_string_update and update_string_impedances return
    invalid_argument, staging nothing (update_string_impedances whatever its list, an empty one
    included). Nothing can be staged on a fast cluster any more (its prepare() dropped what was
    staged before), so its apply_host_updates, and its own control tick inside a run, have nothing
    to commit;
  - the rule holds for every group, undamped as well: one rule, and no caller in the tree;
  - documented at Cluster::add_substep_group (with: a configuration change of the fast cluster is
    one of the host's, so call the host's prepare() before its next step), at prepare() and the
    three refusing entry points, at the three contact_cluster() accessors, in CBString::set_dashpot
    and in substep.hpp's header;
  - why refusals and not the verification's alternative (the fast cluster's commit path keeping the
    committed view): prepare() cannot be kept safe that way (it also resets the G rows and the fast
    boundaries), and a commit on an unattached fast string has nothing to commit; a refusal tells
    the caller so.
- **The fast cluster's other public entry points, probed** (twins as above; G2 and C4, K = 2 and
  4, string 0's c halved outside the hook first): refresh_hosts(), sync_boundaries(),
  refresh_contact_blocks(), set_contact_law with the same law, set_sample_time, and
  apply_host_updates with nothing staged run bit for bit as the twin's (T3 at most 2.2e-15).
  set_string_runs, a testing aid and a configuration change, leaves the fast cluster unprepared:
  its step does nothing while the host keeps running the group's passes, 507 steps differed and T3
  reached 3.3e-8 to 5.6e-8 (through StringKey, C4: 4.4e-8 damped, 2.6e-9 undamped, so A6's own).
  It is the documented misuse of any configuration change without prepare(), now documented for a
  fast cluster too; open item 1 below.
- **The plausible item, taken:** string_y's cross-port term. Mutant F1 (Y0_dj Y0_dj for
  Y0_di Y0_dj) survived because no topology put two solver ports on a damped fast string. The test
  rig can now add a solver port on each string's pickup port (`Rig`, pickup_ports), and the
  committed view's test checks the entry between the hammer and pickup ports (both orders) and the
  pickup's driving point against CBString::Y, bit for bit, after prepare(), a lift and every commit
  of a ramp, and their committed values across a c set outside the hook, another string's commit
  and 64 steps, until the string's own commit takes the new ones. F1 is killed.
- **Tests** (`test_substep_dampers`: 21 cases to 23, 652,956 assertions; "before" is 37ba868 with
  these tests):

| Test | Result |
| --- | --- |
| A group's fast cluster refuses its own prepare() and host updates (twins over 600 audited steps; G2, C4; K = 2, 4; c unchanged or string 0's halved outside the hook first; float) | every call refused, the fast cluster still prepared; states and every audit field bit for bit as the twin's (before: 96-153 steps differed, 507 with the halved c); T3 at most 2.2e-15 (before: up to 7.3e-3). The host's prepare() prepares the fast cluster again, which refuses its own again after it |
| StringKey::contact_cluster() (C4, K = 2, unison 3; damped and undamped) | each call refused; the strings', board's and hammer's states, the output and every audit field bit for bit as a twin key's (before, damped: 96 steps differed); T3 1.6e-15 damped (before: 7.0e-3) and 1.1e-15 undamped. At the host rate contact_cluster() is the key's own cluster, which takes a value commit |
| The committed view's values, now with pickup ports (C4, K = 1, 2) | the entries between the hammer and pickup ports and the pickup's driving point equal CBString::Y bit for bit after prepare(), a lift and 20 commits of a ramp; they keep their committed values across a c set outside the hook, another string's commit and 64 steps; the string's value commit takes the new ones |

- **Mutants** (each alone, test_substep_dampers rebuilt and run; all 7 killed): prepare() not
  refused (2 cases fail); refused after it clears prepared() (2); set_string_impedance not refused
  (2); stage_string_update not refused (2); update_string_impedances not refused (1: with a list,
  set_string_impedance's refusal catches it, so the empty list's check kills it); substep_prepare
  keeping the flag across its own prepare() (2: the host's prepare() then fails, the driver's
  blocking test too); F1 (1).
- **Level 0** (37ba868 against this commit, the verification's digest probe built alike: outputs,
  energies, every audit field, balance, Newton failures and the final states): 176 configurations
  identical, undamped G2, C4, C6, C7 and C8 (unison 1, 3; the host rate and K = 1, 2, 4; two
  scenes) and DamperDriver-driven damped G2, C4, C6 and F6 (unison 1, 3; the host rate and K = 1, 2,
  4; three scenes: lifts on and off the tick grid, a restrike in contact, ramps, half pedal), float
  and double.
- **Benchmarks** (release, M2 Pro; 37ba868 against this commit, 5 interleaved rounds at load 5-7;
  min / median):

  | Benchmark | 37ba868 | This commit |
  | --- | --- | --- |
  | A key's commit of its 6 strings at the host rate (BM_DampedSubsteppedKey/note/0/3, a lift; /0/4, engaged; ns): G2, C4, C6, F6 | lift 183 / 197, 183 / 191, 188 / 190, 185 / 190; engaged 223 / 231, 224 / 232, 224 / 232, 223 / 232 | lift 191 / 194, 189 / 189, 189 / 191, 191 / 192; engaged 224 / 231, 224 / 231, 230 / 231, 225 / 231 |
  | ... at K = 2 (/2/3, /2/4) | lift 329 / 334, 321 / 332, 325 / 333, 321 / 333; engaged 356 / 365, 357 / 366, 357 / 366, 353 / 367 | lift 324 / 326, 317 / 325, 316 / 320, 314 / 319; engaged 352 / 356, 352 / 359, 352 / 365, 353 / 366 |
  | Damped key at K = 2, idle down (/2/0) and lifted (/2/1), ns per key-step: G2; C4 | 1884 / 1909, 3517 / 3582; 1061 / 1074, 1801 / 1856 | 1916 / 1944, 3434 / 3462; 1057 / 1064, 1789 / 1836 |
  | BM_DamperRelease/0; BM_PedalLift<float>/0; BM_PedalLiftCompat<float>/0, /1 (µs per event) | 23.79 / 24.08; 7.72 / 7.92; 9.10 / 9.27, 11.89 / 12.25 | 23.35 / 24.09; 7.72 / 7.89; 9.27 / 9.33, 12.11 / 12.35 |
  | BM_HostUpdateCompat<float>/0, /1; BM_HostUpdateRows<float>/32/1/1; BM_StrikeMove<float>/0 (µs) | 0.793 / 0.801, 3.88 / 3.96; 0.203 / 0.210; 0.226 / 0.236 | 0.804 / 0.822, 3.83 / 3.85; 0.205 / 0.211; 0.225 / 0.233 |
  | BM_StringKey/1/0, /3/0; BM_SubsteppedKey/2/0 (µs per 48 samples) | 9.23 / 9.34, 21.57 / 21.97; 18.19 / 19.04 | 8.99 / 9.06, 21.28 / 21.90; 18.26 / 18.96 |

  Every median is within -4.4% to +2.5% of 37ba868's and every minimum within -2.7% to +4.1%, the
  noise of these rounds (a first set of 5 rounds at load 17-37 gave minimums within -3.6% to
  +2.2%): the change adds one test of a flag to three control-rate calls (the DamperDriver stages
  through stage_string_update at each tick) and nothing to the step.
- **Commands** (on 3a28d3b): ctest 402/402 in the dev preset and 400/400 in the double preset; pytest
  542 passed and 2 skipped; the pinned clang-format 23.1.5 is clean on the changed files; clang-tidy
  (Homebrew LLVM, the lint job's all-headers unit) reports nothing on the changed lines. Other jobs
  loaded the machine (load up to 37), so the sanitizer and GCC jobs ran the touched test executables
  instead of the whole suites: asan (address and undefined) passes test_substep_dampers,
  test_substep, test_substep_review, test_string_key, test_realtime, test_dampers,
  test_dampers_review_r4 and test_host_updates; Homebrew clang's rtsan builds every target with
  `-DPM_WERROR=ON` and passes test_substep_dampers, test_realtime, test_substep, test_dampers_rt and
  test_string_key; GCC 16 builds every target with `-DPM_WERROR=ON`, no warning, and passes the
  asan list.
- **Open:**
  1. (Closed by round 3 above: every configuration call on a held fast cluster refuses, and the
     host's init() releases it.) A configuration change of a fast cluster (any of its add_ calls, or
     set_string_runs) without the host's prepare() leaves the fast cluster unprepared: its step does
     nothing while the host keeps running the group (T3 up to 5.6e-8, above). Documented, as for any
     component re-initialized under a cluster; making it unreachable needs the host's step to check
     each group's fast cluster (one load per group per step, on the audio path) or a fast cluster
     that tells its host. Your call whether it is worth it.
  2. (Settled by your A6 review, 2026-12-08: the undamped idle path a gated step after P1, decision
     7; the group's size at A5 if memory shows up, decision 12; the host-rate dashpot stays
     documented.) The previous entry's open items stand: A6's undamped idle path (your Level 1
     decision), SubstepGroup's 14.9 KB, and a dashpot changed outside the hook on a host-rate string
     reaching its cluster in parts.

### Dampers on sub-stepped keys, verification fixes: one source through another string's commit — merged as 5e552aa

The verification of 48ba0f9 and ecac3f4 (all four CI jobs passed; Level 0 against 325591e held;
14 of its 19 mutants killed) confirmed one defect and listed seven plausible items. This round
fixes the defect and takes all seven: the test gaps behind the verification's five surviving
mutants (now killed), a benchmark that measured a lift where it said a commit, and stale comments
(two in test_substep_dampers, one in CBString). No protected contract changes: the port and
junction contract, the mode discretization and the contact laws are untouched; no dependency;
in-contract output is bit for bit the previous commit's (Level 0 below), so there are no new
renders. The previous entry's ADR-0002 text amendment is unchanged: the committed view is how the
fast side keeps one source, not a change of the scheme. The work is 190e727 (the fix, its tests and
the benchmark's modes) and this entry.

- **The defect** (confirmed; reproduced by the new tests before the fix). The fast cluster ran a
  fast string's dashpot terms on the group's committed record, but its admittance entries read the
  string's live Y' (Yc's string branch called CBString::Y). A commit of any other string of the
  group rebuilds the group's fast contact matrices (Cluster::commit_staged), and that rebuild took a
  c set outside the hook on string 0 while string 0's terms stayed on its committed c, so the
  contact's Schur complement and its terms disagreed. It contradicted the previous entry's "a c set
  outside the hook reaches neither the runs nor the tables until the string's commit". Measured
  against a twin that commits only string 2, over 600 audited steps:
  - string 0's c halved outside the hook, then string 2 committed (its c unchanged), in contact
    (steps 93 and 95, the strike at 90) or before the strike (steps 60 and 70): 507 and 508 steps
    differed; T3 7.9e-6 and 1.8e-6 (G2, K = 2 and 4), 6.9e-6 and 1.5e-6 (C4), 6.5e-6 and 1.5e-6
    (C6). A lift outside the hook: 507 steps, 1.4e-5; an engagement outside it after a lift at
    the strike: 507 steps, 1.2e-5;
  - the DamperDriver's blocked string (string 0's port removed after add_string; its committed
    record runs on) with the other five strings committed at every tick and a strike in the window
    (C4, unison 3): T3 1.4e-5 (K = 2) and 3.1e-6 (K = 4), the previous driver test's state with a
    strike;
  - a port moved outside prepare() and engaged there by its own commit (the previous entry's open
    item 3): the group runs it lifted, the matrices had the moved dashpot's Y'; 507 steps differed
    (T3 8.9e-13, under the gate: the states showed it, the balance hardly).
- **The fix: the committed view on the fast cluster.** Nothing of a group's fast side now reads a
  fast string's own dashpot record; every dashpot-dependent constant comes from the group's
  committed record (SubstepString::dash), which takes the string's c only at its own commit or
  prepare() (not so through the fast cluster's own prepare() and host update service, which ran
  the per-string path: fixed in round 2 above, which refuses them):
  - Admittance entries: a fast cluster (Cluster::committed_dash_, set by the host's
    substep_prepare once the fast cluster's own prepare() has built its matrices; init clears it)
    forms a string's entries from its DashSlot, Y0_ij - g Y0_di Y0_dj with the committed record's g
    while its committed view is engaged, else Y0_ij (Cluster::string_y, called by Yc's string
    branch: the contact matrices, a contact entry evaluated on demand, an audited step's
    prediction error). Y0 is symmetric to the bit and both forms round alike, so while the record
    equals the string's own the entries are CBString::Y's, bit for bit. A host-rate cluster keeps
    CBString::Y (its documented live Y').
  - The fast string's reaction: it read the live G' (it enters the fast cluster's audit's gross
    work, a normalization of T3, and its telemetry). With the admittance fixed alone, the states
    matched the twin's and the gross work did not (53-110 steps). The fast StringSlot's G row now
    points at the committed record's G' (SubstepString::G: from the dashpot-free row, G0_i =
    Y_beta,i / tau minus psi_i at prepare(), CBString::eliminate_dashpot's arithmetic with the
    record's g and G_d at each commit, no division there). The fast string's Z' enters nothing
    (its delta is 0).
  - prepare(): the fast cluster's prepare() builds its contact matrices from the strings' own
    records with the view off, and substep_dash_commit then commits exactly those records, so they
    are the committed view's (no second build; a mutant that turns the view on before that
    prepare() reads the records of the previous prepare() and fails 7 cases).
  - Yc and string_y are always inlined (PM_ALWAYS_INLINE). With string_y, clang stopped inlining Yc
    (ecac3f4's binary has no Yc symbol; the first build of this fix had one), and every contact
    entry a host update refreshes paid calls: a key's commit cost 8% more at the host rate, 24% at
    K = 2 (184 to 199 ns, 309 to 382 ns). Inlined again, the host-rate commits are within 3% of
    ecac3f4's and a sub-stepped key's engaged commit costs 3-7% more (the benchmarks below).
  - SubstepString's two new rows (G, G0) come last, after the fields every step reads: placed
    after the record, G2's idle damped step measured 2% slower in two runs; last, it is within 1%
    of ecac3f4's.
  - The previous entry's open item 3 is closed: a port moved outside prepare() and engaged leaves
    the group's dashpot lifted until prepare() (its departure 3 stands) and now the fast contact
    matrices and the reaction lifted too. Its open item 2 is closed below (a scene needs the term).
- **The plausible items, taken:**
  - M7 (the can-close bound without the dashpot's term): the verification's scene is now a test.
    Strings at rest on a heavy free board (1e9 kg) moving at -1 mm/s toward the hammer, so E = 0 and
    no jump, the felt at 0.2-0.87 L (away from the hammer's span): the dashpot drives the modes at
    rest, and an idle step's compression change exceeds T times the bound without the term.
  - MF and MO (the audit's damper subtotal, checked only for sign): a lockstep test against the
    explicit reference, also with runs whose solved flow moved away from the run's flow (the hammer
    1e-10 m below the strings, the board driven at 2 kHz: closable, open, accepted at the first
    run), where the superposition's cross and response terms carry the dashpot's dissipation.
  - MT (the predicate's term at tau): the premise test now checks that the code's term is the feed
    it measures tight, dterm |vhat| = sqrt(2 T c (psi_d vhat)^2 / 4).
  - MR (string runs on the fast cluster): the test rig can store its strings in one StringLayout,
    and a test checks that the fast cluster forms no run and that one source holds there.
  - BM_DampedSubsteppedKey's mode 3 committed c = 0 at every iteration (lift_now sets the frame's
    targets to 0 before it applies them): it timed a lift's commit, and is now called that. Mode 4
    is the engaged commit (a frame of 0.5-0.8 c_full, another at each iteration, applied at once by
    lift_now of a damper the key does not have, which applies every staged change).
  - Stale numbers in test_substep_dampers' comments (the T3 matrix, 1.1e-14 not 5.3e-15; the decay,
    the measured 0.039%, 0.22%, 0.037 cent at K = 2 and 0.0024%, 0.014%, 0.0023 cent at K = 8, the
    poles within 7.4e-12), and CBString::set_dashpot's comment, which said a change outside the
    hook reaches the dashpot terms' coefficients at once (on a sub-stepped string it reaches
    nothing until the string's commit).
- **Tests** (`test_substep_dampers`: 14 cases to 21, every number below from this commit; "before"
  is ecac3f4 with the same tests, compiled against its code: the four one-source cases fail there,
  the predicate and subtotal cases pass, as they close test gaps):

| Test | Result |
| --- | --- |
| Another string's commit (twins, 600 audited steps; string 0's c halved outside the hook, string 2 committed, in contact or before the strike; G2, C4, C6; K = 2, 4; also a lift, and an engagement after a lift at the strike; float) | states and every audit field bit for bit as the twin's (before: 507-508 steps differed); T3 at most 2.3e-15 (before: up to 7.9e-6; 1.4e-5 for the lift, 1.2e-5 for the engagement) |
| The driver's blocked string in contact (C4, unison 3, string 0's port removed after add_string, the other five strings committed at every tick for 1200 steps, a strike at step 300; K = 2, 4) | T3 8.6e-16 and 6.9e-16 (before: 1.4e-5 and 3.1e-6); 99 active steps, 190 commits; still blocked, its committed record engaged |
| A port moved outside prepare() and engaged by its commit (C4, K = 2, string 1 onto the pickup, in contact; twin: string 1 lifted) | lifted until prepare(), states and audits bit for bit as the twin's (before: 507 steps differed); T3 7.7e-16 |
| The committed view's values (C4, K = 1, 2) | the fast cluster's driving-point admittance at every string's hammer port and every fast string's G' row equal the string's own, bit for bit, after prepare(), a lift and 20 commits of a ramp; a c set outside the hook leaves both on the committed record across another string's commit and 64 steps, and the string's value commit (update_string_impedances) takes the new ones |
| Fast strings in a StringLayout (C4, K = 2, unison 3) | no string run in the fast cluster; the twins of the first row bit for bit, T3 1.1e-15 (before: 507 steps differed, T3 6.9e-6, by the defect above; with string runs on the fast cluster, mutant MR, it fails too) |
| A scene that needs the bound's dashpot term (strings at rest on a 1e9 kg free board at -1 mm/s; C4 and C6, unison 1, K = 2; the felt at 0.2, 0.3, 0.6, 0.7, 0.87 L) | in 8 of the 10 scenes an idle step's change exceeds T times the bound without the term, by 0.015% to 0.63% (C4: 2.6447-2.6498e-9 m against 2.6439e-9 m; with the term 3.4e-9 to 7.8e-9 m); with the hammer placed between the two the group runs in all 8, T3 at most 3.7e-16, no idle step ends closed |
| The damper subtotal against the explicit reference (G2, C4, F6; K = 2, 4; unison 3: the note, down and restrike scenes; unison 1: the driven runs above) | within 2.0e-12 of the peak step's subtotal (the scenes, idle and run steps) and 5.7e-15 (the driven runs: 2712 run steps whose solved flow moved more than 0.1% from the run's) |
| The bound's premise (as before, 57,600 string steps) | the feed reaches 99.66% of T c (psi_d vhat)^2 / 4; the predicate's term is that feed's within 1e-12; sqrt(2 E) grows by at most dterm abs(vhat) per step |

- **Mutants** (each alone, test_substep_dampers rebuilt and run; all 13 killed):
  - on this fix: Yc on the string's live Y' (the defect: 5 cases fail), the view never turned on
    (5), the view without its dashpot term (8), the view on during the fast cluster's prepare()
    (7), the reaction on the live G' (3), the G' row without the elimination (1), without G_d' = 0
    (1), the dashpot-free row without psi (1);
  - the verification's survivors: M7 (the bound without the dashpot's term) by the scene that needs
    it, MF (the idle fbar without 1 - g Y_dd) and MO (a run's subtotal without dv^2 qdd) by the
    subtotal test (MO by its driven runs: the scenes' runs end with dv near zero), MT (the
    predicate's term at tau) by the premise test, MR (string runs on the fast cluster) by the
    StringLayout test.
- **Level 0** (ecac3f4 against this commit, the same probe built alike, compared byte for byte:
  27,677,952 bytes identical): undamped StringKeys (G2, C4, C6, C7, C8; unison 1, 3; the host rate
  and K = 1, 2, 4; float and double; strikes, a restrike, audited blocks) and damped StringKeys
  driven only through their DamperDriver (G2, C4, C6, F6; unison 1, 3; the host rate and K = 1, 2,
  4; float and double; a lift at the note-on and one off the tick grid, a restrike in contact, a
  ramp of frames, half pedal, a strike with the damper resting; audited and unaudited samples
  alternating): outputs, energies, every audit field (the gross work included), balance, Newton
  failures and the final states.
- **Benchmarks** (release, M2 Pro; ecac3f4 against this commit, both built with this commit's bench
  source so that mode 4 exists in both; 5 interleaved rounds, load 2.6-3.8; min / median):

  | Benchmark | ecac3f4 | This commit |
  | --- | --- | --- |
  | Damped key, K = 2 (BM_DampedSubsteppedKey/note/2/0, /1, /2: idle down, idle lifted, strike; ns per key-step): G2 | 1893 / 1925, 3384 / 3496, 5046 / 5245 | 1878 / 1951, 3399 / 3441, 5058 / 5255 |
  | ... C4 | 1044 / 1078, 1778 / 1835, 4686 / 4919 | 1045 / 1091, 1770 / 1837, 4680 / 4717 |
  | ... C6 | 535 / 538, 595 / 602, 1827 / 1851 | 536 / 541, 586 / 607, 1831 / 1837 |
  | ... F6 | 521 / 522, 488 / 512, 1547 / 1557 | 526 / 535, 487 / 503, 1554 / 1577 |
  | Damped key at the host rate, the same three (G2; C4) | 701 / 721, 681 / 685, 1254 / 1307; 486 / 501, 465 / 466, 1246 / 1272 | 699 / 719, 681 / 683, 1261 / 1300; 490 / 504, 465 / 467, 1249 / 1296 |
  | A key's commit of its 6 strings at the host rate (/0/3 a lift, /0/4 engaged; ns): G2, C4, C6, F6 | lift 183, 183, 182, 182; engaged 218, 217, 217, 218 | lift 182, 184, 184, 183; engaged 222, 222, 224, 223 |
  | ... at K = 2 (/2/3, /2/4) | lift 318 / 323, 309 / 327, 309 / 326, 321 / 329; engaged 334 / 338, 331 / 345, 334 / 348, 335 / 336 | lift 330 / 334, 328 / 332, 328 / 334, 317 / 332; engaged 354 / 360, 353 / 366, 351 / 358, 351 / 355 |
  | ... at K = 4 (/4/3, /4/4): G2, C4 | lift 308, 307; engaged 372, 372 | lift 315, 316; engaged 385, 385 |
  | C7 idle, undamped (BM_SubsteppedKey/K/0, µs per 48 samples): the host rate; K = 2, 4, 8 | 16.29 / 16.35; 18.22 / 18.90, 18.31 / 19.00, 18.21 / 18.91 | 16.10 / 16.36; 18.19 / 18.44, 18.25 / 18.77, 18.19 / 18.58 |
  | C7 ff strike window (BM_SubsteppedKey/K/1, µs): the host rate; K = 2, 4, 8 | 110.5 / 110.8; 236.7 / 237.0, 367.4 / 375.0, 525.4 / 540.6 | 110.3 / 110.5; 237.0 / 238.1, 367.3 / 375.2, 524.3 / 538.9 |
  | BM_TopChordFF/n/1, the mean block (µs): n = 0, 5, 8, 10 | 204.6 / 205.5, 1754 / 1768, 2743 / 2778, 3414 / 3450 | 206.0 / 206.9, 1756 / 1773, 2724 / 2790, 3431 / 3529 |
  | BM_StringKey/1/0, /3/0; BM_PianoScaleCluster<float>/230/48 (µs) | 8.96 / 9.27, 21.26 / 21.73; 15.22 / 15.68 | 8.90 / 9.26, 21.20 / 21.64; 15.21 / 15.70 |
  | BM_DamperStrings/0, /1, /2; BM_DamperTypical/0, /2 (µs per sample) | 16.00 / 16.22, 17.56 / 17.60, 19.74 / 20.36; 21.68 / 22.33, 19.82 / 20.42 | 15.85 / 16.61, 17.50 / 17.84, 19.72 / 19.79; 21.68 / 22.51, 19.80 / 20.65 |
  | BM_DamperRelease/0, BM_PedalLift<float>/0 (µs per event) | 23.33 / 24.06, 7.73 / 7.75 | 23.29 / 23.96, 7.74 / 7.81 |

  Every per-sample row is within -2% to +3% of ecac3f4's at the minimum, the noise of these rounds
  (no per-sample code changed: the fast string's reaction reads a row of the same size elsewhere).
  A key's commit at the host rate is unchanged for a lift and 2-3% (about 5 ns) slower engaged,
  though the code it runs is ecac3f4's but for string_y's test of the flag. A sub-stepped key's
  engaged commit costs 3-7% more (13-22 ns per 6-string update: the six committed G' rows and the
  committed view's reads in the fast rebuild), a lift up to 6% (19 ns): at most 0.003% of a
  32-sample tick per key, 0.1% for the 30 damped sub-stepped keys of a pedal event. Before the
  inlining fix (above) the same commits cost 8% more at the host rate and 24% more at K = 2.
- **Commands** (on this commit): ctest 400/400 in the dev preset and 398/398 in the double preset;
  pytest 542 passed and 2 skipped; GCC 16 with `-DPM_WERROR=ON` builds with no warning and passes
  400/400 (the fuzz-full label excluded, as ci_local.sh does); Homebrew clang's rtsan
  (`-DPM_WERROR=ON`) 398/398 and asan (address and undefined) 398/398; the pinned clang-format
  23.1.5 is clean; clang-tidy (Homebrew LLVM 23, the lint job's command on the all-headers unit)
  reports nothing on the changed lines.
- **Open:**
  1. (A gated step after P1 by your A6 review, 2026-12-08, decision 7.) A6's undamped idle path (the
     previous entry's open item 1, your Level 1 decision) is unchanged.
  2. (At A5 if memory shows up: decision 12.) `SubstepGroup` grows by 384 bytes (two rows of four
     doubles per string: G and G0), 14.5 to 14.9 KB.
  3. Out of contract, as before: a dashpot changed outside the hook on a sub-stepped string runs
     its old c until its commit; a host-rate string's still reaches its cluster in parts (the
     dampers' cleanup documents which). Only the sub-stepped side is one source.

### Dampers on sub-stepped keys: the collapsed coupled map (A6 with the physical-damper decision) — merged as 5e552aa

`m3/substep` at 2401d3d took `milestone/m3` at bd14aaf (the dampers' cleanup) as 325591e: the code
merged without a conflict, PROGRESS.md conflicted (both entry sets kept), and `cluster.hpp` was
checked by meaning (no sub-stepped path read a dashpot from `CBString::hybrid_free()` or a record's
c). Then 48ba0f9 (the engine, its tests and a benchmark) and this entry. A6 refused a dashpot
port on a fast string, so a sub-stepped key could not take a physical damper; you decided on
2026-12-06 that dampers are physical dashpots everywhere, whatever they cost. At 48 kHz the
selection sub-steps 30 damped keys (G2 to F6), every one at K = 2, as at 44.1 kHz; 88.2 and 96 kHz
sub-step none with a damper. Built as the design chose (its option b, the collapsed coupled map,
as the fused lane-parallel pass). No protected contract changes: the dashpot is an interior effort
of the component, which ADR-0001 section 1 as amended already covers; the mode discretization and
the contact laws are untouched; no dependency. The ADR-0002 text that describes it comes to you
(below).

- **The scheme** (`substep.hpp`'s header has the formulas). An engaged dashpot on interior port d
  of a fast string is e_d = -c fbar_d with fbar_d = psi_d vhat + sum_n w_dn vbar_n in each
  sub-step; the slow equation's -sum_i psi_i <e_i> holds its psi_d <e_d>.
  - *Hybrid relation:* its form stays; x_r is the coupled K-step unit response's (the jump and
    2 psi_d held in each sub-step's s): x_r = sum m c^2 (1 - [A^K]_vv) + sum_j (kappa_j - tau
    psi_d) e_r,j. Z^(K) >= S/T + K_bb T/4 still. At K = 1 it is ADR-0001's Z' = Z + g G_d^2.
  - *Idle path (exact):* x_K = A^K x_jumped + sum_j U_j e_j, U_j = A^(K-1-j) beta, the K efforts
    from e_j = -g (2 psi_d vhat + p_j + sum_{i<j} ell_(j-1-i) e_i), p_j = Phi_j . x_jumped: A6's
    per-mode map plus a rank-K correction. Phi_j and U_j per mode and ell, pij, kappa per string
    do not depend on c (prepare()); a commit recomputes e_r, x_r, the predicate's term and Z^(K),
    O(K^2); the active path's tables (the coupled response per mode, Y, R, rho, qd; O(N K)) wait
    for the first run after it. One pass over the modes (`substep_detail::fused_idle`) does the
    jump, the map rounded once to T, the energy, the ports' displacement changes and the next
    step's sums (fa . v + fb . q and the p_j), every sum on four lanes; the next idle relation reads
    them. A lifted (c = 0) or undamped string keeps A6's per-mode path, bit for bit.
  - *Runs:* the fast cluster steps the dashpot explicitly; the superposition and the acceptance use
    the coupled Y, R and response.
  - *Audit:* idle, dissipated += (E_jumped - E_end) - tau psi_d vhat sum_j e_j (the last term is
    boundary work, carried by the slow equation) and damper_dissipated += tau c sum_j fbar_j^2,
    fbar_j = s_j (1 - g Y_dd) / 2; in a run, the dashpot's dissipation as the fast cluster books it,
    plus the superposition's cross and response terms.
  - *"Can close" bound:* + |coeff| W_i sqrt(T c / 2) |psi_d vhat| per string term while engaged
    (the dashpot feeds the modes at most T c (psi_d vhat)^2 / 4 per host step).
  - *Warping compensation:* the sub-step's, as configure_damper on the fast bank already gives it
    (`warp_compensate_port` reads the bank's step); c_full does not depend on the rate.
- **Built:**
  - `Cluster` (`cluster.hpp`, `cluster_substep.hpp`): `stage_string_update` takes a sub-stepped
    string; its commit runs the hook (a DamperDriver's sets the fast string's c), then the group
    takes the dashpot (`substep_dash_commit`): the fast cluster's view on the group's committed
    record, the c-dependent tables, Z^(K) into the slow record and the host row through A2's
    service; each group with a committed string rebuilds its fast contact matrices once per update
    (the string's Y' at the hammer port changed). `set_string_impedance` still refuses a sub-stepped
    string; `update_string_impedances` commits one as a value would be (its hook not run).
    `string_dashpot_engaged` reports the group's view.
  - One source for the step's dashpot (the design's robustness item): the fast cluster runs the
    dashpot's terms on the group's committed record (`SubstepString::dash`) through its DashSlot,
    which the per-bank free terms now read too (`CBString::hybrid_free_with(d, record)`; for a
    host-rate string the record is the string's own, bit for bit as before), so a c set outside the
    hook reaches neither the runs nor the tables until the string's commit. A group's fast cluster
    forms no string runs (their kernels read the string's own record). (Not so through another
    string's commit, whose rebuild of the fast contact matrices read every string's live Y': fixed
    in the verification fixes above, which also take the fast string's G' from the record.)
  - `SubstepGroup`: `init` and `required_bytes` take `dashpot_modes` (4K doubles per mode of a
    string with a dashpot port), `dashpot_engaged`, `commits`, and a testing aid,
    `set_explicit_reference` (every host step K explicit sub-steps of the fast cluster from the
    committed flow, no superposition).
  - `StringKeySpec::damper`: StringKey takes the table's damper (a third interior port, the felt;
    a DamperDriver on every string, `StringKey::damper()`), at the host rate or sub-stepped; off by
    default (an undamped key is unchanged, its arena size too). `StringKey::substep_group()` reaches
    the testing aid. BridgeKey and KeyChord refuse a damper ("damper": A5 wires the piano's).
- **Where it departs from the design (for you; approved with the ADR-0002 text by your A6 review,
  2026-12-08, decision 2, and in ADR-0002 6.8 since):**
  1. `update_string_impedances` commits a sub-stepped string without running its hook, as a value
     commit does for a host-rate string, not "staged as a hook": a hook run there would let the
     DamperDriver's override a c set outside it. A hook already pending runs, as for any string.
  2. No base copies of A6's tables: a lift recomputes the per-mode response at the next run in
     A6's arithmetic (bit for bit), and the coupled Y and R come from the per-mode response, not
     from O(P K^2) sums of stored responses. +4K doubles per mode of a damped string instead of
     2 + 5K: G2 (unison 3) at K = 2 takes 33 KB more arena, not 50 KB.
  3. A dashpot port moved outside prepare() (`set_dashpot_port`, a configuration change) leaves the
     group's dashpot lifted from the string's next commit until prepare(), whose tables follow the
     new port; until that commit the committed record runs on.
- **Tests** (`test_substep_dampers`, 14 cases; one case in `test_realtime`; the rest of the suite
  unchanged): ctest 393/393 in the dev preset and 391/391 in the double preset; pytest 542 passed
  and 2 skipped; the pinned clang-format is clean; clang-tidy (Homebrew LLVM, the lint job's
  command) reports nothing on the changed lines. GCC 16 with `-DPM_WERROR=ON` builds and passes
  test_substep_dampers, test_substep, test_substep_review, test_realtime, test_dampers,
  test_dampers_review_r4 and test_string_key; Homebrew clang's rtsan (`-DPM_WERROR=ON`)
  test_substep_dampers, test_realtime, test_substep and test_dampers_rt; asan (address and
  undefined) test_substep_dampers.

| Test | Result |
| --- | --- |
| K = 1 identity (G2, C4, C6, F6; unison 1, 3; five scenes: a note lifted and released, the damper down through the strike, a 1 ms staccato whose ramp starts in contact, a soft strike, a restrike in contact with a lift off the tick grid and a half-pedal hold) | Z^(1) equals the host-rate string's Z' within 8.7e-14 at prepare and after every commit; the board within 4.3e-13 of its peak (gates 1e-12) |
| T3 matrix (those notes and scenes, K = 2, 4, 8, unison 1 and 3: 120 configurations) | worst 1.1e-14 with a damper engaged or ramping, 7.3e-14 at the restrike in contact with the damper lifted (A6's path; its own matrix measured 6.3e-14); gate 1e-11; no Newton failure; damper dissipation >= 0 every step |
| T3 at every phase of the contact (C4, F6; K = 2, 3; the strike at 11 offsets from the tick grid, ramps of 1-4 ticks up or a lift and ramp: 176 configurations, commits inside the contact) | worst 4.4e-15 |
| Slow equation at the committed motion (C4, K = 1, 2, 4, the five scenes) | idle at most 2.2e-13 N of 21 N with the damper engaged, in contact 1.3e-13 N (gate 1e-12 of the scale) |
| Agreement with the explicit fast-rate reference (G2, C4, F6; K = 2, 4, 8; unison 1, 3; the five scenes; lockstep) | double: the board within 6.4e-13 of its peak, the strings' states 1.2e-12, the contacts' compressions 2.2e-13 (gate 1e-11). Float against the double reference: the collapsed map 3.8e-7 to 2.5e-6, explicit float sub-steps 3.2e-7 to 4.2e-6 (gate: twice the explicit's) |
| Damped decay of the host-step map from unit states (through the group's idle path, near-rigid board) against the exact damped string (G2, C4, C5, C6, F6) | K = 2: partials 1-12 within 0.039% in T60, every partial 0.22%, pitch 0.037 cent; K = 4: 0.0097%, 0.055%, 0.009 cent; K = 8: 0.0024%, 0.014%, 0.0023 cent (gates: the host rate's 0.25%, 1.5%, 0.7 cent over K^2). The map's poles equal K explicit sub-steps' within 7.4e-12. The compensation at the host T instead: 39% (C6) and 38% (F6) at K = 2 (the counterexample: > 20%) |
| The bound's premise (G2, C4, F6; K = 2, 4; the board driven, strings at rest or ringing; 57,600 string steps) | an idle step's modal energy gain stays below T c (psi_d vhat)^2 / 4, reaching 99.7% of it: the bound is tight |
| The bound at every sub-step (the explicit reference, its runs' compressions; 339,641 open sub-steps) | none above the bound; none above it without the dashpot's term either (the modes' sqrt(2E) term dominates, as in the prototype's 72 scenes) |
| No missed closure (a hammer resting 1e-12 to 1e-8 m below damped strings, the board driven: 72 scenes) | no idle step ends closed; T3 below 1e-11; 52,355 active steps |
| DamperDriver through the host cluster (C4, K = 1, 2, 4) | lift_now at a sample off the tick grid commits the 6 strings at once; after every tick of a release ramp through the contact each string's c is e c_full and the group's view follows; a lifted string's Z^(K) equals the undamped key's bit for bit; `set_string_impedance` refused |
| Blocking (a fast string's port removed after add_string) | blocked, no host update spent on it over 40 ticks (40 updates for the other string), the committed record runs on; after prepare() the next frame commits it |
| One source (twins over 600 steps: struck, damped, K = 2, unison 3; float and double) | a dashpot engaged, lifted or set to half outside the hook, or moved outside prepare(), changes nothing until the string's commit: bit for bit as the twin that never did (with no other commit in between: the verification fixes above add it) |
| A value commit (`update_string_impedances`) of a dashpot changed outside the hook | bit for bit as the twin committed through the hook, at half and at 0 |
| T5 (`test_realtime` [substep]) | no allocation: K = 0, 2, 4, lifts, a restrike, ramps through the contact, half-pedal, audited and unaudited steps |

- **Mutants** (each alone, the test object rebuilt; `test_substep_dampers`): A6's refusal of a
  dashpot port restored (M0, the unfixed code; the new tests do not build against 325591e, whose API
  they extend) fails all 14 cases; the runs on the string's live record (M1: the prototype's, no
  committed record) fails the one-source case; Z^(K) kept at its old value across commits (M2) fails
  the identity, T3, driver and slow-equation cases; no rebuild of the fast contact matrices (M3),
  identity and T3; the active tables not recomputed after a commit (M4), identity, T3, slow equation
  and reference; the idle audit without its boundary work (M5) or a run's without the dashpot (M6),
  T3 and the closure scenes; the ports' displacement without psi T vhat (M8), the reference's
  compressions; the uncoupled x_r (M9), five cases; the idle relation without kappa (M10), six; the
  commit's efforts without the jump (M11), seven; the cache kept across a run (M12), six; qd without
  the dashpot (M13), the closure scenes. M7, the bound without the dashpot's term, survives: no
  scene found needs it (above; the verification found one, now a test: the verification fixes
  above).
- **Level 0** (the merge commit 325591e against this branch, built alike, compared byte for byte:
  3,466,432 bytes identical): undamped StringKeys (G2, C4, C6, C7, C8; the host rate and K = 1, 2,
  4; unison 1, 3; float and double; strikes, a restrike and audited steps: output, balance and
  energy) and host-rate damped strings driven by a DamperDriver through engagement changes and a
  lift, per bank and in a layout run, float and double (the per-bank free terms' new record
  argument).
- **The prototype's figures reproduced**: T3 1.1e-14 (1.14e-14); the K = 1 identity 8.7e-14 and
  4.3e-13 of the peak (8.7e-14 and 2.3e-13; this branch's scenes add a restrike); the reference
  agreement 6.4e-13 board (3.8e-13); the decay tables (the same rows to the third digit); the idle
  cost below.
- **Benchmarks** (release, M2 Pro; 325591e, the merge, against this branch in 5 interleaved rounds, load
  2.8-3.6, min / median; the new benchmark in 3 runs):

  | Benchmark | 325591e | This branch |
  | --- | --- | --- |
  | C7 idle, undamped (BM_SubsteppedKey/K/0, µs per 48 samples): the host rate; K = 2, 4, 8 | 16.51 / 17.03; 17.96 / 18.51, 17.89 / 18.37, 17.98 / 18.63 | 16.22 / 16.30; 18.45 / 18.75, 18.10 / 18.26, 18.23 / 18.78 |
  | C7 ff strike window (BM_SubsteppedKey/K/1, µs): K = 2, 4, 8 | 235.7 / 242.7, 365.3 / 366.3, 519.2 / 527.2 | 238.2 / 246.2, 363.6 / 366.2, 518.3 / 543.1 |
  | BM_TopChordFF/n/1, the mean block (µs): n = 0, 5, 8, 10 | 203.3 / 205.8, 1741 / 1784, 2690 / 2776, 3392 / 3479 | 203.4 / 204.7, 1768 / 1779, 2722 / 2781, 3400 / 3469 |
  | BM_StringKey/1/0, /3/0 (µs per 48 samples) | 9.02 / 9.36, 21.40 / 21.81 | 8.92 / 9.00, 21.11 / 21.97 |
  | BM_PianoScaleCluster<float>/230/48 (µs per sample) | 15.27 / 15.66 | 15.23 / 15.83 |
  | BM_DamperStrings/0, /1, /2 (µs per sample) | 15.99 / 16.51, 17.61 / 17.90, 19.80 / 19.87 | 15.83 / 16.46, 17.35 / 17.64, 19.73 / 20.28 |
  | BM_DamperTypical/0, /2 (µs per sample) | 21.65 / 22.13, 19.82 / 20.22 | 21.67 / 22.31, 19.62 / 19.81 |
  | BM_DamperRelease/0 (µs per event); 8 more rounds of it alone | 23.32 / 23.41; 23.50 / 24.05 | 23.90 / 24.27; 24.00 / 24.35 |
  | BM_PedalLift<float>/0, BM_StrikeMove<float>/0, BM_HostUpdateRows<float>/32/1/1 (µs) | 7.67 / 7.95, 0.225 / 0.231, 0.203 / 0.211 | 7.75 / 7.81, 0.221 / 0.232, 0.203 / 0.211 |

  Every existing benchmark is within -4% to +3% of the merge's at the median, the noise of these
  rounds; a pedal event on 354 host-rate strings may cost about 0.3-0.5 µs more (1-2% in two runs:
  one branch per committed string), 0.08% of a 32-sample tick.

  The damped key (`BM_DampedSubsteppedKey<float>`, new; StringKey with the table's damper, unison
  3: 6 strings with hammer, pickup and damper ports; ns per key-step, min / median):

  | Key (modes per polarization) | Host rate, dampers down | K = 2, down: the collapsed coupled map | K = 4, down | K = 2, lifted: A6's per-mode path | Host rate, lifted |
  | --- | --- | --- | --- | --- | --- |
  | G2 (87) | 701 / 704 | 1854 / 1854 | 3003 / 3098 | 3405 / 3516 | 705 / 710 |
  | C4 (44) | 488 / 489 | 1040 / 1089 | 1544 / 1551 | 1789 / 1846 | 465 / 466 |
  | C6 (12) | 388 / 392 | 540 / 564 | 824 / 827 | 591 / 597 | 355 / 367 |
  | F6 (9) | 402 / 415 | 523 / 534 | 786 / 819 | 489 / 491 | 375 / 387 |

  The prototype measured the fused pass at 1865, 937, 574 and 483 ns (its strings had no pickup
  port: P = 2 against StringKey's 3). An ff strike with the damper resting (strike and 192 samples,
  ns per key-step): host rate 1255 / 1277 (G2), 1248 / 1297 (C4), 706 / 723 (C6), 662 / 665 (F6);
  K = 2: 5052 / 5213, 4845 / 4851, 1817 / 1836, 1564 / 1615; K = 4: 8220 / 8230, 7071 / 7183,
  3062 / 3063, 2621 / 2686. A host update committing the key's 6 strings (a lift's commit, c = 0:
  the verification fixes above add the engaged commit): 183-185 ns at the host
  rate, 314-322 ns at K = 2 (0.13 µs more per key for the group's tables, Z^(K) and the fast contact
  matrices). Written first with the pass's arrays in a struct, clang left its loop scalar (it could
  not rule out that the stores alias the tables): G2 at K = 2 cost 2742 ns; with every array a
  restrict-qualified parameter, 1854 ns.

- **A6's three documentation nits** (its last verification): round 2's recommendation now says
  that at n = 8 only A's worst block fits (2613 µs, 98% of the block; B 114%, C 120%); round 2's
  collapsed-map row and `test_substep`'s comment attribute the ADR's 0.28% to A_n^K stored in
  float32 (stored in double, as built, 4.4e-5) and say that the K = 1 identity and the slow
  equation guard the storage rule (checked: A_n^K rounded to float32 fails both, at 3.7e-7 of the
  peak and 2.2e-7 N; the float32 collapsed-map test passes it); round 3's caption states the
  1e-15 N floor of |F - Phi| / |F|.
- **ADR-0002 text amendment, for your approval** (text only, no contract change; nothing in the ADR
  file changed; approved by your A6 review, 2026-12-08, decision 2, and in ADR-0002 6.4, 6.6 and 6.8
  since):
  - 6.4: Gamma (x_r = -T Gamma) is the coupled K-step response of the string to a unit change of
    vhat, the jump and, while an interior dashpot is engaged, its K efforts (which depend on vhat
    through 2 psi_d vhat in each sub-step's s): x_r = X' - T E', X' = sum_n m_n c_n (c_n +
    r_K,v,n), E' = psi_d <de_d/dvhat>. The per-mode formula is the case without a dashpot.
  - 6.6: with an engaged dashpot the idle path is the collapsed coupled map above (A_n^K plus a
    rank-K correction through the K efforts; the c-independent vectors at prepare, O(K^2) per
    change of c with the host-row update, the active path's coupled tables O(N K) at its first run
    after it), and the "can close" predicate adds sum_t |coeff_t| W_t sqrt(T c / 2) |psi_d vhat|.
  - 6.8 (Dampers): replace "the idle path uses an N x N macro map ... or explicit sub-steps" with
    the collapsed coupled map of 6.6, the N x N map in factored form (O(N K) per host step, O(K^2)
    per change of c); runs step the dashpot in the fast cluster; at 48 kHz and 1 dB the M3 key
    sub-steps 30 damped keys, G2 to F6, all at K = 2.
  - A6's Open item 6: sub-stepped strings take hook commits through A2's service (6.6 already says
    the tables follow damper changes at control rate).
- **Open:**
  1. **A6's undamped idle path (your decision, Level 1; moved to a gated step after P1 by your A6
     review, 2026-12-08, decision 7).** It is A6's serial scalar double path:
     with dampers it is now the slower one. Lifted (pedal down, or a held key), a sub-stepped G2
     costs 3405 / 3516 ns per key-step and C4 1789 / 1846, against 1854 and 1040 with the dampers
     down (the fused pass) and 705 and 465 lifted at the host rate. The design measured
     the same fused pass on the undamped path at 2-2.6 times faster, within 3.5e-13 of the
     reference in double: a Level 1 change (it reorders A6's sums), not made here.
  2. (Closed by the verification fixes above: a scene needs the term, and M7 is killed.) The bound's
     dashpot term is kept, though no scene found needs it (M7 survives): it is what
     makes the predicate a bound with a dashpot engaged (an engaged dashpot can drive modes at rest;
     the premise test shows its feed reaching 99.7% of T c (psi_d vhat)^2 / 4).
  3. (Closed by the verification fixes above: the fast contact matrices take the committed view.)
     Out of contract, documented: a dashpot port moved outside prepare() and then engaged (c > 0)
     before prepare() would leave the fast contact matrices with that dashpot's Y' (rebuilt at the
     commit from the string's live Y') while the group keeps it lifted; prepare() makes them agree.
  4. (At A5 if memory shows up: your A6 review, 2026-12-08, decision 12.) `SubstepGroup` grew from
     8.8 to 14.5 KB (each string's K-sized dashpot tables, kMaxSteps long); the undamped idle path
     measures within the noise of the merge's (above). Moving those tables into the arena would
     shrink it back, if it matters.
  5. StringKey's damper is for tests, benchmarks and renders; the piano's (A5) wires the table's
     dampers on its own strings.
- **Listen** (`artifacts/m3/substep-dampers/listen/`, WAV and spectrogram PNG each, one gain for
  all): the M2 key with the table's damper at 48 kHz, lifted at the note-on and struck ff, released
  after 0.6 s with a 54 ms ramp, then struck at velocity 80 with the damper resting:
  `c4_host`, `c4_k2` (C4's selected K) and `c4_k2_ref` (the explicit reference: within 1.6e-6 of
  the peak of `c4_k2`), `g2_host`, `g2_k2`, `c6_host`, `c6_k2`. The damped decay after the release
  agrees with the host rate's (the board's level 350 ms after the release's start against 20 ms
  after it, host rate and K = 2: G2 -48.2 and -48.0 dB, C4 -18.8 and -18.6 dB, C6 -32.5 and -31.8
  dB; C4's partial near 4.1 kHz, about the 15th, whose node at 2/15 L lies under the felt at
  0.1315 L, decays slowly in both); the sub-stepped renders differ from the host rate's by the
  contact's resolution (A6's own difference), not by the dampers.

### Sub-stepping verification fixes, round 3 (A6): what option A accepts, per scene and force level — merged as 5e552aa

The fifth verification (at a659e8b) confirmed one defect, in the docs. Round 2 said option A
(float's epsilon in the sub-stepped acceptance) accepts "law residuals up to 1.2e4 times ADR-0001
5.4's tolerance (|F - Phi| / F up to 1.3e-5)". That holds only at forces of at least 1% of the peak
in the review test's scenes: its single keys accept up to 1e6 times, at forces below 1e-10 N. Judged
over round 2's other scenes as well, A also accepts up to 1.5e8 times (0.48 N) in the fast-thrown
clusters, which the verification did not judge. Corrected in round 2's A bullet, table and
Recommendation, the review fixes' Open item 1, the A6 entry's note on the old rule and the comment
of `test_substep_review`'s tolerance test; round 2's collapsed-map test strikes at velocity 100, not
ff (a note of the verification). Docs only: no code changes, so no test can fail on it; ADR-0001
and ADR-0002 are unchanged.

- **How it was measured** (a scratch probe; the counts are deterministic). A: this branch with the
  acceptance's rounding term at float's epsilon in float builds (8 eps_float Phi' x_scale, the rule
  before e492d81); B: this branch; C: the prototype. Every active group step's last run is judged as
  the review test judges it: each contact's law in every sub-step at the committed motion, against
  5.4's tolerance (1e-9 |F| plus 8 eps_double Phi' x_scale), with the steps counted as Newton
  failures judged apart. The ratio is |F - Phi| over that tolerance, banded by the run's force |F|
  in the sub-step. For A the counts equal the verification's (5780, 1903, 666 and 395 steps; worst
  8.7e3, 1.0e6, 8.0e5 and 3.5e5), and 6358b7c, instrumented to record the flow each run is judged
  at, gives the review fixes' (5900, 1888, 670 and 401; 1.2e4, 1.0e6, 6.8e3 and 1.2e4).

| A (float): scene, peak force | Contact steps above 5.4's tolerance | \|F\| below 1e-10 N | 1e-10 N to 1 µN | 1 µN to 1% of the peak | At least 1% of the peak |
| --- | --- | --- | --- | --- | --- |
| The review test's chord (ten top keys ff, 30 times), 73 N | 5780 of 8519 | 347 (3.5e-7) | 42 (4.2e-8) | 5.5e3 (5.5e-6) | 8.7e3 (8.7e-6; 0.31 mN) |
| C4 at K = 2 (20 strikes), 30 N | 1903 of 2095 | 1.0e6 (1.0e-3) | 4.3e4 (4.3e-5) | 3.8e4 (3.8e-5) | 4.8e3 (4.8e-6; 59 µN) |
| C7 at K = 2, 49 N | 666 of 883 | 8.0e5 (8.1e-4) | 2.5e4 (2.5e-5) | 3.2e3 (3.2e-6) | 6.8e3 (6.8e-6; 0.31 mN) |
| C8 at K = 4, 73 N | 395 of 706 | 3.5e5 (3.5e-4) | 2.9e3 (2.9e-6) | 3.7e3 (3.7e-6) | 1.2e4 (1.2e-5; 0.64 mN) |
| Random top-ten chords: selection K at 48 kHz, 73 N | 23,145 of 78,872 | 9.8e5 (9.8e-4) | 1.8e5 (1.8e-4) | 1.5e4 (1.5e-5) | 1.6e4 (1.6e-5; 0.73 mN) |
| ... K = 2-8 on one segment | 24,063 of 78,921 | 1.5e6 (1.5e-3) | 2.9e5 (2.9e-4) | 8.9e3 (8.9e-6) | 2.4e4 (2.4e-5; 1.1 mN) |
| ... selection K at 96 kHz | 97,282 of 154,424 | 1.5e6 (1.5e-3) | 1.7e5 (1.7e-4) | 2.2e4 (2.2e-5) | 1.9e4 (1.9e-5; 1.2 mN) |
| Fast-thrown six-key clusters, 3180 N | 72,095 of 86,665 | 4.3e6 (4.4e-3) | 3.3e5 (3.3e-4) | 1.5e8 (0.72) | 6.5e6 (6.6e-3; 0.48 N) |

  Each cell: the worst |F - Phi| over 5.4's tolerance and, in brackets, the worst |F - Phi| /
  max(|F|, 1e-15 N): the force has a floor of 1e-15 N, 5.4's tiny force (`kContactTinyForce`), as
  in the tolerance's 1e-9 term (in the last column also the worst |F - Phi|).
  - In the chords and single keys most of the steps A accepts above the tolerance miss it at forces
    of at least 1% of the peak (5264 of the chord's 5780), by up to 2.4e4 times. The largest ratios
    are at contact onsets below 1e-10 N, the sub-steps in which the hammer reaches the string: in
    the worst ones the compression at the sub-step's end (4e-8 to 6e-7 m) is small next to its
    motion (5e-6 to 6e-5 m), so float's rounding term (8 eps_float Phi' x_scale) is large next to
    the force, and |F - Phi| / |F| reaches 1.5e-3 while |F - Phi| stays at most 2.5e-14 N.
  - In the fast-thrown clusters (felt lambda 1 s/m, 20-100 m/s) the largest ratios are in release,
    where the felt's damping factor 1 + lambda d' nearly vanishes (the rate near -1/lambda): the
    force there is 0.1-6 N while Phi' x_scale stays near 2.5e5 N, so float's rounding term admits
    about 0.24 N. At forces of at least 10% of the peak A accepts up to 8.5e-4 of the force (0.32 N
    at 375 N).
  - B accepts no step above the tolerance (at most 1.0 of it). Its counted failures reach 7.8 times
    it in the chords (|F - Phi| at most 5.3e-8 N) and 1.1e4 times in the clusters (14,838 group
    steps; |F - Phi| / |F| at most 1.2e-4, |F - Phi| at most 22 µN). C accepts none above it either;
    its 2 failing group steps in the clusters miss it by 7e-5 of it. A double build stays within
    3.1e-3 of it in the chords and 0.91 in the clusters.
  - In the clusters the step-mean contact forces differ from a double build's by at most 4.1e-5 of
    the run's peak with A, 4.0e-5 with B and 1.7e-7 with C (7.1e-4, 7.5e-4 and 2.3e-6 of the force
    where it is at least 1% of the peak). The board's output differs by 1.7e-6, 2.0e-6 and 1.9e-6 of
    its peak, about equal, as in the chord, where the board's own float rounding dominates.
- **Tests:** ctest dev 354/354; pytest 542 passed, 2 skipped; the pinned clang-format is clean.
- **Listen:** no renders (docs only).

### Sub-stepping verification fixes, round 2 (A6): the table regenerated, 9.4's missing rows, six surviving mutants — merged as 5e552aa

The fourth verification (at fff2e18) re-derived the code from ADR-0002 section 6 and found gaps in
tests, data and docs only: a stale selection table, three rows of 9.4 without a test, six mutants
the suite let survive, and four smaller items. No DSP change on this branch (the table's selection
at 1 dB is unchanged); ADR-0001 and ADR-0002 are unchanged. Float's contact tolerance, the open
decision of the review fixes, is measured for three options at the end of this entry.

- **The selection table** (3db8953). A fresh measurement from the shipped code moved 7 of 352 rows
  by more than 0.01 dB (0.010-0.031 dB, all in the top octave: G7, G#7, A7 at 48 kHz, B7 and C8 at
  88.2 and 96 kHz): the review fixes' float acceptance (e492d81) changed the sub-stepped renders, the
  K = 16 references included. Regenerated (`uv run python -m pmtools.analysis.substep_table`, 1 min
  40 s with 6 jobs); it equals the verification's own regeneration row for row. At e_tol 1 dB no
  key's K changes at any rate; at 0.5 dB A7 at 48 kHz takes K = 5 (the stale table: 6; e(5) =
  0.4999 dB). `test_the_table_is_current` now re-measures the top octave (C7-C8) at all four rates,
  every stored e(K) (468 renders, about 90 s of CPU, 15 s on 12 cores), within 0.01 dB: it fails on
  the stale table (G7 at 48 kHz, e(1) 7.084 against 7.095 dB) and passes now; the old check (C7 and
  C8 at 48 kHz) passed on both. A pmcore built with PM_DOUBLE re-measures these rows within 0.0005 dB.
- **The generator's clang-format call.** It ran clang-format's default style lookup, which starts
  from the output file's directory: a table written outside the repository (`--out` in a scratch
  directory) came out in the fallback style. It now names the repository's `.clang-format`; a test
  writes the stored table to a temporary directory through the generator and compares it byte for
  byte with the tracked file (it fails with the old call).
- **9.4's rows without a test** (218a499):
  - *Collapsed map* (`test_substep`): one string of G2, C4, C7 and C8 at 48 kHz, K = 2, 4, 8, on a
    near-rigid board, idle after a strike at velocity 100 (this read "ff" until round 3), in
    float32, against the same key at the host rate.
    T1: each mode's decay rate (two 50 ms energy windows 0.5 s apart) within 1% of the design's and
    of the host-rate string's; T6: partials n <= 20 (unwrapped phase over 0.55 s) within 0.1 cent of
    the design's and 0.002 cent of the host-rate string's. Measured: 339 modes, 135 partials; decay
    rates within 4.4e-5, frequencies within 0.001 cent of the design and 8.4e-5 cent of the host
    rate's. (This read "the ADR's estimate, with A_n^K in double: sigma within 0.28%": the ADR's
    0.28% is A_n^K stored in float32, on a 100 Hz mode with a 30 s T60, the reason 6.6 stores it in
    double; stored in double, as built, the decay rates measure within 4.4e-5. This test's 1% gate
    would pass float32 storage too: the K = 1 identity and the slow equation guard the storage rule.
    A_n^K rounded to float32 in the map alone puts the K = 1 board 3.7e-7 of its peak off ADR-0001's
    step (the gate: 1e-12) and the idle slow equation 2.2e-7 N off (1e-12 of 15.6 N); rounded
    everywhere, 3.7e-7 and 2.8e-11 N in contact. Both fail, the float32 collapsed-map test passes.)
  - *Real time* (`test_realtime`): zero allocations and 6.10's law-evaluation bound per host step,
    part by part: each group's fast cluster at most runs K B(C_g) (5.4's bound B: 29 for one contact,
    139 C + 448 for more), at most P_max runs; the host cluster at most solves (B(C_h) + sum K_g C_g),
    its host-rate contacts and the acceptance checks, at most P_max solves; the step within P_max
    (B(C_h) + sum K_g (B(C_g) + C_g)). Six sub-stepped and two host-rate keys on one segment with a
    throw, restrike in contact or sudden release every 7 steps (48, 96 kHz), and the ten top keys
    struck ff every 24 ms: float 19,520 steps, 3385 with P_max solves, 5436 group steps with P_max
    runs, at most 1317 evaluations in a step (1.3% of the worst case), no part over its bound, no
    allocation; the double preset 4748, 9692 and 1432, no breach.
  - *T19 dense: not built.* It plays all 88 keys with the sustain pedal down, 20 ff notes/s across
    the keyboard and 10-note ff chords: it needs the piano builder (A5: 88 keys, dampers, pedals,
    una corda, the case) and T19's scenario runner and budgets (A8). KeyChord, this step's chord
    assembly, holds at most 16 keys and has no dampers or pedal. BM_TopChordFF measures the
    sub-stepped part of a dense block (its ff chords on the top octave); T19 dense comes with A8.
- **The surviving mutants** (5cfb2b3), each shown to fail with its mutant applied (the dev build
  rebuilt per mutant) and to pass on the branch:

| Test (`test_substep_review`, [verify]) | Mutant | With the mutant | Branch |
| --- | --- | --- | --- |
| Contact compressions follow the hammer and string geometry (C7, C8; unison 1, 3; K = 2, 3, 5, 8; 48, 96 kHz; strikes, a restrike in contact, idle after the catch: 153,472 contact steps) | S06: the idle path without psi T vhat | drift 1.9e-4 of the largest compression | 2.4e-14 (bound 1e-12) |
| same | S07: the idle path moves the hammer by T/2 v | 0.50 | 2.4e-14 |
| same | S42: a rerun's restore keeps the hammer's position | 2.4 | 2.4e-14 |
| A fallback step is committed once vhat has converged (6.5 item 6; C7, K = 4, fast scalar solves capped at one iteration) | S28: the fallback flag ignored | 33 failing steps, none committed before P_max runs | 30 of 33 committed early, each at vhat - vrun within 6.5e-13 |
| One Newton failure per step across the passes' host solves (C7 at K = 4 and G6 at the host rate on one segment, G6's scalar solve capped) | S37: no failure-count reset before a re-solve | 3 failures counted in one step | 1 (525 failing steps with several solves) |
| A contact that a host solve's flow closes starts late and closes (below) | S49: no late start at host solves | no late start; 20 idle steps end with a closed contact | 39 late starts, 20 with contact force; no idle step ends closed |

  The late-start test also kills S02 (the predicate without its jump term: 14 idle steps end
  closed). The verification's other survivors still survive the suite and these cases: S01, S03
  and S05 weaken the predicate (its 1e-6 margin, its psi term, its live-force check), S16, S34 and
  S40 change the warm starts or the first run's flow, S19 the contact rate's telemetry, and S43 and
  S44 the audit's gross work (the balance's denominator) and the hammer's dissipation (zero for a
  rigid hammer). They were not part of this round (open; closed in the A6 review's checks,
  2026-12-08: S03 killed by the suite, S16, S19, S34 and S43 by new tests, S01, S05, S40 and S44
  equivalent; the entry "A6 review (2026-12-08)" above).
- **S49: a late start does close a contact.** A late start is a group that its "can close" bound
  leaves idle at the step's start (at the extrapolated flow) and that runs from a host solve, where
  the solved flow crosses the bound. In the suite's playing scenes late starts are rare and never
  close: 89 in 192,000 group steps of the restrike-and-release scenes (8 keys on one segment, a
  throw, restrike or release every 7 steps), none with contact force; none in 2.1 million group
  steps of random top-ten chords. They close when a hammer rests within about 1e-10 m of strings
  that rest too and another key on the same segment strikes: until that key's contact the board is
  still, so the extrapolated flow is 0 and the bound is the gap; at its onset the solved flow moves
  the resting string's contact point by about kappa T delta v within the step. In a sweep of 1728
  such scenes (the resting key C7, E7, A7 or C8 at K = 2 or 4; the struck key G6, C#7 or G7 at the
  host rate or K = 3, thrown at 6, 30 or 100 m/s; gaps 1e-12 to 1e-7 m; 48 and 96 kHz) 362 late
  starts had contact force in the step and 354 ended it closed: a 100 m/s throw closed gaps up to
  1e-8 m, 30 m/s up to 1e-9 m, an ff throw (6 m/s) 1e-12 m and a few of 1e-11 m. With S49 all 354
  ended the step closed on the idle path. The test runs 24 of these scenes; it
  identifies a late start by the bound at the step's start, recomputed from the step's rate0 and the
  recorded flows, compression and force (a helper that mirrors `substep_can_close`). A hammer at
  rest that close to a string does not occur in playing (it rests at the catch distance, and a slow
  hammer's own flow already makes the bound closable at the step's start), so the late start is
  rarely needed, but without it such a closure would store the felt's potential with no work booked.
- **Docs and benchmarks.**
  - *"No failure" in float* (the A6 entry's Chords row): since the review fixes the suite's float
    chord counts 1 Newton failure in 8519 contact steps at 2.6 runs per contact step; the row is
    corrected, and BM_TopChordFF's failures counter (1-3 per run at n = 3 and 10) counts such steps.
  - *The band figures depend on the spectral estimator.* The A6 entry's contact-aliasing figures and
    the table's e(K) are Welch band levels (4096-point Hann segments, 50% overlap, over 0.5 s). One
    Hann-windowed periodogram over the whole render weights the attack near zero and the later
    decay more, and gives larger errors in the 8-16 kHz bands (C7, one string, point hammer):

| Comparison | Welch | Whole-record periodogram |
| --- | --- | --- |
| 48 kHz against the 96 kHz render: 2-4, 4-8, 8-12, 12-16 kHz | +2.28, -1.50, +8.20, -5.50 dB | +2.26, -1.22, +9.19, -4.92 dB |
| K = 2 against the 96 kHz render, worst band | 0.57 dB (8-12 kHz) | 1.18 dB (8-12 kHz) |
| Against 192 kHz, worst band: 48 kHz; K = 2, 4, 8; the 96 kHz render | 9.93; 2.31, 0.70, 0.78; 1.74 dB | 11.56; 3.54, 1.51, 1.57; 2.36 dB |
| The table at 48 kHz, top octave: K at 1 dB / 0.5 dB | as stored | the same except C8 (K = 3 at 1 dB: e(3) = 0.93 dB against Welch's 1.05) and E7 (K = 5 at 0.5 dB) |

    The order of the options is the same with both: K = 4 beats the 96 kHz render against 192 kHz.
    The table is defined with Welch (the generator's `band_levels_db`); another estimator would be a
    new table, not a correction.
  - *BM_TopChordFF's worst block* (6766919): its time was the mean over a run's strike blocks,
    labelled the worst block. It now reports, beside the mean, the slowest block (wall-clock and
    CPU time) and the most fast-side runs in one block (Release, M2 Pro, 5 interleaved rounds
    against fff2e18, load average 4.0-8.8; the means are within noise of fff2e18's):

| n top keys struck ff, selected K | Mean block | Worst block (wall / CPU, median of the rounds) | Runs in the worst block |
| --- | --- | --- | --- |
| 1 | 459.0 µs (17%) | 551 / 541 µs (21%) | 59 |
| 3 | 1167.8 µs (44%) | 1265 / 1265 µs (47%) | 202 |
| 5 | 1833.9 µs (69%) | 1978 / 1977 µs (74%) | 339 |
| 8 | 2855.6 µs (107%) | 3039 / 3040 µs (114%) | 573 |
| 10 | 3593.0 µs (135%) | 3838 / 3841 µs (144%) | 750 |

    The slowest block is 5-18% above the mean (the first strike on still strings, or a strike with
    more runs: 703-753 runs per block at n = 10). Under load a block can also land on a slower
    core: a scratch run at load 10 had one block of 9.4 ms CPU time among 300 at n = 10.
- **Tests:** ctest dev 354/354; double preset 352/352; pytest 542 passed, 2 skipped (the currency
  test takes 15 s). Each new C++ case passes in both builds.
- **Float's contact tolerance: the three options, measured (for you).** The review fixes' Open
  item 1. Each option changes something different:
  - **A**: in float builds a sub-stepped run is accepted by a rounding term built from float's
    epsilon (8 eps_float Phi' x_scale, the rule before e492d81), where every host-rate contact meets
    5.4's term with double's epsilon. It accepts as converged, and does not count, law residuals
    above ADR-0001 5.4's tolerance: in the chords and single keys up to 2.4e4 times it at forces of
    at least 1% of the peak (|F - Phi| / F up to 2.4e-5) and up to 1.5e6 times at contact onsets
    below 1e-10 N (|F - Phi| at most 2.5e-14 N); in the fast-thrown clusters up to 1.5e8 times
    (|F - Phi| up to 0.48 N). Round 3 above has them per scene and force level. (This
    bullet first read "up to 1.2e4 times ... (|F - Phi| / F up to 1.3e-5)", which holds only at
    forces of at least 1% of the peak in the review test's scenes.)
  - **B** (this branch): 5.4's tolerance as written; a contact step whose runs cannot reach it,
    because each run's float state rounds differently and moves the solved flow by about 1e-7 m/s,
    counts as a Newton failure (passive, its work checked as in 5.4).
  - **C** (a prototype: one commit on the local branch `m3/substep-double-fast`, on top of this
    branch, not merged): the sub-stepped keys' fast side (hammer, strings, contacts) runs in double
    inside the float build; the board, the host-rate keys and the host solve stay float. 5.4's
    tolerance as written, as in B. It departs from CLAUDE.md's "float in the audio path" for those
    keys' fast side. A double build is bit-identical to B's.

  Same scenes and machine (Release, M2 Pro), the benchmarks in 5 interleaved rounds (load average
  2.7-5.2), medians; the scenes' counts are deterministic. Failures are steps counted as Newton
  failures; a contact step is an active group step.

| | A | B | C | Double build (reference) |
| --- | --- | --- | --- | --- |
| Runs per contact step: the suite's float chord (ten top keys ff, 30 times; 8519 contact steps) | 1.93 | 2.61 | 2.59 | 3.28 |
| ... random top-ten chords: selection K at 48 kHz / K = 2-8 on one segment / 96 kHz (78,872, 78,921, 154,424) | 1.88 / 1.86 / 1.67 | 2.18 / 2.17 / 2.35 | 2.17 / 2.16 / 2.34 | 2.93 / 2.93 / 2.98 |
| ... fast-thrown six-key clusters (40 runs of 4000 steps, 48 and 96 kHz; 86,665) | 1.83 | 3.27 | 2.80 | 3.41 |
| Newton failures: the float chord | 0 | 1 | 0 | 0 |
| ... random chords | 0 / 0 / 0 | 3 / 5 / 5 | 0 / 0 / 0 | 0 / 0 / 0 |
| ... fast-thrown clusters (of 160,000 steps) | 0 | 4955 | 2 | 0 |
| Contact steps accepted above 5.4's tolerance (the review test's judge at the committed motion; round 3): the float chord; random chords; fast-thrown clusters | 5780; 23,145 / 24,063 / 97,282; 72,095 | none | none | none |
| ... the worst residual over 5.4's tolerance accepted: chords and single keys, at forces of at least 1% of the peak / below; fast-thrown clusters | 2.4e4 / 1.5e6; 1.5e8 (0.48 N) | at most 1.0 in every scene (counted failures: up to 7.8 in the chords, 1.1e4 in the clusters) | at most 1.0 in every scene (its 2 counted failures in the clusters: 1.00007) | at most 3.1e-3; 0.91 |
| C7 ff strike window, K = 1, 2, 3, 4, 8 (BM_SubsteppedKey/K/1) | 136, 202, 251, 287, 367 µs | 173, 244, 316, 386, 562 µs | 172, 249, 323, 385, 555 µs | |
| BM_TopChordFF/n/1, n = 1, 3, 5, 8, 10: the mean block | 423, 998, 1541, 2427, 2930 µs (110% at n = 10) | 452, 1143, 1802, 2789, 3539 µs (133%) | 451, 1151, 1822, 2819, 3614 µs (136%) | |
| ... the worst block (wall, median of the rounds' maxima) | 498, 1133, 1730, 2613, 3208 µs | 529, 1270, 1974, 3040, 3804 µs | 538, 1303, 2033, 3196, 3862 µs | |
| Idle C7 (BM_SubsteppedKey/K/0, K = 1-8); idle chord (BM_TopChordFF/0/1) | 18.0-18.4 µs; 204.7 µs | 18.0-18.3 µs; 205.6 µs | 17.3-17.7 µs; 204.5 µs | |
| Memory: arena of C7 (unison 3) at K = 2, 4, 8; the top-ten chord | 29,568, 30,144, 31,296 B; 675,584 B | the same as A | +256 B each; 677,120 B (the prototype's key objects also hold both member sets: +8.8 kB per StringKey) | |
| Output against the double build, peak-relative: C7 K = 2, C8 K = 4, A7 K = 4, C4 K = 2 (StringKey, ff then restruck at 100, 0.4 s) | 2.3e-6, 3.8e-6, 3.5e-6, 5.1e-6 | 1.2e-6, 3.9e-7, 7.9e-7, 5.1e-6 | 4.5e-8, 9.4e-8, 9.4e-8, 6.2e-8 | 0 |
| ... per band, the difference's level against the double render's in the worst octave band (12-16 kHz) | -76, -69, -59, -78 dB | -79, -85, -78, -78 dB | -112, -122, -114, -91 dB | |
| ... the ten-key chord and the M3 key (BridgeKey C7 K = 2) on the stand-in board: peak-relative; worst band | 3.1e-7, 1.1e-6; -77, -75 dB | 3.3e-7, 5.7e-7; -77, -76 dB | 4.7e-7, 6.9e-7; -78, -78 dB | |
| ... the fast-thrown clusters (round 3): step-mean contact forces, of the run's peak (of the force where it is at least 1% of the peak); the board's output, peak-relative | 4.1e-5 (7.1e-4); 1.7e-6 | 4.0e-5 (7.5e-4); 2.0e-6 | 1.7e-7 (2.3e-6); 1.9e-6 | |

  Notes. The cost of 5.4's tolerance is a second run from the solved flow: the first run starts at
  the extrapolated flow, and the law's nonlinearity needs a rerun at the solved one to meet 1e-9; A
  skips it by accepting the first run's residual, which is why it is 17-35% cheaper in the strike
  windows and 16% in the worst block. C's runs and cost are B's: strike windows and mean blocks
  within 2.2%, the worst blocks within 5% (the maxima are the noisiest figure), its idle path 3%
  cheaper (no float casts in the collapsed map); what C removes is the failures and B's extra runs
  in the fast-thrown clusters. In double the runs also polish to 1e-12 before a rerun can follow (the A6
  entry's departure); C with that rule took 3.28 runs per contact step in the float chord, as a
  double build does, so C follows the host's type there. On the stand-in board the float board's
  own rounding (227 modes) dominates the output difference in every option; on a single key, whose
  sound path is the sub-stepped strings, C is 12-38 dB closer to double than B and 31-38 dB closer
  than A (peak-relative). With C the
  float solve-cap scenes no longer reach the cap (their runs converge before the P_max-th solve),
  so the cap would need another scene to stay tested. Scratch harness: the suite's scenes, built
  against each option's sources.

  **Recommendation: C.** It is the option whose sub-stepped contacts meet 5.4's tolerance as
  written (no failure in any chord scene, 2 failing steps in 160,000 of fast-thrown clusters against
  B's 4955) and whose sub-stepped output is closest to a double build (within 1e-7 of the peak), at
  B's cost (strike windows and mean blocks within 2.2%, idle 3% less) and 256 bytes of arena per
  key. What it changes, for you to decide: CLAUDE.md's "float in the audio path" no longer holds
  for the sub-stepped keys' hammer, strings and contacts (the host and every other key stay float);
  the key assemblies' API (a sub-stepped key's parts through `fast_cluster()`, `fast_string()`,
  `fast_hammer()`); and a test scene for the solve cap. A is the cheapest, by changing what
  "converged" means for those contacts: it accepts, and does not count, residuals up to 2.4e4 times
  5.4's tolerance at forces of at least 1% of the peak in the chords and single keys, 1.5e6 times at
  contact onsets below 1e-10 N, and 1.5e8 times (0.48 N) in the fast-thrown clusters (round 3;
  this read "up to 1.2e4 times"). B keeps the contract and counts the failures. At n = 8 only A's
  worst block fits in the block: 2613 µs, 98% of the 2.667 ms block, the only option inside it there
  (B 3040 µs, 114%; C 3196 µs, 120%); at n = 10 none does (A 3208 µs, 120%). (This read "None of the
  three brings the worst block under real time at n >= 8"; the A6 verification's last round found it.
  The worst block stays a separate decision: A6 entry, Open item 1.)

- **Listen:** no renders (tests, data and docs).

### Sub-stepping verification fixes (A6): tests for the solve cap and the audit's least contact work — merged as 5e552aa

The verification of the A6 review fixes (at 9208e5a) confirmed two gaps in their tests. The code
was right, so both fixes are tests: three new cases in `test_substep_review` (6b989f5, e53304b),
each shown to fail with the defect's mutants and to pass on the branch. No DSP change, so no
benchmark; ADR-0001 and ADR-0002 are unchanged.

- **Defects:**
  1. **Fix 3's solve cap had no test.** e492d81's fix of P_max + 1 host solves has two parts: the
     predicate at the extrapolated flow in `substep_begin`, and the cap in `substep_passes`
     (`final_run = last_solve || runs >= P_max`: no run follows the P_max-th solve). With the cap
     reverted alone, or the last solve moved to P_max + 1, the whole suite passed while float steps
     took up to 6 host solves. The suite counted host solves in double, or with every key thrown at
     once, where no group reaches the P_max-th solve with runs to spare. Float does reach it: a group
     that started at a host solve, or whose flow the later solves moved, can still miss 5.4's
     tolerance there. Q8's worst block rests on the cap.
  2. **Fix 4's test only compared two key orders,** so a booking that both orders share passed: the
     groups' largest least work in place of their least, an idle group's open contacts left out, or
     the first group overwriting the host-rate contacts' least. Each can hide a contact's negative
     work. No test checked the value itself, and none combined host-rate contacts with groups.
- **Tests** (`test_substep_review`, now 8 cases):
  1. *The solve cap in float, randomized clusters* and *... restrikes and releases*, in float at
     48 and 96 kHz, 8 runs of 4000 steps each. The first is the review's randomized six-key
     cluster (seed 11). The second has the six sub-stepped keys and two at the host rate (MIDI 93,
     91) on segment 14, with a random throw, restrike in contact or sudden release every 7 steps
     (seed 3). Every step is checked against a bound that holds whatever the rounding. Each solve
     past the P_max-th follows the first run of a different group, which then runs once (fix 3's
     exception), so solves - P_max is at most the number of groups with one run. Each scene must
     also reach the cap: a P_max-th solve that leaves a group with runs to spare unaccepted.
  2. *The audit's least contact work is the least over every contact* recomputes
     `contact_actual_dissipated_min` every step. Each group's least per-sub-step work comes from its
     last run at the committed motion (0 for an idle group), and each host-rate contact's from its
     states before and after the step. The keys are E7, C7 and G7 at K = 3, 2 and 4 with G6 at the
     host rate, then the same without G6 (900 steps each). Each source must decide the least in some
     step: a running group below another (4 steps with G6, 13 without), an idle group's 0 with every
     other least positive (40, 81), and the host-rate contacts below every group (9).

| The code | Solve cap, clusters | Solve cap, restrikes | Least work, with G6 | Least work, without G6 |
| --- | --- | --- | --- | --- |
| 9208e5a | pass: 69 steps held at the cap, no breach, at most 4 solves | pass: 75 held, no breach, at most 4 | pass: worst \|audit - least\| / scale 0 | pass: 0 |
| `final_run = runs >= P_max` (the cap reverted) | fail: 45 breaches; 54 steps over P_max, at most 6 solves; none held | fail: 37; 78 over, at most 6 | pass | pass |
| `last_solve = solves >= P_max + 1` | fail: 45; 54 over, at most 5 | fail: 36; 77 over, at most 5 | pass | pass |
| `fmax` in place of `fmin` over the groups | pass | pass | fail: 1 | fail: 1 |
| an idle group not booked as 0 | pass | pass | fail: 1 | fail: 1 |
| `booked = false` (the first group overwrites the host-rate least) | pass | pass | fail: 0.071 | pass |
| fix 4 reverted (`fmin` only with host-rate contacts) | pass | pass | pass | fail: 1 (the order test fails too) |

  The bound holds whatever the rounding, so of the solve-cap checks only "the scene reaches the
  cap" depends on the platform. Built for x86_64 and run under Rosetta, the float scenes took other
  paths (1004 and 1424 failing steps against 1048 and 1364 on arm64), held 63 and 85 steps at the
  cap, breached nothing and took at most 4 solves. The least-work scenes, in double, counted the
  same on both.
  Full suite: ctest dev 348/348; pytest 542 passed, 2 skipped. At e53304b the double (346/346),
  rtsan (Homebrew clang, -DPM_WERROR=ON, 346/346), gcc-16 (-DPM_WERROR=ON, 348/348) and asan
  (ASan + UBSan, 346/346 in 926 s) jobs pass; under ASan the solve-cap cases take 21 and 38 s.
- **Open:**
  1. The bound the solve-cap tests check allows fix 3's exception, a contact first found closable
     at the P_max-th solve, and also a chain of them. A group first found closable at the solve the
     exception adds runs too, since `substep_passes` starts a closable group at any solve. So "one
     more" in `substep_last_solves()`'s comment holds per new group: each solve past P_max needs a
     different group's first run. The verification's bisection probe reached the exception in float
     (5 host solves at 2 of 3 constructed edge cases). The review entry's Open item 2 still applies:
     should such a step also count as a Newton failure? (No: accepted by your A6 review, 2026-12-08,
     decision 5; ADR-0002 6.10 and ADR-0001 section 1 say so.)
- **Listen:** no renders (tests only).

### Sub-stepping review fixes (A6): 5.4's tolerance in float, P_max host solves, the fast-thrown cluster, the audit's least contact work — merged as 5e552aa

Four defects the A6 verification confirmed at 6358b7c, each reproduced first by a test that failed
there (`test_substep_review`, new). ADR-0002 is unchanged; ADR-0001's amendment text too.

- **Defects:**
  1. **Float runs were accepted outside 5.4's tolerance.** `substep_accepted` built 5.4's rounding
     term from float's epsilon (8 eps_float Phi' x_scale) where ADR-0001 5.4, and every host-rate
     contact, uses double's in every build; ADR-0002 6.5 item 5 accepts only by 5.4's tolerance.
     At the acceptance's own motion 5900 of the suite's float chord's 8519 accepted contact steps
     missed it (C4 at K = 2: 1888 of 2095; C7 at K = 2: 670 of 883; C8 at K = 4: 401 of 706), up
     to 1.2e4 times the tolerance (1e6 for C4), and none counted. The A6 entry called this
     departure "stricter"; its reason ("with double precision there, a float chord of the top ten
     keys failed 9 steps in 400 strikes") came from also applying double's 1e-12 rule in float,
     not from 5.4's rounding term.
  2. **A Newton failure inside 9.4's T3 range:** six sub-stepped top keys (MIDI 108, 107, 105, 102,
     100, 97 at K = 3, 5, 4, 2, 8, 2; unison 3) on segment 14, felt lambda 1 s/m, thrown at 27-77
     m/s with uneven unison onsets: at one step two groups still missed after P_max runs, in 5 host
     solves. Randomized clusters of those keys at 20-100 m/s: 3 failing steps in 160,000.
  3. **P_max + 1 host solves.** A group whose contact was closable but not live when the step
     started ran only after the first host solve (the predicate needed the solved flow), so its
     P_max runs took P_max + 1 solves, against 6.10's worst case of P_max, which Q8's worst-block
     risk rests on: C8 at 96 kHz thrown at 100 m/s; 540 of the 160,000 randomized cluster steps;
     10 steps of a 960-configuration single-key sweep. It also caused (2): the late group's force
     reached the host one solve after the others' runs, and they could not follow it in the runs
     they had left.
  4. **The audit's least contact work** (`ClusterAudit::contact_actual_dissipated_min`) kept only
     the last running group's minimum when the host had no host-rate contact (a KeyChord of
     sub-stepped keys), so a group's negative work was masked by any group committed after it.
- **Fixes** (`junctions/cluster_substep.hpp`, `substep.hpp`, `cluster.hpp`; 1-3 in e492d81, 4 in
  14009a5):
  1. The rounding term is 5.4's, eps of double, in every build; float judges every run by 5.4's
     tolerance, and double's 1e-12 rule while a rerun can follow stays double's. In float the
     solved flow moves with the runs' rounding (each run's float state rounds differently), so a
     contact can stay above the tolerance after its runs: that step counts as a Newton failure, as
     6.5 item 6 says (Open, item 1). `SubstepGroup::run_contact(c)` and `SubstepString::vjudged`
     expose a run's forces and predicted motion and the flow it was last judged at, so a test
     recomputes the residual.
  2. and 3. `substep_begin` evaluates the "can close within the step" predicate at the
     extrapolated flow too, and a group whose contact can close runs before the first host solve,
     with the live ones. A group the predicate first finds closable at a later host solve starts
     there with the solves that are left: no run follows the P_max-th solve, where every group is
     judged by 5.4's tolerance (double's 1e-12 rule applies only while a rerun can follow). A step
     therefore takes at most P_max host solves and P_max runs per group. One exception remains: a
     contact first found closable at the P_max-th solve still runs, since left idle it would store
     its potential with no work booked, and the host is solved once more. It needs the last
     solve's flow to cross the predicate's bound where the earlier solves' flows did not; no sweep
     below reached it, and `substep_max_solves()` would show it. The predicate's flow-independent
     part (the rigid bodies' flows and |coeff| W_i sqrt(2E) per string term) is computed once per
     step and its per-term constants at prepare, so its second evaluation takes no square root.
  4. The least is taken over every contact of the step: the host-rate ones, each running group's
     sub-steps and an idle group's contacts with 0 (they stay open), in any order of the groups.
- **Tests** (`test_substep_review`, 5 cases, each failing at 6358b7c; the fifth in d733702):

| Test | 6358b7c | Now |
| --- | --- | --- |
| Runs accepted by 5.4's tolerance: the laws at the judged motion of every step not counted as a Newton failure (the suite's float chord; C4 and C7 at K = 2 and C8 at K = 4 in float, 20 strikes each; the chord and C8 in double) | 5900/8519, 1888/2095, 670/883 and 401/706 above it in float; none in double | none above it (worst 0.998 of the tolerance); the float chord counts 1 of 8519 steps as a Newton failure (at most 1 in 1000 allowed), double none |
| A fast-thrown cluster on one segment (T3, defect 2) | 1 failure, 5 host solves | no failure, at most 4 runs and 4 host solves, balance 1.9e-15 |
| Randomized fast-thrown clusters on one segment (that cluster struck ten times per run at 20-100 m/s, unison onsets over two host steps; 8 runs of 4000 steps at 48 and 96 kHz, in double) | 3 failing steps, 111 steps of P_max + 1 host solves | none and none, at most 4 runs and 4 solves, balance 6.9e-15 |
| Host solves per step at most P_max (C8 at 96 kHz, K = 3, four 100 m/s throws at onset phases 0-3/4) | 5 | 4 (4 runs, no failure) |
| The audit's least contact work over every group (MIDI 100 at K = 3 and 96 at K = 2, in both key orders) | the orders differ by 100% in the 19 steps where both run | equal |

  The suite's float chord test (`test_substep`) now allows rare Newton failures, at most 1 in 1000
  contact steps (measured 1 in 8519, at 2.61 runs per contact step; 1.90 before), and checks P_max
  host solves. Sweeps in double, not in the suite: the verification's randomized six-key clusters
  (40 runs of 4000 steps; the fifth case is a reduced form): 3 failing steps and 540 over P_max
  before, none and none now, balance 8.1e-15; the 960-configuration single-key sweep (MIDI
  84-108, unison 1 and 3, 0.6-100 m/s, lambda 0.1 and 1 s/m, K = 2-8, 44.1-96 kHz, four onset
  phases): 10 steps over P_max before, none now, no failure, balance 9.9e-14. The verification's
  probes (`test_substep_probes`, `test_substep_probes2`) pass, except the one that needs a failing
  step in defect 2's cluster, which now has none.
  Full suite: ctest dev 345/345; pytest 542 passed, 2 skipped. At e492d81 the double (342/342),
  rtsan (Homebrew clang, -DPM_WERROR=ON, 342/342), asan (ASan + UBSan, 342/342 in 1174 s) and
  gcc-16 (-DPM_WERROR=ON, 344/344) jobs pass; the fifth case passes in each of them too (22 s
  under ASan).
- **Benchmarks** (release, M2 Pro; 6358b7c against this branch, 5 interleaved rounds, min /
  median):

| Benchmark | 6358b7c | This branch |
| --- | --- | --- |
| BM_TopChordFF/n/1 (selected K, float), n = 1 | 420.1 / 422.6 µs | 448.8 / 456.8 µs |
| ... n = 3 | 970.1 / 981.7 µs | 1145.7 / 1157.3 µs |
| ... n = 5 | 1500.7 / 1507.8 µs (57% of the block) | 1780.4 / 1786.1 µs (67%) |
| ... n = 8 | 2357.9 / 2409.9 µs (90%) | 2754.3 / 2858.1 µs (107%) |
| ... n = 10 | 2912.7 / 2928.3 µs (110%) | 3459.4 / 3521.8 µs (132%) |
| C7 sub-stepped, ff strike window (BM_SubsteppedKey/K/1), K = 1, 2, 3, 4, 8 (median) | 137.6, 201.5, 246.0, 283.9, 355.1 µs | 172.6, 248.7, 316.4, 384.8, 550.5 µs |
| C7 sub-stepped, idle (BM_SubsteppedKey/K/0), K = 1-8 (median) | 17.87-17.97 µs | 18.02-18.44 µs |
| Host rate: BM_StringKey/1/0, /3/0, BM_BridgeKey<float>/0, BM_PianoScaleCluster<float>/230/48, BM_TopChordFF/n/0 | | within noise (-2% to +1%) |

  The float strike windows cost 8-55% more because the runs now reach 5.4's tolerance in float:
  2.61 runs per contact step in the suite's float chord against 1.90 (2.59 with the tolerance
  change alone: the predicate at the extrapolated flow and the solve cap add 0.7%). The idle path
  pays the predicate's second evaluation, 0.3-3% after its flow-independent part was cached (5-7%
  before). The worst block (A6's Open, item 1) grows by a fifth: ten top keys struck
  ff in one block now take 132% of it.

- **Open:**
  1. **Float and 5.4's tolerance (for you; moot since the double default of 2026-12-07, the float
     build keeping B; the predictor below a gated step after P1 by your A6 review, 2026-12-08,
     decision 4).** With the ADR's rule the float build reaches 5.4's
     1e-9 where it can and counts the rest as Newton failures (passive, the work checked as in
     5.4). Contact steps counted: the suite's ff chord 1 of 8519; random-velocity chords of the top
     ten keys 3 of 78,872 (selection K), 5 of 78,921 (K = 2-8 on one segment) and 5 of 154,424
     (96 kHz); the randomized fast-thrown six-key clusters 14,838 of 86,665 (17%; double none),
     with |F - Phi|/F up to 1.2e-4 at forces above 1 µN; the 960-configuration single-key sweep
     34 failures. The solved flow's float noise sets the floor: about 1e-7 m/s in those clusters,
     against 1e-13 m/s in double. Options: keep the ADR's rule (as built), or approve a float
     rounding term. The old one (eps_float on the whole compression scale) has no failures and the
     old cost, but accepts residuals far above the tolerance as converged: in the verification's
     runs up to 1.3e4 times it at forces above 1 µN (|F - Phi|/F up to 1.3e-5) and 1e6 times at a
     C4 contact onset of 2e-11 N, and up to 1.5e8 times (0.48 N) in the fast-thrown clusters,
     at 6358b7c as on this branch (round 3 above; this read "up to 1.2e4 times"). One on the
     superposed flow alone, 8 eps_float Phi' sum |coeff Y| (|v| + |vrun| + |vhat|), with double's
     1e-12 rule in float too, leaves 2 failing steps of the 160,000 cluster steps and none
     elsewhere, but accepts up to 43 times the tolerance in the suite's chord and 5.7e5 times in
     the clusters (|F - Phi|/F 8.9e-4). The first run starts from the extrapolated flow
     2 vhat_n-1 - vhat_n-2, not 6.5 item 1's predictor (the exact linear part plus the
     extrapolated contact remainder), a difference the A6 entry did not list;
     a better first run would save runs in both builds. Three options (A: float's epsilon; B: as
     built; C: the sub-stepped keys' fast side in double) are measured in the round-2 entry above.
  2. The P_max + 1 exception of fix 3 (above): say if such a step should also count as a Newton
     failure, which would make 9.4's zero-failure tests guard the bound too. (Accepted as built,
     not a failure: your A6 review, 2026-12-08, decision 5.)
- **Listen:** no new renders. Keys in double precision render a float32 output bit-identical to
  6358b7c's (C7 at K = 2 struck ff and restruck, the top-ten chord, 9600 samples each); in float
  the output moves by at most 2.8e-6 of the peak (C8 at K = 4; C7 2.4e-6, the chord 4.0e-7),
  about -111 dB.

### Top-octave sub-stepping and its selection table (ADR-0002 step A6) — merged as 5e552aa

Built on `milestone/m3` at 2400ccf. ADR-0002 section 6 as approved (Q12: the scheme of 6.2-6.6
and 6.10's amendment, now in ADR-0001 section 1; Q8: e_tol 1 dB with integer K <= 8, a
parameter; Q11: one joint Newton over all host-rate contacts, ADR-0001 5.4 unchanged; Q13: no
hammer return for sub-stepped keys). It fixes PROGRESS's "Contact aliasing" (M2), and it
measures the worst-block risk Q8 asked for, which comes back to you (Open, item 1). Your note of
this run, "you can leave the correction for the damper in": the damper's warping compensation
is untouched; for a sub-stepped string it would scale with that string's sub-step, since
`warp_compensate_port` reads the bank's step (dampers on sub-stepped keys are Open, item 3).

- **Built:**
  - `junctions/substep.hpp`, `junctions/cluster_substep.hpp`: a sub-stepped component is a
    `SubstepGroup` whose fast side is a Cluster of its own at K fs (the hammer, the strings
    unattached with their boundary flow held at the step's mean flow vhat, the contacts), so
    ADR-0001 5.4's scalar solve, retries, joint Newton and checked fallback run unchanged at step
    tau with the key's own Schur complement. Its strings sit on the host's rows as sub-stepped
    string slots (`Cluster::add_substep_string`) with the hybrid relation Z^(K), R0^(K) of 6.4,
    written through the beta port's flow X = sum M_qb,n v_n:
    Rbar = S delta/T + K_bb (u_b + T/2 v_b + T/4 delta) + (X_end - X_jumped)/T - sum_i psi_i <e_i>,
    which is 6.2's slow equation (the momentum balance turns -<F_B> - sum kappa_i <e_i> into the
    beta-flow change). The jump at each host node keeps v_n + c_n vhat continuous.
  - Idle path (6.6): per mode A_n^K in double (2x2), the jump and the beta-flow functional, about
    10 multiply-adds per mode with the flows; a rigid hammer moves in closed form. The "can close
    within the step" predicate (open since the ADR): without contact force each mode's energy is
    non-increasing, so a string's modal flow at port i stays within
    W_i (sqrt(2E) + sqrt(sum m c^2)|vhat - vhat_prev|), W_i = sqrt(sum_n w_in^2/m_n), and a contact
    whose bound d + T rate stays below zero cannot close; it is evaluated at every host solve, so
    a closure caused by another key's passes is not missed.
  - Passes (6.5): a group whose contact is live, or can close within the step at the extrapolated
    flow 2 vhat_n-1 - vhat_n-2, runs first at that flow; an idle group whose bound fails only at a
    host solve runs from the solved flow (the exact linear part) with the solves left (the review
    fixes above; at first only a live group ran first). After any run the host
    step is solved again with the runs' forces frozen (host-rate contacts re-solved by their joint
    Newton). A run is accepted if every contact meets the tolerance at the superposed motion in
    every sub-step, else it runs again from the solved flow with its forces as warm starts, at most
    4 runs and 4 host solves; the state is then superposed onto the boundary's step-mean flow (per
    mode the K-step response, per contact K compression offsets). A fallback run is committed once
    vhat has converged to 1e-12 or after its last run, counted as a Newton failure.
  - **One departure from the ADR's letter, stricter (for you to confirm; kept by your A6 review,
    2026-12-08, decision 3, and in ADR-0002 6.5 and ADR-0001 section 1 since).** In double a run is
    accepted while a rerun can follow only at 1e-12 of each force (the final run at 5.4's 1e-9):
    accepting at 1e-9 left force errors up to 1e-9 that a rerun polishes, so K = 1 rendered
    ADR-0001's step only to 2.6e-10 (9.4 asks 1e-12) and the balance reached 1.9e-9; now 2e-13 and
    6.3e-14, for about 10% more runs (2.0-2.6 per contact step). In float every run is judged by
    5.4's tolerance, as the ADR says. (Corrected by the review fixes above: this entry first listed
    a second departure, a rounding term at float's epsilon, and called it stricter; it accepted up
    to 1.2e4 times 5.4's tolerance in the float chord, 1e6 times on a single key and 1.5e8 times in
    fast-thrown clusters (verification fixes, round 3), and its stated reason came from double's
    1e-12 rule.) The audit books the superposed trajectory's dissipation (the run's, a cross term
    and the unit response's, 6.10) and the laws at the committed motion.
  - Keys: `StringKeySpec::substeps` (0 the host rate; K >= 1 sub-stepped; K = 1 is ADR-0001's step
    in other variables) for StringKey and BridgeKey; `KeyChord` (several keys, host-rate and
    sub-stepped, on one two-axis bridge with its high-band elements: the chord assembly until A5).
    Telemetry: the step-mean force and the sub-steps in contact (`SubstepGroup::mean_force`,
    `contact_substeps`). Sub-stepped keys keep the backcheck (Q13).
  - Hammer width (B7, ADR-0001 9.17): `HammerSpec::width_m`, span-averaged hammer weights, and a
    per-key column of the piano table, placeholders from 20 mm at A0 to 9 mm at C8 (C8's span must
    stay inside its first eighth: 13 mm at most). It changes every key's upper partials (C7's sixth
    mode by -1.9 dB at 1 cm, ADR-0002 Q8); no existing test moved but the restrike reference, which
    now spans its hammer port too.
  - **The selection table** (6.7): `assemblies/substep_table.hpp`, `substep_count(note, fs, e_tol,
    k_max)` over e(K), K = 1..8, per key and table rate, in the generated `substep_table_data.cpp`;
    `uv run python -m pmtools.analysis.substep_table` regenerates it (3-4 min with 6 jobs). e(K):
    the worst band (250 Hz-16 kHz, within 40 dB of the loudest) of an ff strike of the M3 key
    (BridgeKey on the stand-in, the mics) at K against K = 16 at the same rate; a key with
    e(1) <= 0.05 dB stores e(1) alone. Off-table rates keep the nearest rate's sub-step rate.
  - Bindings and scenes: `HammerSpec.width_m`, `StringKeySpec.substeps`, `pmcore.substep_count`,
    `substep_error_db`; the scene's `string_key` assembly takes `substeps`; `ladders.take` and
    `aliasing_comparison` take sub-steps and a hammer width.
- **The selection at e_tol = 1 dB** (K per key; host rate elsewhere):

| Rate | Keys | K |
| --- | --- | --- |
| 44.1 kHz | 46 | 2 for G2-A#2, F3, G3, A3, B3-E4, F#4, G4, A4, A#4, C5, C#5, A5-D6, E6-C#7; 3 for D7-G#7; 4 for A7, A#7, C8; 5 for B7 |
| 48 kHz | 48 | 2 for G2-B2, E3, F3, G3-A3, B3-E4, F#4, G4, A4-C#5, A5-C#6, E6-G#6, A#6-C#7; 3 for D7-G#7; 4 for A7, A#7, C8; 5 for B7 |
| 88.2, 96 kHz | 11 | 2 for D7-A#7 and C8; 3 for B7 |

  The ADR's design model sub-stepped 24 keys at 48 kHz; the M3 key sub-steps twice as many. Most
  are K = 2 keys whose 8-12 kHz band (about 31 dB under the loudest) is just over 1 dB low at the
  host rate: C4 has e(1) = 1.19 dB, e(2) = 0.26 dB. That band is real contact error: against a
  192 kHz render of the same key, C4's 8-12 kHz band is -1.18 dB at 48 kHz and +0.01 dB at
  K = 16. The worst key is B7, e(1) = 12.3 dB, e(4) = 1.25 dB.

- **Tests** (`test_substep`, 14 cases; `test_realtime` [substep]; `tests/python/test_substep.py`):

| Test (ADR-0002 9.4) | Result |
| --- | --- |
| K = 1 identity | Z^(1) = ADR-0001's Z to 1e-12 (C7: 1.00126 kg/s); the board velocity of C7 ff equal to ADR-0001's step within 3.9e-14 (unison 1) and 2.0e-13 (unison 3) of its peak, in double (the ADR's design: 1.2e-13) |
| Linear condensation | the slow equation above holds at the committed motion every step, idle and in contact: at most 1.8e-14 N of 15 N, K = 1, 2, 3, 5, 8 |
| Superposition, consistency | covered by the slow equation in contact (the superposed beta flow against the relation the host solved with) and the per-step balance; no separate frozen-force rerun |
| T3 matrix | 324 configurations (C6, C7, C8; unison 1-3; velocity 10, 64, 127; lambda 0.1 and 1 s/m; K = 2, 5, 8; 44.1 and 96 kHz; onset at 0, 1/4, 1/2, 3/4 of a host step): worst balance 6.3e-14, no failure, at most 4 runs; with K = 2, 4, 8 at 48 kHz, 2.0-2.6 runs per contact step, at most 3 |
| Restrikes, bursts | a burst of three strikes inside the contact and restrikes at 50 and 100 m/s, unison 1-3, K = 2 and 5 at 96 kHz: balance below 2e-14, no failure |
| Chords | a top-octave chord on its segments, a cluster of six keys (K = 2-8) on one segment, host-rate keys in contact on the sub-stepped keys' segment, the 32-row two-axis host: balance at most 4.2e-15, no failure, at most 4 runs and 4 host solves; float: the ten top keys restruck while ringing (300 strikes): since the review fixes 1 Newton failure in 8519 contact steps at 2.6 runs per contact step (this row first read "no failure, 1.9 runs per contact step": float runs were then accepted by a rounding term up to 1.2e4 times 5.4's tolerance), and BM_TopChordFF's failures counter counts such steps; the BridgeKey (stand-in, FDN) at 44.1 and 96 kHz: 8.6e-15 |
| Fallback | the fast cluster's scalar solve capped at one iteration: the failed steps are counted (group and cluster agree), the contacts' worst work is >= -1e-12 of the stored energy and the energy never rises |
| Contact pulse | against the same key at K fs: the step-mean force within 2.0e-5 (K = 2) and 2.5e-5 (K = 4) of the 106.6 N peak (the ADR: 8.8e-5); the contact lasts 105 sub-steps at K = 2, the 96 kHz contact exactly (1.094 ms), and 212 at K = 4 |
| Selection | at every table rate and e_tol 0.25-2 dB every key's K is the least with e(K) <= e_tol; the stored table matched a re-measurement of C7 and C8 at 48 kHz, too few keys to see that the review fixes left 7 top-octave rows stale (0.010-0.031 dB): regenerated at 3db8953, whose test re-measures the top octave at the four rates (round 2 above) |
| Contact aliasing | PROGRESS's M2 numbers reproduced with the point hammer (C7: +2.29 / +8.20 / -5.49 dB, contact 1.083 ms) and fixed: with K = 2 every band within 0.58 dB of the 96 kHz render; against 192 kHz, 9.93 dB at 48 kHz, 2.31 dB at K = 2, 0.70 dB at K = 4, 0.78 dB at K = 8, and the 96 kHz render 1.74 dB (the ADR's design measured 9.90, 2.28, 0.68, 0.75 and 1.70). Band levels from Welch spectra (4096-point Hann segments, 50% overlap); one Hann-windowed periodogram over the whole render gives larger errors in the top bands (round 2 above) |
| Idle path | no run and one host solve per step before the strike and once the hammer is caught |
| Block sizes | blocks of 1, 13, 64 and 512 with strikes inside blocks: identical output |
| Real time (T5) | no allocation: sub-stepped keys (idle, runs, reruns, restrikes in contact, audit) and a chord with passes |

- **Benchmarks** (release, M2 Pro; against 2400ccf in 5 interleaved rounds, min / median; new
  benchmarks in 3 runs):

| Benchmark | 2400ccf | m3/substep |
| --- | --- | --- |
| BM_StringKey/1/0 (C4, M2 key) | 9288 / 9467 ns | 9507 / 9562 ns |
| BM_StringKey/3/0 | 22.63 / 23.06 µs | 23.43 / 23.70 µs |
| BM_BridgeKey<float>/0 | 104.8 / 106.0 µs | 104.8 / 108.6 µs |
| BM_PianoScaleCluster<float>/230/48 | 15.35 / 15.44 µs | 15.52 / 15.58 µs |
| C7 key at the host rate, idle (BM_SubsteppedKey/0/0, 48 samples) | 18.12 / 18.42 µs | 18.77 / 19.24 µs |
| ... its ff strike window (0/1: strike + 192 samples) | 118.5 / 120.8 µs | 119.2 / 121.6 µs |
| C7 sub-stepped, idle (K = 1-8) | | 17.6-18.1 µs (below the host rate's) |
| C7 sub-stepped, ff strike window, K = 2, 3, 4, 8 | | 198.6, 240.6, 278.6, 363.5 µs |

  The host-rate keys are 1-4% slower (median): the per-string branches and the larger string
  slot; they take no sub-stepped work. An ff strike of a sub-stepped C7 costs 77 µs more at K = 2
  and 157 µs more at K = 4 (the ADR estimated 105-133 and 241-293 µs), at 2.2 runs per contact
  step. The review fixes above raise the float strike windows by 8-55% (their table).

  **BM_TopChordFF: the strike block** (2.667 ms; each figure is the mean over a run's alike strike
  blocks, not a per-block maximum: the maxima are in round 2 above), the n top keys (C8 down)
  struck ff at its start on the stand-in board with its high-band elements (KeyChord, no FDN, no
  other keys):

| n | Host rate | Selected K | Added | Share of the block |
| --- | --- | --- | --- | --- |
| 0 (idle) | 216 µs | 207 µs | | 8% |
| 1 | 254 µs | 416 µs | +162 µs | 16% |
| 3 | 412 µs | 992 µs | +580 µs | 37% |
| 5 | 624 µs | 1535 µs | +911 µs | 58% |
| 8 | 1128 µs | 2334 µs | +1206 µs | 88% |
| 10 | 1523 µs | 2969 µs | +1446 µs | 111% |

- **Open:**
  1. **The worst block (Q8's risk) comes back to you** (settled by accepted ADR-0003, 4.6 and 9.1,
     and your rule of 2026-12-06; the A6 review brief lists it as settled). Five top keys struck ff
     in one block add
     34% of a core for that block (the ADR estimated 36-64%), and the chord's block takes 58% with
     nothing else playing; eight take 88% and ten 111%, over real time for that block. With the
     rest of the piano (Q2: 88-99% typical) such a block overruns. Options: accept the
     overruns as rare (they need many simultaneous top-octave ff strikes); spread the cost
     (larger host blocks do not help: the cost is per contact step); a cheaper scheme for
     simultaneous strikes (fewer runs: the 1e-12 acceptance in double costs about 10%; in float,
     5.4's tolerance costs a fifth of the block, the review fixes' Open item 1); or a lower K for
     chords (a data change: e_tol per load). After the review fixes five keys take 67% of the
     block, eight 107% and ten 132%.
  2. **The selection's size** (1 dB kept, the final tolerance chosen at A5: your A6 review,
     2026-12-08, decision 6). At 1 dB the M3 key sub-steps 48 keys at 48 kHz (the ADR's design
     model: 24); most at K = 2 for an 8-12 kHz band about 31 dB down. Keeping 1 dB is your decision
     as recorded; a wider tolerance, or bands within 30 dB of the loudest, would cut the set to the
     top octave (a data change: regenerate with the tool).
  3. **Dampers on sub-stepped keys.** A group refused a string with a dashpot port: the dashpot
     couples the modes, so the per-mode collapsed map and the superposition do not apply (6.8).
     At 48 kHz the sub-stepped set includes damped keys (G2 to F6). Proposal: the per-mode loss
     for those keys (B9, which the cost work on `m3/dampers-cost` may bring from C4 up) fits the
     collapsed map, with A_n^K recomputed at control rate; the alternative is an N x N response
     (18 modes per polarization at F6, but the 96-mode cap at G2). Needed by A5. Closed by the
     entry "Dampers on sub-stepped keys" above: physical dashpots everywhere (decided 2026-12-06),
     stepped exactly by the collapsed coupled map, the N x N response in factored form.
  4. **Q13, the interface that would come back for approval:** a sub-stepped key's hammer return
     onto the case would be a second multirate interface: the hammer (fast side) against a case
     bank port at the host rate, the case port's flow held at its step mean over the K sub-steps
     and no jump (the rigid hammer has no light modal end), the case seeing the contact's
     step-mean force, solved per pass with the case on the host. Not built; sub-stepped keys keep
     the backcheck.
  5. (Closed by your A6 review, 2026-12-08, decision 1: T4 with sub-stepped keys built in its
     checks, the others accepted.) Not built from 9.4: a frozen-force rerun comparison for the
     superposition (covered above), T4 fuzz with random sub-stepped components, the sleep tests (A4)
     and the T19 dense benchmark (A8, on A5's piano). This list first left out the collapsed-map and
     real-time rows, which had no test either; they have tests since 218a499 (round 2 above).
  6. (Since the dampers' integration in ADR-0002 6.8: your A6 review, 2026-12-08, decision 2; known
     efforts since round 3.) Sub-stepped strings take no external string effort (pickup injection)
     and no host update
     (`set_string_impedance` refuses them); their Z^(K) changes only through a re-prepare. (Since
     the dampers' integration they take commits through A2's service, `stage_string_update` and
     `update_string_impedances`, whose commit recomputes the c-dependent tables and Z^(K); the
     values stay refused.)

- **Listen** (`artifacts/m3/substep/`, WAV and spectrogram PNG each; in this worktree): the M3
  key ff at 48 kHz at the host rate, at its selected K and at K = 16, for C7 (K = 2), A7 and C8
  (K = 4): `c7_ff_bridge_48k_{host,k2,k16}`, `a7_ff_bridge_48k_{host,k4,k16}`,
  `c8_ff_bridge_48k_{host,k4,k16}`; the M2 measurement's C7 (one string, point hammer) at 48 kHz
  with K = 1, 2, 4 and the 192 kHz reference: `c7_ff_m2_48k_k{1,2,4}`, `c7_ff_m2_192k_reference`.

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
  double first; its 9.1 puts P5 after G3, alongside P3-P4): built as P5a, merged as 190be64 (PR
  #4); P5's second half, 6.3's layout and kernel changes (the negated columns and plain four-slot
  padding approved on 2026-12-13 as Level 1, signed zeros only), as P5b on `m3/p5b` (its entry
  above), waiting for review.
- Done (2026-12-11): the double benchmark baseline, `bench/baseline.json`: all 210 benchmarks at
  f5390db (A6 merged), release preset, `--benchmark_min_time=0.2s --benchmark_repetitions=5`, on
  mains power. Not quiet by the protocol: the 1-minute load was 4.06 at the start and 3.51 at the
  end (your apps; you said "just run it anyways"). Run-to-run spread over the 5 repetitions
  (coefficient of variation): median 2.27%, p90 3.03%, largest 3.89% (BM_EngineStub/88), none
  above ADR-0002 7.2's 5%, so the repetition count stays 5. The file keeps Google Benchmark's
  machine context without the host name or the executable's path.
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
  form, with the no-adhesion clamp. Contacts run inside the cluster solve (ADR-0001 5.4).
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

C4 is resolved at 48 kHz. The top octave is not: its ff contact lasts about 52 samples. (M3 step
A6 sub-steps the contact: reproduced and fixed under "Top-octave sub-stepping" above.)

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
    - **Since 2026-12-22** the plugin keeps the simplified board for live playing until the full
      board, or another board you approve, runs live (ADR-0004 question 6, amended).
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
      as 80610cb. The benchmark baseline in double is committed (2026-12-11); the string kernels
      written for double (ADR-0003's P5, next by open question 26) are built as P5a, merged as
      190be64 (PR #4), its sign question decided on 2026-12-12 (its question 2), and 6.3's layout
      and kernel changes as P5b, merged as b3aa86e (PR #5). 6.3's negated
      columns change zero signs in the reference build too, so they came as their own Level-1
      step of signed zeros (P5b's question 4), approved on 2026-12-13 with plain four-slot padding
      and merged into `m3/p5b`. Open question 25 decided that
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

26. **The engine first (decided 2026-12-11).** You: "i thought we were going to start building out
    the engine sooner", then "start the engine now in this order". P5 (the SIMD layer and the
    kernels written for double) starts after A6's merge, then P3 with its own serial-against-
    parallel bit-identity check (every T21 scene at P = 1-8 against the same build's serial step,
    under TSan); the rest of P1 runs between engine steps: P1.2-P1.4 before A5 runs on the
    parallel step, P1.5 before P3's cost is measured, P1.6 before the first Level-1 step. P1.1b
    (the dd type, built on `m3/p1-1b`, not yet verified) is parked until P1.6. ADR-0003 9.1
    carries the amendment.
    - **Status:** P5 is built in two halves. P5a (the SIMD layer and the string kernels written
      for double) merged as 190be64 (PR #4). P5b (the rest of 6.3) is on `m3/p5b`, PR #5. On
      2026-12-13 you decided its thirteen questions: the negated columns and plain four-slot
      padding, a Level-1 step of signed zeros built on `m3/p5b-neg` (PR #6), are approved and
      merged into `m3/p5b` (fc5f69d); the 4-mode blocks are dropped (952ddc5); ADR-0003 6.3 is
      amended (8dbe0ab). `BM_StrikeMove/0`'s fix (P5b's question 9) landed as 50adb12, and
      `scripts/level0`'s (its question 7) as 0c8ff15 and 00164f3; you approved ADR-0003's
      wording on 2026-12-14, and P5b merged as b3aa86e (PR #5). P1.1a merged as 07938b4 (PR #3).
      P3 is next.
27. **Intel Macs (decided 2026-12-13).** You: "stop focusing on the intel mac, this work will
    never run on a non arm mac".
    - **Decided:** macOS means Apple silicon (arm64) only. CI dropped `build-test (macos-x86_64)`.
      `build-test (macos-universal)` became `build-test (macos-arm64)`, the release preset on
      macos-15. The `macos-universal` presets are gone.
    - `scripts/ci_local.sh`'s `universal` job, a universal build with every test binary run again
      under Rosetta, became `release`: the release preset with -Werror.
    - DESIGN.md's build matrix (L649) says so.
    - x86-64 stays as far as Linux needs it: CI's Linux jobs, the SSE2 and AVX2 backends, and
      ADR-0003's Q9 for Linux builds. Local verification no longer runs x86-64 code under Rosetta.
    - Kept as they are, untested on Macs: CMake's handling of a universal build's x86_64 slice
      (`cmake/PmSimdLevel.cmake`, `tests/cpp/CMakeLists.txt`) and `check_simd_guard.py`'s
      slices.
    - Moot for Macs: P5b's question 10 (its Intel Mac estimate). At the SSE2 floor only Linux
      x86-64 builds remain, where its proposal (a) holds.
    - Before this, two CI fixes were made for the Intel job: the job without Homebrew's ccache
      (e1d1bd1, now gone with the job), and P1.1a's probe judging only calls that recur in the
      same block (829f4f1). The probe fix stays, since task-wide counts are noisy on any macOS
      runner, as PR #3's arm64 failure showed.
28. **P3 with several solver clusters (decided 2026-12-14).** On 2026-12-13 you asked to start
    researching drums and winds, "since the core engine and parallel work will be used by all".
    The research is in `artifacts/research/` (gitignored), reviewed twice:
    `engine-implications.md`, `drums/drums-roadmap.md` and `winds/winds-roadmap.md`, with four
    surveys and their checks. Its one item for now was whether P3 should handle several
    independent coupled systems from the start, since a drum kit (7-12 solver clusters), wind
    voices and an organ need it. You: "to your last question: yes".
    - **Decided:** P3 keys the job descriptor, the claims and the completion counts by solver
      cluster, and allows units spanning a whole sub-block for a cluster that synchronizes with
      no other. One synthetic two-cluster scene joins P3's own check. ADR-0003 5.2 carries the
      amendment, and 9.1's P3 row names it. Nothing the piano computes changes.
    - **Waiting for M7 and M9's ADRs:** the research's other questions (drums 15, winds 16, the
      core 11). DESIGN.md's milestone order is unchanged ("keep design and order for now",
      2026-12-13).
29. **P3's plan (decided 2026-12-18).** The plan (`artifacts/m3/p3/P3-plan.md`, gitignored) has six
    sub-steps and seven questions. You: "i agree with the recommendations, but for q4 i say just
    start building out the kernels code for the common 1-4 port strings, and you can run the
    quiet machine sessions tonight".
    - **Q1:** one ADR-0003 note on the protocol, as recommended: 64-bit claim tickets, `JobCall`,
      `Executor::quiesce()`, `begin_block` with the participant count, "touches, reads
      included", and rows claimed per sample and phase under S1. It lands before P3.2's code.
      **Landed on 2026-12-19** as ADR-0003 5.2's protocol note, which also carries Q2 and
      follow-up A; 2.4 item 10, 5.1, 5.8, 7.2 and 9.1's P3 row point to it.
    - **Q2:** as recommended. Parking inside jobs is a named escape in the non-real-time wait
      policies only, and `ParkWait` lives in a small header-only target outside `core/`
      (`pools/`, a departure from 5.1's placement that the note records).
    - **Q3:** as recommended. Today's `step()` stays beside the job path as the reference until
      P1.2.
    - **Q4:** the ADR note correcting the schedule's texts (a)-(d) and (f) as recommended, but
      (e) as the alternative. A string's mode ranges are built now for the strings the fused
      kernels step (one to four ports), as kernels of their own in P3.5 (about 1,300 more
      lines, with tests and benchmarks), so every string can be split at Level 0.
      **The note landed on 2026-12-21** as ADR-0003 4.3's schedule note, with P3.4, follow-up B in it;
      2.2, 4.6, 4.8, 7.1, 9.2 and 15.4 point to it.
    - **Q5-Q6:** as recommended. P3 builds P1.2's scene library, the proxy's port and the T21
      driver, and P1.5's threaded runner. The quick check runs in the default ctest; TSan runs
      at P <= 4 in CI and at 1-8 locally before every merge.
    - **Q7:** a quiet-machine session tonight, 2026-12-18 to 19. P3 is not built yet, so it
      re-takes `bench/baseline.json` in double on the quiet machine and measures the existing
      single-threaded benchmarks behind P1.5's list. P3's threaded cost of record needs one more
      quiet session after P3.
      **Done on 2026-12-19.** The files are in `artifacts/m3/quiet-2026-12-18/` (gitignored:
      `run.sh`, `session.log`, the three passes, `analyze.py`, `focus.py`).
      - *Load.* The machine never reached the protocol's load below 2. Over the 120 minutes of
        waiting the 1-minute load stayed at 2.7-3.8, from macOS's own background work:
        `spotlightknowledged` at 84-95% of a core, `mediaanalysisd` at 40-70%, and a WebKit page.
        So the session ran anyway, at 3.48 (A) and 4.62 (A2) at their starts, against 4.2 for the
        old baseline.
      - *A*, the whole suite at 5 repetitions: 215 benchmarks, spread (CV) median 1.89%, p90 2.50%,
        max 3.79%.
      - *A2*, the same again: 1.83%, 2.27% and 3.99%. The two passes' minima agree at the median to
        x1.002, and to x0.990-1.028 between p5 and p95.
      - *B*, P1.5's single-threaded benchmarks at 10 repetitions and 0.5 s: CV median 1.45%, max
        2.67%. Minima (medians): the typical scene 32.48 us (32.59), pedal down 30.54 (30.86),
        `StringKey/1/0` 10.00 (10.22).
      - *The new baseline.* `bench/baseline.json` is now A: after P5, at 1872d14's code, 215
        benchmarks, with the host name and executable removed. It replaces aa0e92b's baseline from
        before P5; against that one, A's typical scene is x0.711. `compare.py` passes A2 against it.
      - *A quieter session* needs Spotlight's indexing paused, or the project folder added to
        Spotlight's privacy list in System Settings, which only you can do.
    - **Follow-ups A-C (decided 2026-12-19).** The plan's second review raised three. You: "yes i
      approve the follow ups".
      - (A) Question 1's ADR-0003 note also carries:
        - the claim order R8a-R8c;
        - ending a job only after its last output capture;
        - `begin_block` declared real-time safe, with its wake the one exempted call;
        - `Cluster::init()` among the calls that quiesce the executor.
      - (B) Question 4's note carries the corrected join count, 8 per sample with the board split,
        and 4(e)'s phase graph.
      - (C) P3.5's range kernels come to you as their own PR at the start of P3.5.
    - **P3.1 done on 2026-12-19** on `m3/p3` (its entry under M3, above): Leg B's tools, the scene
      library, the records and the lockstep driver. Leg B and the reference driven twice give 0
      differences, and the proxy's facts are unchanged. Its independent check found that Leg A
      recorded only the hammers' and some boards' modes every sample, so a change confined to
      another bank's modes could pass; fixed in c5b41b1 (every mode every sample). Merged into
      `main` on its own as aaa1f50 (PR #9), once CI passed (16 checks).
    - **P3.2 built on 2026-12-19** on `m3/p3` (its entry under M3, above; b5df28c, the note, to
      86f601c): the executor, `JobSlots`, the tickets and the job plan in the core; `ParkWait` in
      `pools/`; the test pool. The synthetic job keeps its serial twin's bits at P = 1-8 under
      `SpinWait` (TSan too), `ParkWait` and `SerialSync`; the three commits that change core lines
      give 0 digest differences in Leg B; the real-time checks and RealtimeSanitizer find nothing;
      every protocol mutant is caught (M6a also in CI's tsan label, as an expected failure); the M7's
      job smoke and nm check pass here with GCC 14.3.1 (CI's embedded-m7 job still to come). Its one
      check (at 15f25cb) found four code defects and three errors in the write-up, fixed in one batch
      (d7fd2fe to b8e3b6f and this entry). Merged into `main` as 90fec46 (PR #10) once CI passed
      (16 checks, after three Linux and macOS test fixes: x86's MXCSR flags, Linux's inherited
      flush-to-zero, the wrap check's coverage bound on 3 vCPUs).
    - **P3.3 built on 2026-12-20** on `m3/p3-3`, from `main` at f53a70a (its entry under M3, above;
      8cb1ff7 to this entry): each cluster's job plan, carved at `init()` and built at every
      `prepare()`; the job path, schedule S1 on rows (the driver's serial stages, row units, staged
      inputs, hooks); the assemblies' `process()` through jobs; T21's Leg A on every scene of the
      library, through the serial executors and the test pool at P = 1-8 under every policy, 0
      differences (TSan at P = 1-4 and 1-8: 0 reports); the ten commits that change core lines, 0
      scene and render differences in Leg B, the only test differences three timing-dependent
      threaded tests; the probe and RealtimeSanitizer find nothing; every mutant caught where the
      plan expects it, M18 and M19 by Leg B alone. The job path at P = 1 is 2-17% slower than the
      serial step, against the plan's "within noise": reported with its cause (the entry's open
      questions). Its adversarial rounds 1 to 3 found no defect in the job path; their findings
      in the checks and the write-up are fixed, one batch each (the entry's round sections).
      Then its PR: CI failed in five ways. One was a bit: under GCC one audit value, the least
      contact work, had another sign of zero in step() than in the job path (fixed with
      `pm::min_num`). The others were Apple clang 17's function effects, T21's coverage on 4-vCPU
      runners, the ASan build out of memory, and P6.1's fork case on the 3-vCPU macOS runner (the
      entry's "CI's first run" and "CI at 5279a3f").
      Merged into `main` as 224bb9d (PR #19) once CI passed (16 checks; plugins (macos) re-run
      once, its runner never assigned; the sanitizers job in 89 minutes on one runner, under the
      120-minute limit P3.3 set).
    - **P3.5's range kernels built on 2026-12-20** on `m3/p3-5-kernels` (their entry under M3,
      above), as follow-up C has them: their own PR at the start of P3.5. The fused kernels' range
      form (80e7169, e2f149f) and its string-level forms, StringLayout's segment units and
      ModalBank's per-bank units with the decisions and the rows (f816d43, 828f357, b117363). Every
      partition of short strings and random ones of long strings give the whole kernels' and the
      whole steps' bits (0 differences, NEON and the scalar backend here; x86-64 compile-checked, CI
      runs it); the mutants are caught (12 of the kernels, 17 of the string-level forms, the plan's
      M23 and M24 among them); Leg B finds no digest difference for each commit that changes core
      lines but in the test cases the commit extends; the whole kernels' instructions are unchanged
      in every A/B (the binaries byte-identical but for 056973d's range units and their benchmark).
      No core source calls the range form yet: P3.5 proper builds the cluster's phases on it, after
      P3.4. Its first adversarial round found three code defects (an empty first range run as a
      second first unit, untested -0 on three sum paths, a guard gap) and three in the write-up,
      fixed in one batch (694854f, 737c72c, 056973d, 724be70).
      Its second round found one code defect (in the tests) and two in the write-up, its third two
      in the code (the tests) and two in the write-up (one a nit), each fixed in one batch. Merged
      into `main` as 86f4814 (PR #18) once CI passed (16 checks; the sanitizers job after one
      re-run: its first runner, slow on every test, hit the job's 90-minute limit with no test
      failing).
    - **P3.4 built on 2026-12-21** on `m3/p3-4`, PR #27 (its entry under M3, above): a host bank's passes split
      into mode and port ranges when asked, the sub-stepped groups' begin, runs and commit as units, and
      a wired key's outputs in a unit that trails the cluster; T21's Leg A on 31 scenes, 0 differences at
      P = 1-8; every commit that changes core lines, 0 differences in Leg B; M10, M17, M20 and M21 caught.
    - **Branches and merges (decided 2026-12-19).** You had `milestone/m3` merged into `main` (PR
      #8), then: "i don't like long living feature branches". So each sub-step is a short-lived
      branch from `main` with its own PR, merged with a merge commit once CI is green; the points
      worth a look are listed in the PR, and decisions that need you are asked while the work is
      built. P3.1 went first on its own (PR #9).
30. **P6's plan (decided 2026-12-20).** The plan (`artifacts/m3/p6/P6-plan.md`, gitignored) has an
    ADR-0003 note, nine sub-steps (P6.0-P6.8) and eleven questions. You: "yes to all except: 11. i
    would rather not have to pause spotlight". So questions 1-10 are approved as recommended, every
    option the plan recommends, and question 11 with one change.
    - **Q1:** (a): P6.0-P6.5 and the exit's runs now, beside P3.3; P6.6 after P3.3 merges; P6
      closes with its sessions of record (Q11). One PR per sub-step.
    - **Q2:** (a)-(g), the seams with P3 as written: among them pool and policy switched only at
      `prepare()`, binding through `bind_executor<Wait>`, and `TimedSpin` in T21, P3's before A9.
    - **Q3:** (a): StubPiano's keys as plain sub-block units, its serial render kept beside them as
      the reference until the A5 piano.
    - **Q4:** yes, all eleven, (a)-(k). **Landed on 2026-12-20** as ADR-0003 5.2's P6 note, with
      DESIGN.md L547, L570 (T5) and L731 as approved (each Before matched the file at its line) and
      CLAUDE.md's "Audio path" line, which the plan proposed for you to apply, applied in the same
      commit on your "yes to all"; 1.4, 5.1, 5.3, 5.6, 5.8 and 9.4 point to the note.
    - **Q5:** (a)-(d) and (e)(i): the preference in a JUCE `PropertiesFile`, `PM_PIANO_THREADS`, the
      test mode `PM_PIANO_TEST_POOL`; a count is a ceiling the stall detector and the adaptive cap
      may lower.
    - **Q6:** the plugin and pmcore as described, and (a): `pmrender --threads` in P6, default 1
      until A7.
    - **Q7:** (a): the plugin's `prepare` touches its code and constant pages; the tests count
      faults from the first instance.
    - **Q8:** (a) and (b): `realtime-normal` for `plugins-rtsan` on Linux, and (b)'s CI privilege
      change, a Linux job's `SCHED_FIFO` smoke through `sudo prlimit`.
    - **Q9:** (a), (b) and (c): the validators in `offline:2` and `offline:3` with the report
      checker, one pluginval pass in `realtime:2`, and pluginval on Linux.
    - **Q10:** (a): a private interval as the workers' initial state and after a null workgroup; the
      extra arm at A9.
    - **Q11:** (b) stands as recommended, since your exception is about (a)'s Spotlight pause:
      provisional values, every firing reported, re-tuned from the sessions and at A9 in Live, never
      changing the bits. (a) changed: the two unattended sessions keep their schedule (the pools'
      own night after P6.3, about 7.5 hours; S1's claiming, about +1.5 hours, in P3's session after
      P3.6) but run with Spotlight left on: mains power, apps closed, no workflow running, and no
      load-below-2 gate. Each number of record carries its 1-minute load and its spread over more
      interleaved rounds (minimum and median, with the rounds' range): numbers at the machine's
      normal overnight idle, not quiet. Build trees may sit in a folder whose name ends in
      `.noindex`, which Spotlight does not index (a local measure; no Spotlight setting changed; its
      effect measured in the session). ADR-0003 7.5 records the change.
    - **A follow-up note (approved 2026-12-20).** After P6.0 merged, you approved a second
      ADR-0003 note ("yes"): 5.6 and risk 17 point to P6.0's target (11.0, 5a48ae3), and 7.5 gives
      P3's own session after P3.6 question 11's conditions (Spotlight left on, no load-below-2
      gate, each number with its load and spread).
    - **P6.1 built on 2026-12-21** on `m3/p6-1` (its entry under M3, above; 37afb15 to this entry):
      the block pool in `pools/` (`BlockPool<Wait, Holds>`, `OfflinePool`) with its platform parts
      (the thread classes, the topology, the fork guard) and two tools, on synthetic jobs. The serial
      twin's bits hold through both pools at every P they run, with workers absent, late, resting,
      parked early, stopped or dead; the one core change is a comment. Its tests found one defect in
      the pool, fixed (9f4e5ab, for review); W1-W6 are caught; `ci_local.sh`'s dev, release, asan,
      tsan, rtsan, gcc and lint jobs pass. Its one check (at c30f697) found two code defects, both
      fixed with a test that fails first: the rest rule sat out every other block in back-to-back
      blocks shorter than 100 us (`rest_min` now 10 us, afea784), and the facts' two slots met at the
      seq's wrap (latent; 9f75574); and six write-up findings, fixed (7d00ba5, 979e867). Then its PR:
      CI's first run failed three of the pool's cases on CI's runners, none by a bit (on Linux the rest
      rule holds by the pool's measure, not always by the kernel's, now stated in block_pool.hpp and
      reported by the Linux tests; on the 3-vCPU macOS runner a race of the hold points with the 2 ms
      spin cap), fixed in 44208bc. Merged into `main` as a14b247 (PR #20) once CI passed (16 checks,
      the sanitizers job in 80 minutes on a slow runner).
    - **Your answers after P6.1's CI (2026-12-21).** You: "yes I'll take your recommendations", on
      the two questions then open. The rest rule is made exact on Linux in P6.2, not in P6.1 (P6.1's
      open question "Linux: when does a worker sleep?"; the P6 plan's P6.2 lists it). CI's ASan job
      is split across two runners now, as its own PR (its entry under M3, above).
    - **P6.2 built on 2026-12-21** on `m3/p6-2` (its entry under M3, above; 700512e to this entry): the
      real-time pool with its worker classes, the timed spin, the process's budget and the block's
      records, on synthetic jobs, and the exact rest rule on Linux (the futex itself, after a 4 us
      poll). The serial twin's bits hold at every P from 1 to 8, with a worker's class failed or
      pending, workers left out by the budget, absent or resting, and the cap lowered. Its one check
      found 17 things, all confirmed, none a wrong bit, a race or a hang, fixed in one batch (6afd9a9).
      Merged into `main` as a991f3b (PR #23).
    - **ADR-0003's line on the park on Linux (2026-12-21).** Asked whether 5.2's P6 note should take the
      line in P6.2's open questions, you: "i approve adding it". It is the note's last bullet.
    - **P6.3 built on 2026-12-21 and 22** on `m3/p6-3` (its entry under M3, above; 3ddb780 to this
      entry): the real-time pool's workgroups on macOS, JUCE-free. A private interval, which one worker
      drives with each block's own times (VST3); a ring that takes the host's workgroups from the audio
      thread to the workers and never frees one there (AU, Standalone); and each worker's one
      membership, changed outside its region. The serial twin's bits hold at every P from 1 to 8 with
      the membership moving. Its one check found ten things, one of them a code defect that could have
      ended a host's process, provoked only by hand; a second round on the fixes found none in the
      code. Merged into `main` as 33628ff (PR #28).
    - **ADR-0003's two lines after P6.3 (2026-12-22).** Asked whether the workers should go back to the
      pool's private interval when the host's ring gives up, and whether 5.2's P6 note should say that
      any thread may join a workgroup, you: "i approve both". They are the note's last two bullets, and
      the first is built on `m3/p6-3-fallback` (P6.3's entry, "After the merge").
    - **On to the end of P3 and P6 (2026-12-22).** Asked whether both sessions should carry on to the end
      of P3 and P6, coming back to you only for decisions and to pick a night for the measurements, or
      stop after each step as before, you: "have them carry on to the end of P3 and P6". So P6.4, P6.5,
      P6.7 and P6.8 follow, one PR each, merged once CI is green; P6.6 goes to the session that builds P3.
    - **P6.4 built on 2026-12-22** on `m3/p6-4` (its entry under M3, above; 223d439 to this entry): the
      engine's facade opens one block of an executor per `process()`. The front end gives a ceiling or an exact
      number of participants, and under a ceiling the instrument says how many the block needs. StubPiano's keys
      are the first job of an instrument, with the serial render's bits at every P from 1 to 8. Its one check,
      two reviewers, found no defect in the code and 17 holes in the tests, all closed. PR #31.

---

## What M3 needed from this review — answered on 2026-12-01

- Open questions 2 and 10-12, and ADR-0001 9.5 and 9.6: see "M3 Piano v0" at the top.

## What M4 needs (recorded now)

- The tuning system from open question 1:
  - temperaments with a chosen tonic, Scala .scl/.kbm, and MTS-ESP
  - per-instrument tuning for piano keys, unison strings and drum heads
  - tune-by-partial stretch, and compensation for the bridge's effect on pitch
  - all of it through the existing tension-for-target-partial solve at control rate
