# -- Blocks / Closing: the loop between the strings and the board, closed for 32 samples at once ---
# OBJECT:    how the strings answer a move of their ends inside a block; the constant table with
#            which the loop between them and the points is closed; and how large the points'
#            resistance must be, so that rounding this table cannot make energy.
# INVARIANT: the bound holds for every sequence of forces, and also if the table changes from one
#            block to the next, as long as the resistance covers each of them.
# ENFORCED:  test: tests/python/test_blocks.py (the table against the loop solved sample by sample;
#            the bound against the errors of random tables; the strings' answers against their own
#            equations); proof.py asks again, from the finished file.
# SEE:       courses.py (references, anchors, resistances); design.py (`finish`);
#            core/include/bdsm/resonators/block_tables.hpp (a string over a block);
#            junctions/substep.hpp (small steps inside a sample).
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
plays it by its spectra, most of them in single precision. The file has no such table.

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
resistance at the points takes, and one constant share covers it at all frequencies. With

    N    the error, as speeds at the edges of the block's samples, each point's force and speed
         measured so that its own mean speed in the sample of a force is 1,
    r    the resistance at the points in the same measure (`Spec.resistance`),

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
The table is played as 33 spectra, from 0 to half the sample rate. With all of them in single,
nearly everything that it asks for comes from 21 to 22.5 kHz, where the strings' ends and the
board's spring swing against each other and the loop turns a few points' errors up. The Steinway B's
first board asked for 5e-5 with a piano's strings and for 1.2e-4 with strings twice as strong, and a
dozen roundings of tables that differ by a millionth for anything from 4.4e-5 to 9.4e-5.

So the core keeps the spectra from FLOAT_BINS on, those above 18.75 kHz at 48 kHz, in double. What
is left asks for 1.2e-5 with a piano's strings, for 1.1e-5 with strings twice as strong and for
1.3e-5 with strings half as strong; the glued plate asks for less (27 December 2026). A table has at
least LEAST_SHARE, four times that. So dampers, and another tuning, need no other table, and the
core need not ask while it plays. Rounding is chance all the same: `needed` takes the largest of
`ROUNDINGS`, and a table that asks for much is given half as much again (`SPARE`).

The resistance itself costs little. The median error of the decay times below 8 kHz is 0.10 percent
with a share of 1e-4 and 0.18 percent with 2e-4.
"""

from __future__ import annotations

import math
from collections.abc import Iterator
from pathlib import Path
from typing import Any

import numpy as np
import scipy.sparse.linalg

from bdsmtools.blocks.courses import BUMP, HELD, MEAN, STEADY, K
from bdsmtools.blocks.design import BlockBoard, Draft, groups_of_rows
from bdsmtools.blocks.stepped import steps
from bdsmtools.fem.live_board import AXES, LOWEST_NOTE

SPARE = 1.5  # by how much the points' resistance exceeds what free strings ask for
ROUNDINGS = 5  # how many ways to round the closed loop are looked at
LEAST_SHARE = 5e-5  # no table has less at the points
FLOAT_BINS = 25  # the spectra 0 .. 24 are kept in single (closed_loop.hpp, kFloatBins)
# The partial that the core adds to every string, so that its touches give enough (ADR-0016): never
# higher than this part of the sample rate, and 60 dB down in 2 ms (kAddedMaxShare, kAddedDecay).
ADDED_AT = 0.42
ADDED_DECAY_PER_S = math.log(1000.0) / 0.002

# ==================================================================================================
# The strings
# ==================================================================================================


def _walk(string: dict[str, Any], rate_hz: float, small_steps: int) -> np.ndarray:
    """z of one free string (`answers_of_strings`), from its row of the piano's string table.

    The end's speed changes by 1 m/s in the first sample, half of it before the small steps and half
    after them (substep.hpp), and then stays. The force on the end in a sample is what its bare
    inertia, the string's tension over its length and the partials' change of momentum ask for."""
    kept, T = string["modes_kept"], 1.0 / rate_hz
    n = slice(0, kept + 1)
    freq, decay, mass = string["freq_hz"][n], string["decay_per_s"][n], string["mass_kg"][n]
    # The last one is the partial that the core adds to every string (string_added_pole).
    freq = np.where(np.arange(len(freq)) < kept, freq, np.minimum(freq, ADDED_AT * rate_hz))
    decay = np.where(np.arange(len(freq)) < kept, decay, ADDED_DECAY_PER_S)
    s = steps(freq, decay, mass, rate_hz * small_steps, np.zeros(len(freq), dtype=bool))
    # The end's inertia, partial by partial, at its level for the bridge's rate (bridge_end_level).
    x = math.pi * np.minimum(freq * T, 0.3628)
    end = string["boundary_kg"][n] * x / np.sin(x)
    bare = string["boundary_mass_kg"] - (end**2 / mass).sum()
    q, v, h = np.zeros(len(freq)), np.zeros(len(freq)), 0.5 * T / small_steps
    place, speed, out = 0.0, 0.0, np.empty(K)
    for m in range(K):
        d = 1.0 if m == 0 else 0.0
        v -= 0.5 * d * end / mass
        before = v
        for _ in range(small_steps):
            after = v - s.c_q * (q + h * v) - s.delta * v
            q, v = q + h * (v + after), after
        mean = speed + 0.5 * d
        out[m] = bare * d / T + string["boundary_stiffness_n_m"] * (place + 0.5 * T * mean)
        out[m] += end @ (v - before) / T
        v = v - 0.5 * d * end / mass
        place, speed = place + T * mean, speed + d
    return out


def piano_of(scene: Path | None, rate_hz: float) -> Any:
    """The piano (a `bdsmcore.PianoSpec`) of this scene file; the engine's default one for None."""
    import bdsmcore

    if scene is None:
        return bdsmcore.default_piano_spec(rate_hz)
    from bdsmtools.render.piano import build_piano_spec
    from bdsmtools.render.scene import load_scene

    return build_piano_spec(load_scene(scene)["assembly"], round(rate_hz))


