# -- FEM / Sheet functions: how the soundboard stretches in its own plane --------------------------
# OBJECT:    the board as a flat elastic sheet glued into its rim: functions of the place of which
#            every way that it can stretch is made, up to a frequency, when the feet of the bridges
#            pull on it.
# INVARIANT: every function has the modal mass 1 kg and shares no kinetic energy with another; with
#            the matrix `stiffness` they give the sheet's strain energy, which is never negative;
#            at rest, and as far as its higher modes go with the square of the frequency, the
#            sheet gives to the feet as it does with all its modes up to the tail's end.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_sheet_functions_and_their_energies,
#            test_a_sheet_in_its_rim (against another sum of functions),
#            test_the_sheet_gives_to_a_pull_along_a_line (against a closed form, at rest and not).
# SEE:       plate_functions.py (the same board, bending); bridged_board.py (the bridges on it);
#            ADR-0004 4.6 and its question 8 (the glue line).
"""The soundboard stretching in its own plane: building blocks for the glue line of the bridges.

When a bridge bends, its foot wants to get longer here and shorter there, and the board it is glued
to has to stretch with it, or hold it back. That decides how stiff the bridge is: held back
completely, it bends together with the board as one bar, five to seven times as stiff as by itself.
A board is far stiffer against being stretched than against being bent, but not infinitely so. This
module has the board as a sheet that does nothing but stretch.

The sheet
---------
A point of the board's middle plane moves in the plane by (u, v) [m], along x (the grain) and along
y (across it). Per area the sheet stores

    U = 1/2 [ A_11 u_x^2 + 2 A_12 u_x v_y + A_22 v_y^2 + A_66 (u_y + v_x)^2 ]          [J/m^2]
    T = 1/2 rho h (u_t^2 + v_t^2)

    A_11 = E_x h / d,  A_12 = nu_xy E_y h / d,  A_22 = E_y h / d + E_x h_r,  A_66 = G_xy h  [N/m]
    d    = 1 - nu_xy^2 E_y / E_x
    h_r  = the ribs' section per width of the board, as a thickness; their grain runs along y
    rho h, the mass per area, with the ribs', as in board_standin.py

The moduli are the wood's own. The plate's bending has others (PlateSpec): those make up for ribs
and an outline that the rectangle does not have.

Products of sines
-----------------
If an edge holds the sheet at a right angle to itself and lets it slide along itself, so that u = 0
at x = 0 and x = a and v = 0 at y = 0 and y = b, each mode is a product,

    u = U sin(kx x) cos(ky y),    v = V cos(kx x) sin(ky y),    kx = i pi / a,  ky = j pi / b,

with a symmetric problem in the two numbers (U, V) for each pair (i, j),

    [ A_11 kx^2 + A_66 ky^2     (A_12 + A_66) kx ky   ]
    [ (A_12 + A_66) kx ky       A_66 kx^2 + A_22 ky^2 ]     against the mass rho h,

and so two modes for each pair. With j = 0 only u is left, with i = 0 only v. These, up to the limit
in frequency, are the first of the functions.

The rim
-------
A real board is glued to its rim and cannot slide along it either. A spring of kappa [N/m per metre
of edge] along the edges does that: it adds

    1/2 kappa ( int v^2 dy at x = 0 and x = a  +  int u^2 dx at y = 0 and y = b )

to the strain energy, and kappa is so large that hardly any sliding is left. It mixes the products
of sines, so the matrix `stiffness` is not diagonal. (On its own the slide would matter only around
1 kHz, where the sheet's lowest modes are: the bridge gives sideways up to twice or half as much
there, and up and down the same within half a percent.)

What the higher modes give
--------------------------
The sheet's waves are long, some 20 cm at 5 kHz. A pull that changes every few centimetres along a
bridge meets the sheet far below the resonances of modes with such short waves, and those, tens of
thousands of them, give a little each, like springs. Without them the sheet would be much too stiff.
To take them all as coordinates would make the board's problem several times as large.

So they are taken together. The bridges can pull only along their feet, and the rim only along the
edges. Take a number of pulls that can make up any other: smooth bumps of force, one next to the
other along the feet, along x and along y, and sines along the edges. Let the sheet answer to each
at rest, and keep of the answer the part of the modes n above the limit,

    f_k = sum_n (F_nk / omega_n^2) (u_n, v_n),    F_nk = the work of the pull k on the mode n.

Two such shapes share the strain energy sum_n F_nk F_nl / omega_n^2 and the kinetic energy
sum_n F_nk F_nl / omega_n^4 (per unit rates). Mixed in the right way they become as many shapes that
share neither, each with 1 kg. These are the further functions. None of them shares anything with
the modes below the limit, but for what the rim's spring adds. With them the answer at rest to every
such pull is right, and since they have the higher modes' mass too, so is its first change with the
frequency.

The sum over n ends at a wavenumber, the tail's end. A foot is as wide as its bridge, and a force
spread evenly over the width b hardly reaches waves shorter than b: beyond 400 rad/m a foot of 28 mm
finds 0.1% of what the sheet gives to a pull that changes slowly along the bridge, over 17 cm and
more, and 0.5% where it changes within 7 cm. For a line without width, what lies beyond a
wavenumber k would shrink only as 1 / k.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np
from scipy.linalg import eigh, svd

from bdsmtools.fem.board_standin import PlateSpec, rigidities

# ==================================================================================================
# What the sheet is made of
# ==================================================================================================


@dataclass(frozen=True)
class Stretch:
    """How the board's wood resists being stretched, and how its rim holds it. The moduli are Sitka
    spruce's own (literature scale), as thick plates' are in plate_functions.ThicknessShear: not
    shares of PlateSpec's, which stand for more than the wood."""

    youngs_x_pa: float = 11.0e9  # E_x, along the grain; also the ribs', whose grain runs along y
    youngs_y_pa: float = 0.8e9  # E_y
    shear_xy_pa: float = 0.7e9  # G_xy
    rim_pa: float = 1.0e12  # kappa: the sheet's own stiffness at the shortest waves is 1e9


