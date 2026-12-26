# -- Tests / Python: polynomials on a triangle -----------------------------------------------------
# OBJECT:    tests of tools/bdsmtools/body/triangle.py.
# INVARIANT: the shape functions are 1 at their own node and 0 at the others, and every polynomial
#            of their degree is a sum of them; the nodes on an edge are the same from both ends and
#            on all edges; the integrals equal the exact ones.
# ENFORCED:  runtime check (the assertions of this file); the job "python" in
#            .github/workflows/ci.yml runs them.
# SEE:       tools/bdsmtools/body/triangle.py; ADR-0010 appendix A.4.
"""What is right about a triangle's polynomials can be said without them: the integral of r^a s^b
over the reference triangle is a! b! / (a + b + 2)!. So the tests take polynomials with random
coefficients, write them as sums of powers on one side and of shape functions on the other, and
compare values, slopes and integrals.

The degrees run from 1 to 8; the boards use 5 and 6.
"""

import math

import numpy as np
import pytest

from bdsmtools.body.triangle import ReferenceTriangle, gauss_lobatto

DEGREES = range(1, 9)


class Powers:
    """A polynomial in r and s as a sum of powers, with its slopes and integrals."""

    def __init__(self, terms: dict[tuple[int, int], float]):
        self.terms = terms  # the coefficient of r^a s^b by (a, b)

    @classmethod
    def random(cls, degree: int, rng: np.random.Generator) -> "Powers":
        """One of a degree, its coefficients between -1 and 1."""
        pairs = [(a, b) for a in range(degree + 1) for b in range(degree + 1 - a)]
        return cls({pair: rng.uniform(-1.0, 1.0) for pair in pairs})

    def at(self, r: np.ndarray, s: np.ndarray) -> np.ndarray:
        """Its values at points."""
        return sum((x * r**a * s**b for (a, b), x in self.terms.items()), np.zeros_like(r))

    def slope(self, along: int) -> "Powers":
        """Its derivative along r (0) or s (1)."""
        out = {}
        for (a, b), x in self.terms.items():
            power = (a, b)[along]
            if power > 0:
                out[a - (along == 0), b - (along == 1)] = power * x
        return Powers(out)

    def times(self, other: "Powers") -> float:
        """The integral of the product with another one over the reference triangle."""
        total = 0.0
        for (a, b), x in self.terms.items():
            for (c, d), y in other.terms.items():
                p, q = a + c, b + d
                total += x * y * math.factorial(p) * math.factorial(q) / math.factorial(p + q + 2)
        return total


def some_points(rng: np.random.Generator, count: int) -> tuple[np.ndarray, np.ndarray]:
    """Points inside the reference triangle, and its corners: the slopes have a formula of their own
    where the triangle ends in a point."""
    r, s = rng.uniform(0.0, 1.0, (2, count))
    beyond = r + s > 1.0
    r[beyond], s[beyond] = 1.0 - r[beyond], 1.0 - s[beyond]
    return np.append(r, [0.0, 1.0, 0.0]), np.append(s, [0.0, 0.0, 1.0])


@pytest.mark.parametrize("degree", DEGREES)
def test_the_nodes_of_an_edge(degree):
    """The three corners come first, then the inner nodes of the edges 0-1, 1-2 and 2-0. On every
    edge they are the Gauss-Lobatto points, counted from its first corner: so a triangle on the
    other side, which counts them the other way round, has them at the same places."""
    t = ReferenceTriangle(degree)
    corners = np.array([(0.0, 0.0), (1.0, 0.0), (0.0, 1.0)])
    at = np.stack([t.r, t.s], axis=1)
    np.testing.assert_allclose(at[:3], corners, atol=1e-15)
    share = 0.5 * (gauss_lobatto(degree)[1:-1] + 1.0)
    np.testing.assert_allclose(share, 1.0 - share[::-1], atol=1e-14)
    for edge, (one, other) in enumerate(((0, 1), (1, 2), (2, 0))):
        found = at[3 + edge * (degree - 1) : 3 + (edge + 1) * (degree - 1)]
        expected = corners[one] + share[:, None] * (corners[other] - corners[one])
        np.testing.assert_allclose(found, expected, atol=1e-12)
    assert t.count == len(at) == (degree + 1) * (degree + 2) // 2
    inside = at[3 * degree :]
    assert np.all(inside > 0.0) and np.all(inside.sum(axis=1) < 1.0)


@pytest.mark.parametrize("degree", DEGREES)
def test_every_polynomial_of_the_degree(degree):
    """Given by its values at the nodes, a polynomial has the right values and slopes everywhere."""
    rng = np.random.default_rng(degree)
    t = ReferenceTriangle(degree)
    np.testing.assert_allclose(t.at(t.r, t.s)[0], np.eye(t.count), atol=1e-11)
    f = Powers.random(degree, rng)
    r, s = some_points(rng, 40)
    given = f.at(t.r, t.s)
    for shape, expected in zip(t.at(r, s), (f, f.slope(0), f.slope(1)), strict=True):
        np.testing.assert_allclose(shape @ given, expected.at(r, s), atol=1e-10)


@pytest.mark.parametrize("degree", DEGREES)
def test_the_integrals_are_exact(degree):
    """Two polynomials f and g: the integrals of f g, of df/dr g, and so on, nine in all."""
    rng = np.random.default_rng(10 + degree)
    t = ReferenceTriangle(degree)
    f, g = Powers.random(degree, rng), Powers.random(degree, rng)
    at_f, at_g = f.at(t.r, t.s), g.at(t.r, t.s)
    for a, of_f in enumerate((f, f.slope(0), f.slope(1))):
        for b, of_g in enumerate((g, g.slope(0), g.slope(1))):
            found = at_f @ t.integrals[a, b] @ at_g
            assert found == pytest.approx(of_f.times(of_g), abs=1e-11)


def test_nothing_swings_between_the_nodes():
    """A function that stays within -1 and 1 at the nodes stays within a small multiple of that
    between them. The multiple is the largest sum of |N_i|. For even nodes it grows fast, 8.7 for
    degree 6 and 24 for degree 8; for these it is known to be 3.1, 3.7 and 5.0 for the degrees 5, 6
    and 8 (triangle.py's [1])."""
    r, s = (x.ravel() for x in np.meshgrid(np.linspace(0, 1, 81), np.linspace(0, 1, 81)))
    inside = r + s <= 1.0 + 1e-12
    for degree, known in ((5, 3.1), (6, 3.7), (8, 5.0)):
        shapes = ReferenceTriangle(degree).at(r[inside], s[inside])[0]
        assert np.abs(shapes).sum(axis=1).max() == pytest.approx(known, rel=0.05)
