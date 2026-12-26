# -- Tests / The board's table with its air: the generator with its option --air -------------------
# OBJECT:    bdsmtools.fem.board_table with the air folded in: what it hands to bdsmtools.air.fold,
#            what it does with the answer, and how the table says which air is in it.
# INVARIANT: at every string the table with air moves as the board and that air solved together, and
#            below its modes it leaves the spring of the table without; a table without air is what
#            it was before there was any, name and bytes.
# ENFORCED:  test: this file.
# SEE:       test_air_fold.py (the folding itself); test_bridged_board.py (the table without air);
#            ADR-0008.
"""The soundboard's table with its air, on a board of thirteen modes, six of them in the band.

The air is made up: a weight and a brake on every pattern of the plate's motion, tied together a
little, about as strong as the real one. The real answers are 200 MB files outside the repository
(bdsmtools.air), and bdsmtools.air.check_fold uses them.
"""

from __future__ import annotations

import dataclasses
import math
import re

import numpy as np
import pytest

from bdsmtools.air import answers, check_fold, fold
from bdsmtools.fem import board_standin as bs
from bdsmtools.fem import board_table, mode_table
from bdsmtools.fem.board_table import AirAnswers, BoardTableSpec
from bdsmtools.fem.bridge_beam import Section
from bdsmtools.fem.bridged_board import BridgedBoardSpec
from bdsmtools.fem.near_field import mic_weights
from bdsmtools.fem.plate_functions import PlateFunctions, ThicknessShear, thick_functions
from bdsmtools.mics import shapes

SIDES = (bs.PlateSpec().length_x_m, bs.PlateSpec().width_y_m)
CAP_HZ = 300.0


def small(**given) -> BridgedBoardSpec:
    """A board on panels of 3 cm. Its bridges are a concert grand's, whatever size the piano's own
    recipe has, so that another size there does not move this file's bounds."""
    bridges = {"bass": Section(width_m=0.0315, height_m=0.052)}
    bridges["treble"] = Section(width_m=0.0315, height_m=0.038)
    return BridgedBoardSpec(**{**given, "panel_m": 0.03, **bridges})


SMALL_BOARD = small(shear=None, cap_hz=CAP_HZ, foot="sliding")
SMALL = fold.FoldSpec(
    to_hz=150.0, with_to_hz=220.0, steps=40, limit=fold.RadiationLimit(from_hz=40.0, full_hz=55.0)
)


def made_up(lid: str, weight: float, brake: float) -> answers.Answers:
    """An air over the patterns to 9 x 7. With a weight of 1 it weighs as much as on an endless
    plate, 2 rho / kappa per square meter. It takes sound away between 30 and 140 Hz only, most at
    65: with a brake of 1, a mode that carries a tenth of its mass in air gives it 1 % of its energy
    per radian there. A tenth of either ties the patterns to each other."""
    half_waves = np.array([(i, j) for i in range(1, 10) for j in range(1, 8)])
    kappa = answers.sines(half_waves, SIDES)
    area = 0.25 * SIDES[0] * SIDES[1]
    share = np.sqrt(area * 2.0 * 1.2 / kappa)
    tie = 0.9 * np.eye(len(kappa)) + 0.1 * np.ones((len(kappa), len(kappa)))
    mass = share[:, None] * tie * share
    freq = np.linspace(10.0, 320.0, 32)
    octaves = np.clip(np.log(freq / 30.0) / math.log(140.0 / 30.0), 0.0, 1.0)
    takes = 0.1 * np.sin(math.pi * octaves) ** 2
    upper = np.triu_indices(len(kappa))
    w = 2.0 * math.pi * freq
    return answers.Answers(
        lid=lid,
        freq_hz=freq,
        half_waves=half_waves,
        sides_m=SIDES,
        resistance=brake * (takes * w)[:, None] * mass[upper],
        reactance=weight * w[:, None] * mass[upper],
        density_kg_m3=1.2,
        sound_speed_m_s=343.0,
        about={"made_by": "a test"},
    )


@pytest.fixture
def folder(tmp_path, monkeypatch):
    """A folder with the answers for two lids, and a generator that folds them into a small board:
    panels of 3 cm on the bridges, and a band of 150 Hz instead of 1 kHz."""
    air = tmp_path / "air"
    air.mkdir()
    answers.write(air, made_up("open", 1.0, 2.0))
    answers.write(air, made_up("half", 1.4, 4.0))
    monkeypatch.setattr(board_table, "PLATE_FOLD", SMALL)
    monkeypatch.setattr(board_table, "BridgedBoardSpec", small)
    return air


