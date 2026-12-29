# -- Tests / The microphones' files: from the command to what the engine reads ---------------------
# OBJECT:    bdsmtools.mics.make, the command; and shapes.py and fields.py, the files that it reads.
# INVARIANT: the two files hold the arrays that make.py's overview lists, in the shapes that it
#            gives, and name the live board's table that they belong to; equal inputs give equal
#            files; a third direction adds arrays and changes no other; inputs that are broken or do
#            not belong together are refused in a sentence.
# ENFORCED:  test: this file.
# SEE:       mics_piano.py (the made-up piano); test_mics_patterns.py, test_mics_bands.py,
#            test_mics_air.py and test_mics_case.py (whether the numbers in the files are right);
#            test_mics_body.py (the other way to a board's shapes).
"""The microphones' files of a made-up piano, made by the command itself."""

from __future__ import annotations

import dataclasses
import json
import math

import mics_piano
import numpy as np
import pytest

from bdsmtools.fem import mode_table
from bdsmtools.mics import bands, fields, kinds, make, shapes
from bdsmtools.mics.shapes import MicsError


def write_live(path, recipe):
    """A live board's table: only the arrays that the microphones ask for."""
    arrays = mics_piano.live_table()
    meaning = {name: ("", "made up") for name in arrays}
    return mode_table.write(path, mode_table.ModeTable(arrays, meaning, recipe))


@pytest.fixture(scope="module")
def made(tmp_path_factory):
    """The command run once for two states of the lid: the folder, and the live table's SHA-256."""
    folder = tmp_path_factory.mktemp("mics")
    shapes.write(folder / "board-shapes.bdsmt", mics_piano.board())
    # The table was made by an older version of the tools than the shapes: it is the same board.
    older = {**mics_piano.RECIPE, "generator": "a test 0", "air": {"generator": "a test 0"}}
    sha256 = write_live(folder / "board-live.bdsmt", {"full_board": older})
    around = [str(fields.write(folder, mics_piano.sound_around(lid))) for lid in ("open", "off")]
    assert make.main([str(folder), *inputs(folder), "--fields", *around]) == 0
    return folder, sha256


def inputs(folder) -> list[str]:
    """The command's two options that it always needs."""
    named = {"--shapes": "board-shapes.bdsmt", "--live": "board-live.bdsmt"}
    return [word for option, name in named.items() for word in (option, str(folder / name))]


def test_the_boards_file(made):
    """Every array by its name and shape, for a board of 278 modes, 50 of them below 3 kHz, with 68
    points in four runs."""
    folder, sha256 = made
    board = mics_piano.board()
    table = mode_table.read(folder / "board-live-microphones.bdsmt")
    a = table.arrays
    assert a["microphones.version"].tolist() == [1.0]
    assert a["microphones.board"].tobytes().hex() == sha256
    np.testing.assert_array_equal(a["board.size_m"], mics_piano.SIDES)
    np.testing.assert_array_equal(a["point.arc_m"], mics_piano.live_table()["point.arc_m"])
    np.testing.assert_array_equal(a["run.first"], [0, 12, 34, 46, 68])
    # Whoever has no live table finds here which points a string's end pushes.
    for name in ("string.point", "string.point_weight"):
        np.testing.assert_array_equal(a[name], mics_piano.live_table()[name])
    points, patterns = a["pattern.weight"].shape
    layers = a["layer.patterns"]
    assert points == 68 and patterns % 16 == 0
    assert layers[0] == patterns and (np.diff(layers) <= 0.0).all() and not (layers % 16).any()
    stepped = int((board.freq_hz < 3000.0).sum())
    assert a["mode.pattern"].shape[0] == stepped and a["mode.pattern"].shape[1] % 8 == 0
    own = np.hypot(a["mode.angular_per_s"], a["mode.decay_per_s"]) / (2.0 * math.pi)
    np.testing.assert_allclose(own, board.freq_hz[:stepped], rtol=1e-12)
    listed = {
        *("microphones.version", "microphones.board", "board.size_m", "point.arc_m", "run.first"),
        *("pattern.weight", "layer.patterns", "mode.decay_per_s", "mode.angular_per_s"),
        *("mode.pattern", "string.point", "string.point_weight"),
    }
    in_a_band = ("window_s", "edge_hz", "first", "frequencies", "patterns", "functions")
    in_a_band += ("function", "answer", "step", "power")
    listed |= {f"band{b}.{what}" for b in range(3) for what in in_a_band}
    assert set(a) == listed
    assert all(a[f"band{b}.patterns"][0] % 16 == 0 for b in range(3))
    assert table.recipe["live_board_sha256"] == sha256


