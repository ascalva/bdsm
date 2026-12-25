# -- Tests / Bridged board: the soundboard with its bridges, against answers known by other means --
# OBJECT:    the generator of the full soundboard (pmtools.fem: plate_functions, bridge_beam,
#            bridged_board, near_field, board_table), part by part.
# INVARIANT: every part is held against something that does not go through it: a closed form, a
#            numerical integral or derivative, or a limit in which a simpler theory is exact.
# ENFORCED:  test: this file.
# SEE:       the modules' own overviews (the equations); ADR-0004 4.6 (the study whose model this
#            is; its checks 1 to 4 are among these).
"""The full soundboard's generator: the plate's functions, the bridge, both together, the mics.

A small board does for all of it: modes up to a kilohertz or two instead of 21.6 kHz, and longer
panels on the bridge where nothing depends on them. The tolerances are given with the errors that
were measured when the tests were written (2026-12-23).
"""

from __future__ import annotations

import dataclasses
import math

import numpy as np
import pytest
from numpy.polynomial.legendre import leggauss

from pmtools.fem import board_standin as bs
from pmtools.fem import board_table, mode_table
from pmtools.fem.bridge_beam import BridgeCurve, Section, scatter_m, sugar_maple
from pmtools.fem.bridged_board import BridgedBoard, BridgedBoardSpec, bridge_curves
from pmtools.fem.near_field import mic_weights
from pmtools.fem.plate_functions import (
    PlateFunctions,
    SurfaceFields,
    ThicknessShear,
    thick_functions,
    thick_rigidities,
    thin_functions,
)

# The wood's own moduli, fixed here so that the tests' numbers do not move with the board's data.
PLATE = bs.PlateSpec(youngs_x_pa=11.0e9, youngs_y_pa=0.8e9, shear_xy_pa=0.7e9)


def pick(f: PlateFunctions, which: np.ndarray) -> PlateFunctions:
    """The plate functions with the indices which, as a set of their own."""
    names = ("i", "j", "amp_w", "amp_px", "amp_py", "omega2")
    return dataclasses.replace(f, **{n: getattr(f, n)[which] for n in names})


# ==================================================================================================
# The plate's functions
# ==================================================================================================


def test_thin_functions_are_the_stand_ins_modes():
    """The same (i, j) in the same order and the same frequencies as board_standin.plate_modes(),
    which counts them one by one, and W^2 M / 4 = 1 kg. Rounding alone: 1e-14."""
    f = thin_functions(PLATE, 3000.0)
    m = bs.plate_modes(PLATE, 3000.0)
    np.testing.assert_array_equal(f.i, m.i)
    np.testing.assert_array_equal(f.j, m.j)
    np.testing.assert_allclose(f.freq_hz, m.freq_hz, rtol=1e-14)
    np.testing.assert_allclose(f.amp_w**2 * m.mass_kg, 1.0, rtol=1e-14)


def test_thick_functions_carry_one_kilogram_and_their_own_energy():
    """The two energies of the overview, integrated over the plate for a dozen functions of all
    kinds: every function has 1 kg and omega^2, and no two share anything.

    This holds the 3 x 3 problem, the scaling, the functions with an index at zero and fields()
    together: an error in any of them would show. A plate of 50 x 40 cm, so that those that only
    shear, from 32 and 61 kHz up, come after a few thousand others and not after 70,000. 40 Gauss
    points an axis integrate shapes of up to 12 half-waves exactly; what is left is rounding."""
    plate = dataclasses.replace(PLATE, length_x_m=0.5, width_y_m=0.4)
    f = thick_functions(plate, ThicknessShear(), 65000.0)
    small = np.flatnonzero((f.i <= 12) & (f.j <= 12))
    swing = small[(f.i[small] > 0) & (f.j[small] > 0)]
    shear_x, shear_y = small[f.i[small] == 0][:2], small[f.j[small] == 0][:2]
    # The first bending modes, some higher ones, the last (these are of the second and the third
    # kind), and the two families that only shear.
    chosen = np.concatenate([swing[:4], swing[60:63], swing[-3:], shear_x, shear_y])
    assert len(shear_x) == 2 and len(shear_y) == 2
    f = pick(f, chosen)
    r = thick_rigidities(plate, ThicknessShear())

    g, w = leggauss(40)
    x, y = (0.5 * n * (g + 1.0) for n in (plate.length_x_m, plate.width_y_m))
    gx, gy = np.meshgrid(x, y, indexing="ij")
    area = np.outer(0.5 * plate.length_x_m * w, 0.5 * plate.width_y_m * w).ravel()
    d = f.fields(gx.ravel(), gy.ravel())

    def total(factor: float, a: np.ndarray, b: np.ndarray | None = None) -> np.ndarray:
        """factor times the integral of a b over the plate, for every pair of functions."""
        return factor * (a * area[:, None]).T @ (a if b is None else b)

    kinetic = total(r.rho_h, d.w) + total(r.j_x, d.psi_x) + total(r.j_y, d.psi_y)
    coupled = total(r.d_12, d.psi_x_x, d.psi_y_y)
    strain = (
        total(r.d_x, d.psi_x_x)
        + total(r.d_y, d.psi_y_y)
        + coupled
        + coupled.T
        + total(r.d_66, d.psi_x_y + d.psi_y_x)
        + total(r.a_x, d.w_x + d.psi_x)
        + total(r.a_y, d.w_y + d.psi_y)
        + total(r.rho_h * r.crown_omega2, d.w)
    )
    np.testing.assert_allclose(kinetic, np.eye(len(chosen)), atol=1e-11)
    top = f.omega2.max()
    np.testing.assert_allclose(strain / top, np.diag(f.omega2 / top), atol=1e-11)


