# -- Blocks / Felts: whether a damper that hears the bridge a block late can feed the piano --------
# OBJECT:    for a board and the felts of a piano's dampers: how much of what the board takes a felt
#            can give back at most, if it changes as it likes and if it stays as it is; and the
#            command that asks this of a table.
# INVARIANT: the bounds hold for all strings together and for every mixture of tones, for the board
#            takes at least `Takes.kg_s` for each row, whatever the other rows do.
# ENFORCED:  test: tests/python/test_blocks.py (the board's resistance against its impedance written
#            out; the first bound against the tones sample by sample, and a felt that does its
#            worst; the second against a string on which tones go on for long).
# SEE:       strings.py (the strings and their felts); check.py (`SteppedModes`, the board as it is
#            stepped); proof.py (the board's own balance, which this leans on);
#            core/include/bdsm/junctions/block_damper.hpp (a felt that hears everything in time).
r"""Late felts.

    uv run python -m bdsmtools.blocks.felts WHOLE.bdsmt BLOCKS.bdsmt [--scene SCENE.json]

prints how much of what the board takes the felts of the dampers can give back, and ends with status
1 if one that stays as it is can give back all of it. That takes five minutes; make.py does it for
every table that it checks.

Why they are late
-----------------
The strings and the board are solved together for 32 samples at once, with a table that holds as
long as the strings answer alike (closing.py). A felt that lies on a string changes how it answers.
For all felts down there is a table of its own. But while a pedal moves, every felt presses in its
own way, and to solve each string under one with the others costs a row for each. So the engine may
let these felts hear the bridge late: within a block a felt pulls as if the bridge kept the speed
that it had when the block began.

What a late felt can do
-----------------------
Under its law a felt pulls by c x against the speed x of the point under it, and takes the power
c x^2. A late felt pulls by c y, where y is the speed that the point would have if the bridge did
not move otherwise in this block. If the bridge's moves bring the speed u on top, the point has
x = y + u, and the felt takes

    c x y  =  c x (x - u)  >=  -c u^2 / 4.

So it can give, but only when the moves reach it within the block. On the long strings a wave takes
longer from the bridge to the felt than a block lasts. On the short ones it does not.

What stands against it is the board. The bridges do not move without loss: at the frequency f, for
any motion of all rows together, the board takes at least

    r(f)  times the sum over the rows of (speed)^2,

r(f) being the least eigenvalue of the real part of its impedance Y(f)^-1 (`least_resistance`).
That each row has at least this for itself, whatever the others do, is what lets every string be
looked at alone.

Two questions
-------------
A motion that turns by the angle theta from one block to the next is a mixture of the tones

    f_k = (theta / 2 pi + k) rate / 32,        k = -16 .. 15.

To a rule that is the same in every block these belong together, and different angles do not mix. So
for each angle what the board takes and what a felt gives are quadratic forms of 32 numbers, and the
largest share that the felt can give back is an eigenvalue. Tones above 0.45 of the sample rate are
left out. Close to half the rate the bridge jumps from sample to sample and does not move in the
mean, and this estimate has no bound there.

1. *A felt that presses as it likes, otherwise in every block* (`any_order`). The speed u that the
   moves d of a block bring to the felt is the string's own, u = H d, whatever the felt does. So
   with c the felt's whole strength the sum of c u^2 / 4 bounds what it gives. Below 1 for every
   string, no pedal can feed the piano, however it moves.

2. *A felt that stays as it is* (`steady`). Then the string answers the bridge by one and the same
   rule in every block, and what it takes is known, not only bounded. This is asked for the strings
   where 1 leaves the question open, at ten strengths. It must stay below 1: a pedal that is held
   half way down is an everyday thing.

A string for which the first is not below 1 is named. There, that a pedal which changes in the worst
order is safe is not proved. Whoever wants the proof lets these few felts be solved with the others.

What came out for the Steinway B
--------------------------------
27 December 2026. The board with all modes and without those above 16.2 kHz (stepped.py, `below`):

                                       48 kHz                      44.1 kHz
                              all modes    to 16.2 kHz    all modes    to 16.2 kHz
    keys that are named       78 to 87     77 to 89       76 to 86     76 to 87
    the most, in any order    2.1          2.7            2.1          2.5
    the most, steady          0.71         0.90           0.64         0.75

Without its highest modes the board takes a fifth less in its softest direction, for then the spring
has more of the give, and its resistance falls as its give grows. The bound for any order is far
away: a felt that knew what comes, and pressed only in the blocks where that gives, gave less than a
hundredth of it in a trial (test_blocks.py).
"""

