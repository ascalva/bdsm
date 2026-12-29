# -- Tests / Mics piano: a made-up piano for the microphones, and a reader of their files ----------
# OBJECT:    a small board with two bridges and 48 strings, a live table's points for it, a made-up
#            sound around it; and a reader that takes the numbers of the microphones' files
#            out of their bytes by the words of make.py's and packing.py's overviews.
# INVARIANT: the reader uses none of the package's own code, so that a fault in how the package
#            writes cannot hide behind the same fault in how it reads.
# ENFORCED:  convention.
# SEE:       test_mics_patterns.py, test_mics_bands.py, test_mics_air.py and test_mics_files.py,
#            which use it.
"""What the tests of bdsmtools.mics share.

The board is a plate of 0.9 by 0.6 m that is held at its edges, whose modes are the sines
themselves, at c ((i / a)^2 + (j / b)^2). It has 300 modes up to 15.5 kHz, where the real one has
10,000, so everything takes seconds. Neighbors in pitch are mixed with each other, because a real
board's modes are no single sines either.

There is a second board with the same modes and an outline: OUTLINE cuts a corner off the first, and
what lies outside of it does not sound. No real board moves like that, but nothing in the package
asks whether it does.
"""

from __future__ import annotations

import math

import numpy as np
from scipy.interpolate import BSpline

from bdsmtools.air.fold import Face
from bdsmtools.mics.fields import Fields, Solution
from bdsmtools.mics.shapes import Shapes

SIDES = (0.9, 0.6)  # m
STIFF = 21.8  # Hz m^2: c above, so that 24 half-waves along the board make 15.5 kHz
MASS_KG = 3.0
# The second board's corners, counterclockwise [m]: a slanted front, and a side that bends inwards.
OUTLINE = np.array([(0.05, 0.0), (0.9, 0.0), (0.9, 0.2), (0.5, 0.35), (0.25, 0.6), (0.0, 0.6)])
SOUND_M_S = 343.0
FLOOR_M = -0.78
# What stands in the place of the full board's recipe.
RECIPE = {"generator": "a test 1", "board": {"plate": "made up"}, "air": {"generator": "a test 1"}}

# Each bridge as a line from one end to the other [m], and how many strings and points it has.
BRIDGES = (((0.55, 0.06), (0.75, 0.22), 18, 12), ((0.12, 0.52), (0.62, 0.24), 30, 22))


