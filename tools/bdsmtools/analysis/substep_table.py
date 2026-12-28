# -- Analysis / Sub-step table: how wrong a strike is, computed with K steps per sample ------------
# OBJECT:    the generator of core/src/assemblies/data/substep_table_data.cpp: for each of the 88
#            keys of each piano and four sample rates it measures e(K) [dB], the error in a loud
#            strike's spectrum when the key takes K steps per sample (K = 1 to 8), and the K that
#            the key needs when its strings are tuned up to 1500 cents away; and writes both as C++
#            tables.
# INVARIANT: e(K) compares two renders of the same key at the same sample rate, at K steps and at
#            16; an entry that was not measured is written as such (N, a NaN), never as a number;
#            the file is formatted by the repository's style wherever it is written, if the
#            project's clang-format is installed; select() chooses as the core does.
# ENFORCED:  test: tests/python/test_substep.py: test_the_table_is_current (the stored table, the
#            top octave measured again, the first piano's at every rate, within 0.01 dB),
#            test_the_table_by_pitch_is_current (keys all over the keyboard, tuned away),
#            test_select_matches_bdsmcore_at_every_key_and_rate,
#            test_band_error_uses_bands_within_40_db_of_the_loudest,
#            test_the_generated_table_is_formatted_wherever_it_is_written (byte for byte) and
#            test_a_measurement_of_one_key_keeps_every_other_number.
# SEE:       ADR-0002 6 (why and how a key is sub-stepped), 6.7 (this table and the rule) and
#            section 10, question 8 (the tolerance); core/include/bdsm/assemblies/substep_table.hpp
#            (the table as the core reads it: substep_error_db, substep_count);
#            core/include/bdsm/junctions/substep.hpp (sub-stepping itself).
"""The selection table of top-octave sub-stepping: measure each key's error e(K), write it.

    uv run python -m bdsmtools.analysis.substep_table --out
    core/src/assemblies/data/substep_table_data.cpp

Why there is a table
--------------------
A felt hammer stays on its strings for 2 to 4 ms in the bass and for less the higher the key: the
loudest blow lasts 1.8 ms at C4, 0.9 ms (41 samples at 48 kHz) at C6 and 0.4 ms (20 samples) at C8
(measured 2026-12-23). The force rises and falls within that time, and computed only once per sample
it comes out too coarse: one string of C7, struck an eighth of its length from its end by a hammer
of no width, is 8.1 dB too loud between 8 and 12 kHz against the same strike at 96 kHz. (The table's
own hammer is 10 mm wide and strikes nearer the end: 5.7 dB too loud from 4 to 8 kHz.) So a key
may take K steps per sample of the sound (sub-stepping): its hammer, the vibration of its strings
and their contact advance K times, the soundboard and all else once. That costs time during
every strike, so a key should take the smallest K that is accurate enough, and "accurate enough" has
to be measured.

What e(K) is
------------
Strike the key at MIDI velocity 127 (ff, as loud as it goes) and render the first 0.5 s of its
sound, x_K, with K steps per sample; K = 1 is the ordinary key, stepped at the sample rate itself,
"the host rate". Add up the power of x_K in each of seven bands b, octaves from 250 Hz to 8 kHz,
then 8 to 12 and 12 to 16 kHz:

    L_b(K) = 10 log10 ( sum_{f in b} P_K(f) )    [dB]

    e(K)   = max_b |L_b(K) - L_b(16)|            [dB]
             over the bands with L_b(16) >= max_b' L_b'(16) - 40 dB

P_K(f) is the power spectrum of x_K by Welch's method (the mean over half-overlapping windows). The
last line leaves out the bands more than 40 dB below the loudest, so a band with hardly any sound in
it cannot decide K. From the stored e(K) the core's substep_count() gives, for a tolerance e_tol
(1 dB by default),

    K = the smallest K <= 8 with e(K) <= e_tol,  or 8 if there is none,

and a smaller tolerance needs no new measurement, down to the floor below (0.05 dB). No key asks for
its K by itself: a key takes the steps its spec names (StringKeySpec::substeps), and 0, the default,
is the host rate. The piano's default spec asks for every key (core/src/assemblies/piano_spec.cpp).

Why the reference is the same key at K = 16, at the same sample rate. Another sample rate would also
change everything else that is computed at it, the soundboard above all. With only K changed, the
board is the same on both sides, and the difference is the error of the strike.

The reference is not perfect either. An error that falls as 1 / K^2, as this one nearly does, makes
e(K) follow 1 / K^2 - 1 / 16^2, which is 6% too little at K = 4 and 25% at K = 8. The stored table
shows it: in the median over its keys e(4) / e(8) is 5.0 at every rate, and not 4.

Why every key is measured. The error does not follow the keyboard smoothly: at 48 kHz, without
sub-steps, it is 7.3 dB at A7, 1.5 at A#7 and 10.1 at B7 on the first piano, and 6.0, 1.6 and 1.9 on
the second. So few partials fall into a band up there that one of them decides its level, and the
blow's spectrum has gaps, where a small error in the blow's length changes a partial by a lot.
ADR-0002 6.7 rejected a rule from a few keys, which missed A7 and B7, and one with a reference at
K = 4, which understated the error up to twofold.

Strings that are tuned away
---------------------------
A string at another pitch meets its hammer in another way, so a key may need another K when the
piano is tuned (ADR-0013 6.2). The second table has it: K for e_tol = 1 dB, with every string's
first partial moved by -1500 to +1500 cents, in steps of 50. It holds one digit per pitch and not
the errors, which would be a file of half a megabyte; so another tolerance needs a new measurement.
Between its pitches the core takes the largest K of the four around (tuned_substep_count()).

The key that is measured
------------------------
It is the piano's own, as far as it is built: bdsmcore.BridgeKey, with the tables' strings, unison,
hammer and hammer width, on a bridge that moves in two axes, vertical and horizontal, on the board
stand-in (an analytic plate in the soundboard's place, 81 modes below 1.5 kHz, its bridges laid
through that piano's strings). Above 1.5 kHz the board is a resistance at each piece of the bridge
(the high-band elements), and what it absorbs rings on in a feedback delay network (FDN). The sound
is the first of two virtual mics'. Every piano (bdsmcore.PianoModel) is measured for itself: the
same hammer meets other strings there.

From a measurement to the core
------------------------------
    measure_key       one key at one rate: 9 renders, K = 16 first, then 1 to 8
    measure           many keys and rates of a piano, in worker processes
    steps_needed      one key at one rate and pitch: K = 16 first, then 1, 2 ... until one will do
    measure_by_pitch  many keys and rates of a piano, each at all 61 pitches
    stored_tables     both tables as the core has them: what a measurement leaves as it is
    cpp_source        the C++ file: float kSubstepTableErrorDb[piano][rate][note - 21][K - 1] and
                      char kSubstepsByPitch[piano][rate][note - 21][pitch]
    clang_format      the repository's formatting, so that a new table differs only in its numbers
    main              all of it, and a line per piano and rate with the keys that 1 dB sub-steps

A key whose e(1) is at most the floor (0.05 dB by default) needs no sub-steps at any tolerance above
the floor: its other seven renders are skipped, and e(1) is stored alone.

When to run it again: whenever the tables of the hammers, the felts, the strings or the board
change, or the code that steps the contact. Nothing in the core notices a stale table, and the tests
notice one only where they measure again: test_the_table_is_current from C7 to C8, past 0.01 dB,
and test_the_table_by_pitch_is_current every fifth key at six pitches (two for the pianos after the
first), where a small change of the error often leaves the K as it was. A new felt at C4 alone may
pass them both. On the project's M2 Pro a piano's first table takes about two minutes in six
processes and its second twenty in nine. The measurement does not read the stored tables, so an old
one cannot spoil a new one.

Not here: the choice of K for a key (substep_count, core/src/assemblies/substep_table.cpp), which
also serves sample rates other than the four; the sub-stepping itself
(core/include/bdsm/junctions/substep.hpp); the comparison of a render with one at twice the sample
rate, which first showed the error (aliasing_comparison in tools/bdsmtools/render/ladders.py).
"""

