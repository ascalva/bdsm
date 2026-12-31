# ADR-0004: The full modal board (M3)

- Status: accepted (2026-12-07). Proposed on 2026-12-07, and revised the same day after a joint
  review with ADR-0003 and the physics roadmap (10 issues here, all fixed; 13.7), after that
  review's second round (9 issues here, all fixed; 13.8), after its third (8 issues here, 2
  major and 6 minor, all fixed; 13.9) and after its fourth (4 issues here, all minor, two of
  them one issue; all fixed; 13.10). The third round's revision also corrects the board
  kernel's bandwidth mechanism (6.10: at 48 kHz on one cluster it is not bound by bandwidth)
  and records the precision study's report, whose recommendation was a double audio path
  (1.4); the fourth's adds that in double the per-string scene's working set sits at one
  cluster's L2, where the double kernel's factors, measured on the kernel alone, may not hold
  (1.4, 6.10). A second check of the fourth round's fixes found 2 more here (both minor), both
  fixed (13.11): the gate's reference in a double build keeps compensated sums for A (5.3,
  Q3), and working sets and the L2 are given in MiB, weights and bandwidths in decimal MB and
  GB/s. A third check of those fixes found 1 more here (minor), fixed (13.12): the strings'
  stream (765 KiB), the participants' shares and the L1 (128 KiB) are binary sizes, now in KiB,
  KB being decimal here, as in 3's and 6.7's tables. Then, on 2026-12-07, you approved it,
  "approve adr-0004": every question, Q1-Q10, as recommended, which accepted the ADR and
  everything it does not ask (section 12; 1.3). The same day you accepted ADR-0003, on which
  this ADR depends (its Q12), and decided the audio path's precision, "the whole path in
  double" (PROGRESS.md open question 23; ADR-0003 carries its DESIGN.md text); this ADR
  records that decision (1.1, 1.4, 5.3, Q3's answer). At acceptance DESIGN.md took section 12's
  text on top of ADR-0003's (`milestone/m3` at 2b95c0a): L221-L223, L515, L537 and the M3 row
  (L590 here, L591 there), whose ADR-0003 scope and T21 stay; L224 already read as section 12
  words it (13.13). A check of the acceptance then found 2 issues here (both minor), both fixed
  (13.14): the acceptance had reworded the bodies of Q1, Q3, Q8 and Q10, though section 12 says
  each question keeps its text as asked; they read as you approved them again, and their answers
  say what was settled. 13.13's list of the places the acceptance changed now names risk 3, which
  it had left out. A second check of the acceptance found 3 more here (all minor), all fixed
  (13.15): Q3's answer now points to its own costs, which come before it; 13.14 now says
  DESIGN.md has 744 lines, not 745; and section 12 and 13.13 now say that the physics roadmap's
  revision 13 also records the precision decision. Q8's glue line waits for the core ADR's
  static anchor, now drafted as ADR-0005 (branch `adr/0005`, proposed), which needs your
  approval of its own before that work starts (Q8). Nothing here is built. It carries out
  ADR-0002 question 6 as you decided it on 2026-12-06. (Built since 2026-12-23: the generator of the
  board's tables, their reader in the engine, and the treble gate; PROGRESS.md.)
- Date: 2026-12-07; accepted 2026-12-07; question 6 amended 2026-12-22 (the simplified board
  stays for live playing) and 2026-12-23 (ADR-0012's live board joins it; notes in 1.1, 1.2, 2,
  4.6, 5.3, 6.10, 10, 11 and 12); question 10 amended 2026-12-23 (the modes above 16 kHz are exact
  at rest); question 8 built 2026-12-23, with the foot's width and the bridge pins (4.6); what the
  stiffer plate changes is in 4.7
- Amended on 2026-12-23 by ADR-0014 and ADR-0016: dated notes in 6.8 (a wood morph) and 6.10
  (dampers and the host's matrix). What they describe is not built yet.
- Amended on 2026-12-24 by ADR-0010 (computed boards; not built yet): dated notes in 3.2, 4.6 and
  section 12's question 5.
- Scope: the board's modes up to 0.45 fs (plate theory, counts, truncation, wet modes); the
  bridge and the ports through which the strings load the board; the bilinear rule's warping
  at the board's and the strings' sides of that junction; the mics' weights; the board's
  arithmetic (one Level-0 form, four Level-1 forms) and its place in ADR-0003's schedules; the
  cost at 32, 176 and 468 host rows; what leaves today's high band, and when; the closed lid's
  options; DESIGN.md's text.
- Why: your decision of 2026-12-06 on ADR-0002 question 6: "the board's full modal set up to
  the top of the audio band replaces the high-band elements and the FDN (built in A1, I6 and
  their wiring), for accuracy, with no statistical stand-in" (ADR-0002 section 11), under your
  standing rule of the same day: the physically accurate model whatever it costs, then the
  effort goes into making it fast.
- Why a separate ADR: the design was drafted as a proposed section 15 of ADR-0003, with its
  question 12; that draft was never inserted, and ADR-0003's own section 15 and question 12
  are now the physics roadmap's requirements. It changes the instrument's model (the bridge,
  the ports, the plate theory, the mics, the warping at the string-board junction) and rests
  on physics evidence; ADR-0003 is the parallel engine every model runs on. Apart, each is
  reviewed and answered on its own:
  ADR-0003 was accepted when its own remaining question (its question 12, the physics
  roadmap's requirements) was answered on 2026-12-07, without waiting for this ADR. This ADR
  depends on ADR-0003: the board's work items, schedules and synchronizations are ADR-0003's
  (its 4.2 and 4.3), its arithmetic follows ADR-0003 2.1's levels and the accuracy gate of your
  answer to ADR-0003 Q1, and its costs use ADR-0003's scenes, model and measurement protocol
  (its 3.5 and P1). The ADRs the physics roadmap proposes are named here by topic (the air
  ADR, the output-path ADR, the strings ADR, the core ADR on modes driven away from their
  poles), not by number; the core ADR is now drafted as ADR-0005 (branch `adr/0005`,
  proposed), and Q8's answer names it so.
- Source of truth: docs/DESIGN.md ("Piano assembly", "Performance budget and real-time rules",
  "Tools", "Milestones"), ADR-0001 and ADR-0002 as accepted, and ADR-0003 as accepted on
  2026-12-07, with your answers to its questions 1-12. References to ADR-0003 are to its text
  as merged into `milestone/m3` at 2b95c0a, which records those answers, the accuracy gate (its
  2.1, with its measurement rule, accepted with it, and its reference: for double results the
  double-double build, or compensated sums for a change that only re-associates sums), the
  precision decision (its 2.1 and section 3), its section 15 (the physics roadmap's
  requirements: its requirement 9 as revised in the joint review's fourth round and in that
  round's second check, its requirement 7's working sets in MiB and the strings' stream in
  KiB) and its DESIGN.md text (its 9.4, applied there). Its sections keep the numbers they had
  at 4301e46, which this ADR cited before the acceptance (and daa7bf7 and 76c4d61 before
  that), two of them retitled (1.4 and 15.4), and every section cited here was read again at
  2b95c0a.
- Base: branch `adr/0004` from `milestone/m3` at 86e8d14. The studies used 431827c (the first
  draft) and a238fb3 (the revision and both bridge studies); `core/`, `bench/`, `bindings/` and
  `tools/` are identical in 431827c, a238fb3 and 86e8d14 (`git diff`; the commits between them
  changed only DESIGN.md, PROGRESS.md and ADR-0002). Every DESIGN.md, PROGRESS.md and code
  reference below was checked against 86e8d14, and again against `milestone/m3` at 0e3cfa9,
  which merged the dampers' cleanup (1440b96) while this ADR was written: DESIGN.md is unchanged
  there, and every line and identifier cited still holds. Each program ran in a scratch export
  (`git archive`); nothing in the repository changed. For the acceptance `milestone/m3` was
  merged in at 2b95c0a, with no conflict: from 0e3cfa9 to 2b95c0a only CLAUDE.md, DESIGN.md,
  PROGRESS.md and ADR-0003 changed (ADR-0003 accepted with its DESIGN.md text, and the
  precision decision), so every identifier cited holds. DESIGN.md's lines are cited as at
  86e8d14 and 0e3cfa9, before section 12's text; at 2b95c0a, before it too, every one reads the
  same except L224, which already names ADR-0004 (ADR-0003 9.4), and the M3 row, L590 here,
  which is L591 there (ADR-0003's T21 above it).
- Evidence: in `artifacts/m3-parallel/full-board/` (gitignored, so local to the machine that
  ran it), cited by subfolder:
  - `study/`: the first draft's study (`src/`, `py/`, `out/`, renders at the top level);
  - `check/`: the independent check of that draft (round 1: 1 blocker, 6 major, 11 minor);
  - `revise/`: the revision (`src/`, `py/`, `out/`; start with `INDEX.txt`);
  - `bridge/physics/`: the explicit-bridge study; `bridge/cost/`: the landing-point cost study
    (each with an `INDEX.txt`);
  - `finish/`: numbers the third version derived from the two bridge studies, no new
    measurement (`finish/py/derive.py`, `finish/out/derived.txt`);
  - `check2/`: the independent check of the third version (round 2: 1 major, 15 minor);
  - `fix2/`: the fourth version's answers: a Mindlin convergence table, C8 rendered again at 48
    and 96 kHz, the weak-coupling predictions recomputed, the glue line's partial-composite
    estimate, the FDN's band phases (`fix2/INDEX.txt`);
  - `check3/`: the independent check of the fourth version (round 3: 3 major, 2 minor);
  - `fix3/`: the fifth version's answers: the string-board coupling solved exactly as the engine
    discretizes it, C8 rendered with the strings' warp compensation at 48 and 96 kHz, the
    analysis's own fit bias, the Mindlin renders and the per-key comparison on the corrected
    modes (`fix3/INDEX.txt`);
  - `check4/`: the independent check of the fifth version (round 4: 4 minor; `FINAL_CHECK.json`,
    `py/`, `out/`), whose computations this ADR quotes where it applies them;
  - `adr0004/`: this ADR's derived numbers, no new measurement (`py/derive_adr0004.py`, run as
    `python3 -I` from the repository root; `out/derived_adr0004.txt`): L0 at 176 and 468 rows,
    the board's warping at 44.1, 48 and 96 kHz, bound A's C8 third partial.
  The air's effect on the board comes from the physics roadmap's acoustics research
  (`artifacts/physics-roadmap/acoustics/`). The joint review's third round derived its numbers
  in `artifacts/m3-parallel/joint-r3/` (`jr3_numbers.txt`: the strings' top kept modes on
  every key, `radiate` at Mindlin's counts, the board kernel's traffic against one cluster's
  L2; nothing measured) and quotes the precision study (`artifacts/precision/`:
  `precision-report.md`, `FINAL_CHECK.json`, `check2/out/l2bw.txt`, what one cluster's L2
  delivers). Its fourth round measured nothing either; it quotes two more of that study's files,
  `cost/board/out/memory_fd.txt` (the working set in float and double) and
  `fix1/out/board/board_tables.txt` (A in double by sub-block sizing, with and without a
  string-like stream). Paths below are relative to
  `artifacts/m3-parallel/full-board/` unless they start with `artifacts/`. Every number is
  measured (where and how is stated), derived in the text or in the files named, or labelled an
  estimate. Anything taken from memory says so.
- Machine: the M2 Pro of PROGRESS.md: 8 performance cores in two clusters of 4 (16 MiB of L2 per
  cluster), 4 efficiency cores, 32 GB. Apple clang 21,
  `-O3 -DNDEBUG -ffp-contract=off -fno-exceptions -fno-rtti`. At 48 kHz a sample is 20.83 µs
  ("a period"), a 128-sample block 2.667 ms.
- **Units.** Binary sizes are written KiB (2^10 bytes) and MiB (2^20 bytes); KB, MB and GB are
  decimal. A working set and each part of one are binary, as the evidence files count them
  ("MB = 2^20 bytes": `bridge/cost/out/memory.txt`, `finish/out/derived.txt` 3.,
  `artifacts/precision/cost/board/out/memory_fd.txt`): in MiB, and in KiB for the strings'
  stream, 765 KiB per sample in float (ADR-0003 6.1: 19,584 padded slots × 40 bytes = 783,360
  bytes, `artifacts/m3-parallel/simd/results/padding.txt`, which prints it as "765 KB"; 0.75
  MiB in the working sets), and for a participant's share (6.2, 6.6). The caches are binary
  too: one cluster's L2 is 16 MiB (16,777,216 bytes, `hw.perflevel0.l2cachesize`) and a
  performance core's L1 128 KiB (131,072 bytes, `hw.perflevel0.l1dcachesize`). Weights per
  sample (3's table), the bytes the board streams per sample or per pass (6.7's first table),
  the bytes copied per sample (7), stored tables and bandwidths are decimal, in KB, MB, GB and
  GB/s (`finish/out/derived.txt` 8.; `artifacts/precision/fix1/out/board/board_tables.txt`:
  "6335 KiB = 6.5 MB"). DESIGN.md L537's "1 MB" is DESIGN's own text.
- **Load.** Other agents built and benchmarked throughout. The revision's runs saw a 1-minute
  load of 7.6 to 50, the cost study's 10.6 to 30 (its 32-port kernel ran 20-25% slower than the
  study's at load 4.4-6.8), the physics study's 7 to 38; `fix2/`, `fix3/` and `check4/` ran
  reference computations and renders, no timings, at 3.3-18. Each output file prints its own
  load or its `INDEX.txt` gives it. Rounds were interleaved; timings are min / median of the
  round means unless stated. Correctness results (bits, hashes, audits) do not depend on load.
  Every multi-participant number needs ADR-0003 P1's quiet machine to confirm.
- **Reviews.** Four independent checks (section 13): round 1, 18 issues (1 blocker, 6 major,
  11 minor); round 2, 16 (1 major, 15 minor); round 3, 5 (3 major, 2 minor) and one open
  round-2 issue; round 4, 4 minor, every earlier issue resolved. All are fixed or answered with
  evidence. Making the design a standalone ADR also corrected what 13.6 lists: the warping
  approval's scope, Level 1 under your accuracy gate, the offline-rendering wording, and the
  stale note on the physics roadmap. A joint review of this ADR with ADR-0003 and the physics
  roadmap then found 10 issues here (4 major, 6 minor), all fixed (13.7); its second round 9
  (1 major, 8 minor; 13.8), its third 8 (2 major, 6 minor; 13.9) and its fourth 4 (all minor,
  two of them one issue; 13.10), all fixed; a second check of the fourth round's fixes 2 (both
  minor; 13.11), both fixed, and a third check 1 (minor; 13.12), fixed. 13.13 records the
  acceptance, 13.14 its check (2 issues, both minor, both fixed) and 13.15 a second check of it
  (3 issues, all minor, all fixed).

Nothing here changes the port or junction contract or a contact law. Three things change how
the model is discretized or computed, so they are questions, as CLAUDE.md asks: the warping
compensation of the board's port and mic weights (Q10) and of the strings' coupling weights
(Q9), which change how the string-board junction is discretized, and the board's Level-1 forms
(Q3), which change how its sums are computed. You approved all three on 2026-12-07. The core
ADR's static anchor, which Q8 needs, changes the mode discretization too; it is ADR-0005's to
ask (drafted on branch `adr/0005`), not this ADR's.

Notation: ADR-0001's, ADR-0002's and ADR-0003's. $H$ is the number of host rows: 32 today (16
segments × 2 axes), 176 with one port pair per key and 468 with one per string. $R$ = 378.9 kg/s
is the stand-in's point resistance $4M/n$ (section 2). $x_n = \pi f_n/f_s$. A **form** is one way
of computing the board's per-sample pass: L0, A, B, B' or O (section 5). Bounds **A** and **B**
of the glue line (4.6) are not forms A and B; each is named in full where both appear. "Qn" is
question n of section 12; ADR-0003's questions are written "ADR-0003 Qn".

---

## 1. Summary

### 1.1 What is decided

- **The replacement** (your decision of 2026-12-06, ADR-0002 Q6). "The board's full modal set
  up to the top of the audio band" replaces the 32 high-band elements and the FDN, for
  accuracy, with no statistical stand-in; DESIGN.md L223-L224 say so, L223 writing the band's
  top as 0.45 fs. At 44.1 and 48 kHz that is 19.8 and 21.6 kHz, the top of the audio band; at
  96 kHz it is 43.2 kHz, above it, so whether every mode to 0.45 fs is kept there was Q5's
  question, not part of the decision (approved: it is). This ADR asked how to carry the
  replacement out, never whether.
- **Accuracy first** (your standing rule). The physically accurate model whatever it costs,
  then the effort goes into making it fast. Where every option idealizes, this ADR names what
  each idealizes and recommends the most accurate; no choice is put as accuracy against cost.
- **Offline and live** (your decision on PROGRESS open question 22, 2026-12-06). What does not
  change while playing is computed offline (the board's tables); what reacts to the player runs
  live, the body's coupling at the bridge included. Performance stays a priority: the reactive
  parts are built to run in real time, and the optimization work goes on alongside the physics,
  never deferred. A part that does not fit in real time yet renders offline (bdsmrender) while
  that work continues. Nothing is simplified upfront. **Amended 2026-12-23:** ADR-0012 adds an
  approximation beside it, made for live playing.
- **Level 1** (your answer of 2026-12-07 to ADR-0003 Q1: "as long as we are not sacrificing
  accuracy I'm fine"). Level 0, bit-identical to today's serial step, is the default. A Level-1
  change (the same equations, rounded differently) lands one at a time, made in the serial step
  too, with the golden digests re-baselined once, and only if it passes the accuracy gate: before
  it lands it is shown to be at least as accurate as the computation it replaces, against a
  higher-precision reference (the double build for float results; a double-double or
  compensated-sum build for double results) on the scenes that exercise it, contact scenes
  included. A change that fails does not land and comes back to you.
- **The warping compensation** (your approval of 2026-12-06) covers the dampers only (DESIGN.md
  L213; PROGRESS.md). Carrying it to the board's port and mic weights (Q10) and to the strings'
  coupling weights (Q9) was asked here, each on its own, and you approved both on 2026-12-07.
- **Double precision** (your decision of 2026-12-07, PROGRESS.md open question 23). Your
  question of that day, whether switching to double would help, was answered by the precision
  study (`artifacts/precision/precision-report.md`): it recommended a double audio path, the
  board's port weights included, with kernels written for double. You decided it the same day:
  "the whole path in double". ADR-0003 carries the DESIGN.md text. The audio path is double;
  this ADR's costs, measured in the float build, scale by the precision report's and ADR-0003
  section 3's factors until ADR-0003's P1 re-measures them in double (1.4); and for double
  results the accuracy gate's reference is the double-double build, or compensated sums for a
  change that only re-associates sums, as ADR-0003 2.1 says (5.3). It changed none of this
  ADR's questions.
- **Your approval** (2026-12-07): "approve adr-0004", Q1-Q10 as recommended (1.3; section 12
  records each answer). With it everything 1.2 proposes is decided; Q8's glue line also waits
  for ADR-0005, the core ADR, which needs your approval of its own (Q8).

### 1.2 What this ADR proposes (approved 2026-12-07)

Every question below was approved on 2026-12-07 as recommended (1.3, section 12). On the
stand-in, measured in the engine where it could run and by reference computations elsewhere
(sections 3-7):

- **The modes (Q2, Q5).** Up to 0.45 fs the stand-in (a Kirchhoff plate) has 3150, 3433 and
  6898 modes at 44.1, 48 and 96 kHz; 3496-3545 at 48 kHz with an explicit bridge. Kirchhoff holds
  to about 1 kHz on this board: with the Wood Handbook's shear moduli, Mindlin's modes sit 5%
  lower from 1 kHz and 33-38% lower at 12-20 kHz, 1.2-3.9 times as dense above 1.5 kHz. Q2
  proposes Mindlin modes (8021, 9265 and 34 763 at the three rates). Q5 keeps every mode to
  0.45 fs at every rate, 96 kHz included (43.2 kHz there, above the audio band), plus the
  omitted modes' residual compliance, which cuts the cap's pitch error about tenfold (from up
  to 0.36 cents at a bare-board landing point). Q2 and Q5 together need a 96 kHz Mindlin table
  (34 763 modes) whose dense solve needs about 75-109 GB, more than this 32 GB machine has:
  carrying them out needs a solver that never forms the dense matrices (not built),
  Craig-Bampton on the glue line, or a larger machine (6.8). **Amended 2026-12-24** (approved by
  the owner that day, with ADR-0010's question 3): a computed board's modes end at 21.6 kHz at
  every sample rate, so one table serves them all and the 96 kHz table is not needed. No string
  has a partial above 16 kHz, and what the modes above 21.6 kHz give at rest is in the residual
  compliance. At 96 kHz the treble gate then passes more closely than at 48.
- **The bridge and its ports (Q1, Q8).** An explicit Timoshenko maple bridge, not the board, sets
  what a treble string sees above about 1 kHz: 0.16-0.24 (glue-line bound B) to 0.21-0.34
  (bound A) of $1/R$ at the landing points from 1 to 20 kHz, 4.8-6.2 (B) or 3.1-4.7 (A) times
  below the bare board's landing point. Keys decorrelate along the bridge from about
  250-500 Hz, so 16 segments, which give their 3-33 strings one velocity, fail there; a unison's
  strings move together. Q1 proposes the explicit bridge with one port pair per string (468 host
  rows) in M3; Q8 computes the glue line with the board's membrane instead of bracketing it.
  The membrane's in-plane modes hold the bridge's foot quasi-statically, so Q8, approved for M3,
  brings the physics roadmap's core ADR (modes driven away from their poles, its static anchor)
  into M3 before them: that ADR is ADR-0005, now drafted on branch `adr/0005`; it changes the
  protected mode discretization and needs your approval of its own before the glue line's work
  (Q8).
- **Warping (Q10, Q9).** Pole-matched modes keep $\cos^2x$ of their continuous conductance at
  resonance: 0.70, 0.75 and 0.93 at 8 kHz and 0.18, 0.25 and 0.75 at 16 kHz at 44.1, 48 and
  96 kHz (measured), so without compensation the treble rings longer and depends on the rate
  (C8's second partial 0.77, 0.73 and 0.60 s, against 0.61, 0.60 and 0.58 s compensated). Q10
  scales the board's port and mic weights. The strings' side loses $(\sin x/x)^2$ of each
  partial's board loss (at 48 kHz 10% at 8.6 kHz, 23% at 13.5 kHz); Q9 scales the strings'
  coupling weights by $x/\sin x$. Neither costs anything at run time.
- **The mics (Q4).** Energy-weighted over every mode, the far-field weights hold within 0.6 dB up
  to 2.5 kHz and are 1.3-18.4 dB low above, at the mics' 2.5 m; Q4 proposes near-field weights.
- **The arithmetic (Q3).** L0 is built and bit-identical to today's serial step in the
  closed-loop engine at 1-8 participants. A, B, B' and O are faster Level-1 forms; all five are
  thread-count invariant. Q3: L0 first, then the Level-1 forms one at a time where their
  measured gain holds, each landing only if it passes the accuracy gate, which is ADR-0003
  2.1's (5.3 adds what each form must also be measured on).
- **What goes, and when (Q6, Q7).** The elements and the FDN leave the board's path when the
  modal path lands; their code stays as a test reference until the modal path passes T3, T5, T9
  and a treble gate on the board's own loss (Q6). **Amended 2026-12-22:** the simplified board is
  not removed then; it stays in the plugin for live playing (section 12, Q6). DESIGN.md L537's
  1 MB working set becomes a reported number (Q7).
- **Real time.** With per-string ports the piano does not run in real time on the M2 Pro at
  48 kHz yet (1.4). It renders offline in bdsmrender while the optimization work on it goes on,
  not deferred; the coupling at the bridge reacts to the player and is built to run live.
  **Amended 2026-12-23:** ADR-0012 adds the live board, which is meant to run in real time; its
  test 9 decides.
- **Not here.** The closed lid's design goes to the air ADR and the output path's final form to
  the output-path ADR, both proposed by the physics roadmap (section 9, Q4).

### 1.3 Decisions for you (answered 2026-12-07)

You answered on 2026-12-07, "approve adr-0004": every question approved as recommended. Section
12 records each answer beside the question as asked.

| Q | What it asks | Recommendation | Answer (2026-12-07) |
| --- | --- | --- | --- |
| Q1 | The explicit bridge in the M3 stand-in, each string on its own port pair at its landing point (468 rows), the horizontal port the cap's own motion | Approve | Approved |
| Q2 | Mindlin (thick-plate) modes for the stand-in's full set in M3 | Approve | Approved |
| Q3 | L0 first; then A, B, B' and O one at a time where their measured gain holds, each landing only if it passes the accuracy gate | Approve | Approved |
| Q4 | Near-field mic weights at plan time | Approve | Approved |
| Q5 | Every mode to 0.45 fs at every rate, 96 kHz included, plus the residual compliance | Approve | Approved; amended 2026-12-24: a computed board's modes end at 21.6 kHz at every rate, and the residual compliance begins there |
| Q6 | The old path kept only as a test reference until the modal path passes T3, T5, T9 and the treble gate at 44.1 and 48 kHz; its removal does not wait for the 96 kHz tables | Approve | Approved; amended 2026-12-22: the simplified board stays for live playing (section 12, Q6) |
| Q7 | DESIGN.md L537's working set reported per scene and rate, not a limit on the model | Approve | Approved; L537 amended at acceptance |
| Q8 | The glue line computed with the board's membrane in M3; until then both bounds rendered and reported. It brings the core ADR's static anchor into M3 first, for its own approval | Approve | Approved. The core ADR is ADR-0005, drafted on branch `adr/0005` (proposed); the glue line's work waits for your approval of it. (Accepted 2026-12-07; the glue line is built since 2026-12-23, 4.6) |
| Q9 | The strings' coupling weights scaled by $x_n/\sin x_n$ | Approve | Approved |
| Q10 | The board's port weights scaled by $1/\cos x_n$, its mic weights by $x_n/\sin x_n$ (acceleration) and $1/\cos x_n$ (velocity) | Approve | Approved; amended 2026-12-23: the modes above 16 kHz exact at rest instead (section 12, Q10) |

Settled by your decisions, not asked: the replacement itself, the elements and the FDN leaving
the board's path, and offline rendering of what does not fit in real time yet while its
optimization goes on.

### 1.4 Cost at 1 and 4 participants

Per sample at 48 kHz, the board alone and ADR-0003's typical scene (which has no output path);
L0 first, then the Level-1 forms. Measured on a loaded machine (load 7.9-30) unless labelled an
estimate; every multi-participant number waits for ADR-0003 P1's quiet machine. Every time is
the float build's, measured before your decision of 2026-12-07 for a double audio path; the
last bullet gives the factors by which they scale until P1 re-measures them in double.
Sources: 6.2, 6.3 and 6.5 at 32 rows, 6.10 at 468, `adr0004/out/derived_adr0004.txt` (1.) for
L0 at 468.

| Per sample, 48 kHz | L0 (Level 0): 1 / 4 participants | Level-1 forms: 1 / 4 participants |
| --- | --- | --- |
| Board alone, 32 rows (today's segments), 3433 modes; medians (6.2's minima: L0 13.5 / 5.9, A 13.3 / 4.7, B 12.3 / 4.3 µs) | 14.6 µs plus `radiate`'s 8.3 / 6.0 µs (29% of the period), `radiate` on a trailing participant | A 13.3 / 5.0 µs (24%); B 12.7 / 4.4 µs (21%); mics included |
| Typical scene, 32 rows; at 4 participants 6.5's estimate on ADR-0003's S1 measurement (ADR-0003's S2 model gives 13.4-17.1 µs with L0, 64-82%, and 10.9-15.1 µs with A or B, 52-73%; its section 10) | about 43 µs with `radiate` (207%) / 14.1-14.8 µs (68-71%; S1), `radiate` trailing | A 34.5 / 12.1-12.8 µs; B 33.6 / 11.6-12.3 µs (56-61%; S1) |
| Board alone, per string (468 rows), 3433 modes | not measured: up to about 396 / 108 µs (estimate, twice A's time) | A 197.8 / 53.8 µs; B' 165.0 / 45.1; O 230.7 / 49.4; B about 192 / 54-56 (estimate) |
| Typical scene, per string | about 451 µs (21.6 periods) / 123-127 µs (5.9-6.1 periods), estimates | A and O 245-277 / 64.5-72.7 µs (3.1-3.5 periods; the host solve at its p50, 66.1-74.3 µs with its mean), estimates from measured parts |
| The residual compliance (Q5), per string | 27-53 / 9-18 µs (11-22 with the host strips' mean) | the same |

- No form runs the per-string piano in real time on the M2 Pro at 48 kHz. Its board's weights
  are 6.5 MB per sample: real time would need them at 311 GB/s for one pass and 620 GB/s for
  L0's two (5.2), against the 262-272 GB/s one cluster's L2 delivers to 4 participants and
  511-519 GB/s both clusters' deliver to 8 (`artifacts/precision/check2/out/l2bw.txt`). At
  48 kHz on one cluster the measured kernel is not bound by that bandwidth: A moved 121-129 GB/s
  on 4 participants, about half of it, so its time is its arithmetic and its synchronizations.
  Bandwidth binds beyond one cluster's L2 (the 8700-mode proxy; in double also 96 kHz), and
  L0's second pass is where it could bind first (6.10). A pedal ramp's host update takes
  7.75 ms per 0.667 ms tick at 4 participants. Offline it renders at about 22 times real time
  single-threaded with L0 (an estimate) and 12-13 times with A or O, while the optimization
  work goes on, not deferred; the coupling at the bridge is built to run live.
  **Amended 2026-12-28:** that holds for the ports themselves. Since ADR-0021 every string
  plays live at its own place all the same: 176 points stand for the ports, in blocks of 32
  samples, without the motion along the strings.
- The accurate counts cost more: with Mindlin's count per string the board alone takes, at 4
  participants, up to about 325 µs with L0 (an estimate) and about 147-198 µs with A, B' and O
  (the 8700-mode proxy scaled to 9264 modes); at 96 kHz per string, with every mode to 0.45 fs
  (Q5; 6898 modes on the Kirchhoff count), up to about 216 µs with L0 (an estimate) and 84.0 (O)
  and 108.2 µs (A) at 4 participants (8.1-10.4 periods of 10.42 µs) (6.6, 6.10).
- **Precision: decided, the whole path in double** (your decision of 2026-12-07, PROGRESS.md
  open question 23; ADR-0003 carries the DESIGN.md text). Every cost in this ADR was measured in
  the float build, the audio path before that decision; until ADR-0003's P1 re-measures them in
  double, they scale by the precision report's factors, below, and by ADR-0003 section 3's. The
  precision study (`artifacts/precision/precision-report.md`) had recommended a double audio
  path with kernels written for double. On this ADR's per-string board kernel it timed A only,
  a Level-1 form, and the kernel alone, with a string-like stream at most: double costs
  2.05-2.13 times float's time on 4 participants at 48 kHz (2.05-2.08 with L1-sized
  sub-blocks; 2.10 with the string-like
  stream, without the host matrix) and 1.59-1.89 times on 8, depending on the sub-block sizing
  (1.59-1.62 sized for float's bytes, 1.87-1.89 L1-sized; neither is tuned for double); where
  double's weights (26-33 MB per string at 96 kHz or with the 8700-mode proxy) leave one
  cluster's L2, 3.0-3.3 times on that cluster's 4 cores and 1.7-1.9 times on 8 participants
  (its 1 and 2.3; `artifacts/precision/fix1/out/board/board_tables.txt`). The whole per-string
  scene was not timed in double, and at 48 kHz its working set sits at one cluster's L2: about
  16.0 MiB on the bare stand-in and up to 16.5 MiB with the bridge's table (the board 12.9 MiB
  bare and 13.3 MiB with bound A's table, the host matrix 1.7 MiB, double in both builds, the
  strings 1.5 MiB), against that L2's 16 MiB
  (`artifacts/precision/cost/board/out/memory_fd.txt`). So "not bound by bandwidth" at 48 kHz
  (6.10) is the kernel's finding; the whole double scene may cost up to the beyond-L2
  3.0-3.3 times on one cluster, which ADR-0003 P1 measures on its quiet machine (12, open
  items). L0, the default, was not timed in double (`artifacts/precision/FINAL_CHECK.json`,
  issue 1); it streams the weights twice per sample, 26 MB per string in double, at least
  about 95-99 µs of one cluster's L2 traffic per sample if they stay in that L2 (6.10). The
  rest of a scene grows as ADR-0003's section 3 gives (the typical scene 2.06-2.10
  times as a recompile, 1.69-1.70 with string kernels written for double). By the study's own
  estimates with A's board (its 2.3, composed on its own measurements, so not 6.5's figures),
  the typical scene at 4 participants goes from 56% of the period to 102% on 32 rows (88% with
  those string kernels) and from 314% to 607% per string (593%; the kernel's time added to the
  rest of the scene's, so with the caveat above). The decision changes these
  sizes and, for double results, the accuracy gate's reference: the double-double build, or
  compensated sums for a change that only re-associates sums (ADR-0003 2.1; 5.3). It changed
  no question here.

### 1.5 What this ADR amends (applied at acceptance)

| Text | Amendment | Question | At acceptance (2026-12-07) |
| --- | --- | --- | --- |
| DESIGN.md L221, L222 | Each string on its own port pair at its landing point on an explicit bridge; 468 host rows, their updates split by rows; with Q9 the strings' coupling compensated | Q1, Q9 | Applied |
| DESIGN.md L223 | Coupled "to the strings at their landing points"; Mindlin modes; compensated port and mic weights; the residual compliance; near-field mic weights | Q1, Q2, Q4, Q5, Q10 | Applied |
| DESIGN.md L224 | "the design and its cost are in ADR-0003" becomes "in ADR-0004" | — | Already in DESIGN.md: ADR-0003's acceptance applied the same text (its 9.4) |
| DESIGN.md L515, L537, L590 | The FEM board's elements; the working set as a reported number; M3's bridge | Q1, Q2, Q7, Q8 | Applied; L590 is L591 at 2b95c0a, and the M3 row keeps ADR-0003's scope and T21 (section 12) |
| ADR-0003's notation and its 4.8, only if ADR-0003 Q12 is answered "amend later" | $H$ a plan quantity; at large $H$ the tick's host updates split by rows (Level 0), longer than their tick only offline | Q1 | Lapsed: ADR-0003 Q12 was accepted, so ADR-0003 makes both changes itself |

ADR-0003's text: per-string ports (Q1) need two changes there, $H$ a plan quantity (its
notation) and the tick's host updates split by rows at large $H$ (its 4.8). ADR-0003's Q12 makes
both (its 1.4, last row, and 15.4). You accepted ADR-0003 Q12 on 2026-12-07, so this ADR amends
no ADR-0003 text, and Q1, approved, makes those changes M3 work; the route for the other answer
("keep this ADR to M3's needs and amend it later"), in which approving Q1 would have made that
amendment, no longer applies (ADR-0003 1.4, last row). ADR-0003 section 8 already
leaves DESIGN.md L537 to Q7. L533's values come from A8 (ADR-0003 section 8, its Q4 as
approved), with 6.5's and 6.10's numbers as inputs, and L590's "tested in Live" is read as
ADR-0003 9.2's A9 reads it (6.5).

Section 12 gives the DESIGN.md text, which DESIGN.md took at acceptance (13.13).

---

## 2. Context

- **Today (ADR-0002 Q6, as accepted; wired in 2c11197).** The board bank holds the stand-in's
  227 modes up to $f_N$ = 1.5 kHz. Everything above $f_N$ is statistical:
  - 32 Kelvin-Voigt elements on the 32 segment ports ($R_v = 4M/n$ = 378.9 kg/s,
    $R_h = R_v/\kappa_{hb}$, $k_c = 2\pi f_NR$, $m_c$ sized at the warped 16 kHz) absorb the
    strings' high-frequency power;
  - their drive, high-passed at $f_N$, runs a one-way 32-line FDN (total delay $nf_s$,
    $T_{60} = 2.2/(\eta f)$), whose two taps are scaled to the board's radiation at $f_N$
    (`high_band_mic_gain`) and added at the two mics.
- **Your decision (2026-12-06; recorded in 802c02e).** ADR-0002 §11 question 6: "the board's
  full modal set up to the top of the audio band replaces the high-band elements and the FDN
  (built in A1, I6 and their wiring), for accuracy, with no statistical stand-in; the design and
  its cost go into ADR-0003". DESIGN.md L223 now keeps "every mode up to the top of the audio
  band (0.45 fs; a few thousand at 48 kHz, as many as the board's modal density gives), each
  coupled to the bridge segments and radiating to the mics", and L224 says "the high band keeps
  the board's real spatial coupling". (802c02e's message cites "L222, L224"; at 86e8d14 the two
  amended lines are L223 and L224.) At 44.1 and 48 kHz, 0.45 fs (19.8 and 21.6 kHz) is the top
  of the audio band; at 96 kHz it is 43.2 kHz, so keeping every mode to 0.45 fs there goes
  beyond the decision's words and was asked (Q5, approved). This ADR designs that replacement;
  its questions asked only how to carry it out, never whether. ADR-0002 section 11 and
  DESIGN.md L224 sent the design to ADR-0003; it is here instead (the header says why), and
  L224's pointer now names this ADR (ADR-0003's acceptance applied it; 1.5).
- **Your decision on the accurate model and real time (2026-12-06; PROGRESS open question 22,
  ffc80d7 and 86e8d14).** Whatever does not change while playing is computed offline (the
  body's tables); whatever reacts to the player runs live, the body's coupling at the bridge
  included. Performance stays a priority: the live, reactive parts are built to run in real
  time, and the optimization work (the parallel engine, SIMD, kernels, exact algebraic
  reductions) goes on alongside the physics, never deferred. The accurate model is not
  simplified to fit; a part that does not fit in real time yet renders offline (bdsmrender) while
  that work continues. What to optimize or leave out is decided once the whole system is built,
  from measurements and listening. 4.6 applies this to the strings' ports. **Amended
  2026-12-23:** ADR-0012 adds an approximation beside it, made for live playing.
- **The rules it follows.**
  - Yours: the physically accurate model whatever it costs, then the effort goes into making it
    fast. Where every option is an idealization, this ADR says so, names what each one
    idealizes and recommends the most accurate, with its cost.
  - ADR-0003 2.1-2.3 with your answer of 2026-12-07 to ADR-0003 Q1: Level 0 is bit-identical to
    today's serial step and is the default; Level 1 is the same equations rounded differently.
    A Level-1 change lands one at a time, made in the serial step too, with the golden digests
    re-baselined once, and only if it passes the accuracy gate: shown, before it lands, to be at
    least as accurate as the computation it replaces, against a higher-precision reference (the
    double build for float results; a double-double or compensated-sum build for double
    results, compensated sums only for a change that only re-associates sums: ADR-0003 2.1 and
    7.3, and 5.3 here) on the scenes that exercise it, contact scenes included. A change that
    fails does not land and comes back to you. Nothing may depend on the thread count or on
    timing. Since your decision of 2026-12-07 the audio path is double, so the reference for
    its results is the double-double build, or compensated sums for a change that only
    re-associates sums.
  - Your approval of 2026-12-06 of the warping compensation (port weights scaled to undo the
    bilinear rule's loss of conductance) covers the dampers' ports only (DESIGN.md L213;
    PROGRESS.md, "The warping compensation (above): confirmed by the user on 2026-12-06"). This
    ADR asked the same rule for the board's port and mic weights (Q10) and for the strings'
    coupling weights (Q9), each needing its own yes (4.2); you gave both on 2026-12-07.
- **Your note (2026-12-06).** With the lid closed the sound bounces inside, which makes many
  quickly decaying reflections. Section 9 gives the lid's options; its design belongs to the air
  ADR.
- **What was run.**
  - The engine wherever it could: `TwoAxisBridge` and `BridgeKey` on a `BoardDescription`
    holding the stand-in's modes up to just below 0.45 fs, with the elements and the FDN off.
    `invalid_board_field` already accepts such modes, so no core change was needed for that.
  - The candidate kernels inside the engine: a study-only hook in a scratch copy of
    `ModalBank` (`revise/src/apply_hook.py`) replaces its generic path (the board's) by the
    kernels of section 5, so they run in `BridgeKey` and in a wired cluster, closed loop, and under
    the energy audit.
  - Reference computations: continuous admittances, the landing-point references, Mindlin
    plates, the omitted modes' residual, the near-field Rayleigh integral.
  - The bridge (`bridge/physics/`): an explicit bridge added to the stand-in in a Rayleigh-Ritz
    model, the port weights at every string's landing point on both axes, and the engine run with
    them. The ports' cost (`bridge/cost/`): the board kernel, the host system and the control-tick
    updates at 176 and 468 rows, and their place in ADR-0003's schedules.
  - The air's effect on the board's modes comes from the acoustics research for the physics
    roadmap (`artifacts/physics-roadmap/acoustics/`), not from new runs.
  - For the second check (`fix2/`): the Mindlin coupled table at 1.25 times the cap, C8 rendered
    again at 48 and 96 kHz through the physics study's driver, and its analysis scripts re-run with
    the tables' own weights; no new code in the engine.
  - For the third check (`fix3/`): the coupled string and board solved exactly, continuous and as
    the engine discretizes them (`fix3/py/dcmodel.py`); C8 rendered at 48 and 96 kHz with the
    physics study's driver plus one study-only option, the strings' coupling weights scaled for the
    warp (`fix3/src/mk_sc.cpp`; with the option off it reproduced `fix2/`'s C8 render on B at
    48 kHz bit for bit); the analysis's own bias measured on synthetic decays; the Mindlin
    renders and the per-key comparison re-projected on the corrected modes. No change in the
    engine.
  - The fourth check (`check4/`) re-ran `fix3/`'s analyses and one C8 render, and computed the
    numbers this ADR quotes from it (Schur positivity with every string mode to 0.45 fs, the fit
    bias at each render's analysis band, the per-key level extremes under both projections, the
    board's modes above the strings' cap). `adr0004/` derives this ADR's new numbers from the
    files above; nothing new ran.


---

## 3. The modes to 0.45 fs

**Counts on the stand-in as it is** (Kirchhoff plate, ribs smeared; the C++ generator through
`bdsmcore.board_standin`; `study/out/modes_summary.json`, reproduced by `check/out/counts.txt`):

| Sample rate | Cap 0.45 fs | Modes | $nf_\text{cap}$ | ≤ 1.5 kHz | 1.5-3 | 3-6 | 6-12 | 12-16 | 16-20 | > 20 kHz | Port weights (float, 32 ports) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 44.1 kHz | 19.845 kHz | 3150 | 3209 | 227 | 235 | 477 | 955 | 642 | 614 | — | 403 KB |
| 48 kHz | 21.6 kHz | 3433 | 3493 | 227 | 235 | 477 | 955 | 642 | 638 | 259 | 439 KB |
| 96 kHz | 43.2 kHz | 6898 | 6987 | 227 | 235 | 477 | 955 | 642 | 638 | 3724 | 883 KB |

- Today each mode has 32 port weights (16 vertical, 16 rocking: the segment ports) and two
  weights per mic. With Q1's per-string ports it has 468 (234 strings, two axes): 6.5-6.7 MB
  of float weights per sample at 48 kHz (3433-3545 modes) instead of 439 KB
  (`finish/out/derived.txt`, 7. and 8.). The highest indices are $(i, j)$ = (72, 54) at 48 kHz.
- With the explicit bridge the coupled table has 3496 (bound B) or 3545 (bound A) modes below
  21.6 kHz instead of 3433, +2-3% (4.6).
- The rigid-lever rocking weights ($s_r\ell\,\hat h\cdot\nabla\phi$, ADR-0002 4.2) grow with
  the wavenumber: the mean of $w_h^2/m$ against $w_v^2/m$ over the 16 segments is 0.45 below
  1.5 kHz, 3.9 at 3-6 kHz and 16 at 16-20 kHz (the bass levers dominate this mean). With the
  bridge the horizontal port is the cap's own motion instead (4.6).
- Generation and its control-rate cost: 6.8.
- **The strings' cap, an idealization the top band depends on.** The strings keep modes only
  below min(16 kHz, 0.45 fs), at most 96 per polarization (DESIGN.md L199; `string_modes.hpp`:
  `max_freq_hz = 16000`, `max_modes = 96`). No string partial therefore reaches the board's modes
  above 16 kHz: 897 of the 3433 Kirchhoff modes at 48 kHz (26%) and 3655 of Mindlin's 9265
  (39%); at 96 kHz 4362 of 6898 (63%) and about 29 000 of 34 763 (84%)
  (`check4/out/derived4.txt`, 4.). Those modes still matter through their stiffness-like tails
  below them, the residual (3.3), the strike's transient and the radiation, not through
  resonance with partials; the 96 kHz Mindlin tables (6.8) are mostly for them. On the strings
  study's key table (`artifacts/physics-roadmap/strings/scripts/piano_keys.py`, the engine's
  default table), the kept top modes are 3.5-13.8 kHz on the 22 keys A0-F#2, where the 96-mode
  cap binds (the physics roadmap's i2, `artifacts/physics-roadmap/fix-r4/i2_string_cap.py`:
  A0's top kept mode 3.46 kHz, F#2's 13.82 kHz), and 12.0-16.0 kHz on the 66 keys from G2 up,
  where the 16 kHz cap binds: 15.8-15.9 kHz at G2 and G#2, 13.8-16.0 kHz for MIDI 45-96,
  12.0-16.0 kHz for MIDI 97-107 and 13.5 kHz at C8 (every key:
  `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §1; `fix3/out/string_comp_schur.txt`, which
  this section cited before, samples eight keys). Under your accuracy rule the accurate model
  carries the strings' partials to 0.45 fs as well; that question belongs to the strings (the
  strings ADR the physics roadmap proposes), not to this ADR, and is listed open (section 12);
  the physics roadmap asks it now, for that ADR, as its Q5(d).

### 3.1 Plate theory: Kirchhoff and Mindlin

Hard simple support keeps the Navier form for an orthotropic Mindlin (thick) plate: each
$(i, j)$ is one 3×3 generalized eigenproblem in $(w, \psi_x, \psi_y)$, with $D_x, D_y, D_{12},
D_{66}$, the transverse shear $\kappa^2G_{xz}h$ and $\kappa^2G_{yz}h$ and the rotary inertia
$\rho h^3/12$. The shear correction is $\kappa^2 = 5/6$, the usual value (from memory); with
$\pi^2/12$ the counts to 20 kHz change by about 1% (8204 smeared, 16 087 + 859 bare;
`mindlin_rev.txt`). The lowest root is the flexural branch; the other two are thickness-shear
branches (one dominated by $\psi_y$, one by $\psi_x$).

- **Shear moduli, sourced.** USDA Forest Products Laboratory, *Wood Handbook*, FPL-GTR-282
  (2021), chapter 5, Table 5-1, Sitka spruce at about 12% moisture: $G_{LT}/E_L$ = 0.061 and
  $G_{RT}/E_L$ = 0.003 (https://research.fs.usda.gov/download/treesearch/62244.pdf). A soundboard
  is quarter-sawn, so $x$ = L, $y$ = R and the thickness is T: $G_{xz} = G_{LT}$ and
  $G_{yz} = G_{RT}$, the rolling shear. With the stand-in's $E_L$ = 11 GPa: 0.671 GPa and 33 MPa.
  The same tables give $E_R/E_L$ = 0.078, $G_{LR}/E_L$ = 0.064 and $\mu_{LR}$ = 0.372 (Table 5-2);
  the stand-in uses 0.073, 0.064 and 0.37. The study's values, taken from memory, were these.
- **Two bounds** (`revise/py/mindlin_rev.py`, `revise/out/mindlin_rev.txt`, `.json`):
  - *smeared*: the stand-in's ribs smeared into $D_y$ and $\rho h$, its crown, plus the ribs'
    own shear area and second moment on the $y$ axis;
  - *bare*: the 9 mm plate between ribs, no ribs, no crown: the waves in the rib bays.
- **Complete grids:** $i, j \le$ 1100. The largest indices holding a mode below 43.2 kHz are
  (189, 213) smeared and (168, 496) bare. (The study's 23 927 and 34 348 modes at 43.2 kHz were
  cut by a pre-filter; the check found it.) The Kirchhoff limit reproduces the stand-in's
  frequencies to $4.4\cdot10^{-16}$ (study).

| Band [kHz] | 0-0.5 | 0.5-1 | 1-1.5 | 1.5-2 | 2-3 | 3-4 | 4-6 | 6-8 | 8-10 | 10-12 | 12-16 | 16-20 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| median $f_\text{Mindlin}/f_\text{Kirchhoff}$, smeared | 0.986 | 0.965 | 0.938 | 0.924 | 0.894 | 0.865 | 0.823 | 0.776 | 0.740 | 0.699 | 0.667 | 0.621 |
| modal density, Mindlin / Kirchhoff, smeared | 1.04 | 1.09 | 1.15 | 1.19 | 1.34 | 1.45 | 1.69 | 2.05 | 2.34 | 2.65 | 3.19 | 3.93 |
| median $f_\text{Mindlin}/f_\text{Kirchhoff}$, bare | 0.983 | 0.941 | 0.906 | 0.877 | 0.840 | 0.798 | 0.750 | 0.703 | 0.659 | 0.632 | 0.590 | 0.553 |
| modal density, Mindlin (all branches) / Kirchhoff, bare | 1.04 | 1.19 | 1.29 | 1.35 | 1.56 | 1.82 | 2.19 | 2.65 | 3.15 | 3.64 | 4.49 | 6.25 |

- **Where Kirchhoff stops.** It puts the modes too high: the median Mindlin/Kirchhoff ratio
  falls below 0.95 at about 1.0 kHz and below 0.90 at about 2.5 kHz on the smeared plate (0.6
  and 1.4 kHz on the bare plate), to 0.62-0.67 at 12-20 kHz (0.55-0.59 bare): Mindlin's modes
  sit 5-38% below Kirchhoff's (up to 45% bare). Kirchhoff's modal density is 1.2-3.9 times low
  above 1.5 kHz (1.35-6.3 times bare).
- **Shear.** The Kirchhoff bending speed reaches the shear speed at 13.7 kHz along the grain and
  5.6 kHz across it (smeared); 15.7 and 2.9 kHz on the bare plate, where the rolling shear sets
  it. The $\psi_y$ thickness-shear branch cuts on at 32.0 kHz (smeared) and 15.5 kHz (bare); the
  $\psi_x$ branch at 61-70 kHz.
- **Coincidence with air** (343 m/s): Kirchhoff 1.62 kHz along the grain and 1.90 kHz across
  (smeared); Mindlin 1.73 and 2.34 kHz. On the bare plate along the grain 1.42 (Kirchhoff) and
  1.49 kHz (Mindlin). Across the grain Kirchhoff gives 5.26 kHz, but in Mindlin the bending speed
  tends to the rolling-shear speed, 253 m/s, below the speed of sound: the waves across the grain
  between ribs never reach coincidence (none found up to 40 kHz).
- **Rib bays (corrected).** The ribs run across the grain and are spaced along it, so the bay's
  half-wave lies along the grain, in the plate's own $D_x$ (the check's correction of the
  study's across-grain formula). Half a bending wavelength equals the rib spacing at 0.81-0.92,
  1.26-1.44 and 1.82-2.07 kHz for 15, 12 and 10 cm (Kirchhoff, bare plate and with the ribs'
  mass), 0.90, 1.38 and 1.94 kHz in Mindlin: about 0.8-2 kHz. Above that the waves between ribs
  dominate, which no smeared model represents: the bare bound.
- **Rocking.** In Mindlin kinematics the cross-section's normal rotates less than the slope: the
  median $|\psi_y|/|\partial w/\partial y|$ falls from 0.98 below 0.5 kHz to 0.29 at 16-20 kHz
  (smeared; `study/out/mindlin.json`). With the explicit bridge (4.6) neither enters alone:
  the bridge's twist follows the cross-bridge slope (its rigid foot stays on the surface), its
  foot's in-plane motion follows the normal's rotation, $-(h/2)\psi$, in Mindlin (the slope in
  Kirchhoff), and the horizontal port is the cap's motion that the coupled table computes.
  Mindlin's weaker tie leaves the landing-point conductance with the bridge 20-70% above
  Kirchhoff's from 4 to 20 kHz (`bridge/physics/out/mindlin_summary.txt`; a table on a 1.25 times
  larger basis gives the same medians within 1%, `fix2/out/mindlin_summary125.txt`).
- **Both theories are idealizations of a board** (smeared ribs, simple supports, the stand-in's
  geometry, the bridge as 4.6 models it). Mindlin removes one of them, the thin-plate
  kinematics. Q2, approved, makes the stand-in's full set Mindlin modes in M3; 6.6 and
  6.10 give the cost.

### 3.2 Counts and the bounds for M10

| Cap | Kirchhoff (the stand-in today) | Mindlin, ribs smeared (flexural + shear + edge shear) | Mindlin, bare plate (flexural + shear + edge shear) |
| --- | --- | --- | --- |
| 1.5 kHz | 227 | 249 + 0 + 0 | 391 + 0 + 0 |
| 19.845 kHz (0.45 × 44.1 kHz) | 3150 | 8021 + 0 + 0 | 15 715 + 804 + 40 = 16 559 |
| 20 kHz | 3174 | 8120 + 0 + 0 | 15 936 + 842 + 41 = 16 819 |
| 21.6 kHz (0.45 × 48 kHz) | 3433 | 9265 + 0 + 0 | 18 232 + 1204 + 49 = 19 485 |
| 43.2 kHz (0.45 × 96 kHz) | 6898 | 32 312 + 2329 + 122 = 34 763 | 65 247 + 9019 + 132 = 74 398 |

"Edge shear": pure thickness-shear modes on the grid's edge, $j = 0$ ($w = 0$,
$\psi_y = \sin k_xx$), which hard simple support admits; `mindlin_rev.py`'s grid ($i, j \ge 1$)
left them out and the check found them (`check2/out/mindlin_count_independent.txt`). The
physics study's basis (`bp_model.mindlin_basis`) includes them: 34 763 at 43.2 kHz on the smeared
plate; a separate count gives the bare plate's 40, 41, 49 and 132 (`fix2/out/derived2.txt`, 5.).
No $i = 0$ mode falls below 43.2 kHz. The cost runs of 6.6-6.7 used the counts without
them, 0.2-0.4% fewer; the cost is linear in the count.

Shortest flexural wavelength among the modes just below each cap (`mindlin_rev.txt`):

| Band | smeared | bare |
| --- | --- | --- |
| 19-20 kHz | 28.5 mm | 12.6 mm |
| 20.6-21.6 kHz | 26.5 mm | 11.6 mm |
| 42.2-43.2 kHz | 13.6 mm | 5.9 mm |

(The study's 34 mm was the edge of the stand-in's own (i, j) grid, not a wavelength.)

- **A measured reference.** On an upright's board of 0.91 × 1.39 m (1.27 m²) Ege, Boutillon and
  Rébillat measured a modal density tending to about 0.06 modes per Hz
  (https://ar5iv.arxiv.org/html/1212.2323; also X. Boutillon and K. Ege, J. Sound Vib. 332
  (2013), https://ar5iv.arxiv.org/html/1305.3057, cited by the acoustics research), against the
  stand-in's 0.16 on 3.05 m². Per unit area the two are close: 0.047 and 0.053 modes per Hz and
  m², 1.1 times (`fix2/out/derived2.txt`, 1.); the totals differ by the areas. The comparison
  says nothing about a grand's count beyond its area. The bounds above are the stand-in's physics
  with and without thick-plate and inter-rib effects, not a prediction of a real board; M10's FEM
  decides.
- **In-plane modes.** Neither bound counts the board's membrane (in-plane) modes, which a flat
  plate leaves uncoupled from its bending and which the bridge's foot couples (4.6; a real
  board's crown couples them too). Weyl's count
  with the stand-in's own moduli and density, ribs left out, gives about 2800 below 19.845 kHz,
  3400 below 21.6 kHz and 13 500 below 43.2 kHz (an estimate; `finish/out/derived.txt`, 4.).
  Q8, approved, brings them into the table in M3, after the core ADR's static anchor
  (ADR-0005, which needs your approval of its own).

**What the bounds mean for M10's FEM tables.**

1. DESIGN.md L515's Kirchhoff elements (Morley or Argyris) hold on this board only to about
   1 kHz (5% in frequency). A modal band to 0.45 fs needs Reissner-Mindlin shells with
   orthotropic transverse shear ($G_{LT}$, $G_{RT}$) and rotary inertia that keep their membrane
   degrees of freedom, or layered or 3D solid elements.
2. Ribs and bridge as explicit bodies: the ribs set the waves from about 0.8-2 kHz; the bridge
   sets the driving point and the rocking (4.6: solids or offset Timoshenko beams, at most
   5-8 mm along it and 3-4 elements through its height), and a meshed foot carries its 28 mm width,
   which the explicit-bridge stand-in reduces to a line (4.6).
3. Mesh: 6-10 elements per shortest wavelength at 20 kHz is 1.3-4.8 mm, about $1.3\cdot10^5$
   to $1.9\cdot10^6$ elements on the stand-in's 3.05 m² (estimate). For 96 kHz's 43.2 kHz cap:
   0.6-2.3 mm, up to about $9\cdot10^6$ elements (estimate).
4. Eigensolves of 8 100-16 800 bending modes to 20 kHz, 34 800-74 400 to 43.2 kHz, in
   shift-invert chunks (offline), plus the in-plane modes.
5. The tables carry each string's cap motion, vertical and along $\hat h$, from the FEM's own
   displacement (4.6); the mics' weights from the near-field Rayleigh integral at the mics or
   the output-path ADR's transfers (4.4); the wet modes' mass and radiation loss (3.4); and
   per-mode loss from the strain-energy split.

**Amended 2026-12-24 by ADR-0010 (not built yet).** It uses layered elements of high degree, 17 to
64 mm large, instead of the shells and solids of 1 to 3, and held them against solid wood up to 8 kHz.

### 3.3 Truncation at 0.45 fs and the residual compliance

The engine carries modes only below 0.45 fs (pole matching). The modes above the cap still act
below it. As $\omega\to0$ their sum is a compliance,
$C_\text{res} = \sum_{f_n > \text{cap}} w_nw_n^\mathsf T/(m_n\omega_n^2)$ ($H\times H$ over the
ports, symmetric, positive semidefinite); nearer the cap they add dynamic amplification. The
first draft rejected "a cap plus the omitted modes' static compliance" at 96 kHz as an
approximation while truncating at 44.1 and 48 kHz with nothing. Truncation is the same
approximation at every rate, and at every rate the residual term is more accurate than none.

Measured (a reference computation on the bare stand-in, `revise/py/residual.py`,
`revise/out/residual.txt`): the stand-in's modes to 600 kHz (96 710), a power-law tail beyond
(0.2-2% of $C_\text{res}$), and each treble partial's first-order frequency shift
$\delta\omega_n = -(T/L)(1 + Bn^2)\,\mathrm{Im}\,Y(\omega_n)$ from what the omitted modes do.
Cents, truncated board's error / error left with the static residual:

| Partial | Segment (line average), 44.1 / 48 / 96 kHz | Landing point (no bridge), 44.1 kHz | 48 kHz | 96 kHz |
| --- | --- | --- | --- | --- |
| C6 n1, 1047 Hz | −0.01 / −0.01 / −0.00; with the residual 0.000 | −0.08 / 0.000 | −0.07 / 0.000 | −0.04 / 0.000 |
| C7 n1, 2093 Hz | −0.01 / −0.01 / −0.00; 0.000 | −0.15 / −0.001 | −0.14 / 0.000 | −0.06 / 0.000 |
| C7 n2, 4261 Hz | −0.01 / −0.01 / −0.00; 0.000 | −0.15 / −0.002 | −0.14 / −0.002 | −0.07 / 0.000 |
| F#7 n2, 6054 Hz | −0.02 / −0.02 / −0.01; −0.001 | −0.24 / −0.008 | −0.21 / −0.006 | −0.10 / −0.001 |
| C8 n1, 4186 Hz | −0.02 / −0.02 / −0.01; 0.000 | −0.32 / −0.005 | −0.30 / −0.004 | −0.14 / 0.000 |
| C8 n2, 8609 Hz | −0.03 / −0.02 / −0.01; −0.002 | −0.36 / −0.024 | −0.33 / −0.019 | −0.15 / −0.002 |

- On a line-averaged segment the omitted modes barely matter (at most 0.03 cents): line
  averages fall off fast with the wavenumber.
- At a bare-board landing point they lower treble partials by up to 0.36 cents at 44.1 kHz and
  0.15 cents at 96 kHz, so the pitch depends on the sample rate by up to 0.21 cents. The omitted
  modes' reactance there is up to 0.24 of the in-band conductance at the partials (the check's
  estimate, $(2/\pi)(f/f_\text{cap})$, gives 0.25-0.28 at 8.6 kHz).
- With the static residual the error left is at most 0.024 cents (0.019 at 48 kHz) and the rate
  dependence at most 0.022 cents: about ten times smaller. What remains is the omitted modes'
  dynamic amplification near the cap.
- At the explicit bridge's landing points (Q1) these numbers are not measured: the bridge
  lowers the landing-point conductance 2-5 times (bound A) to 3-6 times (bound B) (4.6), and
  its effect on the omitted modes' static compliance there is not known. One effect of the mode
  set at a landing point is measured: on bound A's tables C8's third partial (13.5 kHz) is a
  mixed polarization pair whose vertical-like mode loses 5.555 /s to the board with the coupled
  modes to 21.6 kHz (the 48 kHz table) and 6.372 /s with them to 32 kHz (the table of the 96 kHz
  runs), its predicted $T_{60}$ 0.485 against 0.459 s, 6% apart, while the pair's summed loss
  agrees within 0.3%: the omitted modes move how the pair mixes (continuous predictions;
  `fix3/out/discrete_coupling.txt`, `adr0004/out/derived_adr0004.txt`, 3.,
  `check4/out/derived4.txt`, 3.).
- **Cost.** A trapezoidal (bilinear) spring of compliance $C_\text{res}$ on the $H$ ports: its
  instantaneous part, $(2/T)C_\text{res}$, joins $Y_H$ at plan time ($Y_H$ is already dense);
  per sample one or two $H\times H$ products in double (6.9: 0.4-0.5 µs at 32 rows; at
  468 rows on 4 participants 9-18 µs with the host strips' p50, 11-22 µs with their mean). It
  is lossless and passive ($C_\text{res}$ is a Gram sum), its energy
  $\frac12 e^\mathsf TC_\text{res}e$ joins the board's. Plan time: one sum over
  the omitted modes (closed forms for the stand-in); at M10 the FEM's residual flexibility (its
  static solve minus the kept modes, standard in component mode synthesis). The weights it sums
  are the port model's: with Q1 each string's cap motion.
- **Corrected 2026-12-23** (two errors of the paragraph above, found by ADR-0012 and approved by the
  owner with it, 2026-12-23).
  - *The instantaneous part*, for as long as the spring is stepped by the trapezoidal rule, is
    $(4/T)C_\text{res}$, not $(2/T)C_\text{res}$. By that rule a force $f$ in one step gives a spring the
    mean velocity $(2/T)C(f-s)$, with $s$ its force before the step. Twice the mean velocity is the
    sum of the velocities at the step's start and end, so the end velocity takes $(4/T)C$ of the
    force. $Y_H$ gives the flows at the step's end (ADR-0001 3.4), so this value belongs there. With
    the other one the lossless spring would act as a damper.
  - *Its ringing.* It hardly comes to rest: the string's end and the board are two masses with this
    spring between them, and by the trapezoidal rule they swing on it just below half the sample
    rate for seconds to hours (ADR-0012 3.6). About 300 modes just below $0.45f_s$ are to carry it
    instead, one for each of its directions, with the spring's give and a decay time of 10 ms:
    passive like every mode, and below 10 kHz within 0.004 cent and 1% in decay time of the ideal
    spring for every partial.
- **The bridge's table needs the complete plate.** Its Ritz model's own static flexibility is not
  enough: the plate basis stops at twice the cap (6898 functions to 43.2 kHz), and on the bare
  stand-in the plate modes between the cap and twice the cap hold only 51-53% of the residual
  compliance above the cap at C6, C7 and C8's landing points (modes to 600 kHz;
  `check2/out/residual_share_2x_basis.txt`, reproduced in `fix2/out/residual_share_rerun.txt`).
  So the static solve uses the plate's complete flexibility: its Ritz part plus every plate mode
  beyond the basis in closed form, at the landing points and along the glue line; the bridge is
  coupled statically to that, and the kept coupled modes are subtracted. The same holds with
  Mindlin's basis (1.1-1.25 times the cap).
- **Corrected 2026-12-23** (the paragraph above; found while the table's generator was built,
  `tools/bdsmtools/fem/`; approved under the owner's permission of that day). The static solve is the
  one of the table's own basis, not the complete plate's.
  - *Why.* The spring is a difference: what everything gives at rest, less what the kept modes give.
    Both must be of one model. A Ritz basis makes every mode a little too stiff, and the low modes
    hold nearly all of the give. With more functions in the first term alone, the low modes' error is
    left in the spring, and a spring acts at every frequency. On the bridge (thin plate, bound A,
    modes to 21.6 kHz) the give of nine strings' places grows by 4-124 nm/N when the basis goes from
    1 to 1.5 times the cap, and by 2-62 nm/N more at twice the cap, out of 3,300-9,700 nm/N
    (`artifacts/m3/full-board/beyond_thin.log`); the spring itself is 0.3-0.9 nm/N along the board's
    normal, 0.5-2.1 with Mindlin's plate (the computed tables). From one basis both terms have the
    same error and it drops out.
  - *What is missing then.* The functions beyond the basis, above the cap where they belong: about as
    much again as the spring (47-49% of the residual on the bare stand-in), so about 0.05 cent at C8,
    where 1 nm/N moves the pitch by 0.024 cent, and less below.
  - *On Mindlin's plate the complete plate has no limit at all.* The bridge's twist follows the
    slope of the surface, and a line couple $m$ per length turns a surface that gives in shear by
    $m k_\text{max}/(\pi\kappa Gh)$ beside its bending: the more, the shorter the waves that are let in.
    What ends that on a real board is the width of the foot (28-32 mm). In the table it is the end of
    the basis at 1.1 times the cap, with waves of 12-29 mm (4.6). (Since the same day the foot has its
    width in the table too, 4.6.)
- Q5, approved: every mode to 0.45 fs at every rate, 96 kHz included, plus this residual at
  every rate.

**Amended by ADR-0005 Q2.** The residual spring also carries the kept modes' static correction:
the ports' complete static compliance minus the kept discrete modes' own, projected onto its
positive semidefinite part at plan time so that it stays passive (ADR-0005 3.6, 5.4). Its form,
run-time cost and place in the step are unchanged.

### 3.4 Air loading and radiation damping (wet modes)

From the acoustics research for the physics roadmap (`artifacts/physics-roadmap/acoustics/`:
`a1_board_air.txt`, `a2_mutual.txt`, `RESEARCH_RESULT.json`; the stand-in baffled, both faces),
with the values the roadmap recomputed with each mode's air terms at its own wet frequency (its
3.2; `artifacts/physics-roadmap/fix-r1/f1_wet_fixedpoint.txt`, which supersedes A1's first pass
at the in-vacuo frequency where the two differ):

- **Added mass lowers every mode below coincidence.** Octave medians: −75 cents (63 Hz), −49
  (125 Hz), −35 (250 Hz), −27 (500 Hz), −23 (1 kHz), −20 (2 kHz), −0.1 in the 4 kHz octave;
  the (1,1) mode −241 cents (A1's first pass gave −14 in the 2 kHz octave and −238 for the
  (1,1) mode). A table computed in vacuum, as the stand-in is and M10's plan would be, leaves
  the board's resonances sharp by these amounts: every mode below about 1.8 kHz and most to
  2 kHz by 20-241 cents, 323 of the 3433 modes at 48 kHz, none above 2.41 kHz (f1).
- **Radiation damping, and why it is not added to the stand-in's loss.** On the baffled
  stand-in the computed radiation is 4-8% of each mode's loss below coincidence (octave
  medians, 125 Hz-1 kHz) and 32-50% around and above it: $\eta_\text{rad}$ =
  0.98 $\eta_\text{board}$ in the 2 kHz octave and 0.47 $\eta_\text{board}$ in the 4 kHz octave
  (A1's first pass: 5-9%, and 1.05 in the 2 kHz octave). Above coincidence that radiation comes
  from the stand-in's smeared ribs: measured boards keep a loss factor of about 2% ± 1% in air
  over several kHz, without strong systematic variation (the roadmap's 3.2 after Boutillon and
  Ege). The stand-in's $\eta$ = 0.02 is such an in-air value, so it already includes radiation;
  adding the computed radiation on top would count it twice (median $T_{60}$ ×0.51 in the 2 kHz
  octave; the roadmap's 3.2, f1). So the dry modes' high-band decays are not too slow on this
  reading. (This section's earlier text said that the full set's dry modes, like today's FDN,
  decay 1.5-2 times too slowly above coincidence: that is the double-counting reading the
  roadmap withdrew.)
- **A diagonal table of wet modes** (each mode's added mass and radiation resistance at its own
  frequency) reproduces the full air model's bridge mobility within 2% (median third-octave
  Re Y), except near close low pairs.
- **Cost:** zero at run time. Only each mode's frequency, mass and decay change. The research
  computed them to 5 kHz (776 modes); the full set needs them to 0.45 fs, by the same method
  (plan time or offline; not measured).
- **What it changes here.** Nothing in the structure, the kernels, the arithmetic or the cost: a
  wet table is a modal table. Under the roadmap's Q2 each mode keeps its total in-air loss
  factor of 0.02, and above coincidence that total stays unsplit until M10's ribbed model. So
  a wet table moves the board's resonances down by each mode's added mass (20-241 cents for
  323 of the 3433 modes, all below 2.41 kHz; under 15 cents from 2.5 kHz and under 1 cent
  above 3 kHz) and, below coincidence, splits each mode's loss into its internal and radiated
  parts for the audit. It does not change the high modes' decays; above about 3 kHz the band
  and at-partial values of 4.3 and 4.6 stay as they are. It changes none of this ADR's
  recommendations.
- **Where it is asked.** The stand-in can be made wet now at no runtime cost. The physics
  roadmap asks about the wet stand-in now, ahead of the air ADR, as its Q2. It concerns data
  only, the coupled table's values: a yes changes those values, not this ADR's structure or
  questions. The air ADR the physics roadmap proposes ("the instrument's air") would then record
  that answer, and decides the rest with the lid and the radiation ports, M10's wet tables
  included. This ADR does not ask it.


---

## 4. Physics against today's high band

Four boards at 48 kHz unless stated, each in a `BoardDescription`:

- **today**: 227 modes, the 32 elements, and the FDN where an output is heard;
- **full**: every mode up to 0.45 fs with the generator's weights (each segment's line
  averages), no elements, no FDN;
- **fullc**: full with warp-compensated weights (4.2);
- **fullp**: fullc with each segment's weights sampled at the segment's centre (the shape and
  the rocking slope there).

full, fullc and fullp differ only in their port weights. The line average is a rigid segment's
Craig-Bampton port; the centre point is a massless point. Neither is a bridge. 4.1-4.3
compare them with the continuous plate at a key's landing point, also without a bridge; they
stand as measured data. 4.6 adds the bridge, which shows that reference 2-5 times (bound A)
to 3-6 times (bound B) too conductive, and settles the port model.

### 4.1 Admittances (data)

Method: the engine's discrete mobility of each mode (`discrete_mobility` on the
`design_resonant_mode` and `design_bilinear_mode` coefficients the bridge builds), summed with
the description's weights over a 2 Hz grid: exact for the engine's update, no simulation needed.
The continuous plate uses the stand-in's modes to 60 kHz with the continuous mobility.
(`study/src/fb.cpp admit`, `study/py/admit.py`, `study/py/point.py`;
`study/out/admit/admit_table.txt`, `study/out/point_vs_segment.json`; the check reproduced them
with its own modes and line integrals, `check/out/admit_check.json`.) Third-octave means,
$R = 378.9$ kg/s:

| Band | $R\,\mathrm{Re}\,Y_{vv}$, C7's segment: continuous / fullc / fullp / today | the continuous plate at C7's landing point | $R\,\mathrm{Re}\,Y_{hh}$, C7's segment: fullc / fullp / today | mean transfer between segments [dB re driving point]: fullc / fullp / today |
| --- | --- | --- | --- | --- |
| 2 kHz | 0.20 / 0.20 / 0.61 / 0.70 | 1.04 | 0.13 / 0.75 / 0.29 | −14.6 / −10.8 / −31.8 |
| 4 kHz | 0.17 / 0.17 / 0.89 / 0.96 | 1.13 | 0.13 / 1.22 / 0.40 | −18.0 / −13.5 / −40.3 |
| 8 kHz | 0.18 / 0.18 / 0.85 / 0.97 | 1.00 | 0.21 / 2.54 / 0.40 | −21.5 / −16.7 / −47.3 |
| 12.5 kHz | 0.15 / 0.15 / 0.96 / 0.78 | 1.06 | 0.21 / 3.78 / 0.32 | −23.8 / −18.5 / −51.7 |
| 16 kHz | 0.14 / 0.13 / 0.94 / 0.52 | 1.03 | 0.24 / 5.37 / 0.21 | −25.0 / −19.9 / −54.1 |

- **Line averages are a spatial low-pass.** Over all 16 segments the line-averaged conductance
  falls from 0.51 (1.6 kHz) to 0.14 (16 kHz) of $1/R$. At the six keys' own landing points (C4,
  C6, F#6, C7, F#7, C8) the continuous plate stays at 0.54-1.49 of $1/R$ from 1.6 to 20 kHz (mean
  about 1). Today's elements put $1/R$ back on each segment (0.7-1.0 at 2-10 kHz, 0.52 at
  16 kHz, where $m_c$ takes over).
- **Transfers.** The full set couples the segments: −13 to −26 dB mean over all pairs with
  line-averaged weights (maxima −8 to −17 dB), −11 to −20 dB with centre points (maxima −0.4 to
  −12 dB). Above $f_N$ today's elements leave only the truncated bank's tails (−32 to −54 dB).
- **Rocking.** The line-averaged slope averages out too (0.13-0.24 of $1/R$ on C7's segment); the
  Kirchhoff slope at a point grows with $k^2$ (0.75 at 2 kHz to 5.37 at 16 kHz); today's element
  is fixed at the continuity value (0.29-0.40, then falls with $m_c$). Mindlin's rotation
  (3.1) and the bridge (4.6) both cut the point value.
- **Cross term.** $\rho = \mathrm{Re}\,Y_{vh}/\sqrt{\mathrm{Re}\,Y_{vv}\mathrm{Re}\,Y_{hh}}$ stays
  within ±0.11 on C7's segment from 2 to 16 kHz in every modal variant; today's elements have no
  cross term above $f_N$.
- **Low band, centre point against line average** (continuous, all 16 segments;
  `study/out/lowband_line_vs_point.json`): the vertical conductance changes by a median +0.1 dB
  at 63 Hz (range −0.0 to +0.2), +0.2 at 125 Hz (+0.1 to +0.4), +0.5 at 250 Hz (+0.3 to +0.8),
  +1.1 at 500 Hz (+0.4 to +1.4), +2.2 at 1 kHz (+1.5 to +3.0) and +3.2 at 1.6 kHz (+2.2 to +4.6).
  The rocking ratio $\kappa_h$ changes by at most 0.003 up to 250 Hz, 0.034 at 500 Hz-1 kHz and
  0.10 at 1.6 kHz. Inside the bank's own band, then, the choice between these two ports moves the
  conductance by up to 4.6 dB; the bridge itself moves it far more (4.6, the band below
  1.6 kHz).

### 4.2 The bilinear rule's warping and its compensation (Q10, Q9)

A pole-matched mode's continuous prototype has damping $\Sigma = \sigma/\cos^2(\omega T/2)$ at
the warped $\Omega = (2/T)\tan(\omega T/2)$. Its resonance keeps the right width in true
frequency, but its peak, and so its port conductance, is $\cos^2(\omega T/2)$ times the
continuous one. Measured, all-segment means of $R\,\mathrm{Re}\,Y_{vv}$, full against continuous
at 48 kHz: ratios 0.747, 0.626, 0.462 and 0.248 at 8, 10, 12.5 and 16 kHz, against $\cos^2$
averaged over each third-octave 0.746, 0.625, 0.462 and 0.246 (`study/out/admit/`).

**The board's side (Q10).** Your approval of 2026-12-06 covers the dampers' ports (DESIGN.md
L213; `warp_compensate_port` in `string_modes.hpp` scales a port's weights by
$\sqrt{1 + (T\Omega_n/2)^2} = 1/\cos x_n$). Q10, approved on 2026-12-07, applies the same rule to
the board, at plan time:

- port weights $w_{pn}/\cos x_n$, with $x_n = \pi f_n/f_s$;
- mic weights: the acceleration weight times $x_n/\sin x_n$ and the velocity weight times
  $1/\cos x_n$; they correct the step-mean acceleration $(v^+ - v)/T$ and the mean velocity
  $(v^+ + v)/2$ that `radiate` reads.

**Amended by ADR-0005 Q1.** The factor on port weights and on the mics' velocity weights is
`warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, with $\Omega_n$ the pole design's mapped
frequency, $\sqrt{\text{stiffness}/\text{mass}}$; $1/\cos x_n$, $x_n = \pi f_n/f_s$, is its
lossless limit. With loss the code's factor gives each mode a peak conductance
$\sigma T/\tanh\sigma T$ times the continuous one (1 + 2.7·10⁻⁴ at the cap for loss factor
0.02), so the port flow, power and velocity below are the continuous ones at resonance within
that factor; $1/\cos x_n$ misses it (ADR-0005 3.3). The acceleration weights' $x_n/\sin x_n$ is
unchanged.

**Amended 2026-12-23** (approved by the owner, 2026-12-23; the numbers are with question 10, section
12). This holds for the modes below 16 kHz. A mode above that, where no string has a partial, is
exact at rest at the ports instead: its weights are plain and its mass is
$m_n\omega_n^2/\Omega_n^2$ (ADR-0005's static anchor), and its mic weights make up for what the ports
lack, so that the mics hear it at its level at resonance too. What follows is said of the modes below
16 kHz.

Each mode's port flow, absorbed power and modal velocity are then the continuous ones at its
resonance (derived). What it does at the three rates, and what happens without it
(`adr0004/out/derived_adr0004.txt`, 2.: the measured rows from `study/out/admit/admit_summary.json`,
`study/out/keys/treble_table_44_96.txt` and `treble_table_48000.txt`; the per-mode factors
derived):

| Board weights | 44.1 kHz | 48 kHz | 96 kHz |
| --- | --- | --- | --- |
| Conductance, plain over compensated weights, all-segment third-octave means at 8 / 12.5 / 16 kHz (measured) | 0.70 / 0.39 / 0.18 | 0.75 / 0.46 / 0.25 | 0.93 / 0.84 / 0.75 |
| $\cos^2x$ at the band centres (derived) | 0.71 / 0.40 / 0.18 | 0.75 / 0.47 / 0.25 | 0.93 / 0.84 / 0.75 |
| Compensated, against the continuous plate (computed at 48 kHz only), 4-16 kHz | — | 0.996-1.001 (single segments within 7%) | — |
| C8's second partial (8.6 kHz), one string, the bare board's segments: $T_{60}$ plain / compensated (measured) | 0.77 / 0.61 s (+26%) | 0.73 / 0.60 s (+22%) | 0.60 / 0.58 s (+3%) |
| C8's first and C7's second partials (4.2-4.3 kHz), plain over compensated $T_{60}$ | +9% and +6% | +7% and +5% | 0% and +1% |
| A mode's radiated level at its resonance without the mic factors, velocity / acceleration term, at 8 kHz (derived) | −1.5 / −0.5 dB | −1.25 / −0.4 dB | −0.3 / −0.1 dB |
| the same at 16 kHz | −7.6 / −2.0 dB | −6.0 / −1.65 dB | −1.25 / −0.4 dB |
| Far below resonance, a 16 kHz mode's compliance against the continuous mode's: compensated / plain (derived) | 1.57 / 0.27 | 1.46 / 0.37 | 1.10 / 0.82 |
| the same for a mode at the cap (0.45 fs) | 2.05 / 0.05 | 2.05 / 0.05 | 2.05 / 0.05 |

- **Without it** the board absorbs less power at its modes' resonances than the continuous
  board, increasingly with frequency and more at the lower rates: the treble's loss to the board
  falls, the treble rings longer, and by how much depends on the sample rate (C8's second
  partial 0.77, 0.73 and 0.60 s at 44.1, 48 and 96 kHz). Each mode's level at the mics falls too.
- **With it** every mode carries its continuous conductance, power and velocity at its
  resonance, at every rate: C8's second partial rings 0.61, 0.60 and 0.58 s
  (`study/out/keys/treble_table_44_96.txt`; re-run in `check/out/t60_rerun.txt`), and the 5% left
  between 44.1 and 96 kHz is the strings' side of the coupling (below).
- **The price** is in the high modes' stiffness-like tails far below resonance: a compensated
  mode at 20 kHz (48 kHz) is $(x_n/\sin x_n)^2$ = 1.84 times too compliant there, 1.16 times at
  10 kHz; uncompensated it is $(x_n/\tan x_n)^2$ = 0.12 and 0.73 times, too stiff (derived). Both
  are errors of the same map away from resonance, and the plain one is the larger at every
  frequency: 8 times too stiff against 1.84 times too compliant at 20 kHz, 1.4 against 1.16 at
  10 kHz. Their effect on low partials' pitch is unmeasured (risk 7). The physics roadmap
  proposes a core ADR on modes driven away from their poles: an exactness anchor per mode role,
  this compensation at resonance and a static (mass) correction below it. That ADR is now
  drafted as ADR-0005 (branch `adr/0005`, proposed), for your approval; Q10 asked only the
  resonance anchor for the board, on which the treble's decay and the mics' level depend.
- **Cost:** nothing at run time (the weights' values change, not their number); at plan time
  0.061-0.137 ms at 44.1-96 kHz (minima, 6.8). Passivity holds for any weights (4.5).
- Every render and table of this ADR from fullc on uses the compensated board weights, the
  bridge studies' engine renders included (`bridge/physics/src/mk.cpp`). Q10 was approved, so
  they stand; without it the treble numbers of 4.3 and 4.6 would move by the factors above.
  The bridge studies' weak-coupling predictions (`bridge/physics/py/t60.py`) applied the
  compensated weights to the continuous mobility, which counts the compensation twice: a
  compensated discrete mode already has the continuous mode's conductance at its resonance
  (measured above), so those predictions overstated each mode's conductance by
  $1/\cos^2x_n$, 2.5 times at 13.5 kHz at 48 kHz. 4.6 uses predictions recomputed with the
  tables' own weights (`fix2/`).

**The strings' side of the coupling (Q9; found answering the third check).** The board's
compensation makes the board's conductance right (the compensated discrete board reproduces the
continuous $\mathrm{Re}\,Y_{vv}$ at C8's partials within 1.2%; `check3/out/warp_offres.txt`).
The string's own coupling is warped the same way and is not compensated:

- *Why (derived).* A string is a Craig-Bampton component: pole-matched modes driven through the
  boundary's acceleration, with weights $M_{qb,n}$ (`cb_string.hpp`: the beta effort
  $-(v_b^+ - v_b)/T$; the reaction's $(f_\beta^+ - f_\beta)/T$, $M_{bb}(v_b^+ - v_b)/T$ and
  $K_{bb}(u_b + u_b^+)/2$). In power-conjugate variables (efforts held over the step, step-mean
  flows) each of these is the trapezoidal image of its continuous form, and so are the modes
  (`mode_design.hpp`): the whole string-board system is the bilinear image of a continuous
  prototype whose modes sit at the warped $\Omega_n = (2/T)\tan x_n$. In the prototype, partial
  $n$ loses $\Omega_n^2M_{qb,n}^2/(2m_n)\,\mathrm{Re}\,Y$ per second to the board, $(\tan
  x_n/x_n)^2$ times the continuous $(T/L)(1 + Bn^2)\,\mathrm{Re}\,Y$; mapped back to true
  frequency its decay scales by $\cos^2x_n$. So the board-loss term of every partial is
  $(\sin x_n/x_n)^2$ of the continuous one, on every board (today's included), and the board's
  pull on the partial's pitch likewise.

  | Partial frequency | 2.1 kHz | 4.2 kHz | 6.6 kHz | 8.6 kHz | 13.5 kHz | 16 kHz |
  | --- | --- | --- | --- | --- | --- | --- |
  | $(\sin x/x)^2$ at 44.1 kHz | 0.993 | 0.971 | 0.929 | 0.881 | 0.728 | 0.635 |
  | at 48 kHz | 0.994 | 0.975 | 0.940 | 0.899 | 0.766 | 0.684 |
  | at 96 kHz | 0.998 | 0.994 | 0.985 | 0.974 | 0.937 | 0.912 |

  The strings' kept top modes (section 3) are 13.8-16.0 kHz for MIDI 45-96: there
  $(\sin x/x)^2$ is 0.636-0.718 at 44.1 kHz, 0.684-0.757 at 48 kHz and 0.912-0.934 at 96 kHz,
  28-36%, 24-32% and 7-9% low. Over every key from G2 up (12.0-16.0 kHz) it is 22-36%, 19-32%
  and 5-9% low, and at C8 (13.5 kHz) 27%, 23% and 6% (every key:
  `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §1; the eight keys of
  `fix3/out/string_comp_schur.txt` and `check4/out/derived4.txt`, 1., agree where they
  overlap).
- *Exact check.* `fix3/py/dcmodel.py` solves the coupled string and table without the
  weak-coupling approximation, continuous and as the engine discretizes it (the prototype's
  roots mapped back). On C8's tables (bare board, B, A), each partial's two polarizations
  together lose 0.974-0.977, 0.903-0.911 and 0.767-0.771 of the continuous board loss at 48 kHz
  (partials 1-3; $(\sin x/x)^2$: 0.975, 0.899, 0.766) and 0.991-0.994, 0.975-0.978 and
  0.938-0.939 at 96 kHz (0.994, 0.974, 0.937) (`fix3/out/boardloss_all.txt`, pair sums). Where
  the two polarizations mix, the loss moves between them (C8's third partial on A: 0.863 and
  0.751 at 48 kHz).
- *In the engine.* Every unmixed vertical-like mode's board loss matches the discrete solution
  at both rates: 0.963-1.040 over 86 such modes of six port models at 48 kHz, 0.990-1.006 for C8
  at 96 kHz (4.6; `fix3/out/gate.txt`); the four mixed polarization pairs are not resolved by
  the projection (4.6). The string alone on a near-rigid table decays at its analytic rate
  (`check3/out/string_alone.txt`; 0.9995-1.0002 with the analysis's fit bias removed,
  `fix3/out/gate.txt`).
- *The compensation.* Scaling each string mode's coupling weight $M_{qb,n}$ by $x_n/\sin x_n$
  (the factor the mics' acceleration weights get: this coupling also acts through an
  acceleration) restores the continuous term to first order: in the exact solution 0.996-1.013 of
  it at C8 (pair sums); in the engine (`fix3/src/mk_sc.cpp`, the physics study's driver with the
  scaling as an option; C8 on the three tables) C8's unmixed vertical-like modes lose 0.98-1.02
  of the continuous prediction at 48 kHz and 0.99-1.03 at 96 kHz, the difference between the
  rates gone for them. The two mixed pairs keep one: bound A's third partial 0.93 of the
  continuous prediction at 48 kHz against 0.99 at 96 kHz, the bare board's first partial 0.81
  and 0.91 (4.6). It keeps every piano string's Craig-Bampton mass matrix positive definite at
  44.1, 48 and 96 kHz: its Schur complement falls from 0.006-0.17 of $M_{bb}$ to 0.005-0.16
  (`fix3/out/string_comp_schur.txt`), and with every string mode kept to 0.45 fs and no
  96-mode cap it stays at 0.0010-0.0735 of $M_{bb}$ for all 88 keys at 44.1-96 kHz
  (`check4/out/schur_cap.txt`). It changes the strings' discretization, so it was asked, as Q9,
  and approved on 2026-12-07.
- *Two proposals, not one.* Q9 and Q10 each remove their own factor: the board's $\cos^2x$ at
  its modes' resonances and the strings' $(\sin x/x)^2$ at their partials. The continuous board
  loss needs both (derived; Q10 alone is every render here, both together are C8's compensated
  renders, Q9 alone was not rendered). Your approval for the dampers covered neither; you
  approved both on 2026-12-07.

### 4.3 Treble partials, both axes, both references (data)

Method: the engine. A `BridgeKey<float>` per key on each board, one string, velocity 90, 3 s.
Each partial's $T_{60}$ comes from the segment's vertical velocity $v_k$ and, separately, its
horizontal velocity $h_k$, with the analysis tool's heterodyne fit (`measure_partial`, top 30 dB,
0.01-1 s). References, from the weak-coupling estimate
$\sigma_n = b_1 + b_2\omega^2 + (T_s/L)(1 + Bn^2)\,\mathrm{Re}\,Y$ at the key's landing point on
the continuous plate (no bridge):

- **band:** Re Y averaged over ±1/6 octave around the partial (the study's reference);
- **at the partial:** Re Y at the partial's own frequency (the check's);
- **own:** each board's own segment admittance (±1/6 octave), to see whether the engine does
  what its own admittance predicts.

(`revise/py/treble_rev.py`, `revise/out/treble_rev.txt`, `.json`, from the study's renders.)
Vertical, $T_{60}$ in seconds, measured (own estimate):

| Partial | String only | Reference: band / at the partial | today | full | fullc | fullp |
| --- | --- | --- | --- | --- | --- | --- |
| C6 n1, 1047 Hz | 7.32 | 0.88 / 0.99 | 1.09 (0.98) | 2.17 (1.90) | 2.16 (1.89) | 1.07 (1.13) |
| C6 n2, 2105 Hz | 6.43 | 0.58 / 0.61 | 0.87 (0.86) | 1.56 (1.59) | 1.54 (1.57) | 0.54 (0.62) |
| F#6 n1, 1480 Hz | 6.08 | 0.61 / 0.44 | 0.49 (0.59) | 0.78 (0.98) | 0.77 (0.97) | 0.27 (0.44) |
| F#6 n2, 2990 Hz | 4.92 | 0.41 / 0.30 | 0.55 (0.54) | 0.94 (1.08) | 0.91 (1.04) | 0.40 (0.41) |
| C7 n1, 2093 Hz | 5.03 | 0.39 / 0.56 | 0.51 (0.50) | 1.99 (1.43) | 1.97 (1.41) | 0.72 (0.59) |
| C7 n2, 4261 Hz | 3.60 | 0.36 / 0.35 | 0.37 (0.36) | 1.55 (1.48) | 1.48 (1.41) | 0.65 (0.46) |
| F#7 n1, 2960 Hz | 4.07 | 0.41 / 0.38 | 0.30 (0.29) | 2.04 (1.74) | 2.00 (1.70) | 0.43 (0.41) |
| F#7 n2, 6054 Hz | 2.47 | 0.24 / 0.26 | 0.25 (0.24) | 1.54 (1.32) | 1.44 (1.22) | 0.35 (0.26) |
| C8 n1, 4186 Hz | 3.15 | 0.17 / 0.23 | 0.19 (0.18) | 0.48 (0.48) | 0.45 (0.45) | 0.17 (0.13) |
| C8 n2, 8609 Hz | 1.56 | 0.15 / 0.13 | 0.18 (0.17) | 0.73 (0.63) | 0.60 (0.51) | 0.17 (0.14) |

Measured over reference, range (geometric-mean deviation):

| Board | band reference | at the partial | own estimate |
| --- | --- | --- | --- |
| today | 0.72-1.51 (1.23×) | 0.78-1.83 (1.24×) | 0.84-1.10 |
| full | 1.27-6.38 (3.38×) | 1.78-5.85 (3.36×) | 0.80-1.39 |
| fullc | 1.26-5.97 (3.23×) | 1.77-5.48 (3.21×) | 0.80-1.39 |
| fullp | 0.44-1.86 (1.34×) | 0.62-1.87 (1.33×) | 0.61-1.41 |

- With line-averaged weights (full, fullc) the treble rings about 3.2-3.4 times longer than the
  bare plate's landing point predicts, under either reference. today's and fullp's spreads
  depend on the reference: at the partial's own frequency the landing-point conductance differs
  from its band mean by up to 45% (C7 n1: 0.64 against 0.97 of $1/R$).
- The engine tracks each board's own estimate (0.61-1.41; fullp's is the widest), so the decays
  follow the port weights: the port model, not the modes, sets the treble here. (These renders,
  like every render here, carry the strings' uncompensated warp of 4.2: at 48 kHz the
  board-loss term is 2.5% low at C8's first partial and 10% low at its second.)
- The reference in these two tables is the bare board's landing point. 4.6 shows it 2-5
  times (bound A) to 3-6 times (bound B) too conductive against a bridge (its $T_{60}$s 0.41 to
  0.32 of the bridge's in median), so these ratios measure distance from that reference, not
  accuracy.
- Pitch against today (the same fits): full and fullc −0.14 to +0.79 cents, fullp −0.42 to
  +0.70 cents (study).

**Horizontal** (the segment's $h_k$; references with the rocking weight at the landing point,
$\ell_k\,h_k\cdot\nabla\phi_n$, the Kirchhoff slope at a point with the segment's lever: no
bridge, no Mindlin rotation, the least settled reference):

| Board | measured / band reference | measured / own estimate | rms of $h_k$ over rms of $v_k$ (five keys) |
| --- | --- | --- | --- |
| today | 0.60-4.26 (2.43×) | 0.42-2.26 | 0.055-0.111 |
| full | 0.88-21.7 (4.33×) | 0.36-2.73 | 0.063-0.123 |
| fullc | 0.88-11.9 (3.89×) | 0.36-1.63 | 0.063-0.122 |
| fullp | 1.30-3.83 (1.91×) | 1.28-4.61 | 0.092-0.361 |

- The horizontal fits are not clean single-polarization decays: with no polarization detune
  (ADR-0002 Q5's default) both polarizations' partials share their frequencies, and $h_k$ also
  carries the vertical one through $Y_{vh}$. They show how far each port idealization moves the
  horizontal axis: fullp raises the horizontal motion up to 3.8 times today's (C7: rms ratio
  0.36 against 0.094). 4.6 answers which is right with the bridge: the bare board's rigid
  lever overstates the rocking 2.4-10 times (bound A) to 2.7-19 times (bound B).
- **Unison 3** (study): the vertical signal's first 30 dB mixes the in-phase mode with the slow
  antisymmetric ones, so prompt fits scatter (0.16-2.06 s for today alone); energy-decay
  $T_{60}$s differ from today's by 0.27-4.6 times either way. Unison comparisons need A7's
  two-stage analysis; 4.6 projects on predicted modes instead.

### 4.4 The mics

Method: the engine. `BridgeKey` with `output = mics`, C4 and C7, unison 3, velocity 100, 2 s,
both mics. Telemetry separates today's output into its two parts: the bank's own radiation
(`radiate`) and the FDN's calibrated part; the output is 0.36 times their sum
(`check/out/mic_fdn_direct_tap.txt`: to $5\cdot10^{-8}$). Renders `study/n60_u3_v100_*.wav`,
`study/n96_u3_v100_*.wav` and spectrograms `study/*_mic0.png`. (`revise/py/fdn_parts.py`,
`revise/out/fdn_parts.txt`, `.json`.)

**Today's FDN part, corrected.** `FdnTail`'s taps read $w = y + u$: the drive is added to the
line outputs before the taps (`fdn_tail.hpp`: `x[i] += u[i]`, then `mic_j = c_j . w`). So the
FDN part holds the current high-passed drive (the elements' $\sqrt{R}\,\bar v$, that is, the
segment velocities) plus the recirculation.

- **Above 5 kHz it is a signed copy of the bank's own radiation** (`fix2/py/fdn_phase.py`,
  `fix2/out/fdn_phase.txt`). Per third-octave band, its phase relative to the bank part is one
  sign per note (0° at C4, 180° at C7, at both mics) plus a lead of +40 to +54° at 5 kHz, near the
  drive's high-pass (+44° there), falling through zero near 11 kHz to −28 to −30° at 16 kHz. The
  zero-lag band correlations are +0.59 to +0.99 (C4) and −0.65 to −0.99 (C7) at 5-16 kHz. Below
  about 5 kHz the high-pass (4th-order Butterworth at $f_N$, `fdn_drive.hpp`; its own phase +56°
  at 4 kHz, +166° at 1.6 kHz) turns the relative phase further, and the band correlation changes
  sign between 3.15 and 4 kHz. The segment's two velocities at zero lag explain 92% of the FDN
  part's energy in the first 3 ms and 76% over 1 s (check).
- **Not a delay.** The third version called it a copy 3 samples later: the broadband
  correlation above 5 kHz has its largest magnitude (0.92-0.98) at a lag of 3 samples, negative
  at C4 and positive at C7. A 3-sample delay (62.5 µs) would turn the band phase by 113° at
  5 kHz and 360° at 16 kHz and alternate the band correlation's sign (at C4: +0.38, +1.0, +0.71,
  −0.20 and −1.0 at 5, 8, 10, 12.5 and 16 kHz; measured +0.59, +0.96, +0.99, +0.99 and +0.87;
  `fix2/out/derived2.txt`, 10.). The lag-3 peak comes from the 5-8 kHz bands, where 3 samples
  plus that phase lead make about half a period.
- So the two parts add with one sign per note across the band: at C4 in phase (the total
  5.8-8.0 dB above the bank part at 5-16 kHz); at C7 against each other (at mic 0 the total is
  1.1-15.4 dB below the bank part, 15 dB at 10 kHz where the correlation is −0.99).
- The first millisecond after the strike (above 1.5 kHz, relative to today's bank part's 1-s
  energy; `revise/out/fdn_first_ms.txt`): today's bank part alone carries about what the modal
  boards carry (C7, mic 0: −7.8 dB against fullc −7.9 and fullp −8.3 dB; within 2.5 dB at the
  other mic and note). The FDN part's direct term then adds to it in phase at C7 (the total is
  1.55 times the two parts' energies, 4.3-5.1 dB above fullc) and against it at C4 (0.44-0.52
  times, 1.9-3.3 dB below fullc). The draft's "unclear" first-millisecond excess is this
  interference between the two parts: no echo is involved.

**The modal boards against today's parts**, third-octaves 5-16 kHz, 0-1 s, dB:

| Comparison | C4, mic 0 | C4, mic 1 | C7, mic 0 | C7, mic 1 |
| --- | --- | --- | --- | --- |
| today's FDN part − today's bank part | +0.2 to +2.6 | +1.3 to +3.8 | −0.9 to +1.7 | +1.9 to +4.9 |
| fullc − today's total | −5.8 to −0.3 | −6.7 to −1.6 | +1.6 to +21.3 | +1.0 to +10.1 |
| fullc − today's bank part | +0.4 to +6.0 | +0.7 to +5.5 | +0.5 to +8.5 | +0.0 to +4.4 |
| fullc − today's FDN part | −1.1 to +3.6 | −2.0 to +1.9 | −0.2 to +7.9 | −4.3 to +1.6 |
| fullp − today's bank part | −1.3 to +5.5 | −2.8 to +5.9 | −0.0 to +4.3 | −2.8 to +2.2 |

- The draft's "+8 to +22 dB relative to today" measured today's interference. Against today's
  bank part the modal band is within −3 to +9 dB, with the per-note sign of that interference
  gone. Today's mic output is not an A/B reference above $f_N$; its bank part is.
- Time above 1.5 kHz (C7, mic 0, shares of each signal's own 1-s energy): today's bank part
  42.7% in the first 5 ms, 85.2% in 20 ms, 1.4% after 50 ms; fullc 12.2%, 35.2%, 35.7%; fullp
  30.4%, 69.4%, 7.2%. The line-averaged set rings longer, as 4.3 shows.
- Wherever `FdnTail` is reused (sections 8 and 9), its taps carry the current drive.

**Near field, every mode, energy-weighted.** The mics are 2.5 m from a 2.1 × 1.45 m board, in its
near field above the lowest frequencies. Every mode of the 48 kHz table (3433), both mics: the
near-field Rayleigh weight
$G_n = (\rho_0/2\pi)\iint\phi_n e^{-ik(R-r_0)}/R\,dA$ at the mic, against the generator's
far-field weight (C++ Gauss-Legendre panels one local wavelength wide, 6 nodes each; within
0.05 dB of a 24-point-per-wavelength midpoint rule on 8 probe modes, whose own $O(h^2)$ error
dominates at low modes; `revise/src/rev.cpp nftable`, `revise/py/nearfield_rev.py`,
`revise/out/nearfield_rev.txt`). "Energy" is $10\log_{10}(\sum|G_\text{near}|^2/\sum|G_\text{far}|^2)$
over the band: the level ratio for equal energy in every mode (a mode's mean-square pressure per
joule is $\omega^2|G|^2/m_n$, and $m_n = M/4$ for all). Per mode: 10th / 50th / 90th percentiles
of $20\log_{10}|G_\text{near}/G_\text{far}|$, and the extremes.

| Band [kHz] | Modes | Mic 0: energy | Mic 0: per mode | Mic 1: energy | Mic 1: per mode |
| --- | --- | --- | --- | --- | --- |
| 0-0.2 | 26 | −0.3 dB | −1.3 / −0.8 / +0.3 (−2.0, +1.2) | −0.3 dB | −1.4 / −0.9 / +0.2 (−2.0, +1.2) |
| 0.2-0.4 | 30 | −0.4 | −1.7 / −0.5 / +0.6 (−2.1, +3.8) | −0.5 | −1.9 / −0.9 / +0.5 (−2.2, +2.1) |
| 0.4-0.7 | 46 | −0.4 | −1.2 / +1.1 / +7.9 (−6.0, +30.6) | −0.4 | −1.6 / +0.2 / +9.2 (−2.0, +70.0) |
| 0.7-1 | 46 | −0.4 | −5.9 / −1.1 / +5.0 (−11.7, +28.1) | −0.4 | −5.6 / −0.4 / +2.6 (−18.8, +10.3) |
| 1-1.5 | 79 | +0.3 | −6.5 / +3.2 / +16.8 (−19.0, +34.3) | +0.2 | −5.1 / +1.8 / +8.8 (−16.5, +22.9) |
| 1.5-2.5 | 156 | +0.5 | −5.2 / +6.4 / +28.8 (−29.0, +54.6) | +0.6 | −6.3 / +2.8 / +14.4 (−19.0, +49.3) |
| 2.5-3.5 | 158 | +2.0 | −5.5 / +8.4 / +24.3 (−23.0, +61.5) | +1.3 | −4.7 / +9.6 / +26.0 (−21.8, +49.3) |
| 3.5-5 | 235 | +3.0 | −6.8 / +13.6 / +34.0 (−32.2, +91.1) | +2.1 | −3.6 / +13.1 / +32.5 (−27.4, +50.9) |
| 5-6.5 | 241 | +6.9 | −0.3 / +16.7 / +35.8 (−35.6, +99.2) | +4.4 | −3.5 / +12.6 / +29.3 (−26.0, +59.5) |
| 6.5-9 | 396 | +12.3 | +2.8 / +24.7 / +44.3 (−33.9, +101.0) | +8.4 | +4.8 / +23.7 / +47.3 (−23.6, +79.5) |
| 9-11 | 323 | +13.8 | +4.1 / +27.4 / +52.4 (−31.9, +76.2) | +15.1 | +7.6 / +25.4 / +44.1 (−20.7, +70.5) |
| 11-15 | 641 | +16.1 | +5.8 / +29.4 / +53.6 (−17.7, +91.5) | +17.5 | +13.0 / +31.6 / +56.0 (−6.9, +94.9) |
| 15-17 | 311 | +18.4 | +6.2 / +28.3 / +48.4 (−16.6, +102.1) | +17.2 | +12.1 / +31.9 / +60.4 (−12.6, +89.7) |
| 17-21.6 | 745 | +15.6 | +1.8 / +27.6 / +57.1 (−28.4, +117.1) | +17.9 | +11.5 / +30.9 / +54.6 (−13.7, +113.2) |

- Energy-weighted, the far-field weights hold within ±0.6 dB up to 2.5 kHz at both mics and are
  low by 1.3-3.0 dB at 2.5-5 kHz and by 4.4-18.4 dB at 5-21.6 kHz.
- Single modes span −36 to +117 dB: one mode's far-field factor has nulls toward a mic. The
  draft's per-mode medians, from 12 random modes per band, were dominated by such modes
  (+6.8 dB at 1-1.5 kHz, where the energy ratio is +0.3 dB).
- Why the rise: below coincidence (about 1.7-2.3 kHz, 3.1) the modes are subsonic and radiate
  from edges and corners, which the far-field factor and the near field see alike. Above it they
  radiate beams; from 2.5 m the board spans about ±30° at the mic, so many modes' beams reach it,
  where the far-field factor sees one direction.
- Consistent with the acoustics research (`a6_mic_transfer.txt`): one far-field weight per mode
  against the exact near-field transfer at the default mic, 0.6 dB median and 2.7 dB maximum
  third-octave level error up to 1.26 kHz.
- Today's FDN level is matched to the far-field weights at $f_N$ = 1.5 kHz, where the energy
  ratio is +0.2 to +0.6 dB: the match holds there; above, both designs share the far-field
  weights' error.
- The bridge studies' WAVs (`bridge/physics/wav/`) use the far-field weights: they are for
  decays and beating, not for the level above about 1 kHz.

### 4.5 Energy audits

T3, combined audit, 0.15 s, velocity 90, maximum per-step balance:

| Board, 48 kHz | C4 unison 3 | C7 unison 3 | A1 unison 2 | Source |
| --- | --- | --- | --- | --- |
| today | 1.5·10⁻¹⁵ | 2.1·10⁻¹⁵ | 1.6·10⁻¹⁵ | `study/out/audit_t3.txt` |
| full | 6.5·10⁻¹⁵ | 3.1·10⁻¹⁵ | 3.6·10⁻¹⁵ | the same |
| fullp | 7.1·10⁻¹⁵ | 5.9·10⁻¹⁵ | 3.3·10⁻¹⁵ | the same |
| fullc, `ModalBank<double>` (the reference) | 5.52·10⁻¹⁵ | 2.79·10⁻¹⁵ | 3.71·10⁻¹⁵ | `revise/out/audit_t3_twins.txt` (the study's fullc row: 5.5, 2.8, 3.7) |
| fullc, L0's double twin | 5.52·10⁻¹⁵ | 2.79·10⁻¹⁵ | 3.71·10⁻¹⁵ | the same |
| fullc, A's double twin | 5.64·10⁻¹⁵ | 2.66·10⁻¹⁵ | 3.46·10⁻¹⁵ | the same |
| fullc, B's double twin | 5.75·10⁻¹⁵ | 2.81·10⁻¹⁵ | 3.98·10⁻¹⁵ | the same |

- The kernels' double twins (section 5) ran as the board's kernel inside `BridgeKey<double>`. L0's
  balances equal the reference's to the bit; A and B balance to rounding, as the reference does.
  The same at 1 and 4 participants. At 96 kHz (C7) 5.63, 5.63, 5.41 and 5.85·10⁻¹⁵, at 44.1 kHz
  (C4) 5.85, 5.85, 5.57 and 5.99·10⁻¹⁵ (reference, L0, A, B). 0 Newton failures in every run.
  In double the Level-1 differences did not change the float output (identical digests).
- Any weights give a Gram matrix, so passivity holds by construction, warp compensation
  included, and for the bridge's table and per-string ports too. The network's terms leave the
  audit: no `high_band_dissipated`, no outside work.
- Not yet audited: the bridge's table (the physics study's 72 renders ran with 0 Newton
  failures but no T3) and the cost study's kernels at 176-468 rows (A, B', O). Q6 lists T3 on
  the new table.

### 4.6 The bridge and its ports

The check's issue 2 asked for a bridge before a port model is chosen. Two studies supplied it,
both on scratch exports of a238fb3, each with an `INDEX.txt`:

- `bridge/physics/`: an explicit bridge on the stand-in; what each string sees at its own
  landing point, on both axes; the engine rendered with each port model.
- `bridge/cost/`: what ports at the landing points cost in the board kernel, the host system and
  the control ticks, and in ADR-0003's schedules (6.10).

**The model** (`bridge/physics/py/bp_model.py`, `coupled.py`; checks in `out/test_model.txt`):

- Rayleigh-Ritz on the stand-in's own plate modes, mass-normalized. Kirchhoff:
  `board_standin.cpp`'s formula, reproduced to $4.4\cdot10^{-16}$, up to twice the cap
  (43.2 kHz, 6898 functions). Mindlin: the smeared-rib plate of 3.1, all three branches, up to
  1.1 times the cap (10 923 functions).
- The bridge: a beam of sugar maple with a rigid cross-section, glued to the board's top along a
  smooth curve within 2.0 mm of every landing point (treble 1.473 m, bass 0.811 m, 25 mm past A0
  and C8). Its own bending and lateral rotations are cubic B-splines with 4 mm knots (1154
  functions), reduced by Craig-Bampton before a dense eigensolve.
- Kinematics: the board's vertical displacement $w$; the bridge's twist is the cross-bridge
  slope $\hat n\cdot\nabla w$ (the rigid foot stays on the surface); the foot moves in-plane with
  the board's top surface, $+(h/2)\nabla w$ in Kirchhoff and $-(h/2)\psi$ in Mindlin. Energies:
  bending in both planes, St-Venant torsion, shear on both axes, translational and rotary
  inertia, the curved-beam terms.
- **The foot is a line.** The plate is sampled along the glue curve (`bp_model.rows_at`), so the
  foot's 28 mm width is not modelled: under a real rigid foot the plate moves rigidly across that
  width. It matters where the plate's bending wavelength nears the width. On the stand-in at
  20 kHz the Kirchhoff wavelength is 56-60 mm (about twice the foot; the bare plate between ribs
  33-64 mm), but Mindlin's modes near the top of the band have 26.5-28.5 mm (smeared) and
  11.6-12.6 mm (bare) (3.2; `fix2/out/derived2.txt`, 2.): about the foot's width or less. A
  meshed solid bridge at M10 removes this idealization.
- **Amended 2026-12-23: the foot has its width** (approved under the owner's permission of that day).
  It goes with the mean of the surface under it, 28 mm wide under the treble bridge and 32 mm under
  the bass bridge, up and down and in the plane alike, and tilts with the surface's mean slope across
  it (`tools/bdsmtools/fem/bridged_board.py`; five Gauss points across). So the glue presses evenly over
  the width, which is the softest foot of that width: a rigid one presses harder at its edges.
  - *Why.* A line has no limit: every shorter wave that the basis lets in adds to its give. On
    Mindlin's plate the give at rest of F#1's place across the strings grows from 274 to 301 and
    334 nm/N as the basis goes from 12 to 16 and 21.6 kHz; with the width from 252 to 264 and 270.
    Not every place has settled as well: across, C4's still grows by 6% in the last step
    (`artifacts/m3/full-board/glue/foot_conv.log`).
  - *What it changes,* against the line, on the plate of 2026-12-23: along the normal 1-8% less
    conductance from 1 kHz up; across, half for the bass at 800 Hz, up to 38% less for E2 to B4 at
    2.5 kHz and 15% less for C5 to C8 at 4 kHz, where the bridges rock.
- **Amended 2026-12-23: the strings press at their front pins, and the bridge pins have their weight**
  (approved under the owner's permission of that day).
  - *The place.* A string ends at the first of its two bridge pins, some 9 mm before the bridge's
    middle line, and there the bridge's rocking adds to its motion up and down. For an endless bridge
    on an endless plate, a model of its own (`artifacts/m3/full-board/glue/endless/`), the conductance
    along the normal is there 1.06, 1.3, 1.4 and 1.5 times that on the middle line in the treble at 2,
    4, 8 and 16 kHz, 1.04 to 1.2 times in the middle of the keyboard, and within 5% in the bass.
  - *The weight.* Two steel pins for each string, counted from their size: 25 mm long, 2.5 mm thick on
    the bass bridge and 2.2 mm on the treble bridge (numbers 8 and 7 of a maker's list; which stands
    where is an estimate). Each weighs 0.9 and 0.7 g more than the maple in whose place it is: 0.08 and
    0.19 kg per metre of bridge.
  - *With both at zero* a table is, bit for bit, what it was without them
    (`test_without_its_pins_a_table_is_the_one_before_them`).
  - *Both together* on a board computed to 3 kHz (`glue/pins_effect_3000.txt`): along the normal the
    treble's conductance is 0.80 to 0.94 of what it was at 500 Hz, 0.91 to 1.04 at 1 kHz and 0.85 to
    0.88 at 2 kHz; the pins' weight takes away and the place gives, the more the higher.
- **Timoshenko, not Euler-Bernoulli.** Maple's $E/(kG)$ is 13.5 and the section is 25 mm tall:
  Euler-Bernoulli's bending stiffness is 1.15, 1.32, 1.73, 2.9, 6.7 and 10.8 times the
  Timoshenko beam's at 1, 2, 4, 8, 16 and 21.6 kHz, where the bridge's wavelength is 5.3 cm
  (`out/timoshenko_vs_euler.txt`).
- **Wood and sizes, placeholders.** Sugar maple from the Wood Handbook (FPL-GTR-282, ch. 5,
  https://research.fs.usda.gov/download/treesearch/62244.pdf): Table 5-3a at 12% moisture gives
  specific gravity 0.63 and modulus of elasticity 12.6 GPa; Table 5-1's footnote raises the
  bending modulus by 10% for $E_L$; Table 5-1 gives $G_{LR}/E_L$ = 0.111 and $G_{LT}/E_L$ = 0.063
  (read in the PDF's text by the check, `check2/py/pdftext.py`). Hence 706 kg/m³
  (0.63 × 1.12 × 1000), $E_L$ 13.9 GPa, $G$ 1.21 GPa (the mean of $G_{LR}$ and $G_{LT}$), loss
  0.01 (an estimate). Treble 28 × 25 mm (the stand-in's 25 mm cap height;
  Ege, Boutillon and Rébillat give 3-4 cm high and 2.5-3.5 cm wide,
  https://ar5iv.arxiv.org/html/1212.2323), bass 32 × 50 mm. No pins in the modal runs (their
  0.3 kg/m, an estimate, enters only the sensitivity below).
- **Tried 2026-12-23: a concert grand's bridges, 31.5 × 38 mm in the treble and 31.5 × 52 mm in the
  bass. The plate keeps the sizes above** (decided under the owner's permission of 2026-12-23 for
  minor changes). The other size is an option of the generator, `--bridges 31.5x52 31.5x38`, and
  belongs to the concert grand's own computed board (ADR-0010).
  - *Where that size comes from.* The width is measured, 31 to 32 mm (N. Plath, *From Workshop to
    Concert Hall*, dissertation, Hamburg 2019, p. 23). The heights follow from the weight of both
    bridges, 3.15 kg before their tops were planed (its Table 6.2): 42 and 57 mm, less 4 to 5 mm for
    the planing, so 3 mm either way.
  - *What it changes.* The bridge is harder to move from F2 up; on the bass bridge next to nothing
    changes. 1 / mean Re $Y$ where the strings press, in kg/s, medians over the keys (modes to
    9.5 kHz; with the 236 strings of a Steinway B: Bogucki, Włodarczyk, Nurowski, Archives of
    Acoustics 50(3), 2025, https://doi.org/10.24425/aoa.2025.154818, CC BY 4.0):

    | Keys | Treble bridge | 200-500 Hz | 500-1000 | 1000-2000 | 2000-3000 | 3000-5000 | 5000-8000 |
    | --- | --- | --- | --- | --- | --- | --- | --- |
    | F2 to B3 | 28 × 25 mm | 1,424 | 1,349 | 1,560 | 1,500 | 1,570 | 1,627 |
    | | 31.5 × 38 mm | 1,890 | 1,986 | 2,413 | 2,469 | 2,564 | 2,588 |
    | C4 to B5 | 28 × 25 mm | 1,663 | 1,536 | 1,549 | 1,508 | 1,574 | 1,621 |
    | | 31.5 × 38 mm | 2,217 | 2,114 | 2,386 | 2,509 | 2,584 | 2,589 |

  - *Why the lower bridge stays.* The plate stands for a Steinway B, a piano of 2.11 m, and what
    speaks for the taller bridge was measured on concert grands. A ribbed board scaled to the smaller
    piano with ADR-0010's programs has 1,690 kg/s from F2 to B3 and 1,570 from C4 to B5 between
    200 Hz and 1 kHz, where the concert grand has 2,000 and 1,910. So from C4 up the lower bridge is
    right within 6% and the taller one 35 to 41% too hard to move; below, the one is some 18% too
    easy and the other 15% too hard. Above 1.5 kHz the decays of two recorded grands ask for about 1,500 from C3 to B5
    (Steinway B, University of Iowa Musical Instrument Samples; Yamaha C5, Salamander Grand Piano V3,
    Alexander Holm, CC BY 3.0), which is what the lower one has. And ADR-0012's plate was chosen by
    ear with it.
  - *What speaks for the taller one.* Against the bridges of two concert grands, measured as 1 /
    mean level of $|Y|$ (Plath's in its rim, 200 Hz to 5 kHz; Conklin's, 200 Hz to 3 kHz), the lower
    bridge is 5.8 dB too easy to move at F2, 7.1 at C6 and 6.9 at E2, the taller one 3.6, 4.2 and
    6.8. At B3 they are 2.3 and 2.0 dB off. A smaller piano explains some 2 dB of that. The rest a
    smooth plate with one stiffness cannot give at every place at once. At B3 from 3 to 5 kHz the
    taller one is 4.8 dB too hard to move and the lower one right (0.7 dB): a real bridge gives way
    again up there. Maple is not rigid across its height, and a real board has a thin panel between
    its ribs; which of the two it is has not been tested.
    (`artifacts/m3/full-board/glue/bridge_sizes.md`.)
- **Checks.** A negligible bridge leaves the stand-in's modes unchanged to $2\cdot10^{-13}$; the
  Euler-Bernoulli limit matches direct line integrals to $1.3\cdot10^{-3}$ and
  $3.6\cdot10^{-3}$; the Timoshenko softening matches the infinite-beam formula to 0.4-0.6% at
  wavenumbers of 43-130 rad/m and to 5.8% at 21.7 rad/m (0.9416; `out/test_model.txt`).
  Convergence, Kirchhoff (`out/conv_basis.txt`, `conv_knots_owncut.txt`): twice against three
  times the cap, frequencies 0.13% (median), vertical band conductance 0.2% (1.1-1.2% at the
  95th percentile), rocking 0.6-1.9% (3.4-5.5%); at 1.5 times, 0.4-0.7% (2.1-2.4%) vertical;
  knots and the own-mode cut within $3\cdot10^{-5}$.
- **Convergence, Mindlin** (vertical band conductance at the landing points, median (95th
  percentile) in the 0.1-4, 5-10 and 12.5-20 kHz bands). `out/mindlin_conv.txt` compared the
  1.0x table with the 1.1x one: 0.2% (0.8%), 0.5% (1.2%) and 1.2% (21.8%). A 1.0x basis ends at
  the cap, so that bounds the 1.0x table's error, not the 1.1x table's. The previous version
  (`fix2/`) ran a 1.25x table (13 676 plate functions, 469 s and 12.3 GB on the loaded machine;
  `fix2/out/mindlin_conv125.txt`): against it the 1.1x table differs by 0.2% (1.1%), 0.6% (1.2%)
  and 0.9% (2.1%), rocking 0.7% (4.8%), 0.5% (2.2%) and 0.2% (0.7%); the 1.0x table by 2.6%
  (22.8%) at 12.5-20 kHz. The landing points' medians agree within 1%
  (`fix2/out/mindlin_summary125.txt`). A 1.5x reference (about 24 GB) did not fit beside the
  other work on this 32 GB machine; until it runs, the 12.5-20 kHz Mindlin numbers carry the
  1.1x-to-1.25x step (about 1-2%) as their shown error, not a converged one.
- **The coupled table** (`out/coupled_modes_stats.txt`, `mindlin_modes_stats.txt`): 3496
  (bound B) and 3545 (bound A) modes below 21.6 kHz, against the bare stand-in's 3433; with
  Mindlin 9264 (9289 on the 1.25x basis). The first mode falls from 36.45 to 34.45 Hz (B). The
  bridge holds a median 3.4-6% of a mode's strain energy. Generation for the 48 kHz cap on the
  loaded machine: about 2 min and 5 GB (Kirchhoff), 3.5 min and 8.5 GB (Mindlin, 1.1x); for
  96 kHz's cap see 6.8 (the Mindlin solve does not fit this machine). The tables keep coupled
  modes to 32 kHz (5093-5276 modes on the bare board, B and A), so the 96 kHz renders below ran
  with modes to 0.33 fs, not 0.45 fs: no 96 kHz table to the cap exists yet.

**The glue line: two bounds, not the board.** How much of the board bends with the bridge
(composite action) depends on the board's in-plane stiffness at the glue line, which the model
does not carry. It brackets it:

- **B:** the board's membrane holds its mid-plane ($u_0 = 0$, the kinematics of today's rocking
  port), so the foot moves with the board's top surface and the bridge bends about the board's
  mid-plane: $EI_\text{eff} = EI + EA\,e^2$ = 6.55 $EI$ with $e$ = 17 mm (half the board plus half
  the bridge; `py/test_model.py`, `composite.py`). About the glue line ($e$ = 12.5 mm) it would
  be 4.0 $EI$ (`fix2/out/derived2.txt`, 3.).
- **A:** no axial coupling; the bridge bends about its own centroid.
- Both idealize the board's in-plane stiffness, B as infinite and A as zero. The accurate model
  keeps the board's membrane degrees of freedom, as a shell FEM does (Q8).
- **Where the truth lies, as far as an estimate shows.** A partial-interaction estimate (an
  infinite membrane in series with the bridge's axial stiffness, no edges; `out/composite.txt`)
  gives the composite fraction $\chi$ ($EI_\text{eff} = EI + \chi EA\,e^2$) at 0.1, 0.25, 0.5, 1,
  2, 4, 8 and 16 kHz:

  | Direction, in-plane stiffness | 0.1 | 0.25 | 0.5 | 1 | 2 | 4 | 8 | 16 kHz |
  | --- | --- | --- | --- | --- | --- | --- | --- | --- |
  | C5, the board alone | 0.42 | 0.30 | 0.22 | 0.15 | 0.10 | 0.06 | 0.03 | 0.01 |
  | C5, the board and the ribs' in-plane area (an estimate) | 0.56 | 0.43 | 0.33 | 0.24 | 0.16 | 0.10 | 0.06 | 0.03 |
  | C7, the board alone | 0.29 | 0.19 | 0.13 | 0.09 | 0.06 | 0.03 | 0.01 | 0.00 |
  | C7, the board and the ribs | 0.50 | 0.38 | 0.29 | 0.21 | 0.14 | 0.09 | 0.05 | 0.03 |

  The strings see the conductance, not $\chi$, and it does not follow $\chi$ linearly. With the
  bridge's axial stiffness scaled by $\chi$ in the analytic reference (`py/infinite.py`, imported
  unchanged; `fix2/py/partial_composite2.py`, `fix2/out/partial_composite2.txt`; the check's
  `check2/out/partial_composite_conductance.txt` for C5), the partial-composite conductance at the
  landing point sits, as a share of the way from A to B, at 0.43-0.69 at 250 Hz, 0.35-0.61 at
  500 Hz, 0.27-0.53 at 1 kHz, 0.20-0.44 at 2 kHz and 0.04-0.37 from 4 to 16 kHz (C5 and C7, both
  rows). As conductance ratios: A is 1.18-1.30 times the partial value at 250 Hz, 1.10-1.20 at
  1 kHz, 1.06-1.15 at 2 kHz and 1.01-1.10 from 4 to 16 kHz; the partial value is 1.15-1.35 times
  B's at every frequency, so B's conductance is 13-26% below it (B/p = 0.74-0.87) and a
  board-dominated $T_{60}$ on B is 15-35% too long. So below about 1-2 kHz neither bound is close
  (A 10-30% high, B 13-26% low), at 250 Hz they miss about equally, and from about 2 kHz A is
  within 15% while B stays 14-26% low. The estimate is itself an idealization (an infinite
  membrane, the bridge's free wavenumber).
- Between the bounds' own tables single partials' $T_{60}$ move 0.44-1.66 times (A's renders
  against B's predictions, geometric-mean deviation ×1.38; `fix2/out/headline_unc.txt`).
- **Built 2026-12-23: the glue line is computed** (Q8; `tools/bdsmtools/fem/sheet_functions.py` and
  `bridged_board.py`; evidence in `artifacts/m3/full-board/glue/`).
  - *The model.* The board also stretches and shears in its own plane, as a flat orthotropic sheet:
    the wood's own moduli (Sitka spruce, 11 and 0.8 GPa, shear 0.7 GPa; not the plate's, which stand
    for ribs and outline too), the ribs' section along them, the board's mass, all four edges held by
    the rim. The bridge's foot goes with the sheet's motion and with the lean of the plate's normal.
  - *The functions.* The sheet's own modes to 1.1 times the cap, and beside them the static answers
    of all the higher ones (up to 400 rad/m) to 1 cm wide pulls along the feet and to the rim: a
    foot that pulls below the resonances of short waves meets their springs, and without them the
    sheet would be much too stiff. That makes 3,606 functions for 48 kHz's cap (2,838 modes, 768
    answers) instead of the 1.3-2.2·10⁴ of Q8's estimate, and 14,119 in all with the plate's and the
    bridges', so no reduction with the glue line as interface was needed.
  - *Checked* against a sum of other functions (the first 40 modes of the sheet in its rim, within
    0.14%), against closed forms (a pull along a line, at rest and not, within 0.1%, 0.5% for waves
    of 7 cm) and against the theory of two beams joined by a spring (Newmark's: 0.1%). For bends of
    3, 10 and 30 half waves the composite fraction is 0.44, 0.20 and 0.12: the bridge is 3.5, 2.1 and
    1.7 times as stiff as by itself, where a held foot would make it 6.5 times as stiff.
  - *What the strings see:* conductance at their places over bound A's, median over the keys (the
    plate of 2026-12-23, modes to 16 kHz, the foot with its width in all three, the strings on the
    middle line and no pins; `glue/sheet_bands.txt` has every third of an octave):

    | | 315 Hz | 800 Hz | 1 kHz | 1.26 kHz | 1.6 kHz | 2 kHz | 2.5 kHz | 3.2 kHz | 5 kHz | 8 kHz | 12.7 kHz |
    | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
    | along the normal, C5-C8: B | 0.59 | 0.79 | 0.89 | 0.73 | 0.72 | 0.77 | 0.83 | 0.84 | 0.93 | 1.02 | 1.07 |
    | **computed** | 0.91 | 0.82 | 0.95 | 0.93 | 0.89 | 0.96 | 0.95 | 0.98 | 1.01 | 1.03 | 1.05 |
    | across, C5-C8: B | 0.42 | 0.56 | 0.59 | 0.63 | 0.57 | 0.59 | 0.66 | 0.72 | 0.79 | 0.77 | 0.64 |
    | **computed** | 0.61 | 0.54 | 1.83 | 1.89 | 1.26 | 2.09 | 1.29 | 1.17 | 0.96 | 1.01 | 0.31 |
    | across, E2-B4: B | 0.81 | 0.93 | 0.94 | 0.94 | 0.96 | 0.96 | 0.99 | 0.98 | 0.99 | 0.98 | 0.89 |
    | **computed** | 0.87 | 1.45 | 3.06 | 1.51 | 1.49 | 1.41 | 1.24 | 0.96 | 0.93 | 0.99 | 0.83 |

    Along the normal the computed board is within 11% of A from 1.6 kHz up, as the estimate above
    said, and between the bounds below. Across, it leaves both: three times A's at 1 kHz for E2 to B4,
    1.3 to 2.1 times from 1 to 2.5 kHz for the treble, 1.7 times at 800 Hz for the bass. There the
    board swings in its own plane, which neither bound can show, and takes more from the strings'
    horizontal motion: to first order that dies away in two thirds to three quarters of the time
    around 1 kHz and in 0.8 to 0.9 of it up to 2.8 kHz, so the aftersound is shorter. (For the motion
    across, A and B are no bounds anyway: they differ in $EA$ alone, and in both the foot goes along
    with the surface in its mass, in the shear and in the cap's motion.)
  - *Not in it:* the panel under the bridge gives in shear through its thickness more than the plate
    with its ribs smeared does, so the foot can slip a little. Estimated: 3-6% more conductance along
    the normal in the top two octaves from 0.5 to 4 kHz, 5-27% more across from 2 to 8 kHz. And the
    ribs sit on one side of the panel, which couples its bending with its stretching.
  - *Cost.* 28% more modes to 16 kHz (5,622 against 4,397); nothing else at run time.
  - The two bounds stay as options of the generator (`--foot held`, `--foot sliding`), to compare;
    renders and tests use the computed board.
- ADR-0002 4.2 (item 3) left the board's in-plane motion out of the horizontal port, with an
  infinite-plate bound of 1-10% of the vertical conductance at 0.1-1 kHz. With an explicit bridge
  the same membrane also decides how the bridge's foot is held.

**What a string sees at its landing point** (vertical $R\,\mathrm{Re}\,Y$, $R$ = 378.9 kg/s,
third-octave band means, median over every key C5-C8, MIDI 72-108; `out/summary_admit_K2.txt`;
figure `out/conductance_C5_C7_C8.png`):

| Port | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 12.5 kHz | 16 kHz | 20 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| bare board, landing point (4.3's reference) | 1.14 | 0.97 | 1.14 | 1.04 | 1.01 | 0.98 | 0.99 | 1.00 | 0.99 |
| bare board, segment line average (full, fullc) | 1.04 | 0.47 | 0.44 | 0.41 | 0.24 | 0.19 | 0.15 | 0.14 | 0.12 |
| bare board, segment centre (fullp) | 1.24 | 0.65 | 0.89 | 1.14 | 0.89 | 0.96 | 0.96 | 0.98 | 1.00 |
| bridge, landing point, B | 0.38 | 0.25 | 0.24 | 0.20 | 0.19 | 0.18 | 0.17 | 0.17 | 0.16 |
| bridge, landing point, A | 0.45 | 0.35 | 0.34 | 0.29 | 0.24 | 0.23 | 0.21 | 0.22 | 0.21 |
| bridge, segment line average, B | 0.39 | 0.20 | 0.16 | 0.11 | 0.07 | 0.02 | 0.015 | 0.012 | 0.008 |
| bridge, segment centre, B | 0.42 | 0.23 | 0.20 | 0.15 | 0.18 | 0.18 | 0.17 | 0.17 | 0.16 |

The same as ratios to the bridge's landing point, bound B and bound A: per band, the median over
keys of each key's ratio (B: `out/summary_admit_K2.txt`, collected in `finish/out/derived.txt`,
2.; A: the same port rows against A's landing point, `fix2/py/ratios_refA.py`,
`fix2/out/ratios_refA.txt`, which also reproduces B's):

| Port, against | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 12.5 kHz | 16 kHz | 20 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| bare board, landing point, against B | 3.1 | 3.2 | 4.8 | 5.2 | 5.4 | 5.5 | 5.7 | 6.0 | 6.2 |
| the same, against A | 2.1 | 2.4 | 3.1 | 3.6 | 3.9 | 4.4 | 4.7 | 4.5 | 4.7 |
| bare board, line average (full, fullc), against B | 3.1 | 2.1 | 2.8 | 1.8 | 1.36 | 1.08 | 0.88 | 0.81 | 0.75 |
| the same, against A | 2.3 | 1.5 | 1.7 | 1.3 | 1.04 | 0.87 | 0.70 | 0.61 | 0.58 |
| bare board, centre (fullp), against B | 3.6 | 2.9 | 4.4 | 5.2 | 5.4 | 5.3 | 5.6 | 5.8 | 6.3 |
| the same, against A | 2.6 | 2.0 | 3.0 | 3.7 | 3.9 | 4.4 | 4.5 | 4.4 | 4.8 |
| bridge, line average, B, against B | 0.94 | 0.93 | 0.86 | 0.66 | 0.41 | 0.13 | 0.08 | 0.07 | 0.05 |
| bridge, line average, A, against A | 0.91 | 0.74 | 0.72 | 0.46 | 0.19 | 0.10 | 0.05 | 0.07 | 0.03 |
| bridge, landing point, A, against B | 1.41 | 1.43 | 1.59 | 1.42 | 1.36 | 1.23 | 1.23 | 1.31 | 1.31 |

- **On the stand-in the bridge sets what a treble string sees above about 1 kHz.** At the
  landing points the conductance is 0.16-0.24 of $1/R$ (B) or 0.21-0.34 (A) from 1 to 20 kHz,
  4.8-6.2 times (B) or 3.1-4.7 times (A) below the bare board's landing point (2.1-6.2 from
  250 Hz). An independent analytic reference, an infinite Timoshenko bridge on the infinite plate
  (`py/infinite.py`, `out/infinite.txt`), gives 0.24, 0.20, 0.19, 0.18 and 0.16 at 1, 2.5, 4, 10
  and 20 kHz (B); the modal medians agree with it within 6% from 1 to 20 kHz (11% for A). The
  bridge alone gives 0.31 falling to 0.19 over the same range with B, and 0.27-0.46 with A
  (lowest at 10 kHz): the board lowers it by 13-16% (B) and 14-29% (A) from 2.5 kHz.
- **Measured bridges, up to a few kilohertz.** Band-mean $|Z|$ at the landing points is
  940-2070 kg/s (B) and 790-1590 kg/s (A) from 250 Hz to 16 kHz, against 345-406 kg/s on the
  bare board (278 kg/s in the 125 Hz band; `out/impedance_magnitude.txt`,
  `check4/out/derived4.txt`, 7.). Measured on uprights: about $10^3$ kg/s at 100 Hz,
  falling from there (Wogram's lecture page,
  https://www.speech.kth.se/music/5_lectures/wogram/inputimp.html; Ege and Boutillon read his
  curve as about $10^3$ kg/s on average from 100 Hz to 1 kHz,
  https://ar5iv.arxiv.org/html/1210.5688); 1-2·10³ kg/s at the bridge near a rib and
  0.6-0.7·10³ kg/s elsewhere on the board between ribs, below about 700 Hz (Giordano, as reviewed
  there; the review puts the factor of 2-3 between the two down to the bridge's added stiffness,
  re-read for the fifth version). The bridge model is of the measured size at the bridge
  (790-2070 kg/s from 250 Hz to 16 kHz, 794-1414 kg/s at 250-500 Hz): the bridge explains the
  stand-in's gap to the at-bridge values. The bare stand-in, without a bridge, sits below even
  the between-rib values (385-406 kg/s at 250-500 Hz against 600-700 kg/s). Neither the boards'
  sizes nor the bridge's mass and mode count explain that gap: per unit area the two boards'
  modal densities differ by 1.1 times (3.2), and the point impedance $R = 4M/n$
  ($8\sqrt{D\rho h}$ for an isotropic plate) does not depend on the area; adding the stand-in
  bridge's 1.64 kg (+10.7% of the board's 15.32 kg) and its 1.8-3.3% more modes moves $R$ by
  1.07-1.09 times (`check3/out/derived3.txt`, 1.). Its cause is open.
- **Measured bridges above about 2.5-3 kHz.** There the measured impedances fall: Giordano's at
  the bridge in a step above about 2.5 kHz; Wogram's, on his lecture page, by about 6 dB per
  octave above 1 kHz to 10 kg/s at 10 kHz (Ege and Boutillon read his curve as 5 dB per octave
  to 160 kg/s); and Ege and Boutillon expect the bridge and between-rib curves to meet at about
  200-300 kg/s, the plain board's characteristic impedance, above 10 kHz (same review). The cause
  is debated: Weinreich took Wogram's fall for a springy measurement artefact, Giordano suggested
  that Wogram's impedance head decoupled from the board, and Boutillon and Ege offer the rib
  spacing as a possible explanation of the fall at the bridge above about 3 kHz
  (https://ar5iv.arxiv.org/html/1305.3057). Two cautions. These are magnitudes, and a springy
  (reactive) part changes pitch, not decay. And the stand-in cannot show waves confined between
  ribs: its ribs are smeared and its bridge's cross-section is rigid. The treble above a few
  kilohertz is therefore the least settled part of this result: if the fall is real and
  resistive, the landing-point conductance there is several times the model's. M10's mesh
  (explicit ribs, the bridge as a solid) and measured mobilities settle it (section 10, risk 2).
- **Size, pins and section** (the analytic reference, bound A, `out/variants_infinite.txt`), at
  1, 4 and 20 kHz: 28 × 25 mm gives 0.34, 0.25 and 0.24; with 0.3 kg/m of pins 0.28, 0.19 and
  0.19; 30 × 35 mm with pins 0.19, 0.14 and 0.15; 22 × 22 mm 0.44, 0.34 and 0.30. Real sizes with
  pins sit 4-7 times below the bare landing point.
- **Segments on a real bridge.** The bridge's own segment line averages fall to 0.41 (B) or 0.19
  (A) of the landing point at 4 kHz and 0.05-0.13 (B) or 0.03-0.10 (A) above 8 kHz: a 13-14 cm
  segment averages the bridge's bending waves. The segment centre gets the band medians right
  (0.94-1.00 with B, 0.87-1.07 with A) but puts each key 0-7 cm from its own point: per key
  0.26-2.0 (B) or 0.27-3.3 (A) times its conductance.
- **Rocking** (a horizontal force at the cap along $\hat h$, through the bridge's height): with
  the bridge 0.03-0.13 of $1/R$ up to 8 kHz and 0.40-0.50 at 12.5-20 kHz (B); A is 1.2-1.8
  times B. The bare board's rigid lever ($s_r\ell\,\hat h\cdot\nabla\phi$, ADR-0002 4.2) grows
  with $k^2$ to 6.3 at 20 kHz, 2.7-19 times the bridge's with B and 2.4-10 times with A; its line
  average is 0.5-4.6 (B) or 0.3-1.9 (A) times, its centre point 2.8-21 (B) or 2.2-11 (A) times.
  In the top treble $\hat h$ lies nearly along the bridge, so the cap's horizontal motion there
  is the bridge's bending, not its twist. With B the bridge's own axial-shear resonance (the cap
  sliding over a held foot) carries the rocking above about 12 kHz: $c_s/(4h_\text{br})$ with the
  printed $c_s = \sqrt{\kappa G/\rho}$ = 1209 m/s is 12.1 kHz treble and 6.0 kHz bass
  (`fix2/out/derived2.txt`, 4.; `out/timoshenko_vs_euler.txt` printed 13.1 and 6.5 kHz, computed
  with $\sqrt{G/\rho}$ = 1307 m/s).
- **The band below 1.6 kHz** (the check's issue 8). From 250 Hz to 1 kHz the bare landing point
  is 3.1-4.8 (B) or 2.1-3.1 (A) times the bridge's, the bare line average 2.1-3.1 (B) or 1.5-2.3
  (A) times, the bare centre 2.9-4.4 (B) or 2.0-3.0 (A) times. So the bridge moves the in-band
  conductance far more than the choice between line average and centre point did (up to +4.6 dB
  at 1.6 kHz, 4.1). On the mid-range partials (C5, F#5, C6; 0.52-3.19 kHz) the bridge's
  landing points ring 1.02-3.30 times as long as fullc with B (median 1.49) and 0.78-2.39 times
  with A (median 1.40) (`fix2/out/tables_unc.txt`; the third version's 1.03-3.32 and
  0.80-2.40 came from the old projection). C6's fundamental: today 1.09 s, fullc 2.17 s, the
  bridge 2.54 s (A) to 3.23 s (B).
- **The bass bridge** (32 × 50 mm, vertical only, not rendered; `out/bass_keys.txt`): about 1.0
  of $1/R$ on the bare board against 0.09-0.18 (B) and 0.11-0.28 (A) from 250 Hz to 8 kHz.
- **The check's Euler bound is superseded.** `check/out/bridge_beam.txt` bounded the bridge
  alone as an infinite Euler beam with the bridge's own bending stiffness: at most 0.31-0.11 at
  2-16 kHz. Euler-Bernoulli overstates a 25 mm maple bridge's bending stiffness 1.3-6.7 times over
  that range, so its bound is low at high frequency; the Timoshenko bridge alone with the same
  stiffness (bound A) gives 0.27-0.33 at 2.5-20 kHz (0.19-0.24 with B's composite stiffness;
  `out/infinite.txt`).
- **Mindlin with the bridge** (`out/mindlin_summary.txt`, `infinite_mindlin.txt`): the bare
  Mindlin board's landing points grow with its modal density, 1.09 of $1/R$ at 1 kHz to 4.18 at
  20 kHz; with the bridge (B) they stay at 0.20-0.27, 4.1-15 times lower and 20-70% above
  Kirchhoff's from 4 to 20 kHz (the 1.25x table: the same within 1%). The bare Mindlin board's
  rigid lever reaches 100 at 20 kHz; with the bridge 0.03-0.54.

**Coherence along the bridge** ($\gamma = \langle\mathrm{Re}\,Y_{12}\rangle/
\sqrt{\langle\mathrm{Re}\,Y_{11}\rangle\langle\mathrm{Re}\,Y_{22}\rangle}$, vertical; a unison's
antiphase mode loses $c\langle\mathrm{Re}\,Y\rangle(1-\gamma)$; medians over the keys
[minimum]; `out/coherence_K2.txt`, `key_coherence.txt`, `headline.txt`; figure
`out/coherence_4mm_13mm.png`):

| Points | 250 Hz | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 16 kHz |
| --- | --- | --- | --- | --- | --- | --- |
| a unison's strings, 4 mm apart (an estimate of the spacing), B | 1.00 | 1.00 | 1.00 | 0.99 | 0.98 [0.94] | 0.96 [0.83] |
| the same, A | 1.00 | 1.00 | 0.99 | 0.99 | 0.97 [0.88] | 0.89 [0.65] |
| the same, bare board | 1.00 | 1.00 | 0.99 | 0.98 | 0.97 | 0.94 |
| neighbouring keys (14.5 mm along the bridge), B | 1.00 | 0.99 | 0.98 | 0.94 [0.86] | 0.84 [0.71] | 0.59 [0.24] |
| the same, A | 0.99 | 0.97 | 0.94 | 0.88 [0.78] | 0.68 [0.45] | 0.19 [−0.28] |
| keys 3 apart (43.5 mm), B | 0.97 | 0.91 | 0.78 | 0.55 | −0.08 | −0.73 |
| keys 10 apart (146 mm, about one segment), B | 0.61 [0.19] | 0.19 | −0.47 | −0.53 | 0.42 | −0.38 |

- **A unison moves together.** 4 mm apart, $\gamma$ stays at 0.89-1.00 in median to 16 kHz on
  either bound, and the antiphase mode's bridge loss stays below 10% of the string's own loss in
  every band and key on both bounds (on the bare board it passes 10% from 1.6-5 kHz).
- **Keys do not.** Between neighbouring keys the median $\gamma$ crosses 0.9 between 4 and 8 kHz
  (B) and 2 and 4 kHz (A); at a key's width (13.2 mm) the first band below 0.9 lies between 2.5
  and 8 kHz (B) and 1.25 and 4 kHz (A), depending on the key. Ten keys apart, about one segment,
  $\gamma$ is 0.61, 0.46 and 0.19 at 250, 500 and 1000 Hz (B). A segment port gives its 3-33
  strings one velocity ($\gamma$ = 1), so it fails from about 250-500 Hz: ADR-0002 4.7's known
  limit, now measured with a bridge. The Mindlin board gives the same up to 8 kHz
  (`out/mindlin_key_coherence.txt`).
- **Per key against per string** (unison 3, matched modes; redone on the corrected predicted
  modes, `fix3/py/unison3_unc.py`, `fix3/out/unison_per_key_vs_string_unc.txt`): one port pair
  per key keeps the unison modes' predicted $T_{60}$ within 0.96-1.05 (B) and 0.93-1.08 (A) of
  per-string ports and the measured ones within 0.96-1.04 and 0.93-1.07 (5-95%; modes above
  −30 dB), and the prompt within 0.94-1.08 (the summed pickups' fit, no projection), but moves
  the weakly excited modes' levels. Without C8's third partial they move by −1.2 to +0.4 dB
  (vertical) and −3.0 to +1.6 dB (horizontal) on B, −1.7 to +2.4 and −4.1 to +3.9 dB on A: within
  about ±4 dB (`check4/out/unison_levels2.txt`). The extremes are one weak mode each, the
  horizontal-like mode of C8's third partial (vertical share 0.12), 27.8 dB (B) and 23.3 dB (A)
  below its partial's strongest mode: +10.2 dB on B and +11.5 dB on A; A's vertical −5.5 dB is the
  same partial's mixed mode (vertical share 0.50) (`check4/out/unison_levels.txt`). That partial
  is where the projection's predicted modes are least accurate (they come from the continuous
  weak 2×2, while the strings' warp moves its board-loss term 23%), and its level changes moved
  by 10-15 dB between projections: −4.9 to +0.3 dB (B) and −11.3 to +5.8 dB (A) on the study's,
  +10.2 and +11.5 dB on the corrected one (`check4/out/unison_levels2.txt`). A projection on the
  engine's discrete modes, or A7's two-stage analysis, settles it (open items, section 12).
  Whether any of it is audible is untested. (The study's projection on `t60.py`'s double-counted
  modes gave 0.94-1.07 and 0.88-1.11 predicted, and −1.4 to +1.2 and −4.9 to +1.6 dB on B, −11.3
  to +5.8 and −13.6 to +2.9 dB on A, `out/unison_per_key_vs_string.txt`.)

**The engine with each port model** (`src/mk.cpp`: `BridgeKey`'s assembly with each string on
its own port pair of a board table, warp-compensated port and mic weights; C5, F#5, C6, C7, C8;
one string and three; velocity 90; 3 s; 48 kHz; 72 renders, 0 Newton failures). Each render's
pickups are projected on the predicted modes of a weak-coupling 2×2 problem per partial (vertical
and horizontal), and each mode's $T_{60}$ is fitted (`py/t60.py`).

- **The predictions, corrected.** `t60.py` predicted with the compensated weights and the
  continuous mobility, which overstates each mode's conductance by $1/\cos^2(\pi f_n/f_s)$ (4.2):
  the engine's compensated modes already have the continuous conductance. Its vertical-like modes
  therefore seemed to decay too slowly, increasingly with frequency (measured over predicted, in
  median: 1.01 below 3 kHz, 1.06 at 3-6 kHz, 1.17 at 6-10 kHz, and 1.09-3.00 at C8's third
  partial, 13.5 kHz; `fix2/out/own_pred_bands.txt`; the second check's issue). `fix2/`
  recomputed every prediction with the tables' own weights and projected on those modes
  (`fix2/py/own_pred_unwarped.py`, `headline_unc.py`; the physics study's functions, imported
  unchanged). That removed the double count but not all of the rate dependence. Against those
  corrected continuous predictions the 48 kHz renders (all 99 partials: the 90 unison-1 partials
  of the six port models and C8 rendered again on three tables; 15 of them at 6-10 kHz and 9 at
  10-20 kHz) lost 0.94 (0.90-1.05) of the predicted board loss at 6-10 kHz and 0.83 at
  10-20 kHz, and C8 alone at 96 kHz (3 partials in each band) 1.03 and 0.98
  (`fix2/out/own_pred_unwarped.txt`; `check4/out/derived4.txt`, 6.). C8 alone at 48 kHz lost
  0.89-0.93 at 8.6 kHz and 0.80-0.88 at 13.5 kHz (`check3/out/boardloss_48_96.txt`; the third
  check's issue). The rest is the strings' side of the coupling (4.2). The fifth version
  (`fix3/`) predicts each partial from the coupled string and table solved exactly as the engine
  discretizes them, the engine's own prediction (`fix3/py/dcmodel.py`), and from the continuous
  system solved the same way. The exact continuous solution's board loss is 0.93-1.03 of
  `fix2/`'s weak-coupling 2×2 (5-95%: 0.96-1.02; `fix3/out/boardloss_all.txt`); put the other
  way, the weak 2×2 is 0.98-1.08 of the exact (5-95%: 0.99-1.04), overstating the loss by up to
  7.6% (`check4/out/derived4.txt`, 5.).
- **The analysis's own bias.** `t60.py`'s fit (from the envelope's peak, after a heterodyne
  filter of bandwidth min(100 Hz, $f_1/8$): 65.4 Hz at C5, 92.5 Hz at F#5, 100 Hz above) shortens a
  clean decay's $T_{60}$ by a factor that depends on the $T_{60}$ and on that band, at any
  frequency and rate. At 100 Hz it is 0.950 at 0.1 s, 0.977 at 0.2 s, 0.993 at 0.5 s and 0.998 at
  1.5 s (`fix3/py/fit_bias.py`, `fix3/out/fit_bias.txt`); at C5's 65.4 Hz it is 0.977 at 0.3 s
  against 0.986 at 100 Hz, and 0.995 at 1 s against 0.997 (`check4/out/bias_bw.txt`). Where the
  string dominates a decay, that bias is most of what looked like a board-loss error: the string
  alone on a near-rigid table fits 0.996-0.999 of its analytic $T_{60}$, and 0.9995-1.0002 once
  the bias is removed (`fix3/out/gate.txt`). Below, each measured $T_{60}$ is divided by the
  factor of a synthetic decay at its predicted $T_{60}$ ("bias-corrected"). `fix3/`'s gate used
  the 100 Hz band's factors; correcting each render at its own band changes no range of it
  (`check4/out/gate_bw.txt`), and Q6's gate corrects each render at its own band. The tables of
  $T_{60}$s further down are the raw fits.
- **C8's board loss at 48 and 96 kHz** (vertical-like modes; the board-loss term, measured rate
  minus the string's own, bias-corrected, over each prediction; `fix3/py/boardloss_all.py`,
  `gate.py`, `fix3/out/gate.txt`; the compensated renders are `fix3/src/mk_sc.cpp`'s, with the
  strings' coupling weights scaled by $x/\sin x$):

  | C8 partial | Table | Against the engine's own prediction, 48 / 96 kHz | Against the continuous system, 48 / 96 kHz | The same, the strings' coupling compensated | $(\sin x/x)^2$, 48 / 96 kHz |
  | --- | --- | --- | --- | --- | --- |
  | 1, 4.2 kHz | B | 1.02 / 1.01 | 0.98 / 0.99 | 1.01 / 1.00 | 0.975 / 0.994 |
  | | A | 1.00 / 1.00 | 0.97 / 0.99 | 1.00 / 1.00 | |
  | 2, 8.6 kHz | bare board | 0.99 / 1.00 | 0.89 / 0.97 | 0.99 / 1.00 | 0.899 / 0.974 |
  | | B | 0.98 / 0.99 | 0.88 / 0.97 | 0.98 / 0.99 | |
  | | A | 0.98 / 0.99 | 0.89 / 0.97 | 1.00 / 1.00 | |
  | 3, 13.5 kHz | bare board | 1.00 / 1.00 | 0.78 / 0.96 | 1.02 / 1.03 | 0.766 / 0.937 |
  | | B | 1.00 / 1.00 | 0.77 / 0.94 | 1.01 / 1.01 | |
  | | A (a mixed pair: both modes summed) | 0.94 / 0.99 | 0.72 / 0.93 | 0.93 / 0.99 | |

  For the unmixed vertical-like modes the engine does at both rates what its discrete equations
  predict; against the continuous system the treble loses at both rates what $(\sin x/x)^2$
  says, and the strings' compensation removes the difference between the rates (the third
  partial on B: 0.77 against 0.94 plain, 1.01 against 1.01 compensated). The two mixed pairs do
  not follow (`fix3/out/gate.txt`). A's third partial is 0.94 of its own prediction at 48 kHz
  against 0.99 at 96 kHz (pair sums 0.939 and 0.986), and 0.93 against 0.99 with the strings
  compensated (0.923 and 0.985). The bare board's first partial, a fully mixed pair that the
  projection does not resolve, is 0.83 and 0.94 of its own prediction, and 0.81 and 0.91 of the
  continuous one with the strings compensated. For A the cause is the tables: at the two rates
  they keep different coupled modes (to 21.6 kHz and to 32 kHz), so the pair mixes differently;
  its vertical-like mode's continuous board loss is 5.555 /s against 6.372 /s while the pair sum
  agrees within 0.3% (3.3; `adr0004/out/derived_adr0004.txt`, 3.). The measured third partial
  rang 4% (B), 12% (A) and 19% (bare board) longer at 48 kHz than at 96 kHz
  (`check3/out/boardloss_48_96.txt`). The strings' warp accounts for 4%, 5% and 17% of these
  ratios; the rest is the continuous predictions' own difference between the rates, 0.3%, 5.9%
  and 1.7%, the mode sets again (`check4/out/derived4.txt`, 3.). With the strings compensated,
  A's vertical-like mode still rings 3.3% longer at 48 kHz, predicted (0.4626 against 0.4479 s)
  and measured (0.4608 against 0.4461 s): a measured truncation effect at a bridge landing point
  (3.3, risk 15).
- **The engine does what its discrete equations predict, on every port model.** Over all 90
  unison-1 partials of the six port models at 48 kHz, bias-corrected (`fix3/out/gate.txt`): the
  86 vertical-like modes whose pair is not mixed (vertical share at least 0.7) lose 0.963-1.040
  of their predicted board loss (median 1.000; the board carries 4-91% of their decay), with the
  pitch within −0.04 to +0.03 cents of the prediction; the 81 horizontal-like modes with vertical
  share at most 0.3 and a predicted $T_{60}$ of at least 0.15 s ring 0.87-1.12 of it. The four
  mixed pairs (vertical share 0.50-0.66: F#5's first partial on B's segments and on the bare
  board, C8's first on the bare board and its third on A) lose 0.88-1.03 of their summed
  predicted board loss; the projection cannot separate their modes (A7's two-stage analysis
  can). Against the continuous system instead, 16 of the 86 fall outside ±5%, all of them C7's
  third partial (0.94) and C8's second (0.88-0.90) and third (0.76-0.78) partials:
  the strings' warp. The fourth version's misses, C8's third partial on today's segments (1.12
  in $T_{60}$) and on the bare board (1.18), are 0.999 and 1.002 of the engine's own board-loss
  prediction: the strings' warp, not the analysis. Against `fix2/`'s weak-coupling predictions
  without the bias correction the same renders gave 1.007 in median (0.97-1.29) vertical-like and
  0.998 (0.79-2.52) horizontal-like, pitch −0.02 cents (`fix2/out/headline_unc.txt`); against
  `t60.py`'s double-counted ones 1.02 and 1.15 (0.99-3.00 and 0.96-19.0; `out/headline.txt`).

Vertical-like $T_{60}$ [s], one string, partials 1 / 2 / 3 (`fix2/out/tables_unc.txt`, the
raw fits, projected on the corrected modes; they differ from the third version's mainly at C8,
where the polarizations mix):

| Key | string alone | fullc (today's segments, bare board) | the bridge's 16 segments, B | landing points, B | landing points, A | bare board, landing points |
| --- | --- | --- | --- | --- | --- | --- |
| C5 | 9.72 / 9.29 / 8.65 | 2.64 / 1.76 / 2.57 | 4.42 / 1.98 / 5.94 | 3.82 / 1.84 / 4.62 | 3.89 / 3.10 / 2.01 | 2.19 / 2.94 / 1.71 |
| F#5 | 8.41 / 7.79 / 6.92 | 1.33 / 1.49 / 1.89 | 3.93 / 3.06 / 3.51 | 4.40 / 1.98 / 3.63 | 3.18 / 2.43 / 1.60 | 0.62 / 1.02 / 0.59 |
| C6 | 7.32 / 6.43 / 5.31 | 2.17 / 1.52 / 1.65 | 4.26 / 2.42 / 3.04 | 3.23 / 1.55 / 2.63 | 2.54 / 2.13 / 1.63 | 1.03 / 0.57 / 0.65 |
| C7 | 5.03 / 3.60 / 2.38 | 1.97 / 1.48 / 1.14 | 2.54 / 2.43 / 2.11 | 1.43 / 1.43 / 0.90 | 1.57 / 1.32 / 1.03 | 0.65 / 0.37 / 0.28 |
| C8 | 3.15 / 1.56 / 0.80 | 0.45 / 0.60 / 0.45 | 1.18 / 1.34 / 0.74 | 0.68 / 0.77 / 0.66 | 0.47 / 0.60 / 0.51 | 0.21 / 0.14 / 0.22 |

Horizontal-like $T_{60}$ [s], the same renders and projection:

| Key | fullc | the bridge's 16 segments, B | landing points, B | landing points, A | bare board, landing points |
| --- | --- | --- | --- | --- | --- |
| C5 | 6.62 / 3.76 / 4.98 | 8.05 / 6.37 / 3.38 | 7.71 / 5.75 / 2.69 | 6.56 / 4.59 / 2.19 | 6.76 / 2.61 / 2.63 |
| F#5 | 1.42 / 3.36 / 2.21 | 4.46 / 2.76 / 2.13 | 5.59 / 3.18 / 2.09 | 4.91 / 3.31 / 1.86 | 1.15 / 1.60 / 1.51 |
| C6 | 2.92 / 2.60 / 2.11 | 5.00 / 3.17 / 2.14 | 4.94 / 2.91 / 1.97 | 1.95 / 2.52 / 1.52 | 1.92 / 1.05 / 0.83 |
| C7 | 2.19 / 1.71 / 1.26 | 2.77 / 2.26 / 1.99 | 3.01 / 2.26 / 1.60 | 2.09 / 1.45 / 0.96 | 0.75 / 0.11 / 0.18 |
| C8 | 1.43 / 0.69 / 0.59 | 1.96 / 1.49 / 0.16 | 1.42 / 0.78 / 0.13 | 0.58 / 0.34 / 0.21 | 0.42 / 0.09 / 0.11 |

Against the bridge's landing-point predictions (corrected), 15 partials, one string: median
(range, geometric-mean deviation $\exp\langle|\ln r|\rangle$); pitch against fullc, one string
(this projection) and three (the study's fit of the summed vertical pickups, which uses no
predicted modes, so the double count never entered it) (`fix2/out/headline_unc.txt`,
`tables_unc.txt`; the third version's values from `out/headline.txt` are printed beside them
there). These are raw fits of the 48 kHz renders, which carry the strings' warp; taking it out
(each $T_{60}$ scaled by its render's exact continuous over discrete $T_{60}$) moves the medians
by at most 0.04 and the deviations by at most 0.09 (`fix3/py/headline_warp.py`,
`fix3/out/headline_warp.txt`):

| Port model | vertical, against B's landing points | vertical, against A's | horizontal, against B's | horizontal, against A's | pitch against fullc: one string / three [cents] |
| --- | --- | --- | --- | --- | --- |
| fullc (today's segments, bare board) | 0.71 (0.30-1.38, ×1.45) | 0.96 (0.42-1.27, ×1.30) | 0.87 (0.25-5.41) | 1.18 (0.27-3.65) | — |
| the bridge's 16 segments, B | 1.32 (0.90-2.44, ×1.42) | 1.68 (0.64-2.93, ×1.74) | 1.07 (0.78-1.87) | 1.38 (0.84-4.55) | −1.63 to +0.46 / −5.92 to +3.89 |
| landing points, B | 1.00 (0.98-1.06, ×1.01: its own) | 1.28 (0.60-2.28, ×1.40) | 0.99 (0.97-1.18) | 1.25 (0.80-2.54) | −1.32 to +0.31 / −5.29 to +1.47 |
| landing points, A | 0.83 (0.44-1.66, ×1.38) | 1.01 (1.00-1.06, ×1.02: its own) | 0.81 (0.39-1.90) | 0.99 (0.94-1.28) | −1.02 to +0.24 / −4.24 to +4.00 |
| bare board, landing points | 0.32 (0.14-1.57, ×3.13) | 0.41 (0.20-0.96, ×2.51) | 0.39 (0.05-0.99) | 0.54 (0.08-1.19) | −3.61 to +0.29 / −5.60 to +1.44 |

- **What it overturns.** The first draft and 4.3 measured against the bare board's landing
  point, which rings 0.32 (B) and 0.41 (A) times as long as the bridge's in median (geometric-mean
  deviations ×3.1 and ×2.5). Against the bridge, today's line-averaged segments on the bare board
  (fullc) are about right on average for the wrong reason: their averaging lowers the
  conductance by about what the bridge does above 4 kHz (0.75-1.36 times B's, 0.58-1.04 times
  A's), while below 2 kHz they carry 1.8-3.1 (B) or 1.3-2.3 (A) times the bridge's conductance.
  The point-sampled centre (fullp), which the first draft proposed, sits with the bare point:
  4.4-6.3 (B) or 3.0-4.8 (A) times the bridge's conductance above 1 kHz and 2.8-21 (B) or 2.2-11
  (A) times its rocking.
- **The glue line limits the $T_{60}$ argument.** fullc's renders scatter around the bridge's
  predictions by ×1.45 (B) and ×1.30 (A); the bounds' own renders scatter around each other's
  predictions by ×1.38-1.40. On single-string $T_{60}$s, then, per-string ports beat today's
  segments only within the glue line's spread until Q8 is done. The conductance below 2 kHz,
  the coherence along the bridge (keys decorrelate from 250-500 Hz while a segment gives its 3-33
  strings one velocity) and the rocking already decide the port model.
- **Mindlin with the bridge, in the engine** (landing points, B, 48 kHz; re-projected on the
  corrected modes, `fix3/py/mindlin_unc.py`, `fix3/out/mindlin_unc.txt`): C6-C8 ring 0.48-2.36 s,
  against 0.66-3.23 s on Kirchhoff (the same projection) and 0.07-0.91 s on the bare Mindlin
  board (the study's projection gave the same ranges, and 0.65-3.24 s on Kirchhoff). The engine
  does what its discrete equations predict there too: $T_{60}$ 0.990-0.999 of the prediction
  with the bridge and 0.937-1.004 on the bare Mindlin board (raw fits; the lowest are its
  0.07-0.09 s decays, where the fit's own bias is about 5% or more, `fix3/out/fit_bias.txt`).
  With the bridge the treble depends much less on the plate theory than without it.

**The port models, by physics class.** Every port model but the last idealizes the bridge or
where the strings land. Accuracy is measured on the stand-in against the bridge's landing points
(above); cost is 6.10's.

| # | Port model | What it idealizes | Vertical treble | Rocking | Host rows |
| --- | --- | --- | --- | --- | --- |
| 1 | Rigid segments: the Craig-Bampton line average (DESIGN.md L221 today; full, fullc) | the bridge as rigid over 13-14 cm and the board without it; 3-33 strings at one velocity | 1.8-3.1 (B) or 1.3-2.3 (A) times the conductance below 2 kHz, 0.75-1.36 (B) or 0.58-1.04 (A) times from 4 kHz (two idealizations cancelling); $T_{60}$ 0.71 of B's prediction (×1.45), 0.96 of A's (×1.30), within the bounds' own spread (×1.4); keys share one velocity, wrong from 250-500 Hz | 0.5-4.6 (B) or 0.3-1.9 (A) times | 32 |
| 2 | A massless point at the segment centre (fullp; the first draft's proposal) | the bridge away, and each key at its segment's centre | 4.4-6.3 (B) or 3.0-4.8 (A) times the conductance above 1 kHz | 2.8-21 (B) or 2.2-11 (A) times | 32 |
| 3 | Landing points on the bare board | the bridge away | 3.1-6.2 (B) or 2.1-4.7 (A) times the conductance from 250 Hz; $T_{60}$ 0.32 of B's (×3.1), 0.41 of A's (×2.5) | 2.7-19 (B) or 2.4-10 (A) times | 176 or 468 |
| 4 | The bridge's 16 segment line averages | a segment's keys as one rigid line on a flexible bridge | on B 0.41 times at 4 kHz, 0.05-0.13 above 8 kHz (on A 0.19 and 0.03-0.10); $T_{60}$ on B 1.32 of B's prediction (×1.42), 1.68 of A's (×1.74) | 0.14-0.98 times (B) | 32 |
| 5 | The bridge's 16 segment centres | a segment's keys at one point 0-7 cm from their own | band medians right (0.94-1.00 on B, 0.87-1.07 on A), each key 0.26-2.0 (B) or 0.27-3.3 (A) times; keys move as one, wrong from 250-500 Hz | 0.96-1.05 in median, 0.16-2.0 per key (B) | 32 |
| 6 | The bridge, one port pair per key | a key's 1-3 strings (within ±4 mm) as one point | decays within 0.93-1.07 (A) or 0.96-1.04 (B) of per string (5-95%); weak unison modes' levels within about ±4 dB of per string, except one weak mode of C8's third partial (+10.2 dB on B, +11.5 dB on A) whose projection moved 10-15 dB between projections | as per string at the key's point | 176 |
| 7 | The bridge, one port pair per string | nothing in the port structure; the bridge model's own idealizations remain (placeholder sizes, the glue line's bounds, a rigid cross-section, the foot as a line (its 28 mm width not modelled), smeared ribs) | the reference | the reference | 468 |

**What the ports cost** (6.10 has the measurements; L0 at 176 and 468 rows is an estimate,
`adr0004/out/derived_adr0004.txt`, 1.). Per string, the board alone per sample: L0, not
measured there, up to about 108 µs at 4 participants and 396 µs single-threaded (it reads the
weights twice per sample where A reads them once, so up to about twice A's time); the Level-1
forms 45-54 µs at 4 participants and 165-231 µs single-threaded (A, which only re-associates
sums, 54 and 198 µs; B' and O, which take flows from identities, 45-49 µs at 4: Q3). The host
solve split by rows takes 9.1 µs (p50; mean 10.8 µs), a pedal-ramp tick 7.75 ms at 4
participants against a 0.667 ms tick. ADR-0003's typical scene, with the host's p50: with L0
about 123-127 µs at 4 participants (5.9-6.1 periods) and 451 µs single-threaded; with A or O
about 65-73 µs at 4 participants (3.1-3.5 periods; 66-74 µs with the host's mean) and 245-277 µs
single-threaded (all estimates). Per key at 4 participants: the board up to about 40 µs with
L0 and 16-20 µs with A, B' and O; the typical scene about 47-51 µs with L0 and 23-31 µs with A
or O (1.1-1.5 periods). 16 segments: the typical scene 14.1-14.8 µs with L0 (`radiate`
trailing, 6.5) and 11-15 µs with A or O.

**Real time, and your decision of 2026-12-06.** No landing-point model runs in real time on the
M2 Pro at 48 kHz with the measured kernels. Per string the board's weights are about 6.5 MB per
sample: in real time L0, which streams them twice (5.2), would need about 620 GB/s and the
Level-1 forms, which stream them once, about 311 GB/s (`finish/out/derived.txt`, 8.), against
the 262-272 GB/s one cluster's L2 delivers to 4 participants and 511-519 GB/s both clusters'
deliver to 8 (`artifacts/precision/check2/out/l2bw.txt`). The measured kernels are not limited
by that bandwidth at 48 kHz on one cluster: A's kernel moved the weights at 121-129 GB/s on 4
participants and 171 GB/s on 8, so its time is its arithmetic and synchronizations; L0's
second pass is where bandwidth could bind first (6.10). Per key comes nearest: at 4 participants its board alone takes
up to about 40 µs with L0 (1.9 periods; an estimate) and 97% of the period with A, and the
typical scene does not fit (2.3-2.5 periods with L0, 110-148% with the Level-1 forms). Your
decision settles what follows: the accurate model is not simplified to fit; it renders offline
(bdsmrender) while the optimization work on it goes on, now and never deferred, until that work
makes it fit; the coupling at the bridge reacts to the player, so it is built to run live; what
to leave out is decided once the whole system is built, from measurements and listening. This
ADR therefore proposes no lighter port model for real time. The cost study suggested 16 segments
in real time with per-string ports offline; that is not carried (amended 2026-12-22: the
simplified board, with its 16 segments, stays for live playing until the full board or another
you approve runs live; section 12, Q6). Its other real-time leads are optimization work that
starts now: per key at 8 participants on a quiet machine, and the faster forms and exact pieces
of sections 5 and 7. **Amended 2026-12-23:** ADR-0012 has a lighter port model, on your question of
2026-12-22: the same modes and landing points, with the bridge's motion carried by shared points.

**Recommendation (Q1, approved 2026-12-07), and when.**

- **Now, in the M3 stand-in.** The physics study's model becomes the stand-in's table generator
  in `tools/bdsmtools/fem` (`py/bp_model.py` and `py/coupled.py`, about 770 lines, numpy and scipy
  only, both already dependencies; 1-2 days, an estimate). Its coupled modes, port weights and
  mic weights load through `BoardDescription` at plan time; nothing of it runs per sample. Why
  now: without a bridge the stand-in overstates the landing-point conductance 2-5 times (A) to
  3-6 times (B) and shortens the treble's $T_{60}$ 2.4 (A) to 3.1 (B) times in median; today's
  segments match the bridge above 4 kHz only by a cancellation, carry 1.3-2.3 (A) or 1.8-3.1
  (B) times its conductance below 2 kHz and give a key's strings one velocity; the optimization
  work of sections 5-7 must target the port structure that will ship.
- **Each string's own port pair** at its landing point: 234 strings, 468 host rows. The vertical
  port is the cap's vertical motion; the horizontal port is the cap's own motion along the
  string's $\hat h$, from the table, not $s_r\ell\,\hat h\cdot\nabla w$ (ADR-0002 4.2's lever).
  Per key is the idealization of a unison as one point (option 6 above).
- **Core.** The port count becomes a plan quantity: `ModalBank::kMaxPorts` = 32 and the
  cluster's per-port arrays (`kMaxBankPorts`) cannot hold 468 rows (`bridge/cost/INDEX.txt`). The
  port and junction contract does not change, and passivity holds for any weights. A table
  loader and a note-to-port map: 1-2 days (an estimate), plus that core step.
- **The glue line** is Q8. Mindlin's plate (Q2) enters the same generator; its foot
  follows the normal's rotation and its twist the slope, and the port weights come from the
  table either way, which settles the revision's open question on the Mindlin rocking weight.
- **At M10** the FEM board, with the bridge meshed as a body, replaces the generator. Both
  timings end in the same model; Q1, approved, decided what M3 builds, measures and optimizes
  against: the explicit bridge with per-string ports, now.

**What M10's FEM tables need** (the physics study's item 5):

- The bridge in the mesh as a body: hexahedral solids with maple's orthotropy, or offset
  Timoshenko beams, on Reissner-Mindlin shells that keep their membrane degrees of freedom.
  Euler-Bernoulli is 1.3-10.8 times too stiff from 2 to 21.6 kHz, the composite action needs the
  membrane, and at 21.6 kHz the bridge's wavelength (5.3 cm) is about twice its section.
- At most 5-8 mm along the bridge and 3-4 elements through its height; the foot with its width
  on the shell (the stand-in's generator glues a line); pins as masses (about 0.3 kg/m, an
  estimate); ribs explicit, since above about 3 kHz the bridge may see them (Boutillon and Ege's
  suggested explanation of the measured fall, https://ar5iv.arxiv.org/html/1305.3057).
- Ports at each string's cap point: the vertical displacement and the displacement along
  $\hat h$, from the FEM's own field; per-mode loss from the strain-energy split; validation
  against measured bridge mobilities and the bridge modes Chaigne, Cotté and Viggiano measured
  (https://perso.ensta.fr/~cotte/files/Chaigne_Cotte_al_jasa133_2013%20piano%20soundboard.pdf).
- A meshed bridge does not shrink the port work: each landing point is then a fixed combination
  of nodal degrees of freedom ($W = S\Phi$, $S$ sparse), which helps only with fewer such degrees
  of freedom than rows; with a node at every landing point there are at least as many
  (`bridge/cost/INDEX.txt`).
- The along-string axis (ADR-0002 4.1's third direction, M10) would add a third row per string,
  702 in all; not measured.
- **Amended 2026-12-24 by ADR-0010 (not built yet).** Its elements are 17 to 64 mm large, of fifth or
  sixth degree in the plane and of third degree through the bridge's height. They were held against
  solid wood up to 8 kHz. Its table keeps the motion along the string too.

**DESIGN.md.** L221 and L222 described the 16 segments and their 32-row system; L223 coupled the
modes "to the bridge segments"; L515 named Kirchhoff elements; L590 (L591 at 2b95c0a) named a
"16-segment bridge". Section 12 gives their text (the check's issue 18), which DESIGN.md took at
acceptance.


---

### 4.7 The plate of 2026-12-23 (dated note)

ADR-0012 (question 6, accepted 2026-12-23) gives the stand-in's plate seven times the stiffnesses
that this ADR was computed with, at the same weight; the shear of the panel stays. Every count,
conductance and decay time of sections 1, 3, 4 and 6 that rests on the plate is the old one's, and
stays as the record of how the questions were decided. What changes, from the generator's own tables
(`tools/bdsmtools/fem/`, modes to 21.6 kHz, 4.6's definitions and 4.6's $R$ = 378.9 kg/s throughout;
`artifacts/m3/full-board/old_plate/`; the first column repeats 4.6's bound A within 0.01; the last is
4.6's study of the glue line, with modes to 16 kHz):

| | thin plate, before, A | thick, before, A | **thick, now, A** | **now, B** | **now, computed (4.6)** |
| --- | --- | --- | --- | --- | --- |
| modes below 21.6 kHz | 3545 | 9298 | 7835 | 7815 | 5622 to 16 kHz, where A has 4397 |
| of them from 16 kHz up | 937 | 3642 | 3392 | 3388 | - |
| $R\,\mathrm{Re}\,Y$ along the normal, C5-C8, at 250 Hz | 0.45 | 0.45 | 0.34 | 0.38 | 0.43 |
| ... at 1 kHz | 0.34 | 0.38 | 0.27 | 0.20 | 0.23 |
| ... at 4 kHz | 0.24 | 0.26 | 0.26 | 0.24 | 0.24 |
| ... at 16 kHz | 0.22 | 0.28 | 0.28 | 0.29 | - |
| the same, E2-B4, at 250 Hz | 0.51 | 0.52 | 0.18 | 0.17 | 0.19 |
| ... at 1 kHz | 0.33 | 0.34 | 0.27 | 0.22 | 0.25 |
| the same, A0-D#2, at 250 Hz | 0.26 | 0.27 | 0.07 | 0.13 | 0.15 |
| across the strings, C5-C8, at 1 kHz | 0.08 | 0.08 | 0.05 | 0.03 | 0.06 |
| ... at 4 kHz | 0.22 | 0.26 | 0.25 | 0.19 | 0.18 |
| the give at rest, C5-C8, along the normal, nm/N | 6,180 | 6,230 | 1,930 | 1,510 | 1,640 |
| ... across | 146 | 150 | 66 | 38 | 49 |

- *From 1 kHz up the treble stays as it was:* there the bridge decides, as 4.6 says. The plate counts
  below: for the middle of the keyboard the conductance at 250 Hz is a third of the old one, for the
  bass a quarter (half, with the glue line as it is computed), and their low partials ring that much
  longer on the board.
- *At rest the board gives a third of what it did*, while the modes' error of level far below their
  resonance (question 10) is the same in nm/N: so the share that no spring can take back is about
  three times as large, and question 10 was amended for it.
- *The count is 16% lower* (7,835 for 9,298). The costs of sections 1.4, 4.6 and 6 that are proportional
  to Mindlin's 9,265 modes fall by as much, and rise again by 28% below 16 kHz with the board's own
  plane (4.6).
- *The questions stand as answered.* Question 1 rests on the bridge and on the keys' own places;
  question 2 on the plate theory, whose count is still more than twice the thin plate's; question 6's
  gate is held on the new plate, and its numbers are with question 10; question 8 is answered in 4.6.

## 5. The board's arithmetic: one Level-0 form and the Level-1 options

Per sample the board does the apply of sample $k$ and the free increment of $k+1$ in one fused
pass (ADR-0003 4.3 already runs the board's next free pass right after its apply).

### 5.1 Three forms at 32 rows

Three forms were built at today's 32 rows (`revise/src/kern.hpp`; NEON, plus a scalar twin of
each in float and double with the same summation tree). In all three the per-mode arithmetic is
`ModalBank<float>`'s, with the effort scatter re-blocked exactly as `add_efforts_blocked` does:
nonzero rows in row order, groups of four, so rows with zero effort change the blocks.

- **L0 (Level 0).** ADR-0003 4.4 item 3's split, built. Phase 1 by mode ranges (scatter, update,
  next increment), a join, phase 2 by port ranges: each port's two chains ($Wv^+$ and $W\,dv'$)
  whole on one participant, in `dot_block_kernel`'s lane order (mode $i$ in lane $i \bmod 4$, the
  tail modes in lanes $0..r-1$), reduced as `reduce_lanes`. Any partition, any participant count:
  the same bits as today's serial step. The mics stay `TwoAxisBridge::radiate`'s serial double
  chains in mode order, a one-way output trailing the cluster (ADR-0003 4.9).
- **A (Level 1).** 24 super-blocks: contiguous ranges of 4-mode chunks, fixed by the mode count
  at plan time, never by the participant count. Each runs phase 1 on its range, then 4-lane
  float partial sums of $Wv^+$ and $W\,dv'$, and the mics' four rows in double lanes from double
  weights. The fold sums the partials in super-block order in double (per lane over the
  super-blocks, then $(l_0 + l_1) + (l_2 + l_3)$). Every port flow and every mic sum gets a new
  canonical summation order: ADR-0003 2.2's "plan-fixed split ... combined in chunk order", which
  re-associates and is Level 1. The mic part is ADR-0003 Q8(b)'s kind (the radiation in partial
  sums); the port-flow part is a Level-1 change of its own, which no ADR-0003 question covers:
  Q3 asked it, and you approved it on 2026-12-07, through the accuracy gate.
- **B (Level 1).** As A, with one projection: the next free flow $W(v^+ + dv')$ from the state
  (no recursion), and this step's end flow from the port contract,
  $f_\text{end} = f_\text{free} + Y_0e$ ($H\times H$, double, the bank's own $Y_0$). The end
  flows come from an identity instead of a sum: ADR-0003 Q7's kind (the attachment balances to
  rounding, not by construction).

The first draft called A "Level 0". It was not: its flows were a re-associated sum, its mic
weights and sums were cut to float (reduced precision, which ADR-0003 2.1 excludes), and its
open-loop check (all 32 efforts nonzero, a digest summed near 112) could see neither the
zero-row blocking nor last-bit differences. All three are fixed: A's mics are double, and L0 is
the Level-0 form.

**Checks.**

- **Open loop** (`revise/out/equiv_48000.txt`; 3000 steps; efforts all nonzero, with random zero
  and −0 rows, on one segment only, and all zero): L0 equals `ModalBank<float>` bit for bit (0 of
  192 000 end flows, 0 of 192 000 free flows, 0 of 6866 state values). Every NEON kernel equals
  its scalar twin bit for bit. A's and B's states equal the bank's (same efforts); their flows
  differ by up to 2.7·10⁻⁶ of the scale (the float reference's own rounding dominates), their
  mics by 4.2·10⁻¹¹ of the peak from `radiate`'s chain.
- **Closed loop, in the engine.** The kernels ran as the board bank's generic path through the
  study hook, on fj.hpp's pool of $P$ participants. Per sample an FNV hash of the bits of the
  double intermediates (ADR-0003 2.4 item 9: the board's free, end and current flows and its
  efforts, 32 each; the contact forces; the cluster's energy; the outputs; A's and B's in-kernel
  mics), and of the final states:
  - `BridgeKey`, C7 unison 3, velocity 90, contacts, 30 of 32 rows with zero effort, 4800
    samples (`revise/out/closed_key_48000.txt`);
  - a wired cluster on the full board: 318 strings, 10 of 32 rows without strings, a third of
    the strings excited, 4800 samples (`revise/out/closed_wired_48000.txt`).

  | Form | P = 1, 2, 3, 4, 6, 8 | Against today's serial step | End flows, max difference / peak | Mic 0, max difference / peak |
  | --- | --- | --- | --- | --- |
  | L0 | identical hashes | identical (Level 0) | 0 | 0 |
  | A | identical hashes | differs (Level 1) | 5.3·10⁻⁷ (key), 8.1·10⁻⁷ (wired) | 6.1·10⁻⁷, 1.2·10⁻⁶ |
  | B | identical hashes | differs (Level 1) | 6.4·10⁻⁷ (key), 8.5·10⁻⁷ (wired) | 5.8·10⁻⁷, 1.1·10⁻⁶ |

  (A's and B's differences are in float after 4800 closed-loop samples: float rounding carried
  through the strings, the board and the contacts, as ADR-0003 2.1's table shows for its own
  Level-1 options.)
- **Energy:** 4.5 (A and B balance to rounding in double; L0 is the reference to the bit).
- **Thread-count invariance** holds for all three by construction (the partition is fixed or
  irrelevant, the fold order is fixed) and in every run above. "Level 0 for the schedule" in the
  draft now reads "thread-count invariant": that is all a schedule can promise; the level is the
  arithmetic's.
- **G is fixed per plan,** from the mode count (24 here), never by the participant count; the
  draft's "fewer super-blocks at low participant counts" is withdrawn (ADR-0003 2.1, 2.3).

### 5.2 At landing-point ports

The cost study (`bridge/cost/`, 176 and 468 rows; its `src/bc_board.cpp`, `src/onepass.hpp`,
`py/identity_check.py`):

- Today's serial step has no 468-row board to be bit-identical to: `ModalBank` stops at 32
  ports. Once the core makes the port count a plan quantity with `ModalBank`'s arithmetic, L0's
  split stays Level 0 against it at any row count. L0 is not built or measured at 468 rows. It
  streams the weights from L2 twice per sample (phase 2 after the join, 6.2), where A reads each
  L1-sized sub-block once and uses it three times while it is in L1. Its second pass doubles
  the weights' traffic, to about 13 MB per string per sample: at one cluster's 262-272 GB/s at
  least about 48-50 µs, about A's whole time on 4 participants (6.10). So L0 may cost up to
  about twice A's time (an estimate that allows the second pass as much time as A's whole pass,
  not a measurement: up to about 396 µs single-threaded and 108 µs at 4 participants per
  string, `adr0004/out/derived_adr0004.txt`, 1.).
- The cost study ran three forms with a runtime port count, mic sums in double, G = 24
  plan-fixed super-blocks in L1-sized sub-blocks and the fold by port groups:
  - **A**, as above;
  - **B'**, which the cost study calls "B": one projection, the next free flow $W(v^+ + dv')$,
    with this step's end flows taken from the host solve, $f_\text{end} = f_\text{now} + \Delta$
    (`bc_board.cpp`: "the end flow comes from the port contract ... not from the board"). It is
    not 5.1's B, whose end flows $f_\text{free} + Y_0e$ need one more $H\times H$ double product
    per sample;
  - **O**, a one-pass form with two identities: its end flows are B''s, and its next free flow is
    $f_\text{free}(k+1) = W^\mathsf Ta + Y_be$, with $a$ the free part from the sample's start
    state and $Y_b = W^\mathsf T\operatorname{diag}(b)W$, $b = (1 - \delta - Tc_q)y_0$, formed at
    plan time (`onepass.hpp`: "$W^\mathsf Tv^+$ is never formed"). It computes $We$ and
    $W^\mathsf Ta$ in one pass over the weights; its gather does not wait for the sample's
    efforts, so the board's pass can overlap the next sample's solve, and only $Y_be$ (an
    $H\times H$ product) stays on the critical path.
- **Thread-count invariant:** hashes of every double flow and mic bit, and the final states,
  identical at 1, 2, 3, 4, 6 and 8 participants in 90 of 90 closed-loop runs of the board at 32,
  176 and 468 rows (15 configurations; `out/raw/checks/thread_invariance.txt`). These are closed
  loops of the board kernel, not of the engine.
- **Level 1 against ModalBank's order:** A, B' and O. O against A: 1.4-4.6·10⁻⁶ of the free flows
  and 3-9·10⁻⁶ of the modal velocities over 4000 samples (`out/raw/checks/equiv_O_vs_A.txt`).
- **Two kinds of Level 1.** A only re-associates the port and mic sums (ADR-0003 2.2's
  plan-fixed split). B, B' and O also take flows from the port contract's identities instead of
  the modal sums: B and B' their end flows, O its end flows (B''s) and its next free flow (the
  plan-time $Y_b$). That is ADR-0003 Q7's kind: the attachment balances to rounding, not by
  construction, a change to how a junction is computed, on which CLAUDE.md asks first.
- **B':** the end flows from the host solve, $f_\text{end} = f_\text{now} + \Delta$, which removes
  the $W^\mathsf Tv^+$ projection: 4.9·10⁻¹⁵ (per string) and 2.8·10⁻¹⁵ (per key) of
  the end flows in a double closed-loop emulation over 2400 samples (`out/identity_check.txt`).
- **5.1's B at 468 rows** is not measured. Its end flows add one 468×468 double product per
  sample to B''s pass; by the host's row strips, the same product, that is 26.6 µs
  single-threaded, 9.1 (p50) to 10.8 µs (mean) at 4 participants and 5.8-6.1 µs at 8
  (`check3/out/derived3.txt`, 4.; `bridge/cost/out/tables.txt`): about 192, 54-56 and 36 µs with
  the board, A's cost (an estimate; inside the board's run such a product took 44-53 µs, 6.10).
- **S3 at one string per row: Level 0 only if the engine's operation order matches, which is
  unverified.** With per-string rows each row holds one string with weight 1, so in exact
  arithmetic ADR-0003's row identity is that string's own reaction. The emulation's
  "bit-identical" (`py/identity_check.py`) cannot fail: it builds $Z_H = 0 + z_s$ and
  $R_{0,H} = 0 + R_{0,s}$ and compares $e_\text{ext} - (Z_H\delta + R_{0,H})$ with
  $e_\text{ext} - (z_s\delta + R_{0,s})$, the same expression by construction. It says nothing
  about the engine's hybrid relation, $e_{J,h} - (Z_H\Delta + R_{0,H} + \hat Ge_S)_h$ (ADR-0003
  4.3): its dashpots, the solver ports' $\hat Ge$ terms, its fused multiply-add order, and
  $R_{0,H}$'s chain from +0, which turns a −0 into +0 (a difference ADR-0003 2.1 counts). So S3
  stays ADR-0003 Q7's route (Level 1: adopted if a quiet machine confirms its gain, and only
  through the accuracy gate) until an engine check with dashpots and contacts shows equal bits.
  Per key it re-associates 1-3 strings (1.2·10⁻¹⁵ in the emulation; Level 1).
- With one string per row the two per-row chains of ADR-0003 2.2 ($R_{0,H}$ and the board's row
  efforts) have a single string term each, so any assignment of strings to participants keeps
  them whole (Level 0 by construction); the audited sums and the energy are still folded on one
  thread in plan order (ADR-0003 7.1).
- Not yet run: T3 on A, B' or O at 176-468 rows; 5.1's B at 176-468 rows; B' with O's
  panel-major weight layout.

### 5.3 Level 1 under the accuracy gate (Q3)

Under your answer to ADR-0003 Q1 (2026-12-07), L0 is the default and needs no approval. The
faster forms are Level 1, of two kinds:

- **kind 1, A:** a new canonical order for every port flow's and every mic's sum (24 plan-fixed
  super-blocks, folded in double): ADR-0003 2.2's plan-fixed split, and for the mics ADR-0003
  Q8(b)'s kind;
- **kind 2, B, B' and O:** also flows taken from the port contract's identities instead of the
  modal sums (ADR-0003 Q7's kind: the attachment balances to rounding, not by construction).

Q3, approved on 2026-12-07: L0 first, then the Level-1 forms one at a time, each only where its
measured gain over the form in place holds on ADR-0003 P1's quiet machine at the approved port
count, made in the serial step too, with the golden digests re-baselined once, and each landing
only if it passes the accuracy gate. A form that fails does not land and comes back to you.
**Amended 2026-12-23:** the live board's block form is ADR-0012's, with its own bound.

**What the gate measures, form by form.** The gate is ADR-0003 2.1's, unchanged, and this
section only adds to it. From 2.1: its quantities (the outputs, which are the mics' signals, the
board's end flows, the contact forces, the final state, and T3's energy balance), every one
judged on every scene, contact scenes included; its measure (per scene and quantity, the largest
and the RMS difference from the reference over the whole run, the final state at the run's end,
for the form and for the computation it replaces; for T3's balance, each one's largest and RMS
per-sample residual, compared like the rest, not only held to its $10^{-9}$); its pass rule
(over the whole run, no larger than the replaced computation's, which is L0's for the first form
to land, and no more counted Newton failures or fallbacks); and its rule for iterations (on
contact scenes the whole run is judged, every sample after an iteration count or branch first
differs from the reference's included; those samples, with their number and size, the counts
themselves and runs restarted from the reference's state are reported beside the judgement as
evidence, not judged). How the gate measures is ADR-0003's rule for carrying out your
condition, settled when you accepted ADR-0003 on 2026-12-07 (its 2.1 and Q12). Its reference is
the double-double test build for the double build, the audio path's since your decision of
2026-12-07 (the default build once `m3/double`'s switch lands, before P1; ADR-0003 2.1), in
which every function the step evaluates per sample runs in double-double, the contact law
included (an in-house `pow` with its `exp` and `log`, square roots, and the law's series branch
with a threshold or order whose truncation stays below double-double rounding); before the
first gate runs, ADR-0003's P1 measures that reference's own error on the contact scenes
(ADR-0003 2.1, 7.3). For float results (the non-default float configuration, and any target
that keeps float) the double build stays the reference (ADR-0003 2.1). Compensated sums may
stand in for double-double only where a change only re-associates sums:
A's. B, B' and O take flows from the port contract's identities, not from re-associated sums, so
their double-build reference is the double-double build (ADR-0003 2.1, 7.3). Each form also adds
quantities of its own:

| Form | What it changes | What the gate adds to ADR-0003 2.1's quantities |
| --- | --- | --- |
| A | the order of every port flow's and mic's sum | the board's free flows and its modal velocities, per sample |
| B | also the end flows, from $f_\text{free} + Y_0e$ (an $H\times H$ double product) | as A, plus the attachment's energy balance per sample and summed over the render, which no longer holds by construction |
| B' | also the end flows, from the host solve's $f_\text{now} + \Delta$ | as B |
| O | as B', and the next free flow from $W^\mathsf Ta + Y_be$, with $Y_b$ formed in double at plan time | as B, plus $Y_b$ itself against a double-double $Y_b$ |

On the scenes that exercise each form: 5.1's closed-loop C7 unison-3 key with contacts and its
wired cluster on the full board; ADR-0003's contact scenes (the 8-key chord with dampers and
detuned strings, and the top ten keys struck ff; ADR-0003 2.1); and the same at 468 rows once
the core's port count is a plan quantity and L0 runs there. (This table first listed the joint
Newton's iteration counts and fallbacks among A's quantities, with no rule for them, and held
T3 only to its $10^{-9}$; both now follow ADR-0003 2.1 as above. The joint review's first
round then adopted a rule that judged a contact scene, after its first sample with another
iteration count, only one sample at a time from the reference's state; its second round
replaced it with the whole-run judgement above, in ADR-0003 2.1 and here.)

Measured so far, which is not yet the gate: at 32 rows A and B differ from L0 in float by up to
8.5·10⁻⁷ of the end flows' peak and 1.2·10⁻⁶ of the mic's after 4800 closed-loop samples, and
balance energy in double to rounding (T3 2.7-6.0·10⁻¹⁵, as the reference, 4.5); B' differs from
the modal sum by 4.9·10⁻¹⁵ of the end flows in a double emulation, O from A by 1.4-4.6·10⁻⁶ of the
free flows. These are differences between forms, not errors against a reference; which form is
the more accurate is what the gate measures.

The gain the gate guards (section 6): at 32 rows, the board alone at 4 participants takes 6.0 µs
with L0 (its mics on a trailing participant), 5.0 µs with A and 4.4 µs with B, mics included
(medians; 6.2); at
468 rows up to about 108 µs with L0 (an estimate), 53.8 µs with A, 45.1 with B', 49.4 with O and
about 54-56 with B (an estimate). With kind 1 alone, A is the only faster form at 468 rows.

**Precision: decided, the whole path in double.** Your question of 2026-12-07, whether
switching to double would help, was answered by the precision study
(`artifacts/precision/precision-report.md`): it recommended a double audio path, the board's
port weights included, with kernels written for double, and you decided it the same day, "the
whole path in double" (PROGRESS.md open question 23). It changes no physics and none of this
section's forms or kinds: every form's gate runs against the double-double reference above, or
compensated sums for A, whose change only re-associates sums (ADR-0003 2.1, 7.3), and 1.4
gives the factors by which the float-measured costs scale until P1 re-measures them in double.
The study also measured float32 port weights in a double build (its option 3) and recommended
against them: they are reduced precision, which ADR-0003 2.1 excludes, as section 11 excludes
half-precision weights.

**Amended 2026-12-23 by ADR-0017 (your answer to its question 1; not built yet).** Offline the
full board goes in blocks of 16 samples, as products of matrices. That takes less than half the
time on one core, some 520 µs a sample instead of 1,170 with the new plate. It is a Level 1 form
like these and passes the same gate. The forms A, B, B' and O, one at a time, are not built.

---

## 6. Cost

6.1-6.9 measure the forms at today's 32 ports, as the revision built them; 6.10 gives
the cost study's measurements at landing-point ports, the port model Q1 approved. µs per
sample, min / median of the round means, rounds interleaved, the 1-minute load as printed in each
file. "Worst block": the longest 128-sample block of a round, the wake included; the tables give
the median over rounds and its share of the block period. "CPU": the process's user and system
time over the round's wall time (`getrusage`), spinning included, in cores. Every time is the
float build's; with the audio path in double since your decision of 2026-12-07, they scale by
the factors of 1.4's last bullet until P1 re-measures them in double.

### 6.1 The engine's own classes, single-threaded

From the study (`study/out/cost/engine_48000.txt`, load 7.7-7.9; `engine_44_96.txt`, load
5.8-6.4), reproduced by the check at 48 kHz (`check/cost/engine_48000.txt`, load 4.8-5.1: today
2.04 / 2.08, full 32.8 / 33.3):

| Rate | today: bank (227 modes) + 32 elements | + drive, FDN (32 lines), 2 mics | full: bank, `ModalBank`'s generic kernel | + 2 mics (`radiate`) |
| --- | --- | --- | --- | --- |
| 44.1 kHz | 1.40 / 1.44 | 2.02 / 2.08 (9.2%) | 22.4 / 22.9 (3150 modes) | 29.7 / 30.3 (134%) |
| 48 kHz | 1.46 / 1.47 | 2.10 / 2.12 (10.2%) | 24.9 / 25.0 (3433) | 33.2 / 34.2 (164%) |
| 96 kHz | 1.41 / 1.46 | 2.06 / 2.10 (20.1%) | 52.0 / 52.2 (6898) | 68.9 / 69.4 (666%) |

The generic kernel streams the 32 weight rows three times per sample; `radiate`'s serial double
chains take 8-9 µs at 3433 modes (6.3).

### 6.2 The three forms on the pool, the board alone

The threads study's fork-join pool (`fj.hpp`, unchanged): real-time workers in an audio work
interval, an `isb` spin within a block, parked between 128-sample blocks, blocks paced in real
time. Each sample: one fork-join per phase (two for L0), then A's or B's fold on the caller.
48 kHz, 3433 modes (`revise/out/cost_main_48000.txt`, load 7.9-15, 3 rounds; A0 and B0 are A
and B without the mics):

| Participants | L0 (no mics) | A (mics in double) | B (mics in double) | A0 | B0 |
| --- | --- | --- | --- | --- | --- |
| 1 | 13.5 / 14.6 (70%) | 13.3 / 13.3 (64%) | 12.3 / 12.7 (61%) | 11.8 / 11.9 | 10.8 / 11.0 |
| 2 | 8.5 / 8.8 | 8.7 / 8.7 | 8.3 / 8.3 | 7.6 / 7.6 | 7.1 / 7.1 |
| 3 | 8.1 / 9.0 | 6.0 / 6.1 | 5.5 / 5.5 | 5.4 / 5.4 | 4.8 / 4.8 |
| 4 | 5.9 / 6.0 (29%) | 4.7 / 5.0 (24%) | 4.3 / 4.4 (21%) | 3.9 / 4.0 | 3.5 / 3.6 |
| 6 | 6.8 / 6.9 | 4.7 / 4.9 | 4.3 / 4.6 | 4.3 / 4.5 | 3.9 / 4.2 |
| 8 | 5.5 / 5.6 (27%) | 4.1 / 4.1 (20%) | 3.7 / 3.7 (18%) | 3.7 / 3.8 | 3.3 / 3.4 |

Worst block (median over rounds, share of the 2667 µs block) and CPU (median):

| Participants | L0 | A | B |
| --- | --- | --- | --- |
| 1 | 2273 µs (85%), 0.70 cores | 2088 µs (78%), 0.64 | 2040 µs (76%), 0.61 |
| 2 | 1268 µs (48%), 0.85 | 1207 µs (45%), 0.84 | 1165 µs (44%), 0.80 |
| 3 | 1204 µs (45%), 1.29 | 1001 µs (38%), 0.89 | 948 µs (36%), 0.80 |
| 4 | 1026 µs (38%), 1.15 | 834 µs (31%), 0.97 | 774 µs (29%), 0.85 |
| 6 | 1004 µs (38%), 2.01 | 768 µs (29%), 1.42 | 730 µs (27%), 1.34 |
| 8 | 810 µs (30%), 2.17 | 579 µs (22%), 1.61 | 566 µs (21%), 1.45 |

- **L0 against A and B.** Level 0 costs more because its phase 2 streams every weight a second
  time, across all modes, after the join: at 4 participants 6.0 µs against A0's 4.0 and B0's
  3.6 (no mics in any), single-threaded 14.6 against 11.9 and 11.0. At 3 and 6 participants
  L0's port ranges (10-11 and 5-6 ports) straddle the 128-byte lines and fall to the generic
  group code; at 4 each participant's 8 ports are one line per chunk. Aligning the ranges is
  untried (P4).
- **The mics in double** cost A 1.5 µs single-threaded and 1.0 µs at 4 participants (A against
  A0), B 1.6 and 0.8 µs. The draft's A with float mics measured 13.6 and 4.96 µs (the check's
  re-run), so double mics cost nothing net here (the draft's A also stored two extra copies per
  chunk).
- **3 to 4 participants** is close to linear, 3-4% short of it (A 6.04 to 4.68, B 5.48 to
  4.27 µs, minima). At 4 participants each one's weights (about 107 KiB, a quarter of 3's
  439 KB) fit its 128 KiB L1, but its whole share (about 154 KiB with the state, coefficients
  and mic rows; `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §3) does not: the draft's
  "better than linear" claim is withdrawn.
- **Tails.** In several rounds at 4-8 participants one block took tens to hundreds of
  milliseconds (the largest 1.07 s, `L0c` at 8): a descheduled participant under the other
  agents' load. The medians over three rounds are robust to one such round; the maxima are in
  the files.

**44.1 and 96 kHz** (`cost_44100.txt`, load 13.6-24.7; `cost_96000.txt`, load 10.6-21.2; two
rounds, so min / max of the two; periods 22.68 and 10.42 µs; shares at the larger):

| Participants | 44.1 kHz: L0 | A | B | 96 kHz: L0 | A | B |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 12.6 / 13.6 | 12.6 / 12.9 | 11.4 / 12.4 | 27.5 / 30.0 | 27.9 / 28.1 | 25.2 / 25.8 |
| 2 | 8.9 / 9.1 | 8.5 / 8.7 | 8.1 / 8.2 | 17.8 / 17.8 | 16.8 / 18.1 | 14.5 / 16.2 |
| 3 | 8.7 / 9.3 | 5.8 / 6.3 | 5.2 / 5.5 | 16.2 / 17.1 | 10.8 / 11.2 | 10.1 / 11.5 |
| 4 | 5.2 / 6.2 | 4.2 / 4.3 (19%) | 3.9 / 3.9 (17%) | 11.9 / 12.0 (115%) | 8.4 / 8.6 (83%) | 7.9 / 8.0 (77%) |
| 6 | 6.6 / 7.0 | 4.6 / 11.2 (one stall) | 4.3 / 4.3 | 12.9 / 26.4 (stall) | 10.3 / 45.4 (stall) | 8.9 / 9.0 |
| 8 | 6.5 / 17.5 (stall) | 4.0 / 4.2 | 3.5 / 4.3 | 20.8 / 205 (stalls) | 8.8 / 12.7 | 9.1 / 16.6 |

At 96 kHz on 4 participants the board alone takes 77-115% of the period, and the worst blocks
(smaller of the two rounds) 82% (B), 88% (A) and 150% (L0) of the 1333 µs block.

### 6.3 The mics: in the kernel, or trailing in mode order

`TwoAxisBridge::radiate` (two mics, serial double chains in mode order) and the per-sample copy
of the mode velocities a trailing participant needs (`revise/out/radiate.txt`, `radiate_r2.txt`,
load 28-35, minima of 7 and 11 rounds); the study's engine table gives the same chains at load
5.8-7.9 (`radiate` with the mics minus the bank alone, 6.1):

| Rate (modes) | `radiate` per sample | share of the period | the copy of $v$ |
| --- | --- | --- | --- |
| 44.1 kHz (3150) | 7.3 µs (study); 13.1 µs here | 32%; 58% | 0.18 µs |
| 48 kHz (3433) | 8.3 µs (study); 13.8 µs here | 40%; 66% | 0.19-0.20 µs |
| 96 kHz (6898) | 16.9 µs (study); 30.4 µs here | 162%; 292% | 0.43-0.45 µs |

- With L0 the mics run on a participant that trails the cluster: on the Kirchhoff count
  8.3-13.8 µs of its time per sample at 48 kHz, about 0.4-0.7 of a core, off the critical path;
  the capture adds 0.1 µs at 4 participants (L0c against L0: 6.06 against 5.97 µs).
- Two serial chains of 3433 fused multiply-adds per mic, 4 cycles each, predict 8.6 µs at
  3.2 GHz (derived): `radiate` is latency-bound, and the study's 8.3 µs is that bound; this
  revision's 13.1-13.8 µs reflect the load.
- At 96 kHz with every mode to 0.45 fs (Q5; 6898 modes on the Kirchhoff count) `radiate`
  alone exceeds the period (162%): L0 needs two trailing participants there, one per mic, or
  ADR-0003 Q8(b)'s partial sums. With a cap near the top of the audio band instead, about 3433
  modes on the Kirchhoff count, it takes about 8.3 µs of the 10.42 µs period, one participant's
  work.
- With Mindlin's count (Q2) these sizes grow, since `radiate`'s chains run over every mode: at
  48 kHz (9265 modes) about 22.4 µs, more than the 20.83 µs period, so L0 needs two trailing
  participants, one per mic (about 11.2 µs each), or ADR-0003 Q8(b)'s partial sums; at 96 kHz
  even one participant per mic does not fit, about 22.4 µs against the 10.42 µs period with the
  cap near the top of the audio band (9265 modes) and about 84 µs with every mode to 0.45 fs
  (34 763), so there ADR-0003 Q8(b)'s partial sums are needed, their time at these counts not
  measured (scaled linearly from 8.3 µs, as `artifacts/physics-roadmap/fix-r2/g4_costs.txt` §1
  does; `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §2).
- With A and B the mics are inside the kernel: 0.8-1.6 µs (6.2), no extra participant.
- Single-threaded (offline renders), L0 and `radiate` together take about 23 µs per sample at
  48 kHz on the Kirchhoff count (L0's median of 14.6 plus `radiate`'s 8.3; 110% of the
  period), against A's 13.3 and B's 12.7 (medians).
- The mics do not depend on the port model: per-string ports leave this subsection unchanged,
  except that the coupled table's mode count (3496-3545) replaces 3433.

### 6.4 With the strings' memory traffic

A string-like streaming kernel over 765 KiB in total (the piano's string working set, ADR-0003
6.1), split across the participants, runs as a second fork-join per sample. The stream alone and
each board with the stream alternate within every round (`revise/out/cost_stream_48000.txt`,
load 7.6-29, 3 rounds; the draft's runs were separate, at different loads):

| Participants | stream alone | L0 + stream | A + stream | B + stream | the board adds (medians): L0 / A / B |
| --- | --- | --- | --- | --- | --- |
| 1 | 11.2 / 11.5 | 25.0 / 25.9 | 25.1 / 25.5 | 24.1 / 24.6 | 14.4 / 14.1 / 13.2 |
| 2 | 5.9 / 6.1 | 15.0 / 15.4 | 15.0 / 15.8 | 14.7 / 14.7 | 9.3 / 9.7 / 8.6 |
| 3 | 4.2 / 4.4 | 14.3 / 14.3 | 10.7 / 11.1 | 10.0 / 10.1 | 9.9 / 6.6 / 5.7 |
| 4 | 3.4 / 3.5 | 10.6 / 10.7 | 8.6 / 8.7 | 8.1 / 8.1 | 7.1 / 5.1 / 4.6 |
| 6 | 2.0 / 2.0 | 9.5 / 9.8 | 8.2 / 9.2 | 7.8 / 7.8 | 7.8 / 7.2 / 5.8 |
| 8 | 1.8 / 1.9 | 8.5 / 8.5 | 6.8 / 6.8 | 6.5 / 6.6 | 6.6 / 4.9 / 4.7 |

- At 4 participants the stream costs the board 1.1 µs (L0), 0.1 (A) and 0.2 (B) over the board
  alone; single-threaded 0.5-0.8 µs (A, B).
- At 4 participants, worst block (median over rounds) and CPU: stream alone 499 µs (19%),
  0.69 cores; L0 + stream 1418 µs (53%), 2.05 cores; A + stream 1183 µs (44%), 1.67 cores;
  B + stream 1119 µs (42%), 1.57 cores.
- The stream is not the engine's string kernel: it stands in for the traffic only. The cost
  study's runs with the same stream at landing-point ports are in 6.10.

### 6.5 The piano (estimates) and the budgets

ADR-0003's measured typical scene: 22.5 µs single-threaded, of which today's 300-mode board is
2.1 µs (free pass 0.67, apply 1.44; ADR-0003 3.2), and 9.0-9.2 µs at 4 participants under S1,
where of the board only its apply (1.44 µs) sits on the serial path (ADR-0003 3.6). The full
board's increment with the stream (6.4) replaces today's board. ADR-0003's typical scene has
no output path: A's and B's increments include the mics, L0's does not. At today's 32 ports:

| Form | Single-threaded: 22.5 − 2.1 + the board's increment | 4 participants (S1): 9.1 − (1.44 to 2.1) + the increment |
| --- | --- | --- |
| L0 | 34.8 µs (167%); with `radiate` about 43 µs (207%) | 14.1-14.8 µs (68-71%), plus `radiate` on a trailing participant (0.4-0.7 of a core) |
| A | 34.5 µs (166%) | 12.1-12.8 µs (58-61%) |
| B | 33.6 µs (161%) | 11.6-12.3 µs (56-59%) |

- The cost study's estimate for the same 32 ports, by ADR-0003 3.5's S2 model with its board
  measured at load 10.6-30, agrees: 36.3 µs single-threaded and 11.3-15.1 µs at 4 participants
  (A; `bridge/cost/out/scenes.txt`).
- **Worst block** at 4 participants (measured, the board with the stream, median over rounds):
  L0 53%, A 44%, B 42% of the block period. The typical scene's own worst block with the full
  board is not measured (A8 measures it).
- **CPU** at 4 participants (measured increment over the stream alone): L0 +1.36 cores (plus
  `radiate`'s 0.4-0.7), A +0.98, B +0.88. With ADR-0003's typical scene at about 1.8 cores
  at 4 participants (spinning included; its section 8): about 2.7 (B) to 3.9 (L0 with
  `radiate`'s 0.7) cores in all (estimate; `fix2/out/derived2.txt`, 8.).
- **With per-string ports** (Q1; 6.10, estimates from measured parts). With L0, whose board is
  not measured there (up to about twice A's time), the typical scene takes about 451 µs
  single-threaded and 122.7-126.5 µs at 4 participants (5.9-6.1 periods), the ff chord's contact
  samples about 467 and 134.5-138.6 µs (`adr0004/out/derived_adr0004.txt`, 1.). With A or O the
  typical scene takes 245-277 µs single-threaded and 64.5-72.7 µs at 4 participants (310-349% of
  the period) with the host solve's p50, 66.1-74.3 µs (317-357%) with its mean; the ff chord's
  contact samples 261-294 and 76.3-84.8 µs (77.9-86.4 with the mean). A pedal ramp adds 242 µs
  per sample at 4 participants. The board's CPU at 4 participants is 1.4 cores for the board
  alone (A).
- **Budgets.** DESIGN.md L533's "25% of one core" for typical playing cannot be met
  single-threaded by any form (161-207% at 32 ports; per string about 21.6 times real time with
  L0's estimate and 11.7-13.3 times with A or O), as it is not by today's typical scene (106-108%,
  ADR-0003 1.1). ADR-0003 Q4, which you approved on 2026-12-07, replaces it by two numbers per
  scenario from A8: the worst block's share of the period and the total CPU at the default
  participant count. With the full board at today's 32 ports those are about 42-53% (worst block,
  board and stream) and 2.7-3.9 cores (estimate); with per-string ports the typical scene's work
  alone is about 5.9-6.1 periods at 4 participants with L0 (an estimate) and 3.1-3.6 with A or
  O (3.1-3.5 with the host solve's p50, up to 3.6 with its mean), so no block fits. L533's
  values come from A8 (ADR-0003 section 8, under its Q4 as approved); these numbers and
  6.10's are its inputs. DESIGN.md L590's "tested in Live" for M3 keeps its words and is read
  as ADR-0003 9.2's A9 reads it: the plugin goes through A9's Live checklist, and the passages
  over the period (with per-string ports, every M3 scene) are checked offline, in bdsmrender and
  as Live's offline bounce, which must null against each other, and are reported with their
  shortfall. With per-string ports the piano's reactive parts are built to run live; it plays
  live once the optimization work, which goes on now and is never deferred, brings it under
  the period, and until then it renders offline (your decision of 2026-12-06). L537 is Q7's,
  approved: a reported number.

### 6.6 Mindlin counts and 96 kHz

The stand-in's weights tiled to each count (the kernel's cost does not depend on the values;
frequencies spread below 0.45 fs). 32 ports; µs per sample, min / max of two rounds
(`revise/out/cost_mindlin_*.txt`, load 11.7-27.9):

| Modes (what) | Rate (period) | P = 1: L0 / A / B | P = 4: L0 / A / B | P = 8: L0 / A / B |
| --- | --- | --- | --- | --- |
| 3433 (Kirchhoff, for comparison) | 48 kHz (20.83 µs) | 13.5 / 13.3 / 12.3 | 5.9 / 4.7 / 4.3 | 5.5 / 4.1 / 3.7 |
| 8021 (Mindlin, smeared) | 44.1 kHz (22.68 µs) | 33.3 / 31.4 / 31.2 | 13.3 / 9.5 / 9.0 | 11.1 / 8.6 / 8.0 |
| 9265 (Mindlin, smeared) | 48 kHz | 38.3 / 36.1 / 36.1 | 14.3 / 10.7 / 10.0 | 14.2 / 9.4 / 8.6 |
| 19 436 (Mindlin, bare: M10's upper bound) | 48 kHz | 81.4 / 81.6 / 79.8 | 26.6 / 21.1 / 21.7 | 28.9 / 16.5 / 15.7 |
| 34 641 (Mindlin, smeared) | 96 kHz (10.42 µs) | 150 / 173 / 148 | 44.5 / 48.3 / 41.3 | 41.2 / 29.0 / 26.5 |
| 74 266 (Mindlin, bare) | 96 kHz | — | 96.6 / 101.7 / 86.6 | 62.0 / 55.7 / 49.8 |

(Minima; the maxima are in the files.)

- **48 kHz, Mindlin smeared:** the board alone takes 48-69% of the period at 4 participants
  (B, A, L0) and 41-68% at 8; with the strings, ADR-0003's typical scene at 4 participants would
  be about 9.1 − 1.44 + 10.0-14.4 ≈ 18-22 µs, 85-106% of the period (estimate, before the
  strings' traffic). At 44.1 kHz: 40-59% for the board alone at 4 participants.
- **M10's upper bound (bare)** does not fit at 48 kHz: 101-128% of the period at 4 participants
  for the board alone, 75-139% at 8; at 96 kHz 8-10 times the period at 4 and 5-6 times at 8.
- **96 kHz:** with the Kirchhoff count the board alone takes 77-115% of the period at 4
  participants (6.2); with Mindlin's smeared count 4-5 times the period at 4 and 2.5-4 times
  at 8. A full Mindlin set to 0.45 fs at 96 kHz does not run in real time on this machine; it
  renders offline while the optimization work on it goes on, not deferred.
- Where the time goes: the kernel streams about 184 bytes per mode per sample (6.7); at 9265
  modes and more the per-participant shares leave the L1 (about 416 KiB each at 4 participants),
  but, unlike the strings' kernel, which ADR-0003 6.1 found bound by the L2's bandwidth, the
  board's is not: A at 4 participants takes 1.37 ns per mode at 3433 modes, 1.15 at 9265 and
  1.09 at 19 436, moving 134-169 GB/s, 0.49-0.65 of the 262-272 GB/s one cluster's L2 delivers
  to 4 participants (`artifacts/precision/check2/out/l2bw.txt`;
  `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §3). Its time follows its arithmetic and
  synchronizations, as per string (6.10).
- With per-string ports these costs scale with modes × ports. On the cost study's 8700-mode
  proxy (6.10) the board alone at 4 participants takes, with L0 (not measured), up to about
  305 µs, twice A's 152.7 µs (325 µs scaled to 9264 modes; estimates,
  `adr0004/out/derived_adr0004.txt`, 1.), and with the Level-1 forms 138-186 µs (B', A, O),
  about 147-198 µs scaled to the coupled Mindlin count (9264, 6.5% more;
  `fix2/out/derived2.txt`, 7.).
- The mode counts in this subsection's table and in 6.7 are those the runs used, without
  3.2's edge-shear modes (0.2-0.4% fewer; 34 763 and 74 398 at 43.2 kHz, 19 485 bare at
  21.6 kHz); the cost is linear in the count.

### 6.7 Working set

Bytes streamed per mode per sample at 32 ports: L0 152 (32 float weights, 3 state and 3
coefficient values) plus `radiate`'s 32 on its own participant (4 double mic rows); A 184 (L0's
plus the mic rows in double); B 188 (plus the free-velocity array). The board alone (A), bytes
streamed per sample (decimal: modes times 184 bytes):

| Modes | 3150 | 3433 | 6898 | 8021 | 9265 | 19 436 | 34 641 | 74 266 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| What | Kirchhoff 44.1 kHz | Kirchhoff 48 kHz | Kirchhoff 96 kHz | Mindlin 44.1 kHz | Mindlin 48 kHz | bare 48 kHz | Mindlin 96 kHz | bare 96 kHz |
| A, per sample | 580 KB | 632 KB | 1.27 MB | 1.48 MB | 1.70 MB | 3.58 MB | 6.37 MB | 13.7 MB |

With the strings' 765 KiB (ADR-0003 6.1, 48 kHz) the per-sample working set at 32 ports is about
1.4 MiB at 48 kHz with the Kirchhoff count, 2.5 MiB with Mindlin's smeared count and 4.3 MiB
with the bare one; DESIGN.md L537 says "1 MB or less (fits in L2)". The M2 Pro's L2 is 16 MiB
per 4-core cluster. At 96 kHz the strings' share also grows (not measured).

With per-string ports (the cost study's layout model, `bridge/cost/py/memory.py`, applied to
this ADR's counts in `finish/out/derived.txt`, 3., which counts "MB = 2^20 bytes", given here
in MiB; board, host matrix $\mathcal MY_H$ and strings):

| Rate, modes | 32 ports | per key (176 rows) | per string (468 rows) |
| --- | --- | --- | --- |
| 48 kHz, Kirchhoff, the bridge's table (3496-3545) | 1.41-1.42 MiB | 3.61-3.65 MiB | 9.11-9.21 MiB |
| 48 kHz, Mindlin smeared with the bridge (9264) | 2.46 MiB | 7.84 MiB | 19.85 MiB |
| 48 kHz, Mindlin bare plate (19 436) | 4.33 MiB | 15.3 MiB | 38.8 MiB |
| 96 kHz, Kirchhoff (6898) | 2.03 MiB | 6.11 MiB | 15.45 MiB |
| 96 kHz, Mindlin smeared (34 641) | 7.11 MiB | 26.4 MiB | 67.1 MiB |

Per string the float weights are 69% of it with the Kirchhoff count and 84% with Mindlin's
(`bridge/cost/out/memory.json`). Per string with the Kirchhoff count it fits one cluster's
16 MiB L2; with Mindlin's count it does not. These are the float build's sizes: in double the
Kirchhoff count's per-string working set at 48 kHz is about 16.0-16.5 MiB (16.04 on the bare
stand-in, 16.45 with bound A's table; `artifacts/precision/cost/board/out/memory_fd.txt`), at
that L2's capacity, not inside it (1.4). Q7.

### 6.8 Plan time and control rate

C++ timings with repeats (`revise/out/gen.txt`, load 30.5-31.4; min / median ms; a control
tick is 32 samples: 0.726 ms at 44.1 kHz, 0.667 at 48 kHz, 0.333 at 96 kHz):

| Rate (modes) | `board_standin_generate` (modes, weights, far-field mics) | board bank rebuilt (designs, weights, $Y_0$) | warp compensation | morph interpolation (39 values per mode) | near-field tables (every mode, 2 mics; timed once) |
| --- | --- | --- | --- | --- | --- |
| 44.1 kHz (3150) | 1.97 / 2.02 | 2.18 / 2.21 | 0.061 / 0.062 | 0.033 / 0.037 | 5.6 s |
| 48 kHz (3433) | 2.17 / 2.88 | 2.42 / 3.03 | 0.068 / 0.184 | 0.039 / 0.075 | 6.9 s |
| 96 kHz (6898) | 4.18 / 5.25 | 4.87 / 5.63 | 0.137 / 0.206 | 0.082 / 0.115 | 36.0 s |

- **Ticks** (medians): generation takes 2.8, 4.3 and 15.7 ticks at 44.1, 48 and 96 kHz (the
  check's count of about 16 at 96 kHz holds), the bank rebuild 3.0, 4.5 and 16.9, the
  near-field tables about 7 700, 10 300 and 108 000.
- **The bridge's table** is generated offline in Python by one dense generalized eigensolve
  (memory $\propto n^2$, time $\propto n^3$; $n$ = the plate's Ritz functions plus the bridge's
  1154). Measured for the 48 kHz cap (21.6 kHz) on the loaded machine: about 2 min and 5 GB per
  board (Kirchhoff, basis to twice the cap, $n$ = 8052), 3.5 min and 8.5 GB (Mindlin, 1.1 times,
  $n$ = 12 077), 7.8 min and 12.3 GB (Mindlin, 1.25 times) (`bridge/physics/INDEX.txt`,
  `fix2/INDEX.txt`). For 96 kHz's cap (43.2 kHz), scaled from those runs (estimates;
  `check3/out/derived3.txt`, 3., with the counts of `check3/out/mcount96.txt`):

  | Board, basis | $n$ | Memory | Time |
  | --- | --- | --- | --- |
  | Kirchhoff, 1.5-2 times the cap | 11 528-15 000 | 10-17 GB | about 6-13 min |
  | Mindlin smeared, 1.0 times the cap | 35 917 | about 75 GB | about 1.5 h |
  | Mindlin smeared, 1.1 times (the 48 kHz tables' margin) | 43 438 | about 109 GB | about 2.7 h |

  The Kirchhoff table fits this 32 GB machine; the dense Mindlin solve does not. Carrying out
  Q2 at 96 kHz therefore includes one of:
  - a solver that never forms the $n\times n$ matrices: the plate block is diagonal in its own
    modes and the bridge enters through about 2300 quadrature points along the glue line
    (`bp_model.py`: 4 mm panels, 4 points each), a term of rank $r$ at most about 27 000 with
    its six stiffness and six inertia fields; shift-invert in frequency windows with Woodbury's
    identity, writing each window's port and mic weights and dropping its eigenvectors, needs
    memory of order $(n + r)\,r$, at most about 16 GB at $n$ = 43 438 and less if the rank is
    lower in effect (derived; not built, its time not estimated);
  - Craig-Bampton with the glue line as the interface, which Q8 needs for the membrane
    anyway;
  - or a machine with about 128 GB.

  No 96 kHz table to the cap exists yet: the physics study's tables stop at 32 kHz (5093-5276
  modes), and its 96 kHz renders (4.6) used them, with modes to 0.33 fs. At 468 rows the
  host's plan-time work grows too: building $Y_H$ takes 537 ms and its refactor 141-156 ms with
  the engine's scalar code (`bridge/cost/out/ticks.txt`).
- **What a wood morph must do.** DESIGN.md L225's morph interpolates neighbouring precomputed
  tables. Per morph step it interpolates every per-mode value and rebuilds the bank ($Y_0$
  included): about 3, 5 and 17 ticks per step at 44.1, 48 and 96 kHz at 32 ports (the host
  matrix's refresh not included; at 468 rows that refresh alone is about 0.7 s with the engine's
  scalar code). A morph step must therefore be spread over ticks or run on a worker (the
  acoustics research proposes multi-tick control jobs for ADR-0003), landing at a plan-fixed
  tick so that nothing depends on timing (ADR-0003 2.1). The near-field tables and the bridge's
  table cannot be recomputed at control rate: they belong to the precomputed tables, per
  material and rate, as DESIGN.md L234 already plans for the FEM's weights.
  *Amended 2026-12-23 by ADR-0014 (4.6; not built yet):* no step of a morph is made while
  the sound runs. The morph runs through versions that are prepared in the background, each
  with its bank, its host matrix and its mic weights ready; one takes over from the next
  within a fifth of a second.
- **Mindlin generation** (a 3×3 eigenproblem per candidate $(i, j)$, more modes) is not timed.
  Estimate from the counts: about 2.5-5 times the Kirchhoff generation, roughly 7-9 ms at 48 kHz
  and 25-30 ms at 96 kHz, and as much again for the bank rebuild.

### 6.9 The residual term

Two 32×32 double products per sample (the trapezoidal spring of 3.3; its constant part joins
$Y_H$ at plan time): 0.4-0.5 µs per sample single-threaded, minima of 7 and 11 rounds
(`revise/out/resid.txt`, `resid_r2.txt`, load 30-34). It runs with the board's free pass and
after the host solve: on the participant that folds A's or B's partials, or split by port
ranges with L0's phase 2.

At 468 rows the term is one or two 468×468 double products per sample: one if $C_\text{res}e$ is
kept from the previous sample (derived). By the cost study's timing of the same product (the
host's row strips): 26.6 µs per product single-threaded, and at 4 participants 9.1 µs at the
strips' p50 or 10.8 µs at their mean (the per-sample times are long-tailed), so 27-53 µs
single-threaded and 9-18 µs (p50) or 11-22 µs (mean) at 4 participants (`finish/out/derived.txt`,
5.; `bridge/cost/out/tables.txt`). Split by row strips it is Level 0, like the host's
$\delta_0$. Folding it into the host's own product (exact algebra) is untried.

### 6.10 Landing-point ports (the cost study)

**Amended 2026-12-23 by ADR-0016 (built in M3) and ADR-0013 (not built yet).** Dampers act on the modes of
their strings alone, and retunes keep the host's matrix. So a pedal ramp costs nothing at
the host, at any number of rows, and the figures below for a pedal ramp's tick and for the
downdate fall away. What keeps this board from being played live is then its modes.

`bridge/cost/` measured the board kernel at 16, 88 and 234 ports per axis (32, 176 and 468 rows)
in the Level-1 forms of section 5 (A, B' and O; the cost study's "B" is B', end flows from the
host solve), the host system built from the real Craig-Bampton strings (the engine's column
form, row strips, the strips split), and the control-tick updates, on the stand-in's 3433 modes
at 48 kHz and 6898 at 96 kHz, with an 8700-mode proxy for Mindlin's count (the stand-in's
shapes, frequencies compressed: cost only). Minima of interleaved rounds
at load 10.6-30; every number needs P1's quiet machine, the 8-participant ones most (up to 57 of
280 worker samples landed on efficiency cores). With the bridge's table the board's work grows by
its mode count, +2-3% (3496-3545 modes; linear in modes × ports). L0, the Level-0 form, was not
built with a runtime port count: its row gives 6.2's measurement at 32 rows and, at 176 and 468
rows, the estimate of 5.2 (up to about twice A's time; `adr0004/out/derived_adr0004.txt`, 1.).

| Per sample, 48 kHz unless stated | 16 segments (H = 32) | per key (H = 176) | per string (H = 468) | Source (`bridge/cost/out/` unless stated) |
| --- | --- | --- | --- | --- |
| Board alone, L0 (Level 0), at 1 / 4 / 8 participants | 6.2's kernel: 13.5 / 5.9 / 5.5 µs, no mics (`radiate` 8.3-13.8 µs on a trailing participant, 6.3) | not measured: up to about 147 / 40 / 32 (estimate) | not measured: up to about 396 / 108 / 76 (estimate) | `revise/out/cost_main_48000.txt`; `adr0004/out/derived_adr0004.txt`, 1. |
| Board alone, A, at 1 / 4 / 8 participants | 16.1 / 5.2 / 4.4 µs | 73.7 / 20.2 / 15.8 | 197.8 / 53.8 / 37.9 | `tables.txt` |
| Board alone, B' (the cost study's "B"; end flows from the host solve) | 14.8 / 5.0 / 4.0 | 63.3 / 18.3 / 13.3 | 165.0 / 45.1 / 29.7 | the same |
| Board alone, O (end flows as B'; next free flow from $Y_b$) | 12.9 / 4.5 / 4.0 | 56.0 / 16.0 / 14.0 | 230.7 / 49.4 / 35.0 | the same |
| Board alone, 5.1's B: B' plus one $H\times H$ product for $f_\text{free} + Y_0e$ (estimate: B' plus the host strips' time) | 6.2's kernel: 12.3 / 4.3 / 3.7 | 66.9 / 19.2 / 14.9 | 191.6 / 54.2-55.9 / 35.5-35.8 | the same; `check3/out/derived3.txt`, 4. |
| A at 4: worst block, median over rounds (share of 2667 µs); in the fastest round; CPU | 1671 µs (63%); 694 µs (26%); 1.08 cores | 4214 µs (158%); 2652 µs (99%); 1.47 | 9356 µs (351%); 7335 µs (275%); 1.39 | the same |
| A with the 765 KiB string stream, at 4 (the stream alone 3.5) | 9.0 | 23.9 | 56.1 | the same |
| Host $\delta_0$: engine's column form / row strips / strips at 4 (p50) / at 8 (p50) | 0.19 / 0.09 / 0.12 / 0.46 | 4.74 / 3.55 / 0.88 / 1.62 | 32.9 / 26.6 / 9.1 / 5.8 | the same |
| Host strips at 4 / at 8, mean per sample (minimum; median over rounds) | 0.19 (0.47) / 0.50 (3.43) | 0.93 (2.06) / 1.65 (5.36) | 10.8 (13.6) / 6.1 (9.7) | the same |
| 96 kHz (6898 modes, period 10.42 µs): board alone at 4, L0 / A / O | 6.2's 11.9 / 9.3 / 8.0 | up to about 75 (estimate) / 37.3 / 27.2 | up to about 216 (estimate) / 108.2 / 84.0 | the same; `adr0004/out/derived_adr0004.txt`, 1. |
| 8700-mode proxy (6% below the coupled Mindlin count, 9264): board alone, L0 at 1 / 4 / 8 (not measured; estimate) | 6.6's tiled 9265 modes: 38.3 / 14.3 / 14.2 | up to about 344 / 96 / 63 | up to about 1136 / 305 / 183 | `revise/out/cost_mindlin_*.txt`; `adr0004/out/derived_adr0004.txt`, 1. |
| the same, A, at 1 / 4 / 8 | 39.2 / 11.5 / 9.3 | 172.2 / 48.1 / 31.5 | 567.8 / 152.7 / 91.6 | the same |
| the same, B' / O at 4 | 10.9 / 9.7 | 44.2 / 36.1 | 138.4 / 185.5 | the same |
| Working set with the strings (A) | 1.40 MiB | 3.57 MiB | 9.00 MiB | `memory.txt` |

(This ADR's other worst blocks, 6.2-6.5, are medians over rounds. The host's
per-sample times are long-tailed: the scenes below add its p50; with its mean the per-string
scenes at 4 participants rise by 1.6 µs, `fix2/out/derived2.txt`, 8. The proxy costs 1.8-3.8
times the Kirchhoff count's board at 468 rows: A 2.4-2.9, B' 2.6-3.1, O 1.8-3.8 at 1, 4 and 8
participants; scaled to 9264 modes add 6.5%, `derived2.txt`, 7. L0 is the default (Q3); at 176
and 468 rows it may take up to about twice A's time, so the Level-1 forms gain most there. With
Q3's kind (1) alone, A is the only faster form here: 197.8 / 53.8 / 37.9 µs per string.)

Control ticks and plan time (`ticks.txt`, load 12-20; a 32-sample tick is 0.667 ms):

| Per tick | H = 32 | H = 176 | H = 468 |
| --- | --- | --- | --- |
| one key's dampers (C4), serial | 0.3 µs | 11.3 µs | 250 µs |
| an 8-key chord's dampers, serial | 1.8 µs | 92.9 µs | 2.0 ms |
| a pedal-ramp tick (every damped row: 30 / 138 / 354): serial / split at 4 / at 8 | 4.4 µs | 0.81 / 0.73 / 0.45 ms | 14.7 / 7.75 / 4.83 ms |
| … per sample during a ramp, at 4 participants | 0.14 µs | 22.7 µs | 242 µs |
| building $Y_H$ (plan time) / refactoring it at a tick, over the tick kinds above (the engine's scalar code) | 2.2 / 0.04 ms | 65 / 6.1 ms | 537 / 141-156 ms |

(The refactor is the tick table's in every column; ADR-0003 15.3 item 2 and the physics roadmap
quote its minima, 0.04, 6.1 and 141 ms. The plan-time factor timed with the build,
`factor_host`, took 0.04, 6.15 and 151 ms.)

The scenes (estimates: measured parts in ADR-0003 3.5's model with the S2 path, the board added
as its own phase; `scenes.txt`; shares of the 20.83 µs period in `finish/out/derived.txt`, 7.;
L0's rows replace A's board time by twice it, `adr0004/out/derived_adr0004.txt`, 1.):

| Scene, µs per sample | today | 16 segments | per key | per string |
| --- | --- | --- | --- | --- |
| typical, L0, 1 participant (estimate: its board twice A's, plus `radiate`'s 8.3 µs) | 22.5 | about 43 (6.5, measured parts) | 179.3 | 450.6 (21.6 periods) |
| typical, L0, 4 participants (`radiate` trailing) | 6.8-10.6 | 14.1-14.8 (6.5, S1) | 47.3-51.1 | 122.7-126.5 (5.9-6.1 periods) |
| ff chord, contact samples after P2, L0, 1 / 4 participants (estimate) | 35.8 / 17.9-22.0 | — | 192.3 / 58.2-62.3 | 467.1 / 134.5-138.6 |
| typical, Level-1 forms, 1 participant | 22.5 | 36.3 (A) | 79.6 (O) | 244.5-277.4 (A, O) |
| typical, Level-1 forms, 4 participants (workgroup to no-workgroup set) | 6.8-10.6 | 11.3-15.1 (54-72%) | 22.9-26.6 (110-128%) | 64.5-72.7 (310-349%) |
| ff chord, contact samples after P2, Level-1 forms, 1 participant | 35.8 | 48.9 (A) | 92.6 (O) | 261.0-293.9 |
| the same, 4 participants | 17.9-22.0 | 22.1-26.2 | 33.7-37.9 | 76.3-84.8 |
| the host downdate per sample during a pedal ramp, 4 participants | 0.14 (the whole tick's work: about 0.75, ADR-0003 3.3) | 0.14 | 22.7 | 242 |
| typical, 8700-mode proxy, 1 / 4 participants | — | 59.4 / 17.6-21.3 (A) | 178.5 / 42.9-46.7 (O) | 614.5 / 167.8-171.5 (A) |

- **Bandwidth: where it binds, and where it does not.** Per string the board's float weights
  are 6.5 MB per sample (`finish/out/derived.txt`, 8.). One cluster's L2 delivers 262-272 GB/s
  to 4 participants and both clusters' 511-519 GB/s to 8, measured with this harness's own
  fork-join pool and work interval (`artifacts/precision/check2/out/l2bw.txt`).
  - *At 48 kHz on one cluster the kernel is not bound by bandwidth.* The weights fit one
    cluster's 16 MiB L2 with the host and the strings (9.0-9.2 MiB in all, 6.7). A's kernel
    moved them at 121 GB/s on 4 participants here (53.8 µs) and at 129 GB/s in the precision study
    (50.4 µs, `artifacts/precision/check2/out/board/board_tables.txt`); B' and O at 144 and
    131 GB/s (`artifacts/physics-roadmap/review-adversarial-r4/r4_checks.txt` S5): about half
    of what that L2 delivers. Their time follows their arithmetic and synchronizations more
    than the weights' bytes (`artifacts/precision/FINAL_CHECK.json`, issue 2). On 8
    participants A moved 171 GB/s and B' 218, 0.33-0.43 of both clusters' L2. This holds in
    the float build. In double the per-string working set at 48 kHz is about 16.0-16.5 MiB
    (the board 12.9 MiB bare and 13.3 MiB with bound A's table, the host 1.7, the strings 1.5;
    `artifacts/precision/cost/board/out/memory_fd.txt`), at that L2's 16 MiB capacity, not
    inside it. The precision study timed the double kernel alone (2.05-2.13 times float's on 4
    participants, 2.10 with a string-like stream and without the host matrix; 1.4), so whether
    the whole double scene stays bound by its arithmetic is not measured: it may cost up to the
    beyond-L2 factor below (section 12, open items).
  - *Beyond one cluster's L2 it binds.* On the 8700-mode proxy (18.8 MiB with the host and the
    strings, `memory.txt`) A took 2.84 times its Kirchhoff time on 4 participants for 2.53
    times the modes, while at 96 kHz's Kirchhoff count, which still fits (15.5 MiB), 2.01 times
    for 2.01 times. In double the weights double (13 MB per string at 48 kHz, where the whole
    working set sits at the L2's capacity, above); at 96 kHz or on the proxy (26-33 MB) they
    leave one cluster's L2, and the precision study measured A at 3.0-3.3 times float's time on
    that cluster's 4 cores, moving 69-79 GB/s (1.4;
    `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §3).
  - *L0 is where it could bind first.* L0 streams the weights twice per sample (5.2): 13 MB per
    string in float and 26 MB in double, at least about 48-50 and 95-99 µs of one cluster's L2
    traffic per sample if the weights stay in that L2, which in double is not assured (above).
    It is not measured at 468 rows; 5.2's estimate, up to about twice A's time, allows that
    second pass as much time as A's whole pass.
  - *What real time would need.* At 48 kHz one pass needs 311 GB/s, more than one cluster's L2
    delivers and about 60% of both clusters'; L0's two passes need 620 GB/s, more than both.
    Per key the weights are 2.4 MB: one pass needs 116 GB/s and L0's two 232 GB/s, both within
    one cluster's L2 rate; A moved 120 GB/s (`finish/out/derived.txt`, 8.).
- **Exact pieces** (Level 0, verified bit-identical): the host's $\delta_0$ as register-blocked
  row strips equals the engine's column form, also split over 2, 3, 4 and 8 participants (0 of
  2000 samples differ at every H; `raw/checks/host_bit_identity.txt`); the tick downdates split
  by rows along the engine's own rank-one path, which the engine's cost model picks at every
  measured size (`ticks.txt`). Woodbury's tiled final pass, split the same way, equals the
  engine's serial Woodbury pass bit for bit, but it is Level 0 only where the plan's own path
  is Woodbury, which it is nowhere measured: switching a plan from the rank-one path to Woodbury
  is Level 1 against today's step, and choosing the path by the participant count is excluded
  (ADR-0003 2.1). The contact Schur rows cost the same at every H.
- **Thread-count invariant, not Level 0:** the board's fold split by port groups of any size. It
  keeps the bits of A's, B''s or O's own fold order (90 of 90 runs, section 5), but that order is
  already Level 1 against today's step: the split is invariant within the Level-1 form's order.
- **Ticks.** The per-string ramp's rank-354 downdate is 77.5 M multiply-adds per tick, at least
  0.73 ms on 4 cores at peak FMA rate against the 0.667 ms tick (the cost study). A refactor of
  the symmetric 468-row block is about 34 M multiply-adds ($H^3/3$; `finish/out/derived.txt`,
  6.), under half, but the engine's scalar refactor takes 141-156 ms, and forming
  $\mathcal MY_H$ explicitly adds about $H^3$ again; whether a blocked factor with triangular
  solves fits a tick, and what it does to the per-sample solve, is untried. Such a refactor would
  replace the engine's rank-one updates of $\mathcal M$ by another evaluation of the same matrix:
  Level 1 under ADR-0003 2.1, so it would come back to you and pass the accuracy gate like the
  board's forms (Q3). The engine's
  cost model picks the rank-one path at every size, and its fit (on L1-resident blocks)
  under-predicts 1.6 times at 176 rows. A lower damper update rate during ramps would change the
  control discretization, your call as a model change; lazy Woodbury (Level 1) measured slower;
  neither is proposed.
- **Not modelled:** cache sharing between $\mathcal MY_H$ (1.67 MiB at 468 rows) and the board's
  weight stream. O's $Y_be$ took 44-53 µs inside the board run against 26.6 µs alone, so the
  scene estimates are optimistic at 468 rows.
- **No exact gain** (the cost study): Woodbury in the modal direction (an $N\times N$ system,
  $N$ > $H$); a low rank in $W$ (its exact rank is $\min(N, H)$); skipping the rows of strings
  at rest or damped (every string's boundary rides on the board, so every row is live while the
  board moves; sleep keeps all host rows). Reduced precision is excluded (ADR-0003 2.1); the
  precision study recommended more precision, a double audio path, which you decided on
  2026-12-07 (5.3; 1.4 gives its cost). **Amended 2026-12-23:** an inexact one: ADR-0012.


---

## 7. The parallel plan

The board's work becomes items of ADR-0003's assignment (ADR-0003 4.2), next to the rows:

- **L0:** phase-1 items (mode ranges) and phase-2 items (port ranges, each port whole), with a
  completion count between them. Any partition, any assignment: the same bits.
- **A and B:** the 24 super-blocks, each whole on one participant, any assignment; then the
  fold (A: 24 partials per port and per mic row; B: 24 partials of the next free flow, plus
  $Y_0e$ for the end flows; B' takes them from the host solve instead). **O** (if it passes the
  accuracy gate under Q3): the same super-blocks, one weight pass each, then $Y_be$ by row strips
  for the next free flow; its end flows from the host solve, as B'.

Where they sit in ADR-0003's schedules (ADR-0003 4.3):

- **S1 (three joins).** Step 4, "the solver participant: the board's apply", becomes a fork-join
  over the board's items (two for L0), then A's or B's fold on the solver participant. That is one
  more fork-join per sample (two for L0), 0.1-0.15 µs each within a cluster (ADR-0003 3.7). The
  boundary advance (step 5) reads the end flows: L0's and A's after their last phase; B's,
  $f_\text{free} + Y_0e$, as soon as the board's efforts are known.
- **S2 (one barrier, two events; the target).** In step 5 the board's participant $b$ is
  replaced by every participant. After $E_1$ (every row's reaction in, so the board's efforts
  are known), each participant runs its board items after its strings' modal passes.
  - L0: phase-1 items, a completion count, phase-2 items; $E_2$ is "phase 2 done" (the port
    chains are the end flows).
  - A: $E_2$ is "fold done".
  - B: the end flows $f_\text{free}(k) + Y_0e(k)$ can be computed by every participant as soon as
    $E_1$ fires, so the boundary advance needs no board event and $E_2$ disappears; the
    free-flow partials are folded at the next barrier, redundantly on every participant (the
    same bits on each, like ADR-0003 4.3's redundant $\delta_0$). At 468 rows the $Y_0e$ product
    (26.6 µs single-threaded) is split by row strips instead, each row owner computing its own
    rows' end flows; B' reads them from the host solve.
  - The critical path loses the serial board apply (1.44 µs today) and gains the board's
    parallel time, plus the fold (A, B) or the second completion count (L0).
- **S3 (ADR-0003 Q7).** The board's efforts are known right after the host solve, so $E_1$
  disappears too; the board's items start with the strings' modal passes.
- **The mics.** A and B compute them inside their items. L0 leaves `radiate` to a participant
  that trails the cluster (ADR-0003 4.9), which needs each sample's mode velocities (13.7 KB per
  sample at 48 kHz) copied into a per-block ring by the phase-1 items (6.3 measures both).
- **G and the item partition are fixed per plan**; the assignment may change at any tick
  (ADR-0003 4.2).

**With per-string ports (Q1): 468 rows, one string each.**

- **Rows.** ADR-0003 4.2's unit, the row, becomes a string and an axis. Each row's two chains
  have one string term (5.2), so any assignment of strings to participants is Level 0 and LPT
  balances strings directly. A key's per-key work (its contact row, the catch, its hammer)
  spans 2-6 rows instead of 2, possibly on several owners; ADR-0003 4.3's placement (the live set
  on the solver participant) handles it unchanged.
- **The host solve becomes parallel work.** $\delta_0$ for 468 rows is one 468×468 product per
  sample, 26.6 µs as row strips single-threaded. Under S2 each row owner computes its own rows'
  strips (at 4 participants 9.1 µs p50, 10.8 µs mean), the same per-row chain as
  `host_free_phase`, so it needs no broadcast and no extra synchronization (ADR-0003 4.3, step
  3); the solver participant
  computes the live contacts' rows itself. The contact steps' $\Delta$ columns likewise by row
  owners. All Level 0 (6.10).
- **The serial path.** What stays on one participant per sample: the solver's live-set work and
  the contact solve (the contact Schur rows cost the same at every row count, 6.10), the live
  contacts' $\delta_0$ strips, and the board's fold unless it is split by port groups (a split
  that is thread-count invariant within the Level-1 form's order; the fold itself is A's, B''s or
  O's, Level 1). At ticks the downdates split by rows; a Woodbury path would add a serial
  $k\times k$ factor (1.3 ms at 176 rows, 24 ms at 468; `bridge/cost/out/ticks.txt`), so the
  split rank-one path is the measured choice (a blocked capacitance factor or a refactor is
  untried, and Level 1 unless it keeps the engine's order).
- **The board is the largest item:** per string at 4 participants up to about 108 µs with L0
  (an estimate, 5.2) and 45-54 µs with the Level-1 forms (A 54 µs; B' and O, Q3's kind (2),
  45-49 µs), against the strings' few microseconds; its items are those above, its fold by port
  groups. With S3 at per-string rows (Level 0 only if the engine's operation order matches,
  unverified; until then ADR-0003 Q7's Level 1, 5.2) its efforts are known right after the host
  solve. With O, its pass can overlap the next sample's solve and only $Y_be$ stays on the
  critical path.
- **Ticks.** ADR-0003 4.8 keeps the host's rank-one updates serial at 32 rows; its Q12 splits
  them by rows at large $H$ (its 15.4). At 468 rows a pedal-ramp tick
  takes 14.7 ms serially; each pass split by rows over the participants is bit-identical
  (Level 0): 7.75 ms at 4 and 4.83 ms at 8, still 7-12 times the 0.667 ms tick. The ramp's
  updates become a parallel tick job, and per-string pedal ramps do not run in real time on this
  machine yet (6.10). Until the tick work fits, they render offline, where they cost 150-460 µs
  per sample during a ramp, while that work goes on, not deferred (the open items of section 12
  list it).
- **Participants and memory.** The per-string board prefers 8 participants (alone up to about
  76 µs with L0, an estimate, and 30-38 µs with the Level-1 forms),
  across both clusters, where synchronization costs about 3 times more (ADR-0003 3.7). Its
  working set (9.1-9.2 MiB per sample) fits one cluster's 16 MiB L2; with Mindlin's count
  (19.9 MiB) it does not. In double the first is about 16.0-16.5 MiB, at that L2's capacity
  (1.4, 6.7).
- **ADR-0003's text.** $H$ as a plan quantity (ADR-0003's notation) and the tick's host
  updates split by rows at large $H$ (its 4.8) are ADR-0003's own changes under its Q12 (its
  1.4, last row, and 15.4), which you accepted on 2026-12-07: this ADR amends no ADR-0003 text,
  and Q1, approved, makes those changes M3 work (1.5). ADR-0003 section 8 already leaves
  DESIGN.md L537 to Q7.

**Order of work.** P3 (S1, the executor) carries the fork-join form, P4 (S2) the events, P5
(SIMD) the NEON kernels, with AVX2 versions checked bit-identical in CI. The core step that makes
the port count a plan quantity comes before the per-string board. L0 is built first. Then the
Level-1 forms of Q3, one at a time, each as one of ADR-0003 9.1's L-steps with its digest
re-baseline, and each landing only after it passes the accuracy gate (5.3).


---

## 8. What it removes, keeps and changes

- **Removes from the board's path** (amended 2026-12-22: the simplified board keeps all of it in
  the plugin, for live playing; section 12, Q6):
  - the 32 Kelvin-Voigt elements and their rules ($R_v = 4M/n$, $R_h = R_v/\kappa_{hb}$,
    $k_c = 2\pi f_NR$, $m_c$ at the warped 16 kHz);
  - the drive's high-pass at $f_N$ (`HighBandDrive`);
  - the FDN tail as the board's high band (`HighBandTail`);
  - the level match at $f_N$ (`high_band_mic_gain`, `HighBandCalibration`);
  - the network's terms in the combined audit and `high_band_dissipated`;
  - ADR-0002 5.5's in-band absorption and its diagnostic. The elements took 2.7% of C4's and 52%
    of C6's fundamental bridge loss in band; only the bank's own modes remain there (0.20-0.51 of
    $1/R$ at 1.6-2 kHz on the line-averaged segments against 0.70-0.72 with the elements; with
    the bridge 0.20-0.29 at the landing points at 2 kHz, 4.6).
  - With Q1: the 16 segments (ADR-0002 4.5's 32-row system), the rigid-lever rocking weights
    (ADR-0002 4.2) and ADR-0002 4.7's known limit (coherence within a segment).
- **Keeps:**
  - two axes per string and the rocking cross term (now the cap's own motion, through the board
    and the bridge), and the host block;
  - `BoardDescription`, which already takes modes up to 0.45 fs;
  - the board bank's energy and audits;
  - the mics: in the kernel for A and B, `radiate` for L0;
  - ADR-0002 5.4's bilinear design, unused by the board, kept for other synthetic elements;
  - the elements' and the FDN's code, only as a test reference (the A/B renders) until the modal
    path passes its tests (Q6). Then `HighBandDrive`, `HighBandTail` and the board's element
    list go. **Amended 2026-12-22:** they stay, with the simplified board, for live playing
    (section 12, Q6).
- **Not decided here:** `FdnTail`. Whether the lid's design wants a statistical late field at all
  is the air ADR's question (section 9); if it does, its taps carry the current drive (4.4).
- **Changes:**
  - a large-bank kernel beside `ModalBank`: L0, then the Level-1 forms that pass the accuracy
    gate, one at a time (Q3);
  - the port count as a plan quantity (`kMaxPorts`, `kMaxBankPorts`), per-string port pairs and a
    note-to-port map (Q1);
  - the host block at 468 rows: $\delta_0$ by row strips on the row owners, tick updates split by
    rows (section 7);
  - the stand-in's table generator with the explicit bridge in `tools/bdsmtools/fem` (Q1), with
    Mindlin modes (Q2) and the membrane (Q8);
  - with Q10, warp-compensated port and mic weights at plan time; with Q9, the strings'
    coupling weights ($M_{qb,n}\,x_n/\sin x_n$ in `configure_cb_string`);
  - the omitted modes' residual compliance (Q5);
  - near-field mic weights (Q4);
  - plan-time generation and its control-rate consequences (6.8);
  - DESIGN.md L221, L222, L223, L515, L537 and L590 (L591 at 2b95c0a), which took section 12's
    text at acceptance, and L224, which had it already (ADR-0003 9.4); the numbers of 6.5 and
    6.10 as inputs to A8's budget values and to A9's offline checks (ADR-0003 section 8 and
    9.2). No ADR-0003 text: ADR-0003 Q12 was accepted (1.5, section 7).


---

## 9. The closed lid (your note)

**Physics** (the acoustics research: `artifacts/physics-roadmap/acoustics/a4_cavity.txt`,
`a5_lid_floor_geometry.txt`, `RESEARCH_RESULT.json`):

- With the lid closed the board radiates into a cavity of about 0.46-0.76 m³ on the stand-in
  (its area times 0.15-0.25 m to the lid; 0.81 m³ for a concert grand's 2.7 × 1.5 × 0.2 m box).
- Rigid-wall modes per octave at 0.2 m: 1 (63 Hz), 3 (125 Hz), 10 (250 Hz), 32 (500 Hz), 244
  (1 kHz), 1544 (2 kHz), 11 051 (4 kHz), 82 777 (8 kHz), 639 147 (16 kHz); 0.40-0.65 million up
  to 20 kHz for 0.15-0.25 m (Weyl). Below its first depth mode (686-1143 Hz) the cavity is
  two-dimensional.
- It acts in both directions: it loads the board. The trapped air stiffens the volume modes:
  sealing the lid moves the stand-in's (1,1) mode from 32 to 58 Hz and changes the bridge's
  conductance by a median factor 0.67-1.79 below 160 Hz (single segments 0.05-12.8), up to 2%
  at 200-500 Hz and under 2.5% above 600 Hz (complex change 9-17%).
- The case's bottom is open, so there is no cavity under the board. The default mics sit under
  it: the lid reaches them mainly through that loading, and through leaks and the lid itself.

**Two corrections to the first draft.** Modes are complete: about 0.5 million cavity modes to
20 kHz (the draft's 6.6·10⁵) is a cost, about 150 times the board's 3433, not something "no
modal set can carry". And a reflection network tuned by mean free path and Sabine decay is a
statistical model of a diffuse field, the kind of stand-in you excluded for the board; Sabine's
diffuse-field assumption also fails in a 0.15-0.25 m-tall cavity with a vibrating floor below its
first depth mode (0.7-1.1 kHz).

**Options by physics class and cost** (per sample at 48 kHz, single-threaded; estimates). The
research's first pass priced every kernel at one cost per multiply-add (`a7_costs_room.txt`);
the physics roadmap recomputed the costs on each kernel's own measured rate and the cavity's
count from its own script (`artifacts/physics-roadmap/fix-r2/g4_costs.txt` §4 and §8,
`fix-r1/f4_output_path.txt`, `fix-r1/f6_numbers.txt`), which supersede A7's first estimates:
334 cavity modes, 14-19% of a core to 1.5 kHz and 2.3-3.1 cores to 5 kHz, and 3-5% of a core
for the transfers, their FFT part alone.

| Option | Physics class | Coverage | Cost (estimate) |
| --- | --- | --- | --- |
| Board and cavity as one modal body, two-way (the closed interior's symmetric formulation gives real modes, so the port contract is unchanged; one table per lid state) | exact modal physics up to its cap | to 1.5 kHz: 227 board + 336 cavity modes at a 0.2 m depth (286-394 at 0.15-0.25 m; f6), 35 ports | 2.2-4.5 µs, 11-21% of a core: 2.2-2.4 µs with the full board's own kernels (B, A; L0 has A's count of multiply-adds and about its single-threaded rate, g4 §1), 3.9-4.5 µs with the generic `ModalBank` kernel (g4 §4) |
| the same with the cavity to 5 kHz | the same | about 9200 cavity modes | 1.7-1.9 cores with the full board's kernels (35.9-38.9 µs), 3.1-3.5 with the generic one (63.6-72.7 µs) (g4 §4) |
| the same to 20 kHz | the same | about 0.5 million modes | about 150 times the full board's kernel (derived from the counts): beyond this machine in real time |
| Image sources and edge diffraction for the early part: direct, lid image, floor image, rim and lid edges, each with its delay; one-way to the mics | geometric, exact for the specular paths in the high-frequency limit | the early part | about 2% of a core as per-mode, per-path weights on today's 227 modes (A7; 0.9-2.0%, g4 §8); per mode it grows with the count, 14-30% of a core with 3433 modes (g4 §8), so with the full board it would ride on the bridge-force responses below |
| Impulse responses from the bridge-row forces (boundary elements by reciprocity, non-uniform partitioned convolution; one-way) | the exact linear transfer of the modelled body and air | the whole band, to the mics | 8-14% of a core per stereo pair at zero latency from today's 40 inputs (2-3 s responses), the direct-form head included; 4.4-5.1% with one 128-sample partition of latency (f4) |
| A late field from a reverberator tuned by mean free path and absorption (an FDN) | statistical | the late part | small (today's FDN: 0.14-0.19 µs) |

The costs above are for today's 35 rows (40 inputs for the transfers). A cavity coupled into the
board's modes multiplies the mode count, and with per-string ports the board's cost scales with
modes × ports (6.10); the bridge-force responses from 468 per-string inputs cost 89-164% of a
core per stereo pair at zero latency (2-3 s responses;
`artifacts/physics-roadmap/fix-r3/h1_ports.txt` §6).

The lid's design, including how it combines these (for example coupled modes at low frequency,
image paths for the early part, the bridge-force transfer for the rest), belongs to the air ADR
the physics roadmap proposes ("the instrument's air"), with the transfers to the mics in its
output-path ADR. No question of this ADR depends on it. `FdnTail` stays in the core as it is;
whether the lid uses it is the air ADR's question.


---

## 10. Risks

1. **The stand-in's high band is not a piano's.** A Kirchhoff plate until Q2's Mindlin modes
   land, smeared ribs (the bays take over at about 0.8-2 kHz), a placeholder bridge (4.6: its
   sizes, wood and pins placeholders, its glue line bracketed, its cross-section rigid, its foot
   a line where Mindlin's top-band wavelengths are about the foot's width; since 2026-12-23 the glue
   line is computed, the foot has its width and the pins have their weight, 4.6), simple supports,
   dry modes (3.4: sharp by 20-75 cents
   in octave medians from 63 Hz to 2 kHz, 241 for the lowest mode; above coincidence the stand-in's
   computed radiation comes from its smeared ribs, and its in-air loss of 0.02 already includes
   radiation, so its high modes' decays stand). The strings' own cap, below min(16 kHz, 0.45 fs)
   and at most 96 modes per polarization (DESIGN.md L199), is an idealization the top band depends
   on: no string partial reaches the board's modes above 16 kHz, 26% of the Kirchhoff modes and 39%
   of Mindlin's at 48 kHz (section 3). Until M10's tables arrive, everything above about 1-2 kHz in
   the modal board's sound tests the machinery, not the instrument.
2. **The treble above a few kilohertz is the least settled result.** On the stand-in the bridge
   sets it (0.16-0.34 of $1/R$ at the landing points). Measured bridge impedances agree up to
   about 2.5 kHz but fall above about 2.5-3 kHz, attributed both to the measurements and to
   waves between ribs, which smeared ribs cannot show; if the fall is real and resistive, the
   landing-point conductance there is several times the model's. The glue line moves single
   partials 0.44-1.66 times between its bounds, and below about 1-2 kHz neither bound is within
   10% of the partial-composite estimate's conductance (Q8; computed since 2026-12-23, 4.6). M10's
   mesh and measured
   mobilities settle it (4.6).
3. **The accurate counts cost several times more.** Mindlin with smeared ribs has 2.5-2.7 times
   the Kirchhoff count at 44.1-48 kHz and 5.0 times at 96 kHz; the bare plate, M10's upper
   bound, 5.3-5.7 and 10.8 times. Measured at 48 kHz on 4 participants with 32 ports: the board
   alone takes 48-69% of the period with the smeared count and 101-128% with the bare one
   (6.6). The membrane's in-plane modes, which Q8 brings in, add about 3400 more at 48 kHz
   (an estimate).
4. **96 kHz.** The board alone, Kirchhoff count, takes 77-115% of the period on 4 participants
   at 32 ports (6.2; L0 115%) and per string up to about 21 times the period with L0 (an
   estimate) and 8-10 times with A or O (6.10); with Mindlin, 4-5 times
   the period at 4 participants and 2.5-4 times at 8 at 32 ports (6.6). Its tables do not
   exist yet (the physics study's stop at 32 kHz), and the generator's dense Mindlin solve for
   them needs about 75-109 GB, beyond this machine: a structured solver, Craig-Bampton on the
   glue line or a larger machine first (estimates, 6.8). With the strings' 16 kHz cap, 63% of the
   Kirchhoff modes and 84% of Mindlin's at 96 kHz lie above every string partial (section 3).
   The full set at 96 kHz renders offline while the optimization work on it goes on, not
   deferred.
5. **Real time.** Per-string ports do not run in real time on the M2 Pro at 48 kHz yet: the
   typical scene needs about 5.9-6.1 periods at 4 participants with L0 (an estimate) and 3.1-3.6
   with A or O (the host solve at its p50 to its mean); real time would need the board's
   weights at 620 GB/s with L0, which streams them twice per sample, and 311 GB/s with the
   Level-1 forms' one pass, more than one cluster's L2 delivers (262-272 GB/s), while the
   measured kernels, bound there by their arithmetic rather than by bandwidth, moved
   121-144 GB/s on 4 participants; and a pedal ramp's host update takes 7.75 ms per 0.667 ms
   tick even split by rows (6.10). All of these are the float build's; the double audio path you
   decided on 2026-12-07 multiplies A's per-string board kernel time by 2.05-2.13 at 4
   participants, measured on the kernel alone; the whole double scene, whose working set sits at
   one cluster's L2, may cost more, up to the beyond-L2 3.0-3.3 times (not measured; L0 was not
   timed in double either; 1.4). Until ADR-0003's P1 re-measures them in double, they scale by
   these factors. Under your decision of
   2026-12-06 the full model renders offline while the optimization work goes on, now and never
   deferred; the reactive parts, the coupling at the bridge included, are built to run live.
   Until that work brings M3's scenes under the period, M3's "tested in Live" (DESIGN.md L590)
   checks them as Live's offline bounce against bdsmrender
   (ADR-0003 9.2's A9), and T19's piano part reports what each scenario misses by (ADR-0003
   section 8, A8). **Amended 2026-12-23:** on this machine they never will, by arithmetic alone
   (ADR-0012 7.3). The live board is meant to; ADR-0012's test 9 decides.
6. **Rocking.** On the stand-in the bridge settles it within its bounds (it cuts the bare lever
   2.4-10 times with A, 2.7-19 times with B). Open: the cap's construction (pins, notching, side
   bearing, local compliance) and, under bound B, the bridge's axial-shear resonance that carries
   it above about 12 kHz.
7. **Warping.** The board's compensation (Q10) is exact at each mode's resonance; far below it a
   compensated high mode is $(x/\sin x)^2$ times too compliant, 1.26-2.05 from 12.5 kHz to the cap
   at 48 kHz, where plain weights make it 0.59-0.05 times as compliant (derived). Its effect on low
   partials' pitch is unmeasured (A7's T6 and two-stage tests). The strings' side of the coupling
   is not compensated today: each partial's loss to the board is $(\sin x/x)^2$ of the continuous
   value, so at 44.1-48 kHz the treble rings too long, increasingly with frequency (the board-loss
   term 6-7% low at 6.6 kHz, 10-12% at 8.6 kHz, 23-27% at 13.5 kHz and 24-36% at the strings' kept
   top modes for MIDI 45-96, 13.8-16.0 kHz (19-36% from G2 up, 12.0-16.0 kHz; 4.2); 1.5-9% at 96
   kHz), on every board, today's included (derived and solved exactly; the engine's renders agree,
   4.2, 4.6). Scaling the strings' coupling weights removes it in the engine for the unmixed modes
   and keeps the strings' mass matrices positive definite (Q9); whether the strings' other ports
   (the hammer's contact) need the same is not examined. Measured in ADR-0005 4.3.
8. **Radiation.** The far-field weights are low by 1.3-18.4 dB energy-weighted above 2.5 kHz at
   the mics' 2.5 m (4.4); near-field tables take 5.6-6.9 s of plan time at 44.1-48 kHz and
   36 s at 96 kHz (scalar double C++, load 30-31; 6.8).
9. **Working set.** Over DESIGN.md L537's 1 MB at every rate with any form: 1.4 MiB at 32 ports,
   9.1-9.2 MiB per string, 19.9 MiB per string with Mindlin's count, beyond one cluster's 16 MiB
   L2 (6.7, Q7). These are float's; in double the weights, most of these bytes, double (13 MB per
   string at 48 kHz), and the per-string working set with the Kirchhoff count, about
   16.0-16.5 MiB with the host and the strings, sits at one cluster's 16 MiB L2 instead of
   inside it (`artifacts/precision/cost/board/out/memory_fd.txt`; 1.4, 6.10).
10. **Measured on a loaded machine** (load 7.6-50). At 6 and 8 participants several rounds held a
    block of tens to hundreds of milliseconds (up to 1.07 s): a participant descheduled while
    other agents loaded the machine, ADR-0003's risk 3. The ratios between forms within a round
    are robust; absolute times and tails need P1's quiet machine. The cost study's landing-point
    numbers ran 20-25% slow against quieter runs, and its scenes are estimates from parts that
    leave out cache sharing (optimistic at 468 rows).
11. **The board's synchronizations** sit on the critical path: A's, B's or B''s fold, or L0's
    second completion count (section 7).
12. **Level 1.** A changes the canonical summation order (kind 1). B, B' and O also take flows
    from the port contract's identities (kind 2, ADR-0003 Q7's): B and B' the end flows, O the
    end flows (B''s) and its next free flow ($W^\mathsf Ta + Y_be$ with a plan-time $Y_b$). Each
    lands only through Q3 and the accuracy gate (5.3); L0 needs neither. A form that fails the
    gate leaves L0's cost in place: at 468 rows up to about twice A's time (an estimate). With
    kind 1 alone, only A remains at 468 rows. A split of their fold is thread-count invariant,
    not Level 0; a refactor of the host block at ticks, or a switch of the tick updates from the
    rank-one path to Woodbury, would be Level 1. S3 at per-string rows is Level 0 only if the
    engine evaluates the row identity in each string's own operation order; its only evidence is
    an emulation that cannot fail, so it stays ADR-0003 Q7's Level-1 route until an engine check
    with dashpots and contacts passes.
13. **Core limits.** `ModalBank::kMaxPorts` = 32 and the cluster's per-port arrays stop the engine
    at 32 rows today; per-string ports need a core step first (4.6).
14. **Plan time.** Near-field tables take seconds per rate and the bridge's table minutes at
    44.1-48 kHz (hours, and more memory than this machine has, for Mindlin at 96 kHz): a wood
    morph must interpolate precomputed tables (DESIGN.md L225), not regenerate them, and land at
    plan-fixed ticks (6.8).
15. **Truncation.** The static residual leaves up to 0.024 cents near the cap on the bare board
    (3.3); at the bridge's landing points the pitch effect is unmeasured, the bridge's table leaves
    out the plate's flexibility beyond its Ritz basis (about half of the residual, some 0.05 cent at
    C8; corrected 2026-12-23, 3.3), and at 468 rows
    the term costs 9-18 µs per sample at 4 participants with the host strips' p50, 11-22 µs with
    their mean (6.9). One effect at a landing point is measured: the mode set changes the
    predicted decay of bound A's mixed C8 third-partial mode by 6% (modes to 21.6 kHz against
    32 kHz), and 3.3% remains between 48 and 96 kHz with the strings compensated (3.3, 4.6).
16. **A real board's count.** Per unit area the stand-in's modal density is close to an
    upright's measured one (0.053 against 0.047 per Hz and m²; its total, 0.16 /Hz against
    0.06, is larger because its board is 2.4 times larger). The bounds of 3.2 are the
    stand-in's physics, not a real board's count; M10's FEM decides.
17. **The Mindlin table's convergence** is shown against a 1.25x basis, not a converged one:
    the vertical conductance within 0.2-0.9% in median (95th percentile 1.1-2.1%), the rocking
    within 0.2-0.7% (95th percentile up to 4.8%, at 0.1-4 kHz); a 1.5x check needs about 24 GB
    (4.6).
18. **The closed lid** needs its own design (section 9).


---

## 11. Alternatives

| Alternative | Why not | Evidence |
| --- | --- | --- |
| Keep the statistical band (today) | Decided against on 2026-12-06. For the record: 0.72-1.51 (band) and 0.78-1.83 (at the partial) times the bare plate's landing-point $T_{60}$s; no transfers between segments above $f_N$; at the mics the FDN's direct tap adds a signed copy of the bank part (in phase at C4, cancelling at C7) | §4 |
| Rigid segments, centre points, landing points on the bare board, the bridge's own segments (line average or centre), one port per key; or today's 16 rigid segments kept until M10 | Idealizations of the bridge or of where the strings land; what each idealizes and what it does to the treble on both axes | 4.6 (the port models) |
| One glue-line bound (A or B) in place of the board's membrane until M10's shell FEM | Both idealize the board's in-plane stiffness (zero or infinite); against the partial-composite estimate neither is within 10% below about 1-2 kHz (A's conductance 10-30% high, B's 13-26% low), and above that B's stays 14-26% low (a board-dominated $T_{60}$ 16-35% too long) | 4.6 |
| The board's port and mic weights left uncompensated (the generator's plain weights) | Not a model but a discretization error: each mode's conductance at its resonance is $\cos^2x$ of the physical value (0.18, 0.25 and 0.75 at 16 kHz at 44.1, 48 and 96 kHz), so the treble's loss to the board and its decay depend on the rate, and each mode's level at the mics is up to 7.6 dB low at 16 kHz; compensating it costs nothing at run time | 4.2, Q10 |
| The strings' coupling left uncompensated (today) | Not a model but a discretization error: each partial's loss to the board is $(\sin x/x)^2$ of the physical value, 6-36% low from 6.6 kHz to the strings' kept top modes at 44.1-48 kHz, rate-dependent; compensating it costs nothing at run time | 4.2, Q9 |
| The bridge as an Euler-Bernoulli beam | 1.3-10.8 times too stiff from 2 to 21.6 kHz for a 25 mm maple section | 4.6 |
| A lighter port model in real time, per-string ports offline (the cost study's suggestion) | Your decision of 2026-12-06: the accurate model is not simplified to fit; its reactive parts are built to run live, and it renders offline while the optimization work on it goes on, never deferred, until that work makes it fit. Amended 2026-12-22: until then the plugin plays live on the simplified board (Q6). Amended 2026-12-23: taken up by ADR-0012, with your approval, for live playing; offline only when asked for by name | §2, 4.6 |
| Truncation at 0.45 fs without the residual | The same approximation at every rate, less accurate than with it: pitch rate-dependent by up to 0.21 cents at a bare-board landing point | 3.3 |
| A cap below 0.45 fs at 96 kHz (for example near the top of the audio band) | Q5's reasons: it drops modes the engine can carry, and truncation is the same approximation at every rate, so a lower cap leaves more of its error (at a bare-board landing point up to 0.33 cents with modes to 21.6 kHz against 0.15 with modes to 43.2 kHz; 0.019 and 0.002 with the residual). Your decision names the top of the audio band; whether 96 kHz keeps every mode to 0.45 fs was Q5's question, approved: it does | 3.3, Q5 |
| A higher $f_N$ with a statistical band above | Excluded by your decision | §2 |
| Kirchhoff modes for the full set until M10 | An idealization the stand-in can drop now: Q2, approved, drops it | 3.1 |
| Far-field mic weights | An idealization (Fraunhofer at 2.5 m): 1.3-18.4 dB low above 2.5 kHz, energy-weighted | 4.4 |
| The first draft's A (float mic weights and sums) | Reduced precision, excluded by ADR-0003 2.1 | §5 |
| A super-block count set by the participant count | Results would depend on the thread count (ADR-0003 2.1, 2.3) | §5 |
| Half-precision weights; skipping quiet high modes or the rows of quiet strings; truncating the weights' rank | Approximations (ADR-0003 2.1, §12); every row is live while the board moves. Amended 2026-12-23: excluded for the full board; the live board does something close to it (ADR-0012) | 6.10 |
| Lazy Woodbury tick updates; a lower damper update rate during ramps | Level 1 and measured slower; a change of the control discretization (a model change, your call) | 6.10 |
| The FDN as the closed lid's reflections | A statistical late field; the lid's design is the air ADR's | §9 |


---

## 12. Questions for you

Q1-Q10 were answered on 2026-12-07; the answers follow, and each question below keeps its text
as asked, with its answer added. Each needed a yes, a no, or another choice; each proposal was
the recommendation. Everything not listed here was settled by approving this ADR. The
replacement itself is decided (your decision of 2026-12-06 on ADR-0002 Q6; DESIGN.md
L223-L224): each question asked only how to carry it out. Settled by your decisions, not asked:
the elements and the FDN leave the board's path, and whatever does not fit in real time yet
renders offline while its optimization goes on, never deferred, with the reactive parts built
to run live (PROGRESS open question 22). Not settled by your approval of the dampers' warping
compensation, and asked: the board's (Q10) and the strings' (Q9).

**Your answer (2026-12-07).** "approve adr-0004": every question approved as recommended, and
with them the ADR. Recorded as:

| Q | Answer (2026-12-07) |
| --- | --- |
| 1 | Approved: the explicit bridge in the M3 stand-in, each string on its own port pair at its landing point (468 host rows), the horizontal port the cap's own motion, the port count a plan quantity in the core. ADR-0003 Q12 was accepted the same day, so this amends no ADR-0003 text |
| 2 | Approved: Mindlin (thick-plate) modes for the stand-in's full set in M3, in Q1's generator |
| 3 | Approved: L0 first; then A, B, B' and O one at a time where their measured gain holds on ADR-0003 P1's quiet machine, each made in the serial step too and landing only if it passes the accuracy gate (5.3). With the audio path in double, the gate's reference is the double-double build, or compensated sums for A, whose change only re-associates sums |
| 4 | Approved: near-field mic weights, computed at plan time per rate and cached per rate and material |
| 5 | Approved: every mode to 0.45 fs at every rate, 96 kHz included, plus the omitted modes' residual compliance at every rate |
| 6 | Approved: the old path kept only as a test reference until the modal path passes T3 on the bridge's table, T5, T9 and the treble gate at 44.1 and 48 kHz; its removal does not wait for the 96 kHz tables. Amended 2026-12-22: the simplified board is not removed then; it stays for live playing (question 6's amendment, below). Amended 2026-12-23: ADR-0012's live board joins it |
| 7 | Approved: DESIGN.md L537's working set reported per scene and rate, not a limit on the model; L537 took Q7's text at acceptance |
| 8 | Approved: the glue line computed with the board's membrane in M3; until then both bounds' tables rendered and reported. Its static anchor is the core ADR's, now drafted as ADR-0005 (branch `adr/0005`, proposed); that ADR changes the protected mode discretization, so it needs your approval of its own, and the glue line's work waits for it. (Accepted 2026-12-07; built 2026-12-23, 4.6) |
| 9 | Approved: the strings' coupling weights scaled by $x_n/\sin x_n$ at plan time |
| 10 | Approved: the board's port weights scaled by $1/\cos x_n$, its mic weights by $x_n/\sin x_n$ (acceleration) and $1/\cos x_n$ (velocity), on every table. Amended 2026-12-23: a mode above 16 kHz is exact at rest at the ports instead (question 10's amendment, below) |

The same day you decided the audio path's precision, "the whole path in double" (PROGRESS.md
open question 23). It is not one of this ADR's questions and changed none of them; 1.1, 1.4,
5.3 and Q3's answer say what it changes here: the gate's reference for double results, and the
factors by which the float-measured costs scale until ADR-0003's P1 re-measures them in double.

1. **The bridge and its ports.**
   - Proposal: in M3 the stand-in carries an explicit bridge, a Timoshenko maple beam glued
     along the landing curve: the physics study's Rayleigh-Ritz generator in `tools/bdsmtools/fem`,
     offline, whose coupled modes and weights load through `BoardDescription` (4.6). Each string
     couples at its own landing point on both axes: 234 strings, 468 host rows; the horizontal
     port is the cap's own motion along the string's $\hat h$, not ADR-0002 4.2's lever. The port
     count becomes a plan quantity in the core; the port contract does not change. The coupling
     reacts to the player and is built to run live; until it fits in real time the full model
     renders offline in bdsmrender while the work of sections 5-7 goes on, never deferred. At M10
     the FEM board, with the bridge meshed as a body, replaces the generator.
   - What it needs in ADR-0003: $H$ a plan quantity (ADR-0003's notation) and the tick's host
     updates split by rows at large $H$ (its 4.8). ADR-0003's Q12 makes both. If you accept
     ADR-0003 Q12, approving Q1 amends no ADR-0003 text. If you answer ADR-0003 Q12 "keep this
     ADR to M3's needs and amend it later", approving Q1 makes that amendment in M3: ADR-0003's
     notation and its 4.8 change as ADR-0003 1.4's last row words them (1.5).
   - Decision: approve (recommended), or say what to change (its scope or timing). The idealized
     port models are in section 11 with their reasons.
   - Why it matters: without a bridge the stand-in puts 2-5 (bound A) to 3-6 (bound B) times the
     bridge's conductance at the landing points from 250 Hz up, and the treble rings 2.4 (A) to
     3.1 (B) times too short in median; today's segments land near the bridge above 4 kHz only
     because two idealizations cancel, carry 1.3-2.3 (A) or 1.8-3.1 (B) times its conductance
     below 2 kHz, and give 3-33 strings one velocity where keys decorrelate from about
     250-500 Hz. On single-string $T_{60}$s the gain over today's segments stays within the glue
     line's spread until Q8 is done (fullc scatters ×1.30-1.45 around the bounds' predictions,
     the bounds ×1.4 around each other's); the conductance, coherence and rocking arguments do
     not depend on the glue line. Every other port model idealizes the bridge or where the
     strings land (4.6's table). One port per key moves the weak unison modes' levels by about
     ±4 dB (−4.1 to +3.9 dB), and one weak mode of C8's third partial by 10-12 dB on a projection
     that moved it 10-15 dB (4.6). The per-string model keeps named idealizations: placeholder
     sizes, a rigid cross-section, smeared ribs, the glue line's bounds and the foot as a line
     (its 28 mm width not modelled), which matters most with Mindlin's modes near the top of the
     band, whose wavelengths (12-29 mm) are about the foot's width; M10's solid bridge removes it.
     Measured bridge impedances support the bridge up to about 2.5 kHz; above, the treble stays
     the least settled result (4.6, section 10).
   - Its cost: offline, the generator takes about 2 min and 5 GB per board at 44.1-48 kHz
     (measured) and about 6-13 min and 10-17 GB at 96 kHz (its basis to 1.5-2 times the 43.2 kHz
     cap; estimates by the dense solve's $n^2$ and $n^3$ scaling, 6.8), plus 1-2 days to port,
     1-2 days for the loader and note-to-port map (estimates) and the core step. Per sample at
     48 kHz, per string (6.10; loaded machine): the board alone with L0, the default, up to about
     396 µs single-threaded and 108 µs at 4 participants (not measured: twice A's time, an
     estimate); with the Level-1 forms of Q3 165-231 µs single-threaded and 45-54 µs at 4
     participants (A 198 and 54 µs; B' and O 165-231 and 45-49 µs). The host solve split by rows
     takes 9.1 µs (p50; mean 10.8 µs), the working set 9.1-9.2 MiB. ADR-0003's typical scene takes
     about 451 µs single-threaded and 123-127 µs at 4 participants with L0 (5.9-6.1 periods), and
     245-277 µs and 65-74 µs with A or O (3.1-3.6 periods, the host solve at its p50 to its mean;
     estimates); a pedal ramp adds 242 µs per sample at 4 participants. It does not run in real
     time on the M2 Pro yet: offline renders take about 22 times real time single-threaded with
     L0 and 12-13 times with A or O, about 6 times at 4 participants with L0 and 3.1-3.6 times
     with A or O. So in M3 every scene with per-string ports is one that ADR-0003 9.2's A9 checks
     offline: L590's "tested in Live" is then the plugin through A9's Live checklist, with those
     scenes rendered as Live's offline bounce, which must null against bdsmrender, and reported
     with their shortfall; T19's values come from A8 (ADR-0003 section 8), with these numbers as
     inputs.
   - **Answer (2026-12-07):** approved ("approve adr-0004"). DESIGN.md L221, L222, L223, L515
     and the M3 row took its text at acceptance. You accepted ADR-0003 Q12 the same day, so
     approving Q1 amended no ADR-0003 text, and the route for that question's other answer
     ("amend later") no longer applies (1.5).

2. **Plate theory for the stand-in's full set in M3.**
   - Proposal: Mindlin (thick-plate) modes: the Navier 3×3 eigenproblem per $(i, j)$, ribs smeared
     as today, the Wood Handbook's Sitka-spruce shear moduli ($G_{LT}/E_L$ = 0.061,
     $G_{RT}/E_L$ = 0.003), every branch below 0.45 fs (with the smeared ribs no thickness-shear
     mode falls below 0.45 fs at 44.1 or 48 kHz; 2451 do at 96 kHz, 122 of them the grid edge's
     pure shear modes), in Q1's generator. Vertical weights and modal masses from the
     eigenvectors, rotary inertia included; with Q1 the port weights are the cap's motion from
     the coupled table, where the foot follows the normal's rotation and the twist the slope.
     Against a coupled table on 1.25 times the cap, the one on 1.1 times is within 0.2-0.9% in
     median in the vertical conductance (95th percentile 1.1-2.1%) and within 0.2-0.7% in the
     rocking (95th percentile up to 4.8%, at 0.1-4 kHz); a 1.5x check is listed open (4.6).
   - Decision: approve (recommended), or say what to change. Kirchhoff until M10 is in
     section 11.
   - Why it matters: both are idealizations of a board (smeared ribs, simple supports);
     Kirchhoff adds thin-plate kinematics. Against Mindlin it puts the modes too high (Mindlin's
     sit 5% lower from about 1 kHz, 10% from 2.5 kHz and 33-38% at 12-20 kHz) and has 1.2-3.9 times
     too few modes above 1.5 kHz (3.1). With the bridge the treble depends much less on the plate
     theory (C6-C8 ring 0.48-2.36 s on Mindlin against 0.66-3.23 s on Kirchhoff, both projected
     on the corrected modes; 4.6), but the board's modes and density still do. The accurate
     option is Mindlin.
   - Its cost: 8021, 9265 and 34 763 modes at 44.1, 48 and 96 kHz (2.5, 2.7 and 5.0 times the
     Kirchhoff count; 9264 with the bridge at 48 kHz). At 32 ports the board alone on 4
     participants takes 9.0-13.3 µs per sample at 44.1 kHz (40-59% of the period; L0 13.3) and
     10.0-14.3 µs at 48 kHz (48-69%; L0 14.3); at 96 kHz 41-48 µs on 4 participants and 26-41 µs on
     8 (6.6). L0's mics, `radiate`, grow with the count: about 22.4 µs per sample at 48 kHz, more
     than the period, so two trailing participants, one per mic, or ADR-0003 Q8(b)'s partial sums;
     at 96 kHz about 22.4 µs (9265 modes, the cap near the top of the audio band) to 84 µs (34 763,
     with Q5) against the 10.42 µs period, so ADR-0003 Q8(b)'s partial sums (6.3; scaled linearly
     from 8.3 µs at 3433 modes). With Q1's per-string ports, by the cost study's 8700-mode proxy
     scaled to the coupled count (×1.065; the proxy's own numbers in 6.10): the board alone with L0
     up to about 325 µs at 4 participants and the typical scene about 340-344 µs (16.3-16.5
     periods; 1264 µs single-threaded); with the Level-1 forms the board about 147-198 µs (B', A,
     O) and the typical scene about 178-216 µs (A, O; 8.5-10.4 periods; 651-711 µs
     single-threaded); all estimates (`adr0004/out/derived_adr0004.txt`, 1.), with 19.9 MiB of
     working set. Plan time: with Q1, the generator's 3.5 min and 8.5 GB per board at 48 kHz on 1.1
     times the cap (7.8 min and 12.3 GB on 1.25 times), offline. At 96 kHz its dense solve would
     need about 75-109 GB and 1.5-2.7 h (1.0-1.1 times the 43.2 kHz cap; estimates), beyond this
     machine's 32 GB: carrying out Q2 at 96 kHz includes a solver that never forms the dense
     matrices (shift-invert in frequency windows, the bridge as a low-rank term: at most about 16
     GB; not built), Craig-Bampton with the glue line as the interface, as Q8 needs, or a machine
     with about 128 GB (6.8). The analytic Mindlin modes alone would take roughly 7-9 ms at 48 kHz
     and 25-30 ms at 96 kHz, the bank rebuild roughly as much again (estimates, 6.8).
   - **Answer (2026-12-07):** approved. DESIGN.md L223 and L515 took its text at acceptance.

3. **The board's arithmetic (ADR-0003 2.1, Q1, Q7, Q8).**
   - Proposal: build L0 first: Level 0 (ADR-0003 4.4 item 3's split), bit-identical to today's
     serial step, the default under your answer to ADR-0003 Q1, needing no approval. Then the
     Level-1 forms of section 5, one at a time: A (kind 1: the port and mic sums re-associated in
     a plan-fixed order; ADR-0003 2.2's split, and ADR-0003 Q8(b)'s kind for the mics), and B, B'
     and O (kind 2: also flows from the port contract's identities instead of the modal sums,
     ADR-0003 Q7's kind: B's end flows $f_\text{free} + Y_0e$; B''s from the host solve,
     $f_\text{now} + \Delta$; O's as B''s, and its next free flow $W^\mathsf Ta + Y_be$ with $Y_b$
     formed at plan time). Each only where its measured gain over the form in place holds on
     ADR-0003 P1's quiet machine at the approved port count; each made in the serial step too,
     with the golden digests re-baselined once; each landing only if it passes the accuracy gate,
     and coming back to you if it fails.
   - What the gate measures (5.3): ADR-0003 2.1's gate as it stands, with its quantities (the
     outputs, the board's end flows, the contact forces, the final state and T3's energy balance),
     every one judged on every scene, contact scenes included; its measure (the largest and the RMS
     difference from the reference per scene and quantity over the whole run, T3's balance compared
     like the rest); its pass rule (over the whole run, no larger than the replaced computation's,
     and no more counted Newton failures or fallbacks); and its rule for iterations (the samples
     whose iteration counts or branches differ from the reference's, the counts and runs restarted
     from the reference's state reported beside the whole-run judgement, not judged). That
     measurement rule is ADR-0003's proposal for carrying out your condition, settled with ADR-0003
     Q12. Its reference is the double build for the float build's results and the double-double
     build for the double build's, in which every function the step evaluates per sample runs in
     double-double, the contact law included, and whose own error ADR-0003's P1 measures on the
     contact scenes before the first gate (ADR-0003 2.1, 7.3); compensated sums stand in only for
     A, whose change only re-associates sums; B, B' and O always use double-double. Its scenes
     include 5.1's closed-loop C7 unison-3 key with contacts and its wired cluster, ADR-0003's
     contact scenes (the 8-key chord with dampers and detuned strings, the top ten keys struck ff),
     and the same at 468 rows once the core's port count is a plan quantity. Each form adds its own
     quantities on top: A the board's free flows and modal velocities; B and B' also the
     attachment's energy balance per sample and over the render, which no longer holds by
     construction; O also its plan-time $Y_b$ against a double-double $Y_b$.
   - Decision: approve (recommended); or L0 only; or L0 and kind 1 (A) only.
   - Why it matters (sections 5 and 6): every form is thread-count invariant (engine hashes at
     1-8 participants at 32 rows; board hashes, 90 of 90 runs, at 32-468 rows). L0 is
     bit-identical to today's serial step. A and B move the float outputs by up to 1.2·10⁻⁶ of
     their peak after 4800 samples and balance energy to rounding (T3 2.7-6.0·10⁻¹⁵, as the
     reference); O differs from A by 1.4-4.6·10⁻⁶ of the free flows, B' from the modal sum by
     4.9·10⁻¹⁵ in double. These are differences between forms; which is the more accurate is what
     the gate decides. At per-string rows S3 (ADR-0003 Q7) could be Level 0 if the engine
     evaluates the row identity in each string's own operation order; that is unverified (the
     emulation cannot fail), so ADR-0003 Q7 stays the route until an engine check with dashpots
     and contacts passes (5.2). Splitting a Level-1 form's fold by port groups keeps its bits
     (thread-count invariant), not today's; a refactor of the host block at ticks, or a switch of
     the tick updates from the engine's rank-one path to Woodbury, if ever proposed, would be a
     Level-1 change of its own and come back to you under the same gate (6.10). Your question of
     2026-12-07, whether double precision would help, is answered by the precision study, which
     recommends a double audio path; your decision is pending, and this question does not
     depend on it: in a double build each form's gate runs against the double-double
     reference, or compensated sums for A, whose change only re-associates sums (5.3; ADR-0003
     2.1, 7.3), and double multiplies the costs below as 1.4 says.
   - Cost at 32 rows on the Kirchhoff count, the board alone at 4 participants (medians; minima in
     6.2): L0 6.0 µs per sample (29% of the period), its mics on a trailing participant (8.3-13.8
     µs of that participant's time per sample); A 5.0 µs (24%) and B 4.4 µs (21%), mics included.
     With the strings' traffic the board adds 7.1, 5.1 and 4.6 µs; its worst blocks are 53%, 44%
     and 42% of the block period; its CPU +1.36 (plus 0.4-0.7 for `radiate`), +0.98 and +0.88
     cores. Single-threaded: L0 with `radiate` about 23 µs, A 13.3, B 12.7. At 96 kHz on 4
     participants, with every mode to 0.45 fs (Q5; 6898 modes): 115%, 83% and 77% of the period,
     and L0's `radiate` alone needs 162% of one participant (two participants, one per mic, or
     ADR-0003 Q8(b)'s partial sums); with a cap near the top of the audio band instead, about 3433
     modes, `radiate` takes about 8.3 µs of the 10.42 µs period, one participant's work (6.3). With
     Mindlin's count `radiate` grows with the modes (Q2's cost, 6.3).
   - Cost at 468 rows (loaded machine), the board alone at 4 participants: L0 not measured, up to
     about 108 µs (an estimate, 5.2); A 53.8 µs (kind 1); B' 45.1 and O 49.4 µs (kind 2; O's pass
     can overlap the next sample's solve); 5.1's B about 54-56 µs with its $Y_0e$ product (an
     estimate, 5.2). With kind 1 alone, A is the only faster form at 468 rows.
   - **Answer (2026-12-07):** approved as proposed, both kinds: L0 first, then A, B, B' and O
     one at a time, each through the accuracy gate. In the double build the gate's reference is
     the double-double build, or compensated sums for A (5.3). Settled the same day: the gate's
     measurement rule, when you accepted ADR-0003 Q12; and the audio path's precision, "the
     whole path in double", so this question's costs, measured in float, scale as 1.4 says
     until ADR-0003's P1 re-measures them in double.
   - *2026-12-23:* with your yes to ADR-0017's question 1 the board's Level-1 form is one, blocks of
     16 samples as products of matrices, offline (5.3's note).

4. **The mics' weights.**
   - Proposal: per-mode mic weights from the near-field Rayleigh integral at each mic and mode of
     the coupled table, computed at plan time per sample rate (5.6 s at 44.1 kHz, 6.9 s at
     48 kHz, 36 s at 96 kHz for the bare stand-in: scalar double C++ at load 30-31) and cached per
     rate and material. The output path's final form (per-path weights for the lid and floor, or
     impulse responses from the bridge-row forces) goes to the output-path ADR the physics roadmap
     proposes.
   - Decision: approve (recommended), or say what to change. The far-field weights are in
     section 11.
   - Why it matters: both are idealizations (a baffled board; the far field also a single
     direction). The far-field weights are a Fraunhofer idealization at 2.5 m; energy-weighted
     over every mode they are within 0.6 dB up to 2.5 kHz but 1.3-3.0 dB low at 2.5-5 kHz and
     4.4-18.4 dB low at 5-21.6 kHz (4.4). The near field is the more accurate.
   - **Answer (2026-12-07):** approved. DESIGN.md L223 took its text at acceptance.
   - **Amended 2026-12-23 by ADR-0007 (not built yet; it comes with M4).** It is the output-path ADR named
     above, and takes the second form: responses from the forces at every string's landing place, with lid,
     rim, floor and the push of the air. The weights per mode stay until then.

5. **Range and truncation.**
   - Proposal: every mode up to 0.45 fs at every rate, 96 kHz included (no lower cap), plus the
     omitted modes' static residual compliance at every rate (3.3). For the bridge's table the
     residual comes from a static solve with the complete plate: the Ritz basis's part plus every
     plate mode beyond it in closed form (the basis's modes between the cap and twice the cap
     hold only 51-53% of the residual at C6-C8's landing points); at M10 from the FEM's static
     solve. **Corrected 2026-12-23:** from the table's own basis alone (3.3).
   - Decision: approve (recommended), or say what to change. Truncation without the residual is
     in section 11.
   - Why it matters: your decision keeps the board's modes "up to the top of the audio band",
     which DESIGN.md L223 writes as 0.45 fs; at 44.1 and 48 kHz the two agree (19.8 and
     21.6 kHz), and at 96 kHz 0.45 fs is 43.2 kHz, above the audio band, so this question asks
     whether 96 kHz keeps every mode up to it. Truncation is the same approximation at every
     rate: a lower cap at 96 kHz would drop modes the engine can carry and leave more of the
     truncation's error (at a bare-board landing point up to 0.33 cents with modes to 21.6 kHz,
     0.15 with modes to 43.2 kHz; 3.3). The residual cuts that error about tenfold (treble
     partials at a bare-board landing point: from up to 0.36 cents, rate dependence 0.21 cents,
     to at most 0.024 and 0.022 cents); what remains is the omitted modes' dynamic
     amplification near the cap. At the bridge's landing points its
     size in pitch is not measured, but the mode set's reach is: on bound A's table the omitted
     modes change the predicted decay of C8's mixed third-partial mode by 6% (modes to 21.6 kHz
     against 32 kHz), while the pair's summed loss agrees within 0.3% (3.3).
   - Its cost: the residual 0.4-0.5 µs per sample at 32 rows; at 468 rows one or two 468×468
     products, 27-53 µs single-threaded and at 4 participants by row strips 9-18 µs with the host
     strips' p50 or 11-22 µs with their mean (derived, 6.9), plus a constant term in $Y_H$; at plan
     time one closed-form sum. 96 kHz's full set itself, at 4 participants: the board alone
     77-115% of the 10.42 µs period at 32 ports with the Kirchhoff count (6.2; L0 115%); per
     string up to about 20.8 periods with L0 (216 µs, an estimate) and 8.1-10.4 periods with O and
     A (84.0 and 108.2 µs, 6.10); 4.0-4.6 periods with Mindlin's smeared count at 32 ports
     (2.5-4.0 at 8; 6.6); its working set 2.0 MiB (32 ports) to 15.5 MiB (per string, Kirchhoff)
     and 67 MiB (per string, Mindlin) (6.7). It renders offline while the optimization work on it goes
     on, not deferred, until that work makes it fit. Its tables do not exist yet: the bridge
     study's stop at 32 kHz (its 96 kHz renders ran with modes to 0.33 fs). The Kirchhoff generator
     for them fits this machine (about 10-17 GB); the Mindlin one needs Q2's solver,
     Craig-Bampton or a larger machine (estimates, 6.8). With the strings' 16 kHz cap, 63-84% of
     the 96 kHz modes lie above every string partial (section 3).
   - **Answer (2026-12-07):** approved: every mode to 0.45 fs at every rate, 96 kHz included,
     with the residual compliance. DESIGN.md L223 took its text at acceptance.
   - **Amended 2026-12-24 by ADR-0010 (its question 3, your decision):** for its computed boards the
     modes end at 21.6 kHz at every rate, and the table's static give carries what lies above.
   - **Amended by ADR-0005 Q2:** the residual compliance also carries the kept modes' static
     correction, projected to stay passive (3.3's note).

6. **What goes, and when.**
   - Proposal: the elements and the FDN leave the board's path when the modal path lands; their
     code stays only as a test reference until the modal path passes T3 on the bridge's table,
     T5, T9, and a treble acceptance test, which gates the board's loss itself, not the $T_{60}$
     the strings' own loss can hide:
     - *Renders:* the keys C5, F#5, C6, C7 and C8, one string, partials 1-3, at 44.1 and 48 kHz
       (the warps are largest at 44.1 kHz, and its tables come from the same generator), and at
       96 kHz once its tables to the cap exist (6.8), on both glue-line bounds' tables.
     - *Reference:* the engine's own prediction, the coupled string and table solved exactly as
       the engine discretizes them (`fix3/py/dcmodel.py`; it includes the strings' warp until Q9
       lands); the continuous system's prediction is reported beside it.
     - *Analysis:* 4.6's projection on the predicted polarization modes, each fitted $T_{60}$
       divided by the fit's own bias at its predicted $T_{60}$ and its render's analysis band
       (at 100 Hz 0.950 at 0.1 s to 0.998 at 1.5 s, `fix3/out/fit_bias.txt`; at C5's 65.4 Hz
       0.977 at 0.3 s, `check4/out/bias_bw.txt`); board-loss term = the measured rate minus the
       string's own.
     - *Gate:* each vertical-like mode (vertical share at least 0.7, predicted $T_{60}$ at least
       0.1 s) within ±5% of its predicted board-loss term and 0.1 cents of its predicted pitch;
       each horizontal-like mode (vertical share at most 0.3, predicted $T_{60}$ at least 0.15 s)
       within 0.75-1.30 of its predicted $T_{60}$, a coarse check: it catches errors of the size
       4.6's port models make in the rocking (factors of 2 to 21), not the glue line's 1.2-1.8.
       Mixed pairs (vertical share 0.3-0.7) are reported with their summed board loss, not gated
       (A7's two-stage analysis can resolve them).
     - *Why ±5%:* with its bias removed the analysis reproduces the string alone's analytic decay
       within 0.05% (`check3/`'s rigid-table renders: 0.9995-1.0002), so the term is resolved
       even where the string dominates (the board's share of the gated decays runs from 4% to
       91%); a polarization partner left after the projection moves a fitted $T_{60}$ by up to
       1.4% at 40 dB down and 4.4% at 30 dB down (`fix3/out/fit_bias.txt`), which is what the
       term sees where the board dominates. The effects the gate exists to catch are larger: the
       double count was 1.2-2.5 times, the strings' warp is 6-23% at 6.6-13.5 kHz at 48 kHz, and
       the port models differ by factors.
     - *On the fifth version's renders* (`fix3/out/gate.txt`): every gated mode passes. At
       48 kHz, on all six port models, 86 vertical-like modes at 0.963-1.040 (pitch −0.04 to
       +0.03 cents) and 81 horizontal-like at 0.87-1.12; at 96 kHz (C8 on the bare board, B and
       A) 0.990-1.006; the four mixed pairs at 0.88-1.03 summed. Corrected at each render's own
       analysis band instead of 100 Hz, no range changes (`check4/out/gate_bw.txt`). Against the
       continuous prediction instead, 16 of the 86 fail at 48 kHz, all C7's third and C8's
       second and third partials (0.76-0.94): the strings' warp, which Q9 removes (C8's unmixed
       modes with it: 0.98-1.02 at 48 kHz, 0.99-1.03 at 96 kHz). Once Q9 is built, the gate also
       runs against the continuous prediction.
     - *The removal does not wait for 96 kHz.* The gate's references are the exact predictions,
       never the old path, so keeping the old code until the 96 kHz tables exist (the Mindlin
       ones need Q2's solver or a larger machine) would add no check. The gate runs at 96 kHz on
       the first tables to the cap (Kirchhoff's fit this machine), and a failure there is fixed
       in the modal path.
     - *Then* `HighBandDrive`, `HighBandTail` and the board's element list go. `FdnTail` is not
       part of this item: the lid's design (the air ADR) decides whether it has a use.
   - Decision: approve (recommended), or say what to change (for example the gate's tolerances,
     or holding the removal for the 96 kHz gate); or remove the code at once.
   - Why it matters: the old path is the only A/B reference until the tests pass; keeping it
     longer costs nothing at run time.
   - **Answer (2026-12-07):** approved, with the gate and the tolerances as proposed.
   - **Amended 2026-12-22 (your decision).** The simplified board (ADR-0002's 16 bridge segments,
     its high-band elements and the FDN) is not removed when the modal path passes its tests. It
     stays in the plugin as the board for live playing, until the full board or another board you
     approve runs live. The full board stays the reference: M3 builds, measures and optimizes
     against it, and offline renders use it by default. Removing the simplified board later is a
     new question.
   - **Amended 2026-12-23 (your decision).** ADR-0012's live board is that other board. The
     simplified board stays as the lighter choice; removing it later is still a new question.

7. **The working-set row (DESIGN.md L537).**
   - Proposal: replace "Per-sample working set: 1 MB or less (fits in L2)" by "Per-sample working
     set: reported per scene and rate (ADR-0003); it sets how many participants and clusters a
     scene needs; it is not a limit on the model". ADR-0003 section 8 leaves L537 out of its
     budget replacement and sends it here, so no ADR-0003 text changes with it.
   - Decision: approve (recommended), or say what to change (for example a limit kept as a target
     for the optimization work; under your decision of 2026-12-06 no limit simplifies the model).
   - Why it matters: no form of the full board meets 1 MB: with the strings' 765 KiB at 48 kHz it
     is about 1.4 MiB at 32 ports, 9.1-9.2 MiB with per-string ports and 19.9 MiB with per-string
     ports and Mindlin's count, more than one cluster's 16 MiB L2; at 96 kHz 2.0 MiB at 32 ports
     and 15.5 MiB per string with the Kirchhoff count, 67 MiB per string with Mindlin's (6.7). The
     revision's proposal, "it must fit in the L2 of the participants' cluster", would be broken
     by Q1 and Q2 together. The typical-playing budget (L533) takes A8's values (ADR-0003
     section 8, under its Q4 as approved), with 6.5's numbers as inputs.
   - **Answer (2026-12-07):** approved. DESIGN.md L537 took its text at acceptance, as the
     budget table's row: "Per-sample working set" keeps its first cell, and the second reads
     "reported per scene and rate (ADR-0003); it sets how many participants and clusters a scene
     needs; it is not a limit on the model".

8. **The glue line.**
   - Proposal: the board's membrane (in-plane) degrees of freedom join Q1's generator in M3, so
     that the bridge's composite action is computed, not bracketed. Until they land, the
     generator writes both bounds' tables, and every render and test runs on both and reports
     both. Neither bound is the accurate one: by the partial-composite estimate (4.6) A's
     conductance is 1.01-1.30 times the composite value and B's 13-26% below it (the composite
     value is 1.15-1.35 times B's, so a board-dominated $T_{60}$ on B is 15-35% too long); below
     about 1-2 kHz neither is within 10% (A 10-30% high, B 13-26% low), at 250 Hz they miss about
     equally, and from about 2 kHz A is within 15%.
   - Decision: approve (recommended), or say what to change (for example its timing: with M10's
     shell FEM instead). One bound in place of the membrane is in section 11.
   - Why it matters: both bounds idealize the board's in-plane stiffness at the glue line (B as
     infinite, A as zero); single partials' $T_{60}$ move 0.44-1.66 times between them, and on
     single-string $T_{60}$s that spread (×1.4) is as large as today's segments' distance from
     either bound (4.6). The membrane is the accurate model, and with it the in-plane modes the
     bridge's foot couples, which also move the horizontal port. The physics roadmap notes that
     those modes hold the bridge's foot quasi-statically at low frequency, where a pole-matched
     mode's static stiffness is $(\tan x/x)^2$ times the continuous one (×1.22 at 8 kHz and ×2.74
     at 16 kHz at 48 kHz; derived, as in the roadmap's section 6), and proposes the core ADR on
     modes driven away from their poles, with a static (mass) correction, before such modes
     enter a table. If Q8 brings them into M3, that ADR comes first; it changes the mode
     discretization, so it needs your approval of its own.
   - Its cost (estimates): offline, the membrane's Ritz functions to twice the cap, about 1.3·10⁴
     (its own modes, Weyl's count) to 2.2·10⁴ (each in-plane component expanded to the shear
     wavenumber, the check's count); the physics study's notes said about 3·10⁴ without a
     derivation (`fix2/out/derived2.txt`, 6.). In the generator's dense form that needs about
     36-69 GB with the Kirchhoff basis (77 bytes per $n^2$); with Mindlin's basis at 1.1-1.25
     times the cap and the membrane to the same, 4100-8500 functions and 15-32 GB (58 bytes per
     $n^2$): beyond or at the edge of this machine's 32 GB, so the membrane needs its own
     reduction first (Craig-Bampton with the glue line as interface, as for the bridge's own
     fields; not built) or a larger machine. At run time the in-plane modes below 0.45 fs join
     the table: about 3400 at 48 kHz by Weyl's count (ribs left out; `finish/out/derived.txt`,
     4.), about doubling the Kirchhoff count (×1.4 with Mindlin's) and with it the per-string
     board's work and weights.
   - **Answer (2026-12-07):** approved: the membrane in M3, both bounds' tables rendered and
     reported until it lands. Its static anchor is the core ADR's, now drafted as ADR-0005
     (branch `adr/0005`, proposed), which needs your approval of its own; the glue line's work
     waits for it. DESIGN.md L515 took the membrane for M10's FEM board at acceptance.
   - **Amended by ADR-0005 Q2:** in ADR-0004's design the in-plane modes enter the coupled
     table, whose static part at the landing points ADR-0005 Q2's spring makes exact wherever
     its plan-time projection does not bind (the plan reports the residual); no mode of that
     table takes the static anchor (ADR-0005 4.4; since 2026-12-23 those above 16 kHz do, at
     their ports: question 10's amendment). With ADR-0005 accepted, the glue line's work
     follows ADR-0005 7.1: the coupled table with the membrane, generated with its complete
     flexibility, ADR-0004 Q10 and ADR-0005 Q2 on it (step 5), once ADR-0004 Q5's residual
     spring and ADR-0004 Q1's landing-point ports exist (step 4).
   - **Built 2026-12-23** (4.6): the membrane is in the generator, for the bending plate of Q2, and
     the bridge's composite action is computed. Along the normal the strings' places are within
     11% of bound A from 1.6 kHz up; across, the board's in-plane modes give up to three times what
     either bound had, at 1 kHz (E2 to B4), and 1.3 to 2.1 times from 1 to 2.5 kHz in the treble.
     Renders and tests no longer run on both bounds.

9. **The strings' side of the string-board coupling.**
   - Proposal: at plan time each Craig-Bampton string mode's boundary-coupling weight $M_{qb,n}$
     is scaled by $x_n/\sin x_n$ ($x_n = \pi f_n/f_s$; the factor the mics' acceleration weights
     get under Q10, since this coupling acts through the boundary's acceleration), with the
     string's mass matrix checked positive definite at prepare, as today. It carries the
     warping rule you approved for the dampers to the strings' side of the string-board
     junction; it changes the strings' discretization, so it is asked. It is separate from Q10:
     each removes its own factor, and the continuous board loss needs both (4.2).
   - Decision: approve (recommended), or say what to change.
   - Why it matters (4.2, 4.6): in the engine each partial's loss to the board, and the board's
     pull on its pitch, are $(\sin x/x)^2$ of their physical values, on every board, today's
     included: at 48 kHz 6% low at 6.6 kHz, 10% at 8.6 kHz, 23% at 13.5 kHz and 24-32% at the
     strings' kept top modes for MIDI 45-96 (13.8-16.0 kHz; 19-32% from G2 up, 12.0-16.0 kHz);
     at 44.1 kHz 7-36%, at 96 kHz 1.5-9%. So the treble's
     decay depends on the sample rate: C8's third partial rang 4% (B), 12% (A) and 19% (bare
     board) longer at 48 kHz than at 96 kHz, of which the strings' warp accounts for 4%, 5% and
     17%; the rest is the continuous predictions' own difference between the two runs' mode sets
     (4.6; `check4/out/derived4.txt`, 3.). Derived, solved exactly and measured in the engine:
     with the scaling, C8's unmixed vertical-like modes lose 0.98-1.02 of the continuous
     prediction at 48 kHz and 0.99-1.03 at 96 kHz, the difference between the rates gone for
     them. The mixed pairs keep a difference: bound A's third-partial pair 0.93 of the continuous
     prediction at 48 kHz against 0.99 at 96 kHz, and its vertical-like mode still rings 3.3%
     longer at 48 kHz, predicted and measured, a truncation effect of the tables' mode sets
     (Q5), not the warp; the bare board's first partial 0.81 and 0.91. No physics is idealized
     either way; this is the discretization's error, and the compensation is the accurate
     choice.
   - Its cost: none at run time (the weights' values change, not their number); at plan time one
     scaling per string mode. It keeps every piano string's mass matrix positive definite at
     44.1, 48 and 96 kHz (Schur complement 0.005-0.16 of $M_{bb}$, from 0.006-0.17;
     `fix3/out/string_comp_schur.txt`), and would with every string mode kept to 0.45 fs
     (0.0010-0.0735; `check4/out/schur_cap.txt`). In the core: `configure_cb_string` (or a
     sibling of `warp_compensate_port` for the beta port) and its tests; Q6's gate then runs
     against the continuous prediction too.
   - **Answer (2026-12-07):** approved. DESIGN.md L221 took its sentence at acceptance.
   - **Made exact 2026-12-23** (approved under the owner's permission of that day). The $f_s$ in
     $x_n = \pi f_n/f_s$ is the rate at which the *bridge* is stepped, also for a key in small steps,
     whose strings run at $Kf_s$. The factor takes back an error of the end's motion, which is known
     once a sample of the bridge and is a straight line between two of them, whatever steps the
     string takes. Measured on a C7 string at 44.1, 48 and 96 kHz: without the factor the loss to the
     bridge is $(\sin x/x)^2$ of the string's own equations', with $x$ at the bridge's rate, for
     $K = 0$ and $K = 4$ alike, and with it the loss is right, each within $2\cdot10^{-5}$
     (`tests/cpp/test_string_key.cpp`). With the strings' own rate most of the treble, which runs in
     small steps, would have kept today's error. Built the same day (`bridge_end_level` in
     `string_modes.hpp`, for every key and for the piano).

10. **The board's side of the string-board coupling: its port and mic weights.**
    - Proposal: at plan time each board mode's port weights are scaled by $1/\cos x_n$ and its
      mic weights by $x_n/\sin x_n$ (acceleration) and $1/\cos x_n$ (velocity), $x_n = \pi f_n/f_s$
      (4.2), on every table: the stand-in's, the bridge's coupled table and M10's FEM tables. It
      carries the rule you approved for the dampers' ports (DESIGN.md L213; the same factor as
      `warp_compensate_port`) to the board; your approval covered the dampers only, so it is
      asked here.
    - Decision: approve (recommended), or say what to change.
    - Why it matters (4.2): pole-matched modes keep $\cos^2x$ of their continuous conductance at
      resonance. Without the compensation the board's conductance at its modes' resonances is,
      measured as plain over compensated weights in third-octave means at 8, 12.5 and 16 kHz,
      0.70, 0.39 and 0.18 at 44.1 kHz, 0.75, 0.46 and 0.25 at 48 kHz and 0.93, 0.84 and 0.75 at
      96 kHz; the treble rings longer and depends on the rate (C8's second partial, one string,
      0.77, 0.73 and 0.60 s plain against 0.61, 0.60 and 0.58 s compensated: +26%, +22% and +3%);
      and each mode's level at the mics falls at its resonance by up to 7.6 dB (velocity term)
      and 2.0 dB (acceleration term) at 16 kHz at 44.1 kHz, 6.0 and 1.65 dB at 48 kHz and 1.25 and
      0.4 dB at 96 kHz (derived). With it, every mode carries its continuous conductance, power
      and velocity at its resonance at every rate (measured at 48 kHz: 0.996-1.001 of the
      continuous plate's from 4 to 16 kHz in the all-segment means, single segments within 7%).
      Its price is in the tails far below resonance: a compensated mode is $(x/\sin x)^2$ times too
      compliant there (1.46 at 16 kHz and 1.84 at 20 kHz at 48 kHz, 2.05 at the cap at every
      rate), where a plain one is $(x/\tan x)^2$ times as compliant, too stiff (0.37, 0.12 and
      0.05), the larger error at every frequency; their effect on low partials' pitch is
      unmeasured (risk 7). The physics roadmap's proposed core ADR would add a static correction
      for those tails; Q10 asks only the resonance anchor, on which the treble's decay and the
      mics' level depend. No physics is idealized either way: the compensation is the accurate
      choice at the modes' resonances.
    - Its cost: none at run time (the weights' values change, not their number); at plan time
      0.061-0.137 ms at 44.1-96 kHz (minima, 6.8). Passivity holds for any weights
      (4.5). Every render and table of this ADR from fullc on already uses it; if you decline it,
      4.3's and 4.6's treble numbers move by the factors of 4.2's table.
    - **Answer (2026-12-07):** approved, on every table. DESIGN.md L223 took its sentence at
      acceptance.
    - **Amended by ADR-0005 Q1:** the factor on port and mic-velocity weights is
      `warp_compensate_port`'s $\sqrt{1 + (T\Omega_n/2)^2}$, of which $1/\cos x_n$ is the
      lossless limit (4.2's note).
    - **Amended 2026-12-23 (approved by the owner, 2026-12-23): the modes above 16 kHz are exact at
      rest instead of at their resonance.** This is the hybrid that ADR-0005 kept as the fallback of
      its question 2, to be brought back with numbers if the spring fell short on the bridge's
      table. It does. Exact at resonance, thousands of modes each give a little too much below it,
      together 1-4 nm/N at a string's place along the board's normal and 2-10 nm/N across, and the
      spring can take back only what leaves it passive: of the 468 directions at 48 kHz 153 would
      need a spring that gives energy. No string has a partial above 16 kHz when the plan is made
      (their banks end there), so none is lost at those resonances.
      - *Measured* on the whole board with all 468 rows (the plate of 2026-12-23, modes to
        21.6 kHz, 44.1 and 48 kHz; C5, F#5, C6, C7 and C8, partials 1-3; question 6's gate: loss to
        the board within 5%, pitch within 0.1 cent;
        `tests/cpp/test_treble_gate.cpp`, `artifacts/m3/full-board/gate/`):

        | The modes above 16 kHz | The bridge's foot slides: loss, pitch | The foot is held: loss, pitch |
        | --- | --- | --- |
        | exact at resonance, as approved | 0.991-1.119, 0.114 cent (C8's third partial fails) | 0.999-1.053, 0.086 cent (fails too) |
        | exact at rest | 1.000-1.046, 0.057 cent | 1.000-1.024, 0.043 cent |

        Over all 18,300 partials (computed, 44.1 and 48 kHz) the worst pitch error falls from 0.24
        to 0.11 cent. In all these tables the bridge's foot is a line; the glue line as it is, and
        the foot's width, have not been through the gate yet. And the gate does not pass on every
        plate: on the softer one of before (11 GPa along the grain, the generator's default until the
        piano's new data), its foot sliding, C8's third partial loses 5.7% too much at 44.1 kHz.
      - *At rest* the worst of the strings' places gives, more than the table says:

        | The modes above 16 kHz | Along the normal | Across, the foot slides, 48 / 44.1 kHz | Across, the foot held |
        | --- | --- | --- | --- |
        | exact at resonance, as approved | 0.33% | 8.2 / 8.5% | 11.7 / 12.2% |
        | exact at rest | 0.25% | 4.3 / 5.2% | 6.7 / 8.4% |

        They are places of the top octave, which give little across (30-125 nm/N at rest), so 5-9 nm/N
        are much there. On the softer plate of before, the foot sliding, it was 3.3% and 1.9-2.2%.
      - *What it costs:* partials close below the first such modes lose too little to the board. Of
        the 990 from 14 to 16 kHz one in six more than 5%, one in a hundred 15-18%, the worst 21% (the
        median 1%); before, none did. Over all 18,300 those more than 5% off, either way, rise from
        39-81 to 171-215. And a string that is tuned far up without a new plan (ADR-0013 6.2 allows an
        octave) gets partials above 16 kHz, which then lose $1-(\sin x_n/x_n)^2$ too little: 32% at
        16 kHz and 51% at the cap, at 48 kHz. Nothing at run time.
      - *At the mics* those modes keep their level at resonance: their mic weights make up for the
        ports, by $(x_n/\sin x_n)^2$ in all on the velocity and $(x_n/\sin x_n)^3\cos x_n$ on the
        acceleration, without loss. ADR-0005 4.3 had counted their softer sound against this form;
        with the factor nothing of it is left (`bdsm/assemblies/full_board.hpp`,
        `tests/cpp/test_full_board.cpp`).
    - **Amended 2026-12-23 by ADR-0007:** from M4 on the mics have no weights per mode. The port's factor
      stays.

DESIGN.md text, approved with the questions on 2026-12-07 (the lines at 86e8d14 and 0e3cfa9; at
2b95c0a L590 is L591):

- L221 (Q1): "Each string's bridge end is a boundary port at its own landing point on the
  bridge, with two axes: vertical, and horizontal along the string's $\hat h$. The bridge is
  part of the board's modal body (an explicit beam on the stand-in; a meshed body in the FEM
  board at M10), so each port's weights are the body's motion at the string's cap point
  (ADR-0004)." With Q9 it gains: "Each string's coupling to its port is compensated for the
  bilinear rule's frequency warping, as the dampers' ports are, so every partial keeps its
  physical loss to the bridge and its physical pull from it."
- L222 (Q1): "Per sample the host system has two rows per string (468 for 234 strings, plus rim
  rows at M10). Its inverse is kept current when tensions or dampers change, at control rate and
  at the note-on sample for a key's damper lift (ADR-0002, 3.7 and B5), with each update split
  across the participants by rows (ADR-0003), so tension automation never needs a recompile."
- L223 (Q1, Q2, Q4, Q5): "each coupled to the bridge segments" becomes "each coupled to the
  strings at their landing points", and the line gains: "Board modes are Mindlin (thick-plate)
  modes until the FEM tables (M10) replace them. The omitted modes' residual compliance is added
  at every rate; the mics' weights come from the near-field Rayleigh integral at the mic
  positions (ADR-0004)." With Q10 it also gains: "Port and mic weights are compensated for the
  bilinear rule's frequency warping."
- L224: "the design and its cost are in ADR-0003" becomes "the design and its cost are in
  ADR-0004".
- L515 (Q1, Q2, Q8): "(Kirchhoff plates with Morley or Argyris elements)" becomes "(the piano
  board: Reissner-Mindlin shells with orthotropic transverse shear and rotary inertia that keep
  their membrane degrees of freedom, ribs and the bridge as bodies; ADR-0004)", and "mode shapes
  sampled on port grids" gains "(for the piano board, at each string's cap point)".
- L537 as in Q7.
- L590 (Q1): "16-segment bridge, analytic orthotropic board stand-in" becomes "an explicit bridge
  on the analytic orthotropic board stand-in, the strings coupled at their landing points". Its
  "tested in Live" keeps its words, read as ADR-0003 9.2's A9 reads it: with per-string ports
  every M3 scene is over the period (6.10), so A9 checks them offline, as Live's offline bounce
  nulling against bdsmrender, and reports their shortfall (6.5).

**Applied at acceptance (2026-12-07)**, in one commit, on top of the text ADR-0003's
acceptance had put into DESIGN.md (`milestone/m3` at 2b95c0a), each target checked there first:

- L221, L222 and L515: their targets read as at 86e8d14; applied as written, L221 with Q9's
  sentence appended.
- L223: "each coupled to the bridge segments" read as at 86e8d14; replaced by "each coupled to
  the strings at their landing points" (Q1), and the line gained the sentences for Q2, Q4 and
  Q5, then Q10's, at its end.
- L224: already read "the design and its cost are in ADR-0004": ADR-0003's acceptance applied
  the same text (its 9.4, whose row said it lapses if this ADR's text came first). Nothing to
  apply.
- L537: the budget table's row keeps its first cell, "Per-sample working set", and its second,
  "1 MB or less (fits in L2)", becomes Q7's text: "reported per scene and rate (ADR-0003); it
  sets how many participants and clusters a scene needs; it is not a limit on the model".
- L590, the M3 row, is L591 at 2b95c0a, where ADR-0003's acceptance extended it: its scope ends
  with "the parallel cluster step, the SIMD layer (scalar and NEON), worker pools for the plugin
  and the renderer", and its definition of done reads "T9, T18 and the piano part of T19 pass;
  T21 passes; tested in Live". "16-segment bridge, analytic orthotropic board stand-in" still
  stood there word for word and is replaced as written; ADR-0003's additions and "tested in
  Live" stay.

**Unresolved, needing no decision from you** (each closed at the step named):

- Every timing here again on ADR-0003 P1's quiet machine, with the tails at 6-8 participants;
  per key at 8 participants with O and an optimized tick downdate (the cost study's lead).
- T3 on the bridge's table and on the kernels at 176-468 rows (A, B', O); 5.1's B and L0
  measured at 468 rows once the core's port count is a plan quantity; S3 at per-string rows
  checked in the engine with dashpots and contacts (until then ADR-0003 Q7's Level 1); the
  accuracy gate (5.3) on each Level-1 form before it lands.
- The tick update at 468 rows: a blocked refactor (Level 1) against the split downdates
  (6.10), and the engine's cost model refitted (a refit that picks Woodbury somewhere is a
  path change, Level 1). Until it fits a tick, per-string pedal ramps render offline while this
  work goes on.
- The Mindlin coupled table against a 1.5x basis (about 24 GB; the 1.25x check is done, 4.6).
- The 96 kHz tables to the cap: Kirchhoff on this machine (about 10-17 GB); Mindlin with a
  solver that never forms the dense matrices, Craig-Bampton on the glue line, or a larger
  machine (6.8); then Q6's gate at 96 kHz on them.
- The strings' cap (section 3): whether the strings' partials go to 0.45 fs instead of
  min(16 kHz, 0.45 fs) and 96 modes, a question for the strings ADR the physics roadmap
  proposes; the board's top band depends on it. The physics roadmap asks it now, for that ADR,
  as its Q5(d); its answer changes no question here.
- Whether the strings' other ports (the hammer's contact) carry a warp worth compensating, as
  their boundary coupling does (4.2, Q9).
- Folding the residual term into the host's product (6.9); cache sharing between the host
  matrix and the board's weights measured in place.
- In double, the audio path since your decision of 2026-12-07: the whole per-string scene timed
  in double (ADR-0003 P1, on its quiet machine). Its working set at 48 kHz, about
  16.0-16.5 MiB, sits at one cluster's 16 MiB L2, so it may cost up to the beyond-L2 3.0-3.3
  times float's on one cluster rather than the kernel's 2.05-2.13 (1.4); L0's two passes in
  double with it.
- The bridge's section, wood and pins from a real instrument; the unison spacing (4 mm, an
  estimate); the front pin's offset, side bearing, notching and the cap's local compliance; the
  foot's width (in the model since 2026-12-23, 4.6; how it presses: a solid bridge at M10).
- The bass bridge rendered (its conductance is computed, 4.6), and its apron.
- The per-key comparison's weak modes re-projected on the engine's discrete modes
  (`fix3/py/dcmodel.py`'s discrete eigenvectors) or analysed with A7's two-stage analysis, so
  that C8's third partial's 10-12 dB is settled (4.6); whether per-key and per-string ports
  differ audibly for the weak unison modes (listening).
- L0's port ranges aligned to cache lines at 3 and 6 participants (P4); B's $Y_0e$ vectorized
  (P4, P5).
- The mixed polarization pairs (four of 90 unison-1 partials, 4.6) resolved by A7's two-stage
  analysis, so that Q6's gate can include them.
- The compensated tails' effect on low partials' pitch (A7's T6 and two-stage tests).
- Unison-3 comparisons with A7's two-stage analysis.
- Wet modes for the full set to 0.45 fs (3.4). No decision here: the physics roadmap asks about
  the wet stand-in now, ahead of the air ADR, as its Q2. It concerns data only, the coupled
  table's values: a yes changes those values, not this ADR's structure or questions, and the
  full set's wet terms to 0.45 fs are then computed by 3.4's method (plan time or offline). The
  air ADR records that answer and decides M10's wet tables.
- The near-field tables' plan time with a vectorized quadrature (P5).

**Waiting for you, outside this ADR's questions:** ADR-0005, the core ADR on modes driven away
from their poles, drafted on branch `adr/0005` (proposed). Q8's in-plane modes wait for its
static anchor; its content is yours to approve there, not here (Q8's answer).

**Amended by ADR-0005 Q2:** in ADR-0004's design the in-plane modes enter the coupled table,
whose static part at the landing points ADR-0005 Q2's spring makes exact wherever its plan-time
projection does not bind (the plan reports the residual); no mode of that table takes the static
anchor (ADR-0005 4.4; since 2026-12-23 those above 16 kHz do, at their ports: question 10's
amendment). With ADR-0005 accepted, the glue line's work follows ADR-0005 7.1: the
coupled table with the membrane, generated with its complete flexibility, ADR-0004 Q10 and
ADR-0005 Q2 on it (step 5), once ADR-0004 Q5's residual spring and ADR-0004 Q1's landing-point
ports exist (step 4).

Closed: the physics roadmap's numbers. Its fix round 3 quoted earlier numbers of this design;
its revision 5 (2026-12-07; now `artifacts/physics-roadmap/physics-roadmap_v5.md`) took this
ADR's, and its revisions 6 to 13 (`physics-roadmap_v6.md`, `physics-roadmap_pre-r4.md`,
`physics-roadmap_v8.md`, `physics-roadmap_v9.md`, `physics-roadmap_v10.md`,
`physics-roadmap_v11.md`, `physics-roadmap_pre-accept.md` and `physics-roadmap.md`, all
2026-12-07; revisions 9 to 13 changed no number this ADR quotes, revision 11 only the unit of
the working sets, now MiB as here, revision 12 that of the strings' stream and the L1, now KiB
as here, and revision 13 only records the acceptance of ADR-0003 and of this ADR, the precision
decision, and ADR-0005's draft) keep them: today's
segments at 0.71-0.96 and the bare board's landing points at 0.32-0.41 of the
bridge's predictions, per key 0.96-1.04 (B) and 0.93-1.07 (A) with weak modes within about ±4 dB
(its 4.1, 13), 34 763 Mindlin modes at 96 kHz (34 641 only as the cost runs' count), and
per-string scenes with the residual term, L0's estimate and the in-plane modes (its 8.8,
`fix-r4/i1_scenes.txt`). It names its proposed ADRs by topic, as this ADR does, and numbers them
only in its own list (its 7).

---

## 13. Review record

The design was drafted as a proposed section 15 of ADR-0003, with its question 12 and items
(a)-(i), never inserted there (ADR-0003's own section 15 and Q12 are the physics roadmap's
requirements); the files below keep those names, and the tables name places by this ADR's
numbering (sections, and Q1-Q9 for (a)-(i)). The first draft (`adr0003_full_board_section_v1.md`) was
checked independently (`check/CHECK_RESULT.json`: 1 blocker, 6 major, 11 minor). The revision
(`adr0003_full_board_section_v2.md`) fixed or answered every issue but three, which waited for
the bridge studies; the third version (`adr0003_full_board_section_v3.md`) answered those from
them. A second independent check of the third version (round 2, `check2/`: 1 major, 15 minor;
17 of the first round's issues resolved and issue 3 mostly) was answered in the fourth version
(`adr0003_full_board_section_v4.md`), with new runs in `fix2/`. A third independent check of
the fourth version (round 3, `check3/`: 3 major, 2 minor; 15 of round 2's 16 issues resolved,
issue 11 not) was answered in the fifth version (`adr0003_full_board_section.md`, the text this
ADR was made from), with new runs in `fix3/`. A fourth independent check of the fifth version
(round 4, `check4/FINAL_CHECK.json`: 4 minor; every earlier issue resolved, the framing
compliant) is answered in this ADR (13.4). 13.6 lists what else changed when the section became
this ADR, 13.7 the joint review of this ADR with ADR-0003 and the physics roadmap, 13.8 and
13.9 that review's second and third rounds, 13.10 its fourth, 13.11 and 13.12 two checks of
the fourth round's fixes, 13.13 the acceptance and 13.14 and 13.15 two checks of it. In the
Where columns of 13.1-13.4, §1 stands for the section's old summary (15.2), which section 1
replaces; each statement it carried is also in the other places named.

### 13.1 Round 1

Numbers as corrected in round 2:

| # | Severity | Issue | Disposition | Where |
| --- | --- | --- | --- | --- |
| 1 | blocker | Variant A labelled Level 0: a re-associated flow sum, float mic weights and sums, an open-loop check blind to zero rows, a digest blind to last bits | Fixed. A is Level 1 (a new canonical order, made in the serial step too, digests re-baselined once), its mics in double; L0 is built as the Level-0 form and is bit-identical to today's serial step in the closed-loop engine with zero-effort rows at 1-8 participants (per-sample hashes of the double intermediates); A and B are thread-count invariant there; "Level 0 for the schedule" now reads "thread-count invariant"; the Level-1 kinds go to you together | §5, §6, Q3 |
| 2 | major | The port model justified against a landing point without a bridge | Answered by the explicit-bridge study: that reference is 2-5 (bound A) to 3-6 (bound B) times too conductive; every port model short of per-string landing points on the bridge is an idealization, named with its effect on both axes; Q1 proposes the explicit bridge with per-string ports in M3; the draft's "less accurate than what it replaces" and "point sampling restores the level" stay withdrawn | 4.6, Q1, Q8 |
| 3 | major | M10 and 96 kHz projections from smeared ribs and truncated grids | Fixed: smeared and bare bounds on complete grids, the thickness-shear modes counted (the grid edge's since round 2), wavelengths corrected, projections and their costs restated, 96 kHz's cost in Q5 | 3.2, 6.6, Q5 |
| 4 | major | Today's FDN misexplained | Fixed: the taps read $w = y + u$ (the direct term), its interference with the bank part (a signed copy since round 2, not a comb), the modal boards against today's bank and FDN parts separately; "unclear" dropped | 4.4 |
| 5 | major | The closed lid: "no modal set can carry", "the physical model", `FdnTail` bundled into the board's question | Fixed: the options by physics class and cost, the design referred to the air ADR, `FdnTail` out of the board's question | §8, §9, Q6 |
| 6 | major | DESIGN.md budgets not put to you | Fixed: L537 as Q7; L533 routed to ADR-0003 Q4 and L590's "tested in Live" to ADR-0003 Q2, with the worst-block shares and CPU totals at 4 participants and the per-string numbers | 6.5, 6.7, 6.10, Q7 |
| 7 | major | Cost estimates for the variant not proposed, too much of today's board subtracted, an unexplained +0.6 | Fixed: every form's figures (L0, A, B, with and without mics) at 1-8 participants with worst blocks and CPU totals; the estimates subtract the serial apply (1.44 µs, range to 2.1); no unexplained term | §6 |
| 8 | minor | "At most 1.1 dB below 500 Hz" was a median | Answered: the ranges per band, up to +4.6 dB at 1.6 kHz; with the bridge the in-band change is far larger (the bare landing point 3.1-4.8 (B) or 2.1-3.1 (A) times the bridge's from 250 Hz to 1 kHz) and the mid-range partials ring 1.02-3.30 (B) or 0.78-2.39 (A) times as long as on fullc | 4.1, 4.6 |
| 9 | minor | T3 cited for B, which was never audited | Fixed: T3 on double twins of L0, A and B inside `BridgeKey<double>`; T3 on the bridge's table and at 468 rows listed as open | 4.5 |
| 10 | minor | One treble reference, band-averaged | Fixed: both references, band and at the partial, both axes; then the bridge's landing points as the reference | 4.3, 4.6 |
| 11 | minor | The rib-bay criterion's direction | Fixed: along the grain, $D_x$; about 0.8-2 kHz | 3.1 |
| 12 | minor | The residual rejected at 96 kHz but truncation unexamined at 44.1 and 48 kHz | Fixed: measured at every rate; the residual recommended at every rate, with its cost at 32 and 468 rows | 3.3, 6.9, Q5 |
| 13 | minor | Near-field medians from 12 random modes | Fixed: every mode, energy-weighted, with ranges | 4.4 |
| 14 | minor | Wood-morph regeneration undercounted | Fixed: generation timed in C++ with repeats, ticks per rate, the near-field tables included; the bridge's table and the 468-row host matrix added | 6.8 |
| 15 | minor | "Fewer super-blocks at low participant counts" | Fixed: G fixed per plan by the mode count, never by the participant count | §5 |
| 16 | minor | The L1 claim | Fixed: reworded with the measured numbers | 6.2 |
| 17 | minor | Stream runs not interleaved; the label | Fixed: interleaved in one run; the label says the total is split across the participants | 6.4 |
| 18 | minor | L221's "Craig-Bampton boundary port" beside a point-sampled port | Answered: L221, L222, L223, L515 and L590 change with Q1 | §12 (DESIGN.md text) |

### 13.2 Round 2

`check2/`; the fourth version's runs in `fix2/`:

| # | Severity | Issue | Disposition | Where |
| --- | --- | --- | --- | --- |
| 1 | major | Q8's "closer bound above about 500 Hz" rested on the composite fraction $\chi$, not on the conductance the strings see | Fixed. The partial-composite estimate in conductance, C5 and C7, both rows of `composite.txt` (`fix2/py/partial_composite2.py`, extending the check's): A is 1.18-1.30 times the composite value at 250 Hz, 1.10-1.20 at 1 kHz, 1.06-1.15 at 2 kHz and 1.01-1.10 above; B 1.15-1.35 times below at every frequency. "The closer bound" is dropped; until the membrane lands both bounds' tables are rendered and reported; the membrane in M3 stays the proposal | 4.6, §10, §11, Q8 |
| 2 | minor | Headline numbers used bound B as "the bridge" | Fixed: both bounds named and given wherever one number stood for the bridge (ratios against A: `fix2/py/ratios_refA.py`); the $T_{60}$ gain of per-string ports over today's segments stated as within the glue line's spread until Q8, the conductance and coherence arguments kept | §1, 3.3, §4, 4.6, Q1 |
| 3 | minor | S3's Level 0 at per-string rows stated as fact | Fixed: Level 0 only if the engine's operation order matches, unverified; the emulation cannot fail (both closures are one expression); ADR-0003 Q7 stays the route until an engine check with dashpots and contacts passes | §1, §5, §7, §10, Q3 |
| 4 | minor | The fold split listed as Level 0; the tick refactor unclassified | Fixed: the fold split is thread-count invariant within the Level-1 form's order; a refactor of the host block is Level 1, needing your approval | 6.10, §7, §10, Q3 |
| 5 | minor | The bridge table's residual from the Ritz model would miss about half of the plate's part | Fixed: a static solve with the complete plate (the Ritz part plus every plate mode beyond the basis in closed form); the check's 51-53% reproduced (`fix2/out/residual_share_rerun.txt`) | 3.3, §10, Q5 |
| 6 | minor | The foot modelled as a line, unnamed | Fixed: named in the model, port model 7, M10's needs, risk 1 and Q1, with the wavelengths (Kirchhoff 56-60 mm at 20 kHz, Mindlin 12-29 mm near the top of the band); M10's solid bridge removes it | 3.2, 4.6, §10, Q1 |
| 7 | minor | Total modal densities of boards of different sizes compared | Fixed: per unit area 0.047 and 0.053 modes per Hz and m² (1.1 times); "may therefore sit below" and "partly because ... 2.7 times" removed | 3.2, 4.6, §10 |
| 8 | minor | The FDN part described as a comb from a 3-sample delay | Fixed: band phases measured (`fix2/py/fdn_phase.py`): above 5 kHz a signed copy within about ±55° of the bank part's phase, the drive's high-pass turning it below; the delay's predicted band correlations shown against the measured ones | §1, 4.4, §11 |
| 9 | minor | Statistics and sums in the cost sections | Fixed: 6.10's worst blocks as medians over rounds (1671, 4214 and 9356 µs: 63%, 158%, 351%) beside the fastest round's; the host's mean (10.8 µs at 4) beside its p50 (9.1), the scenes' shift (+1.6 µs) stated; the CPU total 2.7-3.9 cores | §1, 4.6, 6.5, 6.10, §7, Q1 |
| 10 | minor | Mindlin's convergence bands misquoted; the 1.1x table's convergence not shown | Fixed: the bands as `mindlin_conv.txt` has them; a 1.25x table run (469 s, 12.3 GB): the 1.1x table within 0.9% median and 2.1% (95th percentile) at 12.5-20 kHz, the medians within 1%; a 1.5x check (about 24 GB) listed open | 3.1, 4.6, §10, Q2 |
| 11 | minor | The engine-against-prediction match quoted for partials 1-2 only; C8's misses at 13.5 kHz | Partly explained in round 2: `t60.py`'s predictions counted the warp compensation twice ($1/\cos^2$ per mode); recomputed with the tables' own weights the engine matched to 1.007 in median (0.97-1.29 vertical-like, 0.79-2.52 horizontal-like, all 90 partials), and the dependent ratios and tables were recomputed. Round 3 found the rest (a 48 kHz shortfall of the board's loss that "confirms the cause" had hidden): the strings' warp; completed under round 3, issue 1 | §1, 4.2, 4.6, Q6 |
| 12 | minor | Q5's cost line without the 96 kHz set's cost | Fixed: 77-115% of the period at 32 ports, 8.1-10.4 periods per string, 4.0-4.6 periods with Mindlin's count, and the working sets | Q5 |
| 13 | minor | "2.4-2.9 times" was variant A's only; the proxy 6% light | Fixed: 1.8-3.8 over A, B (B' in round 3's labels) and O; Q2's per-string numbers scaled to 9264 modes (×1.065), the proxy's own kept in 6.10 | §1, 6.6, 6.10, Q2 |
| 14 | minor | Sources: Wogram's page, the maple's density and modulus, the membrane's 3·10⁴ functions | Fixed: the page's own words (about 6 dB per octave above 1 kHz to 10 kg/s) and the review's reading (10³ kg/s on average to 1 kHz, 5 dB per octave to 160 kg/s) attributed separately, both re-read; the maple cited to Tables 5-3a and 5-1; the membrane count derived (1.3-2.2·10⁴) with its memory | 4.6, Q8 |
| 15 | minor | Six precision errors | Fixed: B bends about the board's mid-plane ($e$ = 17 mm; 4.0 $EI$ about the glue line); the Euler bound's Timoshenko counterpart is A's 0.27-0.33; the softening's 21.7 rad/m point (5.8%); $c_s/(4h_\text{br})$ 12.1 and 6.0 kHz; the grid edge's pure shear modes counted (34 763 and 74 398 at 43.2 kHz, 0.2-0.4% more); fullp's own range 0.61-1.41 | §1, 3.2, 4.3, 4.6, §10, Q2 |
| 16 | minor | The question's decision lines (then Q12's) offered idealized fallbacks against the accurate model | Fixed: each reads "approve, or say what to change"; the idealizations stay in §11 with their reasons (a row added for one glue-line bound) | Q1, Q2, Q4, Q5, Q7, Q8; §11 |

### 13.3 Round 3

`check3/`; the fifth version's runs in `fix3/`, load 4.6-18 while they ran, no timings:

| # | Severity | Issue | Disposition | Where |
| --- | --- | --- | --- | --- |
| 1 | major | "C8 at 96 kHz confirms the cause" hid a 48 kHz shortfall of the board's loss at 8.6-13.5 kHz (7-20%), left out of the text; Q6's $T_{60}$ window admitted it, and its tolerances were set from the same renders | Fixed, with the cause found: the strings' Craig-Bampton coupling is warped as the board's was, so each partial's board loss is $(\sin x/x)^2$ of the continuous value (derived; the coupled string and table solved exactly, `fix3/py/dcmodel.py`). With the analysis's own fit bias removed (`fix3/out/fit_bias.txt`), every render's board loss matches the engine's discrete prediction: 0.963-1.040 over 86 unmixed partials of six port models at 48 kHz, 0.990-1.006 at C8 at 96 kHz; against the continuous system the 48 kHz shortfall is exactly the warp (0.76-0.94 at C7-C8's upper partials). Scaling the strings' coupling weights by $x/\sin x$ in the physics study's driver removes it (C8: 0.98-1.03 of the continuous prediction at both rates) and keeps all 88 strings' mass matrices positive definite. The board-loss term at 48 and 96 kHz is reported beside the $T_{60}$s; "confirms the cause" and the C8 misses' attribution to the analysis are dropped (they are 0.999 and 1.002 of the own prediction); Q6 now gates the board-loss term against the engine's own prediction at ±5%, justified by the analysis's calibration on the string alone (0.9995-1.0002) and on synthetic partners (1.4-4.4%), at 48 and 96 kHz; the strings' compensation is asked as Q9. Also measured: the weak-coupling 2×2 is within 0.93-1.03 of the exact continuous solution; the headline medians move by at most 0.04 without the warp | §2, §1, 4.2, 4.3, 4.6, §8, §10 (risk 7), §11, Q6, Q9, open items |
| 2 | major | Q3 put O under kind (1), but O takes its end flows from the host solve (B') and its next free flow from a plan-time $Y_b$; the cost study's "B" rows were B', not 5.1's B | Fixed: O moved to kind (2) with both identities named (§5, §7, risk 12, Q3); the cost study's rows relabelled B'; 5.1's B at 468 rows given with its $Y_0e$ product (about 192, 54-56 and 36 µs at 1, 4 and 8 participants, A's cost; an estimate); with kind (1) alone only A remains at 468 rows (53.8 µs at 4) | §1, 4.6, §5, 6.10, §7, §10, Q1, Q3 |
| 3 | major | The generator's cost given for the 48 kHz cap only; at 96 kHz's cap the dense Mindlin solve needs 75-109 GB, beyond the machine; the 96 kHz renders used tables cut at 32 kHz | Fixed: 96 kHz costs given (Kirchhoff 10-17 GB and 6-13 min, Mindlin 75-109 GB and 1.5-2.7 h; estimates by the dense solve's scaling); the Mindlin solve named as beyond this machine; the plan: a solver that never forms the dense matrices (the plate diagonal, the bridge a term of rank at most about 27 000; at most about 16 GB), Craig-Bampton on the glue line, or a larger machine; the 32 kHz tables and renders noted; the decision itself unchanged | §1, 4.6, 6.8, §10 (risks 4, 14), Q1, Q2, Q5, open items |
| 4 | minor | "The bridge's absence explains most of" the bare stand-in's gap to the between-rib impedance: unsupported | Fixed: the bridge explains the gap to the at-bridge values (the model's 790-2070 kg/s); the gap to the between-rib values is explained neither by the areas (1.1 times) nor by the bridge's mass and mode count (1.07-1.09 times), and its cause is left open; the review's attribution of the factor 2-3 to the bridge's added stiffness re-read | 4.6 |
| 5 | minor | Six precision and label errors | Fixed: (i) B's conductance 13-26% below the composite value (its board-dominated $T_{60}$ 15-35% long); (ii) the rocking's 95th percentile (4.8%) quoted beside the vertical's; (iii) the residual's cost also with the host strips' mean (11-22 µs at 4); (iv) the Mindlin renders re-projected on the corrected modes (0.48-2.36 s against 0.66-3.23 s on Kirchhoff, both this projection); (v) "cancels to first order" replaced by the per-key comparison redone on the corrected modes (decays 0.96-1.04 (B) and 0.93-1.07 (A), weak modes' levels up to 10.2 and 11.5 dB); (vi) the Woodbury split called Level 0 only where the plan's own path is Woodbury, which it is nowhere measured | 3.3, 4.6, 6.9, 6.10, §10, §11, Q1, Q2, Q3, Q5, Q8 |

### 13.4 Round 4

`check4/` (its `py/` and `out/`; reference computations and one 3 s render, no timings, load
9-15); answered in this ADR:

| # | Severity | Issue | Disposition | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The compensated-render summaries left out the mixed pairs ("C8 at both rates: 0.98-1.03", "every render's board loss matches the discrete solution", "the difference between the rates gone"); A's third-partial difference between the rates counted wholly as the warp | Fixed: each statement now holds for the unmixed vertical-like modes, with the mixed pairs beside it (bound A's third partial 0.94 and 0.99 of its own prediction at 48 and 96 kHz, 0.93 and 0.99 with the strings compensated; the bare board's first 0.83 and 0.94, and 0.81 and 0.91 of the continuous one compensated); Q9 gives the warp's share of the rate differences (4%, 5% and 17%) and the 3.3% left on A with the compensation; Q5 and risk 15 note the measured case (the mode set changes one mode's predicted decay by 6% at a landing point) | §1, 3.3, 4.2, 4.6, §10, Q5, Q9 |
| 2 | minor | The strings' 16 kHz cap never named; "never near zero, because the strings keep modes only below 16 kHz"; "the strings' top modes (15-16 kHz)" loose | Fixed: the cap named as an idealization the top band depends on, with its counts (26% of the Kirchhoff and 39% of the Mindlin modes at 48 kHz, 63% and 84% at 96 kHz lie above it), and sent to the strings; the "because" replaced by the Schur result with every string mode to 0.45 fs (0.0010-0.0735 of $M_{bb}$); the kept top modes and their factors quoted (15.0-15.7 kHz; 28-31% low at 48 kHz, 33-36% at 44.1 kHz) | §3, 4.2, §10 (risks 1, 4, 7), §11, Q5, Q9, open items |
| 3 | minor | The per-key level extremes rest on one projection-sensitive mode | Fixed: the 10-12 dB is one weak horizontal-like mode of C8's third partial, which moved 10-15 dB between projections; without it the levels move by about ±4 dB; a projection on the engine's discrete modes is listed open | 4.6 (port model 6), Q1, open items |
| 4 | minor | Precision and labels: (i) the exact over the weak 2×2 quoted the other way round; (ii) 48 kHz board-loss statistics labelled C8 alone; (iii) the bare board's impedance window; (iv) the fit bias said to depend on the $T_{60}$ alone; (v) whether the old path's removal waits for the 96 kHz gate | Fixed: (i) the exact is 0.93-1.03 of the weak 2×2, which is 0.98-1.08 of the exact; (ii) the 48 kHz figures labelled as all 99 partials, and C8 alone given (0.89-0.93 at 8.6 kHz, 0.80-0.88 at 13.5 kHz); (iii) 345-406 kg/s from 250 Hz to 16 kHz (278 at 125 Hz); (iv) the bias depends on the $T_{60}$ and the analysis band, and Q6 corrects each render at its own band (no gate range changes); (v) the removal does not wait for the 96 kHz gate, and Q6 says why | 4.6, Q6 |

### 13.5 Corrections found while answering the rounds

**The fifth version also corrected** (found while answering round 3):

- The strings' warp (round 3, issue 1) applies on every board, today's included, and to the
  board's pull on the partials' pitch as well as to their decay; 4.2's old C8 rate test
  (0.61, 0.60 and 0.58 s at 44.1, 48 and 96 kHz) is that warp.
- `t60.py`'s fit shortens a clean decay by a fixed, $T_{60}$-dependent factor (0.950 at 0.1 s to
  0.999 at 3 s); where the string dominates it was most of what looked like a board-loss error.
- The headline table's three-string pitch column comes from the summed pickups' fit, which uses
  no predicted modes; it was labelled "the study's projection, not redone".

**The fourth version corrected** (found while answering round 2):

- The bridge study's weak-coupling predictions (`t60.py`) applied the warp-compensated weights to
  the continuous mobility, so they overstated each mode's conductance by $1/\cos^2(\pi f_n/f_s)$.
  The unison-1 analysis is redone with the tables' own weights (`fix2/py/headline_unc.py`): fullc
  rings 0.71 of B's prediction (×1.45), was 0.77 (×1.41); 0.96 of A's (×1.30), was 1.07
  (×1.49); the bare board 0.32 (×3.13) and 0.41 (×2.51), were 0.37 (×2.88) and 0.41 (×2.34).
  The $T_{60}$ tables change mainly at C8, where the polarizations mix. (The Mindlin renders and
  the per-key comparison, left on the study's projection then, were redone in the fifth
  version.)
- Boutillon and Ege offer the rib spacing as a possible explanation of the fall at the bridge
  ("might be"), not as their attribution; Giordano's between-rib values were measured on the
  board away from the bridge, below about 700 Hz (both re-read for that version).

**The third version corrected** (a reading of the whole section against its evidence and
ADR-0003):

- Q3 said A needs only ADR-0003 Q8(b). Q8(b) covers the radiation sums; A's re-associated port
  flows are ADR-0003 2.2's plan-fixed split, a Level-1 change no ADR-0003 question covers, so Q3
  now asks for the kinds directly.
- The revision's Q7 text, "it must fit in the L2 of the participants' cluster (16 MB)", would
  be broken by per-string ports with Mindlin's count (19.9 MB); it now reads as a reported
  number, and ADR-0003 section 8's working-set sentence is named as amended with it. (Since
  then ADR-0003's own update has sent L537 to Q7, so nothing is amended there; 13.7.)
- ADR-0003 4.8 keeps the host updates serial; at 468 rows they must be split (section 7), and
  that is named as an amendment. (ADR-0003 now makes that split itself, under its Q12; 13.7.)
- The DESIGN.md lines that change with the port model were only L221; L222, L223's wording,
  L515 and L590 change too.
- 4.6 carries the measured bridge impedances' fall above about 2.5-3 kHz. The physics study
  listed smeared ribs as an open item but compared its magnitudes up to 16 kHz with measurements
  that hold to a few kilohertz; the sources were re-read for that version, and the top treble
  became risk 2.
- The check's infinite Euler-beam bound, cited by the revision as an input, is superseded by the
  Timoshenko bridge (4.6).
- 5.1's last table column was the mics' difference, not the output's; relabelled. Risk 4's
  96 kHz share now matches 6.2 (77-115%). 6.5 now says that of the board only its apply sits on
  the serial path (the host solve sits there too).

### 13.6 As a standalone ADR (2026-12-07)

- **Structure.** The full-board section, drafted as a proposed section 15 of ADR-0003 with a
  question 12 (never inserted: ADR-0003's own section 15 and Q12 are now the physics roadmap's
  requirements), became this ADR, which carries out ADR-0002 Q6 and depends on ADR-0003 (the
  header says why). The draft's subsections are this ADR's sections (the draft's 15.1 is
  section 2, its 15.3-15.13 are sections 3-13, its 15.x.y is x.y), the draft's summary 15.2 is
  replaced by section 1, and the draft's Q12(a)-(i) are Q1-Q9; every cross-reference was
  checked after the move, and bare references to ADR-0003's questions now say "ADR-0003".
- **The warping compensation.** The section treated the board's port and mic weights as covered
  by your approval of 2026-12-06; PROGRESS.md records that approval for the dampers only. Every
  "your approved rule" for the board is gone; the board's compensation is Q10, with what it does
  at 44.1, 48 and 96 kHz and what happens without it (4.2; `adr0004/out/derived_adr0004.txt`,
  2.), next to the strings' (Q9), a separate proposal.
- **Level 1.** Your answer of 2026-12-07 to ADR-0003 Q1 makes Level 0 the default and lets a
  Level-1 change land only through the accuracy gate. Q3 now proposes L0 first, then A, B, B' and
  O one at a time where their measured gain holds, each under the gate; 5.3 says what the gate
  measures for each form. L0's costs come first everywhere, with its estimate at 176 and 468 rows
  (twice A's time; `adr0004/`), and the scenes with it (6.10).
- **Offline rendering.** Wherever a configuration renders offline until it fits, the text now
  says that the optimization work on it goes on, not deferred, and that the reactive parts are
  built to run live (1.1, 1.4, 2, 4.6, 6.5, 6.6, 7, risks 4 and 5, section 11, Q1, Q5).
- **The physics roadmap.** The open item saying the roadmap cites the first draft's point-sampled
  segments was stale (its fix round 3 describes the bridge and per-string ports); the item then
  named the numbers fix round 3 still quoted from earlier versions. The roadmap's revision 5
  has since taken this ADR's numbers, so section 12 now closes the item (13.7). Its proposed
  ADRs are named by topic: the air ADR (the section's "ADR-0004, The instrument's air"), the
  output-path ADR (the section had sent the output path's final form to the air ADR; it now
  follows the roadmap's split), the strings ADR and the core ADR on modes driven away from
  their poles.
- **Also.** Q8 notes the roadmap's static anchor for the membrane's in-plane modes; Q6's gate
  adds renders at 44.1 kHz and says the removal does not wait for 96 kHz; the precision study
  you asked about on 2026-12-07 is mentioned as pending where precision is discussed (5.3, Q3).
  (Decided since, on 2026-12-07: the audio path in double; 13.13.)
- **Checked against `milestone/m3` at 86e8d14, and again at 0e3cfa9** (the dampers' cleanup,
  1440b96, changed none of them): DESIGN.md L199, L213, L221-L225, L234, L515,
  L533, L537 and L590; PROGRESS.md's open question 22 and its record of the dampers' warping
  compensation; the code named in sections 2-8 (`modal_bank.hpp`: `kMaxPorts` = 32;
  `cluster.hpp`: `kMaxBankPorts`; `string_modes.hpp`: `max_freq_hz` = 16000, `max_modes` = 96,
  `warp_compensate_port`; `fdn_tail.hpp`: `x[i] += u[i]` and `mic_j = c_j . w`; `fdn_drive.hpp`'s
  4th-order Butterworth; `cb_string.hpp`'s beta effort; `bridge.hpp`'s `radiate`; the other
  identifiers by name). 802c02e's "L222, L224" are L223 and L224 there.

### 13.7 The joint review (2026-12-07)

This ADR, ADR-0003 and the physics roadmap were then reviewed together, each against the
others and against their evidence. Ten issues concerned this ADR (4 major, 6 minor; four
repeat others), and all are fixed. Nothing new was run: the fixes re-read ADR-0003 at 758ee2c,
ADR-0002's answer table and DESIGN.md at `milestone/m3`, the roadmap's revision 5 (now
`artifacts/physics-roadmap/physics-roadmap_v5.md`) and `bridge/cost/out/ticks.txt`.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1, 9 | major; minor (one issue, twice) | The gate's per-form lists differed from ADR-0003 2.1's: no final state; T3 held only to $10^{-9}$, and for A no energy quantity at all; Newton iteration counts and fallbacks with no rule; a compensated-sum reference allowed for B, B' and O, whose flows come from identities | The gate is ADR-0003 2.1's as it stands (its quantities, measure, pass rule and rule for samples whose iteration counts or branches differ), with each form's quantities added on top; T3 compared like the rest; counts reported, not judged, and no more failures or fallbacks; the double-double reference for B, B' and O | 1.2, 2, 5.3, Q3 |
| 2, 7 | major (two issues) | The 0.45 fs cap at 96 kHz credited to your decision while Q5 asks it | 1.1 and section 2 quote the decision as recorded, "up to the top of the audio band", beside DESIGN.md L223's 0.45 fs: the same at 44.1 and 48 kHz, 43.2 kHz at 96 kHz; section 11 gives Q5's own reasons; Q5 still asks it | 1.1, 1.2, 2, 11, Q5 |
| 3, 8 | major; minor | Amendments to ADR-0003 text that no longer exists (section 8's "The working-set row ... stays") or that ADR-0003 makes itself ($H$ and 4.8, under its Q12); ADR-0003 cited at 76c4d61 while quoting its later content | ADR-0003 cited at 758ee2c; this ADR amends no ADR-0003 text: ADR-0003 section 8 already sends L537 to Q7, and $H$ as a plan quantity and 4.8's split are its Q12's, which Q1 makes M3 work | header, 1.5, 7, 8, Q7, 13.5 |
| 4 | minor | The last open item of section 12, and 13.6, described an older roadmap | Closed: the roadmap's revision 5 took this ADR's numbers and names the proposed ADRs by topic | 12, 13.6 |
| 5, 10 | minor (two issues) | 13.6's mapping of "section 15 of ADR-0003" read as pointing into ADR-0003's new section 15; L533's values and L590's "tested in Live" were sent to ADR-0003 Q2 and Q4, both answered | The draft named as never inserted (header, 13.6); L533's values come from A8 (ADR-0003 section 8) with 6.5's and 6.10's numbers as inputs; "tested in Live" keeps its words and is read as ADR-0003 9.2's A9 reads it, without reopening ADR-0003 Q2 or Q4 | header, 1.5, 6.5, 8, risk 5, Q1, Q7, 12, 13.6 |
| 6 | minor | 6.10's tick table took the refactor from two measurements: `factor_host`'s 6.15 ms at 176 rows, the tick refactor's 141-156 ms at 468 | The tick refactor in every column (0.04, 6.1 and 141-156 ms), `factor_host`'s times labelled beside it | 6.10 |

Also brought in line: the per-string typical scene's 3.1-3.6 periods with A or O are labelled
as the host solve's p50 to its mean (6.5, risk 5, Q1). Tests at this revision: `ctest --preset
dev` 332 of 332 passed, `uv run pytest` 535 passed and 2 skipped.

### 13.8 The joint review's second round (2026-12-07)

The three documents were reviewed together again. Nine issues concerned this ADR (1 major, 8
minor; two of them one issue), and all are fixed. Nothing new was run: the fixes re-read
ADR-0003 at daa7bf7 (its 2.1, 1.4 and Q12 as revised in the same round), the roadmap's revisions
5 to 7 (`artifacts/physics-roadmap/`), its `fix-r1/f1_wet_fixedpoint.txt`, `f4_output_path.txt`,
`f6_numbers.txt`, `fix-r2/g4_costs.txt` §1, §4 and §8, `fix-r3/h1_ports.txt` §6 and
`fix-r4/i2_string_cap.py` (with the strings study's key table it reads, for F#2's top kept
mode), and `finish/out/derived.txt` 8.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | major | 5.3 and Q3 adopted ADR-0003 2.1's rule for iterations, which rested on a premise ADR-0003's own data contradict (rounding-level changes moved the contact forces as much, up to about $10^{-10}$ relative over a run, with every iteration count unchanged; this parenthesis reworded in the third round, 13.9) and stopped judging a contact scene's whole run after its first count difference | Aligned with ADR-0003 2.1 as revised: every quantity judged over the whole run on every scene, contact scenes included; samples whose counts or branches differ, the counts and runs restarted from the reference's state reported beside the judgement, not judged; the measurement rule named as ADR-0003's proposal for carrying out your condition, settled with ADR-0003 Q12 | 5.3, Q3 |
| 2 | minor | 5.3 said the final state is compared while the rule then in force stopped judging it after a contact scene's first count difference | Resolved with #1 | 5.3 |
| 3-4 | minor (one issue, twice) | "This ADR amends no ADR-0003 text" held only if ADR-0003 Q12 is accepted; with Q12's other answer neither ADR said who makes the changes per-string ports need there | 1.5, section 7, section 8 and Q1 state the dependency: with ADR-0003 Q12 accepted nothing in ADR-0003 is amended; otherwise approving Q1 amends ADR-0003's notation and its 4.8 as ADR-0003 1.4's last row words them; 1.5's table gains that row | 1.5, 7, 8, Q1 |
| 5 | minor | 3.4 and the open items said nobody asks about the wet stand-in now, while the physics roadmap asks it as its Q2 | 3.4 and the open item say that the roadmap's Q2 asks it now, ahead of the air ADR; it concerns data only, the coupled table's values, so a yes changes those values, not this ADR's structure or questions | 3.4, 12 |
| 6 | minor | 3.4, risk 1 and section 9 quoted the acoustics study's first-pass figures where the roadmap had recomputed them | The roadmap's values, with A7's beside them where they differ: −20 cents in the 2 kHz octave and −241 for the (1,1) mode; radiation 4-8% of each mode's loss below coincidence and $\eta_\text{rad}$ = 0.98 $\eta_\text{board}$ in the 2 kHz octave (f1); 336 cavity modes to 1.5 kHz (f6); the coupled board and cavity 11-21% of a core to 1.5 kHz and 1.7-1.9 (the board's kernels) or 3.1-3.5 cores (the generic one) to 5 kHz (g4 §4); the transfers 8-14% of a core per stereo pair at zero latency or 4.4-5.1% with one partition of latency (f4), and 89-164% from 468 inputs (h1 §6) | 3.4, 9, risk 1 |
| 7 | minor | Section 3 gave the strings' top kept modes as 3.5-7.5 kHz where the 96-mode cap binds, from two sampled keys | 3.5-13.8 kHz on the 22 keys A0-F#2 (the roadmap's i2, on the strings study's key table); the roadmap's Q5(d) named as asking the strings' cap now | 3, 12 |
| 8 | minor | The per-string bandwidth was given for the Level-1 forms' single pass only | L0 first: it streams the weights twice per sample, about 13 MB and 620 GB/s per string, about 5 times what A's kernel moved on 4 participants (about 232 GB/s per key); then the Level-1 forms' one pass, 311 GB/s (116 per key) | 1.4, 4.6, 6.10, risk 5 |
| 9 | minor | The roadmap's revision 5 was cited at the path that has held revision 6 since 04:30 | Revision 5 named as `physics-roadmap_v5.md`; its revisions 6 and 7 (`physics-roadmap_v6.md`, `physics-roadmap.md`, where revision 7 then stood; now `physics-roadmap_pre-r4.md`) keep its numbers | 12, 13.7, appendix |

Also brought in line: 4.6's per-key sentence gives L0 first (the board up to about 40 µs, 1.9
periods, the typical scene 2.3-2.5 periods); 6.3's 96 kHz `radiate` is labelled as Q5's full set,
as ADR-0003 4.9 now labels it; the header cites ADR-0003 at daa7bf7. Tests at this revision:
`ctest --preset dev` 332 of 332 passed, `uv run pytest` 535 passed and 2 skipped.

### 13.9 The joint review's third round (2026-12-07)

The three documents were reviewed together a third time
(`artifacts/m3-parallel/JOINT_REVIEW_R3.json`; its issue numbers below). Eight issues concerned
this ADR (2 major, 6 minor), and all are fixed. Nothing new was measured: the fixes re-read the
physics roadmap's 3.2 and Q2 (its revision 7, now `artifacts/physics-roadmap/physics-roadmap_pre-r4.md`),
`artifacts/physics-roadmap/fix-r2/g4_costs.txt` §1, `revise/out/cost_main_48000.txt`,
`core/include/bdsm/junctions/contact.hpp` at 0e3cfa9 and ADR-0003 at 9234a6c;
`artifacts/m3-parallel/joint-r3/jr3_numbers.txt` derives the rest from the files it names.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 8 | major | 3.4 and risk 1 said the dry stand-in's high modes decay 1.5-2 times too slowly above coincidence and that a wet table shortens them, while pointing to the roadmap's Q2, which withdrew that reading (0.02 is an in-air loss and already includes radiation; above coincidence the stand-in's computed radiation comes from its smeared ribs) and keeps each mode's total in-air loss at 0.02 | 3.4 follows the roadmap: the computed radiation above coincidence (32-50% of each mode's loss) comes from the smeared ribs; measured boards keep about 2% ± 1% in air; adding radiation on top of 0.02 would count it twice. Under the roadmap's Q2 a wet table moves the resonances by their added mass and splits the loss below coincidence for the audit; it changes no high mode's decay. The 1.5-2 times is named as the withdrawn double-counting reading | 3.4, risk 1 |
| 9 | major | The double-double reference said nothing of the contact law (ADR-0003's issue 9: with libm's double `pow` and a series sized for double, its contact forces would not be higher precision) | 5.3 and Q3 say what ADR-0003 2.1 and 7.3 now say: every function evaluated per sample runs in double-double, the contact law included, and ADR-0003's P1 measures the reference's own error on the contact scenes before the first gate | 5.3, Q3 |
| 1 | minor | The mics' trailing participant was sized on the Kirchhoff count only; with Mindlin's count `radiate` takes about 22.4 µs at 48 kHz, more than a period | 6.3 labels its sizes "on the Kirchhoff count" and adds the Mindlin case: at 48 kHz two trailing participants, one per mic, or ADR-0003 Q8(b)'s partial sums; at 96 kHz Q8(b)'s partial sums (about 22.4-84 µs against 10.42 µs). Q2's cost gives `radiate` too | 6.3, Q2 |
| 2 | minor | The strings' kept top modes came from sampled keys (15.0-15.7 kHz for MIDI 45-96) | On every key of the strings study's table: 3.5-13.8 kHz on A0-F#2, 12.0-16.0 kHz from G2 up, 13.8-16.0 kHz for MIDI 45-96 (`jr3_numbers.txt` §1); the deficits at the top modes 24-32% at 48 kHz for MIDI 45-96 (28-36% at 44.1 kHz, 7-9% at 96 kHz), 19-32% from G2 up. Section 11's 6-36% already held | 3, 4.2, risk 7, Q9 |
| 6 | minor | 1.4 gave medians and an S1-based estimate unlabelled, where 6.10 and the other documents quote minima and ADR-0003's S2 model | 1.4's board row is labelled medians, with 6.2's minima beside it; its typical-scene row is labelled S1, with ADR-0003's S2 range beside it; 5.3's and Q3's 32-row board figures are labelled medians | 1.4, 5.3, Q3 |
| 10 | minor | 13.8 row 1 repeated "tolerance-sized", which ADR-0003's whole-run data do not show | The row says what the data show: up to about $10^{-10}$ relative over a run, as much with every count unchanged | 13.8 |
| 12 | minor | Q3's 96 kHz cost and 1.4's last bullet gave the 6898-mode figures without saying they are Q5's full set | Both say "with every mode to 0.45 fs (Q5; 6898 modes)"; Q3 adds the alternative, `radiate` at about 8.3 µs with the cap near the top of the audio band, one participant | 1.4, Q3 |
| 13 | minor | 1.2 and 1.3 left out that Q8 brings the core ADR into M3 first, and that Q2 with Q5 needs a 96 kHz Mindlin table beyond this machine | 1.2 and 1.3's Q8 row say that approving Q8 brings the core ADR's static anchor into M3 first, for its own approval; 1.2's modes bullet says the 96 kHz Mindlin table (34 763 modes, 75-109 GB dense) needs a solver not yet built, Craig-Bampton on the glue line, or a larger machine (6.8) | 1.2, 1.3 |

Also in this revision, beyond the review's issues:

- **Bandwidth.** 6.10's "Bandwidth bound", 5.2's "bandwidth-bound regime", 6.6's "bound by the L2
  bandwidth", 1.4, 4.6 and risk 5 set real time's needs against what the kernels moved. The
  precision study's last check measured what one cluster's L2 delivers to this harness's 4
  participants, 262-272 GB/s (`artifacts/precision/check2/out/l2bw.txt`; its
  `FINAL_CHECK.json`, issue 2): A moved 121-129 GB/s per string, about half of it, and at 32
  rows 134-169 GB/s, its time per mode falling as the count grows. So at 48 kHz on one cluster
  the kernel is not bound by bandwidth; bandwidth binds beyond one cluster's L2 (the 8700-mode
  proxy, and in double also 96 kHz), and L0's second pass is where it could bind first. Those
  places now say so; L0's estimate of up to about twice A's time stands, as an estimate that
  allows its second pass as much time as A's whole pass.
- **Precision.** The precision study has reported (`artifacts/precision/precision-report.md`)
  and recommends a double audio path; your decision is pending. 1.1, 5.3, 6.10 and Q3 say so;
  1.4 says once what double would multiply this ADR's float costs by, measured on A's kernel
  only (L0 was not timed in double), with pointers from section 6 and risks 5 and 9. (Decided
  since, on 2026-12-07: the audio path in double; 13.13.)
- **The round's note.** The header's Reviews bullet and this section's introduction now name
  13.8 and 13.9.
- ADR-0003 is cited at 9234a6c, and the roadmap as revision 8 (then `physics-roadmap.md`, now
  `physics-roadmap_v8.md`), whose revision 7 is `physics-roadmap_pre-r4.md`.

Tests at this revision: `ctest --preset dev` 332 of 332 passed, `uv run pytest` 535 passed and
2 skipped.

### 13.10 The joint review's fourth round (2026-12-07)

The three documents were reviewed together a fourth time, after the roadmap's revision 9 had
added the three methods you approved that day (`artifacts/m3-parallel/JOINT_REVIEW_R4.json`;
its issue numbers below). Four issues concerned this ADR (all minor; two of them one issue),
and all are fixed. Nothing new was measured: the fixes re-read the precision study's
`cost/board/out/memory_fd.txt` (the working set in float and double) and
`fix1/out/board/board_tables.txt`, and compare the roadmap's revisions 8 and 9
(`physics-roadmap_v8.md`, `physics-roadmap_v9.md`) in the sections this ADR quotes.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 4, 7 | minor (one issue, twice) | Section 12's closed item, 13.9 and the appendix still called `physics-roadmap.md` the roadmap's revision 8; it has held revision 9 since 06:40, and revision 8 is `physics-roadmap_v8.md` | Revisions 6 to 10 cited as `physics-roadmap_v6.md`, `physics-roadmap_pre-r4.md`, `physics-roadmap_v8.md`, `physics-roadmap_v9.md` and `physics-roadmap.md` (revision 10 is the roadmap's fixes for this round); revisions 9 and 10 changed no number this ADR quotes (its 3.2, 4.1, 7, 8.8, 13, Q2 and Q5(d)); 13.8 and 13.9 say where their revisions then stood | 12, 13.8, 13.9, appendix |
| 8 | minor | The double factors for the per-string board left out that in double the whole per-string working set at 48 kHz, about 16.0-16.5 MiB, sits at one cluster's 16 MiB L2, while 2.05-2.13 and "not bound by bandwidth" were measured on the kernel alone; on 8 participants they gave the float-sized port's 1.59-1.62 only | 1.4, 6.7, 6.10, section 7 and risks 5 and 9 state the double working set (the board 12.9, the host 1.7, the strings 1.5 MiB; `memory_fd.txt`), label the factors and the bandwidth finding as the kernel's, and say the whole double scene may cost up to the beyond-L2 3.0-3.3 times on one cluster, unmeasured (section 12's open items, for ADR-0003 P1); 1.59-1.89 on 8 participants by sub-block sizing, neither tuned; L0's 95-99 µs of L2 traffic holds only if the weights stay in L2 | 1.4, 6.7, 6.10, 7, risks 5 and 9, 12 |
| 12 | minor | 6.6's corrected sentence, "not bound by the L2's bandwidth, as ADR-0003 6.1 found the strings' to be", read as if the strings' kernel were not bound either | "but, unlike the strings' kernel, which ADR-0003 6.1 found bound by the L2's bandwidth, the board's is not" | 6.6 |

Also brought in line: the header cites ADR-0003 at 63f85a2 (its fourth round's fixes, c0196cc,
and a wording fix in its appendix), whose requirement 9 now keeps a morph's parametric work
possible (the roadmap's 8.7); nothing here depends on it. Tests at this revision: `ctest
--preset dev` 332 of 332 passed, `uv run pytest` 535 passed and 2 skipped.

### 13.11 The fourth round's fixes, checked again (2026-12-07)

A second check read the fourth round's fixes in this ADR, ADR-0003, the physics roadmap and the
precision report. It raised seven issues (1 major, 6 minor; numbered below in the order it gave
them; no file holds them, and the roadmap's section 13 records them all). Two concern this ADR,
both minor, and both are fixed. Nothing new was measured: the fixes re-read ADR-0003 2.1 and
7.3 (the gate's references), `bridge/cost/out/memory.txt`, `finish/out/derived.txt` 3. and 8.,
`artifacts/precision/cost/board/out/memory_fd.txt` and
`artifacts/precision/fix1/out/board/board_tables.txt`, and `hw.perflevel0.l2cachesize`.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 3 | minor | 5.3's Precision paragraph and Q3's "Why it matters" said that in a double build every form's gate runs against the double-double reference, though 5.3 itself, ADR-0003 2.1 and 7.3, and your recorded condition let compensated sums stand in for A, whose change only re-associates sums | "Against the double-double reference, or compensated sums for A, whose change only re-associates sums (ADR-0003 2.1, 7.3)" in both places; B, B' and O keep the double-double build | 5.3, 12 (Q3) |
| 4 | minor | Working sets and the L2 were given in MB and in MiB, one unit here (the evidence files count "MB = 2^20 bytes"), while the weights and bandwidths are decimal MB; and "up to 16.5 MiB with the bridge's table (the board 12.9 MiB, the host 1.7, the strings 1.5)" summed to 16.1 | A units bullet after the machine line. Every working set, the host matrix (1.67 MiB at 468 rows, which 6.10 gave as 1.75 MB) and the L2 in MiB (header, 6.7, 6.10, 7, risk 9, Q1, Q2, Q5, Q7), no size changed; the weights, the bytes streamed per sample or per pass, stored tables and bandwidths stay decimal. The board in double: 12.9 MiB bare and 13.3 MiB with bound A's table (`memory_fd.txt`) | header, 1.4, 6.7, 6.10, 7, risk 9, 12 |

Also brought in line: the header cites ADR-0003 at 1909734 (its fixes for the same check:
requirement 9 leaves the morph's state convention to the roadmap's Q16(b), and requirement 7
gives the working sets in MiB), and section 12's closed item cites the roadmap's revision 11
(then `physics-roadmap.md`, now `physics-roadmap_v11.md`; revision 10 is
`physics-roadmap_v10.md`), which changed no number this ADR quotes. Tests at this revision:
`ctest --preset dev` 332 of 332 passed, `uv run pytest` 535 passed and 2 skipped.

### 13.12 The fourth round's fixes, checked a third time (2026-12-07)

A third check read the fixes again: the physics roadmap's revision 11, this ADR at 3d50085,
ADR-0003 and the precision report. It raised five issues (all minor; numbered below in the
order it gave them; no file holds them, and the roadmap's section 13 records them all). One
concerns this ADR, and it is fixed. Nothing new was measured: the fix re-reads
`artifacts/m3-parallel/simd/results/padding.txt`, `bridge/cost/py/memory.py` and
`artifacts/precision/cost/board/src/memory_fd.py`,
`artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §3 and `hw.perflevel0.l1dcachesize`.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 2 | minor (every document's) | The units bullet put each part of a working set in MiB, yet "KB" meant two units: the strings' 765 KB is 765 KiB (19,584 slots × 40 bytes = 783,360 bytes; the memory models count 765 × 1,024 bytes, 0.75 MiB) and the L1's 128 KB is 131,072 bytes, while 6.7's first table, labelled decimal, gives 580 and 632 KB two lines before "the strings' 765 KB", and 6.2's shares, 110 and 158 KB, are decimal beside a binary L1 (`jr3_numbers.txt` §3 gives the second as 154 KiB) | The units bullet: binary sizes in KiB and MiB, KB, MB and GB decimal; the strings' stream, a participant's share and the L1 in KiB, the weights (3's table), the bytes streamed (6.7's first table) and copied (7) in decimal KB. 6.2: each participant's weights about 107 KiB, a quarter of 3's 439 KB, and its whole share about 154 KiB, against a 128 KiB L1; 6.6: about 416 KiB each at 9,265 modes (`jr3_numbers.txt` §3), where it said "about 420 KB"; 6.4, 6.7, 6.10 and Q7: the strings' 765 KiB. No size changed | header, 6.2, 6.4, 6.6, 6.7, 6.10, 12 (Q7) |

Also brought in line: the header cites ADR-0003 at 4301e46 (its fixes for the same check: the
same units, and its 15.1's account of which roadmap revisions re-cited it), and section 12's
closed item cites the roadmap's revision 12 (then `physics-roadmap.md`, now
`physics-roadmap_pre-accept.md`; revision 11 is `physics-roadmap_v11.md`), which changed no
number this ADR quotes; the appendix's rows for
13.10 and 13.11 point to `physics-roadmap_v10.md` and `physics-roadmap_v11.md`, where revisions
10 and 11 now are. Tests at this revision:
`ctest --preset dev` 332 of 332 passed, `uv run pytest` 535 passed and 2 skipped.

### 13.13 The acceptance (2026-12-07)

On 2026-12-07 you approved this ADR, "approve adr-0004": Q1-Q10 as recommended (section 12).
`milestone/m3` was merged in at 2b95c0a, with no conflict, since this branch had changed only
this file: ADR-0003 accepted with its DESIGN.md text, the precision decision of PROGRESS.md open
question 23 and the dampers' cleanup came in, and from 0e3cfa9 to 2b95c0a nothing but CLAUDE.md,
DESIGN.md, PROGRESS.md and ADR-0003 changed, so every identifier cited holds. Nothing new was
run or measured, and no number changed. This revision (the places named as they stand after
its two checks, 13.14 and 13.15):

- records the acceptance and the ten answers, with your words and the date (header, 1.1, 1.2,
  1.3, section 12 with each question's answer), and drops the pending and conditional wording
  they settle (1.1, 1.5, 2, 3.1-3.3, 4.2, 4.6, 5.1, 5.3, 6, 6.5, 6.10, 7, 8, risks 1, 3 and 5,
  section 11 and the open items; 13.6 and 13.9, records of earlier rounds, gain a note that the
  precision decision has since been made). It also dropped that wording from the bodies of Q1,
  Q3, Q8 and Q10, though section 12 says each question keeps its text as asked; its check put
  those bodies back as you approved them, and section 12's answers carry what the rewording
  said (13.14);
- records the precision decision, "the whole path in double", as decided: the float-measured
  costs scale by the precision report's and ADR-0003 section 3's factors until P1 re-measures
  them in double, and the gate's reference for double results is the double-double build, or
  compensated sums for a change that only re-associates sums, as ADR-0003 2.1 says (header,
  1.1, 1.4, 2, 5.3, 6, 6.10, risk 5, section 12, Q3's answer);
- names the core ADR, whose static anchor Q8's glue line waits for, as ADR-0005, drafted on
  branch `adr/0005` (proposed) and needing your approval of its own (header, the paragraph
  after it, 1.1-1.3, 3.2, 4.2, section 12: its table, Q8's answer and its item waiting for
  you);
- cites ADR-0003 as accepted, at 2b95c0a, its sections as merged (header); 1.5's row for the
  "amend later" route lapses, ADR-0003 Q12 being accepted (1.5, 7, 8, section 12's table, Q1's
  answer);
- cites the physics roadmap's revision 12 at `physics-roadmap_pre-accept.md` and its revision
  13, which records the two acceptances, the precision decision and ADR-0005's draft and
  changes no number this ADR quotes, at `physics-roadmap.md` (section 12, 13.11, 13.12,
  appendix);
- applies section 12's DESIGN.md text in the same commit, on top of ADR-0003's: L221-L223,
  L515, L537 and the M3 row, L591 at 2b95c0a, composed with ADR-0003's scope and T21; L224
  already read as section 12 words it (section 12 says how each target was checked).

Tests on the merged tree: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

### 13.14 The acceptance checked (2026-12-07)

A check of the acceptance (5e69bff) against the ADR you approved (4370dc1), `milestone/m3` at
2b95c0a, PROGRESS.md and the physics roadmap raised two issues (both minor); both are fixed
here. Nothing new was measured, and no number changed. Section 12's DESIGN.md text, with Q7's, applied to DESIGN.md
at 2b95c0a gives 5e69bff's DESIGN.md exactly (744 lines; only L221-L223, L515, L537 and L591
differ from 2b95c0a's), so the text you approved went in word for word; DESIGN.md is
unchanged here.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The acceptance reworded the bodies of four questions you had approved, though section 12's introduction says each question keeps its text as asked, with its answer added, and 1.3 that section 12 records each answer beside the question as asked. Q1's "What it needs in ADR-0003" had its two routes on ADR-0003 Q12 ("If you accept ADR-0003 Q12, ..."; "If you answer ADR-0003 Q12 ...") replaced by the outcome ("you accepted it on 2026-12-07, so approving Q1 amended no ADR-0003 text"); Q3's measurement rule, "ADR-0003's proposal ..., settled with ADR-0003 Q12", became "ADR-0003's rule ..., settled when you accepted ADR-0003 Q12", and its "your decision is pending ... double multiplies the costs below as 1.4 says" became the decision, with the costs scaling until P1 re-measures them; Q8's "If Q8 brings them into M3, that ADR comes first" became "Q8 brings them into M3, so that ADR comes first: it is now drafted as ADR-0005"; Q10's "proposed core ADR" and "if you decline it, ... move" became "core ADR, now drafted as ADR-0005 (proposed)" and "declined, ... would have moved". 13.13 listed Q1, Q3, Q8 and Q10 among the places it changed, so the ADR contradicted itself, and the wording you approved stood only at 4370dc1. No decision's substance changed | Each question's text put back word for word as at 4370dc1, with only its answer added. The answers carry what the rewording said: Q1's now says that, with ADR-0003 Q12 accepted, approving Q1 amended no ADR-0003 text and the "amend later" route no longer applies (1.5); Q3's that the gate's measurement rule and the audio path's precision were settled the same day, Q3's costs scaling as 1.4 says until P1 re-measures them in double; Q8's answer, section 12's table and its item waiting for you already named ADR-0005, and Q10's answer settles its "if you decline it". The header and section 12's paragraph on the precision decision now name Q3's answer; 13.13 records the rewording and its reversal and names the answers in its lists | header, 12 (Q1, Q3, Q8, Q10, the paragraph after the table), 13.13 |
| 2 | minor | 13.13 listed the places where the acceptance dropped pending wording as "... risks 1 and 5, ...", but the acceptance changed risk 3 too: "The membrane's in-plane modes would add about 3400 more at 48 kHz (estimate; Q8)" became "The membrane's in-plane modes, which Q8 brings in, add about 3400 more at 48 kHz (an estimate)" | "risks 1, 3 and 5". The acceptance's commit message has the same omission and stays as written | 13.13 |

The physics roadmap's revision 13 reads this ADR at 5e69bff; it quotes none of the text this
check changed, and every section, question and risk number it cites is the same here, so it
holds as written. PROGRESS.md's entry for this ADR records the check.

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed and
2 skipped.

### 13.15 The acceptance checked again (2026-12-07)

A second check read the first check's fixes (ae02e27) against the ADR you approved (4370dc1),
`milestone/m3` at 2b95c0a, PROGRESS.md and the physics roadmap. It raised three issues (all
minor; numbered below in the order it gave them); all three are fixed here. It confirmed the
rest: each question's body is as at 4370dc1 with only its answer added; section 12's DESIGN.md
text with Q7's, applied to 2b95c0a's file, gives the amended file exactly; and every row of 1.5
is applied, already in place (L224) or lapsed (the "amend later" route). Nothing new was
measured; the only number changed is 13.14's count of DESIGN.md's lines. DESIGN.md is
unchanged here.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | Q3's answer said "so the costs below, measured in float, scale as 1.4 says", but the answer is Q3's last bullet: Q3's costs are in its two "Cost at ..." bullets, above it, and the text below it is Q4, whose only durations are plan-time ones, timed in double. The phrase came from the acceptance's rewording of Q3's "Why it matters" bullet (5e69bff), where the costs did come next (the body as you approved it says "below" there, correctly); 13.14's fix moved it into the answer without changing its direction, and 13.14's table repeated it ("the costs below scaling as 1.4 says") | Q3's answer: "so this question's costs, measured in float, scale as 1.4 says until ADR-0003's P1 re-measures them in double"; 13.14's table, row 1: "Q3's costs scaling as 1.4 says". Q3's body keeps its "below" | 12 (Q3's answer), 13.14 |
| 2 | minor | 13.14 and the appendix's §13.14 row said DESIGN.md has 745 lines. It has 744 at 2b95c0a, 5e69bff and ae02e27 (`wc -l` and awk's NR; the file ends with a newline); 745 is what splitting the file on newlines gives, since that counts the empty string after the last one. The comparison itself holds | "744 lines" in both places. ae02e27's commit message gives the same 745 and stays as written | 13.14, appendix |
| 3 | minor | Section 12's closed item said the roadmap's "revision 13 only records the acceptance of ADR-0003 and of this ADR, and ADR-0005's draft". Revision 13 also records the precision decision: its own note names three decisions (ADR-0003 accepted, this ADR approved and "the whole path in double"), and it adds that one to its header (the revision note, the list of decisions, the caveats), its 8.6, its risk 15 and its section 12. Revision 12 (`physics-roadmap_pre-accept.md`) never says "the whole path in double" and still has the precision study's recommendation waiting for your decision. This ADR treats the decision apart from ADR-0003's acceptance (header, 13.13). 13.13's bullet on the roadmap, "which records the two acceptances and ADR-0005's draft", left it out too | Section 12: "revision 13 only records the acceptance of ADR-0003 and of this ADR, the precision decision, and ADR-0005's draft"; 13.13: "which records the two acceptances, the precision decision and ADR-0005's draft" | 12 (the closed item), 13.13 |

Also brought in line: the header (its status and its reviews bullet) and section 13's
introduction name this check, 13.13 names both checks as the ones its places stand after, and
the appendix has a row for it.

The physics roadmap quotes none of the text this check changed (no "costs below", no count of
DESIGN.md's lines, no account of what this ADR says its revision 13 records), and every
section, question and risk number it cites is the same here, so it holds as written and is
unchanged. PROGRESS.md's entry for this ADR records the check.

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed and
2 skipped.

---

## Appendix: evidence by section

Paths relative to `artifacts/m3-parallel/full-board/`. C++ ran against scratch exports
(`study/src/build_core.sh`; `revise/src/build.sh` with `revise/src/apply_hook.py`'s study hook;
`bridge/physics/src/build_mk.sh`; `bridge/cost/src/build.sh`) with Apple clang 21,
`-O3 -DNDEBUG -ffp-contract=off`; `fix3/src/build_mk_sc.sh` builds `fix3/src/mk_sc.cpp` against
the physics study's export and library with its flags. Python ran with the repository's `.venv`;
`finish/py/derive.py` with `python3 -I`; `fix2/py/*` and `fix3/py/*` with the `.venv`'s python
`-I`, importing the physics study's scripts unchanged. The study's raw renders and admittance
arrays, the bridge study's mode tables and raw renders, `fix2/`'s 1.25x Mindlin table and C8
re-renders and `fix3/`'s compensated C8 renders are large and stayed in their scratch copies
(`revise/INDEX.txt`, `bridge/physics/INDEX.txt`, `fix2/INDEX.txt` and `fix3/INDEX.txt` name
them); the run scripts regenerate them. `check4/py/*` ran as each script's header says
(`python -I`, with numpy); `adr0004/py/derive_adr0004.py` runs as `python3 -I` from the
repository root and reads only the files named in its header (`adr0004/INDEX.txt`). The evidence
is gitignored, so it exists only on the machine that ran it; the harnesses that tests and
benchmarks will reuse (the exact coupled prediction `fix3/py/dcmodel.py`, the bias-corrected
board-loss analysis of Q6's gate, the kernels' double twins) move into `tools/` and `tests/`
when their steps are built.

| Part | Files |
| --- | --- |
| §1, §3 | `study/py/modes.py`, `study/out/modes_summary.json`, `check/out/counts.txt`; `revise/py/mindlin_rev.py`, `revise/out/mindlin_rev.txt`, `.json`; `check2/py/mcount.py`, `check2/out/mindlin_count_independent.txt`; `revise/py/residual.py`, `revise/out/residual.txt`, `.json`; `check2/py/resid_share.py`, `check2/out/residual_share_2x_basis.txt`, `fix2/out/residual_share_rerun.txt`; `finish/out/derived.txt` (3., 4.); `fix2/py/derive2.py`, `fix2/out/derived2.txt` (1., 2., 5.); `artifacts/physics-roadmap/acoustics/a1_board_air.txt`, `a2_mutual.txt`, `RESEARCH_RESULT.json`; `artifacts/physics-roadmap/fix-r1/f1_wet_fixedpoint.txt` (3.4's wet values, each mode at its own wet frequency); `artifacts/physics-roadmap/fix-r4/i2_string_cap.py`, `.txt` and the strings study's key table it reads (`artifacts/physics-roadmap/strings/scripts/piano_keys.py`: the 22 keys where the 96-mode cap binds, their top kept modes); Wood Handbook FPL-GTR-282, ch. 5 (https://research.fs.usda.gov/download/treesearch/62244.pdf); https://ar5iv.arxiv.org/html/1212.2323, https://ar5iv.arxiv.org/html/1305.3057; `check4/out/derived4.txt` (4.); `fix3/out/discrete_coupling.txt`, `adr0004/out/derived_adr0004.txt` (3.) |
| 4.1-4.2 | `study/src/fb.cpp` (`admit`), `study/py/admit.py`, `point.py`, `lowband.py`; `study/out/admit/admit_table.txt`, `study/out/point_vs_segment.json`, `study/out/lowband_line_vs_point.json`; `check/out/admit_check.json`, `t60_rerun.txt`; `check3/out/warp_offres.txt`, `string_alone.txt`; the strings' side: `core/include/bdsm/resonators/cb_string.hpp`, `string_modes.hpp`, `mode_design.hpp` (read at milestone/m3), `fix3/py/dcmodel.py`, `discrete_coupling.py`, `boardloss_all.py`, `string_comp_schur.py`, `fix3/src/mk_sc.cpp`, `build_mk_sc.sh`; `fix3/out/discrete_coupling.txt`, `.json`, `boardloss_all.txt`, `.json`, `string_comp_schur.txt`, `gate.txt`; `adr0004/py/derive_adr0004.py`, `adr0004/out/derived_adr0004.txt` (2.: the board's warping at 44.1, 48 and 96 kHz, from `study/out/admit/admit_summary.json` and `study/out/keys/treble_table_44_96.txt`, `treble_table_48000.txt`); `check4/out/derived4.txt` (1.), `schur_cap.txt`; `core/include/bdsm/resonators/string_modes.hpp` (`warp_compensate_port`, `max_freq_hz`, `max_modes`) and `core/include/bdsm/assemblies/bridge.hpp` (`radiate`), read at 86e8d14 and 0e3cfa9 |
| 4.3 | `study/src/fb.cpp` (`key`); `revise/py/treble_rev.py`; `revise/out/treble_rev.txt`, `.json`; `check/out/treble_reference.txt`, `horizontal.txt` |
| 4.4 | `revise/py/fdn_parts.py`, `fdn_first_ms.py`, `nearfield_rev.py`; `revise/src/rev.cpp` (`nftable`); `revise/out/fdn_parts.txt`, `.json`, `fdn_first_ms.txt`, `nearfield_rev.txt`, `.json`, `nftable_48000.txt`; `check/out/mic_fdn_direct_tap.txt`; `fix2/py/fdn_phase.py`, `fix2/out/fdn_phase.txt`, `.json`, `derived2.txt` (10.); `artifacts/physics-roadmap/acoustics/a6_mic_transfer.txt`; the study's WAVs and PNGs |
| 4.5 | `study/out/audit_t3.txt`; `revise/src/rev.cpp` (`audit`), `revise/src/run_audits.sh`; `revise/out/audit_t3_twins.txt` |
| 4.6 | `bridge/physics/` (`INDEX.txt`; `py/bp_model.py`, `coupled.py`, `infinite.py`, `composite.py`, `coherence.py`, `key_coherence.py`, `t60.py`; `src/mk.cpp`; `out/test_model.txt`, `timoshenko_vs_euler.txt`, `coupled_modes_stats.txt`, `conv_*.txt`, `summary_admit_K2.txt`, `.json`, `at_partials.txt`, `impedance_magnitude.txt`, `infinite.txt`, `variants_infinite.txt`, `composite.txt`, `bass_keys.txt`, `coherence_K2.txt`, `key_coherence.txt`, `unison_per_key_vs_string.txt`, `renders_K2.txt`, `.json`, `headline.txt`, `headline_refA.txt`, `mindlin_*.txt`, figures; `wav/`); `check/out/bridge_beam.txt`; `check2/py/partial_composite.py`, `check2/out/partial_composite_conductance.txt`; `finish/out/derived.txt` (1., 2., 8., 9.; 1. and 9. superseded by `fix2/`); `fix2/` (`py/partial_composite2.py`, `ratios_refA.py`, `c8n3.py`, `own_pred_bands.py`, `own_pred_unwarped.py`, `headline_unc.py`, `tables_unc.py`, `derive2.py`; `out/partial_composite2.txt`, `ratios_refA.txt`, `mindlin_conv125.txt`, `mindlin_summary125.txt`, `c8n3.txt`, `own_pred_bands.txt`, `own_pred_unwarped.txt`, `headline_unc.txt`, `tables_unc.txt`, `derived2.txt`; most with a `.json` beside them); `check3/` (`py/boardloss_48_96.py`, `derive3.py`, `mcount96.py`; `out/boardloss_48_96.txt`, `derived3.txt`, `mcount96.txt`); `fix3/` (`py/boardloss_all.py`, `gate.py`, `fit_bias.py`, `headline_warp.py`, `unison3_unc.py`, `mindlin_unc.py`; `out/boardloss_all.txt`, `.json`, `gate.txt`, `fit_bias.txt`, `headline_warp.txt`, `unison_per_key_vs_string_unc.txt`, `mindlin_unc.txt`); Wood Handbook Tables 5-1 and 5-3a (the check's text scan, `check2/py/pdftext.py`); measured impedances: https://www.speech.kth.se/music/5_lectures/wogram/inputimp.html, https://ar5iv.arxiv.org/html/1210.5688, https://ar5iv.arxiv.org/html/1305.3057, https://ar5iv.arxiv.org/html/1212.2323, https://perso.ensta.fr/~cotte/files/Chaigne_Cotte_al_jasa133_2013%20piano%20soundboard.pdf; `check4/` (`py/derive4.py`, `bias_bw.py`, `gate_bw.py`, `unison_levels.py`, `unison_levels2.py`; `out/derived4.txt`, `bias_bw.txt`, `gate_bw.txt`, `unison_levels.txt`, `unison_levels2.txt`) |
| §5 | `revise/src/kern.hpp`, `rev.cpp` (`equiv`, `closed`), `apply_hook.py`; `revise/out/equiv_48000.txt`, `closed_key_48000.txt`, `closed_wired_48000.txt`; `bridge/cost/src/bc_board.cpp`, `onepass.hpp`, `py/identity_check.py`; `bridge/cost/out/identity_check.txt`, `raw/checks/thread_invariance.txt`, `equiv_O_vs_A.txt`, `tables.txt`; `check3/out/derived3.txt` (4.); L0 at 176 and 468 rows: `adr0004/out/derived_adr0004.txt` (1.) |
| §6 | `study/out/cost/engine_48000.txt`, `engine_44_96.txt`, `check/cost/engine_48000.txt`; `revise/src/rev.cpp` (`cost`, `radiate`, `resid`, `gen`), `run_cost.sh`, `run_rest.sh`; `revise/out/cost_main_48000.txt`, `cost_stream_48000.txt`, `cost_44100.txt`, `cost_96000.txt`, `cost_mindlin_*.txt`, `radiate.txt`, `resid.txt`, `gen.txt`; `bridge/cost/src/bc_host.cpp`, `py/memory.py`, `scenes.py`, `ticks.py`; `bridge/cost/out/tables.txt`, `ticks.txt`, `memory.txt`, `scenes.txt`, `raw/`; `finish/out/derived.txt` (3., 5.-8., 10.); `fix2/out/derived2.txt` (6.-9.); `fix2/INDEX.txt` (the 1.25x Mindlin run); `check3/out/derived3.txt` (3., 4.), `mcount96.txt`; `bridge/physics/py/bp_model.py` (the generator's quadrature, for 6.8's rank bound); L0's rows and scenes at 176 and 468 rows and the Mindlin-count scenes: `adr0004/out/derived_adr0004.txt` (1.); the Level-1 forms' traffic on 4 and 8 participants: `artifacts/physics-roadmap/review-adversarial-r4/r4_checks.txt` (S5) |
| §7 | the files of §5 and §6; `bridge/cost/out/raw/checks/host_bit_identity.txt`, `ticks.txt` |
| §9 | `artifacts/physics-roadmap/acoustics/a4_cavity.txt`, `a5_lid_floor_geometry.txt`, `a7_costs_room.txt` (the first estimates), `RESEARCH_RESULT.json`; the roadmap's recomputations: `artifacts/physics-roadmap/fix-r1/f6_numbers.txt` §1 (the cavity's modes), `fix-r2/g4_costs.txt` §1, §4 and §8 (the coupled board and cavity, the per-path weights), `fix-r1/f4_output_path.txt` §1 (the transfers at 40 inputs), `fix-r3/h1_ports.txt` §6 (at 468 inputs) |
| §12 | the files of §§3-7; for Q6 `fix3/out/gate.txt`, `fit_bias.txt`, `check4/out/bias_bw.txt`, `gate_bw.txt`; for Q9 `fix3/out/boardloss_all.txt`, `gate.txt`, `string_comp_schur.txt`, `check4/out/schur_cap.txt`, `derived4.txt` (3.); for Q5 `check4/out/derived4.txt` (3., 4.); for Q10 `adr0004/out/derived_adr0004.txt` (2.); `check4/FINAL_CHECK.json` for section 13.4; the physics roadmap for the closed item on it (revision 5, `artifacts/physics-roadmap/physics-roadmap_v5.md`: its 4.1, 7, 8.8 and 13, `fix-r4/i1_scenes.txt`; revisions 6 to 13, `physics-roadmap_v6.md`, `physics-roadmap_pre-r4.md`, `physics-roadmap_v8.md`, `physics-roadmap_v9.md`, `physics-roadmap_v10.md`, `physics-roadmap_v11.md`, `physics-roadmap_pre-accept.md` and `physics-roadmap.md`), and its Q2 and Q5(d) for 3.4's and section 3's open items; DESIGN.md L199, L213, L221-L225, L515, L537, L590 and PROGRESS.md (open question 22; the dampers' warping compensation) read at 86e8d14 and 0e3cfa9, and DESIGN.md again at 2b95c0a (L590 there L591) |
| §13.7 | ADR-0003 at 758ee2c (2.1, 7.3, 8, 9.2, 1.4 and 15.4); ADR-0002's answer table (Q6) and DESIGN.md L223 at `milestone/m3`; `bridge/cost/out/ticks.txt` (the tick refactor and `factor_host`); the physics roadmap's revision 5 (now `physics-roadmap_v5.md`) |
| §13.8 | ADR-0003 at daa7bf7 (2.1, 1.4, Q12 and 15.4); the physics roadmap's revisions 5 to 7 and the files of §§3 and 9 above; `finish/out/derived.txt` (8.); `artifacts/physics-roadmap/review-adversarial-r4/r4_checks.txt` (S5) |
| §13.9 | `artifacts/m3-parallel/JOINT_REVIEW_R3.json`; `artifacts/m3-parallel/joint-r3/INDEX.txt`, `jr3_numbers.py`, `jr3_numbers.txt` (§1 the strings' top kept modes on every key; §2 `radiate` at Mindlin's counts; §3 the board kernel's traffic against one cluster's L2); `artifacts/physics-roadmap/strings/scripts/piano_keys.py` (the key table); `artifacts/physics-roadmap/physics-roadmap_pre-r4.md` (revision 7: 3.2 and Q2, the wet stand-in's loss); `artifacts/physics-roadmap/fix-r2/g4_costs.txt` §1; `artifacts/precision/precision-report.md` (1, 2.3, 3 and 5), `artifacts/precision/FINAL_CHECK.json` (issues 1 and 2), `artifacts/precision/check2/out/l2bw.txt`, `check2/out/board/board_tables.txt`; `bridge/cost/out/memory.txt`, `tables.txt`; `revise/out/cost_main_48000.txt`, `cost_mindlin_*.txt`; `core/include/bdsm/junctions/contact.hpp` at 0e3cfa9 (`elastic()`); ADR-0003 at 9234a6c (2.1, 3, 7.3) |
| §13.10 | `artifacts/m3-parallel/JOINT_REVIEW_R4.json`; `artifacts/precision/cost/board/out/memory_fd.txt` (the per-sample working set in float and double: per string 16.04 MiB on the bare stand-in and 16.45 with bound A's table, both marked over one cluster's L2), `artifacts/precision/fix1/out/board/board_tables.txt` (A in double on 4 and 8 participants by sub-block sizing; `board_runs_stream.txt`, with the string-like stream); `bridge/cost/out/memory.txt` (the host matrix, 1.67 MiB, double in both builds); `artifacts/physics-roadmap/physics-roadmap_v8.md` against `physics-roadmap_v9.md` and `physics-roadmap_v10.md` (revision 10; 3.2, 4.1, 7, 8.8, 13, Q2, Q5(d)); ADR-0003 at 63f85a2 (6.1, 6.7; its requirement 9) |
| §13.11 | ADR-0003 2.1 and 7.3 at 1909734 (the gate's references: compensated sums for a change that only re-associates sums); `bridge/cost/out/memory.txt` and `finish/out/derived.txt` 3. ("MB = 2^20 bytes"; the host matrix 1.67 MiB at 468 rows) and 8. (the weights, decimal); `artifacts/precision/cost/board/out/memory_fd.txt` ("MB = 2^20 bytes"; per string at 48 kHz the double board 12.88 MiB bare and 13.29 MiB with bound A's table, with the host and the strings 16.04 and 16.45 MiB); `artifacts/precision/fix1/out/board/board_tables.txt` ("6335 KiB = 6.5 MB"); `sysctl hw.perflevel0.l2cachesize` (16,777,216 bytes); `artifacts/physics-roadmap/physics-roadmap_v11.md` (revision 11) against `physics-roadmap_v10.md` |
| §13.12 | `artifacts/m3-parallel/simd/results/padding.txt` (19,584 slots padded to 8; "765 KB" per sample = 783,360 bytes = 765 KiB); `bridge/cost/py/memory.py` and `artifacts/precision/cost/board/src/memory_fd.py` (the strings counted as 765 × 1,024 bytes); `sysctl hw.perflevel0.l1dcachesize` (131,072 bytes); `artifacts/m3-parallel/joint-r3/jr3_numbers.txt` §3 (at 32 rows, 154 and 416 KiB per participant at 4 participants, 3,433 and 9,265 modes); 3's table (439 KB of float weights at 32 ports and 3,433 modes: about 107 KiB per participant at 4); ADR-0003 at 4301e46; `artifacts/physics-roadmap/physics-roadmap.md` (revision 12, now `physics-roadmap_pre-accept.md`) against `physics-roadmap_v11.md` |
| §13.13 | `milestone/m3` at 2b95c0a: DESIGN.md L221-L224, L515, L537 and L591 (the M3 row with ADR-0003's scope and T21), ADR-0003 (1.4, 2.1, section 3, 9.4, 13 and 15.4 as accepted), PROGRESS.md (open question 23); `git diff --stat 0e3cfa9 2b95c0a` (CLAUDE.md, DESIGN.md, PROGRESS.md and ADR-0003 only); branch `adr/0005` at e10b9d3 (ADR-0005's header: proposed, the core ADR); `artifacts/physics-roadmap/physics-roadmap_pre-accept.md` (revision 12) against `physics-roadmap.md` (revision 13) |
| §13.14 | This ADR at 4370dc1, the text you approved (section 12: Q1-Q10 as asked; section 10's risk 3), against 5e69bff (`git diff`: the bodies of Q1, Q3, Q8 and Q10, and risk 3, changed there); DESIGN.md at 2b95c0a with section 12's text and Q7's applied, against DESIGN.md at 5e69bff (equal, 744 lines; L221-L223, L515, L537 and L591 changed from 2b95c0a's); ADR-0003 at 2b95c0a (1.4, last row) and this ADR's 1.5 (the "amend later" route); `artifacts/physics-roadmap/physics-roadmap.md` (revision 13: it reads this ADR at 5e69bff and quotes none of the text the check changed) |
| §13.15 | This ADR at ae02e27 (Q3: its two "Cost at ..." bullets before its answer; Q4: plan-time durations only, scalar double C++) and at 5e69bff (Q3's "Why it matters" bullet: "the costs below scale as 1.4 says", its costs next); DESIGN.md at 2b95c0a, 5e69bff and ae02e27 (`wc -l` and awk's NR: 744 lines each, the last byte a newline); `artifacts/physics-roadmap/physics-roadmap.md` (revision 13: "the whole path in double" in its header's revision note, list of decisions and caveats, its 8.6, risk 15 and section 12, and its section 13's note naming three decisions) against `physics-roadmap_pre-accept.md` (revision 12: no "the whole path in double"; your decision on the precision study's recommendation pending in its header's list of decisions and caveats, its 8.6 and risk 15) |
