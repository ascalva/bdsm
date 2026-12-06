# ADR-0003: Parallel engine: multi-core and SIMD from the math up (M3)

- Status: proposed on 2026-12-06. Nothing here is built. Section 13 lists what needs your
  answer; approving the ADR accepts everything else.
- Date: 2026-12-06
- Scope: what "exact" means for results across thread counts and SIMD paths; the measured
  starting point and serial fraction; the exact parallel formulation of the per-sample loop
  (partition, synchronization, fixed-order reductions, the contact Newton, sub-stepping,
  sleep); the threading model (who owns the threads, real-time scheduling per platform,
  parking between blocks, the core's executor interface, the serial embedded and offline
  paths); SIMD (the in-house layer, its floating-point and bit-identity rules); energy
  audits, RealtimeSanitizer, tests and benchmarks; the budgets; the M3 plan and DESIGN.md's
  text.
- Why: your request of 2026-12-06, "we may need to bring in the multi core and simd work to
  help, to start optimizing and parallelizing the work from the ground up, from the math and
  engine up", under your standing rule of the same day: physical models whatever they cost,
  accuracy and flexibility first, no idealized assumptions, and the effort goes into making
  the accurate model fast. DESIGN.md puts "SIMD backends, threading" in M11 (L598) and says
  "the piano runs single-threaded, because its coupling is per sample" (L546). You agreed to
  pause ADR-0002's steps A4 and A5 until this ADR settles the parallel foundation.
- Source of truth: docs/DESIGN.md ("Numerical core contract", "Performance budget and
  real-time rules", "Testing and acceptance criteria", "Milestones"), ADR-0001 and ADR-0002
  as accepted.
- Base: branch `adr/0003` from `milestone/m3` at 0bbec57. The measurements used 0bbec57,
  `m3/dampers-cost` at 67c6fc9, and their merge. During the work `milestone/m3` moved to
  d86da9d (cb5d1b6 merged `m3/dampers-cost`); its `core/` and `bench/` are byte-identical to
  the merged tree, so "today" below means d86da9d.
- Evidence: five studies, in `artifacts/m3-parallel/` (gitignored, so local to the machine
  that ran them), cited by subfolder: `profile/` (where the time goes, the serial fraction,
  Amdahl), `threads/` (a parallel prototype of today's cluster step, synchronization and
  macOS scheduling), `math/` (the exact parallel formulation, a second prototype, contacts,
  multi-sample forms), `simd/` (the kernels against the machine's limits, data layouts,
  libraries, x86) and `host/` (threads in hosts and plug-ins on macOS, Windows and Linux, and
  an executor prototype). Every number is measured (where and how is stated), derived in the
  text, or labelled an estimate. No prototype changed `milestone/m3`: each ran in a scratch
  copy.
- Machine: the M2 Pro of PROGRESS.md: 8 performance cores in two clusters of 4 (cpu4-7 and
  cpu8-11, 16 MB of L2 per cluster), 4 efficiency cores (cpu0-3), 128-byte cache lines,
  macOS 27.0.1, Apple clang 21, `-O3 -DNDEBUG -ffp-contract=off`. At 48 kHz a sample is
  20.83 µs ("a core"), a 128-sample block 2.667 ms.
- **Load.** Other agents built and benchmarked on the machine throughout (1-minute load from
  about 3 to 35, with spikes above 100). Single-thread phase numbers use runs at load 8 or
  below. Every multi-thread number (barriers, wakes, scaling, tails) was taken at load
  2.6-35 and needs a quiet machine to confirm; section 11 lists them. Ratios from
  interleaved rounds are more robust than absolute times. Bit-identity results do not depend
  on load.

Nothing here changes the port or junction contract, the mode discretization or a contact
law. Two options would change how ADR-0001 computes a quantity without changing its
equations (Q7, Q10); they are questions, as CLAUDE.md asks.

Notation: ADR-0001's and ADR-0002's. $H = 32$ host rows (16 segments × 2 axes). A **row** is
one host port; its **owner** is the thread that computes its strings in a sample. A
**participant** is a thread running a job, the audio thread included; $P$ is their number
(the studies' "T"). **Level 0** and **Level 1** are defined in 2.1. "Qn" is question n of
section 13.

---

## 1. Context and summary

### 1.1 What the request means here

- **When.** The parallel and SIMD foundation is built in M3, before the 88-key builder
  (A5), not retrofitted at M11 onto a finished piano. Section 3 says why: today's typical
  scene alone fills 106-108% of a core, and an ff chord with every hammer in the solver's
  loops reaches 848% in its worst block.
- **From the math up.** The parallel structure comes from the equations. Per sample, the
  cluster is an arrowhead system: each string touches the rest of the instrument only
  through its host row, and ADR-0001 3.4's elimination is already the Schur complement onto
  those 32 rows (4.1). The work is split along that structure, not along today's loops.
- **The accurate model, fast.** No approximation and no change of physics: no unit delay
  inside a cluster (DESIGN.md L70, L146), no iteration where today's solve is direct, no
  reduced precision. Parallel results equal serial ones bit for bit (section 2).

### 1.2 Summary

- **Where the time goes (measured).** In today's typical scene (468 strings, 18 300 string
  modes, 308 dashpots engaged) 89% of the step is independent per string; the serial 11% is
  the board (2.1 µs), the 32-row host solve (0.28 µs) and small loops (3.2).
- **What the full piano adds (measured on a proxy).** Idle hammers, contacts and solver ports
  cost 9.8 µs per sample, all in serial loops, so no thread count gets past 2.4×. In an ff
  chord the contact solve costs 135 µs per contact sample with all 234 contacts in its
  loops, against 9.2 µs over the 23 live ones, with the same Newton path (3.4). Removing that
  work is exact, helps every thread count including one, and comes first.
- **Threads (measured on prototypes).** Partitioning the strings by host row, with each row's
  sums kept whole in string order, gives results bit-identical to today's serial step for
  every thread count and every row-to-thread assignment; three studies verified it
  independently, with different partitions (3.6). A prototype of today's step
  ran the typical scene in 9.0-9.2 µs per sample at 4 threads instead of 22.1-22.5 µs
  (2.45-2.50×, 43-44% of the period), with no deadline miss over 1500 blocks; one thread
  missed every block.
- **Threads buy headroom against the block deadline, not CPU.** At 4 threads the machine
  spends about 1.8 cores (spinning included) to do 1.06 cores of work. DESIGN.md's budgets,
  written as shares of one core, need a second number (section 8).
- **The machine sets the thread count.** Synchronizing within one 4-core cluster costs
  0.1-0.15 µs per fork-join with the fastest implementation measured, across clusters about
  3× more, so 5-8 threads were slower than 4 on this scene. macOS demotes a real-time thread
  that has not blocked for about 1 s, so workers spin within a block and park between
  blocks, which costs one wake system call per block (3.7, 5.3).
- **SIMD (measured on the kernels alone).** The string kernels are bound by L2 bandwidth, not
  arithmetic. Explicit intrinsics alone gain at most 5%; data layout gains 17%
  bit-identically and 31-34% with a one-time change of summation order (section 6). A thin
  in-house layer, no dependency.
- **Proposal.** Serial path first (exact); then a row-partitioned parallel step that is
  bit-identical to the serial step at every thread count; SIMD layout work in parallel with
  it; the thread pools in the plugin (real-time) and in pmrender and pmcore, never in the
  core. The core stays dependency-free and single-threaded on the Cortex-M7. Section 10
  gives what to expect; most of it is estimated and the deciding numbers need a quiet
  machine.

### 1.3 Proposals at a glance

| # | Proposal | Level | Section | Question |
| --- | --- | --- | --- | --- |
| 1 | The exactness standard: Level 0 for every schedule; Level 1 only with your approval, and then in the serial step too | — | 2 | Q1 |
| 2 | Serial path first: active lists for hammers at rest, contacts that cannot close and ports nobody reads; contact loops over the live set | 0 | 4.4 | Q2 |
| 3 | Rows as the unit of parallel work; strings ordered by row; rows assigned by longest-processing-time (LPT) at prepare and re-assignable at any tick | 0 | 4.2 | — |
| 4 | Schedule S1 (three joins per sample) built first, then S2 (one barrier and two point-to-point events); the faster is kept | 0 | 4.3 | — |
| 5 | The board's apply overlapped with the strings' modal passes; the output path trailing within the block | 0 | 4.3, 4.9 | — |
| 6 | Contacts: one joint Newton over all active contacts (ADR-0002 Q11 kept) on one participant, its loops over the live set | 0 | 4.5 | — |
| 7 | An executor interface and a serial executor in the core; thread pools in the front ends | 0 | 5.1-5.7 | Q5, Q6 |
| 8 | One wake system call per block on the audio thread | — | 5.8 | Q3 |
| 9 | An in-house SIMD layer (scalar, NEON, AVX2) and the bit-identical layout changes | 0 | 6.2-6.3 | — |
| 10 | The row identity for the board's load (schedule S3) | 1 | 4.3 | Q7 |
| 11 | Strings across SIMD lanes; the radiation sums in eight partial sums | 1 | 6.4, 6.5 | Q8 |
| 12 | The x86 instruction-set floor and the fusing rule | — | 6.6 | Q9 |
| 13 | A bordered linear step inside the joint Newton | 1 | 4.5 | Q10 |
| 14 | Budgets as a deadline share plus a CPU total | — | 8 | Q4 |
| 15 | The M3 order of work and DESIGN.md's text | — | 9 | Q2 |

### 1.4 What this ADR amends, if approved

| Text | Amendment | Section |
| --- | --- | --- |
| DESIGN.md L546 | The piano's cluster may run its per-sample step on several threads, partitioned by host rows, with no delay and bit-identical results | 9.4, Q2 |
| DESIGN.md L541, L542; CLAUDE.md "Audio path" | One wake of parked workers per block, from one reviewed function, as the only system call | 5.8, Q3 |
| DESIGN.md L525, L545 | Determinism for any thread count; flush-to-zero on every thread that runs audio work | 9.4 |
| DESIGN.md L544 | The SIMD layer in M3, compile-time backends, pm::fmadd's fusing rule | 6.2, 9.4 |
| DESIGN.md L529-537 | Budgets as a deadline share and a CPU total, values from step A8 | 8, Q4 |
| DESIGN.md L564 (T5), new T21, L590 (M3), L598 (M11), L642 (CI) | Workers in T5; a thread-count invariance test; M3's scope and definition of done; M11's remainder; a ThreadSanitizer job | 7, 9.4 |
| ADR-0001 §6, §7 | The same schedule on 1 to P participants; audited sums folded in plan string order | 4.3, 7.1 |
| ADR-0001 3.4 (only if Q7) | The board's row efforts from the row identity; the attachment balances to rounding, not by construction | 4.3, Q7 |
| ADR-0001 5.4 (only if Q10) | A bordered linear step inside the same joint Newton; its rules unchanged | 4.5, Q10 |
| ADR-0002 2 (item 4), 3.9 | The active lists for contacts, ports and hammers move from A4 to a step before it | 4.4, 9.1 |
| ADR-0002 7, 9.6, 9.7 | New benchmarks; T19 in the new budget form; multicore items in the Live checklist | 7.5, 8, 9.2 |
| ADR-0002 8.4 | The order of work | 9.1 |

---

## 2. What "exact" means

### 2.1 Three classes of change

**Level 0: bit-identical.** For a fixed plan, every output sample, every state variable and
every double-precision intermediate of the step ($R_{0,H}$, the host rows' efforts, $\Delta$,
the solver-port efforts, the contact forces) is bit-identical for any number of
participants (1 included), any assignment of work to them (including one that changes at
every control tick), any block size and any timing, and equal to today's serial step
(`Cluster::step<false>`) on the same platform and compiler. Every schedule of section 4 and
every SIMD change of 6.3 is Level 0. The thread count never selects an arithmetic path.

**Level 1: a one-time change of rounding.** The same equations evaluated in another order: a
re-associated sum, a block elimination instead of a dense one. Results then differ from
today's at rounding level (measured per option in 4.3, 4.5 and 6.4-6.5). A Level-1 change is
made in the serial step as well, so serial and parallel stay bit-identical to each other at
every thread count and the Cortex-M7 build keeps computing what the desktop computes. The
golden digests are re-baselined once, in a commit that gives the before and after numbers.
Each needs your approval (Q7, Q8, Q10). It is not an approximation: the equations, the
model and its parameters are unchanged, and the energy audits still hold to T3's $10^{-9}$.

**Excluded.**

- Anything that lets a result depend on the thread count or on timing: per-thread partial
  sums whose number depends on the thread count, floating-point atomics, reductions in
  arrival order, reductions over dynamically sized chunks.
- Anything that changes the physics or adds a delay: lagged or block-delayed coupling inside
  a cluster, iteration to a tolerance where today's solve is direct (waveform relaxation,
  Jacobi or Gauss-Seidel across strings, Parareal, asynchronous relaxation), reduced
  precision, fast-math, truncated or reduced-order models.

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
| audited sums (dissipation, external and gross work) | the strings in string order, then the banks |

