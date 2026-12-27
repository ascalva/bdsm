# -- Body / Stack: what lies on what at one place of a soundboard ----------------------------------
# OBJECT:    the pile of layers at one place of a soundboard, bridge, panel and rib, with the fields
#            that say how it can move: five for the panel, and more where a rib or a bridge is.
# INVARIANT: a board that is only moved or tilted as a whole is strained nowhere, however thick and
#            high its parts are and however they slope; a field has the same number at every place.
# ENFORCED:  structural (ribs and bridges have their departure from the panel's motion as fields:
#            overview); test: tests/python/test_body_layers.py.
# SEE:       layers.py (fields, profiles, and the two matrices); soundboard.py (which place has
#            what); ADR-0010 3.2 and appendix A.2.
"""The layers of a soundboard.

At most three layers lie on each other. Heights z count from the middle of the panel, and grow away
from the strings:

              the strings
            ==============        z = -h/2 - H    the bridge's top
            |   bridge   |
       -----------------------    z = -h/2
              panel               z = 0
       -----------------------    z = +h/2
            |    rib     |
            ==============        z = +h/2 + H    the rib's back

    h   thickness of the panel        H   height of the rib or of the bridge

The panel is a thick plate with the five fields of layers.py: the displacements u, v, w along x, y,
z, and the tilts b_x, b_y.

How a rib or a bridge moves
---------------------------
If it only went on as the panel does, a point of it at the height z would move by

    u + z b_x ,     v + z b_y ,     w .

A part that is as high as it is wide does not only that: it is squeezed, and its cross-sections do
not stay straight. So it gets fields of its own, its *departures* from the panel's motion in each of
the three directions, at q levels. These divide its height evenly, and the last one is its far side.
At the glue there is no departure. Between the levels it is the polynomial of degree q through all
of them, q = 2 for a rib and 3 for a bridge, whose top the strings also push to the side.

Why not simply the displacements at the levels? Where a part is equally high everywhere, that would
be the same. But the ribs of a grand get lower toward their ends. Neighboring triangles of the mesh
share the numbers of their common nodes, and there a level lies at one height in the one and at
another in the other. When the board is tilted, the displacement along x differs between the two
heights, so no shared number fits both, and a mere tilt would bend the ribs. Departures are zero
then, at whatever height.

Levels that slope
-----------------
Let N_k(z) be the polynomial that is 1 at level k and 0 at the others. A level at the share t of the
height, 0 at the glue and 1 at the far side, lies at

    z = s (h/2 + t H) ,        s = +1 for a rib, -1 for a bridge.

If h and H change along x, it lies elsewhere one step further. At a height that stays the same, N_k
therefore changes from place to place, by

    dN_k/dx = -s (1/2 dh/dx + t dH/dx) N_k'(z) ,        t = (s z - h/2) / H ,

and the same along y. The strains contain these slopes (layers.py).

Two particulars
---------------
In some grands a curved piece joins the two bridges and passes over the panel *without touching it*.
Its underside is free, so it has a departure of its own there, three fields more.

Every string is held on the bridge by steel *pins*, thin and many. They hardly make it stiffer, but
heavier. A pin is 25 mm long and stands out by 8, so its middle lies 4 to 5 mm below the bridge's
top. A layer of the same weight, spread over the top 10 mm, has its middle there too.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from numpy.polynomial import polynomial as poly

from bdsmtools.body.layers import (
    HEIGHT,
    ONE,
    Field,
    Layer,
    Profile,
    Weight,
    section,
    stiffness,
    through,
)
from bdsmtools.body.wood import Wood

# The fields' numbers, the same at every place of the board. A rib or a bridge has three for each of
# its levels, along x, y and z, beginning with the level next to the panel.
U, V, W, TILT_X, TILT_Y = range(5)  # the panel's
RIB = 5
RIB_LEVELS = 2  # q of the overview
BRIDGE = RIB + 3 * RIB_LEVELS
BRIDGE_LEVELS = 3
UNDERSIDE = BRIDGE + 3 * BRIDGE_LEVELS  # of a bridge that passes over the panel
FIELDS = UNDERSIDE + 3
COMPONENT = (0, 1, 2, 0, 1) + (0, 1, 2) * (1 + RIB_LEVELS + BRIDGE_LEVELS)  # x, y or z, by number

PIN_DEPTH_M = 0.010  # over which the pins' weight is spread


@dataclass(frozen=True)
class Part:
    """A rib or a bridge at one place."""

    height_m: float
    wood: Wood
    angle_rad: float  # its grain runs along (cos, sin) of this
    slope: tuple[float, float] = (0.0, 0.0)  # how fast the height changes along x and y, m per m


@dataclass(frozen=True)
class Place:
    """What there is at one place of the board."""

    thickness_m: float  # of the panel
    slope: tuple[float, float] = (0.0, 0.0)  # how fast that changes along x and y, m per m
    rib: Part | None = None
    bridge: Part | None = None
    glued: bool = True  # False: the bridge passes over the panel without touching it
    pins_kg_m2: float = 0.0  # weight of the bridge's pins, per area of the bridge
    crown: tuple[float, float] = (0.0, 0.0)  # how fast the panel's middle climbs along x and y


@dataclass(frozen=True)
class Stack:
    """The pile at one place: its layers from the panel outward, and the fields that move them."""

    numbers: tuple[int, ...]  # of the fields, rising
    fields: tuple[Field, ...]
    pile: tuple[Layer | Weight, ...]
    crown: tuple[float, float] = (0.0, 0.0)  # the slope of the board there (layers.py)

    def section(self) -> tuple[np.ndarray, np.ndarray]:
        """The stiffness C and the mass m of a square meter (layers.py)."""
        return section(self.fields, self.pile, self.crown)

    def share(self, wood: Wood, hangs_on: str) -> np.ndarray:
        """The part of C that hangs on one stiffness of one of the woods (wood.py)."""
        laws = {
            number: layer.law(hangs_on)
            for number, layer in enumerate(self.pile)
            if isinstance(layer, Layer) and layer.wood == wood
        }
        return stiffness(self.fields, self.pile, laws, self.crown)

    def lost(self) -> np.ndarray:
        """The part of C that the woods lose: in each radian of a vibration g, g^T C' g of the
        energy in it turns into heat. Each stiffness of each wood has its loss factor."""
        laws = {
            number: sum(factor * layer.law(name) for name, factor in layer.wood.loss.items())
            for number, layer in enumerate(self.pile)
            if isinstance(layer, Layer) and layer.wood.loss
        }
        return stiffness(self.fields, self.pile, laws, self.crown)


def _on_a_slope(
    level: tuple[float, ...], side: int, half_m: float, part: Part, slope: tuple[float, float]
) -> Profile:
    """The profile N_k of a level, with its slopes along x and y (overview, "Levels that slope").

    level: N_k's coefficients. half_m: h/2. slope: how fast the panel's thickness changes."""
    share = (-half_m / part.height_m, side / part.height_m)  # t, as a polynomial in z
    along = []
    for of_panel, of_part in zip(slope, part.slope, strict=True):
        surface = poly.polyadd((0.5 * of_panel,), of_part * np.array(share))
        along.append(tuple(-side * poly.polymul(surface, poly.polyder(level))))
    return Profile(level, *along)


def stack(place: Place, wood: Wood, angle_rad: float = 0.0) -> Stack:
    """The pile at a place of the board whose panel is of this wood, its grain along (cos, sin) of
    the angle."""
    half_m = 0.5 * place.thickness_m
    pile: list[Layer | Weight] = [Layer(-half_m, half_m, wood, angle_rad, thin=True)]
    on_panel = {U: ONE, V: ONE, W: ONE, TILT_X: HEIGHT, TILT_Y: HEIGHT}
    profiles = {number: {0: profile} for number, profile in on_panel.items()}

    for part, side, first, levels in (
        (place.rib, 1, RIB, RIB_LEVELS),
        (place.bridge, -1, BRIDGE, BRIDGE_LEVELS),
    ):
        if part is None:
            continue
        glue_m, far_m = side * half_m, side * (half_m + part.height_m)
        bottom_m, top_m = min(glue_m, far_m), max(glue_m, far_m)
        moves = dict(on_panel)  # the panel's motion goes on through the part
        shapes = through(np.linspace(glue_m, far_m, levels + 1))
        for k, shape in enumerate(shapes):
            if k == 0 and (side > 0 or place.glued):
                continue  # no departure at the glue
            number = first + 3 * (k - 1) if k > 0 else UNDERSIDE
            profile = _on_a_slope(shape, side, half_m, part, place.slope)
            moves.update({number + c: profile for c in range(3)})
        layers: list[Layer | Weight] = [Layer(bottom_m, top_m, part.wood, part.angle_rad)]
        if side < 0 and place.pins_kg_m2 > 0.0:
            # In the same place as the wood around them, so they move as it does.
            density = place.pins_kg_m2 / PIN_DEPTH_M
            layers.append(Weight(far_m, far_m + PIN_DEPTH_M, density))
        for layer in layers:
            for number, profile in moves.items():
                profiles.setdefault(number, {})[len(pile)] = profile
            pile.append(layer)

    numbers = tuple(sorted(profiles))
    fields = tuple(Field(COMPONENT[number], profiles[number]) for number in numbers)
    return Stack(numbers, fields, tuple(pile), place.crown)
