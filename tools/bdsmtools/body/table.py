# -- Body / Table: a computed soundboard as the engine reads it ------------------------------------
# OBJECT:    the mode table of a piano whose body is computed from its file of numbers: every mode
#            of the soundboard, how each moves the place where every string presses, how much these
#            places give at rest, what the modes send to the microphones; and the command for it.
# INVARIANT: the engine gets no energy from it (what a mode does to a string and the string to the
#            mode is one number); the modes are complete up to mode.complete_to_hz; equal recipes
#            give one file name, and a file that is there is not computed again.
# ENFORCED:  structural (port.weight serves both ways); runtime check (modes.py's count; in
#            _fold_the_air, that the spring below the modes stays); test:
#            tests/python/test_body_table.py.
# SEE:       pianos.py (the file of numbers); modes.py (the search); mode_table.py (the file);
#            board_table.py beside it (the same for the plate, and what the arrays mean);
#            ADR-0010 3.3, 4, 5 and appendix A.6, A.7; ADR-0008 (the air).
"""Computes a piano's soundboard from its file of numbers and writes the engine's table of it.

    uv run python -m bdsmtools.body.table DIR PIANO [--slices FOLDER]
                                          [--air FOLDER [--lid open|half|off]]
                                          [--cap-hz HZ] [--face] [--again]

DIR/board-<piano>-<kHz>k-<hash>.bdsmt is the table, and the .json beside it says what is in it and
what it was computed from. PIANO is a file in pianos/: grand_211, a board for the Steinway B, or
grand_274, a concert grand's. For the larger one, up to 21.6 kHz, it takes a night on a Mac, for the
smaller one two hours. With --slices the work can be broken off and taken up: every
hundred modes or so are kept in that folder when they are done. The same recipe gives the same
numbers each time, but not the same bits, because the solver's threads add up in any order. Who
means one certain table names its SHA-256, which the command prints.

From modes to a table
---------------------
**What is kept of a mode.** Its shape has several hundred thousand numbers. The engine needs six for
each string: how far the bridge moves where the string presses (pianos.py's four places and their
weights), in three directions, once with the mode's mass of 1 kg:

    vertical    away from the strings
    across      in the plane of the board, at a right angle to the strings, toward the highest key
    along       along the strings, away from the hammers

And the microphones and the air need the panel's motion up and down all over its face, on a grid of
one centimeter.

**How far the board gives at rest.** The modes end at 21.6 kHz, but what lies above them still gives
way a little under a slow push. The whole give follows from one more solution of the same equations,
C = W^T K^-1 W with the strings' places W. The engine takes away what the modes hold of it, and
carries the rest as a spring.

**The strings behind the bridge.** Every string goes on from the bridge to its hitch pin. The engine
does not have that part. As long as it is short against its own waves it is a spring, and a very
different one along itself and across. How long it is differs from key to key and is assumed here: a
third of the speaking length, 6 cm at least and 30 at most, and no more than there is room for, up
to 3 cm before the edge of the board's wood.

*Along itself* it is as stiff as its steel, k = E A / l, a million newtons per meter and more. Its
waves are fast in this direction, so that is right up to 4 kHz for the longest and 21 kHz for the
shortest, where a quarter of a wave fits in. These springs belong to the body itself and are in all
of its modes and in its give at rest (Piano.ties). They hold the top of the bridge, while the board
under it still moves up and down: the lowest modes rise by a tenth and more.

*Across* it is held by its tension only, k = T / l, some 170 times softer, and that holds the bridge
up and down and to the side. With the modes' motion P at the strings' places (one column for each
mode), a push there of -k P q leads to

    q'' + (diag(omega^2) + P^T diag(k) P) q = forces ,

a small problem whose eigenvalues and eigenvectors give the new modes as mixtures of the old. Only
the modes below 3 kHz are mixed: higher up the springs are far too soft to matter, and a string's
short end is no spring any more there, but has waves of its own.

The give at rest must follow the same rule, or it does not fit the modes. So the mixed modes' part
of it is taken out and put in again as it is with the springs:

    C + sum_n p'_n p'_n^T / omega'_n^2 - sum_n p_n p_n^T / omega_n^2 ,   n below 3 kHz

with p_n the motion at the rows in mode n, and a dash for the mixed ones. What the modes do not hold
of the give is then the bare board's, as if there were no springs. (Springs under everything that
moves would leave C - C (diag(1/k) + C)^-1 C. That is less by at most 0.6 % of a string's own give,
all of it from above 3 kHz. The modes there do not know of it: the engine would take their full part
away and be left, for some pushes, with a spring that gives less than nothing.)

**What the board loses.** Wood, glue and rim together take 2.5% of a mode's energy in each radian,
at every frequency: that is the loss that agrees with measurements on a real board (ADR-0010 3.3).
The part of its energy that is in the strings' springs loses nothing.
What a mode loses as sound comes on top, and with --air it does.

**The air** makes the low modes slower and takes energy from them (bdsmtools.air.fold). FOLDER holds
what the air answers to a board of this outline. The modes below 1 kHz become modes of board and air
together; the higher ones get a little heavier and lose what they send out. Between its ribs a board
has shorter waves than the air's solver knows; for them the air is an endless plate's (answers.py).

**The microphones.** The engine's own two stand 2.5 m over the middle of the board. What a mode
sends there is the sum over its face, each square centimeter as a small source in an endless wall
(Rayleigh's integral). ADR-0007's microphones, which hear rim, lid and floor as well, bring filters
of their own. What these are made from is the motion of the face itself, and with --face it is
written beside the table, in NumPy's format:

    places_m   (points, 2)    X along the strings, Y across them, from a corner of the rectangle
                              around the board
    sides_m    (2)            that rectangle's sides
    area_m2                   what each point stands for
    down       (points, N)    each mode's motion there, away from the strings, as the air feels it
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import math
import sys
import time
from collections.abc import Callable
from contextlib import AbstractContextManager, nullcontext
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.air import answers, fold
from bdsmtools.body.modes import all_modes
from bdsmtools.body.pianos import Piano
from bdsmtools.body.soundboard import Soundboard
from bdsmtools.body.stack import W
from bdsmtools.fem import mode_table
from bdsmtools.fem.board_standin import (
    AIR_DENSITY_KG_M3,
    DEFAULT_MICS,
    LOWEST_NOTE,
    SOUND_SPEED_M_S,
    MicSpec,
)
from bdsmtools.fem.board_table import AirAnswers, AirSpec, spring_below

GENERATOR = "bdsmtools.body.table 3"  # raise the number when the same recipe gives other numbers

GRID_M = 0.01  # of the places at which the panel's motion is kept
SHORTEST_RAD_M = 160.0  # the air sees that motion in waves down to these: 2 cm from node to node
AT_ONCE = 32  # solutions for the give at rest


# ==================================================================================================
# The recipe
# ==================================================================================================


@dataclass(frozen=True)
class MeshSpec:
    """How finely a board is cut into triangles."""

    along_m: float  # the size of the triangles, along the grain and across it
    across_m: float
    degree: int  # of the polynomials


# ADR-0010 4: its modes are 0.3 to 0.4% high at 21.6 kHz, and far less below. It serves for all of
# them. A coarser one for the modes below 10 kHz would save half an hour of the concert grand's five
# hours and leave a seam: it has them 0.7% too high there, so that just below the place where the
# two meet nearly twice as many modes stand in a hundred hertz as elsewhere.
MESH = MeshSpec(0.034, 0.024, 6)


@dataclass(frozen=True)
class BodyTableSpec:
    """The recipe of a table: the piano's own numbers, and how the table is made of them."""

    piano: dict[str, Any]  # what its file says
    mesh: MeshSpec = MESH
    up_to_hz: float = 21600.0  # every mode below this
    loss: float = 0.025  # of wood, glue and rim together, at every frequency
    behind: float = 1.0 / 3.0  # length of a string behind the bridge, in parts of the speaking one
    behind_m: tuple[float, float] = (0.06, 0.30)  # but no shorter and no longer than this
    pins_in_m: float = 0.03  # and its hitch pin at least so far inside the edge of the wood
    steel_pa: float = 202.0e9  # Young's modulus of the strings, the engine's
    springs_to_hz: float = 3000.0  # the modes up to here are mixed by the springs behind the bridge
    mics: tuple[MicSpec, ...] = DEFAULT_MICS
    air_density_kg_m3: float = AIR_DENSITY_KG_M3
    sound_speed_m_s: float = SOUND_SPEED_M_S
    air: AirSpec | None = None  # None: the board in empty space

    def recipe(self) -> dict[str, Any]:
        """Every value above, and those inside, as JSON can hold them."""
        return {"generator": GENERATOR, **dataclasses.asdict(self)}

    def file_name(self) -> str:
        """The table's name: what it is, for people, and the start of its recipe's hash."""
        air = "" if self.air is None else f"-air-{self.air.lid}"
        name = f"{self.piano['name']}{air}-{self.up_to_hz / 1000.0:g}k"
        return f"board-{name}-{mode_table.recipe_hash(self.recipe())[:12]}.bdsmt"