from __future__ import annotations

import argparse
import itertools
import math
import subprocess
import sys
import textwrap
from collections.abc import Iterable
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

BANDS_HZ = (250, 500, 1000, 2000, 4000, 8000, 12000, 16000)  # the seven bands' edges, as ladders.py
MODELS = ("grand_211", "grand_274")  # the pianos: bdsmcore.PianoModel's names, in its order
RATES = (44100, 48000, 88200, 96000)  # the table's sample rates [Hz], in the core's order
NOTES = tuple(range(21, 109))  # MIDI notes A0 to C8
K_MAX = 8  # the most sub-steps the table offers
K_REF = 16  # the reference's
VELOCITY = 127  # MIDI velocity of the strike: the loudest, a hammer at 6 m/s
SECONDS = 0.5  # of sound per render, from the strike on
WITHIN_DB = 40.0  # bands further than this below the loudest do not count
FLOOR_DB = 0.05  # e(1) at or below it: the key is not measured further
TOLERANCE_DB = 1.0  # e_tol of the table by pitch, the core's default (ADR-0002, question 8)
PITCHES_CENTS = tuple(range(-1500, 1501, 50))  # how far the strings are tuned away [cent]
REPO = Path(__file__).resolve().parents[3]  # the repository, from tools/bdsmtools/analysis/

