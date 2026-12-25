# -- FEM / Near field: what each mode of a board sends to a microphone, close by or far away -------
# OBJECT:    two weights for every mode and microphone, on the mode's acceleration and on its
#            velocity, whose sum is the sound pressure at the microphone.
# INVARIANT: exact, up to quadrature, for a flat board in an endless wall and a mode that swings at
#            its own frequency, at any distance; far away the weights are board_standin.py's.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_mic_weights_match_a_plain_quadrature and
#            test_far_away_the_weights_are_the_far_fields.
# SEE:       board_standin.py ("Radiation": the same weights where the mic is far away); ADR-0004
#            4.4 (what the far field gets wrong at 2.5 m: up to 18 dB above 5 kHz).
"""Rayleigh's integral over the board, for every mode at its own frequency.

Every point of a swinging board sends out a small spherical wave. At a microphone these waves
arrive with their own delays and strengths, and their sum is the pressure (Rayleigh's integral; it
holds for a flat plate set in an endless wall, which keeps the two sides of the board apart):

    p(t) = rho_0 / (2 pi) int int a(x, y, t - R/c) / R dA                             [Pa]

    a          the acceleration of the board at (x, y) [m/s^2]
    R          the distance from there to the microphone [m]
    rho_0, c   the density of air [kg/m^3] and the speed of sound in it [m/s]

For a mode that swings at its own frequency omega_n, a delay is a turn of the phase. With r_0 the
microphone's distance from the board's centre, whose delay r_0 / c all points share and which is
left out here, the integral becomes one complex number per mode,

    G_n = rho_0 / (2 pi) int int phi_n e^(-i k_n (R - r_0)) / R dA,    k_n = omega_n / c,

with phi_n the mode's deflection [1/sqrt(kg)], and the pressure becomes, as in board_standin.py,

    p(t) = sum_n [ Re(G_n) a_n(t) - omega_n Im(G_n) v_n(t) ].

board_standin.py puts the microphone far away. Then all R in the denominator are r_0, the waves are
flat, and the integral has a closed form. From 2.5 m a board of 2 m does not look like that: below
2.5 kHz the difference is small, above 5 kHz the far field is up to 18 dB too low (ADR-0004 4.4),
because the short waves' beams reach the microphone from their own part of the board.

How it is computed
------------------
phi_n is a sum of products of sines, so G_n is the same sum of the integrals

    T_ij(k) = int int sin(i pi x / a) sin(j pi y / b) e^(-i k (R - R_c)) / R dA

at k = k_n. For one k, all of them together are two matrix products over a grid of points. The grid
is made of Gauss panels short enough for the plate's waves and the air's at once.

There are thousands of modes, each with a k of its own. But T_ij(k) is a smooth function of k:
R - R_c lies between -d and +d, where R_c is the middle and d half the spread of the distances, so T
turns no faster than cos(d k). A smooth function is known from its values at evenly spaced k. Here
the spacing is a quarter of the widest that would still determine it, pi / d, and each k_n takes the
polynomial through its ten nearest nodes, which is right to about 1e-5. That is some 150 grids for a
microphone instead of thousands.
"""

from __future__ import annotations

import math

import numpy as np
from numpy.polynomial.legendre import leggauss

from bdsmtools.fem.board_standin import AIR_DENSITY_KG_M3, SOUND_SPEED_M_S, MicSpec
from bdsmtools.fem.plate_functions import PlateFunctions

NODES = 10  # the nodes in k that each mode's polynomial goes through


def _panels(length_m: float, wavenumber: float) -> tuple[np.ndarray, np.ndarray]:
    """Gauss points and weights [m] on 0..length_m for functions that turn no faster than
    wavenumber [rad/m]: panels over which such a function turns by at most 10 rad, eight points in
    each, which leaves an error below 1e-6."""
    count = max(1, math.ceil(length_m * wavenumber / 10.0))
    edges = np.linspace(0.0, length_m, count + 1)
    g, w = leggauss(8)
    half = 0.5 * np.diff(edges)[:, None]
    middle = 0.5 * (edges[1:] + edges[:-1])[:, None]
    return (middle + half * g).ravel(), (half * w).ravel()


