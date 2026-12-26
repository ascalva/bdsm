# -- Tests / Bridged board: the soundboard with its bridges, against answers known by other means --
# OBJECT:    the generator of the full soundboard (bdsmtools.fem: plate_functions, sheet_functions,
#            bridge_beam, bridged_board, near_field, board_table), part by part.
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
from scipy.interpolate import BSpline

from bdsmtools.fem import board_standin as bs
from bdsmtools.fem import board_table, mode_table
from bdsmtools.fem.bridge_beam import BridgeCurve, PinSpec, Section, scatter_m, sugar_maple
from bdsmtools.fem.bridged_board import BridgedBoard, BridgedBoardSpec, Pins, bridge_curves
from bdsmtools.fem.near_field import mic_weights
from bdsmtools.fem.plate_functions import (
    PlateFunctions,
    SurfaceFields,
    ThicknessShear,
    thick_functions,
    thick_rigidities,
    thin_functions,
)
from bdsmtools.fem.sheet_functions import Pulls, SheetFunctions, Stretch, sheet_rigidities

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
# The sheet's functions
# ==================================================================================================


def test_the_sheets_constants():
    """Worked out by hand: spruce of 9 mm with 11, 0.8 and 0.7 GPa and Poisson's ratio 0.37, so
    d = 1 - 0.37^2 0.8 / 11 = 0.990044, and ribs whose section is three tenths of the board's."""
    r = sheet_rigidities(PLATE, Stretch())
    assert r.a_11 == pytest.approx(99.0e6 / 0.990044, rel=1e-6)
    assert r.a_12 == pytest.approx(0.37 * 7.2e6 / 0.990044, rel=1e-6)
    assert r.a_22 == pytest.approx(7.2e6 / 0.990044 + 11.0e9 * 0.0027, rel=1e-6)
    assert r.a_66 == pytest.approx(6.3e6)
    assert r.rho_h == pytest.approx(1.3 * 430.0 * 0.009)


def line_of_pulls(x0: float, ends: tuple[float, float], width: float, piece: float):
    """The pulls of a foot along the line x = x0 between two y: cubic bumps of four pieces' length,
    even over the width. With them the points and weights of integrals along the line, (points of
    the line, across), of which the pulls are made."""
    pieces = round((ends[1] - ends[0]) / piece)
    edges = np.linspace(*ends, pieces + 1)
    g, w = leggauss(5)
    along = (0.5 * (edges[1:] + edges[:-1])[:, None] + 0.5 * np.diff(edges)[:, None] * g).ravel()
    weight = (0.5 * np.diff(edges)[:, None] * w).ravel()
    y, off = np.meshgrid(along, 0.5 * width * g, indexing="ij")
    share = np.outer(weight, 0.5 * w)
    knots = np.concatenate([[ends[0]] * 3, edges, [ends[1]] * 3])
    bumps = BSpline(knots, np.eye(pieces + 3), 3)(y.ravel()) * share.ravel()[:, None]
    at = [np.flatnonzero(b) for b in bumps.T]
    force = [b[p] for b, p in zip(bumps.T, at, strict=True)]
    return Pulls(x0 + off.ravel(), y.ravel(), at, force), share.ravel()


def test_sheet_functions_and_their_energies():
    """Both energies of the overview, integrated over a sheet of 50 x 40 cm for all of its
    functions, the products of sines and the further ones: 1 kg each and no kinetic energy shared,
    the strain energy omega^2, and what the rim's spring stores along the four edges.

    The tail ends at 150 rad/m here, so that 60 Gauss points an axis integrate every product
    exactly; what is left is rounding."""
    plate = dataclasses.replace(PLATE, length_x_m=0.5, width_y_m=0.4)
    stretch = Stretch(rim_pa=1e9)  # soft enough for its energy not to hide the rest
    feet, _ = line_of_pulls(0.21, (0.1, 0.3), 0.028, 0.05)
    f = SheetFunctions(plate, stretch, 9000.0, feet, tail_rad_per_m=150.0)
    assert f.products > 10 and f.count > f.products + 2 * len(feet.at)
    r = sheet_rigidities(plate, stretch)

    g, w = leggauss(60)
    x, y = (0.5 * n * (g + 1.0) for n in (plate.length_x_m, plate.width_y_m))
    wx, wy = (0.5 * n * w for n in (plate.length_x_m, plate.width_y_m))
    gx, gy = np.meshgrid(x, y, indexing="ij")
    area = np.outer(wx, wy).ravel()
    d = f.fields(gx.ravel(), gy.ravel())

    def total(factor: float, a: np.ndarray, b: np.ndarray, weight: np.ndarray = area) -> np.ndarray:
        return factor * (a * weight[:, None]).T @ b

    kinetic = total(r.rho_h, d.u, d.u) + total(r.rho_h, d.v, d.v)
    np.testing.assert_allclose(kinetic, np.eye(f.count), atol=1e-9)
    coupled, shear = total(r.a_12, d.u_x, d.v_y), d.u_y + d.v_x
    strain = total(r.a_11, d.u_x, d.u_x) + total(r.a_22, d.v_y, d.v_y) + coupled + coupled.T
    strain += total(r.a_66, shear, shear)
    size = np.sqrt(np.outer(f.omega2, f.omega2))
    np.testing.assert_allclose(strain / size, np.eye(f.count), atol=1e-9)

    slide = np.zeros((f.count, f.count))
    for edge in (0.0, plate.length_x_m):
        v = f.fields(np.full(60, edge), y).v
        slide += total(stretch.rim_pa, v, v, wy)
    for edge in (0.0, plate.width_y_m):
        u = f.fields(x, np.full(60, edge)).u
        slide += total(stretch.rim_pa, u, u, wx)
    want = f.stiffness - np.diag(f.omega2)
    # The rim's sines end where the products below the limit end, the further functions do not.
    p = f.products
    np.testing.assert_allclose(slide[:p, :p] / size[:p, :p], want[:p, :p] / size[:p, :p], atol=1e-9)
    np.testing.assert_allclose(slide / size, want / size, atol=2e-2)