@pytest.mark.parametrize("thick", [False, True])
def test_fields_are_the_derivatives_they_say(thick):
    """Every derivative of fields() against a central difference of the field it belongs to. The
    step of 1e-5 m leaves (k step)^2 / 6, below 1e-6 for these waves, and rounding of the same
    size (measured 2e-7 of the largest value)."""
    f = thick_functions(PLATE, ThicknessShear(), 4000.0) if thick else thin_functions(PLATE, 4000.0)
    x, y, e = np.array([0.31, 1.234, 1.9]), np.array([0.2, 0.777, 1.31]), 1e-5
    here = f.fields(x, y)
    dx = (f.fields(x + e, y), f.fields(x - e, y))
    dy = (f.fields(x, y + e), f.fields(x, y - e))
    for name, field, (hi, lo) in (
        ("w_x", "w", dx),
        ("w_y", "w", dy),
        ("w_xx", "w_x", dx),
        ("w_xy", "w_x", dy),
        ("w_yy", "w_y", dy),
        ("psi_x_x", "psi_x", dx),
        ("psi_x_y", "psi_x", dy),
        ("psi_y_x", "psi_y", dx),
        ("psi_y_y", "psi_y", dy),
    ):
        want = (getattr(hi, field) - getattr(lo, field)) / (2.0 * e)
        got = getattr(here, name)
        np.testing.assert_allclose(got, want, atol=2e-6 * np.abs(got).max(), err_msg=name)
    if not thick:  # the thin plate's upright lines stay at right angles to it
        np.testing.assert_allclose(here.psi_x, -here.w_x, rtol=1e-12)
        np.testing.assert_allclose(here.psi_y, -here.w_y, rtol=1e-12)


def test_the_thick_plates_constants():
    """The thick plate's constants against their formulas worked out by hand for a plate of 11, 0.8
    and 0.7 GPa, 9 mm thick, with the ribs' ten times D_y and three tenths more mass. The ribs carry
    their part of the shear along y and of the turning about x: 86% and 40%."""
    r = thick_rigidities(PLATE, ThicknessShear())
    want = {
        "d_x": 674.970,
        "d_y": 490.887,
        "d_12": 18.1628,
        "d_66": 42.525,
        "a_x": 5.0325e6,
        "a_y": 1.75725e6,
        "rho_h": 5.031,
        "j_x": 3.39592e-5,
        "j_y": 4.33928e-5,
    }
    for name, value in want.items():
        assert getattr(r, name) == pytest.approx(value, rel=2e-6), name


def test_a_thick_plate_is_thin_for_long_waves():
    """Mode for mode the thick plate is softer than the thin one, since it can also shear, and the
    longer the wave the less: the shear's share is D k^2 / A, below 1e-3 for the first mode, whose
    stiffness is mostly the crown's, which both plates have. By 1.5 kHz the thick plate's modes lie
    up to a third lower."""
    thin = thin_functions(PLATE, 1500.0)
    thick = thick_functions(PLATE, ThicknessShear(), 1500.0)
    by_pair = {(i, j): f for i, j, f in zip(thick.i, thick.j, thick.freq_hz, strict=True)}
    pairs = zip(thin.i, thin.j, thin.freq_hz, strict=True)
    ratio = np.array([by_pair[i, j] / f for i, j, f in pairs])
    assert np.all(ratio < 1.0)
    assert ratio[0] > 0.9995
    assert ratio.min() > 0.6


# ==================================================================================================
# The bridge by itself
# ==================================================================================================


def test_a_sections_constants():
    """The closed forms against handbook values: a rectangle's area and second moments, and its
    torsion constant, J = beta a b^3 with the sides a >= b and beta = 0.1406 for a square, 0.229 for
    two to one, and 1/3 for a thin strip (Timoshenko and Goodier's table; the fit that Section uses
    is within 0.3% of it). Turned by a quarter, the two bendings change places and the torsion stays
    as it is."""
    for a, b, beta in ((0.03, 0.03, 0.1406), (0.05, 0.025, 0.229), (0.5, 0.005, 0.333 * 0.9937)):
        upright, flat = Section(width_m=b, height_m=a), Section(width_m=a, height_m=b)
        assert upright.torsion_m4 == pytest.approx(beta * a * b**3, rel=3e-3)
        assert flat.torsion_m4 == upright.torsion_m4
        assert upright.inertia_n_m4 == flat.inertia_z_m4 == pytest.approx(b * a**3 / 12.0)
        assert upright.inertia_z_m4 == flat.inertia_n_m4 == pytest.approx(a * b**3 / 12.0)
        assert upright.area_m2 == pytest.approx(a * b)


