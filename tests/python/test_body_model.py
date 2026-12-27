# -- Tests / Python: a body made of triangles, against bodies with a known answer -----------------
# OBJECT:    tests of tools/bdsmtools/body/mesh.py and model.py, and of the module bdsmbody
#            (bindings/python/body_matrix.cpp); and of modes.py on a real plate.
# INVARIANT: the modes of a plate have their exact frequencies; both solvers find the same; a free
#            body has six motions without strain and weighs what its wood does.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       ADR-0010 10, tests 1 and 4 of its step 1; test_body_layers.py (the wood at one place);
#            test_body_modes.py (the search on made-up spectra).
"""A plate whose modes have a formula.

A rectangular plate of one layer, with edges that are held up and down but free to turn, has modes
that are products of sines and cosines, thick plate or thin. Their frequencies follow from a matrix
of 3 by 3 numbers for each pair of half-waves. No mesh and no polynomial is in that formula, so it
judges all of them together: the mesh, the integrals, the sums, the solver and the search.
"""

import dataclasses
import math

import numpy as np
import pytest

import bdsmbody
from bdsmtools.body.mesh import Mesh, rectangle
from bdsmtools.body.model import Kind, Model, Springs
from bdsmtools.body.modes import all_modes, hertz, square
from bdsmtools.body.stack import BRIDGE, RIB, TILT_X, TILT_Y, Part, Place, U, V, W, stack
from bdsmtools.body.wood import STIFFNESSES, Wood

SPRUCE = Wood("spruce", 430.0, 11.0e9, 0.8e9, 0.5e9, 0.7e9, 0.671e9, 0.033e9)
LENGTH_M, WIDTH_M, THICKNESS_M = 0.70, 0.48, 0.009
SOLVERS = pytest.mark.parametrize("with_scipy", [False, True], ids=["system", "scipy"])


def exact_hz(up_to_hz: float) -> np.ndarray:
    """All frequencies of the hinged plate below one [Hz], rising: Mindlin's equations with

        w = sin(p x) sin(q y),   b_x = cos(p x) sin(q y),   b_y = sin(p x) cos(q y),

    p = i pi / length, q = j pi / width. A pair with i or j zero has those motions only whose
    sines do not vanish."""
    q_in = SPRUCE.stiffness(thin=True)
    h = THICKNESS_M
    bend_x, bend_y, bend_xy = (q_in[a, b] * h**3 / 12.0 for a, b in ((0, 0), (1, 1), (0, 1)))
    twist = SPRUCE.g_lr_pa * h**3 / 12.0
    shear_x, shear_y = 5.0 / 6.0 * SPRUCE.g_lt_pa * h, 5.0 / 6.0 * SPRUCE.g_rt_pa * h
    weight, inertia = SPRUCE.density_kg_m3 * h, SPRUCE.density_kg_m3 * h**3 / 12.0
    # Shear waves are the slowest at high frequency, so no mode has a larger wavenumber.
    largest = 1.3 * 2.0 * math.pi * up_to_hz / math.sqrt(shear_y / weight) + 60.0
    found = []
    for i in range(int(largest * LENGTH_M / math.pi) + 2):
        for j in range(int(largest * WIDTH_M / math.pi) + 2):
            p, q = i * math.pi / LENGTH_M, j * math.pi / WIDTH_M
            mixed = (bend_xy + twist) * p * q
            k = np.array(
                [
                    [shear_x * p**2 + shear_y * q**2, shear_x * p, shear_y * q],
                    [shear_x * p, bend_x * p**2 + twist * q**2 + shear_x, mixed],
                    [shear_y * q, mixed, twist * p**2 + bend_y * q**2 + shear_y],
                ]
            )
            there = [n for n, x in enumerate((i > 0 and j > 0, j > 0, i > 0)) if x]
            if there:
                size = 1.0 / np.sqrt(np.array([weight, inertia, inertia])[there])
                k = k[np.ix_(there, there)] * np.outer(size, size)
                found += list(np.sqrt(np.linalg.eigvalsh(k)) / (2.0 * math.pi))
    return np.sort([f for f in found if f < up_to_hz])


