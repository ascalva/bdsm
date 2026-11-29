"""Analysis tools on synthetic signals with known answers."""

from __future__ import annotations

import numpy as np
import pytest

from pmtools.analysis import features as F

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
