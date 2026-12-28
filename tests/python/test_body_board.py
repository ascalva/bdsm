# -- Tests / Python: a soundboard from its parts ---------------------------------------------------
# OBJECT:    tests of tools/bdsmtools/body/board_mesh.py and soundboard.py.
# INVARIANT: the triangles fill the outline and follow every rib and bridge; every part of the
#            finished board weighs what its volume says and is stiff along its own grain; a free
#            board has six motions without strain, however its ribs get lower and however it is
#            crowned; a crowned plate has the modes of a shallow shell; and the layers are as stiff
#            as solid wood, within 2%.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       ADR-0010 10, tests 2, 3 and 8 of its step 1; test_body_model.py (a plate with a known
#            answer); test_body_layers.py (the wood at one place).
"""A small soundboard, and two pieces of one that can be calculated in another way.

The small board has everything that a grand's has: an outline with a round and a straight side, a
panel that gets thinner toward the edge, ribs that get lower toward their ends, two bridges on
curves, one of which passes over the panel for a stretch, and pins. It is a quarter as long, so that
it takes seconds.

The two pieces: a strip of panel with one rib, also calculated as a side view in two dimensions; and
a rectangle with two ribs and a bridge, also calculated as solid wood in three.
"""

import dataclasses
import itertools
import math

import numpy as np
import pytest
from scipy.sparse import coo_matrix
from scipy.sparse.linalg import eigsh

from bdsmtools.body.board_mesh import board_mesh, sides_m
from bdsmtools.body.layers import Field, Layer, Profile, section, through
from bdsmtools.body.mesh import Mesh
from bdsmtools.body.model import Kind, Model
from bdsmtools.body.modes import hertz, square
from bdsmtools.body.soundboard import Bridge, Curve, Panel, Rib, Soundboard, Ties
from bdsmtools.body.stack import (
    BRIDGE,
    BRIDGE_LEVELS,
    FIELDS,
    RIB,
    TILT_X,
    TILT_Y,
    UNDERSIDE,
    U,
    V,
    W,
)
from bdsmtools.body.wood import Wood, turned

SPRUCE = Wood("spruce", 412.0, 11.0e9, 0.8e9, 0.47e9, 0.70e9, 0.671e9, 0.033e9, 0.37, 0.467, 0.435)
RIB_SPRUCE = dataclasses.replace(SPRUCE, name="rib spruce", density_kg_m3=483.0, e_l_pa=12.0e9)
MAPLE = Wood("maple", 706.0, 13.86e9, 1.83e9, 0.90e9, 1.54e9, 0.87e9, 0.35e9, 0.424, 0.476, 0.50)
LOSSES = dict(zip(("e_l_pa", "e_r_pa", "g_lr_pa"), (0.005, 0.02, 0.016), strict=True))


def outline() -> np.ndarray:
    """A straight side, two corners, and half an ellipse: 0.6 by 0.4 m."""
    turn = np.linspace(-0.5 * math.pi, 0.5 * math.pi, 41)
    bow = np.stack([0.25 + 0.35 * np.cos(turn), 0.2 + 0.2 * np.sin(turn)], axis=1)
    return np.vstack([bow, [(0.0, 0.33), (0.0, 0.0)]])


def thickness_m(x: float, y: float) -> float:
    """Of the panel: 9 mm in the middle, thinner toward the edge."""
    return 0.009 - 0.02 * (x - 0.3) ** 2 - 0.03 * (y - 0.2) ** 2


def rib_height_m(y: float) -> float:
    """18 mm in the middle, falling off toward both ends."""
    return 0.004 + 0.014 * math.exp(-24.0 * max(0.12 - y, y - 0.28, 0.0))


def curves() -> tuple[Curve, Curve]:
    """The two bridges as seen from above: one bent, one nearly straight."""
    x = np.linspace(0.08, 0.46, 60)
    bent = Curve(x, 0.12 + 0.5 * (x - 0.12) ** 2, 0.022)
    return bent, Curve(x[x > 0.2], 0.29 - 0.1 * (x[x > 0.2] - 0.2), 0.022)


def small_board(
    edge: str = "held",
    spruce: Wood = SPRUCE,
    size_m: tuple[float, float] = (0.06, 0.05),
    degree: int = 4,
    crown_m=None,
    ties: Ties | None = None,
) -> Soundboard:
    """The small board of the overview. The straight bridge doesn't touch the panel past 0.4 m."""
    bent, straight = curves()
    ribs = [Rib(x, 0.02, rib_height_m, RIB_SPRUCE) for x in (0.12, 0.23, 0.35, 0.47)]
    bridges = [
        Bridge(bent, 0.03, MAPLE, pins_kg_m2=4.0),
        Bridge(straight, 0.035, MAPLE, touches=lambda x: x < 0.4),
    ]
    panel = Panel(outline(), thickness_m, spruce, crown_m)
    return Soundboard(panel, ribs, bridges, *size_m, degree, edge, ties=ties)


