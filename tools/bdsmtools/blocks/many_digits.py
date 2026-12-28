# -- Blocks / Many digits: the balance of energy of one mode, with 60 digits -----------------------
# OBJECT:    the proof that one mode, with its numbers as they are played, cannot give more energy
#            than it got.
# INVARIANT: nothing of a mode is taken from double precision but the engine's coefficients and the
#            numbers of the table, both of which are played as they are; everything worked out from
#            them has 60 digits.
# ENFORCED:  test: tests/python/test_blocks.py (the system against courses.py's; a mode whose
#            resistance is taken away fails).
# SEE:       courses.py (`BlockSystem`, the same system in double, and what its state means);
#            proof.py (which asks for every mode of a table).
r"""One mode, from block to block, in decimal arithmetic.

What is missing in a mode's balance of energy can be a billionth of a billionth of what is stored:
double precision loses it in rounding. So the system of courses.py's `BlockSystem`, with the state
x = (xi, J, X, phi, sigma) and the forces e of a block,

    x+ = A x + B e,        mean speeds = C x + D e,

is worked out here once more with Python's decimal numbers and plain lists. The mode's own numbers,
the references and the lags inside the block come from the engine's coefficients; the patterns, the
mode's two rows of numbers and its resistance from the table, digit by digit as they are stored.

What is proved
--------------
There is a matrix P with

    x' P x  +  (work of the forces in the block)  -  x+' P x+   >=  0        for every x and e,

and P has no negative eigenvalue. x' P x is then a stored energy: it falls by at least what was not
brought, and over any number of blocks no more comes out than went in.

`storage` finds P as the solution of a Riccati equation, by doubling. It is the least of all that
would do, the energy that can still be got out of the state. Both statements are about quadratic
forms, 38 x 38 and 6 x 6. They are looked at by their pivots, with TRIFLE added to their diagonals
after these have been brought to 1: all pivots positive means that no eigenvalue lies below -TRIFLE.
A trifle is needed because P is the extreme one: 6 of the 38 pivots are 0 by the way it is made, and
come out as some 1e-40 of either sign.
"""

from __future__ import annotations

import decimal
from collections.abc import Iterable, Sequence
from contextlib import AbstractContextManager
from decimal import Decimal as Num

import numpy as np

Matrix = list[list[Num]]

DIGITS = 60
SMALL = Num("1e-65")  # where the series of cosine and pi end
TRIFLE = Num("1e-25")
ONE_HALF = Num("0.5")


def many_digits() -> AbstractContextManager[decimal.Context]:
    """Inside of it decimal numbers are worked out with DIGITS digits."""
    return decimal.localcontext(prec=DIGITS)


# ==================================================================================================
# Matrices as lists of rows
# ==================================================================================================


def exact(rows: Iterable[Iterable[float]]) -> Matrix:
    """A matrix of doubles, digit by digit."""
    return [[Num(float(x)) for x in row] for row in rows]


def times(a: Matrix, b: Matrix) -> Matrix:
    """a b."""
    columns = list(zip(*b, strict=True))
    return [[sum(map(Num.__mul__, row, column), Num(0)) for column in columns] for row in a]


def turned(a: Matrix) -> Matrix:
    """a'."""
    return [list(row) for row in zip(*a, strict=True)]


def plus(a: Matrix, b: Matrix, scale: int | Num = 1) -> Matrix:
    """a + scale b."""
    s = Num(scale)
    return [[x + s * y for x, y in zip(p, q, strict=True)] for p, q in zip(a, b, strict=True)]


def identity(n: int) -> Matrix:
    """The n x n matrix 1."""
    return [[Num(int(i == j)) for j in range(n)] for i in range(n)]


def solved(a: Matrix, b: Matrix) -> Matrix:
    """a^-1 b, by elimination with pivots."""
    n = len(a)
    m = [list(p) + list(q) for p, q in zip(a, b, strict=True)]
    for i in range(n):
        p = max(range(i, n), key=lambda r: abs(m[r][i]))
        m[i], m[p] = m[p], m[i]
        pivot = m[i][i]
        m[i] = [x / pivot for x in m[i]]
        for r in range(n):
            g = m[r][i]
            if r != i and g != 0:
                m[r] = [x - g * y for x, y in zip(m[r], m[i], strict=True)]
    return [row[n:] for row in m]


