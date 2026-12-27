# -- Tests / The live board in the core: the engine plays what the tool wrote ----------------------
# OBJECT:    a piano with one key on a live soundboard's table (bdsmcore.FullBoard, which writes
#            that board out for every string), against what the tool itself reads in the table;
#            and the tables that the core refuses.
# INVARIANT: the reference's board comes from the table alone, by live_board_check.live_board(),
#            which the engine has no part in; its strings are the engine's, because the board is
#            what is tested here.
# ENFORCED:  test: this file.
# SEE:       bdsmtools/fem/live_board.py (the table), analysis/live_board_check.py (its reading);
#            core/include/bdsm/assemblies/live_board.hpp (the engine's); test_piano_physics.py (the
#            same question for a full board, with the strings from their physics).
"""The live board's table is written by a tool in Python and read by an engine in C++, and each has
its own code for what the numbers mean: which string stands where, how its two directions follow
each other, whose own modes are whose, how loud a mode is. The table's tests hold the tool against
the full board, and the engine's hold the engine against a board that the test makes up itself. Both
could pass while the two misunderstand each other. This test would not.

One string of a key is struck. The hammer's force is known then, and what follows is linear: the
key's strings, the board, the microphones. So the sound has an exact answer, worked out here from
the table and the strings, with the board as the time step moves it.
"""

from __future__ import annotations

import numpy as np
import pytest
from made_up_board import made_up_board

import bdsmcore
from bdsmtools.analysis import live_board_check as check
from bdsmtools.fem import live_board, mode_table
from bdsmtools.fem.mode_table import ModeTable

FS = 48000.0


@pytest.fixture(scope="module")
def live() -> ModeTable:
    """A live board's table, made by the tool from a made-up full board."""
    return live_board.make_live_table(made_up_board())


def strings_at_the_bridge(
    spec: bdsmcore.PianoSpec, note: int, struck: int, s: np.ndarray
) -> tuple[np.ndarray, np.ndarray]:
    """What the strings of a key ask of the bridge at the complex frequencies s [1/s]: one row for
    each, one column for each string's end, all vertical ones first.

    A string whose end at the bridge moves by U and which the hammer pushes with E needs there the
    force R = K U + G E (cb_string.hpp's matrices, solved for the partials n):

        K = M s^2 + T / L - sum_n s^4 b_n^2 / (m_n D_n),    G = sum_n s^2 b_n h_n / (m_n D_n) - x,
        D_n = s^2 + 2 sigma_n s + omega_n^2,

    with M the end's share of the string's mass, b_n the partial's hold on the end, h_n on the
    hammer, and x the hammer's place as a part of the length. The hammer pushes down and a little to
    the side (board_frame.hpp), and reaches partial n cos(pi f_n / fs) times too weakly, an error of
    the step that is known (test_piano_physics.py, exact_sound). Returns K, and G for E = 1 N."""
    key = spec.keys[note - 21].key
    aside = key.hammer.horizontal_fraction
    tilt = np.arctan2(aside, 1.0 - aside)
    push = (-np.cos(tilt), np.sin(tilt))
    end = np.zeros((len(s), 2 * key.unison), dtype=complex)
    blow = np.zeros_like(end)
    for axis in (0, 1):
        for u in range(key.unison):
            row = bdsmcore.piano_string(spec, note, u, axis)
            n = row["modes_kept"]
            freq, sigma, b = (row[k][:n] for k in ("freq_hz", "decay_per_s", "boundary_kg"))
            omega, z = 2.0 * np.pi * freq, s[:, None]
            by = 1.0 / (row["mass_kg"][:n] * (z**2 + 2.0 * sigma * z + omega**2))
            column = axis * key.unison + u
            end[:, column] = row["boundary_mass_kg"] * s**2 + row["boundary_stiffness_n_m"]
            end[:, column] -= s**4 * (by @ b**2)
            if u == struck:
                hammer = row["hammer"][:n] * np.cos(np.pi * freq / FS)
                through = s**2 * (by @ (b * hammer)) - key.hammer.strike_position
                blow[:, column] = push[axis] * through
    return end, blow


