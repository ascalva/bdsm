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
dampers and pedals, a 16-segment bridge, an analytic orthotropic board stand-in, case noise,
MIDI, and the PM Piano plugin (VST3, AU, Standalone, generic editor). Done when T9, T18 and
the piano part of T19 pass and the plugin is tested in Live.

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

**Status: ADR-0002 accepted on 2026-12-05** (its section 11 has the answers; question 4,
T9's damped half, is pending). Built and merged: the contiguous-mode layout, the control
layer, the engine facade and PM Piano, and the floating-point rules. GitHub CI is green on
all 18 jobs at ae2c25d. Next: the piano itself, in the order of ADR-0002 section 8.4.

Answers that differ from ADR-0002's proposals: question 11 keeps one joint Newton over all
active contacts (ADR-0001 5.4 unchanged), for accuracy; question 8's 1 dB tolerance is a
parameter, so a tighter one later is a data change.

### ADR-0002 (accepted 2026-12-05): the M3 design

[docs/adr/0002-piano-assembly.md](adr/0002-piano-assembly.md): string sleep, the two-axis
bridge, high-band loading, top-octave sub-stepping, the benchmark gate, M3's scope against
DESIGN.md, the tests, and the questions in its section 10 (Q1-Q9 and Q11-Q13; Q10, the
plugin's identity, is settled as placeholders). It was assembled from verified designs and
then checked by two more reviewers (36 issues, all resolved). Its evidence is in
`artifacts/m3-design/` (gitignored). The main open decision is the budget (Q2): with the
strict sleep gate no string sleeps while anything sounds, so typical playing costs at
least all-awake, an estimated 88-99% of a core, against DESIGN.md's 70%.

### High-band FDN tail (ADR-0002 step I6) — done on `m3/fdn`, waiting for review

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

### Floating-point rules: explicit fused multiply-adds — done on `m3/fma`, waiting for review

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

---

## What M3 needed from this review — answered on 2026-12-01

- Open questions 2 and 10-12, and ADR-0001 9.5 and 9.6: see "M3 Piano v0" at the top.

## What M4 needs (recorded now)

- The tuning system from open question 1:
  - temperaments with a chosen tonic, Scala .scl/.kbm, and MTS-ESP
  - per-instrument tuning for piano keys, unison strings and drum heads
  - tune-by-partial stretch, and compensation for the bridge's effect on pitch
  - all of it through the existing tension-for-target-partial solve at control rate