# ==================================================================================================
# The measurement: one render, its band levels, a key's e(K), and its K at other pitches
# ==================================================================================================


def render(
    note: int,
    fs: int,
    k: int,
    seconds: float = SECONDS,
    cents: float = 0.0,
    model: str = MODELS[0],
) -> np.ndarray:
    """Mic 0 of one ff strike of the piano's key (overview) at host rate fs, sub-stepped k times.

    note is the MIDI note (21 to 108), fs in Hz, k the steps per sample (1: the host rate), cents
    how far above its usual pitch each string is tuned, model the piano; returns seconds * fs
    samples, from the strike on. The key's values are default_piano_key's, its two polarizations
    0.3 cent apart included (default_bridge_key would put them together). RuntimeError when the key
    refuses the strike."""
    # Imported here: the rest of the module, select() above all, works without the compiled engine.
    import bdsmcore

    piano = getattr(bdsmcore.PianoModel, model)
    spec = bdsmcore.default_piano_key(int(note), float(fs), piano)
    # 0 steps the key at the host rate. 1 would be legal: the same step computed by the sub-stepped
    # code, which the tests use to compare the two.
    spec.substeps = int(k) if k >= 2 else 0
    if cents != 0.0:  # at 0 the tensions stay as they are, bit for bit
        strings = spec.strings
        for s in strings:
            s.tension_n = s.tension_for_f1(s.mode_freq(1) * 2.0 ** (cents / 1200.0))
        spec.strings = strings
    key = bdsmcore.BridgeKey(spec, model=piano)
    if not key.strike_velocity(float(VELOCITY)):
        raise RuntimeError(f"note {note}: the key refused the strike")
    return np.asarray(key.render(round(seconds * fs))["out"], dtype=np.float64)


def band_levels_db(x: np.ndarray, fs: int) -> np.ndarray:
    """Band levels [dB] of x over BANDS_HZ, by Welch's method: L_b of the overview, one per band.

    x is sampled at fs [Hz]. The windows hold 4096 samples at 44.1 and 48 kHz and 8192 at 88.2 and
    96 kHz, so they last 93 or 85 ms and the spectrum has a point every 10.8 or 11.7 Hz whatever the
    rate. The level's zero is arbitrary: only differences are used."""
    from scipy import signal

    nperseg = 4096 * max(1, round(fs / 48000))
    f, p = signal.welch(x, fs=fs, nperseg=nperseg)
    out = []
    for lo, hi in itertools.pairwise(BANDS_HZ):
        b = (f >= lo) & (f < hi)
        # The least value keeps the logarithm finite for a silent band.
        out.append(10.0 * math.log10(max(float(p[b].sum()), 1e-300)))
    return np.asarray(out)


def band_error_db(levels: np.ndarray, ref: np.ndarray, within_db: float = WITHIN_DB) -> float:
    """The worst |levels - ref| [dB] over the bands of ref within within_db of its loudest: e(K),
    from the band levels at K and at the reference."""
    use = ref >= ref.max() - within_db
    return float(np.max(np.abs(levels[use] - ref[use])))


Row = list[float | None]  # e(1) .. e(K_MAX) [dB] of one key at one rate; None: not measured
Table = dict[int, dict[int, Row]]  # one piano's: {rate: {note: row}}
PitchTable = dict[int, dict[int, list[int]]]  # ... {rate: {note: [K at each of PITCHES_CENTS]}}


def measure_key(note: int, fs: int, floor_db: float = FLOOR_DB, model: str = MODELS[0]) -> Row:
    """e(1) .. e(K_MAX) [dB] of one key at fs (e(2) on None when e(1) <= floor_db)."""
    ref = band_levels_db(render(note, fs, K_REF, model=model), fs)
    errors: Row = [band_error_db(band_levels_db(render(note, fs, 1, model=model), fs), ref)]
    if errors[0] <= floor_db:
        return errors + [None] * (K_MAX - 1)
    for k in range(2, K_MAX + 1):
        errors.append(band_error_db(band_levels_db(render(note, fs, k, model=model), fs), ref))
    return errors


