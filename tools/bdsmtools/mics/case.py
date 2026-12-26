# -- Mics / Case: the flat walls around the soundboard that throw its sound back -------------------
# OBJECT:    the grand piano as a box: board, rim, lid and floor as rectangles, for each state of
#            the lid.
# INVARIANT: wall 0 is the board, with its corner at the origin; the lid, if there is one, is the
#            last wall. Every wall is a rectangle: its two sides stand at a right angle.
# ENFORCED:  test: tests/python/test_mics_files.py.
# SEE:       ADR-0007 3.2 (the box, and what the lid does with the sound); air/answers.py
#            (OPEN_LIDS); core's output/mic_builder.hpp, which mirrors the sound in these walls.
"""The box that stands for a grand piano's case.

Above 1.7 kHz sound goes straight and is thrown back by flat walls as by mirrors. This is the list
of the walls: the frame of the microphones' files, x along the strings from the front edge of the
board, y from the bass side, z up from the board, in metres.

    the board     0 <= x <= a, 0 <= y <= b, z = 0
    the rim       four walls around it, from 0.12 m under the board to 0.20 m over it
    the floor     0.78 m under the board, far larger than the piano
    the lid       hinged on the rim's top along the bass side, as large as the board: 35 degrees
                  open on its long stick, 12 on the short one, or taken off

The sizes are those of a concert grand, estimated (ADR-0007 3.2). A real case is not a box: its bent
side cuts the board's far corner off, and the lid has a front leaf. ADR-0007 says what that changes.

The same box, with the same numbers, is what the air was solved in for the lower pitches (air.py,
fields.py). So the two methods meet at 1.7 to 2.1 kHz in one geometry.
"""

from __future__ import annotations

import math

import numpy as np

from bdsmtools.mics.shapes import MicsError

RIM_TOP_M = 0.20  # over the board
RIM_BOTTOM_M = -0.12
FLOOR_M = -0.78
LID_DEG = {"open": 35.0, "half": 12.0, "off": None}  # how far the lid is open; None: none at all
_FLOOR_SIDE_M = 120.0  # so large that nobody hears its edges


def walls(lid: str, sides_m: tuple[float, float]) -> np.ndarray:
    """(walls, 9): each wall's corner and its two sides [m], the board first, the lid last.

    lid: "open", "half" or "off". sides_m: the board's, along x and y. Raises MicsError for another
    lid."""
    if lid not in LID_DEG:
        raise MicsError(f"lid {lid!r}: the case is known with the lid {', '.join(LID_DEG)}")
    a, b = sides_m
    height = RIM_TOP_M - RIM_BOTTOM_M
    edge = -0.5 * _FLOOR_SIDE_M
    out = [
        [0.0, 0.0, 0.0, a, 0.0, 0.0, 0.0, b, 0.0],  # the board
        [0.0, 0.0, RIM_BOTTOM_M, a, 0.0, 0.0, 0.0, 0.0, height],  # the rim on the bass side
        [0.0, b, RIM_BOTTOM_M, a, 0.0, 0.0, 0.0, 0.0, height],  # ... on the treble side
        [0.0, 0.0, RIM_BOTTOM_M, 0.0, b, 0.0, 0.0, 0.0, height],  # ... in front
        [a, 0.0, RIM_BOTTOM_M, 0.0, b, 0.0, 0.0, 0.0, height],  # ... and at the tail
        [edge, edge, FLOOR_M, _FLOOR_SIDE_M, 0.0, 0.0, 0.0, _FLOOR_SIDE_M, 0.0],
    ]
    if (angle := LID_DEG[lid]) is not None:
        turn = math.radians(angle)
        up = [0.0, b * math.cos(turn), b * math.sin(turn)]
        out.append([0.0, 0.0, RIM_TOP_M, a, 0.0, 0.0, *up])
    return np.array(out)
