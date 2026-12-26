# -- Air / Answers: what the air pushes back when a board moves ------------------------------------
# OBJECT:    the impedance of the air at the face of a board: for each of some hundred frequencies,
#            the force with which the air holds back one pattern of motion when another one moves;
#            the file that holds it; and its values between those frequencies, on a body's modes.
# INVARIANT: the impedance is symmetric: pattern p feels from q what q feels from p. A motion of the
#            face that the patterns can express gives the same answer however it is cut into modes.
# ENFORCED:  structural (the file holds one triangle of each matrix); test:
#            tests/python/test_air_answers.py.
# SEE:       ADR-0008 3.1 and appendix A.1 (the definition); fold.py (who asks); fem/mode_table.py
#            (the file's format).
"""The air's answer to every motion of a board, as the solver of the air leaves it.

What an answer is
-----------------
A board moves up and down with the velocity v(x, y) at one frequency omega. The air on its two faces
answers with a pressure, and the difference of the two pushes the board back. The air is linear:
twice the speed gives twice the pressure, and the answers to two motions add. So it is enough to
know the answer to each of a set of patterns, of which every motion is a sum. The patterns are
products of sines over a rectangle,

    s_q(x, y) = sin(i_q pi x / a) sin(j_q pi y / b)

    a, b       the sides of the rectangle [m], x along the piano's strings and y across them
    i_q, j_q   how many half-waves pattern q has along x and along y

For the rectangular board of today the rectangle is the board. A board of another outline lies in
the smallest rectangle around it and stands still outside its own edge, and its motion is a sum of
the same sines.

If pattern q moves with the velocity v_q, the air holds pattern p back with the force

    int (pressure above - pressure below) s_p dA = sum_q Z_pq(omega) v_q                         [N]

Z is the impedance [kg/s], complex, for motions e^(+i omega t). Its real part takes energy out of
the board: sound that leaves, or that the case swallows. Its imaginary part over omega is the mass
of the air that has to swing along [kg]. Where it is negative the air is shut in, and pushes back
like a spring. Z depends on the outline, the rim, the lid and the floor. It does not depend on the
board's wood, its bridge or its strings, so one file serves many boards.

The file
--------
A mode table's format (fem/mode_table.py: NAME.bdsmt with NAME.json beside it), one file for each
state of the lid, air-<lid>.bdsmt:

    air.freq_hz       (F)       the frequencies, ascending
    air.half_waves    (Q, 2)    i_q and j_q of every pattern
    air.sides_m       (2)       a and b
    air.resistance    (F, T)    Re Z, the upper triangle row by row, T = Q (Q + 1) / 2
    air.reactance     (F, T)    Im Z

With 294 patterns and 300 frequencies that is 208 MB. The recipe in the JSON file says for which lid
and with which air it was computed.

Between the frequencies
-----------------------
A body's mode is a sum of patterns, phi_n = sum_q A_qn s_q, so on its modes the air's impedance is
A^T Z A (on_modes()). Over frequency it is smooth as long as the case is open, and a cubic spline
fills in the solver's steps. Where these are 10 Hz wide the spline is off by 2 % of Z in the middle
of a step and by 6 at worst (under the half open lid, from 300 to 600 Hz, where finer steps were
there to compare). A mode that dies away swings at a complex frequency (fold.py), off the real axis;
there the spline's cubics are continued, neighbors going over into each other (near()). A cubic is
the impedance's series cut off after the third power, so it is good for a tone that dies away slowly
and only a start for one that is gone at once. The fit in fold.py, which looks at real frequencies
alone, has the last word on those.

Shorter waves than the solver's
-------------------------------
The solver's patterns end where its elements are too coarse for more, at half-waves of some 9 cm (36
rad/m). A plate that stands for a whole board has no shorter ones below 1.6 kHz, where fold.py asks.
A board with ribs has: its panel can swing between two ribs. Air that is moved in such small cells
runs from one cell to the next. It is stirred only close to the board, over a depth of about
1 / kappa, 3 cm and less, and never comes to the rim, the lid or the floor. So an endless plate
does for it. There each pattern feels itself alone, and only the mass of that layer on both faces:

    Z_qq = i omega (a b / 4) 2 rho / sqrt(kappa_q^2 - k^2) ,        k = omega / c < kappa_q

    kappa_q    the pattern's wavenumber [rad/m] (sines())
    rho, c     the air's density and the speed of sound in it

a b / 4 is the integral of the pattern squared. Answers.and_shorter() adds such patterns. No matrix
is needed for them, so there can be thousands. (In the air around ADR-0010's concert grand the
solver's own shortest forty, from 33 to 36 rad/m, differ from this formula by 4 % in the median from
5 to 1200 Hz, and each by 12 at most.)

Under a shut lid the air has tones of its own, some of them narrower than the solver's steps. A
spline cannot hold those, and ADR-0008 uses the closed form of a box there. That comes with the
solver, and read() refuses the shut lid until then.
"""

