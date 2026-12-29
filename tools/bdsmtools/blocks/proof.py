# -- Blocks / Proof: that the full board in blocks can never give energy ---------------------------
# OBJECT:    the balance of energy of a block table: every mode with 60 digits, the matrices, the
#            rounding of the closed loop; and the command that proves a table.
# INVARIANT: the proof is about the numbers that are played: they are read from the table, and only
#            the engine's coefficients of the single step come from elsewhere (stepped.py). A number
#            that is not one is a fault.
# ENFORCED:  test: tests/python/test_blocks.py (a table that is sound passes; one with a mode's
#            resistance, a matrix, one half of it, a lag or a frequency changed does not).
# SEE:       many_digits.py (one mode); courses.py (what the balance of a mode is); closing.py (the
#            loop's rounding); ADR-0003 (why nothing in the engine may give energy).
r"""Proves of a block table that no music can draw energy from the board.

    uv run python -m bdsmtools.blocks.proof WHOLE.bdsmt BLOCKS.bdsmt [--every N --first M]
                                                                      [--processes P]

It takes a tenth of a second for each mode, a quarter of an hour for a grand's 8,000 on one core.
The exit code is 0 if every mode was looked at and there is no fault, 1 for a fault, and 2 if there
is none in the part that `--every` and `--first` left.

What there is to prove
----------------------
In a block the strings do on the board the work

    W = T * sum over rows and samples of  force * mean speed.

The board plays references, patterns, anchors, lags and resistances over its points, but all of it
is linear, and the same for every row. So the rows' speeds fall apart into a sum: every mode n moves
the rows by its weights w_n and is pushed by w_n' e, as if it were alone, with its own references,
anchors and resistance. W falls apart in the same way. It is therefore enough to prove four things:

1. Each mode alone cannot give more than it got, and that with half of its resistance
   (many_digits.py).
2. The spring. Its modes all have one step, and the rows feel them through one matrix, S L S' + D.
   If L and D have no negative eigenvalue, that matrix is a sum of w w', and one proof for the step,
   with half of its resistance too, does for all of them.
3. The other halves. They are not needed for the modes, so they can pay for what the rounding of the
   closed loop does (closing.py). Over the points they are a matrix, and every motion of the points
   meets at least its least eigenvalue. The report says how many times over that is enough, with
   free strings. Points along the strings, if there are any, have a resistance of their own beside
   the modes', which is counted in the same way.
4. The program plays the sums over all modes as matrices: `point.lags`, `.rest` and `.swing`. They
   must be those of the modes, the spring and the resistances, and nothing else. And each must be
   its own mirror image: a push at one point moves another as a push there moves the first. A
   matrix whose halves differ could be drawn from, whatever its eigenvalues say.

What is left out is the rounding of the program's own sums over the patterns and the points. It has
the last digit of double precision for its size, as the closed loop's has, and what the halves leave
beyond that one is for it. For a program in single precision this proves nothing.
"""

from __future__ import annotations

import argparse
import itertools
import math
import sys
import time
from collections.abc import Iterator
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from bdsmtools.blocks import many_digits
from bdsmtools.blocks.closing import measure, needed
from bdsmtools.blocks.courses import RESISTOR_LAGS, K, courses
from bdsmtools.blocks.design import BlockBoard, groups_of_rows
from bdsmtools.blocks.points import ALONG
from bdsmtools.blocks.stepped import SteppedBoard, Steps
from bdsmtools.blocks.strings import answers_of, piano_of, strings_of
from bdsmtools.blocks.table import axes_of, from_table, made_of, read_both, strings_digest

HALF = 0.5  # of every resistance is for its own mode, the rest for the closed loop's rounding
MOST_NEGATIVE = -1e-12  # of the largest: an eigenvalue that is only rounding
MOST_OFF = 1e-13  # how far, of the largest number, a matrix may be from the sum it stands for
CHUNK = 16  # modes that a process takes at a time

# A mode as many_digits.balance wants it.
Case = tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, float, float]