def steps_needed(note: int, fs: int, cents: float, model: str = MODELS[0]) -> int:
    """The least K <= K_MAX with e(K) <= TOLERANCE_DB, or K_MAX, of a key whose strings are tuned
    away by so many cents."""

    def levels(k: int) -> np.ndarray:
        return band_levels_db(render(note, fs, k, cents=cents, model=model), fs)

    ref = levels(K_REF)
    for k in range(1, K_MAX):
        if band_error_db(levels(k), ref) <= TOLERANCE_DB:
            return k
    return K_MAX


def _pitch_job(args: tuple[int, int, str]) -> tuple[int, int, list[int]]:
    """One key of the table by pitch for a worker process: its K at each of PITCHES_CENTS."""
    fs, note, model = args
    return fs, note, [steps_needed(note, fs, cents, model) for cents in PITCHES_CENTS]


def measure_by_pitch(
    rates: Iterable[int], notes: Iterable[int], jobs: int = 6, model: str = MODELS[0]
) -> PitchTable:
    """The table by pitch of the given keys and rates of one piano, in `jobs` worker processes, one
    key at a time in each."""
    work = [(fs, note, model) for fs in rates for note in notes]
    table: PitchTable = {}
    with ProcessPoolExecutor(max_workers=max(1, min(jobs, len(work)))) as pool:
        for fs, note, steps in pool.map(_pitch_job, work):
            table.setdefault(fs, {})[note] = steps
    return table


def _job(args: tuple[int, int, float, str]) -> tuple[int, int, Row]:
    """measure_key for a worker process: one argument in, and the key's place back with its row."""
    fs, note, floor_db, model = args
    return fs, note, measure_key(note, fs, floor_db, model)


def measure(
    rates: Iterable[int],
    notes: Iterable[int],
    floor_db: float = FLOOR_DB,
    jobs: int = 6,
    model: str = MODELS[0],
) -> Table:
    """The rows of the given keys and rates of one piano, measured as the generated table is
    (measure_key), in `jobs` worker processes.

    Processes, one key at a time in each: no two renders share anything, so the numbers do not
    depend on jobs. test_the_table_is_current calls this too, so that the test and the generator
    cannot measure differently."""
    work = [(fs, note, floor_db, model) for fs in rates for note in notes]
    table: Table = {}
    with ProcessPoolExecutor(max_workers=max(1, min(jobs, len(work)))) as pool:
        for fs, note, errors in pool.map(_job, work):
            table.setdefault(fs, {})[note] = errors
    return table


def select(errors: Row, e_tol_db: float, k_max: int = K_MAX) -> int:
    """The selection rule of bdsm::substep_count on one key's stored e(K).

    errors: e(1) .. e(K_MAX) [dB], None where not measured; e_tol_db: the tolerance [dB]. The
    smallest K whose e(K) is within it, or k_max. A key measured at K = 1 alone (below the floor)
    takes 1; asked for less than that e(1), it takes k_max, since the table does not say which K
    would do. A key not measured at all takes 1. This is the rule at one of the table's own rates:
    for others see substep_count."""
    for k in range(1, k_max + 1):
        e = errors[k - 1]
        if e is None:
            return 1 if k == 1 else k_max
        if e <= e_tol_db:
            return k
    return k_max


# ==================================================================================================
# The C++ file
# ==================================================================================================


def stored_tables() -> tuple[dict[str, Table], dict[str, PitchTable]]:
    """Both tables of every piano as the compiled core has them: from these cpp_source() makes the
    stored file again. A piano that the core knows and nobody has measured yet has zeros in it."""
    import bdsmcore  # here, as in render()

    errors: dict[str, Table] = {}
    by_pitch: dict[str, PitchTable] = {}
    for model in MODELS:
        piano = getattr(bdsmcore.PianoModel, model)
        errors[model] = {fs: {} for fs in RATES}
        by_pitch[model] = {fs: {} for fs in RATES}
        for fs, note in itertools.product(RATES, NOTES):
            row = [bdsmcore.substep_error_db(note, fs, k, piano) for k in range(1, K_MAX + 1)]
            errors[model][fs][note] = [None if math.isnan(e) else e for e in row]
            by_pitch[model][fs][note] = [
                bdsmcore.tuned_substep_count(note, fs, cents, piano) for cents in PITCHES_CENTS
            ]
    return errors, by_pitch


