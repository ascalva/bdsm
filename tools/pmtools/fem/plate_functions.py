# -- FEM / Plate functions: the shapes of which the board with its bridges is made, thin or thick --
# OBJECT:    the modes of the soundboard's bare plate up to a frequency, as functions of the place:
#            how far each moves a point of the plate, how it tilts it and how it bends it there. The
#            board with its two bridges (bridged_board.py) is a sum of these functions.
# INVARIANT: every function has the modal mass 1 kg and a frequency of its own; two of them share
#            neither strain energy nor kinetic energy; the thin plate's are board_standin.py's
#            modes; where the waves are long the thick plate's lowest ones are the thin plate's.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_thin_functions_are_the_stand_ins_modes,
#            test_thick_functions_carry_one_kilogram_and_their_own_energy (by numerical integration
#            over the plate) and test_a_thick_plate_is_thin_for_long_waves.
# SEE:       board_standin.py (the plate itself, its wood, its ribs and its crown); ADR-0004 3.1
#            (thin and thick) and its question 2 (the thick plate, decided 2026-12-07).
"""The bare plate's modes as building blocks: the thin plate of the stand-in, and a thick one.

A bridge changes the modes of the board it is glued to, and the new modes are not products of sines
any more. But every shape that a board on simple supports can take is a sum of the bare plate's
modes, with or without a bridge. So those serve as building blocks. This module makes them;
bridged_board.py finds out how the bridge mixes them.

The thin plate
--------------
In a thin plate every line that stands upright on the board stays straight and upright when the
board bends (Kirchhoff's theory), so the deflection w(x, y) says everything. Its modes are
sin(kx x) sin(ky y), with kx = i pi / a and ky = j pi / b, and their frequencies are in
board_standin.py, which has the whole plate: wood, ribs, crown and frame.

Why a thick plate
-----------------
Spruce is stiff along its grain, but a slab of it shears easily through its thickness, as a pack of
cards does: across the grain the shear modulus is only 0.003 of Young's modulus along it. While a
wave is long, hardly any shear is needed. When its length comes down to 2 pi sqrt(D / A), some one
to three decimetres on a soundboard (D its stiffness against bending, A that against shear, below),
the plate gives by shearing as much as by bending. Its waves are slower than the thin theory has
them, and several times as many modes fit below 20 kHz.

The thick plate (Mindlin's theory) therefore lets the upright line lean by itself. Besides w it has
two angles, psi_x and psi_y [rad]: a point at the height zeta above the middle of the plate moves in
the plane by zeta psi. The thin plate is the special case psi = -grad w. Per area, the plate stores

    U = 1/2 [ D_x psi_x,x^2 + 2 D_12 psi_x,x psi_y,y + D_y psi_y,y^2     bending
              + D_66 (psi_x,y + psi_y,x)^2                               twisting
              + A_x (w_x + psi_x)^2 + A_y (w_y + psi_y)^2                shear through the thickness
              + rho h omega_c^2 w^2 ]                                    the crown      [J/m^2]
    T = 1/2 [ rho h w_t^2 + J_x psi_x,t^2 + J_y psi_y,t^2 ]              moving, and turning

    psi_x,x        the derivative of psi_x along x, and so on [rad/m]
    D_x, D_y, rho h, omega_c   as in board_standin.py; D_12 = nu_xy E_y I / d, D_66 = G_xy I [N m],
                   so its H is D_12 + 2 D_66
    A_x, A_y       the stiffness against shear [N/m]: kappa^2 G h, with the ribs' own share in A_y
    kappa^2        5/6: the shear is not even through the thickness, as this theory pretends
    J_x, J_y       how hard it is to turn the upright line [kg]: rho I, with the ribs' share

The ribs are smeared, as in the thin plate. They run along y with their grain, so they help A_y with
the larger of the two shear moduli, over the area that their share of the mass stands for, and J_y
with the second moment that gives them their share of D_y.

On supports that hold w and the angle along the edge at zero, each mode is again a product,

    w = W sin(kx x) sin(ky y),  psi_x = P_x cos(kx x) sin(ky y),  psi_y = P_y sin(kx x) cos(ky y),

and what remains is a symmetric problem in the three numbers (W, P_x, P_y) for each pair (i, j):

    [ A_x kx^2 + A_y ky^2 + C    A_x kx                        A_y ky                       ]
    [ A_x kx                     D_x kx^2 + D_66 ky^2 + A_x    (D_12 + D_66) kx ky          ]
    [ A_y ky                     (D_12 + D_66) kx ky           D_66 kx^2 + D_y ky^2 + A_y   ]

with C = rho h omega_c^2, against the masses rho h, J_x and J_y. So every pair has three modes. The
lowest is the bending mode that the thin plate has too. In the two others the plate hardly moves up
and down, its layers slide over one another; with this wood they start at about 32 kHz. With i = 0
or j = 0 nothing moves up and down at all, and one angle alone is left: psi_x = P_x sin(ky y), or
psi_y = P_y sin(kx x).

What the bridge needs
---------------------
The bridge is glued along a line on the plate's surface. It feels how the surface moves, tilts and
bends along that line: w and psi with their first derivatives, and the second derivatives of w.
PlateFunctions.fields() gives all of them, for every function at any points.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from pmtools.fem.board_standin import PlateSpec, rigidities

# ==================================================================================================
# What a thick plate has beyond a thin one
# ==================================================================================================


@dataclass(frozen=True)
class ThicknessShear:
    """How the board's wood gives in shear through its thickness.

    A soundboard is quarter-sawn: its grain (L) runs along x, the growth rings' radius (R) along y
    and their tangent (T) through the thickness. The moduli are Sitka spruce's, with E_L = 11 GPa
    and the ratios G_LT / E_L = 0.061 and G_RT / E_L = 0.003 (Wood Handbook, Forest Products
    Laboratory, table 5-1). They stand here in pascal and not as shares of PlateSpec.youngs_x_pa,
    because that one need not be the wood's own: a plate may be made stiffer to make up for ribs and
    an outline that the rectangle does not have (ADR-0012, question 6), and the panel's shear does
    not grow with it."""

    xz_pa: float = 0.061 * 11.0e9  # G_xz: the shear of a wave that runs along the grain
    yz_pa: float = 0.003 * 11.0e9  # G_yz: across it, "rolling shear"
    correction: float = 5.0 / 6.0  # kappa^2, a rectangular section's


@dataclass(frozen=True)
class ThickRigidities:
    """The constants of the thick plate's energies (overview), from a PlateSpec and its shear."""

    d_x: float  # bending along x [N m]
    d_y: float  # bending along y, ribs included [N m]
    d_12: float  # what couples the two bendings [N m]
    d_66: float  # twisting [N m]
    a_x: float  # shear through the thickness, waves along x [N/m]
    a_y: float  # and along y, the ribs' share included [N/m]
    rho_h: float  # mass per area, ribs included [kg/m^2]
    j_x: float  # what turning the upright line about y costs, per area [kg]
    j_y: float  # and about x, the ribs' share included [kg]
    crown_omega2: float  # omega_c^2 [1/s^2]