def sound_by_the_table(
    live: ModeTable, spec: bdsmcore.PianoSpec, note: int, struck: int, s: np.ndarray
) -> np.ndarray:
    """The pressure at each microphone for each newton of the hammer, at the complex frequencies s:
    (microphones, len(s)).

    The bridge gives way to the opposite of the strings' forces, U = -C (K U + G E), where C is the
    sum of the board's modes at the key's ends. What the modes do then, the microphones hear.

    The engine puts a mode's sound right at the mode's own frequency. It hears the acceleration as
    the difference of the velocity over a step, which is tan(w T / 2) / (w T / 2) too much for the
    mean velocity at the frequency w; so it lowers each mode by what that is at the mode's own
    (full_board.hpp). The check's own sum leaves that out, up to 1e-3 of the sound around 1 kHz and
    1e-2 around 6, which its thirds of an octave do not notice."""
    strings = len(live["string.note"])
    mine = np.flatnonzero(live["string.note"] == note)
    ends = np.concatenate([mine, strings + mine])
    board = check.live_board(live, FS)
    slices = len(live["own.freq_hz"])
    # Each key's own modes stand behind the shared ones, the silent ones for the give at rest last.
    own = np.concatenate([live["own.freq_hz"], np.zeros(check.GIVE_MODES)])
    groups = (len(board.stiffness) - len(live["mode.freq_hz"])) // (slices + check.GIVE_MODES)
    x = np.pi * np.concatenate([live["mode.freq_hz"], np.tile(own, groups)]) / FS
    level = np.where(x > 0.0, x / np.tan(np.where(x > 0.0, x, 1.0)), 0.0)

    felt = np.any(board.weight[ends] != 0.0, axis=0)  # the modes that this key moves
    w, accel, vel = board.weight[np.ix_(ends, felt)], (board.accel * level)[:, felt], board.vel
    vel = vel[:, felt]
    end, blow = strings_at_the_bridge(spec, note, struck, s)
    omega = s / 1j
    answer, over_a_step = board.answer(omega)[:, felt], 1j * board.bent(omega)
    out = np.zeros((len(accel), len(s)), dtype=complex)
    for i, z in enumerate(s):
        give = (w * answer[i]) @ w.T / z
        moved = np.linalg.solve(np.eye(len(ends)) + give * end[i], -give @ blow[i])
        speed = answer[i] * (w.T @ -(end[i] * moved + blow[i]))
        out[:, i] = (accel * over_a_step[i] + vel) @ speed
    return out


@pytest.mark.parametrize("note", [28, 60])
def test_a_key_on_a_live_board_sounds_as_its_table_says(live, note):
    """E1, one string on the bass bridge, and C4, three on the treble one of which one is struck.
    The two sounds agree within 1e-5 of themselves below 500 Hz, 2e-4 to 2 kHz and 3e-3 to 5 kHz;
    measured 4e-6, 6e-5 and 1e-3 for E1 and 1e-6, 2e-5 and 1e-4 for C4. What is left is the
    strings', which the reference does not step.

    That is close enough to see any misunderstanding that was tried. With the points of the next
    string the sound is 4% off, with the two microphones exchanged half of it; the faint ones, a
    key's own modes with the weights or the sound of another string, direction or key, are 4e-5 to
    8e-4 off below 500 Hz. Only `key.give_above` is too small on this board to be heard; that is
    test_live_board.cpp's.

    Compared at s = s0 + i omega, where the end of the render weighs e^-16 and nothing needs to have
    died away by then (test_piano_physics.py)."""
    spec = bdsmcore.default_piano_spec(FS)
    for k, key in enumerate(spec.keys):
        key.present = 21 + k == note
    spec.high_band = spec.fdn = spec.case_noise = False
    spec.set_highest_damped_note(0)
    mine = spec.keys[note - 21]
    mine.key.substeps = 1
    mine.hammer_gap_m = [0.0, 5.0e-3, 5.0e-3]  # the others hang out of the felt's reach
    board = bdsmcore.FullBoard(mode_table.to_bytes(live.arrays), FS)
    piano = bdsmcore.PianoD(spec, board)
    n, s0 = 1 << 13, 96.0
    r = piano.render(n, [(0, bytes([0x90, note, 76]))], parts=True, watch=note)
    assert 0.0 < np.max(r["compression"]) < 2.0e-3

    fades = np.exp(-s0 * np.arange(n) / FS) / FS
    f = np.fft.rfftfreq(n, 1.0 / FS)
    at = np.flatnonzero((f > 40.0) & (f < 5000.0))
    force = np.fft.rfft(r["force"] * fades)[at]
    want = sound_by_the_table(live, spec, note, 0, s0 + 2j * np.pi * f[at]) * force
    got = np.fft.rfft(r["board"] * fades, axis=1)[:, at]
    for low, high, within in ((40.0, 500.0, 1e-5), (500.0, 2000.0, 2e-4), (2000.0, 5000.0, 3e-3)):
        band = (f[at] >= low) & (f[at] < high)
        off = np.linalg.norm((got - want)[:, band], axis=1) / np.linalg.norm(want[:, band], axis=1)
        print(f"note {note}, {low:.0f} to {high:.0f} Hz: {off}")
        assert np.all(off < within), (note, low, high, off)


def test_a_live_table_that_the_core_cannot_play(live):
    """A live board's table with an array missing or out of shape is refused by that array's name, a
    sample rate below what its modes need by the rate it would take."""
    without = {k: v for k, v in live.arrays.items() if k != "band3.weight"}
    with pytest.raises(ValueError, match=r"band<b>\.weight is no live board's"):
        bdsmcore.FullBoard(mode_table.to_bytes(without), FS)
    short = {**live.arrays, "point.row_weight": live["point.row_weight"][:-1]}
    with pytest.raises(ValueError, match=r"point\.row_weight is no live board's"):
        bdsmcore.FullBoard(mode_table.to_bytes(short), FS)
    with pytest.raises(ValueError, match="need a sample rate of"):
        bdsmcore.FullBoard(mode_table.to_bytes(live.arrays), 22050.0)
    board = bdsmcore.FullBoard(mode_table.to_bytes(live.arrays), 96000.0)
    assert (board.fs, board.strings) == (96000.0, len(live["string.note"]))