# ==================================================================================================
# The triangles
# ==================================================================================================


@pytest.mark.parametrize("size_m", [(0.08, 0.06), (0.04, 0.03), (0.02, 0.02)])
def test_the_triangles_fill_the_board(size_m):
    """Together they have the outline's area, but for the slivers between its curve and their
    straight edges, and those of a rib or a bridge have that part's. None is a needle, and points
    lie no farther apart than asked for."""
    shape, strips = outline(), curves()
    ribs = [(0.12, 0.02), (0.23, 0.02), (0.35, 0.02), (0.47, 0.02)]
    cut = board_mesh(shape, ribs, strips, *size_m)
    mesh = Mesh(cut.points_m, cut.triangles, 1)  # refuses an edge with three triangles
    area_m2 = 0.5 * mesh.determinant_m2

    def between(low_m: float, high_m: float, edges_m) -> float:
        """The area of the board between two x, where it lies between two curves over x."""
        x = np.linspace(low_m, high_m, 2001)
        low, high = np.array([edges_m(v) for v in x]).T
        return float(np.trapezoid(high - low, x))

    whole = between(0.0, 0.6, lambda x: sides_m(shape, x))
    slivers = 5.0 * size_m[0] ** 2  # a chord's height grows with the square of its length
    assert whole * (1.0 - slivers) < area_m2.sum() <= whole * (1.0 + 1e-9)
    for i, (middle, width) in enumerate(ribs):
        expected = between(middle - 0.5 * width, middle + 0.5 * width, lambda x: sides_m(shape, x))
        assert area_m2[cut.rib == i].sum() == pytest.approx(expected, rel=slivers)
        inside = mesh.points_m[mesh.triangles[cut.rib == i], 0]
        np.testing.assert_allclose(np.abs(inside - middle), 0.5 * width, atol=1e-9)
    for i, strip in enumerate(strips):
        # An end may move to the edge of a rib if that is closer than a third of the distance.
        expected = between(*strip.ends_m, strip.edges_m)
        assert area_m2[cut.bridge == i].sum() == pytest.approx(expected, rel=0.08)
    corners = mesh.points_m[mesh.triangles]
    longest = np.linalg.norm(corners - np.roll(corners, 1, axis=1), axis=2).max(axis=1)
    assert np.max(longest**2 / (2.0 * area_m2)) < 60.0
    assert np.max(np.ptp(corners[:, :, 0], axis=1)) <= size_m[0] + 1e-9


def test_lines_that_would_lie_close_are_one():
    """A bridge that ends 1.5 mm beside the edge of a rib ends at the rib's edge."""
    x = np.linspace(0.1285, 0.46, 30)
    cut = board_mesh(outline(), [(0.12, 0.02)], [Curve(x, 0.2 + 0.0 * x, 0.02)], 0.06, 0.05)
    across = np.ptp(cut.points_m[cut.triangles][:, :, 0], axis=1)
    assert across.min() > 0.005
    assert cut.points_m[cut.triangles[cut.bridge == 0], 0].min() == pytest.approx(0.13)


def test_a_steep_side_gets_more_lines():
    """Where the outline climbs fast there are more lines, so that no triangle is a needle; but a
    rib stays one triangle wide, as its fields are the dearest."""
    steep = np.array([(0.0, 0.0), (0.3, 0.0), (0.3, 0.9)])
    cut = board_mesh(steep, [(0.15, 0.03)], [], 0.06, 0.03)
    across = np.ptp(cut.points_m[cut.triangles][:, :, 0], axis=1)
    climbs = 3.0 * across
    assert np.all(climbs[cut.rib < 0] <= 2.5 * 0.03 + 1e-9)
    np.testing.assert_allclose(across[cut.rib == 0], 0.03, atol=1e-9)


def test_a_curves_width_is_measured_across_it():
    """Along y a strip that runs askew is longer, by the cosine of its direction."""
    x = np.linspace(0.0, 0.5, 11)
    askew = Curve(x, 0.1 + 0.75 * x, 0.02)
    low, high = askew.edges_m(0.23)
    assert high - low == pytest.approx(0.02 * 1.25)  # 1 / cos = sqrt(1 + 0.75^2)
    assert 0.5 * (low + high) == pytest.approx(0.1 + 0.75 * 0.23)
    assert askew.grain_rad(0.23) == pytest.approx(math.atan(0.75))