def thick_rigidities(p: PlateSpec, shear: ThicknessShear) -> ThickRigidities:
    """The thick plate's constants. Its bending, its mass and its crown are the thin plate's."""
    r = rigidities(p)
    h = p.thickness_m
    i3 = h**3 / 12.0
    d_66 = p.shear_xy_pa * i3
    # The ribs: wood of the plate's kind, grain along y. Their mass is (rib_mass_factor - 1) of the
    # plate's, and so is their section; their stiffness (rib_stiffness_factor - 1) of D_y's bare
    # part, which with the modulus along the grain is the second moment i_rib [m^3].
    rib_height = (p.rib_mass_factor - 1.0) * h
    i_rib = (r.dy - r.dy / p.rib_stiffness_factor) / p.youngs_x_pa
    return ThickRigidities(
        d_x=r.dx,
        d_y=r.dy,
        d_12=r.hc - 2.0 * d_66,
        d_66=d_66,
        a_x=shear.correction * shear.xz_pa * h,
        a_y=shear.correction * (shear.yz_pa * h + shear.xz_pa * rib_height),
        rho_h=r.rho_h,
        j_x=p.density_kg_m3 * i3 * p.rib_mass_factor,
        j_y=p.density_kg_m3 * (i3 + i_rib),
        crown_omega2=r.crown_omega2,
    )


# ==================================================================================================
# The functions
# ==================================================================================================


@dataclass(frozen=True)
class SurfaceFields:
    """What every plate function does at some points: arrays of (points, functions).

    For a function whose coordinate is q [m sqrt(kg)] the plate moves by w q, and so on. w is the
    deflection, positive along z, away from the strings; psi_x and psi_y are the two angles of the
    upright line; the letters after the underscore are derivatives."""

    w: np.ndarray
    w_x: np.ndarray
    w_y: np.ndarray
    w_xx: np.ndarray
    w_xy: np.ndarray
    w_yy: np.ndarray
    psi_x: np.ndarray
    psi_y: np.ndarray
    psi_x_x: np.ndarray  # d psi_x / dx
    psi_x_y: np.ndarray  # d psi_x / dy
    psi_y_x: np.ndarray  # d psi_y / dx
    psi_y_y: np.ndarray  # d psi_y / dy


