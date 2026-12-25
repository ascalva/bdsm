"""Analysis tools on synthetic signals with known answers."""

from __future__ import annotations

import numpy as np
import pytest

from bdsmtools.analysis import features as F

FS = 48000.0


@pytest.mark.parametrize("bandwidth_hz", [10.0, 30.0, 50.0])
@pytest.mark.parametrize("t0", [0.0, 0.5, 1.0])
def test_measure_partial_recovers_a_known_partial(bandwidth_hz: float, t0: float) -> None:
    """x = A exp(-sigma t) cos(2 pi f t + phi): frequency, decay and the amplitude at the
    start of the analysis window, A exp(-sigma t0), for any bandwidth. The amplitude used
    to be evaluated guard = ntaps // 2 samples (about 2 / bandwidth s) into the window:
    0.67 instead of 1.0 at 10 Hz for sigma 2."""
    a, sigma, f, phi = 0.7, 3.0, 440.0, 0.3
    t = np.arange(int(3.0 * FS)) / FS
    x = a * np.exp(-sigma * t) * np.cos(2.0 * np.pi * f * t + phi)
    p = F.measure_partial(x, FS, 441.0, bandwidth_hz, t0=t0)
    assert p.freq_hz == pytest.approx(f, abs=1e-6)
    assert p.decay_per_s == pytest.approx(sigma, rel=1e-6)
    assert p.amplitude == pytest.approx(a * np.exp(-sigma * t0), rel=1e-3)
    assert p.t60_s == pytest.approx(F.LN_1000 / sigma, rel=1e-6)


@pytest.mark.parametrize("even", [True, False])
def test_partial_swing_tells_one_clock_from_many(even: bool) -> None:
    """Sixty decaying partials between 700 Hz and 8 kHz, each the sum of three strings about a cent
    apart. With the same three offsets for all, their dips lie at the same f t and the common swing
    is as large as each one's own beat would be; with offsets of its own for each, every partial
    beats as far, but the common swing is what the mean of sixty strangers leaves."""
    rng = np.random.default_rng(5)
    freqs = np.linspace(700.0, 8000.0, 60) + rng.uniform(-20.0, 20.0, 60)
    t = np.arange(int(3.0 * FS)) / FS
    x = np.zeros_like(t)
    for f in freqs:
        cents = np.array([1.0, 0.0, -1.0]) if even else rng.uniform(-1.0, 1.0, 3)
        for k, c in enumerate(cents):
            phase = 2.0 * np.pi * f * 2.0 ** (c / 1200.0) * t
            x += (1.0, 0.9, 0.8)[k] * np.exp(-1.5 * t) * np.sin(phase)
    s = F.partial_swing(x, FS, freqs)
    assert s.partials == 60
    if even:
        assert s.common_db > 3.0 and s.own_db < 0.5 * s.common_db, s
    else:
        assert s.common_db < 1.0 and s.own_db > 2.5, s
