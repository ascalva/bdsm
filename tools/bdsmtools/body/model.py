# -- Body / Model: the equations of motion of a body made of triangles, and its modes --------------
# OBJECT:    a mesh and its piles of wood as one set of equations: the unknowns, the stiffness and
#            the mass; the solution for any force; the modes nearest to a frequency, and the number
#            of modes below one.
# INVARIANT: neighbors share what moves on their common edge; the modes have the mass 1 each and
#            none in common; the count is exact, not an estimate.
# ENFORCED:  structural (one unknown for each node and field); runtime check (the count without
#            macOS's solver, _ScipySolver); test: tests/python/test_body_model.py.
# SEE:       mesh.py (the nodes); layers.py (C and m); bindings/python/body_matrix.cpp (the sums and
#            the solver); modes.py (all modes, one stretch of frequency after the other); ADR-0010 4
#            and appendix A.4, A.5.
"""The equations of a body.

What moves is described by *fields* (layers.py): five for a plate, more where ribs or bridges are.
Inside a triangle each of them is a polynomial, given by its values at the triangle's nodes. All
these values together are the *unknowns* x: one for every node and every field that some triangle at
this node has, but none where the body is held. They fix the motion everywhere, so the energy of
layers.py, added up over the body, becomes

    1/2 x^T K x     elastic energy          K  stiffness
    1/2 v^T M v     kinetic energy          M  mass, v = dx/dt

and the equations of motion are M x'' + K x = f, with the forces f.

A mode is a motion in which everything swings together, x(t) = X cos(omega t). It solves

    K X = lambda M X ,        lambda = omega^2 .

The modes' shapes X have the mass 1 here, X^T M X = 1, and no mass in common, X^T M Y = 0. (They
*are* the masses that ADR-0004's tables count with.)

From C to K
-----------
On a triangle of the mesh the list g of all fields and their slopes along x and y is a constant
matrix times the same list with slopes along the reference triangle's r and s (mesh.py's T). So the
pile's C becomes T^T C T there, and an area element dx dy becomes the determinant times dr ds.
What is left are integrals of products of the reference triangle's polynomials, and those are known
(triangle.py). body_matrix.cpp does the sums.

Springs
-------
Something outside the body may hold it like a spring: it feels one motion s of one place, a sum of
the fields there with given weights, and pushes back with k s. It stores 1/2 k s^2, so it is a part
of K, but not of any wood.

The modes near a frequency
--------------------------
The matrices have hundreds of thousands of rows, and only modes in some stretch of frequency are
wanted at a time. *Lanczos's method* finds the eigenvalues of largest size of a matrix from its
products with vectors alone. Applied to (K - s M)^-1 M, whose eigenvalues are 1 / (lambda - s), it
finds the modes whose lambda is nearest to the *shift* s. For the products one needs the solution
of (K - s M) y = b again and again, so this matrix is split once into triangular factors, L D L^T.

The same factors count. L D L^T has as many eigenvalues below zero as D has (Sylvester's law of
inertia), and K - s M has one for each mode with lambda < s. So the number of modes below any
frequency is known exactly, without knowing a single one of them.

On macOS the factors come from the system's own sparse solver. Elsewhere SciPy's does it: SuperLU,
which is made for matrices without symmetry, L U in place of L D L^T, and takes about twice the time
and the memory. As long as it exchanges rows and columns alike, U = D L^T, and the signs on U's
diagonal count the modes as well. It is told to, and if it did not, the count is refused.
"""

from __future__ import annotations

import hashlib
from collections.abc import Callable, Iterable, Sequence
from dataclasses import dataclass

import numpy as np
import scipy.sparse as sparse
from scipy.sparse.linalg import LinearOperator, eigsh, splu

import bdsmbody
from bdsmtools.body.mesh import Mesh


@dataclass(frozen=True)
class Kind:
    """What the triangles of one kind are made of: Stack.section() of what lies there."""

    numbers: tuple[int, ...]  # of the fields that move them, the same for all kinds
    stiffness: np.ndarray  # C, (3 F, 3 F)
    mass: np.ndarray  # m, (F, F)


@dataclass(frozen=True)
class Springs:
    """Springs from places of the body to something that stands still (overview)."""

    places_m: np.ndarray  # (springs, 2)
    weights: np.ndarray  # (springs, fields): of each field in the motion that a spring feels
    stiffness_n_m: np.ndarray  # (springs)


class _MacSolver:
    """The factors of k K + m M by the solver that is part of macOS."""

    def __init__(self, matrix: bdsmbody.BodyMatrix):
        self._matrix = matrix
        matrix.factorize()

    def below(self) -> int:
        """How many eigenvalues lie below zero."""
        return self._matrix.below()

    def solve(self, b: np.ndarray) -> np.ndarray:
        """The solution for each row of b."""
        return self._matrix.solve(b)


