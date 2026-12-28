# -- Blocks / Courses: one mode of the board over a block of 32 samples ----------------------------
# OBJECT:    what a mode does in a block: how its state goes over from one block's start to the
#            next, what its speed is at every sample's edge, what steady and swinging forces make of
#            it; and the same mode when its courses in time are made of a few patterns, as a system
#            from block to block.
# INVARIANT: without patterns a block is the engine's own step taken 32 times, to rounding; a force
#            that is steady, or that only changes its sign from sample to sample, meets no error
#            whatever the patterns are.
# ENFORCED:  test: tests/python/test_blocks.py (against the step taken sample by sample; what the
#            references stand for; the system against a run through many blocks).
# SEE:       stepped.py (the step); design.py (which chooses the patterns); proof.py (the balance of
#            energy with 60 digits, where this file looks for it in double).
r"""The board's modes, block by block.

One mode of 1 kg, in the coordinates in which its energy is |x|^2 / 2:  x = (Omega q, v). In a
sample with the force f, held over the sample, the engine's step (stepped.py) is

    x+ = A x + b f.

A block has K = 32 samples. What the strings see of the mode is its speed at the edges of the
samples, v(0) .. v(32): the change d(m) = v(m + 1) - v(m) is what they are given, and the mean speed
(v(m) + v(m + 1)) / 2 is what a force works on.

References: two forces that do no work
--------------------------------------
Under a steady force a mode is displaced and stands still. Under one that only changes its sign from
sample to sample it stands still too, but for a swing of its speed at half the sample rate. Neither
takes any energy, however long it lasts. So no resistance could cover an error there: the first
would be a place that creeps, the second something to draw upon without limit. Both are therefore
taken out before anything is made small. Every row keeps two numbers of the forces e(0) .. e(31) of
the block before,

    phi = their mean,        sigma = their swing, (e(0) - e(1) + e(2) - ...) / K,

and the modes see only what is left of the next block's forces,

    g = e - phi - sigma (1, -1, 1, ...).

The states that belong to the two forces are

    x_rest  =  (I - A)^-1 b = (1 / Omega, 0),        x_swing = -(I + A)^-1 b = (0, -T / 2).

A mode's state is x = xi + x_rest phi + x_swing sigma, and xi has a step of its own:

    xi+ = A^K xi + B g,    B = [A^(K-1) b .. A b, b] - x_rest 1' / K - x_swing (1, -1, ..) / K.

What phi and sigma do to the rows is known without any mode: a place and a swing, one matrix each
(design.py, `rest` and `swing`). Under a steady force g is zero, and with it every error.

Patterns
--------
B and the speeds that xi makes in the block are the courses of the mode. All modes of a narrow band
of frequencies have courses that look alike, so that six or eight patterns in time say them all. A
mode then keeps two short rows of numbers: how the patterns of the force push its state (`into`),
and with which patterns its state is seen (`out`). `into` and `out` below are the courses again, as
the patterns have them.

Anchors: what leads the rows back
---------------------------------
What the patterns say of a block's speeds is not quite the change of the place that they say. So the
rows are led back at the start of every block: with the first d to the speed that the modes say (J,
the jump), and by a bump of speed over the block, (1 - cos) in shape, to their place (X, the gap).
Then nothing that was cut off or rounded can add up.

Resistances
-----------
A trifle may still be missing in the balance of energy. A resistance r that works on g alone, a mean
speed of r g(m) in every sample, covers it. Under a steady force it does nothing. For a tone that
turns by theta from block to block its real part is r (I - cos(theta) H), H being what the
references hold (`HELD`): it falls with the square of the frequency, as what is missing does.

From block to block
-------------------
`BlockSystem` puts all of this together for each mode alone, with the state (xi, J, X, phi, sigma):

    state+ = A state + B e,        mean speeds = C state + D e.

The mode cannot give energy if, for every theta, the real part of D + C (exp(j theta) - A)^-1 B has
no negative eigenvalue. `missing_resistance` looks for the least r that makes it so.
"""

from __future__ import annotations

import dataclasses
from dataclasses import dataclass

import numpy as np

from bdsmtools.blocks.stepped import Steps

K = 32  # the samples in a block

# ==================================================================================================
# What every block has in common
# ==================================================================================================

STEADY = np.ones(K)  # the steady force
SWING = (-1.0) ** np.arange(K)  # the swinging one
EDGE_SWING = (-1.0) ** np.arange(K + 1)  # its mark on the speeds at the 33 edges
# What the references take out of a force: a matrix that keeps the steady and the swinging part.
HELD = (np.outer(STEADY, STEADY) + np.outer(SWING, SWING)) / K
# From the speeds at the edges to the mean speeds in the samples.
MEAN = 0.5 * (np.eye(K, K + 1) + np.eye(K, K + 1, 1))
# The speeds at the edges whose mean speeds are the forces themselves, from a start at rest: a
# resistance of 1. From v(j) + v(j - 1) = 2 g(j - 1).
RESISTOR = np.array(
    [[2.0 * (-1.0) ** (j - 1 - n) if n < j else 0.0 for n in range(K)] for j in range(K + 1)]
)
# The changes of speed that it makes, l samples after a force of 1.
RESISTOR_LAGS = np.concatenate([[2.0], 4.0 * SWING[1:]])
# The bump: the speeds at the edges, times T, that bring a row to its place 1 farther on. Their mean
# speeds add up to 1, and it starts and ends without a kink.
BUMP = (1.0 - np.cos(2.0 * np.pi * np.arange(K + 1) / K)) / K