@dataclass(frozen=True)
class Proof:
    """What was found, in the order of the overview."""

    modes: int  # of the board
    looked_at: int  # how many of them; a proof looks at all
    failed: list[int]  # the numbers of those that could give energy
    least_pivot: float  # over all of them; more than 0
    spring_pivot: float
    negative: dict[str, float]  # for each matrix its least eigenvalue over its largest
    loop_asks: float  # the resistance at the points that the loop's rounding asks for
    there: float  # what the modes leave for it there
    off: float  # how far the matrices are from what they stand for
    lopsided: list[str]  # the matrices that are not their own mirror images

    @property
    def reserve(self) -> float:
        """How many times over the loop's rounding is paid for; has to be 1 at least."""
        return self.there / self.loop_asks

    @property
    def faults(self) -> list[str]:
        """What does not hold, in words."""
        said = []
        if self.failed:
            said.append(f"{len(self.failed)} modes can give energy, the first is {self.failed[0]}")
        if not self.spring_pivot > 0.0:
            said.append("the spring's step can give energy")
        said += [
            f"{k}: a negative eigenvalue"
            for k, v in self.negative.items()
            if not v >= MOST_NEGATIVE
        ]
        if not self.loop_asks <= self.there:
            said.append("the closed loop's rounding is not covered")
        if not self.off <= MOST_OFF:
            said.append("the points' matrices are not those of the modes")
        said += [f"{k}: its two halves differ" for k in self.lopsided]
        return said

    def __str__(self) -> str:
        """The report."""
        lines = [
            f"{self.looked_at} of {self.modes} modes, the least pivot {self.least_pivot:.1e}; "
            f"the spring's step {self.spring_pivot:.1e} (more than 0)",
            *(
                f"{k}: least eigenvalue over the largest {v:.1e} (limit {MOST_NEGATIVE:g})"
                for k, v in self.negative.items()
            ),
            f"the closed loop's rounding asks for {self.loop_asks:.2g} of resistance at the "
            f"points; half of the modes' is {self.there:.2g} there, {self.reserve:.3g} times that",
            f"the points' matrices are off by {self.off:.1e} (limit {MOST_OFF:g})",
        ]
        if self.faults:
            return "\n".join([*lines, *self.faults])
        if self.looked_at < self.modes:
            return "\n".join([*lines, "no fault found; a proof has to look at every mode"])
        return "\n".join([*lines, "no music can draw energy from this board"])


# ==================================================================================================
# The four things
# ==================================================================================================


def _step(s: Steps, n: int) -> np.ndarray:
    """The five coefficients of one mode."""
    return np.array([s.c_q[n], s.delta[n], s.y0[n], s.mass_kg[n], s.stiffness_n_m[n]])


def cases(board: BlockBoard, steps: Steps) -> Iterator[Case]:
    """Every mode of the board, in order, with half of its resistance."""
    for band in board.bands:
        for q in band.narrow:
            time_in, time_out = band.time_in @ q.mix_in, band.time_out @ q.mix_out
            t = q.mix_in.shape[1]
            for n in range(q.first, q.last):
                into, out = band.into[n - band.first, :, :t], band.out[n - band.first, :, :t]
                own = HALF * float(board.resistance[n])
                yield _step(steps, n), time_in, time_out, into, out, own, board.rate_hz


def least_of(case: Case) -> float:
    """The smaller of the two pivots of many_digits.balance; NaN for a mode with a number that is
    not one."""
    if not all(np.isfinite(x).all() for x in case):
        return math.nan
    return float(min(many_digits.balance(*case)))


def least_eigenvalues(board: BlockBoard, note: np.ndarray) -> dict[str, float]:
    """For each matrix that must not have a negative eigenvalue the least one over the largest."""
    axes = len(board.spring_own) // len(note)
    keys = [board.spring_own[np.ix_(g, g)] for g in groups_of_rows(note, axes)]

    def least(matrices: list[np.ndarray]) -> float:
        if not all(np.isfinite(m).all() for m in matrices):
            return math.nan
        values = [np.linalg.eigvalsh(0.5 * (m + m.T)) for m in matrices]
        return float(min(v[0] / max(v[-1], 1e-300) for v in values))

    return {
        "the spring at the points": least([board.spring_points]),
        "the strings' own springs": least(keys),
    }


def lopsided(board: BlockBoard) -> list[str]:
    """The matrices that are not their own mirror images, bit for bit."""
    matrices = {
        "the spring at the points": board.spring_points,
        "the strings' own springs": board.spring_own,
        "the points' resistance": board.point_resistance,
        "the points' lags": board.lags,
        "the points' rest": board.rest,
        "the points' swing": board.swing,
    }
    return [k for k, m in matrices.items() if not np.array_equal(m, np.swapaxes(m, -1, -2))]


def share_there(board: BlockBoard) -> float:
    """What the modes leave for the loop's rounding: the least that a motion of the points meets of
    the other halves, in closing.py's measure, against half of what each point answers in lag 0."""
    size = measure(board)
    left = (1.0 - HALF) * board.point_resistance * np.outer(size, size)
    return float(np.linalg.eigvalsh(left)[0])