def least_pivot(a: Matrix) -> Num:
    """The least pivot of the symmetric matrix a, its diagonal brought to 1 and TRIFLE added. The
    first one that is not positive ends the search."""
    n = len(a)
    size = [abs(a[i][i]).sqrt() for i in range(n)]
    m = [
        [a[i][j] / (size[i] * size[j]) + (TRIFLE if i == j else 0) for j in range(n)]
        for i in range(n)
    ]
    least = Num(1)
    for i in range(n):
        pivot = m[i][i]
        least = min(least, pivot)
        if pivot <= 0:
            return pivot
        for r in range(i + 1, n):
            g = m[r][i] / pivot
            for c in range(i, n):
                m[r][c] -= g * m[i][c]
    return least


# ==================================================================================================
# The bump
# ==================================================================================================


def cosine(x: Num) -> Num:
    """cos(x), by its series."""
    total, term, k = Num(0), Num(1), 0
    while abs(term) > SMALL:
        total += term
        k += 2
        term *= -x * x / (k * (k - 1))
    return total


def _arctan_of_one_over(n: int) -> Num:
    """arctan(1 / n), by its series."""
    total, term, k = Num(0), Num(1) / n, 0
    while abs(term) > SMALL:
        total += term / (2 * k + 1) * (-1) ** k
        term /= n * n
        k += 1
    return total


with many_digits():
    PI = 16 * _arctan_of_one_over(5) - 4 * _arctan_of_one_over(239)  # Machin


def bump(samples: int) -> list[Num]:
    """courses.py's BUMP."""
    return [(1 - cosine(2 * PI * j / samples)) / samples for j in range(samples + 1)]


# ==================================================================================================
# The system
# ==================================================================================================


def system(
    step: Sequence[float],
    time_in: np.ndarray,
    time_out: np.ndarray,
    into: np.ndarray,
    out: np.ndarray,
    resistance: float,
    rate_hz: float,
) -> tuple[Matrix, Matrix, Matrix, Matrix, Num]:
    """A, B, C, D of the overview for one mode of 1 kg, and T.

    step: the engine's c_q, delta, y0, mass and stiffness. time_in (K, t) and time_out (K + 2, t):
    the narrow band's patterns; into, out (2, t): the mode's numbers; all as they are stored.
    resistance: the mode's, in units of T. To be called inside `many_digits`."""
    K = len(time_in)
    T = Num(1) / Num(float(rate_hz))
    h = T / 2
    c_q, delta, y0, mass, stiffness = (Num(float(x)) for x in step)
    turn = (stiffness / mass).sqrt()
    gain = y0 * mass
    # 1. The engine's step, K of them, and the states of a steady and of a swinging force.
    vq, vv = -c_q, 1 - c_q * h - delta
    one = [[1 + h * vq, h * (1 + vv) * turn], [vq / turn, vv]]
    b = [[h * gain * turn], [gain]]
    x_rest = solved(plus(identity(2), one, -1), b)
    x_swing = solved(plus(identity(2), one), b)
    x, block, speeds = b, identity(2), []
    for _ in range(K):
        speeds.append(x[1][0])
        x, block = times(one, x), times(one, block)
    r = Num(float(resistance)) * T
    swing = -x_swing[1][0] - 2 * K * r
    rest = x_rest[0][0] / turn + K * T * r
    # 2. The courses as the patterns have them, and the speeds from the block's own forces.
    sign = [Num((-1) ** k) for k in range(K + 1)]
    B = times(exact(into), turned(exact(time_in)))
    says = times(exact(time_out), turned(exact(out)))
    edges, place = says[: K + 1], [K * T * v for v in says[K + 1]]
    near = [
        [speeds[j - 1 - n] + 2 * r * sign[j - 1 - n] if n < j else Num(0) for n in range(K)]
        for j in range(K + 1)
    ]

    def through(row: list[Num], m: Matrix) -> list[Num]:
        return times([row], m)[0]

    # 3. The jump J and the gap X at the next block's start.
    way = [h if j in (0, K) else T for j in range(K + 1)]
    J_xi = [p - q for p, q in zip(through(edges[0], block), edges[K], strict=True)]
    J_g = [
        p + swing * s / K - q for p, s, q in zip(through(edges[0], B), sign, near[K], strict=False)
    ]
    of_way, of_place = through(way, edges), through(place, block)
    X_xi = [p - q - w + h * j for p, q, w, j in zip(of_place, place, of_way, J_xi, strict=True)]
    of_way, of_place = through(way, near), through(place, B)
    X_g = [p + rest / K - w + h * j for p, w, j in zip(of_place, of_way, J_g, strict=True)]

    # 4. From block to block. The modes see e less the references.
    def less(row: list[Num]) -> list[Num]:
        return [-sum(row, Num(0)), -sum(map(Num.__mul__, row, sign), Num(0))]

    none = [Num(0), Num(0)]
    pushes = [B[0], B[1], J_g, X_g]
    states = [block[0] + none, block[1] + none, J_xi + none, X_xi + none]
    a = [p + less(q) for p, q in zip(states, pushes, strict=True)] + [none * 3, none * 3]
    b = [*pushes, [Num(1) / K] * K, [s / K for s in sign[:K]]]

    # 5. The mean speeds.
    def mean(m: Matrix) -> Matrix:
        return [[(p + q) * ONE_HALF for p, q in zip(m[k], m[k + 1], strict=True)] for k in range(K)]

    d, B_ = mean(near), bump(K)
    c = []
    for k, (seen, own) in enumerate(zip(mean(edges), d, strict=True)):
        back = (B_[k] + B_[k + 1]) * ONE_HALF / T
        c.append([*seen, -ONE_HALF if k == 0 else Num(0), back, *less(own)])
    return a, b, c, d, T


