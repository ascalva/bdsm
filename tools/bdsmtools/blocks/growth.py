# -- Blocks / Growth: whether something grows under late felts that stay as they are ---------------
# OBJECT:    a string under a felt that hears the bridge a block late, as the bridge meets it from
#            block to block; and how many motions grow when such strings hang on a board.
# INVARIANT: the number is that of these strings on this board with nothing else on it, for every
#            frequency up to half the sample rate, and for felts that stay as they are.
# ENFORCED:  test: tests/python/test_blocks.py (the number against the eigenvalues of the same loop,
#            stepped sample by sample: where nothing grows, and where ten and 24 motions do).
# SEE:       felts.py (what a late felt is, the bounds for all strings together, and who asks for
#            the number); strings.py (`String.walk`); check.py (`SteppedModes`, the board).
r"""Counting what grows.

A late felt can give back some of what the board takes (felts.py). Does that ever make a motion
grow? For a few strings on a board with nothing else on it, under felts that stay as they are, this
has an exact answer. Everything is linear then and goes by the same rule in every block, so all that
can happen is a sum of motions that are multiplied by some number z from one block to the next. One
grows if its |z| is larger than 1.

These numbers are the eigenvalues of a matrix with a row for every number of the state, and a
grand's board has 9,000 and more. They need not be known. It is enough to count those that lie
outside a circle.

The loop at one z
-----------------
What is multiplied by z from block to block is a mixture of 32 tones, which are multiplied by u from
sample to sample: the 32 numbers u with u^32 = z. Let the speed of a row change by u^k in sample k.
Then at the start of the block the speed is 1 / (u - 1), and with T for the time of a sample

    the mean speed in sample k  is  u^k (u + 1) / (2 (u - 1)),
    the place at the start      is  T (u + 1) / (2 (u - 1)^2).

The board goes by the same rule in every sample, so a tone in the force makes the same tone in the
speed and no other. With the board's mobility Y, mean speed for a force, the speed changes by

    D = 2 (u - 1) / (u + 1)  Y        for a force of 1 N.

A string under a late felt goes by the same rule only in every block. Each tone of the bridge makes
all 32 in its pull: a matrix P(z), 32 x 32, which `Held.pull` gives. For some rows together D and P
become matrices over rows and tones. The bridge moves by what the strings pull, d = -D P d, so the
motions of the whole belong to those z for which

    F(z) = det(1 + D P) = 0.

The number of them
------------------
The board alone dies away, and so do the strings on a bridge that is held. So F has no poles on the
circle or outside it, and far outside it becomes a number, which belongs to the loop within a block.
For such a function the number of zeros outside is the number of times that F goes round 0 with the
clock, while z goes round the circle once against it. The lower half of the circle mirrors the upper
one, so half of the way is enough.

F is worked out at even angles and closer beside each motion of the strings or the board that dies
away so slowly that it would fall between two of these. Where its phase or its size changes much
from one angle to the next, another is put between them.

The circle lies a hair outside the one with |z| = 1. On a board that loses next to nothing a motion
may come so close to |z| = 1 that F goes round 0 between two angles, unseen. No motion that dies
away comes closer to the circle used here than a tenth of the way from one even angle to the next,
and that shows. In turn a motion that grows by less than 4 dB in a second is not counted.

What comes out is near a whole number, but for what the two ends of the half circle leave open. If
it is not, or if it lies below 0, the angles were too few, and whoever asked should take it for a
fault.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from bdsmtools.blocks.check import SteppedModes
from bdsmtools.blocks.courses import K
from bdsmtools.blocks.strings import String

EVEN = 1000  # angles between 0 and half a turn
FASTER = 3e-4  # a motion counts if it grows by more than this in a block: 4 dB in a second
# Angles beside a motion that dies away slowly, in parts of what it loses in a block.
BESIDE = np.array([-8.0, -3.0, -1.0, 0.0, 1.0, 3.0, 8.0])
MOST_PHASE, MOST_SIZE = 0.5, 1.0  # how much F may change between two angles [rad], [log]
CLOSEST = 1e-9  # two angles closer than this get none between them
AT_ONCE = 64  # angles, for the memory's sake


@dataclass(frozen=True)
class Held:
    """A string under a late felt that stays as it is. Its state is M numbers, the sizes of motions
    of which each goes its own way while the bridge rests."""

    turn: np.ndarray  # (M,) by what a block multiplies each of them
    by_bridge: np.ndarray  # (M, K + 2) what the bridge adds: its changes of speed in the K samples,
    #                        its place and its speed at the block's start
    seen: np.ndarray  # (K, M) by how much the end is pulled for each of them, sample by sample [N]
    beside: np.ndarray  # (K, K + 2) and for the bridge's motion at once

    @classmethod
    def under(cls, string: String, strength: float) -> Held:
        """strength: what the felt pulls against a speed of 1 m/s [kg/s]."""
        n = len(string.end_kg)
        states = 2 * n
        # 1. One block from every state with the bridge at rest, and what the felt pulls then; the
        #    same for a bridge that goes on at 1 m/s or stands away from its place.
        everything = np.eye(states + 2)
        start = (everything[:n], everything[n:states], everything[states], everything[states + 1])
        alone = string.walk(np.zeros((K, states + 2)), start, strength=strength)
        # 2. The bridge's moves, which the felt does not hear.
        moved = string.walk(np.eye(K))
        after = np.vstack(alone.end[:2])
        by_bridge = np.hstack([np.vstack(moved.end[:2]), after[:, states:]])
        # 3. All this for the motions that go their own way.
        turn, shape = np.linalg.eig(after[:, :states])
        return cls(
            turn,
            np.linalg.solve(shape, by_bridge),
            alone.pull[:, :states] @ shape,
            np.hstack([moved.pull, alone.pull[:, states:]]),
        )

    def pull(self, z: np.ndarray, bridge: np.ndarray) -> np.ndarray:
        """(A, K, C) by how much the string pulls its end, sample by sample [N], when everything
        turns by z (A,) from block to block. bridge: (A, K + 2, C) C motions of the end at each of
        these, as `by_bridge` counts them."""
        state = (self.by_bridge @ bridge) / (z[:, None, None] - self.turn[:, None])
        return self.seen @ state + self.beside @ bridge


# ==================================================================================================
# The count
# ==================================================================================================


def _slow(turn: np.ndarray, closer: float) -> np.ndarray:
    """Angles beside those motions that lose less than `closer` in a block. turn: by what a block
    multiplies each."""
    loses = np.maximum(1.0 - np.abs(turn), CLOSEST)
    slow = loses < closer
    return (np.abs(np.angle(turn[slow]))[:, None] + loses[slow, None] * BESIDE).ravel()


def _between_the_ends(angle: np.ndarray) -> np.ndarray:
    """These angles in order, each once, without those that lie at an end of the half circle or
    beyond. At 0 some of the numbers have no bound, although F has."""
    return np.unique(angle[(angle > 1e-4) & (angle < math.pi - 1e-6)])


class Loop:
    """R rows of a board with a string on each, and nothing else on the board (the overview)."""

    def __init__(self, board: SteppedModes, rows: np.ndarray, strings: list[String]) -> None:
        """strings: one for each of these rows."""
        self.board, self.rows, self.strings = board, np.asarray(rows), strings
        self.a, self.b = np.triu_indices(len(rows))  # the pairs of rows; D is the same both ways
        weight = board.weight[self.rows]
        self.pairs = (weight[self.a] * weight[self.b]).T  # (modes, pairs)
        # The angles to begin with, and D there. No felt changes them, so they do for all strengths.
        half = 0.5 * board.damping
        s = 0.5 * board.period_s * (np.sqrt((half**2 - board.stiffness).astype(complex)) - half)
        of_modes = ((1.0 + s) / (1.0 - s)) ** K  # by what a block multiplies each
        even = math.pi * (np.arange(EVEN) + 0.5) / EVEN
        ends = np.array([0.07, 0.25]) * even[0]  # what lies beyond the first and the last is lost
        self.closer = 2.0 * math.pi / EVEN  # what loses more than this is seen from two of them
        self.start = _between_the_ends(
            np.concatenate([ends, even, math.pi - ends, _slow(of_modes, self.closer)])
        )
        self.board_there = self._board(self.start)

    @staticmethod
    def _tones(angle: np.ndarray) -> np.ndarray:
        """(A, K) x of the overview, for the z with these angles on the circle of the count."""
        turn = angle[:, None] - 1j * math.log1p(FASTER)
        return (turn + 2.0 * math.pi * np.arange(-K // 2, K // 2)) / K

    def _board(self, angle: np.ndarray) -> np.ndarray:
        """(A, K, pairs) D of the overview, for each tone and pair of rows."""
        x = self._tones(angle)
        out = np.empty((x.size, len(self.a)), dtype=complex)
        omega, a, b = x.ravel() / self.board.period_s, self.rows[self.a], self.rows[self.b]
        for k in range(0, len(omega), 4 * AT_ONCE):
            some = slice(k, k + 4 * AT_ONCE)
            h = self.board.answer(omega[some])
            out[some] = h.real @ self.pairs + 1j * (h.imag @ self.pairs)
            out[some] += self.board.beside(a, b, omega[some, None])
        u = np.exp(1j * x)
        return out.reshape(*x.shape, -1) * (2.0 * (u - 1.0) / (u + 1.0))[..., None]

    def _determinant(
        self, angle: np.ndarray, board: np.ndarray, held: list[Held]
    ) -> tuple[np.ndarray, np.ndarray]:
        """F at these angles, where the board does this (`_board`): its phase, as a number of size
        1, and the logarithm of its size."""
        rows, all_tones = len(held), len(held) * K
        x, z = self._tones(angle), (1.0 + FASTER) * np.exp(1j * angle)
        u = np.exp(1j * x)
        # 1. The bridge's motions, one for each tone, and the way from samples back to tones.
        samples = 1j * x[:, None] * np.arange(K)[:, None]  # (A, K, K) sample, tone
        changes, back = np.exp(samples), np.exp(-samples).transpose(0, 2, 1) / K
        speed = 1.0 / (u - 1.0)
        place = 0.5 * self.board.period_s * (u + 1.0) * speed**2
        bridge = np.concatenate([changes, place[:, None], speed[:, None]], axis=1)
        # 2. D P, row and tone of what moves by row and tone of what pulls.
        D = np.empty((len(angle), K, rows, rows), dtype=complex)
        D[:, :, self.a, self.b] = D[:, :, self.b, self.a] = board
        loop = np.empty((len(angle), rows, K, rows, K), dtype=complex)
        for r, string in enumerate(held):
            pulls = back @ string.pull(z, bridge)
            loop[:, :, :, r] = D[:, :, :, r].transpose(0, 2, 1)[..., None] * pulls[:, None]
        # 3. And 1 more on the diagonal.
        F = loop.reshape(-1, all_tones, all_tones)
        F[:, np.arange(all_tones), np.arange(all_tones)] += 1.0
        phase, size = np.linalg.slogdet(F)
        return phase, size

    def growing(self, part: float) -> float:
        """How many motions grow when each felt presses with this part of its strength: near a whole
        number, from 0 on, or not to be trusted."""
        held = [Held.under(s, part * s.full_kg_s) for s in self.strings]

        def ask(at: np.ndarray, board: np.ndarray) -> np.ndarray:
            """(3, A) the angles, the phases and the sizes, some angles at a time."""
            cuts = range(AT_ONCE, len(at), AT_ONCE)
            parts = zip(np.split(at, cuts), np.split(board, cuts), strict=True)
            return np.hstack([np.array([q, *self._determinant(q, d, held)]) for q, d in parts])

        F = ask(self.start, self.board_there)
        slow = np.concatenate([_slow(h.turn, self.closer) for h in held])
        more = np.setdiff1d(_between_the_ends(slow), self.start)
        while len(more):
            F = np.hstack([F, ask(more, self._board(more))])
            F = F[:, np.argsort(F[0].real)]
            angle, wide = F[0].real, np.abs(np.angle(F[1, 1:] / F[1, :-1])) > MOST_PHASE
            wide |= np.abs(np.diff(F[2].real)) > MOST_SIZE
            # Beside one that is too wide lies perhaps one in which F went round once and looks as
            # if it had not moved.
            wide[1:], wide[:-1] = wide[1:] | wide[:-1], wide[:-1] | wide[1:]
            wide &= np.diff(angle) > CLOSEST
            more = (0.5 * (angle[1:] + angle[:-1]))[wide]
        return -float(np.angle(F[1, 1:] / F[1, :-1]).sum()) / math.pi