# ==================================================================================================
# What is asked of a shape
# ==================================================================================================


def grid(outline_m: np.ndarray, step_m: float = GRID_M) -> np.ndarray:
    """The centers of all squares of this size whose centers lie inside a closed polygon."""
    low, high = outline_m.min(axis=0), outline_m.max(axis=0)
    x, y = (np.arange(a + 0.5 * step_m, b, step_m) for a, b in zip(low, high, strict=True))
    points = np.stack(np.meshgrid(x, y, indexing="ij"), axis=-1).reshape(-1, 2)
    inside = np.zeros(len(points), bool)
    # A ray to the right crosses the polygon's lines an odd number of times.
    for (x0, y0), (x1, y1) in zip(outline_m, np.roll(outline_m, -1, axis=0), strict=True):
        if y0 != y1:
            crosses = (y0 > points[:, 1]) != (y1 > points[:, 1])
            at = x0 + (points[:, 1] - y0) * (x1 - x0) / (y1 - y0)
            inside ^= crosses & (points[:, 0] < at)
    return points[inside]


@dataclass(frozen=True)
class Asked:
    """What is asked of every shape: the motion under the strings and of the face."""

    board: Soundboard
    unknowns: np.ndarray  # (3 strings, n): the shape's numbers that each string's row reads
    weights: np.ndarray  # (3 strings, n): how much of each; vertical rows, across, along
    face: np.ndarray  # (points, 2)

    @property
    def name(self) -> str:
        """The same for the same questions, and only then: finished slices hold their answers."""
        together = hashlib.sha256(b"rows, face, ties")
        for part in (self.unknowns, self.weights, self.face):
            together.update(part.tobytes())
        return together.hexdigest()[:16]

    @classmethod
    def of(cls, piano: Piano, board: Soundboard, face: np.ndarray) -> Asked:
        """For one of the piano's boards, on whatever mesh."""
        feet, share = piano.feet()
        feet = board.onto_the_bridges(feet, piano.strings()[0])
        count, points = feet.shape[:2]
        along, across = piano.along_the_strings()
        # Of each foot the rows for the board's own three directions, then their mixtures.
        rows = [board.top_rows(feet.reshape(-1, 2), direction) for direction in range(3)]
        unknowns = np.hstack([u for u, _ in rows])
        wide = [w.shape[1] for _, w in rows]
        mixtures = ((0.0, 0.0, 1.0), (*across, 0.0), (*along, 0.0))
        out = []
        for mixture in mixtures:
            weights = np.hstack([part * w for part, (_, w) in zip(mixture, rows, strict=True)])
            weights = weights.reshape(count, points, sum(wide)) * share[None, :, None]
            out.append(weights.reshape(count, -1))
        unknowns = unknowns.reshape(count, -1)
        return cls(board, np.vstack([unknowns] * 3), np.vstack(out), face)

    def _under_the_strings(self, shapes: np.ndarray) -> np.ndarray:
        """How far some shapes (k, unknowns) move each row's place, (k, rows)."""
        pairs = zip(self.unknowns, self.weights, strict=True)
        return np.stack([shapes[:, u] @ w for u, w in pairs], axis=1)

    def keep(self, shapes: np.ndarray) -> dict[str, np.ndarray]:
        """Of some modes the strings' rows, the face, and what the ties hold of lambda, a row for
        each mode (modes.py's Keep)."""
        model = self.board.model
        return {
            "rows": self._under_the_strings(shapes),
            "face": model.sample(shapes, self.face, W).astype(np.float32),
            "ties": model.spring_energy(shapes),
        }

    def give_at_rest(self) -> np.ndarray:
        """How far each row's place moves if a row is pushed with 1 N [m/N]: W^T K^-1 W."""
        model, count = self.board.model, len(self.unknowns)
        model.shift_to(0.0)
        out = []
        for k in range(0, count, AT_ONCE):
            some = slice(k, k + AT_ONCE)
            pushes = np.zeros((len(self.unknowns[some]), model.count))
            for push, u, w in zip(pushes, self.unknowns[some], self.weights[some], strict=True):
                np.add.at(push, u, w)
            out.append(self._under_the_strings(model.solve(pushes)))
        whole = np.concatenate(out)
        return 0.5 * (whole + whole.T)