def test_bridges_that_cross_are_refused():
    """Two strips over each other, and one over the edge of the board."""
    x = np.linspace(0.1, 0.5, 20)
    up, down = Curve(x, 0.1 + 0.3 * x, 0.02), Curve(x, 0.3 - 0.3 * x, 0.02)
    for strips in ((up, down), (Curve(x, 0.005 + 0.0 * x, 0.02),)):
        with pytest.raises(ValueError, match="cross"):
            board_mesh(outline(), [], strips, 0.05, 0.05)


# ==================================================================================================
# The parts of the finished board (ADR-0010's test 3)
# ==================================================================================================


def test_every_part_weighs_what_its_volume_says():
    """The board as a whole, moved in any of the three directions, has the weight of its panel, its
    ribs, its bridges and their pins, each as volume times density."""
    board = small_board("free", size_m=(0.03, 0.03), degree=2)
    points = np.linspace(0.0, 1.0, 801)[1::2]  # a fine sum over x, for each strip of the board

    def weight(low_m: float, high_m: float, edges_m, per_m2) -> float:
        """The integral of a weight per area over the board between two x and two curves."""
        total = 0.0
        for x in low_m + (high_m - low_m) * points:
            low, high = edges_m(x)
            y = np.linspace(low, high, 41)
            total += np.trapezoid([per_m2(x, v) for v in y], y)
        return total * (high_m - low_m) / len(points)

    def sides(x: float) -> tuple[float, float]:
        """Of the board."""
        return sides_m(board.panel.outline_m, x)

    expected = weight(0.0, 0.6, sides, lambda x, y: SPRUCE.density_kg_m3 * thickness_m(x, y))
    for rib in board.ribs:
        ends = rib.at_m - 0.5 * rib.width_m, rib.at_m + 0.5 * rib.width_m
        expected += weight(*ends, sides, lambda x, y: RIB_SPRUCE.density_kg_m3 * rib_height_m(y))
    area_m2 = 0.5 * board.mesh.determinant_m2
    for i, bridge in enumerate(board.bridges):
        per_m2 = bridge.height_m * MAPLE.density_kg_m3 + bridge.pins_kg_m2
        expected += per_m2 * area_m2[board.bridge == i].sum()
    for direction in (U, V, W):
        moved = np.zeros(board.model.count)
        there = board.model.unknown[:, direction]
        moved[there[there >= 0]] = 1.0
        assert moved @ board.model.mass_times(moved) == pytest.approx(expected, rel=3e-3)


def test_a_thickness_that_changes_evenly():
    """Every triangle is the mean of three places in it, and that is exact as long as a thickness
    changes as a polynomial of second degree at most: so the weight comes out exactly."""
    shape = np.array([(0, 0), (0.3, 0), (0.3, 0.2), (0, 0.2)], float)

    def thick_m(x: float, y: float) -> float:
        """Between 6 and 9 mm."""
        return 0.006 + 0.01 * x - 0.02 * x * y + 0.03 * y * y

    board = Soundboard(Panel(shape, thick_m, SPRUCE), [], [], 0.1, 0.1, 2, "free")
    moved = np.zeros(board.model.count)
    moved[board.model.unknown[:, W]] = 1.0
    volume_m3 = 0.006 * 0.06 + 0.01 * 0.045 * 0.2 - 0.02 * 0.045 * 0.02 + 0.03 * 0.3 * 0.008 / 3.0
    expected = SPRUCE.density_kg_m3 * volume_m3
    assert moved @ board.model.mass_times(moved) == pytest.approx(expected, rel=1e-9)


def test_the_places_know_how_their_surfaces_slope():
    """How fast thickness and height change at a place, against the formulas of both."""
    tapered = 0
    for place in itertools.chain(*small_board().places):
        along, across = place.slope
        thick_m = 0.009 - along**2 / 0.08 - across**2 / 0.12  # thickness_m, by its slopes
        assert place.thickness_m == pytest.approx(thick_m, abs=1e-6)
        if place.rib is not None and place.rib.height_m < 0.0175:  # past where the taper begins
            expected = 24.0 * (place.rib.height_m - 0.004)  # rib_height_m's
            assert abs(place.rib.slope[1]) == pytest.approx(expected, rel=1e-3)
            assert place.rib.slope[0] == 0.0
            tapered += 1
    assert tapered > 50


def test_a_rib_that_ends_on_the_board():
    """Where a rib's height is zero there is no rib. A triangle has it all over or not at all."""
    panel = Panel(outline(), thickness_m, SPRUCE)
    short = Rib(0.23, 0.02, lambda y: 0.018 if y > 0.11 else 0.0, RIB_SPRUCE)
    board = Soundboard(panel, [short], [], 0.05, 0.04, 2)
    ends = 0
    for center, number, places in zip(board.mesh.centers_m(), board.rib, board.places, strict=True):
        there = {place.rib is not None for place in places}
        assert len(there) == 1
        assert there == {number == 0 and center[1] > 0.11}
        ends += number == 0 and there == {False}
    assert ends > 2


