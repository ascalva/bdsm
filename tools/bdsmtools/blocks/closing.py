# -- Blocks / Closing: the loop between the strings and the board, closed for 32 samples at once ---
# OBJECT:    the constant table with which the loop between the strings and the points is closed;
#            and how much resistance the points must meet, so that what rounding does to this table
#            cannot make energy.
# INVARIANT: the bound holds for every sequence of forces, and also if the table changes from one
#            block to the next, as long as the resistance covers each of them.
# ENFORCED:  test: tests/python/test_blocks.py (the table against the loop solved sample by sample;
#            the bound against the errors of random tables); proof.py asks it of every finished
#            file.
# SEE:       strings.py (how the strings answer); courses.py (references, anchors, resistances);
#            design.py (which resistances there are); proof.py (`share_there`);
#            core/include/bdsm/junctions/closed_loop.hpp (the core's table).
r"""The closed loop.

Inside a block the board answers the strings by a table of lags, h (design.py, `lags`), and so do
the strings answer the board: if a row's speed changes by d(m) in sample m, its string pulls less by
sum_l z(l) d(m - l). With * for such sums over the lags of a block, all as matrices over the points,

    the points move by    d = a + h * g,
    the strings pull      g = -(r + s * d),

where a is how the points would move if nothing pulled in this block, r what the strings pull if
nothing moved, and s the strings' answers as the points feel them. Put into each other,

    d = a - G * (r + s * a),        G = (1 + h * s)^-1 * h.

G is a constant table as long as the strings answer alike: one for the dampers up, one for the
dampers down, a new one for a new tuning. The core works it out from its own strings and from h, and
plays it by its spectra, all in double precision. The file has no such table.

The strings' own springs come first: a row's end also gives way through the small matrix D of its
key (design.py), so that what the points feel is z' = (1 + z * y)^-1 * z, y being D times the
spring's lags, key by key (`through_own_springs`).

What rounding does
------------------
The strings' law holds to the last digit whatever G is, for their pull is worked out from d. It is
the board's that is broken: with the forces g the points move by (1 + h * s) * dG * (1 + s * h) * g
otherwise, dG being the error of the table. That motion is not in the modes, so the anchors take it
back in the next block. And it works on g, which has neither a steady force nor a swing in it. So
the energy that it can make falls with the square of the frequency on both sides, just as what a
resistance at the points takes, and one constant covers it at all frequencies. With

    N    the error, as speeds at the edges of the block's samples, each point's force and speed
         measured so that its own mean speed in the sample of a force is 1 (`measure`),
    r    the least resistance that a motion of the points meets, in the same measure,

and summed over the frequencies theta from block to block,

    r takes          r |sqrt(1 - cos(theta) HELD) f|^2,
    N makes at most  <O f, N H f>  <=  |N| |O f| |H f|,

H being the forces less the references and O the speeds with the anchors. So r >= |N| c is enough
with the pure number

    c = max |O f| / |sqrt(1 - cos(theta) HELD) f|  times  max |H f| / |sqrt(1 - cos(theta) HELD) f|,

`COVER` below, 2.37. The norms are sums over all blocks, and none of them asks that G be the same in
the next block.

How much is enough
------------------
Little, for all of it is worked out and played in double precision. The way from h and s to G loses
nothing that matters: with the points in another order, so that every sum is rounded in another way,
the Steinway B's table differs by 4e-15 where its largest number is 1.3. But s is known to its last
digits only, and where it is off by e, the points move by h * e * h otherwise than they should,
which adds up over a block. The core's s for the Steinway B is off by 1.4e-14 where the largest
number is 19, and that alone puts 7e-14 into its table.

So `needed` works the table out again with the points in other orders and with every number of s
off, at random, by up to `LAST_DIGITS` of itself. That asks for as much as the core's own table does
or for up to five times as much; this was measured once, against a table whose s had been worked out
with 40 digits, for both grands and for strings as strong as a piano's, twice and half as strong. It
is 5.3e-11 for the Steinway B and 1.1e-10 for the concert grand, and twice as much for strings twice
as strong (28 December 2026). What the modes have for it is 2.7e-9 and 3.6e-9 at 48 kHz, 4.5e-9 and
7.7e-9 at 44.1 kHz. So the points need no resistance of their own, dampers and another tuning need
no other table, and the core need not ask while it plays.

Along the strings
-----------------
A table may have points for the motion along the strings (design.py), which the steel of all strings
holds. There h * s is not 5 but 200, and the last digits of G alone put (h * s)^2 times as much into
N: it asks for 3.5e-9 on the Steinway B, where the modes have 9e-10. So those points have a
resistance of their own. That is a hundred times what the others meet, and one number for all of
them would count the errors along the strings against the resistance across. But the measure of a
point's force is free as long as its speed is measured the other way round. So along the strings it
is chosen so that the least resistance there is what it is in the other directions.
"""

