# -- Blocks / Felts: whether a damper that hears the bridge a block late can feed the piano --------
# OBJECT:    for a board and the felts of a piano's dampers: how much of what the board takes a felt
#            can give back at most, if it changes as it likes and if it stays as it is; and the
#            command that asks this of a table.
# INVARIANT: the bounds hold for all strings together and for every mixture of tones below 0.45 of
#            the sample rate, for the board takes at least `Takes.kg_s` for each row, whatever the
#            other rows do; the count (growth.py) holds for all tones, but for one key at a time.
# ENFORCED:  test: tests/python/test_blocks.py (the board's resistance against its impedance written
#            out; the first bound against the tones sample by sample, and a felt that does its
#            worst; the second against a string on which tones go on for long).
# SEE:       growth.py (the third question); strings.py (the strings and their felts); check.py
#            (`Blocks`, the board as its table plays it, `SteppedModes`, as it is stepped); proof.py
#            (the board's own balance, which this leans on);
#            core/include/bdsm/junctions/block_damper.hpp (a felt that hears everything in time).
r"""Late felts.

    uv run python -m bdsmtools.blocks.felts WHOLE.bdsmt BLOCKS.bdsmt [--scene SCENE.json]

prints how much of what the board takes the felts of the dampers can give back, and whether anything
grows by it. It ends with status 1 if felts that stay as they are may feed the piano. That takes
seven minutes for a grand's 4,600 modes; make.py does it for every table that it checks.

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

On a table with rows along the strings the board is asked with all strings along themselves on it
(check.py, `Laden`): they hold the bridges, whether a felt lies on them or not, and so take part in
what a motion up and down meets. The third question below is asked on the board without them.

Three questions
---------------
A motion that turns by the angle theta from one block to the next is a mixture of the tones

    f_k = (theta / 2 pi + k) rate / 32,        k = -16 .. 15.

To a rule that is the same in every block these belong together, and different angles do not mix. So
for each angle what the board takes and what a felt gives are quadratic forms of 32 numbers, and the
largest share that the felt can give back is an eigenvalue. The first two questions are answered so:

1. *A felt that presses as it likes, otherwise in every block* (`any_order`). The speed u that the
   moves d of a block bring to the felt is the string's own, u = H d, whatever the felt does. So
   with c the felt's whole strength the sum of c u^2 / 4 bounds what it gives. Below 1 for every
   string, no pedal can feed the piano, however it moves.

2. *A felt that stays as it is* (`steady`). Then the string answers the bridge by one and the same
   rule in every block, and what it takes is known, not only bounded. This is asked for the strings
   where 1 leaves the question open, at ten strengths. It must stay below 1: a pedal that is held
   half way down is an everyday thing.

Both hold for all strings together, whatever the others do. But they say nothing of tones above 0.45
of the sample rate. Close to half the rate the bridge jumps from sample to sample and does not move
in the mean, and an estimate by resistances has no bound there. Hence a third:

3. *Does anything grow?* The strings of one key on the board, under felts that stay as they are, and
   nothing else on the board (`growth.Loop`). This is no estimate, and no tone is left out. It knows
   nothing of the other strings.

The strength
------------
A felt's own strength is that with which its key falls silent as it should. A player may choose less
or up to four times as much (`damper_strength_scale` in piano_params.hpp). What 1 finds goes with
the strength, so for every key there is a strength up to which no order of moves can feed the piano;
the report gives it where it is below four. The second question is asked up to the felts' own
strength, the third up to four times that. So nothing here depends on the strength that a scene
begins with.

A key for which the first is not below 1 at the felts' own strength is named. There, that a pedal
which changes in the worst order is safe is not proved. Whoever wants the proof lets these few felts
be solved with the others.

What came out for the Steinway B
--------------------------------
For its board of record at 48 kHz, with 176 points and no modes above 16.2 kHz (27 December 2026):

- 69 keys have dampers, notes 21 to 89. For 54 of them no order of moves can feed the piano, at any
  strength that a player may choose. The others are the short strings from note 75 on. For these it
  is proved up to a strength between 3.5 (note 75) and 0.38 (note 80).
- As long as they stay as they are, they give back 0.87 of what the board takes at most (note 83).
- Nothing grows. For each of these 15 keys, at all five strengths, the count came out within 0.003
  of 0.

At 44.1 kHz it is much the same: 53 keys at any strength, the others up to between 3.1 (note 74) and
0.42 (note 78), at most 0.72 given back (note 80), and nothing grows.

The modes above 16.2 kHz count here. With them the board takes 1.28 kg/s in its softest direction
from 1 kHz on, without them 1.01. And the bound for any order is far above what a felt can do: one
in test_blocks.py, which knows what comes and presses only in the blocks where that gives, gets less
than a hundredth of it.
"""