A schedule is Level 0 when each of these reductions runs as one chain in its source order,
in practice whole on one thread. Items may be computed by any thread. Two consecutive phases
partitioned along different indices need a synchronization between them.

The consequence is the partition of 4.2: strings grouped by host row. A row's two string
reductions then live entirely in its owner, and nothing in the result depends on which
participant owns which row or on how many participants there are. Splitting one row's chain
across threads breaks it: a plan-fixed split into chunks combined in chunk order is still
independent of the thread count, but it re-associates the row's sum, so it is Level 1
(measured in double: up to $6.1\cdot10^{-16}$ of the scale for the board's end flows and
$5.4\cdot10^{-15}$ for the state on the wired scene; `math/` mode B).

### 2.3 What the thread count changes

Timing, and which core computes which row. Nothing else: not the plan, not the partition,
not an arithmetic path. Because results do not depend on the assignment, it may change
whenever it helps: at a control tick after sleep transitions, when a worker is late, or
mid-block when the engine drops to fewer threads (5.4).

### 2.4 Invariants the implementation keeps

Each is checked by a test of 7.4; the studies found each one by breaking it.

1. Per-string work is independent within a phase; cross-string sums exist only as the row
   chains of 2.2, in plan string order.
2. No per-thread partial sum whose count depends on the thread count, no floating-point
   atomic, no reduction in arrival order or over dynamic chunks. Negative control
   (`threads/`): summing the cut rows as per-part partials added in part order differed
   from serial in 120 of 132 runs (every partition with more than one part; $R_{0,H}$ off by
   up to $2.8\cdot10^{-17}$), while staying identical across thread counts for each
   partition. The host study's naive one-part-per-thread split differed for every thread
   count, by $2.6$-$5.7\cdot10^{-7}$ of the peak output (`host/data/bitid_test_run2.txt`).
3. Every worker runs with the audio thread's floating-point control state, copied at each
   job: FPCR.FZ on arm64, MXCSR FTZ and DAZ on x86, FPSCR.FZ on Cortex-M. `DenormalGuard`
   covers only the thread that creates it. Without the copy the state differed near the
   subnormal range (largest difference $2.2\cdot10^{-36}$, `threads/out/fpcr_check.txt`).
4. A shared per-sample buffer written in one phase and read in another is separated by a
   synchronization, or double-buffered by sample parity. The math study's row-identity
   prototype raced without it: errors up to $1.5\cdot10^{-2}$ of the scale at $P \ge 2$.
5. Every thread runs the same compiled kernels: one instruction-set level per build, no
   runtime dispatch.
6. Audited sums are folded on one thread in plan string order (7.1).
7. Tests hash the double intermediates, not only the float state. In the negative control
   of item 2 the float32 cast hid every double difference from the state for all 4800
   samples.

### 2.5 SIMD under the same standard

- Every kernel's lane order is written in the source (today's kernels fix 8 or 4 lanes and a
  pairwise combine), so scalar, NEON and AVX2 backends compute the same bits when their
  multiply-add follows `pm::fmadd`: fused exactly where `kFastFma<T>` holds
  (`core/include/pm/fp.hpp`).
- A change of lanes that keeps every summation order is Level 0 (6.3). One that changes an
  order is Level 1 (6.4, 6.5, Q8).
- A vectorized transcendental (the contact law's `pow`, Tier B's sin, cos and exp, DESIGN.md
  L465) must be the same function on every path, the scalar reference included. Replacing a
  library function by an in-house one is Level 1, and its accuracy is measured first.
- One instruction-set level per build, chosen at compile time. Runtime dispatch would make a
  render depend on the machine that ran it (Q9).

### 2.6 What stays as today

DESIGN.md L525: renders are bit-identical on the same platform and compiler. Across
platforms they differ where the fusing rule differs (`fp.hpp`): arm64 fuses float and
double; x86-64 fuses only when built for FMA and the headers say so (GCC and the macOS SDK
do, clang on Linux and MSVC do not); the Cortex-M7's single-precision FPU fuses float only.
Q9 asks whether to change that rule.

---

## 3. Starting point (measured)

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
  keys only (23 contacts, 54 ports).
- **ff chord**: the proxy's 8 held keys struck at velocity 127 every 2400 samples, their
  dampers lifted (23 live contacts, 157 contact samples per strike, 0 Newton failures).
  "Contact samples" are the samples with a live contact. **Chord, 23 contacts**: the same
  with only the struck keys' hammers in the cluster.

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

### 3.3 What is independent and what is serial

- **Independent across strings:** the free pass, the apply pass, the boundary advance and the
  row clearing: 20.02 of typical's 22.48 µs (89%) and 14.79 of wired's 17.62 µs (84%).
