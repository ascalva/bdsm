#pragma once
// -- Output / mic kernels: the loops in which the time of a microphone's table goes -------------------------
// OBJECT:    five loops over long rows of numbers: a complex matrix in 16 bits times a vector; the choice of
//            the columns of a matrix that matter for a vector, and those columns, in 8 bits, times it; a
//            product of two real matrices; and sums over sines, as a fast transform. And two helpers that cut
//            memory into arrays: Taker for a part of the builder, Carver for a thread's scratch space.
// INVARIANT: each gives what the plain sum in its doc gives, to single precision; the product in 8 bits is
//            exact but for the rounding of its input to 16 bits and never overflows; a result depends on the
//            input alone. Nothing here allocates, locks or calls the system.
// ENFORCED:  test: test_mic_kernels.cpp, a case for each of them against the plain sum in double.
// SEE:       mic_vector.hpp (Eight); mic_band.hpp and mic_low.hpp (who calls them, and what the numbers are);
//            real_fft.hpp (the transform under the sums over sines); tools/bdsmtools/mics/packing.py (who
//            lays the matrices out).
//
// When somebody drags a microphone, its filters are made anew many times a second, and that takes some
// hundred million products each time (ADR-0007 13.3). They are all in this file.
//
// How the matrices lie in memory. A processor is quick when it reads one byte after the other and has much to
// do with each number that it has loaded. So a matrix M of R rows is cut into blocks of eight or sixteen
// rows, and within a block it lies column by column:
//
//   block 0:  column 0: 8 real parts, 8 imaginary parts; column 1: 8 real parts, 8 imaginary parts; ...
//   block 1:  the same for the next eight rows
//
// One number x[c] of the vector is multiplied with all of a block's column, and the next column follows.
//
// Why in few bits. The matrices are hundreds of megabytes, far more than any cache holds, so a table's time
// is for a good part that of reading them. In 8 bits a complex number takes two bytes. Rounding errors of
// thousands of columns have nothing to do with each other and add up like noise, 40 dB below the sum.
//
// Why a choice of columns. From one place only some of the board's waves are heard, and which ones is known
// as soon as the vector is there: column c brings |x[c]|^2 times the column's own power. choose() finds the
// size below which all columns together bring less than a given share, and leaves those out.
//
// Not here: what is multiplied and why (mic_band.hpp, mic_low.hpp).

#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "bdsm/config.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::output {

// ===========================================================================================================
// Memory
// ===========================================================================================================

/// Takes arrays from an arena or, made without one, only counts their bytes. So the function that lays out a
/// part of the builder also says how much memory the part needs, and the two cannot disagree.
class Taker {
 public:
  /// Counts only.
  Taker() noexcept = default;
  /// Takes from the arena; whether that had room for everything is for its failed() to say.
  explicit Taker(Arena& arena) noexcept : arena_(&arena) {}
  /// n zeros of type T, or null.
  template <class T>
  T* take(std::size_t n) noexcept {
    bytes_ += Arena::bytes_for<T>(n);
    return arena_ == nullptr ? nullptr : arena_->alloc<T>(n).data();
  }
  /// Counts what a part takes by itself, in its own init().
  void add(std::size_t bytes) noexcept { bytes_ += bytes; }
  /// The bytes of all arrays so far.
  [[nodiscard]] std::size_t bytes() const noexcept { return bytes_; }

 private:
  Arena* arena_ = nullptr;  ///< where from; null: only count
  std::size_t bytes_ = 0;   ///< taken or counted
};

/// Cuts a thread's scratch space into arrays, each at a multiple of 64 bytes. Made with a null pointer it
/// hands out nothing and only counts, as Taker does.
class Carver {
 public:
  /// Cuts `space`, which begins at a multiple of 64 bytes, or only counts.
  explicit Carver(std::byte* space) noexcept : space_(space) {}
  /// Room for n objects of T, a number type. Whatever was in it is still there.
  template <class T>
  T* take(std::size_t n) noexcept {
    static_assert(std::is_arithmetic_v<T>, "scratch holds numbers");
    std::byte* const at = space_ == nullptr ? nullptr : space_ + used_;
    used_ += (n * sizeof(T) + kCacheLine - 1) / kCacheLine * kCacheLine;
    // An array of bytes makes room for whatever numbers are put there (C++20, [intro.object]).
    return reinterpret_cast<T*>(at);
  }
  /// The bytes handed out so far.
  [[nodiscard]] std::size_t used() const noexcept { return used_; }

 private:
  std::byte* space_;      ///< the thread's space; null: only count
  std::size_t used_ = 0;  ///< a multiple of 64
};

// ===========================================================================================================
// Complex matrices in few bits, times a vector
// ===========================================================================================================

/// A complex matrix in signed numbers of 16 bits: [block of 8 rows][column]{8 real parts, 8 imaginary ones},
/// little-endian, wherever they lie in memory. A view: the numbers and the steps belong to someone else.
struct Blocks16 {
  static constexpr int kRows = 8;                                           ///< rows in a block
  static constexpr std::size_t kColumn = 2 * kRows * sizeof(std::int16_t);  ///< bytes of a block's column
  const std::byte* numbers = nullptr;  ///< the first block's first column
  const float* step = nullptr;         ///< [blocks]: what 1 is worth in each block
  int blocks = 0;                      ///< blocks of eight rows
  int columns = 0;                     ///< columns

  /// The bytes that its numbers take.
  [[nodiscard]] std::size_t bytes() const noexcept {
    return static_cast<std::size_t>(blocks) * static_cast<std::size_t>(columns) * kColumn;
  }
};

