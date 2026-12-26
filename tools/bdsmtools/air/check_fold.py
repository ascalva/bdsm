# -- Air / Check fold: the real board's table with its air, against numbers known by other means ---
# OBJECT:    the check, run by hand, that the table of ADR-0008's board with its air moves as that
#            board and that air do. The tests do the same for small boards and airs made up.
# INVARIANT: what the table is held against comes from this file: the board's own modes and the
#            air's answers as the solver left them, solved together at every one of the solver's
#            frequencies, without the roots, the fit or the spline of fold.py.
# ENFORCED:  structural (what it shares with the folding is what goes into both: the board's motion
#            in the air's patterns, Face, and own_air(), which says what part of the measured loss
#            is the wood's); test: tests/python/test_air_board_table.py (every bound is broken by a
#            table that is wrong in that one thing).
# SEE:       ADR-0008 section 9 (these checks) and 4.1 (the numbers); fold.py (the folding);
#            tests/python/test_air_fold.py and test_air_board_table.py (the small boards).
"""Checks the folding of the air on the real board.

    uv run python -m bdsmtools.air.check_fold --air FOLDER [--lid open|half|off] [--cap-hz HZ]

FOLDER holds what the air answers to the board's motion: air-open.bdsmt, and the file of the lid
that is asked for. The solver that makes them is not in the repository yet, nor are they, at 200 MB
each (bdsmtools.air). Those of ADR-0008 were computed by its test programs on 2026-12-23. That is
why this is no test of the suite.

The board is the one for which the ADR has its numbers (the_piano()), not the default one of today.
Its modes are computed up to --cap-hz. The table's own cap, 21600 Hz, takes ten minutes and 13 GB
for the board alone. The default of 3000 Hz takes seconds: such a board is a little stiffer (its
first tones less than 1 % higher), but it is a board like any other, and the folding has to be right
for each. The folding and the comparison take two to four minutes on one core.

What is checked, with the bound:

    the strings' ends move as board and air do    each third of an octave to 1 kHz: the median
                                                  string within 15 %
    nothing takes a string's loss away            Re Y, the part of an end's motion that takes
                                                  energy, never below a third of the true one
    no string gets energy from the board          Re Y above zero from 20 Hz to the cap
    the spring below the modes                    the bare board's
    the lowest tones that ring                    within 1 % of ADR-0008's in pitch, 12 % in decay

It prints what it finds, and returns 1 if any bound is broken. Two things it leaves open. It looks
at the solver's frequencies only, and those are the points through which fold.py's spline goes, so
it says nothing of the spline between them (answers.py does). And how long the partials ring on such
a table, the other half of ADR-0008's test, needs the strings and stays with the engine's tests.
"""

from __future__ import annotations

import argparse
import dataclasses
import math
import sys
import time
from collections.abc import Callable
from pathlib import Path

import numpy as np

from bdsmtools.air import answers, fold
from bdsmtools.fem import board_table
from bdsmtools.fem.board_standin import BridgeSpec, PlateSpec
from bdsmtools.fem.bridge_beam import PinSpec, Section
from bdsmtools.fem.bridged_board import BridgedBoardSpec
from bdsmtools.fem.mode_table import ModeTable

# ADR-0008's lowest tones of board and air whose loss is below 5 % per radian: pitch [Hz] and decay
# [1/s], from its own programs (artifacts/adr0008/coupled/folded.py). For the plate's loss they took
# 2 % throughout; the bridges' maple has less, which makes the decays here up to 6 % slower.
TONES = {
    "open": ((34.57, 2.085), (55.92, 3.450), (76.58, 4.674), (94.32, 7.518), (103.13, 7.973)),
    "half": ((33.39, 1.909), (55.33, 3.382), (75.92, 5.230), (103.36, 8.737), (132.04, 7.283)),
    "off": ((35.61, 2.159), (56.26, 3.488), (76.97, 4.320), (94.33, 4.852), (102.78, 7.873)),
}


SOLVED_TO_HZ = 3000.0  # board and air are solved together over the modes up to here


def the_piano(cap_hz: float) -> board_table.BoardTableSpec:
    """ADR-0008's board and strings, none of them a default of today. The plate is ADR-0004's, seven
    times as stiff in bending. The bridges are somewhat smaller than a real grand's, slide on it and
    have no pins. The strings are those of the engine's first piano: the lengths of eight keys, a
    constant ratio from key to key between them, two strings to a key from F1 and three from G2."""
    note = np.arange(21, 109)
    keys = (21, 36, 48, 60, 72, 84, 96, 108)
    length_m = np.log([2.000, 1.450, 1.020, 0.620, 0.320, 0.165, 0.085, 0.052])
    board = BridgedBoardSpec(
        plate=PlateSpec(youngs_x_pa=77.0e9, youngs_y_pa=5.6e9, shear_xy_pa=4.9e9),
        layout=BridgeSpec(first_treble_note=43),
        bass=Section(width_m=0.032, height_m=0.050),
        treble=Section(width_m=0.028, height_m=0.025),
        pins=PinSpec(ahead_m=0.0, diameter_m=(0.0, 0.0)),
        foot="sliding",
        cap_hz=cap_hz,
    )
    return board_table.BoardTableSpec(
        board=board,
        length_m=tuple(np.exp(np.interp(note, keys, length_m)).tolist()),
        strings=tuple((1 + (note >= 29) + (note >= 43)).tolist()),
    )


