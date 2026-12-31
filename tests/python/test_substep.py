"""Top-octave sub-stepping (ADR-0002 section 6, step A6) from Python: the selection table's data
is current (a re-measurement of e(K) matches it), the selection rule agrees with bdsmcore's, the
scene field, and PROGRESS's contact-aliasing measurement (M2) reproduced and fixed."""

from __future__ import annotations

import math
import os
import random
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from typing import Any

import numpy as np
import pytest

bdsmcore = pytest.importorskip("bdsmcore")

from bdsmtools.analysis import substep_table as st  # noqa: E402
from bdsmtools.render import ladders  # noqa: E402


def test_band_error_uses_bands_within_40_db_of_the_loudest() -> None:
    ref = np.array([0.0, -10.0, -39.0, -41.0, -60.0])
    lv = ref + np.array([0.1, -0.3, 0.5, 9.0, -9.0])
    assert st.band_error_db(lv, ref) == pytest.approx(0.5)


STORED_FILE = st.REPO / "core/src/assemblies/data/substep_table_data.cpp"


def stored_row(model: str, fs: int, note: int) -> st.Row:
    """e(1) .. e(K_MAX) [dB] of a key as the core has them, None where nobody measured."""
    piano = getattr(bdsmcore.PianoModel, model)
    row = [
        bdsmcore.substep_error_db(note, float(fs), k, model=piano) for k in range(1, st.K_MAX + 1)
    ]
    return [None if math.isnan(e) else e for e in row]


def test_the_tool_knows_every_piano() -> None:
    """MODELS are the engine's pianos, in its order, which is the tables' first index."""
    pianos = sorted(bdsmcore.PianoModel.__members__.items(), key=lambda item: int(item[1]))
    assert tuple(name for name, _ in pianos) == st.MODELS


@pytest.mark.parametrize("model", st.MODELS)
def test_select_matches_bdsmcore_at_every_key_and_rate(model: str) -> None:
    piano = getattr(bdsmcore.PianoModel, model)
    for fs in st.RATES:
        for note in st.NOTES:
            stored = stored_row(model, fs, note)
            for tol in (0.5, 1.0, 2.0):
                k = bdsmcore.substep_count(note, float(fs), tol, model=piano)
                assert st.select(stored, tol) == k, (fs, note, tol)


TOP_OCTAVE = tuple(range(96, 109))  # C7-C8: sub-stepped at every table rate


@pytest.mark.parametrize("model", st.MODELS)
def test_the_table_is_current(model: str) -> None:
    """A re-measurement of the top octave (C7-C8), every stored e(K), by the generator's own
    measurement, equals the stored table within 0.01 dB: the table was generated from today's key
    and sub-stepping code (regenerate it when either changes). The first piano at the four table
    rates; the others, whose rows come from the same code, at 48 kHz.

    The keys whose e(K) the sub-stepping code moves most. The table generated at 9147071 went
    stale with the review fixes' float acceptance (a17cfe4): 7 rows moved by 0.010-0.031 dB, all
    in the top octave (C8 at 88.2 kHz the most), which the earlier check of C7 and C8 at 48 kHz
    (e(1) and the selected K) did not see. The stored table was measured in float, the default
    until the switch to double (2ef2ab9); the default bdsmcore, double since, re-measures every row
    of it (MIDI 21-108, the four rates) within 0.00053 dB, and selects the same K at every key and
    rate for e_tol 0.25, 0.5, 1 and 2 dB. About 90 s of renders, run in parallel processes."""
    rates = st.RATES if model == st.MODELS[0] else (48000,)
    measured = st.measure(rates, TOP_OCTAVE, jobs=os.cpu_count() or 1, model=model)
    for fs in rates:
        for note in TOP_OCTAVE:
            stored = stored_row(model, fs, note)
            got = measured[fs][note]
            assert [e is None for e in got] == [s is None for s in stored], (fs, note)
            for k, (e, s) in enumerate(zip(got, stored, strict=True), start=1):
                if e is not None:
                    assert e == pytest.approx(s, abs=0.01), (fs, note, k)


@pytest.mark.parametrize("model", st.MODELS)
def test_the_table_by_pitch_is_current(model: str) -> None:
    """The second table, measured again at six pitches of every fifth key, or at two for the pianos
    after the first, each key at a rate of its own turn: the stored K keeps the error within the
    tolerance and one step less does not (but for 0.01 dB, by which another compiler may differ). At
    the usual pitch it is the first table's K."""
    piano = getattr(bdsmcore.PianoModel, model)
    pitches = (-1500, -300, -100, 100, 300, 1500) if model == st.MODELS[0] else (-100, 300)
    work = [
        (note, st.RATES[i % len(st.RATES)], cents, model)
        for i, note in enumerate(range(21, 109, 5))
        for cents in pitches
    ]
    with ProcessPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
        errors = list(pool.map(_errors_around_the_stored_k, work))
    for (note, fs, cents, _), (with_k, with_less) in zip(work, errors, strict=True):
        assert with_k <= st.TOLERANCE_DB + 0.01, (note, fs, cents)
        assert with_less > st.TOLERANCE_DB - 0.01, (note, fs, cents)
    for fs in st.RATES:
        for note in st.NOTES:
            usual = bdsmcore.tuned_substep_count(note, float(fs), 0.0, piano)
            assert usual == bdsmcore.substep_count(note, float(fs), model=piano), (note, fs)


