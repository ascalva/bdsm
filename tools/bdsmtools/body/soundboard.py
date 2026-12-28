# -- Body / Soundboard: a panel with ribs and bridges as one body ----------------------------------
# OBJECT:    a soundboard from its parts: the outline and the thickness of the panel, the ribs, the
#            bridges, the woods, and how its edge is held; the body's equations made of them, the
#            motion of the bridges' tops, where the strings press, and what the woods lose.
# INVARIANT: every part weighs what its volume and its wood say, and resists along its own grain; a
#            board that is free and only moved or tilted is strained nowhere.
# ENFORCED:  structural (stack.py's piles at three places of every triangle); test:
#            tests/python/test_body_board.py.
# SEE:       stack.py (what lies on what at one place); board_mesh.py (the triangles); model.py (the
#            equations); ADR-0010 3 and appendix A.
"""A soundboard from its parts.

    panel     a thin board of spruce, thinner toward its edge; its grain runs along x
    ribs      straight strips of spruce, glued under the panel, their grain across the panel's,
              along y; most get lower toward their ends
    bridges   strips of maple on the panel, on the side of the strings; each follows a curve, and
              its grain follows the curve
    pins      steel, two for each string, in the bridges' tops: weight, no stiffness

(x, y) are the *board's axes*. A grand's grain runs askew to its strings, so a piano's own drawing
has to be turned into these axes first.

One triangle
------------
The mesh follows every edge of a rib and of a bridge (board_mesh.py), so a triangle has the same
layers all over. But the panel's thickness and the rib's height change inside it. The matrices C and
m (layers.py) are taken at three points of the triangle and averaged. The points are those whose
mean is exact for any polynomial of second degree.

The edge
--------
A soundboard is glued to a massive rim. As long as the rim is not part of the body, the edge is
either *held*, all motion zero, tilting too; or *hinged*, it can't move but tilt; or *free*, as
before the board is glued in.

The crown
---------
A board may be a shallow dome, higher in the middle, toward the strings: its middle surface lies at
z = c(x, y). What counts are its slopes (layers.py, "A crown"). A triangle has those of the plane
through its three corners on the dome, so the board is a surface of flat facets without gaps. Moved
or tilted as a whole it is strained nowhere, as it should be. Panel, ribs and bridges all follow it.

A bridge that passes over
-------------------------
On some grands a bend joins the two bridges behind the last strings, and it passes over the panel
without touching it. Its underside moves by itself there (stack.py). Where the bend becomes one with
the glued bridges its underside is theirs.

The top of a bridge
-------------------
The strings press on it. Its motion is the panel's own, carried on to its height, z = -(h/2 + H),
plus the departure of the bridge's last level (stack.py):

    along x:  u + z b_x + departure      along y:  v + z b_y + departure      down:  w + departure

Strings that hold a bridge
--------------------------
A string that ends in something fixed holds the top of its bridge along its own direction, by the
stiffness of its steel: a *tie*. It is a spring of the model (model.py), on the motion of the
bridge's top above in that direction. A string presses at several places close to each other, and
each has its share of the spring.

What the woods lose
-------------------
Each stiffness of each wood has a loss factor: the part of the energy in it that turns to heat in
each radian of the vibration (wood.py). For a mode X with lambda = omega^2, that is a mean over all
its energy, eta = X^T K' X / lambda, where K' is made as K is, of each pile's own share that it
loses. The mode then dies away as exp(-eta omega t / 2). Ties hold energy too, but lose none.
"""

from __future__ import annotations

import math
from collections.abc import Callable, Sequence
from dataclasses import dataclass

import numpy as np

from bdsmtools.body.board_mesh import Strip, board_mesh
from bdsmtools.body.mesh import Mesh
from bdsmtools.body.model import Kind, Model, Springs
from bdsmtools.body.stack import (
    BRIDGE,
    BRIDGE_LEVELS,
    FIELDS,
    TILT_X,
    TILT_Y,
    UNDERSIDE,
    Part,
    Place,
    Stack,
    U,
    V,
    W,
    stack,
)
from bdsmtools.body.wood import Wood

