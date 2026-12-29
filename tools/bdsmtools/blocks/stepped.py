# -- Blocks / The stepped board: a whole board's modes as the engine steps them at one rate --------
# OBJECT:    the full soundboard at one sample rate: the step of every mode that the rate can carry,
#            its weights at the strings' places and at the microphones, and the matrix of the spring
#            that stands for everything above; and the same board with its highest modes made a part
#            of that spring, altogether or along the strings only.
# INVARIANT: `stepped_board` has the numbers of the core's FullBoard and ModalBank, to rounding; the
#            spring has no negative eigenvalue but by rounding, so nothing here can give energy;
#            whatever is made spring gives at rest what it gave before.
# ENFORCED:  test: tests/python/test_blocks.py (what bdsmcore.FullBoard says of the same table; the
#            poles, the level at resonance and the give at rest; what a board without its highest
#            modes does at the strings and at the microphones).
# SEE:       core/include/bdsm/assemblies/full_board.hpp (whose three steps this file repeats, and
#            why they are so), resonators/mode_design.hpp (a mode's step); courses.py and design.py
#            (which make the blocks from it).
"""The full board at one sample rate, as the engine has it when it goes sample by sample.

A whole board's table (`bdsmtools.fem.mode_table`) knows nothing of sample rates. The core's
FullBoard makes the engine's modes of it, and the tables of this package must describe those modes
and no others, since they take their place. So this file repeats what FullBoard does, in numpy.

One mode. With T the time of a sample and h = T / 2 the engine steps

    v+ = v - c_q (q + h v) - delta v + y0 f,        q+ = q + h (v + v+)

for a mode of place q and speed v under the force f, held over the sample. The three numbers are
chosen so that the mode swings at its frequency and dies away at its rate (`steps`). Its energy is
(m v^2 + k q^2) / 2 with the mass m and the stiffness k that belong to these numbers.

Rows. The strings stand on the bridges, each at its own place. A row is one string's end in one
direction: with S strings, row s is string s up and down and row S + s the same string across. If
asked for, row 2 S + s is the same string along itself, away from the hammers. The core's FullBoard
does not read these; they follow its rules like the others.

Weights for 1 kg. A mode of mass m that a row pushes with the weight w is the same thing as one of
1 kg with the weight w / sqrt(m). All weights here are for modes of 1 kg, which saves a mass in
every formula behind.

Levels. The trapezoidal rule answers too weakly at a mode's own resonance. The engine makes up for
it with a factor on each weight, or, above the strings' last partial, leaves the resonance as it is
and keeps the give at rest exact (full_board.hpp, step 2). `level` is that factor, so that
`weight / level` are the table's own weights for 1 kg.

The spring. The modes above 0.45 of the sample rate are not stepped; what they give under a slow
push is known from the table's compliance, less what the carried modes give. The engine has a mode
at 0.449 of the rate for each principal direction of it. All of them have one step, so that only
their sum matters: `spring` [m/N], a matrix over the rows.

Fewer modes. No string has a partial above 16 kHz, so a mode that swings higher is never met at its
resonance: it only gives way, as a spring does. Two of five of a grand's modes are of this kind.
`below` makes them part of the spring, with what they give at rest, and saves the work on them. Let
k be such a mode's stiffness, w(r) its weight in row r, both for 1 kg, and K the stiffness of the
spring's modes. The mode's place under a slow force f on row r is w(r) f / k. A mode of the spring
alone, of 1 kg and pushed by the same force, has the place f / K. So a microphone, which would have
heard the mode by the number a, hears it as

    sum over the rows r of  (a w(r) K / k) (what the mode of the spring in row r does),

two numbers for each row and microphone, one of the acceleration and one of the speed, whatever the
number of modes was (`row_acceleration`, `row_velocity`).

On the Steinway B's board, with 4,607 of 8,006 modes left, what is then wrong with the strings'
motion and with the sound at the microphones lies 93 dB under both at 1 kHz, and 48 dB at 8 kHz. If
the microphones did not hear these modes at all, it would be 43 dB and 24 dB.

Along the strings this can begin earlier. What pushes there is the strings' steel, which as a rod
has its partials between two still ends at multiples of 1 to 5 kHz in the lower half of the piano
and of more in the upper, and hardly any that matter above 9 kHz (ADR-0009). And the few points that
a table has for that direction could not follow the bridges' short waves higher up (design.py). So
`still_along` lets the modes from a frequency on stand still in these rows. They go on moving the
others as before. What they would give at rest along the strings joins the spring there, and the
microphones hear it by the rows; that they also tie this direction to the two others is left out.
The spring stays one that can only take: it gets the products w w' / k of some modes more.
"""