def test_the_airs_file(made):
    """The same for the air, for each lid: the walls of its own lid, the curves of the kinds at
    every frequency of bands and grids in this order, and the solver's speed of sound and loss."""
    folder, sha256 = made
    board = mode_table.read(folder / "board-live-microphones.bdsmt")
    for lid, walls in (("open", 7), ("off", 6)):
        a = mode_table.read(folder / f"board-live-microphones-{lid}.bdsmt").arrays
        assert a["microphones.board"].tobytes().hex() == sha256
        np.testing.assert_allclose(a["air.sound_m_s"], [343.0])
        assert (a["air.absorb_per_m"][0], a["air.floor_m"][0]) == (0.1, -0.78)
        assert a["wall.corner"].shape == (walls, 9)
        freq = np.concatenate(
            [band.freq_hz for band in bands.BANDS]
            + [a[f"air{g}.frequency"] * a[f"air{g}.step_hz"] for g in range(2)]
        )
        for name, curves in kinds.table(freq).items():
            np.testing.assert_array_equal(a[name], curves)
        listed = {"microphones.version", "microphones.board", "board.size_m", "air.sound_m_s"}
        listed |= {"air.absorb_per_m", "air.floor_m", "wall.corner", "source0", "source1"}
        listed |= {f"kind.{name}" for name in kinds.NAMES}
        in_a_grid = ("step_hz", "frequency", "wave", "share", "modes", "set", "channels")
        in_a_grid += ("strength", "strength_step", "mode", "mode_step", "rest", "rest_step")
        listed |= {f"air{g}.{what}" for g in range(2) for what in in_a_grid}
        assert set(a) == listed
        # The reader checks that every matrix has the bytes that the counts ask for.
        for g in range(2):
            mics_piano.grid_answer(a | board.arrays, g)


def test_the_files_of_a_board_with_an_outline(tmp_path):
    """What is different for it: no band 0 in the board's file, but the outline; in the air's file a
    third grid without modes of its own, the walls that are cut, and the outline's polygons. The
    kinds' curves follow the order bands 1 and 2, grids 0 to 2."""
    shapes.write(tmp_path / "board-shapes.bdsmt", mics_piano.board(outline=True))
    write_live(tmp_path / "board-live.bdsmt", {"full_board": mics_piano.RECIPE})
    around = str(fields.write(tmp_path, mics_piano.sound_around(outline=True)))
    assert make.main([str(tmp_path), *inputs(tmp_path), "--fields", around]) == 0
    board = mode_table.read(tmp_path / "board-live-microphones.bdsmt").arrays
    air = mode_table.read(tmp_path / "board-live-microphones-open.bdsmt").arrays
    np.testing.assert_array_equal(board["board.outline_m"], mics_piano.OUTLINE)
    assert {name.partition(".")[0] for name in board if "band" in name} == {"band1", "band2"}
    stepped = (mics_piano.board().freq_hz < 2400.0).sum()
    assert board["mode.pattern"].shape[0] == len(board["mode.decay_per_s"]) == stepped
    assert set(air) >= {"wall.cut", "outline.corner", "outline.corners", "outline.bites"}
    assert air["wall.corner"].shape == (9, 9)
    assert air["air2.modes"].tolist() == [0.0, 0.0] and "air2.mode" not in air
    freq = [band.freq_hz for band in bands.OUTLINED_BANDS]
    freq += [air[f"air{g}.frequency"] * air[f"air{g}.step_hz"] for g in range(3)]
    for name, curves in kinds.table(np.concatenate(freq)).items():
        np.testing.assert_array_equal(air[name], curves)
    for g in range(3):
        mics_piano.grid_answer(air | board, g)