# Three points of a triangle, as shares of its corners: the mean over them is exact for polynomials
# of second degree.
POINTS = np.array([(4, 1, 1), (1, 4, 1), (1, 1, 4)]) / 6.0
STEP_M = 1.0e-3  # for the slopes of thicknesses and heights
LAST_LEVEL = BRIDGE + 3 * (BRIDGE_LEVELS - 1)  # the top of a bridge: its departure along x, y, z
BESIDE_M = 2.0e-3  # as far as this a string's place may be moved to lie on the bridge's triangles
MOVE_M = 2.5e-4  # in steps of this
EDGES = {"held": range(FIELDS), "hinged": (U, V, W), "free": ()}  # which fields are zero there


@dataclass(frozen=True)
class Curve:
    """A strip of the same width along a smooth curve y(x)."""

    x_m: np.ndarray  # rising
    y_m: np.ndarray
    width_m: float  # measured across the curve

    @property
    def ends_m(self) -> tuple[float, float]:
        """Where it begins and ends along x."""
        return float(self.x_m[0]), float(self.x_m[-1])

    def middle_m(self, x_m: float) -> float:
        """The curve itself: y."""
        return float(np.interp(x_m, self.x_m, self.y_m))

    def slope(self, x_m: float) -> float:
        """How steeply it runs, dy/dx, over 2 cm of it."""
        start, end = self.ends_m
        a, b = max(start, x_m - 0.01), min(end, x_m + 0.01)
        return (self.middle_m(b) - self.middle_m(a)) / (b - a)

    def edges_m(self, x_m: float) -> tuple[float, float]:
        """Its lower and upper edge. Across a curve that runs askew its width is longer along y."""
        half = 0.5 * self.width_m * math.hypot(1.0, self.slope(x_m))
        return self.middle_m(x_m) - half, self.middle_m(x_m) + half

    def grain_rad(self, x_m: float) -> float:
        """The curve's own direction."""
        return math.atan(self.slope(x_m))


@dataclass(frozen=True)
class Panel:
    """The panel, its grain along x."""

    outline_m: np.ndarray  # (n, 2), a closed polygon
    thickness_m: Callable[[float, float], float]  # over x and y
    wood: Wood
    # Where its middle surface lies, over x and y: c, away from the strings. None: it is flat.
    crown_m: Callable[[float, float], float] | None = None


@dataclass(frozen=True)
class Rib:
    """A rib under the panel, from edge to edge, its grain along y."""

    at_m: float  # x of its middle
    width_m: float
    height_m: Callable[[float], float]  # over y; zero where it has ended
    wood: Wood


@dataclass(frozen=True)
class Bridge:
    """A bridge on the panel."""

    strip: Strip  # where it lies
    height_m: float
    wood: Wood
    pins_kg_m2: float = 0.0  # the weight of its pins, per area of the bridge
    touches: Callable[[float], bool] = lambda x: True  # whether it lies on the panel, over x


@dataclass(frozen=True)
class Ties:
    """Strings that hold the bridges' tops along one direction (overview)."""

    feet_m: np.ndarray  # (strings, points, 2): where each presses
    share: np.ndarray  # (points): of a string's spring; they add up to 1
    key: np.ndarray  # (strings): those with the same number belong together (onto_the_bridges)
    direction: np.ndarray  # (2), of length 1, in the board's axes
    stiffness_n_m: np.ndarray  # (strings)