def _data_header(floor_db: float) -> list[str]:
    """The lines of the generated file's header block (docs/CODE-DOCS.md 1): the title ruled out to
    column 110, then each field with its text in one column."""
    fields = {
        "OBJECT": "kSubstepTableErrorDb, the error e(K) [dB] of each piano's 88 keys at four "
        f"sample rates with K = 1 to {K_MAX} steps in a sample, and the floor it was measured to; "
        f"kSubstepsByPitch, the K that each of them needs for {TOLERANCE_DB:g} dB with its strings "
        "tuned away. Generated by tools/bdsmtools/analysis/substep_table.py: do not edit.",
        "INVARIANT": f"every number is measured: a strike at velocity {VELOCITY}, {SECONDS} s of "
        f"its sound, the bands from {BANDS_HZ[0]} Hz to {BANDS_HZ[-1]} Hz that lie within "
        f"{WITHIN_DB:g} dB of the loudest, against the same strike with K = {K_REF}. N, a NaN, was "
        f"not measured: the key's e(1) is within the floor of {floor_db:g} dB already.",
        "ENFORCED": "test: tests/python/test_substep.py's test_the_table_is_current (C7 to C8, "
        "measured again), test_the_table_by_pitch_is_current (keys all over the keyboard, tuned "
        "away) and test_the_generated_table_is_formatted_wherever_it_is_written.",
        "SEE": "substep_table.hpp (what the tables are for, and the rules that read them); "
        "tools/bdsmtools/analysis/substep_table.py (the measurement).",
    }
    title = (
        "// -- Assemblies / Small steps (data): how wrong a strike is with K of them in a sample "
    )
    lines = [title.ljust(110, "-")]
    for name, text in fields.items():
        lead, below = f"// {name}:".ljust(14), "//".ljust(14)
        lines += textwrap.wrap(
            text, 110, initial_indent=lead, subsequent_indent=below, break_on_hyphens=False
        )
    return lines


def cpp_source(tables: dict[str, Table], floor_db: float, by_pitch: dict[str, PitchTable]) -> str:
    """The generated substep_table_data.cpp, before formatting.

    tables: measure()'s rows by piano; by_pitch: measure_by_pitch()'s. The file is always whole,
    every piano's 4 rates by 88 keys by 8 values and by 61 pitches, whatever the tables hold: what
    is missing of the first is written as N, a NaN, which the core reads as not measured, and of the
    second as K_MAX, which is right for every key and only slow. Values are rounded to 0.0001 dB."""
    lines = [
        *_data_header(floor_db),
        "",
        "#include <limits>",
        "",
        '#include "bdsm/assemblies/substep_table.hpp"',
        "",
        "namespace bdsm {",
        "",
        "namespace {",
        "constexpr float N = std::numeric_limits<float>::quiet_NaN();  ///< not measured",
        "}  // namespace",
        "",
        f"const double kSubstepTableFloorDb = {floor_db!r};",
        "",
        "const float kSubstepTableErrorDb[kPianoModels][kSubstepTableRates][kSubstepTableNotes]"
        "[kSubstepTableKMax] = {",
    ]
    for model in MODELS:
        lines.append(f"  {{  // {model}")
        for fs in RATES:
            lines.append(f"    {{  // {fs} Hz")
            for note in NOTES:
                row = tables.get(model, {}).get(fs, {}).get(note, [None] * K_MAX)
                cells = ", ".join("N" if e is None else f"{e:.4f}f" for e in row)
                lines.append(f"        {{{cells}}},  // {note}")
            lines.append("    },")
        lines.append("  },")
    lines += [
        "};",
        "",
        f"// The K that a key needs for {TOLERANCE_DB:g} dB with its strings tuned away, from "
        f"{PITCHES_CENTS[0]} to {PITCHES_CENTS[-1]} cents",
        f"// in steps of {PITCHES_CENTS[1] - PITCHES_CENTS[0]}: one digit each.",
        "const char kSubstepsByPitch[kPianoModels][kSubstepTableRates][kSubstepTableNotes]"
        "[kSubstepTablePitches + 1] = {",
    ]
    for model in MODELS:
        lines.append(f"  {{  // {model}")
        for fs in RATES:
            lines.append(f"    {{  // {fs} Hz")
            for note in NOTES:
                not_measured = [K_MAX] * len(PITCHES_CENTS)
                steps = by_pitch.get(model, {}).get(fs, {}).get(note, not_measured)
                lines.append(f'        "{"".join(str(k) for k in steps)}",  // {note}')
            lines.append("    },")
        lines.append("  },")
    lines += ["};", "", "}  // namespace bdsm", ""]
    return "\n".join(lines)