from __future__ import annotations

import argparse
import math
import sys
import time
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import scipy.linalg

from bdsmtools.analysis.live_board_check import Board
from bdsmtools.blocks.check import Blocks, Laden, as_stepped
from bdsmtools.blocks.courses import MEAN, K
from bdsmtools.blocks.growth import Held, Loop
from bdsmtools.blocks.stepped import SteppedBoard
from bdsmtools.blocks.strings import String, piano_of, strings_of
from bdsmtools.blocks.table import axes_of, made_of, read_both, strings_digest
from bdsmtools.fem.live_board import AXES
from bdsmtools.fem.mode_table import ModeTable

ANGLES = 250  # from block to block, up to half a turn
TONES_END = 0.45  # of the sample rate
# Strengths, as parts of a felt's own: those of the second question and of the third, and the most
# that a player may choose.
STEADY_AT = np.arange(1, 11) / 10.0
COUNT_AT = (0.25, 0.5, 1.0, 2.0, 4.0)
STRONGEST = COUNT_AT[-1]
NEAR_WHOLE = 0.2  # a count is as good as whole if it is no farther from it
# Where the board is asked: every so many Hz, closer below 3 kHz, and at its own resonances there.
CLOSE_HZ, WIDE_HZ, WIDE_FROM_HZ = 5.0, 20.0, 3000.0
LEAST_G = 1e-12  # beside the mean of the diagonal: keeps the real part of a mobility regular


# ==================================================================================================
# What the board takes
# ==================================================================================================


def least_resistance(board: Board, freq_hz: float) -> float:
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


def board_takes(board: Board, modes_hz: np.ndarray, rate_hz: float) -> Takes:
    """r(f) for a board with these modes, up to half its sample rate."""
    half = 0.5 * rate_hz
    own = modes_hz[modes_hz < min(WIDE_FROM_HZ, half)]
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
    held = Held.under(string, part * string.full_kg_s)
    # 1. The bridge's motion: its moves, its place and its speed at the block's start. A place that
    #    turns by z from block to block is the way of a block over z - 1.
    way = tones.mean.sum(axis=1) * string.period_s
    place = way / (tones.turn[:, None] - 1.0)
    bridge = np.concatenate([tones.moves, place[:, None], tones.speed[:, None]], axis=1)
    # 2. What the string takes of it: mean speed times pull.
    work = tones.mean.conj().transpose(0, 2, 1) @ held.pull(tones.turn, bridge) * string.period_s
    takes = 0.5 * (work + work.conj().transpose(0, 2, 1))
    return max(0.0, -float(np.linalg.eigvalsh(takes)[:, 0].min()))


# ==================================================================================================
# All of them
# ==================================================================================================