def mobility(table: ModeTable, freq_hz: np.ndarray) -> np.ndarray:
    """How fast every string's end moves per newton on it, Y [m/(N s)], (frequencies, rows): the
    table's modes as the engine runs them."""
    omega = 2.0 * math.pi * table["mode.freq_hz"]
    return _alone(freq_hz, omega, table["mode.decay_per_s"], table["port.weight"])


def _alone(
    freq_hz: np.ndarray, omega_k: np.ndarray, decay: np.ndarray, rows: np.ndarray
) -> np.ndarray:
    """The same for modes that know nothing of each other, with rows (R, K)."""
    w = 2.0 * math.pi * freq_hz[:, None]
    h = 1j * w / (omega_k[None] ** 2 - w * w + 2j * decay[None] * w)
    return h @ (rows**2).T


class Reference:
    """Board and air solved together at the solver's own frequencies: all modes up to SOLVED_TO_HZ,
    and those above by themselves, each with its own air."""

    def __init__(self, spec: board_table.BoardTableSpec, air: board_table.AirAnswers) -> None:
        board, _, rows = board_table.board_of(spec)
        self.compliance = board.static_compliance(rows)
        modes, folding = board.modes(), spec.air.folding
        self.rows = rows @ modes.shapes
        self.omega = 2.0 * math.pi * modes.freq_hz
        face = board_table.face_of(board.plate, modes.shapes[: board.plate.count])
        body = fold.Body(modes.freq_hz, modes.decay_per_s, face, self.rows)
        # The loss of the wood is what the open air leaves of the measured one, and the air sees a
        # mode with a factor (fold.py's overview).
        low = int(np.searchsorted(body.freq_hz, folding.with_to_hz))

        def own(a: answers.Answers, seen: np.ndarray | None) -> fold.OwnAir:
            lowest = a.on_modes(face.on(a.half_waves, low))
            return fold.own_air(body, a, lowest, folding, seen)

        in_open = own(air.in_the_open, None)
        with_lid = own(air.lid, in_open.seen)
        eta = 2.0 * body.decay_per_s / self.omega
        if folding.loss_has_air:
            eta = np.maximum(eta - in_open.radiated, folding.wood_keeps * eta)
        self._wood = 0.5 * eta * self.omega * np.sqrt(1.0 + in_open.mass)  # over 1 kg
        self._heavier = np.sqrt(1.0 + with_lid.mass)
        sound = 0.5 * with_lid.radiated * self.omega / self._heavier
        self._decay = self._wood / self._heavier**2 + sound
        n = self._n = int(np.searchsorted(modes.freq_hz, SOLVED_TO_HZ))
        self._air, self._amount = air.lid, face.on(air.lid.half_waves, n) * in_open.seen[:n]

    def solve(self, from_hz: float, to_hz: float) -> tuple[np.ndarray, np.ndarray]:
        """The solver's frequencies from from_hz to to_hz, and Y of every row at each."""
        a, n = self._air, self._n
        which = np.flatnonzero((a.freq_hz >= from_hz) & (a.freq_hz <= to_hz))
        freq, rows = a.freq_hz[which], self.rows[:, :n]
        lighter = self.rows[:, n:] / self._heavier[n:]
        out = _alone(freq, self.omega[n:] / self._heavier[n:], self._decay[n:], lighter)
        upper = np.triu_indices(len(a.half_waves))
        z = np.zeros((len(a.half_waves), len(a.half_waves)), complex)
        for k, f in enumerate(which):
            w = 2.0 * math.pi * freq[k]
            z[upper] = a.resistance[f] + 1j * a.reactance[f]
            z.T[upper] = z[upper]
            d = 1j * w * (self._amount.T @ z @ self._amount)
            d[np.diag_indices(n)] += self.omega[:n] ** 2 - w * w + 2j * self._wood[:n] * w
            out[k] += 1j * w * (rows.T * np.linalg.solve(d, rows.T)).sum(0)
        return freq, out


