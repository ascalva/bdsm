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
#            test_a_straight_bridge_shears_as_timoshenkos (the shear, both ways),
#            test_a_board_that_stretches_holds_the_foot_in_part and
#            test_the_static_compliance_is_the_sum_of_all_modes.
# SEE:       plate_functions.py, sheet_functions.py and bridge_beam.py (the parts); board_table.py
#            (which makes the engine's table of it); near_field.py (what the modes send to the
#            mics); ADR-0004 3.3 and 4.6 (the decision and its evidence), its question 1 (every
#            string its own place) and its question 8 (the glue line).
"""The soundboard with its bridges: modes, the strings' places on the bridge, static compliance.

board_standin.py's board has no bridge. It takes the strings of a stretch of bridge as if they
pushed the bare spruce together. Here the bridges are bodies: two curved beams of maple glued to
the board. The bare board, near one treble string, answers a force several times as readily as it
does through the bridge, and the notes would die away two to three times too fast (ADR-0004 4.6).

The method is Rayleigh's and Ritz's. Write the motion as a sum of known functions, work out the
strain energy and the kinetic energy of that sum, and look for the sums that swing in time. The
functions are the bare plate's modes (plate_functions.py), the ways in which the board stretches in
its own plane (sheet_functions.py) and, for each bridge, the B-splines of its two own rotations
(bridge_beam.py). Their coordinates stand in one vector u:

    [ plate | sheet | theta of the bass bridge | chi | theta of the treble bridge | chi ]

How the bridge moves with the board
-----------------------------------
The foot of the bridge stands on the board's upper surface, at the height -h/2 (z points away from
the strings, h is the plate's thickness), along the glue line, and reaches b/2 to either side of it,
b the bridge's width. The surface moves up and down by w and in the plane by

    U = (u, v) - (h/2) psi,

(u, v) what the board's middle plane does and psi how far the upright line through it leans. The
section of the bridge is stiff, so its foot stays flat while the surface under it need not: the foot
goes with the mean of the surface's motion over the width, and tilts with its mean slope,

    w_F = 1/b int w dn,   U_F = 1/b int U dn,   beta = 12/b^3 int n w dn,    n from -b/2 to b/2.

So the glue presses and pulls evenly over the width, and for the tilt in proportion to n; a stiff
foot can have no more give than that. Up and down the width changes a few per cent. Across the
strings, where the bridge rocks, it takes away up to half of the motion that a line would let
through, in the bass around 1 kHz, and a third in the middle around 2 kHz: a couple on a thick plate
that is glued along a line finds no end of short waves that give way to it. The section above the
foot turns about t, the direction of the bridge, by the tilt beta, and about n and z it is free, by
theta and by chi, its own. Below, w stands for w_F.

A point at the height d above the foot then moves in the plane by U_F + d (beta n - theta t). For
the cap, on which the strings lie, d is the whole height H_b of the bridge; for the middle of the
section, half of it:

    u_C = t . U_F - (H_b/2) theta,    v_C = n . U_F + (H_b/2) beta.

Where the strings meet it
-------------------------
A string runs over the cap between two steel pins, bent a little to one side by the first and back
by the second, and it ends at the first one, the front pin. That one stands some 9 mm before the
middle of the cap, and there the string presses and pulls. The section is stiff, so a place that is
q to the side of its middle, along n, moves with it as

    w + q beta  up and down,    the cap's own motion - q chi t  in the plane.

The first of these is what matters: when the bridge rocks, its edge goes up and down more than its
middle. (The place is looked for in the section in which it lies: where the strings cross the bridge
at a slant, that is some millimeters further along the line. A pin that stands past the end of the
wood goes with the last section as if the wood went on.)

The pins weigh something too, more than the wood in whose place they are: they are points of mass
at the cap, two for every string, one 9 mm before the middle and one behind it.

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
rho (I_n + I_z) for beta, and at every pin the pin's mass for the motion of the cap there.

The glue line
-------------
When the bridge bends, its foot wants to get longer or shorter, and how far the board lets it
decides how stiff the bridge is. Three answers, the spec's foot:

    glued       the board stretches as its wood does (the sheet's functions are in u). This is the
                one that is meant.
    held        the board does not stretch at all: (u, v) = 0. Bridge and board bend as one bar, and
                the bridge is stiffer. ADR-0004's bound B.
    sliding     the foot slides along freely: E A is left out, and the bridge bends about its own
                middle. Bound A.

Held and sliding are bounds for the motion up and down, and there the glued board of ADR-0012 gives
nearly what the sliding one does (from 200 Hz up 0.8 to 1.0 of it in the median over the keys, where
held gives 0.6 to 0.95), since the board is soft in its plane for the short waves in which a bridge
bends. Across the strings neither is a bound: only E A tells them apart, and in both the foot goes
along with the surface in its mass, in the shear and in the motion of the cap, where a foot that
really slid would not. There the glued board gives up to three times as much as either, at 1 kHz,
and 1.2 to 2.1 times as much from there to 2.5 kHz, for it swings in its own plane too.

The modes
---------
Every strain and every velocity is a row of weights on u, so the two energies are u^T K u / 2 and
u_t^T M u_t / 2. K begins with the plate functions' omega^2 on its diagonal and the sheet's
stiffness, M with ones, and each point of the bridges' lines adds the squares of its rows, times
stiffness or mass and its share of the length. The modes are the solutions of

    K u = omega^2 M u,    scaled to u^T M u = 1 kg,

and a dense solver finds them all at once. Those below the cap are kept.

Losses. The wood of the board, bent or stretched, and that of the bridge have loss factors of their
own. A mode takes the mean of the two, weighted by where its strain energy sits: eta = eta_plate
(1 - share) + eta_bridge share, and sigma = eta omega / 2.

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
Single ribs; that they sit on one side of the board, so that bending it across the grain stretches
its panel as well; the same from its crown; the rim as a body; and the air (its weight and what it
takes away as sound). And that the panel under the bridge gives in shear through its thickness more
than the plate with its ribs smeared does, so the foot can slip a little: that would add up to a
quarter to the motion across the strings from 2 to 8 kHz, and 3 to 6% to that up and down in the top
two octaves (estimates). ADR-0004 has what is known of the others (3.4 for the air, 4.6).
"""

