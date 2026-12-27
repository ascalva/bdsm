# -- Body / Pianos: a piano's body read from its file of numbers -----------------------------------
# OBJECT:    the soundboard of a certain piano, from a file with its measures: outline, panel, ribs,
#            bridges, woods, and where its strings cross the bridge.
# INVARIANT: the code knows no piano: every number that belongs to one stands in its file, with its
#            source. Change a number there, and another instrument is computed.
# ENFORCED:  convention; test: tests/python/test_body_pianos.py (the concert grand against what is
#            published about it).
# SEE:       pianos/grand_274.json (the concert grand); soundboard.py (what is made of the numbers);
#            ADR-0010 6 and 7 (where they come from, and how close the result is to the real one).
"""Pianos as files of numbers.

A file in pianos/ describes the body of one instrument. Its parts have the names used here; "is" and
"from" beside them say what a number means and who measured it. All lengths are in meters, in the
*board's axes*: x along the panel's grain, y along the ribs. A grand's strings run askew to its
grain, 38 degrees on the concert grand, so a drawing of the piano has been turned by that angle.

    panel     thickness in the middle and at the edge; the outline; the line where the rim holds it;
              its crown
    ribs      of each its place, its width, and from where to where it has its full height
    bridges   the middle lines of both, their width and heights; the bend that joins them
    strings   for each key how many, how long, how tight, how thick their steel is, and where they
              cross the bridge
    woods     of the panel, the ribs, the bridges

Four shapes are formulas and not lists of points.

*The panel* gets thinner toward the edge of the board. At the distance d from it the thickness is

    t = edge + (middle - edge) s^2 (3 - 2 s) ,        s = d / band, 1 at most,

a smooth step from one thickness to the other.

*The crown* has the same curvature everywhere, given in the piano's own axes, X along the strings
away from the hammers and Y across them:

    c = 1/2 (across Y^2 + 2 twist X Y + along X^2) ,      z = c grows away from the strings.

X and Y count from the middle of the board. The strings are taken as parallel to the plane that
touches the crown there.

*A rib* gets lower toward its ends. A distance d past the place where its full height ends,

    H = end + (height - end) exp(-taper d) .

*The bend* at the tail, where the long bridge turns back to become the bass bridge, is a part of a
ring around a center:

        bass bridge     ================-----.
                                              `-.
                                 center  +       |  tip
                                              .-'
        treble bridge   ================-----'
                        ----- x, along the grain ----->

A strip needs one lower and one upper edge at each x, so the ring is cut in three. The treble bridge
goes on into its lower half and the bass bridge into its upper half, both nearly as far as its inner
circle goes. What is left past that is a piece of its own, the tip.

Where a string presses
----------------------
A string meets the bridge at its front pin, which stands 10 mm before the bridge's middle line as
seen from the hammers. Its force is spread over the next 10 mm of wood along the string: a force at
a single point would sink into the calculated wood without end as the triangles get smaller. The
strings of one key lie 4 mm apart. So each string has four places on the bridge and four weights,
those of a Gauss rule over its 10 mm, and what it feels of the board is the mean over them.

What the strings hold behind the bridge
---------------------------------------
From the bridge every string goes on to its hitch pin in the iron frame. Along itself it is as stiff
as its steel: k = E A / l for a piece of length l whose steel has the section A. A bass string's
copper is wound around it and carries nothing. These are the soundboard's ties.

How long that piece is no file says yet. But it cannot be longer than there is room: the iron frame
lies on the board's edge, inside the case, and the pins stand on it. So room_m() measures from each
string's place on the bridge, along the string, to the edge of the board's wood.
"""

from __future__ import annotations

import json
import math
from collections.abc import Callable
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path
from typing import Any

import numpy as np

from bdsmtools.body.soundboard import Bridge, Curve, Panel, Rib, Soundboard, Ties
from bdsmtools.body.wood import STIFFNESSES, Wood

FOLDER = Path(__file__).parent / "pianos"
PIN_M = 0.010  # how far the front pin stands before the bridge's middle line
TOUCH_M = 0.010  # along how much of a string its force is spread, from its front pin on
APART_M = 0.004  # between two strings of one key, across them
TIP = 0.97  # where the two bridges end in the bend, in parts of the ring's inner radius


# ==================================================================================================
# The bend that joins the two bridges
# ==================================================================================================