from __future__ import annotations

import math

import numpy as np
import scipy.sparse.linalg

from bdsmtools.blocks.courses import BUMP, HELD, MEAN, STEADY, K
from bdsmtools.blocks.design import BlockBoard, groups_of_rows, mirrored
from bdsmtools.blocks.points import ALONG

ORDERS = 3  # in how many other orders of the points the closed loop is worked out again
LAST_DIGITS = 2.0**-50  # by up to how much of itself each of the strings' answers is off then


# ==================================================================================================
# The loop
# ==================================================================================================


def through_own_springs(board: BlockBoard, note: np.ndarray, z: np.ndarray) -> np.ndarray:
    """(K, P, P) s: the strings' answers as the points feel them, S' z' S with z' = (1 + z * y)^-1
    * z behind the strings' own springs. note: the key of every string."""
    S, own, lags = board.row_weight, board.spring_own, board.spring.lags
    s = np.zeros((K, S.shape[1], S.shape[1]))
    for rows in groups_of_rows(note, len(S) // len(note)):
        n = len(rows)
        give = own[np.ix_(rows, rows)]
        loop = np.zeros((K, n, n))  # z * y
        for m in range(K):
            for i in range(m + 1):
                loop[m] += z[rows, i][:, None] * give * lags[m - i]
        first = np.linalg.inv(np.eye(n) + loop[0])
        felt = np.zeros((K, n, n))
        for m in range(K):
            right = np.diag(z[rows, m]) - sum(loop[m - i] @ felt[i] for i in range(m))
            felt[m] = first @ right
        reads = S[rows]
        which = np.flatnonzero(reads.any(axis=0))
        at = reads[:, which]
        s[np.ix_(range(K), which, which)] += at.T @ felt @ at
    return s


def closed_loop(h: np.ndarray, s: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """G = (1 + h * s)^-1 * h, lag by lag, and h * s."""
    n = h.shape[1]
    u = np.zeros_like(h)
    for m in range(K):
        for i in range(m + 1):
            u[m] += h[i] @ s[m - i]
    first = np.linalg.inv(np.eye(n) + u[0])
    G = np.zeros_like(h)
    for m in range(K):
        G[m] = first @ (h[m] - sum((u[m - i] @ G[i] for i in range(m)), np.zeros((n, n))))
    return mirrored(G), u


# ==================================================================================================
# What its rounding asks for
# ==================================================================================================


def _cover() -> float:
    """c of the overview."""
    # The mean speeds with which an error of the speeds at the edges is seen: now, and by what the
    # anchors take back of it in the next block.
    end, start = np.eye(K)[K - 1], np.eye(K)[0]
    now = MEAN[:, 1:].T
    later = 0.5 * np.outer(end, start) - np.outer(STEADY, MEAN @ BUMP)
    worst = np.zeros(2)
    for theta in np.concatenate([np.geomspace(1e-3, np.pi, 200), np.linspace(0.05, np.pi, 200)]):
        measure = np.eye(K) + (1.0 / np.sqrt(1.0 - np.cos(theta)) - 1.0) * HELD
        with_anchors = (now + np.exp(1j * theta) * later) @ measure
        less_references = (np.eye(K) - np.exp(-1j * theta) * HELD) @ measure
        both = [np.linalg.norm(x, 2) for x in (with_anchors, less_references)]
        worst = np.maximum(worst, both)
    return float(worst.prod())


COVER = _cover()


def measure(board: BlockBoard) -> np.ndarray:
    """(P,) the measure of each point's force in the overview, as a multiple of 1 N."""
    size = 1.0 / np.sqrt(0.5 * np.diag(board.lags[0]))
    along = board.places.direction == ALONG
    if along.any():
        resistance = board.point_resistance * np.outer(size, size)
        two, third = (
            np.linalg.eigvalsh(resistance[np.ix_(here, here)])[0] for here in (~along, along)
        )
        size[along] *= math.sqrt(two / third)
    return size


def error_norm(size: np.ndarray, error: np.ndarray, u: np.ndarray) -> float:
    """|N| of the overview for the error of the table, (2 K, P, P) as the transform of 64 samples
    gives it back. size: `measure`; u = h * s. By Lanczos' method, to a percent."""
    points = len(size)
    # Sums over lags as products of spectra. The lags of s * h are the transposes of those of h * s.
    loop, turned, wrong = (np.fft.rfft(x, 2 * K, axis=0) for x in (u, u.transpose(0, 2, 1), error))

    def times(spectrum: np.ndarray, x: np.ndarray) -> np.ndarray:
        y = np.einsum("fij,fj->fi", spectrum, np.fft.rfft(x, 2 * K, axis=0))
        return np.fft.irfft(y, 2 * K, axis=0)[:K]

    def back(spectrum: np.ndarray, x: np.ndarray) -> np.ndarray:  # runs backwards in time
        return times(spectrum.conj().transpose(0, 2, 1), x)

    def forth(x: np.ndarray) -> np.ndarray:
        f = x.reshape(K, points) * size
        y = times(wrong, f + times(turned, f))
        return (np.cumsum(y + times(loop, y), axis=0) * size).ravel()

    def home(x: np.ndarray) -> np.ndarray:
        f = np.cumsum((x.reshape(K, points) * size)[::-1], axis=0)[::-1]
        y = back(wrong, f + back(loop, f))
        return ((y + back(turned, y)) * size).ravel()

    N = scipy.sparse.linalg.LinearOperator(
        (K * points, K * points), matvec=forth, rmatvec=home, dtype=float
    )
    rng = np.random.default_rng(1)  # so that two runs say the same
    found = scipy.sparse.linalg.svds(
        N, 1, tol=1e-2, return_singular_vectors=False, v0=rng.normal(size=K * points)
    )
    return float(found[0])


def table_errors(board: BlockBoard, s: np.ndarray) -> tuple[list[np.ndarray], np.ndarray]:
    """What may be wrong with the closed loop's table, as samples of it: (2 K, P, P) by how much the
    table differs that is worked out with the points in another order and with other last digits of
    the strings' answers, and is played by its spectra; and h * s. s: `through_own_springs`."""
    h = board.lags
    G, u = closed_loop(h, s)
    rng, errors = np.random.default_rng(3), []  # so that two runs say the same
    for _ in range(ORDERS):
        order = rng.permutation(h.shape[1])
        there, back = np.ix_(range(K), order, order), np.argsort(order)
        other = s * (1.0 + rng.uniform(-LAST_DIGITS, LAST_DIGITS, s.shape))
        again = closed_loop(h[there], other[there])[0][np.ix_(range(K), back, back)]
        wrong = np.fft.irfft(np.fft.rfft(again, 2 * K, axis=0), 2 * K, axis=0)
        wrong[:K] -= G
        errors.append(wrong)
    return errors, u


def needed(board: BlockBoard, note: np.ndarray, z: np.ndarray) -> float:
    """The least resistance at the points, in the overview's measure, that covers the rounding of
    the closed loop with strings that answer by z (strings.py)."""
    errors, u = table_errors(board, through_own_springs(board, note, z))
    size = measure(board)
    # numpy's max, unlike Python's, does not pass over a number that is not one.
    return COVER * float(np.max([error_norm(size, wrong, u) for wrong in errors]))