def _on_the_rectangle(piano: Piano, places_m: np.ndarray) -> np.ndarray:
    """Places in the board's axes, as the air and the engine have them: X along the strings, Y
    across them, from a corner of the rectangle around the board."""
    turned = np.array(piano.along_the_strings()).T
    return places_m @ turned - (piano.panel(held=False).outline_m @ turned).min(axis=0)


def _sides_m(piano: Piano) -> np.ndarray:
    """That rectangle's sides, along the strings and across them."""
    return _on_the_rectangle(piano, piano.panel(held=False).outline_m).max(axis=0)


# ==================================================================================================
# From the bare board to the table
# ==================================================================================================


@dataclass
class _Board:
    """The board's modes on their way into the table, each with the mass 1 kg."""

    freq_hz: np.ndarray  # (N)
    decay_per_s: np.ndarray  # (N)
    rows: np.ndarray  # (3 strings, N)
    face: np.ndarray  # (points, N), in single precision: it is large, and only heard
    compliance: np.ndarray  # (3 strings, 3 strings) [m/N]


def hold(board: _Board, spring_n_m: np.ndarray, to_hz: float) -> None:
    """Puts springs under the first rows of a board, as many as there are springs: the strings'
    parts behind the bridge (overview). The modes up to to_hz are mixed, and the give at rest
    changes by what they hold of it."""
    held, count = len(spring_n_m), int(np.searchsorted(board.freq_hz, to_hz))
    omega = 2.0 * math.pi * board.freq_hz[:count]
    motion = board.rows[:held, :count]
    values, mixture = np.linalg.eigh(np.diag(omega**2) + (motion.T * spring_n_m) @ motion)
    before = board.rows[:, :count] / omega
    board.freq_hz[:count] = np.sqrt(values) / (2.0 * math.pi)
    board.rows[:, :count] = board.rows[:, :count] @ mixture
    after = board.rows[:, :count] / np.sqrt(values)
    c = board.compliance + after @ after.T - before @ before.T
    board.compliance = 0.5 * (c + c.T)
    board.face[:, :count] = board.face[:, :count] @ mixture
    board.decay_per_s[:count] = (mixture**2).T @ board.decay_per_s[:count]
    # The highest of the mixed modes may have passed the lowest of the others.
    order = np.argsort(board.freq_hz, kind="stable")
    board.freq_hz, board.decay_per_s = board.freq_hz[order], board.decay_per_s[order]
    board.rows, board.face = board.rows[:, order], board.face[:, order]


