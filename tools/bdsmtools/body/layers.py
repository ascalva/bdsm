# -- Body / Layers: from a pile of wood to the numbers of a flat element ---------------------------
# OBJECT:    how a pile of layers, one on the other, resists being bent, sheared and stretched, and
#            how heavy it is, as two small matrices for every square meter of it. They act on the
#            *fields*: a few functions of the place in the plane, each of which moves the pile in a
#            way of its own through the height.
# INVARIANT: both matrices are symmetric; no motion of the fields gives energy (the stiffness has no
#            eigenvalue below zero), and one that moves every layer by the same amount costs none.
# ENFORCED:  structural (each is a sum of B^T D B, or of a density times an outer product, with
#            weights above zero); test: tests/python/test_body_layers.py.
# SEE:       wood.py (D); stack.py (the piles that a soundboard has); triangle.py and model.py (what
#            the fields are in the plane); ADR-0010 3.2 and appendix A.
"""Layers of wood, seen from above.

A soundboard is some 8 mm thick and well over a meter wide, with ribs and bridges a few centimeters
high on it. To cut all of it into solid bricks would take millions of them. But how things move
through the height is simple, so that is settled here beforehand, and what is left is a problem in
the plane (x, y).

Fields
------
The displacement of a point at the height z has three components, c = x, y or z. It is written as

    u_c(x, y, z) = sum over the fields a of component c:  phi_a(z) f_a(x, y)

    f_a     a *field*: a function in the plane that has to be found, such as "how far the middle of
            the board has moved up", or "how much its cross-section is tilted"
    phi_a   its *profile*: how the pile moves with it at the height z, a polynomial for each layer,
            given beforehand; zero in the layers that the field does not move

A thick plate has five fields. Three move the whole of it along x, y and z (phi = 1), and two tilt
its cross-sections (phi = z, along x and y). They are plate_fields().

A profile may change from place to place too, if it belongs to a layer whose height does. Then its
slopes at a fixed height, d phi/dx and d phi/dy, are polynomials as well (stack.py has such).

Strain
------
The six strains of wood.py follow from the displacement's slopes, for instance

    e_xx = du_x/dx = phi df/dx + (d phi/dx) f ,      g_xz = du_x/dz + du_z/dx = phi' f + phi df/dx .

So at every height they are a matrix B(z) times the list g of all fields with their slopes,

    g = (f_1, df_1/dx, df_1/dy,  f_2, df_2/dx, ...) ,      e = B(z) g .

A crown
-------
A soundboard is not quite flat: its middle surface z = c(x, y) is a very shallow dome, a few
millimeters high over more than a meter. A piece of it that climbs by dc/dx per meter gets longer
when its upper end moves up further than its lower one. So the strains in the plane also contain
the slopes of the motion up and down, each times the slope that the surface has there:

    e_xx = du_x/dx + dc/dx du_z/dx ,      e_yy = du_y/dy + dc/dy du_z/dy ,
    g_xy = du_x/dy + du_y/dx + dc/dx du_z/dy + dc/dy du_z/dx .

That is the theory of shallow shells (Marguerre 1938). It leaves out the squares of the slopes, here
a few thousandths. A crowned board can't move up and down as a whole without being stretched.

Energy
------
With the stress D e of wood.py, a square meter of the pile holds the elastic energy 1/2 g^T C g, and
if the fields move with the velocities v, the kinetic energy 1/2 v^T m v. With F fields,

    C    = integral over z of B^T D B                                          (3 F x 3 F)
    m_ab = integral over z of density phi_a phi_b, for fields of one component     (F x F)

In every layer the integrands are polynomials, so a Gauss rule with enough points is exact.

Two laws for a layer
--------------------
A *thin* layer is a board on which nothing presses: its stress across is zero, and it takes
whatever thickness that asks for (wood.py). Its cross-sections stay straight, so the shear in it is
the same at all heights, where it really is a parabola, zero at both faces. The factor 5/6 on its
shear stiffness makes the energy right. That is the usual theory of thick plates, Mindlin's.

A *solid* layer has fields enough to choose its own motion through the height, so it gets the full
law and no factor.
"""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass, field

