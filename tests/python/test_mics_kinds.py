# -- Tests / Kinds of microphones: their two curves against what is published ----------------------
# OBJECT:    bdsmtools.mics.kinds: A and B of eight generic microphones.
# INVARIANT: the patterns agree with published plots as closely as ADR-0007 2.3 says; the filter
#            made of a level is the one that answers soonest.
# ENFORCED:  test: this file.
# SEE:       ADR-0007 2.3.
"""The curves of the microphones."""

from __future__ import annotations

import math

import numpy as np
import pytest

from bdsmtools.mics import kinds


def level_db(x: np.ndarray) -> np.ndarray:
    """The level of a response."""
    return 20.0 * np.log10(np.maximum(np.abs(x), 1e-12))


# Single values read off published plots of the pattern round about (ADR-0007 2.3): the level at an
# angle, against the front at the same frequency.
PUBLISHED = {
    ("small_omni", 5000.0): {90: -2.3, 180: -2.2},
    ("small_omni", 10000.0): {90: -5.2, 180: -5.4},
    ("small_cardioid", 125.0): {60: -2.6, 90: -6.0, 120: -10.4},
    ("small_cardioid", 1000.0): {60: -2.6, 90: -6.0, 120: -11.3},
    ("small_cardioid", 8000.0): {60: -3.1, 90: -7.5, 120: -13.0},
    ("large_cardioid", 125.0): {60: -2.7, 90: -5.0, 120: -7.4},
    ("large_cardioid", 250.0): {60: -2.9, 90: -5.7, 120: -8.8},
    ("large_cardioid", 1000.0): {60: -2.9, 90: -6.5, 120: -12.1},
    ("moving_coil", 125.0): {90: -3.8, 180: -10.8},
    ("moving_coil", 1000.0): {90: -5.5},
    ("moving_coil", 4000.0): {90: -8.7},
    ("moving_coil", 8000.0): {90: -8.3},
}


@pytest.mark.parametrize(("name", "freq_hz"), list(PUBLISHED))
def test_the_pattern_round_about(name, freq_hz):
    """A plane wave from the angle theta makes A + B cos theta. Against the published values:
    within 1.3 dB up to 5 kHz and within 2.5 at 8 and 10 kHz, as the ADR says. Left out is what it
    names as different: straight behind a cardioid."""
    a, b = (c[0] for c in kinds.curves(name, np.array([freq_hz])))
    for angle, published in PUBLISHED[name, freq_hz].items():
        ours = level_db((a + b * math.cos(math.radians(angle))) / (a + b))
        assert abs(ours - published) < (1.35 if freq_hz <= 5000.0 else 2.55)


def test_what_each_kind_is():
    """At 1 kHz all hear the front like a pressure microphone of the same size, to 0.04 dB measured
    on 25 December 2026. The figures of eight hear nothing of the pressure, the large omni nothing
    of the motion. The large cardioid's second membrane makes it an omni in the lowest bass: at 10
    Hz it hears the back within 2 dB of the front, at 1 kHz more than 20 dB less."""
    for name in kinds.NAMES:
        a, b = kinds.curves(name, np.array([1000.0]))
        assert abs(level_db(a + b)[0]) < 0.1
    freq = np.geomspace(20.0, 14000.0, 50)
    assert not np.any(kinds.curves("large_omni", freq)[1])
    assert not np.any(kinds.curves("large_figure_8", freq)[0])
    assert not np.any(kinds.curves("ribbon", freq)[0])
    a, b = kinds.curves("large_cardioid", np.array([10.0, 1000.0]))
    behind = level_db((a - b) / (a + b))
    assert behind[0] > -2.0 and behind[1] < -20.0


def test_the_filter_that_answers_soonest():
    """One pole in samples, (1 - p) / (1 - p z^-1), answers soonest of all that have its level: its
    pole and its zero lie inside the unit circle. Its level alone gives back the whole of it, at the
    frequencies of the grid to rounding (2e-15 measured on 25 December 2026)."""
    pole, rate = 0.9, 96000.0

    def whole(freq_hz: np.ndarray) -> np.ndarray:
        return (1.0 - pole) / (1.0 - pole * np.exp(-2j * math.pi * freq_hz / rate))

    freq = np.array([1, 10, 100, 1000, 10000, 20000]) * rate / 65536.0
    ours = kinds.soonest(lambda f: np.abs(whole(np.where(f <= 1.0, 0.0, f))), freq)
    np.testing.assert_allclose(ours, whole(freq), rtol=1e-9)


def test_nothing_is_heard_before_it_arrives():
    """A click from the front, back in time from its response up to 48 kHz: the energy before the
    click is 26 dB below the rest for the small omni, whose table of the bent sound is good to a
    degree or so, and 65 dB or more for the others (measured on 25 December 2026)."""
    count, rate = 1 << 16, 96000.0
    freq = np.maximum(np.arange(count // 2 + 1) * rate / count, 1.0)
    for name in kinds.NAMES:
        click = np.fft.irfft(sum(kinds.curves(name, freq)), count) ** 2
        before = click[count // 2 :].sum() / click.sum()
        assert 10.0 * math.log10(before) < (-25.0 if name == "small_omni" else -60.0)


def test_the_table_of_the_file():
    """For every kind a line for each frequency: the real and the imaginary part of A, then of B."""
    freq = np.array([100.0, 3000.0])
    table = kinds.table(freq)
    assert list(table) == [f"kind.{name}" for name in kinds.NAMES]
    a, b = kinds.curves("wide_cardioid", freq)
    np.testing.assert_array_equal(
        table["kind.wide_cardioid"][1], [a[1].real, a[1].imag, b[1].real, b[1].imag]
    )
