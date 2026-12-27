# -- Tests / Python: a computed soundboard's table for the engine ----------------------------------
# OBJECT:    tests of tools/bdsmtools/body/table.py: each step from a shape to the table by itself,
#            against an answer that is known, and then the whole way with the concert grand on a
#            mesh that is far too coarse, with and without air.
# INVARIANT: the table says of the board what the board itself says; the engine takes it.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       table.py's overview (the steps); test_body_pianos.py (the piano's numbers);
#            test_air_fold.py (the air).
"""From modes to a table: the grid, the give at rest, the strings behind the bridge, the
microphones, the air's patterns, the slices on disk, the command.
"""

import dataclasses
import math

import numpy as np
import pytest

import bdsmcore
from bdsmtools.air import answers, fold
from bdsmtools.body import table
from bdsmtools.body.pianos import Piano
from bdsmtools.body.soundboard import BESIDE_M
from bdsmtools.body.table import Asked, BodyTableSpec, MeshSpec, Motion, make_table
from bdsmtools.fem import mode_table
from bdsmtools.fem.board_standin import MicSpec
from bdsmtools.fem.board_table import AirAnswers, spring_below

PIANO = Piano.read("grand_274")
# Far too coarse, but every string has its place and every part its wood.
COARSE = MeshSpec(0.12, 0.12, 2)
SPEC = BodyTableSpec(PIANO.numbers, COARSE, up_to_hz=420.0)
# Of every string there is a third of its speaking length behind the bridge, but 6 cm at least and
# 30 at most, and its end stays 3 cm inside the edge of the wood.
BEHIND_M = np.array([0.3 if m > 0.9 else 0.06 if m < 0.18 else m / 3.0 for m in PIANO.pulls()[0]])
BEHIND_M = np.minimum(BEHIND_M, PIANO.room_m() - 0.03)


# ==================================================================================================
# The steps by themselves
# ==================================================================================================


def test_the_grid_fills_an_outline():
    """A quarter of a ring, which bends inward: its points lie in it, and stand for its area."""
    angle = np.linspace(0.0, 0.5 * math.pi, 60)
    circle = np.stack([np.cos(angle), np.sin(angle)], axis=1)
    points = table.grid(np.vstack([0.5 * circle, 0.3 * circle[::-1]]))
    radius = np.linalg.norm(points, axis=1)
    assert radius.min() > 0.299 and radius.max() < 0.501 and points.min() > 0.0
    assert len(points) * table.GRID_M**2 == pytest.approx(0.25 * math.pi * 0.16, rel=0.01)
    assert len(np.unique(np.round(points / table.GRID_M * 2.0), axis=0)) == len(points)


