// -- Bindings / BodyMatrix: the equations of a body cut into triangles, and their solution ------------------
// OBJECT:    bdsmbody, a Python module of the offline tools: the stiffness K and the mass M of a body made
//            of flat triangles, as products with vectors and as one sparse matrix k K + m M, and that
//            matrix's factorization by the sparse solver that is part of macOS.
// INVARIANT: K and M are symmetric; products and sparse matrix are made of the same numbers, so they agree
//            to rounding; a solution or a count belongs to the matrix that was factorized last.
// ENFORCED:  structural (one set of coefficients, one function for a triangle's matrix); runtime check
//            (the sizes in the constructor, factorized()); test: tests/python/test_body_model.py.
// SEE:       tools/bdsmtools/body/model.py (makes the coefficients; the only user); triangle.py beside it
//            (the integrals S); ADR-0010 9 and its appendix A.4 and A.5.
//
// Nothing here runs in the engine: a table is computed with it, once, offline.
//
// The equations. The motion of the body is a list x of N numbers, its *unknowns*: the values of the body's
// fields at the nodes of its triangles. A triangle with n nodes and F fields holds F n of them, some of which
// may be held at zero. Its own stiffness and mass are
//
//     K_e[f i, g j] = sum over a, b = 0, 1, 2 of  C[f a, g b] S_ab[i, j]        fields f, g; nodes i, j
//     M_e[f i, g j] =                             m[f, g]     S_00[i, j]
//
//     S_ab  n x n   the integrals of products of two of the triangle's polynomials (a, b = 0) or of their
//                   slopes (1, 2): the same for all triangles
//     C     3F x 3F, m  F x F   what the pile of wood there resists and weighs, the triangle's own shape and
//                   size counted in
//
// The body's K and M are the sums over all triangles: each entry is added where its two unknowns meet.
//
// Springs. A spring from a place of the body to something that stands still feels one motion of that place,
// s = w^T x, and pushes it back with k s. It adds k w w^T to K. The place lies in one triangle, so w reads
// this triangle's unknowns alone, and no two unknowns meet through a spring that did not meet before.
//
// Products. K x is summed triangle by triangle, and no large matrix is needed: C and S are small. A triangle
// with 20 fields of 28 nodes has a K_e of 313,600 numbers, but a C of 3,600.
//
// The sparse matrix. Two unknowns meet if some triangle holds both. For most pairs none does, so only the
// others are stored, by columns, and of each pair only once, in the lower triangle: column j has its entries
// at column[j] ... column[j + 1] - 1, each with the number of its row, rising. Where they lie is found once,
// in the constructor. assemble() then fills in the values of A = k K + m M.
//
// Solving. The modes near a frequency need the solution of (K - s M) y = b for many b. This matrix is
// symmetric but not definite, and the solver splits it into L D L^T, L triangular and D with blocks of one or
// two. While it goes through the matrix it exchanges rows where L would become large, so the solution is good
// even close to a mode. D has as many eigenvalues below zero as A has (Sylvester's law of inertia), and
// K - s M has one for each mode whose squared angular frequency lies below s. That is the count of modes
// which modes.py rests on.
//
// Only macOS has this solver. Elsewhere the module lacks factorize(), below() and solve(), and model.py hands
// the sparse matrix to SciPy's.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef __APPLE__
#include <Accelerate/Accelerate.h>
#include <cstdlib>
#endif

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>

namespace py = pybind11;