from __future__ import annotations

import dataclasses
import math
from dataclasses import dataclass

import numpy as np

from bdsmtools.fem.live_board import AXES
from bdsmtools.fem.mode_table import ModeTable

# full_board.hpp has these under the names given here behind.
MODES_END = 0.45  # of the sample rate: a mode at or above it is not stepped (kSpringAt lies below)
MODES_END_HZ = 21600.0  # and a table need not go farther than this (kModesEndHz)
STRINGS_END_HZ = 16000.0  # no string has a partial above it (kStringsEndHz)
SPRING_AT = 0.449  # where the spring's modes lie, as a part of the sample rate (kSpringAt)
SPRING_DECAY_PER_S = 3.0 * math.log(10.0) / 0.010  # they fall by 60 dB in 10 ms (kSpringT60S)
SPRING_LEAST = 1e-13  # a direction that gives less, beside the softest place, is rounding
MOST_STATIC_ERROR = 1.0  # a table whose modes give twice what it says at some place is refused


@dataclass(frozen=True)
class Steps:
    """The step of some modes, one entry each (the overview's formulas)."""

    c_q: np.ndarray  # [1/s]
    delta: np.ndarray  # what the losses take of the speed in a sample
    y0: np.ndarray  # the change of speed that a force of 1 N makes in a sample [m/(N s)]
    mass_kg: np.ndarray
    stiffness_n_m: np.ndarray

    @property
    def turn_per_s(self) -> np.ndarray:
        """Omega = sqrt(k / m): the energy of a mode of 1 kg is ((Omega q)^2 + v^2) / 2."""
        return np.sqrt(self.stiffness_n_m / self.mass_kg)

    def take(self, n: slice) -> Steps:
        """The same of some of the modes."""
        return Steps(self.c_q[n], self.delta[n], self.y0[n], self.mass_kg[n], self.stiffness_n_m[n])


def steps(
    freq_hz: np.ndarray,
    decay_per_s: np.ndarray,
    mass_kg: np.ndarray,
    rate_hz: float,
    exact_at_rest: np.ndarray,
) -> Steps:
    """The steps of modes that swing at freq_hz and fall as exp(-decay_per_s t):
    `design_resonant_mode` of mode_design.hpp.

    The poles of the step are put on r exp(+/- j theta), r = exp(-decay T), theta = 2 pi f T. Its
    determinant r^2 gives delta = 1 - r^2, its trace c_q = p / T with p = 1 + r^2 - 2 r cos(theta),
    written so that nothing cancels for a slow mode. A mode that is `exact_at_rest` keeps the
    stiffness that it has at rest; any other its mass."""
    T = 1.0 / rate_hz
    r = np.exp(-decay_per_s * T)
    p = np.expm1(-decay_per_s * T) ** 2 + 4.0 * r * np.sin(math.pi * freq_hz * T) ** 2
    delta = -np.expm1(-2.0 * decay_per_s * T)
    left = 2.0 - 0.5 * p - delta  # 2 m y0 / T
    turn2 = 2.0 * p / (T * T * left)  # Omega^2
    at_rest = mass_kg * ((2.0 * math.pi * freq_hz) ** 2 + decay_per_s**2)
    stiffness = np.where(exact_at_rest, at_rest, mass_kg * turn2)
    mass = np.where(exact_at_rest, at_rest / turn2, mass_kg)
    return Steps(p / T, delta, 0.5 * T * left / mass, mass, stiffness)