def test_springs_under_a_board_give_the_modes_of_both_together():
    """Three springs under a body of 12 masses. If all modes are mixed, the result is that of the
    body with the springs built in: the pitches, the shapes at every row, the give."""
    rng = np.random.default_rng(1)
    a = rng.normal(size=(12, 12))
    stiffness, rows = 1e6 * (a @ a.T + np.eye(12)), rng.normal(size=(5, 12))
    spring = np.array([2e5, 7e5, 1e6])

    def modes(k: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        values, shapes = np.linalg.eigh(k)
        return np.sqrt(values) / (2.0 * math.pi), shapes

    freq, shapes = modes(stiffness)
    loss = 0.02
    board = table._Board(
        freq_hz=freq.copy(),
        decay_per_s=math.pi * loss * freq,
        rows=rows @ shapes,
        face=(np.eye(12) @ shapes).astype(np.float32),
        compliance=rows @ np.linalg.solve(stiffness, rows.T),
    )
    table.hold(board, spring, to_hz=np.inf)
    both = stiffness + (rows[:3].T * spring) @ rows[:3]
    expected_hz, expected = modes(both)
    np.testing.assert_allclose(board.freq_hz, expected_hz, rtol=1e-12)
    np.testing.assert_allclose(board.compliance, rows @ np.linalg.solve(both, rows.T), rtol=1e-9)
    # A mode's sign is free, so its rows are compared squared, and with the face's.
    np.testing.assert_allclose(board.rows**2, (rows @ expected) ** 2, atol=1e-9)
    np.testing.assert_allclose(rows @ board.face, board.rows, atol=1e-5)
    # A new mode is a mixture of the old ones. Each of them brings its decay with the part of the
    # motion's energy that it has.
    parts = (shapes.T @ expected) ** 2
    np.testing.assert_allclose(board.decay_per_s, math.pi * loss * freq @ parts, rtol=1e-9)


def test_springs_mix_only_the_modes_below_their_limit():
    """Those above keep pitch and loss, and all stand in the order of their pitch afterwards."""
    rows = np.ones((1, 4))
    freq = np.array([100.0, 200.0, 299.0, 301.0])
    board = table._Board(
        freq.copy(), 0.1 * freq, rows.copy(), np.eye(4, dtype=np.float32), 1e-3 * np.eye(1)
    )
    table.hold(board, np.array([1e6]), to_hz=300.0)
    assert board.freq_hz[2] == 301.0 and board.decay_per_s[2] == pytest.approx(30.1)
    assert board.freq_hz[3] > 301.0 and np.all(np.diff(board.freq_hz) > 0.0)
    np.testing.assert_array_equal(board.face[:, 2], [0.0, 0.0, 0.0, 1.0])
    # The three that were mixed have the springs' stiffness on top: the sum of their omega^2.
    mixed = np.delete(board.freq_hz, 2)
    grown = (2.0 * math.pi) ** 2 * ((mixed**2).sum() - (freq[:3] ** 2).sum())
    assert grown == pytest.approx(3e6, rel=1e-9)


def test_what_the_modes_leave_of_the_give_is_the_bare_boards():
    """Forty masses, of whose modes the table has thirty and the springs mix the lower ten. What the
    thirty do not hold of the give is the same before and after, and has no direction in which the
    board would give less than nothing. The give of springs that hold all forty would leave one."""
    rng = np.random.default_rng(4)
    omega = 2.0 * math.pi * np.linspace(100.0, 4000.0, 40)
    rows, spring = rng.normal(size=(6, 40)), np.full(4, 3e6)
    give = (rows / omega**2) @ rows.T
    held = rows[:4]

    def left(compliance: np.ndarray, board: table._Board) -> np.ndarray:
        """What the engine carries as a spring: the give without the table's modes."""
        return spring_below(compliance, board.rows, board.freq_hz)

    board = table._Board(
        omega[:30] / (2.0 * math.pi), np.ones(30), rows[:, :30].copy(), np.eye(30), give.copy()
    )
    before = left(give, board)
    table.hold(board, spring, to_hz=1010.0)
    assert np.all(2.0 * math.pi * board.freq_hz[:10] > omega[:10])
    after = left(board.compliance, board)
    np.testing.assert_allclose(after, before, atol=1e-12 * np.abs(give).max())
    assert np.linalg.eigvalsh(after)[0] > -1e-12 * np.abs(give).max()
    on_all = np.linalg.solve(np.diag(omega**2) + (held.T * spring) @ held, rows.T)
    assert np.linalg.eigvalsh(left(rows @ on_all, board))[0] < -1e-3 * np.linalg.norm(before)


def test_what_a_piston_sends_to_a_microphone():
    """On the axis of a round piston in a wall the pressure has a closed form: for the velocity v
    it is rho c v (exp(-i k z) - exp(-i k sqrt(z^2 + a^2))), the piston moving toward the
    microphone. The table's weights are for a coordinate that moves away from it."""
    angle = np.linspace(0.0, 2.0 * math.pi, 400, endpoint=False)
    radius, z, rho, c = 0.3, 2.5, 1.2, 343.0
    disk = table.grid(radius * np.stack([np.cos(angle), np.sin(angle)], axis=1))
    area = math.pi * radius**2 / len(disk)  # the grid's own is 0.1% off
    freq = np.array([50.0, 400.0, 1500.0, 4000.0])
    motion = Motion(disk + 0.5, np.array([1.0, 1.0]), area, np.ones((len(disk), 4), np.float32))
    accel, vel = table.heard(freq, motion, (MicSpec(0.0, 0.0, z),), rho, c)
    omega = 2.0 * math.pi * freq
    k = omega / c
    exact = -rho * c * (np.exp(-1j * k * z) - np.exp(-1j * k * math.hypot(z, radius)))
    exact *= np.exp(1j * k * z)  # without the way
    np.testing.assert_allclose(1j * omega * accel[0] + vel[0], exact, rtol=5e-3)


def test_the_air_sees_the_face_in_patterns():
    """A sum of patterns gives back its own amounts, and the same as the air's module says. Every
    pattern up to the limit is offered, once."""
    sides = (0.5, 0.4)
    every = table.patterns(sides, 60.0)
    kappa = answers.sines(every, sides)
    assert np.all(np.diff(kappa) >= 0.0) and kappa[-1] < 60.0
    expected = [(i, j) for i in range(1, 40) for j in range(1, 40)]
    fits = answers.sines(np.array(expected), sides) < 60.0
    assert {tuple(p) for p in every} == {p for p, f in zip(expected, fits, strict=True) if f}
    x, y = (
        g.ravel() for g in np.meshgrid(np.arange(0.005, 0.5, 0.01), np.arange(0.005, 0.4, 0.01))
    )
    places = np.stack([x, y], axis=1)
    amount = np.random.default_rng(2).normal(size=(len(every), 3))
    waves = np.sin(np.outer(x, every[:, 0] * math.pi / 0.5))
    waves *= np.sin(np.outer(y, every[:, 1] * math.pi / 0.4))
    face = table.on_patterns(every, sides, places, (waves @ amount).astype(np.float32))
    np.testing.assert_allclose(face.amount, amount, atol=2e-5)
    same = fold.Face.sampled(every, sides, x, y, table.GRID_M**2, waves @ amount)
    np.testing.assert_allclose(face.amount, same.amount, atol=2e-5)


@pytest.mark.parametrize("name", ["grand_211", "grand_274"])
def test_every_string_finds_its_bridge_on_the_tables_mesh(name):
    """A bridge's curved edge is made of straight ones there, so that a string's place can lie a
    little beside its triangles. None lies farther off than what may be mended."""
    piano = Piano.read(name)
    board = piano.soundboard(table.MESH.along_m, table.MESH.across_m, 1)
    feet, _ = piano.feet()
    moved = np.linalg.norm(board.onto_the_bridges(feet, piano.strings()[0]) - feet, axis=2)
    assert moved.max() <= BESIDE_M + 1e-9 and np.mean(moved > 0.0) < 0.02


# ==================================================================================================
# The concert grand, coarsely
# ==================================================================================================


@pytest.fixture(scope="module")
def coarse_board():
    """The board on this mesh, held by the strings' steel, what is asked of it, and 40 modes."""
    ties = PIANO.ties(BEHIND_M, 202.0e9)
    board = PIANO.soundboard(COARSE.along_m, COARSE.across_m, COARSE.degree, ties=ties)
    asked = Asked.of(PIANO, board, table.grid(PIANO.panel().outline_m))
    return board, asked, board.model.modes_near(0.0, 40)


def test_the_rows_are_the_motion_under_the_strings(coarse_board):
    """Down, across and along at each string: the bridge's top there, in the strings' directions."""
    board, asked, (_, shapes) = coarse_board
    kept = asked.keep(shapes[:5])
    feet, share = PIANO.feet()
    count = len(feet)
    assert kept["rows"].shape == (5, 3 * count)
    # Three strings from three regions, their places well inside the bridge.
    along, across = PIANO.along_the_strings()
    for string in (5, 120, 200):
        three = []
        for direction in range(3):
            unknowns, weights = board.top_rows(feet[string], direction)
            three.append(np.einsum("mpn,pn,p->m", shapes[:5][:, unknowns], weights, share))
        flat = np.stack(three[:2], axis=1)
        np.testing.assert_allclose(kept["rows"][:, string], three[2], rtol=1e-9)
        np.testing.assert_allclose(kept["rows"][:, count + string], flat @ across, rtol=1e-6)
        np.testing.assert_allclose(kept["rows"][:, 2 * count + string], flat @ along, rtol=1e-6)


def test_slices_are_known_by_the_question(coarse_board):
    """Another grid, another place for one string or another numbering is another question, and gets
    slices of its own. The same question asked again is the same."""
    _, asked, _ = coarse_board
    moved = asked.weights.copy()
    moved[7, 0] += 1e-9
    others = [
        dataclasses.replace(asked, face=asked.face[1:]),
        dataclasses.replace(asked, weights=moved),
        dataclasses.replace(asked, unknowns=asked.unknowns + 1),
    ]
    assert len({asked.name, *(other.name for other in others)}) == 4
    assert dataclasses.replace(asked, weights=asked.weights.copy()).name == asked.name


def test_the_give_at_rest_is_what_a_push_does(coarse_board):
    """It is symmetric, and no less than what forty modes hold of it. Pushed at one string, every
    string's place moves as the static solution says."""
    board, asked, (values, shapes) = coarse_board
    give = asked.give_at_rest()
    np.testing.assert_array_equal(give, give.T)
    rows = asked.keep(shapes)["rows"].T
    left = spring_below(give, rows, np.sqrt(values) / (2.0 * math.pi))
    strongest = np.linalg.eigvalsh(give)[-1]
    assert np.linalg.eigvalsh(left)[0] > -1e-9 * strongest
    assert np.trace(left) < 0.35 * np.trace(give)
    push = np.zeros(board.model.count)
    np.add.at(push, asked.unknowns[300], asked.weights[300])
    board.model.shift_to(0.0)
    moved = asked.keep(board.model.solve(push)[None])["rows"][0]
    np.testing.assert_allclose(moved, give[300], rtol=1e-6, atol=1e-6 * abs(give[300]).max())


@pytest.fixture(scope="module")
def made(tmp_path_factory):
    """The whole way without air: the folder of the slices, what was said, the table, the motion."""
    folder, lines = tmp_path_factory.mktemp("slices"), []
    result = make_table(SPEC, lines.append, slices=folder)
    return folder, lines, *result


def assert_the_panel_moves_with_the_bridge(whole, motion) -> None:
    """Under a string the panel goes up and down as the bridge's top does, in every mode: so rows
    and face are in the same order and have the same signs and sizes."""
    for string in (10, 100, 200):
        away = np.linalg.norm(motion.places_m - whole["string.place_m"][string], axis=1)
        rows = whole["port.weight"][string]
        close = 0.1 * np.abs(rows).max()
        np.testing.assert_allclose(motion.down[away.argmin()], rows, atol=close)


def test_every_mode_is_in_the_table_once(coarse_board, made):
    """As many as the board has, each once. Then the tension behind the bridge is on them."""
    _, _, (values, _) = coarse_board
    _, lines, whole, _ = made
    assert sum(" Hz: modes 0 to 119" in line for line in lines) == 1
    bare = np.sqrt(values) / (2.0 * math.pi)
    freq = whole["mode.freq_hz"]
    assert len(freq) == np.count_nonzero(bare < 420.0) and np.all(np.diff(freq) >= 0.0)
    assert np.all(freq > bare[: len(freq)] - 1e-6) and freq[0] > bare[0] + 5.0
    assert any(f"without it {bare[0]:.1f} Hz" in line for line in lines)


def test_the_wood_loses_and_the_strings_do_not(coarse_board, made):
    """2.5% of the wood's energy in each radian. The part of a mode's energy that lies in the
    strings' steel is k u^2 / omega^2 with the motion u along each string, and it stays. The springs
    of the tension mix the modes and their decays, and the sum of those is the same after it."""
    _, asked, (values, shapes) = coarse_board
    whole = made[2]
    modes, count = len(whole["mode.freq_hz"]), len(BEHIND_M)
    kept = asked.keep(shapes[:modes])
    stiffness = PIANO.ties(BEHIND_M, 202.0e9).stiffness_n_m
    in_the_steel = kept["rows"][:, 2 * count :] ** 2 @ stiffness / values[:modes]
    assert 0.02 < in_the_steel.max() < 0.5
    decay_per_s = 0.5 * 0.025 * np.sqrt(values[:modes]) * (1.0 - in_the_steel)
    # (The steel holds each of a string's four places by itself, the row is their mean.)
    assert whole["mode.decay_per_s"].sum() == pytest.approx(decay_per_s.sum(), rel=1e-5)
    loss = whole["mode.decay_per_s"] / (math.pi * whole["mode.freq_hz"])
    assert 0.012 < loss.min() < 0.024 and loss.max() < 0.0251


def test_the_strings_behind_the_bridge_hold_it(coarse_board, made):
    """Each is a spring, its tension over its length there, up and down and to the side alike. The
    table's modes are those of the board on these 486 springs. Of the give they hold what they hold
    with the springs, and the rest is the board's without them."""
    _, asked, (values, shapes) = coarse_board
    whole = made[2]
    assert BEHIND_M.min() == 0.06 and BEHIND_M.max() == 0.3 and len(set(BEHIND_M)) > 30
    assert 0.25 < BEHIND_M[0] < 0.26 and np.count_nonzero(BEHIND_M[:20] < 0.3) == 5
    spring = np.tile(PIANO.pulls()[1] / BEHIND_M, 2)
    held = len(spring)
    modes = len(whole["mode.freq_hz"])
    rows = asked.keep(shapes[:modes])["rows"].T
    stiffness = np.diag(values[:modes]) + (rows[:held].T * spring) @ rows[:held]
    expected_hz = np.sqrt(np.linalg.eigvalsh(stiffness)) / (2.0 * math.pi)
    np.testing.assert_allclose(whole["mode.freq_hz"], expected_hz, rtol=1e-6)
    bare, freq = asked.give_at_rest(), np.sqrt(values[:modes]) / (2.0 * math.pi)
    given = spring_below(whole["port.compliance"], whole["port.weight"], whole["mode.freq_hz"])
    expected = spring_below(bare, rows, freq)
    np.testing.assert_allclose(given, expected, atol=1e-6 * np.abs(bare).max())


def test_the_arrays_of_the_table(made):
    """243 strings on two bridges, three rows each; the give is more than the modes hold; the motion
    of the face on the rectangle around the board."""
    _, _, whole, motion = made
    count, modes = 243, len(whole["mode.freq_hz"])
    rows, give = whole["port.weight"], whole["port.compliance"]
    assert rows.shape == (3 * count, modes) and give.shape == (3 * count, 3 * count)
    left = np.linalg.eigvalsh(spring_below(give, rows, whole["mode.freq_hz"]))
    assert left[0] > -1e-9 * left[-1]
    arc, bridge = whole["string.arc_m"], whole["string.bridge"]
    assert np.count_nonzero(bridge == 0) == np.count_nonzero(PIANO.strings()[0] < 20)
    for which, long_m in ((0, 0.35), (1, 1.5)):  # as far as the drawing's bridges reach
        on = arc[bridge == which]
        assert on[0] == 0.0 and np.all(np.diff(on) > 0.0) and on[-1] > long_m
    np.testing.assert_allclose(motion.sides_m, [2.09, 1.44], atol=0.01)
    assert motion.down.shape == (len(motion.places_m), modes)
    assert np.all(motion.places_m > 0.0) and np.all(motion.places_m < motion.sides_m)
    assert_the_panel_moves_with_the_bridge(whole, motion)
    # The highest strings end nearest to the hammers, and stand at the far side.
    x, y = whole["string.place_m"].T
    assert x.argmin() > 230 and y.argmax() > 230 and np.all(np.diff(y[bridge == 1]) > 0.0)


def test_the_engine_takes_it(made):
    """At a sample rate for which 420 Hz are enough: it carries every mode up to 0.45 of it."""
    _, _, whole, _ = made
    taken = bdsmcore.FullBoard(mode_table.to_bytes(whole.arrays), 900.0)
    assert taken.report["carried"] == np.count_nonzero(whole["mode.freq_hz"] < 405.0) > 10


def air_for_the_board(folder, sides_m) -> AirAnswers:
    """Made-up answers, written and read: on the longest patterns the mass that an endless plate's
    air has there, half as much again, and a resistance that takes a hundredth of it per radian."""
    pairs = table.patterns(sides_m, 12.0)
    kappa, quarter = answers.sines(pairs, sides_m), 0.25 * sides_m[0] * sides_m[1]
    freq = np.arange(20.0, 501.0, 20.0)
    diagonal = np.cumsum(np.r_[0, np.arange(len(pairs), 1, -1)])
    reactance = np.zeros((len(freq), len(pairs) * (len(pairs) + 1) // 2))
    reactance[:, diagonal] = np.outer(2.0 * math.pi * freq, 1.5 * 2.0 * 1.2 / kappa * quarter)
    path = answers.write(
        folder,
        answers.Answers("open", freq, pairs, sides_m, 0.01 * reactance, reactance, 1.2, 343.0),
    )
    return AirAnswers.read(path.parent, "open")


def with_air(air: AirAnswers) -> BodyTableSpec:
    """The recipe with this air, folded into the modes below 300 Hz."""
    folding = fold.FoldSpec(to_hz=300.0, with_to_hz=400.0, loss_has_air=False)
    named = dataclasses.replace(air.spec(), folding=folding)
    return dataclasses.replace(SPEC, air=named)


def test_with_its_air_the_board_is_slower_and_quieter(made, tmp_path):
    """No slice is computed again. The lowest mode sinks as the mass of its air says, by some
    percent; every mode loses more than before; the spring below the modes is the bare board's."""
    slices, _, bare, motion = made
    air = air_for_the_board(tmp_path, tuple(motion.sides_m))
    lines = []
    whole, after = make_table(with_air(air), lines.append, air, slices)
    assert not any(" Hz: modes " in line for line in lines)
    first, second = bare["mode.freq_hz"][0], whole["mode.freq_hz"][0]
    # Its own air: 1.5 x 2 rho / kappa for each pattern, or 2 rho / kappa for the short ones.
    face = table.on_patterns(
        every := table.patterns(tuple(motion.sides_m), table.SHORTEST_RAD_M),
        tuple(motion.sides_m),
        motion.places_m,
        motion.down[:, :1],
    )
    kappa = answers.sines(every, tuple(motion.sides_m))
    more = np.where(kappa < 12.0, 1.5, 1.0) * 2.0 * 1.2 / kappa
    mass = 0.25 * np.prod(motion.sides_m) * (face.amount[:, 0] ** 2 @ more)
    assert 0.1 < mass < 0.6
    assert second == pytest.approx(first / math.sqrt(1.0 + mass), rel=0.02)
    loss = whole["mode.decay_per_s"] / (math.pi * whole["mode.freq_hz"])
    assert loss.min() > 0.018 and after.down.shape == (len(motion.places_m), len(loss))
    springs = [
        spring_below(t["port.compliance"], t["port.weight"], t["mode.freq_hz"])
        for t in (bare, whole)
    ]
    np.testing.assert_allclose(springs[1], springs[0], atol=1e-9 * np.abs(springs[0]).max())
    assert_the_panel_moves_with_the_bridge(whole, after)


def test_air_that_is_not_the_recipes_or_the_boards_is_refused(made, tmp_path):
    """Without the answers that the recipe names, with others, and with those of another outline."""
    slices, _, _, motion = made
    air = air_for_the_board(tmp_path, tuple(motion.sides_m))
    for given in (None, dataclasses.replace(air, lid=dataclasses.replace(air.lid, sha256="other"))):
        with pytest.raises(answers.AirError, match="not the ones that the recipe names"):
            make_table(with_air(air), air=given)
    other = air_for_the_board(tmp_path, (2.1, 1.45))
    with pytest.raises(answers.AirError, match="solved for a board of"):
        make_table(with_air(other), air=other, slices=slices)


def test_the_command(made, tmp_path, monkeypatch, capsys):
    """It writes the table, a file beside it with the motion, and does not compute it twice. The
    numbers are those of the fixture's run, but not to the last bit: the solver's threads add up in
    any order."""
    slices, _, whole, motion = made
    monkeypatch.setattr(table, "MESH", COARSE)
    call = [str(tmp_path), "grand_274", "--cap-hz", "420", "--slices", str(slices), "--face"]
    assert table.main(call) == 0
    path = tmp_path / SPEC.file_name()
    assert path.name.startswith("board-grand_274-0.42k-")
    written = mode_table.read(path)
    for name, array in whole.arrays.items():
        close = 1e-9 * np.abs(array).max()
        np.testing.assert_allclose(written[name], array, rtol=0.0, atol=close)
    with np.load(path.with_name(f"{path.stem}-face.npz")) as face:
        close = 1e-6 * np.abs(motion.down).max()
        np.testing.assert_allclose(face["down"], motion.down, rtol=0.0, atol=close)
        np.testing.assert_array_equal(face["places_m"], motion.places_m)
        assert float(face["area_m2"]) == table.GRID_M**2
    capsys.readouterr()
    assert table.main(call) == 0 and "is there already" in capsys.readouterr().out
    assert table.main([str(tmp_path), "no_such_piano"]) == 1
    assert table.main([str(tmp_path), "grand_274", "--air", str(tmp_path)]) == 1
    assert "air-open.bdsmt is not there" in capsys.readouterr().err
    with pytest.raises(SystemExit):
        table.main([str(tmp_path), "grand_274", "--lid", "half"])
