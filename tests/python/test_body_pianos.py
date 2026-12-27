# -- Tests / Python: the pianos' bodies from their files of numbers --------------------------------
# OBJECT:    tests of tools/bdsmtools/body/pianos.py, of pianos/grand_274.json (a concert grand) and
#            of pianos/grand_211.json (a board for the Steinway B).
# INVARIANT: the concert grand's board has the size, the crown, the weight and the first modes that
#            were published for the real one; the smaller one stands to it as was published, and has
#            the strings that the engine plays. On both the bridges are one piece, and every string
#            presses on the wood of its own and holds it with its steel.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       ADR-0010 6 and 7 (what was measured on the real board, and where); test_body_board.py
#            (soundboards in general).
"""A file has a few thousand numbers, read off drawings and tables. A wrong one is seen where many
of them come together: in a weight, an area, a frequency. The concert grand's published ones are
from N. Plath's dissertation (Hamburg 2019) about the building of one. Of the Steinway B's board
only a few are published; the rest is scaled from the concert grand's (ADR-0010 7), so what can be
checked is how the two stand to each other, and to the strings.
"""

import math

import numpy as np
import pytest

import bdsmcore
from bdsmtools.body.modes import hertz, square
from bdsmtools.body.pianos import APART_M, Piano, distance_m
from bdsmtools.body.stack import W

PIANO = Piano.read("grand_274")
SMALLER = Piano.read("grand_211")
BOTH = pytest.mark.parametrize("piano", [PIANO, SMALLER], ids=lambda piano: piano.numbers["name"])


def area_m2(polygon: np.ndarray) -> float:
    """Of a closed polygon."""
    x, y = polygon.T
    return 0.5 * abs(x @ np.roll(y, 1) - y @ np.roll(x, 1))


def test_the_outline_and_the_panel():
    """2.09 by 1.44 m along and across the piano, 2.05 square meters; 9 mm thick in the middle and 6
    at the edge."""
    outline = np.array(PIANO.numbers["panel"]["outline_m"])
    c, s = math.cos(PIANO.grain_rad), math.sin(PIANO.grain_rad)
    drawn = outline @ np.array([[c, -s], [s, c]])  # turned back into the drawing
    np.testing.assert_allclose(np.ptp(drawn, axis=0), [2.09, 1.44], atol=0.01)
    assert area_m2(outline) == pytest.approx(2.05, rel=0.01)
    panel = PIANO.panel()
    x, y = outline.mean(axis=0)
    assert panel.thickness_m(x, y) == pytest.approx(0.009)
    assert panel.thickness_m(*outline[7]) == pytest.approx(0.006)
    held = panel.outline_m  # by the rim: 2.8 cm inside the edge along most of it
    away = [distance_m(outline, *place) for place in held]
    assert np.median(away) == pytest.approx(0.028, abs=0.003) and min(away) > 0.0


@BOTH
def test_the_crown(piano):
    """Nearly a cylinder, whose crest runs with the strings: across them the board bends with a
    radius of 14.8 m, along them with one of 88 m, and it is a little twisted. Its top is in the
    middle, toward the strings, whose side is that of negative z."""
    panel, outline = piano.panel(), np.array(piano.numbers["panel"]["outline_m"])
    middle = 0.5 * (outline.min(axis=0) + outline.max(axis=0))
    off, step = middle + np.array([0.1, 0.05]), 0.3
    along, across = step * np.array(piano.along_the_strings())

    def bent(one: np.ndarray, other: np.ndarray) -> float:
        """The second derivative along two directions, off the middle [1/m]."""
        plus = panel.crown_m(*(off + one + other)) + panel.crown_m(*(off - one - other))
        minus = panel.crown_m(*(off + one - other)) + panel.crown_m(*(off - one + other))
        return (plus - minus) / (2.0 * step) ** 2

    assert 1.0 / bent(across, across) == pytest.approx(14.8, rel=0.005)
    assert 1.0 / bent(along, along) == pytest.approx(88.0, rel=0.01)
    assert bent(along, across) == pytest.approx(0.0076)
    assert panel.crown_m(*middle) == 0.0 < min(panel.crown_m(*place) for place in outline)


