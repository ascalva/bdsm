# -- Mics / Kinds: how eight generic microphones hear a sound wave ---------------------------------
# OBJECT:    for each kind of microphone two curves over the frequency: how much it hears of the
#            pressure, and how much of the air's motion.
# INVARIANT: a published level comes with the phase of the filter that has this level and answers
#            soonest, so a sound from the front is not heard before it arrives: what is there
#            earlier has 25 dB less energy than the rest, or more. At 1 kHz a sound from the front
#            is heard as a plain pressure microphone hears it, within 0.1 dB.
# ENFORCED:  test: tests/python/test_mics_kinds.py.
# SEE:       ADR-0007 2.3 (the kinds, their sources, and how well they agree with published plots);
#            make.py (which puts the curves into the air's file).
"""The two curves of a microphone.

A microphone's signal is a mixture of the pressure at it and of the air's motion past it,

    s = A(f) p - B(f) U . u

    p     the pressure [Pa]
    U     the air's velocity times rho c, so that a plane wave has |U| = p [Pa]
    u     the direction in which the microphone points

For a plane wave from the angle theta off its axis that is s = (A + B cos theta) p. With A = 1 and
B = 0 it hears all round, with A = 0 and B = 1 it is a figure of eight, with both 1/2 a cardioid.
The ideal kind has just that, at all frequencies, and needs no curves. A real one has a body that
casts a shadow, slits that shut at low frequencies, a membrane with a resonance. ADR-0007 2.3 says
which of these matters. The kinds are generic: each is drawn through a few values that several
makers published, and is no copy of any product.

Where the numbers come from
---------------------------
    small omni         a pressure capsule at the end of a cylinder 19 mm thick. The sound bends
                       round it: A and B are the best two curves for the computed diffraction
                       (_CYLINDER), and the whole is flat on the axis up to 10 kHz, as published.
    wide cardioid,     one membrane that is open behind through a delay. Far from the source the
    small cardioid     motion's part loses bass with one pole (at 40 and 75 Hz); the lift on the
                       axis is published.
    large omni,        two membranes back to back, whose mixture is chosen electrically. Below about
    large cardioid,    100 Hz the second one shuts the rear entrance and takes the bass from the
    large figure 8     motion's part alone, so that a cardioid becomes an omni there. The curves on
                       the axis are published.
    ribbon             a strip of foil that moves with the air: a resonance at 45 Hz with Q = 0.8,
                       and the broadcaster's published curve in the treble.
    moving coil        a stage microphone, from its published curves on the axis and round about.

A published curve is a level without a phase. It gets the phase of the filter that has this level
and answers soonest (soonest()). The shares of a mixture are plain numbers that change slowly with
the frequency, without a phase of their own.

Not here: the averaging over a wide membrane, for which the field at several places is needed; and
the boundary and the contact microphone, which hear with another formula (ADR-0007 2.3).
"""

from __future__ import annotations

import math
from collections.abc import Callable

import numpy as np

SOUND_M_S = 343.2  # at 20 degrees C, for the diffraction

NAMES = (
    "small_omni",
    "wide_cardioid",
    "small_cardioid",
    "large_omni",
    "large_cardioid",
    "large_figure_8",
    "ribbon",
    "moving_coil",
)

# The end of a cylinder of radius r, with p and U taken at the middle of the membrane: for each k r
# (k the wavenumber) size and phase [degrees] of the best A and B, from the computed diffraction.
_CYLINDER = np.array(
    [
        # k r, |A|, arg A, |B|, arg B
        [0.01, 1.00, 0.0, 0.0072, 90.0],
        [0.25, 0.99, 1.0, 0.18, 83.0],
        [0.50, 0.98, 2.0, 0.36, 78.0],
        [0.75, 0.99, 4.0, 0.53, 72.0],
        [1.00, 1.01, 5.0, 0.71, 67.0],
        [1.25, 1.04, 6.0, 0.90, 62.0],
        [1.50, 1.08, 6.0, 1.12, 56.0],
        [1.75, 1.12, 5.0, 1.31, 48.0],
        [2.00, 1.14, 2.0, 1.46, 39.0],
        [2.50, 1.13, -3.0, 1.61, 23.0],
        [3.00, 1.06, -7.0, 1.61, 11.0],
    ]
)
_SMALL_BODY_M = 19e-3  # the diameter of a small microphone's body

# Published curves on the axis: frequency [Hz], level [dB].
_SMALL_OMNI = ((20, 0), (10000, 0), (15000, 1), (20000, -2))
_WIDE_CARDIOID = ((20, 0), (3000, 0), (10000, 2), (20000, -1))
_SMALL_CARDIOID = ((20, 0), (3000, 0), (8500, 2), (20000, -1))
_LARGE_OMNI = ((20, 0), (4000, 0), (9000, 4.5), (14000, 1), (20000, -7))
_LARGE_CARDIOID = ((20, 0), (3000, 0), (9000, 2.5), (14000, -2), (20000, -10))
_LARGE_FIGURE_8 = ((20, 0), (2000, 0), (5500, 2.5), (12000, -3), (20000, -13))
_RIBBON = ((20, 0), (9000, 0), (15000, -3.5), (20000, -8))
_MOVING_COIL = (
    *((50, -10), (100, -4.5), (200, 0), (400, -1.3), (1000, 0), (2000, 0.7), (4000, 3.5)),
    *((6000, 6.4), (8000, 2.2), (9000, 4.2), (12000, 2), (16000, -8.5), (20000, -16)),
)
# How much of the pressure two kinds have in their mixture (the rest is the motion's), from the
# published plots round about: frequency [Hz], share.
_WIDE_CARDIOID_SHARE = ((100, 0.75), (1000, 0.70), (8000, 0.60))
_MOVING_COIL_SHARE = ((125, 0.65), (1000, 0.53), (4000, 0.37), (8000, 0.38))