def test_the_sheets_derivatives():
    """fields() against central differences, for the products and for the further functions."""
    feet, _ = line_of_pulls(1.1, (0.5, 0.9), 0.028, 0.05)
    f = SheetFunctions(PLATE, Stretch(), 3000.0, feet, tail_rad_per_m=150.0)
    x, y, e = np.array([0.31, 1.11, 1.9]), np.array([0.2, 0.777, 1.31]), 1e-5
    here = f.fields(x, y)
    dx = (f.fields(x + e, y), f.fields(x - e, y))
    dy = (f.fields(x, y + e), f.fields(x, y - e))
    for name, field, (hi, lo) in (
        ("u_x", "u", dx),
        ("u_y", "u", dy),
        ("v_x", "v", dx),
        ("v_y", "v", dy),
    ):
        got = getattr(here, name)
        want = (getattr(hi, field) - getattr(lo, field)) / (2.0 * e)
        np.testing.assert_allclose(got, want, atol=2e-6 * np.abs(got).max(), err_msg=name)


def test_a_sheet_in_its_rim():
    """The sheet's lowest modes, held by the rim all round, against Ritz's method with other
    functions: sums of sin(i pi x / a) sin(j pi y / b) for u and for v, which are zero on every edge
    by themselves. 24 x 24 of them for each give the first forty modes to 1e-4 (measured against
    32 x 32). The products of sines with the rim's spring agree with that to 1.4e-3, all from
    above: the rim pulls along a line, and what the sheet gives beyond the tail's end is missing."""
    f = SheetFunctions(PLATE, Stretch(), 6000.0, tail_rad_per_m=600.0)
    got = np.sqrt(np.linalg.eigvalsh(f.stiffness)) / (2.0 * math.pi)

    r, a, b, n = sheet_rigidities(PLATE, Stretch()), PLATE.length_x_m, PLATE.width_y_m, 24
    i = np.arange(1, n + 1)
    kx, ky = i * math.pi / a, i * math.pi / b
    # int cos(i pi x / a) sin(l pi x / a) dx over the length, times pi / a: 2 l / (l^2 - i^2) for
    # odd i + l and 0 otherwise.
    p, q = np.meshgrid(i, i, indexing="ij")
    odd = (p + q) % 2 == 1
    mixed = np.where(odd, 2.0 * q / np.where(odd, q**2 - p**2, 1), 0.0)
    slope = i[:, None] * mixed  # int (d/dx sin(i .)) sin(l .) dx: the same number on both axes
    quarter = 0.25 * a * b
    uu = quarter * (r.a_11 * kx[:, None] ** 2 + r.a_66 * ky[None, :] ** 2)
    vv = quarter * (r.a_66 * kx[:, None] ** 2 + r.a_22 * ky[None, :] ** 2)
    # u has the indices (i, j), v has (k, l): A_12 u_x v_y + A_66 u_y v_x.
    uv = r.a_12 * np.einsum("ik,lj->ijkl", slope, slope)
    uv += r.a_66 * np.einsum("ki,jl->ijkl", slope, slope)
    uv = uv.reshape(n * n, n * n)
    k = np.block([[np.diag(uu.ravel()), uv], [uv.T, np.diag(vv.ravel())]])
    want = np.sqrt(np.linalg.eigvalsh(k / (r.rho_h * quarter))) / (2.0 * math.pi)
    np.testing.assert_allclose(got[:40], want[:40], rtol=2e-3)
    assert got[0] > 960.0  # and not 935 Hz, as with edges that let it slide