FORCED = [5, 100, 233]  # the strings that push, straight up and down
BAND = np.exp(np.arange(math.log(25.0), math.log(120.0), 0.01))  # to 0.8 of the band


def of_table(t: mode_table.ModeTable, to: str) -> np.ndarray:
    """How far each row of an array of the table moves per newton at the three strings,
    (frequencies, rows, 3): the modes as the engine runs them."""
    w, w0 = 2.0 * math.pi * BAND[:, None], 2.0 * math.pi * t["mode.freq_hz"][None]
    h = 1.0 / (w0**2 - w * w + 2j * t["mode.decay_per_s"][None] * w)
    return np.einsum("tk,fk,rk->ftr", t[to], h, t["port.weight"][FORCED])


def on_patterns(plate: PlateFunctions, shapes: np.ndarray, half_waves: np.ndarray) -> np.ndarray:
    """How much of each pattern a motion of the plate holds, from its deflection at 59 x 59 points,
    where the sines are orthogonal."""
    step = np.arange(1, 60) / 60.0
    x, y = (g.ravel() for g in np.meshgrid(step, step, indexing="ij"))
    deflection = plate.fields(x * SIDES[0], y * SIDES[1]).w @ shapes
    i, j = half_waves.T
    sines = np.sin(math.pi * np.outer(x, i)) * np.sin(math.pi * np.outer(y, j))
    return (2.0 / 60.0) ** 2 * sines.T @ deflection


@pytest.mark.parametrize("lid", ["open", "half"])
def test_a_small_table_with_air(folder, tmp_path, lid):
    """The command with and without air, and the table against board and air solved together by
    other means: the board's modes from BridgedBoard, the plate's motion from its deflection at a
    grid of points, and at each frequency one system of equations. All rows of the strings and the
    bridges, pushed at three strings, 25 to 120 Hz: off by 3 % in the median and by 6 for one pair
    in twenty (rms over the band; bounds 6 and 9)."""
    command = [str(tmp_path), "--plate", "thin", "--foot", "sliding", "--cap-hz", f"{CAP_HZ:g}"]
    assert board_table.main(command) == 0
    assert board_table.main([*command, "--air", str(folder), "--lid", lid]) == 0
    bare_path, path = sorted(tmp_path.glob("*.bdsmt"), key=lambda p: "-air-" in p.name)
    assert path.name.startswith(f"board-thin-sliding-air-{lid}-0.3k-")
    bare, t = mode_table.read(bare_path), mode_table.read(path)

    # What the recipe says of the air; the table without says nothing.
    assert "air" not in bare.recipe and "air" not in bare_path.name
    said = t.recipe["air"]
    air, open_air = answers.read(folder, lid), answers.read(folder, "open")
    assert (said["lid"], said["answers_sha256"]) == (lid, air.sha256)
    assert said["open_sha256"] == open_air.sha256
    assert said["folding"]["to_hz"] == 150.0 and said["generator"] == fold.GENERATOR

    # All that has to do with the strings' and microphones' places stays.
    for name in ("mode.complete_to_hz", "mic.place_m", "mic.distance_m"):
        np.testing.assert_array_equal(t[name], bare[name])
    for name in ("note", "unison", "bridge", "arc_m", "place_m"):
        np.testing.assert_array_equal(t[f"string.{name}"], bare[f"string.{name}"])
    n, strings = len(t["mode.freq_hz"]), len(t["string.note"])
    assert t["port.weight"].shape == (2 * strings, n) and t["segment.weight"].shape == (32, n)
    assert (t["mode.mass_kg"] == 1.0).all() and (t["mode.role"] == 0).all()

    # The motion. The loss of the wood is 2 % less what the open air takes, at least the half.
    spec = BoardTableSpec(board=SMALL_BOARD)
    board, _, _ = board_table.board_of(spec)
    modes = board.modes()
    on_plate = modes.shapes[: board.plate.count]
    np.testing.assert_array_equal(modes.freq_hz, bare["mode.freq_hz"])
    amount = on_patterns(board.plate, on_plate, air.half_waves)
    face = fold.Face(air.half_waves, SIDES, amount)
    body = fold.Body(modes.freq_hz, modes.decay_per_s, face, bare["port.weight"])
    low = int(np.searchsorted(modes.freq_hz, SMALL.with_to_hz))
    own = fold.own_air(body, open_air, open_air.on_modes(amount[:, :low]), SMALL)
    omega = 2.0 * math.pi * modes.freq_hz
    wood = np.maximum(0.02 - own.radiated, 0.01) * omega * np.sqrt(1.0 + own.mass)
    seen = amount * own.seen
    pushes = air.on_modes(seen)
    for name in ("port.weight", "segment.weight"):
        exact = []
        for f in BAND:
            w = 2.0 * math.pi * f
            d = np.diag(omega**2 - w * w + 1j * wood * w) + 1j * w * pushes.at(f)
            exact.append(bare[name] @ np.linalg.solve(d, bare["port.weight"][FORCED].T))
        off = np.sqrt(
            (np.abs(of_table(t, name) - exact) ** 2).mean(0) / (np.abs(exact) ** 2).mean(0)
        )
        assert np.median(off) < 0.06 and np.percentile(off, 95) < 0.09, name

    # Which bare modes a new one is made of can be read from its weights at the strings' rows. The
    # segments move with them, the microphones hear them as far as the air sees them, and the
    # bridges have their share by strain.
    mixture = np.linalg.lstsq(bare["port.weight"], t["port.weight"], rcond=None)[0]
    np.testing.assert_allclose(t["segment.weight"], bare["segment.weight"] @ mixture, atol=1e-12)
    accel, vel = mic_weights(
        board.plate,
        on_plate @ (own.seen[:, None] * mixture),
        t["mode.freq_hz"],
        spec.mics,
        spec.air_density_kg_m3,
        spec.sound_speed_m_s,
    )
    np.testing.assert_allclose(t["mic.acceleration"], accel, atol=1e-7 * np.abs(accel).max())
    np.testing.assert_allclose(t["mic.velocity"], vel, atol=1e-7 * np.abs(vel).max())
    strain = (omega[:, None] * mixture) ** 2
    share = bare["mode.bridge_share"] @ strain / strain.sum(0)
    np.testing.assert_allclose(t["mode.bridge_share"], share, atol=1e-9)

    # The spring below the modes, what they leave of the compliance, is the bare board's.
    def left(table: mode_table.ModeTable) -> np.ndarray:
        g = table["port.weight"] / (2.0 * math.pi * table["mode.freq_hz"])
        return table["port.compliance"] - g @ g.T

    np.testing.assert_allclose(left(t), left(bare), atol=1e-12 * np.abs(left(bare)).max())
    assert np.abs(t["port.compliance"] - bare["port.compliance"]).max() > 1e-8


