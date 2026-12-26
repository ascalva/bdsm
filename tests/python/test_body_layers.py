# -- Tests / Python: wood, and layers of it --------------------------------------------------------
# OBJECT:    tests of tools/bdsmtools/body: wood.py, layers.py and stack.py.
# INVARIANT: each of them is held against something that does not go through it: a formula from a
#            textbook, a motion that must not strain anything, or a small difference.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       the three modules' overviews (the equations); ADR-0010 3.2, 3.3 and appendix A.
"""What a square meter of a soundboard resists and weighs.

A place of a soundboard has up to 23 fields, so its stiffness is a matrix of 69 by 69 numbers. Most
of them cannot be looked up anywhere. But some motions have a known answer:

    moving or tilting the whole pile costs nothing, however its layers slope;
    one layer alone is a thick plate, with the formulas of every textbook;
    two layers glued together, bent along one direction and left free across, are the composite beam
    of a first course in mechanics.

The last one goes through nearly everything: both laws, the profiles, the departures.
"""

import dataclasses
import math

import numpy as np
import pytest
from numpy.polynomial.polynomial import polyval

from bdsmtools.body.layers import Layer, plate_fields, section, strains
from bdsmtools.body.stack import (
    BRIDGE,
    COMPONENT,
    FIELDS,
    RIB,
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
from bdsmtools.body.wood import STIFFNESSES, XX, XY, YY, ZZ, Wood, turned

SPRUCE = Wood("spruce", 420.0, 12.5e9, 0.85e9, 0.45e9, 0.78e9, 0.72e9, 0.04e9)
MAPLE = Wood("maple", 700.0, 12.6e9, 1.9e9, 1.0e9, 1.4e9, 1.2e9, 0.35e9)


def isotropic(name: str, density_kg_m3: float, e_pa: float, nu: float) -> Wood:
    """A material that is the same in every direction."""
    g_pa = 0.5 * e_pa / (1.0 + nu)
    return Wood(name, density_kg_m3, *[e_pa] * 3, *[g_pa] * 3, *[nu] * 3)


def places() -> list[Place]:
    """One of every kind of place that a soundboard has, all with sloping surfaces and pins."""
    rib = Part(0.018, SPRUCE, 0.5 * math.pi, (0.02, -0.15))
    bridge = Part(0.040, MAPLE, 0.3, (-0.03, 0.05))
    slope = (0.011, -0.007)
    kinds = [(None, None, True), (rib, None, True), (None, bridge, True), (rib, bridge, True)]
    kinds += [(None, bridge, False), (rib, bridge, False)]
    return [Place(0.0085, slope, *kind, pins_kg_m2=5.0) for kind in kinds]


PLACES = pytest.mark.parametrize(
    "place", places(), ids=["panel", "rib", "bridge", "both", "loose", "rib and loose"]
)


def values(s: Stack, moved: dict[int, tuple[float, float, float]]) -> np.ndarray:
    """The list g of a stack's fields, each with its slopes along x and y (layers.py), from those
    that are not zero, by the fields' numbers."""
    g = np.zeros((len(s.numbers), 3))
    for number, value_and_slopes in moved.items():
        g[s.numbers.index(number)] = value_and_slopes
    return g.ravel()


# ==================================================================================================
# Wood
# ==================================================================================================


def test_a_wood_that_cannot_be():
    """Constants no material can have, and a loss factor for something that is none of them."""
    with pytest.raises(ValueError, match="density"):
        dataclasses.replace(SPRUCE, density_kg_m3=0.0)
    with pytest.raises(ValueError, match="stiffness"):
        dataclasses.replace(SPRUCE, g_rt_pa=-1.0e7)
    with pytest.raises(ValueError, match="no stable material"):
        dataclasses.replace(SPRUCE, nu_rt=1.5)
    with pytest.raises(ValueError, match="loss factor"):
        dataclasses.replace(SPRUCE, loss={"density_kg_m3": 0.01})


def test_a_wood_that_is_pulled():
    """Pulled along the grain a wood gets longer by 1 / E_L, and thinner by nu_LR and nu_LT times
    that; pulled along the rings' radius thinner along the rings by nu_RT times as much."""
    gives = np.linalg.inv(SPRUCE.stiffness())
    along, across = gives[:, XX], gives[:, YY]
    assert along[XX] == pytest.approx(1.0 / SPRUCE.e_l_pa)
    assert along[YY] == pytest.approx(-SPRUCE.nu_lr * along[XX])
    assert along[ZZ] == pytest.approx(-SPRUCE.nu_lt * along[XX])
    assert across[YY] == pytest.approx(1.0 / SPRUCE.e_r_pa)
    assert across[ZZ] == pytest.approx(-SPRUCE.nu_rt * across[YY])


def test_a_board_that_is_free_to_get_thinner():
    """The stiffness of a thin board has a formula in every textbook on wood: along the grain
    E_L / (1 - nu_LR nu_RL), with nu_RL = nu_LR E_R / E_L, and so on. And it is what the full law
    gives if e_zz is chosen so that nothing presses on the faces."""
    d = SPRUCE.stiffness(thin=True)
    back = SPRUCE.nu_lr * SPRUCE.e_r_pa / SPRUCE.e_l_pa
    of_both = 1.0 - SPRUCE.nu_lr * back
    assert d[0, 0] == pytest.approx(SPRUCE.e_l_pa / of_both)
    assert d[1, 1] == pytest.approx(SPRUCE.e_r_pa / of_both)
    assert d[0, 1] == pytest.approx(SPRUCE.nu_lr * SPRUCE.e_r_pa / of_both)
    np.testing.assert_allclose(np.diag(d)[3:], [SPRUCE.g_rt_pa, SPRUCE.g_lt_pa, SPRUCE.g_lr_pa])
    full = SPRUCE.stiffness()
    np.testing.assert_allclose(
        d, full - np.outer(full[:, ZZ], full[ZZ]) / full[ZZ, ZZ], atol=1e-6 * full[XX, XX]
    )


def test_turning_a_wood_turns_its_strains():
    """A strain costs the same energy when the wood and the strain are turned together. Here the
    strain is turned as what it is, a tensor: R e R^T."""
    rng = np.random.default_rng(1)
    pairs = ((0, 0), (1, 1), (2, 2), (1, 2), (0, 2), (0, 1))  # the order of the six strains
    for angle in rng.uniform(-math.pi, math.pi, 8):
        c, s = math.cos(angle), math.sin(angle)
        r = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        e = rng.uniform(-1.0, 1.0, (3, 3))
        e += e.T
        # The six numbers hold the change of a right angle: twice the tensor's entry.
        own, seen = (
            np.array([t[i, j] * (1.0 if i == j else 2.0) for i, j in pairs])
            for t in (e, r @ e @ r.T)
        )
        for d in (MAPLE.stiffness(), MAPLE.stiffness(thin=True)):
            assert seen @ turned(d, angle) @ seen == pytest.approx(own @ d @ own)


@pytest.mark.parametrize("thin", [False, True])
def test_the_shares_of_a_woods_stiffness(thin):
    """The six shares add up to the whole, and each is how much the whole changes if its stiffness
    does: held against a wood with 0.01% more and one with 0.01% less of it."""
    whole = SPRUCE.stiffness(thin)
    shares = {name: SPRUCE.share(name, thin) for name in STIFFNESSES}
    np.testing.assert_allclose(sum(shares.values()), whole, atol=1e-9 * whole.max())
    for name, share in shares.items():
        more, less = (
            dataclasses.replace(SPRUCE, **{name: getattr(SPRUCE, name) * x}).stiffness(thin)
            for x in (1.0001, 0.9999)
        )
        np.testing.assert_allclose(share, (more - less) / 2.0e-4, atol=1e-7 * whole.max())


# ==================================================================================================
# One layer
# ==================================================================================================


def test_one_layer_is_a_thick_plate():
    """Stretching, bending, shearing and both inertias of a plate, by Mindlin's formulas."""
    h = 0.009
    s = stack(Place(h), SPRUCE)
    assert s.numbers == (U, V, W, TILT_X, TILT_Y)
    assert [f.component for f in s.fields] == [f.component for f in plate_fields()]
    c, m = s.section()
    np.testing.assert_allclose(c, section(plate_fields(), s.pile)[0])
    d = SPRUCE.stiffness(thin=True)

    def at(field: int, along: int) -> int:
        """Where a field's slope along x (1) or y (2) stands in g."""
        return 3 * field + along

    expected = {
        (at(U, 1), at(U, 1)): d[0, 0] * h,  # stretched along the grain
        (at(U, 1), at(V, 2)): d[0, 1] * h,
        (at(TILT_X, 1), at(TILT_X, 1)): d[0, 0] * h**3 / 12,  # bent along the grain
        (at(TILT_Y, 2), at(TILT_Y, 2)): d[1, 1] * h**3 / 12,  # and across
        (at(TILT_X, 2), at(TILT_Y, 1)): SPRUCE.g_lr_pa * h**3 / 12,  # twisted
        (at(W, 1), at(W, 1)): 5 / 6 * SPRUCE.g_lt_pa * h,  # sheared
        (at(W, 2), 3 * TILT_Y): 5 / 6 * SPRUCE.g_rt_pa * h,
        (at(U, 1), at(TILT_X, 1)): 0.0,  # its middle is its neutral layer
    }
    for (i, j), value in expected.items():
        assert c[i, j] == pytest.approx(value, rel=1e-12, abs=1e-6)
        assert c[j, i] == pytest.approx(value, rel=1e-12, abs=1e-6)
    rho = SPRUCE.density_kg_m3
    np.testing.assert_allclose(m, np.diag([rho * h] * 3 + [rho * h**3 / 12] * 2), atol=1e-12)


# ==================================================================================================
# The pile
# ==================================================================================================


def test_what_a_place_has():
    """5 fields for the panel, 6 more over a rib and 9 more under a bridge, 3 for the free underside
    of a bridge that passes over; each with the same number wherever it is."""
    panel = list(range(5))
    rib, bridge = list(range(RIB, BRIDGE)), list(range(BRIDGE, UNDERSIDE))
    under = list(range(UNDERSIDE, FIELDS))
    expected = [panel, panel + rib, panel + bridge, panel + rib + bridge]
    expected += [panel + bridge + under, panel + rib + bridge + under]
    assert [len(x) for x in expected] == [5, 11, 14, 20, 17, 23]
    assert len(COMPONENT) == FIELDS
    for place, numbers in zip(places(), expected, strict=True):
        s = stack(place, SPRUCE)
        assert list(s.numbers) == numbers
        assert [f.component for f in s.fields] == [COMPONENT[n] for n in numbers]


def test_every_part_has_its_own_grain():
    """Stretched along some direction with nothing else moving, every layer resists by its own wood,
    turned by its own angle: the panel by the law of a thin board, the parts by the full one."""
    place = places()[3]
    s = stack(place, SPRUCE, angle_rad=0.1)
    c, _ = s.section()
    for direction in (0.1, 0.3, 1.1):
        x, y = math.cos(direction), math.sin(direction)
        g = values(s, {U: (0.0, x * x, x * y), V: (0.0, y * x, y * y)})
        e = np.array([x * x, y * y, 0.0, 0.0, 0.0, 2.0 * x * y])
        expected = place.thickness_m * e @ turned(SPRUCE.stiffness(thin=True), 0.1) @ e
        for part in (place.rib, place.bridge):
            expected += part.height_m * e @ turned(part.wood.stiffness(), part.angle_rad) @ e
        assert g @ c @ g == pytest.approx(expected)


def test_only_a_thin_layer_has_the_factor():
    """The shear of a thin layer counts 5/6; a solid one has the wood's own law."""
    solid, thin = Layer(0.0, 0.01, MAPLE), Layer(0.0, 0.01, MAPLE, thin=True)
    np.testing.assert_allclose(solid.law(), MAPLE.stiffness())
    ratio = np.diag(thin.law())[3:] / np.diag(MAPLE.stiffness())[3:]
    np.testing.assert_allclose(ratio, [5 / 6, 5 / 6, 1.0])


@PLACES
@pytest.mark.parametrize("crown", [(0.0, 0.0), (0.03, -0.05)], ids=["flat", "crowned"])
def test_moved_or_tilted_as_a_whole(place, crown):
    """The three displacements and the three tilts of a body as a whole strain nothing, wherever one
    looks, on a crown as little as on a flat board. Moving, the pile weighs what its layers do, and
    tilting, as much as they do at their distance from its middle."""
    s = stack(dataclasses.replace(place, crown=crown), SPRUCE, angle_rad=0.1)
    c, m = s.section()
    np.testing.assert_allclose(c, c.T, atol=1e-9 * np.abs(c).max())
    x, y = 0.7, -0.4
    as_a_whole = [
        {U: (1.0, 0.0, 0.0)},
        {V: (1.0, 0.0, 0.0)},
        {W: (1.0, 0.0, 0.0)},
        {U: (-y, 0.0, -1.0), V: (x, 1.0, 0.0)},  # turned about z
        # u = z, w = -x; and z counts from the crowned board's middle, which itself lies at c
        {TILT_X: (1.0, 0.0, 0.0), W: (-x, -1.0, 0.0), U: (0.004, *crown)},
        {TILT_Y: (1.0, 0.0, 0.0), W: (-y, 0.0, -1.0), V: (0.004, *crown)},
    ]
    strained = values(s, {W: (0.0, 1.0, 0.0)})  # sheared by as much, for comparison
    for moved in as_a_whole:
        g = values(s, moved)
        assert g @ c @ g < 1e-12 * (strained @ c @ strained)
    # Each layer as (density, bottom, top), the pins in the top centimeter of the bridge.
    h = 0.5 * place.thickness_m
    layers = [(SPRUCE.density_kg_m3, -h, h)]
    if place.rib:
        layers += [(SPRUCE.density_kg_m3, h, h + place.rib.height_m)]
    if place.bridge:
        top = -h - place.bridge.height_m
        layers += [(MAPLE.density_kg_m3, top, -h), (place.pins_kg_m2 / 0.01, top, top + 0.01)]
    for number, power in ((U, 1), (V, 1), (W, 1), (TILT_X, 3), (TILT_Y, 3)):
        v = values(s, {number: (1.0, 0.0, 0.0)})[::3]
        expected = sum(rho * (z1**power - z0**power) / power for rho, z0, z1 in layers)
        assert v @ m @ v == pytest.approx(expected)


@PLACES
def test_no_motion_gives_energy(place):
    """No eigenvalue of either matrix lies below zero, and those of the mass lie above it."""
    c, m = stack(place, SPRUCE, angle_rad=0.1).section()
    size = np.sqrt(np.maximum(np.diag(c), 1e-12 * np.abs(c).max()))
    assert np.linalg.eigvalsh(c / np.outer(size, size)).min() > -1e-10
    size = np.sqrt(np.diag(m))
    assert np.linalg.eigvalsh(m / np.outer(size, size)).min() > 1e-4


def stiffness_if_free(s: Stack, field: int, along: int) -> float:
    """How much a long and wide pile resists one motion of the panel that is the same everywhere:
    the slope of one of its fields along x (1) or y (2). All else takes the values that cost least,
    but the parts' departures are the same everywhere too: their slopes are zero."""
    c, _ = s.section()
    at = 3 * field + along
    departures = [3 * a for a, number in enumerate(s.numbers) if number >= RIB]
    free = [i for i in range(3 * RIB) if i != at] + departures
    size = np.sqrt(np.maximum(np.diag(c)[free], 1e-9 * np.abs(c).max()))
    among = c[np.ix_(free, free)] / np.outer(size, size)
    beside = c[free, at] / size
    return c[at, at] - beside @ np.linalg.pinv(among, rcond=1e-11, hermitian=True) @ beside


@pytest.mark.parametrize("kind", ["rib", "bridge", "both"])
def test_glued_layers_are_a_composite_beam(kind):
    """Bent along one direction and free across, glued layers with the same Poisson's ratio are a
    beam: the stress in each is E times the distance from a common neutral layer, so

        E I = sum E_i I_i - (sum E_i S_i)^2 / (sum E_i A_i) ,

    A, S and I a layer's area and its first and second moment about the panel's middle, per meter
    of width. The same with A and I exchanged for stretching. The parts bulge as they are bent, by
    a polynomial of second degree through the height. Their levels can follow that, so the formula
    must come out exactly."""
    nu, h = 0.3, 0.009
    soft, hard = isotropic("soft", 400.0, 11.0e9, nu), isotropic("hard", 700.0, 14.0e9, nu)
    rib = Part(0.021, soft, 0.5 * math.pi) if kind != "bridge" else None
    bridge = Part(0.038, hard, 0.4) if kind != "rib" else None
    pile = stack(Place(h, rib=rib, bridge=bridge, pins_kg_m2=5.0), soft)
    layers = [(-h / 2, h / 2, soft.e_l_pa)]
    layers += [(h / 2, h / 2 + rib.height_m, soft.e_l_pa)] if rib else []
    layers += [(-h / 2 - bridge.height_m, -h / 2, hard.e_l_pa)] if bridge else []
    a, s, i = (sum(e * (z1**n - z0**n) / n for z0, z1, e in layers) for n in (1, 2, 3))
    assert stiffness_if_free(pile, TILT_X, 1) == pytest.approx(i - s * s / a, rel=1e-8)
    assert stiffness_if_free(pile, TILT_Y, 2) == pytest.approx(i - s * s / a, rel=1e-8)
    assert stiffness_if_free(pile, U, 1) == pytest.approx(a - s * s / i, rel=1e-8)


@PLACES
def test_the_strains_are_the_slopes_of_the_displacement(place):
    """Every field gets a value and slopes, and the board's surfaces slope. Then the displacement of
    any point of the pile is known, a little further along x, y and z too, and its slopes can be had
    as small differences: the strains must be made of them."""
    step_m = 1.0e-6
    numbers = stack(place, SPRUCE).numbers
    g = np.random.default_rng(7).uniform(-1.0, 1.0, (len(numbers), 3))
    g[[COMPONENT[n] == 2 for n in numbers]] *= 0.1

    def there(x: float, y: float) -> Stack:
        """The pile at a point beside the place."""

        def grown(value_m: float, slope: tuple[float, float]) -> float:
            return value_m + x * slope[0] + y * slope[1]

        rib, bridge = (
            part and dataclasses.replace(part, height_m=grown(part.height_m, part.slope))
            for part in (place.rib, place.bridge)
        )
        thickness_m = grown(place.thickness_m, place.slope)
        beside = dataclasses.replace(place, thickness_m=thickness_m, rib=rib, bridge=bridge)
        return stack(beside, SPRUCE)

    def displacement(layer: int, x: float, y: float, z_m: float) -> np.ndarray:
        """Along x, y, z, at a point of one of the layers."""
        out = np.zeros(3)
        for field, (f, f_x, f_y) in zip(there(x, y).fields, g, strict=True):
            if layer in field.profiles:
                value = polyval(z_m, field.profiles[layer].value)
                out[field.component] += value * (f + x * f_x + y * f_y)
        return out

    s = stack(place, SPRUCE)
    for number, layer in enumerate(s.pile):
        z_m = layer.bottom_m + 0.3 * (layer.top_m - layer.bottom_m)
        at = np.array([0.0, 0.0, z_m])
        slopes = np.zeros((3, 3))  # of each component (row) along x, y, z
        for along, step in enumerate(step_m * np.eye(3)):
            ahead, behind = displacement(number, *(at + step)), displacement(number, *(at - step))
            slopes[:, along] = (ahead - behind) / (2.0 * step_m)
        both = slopes + slopes.T
        expected = [*np.diag(slopes), both[1, 2], both[0, 2], both[0, 1]]
        b, _ = strains(s.fields, number, np.array([z_m]))
        np.testing.assert_allclose(b[0] @ g.ravel(), expected, atol=1e-6)
        # On a crown a short line that is drawn on a layer climbs with it. It gets longer by its own
        # direction times the difference of the displacements at its ends.
        crown = np.array([0.03, -0.05])
        b, _ = strains(s.fields, number, np.array([z_m]), tuple(crown))
        e_xx, e_yy, g_xy = (b[0] @ g.ravel())[[XX, YY, XY]]
        for turn in (0.0, 0.4, 1.1, 2.0):
            line = np.array([math.cos(turn), math.sin(turn)])
            longer = np.append(line, crown @ line) @ slopes[:, :2] @ line
            strained = e_xx * line[0] ** 2 + e_yy * line[1] ** 2 + g_xy * line[0] * line[1]
            assert strained == pytest.approx(longer, abs=1e-6)


@pytest.mark.parametrize("rib", [None, Part(0.018, SPRUCE, 0.5 * math.pi)])
def test_a_bridge_that_only_passes_over(rib):
    """Where the bridge does not touch the panel, the panel can move while the bridge stays where it
    is: its departures undo the motion. Then all resists and weighs as if there were no bridge, with
    a rib on the other side or without."""
    bare = Place(0.0085, rib=rib)
    place = dataclasses.replace(bare, bridge=Part(0.04, MAPLE, 0.3), glued=False, pins_kg_m2=5.0)
    levels = [UNDERSIDE, BRIDGE, BRIDGE + 3, BRIDGE + 6]
    z_m = [-0.5 * place.thickness_m - x * place.bridge.height_m for x in (0.0, 1 / 3, 2 / 3, 1.0)]
    s, without = stack(place, SPRUCE), stack(bare, SPRUCE)
    g = np.random.default_rng(3).uniform(-1.0, 1.0, (len(without.numbers), 3))
    moved = dict(zip(without.numbers, map(tuple, g), strict=True))
    for level, z in zip(levels, z_m, strict=True):
        moved[level] = tuple(-(g[U] + z * g[TILT_X]))
        moved[level + 1] = tuple(-(g[V] + z * g[TILT_Y]))
        moved[level + 2] = tuple(-g[W])
    (c, m), (c_without, m_without) = s.section(), without.section()
    all_of_it = values(s, moved)
    assert all_of_it @ c @ all_of_it == pytest.approx(g.ravel() @ c_without @ g.ravel(), rel=1e-9)
    v = all_of_it[::3]
    assert v @ m @ v == pytest.approx(g[:, 0] @ m_without @ g[:, 0], rel=1e-9)


@PLACES
def test_the_shares_of_a_pile(place):
    """The shares of all stiffnesses of all woods add up to the pile's stiffness."""
    s = stack(place, SPRUCE, angle_rad=0.1)
    c, _ = s.section()
    total = sum(s.share(wood, name) for wood in (SPRUCE, MAPLE) for name in STIFFNESSES)
    np.testing.assert_allclose(total, c, atol=1e-9 * np.abs(c).max())