def _over_the_logarithm(freq_hz: np.ndarray, curve: tuple[tuple[float, float], ...]) -> np.ndarray:
    """A curve's values, straight between its points over the logarithm of the frequency, and its
    first and last value beyond them."""
    at, value = np.array(curve, dtype=float).T
    return np.interp(np.log(freq_hz), np.log(at), value)


def soonest(level: Callable[[np.ndarray], np.ndarray], freq_hz: np.ndarray) -> np.ndarray:
    """The response that has the sizes level(f) and, of all that have them, answers soonest (the
    minimum phase), at the frequencies asked for.

    The logarithm of such a response has a real part, the logarithm of its size, whose inverse
    transform folded onto positive times gives the whole. On a grid of 1.5 Hz up to 48 kHz."""
    size, rate = 1 << 16, 96000.0
    grid = np.arange(size // 2 + 1) * rate / size
    in_time = np.fft.irfft(np.log(np.maximum(level(np.maximum(grid, 1.0)), 1e-5)), size)
    in_time[1 : size // 2] *= 2.0
    in_time[size // 2 + 1 :] = 0.0
    return np.interp(freq_hz, grid, np.exp(np.fft.rfft(in_time)))


def _on_axis(freq_hz: np.ndarray, curve: tuple[tuple[float, float], ...]) -> np.ndarray:
    """A published curve as a response that answers soonest."""
    return soonest(lambda f: 10.0 ** (_over_the_logarithm(f, curve) / 20.0), freq_hz)


def _without_bass(freq_hz: np.ndarray, from_hz: float) -> np.ndarray:
    """One pole: 3 dB down at from_hz, 6 dB less for every octave below."""
    return 1j * freq_hz / (from_hz + 1j * freq_hz)


def _cylinder(freq_hz: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """A and B of a pressure capsule at the end of a small microphone's body, from _CYLINDER; its
    last line beyond 17 kHz."""
    kr = np.minimum(math.pi * freq_hz * _SMALL_BODY_M / SOUND_M_S, _CYLINDER[-1, 0])
    size_a, turn_a, size_b, turn_b = (np.interp(kr, _CYLINDER[:, 0], c) for c in _CYLINDER.T[1:])
    a = size_a * np.exp(1j * np.radians(turn_a))
    return a, size_b * np.exp(1j * np.radians(turn_b))


# ==================================================================================================
# The kinds
# ==================================================================================================


def _small_omni(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    a, b = _cylinder(f)
    # What the body does on the axis is taken out again: there the published curve holds.
    even = soonest(lambda x: 1.0 / np.abs(sum(_cylinder(x))), f)
    whole = _on_axis(f, _SMALL_OMNI) * even
    return whole * a, whole * b


def _wide_cardioid(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    share = _over_the_logarithm(f, _WIDE_CARDIOID_SHARE)
    whole = _without_bass(f, 40.0) * _on_axis(f, _WIDE_CARDIOID)
    return whole * share, whole * (1.0 - share)


def _small_cardioid(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    whole = _without_bass(f, 75.0) * _on_axis(f, _SMALL_CARDIOID)
    return whole * 0.51, whole * 0.49


def _large_omni(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    whole = _on_axis(f, _LARGE_OMNI)
    return whole, np.zeros_like(whole)


def _large_cardioid(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    whole = _on_axis(f, _LARGE_CARDIOID)
    return 0.5 * whole, 0.5 * whole * _without_bass(f, 100.0)


def _large_figure_8(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    whole = _on_axis(f, _LARGE_FIGURE_8) * _without_bass(f, 100.0)
    return np.zeros_like(whole), whole


def _ribbon(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    s, q = 1j * f / 45.0, 0.8  # the foil's own resonance: 45 Hz, and how sharp it is
    whole = s * s / (s * s + s / q + 1.0) * _on_axis(f, _RIBBON)
    return np.zeros_like(whole), whole


def _moving_coil(f: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    share = _over_the_logarithm(f, _MOVING_COIL_SHARE)
    whole = _on_axis(f, _MOVING_COIL)
    return whole * share, whole * (1.0 - share)


_KINDS = {
    "small_omni": _small_omni,
    "wide_cardioid": _wide_cardioid,
    "small_cardioid": _small_cardioid,
    "large_omni": _large_omni,
    "large_cardioid": _large_cardioid,
    "large_figure_8": _large_figure_8,
    "ribbon": _ribbon,
    "moving_coil": _moving_coil,
}


def curves(name: str, freq_hz: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """A and B of a kind (one of NAMES) at frequencies above zero, complex (overview)."""
    return _KINDS[name](np.asarray(freq_hz, dtype=float))


def table(freq_hz: np.ndarray) -> dict[str, np.ndarray]:
    """Every kind's curves at these frequencies as the air's file has them: (frequencies, 4), the
    real and the imaginary part of A, then of B."""
    out = {}
    for name in NAMES:
        a, b = curves(name, freq_hz)
        out[f"kind.{name}"] = np.stack([a.real, a.imag, b.real, b.imag], axis=1)
    return out
