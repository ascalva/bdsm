"""T9 helpers (bdsmtools.analysis.t9) on synthetic telemetry with known answers, passing and
failing: the held half (C3 within 40 dB of C4 at 200 ms) and the damped half of ADR-0002
question 4 (C3, and its partial 2, at least 20 dB below the held run's)."""

from __future__ import annotations

import math

import numpy as np
import pytest

from bdsmtools.analysis import t9

FS = 48000.0
N = 24000  # 0.5 s
ONSET = 480  # 10 ms
AT = ONSET + 9600  # 200 ms after it


def _decay(level_db: float, strings: int = 3, tau_s: float = 0.4) -> np.ndarray:
    """[strings, N] energies: a key whose total is 10^(level_db / 10) J at AT, decaying."""
    t = (np.arange(N) - AT) / FS
    total = 10.0 ** (level_db / 10.0) * np.exp(-t / tau_s)
    weights = np.arange(1, strings + 1, dtype=float)  # unequal strings, summing to the total
    return np.outer(weights / weights.sum(), total)


def _run(c3_db: float, c4_db: float = 0.0, p2_db: float | None = None) -> t9.T9Run:
    return t9.T9Run(
        FS,
        ONSET,
        _decay(c3_db),
        _decay(c4_db),
        None if p2_db is None else _decay(p2_db),
    )


def test_the_constants_are_the_adrs() -> None:
    assert (t9.T9_AT_S, t9.HELD_WITHIN_DB) == (0.2, 40.0)
    assert (t9.DAMPED_TOTAL_DB, t9.DAMPED_PARTIAL2_DB) == (20.0, 20.0)


@pytest.mark.parametrize(
    "c3_db,passed",
    [(-1.9, True), (-14.0, True), (-39.99, True), (-40.01, False), (-60.0, False)],
)
def test_held_half(c3_db: float, passed: bool) -> None:
    """C3 at a known level re C4 at 200 ms (−1.9 and −14.0 dB are the M2-board and plate
    measurements of ADR-0002 9.6)."""
    r = t9.held(_run(c3_db))
    assert r.sample == AT
    assert r.level_db == pytest.approx(c3_db, abs=1e-9)
    assert r.c3_j == pytest.approx(10 ** (c3_db / 10), rel=1e-12)
    assert r.c4_j == pytest.approx(1.0, rel=1e-12)
    assert r.passed is passed
    assert ("pass" if passed else "FAIL") in str(r)


def test_held_half_is_relative_to_c4() -> None:
    assert t9.held(_run(-45.0, c4_db=-6.0)).passed  # 39 dB below C4
    assert not t9.held(_run(-45.0, c4_db=-4.0)).passed  # 41 dB below


def test_the_level_is_read_at_200_ms_after_the_onset_exactly() -> None:
    """C3 drops from -30 dB to -50 dB at the sample 200 ms after the onset: reading one
    sample early would pass."""
    c4 = _decay(0.0)
    c3 = c4 * 1e-3
    c3[:, AT:] *= 1e-2
    force = np.zeros(N)
    force[ONSET:ONSET + 90] = 1.0  # fmt: skip
    run = t9.T9Run(FS, t9.contact_onset(force), c3, c4)
    r = t9.held(run)
    assert (r.sample, r.passed) == (AT, False)
    assert r.level_db == pytest.approx(-50.0, abs=1e-9)
    early = t9.T9Run(FS, ONSET - 1, c3, c4)
    assert t9.held(early).level_db == pytest.approx(-30.0, abs=1e-9)


def test_energy_is_the_sum_over_the_strings() -> None:
    c4 = np.ones((3, N))
    c3 = np.zeros((3, N))
    c3[0], c3[2] = 1e-3, 2e-3  # one string silent
    assert t9.held(t9.T9Run(FS, ONSET, c3, c4)).level_db == pytest.approx(-30.0, abs=1e-9)
    one = t9.T9Run(FS, ONSET, c3.sum(axis=0), c4.sum(axis=0))  # a single row
    assert t9.held(one).level_db == pytest.approx(-30.0, abs=1e-9)