from __future__ import annotations

import argparse
import math
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
import scipy.linalg

from bdsmtools.blocks.check import SteppedModes, as_stepped
from bdsmtools.blocks.courses import MEAN, K
from bdsmtools.blocks.stepped import SteppedBoard, below, stepped_board
from bdsmtools.blocks.strings import String, piano_of, strings_of
from bdsmtools.blocks.table import made_from
from bdsmtools.fem import mode_table

ANGLES = 250  # from block to block, up to half a turn
TONES_END = 0.45  # of the sample rate
STRENGTHS = np.arange(1, 11) / 10.0  # of a felt that stays as it is, as parts of its whole one
# Where the board is asked: every so many Hz, closer below 3 kHz, and at its own resonances there.
CLOSE_HZ, WIDE_HZ, WIDE_FROM_HZ = 5.0, 20.0, 3000.0
LEAST_G = 1e-12  # beside the mean of the diagonal: keeps the real part of a mobility regular


# ==================================================================================================
# What the board takes
# ==================================================================================================


def least_resistance(board: SteppedModes, freq_hz: float) -> float:
    """r(f) of the overview [kg/s]. The least eigenvalue of the real part of Y^-1 is one over the
    largest mu with (Y^H Y) u = mu G u, G being the real part of Y."""
    omega = 2.0 * math.pi * freq_hz
    answer, rows = board.answer(np.array([omega]))[0], np.arange(len(board.weight))
    beside = board.beside(rows[:, None], rows, np.array(omega))
    G, B = (
        (board.weight * a) @ board.weight.T + b
        for a, b in ((answer.real, np.real(beside)), (answer.imag, np.imag(beside)))
    )
    G, B = 0.5 * (G + G.T), 0.5 * (B + B.T)
    G += LEAST_G * np.trace(G) / len(G) * np.eye(len(G))
    turned = G @ B
    size = G @ G + B @ B + 1j * (turned - turned.T)  # Y^H Y
    last = len(G) - 1
    mu = scipy.linalg.eigh(size, G, eigvals_only=True, subset_by_index=[last, last])
    return float(1.0 / mu[0])


@dataclass(frozen=True)
class Takes:
    """What a board takes at least, at some frequencies, for each row."""

    freq_hz: np.ndarray
    kg_s: np.ndarray

    def near(self, freq_hz: np.ndarray) -> np.ndarray:
        """The least that it takes where it was asked beside each of these frequencies, on both
        sides. Raises ValueError if it was not asked anywhere near."""
        f = np.abs(freq_hz)[..., None]
        apart = np.where(f > WIDE_FROM_HZ, 1.25 * WIDE_HZ, 1.25 * CLOSE_HZ)
        least = np.where(np.abs(self.freq_hz - f) <= apart, self.kg_s, np.inf).min(axis=-1)
        if not np.isfinite(least).all():
            raise ValueError("the board was not asked at all frequencies")
        return least


def board_takes(stepped: SteppedBoard) -> Takes:
    """r(f) for a board, up to half its sample rate."""
    board, half = as_stepped(stepped), 0.5 * stepped.rate_hz
    own = stepped.freq_hz[stepped.freq_hz < min(WIDE_FROM_HZ, half)]
    even = [np.arange(CLOSE_HZ, min(WIDE_FROM_HZ, half), CLOSE_HZ)]
    even.append(np.arange(WIDE_FROM_HZ, half - 0.5 * WIDE_HZ, WIDE_HZ))
    freq = np.unique(np.concatenate([own, *even]))
    return Takes(freq, np.array([least_resistance(board, f) for f in freq]))


