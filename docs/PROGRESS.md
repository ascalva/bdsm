# Progress

Milestone entries: status, tests with their numbers, benchmarks, open questions, renders to
listen to. Newest first. Machine for all numbers: Apple M2 Pro, macOS 27, Apple clang 21,
48 kHz unless noted.

Branch `milestone/m0-m2` holds M0-M2; `main` holds only the brief and CLAUDE.md. Nothing is
pushed (no remote is configured), so the GitHub Actions workflow has not run yet; the
local equivalents are in "CI status" below.

---

## Review checklist (start here)

1. Read [ADR-0001](adr/0001-numerical-core.md), especially section 9 (19 questions) and
   the three "amended during M1" notes. M0's definition of done says "ADR-0001 merged":
   it is committed on this branch and waits for your approval.
2. Listen (paths under `artifacts/m2/`, regenerate with
   `uv run python -m pmtools.render.ladders --out artifacts/m2`):
   - `ladder_C4.wav`, `ladder_A0.wav`, `ladder_C7.wav`: velocity 10, 30, 50, 70, 90, 110,
     127, one fresh key per take (no dampers yet), raw levels.
   - `ladder_C4_normalized.wav`: the C4 ladder loudness-normalized to the same LUFS, so
     only timbre changes. Spectrograms: `spectrograms/C4_v010.png` ... `C4_v127.png`,
     `spectrograms/ladder_C4_normalized.png`.
   - `takes/<note>_v<vel>.wav`: every take on its own; `features.md` / `features.json`:
     the numbers below for every take.
3. Answer the open questions at the end of this file.

---

## M2 Contact and first string — done, waiting for review

**Built**

- `core/include/pm/junctions/contact.hpp`: Hunt-Crossley contact in discrete-gradient
  form, no adhesion clamp, scalar Newton with two step variables (F when soft, log of the
  end compression when stiff), bracket safeguard, passive fallback, extrapolated warm
  start. Contacts run inside the cluster solve (ADR-0001 5.4).
- `core/include/pm/assemblies/string_key.hpp`: one key: 1-3 unison stiff strings, each a
  vertical and a horizontal Craig-Bampton polarization on one bridge segment of a lumped
  board (one overdamped mode), a rigid-body hammer with felt on both polarizations
  (direction tan θ = 0.05/0.95), backcheck, telemetry taps (force, compression, hammer
  velocity, Newton iterations, board velocity, bridge force, string pickup, energy,
  per-step audit).
- `core/src/piano_tables.cpp`: placeholder per-key defaults (string scaling, wound bass,
  hammer mass 11 g to 4.5 g, felt exponent 2.2 to 3.5, felt force at 1 mm).
- `bindings/python`: `StringKey` (float) and `StringKeyD` (double), spec structs,
  `default_piano_key`.
- `tools/pmtools/analysis/features.py`: contact intervals and duration, stiff-string
  partials, heterodyne phase-slope partial frequency and decay (0.012 cent on a synthetic
  A0 at 20 partials, 1e-7 cent after the 60 dB envelope gate), spectral centroid, EBU
  R128 loudness (pyloudnorm) and normalization.
- `pmrender` renders `string_key` scenes (`scenes/string_key_{a0,c4,c7}.json`), with
  `--telemetry out.npz` and `--hq` (2x internal rate, linear-phase decimation).
- `tools/pmtools/render/ladders.py`: the listening renders below.

**Tests** (ctest 29/29, pytest 25/25)

| Test | Result | Pass condition |
| --- | --- | --- |
| T3 energy balance with contacts | Catch2: A0, C4, C7 x 1 and 3 unison strings x velocity 10, 64, 127, all per-sample errors < 1e-9 (typical 2e-15), 0 Newton failures. pytest: same on A0/C4/C7 x 3 velocities, energy never rises after the contact | < 1e-9, zero non-convergences |
| T6 uncoupled string partials | worst 6e-5 cent (A0, C4, C7; every excited partial n <= 20; n = 8, 16 sit on the strike node at L/8) | < 0.5 cent |
| T7 C4 contact time | 4.21, 4.08, 3.40, 3.27, 3.19, 3.08, 2.98 ms at velocity 10 ... 127 | 1.5-5 ms, strictly decreasing |
| T8 velocity timbre, single string | C4 centroid ratio 1.91 (552 -> 1054 Hz); A0 2.06; C7 1.33 | >= 1.3 |
| Double decay | C4 velocity 90: first stage T60 2.3 s, aftersound T60 13.7 s | (diagnostic) |
| Hammer on a rigid wall | elastic felt: rebound speed equals impact speed to 1e-9; damped felt: restitution between 0.5 and 1 | (unit) |

**Contact aliasing (DESIGN.md risk table, "compare at M2")**: render at 48 kHz against
96 kHz decimated to 48 kHz, velocity 127.