def test_the_distance_from_a_line():
    """From a square's edge: inside, outside, and beyond a corner."""
    corners = np.array([(0, 0), (1, 0), (1, 1), (0, 1)], float)
    for place, expected in (((0.3, 0.4), 0.3), ((0.5, -0.2), 0.2), ((1.3, 1.4), 0.5)):
        assert distance_m(corners, *place) == pytest.approx(expected)


@BOTH
def test_the_bridges_are_one_piece(piano):
    """Treble bridge, bass bridge and tip meet without a gap or an overlap, and together the bend is
    a ring of the same width as they are."""
    treble, bass, tip = piano.strips
    ring, width = treble.ring, 0.0315
    (cx, cy), inner = ring.center_m, ring.radius_m - 0.5 * width
    end = treble.ends_m[1]
    assert end == bass.ends_m[1] == tip.ends_m[0] < cx + inner
    # At the dashed line the tip's edges are the outer edges of both.
    assert tip.edges_m(end) == pytest.approx((treble.edges_m(end)[0], bass.edges_m(end)[1]))
    for bridge, side in ((treble, -1.0), (bass, 1.0)):
        # From the curve onto the ring, as well as the drawing's line and its circle meet. (Both run
        # steeply there, so a millimeter across them is more along y.)
        before, after = bridge.until_m - 1e-6, bridge.until_m + 1e-6
        assert bridge.middle_m(before) == pytest.approx(bridge.middle_m(after), abs=3e-3)
        np.testing.assert_allclose(bridge.edges_m(before), bridge.edges_m(after), atol=8e-3)
        x = 0.5 * (bridge.until_m + end)
        low, high = np.array(bridge.edges_m(x)) - cy
        radii = np.hypot(x - cx, [low, high])
        np.testing.assert_allclose(np.sort(radii), [inner, inner + width], atol=1e-9)
        assert side * low > 0.0 and side * high > 0.0
        # The grain follows it: a small step along the middle line.
        step = bridge.middle_m(x + 1e-6) - bridge.middle_m(x - 1e-6)
        assert math.tan(bridge.grain_rad(x)) == pytest.approx(step / 2e-6, rel=1e-4)
    x = np.linspace(treble.ends_m[0], treble.until_m, 200)
    assert max(treble.edges_m(v)[1] - treble.edges_m(v)[0] for v in x) < 1.6 * width


@BOTH
def test_the_strings_press_on_their_bridges(piano):
    """243 strings or 236, 20 keys on the bass bridge. Every one presses on 10 mm behind its front
    pin, all of it between the edges of its own bridge, give or take the millimeters of a bridge's
    end. The strings of a key lie 4 mm apart, measured across them."""
    key, unison = piano.strings()
    feet, weights = piano.feet()
    assert len(key) == len(feet) == {"grand_274": 243, "grand_211": 236}[piano.numbers["name"]]
    assert weights.sum() == pytest.approx(1.0)
    assert np.all(np.diff(key) >= 0) and unison[0] == 0
    treble, bass, _ = piano.strips
    toward_tail, across = piano.along_the_strings()
    along = (feet[:, 3] - feet[:, 0]) @ toward_tail
    np.testing.assert_allclose(along, np.linalg.norm(feet[:, 3] - feet[:, 0], axis=1), rtol=1e-9)
    for k, places in zip(key, feet, strict=True):
        bridge = bass if k < 20 else treble
        for x, y in places:
            start, end = bridge.ends_m
            low, high = bridge.edges_m(min(max(x, start), end))
            assert start - 2e-3 < x < end + 2e-3 and low - 1e-3 < y < high + 1e-3
    middle = np.einsum("spc,p->sc", feet, weights)
    apart = np.abs(np.diff(middle, axis=0) @ across)[np.diff(key) == 0]
    np.testing.assert_allclose(apart, APART_M, rtol=1e-9)


