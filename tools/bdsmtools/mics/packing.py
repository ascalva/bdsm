# -- Mics / Packing: complex numbers in 8 and 16 bits, in the order in which they are multiplied ---
# OBJECT:    the two ways in which the microphones' files hold large matrices: tiles, 8 bits with a
#            step for each column; and blocks, 16 bits with a step for each eight rows.
# INVARIANT: a number that is packed and unpacked comes back within half a step, its real and its
#            imaginary part each; a step is the largest part that shares it over 127 or 32,767.
# ENFORCED:  test: tests/python/test_mics_packing.py.
# SEE:       bands.py (tiles) and air.py (blocks), which pack; make.py (the files' other arrays);
#            the engine's builder of microphones, core's output/mic_builder.hpp, which reads them.
"""How the large matrices of the microphones' files are written.

When somebody drags a microphone the engine makes its filters anew many times a second, and reads
some hundred million numbers for it. How many bytes that takes, and in which order they lie, decides
how long it does. So the files hold them as the loops of the engine want them:

    sum over the columns c of M[r, c] x[c]      for all rows r at once

A column's numbers for 16 (or 8) neighboring rows lie together: real parts first, then imaginary
parts. One number x[c] is multiplied with all of them, and the next column follows in memory.

    tiles     8 bits    [tile of 16 rows][column]{16 real, 16 imaginary}    one step for a column
    blocks    16 bits   [block of 8 rows][column]{8 real, 8 imaginary}      one step for a block

A number is its integer times the step. The step is as small as it can be: the largest part in the
column (or in the block) becomes 127 (or 32,767).

Why 8 bits are enough for the tiles. Each of these numbers is rounded by up to half a 127th of its
column's largest. But a response is the sum of thousand and more columns, whose errors have nothing
to do with each other: they add up like noise, 40 dB and more below the sum. The blocks belong to
the lower pitches, where fewer and larger numbers cancel each other, so they get 16 bits.
"""

from __future__ import annotations

import numpy as np

TILE = 16  # rows that lie together in 8 bits
BLOCK = 8  # rows that lie together in 16 bits
TILE_TOP = 127  # the largest integer of 8 bits that has its negative too
BLOCK_TOP = 32767  # and of 16 bits


def rounded_up(count: int, multiple: int) -> int:
    """The next multiple, or count itself if it is one."""
    return -(-count // multiple) * multiple


def _laid_out(matrix: np.ndarray, together: int) -> np.ndarray:
    """(rows, columns) complex -> [group of rows][column][real, imaginary][row in the group]; rows
    that are missing in the last group are zeros."""
    full = np.zeros((rounded_up(len(matrix), together), matrix.shape[1]), matrix.dtype)
    full[: len(matrix)] = matrix
    groups = full.reshape(-1, together, matrix.shape[1])
    return np.stack([groups.real, groups.imag], axis=1).transpose(0, 3, 1, 2)


def _largest_part(matrix: np.ndarray, axis: int | tuple[int, ...]) -> np.ndarray:
    """The largest real or imaginary part, without its sign; 1 where all are zero, so that a step
    is never zero."""
    top = np.maximum(np.abs(matrix.real).max(axis), np.abs(matrix.imag).max(axis))
    return np.where(top > 0.0, top, 1.0)


def tiles(matrix: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """(rows, columns) complex -> the bytes [tile][column]{16, 16}, flat, and a step per column."""
    step = _largest_part(matrix, 0).astype(float) / TILE_TOP
    numbers = np.rint(_laid_out(matrix / step, TILE)).astype(np.int8)
    return numbers.reshape(-1).view(np.uint8), step


def blocks(matrix: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """(rows, columns) complex -> the bytes of [block][column]{8, 8}, flat, and a step per block."""
    laid = _laid_out(matrix, BLOCK)
    step = _largest_part(laid, (1, 2, 3)).astype(float) / BLOCK_TOP
    numbers = np.rint(laid / step[:, None, None, None]).astype("<i2")
    return numbers.reshape(-1).view(np.uint8), step


def from_tiles(raw: np.ndarray, step: np.ndarray, rows: int) -> np.ndarray:
    """The matrix again (rows, columns), rows a multiple of 16: what the engine reads."""
    laid = raw.view(np.int8).reshape(rows // TILE, len(step), 2, TILE).astype(float)
    whole = (laid[:, :, 0] + 1j * laid[:, :, 1]).transpose(0, 2, 1).reshape(rows, len(step))
    return whole * step


def from_blocks(raw: np.ndarray, step: np.ndarray, columns: int) -> np.ndarray:
    """The matrix again, 8 rows for each step: what the engine reads."""
    laid = raw.view("<i2").reshape(len(step), columns, 2, BLOCK) * step[:, None, None, None]
    whole = laid[:, :, 0] + 1j * laid[:, :, 1]
    return whole.transpose(0, 2, 1).reshape(BLOCK * len(step), columns)