import numpy as np
from numpy.polynomial import polynomial as poly

from bdsmtools.body.wood import XX, XY, XZ, YY, YZ, ZZ, Wood, turned

SHEAR_FACTOR = 5.0 / 6.0  # of a thin layer (overview, "Two laws for a layer")
GAUSS_POINTS = 6  # through each layer: exact for products of degree 11, more than any here has


# ==================================================================================================
# What a pile is made of
# ==================================================================================================


@dataclass(frozen=True)
class Layer:
    """A layer of wood between two heights."""

    bottom_m: float
    top_m: float  # above the bottom
    wood: Wood
    angle_rad: float = 0.0  # its grain runs along (cos, sin) of this in the plane
    thin: bool = False  # which of the overview's two laws it follows

    @property
    def density_kg_m3(self) -> float:
        """Its wood's."""
        return self.wood.density_kg_m3

    def law(self, hangs_on: str | None = None) -> np.ndarray:
        """D, from strains to stresses in the board's axes [Pa], (6, 6). With the name of one of the
        wood's STIFFNESSES only the share of it that hangs on that one (wood.py)."""
        wood = self.wood
        d = wood.share(hangs_on, self.thin) if hangs_on else wood.stiffness(self.thin)
        if self.thin:
            d[[YZ, XZ], [YZ, XZ]] *= SHEAR_FACTOR
        return turned(d, self.angle_rad)


@dataclass(frozen=True)
class Weight:
    """A layer that is only heavy, such as the steel pins in a bridge's top. It lies in the same
    place as a layer of wood and moves with that."""

    bottom_m: float
    top_m: float
    density_kg_m3: float


@dataclass(frozen=True)
class Profile:
    """How one field moves one layer: phi(z), and its slopes along x and y at a fixed height. All
    are polynomials in z [m], as their coefficients with the constant first."""

    value: tuple[float, ...]
    along_x: tuple[float, ...] = (0.0,)
    along_y: tuple[float, ...] = (0.0,)


ONE = Profile((1.0,))  # moves all heights alike
HEIGHT = Profile((0.0, 1.0))  # moves by the height: tilts the cross-section


@dataclass(frozen=True)
class Field:
    """One field: which component of the displacement it is a part of, and its profile in each of
    the layers that it moves, by the layer's number in the pile."""

    component: int  # 0, 1, 2: along x, y, z
    profiles: dict[int, Profile] = field(default_factory=dict)


def plate_fields(layer: int = 0) -> list[Field]:
    """The five fields of a thick plate that is one layer, its middle at the height 0: moved along
    x, y and z, and tilted along x and y."""
    moved = [Field(c, {layer: ONE}) for c in range(3)]
    return moved + [Field(c, {layer: HEIGHT}) for c in range(2)]


def through(heights_m: Sequence[float]) -> list[tuple[float, ...]]:
    """For each of some heights the polynomial that is 1 there and 0 at all others (Lagrange's), as
    coefficients: the profiles of a layer whose displacement is given at these heights."""
    out = []
    for k, z in enumerate(heights_m):
        others = [x for i, x in enumerate(heights_m) if i != k]
        zero_there = poly.polyfromroots(others)
        out.append(tuple(zero_there / poly.polyval(z, zero_there)))
    return out


# ==================================================================================================
# The two matrices
# ==================================================================================================


