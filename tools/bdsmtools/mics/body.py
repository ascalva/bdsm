# -- Mics / Body: the modes of a computed soundboard, with their shapes, for the microphones -------
# OBJECT:    the adapter from the two files that bdsmtools.body.table writes of a board (its mode
#            table, and the motion of its panel) to the shapes from which the microphones' files are
#            made.
# INVARIANT: at the panel's own points the sum of the sines is the panel's motion, as far as waves
#            of SHORTEST_RAD_M and longer hold it. Modes, losses and strings are the table's, bit
#            for bit and in its order. Files that do not belong together are refused with a
#            sentence that says why.
# ENFORCED:  test: tests/python/test_mics_body.py.
# SEE:       shapes.py (what is made here); body/table.py (who writes the two files, with --face);
#            body/pianos.py (the piano's numbers, and the outline in them); ADR-0010 (the board);
#            ADR-0007 13 (what the sines leave out of its sound).
"""From a computed soundboard to its shapes.

The engine's first piano has a flat plate for a soundboard, whose modes are found as sums of sines.
The microphones read them as they are (shapes.py). The board of ADR-0010 is computed from its real
form instead: a panel with a bent side, ribs, bridges, wood with a grain. What its tool leaves is

    <table>.bdsmt      the mode table: frequencies, losses, and how each mode moves the strings
    <table>-face.npz   how each mode moves the panel, at points a centimeter apart

So the panel's motion has to be written as sines first. The functions are those of the rectangle
around the board,

    sin(i pi x / a) sin(j pi y / b)        for all waves of SHORTEST_RAD_M and longer

and outside the outline the motion is zero. On a grid of points at equal distances such functions
are as good as orthogonal to each other, so each amount is one sum over the points p:

    X_nm = 4 / (a b) sum_p (area of a point) sin(i_n pi x_p / a) sin(j_n pi y_p / b) w_m(x_p, y_p)

How much the sines miss. The panel is held along its edge, so its motion goes to zero there and the
sum has no jump to draw. Of a mode's motion it misses 41 dB below the whole at 3 kHz, 33 dB at 7 kHz
and 20 dB at 11 kHz, in the median of the modes. What is missing there are waves far shorter than
the air's at that pitch, which bring next to nothing to a microphone.

The strings' ends. The table says of each end how far a mode moves it in three directions: all
strings up and down, then all across, then all along the strings, away from the hammers. The first
two are what every live board has; the third comes by itself (Shapes.along), for the boards on which
the strings pull along themselves as well. A table without it is taken as it is.

For 8,016 modes and 11,826 points this takes about half a minute and 2 GB.
"""

from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path

import numpy as np

from bdsmtools.body.pianos import Piano
from bdsmtools.body.table import GRID_M, on_patterns, patterns
from bdsmtools.fem import mode_table
from bdsmtools.mics.outline import area_m2
from bdsmtools.mics.shapes import MicsError, Shapes, check

SHORTEST_RAD_M = 280.0  # the shortest waves of the functions: 22 mm

_FACE = ("places_m", "sides_m", "area_m2", "down")  # the arrays of <table>-face.npz


def outline_of(piano: Piano) -> np.ndarray:
    """(C, 2): the corners of a piano's board in the microphones' frame, counterclockwise: x along
    the strings from the keyboard's end, y across them from the bass side, from the corner of the
    rectangle around it."""
    turned = piano.panel(held=False).outline_m @ np.array(piano.along_the_strings()).T
    corner = turned - turned.min(axis=0)
    return corner if area_m2(corner) > 0.0 else corner[::-1]


def _one_sha256(table: Path, face: Path) -> str:
    """One checksum for both files. The table's own stands in the JSON file beside it."""
    of_table = json.loads(table.with_suffix(".json").read_text())["sha256"]
    with face.open("rb") as file:
        of_face = hashlib.file_digest(file, "sha256").hexdigest()
    return hashlib.sha256(f"{of_table} {of_face}".encode()).hexdigest()


def read(table: Path) -> Shapes:
    """The shapes of the board in a table that bdsmtools.body.table has written, with the panel's
    motion beside it (overview). Raises MicsError if a file is missing or broken, or if they are not
    of one board."""
    beside = table.with_name(f"{table.stem}-face.npz")
    for path in (table, beside):
        if not path.exists():
            raise MicsError(f"{path} is not there; bdsmtools.body.table writes both with --face")
    try:
        whole = mode_table.read(table)
        piano = Piano(whole.recipe["piano"])
        with np.load(beside) as z:
            places_m, sides_m, point_m2, down = (z[name] for name in _FACE)
        if places_m.shape != (len(down), 2) or down.shape[1] != len(whole["mode.freq_hz"]):
            raise MicsError(f"{beside}: not one motion for each of its points and of the modes")
        if not math.isclose(point_m2, GRID_M**2):
            raise MicsError(f"{beside}: its points are not {GRID_M} m apart")
        sides = (float(sides_m[0]), float(sides_m[1]))
        ends, strings = whole["port.weight"], len(whole["string.note"])
        out = Shapes(
            freq_hz=whole["mode.freq_hz"],
            decay_per_s=whole["mode.decay_per_s"],
            strings=ends[: 2 * strings],
            face=on_patterns(patterns(sides, SHORTEST_RAD_M), sides, places_m, down),
            air_density_kg_m3=whole.recipe["air_density_kg_m3"],
            about=whole.recipe,
            sha256=_one_sha256(table, beside),
            outline_m=outline_of(piano),
            along=ends[2 * strings : 3 * strings] if len(ends) >= 3 * strings else None,
        )
    except (mode_table.TableError, KeyError, ValueError, OSError) as e:
        raise MicsError(f"{table}: {e}") from e
    check(out, str(table))
    return out