| Note | Contact 1x / 2x | Band level difference 1x - 2x |
| --- | --- | --- |
| C4 | 2.979 / 2.969 ms | within +-0.8 dB from 250 Hz to 16 kHz |
| C7 | 1.063 / 1.094 ms | +2.3 dB at 2-4 kHz, +8.4 dB at 8-12 kHz, -5.6 dB at 12-16 kHz |

C4 is resolved at 48 kHz. The top octave is not: its ff contact lasts about 50 samples.

**Feature table of the ladders** (`artifacts/m2/features.md`)

| note | vel | v [m/s] | contact [ms] | F peak [N] | peak [dBFS] | LUFS | centroid [Hz] |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A0 | 10 | 0.61 | 3.08 | 7.3 | -25.9 | -48.1 | 274 |
| A0 | 127 | 6.00 | 1.92 | 109.7 | -4.4 | -28.3 | 637 |
| C4 | 10 | 0.61 | 4.21 | 4.2 | -35.6 | -50.8 | 511 |
| C4 | 70 | 1.97 | 3.27 | 14.9 | -23.6 | -40.1 | 778 |
| C4 | 127 | 6.00 | 2.98 | 47.9 | -13.9 | -30.6 | 1079 |
| C7 | 10 | 0.61 | 1.88 | 7.6 | -42.5 | -inf (below the R128 gate) | 1014 |
| C7 | 127 | 6.00 | 1.06 | 111.0 | -17.6 | -39.0 | 2597 |

**Benchmarks** (release)

| Benchmark | Time | Share of one core at 48 kHz |
| --- | --- | --- |
| C4 key, 1 string (2 x 44 modes), hammer, board | 250 ns/sample | 1.2% |
| C4 key, 3 unison strings | 576 ns/sample | 2.8% |
| C4 key, 1 string capped at 40 modes (Cortex-M7 target size) | 249 ns/sample | 1.2% |
| Warm contact solve | 66 ns | |

---

## M1 Modal core — done

**Built**: `mode_design` (pole matching from eps_i = 1 - z_i for resonant, real-pole,
physical and rigid-body modes), `ModalBank<T>` (struct-of-arrays arena memory,
decay-separated delta form, ports, Y0, flow_free, apply, energy, per-step audit, sleep
and wake, fused vectorized kernels), `CBString<T>` (Craig-Bampton fixed-interface modes
plus static constraint mode, hybrid relation), stiff-string mode tables, `Cluster<T>`
(strings eliminated onto host ports through (I + Y Z)^-1, effective solver-port
admittance, rigid and spring-damper junctions by Cholesky, contacts), dense LA helpers,
energy audit harness.

**Tests**

| Test | Result | Pass condition |
| --- | --- | --- |
| T1 modal bank accuracy | float32: worst 0.0005 cent and 0.06% T60 over 20 Hz to 0.45 fs, T60 0.05-60 s, at 44.1, 48 and 96 kHz; double: 4.5e-9 cent, 1.4e-9 % | 0.1 cent, 1% |
| T2 energy conservation | drift 1.2e-14 over 10 s (board host, 2 CB strings, rigid and spring junctions, lossless); per-step balance 1.9e-15 | 1e-7 |
| T4 stability fuzz | 1000 scenes in default ctest: 989 run (11 rejected redundant rigid topologies), 0 non-finite, 0 energy-bound violations (worst excess 1.6e-5 of the scale, float), 11.9 M active contact steps; 98 double scenes: per-step balance 6.2e-12 on converged steps. Full 10k run: see "CI status" | no NaN/Inf, energy bounded by input |
| T5 real-time safety | 0 allocations in 20 000 cluster steps (operator new hook), contact exercised; RealtimeSanitizer: see "CI status" | zero allocations, RTSan clean |
| Craig-Bampton check | ideal string on a free mass (mu L / M = 0.5): 7 lowest modes within 1 cent of the roots of tan z = beta / z | (unit) |
| Port contract | flow_end = flow_free + Y0 e to 1e-13; Y0 symmetric PSD | (unit) |
| Sleep and wake | sleeps 50 ms (+-2 control periods) after falling below threshold; zero flows, Y0 unchanged; ignores sub-threshold effort; wakes on a kick | (unit) |

**Benchmarks — modes per sample per core** (release, float, one bank, two ports)

| Bank | Time per sample | Modes per sample per core at 48 kHz |
| --- | --- | --- |
| 4096 modes | 1.75 us | ~48 900 |
| 1024 modes | 479 ns | ~44 500 |
| 96 modes | 63 ns | ~31 700 |
| 48 modes | 38 ns | ~26 100 |
| 16 modes | 27 ns | ~12 400 |
| 300 modes, 16 ports (board) | 698 ns | |
| double, 1024 modes | 741 ns | ~28 800 |

**Bridge cluster at piano scale** (DESIGN.md risk "benchmark at M1 and M3"): 230 strings x
2 polarizations (48-mode cap, 14 166 modes in all) on 16 segments of a 300-mode board, no
active contacts: **35.1 us per sample = 168% of one core** with every string awake. The
modes alone would take about 6 us; the rest is per-bank call overhead of 460 small banks.
See open question 2.