@dataclass(frozen=True)
class Ring:
    """The bend: a part of a ring around a center, as wide as the bridges."""

    center_m: tuple[float, float]
    radius_m: float  # of its middle line
    width_m: float

    def half_chord_m(self, x_m: float, off_m: float) -> float:
        """How far above and below the center a circle lies at x; off_m: how much larger than the
        middle line it is. Zero past its end."""
        square = (self.radius_m + off_m) ** 2 - (x_m - self.center_m[0]) ** 2
        return math.sqrt(max(square, 0.0))

    @property
    def tip_m(self) -> float:
        """x where the two bridges end and the tip begins."""
        return self.center_m[0] + TIP * (self.radius_m - 0.5 * self.width_m)


@dataclass(frozen=True)
class IntoTheBend:
    """A bridge that goes on into the bend: a curve up to some x, and from there a part of the ring,
    its half above the center or the one below."""

    curve: Curve
    ring: Ring
    until_m: float  # x where the ring begins
    above: bool

    @property
    def ends_m(self) -> tuple[float, float]:
        """Where it begins and ends along x."""
        return self.curve.ends_m[0], self.ring.tip_m

    def middle_m(self, x_m: float) -> float:
        """Its middle line: y."""
        if x_m <= self.until_m:
            return self.curve.middle_m(x_m)
        side = 1.0 if self.above else -1.0
        return self.ring.center_m[1] + side * self.ring.half_chord_m(x_m, 0.0)

    def slope(self, x_m: float) -> float:
        """How steeply its middle line runs, dy/dx."""
        if x_m <= self.until_m - 0.01:  # the curve's own slope looks a centimeter ahead
            return self.curve.slope(x_m)
        side = 1.0 if self.above else -1.0
        return -side * (x_m - self.ring.center_m[0]) / self.ring.half_chord_m(x_m, 0.0)

    def edges_m(self, x_m: float) -> tuple[float, float]:
        """Its lower and upper edge: on the ring its two circles."""
        half = 0.5 * self.ring.width_m
        if x_m <= self.until_m:
            across = half * math.hypot(1.0, self.slope(x_m))
            return self.middle_m(x_m) - across, self.middle_m(x_m) + across
        inner, outer = (self.ring.half_chord_m(x_m, off) for off in (-half, half))
        center = self.ring.center_m[1]
        return (center + inner, center + outer) if self.above else (center - outer, center - inner)

    def grain_rad(self, x_m: float) -> float:
        """The direction of the grain, along the middle line."""
        return math.atan(self.slope(x_m))


@dataclass(frozen=True)
class Tip:
    """The rest of the ring, past both bridges. Its grain runs along y."""

    ring: Ring

    @property
    def ends_m(self) -> tuple[float, float]:
        """From where the bridges end to 3 mm before the ring's outer end, which is a point."""
        outer = self.ring.radius_m + 0.5 * self.ring.width_m
        return self.ring.tip_m, self.ring.center_m[0] + outer - 0.003

    def edges_m(self, x_m: float) -> tuple[float, float]:
        """The outer circle on both sides."""
        half = self.ring.half_chord_m(x_m, 0.5 * self.ring.width_m)
        return self.ring.center_m[1] - half, self.ring.center_m[1] + half

    def grain_rad(self, x_m: float) -> float:
        """Along y."""
        return 0.5 * math.pi


# ==================================================================================================
# The piano
# ==================================================================================================


def distance_m(polygon_m: np.ndarray, x_m: float, y_m: float) -> float:
    """How far a place is from the nearest point of a closed polygon's line."""
    start = polygon_m
    along = np.roll(polygon_m, -1, axis=0) - start
    to = np.array([x_m, y_m]) - start
    # How far along each of its lines the nearest point lies: 0 at the start, 1 at the end.
    share = (to * along).sum(axis=1) / np.maximum((along * along).sum(axis=1), 1e-18)
    off = to - np.clip(share, 0.0, 1.0)[:, None] * along
    return float(np.sqrt((off * off).sum(axis=1).min()))