def clang_format_command(path: Path, exe: str = "clang-format") -> list[str]:
    """The command that formats `path` in place with the repository's style.

    The style file is named explicitly: clang-format's default (-style=file) looks for a
    .clang-format from the formatted file's directory upward, so a table written outside the
    repository (--out in a scratch directory) took the fallback style instead of the repository's.
    """
    return [exe, f"--style=file:{REPO / '.clang-format'}", "-i", str(path)]


def clang_format(path: Path) -> None:
    """Format the generated file with the pinned clang-format wheel, when it is installed.

    The wheel is one of the project's development dependencies (pyproject.toml), pinned because
    versions of clang-format lay code out differently. Without it the file stays as cpp_source wrote
    it: right, but not in the repository's layout."""
    try:
        import clang_format as cf
    except ImportError:
        return
    cmd = clang_format_command(path, cf.get_executable("clang-format"))
    subprocess.run(cmd, check=True, cwd=REPO)


# ==================================================================================================
# The command line
# ==================================================================================================


def main(argv: list[str] | None = None) -> int:
    """Measure what the options name, write both tables to --out, and print the measured keys that a
    tolerance of 1 dB sub-steps, with their K. Returns 0.

    --models, --rates and --notes choose what is measured, and everything else in the file stays as
    the compiled core has it: so one piano can be measured, or a few keys with a new felt, and the
    rest is kept. A new piano is to be measured whole the first time. The floor is the whole file's,
    so another --floor-db asks for all of it.

    --bootstrap measures nothing and writes N everywhere, and 8 in the table by pitch. The core does
    not compile without the file, and measuring needs the compiled core: that is the way in when
    there is no table yet."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument(
        "--out", type=Path, default=REPO / "core/src/assemblies/data/substep_table_data.cpp"
    )
    ap.add_argument("--models", default=",".join(MODELS))
    ap.add_argument("--rates", default=",".join(str(r) for r in RATES))
    ap.add_argument("--notes", default="21-108", help="first-last MIDI note")
    ap.add_argument("--floor-db", type=float, default=FLOOR_DB)
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument(
        "--bootstrap", action="store_true", help="write tables of N and 8 without measuring"
    )
    args = ap.parse_args(argv)
    if args.bootstrap:
        args.out.write_text(cpp_source({}, args.floor_db, {}))
        clang_format(args.out)
        return 0

    models = args.models.split(",")
    rates = [int(r) for r in args.rates.split(",")]
    lo, hi = (int(v) for v in args.notes.split("-"))
    notes = range(lo, hi + 1)
    # A wrong name is refused now and not after the first piano's half hour.
    asked: list[tuple[str, Iterable[object], tuple[object, ...]]] = [
        ("--models", models, MODELS),
        ("--rates", rates, RATES),
        ("--notes", notes, NOTES),
    ]
    for option, values, known in asked:
        for value in values:
            if value not in known:
                ap.error(
                    f"{option}: {value} is not in the table, which has {known[0]} to {known[-1]}"
                )
    if args.floor_db != FLOOR_DB and any(set(values) != set(known) for _, values, known in asked):
        ap.error("--floor-db: the floor is the whole file's, so measure all of it")

    tables, by_pitch = stored_tables()
    for model in models:
        errors = measure(rates, notes, args.floor_db, args.jobs, model)
        steps = measure_by_pitch(rates, notes, args.jobs, model)
        for fs in rates:
            tables[model][fs].update(errors[fs])
            by_pitch[model][fs].update(steps[fs])
    args.out.write_text(cpp_source(tables, args.floor_db, by_pitch))
    clang_format(args.out)
    for model, fs in itertools.product(models, rates):
        chosen = {n: select(tables[model][fs][n], 1.0) for n in notes}
        picked = {n: k for n, k in chosen.items() if k >= 2}
        print(f"{model}, {fs} Hz, e_tol 1 dB: {len(picked)} keys sub-stepped: {picked}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