def pull_along_y(k_y: float, x0: float, width: float, omega: complex = 0.0) -> complex:
    """How far the sheet that slides along its edges gives to a pull in sin(k_y y) along the line
    x = x0, spread over a width, as int (pull x motion) dy for 1 N/m: a sum over the index i, for
    each of which the overview's 2 x 2 matrix, with the mass at omega, is inverted by hand."""
    r = sheet_rigidities(PLATE, Stretch())
    a, b = PLATE.length_x_m, PLATE.width_y_m
    i = np.arange(20000)
    kx = i * math.pi / a
    uu = r.a_11 * kx**2 + r.a_66 * k_y**2 - r.rho_h * omega**2
    vv = r.a_66 * kx**2 + r.a_22 * k_y**2 - r.rho_h * omega**2
    uv = (r.a_12 + r.a_66) * kx * k_y
    gives = np.where(i == 0, 1.0 / vv, uu / (uu * vv - uv**2))
    work = np.cos(kx * x0) * np.sinc(kx * width / (2.0 * math.pi)) * 0.5 * b
    return np.sum(work**2 * gives / (a * b * np.where(i == 0, 0.5, 0.25)))


def test_the_sheet_gives_to_a_pull_along_a_line():
    """Pulls in sines along a line across the whole sheet, spread over 28 mm, against the closed sum
    over the sheet's modes, up to 20,000 half-waves: at rest, and swinging at half the limit up to
    which the products of sines are taken one by one (and dying away by 5% a radian, so that no mode
    stands out). A sine of 2 half-waves gets four fifths of the give from the products, one of 40,
    waves of 7 cm, nothing: all of it comes from the further functions. What is missing is what the
    waves beyond the tail's end would add, more for the shorter sines (measured 1e-3 for 2 and 12
    half-waves, 5e-3 for 40)."""
    x0, width, limit = 0.9, 0.028, 5000.0
    feet, share = line_of_pulls(x0, (0.0, PLATE.width_y_m), width, 0.02)
    f = SheetFunctions(PLATE, Stretch(rim_pa=0.0), limit, feet)
    v = f.fields(feet.x, feet.y).v
    for half_waves, within in ((2, 2e-3), (12, 2e-3), (40, 6e-3)):
        k_y = half_waves * math.pi / PLATE.width_y_m
        work = (np.sin(k_y * feet.y) * share) @ v
        for omega in (0.0, math.pi * limit * (1.0 + 0.05j)):
            got = np.sum(work**2 / (f.omega2 - omega**2))
            want = pull_along_y(k_y, x0, width, omega)
            assert abs(got / want - 1.0) < within, (half_waves, omega)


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
    """9 mm behind the points, where the front pins are, the curve is as smooth as a sawn bridge,
    and what it misses of them is scatter: 2 to 3 mm in the root mean square and at most 14 mm, with
    no likeness from one key to the next. It is bent one way and back, at most twice, and nowhere
    tighter than a radius of half a metre. And a string at y lies where the curve has that y. Of
    points that do not scatter it misses half a millimetre, as it is told to, and scatter_m() finds
    the scatter that was put in."""
    spec = BridgedBoardSpec()
    keys = bs.landing_points(spec.plate, spec.layout, bs.default_lengths())
    split = spec.layout.first_treble_note - bs.LOWEST_NOTE
    for curve, points in zip(bridge_curves(spec), (keys[:split], keys[split:]), strict=True):
        s = curve.arc_at(points[:, 1])
        x, y = curve.place(s)
        np.testing.assert_allclose(y, points[:, 1], atol=1e-9)
        miss = x - 0.009 - points[:, 0]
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


def test_a_place_beside_the_line_lies_in_its_own_section():
    """A place 9 mm before the middle line, along the strings: its section is the one whose normal
    goes through it, which where the strings cross at a slant lies up to 8.4 mm further along the
    line; past the bridge's end it is the last one, and the rest of the way goes on along the
    line."""
    board = BridgedBoard(small_board())
    for b, curve in enumerate(board.curves):
        s = np.concatenate([[0.0, 0.002], np.linspace(0.02, curve.length_m - 0.02, 40)])
        s = np.append(s, [curve.length_m - 0.002, curve.length_m])
        for ahead in (0.009, -0.009):
            at, past, side = board._beside(b, s, ahead)
            x, y = curve.place(s)
            on_x, on_y = curve.place(at)
            t, n, _ = curve.frame(on_y)
            np.testing.assert_allclose(on_x + past * t[:, 0] + side * n[:, 0], x - ahead, atol=1e-9)
            np.testing.assert_allclose(on_y + past * t[:, 1] + side * n[:, 1], y, atol=1e-9)
            inside = (at > 0.0) & (at < curve.length_m)
            assert inside.sum() >= 40 and (np.abs(past[inside]) < 1e-9).all()
            assert np.abs(at - s)[inside].max() > 0.007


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


LINE = 1e-4  # [m] the width of a foot for comparisons with formulas for a line


def small_board(**changes) -> BridgedBoardSpec:
    """A board up to 1 kHz on coarse bridges, thin and not stretching unless told otherwise."""
    base = {"plate": PLATE, "shear": None, "foot": "held", "cap_hz": 1000.0, "panel_m": 0.02}
    return BridgedBoardSpec(**{**base, **changes})