def test_every_part_has_its_grain_along_itself():
    """Pulled along its own direction, every piece of rib and bridge resists as its wood does along
    the grain: the ribs across the panel, the bridges along their curves."""

    def along(part, direction: float) -> float:
        """Young's modulus of a part for a pull in some direction of the plane, over its wood's
        along the grain."""
        x, y = math.cos(direction), math.sin(direction)
        pull = np.array([x * x, y * y, 0.0, 0.0, 0.0, x * y])
        gives = np.linalg.inv(turned(part.wood.stiffness(), part.angle_rad))
        return 1.0 / (pull @ gives @ pull) / part.wood.e_l_pa

    board, seen = small_board(), {"rib": 0, "bridge": 0}
    for center, places, bridge in zip(
        board.mesh.centers_m(), board.places, board.bridge, strict=True
    ):
        for place in places:
            if place.rib is not None:
                assert along(place.rib, 0.5 * math.pi) == pytest.approx(1.0, abs=1e-9)
                seen["rib"] += 1
            if place.bridge is not None:
                curve = board.bridges[bridge].strip
                step = curve.middle_m(center[0] + 5e-3) - curve.middle_m(center[0] - 5e-3)
                assert along(place.bridge, math.atan(step / 0.01)) > 0.99
                seen["bridge"] += 1
    assert min(seen.values()) > 50


def test_a_free_soundboard_moves_as_a_whole():
    """Six motions at 0 Hz, though its ribs get lower toward their ends and its panel thinner; and
    in them the top of each bridge moves as a point of a rigid body at its height does."""
    board = small_board("free")
    values, shapes = board.model.modes_near(-square(15.0), 9)
    assert np.all(hertz(np.abs(values[:6])) < 0.05) and hertz(values[6]) > 60.0

    # The motion as a whole that a mode is, from the panel's displacement at three points.
    places = np.array([(0.10, 0.12), (0.30, 0.136), (0.43, 0.168), (0.25, 0.285)])
    x, y = places.T
    top_m = np.array(
        [-0.5 * thickness_m(*p) - h for p, h in zip(places, (0.03,) * 3 + (0.035,), strict=True)]
    )
    tilt_x = board.model.sample(shapes[:6], places, TILT_X)
    down = board.model.sample(shapes[:6], places, W)
    np.testing.assert_allclose(tilt_x, tilt_x[:, :1] * np.ones(4), atol=1e-5)
    across_down = down + tilt_x * x  # what is left is the tilt over y
    slope = (across_down[:, 3] - across_down[:, 0]) / (y[3] - y[0])
    np.testing.assert_allclose(
        across_down, across_down[:, :1] + slope[:, None] * (y - y[0]), atol=1e-5
    )
    panel = [board.model.sample(shapes[:6], places, field) for field in (U, V, W)]
    expected = [panel[0] + tilt_x * top_m, panel[1] - slope[:, None] * top_m, panel[2]]
    for direction in range(3):
        unknowns, weights = board.top_rows(places, direction)
        top = np.einsum("mpi,pi->mp", shapes[:6][:, unknowns], weights)
        np.testing.assert_allclose(top, expected[direction], atol=1e-5)


def test_a_crowned_soundboard_moves_as_a_whole_too():
    """On a dome of 4 m radius, far rounder than any piano's, the six motions still cost nothing."""
    board = small_board("free", crown_m=lambda x, y: ((x - 0.3) ** 2 + (y - 0.2) ** 2) / 8.0)
    values, _ = board.model.modes_near(-square(15.0), 8)
    assert np.all(hertz(np.abs(values[:6])) < 0.05) and hertz(values[6]) > 60.0


def shallow_shell_hz(
    sides: tuple[float, float], thick_m: float, curved_per_m: tuple[float, float]
) -> np.ndarray:
    """All frequencies [Hz] of a spruce plate with two curvatures, up to 12 half-waves each way, its
    edges held against moving up and down and along themselves:

        u = cos(p x) sin(q y),   v = sin(p x) cos(q y),   w = sin(p x) sin(q y),   tilts as u, v.

    u and v follow the surface here, so the strains are e_xx = du/dx - w/R_x and so on."""
    law = SPRUCE.stiffness(thin=True)
    plane = law[np.ix_([0, 1], [0, 1])]
    shear = 5.0 / 6.0 * np.array([SPRUCE.g_lt_pa, SPRUCE.g_rt_pa]) * thick_m
    weight = SPRUCE.density_kg_m3 * np.array([thick_m] * 3 + [thick_m**3 / 12.0] * 2)
    found = []
    for i, j in itertools.product(range(1, 13), repeat=2):
        p, q = i * math.pi / sides[0], j * math.pi / sides[1]
        k = np.zeros((5, 5))
        for size, first in ((thick_m, 0), (thick_m**3 / 12.0, 3)):
            stretch = np.zeros((3, 5))
            stretch[0, first], stretch[1, first + 1] = -p, -q
            stretch[2, first : first + 2] = q, p
            if first == 0:
                stretch[:2, 2] = -np.array(curved_per_m)
            k += size * stretch[:2].T @ plane @ stretch[:2]
            k += size * SPRUCE.g_lr_pa * np.outer(stretch[2], stretch[2])
        tilted = np.array([(0.0, 0.0, p, 1.0, 0.0), (0.0, 0.0, q, 0.0, 1.0)])
        k += tilted.T @ np.diag(shear) @ tilted
        found += list(np.linalg.eigvalsh(k / np.sqrt(np.outer(weight, weight))))
    return np.sort(hertz(np.array(found)))


