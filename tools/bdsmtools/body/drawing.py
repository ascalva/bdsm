# -- Body / Drawing: a piano's lines for the plug-in's window --------------------------------------
# OBJECT:    the lines of a piano as an engineer draws it from above (the board's edge, its ribs,
#            both bridges with their bend, one string for each key), and the measures of its parts;
#            and the C++ file in which the plug-in has them.
# INVARIANT: every line and every measure comes from the piano's own file of numbers. What the file
#            does not say is drawn by one rule, which way a string leans (overview), and by nothing
#            else. Whole millimeters, in the microphones' frame.
# ENFORCED:  test: tests/python/test_piano_drawing.py (the lines against the numbers; and the C++
#            file in the repository is the one that this program writes).
# SEE:       pianos.py (the file of numbers); mics/body.py (the frame); plugin/piano/
#            piano_drawing.hpp (who reads the C++ file), mic_view.hpp (who draws).
r"""A piano drawn from its numbers.

    uv run python -m bdsmtools.body.drawing grand_211 plugin/piano/drawing_grand_211.cpp

The plug-in's window shows the piano as a drawing, with the microphones in it. The lines of that
drawing are those of the board that is heard, so they are taken from the file from which the board
itself is computed. The plug-in cannot read that file. It gets the lines as a table of whole
millimeters, some 600 points, written here into a C++ file that is a part of its code.

The frame is the one of the microphones (mics/body.py). Zero is the corner at the keyboard's bass
end of the rectangle around the board:

        y ^      treble
          |____
          |    \              x   along the strings, away from the keyboard
          |     \____         y   across them, from the bass side to the treble side
          |          \_
          |            \
        --+-------------+-----> x
          bass         tail

The board is computed in the axes of its grain, which lies askew to the strings, so everything is
turned first.

A string
--------
For each key the file has the place where its strings cross the bridge and how long they sound,
from the agraffe to the bridge. It does not say which way they lean. Here each one leans toward its
hammer, and the hammers hang on one rail as far apart as the keys are, the highest one straight
before its strings. That is how a grand is built, and it is the one thing in the drawing that was
not in the numbers. Past the bridge a string goes on to its hitch pin; that far piece is drawn a
third as long as the sounding one, between 6 and 30 cm, and never over the rim.
"""

from __future__ import annotations

import argparse
import math
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from bdsmtools.body.pianos import Piano
from bdsmtools.mics.body import outline_of
from bdsmtools.mics.outline import few, inside

KEY_M = 0.01395  # from one hammer to the next: 88 keys are 1.23 m wide
KEEP_M = 0.0005  # a bent line keeps to its points as closely as this
OUTLINE_M = 0.001  # and the board's edge as this
FROM_RIM_M = 0.015  # a string ends so far before the rim
BEND_SIDES = 24  # straight pieces of each half circle of the bend
CPP_WIDTH = 110  # the longest line of a C++ file (docs/CODE-DOCS.md)


@dataclass(frozen=True)
class Drawing:
    """The lines [mm], in the microphones' frame, each an (n, 2) array of whole numbers."""

    outline: np.ndarray  # the board's edge, closed
    treble: np.ndarray  # the long bridge from above, closed
    bass: np.ndarray  # the short one, closed
    bend: np.ndarray  # the piece that joins them, closed
    ribs: np.ndarray  # (ribs, 4, 2): the corners of each where it has its full height
    strings: np.ndarray  # (88, 3, 2): of each key the agraffe, the bridge, the end behind it


# ==================================================================================================
# The lines
# ==================================================================================================


def thinned(line_m: np.ndarray, off_m: float) -> np.ndarray:
    """An open line with as few of its points as keep it within off_m of all of them: Douglas and
    Peucker's rule, as in mics/outline.py, but with both ends where they are."""
    keep = np.zeros(len(line_m), bool)
    keep[[0, -1]] = True
    todo = [(0, len(line_m) - 1)]
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        way = line_m[b] - line_m[a]
        off = line_m[a + 1 : b] - line_m[a]
        far = np.abs(way[0] * off[:, 1] - way[1] * off[:, 0]) / max(float(np.hypot(*way)), 1e-12)
        worst = int(far.argmax())
        if far[worst] > off_m:
            middle = a + 1 + worst
            keep[middle] = True
            todo += [(a, middle), (middle, b)]
    return line_m[keep]


