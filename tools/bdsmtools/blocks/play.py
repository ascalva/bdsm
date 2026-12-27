# -- Blocks / Play: a BlockBoard at work, in plain numpy -------------------------------------------
# OBJECT:    a Player, the board going from block to block under given forces of the strings: what
#            its rows do and what microphones hear of its modes.
# INVARIANT: it uses the numbers of the table and no others; under a steady force, or one that only
#            changes its sign, it is exact.
# ENFORCED:  test: tests/python/test_blocks.py (against the engine's step, sample by sample; rest
#            under steady forces; no energy out of it).
# SEE:       design.py (what the numbers are); courses.py (references and anchors); the core, which
#            plays the same with the loop closed.
"""How the numbers of a BlockBoard are used.

This player is slow and short. It is here to show what every array of the table is for, and to be
right: the tests hold it against the engine's step taken sample by sample, and whoever plays the
table faster can hold his results against it. The forces are given; closing the loop with the
strings is another matter (closing.py).

A block, in the order of `Player.block`:

1. the forces less the references, g, at the rows and at the points;
2. band by band, what the modes do at the points: their states at the block's start are seen through
   the patterns out, then g goes into the states through the patterns in;
3. what else the points do: the spring's states, the references by `rest` and `swing`, and the
   forces of this very block by `lags`;
4. the rows, which read the points and have their strings' own springs besides: single modes of the
   spring's step, each row with its own forces;
5. the anchors: the jump of the speed and the gap of the place at the block's start, taken back;
6. the references and the rows' places and speeds at the block's end.

A microphone hears the modes themselves, without the anchors: of every mode the change of its speed
in a sample, over T, and its mean speed, each times a number of its own. What a mode does within the
block of a force is its `course`. The modes that were made part of the spring it hears by the rows:
each row's force pushes one mode of the spring's step, the same that its strings' own springs are
made of, and this is heard like any other mode.
"""

from __future__ import annotations

from collections.abc import Callable

import numpy as np

from bdsmtools.blocks.courses import BUMP, EDGE_SWING, MEAN, STEADY, SWING, K
from bdsmtools.blocks.design import Band, BlockBoard
from bdsmtools.fem.mode_table import ModeTable


def _over_lags(answer: Callable[[int, np.ndarray], np.ndarray], x: np.ndarray) -> np.ndarray:
    """What comes of forces x (n, K) inside their block: answer(lag, x) says what some of its
    columns do that many samples later."""
    out = np.zeros_like(x)
    for lag in range(K):
        out[:, lag:] += answer(lag, x[:, : K - lag])
    return out


Ears = tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]


def ears_of(table: ModeTable) -> Ears:
    """By what numbers the microphones of a block table hear: the modes' acceleration and speed, and
    those of the mode that each row pushes alone; one line for each microphone."""
    names = ("acceleration", "velocity", "row_acceleration", "row_velocity")
    a, v, row_a, row_v = (table[f"mic.{name}"] for name in names)
    return a, v, row_a, row_v