def strains(
    fields: Sequence[Field],
    layer: int,
    z_m: np.ndarray,
    crown: tuple[float, float] = (0.0, 0.0),
) -> tuple[np.ndarray, np.ndarray]:
    """At some heights of one layer: B, (heights, 6, 3 F), the strains per field and slope
    (overview), and the profiles phi, (heights, F). crown: the slopes dc/dx and dc/dy."""
    b = np.zeros((len(z_m), 6, 3 * len(fields)))
    phi = np.zeros((len(z_m), len(fields)))
    for a, f in enumerate(fields):
        profile = f.profiles.get(layer)
        if profile is None:
            continue
        p = phi[:, a] = poly.polyval(z_m, profile.value)
        through_height = poly.polyval(z_m, poly.polyder(profile.value))
        p_x, p_y = (poly.polyval(z_m, x) for x in (profile.along_x, profile.along_y))
        # The slope of phi f along x, over (f, df/dx, df/dy), and along y.
        o = 3 * a

        def slope_x(
            strain: int, times: float = 1.0, o: int = o, p: np.ndarray = p, p_x: np.ndarray = p_x
        ) -> None:
            b[:, strain, o] += times * p_x
            b[:, strain, o + 1] += times * p

        def slope_y(
            strain: int, times: float = 1.0, o: int = o, p: np.ndarray = p, p_y: np.ndarray = p_y
        ) -> None:
            b[:, strain, o] += times * p_y
            b[:, strain, o + 2] += times * p

        if f.component == 0:
            slope_x(XX)
            slope_y(XY)
            b[:, XZ, o] += through_height
        elif f.component == 1:
            slope_y(YY)
            slope_x(XY)
            b[:, YZ, o] += through_height
        else:
            b[:, ZZ, o] += through_height
            slope_x(XZ)
            slope_y(YZ)
            slope_x(XX, crown[0])
            slope_y(YY, crown[1])
            slope_y(XY, crown[0])
            slope_x(XY, crown[1])
    return b, phi


def _heights(layer: Layer | Weight) -> tuple[np.ndarray, np.ndarray]:
    """The Gauss points through a layer [m], and how much of its thickness each stands for [m]."""
    at, share = np.polynomial.legendre.leggauss(GAUSS_POINTS)
    half = 0.5 * (layer.top_m - layer.bottom_m)
    return 0.5 * (layer.top_m + layer.bottom_m) + half * at, half * share


def stiffness(
    fields: Sequence[Field],
    pile: Sequence[Layer | Weight],
    laws: dict[int, np.ndarray],
    crown: tuple[float, float] = (0.0, 0.0),
) -> np.ndarray:
    """C of the overview, (3 F, 3 F), from the laws D of the layers that have one, by their numbers
    in the pile. Its units are N/m, N and N m, as its fields are lengths or angles."""
    total = np.zeros((3 * len(fields), 3 * len(fields)))
    for number, d in laws.items():
        z_m, share_m = _heights(pile[number])
        b, _ = strains(fields, number, z_m, crown)
        total += np.einsum("q,qia,ij,qjb->ab", share_m, b, d, b, optimize=True)
    return total


def mass(fields: Sequence[Field], pile: Sequence[Layer | Weight]) -> np.ndarray:
    """m of the overview, (F, F), in kg/m^2, kg/m and kg, as the fields are lengths or angles."""
    component = np.array([f.component for f in fields])
    total = np.zeros((len(fields), len(fields)))
    for number, layer in enumerate(pile):
        z_m, share_m = _heights(layer)
        _, phi = strains(fields, number, z_m)
        total += np.einsum("q,qa,qb->ab", share_m * layer.density_kg_m3, phi, phi)
    return total * (component[:, None] == component[None, :])


def section(
    fields: Sequence[Field],
    pile: Sequence[Layer | Weight],
    crown: tuple[float, float] = (0.0, 0.0),
) -> tuple[np.ndarray, np.ndarray]:
    """C and m of a pile: its stiffness by its own woods, and its mass."""
    laws = {number: x.law() for number, x in enumerate(pile) if isinstance(x, Layer)}
    return stiffness(fields, pile, laws, crown), mass(fields, pile)