# ==================================================================================================
# What the felts give
# ==================================================================================================


@dataclass(frozen=True)
class Tones:
    """The 32 tones of each of A angles, those above TONES_END with nothing in them. Each is so
    large that the board takes at least 1 J from it in a block."""

    turn: np.ndarray  # (A,) z, by what a block differs from the one before
    moves: np.ndarray  # (A, K, 32) the changes of the speed in the samples [m/s]
    mean: np.ndarray  # (A, K, 32) the mean speeds [m/s]
    speed: np.ndarray  # (A, 32) the speed when the block begins

    @classmethod
    def on(cls, takes: Takes, rate_hz: float, angles: int = ANGLES) -> Tones:
        """The tones at this sample rate, for a board that takes this."""
        angle = math.pi * np.arange(1, angles + 1) / angles
        turns = angle[:, None] / (2.0 * math.pi) + np.arange(-K // 2, K // 2)  # in a block
        edges = np.exp(2j * math.pi * np.arange(K + 1)[:, None] / K * turns[:, None, :])
        mean = MEAN @ edges
        freq = turns * rate_hz / K
        inside = np.abs(freq) < TONES_END * rate_hz
        size = np.zeros(freq.shape)
        taken = takes.near(freq[inside]) * (np.abs(mean) ** 2).sum(axis=1)[inside] / rate_hz
        size[inside] = 1.0 / np.sqrt(taken)
        return cls(
            np.exp(1j * angle),
            np.diff(edges, axis=1) * size[:, None],
            mean * size[:, None],
            edges[:, 0] * size,
        )


def reach(string: String) -> np.ndarray:
    """(P K L, K) H: the speed at the felt's points in every small step of a block, for a change of
    the bridge's speed by 1 m/s in each of its samples, with no felt pulling."""
    return string.walk(np.eye(K)).heard.reshape(-1, K)


def any_order(string: String, tones: Tones) -> float:
    """The overview's first question: at most this share of what the board takes, at any angle."""
    H = reach(string)
    most = 0.25 * string.full_kg_s * string.period_s / string.small_steps * H.T @ H  # [J]
    forms = tones.moves.conj().transpose(0, 2, 1) @ most @ tones.moves
    return float(np.linalg.eigvalsh(forms)[:, -1].max())


def steady(string: String, tones: Tones, part: float) -> float:
    """The second question, for a felt with this part of its strength: 0 if it never gives."""
    n = len(string.end_kg)
    states = 2 * n
    # 1. One block from every state with the bridge at rest, and what the felt pulls then; the same
    #    for a bridge that goes on at 1 m/s or stands away from its place.
    everything = np.eye(states + 2)
    start = (everything[:n], everything[n:states], everything[states], everything[states + 1])
    alone = string.walk(np.zeros((K, states + 2)), start, strength=part * string.full_kg_s)
    # 2. The bridge's moves, which the felt does not hear.
    moved = string.walk(np.eye(K))
    after = np.vstack(alone.end[:2])
    step, by_bridge = after[:, :states], np.hstack([np.vstack(moved.end[:2]), after[:, states:]])
    seen, beside = alone.pull[:, :states], np.hstack([moved.pull, alone.pull[:, states:]])
    # 3. The bridge's motion: its moves, its place and its speed at the block's start. A place that
    #    turns by z from block to block is the way of a block over z - 1.
    z = tones.turn[:, None]
    place = tones.mean.sum(axis=1) * string.period_s / (z - 1.0)
    bridge = np.concatenate([tones.moves, place[:, None], tones.speed[:, None]], axis=1)
    # 4. The state that goes with it, the pull, and what the string takes: mean speed times pull.
    state = np.linalg.solve(z[..., None] * np.eye(states) - step, by_bridge @ bridge)
    pull = seen @ state + beside @ bridge
    work = tones.mean.conj().transpose(0, 2, 1) @ pull * string.period_s
    takes = 0.5 * (work + work.conj().transpose(0, 2, 1))
    return max(0.0, -float(np.linalg.eigvalsh(takes)[:, 0].min()))


# ==================================================================================================
# All of them
# ==================================================================================================


@dataclass(frozen=True)
class Felts:
    """What was found, for each row with a felt on it."""

    note: np.ndarray  # its key
    any_order: np.ndarray  # the share of the overview's first question
    steady: np.ndarray  # of the second, the worst of STRENGTHS; 0 where the first is below 1

    @property
    def open_keys(self) -> list[int]:
        """The keys with a felt that could give back all that the board takes if it changed in the
        worst order."""
        return np.unique(self.note[~(self.any_order < 1.0)]).tolist()

    @property
    def faults(self) -> list[str]:
        """What must not be: a felt that feeds the piano while it stays as it is."""
        return [
            f"a late felt that stays as it is feeds the piano: note {n}"
            for n in np.unique(self.note[~(self.steady < 1.0)]).tolist()
        ]

    def __str__(self) -> str:
        """The report."""
        if not len(self.note):
            return "late felts: this piano has no dampers"
        keys, worst = np.unique(self.note), int(np.argmax(self.any_order))
        lines = [
            f"late felts: whatever their order, {len(keys) - len(self.open_keys)} of {len(keys)} "
            f"keys give back less than the board takes; the most {self.any_order[worst]:.3g} of "
            f"it, note {self.note[worst]}"
        ]
        if self.open_keys:
            worst = int(np.argmax(self.steady))
            lines.append(
                f"not bounded so: notes {' '.join(map(str, self.open_keys))}; as long as they stay "
                f"as they are, these give back at most {self.steady[worst]:.2g} of it, note "
                f"{self.note[worst]} (limit 1)"
            )
        return "\n".join([*lines, *self.faults])


def look(stepped: SteppedBoard, strings: list[String], note: np.ndarray) -> Felts:
    """Both questions for the strings that hang on this board, one for each row (`strings_of`),
    whose keys are `note`."""
    damped = [r for r, s in enumerate(strings) if len(s.felt) and s.full_kg_s > 0.0]
    if not damped:
        return Felts(*np.zeros((3, 0)))
    tones = Tones.on(board_takes(stepped), stepped.rate_hz)
    in_any = np.array([any_order(strings[r], tones) for r in damped])
    held = np.zeros(len(damped))
    for i in np.flatnonzero(~(in_any < 1.0)):
        held[i] = max(steady(strings[damped[i]], tones, part) for part in STRENGTHS)
    return Felts(np.tile(note, len(strings) // len(note))[damped], in_any, held)


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("whole", type=Path, help="the full board's table")
    ap.add_argument("blocks", type=Path, help="the block table, made from it")
    ap.add_argument("--scene", type=Path, help="the piano's scene, if it is not the default one")
    a = ap.parse_args(argv)
    whole, table = mode_table.read(a.whole), mode_table.read(a.blocks)
    if not made_from(table, whole):
        print(f"{a.blocks} was not made from {a.whole}")
        return 1
    start, rate_hz = time.monotonic(), float(table["block.rate_hz"][0])
    stepped = below(stepped_board(whole, rate_hz), float(table["block.top_hz"][0]))
    note, unison = table["string.note"], table["string.unison"]
    piano: Any = piano_of(a.scene, rate_hz)
    found = look(stepped, strings_of(piano, note, unison, rate_hz), note)
    print(found)
    print(f"{time.monotonic() - start:.0f} s")
    return 1 if found.faults else 0


if __name__ == "__main__":
    sys.exit(main())
