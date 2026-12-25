# -- Tools / A wound string by transfer matrices: the reference for the engine's rod ---------------
# OBJECT:    a wound string whose copper stops short of both pins, as Timoshenko's rod in three
#            parts: its partials, their pull on the pins and their masses, by a method that shares
#            nothing with the engine's; and the table of five strings of the piano that T6 compares
#            the engine with (tests/python/data/bare_ends.json).
# INVARIANT: no number here comes from the engine: a string is given by its maker's numbers and its
#            pitch, and partial n is the solution whose motion changes its sign n - 1 times; what is
#            stored is right to the digits it has (340 are carried, 10 are written), but for the
#            masses, right to 1e-5.
# ENFORCED:  test: tests/python/test_bare_ends.py (the stored table is what this file computes, the
#            closed form of a string without bare ends, and the engine against the table).
# SEE:       docs/adr/0006-derivations.md, 12 (the equations); core/src/resonators/string_modes.cpp
#            (the engine's way: waves and phases); docs/DESIGN.md, test T6.
"""The partials of a wound string with bare ends, by transfer matrices.

The motion of a rod under tension, y across it and theta the angle of its slices, obeys

    mu y_tt = (T y' + kGA (y' - theta))',   I_r theta_tt = EI theta'' + kGA (y' - theta)

(string_modes.hpp's overview says what each letter is). For a motion exp(i w t) and the four numbers
X = (y, theta, M, F), with M = EI theta' the moment and F = T y' + kGA (y' - theta) the force across
the string, that is a linear equation of first order along the string, X' = A X, with one matrix A
for the core and one for the core with its copper. A stretch of length s takes X to exp(A s) X, and
since M and F go on evenly where the copper ends, the three stretches' matrices multiply. Both pins
hold y at 0 and leave theta free, so M is 0 there: w is a partial's where a string that leaves one
pin with some theta and F arrives at the other with y = M = 0.

The engine finds the same partials from the waves that travel and die away on each part. Here there
are no waves, and nothing is left out. The price is that the dying waves grow by up to exp(450)
along the string and must cancel at its end, so everything is worked out in 340 decimal digits.

`python -m bdsmtools.analysis.rod` writes the table anew, in some five minutes. It is needed only
when a number of one of the five strings changes in core/src/assemblies/piano_tables.cpp: change it
in STRINGS too.
"""

from __future__ import annotations

import argparse
import itertools
import json
import math
import re
from collections.abc import Sequence
from dataclasses import dataclass
from decimal import Decimal, localcontext
from pathlib import Path

STEEL_KG_M3 = 7850.0
STEEL_PA = 202e9  # Young's modulus
STEEL_SHEAR_PA = 79e9
COPPER_KG_M3 = 8920.0
SHEAR_SHAPE = 0.9  # of a round section: the share of it that carries the force across evenly

DIGITS = 340
# The highest partial that the piano keeps lies below this.
TOP_HZ = 16000.0
REFERENCE = Path(__file__).resolve().parents[3] / "tests" / "python" / "data" / "bare_ends.json"


@dataclass(frozen=True)
class Wound:
    """One wound string as its maker lists it. Lengths [m]."""

    note: int
    """The key (MIDI); the string's first partial is its pitch in equal temperament."""
    length_m: float
    core_m: float
    """The diameter of the steel wire."""
    copper_m: float
    """The diameter of the copper wire wound round it."""
    bare_share: float
    """The share of the length that is bare at either end."""
    stiffens: float
    """How much stiffer the copper makes the core, as a share of the core's own stiffness."""
    steel_pa: float = STEEL_PA
    """The Young's modulus of the core."""


# A0, C1, E1, C2 and E2 of the Steinway B (core/src/assemblies/piano_tables.cpp): the strings that
# T6 names.
STRINGS = (
    Wound(21, 1.506, 1.600e-3, 2.15e-3, 0.0139, 0.38),
    Wound(24, 1.450, 1.400e-3, 1.85e-3, 0.0149, 0.52),
    Wound(28, 1.361, 1.225e-3, 1.50e-3, 0.0156, 0.25),
    Wound(36, 1.138, 1.000e-3, 0.75e-3, 0.0156, 0.10),
    Wound(40, 1.027, 0.950e-3, 0.55e-3, 0.0158, 0.00),
)

Matrix = list[list[Decimal]]


def _times(a: Matrix, b: Matrix) -> Matrix:
    """The product of two 4 x 4 matrices."""
    return [
        [sum((a[i][k] * b[k][j] for k in range(4)), Decimal(0)) for j in range(4)] for i in range(4)
    ]


def _exp(a: Matrix, length: Decimal) -> Matrix:
    """exp(a length): the series for a 16,384th of the length, squared fourteen times."""
    halvings = 14
    step = length / 2**halvings
    small = [[x * step for x in row] for row in a]
    result = [[Decimal(int(i == j)) for j in range(4)] for i in range(4)]
    term = [row[:] for row in result]
    n = 0
    while max(abs(x) for row in term for x in row) > Decimal(10) ** -DIGITS:
        n += 1
        term = [[x / n for x in row] for row in _times(term, small)]
        result = [
            [x + y for x, y in zip(p, q, strict=True)] for p, q in zip(result, term, strict=True)
        ]
    for _ in range(halvings):
        result = _times(result, result)
    return result