@BOTH
def test_the_front_pins_stand_in_a_row(piano):
    """Every string's front pin stands 10 mm before the middle line of its bridge, measured across
    the bridge: those of one key too, which lie beside each other along it. Within a millimeter but
    for the keys on both sides of the gap between the bridges, 20 and 21: there a bridge's direction
    is known from one side only."""
    key, _ = piano.strings()
    feet, _ = piano.feet()
    # The Gauss points lie symmetrically over the 10 mm, so the pin is half of that before their
    # middle, toward the hammers.
    toward_tail, _ = piano.along_the_strings()
    pins = feet.mean(axis=1) - 0.005 * toward_tail
    treble, bass, _ = piano.strips
    for k, pin in zip(key, pins, strict=True):
        bridge = bass if k < 20 else treble
        x = np.linspace(pin[0] - 0.03, pin[0] + 0.03, 1201)
        x = x[(x > bridge.ends_m[0]) & (x < bridge.ends_m[1])]
        line = np.array([bridge.middle_m(v) for v in x])
        nearest = np.hypot(x - pin[0], line - pin[1]).min()
        assert nearest == pytest.approx(0.010, abs=2e-3 if k in (19, 20) else 1e-3)


def test_the_strings_pull_as_hard_as_the_table_says():
    """208 kN in all; the lowest string 2.03 m long, the highest 54 mm."""
    length_m, tension_n = PIANO.pulls()
    assert tension_n.sum() == pytest.approx(208e3, rel=1e-3)
    assert length_m[0] == pytest.approx(2.026) and length_m[-1] == pytest.approx(0.054)


def test_the_smaller_board_has_the_strings_that_the_engine_plays():
    """For every key the same number of strings, of the same length, with the same pull and with as
    much steel: so the engine's own piano plays a table of this board, string by string."""
    key, unison = SMALLER.strings()
    length_m, tension_n = SMALLER.pulls()
    keys = [bdsmcore.default_piano_key(21 + k, 48000.0) for k in range(88)]
    assert [k.unison for k in keys] == np.bincount(key).tolist()
    own = [list(keys[k].strings)[u] for k, u in zip(key, unison, strict=True)]
    np.testing.assert_allclose(length_m, [s.length_m for s in own], rtol=1e-3)
    # The pull goes with the pitch, which may be tuned by some cents: 1 % is 9 of them.
    np.testing.assert_allclose(tension_n, [s.tension_n for s in own], rtol=1e-2)
    steel_m = np.array(SMALLER.numbers["strings"]["core_m"])[key]
    np.testing.assert_allclose(steel_m, [s.core_diameter_m for s in own], rtol=1e-3)


@BOTH
def test_the_room_behind_the_bridge(piano):
    """From its place on the bridge a string can go on along itself until it is above the edge of
    the wood, and not before. Another program, written apart from this one, has the same for the
    first keys of the treble bridge. For the lowest it has 28.6 and 16.2 cm, because it lets the
    bass strings run at a slant, as they do; here all strings run one way."""
    key, _ = piano.strings()
    feet, weights = piano.feet()
    along, _ = piano.along_the_strings()
    outline = np.array(piano.numbers["panel"]["outline_m"])
    place, room = np.einsum("spc,p->sc", feet, weights), piano.room_m()
    for p, m in zip(place, room, strict=True):
        assert distance_m(outline, *(p + m * along)) < 1e-9
        between = [distance_m(outline, *(p + f * m * along)) for f in np.linspace(0.02, 0.98, 25)]
        assert min(between) > 1e-3 * m
    lowest = {"grand_274": 0.286, "grand_211": 0.162}[piano.name]
    assert room[0] == pytest.approx(lowest, rel=0.04)
    if piano is SMALLER:
        assert room[key == 20].mean() == pytest.approx(0.171, abs=2e-3)
        assert room[key == 23].mean() == pytest.approx(0.258, abs=2e-3)


@BOTH
def test_the_strings_hold_the_bridge_with_their_steel(piano):
    """With 10 cm of every string behind the bridge: the highest, of 0.78 mm or so, holds it along
    itself with a million newtons per meter. A bass string's copper counts for nothing, so its
    steel holds no more than three times as much."""
    key, _ = piano.strings()
    ties = piano.ties(np.full(len(key), 0.1), 202.0e9)
    steel_m = np.array(piano.numbers["strings"]["core_m"])
    highest = 202.0e9 * 0.25 * math.pi * steel_m[87] ** 2 / 0.1
    assert ties.stiffness_n_m[-1] == pytest.approx(highest) == pytest.approx(1.0e6, rel=0.15)
    assert 1.0 < ties.stiffness_n_m[0] / highest < 6.0
    np.testing.assert_allclose(ties.direction, piano.along_the_strings()[0])
    np.testing.assert_array_equal(ties.feet_m, piano.feet()[0])
    half = piano.ties(np.full(len(key), 0.05), 202.0e9)
    np.testing.assert_allclose(half.stiffness_n_m, 2.0 * ties.stiffness_n_m)


