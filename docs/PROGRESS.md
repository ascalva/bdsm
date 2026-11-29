# Progress

Milestone entries: status, tests with their numbers, benchmarks, open questions, renders to
listen to. Newest first. Machine for all numbers: Apple M2 Pro, macOS 27, Apple clang 21,
48 kHz unless noted.

Branch `milestone/m0-m2` holds M0-M2 and the fixes from the M2 review. `main` holds only the
brief and CLAUDE.md. Both are pushed to the private GitHub repository `ascalva/pm-engine`.
GitHub Actions has run once, on the pre-fix commit 741f96d (see "CI status").

---

## Review checklist (start here)

1. Read [ADR-0001](adr/0001-numerical-core.md).
   - Read section 9 (22 questions), the "amended during M1" notes, and the sections
     amended during and after the M2 review: 2.3, 3.3, 3.4, 5.4, 7 and 8.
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
     A/B listening. The audible change is pitch: the first partials are now
     equal-tempered. C7 drops by 10.4 cents (open question 3).
3. Answer the open questions at the end of this file. Questions 1-7 came out of the M2
   review.

---

## M2 review: adversarial review and fixes — done, waiting for review

**Process.**
- Six reviewers each took one dimension of the M0-M2 code: modes, Craig-Bampton,
  junctions and contacts, real-time/portability/build, test validity, and assembly/Python.
- Two skeptics then checked every non-nit finding. One tried to reproduce it, the other
  to refute it.
- A completeness critic closed the review.
- Result: 50 findings. 34 confirmed, 10 disputed, 6 nits, plus 3 from the critic.
- Five agents fixed them in parallel, each in its own git worktree with disjoint files:
  the contact solver, sleep and Craig-Bampton, CI and build, Python tools, and the piano
  key and tables.
- Their branches are merged on `milestone/m0-m2`. Every fix has a test that fails before
  it, unless noted.
- A second adversarial pass then verified the merged fixes (results below).

**What changed**

| Area | Findings | Change | Evidence |
| --- | --- | --- | --- |
| Scalar contact solve | conf11, conf13, crit01 | Classifies the root's side of x = 0 before Newton, so a release from d0 > 0 no longer stalls in log x and reports convergence. Converges only on a finite step whose residual agrees with it. Takes the log-x step only when the felt's elastic slope dominates its damping. | Reviewer sampler: 29 457 false convergences in 709 744 solves -> 0. Overflow input: F = 0 with 0.47 J created -> the root. Damped felt (lambda 0.5-1.0) on keys 88-108: 16 failures -> 0. 120 000 random problems: 0 false convergences. |
| Multi-contact solve | conf12, disp03 | Convergence is judged on the joint residual with every contact's final force. A selective scalar pass is followed by a safeguarded joint Newton (LU of I + diag(Phi')(T/2)B, Armijo backtracking, projection onto F >= 0). The old solve stopped 8-sweep Gauss-Seidel with non-passive forces. | Two stiff walls on one light port: 2 237 and 47 997 failed steps, creating up to 173 E0 -> 0 failures, balance 1e-16. C4 unison-3 strike window 29% cheaper. |
| Energy audits | disp07, conf22 | Each contact's actual work F dd - dV is audited, so passivity is checked on every step, unconverged ones included. The T4 bound is now tol (E0 + W+) + 100 eps sum G. The old 1e-3 sum G let 100x energy growth pass. fuzz-full also runs the double criterion on all 10 000 scenes. | Reviewer cases: negative dampers score 24-567x the new bound, and every pole growth of 2% or more fails (up to 596x; a 1% growth passes, as tol = 1e-2 allows). Defect-free twins score at most 6.3e-4. |
| Validation | conf14, conf07, conf29 | Setters check and return Status. ContactLaw::valid() requires finite parameters. add_string rejects bad ports. StringKey::init validates every spec field and names the bad one. Python raises ValueError naming the field. | A negative damper or felt damping is refused (it used to gain energy). unison = 100000 gave SIGBUS -> ValueError. |
| Sleep | conf00/01/02/03/05/24, nits00 | In a cluster, sleep is refused for string banks, hosts with strings and banks with a rigid port; string sleep is M3 work (proposal in ADR 8). A sleeping bank wakes on any nonzero effort, so no effort is dropped. Per-port quiet thresholds use the corrected sqrt(2 E/(T Y0_pp)). Sleep comes after at least 50 ms of observed quiet. | Reviewer scenes that broke the audit by up to 4e-2 per step can no longer occur. Cluster sleep/wake test: worst per-step balance 6.3e-16. |
| Craig-Bampton | conf04/06/08/09/20, disp01/02 | prepare() requires a positive definite CB mass matrix. required_bytes is exact for bridge-only strings. Cluster::sync_boundaries() puts string ends on a host moved directly. New tests pin G against the constraint-mode series and check causality. | Indefinite mass matrix: NaN in 12.5 ms -> refused. The reviewers' sign and psi mutants now fail two tests. |
| Piano key | crit00, conf30, crit02 | A restrike moves the one rigid hammer and keeps the unison strings' offsets (it used to reset each contact). The table tunes the stiff first partial to equal temperament. Keys whose fundamental is not below 0.45 fs are refused. | Restrike on ringing C4 unison 3: per-string impulses [4.43, 0.67, 5.05] -> [3.01, 2.50, 3.64] mN s, equal to a rigid-hammer reference. Worst f1 error 16.4 cents (C8) -> 6e-13. |
| CI and build | conf15/16/17/19/21/23, disp04, nits04 | ccache only in jobs that install it; pipefail on every step. MSVC: _aligned_malloc and _CRT_SECURE_NO_WARNINGS. windows-msvc uses Ninja with the MSVC developer environment. -Wfunction-effects under clang. T5 covers the key's strike, process and telemetry. The piano-scale core-share counter is fixed. No PIC for embedded. | First Actions run: the 5 ccache jobs and windows-msvc failed exactly as predicted. |
| Python tools | conf10/18/25/26/27/28/31/32/33, disp06/08/09 | MIDI tempo sort. MIDI-length renders. Telemetry npz records fs. key.spec returns a copy. Per-key mutex. The double-precision build imports. Schema ships as package data, with hand validation when jsonschema is missing. T6 is checked against independently computed mu, f0, B. T8 runs on A0, C4, C7. | pytest 25 -> 134. |