def test_tuned_strikes_between_the_measured_pitches() -> None:
    """TU11 (ADR-0013 10): every key struck at a pitch drawn by lot, within 300 cents of its usual
    one, with the K that the core gives it there. The table cannot promise 1 dB between its pitches.
    Of 528 such strikes at 48 kHz 6 missed it, by 0.5 dB at most (measured 2026-12-26)."""
    draw = random.Random(13)
    work = [(note, 48000, draw.uniform(-300.0, 300.0), st.MODELS[0]) for note in st.NOTES]
    with ProcessPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
        errors = [with_k for with_k, _ in pool.map(_errors_around_the_stored_k, work)]
    assert max(errors) <= 1.6
    assert sum(e > st.TOLERANCE_DB for e in errors) <= 3


def _errors_around_the_stored_k(at: tuple[int, int, float, str]) -> tuple[float, float]:
    """e(K) and e(K - 1) [dB] of a piano's key at a rate, tuned away by so many cents, with K the
    core's number. e(0), and e(K) of the most steps there are, count as they should be."""
    note, fs, cents, model = at
    piano = getattr(bdsmcore.PianoModel, model)
    steps = bdsmcore.tuned_substep_count(note, float(fs), float(cents), piano)

    def levels(k: int) -> np.ndarray:
        return st.band_levels_db(st.render(note, fs, k, cents=cents, model=model), fs)

    ref = levels(st.K_REF)

    def error(k: int) -> float:
        return st.band_error_db(levels(k), ref)

    with_k = error(steps) if steps < st.K_MAX else 0.0
    return with_k, error(steps - 1) if steps > 1 else math.inf


def test_the_generated_table_is_formatted_wherever_it_is_written(tmp_path: Path) -> None:
    """The generator formats its output with the repository's .clang-format wherever --out puts
    it: the stored table, written and formatted outside the repository, is byte-identical to the
    tracked file. clang-format's default style lookup starts from the formatted file's directory,
    so a table written to a scratch directory used to come out in the fallback style."""
    pytest.importorskip("clang_format", reason="no clang-format wheel (dev group)")
    errors, by_pitch = st.stored_tables()
    out = tmp_path / "substep_table_data.cpp"
    out.write_text(st.cpp_source(errors, st.FLOOR_DB, by_pitch))
    st.clang_format(out)
    assert out.read_text() == STORED_FILE.read_text()