@dataclass(frozen=True)
class Motion:
    """How the modes of a table move the panel, for microphones (overview)."""

    places_m: np.ndarray  # (points, 2), on the rectangle around the board
    sides_m: np.ndarray  # (2)
    area_m2: float
    down: np.ndarray  # (points, N)


def heard(
    freq_hz: np.ndarray,
    motion: Motion,
    mics: tuple[MicSpec, ...],
    air_density_kg_m3: float,
    sound_speed_m_s: float,
) -> tuple[np.ndarray, np.ndarray]:
    """What the modes send to the microphones, by Rayleigh's integral over the face: the weights on
    their accelerations [Pa s^2/m] and velocities [Pa s/m], (mics, N) each. The sound's way from the
    middle of the board is left out of both. A mode that moves down, away from the microphones,
    lowers the pressure."""
    omega = 2.0 * math.pi * freq_hz
    pressure = np.zeros((len(mics), len(freq_hz)), complex)
    for m, mic in enumerate(mics):
        x, y = (motion.places_m - 0.5 * motion.sides_m - [mic.dx_m, mic.dy_m]).T
        way = np.sqrt(x**2 + y**2 + mic.z_m**2)
        straight = math.sqrt(mic.dx_m**2 + mic.dy_m**2 + mic.z_m**2)
        for k in range(0, len(freq_hz), 256):
            some = slice(k, k + 256)
            late = np.exp(-1j * np.outer(way - straight, omega[some]) / sound_speed_m_s)
            pressure[m, some] = (motion.down[:, some] / way[:, None] * late).sum(axis=0)
    pressure *= -air_density_kg_m3 * motion.area_m2 / (2.0 * math.pi)
    return pressure.real, -omega * pressure.imag


