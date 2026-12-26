# Bounded Dissipative Solver and Modeler (BDSM): working rules for Claude Code

Source of truth: docs/DESIGN.md. Its decisions change only through an ADR in
docs/adr/NNNN-title.md that I approve.

## Before you code
- Read docs/DESIGN.md and the latest docs/PROGRESS.md.
- Work one milestone at a time. At its end, update PROGRESS.md and wait for review.
- Ask before changing the port or junction contract, the mode discretization,
  contact laws or plugin targets, and before adding a dependency DESIGN.md does not name.

## Core rules (core/)
- C++20, no dependencies, no JUCE, no exceptions or RTTI, no allocation after plan compile.
- Audio path: no locks, syscalls, logging or I/O, except one worker wake per block on the audio thread for each group of workers (a second group only with the live board, ADR-0012), at most one park per block on each worker and, on macOS, the workers' workgroup calls, of ADR-0003. Mark process functions [[clang::nonblocking]].
- SI units with suffixes (freq_hz, mass_kg). double in the audio path and for coefficients
  (decided 2026-12-07; it replaces "float in the audio path", and ADR-0003 carries the DESIGN.md text).
- Store mode state as physical (q, q_dot), never as direct-form filter memories.
- No unit delays inside a cluster.
- Every resonator, exciter and junction: energy or power reporting, unit tests, a benchmark.

## Code documentation
- Document code as docs/CODE-DOCS.md says, after my mind palace project, so I can read a file
  top to bottom and understand what happens: a header (OBJECT, INVARIANT, ENFORCED, SEE) and an
  overview of the model, the math and the flow on every file; section banners; a doc on every type,
  field and function; a "why" comment at every step that is not plain from the code.
- New or changed code is documented in the same commit, and its docs must be true to the code.

## Evidence
- Never claim a sound is right without numbers from tools/analysis.
- Put WAVs and spectrogram PNGs for listening in artifacts/ (gitignored) and list them in PROGRESS.md.
- Run ctest and pytest before every commit. Keep CI green. Small commits, clear messages.
- For any DSP change, benchmark before and after and put both numbers in the commit message.

## Commands
- Build: cmake --preset dev && cmake --build --preset dev
- Test: ctest --preset dev && uv run pytest
- Render: uv run bdsmrender scenes/<scene>.json --midi <file>.mid --out artifacts/<name>.wav

## PROGRESS.md entries
Milestone, status, tests with their numbers, benchmarks, open questions, renders to listen to.