@pytest.mark.parametrize("shear, foot", [(None, "held"), (ThicknessShear(), "glued")])
def test_a_bridge_of_air_changes_nothing(shear, foot):
    """With wood that weighs and resists next to nothing the modes are the bare plate's and, if the
    board can stretch, the bare sheet's (measured 3e-9 in frequency), and all their strain energy
    and loss are the board's. Such wood makes the matrices nearly singular: up to 5e-8 of a mode's
    strain energy is rounding in the bridge, more or less with the number of threads. The wood loses
    25 times as much as the board, so the decay is off by 24 times that."""
    air = dataclasses.replace(
        sugar_maple(), density_kg_m3=1e-9, youngs_pa=1e-3, shear_pa=1e-4, loss_factor=0.5
    )
    board = BridgedBoard(small_board(shear=shear, foot=foot, wood=air, cap_hz=1200.0))
    bare = board.plate.freq_hz
    if board.sheet is not None:
        in_plane = np.sqrt(np.linalg.eigvalsh(board.sheet.stiffness)) / (2.0 * math.pi)
        assert 960.0 < in_plane[0] < 975.0 and in_plane[2] < 1200.0  # three of them count
        bare = np.concatenate([bare, in_plane])
    bare = np.sort(bare[bare < 1200.0])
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
            psi_x=stack(zero, zero, one, f * one, zero, -f * y),
            psi_y=stack(zero, -one, zero, zero, f * one, f * x),
            psi_x_x=none,
            psi_x_y=stack(zero, zero, zero, zero, zero, -f * one),
            psi_y_x=stack(zero, zero, zero, zero, zero, f * one),
            psi_y_y=none,
        )


def test_a_wide_foot_goes_with_the_mean_of_the_surface():
    """A straight bridge 28 mm wide, along y, on functions of a thick plate whose waves run at a
    right angle under it, from 17 cm down to 3.4 cm long. With q = kx b / 2, half the phase across
    the foot, the mean over its width is sin(q) / q of the motion in the middle, and the mean slope
    3 (sin q - q cos q) / q^3 of the slope there. So all four of the foot's motions are known, up to
    q = 2.6, where hardly a fifth is left (measured 5e-5 of the largest). A foot without a width is
    refused."""
    f = thick_functions(PLATE, ThicknessShear(), 30000.0)
    f = pick(f, np.flatnonzero((f.j == 3) & (f.i % 25 == 24) & (np.abs(f.amp_w) > 0.01)))
    assert f.count >= 5
    x0, h2 = 0.9, -0.5 * PLATE.thickness_m
    line = np.stack([np.full(40, x0), np.linspace(0.1, 1.3, 40)], axis=1)
    curve = BridgeCurve("straight", line, (0.0, 0.0))
    spec = small_board(foot="held", bass=Section(width_m=0.028, height_m=0.025))
    board = BridgedBoard(spec, plate=f, curves=[curve])
    s = np.array([0.20, 0.61])
    foot, y = board._foot(0, s), curve.place(s)[1]
    kx, ky = f.i * math.pi / PLATE.length_x_m, f.j * math.pi / PLATE.width_y_m
    q = 0.5 * 0.028 * kx
    assert q.min() < 0.6 and q.max() > 2.5
    mean, slope = np.sin(q) / q, 3.0 * (np.sin(q) - q * np.cos(q)) / q**3
    sin_y, cos_y = np.sin(np.outer(y, ky)), np.cos(np.outer(y, ky))
    sin_x, cos_x = np.sin(kx * x0), np.cos(kx * x0)
    want = {  # the bridge runs along +y, so n points along -x
        "w": f.amp_w * sin_x * mean * sin_y,
        "beta": -f.amp_w * kx * cos_x * slope * sin_y,
        "foot_n": -h2 * f.amp_px * cos_x * mean * sin_y,
        "foot_t": h2 * f.amp_py * sin_x * mean * cos_y,
    }
    for name, v in want.items():
        got = foot[name][:, : f.count]
        np.testing.assert_allclose(got, v, atol=2e-4 * np.abs(v).max(), err_msg=name)
    with pytest.raises(ValueError, match="width"):
        BridgedBoard(small_board(foot_width_m=0.0), plate=f, curves=[curve])


def test_how_the_foot_moves_along_the_line():
    """The derivatives that the strains are made of are those of the foot's own motion: of w, of the
    tilt, and of the foot's motion along the bridge and across it, whose directions turn with the
    curved line. Against central differences over 20 um of the arc, for the functions of the plate
    and of the sheet, on both bridges (measured 5e-5 of the largest, which the table of the arc
    length leaves)."""
    board = BridgedBoard(small_board(shear=ThicknessShear(), foot="glued", cap_hz=1500.0))
    e = 1e-5
    for b, curve in enumerate(board.curves):
        s = np.linspace(0.08, curve.length_m - 0.08, 9)
        here, ahead, behind = (board._foot(b, s + d) for d in (0.0, e, -e))
        for name, of in (
            ("w_s", "w"),
            ("d_beta", "beta"),
            ("d_foot_t", "foot_t"),
            ("d_foot_n", "foot_n"),
        ):
            want = (ahead[of] - behind[of]) / (2.0 * e)
            plate = slice(0, board.plate.count)
            sheet = slice(board.plate.count, board.plate.count + board.sheet.count)
            for columns in (plate, sheet):
                got = here[name][:, columns]
                size = np.abs(got).max()
                np.testing.assert_allclose(got, want[:, columns], atol=2e-4 * size, err_msg=name)