def answers_of_strings(
    piano: Any, note: np.ndarray, unison: np.ndarray, rate_hz: float
) -> np.ndarray:
    """(rows, K) z: by how much less each row's string pulls, l samples after the row's speed has
    changed by 1 m/s [N s/m]. The strings are the free ones of a piano (`bdsmcore.PianoSpec`) with
    these keys and numbers within their keys; all of them up and down first and then across.

    Raises ValueError if the piano has more or fewer strings on one of these keys."""
    import bdsmcore

    for n, count in zip(*np.unique(note, return_counts=True), strict=True):
        there = piano.keys[int(n) - LOWEST_NOTE].key.unison
        if there != count:
            raise ValueError(f"note {n} has {count} strings in the table, {there} in the piano")
    out = []
    for axis in range(AXES):
        for n, u in zip(note.tolist(), unison.tolist(), strict=True):
            string = bdsmcore.piano_string(piano, n, u, axis)
            # The piano's own number of small steps: 0 for a key without them.
            out.append(_walk(string, rate_hz, max(1, piano.keys[n - LOWEST_NOTE].key.substeps)))
    return np.array(out)


# ==================================================================================================
# The loop
# ==================================================================================================


def through_own_springs(board: BlockBoard, note: np.ndarray, z: np.ndarray) -> np.ndarray:
    """(K, P, P) s: the strings' answers as the points feel them, S' z' S with z' = (1 + z * y)^-1
    * z behind the strings' own springs. note: the key of every string."""
    S, own, lags = board.row_weight, board.spring_own, board.spring.lags
    s = np.zeros((K, S.shape[1], S.shape[1]))
    for rows in groups_of_rows(note):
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
    return 0.5 * (G + G.transpose(0, 2, 1)), u


# ==================================================================================================
# What rounding it asks for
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


def error_norm(h: np.ndarray, error: np.ndarray, u: np.ndarray) -> float:
    """|N| of the overview for the error of the table, (2 K, P, P) as the transform of 64 samples
    gives it back; u = h * s. By Lanczos' method, to a percent."""
    points = h.shape[1]
    size = 1.0 / np.sqrt(0.5 * np.diag(h[0]))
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


def rounding_errors(G: np.ndarray) -> Iterator[np.ndarray]:
    """(2 K, P, P) what is wrong with the table when its first FLOAT_BINS spectra are kept in single
    precision: as they are, and then, as other samples of the same chance, moved by about a
    millionth."""
    F = np.fft.rfft(G, 2 * K, axis=0)
    F, wrong = F[:FLOAT_BINS], np.zeros_like(F)
    rng = np.random.default_rng(1)  # so that two runs say the same
    for i in range(ROUNDINGS):
        by = rng.normal(size=F.shape) if i > 0 else np.zeros(F.shape)
        exact = F * (1.0 + 1e-6 * (by + by.transpose(0, 2, 1)))  # as symmetric as the table
        wrong[:FLOAT_BINS] = exact.astype(np.complex64).astype(complex) - exact
        yield np.fft.irfft(wrong, 2 * K, axis=0)


def needed(board: BlockBoard, note: np.ndarray, z: np.ndarray) -> float:
    """The least share of resistance at the points that covers the rounding of the closed loop with
    strings that answer by z (`answers_of_strings`), for the worst of its roundings."""
    G, u = closed_loop(board.lags, through_own_springs(board, note, z))
    return COVER * max(error_norm(board.lags, error, u) for error in rounding_errors(G))


def finished(draft: Draft, note: np.ndarray, z: np.ndarray, share: float | None) -> BlockBoard:
    """The draft with this share of resistance at the points; for None with LEAST_SHARE, or with
    SPARE times what the strings' answers z ask for if that is more, two digits of it, rounded up.

    Raises ValueError if a share that is given is less than what they ask for."""
    given, share = share, LEAST_SHARE if share is None else share
    board = draft.finish(share)
    asked = needed(board, note, z)
    if given is None:
        # What is asked for hardly depends on what is there; once more makes sure of it.
        for _ in range(2):
            wanted = max(LEAST_SHARE, SPARE * asked)
            unit = 10.0 ** (math.floor(math.log10(wanted)) - 1)
            wanted = math.ceil(wanted / unit * (1.0 - 1e-9)) * unit
            if math.isclose(wanted, share):
                break
            share, board = wanted, draft.finish(wanted)
            asked = needed(board, note, z)
    draft.said["loop_asks"] = asked
    if not asked <= share:
        raise ValueError(
            f"the closed loop's rounding asks for {asked:.1e} of resistance at the points; "
            f"there is {share:.1e}"
        )
    draft.said["share"] = share
    return board