# ==================================================================================================
# The proof
# ==================================================================================================


def storage(a: Matrix, b: Matrix, c: Matrix, d: Matrix, T: Num, doublings: int = 100) -> Matrix:
    """P of the overview. The work of the forces in a block is T e' (mean speeds)."""
    n, K = len(a), len(d)
    L = [[ONE_HALF * v for v in row] for row in c]
    R = [[ONE_HALF * (d[i][j] + d[j][i]) for j in range(K)] for i in range(K)]
    RL, RB = solved(R, L), solved(R, turned(b))
    A = plus(a, times(b, RL), -1)
    X = [[-v for v in row] for row in times(turned(L), RL)]
    G = times(b, RB)
    for _ in range(doublings):
        W = solved(plus(identity(n), times(G, X)), identity(n))
        AW = times(A, W)
        G, X, A = (
            plus(G, times(times(AW, G), turned(A))),
            plus(X, times(times(turned(A), X), times(W, A))),
            times(AW, A),
        )
    return [[-T * (X[i][j] + X[j][i]) / 2 for j in range(n)] for i in range(n)]


def balance(
    step: Sequence[float],
    time_in: np.ndarray,
    time_out: np.ndarray,
    into: np.ndarray,
    out: np.ndarray,
    resistance: float,
    rate_hz: float,
) -> tuple[Num, Num]:
    """The least pivots of the two forms of the overview, for a mode as in `system`: both positive,
    and it cannot give more than it got."""
    with many_digits():
        a, b, c, d, T = system(step, time_in, time_out, into, out, resistance, rate_hz)
        P = storage(a, b, c, d, T)
        PA, PB = times(P, a), times(P, b)
        half = T / 2
        # The form in (x, e): x'Px + T e'(C x + D e) - x+'P x+.
        of_x = plus(P, times(turned(a), PA), -1)
        mixed = plus([[half * v for v in row] for row in turned(c)], times(turned(a), PB), -1)
        of_e = plus(d, turned(d))
        of_e = plus([[half * v for v in row] for row in of_e], times(turned(b), PB), -1)
        whole = [p + q for p, q in zip(of_x, mixed, strict=True)]
        whole += [p + q for p, q in zip(turned(mixed), of_e, strict=True)]
        return least_pivot(whole), least_pivot(P)
