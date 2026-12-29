# -- Tests / A made-up board: a full soundboard's table that takes no time to compute --------------
# OBJECT:    one made-up board as bdsmtools.fem.board_table would write it: the strings of a piano
#            on two straight bridges, and modes that move the bridges in waves as long as a real
#            one's.
# INVARIANT: the same table every time (a fixed seed); its static compliance is at least what its
#            modes hold of it.
# ENFORCED:  convention; its users would fail.
# SEE:       test_live_board.py and test_live_board_check.py (which use it); ADR-0012 2 (the lengths
#            of the waves on a real bridge).
"""A full board for the live board's tests.

The piano's 236 strings, a mode every 19 Hz up to 17 kHz, and as the modes' motion along each bridge
two waves of random strength and phase, 46 cm long at 1 kHz and 11 cm at 10 kHz. A real board's
table takes minutes to compute, this one a tenth of a second.

If it is asked for, the board has the strings' third direction, too: along them the bridges move
half as much as up and down.
"""

from __future__ import annotations

import math
from collections.abc import Iterable

import numpy as np

from bdsmtools.fem import board_standin as bs
from bdsmtools.fem.mode_table import ModeTable


def wave_length_m(freq_hz: np.ndarray) -> np.ndarray:
    """How long the bridge's waves are (ADR-0012 2's table, as a power law)."""
    return 0.106 * (freq_hz / 10000.0) ** -0.64


def made_up_board(
    to_hz: float = 17000.0,
    every_hz: float = 19.0,
    notes: Iterable[int] = range(21, 109),
    along: bool = False,
) -> ModeTable:
    """The table (overview), or one like it: with modes up to another frequency, farther apart,
    with the strings of these keys only, or with the direction along the strings, which changes none
    of the other numbers."""
    rng = np.random.default_rng(20261223)
    unisons = bs.default_unisons()
    note = np.repeat(np.arange(21, 109), unisons)
    unison = np.concatenate([np.arange(u) for u in unisons])
    bridge = (note >= 43).astype(np.uint8)
    # A key every 14 mm, its strings 4 mm apart; each bridge begins at its own first string.
    place = 0.014 * (note - 21) + 0.004 * (unison - 0.5 * (unisons[note - 21] - 1))
    arc = np.where(bridge == 0, place - place[0], place - place[bridge == 1].min())

    freq = np.arange(40.0, to_hz, every_hz)
    freq = np.sort(freq + rng.uniform(-8.0, 8.0, len(freq)))
    omega = 2.0 * math.pi * freq
    k = 2.0 * math.pi / wave_length_m(freq)

    def moves(rng: np.random.Generator, size: float) -> np.ndarray:
        """The strings' ends in one direction, (strings, modes)."""
        out = np.zeros((len(note), len(freq)))
        for b in range(2):
            here = bridge == b
            for _ in range(2):
                strong = rng.normal(0.0, size, len(freq))
                phase = rng.uniform(0.0, 2.0 * math.pi, len(freq))
                turn = rng.uniform(0.6, 1.0, len(freq))  # waves that run at an angle look longer
                out[here] += strong * np.cos(turn * k * arc[here, None] + phase)
        return out

    # What gives way beyond the modes, too.
    weight = np.concatenate([moves(rng, 0.5), moves(rng, 0.2)])
    more = rng.normal(0.0, 1.0e-5, (len(weight), 40))
    if along:
        own = np.random.default_rng(20261229)
        weight = np.concatenate([weight, moves(own, 0.25)])
        more = np.concatenate([more, own.normal(0.0, 1.0e-5, (len(note), 40))])
    held = weight / omega
    kept = np.flatnonzero(np.isin(note, list(notes)))
    rows = np.concatenate([kept + axis * len(note) for axis in range(3 if along else 2)])
    arrays = {
        "mode.complete_to_hz": np.array([to_hz]),
        "mode.freq_hz": freq,
        "mode.decay_per_s": 0.01 * omega,
        "mode.mass_kg": np.ones(len(freq)),
        "mode.role": np.zeros(len(freq), dtype=np.uint8),
        "string.note": note[kept].astype(np.uint8),
        "string.unison": unison[kept].astype(np.uint8),
        "string.bridge": bridge[kept],
        "string.arc_m": arc[kept],
        "port.weight": weight[rows],
        "port.compliance": (held @ held.T + more @ more.T)[np.ix_(rows, rows)],
        "mic.place_m": np.array([[0.3, 0.0, 2.5], [-0.3, 0.0, 2.5]]),
        "mic.distance_m": np.array([2.52, 2.52]),
        "mic.acceleration": rng.normal(0.0, 0.05, (2, len(freq))),
        "mic.velocity": rng.normal(0.0, 0.05, (2, len(freq))) * omega,
    }
    meaning = {name: ("", "made up") for name in arrays}
    return ModeTable(arrays=arrays, meaning=meaning, recipe={"made": "up"})