def test_the_curve_passes_by_the_landing_points():
    """The curve is as smooth as a sawn bridge, and what it misses of the points is scatter: 2 to 3
    mm in the root mean square and at most 14 mm, with no likeness from one key to the next. It is
    bent one way and back, at most twice, and nowhere tighter than a radius of half a metre. And a
    string at y lands where the curve has that y. Of points that do not scatter it misses half a
    millimetre, as it is told to, and scatter_m() finds the scatter that was put in."""
    spec = BridgedBoardSpec()
    keys = bs.landing_points(spec.plate, spec.layout, bs.default_lengths())
    split = spec.layout.first_treble_note - bs.LOWEST_NOTE
    for curve, points in zip(bridge_curves(spec), (keys[:split], keys[split:]), strict=True):
        s = curve.arc_at(points[:, 1])
        x, y = curve.place(s)
        np.testing.assert_allclose(y, points[:, 1], atol=1e-9)
        miss = x - points[:, 0]
        assert 1.0e-3 < math.sqrt(np.mean(miss**2)) < 3.01e-3
        assert np.abs(miss).max() < 14e-3
        assert abs(np.corrcoef(miss[1:], miss[:-1])[0, 1]) < 0.2
        assert np.all(np.diff(s) > 0.0)
        c = curve.frame(curve.place(np.linspace(0.02, curve.length_m - 0.02, 1000))[1])[2]
        assert np.abs(c).max() < 2.1
        assert np.count_nonzero(np.diff(np.sign(c[np.abs(c) > 0.02]))) <= 2

    y = np.linspace(0.4, 1.3, 68)
    even = 1.9 * np.exp(-3.0 * (y - 0.4))
    curve = BridgeCurve("treble", np.stack([even, y], axis=1), (0.01, 0.01))
    miss = curve.place(curve.arc_at(y))[0] - even
    assert math.sqrt(np.mean(miss**2)) < 0.51e-3
    rng = np.random.default_rng(3)
    found = [scatter_m(even + 0.002 * rng.standard_normal(68)) for _ in range(200)]
    assert np.mean(found) == pytest.approx(0.002, rel=0.03)


def test_every_string_stands_on_wood():
    """Every string of every key, at its own y, has its place on its bridge. A y beyond the bridge's
    end is refused, by a tenth of a millimeter as by a meter, and never taken for the end itself."""
    spec = BridgedBoardSpec(panel_m=0.03)
    curves = bridge_curves(spec)
    keys = bs.landing_points(spec.plate, spec.layout, bs.default_lengths())
    for k, strings in enumerate(bs.default_unisons()):
        curve = curves[0 if bs.LOWEST_NOTE + k < spec.layout.first_treble_note else 1]
        y = keys[k, 1] + 0.004 * (np.arange(strings) - 0.5 * (strings - 1))
        s = curve.arc_at(y)
        assert (s > 0.003).all() and (s < curve.length_m - 0.003).all(), k
        np.testing.assert_allclose(curve.place(s)[1], y, atol=1e-9)
    for curve in curves:
        _, ends = curve.place(np.array([0.0, curve.length_m]))
        for y in (ends[0] - 1e-4, ends[1] + 1e-4, ends[0] - 1.0, ends[1] + 1.0):
            with pytest.raises(ValueError, match=curve.name):
                curve.arc_at(np.array([y]))


def test_the_frame_turns_as_the_curvature_says():
    """t is the way the curve goes, n = z x t, and dt/ds = c n: against differences of place() and
    frame() over 1 mm. Such a difference is right to e^2 / 6 times a higher derivative, and the arc
    length comes from a table with straight pieces between its 20,001 entries (measured 5e-6 in t
    and 2e-3 / m in its turning)."""
    e = 5e-4
    for curve in bridge_curves(BridgedBoardSpec()):
        # Away from the ends, where the curve goes on straight and its curvature jumps to 0.
        s = np.linspace(0.05, curve.length_m - 0.05, 57)
        t, n, c = curve.frame(curve.place(s)[1])
        ahead, behind = np.stack(curve.place(s + e), 1), np.stack(curve.place(s - e), 1)
        np.testing.assert_allclose((ahead - behind) / (2 * e), t, atol=2e-5)
        np.testing.assert_allclose(n, np.stack([-t[:, 1], t[:, 0]], 1), atol=1e-15)
        t_ahead = curve.frame(curve.place(s + e)[1])[0]
        t_behind = curve.frame(curve.place(s - e)[1])[0]
        np.testing.assert_allclose((t_ahead - t_behind) / (2 * e), c[:, None] * n, atol=2e-2)
        assert np.abs(c).max() > 0.5  # it is curved: the test would pass on a straight line too


def test_own_functions_and_their_slopes():
    """The B-splines add up to 1 everywhere; their slopes are central differences of them; and the
    line's own points integrate the products of any two exactly, here against four times as many."""
    curve = bridge_curves(BridgedBoardSpec(panel_m=0.02))[1]
    s = np.linspace(0.0, curve.length_m, 1001)
    value, _ = curve.own_functions(s)
    np.testing.assert_allclose(value.sum(axis=1), 1.0, atol=1e-13)
    inner = s[5:-5]
    slope = curve.own_functions(inner)[1]
    ahead, behind = (curve.own_functions(inner + d)[0] for d in (1e-6, -1e-6))
    np.testing.assert_allclose(slope, (ahead - behind) / 2e-6, atol=1e-6 * np.abs(slope).max())

    v, d = curve.own_functions(curve.s)
    g, w = leggauss(16)
    edges = np.linspace(0.0, curve.length_m, curve.panels + 1)
    fine = (0.5 * (edges[1:] + edges[:-1])[:, None] + 0.5 * np.diff(edges)[:, None] * g).ravel()
    fine_w = (0.5 * np.diff(edges)[:, None] * w).ravel()
    vf, df = curve.own_functions(fine)
    for a, b in ((v, vf), (d, df)):
        want = (b * fine_w[:, None]).T @ b
        np.testing.assert_allclose((a * curve.weight[:, None]).T @ a, want, atol=1e-13 * want.max())