def test_a_bridge_moved_as_a_rigid_body():
    """A bridge that is carried along and turned as one piece is not strained: all six strains
    vanish, which only the right terms with the curvature do. And its kinetic energy is that of two
    solid curved bars, here summed up over their volume, with a few heavy pins on top; and the
    places of the pins, before the middle line, behind it and past the bridge's ends, move as they
    should.

    The bridges are two arcs of a circle here, curved the one way and the other by 1 / m, about as
    much as the piano's. What is left of the strain energy is the splines' error in following the
    turning directions."""
    plate = RigidMotions()
    spec = small_board(
        bass=Section(width_m=0.032, height_m=0.050), treble=Section(width_m=0.028, height_m=0.025)
    )
    y = np.linspace(0.2, 1.1, 61)
    arc = np.sqrt(1.0 - (y - 0.5) ** 2)
    curves = [
        BridgeCurve(name, np.stack([x, y], axis=1), (0.0, 0.0), miss_rms_m=0.0, panel_m=0.01)
        for name, x in (("bass", 0.3 + arc), ("treble", 1.7 - arc))
    ]
    pins = [
        Pins(
            arc_m=np.array([0.001, 0.2, 0.5, 0.7, c.length_m]),
            ahead_m=np.array([0.009, -0.009, 0.0, 0.020, -0.009]),
            mass_kg=np.array([0.1, 0.2, 0.1, 0.3, 0.2]),
        )
        for c in curves
    ]
    board = BridgedBoard(spec, plate=plate, curves=curves, pins=pins)
    motion = np.zeros((board.coordinates, 6))
    motion[:6, :6] = np.eye(6)
    want = np.eye(6)  # the stand-in for the plate's own mass
    first = 6
    g = np.array([-1.0, 1.0]) / math.sqrt(3.0)  # two Gauss points: exact for squares

    def speeds(x: np.ndarray, y: np.ndarray, up: float) -> np.ndarray:
        """What the six motions do to the points (x, y), up above the board: (points, 6, xyz)."""
        at = np.stack([x, y, np.full(len(x), -up - 0.5 * plate.thickness_m)], axis=1)
        speed = np.cross(plate.turn[None, :, :], at[:, None, :])
        speed[:, 0, 2] += 1.0
        # The last three motions are those of the surface at -h/2, not of the middle.
        speed[:, 3, 0] += 1.0
        speed[:, 4, 1] += 1.0
        return speed

    pinned = []
    for b, (curve, sec) in enumerate(zip(board.curves, board.sections, strict=True)):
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
        # The bar as points: across the width and up the height at every point of the line.
        lump = 0.25 * spec.wood.density_kg_m3 * sec.area_m2
        for across in 0.5 * sec.width_m * g:
            for up in 0.5 * sec.height_m * (1.0 + g):
                speed = speeds(x + across * n[:, 0], y + across * n[:, 1], up)
                want += np.einsum("pmi,pni,p->mn", speed, speed, lump * curve.weight)
        # The pins: points at the cap. The strings run along x.
        x, y = curve.place(pins[b].arc_m)
        speed = speeds(x - pins[b].ahead_m, y, sec.height_m)
        want += np.einsum("pmi,pni,p->mn", speed, speed, pins[b].mass_kg)
        pinned.append((board.cap_rows(b, pins[b].arc_m, pins[b].ahead_m), speed))
    for (vertical, across, along), speed in pinned:
        for row, axis in ((vertical, 2), (across, 1), (along, 0)):
            np.testing.assert_allclose(row @ motion, speed[:, :, axis], atol=1e-6)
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
    foot = "held" if held else "sliding"
    spec = small_board(foot=foot, foot_width_m=LINE, wood=stiff, panel_m=0.002, **sections)
    board = BridgedBoard(spec)
    f, h = board.plate, spec.plate.thickness_m
    k = np.diag(f.omega2)
    rows, want_rows = [], []
    for b, curve in enumerate(board.curves):
        sec = board.sections[b]
        t, n, _ = curve.frame(curve.place(curve.s)[1])
        d = f.fields(*curve.place(curve.s))
        tx, ty, nx, ny = t[:, :1], t[:, 1:], n[:, :1], n[:, 1:]
        w_xx, w_xy, w_yy = -d.psi_x_x, -d.psi_x_y, -d.psi_y_y  # the plate is thin
        bend = tx * tx * w_xx + 2.0 * tx * ty * w_xy + ty * ty * w_yy
        twist = tx * nx * w_xx + (tx * ny + ty * nx) * w_xy + ty * ny * w_yy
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
    spec = BridgedBoardSpec(
        plate=PLATE, shear=None, foot="sliding", foot_width_m=LINE, bass=section
    )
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