# ==================================================================================================
# The courses
# ==================================================================================================


@dataclass(frozen=True)
class Courses:
    """N modes of 1 kg over one block (the overview)."""

    rate_hz: float
    step: np.ndarray  # (N, 2, 2) A, one sample
    push: np.ndarray  # (N, 2) b
    block_step: np.ndarray  # (N, 2, 2) A^K
    into: np.ndarray  # (N, 2, K) B: the state at the block's end after a force in sample l
    out: np.ndarray  # (N, K + 2, 2) the speeds at the 33 edges from the state at the block's
    #                  start, and as the last row the place at the start over K T (like a speed)
    speeds: np.ndarray  # (K, N) the speed at the edge l + 1 samples after a force's sample began
    lags: np.ndarray  # (K, N) the change of speed in the l-th sample after a force of 1 N
    rest: np.ndarray  # (N,) the place under a steady 1 N [m]
    swing: np.ndarray  # (N,) the speed at the block's start under a swing of 1 N [m/s]

    def take(self, which: np.ndarray | slice) -> Courses:
        """The same for some of the modes."""
        first = {
            name: getattr(self, name)[which]
            for name in ("step", "push", "block_step", "into", "out", "rest", "swing")
        }
        return dataclasses.replace(
            self, speeds=self.speeds[:, which], lags=self.lags[:, which], **first
        )


def courses(steps: Steps, rate_hz: float) -> Courses:
    """The courses of modes with these steps, each brought to a mass of 1 kg."""
    n, T = len(steps.c_q), 1.0 / rate_hz
    h, turn = 0.5 * T, steps.turn_per_s
    gain = steps.y0 * steps.mass_kg
    # 1. The step in the coordinates (Omega q, v).
    qq = 1.0 - h * steps.c_q
    vv = 1.0 - h * steps.c_q - steps.delta
    A = np.empty((n, 2, 2))
    A[:, 0, 0], A[:, 0, 1] = qq, h * (1.0 + vv) * turn
    A[:, 1, 0], A[:, 1, 1] = -steps.c_q / turn, vv
    b = np.stack([h * gain * turn, gain], axis=1)
    # 2. 32 of them: x is what a force leaves k samples later, seen the row that reads the speed.
    left = np.empty((n, 2, K))
    seen = np.empty((n, K + 1, 2))
    speeds = np.empty((K, n))
    x, row, block = b, np.tile([0.0, 1.0], (n, 1)), np.tile(np.eye(2), (n, 1, 1))
    for k in range(K):
        left[:, :, K - 1 - k], speeds[k], seen[:, k] = x, x[:, 1], row
        x = np.einsum("nij,nj->ni", A, x)
        row = np.einsum("nj,nji->ni", row, A)
        block = np.einsum("nij,njk->nik", A, block)
    seen[:, K] = row
    # 3. The states of the two references, and the courses without them.
    x_rest = np.linalg.solve(np.eye(2) - A, b[:, :, None])
    x_swing = -np.linalg.solve(np.eye(2) + A, b[:, :, None])
    out = np.zeros((n, K + 2, 2))
    out[:, : K + 1] = seen
    out[:, K + 1, 0] = 1.0 / (turn * K * T)
    return Courses(
        rate_hz=rate_hz,
        step=A,
        push=b,
        block_step=block,
        into=left - x_rest * STEADY / K - x_swing * SWING / K,
        out=out,
        speeds=speeds,
        lags=np.diff(speeds, axis=0, prepend=0.0),
        rest=x_rest[:, 0, 0] / turn,
        swing=x_swing[:, 1, 0],
    )


def near_edges(speeds: np.ndarray) -> np.ndarray:
    """(N, K + 1, K): the speeds at the edges that the forces of the same block make, from
    `Courses.speeds`."""
    out = np.zeros((speeds.shape[1], K + 1, K))
    for j in range(1, K + 1):
        out[:, j, :j] = speeds[j - 1 :: -1].T
    return out


# ==================================================================================================
# A mode by itself, from block to block
# ==================================================================================================