@dataclass(frozen=True)
class PlateFunctions:
    """The bare plate's modes below a frequency, sorted by frequency: N of them, one entry each.

    Function n is W sin(kx x) sin(ky y) with the angles P_x cos(kx x) sin(ky y) and
    P_y sin(kx x) cos(ky y). Its amplitudes are scaled to the modal mass 1 kg, so its strain energy
    is omega2 q^2 / 2 and its kinetic energy q_t^2 / 2."""

    length_x_m: float  # a
    width_y_m: float  # b
    thickness_m: float  # h
    thick: bool  # Mindlin's plate; False: Kirchhoff's
    i: np.ndarray  # int, half-waves along x (0: a mode that only shears)
    j: np.ndarray  # int, half-waves along y
    amp_w: np.ndarray  # W [1/sqrt(kg)]
    amp_px: np.ndarray  # P_x [rad per m sqrt(kg)]
    amp_py: np.ndarray  # P_y
    omega2: np.ndarray  # [1/s^2]

    @property
    def count(self) -> int:
        """N, the number of functions."""
        return len(self.omega2)

    @property
    def freq_hz(self) -> np.ndarray:
        """Each function's frequency on the bare plate."""
        return np.sqrt(self.omega2) / (2.0 * math.pi)

    def fields(self, x: np.ndarray, y: np.ndarray) -> SurfaceFields:
        """Every function at the points (x, y) [m], one-dimensional arrays of one length."""
        kx = self.i * (math.pi / self.length_x_m)
        ky = self.j * (math.pi / self.width_y_m)
        px, py = np.outer(x, kx), np.outer(y, ky)
        sx, cx, sy, cy = np.sin(px), np.cos(px), np.sin(py), np.cos(py)
        ss, cs, sc, cc = sx * sy, cx * sy, sx * cy, cx * cy
        w, p_x, p_y = self.amp_w, self.amp_px, self.amp_py
        return SurfaceFields(
            w=w * ss,
            w_x=(w * kx) * cs,
            w_y=(w * ky) * sc,
            w_xx=(-w * kx * kx) * ss,
            w_xy=(w * kx * ky) * cc,
            w_yy=(-w * ky * ky) * ss,
            psi_x=p_x * cs,
            psi_y=p_y * sc,
            psi_x_x=(-p_x * kx) * ss,
            psi_x_y=(p_x * ky) * cc,
            psi_y_x=(p_y * kx) * cc,
            psi_y_y=(-p_y * ky) * ss,
        )


def _sorted(
    p: PlateSpec, thick: bool, parts: list[tuple[np.ndarray, ...]], cap_hz: float
) -> PlateFunctions:
    """The families of functions in parts, each (i, j, W, P_x, P_y, omega^2), put together: those up
    to cap_hz, by frequency, then i, then j."""
    i, j, w, px, py, w2 = (np.concatenate(a) for a in zip(*parts, strict=True))
    keep = np.sqrt(w2) <= 2.0 * math.pi * cap_hz
    order = np.flatnonzero(keep)
    order = order[np.lexsort((j[order], i[order], w2[order]))]
    return PlateFunctions(
        length_x_m=p.length_x_m,
        width_y_m=p.width_y_m,
        thickness_m=p.thickness_m,
        thick=thick,
        i=i[order],
        j=j[order],
        amp_w=w[order],
        amp_px=px[order],
        amp_py=py[order],
        omega2=w2[order],
    )


def _pairs(imax: int, jmax: int) -> tuple[np.ndarray, np.ndarray]:
    """All pairs (i, j) with 1 <= i <= imax and 1 <= j <= jmax, as two flat arrays."""
    i, j = np.meshgrid(np.arange(1, imax + 1), np.arange(1, jmax + 1), indexing="ij")
    return i.ravel(), j.ravel()