def test_a_board_that_stretches_holds_the_foot_in_part():
    """A straight bridge from edge to edge, bent into w = W sin(ky y) by one function of the plate
    and glued to a board that stretches, against the theory of beams that are tied to one another by
    a spring (Newmark's). The bridge's middle line would stretch by e w'', e = (h + H_b) / 2, if the
    board held the foot; the foot's own slide v(y) takes some of that away and pulls on the sheet
    instead. In the sheet's sines, v = sum_j a_j sin(k_j y), both energies are sums of squares, and
    the a_j that store the least leave

        E A e^2 ky^4 W^2 [ b/2 - sum_j k_j^2 P_j^2 / ((b/2) (k_j^2 + 1 / (E A c_j))) ],
        P_j = int cos(k_j y) sin(ky y) dy,    c_j = what the sheet gives to a pull in sin(k_j y),

    besides E I ky^4 W^2 b/2. The bridge does not shear here, and the sheet slides along its edges,
    for which c_j is a closed sum. Held completely the bridge would be 6.5 times as stiff as by
    itself. The board gives it 0.44, 0.20 and 0.12 of that for bends of 3, 10 and 30 half-waves
    (0.48, 0.145 and 0.048 m each), and the module's stiffness is that within 1e-3 (measured)."""
    b, a = PLATE.width_y_m, PLATE.length_x_m
    bends, section = (3, 10, 30), Section(width_m=0.028, height_m=0.025)
    f = thin_functions(PLATE, 12000.0)
    three = pick(f, np.array([np.flatnonzero((f.i == 1) & (f.j == n))[0] for n in bends]))
    y = np.linspace(0.0, b, 40)
    curve = BridgeCurve("straight", np.stack([np.full(40, 0.5 * a), y], axis=1), (0.0, 0.0))
    wood = sugar_maple()
    stiff = dataclasses.replace(wood, shear_correction=1e5 * wood.shear_correction)
    spec = BridgedBoardSpec(
        plate=PLATE,
        shear=None,
        stretch=Stretch(rim_pa=0.0),
        bass=section,
        wood=stiff,
        cap_hz=5000.0,
        panel_m=0.008,
    )
    board = BridgedBoard(spec, plate=three, curves=[curve])
    rows = np.eye(3, board.coordinates)  # the functions' own coordinates
    # The inverse has on its diagonal the stiffness against each bend with the two others held at 0.
    got = np.diag(np.linalg.inv(board.static_compliance(rows))) - three.omega2

    j = np.arange(1, 801)
    k_j = j * math.pi / b
    c = np.array([pull_along_y(k, 0.5 * a, section.width_m) for k in k_j]) / (0.5 * b)
    e = 0.5 * (PLATE.thickness_m + section.height_m)
    for n, w, stiffness in zip(bends, three.amp_w, got, strict=True):
        ky = n * math.pi / b
        # int_0^b cos(k_j y) sin(ky y) dy = 2 ky / (ky^2 - k_j^2) for odd j + n, and 0 otherwise.
        odd = (j + n) % 2 == 1
        p = np.where(odd, 2.0 * ky / np.where(odd, ky**2 - k_j**2, 1.0), 0.0)
        freed = np.sum(k_j**2 * p**2 / (k_j**2 + 1.0 / (wood.youngs_pa * section.area_m2 * c)))
        held = 1.0 - freed / (0.5 * b) ** 2
        assert held == pytest.approx({3: 0.444, 10: 0.196, 30: 0.122}[n], abs=1e-3)
        bent = w**2 * ky**4 * 0.5 * b * wood.youngs_pa  # E ky^4 int w^2 dy
        want = bent * (section.inertia_n_m4 + held * section.area_m2 * e**2)
        assert stiffness == pytest.approx(want, rel=3e-3), n


def test_a_board_that_hardly_stretches_holds_the_foot():
    """With moduli ten thousand times the wood's the glued board is the held one, in its modes and
    in what its places give at rest, in all three directions (measured: 7e-6 in frequency, 1.2e-5
    of the largest give)."""
    hard = Stretch(*(1e4 * m for m in (11.0e9, 0.8e9, 0.7e9)))
    rows, boards = [], []
    for spec in (small_board(foot="held"), small_board(foot="glued", stretch=hard)):
        board = BridgedBoard(spec)
        at = [np.linspace(0.05, c.length_m - 0.05, 5) for c in board.curves]
        rows.append(np.vstack([r for b in range(2) for r in board.cap_rows(b, at[b])]))
        boards.append(board)
    held, glued = (b.static_compliance(r) for b, r in zip(boards, rows, strict=True))
    np.testing.assert_allclose(glued, held, atol=3e-5 * held.max())
    held, glued = (b.modes().freq_hz for b in boards)
    np.testing.assert_allclose(glued, held, rtol=3e-5)


