# -- Body / Triangle: polynomials on a triangle, and the integrals of their products ---------------
# OBJECT:    the functions of which every motion of a piano's body is made inside one triangle of
#            its mesh: polynomials of one degree, each of them 1 at a node of its own and 0 at all
#            other nodes, with the exact integrals of their products and slopes.
# INVARIANT: the nodes on an edge lie alike on all three edges and alike from both ends, so two
#            triangles that share an edge share its nodes; the integrals are exact for straight
#            triangles, to rounding.
# ENFORCED:  test: tests/python/test_body_triangle.py.
# SEE:       layers.py (what is integrated through the thickness), model.py (who puts triangles
#            together); ADR-0010 3.2 and appendix A.
"""Polynomials on a triangle.

The body of a piano is cut into triangles. Inside each of them every displacement is a polynomial of
the coordinates x and y, of degree five or six, so that a few hundred large triangles say more than
many thousands of small ones.

Coordinates
-----------
Every triangle is a stretched and turned copy of one, the *reference triangle* with the corners
(0, 0), (1, 0) and (0, 1) in the coordinates r and s. All that has to be worked out once is worked
out there. What a real triangle does to it is one constant matrix (model.py).

Shape functions
---------------
A polynomial of degree p in two variables has

    n = (p + 1)(p + 2) / 2

coefficients, 28 for p = 6. Instead of its coefficients one keeps its values at n points, the
*nodes*. Shape function N_i is the polynomial that is 1 at node i and 0 at all others, so

    f(r, s) = sum_i N_i(r, s) f_i        f_i  the value at node i.

Where the nodes lie matters. Evenly spaced ones make high polynomials swing wildly between them. The
nodes here are pushed toward the edges ("warp and blend", [1]): on every edge they are the
Gauss-Lobatto points, the best ones for a line, and inside they follow smoothly.

The N_i are never written out. They are combinations of another set, Dubiner's polynomials D_m [2],
which are orthogonal on the triangle. With the matrix V_im = D_m(node i),

    N_i(r, s) = sum_m D_m(r, s) (V^-1)_mi .

The integrals
-------------
Stiffness and mass need the integrals of products of two shape functions, or of their slopes. With
D_0 f = f, D_1 f = df/dr and D_2 f = df/ds, `integrals` holds

    S_ab[i, j] = integral over the triangle of (D_a N_i) (D_b N_j) dr ds ,      a, b = 0, 1, 2.

The Dubiner polynomials are orthonormal, so S_00 is M = (V V^T)^-1 (times a constant for the
triangle's size), without any rule for numerical integration. The slope of a polynomial of degree p
is one of degree p - 1, so it is given by its values at the same nodes: df/dr has the values R f
there, with a matrix R of n x n. Then S_ab = R_a^T M R_b, and all nine are exact.

[1] T. Warburton, "An explicit construction of interpolation nodes on the simplex", Journal of
    Engineering Mathematics 56 (2006), 247-262; J. S. Hesthaven, T. Warburton, Nodal Discontinuous
    Galerkin Methods (2008), chapter 6.
[2] M. Dubiner, "Spectral methods on triangles and other domains", Journal of Scientific Computing 6
    (1991), 345-390.
"""

from __future__ import annotations

import math

import numpy as np

# How far the inner nodes are pushed, for degrees 0, 1, 2, ...: Warburton's numbers, found by making
# the polynomials between the nodes swing as little as possible. 5/3 is good for higher degrees.
_BLEND = (0.0, 0.0, 0.0, 1.4152, 0.1001, 0.2751, 0.9800, 1.0999, 1.2832, 1.3648, 1.4773, 1.4959)
_BLEND_ABOVE = 5.0 / 3.0
_ON_EDGE = 1.0e-9  # a barycentric coordinate below this is zero: the node lies on that edge


# ==================================================================================================
# Polynomials on a line
# ==================================================================================================


