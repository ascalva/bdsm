"""Top-octave sub-stepping (ADR-0002 section 6, step A6) from Python: the selection table's data
is current (a re-measurement of e(K) matches it), the selection rule agrees with pmcore's, the
scene field, and PROGRESS's contact-aliasing measurement (M2) reproduced and fixed."""

from __future__ import annotations

import math

import numpy as np
import pytest

pmcore = pytest.importorskip("pmcore")

from pmtools.analysis import substep_table as st  # noqa: E402
from pmtools.render import ladders  # noqa: E402


def test_band_error_uses_bands_within_40_db_of_the_loudest() -> None:
    ref = np.array([0.0, -10.0, -39.0, -41.0, -60.0])
    lv = ref + np.array([0.1, -0.3, 0.5, 9.0, -9.0])
    assert st.band_error_db(lv, ref) == pytest.approx(0.5)


def test_select_matches_pmcore_at_every_key_and_rate() -> None:
    for fs in st.RATES:
        for note in st.NOTES:
            errors = [pmcore.substep_error_db(note, float(fs), k) for k in range(1, st.K_MAX + 1)]
            stored = [None if math.isnan(e) else e for e in errors]
            for tol in (0.5, 1.0, 2.0):
                assert st.select(stored, tol) == pmcore.substep_count(note, float(fs), tol), (
                    fs,
                    note,
                    tol,
                )


@pytest.mark.parametrize("note", [96, 108])
def test_the_table_is_current(note: int) -> None:
    """A re-measurement of e(1) and of the selected e(K) at 48 kHz equals the stored values: the
    table was generated from today's key (regenerate it when the key tables change)."""
    fs = 48000
    k = pmcore.substep_count(note, float(fs))
    ref = st.band_levels_db(st.render(note, fs, st.K_REF), fs)
    for kk in sorted({1, k}):
        e = st.band_error_db(st.band_levels_db(st.render(note, fs, kk), fs), ref)
        assert e == pytest.approx(pmcore.substep_error_db(note, float(fs), kk), abs=0.01)
    assert pmcore.substep_error_db(note, float(fs), k) <= 1.0


def test_scene_substeps_reach_the_key() -> None:
    a, _ = ladders.take(105, 127, 0.05, 48000)
    b, _ = ladders.take(105, 127, 0.05, 48000, substeps=4)
    assert np.max(np.abs(a)) > 0.0
    assert not np.array_equal(a, b)


def test_contact_aliasing_reproduced_and_fixed() -> None:
    """PROGRESS "Contact aliasing" (M2, velocity 127, one string, the point hammer of M2): C7 at
    48 kHz against 96 kHz decimated was +2.3 dB at 2-4 kHz, +8.2 dB at 8-12 kHz and -5.5 dB at
    12-16 kHz, contact 1.083 against 1.094 ms. With K = 2 sub-steps at 48 kHz (the 96 kHz
    contact: test_substep.cpp counts its 105 sub-steps) every band from 250 Hz to 16 kHz is within
    0.6 dB of the 96 kHz render, and the contact within one host sample."""
    before = ladders.aliasing_comparison(96, 127, 48000, hammer_width_m=0.0)
    bands = before["band_level_diff_db"]
    assert bands["2000-4000"] == pytest.approx(2.3, abs=0.05)
    assert bands["8000-12000"] == pytest.approx(8.2, abs=0.05)
    assert bands["12000-16000"] == pytest.approx(-5.5, abs=0.05)
    assert before["contact_ms_1x"] == pytest.approx(1.083, abs=1e-3)
    after = ladders.aliasing_comparison(96, 127, 48000, substeps=2, hammer_width_m=0.0)
    assert max(abs(v) for v in after["band_level_diff_db"].values()) < 0.6
    assert after["contact_ms_1x"] == pytest.approx(after["contact_ms_2x"], abs=1e3 / 48000)


def test_contact_aliasing_against_a_4x_render() -> None:
    """ADR-0002 6.9 against a 192 kHz render (C7, one string, point hammer, the M2 board): the
    worst band is 9.9 dB at 48 kHz and under 0.8 dB with K = 4 (the ADR's design measured 9.90
    and 0.68 dB)."""
    import itertools

    from scipy import signal

    def bands(x: np.ndarray) -> np.ndarray:
        f, p = signal.welch(x, fs=48000, nperseg=4096)
        return np.array(
            [
                10 * np.log10(p[(f >= lo) & (f < hi)].sum())
                for lo, hi in itertools.pairwise(ladders.BANDS_HZ)
            ]
        )

    x4, _ = ladders.take(96, 127, 0.5, 192000, hammer_width_m=0.0)
    ref = bands(signal.resample_poly(x4, 1, 4))
    host, _ = ladders.take(96, 127, 0.5, 48000, hammer_width_m=0.0)
    sub, _ = ladders.take(96, 127, 0.5, 48000, substeps=4, hammer_width_m=0.0)
    assert np.max(np.abs(bands(host) - ref)) == pytest.approx(9.9, abs=0.1)
    assert np.max(np.abs(bands(sub) - ref)) < 0.8
