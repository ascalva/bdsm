# Code documentation

How the code of the Bounded Dissipative Solver and Modeler (BDSM) is documented. The goal: you can
open any file, read it top to bottom, and understand what it models, what each part does, why it is
written the way it is, and what must not change. The model is the user's mind palace project: a
header block on every file, an overview that teaches, section banners, a doc on every type, field
and function, and a "why" comment at every step a reader could not work out alone. Section 10 says
what the code itself must be like, and what a script checks.

The user, 2026-12-19: "i expect code docs like in mind palace, so that i can read through and
clearly understand what happens in the code".

The worked example is core/include/bdsm/resonators/modal_bank.hpp: read it beside this page.

## 1. Every file opens with a header block

It says what the file is, what must always hold, and what keeps that true. The fields are short;
the overview below them does the teaching.

C++ (the title line, `// -- Area / Name: summary ---`, runs to the column limit, 110):

```cpp
#pragma once
// -- Resonators / ModalBank: one vibrating body as a sum of damped modes, with ports ------------------------
// OBJECT:    one linear vibrating body (a string, a soundboard, a hammer's mass, a case) as N
//            independent damped modes in physical state (q, v), with P ports: the points where other
//            parts push on it (efforts e) and read its velocity (flows f).
// INVARIANT: the state is physical, (q, v) per mode, never filter memories; f+ = flow_free + Y0 e
//            exactly (an identity of the update; in floating point, to rounding); the per-sample
//            functions never allocate, lock or call the system (BDSM_NONBLOCKING).
// ENFORCED:  structural (the dynamic state is the q and v columns); test: test_modal_bank.cpp (the
//            port contract, the per-step energy balance in double, sleep), test_simd.cpp (the
//            kernels, bit for bit); static: BDSM_NONBLOCKING, by -Werror=function-effects in the tests
//            wherever the compiler has it (clang 20+); and at run time CI's rtsan job.
// SEE:       ADR-0001 1, 2, 8 (the formulation); mode_design.hpp (the coefficients);
//            mode_kernels.hpp (the loops); cluster.hpp (who calls it, and when).
```

- **OBJECT**: what the file holds, or what one instance is, in physical terms.
- **INVARIANT**: what must always hold, stated so that a test could check it. Say "exactly" only
  of an identity, and say how closely it holds in floating point.
- **ENFORCED**: what keeps each invariant true, strongest first, in mind palace's words:
  structural (the code cannot express the violation: the state is the q and v columns, so it
  cannot hold filter memories); static (the compiler or a static check rejects it:
  -Werror=function-effects); test (a named test fails on it; mind palace says guard), or property
  when the test runs over generated inputs; formal (a proof). An invariant that none of these
  keeps is a convention: say so.
- **SEE**: where the decisions and the neighbors are, by name.

Python: the same block as `#` lines, below a `#!` line and a coding line if the file has them
(section 7), and above the module docstring.

## 2. Then an overview that teaches

Right below the header (C++: a comment block before the includes; Python: the module docstring).
Write it for a reader who knows physics and C++ but not this file: the model, the flow and the
whys, at a length a reader finishes in a few minutes. One function's details belong in that
function's doc, and an inventory of other files' loops belongs with the function they call.

- **What it is physically**, in a sentence or two. "A string's transverse motion as a sum of damped
  modes", not "the resonator type for M3".
- **The equations**, every symbol defined with its unit:
  `m_n (q_n'' + 2 sigma_n q_n' + omega_n^2 q_n) = sum_p w_pn e_p`, sigma_n the decay rate [1/s].
- **The discrete update the code runs**, in the code's own variable names, so a reader can match
  each line of the per-sample function to a line of the math. Show how it follows from the
  continuous equations (for a mode: the trapezoidal rule, then its solution for v+), so that a
  derivation built on it, such as the energy balance, can be followed.
- **The life cycle**: what runs at plan time, at control rate, and per sample, and in which phase
  of the sample loop. A small table helps:

  ```
  // phase  function          reads              writes
  // 2      free_pass(ext)    q, v, ext          flow_free (the response with no new effort)
  // 4      apply(e)          e (the solved)     q, v, flow_end
  ```
- **Why the non-obvious choices**, each in its own short paragraph headed by the question: "Why
  the decay coefficients are stored negated." Give the reason first, the evidence after.