def hinged_plate(along: int, across: int, degree: int, with_scipy: bool = False) -> Model:
    """The plate as triangles. Its own plane is left out: there it only stretches."""
    mesh = Mesh(*rectangle(LENGTH_M, WIDTH_M, along, across), degree)
    x, y = mesh.nodes_m.T
    ends = np.flatnonzero((x < 1e-9) | (x > LENGTH_M - 1e-9))
    sides = np.flatnonzero((y < 1e-9) | (y > WIDTH_M - 1e-9))
    everywhere = np.arange(mesh.count)
    held = [(U, everywhere), (V, everywhere), (W, ends), (W, sides), (TILT_Y, ends)]
    held.append((TILT_X, sides))
    s = stack(Place(THICKNESS_M), SPRUCE)
    of_one_kind = np.zeros(len(mesh.triangles), int)
    return Model(mesh, [Kind(s.numbers, *s.section())], of_one_kind, held, with_scipy)


# ==================================================================================================
# The plate
# ==================================================================================================


@SOLVERS
def test_a_plate_with_a_known_answer(with_scipy):
    """ADR-0010's test 1: the modes near 1, 3 and 8 kHz within 0.001, 0.01 and 0.5% of the exact
    frequencies, with triangles of the size that a soundboard has (70 by 34 mm)."""
    plate = hinged_plate(10, 14, 6, with_scipy)
    known_hz = exact_hz(9500.0)
    for near_hz, within in ((1000.0, 1e-5), (3000.0, 1e-4), (8000.0, 5e-3)):
        values, _ = plate.modes_near(square(near_hz), 20)
        first = plate.below() - np.count_nonzero(values < square(near_hz))
        np.testing.assert_allclose(hertz(values), known_hz[first : first + 20], rtol=within)


@SOLVERS
def test_every_mode_of_the_plate(with_scipy):
    """ADR-0010's test 4: all modes below 2 kHz, none missing and none twice, with shapes of mass 1
    that have none in common, also where two slices meet."""
    plate = hinged_plate(8, 10, 6, with_scipy)
    known_hz = exact_hz(2000.0)
    found_hz, kept = all_modes(plate, 2000.0, lambda shapes: {"shape": shapes}, count=20)
    np.testing.assert_allclose(found_hz, known_hz, rtol=1e-4)
    shapes = kept["shape"]
    masses = shapes @ plate.mass_times(shapes).T
    np.testing.assert_allclose(masses, np.eye(len(shapes)), atol=1e-7)
    stiffnesses = shapes @ plate.stiffness_times(shapes).T
    scale = square(2000.0)
    np.testing.assert_allclose(stiffnesses, np.diag(square(found_hz)), atol=1e-7 * scale)
    # A slice's modes are all those near its shift: more than one slice was needed.
    assert len(known_hz) > 40


def test_a_finer_mesh_comes_closer_from_above():
    """What moves as polynomials moves less freely than it could, so the frequencies are too high,
    and less so with more triangles or higher polynomials."""
    known_hz = exact_hz(3000.0)[:40]
    errors = []
    for along, across, degree in ((4, 5, 4), (6, 8, 4), (6, 8, 6)):
        values, _ = hinged_plate(along, across, degree).modes_near(-square(15.0), 40)
        error = hertz(values) / known_hz - 1.0
        assert error.min() > -1e-9
        errors.append(error.max())
    assert errors[0] > 3.0 * errors[1] > 30.0 * errors[2]


# ==================================================================================================
# A body that is free, with a rib
# ==================================================================================================


def ribbed_board(with_scipy: bool = False) -> tuple[Model, np.ndarray]:
    """A free panel with a strip in the middle that has a rib, and which triangles have it."""
    mesh = Mesh(*rectangle(0.3, 0.2, 6, 4), 4)
    with_rib = (np.abs(mesh.centers_m()[:, 0] - 0.15) < 0.05).astype(int)
    rib = Part(0.02, SPRUCE, 0.5 * math.pi)
    stacks = [stack(Place(0.008, rib=r), SPRUCE) for r in (None, rib)]
    kinds = [Kind(s.numbers, *s.section()) for s in stacks]
    return Model(mesh, kinds, with_rib, with_scipy=with_scipy), with_rib