def test_a_table_with_a_wrong_spring_does_not_get_out(folder, monkeypatch):
    """The trap of fold.py's overview, sprung on purpose: the give at rest goes into the table as it
    was without air. The generator finds it by itself."""
    air = AirAnswers.read(folder, "open")
    spec = BoardTableSpec(board=SMALL_BOARD, air=air.spec())
    monkeypatch.setattr(fold.Folded, "compliance", lambda self, whole, bare: whole)
    with pytest.raises(fold.FoldError, match="the spring below the modes has changed"):
        board_table.make_table(spec, air=air)


@pytest.mark.parametrize("lid", ["open", "half"])
def test_the_check_by_hand_runs(folder, monkeypatch, capsys, lid):
    """bdsmtools.air.check_fold on the small board instead of ADR-0008's. Its own solution of board
    and air agrees with the table in every band, so only the ADR's tones are missed; with this
    board's own tones in their place every bound holds. Without the answers it says which file it
    needs, and where nothing can be folded, why."""
    monkeypatch.setattr(check_fold, "the_piano", lambda cap_hz: BoardTableSpec(board=SMALL_BOARD))
    command = ["--air", str(folder), "--lid", lid, "--cap-hz", f"{CAP_HZ:g}"]
    assert check_fold.main(command) == 1
    said = capsys.readouterr().out
    broken = [line for line in said.splitlines() if "BROKEN" in line]
    assert broken and all("tone at" in line for line in broken)
    own = re.findall(r"tone at ([0-9.]+) Hz, ([0-9.]+) / s", said)
    monkeypatch.setitem(check_fold.TONES, lid, tuple((float(f), float(s)) for f, s in own))
    assert check_fold.main(command) == 0
    assert "every bound holds" in capsys.readouterr().out

    assert check_fold.main([*command, "--lid", "off"]) == 1
    assert "air-off.bdsmt is not there" in capsys.readouterr().err
    monkeypatch.setattr(board_table, "PLATE_FOLD", dataclasses.replace(SMALL, to_hz=20.0))
    assert check_fold.main(command) == 1
    assert "no mode below 20 Hz" in capsys.readouterr().err


