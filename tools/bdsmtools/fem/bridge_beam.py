# -- FEM / Bridge beam: a piano's bridge as a curved beam of maple, before it is glued to anything -
# OBJECT:    one bridge: the curve it follows on the board, its wood and its cross-section, the
#            points at which the energies of anything on that curve are added up, and the functions
#            in which its own two rotations are written.
# INVARIANT: the curve is smooth, as a sawn bridge is, and passes by the landing points about as
#            close as they themselves lie to any smooth curve; t, n and z are a right-handed set of
#            unit vectors everywhere on it; the sum over the points integrates products of the
#            bridge's own functions exactly.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_a_sections_constants,
#            test_the_curve_passes_by_the_landing_points, test_own_functions_and_their_slopes and
#            test_the_frame_turns_as_the_curvature_says.
# SEE:       bridged_board.py (which glues it to the board); board_standin.py (the landing points);
#            ADR-0004 4.6 (why the bridge needs a body of its own, and where its sizes come from).
"""A piano's bridge as a beam: its curve, its wood, its section and its own functions.

The strings do not touch the soundboard. They pass over the bridge, a curved bar of maple glued to
the board, and push it. A bar 28 mm wide and 25 mm high is far stiffer than 9 mm of spruce. It
spreads the push of one string over its neighbours' places, and near the string the board can give
only as much as the bar does. This is most of what decides how fast the treble dies away (ADR-0004
4.6). So the bridge gets a body of its own here. The board has two: the bass bridge, tall and short,
and the long treble bridge.

The beam
--------
The bridge is long and slender, so a line and a cross-section describe it. The section is taken as
rigid: it can move and turn but not change its shape. At every place s [m] along the line there are
three directions,

    t   along the bridge, from the bass toward the treble
    n   across it in the plane of the board, n = z x t
    z   the board's normal, away from the strings (board_standin.py has the frame),

and because the line is curved, t and n turn: dt/ds = c n and dn/ds = -c t, with c(s) [1/m] the
curvature. Three small rotations [rad] say how the section stands:

    beta    about t: the bridge rocks across its length
    theta   about n: it bends up and down
    chi     about z: it bends sideways

This is Timoshenko's beam. An older one (Euler and Bernoulli's) keeps the section at right angles to
the line, so its rotation is the line's slope and nothing else. That holds for long waves. At 21.6
kHz a wave on the bridges is 5 cm long, and the treble bridge is half as high as that, the bass
bridge just as high. There shear through the height gives way too, and the old beam would be eleven
and almost forty times too stiff. So theta and chi are free, and the difference between them and the
slopes is the shear.

What it costs to deform it is for bridged_board.py, which knows how the foot of the bridge moves.

The curve
---------
The landing points of the keys come from their strings' lengths, as if every string began on one
straight line across the front of the piano (board_standin.landing_points). On a real piano they do
not: they begin at agraffes and at a bar, some millimetres before or behind such a line, and lengths
that somebody measured scatter besides. So the points zigzag, by some millimetres from key to key,
and between B2 and C3 they jump by 2.7 cm more than on either side. A real bridge does none of this:
it is sawn along a smooth curve.

So the line is a smoothing spline x(y) that passes by the points about as far as they scatter
(scatter_m), and half a millimetre from them at least. For the Steinway B's lengths that is 2.2 mm
on the bass bridge and 3 mm on the treble one, in the root mean square, and 14 mm at most, at B2.
The misses of neighbouring keys then have nothing to do with each other, so what the curve leaves
out is scatter, and it has a bridge's shape: bent one way and back, nowhere tighter than a radius of
half a metre. Told to pass at half a millimetre, it follows the scatter instead, to and fro 28 times
and with radii down to 6 cm. A string keeps its own length all the same; only its place on the wood
is the curve's. At both ends the line goes on straight, past the last key's point, by the overhang.

Adding up along the line
------------------------
The energies are integrals along s. The line is cut into panels of equal length, 4 mm, with four
Gauss points in each. That sum is exact for every polynomial up to the seventh degree in each panel,
and the shortest wave of the board, 2.5 cm, is nearly even over a panel.

The bridge's own functions
--------------------------
The board carries the bridge along: where the board goes, the foot goes. Only theta and chi are the
bridge's own. Each is a sum of cubic B-splines, smooth bumps of four panels' width, one per panel.
Bumps are local, so what happens at one string's place is described as finely as at any other. In a
panel the product of two bumps is a polynomial of the sixth degree, which the four points add up
exactly.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from numpy.polynomial.legendre import leggauss
from scipy.interpolate import BSpline, UnivariateSpline

# ==================================================================================================
# The wood and the section
# ==================================================================================================


@dataclass(frozen=True)
class Wood:
    """A bridge's wood, its grain along the bridge."""

    density_kg_m3: float
    youngs_pa: float  # E, along the grain
    shear_pa: float  # G, the mean of the two planes that hold the grain
    shear_correction: float  # kappa: the share of the section that carries the shear
    loss_factor: float  # eta: a mode of the bridge alone would have sigma = eta omega / 2