class BlockSystem:
    """Each mode by itself as a system from block to block (the overview, last section): `A`
    (N, 6, 6), `B` (N, 6, K), `C` (N, K, 6) and `D` (N, K, K)."""

    def __init__(
        self, c: Courses, into: np.ndarray, out: np.ndarray, resistance: np.ndarray
    ) -> None:
        """c: the exact courses; into, out: these as the patterns have them (or c's own);
        resistance: r of the overview for each mode [m/s per N]."""
        n, T = len(into), 1.0 / c.rate_hz
        # 1. The speeds that the block's own forces make, and what the references stand for: the
        #    resistance has its part in all three.
        near = near_edges(c.speeds) + RESISTOR * resistance[:, None, None]
        swing = c.swing - 2 * K * resistance
        rest = c.rest + K * T * resistance
        edges, place = out[:, : K + 1], K * T * out[:, K + 1]
        way = T * MEAN.sum(axis=0)  # from the speeds at the edges to a block's way

        def through(row: np.ndarray, m: np.ndarray) -> np.ndarray:
            return np.einsum("nj,njk->nk", row, m)

        # 2. The next state from the forces: xi; J, the modes' speed at the next start less the
        #    rows' at this end; X, the same for the place, less what J's own way takes of it.
        B = np.zeros((n, 6, K))
        B[:, :2] = into
        B[:, 2] = through(edges[:, 0], into) + swing[:, None] * SWING / K - near[:, K]
        B[:, 3] = through(place, into) + rest[:, None] * STEADY / K + T / 2 * B[:, 2]
        B[:, 3] -= np.einsum("j,njk->nk", way, near)
        B[:, 4], B[:, 5] = STEADY / K, SWING / K
        # 3. And from the state. The modes see e less the references.
        A = np.zeros((n, 6, 6))
        A[:, :2, :2] = c.block_step
        A[:, 2, :2] = through(edges[:, 0], c.block_step) - edges[:, K]
        A[:, 3, :2] = through(place, c.block_step) - place + T / 2 * A[:, 2, :2]
        A[:, 3, :2] -= np.einsum("j,njk->nk", way, edges)
        references = np.stack([STEADY, SWING], axis=1)
        A[:, :4, 4:] = -B[:, :4] @ references
        # 4. The mean speeds. The first sample begins at the rows' own speed, J off the modes'.
        D = MEAN @ near
        C = np.zeros((n, K, 6))
        C[:, :, :2] = MEAN @ edges
        C[:, 0, 2] = -0.5
        C[:, :, 3] = MEAN @ BUMP / T
        C[:, :, 4:] = -D @ references
        self.A, self.B, self.C, self.D = A, B, C, D

    def answer(self, theta: np.ndarray) -> np.ndarray:
        """(N, K, K): the mean speeds for each force, if everything turns by theta from block to
        block; one theta for each mode."""
        z = np.exp(1j * theta)[:, None, None]
        return self.D + self.C @ np.linalg.solve(z * np.eye(6) - self.A, self.B.astype(complex))


def missing_resistance(c: Courses, into: np.ndarray, out: np.ndarray) -> np.ndarray:
    """(N,) the least resistance, in units of T, with which no mode's answer has a negative real
    part at any theta.

    Since r works by r (I - cos(theta) HELD), it is the least eigenvalue of the answer's real part
    in that measure. It is looked for at some eighty theta, generic ones and those around the mode's
    own resonance, and then between the neighbors of the two lowest. Double precision knows it to
    some 1e-10; the proof is proof.py's."""
    n, T = len(into), 1.0 / c.rate_hz
    system = BlockSystem(c, into, out, np.zeros(n))
    poles = np.linalg.eigvals(c.block_step)[:, 0].astype(complex)
    width = -np.log(np.abs(poles))

    def look(theta: np.ndarray) -> np.ndarray:
        """The least eigenvalue of every mode at its own theta."""
        y = system.answer(theta)
        real = 0.5 * (y + y.conj().transpose(0, 2, 1))
        larger = 1.0 / np.sqrt(1.0 - np.cos(theta))[:, None, None]
        measure = np.eye(K) + (larger - 1.0) * HELD
        return np.linalg.eigvalsh(measure @ real @ measure)[:, 0] / T

    # 1. The places.
    lowest = 3e-3
    generic = np.concatenate([np.geomspace(lowest, 0.09, 14), np.linspace(0.12, np.pi, 56)])
    places = [np.full(n, theta) for theta in generic]
    for off in (-30, -10, -3, -1, -0.3, 0, 0.3, 1, 3, 10, 30):
        around = np.abs((np.angle(poles) + off * width + np.pi) % (2.0 * np.pi) - np.pi)
        places.append(np.clip(around, lowest, np.pi))
    at = np.array(places)
    least = np.array([look(theta) for theta in at])
    order = at.argsort(axis=0)
    at, least = np.take_along_axis(at, order, 0), np.take_along_axis(least, order, 0)
    worst = least.min(axis=0)
    # 2. Between the neighbors of the lowest place, and of the lowest one that is not beside it.
    every = np.arange(n)
    for _ in range(2):
        i = least.argmin(axis=0)
        a, b = at[np.maximum(i - 1, 0), every], at[np.minimum(i + 1, len(at) - 1), every]
        for share in np.linspace(0.0, 1.0, 9)[1:-1]:
            worst = np.minimum(worst, look(a + share * (b - a)))
        for near in (-1, 0, 1):
            least[np.clip(i + near, 0, len(at) - 1), every] = np.inf
    return np.maximum(-worst, 0.0)