from __future__ import annotations

import dataclasses
import json
import math
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import numpy as np
from scipy.interpolate import CubicSpline

from bdsmtools.fem import mode_table

OPEN_LIDS = ("open", "half", "off")  # long stick, short stick, no lid at all
# The short waves' closed form is used where sound has at most this part of their wavenumber.
SLOWER = 0.8


class AirError(ValueError):
    """The air's answers are not there, not usable, or not for this body."""


@dataclass(frozen=True)
class AirOnModes:
    """The impedance Z of the air on n modes of a body, at any frequency [1/s]: the modes have the
    modal mass 1 kg, so the force on a mode per velocity of a mode is a rate."""

    spline: CubicSpline  # over the frequency in Hz; values (n^2, real and imaginary part)
    count: int  # n

    @property
    def top_hz(self) -> float:
        """The highest frequency that the solver has worked out."""
        return float(self.spline.x[-1])

    def at(self, freq_hz: float) -> np.ndarray:
        """Z at a real frequency, (n, n) complex. Beyond the solver's last frequency its value
        there."""
        z = self.spline(min(freq_hz, self.top_hz))
        return (z[:, 0] + 1j * z[:, 1]).reshape(self.count, self.count)

    def near(self, freq_hz: complex) -> tuple[np.ndarray, np.ndarray]:
        """Z and its derivative over the frequency [1/s and 1/(s Hz)] at a complex frequency close
        to the real axis.

        Two cubics that meet at one of the solver's frequencies meet there on the axis only. Beside
        it they differ a little, and a tone right above such a place would lie to the left of it by
        the right cubic and to the right by the left one: it could not be found. So neighbors go
        over into each other: in the middle of its step a cubic counts alone, at the ends by half.
        (The derivative leaves out that the shares change too, which is of the size of the
        difference.)"""
        x = self.spline.x
        piece = int(np.clip(np.searchsorted(x, freq_hz.real) - 1, 0, len(x) - 2))
        from_middle = (freq_hz.real - x[piece]) / (x[piece + 1] - x[piece]) - 0.5
        neighbor = piece + (1 if from_middle > 0.0 else -1)
        share = min(abs(from_middle), 0.5) if 0 <= neighbor <= len(x) - 2 else 0.0
        z = dz = np.zeros(self.count**2, complex)
        for which, part in ((piece, 1.0 - share), (neighbor, share)):
            if part > 0.0:
                d = freq_hz - x[which]
                c = self.spline.c[:, which]  # the cubic's coefficients, the highest power first
                c = c[..., 0] + 1j * c[..., 1]
                z = z + part * (((c[0] * d + c[1]) * d + c[2]) * d + c[3])
                dz = dz + part * ((3.0 * c[0] * d + 2.0 * c[1]) * d + c[2])
        return z.reshape(self.count, self.count), dz.reshape(self.count, self.count)