@pytest.mark.parametrize("outline", [False, True])
def test_the_pulls_along_the_strings(outline, tmp_path):
    """Once more for a board whose table has the strings' third direction: what is new are the
    arrays that make.py lists, with `along` in their names, and all others are the same bytes as
    without it. 34 points in two runs; every layer's number of patterns is a multiple of 8, and the
    modes have a row of numbers for as many as a sound at 4.7 kHz (or 3) needs."""
    around = str(fields.write(tmp_path, mics_piano.sound_around(outline=outline)))
    files = []
    for third in (False, True):
        folder = tmp_path / str(third)
        shapes.write(folder / "board-shapes.bdsmt", mics_piano.board(outline, third))
        write_live(folder / "board-live.bdsmt", {"full_board": mics_piano.RECIPE})
        assert make.main([str(folder), *inputs(folder), "--fields", around]) == 0
        names = ("board-live-microphones.bdsmt", "board-live-microphones-open.bdsmt")
        files.append([mode_table.read(folder / name) for name in names])
    a, air = (table.arrays for table in files[1])
    for (before, after), kind in zip(zip(*files, strict=True), ("board", "air"), strict=True):
        new = {name for name in after.arrays if "along" in name}
        assert set(after.arrays) - new == set(before.arrays)
        for name, numbers in before.arrays.items():
            assert after[name].tobytes() == numbers.tobytes(), name
        # Its recipe says so, and is the same otherwise (the shapes come from another file).
        assert set(after.recipe) - set(before.recipe) == {"along"}
        same = set(before.recipe) - {"shapes_sha256"}
        assert all(after.recipe[k] == before.recipe[k] for k in same)
        if kind == "board":
            listed = {"along.arc_m", "along.first", "along.point", "along.point_weight"}
            listed |= {"along.weight", "along.layers", "mode.along"}
            parts = ("patterns", "functions", "function", "answer", "step", "power")
            its_bands = (1, 2) if outline else (0, 1, 2)
            assert new == listed | {f"band{b}.along_{what}" for b in its_bands for what in parts}
            assert (after["along.weight"] != 0.0).any(axis=1).all()
        else:
            grids = range(3 if outline else 2)
            listed = {f"air{g}.along_{what}" for g in grids for what in ("rest", "rest_step")}
            own = ("channels", "strength", "strength_step") if outline else ()
            assert new == listed | {f"air2.along_{what}" for what in own}
        assert all(unit and meaning for unit, meaning in (after.meaning[name] for name in new))
    np.testing.assert_array_equal(a["along.first"], [0, 12, 34])
    np.testing.assert_array_equal(a["along.arc_m"], a["point.arc_m"][:34])
    np.testing.assert_array_equal(a["along.point"], a["string.point"][:48])
    np.testing.assert_array_equal(a["along.point_weight"], a["string.point_weight"][:48])
    layers, patterns = a["along.layers"], a["along.weight"].shape[1]
    assert patterns % 16 == 0 and 0 < layers[0] <= patterns
    assert (np.diff(layers) <= 0.0).all() and not (layers % 8).any()
    # What the first layer leaves out is nothing but zeros.
    assert not a["along.weight"][:, int(layers[0]) :].any()
    assert a["mode.along"].shape[0] == a["mode.pattern"].shape[0]
    assert a["mode.along"].shape[1] % 8 == 0 and a["mode.along"].shape[1] <= patterns
    for g in range(3 if outline else 2):
        mics_piano.grid_answer(air | a, g, "along_")
    for b in (1, 2) if outline else (0, 1, 2):
        assert a[f"band{b}.along_patterns"][0] % 16 == 0
        mics_piano.band_answer(a, b, "along_")