@pytest.mark.parametrize("curved_per_m", [(0.0, 0.0), (0.10, 0.10), (0.02, 0.15)])
def test_a_crowned_plate_is_a_shallow_shell(curved_per_m):
    """ADR-0010's test 1 with a crown: a plate of 0.7 by 0.48 m, flat, as a dome of 10 m radius, and
    nearly a cylinder. Its twelve lowest modes have the frequencies of shallow-shell theory within
    0.1%, and the crown moves the first of them by far more than that."""
    sides, thick_m = (0.70, 0.48), 0.009
    corners = np.array([(0.0, 0.0), (sides[0], 0.0), sides, (0.0, sides[1])])

    def crown_m(x: float, y: float) -> float:
        """The crown, with its top in the middle."""
        return 0.5 * (curved_per_m[0] * (x - 0.35) ** 2 + curved_per_m[1] * (y - 0.24) ** 2)

    panel = Panel(corners, lambda x, y: thick_m, SPRUCE, crown_m)
    board = Soundboard(panel, [], [], 0.08, 0.06, 5, edge="free")
    x, y = board.mesh.nodes_m.T
    ends = np.flatnonzero((x < 1e-9) | (x > sides[0] - 1e-9))
    long_sides = np.flatnonzero((y < 1e-9) | (y > sides[1] - 1e-9))
    held = [(field, ends) for field in (V, W, TILT_Y)]
    held += [(field, long_sides) for field in (U, W, TILT_X)]
    model = Model(board.mesh, board.model.kinds, board.model.kind_of, held)
    values, _ = model.modes_near(0.0, 12)
    expected_hz = shallow_shell_hz(sides, thick_m, curved_per_m)
    np.testing.assert_allclose(hertz(values), expected_hz[:12], rtol=1e-3)
    if any(curved_per_m):
        assert expected_hz[0] > 1.05 * shallow_shell_hz(sides, thick_m, (0.0, 0.0))[0]


def test_where_the_edge_is_held():
    """Held, hinged and free: which fields are zero at the edge, and that each lets the board swing
    lower than the one before."""
    first_hz = []
    for edge, fields in (("held", range(FIELDS)), ("hinged", (U, V, W)), ("free", ())):
        board = small_board(edge)
        nodes = board.mesh.nodes_of_edges(board.mesh.border)
        for field in (U, V, W, TILT_X, RIB):
            there = board.model.unknown[nodes, field] >= 0
            assert not there.any() if field in fields else there.any()
        values, _ = board.model.modes_near(-square(15.0), 9)
        first_hz.append(hertz(values[0 if edge != "free" else 6]))
    assert first_hz[0] > first_hz[1] > first_hz[2]


def test_the_bridge_that_passes_over():
    """Past 0.4 m the straight bridge doesn't touch the panel. Its underside has motions of its own
    there, and none where it meets the glued part; so the board there is softer."""
    board = small_board("free")
    loose = np.array([not places[0].glued for places in board.places])
    assert loose.any() and np.all(board.bridge[loose] == 1)
    assert np.all(board.mesh.centers_m()[loose, 0] >= 0.4)
    own = board.model.unknown[:, UNDERSIDE] >= 0
    assert set(np.flatnonzero(own)) < set(np.unique(board.mesh.nodes[loose]))
    glued = np.unique(board.mesh.nodes[(board.bridge == 1) & ~loose])
    assert not own[glued].any() and own.any()
    bridges = [board.bridges[0], dataclasses.replace(board.bridges[1], touches=lambda x: True)]
    all_glued = Soundboard(board.panel, board.ribs, bridges, 0.06, 0.05, 4, "free")
    soft, hard = (b.model.modes_near(-square(15.0), 16)[0][6:] for b in (board, all_glued))
    assert np.all(soft < hard * (1.0 + 1e-9)) and np.any(soft < 0.99 * hard)