# ==================================================================================================
# Both together
# ==================================================================================================


class NoSideways(Section):
    """A section that bends sideways without any effort: for comparisons with a theory that has no
    such bending."""

    @property
    def inertia_z_m4(self) -> float:
        """I_z = 0."""
        return 0.0


def small_board(**changes) -> BridgedBoardSpec:
    """A board up to 1 kHz on coarse bridges, thin unless told otherwise."""
    base = {"plate": PLATE, "shear": None, "cap_hz": 1000.0, "panel_m": 0.02}
    return BridgedBoardSpec(**{**base, **changes})


@pytest.mark.parametrize("shear", [None, ThicknessShear()])
def test_a_bridge_of_air_changes_nothing(shear):
    """With wood that weighs and resists next to nothing the modes are the bare plate's (measured
    3e-9 in frequency), and all their strain energy and loss are the plate's. Such wood makes the
    matrices nearly singular: up to 5e-8 of a mode's strain energy is rounding in the bridge, more
    or less with the number of threads. The wood loses 25 times as much as the plate, so the decay
    is off by 24 times that."""
    air = dataclasses.replace(
        sugar_maple(), density_kg_m3=1e-9, youngs_pa=1e-3, shear_pa=1e-4, loss_factor=0.5
    )
    board = BridgedBoard(small_board(shear=shear, wood=air))
    bare = board.plate.freq_hz[board.plate.freq_hz < 1000.0]
    modes = board.modes()
    np.testing.assert_allclose(modes.freq_hz, bare, rtol=1e-7)
    np.testing.assert_allclose(modes.bridge_share, 0.0, atol=1e-6)
    np.testing.assert_allclose(modes.decay_per_s, 0.01 * 2.0 * math.pi * bare, rtol=2.4e-5)


class RigidMotions:
    """In place of the plate's functions, a board that moves as a rigid body: up along z, and about
    x and about y by one radian; and its upper surface, where the bridges stand, along x, along y
    and about z. The board leans by psi, so the surface at -h/2 moves by -(h/2) psi."""

    thickness_m = PLATE.thickness_m
    count = 6
    omega2 = np.ones(6)
    turn = np.array([[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 0], [0, 0, 0], [0, 0, 1.0]])
    """Each motion's rotation vector."""

    def fields(self, x: np.ndarray, y: np.ndarray) -> SurfaceFields:
        """As PlateFunctions.fields()."""
        one, zero, f = np.ones_like(x), np.zeros_like(x), -2.0 / self.thickness_m

        def stack(*columns: np.ndarray) -> np.ndarray:
            return np.stack(columns, axis=1)

        none = stack(*[zero] * 6)
        return SurfaceFields(
            w=stack(one, y, -x, zero, zero, zero),
            w_x=stack(zero, zero, -one, zero, zero, zero),
            w_y=stack(zero, one, zero, zero, zero, zero),
            w_xx=none,
            w_xy=none,
            w_yy=none,
            psi_x=stack(zero, zero, one, f * one, zero, -f * y),
            psi_y=stack(zero, -one, zero, zero, f * one, f * x),
            psi_x_x=none,
            psi_x_y=stack(zero, zero, zero, zero, zero, -f * one),
            psi_y_x=stack(zero, zero, zero, zero, zero, f * one),
            psi_y_y=none,
        )


