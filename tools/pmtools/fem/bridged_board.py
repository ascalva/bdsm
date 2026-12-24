# -- FEM / Bridged board: the soundboard with its two bridges as bodies of their own ---------------
# OBJECT:    the modes of the soundboard and its bridges together, up to a frequency: how each one
#            sounds (its frequency and its decay), how it moves the place of every string on top of
#            the bridge, and how much those places give to a steady push.
# INVARIANT: every mode has the modal mass 1 kg; the frequencies come from above (a sum of finitely
#            many functions is never too soft); the static compliance is symmetric, has no negative
#            eigenvalue, and is at least what the kept modes hold of it.
# ENFORCED:  test: tests/python/test_bridged_board.py: test_a_bridge_of_air_changes_nothing,
#            test_a_bridge_moved_as_a_rigid_body (every strain is zero, and the mass is a solid
#            bar's), test_the_slender_bridge_is_eulers (bending, twisting, the foot, the cap),
#            test_a_straight_bridge_shears_as_timoshenkos (the shear, both ways) and
#            test_the_static_compliance_is_the_sum_of_all_modes.
# SEE:       plate_functions.py and bridge_beam.py (the two parts); board_table.py (which makes the
#            engine's table of it); near_field.py (what the modes send to the mics); ADR-0004 3.3
#            and 4.6 (the decision and its evidence), its question 1 (approved 2026-12-07) and its
#            question 8 (the glue line, open between two bounds).
"""The soundboard with its bridges: modes, the strings' places on the bridge, static compliance.

board_standin.py's board has no bridge. It takes the strings of a stretch of bridge as if they
pushed the bare spruce together. Here the bridges are bodies: two curved beams of maple glued to
the board. The bare board, near one treble string, answers a force several times as readily as it
does through the bridge, and the notes would die away two to three times too fast (ADR-0004 4.6).

The method is Rayleigh's and Ritz's. Write the motion as a sum of known functions, work out the
strain energy and the kinetic energy of that sum, and look for the sums that swing in time. The
functions are the bare plate's modes (plate_functions.py) and, for each bridge, the B-splines of
its two own rotations (bridge_beam.py). Their coordinates stand in one vector u:

    [ plate | theta of the bass bridge | chi | theta of the treble bridge | chi ]

How the bridge moves with the board
-----------------------------------
The foot of the bridge is a line on the board's upper surface, at the height -h/2 (z points away
from the strings, h is the plate's thickness). It goes where the surface goes, up and down by w and
in the plane by

    U_F = -(h/2) psi,

because the upright line through the plate leans by psi. The rigid section above it turns: about t,
the direction of the bridge, it follows the tilt of the surface, and about n and z it is free:

    beta = n . grad w,    theta and chi its own.

A point at the height d above the foot then moves in the plane by U_F + d (beta n - theta t). For
the cap, on which the strings lie, d is the whole height H_b of the bridge; for the middle of the
section, half of it:

    u_C = t . U_F - (H_b/2) theta,    v_C = n . U_F + (H_b/2) beta.

How it is strained
------------------
With t' = c n and n' = -c t (the line is curved, ' is d/ds), the beam has six strains:

    eps     = u_C' - c v_C         stretching of its middle line             stiffness E A
    gamma_z = w' + theta           shear through its height                  kappa G A
    gamma_n = v_C' + c u_C - chi   shear across its width                    kappa G A
    kappa_n = theta' + c beta      bending up and down                       E I_n
    kappa_z = chi'                 bending sideways                          E I_z
    tau     = beta' - c theta      twisting                                  G J

Its strain energy is 1/2 int (sum of stiffness x strain^2) ds. Its kinetic energy has the mass per
length rho A for u_C, v_C and w, the inertias rho I_n for theta, rho I_z for chi and
rho (I_n + I_z) for beta, and, if the section has any, the mass of the bridge pins for the motion of
the cap.

The glue line: two bounds
-------------------------
When the bridge bends, its foot wants to get longer or shorter. How far the board lets it is not
settled: that takes the board's stretching in its own plane (its membrane), which is not in this
model yet. There are two bounds:

    foot_held       the board does not stretch at all. The foot follows U_F and nothing else, so
                    bridge and board bend as one bar and the bridge is stiffer. ADR-0004's bound B.
    not foot_held   the foot slides along freely: E A is left out, and the bridge bends about its
                    own middle. Bound A.

The truth lies between them, for the motion up and down. Both are computed until the membrane is
there (question 8). Across the strings neither is a bound: only E A tells them apart, and in both
the foot goes along with the surface in its mass, in the shear and in the motion of the cap, where a
foot that really slid would not.

The modes
---------
Every strain and every velocity is a row of weights on u, so the two energies are u^T K u / 2 and
u_t^T M u_t / 2. K has the plate functions' omega^2 on its diagonal and M ones, and each point of
the bridges' lines adds the squares of its rows, times stiffness or mass and its share of the
length. The modes are the solutions of

    K u = omega^2 M u,    scaled to u^T M u = 1 kg,

and a dense solver finds them all at once. Those below the cap are kept.

Losses. The wood of the plate and that of the bridge have loss factors of their own. A mode takes
the mean of the two, weighted by where its strain energy sits: eta = eta_plate (1 - share) +
eta_bridge share, and sigma = eta omega / 2.

The static compliance
---------------------
The engine carries modes up to 0.45 of the sample rate. The ones above still give a little under a
steady push, and all of them together act as a spring there (ADR-0004 3.3). To know that spring one
needs the whole compliance, C_ab [m/N]: the distance that place a moves when place b is pushed with
1 N. With the places' rows in a matrix R it is

    C = R K^-1 R^T    ( = sum_n (R u_n)(R u_n)^T / omega_n^2 over all modes, kept or not).

It holds what the functions of the basis can do. What functions beyond the basis would add is not
in it.

Not here
--------
Single ribs, the rim, the board's stretching in its plane, the air (its weight and what it takes
away as sound), and the width of the foot, which is a line. Two things about the cap: the weight of
the bridge pins, which by default is left out, and that a string presses on it at the front pin,
some 9 mm before the middle, where the bridge's rocking adds to the motion. Above a few kilohertz
the pins' weight takes up to a fifth from what the treble strings lose, and the place adds up to a
half. ADR-0004 has what else is known of these (3.4 for the air, 4.6).
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np
from scipy.linalg import cho_factor, cho_solve, eigh

from pmtools.fem.board_standin import (
    LOWEST_NOTE,
    BridgeSpec,
    PlateSpec,
    default_lengths,
    landing_points,
)
from pmtools.fem.bridge_beam import BridgeCurve, Section, Wood, sugar_maple
from pmtools.fem.plate_functions import (
    PlateFunctions,
    ThicknessShear,
    thick_functions,
    thin_functions,
)

# ==================================================================================================
# What a board with bridges is made from
# ==================================================================================================


@dataclass(frozen=True)
class BridgedBoardSpec:
    """The plate, the bridges on it, and how finely the modes are computed.

    The sizes of the bridges are placeholders like the plate's: a plausible grand, no particular
    one. Their heights are those of board_standin.py's lever arms."""

    plate: PlateSpec = field(default_factory=PlateSpec)
    shear: ThicknessShear | None = field(default_factory=ThicknessShear)  # None: the thin plate
    layout: BridgeSpec = field(default_factory=BridgeSpec)  # where the keys land, and the split
    bass: Section = field(default_factory=lambda: Section(width_m=0.032, height_m=0.050))
    treble: Section = field(default_factory=lambda: Section(width_m=0.028, height_m=0.025))
    wood: Wood = field(default_factory=sugar_maple)
    # How far either bridge goes on past the point of its last key: at the board's edge, and where
    # the two bridges face each other. A key's outer strings land 4 mm in y beside its point, and
    # the treble bridge runs so steeply at its low end that this is 14 mm along it: so the bridge
    # still goes 14 mm past F2's first string, half its own width.
    outer_overhang_m: float = 0.025
    inner_overhang_m: float = 0.028
    foot_held: bool = True  # the glue line (overview)
    cap_hz: float = 21600.0  # the modes are complete up to here: 0.45 of 48 kHz
    basis_over_cap: float | None = None  # how far beyond it the plate's functions go; see basis()
    panel_m: float = 0.004  # the length of the bridges' panels

    def basis(self) -> PlateFunctions:
        """The plate's functions of which the modes are made.

        More functions make a softer, truer board. The defaults are those of ADR-0004's study: twice
        the cap for the thin plate; 1.1 times for the thick one, whose functions grow in number with
        the square of the frequency, and whose conductance at the bridge changes by less than 1% in
        the median with a basis a quarter larger (its risk 17).

        That is up and down. Across the strings the foot, a line here, gives way to every shorter
        wave that the basis lets in (ADR-0004 3.3). So the cap decides there too, and a table with a
        low cap is that of a stiffer board, not the full one cut off: a low cap is for trying things
        out."""
        if self.shear is None:
            return thin_functions(self.plate, (self.basis_over_cap or 2.0) * self.cap_hz)
        return thick_functions(self.plate, self.shear, (self.basis_over_cap or 1.1) * self.cap_hz)