@pytest.fixture(scope="module")
def free_board():
    """The board before it is glued into the rim, coarse."""
    return PIANO.soundboard(0.09, 0.08, 3, edge="free")


def test_the_weight_of_the_board(free_board):
    """Two such boards were weighed, 13.70 and 14.09 kg, bridges and all. This one has 13.6."""
    moved = np.zeros(free_board.model.count)
    numbers = free_board.model.unknown[:, W]
    moved[numbers[numbers >= 0]] = 1.0
    assert moved @ free_board.model.mass_times(moved) == pytest.approx(13.6, rel=0.02)


def test_the_smaller_board_stands_to_the_larger_as_published():
    """1.50 by 1.32 m along and across the piano, 64% of the concert grand's area. The ribs stand
    12.2 cm apart on average, as published. Their height is fitted, so that the two boards' modes
    per hertz stand to each other as Boutillon, Ege and Paulello calculated from the real sizes:
    0.76. That is for a board that moves as one plate, so it is counted from 300 Hz to 1.5 kHz.
    Higher up the waves run between the ribs, and the smaller board has fewer still."""
    outline = np.array(SMALLER.numbers["panel"]["outline_m"])
    c, s = math.cos(SMALLER.grain_rad), math.sin(SMALLER.grain_rad)
    np.testing.assert_allclose(
        np.ptp(outline @ np.array([[c, -s], [s, c]]), axis=0), [1.50, 1.32], atol=0.01
    )
    larger = np.array(PIANO.numbers["panel"]["outline_m"])
    assert area_m2(outline) / area_m2(larger) == pytest.approx(0.64, abs=0.01)
    ribs = np.array([rib[0] for rib in SMALLER.numbers["ribs"]["each_m"]])
    assert np.abs(np.diff(ribs)).mean() == pytest.approx(0.122, abs=0.001)

    counts = []
    for piano in (SMALLER, PIANO):
        model = piano.soundboard(0.075, 0.06, 4).model
        below = []
        for hz in (300.0, 1500.0):
            model.shift_to(square(hz))
            below.append(model.below())
        counts.append(below[1] - below[0])
    assert counts[0] / counts[1] == pytest.approx(0.76, abs=0.06)


def test_the_first_modes_in_the_rim():
    """ADR-0010's test 7, its first part: glued into its rim the real board has its first resonances
    at 59, 84 and 113 to 120 Hz. It was measured in air, whose mass makes them slower by 8.4, 5.0
    and 3.4%; this board is in empty space. Without the air's part its modes lie within 10% of the
    real ones, and the wood takes some 1.0 to 1.2% of their energy in each radian."""
    board = PIANO.soundboard(0.09, 0.08, 4)
    values, shapes = board.model.modes_near(-square(15.0), 4)
    in_air = hertz(values[:3]) * (1.0 - np.array([0.084, 0.050, 0.034]))
    np.testing.assert_allclose(in_air, [59.0, 84.0, 116.5], rtol=0.10)
    losses = board.loss_factors(values, shapes)
    assert 0.009 < losses.min() < losses.max() < 0.0125


def test_the_strings_feel_the_board():
    """The bridge's top can be asked for at every string's foot, or a millimeter beside it, where a
    triangle's straight edge cuts the bridge's curve."""
    board = PIANO.soundboard(0.09, 0.08, 3)
    feet, _ = PIANO.feet()
    triangles, _, _ = board.mesh.locate(feet.reshape(-1, 2))
    on_bridge = board.bridge[triangles] >= 0
    assert np.mean(on_bridge) > 0.98
    unknowns, weights = board.top_rows(feet.reshape(-1, 2)[on_bridge], 2)
    ones = np.zeros(board.model.count)
    numbers = board.model.unknown[:, W]
    ones[numbers[numbers >= 0]] = 1.0
    np.testing.assert_allclose((ones[unknowns] * weights).sum(axis=1), 1.0, atol=1e-2)