- **What is deliberately not here**, and where it lives ("Not here: which banks may sleep
  (cluster.hpp: Cluster::prepare() locks the others)").

Keep paragraphs short and lead with the idea. Explain in place: cite an ADR for the history and the
evidence, not instead of the explanation.

## 3. Section banners divide a file

A major section, its rules to the column limit:

```cpp
// ===========================================================================================================
// Per sample: the audio path (no allocation, no locks, BDSM_NONBLOCKING)
// ===========================================================================================================
```

A group inside one, to the column limit too:

```cpp
// -- Sleep and wake -----------------------------------------------------------------------------------------
```

A group may open with a short paragraph under its banner: what its functions share (when they run,
what they may touch, what none of them does).

Banners follow the code's existing order: a documentation change never moves code to fit a list.
Sections that recur: construction and plan time; configuration; control rate; per sample; audits
and reporting; internals; the data members.

## 4. Types and fields

- **Every class and struct**: a `///` comment saying what one instance represents, its units, its
  life cycle, who owns its memory, and which threads may touch it.
- **Every data member**: a trailing `///<` comment, or a `///` block above it when it needs more:
  its meaning, its unit when the name does not carry one, its valid range, and any invariant
  ("holds -c_q, negated, so a kernel never negates a result").
- **Every enumerator**: one trailing `///<` comment.

## 5. Functions

- **Doc comment** (`///`) on every function, a private one too: what it does in physical terms; when
  it runs (plan time, control rate, per sample, which phase); its inputs and outputs with units;
  what it requires; what it refuses, and how; whether it is real-time safe; its cost where that
  matters. A one-line helper gets one line.
- **Declared here, defined there**: a function that a header declares and a source file defines has a
  doc in both. The declaration's is for the caller: all of the above. The definition's is for the
  reader of that file: where the function stands in the file's flow, or how it does its work; one
  sentence is often enough, and it does not repeat the other.
- **Inside the body**, a comment before each step whose reason is not plain from the code. Say
  *why*, not what: "Wake from rest: the state is already zero, so this step is the same as an
  awake bank's at rest, and no effort is dropped." Number the steps when the function follows an
  algorithm from the overview (`// 1. Free response`, `// 2. ...`).
- **Floating-point order.** A line whose evaluation order matters for exactness (Level 0: results
  bit for bit, ADR-0003 2.1) says so, and why: "Lane l sums the modes l, l + L, l + 2L, ... in
  order, and the lanes are combined pairwise: a port flow's order is fixed (ADR-0003 2.2), so
  every backend gives the same bits" (mode_kernels.hpp).
- **Name the test** that pins a subtle line, so a later edit knows what will fail.

## 6. Tests

- **File header**: the property under test, why it matters, and how the test shows it.
- **Each test case**: a comment above it with the claim, the method, and where each tolerance
  comes from: the rounding it bounds, over how many steps, and the worst value measured, with its
  date. Measure those numbers, or say that the margin is unmeasured; never invent one.
- **Mutants and negative controls**: what each one breaks, and why the test must fail on it.

## 7. Python

- **The top of a file**, in this order: a `#!` line, if any (the system reads it on line 1 only); a
  coding line, if any (Python reads one on line 1 or 2 only); the header block as `#` lines; the
  module docstring, which holds the overview.
- A header comment on line 1 or 2 must not hold `coding:` or `coding=` followed by a word: Python
  takes that for the file's encoding (a header line about "decoding: fast" makes the file
  unreadable).
- **The module docstring stays, and its first line stays a one-line summary.** Code reads it: CLIs
  build their argparse description from its first line (`__doc__.splitlines()[0]`), and some print
  it whole; `git grep -n __doc__` lists them. A docstring removed makes `__doc__` None; an empty
  one, or one whose summary starts on its second line, gives an IndexError or an empty
  description.
- A docstring on every public function and class: what it does, its arguments (with units), what it
  returns and raises. Prose, not a fixed template, except for functions with many arguments.
- The same "why" rule for comments inside functions.

## 8. Voice and form

- Plain English, short sentences, every term defined where it first appears.
- **Labels are glossed or replaced.** A milestone or step name (M3, A6, P5b), a level (Level 0), a
  test id (T1, T5) or a PROGRESS.md question number means nothing to a reader who has not followed
  the plan: say what it is ("the sub-stepped keys (step A6)"), or write what it means instead. A
  test's name in quotes is a name, and stays as it is.