---

## M0 Scaffold — done (CI not yet run on GitHub)

- CMake presets `dev`, `release`, `double`, `asan`, `rtsan`, `macos-universal`,
  `embedded-m7`; header check compiled with `-fno-exceptions -fno-rtti`.
- `.github/workflows/ci.yml`: lint (clang-format, ruff, clang-tidy), build-test matrix
  (macOS universal and x86_64, Windows MSVC, Linux clang and gcc), ASan/UBSan, RTSan
  (clang 20 from apt.llvm.org), double audits, Cortex-M7 compile and size report,
  Python tests and reference renders, benchmarks (report-only on hosted runners), nightly
  10k fuzz.
- uv environment on Python 3.12; scikit-build-core + pybind11 module `pmcore`; Catch2
  3.16.1 and Google Benchmark 1.10.0 by FetchContent with pinned hashes.
- `pmrender scenes/silence.json --out artifacts/silence.wav` writes one second of
  stereo silence (tested).

---

## CI status (local equivalents; GitHub Actions has not run)

`scripts/ci_local.sh` runs the jobs a Mac can run, each in its own build tree:

| Job | Result |
| --- | --- |
| apple (dev preset, -Werror) | pass: ctest 29/29 |
| gcc (Homebrew gcc 16, -Werror) | PENDING |
| asan (Homebrew clang 23, ASan + UBSan, Debug) | PENDING |
| rtsan (Homebrew clang 23, RealtimeSanitizer) | PENDING |
| double (PM_DOUBLE=ON) | PENDING |
| universal (arm64 + x86_64; x86_64 tests under Rosetta) | PENDING |
| python (pytest, ruff, clang-format check) | PENDING |
| embedded-m7 | not run: no arm-none-eabi-gcc here. The firmware smoke (a 40-mode key in a 64 KB static arena) builds and runs on the host with `-DPM_EMBEDDED=1 -fno-exceptions -fno-rtti`. |
| fuzz-full (T4, 10 000 scenes) | PENDING |

---

## Open questions

ADR-0001 section 9 has 19; the new ones from M1-M2 are first.

1. **Polarization detune (new parameter).** With identical frequencies, the combination
   of the two polarizations that does not move the bridge is an exact dark mode, so the
   aftersound never reaches the board (C4: one decay at T60 2.3 s). A 0.3 cent offset of
   the horizontal polarization gives the two-stage decay (aftersound T60 13.7 s). It is
   now `polarization_detune_cents`, default 0.3 in the piano table. Keep it as a user
   control, or switch to a separate horizontal bridge degree of freedom (ADR 9.5)?
2. **Piano-scale cost: 168% of a core against the 70% budget** (pedal down, every string
   awake). Per-bank overhead dominates. Proposal for M3: the plan compiler lays out all
   strings' modes contiguously and the per-sample kernels run segmented reductions over
   that one array, so the 460 small banks become one stream. Expect about 3x. Sleep
   (implemented, not yet enabled in assemblies) covers typical playing.
3. **Top-octave contact at 48 kHz.** The C7 ff contact (1.06 ms, about 50 samples) is
   under-resolved: high-partial levels move by up to 8 dB against a 96 kHz render.
   Options: run the top octave's keys at 2x internally (they have few modes, so it is
   cheap), or accept it. HQ mode as specified covers offline bounces only.
4. **Placeholder physics.** String scaling, felt (alpha, force at 1 mm, damping), hammer
   masses and the lumped board are literature-scale guesses until M10. Consequences:
   C4 contact time runs 4.2 -> 3.0 ms where DESIGN.md expects about 4 -> 2 ms; C7 is
   about 10 LU quieter than A0 at the same velocity; A0's fundamental has a single decay
   (the board is stiffness-controlled at 27.5 Hz).
5. **CI host.** DESIGN.md says GitHub Actions; your other projects use GitLab with
   semantic-release (ADR 9.16). Which remote should this repo get?
6. **Dependencies DESIGN.md implies but does not name**: numpy, scipy, matplotlib (PNG
   spectrograms), jsonschema (scene validation), the clang-format 23.1.5 wheel (pinned so
   formatting matches everywhere). OK to keep?
7. **Newton non-convergence policy** (ADR 9.18, 9.19): passive fallback instead of "keep
   the last iterate", and T4 reports the count (0.009% of its random contact steps)
   rather than failing on it. T3 requires zero and gets zero.
8. **Embedded cycle budget.** The 40-mode key runs at 1.2% of an M2 Pro core; a
   480 MHz Cortex-M7 has to be measured on hardware (DESIGN.md target: 50%).

---

## What M3 needs from this review

Answers to open questions 1-3 (they shape the 16-segment board and its budget) and to
ADR-0001 9.5 and 9.6 (horizontal bridge and board high-band loading).