namespace {

/// An array from Python as this file reads it: without gaps, the last index running fastest.
template <class T>
using Array = py::array_t<T, py::array::c_style | py::array::forcecast>;

/// All numbers of an array, one after the other.
template <class T>
std::vector<T> copied(const Array<T>& a) {
  return std::vector<T>(a.data(), a.data() + a.size());
}

/// The equations of one body (the file's overview). Python owns it; one thread at a time may use it.
class BodyMatrix {
 public:
  /// unknowns: N. integrals: S, (3, 3, n, n). fields: F of each triangle. numbers: for each triangle in turn,
  /// for each of its fields, for each node, which unknown it is, or -1 if it is held at zero. stiffness and
  /// mass: C and m of each triangle in turn, row by row. spring_numbers and spring_weights: (springs, r), the
  /// unknowns that each spring reads and how much of each; those of weight zero are left out. spring_n_m: k.
  BodyMatrix(std::int64_t unknowns, const Array<double>& integrals, const Array<std::int32_t>& fields,
             const Array<std::int32_t>& numbers, const Array<double>& stiffness, const Array<double>& mass,
             const Array<std::int32_t>& spring_numbers, const Array<double>& spring_weights,
             const Array<double>& spring_n_m)
      : unknowns_(unknowns),
        integrals_(copied(integrals)),
        fields_(copied(fields)),
        numbers_(copied(numbers)),
        stiffness_(copied(stiffness)),
        mass_(copied(mass)),
        spring_n_m_(copied(spring_n_m)) {
    if (integrals.ndim() != 4 || integrals.shape(0) != 3 || integrals.shape(1) != 3 ||
        integrals.shape(2) != integrals.shape(3))
      throw std::invalid_argument("integrals must be (3, 3, n, n)");
    nodes_ = static_cast<int>(integrals.shape(2));
    std::size_t number = 0, c = 0, m = 0;
    for (const int f : fields_) {
      if (f < 1) throw std::invalid_argument("a triangle without fields");
      numbers_at_.push_back(number);
      stiffness_at_.push_back(c);
      mass_at_.push_back(m);
      const auto wide = static_cast<std::size_t>(f);
      number += wide * size(nodes_);
      c += 9 * wide * wide;
      m += wide * wide;
    }
    if (numbers_.size() != number || stiffness_.size() != c || mass_.size() != m)
      throw std::invalid_argument("numbers, stiffness or mass do not fit the triangles' fields");
    for (const int u : numbers_)
      if (u < -1 || u >= unknowns_) throw std::invalid_argument("an unknown out of range");
    find_pattern();
    take_springs(spring_numbers, spring_weights);
  }

  BodyMatrix(const BodyMatrix&) = delete;
  BodyMatrix& operator=(const BodyMatrix&) = delete;

  ~BodyMatrix() {
#ifdef __APPLE__
    if (has_factor_) SparseCleanup(factor_);
    if (has_order_) SparseCleanup(order_);
#endif
  }

  /// K x for each row x of an array (rows, N), the springs' part with it. With coefficients: the triangles'
  /// part alone, with these in place of their C, in the constructor's order.
  py::array_t<double> stiffness_times(const Array<double>& x, const py::object& coefficients) const {
    if (coefficients.is_none()) {
      py::array_t<double> out = times(x, stiffness_.data(), false);
      for (std::size_t r = 0; r < size(out.shape(0)); ++r)
        add_springs_times(x.data() + r * size(unknowns_), out.mutable_data() + r * size(unknowns_));
      return out;
    }
    const auto other = py::cast<Array<double>>(coefficients);
    if (size(other.size()) != stiffness_.size())
      throw std::invalid_argument("as many coefficients as the stiffness has are needed");
    return times(x, other.data(), false);
  }

  /// M x for each row x of an array (rows, N).
  py::array_t<double> mass_times(const Array<double>& x) const { return times(x, mass_.data(), true); }

  /// Fills the sparse matrix with A = k K + m M.
  void assemble(double k, double m) {
    values_.assign(rows_.size(), 0.0);
    std::vector<double> own;
    std::vector<int> order;
    for (std::size_t e = 0; e < fields_.size(); ++e) {
      triangle_matrix(e, k, m, own);
      const int wide = fields_[e] * nodes_;
      const std::int32_t* const number = &numbers_[numbers_at_[e]];
      // The triangle's unknowns in rising order, so that down a column its entries come in the order in
      // which the column has them, and each is looked for only below the one before.
      order.resize(size(wide));
      std::iota(order.begin(), order.end(), 0);
      std::sort(order.begin(), order.end(), [number](int a, int b) { return number[a] < number[b]; });
      for (int q = 0; q < wide; ++q) {
        const std::int32_t j = number[order[size(q)]];
        if (j < 0) continue;  // held at zero
        const std::int32_t* const first = rows_.data() + column_[size(j)];
        const std::int32_t* const last = rows_.data() + column_[size(j) + 1];
        double* const value = values_.data() + column_[size(j)];
        const std::int32_t* at = first;
        for (int p = q; p < wide; ++p) {
          at = std::lower_bound(at, last, number[order[size(p)]]);
          // triangle_matrix fills in only rows of the same field or a later one; the others are the same
          // by symmetry.
          const int a = std::max(order[size(p)], order[size(q)]);
          const int b = std::min(order[size(p)], order[size(q)]);
          value[at - first] += own[size(a) * size(wide) + size(b)];
        }
      }
    }
    for (std::size_t s = 0; s < spring_n_m_.size(); ++s)
      for (std::size_t q = spring_at_[s]; q < spring_at_[s + 1]; ++q)
        for (std::size_t p = q, entry = 0; p < spring_at_[s + 1]; ++p) {
          entry = entry_of(spring_numbers_[p], spring_numbers_[q], entry);
          values_[entry] += k * spring_n_m_[s] * spring_weights_[p] * spring_weights_[q];
        }
#ifdef __APPLE__
    factor_is_of_these_values_ = false;
#endif
  }