def test_the_top_of_a_bridge_is_its_last_level():
    """If only the bridge's last level departs from the panel's motion, the top moves by just that;
    if only the levels below do, it does not move."""
    board = small_board()
    place = np.array([(0.30, 0.136)])
    for level in range(BRIDGE_LEVELS):
        for direction in range(3):
            departs = np.zeros(board.model.count)
            numbers = board.model.unknown[:, BRIDGE + 3 * level + direction]
            departs[numbers[numbers >= 0]] = 1.0
            unknowns, weights = board.top_rows(place, direction)
            moves = float(np.sum(departs[unknowns] * weights))
            assert moves == pytest.approx(1.0 if level == BRIDGE_LEVELS - 1 else 0.0, abs=1e-9)


def test_a_place_beside_the_bridges():
    """There is no bridge's top there."""
    with pytest.raises(ValueError, match="not on a bridge"):
        small_board().top_rows(np.array([(0.3, 0.02)]), 2)


def test_strings_that_hold_the_bridge():
    """Three strings of two keys on the bent bridge, two places each with shares of 0.3 and 0.7, one
    of them a millimeter beside the wood. Each place is held by its share of the string's spring, in
    the strings' direction alone: so far does the board still give there."""
    bent, _ = curves()
    x = [(0.20, 0.21), (0.21, 0.22), (0.38, 0.39)]
    feet = np.array([[(at, bent.middle_m(at)) for at in one] for one in x])
    low, _ = bent.edges_m(0.20)
    feet[0, 0, 1] = low - 0.001
    key, share = np.array([4, 4, 9]), np.array([0.3, 0.7])
    direction, stiffness = np.array([0.6, 0.8]), np.array([2.0e6, 3.0e6, 5.0e6])
    ties = Ties(feet, share, key, direction, stiffness)
    bare, board = small_board(), small_board(ties=ties)
    places = bare.onto_the_bridges(feet, key)
    moved = np.linalg.norm(places - feet, axis=-1)
    assert 0.0019 < moved[0, 0] < 0.0021 and np.count_nonzero(moved) == 1

    rows = np.zeros((6, bare.model.count))
    for part, along in zip(direction, (0, 1), strict=True):
        unknowns, weights = bare.top_rows(places.reshape(-1, 2), along)
        for row, u, w in zip(rows, unknowns, weights, strict=True):
            np.add.at(row, u, part * w)
    k = np.outer(stiffness, share).ravel()
    for model in (bare.model, board.model):
        model.shift_to(0.0)
    c = rows @ bare.model.solve(rows).T
    expected = c - c @ np.linalg.solve(c + np.diag(1.0 / k), c)
    np.testing.assert_allclose(rows @ board.model.solve(rows).T, expected, atol=1e-8 * c.max())
    push = np.random.default_rng(5).normal(size=(1, bare.model.count))
    energy = board.model.spring_energy(push)
    np.testing.assert_allclose(energy, (push @ rows.T) ** 2 @ k, rtol=1e-9)

    feet[2, 1, 1] += 0.05
    with pytest.raises(ValueError, match=r"strings \[2\] press beside"):
        bare.onto_the_bridges(feet, key)


# ==================================================================================================
# What hangs on the woods
# ==================================================================================================


def test_the_shares_predict_a_stiffer_wood():
    """ADR-0010's test 8: the panel 10% stiffer along its grain moves every one of the lower modes
    as far as its shares say, within 0.1%. (Higher up two modes that lie close can mix.)"""
    board = small_board()
    values, shapes = board.model.modes_near(-square(15.0), 10)
    share = board.share(values, shapes, SPRUCE, "e_l_pa")
    stiffer = small_board(spruce=dataclasses.replace(SPRUCE, e_l_pa=1.1 * SPRUCE.e_l_pa))
    moved, _ = stiffer.model.modes_near(-square(15.0), 10)
    np.testing.assert_allclose(np.sqrt(moved / values), 1.1 ** (0.5 * share), atol=1e-3)
    assert 0.05 < share.min() < share.max() < 0.9


def test_what_the_woods_lose():
    """A mode's loss factor is the mean of the woods' loss factors, weighted by the shares."""
    spruce, ribs, maple = (
        dataclasses.replace(wood, loss={n: x * more for n, x in LOSSES.items()})
        for wood, more in ((SPRUCE, 1.0), (RIB_SPRUCE, 1.5), (MAPLE, 2.0))
    )
    bent, _ = curves()
    board = Soundboard(
        Panel(outline(), thickness_m, spruce),
        [Rib(0.23, 0.02, rib_height_m, ribs)],
        [Bridge(bent, 0.03, maple)],
        0.08,
        0.07,
        4,
    )
    values, shapes = board.model.modes_near(-square(15.0), 6)
    expected = sum(
        wood.loss[name] * board.share(values, shapes, wood, name)
        for wood, name in itertools.product((spruce, ribs, maple), LOSSES)
    )
    np.testing.assert_allclose(board.loss_factors(values, shapes), expected, rtol=1e-9)
    # Nothing is lost by the constants that have no factor, so it is less than the smallest.
    assert 0.0 < expected.max() < 0.032