@dataclass(frozen=True)
class Felts:
    """What was found for a board, R of whose rows have a felt on them. A share is one of what the
    board takes."""

    note: np.ndarray  # (R,) the row's key
    any_order: np.ndarray  # (R,) the share of the first question, at the felt's own strength
    steady: np.ndarray  # (R,) of the second, the worst of STEADY_AT; 0 where the first is below 1
    growing: dict[int, list[float]]  # for the keys that the third was asked for: how many motions
    #                                  grow at each of COUNT_AT

    @property
    def open_keys(self) -> list[int]:
        """The keys with a felt that could give back all that the board takes if it changed in the
        worst order, at its own strength."""
        return np.unique(self.note[~(self.any_order < 1.0)]).tolist()

    @property
    def bounded_to(self) -> dict[int, float]:
        """For the keys for which it is less than a player may choose: the strength below which no
        order of moves can feed the piano."""
        most = {n: float(self.any_order[self.note == n].max()) for n in np.unique(self.note)}
        return {int(n): 1.0 / x for n, x in most.items() if not STRONGEST * x < 1.0}

    @property
    def faults(self) -> list[str]:
        """What must not be: felts that feed the piano while they stay as they are, or of which this
        is not known."""
        return [
            f"late felts that stay as they are may feed the piano: note {n}"
            for n in np.unique(self.note[~(self.steady < 1.0)]).tolist()
        ] + [
            f"under late felts of strength {strength:g} {count:.3g} motions grow: note {n}"
            for n, counts in self.growing.items()
            for strength, count in zip(COUNT_AT, counts, strict=True)
            if not abs(count) < NEAR_WHOLE
        ]

    def __str__(self) -> str:
        """The report."""
        if not len(self.note):
            return "late felts: this piano has no dampers"
        keys, worst = len(np.unique(self.note)), int(np.argmax(self.steady))
        lines = [
            f"late felts; a strength of 1 is their own, {STRONGEST:g} the most that can be chosen",
            f"  all strings together, tones below {TONES_END:g} of the sample rate:",
            f"    whatever the order of their moves, {keys - len(self.bounded_to)} of {keys} keys "
            f"give back less than the board takes",
        ]
        if self.bounded_to:
            some = "  ".join(f"{n}: {x:.2g}" for n, x in self.bounded_to.items())
            lines.append(f"    the others do so up to these strengths, by note: {some}")
        if self.open_keys:
            lines.append(
                f"    up to a strength of 1 these do too if they stay as they are: at most "
                f"{self.steady[worst]:.2g} of it, note {self.note[worst]} (limit 1)"
            )
        if self.growing and not self.faults:
            lines.append(
                f"  one key at a time, all tones, up to a strength of {STRONGEST:g}: nothing grows "
                f"({len(self.growing)} keys)"
            )
        return "\n".join([*lines, *self.faults])


def look(table: ModeTable, stepped: SteppedBoard, strings: list[String]) -> Felts:
    """The three questions for a block table, the board that it was made of, without the modes above
    its bands, and the strings that hang on it, one for each row (`strings_of`)."""
    key, axes = np.tile(table["string.note"], AXES), axes_of(table)
    strings, along = strings[: len(key)], strings[len(key) :]
    damped = np.array([len(s.felt) > 0 and s.full_kg_s > 0.0 for s in strings])
    if not damped.any():
        return Felts(*np.zeros((3, 0)), {})
    # 1. The bounds. What the board takes is asked of the table: that is what will be played, and
    #    its resistances take some more than the board that it was made of.
    played: Board = Blocks(table, stepped.level, axes)
    if axes > AXES:
        played = Laden(played, along)
    tones = Tones.on(board_takes(played, stepped.freq_hz, stepped.rate_hz), stepped.rate_hz)
    ours = [strings[r] for r in np.flatnonzero(damped)]
    share, held = np.array([any_order(s, tones) for s in ours]), np.zeros(len(ours))
    for i in np.flatnonzero(~(share < 1.0)):
        held[i] = max(steady(ours[i], tones, part) for part in STEADY_AT)
    # 2. The count, on the stepped board: there a tone in the force makes one in the speed, which
    #    growth.py asks for. In the table's it makes others too, 50 dB below.
    found = Felts(key[damped], share, held, {})
    board = as_stepped(stepped)
    for n in found.bounded_to:
        rows = np.flatnonzero(key == n)
        loop = Loop(board, rows, [strings[r] for r in rows])
        found.growing[n] = [loop.growing(part) for part in COUNT_AT]
    return found


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("whole", type=Path, help="the full board's table")
    ap.add_argument("blocks", type=Path, help="the block table, made from it")
    ap.add_argument("--scene", type=Path, help="the piano's scene, if it is not the default one")
    a = ap.parse_args(argv)
    try:
        whole, table = read_both(a.whole, a.blocks)
    except ValueError as why:
        print(why)
        return 1
    start, rate_hz = time.monotonic(), float(table["block.rate_hz"][0])
    piano, note, unison = piano_of(a.scene, rate_hz), table["string.note"], table["string.unison"]
    strings = strings_of(piano, note, unison, rate_hz, axes_of(table))
    if strings_digest(strings) != table.recipe["strings"]:
        print("the table was made for other strings or felts; these are the scene's")
    found = look(table, made_of(whole, table), strings)
    print(found)
    print(f"{time.monotonic() - start:.0f} s")
    return 1 if found.faults else 0


if __name__ == "__main__":
    sys.exit(main())