/// y = M x: y[r] = sum_c M[r][c] x[c], the vectors split into real and imaginary parts: xr, xi [columns] and
/// yr, yi [8 blocks].
void multiply(const Blocks16& m, const float* BDSM_RESTRICT xr, const float* BDSM_RESTRICT xi,
              float* BDSM_RESTRICT yr, float* BDSM_RESTRICT yi) noexcept;

/// A complex matrix in signed bytes, -127 to 127: [tile of 16 rows][column]{16 real parts, 16 imaginary
/// ones}. A view, as Blocks16. What 1 is worth in each column is for choose() to know.
struct Tiles8 {
  static constexpr int kRows = 16;                   ///< rows in a tile
  static constexpr std::size_t kColumn = 2 * kRows;  ///< bytes of a tile's column
  const std::byte* numbers = nullptr;                ///< the first tile's first column
  int tiles = 0;                                     ///< tiles of sixteen rows
  int columns = 0;                                   ///< columns

  /// The bytes that its numbers take.
  [[nodiscard]] std::size_t bytes() const noexcept {
    return static_cast<std::size_t>(tiles) * static_cast<std::size_t>(columns) * kColumn;
  }
};

/// The columns of a Tiles8 that choose() has found to matter for a vector, and the vector's numbers for them.
struct Chosen {
  std::uint16_t* column = nullptr;  ///< [all columns, and one more]: which ones, in rising order
  std::int16_t* number = nullptr;   ///< [twice as many]: x times the column's step, real and imaginary part
  int count = 0;                    ///< how many there are
  float back = 0.0F;                ///< what brings a sum over these numbers back to its true size
};

/// Which columns of a matrix matter for the vector x: the largest by their energy |x[c]|^2 power[c], so many
/// that those left out bring less than about `share` of all energy together. Fills in `to`, whose two arrays
/// have room for `columns` + 8 and twice that. `energy` is room for as many numbers again. All arrays of x
/// and power are read in eights: numbers beyond `columns`, up to the next eight, count as columns too, so
/// they ought to be zeros.
///
/// power[c] is the sum of |M[r][c]|^2 over the rows, scale[c] what 1 is worth in the column.
void choose(const float* xr, const float* xi, const float* power, const float* scale, int columns,
            float share, float* energy, Chosen& to) noexcept;

/// y = M x over the chosen columns: yr and yi [16 tiles].
void multiply(const Tiles8& m, const Chosen& x, float* BDSM_RESTRICT yr, float* BDSM_RESTRICT yi) noexcept;

// ===========================================================================================================
// Real matrices
// ===========================================================================================================

/// A matrix of floats, row by row, or a part of one. A view.
struct Rows {
  const float* first = nullptr;  ///< row 0, column 0
  std::size_t apart = 0;         ///< from one row to the next
};

/// C += A B: C[r][8 v + l] += sum_k A[r][k] B[k][8 v + l] for `rows` rows and `eights` groups of eight
/// columns, k from 0 to inner - 1. `apart` is the distance of C's rows.
void add_product(Rows a, Rows b, float* c, std::size_t apart, int rows, int inner, int eights) noexcept;

// ===========================================================================================================
// Sums over sines
// ===========================================================================================================

/// The sums S[j] = sum_n x[n] sin(pi j (n + 1/2) / N), n = 0 .. N - 1, j = 1 .. N - 1, for eight rows of
/// numbers side by side.
///
/// They say how much of each wave with j half waves there is in a row of N cells, as a string or a plate that
/// is held at its edges moves. How: with every second sign turned, x[n] (-1)^n, the sines become cosines,
/// read backwards; and the sum over cosines is a Fourier transform of N real numbers in another order, the
/// even ones forwards and then the odd ones backwards (J. Makhoul, "A fast cosine transform in one and two
/// dimensions", IEEE Trans. ASSP 28, 1980). init() at plan time; after that it is only read, by any number of
/// threads, each with a scratch of its own.
class SineSums {
 public:
  /// Whether there are such sums over n cells: the lengths of RealFft.
  [[nodiscard]] static constexpr bool possible(int n) noexcept { return RealFft<float>::possible(n); }
  /// The bytes of arena that init(arena, n) takes.
  [[nodiscard]] static constexpr std::size_t required_bytes(int n) noexcept {
    return RealFft<float>::required_bytes(n) + Arena::bytes_for<float>(static_cast<std::size_t>(n + 2));
  }
  /// Makes the tables for rows of n cells. invalid_argument if there are none (possible()), out_of_memory if
  /// the arena is too small.
  Status init(Arena& arena, int n) noexcept;

  /// Cells in a row.
  [[nodiscard]] int cells() const noexcept { return fft_.size(); }
  /// The floats of scratch space that run() needs for rows of n cells.
  [[nodiscard]] static constexpr std::size_t work(int n) noexcept {
    return (4 * static_cast<std::size_t>(n) + 2) * 8;  // the row, its transform, and the transform's own
  }

  /// x[n * 8 + l] into s[j * 8 + l] for j = 1 .. most, most < cells(); s[0 .. 7] stays as it is. `work` is
  /// room for work(cells()) floats. No overlap.
  void run(const float* BDSM_RESTRICT x, float* BDSM_RESTRICT s, int most,
           float* BDSM_RESTRICT work) const noexcept;

 private:
  RealFft<float> fft_;            ///< of one row's length
  const float* angle_ = nullptr;  ///< [n/2 + 1][2]: cosine and sine of pi k / (2 n)
};

}  // namespace bdsm::output