def test_a_bridge_moved_as_a_rigid_body():
    """A bridge that is carried along and turned as one piece is not strained: all six strains
    vanish, which only the right terms with the curvature do. And its kinetic energy is that of two
    solid curved bars with a line of pins on top, here summed up over their volume.

    The bridges are two arcs of a circle here, curved the one way and the other by 1 / m, about as
    much as the piano's. What is left of the strain energy is the splines' error in following the
    turning directions."""
    plate = RigidMotions()
    spec = small_board(
        bass=Section(width_m=0.032, height_m=0.050, pins_kg_m=0.15),
        treble=Section(width_m=0.028, height_m=0.025, pins_kg_m=0.30),
    )
    y = np.linspace(0.2, 1.1, 61)
    arc = np.sqrt(1.0 - (y - 0.5) ** 2)
    curves = [
        BridgeCurve(name, np.stack([x, y], axis=1), (0.0, 0.0), miss_rms_m=0.0, panel_m=0.01)
        for name, x in (("bass", 0.3 + arc), ("treble", 1.7 - arc))
    ]
    board = BridgedBoard(spec, plate=plate, curves=curves)
    motion = np.zeros((board.coordinates, 6))
    motion[:6, :6] = np.eye(6)
    want = np.eye(6)  # the stand-in for the plate's own mass
    first = 6
    g = np.array([-1.0, 1.0]) / math.sqrt(3.0)  # two Gauss points: exact for squares
    for curve, sec in zip(board.curves, board.sections, strict=True):
        count = curve.own_count
        value, _ = curve.own_functions(curve.s)
        x, y = curve.place(curve.s)
        n = curve.frame(y)[1]
        # theta = turn . n and chi = turn . z, as sums of the splines.
        for k, target in (
            (0, n @ plate.turn[:, :2].T),
            (1, np.outer(np.ones(len(x)), plate.turn[:, 2])),
        ):
            motion[first + k * count : first + (k + 1) * count] = np.linalg.lstsq(value, target)[0]
        first += 2 * count
        # The bar as points: across the width and up the height at every point of the line, and the
        # pins at the cap.
        rho = spec.wood.density_kg_m3
        lumps = [
            (0.5 * sec.width_m * a, 0.5 * sec.height_m * (1.0 + b), 0.25 * rho * sec.area_m2)
            for a in g
            for b in g
        ]
        for across, up, line_mass in [*lumps, (0.0, sec.height_m, sec.pins_kg_m)]:
            at = np.stack(
                [x + across * n[:, 0], y + across * n[:, 1], np.full(len(x), -up)], axis=1
            )
            at[:, 2] -= 0.5 * plate.thickness_m
            speed = np.cross(plate.turn[None, :, :], at[:, None, :])  # (points, motions, xyz)
            speed[:, 0, 2] += 1.0
            # The last three motions are those of the surface at -h/2, not of the middle.
            speed[:, 3, 0] += 1.0
            speed[:, 4, 1] += 1.0
            want += np.einsum("pmi,pni,p->mn", speed, speed, line_mass * curve.weight)
    strain = motion.T @ board.stiffness @ motion - np.eye(6)
    np.testing.assert_allclose(strain, 0.0, atol=0.01)
    np.testing.assert_allclose(motion.T @ board.mass @ motion, want, atol=1e-6 * want.max())


@pytest.mark.parametrize("held", [False, True])
def test_the_slender_bridge_is_eulers(held):
    """A bridge that hardly shears (100,000 times as stiff that way) keeps its sections at right
    angles to its line. Then its rotations are the board's slopes, theta = -w', and its energy is a
    line integral of the board's curvatures alone,

        E I_n (t.H t)^2 + G J (t.H n)^2 + [foot held] E A e^2 (t.H t)^2,    e = (h + H_b) / 2,

    with H the matrix of w's second derivatives; and its cap is the end of a lever h/2 + H_b on the
    board's slope. The static compliance made from that, at eleven places on each bridge and in all
    three directions, must be the module's. So this holds the kinematics, the terms with the
    curvature of the line, the foot and the three directions of the cap.

    What is left comes from the shear that remains, which lets go within the last millimetres at the
    free ends, and from the splines, which cannot follow a slope exactly and are held to it with
    great force: at most 0.7% near the ends and 0.2% in the middle of a bridge, on panels of 2 mm
    (measured). On the generator's own 4 mm it would be 2.7% and 0.6%, for this stiffness, which no
    wood has."""
    wood = sugar_maple()
    stiff = dataclasses.replace(wood, shear_correction=1e5 * wood.shear_correction)
    sections = {
        "bass": NoSideways(width_m=0.032, height_m=0.050),
        "treble": NoSideways(width_m=0.028, height_m=0.025),
    }
    spec = small_board(foot_held=held, wood=stiff, panel_m=0.002, **sections)
    board = BridgedBoard(spec)
    f, h = board.plate, spec.plate.thickness_m
    k = np.diag(f.omega2)
    rows, want_rows = [], []
    for b, curve in enumerate(board.curves):
        sec = board.sections[b]
        t, n, _ = curve.frame(curve.place(curve.s)[1])
        d = f.fields(*curve.place(curve.s))
        tx, ty, nx, ny = t[:, :1], t[:, 1:], n[:, :1], n[:, 1:]
        bend = tx * tx * d.w_xx + 2.0 * tx * ty * d.w_xy + ty * ty * d.w_yy
        twist = tx * nx * d.w_xx + (tx * ny + ty * nx) * d.w_xy + ty * ny * d.w_yy
        e = 0.5 * (h + sec.height_m)
        stiffness = wood.youngs_pa * (sec.inertia_n_m4 + (sec.area_m2 * e * e if held else 0.0))
        along = curve.weight[:, None]
        k += stiffness * (bend * along).T @ bend
        k += wood.shear_pa * sec.torsion_m4 * (twist * along).T @ twist

        s = np.linspace(0.03, curve.length_m - 0.03, 11)
        rows += board.cap_rows(b, s)
        g = f.fields(*curve.place(s))
        lever = 0.5 * h + sec.height_m
        want_rows += [g.w, lever * g.w_y, lever * g.w_x]
    got = board.static_compliance(np.vstack(rows))
    r = np.vstack(want_rows)
    want = r @ np.linalg.solve(k, r.T)
    size = np.sqrt(np.outer(np.diag(want), np.diag(want)))
    error = (np.abs(got - want) / size).reshape(6, 11, 6, 11)
    assert error.max() < 0.01
    assert error[:, 3:8, :, 3:8].max() < 0.003