  /// The assembled matrix's lower triangle: (column, rows, values), as the overview says.
  py::tuple lower() const {
    if (values_.empty()) throw std::logic_error("nothing is assembled yet");
    return py::make_tuple(given(column_), given(rows_), given(values_));
  }

#ifdef __APPLE__
  /// Splits the assembled matrix into L D L^T. The first time it also looks for an order of the unknowns
  /// that keeps L small; the order depends on the pattern only, so it serves for all later ones.
  void factorize() {
    if (values_.empty()) throw std::logic_error("nothing is assembled yet");
    const SparseMatrix_Double a = view();
    if (!has_order_) {
      SparseSymbolicFactorOptions options{};
      options.control = SparseDefaultControl;
      options.orderMethod = SparseOrderMetis;
      options.order = nullptr;
      options.ignoreRowsAndColumns = nullptr;
      options.malloc = std::malloc;
      options.free = std::free;
      options.reportError = [](const char*) {};  // the status says it
      order_ = SparseFactor(SparseFactorizationLDLTTPP, a.structure, options);
      if (order_.status != SparseStatusOK) throw std::runtime_error(failure("ordering", order_.status));
      has_order_ = true;
    }
    if (has_factor_) SparseCleanup(factor_);
    has_factor_ = false;
    factor_ = SparseFactor(order_, a);
    if (factor_.status != SparseStatusOK) throw std::runtime_error(failure("splitting", factor_.status));
    has_factor_ = factor_is_of_these_values_ = true;
  }

  /// How many eigenvalues of the factorized matrix lie below zero. The solver tells it since macOS 13.
  int below() const {
    const auto& factor = factorized();
    if (__builtin_available(macOS 13.0, *)) {
      int zero = 0, above = 0, count = 0;
      if (SparseGetInertia(factor, &above, &zero, &count) == 0) return count;
    }
    throw std::runtime_error("this macOS's solver does not count eigenvalues (macOS 13 and later do)");
  }

  /// The solution y of A y = b for each row b of an array (rows, N).
  py::array_t<double> solve(const Array<double>& b) const {
    const int rows = checked_rows(b);
    const auto& factor = factorized();
    py::array_t<double> y({static_cast<py::ssize_t>(rows), static_cast<py::ssize_t>(unknowns_)});
    std::copy(b.data(), b.data() + b.size(), y.mutable_data());
    DenseMatrix_Double all{};  // the solver counts by columns, so each row of y is one of its columns
    all.rowCount = static_cast<int>(unknowns_);
    all.columnCount = rows;
    all.columnStride = static_cast<int>(unknowns_);
    all.data = y.mutable_data();
    SparseSolve(factor, all);
    return y;
  }

  /// The memory of the factorization [bytes].
  double factor_bytes() const {
    factorized();
    return static_cast<double>(order_.factorSize_Double);
  }
#endif

 private:
  /// A count or an index as the containers want it.
  static std::size_t size(std::int64_t n) { return static_cast<std::size_t>(n); }

  /// A copy for Python.
  template <class T>
  static py::array_t<T> given(const std::vector<T>& v) {
    return py::array_t<T>(static_cast<py::ssize_t>(v.size()), v.data());
  }

  /// The number of rows of an array (rows, N).
  int checked_rows(const Array<double>& x) const {
    if (x.ndim() != 2 || x.shape(1) != unknowns_)
      throw std::invalid_argument("an array of (vectors, unknowns) is needed");
    return static_cast<int>(x.shape(0));
  }