def jacobi(x: np.ndarray, a: float, b: float, degree: int) -> np.ndarray:
    """The Jacobi polynomial of a degree at x in [-1, 1]. Those of different degrees are orthogonal
    with the weight (1 - x)^a (1 + x)^b, and each has the norm 1. For a = b = 0 they are Legendre's.

    By their recurrence: x P_n = c_n P_(n-1) + m_n P_n + c_(n+1) P_(n+1)."""
    x = np.asarray(x, float)
    # The norm of 1 with that weight, squared.
    of_one = 2.0 ** (a + b + 1) / (a + b + 1) * math.gamma(a + 1) * math.gamma(b + 1)
    of_one /= math.gamma(a + b + 1)
    before = np.full_like(x, 1.0 / math.sqrt(of_one))
    if degree == 0:
        return before
    of_first = (a + 1) * (b + 1) / (a + b + 3) * of_one
    now = ((a + b + 2) * x / 2 + (a - b) / 2) / math.sqrt(of_first)
    c = 2 / (2 + a + b) * math.sqrt((a + 1) * (b + 1) / (a + b + 3))
    for n in range(1, degree):
        h = 2 * n + a + b
        inside = (n + 1) * (n + 1 + a + b) * (n + 1 + a) * (n + 1 + b) / (h + 1) / (h + 3)
        c_next = 2 / (h + 2) * math.sqrt(inside)
        middle = -(a * a - b * b) / h / (h + 2)
        before, now = now, (-c * before + (x - middle) * now) / c_next
        c = c_next
    return now


def jacobi_slope(x: np.ndarray, a: float, b: float, degree: int) -> np.ndarray:
    """The derivative of jacobi(): a Jacobi polynomial too, one degree lower, for a + 1, b + 1."""
    if degree == 0:
        return np.zeros_like(np.asarray(x, float))
    return math.sqrt(degree * (degree + a + b + 1)) * jacobi(x, a + 1, b + 1, degree - 1)


def gauss_lobatto(intervals: int) -> np.ndarray:
    """The intervals + 1 Gauss-Lobatto points on [-1, 1]: both ends, and between them the zeros of
    the Jacobi polynomial for a = b = 1, which are the eigenvalues of its recurrence."""
    if intervals == 1:
        return np.array([-1.0, 1.0])
    k = np.arange(1, intervals - 1)
    beside = np.sqrt(k * (k + 2) / ((2 * k + 1) * (2 * k + 3)))
    between = np.linalg.eigvalsh(np.diag(beside, 1) + np.diag(beside, -1)) if len(k) else [0.0]
    return np.concatenate([[-1.0], between, [1.0]])


# ==================================================================================================
# The nodes
# ==================================================================================================


def _push(degree: int, x: np.ndarray) -> np.ndarray:
    """How far evenly spaced points on an edge have to move to become the Gauss-Lobatto points, as a
    polynomial over the edge's coordinate x in [-1, 1], divided by 1 - x^2. (It is zero at both
    ends, so the quotient is smooth; at the ends themselves it is not needed and set to zero.)"""
    even = np.linspace(-1.0, 1.0, degree + 1)
    v = np.stack([jacobi(even, 0, 0, n) for n in range(degree + 1)], axis=1)
    at_x = np.stack([jacobi(x, 0, 0, n) for n in range(degree + 1)], axis=0)
    move = np.linalg.solve(v.T, at_x).T @ (gauss_lobatto(degree) - even)
    inside = np.abs(x) < 1.0 - 1.0e-10
    return np.where(inside, move / np.where(inside, 1.0 - x**2, 1.0), 0.0)


def _pushed_grid(degree: int) -> np.ndarray:
    """The nodes in no particular order, as barycentric coordinates: (nodes, 3), one column for each
    corner, the nearness to it, with the sum 1.

    An even grid over an equilateral triangle, on which each edge in turn pushes all nodes along
    itself, as much as it pushes its own, less and less away from it."""
    last = degree + 1
    near = np.array([(n, m) for n in range(last) for m in range(last - n)], float) / degree
    l1, l3 = near.T
    l2 = 1.0 - l1 - l3
    x, y = l3 - l2, (2.0 * l1 - l2 - l3) / math.sqrt(3.0)
    blend = _BLEND[degree] if degree < len(_BLEND) else _BLEND_ABOVE
    third = 2.0 * math.pi / 3.0
    for turn, (away, one, other) in enumerate(((l1, l2, l3), (l2, l3, l1), (l3, l1, l2))):
        step = 4.0 * one * other * _push(degree, other - one) * (1.0 + (blend * away) ** 2)
        x, y = x + math.cos(turn * third) * step, y + math.sin(turn * third) * step
    # Back from the equilateral triangle with the corners (-1, -1/sqrt 3), (1, -1/sqrt 3), (0, ...).
    c = (math.sqrt(3.0) * y + 1.0) / 3.0
    a = (-3.0 * x - math.sqrt(3.0) * y + 2.0) / 6.0
    return np.stack([a, 1.0 - a - c, c], axis=1)