def test_a_free_board_moves_as_a_whole():
    """Six motions at 0 Hz, and they are the three displacements and the three tilts; with them the
    board weighs what its wood does. The next mode is a real one."""
    board, with_rib = ribbed_board()
    values, shapes = board.modes_near(-square(15.0), 8)
    assert np.all(np.abs(hertz(np.abs(values[:6]))) < 0.05) and hertz(values[6]) > 100.0
    x, y = board.mesh.nodes_m.T
    ones, none = np.ones_like(x), np.zeros_like(x)
    as_a_whole = [
        {U: ones},
        {V: ones},
        {W: ones},
        {U: -y, V: x},
        {TILT_X: ones, W: -x},
        {TILT_Y: ones, W: -y},
    ]
    motions = np.zeros((6, board.count))
    for motion, fields in zip(motions, as_a_whole, strict=True):
        for field in range(board.unknown.shape[1]):
            there = board.unknown[:, field] >= 0
            motion[board.unknown[there, field]] = fields.get(field, none)[there]
    of_a_bend = shapes[6] @ board.stiffness_times(shapes[6])
    assert np.abs(board.stiffness_times(motions) @ motions.T).max() < 1e-9 * of_a_bend
    # Each of them is a sum of the six modes, and of nothing else.
    shares = motions @ board.mass_times(shapes[:6]).T
    np.testing.assert_allclose(shares @ shapes[:6], motions, atol=1e-6)
    area_m2 = 0.5 * board.mesh.determinant_m2
    weight_kg = SPRUCE.density_kg_m3 * (0.008 * area_m2.sum() + 0.02 * area_m2[with_rib == 1].sum())
    for motion in motions[:3]:
        assert motion @ board.mass_times(motion) == pytest.approx(weight_kg)


def test_a_field_is_only_where_it_belongs():
    """The rib's own fields have unknowns at the nodes of the rib's triangles and nowhere else, and
    a field that is held has none."""
    board, with_rib = ribbed_board()
    there = np.unique(board.mesh.nodes[with_rib == 1])
    np.testing.assert_array_equal(np.flatnonzero(board.unknown[:, RIB] >= 0), there)
    assert board.count == 5 * board.mesh.count + 6 * len(there)
    edge = board.mesh.nodes_of_edges(board.mesh.border)
    held = Model(board.mesh, board.kinds, board.kind_of, [(W, edge), (RIB, edge), (99, edge)])
    assert np.all(held.unknown[edge, W] < 0)
    assert held.count == board.count - len(edge) - len(np.intersect1d(edge, there))


@SOLVERS
def test_a_force_and_what_it_moves(with_scipy):
    """The solution of (K - s M) x = f gives back f, one force or several at a time; and both
    solvers count the same number of modes below."""
    board, _ = ribbed_board(with_scipy)
    forces = np.random.default_rng(2).uniform(-1.0, 1.0, (3, board.count))
    shift = square(1234.0)
    with pytest.raises(RuntimeError, match="shift_to"):
        board.solve(forces)
    board.shift_to(shift)
    x = board.solve(forces)
    back = board.stiffness_times(x) - shift * board.mass_times(x)
    np.testing.assert_allclose(back, forces, atol=1e-6)
    np.testing.assert_allclose(board.solve(forces[1]), x[1], rtol=1e-9, atol=1e-9 * abs(x).max())
    values, _ = board.modes_near(-square(15.0), 60)
    board.shift_to(shift)
    assert board.below() == np.count_nonzero(values < shift) > 6


def test_the_shares_of_a_modes_stiffness():
    """How much of a mode's stiffness hangs on each of the wood's constants: together all of it, and
    each as much as the frequency moves when that constant changes by 0.1%."""
    mesh = Mesh(*rectangle(0.3, 0.2, 6, 4), 4)
    nowhere = np.zeros(len(mesh.triangles), int)

    def panel(wood: Wood) -> tuple[Model, dict[str, np.ndarray]]:
        """A free panel of this wood, and the shares of its stiffness C."""
        s = stack(Place(0.008), wood)
        shares = {name: s.share(wood, name) for name in STIFFNESSES}
        return Model(mesh, [Kind(s.numbers, *s.section())], nowhere), shares

    model, shares = panel(SPRUCE)
    values, shapes = model.modes_near(-square(15.0), 20)
    bent = slice(6, 20)
    parts = {n: model.energy_share(shapes, [c])[bent] / values[bent] for n, c in shares.items()}
    np.testing.assert_allclose(sum(parts.values()), 1.0, rtol=1e-8)
    for name in ("e_l_pa", "e_r_pa", "g_lr_pa"):
        stiffer = dataclasses.replace(SPRUCE, **{name: 1.001 * getattr(SPRUCE, name)})
        moved, _ = panel(stiffer)[0].modes_near(-square(15.0), 20)
        np.testing.assert_allclose((moved / values)[bent] - 1.0, 1e-3 * parts[name], atol=2e-6)