@dataclass(frozen=True)
class Answers:
    """The impedance of the air for one state of the lid (overview)."""

    lid: str  # one of OPEN_LIDS
    freq_hz: np.ndarray  # (F), ascending
    half_waves: np.ndarray  # (Q, 2) int: i and j of every pattern
    sides_m: tuple[float, float]  # a and b
    resistance: np.ndarray  # (F, T) Re Z [kg/s], the upper triangle row by row
    reactance: np.ndarray  # (F, T) Im Z [kg/s]
    density_kg_m3: float  # of the air
    sound_speed_m_s: float
    about: dict[str, Any] = field(default_factory=dict)  # how it was computed, for the record
    sha256: str = ""  # of the file it came from; empty if it came from none

    def on_modes(self, amount: np.ndarray) -> AirOnModes:
        """The impedance on modes that are made of the patterns: amount[q, n] is A_qn, how much of
        pattern q mode n holds [1/sqrt(kg)]."""
        if amount.shape[0] != len(self.half_waves):
            raise AirError(
                f"{amount.shape[0]} patterns in the modes, {len(self.half_waves)} in the answers"
            )
        return AirOnModes(CubicSpline(self.freq_hz, self._on(amount), axis=0), amount.shape[1])

    def and_shorter(self, half_waves: np.ndarray) -> Answers:
        """The same answers, and those to all patterns of a list that are shorter than the solver's
        (overview). A pattern of the list as long as the solver's, but not among them, is left out.
        The frequencies end where sound is nearly as short as the longest of the new patterns."""
        kappa = sines(half_waves, self.sides_m)
        new = kappa > sines(self.half_waves, self.sides_m).max()
        if not new.any():
            return self
        fits = 2.0 * math.pi * self.freq_hz / self.sound_speed_m_s < SLOWER * kappa[new].min()
        both = np.vstack([self.half_waves, half_waves[new]])
        given = {f.name: getattr(self, f.name) for f in dataclasses.fields(Answers)}
        given |= {n: given[n][fits] for n in ("freq_hz", "resistance", "reactance")}
        return _AndShorter(**given | {"half_waves": both}, solved=len(self.half_waves))

    def _on(self, amount: np.ndarray) -> np.ndarray:
        """A^T Z A at every frequency: (F, n^2, real and imaginary part)."""
        count, n = amount.shape
        upper = np.triu_indices(count)
        out = np.empty((len(self.freq_hz), n * n, 2))
        whole = np.zeros((count, count))
        for part, packed in enumerate((self.resistance, self.reactance)):
            for f, row in enumerate(packed):
                # A^T Z A from one triangle: with the diagonal halved, Z is U + U^T, and so is the
                # product. The result is symmetric to the last bit.
                whole[upper] = row
                whole[np.diag_indices(count)] *= 0.5
                half = amount.T @ (whole @ amount)
                out[f, :, part] = (half + half.T).ravel()
        return out


@dataclass(frozen=True)
class _AndShorter(Answers):
    """Answers.and_shorter()'s: the first patterns are the solver's, the others an endless plate's.
    resistance and reactance are the solver's matrices alone."""

    solved: int = 0

    def _on(self, amount: np.ndarray) -> np.ndarray:
        """The solver's part, and the mass of the air that the short waves move."""
        out = super()._on(amount[: self.solved])
        short = amount[self.solved :]
        kappa = sines(self.half_waves[self.solved :], self.sides_m)
        quarter = 0.25 * self.sides_m[0] * self.sides_m[1]
        for f, freq_hz in enumerate(self.freq_hz):
            omega = 2.0 * math.pi * freq_hz
            depth = 1.0 / np.sqrt(kappa**2 - (omega / self.sound_speed_m_s) ** 2)
            mass = 2.0 * self.density_kg_m3 * quarter * depth
            # Halved and added to its transpose, so that it is symmetric to the last bit.
            half = 0.5 * omega * (short.T * mass) @ short
            out[f, :, 1] += (half + half.T).ravel()
        return out


# What each array of the file means: name, unit, meaning.
_MEANING = {
    "air.freq_hz": ("Hz", "the frequencies at which the air was solved"),
    "air.half_waves": ("1", "each pattern's half-waves along x and along y"),
    "air.sides_m": ("m", "the rectangle of the patterns, along x and along y"),
    "air.resistance": ("kg/s", "real part of the impedance, upper triangle row by row"),
    "air.reactance": ("kg/s", "imaginary part of the impedance, upper triangle row by row"),
}


def file_name(lid: str) -> str:
    """The name of a lid state's file in a folder of answers."""
    return f"air-{lid}.bdsmt"