def sugar_maple() -> Wood:
    """Hard maple, at the moisture of a room (12%), from the Wood Handbook (Forest Products
    Laboratory): specific gravity 0.63 (on the dry mass, so 12% is added), modulus 12.6 GPa (from
    bending tests, which measure 10% too little), shear moduli 0.111 and 0.063 of it, Poisson's
    ratio 0.45. The shear correction is Cowper's for a rectangle. The loss is an estimate."""
    youngs = 1.10 * 12.6e9
    nu = 0.45
    return Wood(
        density_kg_m3=0.63 * 1.12 * 1000.0,
        youngs_pa=youngs,
        shear_pa=0.5 * (0.111 + 0.063) * youngs,
        shear_correction=10.0 * (1.0 + nu) / (12.0 + 11.0 * nu),
        loss_factor=0.01,
    )


@dataclass(frozen=True)
class PinSpec:
    """The bridge pins: two of steel for every string, driven into the cap. The string runs between
    them, bent a little to one side by the front one and back by the rear one, and ends at the front
    one. With ahead_m and diameter_m at zero it is as if there were none and the strings pressed on
    the bridge's middle line.

    A maker's sizes: numbers 6 to 10 are 2.0, 2.2, 2.5, 2.8 and 3.1 mm thick and 25 mm long
    (Wessell, Nickel & Gross, technicians.wessellnickelandgross.com, "Bridge Pins"). Of 25 mm,
    technicians leave 3 to 4 mm out of the wood. Which number stands on which bridge, and how far
    apart a string's two pins are, are estimates."""

    ahead_m: float = 0.009  # the front pin before the bridge's middle line, the rear one behind it
    diameter_m: tuple[float, float] = (0.0025, 0.0022)  # bass bridge: number 8, treble: number 7
    length_m: float = 0.025
    out_m: float = 0.0035  # so much of it stands out of the wood
    density_kg_m3: float = 7850.0  # steel's

    def mass_kg(self, bridge: int, wood: Wood) -> float:
        """What a pin on a bridge (0 bass, 1 treble) weighs more than the wood whose place it
        takes."""
        inside = wood.density_kg_m3 * (self.length_m - self.out_m)
        area = 0.25 * math.pi * self.diameter_m[bridge] ** 2
        return area * (self.density_kg_m3 * self.length_m - inside)


@dataclass(frozen=True)
class Section:
    """A bridge's rectangular cross-section. The strings lie on its top, the cap; its foot, the
    other face, is glued to the board."""

    width_m: float  # across the bridge
    height_m: float  # from the board's surface to the strings

    @property
    def area_m2(self) -> float:
        """A."""
        return self.width_m * self.height_m

    @property
    def inertia_n_m4(self) -> float:
        """I_n: the second moment of the area for bending up and down."""
        return self.width_m * self.height_m**3 / 12.0

    @property
    def inertia_z_m4(self) -> float:
        """I_z: the same for bending sideways."""
        return self.height_m * self.width_m**3 / 12.0

    @property
    def torsion_m4(self) -> float:
        """J: what the section opposes to being twisted (Saint-Venant's, by the usual fit for a
        rectangle with the half-sides a >= b: a b^3 (16/3 - 3.36 b/a (1 - b^4 / 12 a^4)))."""
        a = 0.5 * max(self.width_m, self.height_m)
        b = 0.5 * min(self.width_m, self.height_m)
        return a * b**3 * (16.0 / 3.0 - 3.36 * b / a * (1.0 - b**4 / (12.0 * a**4)))


# ==================================================================================================
# The curve
# ==================================================================================================


def scatter_m(x: np.ndarray) -> float:
    """How far the x [m] of keys side by side scatter about any smooth curve, in the root mean
    square. From one key to the next, the third differences of a smooth curve next to vanish (0.1 mm
    for a piano's), while errors e that know nothing of each other leave e_0 - 3 e_1 + 3 e_2 - e_3,
    whose mean square is 1 + 9 + 9 + 1 = 20 times theirs."""
    return math.sqrt(float(np.mean(np.diff(x, 3) ** 2)) / 20.0)