def make_table(
    spec: BodyTableSpec,
    say: Callable[[str], None] = lambda _: None,
    air: AirAnswers | None = None,
    slices: Path | None = None,
    around: Callable[[], AbstractContextManager[object]] = nullcontext,
) -> tuple[mode_table.ModeTable, Motion]:
    """Computes the board of spec and puts its table together. say gets a line before each part and
    about each slice of modes. air: the answers that spec.air names; needed if it names any. slices,
    around: modes.py's folder for finished slices, and what surrounds the work on each.

    Raises answers.AirError when the air's answers are not those of the recipe, or not for this
    board, and fold.FoldError when the modes with air do not come out right."""
    named = None if spec.air is None else (spec.air.answers_sha256, spec.air.open_sha256)
    given = None if air is None else (air.lid.sha256, air.in_the_open.sha256)
    if named != given:
        raise answers.AirError("the air's answers are not the ones that the recipe names")
    piano = Piano(spec.piano)
    face = grid(piano.panel().outline_m)
    length_m, tension_n = piano.pulls()
    room_m = piano.room_m() - spec.pins_in_m
    behind_m = np.clip(np.minimum(spec.behind * length_m, room_m), *spec.behind_m)
    board = piano.soundboard(
        spec.mesh.along_m,
        spec.mesh.across_m,
        spec.mesh.degree,
        ties=piano.ties(behind_m, spec.steel_pa),
    )
    asked = Asked.of(piano, board, face)
    say(f"{board.model.count} unknowns, modes up to {spec.up_to_hz:.0f} Hz")
    folder = None if slices is None else slices / asked.name
    freq_hz, kept = all_modes(
        board.model, spec.up_to_hz, asked.keep, folder=folder, around=around, tell=say
    )
    say(f"{len(freq_hz)} modes; the give at rest at {len(asked.unknowns)} rows")
    with around():
        compliance = asked.give_at_rest()

    in_the_wood = 1.0 - kept["ties"] / (2.0 * math.pi * freq_hz) ** 2
    decay_per_s = math.pi * spec.loss * freq_hz * in_the_wood
    state = _Board(freq_hz, decay_per_s, kept["rows"].T, kept["face"].T, compliance)
    del kept
    say(f"the strings' tension behind the bridge; the lowest mode without it {freq_hz[0]:.1f} Hz")
    springs = tension_n / behind_m
    hold(state, np.concatenate([springs, springs]), spec.springs_to_hz)
    say(f"with them {state.freq_hz[0]:.1f} Hz")
    places_m = _on_the_rectangle(piano, face)
    if air is not None:
        say("folding the air into the modes")
        _fold_the_air(state, spec, air, _sides_m(piano), places_m, say)
    say(f"{len(state.freq_hz)} modes; the microphones")
    motion = Motion(places_m, _sides_m(piano), GRID_M**2, state.face)
    return _table(spec, piano, state, motion), motion