def bridge_curves(spec: BridgedBoardSpec, lengths_m: np.ndarray | None = None) -> list[BridgeCurve]:
    """The two bridges' curves, bass first. lengths_m: the 88 speaking lengths, which place the
    landing points (default: the engine's key table)."""
    lengths_m = default_lengths() if lengths_m is None else lengths_m
    points = landing_points(spec.plate, spec.layout, lengths_m)
    split = spec.layout.first_treble_note - LOWEST_NOTE
    outer, inner = spec.outer_overhang_m, spec.inner_overhang_m
    return [
        BridgeCurve("bass", points[:split], (outer, inner), panel_m=spec.panel_m),
        BridgeCurve("treble", points[split:], (inner, outer), panel_m=spec.panel_m),
    ]


@dataclass(frozen=True)
class BoardModes:
    """The modes of the board with its bridges below the cap, sorted by frequency: N of them, each
    with the modal mass 1 kg."""

    freq_hz: np.ndarray  # without loss
    decay_per_s: np.ndarray  # sigma = eta omega / 2
    bridge_share: np.ndarray  # the bridges' part of the strain energy, 0 to 1
    shapes: np.ndarray  # (coordinates, N): u of each mode. rows @ shapes is what it does to rows

    @property
    def count(self) -> int:
        """N."""
        return len(self.freq_hz)