  /// Finds where the entries of the lower triangle lie (overview, "The sparse matrix").
  void find_pattern() {
    // Which triangles hold each unknown: those of unknown j stand at at[j] ... at[j + 1] - 1.
    std::vector<std::size_t> at(size(unknowns_) + 1, 0);
    for (const int u : numbers_)
      if (u >= 0) ++at[size(u) + 1];
    std::partial_sum(at.begin(), at.end(), at.begin());
    std::vector<std::size_t> next(at.begin(), at.end() - 1), holders(at.back());
    for (std::size_t e = 0; e < fields_.size(); ++e)
      for (std::size_t q = numbers_at_[e]; q < end_of_numbers(e); ++q)
        if (numbers_[q] >= 0) holders[next[size(numbers_[q])]++] = e;

    // Column j holds every unknown from j on that shares a triangle with it, each once.
    column_.assign(size(unknowns_) + 1, 0);
    std::vector<std::int64_t> seen_by(size(unknowns_), -1);
    std::vector<std::int32_t> found;
    for (std::int64_t j = 0; j < unknowns_; ++j) {
      found.clear();
      for (std::size_t h = at[size(j)]; h < at[size(j) + 1]; ++h) {
        const std::size_t e = holders[h];
        for (std::size_t q = numbers_at_[e]; q < end_of_numbers(e); ++q) {
          const std::int32_t i = numbers_[q];
          if (i < j || seen_by[size(i)] == j) continue;  // also skips those held at zero
          seen_by[size(i)] = j;
          found.push_back(i);
        }
      }
      std::sort(found.begin(), found.end());
      rows_.insert(rows_.end(), found.begin(), found.end());
      column_[size(j) + 1] = static_cast<long>(rows_.size());
    }
  }

  /// Where the entry of row i and column j lies, i from j on; it is looked for from `from` on. The number of
  /// all entries if there is none.
  std::size_t entry_of(std::int32_t i, std::int32_t j, std::size_t from) const {
    const auto begin = rows_.begin();
    const auto first = begin + std::max(column_[size(j)], static_cast<long>(from));
    const auto last = begin + column_[size(j) + 1];
    const auto at = std::lower_bound(first, last, i);
    return at == last || *at != i ? rows_.size() : size(at - begin);
  }

  /// Keeps of each spring the unknowns that it reads, rising, each once, and checks that they meet.
  void take_springs(const Array<std::int32_t>& numbers, const Array<double>& weights) {
    const std::size_t springs = spring_n_m_.size();
    if (numbers.ndim() != 2 || weights.ndim() != 2 || size(numbers.shape(0)) != springs ||
        size(weights.shape(0)) != springs || numbers.shape(1) != weights.shape(1))
      throw std::invalid_argument("each spring needs its unknowns, their weights and its stiffness");
    const std::size_t wide = size(numbers.shape(1));
    std::vector<std::size_t> order;
    for (std::size_t s = 0; s < springs; ++s) {
      const std::int32_t* const number = numbers.data() + s * wide;
      const double* const weight = weights.data() + s * wide;
      order.clear();
      for (std::size_t q = 0; q < wide; ++q) {
        if (weight[q] == 0.0) continue;
        if (number[q] < 0 || number[q] >= unknowns_)
          throw std::invalid_argument("a spring reads an unknown out of range");
        order.push_back(q);
      }
      std::sort(order.begin(), order.end(),
                [number](std::size_t a, std::size_t b) { return number[a] < number[b]; });
      const std::size_t first = spring_numbers_.size();
      for (const std::size_t q : order) {
        if (spring_numbers_.size() > first && spring_numbers_.back() == number[q]) {
          spring_weights_.back() += weight[q];
          continue;
        }
        spring_numbers_.push_back(number[q]);
        spring_weights_.push_back(weight[q]);
      }
      spring_at_.push_back(spring_numbers_.size());
      for (std::size_t q = first; q < spring_numbers_.size(); ++q)
        for (std::size_t p = q; p < spring_numbers_.size(); ++p)
          if (entry_of(spring_numbers_[p], spring_numbers_[q], 0) == rows_.size())
            throw std::invalid_argument("a spring reads unknowns that no triangle holds together");
    }
  }

  /// Adds to y what the springs' part of K makes of x.
  void add_springs_times(const double* x, double* y) const {
    for (std::size_t s = 0; s < spring_n_m_.size(); ++s) {
      double motion = 0.0;
      for (std::size_t q = spring_at_[s]; q < spring_at_[s + 1]; ++q)
        motion += spring_weights_[q] * x[spring_numbers_[q]];
      for (std::size_t q = spring_at_[s]; q < spring_at_[s + 1]; ++q)
        y[spring_numbers_[q]] += spring_n_m_[s] * motion * spring_weights_[q];
    }
  }