Not changed:
- disp00, accepted and documented in ADR 2.3: pole matching keeps the poles of heavily
  damped physical modes exact but scales their impedance level. The M2 board's mobility is
  2% high.
- disp05, not a bug: the benchmark job has no baseline before the first CI run on a
  stable runner.

**Second adversarial pass** (verification of the merged fixes): see "Verification" at the
end of this section once it lands.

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
  - A joint Newton for several active contacts.
- `core/include/pm/assemblies/string_key.hpp`: one key.
  - 1-3 unison stiff strings. Each has a vertical and a horizontal Craig-Bampton
    polarization on one bridge segment of a lumped board (one overdamped mode).
  - A rigid-body hammer with felt on both polarizations (direction tan θ = 0.05/0.95),
    and a backcheck.
  - Geometry-preserving restrikes.
  - Spec validation (StringKey::invalid_field).
  - Telemetry taps: force, compression, hammer velocity, Newton iterations, board
    velocity, bridge force, string pickup, energy, and the per-step audit.
- `core/src/piano_tables.cpp`: placeholder per-key defaults.
  - String scaling, with the first partial equal-tempered (A4 = 440 Hz).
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
- `pmrender` renders `string_key` scenes (`scenes/string_key_{a0,c4,c7}.json`).
  - `--midi` extends the render to cover the file.
  - `--telemetry out.npz` records its sample rate.
  - `--hq` renders at 2x internally with linear-phase decimation.
- `tools/pmtools/render/ladders.py`: the listening renders below.

**Tests** (ctest 64/64, pytest 134/134)