@dataclass(frozen=True)
class Partial:
    """One partial, for a motion of amplitude 1 where the copper lies."""

    freq_hz: float
    pull_kg: float
    """The force on a pin over omega^2. Both pins are pulled alike, as the string is symmetric."""
    mass_kg: float
    """The integral of mu y^2 + I_r theta^2."""


class Rod:
    """A Wound under a tension [N], ready to be solved."""

    def __init__(self, string: Wound, tension_n: float) -> None:
        d, w = Decimal(string.core_m), Decimal(string.copper_m)
        pi = Decimal(math.pi)
        area = pi / 4 * d * d
        self.length = Decimal(string.length_m)
        self.bare = Decimal(string.bare_share) * self.length
        self.tension = Decimal(tension_n)
        self.shear = Decimal(SHEAR_SHAPE) * Decimal(STEEL_SHEAR_PA) * area  # kGA
        steel = Decimal(STEEL_KG_M3) * area
        # One turn of the copper is pi (d + w) long, 1 / w turns lie on a metre, and their centres
        # on a ring of radius (d + w) / 2. Half its mean square distance from the axis counts for a
        # turn about a diameter.
        copper = Decimal(COPPER_KG_M3) * pi * pi / 4 * w * (d + w)
        ring = (d + w) / 2
        core_turning = steel * d * d / 16
        core_bending = Decimal(string.steel_pa) * area * d * d / 16
        # (mu, I_r, EI) of the core and of the core with its copper.
        self.core = (steel, core_turning, core_bending)
        self.wound = (
            steel + copper,
            core_turning + copper * (ring * ring / 2 + 3 * w * w / 32),
            core_bending * (1 + Decimal(string.stiffens)),
        )

    def _matrix(self, part: tuple[Decimal, Decimal, Decimal], w: Decimal) -> Matrix:
        """A of X' = A X for X = (y, theta, M, F) at the angular frequency w."""
        mu, turning, bending = part
        zero = Decimal(0)
        both = self.tension + self.shear
        # y' = (F + kGA theta) / (T + kGA) from F's definition; F' = -mu w^2 y;
        # M' = -I_r w^2 theta - kGA (y' - theta).
        return [
            [zero, self.shear / both, zero, 1 / both],
            [zero, zero, 1 / bending, zero],
            [zero, self.shear * self.tension / both - turning * w * w, zero, -self.shear / both],
            [-mu * w * w, zero, zero, zero],
        ]

    def across(self, w: Decimal) -> Matrix:
        """What the whole string makes of X at one pin."""
        end = _exp(self._matrix(self.core, w), self.bare)
        middle = _exp(self._matrix(self.wound, w), self.length - 2 * self.bare)
        return _times(end, _times(middle, end))

    def misses(self, w: Decimal) -> Decimal:
        """Zero where w is a partial's: the determinant that lets some theta and F at one pin arrive
        as y = M = 0 at the other."""
        t = self.across(w)
        return t[0][1] * t[2][3] - t[0][3] * t[2][1]

    def root(self, guess: float) -> Decimal:
        """The partial's angular frequency next to a guess, by the secant."""
        w0, w1 = Decimal(guess), Decimal(guess) * (1 + Decimal("1e-6"))
        f0, f1 = self.misses(w0), self.misses(w1)
        for _ in range(40):
            if abs(w1 - w0) <= Decimal("1e-40") * w1:
                return w1
            w0, w1 = w1, w1 - f1 * (w1 - w0) / (f1 - f0)
            f0, f1 = f1, self.misses(w1)
        raise ArithmeticError(f"no partial found from {guess} rad/s")

    def shape(self, w: Decimal, steps: int) -> tuple[Partial, int]:
        """The partial at w, and how often its motion changes its sign between the pins. `steps` cut
        each bare end, and 40 times as many the copper: Simpson's rule needs them even."""
        t = self.across(w)
        x = [Decimal(0), Decimal(1), Decimal(0), -t[0][1] / t[0][3]]
        pull = abs(x[3])
        mass = Decimal(0)
        amplitude2 = Decimal(0)
        positive: list[bool] = []  # whether y is, from the first cut to the last pin
        for part, length, cuts in (
            (self.core, self.bare, steps),
            (self.wound, self.length - 2 * self.bare, 40 * steps),
            (self.core, self.bare, steps),
        ):
            if not length:
                continue
            step = _exp(self._matrix(part, w), length / cuts)
            path = [x]
            for _ in range(cuts):
                x = [sum((step[i][j] * x[j] for j in range(4)), Decimal(0)) for i in range(4)]
                path.append(x)
            positive += [p[0] > 0 for p in path[1:]]
            mu, turning, _ = part
            density = [mu * p[0] * p[0] + turning * p[1] * p[1] for p in path]
            weights = [1] + [4, 2] * (cuts // 2 - 1) + [4, 1]
            mass += sum((g * v for g, v in zip(weights, density, strict=True)), Decimal(0)) * (
                length / cuts / 3
            )
            if part is self.wound:
                # Far from the ends the motion is R sin(k s + phi): three points in a row, with the
                # largest of them near the middle, give cos(k h) and with it R^2.
                middle = max(
                    range(cuts // 2 - cuts // 8, cuts // 2 + cuts // 8),
                    key=lambda i: abs(path[i][0]),
                )
                h = max(1, steps // 4)
                left, mid, right = (path[middle + i][0] for i in (-h, 0, h))
                cos = (left + right) / (2 * mid)
                amplitude2 = mid * mid + (right - left) ** 2 / (4 * (1 - cos * cos))
        amplitude = amplitude2.sqrt()
        omega2 = w * w
        # At the last pin y is 0 and has a sign from rounding alone.
        changes = sum(a != b for a, b in itertools.pairwise(positive[:-1]))
        return (
            Partial(
                freq_hz=float(w) / (2 * math.pi),
                pull_kg=float(pull / amplitude / omega2),
                mass_kg=float(mass / amplitude2),
            ),
            changes,
        )


def pitch_hz(note: int) -> float:
    """The key's pitch in equal temperament, A4 = 440 Hz."""
    return 440.0 * 2.0 ** ((note - 69) / 12)


def tuned(string: Wound) -> float:
    """The tension [N] at which the string's first partial is its key's pitch."""
    with localcontext() as context:
        context.prec = DIGITS
        w = Decimal(2 * math.pi) * Decimal(pitch_hz(string.note))
        # Wound from pin to pin and limp it would need mu (2 L f)^2, which is a few percent off.
        mu = Rod(string, 1.0).wound[0]
        t0 = float(mu) * (2 * string.length_m * pitch_hz(string.note)) ** 2
        t1 = 0.99 * t0
        f0, f1 = Rod(string, t0).misses(w), Rod(string, t1).misses(w)
        while abs(t1 - t0) > 1e-15 * t1:
            t0, t1 = t1, t1 - float(f1 / (f1 - f0)) * (t1 - t0)
            f0, f1 = f1, Rod(string, t1).misses(w)
            if f1 == f0:
                break
        return t1


def partials(string: Wound, tension_n: float, most: int | None = None) -> list[Partial]:
    """The string's partials below TOP_HZ, in rising order from the first; no more than `most`.

    Each is looked for where the two before it say, and counted by its changes of sign: one that was
    not the one looked for ends the search with an error."""
    with localcontext() as context:
        context.prec = DIGITS
        rod = Rod(string, tension_n)
        found: list[Partial] = []
        # Partial 0 is rest, and the first nearly that of a limp string.
        omega = [0.0, math.pi / string.length_m * math.sqrt(tension_n / float(rod.wound[0]))]
        while most is None or len(found) < most:
            n = len(found) + 1
            w = rod.root(omega[1] if n == 1 else 2 * omega[n - 1] - omega[n - 2])
            partial, changes = rod.shape(w, max(8, 2 * math.ceil(n / 8)))
            if changes != n - 1:
                raise ArithmeticError(f"note {string.note}: found partial {changes + 1}, not {n}")
            if partial.freq_hz >= TOP_HZ:
                break
            omega[n:] = [float(w)]
            found.append(partial)
        return found


def table() -> dict:
    """What REFERENCE holds."""
    rows = []
    for string in STRINGS:
        tension_n = tuned(string)
        found = partials(string, tension_n)
        rows.append(
            {
                "note": string.note,
                "length_m": string.length_m,
                "core_m": string.core_m,
                "copper_m": string.copper_m,
                "bare_share": string.bare_share,
                "stiffens": string.stiffens,
                "tension_n": float(f"{tension_n:.12g}"),
                "partials": [
                    [float(f"{x:.10g}") for x in (p.freq_hz, p.pull_kg, p.mass_kg)] for p in found
                ],
            }
        )
        print(f"note {string.note}: {len(found)} partials, {tension_n:.3f} N", flush=True)
    return {
        "about": "T6: five wound strings with bare ends, by transfer matrices in 340 digits. "
        "Written by python -m bdsmtools.analysis.rod, whose file says what each number is. Of each "
        "partial: freq_hz, pull_kg, mass_kg.",
        "strings": rows,
    }


def written(data: dict) -> str:
    """The table as the file has it: JSON with a line for each partial."""
    text = json.dumps(data, indent=1)
    return re.sub(r"\[\s+([-\d.e]+),\s+([-\d.e]+),\s+([-\d.e]+)\s+\]", r"[\1, \2, \3]", text) + "\n"


def main(argv: Sequence[str] | None = None) -> int:
    """Write the reference table."""
    parser = argparse.ArgumentParser(description=main.__doc__)
    parser.add_argument("--out", type=Path, default=REFERENCE, help="the file to write")
    out: Path = parser.parse_args(argv).out
    out.write_text(written(table()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