# ==================================================================================================
# A rib that gets lower, against a side view
# ==================================================================================================

STRIP_M, STRIP_WIDE_M, RIB_WIDE_M, STRIP_THICK_M = 1.0, 0.06, 0.025, 0.009


def strip_height_m(y: float) -> float:
    """The rib's: 23.5 mm in the middle, falling off over the last 25 cm at both ends."""
    return 0.004 + 0.01955 * math.exp(-24.0 * max(0.25 - y, y - (STRIP_M - 0.25), 0.0))


def side_view_hz(elements: int = 60) -> np.ndarray:
    """The strip bending up and down, calculated from its side: in two dimensions, along it (y) and
    through its height (z), with elements that follow the rib's taper. Each part counts with its
    own width, and nothing presses on its sides (plane stress). It has nothing in common with the
    program that is tested: other elements, other fields, other matrices."""

    def law(wood: Wood, e_along: float, nu: float, g: float) -> np.ndarray:
        """Stress from strain (e_yy, e_zz, g_yz)."""
        gives = np.array(
            [[1 / e_along, -nu / e_along, 0], [-nu / e_along, 1 / wood.e_t_pa, 0], [0, 0, 1 / g]]
        )
        return np.linalg.inv(gives)

    # The panel's grain runs across the strip, the rib's along it.
    parts = [(law(SPRUCE, SPRUCE.e_r_pa, SPRUCE.nu_rt, SPRUCE.g_rt_pa), STRIP_WIDE_M, 412.0)] * 2
    of_rib = law(RIB_SPRUCE, RIB_SPRUCE.e_l_pa, RIB_SPRUCE.nu_lt, RIB_SPRUCE.g_lt_pa)
    parts += [(of_rib, RIB_WIDE_M, RIB_SPRUCE.density_kg_m3)] * 4

    # Nodes: three along each element, three through each layer; two layers of panel, four of rib.
    y = np.linspace(0.0, STRIP_M, 2 * elements + 1)
    h = STRIP_THICK_M
    levels = np.linspace(0.0, 1.0, 9)[1:]
    z = np.array(
        [[*np.linspace(-h / 2, h / 2, 5), *(h / 2 + strip_height_m(v) * levels)] for v in y]
    )
    through_all = z.shape[1]
    at, share = np.polynomial.legendre.leggauss(3)
    value = np.stack([at * (at - 1) / 2, 1 - at**2, at * (at + 1) / 2], axis=1)
    slope = np.stack([at - 0.5, -2 * at, at + 0.5], axis=1)
    rows, columns, stiffness, mass = [], [], [], []
    for e in range(elements):
        for layer, (d, wide_m, density) in enumerate(parts):
            grid = [(2 * e + a, 2 * layer + b) for a in range(3) for b in range(3)]
            corners = np.array([(y[i], z[i, k]) for i, k in grid])
            own = np.array([2 * (i * through_all + k) + c for i, k in grid for c in (0, 1)])
            k_own, m_own = np.zeros((18, 18)), np.zeros((18, 18))
            for a, b in itertools.product(range(3), range(3)):
                shape = np.outer(value[a], value[b]).ravel()
                turns = np.stack(
                    [np.outer(slope[a], value[b]).ravel(), np.outer(value[a], slope[b]).ravel()]
                )
                to_real = turns @ corners
                along, up = np.linalg.solve(to_real, turns)
                strain = np.zeros((3, 18))
                strain[0, 0::2], strain[1, 1::2] = along, up
                strain[2, 0::2], strain[2, 1::2] = up, along
                weight = share[a] * share[b] * np.linalg.det(to_real) * wide_m
                k_own += weight * strain.T @ d @ strain
                m_own += weight * density * np.kron(np.outer(shape, shape), np.eye(2))
            rows.append(np.repeat(own, 18))
            columns.append(np.tile(own, 18))
            stiffness.append(k_own.ravel())
            mass.append(m_own.ravel())
    size = 2 * z.size
    where = (np.concatenate(rows), np.concatenate(columns))
    k, m = (coo_matrix((np.concatenate(x), where), (size, size)).tocsc() for x in (stiffness, mass))
    values = eigsh(k, 6, m, sigma=-square(30.0), return_eigenvectors=False)
    return hertz(np.sort(values))[3:]  # after the three motions as a whole