def strip(line_m: np.ndarray, width_m: float) -> np.ndarray:
    """A bridge from above: its middle line made as wide as it is, a closed line around it."""
    way = np.gradient(line_m, axis=0)
    aside = np.stack([-way[:, 1], way[:, 0]], axis=1) / np.hypot(*way.T)[:, None]
    half = 0.5 * width_m * aside
    return np.concatenate([thinned(line_m + half, KEEP_M), thinned((line_m - half)[::-1], KEEP_M)])


def ring(center_m: np.ndarray, radius_m: float, width_m: float) -> np.ndarray:
    """The bend: half of a ring, open toward the hammers, a closed line around it."""
    turn = np.linspace(-0.5 * math.pi, 0.5 * math.pi, BEND_SIDES + 1)
    circle = np.stack([np.cos(turn), np.sin(turn)], axis=1)
    outer, inner = radius_m + 0.5 * width_m, radius_m - 0.5 * width_m
    return np.concatenate([center_m + outer * circle, center_m + inner * circle[::-1]])


def before_the_rim(corner_m: np.ndarray, start_m: np.ndarray, way: np.ndarray, far_m: float):
    """How far one can go from a place on the board along a unit vector, far_m at most, and still be
    FROM_RIM_M before the rim, in steps of a millimeter."""
    steps = np.arange(0.0, far_m + FROM_RIM_M, 0.001)
    at = start_m + steps[:, None] * way
    out = ~inside(corner_m, at[:, 0], at[:, 1])
    free = steps[out.argmax()] if out.any() else steps[-1]
    return min(far_m, max(free - FROM_RIM_M, 0.0))


def string_lines(corner_m: np.ndarray, bridge_m: np.ndarray, speaking_m: np.ndarray) -> np.ndarray:
    """(88, 3, 2): of each key the agraffe, the bridge and the end behind it (overview)."""
    keys = np.arange(len(bridge_m))
    # The highest string runs straight along x, so its hammer has its y.
    rail_x = bridge_m[-1, 0] - speaking_m[-1]
    hammer = np.stack([np.full(len(keys), rail_x), bridge_m[-1, 1] - KEY_M * (87 - keys)], axis=1)
    way = bridge_m - hammer
    way /= np.hypot(*way.T)[:, None]
    behind = np.clip(speaking_m / 3.0, 0.06, 0.30)
    free = [before_the_rim(corner_m, *each) for each in zip(bridge_m, way, behind, strict=True)]
    return np.stack(
        [bridge_m - speaking_m[:, None] * way, bridge_m, bridge_m + np.array(free)[:, None] * way],
        axis=1,
    )


def draw(piano: Piano) -> Drawing:
    """The drawing of a piano."""
    given = piano.numbers
    turn = np.array(piano.along_the_strings()).T
    low = (np.array(given["panel"]["outline_m"]) @ turn).min(axis=0)

    def placed(p_m) -> np.ndarray:
        """From the board's axes into the frame."""
        return np.asarray(p_m, float) @ turn - low

    corner = outline_of(piano)
    bridges, width = given["bridges"], given["bridges"]["width_m"]
    bend = bridges["bend"]
    ribs = [
        [[x - w / 2, low_y], [x + w / 2, low_y], [x + w / 2, high_y], [x - w / 2, high_y]]
        for x, w, low_y, high_y in given["ribs"]["each_m"]
    ]
    strings = given["strings"]
    lines = string_lines(corner, placed(strings["place_m"]), np.array(strings["speaking_m"]))

    def in_mm(p_m: np.ndarray) -> np.ndarray:
        """Whole millimeters."""
        return np.rint(1000.0 * p_m).astype(int)

    return Drawing(
        outline=in_mm(few(corner, OUTLINE_M)),
        treble=in_mm(placed(strip(np.array(bridges["treble"]["line_m"]), width))),
        bass=in_mm(placed(strip(np.array(bridges["bass"]["line_m"]), width))),
        bend=in_mm(placed(ring(np.array(bend["center_m"]), bend["radius_m"], width))),
        ribs=in_mm(placed(ribs)),
        strings=in_mm(lines),
    )


# ==================================================================================================
# The C++ file
# ==================================================================================================