def _lagrange(at: np.ndarray, nodes: np.ndarray) -> np.ndarray:
    """The weights with which the values at the nodes 0, 1, 2, ... give a polynomial's value at the
    places at: (nodes, places). For a place in the middle of ten nodes they stay below 1."""
    out = np.ones((len(nodes), len(at)))
    for a, na in enumerate(nodes):
        for nb in nodes:
            if nb != na:
                out[a] *= (at - nb) / (na - nb)
    return out


def mic_weights(
    plate: PlateFunctions,
    shapes: np.ndarray,
    freq_hz: np.ndarray,
    mics: tuple[MicSpec, ...],
    air_density: float = AIR_DENSITY_KG_M3,
    sound_speed: float = SOUND_SPEED_M_S,
) -> tuple[np.ndarray, np.ndarray]:
    """The weights on the modes' accelerations [Pa s^2/m] and on their velocities [Pa s/m], two
    arrays (mics, N).

    shapes: the modes as coordinates of the plate's functions, (functions, N): the first rows of
    BoardModes.shapes. freq_hz: their frequencies, ascending. mics: relative to the centre of the
    plate, and not on it (z_m != 0). The delay r_0 / c of each mic is not in the weights."""
    omega = 2.0 * math.pi * freq_hz
    k = omega / sound_speed
    a, b = plate.length_x_m, plate.width_y_m
    # A mode's deflection is a sum of W sin sin; the functions that only shear do not deflect.
    moving = np.flatnonzero(plate.amp_w)
    i, j = plate.i[moving], plate.j[moving]
    amount = plate.amp_w[moving, None] * shapes[moving]
    x, wx = _panels(a, i.max() * math.pi / a + k[-1])
    y, wy = _panels(b, j.max() * math.pi / b + k[-1])
    sines_x = np.sin(np.outer(np.arange(1, i.max() + 1) * math.pi / a, x)) * wx
    sines_y = np.sin(np.outer(y, np.arange(1, j.max() + 1) * math.pi / b)) * wy[:, None]

    g = np.zeros((len(mics), len(k)), dtype=complex)
    for m, mic in enumerate(mics):
        dx = x - 0.5 * a - mic.dx_m
        dy = y - 0.5 * b - mic.dy_m
        r = np.sqrt(dx[:, None] ** 2 + dy[None, :] ** 2 + mic.z_m**2)
        r_c, d = 0.5 * (r.max() + r.min()), 0.5 * (r.max() - r.min())
        step = 0.25 * math.pi / d
        # Node q stands at k = q step. A mode's ten nodes begin at first; below k = 0 they are as
        # good as above it.
        place = k / step
        first = np.floor(place).astype(int) - (NODES // 2 - 1)
        weight = _lagrange(place - first, np.arange(NODES))
        for q in range(first[0], first[-1] + NODES):
            # The modes that use this node lie side by side, since first grows with the frequency.
            lo, hi = np.searchsorted(first, [q - NODES + 1, q + 1])
            if lo == hi:
                continue
            turn = -(q * step) * (r - r_c)
            t = sines_x @ ((np.cos(turn) + 1j * np.sin(turn)) / r) @ sines_y
            here = weight[q - first[lo:hi], np.arange(lo, hi)]
            g[m, lo:hi] += here * (t[i - 1, j - 1] @ amount[:, lo:hi])
        r_0 = math.sqrt(mic.dx_m**2 + mic.dy_m**2 + mic.z_m**2)
        # Over the board (z < 0) the same motion pushes the air the other way.
        side = 1.0 if mic.z_m >= 0.0 else -1.0
        g[m] *= side * air_density / (2.0 * math.pi) * np.exp(-1j * k * (r_c - r_0))
    return g.real, -omega * g.imag