| Test | Result | Pass condition |
| --- | --- | --- |
| T3 energy balance with contacts | M2 key: A0, C4, C7 x 1 and 3 unison strings x velocity 10, 64, 127: every per-sample error < 1e-9 (typically 2e-15), 0 Newton failures. Treble with damped felt (keys 88-108, velocity 64/100/127, lambda 0.1/0.5/1.0, unison 1 and 3): 0 failures, balance <= 1.2e-15 (16 failures and 9e-3 before the review fix). pytest: one string on A0/C4/C7 x 3 velocities plus C4 unison 3; energy never rises after the contact | < 1e-9, zero non-convergences |
| T6 uncoupled string partials | worst 4.4e-5, 3.9e-5, 6.0e-5 cent (A0, C4, C7), against n f0 sqrt(1 + B n^2) with mu, f0 and B computed in the test from the physical inputs. The engine's own values agree to 1e-12. Every excited partial n <= 20 is checked; n = 8 and 16 sit on the strike node at L/8 | < 0.5 cent |
| T7 C4 contact time | 4.21, 4.08, 3.40, 3.27, 3.19, 3.08, 2.98 ms at velocity 10 ... 127 | 1.5-5 ms, strictly decreasing |
| T8 velocity timbre, single string | centroid ratio A0 2.06, C4 1.90 (551 -> 1048 Hz), C7 1.32; all three asserted | >= 1.3 |
| Double decay | C4, one string, velocity 90: first stage T60 2.30 s, aftersound T60 13.2 s. With 3 strings, the ±1 cent unison beat (6.6 s period) dominates the fit windows | (diagnostic) |
| Hammer on a rigid wall | elastic felt: rebound speed equals impact speed to 1e-9. Damped felt: restitution between 0.5 and 1. Contact work is passive on every step | (unit) |
| Restrike geometry | a restrike of a ringing unison-3 key keeps the strings' offsets; per-string impulses match a rigid-hammer reference to 1e-9 | (unit) |
| Tuning | every default key's first partial within 0.01 cent of equal temperament at 48 kHz (worst 6e-13); every key builds at 44.1, 48 and 96 kHz | (unit) |

**Contact aliasing (DESIGN.md risk table, "compare at M2")**: a 48 kHz render against a
96 kHz render decimated to 48 kHz, velocity 127.

| Note | Contact 1x / 2x | Band level difference 1x - 2x |
| --- | --- | --- |
| C4 | 2.979 / 2.969 ms | within +0.8/-0.6 dB from 250 Hz to 16 kHz |
| C7 | 1.083 / 1.094 ms | +2.3 dB at 2-4 kHz, +8.2 dB at 8-12 kHz, -5.5 dB at 12-16 kHz |

C4 is resolved at 48 kHz. The top octave is not: its ff contact lasts about 52 samples.

**Feature table of the ladders** (`artifacts/m2/features.md`, rendered after the review)

| note | vel | v [m/s] | contact [ms] | F peak [N] | peak [dBFS] | LUFS | centroid [Hz] |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A0 | 10 | 0.61 | 3.08 | 7.3 | -25.9 | -48.1 | 274 |
| A0 | 127 | 6.00 | 1.92 | 109.7 | -4.4 | -28.3 | 637 |
| C4 | 10 | 0.61 | 4.21 | 4.2 | -35.6 | -50.8 | 512 |
| C4 | 70 | 1.97 | 3.27 | 14.9 | -23.6 | -40.1 | 778 |
| C4 | 127 | 6.00 | 2.98 | 47.9 | -13.9 | -30.6 | 1079 |
| C7 | 10 | 0.61 | 1.88 | 7.6 | -42.5 | -inf (below the R128 gate) | 1032 |
| C7 | 127 | 6.00 | 1.08 | 110.3 | -17.6 | -39.0 | 2589 |

**Benchmarks** (release; at 140f0e4, with dcd5a60 before the review fixes in brackets)

| Benchmark | Time | Share of one core at 48 kHz |
| --- | --- | --- |
| C4 key, 1 string (2 x 44 modes), hammer, board | 224 ns/sample (244) | 1.1% |
| C4 key, 3 unison strings | 536 ns/sample (602) | 2.6% |
| C4 key, 1 string capped at 40 modes (Cortex-M7 target size) | 220 ns/sample (240) | 1.1% |
| Warm contact solve | 61.0 ns (69.1) | |
| C4 unison-3 strike window (strike + 192 samples) | 1328 ns/sample (1872) | |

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
  - contacts with a joint Newton
- Dense linear-algebra helpers and the energy audit harness.