@dataclass(frozen=True)
class SheetRigidities:
    """The constants of the sheet's energies (overview)."""

    a_11: float  # [N/m]
    a_12: float
    a_22: float  # the ribs included
    a_66: float
    rho_h: float  # mass per area, the ribs included [kg/m^2]


def sheet_rigidities(p: PlateSpec, stretch: Stretch) -> SheetRigidities:
    """The sheet's constants. Its size, its thickness, its mass and its ribs are the plate p's."""
    h = p.thickness_m
    d = 1.0 - p.poisson_xy**2 * stretch.youngs_y_pa / stretch.youngs_x_pa
    # The ribs are wood of the plate's kind, so their share of the mass is their section's too.
    ribs = (p.rib_mass_factor - 1.0) * h
    return SheetRigidities(
        a_11=stretch.youngs_x_pa * h / d,
        a_12=p.poisson_xy * stretch.youngs_y_pa * h / d,
        a_22=stretch.youngs_y_pa * h / d + stretch.youngs_x_pa * ribs,
        a_66=stretch.shear_xy_pa * h,
        rho_h=rigidities(p).rho_h,
    )


# ==================================================================================================
# The products of sines
# ==================================================================================================


@dataclass(frozen=True)
class _Products:
    """Modes of the sheet that slides along its edges, one entry each."""

    i: np.ndarray  # int, half-waves along x
    j: np.ndarray  # int, along y
    u: np.ndarray  # U [1/sqrt(kg)]
    v: np.ndarray  # V
    omega2: np.ndarray  # [1/s^2]

    def pick(self, which: np.ndarray) -> _Products:
        """Those with the indices which."""
        return _Products(*(c[which] for c in (self.i, self.j, self.u, self.v, self.omega2)))


def _products(r: SheetRigidities, a: float, b: float, k_max: float) -> _Products:
    """All of them with a wavenumber up to k_max [rad/m], by the overview's 2 x 2 problem."""
    i, j = np.meshgrid(
        np.arange(int(k_max * a / math.pi) + 1), np.arange(int(k_max * b / math.pi) + 1)
    )
    i, j = i.ravel(), j.ravel()
    kx, ky = i * math.pi / a, j * math.pi / b
    keep = (kx**2 + ky**2 <= k_max**2) & (i + j > 0)
    i, j, kx, ky = i[keep], j[keep], kx[keep], ky[keep]
    k = np.empty((len(i), 2, 2))
    k[:, 0, 0] = r.a_11 * kx**2 + r.a_66 * ky**2
    k[:, 1, 1] = r.a_66 * kx**2 + r.a_22 * ky**2
    k[:, 0, 1] = k[:, 1, 0] = (r.a_12 + r.a_66) * kx * ky
    w2, vec = np.linalg.eigh(k / r.rho_h)
    # Over the plate sin^2 cos^2 adds up to a b / 4, and to a b / 2 where one factor is 1.
    alone = (i == 0) | (j == 0)
    vec = vec / np.sqrt(r.rho_h * a * b * np.where(alone, 0.5, 0.25))[:, None, None]
    parts = []
    for kind in range(2):
        u, v = vec[:, 0, kind], vec[:, 1, kind]
        # With an index at zero one of the two vectors is a motion that is not there: along y for
        # j = 0, along x for i = 0.
        there = np.where(j == 0, np.abs(u) > np.abs(v), (i > 0) | (np.abs(v) > np.abs(u)))
        parts.append((i[there], j[there], u[there], v[there], w2[there, kind]))
    return _Products(*(np.concatenate(c) for c in zip(*parts, strict=True)))