- **Cross-string reductions:** only the two per-row chains of 2.2 ($R_{0,H}$ in the free
  pass, the reactions on the board's rows in the apply pass), plus the audited sums.
- **Serial per sample:** the board's free and apply passes (2.1 µs; the apply needs every
  reaction), the host elimination (it needs every row's $R_{0,H}$), the solver-port loops, the
  contact solve, and the control-rate updates at ticks (a pedal event costs 23.9 µs at one
  tick, `profile/bench_control_rate.txt`, load 14-16).
- **One-way:** the FDN, the mics and the case: nothing in the cluster reads them, so they
  can overlap with the cluster (4.9).

### 3.4 The full piano's extra serial work

- **Idle bookkeeping.** The proxy costs 33.87 µs, the same proxy with hammers on the 8 held
  keys only 24.09 µs. Idle hammers, contacts and ports therefore cost 9.8 µs per sample, 47%
  of a core, all in serial loops. The loops that grow, idle proxy against the 8-key proxy:
  hammer banks free 2.17 against 0.78 and apply 2.34 against 1.33, port start flows 1.67
  against 0.20, $\varphi$ 1.44 against 0.14, contact checks 1.28 against 0.15, end flows and
  contact states 2.69 against 0.30, effort clear and scatter 1.40 against 0.71. The serial
  share is 41%, so no thread count gets past 2.4×. ADR-0002 3.9 estimated this cost; its
  active lists were scheduled for A4.
- **The ff chord.** With all 234 contacts in the cluster the contact solve costs 135.0 µs per
  contact sample; with the struck keys' 23 it costs 9.2 µs, with the same Newton path and
  output (196 928 iterations and 330 751 law evaluations in both, 0 failures, over 48 000
  samples). The difference is $O(C_\text{total}^2)$ scanning: `joint_residual`'s inner loop
  and `contact_increment` run over all 234 contacts at every evaluation; in a profile,
  `joint_residual`, `contact_increment` and `solve_contacts` take 95% of the contact time
  (841, 354 and 186 samples, against 20 for `joint_step` and 23 for `pow`;
  `profile/profiles/`).
- **The worst block.** With 234 contacts the worst 128-sample block runs at 176.6 µs per
  sample (848% of a core: 22.6 ms against a 2.67 ms period). 88% of a contact sample's time
  is serial, so threads cannot fix it (at most 1.1×). With 23 contacts the worst block runs
  at 35.7-38.0 µs per sample (171-182%): single-threaded, an 8-key ff chord still misses its
  deadline.
- **Not measured:** the sub-stepped top octave (A6). ADR-0002 6.9 estimates 0.19-0.34 ms per
  in-range ff strike, about 6-15 µs per sample per key over its 23-34 contact samples; the
  keys are independent within a pass, but each pass ends in a serial host solve, up to 4
  passes per sample.

### 3.5 Amdahl

Three schedules with the row partition (`profile/amdahl_final.txt`): A, today's phase order
with a fork-join around each string phase (3 per sample; S1 of 4.3); B, the boundary
advance merged into the next free pass (2 per sample); C, the board's load from the row
identity, one fork-join per sample, with the board, the output path and the tick overlapped
(S3 of 4.3; S2 has C's critical path plus the $E_1$ event). "Ideal" splits the strings'
work perfectly and charges the lowest measured barrier; "measured efficiency" scales the
strings' work by the per-thread efficiency of the profile study's audio-block emulation
(0.79, 0.57, 0.50 and 0.48 at 2, 4, 6 and 8 threads, load 6-8). Speedups at 2 / 4 / 6 / 8
threads:

| Scene | 1 thread (µs) | serial share | limit | A, ideal | C, ideal | C, measured efficiency |
| --- | --- | --- | --- | --- | --- | --- |
| typical | 22.48 | 10.9% | 9.1× | 1.73 / 2.42 / 2.72 / 2.68 | 1.94 / 3.47 / 4.60 / 5.26 | 1.58 / 2.19 / 2.71 / 3.19 |
| wired | 17.62 | 16.1% | 6.2× | 1.64 / 2.11 / 2.27 / 2.17 | 1.93 / 3.35 / 4.34 / 4.45 | 1.59 / 2.19 / 2.68 / 3.09 |
| proxy, idle | 33.87 | 41.0% | 2.4× | 1.39 / 1.64 / 1.72 / 1.71 | 1.58 / 2.18 / 2.31 / 2.26 | 1.41 / 1.76 / 1.98 / 2.16 |
| proxy, 8 keys | 24.09 | 17.2% | 5.8× | 1.65 / 2.20 / 2.42 / 2.39 | 1.88 / 3.18 / 4.05 / 4.54 | 1.56 / 2.12 / 2.58 / 2.99 |
| ff chord, 234 contacts | 168.36 | 88.0% | 1.1× | 1.06 / 1.09 / 1.09 / 1.09 | 1.08 / 1.12 / 1.13 / 1.13 | 1.06 / 1.10 / 1.11 / 1.12 |
| chord, 23 contacts | 33.41 | 40.1% | 2.5× | 1.40 / 1.65 / 1.74 / 1.73 | 1.51 / 1.98 / 2.20 / 2.30 | 1.35 / 1.62 / 1.80 / 1.93 |

What the serial path must become (schedule C, ideal compute): for 3× on 4 threads on the
typical scene at most 1.34 µs (today's order has 2.46 µs plus 3 fork-joins; C's path is
0.32 µs); for 4× on 8 threads at most 1.66 µs; 6× on 8 threads is out of reach (one
fork-join plus the strings' share already exceed a sixth). For the 8-key ff chord's contact
samples the serial path is 10.5 µs under C, of which the contact solve is 9.2; 4× on
8 threads needs it at about 4.3 µs, 6× at about 1.5 µs.

The low measured efficiency (0.48-0.57 per thread at 4-8 threads) is the largest unknown.
The study did not isolate its cause: efficiency-core placement, cluster frequency, cache
residency (macOS has no affinity API) or the other agents' load. If it is inherent, 8
threads give about 3× on the typical scene, not 5×. It needs a quiet machine.

### 3.6 What the prototypes achieved

**S1 on today's step** (`threads/`): `Cluster::step_par2` in a scratch copy of 67c6fc9
(`threads/src/cluster_step_par.diff`). The strings' runs are split into $P$ contiguous
parts; each part does its strings' free terms and the $R_{0,H}$ chains of the rows wholly
inside it (part 0 also the board's free pass); the caller does the host solve; each part
applies its strings and chains its rows' reactions; the caller applies the board and sums
the rows cut by a part boundary in string order; the parts advance their boundaries. On
the typical scene, interleaved against serial (`threads/out/tput_v2_table.txt`, load
9.9-13.0), µs per sample, min / median:

| Threads | 1 | 2 | 3 | 4 | 5 | 6 | 8 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| µs per sample | 22.0-22.5 / 22.5-22.7 | 13.27 / 13.76 | 10.10 / 10.43 | 9.12 / 9.20 | 11.39 / 12.14 | 11.71 / 12.01 | 10.51 / 11.12 |

- Within one 4-core cluster it scales to 2.45-2.50× (8.99 / 9.11 with an `isb` spin hint);
  5-8 threads are slower because at least one thread sits in the other cluster.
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
  efforts, $\Delta$).

**S2 from the math** (`math/proto/par_proto.cpp`, at d86da9d): a row-owned engine on the
schedule of 4.3, compared with `pm::Cluster` compiled from the same headers in the same
binary.

- Bit-identical: on the wired scene (460 strings, board 227 modes and 32 elements), partitions
  by contiguous segments and by LPT gave 0 of 1 536 000 per-sample board end flows and 0 of
  29 202 final state values different over 48 000 float samples, and 0 of 153 600 and
  0 of 29 202 over 4800 double samples; on the real piano strings (468 strings, 18 300 modes,
  stand-in board) 0 of 307 200 and 0 of 38 086 (float, 9600 samples) and 0 different in double
  (4800 samples), at $P$ = 1, 2, 3, 4, 6, 8 (`math/outputs/H_check*`).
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

**An executor on a synthetic coupled scene** (`host/src/executor_proto/`): with a fixed
partition of 8 parts the output is bit-identical for 1 to 8 threads and equal to the serial
executor; 16.2 µs per sample serial, 6.3-6.9 µs with 8 threads at load about 50.

### 3.7 What synchronization and scheduling cost here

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

Scheduling (macOS 27):

- **Real-time policy plus a workgroup is required.** Workers with the user-interactive QoS
  were preempted (worst samples 0.26-4.1 ms). Real-time workers without a workgroup often
  split 4 threads across both clusters (typical scene: 12.9 µs median against 9.2). Placement
  on efficiency cores, runs with more than 5% of the work there (load 9-35): default QoS
  90 of 136, real-time only 23 of 133, real-time in the host's workgroup 0 of 135, real-time
  in a private work interval 0 of 151 (`host/data/ecore_runs.txt`). A 50 µs task takes about
  3× longer on an efficiency core.
- **A real-time thread must block every block.** One that ran about 1 s without blocking was
  demoted from priority 97 to 0 (timeshare) between the 1 s and 2 s checks and moved to
  efficiency cores; afterwards a sample took 22-34 µs and 58-100% of blocks missed
  (`threads/out/failsafe_T2_rtwg.txt`, `block_priority_B1024.txt`). Parked between blocks,
  workers kept priority 97 for 15 s at 1024-sample blocks.
- **Parking costs one wake per block,** paid by the audio thread: `os_sync_wake_by_address_all`
  waking 3 parked workers took 0.83-0.88 µs (p50; p99 5.8-6.0 µs) at load about 3
  (`threads/out/wake_cost.txt`) and 2.8-3.8 µs at load 9-28 (`host/data/summary_all.txt`);
  7 workers 8.5-9.6 µs. The last worker was running 10.8-11.1 µs after the block started (p50,
  blocks of 32-128 samples; max 24-27 µs), so a block's first sample took about 22 µs
  against 9.1 steady: about 13 µs per block, 2% of the period at 32 samples, 0.5% at 128.
  At 1024 samples the first sample took 68.6 µs (caches cold after the idle gap). No deadline
  missed with blocks of 32 to 1024 samples; with 25% callback jitter, 0-3 misses in 1500
  blocks.
- **Self-timed workers** (each sleeps until just before the predicted callback; no system
  call on the audio thread) ran at 10.6-11.2 µs per sample with a regular cadence, but with
  25% callback jitter at 16.5-18.3 µs and missed 15-73% of blocks.
- **Oversubscription:** 4-12 timeshare or user-interactive hog threads did not touch
  real-time workers in the workgroup (9.31-9.40 µs, 0 misses); 4-8 competing real-time
  threads at 50% duty, standing in for other audio threads, cost 20-40% (11.3-13.1 µs, 0
  misses at 128 samples). Uncontrolled load (14-112) combined with workers spinning past the
  1 s limit collapsed the barrier (8 threads: 12.9 ms per sample).
- **System calls in the per-sample loop: none** (task event counters; RealtimeSanitizer from
  clang 23 clean, with `sched_yield` in a worker task as a positive control; no `svc`
  instruction in the binary). RealtimeSanitizer does not intercept `os_sync_*`, `__ulock_*`,
  `semaphore_signal` or `mach_wait_until` (`host/data/rtsan_probe_results.txt`), so the wake
  is policed by `-Wfunction-effects`, a counter test and review (5.8).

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

### 4.2 Partition: rows and owners

- **The unit is the row** (segment × axis, 32 rows). Each row is owned whole by one
  participant in a sample; its strings' items and its two chains are computed there. By 2.2
  this is Level 0 for every assignment.
- **Strings ordered by row.** The plan orders strings by row, keeping their order within
  each row. Each row's chains keep their order, so the result is unchanged; each row becomes
  one or two contiguous runs of the contiguous-mode layout (damped and undamped strings).
  Only the audited sums, which run over all strings, change order (7.1). A5's builder emits
  this order from the start; existing scenes keep theirs.
- **Assignment by LPT** on each row's measured cost (modes weighted by port count, plus a
  per-string term, plus the board as one item). On the typical scene the row partition's
  imbalance is 1.000, 1.008, 1.001, 1.023 and 1.024 at 2, 3, 4, 6 and 8 parts, 1.034 at 12
  and 1.171 at 16; the heaviest row is 7.3% of the work (`profile/balance_typical.txt`).
  Whole segments (both axes together) balance worse (1.171 at 8) and contiguous ranges of
  segments worse still (up to 1.35, `math/outputs/balance.out`). With the board counted as
  2800 mode-equivalents, rows balance to 1.00-1.02 for 2-6 participants and 1.02-1.06 for 8;
  from about 10 the board item dominates.
- **Re-assignment at ticks.** The row-to-participant map may change at any control tick
  (after sleep transitions, under load, after a late worker) at no cost to exactness.
- **Per-key items follow their rows.** A key's hammer bank, its solver ports' start and end
  flows, its contacts' compression state and its dampers' per-string terms go to the owner of
  the key's vertical row. They are items, so this is Level 0, and it takes them off the
  serial path when they are not removed outright (4.4).
- **Not needed now:** splitting a row (Level 1, 2.2). Rows stop balancing only above about
  12 participants.

### 4.3 Three schedules

All three keep ADR-0001 §6's four steps and its "no unit delay anywhere inside a cluster";
they differ only in where the synchronizations sit. In each, the modal part of the free pass
stays fused into the previous apply (the layout's one-pass kernels), so "free terms" below
are the per-string scalar terms.

**S1, three joins per sample (Level 0; built first).** The threads study's prototype, the
profile study's schedule A.

1. Fork. Owners: their strings' free terms and their rows' $R_{0,H}$ chains; one participant
   also runs the board's free pass. Join.
2. The solver participant (the audio thread): host rhs and elimination, solver-port flows,
   junctions, contacts, solver efforts, scatter.
3. Fork. Owners: per string $\delta_s$, dashpot efforts, $\bar R_s$, the fused modal pass, and
   their rows' chains of $-w_s\bar R_s$ onto the board's efforts. Join.
4. The solver participant: the board's apply.
5. Fork. Owners: boundary advance onto the board's end flows. Join.

Measured: 9.0-9.2 µs per sample at 4 threads on the typical scene, bit-identical (3.6).

**S2, one barrier and two events (Level 0; the target).** The math study's schedule. Per
sample $k$, with $b$ the board's participant and the solver participant the audio thread:

1. (Tail of sample $k-1$.) After event $E_2(k-1)$, owners advance their strings'
   boundaries onto the board's end flows, compute their strings' free terms for sample $k$
   and chain $R_{0,H}$ for their rows.
2. **Barrier** (every participant).
3. Every participant computes $\delta_0$ for the rows it needs, from all rows' $R_{0,H}$:
   the same per-row chain over columns as `host_free_phase`, so computing it redundantly
   needs no broadcast and changes no bit. On samples with an active solver port, the solver
   participant runs $\varphi$, the junctions, the contact solve and the solver efforts, and
   releases $e_S$ and $\Delta$ (one more event).
4. Owners compute per string $\delta_s$, the dashpot efforts and
   $\bar R_s = Z_s\delta_s + R_{0,s} + \sum_i G_{si}e_{si}$, and chain $-w_s\bar R_s$ onto their
   rows' board efforts, before their modal passes: $\bar R_s$ needs only $R_{0,s}$, $Z_s$,
   $G_{si}$, $e_{si}$ and $\delta_s$, never the modes' apply, so hoisting it is exact. Then
   each owner signals its rows done; all rows done is event $E_1$.
5. Participant $b$ waits for $E_1$, applies the board, publishes the end flows (event $E_2$),
   then runs the board's next free pass and rhs at once (nothing touches the board in
   between).
6. Owners run their strings' fused modal passes (apply of $k$, free increment of $k+1$),
   then wait for $E_2$ and continue with step 1 of $k+1$.

On the critical path sit the barrier, the host elimination (0.28 µs, on every participant)
and, on contact samples, the solver's work and its release; $E_1$ and $E_2$ are hidden while
the board's apply (about 1.4 µs) is shorter than a part's modal pass (about 3.5 µs at
4 participants). Verified bit-identical to `Cluster::step` (3.6).

**S3, S2 with the row identity (Level 1; Q7).** The profile study's schedule C. In exact
arithmetic $\sum_{s\in h}w_s\bar R_s = (Z_H\Delta + R_{0,H} + \hat Ge_S)_h$, so the board's
row efforts are

$$
e_h = e_{J,h} - \big(Z_H\Delta + R_{0,H} + \hat Ge_S\big)_h ,
$$

known right after the host solve. $E_1$ and the per-string reaction chains disappear, and
the board's apply overlaps the strings' modal passes from their start.

- Measured under load (`math/`, 5-7): $-1.2$ µs per sample at $P = 1$, $-0.5$ to $-1$ µs at
  $P$ = 2-3; at 4-8 participants the loaded runs showed no gain, so the gain there is
  unconfirmed. Results are identical for every $P$ and differ from today's by up to
  $8.5\cdot10^{-15}$ of the scale in the board's end flows and $5.1\cdot10^{-15}$ in the
  state (double, 4800 samples; in float these runs happened to match, which is not
  guaranteed).
- Energy: the host gains $-T(Z_H\Delta + R_{0,H} + \hat Ge_S)_h\bar f_h$ and the strings give
  $T\sum_s w_s\bar R_s\bar f_h$; these are equal in exact arithmetic, so the attachment of
  ADR-0001 3.4 balances to rounding instead of by construction. T3's $10^{-9}$ is
  unaffected.

**Choosing between S1 and S2** needs no decision from you: both are Level 0. S1 is built
first because it is the measured one; S2 follows and replaces it if a quiet machine shows it
faster. The implementation keeps one code path: the parallel step at $P = 1$ is the serial
step (the math prototype's form), so the serial executor of 5.2 runs the same code and
there is no second path to drift.

### 4.4 The serial path, made smaller exactly

This comes first (Q2): it is exact, it helps at every thread count including one, and every
speedup of 3.5 depends on it.

1. **Active lists** for hammers at rest, for contacts that cannot close and for solver ports
   nobody reads, kept by events (a throw, a release, a catch) and checked at ticks. Skipped
   items contribute exact zeros to every reduction, so results equal the full loops (up to
   the sign of a zero, which no nonzero result sees). "Cannot close" must be a bound, not a
   guess: a conservative test from the string's energy bound on its displacement at the
   strike point plus the bridge's motion through the constraint mode, against the hammer's
   gap, so that a contact it skips provably stays open for the step. A debug build runs the
   exact test beside it every sample and fails on any disagreement. ADR-0002 6.6 needs the
   same kind of predicate for sub-stepped keys; one design serves both. Gain: about 9.8 µs
   per sample on the proxy (3.4).
2. **Contact loops over the live set.** `joint_residual`, `contact_increment` and the
   solver's scans run over the live contacts only (their $F$ is zero for the rest). On the
   proxy's ff chord: 135 to 9.2 µs per contact sample, same Newton path (measured with only
   the struck keys' hammers in the cluster, which is what live-set loops compute). Level 0.
3. **The board off the critical path:** overlapped with the strings (S2, S3); its dot blocks
   in eight-port NEON (6.3: $-18\%$, bit-identical); and, once it is the critical item (from
   about 4-5 participants; the math study proposes the split for 8 or more), its modal update
   split by modes and its port sums by blocks of ports, each port's sum still whole on one
   thread, with one more synchronization among its helpers: Level 0 (`math/`, option 10).
4. **Per-key bookkeeping on row owners** for keys that are active (4.2).
5. **The output path trailing the cluster** (4.9).

The A5 builder must not put idle contacts into today's loops: as measured, an 8-key ff chord
would take 8.5 times its block deadline.

### 4.5 Contacts

ADR-0002 Q11 stands: one joint Newton over all active contacts, ADR-0001 5.4's rules
unchanged (16 joint evaluations, the tolerances, the checked fallback). This ADR changes
where it runs and what it scans, not what it computes.

- **Where.** On the solver participant, between the barrier and the release (S2 step 3).
  Owners wait only on samples with an active solver port, a flag known at the barrier.
- **What it scans.** The live set (4.4 item 2): Level 0.
- **Not parallelized inside.** A Newton step costs 1-3 µs against 0.6-2 µs of synchronization
  per fork-join, so a parallel Newton does not pay. Law evaluations split across
  participants are Level 0 (each $\Phi_c$ is a pure function; the merit is folded in contact
  order), but cost two synchronizations per evaluation and pay only above about 30 live
  contacts (a law evaluation is 27.4 ns, `math/outputs/contact_bench.out`). Kept as an
  option.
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
  $\le 7.9\cdot10^{-16}$ in C++). Measured on the real piano data (load 13.4), µs per linear
  step, dense LU against bordered:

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
  exactly: nothing is lagged, so Q11's decision is untouched. It wins when the contacts
  outnumber the touched rows, so the choice between dense and bordered must be a
  deterministic rule (dense when $C \le R$). Decide after A5 measures `BM_PianoChordFF`.

### 4.6 Sub-stepped keys (ADR-0002 §6)

- **Idle** (no live or closable contact): a sub-stepped key's strings are ordinary strings
  with the collapsed $A_n^K$ map, computed by their row owners. Level 0.
- **In contact:** each pass (ADR-0002 6.5) runs every contact key's $K$ sub-steps at the
  predicted $\hat v$, then a serial host solve with the forces frozen, up to 4 passes per
  host sample. Each key's pass is an item, folded into the rows in key order, so two
  placements are both Level 0: all on the solver participant (no extra synchronization; the
  math study's proposal), or the keys in contact spread across participants with one
  fork-join per pass. Since results are identical, the placement may even follow the number
  of keys in contact sample by sample. `BM_TopChordFF` at A6 decides; five simultaneous
  top-octave ff strikes are the case to beat (ADR-0002 6.9: 36-64% of a block,
  single-threaded, estimate).

### 4.7 Sleep (ADR-0002 §3)

- Under the rest model a sleeping string is a row-sum constant; its row owner adds it, in
  the row's chain at the string's place in plan order, so A4 defines its arithmetic once in
  the serial step and the parallel step reproduces it.
- Wakes are local to the row owner (a waking string changes only its row's terms). The
  bridge gate (ADR-0002 3.5) is per row.
- Sleep changes rows' costs; the assignment is re-balanced at ticks (4.2).
- The sleeping host's matrix-vector work stays A4's (ADR-0002 2, item 4); the other active
  lists of that item move to 4.4.

### 4.8 Control ticks and events

- Events and ticks run on the audio thread between the facade's sub-blocks
  (`core/include/pm/engine/engine.hpp`: `render()` is called per 1-32 samples), while the
  workers spin (5.3). They stay serial and Level 0.
- A job ends with its last sample's boundary advance and starts with its first sample's free
  terms, so S2's carried tail never crosses a job boundary, and a tick's host updates and an
  event land between the same two operations as in today's `step()`.
- The host updates at a tick (rank-one updates of the 32-row block) stay serial; a pedal
  release costs 23.9 µs at one tick, within the block's budget.
- Later, if ticks dominate a worst block: the per-string parts of a tick (a damper's $Z_s$,
  $G$, $Y$) are items and can go to row owners; the rank-one updates stay serial. Not
  needed now.

### 4.9 The output path

The high-band drive, the FDN tail (0.14-0.19 µs per sample), the two mics (0.52) and the
case (0.14, about 4 µs per sample during a case chord) are one-way: the cluster never reads
them. They run on another participant, trailing the cluster within the same block from
per-sample values the cluster captures (the drives; the board's radiation inputs), and the
block returns when both are done, so **no latency is added**. The radiation runs on the
board's participant before its next apply. Bit-identical: 0 of 38 400 outputs differed over
9600 samples (`math/outputs/H_pipe.txt`). It takes about 0.8 µs per sample off the serial
path (more during case chords). The safety limiter stays last, on the audio thread.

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

---

## 5. Threading model

### 5.1 Who owns the threads

The core describes parallel work; the front ends own the threads.

- **Core** (`core/`): the executor interface, a serial executor, the job functions and their
  spin-wait synchronization on `std::atomic<uint32_t>` (as `spsc_queue.hpp` already uses).
  No threads, no atomic wait or notify, no OS clocks, no system calls, no allocation.
- **Plugin** (`plugin/common/worker_pool`): real-time workers per platform (5.6).
- **pmrender and pmcore** (`bindings/`): a non-real-time pool with the same job code.
- **Tests:** a test pool that can delay, drop and reorder participants (7.4).
- **Cortex-M7:** the serial executor only.

### 5.2 The core's executor interface

Called once per job, never per sample, so DESIGN.md's rule against virtual calls in
per-sample loops holds. A sketch (names to be settled in code review):

```cpp
namespace pm::rt {
// A job: fn runs on 1 to max_participants() threads at once, the caller among them. The
// results never depend on how many run it, which thread runs which part, or when they arrive.
struct Job {
  void (*fn)(void* ctx, int participant) noexcept PM_NONBLOCKING;
  void* ctx = nullptr;
};

class Executor {
 public:
  [[nodiscard]] virtual int max_participants() const noexcept = 0;  // 1: serial
  // Runs job on the caller and on up to `participants - 1` workers; returns when the job is
  // done and no worker is still inside fn. A worker that arrives after the job closed does
  // nothing.
  virtual void run(const Job& job, int participants) noexcept PM_NONBLOCKING = 0;

 protected:
  ~Executor() = default;
};

class SerialExecutor final : public Executor { /* fn(ctx, 0) on the caller */ };
}  // namespace pm::rt
```

- **One job per facade sub-block** (1-32 samples). Inside it the participants run the sample
  loop of 4.3 with the core's synchronization (barrier, events, part claims), padded to
  128 bytes per thread (`kCacheLine` is 64 today, too small on Apple silicon; a separate
  `kSharingGranule = 128` keeps the arena's alignment as it is).
- **The facade:** `Engine::prepare(sample_rate_hz, max_block, rt::Executor* = nullptr)`; null
  is serial. The executor outlives the engine and changes only in `prepare()`, which keeps
  today's rule that `prepare()` never runs concurrently with `process()`. A real-time-safe
  participant cap per block (`set_participants`) lets the front end adapt; it never changes
  the output.
- **Function effects:** the job function type carries `[[clang::nonblocking]]`, so
  `-Wfunction-effects` checks every job body (the host study's prototype compiles clean this
  way).
- **Floating-point state:** each participant copies the caller's control register at job
  entry (2.4 item 3).

### 5.3 Jobs, spinning and parking

- **Within a job,** participants spin on atomics between phases (`isb` or `wfe` as the spin
  hint: 1-5% better than none). No system call, no lock.
- **Between sub-block jobs of one block,** workers spin up to about 50 µs before parking
  (the facade's events and ticks run in that gap), so a block costs one wake, not one per
  sub-block: with 4 jobs per block the wake cost fell from 7.3-8.2 µs to 3.2-3.9 µs per
  block with 3 workers (`host/data/jobs_per_block_summary.txt`).
- **At the end of every block** each worker parks, unconditionally, so a worker never runs
  for a second without blocking (3.7), offline bounces included.
- **Parking:** `os_sync_wait_on_address` on macOS 14.4 and later, else a Mach semaphore per
  worker; `WaitOnAddress` on Windows; a futex on Linux. **Waking:** the audio thread wakes
  parked workers at most once per block, at its first job (5.8). A worker that parks during
  a long gap inside a block stays parked until the next block; the elastic rule of 5.4 gives
  its rows to the others meanwhile.
- **Never** a mutex or condition variable on the audio path (JUCE's `AudioWorkgroupDemo`
  uses both, and RealtimeSanitizer flags `pthread_mutex_lock` and `pthread_cond_signal`).

### 5.4 Late and absent workers

A static gang (each participant owns fixed rows; everyone waits for everyone) is the fastest
measured form, but it stalls a whole sample when one participant is descheduled, collapses
under heavy load, and deadlocks if a host pool runs participants one after another
(`host/data/gang_compare_summary.txt`: at 12 threads the static gang never finished; with
default QoS at 8 threads it ran a 9.3 ms median block against a 2.67 ms period, while an
elastic job finished in 1.2-1.8 ms). Proposed rule: **the audio thread never waits for a
participant that has not claimed work.**

- Rows have preferred owners (the LPT map), so in the normal case each participant claims
  its own rows with an uncontended atomic on its own cache line and keeps its cache
  locality.
- A participant that finishes its rows claims any row still unclaimed, so an absent or late
  worker's rows are done by others; the audio thread can run a whole sample alone. This also
  absorbs the first sample's wake latency (3.7), which a static gang pays in full.
- The board and the trailing output path are claimable items with preferred owners too; the
  solver's work (host solve on contact samples, the contact Newton) stays on the audio
  thread, which is always present.
- What it cannot absorb: a participant descheduled while it holds a claimed row. The
  mitigations are real-time policy plus a workgroup, at most one participant per performance
  core, and the adaptive cap.
- Results are identical whoever computes a row (2.3). Fully dynamic claiming cost 1.8 µs
  per sample at 4 threads (3.7); the affinity-first form above is not measured yet. If its
  claims cost too much, a static gang may serve as a fast path within a block once every
  participant has checked in, never before. That is a performance choice, measured on a
  quiet machine before the plugin's pool is finished, and needs no decision from you.
- **Adaptation:** the front end measures each block (wall time, late or absent workers) and
  lowers the participant cap for later blocks when the deadline margin shrinks; safe because
  the output does not depend on it.

### 5.5 How many threads, and where

- **At most the cores of one performance cluster** by default: 4 participants on the M2 Pro
  (`hw.perflevel0.cpusperl2` = 4), where the fastest fork-join measured costs 0.1-0.15 µs
  against about 3× that across clusters, and 5-8 threads were slower than 4 on the typical
  scene (3.6). Also capped by the workgroup's `os_workgroup_max_parallel_threads` (8 here;
  it ignores load) and by a process-wide budget shared by every PM instance in the process.
- **More than one cluster** only where a quiet machine shows that a larger scene, or a
  schedule with fewer synchronizations, gains from it (M-series Max and Ultra chips have more
  clusters). Not in M3's defaults.
- **Never efficiency cores:** real-time policy plus a workgroup kept workers off them in all
  286 measured runs (3.7).

### 5.6 Platforms

**macOS** (the reference; `host/` read the SDK 27.0 headers, Apple's documentation, JUCE
9.0.6's sources and Live 11.3.43's binary):

- Workers are created in `prepareToPlay` on the message thread and stopped in
  `releaseResources` and the destructor; never on the audio thread.
- Each worker sets `THREAD_TIME_CONSTRAINT_POLICY` at start (period and constraint the
  block's duration, computation its expected share), not `juce::Thread` defaults. Only
  time-constraint threads may join a workgroup (`os_workgroup_join` returns `EINVAL`
  otherwise).
- **AU (v2, v3) and Standalone:** JUCE calls `audioWorkgroupContextChanged` on the audio
  thread (from the OS-cached render context observer, or the Standalone player when the
  device's workgroup changes). It stores a `juce::AudioWorkgroup` copy (a retain, no
  allocation) in a small ring with a generation counter; each worker re-joins on its own
  thread at its next job (the token must be destroyed on the joining thread); a null
  workgroup (a non-real-time render) means leave. Live 11.3.43 joins its engine threads to
  the device workgroup (its binary imports `os_workgroup_join`), so the AU should receive
  Live's workgroup through the observer: inferred, verified at A9.
- **VST3:** there is no public way to obtain the host's workgroup (Steinberg, 2023-05-15:
  "We won't expose the os workgroup via an API"; nothing in VST 3.8.1; JUCE's VST3 wrapper
  never calls the callback). Proposal (Q6): a private interval from `AudioWorkIntervalCreate`
  that every worker joins; the first worker to wake calls `os_workgroup_interval_start` with
  the block's start and a deadline one block later, and `os_workgroup_interval_finish` when
  the job is done (the audio thread cannot join: `EALREADY`). Measured as good as the host's
  workgroup (0 of 151 runs on efficiency cores), but it is an undocumented use of Apple's
  "asynchronous thread" case. Never the private libdispatch TLS key or the AudioToolbox SPI.
- **Deployment target:** none is set today (local builds default to macOS 27).
  `os_sync_*` needs macOS 14.4; Mach semaphores work everywhere (Q6).

**Windows** (no hardware here; CI only):

- Each worker calls `AvSetMmThreadCharacteristicsW(L"Pro Audio")` at start and
  `AvRevertMmThreadCharacteristics` at exit; on failure the pool runs with fewer threads.
- **Never** `juce::Thread::startRealtimeThread` on Windows: it sets the whole host process to
  `REALTIME_PRIORITY_CLASS`.
- Small counts: MMCSS registers 32 threads by default and hosts size their own audio threads
  against it (Live 11.3.20 limits its threads to those that get the highest priority; Live
  12.4 can exceed 32 through the real-time work queue).
- Prefer the highest `EfficiencyClass` through CPU sets on hybrid CPUs; park with
  `WaitOnAddress`. The real-time work queue ("Pro Audio" RTWQ items) is evaluated on Windows
  hardware in M11.

**Linux** (CI and pmrender only; plugin distribution is a non-goal): try `SCHED_FIFO`; on
`EPERM` fall back to normal priority and report it; futex parking; no rtkit (priority at
most 20, 25 threads per user, a canary that demotes every real-time thread).

**Hosts' own pools:** CLAP's thread-pool extension runs tasks that the host may serialize and
blocks the audio thread in `request_exec`; the elastic rule of 5.4 makes the same job run
correctly there. No CLAP build before M11. Windows RTWQ fits the same design.

**No new dependency:** the pools use system interfaces only (the macOS workgroup and
AudioToolbox calls JUCE already links, `avrt` on Windows, pthreads on Linux), in the plugin
and bindings layers; the core gains none.

### 5.7 Offline, Python and embedded

- **The plugin's offline bounces** (`isNonRealtime()`) use the same executor; workers park
  every block (5.3), and the output is identical to a real-time render.
- **pmrender and pmcore:** the same jobs on a non-real-time pool created when the engine is
  prepared; `pmrender --threads N` (default: the cores of one performance cluster). Pool
  threads never touch Python; `pmcore` already releases the GIL around `render`. Batch
  renders can also run in separate processes.
- **Cortex-M7:** the serial executor only. With `PM_EMBEDDED` the participant count is 1 at
  compile time and the synchronization points compile to nothing; no `std::thread`, no
  atomic wait or notify. The M7 computes what the desktop computes at any thread count, so
  it stays a reference.

### 5.8 The audio-path rules

- The per-sample region stays as today: no allocation, lock, system call, logging or I/O,
  on the audio thread and on workers alike. Job bodies are `[[clang::nonblocking]]`.
- **One exception (Q3):** once per block, and only if a worker is parked, the audio thread
  wakes the parked workers with one non-blocking call (`os_sync_wake_by_address_all`,
  `WakeByAddressAll`, `FUTEX_WAKE`; on macOS before 14.4, one `semaphore_signal` per parked
  worker, since a counting semaphore per worker is what avoids a lost wake-up there), from
  one reviewed function outside the per-sample loop, called through a single annotated
  `-Wfunction-effects` escape. Cost with `os_sync` and 3 workers: 0.8-3.8 µs per block,
  depending on load; 8.5-9.6 µs with 7 (3.7).
- RealtimeSanitizer does not see these calls (3.7), so a test counts system calls per block
  with the kernel's task counters and fails on any call in the per-sample region or more than
  one per block (7.2).
- Workgroup joins and leaves run on the workers (documented as real-time safe); thread
  creation and the real-time policy are set off the audio thread.
- Rejected ways around the exception: workers that spin between blocks (demoted after about
  1 s, 3.7) and self-timed workers (no system call, but 15-73% of blocks missed with 25%
  callback jitter). A hybrid that wakes only the workers it finds asleep still needs the
  exception.

---

## 6. SIMD

### 6.1 Where the kernels stand

- **Machine peaks** (`simd/results/peak.txt`, load 4.6): 4.0 `FMLA.4S` per cycle, FMA latency
  4 cycles, 2.8 vector loads and 2.0 stores per cycle, 3.21-3.35 GHz under load; about
  104 GFLOP/s FP32 per performance core.
- **The fused three-port kernel** (95-97% of the modes) has 20 vector FP instructions,
  8 loads and 2 stores per 4 modes: an FP bound of 1.25 cycles per mode. On long segments in L1,
  clang reaches 86% of it and explicit NEON 93%.
- **At piano scale it is bandwidth-bound:** it streams 765 KB per sample (40 B per mode) from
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

### 6.2 The layer

DESIGN.md L544's thin in-house layer is kept; no library is worth a dependency
(`simd/libs/`):

- Highway 1.4.0 (Apache-2.0 or BSD-3-Clause, AGPL-compatible) gave a bit-identical 3-port
  step with the same 35-instruction loop, but its `MulAdd` is unfused on SSE4 and its emulated
  and scalar targets, where `pm::fmadd` fuses on the Cortex-M7; xsimd's generic fma is
  `x*y+z`, the same mismatch; `std::experimental::simd` is unusable in Apple libc++ (no
  operators, no fma); C++26 `std::simd` is enabled only on x86 in GCC 16.

Shape:

- Fixed-width types: scalar (the reference and the Cortex-M7), NEON `f32x4`/`f64x2`, AVX2
  `f32x8`/`f64x4`. About 15 operations: load, store, broadcast, add, sub, mul, neg, fmadd,
  widen, bit-clear and a fixed reduction tree.
- Its `fmadd` is `pm::fmadd`'s rule exactly, derived from one definition: fused if and only
  if `kFastFma<T>`.
- The backend is chosen at compile time, one instruction-set level per build (2.5).
- Kernels written with the layer cannot be silently turned scalar by the compiler's lane-loop
  heuristics, which happened twice: the eight-port board dot block compiled to scalar code,
  3× slower; four-lane chunks needed `PM_LANES_AS_LOOP`. That robustness is the main reason
  for explicit kernels; a benchmark or an instruction-count check guards every one.

In M3: scalar and NEON, measured on the M2 Pro; AVX2 written and checked bit-identical to
scalar in CI's x86 jobs, its performance tuned in M11 (Q9 decides whether shipped x86 builds
use it).

### 6.3 Bit-identical changes (Level 0)

Kernel-only measurements at load 4-23 (`simd/results/`); in-place gains are measured when
each is built:

| Change | Measured | Status |
| --- | --- | --- |
| The layout stores each 4-mode chunk of a segment as one block (one memory stream) | full piano kernel 12.52 / 13.12 to 10.35 / 10.83 µs (−17%); three-port strings alone in L1 1.224 to 1.105 µs | bit-identical (`across_bench`, `aosoa_bench`) |
| Pad three-port runs to 4 slots instead of 8 | −2.7% of slots | counted, not run |
| Store the negated columns $-d_k$, $-c_q$ | −2.5% to −5% | bit-identical |
| The board's dot blocks at 8 ports in explicit NEON | 1.37-1.44 to 1.13-1.16 µs (−18%) | digests identical |
| Explicit kernels for the above through the layer | robustness (6.2) | bit-identical |

Together about −2.5 to −3 µs per sample on the typical scene, single-threaded (estimate
from the kernel measurements). Both block layouts break today's "a layout string is a
`ModalBank` view" property (`CBString::init(StringLayout&)`): energy, `set_state` and
telemetry need strided per-string accessors.

### 6.4 Strings across lanes (Level 1; Q8)

One lane is one string; a string's modes run in sequence in its lane. On the same 468
strings, interleaved (load about 18, 11 rounds; `simd/results/across_full_r4.txt`):

| Layout | µs per sample (min / median) | Change | Bit-identical to today |
| --- | --- | --- | --- |
| today: per-string lanes, separate columns | 12.52 / 13.12 | — | — |
| today's lanes in blocks | 10.35 / 10.83 | −17% | yes (6.3) |
| strings across lanes | 10.04 / 10.30 | −20% | no |
| strings across lanes in blocks | 8.59 / 8.67 | −31% / −34% | no |

- No horizontal reductions; 0.6% padding (groups of 4 strings with one port count; 1.7% for
  groups of 8, the AVX2 width).
- **Every width gives the same result:** each string's sum no longer depends on the vector
  width, so scalar, NEON, AVX2 and AVX-512 agree whenever the fusing rule does. The three-port
  kernel uses full width on AVX2 and AVX-512 (today it uses only 128-bit registers there).
- A one-time change of summation order: the hammer-port flow differed from today's kernel by
  up to $1.7\cdot10^{-5}$ relative after 2000 float steps. The worst-case rounding bound of a
  sequential sum grows with the mode count (up to 96 per polarization); two accumulators per
  string bring it back to today's level.
- The per-bank twin of a string computes the same order as the width-1 lane, so the layout's
  equivalence tests keep a reference; other banks (board, hammers, case) keep their kernels.
- Groups of 4 strings with one port count (8 on AVX2) are natural work units inside a row.

### 6.5 The radiation sums (Level 1; Q8)

`radiate` is a serial chain of double fused multiply-adds that the compiler does not
vectorize. Eight partial sums, in plain C++, take it from 434-468 ns to 61-63 ns per sample.
It changes the double sums by at most $6.4\cdot10^{-11}$ relative, affects only the output,
and changed 0 of 400 000 float output samples (`simd/results/radiate_r1.txt`, load 10.4).

### 6.6 x86 and the fusing rule (Q9)

Cross-compiled and inspected, not run (`simd/x86/`):

- Today's baseline x86-64 build is SSE2 with unfused multiply-adds: 60 instructions per 4
  modes in the three-port step.
- At x86-64-v3 (AVX2 and FMA) the three-port kernel uses only 128-bit registers (its lane
  count is 4), the two-port kernel 256-bit; at AVX-512 the string kernels never use 512-bit
  registers. The across-lanes kernel uses full width at both levels.
- `kFastFma` comes from `FP_FAST_FMA*`, which GCC and the macOS SDK define and clang with
  glibc and MSVC do not: the same source rounds differently by compiler. Deriving it from the
  instruction-set macros (`__FMA__`, `__ARM_FEATURE_FMA`) would make clang on Linux and MSVC
  fuse like GCC, which changes their results once.
- Runtime dispatch between instruction-set levels is rejected (2.5): one level per build.

### 6.7 With threads

At piano scale one core's string kernel is L2-bandwidth bound; split over 5-6 cores, each
core's share of the 765 KB fits its 128 KB L1, which should lower the cost per mode from
about 2.1 to about 1.4 cycles (estimate; the measured per-thread efficiency of 3.5 points the
other way, so a quiet machine decides). SIMD shrinks the parallel part, which makes the serial
board, the host and contact solves and the synchronization the limit: Amdahl rewards 4.4
first, then SIMD on the board and the per-string terms.

---

## 7. Audits, real-time checks, tests and benchmarks

### 7.1 Energy audits

- Level-0 schedules leave every audit unchanged, provided audited builds fold the
  per-string audit records on one thread, in plan string order, after the parallel phase
  (each owner writes its strings' records; the audio thread folds them). Ordering strings by
  row (4.2) changes the order of these sums, so audited values move at rounding level once
  for scenes built in the new order; T3's per-step balance is unaffected.
- Level-1 options change balances at rounding level only. With the row identity (Q7) the
  attachment balances to rounding instead of by construction (4.3). T3's $10^{-9}$ and T4's
  bound are unaffected.

### 7.2 RealtimeSanitizer, function effects and system calls

- RealtimeSanitizer runs the parallel step with the test pool; job bodies are
  `[[clang::nonblocking]]`, so it checks them on every thread.
- `-Wfunction-effects` (already `-Werror` in the apple job) checks job bodies at compile time;
  the wake of 5.8 is the one annotated escape, and the review checks that no other appears.
- A new test counts system calls per block with the kernel's task counters (as the threads
  study did) and fails on any call inside the per-sample region or more than one per block.
- T5's allocation hook covers workers: the pools allocate at `prepare()` only.

### 7.3 Existing tests under threads

- **T3 and T4** run under the parallel executor at several thread counts with identical
  audits and digests.
- **Block-size invariance** (ADR-0002 9.6, B24) is crossed with thread counts: blocks of 1, 7,
  32, 128 and 1024 and random splits, at 1, 2, 4 and 8 participants, bit-identical.
- **Golden renders (T20)** are unchanged by Level-0 work and re-baselined once per approved
  Level-1 change.
- **The layout's equivalence tests** (layout against per-bank, `test_string_layout`,
  `test_dampers_layout`) keep their reference; across lanes (Q8) redefines the per-bank twin
  as the width-1 lane.

### 7.4 New tests

| Test | Requirement |
| --- | --- |
| T21 thread-count invariance (proposed DESIGN.md test) | Typical, wired, the piano proxy and the ff chord; 1, 2, 3, 4, 6 and 8 participants; random row assignments, changed at random ticks; float and double: every output, the final state and, per sample, a hash of the double intermediates ($R_{0,H}$, host efforts, $\Delta$, $e_S$, contact forces) bit-identical to the serial executor |
| Elastic participation | The test pool delays, drops and re-orders participants, stops one mid-block (it returns at the next block), runs a host-pool emulation that serializes participants: identical results, no deadlock |
| Mutants, each caught | per-part partial sums for a row; an arrival-order reduction; a worker without the floating-point state copy; a shared buffer without double buffering; a row chain split across participants; a skipped contact whose "cannot close" bound is violated |
| ThreadSanitizer | The parallel step and the pools under TSan (a new CI job; Homebrew clang 23 locally) |
| System calls | 7.2 |
| SIMD backends | Every kernel: scalar against NEON (and AVX2 in CI) bit-identical; a guard against silent scalarization (benchmark or instruction count) |
| Active lists | The exact can-close test beside the conservative one in debug builds, every sample, in T3's contact fuzz and the chord scenes: no disagreement |
| Embedded | The M7 job compiles the core with the serial executor only and without `std::thread` or atomic wait (CI) |

### 7.5 New benchmarks and the measurement protocol

- **Scaling curves:** the typical scene, wired, the piano proxy and the chords at 1-8
  participants; min and median.
- **Worst-block latency:** per-block wall time over the T19 MIDI files and the chord scenes
  (p50, p99, p99.9, max) at the default participant count, as a share of the period.
- **Synchronization:** the barrier and event pattern of the chosen schedule, per sample
  (p50, p99.9); the wake per block and the time to the last worker running.
- **CPU:** total CPU over all participants, spinning included (for section 8).
- `BM_PianoChordFF` (A5) and `BM_TopChordFF` (A6) on the parallel step.
- **Protocol:** every timing reports the 1-minute load; rounds interleaved; min and median;
  the multi-thread numbers of record are taken on a quiet machine (on mains power, no other
  heavy jobs, as ADR-0002 7.2 requires of the baseline, and a 1-minute load below 2 at the
  start).
- **The gate** (ADR-0002 §7): single-threaded benchmarks join the strict local gate as
  planned; threaded ones report only until their run-to-run spread on a quiet machine is
  known, then join it if the spread is under 5%.

---

## 8. Budgets

DESIGN.md L529-537 states the piano's budgets as shares of one core (25% typical, 70% dense
ff), and ADR-0002 Q2(c) revises them after A8. Threads change what such a number can mean:

- read as work (CPU time against one core's period), threads cannot lower it: they raise it.
  At 4 threads the typical scene used about 1.8 cores for 1.06 cores of work (measured:
  9.1 µs × 4 participants against 22.3 µs, +63% with spinning); ideal compute under schedule
  C would still be +15% at 4 threads and +52% at 8;
- read as the audio thread's busy share, threads lower it, but it hides the extra CPU that
  the host's other tracks lose.

Proposal (Q4): two numbers per scenario, on the reference machine at 48 kHz and 128-sample
blocks with the default participant count:

1. **Deadline:** the worst block's wall time as a share of the block period.
2. **CPU:** the mean total CPU over all participants, spinning included, in cores.

The values come from A8's measurements of the assembled piano, as Q2(c) already decided;
the single-threaded cost stays reported (it is the offline and M7 reference and the total
work). The working-set row (1 MB per sample) stays.

---

## 9. The M3 plan

### 9.1 Order of work

"P" steps are new. Every step keeps the embedded build green and benchmarks before and after
any DSP change (CLAUDE.md).

| Step | Work | Depends on | Level |
| --- | --- | --- | --- |
| G3 | This ADR approved | — | — |
| P1 | The exactness and measurement harness, ready before the parallel step exists: T21's sweep and its mutants (7.4), the system-call counter, a TSan job, the benchmarks of 7.5, the quiet-machine protocol | G3 | — |
| P2 | The serial path (4.4): active lists with the conservative can-close bound, contact loops over the live set; the piano proxy as a benchmark | G3 | 0 |
| P3 | The executor interface and the serial executor in the core; rows, LPT, strings ordered by row; schedule S1; the test pool; T21 green at 1-8 participants | P1 | 0 |
| P4 | Schedule S2; the board overlapped; the output path trailing; per-key items on row owners; static against affinity-first claiming; S1 against S2 on a quiet machine | P3 | 0 |
| P5 | The SIMD layer (scalar, NEON; AVX2 in CI) and the Level-0 kernel changes of 6.3, each benchmarked in place | G3, alongside P3-P4 | 0 |
| P6 | The pools: the plugin's worker pool (macOS real-time with workgroups, Windows MMCSS, Linux), pmrender and pmcore; `prepare(…, Executor*)`; the wake exception; per-block monitoring and the adaptive cap | P3 | 0 |
| A4 | String sleep on the parallel step (4.7) | P3 | — |
| A5 | The piano builder: strings in row order, active contact blocks (P2); `BM_PianoChordFF`; Q10 decided | A4, P2 | — |
| A6 | Sub-stepping: the idle path on row owners; passes placed by `BM_TopChordFF` (4.6) | A5 | — |
| A7 | Bindings and pmrender (`--threads`); T9; T3, T5, T6, T7; T21; block-size × thread-count invariance; renders | A5, A6, P6 | — |
| A8 | T19 in the budget form of section 8; scaling and worst-block benchmarks; the strict gate | A7, P4 | — |
| A9 | The plugin on the engine with its pool; pluginval and auval with threads on; your Live checklist with the multicore items of 9.2 | A7, P6 | — |
| L1-L4 | Only as approved, each its own step with a digest re-baseline: the row identity (Q7), strings across lanes and the radiation sums (Q8), the bordered step (Q10) | as stated | 1 |

Critical path: G3 → P1 → P3 → A4 → A5 → A6 → A7 → A8 and A9. P2, P4, P5 and P6 run
alongside: P2 before A5, P6 before A7, P4 before A8. S1 and S2 give identical results, so
A4-A7 never wait for the quiet-machine choice between them. Cost is measured after P2, P3,
A5 and A6, so a shortfall shows early.

### 9.2 What changes in A4-A9

- **A4:** built on the parallel step; the sleeping rows' sums owned by row owners; the
  contact, port and hammer active lists are P2's (of ADR-0002 2, item 4, A4 keeps only the
  sleeping host's matrix-vector work).
- **A5:** the builder orders strings by row and never puts idle contacts into the solver's
  loops; the chord benchmark runs on the parallel step and decides Q10.
- **A6:** as 4.6.
- **A7:** every engine test also runs at several thread counts; pmrender gets `--threads`.
- **A8:** T19 reports the deadline and CPU numbers of section 8, the scaling curves and the
  worst blocks, at 44.1, 48 and 96 kHz.
- **A9:** the Live checklist (ADR-0002 9.7) gains: the AU and the VST3 with threads Off and
  Auto; a dense set with other tracks playing; buffers of 64-1024 samples; an offline bounce
  with threads Off and with Auto that must null exactly (the output does not depend on the
  thread count); whether the AU receives Live's workgroup (5.6); Live's CPU meter against the
  benchmarks.

### 9.3 What stays in M11

x86 performance tuning (the AVX2 backend is correct in M3, tuned in M11); Windows tuning on
real hardware (the RTWQ "Pro Audio" queue, hybrid CPU sets); CLAP host pools (no CLAP build
before M11); more than one core cluster and Max/Ultra tuning; the kit's and winds' threading
(M7 and M9 reuse the executor); HQ mode; and the Level-1 options you defer.

### 9.4 DESIGN.md text (replacements)

| Line | Today | Proposed |
| --- | --- | --- |
| L525 | "Determinism: seeded RNG per instance; renders are bit-identical on the same platform and compiler." | "... bit-identical on the same platform and compiler, for any thread count and any block size (ADR-0003)." |
| L529-537 | Budgets as shares of one core | Two numbers per scenario: the worst block's wall time as a share of the period, and the total CPU in cores, with the default thread count on the reference machine; values from step A8 (Q4) |
| L541 | "No allocation, locks, syscalls, logging or file I/O on the audio thread. All memory comes from an arena sized when the plan compiles." | "No allocation, locks, syscalls, logging or file I/O on the audio thread or on worker threads running audio work, except one non-blocking wake of parked workers per block from one reviewed function outside the per-sample loop (ADR-0003). All memory comes from an arena sized when the plan compiles; threads are created and given real-time priority off the audio thread." (Q3) |
| L542 | "Mark process functions `[[clang::nonblocking]]`; CI runs RealtimeSanitizer." | adds: "and the job functions workers run; a test counts system calls, which RealtimeSanitizer does not see for the wake." |
| L544 | SIMD layer with scalar, NEON and AVX2 backends | adds: "chosen at compile time, one instruction-set level per build; its multiply-add follows `pm::fmadd`; lane order written in the source (ADR-0003)." |
| L545 | "Flush denormals to zero on every platform (MXCSR, FPCR, FPSCR)." | "... on every platform and on every thread that runs audio work: workers copy the audio thread's control register at each job." |
| L546 | "Threading: the piano runs single-threaded, because its coupling is per sample. ..." | "Threading: a cluster may run its per-sample step on several threads of a pool owned by the plugin or the renderer. The work is partitioned by host rows, every cross-string sum runs whole on one thread in plan order, and the threads synchronize within each sample, so the coupling stays per sample with no delay and the output is bit-identical for any thread count, one included (ADR-0003). The Cortex-M7 build runs one thread. The kit may split drums across threads with the kit air lagged one block, only while the energy audit passes." (Q2) |
| L564 (T5) | "zero allocations in process (operator new hook); RealtimeSanitizer clean" | adds: "workers included; no system call in the per-sample region and at most one per block" |
| new T21 | — | "Thread-count invariance: renders, final states, audits and the per-sample double intermediates bit-identical for 1, 2, 3, 4, 6 and 8 threads and random row assignments" |
| L590 (M3) | scope; "T9, T18 and the piano part of T19 pass; tested in Live" | scope adds "the parallel cluster step, the SIMD layer (scalar and NEON), worker pools for the plugin and the renderer"; done adds "T21 passes" (Q2) |
| L598 (M11) | "SIMD backends, threading, HQ mode, ..." | "x86 SIMD tuning, threading beyond one core cluster and for the kit and winds, Windows real-time work queues, CLAP host pools, HQ mode, ..." |
| L642 (CI jobs) | — | adds "ThreadSanitizer tests of the parallel step" |

CLAUDE.md's "Audio path: no locks, syscalls, logging or I/O." is your file; if you approve
Q3, the matching text is "Audio path: no locks, syscalls, logging or I/O, except the one
per-block worker wake of ADR-0003."

---

## 10. What to expect (estimates)

Estimates from the measurements above; each is re-measured at the step named.

| Scene | Today, 1 thread (measured) | After P2, 1 thread | At 4 participants | Basis |
| --- | --- | --- | --- | --- |
| typical | 22.1-22.5 µs (106-108%) | unchanged | measured 9.0-9.2 µs with S1 (43-44% of the period); about 7.5 µs after P4 (balance per phase, the boundary advance merged into the next free pass, the board off the critical path); about 6.5-7 µs with the Level-0 SIMD changes | `threads/` (measured, and its estimate of P4's gains); 6.3's kernel gains spread over 4 participants |
| piano proxy, idle | 33.9 µs (163%) | about 24.1 µs (the 8-key proxy, measured) | 7.6 µs ideal, 11.4 µs at the measured efficiency (36-55% of the period) | `profile/amdahl_final.txt`, schedule C; S2 adds the $E_1$ event to C's path |
| 8-key ff chord, contact samples | 168.4 µs (808%) | about 33.4 µs (the 23-contact proxy, measured) | 16.8 µs ideal, 20.6 µs at the measured efficiency (81-99%); worst block near the deadline | same |

- **Typical playing** should fit with room to spare at 4 participants: the typical scene
  (strings and board) measures about 44% of the period today, before S2 and SIMD. The full
  piano adds the hammers in use, the output path and sleep's savings; A8 measures it.
- **ff chords remain bound by the serial contact solve.** An 8-key chord's worst block would
  sit near the deadline at 4 participants (estimate), and DESIGN.md's dense scenario (20 ff
  notes per second plus 10-note chords) is heavier. Needed beyond this ADR's Level-0 work: the
  contact solve's own speedups (4.5: fewer scans, the law's `pow`, warm starts) and, with your
  approval, the bordered step (12-50 µs per linear step at 20-30 keys with the dense LU,
  1.9-6.6 µs bordered). A6's sub-stepping adds serial work on top for top-octave strikes.
- **CPU rises** with threads (section 8): the price of the headroom.

---

## 11. Risks

1. **Measured on a loaded machine.** Every multi-thread number was taken at load 2.6-35 while
   other agents built and benchmarked: the barrier and wake costs, the scaling curves, the
   per-thread efficiency, the tails (p99.9, p99.99, max), the 5-8 thread numbers (they depend
   on placement), the oversubscription and jitter results, and the first-sample cost at
   1024-sample blocks. Medians at 4 threads or fewer were stable within 2-3% across rounds.
   P1's protocol re-measures them on a quiet machine before P4's choices.
2. **Low per-thread efficiency, cause unknown.** 0.48-0.57 per thread at 4-8 threads in the
   profile study's emulation; the math prototype's workers ran 1.6-2.5× slower per mode than
   the main thread. If inherent, 8 threads give about 3×, not 5×.
3. **A descheduled participant stalls a sample.** Measured: p99 of 255 µs per sample at 8
   spinning threads in the emulation, worst block 29 times the period; one run of
   continuously spinning time-constraint threads reached 657 µs per sample. Mitigations:
   real-time policy plus a workgroup, parking every block, the elastic rule of 5.4, at most
   one participant per performance core, the adaptive cap. The elastic rule cannot take back
   a row a descheduled participant already holds.
4. **macOS real-time demotion** after about 1 s without blocking: workers must park every
   block, offline renders included, and the declared computation must cover the busiest
   block.
5. **Placement is not controllable on macOS** (no affinity API). The workgroup and parking kept
   4 threads in one cluster in most runs, not all: 1024-sample blocks spread over both
   clusters, and under other real-time load workers landed on efficiency cores. The slowest
   participant sets the time; the monitoring of 5.4 drops participants.
6. **The wake system call** breaks today's rule unless Q3 grants it, and RealtimeSanitizer
   cannot see it. Only `-Wfunction-effects`, the counter test and review police it.
7. **macOS VST3 has no legitimate host workgroup.** The private interval measured well but is
   an undocumented use of Apple's API (Q6). AU in Live is inferred, not verified, to receive
   Live's workgroup (A9).
8. **Windows is untested here.** MMCSS's 32-thread default is shared with the host; JUCE's
   real-time thread call raises the host process's priority class; no Windows hardware to
   measure on.
9. **Oversubscription:** the host's own threads (Live runs its tracks on all performance
   cores), other plug-ins with pools, several PM instances. The process-wide budget limits
   only our own binary. Measured: other real-time threads at 50% duty cost 20-40%.
10. **CPU and power go up,** and laptops throttle under sustained load.
11. **Exactness depends on discipline** (2.4): the floating-point state per thread, the
    reductions, the double buffering. A4, A6, the contact solve and every future cross-string
    sum must keep the invariants, and the tests must hash the double intermediates.
12. **The serial contact solve** can dominate ff chords (4.5, section 10); the bordered step
    is Level 1 and waits for your decision.
13. **The proxy is not A5's builder:** its contact and port counts, its hammer catch, its
    string order, its board and its chord are the profile study's. Sub-stepping's cost is
    ADR-0002's estimate. Dampers and contacts were not in the math prototype (its bit-identity
    for them is argued from per-item arithmetic); contacts were in neither prototype.
14. **SIMD gains were measured on kernels alone,** mostly at load 10-23; in-place gains will
    be smaller (the per-string work and the cluster around them stay). The x86 conclusions come
    from inspecting cross-compiled code; AVX2 has 16 vector registers, so wider kernels may
    spill. The Cortex-M7 build was not compiled here (no `arm-none-eabi` toolchain; CI has it).
15. **Auto-vectorization is fragile** (6.2); every kernel needs its guard.
16. **Wake latency** is paid by every block's first sample (about 13 µs at 32-128 samples,
    about 60 µs at 1024 with cold caches), most at small blocks; the elastic rule absorbs part
    of it (not yet measured).