  /// One past the last of a triangle's numbers.
  std::size_t end_of_numbers(std::size_t e) const { return numbers_at_[e] + size(fields_[e]) * size(nodes_); }

  /// k K_e + m M_e of a triangle, row by row, for rows of the same field as the column's or a later one.
  void triangle_matrix(std::size_t e, double k, double m, std::vector<double>& out) const {
    const std::size_t fields = size(fields_[e]), n = size(nodes_), wide = fields * n;
    const double* const c = &stiffness_[stiffness_at_[e]];
    const double* const weight = &mass_[mass_at_[e]];
    out.assign(wide * wide, 0.0);
    for (std::size_t f = 0; f < fields; ++f)
      for (std::size_t g = 0; g <= f; ++g)
        for (std::size_t ab = 0; ab < 9; ++ab) {
          double x = k * c[(3 * f + ab / 3) * 3 * fields + 3 * g + ab % 3];
          if (ab == 0) x += m * weight[f * fields + g];
          if (x == 0.0) continue;  // most are
          const double* s = &integrals_[ab * n * n];
          for (std::size_t i = 0; i < n; ++i, s += n) {
            double* const row = &out[(f * n + i) * wide + g * n];
            for (std::size_t j = 0; j < n; ++j) row[j] += x * s[j];
          }
        }
  }

  /// K x or M x for each row of x, triangle by triangle: first the slopes' integrals, y = S_ab x_g for one
  /// field g, then their share in every field f, C[f a, g b] y.
  py::array_t<double> times(const Array<double>& x, const double* coefficients, bool of_mass) const {
    const std::size_t rows = size(checked_rows(x)), n = size(nodes_);
    py::array_t<double> out({static_cast<py::ssize_t>(rows), static_cast<py::ssize_t>(unknowns_)});
    double* const all = out.mutable_data();
    std::fill(all, all + rows * size(unknowns_), 0.0);
    const std::size_t kinds = of_mass ? 1 : 3;  // of slopes: only the value itself, or all three
    std::vector<double> in, sum, y(n);
    for (std::size_t e = 0; e < fields_.size(); ++e) {
      const std::size_t fields = size(fields_[e]);
      const std::int32_t* const number = &numbers_[numbers_at_[e]];
      const double* const c = coefficients + (of_mass ? mass_at_[e] : stiffness_at_[e]);
      in.resize(fields * n);
      for (std::size_t r = 0; r < rows; ++r) {
        const double* const given_row = x.data() + r * size(unknowns_);
        for (std::size_t q = 0; q < fields * n; ++q) in[q] = number[q] >= 0 ? given_row[number[q]] : 0.0;
        sum.assign(fields * n, 0.0);
        for (std::size_t a = 0; a < kinds; ++a)
          for (std::size_t b = 0; b < kinds; ++b)
            for (std::size_t g = 0; g < fields; ++g) {
              // S_ab x, column by column: S_ab[i, j] = S_ba[j, i], and a row of S_ba lies in one piece.
              std::fill(y.begin(), y.end(), 0.0);
              const double* s = &integrals_[(3 * b + a) * n * n];
              for (std::size_t j = 0; j < n; ++j, s += n) {
                const double xj = in[g * n + j];
                for (std::size_t i = 0; i < n; ++i) y[i] += s[i] * xj;
              }
              for (std::size_t f = 0; f < fields; ++f) {
                const double share = c[(kinds * f + a) * kinds * fields + kinds * g + b];
                if (share == 0.0) continue;
                for (std::size_t i = 0; i < n; ++i) sum[f * n + i] += share * y[i];
              }
            }
        double* const out_row = all + r * size(unknowns_);
        for (std::size_t q = 0; q < fields * n; ++q)
          if (number[q] >= 0) out_row[number[q]] += sum[q];
      }
    }
    return out;
  }

#ifdef __APPLE__
  /// The assembled matrix as the solver wants to see it. It keeps no copy, and it does not write to it.
  SparseMatrix_Double view() {
    SparseMatrix_Double a{};
    a.structure.rowCount = a.structure.columnCount = static_cast<int>(unknowns_);
    a.structure.columnStarts = column_.data();
    a.structure.rowIndices = rows_.data();
    a.structure.attributes.kind = SparseSymmetric;
    a.structure.attributes.triangle = SparseLowerTriangle;
    a.structure.blockSize = 1;
    a.data = values_.data();
    return a;
  }