def test_the_check_by_hand_finds_a_wrong_table(folder, monkeypatch):
    """One defect for each bound of check_fold.compare(), put into a table that is right, and just
    that bound is broken."""
    air = AirAnswers.read(folder, "open")
    spec = BoardTableSpec(board=SMALL_BOARD, air=air.spec())
    table = board_table.make_table(spec, air=air)
    # Modes above 180 Hz stand beside those that are solved together, as on a board to 21.6 kHz.
    monkeypatch.setattr(check_fold, "SOLVED_TO_HZ", 180.0)
    reference = check_fold.Reference(spec, air)
    pitch, decay = table["mode.freq_hz"], table["mode.decay_per_s"]
    rings = np.flatnonzero(decay / (math.pi * pitch) < 0.05)[:3]
    tones = tuple((pitch[k], decay[k]) for k in rings)

    def broken(tones=tones, **arrays: np.ndarray) -> set[str]:
        """What the check finds wrong with these arrays in the table's place."""
        said: list[str] = []
        named = {name.replace("_", ".", 1): x for name, x in arrays.items()}
        wrong = dataclasses.replace(table, arrays={**table.arrays, **named})
        count = check_fold.compare(wrong, reference, SMALL.to_hz, tones, said.append)
        lines = [line for line in said if "BROKEN" in line]
        assert len(lines) == count
        kinds = ("strings' ends", "takes from a string", "Re Y", "spring", "tone at")
        return {kind for kind in kinds for line in lines if kind in line}

    assert broken() == set()

    # A tone half as strong again across the strings only, and the spring set right for it.
    k, omega = rings[2], 2.0 * math.pi * pitch[rings[2]]
    louder = table["port.weight"].copy()
    was = louder[:, k] / omega
    louder[len(louder) // 2 :, k] *= 1.5
    now = louder[:, k] / omega
    held = table["port.compliance"] + np.outer(now, now) - np.outer(was, was)
    assert broken(port_weight=louder, port_compliance=held) == {"strings' ends"}
    # Modes that lose too little, below the tones that ring or between them.
    assert "takes from a string" in broken(mode_decay_per_s=0.3 * decay)
    # The highest mode gains energy.
    assert "Re Y" in broken(mode_decay_per_s=np.append(decay[:-1], -decay[-1]))
    # The give at rest of the board without air: the trap of fold.py's overview.
    assert broken(port_compliance=reference.compliance) == {"spring"}
    # Tones that are not there.
    for f, s in ((1.02, 1.0), (1.0, 1.2)):
        assert broken(tones=((f * tones[0][0], s * tones[0][1]),)) == {"tone at"}


def test_the_same_air_gives_the_same_table(folder, tmp_path, capsys):
    """Not computed twice; the same bytes when it is; another name as soon as the air is another."""
    command = [str(tmp_path), "--plate", "thin", "--foot", "sliding", "--cap-hz", "200"]
    command += ["--air", str(folder)]
    assert board_table.main(command) == 0
    (path,) = tmp_path.glob("*.bdsmt")
    before = path.read_bytes()
    capsys.readouterr()
    assert board_table.main(command) == 0
    assert "is there already" in capsys.readouterr().out
    assert board_table.main([*command, "--again"]) == 0
    assert path.read_bytes() == before
    answers.write(folder, made_up("open", 1.0, 2.01))
    assert board_table.main(command) == 0
    assert len(list(tmp_path.glob("*.bdsmt"))) == 2


def test_the_shapes_beside_the_table(folder, tmp_path, monkeypatch, capsys):
    """With --shapes a second file has the table's own modes with the motion of the whole plate, as
    the air hears it: at fifty points, what the folding makes of the bare modes' deflection there.
    (To 32 bits: 3e-8 of the largest, measured on 25 December 2026.) The table is the same as
    without. If the shapes alone are missing they are made, and the table is not touched."""
    foldings, fold_them = [], fold.fold

    def kept(*a, **k) -> fold.Folded:
        foldings.append(fold_them(*a, **k))
        return foldings[-1]

    monkeypatch.setattr(fold, "fold", kept)
    command = [str(tmp_path), "--plate", "thin", "--foot", "sliding", "--cap-hz", f"{CAP_HZ:g}"]
    command += ["--air", str(folder)]
    assert board_table.main(command) == 0
    (path,) = tmp_path.glob("*.bdsmt")
    before = path.read_bytes()
    path.unlink()
    assert board_table.main([*command, "--shapes"]) == 0
    assert path.read_bytes() == before
    beside = path.with_name(f"{path.stem}-shapes.bdsmt")
    t, heard = mode_table.read(path), shapes.read(beside)
    np.testing.assert_array_equal(heard.freq_hz, t["mode.freq_hz"])
    np.testing.assert_array_equal(heard.decay_per_s, t["mode.decay_per_s"])
    np.testing.assert_array_equal(heard.strings, t["port.weight"])
    assert heard.about == t.recipe and heard.air_density_kg_m3 == t.recipe["air_density_kg_m3"]

    board, _, _ = board_table.board_of(BoardTableSpec(board=SMALL_BOARD))
    on_plate = foldings[-1].heard(board.modes().shapes[: board.plate.count])
    at = np.random.default_rng(1).uniform(size=(50, 2))
    want = board.plate.fields(at[:, 0] * SIDES[0], at[:, 1] * SIDES[1]).w @ on_plate
    i, j = heard.face.half_waves.T
    sines = np.sin(math.pi * np.outer(at[:, 0], i)) * np.sin(math.pi * np.outer(at[:, 1], j))
    np.testing.assert_allclose(sines @ heard.face.amount, want, atol=1e-6 * np.abs(want).max())

    capsys.readouterr()
    assert board_table.main([*command, "--shapes"]) == 0
    assert "is there already" in capsys.readouterr().out
    whole = beside.read_bytes()
    beside.unlink()
    path.write_bytes(before[:-1])  # not the table's own bytes: they would not come back by chance
    assert board_table.main([*command, "--shapes"]) == 0
    assert "stays as it is" in capsys.readouterr().out
    assert path.read_bytes() == before[:-1] and beside.read_bytes() == whole


def test_the_plates_motion_in_the_airs_patterns():
    """A thick plate has up to three functions with the same half-waves, one that bends and two that
    shear; the air knows one pattern for them. A plate of 10 x 8 cm, which has all three kinds below
    70 kHz, in four motions made of all its functions at random. At 50 points the patterns' sum is
    the deflection, to rounding."""
    plate = dataclasses.replace(bs.PlateSpec(), length_x_m=0.10, width_y_m=0.08)
    functions = thick_functions(plate, ThicknessShear(), 70000.0)
    rng = np.random.default_rng(1)
    shapes = rng.normal(size=(functions.count, 4))
    face = board_table.face_of(functions, shapes)
    pairs = {tuple(p) for p in face.half_waves}
    assert len(face.half_waves) == len(pairs) < np.count_nonzero(functions.amp_w)
    assert face.sides_m == (0.10, 0.08)
    at = rng.uniform(size=(50, 2))
    i, j = face.half_waves.T
    sines = np.sin(math.pi * np.outer(at[:, 0], i)) * np.sin(math.pi * np.outer(at[:, 1], j))
    want = functions.fields(at[:, 0] * 0.10, at[:, 1] * 0.08).w @ shapes
    np.testing.assert_allclose(sines @ face.amount, want, atol=1e-12 * np.abs(want).max())


def test_what_the_command_refuses(folder, tmp_path, capsys, monkeypatch):
    """A folder without the answers: one line that says which file is missing, and no table. A lid
    without an air. An air into which nothing can be folded. And, from Python, answers that are not
    those of the recipe."""
    empty = tmp_path / "empty"
    empty.mkdir()
    command = [str(tmp_path), "--plate", "thin", "--foot", "sliding", "--cap-hz", "200"]
    assert board_table.main([*command, "--air", str(empty)]) == 1
    assert "air-open.bdsmt is not there" in capsys.readouterr().err
    assert board_table.main([*command, "--air", str(folder), "--lid", "off"]) == 1
    assert "air-off.bdsmt is not there" in capsys.readouterr().err
    with pytest.raises(SystemExit):
        board_table.main([*command, "--lid", "half"])
    monkeypatch.setattr(board_table, "PLATE_FOLD", dataclasses.replace(SMALL, to_hz=20.0))
    assert board_table.main([*command, "--air", str(folder)]) == 1
    assert "no mode below 20 Hz" in capsys.readouterr().err
    assert not list(tmp_path.glob("*.bdsmt"))

    spec = BoardTableSpec(board=small(shear=None, cap_hz=200.0))
    air = AirAnswers.read(folder, "half")
    with pytest.raises(answers.AirError, match="not the ones that the recipe names"):
        board_table.make_table(spec, air=air)
    named = dataclasses.replace(spec, air=AirAnswers.read(folder, "open").spec())
    for given in (None, air):
        with pytest.raises(answers.AirError, match="not the ones that the recipe names"):
            board_table.make_table(named, air=given)
