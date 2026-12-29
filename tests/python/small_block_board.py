# -- Tests / Small block board: the files that the core's tests of the full board in blocks read ---
# OBJECT:    a soundboard with four keys and eighteen modes as a table, and what bdsmtools.blocks
#            makes of it at 48 and 44.1 kHz; the same board with rows along the strings, and what
#            becomes of it at 48 kHz; run as a program it writes the five files into tests/cpp/data.
# INVARIANT: the same numbers each time, up to the rounding of the machine's own libraries.
# ENFORCED:  test: tests/python/test_blocks.py, test_the_cores_small_board (the files play what the
#            tool makes today).
# SEE:       made_up_board.py (the board that it is cut from); bdsmtools/blocks/table.py (what is in
#            the files); core/include/bdsm/tables/mode_table.hpp (their reader in the core).
"""A soundboard small enough for the repository.

The core's tests need a table to play, and that of a piano has 25 MB. These have 59 and 49 kB. The
four keys lie on the treble bridge; the lowest three have dampers, the highest has none. The four
points of each direction carry what the keys do exactly, but not how the strings of a key differ.
So it is as good as a large board where these differ little, and the tests can hold it against the
engine's own full board, made of the same whole table.

The modes lie in two bands only, for each band costs 6 kB: eleven from 40 to 850 Hz and seven from
21.0 to 21.6 kHz. Between them the board is a spring. The table for 48 kHz has three of the upper
seven: its bands end at 21.3 kHz, so that the other four are part of the spring and the microphones
hear them by the rows. The one for 44.1 kHz has none of them. The first band's narrow bands have
eight patterns in time and the last one's six, so both kinds are in it, and neither number of modes
is a multiple of the four or eight that a kernel takes at once.

Along the strings
-----------------
Two more files, of 19 and 117 kB, have the same board with the third direction, by which the strings
hold the bridge and pull when they are struck hard (bdsmtools/blocks/design.py). Its modes, keys and
strings are those of the first three, and so are the numbers for up and down and across in the whole
table. The points are others, six for each of these directions and behind them four for the third.
The upper band's modes stand still along the strings, as those of a piano's do from 9 kHz on. One of
the keys lies below B2, where each of a key's strings is there for itself in this direction, and
three lie above, where they are one.

Whoever changes the tables' format or how they are made writes the files anew:

    uv run python tests/python/small_block_board.py
"""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np
from made_up_board import made_up_board

from bdsmtools.blocks import make
from bdsmtools.blocks.design import Spec, even_bands
from bdsmtools.fem import mode_table
from bdsmtools.fem.mode_table import ModeTable

NOTES = (45, 60, 76, 93)
SPECS = {
    48000: Spec(points=(0, 0, 4, 4), bands_hz=even_bands(1800.0, 21300.0)),
    44100: Spec(points=(0, 0, 4, 4), bands_hz=even_bands(1800.0, 21600.0)),
}
ALONG_SPEC = Spec(points=(0, 0, 6, 6), along=(0, 4), bands_hz=even_bands(1800.0, 21300.0))
FOLDER = Path(__file__).parents[1] / "cpp" / "data"
WHOLE = FOLDER / "small_board.bdsmt"
BLOCKS = {rate: FOLDER / f"small_board_blocks_{rate // 1000}k.bdsmt" for rate in (48000, 44100)}
ALONG_WHOLE = FOLDER / "small_board_along.bdsmt"
ALONG_BLOCKS = FOLDER / "small_board_along_blocks_48k.bdsmt"


def small_board(along: bool = False) -> ModeTable:
    """The whole table: the made-up board with these keys, and of its modes only those above. along:
    with rows along the strings."""
    whole = made_up_board(21700.0, 80.0, NOTES, along)
    freq = whole["mode.freq_hz"]
    low, high = np.flatnonzero(freq < 880.0)[:11], np.flatnonzero(freq < 21600.0)[-7:]
    kept = np.concatenate([low, high])
    # The other modes go with all that they give, or a spring would stand for them.
    gone = np.delete(whole["port.weight"] / (2.0 * math.pi * freq), kept, axis=1)
    whole.arrays["port.compliance"] = whole["port.compliance"] - gone @ gone.T
    for name, x in whole.arrays.items():
        if name in ("port.weight", "mic.acceleration", "mic.velocity"):
            whole.arrays[name] = x[:, kept]
        elif name.startswith("mode.") and len(x) == len(freq):
            whole.arrays[name] = x[kept]
    return whole


def read(path: Path) -> ModeTable:
    """One of the files. They have no JSON files beside them: what they are stands above."""
    return ModeTable(arrays=mode_table.from_bytes(path.read_bytes()), meaning={}, recipe={})


def main() -> None:
    """Writes the five files."""
    whole, along = small_board(), small_board(along=True)
    WHOLE.write_bytes(mode_table.to_bytes(whole.arrays))
    ALONG_WHOLE.write_bytes(mode_table.to_bytes(along.arrays))
    files = [(whole, rate, SPECS[rate], path) for rate, path in BLOCKS.items()]
    for board, rate, spec, path in [*files, (along, 48000, ALONG_SPEC, ALONG_BLOCKS)]:
        made = make.make(board, float(rate), spec)
        path.write_bytes(mode_table.to_bytes(made.table.arrays))
        print(made)
        print(f"{path.name}: {path.stat().st_size} bytes")


if __name__ == "__main__":
    main()