# ==================================================================================================
# The board with its bridges
# ==================================================================================================


class BridgedBoard:
    """The soundboard with its two bridges: ask it for the rows of places on the bridges, for their
    static compliance, and then, once, for its modes.

    A row is one motion (a displacement, a rotation, a strain) as weights on the coordinates u of
    the overview. The matrices stiffness and mass, K and M, are full: for the thick board up to
    21.6 kHz, with 12,100 coordinates, 1.2 GB each, and the solver takes as much again. modes()
    gives them up: they are None afterwards."""

    def __init__(
        self,
        spec: BridgedBoardSpec,
        lengths_m: np.ndarray | None = None,
        *,
        plate: PlateFunctions | None = None,
        curves: list[BridgeCurve] | None = None,
    ) -> None:
        """Adds up the energies of the board that spec describes. lengths_m: the keys' speaking
        lengths, as bridge_curves() takes them. plate, curves: other functions than spec.basis() and
        other bridges than bridge_curves(), for a test that knows their answer in closed form; the
        first curve gets the bass bridge's section, a second one the treble's."""
        self.spec = spec
        self.plate = spec.basis() if plate is None else plate
        self.curves = bridge_curves(spec, lengths_m) if curves is None else curves
        self.sections = [spec.bass, spec.treble][: len(self.curves)]
        # Where theta's coordinates of each bridge start; its chi's follow them.
        own = [2 * c.own_count for c in self.curves]
        self._theta_at = [self.plate.count + sum(own[:b]) for b in range(len(own))]
        self.coordinates = self.plate.count + sum(own)
        self.stiffness: np.ndarray | None  # K [N/m], with the coordinates' units
        self.mass: np.ndarray | None  # M [kg]
        self.stiffness, self.mass = self._energies()

    # -- Rows --------------------------------------------------------------------------------------

    def _moving(self, bridge: int, s: np.ndarray, strains: bool) -> dict[str, np.ndarray]:
        """How a bridge moves at the arc lengths s, and how it is strained if that is asked for: the
        overview's formulas, each an array (points, coordinates)."""
        curve, height = self.curves[bridge], self.sections[bridge].height_m
        x, y = curve.place(s)
        t, n, c = curve.frame(y)
        tx, ty, nx, ny, c = t[:, :1], t[:, 1:], n[:, :1], n[:, 1:], c[:, None]
        f = self.plate.fields(x, y)
        at, count = self._theta_at[bridge], curve.own_count

        def board(a: np.ndarray) -> np.ndarray:
            r = np.zeros((len(s), self.coordinates))
            r[:, : self.plate.count] = a
            return r

        def own(a: np.ndarray, first: int) -> np.ndarray:
            r = np.zeros((len(s), self.coordinates))
            r[:, first : first + count] = a
            return r

        value, slope = curve.own_functions(s)
        theta, chi = own(value, at), own(value, at + count)
        lift = -0.5 * self.plate.thickness_m  # U_F = lift psi: the foot is at -h/2
        foot_t = board(lift * (tx * f.psi_x + ty * f.psi_y))  # t . U_F
        foot_n = board(lift * (nx * f.psi_x + ny * f.psi_y))  # n . U_F
        beta = board(nx * f.w_x + ny * f.w_y)
        u_c, v_c = foot_t - 0.5 * height * theta, foot_n + 0.5 * height * beta
        cap_t, cap_n = foot_t - height * theta, foot_n + height * beta
        rows = {
            "w": board(f.w),
            "beta": beta,
            "theta": theta,
            "chi": chi,
            "u_c": u_c,
            "v_c": v_c,
            "cap_x": cap_t * tx + cap_n * nx,
            "cap_y": cap_t * ty + cap_n * ny,
        }
        if not strains:
            return rows

        # Derivatives along the line. The board's fields change by their derivatives in x and y;
        # the turning of t and n adds the terms with the curvature.
        psi_x_s = tx * f.psi_x_x + ty * f.psi_x_y
        psi_y_s = tx * f.psi_y_x + ty * f.psi_y_y
        d_foot_t = board(lift * (tx * psi_x_s + ty * psi_y_s)) + c * foot_n
        d_foot_n = board(lift * (nx * psi_x_s + ny * psi_y_s)) - c * foot_t
        w_s = board(tx * f.w_x + ty * f.w_y)
        w_ns = board(tx * nx * f.w_xx + (tx * ny + ty * nx) * f.w_xy + ty * ny * f.w_yy)
        d_beta = w_ns - c * w_s
        d_theta, d_chi = own(slope, at), own(slope, at + count)
        rows["eps"] = d_foot_t - 0.5 * height * d_theta - c * v_c
        rows["gamma_z"] = w_s + theta
        rows["gamma_n"] = d_foot_n + 0.5 * height * d_beta + c * u_c - chi
        rows["kappa_n"] = d_theta + c * beta
        rows["kappa_z"] = d_chi
        rows["tau"] = d_beta - c * theta
        return rows

    def cap_rows(self, bridge: int, s: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The motion of the cap, where the strings lie, at the arc lengths s of a bridge (0 bass,
        1 treble): vertical (along z), across the strings (along z x s_k, from A0 toward C8) and
        along them (s_k, from the agraffe to the bridge)."""
        rows = self._moving(bridge, s, strains=False)
        sx, sy = self.spec.layout.string_dir
        across = sx * rows["cap_y"] - sy * rows["cap_x"]
        along = sx * rows["cap_x"] + sy * rows["cap_y"]
        return rows["w"], across, along

    # -- Energies ----------------------------------------------------------------------------------

    def _energies(self, points: int = 128) -> tuple[np.ndarray, np.ndarray]:
        """K and M: the plate's own, and the bridges' line integrals, points at a time."""
        n = self.coordinates
        k, m = np.zeros((n, n)), np.zeros((n, n))
        d = np.arange(self.plate.count)
        k[d, d], m[d, d] = self.plate.omega2, 1.0
        wood = self.spec.wood
        e, g, rho = wood.youngs_pa, wood.shear_pa, wood.density_kg_m3
        for bridge, (curve, sec) in enumerate(zip(self.curves, self.sections, strict=True)):
            shear = wood.shear_correction * g * sec.area_m2
            stiffness = {
                "eps": e * sec.area_m2 if self.spec.foot_held else 0.0,
                "gamma_z": shear,
                "gamma_n": shear,
                "kappa_n": e * sec.inertia_n_m4,
                "kappa_z": e * sec.inertia_z_m4,
                "tau": g * sec.torsion_m4,
            }
            mass = {
                "u_c": rho * sec.area_m2,
                "v_c": rho * sec.area_m2,
                "w": rho * sec.area_m2 + sec.pins_kg_m,
                "theta": rho * sec.inertia_n_m4,
                "chi": rho * sec.inertia_z_m4,
                "beta": rho * (sec.inertia_n_m4 + sec.inertia_z_m4),
                "cap_x": sec.pins_kg_m,
                "cap_y": sec.pins_kg_m,
            }
            for a in range(0, len(curve.s), points):
                part = slice(a, a + points)
                rows = self._moving(bridge, curve.s[part], strains=True)
                for matrix, factor in ((k, stiffness), (m, mass)):
                    # Each row times the root of its factor and of its point's length: the product
                    # of the stack with itself is then the sum of the squares.
                    root = [
                        rows[name] * np.sqrt(v * curve.weight[part])[:, None]
                        for name, v in factor.items()
                        if v > 0.0
                    ]
                    stack = np.vstack(root)
                    matrix += stack.T @ stack
        return k, m

    # -- Answers -----------------------------------------------------------------------------------

    def static_compliance(self, rows: np.ndarray) -> np.ndarray:
        """C [m/N] between the motions rows, (motions, coordinates): how far each moves when each is
        pushed with 1 N (overview). Call it before modes()."""
        if self.stiffness is None:
            raise RuntimeError("static_compliance() needs the matrix that modes() has given up")
        # The coordinates are of very different kinds. Scaled so that the diagonal is 1, the matrix
        # loses nothing to rounding.
        scale = 1.0 / np.sqrt(np.diag(self.stiffness))
        factor = cho_factor(self.stiffness * scale * scale[:, None], lower=True, overwrite_a=True)
        scaled = (rows * scale).T
        c = scaled.T @ cho_solve(factor, scaled)
        return 0.5 * (c + c.T)

    def modes(self, cap_hz: float | None = None) -> BoardModes:
        """All modes below cap_hz (default: the spec's). Once only: the solver works in the place of
        the matrices, and they are gone afterwards."""
        if self.stiffness is None or self.mass is None:
            raise RuntimeError("modes() has been called already")
        cap_hz = self.spec.cap_hz if cap_hz is None else cap_hz
        k, m = self.stiffness, self.mass
        self.stiffness = self.mass = None
        # Divide and conquer over the whole spectrum. A thick board has a mode every 1 to 2 Hz near
        # the top, and there the solvers that pick out a range of modes are much slower. K and M are
        # symmetric, so their transposes, which lie in memory as the solver wants them, are they.
        w2, u = eigh(k.T, m.T, driver="gvd", overwrite_a=True, overwrite_b=True, check_finite=False)
        keep = int(np.searchsorted(w2, (2.0 * math.pi * cap_hz) ** 2, side="left"))
        w2, u = w2[:keep], np.array(u[:, :keep], order="C")
        # A mode of 1 kg stores omega^2 / 2 in all at the coordinate 1, and the plate's part of it
        # is the sum over its functions. The rest is in the bridges.
        in_plate = self.plate.omega2 @ u[: self.plate.count] ** 2
        share = np.clip(1.0 - in_plate / w2, 0.0, 1.0)
        eta = self.spec.plate.loss_factor * (1.0 - share) + self.spec.wood.loss_factor * share
        omega = np.sqrt(w2)
        return BoardModes(
            freq_hz=omega / (2.0 * math.pi),
            decay_per_s=0.5 * eta * omega,
            bridge_share=share,
            shapes=u,
        )
