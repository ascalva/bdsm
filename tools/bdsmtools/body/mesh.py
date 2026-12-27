# -- Body / Mesh: a flat shape cut into triangles, and the numbers of their nodes ------------------
# OBJECT:    a flat shape as triangles whose edges meet, with a number for every node on them, so
#            that triangles which share a corner or an edge share the nodes there.
# INVARIANT: every triangle's corners are counted counterclockwise; a node that two triangles share
#            has one number and lies at one place, whichever of the two it is computed from.
# ENFORCED:  structural (an edge's nodes are counted from its lower corner on, whoever asks); test:
#            tests/python/test_body_model.py.
# SEE:       triangle.py (the nodes of one triangle); model.py (what moves at the nodes).
"""A shape made of triangles.

A mesh is a list of points and a list of triangles, each by the numbers of its three corners. Two
triangles that touch share a whole edge. What a body does is given by numbers at the *nodes*: the
corners, more points on each edge, and more inside each triangle (triangle.py says where). If two
neighbors use the same numbers on their common edge, their polynomials agree all along it, so the
body has no gap there. That is all that holds the triangles together.

Counting the nodes
------------------
With polynomials of degree p there are p - 1 nodes on each edge between its corners, and
(p - 1)(p - 2) / 2 inside each triangle. They are counted in this order:

    the points, by their own numbers;
    the inner nodes of edge 0, those of edge 1, ..., each edge from its lower corner to its higher;
    the inner nodes of triangle 0, those of triangle 1, ...

One of two neighbors walks along the common edge from the lower corner to the higher, the other the
other way round. It then takes the edge's numbers in the opposite order (triangle.py's nodes lie
alike from both ends).

From the reference triangle to a real one
-----------------------------------------
A triangle with the corners P0, P1, P2 is the image of the reference triangle under

    (x, y) = P0 + r (P1 - P0) + s (P2 - P0) .

Its area is half of the determinant of these two edges. By the chain rule the slopes of a function
along x and y are fixed combinations of its slopes along r and s, and with the value itself:

    | f     |       | f     |
    | df/dx |  = T  | df/dr | ,        T a constant matrix (3 x 3) of each triangle.
    | df/dy |       | df/ds |
"""

from __future__ import annotations

import numpy as np

from bdsmtools.body.triangle import ReferenceTriangle