def test_a_measurement_of_one_key_keeps_every_other_number(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """The generator, asked for one key of the second piano at one rate, changes the key's line in
    each table and no other number of the file. What it measures is made up here. A piano that does
    not exist is refused before anything is measured."""

    def errors(
        rates: list[int], notes: range, floor_db: float, jobs: int, model: str
    ) -> dict[int, Any]:
        return {fs: {note: [9.0] * st.K_MAX for note in notes} for fs in rates}

    def steps(rates: list[int], notes: range, jobs: int, model: str) -> dict[int, Any]:
        return {fs: {note: [7] * len(st.PITCHES_CENTS) for note in notes} for fs in rates}

    monkeypatch.setattr(st, "measure", errors)
    monkeypatch.setattr(st, "measure_by_pitch", steps)
    out = tmp_path / "substep_table_data.cpp"
    one_key = ["--models", "grand_274", "--rates", "48000", "--notes", "60-60", "--out", str(out)]
    assert st.main(one_key) == 0

    def lines(path: Path) -> list[str]:  # without the blanks, which follow the longest line near by
        return ["".join(line.split()) for line in path.read_text().splitlines()]

    now, before = lines(out), lines(STORED_FILE)
    assert len(now) == len(before)
    changed = [i for i, (a, b) in enumerate(zip(now, before, strict=True)) if a != b]
    row = "{" + ",".join(["9.0000f"] * st.K_MAX) + "},//60"
    digits = '"' + "7" * len(st.PITCHES_CENTS) + '",//60'
    assert [now[i] for i in changed] == [row, digits]
    for table, i in zip(("kSubstepTableErrorDb", "kSubstepsByPitch"), changed, strict=True):
        above = before[i::-1]  # upward from the line, to the headings that it stands under
        assert next(line for line in above if line.endswith("Hz")).endswith("//48000Hz")
        assert next(line for line in above if "//grand_" in line).endswith("//grand_274")
        assert table in next(line for line in above if line.startswith("const"))

    monkeypatch.setattr(st, "measure", lambda *_: pytest.fail("measured all the same"))
    with pytest.raises(SystemExit):
        st.main(["--models", "grand_211,grand_275", "--out", str(out)])


def test_scene_substeps_reach_the_key() -> None:
    a, _ = ladders.take(105, 127, 0.05, 48000)
    b, _ = ladders.take(105, 127, 0.05, 48000, substeps=4)
    assert np.max(np.abs(a)) > 0.0
    assert not np.array_equal(a, b)


# M2's C7, on which the aliasing was first measured: its hammer, a point an eighth of the string
# from its end with that time's felt, and its string, with the first constants of ADR-0006's loss.
# The key table has given a hammer its width since A3, and since 2026-12-23 each key its own strike
# point, a felt held against two recorded grands, and a Steinway B's strings, which lose less.
M2_C7: dict[str, Any] = {
    "hammer": {
        "width_m": 0.0,
        "strike_position": 0.125,
        "felt_force_1mm_n": 300.0,
        "felt_alpha": 3.2,
        "felt_lambda_s_m": 0.1,
    },
    "string": {
        "length_m": 0.085,
        "core_diameter_m": 0.84e-3,
        "youngs_pa": 2.0e11,
        "tension_n": 544.0752956768133,
        "loss_bending": 3.0e-4,
        "loss_ends_m_n": 1.0e-8,
    },
}


def test_contact_aliasing_reproduced_and_fixed() -> None:
    """PROGRESS "Contact aliasing" (velocity 127, M2's string and its point hammer): C7 at
    48 kHz against 96 kHz decimated was +2.3 dB at 2-4 kHz, +8.2 dB at 8-12 kHz and -5.5 dB at
    12-16 kHz (+8.4 and -5.5 since the strings lose by ADR-0006's law and have ADR-0016's added
    partial), contact 1.083 against 1.104 ms. With K = 2 sub-steps at 48 kHz (the 96 kHz contact:
    test_substep.cpp counts its sub-steps) every band from 250 Hz to 16 kHz is within 0.3 dB of
    the 96 kHz render (0.24; 0.36 without the added partial), and the contact within one host
    sample."""
    before = ladders.aliasing_comparison(96, 127, 48000, **M2_C7)
    bands = before["band_level_diff_db"]
    assert bands["2000-4000"] == pytest.approx(2.3, abs=0.05)
    assert bands["8000-12000"] == pytest.approx(8.4, abs=0.05)
    assert bands["12000-16000"] == pytest.approx(-5.5, abs=0.05)
    assert before["contact_ms_1x"] == pytest.approx(1.083, abs=1e-3)
    after = ladders.aliasing_comparison(96, 127, 48000, substeps=2, **M2_C7)
    assert max(abs(v) for v in after["band_level_diff_db"].values()) < 0.3
    assert after["contact_ms_1x"] == pytest.approx(after["contact_ms_2x"], abs=1e3 / 48000)


def test_contact_aliasing_against_a_4x_render() -> None:
    """ADR-0002 6.9 against a 192 kHz render (C7, M2's string and point hammer, the M2 board): the
    worst band is 10.2 dB at 48 kHz and under 0.4 dB with K = 4 (0.30, and 0.43 without
    ADR-0016's added partial; the ADR's design measured 9.90 and 0.68 dB, on strings with the
    loss of that time). What the lumped board itself gets wrong at each rate is taken out first
    (ladders.lumped_board_level)."""
    import itertools

    from scipy import signal

    def bands(x: np.ndarray, rate: float = 48000.0) -> np.ndarray:
        f, p = signal.welch(x, fs=48000, nperseg=4096)
        f, p = f[f < 16000.0], p[f < 16000.0]
        p = p / ladders.lumped_board_level(f, rate) ** 2
        return np.array(
            [
                10 * np.log10(p[(f >= lo) & (f < hi)].sum())
                for lo, hi in itertools.pairwise(ladders.BANDS_HZ)
            ]
        )

    x4, _ = ladders.take(96, 127, 0.5, 192000, **M2_C7)
    ref = bands(signal.resample_poly(x4, 1, 4), 192000.0)
    host, _ = ladders.take(96, 127, 0.5, 48000, **M2_C7)
    sub, _ = ladders.take(96, 127, 0.5, 48000, substeps=4, **M2_C7)
    assert np.max(np.abs(bands(host) - ref)) == pytest.approx(10.2, abs=0.1)
    assert np.max(np.abs(bands(sub) - ref)) < 0.4