class Player:
    """The board at rest, and then block after block."""

    def __init__(self, board: BlockBoard, ears: Ears | None = None):
        """Everything at rest. ears: the microphones, if these are to be heard (`ears_of`)."""
        self.board, self.ears = board, ears
        rows, points = board.row_weight.shape
        self.modes = np.zeros((board.modes, 2))  # xi of every mode
        self.spring = np.zeros((points, 2))  # of the spring's modes, as the points have them
        self.own = np.zeros((rows, 2))  # of the strings' own springs
        self.steady, self.swing = np.zeros(rows), np.zeros(rows)  # phi and sigma [N]
        self.place, self.speed = np.zeros(rows), np.zeros(rows)  # the rows' own [m], [m/s]
        self.pressure = np.zeros((0 if ears is None else len(ears[0]), K))  # of the last block [Pa]

    def _band(self, band: Band, at_points: np.ndarray, swinging: np.ndarray) -> np.ndarray:
        """Step 2 for one band, from g and from sigma at the points: (points, K + 2), the speeds at
        the 33 edges and the place at the start over K T. Adds what the microphones hear."""
        b, T = self.board, 1.0 / self.board.rate_hz
        pushed = band.mode_weight @ (band.point_weight.T @ at_points)  # (modes, K)
        seen = np.zeros((len(pushed), K + 2))
        for q in band.narrow:
            m, n = slice(q.first - band.first, q.last - band.first), slice(q.first, q.last)
            t, xi = q.mix_in.shape[1], self.modes[n]
            seen[m] = (
                np.einsum("ni,nit->nt", xi, band.out[m, :, :t]) @ (band.time_out @ q.mix_out).T
            )
            in_patterns = pushed[m] @ (band.time_in @ q.mix_in)
            into = np.einsum("nit,nt->ni", band.into[m, :, :t], in_patterns)
            self.modes[n] = np.einsum("nij,nj->ni", b.block_step[n], xi) + into
        if self.ears is not None:
            n = slice(band.first, band.last)
            course, acceleration, velocity = b.course[n], *(x[:, n] for x in self.ears[:2])
            own = band.mode_weight @ (band.point_weight.T @ swinging) * course[:, K]
            speeds = seen[:, : K + 1] + np.outer(own, EDGE_SWING)
            speeds[:, 1:] += np.cumsum(
                _over_lags(lambda i, f: course[:, i : i + 1] * f, pushed), axis=1
            )
            self.pressure += acceleration @ np.diff(speeds) / T + velocity @ (speeds @ MEAN.T)
        return band.point_weight @ (band.mode_weight.T @ seen)

    def block(self, force: np.ndarray) -> np.ndarray:
        """Takes the forces (rows, K) of the strings on the rows [N] and returns the changes of the
        rows' speeds in each sample (rows, K) [m/s]."""
        b, s, T = self.board, self.board.spring, 1.0 / self.board.rate_hz
        S, D = b.row_weight, b.spring_own
        # 1. What the references leave of the forces.
        g = force - self.steady[:, None] - self.swing[:, None] * SWING
        at_points, steady, swinging = S.T @ g, S.T @ self.steady, S.T @ self.swing
        # 2. The modes.
        self.pressure[:] = 0.0
        points = sum(self._band(band, at_points, swinging) for band in b.bands)
        # 3. The spring's modes, all of one step, live at the points themselves; the references; the
        #    forces of this block.
        points += b.spring_points @ (self.spring @ s.out @ s.time_out.T)
        self.spring = self.spring @ s.block_step.T + at_points @ s.time_in @ s.into.T
        points[:, : K + 1] += np.outer(b.swing @ swinging, EDGE_SWING)
        points[:, K + 1] += b.rest @ steady / (K * T)
        change = S @ _over_lags(lambda i, f: b.lags[i] @ f, at_points)
        # 4. The rows, and their own springs: what one mode of the spring's step does under each
        #    row's force alone, and how these move the rows of a key.
        alone = self.own @ s.out @ s.time_out.T
        self.own = self.own @ s.block_step.T + g @ s.time_in @ s.into.T
        alone[:, : K + 1] += np.outer(self.swing, s.swing * EDGE_SWING)
        alone[:, K + 1] += self.steady * s.rest / (K * T)
        after = _over_lags(lambda i, f: s.lags[i] * f, g)
        rows = S @ points + D @ alone
        change += D @ after
        if self.ears is not None:
            speeds = alone[:, : K + 1].copy()
            speeds[:, 1:] += np.cumsum(after, axis=1)
            self.pressure += self.ears[2] @ np.diff(speeds) / T + self.ears[3] @ (speeds @ MEAN.T)
        # 5. The anchors.
        d = np.diff(rows[:, : K + 1], axis=1) + change
        jump = rows[:, 0] - self.speed
        gap = K * T * rows[:, K + 1] - self.place + 0.5 * T * jump
        d[:, 0] += jump
        d += np.outer(gap, np.diff(BUMP) / T)
        # 6. The end of the block.
        edges = np.column_stack([self.speed, self.speed[:, None] + np.cumsum(d, axis=1)])
        self.place += T * (edges @ MEAN.T).sum(axis=1)
        self.speed = edges[:, K]
        self.steady += g @ STEADY / K
        self.swing += g @ SWING / K
        return d