class Mesh:
    """A flat shape as triangles, with numbered nodes for polynomials of one degree."""

    def __init__(self, points_m: np.ndarray, triangles: np.ndarray, degree: int):
        """points_m: (points, 2). triangles: (triangles, 3), numbers of points, in either
        direction; those that run clockwise are turned round."""
        self.points_m = np.asarray(points_m, float)
        corners = np.array(triangles, np.int64)
        along, up = self._edges_from_first(corners)
        clockwise = along[:, 0] * up[:, 1] - along[:, 1] * up[:, 0] < 0.0
        corners[clockwise] = corners[clockwise][:, [0, 2, 1]]
        self.triangles = corners  # (triangles, 3), counterclockwise
        along, up = self._edges_from_first(corners)
        self.determinant_m2 = along[:, 0] * up[:, 1] - along[:, 1] * up[:, 0]  # twice the area
        if not np.all(self.determinant_m2 > 0.0):
            raise ValueError("a triangle without area")

        # T of the overview: the inverse of the matrix with the two edges as rows.
        self.slopes = np.zeros((len(corners), 3, 3))
        self.slopes[:, 0, 0] = 1.0
        self.slopes[:, 1, 1], self.slopes[:, 1, 2] = up[:, 1], -along[:, 1]
        self.slopes[:, 2, 1], self.slopes[:, 2, 2] = -up[:, 0], along[:, 0]
        self.slopes[:, 1:, 1:] /= self.determinant_m2[:, None, None]

        self.reference = ReferenceTriangle(degree)
        self._number_the_nodes()
        r, s = self.reference.r[None, :, None], self.reference.s[None, :, None]
        places = self.points_m[corners[:, :1]] + r * along[:, None] + s * up[:, None]
        self.nodes_m = np.zeros((self.count, 2))  # where each node lies
        self.nodes_m[self.nodes] = places

    def _edges_from_first(self, corners: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """From each triangle's first corner to its second and to its third, (triangles, 2) each."""
        first, second, third = (self.points_m[corners[:, k]] for k in range(3))
        return second - first, third - first

    def _number_the_nodes(self) -> None:
        """Counts edges and nodes as the overview says."""
        corners, points = self.triangles, len(self.points_m)
        # Each triangle's edges in triangle.py's order, with their direction in this triangle.
        walked = corners[:, [[0, 1], [1, 2], [2, 0]]]
        low, high = walked.min(axis=2), walked.max(axis=2)
        # One number for a pair of points, so that equal edges are found as equal numbers.
        pairs, edge_of, times = np.unique(
            low * points + high, return_inverse=True, return_counts=True
        )
        edge_of = edge_of.reshape(-1, 3)
        self.edges = np.stack([pairs // points, pairs % points], axis=1)  # (edges, 2), low first
        if times.max() > 2:
            raise ValueError("an edge with more than two triangles")
        self.border = np.flatnonzero(times == 1)  # the edges with one triangle only

        on_edge = self.reference.degree - 1
        inside = self.reference.count - 3 - 3 * on_edge
        self._first_on_edge = points  # the first node that is not a point of the mesh
        first_inside = points + len(self.edges) * on_edge
        nodes = np.zeros((len(corners), self.reference.count), np.int64)
        nodes[:, :3] = corners
        step = np.arange(on_edge)
        for k in range(3):
            upward = (walked[:, k, 0] < walked[:, k, 1])[:, None]
            place = 3 + k * on_edge
            nodes[:, place : place + on_edge] = (
                points + edge_of[:, k, None] * on_edge + np.where(upward, step, step[::-1])
            )
        nodes[:, 3 + 3 * on_edge :] = (
            first_inside + np.arange(len(corners))[:, None] * inside + np.arange(inside)
        )
        self.nodes = nodes  # (triangles, n): each triangle's, in triangle.py's order
        self.count = first_inside + len(corners) * inside  # of all nodes

    def centers_m(self) -> np.ndarray:
        """The middle of every triangle, (triangles, 2)."""
        return self.points_m[self.triangles].mean(axis=1)

    def nodes_of_edges(self, edges: np.ndarray) -> np.ndarray:
        """The numbers of all nodes on some edges, their ends included, rising."""
        between = self._first_on_edge + np.asarray(edges)[:, None] * (self.reference.degree - 1)
        between = between + np.arange(self.reference.degree - 1)
        return np.unique(np.concatenate([self.edges[edges].ravel(), between.ravel()]))

    def locate(self, places_m: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """For each of some places the triangle that it lies in, and its coordinates r and s there.
        A place on an edge gets one of its triangles; one outside the shape gets the triangle that
        it is nearest to by those coordinates, which then lie outside of the reference triangle."""
        triangle, r, s = [], [], []
        first = self.points_m[self.triangles[:, 0]]
        for place in np.atleast_2d(places_m):
            x, y = (place - first).T
            all_r = self.slopes[:, 1, 1] * x + self.slopes[:, 2, 1] * y
            all_s = self.slopes[:, 1, 2] * x + self.slopes[:, 2, 2] * y
            # The nearness to the three edges; inside a triangle none of them is below zero.
            found = int(np.argmax(np.minimum(np.minimum(all_r, all_s), 1.0 - all_r - all_s)))
            triangle.append(found)
            r.append(all_r[found])
            s.append(all_s[found])
        return np.array(triangle), np.array(r), np.array(s)


def rectangle(length_m: float, width_m: float, along: int, across: int) -> tuple[np.ndarray, ...]:
    """A rectangle from (0, 0) as points and triangles: a grid of cells, `along` of them along x and
    `across` along y, each cut into two triangles, in turn by the one diagonal and by the other."""
    x, y = np.linspace(0.0, length_m, along + 1), np.linspace(0.0, width_m, across + 1)
    points = np.stack([a.ravel() for a in np.meshgrid(x, y, indexing="ij")], axis=1)
    number = np.arange(len(points)).reshape(along + 1, across + 1)
    triangles = []
    for i in range(along):
        for j in range(across):
            a, b = number[i, j], number[i + 1, j]
            d, c = number[i, j + 1], number[i + 1, j + 1]
            if (i + j) % 2 == 0:
                triangles += [(a, b, c), (a, c, d)]
            else:
                triangles += [(a, b, d), (b, c, d)]
    return points, np.array(triangles)