def nodes(degree: int) -> tuple[np.ndarray, np.ndarray]:
    """The nodes' coordinates r and s, in the order in which a mesh counts them: the corners 0, 1
    and 2; then the inner nodes of the edges 0-1, 1-2 and 2-0, degree - 1 on each, in the direction
    of its two corners; then those inside the triangle."""
    a, b, c = _pushed_grid(degree).T
    r, s = b, c
    corners = [int(np.argmin((r - x) ** 2 + (s - y) ** 2)) for x, y in ((0, 0), (1, 0), (0, 1))]
    order = list(corners)
    # An edge is where the nearness to the third corner is zero; on it the nodes are sorted by the
    # coordinate that grows from its first corner to its second.
    for far, grows in ((c, r), (a, s), (b, -s)):
        on_edge = [int(i) for i in np.flatnonzero(np.abs(far) < _ON_EDGE) if i not in corners]
        order += sorted(on_edge, key=lambda i, along=grows: along[i])
    order += [i for i in range(len(r)) if i not in set(order)]
    return r[order], s[order]


# ==================================================================================================
# The orthogonal polynomials
# ==================================================================================================


def dubiner(degree: int, r: np.ndarray, s: np.ndarray) -> tuple[np.ndarray, ...]:
    """Dubiner's polynomials up to a degree at the points (r, s) of the reference triangle, and
    their slopes along r and s: three matrices, (points, n) each. They have the norm 1 on a triangle
    of twice the size in both directions, on which they are usually written.

    That triangle is a square with one side drawn together in a point: with its coordinates r' and
    s', -1 to 1, u = 2 (1 + r') / (1 - s') - 1. Over u and s' every polynomial is a product:
    Legendre's of degree i in u, and a Jacobi polynomial of degree j in s' with a factor
    ((1 - s') / 2)^i that takes care of the point."""
    r2, s2 = 2.0 * np.asarray(r, float) - 1.0, 2.0 * np.asarray(s, float) - 1.0
    at_point = np.abs(1.0 - s2) < 1.0e-13
    u = np.where(at_point, -1.0, 2.0 * (1.0 + r2) / np.where(at_point, 1.0, 1.0 - s2) - 1.0)
    half = 0.5 * (1.0 - s2)
    value, along_r, along_s = [], [], []
    for i in range(degree + 1):
        f, f_u = jacobi(u, 0, 0, i), jacobi_slope(u, 0, 0, i)
        # half^i, and half^(i-1), which only stands beside something that is zero for i = 0.
        power, lower = half**i, half ** (i - 1) if i > 0 else np.ones_like(half)
        for j in range(degree + 1 - i):
            g, g_s = jacobi(s2, 2 * i + 1, 0, j), jacobi_slope(s2, 2 * i + 1, 0, j)
            size = 2.0 ** (i + 0.5)
            value.append(size * f * g * power)
            along_r.append(size * f_u * g * lower)
            # Along s' both factors change: u by (1 + u) / (1 - s'), and the second by its own.
            own = g_s * power - (0.5 * i * g * lower if i > 0 else 0.0)
            along_s.append(size * (f_u * 0.5 * (1.0 + u) * g * lower + f * own))
    # d/dr = 2 d/dr', because the usual triangle is twice as long.
    return np.stack(value, 1), 2.0 * np.stack(along_r, 1), 2.0 * np.stack(along_s, 1)


# ==================================================================================================
# The reference triangle
# ==================================================================================================


class ReferenceTriangle:
    """The shape functions of one degree on the reference triangle, and their integrals."""

    def __init__(self, degree: int):
        self.degree = degree  # p
        self.r, self.s = nodes(degree)  # the nodes, in nodes()'s order
        self.count = len(self.r)  # n
        v, v_r, v_s = dubiner(degree, self.r, self.s)
        self._to_dubiner = np.linalg.inv(v)
        # Orthonormal on the triangle twice as long, so on this one the integral is a quarter.
        mass = np.linalg.inv(v @ v.T) / 4.0
        slopes = (np.eye(self.count), v_r @ self._to_dubiner, v_s @ self._to_dubiner)
        # S: (3, 3, n, n).
        self.integrals = np.array([[a.T @ mass @ b for b in slopes] for a in slopes])

    def at(self, r: np.ndarray, s: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The shape functions at any points of the triangle, and their slopes along r and s:
        (points, n) each."""
        v, v_r, v_s = dubiner(self.degree, np.atleast_1d(r), np.atleast_1d(s))
        return v @ self._to_dubiner, v_r @ self._to_dubiner, v_s @ self._to_dubiner