17. **Deployment target:** `os_sync_*` needs macOS 14.4; none is set today (Q6).
18. **Host behaviour:** the workgroup can change with the device (workers re-join), and
    `processBlock` may run on different host threads from block to block.

---

## 12. Rejected alternatives

| Alternative | Why not | Evidence |
| --- | --- | --- |
| A one-sample or one-block lag between threads; splitting the cluster into sub-clusters | A unit delay inside a cluster changes the physics (DESIGN.md L146); the bridge's rocking makes $Y_H$ dense, so sub-clusters would need it | DESIGN.md, ADR-0002 §4 |
| Waveform relaxation, Jacobi or Gauss-Seidel across strings, Parareal, asynchronous relaxation | Iterative: equal to the direct solve only in the limit, with extra full passes and several synchronizations per sample | `math/` |
| A per-key Newton with lagged cross-key terms | You chose one joint Newton (ADR-0002 Q11); it would lag terms inside the cluster | ADR-0002 §11 |
| Fine-grained parallel Newton | A step costs 1-3 µs against 0.6-2 µs of synchronization per fork-join | `profile/` |
| Reductions in arrival order, float atomics, work stealing inside a reduction | Results would depend on timing (2.1) | `threads/` negative control |
| Fast-math, a float32 host or contact solve, truncated or reduced-order strings | Approximations | your rule |
| Blocking synchronization per sample | 2.8-31 µs per wake against a 20.8 µs sample | `profile/` |
| Spinning between blocks, never parking | macOS demotes the workers after about 1 s; slower than serial, 58-100% of blocks missed | `threads/` |
| Self-timed workers as the default | 15-73% of blocks missed with 25% callback jitter; kept as an option for hosts with a regular cadence | `threads/` |
| Task parallelism only, the cluster single-threaded | At most about 0.9 µs gained (the output path), about 4% | `profile/` |
| 5-8 threads across both clusters by default | Slower than 4 on this scene (cross-cluster synchronization about 3×) | `threads/`, `math/` |
| A static gang without the elastic rule | Collapses when a participant is descheduled; deadlocks under a host pool that serializes | `host/` |
| Partition by key with two-level row sums | Level 1, and rows balance to 1.03 up to 12 participants | `profile/` |
| A third-party SIMD library | Unfused multiply-add on some targets, or not available on Apple libc++ or arm64 | 6.2 |
| Runtime instruction-set dispatch | Renders would depend on the machine | 2.5 |
| Explicit SIMD of today's layout for speed alone | At most 5% on arm64 | 6.1 |
| Vectorizing the per-string double terms across strings | No gain: control flow and indirection | 6.1 |
| `juce::Thread::startRealtimeThread` on Windows; JUCE's workgroup demo pattern; the libdispatch TLS key or the AudioToolbox SPI for VST3 | Raises the host's priority class; a mutex and condition variable on the audio path; private and fragile | `host/data/juce_evidence.txt`, `sources.txt` |
| Multi-sample closed forms (look-ahead, block superposition) | More work than the synchronizations they save; superposition breaks the no-drift invariant at rounding level | 4.10 |