- **Cite by name**: functions, tests and ADR sections by their names (Cluster::prepare();
  test_modal_bank.cpp's "bank energy balance is exact per step in double, 1 to 16 ports and 468"; ADR-0001
  2.3), not by file and line number, which go stale with the next edit.
- ASCII only: `omega`, `sigma`, `dt`, `<=`, `->`, `sum_n`.
- Width: 110 columns in C++ (clang-format, which reflows comments longer than that) and 100 in
  Python (ruff). Banners and tables stay within the width, so reflow leaves them alone.
- `///` for documentation that belongs to the next declaration, `///<` after a member; `//` for
  everything else.

**Hazards.** Some comments change what a compiler or a tool does, and scripts/docs_check.py fails
them:

- a line inserted between a `// NOLINTNEXTLINE(...)` and the line it silences (as in params.hpp):
  clang-tidy then silences the inserted line instead;
- NOLINT, IWYU pragma, clang-format off or on, noqa, fmt: off or on, or "fall through", written as
  prose: the tool reads them as the directives they spell, as clang-tidy, ruff and GCC may;
- a backslash at the end of a `//` comment line: the next line joins the comment;
- `/*` inside a block comment (clang's -Wcomment, an error in CI);
- a non-ASCII character (clang under -Werror rejects a byte that is not UTF-8);
- a wrapped Python comment line that starts with `noqa`: ruff reads it as a directive;
- "fall through" in a C++ comment right before a case label: GCC's -Wimplicit-fallthrough reads it
  as the mark of an intended fallthrough;
- `coding:` in a Python comment on line 1 or 2 (section 7).

## 9. Docs must be true

- Every statement is checked against the code, the tests and the ADRs. A wrong comment is worse
  than none: it is believed.
- When code changes, its documentation changes in the same commit.
- A documentation-only change changes no code. `scripts/docs_check.py` checks that, file by file,
  against a base commit: every C and C++ file's preprocessing tokens (translation phases 2 and 3,
  before macros expand, each directive's end marked) and the comments that tools read or the
  compiler warns about, with their places; every Python module's syntax tree without docstrings,
  and the comments tools read. It also fails a docstring removed or left without its summary line,
  a non-ASCII character added to a comment or docstring, a code file added or deleted, a partly
  staged file, and any changed file that is neither code nor Markdown, unless `--exclude` names
  it.
- Run it on exactly what will be committed, right before the commit: on the working tree,
  `scripts/docs_check.py --exclude A --exclude B` (one path per `--exclude`), or after `git add`
  with `--staged`, which reads the index, as git commit does.
- Touch no CMake, shell, YAML or JSON file in a docs-only commit.

## 10. Code that can be read

A comment explains code; it does not repair it. A wall of conditions with a comment above it is still
a wall. So whoever documents a file also does these five things. The examples show one file,
core/src/assemblies/case_bank.cpp, before it was tidied and after.

**1. A name says what the thing is.** A single letter stands only where it is the letter of a formula,
and then the formula is beside it. Before:

```cpp
const double a_kb = s.participation_min + (1.0 - s.participation_min) * rng.uniform();
const double th_kb = two_pi * rng.uniform();
const double a_rail = s.participation_min + (1.0 - s.participation_min) * rng.uniform();
const double th_rail = two_pi * rng.uniform();
```

After, with the formula's letter in parentheses:

```cpp
/// The random numbers of one mode. The names in parentheses are those of case_bank.hpp's formulas.
struct ModeDraws {
  double keybed_part = 0.0;   ///< (a) how much the keybed takes part in the mode, in [participation_min, 1)
  double keybed_phase = 0.0;  ///< (theta) where the keybed's wave begins, at A0 [rad]
  double rail_part = 0.0;     ///< (a) the same for the action's rail
  double rail_phase = 0.0;    ///< (theta) of the rail [rad]
```

**2. A condition of more than two parts becomes checks that say which one failed.** Before:

```cpp
const bool ok = s.modes >= 1 && s.modes <= CaseBankSpec::kMaxModes && finite_positive(s.min_freq_hz) &&
                std::isfinite(s.max_freq_hz) && s.max_freq_hz > s.min_freq_hz && s.freq_jitter >= 0.0 &&
                s.freq_jitter < 1.0 && finite_positive(s.loss_low) && s.loss_low < 1.0 &&  // 8 more lines
if (!ok) return Status::invalid_argument;
```

After, in the form that the other specifications have already (`invalid_field`, which the Python
bindings turn into an error message):

```cpp
const char* invalid_field(const CaseBankSpec& spec) noexcept {
  // 1. The modes: how many, their pitches, their losses, their mass.
  if (spec.modes < 1 || spec.modes > CaseBankSpec::kMaxModes) return "modes";
  if (!finite_positive(spec.min_freq_hz)) return "min_freq_hz";
  if (!(std::isfinite(spec.max_freq_hz) && spec.max_freq_hz > spec.min_freq_hz)) return "max_freq_hz";
```

**3. One function does one step.** A function that does not fit on a screen is cut where its comments
would change the subject. Before, `case_bank_generate` was 65 lines in one piece: the ports, then for
every mode its draws, pitch, loss, shapes and microphones. After, its loop reads like the list of what
a mode needs, and each step can be read by itself:

```cpp
for (int n = 0; n < spec.modes; ++n) {
  const ModeDraws draw = draw_mode(spec, n);
  out.mode[static_cast<std::size_t>(n)] = place_mode(spec, n, draw.place);
  set_contact_weights(out, n, draw);
  set_radiation(spec, out, n, draw);
}
```

**4. Fields and memory stand with what they are for**, in small groups that say so, not as a wall. What
belongs together is written once. Before, the sizes of the three tables stood in the function that
counts their bytes and again in the one that takes them:

```cpp
Arena::bytes_for<double>(static_cast<std::size_t>(CaseDescription::kMaxContactPorts) * c) +
Arena::bytes_for<double>(static_cast<std::size_t>(CaseDescription::kMaxMics) * c);
```

After, both ask the same place, so that they cannot disagree:

```cpp
/// How many entries each table of a description has. case_bank_bytes and case_bank_alloc both take the
/// numbers from here, so what is asked for is what is taken.
struct TableSizes {
  std::size_t modes = 0;      ///< one CaseMode for each mode
  std::size_t weights = 0;    ///< a weight for each mode at every contact port there can be
  std::size_t radiation = 0;  ///< a weight for each mode at every microphone there can be
};
```

**5. A number has a name, a unit and a source.** Where it was chosen and not measured, that is the
source. Before: `s.max_order <= 64` and `distance_to_mic(s, mic) >= 0.01`. After:

```cpp
// Two limits on what a specification may say. Both are chosen, to catch a slip; neither is a measurement.
constexpr int kMostHalfWaves = 64;     ///< the largest max_order: some ten times the default
constexpr double kNearestMicM = 0.01;  ///< the least distance from the case's centre to a microphone [m]
```

**What does not change.** Tidying moves no bit of what the code computes, and costs no time on the
audio thread: run the old and the new code over the same inputs, refused ones among them, and
compare every value. A fault that is found on the way gets a commit of its own.

One trap lies where nothing seems to change. On a Mac the compiler takes the sine and the cosine of
one angle together, in one call, where it finds both in one stretch of code; and once in some 20,000
angles that sine differs in its last digit from the one that `sin` gives. So a formula with both that
moves into a function of its own can change a bit. Then it stays where it was, and a comment says why
(core/src/assemblies/piano_strings.cpp has one).

**Tests** get their header block, and above each case one sentence on what it proves; the numbers that
section 6 asks for come when the case is next changed.

**What a script checks.** `scripts/docs_lint.py`, in CI's `lint` job and in `uv run pytest`, refuses

- a C++ or Python file without its header block (sections 1 and 7);
- a type or function of core, pools, plugin or tools without a doc (sections 4, 5 and 7).

Files older than these rules stand in `docs/undocumented_files.txt`. That list only gets shorter:
nothing is added to it, no file on it may get worse, and whoever completes a file takes its line out
(`scripts/docs_lint.py --prune` does it, also after a merge conflict in the list). A line that is left
behind is no fault, so that pull requests can be merged in any order.
`scripts/docs_lint.py --all FILE` names what a file still lacks. Whether a doc is true, and whether
the code can be read, no script can say; that stays with whoever reads the change.