class Sideways:
    """In place of the plate's functions, one that pushes the surface along x and does nothing else:
    U_F = sin(ky y)."""

    thickness_m = PLATE.thickness_m
    count = 1
    omega2 = np.ones(1)

    def __init__(self, ky: float) -> None:
        self.ky = ky

    def fields(self, x: np.ndarray, y: np.ndarray) -> SurfaceFields:
        """As PlateFunctions.fields()."""
        f, none = -2.0 / self.thickness_m, np.zeros((len(y), 1))
        names = [field.name for field in dataclasses.fields(SurfaceFields)]
        rows = dict.fromkeys(names, none)
        rows["psi_x"] = f * np.sin(self.ky * y)[:, None]
        rows["psi_x_y"] = f * self.ky * np.cos(self.ky * y)[:, None]
        return SurfaceFields(**rows)


@pytest.mark.parametrize("sideways", [False, True])
@pytest.mark.parametrize("half_waves", [10, 30, 60])
def test_a_straight_bridge_shears_as_timoshenkos(half_waves, sideways):
    """A straight bridge on the plate's middle line, bent into the shape W sin(ky y) by one
    function: up and down by sin(pi x / a) sin(ky y), which neither tilts nor twists it there, or
    sideways by a surface that moves so. Held to that shape the bridge can only choose its rotation,
    and Timoshenko's beam with free ends chooses

        E I theta'' = S (theta + w'),    theta' = 0 at both ends,    S = kappa G A,

    whose solution is -w' / (1 + ky^2 E I / S) and two parts that fade within sqrt(E I / S) = 2.6 cm
    of the ends. The stiffness it adds is S int w' (w' + theta) ds. At 60 half-waves (ky = 130
    rad/m) that is a thirteenth of what a beam without shear would have."""
    ky = half_waves * math.pi / PLATE.width_y_m
    section = Section(width_m=0.028, height_m=0.025)
    if sideways:
        one, amplitude, inertia = Sideways(ky), 1.0, section.inertia_z_m4
    else:
        f = thin_functions(PLATE, 40000.0)
        one = pick(f, np.flatnonzero((f.i == 1) & (f.j == half_waves)))
        amplitude, inertia = one.amp_w[0], section.inertia_n_m4
    ends = 0.05, 1.40
    y = np.linspace(*ends, 40)
    middle = np.stack([np.full(40, 0.5 * PLATE.length_x_m), y], axis=1)
    curve = BridgeCurve("straight", middle, (0.0, 0.0))
    spec = BridgedBoardSpec(plate=PLATE, shear=None, foot_held=False, bass=section)
    board = BridgedBoard(spec, plate=one, curves=[curve])
    row = np.zeros((1, board.coordinates))
    row[0, 0] = 1.0  # the function's own coordinate
    stiffness = 1.0 / board.static_compliance(row)[0, 0] - one.omega2[0]

    bending = spec.wood.youngs_pa * inertia
    shear = spec.wood.shear_correction * spec.wood.shear_pa * section.area_m2
    fade = math.sqrt(shear / bending)  # per metre
    at = curve.place(curve.s)[1]
    w_s = amplitude * ky * np.cos(ky * at)
    p = amplitude * ky / (1.0 + ky**2 * bending / shear)
    size = p * ky / (fade * math.sinh(fade * (ends[1] - ends[0])))
    theta = (
        -p * np.cos(ky * at)
        + size * math.sin(ky * ends[0]) * np.cosh(fade * (ends[1] - at))
        - size * math.sin(ky * ends[1]) * np.cosh(fade * (at - ends[0]))
    )
    want = shear * np.sum(w_s * (w_s + theta) * curve.weight)
    assert stiffness == pytest.approx(want, rel=1e-4)


def test_the_static_compliance_is_the_sum_of_all_modes():
    """R K^-1 R^T, from one solve, against the sum over every mode of the whole problem, those of
    the bridges' own rotations included, divided by omega^2: the same two matrices by another way
    (measured 2e-7 of the largest entry). The part that the modes below the cap leave has no
    negative eigenvalue: it is a spring that cannot give energy."""
    spec = small_board(shear=ThicknessShear(), cap_hz=400.0, panel_m=0.05)
    board = BridgedBoard(spec)
    s = [np.linspace(0.05, c.length_m - 0.05, 7) for c in board.curves]
    rows = np.vstack([r for b in range(2) for r in board.cap_rows(b, s[b])])
    c = board.static_compliance(rows)
    np.testing.assert_array_equal(c, c.T)
    modes = board.modes(math.inf)
    assert modes.count == board.coordinates
    g = rows @ modes.shapes / (2.0 * math.pi * modes.freq_hz)
    np.testing.assert_allclose(g @ g.T, c, atol=1e-6 * np.abs(c).max())
    kept = modes.freq_hz < 400.0
    rest = np.linalg.eigvalsh(c - g[:, kept] @ g[:, kept].T)
    assert rest[0] > -1e-9 * rest[-1]
    with pytest.raises(RuntimeError):
        board.static_compliance(rows)
    with pytest.raises(RuntimeError):
        board.modes()


# ==================================================================================================
# The microphones, and the table
# ==================================================================================================


@pytest.fixture(scope="module")
def board_with_modes():
    """A small thick board with its modes, for the microphones."""
    board = BridgedBoard(small_board(shear=ThicknessShear(), cap_hz=1500.0))
    return board, board.modes()