# ==================================================================================================
# The functions
# ==================================================================================================


@dataclass(frozen=True)
class Pulls:
    """The bumps of force with which the bridges' feet can pull (overview), each as forces at points
    of the board. Every one of them is taken twice, along x and along y."""

    x: np.ndarray  # [m], the points of all bumps
    y: np.ndarray
    at: list[np.ndarray]  # per bump, which of the points it pulls at
    force: list[np.ndarray]  # per bump, the force at each of them, to any scale


@dataclass(frozen=True)
class SheetFields:
    """What every sheet function does at some points: arrays of (points, functions). For a function
    whose coordinate is q [m sqrt(kg)] the board's middle plane moves by u q along x and by v q
    along y; the letter after the underscore is a derivative."""

    u: np.ndarray
    v: np.ndarray
    u_x: np.ndarray
    u_y: np.ndarray
    v_x: np.ndarray
    v_y: np.ndarray


class SheetFunctions:
    """The sheet's functions: the products of sines up to a frequency, sorted by frequency, and then
    the further ones, its answers to the feet's and the rim's pulls."""

    def __init__(
        self,
        p: PlateSpec,
        stretch: Stretch,
        limit_hz: float,
        feet: Pulls | None = None,
        tail_rad_per_m: float = 400.0,
    ) -> None:
        """limit_hz: the products of sines go up to here. feet: how the bridges can pull; without
        them only the rim does. tail_rad_per_m: up to which wavenumber the higher modes answer."""
        r = sheet_rigidities(p, stretch)
        self._a, self._b = p.length_x_m, p.width_y_m
        limit = 2.0 * math.pi * limit_hz
        # The slowest waves are the shortest: the largest wavenumber of any mode below the limit.
        k_limit = limit / math.sqrt(min(r.a_11, r.a_22, r.a_66) / r.rho_h)
        every = _products(r, self._a, self._b, max(1.1 * k_limit, tail_rad_per_m))
        self._shape = int(every.i.max()) + 1, int(every.j.max()) + 1
        low = np.flatnonzero(every.omega2 <= limit**2)
        order = np.lexsort((every.j[low], every.i[low], every.omega2[low]))
        self._low = every.pick(low[order])
        high = every.pick(np.flatnonzero(every.omega2 > limit**2))

        # The rim pulls in sines as short as the shortest waves below the limit. Its pull at an edge
        # x = 0 or x = a reaches the modes with the same j, at both edges with the same sign for
        # even i and with opposite signs for odd i; the edges along x likewise. So a row for every j
        # and parity of i, and for every i and parity of j, has all of the sliding.
        k_rim = max(k_limit, 50.0)
        self._sines = int(k_rim * self._b / math.pi), int(k_rim * self._a / math.pi)
        pulls = [self._along_rim(high).T]
        if feet is not None:
            pulls.append(self._work(high, feet))
        w2, part = _answers(high, np.concatenate(pulls, axis=1))

        # Per pair (i, j) what each further function does along x and along y, both of the pair's
        # modes added up: (i, j, function).
        shape = (*self._shape, len(w2))
        self._further_u, self._further_v = np.zeros(shape), np.zeros(shape)
        np.add.at(self._further_u, (high.i, high.j), part * high.u[:, None])
        np.add.at(self._further_v, (high.i, high.j), part * high.v[:, None])

        # Over an edge the squares of its sines add up to half its length, and the two edges of a
        # pair, (even + odd)^2 + (even - odd)^2, to twice the sum of the squares.
        slide = np.concatenate([self._along_rim(self._low), self._along_rim(high) @ part], axis=1)
        slide[: 2 * self._sines[0]] *= math.sqrt(self._b)
        slide[2 * self._sines[0] :] *= math.sqrt(self._a)
        self.omega2 = np.concatenate([self._low.omega2, w2])  # [1/s^2] of each, without the rim
        self.stiffness = stretch.rim_pa * slide.T @ slide  # [1/s^2], (count, count)
        self.stiffness[np.diag_indices(self.count)] += self.omega2

    @property
    def count(self) -> int:
        """How many functions there are."""
        return len(self.omega2)

    @property
    def products(self) -> int:
        """How many of them are products of sines: the first ones."""
        return len(self._low.omega2)

    # -- The pulls' work on modes ------------------------------------------------------------------

    def _along_rim(self, m: _Products) -> np.ndarray:
        """How each mode moves along the rim, (rows, modes): for j = 1, 2, ... its V in the row of
        the parity of i, then for i = 1, 2, ... its U in the row of the parity of j. It is also the
        work on the mode of a pull in that sine."""
        rows = np.zeros((2 * sum(self._sines), len(m.i)))
        mode = np.arange(len(m.i))
        a = (m.j >= 1) & (m.j <= self._sines[0])
        rows[2 * (m.j[a] - 1) + m.i[a] % 2, mode[a]] = m.v[a]
        b = (m.i >= 1) & (m.i <= self._sines[1])
        rows[2 * (self._sines[0] + m.i[b] - 1) + m.j[b] % 2, mode[b]] = m.u[b]
        return rows

    def _work(self, m: _Products, feet: Pulls) -> np.ndarray:
        """The work of each bump on each mode, (modes, 2 x bumps): along x, then along y."""
        sx, cx, sy, cy = self._sines_at(feet.x, feet.y)[:4]
        n = len(feet.at)
        out = np.empty((len(m.i), 2 * n))
        for k, (at, f) in enumerate(zip(feet.at, feet.force, strict=True)):
            # For all pairs (i, j) at once: a sum over the bump's few points.
            out[:, k] = m.u * ((sx[at].T * f) @ cy[at])[m.i, m.j]
            out[:, n + k] = m.v * ((cx[at].T * f) @ sy[at])[m.i, m.j]
        return out

    def _sines_at(self, x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, ...]:
        """sin and cos of kx x, then of ky y, (points, index), for all i and j that there are; and
        kx = i pi / a and ky = j pi / b."""
        ni, nj = self._shape
        kx, ky = np.arange(ni) * (math.pi / self._a), np.arange(nj) * (math.pi / self._b)
        px, py = np.outer(x, kx), np.outer(y, ky)
        return np.sin(px), np.cos(px), np.sin(py), np.cos(py), kx, ky

    # -- The functions at points -------------------------------------------------------------------

    def fields(self, x: np.ndarray, y: np.ndarray) -> SheetFields:
        """Every function at the points (x, y) [m], one-dimensional arrays of one length."""
        (ni, nj), n = self._shape, self._further_u.shape[2]
        m = self._low
        sx, cx, sy, cy, kx, ky = self._sines_at(x, y)

        def total(u_not_v: bool, in_x: np.ndarray, in_y: np.ndarray) -> np.ndarray:
            """The products' amplitudes and the further functions' sums, with these factors along x
            and along y: (points, functions)."""
            first = (m.u if u_not_v else m.v) * in_x[:, m.i] * in_y[:, m.j]
            part = self._further_u if u_not_v else self._further_v
            half = (in_x @ part.reshape(ni, nj * n)).reshape(len(x), nj, n)
            return np.concatenate([first, np.einsum("pj,pjn->pn", in_y, half)], axis=1)

        return SheetFields(
            u=total(True, sx, cy),
            v=total(False, cx, sy),
            u_x=total(True, cx * kx, cy),
            u_y=total(True, sx, -sy * ky),
            v_x=total(False, -sx * kx, sy),
            v_y=total(False, cx, cy * ky),
        )


def _answers(high: _Products, work: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The answers at rest of the modes high to pulls, whose work on them is work (modes, pulls),
    made into functions that share nothing, with 1 kg each (overview): their omega^2, and each as
    a sum of the modes, (modes, functions)."""
    moved = work / high.omega2[:, None]
    # Only what the pulls span matters. First the answers become shapes at right angles, which are
    # those that share no kinetic energy; what is left of a pull that others can make up, by 1e-9 of
    # the largest, is rounding and goes. Then those shapes are mixed until they share no strain
    # energy either.
    size = np.sqrt((moved**2).sum(axis=0))
    shapes, much, _ = svd(moved[:, size > 0.0] / size[size > 0.0], full_matrices=False)
    shapes = shapes[:, much > 1e-9 * much[0]]
    w2, mix = eigh(shapes.T @ (high.omega2[:, None] * shapes))
    return w2, shapes @ mix