@dataclass(frozen=True)
class SteppedBoard:
    """The board of the overview. Carried modes: N; rows: two or three times the strings."""

    rate_hz: float
    freq_hz: np.ndarray  # (N,) at which each mode swings, its loss counted
    modes: Steps  # (N,)
    level: np.ndarray  # (N,) the engine's weights for 1 kg over the table's
    weight: np.ndarray  # (rows, N) for 1 kg, as the engine has them [kg^-1/2]
    hear_acceleration: np.ndarray  # (N,) a microphone's number for 1 kg over the table's [kg^-1/2]
    hear_velocity: np.ndarray  # (N,) the same for what it reads of the speed
    mic_acceleration: np.ndarray  # (microphones, N) for 1 kg, as the engine has them
    mic_velocity: np.ndarray  # (microphones, N)
    row_acceleration: np.ndarray  # (microphones, rows) by what they hear the spring's mode of 1 kg
    row_velocity: np.ndarray  # that a row pushes alone: 0 but for modes that were made spring
    spring_step: Steps  # (1,) the step that all modes of the spring have, for 1 kg
    spring: np.ndarray  # (rows, rows) what they give at rest [m/N]
    directions: int  # how many of them there are: the principal directions of `spring`
    refused: int  # the directions left out because they would give energy
    static_error: float  # how much too much the worst place gives because of them, as a share

    @property
    def spring_weights(self) -> np.ndarray:
        """The spring as a sum over modes of 1 kg: the products of their weights, w w'."""
        return self.spring * self.spring_step.turn_per_s[0] ** 2


def stepped_board(whole: ModeTable, rate_hz: float, axes: int = AXES) -> SteppedBoard:
    """The whole board's table at this sample rate (full_board.hpp, steps 1 to 3). axes: how many of
    the strings' directions it has rows for: up and down and across, or along them too.

    Raises ValueError for a table that does not go up as far as the rate asks for, for one without
    rows along the strings if they are asked for, and for one whose compliance cannot be that of its
    modes."""
    needed_hz = min(MODES_END * rate_hz, MODES_END_HZ)
    if whole["mode.complete_to_hz"][0] < needed_hz * (1.0 - 1e-12):
        raise ValueError(
            f"the table has every mode up to {whole['mode.complete_to_hz'][0]:g} Hz; "
            f"a board at {rate_hz:g} Hz needs them up to {needed_hz:g}"
        )
    rows = axes * len(whole["string.note"])
    if len(whole["port.weight"]) < rows:
        raise ValueError("the table says nothing of the board's motion along the strings")
    # 1. The modes, at the frequencies at which they swing.
    undamped = whole["mode.freq_hz"]
    n = slice(0, int(np.searchsorted(undamped, MODES_END * rate_hz)))
    decay, mass = whole["mode.decay_per_s"][n], whole["mode.mass_kg"][n]
    lost = decay / (2.0 * math.pi)
    freq = np.sqrt((undamped[n] - lost) * (undamped[n] + lost))
    # 2. Their levels: at resonance, or exact at rest.
    plain = whole["mode.role"][n] == 0
    at_resonance = plain & (freq <= STRINGS_END_HZ)
    modes = steps(freq, decay, mass, rate_hz, ~at_resonance)
    x = math.pi * freq / rate_hz
    g = np.sqrt(1.0 + 0.25 * modes.turn_per_s**2 / rate_hz**2)
    heavier = modes.mass_kg / mass
    port = np.where(at_resonance, g, 1.0)
    velocity = np.select([at_resonance, plain], [g, g * g * heavier], 1.0)
    acceleration = np.select([at_resonance, plain], [np.ones(len(x)), g * heavier], 0.0)
    acceleration = np.where(plain, acceleration * x / np.sin(x), 1.0)
    for_1_kg = 1.0 / np.sqrt(modes.mass_kg)
    weight = whole["port.weight"][:rows, n] * (port * for_1_kg)
    # 3. What the table gives at rest beyond these modes, without the directions that would give
    #    energy.
    give = whole["port.compliance"][:rows, :rows]
    held = weight / modes.turn_per_s
    values, vectors = np.linalg.eigh(give - held @ held.T)
    least = SPRING_LEAST * np.diag(give).max()
    kept, refused = values > least, values < -least
    error = -(vectors[:, refused] ** 2) @ values[refused] / np.diag(give)
    if error.max(initial=0.0) > MOST_STATIC_ERROR:
        raise ValueError("the table's port.compliance is not what its modes give at rest")
    one, silent = np.ones(1), np.zeros((len(whole["mic.acceleration"]), rows))
    return SteppedBoard(
        rate_hz=rate_hz,
        freq_hz=freq,
        modes=modes,
        level=port / np.sqrt(heavier),
        weight=weight,
        hear_acceleration=acceleration * for_1_kg,
        hear_velocity=velocity * for_1_kg,
        mic_acceleration=whole["mic.acceleration"][:, n] * (acceleration * for_1_kg),
        mic_velocity=whole["mic.velocity"][:, n] * (velocity * for_1_kg),
        row_acceleration=silent,
        row_velocity=silent,
        spring_step=steps(
            SPRING_AT * rate_hz * one, SPRING_DECAY_PER_S * one, one, rate_hz, np.array([False])
        ),
        spring=(vectors[:, kept] * values[kept]) @ vectors[:, kept].T,
        directions=int(kept.sum()),
        refused=int(refused.sum()),
        static_error=float(error.max(initial=0.0)),
    )