def test_mic_weights_match_a_plain_quadrature(board_with_modes):
    """Five modes against Rayleigh's integral written out: a grid of 4 mm and one of 8 mm, whose
    errors go with the square of the step and are removed by taking (4 fine - coarse) / 3. At 2.5 m
    and close by, at 0.25 m; within 1e-5 of the loudest mode (measured 2.4e-6). A mic on the other
    side of the board hears the opposite sign."""
    board, modes = board_with_modes
    f, a, b = board.plate, PLATE.length_x_m, PLATE.width_y_m
    mics = (*bs.DEFAULT_MICS, bs.MicSpec(-0.30, -0.40, 0.25), bs.MicSpec(-0.30, -0.40, -0.25))
    shapes = modes.shapes[: f.count]
    accel, vel = mic_weights(f, shapes, modes.freq_hz, mics)
    omega = 2.0 * math.pi * modes.freq_hz
    got = accel - 1j * vel / omega

    def plain(n: int, mic: bs.MicSpec, step: float) -> complex:
        nx, ny = round(a / step), round(b / step)
        x, y = (np.arange(nx) + 0.5) * a / nx, (np.arange(ny) + 0.5) * b / ny
        left = np.sin(np.outer(x, f.i * math.pi / a)) * (f.amp_w * shapes[:, n])
        phi = left @ np.sin(np.outer(y, f.j * math.pi / b)).T
        dx, dy = x[:, None] - 0.5 * a - mic.dx_m, y[None, :] - 0.5 * b - mic.dy_m
        r = np.sqrt(dx**2 + dy**2 + mic.z_m**2)
        r_0 = math.sqrt(mic.dx_m**2 + mic.dy_m**2 + mic.z_m**2)
        wave = np.exp(-1j * omega[n] / bs.SOUND_SPEED_M_S * (r - r_0)) / r
        area = (a / nx) * (b / ny)
        return bs.AIR_DENSITY_KG_M3 / (2.0 * math.pi) * area * (phi * wave).sum()

    for m, mic in enumerate(mics[:3]):
        for n in (0, 3, 30, 120, modes.count - 1):
            want = (4.0 * plain(n, mic, 0.004) - plain(n, mic, 0.008)) / 3.0
            assert abs(got[m, n] - want) < 1e-5 * np.abs(got[m]).max(), (m, n)
    np.testing.assert_array_equal(accel[3], -accel[2])
    np.testing.assert_array_equal(vel[3], -vel[2])


def test_far_away_the_weights_are_the_far_fields():
    """500 m from the bare board the near field is the far field of board_standin.py, whose closed
    form shares no code with it: the board's modes themselves, every one within 1% of the loudest
    (measured 0.3%; what is left falls with the distance)."""
    f = thin_functions(PLATE, 1500.0)
    modes = bs.plate_modes(PLATE)
    d = np.array([0.35, -0.40, 2.5])
    d *= 500.0 / np.linalg.norm(d)
    mic = bs.MicSpec(*d)
    accel, vel = mic_weights(f, np.eye(f.count), f.freq_hz, (mic,))
    # board_standin's modes have the amplitude 1 and the mass M / 4: here their mass is 1 kg.
    scale = 1.0 / np.sqrt(modes.mass_kg)
    want_a, want_v, _ = bs.radiation_weights(
        PLATE, modes, mic, bs.AIR_DENSITY_KG_M3, bs.SOUND_SPEED_M_S
    )
    np.testing.assert_allclose(accel[0], want_a * scale, atol=0.01 * np.abs(want_a * scale).max())
    np.testing.assert_allclose(
        vel[0] / modes.omega, want_v / modes.omega * scale, atol=0.01 * np.abs(want_a * scale).max()
    )