def compare(
    table: ModeTable,
    reference: Reference,
    to_hz: float,
    tones: tuple[tuple[float, float], ...],
    say: Callable[[str], None],
) -> int:
    """Holds the table against the reference and says what it finds, bound by bound. to_hz: where
    the folding ends; tones: the pitches [Hz] and decays [1/s] that have to be there. Returns how
    many bounds are broken."""
    broken = 0

    def check(holds: bool, line: str) -> None:
        """One bound: whether it holds, and what was found."""
        nonlocal broken
        broken += not holds
        say(f"{'ok     ' if holds else 'BROKEN '}{line}")

    from_hz, cap_hz = 25.0, float(table["mode.complete_to_hz"][0])
    freq, exact = reference.solve(from_hz, to_hz * 2 ** (1 / 6))
    got = mobility(table, freq)
    count = got.shape[1] // 2  # the strings: first every one's motion up and down, then across

    # Thirds of an octave, the last one round the end of the folding, the first above from_hz.
    below = int(3.0 * math.log2(to_hz / from_hz) - 0.5)
    for middle in to_hz * 2.0 ** (np.arange(-below, 1) / 3.0):
        s = (freq >= middle * 2 ** (-1 / 6)) & (freq < middle * 2 ** (1 / 6))
        off = np.sqrt((np.abs(got[s] - exact[s]) ** 2).mean(0) / (np.abs(exact[s]) ** 2).mean(0))
        up, across = off[:count], off[count:]
        check(
            max(np.median(up), np.median(across)) < 0.15,
            f"{middle:4.0f} Hz: the strings' ends are off by {100 * np.median(up):.1f} % up and "
            f"down, one in ten by {100 * np.percentile(up, 90):.1f}; across by "
            f"{100 * np.median(across):.1f} and {100 * np.percentile(across, 90):.1f}",
        )
    ratio = got.real / exact.real
    low, high = np.percentile(ratio, [10, 90])
    check(
        ratio.min() > 1.0 / 3.0,
        f"what the board takes from a string over the true value: never below {ratio.min():.2f}, "
        f"eight in ten {low:.2f} to {high:.2f}",
    )
    everywhere = np.exp(np.arange(math.log(20.0), math.log(cap_hz), 0.002))
    pieces = np.array_split(everywhere, len(everywhere) // 100)
    least = min(mobility(table, piece).real.min() for piece in pieces)
    check(least > 0.0, f"Re Y at every row, 20 Hz to the cap: {least:.1e} m/(N s) or more")

    def spring(compliance: np.ndarray, rows: np.ndarray, omega: np.ndarray) -> np.ndarray:
        """What the modes leave of the body's give at rest [m/N]."""
        g = rows / omega
        return compliance - g @ g.T

    bare = spring(reference.compliance, reference.rows, reference.omega)
    omega = 2.0 * math.pi * table["mode.freq_hz"]
    with_air = spring(table["port.compliance"], table["port.weight"], omega)
    change = np.abs(with_air - bare).max() / np.abs(bare).max()
    check(
        change < 1e-6, f"the spring below the modes differs from the bare board's by {change:.0e}"
    )

    pitch, decay = table["mode.freq_hz"], table["mode.decay_per_s"]
    rings = np.flatnonzero(decay / (math.pi * pitch) < 0.05)
    for f, s in tones:
        k = rings[np.argmin(np.abs(pitch[rings] - f))]
        check(
            abs(pitch[k] / f - 1.0) < 0.01 and abs(decay[k] / s - 1.0) < 0.12,
            f"tone at {pitch[k]:.2f} Hz, {decay[k]:.3f} / s; ADR-0008: {f:.2f} Hz, {s:.3f} / s",
        )
    say("every bound holds" if not broken else f"{broken} bounds are broken")
    return broken


def main(argv: list[str] | None = None) -> int:
    """The command line. Returns 0 when every bound holds."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--air", type=Path, metavar="FOLDER", required=True, help="the air's answers")
    ap.add_argument("--lid", choices=answers.OPEN_LIDS, default="open")
    ap.add_argument("--cap-hz", type=float, default=3000.0, help="the board's modes go up to here")
    a = ap.parse_args(argv)
    start = time.monotonic()

    def say(line: str) -> None:
        print(f"{time.monotonic() - start:7.1f} s  {line}", flush=True)

    try:
        air = board_table.AirAnswers.read(a.air, a.lid)
        spec = dataclasses.replace(the_piano(a.cap_hz), air=air.spec())
        table = board_table.make_table(spec, say, air)
    except (answers.AirError, fold.FoldError) as e:
        print(e, file=sys.stderr)
        return 1
    say("board and air solved together")
    reference = Reference(spec, air)
    return 1 if compare(table, reference, spec.air.folding.to_hz, TONES[a.lid], say) else 0


if __name__ == "__main__":
    sys.exit(main())