def how_far_off(board: BlockBoard, stepped: SteppedBoard) -> float:
    """The largest difference between what is played for all modes at once and what the modes, the
    spring and the resistances say it is, beside its largest number."""
    c, s = courses(stepped.modes, board.rate_hz), courses(stepped.spring_step, board.rate_hz)
    Q, L, R, T = board.weights(), board.spring_points, board.point_resistance, 1.0 / board.rate_hz
    part, r = board.spring, board.spring.resistance * T
    of_modes = T * ((Q * board.resistance) @ Q.T + part.resistance * L)
    # The points along the strings may have more, each for itself, but none can have less.
    more = np.where(board.places.direction == ALONG, np.diag(R - of_modes), 0.0)
    pairs = [
        (R, of_modes + np.diag(np.maximum(more, 0.0))),
        (board.block_step, c.block_step),
        (board.turn_per_s, stepped.modes.turn_per_s),
        (part.block_step, s.block_step[0]),
        (np.array([part.turn_per_s]), stepped.spring_step.turn_per_s),
        (part.lags, s.lags[:, 0] + RESISTOR_LAGS * r),
        (np.array([part.rest]), s.rest + K * T * r),
        (np.array([part.swing]), s.swing - 2 * K * r),
        (board.rest, (Q * c.rest) @ Q.T + s.rest[0] * L + K * T * R),
        (board.swing, (Q * c.swing) @ Q.T + s.swing[0] * L - 2 * K * R),
    ]
    for k in range(K):
        made = (Q * c.lags[k]) @ Q.T + s.lags[k, 0] * L + RESISTOR_LAGS[k] * R
        pairs.append((board.lags[k], made))
    # numpy's max, unlike Python's, does not pass over a number that is not one.
    return float(np.max([np.abs(a - b).max() / np.abs(b).max() for a, b in pairs]))


def prove(
    board: BlockBoard,
    stepped: SteppedBoard,
    note: np.ndarray,
    z: np.ndarray,
    every: int = 1,
    first: int = 0,
    processes: int = 1,
) -> Proof:
    """The proof for a board that was made from `stepped`, with strings of these keys that answer
    by z (strings.py). every, first: only every n-th mode, from the first-th on."""
    chosen = itertools.islice(cases(board, stepped.modes), first, None, every)
    if processes == 1:
        least = [least_of(c) for c in chosen]
    else:
        with ProcessPoolExecutor(processes) as pool:
            least = list(pool.map(least_of, chosen, chunksize=CHUNK))
    s = board.spring
    spring: Case = (
        _step(stepped.spring_step, 0),
        s.time_in,
        s.time_out,
        s.into,
        s.out,
        HALF * s.resistance,
        board.rate_hz,
    )
    return Proof(
        modes=board.modes,
        looked_at=len(least),
        failed=[first + i * every for i, x in enumerate(least) if not x > 0.0],
        least_pivot=float(np.min(least, initial=1.0)),
        spring_pivot=least_of(spring),
        negative=least_eigenvalues(board, note),
        loop_asks=needed(board, note, z),
        there=share_there(board),
        off=how_far_off(board, stepped),
        lopsided=lopsided(board),
    )


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("whole", type=Path, help="the full board's table")
    ap.add_argument("blocks", type=Path, help="the block table, made from it")
    ap.add_argument("--every", type=int, default=1, help="only every n-th mode")
    ap.add_argument("--first", type=int, default=0, help="beginning with this one")
    ap.add_argument("--processes", type=int, default=1, help="how many cores to use")
    ap.add_argument("--scene", type=Path, help="the piano's scene, if it is not the default one")
    a = ap.parse_args(argv)
    try:
        whole, table = read_both(a.whole, a.blocks)
    except ValueError as why:
        print(why)
        return 1
    start, board = time.monotonic(), from_table(table)
    note, unison = table["string.note"], table["string.unison"]
    piano = piano_of(a.scene, board.rate_hz)
    strings = strings_of(piano, note, unison, board.rate_hz, axes_of(table))
    if strings_digest(strings) != table.recipe["strings"]:
        print("the table was made for other strings or felts; here the scene's close the loop")
    proof = prove(
        board,
        made_of(whole, table),
        note,
        answers_of(strings),
        a.every,
        a.first,
        a.processes,
    )
    print(proof)
    print(f"{time.monotonic() - start:.0f} s")
    if proof.faults:
        return 1
    return 0 if proof.looked_at == proof.modes else 2


if __name__ == "__main__":
    sys.exit(main())