**Tests**

| Test | Result | Pass condition |
| --- | --- | --- |
| T1 modal bank accuracy | float32: worst 0.0005 cent and 0.062% T60 over 20 Hz to 0.45 fs, T60 0.05-60 s, at 44.1, 48 and 96 kHz. double: 4.5e-9 cent, 1.4e-9 % | 0.1 cent, 1% |
| T2 energy conservation | drift 1.2e-14 over 10 s (board host, 2 CB strings, rigid and spring junctions, lossless); per-step balance 1.9e-15 | 1e-7 |
| T4 stability fuzz | default ctest, float: 995 of 1000 scenes run (5 redundant rigid topologies rejected), 0 non-finite, 0 energy-bound violations, worst excess 2.2e-3 of the bound, 19.1 M active contact steps, 48 counted Newton failures. Banks have up to 16 ports, scenes up to 3 contacts. Double, 100 scenes: worst 4.7e-8 of the bound, per-step balance 6.6e-15 on converged steps, contact passivity -2.5e-16, 1 unconverged step. fuzz-full (10 000 float and 10 000 double scenes): 0 non-finite, 0 violations, worst 2.3e-2 (float) and 1.2e-2 (double) of the bound, balance 6.9e-13, passivity -5.1e-16 (details in "CI status") | no NaN/Inf, energy bounded by input |
| T5 real-time safety | 0 allocations under an operator new hook in 20 000 cluster steps (contact, rigid junction, spring-damper), and over 1 s of the C4 unison-3 key (two strikes, process with every telemetry tap, audited process). RealtimeSanitizer clean on the same tests (rtsan preset, Homebrew clang 23) | zero allocations, RTSan clean |
| Contact solver | 120 000 random problems over the fuzz law ranges against bisection: 0 false convergences, 5 575 (4.6%) not converged in 6 iterations (counted, passive fallback) | (unit) |
| Craig-Bampton check | an ideal string on a free mass (mu L / M = 0.5): the 7 lowest modes are within 1 cent of the roots of tan z = beta / z. G_i matches the analytic constraint-mode series to 1e-12. An interior impulse reaches the bridge no earlier than the wave travel time (precursor 0.9%). Indefinite mass matrices are refused | (unit) |
| Port contract | 1-16 ports x 12 and 37 modes, float and double: flows match a double reference, f+ = flow_free + Y0 e, Y0 symmetric and PSD (Cholesky) | (unit) |
| Sleep and wake | at 48 kHz, sleeps at >= 50 ms and < 50 ms + 1 control period of observed quiet. A wake is bit-identical to an awake bank at rest. Cluster sleep and wake under the T3 audit: worst per-step balance 6.3e-16. Refused for string banks, hosts and rigid-port banks | (unit) |

**Benchmarks: modes per sample per core** (release, float, one bank, two ports; at 140f0e4)

| Bank | Time per sample | Modes per sample per core at 48 kHz |
| --- | --- | --- |
| 4096 modes | 1.77 us | ~48 200 |
| 1024 modes | 457 ns | ~46 700 |
| 96 modes | 55 ns | ~36 400 |
| 48 modes | 35 ns | ~28 600 |
| 16 modes | 24 ns | ~13 900 |
| 300 modes, 16 ports (board) | 706 ns | |
| double, 1024 modes | 760 ns | ~28 100 |

**Bridge cluster at piano scale** (DESIGN.md risk "benchmark at M1 and M3"):
- Setup: 230 strings x 2 polarizations (48-mode cap, 14 166 modes in all) on 16 segments
  of a 300-mode board, with no active contacts.
- Result: **35.6 us per sample, 171% of one core**, with every string awake. The
  benchmark's core_share_48k counter now reads 1.71.
- The modes alone would take about 6 us; the rest is per-bank call overhead across 460
  small banks. See open question 8.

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
  - Python tests and reference renders
  - benchmarks (report-only on hosted runners) with a counter check
  - nightly 10k fuzz
- uv environment on Python 3.12; scikit-build-core + pybind11 module `pmcore`. Catch2
  3.16.1 and Google Benchmark 1.10.0 come by FetchContent with pinned hashes.