def write(folder: Path, answers: Answers) -> Path:
    """Writes the answers into folder and returns the file's path. For the solver, and for tests."""
    arrays = {
        "air.freq_hz": np.asarray(answers.freq_hz, dtype=float),
        "air.half_waves": np.asarray(answers.half_waves, dtype=float),
        "air.sides_m": np.array(answers.sides_m, dtype=float),
        "air.resistance": np.asarray(answers.resistance, dtype=float),
        "air.reactance": np.asarray(answers.reactance, dtype=float),
    }
    recipe = {
        "lid": answers.lid,
        "density_kg_m3": answers.density_kg_m3,
        "sound_speed_m_s": answers.sound_speed_m_s,
        "about": answers.about,
    }
    path = folder / file_name(answers.lid)
    mode_table.write(path, mode_table.ModeTable(arrays, dict(_MEANING), recipe))
    return path


def read(folder: Path, lid: str = "open") -> Answers:
    """The answers for a state of the lid from a folder of them.

    Raises AirError if the file is not there, is broken, or holds what cannot be an impedance: it
    says which file it wants, because the files are not in the repository (bdsmtools.air)."""
    if lid not in OPEN_LIDS:
        raise AirError(f"lid {lid!r}: the air can be folded for {', '.join(OPEN_LIDS)} so far")
    path = folder / file_name(lid)
    if not path.exists():
        raise AirError(
            f"{path} is not there. It holds what the air answers to the board's motion with this "
            "lid. It is computed outside the repository for now (bdsmtools.air)"
        )
    try:
        table = mode_table.read(path)
        a = {name: table[name] for name in _MEANING}
        recipe = table.recipe
        out = Answers(
            lid=recipe["lid"],
            freq_hz=a["air.freq_hz"],
            half_waves=a["air.half_waves"].astype(int),
            sides_m=(float(a["air.sides_m"][0]), float(a["air.sides_m"][1])),
            resistance=a["air.resistance"],
            reactance=a["air.reactance"],
            density_kg_m3=recipe["density_kg_m3"],
            sound_speed_m_s=recipe["sound_speed_m_s"],
            about=recipe["about"],
            # read() has just found it to be the file's own.
            sha256=json.loads(path.with_suffix(".json").read_text())["sha256"],
        )
    except (mode_table.TableError, KeyError, OSError) as e:
        raise AirError(f"{path}: {e}") from e
    _check(path, lid, out)
    return out


def _check(path: Path, lid: str, a: Answers) -> None:
    """Raises AirError unless a can be the impedance of some air for that lid."""
    count = len(a.half_waves)
    triangle = (len(a.freq_hz), count * (count + 1) // 2)
    if a.lid != lid:
        raise AirError(f"{path}: it was computed for the lid {a.lid!r}")
    if a.resistance.shape != triangle or a.reactance.shape != triangle:
        raise AirError(f"{path}: its matrices do not have one triangle for {count} patterns")
    if len(a.freq_hz) < 4 or a.freq_hz[0] <= 0.0 or not (np.diff(a.freq_hz) > 0.0).all():
        raise AirError(f"{path}: a spline needs four frequencies or more, above zero, ascending")
    if not (np.isfinite(a.resistance).all() and np.isfinite(a.reactance).all()):
        raise AirError(f"{path}: a number in it is not finite")
    # Air never drives a board by itself: no pattern gets energy from it. (Checked pattern by
    # pattern. The solver's own error can make a mixture of them gain a little; fold() makes sure
    # that the modes it gives do not.)
    own = np.cumsum(np.r_[0, np.arange(count, 1, -1)])  # where the diagonal lies in the triangle
    if (a.resistance[:, own] < 0.0).any():
        raise AirError(f"{path}: a pattern gains energy from the air")


def sines(half_waves: np.ndarray, sides_m: tuple[float, float]) -> np.ndarray:
    """The wavenumber of each pattern [rad/m]: it is the sum of four plane waves, all of this
    wavenumber, that run in mirrored directions."""
    kx = half_waves[:, 0] * (math.pi / sides_m[0])
    ky = half_waves[:, 1] * (math.pi / sides_m[1])
    return np.hypot(kx, ky)