def sines(half_waves: np.ndarray, x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """(places, functions): sin(i pi x / a) sin(j pi y / b)."""
    i, j = half_waves.T
    return np.sin(np.outer(x, i * math.pi / SIDES[0])) * np.sin(np.outer(y, j * math.pi / SIDES[1]))


def _mixed(count: int, rng: np.random.Generator) -> np.ndarray:
    """An orthogonal matrix that turns each mode a little into its two neighbors."""
    out = np.eye(count)
    for start in (0, 1):
        for m in range(start, count - 1, 2):
            c, s = math.cos(t := rng.uniform(-0.6, 0.6)), math.sin(t)
            out[:, [m, m + 1]] = out[:, [m, m + 1]] @ np.array([[c, -s], [s, c]])
    return out


def strings_on(bridge: int) -> tuple[np.ndarray, np.ndarray]:
    """Where a bridge's strings end: x and y [m]."""
    (x0, y0), (x1, y1), count, _ = BRIDGES[bridge]
    along = np.linspace(0.0, 1.0, count) ** 1.1  # not evenly, as on a real one
    return x0 + (x1 - x0) * along, y0 + (y1 - y0) * along


def board(outline: bool = False, along: bool = False) -> Shapes:
    """The board's modes with their shapes, of 1 kg each; with OUTLINE or without, and with the
    motion of the strings' ends along the strings or without."""
    i, j = np.meshgrid(np.arange(1, 25), np.arange(1, 17), indexing="ij")
    half_waves = np.stack([i.ravel(), j.ravel()], axis=1)
    freq = STIFF * ((half_waves / np.array(SIDES)) ** 2).sum(axis=1)
    order = np.argsort(freq, kind="stable")
    order = order[freq[order] < 15500.0]
    freq, half_waves = freq[order], half_waves[order]
    amount = 2.0 / math.sqrt(MASS_KG) * _mixed(len(freq), np.random.default_rng(1))
    x, y = (np.concatenate(c) for c in zip(strings_on(0), strings_on(1), strict=True))
    up_and_down = sines(half_waves, x, y) @ amount
    # Across the strings and along them the top of a bridge moves as the board under it tips: by its
    # height, 2 cm.
    tip = 0.02 * (sines(half_waves, x, y + 1e-4) - sines(half_waves, x, y - 1e-4)) / 2e-4
    nod = 0.02 * (sines(half_waves, x + 1e-4, y) - sines(half_waves, x - 1e-4, y)) / 2e-4
    return Shapes(
        freq_hz=freq,
        decay_per_s=0.01 * 2.0 * math.pi * freq,
        strings=np.vstack([up_and_down, tip @ amount]),
        face=Face(half_waves, SIDES, amount.astype(np.float32)),
        air_density_kg_m3=1.204,
        about=dict(RECIPE),
        outline_m=OUTLINE if outline else None,
        along=nod @ amount if along else None,
    )


def live_table() -> dict[str, np.ndarray]:
    """The arrays of a live board's table that say where its points are and what a string reads of
    them: cubic splines along each bridge, four for each string (ADR-0012)."""
    points, weights, bridge, axis, arc = [], [], [], [], []
    first = 0
    for a in range(2):
        for b, (_, _, count, on_bridge) in enumerate(BRIDGES):
            along = np.linspace(0.0, 1.0, count) ** 1.1
            knots = np.concatenate([np.zeros(3), np.linspace(0.0, 1.0, on_bridge - 2), np.ones(3)])
            four = BSpline.design_matrix(np.minimum(along, 1.0 - 1e-12), knots, 3)
            points.append(first + four.indices.reshape(-1, 4))
            weights.append(four.data.reshape(-1, 4))
            bridge += [b] * on_bridge
            axis += [a] * on_bridge
            arc.append(np.linspace(0.0, 0.5, on_bridge))
            first += on_bridge
    return {
        "string.point": np.vstack(points).astype(np.uint8),
        "string.point_weight": np.vstack(weights),
        "point.bridge": np.array(bridge, dtype=np.uint8),
        "point.axis": np.array(axis, dtype=np.uint8),
        "point.arc_m": np.concatenate(arc),
    }


def sound_around(lid: str = "open", outline: bool = False) -> Fields:
    """A made-up sound around the piano: a few sources in two sets, some channels, random numbers;
    at every frequency that the grids ask for, around the board with OUTLINE or without."""
    rng = np.random.default_rng(2)
    complex_ = lambda *shape: rng.normal(size=shape) + 1j * rng.normal(size=shape)  # noqa: E731
    sets = []
    for count in (5, 7):
        place = rng.uniform([-0.1, -0.1, -0.1], [1.0, 0.7, 0.4], size=(count, 3))
        across = rng.normal(size=(count, 3))
        across /= np.linalg.norm(across, axis=1)[:, None]
        sets.append(np.hstack([place, across]))
    # The last function is one in which this board does not move: it has no 40 half-waves.
    known = np.array([(i, j) for i in range(1, 7) for j in range(1, 6)] + [(40, 1)])
    fine, wide = 6.25 * np.arange(1, 97), 12.5 * np.arange(49, 136 if outline else 172)
    high = 12.5 * np.arange(136, 376) if outline else []
    out = []
    for f in np.concatenate([fine, wide, high]):
        source, channels = sets[int(f > 1000.0)], 3 + int(f) // 160
        out.append(
            Solution(
                freq_hz=float(f),
                wave_per_m=2.0 * math.pi * f / SOUND_M_S,
                loss_per_m=0.1 * min(1.0, f / 300.0),
                source=source,
                strength=complex_(len(source), channels).astype(np.complex64),
                half_waves=known,
                channel=complex_(channels, len(known)).astype(np.complex64),
            )
        )
    about = {"made_by": "a test"}
    return Fields(lid, SIDES, FLOOR_M, out, about, outline_m=OUTLINE if outline else None)


# ==================================================================================================
# A reader of the files
# ==================================================================================================


def packed(raw: np.ndarray, kind: str, steps: np.ndarray, together: int, columns: int):
    """Groups of rows as they lie in the bytes: for each group, for each column, `together` real
    parts and then as many imaginary ones. steps: (groups) or (groups, columns)."""
    numbers = np.frombuffer(raw.tobytes(), dtype=kind)
    groups = len(numbers) // (2 * together * columns)
    out = np.zeros((groups * together, columns), complex)
    for g in range(groups):
        for c in range(columns):
            at = (g * columns + c) * 2 * together
            re, im = numbers[at : at + together], numbers[at + together : at + 2 * together]
            out[g * together : (g + 1) * together, c] = (re + 1j * im) * steps[g, c]
    return out


def of_third(a: dict[str, np.ndarray], group: str, third: str):
    """Reads a band's or a grid's arrays by the last part of their names. third: "", or "along_" for
    the patterns along the strings: what they have of their own, and the group's for all else."""
    return lambda what: a.get(f"{group}.{third}{what}", a.get(f"{group}.{what}"))


def band_answer(a: dict[str, np.ndarray], number: int, third: str = ""):
    """What a band says at each of its frequencies: (frequency [Hz], half-waves (N, 2), the answer
    (patterns, N), the power (N)). third: of_third()'s."""
    get = of_third(a, f"band{number}", third)
    patterns, count = int(get("patterns")[0]), int(get("frequencies")[0])
    at_function = at_byte = at_step = 0
    out = []
    for group, some in enumerate(get("functions").astype(int)):
        half_waves = get("function")[at_function : at_function + some].astype(int)
        at_function += some
        for i in range(16 * group, min(16 * group + 16, count)):
            step = get("step")[at_step : at_step + some]
            raw = get("answer")[at_byte : at_byte + 2 * patterns * some]
            answer = packed(raw, "i1", np.tile(step, (patterns // 16, 1)), 16, some)
            freq = (get("first")[0] + i) / get("window_s")[0]
            out.append((freq, half_waves, answer, get("power")[at_step : at_step + some]))
            at_step += some
            at_byte += 2 * patterns * some
    assert len(out) == count
    assert (at_function, at_byte, at_step) == tuple(
        len(get(what)) for what in ("function", "answer", "step")
    )
    return out


def grid_answer(a: dict[str, np.ndarray], number: int, third: str = ""):
    """What a grid says at each of its frequencies: a dictionary with freq, wave, share, source and
    the matrices strength (channels, sources), mode (stepped modes, channels) and rest (patterns,
    channels), without the zeros that fill the last blocks. A grid that steps no modes has no
    matrix of them in the file. third: of_third()'s."""
    get = of_third(a, f"air{number}", third)
    stepped = int(get("modes")[1])
    patterns = a["mode.along" if third else "mode.pattern"].shape[1]
    byte, step = dict.fromkeys(("strength", "rest") + (("mode",) if stepped else ()), 0), {}
    step |= byte
    out = []
    for f, n in enumerate(get("frequency")):
        source, channels = a[f"source{int(get('set')[f])}"], int(get("channels")[f])
        here = {"freq": n * get("step_hz")[0], "wave": get("wave")[f], "share": get("share")[f]}
        here["source"] = source
        here["mode"] = np.zeros((0, channels))
        sizes = {"strength": (channels, len(source)), "rest": (patterns, channels)}
        sizes |= {"mode": (stepped, channels)} if stepped else {}
        for what, (rows, columns) in sizes.items():
            blocks = -(-rows // 8)
            size = 4 * 8 * blocks * columns
            steps = get(f"{what}_step")[step[what] : step[what] + blocks]
            raw = get(what)[byte[what] : byte[what] + size]
            whole = packed(raw, "<i2", np.tile(steps[:, None], (1, columns)), 8, columns)
            assert not whole[rows:].any()
            here[what] = whole[:rows]
            byte[what] += size
            step[what] += blocks
        out.append(here)
    for what in byte:
        assert (byte[what], step[what]) == (len(get(what)), len(get(f"{what}_step")))
    return out


def response(a: dict[str, np.ndarray], freq_hz: float) -> np.ndarray:
    """The accelerations of the stepped modes for a unit force on each, by the file alone."""
    s = -a["mode.decay_per_s"] + 1j * a["mode.angular_per_s"]
    w = 2.0 * math.pi * freq_hz
    return -w * w / ((1j * w - s) * (1j * w - np.conj(s)))