class Piano:
    """One piano's body, from the numbers of its file."""

    def __init__(self, numbers: dict[str, Any]):
        self.numbers = numbers  # everything the file says
        self.name = numbers["name"]

    @classmethod
    def read(cls, name: str) -> Piano:
        """The one of a file in pianos/, such as "grand_274"."""
        with (FOLDER / f"{name}.json").open() as file:
            return cls(json.load(file))

    @property
    def grain_rad(self) -> float:
        """The angle between the panel's grain and the piano's long axis, along which the strings
        run more or less."""
        return math.radians(self.numbers["grain_deg"])

    def wood(self, of: str) -> Wood:
        """That of the "panel", the "ribs" or the "bridges"."""
        given = self.numbers["woods"][of]
        values = {k: given[k] for k in ("density_kg_m3", *STIFFNESSES, "nu_lr", "nu_lt", "nu_rt")}
        return Wood(name=given["name"], loss=dict(given["loss"]), **values)

    def panel(self, held: bool = True) -> Panel:
        """The panel: inside the line where the rim holds it, or with its edge, as it hangs before
        it is glued in."""
        given = self.numbers["panel"]
        outline = np.array(given["outline_m"])
        middle, edge, band = given["middle_m"], given["edge_m"], given["band_m"]

        def thickness_m(x: float, y: float) -> float:
            """The overview's smooth step, by the distance from the board's own edge."""
            s = min(1.0, distance_m(outline, x, y) / band)
            return edge + (middle - edge) * s * s * (3.0 - 2.0 * s)

        shape = np.array(given["held_m"]) if held else outline
        return Panel(shape, thickness_m, self.wood("panel"), self._crown(outline))

    def _crown(self, outline_m: np.ndarray) -> Callable[[float, float], float]:
        """Where the panel's middle surface lies, over the place [m] (overview, "The crown")."""
        given = self.numbers["panel"]["crown"]
        axes = np.array(self.along_the_strings())
        twist = given["twist_per_m"]
        curved = np.array([[given["along_per_m"], twist], [twist, given["across_per_m"]]])
        bend = axes.T @ curved @ axes  # in the board's axes
        middle = 0.5 * (outline_m.min(axis=0) + outline_m.max(axis=0))

        def crown_m(x: float, y: float) -> float:
            """c, zero in the middle of the rectangle around the board."""
            off = np.array([x, y]) - middle
            return float(0.5 * off @ bend @ off)

        return crown_m

    def ribs(self) -> list[Rib]:
        """The ribs, in the order of the file."""
        given = self.numbers["ribs"]
        full, end, taper = given["height_m"], given["end_height_m"], given["taper_per_m"]

        def height(low: float, high: float):
            """That of a rib with its full height between two y."""
            return lambda y: end + (full - end) * math.exp(-taper * max(low - y, y - high, 0.0))

        return [
            Rib(at, width, height(low, high), self.wood("ribs"))
            for at, width, low, high in given["each_m"]
        ]

    @cached_property
    def strips(self) -> tuple[IntoTheBend, IntoTheBend, Tip]:
        """The treble bridge, the bass bridge and the tip of the bend, as seen from above."""
        given = self.numbers["bridges"]
        bend, width = given["bend"], given["width_m"]
        ring = Ring(tuple(bend["center_m"]), bend["radius_m"], width)

        def into(which: str, above: bool) -> IntoTheBend:
            """One of the bridges."""
            x, y = np.array(given[which]["line_m"]).T
            return IntoTheBend(Curve(x, y, width), ring, bend[f"{which}_until_m"], above)

        return into("treble", False), into("bass", True), Tip(ring)

    def bridges(self) -> list[Bridge]:
        """The same three as parts of the board. In the bend none touches the panel."""
        given = self.numbers["bridges"]
        treble, bass, tip = self.strips
        rest = {
            "wood": self.wood("bridges"),
            "pins_kg_m2": given["pins_kg_per_m"] / given["width_m"],
        }
        high, low = given["treble"]["height_m"], given["bass"]["height_m"]
        return [
            Bridge(treble, high, touches=lambda x: x <= treble.until_m, **rest),
            Bridge(bass, low, touches=lambda x: x <= bass.until_m, **rest),
            Bridge(tip, high, touches=lambda x: False, **rest),
        ]

    def soundboard(
        self,
        along_m: float,
        across_m: float,
        degree: int,
        edge: str = "held",
        with_scipy: bool = False,
        ties: Ties | None = None,
    ) -> Soundboard:
        """The whole board as a body (soundboard.py). With the edge "free" it is the board before it
        is glued into the rim, with the part that lies on the rim later."""
        panel = self.panel(held=edge != "free")
        parts = panel, self.ribs(), self.bridges()
        return Soundboard(*parts, along_m, across_m, degree, edge, with_scipy, ties)

    # -- The strings -------------------------------------------------------------------------------

    def along_the_strings(self) -> tuple[np.ndarray, np.ndarray]:
        """Two directions in the board's axes: along the strings, away from the hammers, and across
        them, toward the highest key."""
        c, s = math.cos(self.grain_rad), math.sin(self.grain_rad)
        return np.array([c, s]), np.array([-s, c])

    def pulls(self) -> tuple[np.ndarray, np.ndarray]:
        """For each string its speaking length [m] and how hard it is pulled [N]."""
        given, (key, _) = self.numbers["strings"], self.strings()
        return np.array(given["speaking_m"])[key], np.array(given["tension_n"])[key]

    def room_m(self) -> np.ndarray:
        """For each string how far it is from its place on the bridge, along itself, to the edge of
        the board's wood (overview)."""
        feet, share = self.feet()
        (ax, ay), _ = self.along_the_strings()
        start = np.array(self.numbers["panel"]["outline_m"])
        sx, sy = (np.roll(start, -1, axis=0) - start).T
        x, y = np.moveaxis(start - np.einsum("spc,p->sc", feet, share)[:, None], -1, 0)
        # place + t (ax, ay) = start + u (sx, sy), for every string and every line of the outline.
        with np.errstate(divide="ignore", invalid="ignore"):
            t = (x * sy - y * sx) / (ax * sy - ay * sx)
            u = (x * ay - y * ax) / (ax * sy - ay * sx)
        meets = (u >= 0.0) & (u < 1.0) & (t > 0.0)
        return np.where(meets, t, np.inf).min(axis=1)

    def ties(self, behind_m: np.ndarray, youngs_pa: float) -> Ties:
        """What the strings hold by the steel of their parts behind the bridge (overview).
        behind_m: how long that is, for each string. youngs_pa: the steel's modulus E."""
        (feet, share), (key, _) = self.feet(), self.strings()
        section_m2 = 0.25 * math.pi * np.array(self.numbers["strings"]["core_m"])[key] ** 2
        along, _ = self.along_the_strings()
        return Ties(feet, share, key, along, youngs_pa * section_m2 / behind_m)

    def strings(self) -> tuple[np.ndarray, np.ndarray]:
        """For each string its key, 0 to 87, and its number among the key's strings, from 0."""
        count = self.numbers["strings"]["count"]
        key = np.repeat(np.arange(len(count)), count)
        return key, np.concatenate([np.arange(n) for n in count])

    def feet(self) -> tuple[np.ndarray, np.ndarray]:
        """Where each string presses on its bridge: four places (strings, 4, 2) and their weights
        (4), which add up to 1 (overview)."""
        given = self.numbers["strings"]
        place, count = np.array(given["place_m"]), given["count"]
        turned = np.array(self.along_the_strings())  # from the board's axes to the piano's
        place = place @ turned.T  # now X along the piano and its strings, Y across them
        first_treble = given["first_treble_key"]
        points, weights = np.polynomial.legendre.leggauss(4)
        behind = 0.5 * TOUCH_M * (1.0 + points)  # the pin
        feet = []
        for bridge in (slice(0, first_treble), slice(first_treble, len(place))):
            x, y = place[bridge].T
            # How the bridge leans here: dX/dY along it.
            lean = np.gradient(x, y)
            # The way across the bridge toward the hammers, where X is smaller.
            step = np.stack([np.gradient(x), np.gradient(y)], axis=1)
            across = np.stack([-step[:, 1], step[:, 0]], axis=1) / np.hypot(*step.T)[:, None]
            across *= np.where(across[:, 0] < 0.0, 1.0, -1.0)[:, None]
            for middle, slant, forward, n in zip(
                place[bridge], lean, across, count[bridge], strict=True
            ):
                for unison in range(n):
                    beside = APART_M * (unison - 0.5 * (n - 1))
                    pin = middle + beside * np.array([slant, 1.0]) + PIN_M * forward
                    feet.append(pin + np.stack([behind, 0.0 * behind], axis=1))
        return np.array(feet) @ turned, 0.5 * weights