@pytest.mark.parametrize(
    "total_db,p2_db,total_ok,p2_ok",
    [
        (25.0, 35.0, True, True),
        (22.0, 34.0, True, True),  # the plate's margins, about 2 and 14 dB (ADR-0002 Q4)
        (23.4, 23.9, True, True),  # the whole piano's (test_piano_physics.py)
        (15.0, 35.0, False, True),
        (25.0, 15.0, True, False),
        (19.99, 19.99, False, False),
        (20.01, 20.01, True, True),
    ],
)
def test_damped_half(total_db: float, p2_db: float, total_ok: bool, p2_ok: bool) -> None:
    held = _run(-14.0, p2_db=-16.0)
    damped = _run(-14.0 - total_db, p2_db=-16.0 - p2_db)
    r = t9.damped(held, damped)
    assert r.total_drop_db == pytest.approx(total_db, abs=1e-9)
    assert r.partial2_drop_db == pytest.approx(p2_db, abs=1e-9)
    assert (r.total_passed, r.partial2_passed, r.passed) == (total_ok, p2_ok, total_ok and p2_ok)
    assert str(r).count("FAIL") == (not total_ok) + (not p2_ok)


def test_the_old_80_db_criterion_is_not_the_one() -> None:
    """ADR-0002 Q4: the core's damped C3 sits about 36-40 dB below C4, 40-44 dB short of
    DESIGN.md's old 80 dB; under the amended criterion such a run can pass."""
    held = _run(-14.0, p2_db=-16.0)
    damped = _run(-14.0 - 23.0, p2_db=-16.0 - 35.0)  # C3 37 dB below C4
    assert t9.held(damped).level_db == pytest.approx(-37.0, abs=1e-9)
    assert t9.damped(held, damped).passed


def test_a_silent_damped_string_passes_and_a_silent_reference_is_an_error() -> None:
    held = _run(-14.0, p2_db=-16.0)
    silent = t9.T9Run(FS, ONSET, np.zeros((3, N)), _decay(0.0), np.zeros((3, N)))
    r = t9.damped(held, silent)
    assert r.total_drop_db == math.inf and r.partial2_drop_db == math.inf and r.passed
    assert t9.held(silent).level_db == -math.inf and not t9.held(silent).passed
    with pytest.raises(ValueError, match="no reference energy"):
        t9.damped(silent, held)  # the held run is the reference
    with pytest.raises(ValueError, match="no reference energy"):
        t9.held(t9.T9Run(FS, ONSET, _decay(0.0), np.zeros((3, N))))


def test_bad_telemetry_is_refused() -> None:
    good = _run(-14.0, p2_db=-16.0)
    with pytest.raises(ValueError, match="c3_partial2: the run has no such telemetry"):
        t9.damped(good, _run(-30.0))
    with pytest.raises(ValueError, match="finite and >= 0"):
        t9.held(t9.T9Run(FS, ONSET, -_decay(0.0), _decay(0.0)))
    nan = _decay(0.0)
    nan[1, 5] = np.nan
    with pytest.raises(ValueError, match="finite and >= 0"):
        t9.held(t9.T9Run(FS, ONSET, nan, _decay(0.0)))
    with pytest.raises(ValueError, match="outside the"):
        t9.held(t9.T9Run(FS, N - 100, _decay(0.0), _decay(0.0)))
    with pytest.raises(ValueError, match="rates differ"):
        t9.damped(good, t9.T9Run(44100.0, ONSET, _decay(0), _decay(0), _decay(0)))
    with pytest.raises(ValueError, match="no contact onset"):
        t9.contact_onset(np.zeros(10))
    with pytest.raises(ValueError, match="expected"):
        t9.key_energy(np.zeros((2, 3, 4)))
    with pytest.raises(ValueError, match="expected"):
        t9.key_energy(np.zeros((3, 0)))
    # A selection that matched no string: silence, for the damped half, would be a pass.
    none = np.zeros((0, N))
    with pytest.raises(ValueError, match="c3: expected"):
        t9.damped(good, t9.T9Run(FS, ONSET, none, _decay(0.0), none))