class _ScipySolver:
    """The same by SciPy's SuperLU, on every system."""

    def __init__(self, matrix: bdsmbody.BodyMatrix):
        columns, rows, values = matrix.lower()
        size = len(columns) - 1
        lower = sparse.csc_matrix((values, rows, columns), shape=(size, size))
        whole = (lower + sparse.tril(lower, -1).T).tocsc()
        # Rows and columns in one order that keeps the factors small, and no exchange for size.
        self._factors = splu(
            whole,
            permc_spec="MMD_AT_PLUS_A",
            diag_pivot_thresh=0.0,
            options={"SymmetricMode": True},
        )

    def below(self) -> int:
        """How many eigenvalues lie below zero, by the signs on U's diagonal (overview)."""
        if not np.array_equal(self._factors.perm_r, self._factors.perm_c):
            raise RuntimeError("SuperLU exchanged rows, so its factors do not count the modes")
        return int(np.count_nonzero(self._factors.U.diagonal() < 0.0))

    def solve(self, b: np.ndarray) -> np.ndarray:
        """The solution for each row of b."""
        return self._factors.solve(b.T).T


class Model:
    """A body: a mesh, what its triangles are made of, and where it is held.

    mesh: the triangles. kinds and kind_of: what there is, and for each triangle which of it.
    held: pairs of a field's number and the nodes at which this field is zero.
    with_scipy: SciPy's solver even where macOS's is there. springs: what holds it from outside."""

    def __init__(
        self,
        mesh: Mesh,
        kinds: Sequence[Kind],
        kind_of: np.ndarray,
        held: Iterable[tuple[int, np.ndarray]] = (),
        with_scipy: bool = False,
        springs: Springs | None = None,
    ):
        self.mesh, self.kinds, self.kind_of = mesh, list(kinds), np.asarray(kind_of)
        if self.kind_of.shape != (len(mesh.triangles),):
            raise ValueError("every triangle needs one kind")
        self._solver_type = _MacSolver if bdsmbody.has_solver and not with_scipy else _ScipySolver
        self._solver: _MacSolver | _ScipySolver | None = None

        # The unknowns: (nodes, fields), counted node by node, -1 where there is none.
        fields = 1 + max(max(kind.numbers) for kind in self.kinds)
        there = np.zeros((mesh.count, fields), bool)
        for k, kind in enumerate(self.kinds):
            nodes = np.unique(mesh.nodes[self.kind_of == k])
            there[np.ix_(nodes, kind.numbers)] = True
        for number, nodes in held:
            if number < fields:
                there[nodes, number] = False
        self.unknown = np.full(there.shape, -1, np.int64)
        self.unknown[there] = np.arange(np.count_nonzero(there))
        self.count = int(np.count_nonzero(there))  # N

        numbers = [
            self.unknown[np.ix_(nodes, self.kinds[k].numbers)].T.ravel()
            for nodes, k in zip(mesh.nodes, self.kind_of, strict=True)
        ]
        mass = [
            (self.kinds[k].mass * determinant).ravel()
            for determinant, k in zip(mesh.determinant_m2, self.kind_of, strict=True)
        ]
        parts = {
            "fields": np.array([len(self.kinds[k].numbers) for k in self.kind_of], np.int32),
            "numbers": np.concatenate(numbers).astype(np.int32),
            "stiffness": self._on_triangles([kind.stiffness for kind in self.kinds]),
            "mass": np.concatenate(mass),
        }
        self._spring_rows: tuple[np.ndarray, np.ndarray, np.ndarray] | None = None
        if springs is not None:
            self._spring_rows = self._rows_of(springs)
            for name, part in zip(("numbers", "weights", "n_m"), self._spring_rows, strict=True):
                parts[f"spring_{name}"] = part
        self._matrix = bdsmbody.BodyMatrix(self.count, mesh.reference.integrals, **parts)
        together = hashlib.sha256()
        for part in parts.values():
            together.update(part.tobytes())
        self.fingerprint = together.hexdigest()  # the same for the same equations, and only then

    def _rows_of(self, springs: Springs) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """Of each spring the unknowns that it reads, how much of each, and its stiffness."""
        fields = np.flatnonzero(np.any(springs.weights != 0.0, axis=0))
        rows = [self.rows(springs.places_m, int(field)) for field in fields]
        weights = [w * springs.weights[:, f, None] for f, (_, w) in zip(fields, rows, strict=True)]
        numbers = np.hstack([u for u, _ in rows]).astype(np.int32)
        return numbers, np.hstack(weights), np.asarray(springs.stiffness_n_m, float)

    def _on_triangles(self, stiffnesses: Sequence[np.ndarray]) -> np.ndarray:
        """T^T C T times the determinant for every triangle in turn, C by its kind."""
        out = []
        for slopes, determinant, k in zip(
            self.mesh.slopes, self.mesh.determinant_m2, self.kind_of, strict=True
        ):
            c = stiffnesses[k]
            fields = len(c) // 3
            # T acts on each field's three numbers alone.
            blocks = np.einsum(
                "ca,fcgd,db->fagb", slopes, c.reshape(fields, 3, fields, 3), slopes, optimize=True
            )
            out.append(blocks.ravel() * determinant)
        return np.concatenate(out)

    # -- Products and solutions -------------------------------------------------------------------

    def stiffness_times(self, x: np.ndarray) -> np.ndarray:
        """K x for each row of x, (rows, N), or for a single x."""
        return self._matrix.stiffness_times(np.atleast_2d(x)).reshape(np.shape(x))

    def mass_times(self, x: np.ndarray) -> np.ndarray:
        """M x for each row of x, (rows, N), or for a single x."""
        return self._matrix.mass_times(np.atleast_2d(x)).reshape(np.shape(x))

    def energy_share(self, x: np.ndarray, stiffnesses: Sequence[np.ndarray]) -> np.ndarray:
        """x^T K' x for each row of x, where K' is made as K is, but of other matrices C, one for
        each kind: such as the shares that hang on one stiffness of one wood (stack.py)."""
        product = self._matrix.stiffness_times(x, self._on_triangles(stiffnesses))
        return np.einsum("ri,ri->r", x, product)

    def spring_energy(self, x: np.ndarray) -> np.ndarray:
        """x^T K' x for each row of x, where K' is the springs' part of K."""
        out = np.zeros(len(x))
        if self._spring_rows is not None:
            for unknowns, weights, k in zip(*self._spring_rows, strict=True):
                out += k * (x[:, unknowns] @ weights) ** 2
        return out

    def shift_to(self, shift: float) -> None:
        """Splits K - shift M into its factors, for below() and solve(). shift: a lambda, in
        (rad/s)^2; zero for the static solution of a body that is held."""
        self._matrix.assemble(1.0, -shift)
        self._solver = None  # frees the last one before the next is made
        self._solver = self._solver_type(self._matrix)

    def below(self) -> int:
        """How many modes have a lambda below the shift."""
        return self._ready().below()

    def solve(self, forces: np.ndarray) -> np.ndarray:
        """The x with (K - shift M) x = f, for each row f of forces, or for a single f."""
        return self._ready().solve(np.atleast_2d(forces)).reshape(np.shape(forces))

    def _ready(self) -> _MacSolver | _ScipySolver:
        """The solver, if there is a shift."""
        if self._solver is None:
            raise RuntimeError("shift_to() comes first")
        return self._solver

    # -- Modes -------------------------------------------------------------------------------------

    def modes_near(
        self, shift: float, count: int, tolerance: float = 1.0e-10
    ) -> tuple[np.ndarray, np.ndarray]:
        """The modes whose lambda is nearest to a shift: their lambda, rising, and their shapes X,
        (count, N), each with the mass 1. The shift is then the one that below() counts from."""
        self.shift_to(shift)

        def operator(times: Callable[[np.ndarray], np.ndarray]) -> LinearOperator:
            """A matrix as eigsh takes it: by what it makes of a vector."""
            square = (self.count, self.count)
            return LinearOperator(square, matvec=lambda x: times(np.ravel(x)), dtype=float)

        # The same start each time, so that the same body gives the same bits.
        start = np.random.default_rng(0).uniform(-1.0, 1.0, self.count)
        values, shapes = eigsh(
            operator(self.stiffness_times),
            k=count,
            M=operator(self.mass_times),
            sigma=shift,
            OPinv=operator(self.solve),
            v0=start,
            tol=tolerance,
        )
        order = np.argsort(values)
        return values[order], shapes[:, order].T

    # -- What happens at a place -------------------------------------------------------------------

    def rows(self, places_m: np.ndarray, field: int, slope: int = 0) -> tuple[np.ndarray, ...]:
        """How a field's value at some places follows from x: for each place n unknowns and their
        weights, (places, n) each, so that the value is the sum of weight times unknown. slope: 1
        or 2 for the field's slope along x or y instead. Where the body is held, the weight is zero
        (and the unknown 0, any one)."""
        triangle, r, s = self.mesh.locate(places_m)
        shapes = np.stack(self.mesh.reference.at(r, s), axis=1)  # (places, 3, n)
        weights = np.einsum("pa,pan->pn", self.mesh.slopes[triangle, slope], shapes)
        unknowns = self.unknown[self.mesh.nodes[triangle], field]
        held = unknowns < 0
        return np.where(held, 0, unknowns), np.where(held, 0.0, weights)

    def sample(
        self, shapes: np.ndarray, places_m: np.ndarray, field: int, slope: int = 0
    ) -> np.ndarray:
        """A field of some shapes x, (shapes, N), at some places: (shapes, places)."""
        unknowns, weights = self.rows(places_m, field, slope)
        return np.einsum("spn,pn->sp", shapes[:, unknowns], weights)