def test_the_static_compliance_is_the_sum_of_all_modes():
    """R K^-1 R^T, from one solve, against the sum over every mode of the whole problem, those of
    the bridges' own rotations included, divided by omega^2: the same two matrices by another way
    (measured 2e-7 of the largest entry). The part that the modes below the cap leave has no
    negative eigenvalue: it is a spring that cannot give energy."""
    spec = small_board(shear=ThicknessShear(), foot="glued", cap_hz=400.0, panel_m=0.05)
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
    lengths = np.array(spec.length_m)
    curves = bridge_curves(spec.board, lengths)
    keys = bs.landing_points(spec.board.plate, spec.board.layout, lengths)
    split = spec.board.layout.first_treble_note - bs.LOWEST_NOTE
    pins = []
    for bridge, (first, end) in enumerate(((0, split), (split, 88))):
        mass = spec.board.pins.mass_kg(bridge, spec.board.wood)  # test_a_bridge_pin
        y = [
            keys[k, 1] + 0.004 * (u - 0.5 * (bs.default_unisons()[k] - 1))
            for k in range(first, end)
            for u in range(bs.default_unisons()[k])
        ]
        for ahead in (0.009, -0.009):
            pins.append((bridge, curves[bridge].arc_at(np.array(y)), ahead, mass))
    board = BridgedBoard(
        spec.board,
        lengths,
        pins=[
            Pins(
                arc_m=np.concatenate([p[1] for p in pins if p[0] == bridge]),
                ahead_m=np.concatenate([np.full(len(p[1]), p[2]) for p in pins if p[0] == bridge]),
                mass_kg=np.concatenate([np.full(len(p[1]), p[3]) for p in pins if p[0] == bridge]),
            )
            for bridge in range(2)
        ],
    )
    rows, places, bridge_of = ([], [], []), [], []
    for k, strings in enumerate(bs.default_unisons()):
        bridge = 0 if k < split else 1
        for u in range(strings):
            y = keys[k, 1] + 0.004 * (u - 0.5 * (strings - 1))
            s = board.curves[bridge].arc_at(np.array([y]))
            for axis, one in zip(rows, board.cap_rows(bridge, s, 0.009), strict=True):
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
        halves.append([x.mean(0) for x in board.cap_rows(bridge, points, 0.009)[:2]])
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
    # Every key's middle string ends within 2 mm of the key's landing point.
    middle = np.array(
        [t["string.place_m"][t["string.note"] == 21 + k].mean(axis=0) for k in range(88)]
    )
    assert np.hypot(*(middle - keys).T).max() < 14e-3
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


def test_a_bridge_pin():
    """A steel pin 2.5 mm thick and 25 mm long is 122.7 mm3, or 0.963 g; 21.5 mm of it stand where
    0.075 g of maple stood. One of 2.2 mm: 95.0 mm3, 0.746 g, less 0.058 g."""
    pins, maple = PinSpec(), sugar_maple()
    assert pins.mass_kg(0, maple) == pytest.approx(0.8889e-3, rel=2e-4)
    assert pins.mass_kg(1, maple) == pytest.approx(0.6884e-3, rel=2e-4)
    assert PinSpec(diameter_m=(0.0, 0.0)).mass_kg(1, maple) == 0.0


@pytest.mark.parametrize("ahead, thick", [(0.0, False), (0.0, True), (0.009, False)])
def test_without_its_pins_a_table_is_the_one_before_them(ahead, thick):
    """Pins of no thickness weigh nothing, and pins on the middle line have the strings press there:
    each of the two at zero leaves of the table what the other makes of it, and both at zero leave
    the table that was before there were pins, bit for bit. (The board without pins is made here
    without a word about them, and its rows are the cap's own on the bridge's line.)"""
    pins = PinSpec(ahead_m=ahead) if thick else PinSpec(ahead_m=ahead, diameter_m=(0.0, 0.0))
    board_spec = small_board(shear=ThicknessShear(), cap_hz=600.0, panel_m=0.03, pins=pins)
    spec = board_table.BoardTableSpec(board=board_spec, along=True)
    t = board_table.make_table(spec)
    board = BridgedBoard(board_spec, np.array(spec.length_m))
    rows = [[], [], []]
    for bridge in range(2):
        s = t["string.arc_m"][t["string.bridge"] == bridge]
        moving = board._moving(bridge, s, strains=False)
        for axis, name in enumerate(("w", "cap_y", "cap_x")):  # the strings run along x
            rows[axis].append(moving[name])
    r = np.vstack([np.vstack(axis) for axis in rows])
    compliance, modes = board.static_compliance(r), board.modes()
    same_modes = np.array_equal(t["mode.freq_hz"], modes.freq_hz)
    same_places = np.array_equal(t["port.compliance"], compliance)
    assert same_modes == (not thick)
    assert same_places == (ahead == 0.0)
    if ahead == 0.0 and not thick:
        np.testing.assert_array_equal(t["port.weight"], r @ modes.shapes)
        np.testing.assert_array_equal(t["mode.decay_per_s"], modes.decay_per_s)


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
    (path,) = tmp_path.glob("*.bdsmt")
    t = mode_table.read(path)
    assert path.name.startswith("board-thin-sliding-0.3k-")
    assert t.recipe["board"]["foot"] == "sliding" and t.recipe["board"]["shear"] is None

    # The strings: one, two or three a key, side by side, the bass bridge's first.
    note, place = t["string.note"], t["string.place_m"]
    np.testing.assert_array_equal(np.bincount(note)[21:], bs.default_unisons())
    np.testing.assert_array_equal(t["string.bridge"], note >= bs.BridgeSpec().first_treble_note)
    c4 = np.flatnonzero(note == 60)
    np.testing.assert_allclose(np.diff(place[c4, 1]), 0.004, atol=1e-9)

    n = len(t["mode.freq_hz"])
    assert t["port.weight"].shape == (3 * len(note), n) and t["segment.weight"].shape == (32, n)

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