def test_a_rib_that_gets_lower():
    """ADR-0010's test 3: a strip of panel with one rib, whose first three modes up and down agree
    with the side view within 1.5%."""
    board = Soundboard(
        Panel(
            np.array([(0, 0), (STRIP_WIDE_M, 0), (STRIP_WIDE_M, STRIP_M), (0, STRIP_M)], float),
            lambda x, y: STRIP_THICK_M,
            SPRUCE,
        ),
        [Rib(0.5 * STRIP_WIDE_M, RIB_WIDE_M, strip_height_m, RIB_SPRUCE)],
        [],
        0.03,
        0.05,
        5,
        "free",
    )
    values, shapes = board.model.modes_near(-square(30.0), 22)
    # Up and down: both long edges move alike, and the strip moves more up than to the side. The
    # third of them lies close to one that bends it sideways, and has a little of that in it.
    y = np.linspace(0.01, STRIP_M - 0.01, 60)
    one, other = (
        board.model.sample(shapes, np.stack([np.full(60, x), y], axis=1), W) for x in (0.01, 0.05)
    )
    aside = board.model.sample(shapes, np.stack([np.full(60, 0.03), y], axis=1), U)
    alike, askew = ((one + s * other) ** 2 for s in (1.0, -1.0))
    others = np.maximum(askew.mean(axis=1), (aside**2).mean(axis=1))
    up = alike.mean(axis=1) > 10.0 * others
    found_hz = hertz(values[up & (values > square(5.0))])[:3]
    np.testing.assert_allclose(found_hz, side_view_hz(), rtol=0.015)


# ==================================================================================================
# Layers against solid wood
# ==================================================================================================


@pytest.mark.slow
def test_layers_against_solid_wood():
    """ADR-0010's test 2: a piece of soundboard with two ribs and a bridge, once by the layers and
    once as solid wood, cubic through the height of each part, with no theory of plates in it. In
    every band to 8 kHz the median of the modes' frequencies agrees within 2%."""
    size, thick, rib_high, bridge_high = (0.36, 0.45), 0.008, 0.022, 0.032
    x = np.array([0.0, size[0]])
    strip = Curve(x, 0.20 + 0.05 * x / size[0], 0.030)
    outer = np.array([(0, 0), (size[0], 0), size, (0, size[1])], float)
    ribs = [Rib(at, 0.026, lambda y: rib_high, SPRUCE) for at in (0.12, 0.247)]
    layered = Soundboard(
        Panel(outer, lambda x, y: thick, SPRUCE),
        ribs,
        [Bridge(strip, bridge_high, MAPLE)],
        0.04,
        0.03,
        5,
    )

    def solid(rib: bool, bridge: bool) -> Kind:
        """The same pile as solid layers: twelve fields for the panel, nine for each part, whose
        displacements at the glue are the panel's own."""
        panel = np.linspace(-0.5 * thick, 0.5 * thick, 4)
        piles = [(Layer(panel[0], panel[-1], SPRUCE), panel, 0, None)]
        if rib:
            up = panel[-1] + rib_high * np.linspace(0.0, 1.0, 4)
            piles.append((Layer(up[0], up[-1], SPRUCE, 0.5 * math.pi), up, 12, 9))
        if bridge:
            down = panel[0] - bridge_high * np.linspace(0.0, 1.0, 4)
            grain = strip.grain_rad(0.1)
            piles.append((Layer(down[-1], down[0], MAPLE, grain), down, 21, 0))
        profiles: dict[int, dict[int, Profile]] = {}
        for number, (_, levels, first, glued_to) in enumerate(piles):
            for k, shape in enumerate(through(levels)):
                base = first + 3 * k if glued_to is None else first + 3 * (k - 1)
                if k == 0 and glued_to is not None:
                    base = glued_to
                for c in range(3):
                    profiles.setdefault(base + c, {})[number] = Profile(shape)
        numbers = tuple(sorted(profiles))
        fields = [Field(n % 3, profiles[n]) for n in numbers]
        return Kind(numbers, *section(fields, [pile[0] for pile in piles]))

    has_rib, has_bridge = layered.rib >= 0, layered.bridge >= 0
    kinds = [solid(rib, bridge) for rib in (False, True) for bridge in (False, True)]
    edge = layered.mesh.nodes_of_edges(layered.mesh.border)
    held = [(field, edge) for field in range(30)]
    solid_wood = Model(layered.mesh, kinds, 2 * has_rib + has_bridge, held)
    found, known = (
        hertz(model.modes_near(-square(15.0), 170)[0]) for model in (layered.model, solid_wood)
    )
    higher = found / known - 1.0
    for low, high in ((0.0, 1000.0), (1000.0, 3000.0), (3000.0, 5000.0), (5000.0, 8000.0)):
        band = (known >= low) & (known < high)
        assert band.any() and abs(np.median(higher[band])) < 0.02
    assert known[-1] > 8000.0