# ==================================================================================================
# The mesh, and the sums
# ==================================================================================================


def test_neighbors_share_their_nodes():
    """However the triangles are given, their corners in any order, a node on a common edge has one
    number and lies at one place."""
    rng = np.random.default_rng(4)
    points, triangles = rectangle(1.0, 0.7, 5, 4)
    points[(points[:, 0] % 1.0 > 0.01) & (points[:, 1] % 0.7 > 0.01)] += 0.03
    for corners in triangles:
        corners[:] = rng.permutation(corners)
    for degree in (1, 2, 5):
        mesh = Mesh(points, triangles, degree)
        assert mesh.determinant_m2.sum() == pytest.approx(2.0 * 0.7)
        first, second, third = (points[mesh.triangles[:, k], None] for k in range(3))
        r, s = mesh.reference.r[None, :, None], mesh.reference.s[None, :, None]
        places = first + r * (second - first) + s * (third - first)
        np.testing.assert_allclose(mesh.nodes_m[mesh.nodes], places, atol=1e-12)
        assert len(np.unique(np.round(mesh.nodes_m, 9), axis=0)) == mesh.count
        assert mesh.count == (5 * degree + 1) * (4 * degree + 1)
        edge = mesh.nodes_m[mesh.nodes_of_edges(mesh.border)]
        away = np.minimum(edge, [1.0, 0.7] - edge).min(axis=1)
        np.testing.assert_allclose(away, 0.0, atol=1e-12)
        assert len(edge) == 2 * (5 + 4) * degree