def test_equal_inputs_give_equal_files(made, tmp_path, capsys):
    """The command once more, for the open lid: the same bytes. And where the files are, it leaves
    them alone, unless they were made from something else, or it is told to."""
    folder, _ = made
    command = [str(tmp_path), *inputs(folder), "--fields", str(folder / "field-open.bdsmt")]
    assert make.main(command) == 0
    names = ("board-live-microphones", "board-live-microphones-open")
    for name in names:
        for end in ("bdsmt", "json"):
            again, first = (f / f"{name}.{end}" for f in (tmp_path, folder))
            assert again.read_bytes() == first.read_bytes()
    capsys.readouterr()
    board, air = (tmp_path / f"{name}.bdsmt" for name in names)
    whole = air.read_bytes()
    air.write_bytes(b"not a table")
    assert make.main(command) == 0
    assert capsys.readouterr().out.count("is there already") == 2
    assert air.read_bytes() == b"not a table"
    about = air.with_suffix(".json")
    about.write_text(about.read_text().replace('"recipe_sha256": "', '"recipe_sha256": "0'))
    assert make.main(command) == 0
    assert capsys.readouterr().out.count("is there already") == 1
    assert air.read_bytes() == whole
    board.write_bytes(b"not a table")
    assert make.main([*command[:-2], "--again"]) == 0
    assert board.read_bytes() == (folder / board.name).read_bytes()


def test_the_files_that_it_reads(tmp_path):
    """Shapes and fields come back as they were written; the shapes' amounts have 32 bits. An
    outline comes back if there was one, and so do the motions along the strings."""
    board = mics_piano.board()
    shapes.write(tmp_path / "x.bdsmt", board)
    back = shapes.read(tmp_path / "x.bdsmt")
    for name in ("freq_hz", "decay_per_s", "strings"):
        np.testing.assert_array_equal(getattr(back, name), getattr(board, name))
    np.testing.assert_array_equal(back.face.amount, board.face.amount)
    np.testing.assert_array_equal(back.face.half_waves, board.face.half_waves)
    assert (back.face.sides_m, back.air_density_kg_m3) == (mics_piano.SIDES, 1.204)
    around = mics_piano.sound_around("half")
    path = fields.write(tmp_path, around)
    back = fields.read(path)
    assert (path.name, back.lid, back.sides_m) == ("field-half.bdsmt", "half", mics_piano.SIDES)
    assert back.floor_m == mics_piano.FLOOR_M and len(back.solutions) == len(around.solutions)
    for ours, theirs in zip(back.solutions[::20], around.solutions[::20], strict=True):
        for field in dataclasses.fields(ours):
            a, b = getattr(ours, field.name), getattr(theirs, field.name)
            np.testing.assert_array_equal(a, b)
    assert back.outline_m is None and shapes.read(tmp_path / "x.bdsmt").outline_m is None
    assert shapes.read(tmp_path / "x.bdsmt").along is None
    board = mics_piano.board(along=True)
    shapes.write(tmp_path / "z.bdsmt", board)
    np.testing.assert_array_equal(shapes.read(tmp_path / "z.bdsmt").along, board.along)
    shapes.write(tmp_path / "y.bdsmt", mics_piano.board(outline=True))
    path = fields.write(tmp_path, mics_piano.sound_around(outline=True))
    for read in (shapes.read(tmp_path / "y.bdsmt"), fields.read(path)):
        np.testing.assert_array_equal(read.outline_m, mics_piano.OUTLINE)


def test_the_response_of_a_mode():
    """By hand: at its own frequency a mode answers with -w^2 / (2 i sigma w), and far above it with
    1 / kg, as a free mass; and it swings a little slower than without its loss."""
    board = mics_piano.board()
    own, sigma = 2.0 * math.pi * board.freq_hz[3], board.decay_per_s[3]
    at, far = board.response(np.array([board.freq_hz[3], 1e6]))[:, 3]
    assert at == pytest.approx(1j * own / (2.0 * sigma))
    assert far == pytest.approx(1.0, abs=1e-3)
    assert board.damped_per_s[3] == pytest.approx(math.sqrt(own**2 - sigma**2))