def thin_functions(p: PlateSpec, cap_hz: float) -> PlateFunctions:
    """The thin plate's modes up to cap_hz [Hz]: board_standin.plate_modes(), as arrays at once."""
    r = rigidities(p)
    # Along one axis alone (the other wavenumber at zero) the frequency is at its lowest for a given
    # index, so no mode below the cap has a larger index than these.
    omega = 2.0 * math.pi * cap_hz
    imax = int((omega * math.sqrt(r.rho_h / r.dx)) ** 0.5 * p.length_x_m / math.pi) + 1
    jmax = int((omega * math.sqrt(r.rho_h / r.dy)) ** 0.5 * p.width_y_m / math.pi) + 1
    i, j = _pairs(imax, jmax)
    kx2, ky2 = (i * math.pi / p.length_x_m) ** 2, (j * math.pi / p.width_y_m) ** 2
    w2 = (r.dx * kx2**2 + 2.0 * r.hc * kx2 * ky2 + r.dy * ky2**2) / r.rho_h + r.crown_omega2
    # The modal mass of W sin sin is W^2 M / 4, and psi = -grad w.
    w = np.full(len(i), 2.0 / math.sqrt(r.mass_kg))
    part = (i, j, w, -w * np.sqrt(kx2), -w * np.sqrt(ky2), w2)
    return _sorted(p, False, [part], cap_hz)


def thick_functions(p: PlateSpec, shear: ThicknessShear, cap_hz: float) -> PlateFunctions:
    """The thick plate's modes up to cap_hz [Hz], of all three kinds, by the overview's 3 x 3
    problem.

    Raises RuntimeError if the grid of pairs (i, j) turned out too small for the cap."""
    r = thick_rigidities(p, shear)
    a, b = p.length_x_m, p.width_y_m
    omega = 2.0 * math.pi * cap_hz
    # The slowest waves are shear waves of speed sqrt(A / rho h), a little slower while they still
    # bend the plate: half as much again covers them, and the check below says if it does not.
    k_max = 1.5 * omega / math.sqrt(min(r.a_x, r.a_y) / r.rho_h) + 50.0
    imax, jmax = int(k_max * a / math.pi) + 1, int(k_max * b / math.pi) + 1

    # 1. The products of sines: i, j >= 1, three modes for each pair.
    i, j = _pairs(imax, jmax)
    kx, ky = i * math.pi / a, j * math.pi / b
    k = np.empty((len(i), 3, 3))
    k[:, 0, 0] = r.a_x * kx**2 + r.a_y * ky**2 + r.rho_h * r.crown_omega2
    k[:, 1, 1] = r.d_x * kx**2 + r.d_66 * ky**2 + r.a_x
    k[:, 2, 2] = r.d_66 * kx**2 + r.d_y * ky**2 + r.a_y
    k[:, 0, 1] = k[:, 1, 0] = r.a_x * kx
    k[:, 0, 2] = k[:, 2, 0] = r.a_y * ky
    k[:, 1, 2] = k[:, 2, 1] = (r.d_12 + r.d_66) * kx * ky
    # Dividing by the masses' square roots on both sides leaves an ordinary symmetric problem, whose
    # unit vectors are then unit masses per area. Over the plate, sin^2 sin^2 adds up to a b / 4.
    s = np.array([r.rho_h, r.j_x, r.j_y]) ** -0.5
    w2, vec = np.linalg.eigh(k * s[None, :, None] * s[None, None, :])
    amp = vec * (s[None, :, None] * 2.0 / math.sqrt(a * b))  # (pair, component, kind)
    parts = []
    for kind in range(3):
        v = amp[:, :, kind]
        # An eigenvector's sign is the solver's choice. Here the deflection of every function starts
        # out upward, so that the same plate always gives the same functions.
        v = v * np.where(v[:, 0:1] < 0.0, -1.0, 1.0)
        parts.append((i, j, v[:, 0], v[:, 1], v[:, 2], w2[:, kind]))
    slowest = np.sqrt(w2[:, 0]) <= omega
    if np.any(slowest & ((i == imax) | (j == jmax))):
        raise RuntimeError("thick_functions: the grid of pairs is too small for this cap")

    # 2. The modes that only shear, with one index at zero: sin^2 alone adds up to a b / 2.
    j0 = np.arange(1, jmax + 1)
    i0 = np.arange(1, imax + 1)
    px = np.full(len(j0), math.sqrt(2.0 / (r.j_x * a * b)))
    py = np.full(len(i0), math.sqrt(2.0 / (r.j_y * a * b)))
    w2x = (r.d_66 * (j0 * math.pi / b) ** 2 + r.a_x) / r.j_x
    w2y = (r.d_66 * (i0 * math.pi / a) ** 2 + r.a_y) / r.j_y
    parts.append((np.zeros_like(j0), j0, np.zeros(len(j0)), px, np.zeros(len(j0)), w2x))
    parts.append((i0, np.zeros_like(i0), np.zeros(len(i0)), np.zeros(len(i0)), py, w2y))
    return _sorted(p, True, parts, cap_hz)