def header(name: str) -> list[str]:
    """The comment at the top of the C++ file."""
    title = f"// -- Plugin / Drawing: the lines of {name} "
    return [
        title + "-" * (CPP_WIDTH - len(title)),
        f"// OBJECT:    the piano of pianos/{name}.json as the window draws it: its lines in whole",
        "//            millimeters, in the microphones' frame. Written by a program: do not edit.",
        "// INVARIANT: piano_drawing.hpp's: every point is the piano's own.",
        "// ENFORCED:  test: tests/python/test_piano_drawing.py (this is what the program writes).",
        "// SEE:       tools/bdsmtools/body/drawing.py (the program, and how to run it);",
        "//            piano_drawing.hpp (what each line means).",
    ]


def cpp_source(name: str, long_mm: int, piano: Piano) -> str:
    """The drawing as the plug-in has it: C++ without anything to compute, formatted already.
    long_mm is the whole instrument's length, keyboard and all."""
    d, given = draw(piano), piano.numbers
    bridges, strings = given["bridges"], given["strings"]

    def points(p: np.ndarray) -> str:
        """{x, y} and so on, in one line."""
        return ", ".join(f"{{{x}, {y}}}" for x, y in p.reshape(-1, 2))

    def table(kind: str, what: str, rows: list[str]) -> list[str]:
        """An array with a comment before it, some of its rows to a line."""
        lines, line = [], "   "
        for row in rows:
            if len(line) + len(row) + 2 > CPP_WIDTH - 2:
                lines.append(line)
                line = "   "
            line += f" {row},"
        return [f"/// {what}", f"constexpr {kind}[] = {{", *lines, line, "};"]

    def closed(what: str, title: str, p: np.ndarray) -> list[str]:
        """A closed line's points."""
        return table(f"DrawnPoint {what}", title, [f"{{{x}, {y}}}" for x, y in p])

    def mm(x_m: float) -> str:
        """Tenths of a millimeter, as short as they can be written."""
        return f"{1000.0 * x_m:.1f}"

    rows = [f"{{{points(p)}, {n}}}" for p, n in zip(d.strings, strings["count"], strict=True)]
    pull_kn = 1e-3 * float(np.dot(strings["count"], strings["tension_n"]))
    member = [
        ("name", f'"{name}"'),
        ("long_mm", str(long_mm)),
        ("outline", "kOutline"),
        ("treble_bridge", "kTreble"),
        ("bass_bridge", "kBass"),
        ("bend", "kBend"),
        ("ribs", "kRibs"),
        ("strings", "kStrings"),
        ("board_middle_mm", mm(given["panel"]["middle_m"])),
        ("board_edge_mm", mm(given["panel"]["edge_m"])),
        ("rib_high_mm", mm(given["ribs"]["height_m"])),
        ("bridge_wide_mm", mm(bridges["width_m"])),
        ("treble_high_mm", mm(bridges["treble"]["height_m"])),
        ("bass_high_mm", mm(bridges["bass"]["height_m"])),
        ("longest_mm", mm(max(strings["speaking_m"]))),
        ("pull_kn", f"{pull_kn:.1f}"),
    ]
    return "\n".join(
        [
            *header(name),
            "",
            '#include "piano_drawing.hpp"',
            "",
            "namespace bdsm::plugin::piano {",
            "",
            "namespace {",
            "",
            "// clang-format off",
            *closed("kOutline", "The board's edge.", d.outline),
            *closed("kTreble", "The long bridge.", d.treble),
            *closed("kBass", "The bass bridge.", d.bass),
            *closed("kBend", "The bend that joins them.", d.bend),
            *table("DrawnRib kRibs", "The ribs.", [f"{{{{{points(r)}}}}}" for r in d.ribs]),
            *table("DrawnString kStrings", "Of each key: agraffe, bridge, end; how many.", rows),
            "",
            "}  // namespace",
            "",
            f"const PianoDrawing k{name.title().replace('_', '')}Drawing{{",
            *[f"    .{what} = {value}," for what, value in member],
            "};",
            "// clang-format on",
            "",
            "}  // namespace bdsm::plugin::piano",
            "",
        ]
    )


LONG_MM = {"grand_211": 2110, "grand_274": 2740}  # the instruments' lengths, as their files say


def main() -> None:
    """Writes one piano's drawing (overview)."""
    parser = argparse.ArgumentParser(description=main.__doc__)
    parser.add_argument("piano", choices=sorted(LONG_MM), help="a file of pianos/, without .json")
    parser.add_argument("out", type=Path, help="the C++ file")
    args = parser.parse_args()
    args.out.write_text(cpp_source(args.piano, LONG_MM[args.piano], Piano.read(args.piano)))


if __name__ == "__main__":
    main()