def below(s: SteppedBoard, top_hz: float) -> SteppedBoard:
    """The board whose modes from top_hz on are part of its spring (the overview, "Fewer modes"),
    or the board itself if it has none there."""
    # Two modes that nearly meet may stand in the other order once their losses are counted.
    count = int(np.searchsorted(np.maximum.accumulate(s.freq_hz), top_hz))
    if count == len(s.freq_hz):
        return s
    kept, cut = slice(0, count), slice(count, None)
    # What each of them gives at rest for 1 N on a row, (rows, cut modes), and all together.
    give = s.weight[:, cut] / s.modes.turn_per_s[cut] ** 2
    spring = s.spring + give @ s.weight[:, cut].T
    spring = 0.5 * (spring + spring.T)  # the two halves of a product round apart
    # The same beside what the spring's mode of 1 kg gives, for the microphones.
    beside = (give * s.spring_step.turn_per_s[0] ** 2).T
    return dataclasses.replace(
        s,
        freq_hz=s.freq_hz[kept],
        modes=s.modes.take(kept),
        level=s.level[kept],
        weight=s.weight[:, kept],
        hear_acceleration=s.hear_acceleration[kept],
        hear_velocity=s.hear_velocity[kept],
        mic_acceleration=s.mic_acceleration[:, kept],
        mic_velocity=s.mic_velocity[:, kept],
        row_acceleration=s.row_acceleration + s.mic_acceleration[:, cut] @ beside,
        row_velocity=s.row_velocity + s.mic_velocity[:, cut] @ beside,
        spring=spring,
        directions=_directions(spring),
    )


def _directions(spring: np.ndarray) -> int:
    """How many principal directions a spring has that are more than rounding."""
    least = SPRING_LEAST * np.diag(spring).max()
    return int((np.linalg.eigvalsh(spring) > least).sum())


def still_along(s: SteppedBoard, from_hz: float) -> SteppedBoard:
    """A board with rows along the strings, but its modes from from_hz on stand still there (the
    overview's last part)."""
    first = len(s.weight) // (AXES + 1) * AXES  # the first of these rows
    along = slice(first, None)
    cut = slice(int(np.searchsorted(np.maximum.accumulate(s.freq_hz), from_hz)), None)
    # What each of these modes gives there at rest for 1 N, (rows along, modes), and all together.
    give = s.weight[along, cut] / s.modes.turn_per_s[cut] ** 2
    more = give @ s.weight[along, cut].T
    weight, spring = s.weight.copy(), s.spring.copy()
    weight[along, cut] = 0.0
    spring[along, along] += 0.5 * (more + more.T)
    # And what the microphones hear of that.
    beside = (give * s.spring_step.turn_per_s[0] ** 2).T
    row_acceleration, row_velocity = s.row_acceleration.copy(), s.row_velocity.copy()
    row_acceleration[:, along] += s.mic_acceleration[:, cut] @ beside
    row_velocity[:, along] += s.mic_velocity[:, cut] @ beside
    return dataclasses.replace(
        s,
        weight=weight,
        row_acceleration=row_acceleration,
        row_velocity=row_velocity,
        spring=spring,
        directions=_directions(spring),
    )