def test_a_mesh_that_is_none():
    """A triangle without area, and an edge with three triangles, are refused."""
    points = np.array([(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (1.0, 1.0), (2.0, 0.0)])
    with pytest.raises(ValueError, match="without area"):
        Mesh(points, np.array([(0, 1, 4)]), 2)
    with pytest.raises(ValueError, match="more than two"):
        Mesh(points, np.array([(0, 1, 2), (0, 1, 3), (0, 1, 2)]), 2)


def test_the_triangle_at_a_place():
    """Every place in a shape lies in a triangle that is found, with its coordinates there; one
    outside gets a triangle at the edge and lies beyond it."""
    points, triangles = rectangle(1.0, 0.7, 5, 4)
    mesh = Mesh(points, triangles, 1)
    places = np.random.default_rng(5).uniform((0.0, 0.0), (1.0, 0.7), (200, 2))
    triangle, r, s = mesh.locate(places)
    assert r.min() >= -1e-12 and s.min() >= -1e-12 and (r + s).max() <= 1.0 + 1e-12
    first, second, third = (points[mesh.triangles[triangle, k]] for k in range(3))
    back = first + r[:, None] * (second - first) + s[:, None] * (third - first)
    np.testing.assert_allclose(back, places, atol=1e-12)
    (triangle,), (r,), (s,) = mesh.locate(np.array([1.01, 0.35]))
    assert min(r, s, 1.0 - r - s) < 0.0 and mesh.centers_m()[triangle, 0] > 0.8


def test_a_field_at_any_place():
    """A polynomial of the mesh's degree, given at the nodes, has its value and its slopes at any
    place; a field that is held gives zero."""
    mesh = Mesh(*rectangle(0.3, 0.2, 3, 2), 3)
    s = stack(Place(0.008), SPRUCE)
    of_one_kind = np.zeros(len(mesh.triangles), int)
    kinds = [Kind(s.numbers, *s.section())]
    board = Model(mesh, kinds, of_one_kind, [(TILT_X, np.arange(mesh.count))])
    x, y = mesh.nodes_m.T
    shape = np.ones((2, board.count))  # the other fields have something too
    shape[:, board.unknown[:, V]] = [np.zeros_like(x), 1.0 + 2.0 * x - y + x * x * y]
    places = np.random.default_rng(5).uniform((0.0, 0.0), (0.3, 0.2), (25, 2))
    at_x, at_y = places.T
    for slope, expected in enumerate(
        (1 + 2 * at_x - at_y + at_x**2 * at_y, 2 + 2 * at_x * at_y, at_x**2 - 1)
    ):
        value = board.sample(shape, places, V, slope)
        np.testing.assert_allclose(value, [np.zeros(25), expected], atol=1e-10)
    np.testing.assert_array_equal(board.sample(shape, places, TILT_X), 0.0)


@SOLVERS
def test_springs_from_outside(with_scipy):
    """Three springs under the ribbed board with its edge held, each on a mixed motion of a place:
    one of them at the edge, and one so stiff that it stops its place. With C the give of the bare
    board at the springs s and at one more place, it becomes C - C_s (C_ss + 1/k)^-1 C_s^T. The
    count of the modes below a frequency knows of them, and their energy is what they add to K."""
    free, with_rib = ribbed_board()
    edge = free.mesh.nodes_of_edges(free.mesh.border)
    held = [(field, edge) for field in range(BRIDGE)]
    bare = Model(free.mesh, free.kinds, with_rib, held, with_scipy)
    bare.shift_to(0.0)
    places = np.array([(0.21, 0.13), (0.07, 0.15), (0.0, 0.1), (0.25, 0.05)])
    weights = np.zeros((3, 5))
    weights[:, [U, V, W, TILT_X, TILT_Y]] = [
        (0.0, 0.0, 1.0, 0.0, 0.0),
        (0.8, 0.6, 0.0, 0.8 * -0.03, 0.6 * -0.03),
        (0.0, 0.0, 1.0, 0.0, 0.0),
    ]
    stiffness = np.array([3.0e4, 5.0e8, 1.0e6])
    springs = Springs(places[:3], weights, stiffness)
    board = Model(free.mesh, free.kinds, with_rib, held, with_scipy, springs)
    assert board.fingerprint != bare.fingerprint
    # The motions of the three places, and the place beside them moving up and down.
    rows = np.zeros((4, bare.count))
    for row, place, of_fields in zip(rows, places, [*weights, weights[0]], strict=True):
        for field, weight in enumerate(of_fields):
            unknowns, share = bare.rows(place[None], field)
            np.add.at(row, unknowns[0], weight * share[0])
    assert np.all(np.abs(rows[2]) < 1e-15)  # The one at the edge moves nothing.
    c = rows @ bare.solve(rows).T
    board.shift_to(0.0)
    expected = c - c[:, :2] @ np.linalg.solve(c[:2, :2] + np.diag(1.0 / stiffness[:2]), c[:2])
    np.testing.assert_allclose(rows @ board.solve(rows).T, expected, atol=1e-9 * c.max())
    assert abs(expected[1, 1]) < 0.02 * c[1, 1]

    x = np.random.default_rng(3).normal(size=(2, bare.count))
    more = np.einsum("ri,ri->r", x, board.stiffness_times(x) - bare.stiffness_times(x))
    np.testing.assert_allclose(board.spring_energy(x), more, rtol=1e-9)
    np.testing.assert_allclose(more, ((x @ rows[:3].T) ** 2) @ stiffness, rtol=1e-9)
    assert np.all(bare.spring_energy(x) == 0.0)
    wood = np.einsum("ri,ri->r", x, bare.stiffness_times(x))
    own = [kind.stiffness for kind in free.kinds]
    np.testing.assert_allclose(board.energy_share(x, own), wood, rtol=1e-12)

    values, _ = bare.modes_near(0.0, 6)
    for model in (bare, board):
        model.shift_to(1.0001 * values[3])
    assert board.below() < bare.below() == 4
    values, shapes = board.modes_near(0.0, 6)
    given = np.einsum("ri,ri->r", shapes, board.stiffness_times(shapes))
    np.testing.assert_allclose(given, values, rtol=1e-8)


def test_products_and_matrix_are_the_same():
    """K x and M x, summed triangle by triangle, are what the sparse matrix gives, with k and m of
    any size."""
    board, _ = ribbed_board()
    board.shift_to(1.0)
    matrix = board._matrix
    x = np.random.default_rng(6).uniform(-1.0, 1.0, board.count)
    for k, m in ((1.0, 0.0), (0.0, 1.0), (0.7, -3.0e6)):
        matrix.assemble(k, m)
        columns, rows, values = matrix.lower()
        assert len(columns) == board.count + 1 and columns[-1] == len(rows) == len(values)
        product = np.zeros(board.count)
        for j in range(board.count):
            entries = slice(columns[j], columns[j + 1])
            assert rows[columns[j]] == j and np.all(np.diff(rows[entries]) > 0)
            product[rows[entries]] += values[entries] * x[j]
            product[j] += values[entries][1:] @ x[rows[entries]][1:]
        expected = k * board.stiffness_times(x) + m * board.mass_times(x)
        np.testing.assert_allclose(product, expected, atol=1e-10 * np.abs(expected).max())
        if bdsmbody.has_solver:  # the factors of the shift are not those of this matrix
            with pytest.raises(RuntimeError, match="not factorized"):
                matrix.below()


def test_the_fingerprint():
    """The same body has the same fingerprint; a little more wood, one node held, or another mesh
    give another. Stored slices are told apart by it."""

    def prints(thickness_m: float, along: int, held: tuple[int, ...] = ()) -> str:
        """That of a panel."""
        mesh = Mesh(*rectangle(0.3, 0.2, along, 2), 3)
        s = stack(Place(thickness_m), SPRUCE)
        of_one_kind = np.zeros(len(mesh.triangles), int)
        kinds = [Kind(s.numbers, *s.section())]
        return Model(mesh, kinds, of_one_kind, [(W, np.array(held, int))]).fingerprint

    assert prints(0.008, 3) == prints(0.008, 3)
    others = {prints(0.008, 3), prints(0.0080001, 3), prints(0.008, 4), prints(0.008, 3, (5,))}
    assert len(others) == 4


def test_what_the_matrix_refuses():
    """Lists that do not fit together, vectors of the wrong length, and answers before there is
    anything to answer from."""
    s = np.zeros((3, 3, 3, 3))
    one = [np.array([1], np.int32), np.array([0, 1, -1], np.int32), np.zeros(9), np.zeros(1)]
    good = bdsmbody.BodyMatrix(2, s, *one)
    with pytest.raises(ValueError, match="integrals"):
        bdsmbody.BodyMatrix(2, np.zeros((3, 3, 3)), *one)
    with pytest.raises(ValueError, match="out of range"):
        bdsmbody.BodyMatrix(1, s, *one)
    with pytest.raises(ValueError, match="do not fit"):
        bdsmbody.BodyMatrix(2, s, *one[:3], np.zeros(2))
    with pytest.raises(ValueError, match="without fields"):
        bdsmbody.BodyMatrix(2, s, np.array([0], np.int32), *one[1:])
    with pytest.raises(ValueError, match="vectors, unknowns"):
        good.stiffness_times(np.zeros((1, 3)))
    with pytest.raises(ValueError, match="coefficients"):
        good.stiffness_times(np.zeros((1, 2)), np.zeros(4))
    with pytest.raises(RuntimeError, match="nothing is assembled"):
        good.lower()
    # A spring on the first unknown, on two that no triangle holds together, and on none.
    two = [np.array([1, 1], np.int32), np.array([0, 1], np.int32), np.zeros(18), np.zeros(2)]
    s = np.zeros((3, 3, 1, 1))
    number, weight, stiffness = np.array([[0, 1]], np.int32), np.array([[1.0, 0.0]]), np.ones(1)
    held = bdsmbody.BodyMatrix(2, s, *two, number, weight, stiffness)
    assert held.stiffness_times(np.array([[2.0, 3.0]])).tolist() == [[2.0, 0.0]]
    with pytest.raises(ValueError, match="no triangle holds together"):
        bdsmbody.BodyMatrix(2, s, *two, number, np.ones((1, 2)), stiffness)
    with pytest.raises(ValueError, match="reads an unknown out of range"):
        bdsmbody.BodyMatrix(2, s, *two, number - 1, np.ones((1, 2)), stiffness)
    with pytest.raises(ValueError, match="each spring needs"):
        bdsmbody.BodyMatrix(2, s, *two, number, weight, np.ones(2))
    if bdsmbody.has_solver:
        with pytest.raises(RuntimeError, match="nothing is assembled"):
            good.factorize()
        good.assemble(1.0, 0.0)
        with pytest.raises(RuntimeError, match="not factorized"):
            good.below()
