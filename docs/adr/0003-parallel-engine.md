# ADR-0003: Parallel engine: multi-core and SIMD from the math up (M3)

- Status: accepted (2026-12-07). Drafted on 2026-12-06 and revised the same day after a
  review through two lenses (feasibility, and real time with determinism and platforms: 31
  issues, 2 blockers, 11 major, 18 minor; all applied, two with a difference of form that
  section 14 explains). Updated on 2026-12-07: your answers to Q1-Q11 are recorded in section
  13, with the accuracy gate you set for every Level-1 change (2.1); the physics roadmap's
  requirements on the parallel design are section 15, with one new question, Q12; and where
  the full modal board changes this ADR's picture, short statements with numbers point to
  ADR-0004. Then a joint
  review of this ADR, ADR-0004 and the physics roadmap found 16 issues here (3 major, 13
  minor); all are fixed (section 14). Its second round found 10 more here (1 major, 9 minor),
  also all fixed (section 14); the main one changed how the accuracy gate measures: it now
  judges every quantity over the whole run on every scene, contact scenes included (2.1). Its
  third round found 7 more here (1 major, 6 minor), all fixed (section 14); the major one: the
  gate's double-double reference computes every per-sample function in double-double, the
  contact law included, and P1 checks its own error first (2.1, 7.3). The same revision
  corrects the full board's bandwidth mechanism (6.7: at 48 kHz on one cluster its kernel is
  not bound by bandwidth), records that A6 as committed cannot damp its sub-stepped keys,
  which its integration is fixing now (4.6), and records the precision study's report, whose
  recommendation, a double audio path, you adopted on 2026-12-07 (2.1, section 3). Its fourth
  round found 7 more here (all minor; two of them one issue), all fixed (section 14):
  requirement 9 takes the roadmap's new audit term (a morph's parametric work), the roadmap is
  cited at its current revision, section 3 says what double leaves unmeasured (the per-string
  scene at one cluster's L2, A6's sub-stepped blocks), and A6 waits for its integration before
  your review. A second check of those fixes found 3 more here (all minor; two of them about
  requirement 9), all fixed (section 14): requirement 9 no longer states the morph's state
  convention, which is the roadmap's open Q16(b); working sets and the L2 are given in MiB, as
  the evidence files count them, and weights and bandwidths in decimal MB and GB/s; the double
  board is 12.9 MiB bare and 13.3 MiB with bound A's table. A third check of those fixes found
  2 more here (both minor), both fixed (section 14): the strings' stream, a core's share of it
  and the L1 are binary sizes, now in KiB (765, 191 and 128 KiB), KB being decimal here; and
  15.1 says once which of the roadmap's revisions re-cited this ADR in 8.9 (7, 8, 11 and 12)
  and, apart from that, what each changed there. Then, on 2026-12-07, you answered Q12, "and i
  accept q12", which accepted the ADR, and with it the gate's measurement rule, this ADR's rule
  for carrying out your condition, but not the roadmap's Q16(b) (section 13). The same day you
  decided the audio path's precision, "the whole path in double" (PROGRESS.md open question
  23): this ADR records it (1.2, 2.1, section 3, 6, risk 20) and carries its DESIGN.md text
  (9.4), written after your answer to Q12, so its wording waited for your OK (13). At
  acceptance DESIGN.md took 9.4's texts, all but the budget table's, whose values come from
  step A8 (9.4). A check of the acceptance then found 6 issues here (1 major, 5 minor), all
  fixed (section 14); the major one took L523's text out of DESIGN.md again, because it chose
  the stored tables' precision, which your decision did not, so that line waited for your
  choice (13). A second check found 1 more here (minor), fixed (section 14): the acceptance
  had limited 2.1's float rows to the non-default float configuration, dropping what the ADR
  you accepted said, that the embedded build's precision is a per-target choice (the precision
  report's 6). That is back (2.1, risk 20). L77's and L633's text as applied made the
  Cortex-M7 build double too, which your OK was to confirm or to replace with a per-target
  choice (13). You gave that OK on 2026-12-07, taking the recommendations (13): L77 and L633
  keep the M7's precision a per-target choice until that target is measured, double preferred
  for consistency; L523 reads "float64 arrays"; the other precision rows stay as applied; and
  CLAUDE.md's text for Q3 is in CLAUDE.md and in L723, its copy in DESIGN.md (9.4). Only the
  budget table's text still comes back to you, with A8's values. Nothing here is built.
  Amended on 2026-12-23 by ADR-0006, the strings of M4: 4.3, 4.4 and 15.3's requirement 10,
  marked there.
- Amended on 2026-12-23 by ADR-0014, ADR-0015 and ADR-0016: dated notes in 2.1 (the accuracy
  gate), 4.5, 4.6, 4.8, 5.2 (`retire`), 9.1 (P4), questions 2 (e) and 10, and 15.2 (requirement 2).
- Amended on 2026-12-23 by ADR-0017, which computes the strings in blocks of 16 samples and takes the
  place of step P4: dated notes in 2.1, 2.4, 4.3, 4.4, 4.8 to 4.10, 5.5, 6.4, 7.3, 9.1 (P1, P4) and
  questions 7, 8 and 11.
- Date: 2026-12-06; updated and accepted 2026-12-07; amended 2026-12-23 by ADR-0012, for its live board: notes in
  1.1, 2.1, 2.2, 4.1 to 4.3, 4.10, 5.3, 5.5, 5.7, 8, 9.1, 12 and 15.3
- Scope: what "exact" means for results across thread counts and SIMD paths; the measured
  starting point and serial fraction; the exact parallel formulation of the per-sample loop
  (partition, synchronization, fixed-order reductions, the per-key work, the contact Newton,
  sub-stepping, sleep, external efforts); the threading model (who owns the threads, the job
  protocol, real-time scheduling per platform, parking between blocks, the core's executor
  interface, the serial embedded and offline paths); SIMD (the in-house layer, its
  floating-point and bit-identity rules); energy audits, RealtimeSanitizer, tests and
  benchmarks; the budgets; the M3 plan and DESIGN.md's text; and what the physics planned
  after M3 requires of the executor, its job kinds and its layouts (section 15).
- Why: your request of 2026-12-06, "we may need to bring in the multi core end simd work to
  help, to start optimizing and parallelizing the work from the ground up, from the math and
  engine up", under your standing rule of the same day: physical models whatever they cost,
  accuracy and flexibility first, no idealized assumptions, and the effort goes into making
  the accurate model fast. DESIGN.md puts "SIMD backends, threading" in M11 (L598) and says
  "the piano runs single-threaded, because its coupling is per sample" (L546). You agreed to
  pause ADR-0002's steps A4 and A5 until this ADR settles the parallel foundation. Two more
  decisions of that day bear on it (PROGRESS.md open question 22): whatever does not change
  while playing is computed offline and whatever reacts to the player runs live, the body's
  coupling at the bridge included; and performance stays a priority: the optimization work
  goes on alongside the physics and is never deferred, the accurate model is not simplified
  to fit, and a part that does not fit in real time yet renders offline (bdsmrender) while that
  work continues (5.7, 8, 9).
- Source of truth: docs/DESIGN.md ("Numerical core contract", "Performance budget and
  real-time rules", "Testing and acceptance criteria", "Milestones"), ADR-0001 and ADR-0002
  as accepted.
- Structure (2026-12-07). The full modal board's design, first drafted as a section of this
  ADR, is its own ADR: `docs/adr/0004-full-modal-board.md` (proposed). It carries out
  ADR-0002 question 6 as you decided it on 2026-12-06 (ADR-0002's answer table says "the
  design and its cost go into ADR-0003"; they went to ADR-0004), asks how, never whether,
  and depends on this ADR: its forms run as this ADR's jobs, under this ADR's standard. This
  ADR stays the parallel engine. It says where the board changes its picture, with numbers,
  and points to ADR-0004 for the rest; it does not restate the board's questions. Kept
  apart, this ADR was accepted when Q12 was answered (2026-12-07), without waiting for
  questions about the model (the port model, the plate theory, the glue line, which Level-1
  kinds the board may use). Section 15's requirements come from the physics roadmap
  (`artifacts/physics-roadmap/`, reviewed; not an ADR). ADRs the roadmap proposes for later
  are named here by topic (for example the air ADR), not by number; the roadmap lists them as
  proposals numbered from 0005.
- Base: branch `adr/0003` from `milestone/m3` at 0bbec57, with `milestone/m3` merged in on
  2026-12-07, at 0306050, then at bd14aaf and, for the acceptance, at fbf823b, which changed
  only CLAUDE.md's precision rule and PROGRESS.md (open question 23), so `core/`, `bench/` and
  DESIGN.md are bd14aaf's there. The measurements used 0bbec57, `m3/dampers-cost`
  at 67c6fc9, and their merge. During the work `milestone/m3` moved to d86da9d (cb5d1b6 merged
  `m3/dampers-cost`), then to 0306050, which changed only DESIGN.md, PROGRESS.md and one row of
  ADR-0002's answer table. `core/` and `bench/` are byte-identical in the measured merge,
  d86da9d and 0306050, so "today" below means that code. At bd14aaf, fc9d172 merged the
  dampers' cleanup: the same bits (192 of 192 and 120 of 120 strict digests equal to
  d86da9d's), with the typical scene about 2% faster (2.0% in the minimum, 2.4% in the median:
  21.56 / 22.03 µs against d86da9d's 21.99 / 22.58, 10 interleaved rounds at load 3.5-4.3) and
  the other benchmarks the same within the noise (PROGRESS.md). Every DESIGN.md line cited here
  was checked at bd14aaf, where DESIGN.md is 0306050's (and fbf823b's), and is cited by its
  number there, before 9.4's amendments: none moved; L465 and L529 now count
  18.3k string modes (they said 12k), and L223-L224 carry the full board (decided 2026-12-06),
  whose design is ADR-0004's. ADR-0002's step A6 (top-octave sub-stepping) is built on
  `m3/substep` (from 2400ccf, before the dampers' speedup), with its review's and its
  verification's fixes; its numbers below are from that branch's PROGRESS.md at 2401d3d. As
  committed it refuses a dashpot on a sub-stepped string, so its sub-stepped keys that have
  dampers (G2 to F6 at 48 kHz) cannot be damped. It waits for its integration with
  `milestone/m3`, in progress in another workflow on `m3/substep`, which adds physical dampers
  on them (4.6); then for your review (9.1). Its benchmark of a top-octave chord,
  `BM_TopChordFF`, first reported the mean over a run's strike blocks under the label "worst
  block"; since 6766919 it reports
  the slowest block beside the mean, and the review fixes made the float strike windows 8-55%
  dearer. This ADR's first update quoted the old means (58, 88 and 111% of the period for 5,
  8 and 10 keys, at 6358b7c) as worst blocks; 3.4 now gives both.
- Evidence: in `artifacts/m3-parallel/` (gitignored, so local to the machine that ran it),
  cited by subfolder: five studies, `profile/` (where the time goes, the serial fraction,
  Amdahl), `threads/` (a parallel prototype of today's cluster step, synchronization and
  macOS scheduling), `math/` (the exact parallel formulation, a second prototype, contacts,
  multi-sample forms), `simd/` (the kernels against the machine's limits, data layouts,
  libraries, x86) and `host/` (threads in hosts and plug-ins on macOS, Windows and Linux, and
  an executor prototype); the review's checks, `review-correctness/` (serial emulations of
  S2's order with contacts, S3 with contacts, freezing idle contacts) and `review-rt/`
  (ThreadSanitizer on the executor prototype, RealtimeSanitizer's interceptors); and this
  revision's, `apply-review/` (the review's serial checks re-run, the facts the amended P2
  rests on, external efforts in S2's order, the Level-1 options on contact scenes, padding and
  kernel gains with groups inside rows, the estimates of sections 3.5 and 10, and S1 with the
  workers in a private work interval). The 2026-12-07 update quotes two more bodies of
  evidence and ran nothing new: `full-board/` (ADR-0004's: the board's forms, their cost and
  their closed-loop checks; its last independent check, `full-board/check4/FINAL_CHECK.json`,
  left 4 minor issues, none about a number used here) and `artifacts/physics-roadmap/` (the
  roadmap of section 15; its last check, `review-adversarial-r4/FINAL_CHECK.json`, left 1
  major and 8 minor issues, mostly its cost tables against the full board's evidence, which
  the roadmap's revision 5 answered (now `artifacts/physics-roadmap/physics-roadmap_v5.md`);
  section 15 takes its requirement text and sizes from the roadmap's revision 12
  (`artifacts/physics-roadmap/physics-roadmap.md`, 2026-12-07; its revision 11 is
  `physics-roadmap_v11.md`, revision 10 `physics-roadmap_v10.md`, revision 9
  `physics-roadmap_v9.md`, revision 8 `physics-roadmap_v8.md`, revision 7
  `physics-roadmap_pre-r4.md` and revision 6 `physics-roadmap_v6.md`), whose 8.8 and 8.9 keep
  revision 5's sizes, computed in `artifacts/physics-roadmap/fix-r4/i1_scenes.txt`, with two
  labels corrected in revision 7 (a bass string's cost by model and the per-string working set
  by table: requirements 4 and 7) and the working sets' unit in revision 11 (MiB, as the
  evidence files count them; requirement 7). Revisions 7, 8, 11 and 12 each moved 8.9's
  citation of this ADR to its head at the time (15.1). Apart from that, in 8.9 revision 7
  changed only those two labels, revision 8 only requirement 8's note on the precision study,
  revision 9 only requirement 9 (a morph's parametric work and its projection's truncation,
  booked apart; the roadmap's 8.7), revision 10 nothing, revision 11 only requirement 7's
  unit, and revision 12 nothing. The
  joint review's third round quotes two more bodies of evidence and ran nothing new:
  `joint-r3/` (`jr3_numbers.txt`: numbers derived from the files it names) and
  `artifacts/precision/` (the precision study, `precision-report.md`, and its last check,
  `FINAL_CHECK.json`, with `check2/out/l2bw.txt`, what one cluster's L2 delivers). Its fourth
  round ran nothing new either: it quotes more of the precision study's files (the working set
  in double, `cost/board/out/memory_fd.txt`; the chord's estimates on each parameter set,
  `cost/profile/out/estimates_fd*.txt`) and A6's runs per contact step in double
  (`m3/substep`'s PROGRESS.md at 2401d3d). The acceptance ran nothing new: it quotes the
  precision report's 1, 2.3, 4 and 5 and PROGRESS.md's open question 23 at fbf823b. Its two
  checks ran nothing new either; the second quotes the precision report's 6 (the Cortex-M7
  not measured, its precision a per-target choice), the firmware smoke
  (`tests/embedded/firmware_smoke.cpp`) at fbf823b and on `m3/double`, and `m3/double`'s
  PROGRESS.md at 0c49039. Every number is measured (where and how is stated), derived in the
  text, or labelled an estimate. No prototype changed `milestone/m3`: each ran in a scratch
  copy.
- Machine: the M2 Pro of PROGRESS.md: 8 performance cores in two clusters of 4 (cpu4-7 and
  cpu8-11, 16 MiB of L2 per cluster), 4 efficiency cores (cpu0-3), 128-byte cache lines,
  macOS 27.0.1, Apple clang 21, `-O3 -DNDEBUG -ffp-contract=off`. At 48 kHz a sample is
  20.83 µs ("a core"), a 128-sample block 2.667 ms.
- **Units.** Binary sizes are written KiB (2^10 bytes) and MiB (2^20 bytes); KB, MB and GB
  are decimal. A working set and each part of one are binary, as the evidence files count them
  ("MB = 2^20 bytes": `full-board/bridge/cost/out/memory.txt`,
  `full-board/finish/out/derived.txt` 3., `artifacts/precision/cost/board/out/memory_fd.txt`):
  in MiB, and in KiB for the strings' stream, 765 KiB per sample in float (19,584 padded slots
  × 40 bytes = 783,360 bytes, `simd/results/padding.txt`, which prints it as "765 KB"; 0.75 MiB
  in the working sets), and for a core's share. The caches are binary too: one cluster's L2 is
  16 MiB (16,777,216 bytes, `hw.perflevel0.l2cachesize`) and a performance core's L1 128 KiB
  (131,072 bytes, `hw.perflevel0.l1dcachesize`). The board's weights per sample, the bytes a
  pass over them streams, the bytes copied per sample (4.9) and bandwidths are decimal, in KB,
  MB and GB/s (`full-board/finish/out/derived.txt` 8.;
  `artifacts/precision/fix1/out/board/board_tables.txt`: "6335 KiB = 6.5 MB"). DESIGN.md L537's
  "1 MB" is DESIGN's own text.
- **Load.** Other agents built and benchmarked on the machine throughout (1-minute load from
  about 3 to 35, with spikes above 100). Single-thread phase numbers use runs at load 8 or
  below. Every multi-thread number (barriers, wakes, scaling, tails) was taken at load
  2.6-35 and needs a quiet machine to confirm; section 11 lists them. Ratios from
  interleaved rounds are more robust than absolute times. Bit-identity results, and every
  serial emulation of an arithmetic order, do not depend on load.

Nothing here changes the port or junction contract, the mode discretization or a contact
law. Three options would change how ADR-0001 computes a quantity without changing its
equations; CLAUDE.md asks first, and you answered on 2026-12-07: Q7 adopted if a quiet
machine confirms its gain; Q10 approved for A5 to decide by measurement; Q11 answered as
proposed, so an idle contact's compression stays integrated and its resync is not made. Q7's
and Q10's changes land only through the accuracy gate (2.1).

Notation: ADR-0001's and ADR-0002's. $H$ is the number of host rows: 32 today (16 segments
× 2 axes) and in every measurement here unless stated; under requirement 2 of section 15 it
is a plan quantity (468 if ADR-0004's per-string ports are approved). A **row** is one host
port; its **owner** is the participant that computes its strings in a sample. A
**participant** is a thread running a job, the audio thread included; $P$ is their number
(the studies' "T"). $L(k)$ is the **live contact set** of sample $k$ (4.4). **Level 0** and
**Level 1** are defined in 2.1, with the **accuracy gate**. **L0**, **A**, **B**, **B'**
and **O** are the full board's arithmetic forms (ADR-0004): L0 is Level 0; A re-associates
the board's port and mic sums in a plan-fixed order (Level 1); B, B' and O also take flows
from the port contract's identities, Q7's kind (Level 1). "Qn" is question n of section 13.

---

## 1. Context and summary

### 1.1 What the request means here

- **When.** The parallel and SIMD foundation is built in M3, before the 88-key builder
  (A5), not retrofitted at M11 onto a finished piano. Section 3 says why: today's typical
  scene alone fills 106-108% of a core, an ff chord with every hammer in the solver's loops
  reaches 848% in its worst block, and eight top-octave keys struck ff at their sub-stepped
  rate (A6) take 114% of the period in their worst block (107% on average) with nothing else
  playing.
- **From the math up.** The parallel structure comes from the equations. Per sample, the
  cluster is an arrowhead system: each string touches the rest of the instrument only
  through its host row, and ADR-0001 3.4's elimination is already the Schur complement onto
  those 32 rows (4.1). The work is split along that structure, not along today's loops.
- **The accurate model, fast.** No approximation and no change of physics: no unit delay
  inside a cluster (DESIGN.md L70, L146), no iteration where today's solve is direct, no
  reduced precision, no state left stale to save time. Parallel results equal serial ones
  bit for bit (section 2). A change of rounding (Level 1) lands only once it is shown at
  least as accurate as what it replaces (2.1, your condition of 2026-12-07). **Amended
  2026-12-23:** one exception, made for live playing: ADR-0012's live board, which you
  approved as an approximation of the full board.
  **Amended 2026-12-28:** a second one is ADR-0021's form of the full board for live playing.
- **Offline what does not change, live what reacts, performance always** (your decisions of
  2026-12-06, PROGRESS.md open question 22). Tables that do not change while playing are
  computed offline; everything that reacts to the player runs live, the body's coupling at
  the bridge included. The live parts are built to run in real time and the optimization
  work is never deferred: it is M3 work (section 9), not M11's. A part that does not fit yet
  renders offline in bdsmrender with the bits a live run would give (5.7) while that work
  continues. Nothing is simplified upfront. **Amended 2026-12-23:** the live board of ADR-0012
  is an addition for live playing. The full board stays the reference and is built all the same.

### 1.2 Summary

- **Where the time goes (measured).** In today's typical scene (468 strings, 18 300 string
  modes, 308 dashpots engaged) 89% of the step is independent per string; the serial 11% is
  the board (2.1 µs), the 32-row host solve (0.28 µs) and small loops (3.2).
- **What the full piano adds (measured on a proxy).** Idle hammers, contacts and solver ports
  cost 9.8 µs per sample, all in serial loops. Not all of it is waste: every contact's
  compression integrates its port flows every sample, and a restrike of a ringing key reads
  it (freezing it moved the board's output after a restrike by 7.3-10.2% of its peak). That
  integration stays; 2.4 µs of it remains per sample (3.9 µs if the start flows are not
  reused). The removable part is 5.9-7.4 µs: the solver's scans of contacts that cannot
  close, resting hammer banks, and the free flows and efforts of ports only idle contacts use
  (3.4, 4.4). In an ff chord the
  contact solve costs 135 µs per contact sample with all 234 contacts in its loops, against
  9.2 µs over the 23 live ones, with the same Newton path. Removing that work is exact, helps
  every thread count including one, and comes first.
- **Top-octave sub-stepping is built (A6, `m3/substep`).** It selects 48 keys at 48 kHz
  (G2-C8, mostly $K = 2$); each contact sample runs up to 4 passes, each ending in a serial
  host re-solve. Single-threaded, with nothing else playing, a block in which 5, 8 or 10 top
  keys are struck ff takes 74, 114 and 144% of the period in the worst block and 69, 107 and
  135% on average (3.4; `m3/substep` at 2401d3d): from eight keys on, such a block is over the
  period. As committed it cannot damp its sub-stepped keys (a group refuses a dashpot, and the
  keys from G2 to F6 have dampers); its integration, in progress, adds physical dampers on them
  (4.6). Q2 (approved) has it reviewed and merged before the parallel step is written, once
  its integration adds the dampers (9.1); this ADR gives its passes a parallel form (4.6).
- **The full modal board (decided 2026-12-06; designed in ADR-0004).** Every board mode up to
  0.45 fs replaces today's 227-mode bank, its 32 high-band elements and the FDN: 3,433 modes
  at 48 kHz on the stand-in's Kirchhoff count, more with the plate theory and ports ADR-0004
  asks about. The board stops being a 2.1 µs serial item and becomes the largest parallel
  one. Its Level-0 form, L0, is 4.4 item 3's split, built: mode-range items, a completion
  count, then port-range items with each port's chains whole on one participant; it is
  bit-identical to today's serial step at 1-8 participants in the closed-loop engine. At
  today's 32 rows the board alone takes 13.5 / 14.6 µs single-threaded and 5.9 / 6.0 µs at 4
  participants (min / median of the round means; 29% of the period at the median), its two
  mics (8.3-13.8 µs on the Kirchhoff count) trailing on another participant; with the strings'
  memory traffic it adds 7.1 µs at 4 (median). Level-1 forms that may follow L0 under the
  accuracy gate, if ADR-0004 allows their kind: A 4.7 / 5.0 µs and B 4.3 / 4.4 µs at 4, mics
  included, adding 5.1 and 4.6 µs (medians; 3.2). Estimated scenes at 4 participants (3.5's S2 model): the typical
  scene, which has no hammers and no output path, 13.4-17.1 µs with L0 (64-82%; A or B
  52-73%); with idle hammers and the output path, the closer estimate of typical playing,
  17.1-21.2 µs with L0 (82-102%; A or B 60-82%); the 8-key ff chord's contact samples
  26.3-30.4 µs (126-146%; A or B 104-127%). So ff chords do not fit yet, typical playing with
  L0 fits only toward the low end of S2's range, and the contact solve's speedups (4.5) are M3
  work. With per-string ports (pending in ADR-0004) no M3 scene fits: the typical scene takes
  about 5.9-6.1 periods with L0 (an estimate) and 2.9-3.5 with the Level-1 forms (A, B' or O,
  the host solve at its p50), and over every configuration of ADR-0004's pending proposals,
  from the typical scene to the ff chord's contact samples, 5.9-23.6 periods with L0 and
  2.9-15.3 with the Level-1 forms. Under open question 22 such scenes render offline while the
  optimization work continues (3.2, 4.3, 8, 10).
- **Threads (measured on prototypes and emulations).** Partitioning the strings by host row,
  with each row's sums kept whole in string order, gives results bit-identical to today's
  serial step for every thread count and every row-to-thread assignment. Verified so far:
  S1 threaded on the typical scene (dampers engaged, no hammers or contacts), S2 threaded on
  scenes without dampers or contacts, and S2's order emulated serially with contacts,
  dampers, detuned strings, host updates, external efforts and random per-row maps re-drawn
  every job (0 mismatches). No threaded run has had contacts, sub-stepped keys, sleep or
  external efforts yet; that is an exit criterion of P3 (3.6). A prototype of today's step
  ran the typical scene in 9.0-9.2 µs per sample at 4 threads instead of 22.1-22.5 µs (43-44%
  of the period), with no deadline miss over 1500 blocks, as a static gang; with dynamic
  claiming it took 11.0 µs. The plugin's elastic, affinity-first claiming is not measured yet
  (P4 and P6 measure it on a quiet machine).
- **Threads buy headroom against the block deadline, not CPU.** At 4 threads the machine
  spends about 1.8 cores (spinning included) to do 1.06 cores of work. DESIGN.md's budgets,
  written as shares of one core, need a second number (section 8). "Auto" therefore uses
  threads on demand, block by block (5.5).
- **The machine sets the thread count.** Synchronizing within one 4-core cluster costs
  0.1-0.15 µs per fork-join with the fastest implementation measured, across clusters about
  3× more, so 5-8 threads were slower than 4 on this scene. macOS demotes a real-time thread
  that has not blocked for about 1 s, so workers spin within a block and park between
  blocks, which costs one wake system call per block on the audio thread (3.7, 5.3).
- **SIMD (measured on the kernels alone).** The string kernels are bound by L2 bandwidth, not
  arithmetic. Explicit intrinsics alone gain at most 5%; data layout gains 17%
  bit-identically and, with a one-time change of summation order, 26% with groups formed
  inside rows as row ownership requires (31-34% across all strings; section 6). A thin
  in-house layer, no dependency.
- **Precision (decided 2026-12-07: the audio path in double).** Every time in this ADR was
  measured or estimated on the float build, the audio path's precision until the switch to
  double that your decision makes (`m3/double` is making it; it lands before P1, 13). The
  precision study (`artifacts/precision/precision-report.md`) answered your question of
  2026-12-07, "would switching to doubles help?", and recommended a double audio path with
  kernels written for double; you decided the same day, "the whole path in double"
  (PROGRESS.md open question 23). Section 3 gives the factors by which this ADR's float times
  scale until P1 re-measures them in double (the typical scene 1.69-2.10 times
  single-threaded; at 4 participants from 44% of the period to 68-81%) and what was not
  measured in double (the per-string board scene, whose working set in double sits at one
  cluster's L2, and A6's sub-stepped blocks); 2.1 gives what it changes in the accuracy gate
  (for double results, the double-double reference); 6.2 has the SIMD layer target double
  first, with the string kernels written for double from the start (P5). The decision changes
  sizes here and the gate's reference, not this ADR's standard or its schedules.
- **What the physics ahead asks of the executor (section 15, Q12).** The physics roadmap
  lists 13 requirements: one bank split both exact ways; host rows as a plan quantity (468
  with per-string ports, 702 from M8); items that span rows; per-string and mode-range items;
  a variable number of passes per sample; job kinds beyond the per-sample step (trailing
  output units; multi-tick and multi-block units under a protocol in which the audio thread
  never waits for a worker; tick jobs under 5.2's claims); per-sample working sets of 1.4 to
  about 58 MiB (67 MiB with M10's in-plane modes, roadmap 8.6), each participant holding its
  share; FFT and correlation kernels; audits; sleep; internal rates; scaling past one 4-core
  cluster; and offline runs with the same bits. Q12, accepted on 2026-12-07, shapes the
  executor, its job kinds and its layouts for all of them now, and builds only what M3 needs.
- **Your answers (2026-12-07).** Q1-Q12 are answered (section 13); your answer to Q12, "and i
  accept q12", accepted the ADR. Level 0 is the default. A Level-1 change lands one at a
  time, in the serial step too, and only after the accuracy gate shows it at least as
  accurate as the computation it replaces, against a higher-precision reference, on the
  scenes that exercise it (2.1). How the gate measures that is this ADR's rule, written after
  your answer and accepted with the ADR: every quantity judged over the whole run on every
  scene, contact scenes included (2.1).
- **The plan (accepted).** A6 merged, then the serial path (exact); then a row-partitioned
  parallel step that is bit-identical to the serial step at every thread count, with a job
  protocol that never lets a late worker touch a newer job; SIMD layout work in parallel with
  it, double first; the thread pools in the plugin (real-time) and in bdsmrender and bdsmcore,
  never in the core; the full board's L0 as items of the same jobs (ADR-0004). The core stays
  dependency-free and single-threaded on the Cortex-M7. Section 10 gives what to expect; most
  of it is estimated and the deciding numbers need a quiet machine.

### 1.3 Proposals at a glance

The last column is each item's state after your answers of 2026-12-07 (section 13). "With the
ADR" means it needed no answer of its own and was settled when the ADR was accepted
(2026-12-07).

| # | Proposal | Level | Section | Question | State (2026-12-07) |
| --- | --- | --- | --- | --- | --- |
| 1 | The exactness standard: Level 0 for every schedule of section 4 except S3; Level 1 (the same equations, bounded by rounding and by the solvers' tolerances) only with your approval, and then in the serial step too | — | 2 | Q1 | approved, with the accuracy gate for every Level-1 change (2.1) |
| 2 | Today's step kept as a test-only reference until A8; per-sample hashes of the double intermediates, signed zeros included | 0 | 2.1, 7.3 | — | with the ADR |
| 3 | A6 reviewed and merged before the parallel step is written | — | 4.6, 9.1 | Q2 | approved |
| 4 | Serial path first: the solver's scans over the live set, resting hammer banks skipped, the free flows and efforts of idle contacts' ports skipped; every contact's compression still integrated every sample, with the start flows reused | 0 | 4.4 | Q2 | approved |
| 5 | Rows as the unit of parallel work; strings ordered by row; rows assigned by longest-processing-time (LPT) at prepare and re-assignable at any tick | 0 | 4.2 | — | with the ADR |
| 6 | Schedule S1 (three joins per sample) built first, then S2 (one barrier and two events), with the per-key work placed as in 4.3; the faster is kept | 0 | 4.3 | — | with the ADR |
| 7 | External efforts: each row cleared by the free pass that consumes it; a per-sample input buffer per job | 0 | 4.8 | — | with the ADR |
| 8 | The board's apply overlapped with the strings' modal passes; the output path trailing within the block | 0 | 4.3, 4.9 | — | with the ADR; with the full board, its items (4.3, ADR-0004) |
| 9 | Contacts: one joint Newton over all active contacts (ADR-0002 Q11 kept) on one participant, its loops over the live set; split law evaluations measured before they are ruled in or out | 0 | 4.5 | — | with the ADR |
| 10 | Sub-stepped keys: runs as items, a synchronization and a serial host re-solve per pass | 0 | 4.6 | — | with the ADR |
| 11 | An executor interface with block boundaries and a generation-tagged job protocol; a serial executor in the core; thread pools in the front ends; the wait policy a template parameter | 0 | 5.1-5.4 | Q5, Q6 | approved |
| 12 | Workers only in the caller's scheduling class; otherwise one participant | — | 5.6 | — | with the ADR |
| 13 | One wake system call per block on the audio thread, policed per thread | — | 5.8 | Q3 | approved |
| 14 | An in-house SIMD layer (scalar, NEON, AVX2) and the layout changes of 6.3, bit-identical but for the negated columns and four-slot padding, bit-identical up to the sign of zero | 0; those two 1, signed zeros only | 6.2-6.3 | — | with the ADR; double first, after your decision of 2026-12-07 (6.2); the two signed-zero changes approved on 2026-12-13 (6.3) |
| 15 | The row identity for the board's load (schedule S3) | 1 | 4.3 | Q7 | adopted if a quiet machine confirms the gain; through the gate |
| 16 | Strings across SIMD lanes; the radiation sums in eight partial sums | 1 | 6.4, 6.5 | Q8 | approved, each through the gate |
| 17 | The x86 instruction-set floor and the fusing rule | — | 6.6 | Q9 | approved; x86 results change once, through the gate |
| 18 | A bordered linear step inside the joint Newton | 1 | 4.5 | Q10 | approved for A5 to decide by measurement; through the gate |
| 19 | The compression of an idle contact resynced at the throw instead of integrated (proposed: no) | 1 | 4.4 | Q11 | approved as proposed: the compression stays integrated |
| 20 | Budgets as a deadline share plus a CPU total | — | 8 | Q4 | approved |
| 21 | The M3 order of work and DESIGN.md's text | — | 9 | Q2 | approved |
| 22 | The physics roadmap's 13 requirements accepted now: the executor, its job kinds and its layouts shaped for them; M3 builds what M3 needs | 0 | 15 | Q12 | accepted ("and i accept q12"), and with it the ADR |

### 1.4 What this ADR amends

| Text | Amendment | Section |
| --- | --- | --- |
| DESIGN.md L546 | The piano's cluster may run its per-sample step on several threads, partitioned by host rows, with no delay and bit-identical results, and a large bank by ranges of its modes and of its ports (the full board's L0, M3 work whatever Q12's answer, 4.4 item 3); the kit sentence leaves L546 (kit threading is decided in M7 under this ADR's standard; L146's cross-cluster rule is untouched). With Q12 (accepted), one string's work is split by ranges of its modes where it needs it | 9.4, Q2, Q12 |
| DESIGN.md L541, L542, L723; CLAUDE.md "Audio path" | One wake of parked workers per block on the audio thread, from one reviewed function, as the only system call; workers at most one park per block. CLAUDE.md's matching text was yours to apply (9.4), and the acceptance left CLAUDE.md unchanged; with your OK of 2026-12-07 (13) its "Audio path" line and DESIGN.md L723, the brief's copy of it, take that text and allow the per-block wake and park. Amended again on 2026-12-20, with T5, by 5.2's P6 note (item (e); L547, L570 and L731 as DESIGN.md numbers them now): at most one park per block on each worker, the workers' workgroup calls on macOS that 5.8 names, and, in L547, parks and wakes within a block in pools that are not real time | 5.8, Q3; 5.2 |
| DESIGN.md L525, L545 | Determinism for any thread count and block size, "platform" defined; flush-to-zero on every thread that runs audio work | 2.6, 9.4 |
| DESIGN.md L544 | The SIMD layer in M3, compile-time backends, bdsm::fmadd's fusing rule | 6.2, 9.4 |
| DESIGN.md L529-536 | Budgets as a deadline share and a CPU total, values from step A8; 9.4's row gives the form, not the table's text, so the table is not rewritten yet (9.4). L537, the working-set row, is not amended here: ADR-0004 asks what it becomes (its Q7) | 8, Q4 |
| DESIGN.md L564 (T5), new T21, L590 (M3), L598 (M11), L642 (CI) | Per-thread system-call criteria in T5; a thread-count invariance test; M3's scope and definition of done; M11's remainder; a ThreadSanitizer job | 7, 9.4 |
| DESIGN.md L77, L543, L633, L724; L523 | The audio path in double, your decision of 2026-12-07 (PROGRESS.md open question 23): the settled precision, the layout, the conventions and the brief's copy of CLAUDE.md's rule, with a float configuration kept compiling and tested as a non-default option. These rows were written after your answer to Q12, and you approved them on 2026-12-07 (13): L77 and L633 also keep the Cortex-M7 build's precision a per-target choice until that target is measured, double preferred for consistency (2.1), and L523, the `.bdsmt` tables' stored arrays, reads "float64 arrays" | 2.1, 9.4, 13 |
| ADR-0001 §6, §7 | The same schedule on 1 to P participants; audited sums and energy folded in plan order on one thread | 4.3, 7.1 |
| ADR-0001 3.4 (Q7: once a quiet machine confirms the gain and the gate passes) | The board's row efforts from the row identity; the attachment balances to rounding, not by construction | 4.3, Q7 |
| ADR-0001 5.4 (Q10: if A5's measurement chooses it and the gate passes) | A bordered linear step inside the same joint Newton. Q11 was answered as proposed: an idle contact's compression stays integrated, as 5.4 has it | 4.5 |
| ADR-0002 2 (item 4), 3.9 | The active lists for contacts, ports and hammers move from A4 to a step before it, restricted to the solver's scans and to resting hammers | 4.4, 9.1 |
| ADR-0002 7, 9.6, 9.7 | New benchmarks; T19 in the new budget form; multicore items in the Live checklist | 7.5, 8, 9.2 |
| ADR-0002 8.4 | The order of work, with A6 merged first | 9.1 |
| DESIGN.md L224 | Its pointer "the design and its cost are in ADR-0003" names ADR-0004, where the full board's design went | 9.4 |
| This ADR's notation ($H = 32$) and 4.8 (the tick's host updates serial) | $H$ a plan quantity, with no compile-time cap; at large $H$ the tick's host updates split by rows (Level 0) and, offline, allowed to take longer than their tick. Q12 was accepted on 2026-12-07, so this ADR makes the change itself (15.4); ADR-0004 1.5's route for an "amend later" answer, approving its Q1 to make this amendment, no longer applies | 15, Q12 |

---

## 2. What "exact" means

### 2.1 Three classes of change

**Level 0: bit-identical.** For a fixed plan, every output sample, every state variable and
every double-precision intermediate of the step ($R_{0,H}$, the host rows' efforts, $\Delta$,
the solver-port efforts, the contact forces) is bit-identical, signed zeros included, for any
number of participants (1 included), any assignment of work to them (including one that
changes at every control tick), any block size and any timing, and equal to today's serial
step (`Cluster::step<false>`, with A6 once merged) on the same platform (2.6). S1, S2, the
active lists of 4.4, the sub-stepping passes of 4.6 and the SIMD changes of 6.3 are Level 0,
but for the negated columns and four-slot padding, which are bit-identical up to the sign of
zero (Level 1, approved on 2026-12-13: 6.3); S3 (4.3), the bordered step (4.5) and the resync
of Q11 are Level 1, and the multi-sample forms of 4.10 are worse. The thread count never
selects an arithmetic path. **Amended 2026-12-23:** the live board's blocks (ADR-0012 6.1) are a
multi-sample form of its own. They change rounding only, and are held over one second to $10^{-11}$
of each quantity's peak (contact forces $10^{-9}$) against double-double instead of the gate's
comparison, because there is no older computation to compare with.

Today's step stays in the test binaries as a frozen reference (`ReferenceCluster`) until A8,
so the claim stays checkable after P3 replaces the step (7.3). Skipped work must write the
same signed zeros the full loops write; hashes compare bits, so a $-0$ where today has $+0$ is
a failure, not a tolerance.

**NaN (added 2026-12-12: your approval of P5a's question 2 (c), PROGRESS.md).** A NaN is
compared as a NaN: any two NaNs are equal, whatever their sign bits and payloads; every other
value is compared bit for bit, signed zeros included. IEEE 754 does not specify the sign bit of
an arithmetic NaN result, and whether a compiler folds a negation into a multiply-add follows
the code around it, so no source form holds it: after a non-finite effort, P5a changed the NaN
sign bits in most such scenes in every optimized build, the reference toolchain's included,
with every finite value and every zero's sign unchanged. The digests hash a NaN as one value
(`scripts/level0`'s first sum, and the golden digests when they come), and a change that
differs only in NaN bits is Level 0.

**Level 1: the same equations, rounded differently.** The same equations evaluated in
another order: a re-associated sum, a block elimination instead of a dense one, a
displacement computed instead of integrated. Differences are bounded by rounding in direct
computations and by the solvers' tolerances wherever an iteration stops on a tolerance (the
joint Newton's $10^{-9}$ relative, A6's run acceptance at $10^{-12}$ and $10^{-9}$): a
rounding-level change in a Newton's input or linear algebra can move the converged forces by
as much as that tolerance allows, and can change iteration counts and branches (backtracking,
the freeze and glue fallbacks). Measured on contact scenes (the 8-key chord with dampers and
detuned strings, and the top ten keys struck ff at the host rate, 24 000 samples each;
`apply-review/out/level1.txt`, `s3contact.txt`, `s3scene.txt`). Each cell gives the chord's
value, then the top ten keys'; each is the largest over that scene's run (for Q10, over its
two emulated changes):

| Option | Build | Board end flows, max difference / peak (chord; top) | Contact forces, max difference (chord; top) | The same, relative at forces above 1 mN (chord; top) | Newton iterations | Failures, fallbacks |
| --- | --- | --- | --- | --- | --- | --- |
| S3, the row identity (Q7) | double | $1.7\cdot10^{-13}$; $7.1\cdot10^{-14}$ | $1.0\cdot10^{-10}$ N of 65.6 N; $3.7\cdot10^{-11}$ N of 73.2 N | $9.8\cdot10^{-11}$; $1.2\cdot10^{-11}$ | unchanged | none |
| S3 | float | 0; 0 | 0; 0 | 0; 0 | unchanged | none |
| Strings across lanes, two accumulators (Q8a) | double | $6.9\cdot10^{-14}$; $6.0\cdot10^{-14}$ | $2.7\cdot10^{-11}$ N; $3.0\cdot10^{-11}$ N | $4.1\cdot10^{-11}$; $1.4\cdot10^{-11}$ | unchanged | none |
| Strings across lanes | float | $1.0\cdot10^{-5}$; $3.0\cdot10^{-7}$ | $2.9\cdot10^{-3}$ N; $7.4\cdot10^{-5}$ N | $6.7\cdot10^{-3}$; $4.4\cdot10^{-5}$ | unchanged | none |
| The joint Newton's linear step changed at rounding level (Q10, emulated) | double | $8.0\cdot10^{-14}$; $8.9\cdot10^{-14}$ | $4.6\cdot10^{-11}$ N; $5.3\cdot10^{-11}$ N | $5.9\cdot10^{-11}$; $2.7\cdot10^{-11}$ | +50 and +127 of 98 937 (chord); unchanged (top) | none |
| The same | float | 0; 0 | $1.7\cdot10^{-12}$ N; $9.5\cdot10^{-12}$ N | $9.4\cdot10^{-14}$; $1.7\cdot10^{-13}$ | +50 and +127 (chord); unchanged (top) | none |

The float rows are the float build's, which the plugin runs until the switch to double that
your decision of 2026-12-07 makes (below) lands, and which is a non-default configuration once
it has: an order change inside the float string kernels moves the output by up to $10^{-5}$
of its peak over ten strikes, which is float rounding carried through the strings, the board
and the contacts, not double rounding. A Level-1 change is made in the serial step as well,
so serial and parallel stay bit-identical to each other at every thread count. The golden
digests are re-baselined once, in a commit that gives the before and after numbers. Each
needs your approval (Q7, Q8, Q10, Q11; answered on 2026-12-07, section 13) and passes the
accuracy gate below. It is not an approximation: the equations, the model and its parameters
are unchanged, and the energy audits still hold to T3's $10^{-9}$.

**Precision: decided on 2026-12-07, the audio path in double.** Your question of
2026-12-07, "would switching to doubles help?", was answered by the precision study
(`artifacts/precision/precision-report.md`). It measured where float differs from double:
hammer forces on a string that is still ringing (up to $1.1\cdot10^{-4}$ of the peak force),
the energy balance per step ($3.9\cdot10^{-8}$ against T3's $10^{-9}$), a static energy that
never decays ($4.5\cdot10^{-17}$ J after a held C4) and the phase of long decays. By an
audibility model it labels as a model, float's difference from double stays at least 20.9 dB
below a conservative threshold. It found that no mixed option it measured keeps double's
accuracy, and recommended making the whole audio path double, the board's port weights
included, with kernels written for double (its 1, 3 and 4). You decided the same day: "the
whole path in double" (PROGRESS.md open question 23). The default build and presets become
double, and the float configuration is kept compiling and tested as a non-default option;
that switch is `m3/double`'s work and lands before P1 (13). For this ADR: the gate's
reference for double results, which the audio path gives once the switch lands, is the
double-double build of the Reference row below, for every change (or compensated sums, for a
change that only re-associates sums; the report's 5); the float rows of the table above
apply only to the non-default float configuration and to any target that keeps float, since
the embedded build's precision is a per-target choice (the report's 6; the Cortex-M7's is
chosen when that target is measured, double preferred: your OK, 13), and for these the double
build stays the reference; and the times in this ADR, all measured or estimated on the float
build, scale by the factors section 3 gives until P1 re-measures them in double, except where
section 3 says double was not measured: A6's sub-stepped blocks, where a double build also
takes more runs per contact step, and the per-string board scene, whose double working set
sits at one cluster's L2. This ADR's standard, its schedules and the gate's rule do not
change; the decision sets the gate's reference and the sizes.

**The accuracy gate (your condition of 2026-12-07; how it is measured is this ADR's rule,
accepted with it).** You approved Level-1 changes "as long as we are not sacrificing
accuracy". So before a Level-1 change lands it must be shown to be at least as accurate as the
computation it replaces, measured against a higher-precision reference. A change that fails
does not land and comes back to you with its numbers. The condition is yours. How it is
measured, the table and the rule for iterations below, is this ADR's rule for carrying it out,
written after your answer and settled when your answer to Q12 accepted the ADR on 2026-12-07
(section 13).

| Part | Rule |
| --- | --- |
| Reference | The Level-0 step on the same plan and inputs in higher precision: the double build for float results (the non-default float configuration's, and those of any target that keeps float: the embedded build's precision is a per-target choice, the precision report's 6); for double results, the audio path's since your decision of 2026-12-07, a test build in double-double arithmetic in which every function the step evaluates per sample runs in double-double too, the contact law included: an in-house double-double `pow` (with the `exp` and `log` it needs, which the contact Newton's log step also uses) and square root, and the law's series branch with its switch threshold or its order chosen so that its truncation stays below double-double rounding (today's switch at $10^{-4}$ of the mean compression and its $O((h/m)^4)$ series are sized for double: `core/include/bdsm/junctions/contact.hpp`, `elastic()`). A double `pow` there would leave the reference's contact forces about as uncertain as the double build's own (the cancellation in $w_1 - w_0$ near the switch turns `pow`'s rounding into about $2.2\cdot10^{-12}/(\alpha+1)$ relative, derived), so on contact scenes it would not be higher precision. Before the first gate runs, P1 measures the reference's own error on the contact scenes (7.3). A change that only re-associates sums may use instead the reference step with compensated sums in the reductions it re-associates; a change that takes a quantity from an identity instead of a sum (S3's row identity; ADR-0004's B, B' and O) uses the double-double build (7.3). Iterations keep their stopping rules, in the reference as in the builds it judges (below) |
| Scenes | Every scene that exercises the change, contact scenes included: for this ADR's options at least the 8-key chord with dampers and detuned strings and the top ten keys struck ff (2.1's table), plus T21's scenes that run the changed code; for the board's forms also ADR-0004's closed-loop scenes |
| Quantities | The outputs, the board's end flows, the contact forces and the final state (values of what 7.3 hashes), and T3's energy balance; a change may add quantities of its own (ADR-0004 5.3 adds the board's), never drop these. Every one is judged on every scene, contact scenes included |
| Measure | Per scene and quantity, the largest and the RMS difference from the reference over the whole run (the final state at the run's end), for the replaced computation and for the change; for T3's balance, the largest and the RMS per-sample residual of each. On a contact scene the whole run includes every sample after an iteration count or branch first differs from the reference's |
| Pass | For every scene and quantity, the change's largest and RMS differences over the whole run are no larger than the replaced computation's; and the change has no more counted Newton failures or fallbacks than the replaced computation |
| Then | The change is made in the serial step too, lands alone, and re-baselines the golden digests once, in a commit that gives the gate's numbers |

**Amended 2026-12-23 by ADR-0015 (its section 7; your answer to its question 3).** One run
cannot tell two equally good computations apart, because neither of them is always the
nearer one. So the rows *Scenes*, *Measure* and *Pass* become:

| Part | Rule from 2026-12-23 on |
| --- | --- |
| Scenes | as above, and one that rings calmly for ten seconds. Each scene is played at least forty times, each time a little different (another strength, another place), up to 200 times where the uncertainty of the average is above a tenth |
| Measure | Per run and quantity, the ratio of the change's difference from the reference to the replaced computation's, for the RMS and for the largest difference, in three ways: in windows of 1 ms and of 20 ms, each begun anew from the reference's state, and over the whole run |
| Pass | No ratio lies above 1.1 on average, within the uncertainty of the average; over all runs none of the change's differences is above five times the largest of the replaced computation's; no more counted Newton failures or fallbacks than the replaced computation. What is still uncertain after 200 runs comes back to you. So that small losses do not add up, every change is also compared with the computation that stood when this rule began |

**Iterations.** The joint Newton stops on its $10^{-9}$ and A6's runs on their acceptance
($10^{-12}$ and $10^{-9}$), in the reference as in the builds it judges, so a converged force
is fixed only to within that tolerance, and a change at rounding level may move it by as much,
with or without a change of an iteration count or a branch (a backtracking step, a fallback).
The runs measured so far moved the forces by up to about $10^{-10}$ relative over a whole run,
about as much with a change of iteration count as without one: in double, S3 by
$9.8\cdot10^{-11}$ and strings across lanes by $4.1\cdot10^{-11}$ on the chord with every count
unchanged; Q10's two emulated changes by $5.9\cdot10^{-11}$ and $4.4\cdot10^{-11}$ on the
chord, where they added 50 and 127 iterations, and by up to $2.7\cdot10^{-11}$ on the top ten
keys, where no count changed (`apply-review/out/s3contact.txt`, `level1.txt`). That fits
rounding carried through the run; these whole-run maxima do not say which part of a difference,
if any, the stopping rule adds, and only per-sample data would. A sample where a count or
branch first differs is therefore not where a difference begins, and the gate does not try to
locate it: it judges every quantity over the whole run, as the Pass row says. Beside that
judgement it reports, for both computations:

- the samples whose iteration count or branch differs from the reference's: their number, the
  first one, and the largest differences there;
- each computation's iteration counts, reported and not judged (counted Newton failures and
  fallbacks are judged, by the Pass row);
- as added evidence, never in place of the whole-run judgement: runs restarted from the
  reference's state (rounded to each build's precision; P1's harness, 7.3) at each sample whose
  count or branch differs, each run forward to the next such sample in either computation.

Where the change and the computation it replaces differ from the reference by amounts of the
same size, the change can miss by noise; it then does not land and comes back to you with these
numbers (risk 22). The gate is not loosened to let it through.

The gate covers every Level-1 change in the engine: this ADR's options (Q7, Q8, Q10), the
x86 builds whose fusing Q9 changes, and the full board's Level-1 forms if ADR-0004 allows
their kind. Level-0 work needs no gate: it changes no bit.

**Excluded.**

- Anything that lets a result depend on the thread count or on timing: per-thread partial
  sums whose number depends on the thread count, floating-point atomics, reductions in
  arrival order, reductions over dynamically sized chunks.
- Anything that changes the physics or adds a delay: lagged or block-delayed coupling inside
  a cluster, iteration to a tolerance where today's solve is direct (waveform relaxation,
  Jacobi or Gauss-Seidel across strings, Parareal, asynchronous relaxation), state left
  stale to skip work (an idle contact's frozen compression, 4.4), reduced precision,
  fast-math, truncated or reduced-order models. **Amended 2026-12-23:** except ADR-0012's live
  board: a reduced-order form of the full board, made for live playing, offline only when asked
  for by name, and never a test's reference. Its look-ahead is not a lag: every force acts in its
  own sample.
  **Amended 2026-12-28:** and ADR-0021's form of the full board, made for live playing, offline
  only when asked for by name, never a test's reference. Its blocks are not a lag: every force
  that acts does so in its own sample. Left out is a small part of what strings under felts
  answer (ADR-0021, 2.5).

**Amended 2026-12-23 by ADR-0017 (your answers to its questions 1 and 2; not built yet).** Blocks
of 16 samples for the strings and the simplified board are a Level 1 change of the step. They
replace it once they have passed the gate, against the step as ADR-0016 leaves it, which stays in
the test program for good. The damped strings' own partials are a second one, and pass the gate
again. What follows is Level 0 against the new step, as before.

### 2.2 The rule that gives Level 0

Every per-sample quantity is either an update of one item (a mode, a string, a hammer, a
contact, the board) or a reduction with a source order (`math/`, finding 2):

| Reduction | Source order today |
| --- | --- |
| $R_{0,H,h}$ | the row's strings in string order, a chain of fmadds from +0 (free pass) |
| the board's effort at row $h$ | the row's junction effort, then $-w_s\bar R_s$ of the row's strings in string order (apply pass) |
| a port flow | the modes in the kernel's fixed lane order |
| $\delta_{0,i}$ and $\Delta_i$ | the columns $j$ in order (`column_update`) |
| $(\hat Ge)_h$ | the solver ports in port order |
| the joint residual and the contact merit | the contacts in contact order |
| a contact's rate | its row's ports in term order (`row_dot`) |
| audited sums (audited builds) | the strings' bank audits (dissipation, external and gross work) in string order; then the banks' audits in bank order; then per string, in string order, the dashpot dissipation, the gross-work term and the constraint-mode external work; then the junctions in junction order; then the contacts in contact order |
| the cluster's energy (T3, before and after each sample) | the strings in string order, then the banks, then the junctions and contacts |

**Amended 2026-12-23 (ADR-0012).** On the live board the first two rows read: eight groups of strings
fixed by the plan, each group's strings in string order, the groups in group order; the pass's pieces
in piece order.

A schedule is Level 0 when each of these reductions runs as one chain in its source order,
in practice whole on one thread. Items may be computed by any thread. Two consecutive phases
partitioned along different indices need a synchronization between them.

The consequence is the partition of 4.2: strings grouped by host row. A row's two string
reductions then live entirely in its owner, and nothing in the result depends on which
participant owns which row or on how many participants there are. Splitting one row's chain
across threads breaks it: a plan-fixed split into chunks combined in chunk order is still
independent of the thread count, but it re-associates the row's sum, so it is Level 1
(measured in double: up to $6.1\cdot10^{-16}$ of the scale for the board's end flows and
$5.4\cdot10^{-15}$ for the state on the wired scene; `math/` mode B). The audited sums and the
energy are folded on one thread from per-string records (7.1).

4.3's schedule note of 2026-12-21, items (c) and (d), brings this table to the code's orders (T3's
energy sums the banks first) and adds the reductions it leaves out and the audited fold order.

### 2.3 What the thread count changes

Timing, and which core computes which row. Nothing else: not the plan, not the partition,
not an arithmetic path. Because results do not depend on the assignment, it may change
whenever it helps: at a control tick after sleep transitions, when a worker is late, or at a
sample barrier when the engine drops to fewer participants (5.4).

### 2.4 Invariants the implementation keeps

Each is checked by a test of 7.4; the studies and the review found each one by breaking it.

1. Per-string work is independent within a phase; cross-string sums exist only as the row
   chains of 2.2, in plan string order.
2. No per-thread partial sum whose count depends on the thread count, no floating-point
   atomic, no reduction in arrival order or over dynamic chunks. Negative control
   (`threads/`): summing the cut rows as per-part partials added in part order differed
   from serial in 120 of 132 runs (every partition with more than one part; $R_{0,H}$ off by
   up to $2.8\cdot10^{-17}$), while staying identical across thread counts for each
   partition. The host study's naive one-part-per-thread split differed for every thread
   count, by $2.6$-$5.7\cdot10^{-7}$ of the peak output (`host/data/bitid_test_run2.txt`).
3. Every participant runs with the audio thread's floating-point control state, copied at
   each job's entry and restored at its exit (a participant may be a host pool's thread, as
   under CLAP's `request_exec`): FPCR.FZ on arm64, MXCSR FTZ and DAZ on x86, FPSCR.FZ on
   Cortex-M. `DenormalGuard` covers only the thread that creates it. Without the copy the
   state differed near the subnormal range (largest difference $2.2\cdot10^{-36}$,
   `threads/out/fpcr_check.txt`).
4. A shared per-sample buffer written in one phase and read in another is separated by a
   synchronization, or double-buffered by sample parity. The math study's row-identity
   prototype raced without it: errors up to $1.5\cdot10^{-2}$ of the scale at $P \ge 2$.
5. An external effort is consumed once: each external row is cleared by the free pass that
   reads it. S2 runs some free passes before the previous sample's tail, which is where
   today's step clears the rows; with the clear left there, one board effort at a job's start
   was applied twice and
   4679 of 4800 samples differed, and repeated string and board efforts made 23 935 of 24 000
   differ (`review-correctness/out/s2emu_sweep_detuned.txt`, `apply-review/out/s2ext.txt`).
6. Every contact's compression integrates its port flows every sample, whether or not the
   solver scans the contact (4.4). Freezing it changed the output after a restrike by 7-10% of
   its peak (`review-correctness/out/p2skip.txt`). *Amended 2026-12-23 by ADR-0017 (not built
   yet):* in blocks a resting hammer's compression is neither integrated nor frozen. It is read
   from the string's place when its key is solved sample by sample again.
7. Every thread runs the same compiled kernels: one instruction-set level per build, no
   runtime dispatch.
8. Audited sums and the energy are folded on one thread in plan order (7.1).
9. Tests hash the double intermediates bit for bit, not only the float state. In the negative
   control of item 2 the float32 cast hid every double difference from the state for all
   4800 samples.
10. A participant touches a job's shared state, reads included, only through a unit it has
    claimed for that job's generation (5.2); before its first claim it reads only the validated
    descriptor, immutable plan data, the protocol's words and the preference maps (5.2's
    protocol note of 2026-12-19 extends this item to reads). The review's ThreadSanitizer run
    found the prototype executor breaking this (`review-rt/tsan/`).

### 2.5 SIMD under the same standard

- Every kernel's lane order is written in the source (today's kernels fix 8 or 4 lanes and a
  pairwise combine), so scalar, NEON and AVX2 backends compute the same bits when their
  multiply-add follows `bdsm::fmadd`: fused exactly where `kFastFma<T>` holds
  (`core/include/bdsm/fp.hpp`).
- A change of lanes that keeps every summation order is Level 0 (6.3). One that changes an
  order is Level 1 (6.4, 6.5, Q8).
- A vectorized transcendental (the contact law's `pow`, Tier B's sin, cos and exp, DESIGN.md
  L465) must be the same function on every path, the scalar reference included. Replacing a
  library function by an in-house one is Level 1, and its accuracy is measured first.
- One instruction-set level per build, chosen at compile time. Runtime dispatch would make a
  render depend on the machine that ran it (Q9).

### 2.6 What stays as today, and what "platform" means

DESIGN.md L525: renders are bit-identical on the same platform and compiler. This ADR makes
"platform" precise: the architecture, the operating system's math library version (the
plugin calls the system libm dynamically: `pow` in the contact law, sin, cos and exp in Tier
B, so the same binary can render differently on two OS versions), the compiler and the
flags. Each build's result is independent of the thread count and the block size.

Across platforms results differ where the fusing rule differs (`fp.hpp`): arm64 fuses float
and double; x86-64 fuses only when built for FMA and the headers say so (GCC and the macOS SDK
do, clang on Linux and MSVC do not). The Cortex-M7 preset compiles with `-mfpu=fpv5-d16`, a
double-precision FPU (`cmake/toolchains/arm-none-eabi-cortex-m7.cmake`), so float fuses there
and double fuses only if GCC defines `__FP_FAST_FMA` for that target and newlib's `math.h`
turns it into `FP_FAST_FMA`; `fp.hpp`'s comment describes the single-precision
`fpv5-sp-d16` and is corrected when P1 prints both macros in the embedded CI job's log. The M7
runs the same algorithm in the same order and is bit-identical only to itself; its libm is
newlib's, and CI only compiles it. Q9 asks whether to change the x86 rule.

---

## 3. Starting point (measured)

**These are the float build's times (added 2026-12-07).** Every time in this ADR, measured or
estimated, was taken on the float build, the audio path's precision until the switch to
double that your decision of 2026-12-07 makes ("the whole path in double", 2.1; PROGRESS.md
open question 23); `m3/double` is making it, and it lands before P1 (13). Until P1
re-measures them in double, a time measured or estimated here in float scales by the
factors below, which the precision study measured
(`artifacts/precision/precision-report.md` 1 and 2.3): the middle column as a plain
recompile, the last once P5 writes the string kernels for double (6.2):

| What | Float | Double, recompiled | Double, string kernels written for double (the same bits) |
| --- | --- | --- | --- |
| The typical scene, single-threaded | 21.55 / 22.26 µs (107%) | ×2.06-2.10 (221%) | ×1.69-1.70 (178%) |
| The typical scene at 4 participants (S1's prototype) | 44% of the period | 81% | 68% |
| The hard chord and the restrike, single-threaded (at the host rate: the study ran `milestone/m3`, which has no A6) | — | ×1.95-2.05 | ×1.60-1.61 |
| The chord's contact samples after P2 at 4 participants (an estimate: 3.5's S2 model on section 10's two parameter sets, run on the study's own phase times) | 84-104% (section 10's own: 86-105%) | 120-156% | 105-134% |
| A6's sub-stepped blocks (3.4: in the worst block 74, 114 and 144% of the period for 5, 8 and 10 keys) | 3.4's | not timed in double; more than the arithmetic factor, since a double build takes 4-35% more runs per contact step than the float build (26% more on the ten-key chord) | not timed |
| ADR-0004's per-string board kernel alone, 48 kHz (form A, a Level-1 form; L0, the default, was not timed in double) | — | ×2.05-2.13 on 4 participants (×2.10 with a string-like stream, without the host matrix), ×1.59-1.89 on 8 (×1.59-1.62 with the float-sized sub-blocks, ×1.87-1.89 with L1-sized ones; neither sizing is tuned for double); ×3.0-3.3 on one cluster's 4 cores where double's weights leave its L2 (the 8,700-mode proxy, 96 kHz), ×1.7-1.9 on 8 | — |
| The full board's typical scene at 4 participants with A: 32 rows / per string (the study's own estimates, composed on its own measurements, so not section 10's figures; per string, the board kernel's time added to the rest of the scene's) | 56% / 314% | 102% / 607% | 88% / 593% |

With e(4) calibrated on the study's own S1 run, its third parameter set, the chord's row reads
87%, 120% and 105%, the single figures the precision report gives
(`artifacts/precision/cost/profile/out/estimates_fd.txt`, `estimates_fd_doublex.txt`).

**Not measured in double.** Two parts of this ADR's picture are not covered by the factors
above:

- *The per-string board scene.* The factors ×2.05-2.13 and 6.7's finding that the kernel is
  not bound by bandwidth come from the board kernel alone, with a string-like stream at most
  (`artifacts/precision/fix1/out/board/board_tables.txt`). In double the whole per-string
  scene's working set at 48 kHz is about 16.0 MiB on the bare stand-in and up to 16.5 MiB with
  the bridge's table: the board 12.9 MiB bare and 13.3 MiB with bound A's table, the host
  matrix 1.7 MiB (double in both builds) and the strings 1.5 MiB, against one cluster's 16 MiB
  L2
  (`artifacts/precision/cost/board/out/memory_fd.txt`, which marks both over that L2). It
  sits at that L2's capacity, not inside it, so the whole scene may cost up to the beyond-L2
  factor, ×3.0-3.3 on one cluster's 4 cores. Its per-string figures above (607%, 593%) add the
  kernel's time to the rest of the scene's and carry the same caveat. P1 measures the scene in
  double on its quiet machine (13, unresolved).
- *A6's sub-stepped blocks.* The study ran `milestone/m3`, without A6, so its hard-chord
  factor is for a chord at the host rate. Double changes A6's work, not only its arithmetic: a
  double build polishes its runs to $10^{-12}$ and takes 3.28 runs per contact step on A6's
  ten-key chord against 2.61 for the float build as committed (option B), 2.93-2.98 against
  2.17-2.35 on random top-ten chords and 3.41 against 3.27 in fast-thrown clusters: 4-35% more
  (`m3/substep`'s PROGRESS.md at 2401d3d, the three options' table). Their factor in double
  therefore exceeds the arithmetic one; it is measured once A6's integration lands (P1, P4).

These factors change sizes and the gate's reference (2.1), not this ADR's standard, its
partition or its schedules.

### 3.1 Scenes

- **typical**: `BM_DamperTypical/0`'s scene. The real piano strings (468 Craig-Bampton
  strings, 18 300 string modes) on a 300-mode, 32-row board; pedal up, 8 keys held,
  308 dashpots engaged, every string awake; hammer ports on the strings but no hammers or
  contacts.
- **wired**: `BM_PianoScaleTwoAxisWired<float>/230/48/1`. 230 synthetic strings × 2
  polarizations at a 48-mode cap (13 866 modes) on the 227-mode stand-in with its 32
  high-band elements, the 32-line FDN and two mics.
- **piano proxy** (`profile/harness/harness.cpp`, not A5's builder): typical's 468 strings on
  the stand-in two-axis bridge with its elements, FDN and mics, plus 88 hammer banks,
  234 Hunt-Crossley contacts and 556 solver ports. **Proxy, 8 keys**: hammers on the 8 held
  keys only (23 contacts, 54 ports). Its strings are not detuned (both polarizations and all
  unisons from `ks.strings[u]`), unlike `BridgeKey`'s (`StringKey::polarized`: the table's
  ±1 cent unisons and 0.3 cent polarization detune). The review's copy
  (`review-correctness/src/piano_proxy.inc`) adds the detuning, and the review's and this
  revision's checks with contacts use it; the timings of 3.2 use the undetuned proxy.
- **ff chord**: the proxy's 8 held keys struck at velocity 127 every 2400 samples, their
  dampers lifted (23 live contacts, about 167 contact samples per strike: 3344 over 20
  strikes, the first 157; 0 Newton failures). "Contact samples" are the samples with a live
  contact. **Chord, 23 contacts**: the same with only the struck keys' hammers in the
  cluster.
- **top ten**: the proxy with its 88 hammers, the top ten keys (C8 down) struck ff every 2400
  samples at the host rate (`apply-review/src/level1.cpp`; A6 is not in that tree).
- **BM_TopChordFF** (A6, on `m3/substep`): the $n$ top keys struck ff at the start of a
  128-sample block, sub-stepped at their selected $K$, on the stand-in board with its
  high-band elements (`KeyChord`, no FDN, no other keys). It reports the mean over a run's
  strike blocks and, since 6766919, the slowest of them.
- **full board** (ADR-0004's studies, `full-board/`; added 2026-12-07): the stand-in's modes
  up to 0.45 fs (3,433 at 48 kHz, Kirchhoff count) on today's 32 rows, with the high-band
  elements and the FDN off. Measured: the board alone on the threads study's pool at 1-8
  participants; the board with a string-like stream over 765 KiB (the strings' memory
  traffic, 6.1); `BridgeKey` C7 with contacts and a wired cluster of 318 strings in closed
  loop (bit-identity); the cost study's board at 176 and 468 rows (per-key and per-string
  ports, pending in ADR-0004). The typical, proxy and chord scenes with the full board are
  estimates: measured parts composed in 3.5's model.

### 3.2 Where one sample's time goes

Phase probes in a scratch copy of `Cluster::step` (the counter `CNTVCT_EL0` after an `ISB`,
24 MHz), means over $10^5$ samples, the probes' own 11.6 ns per bucket removed; median of
3 runs per scene at load 3.0-8.0 (`profile/phase_table.txt`). µs per sample:

| Phase | typical at 0bbec57 | typical today | wired | proxy, idle | proxy, 8 keys | ff chord, contact samples | chord, 23 contacts, contact samples |
| --- | --- | --- | --- | --- | --- | --- | --- |
| strings: free pass | 17.01 | 4.43 | 2.62 | 4.35 | 4.40 | 4.38 | 4.42 |
| strings: apply pass | 15.79 | 14.08 | 10.68 | 14.12 | 14.03 | 14.35 | 14.06 |
| strings: boundary advance | 0.96 | 0.95 | 1.02 | 0.95 | 0.97 | 0.96 | 0.97 |
| effort rows: clear and scatter | 1.21 | 0.56 | 0.47 | 1.40 | 0.71 | 1.52 | 0.72 |
| banks: free (board; hammers) | 0.69 | 0.67 | 0.58 | 2.17 | 0.78 | 2.17 | 0.79 |
| banks: apply (board and elements; hammers) | 1.45 | 1.44 | 1.19 | 2.34 | 1.33 | 2.39 | 1.34 |
| host rhs and 32-row elimination | 0.28 | 0.28 | 0.27 | 0.28 | 0.28 | 0.28 | 0.27 |
| solver ports: start flows, $\varphi$, efforts, $\Delta$ with efforts | 0.03 | 0.03 | 0.03 | 3.50 | 0.39 | 3.76 | 0.53 |
| contact solve | 0.00 | 0.00 | 0.00 | 1.28 | 0.15 | 135.01 | 9.24 |
| end flows and contact states | 0.01 | 0.01 | 0.01 | 2.69 | 0.30 | 2.70 | 0.30 |
| control tick | 0.03 | 0.03 | 0.03 | 0.04 | 0.03 | 0.06 | 0.03 |
| output path: high-band drive, FDN, mics | — | — | 0.72 | 0.75 | 0.74 | 0.78 | 0.74 |
| **total** | **37.45** | **22.48** | **17.63** | **33.87** | **24.09** | **168.36** | **33.41** |

- Today's typical scene is 108% of a core; the dampers' speedup (cb5d1b6) took it from
  180%. Plain builds without probes agree: 22.65 / 22.76 µs (min / median), and the
  benchmark itself 22.43 / 22.67 (`profile/bench_rounds1/`, load 4.3-5.3).
- The apply pass is 63% of the step (the three-port run alone 12.65 µs; the two-port run
  1.31). In the fused kernels the free pass does no mode work: its 4.43 µs (three-port 3.69,
  two-port 0.71) are per-string scalar terms (hybrid terms, the dashpots' free terms, the
  $R_{0,H}$ folds). Per-string scalar work is about a third of all string work: about 7 µs of
  22.6 in a `sample` profile (`simd/profile/sample_typical.txt`: `apply_run<3>` 53%,
  `free_run<3>` 16%, `apply_phase` 7%, `apply_run<2>` 6%, the board's dot block 5.5%,
  `run_apply` 4%).
- The 114 short two-port treble strings hold 5% of the modes and cost 2.0 µs, 9% of the
  step: about 18 ns per string per sample.

**With the full board (ADR-0004; added 2026-12-07).** The two board rows of the table become
one fused pass over 3,433 modes. In the typical scene they are 0.67 and 1.44 µs for its
300-mode board, which has no elements (`BM_DamperTypical`'s scene, 3.1); the wired and proxy
scenes carry the 227-mode stand-in with its 32 elements (0.58 and 1.19 µs in the wired scene;
the proxy's rows include its hammers). The output path's line (0.72-0.78 µs) becomes the two
mics' serial double chains over every mode (`TwoAxisBridge::radiate`). Measured at 48 kHz on
32 rows, µs per sample:

| | Single-threaded (min / median) | 4 participants (min / median) | With the strings' traffic, added at 4 |
| --- | --- | --- | --- |
| L0, the board without its mics | 13.5 / 14.6 | 5.9 / 6.0 (29%) | 7.1 |
| `radiate`, the two mics (L0's, on a trailing participant) | 8.3 (load 7.7-7.9); 13.8 (load 28-35) | — | — |
| A, mics included (Level 1, if ADR-0004 allows it, through the gate) | 13.3 / 13.3 | 4.7 / 5.0 (24%) | 5.1 |
| B, mics included (Level 1, likewise) | 12.3 / 12.7 | 4.3 / 4.4 (21%) | 4.6 |

(`full-board/revise/out/cost_main_48000.txt`, load 7.9-15; `cost_stream_48000.txt`, load
7.6-29; `radiate.txt`, `radiate_r2.txt`; `study/out/cost/engine_48000.txt`.) Today's typical
scene with the full board, estimated by ADR-0004 from these: 34.8 µs single-threaded with L0
(167%; about 43 µs, 207%, with `radiate`), 34.5 µs with A, 33.6 µs with B.

### 3.3 What is independent and what is serial

- **Independent across strings:** the free pass, the apply pass, the boundary advance and the
  row clearing: 20.02 of typical's 22.48 µs (89%) and 14.79 of wired's 17.62 µs (84%).
  Independent across contacts: each contact's compression update (4.4).
- **Cross-string reductions:** only the two per-row chains of 2.2 ($R_{0,H}$ in the free
  pass, the reactions on the board's rows in the apply pass), plus the audited sums and the
  energy.
- **Serial per sample:** the board's free and apply passes (2.1 µs; the apply needs every
  reaction), the host elimination (it needs every row's $R_{0,H}$), the solver-port loops of
  the live set, the contact solve, the per-key catch, and on A6's contact samples each pass's
  host re-solve. With the full board the board leaves this list: L0 splits it into items
  (4.4 item 3), and what stays on the path is L0's second completion count (one
  synchronization, 0.1-0.15 µs within a cluster, plus the imbalance of its port-range phase),
  or a Level-1 form's fold (0.55-0.8 µs single-threaded at 3,433 modes and 32 rows: the first
  draft's B 546-555 ns, A 705-808 ns; `full-board/study/out/cost/prof_48000.txt`).
- **Serial at ticks:** the control-rate updates. A pedal event costs 23.9 µs at one tick
  (`BM_DamperRelease`, `profile/bench_control_rate.txt`, load 14-16); during a damper ramp
  (30-100 ms) the host updates commit at every tick, about 0.75 µs per sample, all serial.
- **One-way:** the FDN, the mics and the case: nothing in the cluster reads them, so they
  can overlap with the cluster (4.9).

### 3.4 The full piano's extra work

- **Idle bookkeeping.** The proxy costs 33.87 µs, the same proxy with hammers on the 8 held
  keys only 24.09 µs, so idle hammers, contacts and ports cost 9.8 µs per sample, 47% of a
  core, all in serial loops. The loops that grow, idle proxy against the 8-key proxy: hammer
  banks free 2.17 against 0.78 and apply 2.34 against 1.33, port start flows 1.67 against
  0.20, $\varphi$ 1.44 against 0.14, contact checks 1.28 against 0.15, end flows and contact
  states 2.69 against 0.30, effort clear and scatter 1.40 against 0.71.
- **What of it is physics.** A contact that cannot close still integrates its compression
  every sample (`cs.d += T/2 (rate0 + rate1)` in the tail), and `strike()` reads it: the
  restrike offsets are $d - d_{\max} - \text{gap}$, so a ringing string keeps its offset; the
  per-sample catch reads it too. On the proxy with detuned strings, freezing the compressions
  of caught hammers moved the restrike offsets by 0.33-0.45 mm and the board's output after
  the restrike by 7.3-10.2% of its peak, in float and double; with the profile proxy's
  undetuned strings the unisons move in lockstep and the effect hid (0 in float,
  $1.9\cdot10^{-14}$ in double; `review-correctness/out/p2skip.txt`, re-run in
  `apply-review/out/p2skip.txt`). The 8-key proxy measures a different piano (80 keys with no
  hammer and no contact at all), so its 24.09 µs is not what exact active lists reach.
- **What stays.** The 211 idle contacts' tails: 2.39 µs (end flows and contact states, the
  difference of the two proxies) plus 1.47 µs of start flows, which reuse makes free (4.4):
  2.4-3.9 µs per sample. After P2 the proxy costs about 26.5 µs per sample single-threaded
  (28.0 µs without the reuse; estimate from the phase table), 127% of a core; the serial
  share is 15.6% if the idle tails run as per-contact items on the row owners (4.3), 24.7% if
  they stay on the solver.
- **The ff chord.** With all 234 contacts in the cluster the contact solve costs 135.0 µs per
  contact sample; with the struck keys' 23 it costs 9.2 µs, with the same Newton path and
  output (196 928 iterations and 330 751 law evaluations in both, 0 failures, over 48 000
  samples). The difference is $O(C_\text{total}^2)$ scanning: `joint_residual`'s inner loop
  and `contact_increment` run over all 234 contacts at every evaluation; in a profile,
  `joint_residual`, `contact_increment` and `solve_contacts` take 95% of the contact time
  (841, 354 and 186 samples, against 20 for `joint_step` and 23 for `pow`;
  `profile/profiles/`). After P2 a contact sample of the chord costs about 35.8 µs (172%): the
  23-contact chord plus the idle tails.
- **The worst block.** With 234 contacts the worst 128-sample block runs at 176.6 µs per
  sample (848% of a core: 22.6 ms against a 2.67 ms period). 88% of a contact sample's time
  is serial, so threads cannot fix it (at most 1.1×). With 23 contacts the worst block runs
  at 35.7-38.0 µs per sample (171-182%), about 38-40 µs with the idle tails: single-threaded,
  an 8-key ff chord still misses its deadline.
- **Top-octave sub-stepping (A6, measured on `m3/substep`; its PROGRESS.md at 2401d3d).**
  48 keys sub-stepped at 48 kHz (G2-C8; $K = 2$ for most, 3-5 for D7-C8). A sub-stepped key's
  contact step runs passes: a run of each live (or possibly closing) key's $K$ sub-steps, then
  a host re-solve with the runs' forces frozen (host-rate contacts re-solved by their joint
  Newton), at most 4 runs, 2.0-3.4 per contact step over the branch's test and benchmark
  scenes. A can-close predicate is evaluated at every host solve: without contact force each
  mode's energy is non-increasing, so a string's modal flow at port $i$ stays within
  $W_i\big(\sqrt{2E} + \sqrt{\sum m c^2}\,|\hat v - \hat v_\text{prev}|\big)$, and a contact
  whose compression plus $T$ times its rate bound stays below zero cannot close. In A6's first
  measurement an ff strike of a sub-stepped C7 cost 77 µs more than at the host rate at
  $K = 2$ and 157 µs more at $K = 4$; the review fixes then made the float strike windows
  (the strike plus 192 samples) 8-55% dearer: 249 and 385 µs at $K$ = 2 and 4, medians.
  `BM_TopChordFF`'s strike block, single-threaded (6766919's measurement: Release, 5
  interleaved rounds at load 4.0-8.8; the mean over a run's strike blocks, and the median over
  the rounds of each round's slowest block, wall-clock):

  | Top keys struck ff | Mean block | Worst block | Share of the period: mean / worst |
  | --- | --- | --- | --- |
  | 1 | 459.0 µs | 551 µs | 17% / 21% |
  | 3 | 1167.8 µs | 1265 µs | 44% / 47% |
  | 5 | 1833.9 µs | 1978 µs | 69% / 74% |
  | 8 | 2855.6 µs | 3039 µs | 107% / 114% |
  | 10 | 3593.0 µs | 3838 µs | 135% / 144% |

  With no key struck the block takes about 206 µs (8%). The slowest block is 5-18% above the
  mean (the first strike on still strings, or a strike with more runs). These figures are the
  branch as built, in float: float's contact tolerance is its option B, one of three in A6's
  open item 1, which the double audio path makes moot (PROGRESS.md open question 23). Option
  C, which the branch's PROGRESS.md recommends, measured within 5% of B in the worst block;
  option A, which accepts residuals far above ADR-0001 5.4's tolerance, 16% below it. As built
  (and with C), from eight keys on such a block is over the period on one core with nothing
  else playing. (With the audio path in double, your decision of 2026-12-07 (2.1), float's
  tolerance question falls away: A6's double build has no counted failures, with 3.28 runs per
  contact step on its ten-key chord against the float build's 2.61; the precision report's 4,
  item 5. Those extra runs make these blocks grow in double by more than double's arithmetic
  factor; no A6 block was timed in double: section 3.)

  That scene has no other strings; in the full piano it adds to everything else. As committed,
  A6 refuses a dashpot port on a sub-stepped string, and the 48 kHz selection includes the
  damped keys G2 to F6, so those keys cannot be damped (its open item 3; the per-mode loss it
  proposed there is the fallback your decision of 2026-12-06, physical dampers on every damped
  key, excludes). A6's integration, in progress, adds physical dampers on the sub-stepped keys
  (4.6). The top-octave figures above are for keys from F#6 up, which have no dampers.

### 3.5 Amdahl

The profile study's model (`profile/scripts/amdahl2.py`), $T(P) = \text{path} + \max\big((\text{PAR}
\cdot\text{imb}/e + \text{ovl})/P,\ \text{ovl}\big) + n_\times\cdot b(P)$, with PAR the strings'
work, imb the row partition's LPT imbalance, ovl the work overlapped with it, $n_\times$ the
synchronization crossings per sample and $b$ the cost of one. Schedules: A, today's phase
order with a fork-join around each string phase (3 per sample: S1 of 4.3); S2 (4.3), the
board, the output path and the tick overlapped, its path that of the profile study's schedule
C plus the $E_1$ event (3 crossings). Two parameter sets, each from one harness:

- **workgroup set:** $b$ = the threads study's empty fork-join in a workgroup, halved (94 ns
  per fork-join at 2, 125-134 at 4, 325-393 at 5-8); $e$ = 0.87 at 4 (the only count
  measured), from its S1 prototype
  (time-constraint threads in a workgroup: its parts' work summed to 20.69 µs against 20.02
  serially, and its contiguous cut's slowest part took 5.90 µs against 5.17 ideal,
  `threads/out/parts_balance.txt`). With it the model gives 8.6 µs for A at 4, against S1's
  measured 9.1.
- **no-workgroup set:** $b$ = the profile study's lowest measured crossing (304 ns at 4);
  $e$ = its audio-block emulation's per-thread efficiency (0.79, 0.57, 0.50 and 0.48 at 2, 4,
  6 and 8 threads, load 6-8), whose time-constraint threads joined no workgroup.

Speedups, from `apply-review/out/estimates.txt` (the phase medians of 3.2):

| Scene | 1 thread (µs) | serial share | limit | A at 4, workgroup set | S2 at 4, workgroup set | S2 at 4, no-workgroup set | S2 at 8, no-workgroup set |
| --- | --- | --- | --- | --- | --- | --- | --- |
| typical | 22.48 | 10.9% | 9.1× | 8.61 µs, 2.61× | 6.81 µs, 3.30× | 10.55 µs, 2.13× | 7.61 µs, 2.95× |
| wired | 17.62 | 16.1% | 6.2× | 7.48 µs, 2.36× | 5.40 µs, 3.27× | 8.35 µs, 2.11× | 6.26 µs, 2.81× |
| proxy, idle, today | 33.87 | 41.0% | 2.4× | 20.02 µs, 1.69× | 15.85 µs, 2.14× | 19.60 µs, 1.73× | 16.27 µs, 2.08× |
| proxy after P2 (idle tails as items) | 26.48 | 15.6% | 6.4× | 10.96 µs, 2.42× | 8.60 µs, 3.08× | 12.70 µs, 2.08× | 9.27 µs, 2.86× |
| proxy after P2 (idle tails on the solver) | 26.48 | 24.7% | 4.1× | 12.66 µs, 2.09× | 10.31 µs, 2.57× | 14.04 µs, 1.89× | 11.02 µs, 2.40× |
| chord after P2, contact samples | 35.80 | 37.4% | 2.7× | 20.23 µs, 1.77× | 17.86 µs, 2.00× | 21.97 µs, 1.63× | 18.52 µs, 1.93× |
| the same during a pedal release | 36.55 | 38.7% | 2.6× | 20.98 µs, 1.74× | 18.61 µs, 1.96× | 22.72 µs, 1.61× | 19.27 µs, 1.90× |
| ff chord, 234 contacts, today | 168.36 | 88.0% | 1.1× | at most 1.13× at any count | | | |

The 8-participant column uses the no-workgroup set only: at 5-8 threads S1 ran slower than at
4 (3.6), so the workgroup set's efficiency is not known there.

**With the full board (ADR-0004; estimates, added 2026-12-07).** The physics roadmap ran this
model with the full board in place of today's (`artifacts/physics-roadmap/fix-r2/g4_costs.txt`
§3): today's board (2.11 µs) and output path (0.75 µs) removed as overlapped work at $1/P$,
the full board added at its measured 4-participant increment with the strings' traffic
(3.2's last table). At 4 participants on 32 rows the typical scene takes 13.4-17.1 µs with L0
(64-82% of the period) and 10.9-15.1 µs with A or B (52-73%); section 10 gives the other
scenes. L0's increment (7.1 µs at 4) is about half its single-threaded time (14.6 µs): its
second phase streams the weights again after a completion count, which A and B avoid
(ADR-0004).

What the serial path must become (ideal compute, the profile barrier): for 3× on 4 threads on
the typical scene at most 1.34 µs (today's order has 2.46 µs plus 3 fork-joins; S2's path is
0.32 µs); for 4× on 8 threads at most 1.66 µs; 6× on 8 threads is out of reach. For the
chord's contact samples the serial path is 10.5 µs, of which the contact solve is 9.2; 4× on
8 threads needs it at about 4.3 µs, 6× at about 1.5 µs.

The two harnesses disagree about the strings' work per thread at 4 participants: 0.57 without
a workgroup, about 0.87 with one. The threads study's real-time workers without a workgroup
often split 4 threads across both clusters (12.85 µs median against 9.20 at load 10-13), so
the 0.57 most likely reflects placement without a workgroup; in this revision's runs at load
5.0-5.6 real-time workers without a workgroup moved across both clusters and still ran
9.22 µs (3.7), so the effect depends on load. A quiet machine settles it (P1).

### 3.6 What the prototypes and emulations achieved

**S1 on today's step** (`threads/`): `Cluster::step_par2` in a scratch copy of 67c6fc9
(`threads/src/cluster_step_par.diff`). The strings' runs are split into $P$ contiguous
parts; each part does its strings' free terms and the $R_{0,H}$ chains of the rows wholly
inside it (part 0 also the board's free pass); the caller does the host solve; each part
applies its strings and chains its rows' reactions; the caller applies the board and sums
the rows cut by a part boundary in string order; the parts advance their boundaries. A static
gang: part $p$ always runs on participant $p$. On the typical scene, interleaved against serial
(`threads/out/tput_v2_table.txt`, load 9.9-13.0), µs per sample, min / median:

| Threads | 1 | 2 | 3 | 4 | 5 | 6 | 8 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| µs per sample | 22.0-22.5 / 22.5-22.7 | 13.27 / 13.76 | 10.10 / 10.43 | 9.12 / 9.20 | 11.39 / 12.14 | 11.71 / 12.01 | 10.51 / 11.12 |

- Within one 4-core cluster it scales to 2.45-2.50× (8.99 / 9.11 with an `isb` spin hint);
  5-8 threads are slower because at least one thread sits in the other cluster. Dynamic
  claiming of 8 parts by 4 threads took 11.0 µs (3.7).
- What remains at 4 threads: 1.8 µs serial (board apply 1.44, host solve 0.28), imbalance
  (one cut serves every phase, but the free pass scales with strings and the apply with
  modes: the slowest part takes 5.90 µs against an ideal 5.17, `threads/out/parts_balance.txt`),
  and about 0.9 µs of coherence traffic. The first version left the row sums as serial loops
  after each join (2.6 µs) and reached only 11.4-12.0 µs; moving them into the parts gave 9.1.
- Smaller scenes gain less, because the board is a fixed serial cost: 1.60× at 11 keys
  (2466 string modes), 1.92× at 22, 2.28× at 44, 2.50× at 88 (`threads/out/size_scaling_table.txt`,
  load 10.6-10.9).
- Bit-identical to `step<false>()`: 132 of 132 runs over 4800 samples (threads 1, 2, 3, 4, 6,
  8; partitions of 1, 2, 3, 4, 5, 7, 8, 16, 32, 117 and 468 parts; boundaries serial or
  parallel), comparing the float state and, per sample, the double sums ($R_{0,H}$, host
  efforts, $\Delta$). Scene: dampers engaged; no hammers, contacts or external efforts.

**S2 from the math** (`math/proto/par_proto.cpp`, at d86da9d): a row-owned engine on the
schedule of 4.3, compared with `bdsm::Cluster` compiled from the same headers in the same
binary.

- Bit-identical: on the wired scene (460 strings, board 227 modes and 32 elements), partitions
  by contiguous segments and by LPT gave 0 of 1 536 000 per-sample board end flows and 0 of
  29 202 final state values different over 48 000 float samples, and 0 of 153 600 and
  0 of 29 202 over 4800 double samples; on the real piano strings (468 strings, 18 300 modes,
  stand-in board) 0 of 307 200 and 0 of 38 086 (float, 9600 samples) and 0 different in double
  (4800 samples), at $P$ = 1, 2, 3, 4, 6, 8 (`math/outputs/H_check*`). Scenes: no dampers, no
  contacts.
- Timing on the real piano strings (no dampers, so lighter than typical; µs per sample,
  min / median, 9 interleaved rounds at load 5.3; `math/outputs/H_time_real_L3.txt`):
  reference 18.08 / 18.48; $P$ = 1 16.75 / 17.18; 2: 10.31 / 10.70; 3: 7.21 / 8.66;
  4: 7.40 / 8.07; 6: 5.82 / 7.23; 8: 7.43 / 9.88. Two more runs at load 7.0-7.6 gave minima
  of 7.22-7.44 at $P$ = 3-4 and 5.85-6.78 at 6. Its workers were user-interactive threads
  without the real-time policy or a workgroup, and ran 1.6-2.5× slower per mode than the
  main thread, so these times are pessimistic.
- At $P = 1$ the restructured order ran 6-9% faster than `Cluster::step`.
- Lesson: passing `apply_run`'s delta callback as a by-reference lambda made the modal pass
  3.6× slower; a pointer functor did not.

**S2's order with contacts, emulated serially** (`review-correctness/src/emu_patch.inc`, on
the proxy with dampers, contacts and detuned strings): rows owned by participants under a
random map re-drawn at every job, $P$ from 1 to 8, jobs of 1-32 samples, $\delta_0$ recomputed
redundantly row by row, reactions hoisted before the modal passes, the board's next free pass
right after its apply, the next sample's free terms before this sample's tail, and the
solver's placement of 4.3 (after the barrier: the tail, then the catch, then the hammers' free
passes, then $f_\text{start}$ and $\varphi$). Against `step<false>`: 0 per-sample digest and 0
job-end state mismatches over 24 000 samples in float and double, with 8 and 88 hammers
(1702 contact samples, up to 23 live contacts), strikes and catches, and string impedance
changes at ticks; 0 of 1.23 M redundant $\delta_0$ rows differed
(`review-correctness/out/s2emu_sweep*.txt`; re-run with new seeds and fixed $P$ = 1-8 in
`apply-review/out/s2emu_detuned.txt`). With external efforts on strings and the board every
third job, clearing each external row in the free pass that consumes it gave 0 mismatches at
random and fixed $P$ (`apply-review/out/s2ext.txt`). These are serial runs of an arithmetic
order: races and memory ordering remain untested until a threaded run with contacts and
dampers, an exit criterion of P3 (9.1).

**An executor on a synthetic coupled scene** (`host/src/executor_proto/`): with a fixed
partition of 8 parts the output is bit-identical for 1 to 8 threads and equal to the serial
executor; 16.2 µs per sample serial, 6.3-6.9 µs with 8 threads at load about 50. Under
ThreadSanitizer (Homebrew clang 23) it has two data races: the caller writes the next gang
job's kind and ranks while a worker that did not take part in the previous job still reads
them, so a stale worker could join a job it never entered or run a rank twice; its outputs
stayed bit-identical only because the window is narrow (`review-rt/tsan/`). Section 5.2's
protocol removes the window.

### 3.7 What synchronization and scheduling cost here

Throughout this ADR one set of numbers is used for decisions: a fork-join inside one cluster
costs 0.1-0.15 µs with real-time threads in a workgroup (the first row); across clusters about
3× more. The other rows are loaded harnesses' measurements, kept as upper bounds.

| Measurement | Value | Source, load |
| --- | --- | --- |
| Empty fork-join, per-thread done flags, real-time threads in a workgroup | 94 ns (2 threads), 108 (3), 125-134 (4); 325-393 (5-8, at least one thread in the other cluster) | `threads/out/latency_matrix_table.txt`, load 20-26 |
| Same, 20 s runs with parking between 128-sample blocks, per sample of 2 fork-joins, p50 / p99.9 / max | 4 threads: 292 ns / 2.1 µs / 35 µs; 8 threads: 792 ns / 2.4 µs / 65 µs | `threads/out/latency_long_block.txt`, load 2.7-5.0 |
| Barrier per crossing, other implementations | 82-301 ns (2), 304-372 (4), 400-455 (6), 563-1036 (8) | `profile/scaling_runs*.txt`, load 7-16 |
| Barrier, gather and broadcast of the S2 pattern, per sample (min) | 102 ns (2), 130-136 (3), 213-487 (4), 576-616 (6), 626-1338 (8) | `math/outputs/H_sync*.txt`, load 5-12 |
| Blocking hand-off through semaphores, per fork-join | 2.8-5.5 µs (2), 10-20 (4), 24-31 (8) | `profile/scaling_runs*.txt`, load 7-16 |
| Shared counter instead of per-thread done flags, 4 threads | 372 against 268 ns per sample | `threads/`, load 20-26 |
| Dynamic claiming of 8 parts by 4 threads, typical scene | 11.0 against 9.2 µs per sample | `threads/`, load 10-12 |
| False sharing, one atomic update | same 128-byte line 7.6-11.8 ns; separate lines 2.0 ns; a 64-byte stride once 2.7 ns | `host/data/falseshare.txt` |
| System calls per block, process-wide, 4 participants parked between blocks | 6.02 Unix and 1.01 Mach (the audio thread's wake and the workers' parks) | `threads/out/block_timed_table.txt`, load 6-8 |

Scheduling (macOS 27):

- **Real-time policy plus a workgroup is required under load.** Workers with the
  user-interactive QoS were preempted (worst samples 0.26-4.1 ms). Real-time workers without a
  workgroup often split 4 threads across both clusters at load 10-13 (typical scene: 12.9 µs
  median against 9.2). Placement on efficiency cores, runs with more than 5% of the work there
  (load 9-35): default QoS 90 of 136, real-time only 23 of 133, real-time in the host's
  workgroup 0 of 135, real-time in a private work interval 0 of 151
  (`host/data/ecore_runs.txt`). A 50 µs task takes about 3× longer on an efficiency core.
- **The private interval on the cluster step.** S1 on the typical scene at 4 participants,
  1500 blocks of 128 samples per run, 4 interleaved rounds at load 5.0-5.6
  (`apply-review/out/split_interval.txt`): with the master in its own interval (as a host's
  audio thread) and the workers in a private interval that worker 1 starts and finishes every
  block (the VST3 proposal of 5.6), 9.12-9.34 µs per sample (median of the runs 9.21), against
  9.13-9.30 (9.20) with the workers in the master's interval and 9.22-9.27 (9.22) for real-time
  workers without a workgroup; 0 misses in 6000 blocks each; no worker sample on an efficiency
  core in any run; in all 4 split runs the workers stayed in the master's cluster; the
  interval's start and finish never failed (6636 each). The private interval adds 2 system
  calls per block on worker 1 (8.0 per block process-wide, against 6.0). With 4 jobs per
  block and synthetic tasks the host study found the private interval 5-12% slower than the
  host's workgroup with its hybrid wake and about equal with `os_sync` (load 19-24,
  `host/data/jobs_per_block_summary.txt`). Live, a quiet machine and the host's real audio
  thread decide (A9, Q6).
- **A real-time thread must block every block.** One that ran about 1 s without blocking was
  demoted from priority 97 to 0 (timeshare) between the 1 s and 2 s checks and moved to
  efficiency cores; afterwards a sample took 22-34 µs and 58-100% of blocks missed
  (`threads/out/failsafe_T2_rtwg.txt`, `block_priority_B1024.txt`). Parked between blocks,
  workers kept priority 97 for 15 s at 1024-sample blocks.
- **Parking costs one wake per block,** paid by the audio thread: `os_sync_wake_by_address_all`
  waking 3 parked workers took 0.83-0.88 µs (p50), with p99 5.8-12.5 µs and max 9.3-16.0 µs,
  at load 2.6-3.0 (`threads/out/wake_cost.txt`), and 2.8-3.8 µs (p50) at load 9-28
  (`host/data/summary_all.txt`); 7 workers 8.5-9.6 µs. `std::atomic<uint32_t>::notify_all`
  (libc++, one `__ulock` call) cost the same as `os_sync` with 3 workers: 2.4 / 3.3 µs against
  2.1 / 2.8 (min / median, load 13-22). The last worker was running 10.8-11.1 µs after the
  block started (p50, blocks of 32-128 samples; max 24-27 µs), so a block's first sample took
  about 22 µs against 9.1 steady: about 13 µs per block, 2% of the period at 32 samples, 0.5%
  at 128. At 1024 samples the first sample took 68.6 µs (caches cold after the idle gap). No
  deadline missed with blocks of 32 to 1024 samples; with 25% callback jitter, 0-3 misses in
  1500 blocks.
- **Self-timed workers** (each sleeps until just before the predicted callback; no system
  call on the audio thread) ran at 10.6-11.2 µs per sample with a regular cadence, but with
  25% callback jitter at 16.5-18.3 µs and missed 15-73% of blocks.
- **Oversubscription:** 4-12 timeshare or user-interactive hog threads did not touch
  real-time workers in the workgroup (9.31-9.40 µs, 0 misses); 4-8 competing real-time
  threads at 50% duty, standing in for other audio threads, cost 20-40% (11.3-13.1 µs, 0
  misses at 128 samples). Uncontrolled load (14-112) combined with workers spinning past the
  1 s limit collapsed the barrier (8 threads: 12.9 ms per sample). Hosts whose threads wait on
  graph dependencies were not tested.
- **System calls in the per-sample loop: none** (task event counters; RealtimeSanitizer from
  clang 23 clean, with `sched_yield` in a worker task as a positive control; no `svc`
  instruction in the binary). On macOS RealtimeSanitizer does not intercept `os_sync_*`,
  `__ulock_*`, `semaphore_signal` or `mach_wait_until` (`host/data/rtsan_probe_results.txt`).
  On Linux it does see the wake: LLVM 20's runtime, which CI's `rtsan` and `plugins-rtsan`
  jobs use, intercepts `syscall()` on every POSIX platform, and a `FUTEX_WAKE` or libstdc++'s
  `std::atomic::notify_all` reaches the kernel through it; clang 23's macOS runtime exports
  `wrap_syscall` too (`review-rt/rtsan_clang23_macos_interceptors.txt`). Section 5.8 uses
  that.

---

## 4. The exact parallel formulation of the sample loop

### 4.1 The algebra

String $s$ hangs on host row $h(s)$ with weight $w_s$ (ADR-0001 3.4). Per sample, the
cluster's unknowns are the strings' boundary increments and the host rows' $\Delta$; each
string's hybrid relation $\bar R_s = Z_s w_s\Delta_{h(s)} + R_{0,s} + \sum_i G_{si}e_{si}$
touches the rest only through its row. The system is an arrowhead (bordered block-diagonal),
and the elimination of ADR-0001 3.4 is its Schur complement onto the $H$ rows:

$$
(I + Y_H Z_H)\,\Delta = (f_\text{free} - f)_H + Y_H\big(e_{J,H} - R_{0,H} - \hat G e_S\big),
$$

with $Z_H = \operatorname{diag}_h\big(\sum_{s\in h} w_s^2 Z_s\big)$, constant between control
ticks (ADR-0002 3.7's rank-one service keeps $\mathcal M = (I + Y_HZ_H)^{-1}$ current), and
two per-sample reductions per row, $R_{0,H,h} = \sum_{s\in h} w_sR_{0,s}$ and
$(\hat Ge_S)_h = \sum_{s\in h} w_s\sum_i G_{si}e_{si}$. So:

- each row's strings reduce to their row: two numbers per row per sample;
- the serial solve is today's: $\delta_0 = \text{rhs} - \mathcal MY_H c$ with
  $c_j = Z_j\,\text{rhs}_j + R_{0,H,j}$ ($H^2 = 1024$ multiply-adds), plus
  $\Delta = \delta_0 + \mathcal MY_H\,ge$ over the nonzero columns on contact steps;
- the broadcast back is $\Delta$: 32 numbers.

The contacts have the same shape one level up (4.5): their Schur complement $B$ is block
diagonal by key plus a low-rank coupling through the touched host rows.

**Amended 2026-12-23 (ADR-0012).** On the live board a string hangs on up to four rows with weights
$W_{sj}$ and on its key's local modes; $Z_H$ becomes the matrix $W^{\mathsf T}Z'W$ (ADR-0012 A.1).

### 4.2 Partition: rows and owners

- **The unit is the row** (segment × axis, 32 rows). Each row is owned whole by one
  participant in a sample; its strings' items and its two chains are computed there. By 2.2
  this is Level 0 for every assignment. **Amended 2026-12-23:** on the live board the units are the
  groups of strings and strips of rows (ADR-0012 A.4).
- **Strings ordered by row.** The plan orders strings by row, keeping their order within
  each row. Each row's chains keep their order, so the result is unchanged; each row becomes
  one or two contiguous runs of the contiguous-mode layout (damped and undamped strings).
  Only the audited sums and the energy, which run over all strings, change order (7.1). A5's
  builder emits this order from the start; existing scenes keep theirs.
- **Assignment by LPT** on each row's measured cost (modes weighted by port count, plus a
  per-string term, plus the board as one item). On the typical scene the row partition's
  imbalance is 1.000, 1.008, 1.001, 1.023 and 1.024 at 2, 3, 4, 6 and 8 parts, 1.034 at 12
  and 1.171 at 16; the heaviest row is 7.3% of the work (`profile/balance_typical.txt`).
  Whole segments (both axes together) balance at 1.001, 1.023, 1.024, 1.034 and 1.171 at 2,
  3, 4, 6 and 8, and contiguous ranges of segments worse still (up to 1.35,
  `math/outputs/balance.out`). With the board counted as 2800 mode-equivalents, rows balance
  to 1.00-1.02 for 2-6 participants and 1.02-1.06 for 8; from about 10 the board item
  dominates. Segment ownership is a Level-0 alternative that P4 measures: it keeps a key's two
  polarizations on one participant (4.3) and pads strings across lanes less (6.4).
- **Re-assignment at ticks.** The row-to-participant map may change at any control tick
  (after sleep transitions, under load, after a late worker) at no cost to exactness.
- **Per-key work spans two rows.** Every contact's row spans the hammer port and both
  polarizations' strings at the strike point (`TwoAxisBridge::hammer_row`), which sit on rows
  (seg, v) and (seg, h), possibly owned by different participants. Three pieces of per-key work
  need data from both owners and from the solver: the contact's start and end flows and
  compression update, the backcheck catch (between the contact's tail and the hammer's next
  free pass), and the hammer bank's free pass (an input to the solver's $\varphi$). Section
  4.3 places them; giving them to "the owner of the key's vertical row" without a
  synchronization would race.
- **Not needed now:** splitting a row (Level 1, 2.2). Rows stop balancing only above about
  12 participants.

### 4.3 Three schedules

All three keep ADR-0001 §6's four steps and its "no unit delay anywhere inside a cluster";
they differ only in where the synchronizations sit. In each, the modal part of the free pass
stays fused into the previous apply (the layout's one-pass kernels), so "free terms" below
are the per-string scalar terms. Every synchronization is a completion count of units for a
sample, never a count of participants (5.2).

**S1, three joins per sample (Level 0; built first).** The threads study's prototype, the
profile study's schedule A.

1. Fork. Owners: their strings' free terms (consuming and clearing their external rows) and
   their rows' $R_{0,H}$ chains; one participant also runs the board's free pass; the idle
   contacts' tails of the previous sample run as per-contact items (their ports' end flows are
   final and nobody writes them in this phase). Join.
2. The solver participant (the audio thread): the hammers' free passes for keys in flight,
   $f_\text{start}$ and $\varphi$ of the live set, host rhs and elimination, junctions,
   contacts, solver efforts, scatter.
3. Fork. Owners: per string $\delta_s$, dashpot efforts, $\bar R_s$, the fused modal pass, and
   their rows' chains of $-w_s\bar R_s$ onto the board's efforts. Join.
4. The solver participant: the board's apply and the hammers' applies.
5. Fork. Owners: boundary advance onto the board's end flows. Join.
6. The solver participant: the live set's tail (end flows, junction and contact states), then
   the per-key hooks between samples (the catch). On a job's last sample the idle tails run
   here too, so that nothing is left for the next job.

Measured (steps 1, 3 and 5 as one static gang, without hammers or contacts): 9.0-9.2 µs per
sample at 4 threads on the typical scene, bit-identical (3.6).

**S2, one barrier and two events (Level 0; the target).** The math study's schedule, with the
per-key work placed. Per sample $k$, with $b$ the board's participant and the solver
participant the audio thread:

1. (Tail of sample $k-1$.) After event $E_2(k-1)$, owners advance their strings'
   boundaries onto the board's end flows, compute their strings' free terms for sample $k$
   (consuming and clearing their external rows) and chain $R_{0,H}$ for their rows.
2. **Barrier**: every row's $R_{0,H}(k)$ published (a completion count).
3. The solver participant, in this order: the tail of sample $k-1$ for the live set $L(k)$
   (end flows read from the strings' `flow_now`, which equal `flow_end` bit for bit; junction
   states; each live contact's compression, force history and `ContactState`); the per-key
   hooks (the catch of keys whose hammer is in flight, which reads those compressions); the
   free passes of hammers in flight (consuming their external rows); $f_\text{start}(k)$ of
   $L(k)$'s ports (each equal to the port's $f_\text{end}(k-1)$ unless an event touched it,
   4.4) and $\varphi(k)$; $\delta_0$; on samples with an active solver port, the junctions, the
   contact solve and the solver efforts, released with $\Delta$ (one more event). Every other
   participant computes $\delta_0$ for the rows it needs, from all rows' $R_{0,H}$: the same
   per-row chain over columns as `host_free_phase`, so computing it redundantly needs no
   broadcast and changes no bit. The idle contacts' tails of sample $k-1$ run as per-contact
   items on the row owners under a plan-fixed map, anywhere between this barrier and the
   next; each also refreshes its contact's two-sample can-close bound (4.4), which the solver
   reads at $k+1$. Nobody else reads an idle contact's state in that window: the catch and the
   solve read live contacts only, and a strike is an event between jobs.
4. Owners compute per string $\delta_s$, the dashpot efforts and
   $\bar R_s = Z_s\delta_s + R_{0,s} + \sum_i G_{si}e_{si}$, and chain $-w_s\bar R_s$ onto their
   rows' board efforts, before their modal passes: $\bar R_s$ needs only $R_{0,s}$, $Z_s$,
   $G_{si}$, $e_{si}$ and $\delta_s$, never the modes' apply, so hoisting it is exact. Then
   each owner counts its rows done; all rows done is event $E_1$.
5. Participant $b$ waits for $E_1$, applies the board, publishes the end flows (event $E_2$),
   then runs the board's next free pass and rhs at once (consuming and clearing the board's
   external row), except on a job's last sample, so that ticks, sleep and events between jobs
   stay outside it.
6. Owners run their strings' fused modal passes (apply of $k$, free increment of $k+1$),
   then wait for $E_2$ and continue with step 1 of $k+1$.

On the critical path sit the barrier, the host elimination (0.28 µs, on every participant),
the solver's live-set work of step 3 (for 8 live keys about 0.8 µs: the 8-key proxy's
solver-port, contact-check and tail lines of 3.2), and on contact samples the contact solve
and its release; $E_1$ and
$E_2$ are hidden while the board's apply (about 1.4 µs) is shorter than a part's modal pass
(about 3.5 µs at 4 participants). Verified so far: the order of steps 1-6 with every contact's
tail on the solver after the barrier (the placement the review emulated serially with
contacts, 3.6). The idle tails on the row owners are verified in P1's emulation before P3.
Alternatives, all Level 0 and measured at P4: both rows of any segment with a live key on one
owner (segment LPT costs 1.024 at 4 participants and 1.034 at 6), or one more event before
the solve.

**Multi-pass samples (A6, 4.6).** On a sample where a sub-stepped key may be in contact, step 3
is followed by passes: the runs (each such key's $K$ sub-steps) as items on the participants,
a completion count, then a serial host re-solve on the solver participant with the runs'
forces frozen (host-rate contacts re-solved by their joint Newton), up to 4 passes; the
can-close predicate is evaluated at every host solve. Step 4 waits for the last pass's
release.

**S3, S2 with the row identity (Level 1; Q7: adopted on 2026-12-07 if a quiet machine
confirms the gain, through the gate).** The profile study's schedule C. In exact
arithmetic $\sum_{s\in h}w_s\bar R_s = (Z_H\Delta + R_{0,H} + \hat Ge_S)_h$, so the board's
row efforts are

$$
e_h = e_{J,h} - \big(Z_H\Delta + R_{0,H} + \hat Ge_S\big)_h ,
$$

known right after the host solve. $E_1$ and the per-string reaction chains disappear, and
the board's apply overlaps the strings' modal passes from their start.

- Measured under load (`math/`, 5-7): $-1.2$ µs per sample at $P = 1$, $-0.5$ to $-1$ µs at
  $P$ = 2-3; at 4-8 participants the loaded runs showed no gain, so the gain there is
  unconfirmed. Results are identical for every $P$. Against today: on the contact-free wired
  scene up to $8.5\cdot10^{-15}$ of the scale in the board's end flows and $5.1\cdot10^{-15}$
  in the state (double, 4800 samples); on contact scenes the table of 2.1 (double: up to
  $1.7\cdot10^{-13}$ of the peak, contact forces within $10^{-10}$ relative, Newton
  iterations unchanged; float: no difference in these runs, which is not guaranteed).
- Energy: the host gains $-T(Z_H\Delta + R_{0,H} + \hat Ge_S)_h\bar f_h$ and the strings give
  $T\sum_s w_s\bar R_s\bar f_h$; these are equal in exact arithmetic, so the attachment of
  ADR-0001 3.4 balances to rounding instead of by construction. T3's $10^{-9}$ is
  unaffected. The identity held with engaged dashpots and contact efforts
  (`review-correctness/out/s3contact.txt`).

**Choosing between S1 and S2** needs no decision from you: both are Level 0. S1 is built
first because it is the measured one; S2 follows and replaces it if a quiet machine shows it
faster. The implementation keeps one code path: the parallel step at $P = 1$ is the serial
step (the math prototype's form), so the serial executor of 5.2 runs the same code and
there is no second path to drift; the frozen reference of 2.1 is what it is checked against.

**With the full board (ADR-0004; added 2026-12-07).** The board stops being one
participant's item; its work becomes items of this section's assignment, next to the rows.
L0 has two kinds: mode-range items (the effort scatter, the modal update and the next free
increment), then, after a completion count, port-range items, each port's two chains whole on
one participant in the kernel's lane order. Any partition and any assignment give today's
bits.

- **S1:** step 4's board apply becomes a fork-join over the board's items (for L0 one per
  phase): one more synchronization per sample, two for L0, 0.1-0.15 µs each within a cluster
  (3.7).
- **S2:** step 5's participant $b$ is replaced by every participant. After $E_1$ each runs its
  board items after its strings' modal passes; with L0, $E_2$ becomes "phase 2 done", since
  the port chains are the end flows. The critical path loses the serial apply (1.44 µs today)
  and gains the board's parallel time and L0's second completion count.
- **S3 (Q7):** the board's efforts are known right after the host solve, so the board's items
  can start with the strings' modal passes; Q7's gain is re-measured with the full board.
- **The mics:** L0 leaves them to a trailing participant (4.9).

The Level-1 forms that may follow L0 under the accuracy gate, if ADR-0004 allows their kind,
fit the same places: A's and B's super-blocks are items fixed by the plan (24 at 3,433
modes, never set by the participant count), followed by a fold in a fixed order; B's end
flows need no board event, so $E_2$ disappears. ADR-0004 gives the forms and their
placement in full.

**Amended 2026-12-21: P3's schedule note.** P3's plan (`artifacts/m3/p3/P3-plan.md`, gitignored;
PROGRESS.md open question 29) asked you, in its question 4, to correct this section's schedule texts
and the ones that follow from them (4.6, 4.8, 9.2, 2.2, 7.1, 15.4) where the code P3 builds fixes
other orders. Your answer of 2026-12-18 ("i agree with the recommendations, but for q4 i say just
start building out the kernels code for the common 1-4 port strings") approved it as recommended
except (e), where you chose the alternative; on 2026-12-19 ("yes i approve the follow ups") you
approved the plan's follow-up B, so the note also carries (b)'s corrected count and (e)'s phase graph.
The note lands with P3.4, whose code fixes these orders. The texts it names stay as written; where
they differ from the note, the note supersedes them, and 2.2, 4.6, 4.8, 7.1, 9.2 and 15.4 point here.
Names are settled in code review; R1, R1b, R3, B4a, B4b, R5, G0 and G6 name the phases of P3's plan
(`cluster_job.hpp` has them as built).

- **(a) A6's begin and commit run as group units, not "by their row owners" (4.6).** A sub-stepped
  group's begin (its look, extrapolation, bound, predicate, and its run or idle relation) and its
  commit span the rows of both polarizations, and its contact compressions mix them, so no row owner
  can compute them without segment ownership. Each group is a unit of a begin phase (G0, after the
  sample's host updates and inputs, before R1) and of a commit phase (G6, after the tail), whose
  per-group audit records the solver participant folds in group order (with `min_num` and `booked`).
  Its runs are units of each pass: the decisions stay serial on the solver participant (they write
  the cluster's law-evaluation count), every group is a unit of every pass (an unmarked one completes
  at once), and the re-solve stays serial. 9.2's "its passes join the parallel step in P4" means they
  are *placed* in P4 (per key, the board overlapped, G6 merged into R5); P3 builds them, as 9.1 has
  it.
- **(b) Joins per sample.** S1 has three joins only without groups and without L0. On the A5
  piano it has 5 without L0 (R1, R3, R5, G0, G6) and 8 with the board split: L0's port-range phase
  of the free pass (R1b), and in the apply its mode-range and port-range phases (B4a, B4b); R1's own
  count closes the board's mode-range units (C_B1a), which share R1's table. G6 merged into R5 in P4
  makes 7. Each pass with a run adds one. (The approved text said 5-7; round 2 of P3's plan found 8,
  since C_B1a closes a full phase.) An audited sample runs the board's apply whole (its dissipation
  is one chain in mode order) and opens neither B4a nor B4b.
- **(c) 2.2's table, brought to the code's orders.** T3's energy (`Cluster::energy`) sums the banks
  first, then the strings, the held groups, the junctions and the contacts, not "the strings, then the
  banks". Reductions 2.2 leaves out, each kept as one chain in this order:
  - the groups: their energies in group order; their commit audits in group order, the least contact
    work by `min_num` with `booked` (after the host's contacts). (`min_num` is `bdsm/fp.hpp`'s minimum,
    here and below: the approved text said `fmin`, whose sign of two zeros depends on the compiler;
    PR #19 replaced it in the code);
  - the tick's discarded energy: the banks in bank order, then the strings' banks in string order;
  - $Z_H$ per row: the row's strings in string order (at prepare and at host updates);
  - the solver efforts' scatter onto the effort rows: the solver ports in port order, several onto
    one slot summed in that order;
  - a bank's effort term on the generic path: the ports with a nonzero effort, in port order, in
    blocks of up to four; its one-port elements' scatter onto the port flows in element order, after
    the modes' sums; its audited dissipation in mode order, then the elements' in element order;
  - the output path: `radiate`'s two chains per mic in mode order, its carry in sample order; the
    volume velocity in mode order; the FDN's drive and tail in sample order;
  - the catch: the caught energy in key order.
- **(d) The audited fold order, written down** (7.1; 15.4; the research note's A4), as
  `Cluster::step<true>` builds `ClusterAudit`, each step a chain in the order named:
  1. the parametric work of the sample's host update (at a tick);
  2. the strings' bank audits (dissipation, external and gross work), the host-rate strings in string
     order;
  3. the banks' audits in bank order (and their elements' dissipation, the high band's part);
  4. per string, in string order: an engaged dashpot's dissipation (also into the damper part), the
     gross-work term, the constraint-mode external work;
  5. the junctions in junction order; then the contacts in contact order (the laws' dissipation, the
     actual work, its least by `min_num`), added to the dissipation after the junctions';
  6. the groups in group order (each group's record: dissipation, the damper part, external work, the
     contacts' parts, the least contact work with `booked`, the gross work);
  7. the tick's discarded energy: banks, then strings.

  Places reserved for the terms to come: a bank's parametric work every sample, at step 1 beside the
  tick's; radiated energy per bank, at step 3 beside the bank's audit; external work from delayed inputs
  (M7's couplings), after step 5; a dissipation part per law kind, inside steps 5 and 6.
- **(e) A string's mode ranges in P3 (15.4, 7.4): the alternative.** Every string that is not
  sub-stepped can be split at Level 0: generic-path strings (five or more bank ports) through P3.4's
  range entry points, one- to four-port strings through the fused kernels' own range form, which P3.5
  builds with its kernels, tests and benchmarks. A row that holds a split string takes the strings
  form, a unit per string and two fold units that chain the row's reductions in string order with the
  same `fmadd`s. Its phase graph: before X2, R1 (the string units' free passes and mode ranges), R1b
  (their port ranges) and R1c (the free fold units: $R_{0,H}$ in string order, the hybrid terms); after
  X3, R3 (the apply fold units: the dashpot efforts and the reactions chained onto the board's row
  effort from the scattered $e_S$), R4s (the mode ranges' applies) and R5 (the port ranges, then the
  boundary advance), whose count precedes X6. A split string has two counts per pass, the last before
  X6.
- **(f) S1 as P3 builds it: two departures from this section's text, both the same bits as
  `step()` under S1.** The external rows are cleared at the end of the sample, as `step()` clears
  them, not by the free pass that reads them (4.8 and 2.4 item 5): under S1 no free pass runs early,
  so the two give the same bits, and S2 needs the move (P4). Every contact's tail runs serially on the
  solver participant, not the idle ones as per-contact items of the next fork (S1's step 1): telling
  idle from live needs P2's live set, and P4 makes the idle tails units.

**Amended by ADR-0006 (2026-12-23).** On a sample with a loud string (M4) only the solver
participant knows the host's motion, because that string's answer is not proportional to it:
every participant waits for the solver's release, as it does today when a hammer touches. The
solver chains the two directions' sums, then the strings' in string order, so the result still
does not depend on the number of participants. S3's row identity gains one term per loud string,
the pull of its stretch. The audit counts the stretch's energy inside each string's (15.3,
requirement 9), and what changes hands when a string takes up or leaves the force is parametric
work, in the fold's step 1 (ADR-0006 2.7 to 2.9).

**Amended 2026-12-23: the live board** (ADR-0012 6.2 and A.4). Three joins under S1, one barrier and
three events under S2, and a second group of participants that runs the board one block ahead.

**Amended 2026-12-23 by ADR-0017 (not built yet).** S2 and S3 are not built. In their place the
strings go in blocks of 16 samples. The threads meet twice in a block: together they finish the
last block and run the next one ahead, and in between the audio thread solves the bridge 16 times.
S1 stays, for bodies that cannot go in blocks and as the frozen step of the tests. Beside the live
board only the strings' group changes in this way; the board's group keeps its blocks of four, one
block ahead.

### 4.4 The serial path, made smaller exactly

This comes first (Q2): it is exact, it helps at every thread count including one, and every
speedup of 3.5 depends on it.

1. **Active lists, restricted to work whose result is exactly known.** The live set $L(k)$
   holds every contact whose key's hammer is in flight and every contact whose conservative
   can-close bound fails. Kept by events (a throw, a catch) and refreshed at every sample.
   - *Skipped for contacts outside $L(k)$:* the contact check, the joint residual,
     `contact_increment` and the solver's other per-contact loops; $\varphi$, the solver
     efforts and the effort scatter of ports that only such contacts use (their efforts are
     exactly zero).
   - *Skipped for resting hammers:* a hammer bank's free and apply passes, from the second
     sample after its catch. Measured on the detuned proxy: a caught hammer bank was
     stationary bit for bit (position, velocity and port flows) on every sample but the first
     after the catch, where the free pass recomputes its stale free flow from rest (80 of
     about 2.09 M hammer-samples, all of them first samples, only the free flow;
     `apply-review/out/p2keep.txt`). Its port's flows are then exactly zero.
   - *Kept for every contact, every sample:* the compression integration
     $d \mathrel{+}= \tfrac T2(\text{rate}_0 + \text{rate}_1)$, the force history and the
     physical fields of `ContactState` (force, compression, rate), with `active = false`,
     `converged = true`, zero iterations and warm start, and `start_compression = d` for a
     contact outside $L(k)$. Its `free_increment` and `half_T_b` describe a scalar problem the
     solver did not pose; for such a contact they are not computed, and the telemetry
     documents it.
   - *The start flows reused:* for a string port, `free_run` sets `flow_now = flow_end` and
     `hybrid_terms` sets `v_b_now = v_b`, and for a bank port `free_pass` sets `flow_now =
     flow_end`, so $f_\text{start}(k+1) = f_\text{end}(k)$ bit for bit unless an event
     touched the port in between, and a contact's $\text{rate}_0(k+1)$, the same terms in the
     same order, equals its $\text{rate}_1(k)$. Measured over 24 000 samples with strikes,
     catches, impedance changes at ticks and external efforts, detuned and undetuned, float
     and double: 0 of 11.2 M string-port comparisons differed; 152 of 2.1 M hammer-port
     comparisons differed, every one after its key's strike or catch
     (`apply-review/out/p2keep.txt`). So a contact's tail computes one rate per sample and
     recomputes $\text{rate}_0$ only after an event at its key.
   - *Why the compression is not frozen:* 3.4 (7.3-10.2% of the board's output after a
     restrike). Resyncing it from the string point's displacement at the throw instead is
     Level 1 and would amend ADR-0001 5.4: Q11, proposed no, and answered so on 2026-12-07.
   - *The can-close bound* is A6's predicate, adapted to host-rate keys: without contact force
     each mode's energy is non-increasing, so a string's modal flow at port $i$ stays within
     $W_i\sqrt{2E}$ (plus the host's motion through the constraint mode), and a contact whose
     $d$ plus that rate bound over the step stays below zero cannot close. Evaluated over two
     samples from the previous sample's state, so that the solver at $k+1$ reads bounds the
     row owners refreshed during sample $k$ (4.3). A debug build runs the exact test beside it
     every sample and fails on any disagreement.
   - *Result:* skipped items contribute exact zeros to chains that start from $+0$, so the
     sums are unchanged, and every skipped output is the $+0$ today's loops write: P2's
     on/off test (7.4) compares bits, signed zeros included. Gain on the proxy: 5.9-7.4 µs of
     the 9.8 (3.4).
2. **Contact loops over the live set.** `joint_residual`, `contact_increment` and the
   solver's scans run over $L(k)$ only (their $F$ is zero for the rest). On the proxy's ff
   chord: 135 to 9.2 µs per contact sample, same Newton path (measured with only the struck
   keys' hammers in the cluster, which is what live-set loops compute for the live
   contacts). Level 0.
3. **The board off the critical path:** overlapped with the strings (S2, S3); its dot blocks
   in eight-port NEON (6.3: $-18\%$, bit-identical); and, once it is the critical item (from
   about 4-5 participants; the math study proposes the split for 8 or more), its modal update
   split by modes and its port sums by blocks of ports, each port's sum still whole on one
   thread, with one more synchronization among its helpers: Level 0 (`math/`, option 10).
   With the full board (3,433 modes or more) this split is needed from the start, at every
   participant count above one. ADR-0004 built it as L0 and found it bit-identical to
   today's serial step at 1, 2, 3, 4, 6 and 8 participants in the closed-loop engine
   (`BridgeKey` C7 with contacts and 30 of 32 rows at zero effort; a wired cluster of 318
   strings; per-sample hashes of the double intermediates, 4800 samples each;
   `full-board/revise/out/closed_key_48000.txt`, `closed_wired_48000.txt`).
4. **Per-key work placed** as in 4.3: the live set's on the solver, the idle contacts' tails
   as items on row owners.
5. **The output path trailing the cluster** (4.9).

The A5 builder must not put idle contacts into today's loops: as measured, an 8-key ff chord
would take 8.5 times its block deadline.

**Amended by ADR-0006 (2026-12-23).** Item 1's can-close bound rests on each mode's energy not
growing by itself. With the force of stretching that holds only for the whole string, so the $E$
of a loud string's bound is its energy in both directions and in the stretch together (ADR-0006
2.9).

**Amended 2026-12-23 by ADR-0017 (not built yet).** In blocks a struck key is solved against the
short sums of its strings. The live set stays, and so does the placing of the keys' work.

### 4.5 Contacts

**Amended 2026-12-23 by ADR-0016 (built in M3 but for the place: each hammer is solved by itself,
those of the keys without small steps still one after the other on the solver's thread).** Every key
solves its own hammer and its own dampers with its strings, before the participants meet at the bridge. In 4.3's schedules
contacts and small steps then belong to the strings' phase; the joint solve on the solver's
thread stays only for touches close to the bridge.

ADR-0002 Q11 stands: one joint Newton over all active contacts, ADR-0001 5.4's rules
unchanged (16 joint evaluations, the tolerances, the checked fallback). This ADR changes
where it runs and what it scans, not what it computes.

- **Where.** On the solver participant, between the barrier and the release (S2 step 3).
  Owners wait only on samples with an active solver port, a flag known at the barrier.
- **What it scans.** The live set (4.4 item 2): Level 0.
- **Not parallelized inside, for now.** A Newton step's linear algebra (1-3 µs) is not split.
  Law evaluations split across participants are Level 0 (each $\Phi_c$ is a pure function; the
  merit is folded in contact order) and cost two synchronizations per evaluation round. At
  0.13 µs per fork-join and 27.4 ns per evaluation (`math/outputs/contact_bench.out`), four
  participants gain from about 13 live contacts on; the 8-key chord has 23, and its 9.2 µs
  serial solve is the critical path. P4 measures the split on the chord, and A5 on
  `BM_PianoChordFF`, before it is ruled in or out.
- **Making it cheaper (exact):** fewer scans (above), warm starts, the law's `pow` (2.5: the
  same function on every path).
- **The bordered linear step (Level 1; Q10).** The contacts' Schur complement splits exactly
  as $B = B_\text{loc} + U\,\mathcal MY_H\,U^\mathsf T$: $B_\text{loc}$ is block diagonal by key
  ($T/m_H$ for pairs on one key plus $\cos^2\theta\,Y_v + \sin^2\theta\,Y_h$ on the diagonal);
  $U$ has two nonzeros per contact ($-\cos\theta\,G_v$ and $-\sin\theta\,G_h$ at the key's
  rows). A Newton step then needs a ≤ 3×3 solve per key, sums over keys in key order, and
  one $R\times R$ solve over the touched rows ($R \le 32$); $\det J = \det J_\text{loc}\cdot
  \det(I + \mathcal MX)$. It is the same algebra as the dense LU and agrees with it to rounding
  ($2.2\cdot10^{-14}$ of $\max|dF|$ over 320 chords with $\kappa$ from $10^{-2}$ to $10^3$;
  $\le 7.9\cdot10^{-16}$ in C++). Inside the Newton, a step changed at that level moved the
  chord's converged forces by up to $5.9\cdot10^{-11}$ relative and added 50-127 iterations to
  98 937 (emulated, 2.1). Measured on the real piano data (load 13.4), µs per linear step,
  dense LU against bordered:

  | Chord | Contacts / touched rows | Dense LU | Bordered |
  | --- | --- | --- | --- |
  | spread, 10 keys | 26 / 20 | 2.09 | 2.15 |
  | spread, 20 keys | 53 / 30 | 12.0 | 5.34 |
  | spread, 30 keys | 81 / 32 | 37.0 | 6.63 |
  | clustered, 10 keys | 30 / 6 | 3.07 | 0.93 |
  | clustered, 20 keys | 60 / 10 | 16.4 | 1.88 |
  | clustered, 30 keys | 90 / 14 | 49.8 | 2.91 |

  The coupling across keys is weak ($|B_{cd}|/\sqrt{B_{cc}B_{dd}}$ at most $1.2\cdot10^{-5}$,
  median $2.3\cdot10^{-11}$; within a key $1.4\cdot10^{-2}$ to $1.1\cdot10^{-1}$) but kept
  exactly: nothing is lagged, so Q11 of ADR-0002 is untouched. It wins when the contacts
  outnumber the touched rows, so the choice between dense and bordered must be a deterministic
  rule (dense when $C \le R$). Decide after A5 measures `BM_PianoChordFF`: approved on
  2026-12-07 for A5 to decide by that measurement, and if chosen it lands only through the
  accuracy gate (2.1).

### 4.6 Sub-stepped keys (ADR-0002 §6, built in A6)

**Amended 2026-12-23 by ADR-0016 (built in M3 for the keys in small steps).** A key that is being played is one unit:
its strings, its hammer, its small steps, run once. The passes described here stay in the
code for touches close to the bridge, and their loop as the general means of requirement 5.

A6 (on `m3/substep`; it waits for its integration with `milestone/m3`, which adds dampers on
its sub-stepped keys, below, and then for your review) adds sub-stepped string slots to `Cluster`
(`add_substep_string`, the hybrid relation $Z^{(K)}$, $R_0^{(K)}$ of ADR-0002 6.4 on the host's
rows), a `SubstepGroup` per key whose fast side is a cluster of its own at $K f_s$, and the
pass structure of 3.4. It touches `Cluster::step`, which P3 rewrites, so it is reviewed and
merged first (Q2): it was built from 2400ccf, before the dampers' speedup, and merging it
after P3 would mean a hard merge of 5178 inserted lines in 28 files (`git diff --shortstat
2400ccf m3/substep` at 2401d3d; 3399 at 6358b7c, before its review's and verification's
fixes).

- **Idle** (the can-close predicate holds): a sub-stepped key's strings are ordinary strings
  with the collapsed $A_n^K$ map, computed by their row owners. Level 0. (4.3's schedule note of
  2026-12-21, item (a): a group's begin and commit run as group units, its runs as units of each
  pass.)
- **In contact:** each pass runs the runs (every live or possibly closing key's $K$
  sub-steps, at the extrapolated or the solved flow) as items, one per key, on the
  participants; a completion count; then the serial host re-solve on the solver participant
  with the runs' forces frozen and the host-rate contacts re-solved; up to 4 passes per host
  sample (4.3, "multi-pass samples"). Each run's results are folded into its rows in key
  order, so any placement of the runs is Level 0, and the placement may follow the number of
  keys in contact sample by sample (all on the solver for one key; spread for several).
- **Cost on the critical path:** per pass one synchronization and one host re-solve with its
  joint Newton; the runs divide among the participants. `BM_TopChordFF`'s single-threaded
  worst blocks (3.4: 74% of the period at 5 keys, 114% at 8, 144% at 10; 69, 107 and 135% on
  average over the strike blocks) are measured on the parallel step at P4; T21 includes those
  scenes.
- **The can-close predicate** of A6 is the one P2 uses (4.4).
- **Dampers on sub-stepped keys: a gap in A6 as committed, being closed now.** At 2401d3d a
  sub-stepped group refuses a string with a dashpot port (the dashpot couples the string's
  modes, so the per-mode collapsed map and the superposition do not apply; `m3/substep`'s
  PROGRESS.md, open item 3). At 48 kHz the sub-stepped set includes the damped keys G2 to F6,
  so as committed those keys cannot be damped. The per-mode loss that open item proposed is the
  fallback your decision of 2026-12-06 excludes: physical dampers on every damped key, whatever
  they cost (PROGRESS.md at bd14aaf). A6's integration with `milestone/m3`, being built now in
  another workflow, adds physical dampers on the sub-stepped keys. Its design and its cost are
  not known here and are not estimated: they come with its own record and review, before A6 is
  merged (Q2). How a damped sub-stepped string runs, idle and in contact, is that design's; the
  parallel step is written over the integrated cluster (Q2(c)), its passes as above, and T21
  takes the damped sub-stepped keys as scenes (7.4).

### 4.7 Sleep (ADR-0002 §3)

- Under the rest model a sleeping string is a row-sum constant; its row owner adds it, in
  the row's chain at the string's place in plan order, so A4 defines its arithmetic once in
  the serial step and the parallel step reproduces it.
- Wakes are local to the row owner (a waking string changes only its row's terms). The
  bridge gate (ADR-0002 3.5) is per row.
- Sleep changes rows' costs; the assignment is re-balanced at ticks (4.2).
- The sleeping host's matrix-vector work stays A4's (ADR-0002 2, item 4); the other active
  lists of that item move to 4.4.

### 4.8 Control ticks, events and external efforts

- Events and ticks run on the audio thread between the facade's sub-blocks
  (`core/include/bdsm/engine/engine.hpp`: `render()` is called per 1-32 samples), while the
  workers spin (5.3). They stay serial and Level 0.
- A job ends with its last sample's tail and starts with its first sample's free terms: on a
  job's last sample S2 runs no early free pass (step 5) and the deferred tail runs before the
  job returns, so a tick's host updates, a sleep decision and an event land between the same
  two operations as in today's `step()`.
- **External efforts** are consumed once: each external row is cleared by the free pass that
  reads it (the bank or string keeps its own copy for the sample's apply and audit), not at
  the end of the step (2.4 item 5); under S1 as P3 builds it they are cleared at the end of the
  sample, the same bits (4.3's schedule note of 2026-12-21, item (f)). A job carries a per-sample
  external-input buffer (rows × samples) for efforts that arrive within a block, such as M5's
  sidechain drive, so that jobs need not shrink to one sample to carry them.
- **Host updates.** The rank-one updates of the 32-row block at a tick stay serial: a pedal
  release costs 23.9 µs at one tick, and during a damper ramp (30-100 ms) every tick commits
  updates, about 0.75 µs per sample, all on the critical path (3.5's pedal-release row).
  Later, if ticks dominate a worst block: the per-string parts of a tick (a damper's $Z_s$,
  $G$, $Y$) are items and can go to row owners; the rank-one updates stay serial.

**Amended 2026-12-23 by ADR-0013, ADR-0014 and ADR-0016 (the last built in M3).** Within a plan no
tick changes the host's matrix, so the host updates above fall away. New numbers for a
string's modes are computed by the participant that owns the string, as units of a tick job
that is due at its own tick.

**Amended 2026-12-23 by ADR-0017 (not built yet).** When a damper moves, its string's short sums
are made anew at each tick by the thread that owns the string. The block before the tick is
finished with the old ones.

### 4.9 The output path

The high-band drive, the FDN tail (0.14-0.19 µs per sample), the two mics (0.52) and the
case (0.14, about 4 µs per sample during a case chord) are one-way: the cluster never reads
them. They run on another participant, trailing the cluster within the same block from
per-sample values the cluster captures (the drives; the board's radiation inputs), and the
block returns when both are done, so **no latency is added**. The radiation runs on the
board's participant before its next apply. Bit-identical: 0 of 38 400 outputs differed over
9600 samples (`math/outputs/H_pipe.txt`). It takes about 0.8 µs per sample off the serial
path (more during case chords). The safety limiter stays last, on the audio thread.

With the full board (ADR-0004) the high-band drive and the FDN leave the board's path, and
the two mics become `radiate`'s serial double chains over every mode: on the stand-in's
Kirchhoff count, 8.3 µs per sample at 3,433 modes and 48 kHz (13.8 µs at load 28-35), 0.4-0.7
of a trailing participant, off the critical path. The trailing participant reads each
sample's mode velocities, which the board's phase-1 items copy into a per-block ring (13.7 KB
and 0.19-0.20 µs per sample; `full-board/revise/out/radiate.txt`, `radiate_r2.txt`). On the
Kirchhoff count, if ADR-0004 Q5 keeps every mode to 0.45 fs at 96 kHz (6,898 modes; pending),
`radiate` alone takes 16.9 µs there, 162% of the period (30.4 µs under load), so it needs two
trailing participants, one per mic, or Q8(b)'s eight partial sums, approved through the gate
(6.5 measured them about 7 times faster on today's chains). If the 96 kHz cap stays near the
top of the audio band instead (Q5's alternative), `radiate` covers about the 48 kHz count,
3,433 modes, about 8.3 µs against the 10.42 µs period (13.8 µs at load 28-35), and one
participant suffices on a quiet machine.

With Mindlin's count (ADR-0004 Q2, pending; 9,265 modes at 48 kHz) these sizes no longer
hold, because `radiate`'s chains grow with the mode count. At 48 kHz it takes about 22.4 µs,
more than the 20.83 µs period (scaled linearly from 8.3 µs:
`artifacts/physics-roadmap/fix-r2/g4_costs.txt` §1, `joint-r3/jr3_numbers.txt` §2), so it
needs two trailing participants, one per mic (about 11.2 µs each), or Q8(b)'s partial sums. At
96 kHz one participant per mic no longer fits: about 22.4 µs against the 10.42 µs period with
the cap near the top of the audio band (11.2 µs per mic), about 84 µs with every mode to 0.45 fs
(34,763 modes; 42 µs per mic). There Q8(b)'s partial sums are needed, and whether they then fit
at those counts is not measured (6.5 measured them on today's 227-mode chains). A's and B's
mics run inside their items (0.8-1.6 µs on the Kirchhoff count).

**Amended 2026-12-23 by ADR-0007 (not built yet; it comes with M4).** The microphones no longer read the
board's modes. A one-way stage behind the cluster filters the strings' forces on the bridge, by a partitioned
convolution in blocks of 64 to 3,584 samples. What falls due within a block is a trailing job as here. The later
parts are the multi-block units that 15.3's requirement 6 kept possible, the FFT is requirement 8's, and the stage
lies outside the audits (requirement 9) and sleeps by itself (requirement 10); ADR-0007, section 8.

**Amended 2026-12-23 by ADR-0017 (not built yet).** In blocks the outputs are summed once per
block.

### 4.10 Multi-sample forms (not now)

Two exact-in-exact-arithmetic forms were derived and checked in float64 (8 strings × 24
modes, 4 rows, a 40-mode board, 1280 samples; `math/outputs/multisample.out`):

- **One-step look-ahead:** $R_{0,H}(k+1) = \sum_s w_s c_s^\mathsf TA_s\xi_s(k) + (\sum_s
  w_s^2h_s[0])\Delta(k)$ overlaps sample $k+1$'s serial solve with sample $k$'s apply. Within
  $6.4\cdot10^{-15}$ (flows) and $2.8\cdot10^{-14}$ (state); about +33% modal flops.
- **$N$-sample block superposition:** strings run $N$ free samples, the solver runs $N$ host
  solves, strings apply the block's $\Delta$s; 2 synchronizations per $N$ samples; within
  $7.4\cdot10^{-15}$ at $N$ = 1, 8, 32. But the Markov parameters
  $H_h[m] = \sum_s w_s^2c_s^\mathsf TA_s^mb_s$ change whenever a coefficient does (dampers ramp
  every tick), the board stays serial per sample, and the boundary takes the exact-arithmetic
  $v_b + \delta$ instead of the board's actual end flow, an unrecorded rounding-level snap
  per step against ADR-0001 3.4's no-drift invariant.

Both are Level 1 at best and cost more work than the synchronizations they save
(0.1-0.7 µs measured). Revisit look-ahead only if big chords' contact solves dominate after
4.4 and 4.5.

**Amended 2026-12-23.** That holds for the strings. For the live board a block form pays, for another
reason: the board's tables are read once in four samples, and its work moves to other cores
(ADR-0012 6.1).

**Amended 2026-12-23 by ADR-0017 (your answer to its question 1; not built yet): adopted.** The
strings and the simplified board take the $N$-sample form, with $N=16$. The objections above are
met. New short sums for moving dampers cost 3 µs a sample on one core. The simplified board goes
in blocks too. Each row's speed is carried through the block with its rounding beside it, so that
no drift builds up. And the cost counted here left out the way to memory, which is where the time
goes.

**Amended 2026-12-28 by ADR-0021 (your answer to its question 1; built on a branch).** The full
board played live solves strings and board once for 32 samples, by a solution made beforehand and
without a lag.

---

## 5. Threading model

### 5.1 Who owns the threads

The core describes parallel work; the front ends own the threads.

- **Core** (`core/`): the executor interface, a serial executor, the job functions and their
  synchronization on `std::atomic` words (the claim tickets 64-bit: 5.2's protocol note of
  2026-12-19), templated on a wait policy (5.3). The core itself provides only the pure-spin
  policy: no threads, no atomic wait or notify, no OS clocks, no system calls, no allocation.
- **Plugin** (`plugin/common/worker_pool`): real-time workers per platform (5.6).
- **bdsmrender and bdsmcore** (`bindings/`): a non-real-time pool with the same job code and a
  spin-then-park wait policy. The policy itself lives in a small header-only target outside
  `core/` (working name `pools/`), which the test pools and the plugin's offline bounces use
  too: a departure from this section's placement, recorded in 5.2's protocol note of
  2026-12-19. 5.2's P6 note of 2026-12-20 (its item (a)) extends it: the pools' JUCE-free
  machinery, the plugin's included, lives in `pools/` too.
- **Tests:** a test pool that can delay, drop and reorder participants, and a deterministic
  interleaving executor (7.4).
- **Cortex-M7:** the serial executor only.

### 5.2 The core's executor interface and the job protocol

Called once per job and once per block, never per sample, so DESIGN.md's rule against virtual
calls in per-sample loops holds. A sketch (names to be settled in code review):

```cpp
namespace bdsm::rt {
// A job: fn runs on 1 to max_participants() threads at once, the caller among them. The
// results never depend on how many run it, which thread runs which unit, or when they arrive.
struct Job {
  void (*fn)(void* ctx, int participant) noexcept BDSM_NONBLOCKING;  // one instantiation per wait policy
  void* ctx = nullptr;
  std::uint64_t fp_control = 0;  // the caller's floating-point control register
};

class Executor {
 public:
  [[nodiscard]] virtual int max_participants() const noexcept = 0;  // 1: serial
  // Block boundaries. begin_block may wake parked workers: the one system call of 5.8, made
  // at most once per block id. After end_block, workers may park.
  virtual void begin_block(std::uint64_t block_id) noexcept = 0;
  virtual void end_block() noexcept BDSM_NONBLOCKING = 0;
  // Publishes job as a new generation and runs it on the caller and on up to
  // `participants - 1` workers. Returns when every unit of the job's last sample is complete;
  // never waits for a worker that has not claimed a unit.
  virtual void run(const Job& job, int participants) noexcept BDSM_NONBLOCKING = 0;

 protected:
  ~Executor() = default;
};

class SerialExecutor final : public Executor { /* fn(ctx, 0) on the caller */ };
}  // namespace bdsm::rt
```

**The job protocol.** The review's ThreadSanitizer run showed the prototype executor letting a
worker that took no part in one job read the next job's descriptor while the caller wrote it
(3.6). The protocol:

1. **A generation counter.** Each job gets the next 32-bit generation $g$.
2. **An immutable descriptor**, written by the caller into slot $g \bmod 2$ (its fields
   atomics, read relaxed) and published by storing $g$ with release. A worker that acquires
   $g$ reads the descriptor and re-reads the generation; if it moved, it discards what it read
   (a sequence lock), so no worker ever acts on a half-written descriptor.
3. **Claims tagged with the generation.** Each unit (a row; the board, or with the full
   board each of its mode-range and port-range items; the output path; an idle contact's
   tail block; a sub-stepped key's run) has a claim word on its own 128-byte line. A
   participant takes a unit for sample $s$ of job $g$ by compare-and-swap to $(g, s)$; a
   straggler holding an older $g$ cannot claim, and every shared write follows a successful
   claim.
4. **A row is claimed for a whole sample:** its reactions and modal pass of $s$ and its
   boundary advance and free terms of $s+1$, so its phases never split between participants
   (S2 step 1 needs the row's step 6). A participant that arrives late joins at a sample
   barrier, never in the middle of a sample.
5. **Completion counts, not participant counts.** S2's barrier is "every row's $R_{0,H}$
   published", $E_1$ "every row's reactions done", $E_2$ "the board's end flows published",
   the release "the solver's efforts published"; each a counter or flag tagged with the
   sample. With the full board, L0's phase 1 adds one more count inside the sample ("every
   mode range done"). Nobody waits for a participant, only for units.
6. **`run()` returns** when every unit of the job's last sample is complete. A worker that
   then finds the generation closed returns to waiting without touching shared state.
7. **Floating-point state:** each participant loads `fp_control` at its first claim in a job
   and restores its own at the job's exit (2.4 item 3).

What the protocol cannot absorb: a participant descheduled while it holds a claimed unit
stalls that sample with an unbounded wait, since nobody can take back a unit whose owner may
still write. Mitigations: real-time policy plus a workgroup, at most one participant per
performance core, and a **block-level stall detector**: a block in which the caller waited
on a claimed unit for more than a set share of the period drops the participant cap to 1 for
the following blocks, restored after a run of clean blocks.

- **One job per facade sub-block** (1-32 samples). Inside it the participants run the sample
  loop of 4.3 with the core's synchronization, padded to 128 bytes per participant
  (`kCacheLine` is 64 today, too small on Apple silicon; a separate `kSharingGranule = 128`
  keeps the arena's alignment as it is).
- **Per-sample hooks inside a job:** the catch of keys in flight (on the solver, S2 step 3),
  the energy and audit records of audited builds (per-string records written by owners and
  folded by the solver in plan order, 7.1), and the per-sample external inputs (4.8). A5's
  catch is written as such a hook.
- **The facade:** `Engine::prepare(sample_rate_hz, max_block, rt::Executor* = nullptr)`; null
  is serial. The executor outlives the engine and changes only in `prepare()`, which keeps
  today's rule that `prepare()` never runs concurrently with `process()`. A real-time-safe
  participant cap per block (`set_participants`) lets the front end adapt (5.4, 5.5); it never
  changes the output.
- **Function effects:** the job function type carries `[[clang::nonblocking]]`, so
  `-Wfunction-effects` checks every job body (the host study's prototype compiles clean this
  way); `begin_block` is the one function outside it (5.8).

**Amended 2026-12-14: several solver clusters in one job.** Your answer, "yes", was to the
question whether P3 should handle several independent coupled systems from the start. It came
from the drums and winds research (`artifacts/research/engine-implications.md`, 4.1, items A1-A3).
A drum kit (7-12 solver clusters), a pool of wind voices and an organ each hold several solver
clusters that one block advances together, while this section's units all belonged to one. So P3
builds the protocol for several from the start. Nothing the piano computes changes, since M3 runs
one cluster:

- The job descriptor, the claims and the completion counts are keyed by solver cluster. A unit
  names its cluster, and each cluster counts its own phases (item 5), so a job may hold several
  clusters, each with its own sample loop and barriers.
- A unit may span a whole sub-block, for a solver cluster that synchronizes with no other inside
  the job: a wind voice, or a drum coupled to the others only through delays at least a sub-block
  long. Its claim carries a scope beside item 3's sample tag.
- One synthetic scene joins P3's own check: two clusters, one of them a sub-block unit, at P = 1-8
  bit for bit against the serial step, under ThreadSanitizer. It joins the interleaving executor
  and T21 later (P1.4).

The couplings between clusters (delayed air between drums, an organ's chest and its pipes) and
their exactness rules belong to M7 and M9, through their own ADRs.

**Amended 2026-12-19: P3's protocol note.** P3's design adds to the protocol above, and P3's plan
(`artifacts/m3/p3/P3-plan.md`, gitignored; PROGRESS.md open question 29) asked you about it in its
questions 1 and 2. Your answer of 2026-12-18, "i agree with the recommendations, but for q4 i say
just start building out the kernels code for the common 1-4 port strings, and you can run the
quiet machine sessions tonight", approved both as recommended: 1(a)-(f), 2(a) and 2(c) below. On
2026-12-19, "yes i approve the follow ups", you approved the plan's follow-up A, so the note also
carries the protocol additions of the plan's second review, marked "follow-up A". The sketch,
items 1-7, the bullets and the amendment above stay as written; where they differ from this note,
the note supersedes them. Names are settled in code review; R1, R5 and R8-R8c name rules of P3's
plan.

- **Claim tickets** (1(a)): 64 bits, `generation(44) | phase instance(14) | kind(6)`, instead of
  item 1's 32-bit generation, and item 3's claim words hold them in place of $(g, s)$. They
  compare as unsigned integers, and a claim succeeds only over an older ticket. The kind bits
  name the phase kind. With 32 bits compared in modular order, a unit whose phase stays closed
  for about 12 hours (one-sample jobs at 48 kHz) to 16 days (32-sample jobs) refuses every claim
  once it opens, and the block hangs; A6's run units while no key is struck are such units. 44
  bits last 11.6 years of one-sample jobs at 48 kHz.
- **`JobCall`** (1(b)): `fn` takes a `JobCall` (the type `JobFn`, nonblocking as the sketch's
  `fn` is), which passes it the generation, the job's cap, its kind (15.4), `fp_control` and the
  wait policy's state, beside the context and its participant index. The job code tags its
  claims with the generation, so it keeps no job counter of its own.
- **`Executor::quiesce()`** (1(c)): blocking, off the audio thread; when it returns, no worker is
  inside any `fn`. A bound cluster's `init()` (follow-up A) and `prepare()`, its assembly's
  `init()` and the destructors call it. Without it, a straggler still inside `fn` after `run()`
  has returned (item 6) meets re-zeroed claim words or freed memory.
- **`Executor::retire(last job)`** (added 2026-12-23 by ADR-0014 4.5; built in M4): off the
  audio thread; it returns when no worker is inside that job or an earlier one, and none can
  enter one again. Later jobs go on undisturbed. `quiesce()` keeps workers out of every job
  that is published before it, which would leave the audio thread alone while the sound
  runs; `retire` lets a plan be taken down under it.
- **`begin_block(block_id, participants)`** (1(d)), so that a block run at $P = 1$ (5.5's light
  blocks) wakes nobody. With follow-up A it is declared `BDSM_NONBLOCKING`, so that a nonblocking
  block function can call it, and its wake is 5.8's one annotated escape: the body that notifies
  is exempt from `-Wfunction-effects` and runs under `__rtsan::ScopedDisabler`. This replaces the
  sketch's `begin_block` and, in the bullet on function effects above, "`begin_block` is the one
  function outside it". It wakes only when a worker sleeps, with the fence pairing `ParkWait`
  uses for its waiter count, so a worker that parks just as the block starts is not skipped:
  `begin_block` advances the block word, makes a seq_cst fence, then reads the sleeper count; a
  worker counts itself as a sleeper, makes a seq_cst fence, reloads the block word and waits
  only on the value it loaded. Either the worker sees the new block or `begin_block` sees the
  sleeper.
- **2.4 item 10 extended to reads** (1(e)): a participant touches a job's shared state, reads
  included, only through a unit it has claimed. Before its first claim it reads only four things
  (R1): the validated descriptor, immutable plan data, the protocol's words, and the preference
  maps (5.4's LPT maps). Item 10 now says so.
- **Rows under S1** (1(f)) are claimed per sample and phase; item 4's whole-sample claim is kept
  for S2. Under S1 a row's step-1 work (4.3) is light and its step-3 work heavy, so a claim for
  the whole sample would fix step 3's balance from step 1's timing.
- **The claim order of drivers and trailing units** (follow-up A). A driver runs one cluster's
  sample loop in the job: participant 0 runs the main cluster's, so the solver stays on the audio
  thread (5.4), and another cluster's driver may be claimed as a sub-block unit. A trailing unit
  (4.9) waits on its cluster's captures. `SpinWait` is the core's pure-spin policy and
  `SerialSync` the serial executor's. As P3's plan words them:
  - R8: a unit that waits on a driver is never claimed by that driver's participant before its
    loop ends.
  - R8a: a participant that holds a unit that waits (a driver, or a trailing unit) claims only
    its own cluster's phase units until that unit ends, never a sub-block unit. Phase units never
    wait, so a participant holds at most one unit that waits.
  - R8b: a trailing unit is claimable only by a participant that holds nothing, and only once its
    cluster's driver is claimed (by another participant, then) or has finished. The main
    cluster's driver counts as claimed from the job's start.
  - R8c: after its own driver, participant 0 takes the sub-block units still unclaimed, drivers
    before the others, and the plan's order puts every driver before its trailing units.
    `SerialSync`, whose waits are no-ops, then runs each driver before the units that read its
    captures. The job plan checks this order when it is built.

  With R8a-R8c a driver always progresses (it claims its own unclaimed phase units), so its
  captures do, and no two participants can wait on each other. Without them, two claimed drivers
  could each take the other's trailing unit and wait forever, and participant 0 could take a
  trailing unit before anyone drives its cluster: a hang under `SpinWait`, and under `SerialSync`
  a silent read of an empty capture ring.
- **`end` after the last capture** (follow-up A). A cluster's release word holds its driver's
  open phase as a ticket, and a ticket of kind `end` closes it. Every wait leaves on a newer
  generation or on `end` (R5), so `end` is released only after the job's last sample has been
  captured: released earlier, it would let a trailing unit leave before the captures it reads.
- **One `JobFn` type and one `run()`** (2(a)), as the sketch has them. Inside a job, the park and
  its wake are named escapes of the non-real-time wait policies only: each declared nonblocking,
  its body exempt from `-Wfunction-effects`, and run under `ScopedDisabler`. The real-time pool
  cannot instantiate those policies, because it static-asserts `Wait::kRealtime`;
  RealtimeSanitizer and the probe's regions run `SpinWait` inside jobs. So 5.8 and 7.2 now call
  the wake the one escape on the real-time path. The alternative, an attribute conditional on the
  policy, needed a second job-pointer type and a second `run()`.
- **Where `ParkWait` lives** (2(c)). `ParkWait`, 5.3's spin-then-park policy, lives in a small
  header-only target outside `core/` (working name `pools/`), which P3 creates and P6's bindings
  and the plugin's offline bounces reuse. 5.1 keeps atomic wait out of the core and names
  `bindings/` and the test pools, so a new top-level target departs from 5.1's placement; this
  note records it, and 5.1 points here.
- **Aligned on 2026-12-19, after P3.2.** Four sentences written before these decisions now say
  what they imply: 5.8's and 7.2's RealtimeSanitizer runs and 9.1's P6 exit use `SpinWait` inside
  jobs, parking only between blocks (2(a)), and 7.4's elastic row has a late worker join at the
  next phase under S1 (1(f)). Your words: "yes, correct and move on to the next phase of implementation".

**Amended 2026-12-20: P6's note.** P6 builds the pools (9.1's row), and P6's plan
(`artifacts/m3/p6/P6-plan.md`, gitignored; PROGRESS.md open question 30) asked you, in its question
4, about what P6 builds where the accepted text says otherwise or leaves a gap. Your answer of
2026-12-20, "yes to all except: 11. i would rather not have to pause spotlight", approved question 4
as recommended: all eleven items below, (a)-(k), in one docs commit before P6.1's code, with 4(e)'s
DESIGN.md rows applied in it; CLAUDE.md's "Audio path" line, which the plan proposed for you to
apply, is applied in the same commit on your "yes to all". The sketch, items 1-7, the bullets and
the notes above stay as written, as do 5.1 and 5.3-5.8; where any of them differs from this note,
the note supersedes it, and 1.4, 5.1, 5.3, 5.6, 5.8 and 9.4 point here. Names are settled in code
review.

- **Placement** (4(a)). The JUCE-free pool machinery lives in `pools/` beside `ParkWait`, in two
  interface targets: `bdsm::pools` (the block pool, the thread classes, the timed spin, the
  participation logic, the fork guard) and `bdsm::pools_workgroups` (macOS: the private interval, the
  ring and the membership logic, with AudioToolbox), so bdsmcore never loads CoreAudio. This extends
  the departure from 5.1 you approved for `ParkWait` (2(c) above). The plugin, bdsmcore and the tests
  then share one copy, and a Homebrew-LLVM CI job can check the macOS code without JUCE. The
  alternative kept 5.1's placement (`plugin/common/worker_pool`, `bindings/`) and would write the
  block-word logic twice.
- **The real-time pool runs `TimedSpin`** (4(b)): `SpinWait`'s spin plus relaxed, lazy timing of
  participant 0's waits on claimed units, by site, which the stall detector needs, with no escape
  and no ordering on protocol words. "`SpinWait` inside jobs" in 5.8, 7.2 and 9.1 then means this
  spin family, and its evidence is earned on `job<TimedSpin>`.
- **The time-constraint values** (4(c)). Workers take the caller's own period, computation and
  constraint, read off the audio path through the caller's port and set on the workers through
  theirs; until then their class is pending and the pool runs at $P = 1$. Every value is clamped:
  constraint = max(period, 50 µs); computation = min(max(x, constraint/2, 50 µs), min(constraint,
  50 ms)), x the requested computation. Read literally, 5.6's "period and constraint the block's
  duration, computation its busy share" from `max_block` gives workers deadlines up to many times
  later than the host thread's (AU hosts' maximum slice is often far above their buffer), and the
  kernel rejects every worker above about 2,400 samples at 48 kHz, or at 4 samples or fewer. The
  alternative: values from `max_block` with computation equal to the constraint (a busy share of
  one), clamped the same way: simpler, with the late deadlines.
- **Retired workgroups are released by the message thread only** (4(d)), which 5.6 already allows
  ("or the message thread does"), once no worker is joined to the slot or syncing with the ring.
  5.6's reason changes: a joined worker holds its own reference, so it cannot be left with a freed
  workgroup; the hazard is that a last release frees memory on a real-time thread.
- **5.8's per-thread list, and the DESIGN.md and CLAUDE.md lines** (4(e)). The list becomes: each
  worker makes at most one park per block, plus on macOS the private interval's start and finish by
  its driver (once each per block, while in the interval) and a workgroup join and leave at its
  start, at a membership change (the ring's, or between the ring and the private interval) and at
  its stop. `os_workgroup_max_parallel_threads` is read at prepare, off the audio thread, and the
  workers' time constraints are set from the message thread, not by the workers. DESIGN.md L547,
  the source of truth, allowed on "worker threads running audio work" only "one park per block on
  each worker", T5 (L570) checked the same, and CLAUDE.md's "Audio path" line said the same. As
  written they forbade the interval's start and finish, which 5.8 already names, and the joins and
  leaves this note adds. With your approval the note carries these rows, in 9.4's form (DESIGN.md's
  lines at eaa8e8e), applied in its commit; L547's second sentence also writes down decision 2(a),
  which L547 predates. The alternative, reading L547's "(ADR-0003)" as handing the list to the ADR,
  would have needed no DESIGN.md change.

  | Line | Before | After |
  | --- | --- | --- |
  | L547 | "No allocation, locks, syscalls, logging or file I/O on the audio thread or on worker threads running audio work, except one wake of parked workers per block on the audio thread, from one reviewed function outside the per-sample loop, and one park per block on each worker (ADR-0003). All memory comes from an arena sized when the plan compiles; threads are created, given real-time priority and their memory touched off the audio thread." | "No allocation, locks, syscalls, logging or file I/O on the audio thread or on worker threads running audio work, except, outside the per-sample loop: one wake of parked workers per block on the audio thread, from one reviewed function; at most one park per block on each worker; and on macOS the workers' workgroup calls that ADR-0003 5.8 names (the private interval's start and finish by its driver, once each per block, and a workgroup join and leave at a worker's start, at a workgroup change and at its stop). Pools that are not real time (the offline bounce, bdsmrender, bdsmcore) may also park and wake within a block (ADR-0003 5.2). All memory comes from an arena sized when the plan compiles; threads are created, given real-time priority and their memory touched off the audio thread." |
  | L570 (T5) | "... per thread, no system call in a per-sample region, at most one wake per block on the audio thread and one park per block on each worker" | "... per thread, no system call in a per-sample region, at most one wake per block on the audio thread, at most one park per block on each worker, and on macOS only the workgroup calls ADR-0003 5.8 names" |
  | L731 | the brief's copy of CLAUDE.md's "Audio path" line | CLAUDE.md's line as you approved it (below), verbatim, as 9.4 keeps the two in step |

  And CLAUDE.md, your file, takes this line in the same commit, as you approved it:

  ```markdown
  - Audio path: no locks, syscalls, logging or I/O, except the one per-block worker wake on the audio thread, at most one park per block on each worker and, on macOS, the workers' workgroup calls, of ADR-0003. Mark process functions [[clang::nonblocking]].
  ```
- **Class failures** (4(f)). A worker whose class call fails leaves one participant fewer; a class
  that cannot be matched at all (Linux's `EPERM`) leaves one participant. 5.6 says both, in two
  places.
- **"Never efficiency cores" means performance level 0, read by index** (4(g); 5.5): M5 Pro and Max
  have "super" and "performance" tiers and no efficiency cores, so a name-based reading breaks
  there.
- **The VST3 driver is fixed at prepare** (4(h)): the lowest-index worker whose join returned 0,
  where 5.6 says "the lowest-index worker present in the block's first job". A start or finish from
  a non-member aborts the process, and an election per block among the workers present would need a
  wait or a race. A block the driver misses runs without the interval, counted.
- **The rest rule, in place of 5.3's unconditional park** (4(i)). A worker parks at a block's end
  unless the next block is already open; then it joins at once, unless it has not blocked for N ms
  (100 ms), when it parks on the open block's word, sits that block out, and the next `begin_block`
  wakes it. 5.3's purpose holds: no worker runs a second without blocking. A literal park at the end
  of every block cannot block when the next block is already open (the wait returns at once on a
  changed word), and forcing it would cost every other block in back-to-back sequences. So 5.8's
  "one park per block" reads "at most one park per block, and at least one every N ms".
  *(Built 2026-12-30:)* the workers rest one after the other. They sleep in the same gaps, so their
  rests fall due in the same block, which the caller then played alone. Now a block gives a rest to
  one of them, and the others ask again in the next. A worker that has not blocked for one and a half
  times N rests in any case, so "at least one every N ms" is one every 1.5 N.
- **The offline pool's parks and wakes within a block** (4(j)). Between a block's jobs it spins
  2 ms, then parks early, and its `run()` may wake those workers once per block id, through a rejoin
  bit in the block word. That wake is a named escape of a non-real-time pool, which P3's protocol
  note above does not list (it lists the wait policies' parks and wakes only). The offline pool may
  therefore park twice per block (early, and at the block's end) and wake twice (`begin_block` and
  `run`), which the per-block criteria allow for non-real-time pools only. 5.3's cap "well below the
  demotion limit (about 1 s)" is for spinning real-time workers; 2 ms is the offline pool's.
- **The stall measure and the adaptive cap's evidence** (4(k)). The stall detector above says
  "waited on a claimed unit for more than a set share of the period", without saying the longest
  wait or the total. The measure: participant 0's longest single wait at a sample-scope site, or its
  excess over its own busy time at the job-scope site, against max(25% of the period, 250 µs);
  never the total, which counts a slow but progressing unit like a descheduled holder. The stall
  detector and the adaptive cap act on the real-time pool only; blocks at $P = 1$ and blocks shorter
  than the late threshold give no evidence, rests and budget exclusions are not absences, and
  repeated firings back off. *(Built 2026-12-30:)* a worker that is still at work for an earlier
  block, in a job that goes ahead of the caller, is neither late nor absent. How long it takes to
  join counts from when it came out of that job. Otherwise a full piano whose work fills nine
  tenths of the time loses its sixth thread for being busy, and with five it falls behind.
- **The park on Linux, in place of 5.3's `std::atomic<uint32_t>::wait`** (added on 2026-12-21, after
  P6.2; your words: "i approve adding it"). On Linux the block word's park and wake are the futex
  calls (`FUTEX_WAIT`, `FUTEX_WAKE`), after a 4 us poll of the word, so that a rest counts as
  blocking only if the worker slept.
- **The workers of a ring that gives up go to the private interval** (added on 2026-12-22, after P6.3;
  your words: "i approve both"). When the ring of the host's workgroups is full, or was changed more
  than eight times within a second (P6's plan), the workers go back to the pool's private interval
  until the next prepare. 5.6 has the workers of a full ring leave and stay out.
- **Who may join a workgroup** (added on 2026-12-22, with the line above), where 5.6 has it that only
  time-constraint threads may. Measured on macOS 15 and 27 on 2026-12-22: any thread may join. The
  pools join only workers whose class call succeeded, all the same.

The values in (i) and (k) are provisional, as the plan's question 11(b) proposes, which your
exception to question 11, about pausing Spotlight, leaves as recommended: P6 reports every firing and
re-tunes them from its sessions of record and at A9 in Live; they never change the bits. That
exception changes the measurement protocol for P6's numbers of record; 7.5 records it.

### 5.3 Jobs, spinning and parking

**Amended 2026-12-20 (5.2's P6 note).** The note supersedes three bullets below: the real-time
pool's pure spin is `TimedSpin`, `SpinWait`'s spin with the timing the stall detector needs (its
item (b)); the rest rule replaces the unconditional park at the end of every block (item (i)); and
the offline pool spins 2 ms between a block's jobs, then parks early, and its `run()` may wake it
once more per block id (item (j)).

- **Wait policies.** The job function is a template on its wait policy, so every pool runs
  the same arithmetic: pure spin for the plugin's real-time pool (the core's policy), spin
  then park (`std::atomic<uint32_t>::wait`) for bdsmrender, bdsmcore and the test pools, and a
  deterministic interleaving policy for tests (7.4). A pure spin has no escape: under
  oversubscription it waits as long as the OS deschedules a participant, which is why only
  real-time pools use it.
- **Within a job,** participants spin on atomics between phases. The portable spin hint is
  `isb` (or `yield`): 1-5% better than none. `wfe` is used only as a wait armed by an
  exclusive load of the watched word (`sevl`, `wfe`, `ldaxr`, as the threads study's `fj.hpp`
  does), in the platform layer; after a plain load, a `wfe` waits for the next event or
  interrupt, which Linux's arm64 event stream sends every 100 µs, about five samples.
- **Between sub-block jobs of one block,** workers spin until `end_block()`, with a cap well
  below the demotion limit (about 1 s), so a block costs one wake, not one per sub-block:
  with 4 jobs per block the wake cost fell from 7.3-8.2 µs to 3.2-3.9 µs per block with 3
  workers (`host/data/jobs_per_block_summary.txt`). An offline block longer than the cap may
  wake the workers once more, counted per block id.
- **At the end of every block** each worker parks, unconditionally, so a worker never runs
  for a second without blocking (3.7), offline bounces included.
- **Parking:** `std::atomic<uint32_t>::wait` and `notify_all` in the pools: libc++ on macOS 11
  and later (one `__ulock` call, measured the same as `os_sync`, 3.7), `WaitOnAddress` in
  MSVC's library, a futex in libstdc++. One call per block on every OS, no Mach semaphores.
  **Waking:** the audio thread wakes parked workers at most once per block, in
  `begin_block()` (5.8). **Amended 2026-12-23:** once per group of workers: with the live board
  a second time, for the board's group, one or two samples after the first (ADR-0012 6.2, 7.1).
- **Never** a mutex or condition variable on the audio path (JUCE's `AudioWorkgroupDemo`
  uses both, and RealtimeSanitizer flags `pthread_mutex_lock` and `pthread_cond_signal`).

### 5.4 Late and absent workers

A static gang (each participant owns fixed rows; everyone waits for everyone) is the fastest
measured form, but it stalls a whole sample when one participant is descheduled, collapses
under heavy load, and deadlocks if a host pool runs participants one after another
(`host/data/gang_compare_summary.txt`: at 12 threads the static gang never finished; with
default QoS at 8 threads it ran a 9.3 ms median block against a 2.67 ms period, while an
elastic job finished in 1.2-1.8 ms). Rule: **the audio thread never waits for a participant
that has not claimed work**, implemented by the protocol of 5.2.

- Rows have preferred owners (the LPT map), so in the normal case each participant claims
  its own rows with an uncontended compare-and-swap on lines nobody else touches and keeps
  its cache locality.
- A participant that finishes its rows claims any row still unclaimed for that sample, so an
  absent or late worker's rows are done by others; the audio thread can run a whole sample
  alone. This also absorbs the first sample's wake latency (3.7), which a static gang pays in
  full.
- The board, the trailing output path, the idle contacts' tail blocks and the sub-stepped
  runs are claimable units with preferred owners too; the solver's work (the live set, the
  host solve, the contact Newton, the re-solves) stays on the audio thread, which is always
  present.
- Cost: fully dynamic claiming took 11.0 µs per sample at 4 threads against 9.2 for the
  static gang (3.7). The affinity-first form is not measured; a quiet-machine measurement
  under S1 and S2 is a condition of P4 and P6, and section 10's numbers are revised with it.
  If its claims cost too much, a static gang may serve as a fast path within a block once
  every participant has checked in, never before: a performance choice, needing no decision
  from you.
- **Adaptation:** the front end measures each block. It lowers the participant cap when
  workers are absent or late, or when the stall detector fires (5.2), never because the work
  is heavy: a heavy block needs more participants, not fewer. The participant count for the
  work itself is chosen per block (5.5).

**Measured on 2026-12-24 (P6's half of the condition above, under S1).** On a quiet M2 Pro, in
double, on the typical scene with the board split, the affinity-first form costs 0.2 µs a sample
more than a static gang that claims nothing at 4 threads (13.9 against 13.7), and 0.45 at 3 (17.9
against 17.4). Units given out anew in every phase cost another 0.6 at 4, round by round
(`bench/bdsm_pools/bdsm_pools_claims.cpp`, twelve rounds; PROGRESS.md, P6's closing entry). So no fast
path without claims is needed. P4's half falls away with S2 (ADR-0017).

### 5.5 How many threads, and where

- **Auto means threads on demand.** At each block's start the front end knows the predicted
  work: the active rows, the live contacts and the sub-stepped keys, and A8 calibrates a cost
  model from them. It chooses the smallest participant count that fits a target share of the
  period, so light blocks run on the audio thread alone, with no wake and no spinning, and
  workers are used only by the blocks that need them.
- **Caps:** at most the cores of one performance cluster (4 on the M2 Pro,
  `hw.perflevel0.cpusperl2` = 4), where the fastest fork-join measured costs 0.1-0.15 µs
  against about 3× that across clusters and 5-8 threads were slower than 4 (3.6); at least
  one performance core left to the host (3 on a chip with 4); the workgroup's
  `os_workgroup_max_parallel_threads`, which is a per-client recommendation that ignores load
  and other clients (`os/workgroup_object.h`); and a process-wide budget shared by every BDSM
  instance. None of these sees the host's other tracks: Live 11.3.43 imports
  `os_workgroup_max_parallel_threads` and joins its own engine threads to the same workgroup,
  so the cap does not prevent oversubscription. At 4 participants the typical scene costs
  about 1.8 cores for 1.06 cores of work (section 8), and every worker also spins through each
  serial contact solve; the adaptation sees only BDSM's own blocks, not the delay it causes
  other tracks sharing the deadline. Section 13 (Q5) presents these costs, with "Off" as the
  conservative default; you approved Auto on macOS and Off on Windows on 2026-12-07.
  **Amended 2026-12-23:** the caps hold per group: the live board (ADR-0012) has two, each on a
  core cluster of its own. With three threads for the board one core of the chip stays free; with
  four, which today's plate and ADR-0007's four microphones need, none.
  **Amended 2026-12-28:** ADR-0021's piano has one group of up to six threads over both
  clusters; two fast cores stay free. It needs five of them at least, so its light blocks do not
  go to the audio thread alone. It stays awake while the host's transport runs and for two
  minutes after its last sound.
  **Built 2026-12-28:** the instrument says both numbers itself. `Engine::threads_best()`: under
  Auto the plan goes on into the next cluster for it, as far as the cores go that the host leaves.
  `Engine::threads_needed()`: neither the stall detector nor the adaptive cap lowers its count
  below that; the rules that look after the machine still do. That piano answers six and five.
  It has no use for more than its best, so a count that the user sets gets no more either. The
  others answer as before.
- **More than one cluster** only where a quiet machine shows that a larger scene, or a
  schedule with fewer synchronizations, gains from it (M-series Max and Ultra chips have more
  clusters). Not in M3's defaults. **Amended 2026-12-23:** the live board is such a scene (ADR-0012
  7.1): on one cluster it does not fit into a sample, on two it does. It is never chosen without
  the player's setting.
- **Never efficiency cores:** real-time policy plus a workgroup kept workers off them in all
  286 measured runs, and in this revision's 8 (3.7).
- **When a preference change applies:** workers are created at `prepare()`; the user's
  preference then acts as the real-time-safe cap, so lowering it applies at the next block
  and raising it up to the created count likewise; more threads than were created wait for
  the host's next re-prepare. On Windows, "Off" creates no threads. Since P6.5 the plug-in
  reads the preference when the host prepares it or, if its settings file says so, also while
  it runs: it then looks at the file twice a second, and a change applies as above. Reading at
  prepare only is the default (your decision of 2026-12-22).

**Amended 2026-12-23 by ADR-0017 (not built yet).** The job protocol, the waiting and the rules
for late workers stay. A job has one parallel part per block of 16 samples instead of three per
sample; two more meetings per sample come only while hammers or loud strings are in play. Two
presets take eight threads and give up the limit of one core cluster and the fast core left to the
host: the live board, and in milestone 4 "Live, loud".

### 5.6 Platforms

**Amended 2026-12-20 (5.2's P6 note).** Where this section differs from the note, the note holds:
the pools' JUCE-free code lives in `pools/` (its item (a)); workers take the caller's own time
constraint, clamped, set through their ports from the message thread (items (c) and (e)); retired
workgroups are released by the message thread only (item (d)); a failed class call leaves one
participant fewer, and a class that cannot be matched at all one participant (item (f)); and the
VST3 driver is fixed at prepare (item (h)).

**The scheduling-class rule.** Participants spin-wait on one another, so a worker in a lower
scheduling class than the caller causes priority inversion, and one in a higher class can
starve a caller that runs the serial solve. A worker participates only in the caller's
scheduling class and priority; the class is cached off the per-sample path (from the host's
contract: real time unless the host says otherwise through `isNonRealtime()`, an offline
render or a validator's flag), and checked at job publish. If workers cannot match (Linux's
`EPERM`, an MMCSS failure, rejected time-constraint parameters on macOS), the pool runs with
one participant and reports it. Non-real-time callers (`isNonRealtime()`, pluginval's and
auval's render threads, Live's offline export, bdsmrender) get the spin-then-park policy of 5.3
and workers of their own class. P6 runs the validators with threads on in a 3-vCPU virtual
machine before A9.

**macOS** (the reference; `host/` read the SDK 27.0 headers, Apple's documentation, JUCE
9.0.6's sources and Live 11.3.43's binary):

- Workers are created in `prepareToPlay` on the message thread and stopped in
  `releaseResources` and the destructor; never on the audio thread. Their stacks and buffers
  are touched there (5.8).
- Each worker sets `THREAD_TIME_CONSTRAINT_POLICY` at start (period and constraint the
  block's duration, computation its busy share including spinning), checks the call's
  result, and runs with one participant fewer if it fails; not `juce::Thread` defaults. Only
  time-constraint threads may join a workgroup (`os_workgroup_join` returns `EINVAL`
  otherwise). A block longer than the declared period cannot be covered by any declaration,
  and quantum expiry makes a worker holding a unit preemptible: the stall detector of 5.2
  catches the consequence.
- **AU (v2, v3) and Standalone:** JUCE calls `audioWorkgroupContextChanged` on the audio
  thread (from the OS-cached render context observer, or the Standalone player when the
  device's workgroup changes). It stores a `juce::AudioWorkgroup` copy (a retain; JUCE 9.0.6
  uses `FixedSizeFunction<64>`, no heap) in a small ring with a generation counter; each
  worker re-joins on its own thread at its next job (the token must be destroyed on the
  joining thread); a null workgroup (a non-real-time render) means leave. The audio thread
  never releases a workgroup: a release could free it while a worker is still joined (JUCE's
  `TokenProvider` holds the raw handle without a retain). The last worker to leave a retired
  workgroup releases it, or the message thread does; a slot is reused only after every worker
  has left it; if the ring is full, workers leave and stay out until the next prepare. Live
  11.3.43 joins its engine threads to the device workgroup (its binary imports
  `os_workgroup_join`), so the AU should receive Live's workgroup through the observer:
  inferred, verified at A9 in the Live version A9 uses (9.2).
- **VST3:** there is no public way to obtain the host's workgroup (Steinberg, 2023-05-15:
  "We won't expose the os workgroup via an API"; nothing in VST 3.8.1; JUCE's VST3 wrapper
  never calls the callback). Proposal (Q6, approved on 2026-12-07, settled after A9's
  placement check): a private interval from `AudioWorkIntervalCreate`
  that every worker joins, driven by a fixed role: the lowest-index worker present in the
  block's first job calls `os_workgroup_interval_start` with the block's start time (read by
  the audio thread at `processBlock` entry) and a deadline one period later, and the same
  worker calls `os_workgroup_interval_finish` at the end of the block. Both calls must come
  from a member,
  both fail during a concurrent configuration change, and a start fails after a start that
  was never finished; after an error the driver finishes the interval if it is open and the
  next block starts afresh, and repeated failures leave the workers without the interval
  (counted and reported). The audio thread cannot join (`EALREADY`), so the scheduler sees
  neither its share of the work nor its cluster. Measured on the cluster step: as fast as the
  workers in the master's interval, workers in the master's cluster, no efficiency core
  (3.7); placement in Live is checked at A9 before Q6(a) is settled. It is an undocumented use
  of Apple's "asynchronous thread" case. Never the private libdispatch TLS key or the
  AudioToolbox SPI.
- **Deployment target:** none is set today (local builds default to macOS 27). Workgroups and
  libc++'s atomic wait need macOS 11 (Q6; you approved macOS 11 as the minimum).
  - **Amended 2026-12-20:** P6.0 (PR #16, merged as 5a48ae3) sets it. `CMAKE_OSX_DEPLOYMENT_TARGET`
    is 11.0, a cache entry set before `project()` (a value given with `-D` is kept), and
    `pyproject.toml` repeats it, so bdsmcore's wheel is tagged `macosx_11_0_arm64`. The core, the
    tests, bdsmcore and the plugins record macOS 11.0 as their minimum, and a call to a newer API
    without an availability check now warns (an error under `-Werror`).

**Windows** (no hardware here; CI only):

- Proposal (Q5, approved): threads Off by default on Windows until measured on Windows
  hardware (M11).
  When on, one process-wide pool with a fixed, small number of MMCSS registrations (2),
  registered at its creation: MMCSS's 32-thread default is shared with the host, and
  per-instance pools that registered threads could make a later host engine restart fail to
  get MMCSS for the host's own threads.
- Each worker calls `AvSetMmThreadCharacteristicsW(L"Pro Audio")` at start and
  `AvRevertMmThreadCharacteristics` at exit, and `AvSetMmThreadPriority` to match the host's
  audio thread; on failure the pool runs with one participant.
- **Never** `juce::Thread::startRealtimeThread` on Windows: it sets the whole host process to
  `REALTIME_PRIORITY_CLASS`.
- Hosts size their own audio threads against MMCSS (Live 11.3.20 limits its threads to those
  that get the highest priority; Live 12.4 can exceed 32 through the real-time work queue).
  Prefer the highest `EfficiencyClass` through CPU sets on hybrid CPUs; park with
  `WaitOnAddress`. The real-time work queue ("Pro Audio" RTWQ items) is evaluated on Windows
  hardware in M11.

**Linux** (CI and bdsmrender only; plugin distribution is a non-goal): try `SCHED_FIFO` at the
caller's priority; on `EPERM`, one participant (never normal-priority workers under a
`SCHED_FIFO` caller, which would run only in the real-time throttling slack); futex parking;
no rtkit (priority at most 20, 25 threads per user, a canary that demotes every real-time
thread).

**Hosts' own pools:** CLAP's thread-pool extension runs tasks that the host may serialize and
blocks the audio thread in `request_exec`; the protocol of 5.2 makes the same job run
correctly there (participants restore their floating-point state at exit). No CLAP build
before M11. Windows RTWQ fits the same design.

**No new dependency:** the pools use system interfaces only (the macOS workgroup and
AudioToolbox calls JUCE already links, `avrt` on Windows, pthreads on Linux) and the C++
standard library's atomic wait, in the plugin and bindings layers; the core gains none.

### 5.7 Offline, Python and embedded

- **What runs offline, and why** (your decisions of 2026-12-06, PROGRESS.md open question
  22). Whatever does not change while playing is computed offline as tables (the body's and
  the air's modes, port and mic weights, transfers), by the offline tools, never in the audio
  path. Whatever reacts to the player runs live: strings, hammers, dampers, contacts, pedals
  and the body's coupling at the bridge. A performance whose live part does not fit in real
  time yet is not simplified: it renders offline in bdsmrender, on the same plan and the same
  jobs, with the bits a live run would give, while the optimization work continues; the
  plugin's offline bounce gives the same bits. By section 10's estimates that covers, today,
  passages with ff chords on the full board (their contact samples need 126-146% of the
  period at 4 participants with L0), typical playing with L0 toward the high end of S2's range
  (82-102%) and, if ADR-0004's per-string ports are approved, every M3 scene. So bdsmrender
  runs every job kind with no real-time cap, tick work that takes longer
  than its tick included (section 15, requirements 2, 6 and 13). Offline is where such a
  scene runs while the work goes on, not where it stops: the live parts are built for real
  time. **Amended 2026-12-23:** the live board of ADR-0012 is your exception, beside the full model
  and not instead of it. An offline bounce gives a live run's bits when it is set to "as played".
  **Amended 2026-12-28:** beside it, since ADR-0021, the full board in blocks. A bounce "as
  played" goes by its live rule.
- **The plugin's offline bounces** (`isNonRealtime()`) use the spin-then-park policy with
  non-real-time workers (5.6); workers park every block (5.3), and the output is identical to
  a real-time render.
- **bdsmrender:** the same jobs on a non-real-time pool created when the engine is prepared;
  `bdsmrender --threads N`, by default the cores of one performance cluster at the
  user-interactive QoS with the spin-then-park policy (default-QoS threads touched efficiency
  cores in 90 of 136 runs). Batch renders in several processes should pass `--threads 1`.
  With no deadline, bdsmrender may use more than one cluster where a scene gains from it
  (requirement 12; the per-string board measured fastest at 8 participants, section 15); the
  bits do not depend on the count. Single-threaded the full board's typical scene runs at
  about 1.6-2.1 times real time on 32 rows (3.2); with per-string ports at about 22 times with
  L0 and 12-13 times with A or O (estimates from measured parts, ADR-0004 1.4 and 6.10).
- **bdsmcore:** one thread by default; `threads=` opts in. Pool threads never touch Python;
  `bdsmcore` already releases the GIL around `render`. A `pthread_atfork` child handler marks
  the pool dead, so a forked child (multiprocessing) renders serially instead of waiting on
  threads it does not have.
- **Cortex-M7:** the serial executor only. With `BDSM_EMBEDDED` the participant count is 1 at
  compile time and the synchronization points compile to nothing; no `std::thread`, no
  atomic wait or notify. It runs the same algorithm in the same order as the desktop and is
  bit-identical only to itself (2.6).

### 5.8 The audio-path rules

- The per-sample region stays as today: no allocation, lock, system call, logging or I/O,
  on the audio thread and on workers alike. Job bodies are `[[clang::nonblocking]]`.
- **One exception on the audio thread (Q3, granted on 2026-12-07):** once per block, and
  only if a worker is parked, `begin_block()` wakes the parked workers with one call
  (`notify_all` on the pool's atomic word: `__ulock_wake` on macOS, `WakeByAddressAll` on
  Windows, `FUTEX_WAKE` on Linux), outside the per-sample region. Cost with 3 workers:
  0.8-3.8 µs per block at the median depending on load, p99 5.8-12.5 µs and max 9.3-16.0 µs
  at load 2.6-3.0; 8.5-9.6 µs with 7 (3.7).
- **Per-thread criteria:** the audio thread makes at most one wake per block, outside the
  per-sample region; each worker makes at most one park per block, plus with VST3 on macOS
  the driver's interval start and finish; nothing inside a per-sample region on any thread.
  5.2's P6 note of 2026-12-20 extends this list (its items (e), (i) and (j)): on macOS a
  workgroup join and leave at a worker's start, at a membership change and at its stop; at least
  one park every N ms; and, in the offline pool only, two parks per block on each worker and two
  wakes per block by its caller (`begin_block` and `run()`, item (j)).
  Process-wide counters cannot check this (6.02 Unix calls per block at 4 participants,
  parks included, 3.7).
- **Policed dynamically as well as statically:**
  - The wake is the one annotated `-Wfunction-effects` escape on the real-time path and is
    wrapped in `__rtsan::ScopedDisabler` (`sanitizer/rtsan_interface.h`; a no-op without
    `-fsanitize=realtime`), so RealtimeSanitizer on Linux, which sees `syscall()`, polices
    every other system call precisely. Inside a job, the park and its wake are named escapes of
    the non-real-time wait policies only, which the real-time pool cannot instantiate (5.2's
    protocol note of 2026-12-19). The core RealtimeSanitizer suite and the `plugins-rtsan`
    harness run the real-time pool's instantiation at 1, 2 and 4 participants: `SpinWait` inside
    jobs, its workers parking only between blocks (aligned 2026-12-19: 5.2's protocol note).
  - Linux CI installs a seccomp filter on the audio thread and the workers for the
    per-sample region.
  - On macOS, task counters are read only over windows in which no worker can park, and a
    test-only shim counts wake calls per block id; `task_events_info.faults` is counted too.
  - `-Wfunction-effects` runs in CI only in the Linux clang 20 jobs; GitHub's macOS runners
    use AppleClang, which may lack the flag (clang 20 added it). P6 verifies the macOS-15
    runner's compiler and, if it lacks the flag, builds the macOS pool code with Homebrew
    LLVM in a CI job; the local `apple` job keeps checking it with Apple clang 21.
- Workgroup joins and leaves run on the workers (documented as real-time safe); thread
  creation and the real-time policy are set off the audio thread.
- Worker stacks and every per-participant buffer are touched at `prepare()` on every
  platform, so no first-touch page fault, a kernel entry like any other, lands in a block;
  tests count page faults per thread window (`task_events_info.faults` on macOS, `getrusage`
  on Linux).
- **Built 2026-12-28 (ADR-0021, section 9):** memory that has been touched may go again. When
  macOS is short of memory it takes away pages that nobody has read for 16 to 30 s, such as those
  of a string that rests, and the next blow on that key waits for them. So while a host plays live
  an ordinary thread of the plug-in's reads one byte of each of these pages every four seconds
  (`pools/page_rounds.hpp`), and none of them counts as unused. The core only says which memory it
  is (`rt/memory_keeper.hpp`); the plug-in's own code and constants, read at the prepare as before,
  are in the round too. One round over the 205 MB of the piano on the small live board takes
  0.5 ms, and its blocks take no longer than without. A page that goes all the same is fetched by
  that thread. *Wiring the memory* (`mlock`) would be a promise where this is a habit. It was built
  first and given up: on the M2 Pro the piano's blocks then took up to 61.8 % of the buffer's time
  in the median instead of 58, for a reason that we do not know, and macOS on Apple silicon wires
  no code (`mlock` answers "Operation not permitted").
- Ways around the exception: workers that spin between blocks (demoted after about 1 s, 3.7:
  rejected); self-timed workers (no system call on the audio thread, but 15-73% of blocks
  missed with 25% callback jitter: rejected as the default); a sentinel, one self-timed worker
  that wakes the others so the audio thread makes no system call (not measured; Q3). A
  hybrid that wakes only the workers it finds asleep still needs the exception.

---

## 6. SIMD

### 6.1 Where the kernels stand

- **Machine peaks** (`simd/results/peak.txt`, load 4.6): 4.0 `FMLA.4S` per cycle, FMA latency
  4 cycles, 2.8 vector loads and 2.0 stores per cycle, 3.21-3.35 GHz under load; about
  104 GFLOP/s FP32 per performance core.
- **The fused three-port kernel** (95-97% of the modes) has 20 vector FP instructions,
  8 loads and 2 stores per 4 modes: an FP bound of 1.25 cycles per mode. On long segments in L1,
  clang reaches 86% of it and explicit NEON 93%.
- **At piano scale it is bandwidth-bound:** it streams 765 KiB per sample (40 B per mode) from
  L2 at 2.0-2.3 cycles per padded slot (about 59% of FP peak); a kernel that only loads and
  stores the same layout takes 11.0 µs against the real 12.5 µs. The 468 short segments
  (horizontal reductions, loop exits) cost about 1.5 µs and the padding to 8 slots 7%.
- **Explicit NEON of the same algorithm** gains 2.5% alone and 0-2% in place (noise at load
  14-16), and is bit-identical: swapped into a scratch copy of 67c6fc9 it passes
  `test_string_layout` (66 073 assertions), `test_dampers_layout`, `test_dampers` and
  `test_cluster`. Clang lowers the intrinsics to the same IR, and its loop-strength reduction
  then makes 43 instructions per chunk in place against 35 alone.
- **The per-string scalar terms** (about 7 µs) did not gain from SIMD across strings (two per
  `float64x2`: 2.05 against 2.16 µs, bit-identical): their cost is control flow and
  indirection, a job for the per-string data layout and branches, not for lanes.
- The FDN (77 ns per sample) and the host's `column_update` (already 2 doubles × 4
  interleaved) are left as they are.
- **In double,** the audio path's precision since your decision of 2026-12-07 (2.1), the
  three-port kernel takes 40 vector FP instructions per 4 modes instead of 20, and the strings
  stream twice the bytes: 1523 KiB per sample in the precision study's kernel against its
  761 KiB in float, which this section's padded layout counts as 765 KiB (the precision
  report's 5). The study's explicit `float64x2` string step computes the double build's bits
  at ×1.69-1.70 of float on the typical scene, against ×2.06-2.10 as a plain recompile (its
  2.3; section 3). Every other figure in this section is the float kernels'; P5 measures the
  double kernels in place (6.2).

### 6.2 The layer

DESIGN.md L544's thin in-house layer is kept; no library is worth a dependency
(`simd/libs/`):

- Highway 1.4.0 (Apache-2.0 or BSD-3-Clause, AGPL-compatible) gave a bit-identical 3-port
  step with the same 35-instruction loop, but its `MulAdd` is unfused on SSE4 and its emulated
  and scalar targets, where `bdsm::fmadd` fuses on the Cortex-M7; xsimd's generic fma is
  `x*y+z`, the same mismatch; `std::experimental::simd` is unusable in Apple libc++ (no
  operators, no fma); C++26 `std::simd` is enabled only on x86 in GCC 16.

Shape:

- Fixed-width types: scalar (the reference and the Cortex-M7), NEON `f32x4`/`f64x2`, AVX2
  `f32x8`/`f64x4`. About 15 operations: load, store, broadcast, add, sub, mul, neg, fmadd,
  widen, narrow (widen's inverse, added 2026-12-14 with your OK), bit-clear and a fixed
  reduction tree.
- Its `fmadd` is `bdsm::fmadd`'s rule exactly, derived from one definition: fused if and only
  if `kFastFma<T>`.
- The backend is chosen at compile time, one instruction-set level per build (2.5).
- Kernels written with the layer cannot be silently turned scalar by the compiler's lane-loop
  heuristics, which happened twice: the eight-port board dot block compiled to scalar code,
  3× slower; four-lane chunks needed `BDSM_LANES_AS_LOOP`. That robustness is the main reason
  for explicit kernels; a benchmark or an instruction-count check guards every one.

In M3: scalar and NEON, measured on the M2 Pro; AVX2 written and checked bit-identical to
scalar in CI's x86 jobs, its performance tuned in M11 (Q9 decides whether shipped x86 builds
use it).

**Double first (your decision of 2026-12-07, 2.1).** The audio path is double, so the layer
targets double first: its double types (NEON `f64x2`, AVX2 `f64x4`) and the kernels the
audio path runs are written and measured first. P5 writes the string kernels for double from
the start, as the precision study recommends (its 4, item 2): its explicit `float64x2`
string step gives the double build's bits at ×1.69-1.70 of float on the typical scene,
against ×2.06-2.10 as a plain recompile (6.1, section 3). The float types stay, under the same
rules, for the float configuration kept compiling and tested as a non-default option, and for
any target that keeps float (the embedded build's precision is a per-target choice, 2.1).

### 6.3 Bit-identical changes (Level 0; the negated columns and four-slot padding up to the sign of zero)

Kernel-only measurements at load 4-23 (`simd/results/`), on the float kernels; in-place gains,
in double (6.2), are measured when each is built:

| Change | Measured | Status |
| --- | --- | --- |
| The layout stores each kernel chunk of a segment (4 or 8 modes) as one block (one memory stream) | full piano kernel 12.52 / 13.12 to 10.35 / 10.83 µs (−17%); three-port strings alone in L1 1.224 to 1.105 µs | bit-identical (`across_bench`, `aosoa_bench`; P5b's digests); 4-mode blocks for one and two ports measured x1.02-1.06 slower (P5b's candidate) |
| Pad each segment to its kernels' chunk, four-port segments included: three and four ports to 4 slots instead of 8 | −2.7% of slots; in place, in double, about −1% on three-port strings, and level without the inert chunk's zero (P5b) | bit-identical up to the sign of zero: a lane sum of $-0$ keeps its sign where eight-slot padding's inert chunk made it $+0$ (Level 1, approved on 2026-12-13) |
| Store the negated columns $-d_k$, $-c_q$ | −2.5% to −5%; in place, in double, x0.95-1.01 (P5b) | bit-identical up to the sign of zero: an exactly zero free increment whose two terms are zeros of opposite signs, or cancel exactly, is $+0$ in every build, where kernels that negate a result gave $-0$ in their vector loops (a mode at rest still gives $-0$, as before) (Level 1, approved on 2026-12-13) |
| The board's dot blocks at 8 ports in explicit NEON | 1.37-1.44 to 1.13-1.16 µs (−18%) | digests identical |
| Explicit kernels for the above through the layer | robustness (6.2) | bit-identical |

**Amended 2026-12-13 (P5b's review, PROGRESS.md; your words: "every decision/recommendation looks
good except 2, can you elaborate on that one?" and, on the second decision, "let's go with
(a)").** The first three rows as P5b built them. A block is a kernel chunk, 8 modes for one- and
two-port segments and 4 for three- and four-port ones, so that a bank's scalar tail lies in one
block; 4-mode blocks for every port count changed no bit with the negated columns but were
slower, and were dropped (option (a)). Every segment is padded to its kernels' chunk, four-port
segments included, without the inert chunk's zero that had kept eight-slot padding's zero signs.
The padding and the negated columns change the sign of some exact zeros and no value: Level 1 by
2.1, approved as such. Every value is unchanged in every build checked (P5b), so their
differences from the accuracy gate's reference are those of the computation they replace.

Together about −2.5 to −3 µs per sample on the typical scene, single-threaded (estimate
from the kernel measurements). Both block layouts break today's "a layout string is a
`ModalBank` view" property (`CBString::init(StringLayout&)`): energy, `set_state`, telemetry
and the bindings need strided per-string accessors. P5 schedules that work with its tests
(the layout equivalence tests, T3's energy, the bindings' state round trip), not only the
kernels.

### 6.4 Strings across lanes (Level 1; Q8)

Approved on 2026-12-07 (Q8(a)); it lands after the Level-0 changes of 6.3, measured in
place, and only through the accuracy gate (2.1).

One lane is one string; a string's modes run in sequence in its lane. On the same 468
strings, interleaved (load about 18, 11 rounds; `simd/results/across_full_r4.txt`), with
groups formed across all strings in note order:

| Layout | µs per sample (min / median) | Change | Bit-identical to today |
| --- | --- | --- | --- |
| today: per-string lanes, separate columns | 12.52 / 13.12 | — | — |
| today's lanes in blocks | 10.35 / 10.83 | −17% | yes (6.3) |
| strings across lanes | 10.04 / 10.30 | −20% | no |
| strings across lanes in blocks | 8.59 / 8.67 | −31% / −34% | no |

- **Under row ownership a group must stay inside one row** (or one segment, if segments are
  the unit): rows hold 3-33 strings in two port classes with different mode counts. Padding
  (`apply-review/out/padding_rows.txt`): groups of 4 across all strings +0.6%, inside segments
  +4.6%, inside rows +7.8% (today's pad to 8 per string: +7.0%); groups of 8 (the AVX2 width)
  +1.7%, +7.8% and +24.1%. Gains of the across-lanes block layout, re-measured with each
  grouping (3 interleaved runs, load 7.0-8.1, median of the per-run ratios, min / median
  columns; `apply-review/out/across_rows.txt`): against today −31% / −32% across all strings,
  −29% / −29% inside segments, −26% / −26% inside rows; beyond the bit-identical block
  layout −18% / −19%, −15.5% / −15% and −12% / −13.5%. At 8 lanes inside rows the padding
  would remove the gain.
- **Every width gives the same result:** each string's sum no longer depends on the vector
  width, so scalar, NEON, AVX2 and AVX-512 agree whenever the fusing rule does. The three-port
  kernel uses full width on AVX2 and AVX-512 (today it uses only 128-bit registers there).
- A one-time change of summation order: the hammer-port flow differed from today's kernel by
  up to $1.7\cdot10^{-5}$ relative after 2000 float steps (kernel alone). In the cluster, on
  contact scenes, the float build's output moved by up to $1.0\cdot10^{-5}$ of its peak and
  the contact forces by up to $6.7\cdot10^{-3}$ relative at forces above 1 mN, the double
  build's by $6.9\cdot10^{-14}$ and $4.1\cdot10^{-11}$; Newton iterations unchanged (2.1). The
  worst-case rounding bound of a sequential sum grows with the mode count (up to 96 per
  polarization); two accumulators per string bring it back to today's level (the emulation
  above uses two).
- The per-bank twin of a string computes the same order as the width-1 lane, so the layout's
  equivalence tests keep a reference; other banks (board, hammers, case) keep their kernels.
- Groups of 4 strings with one port count (8 on AVX2) are natural work units inside a row.
- **In double** (2.1) a NEON vector holds 2 strings and an AVX2 vector 4, the groups of 4
  measured above; the layout was not measured in double (the precision report's 5). P5
  measures it in double, in place, before its gate.

**Amended 2026-12-23 by ADR-0017 (not built yet).** The block kernels take the place of the
strings' kernels of 6.3 and of this section.

### 6.5 The radiation sums (Level 1; Q8)

Approved on 2026-12-07 (Q8(b)), through the gate. With the full board the same rule applies
to `radiate`'s chains over every mode (4.9).

`radiate` is a serial chain of double fused multiply-adds that the compiler does not
vectorize. Eight partial sums, in plain C++, take it from 434-468 ns to 61-63 ns per sample.
It changes the double sums by at most $6.4\cdot10^{-11}$ relative, affects only the output
(the cluster never reads it, so no contact sees it), and changed 0 of 400 000 float output
samples (`simd/results/radiate_r1.txt`, load 10.4).

### 6.6 x86 and the fusing rule (Q9)

Approved on 2026-12-07, (a) and (b). Each changes x86 results once, so each is a Level-1
change on those builds and passes the gate in CI's x86 jobs before it lands.

Cross-compiled and inspected, not run (`simd/x86/`):

- Today's baseline x86-64 build is SSE2 with unfused multiply-adds: 60 instructions per 4
  modes in the three-port step.
- At x86-64-v3 (AVX2 and FMA) the three-port kernel uses only 128-bit registers (its lane
  count is 4), the two-port kernel 256-bit; at AVX-512 the string kernels never use 512-bit
  registers. The across-lanes kernel uses full width at both levels.
- `kFastFma` comes from `FP_FAST_FMA*`, which GCC and the macOS SDK define and clang with
  glibc and MSVC do not: the same source rounds differently by compiler. Raising the floor to
  x86-64-v3 turns `FP_FAST_FMA` on for GCC and the macOS SDK, so it changes their x86 results
  once. Deriving `kFastFma` from the instruction-set macros (`__FMA__`, `__ARM_FEATURE_FMA`)
  would make clang on Linux and MSVC fuse like GCC, which changes their results once.
- Runtime dispatch between instruction-set levels is rejected (2.5): one level per build.

### 6.7 With threads

At piano scale one core's string kernel is L2-bandwidth bound. Split over 6 or more cores,
each core's share of the 765 KiB (128 KiB or less) fits its 128 KiB L1, which should lower the
cost per mode from about 2.1 to about 1.4 cycles (estimate); at the default of 4 participants
each share is about 191 KiB and the kernel stays L2-bound. In double (2.1) the stream and the
shares double, about 382 KiB per participant at 4 (the precision report's 5), so on this
machine's 8 performance cores no share fits a 128 KiB L1 (1,530 KiB / 8 = 191 KiB, derived).
SIMD shrinks the parallel part, which makes the serial board, the host and contact solves and
the synchronization the limit: Amdahl rewards 4.4 first, then SIMD on the board and the
per-string terms.

The full board (ADR-0004) is a second streaming kernel, about 152-188 bytes per mode per
sample at 32 rows depending on the form, but unlike the strings' it is not bound by bandwidth
at 48 kHz on one cluster. One cluster's L2 delivers 262-272 GB/s to 4 participants and both
clusters' 511-519 GB/s to 8 (`artifacts/precision/check2/out/l2bw.txt`, read with the board
harness's own pool and work interval).

- **32 rows.** At 3,433 modes and 4 participants each one's weights (about 107 KiB, a quarter
  of 439 KB) fit its 128 KiB L1 and 3 to 4 participants scale 3-4% short of linear. From about
  9,265 modes (Mindlin's count, pending in ADR-0004) the shares leave L1, but the time per mode
  does not grow: A at 4 participants takes 1.37 ns per mode at 3,433 modes, 1.15 at 9,265 and
  1.09 at 19,436, moving 134-169 GB/s, 0.49-0.65 of one cluster's L2
  (`full-board/revise/out/cost_main_48000.txt`, `cost_mindlin_48000_*.txt`;
  `joint-r3/jr3_numbers.txt` §3).
- **Per string at 48 kHz.** The weights are about 6.5 MB per sample
  (`full-board/finish/out/derived.txt`, 8.) and fit one cluster's 16 MiB L2 with the host and
  the strings (9.0-9.2 MiB in all). A's kernel moved them at 121 GB/s on 4 participants in the cost
  study and 129 GB/s in the precision study, the Level-1 forms 121-144 GB/s (A, O, B';
  `artifacts/physics-roadmap/review-adversarial-r4/r4_checks.txt` S5): about half of what that
  L2 delivers. Their time follows their arithmetic and synchronizations more than the weights'
  bytes (`artifacts/precision/FINAL_CHECK.json`, issue 2). That is the float build's. In
  double the weights are 13 MB and the whole working set about 16.0-16.5 MiB, at that L2's
  16 MiB capacity (`artifacts/precision/cost/board/out/memory_fd.txt`); the precision study
  timed the double kernel alone, with a string-like stream at most and without the host
  matrix, so whether the double scene stays bound by its arithmetic is unmeasured (section 3).
- **Where bandwidth binds.** Beyond one cluster's L2: on the 8,700-mode proxy for Mindlin's
  count (18.8 MiB with the host and strings) A took 2.84 times its Kirchhoff time on 4
  participants for 2.53 times the modes, while at 96 kHz's Kirchhoff count, which still fits
  (15.5 MiB), 2.01 times for 2.01 times; in double the weights double (13 MB per string at
  48 kHz, where the whole working set sits at the L2's capacity, above), and at 96 kHz or on
  the proxy (26-33 MB of weights) the precision study measured 3.0-3.3 times float's time on one
  cluster's 4 cores (section 3; `full-board/bridge/cost/out/memory.txt`, `tables.txt`;
  `joint-r3/jr3_numbers.txt` §3). And L0, the default, streams the weights twice per sample
  (its port phase reads every weight again after the join; ADR-0004 5.2, 6.2): 13 MB in float
  and 26 MB in double, at least about 48-50 and 95-99 µs of one cluster's L2 traffic per
  sample if the weights stay in that L2, which in double is not assured. That is where
  bandwidth could bind first; L0 is not measured at 468 rows.
- **Real time.** At 48 kHz one pass of the per-string weights needs 311 GB/s, more than one
  cluster's L2 delivers and about 60% of what both clusters' deliver to 8 participants; L0's
  two passes need 620 GB/s, more than both.

---

## 7. Audits, real-time checks, tests and benchmarks

### 7.1 Energy audits

- Level-0 schedules leave every audit unchanged, provided audited builds fold the per-string
  audit records on one thread, in plan order, after the parallel phase: each owner writes its
  strings' records (the bank audit, the dashpot dissipation, the gross-work term, the
  constraint-mode external work); the solver participant folds them in the order of 2.2's
  audited row (the strings' bank audits, the banks', the per-string boundary terms, the
  junctions, the contacts). 4.3's schedule note of 2026-12-21, item (d), writes the whole order
  down, the groups' records and the tick's discards included, with places for the terms to come.
- **T3's energy** before and after each sample is a cross-string sum too: in audited builds
  each owner writes its strings' energies at the sample boundary (S2 step 1) and the solver
  folds them in plan order after the barrier, inside the job, per sample.
- Ordering strings by row (4.2) changes the order of these sums, so audited values move at
  rounding level once for scenes built in the new order; T3's per-step balance is unaffected.
- Level-1 options change balances at rounding level only. With the row identity (Q7) the
  attachment balances to rounding instead of by construction (4.3). T3's $10^{-9}$ and T4's
  bound are unaffected.

### 7.2 RealtimeSanitizer, function effects and system calls

- RealtimeSanitizer runs the parallel step with the test pool at 1, 2 and 4 participants, in the
  real-time pool's instantiation: `SpinWait` inside jobs, its workers parking only between blocks
  (the parking wait policies are not real-time: decision 2(a), 5.2's protocol note). It runs in the
  core suite and in the `plugins-rtsan` harness of ADR-0002's T18;
  job bodies are `[[clang::nonblocking]]`, so it checks them on every thread, and the one wake
  runs under `__rtsan::ScopedDisabler` (5.8).
- `-Wfunction-effects` (already `-Werror` in the local `apple` job and in CI's Linux clang 20
  jobs) checks job bodies at compile time; the wake is the one escape on the real-time path,
  and review checks that no other appears there (inside a job, the park and its wake are named
  escapes of the non-real-time wait policies, which the real-time pool cannot instantiate: 5.2's
  protocol note of 2026-12-19). P6 verifies which macOS CI compiler runs it (5.8).
- System calls per thread: a seccomp filter on Linux CI for the per-sample regions; on macOS a
  wake-count shim per block id and task counters over windows in which no worker can park;
  page faults counted (5.8).
- T5's allocation hook covers workers: the pools allocate at `prepare()` only.

### 7.3 Existing tests under threads, and the reference

- **The Level-0 reference.** P1 freezes today's `Cluster::step<false>` (with A6) as a
  test-only `ReferenceCluster`, compiled into the test binaries next to the new step, so
  every CI platform compares the two in one binary. T21 requires the step at $P = 1$, and at
  every other count, to match it bit for bit in per-sample hashes of the double intermediates
  ($R_{0,H}$, host efforts, $\Delta$, $e_S$, contact forces) and in the final states, float and
  double, signed zeros included. At A8, when the reference retires, per-configuration digests
  of its intermediates on T21's scenes are committed as golden hashes; they change only
  through an approved Level-1 change that has passed the accuracy gate (2.1) or through an
  approved change of the discretization (ADR-0005), landing alone in its own commit with its
  before and after numbers, accepted by its own tests, never together with a Level-1 change.
- **The accuracy gate's references** (2.1). For float results the reference is the double
  build of the same step, which the double preset already builds. For double results it is a
  test-only build of the reference step in double-double arithmetic (an in-house type in the
  test tree, no new dependency), or, for a change that only re-associates sums, the reference
  step with compensated sums in the reductions of 2.2 that the change touches; a change that
  takes a quantity from an identity uses the double-double build. Each gate's result says
  which. In the double-double build every function the step evaluates per sample runs in
  double-double, not only its sums and products: the contact law's `pow` (in-house, with the
  `exp` and `log` it needs, which the contact Newton's log step also uses), square roots, and
  the law's series branch, whose switch threshold or order is chosen so that its truncation
  stays below double-double rounding (2.1's Reference row). Before the first gate runs, P1
  measures the reference's own error on the contact scenes: the same build with a tighter
  series threshold and with a higher series order must give contact forces that agree with it
  at least a hundred times below the smallest difference the gate is to judge there (2.1's
  table: down to about $10^{-11}$ relative in double); if they do not, the reference is fixed
  before any gate uses it. P1 builds the harness that runs a change and the computation it replaces against the
  reference on the same scenes, reports the largest and RMS differences per quantity over the
  whole run, counts each computation's iteration counts, branches, Newton failures and
  fallbacks against the reference's, and can restart both from the reference's state at any
  sample and run them to the next sample whose count or branch differs (2.1's added evidence);
  the double-double build is ready before the first Level-1 step lands.
- **T3 and T4** run under the parallel executor at several thread counts with identical
  audits and digests, with jobs of several samples, so S2's overlap across samples is
  exercised; T4's external efforts go through the per-sample input buffer (4.8).
- **Block-size invariance** (ADR-0002 9.6, B24) is crossed with thread counts: blocks of 1, 7,
  32, 128 and 1024 and random splits, at 1, 2, 4 and 8 participants, bit-identical.
- **Golden renders (T20)** are unchanged by Level-0 work and re-baselined once per approved
  Level-1 change, after its gate passes, and once per approved change of the discretization
  (ADR-0005), in its own commit. T20 compares features within a tolerance, so it is not what
  proves Level 0, nor what proves a Level-1 change accurate; the reference and the gate are.
- **The layout's equivalence tests** (layout against per-bank, `test_string_layout`,
  `test_dampers_layout`) keep their reference; across lanes (Q8) redefines the per-bank twin
  as the width-1 lane.

**Amended 2026-12-23 by ADR-0017 (not built yet).** Two parts of P1 come first: the frozen step
(P1.2), which is the step as ADR-0016 leaves it, and the reference with 32 digits (P1.6). Blocks
are judged against both by the gate. The numbers of threads and the sizes of buffers are still
compared bit for bit, against the serial step in blocks.

**Built 2026-12-25: P1.6 (`tests/cpp/exact/`, `test_gate.cpp`; ADR-0017's step 1).** The reference
is ADR-0016's step written a second time from its equations, in numbers of 32 digits, and not the
engine's code built with another type. So it also tells whether the engine solves those equations.
It takes the numbers that the plan's parts store as exact, and makes anew what the engine derives
from them. In two things it goes further than the text above. It finds the felts' forces to the
last digit, where 2.1 lets the reference stop at the engine's tolerance: what an iteration leaves
then counts as an error of whoever leaves it. And its own error is not estimated from the series of
the felt's law alone but measured on the whole motion, by adding everything up in the reverse
order: $10^{-31}$ of it, against $10^{-16}$ to $10^{-13}$ for the engine. T3's balance is not among
the gate's quantities; it stays a test of its own. The restarts at single samples, evidence that
never decided anything, are not built.

### 7.4 New tests

| Test | Requirement |
| --- | --- |
| T21 thread-count invariance (DESIGN.md's T21 since the acceptance, 9.4) | A list of scenes that each piano step extends: typical, wired, the piano proxy, the ff chord, the review's detuned scenes, `BM_TopChordFF`'s chords (A6, from the start), sub-stepped keys with their dampers engaged once A6's integration adds them (4.6), sleep transitions (A4), restrikes of caught hammers (A5), pedal ramps, host updates, external efforts in multi-sample jobs, the full board's scenes once it lands (ADR-0004: `BridgeKey` with contacts and rows at zero effort, the wired cluster, its items in every partition); 1, 2, 3, 4, 6 and 8 participants (real threads up to the runner's core count, the interleaving executor above it); random row assignments, changed at random ticks; float and double: every output, the final state and, per sample, a hash of the double intermediates bit-identical to the reference of 7.3 |
| Accuracy gate (each Level-1 change) | 2.1's rule against 7.3's references, on the scenes that exercise the change, contact scenes included: for every scene and quantity (outputs, the board's end flows, contact forces, final state, T3's balance, and any the change adds) the change's largest and RMS differences from the reference over the whole run are no larger than the replaced computation's, with no more counted Newton failures or fallbacks. Reported beside that judgement, not judged: the samples whose iteration counts or branches differ from the reference's, the iteration counts, and the runs restarted from the reference's state. Run once before the change lands, in the commit that re-baselines the digests; a failure stops the change and goes back to you |
| P2 on/off | The amended active lists against the full loops, with restrikes of ringing, detuned keys and catches: bit-identical, signed zeros included |
| Elastic participation | The test pool delays, drops and re-orders participants, stops one mid-block (it returns at the next block), lets a late worker arrive mid-sample (under S1 it joins at the next phase, since rows are claimed per sample and phase, decision 1(f) of 5.2's protocol note; under S2, at the next sample barrier, item 4) and runs a host-pool emulation that serializes participants: identical results, no deadlock |
| Deterministic interleaving | Participants as threads that run one at a time, handing a token at every synchronization point in an order drawn from a seed: every adversarial order reachable on a 2-vCPU runner, with the same job code |
| Mutants, each caught | per-part partial sums for a row; an arrival-order reduction; a worker without the floating-point state copy; a shared buffer without double buffering; a row chain split across participants; a skipped contact whose "cannot close" bound is violated; a frozen idle contact compression; a late external-row clear; a late or non-participating worker that reads or claims in a newer job; with the full board, a port chain split across port-range items and a phase-2 item started before phase 1's count |
| Items and phases | Jobs whose units are of several kinds with more than one completion count per sample, under the interleaving executor and the elastic-participation tests: identical results. M3 work whatever Q12's answer, built in P1 and P3: rows, the board's mode-range and port-range units with L0's second completion count (4.4 item 3, 5.2), A6's runs (4.6) and the trailing output units (4.9). With Q12 also strings and a string's mode ranges as units, and jobs of more than one kind (15.4). Each later kind adds scenes, not a harness |
| ThreadSanitizer | The parallel step and the pools under TSan, at most 4 participants and short scenes (TSan ran the executor prototype 12-1340× slower than the plain -O1 build, one run per count at load 12-14, and a 3000-sample run over 1-8 ranks did not finish in 600 s; `review-rt/README.txt`), plus the late-worker mutant (a new CI job; Homebrew clang 23 locally) |
| Threaded contacts | A threaded run of S1 and S2 with contacts, dampers and external efforts against the reference: an exit criterion of P3 and P4 |
| System calls | 7.2: per-thread, per block id |
| SIMD backends | Every kernel: scalar against NEON (and AVX2 in CI) bit-identical; a guard against silent scalarization (benchmark or instruction count) |
| Active lists | The exact can-close test beside the conservative one in debug builds, every sample, in T3's contact fuzz and the chord scenes: no disagreement |
| Validators | pluginval and auval with threads on, in a 3-vCPU virtual machine, before A9 |
| Device change | The AU's and the Standalone's workgroup ring across device changes under RealtimeSanitizer with the allocation and free hooks: the audio thread never releases a workgroup, and no worker leaves a released one |
| Embedded | The M7 job compiles the core with the serial executor only and without `std::thread` or atomic wait, and prints `FP_FAST_FMA` and `FP_FAST_FMAF` (CI) |

### 7.5 New benchmarks and the measurement protocol

- **Scaling curves:** the typical scene, wired, the piano proxy and the chords at 1-8
  participants; min and median.
- **Worst-block latency:** per-block wall time over the T19 MIDI files, the chord scenes, a
  pedal release during a chord and `BM_TopChordFF` (p50, p99, p99.9, max) at the default
  participant count, as a share of the period.
- **Synchronization:** the barrier and event pattern of the chosen schedule, per sample
  (p50, p99.9); the wake per block and the time to the last worker running; static against
  affinity-first claiming under S1 and S2 (a condition of P4 and P6).
- **CPU:** total CPU over all participants, spinning included (for section 8).
- `BM_PianoChordFF` (A5) and `BM_TopChordFF` (A6) on the parallel step.
- **The full board** (ADR-0004): L0, and each Level-1 form only once it is approved and
  through the gate, at 1-8 participants, alone and with the strings' traffic, with worst
  blocks and CPU; the typical and chord scenes with the full board, whose numbers here are
  estimates (section 10).
- **Protocol:** every timing reports the 1-minute load; rounds interleaved; min and median;
  the multi-thread numbers of record are taken on a quiet machine (on mains power, no other
  heavy jobs, as ADR-0002 7.2 requires of the baseline, and a 1-minute load below 2 at the
  start).
  - **Amended 2026-12-20 for P6's numbers of record** (P6's plan, question 11; PROGRESS.md open
    question 30). Your answer: "yes to all except: 11. i would rather not have to pause
    spotlight". P6's numbers of record come from two unattended sessions, on the plan's schedule:
    the pools' own, on a night after P6.3 (about 7.5 hours), and S1's affinity-first claiming, in
    P3's session after P3.6 (about +1.5 hours). Both run with Spotlight left on: mains power, apps
    closed, no workflow running, and no gate on the 1-minute load (the load below 2 above is
    dropped for them). Each number of record is reported with its 1-minute load and its spread
    over more interleaved rounds (minimum and median, with the rounds' range), so these numbers
    are at the machine's normal overnight idle, not quiet. Where 1.2, 5.4 and 9.1's P6 row have P6
    measure affinity-first claiming on a quiet machine, P6's half, S1's, is measured in that
    session. Build trees may sit in a folder whose name ends in `.noindex`, which Spotlight does
    not index, to keep build churn out of the indexer: a local measure, with no Spotlight setting
    changed, and its effect measured in the session.
  - **Amended 2026-12-20 for P3's session** (your "yes" of 2026-12-20 to this note, after P6.0
    merged; PROGRESS.md open question 30). P3's own numbers of record in its session after P3.6
    are taken under the same conditions as P6's above: Spotlight left on, mains power, apps closed,
    no workflow running, no gate on the 1-minute load, and each number reported with its 1-minute
    load and its spread over more interleaved rounds (minimum and median, with the rounds' range).
    So the whole session runs that way, P6's half of the claiming measurement included, and the
    gate below reads its run-to-run spread from these sessions.
- **The gate** (ADR-0002 §7): single-threaded benchmarks join the strict local gate as
  planned; threaded ones report only until their run-to-run spread on a quiet machine is
  known, then join it if the spread is under 5%.

---

## 8. Budgets

DESIGN.md L529-537 states the piano's budgets as shares of one core (25% typical, 70% dense
ff), and ADR-0002 Q2(c) revises them after A8. Threads change what such a number can mean:

- read as work (CPU time against one core's period), threads cannot lower it: they raise it.
  At 4 threads the typical scene used about 1.8 cores for 1.06 cores of work (measured:
  9.1 µs × 4 participants against 22.3 µs, +63% with spinning); ideal compute under S2
  would still be about +21% at 4 threads and +72% at 8 (3.5's model with the profile study's
  barrier);
- read as the audio thread's busy share, threads lower it, but it hides the extra CPU that
  the host's other tracks lose.

Approved (Q4, 2026-12-07): two numbers per scenario, on the reference machine at 48 kHz and
128-sample blocks with the default participant policy:

1. **Deadline:** the worst block's wall time as a share of the block period.
2. **CPU:** the mean total CPU over all participants, spinning included, in cores.

The values come from A8's measurements of the assembled piano, as Q2(c) already decided;
the single-threaded cost stays reported (it is the offline and Cortex-M7 reference and the
total work). Threads on demand (5.5) spend the extra CPU only in the blocks that need it.

**The working-set row** (L537, "1 MB or less (fits in L2)") is not part of this replacement.
The full board exceeds it in every form: with the strings' 765 KiB, about 1.4 MiB per sample at
48 kHz on 32 rows with the Kirchhoff count, 2.5 MiB with Mindlin's; with per-string ports
9.0 MiB on the bare stand-in and 9.1-9.2 MiB with the bridge's table
(`full-board/finish/out/derived.txt` 3.). Those are the float build's; with the audio path in
double (2.1) the weights, most of these bytes, double: 13 MB per string instead of 6.5 MB
(`artifacts/precision/precision-report.md` 5), and the whole per-string working set at 48 kHz
becomes about 16.0-16.5 MiB, at one cluster's 16 MiB L2
(`artifacts/precision/cost/board/out/memory_fd.txt`; section 3). What L537 becomes is
ADR-0004's question. Either way requirement 7 (section 15) reports each participant's share
per scene, which sets how many participants a scene needs.

**With the full board (ADR-0004).** Measured on 32 rows at 4 participants, the board with
the strings' traffic had worst blocks of 53% of the block period with L0, and 44% and 42%
with the Level-1 forms A and B that may follow it through the gate; its CPU over the stream
alone was +1.36 cores with L0 (plus 0.4-0.7 for `radiate` on its trailing participant),
+0.98 with A and +0.88 with B (`full-board/revise/out/cost_stream_48000.txt`, load 7.6-29).
Added to the typical scene's 1.8 cores today, that is about 2.7 cores (B) to 3.9 (L0 with
`radiate`) in all, an estimate (`full-board/fix2/out/derived2.txt`, 8.). The typical
scene's own worst block with the full board is A8's to measure; section 10 gives its
estimated mean time.

**Under your decisions of 2026-12-06 (PROGRESS.md open question 22).** The budgets' values
are targets for the optimization work, which is never deferred; they are never a reason to
simplify the model. A scenario that misses them renders offline (5.7) until that work makes
it fit, and the live, reactive parts are built to meet them. A8 reports every scenario in the
form above, the ones that do not fit yet included, with what they miss by. **Amended 2026-12-23:**
the live board of ADR-0012 is your exception, beside the full model and not instead of it. **Amended
2026-12-28:** and so is ADR-0021's form of the full board.

---

## 9. The M3 plan

### 9.1 Order of work

"P" steps are new. Every step keeps the embedded build green and benchmarks before and after
any DSP change (CLAUDE.md).

| Step | Work | Depends on | Level |
| --- | --- | --- | --- |
| G3 | Done (2026-12-07): this ADR accepted. Q1-Q11 were answered on 2026-12-07 and Q12 the same day ("and i accept q12"); DESIGN.md took 9.4's texts at acceptance, all but L529-536's, whose text comes back to you with A8's values (9.4, 13); L523's came out again after the acceptance's first check (section 14) and went back in as "float64 arrays" with your OK of 2026-12-07 (13) | — | — |
| A6 | Top-octave sub-stepping (built on `m3/substep`; as committed at 2401d3d without dampers on its sub-stepped keys): its integration, in progress, brings it up to `milestone/m3` (the dampers' speedup) and adds physical dampers on the sub-stepped keys (4.6); then your review and the merge | Q2 (approved) | — |
| P1 | The exactness and measurement harness, ready before the parallel step exists: `ReferenceCluster` (7.3); T21's sweep, extensible, and its mutants; the serial emulation of S2's order extended to the idle tails on row owners and to A6's passes; the deterministic interleaving executor, over units of several kinds and several completion counts per sample: rows, the board's mode-range and port-range units with L0's second completion count, A6's runs and the trailing output units, M3 work whatever Q12's answer (4.4 item 3, 4.6, 4.9, 5.2), and with Q12 also strings and a string's mode ranges as units and jobs of more than one kind; the system-call checks of 7.2; a TSan job; the benchmarks of 7.5; the quiet-machine protocol, in double, re-measuring this ADR's float times (section 3), with the two-harness efficiency question (3.5); `FP_FAST_FMA*` in the embedded log; the accuracy gate's harness and its double-double reference build, with every per-sample function in double-double, the contact law included, and its own error measured on the contact scenes before the first gate runs (2.1, 7.3) *Amended 2026-12-23 by ADR-0017: P1.2 and P1.6 come first; P1.3, S2's order in series, falls away; P1.4 takes units of one part per block* | A6 | — |
| P2 | The serial path (4.4): the live set and its scans, resting hammers, reused start flows, the conservative can-close bound shared with A6; the P2 on/off test; the piano proxy as a benchmark | A6 | 0 |
| P3 | The executor interface with block boundaries and the job protocol (5.2); the serial executor in the core; wait policies; per-sample hooks inside jobs (the catch, audited energy and records, external inputs); rows, LPT, strings ordered by row; units of several kinds and phases inside a sample: the board's mode-range and port-range units with L0's second completion count, A6's runs and the trailing output units, M3 work whatever Q12's answer (4.4 item 3, 4.6, 4.9, 5.2); with Q12 also strings and a string's mode ranges as units, the job descriptor's kind, and the row count from the plan; with your decision of 2026-12-14, the job keyed by solver cluster, sub-block units for a cluster that synchronizes with no other, and a synthetic two-cluster scene in P3's check (5.2's amendment of 2026-12-14); with your decisions of 2026-12-18 and 2026-12-19, 64-bit claim tickets, `JobCall`, `quiesce()`, `begin_block` with the participant count, rows claimed per sample and phase under S1, the claim order of drivers and trailing units, and the spin-then-park policy in a header-only target outside `core/` (5.2's protocol note of 2026-12-19); schedule S1; the test pool; T21 green at 1-8 participants; exit: a threaded run with contacts and dampers against the reference | P1, G3 | 0 |
| P4 | Schedule S2 with the per-key placement; the board overlapped; the output path trailing; A6's passes as items; split law evaluations measured; static against affinity-first claiming under S1 and S2 on a quiet machine; segment against row ownership; S1 against S2; S3's gain on a quiet machine (Q7). *Amended 2026-12-23: ADR-0016's step comes first. It takes out the passes and the joint solve; their loop stays.* *Amended 2026-12-23 by ADR-0017 (your answer to its question 1): P4 is not built. The strings go in blocks of 16 samples instead, in the seven steps of its section 8, after ADR-0016's step; the piano's budgets (A8) are measured after the sixth* | P3, ADR-0016 | 0; the blocks 1 |
| P5 | The SIMD layer (scalar, NEON; AVX2 in CI), double first (6.2), and the kernel changes of 6.3 (Level 0, but for the negated columns and four-slot padding: Level 1, signed zeros only, approved on 2026-12-13), each benchmarked in place, with the strided per-string accessors (energy, `set_state`, telemetry, bindings) and their tests; the string kernels written for double from the start (6.2); the full board's L0 kernels with ADR-0004 | G3, alongside P3-P4 | 0; 6.3's two signed-zero changes 1 |
| P6 | The pools: the plugin's worker pool (macOS real-time with workgroups and the AU ring rules, the VST3 interval driver, Windows MMCSS, Linux), bdsmrender and bdsmcore; the scheduling-class rule; `prepare(…, Executor*)`; the wake exception and its per-thread checks; threads on demand, the stall detector and the adaptive cap; `pthread_atfork`; affinity-first claims measured on a quiet machine; bdsmrender with no real-time cap and the same bits (5.7); exit: validators with threads on in a 3-vCPU virtual machine and `plugins-rtsan` with the real-time pool (`SpinWait` inside jobs, parking only between blocks: decision 2(a) of 5.2's protocol note) | P3 | 0 |
| ADR-0004 | The full modal board, in ADR-0004's own steps once it is accepted: its L0 as items of P3's jobs (S1) and P4's events (S2), with P5's kernels; the elements and the FDN leave the board's path when its tests pass; its Level-1 forms only as ADR-0004 decides, each through the gate | P3, P4, P5 | 0 (L0) |
| A4 | String sleep on the parallel step (4.7); extends T21 | P3 | — |
| A5 | The piano builder: strings in row order, the live set (P2), the catch as a per-sample hook; `BM_PianoChordFF`; the sub-stepped keys with the dampers A6's integration adds (4.6); Q10 decided by measurement (approved), the bordered step through the gate if chosen; extends T21 | A4, P2 | — |
| A7 | Bindings and bdsmrender (`--threads`); T9; T3, T5, T6, T7; T21; block-size × thread-count invariance; renders | A5, P6 | — |
| A8 | T19 in the budget form of section 8, with the full board, every scenario reported, those that do not fit yet with what they miss by; scaling and worst-block benchmarks; the strict gate; the reference retired into golden hashes | A7, P4, ADR-0004's board | — |
| A9 | The plugin on the engine with its pool; pluginval and auval with threads on; your Live checklist with the multicore items of 9.2 | A7, P6 | — |
| L-steps | Only as approved, each its own step: the accuracy gate first (2.1), then made in the serial step too, with one digest re-baseline. The row identity (Q7, once a quiet machine confirms its gain); strings across lanes and the radiation sums (Q8); the bordered step (Q10, if A5's measurement chooses it); x86's floor and fusing rule (Q9, in CI's x86 jobs); the board's Level-1 forms only if ADR-0004 allows their kind. (Q11 was answered as proposed: no compression resync, no step) | as stated | 1 |

Critical path: A6 → P1 → P3 (after G3) → A4 → A5 → A7 → A8 and A9, with the full board
(ADR-0004) in before A8. P2, P4, P5 and P6 run alongside: P2 before A5, P6 before A7, P4
before A8. S1 and S2 give identical results, so A4-A7 never wait for the quiet-machine choice
between them. Cost is measured after P2, P3, P4 and A5, so a shortfall shows early.

**Amended 2026-12-11 (your order: "start the engine now in this order").** The engine comes first:
P5 (the SIMD layer, double first, with the string kernels written for double) right after A6's
merge, then P3, which carries its own exactness check until P1's harness lands: every scene T21
names (contacts, dampers and A6's sub-stepped keys included) at P = 1-8 bit for bit against the
same build's serial step, under ThreadSanitizer (P1.1a). The rest of P1 moves between the engine
steps: P1.2-P1.4 (`ReferenceCluster`, S2's order emulated serially, the deterministic
interleaving executor) all land before A5 runs on the parallel step; P1.5 before P3's cost is
measured; P1.6 (the double-double reference and the accuracy gate) before the first Level-1
step. P1.1a is P1's first sub-step to land; P1.1b (the dd type) waits for P1.6. The trade: P3
is checked against the serial step and TSan, not yet against the frozen reference and the
interleaving executor, so a rare ordering bug could stay hidden until P1.4 lands, which is
before the piano runs on the parallel step.

The switch to double that your decision of 2026-12-07 makes (PROGRESS.md open question 23:
the default build and presets in double, the float configuration kept compiling and tested as
a non-default option, the benchmark baseline re-measured in double) is not a step of this
table: it is `m3/double`'s work, which does not wait for A6 and lands on `milestone/m3`
before P1, whose measurements are in double (13).

**Amended 2026-12-23 (order of work, approved under the owner's permission of that day):** the
full board (ADR-0004) starts now, before P4, on the serial step and in P3's jobs (schedule S1), for
offline renders. Its place in schedule S2 still comes with P4, and the board is in before A8. The
thread benchmark, and only it, may already run the piano on several threads, for measuring.

**Amended 2026-12-22 (your order):** A5's builder starts now, before A4 and P2, for offline
renders on the serial step. A4, P2 and P1.2-P1.4 still land before the piano runs on the parallel
step or plays live.

**Under your decisions of 2026-12-06 (PROGRESS.md open question 22).** The optimization work
is never deferred: P2-P6 are M3 work, and so are the contact solve's speedups (4.5: the live
set's scans, warm starts, the law's `pow`, split law evaluations if P4 finds them worth it,
and Q10's bordered step if A5 chooses it). With the full board they are needed in M3: on 32
rows at 4 participants the 8-key ff chord's contact samples need 126-146% of the period with
L0 and 104-127% with A or B (section 10). A scene that does not fit in real time yet renders
offline in bdsmrender with the same bits while that work continues (5.7), in M3 and after it,
until the scene fits. Nothing in the model is simplified to fit. **Amended 2026-12-23:** the live
board of ADR-0012 is your exception, beside the full model and not instead of it. **Amended
2026-12-28:** and so is ADR-0021's form of the full board.

### 9.2 What changes in A4-A9

- **A4:** built on the parallel step; the sleeping rows' sums owned by row owners; the
  contact, port and hammer active lists are P2's (of ADR-0002 2, item 4, A4 keeps only the
  sleeping host's matrix-vector work); sleep transitions join T21.
- **A5:** the builder orders strings by row, puts only the live set into the solver's loops
  and writes the catch as a per-sample hook; restrikes of caught hammers join T21; the chord
  benchmark runs on the parallel step and decides Q10.
- **A6:** integrated, with physical dampers on its sub-stepped keys (4.6), and merged before
  P1 (9.1); its passes join the parallel step in P4 (4.6): P3 builds its group units and P4
  places them (4.3's schedule note of 2026-12-21, item (a)).
- **A7:** every engine test also runs at several thread counts; bdsmrender gets `--threads`.
- **A8:** T19 reports the deadline and CPU numbers of section 8, the scaling curves and the
  worst blocks, at 44.1, 48 and 96 kHz, with the full board; a scenario that does not fit yet
  is reported with what it misses by, as a target for the optimization work (section 8).
- **A9:** the Live checklist (ADR-0002 9.7, in Live 12 as it names; the binary evidence here
  is from Live 11.3.43, the version installed on this machine, so A9 re-checks it in the
  version used) gains: the AU and the VST3 with threads Off and Auto; buffers of 64-1024
  samples; an offline bounce with threads Off and with Auto that must null exactly (the
  output does not depend on the thread count); whether the AU receives Live's workgroup, and
  where the VST3's private interval places the workers relative to Live's audio thread (5.6);
  a dense set with several CPU-heavy tracks and 2-4 BDSM instances, threads Off against Auto,
  recording Live's CPU meter and dropouts; Live's CPU meter against the benchmarks. Under
  open question 22, the passages that A8 finds over the period (with the full board, by
  section 10's estimates, ff chords, and typical playing with L0 toward the high end of S2's
  range; with ADR-0004's per-string ports, every M3 scene) are checked offline instead, in
  bdsmrender and as Live's offline bounce, which must null against each other, and are
  reported with their shortfall until the optimization work brings them under the period.

### 9.3 What stays in M11

x86 performance tuning (the AVX2 backend is correct in M3, tuned in M11); Windows tuning on
real hardware (the RTWQ "Pro Audio" queue, hybrid CPU sets, threads on by default there);
CLAP host pools (no CLAP build before M11); more than one core cluster by default and
Max/Ultra tuning (requirement 12 keeps it possible and P1 and P4 measure it in M3, so the
needs of the full board and of M10 are known early); the kit's and winds' threading (M7 and
M9 reuse the executor, under this ADR's standard); HQ mode; the SIMD FFT and convolution on
x86 (requirement 8). Optimization work that a scene still needs after M3 does not wait for
M11: it continues in the milestones between (open question 22).

### 9.4 DESIGN.md text (replacements)

On 2026-12-07 you approved the texts that Q2 (L546, L590, L598, with T21 in M3's definition
of done), Q3 (L541, L542) and Q4 (L529-536; its heading names L529-537, and L537 is ADR-0004
Q7's) name, and your answer to Q12 the same day accepted the ADR and settled the other rows
it held then. L546 carries two clauses beyond the text Q2 approved: one on large banks, which
the decided full board needs in M3 (4.4 item 3) and which was settled with the ADR, and Q12's
own, on one string's modes. The last five rows (L77, L523, L543, L633, L724) carry your
decision of 2026-12-07 on the audio path's precision, "the whole path in double" (2.1):
PROGRESS.md's open question 23 names these lines and sends their text here. They were written
after your answer to Q12, so the ADR you accepted did not hold them; you approved them on
2026-12-07 (13), L77 and L633 with a clause for the Cortex-M7 and L523 as "float64 arrays".
The lines are those of DESIGN.md at bd14aaf, the same at 0306050 and at fbf823b; in DESIGN.md
as amended, the new T21 line puts each later line one lower (L633 at L634, L723 at L724, L724
at L725-L726).

At acceptance every row went into DESIGN.md in one commit, as then written, except L529-536's;
with your OK of 2026-12-07, L77 and L633 took the Cortex-M7's clause, L523 its text and L723
CLAUDE.md's "Audio path" line (below).
Where a row says "adds", its quoted words were inserted into the line where they continue it;
in L542 they also replace its "; CI runs RealtimeSanitizer.", which their own CI clause
extends. The L529-536 row gives the budgets' form, two numbers per scenario, with values from
step A8 (Q4), but no text for the table, so the table keeps its shares of one core until that
text is written for your approval; until A8 the piano part of T19 reports against those
shares (ADR-0002 Q2(c)).

Of the five precision rows, L77, L543, L633 and L724 restate your decision (L724 in CLAUDE.md's
own words) and stay in DESIGN.md as applied, L77 and L633 with one clause added. As first
applied, those two named no exception for the embedded build, so they made the Cortex-M7
build double too, which your decision did not name and the precision report leaves to each
target (its 6; 2.1). With your OK both keep the M7's precision a per-target choice, in a
clause after their float configuration's: "the Cortex-M7 build's precision is chosen for that
target when it is measured, double preferred for consistency". L523's row does
not restate your decision. L523 is about stored inputs, not the audio path (the precision
report's 5), and tying the tables' arrays to the build's precision is a choice about the file
format that your decision did not make; it would also give a table a different format and
content hash in the double build and in the float configuration, while scenes and presets
reference tables by hash (L524). The acceptance's first check (section 14) therefore took
L523's text out of DESIGN.md again, and you chose "float64 arrays" (13): one format and one
content hash per table in every build.

| Line | Before (bd14aaf) | After |
| --- | --- | --- |
| L525 | "Determinism: seeded RNG per instance; renders are bit-identical on the same platform and compiler." | "... bit-identical on the same platform (architecture, OS math library version, compiler and flags), for any thread count and any block size (ADR-0003)." |
| L224 | "... the design and its cost are in ADR-0003." | "... the design and its cost are in ADR-0004." (the full board's design went there; if ADR-0004's own text replaces L224 first, this row lapses: it did not, ADR-0004 being still proposed at acceptance) |
| L529-536 | Budgets as shares of one core | Two numbers per scenario: the worst block's wall time as a share of the period, and the total CPU in cores, with the default thread policy on the reference machine; values from step A8 (Q4). L537, the working-set row, is not part of this replacement (Q4's heading names L529-537): ADR-0004 asks what it becomes, as its Q7 |
| L541 | "No allocation, locks, syscalls, logging or file I/O on the audio thread. All memory comes from an arena sized when the plan compiles." | "No allocation, locks, syscalls, logging or file I/O on the audio thread or on worker threads running audio work, except one wake of parked workers per block on the audio thread, from one reviewed function outside the per-sample loop, and one park per block on each worker (ADR-0003). All memory comes from an arena sized when the plan compiles; threads are created, given real-time priority and their memory touched off the audio thread." (Q3) |
| L542 | "Mark process functions `[[clang::nonblocking]]`; CI runs RealtimeSanitizer." | adds: "and the job functions workers run; CI runs them under RealtimeSanitizer with parking workers, the wake exempted by name, and checks system calls per thread." |
| L544 | SIMD layer with scalar, NEON and AVX2 backends | adds: "chosen at compile time, one instruction-set level per build; its multiply-add follows `bdsm::fmadd`; lane order written in the source (ADR-0003)." |
| L545 | "Flush denormals to zero on every platform (MXCSR, FPCR, FPSCR)." | "... on every platform and on every thread that runs audio work: participants load the audio thread's control register at each job and restore their own at its end." |
| L546 | "Threading: the piano runs single-threaded, because its coupling is per sample. The kit may split drums across threads with the kit air lagged one block, only while the energy audit passes." | "Threading: a cluster may run its per-sample step on several threads of a pool owned by the plugin or the renderer. The work is partitioned by host rows, a large bank by ranges of its modes and of its ports, and one string's work by ranges of its modes where it needs it, every cross-string sum runs whole on one thread in plan order, and the threads synchronize within each sample, so the coupling stays per sample with no delay and the output is bit-identical for any thread count, one included (ADR-0003). The Cortex-M7 build runs one thread." Q2's text (the kit's threading is decided in M7 under ADR-0003's standard, and L146's rule for cross-cluster terms is unchanged), in which "The work is partitioned by host rows" was extended at acceptance by the clause on large banks (4.4 item 3: the full board's L0) and by Q12's clause on one string's modes |
| L564 (T5) | "zero allocations in process (operator new hook); RealtimeSanitizer clean" | adds: "workers included; per thread, no system call in a per-sample region, at most one wake per block on the audio thread and one park per block on each worker" |
| new T21 | — | "Thread-count invariance: renders, final states, audits and the per-sample double intermediates bit-identical to the serial reference for 1, 2, 3, 4, 6 and 8 threads and random row assignments, on a scene list each piano step extends" |
| L590 (M3) | scope; "T9, T18 and the piano part of T19 pass; tested in Live" | scope adds "the parallel cluster step, the SIMD layer (scalar and NEON), worker pools for the plugin and the renderer"; done adds "T21 passes" (Q2) |
| L598 (M11) | "SIMD backends, threading, HQ mode, ..." | "x86 SIMD tuning, threading beyond one core cluster and for the kit and winds, Windows real-time work queues, CLAP host pools, HQ mode, ..." |
| L642 (CI jobs) | — | adds "ThreadSanitizer tests of the parallel step (at most 4 threads)" |
| L77 (Precision) | "float32 in the audio path; double for coefficient math and tests" | "double in the audio path and for coefficient math and tests; a float configuration is kept compiling and tested as a non-default option; the Cortex-M7 build's precision is chosen for that target when it is measured, double preferred for consistency (decided 2026-12-07, ADR-0003)" (approved 2026-12-07, 13) |
| L523 (mode tables) | "... physical units independent of sample rate; float32 arrays) ..." | "... physical units independent of sample rate; float64 arrays) ..." (approved 2026-12-07, 13): one format in every build, because a float32 table that fed the board's coupling weights would bring into the double path the reduced precision 2.1 excludes (the precision report's 5). (The acceptance commit applied "... arrays in the audio path's precision) ...", which ties a table's format and content hash to the build; the acceptance's first check took it out again: section 14) |
| L543 | "Struct-of-arrays layout, float32, contiguous mode coefficients; skip sleeping resonators." | "Struct-of-arrays layout, double, contiguous mode coefficients; skip sleeping resonators." (approved 2026-12-07, 13) |
| L633 (conventions) | "float in the audio path, double for coefficient math and tests, and a `BDSM_DOUBLE` build for energy audits." | "double in the audio path and for coefficient math and tests; a float configuration is kept compiling and tested as a non-default option; the Cortex-M7 build's precision is chosen for that target when it is measured, double preferred for consistency." (approved 2026-12-07, 13) |
| L724 | "SI units with suffixes (freq_hz, mass_kg). float in the audio path, double for coefficients." (the brief's copy of CLAUDE.md's rule) | CLAUDE.md's rule as fbf823b set it, verbatim, so that the copy reads as the file does: the two lines below the table (approved 2026-12-07, 13) |

The two lines of L724's row, as CLAUDE.md has them since fbf823b:

```markdown
- SI units with suffixes (freq_hz, mass_kg). double in the audio path and for coefficients
  (decided 2026-12-07; it replaces "float in the audio path", and ADR-0003 carries the DESIGN.md text).
```

CLAUDE.md's "Audio path: no locks, syscalls, logging or I/O." is your file. You approved Q3
on 2026-12-07, so the matching text was yours to apply; the acceptance commit left CLAUDE.md
as fbf823b set it, and DESIGN.md L723, the brief's copy of the "Audio path" line, is in no
row above. With your OK of 2026-12-07 (13), CLAUDE.md's line and L723 read as below,
verbatim, so both allow the per-block wake and park that L541 allows:

```markdown
- Audio path: no locks, syscalls, logging or I/O, except the one per-block worker wake on the audio thread and the workers' one park per block, of ADR-0003. Mark process functions [[clang::nonblocking]].
```

**Amended 2026-12-20: 5.2's P6 note, item (e).** With your approval, DESIGN.md L547 and T5 (L570),
this section's L541 and L564, and CLAUDE.md's "Audio path" line with its copy, L731 (L723 here),
took new text: at most one park per block on each worker, the workers' workgroup calls on macOS
that 5.8 names, and, in L547, parks and wakes within a block in pools that are not real time. The
line above is no longer CLAUDE.md's; the note gives the rows, in this section's form, and the line
as it now reads.

---

## 10. What to expect (estimates)

Estimates from the measurements above; each is re-measured at the step named. "S2 at 4" uses
the model of 3.5 with both parameter sets: the workgroup set (the threads study: real-time
threads in a workgroup) and the no-workgroup set (the profile study's emulation). Like every
time here they are the float build's: with the audio path in double (2.1) they grow by
section 3's factors until P1 re-measures them in double.

| Scene | Today, 1 thread (measured) | After P2, 1 thread | At 4 participants | Basis |
| --- | --- | --- | --- | --- |
| typical | 22.1-22.5 µs (106-108%) | unchanged | measured with S1: 9.0-9.2 µs as a static gang (43-44% of the period), 11.0 µs with dynamic claiming (53%); the plugin's affinity-first claiming not measured (P4, P6); S2 estimated 6.8 µs (workgroup set) to 10.6 µs (no-workgroup set); the Level-0 SIMD changes about −0.6 to −0.75 µs more | `threads/`; `apply-review/out/estimates.txt`; 6.3's kernel gains spread over 4 participants |
| piano proxy, idle | 33.9 µs (163%) | about 26.5 µs (127%): the 8-key proxy (24.1, measured) plus the idle contacts' tails (2.4); 28.0 µs without reused start flows | S2 8.6 µs (workgroup set) to 12.7 µs (41-61% of the period); 10.3-14.0 µs if the idle tails stay on the solver | `estimates.txt` |
| 8-key ff chord, contact samples | 168.4 µs (808%) | about 35.8 µs (172%): the 23-contact chord (33.4, measured) plus the idle tails | S2 17.9 µs (workgroup set) to 22.0 µs (86-105%); during a pedal release 18.6-22.7 µs (89-109%) | `estimates.txt` |
| top-octave ff chord (A6, no other strings) | worst block 74% (5 keys), 114% (8), 144% (10); on average over the strike blocks 69, 107 and 135%; measured | — | not estimated: each pass adds a synchronization and a serial re-solve (4.6); measured at P4 | `m3/substep`'s PROGRESS.md at 2401d3d (6766919's measurement, 3.4) |

**With the full board (ADR-0004; estimates, added 2026-12-07).** The same scenes with the
full board in place of today's, at 48 kHz: the board's single-threaded and 4-participant
times measured with the strings' traffic (3.2), composed in 3.5's model with the S2 path
(`artifacts/physics-roadmap/fix-r2/g4_costs.txt` §3; the per-string rows from the cost
study's scenes, with L0's board at up to twice A's time, ADR-0004's estimate). L0 comes first;
A, B, B' and O are Level-1 forms that may follow it only if ADR-0004 allows their kind, each
through the accuracy gate. Shares are of the 20.83 µs period. The typical scene has no
hammers and no output path, so L0's mics (`radiate`, on a trailing participant) are not in
its row, while A's and B's in-kernel mics are; the idle-hammer proxy, which has the output
path, is the closer estimate of typical playing.

| Scene | 1 participant | At 4, L0 | At 4, the Level-1 forms | Basis |
| --- | --- | --- | --- | --- |
| typical (no hammers, no output path), 32 rows, the stand-in's Kirchhoff count (3,433 modes) | about 34.8 µs with L0 (167%), about 43 µs with `radiate` (207%); A 34.5, B 33.6 | S1: 14.1-14.8 µs (68-71%); S2: 13.4-17.1 µs (64-82%) | S1: A 12.1-12.8, B 11.6-12.3 µs; S2: A or B 10.9-15.1 µs (52-73%) | `full-board/fix2/out/derived2.txt`; ADR-0004; `g4_costs.txt` §3 |
| piano proxy, idle hammers and the output path, 32 rows | — | S2 17.1-21.2 µs (82-102%) | A or B 12.5-17.1 µs (60-82%) | `g4_costs.txt` §3 |
| 8-key ff chord, contact samples, 32 rows | — | S2 26.3-30.4 µs (126-146%) | A or B 21.7-26.4 µs (104-127%) | the same |
| the same during a pedal release | — | S2 27.1-31.2 µs (130-150%) | A or B 22.5-27.1 µs (108-130%) | the same |
| typical, 32 rows, Mindlin's count (9,265; pending in ADR-0004) | — | S2 21.7-25.4 µs (104-122%) | A or B 16.5-20.8 µs (79-100%) | the same |
| 8-key ff chord, contact samples, Mindlin's count | — | S2 38.1-42.3 µs (183-203%) | A or B 27.3-32.1 µs (131-154%) | the same |
| typical, per-string ports (468 rows; pending in ADR-0004), Kirchhoff count | about 451 µs with L0 (21.6 periods; estimate, `radiate` included); A or O 245-277 µs | S2 122.7-126.5 µs (5.9-6.1 periods; estimate) | A, B' or O: 60.2-72.7 µs (2.9-3.5 periods) | `full-board/adr0004/out/derived_adr0004.txt` 1.; `full-board/bridge/cost/out/scenes.txt`; `artifacts/physics-roadmap/fix-r4/i1_scenes.txt` §1 (which reproduces `fix-r3/h1_ports.txt` §4) |
| 8-key ff chord, contact samples, per-string ports | about 467 µs with L0 (22.4 periods; estimate); A or O 261-294 µs | S2 134.5-138.6 µs (6.5-6.7 periods; estimate) | A, B' or O: 72.0-84.8 µs (3.5-4.1 periods) | the same |

With ADR-0004's other pending proposals on top of per-string ports (the omitted modes'
residual compliance, one or two 468-row products per sample; the glue line's in-plane modes;
Mindlin's count, the cost study's 8,700-mode proxy scaled to the coupled 9,264 modes), the
per-string scenes need, over every configuration from the typical scene to the ff chord's
contact samples, 5.9-23.6 periods with L0 and 2.9-15.3 with the Level-1 forms; with the
residual alone on the Kirchhoff count, the typical scene takes 6.3-6.9 periods with L0 and
3.3-4.4 with the Level-1 forms (the physics roadmap's 8.8, revision 12, whose figures are
revision 5's; `i1_scenes.txt` §1).
During a per-string pedal ramp the tick's host update adds about 242 µs per sample at 4
participants (`full-board/bridge/cost/out/ticks.txt`).

- **Typical playing** should fit with room to spare at 4 participants on today's board: the
  typical scene (strings and board) measures about 44% of the period today as a static gang,
  before S2 and SIMD; the elastic claiming the plugin needs costs somewhere between that and
  53%. The full piano adds the hammers in use, the idle contacts' tails, the output path and
  sleep's savings; A8 measures it. With the full board on 32 rows the typical scene, without
  hammers or mics, takes about 64-82% of the period with L0 and 52-73% with A or B; with idle
  hammers and the output path, the closer estimate of typical playing, 82-102% with L0 and
  60-82% with A or B (estimates). So with L0 typical playing fits toward the low end of S2's
  range and not at its high end; with Mindlin's count or per-string ports, both pending in
  ADR-0004, it does not fit yet, and renders offline until it does (5.7).
- **ff chords remain bound by the serial contact solve.** An 8-key chord's contact samples
  sit at 86-105% of the period at 4 participants (estimate), 89-109% during a pedal release,
  and DESIGN.md's dense scenario (20 ff notes per second plus 10-note chords) is heavier.
  With the full board on 32 rows they need 126-146% with L0 and 104-127% with A or B: over
  the period at both ends of S2's range with every form. Needed beyond this ADR's Level-0
  work, in M3 (open question 22: never deferred): the contact solve's own speedups (4.5:
  fewer scans, split law evaluations if P4 finds them worth it, the law's `pow`, warm starts)
  and the bordered step, approved for A5 to choose by measurement (12-50 µs per linear step
  at 20-30 keys with the dense LU, 1.9-6.6 µs bordered). Until a chord fits it renders
  offline (5.7).
- **Top-octave chords** add their passes on top of the rest of the piano: single-threaded,
  with nothing else playing, a block in which five top keys are struck ff takes 74% of the
  period in the worst block (69% on average), eight keys 114% (107%) and ten 144% (135%), so
  from eight keys such a block is over the period on one core before the rest of the piano
  adds anything. Their runs divide among participants; their re-solves do not.
- **CPU rises** with threads (section 8): the price of the headroom, paid only by the blocks
  that use threads (5.5).

---

## 11. Risks

1. **Measured on a loaded machine.** Every multi-thread number was taken at load 2.6-35 while
   other agents built and benchmarked: the barrier and wake costs, the scaling curves, the
   per-thread efficiency, the tails (p99.9, p99.99, max), the 5-8 thread numbers (they depend
   on placement), the oversubscription and jitter results, the private interval's placement,
   and the first-sample cost at 1024-sample blocks. Medians at 4 threads or fewer were stable
   within 2-3% across rounds. P1's protocol re-measures them on a quiet machine before P4's
   choices.
2. **Per-thread efficiency, two harnesses.** 0.57 per thread at 4 threads in the profile
   study's emulation without a workgroup, about 0.87 in the threads study's prototype with
   one; the math prototype's workers ran 1.6-2.5× slower per mode than the main thread. If the
   low figure holds, 8 threads give about 3×, not 5×.
3. **A descheduled participant stalls a sample.** Measured: p99 of 255 µs per sample at 8
   spinning threads in the emulation, worst block 29 times the period; one run of
   continuously spinning time-constraint threads reached 657 µs per sample. A participant
   holding a claimed unit cannot be replaced, so the wait is unbounded. Mitigations:
   real-time policy plus a workgroup, parking every block, the protocol of 5.2, at most one
   participant per performance core, the stall detector and the adaptive cap.
4. **macOS real-time demotion** after about 1 s without blocking: workers must park every
   block, offline renders included. No declared computation covers a block longer than its
   period.
5. **Placement is not controllable on macOS** (no affinity API). The workgroup and parking kept
   4 threads in one cluster in most runs, not all: 1024-sample blocks spread over both
   clusters, and under other real-time load workers landed on efficiency cores. The slowest
   participant sets the time; the monitoring of 5.4 drops participants.
6. **The wake system call** is the one exception to today's rule, which Q3 granted on
   2026-12-07. RealtimeSanitizer sees it
   on Linux (through `syscall()`) and not on macOS; the exemption by name, the per-thread
   checks and review police it (5.8).
7. **macOS VST3 has no legitimate host workgroup.** The private interval measured well on the
   cluster step but is an undocumented use of Apple's API (Q6), and the audio thread stays
   outside it. AU in Live is inferred, not verified, to receive Live's workgroup (A9).
8. **Windows is untested here.** MMCSS's 32-thread default is shared with the host; JUCE's
   real-time thread call raises the host process's priority class; no Windows hardware to
   measure on (Off by default there, Q5).
9. **Oversubscription:** the host's own threads (Live runs its tracks on all performance
   cores and joins them to the workgroup whose recommended width BDSM reads), other plug-ins
   with pools, several BDSM instances. The process-wide budget limits only our own binary, and
   BDSM cannot see the delay its workers cause other tracks. Measured: other real-time threads
   at 50% duty cost 20-40%. Threads on demand and one performance core left to the host
   reduce it; A9's dense set measures it.
10. **CPU and power go up,** and laptops throttle under sustained load.
11. **Exactness depends on discipline** (2.4): the floating-point state per thread, the
    reductions, the double buffering, the external rows, the contact tails, the job protocol.
    A4, A5, the contact solve and every future cross-string sum must keep the invariants, and
    the tests must hash the double intermediates against the reference.
12. **The serial contact solve** can dominate ff chords (4.5, section 10), more so with the
    full board; the bordered step is Level 1, approved for A5 to choose by measurement, and
    lands only through the gate.
13. **The proxy is not A5's builder:** its contact and port counts, its hammer catch, its
    string order, its board and its chord are the profile study's, and its strings are
    undetuned (the review's copy is detuned). Dampers and contacts were not in the math
    prototype, and no threaded run has had contacts, sub-stepped keys, sleep or external
    efforts: their bit-identity rests on serial emulations of the order (3.6) until P3 and P4.
14. **SIMD gains were measured on kernels alone,** mostly at load 7-23; in-place gains will
    be smaller (the per-string work and the cluster around them stay). The x86 conclusions come
    from inspecting cross-compiled code; AVX2 has 16 vector registers, so wider kernels may
    spill. The Cortex-M7 build was not compiled here (no `arm-none-eabi` toolchain; CI has it).
15. **Auto-vectorization is fragile** (6.2); every kernel needs its guard.
16. **Wake latency** is paid by every block's first sample (about 13 µs at 32-128 samples,
    about 60 µs at 1024 with cold caches), most at small blocks; the elastic rule absorbs part
    of it (not yet measured).
17. **Deployment target:** workgroups and the atomic wait need macOS 11; none is set today
    (Q6 approved macOS 11 as the minimum). **Amended 2026-12-20:** P6.0 (5a48ae3) sets 11.0 as
    the build's target (5.6). What remains: no CI step reads the binaries' minimum yet, so a later
    flag or preset that changed it would go unnoticed.
18. **Host behaviour:** the workgroup can change with the device (workers re-join, and the
    audio thread never releases one), and `processBlock` may run on different host threads
    from block to block.
19. **A6 against the parallel step.** A6 changes `Cluster` (sub-stepped string slots, passes
    with re-solves) and was built before the dampers' speedup; merged after P3 it would be a
    hard merge. Hence A6 first (9.1). As committed it cannot damp its sub-stepped keys (G2 to
    F6 at 48 kHz); its integration, in progress, adds physical dampers on them, with a design
    and a cost not known here (4.6). What they cost in typical playing, where those keys sit
    damped, is measured when the integration reports, and again on the parallel step (P4).
20. **Level 1 in float is not double rounding (resolved for the default build by your
    decision of 2026-12-07).** An order change inside the float kernels moved the plugin
    build's output, float until the switch to double lands, by up to $10^{-5}$ of its peak
    over ten strikes (2.1), float rounding carried through the strings, the board and the
    contacts. You decided the audio path in double, "the whole path in double" (2.1;
    PROGRESS.md open question 23), so once the switch lands (`m3/double`, before P1; 13) the
    default build and the plugin's are double, and the risk is resolved for them. What
    remains:
    - the float builds: the float configuration, kept compiling and tested as a non-default
      option, and any target that keeps float, the embedded build's precision being a
      per-target choice (the precision report's 6; the Cortex-M7's is chosen when that
      target is measured, double preferred: your OK, 13). 2.1's float rows describe them, and
      an approved Level-1 change re-baselines their digests too, after passing the gate
      against the double build;
    - in the default build every Level-1 change passes the gate against the double-double
      reference, or compensated sums for a change that only re-associates sums (2.1, 7.3); P1
      checks the double-double build's own error first;
    - cost: every time in this ADR was measured or estimated in float and grows by section 3's
      factors (the typical scene 1.69-1.70 times single-threaded with the string kernels
      written for double, P5; 2.06-2.10 as a plain recompile) until P1 re-measures it
      in double, except where section 3 says double was not measured: A6's sub-stepped blocks,
      for which a double build also takes 4-35% more runs per contact step, and the per-string
      board scene, whose double working set sits at one cluster's L2 and may cost up to the
      beyond-L2 ×3.0-3.3 on one cluster (P1).
21. **The full board moves every scene up** (ADR-0004; estimates on a loaded machine, load
    7.6-50). On 32 rows at 4 participants, with L0, the typical scene (no hammers, no output
    path) takes about 64-82% of the period, typical playing with idle hammers and the output
    path 82-102%, and the 8-key ff chord's contact samples 126-146%; with Mindlin's count or
    per-string ports, both pending in ADR-0004, several periods. The board's items also add
    synchronizations to the critical path (L0's second completion count, or a Level-1 form's
    fold). What does not fit renders offline while the work continues (5.7); P1's quiet
    machine and A8 replace these estimates.
22. **The accuracy gate can hold back a change whose accuracy is equal in effect.** It
    compares the largest and RMS differences from a reference over the whole run, per scene
    and quantity. Where the change and the computation it replaces sit at the same rounding
    level, the change can miss by noise; then it does not land and comes back to you with its
    numbers. The gate is not loosened to let it through. On contact scenes both computations'
    differences from the reference include what rounding-level changes do to the converged
    forces: up to about $10^{-10}$ relative over a run in 2.1's table, about as much with a
    change of iteration count as without one. The samples whose counts or branches differ, and
    runs restarted from the reference's state, are reported beside the judgement as evidence
    (2.1); they do not replace it.
23. **Section 15's sizes are estimates for physics not designed yet** (the roadmap's, with
    its final check's corrections where cited). They size the executor's shape; each future
    ADR re-measures its own. If a requirement turns out larger than sized, the shape may still
    need an amendment then.

---

## 12. Rejected alternatives

| Alternative | Why not | Evidence |
| --- | --- | --- |
| A one-sample or one-block lag between threads; splitting the cluster into sub-clusters | A unit delay inside a cluster changes the physics (DESIGN.md L146); the bridge's rocking makes $Y_H$ dense, so sub-clusters would need it. Amended 2026-12-23: rejected for the strings' step; ADR-0012's board group runs ahead of the strings, but is not a lag | DESIGN.md, ADR-0002 §4 |
| Waveform relaxation, Jacobi or Gauss-Seidel across strings, Parareal, asynchronous relaxation | Iterative: equal to the direct solve only in the limit, with extra full passes and several synchronizations per sample | `math/` |
| A per-key Newton with lagged cross-key terms | You chose one joint Newton (ADR-0002 Q11); it would lag terms inside the cluster | ADR-0002 §11 |
| Freezing an idle contact's compression (the first draft's active list) | State left stale: 7.3-10.2% of the board's output after a restrike of a ringing, detuned key | `review-correctness/out/p2skip.txt` |
| A parallel Newton linear algebra | A step's linear algebra costs 1-3 µs against 0.13 µs per fork-join plus its own serial dependencies; split law evaluations are kept as an option to measure (4.5) | `profile/`, `math/` |
| Reductions in arrival order, float atomics, work stealing inside a reduction | Results would depend on timing (2.1) | `threads/` negative control |
| Fast-math, a float32 host or contact solve, truncated or reduced-order strings | Approximations | your rule |
| Blocking synchronization per sample | 2.8-31 µs per wake against a 20.8 µs sample | `profile/` |
| Spinning between blocks, never parking | macOS demotes the workers after about 1 s; slower than serial, 58-100% of blocks missed | `threads/` |
| Self-timed workers as the default | 15-73% of blocks missed with 25% callback jitter; kept as an option for hosts with a regular cadence | `threads/` |
| Mach semaphores for parking | One `semaphore_signal` per parked worker breaks "one call per block"; the C++ atomic wait costs the same as `os_sync` with one call | `host/data/summary_all.txt` |
| Task parallelism only, the cluster single-threaded | At most about 0.9 µs gained (the output path), about 4% | `profile/` |
| 5-8 threads across both clusters by default | Slower than 4 on this scene (cross-cluster synchronization about 3×). Amended 2026-12-23: rejected for the strings' step; ADR-0012's board group meets the strings twice a sample instead of three times. Amended 2026-12-28: and for ADR-0021's piano, whose six threads meet a few times in 32 samples | `threads/`, `math/` |
| A static gang without the elastic rule | Collapses when a participant is descheduled; deadlocks under a host pool that serializes | `host/` |
| Partition by key with two-level row sums | Level 1, and rows balance to 1.03 up to 12 participants | `profile/` |
| A third-party SIMD library | Unfused multiply-add on some targets, or not available on Apple libc++ or arm64 | 6.2 |
| Runtime instruction-set dispatch | Renders would depend on the machine | 2.5 |
| Explicit SIMD of today's layout for speed alone | At most 5% on arm64 | 6.1 |
| Vectorizing the per-string double terms across strings | No gain: control flow and indirection | 6.1 |
| `juce::Thread::startRealtimeThread` on Windows; JUCE's workgroup demo pattern; the libdispatch TLS key or the AudioToolbox SPI for VST3 | Raises the host's priority class; a mutex and condition variable on the audio path; private and fragile | `host/data/juce_evidence.txt`, `sources.txt` |
| Multi-sample closed forms (look-ahead, block superposition) | More work than the synchronizations they save; superposition breaks the no-drift invariant at rounding level. Amended 2026-12-23: rejected for the strings' step; the blocks of ADR-0012's board group save reads of the board's tables | 4.10 |

---

## 13. Questions for you

Q1-Q12 were answered on 2026-12-07; the answers follow, and each question below keeps its
text as asked, with its answer added. Q12 was added that day, after the answers to Q1-Q11,
and your answer to it accepted the ADR; everything not listed here was settled then.

**Your answers (2026-12-07).** On Q1-Q11 you wrote: "i generally agree with everything, i
still have reservations with aiming for level 1 accuracy". After the clarification that
Level 1 changes the rounding, not the equations, and is not a lower accuracy tier: "ok then i
may had misunderstood level 1, proceed with recommendations, as long as we are not
sacrificing accuracy I'm fine". On Q12, the same day: "and i accept q12". Recorded as:

| Q | Answer (2026-12-07) |
| --- | --- |
| 1 | Approved in full: Level 0 is the default; a Level-1 change lands one at a time, made in the serial step too, with the golden digests re-baselined once. Your condition, the accuracy gate (2.1): before it lands, every Level-1 change is shown to be at least as accurate as the computation it replaces, measured against a higher-precision reference (the double build for float results; a double-double or compensated-sum test build for double results) on the scenes that exercise it, contact scenes included. A change that fails the gate does not land and comes back to you. (How the gate measures this, 2.1's table and its rule for iterations, was written after your answer: it is this ADR's rule, settled when your answer to Q12 accepted the ADR) |
| 2 | Approved: (a)-(e) as proposed |
| 3 | Approved: one wake of parked workers per block on the audio thread, policed per thread; CLAUDE.md's matching text (9.4) is yours to apply (applied with your OK the same day: below) |
| 4 | Approved: two numbers per scenario, the worst block's share of the period and the total CPU, values from A8 |
| 5 | Approved: Off, Auto or 2-8 threads as a global preference; Auto by default on macOS, Off by default on Windows until measured there |
| 6 | Approved: (a) the private work interval for VST3 on macOS, settled after A9 checks placement in Live; (b) macOS 11 as the minimum |
| 7 | Adopted if a quiet machine confirms the gain; through the gate |
| 8 | (a) and (b) approved, each through the gate |
| 9 | Approved: (a) x86-64-v3 as the floor of shipped x86 builds; (b) `kFastFma` from the instruction-set macros. Both change x86 results once, so each is a Level-1 change on those builds and passes the gate in CI's x86 jobs before it lands |
| 10 | Approved now, for A5 to decide by measurement; the bordered step, if chosen, passes the gate |
| 11 | Approved as proposed: every contact's compression stays integrated every sample (no resync) |
| 12 | Accepted: "and i accept q12". The 13 requirements of section 15, with 15.4's changes to this ADR, and with them the ADR (G3), 2.1's measurement rule for the accuracy gate included, as Q12's text says; not the roadmap's Q16(b) |

The same day you asked "would switching to doubles help?". That question is not part of
these answers. The precision study (float, double and mixed builds) then reported
(`artifacts/precision/precision-report.md`): it recommended a double audio path with
kernels written for double. You decided it on 2026-12-07: "the whole path in double"
(PROGRESS.md open question 23). It is not one of this ADR's questions; 1.2, 2.1, section 3,
6.2 and risk 20 say what it changes here, and 9.4 carries its DESIGN.md text, whose wording
you approved the same day (after the answers below).

1. **The exactness standard (section 2).**
   - Proposal: every parallel schedule except S3, every active list and every SIMD change of
     6.3 is Level 0 (bit-identical, signed zeros included, to today's serial step, kept as a
     test-only reference until A8, for any thread count, assignment, block size and timing).
     Level-1 changes (the same equations, rounded differently, with differences bounded by
     rounding in direct computations and by the solvers' tolerances in iterations, and able to
     change iteration counts) only with your approval, one at a time, made in the serial step
     too and re-baselining the golden digests once. Nothing that depends on the thread count
     or on timing, ever.
   - Decision: accept, or allow only Level 0.
   - Why it matters: it decides what the tests prove and which changes come back to you. With
     Level 0 only, Q7, Q8, Q10 and Q11 are answered "no", and their gains (about 1 µs per
     sample from the row identity at 1-3 threads; about 12-13% of the string kernel beyond the
     bit-identical layout from lanes across strings grouped inside rows; 2.2-17× on the linear
     step of 20-30-key chords; the idle contacts' tails) are given up. The table of 2.1 shows
     what each moves on contact scenes.
   - **Answer (2026-12-07):** approved in full, with the accuracy gate for every Level-1
     change (2.1). Level 0 stays the default.

2. **Scope and order in M3 (DESIGN.md L546, L590, L598; ADR-0002 8.4).**
   - Proposal: (a) the parallel and SIMD foundation in M3: the executor and its protocol, the
     parallel cluster step (S1, then S2), the worker pools for the plugin and the renderer,
     the SIMD layer with its Level-0 changes; M11 keeps the rest (9.3). (b) The serial path
     first (P2: the solver's scans over the live set, resting hammers skipped, every contact's
     compression still integrated every sample, with a provable can-close bound shared with
     A6). (c) A6 reviewed and merged before P1, so the parallel step is written once over the
     sub-stepped cluster. (d) A4 resumes once the parallel framework exists (P3) and A5 once
     P2 is in, in the order of 9.1. (e) DESIGN.md L546, L590 and L598 as in 9.4, with T21 added
     to M3's definition of done; L546 loses its kit sentence ("the kit may split drums across
     threads with the kit air lagged one block"), whose block lag would depend on the block
     size: the kit's threading is decided in M7 under this ADR's standard, and L146's rule for
     cross-cluster terms stays as it is. (Amended 2026-12-23 by ADR-0015: that rule ends. Clusters
     that only air connects hear each other after the sound's travel time.)
   - Decision: approve, or reorder (for example A4 and A5 first on the serial step, threads
     after; or A6 rebased onto the parallel step after P4).
   - Why it matters: it amends a settled decision ("the piano runs single-threaded") and
     ADR-0002's plan. Building A5 on the old loops would put about 7 µs of removable serial
     work and an $O(C^2)$ contact scan into the piano (an 8-key ff chord at 8.5 times its
     deadline); ordering strings by row after A5 would move only its audited digests, not its
     renders. Merging A6 after P3 would mean a hard merge of `Cluster::step`. Removing the kit
     sentence avoids re-affirming a lagged coupling that your rule of 2026-12-06 may reject.
   - **Answer (2026-12-07):** approved, (a)-(e). With the full board the optimization work
     this order carries is M3 work and never deferred (9.1, open question 22).

3. **One system call on the audio thread per block (DESIGN.md L541; CLAUDE.md "Audio path").**
   - Proposal: once per block, and only if a worker is parked, the audio thread wakes the
     parked workers with one call (the C++ atomic `notify_all`: one `__ulock_wake`,
     `WakeByAddressAll` or `FUTEX_WAKE`), from one reviewed function outside the per-sample
     loop, the one annotated escape, exempted from RealtimeSanitizer by name; each worker parks
     at most once per block. Checked per thread: none in a per-sample region, at most one wake
     per block on the audio thread, at most one park per block per worker. The text of 9.4.
   - Decision: grant the exception, keep the rule and accept the alternatives' costs, or
     measure the sentinel first.
   - Why it matters: real-time workers must block every block or macOS demotes them (3.7), and
     blocked workers must be woken. The wake costs 0.8-3.8 µs per block with 3 workers at the
     median depending on load, with tails of p99 5.8-12.5 µs and max 9.3-16.0 µs at load
     2.6-3.0. The alternatives: self-timed workers (no system call; 15-73% of blocks missed
     with 25% callback jitter); a sentinel, one self-timed worker that wakes the others, so the
     audio thread makes no system call (not measured: it inherits the self-timed worker's
     sensitivity to jitter for one thread instead of all); or no parking (rejected). CLAUDE.md
     is your file; the matching text is in 9.4.
   - **Answer (2026-12-07):** approved: the exception is granted. CLAUDE.md's text (9.4) is
     yours to apply; with your OK the same day it is in CLAUDE.md and in DESIGN.md L723
     (below).

4. **Budgets (DESIGN.md L529-537; ADR-0002 Q2(c)).**
   - Proposal: each piano scenario gets two numbers on the reference machine at 48 kHz and
     128-sample blocks with the default thread policy: the worst block's wall time as a share
     of the period, and the total CPU over all threads, spinning included, in cores. Values
     from A8, as Q2(c) decided.
   - Decision: the form, or another (for example a deadline only).
   - Why it matters: a share of one core cannot be met by threading, which adds CPU (+63%
     measured at 4 threads on the typical scene); a deadline alone would hide what the host's
     other tracks lose.
   - **Answer (2026-12-07):** approved. Section 8 adds the full board's estimates and your
     decisions of 2026-12-06: the values are targets for the optimization work, never a reason
     to simplify the model.

5. **Threads in the plugin: defaults and control.**
   - Proposal: a global preference, not saved with presets or projects (the sound does not
     depend on it): Off, Auto, or 2-8 threads. Auto uses threads on demand: per block, the
     smallest participant count whose predicted work fits a target share of the period, so
     light blocks run on the audio thread alone, with no wake and no spinning; at most the cores
     of one performance cluster (4 on the M2 Pro, the audio thread included), one performance
     core left to the host, capped by the workgroup's recommended width and by a budget shared
     across BDSM instances; lowered when workers are absent or late, never because the work is
     heavy. Workers are created at prepare; lowering the preference applies at the next block,
     raising it beyond the created count at the host's next re-prepare. macOS: Auto by default.
     Windows: Off by default until measured on Windows hardware (M11); when on, one
     process-wide pool with 2 MMCSS registrations.
   - Decision: approve; or Off by default everywhere (the conservative choice, as Diva and
     Kontakt ship); or other defaults.
   - Why it matters: one BDSM Piano on one Live track gets one Live thread, and the typical scene
     alone misses every 128-sample block on one thread (3.7), so Off means BDSM Piano cannot play
     typical scenes at 128 samples. Auto's costs: at 4 threads the typical scene used about
     1.8 cores for 1.06 cores of work, and workers spin through each serial contact solve; the
     workgroup's recommended width ignores the host's own threads, which Live joins to the same
     workgroup, so caps do not prevent oversubscription; BDSM measures only its own blocks and
     cannot see the delay its workers cause the host's other tracks under the same deadline.
     On demand, those costs are paid only by heavy blocks. u-he Diva ships its multicore option
     off on Apple silicon and Kontakt its plug-in multiprocessing off, because workers on
     efficiency cores or fighting the host's pool made things worse; Pianoteq's manual says to
     enable it. The workgroup removed the efficiency-core failure on macOS in every measured
     run (0 of 294). A9's dense Live set (2-4 BDSM instances among CPU-heavy tracks, Off against
     Auto) measures the rest.
   - **Answer (2026-12-07):** approved as proposed.

6. **macOS: VST3 and the deployment target.**
   - Proposal: (a) VST3 on macOS uses a private work interval that the workers join and that
     the lowest-index worker present at the block's start drives (5.6), because the host's
     workgroup is not
     available to VST3; the AU remains the recommended format in Live on macOS; settled after
     A9 checks placement in Live. (b) A minimum macOS of 11, where workgroups and libc++'s
     atomic wait exist.
   - Decision: (a) the private interval, real-time threads without any workgroup (17% of runs
     on efficiency cores under load, measured), or VST3 single-threaded on macOS; (b) macOS 11,
     or older systems without workgroups (threads off there).
   - Why it matters: on the cluster step the private interval ran as fast as the workers in the
     master's interval (9.21 against 9.20 µs median, 4 interleaved rounds, load 5.0-5.6), kept
     the workers in the master's cluster and off efficiency cores in every run, and its start
     and finish never failed; with synthetic tasks and 4 jobs per block it was 5-12% slower
     with the hybrid wake (load 19-24). It is an undocumented use of Apple's API, and the
     audio thread stays outside it. The minimum version decides which Macs can load the
     plugin.
   - **Answer (2026-12-07):** approved: (a) the private interval, settled after A9 checks
     placement in Live; (b) macOS 11.

7. **The row identity for the board's load (S3; Level 1; amends ADR-0001 3.4).**
   - Proposal: once S2 is measured on a quiet machine, compute the board's row efforts as
     $e_{J,h} - (Z_H\Delta + R_{0,H} + \hat Ge_S)_h$ in the serial and parallel steps alike,
     if the gain holds (measured under load: −1.2 µs per sample at one thread, −0.5 to −1 µs at
     2-3, none confirmed at 4-8), re-baselining the digests.
   - Decision: adopt, or keep the sum of reactions.
   - Why it matters: it removes one synchronization and 0.86 µs of reaction sums, and lets the
     board start right after the host solve. On contact scenes, in double, the output moves by
     up to $1.7\cdot10^{-13}$ of its peak and the contact forces by up to $1.0\cdot10^{-10}$ N of
     65.6 N ($9.8\cdot10^{-11}$ relative), with the Newton's iteration counts unchanged in these
     runs; in float nothing moved in these runs, which is not guaranteed (2.1). ADR-0001 3.4's
     "lossless by construction" becomes "lossless to rounding" (T3 unaffected), a change to how
     a junction is computed, on which CLAUDE.md asks first.
   - **Answer (2026-12-07):** adopted if a quiet machine confirms the gain (P4), and only
     through the accuracy gate. With the full board the gain is re-measured: the board's items
     can then start with the strings' modal passes (4.3).
   - *2026-12-23:* with your yes to ADR-0017's question 1 neither S2 nor S3 is built. The strings go
     in blocks of 16 samples.

8. **SIMD layouts that change a summation order (Level 1).**
   - Proposal: (a) strings across lanes in blocks (6.4), with two accumulators per string and
     groups inside rows (or segments, if P4 chooses segments), after the Level-0 changes of 6.3
     and measured in place; (b) the radiation in eight partial sums (6.5).
   - Decision: yes or no to each.
   - Why it matters: (a) with groups inside rows, as row ownership requires, the string kernel
     measured 26% faster than today and 12-13.5% faster than the bit-identical block layout
     (15% with groups inside segments; 18-19% across all strings, which row ownership does not
     allow), single-threaded and alone; groups of 8 inside rows pad 24%, so AVX2 gains nothing
     there. Results become independent of the vector width. It changes the canonical summation
     order (digests once) and the layout's per-bank reference; on contact scenes the float
     build's output moves by up to $10^{-5}$ of its peak and its contact forces by up to
     $6.7\cdot10^{-3}$ relative, the double build's by $6.9\cdot10^{-14}$ and $4.1\cdot10^{-11}$,
     with Newton iterations unchanged. (b) −0.37 µs per sample; output only, so no contact sees
     it; float output unchanged in 400 000 samples; the double sums move by up to
     $6.4\cdot10^{-11}$ relative.
   - **Answer (2026-12-07):** (a) and (b) approved, each through the accuracy gate. With the
     full board, (b) also applies to L0's mic chains (4.9).
   - *2026-12-23:* with ADR-0017 the block kernels take the place of (a). (b) stays.

9. **x86 builds.**
   - Proposal: (a) x86-64-v3 (AVX2 and FMA) as the floor of shipped x86 builds, with no runtime
     dispatch; (b) `kFastFma` derived from the instruction-set macros, so clang on Linux and
     MSVC fuse like GCC and the macOS SDK.
   - Decision: yes or no to each.
   - Why it matters: (a) x86 machines without AVX2 and FMA could not run the x86 build, but
     runtime dispatch would make renders depend on the machine; raising the floor turns
     `FP_FAST_FMA` on for GCC and the macOS SDK, which changes their x86 results once; the x86
     conclusions are from inspected code, not runs, and whether CI's x86_64 tests under
     Rosetta can run a v3 build is to be checked. (b) Today the same source rounds differently
     by compiler on x86; the change moves clang's and MSVC's results once and makes every FMA
     target agree.
   - **Answer (2026-12-07):** approved, (a) and (b). Each changes x86 results once, so each
     is a Level-1 change on those builds and passes the gate in CI's x86 jobs before it lands.

10. **The contact solve's linear algebra (Level 1; amends ADR-0001 5.4).**
    - Proposal: after A5 measures `BM_PianoChordFF` on the parallel step, use the bordered step
      of 4.5 inside the same joint Newton when the live contacts outnumber the touched rows
      (dense LU otherwise), a deterministic rule; ADR-0002 Q11 and 5.4's rules unchanged.
    - Decision: approve now for A5 to decide by measurement, or bring the measurement back to
      you first.
    - Why it matters: ff chords are bound by this serial solve (section 10). For 20-30-key
      chords the dense LU costs 12-50 µs per linear step and the bordered step 1.9-6.6 µs
      (measured); at 10 keys they are about equal. The step itself agrees with the dense LU to
      rounding, but the Newton stops on a $10^{-9}$ tolerance: emulated on the 8-key chord, a
      step changed at that level moved the converged forces by up to $5.9\cdot10^{-11}$
      relative and the double output by $8\cdot10^{-14}$ of its peak, and added 50-127
      iterations to 98 937 (no failure, no fallback); in float the output did not move.
    - **Answer (2026-12-07):** approved now, for A5 to decide by measurement; if A5 chooses
      the bordered step, it passes the accuracy gate before it lands.
    - *2026-12-23:* with ADR-0016 the question falls away, for no joint solve of all hammers is
      left.

11. **An idle contact's compression: integrated or resynced (Level 1; amends ADR-0001 5.4).**
    - Proposal: no. Keep integrating every contact's compression every sample (4.4), with the
      reused start flows: about 2.4 µs per sample single-threaded on the proxy, about 0.6 µs at
      4 participants as per-contact items.
    - Decision: keep the integration, or resync the compression of a contact whose hammer is at
      rest from the string point's displacement at the throw and stop integrating it in
      between.
    - Why it matters: the modal and boundary displacements follow the trapezoidal rule of their
      velocities, so in exact arithmetic the displacement at the strike point equals the
      integrated compression and the resync is the same equation; in floating point it differs
      at the float or double rounding of the displacement, and the contact solve then moves its
      forces within its tolerance, as in Q7 and Q10. It would save the idle tails' cost at the
      price of a Level-1 change to ADR-0001 5.4's definition of the compression.
    - **Answer (2026-12-07):** approved as proposed: keep the integration. There is no
      resync step.
    - *2026-12-23:* with your yes to ADR-0017's question 1 this answer changes. In blocks the
      compression of a resting hammer is read from the string's place when its key is solved sample
      by sample again; nothing is frozen in between.

12. **The physics roadmap's requirements on the parallel design (section 15; new on
    2026-12-07).**
    - Proposal: accept the 13 requirements of section 15 now. The executor, its job kinds and
      its layouts are shaped for all of them in P1-P3, and M3 builds only what M3 needs.
      - M3 work whatever the answer, which Q12 does not change: the full board's L0 split with
        its second completion count (4.4 item 3, 5.2); A6's runs (4.6); the trailing output
        units for the full board's mics (4.9); the idle contacts' tails as per-contact items
        (4.3); LPT assignment on measured costs, re-balanced at ticks (4.2); bdsmrender's pool
        with no real-time cap and the same bits (5.7, P6); the arena sized at plan compile, as
        DESIGN.md L541 already requires; and each participant's share of the working set
        reported per scene (section 8, A8).
      - What accepting Q12 adds, as 15.4 lists it: units of any kind the plan defines,
        strings, a string's mode ranges and folds included, each declaring the rows it reads
        and writes, with any number of phases per sample (so the board's split becomes a
        large-bank job any bank can use); a kind in the job descriptor, with multi-tick and
        multi-block units reserved under requirement 6's unclaimed protocol and tick jobs under
        5.2's claims; $H$ from the plan, with no compile-time cap, masks and per-row arrays
        sized by it; A6's passes as a general pass loop that stops on fixed-order reductions;
        4.8 written for large $H$ (the tick's host updates split by rows); the audits' fold
        order written down with the places of the terms to come; 7.4's tests over all of these
        from the start; and DESIGN.md L546's clause on one string's modes (9.4; its clause on
        large banks goes in at acceptance either way, since the decided full board needs it).
      - Kept possible, not built: multi-tick control units and deferred multi-block output
        units with their unclaimed sub-unit protocol, tick jobs that overrun their tick, the
        lid's state projection, the in-house FFT and correlation kernels, nonlinear active sets
        and the output stage's sleep, per-string internal rates beyond A6, and more than one
        cluster by default. If ADR-0004's per-string ports are approved, two of these become M3
        work too: the tick's host updates split by rows, and tick work allowed to take longer
        than its tick offline.
    - Decision: accept now; or keep this ADR to M3's needs and amend it later, as each
      milestone brings its physics. With the second answer, if you approve ADR-0004 Q1
      (per-string ports), that approval amends this ADR's notation and its 4.8 in M3 as 1.4's
      last row words them ($H$ a plan quantity; the tick's host updates split by rows); ADR-0004
      1.5 says the same.
    - Also settled by your answer, since answering Q12 accepts the ADR: 2.1's measurement rule
      for the accuracy gate, this ADR's proposal for carrying out your condition of 2026-12-07,
      written after your answer. Every quantity (the outputs, the board's end flows, the
      contact forces, the final state, T3's balance) is judged over the whole run on every
      scene, contact scenes included; samples whose iteration counts or branches differ from
      the reference's, the counts themselves and runs restarted from the reference's state are
      reported beside it, not judged; counted Newton failures and fallbacks are judged. If you
      want the gate to measure otherwise, say so with your answer.
    - Why it matters: the requirements belong to milestones already planned (M4's tension
      modulation passes and morph steps, M8's nonlinear strings and along-string rows, M10's
      FEM body, per-string ports and output path), and the decided full board brings
      requirement 1's L0 split and requirement 6's trailing output units (its mics) into M3
      now. Amending later means reworking the executor's protocol and job descriptor
      after they exist, redoing the tests that prove them (T21's sweeps, the interleaving
      executor, the elastic-participation and mutant tests), and re-baselining the digests
      wherever a later change moves an order (the audit folds, the row order, the item
      partition). Accepting now costs design and test work in P1-P3 and builds nothing M3 does
      not use. Nothing in it changes a model, a contact law, the port or junction contract or
      the mode discretization, and every Level-1 option inside it (requirement 1's A, B, B'
      and O) stays under ADR-0004's question and the accuracy gate. Its sizes are the physics
      roadmap's estimates (its 8.8 and 8.9: revision 5's figures, which its revisions 6 to 12
      keep, revision 7 with two labels corrected and revision 11 with the working sets in MiB),
      with L0 first and the Level-1 forms that may
      follow it through the gate beside it, as 15.1 says.
    - **Answer (2026-12-07):** "and i accept q12". Accepted: the 13 requirements of section
      15 now, with 15.4's changes to this ADR, and, since answering Q12 accepts the ADR, the
      ADR itself (G3) with 2.1's measurement rule for the accuracy gate. The roadmap's Q16(b)
      is not answered by it (15.3 item 9). ADR-0004 1.5's route for the other answer ("amend
      later") no longer applies: this ADR makes the changes per-string ports need (1.4, last
      row; 15.4).

**Accepted (2026-12-07).** Your answer to Q12 accepted the ADR (G3, done), with 2.1's
measurement rule for the accuracy gate. At acceptance DESIGN.md took the texts of 9.4 in one
commit, every row but L529-536's, which gives the budgets' form and takes its values from
step A8, with no text for the table: that text comes back to you for approval, and until A8
the piano part of T19 reports against today's shares (9.4; ADR-0002 Q2(c)). L523's row went
in with the others and came out again after the acceptance's first check (section 14); with
your OK of 2026-12-07 it went back in as "float64 arrays" (below). CLAUDE.md's text for Q3,
yours to apply (9.4), is applied with the same OK (below).

**Decided outside this ADR's questions (2026-12-07): the audio path in double.** The
precision study recommended it (2.1, section 3), and you decided "the whole path in double"
(PROGRESS.md open question 23): the default build and presets become double, and the float
configuration is kept compiling and tested as a non-default option. That switch is
`m3/double`'s work, landing before P1 (below). It changes the sizes section 3 gives and, for
double results, the gate's reference (2.1); the SIMD layer targets double first, with the
string kernels written for double from the start, in P5 (6.2). This ADR's standard and
schedules do not change. 9.4 carries its DESIGN.md text (L77, L523, L543, L633, L724), whose
wording you approved on 2026-12-07 (below). The precision report left the embedded build's
precision a per-target choice (its 6), and so does this ADR (2.1, risk 20); with that OK, L77
and L633 say so for the Cortex-M7, double preferred for consistency.

**Your OK on 9.4's precision rows and CLAUDE.md's text (2026-12-07).** 9.4's last five rows
carry your decision into DESIGN.md. They were written after your answer to Q12, so the ADR
you accepted did not hold them, and they waited for your OK, with CLAUDE.md's text for Q3
(9.4). On 2026-12-07 you answered: "doubles could be nice for consistency, but I'm also ok
with per target until measured, and float64 is a goos consistent format everywhere, I'll take
your recommendations". The recommendations put to you that day, settled item by item:

- L77, L543, L633 and L724 restate the decision: double in the audio path and for coefficient
  math and tests, with a float configuration kept compiling and tested as a non-default
  option (L77, L633); a double struct-of-arrays layout (L543); and the brief's copy of
  CLAUDE.md's rule as fbf823b set it (L724). They went into DESIGN.md with the acceptance.
  Settled: they stay as written, L77 and L633 with the next item's clause.
- The Cortex-M7. L77 and L633 as first applied named no exception for the embedded build, so
  they made the Cortex-M7 build double too, which your decision did not name. The precision
  report did not measure that target and left the embedded build's precision a per-target
  choice (its 6: the core is a template, and the M7's preset names a double-precision FPU,
  `fpv5-d16`; 2.6), as the ADR you accepted said (2.1 and risk 20 at 6d17f32, restored after
  the acceptance's second check, section 14). CI only compiles that build, so its cost against
  L552's target (one 40-mode string with hammer, or one 150-mode membrane with beater, at 50%
  CPU or less at 48 kHz) is measured in neither precision (PROGRESS.md open question 17), and
  the firmware smoke (`tests/embedded/firmware_smoke.cpp`) instantiates `StringKey<float>` at
  fbf823b and on `m3/double`. Settled: the M7's precision stays a per-target choice until that
  target is measured, double preferred for consistency. L77 and L633 take that clause after
  their float configuration's: "the Cortex-M7 build's precision is chosen for that target when
  it is measured, double preferred for consistency". L543 and L724 need no change: like the
  lines they replaced, neither names an exception, not even the float configuration's (and
  L724 copies CLAUDE.md, your file).
- L523, the `.bdsmt` mode tables' arrays, is about stored inputs, not the audio path (the
  precision report's 5), so your decision did not settle it. Three texts were put to you:
  "float64 arrays" (proposed); "float32 arrays", as it was, which would bring float32's
  reduced precision into the double path through a table that feeds the board's coupling
  weights, as 2.1 excludes; and "arrays in the audio path's precision", the text the
  acceptance commit applied, which gives a table a different format and content hash in the
  double build and in the float configuration, while scenes and presets reference tables by
  hash (L524). Settled: "float64 arrays". One format and one content hash per table in every
  build, and no float32 values reaching the board's coupling weights in the double path,
  which the precision report warns against once tables feed them (M10's FEM board); tables
  take twice the bytes on disk, and the float configuration reads the same files. No code
  reads or writes `.bdsmt` yet, so nothing built changes.
- CLAUDE.md's "Audio path" line, your file, and its copy in DESIGN.md, L723 (Q3, 9.4).
  Settled: both read as 9.4 gives the line, "Audio path: no locks, syscalls, logging or I/O,
  except the one per-block worker wake on the audio thread and the workers' one park per
  block, of ADR-0003. Mark process functions [[clang::nonblocking]]." Neither says "no ...
  syscalls" any more without the per-block wake and park that L541 allows.

The budget table's text (L529-536) still comes back to you, with its values from A8 (9.4).

**Unresolved, needing no decision from you** (each closed at the step named):

- Every multi-thread number on a quiet machine, and which harness's per-thread efficiency
  holds (P1).
- S1 against S2, static against affinity-first claiming, row against segment ownership, the
  idle tails on row owners against the solver, and split law evaluations: performance only,
  all Level 0 (P4).
- The conservative can-close bound's exact form for host-rate keys (P2), shared with A6.
- Whether the AU receives Live's workgroup, and where the VST3's private interval places the
  workers in Live (A9).
- In-place gains of the SIMD changes (P5).
- Windows behaviour on real hardware (M11); the M7 compile with the new code and its
  `FP_FAST_FMA` (CI).
- Which macOS CI compiler runs `-Wfunction-effects` (P6).
- The accuracy gate's double-double reference build, every per-sample function in it in
  double-double, the contact law included, with its own error measured on the contact scenes,
  and the gate's harness (P1, before the first Level-1 step); S3's gain on a quiet machine,
  which decides Q7 (P4).
- A6's integration: the design and the cost of physical dampers on its sub-stepped keys, from
  its own record and review, before the merge (4.6).
- The switch to double that PROGRESS.md's open question 23 describes: the default build and
  presets in double, the float configuration kept compiling and tested as a non-default
  option, and the benchmark baseline re-measured in double. It is `m3/double`'s work, in
  progress, which does not wait for A6 and lands on `milestone/m3` before P1, so that P1
  re-measures this ADR's float times in double (section 3; 9.1) (`m3/double`, before P1).
- What double costs where section 3 did not measure it: the per-string board scene, whose
  working set in double (about 16.0-16.5 MiB at 48 kHz) sits at one cluster's 16 MiB L2 and
  may cost up to the beyond-L2 ×3.0-3.3 on one cluster (P1, on its quiet machine); and A6's
  sub-stepped blocks, with the extra runs a double build takes (P1 and P4, once A6's
  integration lands).
- The full board's own questions are ADR-0004's. None of their answers changes this ADR's
  standard; they change the sizes in sections 3, 10 and 15.
- The evidence lives in `artifacts/m3-parallel/`, which git ignores, so it exists only on the
  machine that ran it. Accepted with the ADR: the harnesses that tests and benchmarks will
  reuse (the phase probes, the thread-count sweep, the serial emulation of S2's order, the
  system-call checks) move into `bench/` and `tests/` when their steps are built.

---

## 14. Review record

The draft (51ac0ad) was reviewed through two lenses; every blocker, major and minor issue is
applied above, with two differences of form:

- **The interleaving executor.** The review suggested participants as step functions on one
  OS thread. Writing the job as resumable step functions would constrain the production
  code, so the test policy runs participants as threads that hold a token one at a time and
  hand it over at every synchronization point in an order drawn from a seed (5.3, 7.4): the
  same interleavings, no oversubscription, the same job code.
- **Off by default.** Q5 presents Off as the conservative option, with Auto's costs, as the
  review asked, but still proposes Auto, now on demand (5.5): with Off the typical scene
  misses every 128-sample block on one thread.

The review's serial checks were re-run from a separate build with the same results, and
every claim this revision added or changed was checked before it went in
(`apply-review/README.txt`): the facts the amended P2 rests on, external efforts in S2's
order, the Level-1 options on contact scenes, padding and kernel gains with groups inside
rows and segments, the estimates of 3.5 and 10, and S1 with the workers in a private
interval.

**The update of 2026-12-07** ran nothing new: it quotes the full board's evidence and the
physics roadmap's, both reviewed (header), and it changes no proposal of sections 2-9 except
as your answers and the full board require. The joint review below then checked it.

- `milestone/m3` merged in at 0306050 and then at bd14aaf, with no conflict. Every DESIGN.md
  line cited here was checked: none moved; L465 and L529 count 18.3k string modes now, and
  L223-L224 carry the full board. The code this ADR names (`Cluster::step<false>`,
  `free_run`, `hybrid_terms`, `free_pass`, `TwoAxisBridge::hammer_row`, `joint_residual`,
  `contact_increment`, `solve_contacts`, `joint_step`, `column_update`, `host_free_phase`,
  `row_dot`, `apply_run`, `run_apply`, `apply_phase`, `kCacheLine`, `DenormalGuard`,
  `BDSM_LANES_AS_LOOP`, `fp.hpp`'s comment on `fpv5-sp-d16`, the M7 toolchain's
  `-mfpu=fpv5-d16`, `engine.hpp`'s `render()`, `BM_DamperTypical/0`, `BM_DamperRelease`) is
  where it was. The dampers' cleanup at bd14aaf changed `cluster.hpp`, `cb_string.hpp`,
  `string_layout.hpp`, `dampers.hpp` and `bench_dampers.cpp` with the same bits; the facts
  4.4 quotes from them (`free_run` copies `flow_end` into `flow_now`, `hybrid_terms` sets
  `v_b_now = v_b`, a bank's `free_pass` copies `flow_end` into `flow_now`) were re-read there
  and hold. A6's symbols (`KeyChord`, `SubstepGroup`, `add_substep_string`, `BM_TopChordFF`)
  are on `m3/substep`, not merged; A5's `BM_PianoChordFF` and P1's `ReferenceCluster` do not
  exist yet.
- Your answers to Q1-Q11 (section 13), with the accuracy gate written into 2.1 and 7.3-7.4,
  and the plan, the budgets and the amendments brought in line (1.3, 1.4, 8, 9).
- Where the full board changes this ADR, with numbers, pointing to ADR-0004: 1.2, 3.1-3.5,
  4.3, 4.4, 4.9, 5.2, 6.7, 8, 9, 10, 11.
- Your decisions of 2026-12-06 on the accurate model and real time (open question 22, and
  performance as a priority): 1.1, 5.7, 8, 9, 10.
- Section 15 and Q12, from the physics roadmap.
- Tests on the merged trees: with 0306050, `ctest --preset dev` 332 of 332 passed; with
  bd14aaf (the dampers' cleanup adds its round-4 tests), 349 of 349; `uv run pytest` 535
  passed and 2 skipped on both.

**The joint review (2026-12-07).** This ADR, ADR-0004 and the physics roadmap were then
reviewed together, each against the others and against their evidence. Sixteen issues
concerned this ADR (3 major, 13 minor; two repeat others), and all are fixed. Nothing new
was run: A6's figures were re-read from `m3/substep`'s PROGRESS.md at 2401d3d, the sizes of
section 15 from the roadmap's revision 5 (its 8.8 and 8.9, now
`artifacts/physics-roadmap/physics-roadmap_v5.md`; `fix-r4/i1_scenes.txt`), and the code facts
from `milestone/m3`.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | major | A6's top-octave figures were 6358b7c's means, labelled worst blocks; the merge size was 6358b7c's | Re-quoted from 2401d3d (6766919's benchmark): worst blocks 74, 114 and 144% of the period for 5, 8 and 10 keys, means 69, 107 and 135%, so from eight keys such a block is over the period; the merge is 5178 inserted lines | header, 1.1, 1.2, 3.1, 3.4, 4.6, 10 |
| 2-3 | major (two issues) | Per-string and M10 sizes gave the Level-1 forms only, often unlabelled and older than the roadmap revision they cited; Q12 called them the roadmap's | L0 first, then the Level-1 forms: per string 5.9-23.6 periods with L0 and 2.9-15.3 with the Level-1 forms over every configuration, the typical scene 5.9-6.1 and 2.9-3.5; M10 up to about 24.5-64.5 with L0 and 12.8-42.0 with the Level-1 forms; offline about 22 times real time with L0 and 12-13 with A or O; Q12 names revision 5 | header, 1.2, 5.7, 10, 15.1-15.3, Q12 |
| 4 | minor | Four other section-15 sizes were older than the final figures: M10's periods, the working sets, 19,436 modes, the unscaled Mindlin proxy | Revision 5's: M10 12.8-42.0 periods (L0 up to 64.5), up to 45.1 and 67.4 MB with the in-plane modes (weights 65-91%), 19,485 modes, the proxy scaled to 9,264 modes | 15.2, 15.3 |
| 5 | minor | 1.2's per-string typical scene at 2.9-3.6 periods | 2.9-3.5 (A, B' or O, the host solve at its p50), as section 10 has it | 1.2 |
| 6 | minor | "1-2% faster"; the typical scene's board rows given to the 227-mode stand-in; `spsc_queue.hpp` said to use `std::atomic<uint32_t>` | About 2% (2.0% min, 2.4% median); the typical scene's 300-mode board, which has no elements; the parenthesis dropped (`spsc_queue.hpp` uses `std::atomic<std::size_t>`) | header, 3.2, 5.1 |
| 7-8 | minor (two issues) | 15.1 and the appendix cited `FINAL_QUESTIONS_AND_INPUTS.json`, written before the roadmap's revision 5 and stale | The roadmap's 8.9 (revision 5) cited instead; the JSON is no longer cited | 15.1, appendix |
| 9 | minor | Whole-scene working sets labelled per participant; "per string" read as a size per string | Per-sample working sets of the scene, each participant holding its share; "with per-string ports" | 1.2, 15.2, 15.3 |
| 10 | minor | Requirement 6's protocol claimed for multi-block and tick jobs it does not cover; the landing windows held "one tick's sub-units" to 10% | Multi-block units take the unclaimed protocol with due blocks, their per-block bound left open to the output-path ADR; tick jobs keep 5.2's claims and stall rule; the windows hold the sub-units due within one block to 10% of it | 1.2, 15.3 item 6, 15.4 |
| 11 | minor | The gate's reference row said it measures the rounding, not the solvers' tolerances | Reworded; samples whose iteration counts or branches differ from the reference's are reported apart, and the rounding is judged up to the first of them and after it from the reference's state; more Newton failures or fallbacks fail the gate | 2.1, 7.3, 7.4, risk 22 |
| 12 | minor | L546's clause on large banks waited for Q12 though M3 builds the split either way | It goes in at acceptance; Q12 keeps only one string's mode ranges | 1.4, 9.4, Q12, 15.4 |
| 13 | minor | Requirement 8 put an FFT inside the cluster against DESIGN.md L283 and did not label double accumulation | An FFT inside the cluster needs its own exception, for the ADR that designs that term; moving an existing bank to double accumulation is a Level-1 change through the gate and waits for the precision study | 15.2, 15.3 item 8 |
| 14 | minor | $V_\text{nl}/H$ used the host-row count's symbol for an energy; the low-k model unlabelled | $V_\text{nl}$ below $10^{-9}$ of the string's energy; the low-k model named as the one that drops the condensed term | 15.2, 15.3 items 4 and 10 |
| 15 | minor | The folds' 0.55-0.8 µs given to L0's second completion count too | The folds' cost; L0's count is one synchronization (0.1-0.15 µs) plus its port phase's imbalance | 3.3, 15.2, 15.3 item 1 |
| 16 | minor | "Typical playing fits" rested on the scene without hammers or mics | 64-82% labelled as that scene; typical playing estimated by the idle-hammer proxy with the output path, 82-102% with L0 and 60-82% with A or B | 1.2, 5.7, 10, risk 21 |

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The joint review's second round (2026-12-07).** The three documents were reviewed together
again. Ten issues concerned this ADR (1 major, 9 minor; two of them one issue), and all are
fixed. Nothing new was run: the gate's figures were re-read from `apply-review/out/level1.txt`
and `s3contact.txt`, the roadmap's revisions from `artifacts/physics-roadmap/`, the bass
string's ratios from `fix-r1/f5_costs.txt` §3 and the working sets from
`full-board/finish/out/derived.txt` 3.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | major | The gate's rule for iterations rested on a premise this ADR's own data contradict: that a change of iteration count or branch marks where the stopping rule's share of a difference begins. S3 ($9.8\cdot10^{-11}$ relative), strings across lanes ($4.1\cdot10^{-11}$) and Q10's step on the top ten keys ($2.7\cdot10^{-11}$) moved the contact forces as much with every count unchanged. The rule also stopped judging a contact scene's run after its first count difference, although its quantities include the final state, and it sat under the heading of your condition | The gate judges every quantity over the whole run on every scene, contact scenes included. Samples whose counts or branches differ, the counts themselves, and runs restarted from the reference's state (each to the next such sample) are reported beside the judgement as evidence, not judged; counted failures and fallbacks are judged. 2.1, Q1's answer row and Q12 say that this measurement rule is this ADR's proposal for carrying out your condition, settled with the ADR | header, 1.2, 2.1, 7.3, 7.4, risk 22, 13 (Q1's row, Q12, what remains) |
| 2 | minor | The gate's quantities and measure (the final state, the run) did not match its rule for iterations, which judged contact scenes one sample at a time after the first count difference | Resolved with #1: every quantity, the final state included, is judged over the whole run | 2.1, 7.4 |
| 3 | minor | P1, P3 and 7.4 tied to Q12 the units M3 builds whatever its answer | Marked M3 work whatever Q12's answer: the board's mode-range and port-range units with L0's second completion count, A6's runs and the trailing output units. Under Q12 only what it adds: strings and a string's mode ranges as units, the job descriptor's kind and $H$ from the plan | 9.1, 7.4, Q12, 15.3 items 1 and 6, 15.4 |
| 4 | minor | 4.9 and 15.3 item 6 sized `radiate` at 96 kHz on every mode to 0.45 fs without saying that this is ADR-0004 Q5's pending question | Qualified: two trailing participants at 96 kHz only if Q5 keeps every mode to 0.45 fs there; with the cap near the top of the audio band, about 3,433 modes and 8.3 µs, one participant | 4.9, 15.3 item 6 |
| 5-6 | minor (two issues) | The roadmap was cited as revision 5 at a path that has held revision 6 since 04:30, with requirement text that revision 5 lacks; its Q10 was quoted in words it never had | The roadmap cited as revision 7 (then `physics-roadmap.md`, now `physics-roadmap_pre-r4.md`), whose 8.8-8.9 keep revision 5's sizes; revision 5 named as `physics-roadmap_v5.md` and revision 6 as `physics-roadmap_v6.md`; what revisions 6 and 7 added to the requirements named; its Q10 quoted as it read until revision 4 | header, 10, 15.1, Q12, appendix |
| 7 | minor | 1.4 listed L537 among the lines this ADR amends, unlike section 8 and 9.4; 15.3 item 7 labelled 9.0-9.2 MB "with the bridge's table" | 1.4 and 9.4 give L529-536, L537 being ADR-0004 Q7's; 9.0 MB on the bare stand-in, 9.1-9.2 MB with the bridge's table | 1.4, 9.4, 15.3 item 7 |
| 8 | minor | A loud bass string's "12-72 times its linear work" joined the low-k model's C2 figure, an idealization, to the full model's A0 figure | 54-72 times in the full model, 12.5-31 times in the low-k model, labelled an idealization | 15.3 item 4 |
| 9 | minor | 6.7 gave the per-string bandwidth for the Level-1 forms' single pass only | L0 first: it streams the weights twice per sample, about 13 MB and 620 GB/s, about 5 times what A's kernel moved on 4 participants; then the Level-1 forms' one pass, 311 GB/s, 2.2-2.6 times | 6.7 |
| 10 | minor | The header's quote of your request of 2026-12-06 silently corrected your "end" to "and" | Quoted verbatim, "multi core end simd" | header |

Also brought in line with ADR-0004's fixes from the same round: if Q12 is answered "amend
later" and you approve ADR-0004 Q1 (per-string ports), that approval amends this ADR's notation
and its 4.8 in M3 (1.4's last row, Q12, 15.4; ADR-0004 1.5). Tests at this revision:
`ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed and 2 skipped.

**The joint review's third round (2026-12-07).** The three documents were reviewed together a
third time (`artifacts/m3-parallel/JOINT_REVIEW_R3.json`; its issue numbers below). Seven
issues concerned this ADR (1 major, 6 minor), and all are fixed. Nothing new was measured: the
fixes re-read `apply-review/out/level1.txt` and `s3contact.txt`,
`core/include/bdsm/junctions/contact.hpp` at bd14aaf, `artifacts/physics-roadmap/fix-r2/g4_costs.txt`
§1 and `full-board/finish/out/derived.txt` 3.; `joint-r3/jr3_numbers.txt` derives the rest from
the files it names.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The mics' trailing units were sized on the Kirchhoff count only; with Mindlin's count (ADR-0004 Q2) `radiate` takes about 22.4 µs at 48 kHz, more than a period | Qualified "on the Kirchhoff count", and the Mindlin case given: at 48 kHz two trailing participants, one per mic, or Q8(b)'s partial sums; at 96 kHz Q8(b)'s partial sums whatever the cap (about 22.4 µs at 9,265 modes, 84 µs at 34,763; `g4_costs.txt` §1, `jr3_numbers.txt` §2) | 1.2, 4.9, 15.3 item 6 |
| 3 | minor | 2.1's table took its contact-force maxima from different scenes in different rows | Each cell gives the chord's value, then the top ten keys', each the largest over that scene's run: strings across lanes in double $2.7\cdot10^{-11}$ and $3.0\cdot10^{-11}$ N, Q10's step in float $1.7\cdot10^{-12}$ and $9.5\cdot10^{-12}$ N; the relative figures in a column of their own | 2.1 |
| 6 | minor | 1.2 gave the board's medians unlabelled, where other places quote the minima | Min / median: 13.5 / 14.6 µs single-threaded and 5.9 / 6.0 µs at 4 participants with L0, A 4.7 / 5.0 and B 4.3 / 4.4 µs; the increments with the strings' traffic labelled medians | 1.2 |
| 9 | major | The double-double reference said nothing of the contact law: with libm's double `pow`, near the series switch its contact forces would carry about $2.2\cdot10^{-12}/(\alpha+1)$ relative error, and the series' truncation is sized for double, so on contact scenes it would not be higher precision | Every function the double-double build evaluates per sample runs in double-double: an in-house `pow` with the `exp` and `log` it needs, square roots, and the series branch's threshold or order chosen so its truncation stays below double-double rounding. Before the first gate, P1 measures the reference's own error on the contact scenes: a tighter threshold and a higher order must agree with it at least a hundred times below the smallest difference the gate judges there | 2.1 (Reference row), 7.3, 9.1 (P1), 13 (unresolved) |
| 10 | minor | 2.1 and risk 22 put the contact-scene differences down to the Newton's stopping tolerance ("tolerance-sized"; "the stopping rule can decide it"), which the whole-run data do not show | They say what the runs show: rounding-level changes moved the contact forces by up to about $10^{-10}$ relative over a run, about as much with a change of iteration count as without one; which part the stopping rule adds would take per-sample data. The gate's whole-run judgement is unchanged | 2.1 (Level 1, Iterations), risk 22 |
| 11 | minor | Q12 counted bdsmrender's uncapped pool and the plan-compile arena among what accepting it adds, though M3 builds both whatever the answer | Q12's proposal now lists M3's work whatever the answer (those two, the board's L0 split, A6's runs, the mics' trailing units, the idle tails as items, LPT on measured costs and the shares reported per scene) apart from what accepting Q12 adds, which is 15.4's list | Q12, 15.4 |
| 15 | minor | Section 8's "9.0-9.2 MB with per-string ports" cited files that give only 9.00 MB | 9.0 MB on the bare stand-in, 9.1-9.2 MB with the bridge's table (`full-board/finish/out/derived.txt` 3.) | 8 |

Also in this revision, beyond the review's issues:

- **The full board's bandwidth.** 6.7 said that from about 9,265 modes, and per string, the
  board's work is bound by the L2's bandwidth. The precision study's last check measured what
  one cluster's L2 delivers to the board harness's 4 participants, 262-272 GB/s
  (`artifacts/precision/check2/out/l2bw.txt`; `artifacts/precision/FINAL_CHECK.json`, issue
  2). A's kernel moved 121-129 GB/s per string and 134-169 GB/s at 32 rows, about half to two
  thirds of that, and at 32 rows its time per mode did not grow with the count. So at 48 kHz on
  one cluster the kernel is not bound by bandwidth; bandwidth binds beyond one cluster's L2
  (the 8,700-mode proxy, and in double also 96 kHz), and L0's two passes per sample are where
  it could bind first. 6.7 now says so and sets real time's needs against the L2's rate, not
  against what the kernels moved.
- **A6's dampers.** A6 as committed refuses a dashpot on a sub-stepped string, so its damped
  keys from G2 to F6 cannot be damped; its integration, in progress, adds physical dampers on
  them, as your decision of 2026-12-06 requires. The header, 1.2, 3.4, 4.6, 7.4, 9.1, 9.2,
  risk 19, 13 and requirement 11 say so; no design or cost is guessed.
- **Precision.** The precision study has reported and recommends a double audio path; your
  decision is pending. 1.2, 2.1, risk 20 and 13 say so; section 3 gives once what double would
  multiply this ADR's float times by; requirement 8 waits for your decision instead of the
  study. (Decided since, on 2026-12-07: the audio path in double; see the acceptance at the
  end of this section.)
- **The roadmap's revision 8** (then `physics-roadmap.md`, now `physics-roadmap_v8.md`;
  revision 7 is `physics-roadmap_pre-r4.md`) is cited where revision 7 was; in 8.9 it changed
  only requirement 8's note on the precision study and its introduction's citation of this ADR
  (0d77ff0 to adc4f93). (This sentence left the citation out until the fourth round's fixes
  were checked a third time; see the end of this section.)

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The joint review's fourth round (2026-12-07).** The three documents were reviewed together a
fourth time, after the roadmap's revision 9 had added the three methods you approved that day
(`artifacts/m3-parallel/JOINT_REVIEW_R4.json`; its issue numbers below). Seven issues concerned
this ADR (all minor; two of them one issue), and all are fixed. Nothing new was measured: the
fixes compare the roadmap's revision 9 with its revision 8 (8.5, 8.7, 8.9) and re-read the
precision study's `cost/profile/out/estimates_fd.txt`, `estimates_fd_doublex.txt`,
`cost/board/out/memory_fd.txt` and `fix1/out/board/board_tables.txt`, `m3/substep`'s
PROGRESS.md at 2401d3d and `core/include/bdsm/junctions/cluster.hpp` at bd14aaf
(`ClusterAudit::parametric_work`).

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1, 7 | minor (one issue, twice) | Requirement 9 no longer matched the roadmap, whose revision 9 added to 8.9 item 9 a morph's parametric work and its projection's truncation, booked apart (8.7); and the roadmap was cited as revision 8 at `physics-roadmap.md`, which has held revision 9 since 06:40, with revision 8 at `physics-roadmap_v8.md` | Requirement 9 keeps possible a morph's parametric work at a fixed state and its projection's truncation, booked apart (roadmap 8.7; it extends `ClusterAudit::parametric_work`), and 2.2's audited row is written down with their place (15.2, 15.3). The roadmap is cited as revision 10 at `physics-roadmap.md` (its fourth round's fixes, which change nothing in 8.8 or 8.9), revision 9 at `physics-roadmap_v9.md`, revision 8 at `physics-roadmap_v8.md`, revision 7 at `physics-roadmap_pre-r4.md`; in 8.9 revision 9 changed only requirement 9, and its 8.5 adds a live re-diagonalization as one more multi-tick job, which needs no change to requirement 6 | header, 10, Q12, 14, 15.1-15.3, appendix |
| 2 | minor | Section 3 gave the chord's contact samples after P2 at 4 participants as 87% in float, 120% in double and 105% written for double: the precision study's third, calibrated parameter set, beside section 10's 86-105% in float from its two sets, so double's upper end (156%) was hidden | The row on section 10's two sets as the study ran them: float 84-104% (section 10's own 86-105%), double 120-156%, written for double 105-134%; the calibrated set's 87%, 120% and 105% named as such | 3 |
| 8 | minor | Section 3, 6.7 and 8 left out that double's whole per-string working set at 48 kHz, about 16.0-16.5 MiB (board 12.9, host 1.7, strings 1.5 MiB), sits at one cluster's 16 MiB L2, while ×2.05-2.13 and "not bound by bandwidth" were measured on the kernel alone; on 8 participants they gave the float-sized port's ×1.59-1.62 only | The working set in double stated with its file (`memory_fd.txt`); the factors and the bandwidth finding labelled the kernel's alone; the whole double scene unmeasured and possibly up to the beyond-L2 ×3.0-3.3 on one cluster, an open item for P1 (13); ×1.59-1.89 on 8 participants by sub-block sizing, neither tuned; L0's 95-99 µs of L2 traffic holds only if the weights stay in L2 | 1.2, 3, 6.7, 8, 13 |
| 9 | minor | 2.1 and risk 20 said every time here grows by section 3's factors in double, but A6's sub-stepped blocks are not covered: a double build takes more runs per contact step, and no A6 block was timed in double | Section 3 gains a row and a note: not timed in double; a double build takes 4-35% more runs per contact step than the float build (26% on the ten-key chord), so the factor exceeds the arithmetic one, measured once A6's integration lands (P1, P4); the hard chord's factor labelled as the host rate's; 2.1, 3.4 and risk 20 point there | 2.1, 3, 3.4, risk 20, 13 |
| 13 | minor | Risk 20 gave the double-double build as the gate's reference for every change in a double build, dropping the compensated sums 2.1 allows for a change that only re-associates sums; 2.1 and risk 20 said the float rows would then describe a build that no longer ships, while the precision report leaves the embedded build's precision to each target | Risk 20: the double-double build, or compensated sums for a change that only re-associates sums (2.1, 7.3). 2.1 and risk 20: the float rows then apply only to a target that keeps float, the embedded build's precision being a per-target choice (the report's 6), with the double build as that target's reference | 2.1, risk 20 |
| 14 | minor | The header and 1.2 presented A6's review as due now, though 9.1 puts it after the integration that adds physical dampers on the sub-stepped keys, which your decision of 2026-12-06 requires | The header and 4.6: A6 waits for its integration with `milestone/m3` (in progress; it adds the dampers), then your review. 1.2: Q2 (approved) has it reviewed and merged before the parallel step is written, once its integration adds the dampers (9.1) | header, 1.2, 4.6 |

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The fourth round's fixes, checked again (2026-12-07).** A second check read the fourth
round's fixes in the three documents and the precision report. It raised seven issues (1
major, 6 minor; numbered below in the order it gave them; no file holds them, and the
roadmap's section 13 records them all). Three concern this ADR, all minor, two of them about
requirement 9; one of the roadmap's changed 15.1's account. All are fixed. Nothing new was
measured: the fixes re-read `full-board/bridge/cost/out/memory.txt`,
`full-board/finish/out/derived.txt` 3. and 8., `artifacts/precision/cost/board/out/memory_fd.txt`
and `artifacts/precision/fix1/out/board/board_tables.txt`, `hw.perflevel0.l2cachesize`, and the
roadmap's revision 11 against its revision 10 (`physics-roadmap_v10.md`).

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 2, 6 | minor (one issue, twice) | Requirement 9's "What" gave the morph's state convention, displacement and momentum held, as settled, while the roadmap's Q16(b) still asks it (momentum held, recommended, or velocity held); since answering Q12 accepts this ADR, it would also have answered Q16(b) | "A morph's parametric work at a fixed state (the work of each table or weight change, with the state held as the roadmap's Q16(b) decides, pending: displacement and momentum, its recommendation, or displacement and velocity)". The term, its place beside the host updates' parametric work and its fold order stay as written; they are the same under either convention, so answering Q12 does not answer Q16(b) | 15.1, 15.3 item 9 |
| 4 | minor | Working sets and the L2 were given in MB and in MiB, one unit here (the evidence files count "MB = 2^20 bytes"), while the weights and bandwidths are decimal MB; and "up to 16.5 MiB with the bridge's table: the board 12.9 MiB, the host 1.7, the strings 1.5" summed to 16.1 | A units bullet after the machine line. Every working set and the L2 in MiB (header, 1.2, 6.7, 8, 15.2 row 7, 15.3 item 7), no number changed; the weights (6.5 and 13 MB), the bytes a pass streams and the bandwidths stay decimal. The board in double: 12.9 MiB bare and 13.3 MiB with bound A's table (`memory_fd.txt`) | header, 1.2, 3, 6.7, 8, 15.2, 15.3 item 7 |
| 5 | minor (the roadmap's) | The roadmap cited this ADR's section 15 at 84ca03a in its section 8's introduction and at adc4f93 in its 8.9's, for the same statement | The roadmap's revision 11 cites this revision in both. 15.1 and the header say that in 8.9 revision 11 changed only requirement 7's unit and that citation; section 10 and Q12 cite the roadmap's revision 11 | header, 10, 13 (Q12), 15.1 |

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The fourth round's fixes, checked a third time (2026-12-07).** A third check read the
fixes again: the roadmap's revision 11, this ADR at 999a7db, ADR-0004 and the precision
report. It raised five issues (all minor; numbered below in the order it gave them; no file
holds them, and the roadmap's section 13 records them all). Two concern this ADR, and both are
fixed. Nothing new was measured: the fixes re-read `simd/results/padding.txt`, the two memory
models (`full-board/bridge/cost/py/memory.py`,
`artifacts/precision/cost/board/src/memory_fd.py`), `joint-r3/jr3_numbers.txt` §3 and
`hw.perflevel0.l1dcachesize`, and diffed 8.9 between each pair of the roadmap's revisions 6
to 12.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 2 | minor (every document's) | The units bullet put each part of a working set in MiB, yet the strings' part stayed "765 KB", which is 765 KiB (19,584 slots × 40 bytes = 783,360 bytes, `simd/results/padding.txt`; the memory models count 765 × 1,024 bytes, 0.75 MiB), and the L1 was "128 KB" (131,072 bytes), while 6.7's "110 KB" share of the weights is decimal (a quarter of 439,424 bytes) | The units bullet: binary sizes in KiB and MiB, KB, MB and GB decimal; the strings' stream, a core's share and the L1 in KiB. 3.1, 6.1, 6.7, 8 and 15.3 item 7: 765 KiB; 6.7: shares of 128 KiB or less and about 191 KiB, the L1 128 KiB, and at 32 rows each participant's weights about 107 KiB, a quarter of 439 KB. No size changed | header, 3.1, 6.1, 6.7, 8, 15.3 item 7 |
| 3 | minor | The header, section 14's note on the third round and 15.1 said that in 8.9 the roadmap's revision 8 changed only requirement 8's note, but it also moved its introduction's citation of this ADR from 0d77ff0 to adc4f93 (`physics-roadmap_pre-r4.md` against `physics-roadmap_v8.md`; the roadmap's section 13 says so), as revision 7 had moved it from d53ed75 to 0d77ff0; only revision 11's move was counted | 15.1 says once that revisions 7, 8, 11 and 12 each moved 8.9's citation of this ADR to its head at the time (d53ed75 to 0d77ff0, adc4f93, 999a7db and this revision; revisions 9 and 10 kept adc4f93) and, apart from that, what each changed in 8.9: revision 7 two labels, revision 8 requirement 8's note, revision 9 requirement 9, revision 10 nothing, revision 11 requirement 7's unit, revision 12 nothing. The header says the same in short; section 14's note on revision 8 names the citation too, marked as corrected | header, 14, 15.1 |

Also brought in line: this ADR cites the roadmap as revision 12 at `physics-roadmap.md` and
revision 11 at `physics-roadmap_v11.md` (header, 10, 13 (Q12), 15.1, appendix); the appendix's
rows for the fourth round and its second check point to `physics-roadmap_v10.md` and
`physics-roadmap_v11.md`, where revisions 10 and 11 now are. In 8.9 revision 12 changes only its
introduction's citation of this ADR, so requirements 1-13 keep their text.
Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The acceptance (2026-12-07).** `milestone/m3` merged in at fbf823b, with no conflict: it
changed only CLAUDE.md's precision rule and PROGRESS.md (open question 23), so `core/`,
`bench/` and DESIGN.md are bd14aaf's and every line cited here holds. Your answer to Q12,
"and i accept q12", accepted the ADR, and you decided the audio path in double the same day.
This revision ran nothing new, and it was meant to change nothing you accepted beyond what the
precision decision requires; the two checks below found two such changes, both since undone:
P5's wait for A6 (the first check), and the float rows of 2.1 and risk 20 limited to the
non-default float configuration, which dropped the embedded build's per-target precision (the
second). Of the rows it added, three also went beyond the decision, and all three are put to
you (13): L523's, whose text chose the tables' format (the first check took it out of
DESIGN.md again), and L77's and L633's, which make the Cortex-M7 build double too (the
second). It records Q12's answer and the acceptance (header, 1.2, 1.3, 1.4, 2.1, 7.4's
T21, 9.1's G3, 9.4, 13, 15.4), with no open or pending wording left about either; records the
precision decision (header, 1.2, 1.3 row 14, 1.4, 2.1, section 3, 3.4, 6.1-6.4, 6.7, 8, 9.1's
P1 and P5, 10, risk 20, 13, 15.1, 15.2 row 8, requirement 8); adds 9.4's rows for DESIGN.md's
float lines; and applies 9.4 to DESIGN.md in the same commit, every row but L529-536's, which
gives no table text (9.4; the first check below took L523's out again). CLAUDE.md is left as
fbf823b set it: its text for Q3 is yours to apply.
Tests on the merged tree: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The acceptance checked (2026-12-07).** A check of the acceptance commit (2cdbcc4) against
the ADR you accepted (6d17f32), PROGRESS.md's open question 23, CLAUDE.md, the precision
report and the code raised six issues (1 major, 5 minor); all are fixed here. It ran nothing
new. It rebuilt DESIGN.md from fbf823b by applying 9.4's rows and found the result equal to
2cdbcc4's, so the acceptance changed nothing else there, and the rows approved at 6d17f32
went in word for word.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | major | L523's new text, "arrays in the audio path's precision", made a decision nobody took. Its row was written after your answer to Q12; no source gives L523 a text (your "the whole path in double", open question 23, or the precision report, whose 5 reads L523 as stored inputs, not the audio path); and tying the tables' arrays to the build gives a table a different format and content hash in the double build and in the float configuration, while L524 has scenes and presets reference tables by hash | DESIGN.md L523 back to "float32 arrays" until you choose. 9.4's row and section 13 put the choice to you: (a) "float64 arrays" (proposed), (b) "float32 arrays" as now, (c) the audio path's precision | DESIGN.md L523; header, 1.4, 9.1 (G3), 9.4, 13; PROGRESS.md |
| 2 | minor | The other four precision rows (L77, L543, L633, L724) went into DESIGN.md with text the ADR you accepted did not hold. They restate your decision (L724 copies CLAUDE.md word for word), but 9.4 said every row went in "as written" without saying that their wording still needed your OK, and PROGRESS.md listed them among 9.4's texts | 9.4, section 13 and PROGRESS.md list the five rows as waiting for your OK, beside the budget table's text; the four stay applied, and a change you make goes into DESIGN.md as you approve it | header, 1.4, 9.4, 13; PROGRESS.md |
| 3 | minor | 1.4 listed CLAUDE.md's "Audio path" rule as amended, but its text is yours to apply (9.4, Q3, 13) and the acceptance left CLAUDE.md unchanged, so CLAUDE.md's line and DESIGN.md L723 still say "no ... syscalls", which L541 now qualifies; and G3 said DESIGN.md took 9.4's texts with no exception, though L529-536's was not applied | 1.4's row says CLAUDE.md's text is yours to apply and was unchanged at acceptance; G3 names the rows not applied; 9.4 notes the gap until you apply that text | 1.4, 9.1 (G3), 9.4 |
| 4 | minor | 9.4 said a row's "adds" words were inserted where they continue the line; in L542 they also replace "; CI runs RealtimeSanitizer." | 9.4 says so | 9.4 |
| 5 | minor | The switch to double (the default build and presets, the float configuration kept as a non-default option, the benchmark baseline re-measured) was filed under P1, whose row does not hold it, while `m3/double` makes it now without waiting for A6 (d79230c, 41713ad); and 2.1, section 3 and risk 20 described it as done, though at 2cdbcc4 `core/include/bdsm/config.hpp` still makes `sample_t` float unless `BDSM_DOUBLE` is set | The switch named as `m3/double`'s work, landing before P1 (9.1, 13, PROGRESS.md's Next); 1.2, 2.1, section 3 and risk 20 word it as decided: the float build the plugin's until the switch lands, non-default after it | 1.2, 2.1, 3, 9.1, risk 20, 13; PROGRESS.md |
| 6 | minor | P5 gained "A6 for the string kernels", a change to the order Q2 approved ("G3, alongside P3-P4") that neither your decision nor open question 23 makes; 6.2 credited it to the precision study, whose 4, item 2, says "Write the kernels for double from the start"; and this section's record of the acceptance said it changed no proposal beyond what the precision decision requires | The dependency dropped: P5 on G3, alongside P3-P4, as approved, with the string kernels written for double from the start (6.2); the acceptance's record corrected | 1.2, 6.2, 9.1 (P5), risk 20, 13, 14; PROGRESS.md |

Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**The acceptance checked again (2026-12-07).** A second check read the acceptance (2cdbcc4)
and the first check's fixes (02493d1) against the ADR you accepted (6d17f32), rebuilt
DESIGN.md from fbf823b by applying 9.4's rows (equal to 02493d1's file) and re-ran the tests.
It raised one issue (minor), fixed here. Nothing new was measured: the fix quotes the
precision report's 6, `tests/embedded/firmware_smoke.cpp` at fbf823b and on `m3/double`, and
`m3/double`'s PROGRESS.md at 0c49039.

| # | Severity | Issue | Fix | Where |
| --- | --- | --- | --- | --- |
| 1 | minor | The acceptance undid the fix of the fourth round's issue 13 with no decision behind it, and the first check left it so. At 6d17f32, 2.1 and risk 20 said that with a double decision the float rows, judged against the double build, apply only to a target that keeps float, "since the embedded build's precision is a per-target choice (the report's 6)". At 02493d1, 2.1, its Reference row, risk 20 and PROGRESS.md limited them to the non-default float configuration, and risk 20 said again that the float build "is no longer the one that ships", the claim that fix corrected. The Cortex-M7's precision was named nowhere, though nothing settled it: your words were "the whole path in double", the precision report calls the embedded build's precision "a per-target choice", the firmware smoke instantiates `StringKey<float>` at fbf823b and on `m3/double`, and `m3/double`'s PROGRESS.md (0c49039) leaves it open. Meanwhile L77 and L633 went into DESIGN.md with no embedded exception, presented in 13 as rows that restate your decision; and this section's record of the acceptance gave P5's wait as its only change beyond the decision | 2.1, its Reference row and risk 20: the float rows, judged against the double build, apply only to the non-default float configuration and to any target that keeps float, the embedded build's precision being a per-target choice (the report's 6); risk 20 resolved for the default build and the plugin's, with the float builds what remains. 9.4 and 13 tell you that L77's and L633's text as applied makes the Cortex-M7 build double too: your OK confirms that, or keeps the M7's precision a per-target choice, with that qualifier in both lines. The record of the acceptance names both changes beyond the decision, and the three added rows that went beyond it (L523's text; L77's and L633's reach to the M7) | header, 1.4, 2.1, 9.4, risk 20, 13, 14; PROGRESS.md |

Also brought in line, where the acceptance had limited float the same way: 6.2 (the float
types stay for the float configuration and for any target that keeps float), 15.2 row 8 and
15.3 item 8 (a bank moved to double accumulation in a float build; the longitudinal modes'
question concerns only the float builds). Where the ADR spoke of "the acceptance's check", it
now says the first (9.1's G3, 9.4, 13). DESIGN.md and CLAUDE.md are unchanged: the four
precision rows stay applied, waiting for your OK (13).
Tests at this revision: `ctest --preset dev` 349 of 349 passed, `uv run pytest` 535 passed
and 2 skipped.

**Your OK (2026-12-07).** Section 13 records your answer on the four items that waited for it;
DESIGN.md (L77, L523, L633, L723) and CLAUDE.md now carry their text, and the header, 1.4,
2.1, 9.1, 9.4, risk 20 and 13 no longer call them pending. Only the budget table's text still
waits, for A8. Tests at this revision (from `milestone/m3` at ab035f8): `ctest --preset dev`
349 of 349 passed, `uv run pytest` 535 passed and 2 skipped.

---

## 15. What the physics ahead requires of the parallel design (Q12)

Added on 2026-12-07, after the review. It is numbered after section 14 so that sections 1-14
keep the numbers ADR-0004 and the physics roadmap cite.

### 15.1 Where the requirements come from

The physics roadmap (`artifacts/physics-roadmap/physics-roadmap.md`, revision 12 of
2026-12-07; revision 11 is kept beside it as `physics-roadmap_v11.md`, revision 10 as
`physics-roadmap_v10.md`, revision 9 as `physics-roadmap_v9.md`, revision 8 as
`physics-roadmap_v8.md`, revision 7 as `physics-roadmap_pre-r4.md`, and each earlier one as
`physics-roadmap_vN.md`) ranks what a real piano does that the engine does not model yet
(radiation and the air, the body, the strings' losses, tension modulation, longitudinal modes,
the hammer and the action) and places each in a milestone (M4 to M10) and a future ADR. Its
section 8 lists what that physics asks of the parallel design, and its 8.9 condenses it into
the 13 requirements below, in its order.
The requirements' text follows revision 12's 8.9 (with 8.4, 8.5 and 8.7). Revisions 7, 8, 11
and 12 each moved 8.9's introduction's citation of this ADR to this ADR's head at the time: from
d53ed75, which revision 6 cited, to 0d77ff0 (revision 7), adc4f93 (revision 8), 999a7db
(revision 11, which also moved section 8's introduction there from 84ca03a, so that both cite
one commit) and this revision (revision 12); revisions 9 and 10 kept adc4f93. Apart from those
citations, in 8.9 revision 7 corrected two labels (requirement 4's bass string by model,
requirement 7's working set by table), revision 8 changed only requirement 8's note on the
precision study (reported, your decision then pending), revision 9 only requirement 9 (a morph's
parametric work and its projection's truncation, booked apart; 8.7), revision 10 nothing,
revision 11 only requirement 7's unit (the working sets and the L2 in MiB, as the evidence
files count them; no number changed), and revision 12 nothing. Revision 11's 8.7 and 7.4 give
the morph's state convention as the roadmap's Q16(b), pending, and requirement 9 says the same
(14). Revision 9's 8.5 also names a live re-diagonalization of the toolkit's reduced basis (the
roadmap's 7.4) as one more multi-tick job under requirement 6's protocol; requirement 6 needs
no change for it. Requirements 1, 6 and 8 carry wording that revision 6 took from this ADR's
own fixes and that revision 5 (`physics-roadmap_v5.md`) lacks: L0's completion count costed
apart from the folds, the unclaimed protocol for multi-block units, tick jobs under 5.2's
claims, landing windows held per block, the DESIGN.md L283 exception and double accumulation
as a Level-1 change. The roadmap's own question on them, its Q10 until revision 4 ("ADR-0003
takes these requirements now", to approve, or to keep ADR-0003 to M3's needs and amend it
later), is Q12 here; since revision 5 the roadmap leaves it to Q12. The roadmap went through four
adversarial checks; the last (`review-adversarial-r4/FINAL_CHECK.json`) left 1 major and 8
minor issues, mostly its per-string and M10 cost tables leaving out costs the full board's
text states (the residual compliance, L0 at 468 rows, the glue line's in-plane modes) and the
held strings' nonlinear work in typical playing. The roadmap's revision 5 answered them (its
section 13) and recomposed those tables (`artifacts/physics-roadmap/fix-r4/i1_scenes.txt`,
which reproduces the check's `review-adversarial-r4/r4_checks.txt` S1-S2). Revisions 6 to 12
keep those sizes in their 8.8 and 8.9, which this section takes: revision 7 corrected two
labels, as above, and revision 11 gives the working sets in MiB (requirement 7) and, in 8.8,
the host matrix's 1.75 MB (decimal) as 1.67 MiB, which no requirement quotes; revision 12
changes neither.

How to read the requirements:

- **Sizes** are at 48 kHz and 4 participants unless stated. Most are estimates composed from
  parts measured on a loaded machine (load 7.6-50 for the board, 10.6-30 for the per-string
  cost study). P1's quiet machine, A8 and each future ADR replace them.
- **L0 first.** A size for the board gives L0, the Level-0 form built first, then the Level-1
  forms (A, B, B', O) that may follow it through the gate (2.1) if ADR-0004 allows their kind.
  At 176 and 468 rows L0 is not measured; its time there is ADR-0004's estimate, up to twice
  A's (it streams the weights twice per sample).
- **Pending proposals.** Several sizes depend on ADR-0004's pending proposals (per-string
  ports, Mindlin's count, the glue line's in-plane modes, the residual compliance, every mode
  to 0.45 fs at 96 kHz). They are sized here so the design does not preclude them; whether
  they come is ADR-0004's question.
- **M3 builds** means P1-P6 build and test it in M3. **Kept possible** means the executor's
  interfaces, its job descriptor and its layouts leave room for it, with no code until its
  milestone, so that adding it does not change the protocol, the tests or the digests of what
  exists; that is checked when each is built.
- Nothing here changes or simplifies a model. Under your decisions of 2026-12-06 a job kind
  that does not fit in real time still runs offline with the same bits (requirement 13).

### 15.2 The thirteen at a glance

| # | Requirement | Size | M3 builds | Kept possible |
| --- | --- | --- | --- | --- |
| 1 | One bank split across participants, both exact ways | 3,433-9,265 board modes in M3, about 12,600 with in-plane modes; M10 up to about 22,800; on the path, L0's second completion count (one synchronization, 0.1-0.15 µs, plus its port phase's imbalance) or a Level-1 form's fold (0.55-0.8 µs single-threaded at 32 rows) | L0's split, written for any bank; the full board first | the Level-1 forms as ADR-0004 allows them, through the gate; other banks |
| 2 | Host rows as a plan quantity | 32 rows; 468 with per-string ports, 702 from M8; elimination 26.6 µs serial and 9.1 µs at 4 at 468 rows | $H$ from the plan everywhere; $\delta_0$ by row owners | the tick updates split by rows (M3 with per-string ports); table rebuilds as multi-tick jobs. *Amended 2026-12-23: with ADR-0013, 0014 and 0016 no tick updates the rows, and tables are rebuilt with a new plan in the background* |
| 3 | Items that span rows | a key's contact over 2 rows, 2-6 with per-string ports; a string's 2-3 sets | items that declare their rows; folds after them | nonlinear strings' items (M4, M8) |
| 4 | Per-string items, and mode ranges within one string | a loud bass row 29.7-138.2 µs; one A0 string 11.0-22.1 µs (the full longitudinal model) | claim units of several kinds; LPT per tick | mode-range items of one string (M4-M8) |
| 5 | A variable number of passes per sample | 0.4-1.6 µs per sample at 32-48 rows; 1-19 µs at 468 | A6's passes as a general loop | tension modulation's and the nonlinear strings' passes |
| 6 | Job kinds beyond the step | output heads 1.8-89% of a core per stereo pair; landing windows of 50-10,330 ticks; a per-string ramp tick 7.75 ms | trailing output units (the full board's mics); a kind in the job descriptor | multi-block and multi-tick units (unclaimed sub-units), tick jobs (5.2's claims) and their offline overrun; the lid's projection |
| 7 | The working set per participant | per sample for the whole scene, each participant holding its share: 1.4-2.5 MiB on 32 rows; 9.0-67.4 MiB with per-string ports (468-702 rows, M10's in-plane modes included); 16 MiB of L2 per cluster | the arena sized at plan compile; shares reported | streamed output partitions (0.09-2.4 GB) |
| 8 | Kernels in the SIMD layer's plan | FFTs of 64-16,384 points (inside the cluster only with an exception to DESIGN.md L283) | the layer and the board's kernels, able to accumulate a bank in double | the FFT, shifted dot products, correlations; a bank moved to double accumulation in a float build (Level 1; the audio path is double, 2.1) |
| 9 | Audits | — | 7.1's folds; the order written with the places of the terms to come | radiated energy, $V_\text{nl}$, the convolution outside; a morph's parametric work at a fixed state and its projection's truncation, booked apart (roadmap 8.7; it extends `ClusterAudit::parametric_work`) |
| 10 | Sleep | output delay lines ringing 2-3 s; a gate at $V_\text{nl}$ below $10^{-9}$ of the string's energy | A4's sleep per row | the output stage's sleep; nonlinear active sets |
| 11 | Per-string internal rates | — | A6's sub-stepped keys | other strings' rates (M8) |
| 12 | Scaling beyond one 4-core cluster | M3's ff-chord contact samples 126-146% of the period at 4 on 32 rows with L0 (104-127% with A or B); with per-string ports 5.9-23.6 periods with L0 (2.9-15.3 with the Level-1 forms); M10 up to about 24.5-64.5 periods with L0 (12.8-42.0 with the Level-1 forms) in typical playing | no assumption of one cluster or 4 participants; 5-8 measured | more than one cluster by default |
| 13 | Offline | — | bdsmrender's pool, no cap, the same bits | tick work that overruns its tick, per kind as built |

### 15.3 Each requirement

**1. One bank split across participants, both exact ways.**

- *What:* any bank (the board now; later the case, a cavity, the kit's air, a cymbal plate)
  can be split over participants in two ways. Level 0: mode-range items, a completion count,
  then each port's two chains whole on one participant in the kernel's lane order (the full
  board's L0, 4.4 item 3). Level 1, only with your approval and through the gate: a number of
  super-blocks fixed by the plan, never by the participant count, whose partial sums are
  folded in a fixed order (the full board's A, B, B' and O; 2.1, 2.3).
- *Size:* the stand-in's full set at 48 kHz, 3,433 modes with the Kirchhoff count and 9,265
  with Mindlin's (3,496-3,545 and 9,264 with the explicit bridge), about 6,800-12,600 with the
  glue line's in-plane modes; M10's FEM board up to 19,485 bending modes (ADR-0004 3.2, with
  the grid edge's shear modes; the cost runs used 19,436), about 22,800 with the membrane's
  in-plane modes (roadmap 8.1); the closed lid about 336 cavity modes below 1.5 kHz (about
  9,200 to 5 kHz); 34,763 at 96 kHz with Mindlin's count if ADR-0004 Q5 keeps every mode to
  0.45 fs there (`full-board/fix2/out/derived2.txt`). On the critical path sits L0's second
  completion count, one synchronization (0.1-0.15 µs within a cluster, 3.7) plus the
  imbalance of its port-range phase, or a Level-1 form's fold: 0.55-0.8 µs single-threaded at
  3,433 modes and 32 rows (the first draft's folds, B 546-555 ns and A 705-808 ns;
  `full-board/study/out/cost/prof_48000.txt`); at 468 rows A's fold took 1.9-4.5 µs at 4-8
  participants (`full-board/bridge/cost/out/tables.txt`) and O's, with its $Y_be$, 11.5-12.5
  µs (roadmap 8.1).
- *M3 builds:* L0, written as a large-bank job: mode-range items, a completion count,
  port-range items, any bank its user, the full board first (ADR-0004). The board's split is
  M3 work whatever Q12's answer (4.4 item 3); Q12 makes it a job any bank can use. Port ranges
  aligned to cache lines at 3 and 6 participants are P4's.
- *Kept possible:* the Level-1 forms, as ADR-0004 allows their kind, through the gate; a
  split of a Level-1 form's fold by port groups, which keeps that form's bits at every
  participant count but is not Level 0 against today (90 of 90 runs thread-count invariant,
  `full-board/bridge/cost/out/raw/checks/thread_invariance.txt`); other banks.

**2. Host rows as a plan quantity.**

- *What:* no hard-coded 32 in factors, masks or loops, and no compile-time cap. The
  per-sample elimination split by output rows, each row's dot product whole on one
  participant in a fixed column order (Level 0). The tick's host updates split by rows along
  the engine's own rank-one path (Level 0), and allowed to take longer than their tick
  offline. The $Y_H$ build and factor on any change of the board's table as multi-tick jobs
  (requirement 6).
- *Size:* rows: 32 today; 35 with rim rows; 36-42 with 4-10 radiation ports; 48 with the
  along-string axis on 16 segments; 176 with one pair per key; 468 with per-string ports
  (pending in ADR-0004), 702 with the along-string axis from M8, plus rim and radiation rows
  at M10. Elimination per sample as row strips: 0.09, 3.55 and 26.6 µs single-threaded at
  32, 176 and 468 rows; split by rows 0.12, 0.88 and 9.1 µs at 4 participants (p50; mean 10.8
  at 468) and 0.46, 1.62 and 5.8 µs at 8; about 60 and 21 µs at 702 rows ($H^2$). The split
  is bit-identical to the engine's column form at every size and at 2, 3, 4 and 8
  participants (0 of 2,000 samples differ;
  `full-board/bridge/cost/out/raw/checks/host_bit_identity.txt`). A pedal-ramp tick: 4.4 µs
  at 32 rows; 0.81 ms serial, 0.73 at 4 and 0.45 at 8 at 176 rows; 14.7 ms serial, 7.75 at 4
  and 4.83 at 8 at 468 rows, against a 0.667 ms tick, so about 242 µs per sample at 4 during
  a per-string ramp (`full-board/bridge/cost/out/ticks.txt`). The $Y_H$ build plus factor:
  2.3, 71 and 689 ms at 32, 176 and 468 rows; a refactor 0.04, 6.1 and 141 ms
  (`artifacts/physics-roadmap/fix-r3/h1_ports.txt` §3). The residual compliance, if
  ADR-0004 adds it, is one or two more $H\times H$ products per sample, split the same way:
  9-18 µs at 4 participants at 468 rows (`r4_checks.txt` S1).
- *M3 builds:* the row count from the plan in the executor, the row partition, the masks and
  the host solve's loops; under S2 each row owner computes its own rows' $\delta_0$, as S2
  already does at 32 rows. The core's own limits (`ModalBank::kMaxPorts` = 32,
  `core/include/bdsm/resonators/modal_bank.hpp:67`, and the cluster's per-port arrays) become
  plan-sized only with ADR-0004's per-string ports: that core step is ADR-0004's.
- *Kept possible:* the split tick updates and their offline overrun (M3 work if ADR-0004's
  per-string ports are approved); the table rebuilds as multi-tick jobs. A blocked refactor or
  a Woodbury path in place of the engine's rank-one updates would evaluate the same matrix
  another way: Level 1, needing your approval and the gate, and not proposed.

**3. Items that span rows.**

- *What:* an item may read and write several rows: a key's contact (its hammer port and its
  strings' ports at the strike point), a string's nonlinear evaluation over its two
  polarizations' sets and, from M8, its longitudinal set. Each row's chain folds after every
  item it depends on, in string order.
- *Size:* a key's contact spans 2 rows today (`TwoAxisBridge::hammer_row`) and 2-6 with
  per-string ports (1-3 strings × 2 axes); a string's sets 2, then 3 from M8.
- *M3 builds:* items declare the rows they read and write, and 4.3's completion counts
  include them; today's per-key work (4.2, 4.3) is their first user. With per-string ports
  4.3's placement (the live set on the solver participant) handles 2-6 rows unchanged.
- *Kept possible:* the strings' nonlinear evaluations as items (M4's tension modulation,
  M8's longitudinal modes).

**4. Per-string items, and plan-fixed mode ranges within one string.**

- *What:* where one row's work, or one string's, does not fit a participant's share of a
  sample, the unit becomes the string, or a plan-fixed range of one string's modes folded in
  a fixed order. LPT weights come from each item's measured cost per tick, and worst-case
  planning uses ff bass chords with nonlinear strings.
- *Size:* a loud nonlinear bass string costs 54-72 times its linear modal work in the full
  longitudinal model (C2 53.9, A0 71.9), and 12.5-31 times in the low-k model, which drops the
  condensed term (an idealization, sized only for comparison; C2 12.5, A0 30.6;
  `artifacts/physics-roadmap/fix-r1/f5_costs.txt` §3). On today's 16 segments the 36 wound
  strings sit on 6 bass rows of 3-8 strings each; with every string on a row loud, a row takes
  29.7-138.2 µs in the full model at 20-10 Gflop/s (all six rows over the period at the
  measured 15 Gflop/s), and 10.6-39.7 µs in the low-k model; one A0 string 11.0-22.1 µs in the
  full model (roadmap 8.3; `artifacts/physics-roadmap/fix-r3/h2_string_work.txt`,
  `fix-r2/g4_costs.txt` §7).
- *Arithmetic:* a sum that exists today, split by ranges, must stay whole on one participant
  (L0's two phases), or the split is a Level-1 change under the gate (2.2). The nonlinear
  terms do not exist today: their order is fixed when they are designed, in their own ADR,
  chosen for accuracy and measured against a higher-precision reference as the gate does;
  from then on any participant count gives the same bits.
- *M3 builds:* claim units the plan defines (rows, strings, mode ranges, port ranges), not
  only rows, assigned by LPT and re-balanced at ticks (4.2). M3's plans use rows and the
  board's ranges.
- *Kept possible:* mode-range items of nonlinear strings (M4-M8).

**5. A deterministic, variable number of passes per sample.**

- *What:* A6's passes generalized. The number of passes depends on the data but not on
  timing: the stopping decision is made from per-row residuals reduced in a fixed order,
  identically on every participant (Level 0), with the contact Newton nested in each pass.
  Each pass is a synchronization and a host solve.
- *Size:* a barrier (0.1-0.15 µs within a cluster, 3.7) and a host solve (0.28-0.63 µs at
  32-48 rows) per pass: about 0.4-1.6 µs per sample for tension modulation's 1-2 extra passes
  at 32-48 rows; at 468 rows 1-19 µs per sample for 1-2 passes, from the 8-key chord's 46
  columns to every row (roadmap 8.3; `h1_ports.txt` §2, §7). A6 itself runs up to 4 passes,
  2.0-3.4 per contact step (3.4).
- *M3 builds:* A6's passes (4.6) as a general pass loop: a phase of the job that repeats until
  a fixed-order reduction, computed the same on every participant, says stop.
- *Kept possible:* tension modulation's passes (M4) and the nonlinear strings' (M8).

**6. Job kinds beyond the per-sample step.**

- *What,* five kinds:
  - trailing output units within the block (4.9), extended to the convolution's direct-form
    heads (128-256 taps per input-output pair) and to per-mode radiation sums, divisible
    among participants; with them the output path adds no latency;
  - multi-tick control units (a lid change's table work, wood-morph steps, the host
    matrix's build, factor and refactor), split at plan time into sub-units with plan-fixed
    due ticks, each a pure function of its input checkpoint. Sub-units are not claimed: any
    worker may attempt one, writing only scratch private to the attempt and publishing by one
    atomic compare-and-swap tagged with the job's generation; at a due tick the audio thread
    recomputes any unpublished sub-unit into its own scratch and publishes it, never waiting
    for a worker; a late worker's result is discarded; buffers return to a plan-sized pool
    only when every attempt has released them; the result switches in at a plan-fixed tick.
    The bits are the same whoever computes them, so this is Level 0 and nothing depends on
    timing. The audio thread's worst case is the sub-units due within one block, which the
    landing window sizes. The protocol is new: 5.2's claimed units cannot be redone, and its
    stall rule does not apply to these units;
  - deferred multi-block units with deadlines: long FFT partitions, each starting at least
    twice its length into the response, so their work spreads over the blocks before their
    deadline. A late one must not stall the audio thread either, so they take the same
    unclaimed protocol with due blocks in place of due ticks: each partition split at plan
    time into sub-units that are pure functions of their input checkpoints, any worker may
    attempt them, and at a due block the audio thread computes those not yet published.
    The output then does not depend on who runs a sub-unit, and the audio thread's worst
    case is the sub-units due in one block. Whether a partition splits finely enough to hold
    that to a stated share of a block is the output-path ADR's to show when it sizes the
    partitions; until then this bound is open;
  - tick jobs that must finish at their own tick (the tick's host updates, requirement 2).
    Their result is needed at that tick, so it cannot be redone later: they run as claimed
    units under 5.2's protocol (the audio thread takes every unit no worker has claimed and
    never waits for one that has not claimed), and a participant descheduled while holding
    one stalls the tick as 5.2 says, which its stall detector catches. Offline they may take
    longer than their tick;
  - a lid change's state projection at its switch tick, as per-sample items (the audio
    thread alone when workers are absent).
- *Size:* output heads 1.8-7.6% of a core per stereo pair at 40 inputs and 21-89% at 468
  per-string inputs (`artifacts/physics-roadmap/fix-r1/f4_output_path.txt`; `h1_ports.txt`
  §6); FFTs of 2,048-16,384 points. Landing windows that hold the sub-units due within one
  block (four ticks), the audio thread's worst case, to 10% of it, so 2.5% per tick (a window
  of $W$ ticks with $4\cdot\text{cost}/W \le 0.2667$ ms): 50-135 ticks for a morph step's bank
  work on 32 rows (3.3-9 ms); the host matrix's rebuild alone 34, 1,071 and 10,330 ticks at
  32, 176 and 468 rows (2.3, 71 and 689 ms, up to 6.9 s); both at 32 rows at least 50 ticks,
  84 if their costs add (`r4_checks.txt` S7). A per-string pedal-ramp tick 7.75 ms at 4
  participants against a 0.667 ms tick. The lid's projection 0.01-0.74 ms on the audio thread
  alone for a coupled band to 1.5-5 kHz, 0.85-8.2 ms if every mode of 3,433-9,265 changed
  basis (`artifacts/physics-roadmap/fix-r3/h4_lid_projection.txt`).
- *M3 builds:* trailing output units for the full board's mics, M3 work whatever Q12's
  answer (4.9). On the stand-in's Kirchhoff count one participant at 48 kHz, and at 96 kHz two
  if ADR-0004 Q5 keeps every mode to 0.45 fs there (one if the cap stays near the top of the
  audio band). With Mindlin's count (ADR-0004 Q2) `radiate` takes about 22.4 µs at 48 kHz:
  two participants, one per mic, or Q8(b)'s partial sums; at 96 kHz Q8(b)'s partial sums
  whatever the cap (about 22.4-84 µs against the 10.42 µs period;
  `artifacts/physics-roadmap/fix-r2/g4_costs.txt` §1,
  `joint-r3/jr3_numbers.txt` §2). With Q12, the job descriptor carries a kind, and the workers' loop can serve a second
  protocol class between blocks; that class is designed and reserved, not built.
- *Kept possible:* the multi-block units (M10's output path, with the output-path ADR's
  bound); the multi-tick control units (the morph and the lid's table swaps, from M4); the
  tick jobs split by rows and their offline overrun (M3 work if ADR-0004's per-string ports
  are approved); the lid's projection (the air ADR).

**7. The working set per participant.**

- *What:* each participant's share of the per-sample working set within its core's share of
  L2, and of L1 where that matters, reported per scene; streamed output partitions exempt
  (read once per partition period); the arena sized at plan compile for all of it.
- *Size:* per sample, for the whole scene, with the strings' 765 KiB: 1.4-2.5 MiB at 48 kHz on
  32 rows (Kirchhoff to Mindlin) and 4.3 MiB at M10's bare bound; with per-string ports, on
  the Kirchhoff count, 9.0 MiB on the bare stand-in and 9.1-9.2 MiB with the bridge's table
  (`full-board/finish/out/derived.txt` 3.), 19.9 MiB (Mindlin), 15.3-26.1 MiB with the
  in-plane modes, 38.8 MiB at M10's bare bound and 45.1 MiB with its in-plane modes,
  14.2-67.4 MiB at 702 rows; the port weights are 65-91% of it (roadmap 8.6; `i1_scenes.txt`
  §5). Each participant holds its share, about a quarter at 4 participants. One cluster's L2
  is 16 MiB.
  Streamed partitions: 0.09-0.14 GB per stereo pair and lid state at 40 inputs, 1.1-2.4 GB at
  468-702 (`h1_ports.txt` §5-6).
- *M3 builds:* the arena sized at plan compile for the per-participant buffers and the
  board's tables, as DESIGN.md L541 already requires; each participant's share reported per
  scene at A8, which feeds 5.5's choice of the participant count.
- *Kept possible:* the streamed output partitions (M10), allocated at plan compile like the
  rest. What L537 becomes is ADR-0004's question (section 8).

**8. Kernels in the SIMD layer's plan.**

- *What:* an in-house real FFT with a fixed operation order per build under `bdsm::fmadd`'s
  fusing rule; shifted dot products and correlations over contiguous mode arrays; double
  accumulation available per bank.
- *Size:* FFTs of 64-512 points for the longitudinal model's condensed term, 256-16,384 for
  the convolution.
- *DESIGN.md L283:* "No FFT or lookahead anywhere in the audio path". The roadmap's
  proposed exception covers only the one-way output stage, from M10b (its Q3(b)). The
  condensed term's FFT would run inside the cluster's per-sample step, so it needs an
  exception of its own, a question for the ADR that designs that term (the nonlinear-core
  ADR); the correlations and shifted dot products are direct sums and need none.
- *M3 builds:* the layer (6.2) with the board's kernels, able to accumulate a bank in double
  (the mics' chains are double today, 4.9). With the audio path in double, your decision of
  2026-12-07 (2.1), every bank accumulates in double in the default build. Moving a bank's
  sums to double accumulation in a float build (the non-default float configuration, or a
  target that keeps float: the embedded build's precision is a per-target choice, 2.1)
  changes their rounding there: a Level-1 change that passes the gate (2.1).
- *Kept possible:* the FFT and the correlation kernels (M8, M10). Whether the longitudinal
  modes' near-cancellation needs double accumulation in float builds, open in the roadmap
  (8.6), now concerns only those float builds.

**9. Audits.**

- *What:* radiated energy booked apart from dissipation (the wet modes' radiation terms, the
  radiation ports' dashpots, fitted impedances' losses, the strings' own radiation damping);
  $V_\text{nl}$ in each nonlinear string's energy; the output convolution outside the
  cluster's audit, checked against the radiated power by a free-field test; and a morph's
  parametric work at a fixed state (the work of each table or weight change, with the state
  held as the roadmap's Q16(b) decides, pending: displacement and momentum, its
  recommendation, or displacement and velocity) and its projection's truncation, booked apart,
  so that T3's balance holds across morphs (roadmap 8.7 and 7.4). The term, its place and its
  fold order below are the same under either convention, so answering Q12 does not answer
  Q16(b). The morph's work extends the parametric work the
  cluster audit already books for host updates (`ClusterAudit::parametric_work`, ADR-0002
  step A2).
- *M3 builds:* 7.1's audits folded on one thread in plan order. 2.2's audited row is written
  down with the places where the new terms will enter: radiated energy as a term of its own
  beside each bank's dissipation; $V_\text{nl}$ inside each string's energy; and a morph's
  parametric work and its projection's truncation as two terms of their own beside the host
  updates' parametric work, which a tick's step books first, before its sample, in string
  order (`ClusterAudit::parametric_work`), a morph's terms folded there in the plan order of
  the changes that land at that tick.
- *Kept possible:* those terms (the air ADR, M4, M8; a morph's from M4, with the output-path
  ADR's Tier B morph).

**10. Sleep.**

- *What:* the output stage sleeps by its own rule, since its convolution's delay lines ring
  2-3 s after the body sleeps; nonlinear terms join an active set whose gate ($V_\text{nl}$
  below $10^{-9}$ of the string's energy) keeps the audit exact. (Amended by ADR-0006,
  2026-12-23: for the force of stretching the gate is the string's energy, $10^{-4}\,T_0^2/c$,
  and the little energy that changes hands is booked; its 2.8.)
- *M3 builds:* A4's sleep per row on the row owner (4.7); 5.5's per-block prediction counts
  active items, so later active sets plug into it.
- *Kept possible:* the output stage's sleep (M10), the nonlinear active sets (M4-M8).

**11. Per-string internal rates.**

- *What:* ADR-0002 §6's multirate interface generalized to per-string internal rates, as an
  option for loud nonlinear strings whose 8-16 kHz band does not converge at 48 kHz.
- *M3 builds:* A6's sub-stepped keys (4.6): runs as items, a synchronization and a host
  re-solve per pass, with the physical dampers its integration adds on the damped ones.
- *Kept possible:* other strings' internal rates (M8), in the same form.

**12. Scaling beyond one 4-core cluster.**

- *What:* more than one cluster kept possible and measured, though synchronizing across
  clusters costs about 3 times as much as within one (3.7).
- *Size:* with the full board on 32 rows at 4 participants, M3's ff-chord contact samples
  need 126-146% of the period with L0 and 104-127% with A or B on the Kirchhoff count
  (130-150% and 108-130% during a pedal release), and 183-203% and 131-154% with Mindlin's
  (`g4_costs.txt` §3). With per-string ports, on the Kirchhoff count, the typical scene needs
  5.9-6.1 periods with L0 (an estimate: its board at up to twice A's time) and 2.9-3.5 with
  the Level-1 forms, the ff chord's contact samples 6.5-6.7 and 3.5-4.1; on Mindlin's count
  (the cost study's 8,700-mode proxy scaled to the coupled 9,264 modes, as ADR-0004 6.6 does)
  16.3-16.5 and 7.8-10.4 in the typical scene, 16.9-17.1 and 8.4-11.0 in the ff chord's
  contact samples. With ADR-0004's other pending proposals as well (the residual
  compliance, the glue line's in-plane modes), over every configuration from the typical
  scene to the ff chord's contact samples, 5.9-23.6 periods with L0 and 2.9-15.3 with the
  Level-1 forms (roadmap 8.8; `artifacts/physics-roadmap/fix-r4/i1_scenes.txt` §1). The
  accurate M10 piano (the FEM body with its membrane's in-plane modes and its residual
  flexibility, per-string ports, the held strings' nonlinear work) needs up to about
  24.5-64.5 periods in typical playing with L0 and 12.8-42.0 with the Level-1 forms (9.8-34.8
  with the Level-1 forms on the bending modes alone, without the residual; `i1_scenes.txt`
  §3). The per-string board alone ran fastest at 8 participants, across both clusters: L0 up
  to about 76 µs (an estimate), B' 29.7, O 35.0 and A 37.9 µs
  (`full-board/bridge/cost/out/tables.txt`; `full-board/adr0004/out/derived_adr0004.txt` 1.).
- *M3 builds:* nothing that assumes one cluster or 4 participants: the participant count
  comes from the front end (5.5), LPT works for any count, claim words and counters are
  padded to 128 bytes. P1 and P4 measure 5-8 participants with the full board on a quiet
  machine.
- *Kept possible:* more than one cluster by default (the plugin in M11; bdsmrender may use it
  before, 5.7). **Amended 2026-12-23:** ADR-0012's live board uses two.

**13. Offline.**

- *What:* bdsmrender runs the same plan and the same jobs on its non-real-time pool, with no
  real-time cap and the bits a live run would give: for HQ renders and, under open question
  22, for any part that does not fit in real time yet. So every job kind must also run with
  no real-time cap, tick work that takes longer than its tick included. GPU wave solvers stay
  outside the core, as reference tools.
- *M3 builds:* bdsmrender's pool with the same jobs and no deadline (5.7, P6); the plugin's
  offline bounce on the same jobs.
- *Kept possible:* tick work that overruns its tick, built with the first job kind that needs
  it (per-string ports, if approved).

### 15.4 What Q12 changes in this ADR (accepted 2026-12-07)

- 5.2: beyond the units M3 builds whatever the answer (rows, the board's mode-range and
  port-range units with L0's second completion count, A6's runs, the trailing output units and
  the idle contacts' tail blocks; 4.4 item 3, 4.6, 4.9), the units are plan-defined items of
  any kind, strings and a string's mode ranges and folds included, each declaring the rows it
  reads and writes, and a sample may hold any number of phases, each closed by a completion
  count; the board's split thereby becomes a large-bank job any bank can use (requirement 1).
  The claim word, the generation tag and the rule that nobody waits for a participant stay as
  they are. Also M3 work whatever the answer, so not listed here: LPT on measured costs
  (4.2), bdsmrender's pool with no real-time cap (5.7, P6), the arena sized at plan compile
  (DESIGN.md L541) and each participant's share reported per scene (section 8).
- 5.2: the job descriptor carries a kind. The per-sample step is the kind built in M3.
  Multi-tick and multi-block units are reserved with requirement 6's unclaimed protocol, in
  which the audio thread never waits for a worker and redoes at most what is due at its
  tick or block; tick-scoped jobs, whose result is needed at their own tick, are reserved
  with 5.2's claimed units and its stall rule.
- 4.2 and the notation: $H$ from the plan; masks and per-row arrays sized by it.
- 4.6: the pass loop is general (requirement 5).
- 4.8: at large $H$ the tick's host updates split by rows (Level 0), longer than their tick
  only offline. (With Q12 accepted, this ADR makes this change and the notation's itself;
  ADR-0004 1.5's route for an "amend later" answer no longer applies; 1.4, last row.)
- 2.2 and 7.1: the audited fold order written with the places of the terms to come (4.3's
  schedule note of 2026-12-21, item (d); its item (e) puts a string's mode ranges in P3).
- 7.4: "Items and phases", which M3 runs whatever the answer over M3's kinds, also runs
  strings and a string's mode ranges as units, and jobs of more than one kind, from the start;
  T21 and the mutants cover them too.
- DESIGN.md L546 (9.4): the clause on one string's mode ranges, applied at acceptance with the
  clause on large banks.

What it costs in M3: design and test work in P1-P3. It adds no per-sample synchronization
beyond what M3's scenes need (the full board's L0 brings its own completion count either
way). Whether general items cost time against a row-only form is measured in P3 on M3's
scenes; if they do, the faster form is kept for M3's kinds without changing the protocol, a
performance choice at Level 0.

---

## Appendix: evidence by section

All paths are relative to `artifacts/m3-parallel/`, except those that start with
`artifacts/`, which are relative to the repository root. C++ probes and prototypes were built
with Apple clang 21 (`-O3 -DNDEBUG -ffp-contract=off`) against exported trees of the commits
named in the header, the RealtimeSanitizer and ThreadSanitizer builds with Homebrew clang
23.1.6; Python ran as `uv run python` or `python3`. The 2026-12-07 update ran nothing: its
numbers are quoted from the files of the full board's row and section 15's, which ADR-0004's
evidence and the roadmap's appendix describe; the joint review's rounds, the acceptance and
its two checks ran nothing either (their rows below, the checks' last).

| Section | Files |
| --- | --- |
| 2.1, 2.2, 2.4 | `threads/out/identity_*_strong.txt`, `fpcr_check.txt`; `math/outputs/H_check*`, `ENV.txt`; `host/data/bitid_test_run2.txt`, `host/src/executor_proto/`; `review-correctness/out/`; `apply-review/out/level1.txt`, `s3contact.txt`, `s3scene.txt`, `s2ext.txt`, `p2skip.txt` |
| 3.2-3.5 | `profile/INDEX.txt`, `phase_table.txt`, `phase_runs_clean.json`, `amdahl_final.txt`, `balance_typical.txt`, `rows_typical.txt`, `profiles/`, `bench_rounds1/summary.txt`, `bench_control_rate.txt`, `block_runs.txt`, `scaling_runs*.txt`, `harness/`, `scripts/`; `apply-review/out/estimates.txt`, `src/estimates.py`; A6: `m3/substep`'s PROGRESS.md at 2401d3d (6766919's `BM_TopChordFF` table; the merge size from `git diff --shortstat 2400ccf m3/substep`); the typical scene's board: `bench/bench_dampers.cpp` at `milestone/m3` |
| 3.6 | `threads/src/cluster_step_par.diff`, `cluster_par2_block.hpp`, `threads/out/tput_v2_table.txt`, `parts_balance.txt`, `size_scaling_table.txt`, `profile_2.txt`; `math/proto/par_proto.cpp`, `math/outputs/H_time_*`; `review-correctness/src/`, `out/s2emu_sweep*.txt`; `apply-review/out/s2emu_detuned.txt`, `s2ext.txt`; `review-rt/tsan/` |
| 3.7, 5 | `threads/out/latency_matrix_table.txt`, `latency_long_block.txt`, `block_table.txt`, `block_timed_table.txt`, `wake_cost.txt`, `failsafe_T2_rtwg.txt`, `block_priority_B1024.txt`, `oversub_table.txt`, `rtsan_*.txt`, `disasm_calls.txt`, `threads/MACHINE.txt`; `math/outputs/H_sync*.txt`; `host/data/summary_all.txt`, `ecore_runs.txt`, `gang_compare_summary.txt`, `jobs_per_block_summary.txt`, `falseshare.txt`, `rtsan_probe_results.txt`, `juce_evidence.txt`, `sdk_live_env_evidence.txt`, `sources.txt`, `host/src/`; `review-rt/README.txt`, `rtsan_clang23_macos_interceptors.txt`; `apply-review/out/split_interval.txt`, `src/threads/` |
| 4.1-4.10 | `math/outputs/contact_bench.out`, `contact_schur.out`, `multisample.out`, `balance.out`, `H_pipe.txt`; `math/proto/contact_bench.cpp`, `contact_schur.py`, `multisample.py`, `balance.py`, `contact_data.txt`; `apply-review/out/p2keep.txt`, `p2skip.txt`, `s2ext.txt` |
| 6 | `simd/MANIFEST.txt`, `simd/results/` (`LOADS.txt`, `peak.txt`, `seg_bench_*`, `across_*`, `aosoa_*`, `board_*`, `radiate_r1.txt`, `perstring_r2.txt`, `padding.txt`, `ref1/`, `neonab1/`), `simd/prototypes/`, `simd/asm/`, `simd/x86/`, `simd/libs/`, `simd/profile/sample_typical.txt`; `apply-review/out/padding_rows.txt`, `across_rows.txt`, `level1.txt` |
| 1.2, 3, 4.3, 4.4, 4.9, 6.7, 8, 10, 11 (the full board, ADR-0004) | `full-board/study/out/modes_summary.json`, `study/out/cost/engine_48000.txt`, `prof_48000.txt`; `full-board/revise/out/cost_main_48000.txt`, `cost_stream_48000.txt`, `cost_mindlin_48000_9265.txt`, `radiate.txt`, `radiate_r2.txt`, `closed_key_48000.txt`, `closed_wired_48000.txt`; `full-board/bridge/cost/out/tables.txt`, `scenes.txt`, `ticks.txt`, `memory.txt`; `full-board/fix2/out/derived2.txt`; `full-board/finish/out/derived.txt`; `full-board/check4/FINAL_CHECK.json`; `full-board/adr0004/out/derived_adr0004.txt` (L0 at 468 rows and its scenes); `artifacts/physics-roadmap/fix-r2/g4_costs.txt` (3.5's model with the full board); `artifacts/physics-roadmap/fix-r4/i1_scenes.txt` (the per-string scenes with L0, the residual, Mindlin's scaled count and the in-plane modes); `artifacts/physics-roadmap/review-adversarial-r4/r4_checks.txt` |
| 15 | `artifacts/physics-roadmap/physics-roadmap.md` (revision 12: 8.1-8.9, and section 13 for what revisions 5-12 changed; revision 11 is `physics-roadmap_v11.md`, revision 10 `physics-roadmap_v10.md`, revision 9 `physics-roadmap_v9.md`, revision 8 `physics-roadmap_v8.md`, revision 7 `physics-roadmap_pre-r4.md`, revision 6 `physics-roadmap_v6.md`, revision 5 `physics-roadmap_v5.md`); `joint-r3/jr3_numbers.txt` §2 (requirement 6's `radiate` at Mindlin's counts); `artifacts/physics-roadmap/fix-r1/f5_costs.txt` §3 (a loud bass string's cost in the full and low-k models); `full-board/finish/out/derived.txt` 3. (the working set on the bare stand-in and the bridge's tables); `artifacts/physics-roadmap/fix-r4/i1_scenes.txt` (§1 the per-string M3 scenes, §3 M10, §5 working sets); `artifacts/physics-roadmap/fix-r3/h1_ports.txt`, `h2_string_work.txt`, `h4_lid_projection.txt`; `artifacts/physics-roadmap/fix-r2/g4_costs.txt`; `artifacts/physics-roadmap/fix-r1/f4_output_path.txt`; `artifacts/physics-roadmap/review-adversarial-r4/FINAL_CHECK.json`, `r4_checks.txt` (S7, the landing windows); `full-board/adr0004/out/derived_adr0004.txt`; `full-board/fix2/out/derived2.txt`; `full-board/study/out/cost/prof_48000.txt`; `full-board/bridge/cost/out/tables.txt`, `ticks.txt`, `raw/checks/host_bit_identity.txt`, `raw/checks/thread_invariance.txt`; DESIGN.md L283 at bd14aaf |
| The joint review's third round (2.1, 3, 3.4, 4.6, 4.9, 6.7, 7.3, 8, 11, 13, 14) | `artifacts/m3-parallel/JOINT_REVIEW_R3.json` (the review); `joint-r3/INDEX.txt`, `jr3_numbers.py`, `jr3_numbers.txt` (§2 `radiate` at Mindlin's counts; §3 the board kernel's traffic against one cluster's L2); `apply-review/out/level1.txt`, `s3contact.txt` (2.1's table, each value's scene); `core/include/bdsm/junctions/contact.hpp` at bd14aaf (`elastic()`: the series switch at $10^{-4}$ of the mean compression, its $O((h/m)^4)$ truncation, `std::pow`; the Newton's log step, `std::log` and `std::exp`); `artifacts/precision/precision-report.md` (1, 2.3, 3, 4 and 5: the precision study and what double would change), `artifacts/precision/FINAL_CHECK.json` (issues 1 and 2), `artifacts/precision/check2/out/l2bw.txt` (one cluster's L2: 262-272 GB/s to 4 participants), `check2/out/board/board_tables.txt` (A in float and double); `full-board/finish/out/derived.txt` 3. and 8., `full-board/bridge/cost/out/memory.txt`, `tables.txt`; `m3/substep`'s PROGRESS.md at 2401d3d (A6's open item 3, dampers on sub-stepped keys) and PROGRESS.md at bd14aaf (your decision of 2026-12-06, physical dampers on every damped key) |
| The joint review's fourth round (header, 1.2, 2.1, 3, 3.4, 6.7, 8, 10, 11, 13, 14, 15) | `artifacts/m3-parallel/JOINT_REVIEW_R4.json` (the review); `artifacts/physics-roadmap/physics-roadmap_v8.md` against `physics-roadmap_v9.md` (in section 8 revision 9 changed only 8.5, 8.7 and 8.9 item 9) and `physics-roadmap_v10.md` (revision 10, which leaves 8.1-8.5, 8.7, 8.8 and 8.9 as revision 9 has them); `artifacts/precision/cost/profile/out/estimates_fd.txt` and `estimates_fd_doublex.txt` (the chord after P2 on the workgroup, no-workgroup and calibrated sets), `artifacts/precision/cost/board/out/memory_fd.txt` (the per-sample working set in float and double, per string 16.04 MiB on the bare stand-in and 16.45 with the bridge's table, both marked over one cluster's L2), `artifacts/precision/fix1/out/board/board_tables.txt` (A in double on 4 and 8 participants, by sub-block sizing, with and without the string-like stream); `m3/substep`'s PROGRESS.md at 2401d3d (the three options' table: runs per contact step in float and in double); `core/include/bdsm/junctions/cluster.hpp` at bd14aaf (`ClusterAudit::parametric_work`, booked by a tick's commit in string order) |
| The fourth round's fixes, checked again (header, 1.2, 3, 6.7, 8, 10, 13, 14, 15) | `artifacts/physics-roadmap/physics-roadmap_v11.md` (revision 11) against `physics-roadmap_v10.md` (revision 10: in 8.9 revision 11 changes only requirement 7's unit and its introduction's citation; 8.7 and 7.4 give the morph's convention as Q16(b)'s, pending); `full-board/bridge/cost/out/memory.txt` and `full-board/finish/out/derived.txt` 3. ("MB = 2^20 bytes") and 8. (the weights, decimal); `artifacts/precision/cost/board/out/memory_fd.txt` ("MB = 2^20 bytes"; per string at 48 kHz the double board 12.88 MiB bare and 13.29 MiB with bound A's table, the host matrix 1.67 MiB, with the strings 16.04 and 16.45 MiB); `artifacts/precision/fix1/out/board/board_tables.txt` ("6335 KiB = 6.5 MB", "12670 KiB = 13.0 MB"); `sysctl hw.perflevel0.l2cachesize` (16,777,216 bytes) |
| The fourth round's fixes, checked a third time (header, 3.1, 6.1, 6.7, 8, 10, 13 (Q12), 14, 15) | `simd/results/padding.txt` (19,584 slots padded to 8; "765 KB" per sample = 783,360 bytes = 765 KiB); `full-board/bridge/cost/py/memory.py` and `artifacts/precision/cost/board/src/memory_fd.py` (the strings counted as 765 × 1,024 bytes); `sysctl hw.perflevel0.l1dcachesize` (131,072 bytes); `joint-r3/jr3_numbers.txt` §3 (184 bytes per mode at 32 rows: 154 KiB per participant at 3,433 modes and 4 participants); ADR-0004 3's table (439 KB of float weights at 32 ports and 3,433 modes: about 107 KiB per participant at 4); the roadmap's 8.9 in `artifacts/physics-roadmap/physics-roadmap_v6.md` (citing d53ed75), `physics-roadmap_pre-r4.md` (0d77ff0), `physics-roadmap_v8.md`, `physics-roadmap_v9.md` and `physics-roadmap_v10.md` (adc4f93), `physics-roadmap_v11.md` (999a7db) and `physics-roadmap.md` (revision 12: this revision), each diffed against the one before |
| The acceptance (header, 1.2, 1.3, 1.4, 2.1, 3, 3.4, 6.1-6.4, 6.7, 8, 9.1, 9.4, 10, risk 20, 13, 14, 15.2, 15.3 item 8, 15.4) | `artifacts/precision/precision-report.md` (1 and 2.3: the factors of section 3; 4, items 1, 2 and 5: the whole path in double, the kernels written for double, A6 in double; 5: what a double decision changes, the three-port kernel's 40 vector FP instructions per 4 modes and 1523 KiB per sample, strings across lanes not measured in double, each share about 382 KiB at 4 participants, and L523's tables); PROGRESS.md open question 23 at fbf823b (your decision, "the whole path in double", and the DESIGN.md lines it names); CLAUDE.md at fbf823b (the precision rule L724 copies); DESIGN.md at fbf823b, the same as at bd14aaf (every line 9.4 amends, checked before it was changed) |
| The acceptance checked (header, 1.2, 1.4, 2.1, 3, 6.2, 9.1, 9.4, risk 20, 13, 14) | This ADR at 6d17f32, the text you accepted (9.1's P5 on "G3, alongside P3-P4"; no rows for L77, L523, L543, L633 or L724), against 2cdbcc4; DESIGN.md at fbf823b and at 2cdbcc4 (L523, L542); `artifacts/precision/precision-report.md` (4, item 2: "Write the kernels for double from the start"; 5: L523 is about stored inputs, not the audio path); PROGRESS.md open question 23 at fbf823b (the switch); `core/include/bdsm/config.hpp` and the top-level `CMakeLists.txt` at 2cdbcc4 (`sample_t` float unless `BDSM_DOUBLE`, which is off by default); `m3/double` at 6ded160 (d79230c and 41713ad: the switch, with double the default and `BDSM_FLOAT` selecting the float configuration); a search of `core/`, `bindings/`, `tools/`, `tests/`, `bench/`, `scripts/` and `plugin/` for `.bdsmt` (no code reads or writes it) |
| The acceptance checked again (header, 1.4, 2.1, 6.2, 9.1, 9.4, risk 20, 13, 14, 15.2 row 8, 15.3 item 8) | This ADR at 6d17f32 (2.1 and risk 20: the float rows apply only to a target that keeps float, the embedded build's precision a per-target choice; added by the fix of the fourth round's issue 13, b3db5ee) against 2cdbcc4 and 02493d1; `artifacts/precision/precision-report.md` 6 (the Cortex-M7 build not measured; its preset names a double-precision FPU; "The core is a template, so the embedded build could keep float; that is a per-target choice"); `cmake/toolchains/arm-none-eabi-cortex-m7.cmake` (`-mfpu=fpv5-d16`); `tests/embedded/firmware_smoke.cpp` at fbf823b and on `m3/double` at 0c49039 (`bdsm::StringKey<float>`); `m3/double`'s PROGRESS.md at 0c49039 ("What is left": the embedded target's precision "a per-target choice that the study left open (its section 6), not decided here"); DESIGN.md at 02493d1 (L77 and L633 with no embedded exception; L551-552, the embedded build and its target); PROGRESS.md open question 17 (the M7 to be measured on hardware) and open question 23 at fbf823b |
