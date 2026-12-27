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

1. Each mode alone cannot give more than it got (many_digits.py).
2. The spring. Its modes all have one step, and the rows feel them through one matrix, S L S' + D.
   If L and D have no negative eigenvalue, that matrix is a sum of w w', and one proof for the step
   does for all of them.
3. What the matrices have beyond that. The points have a resistance R; less what belongs to the
   modes and the spring in it, it is a resistance of its own, which takes energy if it has no
   negative eigenvalue. It must even be large enough to pay for what rounding the closed loop can
   do (closing.py). That is asked with free strings here; the table is made with more.
4. The program plays the sums over all modes as matrices: `point.lags`, `.rest` and `.swing`. They
   must be those of the modes, the spring and the resistances, and nothing else. And each must be
   its own mirror image: a push at one point moves another as a push there moves the first. A
   matrix whose halves differ could be drawn from, whatever its eigenvalues say.

What is left out is the rounding of the program's own sums. Every mode has a billionth of a sample
more resistance than it needs, for a program whose signals are in double. For signals in single this
proves nothing.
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
from bdsmtools.blocks.closing import needed
from bdsmtools.blocks.courses import RESISTOR_LAGS, K, courses
from bdsmtools.blocks.design import BlockBoard, groups_of_rows
from bdsmtools.blocks.stepped import SteppedBoard, Steps, below, stepped_board
from bdsmtools.blocks.strings import answers_of_strings, piano_of
from bdsmtools.blocks.table import from_table, made_from, strings_digest
from bdsmtools.fem import mode_table

MOST_NEGATIVE = -1e-12  # of the largest: an eigenvalue that is only rounding
MOST_OFF = 1e-11  # how far, of the largest number, a matrix may be from the sum it stands for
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
    loop_asks: float  # the share of resistance at the points that the loop's rounding asks for
    there: float  # the share that is there
    off: float  # how far the matrices are from what they stand for
    lopsided: list[str]  # the matrices that are not their own mirror images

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
            f"points, there is {self.there:.2g}",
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
    """Every mode of the board, in order."""
    for band in board.bands:
        for q in band.narrow:
            time_in, time_out = band.time_in @ q.mix_in, band.time_out @ q.mix_out
            t = q.mix_in.shape[1]
            for n in range(q.first, q.last):
                into, out = band.into[n - band.first, :, :t], band.out[n - band.first, :, :t]
                own = float(board.resistance[n])
                yield _step(steps, n), time_in, time_out, into, out, own, board.rate_hz


def least_of(case: Case) -> float:
    """The smaller of the two pivots of many_digits.balance; NaN for a mode with a number that is
    not one."""
    if not all(np.isfinite(x).all() for x in case):
        return math.nan
    return float(min(many_digits.balance(*case)))


def least_eigenvalues(board: BlockBoard, note: np.ndarray) -> dict[str, float]:
    """For each matrix that must not have a negative eigenvalue the least one over the largest."""
    keys = [board.spring_own[np.ix_(g, g)] for g in groups_of_rows(note)]

    def least(matrices: list[np.ndarray]) -> float:
        if not all(np.isfinite(m).all() for m in matrices):
            return math.nan
        values = [np.linalg.eigvalsh(0.5 * (m + m.T)) for m in matrices]
        return float(min(v[0] / max(v[-1], 1e-300) for v in values))

    return {
        "the spring at the points": least([board.spring_points]),
        "the strings' own springs": least(keys),
        "the points' own resistance": least([_own_resistance(board)]),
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


def _own_resistance(board: BlockBoard) -> np.ndarray:
    """What the points' resistance has beyond the modes' and the spring's."""
    Q, T = board.weights(), 1.0 / board.rate_hz
    theirs = (Q * board.resistance) @ Q.T + board.spring.resistance * board.spring_points
    return board.point_resistance - T * theirs


def share_there(board: BlockBoard) -> float:
    """The points' own resistance in closing.py's measure: against half of what the points answer
    in lag 0."""
    size = 1.0 / np.sqrt(0.5 * np.diag(board.lags[0]))
    return float(np.linalg.eigvalsh(_own_resistance(board) * np.outer(size, size))[0])


def how_far_off(board: BlockBoard, stepped: SteppedBoard) -> float:
    """The largest difference between what is played for all modes at once and what the modes, the
    spring and the resistances say it is, beside its largest number."""
    c, s = courses(stepped.modes, board.rate_hz), courses(stepped.spring_step, board.rate_hz)
    Q, L, R, T = board.weights(), board.spring_points, board.point_resistance, 1.0 / board.rate_hz
    part, r = board.spring, board.spring.resistance * T
    pairs = [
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
        s.resistance,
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
    whole, table = mode_table.read(a.whole), mode_table.read(a.blocks)
    if not made_from(table, whole):
        print(f"{a.blocks} was not made from {a.whole}")
        return 1
    start, board = time.monotonic(), from_table(table)
    note, unison = table["string.note"], table["string.unison"]
    z = answers_of_strings(piano_of(a.scene, board.rate_hz), note, unison, board.rate_hz)
    if strings_digest(z) != table.recipe["strings"]:
        print("the table was made for other strings; the loop is closed with the scene's here")
    proof = prove(
        board,
        below(stepped_board(whole, board.rate_hz), board.top_hz),
        note,
        z,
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