- `pmrender scenes/silence.json --out artifacts/silence.wav` writes one second of stereo
  silence (tested).

---

## CI status

**Local** (`scripts/ci_local.sh`, each job in its own build tree, at 140f0e4):

| Job | Result |
| --- | --- |
| lint (clang-format, ruff, clang-tidy) | pass; clang-tidy 23 warns on checks newer than CI's clang-tidy 18 (style, 0 errors) |
| apple (dev preset, -Werror, -Wfunction-effects) | pass: ctest 64/64 |
| gcc (Homebrew gcc 16, -Werror) | pass: ctest 64/64 |
| asan (Homebrew clang 23, ASan + UBSan, Debug; T4 at 300 scenes) | pass: ctest 63/63 in 582 s |
| rtsan (Homebrew clang 23, RealtimeSanitizer, -Werror) | pass: ctest 63/63, T5 included |
| double (PM_DOUBLE=ON) | pass: ctest 63/63 |
| universal (arm64 + x86_64, -Werror; x86_64 tests under Rosetta) | pass: ctest 64/64 (arm64); all 7 test binaries pass under Rosetta |
| python (pytest, reference renders) | pass: pytest 134/134 |
| embedded-m7 | not run here (no arm-none-eabi-gcc). A host stand-in toolchain with `-DPM_EMBEDDED=1 -fno-exceptions -fno-rtti` builds and runs the firmware smoke (a 40-mode key in a 64 KB static arena, 11.5 KB used) with no vtable or heap symbols |
| fuzz-full (T4, 10 000 float and 10 000 double scenes) | pass in 879 s. Float: 9 902 scenes (98 rejected), 0 non-finite, 0 energy violations, worst excess 2.3e-2 of the bound, 182.5 M active contact steps, 756 counted Newton failures. Double: 9 928 scenes, worst 1.2e-2 of the bound, per-step balance 6.9e-13 on converged steps, contact passivity -5.1e-16 on every step, 1 660 unconverged steps in 185.0 M |

**GitHub Actions.** The first run was on the pre-fix commit 741f96d.
- Passed (8 jobs): build-test on macOS universal, macOS x86_64, Linux clang and Linux gcc;
  sanitizers; rtsan; double-audits; and fuzz-full (skipped on push).
- Failed (6 jobs): lint, python (both OSes), bench and embedded-m7, all at configure with
  'ccache: not found', as review finding conf15 predicted.
- Also failed: windows-msvc, because windows-2025 has no Visual Studio 2022.
- All of these are fixed on this branch; the next push runs them again.

---

## Open questions

ADR-0001 section 9 has 22. Questions 1-7 below came out of the M2 review; 8-15 are from
M1-M2.

1. **Tuning: exact equal temperament or a stretch?** The table now tunes each string's
   first partial exactly; it used to tune the flexible-string f0.
   - The old tuning left the treble sharp: A4 +0.8, C7 +10.4 and C8 +16.4 cents. That
     acted as an accidental stretch, with none in the bass.
   - Exact first partials make treble octaves beat faster: per a review verifier, the
     C6-C7 octave beat goes from 3.7 to 12.3 Hz.
   - DESIGN.md: "Stretch tuning comes from inharmonicity. Option: tune each note by a
     chosen partial", which is M4 work. Keep exact first partials until M4, or restore f0
     tuning?
2. **Sleep scope (ADR 8).** M2 lets only plain banks with no strings and no rigid ports
   sleep, so audits stay exact. String sleep, which the piano budget needs, is an M3
   proposal written in ADR 8 for your decision:
   - a reduced boundary model while asleep
   - host blocks rebuilt at control rate
   - a host and its strings sleep only as a group
   - a look-ahead wake before a hammer closes
   - strings on a moving bridge stay awake, so sympathetic resonance is never cut
3. **T4 bound on impulse steps (ADR 9.22).** One fuzz scene with near-redundant rigid rows
   rounds to 1165 eps G on its impulse step, 11.6x the specified bound. Each impulse
   step's residual is therefore exempt, capped at tol times that step's scale. Confirm, or
   choose a larger constant (about 1e4 would pass today).