  /// The factorization, if it is one of the values that are assembled now.
  const SparseOpaqueFactorization_Double& factorized() const {
    if (!has_factor_ || !factor_is_of_these_values_)
      throw std::logic_error("the assembled matrix is not factorized");
    return factor_;
  }

  /// What went wrong, in words.
  static std::string failure(const char* step, SparseStatus_t status) {
    return std::string("the sparse solver failed while ") + step + " the matrix, status " +
           std::to_string(static_cast<int>(status));
  }
#endif

  std::int64_t unknowns_;                     ///< N
  int nodes_ = 0;                             ///< n, of each triangle
  std::vector<double> integrals_;             ///< S_ab[i, j], a and b first
  std::vector<std::int32_t> fields_;          ///< F of each triangle
  std::vector<std::int32_t> numbers_;         ///< the triangles' unknowns, -1 where held at zero
  std::vector<double> stiffness_;             ///< C of each triangle in turn
  std::vector<double> mass_;                  ///< m of each triangle in turn
  std::vector<double> spring_n_m_;            ///< k of each spring
  std::vector<std::int32_t> spring_numbers_;  ///< the unknowns that they read, spring after spring
  std::vector<double> spring_weights_;        ///< and how much of each: w
  std::vector<std::size_t> spring_at_{0};     ///< where each spring's begin; one more than there are springs
  std::vector<std::size_t> numbers_at_;       ///< where each triangle's begin in numbers_
  std::vector<std::size_t> stiffness_at_;     ///< and in stiffness_
  std::vector<std::size_t> mass_at_;          ///< and in mass_
  std::vector<long> column_;        ///< where each column of the lower triangle begins; N + 1 numbers
  std::vector<std::int32_t> rows_;  ///< the row of each entry, rising in every column
  std::vector<double> values_;      ///< the entries of k K + m M; empty before assemble()
#ifdef __APPLE__
  SparseOpaqueSymbolicFactorization order_{};  ///< the order of the unknowns, for all factorizations
  SparseOpaqueFactorization_Double factor_{};  ///< L and D of the last one
  bool has_order_ = false;                     ///< order_ is there
  bool has_factor_ = false;                    ///< factor_ is there
  bool factor_is_of_these_values_ = false;     ///< and belongs to values_
#endif
};

}  // namespace

PYBIND11_MODULE(bdsmbody, m) {
  m.doc() = "The equations of a body cut into triangles, for bdsmtools.body (offline).";
  py::class_<BodyMatrix> body(m, "BodyMatrix", "Stiffness K and mass M of a body made of flat triangles.");
  body.def(py::init<std::int64_t, const Array<double>&, const Array<std::int32_t>&,
                    const Array<std::int32_t>&, const Array<double>&, const Array<double>&,
                    const Array<std::int32_t>&, const Array<double>&, const Array<double>&>(),
           py::arg("unknowns"), py::arg("integrals"), py::arg("fields"), py::arg("numbers"),
           py::arg("stiffness"), py::arg("mass"),
           py::arg("spring_numbers") = py::array_t<std::int32_t>(std::vector<py::ssize_t>{0, 0}),
           py::arg("spring_weights") = py::array_t<double>(std::vector<py::ssize_t>{0, 0}),
           py::arg("spring_n_m") = py::array_t<double>(0));
  body.def("stiffness_times", &BodyMatrix::stiffness_times, py::arg("x"),
           py::arg("coefficients") = py::none(),
           "K x for each row of x; with coefficients, these in place of the triangles' own, and no springs.");
  body.def("mass_times", &BodyMatrix::mass_times, py::arg("x"), "M x for each row of x.");
  body.def("assemble", &BodyMatrix::assemble, py::arg("k"), py::arg("m"),
           "Fills the sparse matrix k K + m M.");
  body.def("lower", &BodyMatrix::lower, "Its lower triangle by columns: (column starts, rows, values).");
#ifdef __APPLE__
  body.def("factorize", &BodyMatrix::factorize, "Splits it into L D L^T.");
  body.def("below", &BodyMatrix::below, "How many of its eigenvalues lie below zero.");
  body.def("solve", &BodyMatrix::solve, py::arg("b"), "The solution for each row of b.");
  body.def("factor_bytes", &BodyMatrix::factor_bytes, "The memory of the factorization.");
  m.attr("has_solver") = true;
#else
  m.attr("has_solver") = false;
#endif
}