def _fold_the_air(
    state: _Board,
    spec: BodyTableSpec,
    air: AirAnswers,
    sides_m: np.ndarray,
    places_m: np.ndarray,
    say: Callable[[str], None],
) -> None:
    """The modes of the board and its air in the place of the board's own (overview, "The air")."""
    if np.abs(air.lid.sides_m - sides_m).max() > 1.0e-3:
        raise answers.AirError(f"the air was solved for a board of {air.lid.sides_m} m")
    every = patterns(air.lid.sides_m, SHORTEST_RAD_M)
    lid = air.lid.and_shorter(every)
    in_the_open = lid if air.in_the_open is air.lid else air.in_the_open.and_shorter(every)
    body = fold.Body(
        state.freq_hz,
        state.decay_per_s,
        on_patterns(every, air.lid.sides_m, places_m, state.face),
        state.rows,
    )
    before = spring_below(state.compliance, state.rows, state.freq_hz)
    folded = fold.fold(
        body, lid, spec.air.folding, in_the_open=in_the_open, say=lambda line: say(f"    {line}")
    )
    # The give first: it needs the rows of the bare modes.
    state.compliance = folded.compliance(state.compliance, state.rows)
    state.rows = folded.rows(state.rows)
    parts = np.array_split(state.face, max(len(state.face) // 1000, 1))  # not all in full precision
    state.face = np.concatenate([folded.heard(part).astype(np.float32) for part in parts])
    state.freq_hz, state.decay_per_s = folded.freq_hz, folded.decay_per_s
    # The engine will find the spring of the board without its air, or there is no table.
    change = np.abs(spring_below(state.compliance, state.rows, state.freq_hz) - before).max()
    if not change < 1e-9 * np.abs(before).max():
        raise fold.FoldError(f"the spring below the modes has changed by {change:.1e} m/N")


def patterns(sides_m: tuple[float, float], up_to_rad_m: float) -> np.ndarray:
    """All patterns of the air on a rectangle up to some wavenumber, the longest first."""
    most = [int(up_to_rad_m * side / math.pi) for side in sides_m]
    pairs = np.array([(i, j) for i in range(1, most[0] + 1) for j in range(1, most[1] + 1)])
    kappa = answers.sines(pairs, sides_m)
    order = np.argsort(kappa, kind="stable")
    return pairs[order][kappa[order] < up_to_rad_m]


def on_patterns(
    half_waves: np.ndarray, sides_m: tuple[float, float], places_m: np.ndarray, motion: np.ndarray
) -> fold.Face:
    """The motion of the face as a sum of the air's patterns: what fold.Face.sampled() does, but in
    parts and in single precision, for patterns and modes by the thousand."""
    (x, y), (a, b) = places_m.T, sides_m
    scale = np.float32(GRID_M**2 * 4.0 / (a * b))
    amount = np.empty((len(half_waves), motion.shape[1]), np.float32)
    for k in range(0, len(half_waves), 512):
        i, j = half_waves[k : k + 512].T
        waves = np.sin(np.outer(x, i * math.pi / a)) * np.sin(np.outer(y, j * math.pi / b))
        amount[k : k + 512] = scale * (waves.astype(np.float32).T @ motion)
    return fold.Face(half_waves, sides_m, amount)


def _table(
    spec: BodyTableSpec, piano: Piano, state: _Board, motion: Motion
) -> mode_table.ModeTable:
    """The table's arrays, with what each of them means."""
    key, unison = piano.strings()
    treble = key >= spec.piano["strings"]["first_treble_key"]
    pins = _on_the_rectangle(piano, piano.feet()[0][:, 0])
    arc = np.zeros(len(key))
    for bridge in (~treble, treble):
        steps = np.linalg.norm(np.diff(pins[bridge], axis=0), axis=1)
        arc[bridge] = np.concatenate([[0.0], np.cumsum(steps)])
    accel, vel = heard(
        state.freq_hz,
        motion,
        spec.mics,
        spec.air_density_kg_m3,
        spec.sound_speed_m_s,
    )
    mics = np.array([[m.dx_m, m.dy_m, m.z_m] for m in spec.mics])
    count = len(state.freq_hz)
    arrays = {
        "mode.complete_to_hz": np.array([spec.up_to_hz]),
        "mode.freq_hz": state.freq_hz,
        "mode.decay_per_s": state.decay_per_s,
        "mode.mass_kg": np.ones(count),
        "mode.role": np.zeros(count, dtype=np.uint8),
        "string.note": (LOWEST_NOTE + key).astype(np.uint8),
        "string.unison": unison.astype(np.uint8),
        "string.bridge": treble.astype(np.uint8),
        "string.arc_m": arc,
        "string.place_m": pins,
        "port.weight": state.rows,
        "port.compliance": state.compliance,
        "mic.place_m": mics,
        "mic.distance_m": np.sqrt((mics**2).sum(axis=1)),
        "mic.acceleration": accel,
        "mic.velocity": vel,
    }
    return mode_table.ModeTable(arrays=arrays, meaning=dict(_MEANING), recipe=spec.recipe())


# What each array of the table means: name, unit, meaning.
_MEANING = {
    "mode.complete_to_hz": ("Hz", "one number: every mode below it is in the table"),
    "mode.freq_hz": ("Hz", "a mode's frequency without its loss, ascending"),
    "mode.decay_per_s": ("1/s", "sigma: the mode dies away as exp(-sigma t)"),
    "mode.mass_kg": ("kg", "modal mass; the weights below belong to it"),
    "mode.role": ("1", "0: its level is exact at resonance, above 16 kHz at rest; 1: at rest"),
    "string.note": ("MIDI", "the key of each string, from A0 = 21"),
    "string.unison": ("1", "which of its key's strings it is, 0 nearest the bass"),
    "string.bridge": ("1", "0 the bass bridge, 1 the treble bridge"),
    "string.arc_m": ("m", "how far along its bridge its front pin stands, from the first string's"),
    "string.place_m": ("m", "where it first presses: x along the strings, y toward C8"),
    "port.weight": ("1", "motion of a string's place per mode's coordinate: down, across, along"),
    "port.compliance": ("m/N", "how far a row's place moves at rest when a row is pushed with 1 N"),
    "mic.place_m": ("m", "each microphone: x, y from the board's centre, z along its normal"),
    "mic.distance_m": ("m", "its distance from the centre: divided by the speed of sound, a delay"),
    "mic.acceleration": ("Pa s^2/m", "pressure per acceleration of the mode's coordinate"),
    "mic.velocity": ("Pa s/m", "pressure per velocity of the mode's coordinate"),
}


# ==================================================================================================
# The command
# ==================================================================================================


def main(argv: list[str] | None = None) -> int:
    """The command of the overview; returns the process's exit code."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dir", type=Path, help="where the table goes")
    ap.add_argument("piano", help="a file in bdsmtools/body/pianos, such as grand_274")
    ap.add_argument("--slices", type=Path, help="finished slices of modes are kept here")
    ap.add_argument("--air", type=Path, metavar="FOLDER", help="with the air: its answers are here")
    ap.add_argument("--lid", choices=answers.OPEN_LIDS, help="the lid's state (default: open)")
    ap.add_argument(
        "--cap-hz",
        type=float,
        default=BodyTableSpec.up_to_hz,
        help="the modes go up to here (lower: sooner done, to try things out)",
    )
    ap.add_argument("--face", action="store_true", help="the panel's motion too, for microphones")
    ap.add_argument("--again", action="store_true", help="compute it even if it is there")
    a = ap.parse_args(argv)
    if a.lid is not None and a.air is None:
        ap.error("--lid needs --air: without its air the board knows no lid")
    try:
        air = None if a.air is None else AirAnswers.read(a.air, a.lid or "open")
        spec = BodyTableSpec(Piano.read(a.piano).numbers, MESH, a.cap_hz)
    except (answers.AirError, FileNotFoundError) as e:
        print(e, file=sys.stderr)
        return 1
    if air is not None:
        # The wood's loss is known by itself, and ribs keep a real board's waves slow: nothing of
        # what the plate's fold corrects is needed.
        folding = fold.FoldSpec(loss_has_air=False)
        named = dataclasses.replace(air.spec(), folding=folding)
        spec = dataclasses.replace(spec, air=named)
    path = a.dir / spec.file_name()
    if path.exists() and path.with_suffix(".json").exists() and not a.again:
        print(f"{path} is there already")
        return 0
    start = time.monotonic()

    def say(line: str) -> None:
        """A line with the time since the start."""
        print(f"{time.monotonic() - start:7.0f} s  {line}", flush=True)

    try:
        table, motion = make_table(spec, say, air, a.slices)
    except (answers.AirError, fold.FoldError) as e:
        print(e, file=sys.stderr)
        return 1
    digest = mode_table.write(path, table)
    size = path.stat().st_size / 1e6
    say(f"wrote {path}: {len(table['mode.freq_hz'])} modes, {size:.1f} MB, sha256 {digest[:12]}")
    if a.face:
        beside = path.with_name(f"{path.stem}-face.npz")
        np.savez(beside, **{f.name: getattr(motion, f.name) for f in dataclasses.fields(motion)})
        say(f"wrote {beside}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