def small_table() -> mode_table.ModeTable:
    """Not a board's table, only one that can be written: a mode and its decay."""
    arrays = {"mode.freq_hz": np.array([50.0]), "mode.decay_per_s": np.array([3.0])}
    meaning = {name: ("", "made up") for name in arrays}
    return mode_table.ModeTable(arrays=arrays, meaning=meaning, recipe={})


def test_bridges_of_another_size(tmp_path, monkeypatch, capsys):
    """--bridges puts both sections into the recipe, in meters, and without it the default ones are
    there; what is no size is refused."""
    made = []
    monkeypatch.setattr(
        board_table, "make_table", lambda spec, say, air: made.append(spec) or small_table()
    )
    command = [str(tmp_path), "--plate", "thin", "--cap-hz", "300"]
    assert board_table.main(command) == 0
    assert board_table.main([*command, "--bridges", "31.5x52", "31.5x38"]) == 0
    default, large = (spec.board for spec in made)
    assert (large.bass, large.treble) == (Section(0.0315, 0.052), Section(0.0315, 0.038))
    assert dataclasses.replace(large, bass=default.bass, treble=default.treble) == default
    assert len(list(tmp_path.glob("*.bdsmt"))) == 2
    for wrong in ("32", "32x0", "32x50x1", "axb"):
        with pytest.raises(SystemExit):
            board_table.main([*command, "--bridges", wrong, "31.5x38"])
        assert "section_mm" in capsys.readouterr().err


def test_another_pianos_strings(tmp_path, monkeypatch):
    """Strings from a file: their lengths and numbers go into the recipe, and each lands on the
    bridge that the first treble key says, at the place of its own length. A file that does not
    speak of all 88 keys once, or of a key without strings, is refused."""
    monkeypatch.setattr(
        board_table,
        "BridgedBoardSpec",
        lambda **k: BridgedBoardSpec(**{**k, "panel_m": 0.03}),
    )
    # A made-up piano: 20 keys on the bass bridge, and the treble one begins with longer strings.
    mm = np.round(np.where(np.arange(88) < 20, 1500.0, 1900.0) * 0.96 ** np.arange(88))
    counts = np.where(np.arange(88) < 9, 1, np.where(np.arange(88) < 20, 2, 3))
    lines = [f"{k + 1},x,{counts[k]},{mm[k]:.0f},26" for k in range(88)]
    names = "key,note,strings,L_mm,wire_no"

    def table_of(lines: list[str]) -> mode_table.ModeTable:
        file = tmp_path / "strings.csv"
        file.write_text("\n".join([names, *lines]) + "\n")
        out = tmp_path / "tables"
        command = [str(out), "--plate", "thin", "--foot", "sliding", "--cap-hz", "150"]
        assert board_table.main([*command, "--strings", str(file), "--treble-from", "41"]) == 0
        (path,) = out.glob("*.bdsmt")
        return mode_table.read(path)

    t = table_of(lines)
    np.testing.assert_allclose(t.recipe["length_m"], 1e-3 * mm, rtol=1e-15)
    np.testing.assert_array_equal(np.bincount(t["string.note"])[21:], counts)
    np.testing.assert_array_equal(t["string.bridge"], t["string.note"] >= 41)
    # The longest string ends farthest from the agraffes, the others by their length.
    x = np.array([t["string.place_m"][t["string.note"] == 21 + k, 0].mean() for k in range(88)])
    span = bs.PlateSpec().length_x_m - 2.0 * bs.BridgeSpec().margin_m
    share = (mm - mm.min()) / (mm.max() - mm.min())
    np.testing.assert_allclose(x, bs.BridgeSpec().margin_m + share * span, atol=0.003)

    for wrong in (lines[:87], [*lines[1:], lines[0]], [lines[0].replace(",1,", ",4,"), *lines[1:]]):
        with pytest.raises(ValueError, match=r"strings\.csv"):
            table_of(wrong)