from __future__ import annotations

import math
from collections.abc import Sequence
from dataclasses import dataclass, field
from typing import Literal

import numpy as np
from numpy.polynomial.legendre import leggauss
from scipy.interpolate import BSpline
from scipy.linalg import cho_factor, cho_solve, eigh

from bdsmtools.fem.board_standin import (
    LOWEST_NOTE,
    BridgeSpec,
    PlateSpec,
    default_lengths,
    landing_points,
)
from bdsmtools.fem.bridge_beam import BridgeCurve, PinSpec, Section, Wood, sugar_maple
from bdsmtools.fem.plate_functions import (
    PlateFunctions,
    ThicknessShear,
    thick_functions,
    thin_functions,
)
from bdsmtools.fem.sheet_functions import Pulls, SheetFunctions, Stretch

# ==================================================================================================
# What a board with bridges is made from
# ==================================================================================================


@dataclass(frozen=True)
class BridgedBoardSpec:
    """The plate, the bridges on it, and how finely the modes are computed.

    The sizes of the bridges are placeholders like the plate's: a plausible grand, no particular
    one. Their heights are those of board_standin.py's lever arms. A concert grand's bridges are
    31.5 mm wide, 38 mm high in the treble and 52 in the bass; ADR-0004 4.6 has where that is from,
    what it does, and why this plate, which stands for a smaller piano, keeps lower ones."""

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
    pins: PinSpec = field(default_factory=PinSpec)  # where the strings press on the bridge
    foot: Literal["glued", "held", "sliding"] = "glued"  # the glue line (overview)
    stretch: Stretch = field(default_factory=Stretch)  # the board in its own plane, if it is glued
    foot_width_m: float | None = None  # None: the bridge's own; a small number: a line, for tests
    cap_hz: float = 21600.0  # the modes are complete up to here: 0.45 of 48 kHz
    basis_over_cap: float | None = None  # how far beyond it the plate's functions go; see basis()
    # And the sheet's. With twice the cap, too, the strings' places move alike up and down, within
    # 1e-3, and across within 1% near the cap.
    sheet_over_cap: float = 1.1
    panel_m: float = 0.004  # the length of the bridges' panels
    pull_m: float = 0.010  # and that of the pieces in which the feet pull on the sheet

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
    landing points (default: the engine's key table). A landing point is where a string ends, at its
    front pin; the bridge's middle line runs behind them."""
    lengths_m = default_lengths() if lengths_m is None else lengths_m
    points = landing_points(spec.plate, spec.layout, lengths_m)
    points = points + spec.pins.ahead_m * np.array(spec.layout.string_dir)
    split = spec.layout.first_treble_note - LOWEST_NOTE
    outer, inner = spec.outer_overhang_m, spec.inner_overhang_m
    return [
        BridgeCurve("bass", points[:split], (outer, inner), panel_m=spec.panel_m),
        BridgeCurve("treble", points[split:], (inner, outer), panel_m=spec.panel_m),
    ]


@dataclass(frozen=True)
class Pins:
    """The pins of one bridge, one entry each: where it stands, and its weight."""

    arc_m: np.ndarray  # where the pin's string crosses the bridge's middle line
    ahead_m: np.ndarray  # how far before that line it stands, toward the agraffes; behind it: < 0
    mass_kg: np.ndarray  # what it weighs more than the wood whose place it takes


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
    the overview. The matrices stiffness and mass, K and M, are full: for the thick board of
    ADR-0012 up to 21.6 kHz, with 14,100 coordinates, 1.6 GB each, and the solver takes as much
    again. modes() gives them up: they are None afterwards."""

    def __init__(
        self,
        spec: BridgedBoardSpec,
        lengths_m: np.ndarray | None = None,
        *,
        pins: Sequence[Pins] = (),
        plate: PlateFunctions | None = None,
        curves: list[BridgeCurve] | None = None,
    ) -> None:
        """Adds up the energies of the board that spec describes. lengths_m: the keys' speaking
        lengths, as bridge_curves() takes them. pins: the bass bridge's, then the treble bridge's.
        plate, curves: other functions than spec.basis() and other bridges than bridge_curves(), for
        a test that knows their answer in closed form; the first curve gets the bass bridge's
        section, a second one the treble's."""
        if spec.foot_width_m is not None and not spec.foot_width_m > 0.0:
            raise ValueError("a foot has a width: a small one, not none, stands for a line")
        self.spec = spec
        self.pins = pins
        self.plate = spec.basis() if plate is None else plate
        self.curves = bridge_curves(spec, lengths_m) if curves is None else curves
        self.sections = [spec.bass, spec.treble][: len(self.curves)]
        self.sheet = self._sheet() if spec.foot == "glued" else None
        board = self.plate.count + (0 if self.sheet is None else self.sheet.count)
        # Where theta's coordinates of each bridge start; its chi's follow them.
        own = [2 * c.own_count for c in self.curves]
        self._theta_at = [board + sum(own[:b]) for b in range(len(own))]
        self.coordinates = board + sum(own)
        self.stiffness: np.ndarray | None  # K [N/m], with the coordinates' units
        self.mass: np.ndarray | None  # M [kg]
        self.stiffness, self.mass = self._energies()

    # -- The foot ----------------------------------------------------------------------------------

    def _across(self, bridge: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Five points across a bridge's foot, by Gauss's rule: where each lies along n [m], its
        share of a mean over the width, and its share of a mean slope [1/m]."""
        width = self.spec.foot_width_m
        if width is None:
            width = self.sections[bridge].width_m
        g, w = leggauss(5)
        return 0.5 * width * g, 0.5 * w, 0.5 * w * 6.0 * g / width

    def _sheet(self) -> SheetFunctions:
        """The board's stretching, with its answers to all that the two feet can do to it: they pull
        in smooth bumps, cubic B-splines along the glue line, spread evenly over the width."""
        xs, ys, at, force, first = [], [], [], [], 0
        for b, curve in enumerate(self.curves):
            off, mean, _ = self._across(b)
            x, y = curve.place(curve.s)
            n = curve.frame(y)[1]
            xs.append((x[:, None] + n[:, :1] * off).ravel())  # (points of the line, across)
            ys.append((y[:, None] + n[:, 1:] * off).ravel())
            # No shorter than the line's panels, whose points could not tell the bumps apart.
            pieces = min(max(1, round(curve.length_m / self.spec.pull_m)), curve.panels)
            edges = np.linspace(0.0, curve.length_m, pieces + 1)
            knots = np.concatenate([[0.0] * 3, edges, [curve.length_m] * 3])
            bumps = BSpline(knots, np.eye(pieces + 3), 3)(curve.s) * curve.weight[:, None]
            pull = np.repeat(bumps, len(off), axis=0) * np.tile(mean, len(curve.s))[:, None]
            for k in range(pieces + 3):
                here = np.flatnonzero(pull[:, k])
                at.append(first + here)
                force.append(pull[here, k])
            first += len(pull)
        feet = Pulls(np.concatenate(xs), np.concatenate(ys), at, force)
        limit = self.spec.sheet_over_cap * self.spec.cap_hz
        return SheetFunctions(self.spec.plate, self.spec.stretch, limit, feet)

    def _foot(self, bridge: int, s: np.ndarray) -> dict[str, np.ndarray]:
        """How a bridge's foot moves at the arc lengths s, and how that changes along the line, each
        an array (points, coordinates): w, beta, foot_t = t . U_F, foot_n = n . U_F, and their
        derivatives w_s, d_beta, d_foot_t, d_foot_n."""
        curve = self.curves[bridge]
        x, y = curve.place(s)
        t, n, c = curve.frame(y)
        tx, ty, nx, ny, c = t[:, :1], t[:, 1:], n[:, :1], n[:, 1:], c[:, None]
        names = ("w", "beta", "foot_t", "foot_n", "w_s", "d_beta", "d_foot_t", "d_foot_n")
        out = {name: np.zeros((len(s), self.coordinates)) for name in names}
        lift = -0.5 * self.plate.thickness_m  # the surface is at -h/2: U = (u, v) + lift psi
        plate = slice(0, self.plate.count)
        sheet = slice(self.plate.count, self._theta_at[0])
        for off, mean, tilt in zip(*self._across(bridge), strict=True):
            at_x, at_y = x + off * nx[:, 0], y + off * ny[:, 0]
            # Beside a curved line a step along it is shorter or longer: d/ds = (1 - c n) t . grad.
            step = 1.0 - c * off

            def moves(
                columns: slice,
                of_x: np.ndarray,
                of_y: np.ndarray,
                along: tuple[np.ndarray, np.ndarray],
                share: float,
            ) -> None:
                """Adds a motion of the surface (of_x, of_y), with its derivatives along the line,
                to the foot's."""
                out["foot_t"][:, columns] += share * (tx * of_x + ty * of_y)
                out["foot_n"][:, columns] += share * (nx * of_x + ny * of_y)
                out["d_foot_t"][:, columns] += share * (tx * along[0] + ty * along[1])
                out["d_foot_n"][:, columns] += share * (nx * along[0] + ny * along[1])

            f = self.plate.fields(at_x, at_y)
            w_s = step * (tx * f.w_x + ty * f.w_y)
            out["w"][:, plate] += mean * f.w
            out["w_s"][:, plate] += mean * w_s
            out["beta"][:, plate] += tilt * f.w
            out["d_beta"][:, plate] += tilt * w_s
            lean_s = (
                step * (tx * f.psi_x_x + ty * f.psi_x_y),
                step * (tx * f.psi_y_x + ty * f.psi_y_y),
            )
            moves(plate, f.psi_x, f.psi_y, lean_s, mean * lift)
            if self.sheet is not None:
                g = self.sheet.fields(at_x, at_y)
                stretch_s = step * (tx * g.u_x + ty * g.u_y), step * (tx * g.v_x + ty * g.v_y)
                moves(sheet, g.u, g.v, stretch_s, mean)
        # The derivatives so far are those of the vector U_F; t and n turn as well.
        out["d_foot_t"] += c * out["foot_n"]
        out["d_foot_n"] -= c * out["foot_t"]
        return out

    # -- Rows --------------------------------------------------------------------------------------

    def _moving(self, bridge: int, s: np.ndarray, strains: bool) -> dict[str, np.ndarray]:
        """How a bridge moves at the arc lengths s, and how it is strained if that is asked for: the
        overview's formulas, each an array (points, coordinates)."""
        curve, height = self.curves[bridge], self.sections[bridge].height_m
        t, n, c = curve.frame(curve.place(s)[1])
        c = c[:, None]
        at, count = self._theta_at[bridge], curve.own_count

        def own(a: np.ndarray, first: int) -> np.ndarray:
            r = np.zeros((len(s), self.coordinates))
            r[:, first : first + count] = a
            return r

        value, slope = curve.own_functions(s)
        theta, chi = own(value, at), own(value, at + count)
        foot = self._foot(bridge, s)
        foot_t, foot_n, beta = foot["foot_t"], foot["foot_n"], foot["beta"]
        u_c, v_c = foot_t - 0.5 * height * theta, foot_n + 0.5 * height * beta
        cap_t, cap_n = foot_t - height * theta, foot_n + height * beta
        rows = {
            "w": foot["w"],
            "beta": beta,
            "theta": theta,
            "chi": chi,
            "u_c": u_c,
            "v_c": v_c,
            "cap_x": cap_t * t[:, :1] + cap_n * n[:, :1],
            "cap_y": cap_t * t[:, 1:] + cap_n * n[:, 1:],
        }
        if not strains:
            return rows
        d_theta, d_chi = own(slope, at), own(slope, at + count)
        rows["eps"] = foot["d_foot_t"] - 0.5 * height * d_theta - c * v_c
        rows["gamma_z"] = foot["w_s"] + theta
        rows["gamma_n"] = foot["d_foot_n"] + 0.5 * height * foot["d_beta"] + c * u_c - chi
        rows["kappa_n"] = d_theta + c * beta
        rows["kappa_z"] = d_chi
        rows["tau"] = foot["d_beta"] - c * theta
        return rows

    def _beside(
        self, bridge: int, s: np.ndarray, ahead_m: float | np.ndarray
    ) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The section in which a place of the cap lies that is ahead_m before the middle line,
        along the string that crosses the line at s: the section's arc length, how far past it the
        place is along t (0, but for one beyond the bridge's end), and how far to its side along
        n."""
        curve = self.curves[bridge]
        sx, sy = self.spec.layout.string_dir
        x, y = curve.place(s)
        place = np.stack([x - ahead_m * sx, y - ahead_m * sy], axis=1)
        at = np.array(s, dtype=float)
        # The foot of the place's perpendicular on the line. Each step leaves of the error the share
        # that the place's distance has of the line's radius, a hundredth on the piano's bridges.
        for _ in range(10):
            on = np.stack(curve.place(at), axis=1)
            t = curve.frame(on[:, 1])[0]
            at = np.clip(at + ((place - on) * t).sum(axis=1), 0.0, curve.length_m)
        on = np.stack(curve.place(at), axis=1)
        t, n, _ = curve.frame(on[:, 1])
        return at, ((place - on) * t).sum(axis=1), ((place - on) * n).sum(axis=1)

    def cap_rows(
        self, bridge: int, s: np.ndarray, ahead_m: float | np.ndarray = 0.0
    ) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The motion of the cap of a bridge (0 bass, 1 treble) where the strings that cross its
        middle line at the arc lengths s have a point ahead_m before that line, toward the agraffes
        (0: on it; the spec's pins.ahead_m: where they press on the bridge). Vertical (along z),
        across the strings (along z x s_k, from A0 toward C8) and along them (s_k, from the agraffe
        to the bridge)."""
        at, past, side = self._beside(bridge, s, ahead_m)
        rows = self._moving(bridge, at, strains=False)
        t, n, _ = self.curves[bridge].frame(self.curves[bridge].place(at)[1])
        past, side = past[:, None], side[:, None]
        vertical = rows["w"] + side * rows["beta"] - past * rows["theta"]
        cap_x = rows["cap_x"] + rows["chi"] * (past * n[:, :1] - side * t[:, :1])
        cap_y = rows["cap_y"] + rows["chi"] * (past * n[:, 1:] - side * t[:, 1:])
        sx, sy = self.spec.layout.string_dir
        return vertical, sx * cap_y - sy * cap_x, sx * cap_x + sy * cap_y

    # -- Energies ----------------------------------------------------------------------------------

    def _energies(self, points: int = 128) -> tuple[np.ndarray, np.ndarray]:
        """K and M: the plate's own, the bridges' line integrals, points at a time, and the pins'
        masses."""
        n = self.coordinates
        k, m = np.zeros((n, n)), np.zeros((n, n))
        d = np.arange(self.plate.count)
        k[d, d] = self.plate.omega2
        if self.sheet is not None:
            sheet = slice(self.plate.count, self._theta_at[0])
            k[sheet, sheet] = self.sheet.stiffness
        board = np.arange(self._theta_at[0])
        m[board, board] = 1.0
        wood = self.spec.wood
        e, g, rho = wood.youngs_pa, wood.shear_pa, wood.density_kg_m3
        for bridge, (curve, sec) in enumerate(zip(self.curves, self.sections, strict=True)):
            shear = wood.shear_correction * g * sec.area_m2
            stiffness = {
                "eps": 0.0 if self.spec.foot == "sliding" else e * sec.area_m2,
                "gamma_z": shear,
                "gamma_n": shear,
                "kappa_n": e * sec.inertia_n_m4,
                "kappa_z": e * sec.inertia_z_m4,
                "tau": g * sec.torsion_m4,
            }
            mass = {
                "u_c": rho * sec.area_m2,
                "v_c": rho * sec.area_m2,
                "w": rho * sec.area_m2,
                "theta": rho * sec.inertia_n_m4,
                "chi": rho * sec.inertia_z_m4,
                "beta": rho * (sec.inertia_n_m4 + sec.inertia_z_m4),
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
        for bridge, pins in enumerate(self.pins):
            root = np.sqrt(pins.mass_kg)[:, None]
            stack = np.vstack([root * r for r in self.cap_rows(bridge, pins.arc_m, pins.ahead_m)])
            m += stack.T @ stack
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
        # A mode of 1 kg stores omega^2 / 2 in all at the coordinate 1. The board's part of it is
        # that of its functions, bending and stretching, and the rest is in the bridges.
        in_board = self.plate.omega2 @ u[: self.plate.count] ** 2
        if self.sheet is not None:
            part = u[self.plate.count : self._theta_at[0]]
            in_board += ((self.sheet.stiffness @ part) * part).sum(axis=0)
        share = np.clip(1.0 - in_board / w2, 0.0, 1.0)
        eta = self.spec.plate.loss_factor * (1.0 - share) + self.spec.wood.loss_factor * share
        omega = np.sqrt(w2)
        return BoardModes(
            freq_hz=omega / (2.0 * math.pi),
            decay_per_s=0.5 * eta * omega,
            bridge_share=share,
            shapes=u,
        )