class BridgeCurve:
    """The line of one bridge on the board: from its arc length to its place and its directions, the
    points where integrals along it are taken, and the bridge's own functions.

    s [m] runs from 0 at the bass end, overhang included, to length_m at the treble end."""

    def __init__(
        self,
        name: str,
        points: np.ndarray,
        overhang_m: tuple[float, float],
        miss_rms_m: float | None = None,
        panel_m: float = 0.004,
    ) -> None:
        """name: "bass" or "treble". points: the landing points (P, 2) [m] of its keys, y ascending,
        four at least. overhang_m: how far it goes on past the first and the last of them.
        miss_rms_m: how far the smooth curve may pass by them; None: a fifth more than they scatter,
        for at the scatter itself a spline still follows some of it, but 0.5 mm at least.
        panel_m: a panel's length, about."""
        x, y = points[:, 0], points[:, 1]
        if miss_rms_m is None:
            miss_rms_m = max(0.0005, 1.2 * scatter_m(x))
        self.name = name
        self._x_of_y = UnivariateSpline(y, x, k=3, s=len(y) * miss_rms_m**2)
        self._y0, self._y1 = float(y[0]), float(y[-1])
        self._slope0 = float(self._x_of_y(self._y0, 1))
        self._slope1 = float(self._x_of_y(self._y1, 1))
        self.largest_miss_m = float(np.abs(self._x_of_y(y) - x).max())

        # Arc length against y, as a fine table with the straight ends included.
        lo = self._y0 - overhang_m[0] / math.hypot(1.0, self._slope0)
        hi = self._y1 + overhang_m[1] / math.hypot(1.0, self._slope1)
        self._y_table = np.linspace(lo, hi, 20001)
        ds = np.hypot(1.0, self._dx_dy(self._y_table))
        steps = 0.5 * (ds[1:] + ds[:-1]) * np.diff(self._y_table)
        self._s_table = np.concatenate([[0.0], np.cumsum(steps)])
        self.length_m = float(self._s_table[-1])

        # Four Gauss points in each panel: self.s, and self.weight [m], each point's share of the
        # length.
        self.panels = max(1, round(self.length_m / panel_m))
        self._edges = np.linspace(0.0, self.length_m, self.panels + 1)
        g, gw = leggauss(4)
        half = 0.5 * np.diff(self._edges)[:, None]
        middle = 0.5 * (self._edges[1:] + self._edges[:-1])[:, None]
        self.s = (middle + half * g).ravel()
        self.weight = (half * gw).ravel()

    # -- Place and directions ----------------------------------------------------------------------

    def _dx_dy(self, y: np.ndarray) -> np.ndarray:
        """The curve's slope; past the last string at either end, that string's."""
        d = self._x_of_y(np.clip(y, self._y0, self._y1), 1)
        return np.where(y < self._y0, self._slope0, np.where(y > self._y1, self._slope1, d))

    def arc_at(self, y: np.ndarray) -> np.ndarray:
        """The arc length s [m] at which the bridge is at y [m]: where a string at y lands. A y
        beyond the bridge's ends is refused: such a string would stand beside the wood."""
        if np.any((y < self._y_table[0]) | (y > self._y_table[-1])):
            raise ValueError(f"the {self.name} bridge does not reach y = {y} m")
        return np.interp(y, self._y_table, self._s_table)

    def place(self, s: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """The points (x, y) [m] of the board at the arc lengths s."""
        y = np.interp(s, self._s_table, self._y_table)
        x = self._x_of_y(np.clip(y, self._y0, self._y1))
        x = np.where(y < self._y0, x + self._slope0 * (y - self._y0), x)
        x = np.where(y > self._y1, x + self._slope1 * (y - self._y1), x)
        return x, y

    def frame(self, y: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """t and n, arrays (points, 2) of their x and y parts, and the curvature c [1/m], at y."""
        d = self._dx_dy(y)
        inside = (y >= self._y0) & (y <= self._y1)
        d2 = np.where(inside, self._x_of_y(np.clip(y, self._y0, self._y1), 2), 0.0)
        q = np.hypot(1.0, d)
        t = np.stack([d / q, 1.0 / q], axis=1)
        n = np.stack([-t[:, 1], t[:, 0]], axis=1)  # z x t
        # The angle of t against y grows by d2 / q^2 per y, that is d2 / q^3 per s, toward +x; n
        # points toward -x. Hence the sign in dt/ds = c n.
        return t, n, -d2 / q**3

    # -- The bridge's own functions ----------------------------------------------------------------

    @property
    def own_count(self) -> int:
        """How many functions theta has, and chi as many: the panels and three more."""
        return self.panels + 3

    def own_functions(self, s: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """The cubic B-splines at the arc lengths s, and their slopes [1/m]: two arrays
        (points, own_count). At every s the functions add up to 1."""
        knots = np.concatenate([[0.0] * 3, self._edges, [self.length_m] * 3])
        spline = BSpline(knots, np.eye(self.own_count), 3)
        # The last knot belongs to no panel: a string that lands on the very end is taken just
        # before it.
        s = np.clip(s, 0.0, self.length_m * (1.0 - 1e-15))
        return spline(s), spline.derivative()(s)