def test_a_table_holds_its_boards_own_numbers():
    """Every array of a small thick board's table, put together a second time from the board's own
    functions: string by string, each landing point from its key's, and a segment's rows as the mean
    of 400 points along it in place of 64 Gauss points. Only the modes' signs are free, and those of
    the table's ports are taken. The decays are those of the loss factors, 0.02 for the plate and
    0.01 for the maple, shared as the strain energy is."""
    spec = board_table.BoardTableSpec(
        board=small_board(shear=ThicknessShear(), cap_hz=600.0, panel_m=0.03), along=True
    )
    t = board_table.make_table(spec)
    board = BridgedBoard(spec.board, np.array(spec.length_m))
    keys = bs.landing_points(spec.board.plate, spec.board.layout, np.array(spec.length_m))
    rows, places, bridge_of = ([], [], []), [], []
    for k, strings in enumerate(bs.default_unisons()):
        bridge = 0 if bs.LOWEST_NOTE + k < spec.board.layout.first_treble_note else 1
        for u in range(strings):
            y = keys[k, 1] + 0.004 * (u - 0.5 * (strings - 1))
            s = board.curves[bridge].arc_at(np.array([y]))
            for axis, one in zip(rows, board.cap_rows(bridge, s), strict=True):
                axis.append(one[0])
            places.append((s[0], y))
            bridge_of.append(bridge)
    r = np.vstack([np.array(axis) for axis in rows])
    compliance = board.static_compliance(r)
    halves = []
    for seg in bs.segments(
        spec.board.plate, spec.board.layout, np.array(spec.length_m), np.array(spec.strings)
    )[0]:
        bridge = 0 if seg.bridge == "bass" else 1
        s0, s1 = board.curves[bridge].arc_at(seg.polyline[[0, -1], 1])
        points = s0 + (np.arange(400) + 0.5) * (s1 - s0) / 400
        halves.append([x.mean(0) for x in board.cap_rows(bridge, points)[:2]])
    seg_rows = np.array(halves).transpose(1, 0, 2).reshape(32, -1)
    modes = board.modes()

    def near(got: np.ndarray, want: np.ndarray, within: float) -> None:
        np.testing.assert_allclose(got, want, rtol=0.0, atol=within * np.abs(want).max())

    ports = r @ modes.shapes
    sign = np.sign((ports * t["port.weight"]).sum(axis=0))
    near(t["mode.freq_hz"], modes.freq_hz, 1e-9)
    near(t["port.weight"] * sign, ports, 1e-6)
    near(t["port.compliance"], compliance, 1e-9)
    near(t["segment.weight"] * sign, seg_rows @ modes.shapes, 1e-4)
    near(t["mode.bridge_share"], modes.bridge_share, 1e-9)
    share = t["mode.bridge_share"]
    assert share.min() < 0.1 and share.max() > 0.2  # so that the two woods can be told apart
    near(
        t["mode.decay_per_s"],
        (0.02 * (1.0 - share) + 0.01 * share) * math.pi * t["mode.freq_hz"],
        1e-12,
    )
    assert (t["mode.mass_kg"] == 1.0).all() and (t["mode.role"] == 0).all()
    np.testing.assert_allclose(t["string.arc_m"], [p[0] for p in places], atol=1e-9)
    np.testing.assert_allclose(t["string.place_m"][:, 1], [p[1] for p in places], atol=1e-9)
    np.testing.assert_array_equal(t["string.bridge"], bridge_of)
    accel, vel = mic_weights(
        board.plate, modes.shapes[: board.plate.count], modes.freq_hz, bs.DEFAULT_MICS
    )
    near(t["mic.acceleration"] * sign, accel, 1e-6)
    near(t["mic.velocity"] * sign, vel, 1e-6)
    for j, mic in enumerate(bs.DEFAULT_MICS):
        assert t["mic.place_m"][j].tolist() == [mic.dx_m, mic.dy_m, mic.z_m]
        far = math.sqrt(mic.dx_m**2 + mic.dy_m**2 + mic.z_m**2)
        assert t["mic.distance_m"][j] == pytest.approx(far, rel=1e-12)


def test_a_small_board_table(tmp_path, monkeypatch, capsys):
    """The whole command on a small board: the table holds every string's rows in their order, says
    what it was made from, is not computed twice, and is the same bytes when it is."""
    monkeypatch.setattr(
        board_table,
        "BridgedBoardSpec",
        lambda **k: BridgedBoardSpec(**{**k, "panel_m": 0.03}),
    )
    command = [str(tmp_path), "--plate", "thin", "--foot", "sliding", "--cap-hz", "300"]
    assert board_table.main([*command, "--along"]) == 0
    (path,) = tmp_path.glob("*.pmt")
    t = mode_table.read(path)
    assert path.name.startswith("board-thin-sliding-0.3k-")
    assert t.recipe["board"]["foot_held"] is False and t.recipe["board"]["shear"] is None

    # The strings: one, two or three a key, side by side, the bass bridge's first.
    note, place = t["string.note"], t["string.place_m"]
    np.testing.assert_array_equal(np.bincount(note)[21:], bs.default_unisons())
    np.testing.assert_array_equal(t["string.bridge"], note >= bs.BridgeSpec().first_treble_note)
    c4 = np.flatnonzero(note == 60)
    np.testing.assert_allclose(np.diff(place[c4, 1]), 0.004, atol=1e-9)

    # The rows are the bridge's own: the last string's, in all three directions.
    spec = BridgedBoardSpec(shear=None, cap_hz=300.0, foot_held=False, panel_m=0.03)
    board = BridgedBoard(spec)
    rows = np.vstack(board.cap_rows(1, t["string.arc_m"][-1:]))
    modes = board.modes()
    n = modes.count
    assert t["port.weight"].shape == (3 * len(note), n) and t["segment.weight"].shape == (32, n)
    got = t["port.weight"][len(note) * np.array([1, 2, 3]) - 1]
    np.testing.assert_allclose(np.abs(got), np.abs(rows @ modes.shapes), atol=1e-9)

    # The modes' part of the compliance is within the whole.
    g = t["port.weight"] / (2.0 * math.pi * t["mode.freq_hz"])
    rest = np.linalg.eigvalsh(t["port.compliance"] - g @ g.T)
    assert rest[0] > -1e-9 * rest[-1]
    assert t["mode.complete_to_hz"][0] == 300.0 and t["mode.freq_hz"].max() < 300.0
    assert t["mic.acceleration"].shape == t["mic.velocity"].shape == (2, n)

    before = path.read_bytes()
    capsys.readouterr()
    assert board_table.main([*command, "--along"]) == 0
    assert "is there already" in capsys.readouterr().out
    assert board_table.main([*command, "--along", "--again"]) == 0
    assert path.read_bytes() == before