def test_what_the_command_refuses(made, tmp_path, capsys):
    """A file that is not there, a live table of another board, and a floor that is not the case's:
    each with a sentence on the error output and the exit code 1, and without the file that could
    not be made."""
    folder, _ = made
    absent = ["--shapes", str(tmp_path / "none.bdsmt"), *inputs(folder)[2:]]
    assert make.main([str(tmp_path), *absent]) == 1
    assert "--shapes" in capsys.readouterr().err
    another = {**mics_piano.RECIPE, "board": {"plate": "thinner"}}
    without_air = {k: v for k, v in mics_piano.RECIPE.items() if k != "air"}
    for recipe in ({"full_board": another}, {"full_board": without_air}, {}):
        write_live(tmp_path / "other.bdsmt", recipe)
        other = [*inputs(folder)[:2], "--live", str(tmp_path / "other.bdsmt")]
        assert make.main([str(tmp_path), *other]) == 1
        assert "another board" in capsys.readouterr().err
    assert not list(tmp_path.glob("*microphones*"))
    deep = dataclasses.replace(mics_piano.sound_around(), floor_m=-0.6)
    path = fields.write(tmp_path, deep)
    assert make.main([str(tmp_path), *inputs(folder), "--fields", str(path)]) == 1
    assert "floor" in capsys.readouterr().err
    assert not list(tmp_path.glob("*microphones-open*"))


def test_shapes_that_cannot_be_a_bodys(tmp_path):
    """Four outlines that this board cannot have, one loss too few, modes out of order, a mode that
    does not swing, and a number that is none: read() names the file and the fault."""
    board = mics_piano.board()
    nan = board.strings.copy()
    nan[3, 7] = np.nan
    slow = board.decay_per_s.copy()
    slow[0] = 7.0 * board.freq_hz[0]
    line = mics_piano.OUTLINE
    faults = {
        "not the one around": {"outline_m": 0.9 * line},
        "counterclockwise": {"outline_m": line[::-1]},
        "three corners": {"outline_m": line[:2]},
        "bass side": {"outline_m": np.array([(0.0, 0.3), (0.45, 0.0), (0.9, 0.3), (0.45, 0.6)])},
        "one loss for each": {"decay_per_s": board.decay_per_s[:-1]},
        "do not ascend": {"freq_hz": board.freq_hz[::-1].copy()},
        "does not swing": {"decay_per_s": slow},
        "not finite": {"strings": nan},
        "two directions": {"strings": board.strings[:-1]},
        "along itself": {"along": board.strings[:47]},
    }
    for number, (sentence, fault) in enumerate(faults.items()):
        path = tmp_path / f"{number}.bdsmt"
        shapes.write(path, dataclasses.replace(board, **fault))
        with pytest.raises(MicsError, match=sentence) as e:
            shapes.read(path)
        assert str(path) in str(e.value)


def test_fields_that_cannot_be_a_sound(tmp_path):
    """A lid that nobody knows, frequencies out of order, another speed of sound at one of them, a
    source nowhere, a loss that is no number, and bytes that are fewer than the counts say."""
    around = mics_piano.sound_around()
    s, nan = around.solutions, float("nan")
    nowhere = dataclasses.replace(s[1], source=np.where(s[1].source == s[1].source[0], nan, 1.0))
    faults = {
        "closed": {"lid": "closed"},
        "do not ascend": {"solutions": [s[1], s[0], *s[2:]]},
        "another speed": {"solutions": [dataclasses.replace(s[0], wave_per_m=1.0), *s[1:]]},
        "6.25 Hz a number": {"solutions": [dataclasses.replace(s[0], loss_per_m=nan), *s[1:]]},
        "12.5 Hz a number": {"solutions": [s[0], nowhere, *s[2:]]},
    }
    for sentence, fault in faults.items():
        path = fields.write(tmp_path, dataclasses.replace(around, **fault))
        with pytest.raises(MicsError, match=sentence):
            fields.read(path)
    path = fields.write(tmp_path, around)
    table = mode_table.read(path)
    table.arrays["field.strength"] = table.arrays["field.strength"][:-8]
    mode_table.write(path, table)
    with pytest.raises(MicsError, match="its counts ask for"):
        fields.read(path)


def test_the_description_beside_a_file(made):
    """The JSON file says of every array what it is, in a unit; no two files share a recipe."""
    folder, _ = made
    recipes = set()
    for path in sorted(folder.glob("board-live-microphones*.json")):
        about = json.loads(path.read_text())
        assert all(d["unit"] and d["meaning"] for d in about["arrays"].values())
        recipes.add(about["recipe_sha256"])
    assert len(recipes) == 3