4. **Multi-contact non-convergence (ADR 9.20).** A single contact has a passive fallback.
   Two or more contacts that fail the joint solve keep the last iterate, and the step is
   counted. T3 and the regression scenes require zero such steps; the double T4 checks
   each contact's actual work on them (worst -5.1e-16). Add a passive non-negative
   least-squares fallback?
5. **Scalar-solve refinements beyond the review (ADR 9.21).** Three changes, each measured
   on 120 000 problems:
   - a log-log slope gate on the log-x step
   - a Newton step from the clamp boundary
   - a secant cold start
   Non-convergence fell from 34% to 4.6%. OK to keep?
6. **T8 on the placeholder table.** C7 passes with a 1.7% margin because the test strikes
   at sample 0, where the Welch window weights the attack near zero. With a 10 ms lead-in
   C7 measures about 1.97. Untested keys 74-76 and 88-93 fall below 1.3 (as low as 1.03).
   Add a lead-in to T8 now, or wait for the M10 calibrated table?
7. **Heavily damped physical modes (ADR 2.3).** Pole matching keeps the poles exact but
   scales the impedance level by about tanh(x)/x. The M2 board is 2% off; a damper-like
   element would be 10x off. Accept for the board and check future tables by mobility, or
   plan a mass-corrected design in an ADR?
8. **Piano-scale cost: 171% of a core against the 70% budget** (pedal down, every string
   awake). Per-bank overhead dominates.
   - Proposal for M3: the plan compiler lays out all strings' modes contiguously, and the
     per-sample kernels run segmented reductions over that one array. The 460 small banks
     become one stream; expect about 3x.
   - String sleep (question 2) covers typical playing.
9. **Polarization detune (new parameter).** With identical frequencies, the combination of
   the two polarizations that does not move the bridge is an exact dark mode, so the
   aftersound never reaches the board.
   - A 0.3 cent offset of the horizontal polarization gives the two-stage decay, with T60
     2.30 s then 13.2 s on one C4 string.
   - It is `polarization_detune_cents`, default 0.3.
   - Keep it as a user control, or switch to a separate horizontal bridge degree of
     freedom (ADR 9.5)?
10. **Top-octave contact at 48 kHz.** The C7 ff contact (1.08 ms, about 52 samples) is
    under-resolved: high-partial levels move by up to 8 dB against a 96 kHz render. Run the
    top octave's keys at 2x internally (cheap, few modes), or accept it? HQ mode as
    specified covers offline bounces only.
11. **Placeholder physics.** String scaling, felt (alpha, force at 1 mm, damping), hammer
    masses and the lumped board are literature-scale guesses until M10. Consequences:
    - C4 contact time runs 4.2 -> 3.0 ms, where DESIGN.md expects about 4 -> 2 ms.
    - C7 is about 10 LU quieter than A0 at the same velocity.
    - A0's fundamental has a single decay (the board is stiffness-controlled at 27.5 Hz).
    - Tension halves across the bass break (F#2 1036 N, G2 502 N).
12. **CI host.** Answered: GitHub, private repository for now. Your other projects use
    GitLab with semantic-release; say if this one should follow them later.
13. **Dependencies DESIGN.md implies but does not name.** Keep these?
    - Python: numpy, scipy, matplotlib (PNG spectrograms), jsonschema (scene validation;
      optional at runtime now), and the clang-format 23.1.5 wheel (pinned so formatting
      matches everywhere).
    - CI actions: hendrikmuhs/ccache-action, ilammy/msvc-dev-cmd, astral-sh/setup-uv.
14. **Newton non-convergence policy** (ADR 9.18, 9.19). A single contact gets a passive
    fallback instead of "keep the last iterate". T4 reports the count (48 of 19.1 M active
    contact steps in the default float run) rather than failing on it. T3 requires zero and
    gets zero.
15. **Embedded cycle budget.** The 40-mode key runs at 1.1% of an M2 Pro core. A 480 MHz
    Cortex-M7 has to be measured on hardware (DESIGN.md target: 50%).

---

## What M3 needs from this review

- Answers to open questions 1, 2 and 8-10, which shape the full keyboard, the 16-segment
  board and its budget.
- Decisions on ADR-0001 9.5 and 9.6: the horizontal bridge, and board high-band loading.