---

## 13. Questions for you

Each needs a yes, a no, or another choice. Everything not listed here is settled by
approving this ADR.

1. **The exactness standard (section 2).**
   - Proposal: every parallel schedule and every SIMD change is Level 0 (bit-identical to
     today's serial step for any thread count, assignment, block size and timing). Level-1
     changes (the same equations, rounded in another order) only with your approval, one at a
     time, made in the serial step too and re-baselining the golden digests once. Nothing that
     depends on the thread count or on timing, ever.
   - Decision: accept, or allow only Level 0.
   - Why it matters: it decides what the tests prove and which changes come back to you. With
     Level 0 only, Q7, Q8 and Q10 are answered "no", and their gains (about 1 µs per sample
     from the row identity at 1-3 threads; about 17% of the string kernel beyond the
     bit-identical layout from lanes across strings; 2.2-17× on the linear step of 20-30-key
     chords) are given up.

2. **Scope and order in M3 (DESIGN.md L546, L590, L598; ADR-0002 8.4).**
   - Proposal: (a) the parallel and SIMD foundation in M3: the executor, the parallel cluster
     step (S1, then S2), the worker pools for the plugin and the renderer, the SIMD layer with
     its Level-0 changes; M11 keeps the rest (9.3). (b) The serial path first (P2: active lists
     with a provable can-close bound, contact loops over the live set). (c) A4 resumes once the
     parallel framework exists (P3) and A5 once P2 is in, in the order of 9.1. (d) DESIGN.md
     L546, L590 and L598 as in 9.4, with T21 added to M3's definition of done.
   - Decision: approve, or reorder (for example A4 and A5 first on the serial step, threads
     after).
   - Why it matters: it amends a settled decision ("the piano runs single-threaded") and
     ADR-0002's plan. Building A5 on the old loops would put 9.8 µs of idle serial work and an
     $O(C^2)$ contact scan into the piano (an 8-key ff chord at 8.5 times its deadline), and
     re-ordering strings after A5 would re-baseline its digests.

3. **One system call on the audio thread (DESIGN.md L541; CLAUDE.md "Audio path").**
   - Proposal: once per block, and only if a worker is parked, the audio thread wakes the
     parked workers with one non-blocking call, from one reviewed function outside the
     per-sample loop, through one annotated `-Wfunction-effects` escape; a test counts system
     calls (none per sample, at most one per block). The text of 9.4.
   - Decision: grant the exception, or keep the rule and accept the alternatives' costs.
   - Why it matters: real-time workers must block every block or macOS demotes them (3.7), and
     blocked workers must be woken. The alternatives: self-timed workers (no system call;
     15-73% of blocks missed with 25% callback jitter) or no parking (rejected). It costs
     0.8-3.8 µs per block with 3 workers, depending on load. CLAUDE.md is your file; the
     matching text is in 9.4.

4. **Budgets (DESIGN.md L529-537; ADR-0002 Q2(c)).**
   - Proposal: each piano scenario gets two numbers on the reference machine at 48 kHz and
     128-sample blocks with the default thread count: the worst block's wall time as a share
     of the period, and the total CPU over all threads, spinning included, in cores. Values
     from A8, as Q2(c) decided.
   - Decision: the form, or another (for example a deadline only).
   - Why it matters: a share of one core cannot be met by threading, which adds CPU (+63%
     measured at 4 threads on the typical scene); a deadline alone would hide what the host's
     other tracks lose.

5. **Threads in the plugin: defaults and control.**
   - Proposal: a global preference, not saved with presets or projects (the sound does not
     depend on it): Off, Auto, or 2-8 threads. Auto = the cores of one performance cluster (4 on
     the M2 Pro, the audio thread included), capped by the host's workgroup and by a budget
     shared across PM instances in the process, lowered automatically when blocks run late.
     Windows: MMCSS "Pro Audio", Auto capped at 2 until measured on Windows hardware (M11).
   - Decision: approve, or choose other defaults (for example Off by default, as Diva and
     Kontakt ship).
   - Why it matters: one PM Piano on one Live track gets one Live thread, and the typical scene
     alone misses every 128-sample block on one thread (3.7). u-he Diva ships its multicore
     option off on Apple silicon and Kontakt its plug-in multiprocessing off, because workers
     on efficiency cores or fighting the host's pool made things worse; Pianoteq's manual
     says to enable it. The workgroup removed the efficiency-core failure on macOS in every
     measured run (0 of 286).

6. **macOS: VST3 and the deployment target.**
   - Proposal: (a) VST3 on macOS uses a private work interval that the workers join (5.6),
     because the host's workgroup is not available to VST3; the AU remains the recommended
     format in Live on macOS. (b) A minimum macOS of 14.4 for `os_sync`, with Mach semaphores as
     the fallback if you want older systems.
   - Decision: (a) the private interval, real-time threads without any workgroup (17% of runs
     on efficiency cores, measured), or VST3 single-threaded on macOS; (b) a minimum version.
   - Why it matters: the private interval is an undocumented use of Apple's API that measured
     as well as the host's workgroup; Apple may change its behaviour. The minimum version
     decides which Macs can load the plugin.

7. **The row identity for the board's load (S3; Level 1; amends ADR-0001 3.4).**
   - Proposal: once S2 is measured on a quiet machine, compute the board's row efforts as
     $e_{J,h} - (Z_H\Delta + R_{0,H} + \hat Ge_S)_h$ in the serial and parallel steps alike,
     if the gain holds (measured under load: −1.2 µs per sample at one thread, −0.5 to −1 µs at
     2-3), re-baselining the digests.
   - Decision: adopt, or keep the sum of reactions.
   - Why it matters: it removes one synchronization and 0.86 µs of reaction sums, and lets the
     board start right after the host solve. Results move by up to $8.5\cdot10^{-15}$ of the scale
     (double), and ADR-0001 3.4's "lossless by construction" becomes "lossless to rounding"
     (T3 unaffected), a change to how a junction is computed, on which CLAUDE.md asks first.

8. **SIMD layouts that change a summation order (Level 1).**
   - Proposal: (a) strings across lanes in blocks (6.4), with two accumulators per string,
     after the Level-0 changes of 6.3 and measured in place; (b) the radiation in eight
     partial sums (6.5).
   - Decision: yes or no to each.
   - Why it matters: (a) the string kernel measured 31-34% faster (alone; 17% of it is
     available bit-identically through 6.3), full width on AVX2 and AVX-512, and results
     independent of the vector width; it changes the canonical summation order (digests once)
     and the layout's per-bank reference. (b) −0.37 µs per sample; float output unchanged in
     400 000 samples; the double sums move by up to $6.4\cdot10^{-11}$ relative.

9. **x86 builds.**
   - Proposal: (a) x86-64-v3 (AVX2 and FMA) as the floor of shipped x86 builds, with no runtime
     dispatch; (b) `kFastFma` derived from the instruction-set macros, so clang on Linux and
     MSVC fuse like GCC and the macOS SDK.
   - Decision: yes or no to each.
   - Why it matters: (a) x86 machines without AVX2 and FMA could not run the x86 build, but
     runtime dispatch would make renders depend on the machine; the x86 conclusions are from
     inspected code, not runs, and whether CI's x86_64 tests under Rosetta can run a v3 build
     is to be checked. (b) Today the same source rounds differently by compiler on x86; the
     change moves those compilers' results once and makes every FMA target agree.

10. **The contact solve's linear algebra (Level 1; amends ADR-0001 5.4).**
    - Proposal: after A5 measures `BM_PianoChordFF` on the parallel step, use the bordered step
      of 4.5 inside the same joint Newton when the live contacts outnumber the touched rows
      (dense LU otherwise), a deterministic rule; ADR-0002 Q11 and 5.4's rules unchanged.
    - Decision: approve now for A5 to decide by measurement, or bring the measurement back to
      you first.
    - Why it matters: ff chords are bound by this serial solve (section 10). For 20-30-key
      chords the dense LU costs 12-50 µs per linear step and the bordered step 1.9-6.6 µs
      (measured); at 10 keys they are about equal. It agrees with the dense LU to rounding
      ($\le 2.2\cdot10^{-14}$ of the step), so contact results change at rounding level.

**Unresolved, needing no decision from you** (each closed at the step named):

- Every multi-thread number on a quiet machine, and the cause of the low per-thread
  efficiency (P1).
- S1 against S2, and the static gang against affinity-first claiming: performance only, both
  Level 0 (P4).
- The conservative can-close bound's exact form (P2), shared with ADR-0002 6.6.
- Whether the AU receives Live's workgroup, and how the VST3's private interval behaves in
  Live (A9).
- In-place gains of the SIMD changes (P5).
- Windows behaviour on real hardware (M11); the M7 compile with the new code (CI).
- The evidence lives in `artifacts/m3-parallel/`, which git ignores, so it exists only on the
  machine that ran it. Proposal: the harnesses that tests and benchmarks will reuse (the phase
  probes, the thread-count sweep, the system-call counter) move into `bench/` and `tests/`
  when their steps are built.

---

## Appendix: evidence by section

All paths are relative to `artifacts/m3-parallel/`. C++ probes and prototypes were built with
Apple clang 21 (`-O3 -DNDEBUG -ffp-contract=off`) against exported trees of the commits named
in the header, the RealtimeSanitizer builds with Homebrew clang 23.1.6; Python ran as
`uv run python`.

| Section | Files |
| --- | --- |
| 2.2, 2.4 | `threads/out/identity_*_strong.txt`, `fpcr_check.txt`; `math/outputs/H_check*`, `ENV.txt`; `host/data/bitid_test_run2.txt`, `host/src/executor_proto/` |
| 3.2-3.5 | `profile/INDEX.txt`, `phase_table.txt`, `phase_runs_clean.json`, `amdahl_final.txt`, `balance_typical.txt`, `rows_typical.txt`, `profiles/`, `bench_rounds1/summary.txt`, `bench_control_rate.txt`, `block_runs.txt`, `scaling_runs*.txt`, `harness/`, `scripts/` |
| 3.6 | `threads/src/cluster_step_par.diff`, `cluster_par2_block.hpp`, `threads/out/tput_v2_table.txt`, `parts_balance.txt`, `size_scaling_table.txt`, `profile_2.txt`; `math/proto/par_proto.cpp`, `math/outputs/H_time_*` |
| 3.7, 5 | `threads/out/latency_matrix_table.txt`, `latency_long_block.txt`, `block_table.txt`, `block_timed_table.txt`, `wake_cost.txt`, `failsafe_T2_rtwg.txt`, `block_priority_B1024.txt`, `oversub_table.txt`, `rtsan_*.txt`, `disasm_calls.txt`, `threads/MACHINE.txt`; `math/outputs/H_sync*.txt`; `host/data/summary_all.txt`, `ecore_runs.txt`, `gang_compare_summary.txt`, `jobs_per_block_summary.txt`, `falseshare.txt`, `rtsan_probe_results.txt`, `juce_evidence.txt`, `sdk_live_env_evidence.txt`, `sources.txt`, `host/src/` |
| 4.1-4.10 | `math/outputs/contact_bench.out`, `contact_schur.out`, `multisample.out`, `balance.out`, `H_pipe.txt`; `math/proto/contact_bench.cpp`, `contact_schur.py`, `multisample.py`, `balance.py`, `contact_data.txt` |
| 6 | `simd/MANIFEST.txt`, `simd/results/` (`LOADS.txt`, `peak.txt`, `seg_bench_*`, `across_*`, `aosoa_*`, `board_*`, `radiate_r1.txt`, `perstring_r2.txt`, `padding.txt`, `ref1/`, `neonab1/`), `simd/prototypes/`, `simd/asm/`, `simd/x86/`, `simd/libs/`, `simd/profile/sample_typical.txt` |