class Soundboard:
    """A soundboard and its equations of motion.

    edge: "held", "hinged" or "free". along_m, across_m: the size of the triangles, along the grain
    and across it. degree: of the polynomials. ties: the strings that hold it, if any."""

    def __init__(
        self,
        panel: Panel,
        ribs: Sequence[Rib],
        bridges: Sequence[Bridge],
        along_m: float,
        across_m: float,
        degree: int,
        edge: str = "held",
        with_scipy: bool = False,
        ties: Ties | None = None,
    ):
        self.panel, self.ribs, self.bridges = panel, list(ribs), list(bridges)
        cut = board_mesh(
            panel.outline_m,
            [(rib.at_m, rib.width_m) for rib in ribs],
            [bridge.strip for bridge in bridges],
            along_m,
            across_m,
        )
        self.rib, self.bridge = cut.rib, cut.bridge  # of each triangle, or -1
        self.mesh = mesh = Mesh(cut.points_m, cut.triangles, degree)
        self.places = [self._places(triangle) for triangle in range(len(mesh.triangles))]

        # Triangles with the same three places are of one kind.
        kinds: dict[tuple[Place, ...], int] = {}
        self.kind_of = np.array([kinds.setdefault(x, len(kinds)) for x in self.places])
        self._stacks = [[stack(place, panel.wood) for place in places] for places in kinds]
        made = []
        for stacks in self._stacks:
            sections = [s.section() for s in stacks]
            stiffness, mass = (sum(x) / len(stacks) for x in zip(*sections, strict=True))
            made.append(Kind(stacks[0].numbers, stiffness, mass))
        springs = None if ties is None else self._springs(ties)
        self.model = Model(mesh, made, self.kind_of, self._held(edge), with_scipy, springs)

    def _places(self, triangle: int) -> tuple[Place, ...]:
        """What lies at the three points of a triangle."""
        points = POINTS @ self.mesh.points_m[self.mesh.triangles[triangle]]
        rib = self.ribs[self.rib[triangle]] if self.rib[triangle] >= 0 else None
        middle = points.mean(axis=0)
        if rib is not None and min(rib.height_m(y) for _, y in points) <= 0.0:
            # It ends inside this triangle. The triangle has it all over or not at all.
            points = np.array([middle])
            rib = rib if rib.height_m(middle[1]) > 0.0 else None
        bridge = self.bridges[self.bridge[triangle]] if self.bridge[triangle] >= 0 else None
        crown = self._facet(triangle)
        return tuple(self._place(x, y, rib, bridge, float(middle[0]), crown) for x, y in points)

    def _facet(self, triangle: int) -> tuple[float, float]:
        """The slopes along x and y of the plane through a triangle's corners on the crown."""
        if self.panel.crown_m is None:
            return 0.0, 0.0
        corners = self.mesh.points_m[self.mesh.triangles[triangle]]
        heights = np.array([self.panel.crown_m(x, y) for x, y in corners])
        along_x, along_y = np.linalg.solve(corners[1:] - corners[0], heights[1:] - heights[0])
        return float(along_x), float(along_y)

    def _place(
        self,
        x: float,
        y: float,
        rib: Rib | None,
        bridge: Bridge | None,
        middle_m: float,
        crown: tuple[float, float],
    ) -> Place:
        """What lies at one point. middle_m: x of the triangle's middle, which decides about the
        bridge's grain, and whether it touches the panel. crown: the triangle's slopes."""
        thickness, d = self.panel.thickness_m, STEP_M
        slope = (
            float(thickness(x + d, y) - thickness(x - d, y)) / (2.0 * d),
            float(thickness(x, y + d) - thickness(x, y - d)) / (2.0 * d),
        )
        under = over = None
        if rib is not None:
            along = float(rib.height_m(y + d) - rib.height_m(y - d)) / (2.0 * d)
            under = Part(float(rib.height_m(y)), rib.wood, 0.5 * math.pi, (0.0, along))
        if bridge is not None:
            start, end = bridge.strip.ends_m
            grain = bridge.strip.grain_rad(min(max(middle_m, start), end))
            over = Part(bridge.height_m, bridge.wood, grain)
        return Place(
            float(thickness(x, y)),
            slope,
            under,
            over,
            glued=bridge is None or bridge.touches(middle_m),
            pins_kg_m2=bridge.pins_kg_m2 if bridge is not None else 0.0,
            crown=crown,
        )

    def _held(self, edge: str) -> list[tuple[int, np.ndarray]]:
        """Which fields are zero at which nodes."""
        nodes = self.mesh.nodes_of_edges(self.mesh.border)
        held = [(field, nodes) for field in EDGES[edge]]
        loose = np.array([not places[0].glued for places in self.places])
        if loose.any():
            glued = (self.bridge >= 0) & ~loose
            shared = np.intersect1d(self.mesh.nodes[loose], self.mesh.nodes[glued])
            held += [(field, shared) for field in range(UNDERSIDE, FIELDS)]
        return held

    # -- The bridges' tops -------------------------------------------------------------------------

    def onto_the_bridges(self, feet_m: np.ndarray, key: np.ndarray) -> np.ndarray:
        """The strings' places, (strings, points, 2), those moved that lie beside a bridge: its
        triangles have straight edges and follow its curve to a millimeter or so. They go toward the
        middle of all places with the same key."""
        feet = feet_m.copy()
        middle = np.array([feet[key == k].mean(axis=(0, 1)) for k in key])
        way = middle[:, None] - feet
        way /= np.maximum(np.linalg.norm(way, axis=2, keepdims=True), 1e-12)
        for step in range(round(BESIDE_M / MOVE_M) + 1):
            triangles, _, _ = self.mesh.locate(feet.reshape(-1, 2))
            beside = (self.bridge[triangles] < 0).reshape(feet.shape[:2])
            if not beside.any():
                return feet
            feet[beside] = (feet_m + (step + 1) * MOVE_M * way)[beside]
        strings = np.flatnonzero(beside.any(axis=1))
        raise ValueError(f"strings {strings.tolist()} press beside their bridge")

    def _tops_m(self, places_m: np.ndarray) -> np.ndarray:
        """The height z of the bridge's top at some places. One beside every bridge is refused."""
        triangles, _, _ = self.mesh.locate(places_m)
        if np.any(self.bridge[triangles] < 0):
            raise ValueError("a place that is not on a bridge")
        return np.array(
            [
                -0.5 * self.panel.thickness_m(x, y) - self.bridges[self.bridge[t]].height_m
                for (x, y), t in zip(places_m, triangles, strict=True)
            ]
        )

    def _springs(self, ties: Ties) -> Springs:
        """The ties as springs on the motion of the bridges' tops along their direction."""
        places = self.onto_the_bridges(ties.feet_m, ties.key).reshape(-1, 2)
        z_m = self._tops_m(places)
        weights = np.zeros((len(places), FIELDS))
        for part, moved, tilt, departure in zip(
            ties.direction, (U, V), (TILT_X, TILT_Y), (LAST_LEVEL, LAST_LEVEL + 1), strict=True
        ):
            weights[:, moved], weights[:, tilt], weights[:, departure] = part, part * z_m, part
        return Springs(places, weights, np.outer(ties.stiffness_n_m, ties.share).ravel())

    def top_rows(self, places_m: np.ndarray, direction: int) -> tuple[np.ndarray, np.ndarray]:
        """How the motion of the bridges' tops at some places follows from the model's unknowns x:
        for each place some unknowns and their weights, as Model.rows gives them. direction: 0 along
        the panel's grain, 1 across it, 2 down. A place beside every bridge is refused."""
        places_m = np.atleast_2d(places_m)
        z_m = self._tops_m(places_m)
        parts = [self.model.rows(places_m, (U, V, W)[direction])]
        parts.append(self.model.rows(places_m, LAST_LEVEL + direction))
        if direction < 2:
            unknowns, weights = self.model.rows(places_m, (TILT_X, TILT_Y)[direction])
            parts.append((unknowns, weights * z_m[:, None]))
        unknowns, weights = zip(*parts, strict=True)
        return np.hstack(unknowns), np.hstack(weights)

    # -- What hangs on the woods -------------------------------------------------------------------

    def _of_kinds(self, part: Callable[[Stack], np.ndarray]) -> list[np.ndarray]:
        """Some part of the stiffness C of every kind, the mean over its three places."""
        return [sum(part(s) for s in stacks) / len(stacks) for stacks in self._stacks]

    def loss_factors(self, values: np.ndarray, shapes: np.ndarray) -> np.ndarray:
        """How much of its energy each mode loses in the wood, per radian (overview). values and
        shapes: Model.modes_near's."""
        return self.model.energy_share(shapes, self._of_kinds(Stack.lost)) / values

    def share(
        self, values: np.ndarray, shapes: np.ndarray, wood: Wood, hangs_on: str
    ) -> np.ndarray:
        """How much of each mode's stiffness hangs on one stiffness of one wood. If that grows by
        1%, the mode's frequency grows by half this share of 1%."""
        part = self._of_kinds(lambda s: s.share(wood, hangs_on))
        return self.model.energy_share(shapes, part) / values
